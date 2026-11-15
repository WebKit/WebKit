/*
 * Copyright (C) 2026 Apple Inc. All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions
 * are met:
 * 1. Redistributions of source code must retain the above copyright
 *    notice, this list of conditions and the following disclaimer.
 * 2. Redistributions in binary form must reproduce the above copyright
 *    notice, this list of conditions and the following disclaimer in the
 *    documentation and/or other materials provided with the distribution.
 *
 * THIS SOFTWARE IS PROVIDED BY APPLE INC. ``AS IS'' AND ANY
 * EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
 * IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR
 * PURPOSE ARE DISCLAIMED.  IN NO EVENT SHALL APPLE INC. OR
 * CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL,
 * EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO,
 * PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR
 * PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY
 * OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
 * OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

#include "config.h"
#include "FrameCSSAgent.h"

#include "CSSComputedStyleDeclaration.h"
#include "CSSGroupingRule.h"
#include "CSSImportRule.h"
#include "CSSKeyframeRule.h"
#include "CSSKeyframesRule.h"
#include "CSSNestedDeclarations.h"
#include "CSSParserContext.h"
#include "CSSProperty.h"
#include "CSSPropertyNames.h"
#include "CSSPropertyParserState.h"
#include "CSSPropertyParsing.h"
#include "CSSRule.h"
#include "CSSStyleRule.h"
#include "CSSStyleSheet.h"
#include "CSSValueKeywords.h"
#include "CharacterData.h"
#include "CommonAtomStrings.h"
#include "ContainerNodeInlines.h"
#include "ContentSecurityPolicy.h"
#include "Document.h"
#include "DocumentInlines.h"
#include "DocumentPage.h"
#include "ElementAncestorIteratorInlines.h"
#include "ExtensionStyleSheets.h"
#include "FrameDOMAgent.h"
#include "HTMLHeadElement.h"
#include "HTMLSlotElement.h"
#include "HTMLStyleElement.h"
#include "InspectorDOMAgent.h"
#include "InspectorFontData.h"
#include "InspectorHistory.h"
#include "InspectorIdentifierRegistry.h"
#include "InstrumentingAgents.h"
#include "LocalFrame.h"
#include "LocalFrameInlines.h"
#include "Node.h"
#include "Page.h"
#include "PageInspectorController.h"
#include "PseudoElement.h"
#include "PseudoElementIdentifier.h"
#include "RenderStyleConstants.h"
#include "SelectorChecker.h"
#include "StyleDisplay.h"
#include "StyleComputedStyleBase+GettersInlines.h"
#include "StyleDocumentScope.h"
#include "StyleProperties.h"
#include "StylePropertyShorthand.h"
#include "StyleResolver.h"
#include "StyleRule.h"
#include "StyleScope.h"
#include "StyleSheetContents.h"
#include "StyledElement.h"
#include "TypedElementDescendantIteratorInlines.h"
#include <JavaScriptCore/InspectorFrontendDispatchers.h>
#include <JavaScriptCore/InspectorProtocolObjects.h>
#include <wtf/TZoneMallocInlines.h>

namespace WebCore {

WTF_MAKE_TZONE_ALLOCATED_IMPL(FrameCSSAgent);

NODELETE static std::optional<Inspector::Protocol::CSS::PseudoId> protocolValueForPseudoElementType(PseudoElementType pseudoElementType)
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

FrameCSSAgent::FrameCSSAgent(FrameAgentContext& context)
    : InspectorAgentBase("CSS"_s, context)
    , m_frontendDispatcher(makeUniqueRef<Inspector::CSSFrontendDispatcher>(context.frontendRouter))
    , m_backendDispatcher(Inspector::CSSBackendDispatcher::create(Ref { context.backendDispatcher }, this))
    , m_inspectedFrame(context.inspectedFrame)
    , m_nodesWithPendingLayoutFlagsChangeDispatchTimer(*this, &FrameCSSAgent::nodesWithPendingLayoutFlagsChangeDispatchTimerFired)
{
}

FrameCSSAgent::~FrameCSSAgent() = default;

void FrameCSSAgent::didCreateFrontendAndBackend()
{
}

void FrameCSSAgent::willDestroyFrontendAndBackend(Inspector::DisconnectReason)
{
    std::ignore = disable();
}

Inspector::CommandResult<void> FrameCSSAgent::enable()
{
    Ref agents = m_instrumentingAgents.get();
    if (agents->enabledFrameCSSAgent() == this)
        return { };

    agents->setEnabledFrameCSSAgent(this);

    if (RefPtr document = m_inspectedFrame->document())
        activeStyleSheetsUpdated(*document);

    // The frontend requests the frame's document before enabling CSS, so report flags for nodes it already has.
    if (CheckedPtr domAgent = agents->persistentFrameDOMAgent()) {
        for (Ref node : domAgent->boundNodes())
            nodeHasLayoutFlagsChange(node);
    }

    return { };
}

Inspector::CommandResult<void> FrameCSSAgent::disable()
{
    Ref { m_instrumentingAgents.get() }->setEnabledFrameCSSAgent(nullptr);

    reset();

    return { };
}

Inspector::CommandResult<Ref<JSON::ArrayOf<Inspector::Protocol::CSS::CSSComputedStyleProperty>>> FrameCSSAgent::getComputedStyleForNode(Inspector::Protocol::DOM::NodeId nodeId)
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

Inspector::CommandResultOf<Ref<Inspector::Protocol::CSS::Font>, RefPtr<JSON::ArrayOf<Inspector::Protocol::CSS::Font>>, RefPtr<JSON::ArrayOf<Inspector::Protocol::CSS::CharacterRange>>> FrameCSSAgent::getFontDataForNode(Inspector::Protocol::DOM::NodeId nodeId)
{
    CheckedPtr domAgent = Ref { m_instrumentingAgents.get() }->persistentFrameDOMAgent();
    if (!domAgent)
        return makeUnexpected("DOM domain must be enabled"_s);
    RefPtr node = domAgent->nodeForId(nodeId);
    if (!node)
        return makeUnexpected("Missing node for given nodeId"_s);

    auto result = getFontData(*node);
    if (!result)
        return makeUnexpected("Rendered font data is temporarily unavailable."_s);

    m_suppressFontDataChanged = false;
    return { { WTF::move(result->primaryFont), WTF::move(result->renderedFonts), WTF::move(result->missingCharacterRanges) } };
}

Inspector::CommandResultOf<RefPtr<Inspector::Protocol::CSS::CSSStyle>, RefPtr<Inspector::Protocol::CSS::CSSStyle>> FrameCSSAgent::getInlineStylesForNode(Inspector::Protocol::DOM::NodeId nodeId)
{
    Inspector::Protocol::ErrorString errorString;

    RefPtr element = elementForId(errorString, nodeId);
    if (!element)
        return makeUnexpected(errorString);

    RefPtr styledElement = dynamicDowncast<StyledElement>(*element);
    if (!styledElement)
        return { { nullptr, nullptr } };

    Ref styleSheet = asInspectorStyleSheet(*styledElement);
    return { { styleSheet->buildObjectForStyle(protect(styledElement->cssomStyle()).ptr()), buildObjectForAttributesStyle(*styledElement) } };
}

static std::optional<Inspector::Protocol::CSS::PseudoId> toProtocolForUserAgentPartName(const AtomString& partName)
{
    if (partName == "placeholder"_s)
        return Inspector::Protocol::CSS::PseudoId::Placeholder;
    if (partName == "file-selector-button"_s)
        return Inspector::Protocol::CSS::PseudoId::FileSelectorButton;
    return std::nullopt;
}

Inspector::CommandResultOf<RefPtr<JSON::ArrayOf<Inspector::Protocol::CSS::RuleMatch>>, RefPtr<JSON::ArrayOf<Inspector::Protocol::CSS::PseudoIdMatches>>, RefPtr<JSON::ArrayOf<Inspector::Protocol::CSS::InheritedStyleEntry>>, RefPtr<JSON::ArrayOf<Inspector::Protocol::CSS::CSSRule>>> FrameCSSAgent::getMatchedStylesForNode(Inspector::Protocol::DOM::NodeId nodeId, std::optional<bool>&& includePseudo, std::optional<bool>&& includeInherited, std::optional<bool>&& includeKeyframes)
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

    Ref styleResolver = element->styleResolver();
    auto matchedRules = styleResolver->pseudoStyleRulesForElement(element, elementPseudoId, Style::Resolver::AllCSSRules);
    auto matchedCSSRules = buildArrayForMatchedRuleList(matchedRules, styleResolver, *element, elementPseudoId);
    RefPtr<JSON::ArrayOf<Inspector::Protocol::CSS::PseudoIdMatches>> pseudoElements;
    RefPtr<JSON::ArrayOf<Inspector::Protocol::CSS::InheritedStyleEntry>> inherited;

    if (!originalElement->isPseudoElement()) {
        if (!includePseudo || *includePseudo) {
            pseudoElements = JSON::ArrayOf<Inspector::Protocol::CSS::PseudoIdMatches>::create();
            for (auto pseudoElementType : allPseudoElementTypes) {
                if (pseudoElementType == PseudoElementType::Marker && !protect(element->computedStyle())->isListItemType())
                    continue;
                if (pseudoElementType == PseudoElementType::Backdrop && !element->isInTopLayer())
                    continue;
                if (pseudoElementType == PseudoElementType::ViewTransition && (!element->document().activeViewTransition() || element != element->document().documentElement()))
                    continue;

                auto pseudoElementIdentifier = Style::PseudoElementIdentifier { pseudoElementType };
                if (isNamedViewTransitionPseudoElement(pseudoElementIdentifier))
                    continue;

                if (auto protocolPseudoId = protocolValueForPseudoElementType(pseudoElementType)) {
                    auto pseudoRules = styleResolver->pseudoStyleRulesForElement(element, pseudoElementType, Style::Resolver::AllCSSRules);
                    if (!pseudoRules.isEmpty()) {
                        auto matches = Inspector::Protocol::CSS::PseudoIdMatches::create()
                            .setPseudoId(protocolPseudoId.value())
                            .setMatches(buildArrayForMatchedRuleList(pseudoRules, styleResolver, *element, pseudoElementIdentifier))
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

                    auto protocolPseudoId = toProtocolForUserAgentPartName(partName);
                    if (!protocolPseudoId)
                        continue;

                    Ref descendantStyleResolver = descendant->styleResolver();
                    if (auto* extensionStyleSheets = descendantStyleResolver->document().extensionStyleSheetsIfExists())
                        descendantStyleResolver->inspectorCSSOMWrappers().collectDocumentWrappers(*extensionStyleSheets);
                    descendantStyleResolver->inspectorCSSOMWrappers().collectScopeWrappers(protect(Style::Scope::forNode(*element)));
                    auto partMatchedRules = descendantStyleResolver->styleRulesForElement(descendant.ptr(), Style::Resolver::AllCSSRules);
                    if (partMatchedRules.isEmpty())
                        continue;

                    auto matches = Inspector::Protocol::CSS::PseudoIdMatches::create()
                        .setPseudoId(*protocolPseudoId)
                        .setMatches(buildArrayForMatchedRuleList(partMatchedRules, descendantStyleResolver, descendant.get(), { }))
                        .release();
                    pseudoElements->addItem(WTF::move(matches));
                }
            }
        }

        if (!includeInherited || *includeInherited) {
            inherited = JSON::ArrayOf<Inspector::Protocol::CSS::InheritedStyleEntry>::create();
            for (Ref ancestor : ancestorsOfType<Element>(*element)) {
                Ref parentStyleResolver = ancestor->styleResolver();
                auto parentMatchedRules = parentStyleResolver->styleRulesForElement(ancestor.ptr(), Style::Resolver::AllCSSRules);
                auto entry = Inspector::Protocol::CSS::InheritedStyleEntry::create()
                    .setMatchedCSSRules(buildArrayForMatchedRuleList(parentMatchedRules, styleResolver, ancestor, { }))
                    .release();
                if (RefPtr styledElement = dynamicDowncast<StyledElement>(ancestor); styledElement && protect(styledElement->cssomStyle())->length()) {
                    Ref inlineStyleSheet = asInspectorStyleSheet(*styledElement);
                    entry->setInlineStyle(inlineStyleSheet->buildObjectForStyle(protect(inlineStyleSheet->styleForId(InspectorCSSId(inlineStyleSheet->id(), 0)))));
                }
                inherited->addItem(WTF::move(entry));
            }
        }
    }

    RefPtr<JSON::ArrayOf<Inspector::Protocol::CSS::CSSRule>> keyframes;
    if (!includeKeyframes || *includeKeyframes) {
        if (CheckedPtr elementComputedStyle = element->computedStyle(elementPseudoId))
            keyframes = buildArrayForKeyframes(*element, *elementComputedStyle);
    }

    return { { WTF::move(matchedCSSRules), WTF::move(pseudoElements), WTF::move(inherited), WTF::move(keyframes) } };
}

Inspector::CommandResult<Ref<JSON::ArrayOf<Inspector::Protocol::CSS::CSSStyleSheetHeader>>> FrameCSSAgent::getAllStyleSheets()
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

Inspector::CommandResult<Ref<Inspector::Protocol::CSS::CSSStyleSheetBody>> FrameCSSAgent::getStyleSheet(const Inspector::Protocol::CSS::StyleSheetId& styleSheetId)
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

Inspector::CommandResult<String> FrameCSSAgent::getStyleSheetText(const Inspector::Protocol::CSS::StyleSheetId& styleSheetId)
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

Inspector::CommandResult<void> FrameCSSAgent::setStyleSheetText(const Inspector::Protocol::CSS::StyleSheetId& styleSheetId, const String& text)
{
    Inspector::Protocol::ErrorString errorString;

    RefPtr inspectorStyleSheet = assertStyleSheetForId(errorString, styleSheetId);
    if (!inspectorStyleSheet)
        return makeUnexpected(errorString);

    CheckedPtr domAgent = protect(m_instrumentingAgents)->persistentFrameDOMAgent();
    if (!domAgent)
        return makeUnexpected("DOM domain must be enabled"_s);

    auto performResult = domAgent->history()->perform(makeUnique<SetStyleSheetTextAction>(inspectorStyleSheet.get(), text));
    if (performResult.hasException())
        return makeUnexpected(InspectorDOMAgent::toErrorString(performResult.releaseException()));

    return { };
}

Inspector::CommandResult<Ref<Inspector::Protocol::CSS::CSSStyle>> FrameCSSAgent::setStyleText(Ref<JSON::Object>&& styleId, const String& text)
{
    Inspector::Protocol::ErrorString errorString;

    InspectorCSSId compoundId { styleId };
    ASSERT(!compoundId.isEmpty());

    RefPtr inspectorStyleSheet = assertStyleSheetForId(errorString, compoundId.styleSheetId());
    if (!inspectorStyleSheet)
        return makeUnexpected(errorString);

    Ref agents = m_instrumentingAgents.get();
    CheckedPtr domAgent = agents->persistentFrameDOMAgent();
    if (!domAgent)
        return makeUnexpected("DOM domain must be enabled"_s);

    auto performResult = domAgent->history()->perform(makeUnique<SetStyleTextAction>(inspectorStyleSheet.get(), compoundId, text));
    if (performResult.hasException())
        return makeUnexpected(InspectorDOMAgent::toErrorString(performResult.releaseException()));

    return inspectorStyleSheet->buildObjectForStyle(protect(inspectorStyleSheet->styleForId(compoundId)));
}

Inspector::CommandResult<Ref<Inspector::Protocol::CSS::CSSRule>> FrameCSSAgent::setRuleSelector(Ref<JSON::Object>&& ruleId, const String& selector)
{
    Inspector::Protocol::ErrorString errorString;

    InspectorCSSId compoundId { ruleId };
    ASSERT(!compoundId.isEmpty());

    RefPtr inspectorStyleSheet = assertStyleSheetForId(errorString, compoundId.styleSheetId());
    if (!inspectorStyleSheet)
        return makeUnexpected(errorString);

    Ref agents = m_instrumentingAgents.get();
    CheckedPtr domAgent = agents->persistentFrameDOMAgent();
    if (!domAgent)
        return makeUnexpected("DOM domain must be enabled"_s);

    auto performResult = domAgent->history()->perform(makeUnique<SetRuleHeaderTextAction>(inspectorStyleSheet.get(), compoundId, selector));
    if (performResult.hasException())
        return makeUnexpected(InspectorDOMAgent::toErrorString(performResult.releaseException()));

    auto rule = inspectorStyleSheet->buildObjectForRule(protect(inspectorStyleSheet->ruleForId(compoundId)));
    if (!rule)
        return makeUnexpected("Internal error: missing style sheet"_s);

    return rule.releaseNonNull();
}

Inspector::CommandResult<Ref<Inspector::Protocol::CSS::Grouping>> FrameCSSAgent::setGroupingHeaderText(Ref<JSON::Object>&& ruleId, const String& headerText)
{
    Inspector::Protocol::ErrorString errorString;

    InspectorCSSId compoundId { WTF::move(ruleId) };
    ASSERT(!compoundId.isEmpty());

    RefPtr inspectorStyleSheet = assertStyleSheetForId(errorString, compoundId.styleSheetId());
    if (!inspectorStyleSheet)
        return makeUnexpected(errorString);

    Ref agents = m_instrumentingAgents.get();
    CheckedPtr domAgent = agents->persistentFrameDOMAgent();
    if (!domAgent)
        return makeUnexpected("DOM domain must be enabled"_s);

    auto performResult = domAgent->history()->perform(makeUnique<SetRuleHeaderTextAction>(inspectorStyleSheet.get(), compoundId, headerText));
    if (performResult.hasException())
        return makeUnexpected(InspectorDOMAgent::toErrorString(performResult.releaseException()));

    if (auto rule = inspectorStyleSheet->buildObjectForGrouping(protect(inspectorStyleSheet->ruleForId(compoundId))))
        return rule.releaseNonNull();

    ASSERT_NOT_REACHED();
    return makeUnexpected("Internal error: missing grouping payload"_s);
}

Inspector::CommandResult<Inspector::Protocol::CSS::StyleSheetId> FrameCSSAgent::createStyleSheet(const Inspector::Protocol::Network::FrameId&)
{
    RefPtr document = m_inspectedFrame->document();
    if (!document)
        return makeUnexpected("No document for frame"_s);

    RefPtr inspectorStyleSheet = createInspectorStyleSheetForDocument(*document);
    if (!inspectorStyleSheet)
        return makeUnexpected("Could not create stylesheet for document"_s);

    return inspectorStyleSheet->id();
}

Inspector::CommandResult<Ref<Inspector::Protocol::CSS::CSSRule>> FrameCSSAgent::addRule(const Inspector::Protocol::CSS::StyleSheetId& styleSheetId, const String& selector)
{
    Inspector::Protocol::ErrorString errorString;

    RefPtr inspectorStyleSheet = assertStyleSheetForId(errorString, styleSheetId);
    if (!inspectorStyleSheet)
        return makeUnexpected(errorString);

    Ref agents = m_instrumentingAgents.get();
    CheckedPtr domAgent = agents->persistentFrameDOMAgent();
    if (!domAgent)
        return makeUnexpected("DOM domain must be enabled"_s);

    auto action = makeUnique<AddRuleAction>(inspectorStyleSheet.get(), selector);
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

Inspector::CommandResult<Ref<JSON::ArrayOf<Inspector::Protocol::CSS::CSSPropertyInfo>>> FrameCSSAgent::getSupportedCSSProperties()
{
    RefPtr page = m_inspectedFrame->page();
    if (!page)
        return makeUnexpected("No page for frame"_s);

    auto cssProperties = JSON::ArrayOf<Inspector::Protocol::CSS::CSSPropertyInfo>::create();

    auto& settings = page->settings();
    auto parserContext = CSSParserContext { settings };

    for (auto propertyID : allCSSProperties()) {
        if (!isExposed(propertyID, &settings))
            continue;

        auto property = Inspector::Protocol::CSS::CSSPropertyInfo::create()
            .setName(nameString(propertyID))
            .release();

        auto aliases = CSSProperty::aliasesForProperty(propertyID);
        if (!aliases.isEmpty()) {
            auto aliasesArray = JSON::ArrayOf<String>::create();
            for (auto& alias : aliases)
                aliasesArray->addItem(alias);
            property->setAliases(WTF::move(aliasesArray));
        }

        auto shorthand = shorthandForProperty(propertyID);
        if (shorthand.length()) {
            auto longhands = JSON::ArrayOf<String>::create();
            for (auto longhand : shorthand) {
                if (isExposed(longhand, &settings))
                    longhands->addItem(nameString(longhand));
            }
            if (longhands->length())
                property->setLonghands(WTF::move(longhands));
        }

        if (CSSPropertyParsing::isKeywordFastPathEligibleStyleProperty(propertyID)) {
            auto propertyParserState = CSS::PropertyParserState {
                .context = parserContext,
            };
            auto values = JSON::ArrayOf<String>::create();
            for (auto valueID : allCSSValueKeywords()) {
                if (CSSPropertyParsing::isKeywordValidForStyleProperty(propertyID, valueID, propertyParserState))
                    values->addItem(nameString(valueID));
            }
            if (values->length())
                property->setValues(WTF::move(values));
        } else {
            auto validKeywords = CSSProperty::validKeywordsForProperty(propertyID);
            if (!validKeywords.empty()) {
                auto values = JSON::ArrayOf<String>::create();
                for (auto valueID : validKeywords) {
                    if (CSSProperty::isKeywordValidForPropertyValues(propertyID, valueID, parserContext))
                        values->addItem(nameString(valueID));
                }
                if (values->length())
                    property->setValues(WTF::move(values));
            }
        }

        if (CSSProperty::isInheritedProperty(propertyID))
            property->setInherited(true);

        cssProperties->addItem(WTF::move(property));
    }

    return cssProperties;
}

Inspector::CommandResult<Ref<JSON::ArrayOf<String>>> FrameCSSAgent::getSupportedSystemFontFamilyNames()
{
    return InspectorCSSAgent::systemFontFamilyNames();
}

Inspector::CommandResult<void> FrameCSSAgent::forcePseudoState(Inspector::Protocol::DOM::NodeId nodeId, Ref<JSON::Array>&& forcedPseudoClasses)
{
    Inspector::Protocol::ErrorString errorString;

    RefPtr element = elementForId(errorString, nodeId);
    if (!element)
        return makeUnexpected(errorString);

    PseudoClassHashSet forcedPseudoClassesToSet;
    for (const auto& pseudoClassValue : forcedPseudoClasses.get()) {
        auto pseudoClassString = pseudoClassValue->asString();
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

    if (!forcedPseudoClassesToSet.isEmpty()) {
        m_nodeIdToForcedPseudoState.set(nodeId, WTF::move(forcedPseudoClassesToSet));
        m_documentsWithForcedPseudoStates.add(&element->document());
    } else {
        if (!m_nodeIdToForcedPseudoState.remove(nodeId))
            return { };
        if (m_nodeIdToForcedPseudoState.isEmpty())
            m_documentsWithForcedPseudoStates.clear();
    }

    protect(element->document().styleScope())->didChangeStyleSheetEnvironment();

    return { };
}

bool FrameCSSAgent::forcePseudoState(const Element& element, CSSSelector::PseudoClass pseudoClass)
{
    if (m_nodeIdToForcedPseudoState.isEmpty())
        return false;

    Ref agents = m_instrumentingAgents.get();
    CheckedPtr domAgent = agents->persistentFrameDOMAgent();
    if (!domAgent)
        return false;

    auto nodeId = domAgent->boundNodeId(&element);
    if (!nodeId)
        return false;

    return m_nodeIdToForcedPseudoState.get(nodeId).contains(pseudoClass);
}

Inspector::CommandResult<void> FrameCSSAgent::setLayoutContextTypeChangedMode(Inspector::Protocol::CSS::LayoutContextTypeChangedMode mode)
{
    if (m_layoutContextTypeChangedMode == mode)
        return { };

    m_layoutContextTypeChangedMode = mode;

    if (mode == Inspector::Protocol::CSS::LayoutContextTypeChangedMode::All) {
        Ref agents = m_instrumentingAgents.get();
        CheckedPtr domAgent = agents->persistentFrameDOMAgent();
        if (!domAgent)
            return makeUnexpected("DOM domain must be enabled"_s);

        pushLayoutContextNodesToFrontend(*domAgent);
    }

    return { };
}

void FrameCSSAgent::pushLayoutContextNodesToFrontend(FrameDOMAgent& domAgent)
{
    if (documentIsReportedByPageCSSAgent())
        return;

    RefPtr document = m_inspectedFrame->document();
    if (!document)
        return;

    for (Ref element : descendantsOfType<Element>(*document)) {
        if (InspectorCSSAgent::layoutFlagContextType(protect(element->renderer())))
            domAgent.pushNodePathToFrontend(element.ptr());
    }
}

void FrameCSSAgent::didChangeRendererForDOMNode(Node& node)
{
    nodeHasLayoutFlagsChange(node);
}

void FrameCSSAgent::didAddEventListener(EventTarget& target)
{
    if (RefPtr node = dynamicDowncast<Node>(target))
        nodeHasLayoutFlagsChange(*node);
}

void FrameCSSAgent::willRemoveEventListener(EventTarget& target)
{
    if (RefPtr node = dynamicDowncast<Node>(target))
        nodeHasLayoutFlagsChange(*node);
}

void FrameCSSAgent::didChangeAssignedSlot(Node& slotable)
{
    nodeHasLayoutFlagsChange(slotable);
}

void FrameCSSAgent::didChangeAssignedNodes(Element& slotElement)
{
    ASSERT(is<HTMLSlotElement>(slotElement));
    nodeHasLayoutFlagsChange(slotElement);
}

void FrameCSSAgent::characterDataModified(CharacterData& characterData)
{
    if (characterData.isConnected() && characterData.isTextNode())
        fontDataChanged();
}

RefPtr<JSON::ArrayOf<String /* Inspector::Protocol::CSS::LayoutFlag */>> FrameCSSAgent::protocolLayoutFlagsForNode(Node& node)
{
    auto layoutFlags = InspectorCSSAgent::layoutFlagsForNode(node);
    if (!layoutFlags.isEmpty())
        m_lastLayoutFlagsForNode.set(node, layoutFlags);
    return InspectorCSSAgent::protocolLayoutFlags(layoutFlags);
}

