/*
 * Copyright (C) 2010 Google Inc. All rights reserved.
 * Copyright (C) 2015-2026 Apple Inc. All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions
 * are met:
 * 1.  Redistributions of source code must retain the above copyright
 *     notice, this list of conditions and the following disclaimer.
 * 2.  Redistributions in binary form must reproduce the above copyright
 *     notice, this list of conditions and the following disclaimer in the
 *     documentation and/or other materials provided with the distribution.
 *
 * THIS SOFTWARE IS PROVIDED BY APPLE INC. AND ITS CONTRIBUTORS ``AS IS'' AND ANY
 * EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED
 * WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
 * DISCLAIMED. IN NO EVENT SHALL APPLE INC. OR ITS CONTRIBUTORS BE LIABLE FOR ANY
 * DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES
 * (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES;
 * LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON
 * ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS
 * SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

#include "config.h"
#include "InspectorCSSAgent.h"

#include "CSSComputedStyleDeclaration.h"
#include "CSSGroupingRule.h"
#include "CSSImportRule.h"
#include "CSSKeyframeRule.h"
#include "CSSKeyframesRule.h"
#include "CSSKeywordColor.h"
#include "CSSNestedDeclarations.h"
#include "CSSParserContext.h"
#include "CSSProperty.h"
#include "CSSPropertyNames.h"
#include "CSSPropertyParserConsumer+Color.h"
#include "CSSPropertyParserConsumer+Easing.h"
#include "CSSPropertyParserConsumer+Image.h"
#include "CSSPropertyParserConsumer+Shapes.h"
#include "CSSPropertyParserState.h"
#include "CSSPropertyParsing.h"
#include "CSSPropertySourceData.h"
#include "CSSRule.h"
#include "CSSRuleList.h"
#include "CSSStyleProperties.h"
#include "CSSStyleRule.h"
#include "CSSStyleSheet.h"
#include "CSSValueKeywords.h"
#include "CharacterData.h"
#include "CommonAtomStrings.h"
#include "ContainerNodeInlines.h"
#include "ContentSecurityPolicy.h"
#include "ElementChildIteratorInlines.h"
#include "ElementRareData.h"
#include "EventTarget.h"
#include "FontCache.h"
#include "HTMLHeadElement.h"
#include "HTMLHtmlElement.h"
#include "HTMLSlotElement.h"
#include "HTMLStyleElement.h"
#include "InspectorDOMAgent.h"
#include "InspectorFontData.h"
#include "InspectorHistory.h"
#include "InspectorIdentifierRegistry.h"
#include "InspectorPageAgent.h"
#include "InstrumentingAgents.h"
#include "LocalDOMWindow.h"
#include "LocalFrameInlines.h"
#include "Node.h"
#include "NodeList.h"
#include "PageInspectorController.h"
#include "PseudoElement.h"
#include "RenderFlexibleBox.h"
#include "RenderGrid.h"
#include "RenderStyleConstants.h"
#include "RenderTextControlSingleLine.h"
#include "SVGStyleElement.h"
#include "ShadowRoot.h"
#include "StyleDocumentScope.h"
#include "StyleProperties.h"
#include "StylePropertyShorthand.h"
#include "StyleResolver.h"
#include "StyleRule.h"
#include "StyleScope.h"
#include "StyleSheetContents.h"
#include "StyleSheetList.h"
#include "TypedElementDescendantIteratorInlines.h"
#include <JavaScriptCore/InspectorProtocolObjects.h>
#include <wtf/Borrow.h>
#include <wtf/Ref.h>
#include <wtf/TZoneMallocInlines.h>
#include <wtf/Vector.h>
#include <wtf/text/CString.h>
#include <wtf/text/MakeString.h>

namespace WebCore {

using namespace Inspector;

WTF_MAKE_TZONE_ALLOCATED_IMPL(InspectorCSSAgent);

InspectorCSSAgent::InspectorCSSAgent(PageAgentContext& context)
    : InspectorAgentBase("CSS"_s, context)
    , m_frontendDispatcher(makeUniqueRef<CSSFrontendDispatcher>(context.frontendRouter))
    , m_backendDispatcher(CSSBackendDispatcher::create(protect(context.backendDispatcher), this))
    , m_inspectedPage(context.inspectedPage)
    , m_nodesWithPendingLayoutFlagsChangeDispatchTimer(*this, &InspectorCSSAgent::nodesWithPendingLayoutFlagsChangeDispatchTimerFired)
{
}

InspectorCSSAgent::~InspectorCSSAgent() = default;

void InspectorCSSAgent::didCreateFrontendAndBackend()
{
    Ref { m_instrumentingAgents.get() }->setPersistentCSSAgent(this);
}

void InspectorCSSAgent::willDestroyFrontendAndBackend(Inspector::DisconnectReason)
{
    Ref { m_instrumentingAgents.get() }->setPersistentCSSAgent(nullptr);
    std::ignore = disable();
}

void InspectorCSSAgent::reset()
{
    // FIXME: Should we be resetting on main frame navigations?
    m_idToInspectorStyleSheet.clear();
    m_cssStyleSheetToInspectorStyleSheet.clear();
    m_nodeToInspectorStyleSheet.clear();
    m_documentToInspectorStyleSheet.clear();
    m_documentToKnownCSSStyleSheets.clear();
    m_lastLayoutFlagsForNode.clear();
    m_nodesWithPendingLayoutFlagsChange.clear();
    if (m_nodesWithPendingLayoutFlagsChangeDispatchTimer.isActive())
        m_nodesWithPendingLayoutFlagsChangeDispatchTimer.stop();
    m_layoutContextTypeChangedMode = Inspector::Protocol::CSS::LayoutContextTypeChangedMode::Observed;
    resetPseudoStates();
}

Inspector::Protocol::ErrorStringOr<void> InspectorCSSAgent::enable()
{
    Ref agents = m_instrumentingAgents.get();
    if (agents->enabledCSSAgent() == this)
        return { };

    agents->setEnabledCSSAgent(this);

    if (CheckedPtr domAgent = agents->persistentDOMAgent()) {
        for (Ref document : domAgent->documents())
            activeStyleSheetsUpdated(document);
    }

    return { };
}

Inspector::Protocol::ErrorStringOr<void> InspectorCSSAgent::disable()
{
    Ref { m_instrumentingAgents.get() }->setEnabledCSSAgent(nullptr);

    reset();

    return { };
}

void InspectorCSSAgent::documentDetached(Document& document)
{
    Vector<CSSStyleSheet*> emptyList;
    setActiveStyleSheetsForDocument(document, emptyList);

    m_documentToKnownCSSStyleSheets.remove(document);
    m_documentToInspectorStyleSheet.remove(document);
    m_documentsWithForcedPseudoStates.remove(document);
}

void InspectorCSSAgent::fontDataChanged()
{
    if (m_suppressFontDataChanged)
        return;
    m_suppressFontDataChanged = true;
    m_frontendDispatcher->fontDataChanged();
}

void InspectorCSSAgent::mediaQueryResultChanged()
{
    m_frontendDispatcher->mediaQueryResultChanged();
}

void InspectorCSSAgent::activeStyleSheetsUpdated(Document& document)
{
    Vector<CSSStyleSheet*> cssStyleSheets;
    collectAllDocumentStyleSheets(document, cssStyleSheets);

    setActiveStyleSheetsForDocument(document, cssStyleSheets);
}

void InspectorCSSAgent::didMutateStyleSheet(CSSStyleSheet& styleSheet, StyleSheetMutation mutation)
{
    if (RefPtr inspectorStyleSheet = m_cssStyleSheetToInspectorStyleSheet.get(&styleSheet))
        inspectorStyleSheet->pageStyleSheetDidMutate(mutation);
}

void InspectorCSSAgent::setActiveStyleSheetsForDocument(Document& document, Vector<CSSStyleSheet*>& activeStyleSheets)
{
    HashSet<CSSStyleSheet*>& previouslyKnownActiveStyleSheets = m_documentToKnownCSSStyleSheets.add(document, HashSet<CSSStyleSheet*>()).iterator->value;

    HashSet<CSSStyleSheet*> removedStyleSheets(previouslyKnownActiveStyleSheets);
    Vector<CSSStyleSheet*> addedStyleSheets;
    for (auto& activeStyleSheet : borrow(activeStyleSheets)) {
        if (removedStyleSheets.contains(activeStyleSheet))
            removedStyleSheets.remove(activeStyleSheet);
        else
            addedStyleSheets.append(activeStyleSheet);
    }

    for (RefPtr cssStyleSheet : removedStyleSheets) {
        previouslyKnownActiveStyleSheets.remove(cssStyleSheet);
        if (RefPtr<InspectorStyleSheet> inspectorStyleSheet = m_cssStyleSheetToInspectorStyleSheet.get(cssStyleSheet)) {
            if (m_idToInspectorStyleSheet.contains(inspectorStyleSheet->id())) {
                auto id = unbindStyleSheet(inspectorStyleSheet.get());
                m_frontendDispatcher->styleSheetRemoved(id);
            }
        }
    }

    for (RefPtr cssStyleSheet : addedStyleSheets) {
        previouslyKnownActiveStyleSheets.add(cssStyleSheet);
        if (!m_cssStyleSheetToInspectorStyleSheet.contains(cssStyleSheet)) {
            Ref inspectorStyleSheet = bindStyleSheet(cssStyleSheet);
            if (auto header = inspectorStyleSheet->buildObjectForStyleSheetInfo())
                m_frontendDispatcher->styleSheetAdded(header.releaseNonNull());
        }
    }
}

bool InspectorCSSAgent::forcePseudoState(const Element& element, CSSSelector::PseudoClass pseudoClass)
{
    if (m_nodeIdToForcedPseudoState.isEmpty())
        return false;

    CheckedPtr domAgent = Ref { m_instrumentingAgents.get() }->persistentDOMAgent();
    if (!domAgent)
        return false;

    auto nodeId = domAgent->boundNodeId(&element);
    if (!nodeId)
        return false;

    return m_nodeIdToForcedPseudoState.get(nodeId).contains(pseudoClass);
}

std::optional<Inspector::Protocol::CSS::PseudoId> InspectorCSSAgent::protocolValueForPseudoElementType(PseudoElementType pseudoElementType)
{
    switch (pseudoElementType) {
    case PseudoElementType::FirstLine:
        return Inspector::Protocol::CSS::PseudoId::FirstLine;
    case PseudoElementType::FirstLetter:
        return Inspector::Protocol::CSS::PseudoId::FirstLetter;
    case PseudoElementType::GrammarError:
        return Inspector::Protocol::CSS::PseudoId::GrammarError;
    case PseudoElementType::Marker:
        return Inspector::Protocol::CSS::PseudoId::Marker;
    case PseudoElementType::Backdrop:
        return Inspector::Protocol::CSS::PseudoId::Backdrop;
    case PseudoElementType::Before:
        return Inspector::Protocol::CSS::PseudoId::Before;
    case PseudoElementType::After:
        return Inspector::Protocol::CSS::PseudoId::After;
    case PseudoElementType::Selection:
        return Inspector::Protocol::CSS::PseudoId::Selection;
    case PseudoElementType::Highlight:
        return Inspector::Protocol::CSS::PseudoId::Highlight;
    case PseudoElementType::SpellingError:
        return Inspector::Protocol::CSS::PseudoId::SpellingError;
    case PseudoElementType::TargetText:
        return Inspector::Protocol::CSS::PseudoId::TargetText;
    case PseudoElementType::Checkmark:
        return Inspector::Protocol::CSS::PseudoId::Checkmark;
    case PseudoElementType::PickerIcon:
        return Inspector::Protocol::CSS::PseudoId::PickerIcon;
    case PseudoElementType::ViewTransition:
        return Inspector::Protocol::CSS::PseudoId::ViewTransition;
    case PseudoElementType::ViewTransitionGroup:
        return Inspector::Protocol::CSS::PseudoId::ViewTransitionGroup;
    case PseudoElementType::ViewTransitionImagePair:
        return Inspector::Protocol::CSS::PseudoId::ViewTransitionImagePair;
    case PseudoElementType::ViewTransitionOld:
        return Inspector::Protocol::CSS::PseudoId::ViewTransitionOld;
    case PseudoElementType::ViewTransitionNew:
        return Inspector::Protocol::CSS::PseudoId::ViewTransitionNew;
    case PseudoElementType::WebKitResizer:
        return Inspector::Protocol::CSS::PseudoId::WebKitResizer;
    case PseudoElementType::WebKitScrollbar:
        return Inspector::Protocol::CSS::PseudoId::WebKitScrollbar;
    case PseudoElementType::WebKitScrollbarThumb:
        return Inspector::Protocol::CSS::PseudoId::WebKitScrollbarThumb;
    case PseudoElementType::WebKitScrollbarButton:
        return Inspector::Protocol::CSS::PseudoId::WebKitScrollbarButton;
    case PseudoElementType::WebKitScrollbarTrack:
        return Inspector::Protocol::CSS::PseudoId::WebKitScrollbarTrack;
    case PseudoElementType::WebKitScrollbarTrackPiece:
        return Inspector::Protocol::CSS::PseudoId::WebKitScrollbarTrackPiece;
    case PseudoElementType::WebKitScrollbarCorner:
        return Inspector::Protocol::CSS::PseudoId::WebKitScrollbarCorner;
    case PseudoElementType::InternalWritingSuggestions:
        return { };

    default:
        ASSERT_NOT_REACHED();
        return { };
    }
}

static std::optional<Inspector::Protocol::CSS::PseudoId> protocolValueForUserAgentPartName(const AtomString& partName)
{
    if (partName == "placeholder"_s)
        return Inspector::Protocol::CSS::PseudoId::Placeholder;
    if (partName == "file-selector-button"_s)
        return Inspector::Protocol::CSS::PseudoId::FileSelectorButton;
    return std::nullopt;
}

Inspector::Protocol::ErrorStringOr<std::tuple<RefPtr<JSON::ArrayOf<Inspector::Protocol::CSS::RuleMatch>>, RefPtr<JSON::ArrayOf<Inspector::Protocol::CSS::PseudoIdMatches>>, RefPtr<JSON::ArrayOf<Inspector::Protocol::CSS::InheritedStyleEntry>>, RefPtr<JSON::ArrayOf<Inspector::Protocol::CSS::CSSRule>>, RefPtr<JSON::ArrayOf<Inspector::Protocol::CSS::CSSRule>>>> InspectorCSSAgent::getMatchedStylesForNode(Inspector::Protocol::DOM::NodeId nodeId, std::optional<bool>&& includePseudo, std::optional<bool>&& includeInherited, std::optional<bool>&& includeKeyframes)
{
    Inspector::Protocol::ErrorString errorString;

    RefPtr element = elementForId(errorString, nodeId);
    if (!element)
        return makeUnexpected(errorString);

    if (!element->isConnected())
        return makeUnexpected("Element for given nodeId was not connected to DOM tree."_s);

    RefPtr originalElement = element;
    auto elementPseudoId = element->pseudoElementIdentifier();
    if (elementPseudoId) {
        element = downcast<PseudoElement>(*element).hostElement();
        if (!element)
            return makeUnexpected("Missing parent of pseudo-element node for given nodeId"_s);
    }

    // Matched rules.
    Ref styleResolver = element->styleResolver();
    auto matchedRules = styleResolver->pseudoStyleRulesForElement(element, elementPseudoId, Style::Resolver::AllCSSRules);

    // The @function rules that the rules shown in Web Inspector call.
    InspectorFunctionRulesCollector functionRulesCollector;
    functionRulesCollector.addFunctionsCalledByRules(*element, matchedRules);
    if (RefPtr styledElement = dynamicDowncast<StyledElement>(*element); styledElement && styledElement->inlineStyle())
        functionRulesCollector.addFunctionsCalledByDeclarations(*element, protect(*styledElement->inlineStyle()), Style::ScopeOrdinal::Element);
    auto matchedCSSRules = buildArrayForMatchedRuleList(matchedRules, styleResolver, *element);
    RefPtr<JSON::ArrayOf<Inspector::Protocol::CSS::PseudoIdMatches>> pseudoElements;
    RefPtr<JSON::ArrayOf<Inspector::Protocol::CSS::InheritedStyleEntry>> inherited;

    if (!originalElement->isPseudoElement()) {
        if (!includePseudo || *includePseudo) {
            pseudoElements = JSON::ArrayOf<Inspector::Protocol::CSS::PseudoIdMatches>::create();
            for (auto pseudoElementType : allPseudoElementTypes) {
                // `*::marker` selectors are only applicable to elements with `display: list-item`.
                if (pseudoElementType == PseudoElementType::Marker && !protect(element->computedStyle())->isListItemType())
                    continue;

                if (pseudoElementType == PseudoElementType::Backdrop && !element->isInTopLayer())
                    continue;

                if (pseudoElementType == PseudoElementType::ViewTransition && (!element->document().activeViewTransition() || element != element->document().documentElement()))
                    continue;

                auto pseudoElementIdentifier = Style::PseudoElementIdentifier { pseudoElementType };

                // FIXME: Add named view transition pseudo-element support to Web Inspector. (webkit.org/b/283951)
                if (isNamedViewTransitionPseudoElement(pseudoElementIdentifier))
                    continue;

                if (auto protocolPseudoId = protocolValueForPseudoElementType(pseudoElementType)) {
                    auto matchedRules = styleResolver->pseudoStyleRulesForElement(element, pseudoElementType, Style::Resolver::AllCSSRules);
                    functionRulesCollector.addFunctionsCalledByRules(*element, matchedRules);
                    if (!matchedRules.isEmpty()) {
                        auto matches = Inspector::Protocol::CSS::PseudoIdMatches::create()
                            .setPseudoId(protocolPseudoId.value())
                            .setMatches(buildArrayForMatchedRuleList(matchedRules, styleResolver, *element))
                            .release();
                        if (!includeKeyframes || *includeKeyframes) {
                            if (CheckedPtr pseudoComputedStyle = element->computedStyle(pseudoElementIdentifier))
                                matches->setKeyframes(buildArrayForKeyframes(*element, *pseudoComputedStyle));
                        }
                        pseudoElements->addItem(WTF::move(matches));
                    }
                }
            }

            if (RefPtr userAgentShadowRoot = element->userAgentShadowRoot()) {
                HashSet<AtomString> seenUserAgentParts;
                for (Ref descendant : descendantsOfType<Element>(*userAgentShadowRoot)) {
                    auto& partName = descendant->userAgentPart();
                    if (partName.isEmpty() || !seenUserAgentParts.add(partName).isNewEntry)
                        continue;

                    auto protocolPseudoId = protocolValueForUserAgentPartName(partName);
                    if (!protocolPseudoId)
                        continue;

                    Ref descendantStyleResolver = descendant->styleResolver();
                    if (auto* extensionStyleSheets = descendantStyleResolver->document().extensionStyleSheetsIfExists())
                        descendantStyleResolver->inspectorCSSOMWrappers().collectDocumentWrappers(*extensionStyleSheets);
                    descendantStyleResolver->inspectorCSSOMWrappers().collectScopeWrappers(protect(Style::Scope::forNode(*element)));
                    auto partMatchedRules = descendantStyleResolver->styleRulesForElement(descendant.ptr(), Style::Resolver::AllCSSRules);
                    functionRulesCollector.addFunctionsCalledByRules(descendant, partMatchedRules);
                    if (partMatchedRules.isEmpty())
                        continue;

                    auto matches = Inspector::Protocol::CSS::PseudoIdMatches::create()
                        .setPseudoId(*protocolPseudoId)
                        .setMatches(buildArrayForMatchedRuleList(partMatchedRules, descendantStyleResolver, descendant.get()))
                        .release();
                    pseudoElements->addItem(WTF::move(matches));
                }
            }
        }
    }

    if (!includeInherited || *includeInherited) {
        inherited = JSON::ArrayOf<Inspector::Protocol::CSS::InheritedStyleEntry>::create();
        CheckedPtr domAgent = protect(m_instrumentingAgents)->persistentDOMAgent();
        for (RefPtr ancestor = originalElement->parentElementInComposedTree(); ancestor; ancestor = ancestor->parentElementInComposedTree()) {
            Ref parentStyleResolver = ancestor->styleResolver();
            auto parentMatchedRules = parentStyleResolver->styleRulesForElement(ancestor.get(), Style::Resolver::AllCSSRules);
            functionRulesCollector.addFunctionsCalledByRules(*ancestor, parentMatchedRules, InspectorFunctionRulesCollector::OnlyInheritedProperties::Yes);
            if (RefPtr styledAncestor = dynamicDowncast<StyledElement>(*ancestor); styledAncestor && styledAncestor->inlineStyle())
                functionRulesCollector.addFunctionsCalledByDeclarations(*ancestor, protect(*styledAncestor->inlineStyle()), Style::ScopeOrdinal::Element, InspectorFunctionRulesCollector::OnlyInheritedProperties::Yes);
            auto entry = Inspector::Protocol::CSS::InheritedStyleEntry::create()
                .setMatchedCSSRules(buildArrayForMatchedRuleList(parentMatchedRules, styleResolver, *ancestor))
                .release();
            entry->setNodeId(domAgent->pushNodePathToFrontend(ancestor.get()));
            if (RefPtr styledElement = dynamicDowncast<StyledElement>(*ancestor); styledElement && protect(styledElement->cssomStyle())->length()) {
                Ref styleSheet = asInspectorStyleSheet(*styledElement);
                entry->setInlineStyle(styleSheet->buildObjectForStyle(protect(styleSheet->styleForId(InspectorCSSId(styleSheet->id(), 0)))));
            }
            inherited->addItem(WTF::move(entry));
        }
    }

    RefPtr<JSON::ArrayOf<Inspector::Protocol::CSS::CSSRule>> keyframes;
    if (!includeKeyframes || *includeKeyframes) {
        if (CheckedPtr elementComputedStyle = element->computedStyle(elementPseudoId))
            keyframes = buildArrayForKeyframes(*element, *elementComputedStyle);
    }

    RefPtr<JSON::ArrayOf<Inspector::Protocol::CSS::CSSRule>> functionRules;
    if (auto functionDeclarationsRules = functionRulesCollector.functionDeclarationsRules(); !functionDeclarationsRules.isEmpty()) {
        functionRules = JSON::ArrayOf<Inspector::Protocol::CSS::CSSRule>::create();
        for (auto& rule : functionDeclarationsRules) {
            if (auto rulePayload = buildObjectForRule(rule.ptr()))
                functionRules->addItem(rulePayload.releaseNonNull());
        }
    }

    return { { WTF::move(matchedCSSRules), WTF::move(pseudoElements), WTF::move(inherited), WTF::move(keyframes), WTF::move(functionRules) } };
}

Inspector::Protocol::ErrorStringOr<std::tuple<RefPtr<Inspector::Protocol::CSS::CSSStyle> /* inlineStyle */, RefPtr<Inspector::Protocol::CSS::CSSStyle> /* attributesStyle */>> InspectorCSSAgent::getInlineStylesForNode(Inspector::Protocol::DOM::NodeId nodeId)
{
    Inspector::Protocol::ErrorString errorString;

    RefPtr element = elementForId(errorString, nodeId);
    if (!element)
        return makeUnexpected(errorString);

    RefPtr styledElement = dynamicDowncast<StyledElement>(*element);
    if (!styledElement)
        return { { nullptr, nullptr } };

    Ref styleSheet = asInspectorStyleSheet(*styledElement);
    return { { styleSheet->buildObjectForStyle(protect(&styledElement->cssomStyle())), buildObjectForAttributesStyle(*styledElement) } };
}

