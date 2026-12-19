/*
 * (C) 1999-2003 Lars Knoll (knoll@kde.org)
 * Copyright (C) 2004-2025 Apple Inc. All rights reserved.
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Library General Public
 * License as published by the Free Software Foundation; either
 * version 2 of the License, or (at your option) any later version.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Library General Public License for more details.
 *
 * You should have received a copy of the GNU Library General Public License
 * along with this library; see the file COPYING.LIB.  If not, write to
 * the Free Software Foundation, Inc., 51 Franklin Street, Fifth Floor,
 * Boston, MA 02110-1301, USA.
 */

#include "config.h"
#include "CSSStyleSheet.h"

#include "CSSImportRule.h"
#include "CSSKeyframesRule.h"
#include "CSSParser.h"
#include "CSSRuleList.h"
#include "DocumentSecurityOrigin.h"
#include "HTMLLinkElement.h"
#include "HTMLStyleElement.h"
#include "InspectorInstrumentation.h"
#include "JSCSSStyleSheet.h"
#include "JSDOMConvertInterface.h"
#include "JSDOMPromiseDeferred.h"
#include "JSNodeCustomInlines.h"
#include "Logging.h"
#include "MediaList.h"
#include "MediaQueryParser.h"
#include "Node.h"
#include "OriginAccessPatterns.h"
#include "PseudoElementIdentifier.h"
#include "SVGElementTypeHelpers.h"
#include "SVGStyleElement.h"
#include "SecurityOrigin.h"
#include "ShadowRoot.h"
#include "StyleDocumentScope.h"
#include "StyleResolver.h"
#include "StyleRule.h"
#include "StyleSheetContents.h"
#include "StyleSheetContentsCache.h"
#include <wtf/HexNumber.h>
#include <wtf/text/MakeString.h>
#include <wtf/text/StringBuilder.h>

namespace WebCore {

NODELETE static Style::Scope& styleScopeFor(ContainerNode& treeScope)
{
    ASSERT(is<Document>(treeScope) || is<ShadowRoot>(treeScope));
    if (auto* shadowRoot = dynamicDowncast<ShadowRoot>(treeScope))
        return shadowRoot->styleScope();
    return downcast<Document>(treeScope).styleScope();
}

DECLARE_ALLOCATOR_WITH_HEAP_IDENTIFIER(StyleSheetCSSRuleList);
class StyleSheetCSSRuleList final : public CSSRuleList {
    WTF_DEPRECATED_MAKE_FAST_ALLOCATED_WITH_HEAP_IDENTIFIER(StyleSheetCSSRuleList, StyleSheetCSSRuleList);
public:
    StyleSheetCSSRuleList(CSSStyleSheet* sheet) : m_styleSheet(sheet) { }
    
private:
    NODELETE void ref() const final { m_styleSheet->ref(); }
    void deref() const final { m_styleSheet->deref(); }

    unsigned length() const final { return m_styleSheet->length(); }
    CSSRule* item(unsigned index) const final { return protect(m_styleSheet)->item(index); }

    NODELETE CSSStyleSheet* styleSheet() const final { return m_styleSheet.get(); }

    // CSSStyleSheet::item() lazily creates the child wrappers, so it must not be reached from the
    // GC marker threads; the sheet is the list's opaque root anyway.
    WebCoreOpaqueRoot opaqueRootForGCThread() const final
    {
        SUPPRESS_UNCOUNTED_LOCAL CSSStyleSheet* styleSheet = m_styleSheet.get();
        if (!styleSheet)
            return WebCoreOpaqueRoot { nullptr };
        return styleSheet->opaqueRootForGCThread();
    }