void FrameCSSAgent::didBindDocument()
{
    if (m_layoutContextTypeChangedMode != Inspector::Protocol::CSS::LayoutContextTypeChangedMode::All)
        return;

    // The frontend now has only the nodes in the `DOM.getDocument` reply. Push the rest after that reply
    // is sent, since the frontend drops nodes that arrive before their parent.
    m_needsLayoutContextNodesPush = true;
    if (!m_nodesWithPendingLayoutFlagsChangeDispatchTimer.isActive())
        m_nodesWithPendingLayoutFlagsChangeDispatchTimer.startOneShot(0_s);
}

void FrameCSSAgent::nodeHasLayoutFlagsChange(Node& node)
{
    m_nodesWithPendingLayoutFlagsChange.add(node);
    if (!m_nodesWithPendingLayoutFlagsChangeDispatchTimer.isActive())
        m_nodesWithPendingLayoutFlagsChangeDispatchTimer.startOneShot(0_s);
}

void FrameCSSAgent::nodesWithPendingLayoutFlagsChangeDispatchTimerFired()
{
    Ref agents = m_instrumentingAgents.get();
    CheckedPtr domAgent = agents->persistentFrameDOMAgent();
    if (!domAgent)
        return;

    if (std::exchange(m_needsLayoutContextNodesPush, false) && m_layoutContextTypeChangedMode == Inspector::Protocol::CSS::LayoutContextTypeChangedMode::All)
        pushLayoutContextNodesToFrontend(*domAgent);

    for (Ref node : std::exchange(m_nodesWithPendingLayoutFlagsChange, { })) {
        auto layoutFlags = InspectorCSSAgent::layoutFlagsForNode(node);
        if (m_lastLayoutFlagsForNode.get(node) == layoutFlags)
            continue;

        auto nodeId = domAgent->boundNodeId(node.ptr());
        bool nodeWasPushedToFrontend = false;
        if (!nodeId && m_layoutContextTypeChangedMode == Inspector::Protocol::CSS::LayoutContextTypeChangedMode::All && InspectorCSSAgent::layoutFlagsContainLayoutContextType(layoutFlags) && !documentIsReportedByPageCSSAgent()) {
            nodeId = domAgent->pushNodePathToFrontend(node.ptr());
            nodeWasPushedToFrontend = nodeId;
        }
        if (!nodeId)
            continue;

        m_lastLayoutFlagsForNode.set(node, layoutFlags);
        if (!nodeWasPushedToFrontend)
            m_frontendDispatcher->nodeLayoutFlagsChanged(nodeId, InspectorCSSAgent::protocolLayoutFlags(layoutFlags));
    }
}

