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
#include "StyleSheetContents.h"

#include "CSSEnvironmentMapRule.h"
#include "CSSImportRule.h"
#include "CSSParser.h"
#include "CSSStyleSheet.h"
#include "CachePolicy.h"
#include "CachedCSSStyleSheet.h"
#include "CommonAtomStrings.h"
#include "DocumentLoader.h"
#include "DocumentPage.h"
#include "FrameConsoleClient.h"
#include "FrameDestructionObserverInlines.h"
#include "FrameLoader.h"
#include "LocalFrame.h"
#include "MediaList.h"
#include "NodeDocument.h"
#include "OriginAccessPatterns.h"
#include "ResourceLoadInfo.h"
#include "RuleSet.h"
#include "SecurityOrigin.h"
#include "StyleProperties.h"
#include "StylePropertiesInlines.h"
#include "StyleRule.h"
#include "StyleRuleImport.h"
#include "UserContentProvider.h"
#include <wtf/Deque.h>
#include <wtf/NeverDestroyed.h>
#include <wtf/Ref.h>
#include <wtf/text/MakeString.h>

#if ENABLE(CONTENT_EXTENSIONS)
#include "ContentRuleListResults.h"
#include "UserContentController.h"
#endif

namespace WebCore {

// Rough size estimate for the memory cache.
unsigned StyleSheetContents::estimatedSizeInBytes() const
{
    // Note that this does not take into account size of the strings hanging from various objects. 
    // The assumption is that nearly all of of them are atoms that would exist anyway.
    unsigned size = sizeof(*this);

    // FIXME: This ignores the children of grouping rules like @media, @supports, @layer and @container.
    // Most rules are StyleRules.
    size += ruleCount() * StyleRule::averageSizeInBytes();

    for (unsigned i = 0; i < m_importRules.size(); ++i) {
        if (auto* sheet = m_importRules[i]->styleSheet())
            size += sheet->estimatedSizeInBytes();
    }
    return size;
}

StyleSheetContents::StyleSheetContents(StyleRuleImport* ownerRule, const String& originalURL, const CSSParserContext& context)
    : m_ownerRule(ownerRule)
    , m_originalURL(originalURL)
    , m_defaultNamespace(starAtom())
    , m_isUserStyleSheet(ownerRule && ownerRule->parentStyleSheet() && ownerRule->parentStyleSheet()->isUserStyleSheet())
    , m_parserContext(context)
{
}

StyleSheetContents::StyleSheetContents(const StyleSheetContents& o)
    : m_originalURL(o.m_originalURL)
    , m_layerRulesBeforeImportRules(o.m_layerRulesBeforeImportRules.size())
    , m_importRules(o.m_importRules.size())
    , m_namespaceRules(o.m_namespaceRules.size())
    , m_childRules(o.m_childRules.size())
    , m_namespacePrefixMap(o.m_namespacePrefixMap)
    , m_defaultNamespace(o.m_defaultNamespace)
    , m_isUserStyleSheet(o.m_isUserStyleSheet)
    , m_loadCompleted(true)
    , m_hasSyntacticallyValidCSSHeader(o.m_hasSyntacticallyValidCSSHeader)
    , m_usesStyleBasedEditability(o.m_usesStyleBasedEditability)
    , m_hasNestingRulesCache(o.m_hasNestingRulesCache)
    , m_parserContext(o.m_parserContext)
{
    ASSERT(o.isCacheable());

    // FIXME: Copy import rules.
    ASSERT(o.m_importRules.isEmpty());

    // FIXME: Copy namespace rules.
    ASSERT(o.m_namespaceRules.isEmpty());

    for (size_t i = 0; i < m_layerRulesBeforeImportRules.size(); ++i)
        m_layerRulesBeforeImportRules[i] = protect(o.m_layerRulesBeforeImportRules[i])->copy();

    for (size_t i = 0; i < m_childRules.size(); ++i)
        m_childRules[i] = protect(o.m_childRules[i])->copy();

    for (Ref rule : m_childRules)
        adoptScopeRules(rule);
}

void StyleSheetContents::adoptScopeRules(StyleRuleBase& rule) const
{
    if (RefPtr scopeRule = dynamicDowncast<StyleRuleScope>(rule))
        scopeRule->setStyleSheetContents(*this);
    if (RefPtr styleRule = dynamicDowncast<StyleRuleWithNesting>(rule)) {
        for (Ref nestedRule : styleRule->nestedRules())
            adoptScopeRules(nestedRule);
    }
    if (RefPtr groupRule = dynamicDowncast<StyleRuleGroup>(rule)) {
        for (Ref childRule : groupRule->childRules())
            adoptScopeRules(childRule);
    }
}

StyleSheetContents::~StyleSheetContents()
{
    clearRules();
}

bool StyleSheetContents::isCacheable() const
{
    // FIXME: Support copying import rules.
    if (!m_importRules.isEmpty())
        return false;
    // FIXME: Support copying namespace rules.
    if (!m_namespaceRules.isEmpty())
        return false;
    // FIXME: Support cached stylesheets in import rules.
    if (m_ownerRule)
        return false;
    // This would require dealing with multiple clients for load callbacks.
    if (!m_loadCompleted)
        return false;
    if (m_didLoadErrorOccur)
        return false;
    // It is not the original sheet anymore.
    if (m_isMutable)
        return false;
    // If the header is valid we are not going to need to check the SecurityOrigin.
    // FIXME: Valid mime type avoids the check too.
    if (!m_hasSyntacticallyValidCSSHeader)
        return false;
    if (hasNestingRules())
        return false;
    return true;
}

bool StyleSheetContents::isCacheableWithNoBaseURLDependency() const
{
    if (!isCacheable())
        return false;
    if (mayDependOnBaseURL())
        return false;
    return true;
}

void StyleSheetContents::parserAppendRule(Ref<StyleRuleBase>&& rule)
{
    ASSERT(!rule->isCharsetRule());

    if (RefPtr layerRule = dynamicDowncast<StyleRuleLayer>(rule); layerRule && m_importRules.isEmpty() && m_childRules.isEmpty() && m_namespaceRules.isEmpty()) {
        if (layerRule->isStatement()) {
            m_layerRulesBeforeImportRules.append(*layerRule);
            return;
        }
    }

    if (RefPtr importRule = dynamicDowncast<StyleRuleImport>(rule)) {
        // Parser enforces that @import rules come before anything else except @charset.
        ASSERT(m_childRules.isEmpty());
        m_importRules.append(*importRule);
        m_importRules.last()->setParentStyleSheet(this);
        protect(m_importRules.last())->requestStyleSheet();
        return;
    }

    if (RefPtr namespaceRule = dynamicDowncast<StyleRuleNamespace>(rule)) {
        // Parser enforces that @namespace rules come before all rules other than
        // import/charset rules
        ASSERT(m_childRules.isEmpty());
        parserAddNamespace(namespaceRule->prefix(), namespaceRule->uri());
        m_namespaceRules.append(*namespaceRule);
        return;
    }

    // NOTE: The selector list has to fit into RuleData. <http://webkit.org/b/118369>
    // We don't support nested rules with too many selectors
    if (auto* styleRuleWithNesting = dynamicDowncast<StyleRuleWithNesting>(rule.get())) {
        if (styleRuleWithNesting->originalSelectorList().componentCount() > Style::RuleData::maximumSelectorComponentCount)
            return;
    }

    if (RefPtr styleRule = dynamicDowncast<StyleRule>(rule); styleRule && styleRule->selectorList().componentCount() > Style::RuleData::maximumSelectorComponentCount) {
        // If we're adding a rule with a huge number of selectors, split it up into multiple rules
        m_childRules.appendVector(styleRule->splitIntoMultipleRulesWithMaximumSelectorComponentCount(Style::RuleData::maximumSelectorComponentCount));
        return;
    }

    m_childRules.append(WTF::move(rule));
}

StyleRuleBase* StyleSheetContents::ruleAt(unsigned index) const
{
    ASSERT_WITH_SECURITY_IMPLICATION(index < ruleCount());
    
    unsigned childVectorIndex = index;
    if (childVectorIndex < m_layerRulesBeforeImportRules.size())
        return m_layerRulesBeforeImportRules[childVectorIndex].ptr();

    childVectorIndex -= m_layerRulesBeforeImportRules.size();

    if (childVectorIndex < m_importRules.size())
        return m_importRules[childVectorIndex].ptr();

    childVectorIndex -= m_importRules.size();
    
    if (childVectorIndex < m_namespaceRules.size())
        return m_namespaceRules[childVectorIndex].ptr();
    
    childVectorIndex -= m_namespaceRules.size();
    
    return m_childRules[childVectorIndex].ptr();
}

unsigned StyleSheetContents::ruleCount() const
{
    unsigned result = 0;
    result += m_layerRulesBeforeImportRules.size();
    result += m_importRules.size();
    result += m_namespaceRules.size();
    result += m_childRules.size();
    return result;
}

void StyleSheetContents::clearRules()
{
    for (unsigned i = 0; i < m_importRules.size(); ++i) {
        ASSERT(m_importRules.at(i)->parentStyleSheet() == this);
        m_importRules[i]->clearParentStyleSheet();
    }
    m_layerRulesBeforeImportRules.clear();
    m_importRules.clear();
    m_namespaceRules.clear();
    m_childRules.clear();
}

bool StyleSheetContents::wrapperInsertRule(Ref<StyleRuleBase>&& rule, unsigned index)
{
    ASSERT(m_isMutable);
    ASSERT_WITH_SECURITY_IMPLICATION(index <= ruleCount());
    // Parser::parseRule doesn't currently allow @charset so we don't need to deal with it.
    ASSERT(!rule->isCharsetRule());

    // Maybe the insert will be legal if we treat early layer statement rules as normal child rules?
    auto shouldMoveLayerRulesBeforeImportToNormalChildRules = [&] {
        if (index >= m_layerRulesBeforeImportRules.size())
            return false;
        if (!m_importRules.isEmpty() || !m_namespaceRules.isEmpty())
            return false;
        auto* layerRule = dynamicDowncast<StyleRuleLayer>(rule.get());
        bool isLayerStatement = layerRule && layerRule->isStatement();
        return !rule->isImportRule() && !rule->isNamespaceRule() && !isLayerStatement;
    };

    if (shouldMoveLayerRulesBeforeImportToNormalChildRules())
        m_childRules.insertVector(0, std::exchange(m_layerRulesBeforeImportRules, { }));

    unsigned childVectorIndex = index;
    if (childVectorIndex < m_layerRulesBeforeImportRules.size() || (childVectorIndex == m_layerRulesBeforeImportRules.size() && is<StyleRuleLayer>(rule))) {
        RefPtr layerRule = dynamicDowncast<StyleRuleLayer>(rule);
        if (!layerRule)
            return false;
        if (layerRule->isStatement()) {
            m_layerRulesBeforeImportRules.insert(childVectorIndex, *layerRule);
            return true;
        }
        if (childVectorIndex < m_layerRulesBeforeImportRules.size())
            return false;
    }
    childVectorIndex -= m_layerRulesBeforeImportRules.size();

    if (childVectorIndex < m_importRules.size() || (childVectorIndex == m_importRules.size() && rule->isImportRule())) {
        // Inserting non-import rule before @import is not allowed.
        RefPtr importRule = dynamicDowncast<StyleRuleImport>(rule);
        if (!importRule)
            return false;
        m_importRules.insert(childVectorIndex, *importRule);
        m_importRules[childVectorIndex]->setParentStyleSheet(this);
        protect(m_importRules[childVectorIndex])->requestStyleSheet();
        // FIXME: Stylesheet doesn't actually change meaningfully before the imported sheets are loaded.
        return true;
    }
    // Inserting @import rule after a non-import rule is not allowed.
    if (is<StyleRuleImport>(rule))
        return false;
    childVectorIndex -= m_importRules.size();

    if (childVectorIndex < m_namespaceRules.size() || (childVectorIndex == m_namespaceRules.size() && rule->isNamespaceRule())) {
        // Inserting non-namespace rules other than import and layer statement rules before @namespace is
        // not allowed.
        RefPtr namespaceRule = dynamicDowncast<StyleRuleNamespace>(rule);
        if (!namespaceRule)
            return false;
        // Inserting @namespace rule when rules other than import/namespace/charset
        // are present is not allowed.
        if (!m_childRules.isEmpty() || !m_layerRulesBeforeImportRules.isEmpty())
            return false;

        m_namespaceRules.insert(childVectorIndex, *namespaceRule);
        
        // For now to be compatible with IE and Firefox if a namespace rule with the same
        // prefix is added, it overwrites previous ones.
        // FIXME: The eventual correct behavior would be to ensure that the last value in
        // the list wins.
        parserAddNamespace(namespaceRule->prefix(), namespaceRule->uri());
        return true;
    }
    if (is<StyleRuleNamespace>(rule))
        return false;
    childVectorIndex -= m_namespaceRules.size();

    // If the number of selectors would overflow RuleData, we drop the operation.
    if (auto* styleRuleWithNesting = dynamicDowncast<StyleRuleWithNesting>(rule.get())) {
        if (styleRuleWithNesting->originalSelectorList().componentCount() > Style::RuleData::maximumSelectorComponentCount)
            return false;
    }
    if (auto* styleRule = dynamicDowncast<StyleRule>(rule.get())) {
        if (styleRule->selectorList().componentCount() > Style::RuleData::maximumSelectorComponentCount)
            return false;
    }

    adoptScopeRules(rule);
    m_childRules.insert(childVectorIndex, WTF::move(rule));
    return true;
}

bool StyleSheetContents::wrapperDeleteRule(unsigned index)
{
    ASSERT(m_isMutable);
    ASSERT_WITH_SECURITY_IMPLICATION(index < ruleCount());

    unsigned childVectorIndex = index;
    if (childVectorIndex < m_layerRulesBeforeImportRules.size()) {
        m_layerRulesBeforeImportRules.removeAt(childVectorIndex);
        return true;
    }
    childVectorIndex -= m_layerRulesBeforeImportRules.size();

    if (childVectorIndex < m_importRules.size()) {
        protect(m_importRules[childVectorIndex])->cancelLoad();
        m_importRules[childVectorIndex]->clearParentStyleSheet();
        m_importRules.removeAt(childVectorIndex);
        return true;
    }
    childVectorIndex -= m_importRules.size();

    if (childVectorIndex < m_namespaceRules.size()) {
        // Deleting @namespace rule when list contains anything other than @import or @namespace rules is not allowed.
        if (!m_childRules.isEmpty())
            return false;
        m_namespaceRules.removeAt(childVectorIndex);
        return true;
    }
    childVectorIndex -= m_namespaceRules.size();

    m_childRules.removeAt(childVectorIndex);
    return true;
}

void StyleSheetContents::parserAddNamespace(const AtomString& prefix, const AtomString& uri)
{
    ASSERT(!uri.isNull());
    if (prefix.isNull()) {
        m_defaultNamespace = uri;
        return;
    }
    m_namespacePrefixMap.set(prefix, uri);
}

const AtomString& StyleSheetContents::namespaceURIFromPrefix(const AtomString& prefix)
{
    auto it = m_namespacePrefixMap.find(prefix);
    if (it == m_namespacePrefixMap.end())
        return nullAtom();
    return it->value;
}

bool StyleSheetContents::parseAuthorStyleSheet(const CachedCSSStyleSheet& cachedStyleSheet, const SecurityOrigin* securityOrigin)
{
    bool isSameOriginRequest = securityOrigin && securityOrigin->canRequest(baseURL(), OriginAccessPatternsForWebProcess::singleton()) && !cachedStyleSheet.isCrossOrigin();
    CachedCSSStyleSheet::MIMETypeCheckHint mimeTypeCheckHint = isStrictParserMode(m_parserContext.mode) || !isSameOriginRequest ? CachedCSSStyleSheet::MIMETypeCheckHint::Strict : CachedCSSStyleSheet::MIMETypeCheckHint::Lax;
    auto sheetTextOrError = cachedStyleSheet.sheetText(mimeTypeCheckHint);

    if (sheetTextOrError) {
        CSSParser::parseStyleSheet(*sheetTextOrError, parserContext(), *this);
        return true;
    }

    switch (sheetTextOrError.error()) {
    case CachedCSSStyleSheet::Error::UnsuccessfulRequest:
        break;

    case CachedCSSStyleSheet::Error::InvalidMIMEType:
        if (GCKeepAlivePtr document = singleOwnerDocument()) {
            if (RefPtr frame = document->frame()) {
                if (isStrictParserMode(m_parserContext.mode))
                    frame->console().addMessage(MessageSource::Security, MessageLevel::Error, makeString("Did not parse stylesheet at '"_s, cachedStyleSheet.url().stringCenterEllipsizedToLength(), "' because non CSS MIME types are not allowed in strict mode."_s));
                else if (!cachedStyleSheet.mimeTypeAllowedByNosniff())
                    frame->console().addMessage(MessageSource::Security, MessageLevel::Error, makeString("Did not parse stylesheet at '"_s, cachedStyleSheet.url().stringCenterEllipsizedToLength(), "' because non CSS MIME types are not allowed when 'X-Content-Type-Options: nosniff' is given."_s));
                else
                    frame->console().addMessage(MessageSource::Security, MessageLevel::Error, makeString("Did not parse stylesheet at '"_s, cachedStyleSheet.url().stringCenterEllipsizedToLength(), "' because non CSS MIME types are not allowed for cross-origin stylesheets."_s));
            }
        }
    }

    return false;
}

bool StyleSheetContents::parseString(const String& sheetText)
{
    CSSParser::parseStyleSheet(sheetText, parserContext(), *this);
    return true;
}

bool StyleSheetContents::isLoading() const
{
    for (unsigned i = 0; i < m_importRules.size(); ++i) {
        if (m_importRules[i]->isLoading())
            return true;
    }
    return false;
}

void StyleSheetContents::checkLoaded()
{
    if (isLoading())
        return;

    Ref<StyleSheetContents> protectedThis(*this);
    RefPtr parentSheet = parentStyleSheet();
    if (parentSheet) {
        parentSheet->checkLoaded();
        m_loadCompleted = true;
        return;
    }
    Node* ownerNode = singleOwnerNode();
    if (!ownerNode) {
        m_loadCompleted = true;
        return;
    }
    m_loadCompleted = ownerNode->sheetLoaded();
    if (m_loadCompleted)
        ownerNode->notifyLoadedSheetAndAllCriticalSubresources(m_didLoadErrorOccur);
}

void StyleSheetContents::notifyLoadedSheet(const CachedCSSStyleSheet* sheet)
{
    ASSERT(sheet);
    m_didLoadErrorOccur |= sheet->errorOccurred();
    m_didLoadErrorOccur |= !sheet->mimeTypeAllowedByNosniff();
}

void StyleSheetContents::startLoadingDynamicSheet()
{
    if (auto* owner = singleOwnerNode())
        owner->startLoadingDynamicSheet();
}

StyleSheetContents* StyleSheetContents::rootStyleSheet() const
{
    const StyleSheetContents* root = this;
    while (root->parentStyleSheet())
        root = root->parentStyleSheet();
    return const_cast<StyleSheetContents*>(root);
}

Node* StyleSheetContents::singleOwnerNode() const
{
    auto* root = rootStyleSheet();
    if (!root)
        return nullptr;
    if (!root->clientCount())
        return nullptr;
    ASSERT(root->clientCount() == 1);
    return root->m_clients[root->m_firstClientIndex]->ownerNode();
}

Document* StyleSheetContents::singleOwnerDocument() const
{
    auto* ownerNode = singleOwnerNode();
    return ownerNode ? &ownerNode->document() : nullptr;
}

static bool traverseRulesInVector(const Vector<Ref<StyleRuleBase>>& rules, NOESCAPE const Function<bool(const StyleRuleBase&)>& handler)
{
    for (auto& rule : rules) {
        if (handler(rule))
            return true;
        if (RefPtr styleRuleWithNesting = dynamicDowncast<StyleRuleWithNesting>(rule.ptr())) {
            if (traverseRulesInVector(styleRuleWithNesting->nestedRules(), handler))
                return true;
        }
        RefPtr groupRule = dynamicDowncast<StyleRuleGroup>(rule.get());
        if (!groupRule)
            continue;
        if (traverseRulesInVector(groupRule->childRules(), handler))
            return true;
    }
    return false;
}

bool StyleSheetContents::traverseRules(NOESCAPE const Function<bool(const StyleRuleBase&)>& handler) const
{
    for (auto& importRule : m_importRules) {
        if (handler(importRule))
            return true;
        RefPtr importedStyleSheet = importRule->styleSheet();
        if (importedStyleSheet && importedStyleSheet->traverseRules(handler))
            return true;
    }
    return traverseRulesInVector(m_childRules, handler);
}

bool StyleSheetContents::hasNestingRules() const
{
    if (m_hasNestingRulesCache)
        return *m_hasNestingRulesCache;

    m_hasNestingRulesCache = traverseRulesInVector(m_childRules, [&] (const auto& rule) {
        if (rule.isStyleRuleWithNesting())
            return true;
        if (rule.isNestedDeclarationsRule())
            return true;
        return false;
    });

    return *m_hasNestingRulesCache;
}

bool StyleSheetContents::traverseSubresources(NOESCAPE const Function<bool(const CachedResource&)>& handler) const
{
    return traverseRules([&] (const StyleRuleBase& rule) {
        switch (rule.type()) {
        case StyleRuleType::Style:
            return protect(protect(uncheckedDowncast<StyleRule>(rule))->properties())->traverseSubresources(handler);
        case StyleRuleType::StyleWithNesting:
            return protect(protect(uncheckedDowncast<StyleRuleWithNesting>(rule))->properties())->traverseSubresources(handler);
        case StyleRuleType::NestedDeclarations:
            return protect(protect(uncheckedDowncast<StyleRuleNestedDeclarations>(rule))->properties())->traverseSubresources(handler);
        case StyleRuleType::FontFace:
            return protect(protect(uncheckedDowncast<StyleRuleFontFace>(rule))->properties())->traverseSubresources(handler);
        case StyleRuleType::Import:
            if (RefPtr cachedResource = uncheckedDowncast<StyleRuleImport>(rule).cachedCSSStyleSheet())
                return handler(*cachedResource);
            return false;
        case StyleRuleType::CounterStyle:
            return m_parserContext.counterStyleAtRuleImageSymbolsEnabled;
        case StyleRuleType::Media:
        case StyleRuleType::Page:
        case StyleRuleType::Keyframes:
        case StyleRuleType::Namespace:
        case StyleRuleType::Charset:
        case StyleRuleType::Keyframe:
        case StyleRuleType::Supports:
        case StyleRuleType::LayerBlock:
        case StyleRuleType::LayerStatement:
        case StyleRuleType::Container:
        case StyleRuleType::FontFeatureValues:
        case StyleRuleType::FontFeatureValuesBlock:
        case StyleRuleType::FontPaletteValues:
        case StyleRuleType::Margin:
        case StyleRuleType::Property:
        case StyleRuleType::Scope:
        case StyleRuleType::StartingStyle:
        case StyleRuleType::ViewTransition:
        case StyleRuleType::PositionTry:
        case StyleRuleType::Function:
        case StyleRuleType::FunctionDeclarations:
        case StyleRuleType::EnvironmentMap:
            return false;
        };
        ASSERT_NOT_REACHED();
        return false;
    });
}

bool StyleSheetContents::subresourcesAllowReuse(CachePolicy cachePolicy, FrameLoader& loader) const
{
    RefPtr userContentProvider = loader.frame().userContentProvider();

    bool hasFailedOrExpiredResources = traverseSubresources([cachePolicy, userContentProvider, &loader](const CachedResource& resource) {
        if (resource.loadFailedOrCanceled())
            return true;
        // We can't revalidate subresources individually so don't use reuse the parsed sheet if they need revalidation.
        if (resource.makeRevalidationDecision(cachePolicy) != CachedResource::RevalidationDecision::No)
            return true;

#if ENABLE(CONTENT_EXTENSIONS)
        // If a cached subresource is blocked or made HTTPS by a content blocker, we cannot reuse the cached stylesheet.
        RefPtr page = loader.frame().page();
        RefPtr documentLoader = loader.documentLoader();
        if (page && documentLoader) {
            const auto& request = resource.resourceRequest();
            auto results = userContentProvider->processContentRuleListsForLoad(*page, request.url(), ContentExtensions::toResourceType(resource.type(), resource.resourceRequest().requester(), loader.frame().isMainFrame()), *documentLoader);
            if (results.shouldBlock() || results.summary.madeHTTPS)
                return true;
        }
#else
        UNUSED_PARAM(loader);
#endif

        return false;
    });
    return !hasFailedOrExpiredResources;
}

bool StyleSheetContents::isLoadingSubresources() const
{
    return traverseSubresources([](const CachedResource& resource) {
        return resource.isLoading();
    });
}

bool StyleSheetContents::mayDependOnBaseURL() const
{
    return traverseRules([&](const StyleRuleBase& rule) -> bool {
        switch (rule.type()) {
        case StyleRuleType::Style:
            return protect(protect(uncheckedDowncast<StyleRule>(rule))->properties())->mayDependOnBaseURL();
        case StyleRuleType::StyleWithNesting:
            return protect(protect(uncheckedDowncast<StyleRuleWithNesting>(rule))->properties())->mayDependOnBaseURL();
        case StyleRuleType::NestedDeclarations:
            return protect(protect(uncheckedDowncast<StyleRule>(rule))->properties())->mayDependOnBaseURL();
        case StyleRuleType::FontFace:
            return protect(protect(uncheckedDowncast<StyleRuleFontFace>(rule))->properties())->mayDependOnBaseURL();
#if ENABLE(SPATIAL_PORTAL)
        case StyleRuleType::EnvironmentMap:
            return protect(protect(uncheckedDowncast<StyleRuleEnvironmentMap>(rule))->properties())->mayDependOnBaseURL();
#else
        case StyleRuleType::EnvironmentMap:
            return false;
#endif
        case StyleRuleType::Import:
        case StyleRuleType::CounterStyle:
        case StyleRuleType::Media:
        case StyleRuleType::Page:
        case StyleRuleType::Keyframes:
        case StyleRuleType::Namespace:
        case StyleRuleType::Charset:
        case StyleRuleType::Keyframe:
        case StyleRuleType::Supports:
        case StyleRuleType::LayerBlock:
        case StyleRuleType::LayerStatement:
        case StyleRuleType::Container:
        case StyleRuleType::FontFeatureValues:
        case StyleRuleType::FontFeatureValuesBlock:
        case StyleRuleType::FontPaletteValues:
        case StyleRuleType::Margin:
        case StyleRuleType::Property:
        case StyleRuleType::Scope:
        case StyleRuleType::StartingStyle:
        case StyleRuleType::ViewTransition:
        case StyleRuleType::PositionTry:
        case StyleRuleType::Function:
        case StyleRuleType::FunctionDeclarations:
            return false;
        };
        ASSERT_NOT_REACHED();
        return false;
    });
}

StyleRuleImport* StyleSheetContents::ownerRule() const
{
    return m_ownerRule;
}

StyleSheetContents* StyleSheetContents::parentStyleSheet() const
{
    return m_ownerRule ? m_ownerRule->parentStyleSheet() : nullptr;
}

void StyleSheetContents::registerClient(CSSStyleSheet* sheet)
{
    ASSERT_WITH_SECURITY_IMPLICATION(!m_clients.contains(sheet));
    sheet->m_indexInContentsClients = m_clients.size();
    m_clients.append(sheet);
}

Vector<CSSStyleSheet*> StyleSheetContents::clients() const
{
    if (!m_unregisteredClientCount)
        return m_clients;
    Vector<CSSStyleSheet*> clients;
    clients.reserveInitialCapacity(clientCount());
    for (auto* client : m_clients) {
        if (client)
            clients.append(client);
    }
    return clients;
}

void StyleSheetContents::unregisterClient(CSSStyleSheet* sheet)
{
    // Many sheets can share one contents (every <style> element with the same text shares the cached contents), and they
    // often die together at one sweep (a removed document, a list of SVG icons). Finding each in the vector and removing
    // it would scan and move the rest every time, which is quadratic. Each client knows its slot instead; the slot is
    // cleared, and the vector is compacted once more than half of it is cleared (H5). The order stays the registration order.
    size_t index = sheet->m_indexInContentsClients;
    ASSERT_WITH_SECURITY_IMPLICATION(index < m_clients.size() && m_clients[index] == sheet);
    if (index >= m_clients.size() || m_clients[index] != sheet) [[unlikely]]
        return;

    if (index == m_clients.size() - 1) {
        m_clients.removeLast();
        while (!m_clients.isEmpty() && !m_clients.last()) {
            m_clients.removeLast();
            --m_unregisteredClientCount;
        }
    } else {
        m_clients[index] = nullptr;
        ++m_unregisteredClientCount;
    }
    while (m_firstClientIndex < m_clients.size() && !m_clients[m_firstClientIndex])
        ++m_firstClientIndex;

    if (m_clients.isEmpty()) {
        ASSERT(!m_unregisteredClientCount);
        m_firstClientIndex = 0;
        return;
    }
    if (m_unregisteredClientCount >= 16 && m_unregisteredClientCount > m_clients.size() / 2) {
        m_clients.removeAll(nullptr);
        for (size_t i = 0; i < m_clients.size(); ++i)
            m_clients[i]->m_indexInContentsClients = i;
        m_unregisteredClientCount = 0;
        m_firstClientIndex = 0;
    }
}

void StyleSheetContents::addedToMemoryCache()
{
    ASSERT(isCacheable());
    ++m_inMemoryCacheCount;
}

void StyleSheetContents::removedFromMemoryCache()
{
    ASSERT(m_inMemoryCacheCount);
    ASSERT(isCacheable());
    --m_inMemoryCacheCount;
}

void StyleSheetContents::shrinkToFit()
{
    m_importRules.shrinkToFit();
    m_childRules.shrinkToFit();
}

} // namespace WebCore