Inspector::Protocol::ErrorStringOr<Ref<JSON::ArrayOf<Inspector::Protocol::CSS::CSSComputedStyleProperty>>> InspectorCSSAgent::getComputedStyleForNode(Inspector::Protocol::DOM::NodeId nodeId)
{
    Inspector::Protocol::ErrorString errorString;

    RefPtr element = elementForId(errorString, nodeId);
    if (!element)
        return makeUnexpected(errorString);

    if (!element->isConnected())
        return makeUnexpected("Element for given nodeId was not connected to DOM tree."_s);

    auto computedStyleInfo = CSSComputedStyleDeclaration::create(*element, CSSComputedStyleDeclaration::AllowVisited::Yes);
    auto inspectorStyle = InspectorStyle::create(InspectorCSSId(), WTF::move(computedStyleInfo), nullptr);
    return inspectorStyle->buildArrayForComputedStyle();
}

Inspector::Protocol::ErrorStringOr<std::tuple<Ref<Inspector::Protocol::CSS::Font>, RefPtr<JSON::ArrayOf<Inspector::Protocol::CSS::Font>>, RefPtr<JSON::ArrayOf<Inspector::Protocol::CSS::CharacterRange>>>> InspectorCSSAgent::getFontDataForNode(Inspector::Protocol::DOM::NodeId nodeId)
{
    Inspector::Protocol::ErrorString errorString;
    RefPtr node = nodeForId(errorString, nodeId);
    if (!node)
        return makeUnexpected(errorString);

    auto result = getFontData(*node);
    if (!result)
        return makeUnexpected("Rendered font data is temporarily unavailable."_s);

    m_suppressFontDataChanged = false;
    return { { WTF::move(result->primaryFont), WTF::move(result->renderedFonts), WTF::move(result->missingCharacterRanges) } };
}