void FrameCSSAgent::styleSheetChanged(InspectorStyleSheet* inspectorStyleSheet)
{
    if (!inspectorStyleSheet)
        return;

    m_frontendDispatcher->styleSheetChanged(inspectorStyleSheet->id());
}

void FrameCSSAgent::didInsertDOMNode(Node& node)
{
    if (RefPtr parent = node.parentNode(); parent && parent->isConnected() && (is<Element>(node) || is<Text>(node)))
        fontDataChanged();
}

void FrameCSSAgent::didRemoveDOMNode(Node& node)
{
    if (node.isConnected() && (is<Element>(node) || is<Text>(node)))
        fontDataChanged();
}

void FrameCSSAgent::willDestroyDOMNode(Node& node)
{
    if (node.isConnected() && is<Text>(node))
        fontDataChanged();
}

void FrameCSSAgent::didModifyDOMAttr(Element& element)
{
    if (RefPtr sheet = m_nodeToInspectorStyleSheet.get(&element))
        sheet->didModifyElementAttribute();

    if (element.isConnected())
        fontDataChanged();
}

void FrameCSSAgent::didRemoveDOMAttr(Element& element)
{
    if (element.isConnected())
        fontDataChanged();
}

void FrameCSSAgent::didInvalidateStyleAttr(Element& element)
{
    if (element.isConnected())
        fontDataChanged();
}