    SingleThreadWeakPtr<CSSStyleSheet> m_styleSheet;
};
DEFINE_ALLOCATOR_WITH_HEAP_IDENTIFIER(StyleSheetCSSRuleList);

#if ASSERT_ENABLED
static bool isAcceptableCSSStyleSheetParent(Node* parentNode)
{
    // Only these nodes can be parents of StyleSheets, and they need to call clearOwnerNode() when moved out of document.
    return !parentNode
        || parentNode->isDocumentNode()
        || isAnyOf<HTMLLinkElement, HTMLStyleElement, SVGStyleElement>(*parentNode)
        || parentNode->nodeType() == NodeType::ProcessingInstruction;
}
#endif // ASSERT_ENABLED

Ref<CSSStyleSheet> CSSStyleSheet::create(Ref<StyleSheetContents>&& sheet, CSSImportRule* ownerRule, std::optional<bool> isOriginClean)
{
    return adoptRef(*new CSSStyleSheet(WTF::move(sheet), ownerRule, isOriginClean));
}

Ref<CSSStyleSheet> CSSStyleSheet::create(Ref<StyleSheetContents>&& sheet, Node& ownerNode, const std::optional<bool>& isCleanOrigin)
{
    return adoptRef(*new CSSStyleSheet(WTF::move(sheet), ownerNode, TextPosition(), false, isCleanOrigin));
}

Ref<CSSStyleSheet> CSSStyleSheet::createInline(Ref<StyleSheetContents>&& sheet, Element& owner, const TextPosition& startPosition)
{
    return adoptRef(*new CSSStyleSheet(WTF::move(sheet), owner, startPosition, true, true));
}

ExceptionOr<Ref<CSSStyleSheet>> CSSStyleSheet::create(Document& document, Init&& init)
{
    URL baseURL;
    if (init.baseURL.isNull())
        baseURL = document.baseURL();
    else {
        baseURL = document.encodingParseURL(init.baseURL);
        if (!baseURL.isValid())
            return Exception { ExceptionCode::NotAllowedError, "Base URL is invalid"_s };
    }

    CSSParserContext parserContext(document, baseURL);
    parserContext.shouldIgnoreImportRules = true;
    return adoptRef(*new CSSStyleSheet(StyleSheetContents::create(parserContext), document, WTF::move(init)));
}

CSSStyleSheet::CSSStyleSheet(Ref<StyleSheetContents>&& contents, CSSImportRule* ownerRule, std::optional<bool> isOriginClean)
    : m_contents(WTF::move(contents))
    , m_isOriginClean(isOriginClean)
    , m_ownerRule(ownerRule)
{
    if (RefPtr parent = parentStyleSheet())
        m_styleScope = parent->styleScope();

    protect(m_contents)->registerClient(this);
}

CSSStyleSheet::CSSStyleSheet(Ref<StyleSheetContents>&& contents, Node& ownerNode, const TextPosition& startPosition, bool isInlineStylesheet, const std::optional<bool>& isOriginClean)
    : m_contents(WTF::move(contents))
    , m_isInlineStylesheet(isInlineStylesheet)
    , m_isOriginClean(isOriginClean)
    , m_styleScope(Style::Scope::forNode(ownerNode))
    , m_ownerNode(ownerNode)
    , m_startPosition(startPosition)
{
    ASSERT(isAcceptableCSSStyleSheetParent(&ownerNode));
    protect(m_contents)->registerClient(this);
}

// https://w3c.github.io/csswg-drafts/cssom-1/#dom-cssstylesheet-cssstylesheet
CSSStyleSheet::CSSStyleSheet(Ref<StyleSheetContents>&& contents, Document& document, Init&& options)
    : m_contents(WTF::move(contents))
    , m_isDisabled(options.disabled)
    , m_wasConstructedByJS(true)
    , m_isOriginClean(true)
    , m_constructorDocument(document)
{
    protect(m_contents)->registerClient(this);
    protect(m_contents)->checkLoaded();

    WTF::switchOn(WTF::move(options.media),
        [this](Ref<MediaList>&& mediaList) {
            if (auto queries = mediaList->mediaQueries(); !queries.isEmpty())
                setMediaQueries(WTF::move(queries));
        },
        [this](String&& mediaString) {
            setMediaQueries(MQ::MediaQueryParser::parse(mediaString, strictCSSParserContext()));
        }
    );
}

CSSStyleSheet::~CSSStyleSheet()
{
    // For style rules outside the document, .parentStyleSheet can become null even if the style rule
    // is still observable from JavaScript. This matches the behavior of .parentNode for nodes, but
    // it's not ideal because it makes the CSSOM's behavior depend on the timing of garbage collection.
    for (unsigned i = 0; i < m_childRuleCSSOMWrappers.size(); ++i) {
        if (m_childRuleCSSOMWrappers[i])
            m_childRuleCSSOMWrappers[i]->setParentStyleSheet(nullptr);
    }
    if (m_mediaCSSOMWrapper)
        m_mediaCSSOMWrapper->detachFromParent();

    protect(m_contents)->unregisterClient(this);
}

Node* CSSStyleSheet::ownerNode() const
{
    assertIsOwnerThread();
    return m_ownerNode.get();
}

RefPtr<StyleRuleWithNesting> CSSStyleSheet::prepareChildStyleRuleForNesting(StyleRule& styleRule)
{
    RuleMutationScope scope(this);
    auto& rules = m_contents->m_childRules;
    for (size_t i = 0 ; i < rules.size() ; i++) {
        if (rules[i].ptr() == &styleRule) {
            auto styleRuleWithNesting = StyleRuleWithNesting::create(WTF::move(styleRule));
            rules[i] = styleRuleWithNesting;
            return styleRuleWithNesting;
        }
    }
    return { };
}

auto CSSStyleSheet::willMutateRules() -> ContentsClonedForMutation {
    // If we are the only client it is safe to mutate.
    if (m_contents->hasOneClient() && !m_contents->isInMemoryCache()) {
        m_contents->setMutable();
        return ContentsClonedForMutation::No;
    }
    // Only cacheable stylesheets should have multiple clients.
    ASSERT(m_contents->isCacheable());

    // Copy-on-write.
    protect(m_contents)->unregisterClient(this);
    m_contents = protect(m_contents)->copy();
    protect(m_contents)->registerClient(this);

    m_contents->setMutable();

    // Any existing CSSOM wrappers need to be connected to the copied child rules.
    reattachChildRuleCSSOMWrappers();

    return ContentsClonedForMutation::Yes;
}

void CSSStyleSheet::didMutateRuleFromCSSStyleDeclaration()
{
    ASSERT(m_contents->isMutable());
    ASSERT(m_contents->hasOneClient());
    didMutate();
}

static bool canSelectivelyInvalidateSelectorList(const CSSSelectorList& selectorList)
{
    if (selectorList.isEmpty())
        return false;

    for (auto& complexSelector : selectorList) {
        bool unsupported = complexSelector.visitSimpleSelectors([](const CSSSelector& selector) {
            auto relation = selector.relation();
            if (relation == CSSSelector::Relation::DirectAdjacent || relation == CSSSelector::Relation::IndirectAdjacent)
                return true;
            if (selector.match() == CSSSelector::Match::PseudoClass) {
                auto pseudoClass = selector.pseudoClass();
                if (isTreeStructuralPseudoClass(pseudoClass) || pseudoClass == CSSSelector::PseudoClass::Has)
                    return true;
            }
            if (selector.match() == CSSSelector::Match::PseudoElement) {
                if (auto stylePseudoElement = CSSSelector::stylePseudoElementTypeFor(selector.pseudoElement())) {
                    if (!allPublicPseudoElementTypes.contains(*stylePseudoElement)
                        || Style::isNamedViewTransitionPseudoElement(Style::PseudoElementIdentifier { *stylePseudoElement }))
                        return true;
                }
            }
            return false;
        }, CSSSelector::VisitFunctionalPseudoClasses::Yes);
        if (unsupported)
            return false;
    }
    return true;
}

static bool canSelectivelyInvalidateRule(CSSStyleSheet& sheet, const StyleRule& rule)
{
    if (sheet.parentStyleSheet() || !sheet.mediaQueries().isEmpty())
        return false;

    Ref contents = sheet.contents();
    if (contents->isUserStyleSheet()
        || !contents->layerRulesBeforeImportRules().isEmpty()
        || !contents->importRules().isEmpty()
        || !contents->namespaceRules().isEmpty())
        return false;

    return canSelectivelyInvalidateSelectorList(rule.selectorList());
}

// FIXME: counter-style: we might need something similar for counter-style (rdar://103018993).
void CSSStyleSheet::didMutateRules(RuleMutationType mutationType, ContentsClonedForMutation contentsClonedForMutation, StyleRuleKeyframes* insertedKeyframesRule, const String& modifiedKeyframesRuleName, const StyleRule* mutatedRule)
{
    ASSERT(m_contents->isMutable());
    ASSERT(m_contents->hasOneClient());
    m_wasMutated = true;

    std::optional<bool> canSelectivelyInvalidate;
    forEachStyleScope([&](Style::Scope& scope) {
        bool isActive = (mutationType == RuleInsertion || mutationType == RuleReplace || mutatedRule) && scope.activeStyleSheetsContains(rootStyleSheet());
        if ((mutationType == RuleInsertion || mutationType == RuleReplace) && contentsClonedForMutation == ContentsClonedForMutation::No && !isActive) {
            if (insertedKeyframesRule) {
                if (RefPtr resolver = scope.resolverIfExists())
                    resolver->addKeyframeStyle(*insertedKeyframesRule);
                return;
            }
            scope.didChangeActiveStyleSheetCandidates();
            return;
        }

        if (mutationType == KeyframesRuleMutation) {
            if (RefPtr ownerDocument = this->ownerDocument())
                ownerDocument->keyframesRuleDidChange(modifiedKeyframesRuleName);
        }

        if (isActive && mutatedRule) {
            if (!canSelectivelyInvalidate)
                canSelectivelyInvalidate = canSelectivelyInvalidateRule(*this, *mutatedRule);
            if (*canSelectivelyInvalidate) {
                scope.didMutateRule(*mutatedRule);
                return;
            }
        }

        scope.didChangeStyleSheetContents();
    });
}

void CSSStyleSheet::didMutate()
{
    forEachStyleScope([&](auto& scope) {
        scope.didChangeStyleSheetContents();

        m_wasMutated = true;
    });

    InspectorInstrumentation::didMutateStyleSheet(*this, StyleSheetMutation::DeclarationOrMedia);
}

void CSSStyleSheet::forEachStyleScope(NOESCAPE const Function<void(Style::Scope&)>& apply)
{
    if (CheckedPtr scope = styleScope()) {
        apply(*scope);
        return;
    }

    for (const auto& treeScope : copyToVectorOf<Ref<ContainerNode>>(m_adoptingTreeScopes))
        apply(protect(styleScopeFor(treeScope)));
}

void CSSStyleSheet::clearOwnerNode()
{
    Locker locker { m_opaqueRootLockForGC };
    m_ownerNode = nullptr;
}

WebCoreOpaqueRoot CSSStyleSheet::opaqueRootForGCThread()
{
    Locker locker { m_opaqueRootLockForGC };
    if (m_ownerNode)
        return root(m_ownerNode.get());
    if (SUPPRESS_UNCOUNTED_LOCAL SUPPRESS_UNCHECKED_LOCAL CSSImportRule* ownerRule = m_ownerRule.get()) {
        Locker ruleLocker { ownerRule->opaqueRootLockForGC() };
        // Cannot ref on the GC thread, same as ownerRule above.
        if (SUPPRESS_UNCOUNTED_LOCAL auto* parentSheet = ownerRule->parentStyleSheet())
            return parentSheet->opaqueRootForGCThread();
    }
    return WebCoreOpaqueRoot { this };
}

CSSImportRule* CSSStyleSheet::ownerRule() const
{
    return m_ownerRule.get();
}

void CSSStyleSheet::clearOwnerRule()
{
    Locker locker { m_opaqueRootLockForGC };
    m_ownerRule = nullptr;
}

void CSSStyleSheet::reattachChildRuleCSSOMWrappers()
{
    for (unsigned i = 0; i < m_childRuleCSSOMWrappers.size(); ++i) {
        if (!m_childRuleCSSOMWrappers[i])
            continue;
        protect(m_childRuleCSSOMWrappers[i])->reattach(protect(*m_contents->ruleAt(i)));
    }
}

void CSSStyleSheet::setDisabled(bool disabled)
{ 
    if (disabled == m_isDisabled)
        return;
    m_isDisabled = disabled;

    forEachStyleScope([](auto& scope) {
        scope.didChangeActiveStyleSheetCandidates();
    });
}

void CSSStyleSheet::setMediaQueries(MQ::MediaQueryList&& mediaQueries)
{
    m_mediaQueries = MQ::makeShared(WTF::move(mediaQueries));
}

unsigned CSSStyleSheet::length() const
{
    return m_contents->ruleCount();
}

CSSRule* CSSStyleSheet::item(unsigned index)
{
    ASSERT_WITH_SECURITY_IMPLICATION(isMainThread());

    unsigned ruleCount = length();
    if (index >= ruleCount)
        return nullptr;

    ASSERT(m_childRuleCSSOMWrappers.isEmpty() || m_childRuleCSSOMWrappers.size() == ruleCount);
    if (m_childRuleCSSOMWrappers.size() < ruleCount)
        m_childRuleCSSOMWrappers.grow(ruleCount);

    RefPtr<CSSRule>& cssRule = m_childRuleCSSOMWrappers[index];
    if (!cssRule)
        cssRule = protect(protect(m_contents)->ruleAt(index))->createCSSOMWrapper(*this);
    return cssRule.get();
}

bool CSSStyleSheet::canAccessRules() const
{
    if (m_isOriginClean)
        return m_isOriginClean.value();

    URL baseURL = m_contents->baseURL();
    if (baseURL.isEmpty())
        return true;

    RefPtr document = ownerDocument();
    if (!document)
        return false;

    return protect(document->securityOrigin())->canRequest(baseURL, OriginAccessPatternsForWebProcess::singleton());
}

ExceptionOr<unsigned> CSSStyleSheet::insertRule(const String& ruleString, unsigned index)
{
    LOG_WITH_STREAM(StyleSheets, stream << "CSSStyleSheet " << this << " insertRule() " << ruleString << " at " << index);

    ASSERT(m_childRuleCSSOMWrappers.isEmpty() || m_childRuleCSSOMWrappers.size() == m_contents->ruleCount());

    if (!canAccessRules())
        return Exception { ExceptionCode::SecurityError, "Not allowed to insert rule into cross-origin stylesheet"_s };

    if (index > length())
        return Exception { ExceptionCode::IndexSizeError };
    RefPtr rule = CSSParser::parseRule(ruleString, m_contents.get().parserContext(), protect(m_contents).ptr(), CSSParser::AllowedRules::ImportRules);

    if (!rule)
        return Exception { ExceptionCode::SyntaxError };

    if (m_wasConstructedByJS && rule->isImportRule())
        return Exception { ExceptionCode::SyntaxError, "Cannot inserted an @import rule in a constructed CSSStyleSheet object"_s };

    RuleMutationScope mutationScope(this, RuleInsertion, dynamicDowncast<StyleRuleKeyframes>(*rule), index);

    RefPtr insertedStyleRule = rule->type() == StyleRuleType::Style ? &uncheckedDowncast<StyleRule>(*rule) : nullptr;

    bool isNamespace = rule->isNamespaceRule();
    bool success = protect(m_contents)->wrapperInsertRule(rule.releaseNonNull(), index);
    if (!success) {
        if (isNamespace)
            return Exception { ExceptionCode::InvalidStateError };
        return Exception { ExceptionCode::HierarchyRequestError };
    }
    if (insertedStyleRule)
        mutationScope.setMutatedRule(*insertedStyleRule);

    if (!m_childRuleCSSOMWrappers.isEmpty())
        m_childRuleCSSOMWrappers.insert(index, RefPtr<CSSRule>());

    return index;
}

ExceptionOr<void> CSSStyleSheet::deleteRule(unsigned index)
{
    LOG_WITH_STREAM(StyleSheets, stream << "CSSStyleSheet " << this << " deleteRule(" << index << ")");

    ASSERT(m_childRuleCSSOMWrappers.isEmpty() || m_childRuleCSSOMWrappers.size() == m_contents->ruleCount());

    if (!canAccessRules())
        return Exception { ExceptionCode::SecurityError, "Not allowed to delete rule from cross-origin stylesheet"_s };

    if (index >= length())
        return Exception { ExceptionCode::IndexSizeError };
    RuleMutationScope mutationScope(this);

    RefPtr rule = protect(m_contents)->ruleAt(index);

    bool success = protect(m_contents)->wrapperDeleteRule(index);
    if (!success)
        return Exception { ExceptionCode::InvalidStateError };
    if (rule && rule->type() == StyleRuleType::Style)
        mutationScope.setMutatedRule(uncheckedDowncast<StyleRule>(*rule));
    if (!m_childRuleCSSOMWrappers.isEmpty()) {
        if (m_childRuleCSSOMWrappers[index])
            m_childRuleCSSOMWrappers[index]->setParentStyleSheet(nullptr);
        m_childRuleCSSOMWrappers.removeAt(index);
    }

    return { };
}

ExceptionOr<int> CSSStyleSheet::addRule(const String& selector, const String& style, std::optional<unsigned> index)
{
    LOG_WITH_STREAM(StyleSheets, stream << "CSSStyleSheet " << this << " addRule() selector " << selector << " style " << style << " at " << index);

    auto text = makeString(selector, " { "_s, style, !style.isEmpty() ? " "_s : ""_s, '}');
    auto insertRuleResult = insertRule(text, index.value_or(length()));
    if (insertRuleResult.hasException())
        return insertRuleResult.releaseException();
    // As per Microsoft documentation, always return -1.
    return -1;
}

ExceptionOr<Ref<CSSRuleList>> CSSStyleSheet::cssRulesForBindings()
{
    auto cssRules = this->cssRules();
    if (!cssRules)
        return Exception { ExceptionCode::SecurityError, "Not allowed to access cross-origin stylesheet"_s };
    return cssRules.releaseNonNull();
}

RefPtr<CSSRuleList> CSSStyleSheet::cssRules()
{
    if (!canAccessRules())
        return nullptr;

    return cssRulesSkippingAccessCheck();
}

RefPtr<CSSRuleList> CSSStyleSheet::cssRulesSkippingAccessCheck()
{
    if (!m_ruleListCSSOMWrapper)
        m_ruleListCSSOMWrapper = makeUnique<StyleSheetCSSRuleList>(this);

    return m_ruleListCSSOMWrapper.get();
}

String CSSStyleSheet::href() const
{
    return m_contents->originalURL();
}

URL CSSStyleSheet::baseURL() const
{
    return m_contents->baseURL();
}

bool CSSStyleSheet::isLoading() const
{
    return m_contents->isLoading();
}

MediaList* CSSStyleSheet::media() const 
{
    if (!m_mediaCSSOMWrapper)
        lazyInitialize(m_mediaCSSOMWrapper, MediaList::create(const_cast<CSSStyleSheet*>(this)));
    return m_mediaCSSOMWrapper.get();
}

CSSStyleSheet* CSSStyleSheet::parentStyleSheet() const 
{ 
    auto* ownerRule = m_ownerRule.get();
    return ownerRule ? ownerRule->parentStyleSheet() : nullptr;
}

Ref<CSSStyleSheet> CSSStyleSheet::rootStyleSheet()
{
    RefPtr root = this;
    while (root->parentStyleSheet())
        root = root->parentStyleSheet();
    return root.releaseNonNull();
}

Ref<const CSSStyleSheet> CSSStyleSheet::rootStyleSheet() const
{
    return const_cast<CSSStyleSheet&>(*this).rootStyleSheet();
}

Document* CSSStyleSheet::ownerDocument() const
{
    Ref root = rootStyleSheet();
    return root->ownerNode() ? &root->ownerNode()->document() : nullptr;
}

Style::Scope* CSSStyleSheet::styleScope()
{
    return m_styleScope.get();
}

void CSSStyleSheet::clearChildRuleCSSOMWrappers()
{
    m_childRuleCSSOMWrappers.clear();
}

String CSSStyleSheet::debugDescription() const
{
    return makeString("CSSStyleSheet "_s, "0x"_s, hex(reinterpret_cast<uintptr_t>(this), Lowercase), ' ', href());
}

String CSSStyleSheet::cssText(const CSS::SerializationContext& context)
{
    auto ruleList = cssRulesSkippingAccessCheck();
    if (!ruleList)
        return { };

    StringBuilder result;
    for (unsigned index = 0; index < ruleList->length(); ++index) {
        RefPtr rule = ruleList->item(index);
        if (!rule)
            continue;

        auto ruleText = rule->cssText(context);
        if (!result.isEmpty() && !ruleText.isEmpty())
            result.append(' ');

        result.append(ruleText);
    }
    return result.toString();
}

// https://w3c.github.io/csswg-drafts/cssom-1/#dom-cssstylesheet-replace
void CSSStyleSheet::replace(String&& text, Ref<DeferredPromise>&& promiseMoveIn)
{
    const Ref promise = WTF::move(promiseMoveIn);
    auto result = replaceSync(WTF::move(text));
    if (result.hasException())
        promise->reject(result.releaseException());
    promise->resolve<IDLInterface<CSSStyleSheet>>(*this);
}

// https://w3c.github.io/csswg-drafts/cssom-1/#dom-cssstylesheet-replacesync
ExceptionOr<void> CSSStyleSheet::replaceSync(String&& text)
{
    if (!m_wasConstructedByJS)
        return Exception { ExceptionCode::NotAllowedError, "This CSSStyleSheet object was not constructed by JavaScript"_s };

    if (text.isNull())
        return { };

    // Try to use the cache in the case where contents is replaced before the stylesheet is attached to the document.
    if (isDetached() && m_childRuleCSSOMWrappers.isEmpty()) {
        auto key = Style::StyleSheetContentsCache::Key { text, m_contents->parserContext() };
        if (RefPtr cachedContents = Style::StyleSheetContentsCache::singleton().get(key)) {
            protect(m_contents)->unregisterClient(this);
            m_contents = cachedContents.releaseNonNull();
            protect(m_contents)->registerClient(this);
            return { };
        }

        // Contents that are shared with other stylesheets or published to the cache have to stay
        // immutable, so parse into fresh contents instead of replacing the rules in place.
        auto contentsForReplacement = [&] -> Ref<StyleSheetContents> {
            if (m_contents->hasOneClient() && !m_contents->isInMemoryCache()) {
                protect(m_contents)->clearRules();
                return m_contents;
            }
            Ref contents = StyleSheetContents::create(m_contents->parserContext());
            protect(m_contents)->unregisterClient(this);
            m_contents = contents.copyRef();
            contents->registerClient(this);
            contents->checkLoaded();
            return contents;
        }();

        contentsForReplacement->parseString(WTF::move(text));
        if (contentsForReplacement->isCacheable())
            Style::StyleSheetContentsCache::singleton().add(WTF::move(key), WTF::move(contentsForReplacement));
        return { };
    }

    RuleMutationScope mutationScope(this, RuleReplace);
    protect(m_contents)->clearRules();
    for (auto& childRuleWrapper : m_childRuleCSSOMWrappers)
        if (childRuleWrapper)
            childRuleWrapper->setParentStyleSheet(nullptr);
    m_childRuleCSSOMWrappers.clear();

    protect(m_contents)->parseString(WTF::move(text));
    return { };
}

bool CSSStyleSheet::isDetached() const
{
    assertIsOwnerThread();
    return !m_ownerNode
        && !m_ownerRule
        && m_adoptingTreeScopes.computeIsEmpty();
}

Document* CSSStyleSheet::constructorDocument() const
{
    return m_constructorDocument.get();
}

void CSSStyleSheet::addAdoptingTreeScope(ContainerNode& treeScope)
{
    ASSERT(is<Document>(treeScope) || is<ShadowRoot>(treeScope));
    m_adoptingTreeScopes.add(treeScope);
    protect(styleScopeFor(treeScope))->didChangeActiveStyleSheetCandidates();
}

void CSSStyleSheet::removeAdoptingTreeScope(ContainerNode& treeScope)
{
    ASSERT(is<Document>(treeScope) || is<ShadowRoot>(treeScope));
    m_adoptingTreeScopes.remove(treeScope);
    protect(styleScopeFor(treeScope))->didChangeStyleSheetContents();
}

void CSSStyleSheet::getChildStyleSheets(HashSet<Ref<CSSStyleSheet>>& childStyleSheets)
{
    RefPtr ruleList = cssRules();
    if (!ruleList)
        return;

    for (unsigned index = 0; index < ruleList->length(); ++index) {
        if (RefPtr rule = ruleList->item(index))
            rule->getChildStyleSheets(childStyleSheets);
    }
}

CSSStyleSheet::RuleMutationScope::RuleMutationScope(CSSStyleSheet* sheet, RuleMutationType mutationType, StyleRuleKeyframes* insertedKeyframesRule, std::optional<unsigned> insertedRuleIndex)
    : m_styleSheet(sheet)
    , m_mutationType(mutationType)
    , m_insertedKeyframesRule(insertedKeyframesRule)
    , m_insertedRuleIndex(insertedRuleIndex)
    , m_previousRuleCount(sheet ? sheet->length() : 0)
{
    ASSERT(m_styleSheet);
    m_contentsClonedForMutation = m_styleSheet->willMutateRules();
}

CSSStyleSheet::RuleMutationScope::RuleMutationScope(CSSRule* rule)
    : m_styleSheet(rule ? rule->parentStyleSheet() : nullptr)
    , m_mutationType(is<CSSKeyframesRule>(rule) ? KeyframesRuleMutation : OtherMutation)
    , m_contentsClonedForMutation(ContentsClonedForMutation::No)
    , m_insertedKeyframesRule(nullptr)
    , m_modifiedKeyframesRuleName([rule] {
        auto* cssKeyframeRule = dynamicDowncast<CSSKeyframesRule>(rule);
        return cssKeyframeRule ? cssKeyframeRule->name() : emptyAtom();
    }())
{
    if (RefPtr styleSheet = m_styleSheet) {
        m_previousRuleCount = styleSheet->length();
        m_contentsClonedForMutation = styleSheet->willMutateRules();
    }
}

void CSSStyleSheet::RuleMutationScope::setMutatedRule(const StyleRule& rule)
{
    m_mutatedRule = &rule;
}

CSSStyleSheet::RuleMutationScope::~RuleMutationScope()
{
    if (RefPtr styleSheet = m_styleSheet) {
        styleSheet->didMutateRules(m_mutationType, m_contentsClonedForMutation, m_insertedKeyframesRule.get(), m_modifiedKeyframesRuleName, m_mutatedRule.get());
        styleSheet->contents().clearHasNestingRulesCache();
        if (m_mutationType == RuleInsertion && styleSheet->length() == m_previousRuleCount)
            return;
        auto mutation = (m_insertedRuleIndex && *m_insertedRuleIndex == m_previousRuleCount) ? StyleSheetMutation::RuleAppend : StyleSheetMutation::Other;
        InspectorInstrumentation::didMutateStyleSheet(*styleSheet, mutation);
    }
}

}