Inspector::Protocol::ErrorStringOr<Ref<JSON::ArrayOf<Inspector::Protocol::CSS::CSSStyleSheetHeader>>> InspectorCSSAgent::getAllStyleSheets()
{
    auto headers = JSON::ArrayOf<Inspector::Protocol::CSS::CSSStyleSheetHeader>::create();

    Vector<InspectorStyleSheet*> inspectorStyleSheets;
    collectAllStyleSheets(inspectorStyleSheets);
    for (RefPtr inspectorStyleSheet : inspectorStyleSheets) {
        if (auto header = inspectorStyleSheet->buildObjectForStyleSheetInfo())
            headers->addItem(header.releaseNonNull());
    }

    return headers;
}

void InspectorCSSAgent::collectAllStyleSheets(Vector<InspectorStyleSheet*>& result)
{
    Vector<CSSStyleSheet*> cssStyleSheets;
    if (CheckedPtr domAgent = Ref { m_instrumentingAgents.get() }->persistentDOMAgent()) {
        for (Ref document : domAgent->documents())
            collectAllDocumentStyleSheets(document, cssStyleSheets);
    }

    for (RefPtr cssStyleSheet : cssStyleSheets)
        result.append(&bindStyleSheet(cssStyleSheet));
}

void InspectorCSSAgent::collectAllDocumentStyleSheets(Document& document, Vector<CSSStyleSheet*>& result)
{
    auto cssStyleSheets = document.styleScope().activeStyleSheetsForInspector();
    for (auto& cssStyleSheet : borrow(cssStyleSheets))
        collectStyleSheets(cssStyleSheet.ptr(), result);
}