void FrameCSSAgent::documentDetached(Document& document)
{
    Vector<CSSStyleSheet*> emptyList;
    setActiveStyleSheetsForDocument(document, emptyList);
    m_documentToKnownCSSStyleSheets.remove(&document);
}

void FrameCSSAgent::fontDataChanged()
{
    if (documentIsReportedByPageCSSAgent())
        return;

    if (m_suppressFontDataChanged)
        return;
    m_suppressFontDataChanged = true;
    m_frontendDispatcher->fontDataChanged();
}

void FrameCSSAgent::mediaQueryResultChanged()
{
    if (documentIsReportedByPageCSSAgent())
        return;

    m_frontendDispatcher->mediaQueryResultChanged();
}

void FrameCSSAgent::activeStyleSheetsUpdated(Document& document)
{
    Vector<CSSStyleSheet*> cssStyleSheets;
    collectAllDocumentStyleSheets(document, cssStyleSheets);
    setActiveStyleSheetsForDocument(document, cssStyleSheets);
}

void FrameCSSAgent::didMutateStyleSheet(CSSStyleSheet& styleSheet, bool mayMoveRuleOrdinals)
{
    if (RefPtr inspectorStyleSheet = m_cssStyleSheetToInspectorStyleSheet.get(&styleSheet))
        inspectorStyleSheet->pageStyleSheetDidMutate(mayMoveRuleOrdinals);
}

