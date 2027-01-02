/*
 * Copyright (C) 1999 Lars Knoll (knoll@kde.org)
 *           (C) 2004-2005 Allan Sandfeld Jensen (kde@carewolf.com)
 * Copyright (C) 2006, 2007 Nicholas Shanks (webkit@nickshanks.com)
 * Copyright (C) 2005-2026 Apple Inc. All rights reserved.
 * Copyright (C) 2007 Alexey Proskuryakov <ap@webkit.org>
 * Copyright (C) 2007, 2008 Eric Seidel <eric@webkit.org>
 * Copyright (C) 2008, 2009 Torch Mobile Inc. All rights reserved. (http://www.torchmobile.com/)
 * Copyright (c) 2011, Code Aurora Forum. All rights reserved.
 * Copyright (C) Research In Motion Limited 2011. All rights reserved.
 * Copyright (C) 2012 Google Inc. All rights reserved.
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
#include "ElementRuleCollector.h"

#include "CSSKeyframeRule.h"
#include "CSSRuleList.h"
#include "CSSSelector.h"
#include "CSSSelectorList.h"
#include "CSSStyleSheet.h"
#include "CSSValueKeywords.h"
#include "ContainerQueryEvaluator.h"
#include "DeclarationOrigin.h"
#include "DocumentFullscreen.h"
#include "ElementInlines.h"
#include "ElementRareData.h"
#include "ElementTextDirection.h"
#include "HTMLElement.h"
#include "HTMLSlotElement.h"
#include "ImmutableStyleProperties.h"
#include "SVGElement.h"
#include "SelectorCheckerTestFunctions.h"
#include "SelectorCompiler.h"
#include "SelectorMatchingState.h"
#include "ShadowRoot.h"
#include "StyleProperties.h"
#include "StyleResolver.h"
#include "StyleRuleImport.h"
#include "StyleScope.h"
#include "StyleScopeOrdinal.h"
#include "StyleScopeRuleSets.h"
#include "StyleSheetContents.h"
#include "StyledElement.h"
#include "UserAgentStyle.h"
#if ENABLE(VIDEO)
#include "ElementAncestorIteratorInlines.h"
#include "TextTrack.h"
#include "TextTrackCue.h"
#include "UserAgentParts.h"
#endif
#include <ranges>
#include <wtf/SetForScope.h>

namespace WebCore::Style {

static const StyleProperties& leftToRightDeclarationSingleton()
{
    static NeverDestroyed<Ref<const StyleProperties>> declaration = [] {
        auto properties = MutableStyleProperties::create();
        properties->setProperty(CSSPropertyID::Direction, CSSValueID::Ltr);
        return properties;
    }();
    return declaration.get();
}

static const StyleProperties& rightToLeftDeclarationSingleton()
{
    static NeverDestroyed<Ref<const StyleProperties>> declaration = [] {
        auto properties = MutableStyleProperties::create();
        properties->setProperty(CSSPropertyID::Direction, CSSValueID::Rtl);
        return properties;
    }();
    return declaration.get();
}

struct MatchRequest {
    explicit MatchRequest(ScopeOrdinal styleScopeOrdinal = ScopeOrdinal::Element)
        : styleScopeOrdinal(styleScopeOrdinal)
    {
    }
    ScopeOrdinal styleScopeOrdinal;
    bool matchingPartPseudoElementRules { false };
    bool orderAfterUnscopedRules { false };
};

ElementRuleCollector::ElementRuleCollector(const Element& element, const ScopeRuleSets& ruleSets, SelectorMatchingState* selectorMatchingState, SelectorChecker::Mode mode)
    : m_element(element)
    , m_authorStyle(ruleSets.authorStyle())
    , m_userStyle(ruleSets.userStyle())
    , m_quirkStyle(ruleSets.quirkStyle())
    , m_userAgentMediaQueryStyle(ruleSets.userAgentMediaQueryStyle())
    , m_dynamicViewTransitionsStyle(ruleSets.dynamicViewTransitionsStyle())
    , m_selectorMatchingState(selectorMatchingState)
    , m_mode(mode)
    , m_result(MatchResult::create(element.isLink()))
{
    ASSERT(!m_selectorMatchingState || m_selectorMatchingState->selectorFilter.parentStackIsConsistent(element.parentNode()));
}

ElementRuleCollector::ElementRuleCollector(const Element& element, Ref<const RuleSet>&& authorStyle, SelectorMatchingState* selectorMatchingState, SelectorChecker::Mode mode)
    : m_element(element)
    , m_authorStyle(WTF::move(authorStyle))
    , m_selectorMatchingState(selectorMatchingState)
    , m_mode(mode)
    , m_result(MatchResult::create(element.isLink()))
{
    ASSERT(!m_selectorMatchingState || m_selectorMatchingState->selectorFilter.parentStackIsConsistent(element.parentNode()));
}

const MatchResult& ElementRuleCollector::matchResult() const
{
    ASSERT(m_mode == SelectorChecker::Mode::ResolvingStyle);
    return m_result;
}

Ref<MatchResult> ElementRuleCollector::releaseMatchResult()
{
    return WTF::move(m_result);
}

const Vector<MatchedStyleRule>& ElementRuleCollector::matchedRuleList() const
{
    ASSERT(m_mode == SelectorChecker::Mode::CollectingRules);
    return m_matchedRuleList;
}

inline void ElementRuleCollector::addMatchedRule(const RuleData& ruleData, unsigned specificity, unsigned scopingRootDistance, const RuleSet& ruleSet, const MatchRequest& matchRequest)
{
    auto cascadeLayerPriority = ruleSet.cascadeLayerPriorityFor(ruleData);
    m_matchedRules.append({ &ruleData, specificity, scopingRootDistance, matchRequest.styleScopeOrdinal, cascadeLayerPriority });
}

void ElementRuleCollector::clearMatchedRules()
{
    m_matchedRules.clear();
    m_matchedRuleTransferIndex = 0;
}

inline void ElementRuleCollector::addElementStyleProperties(RefPtr<const StyleProperties>&& propertySet, CascadeLayerPriority priority, IsCacheable isCacheable, FromStyleAttribute fromStyleAttribute)
{
    if (!propertySet || propertySet->isEmpty())
        return;

    auto matchedProperty = MatchedProperties { propertySet.releaseNonNull() };
    matchedProperty.cascadeLayerPriority = priority;
    matchedProperty.fromStyleAttribute = fromStyleAttribute;
    matchedProperty.isCacheable = isCacheable;
    addMatchedProperties(WTF::move(matchedProperty), DeclarationOrigin::Author);
}

bool ElementRuleCollector::isFirstMatchModeAndHasMatchedAnyRules() const
{
    return m_mode == SelectorChecker::Mode::StyleInvalidation && !m_matchedRules.isEmpty();
}

void ElementRuleCollector::collectMatchingRules(DeclarationOrigin origin)
{
    switch (origin) {
    case DeclarationOrigin::Author: {
        collectMatchingRules(m_authorStyle, MatchRequest { });
        if (isFirstMatchModeAndHasMatchedAnyRules())
            return;
#if ENABLE(VIDEO)
        matchWebVTTEmbeddedStyleRules();
        if (isFirstMatchModeAndHasMatchedAnyRules())
            return;
#endif
        break;
    }

    case DeclarationOrigin::User:
        if (m_userStyle) {
            collectMatchingRules(*m_userStyle, MatchRequest { });
            if (isFirstMatchModeAndHasMatchedAnyRules())
                return;
        }
        break;

    case DeclarationOrigin::Quirk:
        if (m_quirkStyle) {
            collectMatchingRules(*m_quirkStyle, MatchRequest { });
            if (isFirstMatchModeAndHasMatchedAnyRules())
                return;
        }
        break;

    case DeclarationOrigin::UserAgent:
        ASSERT_NOT_REACHED();
        return;
    }

    if (element().parentElement() && element().parentElement()->shadowRoot()) {
        matchSlottedPseudoElementRules(origin);
        if (isFirstMatchModeAndHasMatchedAnyRules())
            return;
    }

    if (element().shadowRoot()) {
        matchHostPseudoClassRules(origin);
        if (isFirstMatchModeAndHasMatchedAnyRules())
            return;
    }

    if (element().isInShadowTree()) {
        matchUserAgentPartRules(origin);
        if (isFirstMatchModeAndHasMatchedAnyRules())
            return;
        matchPartPseudoElementRules(origin);
        if (isFirstMatchModeAndHasMatchedAnyRules())
            return;
        matchSlottedPseudoElementRulesInUserAgentShadowTree(origin);
    }
}

void ElementRuleCollector::collectMatchingRules(const RuleSet& ruleSet, const MatchRequest& matchRequest)
{
    ASSERT_WITH_MESSAGE(!(m_mode == SelectorChecker::Mode::StyleInvalidation && m_pseudoElementRequest), "When in StyleInvalidation or SharingRules, SelectorChecker does not try to match the pseudo ID. While ElementRuleCollector supports matching a particular pseudoId in this case, this would indicate a error at the call site since matching a particular element should be unnecessary.");

    auto& element = this->element();
    if (element.isInUserAgentShadowTree())
        collectMatchingUserAgentPartRules(ruleSet, matchRequest);

    bool isHTMLElement = element.isHTMLElement();
    bool isCaseInsensitiveForHTML = isHTMLElement && element.document().isHTMLDocument();
    // We need to collect the rules for id, class, tag, and everything else into a buffer and
    // then sort the buffer.
    auto& id = element.idForStyleResolution();
    if (!id.isNull())
        collectMatchingRulesForList(ruleSet.idRules(id), ruleSet, matchRequest);
    if (element.hasClass()) {
        for (auto& className : element.classNames())
            collectMatchingRulesForList(ruleSet.classRules(className), ruleSet, matchRequest);
    }
    bool isSVGElement = element.isSVGElement();
    if (element.hasAttributesWithoutUpdate() && ruleSet.hasAttributeRules()) {
        bool skipSVGAnimatableAttributes = isSVGElement && !ruleSet.svgAnimatableAttributeRules().isEmpty();
        Vector<const RuleSet::RuleDataVector*, 4> ruleVectors;
        for (auto& attribute : element.attributes()) {
            if (skipSVGAnimatableAttributes && SVGElement::animatableAttributeForName(attribute.localName()) != nullQName())
                continue;
            if (auto* rules = ruleSet.attributeRules(attribute.localName(), isCaseInsensitiveForHTML))
                ruleVectors.append(rules);
        }
        for (auto* rules : ruleVectors)
            collectMatchingRulesForList(rules, ruleSet, matchRequest);
    }
    // SVG animatable attributes may not be synchronized yet.
    if (isSVGElement)
        collectMatchingRulesForList(ruleSet.svgAnimatableAttributeRules(), ruleSet, matchRequest);
    // A CSSOM change to the inline style marks the style attribute dirty instead of updating it.
    if (!ruleSet.styleAttributeRules().isEmpty() && element.mayHaveStyleAttribute())
        collectMatchingRulesForList(ruleSet.styleAttributeRules(), ruleSet, matchRequest);

    if (m_pseudoElementRequest) {
        if (m_pseudoElementRequest->type() == PseudoElementType::UserAgentPartFallback)
            collectMatchingRulesForList(ruleSet.userAgentPartRules(m_pseudoElementRequest->nameOrPart()), ruleSet, matchRequest);
        else if (!m_pseudoElementRequest->nameOrPart().isNull())
            collectMatchingRulesForList(ruleSet.namedPseudoElementRules(m_pseudoElementRequest->nameOrPart()), ruleSet, matchRequest);
    }

    if (element.isLink())
        collectMatchingRulesForList(ruleSet.linkPseudoClassRules(), ruleSet, matchRequest);
    if (matchesFocusPseudoClass(element))
        collectMatchingRulesForList(ruleSet.focusPseudoClassRules(), ruleSet, matchRequest);
    if (matchesFocusVisiblePseudoClass(element))
        collectMatchingRulesForList(ruleSet.focusVisiblePseudoClassRules(), ruleSet, matchRequest);
#if ENABLE(FULLSCREEN_API)
    if (auto* fullscreen = element.document().fullscreenIfExists(); fullscreen && fullscreen->isFullscreen())
        collectMatchingRulesForList(ruleSet.fullscreenPseudoClassRules(), ruleSet, matchRequest);
#endif
    if (&element == element.document().documentElement())
        collectMatchingRulesForList(ruleSet.rootElementRules(), ruleSet, matchRequest);
    collectMatchingRulesForList(ruleSet.tagRules(element.localName(), isCaseInsensitiveForHTML), ruleSet, matchRequest);
    collectMatchingRulesForList(ruleSet.universalRules(), ruleSet, matchRequest);

    // Shortcut selectors like "::marker" for HTML elements.
    auto pseudoElementTypes = isHTMLElement ? ruleSet.universalHTMLPseudoElementTypes() : ruleSet.universalPseudoElementTypes();
    if (m_pseudoElementRequest) {
        if (pseudoElementTypes.contains(m_pseudoElementRequest->type()))
            collectMatchingRulesForList(ruleSet.universalPseudoElementRules(), ruleSet, matchRequest);
    } else {
        // If pseudo-element is not requested then just mark the bits that tell that this element has these.
        m_matchedPseudoElements.add(pseudoElementTypes & allPublicPseudoElementTypes);
        if ((isHTMLElement ? ruleSet.universalHTMLPseudoElementBoxGeneration() : ruleSet.universalPseudoElementBoxGeneration()) == PseudoElementBoxGeneration::Normal)
            m_pseudoElementBoxGeneration = PseudoElementBoxGeneration::Normal;
    }
}


Vector<MatchedProperties>& ElementRuleCollector::declarationsForOrigin(DeclarationOrigin declarationOrigin)
{
    switch (declarationOrigin) {
    case DeclarationOrigin::UserAgent: return m_result->userAgentDeclarations;
    case DeclarationOrigin::User: return m_result->userDeclarations;
    case DeclarationOrigin::Author: return m_result->authorDeclarations;
    case DeclarationOrigin::Quirk: return m_result->quirkDeclarations;
    }
    ASSERT_NOT_REACHED();
    return m_result->authorDeclarations;
}

void ElementRuleCollector::sortAndTransferMatchedRules(DeclarationOrigin declarationOrigin)
{
    if (m_matchedRules.isEmpty())
        return;

    sortMatchedRules();

    transferMatchedRules(declarationOrigin);
}

void ElementRuleCollector::transferMatchedRules(DeclarationOrigin declarationOrigin, std::optional<ScopeOrdinal> fromScope)
{
    if (m_mode != SelectorChecker::Mode::CollectingRules) {
        auto& declarations = declarationsForOrigin(declarationOrigin);
        declarations.reserveCapacity(declarations.size() + (m_matchedRules.size() - m_matchedRuleTransferIndex));
    }

    for (; m_matchedRuleTransferIndex < m_matchedRules.size(); ++m_matchedRuleTransferIndex) {
        auto& matchedRule = m_matchedRules[m_matchedRuleTransferIndex];
        if (fromScope && matchedRule.styleScopeOrdinal < *fromScope)
            break;

        if (m_mode == SelectorChecker::Mode::CollectingRules) {
            m_matchedRuleList.append({ protect(matchedRule.ruleData->styleRule()), matchedRule.ruleData->selectorListIndex() });
            continue;
        }

        addMatchedProperties({
            matchedRule.ruleData->styleRule().properties(),
            static_cast<uint8_t>(matchedRule.ruleData->linkMatchType()),
            matchedRule.ruleData->propertyAllowlist(),
            matchedRule.styleScopeOrdinal,
            FromStyleAttribute::No,
            matchedRule.cascadeLayerPriority,
            matchedRule.ruleData->isStartingStyle()
        }, declarationOrigin);
    }
}

void ElementRuleCollector::matchAuthorRules()
{
    clearMatchedRules();

    collectMatchingRules(DeclarationOrigin::Author);

    sortAndTransferMatchedRules(DeclarationOrigin::Author);
}

bool ElementRuleCollector::matchesAnyAuthorRules()
{
    clearMatchedRules();

    collectMatchingRules(DeclarationOrigin::Author);

    if (m_mode == SelectorChecker::Mode::StyleInvalidation && m_matchedPseudoElements)
        return true;

    return !m_matchedRules.isEmpty();
}

void ElementRuleCollector::matchUserAgentPartRules(DeclarationOrigin origin)
{
    ASSERT(element().isInShadowTree());
    RefPtr shadowRoot = element().containingShadowRoot();
    if (!shadowRoot || shadowRoot->mode() != ShadowRootMode::UserAgent)
        return;

    // Look up user agent parts also from the host scope style as they are web-exposed.
    RefPtr hostRules = protect(Scope::forNode(*shadowRoot->host()))->resolver().ruleSets().styleForDeclarationOrigin(origin);
    if (!hostRules)
        return;

    collectMatchingUserAgentPartRules(*hostRules, MatchRequest { ScopeOrdinal::ContainingHost });
}

#if ENABLE(VIDEO)
void ElementRuleCollector::matchWebVTTEmbeddedStyleRules()
{
    bool mayMatchWebVTTRules = element().isInUserAgentShadowTree()
        && (element().isWebVTTElement()
        || element().userAgentPart() == UserAgentParts::cue()
        || element().userAgentPart() == UserAgentParts::internalCueBackground());

    if (!mayMatchWebVTTRules)
        return;

    RefPtr embeddedStyle = [&] -> const Style::RuleSet* {
        RefPtr cueBox = lineageOfType<TextTrackCueBox>(element()).first();
        if (!cueBox)
            return nullptr;

        RefPtr cue = cueBox->getCue();
        if (!cue)
            return nullptr;

        RefPtr track = cue->track();
        if (!track)
            return nullptr;

        return track->embeddedStyleRuleSet();
    }();

    if (!embeddedStyle)
        return;

    // WebVTT - <https://w3c.github.io/webvtt/#obtaining-css-boxes>
    // 7.3. Obtaining CSS Boxes
    // * For the purpose of determining the cascade of the declarations in STYLE blocks of a WebVTT
    //   file, the relative order of appearance of the style sheets must be the same order as they
    //   were added to the collection, and the order of appearance of the collection must be after
    //   any style sheets that apply to the associated video element’s document.
    // NOTE: The STYLE blocks of a track only apply to the cues of that track. Match them in the same
    // scope as the ::cue rules of the page, and order them after the rules of the page when everything
    // else is equal.
    MatchRequest embeddedStyleRequest { ScopeOrdinal::ContainingHost };
    embeddedStyleRequest.orderAfterUnscopedRules = true;
    collectMatchingUserAgentPartRules(*embeddedStyle, embeddedStyleRequest);
}
#endif

void ElementRuleCollector::matchHostPseudoClassRules(DeclarationOrigin origin)
{
    ASSERT(element().shadowRoot());

    RefPtr shadowRules = protect(element().shadowRoot()->styleScope())->resolver().ruleSets().styleForDeclarationOrigin(origin);
    if (!shadowRules)
        return;

    MatchRequest hostMatchRequest { ScopeOrdinal::Shadow };
    collectMatchingRulesForList(shadowRules->shadowHostRulesInUniversalBucket(), *shadowRules, hostMatchRequest);
    collectMatchingRulesForList(shadowRules->hostPseudoClassRules(), *shadowRules, hostMatchRequest);
}

void ElementRuleCollector::matchSlottedPseudoElementRules(DeclarationOrigin origin)
{
    RefPtr slot = element().assignedSlot();
    auto styleScopeOrdinal = ScopeOrdinal::FirstSlot;

    for (; slot && styleScopeOrdinal < ScopeOrdinal::SlotLimit; slot = slot->assignedSlot(), ++styleScopeOrdinal) {
        CheckedRef styleScope = Scope::forNode(*slot);
        if (!styleScope->resolver().ruleSets().isAuthorStyleDefined())
            continue;

        RefPtr scopeRules = styleScope->resolver().ruleSets().styleForDeclarationOrigin(origin);
        if (!scopeRules)
            continue;

        collectMatchingRulesForList(&scopeRules->slottedPseudoElementRules(), *scopeRules, MatchRequest { styleScopeOrdinal });
    }
}

void ElementRuleCollector::matchPartPseudoElementRules(DeclarationOrigin origin)
{
    ASSERT(element().isInShadowTree());
    if (!element().containingShadowRoot())
        return;

    bool isUserAgentPart = element().containingShadowRoot()->mode() == ShadowRootMode::UserAgent && !element().userAgentPart().isNull();

    Ref partMatchingElement = isUserAgentPart ? *element().shadowHost() : element();
    if (partMatchingElement->partNames().isEmpty() || !partMatchingElement->isInShadowTree())
        return;

    matchPartPseudoElementRulesForScope(partMatchingElement, origin);
}

void ElementRuleCollector::matchPartPseudoElementRulesForScope(const Element& partMatchingElement, DeclarationOrigin origin)
{
    RefPtr element = &partMatchingElement;
    auto styleScopeOrdinal = ScopeOrdinal::Element;

    for (; element && styleScopeOrdinal > ScopeOrdinal::ContainingHostLimit; element = element->shadowHost(), --styleScopeOrdinal) {
        CheckedRef styleScope = Scope::forNode(const_cast<Element&>(*element));
        if (!styleScope->resolver().ruleSets().isAuthorStyleDefined())
            continue;

        RefPtr hostRules = styleScope->resolver().ruleSets().styleForDeclarationOrigin(origin);
        if (!hostRules)
            continue;

        MatchRequest scopeMatchRequest { styleScopeOrdinal };
        scopeMatchRequest.matchingPartPseudoElementRules = true;

        collectMatchingRulesForList(&hostRules->partPseudoElementRules(), *hostRules, scopeMatchRequest);

        // Element may only be exposed to styling from enclosing scopes via exportparts attributes.
        if (element != &partMatchingElement && protect(element->shadowRoot())->partMappings().isEmpty())
            break;
    }
}

void ElementRuleCollector::matchSlottedPseudoElementRulesInUserAgentShadowTree(DeclarationOrigin origin)
{
    ASSERT(element().isInShadowTree());
    if (!element().isInUserAgentShadowTree())
        return;

    RefPtr host = element().shadowHost();
    if (!host)
        return;

    RefPtr slot = host->assignedSlot();
    auto styleScopeOrdinal = ScopeOrdinal::FirstSlot;

    for (; slot && styleScopeOrdinal < ScopeOrdinal::SlotLimit; slot = slot->assignedSlot(), ++styleScopeOrdinal) {
        CheckedRef styleScope = Scope::forNode(*slot);
        if (!styleScope->resolver().ruleSets().isAuthorStyleDefined())
            continue;

        RefPtr scopeRules = styleScope->resolver().ruleSets().styleForDeclarationOrigin(origin);
        if (!scopeRules)
            continue;

        collectMatchingRulesForList(&scopeRules->slottedPseudoElementRules(), *scopeRules, MatchRequest { styleScopeOrdinal });
    }
}

void ElementRuleCollector::collectMatchingUserAgentPartRules(const RuleSet& rules, const MatchRequest& matchRequest)
{
    ASSERT(element().isInUserAgentShadowTree());

#if ENABLE(VIDEO)
    if (element().isWebVTTElement() || element().userAgentPart() == UserAgentParts::cue())
        collectMatchingRulesForList(&rules.cuePseudoRules(), rules, matchRequest);
#endif
    if (auto& part = element().userAgentPart(); !part.isEmpty())
        collectMatchingRulesForList(rules.userAgentPartRules(part), rules, matchRequest);
}

void ElementRuleCollector::matchUserRules()
{
    clearMatchedRules();

    collectMatchingRules(DeclarationOrigin::User);

    sortAndTransferMatchedRules(DeclarationOrigin::User);
}

void ElementRuleCollector::matchQuirkRules()
{
    if (!m_quirkStyle)
        return;

    clearMatchedRules();

    collectMatchingRules(DeclarationOrigin::Quirk);

    sortAndTransferMatchedRules(DeclarationOrigin::Quirk);
}

void ElementRuleCollector::matchUARules()
{
    // First we match rules from the user agent sheet.
    auto& userAgentSheets = UserAgentStyle::sheets();
    matchUARules(m_isPrintStyle ? *userAgentSheets.defaultPrintStyle : *userAgentSheets.defaultStyle);

    // In quirks mode, we match rules from the quirks user agent sheet.
    if (element().document().inQuirksMode())
        matchUARules(*userAgentSheets.defaultQuirksStyle);

    if (m_userAgentMediaQueryStyle)
        matchUARules(*m_userAgentMediaQueryStyle);

    if (m_dynamicViewTransitionsStyle)
        matchUARules(*m_dynamicViewTransitionsStyle);
}

void ElementRuleCollector::matchUARules(const RuleSet& rules)
{
    clearMatchedRules();

    collectMatchingRules(rules, MatchRequest { });

    sortAndTransferMatchedRules(DeclarationOrigin::UserAgent);
}

static Vector<AtomString> classListForNamedViewTransitionPseudoElement(const Document& document, const AtomString& name)
{
    RefPtr activeViewTransition = document.activeViewTransition();
    if (!activeViewTransition)
        return { };

    ASSERT(!name.isNull());

    auto* capturedElement = activeViewTransition->namedElements().get(name);
    if (!capturedElement)
        return { };

    return capturedElement->classList;
}

inline bool ElementRuleCollector::ruleMatches(const RuleData& ruleData, unsigned& specificity, ScopeOrdinal styleScopeOrdinal, const ScopingRootWithDistance* scopingRoot)
{
    // We know a sufficiently simple single part selector matches simply because we found it from the rule hash when filtering the RuleSet.
    // This is limited to HTML only so we don't need to check the namespace (because of tag name match).
    auto matchBasedOnRuleHash = ruleData.matchBasedOnRuleHash();
    ASSERT(styleScopeOrdinal != ScopeOrdinal::Shadow || matchBasedOnRuleHash == MatchBasedOnRuleHash::None);
    if (matchBasedOnRuleHash != MatchBasedOnRuleHash::None && element().isHTMLElement()) {
        ASSERT_WITH_MESSAGE(!m_pseudoElementRequest, "If we match based on the rule hash while collecting for a particular pseudo element ID, we would add incorrect rules for that pseudo element ID. We should never end in ruleMatches() with a pseudo element if the ruleData cannot match any pseudo element.");

        switch (matchBasedOnRuleHash) {
        case MatchBasedOnRuleHash::None:
            ASSERT_NOT_REACHED();
            break;
        case MatchBasedOnRuleHash::Universal:
            specificity = 0;
            break;
        case MatchBasedOnRuleHash::ClassA:
            specificity = static_cast<unsigned>(SelectorSpecificityIncrement::ClassA);
            break;
        case MatchBasedOnRuleHash::ClassB:
            specificity = static_cast<unsigned>(SelectorSpecificityIncrement::ClassB);
            break;
        case MatchBasedOnRuleHash::ClassC:
            specificity = static_cast<unsigned>(SelectorSpecificityIncrement::ClassC);
            break;
        }
        return true;
    }

#if ENABLE(CSS_SELECTOR_JIT)
    auto& compiledSelector = ruleData.compiledSelector();
    const bool compilerEnabled = element().document().settings().cssSelectorJITCompilerEnabled();

    if (compilerEnabled) {
        if (compiledSelector.status == SelectorCompilationStatus::NotCompiled)
            SelectorCompiler::compileSelector(compiledSelector, ruleData.selector(), SelectorCompiler::SelectorContext::RuleCollector);

        if (compiledSelector.status == SelectorCompilationStatus::SimpleSelectorChecker) {
            compiledSelector.wasUsed();

#if !ASSERT_MSG_DISABLED
            unsigned ignoreSpecificity;
            ASSERT_WITH_MESSAGE(!SelectorCompiler::ruleCollectorSimpleSelectorChecker(compiledSelector, &element(), &ignoreSpecificity) || !m_pseudoElementRequest, "When matching pseudo elements, we should never compile a selector checker without context unless it cannot match anything.");
#endif
            bool selectorMatches = SelectorCompiler::ruleCollectorSimpleSelectorChecker(compiledSelector, &element(), &specificity);
            // Compiled selectors do not implement featureless matching, so they must never claim to match the shadow host.
            ASSERT(styleScopeOrdinal != ScopeOrdinal::Shadow || !selectorMatches);

            return selectorMatches;
        }
    }
#endif // ENABLE(CSS_SELECTOR_JIT)

    SelectorChecker::CheckingContext context(m_mode);
    if (m_pseudoElementRequest) {
        auto pseudoElementIdentifier = m_pseudoElementRequest->identifier();
        context.setRequestedPseudoElement(pseudoElementIdentifier);
        context.scrollbarState = m_pseudoElementRequest->scrollbarState();
        if (isNamedViewTransitionPseudoElement(pseudoElementIdentifier))
            context.classList = classListForNamedViewTransitionPseudoElement(protect(element().document()), pseudoElementIdentifier.nameOrPart);
    }
    context.styleScopeOrdinal = styleScopeOrdinal;
    context.selectorMatchingState = m_selectorMatchingState;
    if (scopingRoot) {
        context.scope = scopingRoot->scopingRoot;
        context.scopingRootMatchesVisited = scopingRoot->matchesVisited;
    }

    bool selectorMatches;
#if ENABLE(CSS_SELECTOR_JIT)
    if (compilerEnabled && compiledSelector.status == SelectorCompilationStatus::SelectorCheckerWithCheckingContext) {
        compiledSelector.wasUsed();
        selectorMatches = SelectorCompiler::ruleCollectorSelectorCheckerWithCheckingContext(compiledSelector, &element(), &context, &specificity);
        // Compiled selectors do not implement featureless matching, so they must never claim to match the shadow host.
        ASSERT(styleScopeOrdinal != ScopeOrdinal::Shadow || !selectorMatches);
    } else
#endif // ENABLE(CSS_SELECTOR_JIT)
    {
        auto& selector = ruleData.selector();
        // Slow path.
        SelectorChecker selectorChecker(element().document());
        selectorMatches = selectorChecker.match(selector, element(), context);
        if (selectorMatches)
            specificity = selector.computeSpecificity();
    }

    m_matchedPseudoElements.add(context.publicPseudoElements);
    if (ruleData.pseudoElementBoxGeneration() == PseudoElementBoxGeneration::Normal && !context.publicPseudoElements.isEmpty())
        m_pseudoElementBoxGeneration = PseudoElementBoxGeneration::Normal;
    m_styleRelations.appendVector(context.styleRelations);

    return selectorMatches;
}

void ElementRuleCollector::collectMatchingRulesForListSlow(const RuleSet::RuleDataVector& rules, const RuleSet& ruleSet, const MatchRequest& matchRequest)
{
    for (auto& ruleData : rules) {
        if (!ruleData.isEnabled()) [[unlikely]]
            continue;

        if (!ruleData.canMatchPseudoElement() && m_pseudoElementRequest)
            continue;

        if (m_selectorMatchingState && m_selectorMatchingState->selectorFilter.fastRejectSelector(ruleData.descendantSelectorIdentifierHashes()))
            continue;

        if (ruleSet.hasContainerQueries() && !containerQueriesMatch(ruleData, ruleSet, matchRequest)) {
            if (ruleData.pseudoElementBoxGeneration() == PseudoElementBoxGeneration::Normal)
                m_pseudoElementBoxGeneration = PseudoElementBoxGeneration::Normal;
            continue;
        }

        std::optional<Vector<ScopingRootWithDistance>> scopingRoots;
        if (ruleSet.hasScopeRules()) {
            auto [result, roots] = scopeRulesMatch(ruleData, ruleSet, matchRequest);
            if (!result)
                continue;
            scopingRoots = WTF::move(roots);
        }

        // If the rule has no properties to apply, then ignore it in the non-debug mode.
        if (ruleData.styleRule().properties().isEmpty() && !m_shouldIncludeEmptyRules)
            continue;

        auto addRuleIfMatches = [&] (const ScopingRootWithDistance* scopingRootWithDistance = nullptr) {
            unsigned specificity;
            auto distance = [&] {
                // compareRules() orders rules with a smaller scoping root distance after rules with
                // a larger one, and unscoped rules have the largest distance. Give the rules that
                // must come after unscoped rules a distance just below it, so that ordering them
                // doesn't need another comparison in compareRules().
                if (scopingRootWithDistance)
                    return scopingRootWithDistance->distance;
                if (matchRequest.orderAfterUnscopedRules)
                    return std::numeric_limits<unsigned>::max() - 1;
                return std::numeric_limits<unsigned>::max();
            }();
            if (ruleMatches(ruleData, specificity, matchRequest.styleScopeOrdinal, scopingRootWithDistance))
                addMatchedRule(ruleData, specificity, distance, ruleSet, matchRequest);
        };

        if (scopingRoots) {
            for (auto& scopingRoot : *scopingRoots) {
                addRuleIfMatches(&scopingRoot);
                if (isFirstMatchModeAndHasMatchedAnyRules())
                    return;
            }
            continue;
        }

        addRuleIfMatches();
        if (isFirstMatchModeAndHasMatchedAnyRules())
            return;
    }
}

bool ElementRuleCollector::containerQueriesMatch(const RuleData& ruleData, const RuleSet& ruleSet, const MatchRequest& matchRequest)
{
    auto queries = ruleSet.containerQueriesFor(ruleData);

    if (queries.isEmpty())
        return true;

    // Style bits indicating which pseudo-elements match are set during regular element matching. Container queries need to be evaluate in the right mode.
    auto selectionMode = [&] {
        if (matchRequest.matchingPartPseudoElementRules)
            return ContainerQueryEvaluator::SelectionMode::PartPseudoElement;
        if (ruleData.canMatchPseudoElement() && !complexSelectorMatchesElementBackedPseudoElement(ruleData.selector()))
            return ContainerQueryEvaluator::SelectionMode::PseudoElement;
        return ContainerQueryEvaluator::SelectionMode::Element;
    }();

    auto* containerQueryEvaluationState = m_selectorMatchingState ? &m_selectorMatchingState->containerQueryEvaluationState : nullptr;

    // "Style rules defined on an element inside multiple nested container queries apply when all of the wrapping container queries are true for that element."
    ContainerQueryEvaluator evaluator(element(), selectionMode, matchRequest.styleScopeOrdinal, containerQueryEvaluationState);
    for (auto& containerRule : queries) {
        if (!evaluator.evaluate(containerRule->containerQuery()))
            return false;
    }
    return true;
}

std::pair<bool, std::optional<Vector<ElementRuleCollector::ScopingRootWithDistance>>> ElementRuleCollector::scopeRulesMatch(const RuleData& ruleData, const RuleSet& ruleSet, const MatchRequest& matchRequest)
{
    auto scopeRules = ruleSet.scopeRulesFor(ruleData);

    if (scopeRules.isEmpty())
        return { true, { } };

    SelectorChecker checker(element().rootElement()->document());
    SelectorChecker::CheckingContext context(m_mode);
    context.styleScopeOrdinal = matchRequest.styleScopeOrdinal;

    Vector<ScopingRootWithDistance> scopingRoots;
    auto isWithinScope = [&](auto& rule) {
        auto previousScopingRoots = WTF::move(scopingRoots);
        // The last rule (=innermost @scope rule) determines the scoping roots
        scopingRoots.clear();

        auto findScopingRoots = [&](const auto& selectorList) {
            unsigned distance = 0;
            RefPtr ancestor = &element();
            bool shadowHostCrossed = false;
            // Scope root traversal normally stops at shadow boundaries so document-scoped rules don't
            // leak into shadow trees. However, slotted elements live in the light DOM, so the traversal
            // must cross the shadow host to find scope roots in the containing document.
            bool stopsAtShadowBoundary = element().containingShadowRoot() || context.styleScopeOrdinal == Style::ScopeOrdinal::Shadow;
            while (ancestor && !shadowHostCrossed) {
                auto subContext = context;
                if (stopsAtShadowBoundary) {
                    if (auto* shadowRoot = ancestor->shadowRoot(); shadowRoot && shadowRoot->mode() != ShadowRootMode::UserAgent) {
                        subContext.styleScopeOrdinal = Style::ScopeOrdinal::Shadow;
                        shadowHostCrossed = true;
                    }
                }
                for (const auto& selector : selectorList) {
                    auto appendIfMatch = [&] (std::optional<ScopingRootWithDistance> previousScopingRoot = { }) {
                        if (previousScopingRoot) {
                            if (distance > previousScopingRoot->distance)
                                return;
                            subContext.scope = previousScopingRoot->scopingRoot;
                        }
                        // Reset visited flag for each scoping root evaluation
                        subContext.scopingRootMatchesVisited = false;
                        subContext.isEvaluatingScopingRoot = true;
                        auto match = checker.match(selector, *ancestor, subContext);
                        m_styleRelations.appendVector(subContext.styleRelations);
                        subContext.styleRelations.clear();
                        if (match)
                            scopingRoots.append({ ancestor, distance, subContext.scopingRootMatchesVisited });
                    };
                    if (previousScopingRoots.isEmpty())
                        appendIfMatch();
                    else {
                        for (const auto& previousScopingRoot : previousScopingRoots)
                            appendIfMatch(previousScopingRoot);
                    }
                }

                ++distance;
                ancestor = ancestor->parentOrShadowHostElement();
            }
        };
        /* 
        An element is in scope if:
            It is an inclusive descendant of the scoping root, and
            It is not an inclusive descendant of a scoping limit.
        */
        auto isWithinScopingRootsAndScopeEnd = [&](const CSSSelectorList& scopeEnd) {
            auto match = [&] (const auto* scopingRoot, const auto& selector) {
                auto subContext = context;
                subContext.scope = scopingRoot;
                CheckedPtr ancestor = &element();
                while (ancestor) {
                    auto match = checker.match(selector, *ancestor, subContext);
                    if (match)
                        return true;
                    if (ancestor == scopingRoot) {
                        // The end of the scope can't be an ancestor of the start of the scope.
                        return false;
                    }
                    ancestor = ancestor->parentOrShadowHostElement();
                }
                return false;
            };

            Vector<ScopingRootWithDistance> scopingRootsWithinScope;
            for (auto& scopingRootWithDistance : scopingRoots) {
                bool anyScopingLimitMatch = false;
                for (const auto& selector : scopeEnd) {
                    if (match(scopingRootWithDistance.scopingRoot.get(), selector)) {
                        anyScopingLimitMatch = true;
                        break;
                    }
                }
                if (!anyScopingLimitMatch)
                    scopingRootsWithinScope.append(scopingRootWithDistance);
            }
            return scopingRootsWithinScope;
        };

        const auto& scopeStart = rule->scopeStart();
        if (!scopeStart.isEmpty()) {
            findScopingRoots(scopeStart);
            if (scopingRoots.isEmpty())
                return false;
        } else {
            // The scoping root is the parent element of the owner node of the stylesheet where the @scope rule is defined. (If no such element exists, then the scoping root is the root of the containing node tree.
            RefPtr styleSheetContents = rule->styleSheetContents().get();
            if (!styleSheetContents)
                return false;

            styleSheetContents = styleSheetContents->rootStyleSheet();
            ASSERT(styleSheetContents);
            if (!styleSheetContents)
                return false;

            auto appendImplicitScopingRoot = [&](const auto* client) {

                auto addScopingRootWithDistance = [&](auto* scopingRoot) {
                    const auto* ancestor = &element();
                    unsigned distance = 0;
                    while (ancestor) {
                        if (ancestor == scopingRoot)
                            break;
                        ancestor = ancestor->parentElement();
                        ++distance;
                    }
                    scopingRoots.append({ scopingRoot, distance });
                };

                CheckedPtr owner = client->ownerNode();
                if (owner) {
                    // Regular stylesheet with owner node (e.g., <style> element).
                    // Find the parent node of the <style>.
                    CheckedPtr implicitParentNode = owner->parentOrShadowHostElement();
                    if (!implicitParentNode)
                        return;
                    addScopingRootWithDistance(implicitParentNode.get());
                } else {
                    // Constructed stylesheet without owner node.
                    // Use the shadow host as scoping root for adopting shadow roots, and the document itself for adopting documents.
                    for (CheckedRef adoptingTreeScope : client->adoptingTreeScopes()) {
                        if (CheckedPtr shadowRoot = dynamicDowncast<ShadowRoot>(adoptingTreeScope)) {
                            CheckedPtr shadowHost = shadowRoot->host();
                            if (shadowHost && &shadowHost->document() == &this->element().document())
                                addScopingRootWithDistance(shadowHost.get());
                        } else if (adoptingTreeScope.ptr() == &this->element().document())
                            addScopingRootWithDistance(adoptingTreeScope.ptr());
                    }
                }
            };

            // Each client might act as a scoping root.
            for (const auto& client : styleSheetContents->clients())
                appendImplicitScopingRoot(client);
        }

        const auto& scopeEnd = rule->scopeEnd();
        if (!scopeEnd.isEmpty()) {
            auto scopingRootsWithinScope = isWithinScopingRootsAndScopeEnd(scopeEnd);
            if (scopingRootsWithinScope.isEmpty())
                return false;
            scopingRoots = WTF::move(scopingRootsWithinScope);
        }
        // element is in the @scope donut
        return true;
    };

    // We need to respect each nested @scope to collect this rule
    for (auto& rule : scopeRules) {
        if (!isWithinScope(rule))
            return { false, { } };
    }

    return { true, WTF::move(scopingRoots) };
}