void InspectorCSSAgent::collectStyleSheets(CSSStyleSheet* styleSheet, Vector<CSSStyleSheet*>& result)
{
    result.append(styleSheet);

    for (unsigned i = 0, size = styleSheet->length(); i < size; ++i) {
        if (RefPtr rule = dynamicDowncast<CSSImportRule>(styleSheet->item(i))) {
            if (RefPtr importedStyleSheet = rule->styleSheet())
                collectStyleSheets(importedStyleSheet, result);
        }
    }
}

Inspector::Protocol::ErrorStringOr<Ref<Inspector::Protocol::CSS::CSSStyleSheetBody>> InspectorCSSAgent::getStyleSheet(const Inspector::Protocol::CSS::StyleSheetId& styleSheetId)
{
    Inspector::Protocol::ErrorString errorString;

    RefPtr inspectorStyleSheet = assertStyleSheetForId(errorString, styleSheetId);
    if (!inspectorStyleSheet)
        return makeUnexpected(errorString);

    auto styleSheet = inspectorStyleSheet->buildObjectForStyleSheet();
    if (!styleSheet)
        return makeUnexpected("Internal error: missing style sheet"_s);

    return styleSheet.releaseNonNull();
}

Inspector::Protocol::ErrorStringOr<String> InspectorCSSAgent::getStyleSheetText(const Inspector::Protocol::CSS::StyleSheetId& styleSheetId)
{
    Inspector::Protocol::ErrorString errorString;

    RefPtr inspectorStyleSheet = assertStyleSheetForId(errorString, styleSheetId);
    if (!inspectorStyleSheet)
        return makeUnexpected(errorString);

    auto text = inspectorStyleSheet->text();
    if (text.hasException())
        return makeUnexpected(InspectorDOMAgent::toErrorString(text.releaseException()));

    return text.releaseReturnValue();
}

Inspector::Protocol::ErrorStringOr<void> InspectorCSSAgent::setStyleSheetText(const Inspector::Protocol::CSS::StyleSheetId& styleSheetId, const String& text)
{
    Inspector::Protocol::ErrorString errorString;

    RefPtr inspectorStyleSheet = assertStyleSheetForId(errorString, styleSheetId);
    if (!inspectorStyleSheet)
        return makeUnexpected(errorString);

    CheckedPtr domAgent = Ref { m_instrumentingAgents.get() }->persistentDOMAgent();
    if (!domAgent)
        return makeUnexpected("DOM domain must be enabled"_s);

    auto result = domAgent->history()->perform(makeUnique<SetStyleSheetTextAction>(inspectorStyleSheet, text));
    if (result.hasException())
        return makeUnexpected(InspectorDOMAgent::toErrorString(result.releaseException()));

    return { };
}

Inspector::Protocol::ErrorStringOr<Ref<Inspector::Protocol::CSS::CSSStyle>> InspectorCSSAgent::setStyleText(Ref<JSON::Object>&& styleIdMoveIn, const String& text)
{
    const Ref styleId = WTF::move(styleIdMoveIn);
    Inspector::Protocol::ErrorString errorString;

    InspectorCSSId compoundId(styleId);
    ASSERT(!compoundId.isEmpty());

    RefPtr inspectorStyleSheet = assertStyleSheetForId(errorString, compoundId.styleSheetId());
    if (!inspectorStyleSheet)
        return makeUnexpected(errorString);

    CheckedPtr domAgent = Ref { m_instrumentingAgents.get() }->persistentDOMAgent();
    if (!domAgent)
        return makeUnexpected("DOM domain must be enabled"_s);

    auto performResult = domAgent->history()->perform(makeUnique<SetStyleTextAction>(inspectorStyleSheet, compoundId, text));
    if (performResult.hasException())
        return makeUnexpected(InspectorDOMAgent::toErrorString(performResult.releaseException()));

    return inspectorStyleSheet->buildObjectForStyle(protect(inspectorStyleSheet->styleForId(compoundId)));
}

Inspector::Protocol::ErrorStringOr<Ref<Inspector::Protocol::CSS::CSSRule>> InspectorCSSAgent::setRuleSelector(Ref<JSON::Object>&& ruleIdMoveIn, const String& selector)
{
    const Ref ruleId = WTF::move(ruleIdMoveIn);
    Inspector::Protocol::ErrorString errorString;

    InspectorCSSId compoundId(ruleId);
    ASSERT(!compoundId.isEmpty());

    RefPtr inspectorStyleSheet = assertStyleSheetForId(errorString, compoundId.styleSheetId());
    if (!inspectorStyleSheet)
        return makeUnexpected(errorString);

    CheckedPtr domAgent = Ref { m_instrumentingAgents.get() }->persistentDOMAgent();
    if (!domAgent)
        return makeUnexpected("DOM domain must be enabled"_s);

    auto performResult = domAgent->history()->perform(makeUnique<SetRuleHeaderTextAction>(inspectorStyleSheet, compoundId, selector));
    if (performResult.hasException())
        return makeUnexpected(InspectorDOMAgent::toErrorString(performResult.releaseException()));

    auto rule = inspectorStyleSheet->buildObjectForRule(protect(inspectorStyleSheet->ruleForId(compoundId)));
    if (!rule)
        return makeUnexpected("Internal error: missing style sheet"_s);

    return rule.releaseNonNull();
}

Inspector::Protocol::ErrorStringOr<Ref<Inspector::Protocol::CSS::Grouping>> InspectorCSSAgent::setGroupingHeaderText(Ref<JSON::Object>&& ruleId, const String& headerText)
{
    Inspector::Protocol::ErrorString errorString;

    InspectorCSSId compoundId(WTF::move(ruleId));
    ASSERT(!compoundId.isEmpty());

    RefPtr inspectorStyleSheet = assertStyleSheetForId(errorString, compoundId.styleSheetId());
    if (!inspectorStyleSheet)
        return makeUnexpected(errorString);

    CheckedPtr domAgent = Ref { m_instrumentingAgents.get() }->persistentDOMAgent();
    if (!domAgent)
        return makeUnexpected("DOM domain must be enabled"_s);

    auto performResult = domAgent->history()->perform(makeUnique<SetRuleHeaderTextAction>(inspectorStyleSheet, compoundId, headerText));
    if (performResult.hasException())
        return makeUnexpected(InspectorDOMAgent::toErrorString(performResult.releaseException()));

    if (auto rule = inspectorStyleSheet->buildObjectForGrouping(protect(inspectorStyleSheet->ruleForId(compoundId))))
        return rule.releaseNonNull();

    ASSERT_NOT_REACHED();
    return makeUnexpected("Internal error: missing grouping payload"_s);
}


Inspector::Protocol::ErrorStringOr<Inspector::Protocol::CSS::StyleSheetId> InspectorCSSAgent::createStyleSheet(const Inspector::Protocol::Network::FrameId& frameId)
{
    Inspector::Protocol::ErrorString errorString;

    RefPtr frame = protect(m_inspectedPage->inspectorController().identifierRegistry())->assertFrame(errorString, frameId);
    if (!frame)
        return makeUnexpected(errorString);

    CheckedPtr document = frame->document();
    if (!document)
        return makeUnexpected("Missing document of frame for given frameId"_s);

    RefPtr inspectorStyleSheet = createInspectorStyleSheetForDocument(*document);
    if (!inspectorStyleSheet)
        return makeUnexpected("Could not create style sheet for document of frame for given frameId"_s);

    return inspectorStyleSheet->id();
}