void FrameCSSAgent::reset()
{
    m_idToInspectorStyleSheet.clear();
    m_cssStyleSheetToInspectorStyleSheet.clear();
    m_documentToInspectorStyleSheet.clear();
    m_documentToKnownCSSStyleSheets.clear();
    m_nodeToInspectorStyleSheet.clear();

    for (auto& document : m_documentsWithForcedPseudoStates)
        document->styleScope().didChangeStyleSheetEnvironment();
    m_nodeIdToForcedPseudoState.clear();
    m_documentsWithForcedPseudoStates.clear();

    m_lastLayoutFlagsForNode.clear();
    m_nodesWithPendingLayoutFlagsChange.clear();
    m_nodesWithPendingLayoutFlagsChangeDispatchTimer.stop();
    m_needsLayoutContextNodesPush = false;
    m_layoutContextTypeChangedMode = Inspector::Protocol::CSS::LayoutContextTypeChangedMode::Observed;
}

// A page-level InspectorCSSAgent reports every document in its own process, and the frontend still
// sources same-process content from the page target, so announcing this frame's style sheets here too
// would make the frontend track two objects per style sheet.
//
// FIXME: <https://webkit.org/b/320938> Remove once the frontend sources local content from frame targets.
bool FrameCSSAgent::documentIsReportedByPageCSSAgent() const
{
    return !!protect(m_instrumentingAgents)->persistentCSSAgent();
}