NODELETE static inline bool compareRules(MatchedRule r1, MatchedRule r2)
{
    // For normal properties the earlier scope wins. This may be reversed by !important which is handled when resolving cascade.
    if (r1.styleScopeOrdinal != r2.styleScopeOrdinal)
        return r1.styleScopeOrdinal > r2.styleScopeOrdinal;

    if (r1.cascadeLayerPriority != r2.cascadeLayerPriority)
        return r1.cascadeLayerPriority < r2.cascadeLayerPriority;

    if (r1.specificity != r2.specificity)
        return r1.specificity < r2.specificity;

    // Rule with the smallest distance has priority.
    if (r1.scopingRootDistance != r2.scopingRootDistance)
        return r2.scopingRootDistance < r1.scopingRootDistance;

    return r1.ruleData->position() < r2.ruleData->position();
}

void ElementRuleCollector::sortMatchedRules()
{
    std::ranges::sort(m_matchedRules, compareRules);
}

void ElementRuleCollector::matchAllRules(bool matchAuthorAndUserStyles, bool includeSMILProperties)
{
    matchUARules();

    // Now we check user sheet rules.
    if (matchAuthorAndUserStyles)
        matchUserRules();

    if (auto* styledElement = dynamicDowncast<StyledElement>(element())) {
        if (RefPtr presentationalHintStyle = styledElement->presentationalHintStyle()) {
            // https://html.spec.whatwg.org/#presentational-hints

            // Presentation attributes in SVG elements tend to be unique and not restyled often. Avoid bloating the cache.
            // FIXME: Refcount is an imperfect proxy for sharing within a single document.
            static constexpr auto matchedDeclarationsCacheSharingThreshold = 4;
            // A mutable style changes in place, so its properties are always applied.
            bool allowFullCaching = !presentationalHintStyle->isMutable()
                && (!styledElement->isSVGElement() || presentationalHintStyle->refCount() > matchedDeclarationsCacheSharingThreshold + 1); // +1 for the local reference.

            auto isCacheable = allowFullCaching ? IsCacheable::Yes : IsCacheable::Partially;
            addElementStyleProperties(WTF::move(presentationalHintStyle), RuleSet::cascadeLayerPriorityForPresentationalHints, isCacheable);
        }

        // Tables and table cells share an additional presentation style that must be applied
        // after all attributes, since their style depends on the values of multiple attributes.
        addElementStyleProperties(protect(styledElement->additionalPresentationalHintStyle()), RuleSet::cascadeLayerPriorityForPresentationalHints);

        if (auto* htmlElement = dynamicDowncast<HTMLElement>(element())) {
            if (auto textDirection = computeTextDirectionIfDirIsAuto(*htmlElement)) {
                auto& properties = *textDirection == TextDirection::LTR ? leftToRightDeclarationSingleton() : rightToLeftDeclarationSingleton();
                addMatchedProperties({ properties }, DeclarationOrigin::Author);
            }
        }
    }

    if (matchAuthorAndUserStyles) {
        clearMatchedRules();

        collectMatchingRules(DeclarationOrigin::Author);
        sortMatchedRules();

        transferMatchedRules(DeclarationOrigin::Author, ScopeOrdinal::Element);

        // Inline style behaves as if it has higher specificity than any rule.
        addElementInlineStyleProperties(includeSMILProperties);

        // Rules from the host scopes override inline style.
        transferMatchedRules(DeclarationOrigin::Author);

        matchQuirkRules();
    }
}