InspectorStyleSheet* InspectorCSSAgent::createInspectorStyleSheetForDocument(Document& document)
{
    if (!document.isHTMLDocument() && !document.isSVGDocument())
        return nullptr;

    auto styleElement = HTMLStyleElement::create(document);
    styleElement->setAttributeWithoutSynchronization(HTMLNames::typeAttr, cssContentTypeAtom());

    RefPtr<ContainerNode> targetNode;
    // HEAD is absent in ImageDocuments, for example.
    if (RefPtr head = document.head())
        targetNode = WTF::move(head);
    else if (RefPtr body = document.bodyOrFrameset())
        targetNode = WTF::move(body);
    else
        return nullptr;

    // Inserting this <style> into the document will trigger activeStyleSheetsUpdated
    // and we will create an InspectorStyleSheet for this <style>'s CSSStyleSheet.
    // Set this flag, so when we create it, we put it into the via inspector map.
    m_creatingViaInspectorStyleSheet = true;
    InlineStyleOverrideScope overrideScope(document);
    auto appendResult = targetNode->appendChild(styleElement);
    document.styleScope().flushPendingUpdate();
    m_creatingViaInspectorStyleSheet = false;
    if (appendResult.hasException())
        return nullptr;

    auto iterator = m_documentToInspectorStyleSheet.find(document);
    ASSERT(iterator != m_documentToInspectorStyleSheet.end());
    if (iterator == m_documentToInspectorStyleSheet.end())
        return nullptr;

    auto& inspectorStyleSheetsForDocument = iterator->value;
    ASSERT(!inspectorStyleSheetsForDocument.isEmpty());
    if (inspectorStyleSheetsForDocument.isEmpty())
        return nullptr;

    return inspectorStyleSheetsForDocument.last().ptr();
}

Inspector::Protocol::ErrorStringOr<Ref<Inspector::Protocol::CSS::CSSRule>> InspectorCSSAgent::addRule(const Inspector::Protocol::CSS::StyleSheetId& styleSheetId, const String& selector)
{
    Inspector::Protocol::ErrorString errorString;

    RefPtr inspectorStyleSheet = assertStyleSheetForId(errorString, styleSheetId);
    if (!inspectorStyleSheet)
        return makeUnexpected(errorString);

    CheckedPtr domAgent = Ref { m_instrumentingAgents.get() }->persistentDOMAgent();
    if (!domAgent)
        return makeUnexpected("DOM domain must be enabled"_s);

    auto action = makeUnique<AddRuleAction>(inspectorStyleSheet, selector);
    auto& rawAction = *action;
    InspectorCSSId newRuleId;
    auto performResult = domAgent->history()->perform(WTF::move(action), [&] {
        newRuleId = rawAction.newRuleId();
    });
    if (performResult.hasException())
        return makeUnexpected(InspectorDOMAgent::toErrorString(performResult.releaseException()));

    auto rule = inspectorStyleSheet->buildObjectForRule(protect(inspectorStyleSheet->ruleForId(newRuleId)));
    if (!rule)
        return makeUnexpected("Internal error: missing style sheet"_s);

    return rule.releaseNonNull();
}

Inspector::Protocol::ErrorStringOr<std::tuple<Ref<JSON::ArrayOf<Inspector::Protocol::CSS::CSSPropertyInfo>>, Ref<JSON::ArrayOf<String> /* colors */>>> InspectorCSSAgent::getSupportedCSSProperties()
{
    return buildSupportedCSSProperties(protect(m_inspectedPage->settings()));
}

std::tuple<Ref<JSON::ArrayOf<Inspector::Protocol::CSS::CSSPropertyInfo>>, Ref<JSON::ArrayOf<String> /* colors */>> InspectorCSSAgent::buildSupportedCSSProperties(const Settings& settings)
{
    auto cssProperties = JSON::ArrayOf<Inspector::Protocol::CSS::CSSPropertyInfo>::create();

    // Create a CSSParserContext with the page's settings for keyword validation.
    auto parserContext = CSSParserContext { settings };

    auto appendFunctions = [&](JSON::ArrayOf<String>& values, std::span<const CSSValueID> functionIDs) {
        for (auto functionID : functionIDs)
            values.addItem(makeString(nameString(functionID), "()"_s).releaseImpl());
    };

    const auto enabledImageFunctions = CSSPropertyParserHelpers::enabledImageFunctions(parserContext);
    const auto enabledEasingFunctions = CSSPropertyParserHelpers::enabledEasingFunctions(parserContext);
    const auto enabledBasicShapeFunctions = CSSPropertyParserHelpers::enabledBasicShapeFunctions(parserContext);

    for (auto propertyID : allCSSProperties()) {
        if (!isExposed(propertyID, &settings))
            continue;

        auto property = Inspector::Protocol::CSS::CSSPropertyInfo::create()
            .setName(nameString(propertyID))
            .release();

        auto aliases = CSSProperty::aliasesForProperty(propertyID);
        if (!aliases.isEmpty()) {
            auto aliasesArray = JSON::ArrayOf<String>::create();
            for (auto& alias : borrow(aliases))
                aliasesArray->addItem(alias.impl());
            property->setAliases(WTF::move(aliasesArray));
        }

        auto shorthand = shorthandForProperty(propertyID);
        if (shorthand.length()) {
            auto longhands = JSON::ArrayOf<String>::create();
            for (auto longhand : shorthand) {
                if (isExposed(longhand, &settings))
                    longhands->addItem(nameString(longhand).impl());
            }
            if (longhands->length())
                property->setLonghands(WTF::move(longhands));
        }

        auto values = JSON::ArrayOf<String>::create();
        HashSet<CSSValueID> keywordValues;

        if (CSSPropertyParsing::isKeywordFastPathEligibleStyleProperty(propertyID)) {
            auto propertyParserState = CSS::PropertyParserState {
                .context = parserContext,
            };
            for (auto valueID : allCSSValueKeywords()) {
                if (CSSPropertyParsing::isKeywordValidForStyleProperty(propertyID, valueID, propertyParserState)) {
                    values->addItem(nameString(valueID).impl());
                    keywordValues.add(valueID);
                }
            }
        }
        for (auto valueID : CSSProperty::validKeywordsForProperty(propertyID)) {
            if (CSSProperty::isKeywordValidForPropertyValues(propertyID, valueID, parserContext) && keywordValues.add(valueID).isNewEntry)
                values->addItem(nameString(valueID).impl());
        }

        auto valueTypes = CSSProperty::valueTypesForProperty(propertyID);
        if (valueTypes.containsAny({ CSSPropertyValueType::Image, CSSPropertyValueType::URL }))
            values->addItem("url()"_s);
        if (valueTypes.contains(CSSPropertyValueType::Image))
            appendFunctions(values, enabledImageFunctions);
        if (valueTypes.contains(CSSPropertyValueType::EasingFunction))
            appendFunctions(values, enabledEasingFunctions);
        if (valueTypes.contains(CSSPropertyValueType::BasicShape))
            appendFunctions(values, enabledBasicShapeFunctions);
        if (valueTypes.contains(CSSPropertyValueType::Calc))
            values->addItem("calc()"_s);
        for (auto& function : CSSProperty::functionsForProperty(propertyID, parserContext))
            values->addItem(function.impl());

        if (values->length())
            property->setValues(WTF::move(values));

        if (CSSProperty::isInheritedProperty(propertyID))
            property->setInherited(true);

        if (valueTypes.contains(CSSPropertyValueType::Color) || CSSProperty::isColorProperty(propertyID))
            property->setIsColorAware(true);

        if (valueTypes.contains(CSSPropertyValueType::EasingFunction))
            property->setIsEasingAware(true);

        cssProperties->addItem(WTF::move(property));
    }

    auto colors = JSON::ArrayOf<String>::create();
    for (auto valueID : allCSSValueKeywords()) {
        if (CSS::isColorKeyword(valueID) && CSSPropertyParserHelpers::isColorKeywordAllowed(valueID, parserContext))
            colors->addItem(nameString(valueID).impl());
    }
    appendFunctions(colors, CSSPropertyParserHelpers::enabledColorFunctions(parserContext));

    return { WTF::move(cssProperties), WTF::move(colors) };
}

Ref<JSON::ArrayOf<String>> InspectorCSSAgent::systemFontFamilyNames()
{
    auto fontFamilyNames = JSON::ArrayOf<String>::create();

    Vector<String> systemFontFamilies = protect(FontCache::forCurrentThread())->systemFontFamilies();
    for (const auto& familyName : borrow(systemFontFamilies))
        fontFamilyNames->addItem(familyName.impl());

    return fontFamilyNames;
}

Inspector::Protocol::ErrorStringOr<Ref<JSON::ArrayOf<String>>> InspectorCSSAgent::getSupportedSystemFontFamilyNames()
{
    return systemFontFamilyNames();
}