RefPtr<Element> FrameCSSAgent::elementForId(Inspector::Protocol::ErrorString& errorString, Inspector::Protocol::DOM::NodeId nodeId)
{
    Ref agents = m_instrumentingAgents.get();
    CheckedPtr domAgent = agents->persistentFrameDOMAgent();
    if (!domAgent) {
        errorString = "DOM domain must be enabled"_s;
        return nullptr;
    }
    RefPtr node = domAgent->nodeForId(nodeId);
    if (!node) {
        errorString = "Missing node for given nodeId"_s;
        return nullptr;
    }
    RefPtr element = dynamicDowncast<Element>(*node);
    if (!element)
        errorString = "Node for given nodeId is not an element"_s;
    return element;
}

InspectorStyleSheetForInlineStyle& FrameCSSAgent::asInspectorStyleSheet(StyledElement& element)
{
    auto it = m_nodeToInspectorStyleSheet.find(&element);
    if (it != m_nodeToInspectorStyleSheet.end())
        return it->value;

    auto id = String::number(m_lastStyleSheetId++);
    Ref identifierRegistry = protect(protect(m_inspectedFrame->page())->inspectorController())->identifierRegistry();
    auto inspectorStyleSheet = InspectorStyleSheetForInlineStyle::create(identifierRegistry, id, element, Inspector::Protocol::CSS::StyleSheetOrigin::Author, this);
    m_idToInspectorStyleSheet.set(id, inspectorStyleSheet.copyRef());
    return m_nodeToInspectorStyleSheet.set(&element, WTF::move(inspectorStyleSheet)).iterator->value;
}