void ElementRuleCollector::addElementInlineStyleProperties(bool includeSMILProperties)
{
    auto* styledElement = dynamicDowncast<StyledElement>(element());
    if (!styledElement)
        return;

    if (RefPtr inlineStyle = styledElement->inlineStyle()) {
        auto isInlineStyleCacheable = inlineStyle->isMutable() ? IsCacheable::No : IsCacheable::Yes;
        addElementStyleProperties(WTF::move(inlineStyle), RuleSet::cascadeLayerPriorityForUnlayered, isInlineStyleCacheable, FromStyleAttribute::Yes);
    }

    if (includeSMILProperties) {
        if (auto* svgElement = dynamicDowncast<SVGElement>(element()))
            addElementStyleProperties(protect(svgElement->animatedSMILStyleProperties()), RuleSet::cascadeLayerPriorityForUnlayered, IsCacheable::No);
    }
}

void ElementRuleCollector::addMatchedProperties(MatchedProperties&& matchedProperties, DeclarationOrigin declarationOrigin)
{
    auto& declarations = declarationsForOrigin(declarationOrigin);
    if (!declarations.isEmpty() && declarations.last() == matchedProperties) {
        // It might also be beneficial to overwrite the previous declaration (insteading of appending) if it affects the same exact properties.
        return;
    }
    if (matchedProperties.isStartingStyle == IsStartingStyle::Yes)
        m_result->hasStartingStyle = true;

    if (matchedProperties.isCacheable == IsCacheable::Partially && !m_result->isCompletelyNonCacheable) {
        for (auto property : matchedProperties.properties.get())
            m_result->nonCacheablePropertyIds.append(property.id());
    }
    if (matchedProperties.isCacheable == IsCacheable::No) {
        m_result->isCompletelyNonCacheable = true;
        m_result->nonCacheablePropertyIds.clear();
    }

    declarations.append(WTF::move(matchedProperties));
}

void ElementRuleCollector::addAuthorKeyframeRules(const StyleRuleKeyframe& keyframe)
{
    ASSERT(m_result->authorDeclarations.isEmpty());
    auto propertyAllowlist = m_pseudoElementRequest ? propertyAllowlistForPseudoElement(m_pseudoElementRequest->type()) : PropertyAllowlist::None;
    m_result->authorDeclarations.append({ keyframe.properties(), SelectorChecker::MatchAll, propertyAllowlist });
}

} // namespace WebCore::Style