Inspector::Protocol::ErrorStringOr<void> InspectorCSSAgent::forcePseudoState(Inspector::Protocol::DOM::NodeId nodeId, Ref<JSON::Array>&& forcedPseudoClassesMoveIn)
{
    const Ref forcedPseudoClasses = WTF::move(forcedPseudoClassesMoveIn);
    Inspector::Protocol::ErrorString errorString;

    CheckedPtr domAgent = Ref { m_instrumentingAgents.get() }->persistentDOMAgent();
    if (!domAgent)
        return makeUnexpected("DOM domain must be enabled"_s);

    RefPtr element = domAgent->assertElement(errorString, nodeId);
    if (!element)
        return makeUnexpected(errorString);

    PseudoClassHashSet forcedPseudoClassesToSet;
    for (const auto& pseudoClassValue : forcedPseudoClasses.get()) {
        String pseudoClassString = pseudoClassValue->asString();
        if (!pseudoClassString)
            return makeUnexpected("Unexpected non-string value in given forcedPseudoClasses"_s);

        auto pseudoClass = Inspector::Protocol::Helpers::parseEnumValueFromString<Inspector::Protocol::CSS::ForceablePseudoClass>(pseudoClassString);
        if (!pseudoClass)
            return makeUnexpected(makeString("Unknown forcedPseudoClass: "_s, pseudoClassString));

        switch (*pseudoClass) {
        case Inspector::Protocol::CSS::ForceablePseudoClass::Active:
            forcedPseudoClassesToSet.add(CSSSelector::PseudoClass::Active);
            break;

        case Inspector::Protocol::CSS::ForceablePseudoClass::Hover:
            forcedPseudoClassesToSet.add(CSSSelector::PseudoClass::Hover);
            break;

        case Inspector::Protocol::CSS::ForceablePseudoClass::Focus:
            forcedPseudoClassesToSet.add(CSSSelector::PseudoClass::Focus);
            break;

        case Inspector::Protocol::CSS::ForceablePseudoClass::FocusVisible:
            forcedPseudoClassesToSet.add(CSSSelector::PseudoClass::FocusVisible);
            break;

        case Inspector::Protocol::CSS::ForceablePseudoClass::FocusWithin:
            forcedPseudoClassesToSet.add(CSSSelector::PseudoClass::FocusWithin);
            break;

        case Inspector::Protocol::CSS::ForceablePseudoClass::Target:
            forcedPseudoClassesToSet.add(CSSSelector::PseudoClass::Target);
            break;

        case Inspector::Protocol::CSS::ForceablePseudoClass::Visited:
            forcedPseudoClassesToSet.add(CSSSelector::PseudoClass::Visited);
            break;
        }
    }

    Ref document = element->document();
    if (!forcedPseudoClassesToSet.isEmpty()) {
        m_nodeIdToForcedPseudoState.set(nodeId, WTF::move(forcedPseudoClassesToSet));
        m_documentsWithForcedPseudoStates.add(document.get());
    } else {
        if (!m_nodeIdToForcedPseudoState.remove(nodeId))
            return { };
        if (m_nodeIdToForcedPseudoState.isEmpty())
            m_documentsWithForcedPseudoStates.clear();
    }

    protect(document->styleScope())->didChangeStyleSheetEnvironment();

    return { };
}

std::optional<InspectorCSSAgent::LayoutFlag> InspectorCSSAgent::layoutFlagContextType(RenderObject* renderer)
{
    if (auto* renderFlexibleBox = dynamicDowncast<RenderFlexibleBox>(renderer)) {
        // Subclasses of RenderFlexibleBox (sliders, etc.) should not be considered flex containers,
        // as it is an internal implementation detail.
        if (renderFlexibleBox->isFlexibleBoxImpl())
            return std::nullopt;
        return InspectorCSSAgent::LayoutFlag::Flex;
    }
    if (CheckedPtr renderGrid = dynamicDowncast<RenderGrid>(renderer)) {
        if (renderGrid->isSubgrid())
            return InspectorCSSAgent::LayoutFlag::Subgrid;
        if (renderGrid->isGridLanes())
            return InspectorCSSAgent::LayoutFlag::GridLanes;
        return InspectorCSSAgent::LayoutFlag::Grid;
    }
    return std::nullopt;
}

bool InspectorCSSAgent::layoutFlagsContainLayoutContextType(OptionSet<LayoutFlag> layoutFlags)
{
    return layoutFlags.containsAny({
        InspectorCSSAgent::LayoutFlag::Flex,
        InspectorCSSAgent::LayoutFlag::Grid,
        InspectorCSSAgent::LayoutFlag::Subgrid,
        InspectorCSSAgent::LayoutFlag::GridLanes,
    });
}

static bool hasJSEventListener(Node& node)
{
    if (const auto* eventTargetData = node.eventTargetData()) {
        for (const auto& type : eventTargetData->eventListenerMap.eventTypes()) {
            for (const auto& listener : node.eventListeners(type)) {
                if (listener->callback().type() == EventListener::JSEventListenerType)
                    return true;
            }
        }
    }

    return false;
}

static bool isSlotElementWithAssignedNodes(Node& node)
{
    if (RefPtr slotElement = dynamicDowncast<HTMLSlotElement>(node)) {
        if (const auto* assignedNodes = slotElement->assignedNodes()) {
            for (const auto& assignedNode : *assignedNodes) {
                if (assignedNode)
                    return true;
            }
        }
    }
    return false;
}

OptionSet<InspectorCSSAgent::LayoutFlag> InspectorCSSAgent::layoutFlagsForNode(Node& node)
{
    CheckedPtr renderer = node.renderer();

    OptionSet<LayoutFlag> layoutFlags;

    if (renderer) {
        layoutFlags.add(InspectorCSSAgent::LayoutFlag::Rendered);

        if (is<Document>(node)) {
            // We display document scrollability on the document element's node in the frontend. Other browsers show
            // scrollability on document.scrollingElement(), but that makes it impossible to see when both the document
            // and the <body> are scrollable in quirks mode.
        } else if (is<HTMLHtmlElement>(node)) {
            if (CheckedPtr frameView = protect(node.document())->view()) {
                if (frameView->isScrollable())
                    layoutFlags.add(InspectorCSSAgent::LayoutFlag::Scrollable);
            }
        } else if (CheckedPtr renderBox = dynamicDowncast<RenderBox>(*renderer)) {
            if (renderBox->canBeScrolledAndHasScrollableArea() && !is<RenderTextControlSingleLine>(*renderBox))
                layoutFlags.add(InspectorCSSAgent::LayoutFlag::Scrollable);
        }
    }

    if (auto contextType = layoutFlagContextType(renderer))
        layoutFlags.add(*contextType);

    if (hasJSEventListener(node))
        layoutFlags.add(InspectorCSSAgent::LayoutFlag::Event);

    if (node.assignedSlot())
        layoutFlags.add(InspectorCSSAgent::LayoutFlag::SlotAssigned);

    if (isSlotElementWithAssignedNodes(node))
        layoutFlags.add(InspectorCSSAgent::LayoutFlag::SlotFilled);

    return layoutFlags;
}

RefPtr<JSON::ArrayOf<String /* Inspector::Protocol::CSS::LayoutFlag */>> InspectorCSSAgent::protocolLayoutFlags(OptionSet<LayoutFlag> layoutFlags)
{
    if (layoutFlags.isEmpty())
        return nullptr;

    auto protocolLayoutFlags = JSON::ArrayOf<String /* Inspector::Protocol::CSS::LayoutFlag */>::create();
    if (layoutFlags.contains(InspectorCSSAgent::LayoutFlag::Rendered))
        protocolLayoutFlags->addItem(Inspector::Protocol::Helpers::getEnumConstantValue(Inspector::Protocol::CSS::LayoutFlag::Rendered).impl());
    if (layoutFlags.contains(InspectorCSSAgent::LayoutFlag::Scrollable))
        protocolLayoutFlags->addItem(Inspector::Protocol::Helpers::getEnumConstantValue(Inspector::Protocol::CSS::LayoutFlag::Scrollable).impl());
    if (layoutFlags.contains(InspectorCSSAgent::LayoutFlag::Flex))
        protocolLayoutFlags->addItem(Inspector::Protocol::Helpers::getEnumConstantValue(Inspector::Protocol::CSS::LayoutFlag::Flex).impl());
    if (layoutFlags.contains(InspectorCSSAgent::LayoutFlag::Grid))
        protocolLayoutFlags->addItem(Inspector::Protocol::Helpers::getEnumConstantValue(Inspector::Protocol::CSS::LayoutFlag::Grid).impl());
    if (layoutFlags.contains(InspectorCSSAgent::LayoutFlag::Subgrid))
        protocolLayoutFlags->addItem(Inspector::Protocol::Helpers::getEnumConstantValue(Inspector::Protocol::CSS::LayoutFlag::Subgrid).impl());
    if (layoutFlags.contains(InspectorCSSAgent::LayoutFlag::GridLanes))
        protocolLayoutFlags->addItem(Inspector::Protocol::Helpers::getEnumConstantValue(Inspector::Protocol::CSS::LayoutFlag::GridLanes).impl());
    if (layoutFlags.contains(InspectorCSSAgent::LayoutFlag::Event))
        protocolLayoutFlags->addItem(Inspector::Protocol::Helpers::getEnumConstantValue(Inspector::Protocol::CSS::LayoutFlag::Event).impl());
    if (layoutFlags.contains(InspectorCSSAgent::LayoutFlag::SlotAssigned))
        protocolLayoutFlags->addItem(Inspector::Protocol::Helpers::getEnumConstantValue(Inspector::Protocol::CSS::LayoutFlag::SlotAssigned).impl());
    if (layoutFlags.contains(InspectorCSSAgent::LayoutFlag::SlotFilled))
        protocolLayoutFlags->addItem(Inspector::Protocol::Helpers::getEnumConstantValue(Inspector::Protocol::CSS::LayoutFlag::SlotFilled).impl());
    return protocolLayoutFlags;
}