RefPtr<Inspector::Protocol::CSS::CSSStyle> FrameCSSAgent::buildObjectForAttributesStyle(StyledElement& element)
{
    RefPtr presentationalHintStyle = element.presentationalHintStyle();
    if (!presentationalHintStyle)
        return nullptr;
    auto mutableStyle = presentationalHintStyle->mutableCopy();
    auto inspectorStyle = InspectorStyle::create(InspectorCSSId(), mutableStyle->ensureCSSStyleProperties(), nullptr);
    return inspectorStyle->buildObjectForStyle();
}

RefPtr<Inspector::Protocol::CSS::CSSRule> FrameCSSAgent::buildObjectForRule(const StyleRule* styleRule, Style::Resolver& styleResolver, Element& element)
{
    if (!styleRule)
        return nullptr;

    Ref document = element.document();
    styleResolver.inspectorCSSOMWrappers().collectDocumentWrappers(protect(document->extensionStyleSheets()));
    styleResolver.inspectorCSSOMWrappers().collectScopeWrappers(document->styleScope());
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

RefPtr<Inspector::Protocol::CSS::CSSRule> FrameCSSAgent::buildObjectForRule(CSSRule* rule)
{
    if (!rule)
        return nullptr;
    ASSERT(rule->parentStyleSheet());
    return protect(bindStyleSheet(protect(rule->parentStyleSheet())))->buildObjectForRule(protect(rule));
}

Ref<JSON::ArrayOf<Inspector::Protocol::CSS::RuleMatch>> FrameCSSAgent::buildArrayForMatchedRuleList(const Vector<Ref<const StyleRule>>& matchedRules, Style::Resolver& styleResolver, Element& element, std::optional<Style::PseudoElementIdentifier> pseudoElementIdentifier)
{
    auto result = JSON::ArrayOf<Inspector::Protocol::CSS::RuleMatch>::create();

    SelectorChecker::CheckingContext context(SelectorChecker::Mode::CollectingRules);
    if (pseudoElementIdentifier)
        context.setRequestedPseudoElement(*pseudoElementIdentifier);
    SelectorChecker selectorChecker(protect(element.document()));

    for (auto& matchedRule : matchedRules) {
        RefPtr ruleObject = buildObjectForRule(matchedRule.ptr(), styleResolver, element);
        if (!ruleObject)
            continue;

        auto matchingSelectors = JSON::ArrayOf<int>::create();
        const CSSSelectorList& selectorList = matchedRule->selectorList();
        int index = 0;
        for (auto& selector : selectorList) {
            bool matched = selectorChecker.match(selector, element, context);
            if (matched)
                matchingSelectors->addItem(index);
            ++index;
        }

        auto match = Inspector::Protocol::CSS::RuleMatch::create()
            .setRule(ruleObject.releaseNonNull())
            .setMatchingSelectors(WTF::move(matchingSelectors))
            .release();
        result->addItem(WTF::move(match));
    }

    return result;
}

Ref<JSON::ArrayOf<Inspector::Protocol::CSS::CSSRule>> FrameCSSAgent::buildArrayForKeyframes(Element& element, const Style::ComputedStyle& computedStyle)
{
    auto result = JSON::ArrayOf<Inspector::Protocol::CSS::CSSRule>::create();

    if (computedStyle.animations().isInitial())
        return result;

    HashSet<CSSKeyframesRule*> seenKeyframesRules;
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
        if (!keyframesRule || !seenKeyframesRules.add(keyframesRule.get()).isNewEntry)
            continue;

        for (unsigned i = 0; i < keyframesRule->length(); ++i) {
            if (auto protocolKeyframe = buildObjectForRule(protect(keyframesRule->item(i))))
                result->addItem(protocolKeyframe.releaseNonNull());
        }
    }

    return result;
}

InspectorStyleSheet& FrameCSSAgent::bindStyleSheet(CSSStyleSheet* styleSheet)
{
    auto it = m_cssStyleSheetToInspectorStyleSheet.find(styleSheet);
    if (it != m_cssStyleSheetToInspectorStyleSheet.end())
        return it->value;

    auto id = String::number(m_lastStyleSheetId++);
    RefPtr document = styleSheet->ownerDocument();
    Ref inspectorStyleSheet = InspectorStyleSheet::create(protect(m_inspectedFrame->page()->inspectorController().identifierRegistry()), id, styleSheet, detectOrigin(styleSheet, document.get()), InspectorDOMAgent::documentURLString(document.get()), this);
    m_idToInspectorStyleSheet.set(id, inspectorStyleSheet);
    if (m_creatingViaInspectorStyleSheet && document)
        m_documentToInspectorStyleSheet.add(document.releaseNonNull(), Vector<Ref<InspectorStyleSheet>>()).iterator->value.append(inspectorStyleSheet);
    return m_cssStyleSheetToInspectorStyleSheet.set(styleSheet, WTF::move(inspectorStyleSheet)).iterator->value;
}

InspectorStyleSheet* FrameCSSAgent::assertStyleSheetForId(Inspector::Protocol::ErrorString& errorString, const String& styleSheetId)
{
    auto it = m_idToInspectorStyleSheet.find(styleSheetId);
    if (it == m_idToInspectorStyleSheet.end()) {
        errorString = "Missing style sheet for given styleSheetId"_s;
        return nullptr;
    }
    return it->value.ptr();
}

void FrameCSSAgent::collectAllStyleSheets(Vector<InspectorStyleSheet*>& result)
{
    Vector<CSSStyleSheet*> cssStyleSheets;
    if (RefPtr document = m_inspectedFrame->document())
        collectAllDocumentStyleSheets(*document, cssStyleSheets);

    for (RefPtr cssStyleSheet : cssStyleSheets)
        result.append(&bindStyleSheet(cssStyleSheet));
}

void FrameCSSAgent::collectAllDocumentStyleSheets(Document& document, Vector<CSSStyleSheet*>& result)
{
    auto cssStyleSheets = document.styleScope().activeStyleSheetsForInspector();
    for (auto& cssStyleSheet : cssStyleSheets)
        collectStyleSheets(cssStyleSheet.ptr(), result);
}

void FrameCSSAgent::collectStyleSheets(CSSStyleSheet* styleSheet, Vector<CSSStyleSheet*>& result)
{
    result.append(styleSheet);

    for (unsigned i = 0, size = styleSheet->length(); i < size; ++i) {
        if (RefPtr rule = dynamicDowncast<CSSImportRule>(styleSheet->item(i))) {
            if (RefPtr importedStyleSheet = rule->styleSheet())
                collectStyleSheets(importedStyleSheet.get(), result);
        }
    }
}

void FrameCSSAgent::setActiveStyleSheetsForDocument(Document& document, Vector<CSSStyleSheet*>& activeStyleSheets)
{
    bool shouldReport = !documentIsReportedByPageCSSAgent();

    HashSet<CSSStyleSheet*>& previouslyKnownActiveStyleSheets = m_documentToKnownCSSStyleSheets.add(&document, HashSet<CSSStyleSheet*>()).iterator->value;

    HashSet<CSSStyleSheet*> removedStyleSheets(previouslyKnownActiveStyleSheets);
    Vector<CSSStyleSheet*> addedStyleSheets;
    for (auto& activeStyleSheet : activeStyleSheets) {
        if (removedStyleSheets.contains(activeStyleSheet))
            removedStyleSheets.remove(activeStyleSheet);
        else
            addedStyleSheets.append(activeStyleSheet);
    }

    for (RefPtr cssStyleSheet : removedStyleSheets) {
        previouslyKnownActiveStyleSheets.remove(cssStyleSheet.get());
        RefPtr<InspectorStyleSheet> inspectorStyleSheet = m_cssStyleSheetToInspectorStyleSheet.get(cssStyleSheet.get());
        if (inspectorStyleSheet && m_idToInspectorStyleSheet.contains(inspectorStyleSheet->id())) {
            auto id = inspectorStyleSheet->id();
            m_idToInspectorStyleSheet.remove(id);
            m_cssStyleSheetToInspectorStyleSheet.remove(cssStyleSheet.get());
            if (shouldReport)
                m_frontendDispatcher->styleSheetRemoved(id);
        }
    }

    for (RefPtr cssStyleSheet : addedStyleSheets) {
        previouslyKnownActiveStyleSheets.add(cssStyleSheet.get());
        if (!m_cssStyleSheetToInspectorStyleSheet.contains(cssStyleSheet.get())) {
            Ref inspectorStyleSheet = bindStyleSheet(cssStyleSheet.get());
            // Bind anyway, so the agent can still resolve this style sheet if a command arrives.
            if (!shouldReport)
                continue;
            if (auto header = inspectorStyleSheet->buildObjectForStyleSheetInfo())
                m_frontendDispatcher->styleSheetAdded(header.releaseNonNull());
        }
    }
}

InspectorStyleSheet* FrameCSSAgent::createInspectorStyleSheetForDocument(Document& document)
{
    if (!document.isHTMLDocument() && !document.isSVGDocument())
        return nullptr;

    auto styleElement = HTMLStyleElement::create(document);
    styleElement->setAttributeWithoutSynchronization(HTMLNames::typeAttr, cssContentTypeAtom());

    RefPtr<ContainerNode> targetNode;
    if (RefPtr head = document.head())
        targetNode = WTF::move(head);
    else if (RefPtr body = document.bodyOrFrameset())
        targetNode = WTF::move(body);
    else
        return nullptr;

    m_creatingViaInspectorStyleSheet = true;
    document.contentSecurityPolicy()->setOverrideAllowInlineStyle(true);
    auto appendResult = targetNode->appendChild(styleElement);
    document.styleScope().flushPendingUpdate();
    document.contentSecurityPolicy()->setOverrideAllowInlineStyle(false);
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

Inspector::Protocol::CSS::StyleSheetOrigin FrameCSSAgent::detectOrigin(CSSStyleSheet* pageStyleSheet, Document* ownerDocument)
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
            if (inspectorStyleSheet->pageStyleSheet() == pageStyleSheet)
                return Inspector::Protocol::CSS::StyleSheetOrigin::Inspector;
        }
    }

    return Inspector::Protocol::CSS::StyleSheetOrigin::Author;
}

} // namespace WebCore