RefPtr<JSON::ArrayOf<String /* Inspector::Protocol::CSS::LayoutFlag */>> InspectorCSSAgent::protocolLayoutFlagsForNode(Node& node)
{
    auto layoutFlags = layoutFlagsForNode(node);
    if (!layoutFlags.isEmpty())
        m_lastLayoutFlagsForNode.set(node, layoutFlags);
    return protocolLayoutFlags(layoutFlags);
}

static void pushChildrenNodesToFrontendIfLayoutFlagIsRelevant(InspectorDOMAgent& domAgent, ContainerNode& node)
{
    for (auto& child : childrenOfType<Element>(node))
        pushChildrenNodesToFrontendIfLayoutFlagIsRelevant(domAgent, child);
    
    if (InspectorCSSAgent::layoutFlagContextType(protect(node.renderer())))
        domAgent.pushNodeToFrontend(&node);
}

Inspector::Protocol::ErrorStringOr<void> InspectorCSSAgent::setLayoutContextTypeChangedMode(Inspector::Protocol::CSS::LayoutContextTypeChangedMode mode)
{
    if (m_layoutContextTypeChangedMode == mode)
        return { };
    
    m_layoutContextTypeChangedMode = mode;
    
    if (mode == Inspector::Protocol::CSS::LayoutContextTypeChangedMode::All) {
        Ref agents = m_instrumentingAgents.get();
    CheckedPtr domAgent = agents->persistentDOMAgent();
        if (!domAgent)
            return makeUnexpected("DOM domain must be enabled"_s);

        for (Ref document : domAgent->documents())
            pushChildrenNodesToFrontendIfLayoutFlagIsRelevant(*domAgent, document);
    }
    
    return { };
}

void InspectorCSSAgent::didChangeRendererForDOMNode(Node& node)
{
    nodeHasLayoutFlagsChange(node);
}

void InspectorCSSAgent::didAddEventListener(EventTarget& target)
{
    if (auto* node = dynamicDowncast<Node>(target))
        nodeHasLayoutFlagsChange(*node);
}
void InspectorCSSAgent::willRemoveEventListener(EventTarget& target)
{
    if (auto* node = dynamicDowncast<Node>(target))
        nodeHasLayoutFlagsChange(*node);
}

void InspectorCSSAgent::didChangeAssignedSlot(Node& slotable)
{
    nodeHasLayoutFlagsChange(slotable);
}

void InspectorCSSAgent::didChangeAssignedNodes(Element& slotElement)
{
    ASSERT(is<HTMLSlotElement>(slotElement));
    nodeHasLayoutFlagsChange(slotElement);
}

void InspectorCSSAgent::characterDataModified(CharacterData& characterData)
{
    if (characterData.isConnected() && characterData.isTextNode())
        fontDataChanged();
}

void InspectorCSSAgent::nodeHasLayoutFlagsChange(Node& node)
{
    m_nodesWithPendingLayoutFlagsChange.add(node);
    if (!m_nodesWithPendingLayoutFlagsChangeDispatchTimer.isActive())
        m_nodesWithPendingLayoutFlagsChangeDispatchTimer.startOneShot(0_s);
}

void InspectorCSSAgent::nodesWithPendingLayoutFlagsChangeDispatchTimerFired()
{
    Ref agents = m_instrumentingAgents.get();
    CheckedPtr domAgent = agents->persistentDOMAgent();
    if (!domAgent)
        return;

    for (Ref node : std::exchange(m_nodesWithPendingLayoutFlagsChange, { })) {
        auto layoutFlags = layoutFlagsForNode(node);
        auto lastLayoutFlags = m_lastLayoutFlagsForNode.get(node);
        if (lastLayoutFlags == layoutFlags)
            continue;

        auto nodeId = domAgent->boundNodeId(node.ptr());
        auto nodeWasPushedToFrontend = false;
        if (!nodeId && m_layoutContextTypeChangedMode == Inspector::Protocol::CSS::LayoutContextTypeChangedMode::All && layoutFlagsContainLayoutContextType(layoutFlags)) {
            // FIXME: <https://webkit.org/b/189687> Preserve DOM.NodeId if a node is removed and re-added
            nodeId = domAgent->identifierForNode(node);
            nodeWasPushedToFrontend = nodeId;
        }
        if (!nodeId)
            continue;

        m_lastLayoutFlagsForNode.set(node, layoutFlags);
        if (!nodeWasPushedToFrontend)
            m_frontendDispatcher->nodeLayoutFlagsChanged(nodeId, protocolLayoutFlags(layoutFlags));
    }
}

InspectorStyleSheetForInlineStyle& InspectorCSSAgent::asInspectorStyleSheet(StyledElement& element)
{
    auto it = m_nodeToInspectorStyleSheet.find(&element);
    if (it != m_nodeToInspectorStyleSheet.end())
        return it->value;

    String newStyleSheetId = String::number(m_lastStyleSheetId);
    ++m_lastStyleSheetId;
    auto inspectorStyleSheet = InspectorStyleSheetForInlineStyle::create(protect(m_inspectedPage->inspectorController().identifierRegistry()), newStyleSheetId, element, Inspector::Protocol::CSS::StyleSheetOrigin::Author, this);
    m_idToInspectorStyleSheet.set(newStyleSheetId, inspectorStyleSheet.copyRef());
    return m_nodeToInspectorStyleSheet.set(&element, WTF::move(inspectorStyleSheet)).iterator->value;
}

RefPtr<Element> InspectorCSSAgent::elementForId(Inspector::Protocol::ErrorString& errorString, Inspector::Protocol::DOM::NodeId nodeId)
{
    Ref agents = m_instrumentingAgents.get();
    CheckedPtr domAgent = agents->persistentDOMAgent();
    if (!domAgent) {
        errorString = "DOM domain must be enabled"_s;
        return nullptr;
    }

    return domAgent->assertElement(errorString, nodeId);
}

RefPtr<Node> InspectorCSSAgent::nodeForId(Inspector::Protocol::ErrorString& errorString, Inspector::Protocol::DOM::NodeId nodeId)
{
    Ref agents = m_instrumentingAgents.get();
    CheckedPtr domAgent = agents->persistentDOMAgent();
    if (!domAgent) {
        errorString = "DOM domain must be enabled"_s;
        return nullptr;
    }

    return domAgent->assertNode(errorString, nodeId);
}

String InspectorCSSAgent::unbindStyleSheet(InspectorStyleSheet* inspectorStyleSheet)
{
    String id = inspectorStyleSheet->id();
    m_idToInspectorStyleSheet.remove(id);
    if (inspectorStyleSheet->pageStyleSheet())
        m_cssStyleSheetToInspectorStyleSheet.remove(inspectorStyleSheet->pageStyleSheet());
    return id;
}

InspectorStyleSheet& InspectorCSSAgent::bindStyleSheet(CSSStyleSheet* styleSheet)
{
    auto it = m_cssStyleSheetToInspectorStyleSheet.find(styleSheet);
    if (it != m_cssStyleSheetToInspectorStyleSheet.end())
        return it->value;

    auto id = String::number(m_lastStyleSheetId++);
    RefPtr document = styleSheet->ownerDocument();
    Ref inspectorStyleSheet = InspectorStyleSheet::create(protect(m_inspectedPage->inspectorController().identifierRegistry()), id, styleSheet, detectOrigin(styleSheet, document), InspectorDOMAgent::documentURLString(document), this);
    m_idToInspectorStyleSheet.set(id, inspectorStyleSheet);
    if (m_creatingViaInspectorStyleSheet && document)
        m_documentToInspectorStyleSheet.add(document.releaseNonNull(), Vector<Ref<InspectorStyleSheet>>()).iterator->value.append(inspectorStyleSheet);
    return m_cssStyleSheetToInspectorStyleSheet.set(styleSheet, WTF::move(inspectorStyleSheet)).iterator->value;
}

InspectorStyleSheet* InspectorCSSAgent::assertStyleSheetForId(Inspector::Protocol::ErrorString& errorString, const String& styleSheetId)
{
    auto it = m_idToInspectorStyleSheet.find(styleSheetId);
    if (it == m_idToInspectorStyleSheet.end()) {
        errorString = "Missing style sheet for given styleSheetId"_s;
        return nullptr;
    }
    return it->value.ptr();
}

Inspector::Protocol::CSS::StyleSheetOrigin InspectorCSSAgent::detectOrigin(CSSStyleSheet* pageStyleSheet, Document* ownerDocument)
{
    if (m_creatingViaInspectorStyleSheet)
        return Inspector::Protocol::CSS::StyleSheetOrigin::Inspector;

    if (pageStyleSheet) {
        // Constructable stylesheets (`new CSSStyleSheet()`, used via `adoptedStyleSheets`)
        // have no owner node and no href, so guard against them before applying the
        // ownerNode/href heuristic for user-agent stylesheets.
        if (pageStyleSheet->wasConstructedByJS())
            return Inspector::Protocol::CSS::StyleSheetOrigin::Author;

        if (!pageStyleSheet->ownerNode() && pageStyleSheet->href().isEmpty())
            return Inspector::Protocol::CSS::StyleSheetOrigin::UserAgent;

        if (pageStyleSheet->contents().isUserStyleSheet())
            return Inspector::Protocol::CSS::StyleSheetOrigin::User;
    }

    if (!ownerDocument)
        return Inspector::Protocol::CSS::StyleSheetOrigin::Author;

    auto iterator = m_documentToInspectorStyleSheet.find(*ownerDocument);
    if (iterator != m_documentToInspectorStyleSheet.end()) {
        for (auto& inspectorStyleSheet : iterator->value) {
            if (pageStyleSheet == inspectorStyleSheet->pageStyleSheet())
                return Inspector::Protocol::CSS::StyleSheetOrigin::Inspector;
        }
    }

    return Inspector::Protocol::CSS::StyleSheetOrigin::Author;
}

RefPtr<Inspector::Protocol::CSS::CSSRule> InspectorCSSAgent::buildObjectForRule(const StyleRule* styleRule, Style::Resolver& styleResolver, Element& element)
{
    ASSERT(element.isConnected());

    if (!styleRule)
        return nullptr;

    // StyleRules returned by Style::Resolver::styleRulesForElement lack parent pointers since that infomation is not cheaply available.
    // Since the inspector wants to walk the parent chain, we construct the full wrappers here.
    if (auto* extensionStyleSheets = styleResolver.document().extensionStyleSheetsIfExists())
        styleResolver.inspectorCSSOMWrappers().collectDocumentWrappers(*extensionStyleSheets);
    styleResolver.inspectorCSSOMWrappers().collectScopeWrappers(protect(Style::Scope::forNode(element)));

    // Possiblity of :host styles if this element has a shadow root.
    if (RefPtr shadowRoot = element.shadowRoot())
        styleResolver.inspectorCSSOMWrappers().collectScopeWrappers(protect(shadowRoot->styleScope()));

    // ::slotted() rules that match a slotted element live in the shadow tree it is slotted into.
    for (RefPtr slot = element.assignedSlot(); slot; slot = slot->assignedSlot())
        styleResolver.inspectorCSSOMWrappers().collectScopeWrappers(protect(Style::Scope::forNode(*slot)));

    // ::part() rules that match an element in a shadow tree live in an ancestor host's scope.
    for (RefPtr host = element.shadowHost(); host; host = host->shadowHost())
        styleResolver.inspectorCSSOMWrappers().collectScopeWrappers(protect(Style::Scope::forNode(*host)));

    if (RefPtr cssomWrapper = styleResolver.inspectorCSSOMWrappers().getWrapperForStyleRuleInSheets(styleRule))
        return buildObjectForRule(cssomWrapper.get());

    RefPtr nestedDeclarationsWrapper = styleResolver.inspectorCSSOMWrappers().getWrapperForNestedDeclarationsRuleInSheets(styleRule);
    return buildObjectForRule(nestedDeclarationsWrapper.get());
}

RefPtr<Inspector::Protocol::CSS::CSSRule> InspectorCSSAgent::buildObjectForRule(CSSRule* rule)
{
    if (!rule)
        return nullptr;

    ASSERT(rule->parentStyleSheet());
    return protect(bindStyleSheet(protect(rule->parentStyleSheet())))->buildObjectForRule(rule);
}

Ref<JSON::ArrayOf<Inspector::Protocol::CSS::RuleMatch>> InspectorCSSAgent::buildArrayForMatchedRuleList(const Vector<Style::MatchedStyleRule>& matchedRules, Style::Resolver& styleResolver, Element& element)
{
    auto result = JSON::ArrayOf<Inspector::Protocol::CSS::RuleMatch>::create();

    for (auto& matchedRule : borrow(matchedRules)) {
        RefPtr ruleObject = buildObjectForRule(protect(matchedRule.rule).ptr(), styleResolver, element);
        if (!ruleObject)
            continue;

        auto matchingSelectors = JSON::ArrayOf<int>::create();
        matchingSelectors->addItem(static_cast<int>(matchedRule.selectorListIndex));

        auto match = Inspector::Protocol::CSS::RuleMatch::create()
            .setRule(ruleObject.releaseNonNull())
            .setMatchingSelectors(WTF::move(matchingSelectors))
            .release();
        result->addItem(WTF::move(match));
    }

    return result;
}

Ref<JSON::ArrayOf<Inspector::Protocol::CSS::CSSRule>> InspectorCSSAgent::buildArrayForKeyframes(Element& element, const Style::ComputedStyle& computedStyle)
{
    auto result = JSON::ArrayOf<Inspector::Protocol::CSS::CSSRule>::create();

    if (computedStyle.animations().isInitial())
        return result;

    HashSet<Ref<CSSKeyframesRule>> seenKeyframesRules;
    for (auto& animation : computedStyle.animations().usedValues()) {
        auto keyframesName = animation.name().tryKeyframesName();
        if (!keyframesName || keyframesName->name.isEmpty())
            continue;

        CheckedPtr styleScope = Style::Scope::forOrdinal(element, keyframesName->scopeOrdinal);
        if (!styleScope)
            continue;

        Ref styleResolver = styleScope->resolver();
        RefPtr styleRule = styleResolver->keyframesRuleForName(keyframesName->name);
        if (!styleRule)
            continue;

        auto& wrappers = styleResolver->inspectorCSSOMWrappers();
        if (auto* extensionStyleSheets = styleResolver->document().extensionStyleSheetsIfExists())
            wrappers.collectDocumentWrappers(*extensionStyleSheets);
        wrappers.collectScopeWrappers(*styleScope);

        RefPtr keyframesRule = wrappers.getWrapperForKeyframesRuleInSheets(styleRule.get());
        if (!keyframesRule || !seenKeyframesRules.add(*keyframesRule).isNewEntry)
            continue;

        for (unsigned i = 0; i < keyframesRule->length(); ++i) {
            if (auto protocolKeyframe = buildObjectForRule(protect(keyframesRule->item(i))))
                result->addItem(protocolKeyframe.releaseNonNull());
        }
    }

    return result;
}

RefPtr<Inspector::Protocol::CSS::CSSStyle> InspectorCSSAgent::buildObjectForAttributesStyle(StyledElement& element)
{
    RefPtr presentationalHintStyle = element.presentationalHintStyle();
    if (!presentationalHintStyle)
        return nullptr;

    auto mutableStyle = presentationalHintStyle->mutableCopy();

    auto inspectorStyle = InspectorStyle::create(InspectorCSSId(), mutableStyle->ensureCSSStyleProperties(), nullptr);
    return inspectorStyle->buildObjectForStyle();
}

void InspectorCSSAgent::didInsertDOMNode(Node& node)
{
    if (RefPtr parent = node.parentNode(); parent && parent->isConnected() && (is<Element>(node) || is<Text>(node)))
        fontDataChanged();
}

void InspectorCSSAgent::didRemoveDOMNode(Node& node)
{
    if (node.isConnected() && (is<Element>(node) || is<Text>(node)))
        fontDataChanged();
}

void InspectorCSSAgent::didRemoveDOMNode(Node& node, Inspector::Protocol::DOM::NodeId nodeId)
{
    // This can be called in response to GC.
    m_nodeIdToForcedPseudoState.remove(nodeId);

    if (RefPtr sheet = m_nodeToInspectorStyleSheet.take(&node))
        m_idToInspectorStyleSheet.remove(sheet->id());
}

void InspectorCSSAgent::willDestroyDOMNode(Node& node)
{
    if (node.isConnected() && is<Text>(node))
        fontDataChanged();
}

void InspectorCSSAgent::didModifyDOMAttr(Element& element)
{
    if (RefPtr sheet = m_nodeToInspectorStyleSheet.get(&element))
        sheet->didModifyElementAttribute();

    if (element.isConnected())
        fontDataChanged();
}

void InspectorCSSAgent::didRemoveDOMAttr(Element& element)
{
    if (element.isConnected())
        fontDataChanged();
}

void InspectorCSSAgent::didInvalidateStyleAttr(Element& element)
{
    if (element.isConnected())
        fontDataChanged();
}

void InspectorCSSAgent::styleSheetChanged(InspectorStyleSheet* styleSheet)
{
    m_frontendDispatcher->styleSheetChanged(styleSheet->id());
}

void InspectorCSSAgent::resetPseudoStates()
{
    for (Ref document : m_documentsWithForcedPseudoStates)
        protect(document->styleScope())->didChangeStyleSheetEnvironment();

    m_nodeIdToForcedPseudoState.clear();
    m_documentsWithForcedPseudoStates.clear();
}

} // namespace WebCore
