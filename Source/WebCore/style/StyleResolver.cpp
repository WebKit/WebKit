/*
 * Copyright (C) 1999 Lars Knoll (knoll@kde.org)
 * Copyright (C) 2004-2005 Allan Sandfeld Jensen (kde@carewolf.com)
 * Copyright (C) 2006, 2007 Nicholas Shanks (webkit@nickshanks.com)
 * Copyright (C) 2005-2019 Apple Inc. All rights reserved.
 * Copyright (C) 2007 Alexey Proskuryakov <ap@webkit.org>
 * Copyright (C) 2007, 2008 Eric Seidel <eric@webkit.org>
 * Copyright (C) 2008, 2009 Torch Mobile Inc. All rights reserved. (http://www.torchmobile.com/)
 * Copyright (c) 2011, Code Aurora Forum. All rights reserved.
 * Copyright (C) Research In Motion Limited 2011. All rights reserved.
 * Copyright (C) 2012, 2013 Google Inc. All rights reserved.
 * Copyright (C) 2014 Igalia S.L.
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
#include "StyleResolver.h"

#include "BlendingKeyframes.h"
#include "CSSCustomPropertyValue.h"
#include "CSSFontSelector.h"
#include "CSSKeywordValueInlines.h"
#include "CSSKeyframeRule.h"
#include "CSSKeyframesRule.h"
#include "CSSNestedDeclarations.h"
#include "CSSPropertyNames.h"
#include "CSSSelector.h"
#include "CSSStyleRule.h"
#include "CSSStyleSheet.h"
#include "CSSViewTransitionRule.h"
#include "CompositeOperation.h"
#include "CustomFunctionRegistry.h"
#include "DocumentInlines.h"
#include "DocumentResourceLoader.h"
#include "DocumentView.h"
#include "ElementRuleCollector.h"
#include "FontCascadeInlines.h"
#include "FrameSelection.h"
#include "InspectorInstrumentation.h"
#include "LocalFrame.h"
#include "LocalFrameView.h"
#include "Logging.h"
#include "MatchResultCache.h"
#include "MediaList.h"
#include "MutableCSSSelector.h"
#include "NodeInlinesLight.h"
#include "NodeRenderStyle.h"
#include "PageRuleCollector.h"
#include "PseudoElementIdentifier.h"
#include "RenderScrollbar.h"
#include "RenderStyleConstants.h"
#include "RenderView.h"
#include "ResolvedStyle.h"
#include "RuleSet.h"
#include "RuleSetBuilder.h"
#include "SVGDocumentExtensions.h"
#include "SVGElement.h"
#include "SVGElementTypeHelpers.h"
#include "SVGFontFaceElement.h"
#include "SVGSVGElement.h"
#include "Settings.h"
#include "ShadowRoot.h"
#include "SharedStringHash.h"
#include "StyleAdjuster.h"
#include "StyleBuilder.h"
#include "StyleBuilderStateInlines.h"
#include "StyleComputedStyle+GettersInlines.h"
#include "StyleComputedStyle+SettersInlines.h"
#include "StyleEasingFunction.h"
#include "StyleFontSizeFunctions.h"
#include "StyleKeyword+Mappings.h"
#include "StylePrimitiveNumericTypes+DeprecatedConversions.h"
#include "StyleProperties.h"
#include "StylePropertyShorthand.h"
#include "StyleResolveForDocument.h"
#include "StyleRule.h"
#include "StyleScope.h"
#include "StyleSheetContents.h"
#include "StyleSingleAnimationRangeName.h"
#include "TimingFunction.h"
#include "UserAgentParts.h"
#include "UserAgentStyle.h"
#include "VisibilityAdjustment.h"
#include "VisitedLinkState.h"
#include "WebAnimationTypes.h"
#include "WebKitFontFamilyNames.h"
#include <wtf/HashFunctions.h>
#include <wtf/HashTraits.h>
#include <wtf/MainThread.h>
#include <wtf/Seconds.h>
#include <wtf/StdLibExtras.h>
#include <wtf/TZoneMallocInlines.h>
#include <wtf/Vector.h>
#include <wtf/text/AtomStringHash.h>

namespace WebCore::Style {

using namespace HTMLNames;

WTF_MAKE_TZONE_ALLOCATED_IMPL(Resolver);

class Resolver::State {
public:
    State() = default;
    State(const Element& element, const Style::ComputedStyle* parentStyle, const Style::ComputedStyle* documentElementStyle, TreeResolutionState* treeResolutionState, const Style::ComputedStyle* parentHighlightStyle = nullptr)
        : m_element(&element)
        , m_parentStyle(parentStyle)
        , m_parentHighlightStyle(parentHighlightStyle)
        , m_treeResolutionState(treeResolutionState)
    {
        ASSERT(element.isConnected());

        auto& document = element.document();
        auto* documentElement = document.documentElement();
        if (!documentElement || documentElement == &element)
            m_rootElementStyle = document.initialContainingBlockStyle();
        else if (documentElementStyle)
            m_rootElementStyle = documentElementStyle;
        else if (auto* documentElementRenderStyle = documentElement->renderStyle())
            m_rootElementStyle = documentElementRenderStyle;
        else
            m_rootElementStyle = document.initialContainingBlockStyle();
    }

    NODELETE const Element* element() const { return m_element; }

    void setStyle(std::unique_ptr<Style::ComputedStyle> style) { m_style = WTF::move(style); }
    NODELETE Style::ComputedStyle* style() const { return m_style.get(); }
    std::unique_ptr<Style::ComputedStyle> takeStyle() { return WTF::move(m_style); }

    void setParentStyle(std::unique_ptr<Style::ComputedStyle> parentStyle)
    {
        m_ownedParentStyle = WTF::move(parentStyle);
        m_parentStyle = m_ownedParentStyle.get();
    }
    NODELETE const Style::ComputedStyle* parentStyle() const { return m_parentStyle; }
    NODELETE const Style::ComputedStyle* parentHighlightStyle() const { return m_parentHighlightStyle; }
    NODELETE const Style::ComputedStyle* rootElementStyle() const { return m_rootElementStyle; }

    NODELETE CheckedPtr<TreeResolutionState> treeResolutionState() { return m_treeResolutionState; }

    void addAnchorFunctionResolution(const AnchorFunctionResolution& resolution) { m_anchorFunctionResolution.add(resolution); }
    const AnchorFunctionResolution& anchorFunctionResolution() const { return m_anchorFunctionResolution; }

private:
    const Element* m_element { };
    std::unique_ptr<Style::ComputedStyle> m_style;
    const Style::ComputedStyle* m_parentStyle { };
    const Style::ComputedStyle* m_parentHighlightStyle { };
    std::unique_ptr<const Style::ComputedStyle> m_ownedParentStyle;
    const Style::ComputedStyle* m_rootElementStyle { };

    CheckedPtr<TreeResolutionState> m_treeResolutionState;
    AnchorFunctionResolution m_anchorFunctionResolution;
};

Ref<Resolver> Resolver::create(Document& document, ScopeType scopeType)
{
    return adoptRef(*new Resolver(document, scopeType));
}

Resolver::Resolver(Document& document, ScopeType scopeType)
    : m_document(document)
    , m_scopeType(scopeType)
    , m_ruleSets(*this)
    , m_matchedDeclarationsCache(*this)
    , m_matchAuthorAndUserStyles(protect(document.settings())->authorAndUserStylesEnabled())
{
    initialize();
}

void Resolver::initialize()
{
    UserAgentStyle::initDefaultStyleSheet();

    CheckedPtr view = document().view();
    if (view)
        m_mediaQueryEvaluator = MQ::MediaQueryEvaluator { view->mediaType(), document() };
    else
        m_mediaQueryEvaluator = MQ::MediaQueryEvaluator { };

    m_ruleSets.resetAuthorStyle();
    m_ruleSets.resetUserAgentMediaQueryStyle();
}

Resolver::~Resolver()
{
    RELEASE_ASSERT(isMainThread());
}

Document& Resolver::document()
{
    return *m_document;
}

const Document& Resolver::document() const
{
    return *m_document;
}

const Settings& Resolver::settings() const
{
    return document().settings();
}

void Resolver::addCurrentSVGFontFaceRules()
{
    if (document().svgExtensionsIfExists()) {
        auto& svgFontFaceElements = document().svgExtensionsIfExists()->svgFontFaceElements();
        for (Ref svgFontFaceElement : svgFontFaceElements)
            protect(protect(document())->fontSelector())->addFontFaceRule(svgFontFaceElement->fontFaceRule(), svgFontFaceElement->isInUserAgentShadowTree());
    }
}

void Resolver::appendAuthorStyleSheets(std::span<const Ref<CSSStyleSheet>> styleSheets)
{
    m_ruleSets.appendAuthorStyleSheets(styleSheets, &m_mediaQueryEvaluator, m_inspectorCSSOMWrappers);

    if (CheckedPtr renderView = document().renderView())
        renderView->style().fontCascade().update(&protect(document())->fontSelector());
}

KeyframesRuleMap& Resolver::userAgentKeyframes()
{
    static NeverDestroyed<KeyframesRuleMap> keyframes;
    return keyframes;
}

void Resolver::addUserAgentKeyframeStyle(Ref<StyleRuleKeyframes>&& rule)
{
    const auto& animationName = rule->name();
    userAgentKeyframes().set(animationName, WTF::move(rule));
}

// This is a simplified style setting function for keyframe styles
void Resolver::addKeyframeStyle(Ref<StyleRuleKeyframes>&& rule)
{
    const auto& animationName = rule->name();
    m_keyframesRuleMap.set(animationName, WTF::move(rule));
    protect(document())->keyframesRuleDidChange(animationName);
}

auto Resolver::initializeStateAndStyle(const Element& element, const ResolutionContext& context, std::unique_ptr<Style::ComputedStyle>&& initialStyle) -> State
{
    auto state = State { element, context.parentStyle, context.documentElementStyle, context.treeResolutionState.get() };

    if (initialStyle)
        state.setStyle(WTF::move(initialStyle));
    else if (state.parentStyle()) {
        state.setStyle(Style::ComputedStyle::createPtrWithRegisteredInitialValues(document().customPropertyRegistry()));
        if (&element == document().documentElement() && !context.isSVGUseTreeRoot) {
            // Initial values for custom properties are inserted to the document element style. Don't overwrite them.
            state.style()->inheritIgnoringCustomPropertiesFrom(*state.parentStyle());
        } else
            state.style()->inheritFrom(*state.parentStyle());
    } else {
        state.setStyle(defaultStyleForElement(&element));
        state.setParentStyle(Style::ComputedStyle::clonePtr(protect(*state.style())));
    }

    // BuilderState::useSVGZoomRulesForLength equivalent
    if (is<SVGElement>(element) && !(is<SVGSVGElement>(element) && element.parentNode()))
        state.style()->setUseSVGZoomRulesForLength(true);

    if (element.isLink()) {
        CheckedRef style = *state.style();
        style->setIsLink(true);
        InsideLink linkState = protect(protect(document())->visitedLinkState())->determineLinkState(element);
        if (linkState != InsideLink::NotInside) {
            bool forceVisited = InspectorInstrumentation::forcePseudoState(element, CSSSelector::PseudoClass::Visited);
            if (forceVisited)
                linkState = InsideLink::InsideVisited;
        }
        style->setInsideLink(linkState);
    }

    return state;
}

BuilderContext Resolver::builderContext(State& state) const
{
    return {
        .document = document(),
        .parentStyle = state.parentStyle(),
        .parentHighlightStyle = state.parentHighlightStyle(),
        .rootElementStyle = state.rootElementStyle(),
        .element = state.element(),
        .treeResolutionState = state.treeResolutionState()
    };
}

UnadjustedStyle Resolver::unadjustedStyleForElement(Element& element, const ResolutionContext& context, RuleMatchingBehavior matchingBehavior)
{
    auto state = initializeStateAndStyle(element, context);
    auto& style = *state.style();

    UserAgentStyle::ensureDefaultStyleSheetsForElement(element);

    ElementRuleCollector collector(element, m_ruleSets, context.selectorMatchingState);
    collector.setMedium(m_mediaQueryEvaluator);
    collector.matchAllRules(m_matchAuthorAndUserStyles, matchingBehavior != RuleMatchingBehavior::MatchAllRulesExcludingSMIL);

    auto matchedPseudoElements = collector.matchedPseudoElements();
    // https://drafts.csswg.org/css-pseudo-4/#highlight-cascade
    // A highlight pseudo-element exists whenever it exists for the parent element, since it inherits
    // from it even with no rules of its own.
    if (state.parentStyle())
        matchedPseudoElements.add(state.parentStyle()->highlightPseudoElementTypes());
    if (matchedPseudoElements)
        style.setHasPseudoStyles(matchedPseudoElements, collector.pseudoElementBoxGeneration());

    Ref matchResult = collector.releaseMatchResult();
    applyMatchedProperties(state, matchResult);

    return {
        .style = state.takeStyle(),
        .relations = collector.styleRelations().isEmpty() ? nullptr : makeUnique<Relations>(collector.styleRelations()),
        .matchResult = WTF::move(matchResult),
        .anchorFunctionResolution = state.anchorFunctionResolution()
    };
}

ResolvedStyle Resolver::styleForElement(Element& element, const ResolutionContext& context, RuleMatchingBehavior matchingBehavior)
{
    auto unadjustedStyle = unadjustedStyleForElement(element, context, matchingBehavior);
    auto& parentStyle = context.parentStyle ? *context.parentStyle : Style::ComputedStyle::defaultStyleSingleton();

    auto style = WTF::move(unadjustedStyle.style);

    Adjuster adjuster(document(), parentStyle, context.parentBoxStyle, &element);
    adjuster.adjust(*style);

    return {
        .style = WTF::move(style),
        .relations = WTF::move(unadjustedStyle.relations),
        .matchResult = WTF::move(unadjustedStyle.matchResult),
        .anchorFunctionResolution = unadjustedStyle.anchorFunctionResolution
    };
}

UnadjustedStyle Resolver::unadjustedStyleForCachedMatchResult(Element& element, const ResolutionContext& context, CachedMatchResult&& cachedResult)
{
    auto& unadjustedStyle = cachedResult.unadjustedStyle;

    if (cachedResult.changedProperties.isEmpty()) {
        // The cached result can be used as-is.
        return WTF::move(unadjustedStyle);
    }

    bool applyPartially = !cachedResult.changedProperties.ids.isEmpty();

    auto state = initializeStateAndStyle(element, context, applyPartially ? WTF::move(unadjustedStyle.style) : nullptr);
    if (applyPartially) {
        state.addAnchorFunctionResolution(unadjustedStyle.anchorFunctionResolution);
        applyMatchedPropertiesPartially(state, protect(*unadjustedStyle.matchResult), WTF::move(cachedResult.changedProperties.ids));
    } else {
        ASSERT(cachedResult.changedProperties.types == PropertyCascade::normalPropertyTypes());
        state.style()->copyPseudoElementBitsFrom(*unadjustedStyle.style);
        applyMatchedProperties(state, protect(*unadjustedStyle.matchResult));
    }

    return {
        .style = state.takeStyle(),
        .relations = WTF::move(unadjustedStyle.relations),
        .matchResult = unadjustedStyle.matchResult,
        .anchorFunctionResolution = state.anchorFunctionResolution()
    };
}

// animation-timing-function and animation-composition in a keyframe describe the composite operation
// and timing function between this keyframe and the next. interpolate-size is not animatable.
NODELETE static bool isAnimatedInKeyframe(CSSPropertyID property)
{
    switch (property) {
    case CSSPropertyID::AnimationTimingFunction:
    case CSSPropertyID::AnimationComposition:
    case CSSPropertyID::InterpolateSize:
        return false;
    default:
        return true;
    }
}

static void addAnimatedProperties(BlendingKeyframe& blendingKeyframe, const StyleRuleKeyframe& keyframe, WritingMode writingMode)
{
    for (auto propertyReference : keyframe.properties()) {
        auto unresolvedProperty = propertyReference.id();
        if (CSSProperty::isDirectionAwareProperty(unresolvedProperty))
            blendingKeyframe.setContainsDirectionAwareProperty(true);

        RefPtr value = propertyReference.value();
        if (!value)
            continue;

        auto resolvedProperty = CSSProperty::resolveDirectionAwareProperty(unresolvedProperty, writingMode);
        if (!isAnimatedInKeyframe(resolvedProperty))
            continue;

        if (RefPtr customValue = dynamicDowncast<CSSCustomPropertyValue>(*value))
            blendingKeyframe.addProperty(customValue->name());
        else
            blendingKeyframe.addProperty(resolvedProperty);
    }
}

static bool hasRevertValue(const StyleRuleKeyframe& keyframe)
{
    for (auto propertyReference : keyframe.properties()) {
        RefPtr value = propertyReference.value();
        if (value && isValueID(*value, CSSValueID::Revert))
            return true;
    }
    return false;
}

std::unique_ptr<Style::ComputedStyle> Resolver::styleForKeyframe(Element& element, const Style::ComputedStyle& elementStyle, const ResolutionContext& context, const StyleRuleKeyframe& keyframe, BlendingKeyframe& blendingKeyframe) const
{
    addAnimatedProperties(blendingKeyframe, keyframe, elementStyle.writingMode());

    auto state = State(element, nullptr, context.documentElementStyle, context.treeResolutionState.get());

    state.setStyle(Style::ComputedStyle::clonePtr(elementStyle));
    CheckedRef style = *state.style();
    state.setParentStyle(Style::ComputedStyle::clonePtr(context.parentStyle ? *protect(context.parentStyle) : elementStyle));

    ElementRuleCollector collector(element, m_ruleSets, context.selectorMatchingState);

    auto pseudoElementIdentifier = elementStyle.pseudoElementIdentifier();
    if (pseudoElementIdentifier)
        collector.setPseudoElementRequest(*pseudoElementIdentifier);

    if (hasRevertValue(keyframe)) {
        // In the animation origin, 'revert' rolls back the cascaded value to the user level.
        // Therefore, we need to collect UA and user rules.
        collector.setMedium(m_mediaQueryEvaluator);
        collector.matchUARules();
        collector.matchUserRules();
    }
    collector.addAuthorKeyframeRules(keyframe);
    Builder builder(style, builderContext(state), protect(collector.matchResult()));
    builder.state().setIsBuildingKeyframeStyle();
    builder.applyAllProperties();

    // Ignore interpolate-size in keyframes. The element's computed value applies.
    // https://drafts.csswg.org/css-values-5/#interpolate-size
    style->setInterpolateSize(elementStyle.interpolateSize());

    if (builder.state().usesViewportUnits())
        element.document().setHasStyleWithViewportUnits();

    CheckedRef parentStyle = *state.parentStyle();
    Adjuster adjuster(document(), parentStyle, nullptr, !pseudoElementIdentifier ? &element : nullptr);
    adjuster.adjust(style);

    blendingKeyframe.setHasPropertiesWithRevertRuleOrLayer(builder.state().hasRevertRuleOrLayerInKeyframeStyle());
    blendingKeyframe.setUsesTreeCountingFunctions(builder.state().usesTreeCountingFunctions());
    blendingKeyframe.setDependsOnContainer(builder.state().dependsOnContainer());
    blendingKeyframe.setUsesViewportUnits(builder.state().usesViewportUnits());
    blendingKeyframe.setHasExplicitlyInheritedProperties(builder.state().hasExplicitlyInheritedProperties());

    return state.takeStyle();
}

bool Resolver::isAnimationNameValid(const AtomString& name) const
{
    return m_keyframesRuleMap.find(name) != m_keyframesRuleMap.end()
        || userAgentKeyframes().find(name) != userAgentKeyframes().end();
}

static std::pair<SingleAnimationRangeName, Percentage<>> deprecatedStyleRuleKeyframeKeyToStyle(const StyleRuleKeyframe::Key& key)
{
    auto offsetPercentage = deprecatedToStyle(key.offset);
    auto offsetRangeName = convertCSSValueIDToSingleAnimationRangeName(key.rangeName);

    if (offsetRangeName == SingleAnimationRangeName::Normal || offsetRangeName == SingleAnimationRangeName::Omitted)
        offsetPercentage = CSS::clampToRange<CSS::ClosedPercentageRange, double>(offsetPercentage.value);
    return { offsetRangeName, offsetPercentage };
}

RefPtr<StyleRuleKeyframes> Resolver::keyframesRuleForName(const AtomString& animationName) const
{
    if (animationName.isEmpty())
        return nullptr;

    m_keyframesRuleMap.checkConsistency();

    if (RefPtr rule = m_keyframesRuleMap.get(animationName))
        return rule;
    return userAgentKeyframes().get(animationName);
}

Vector<Ref<StyleRuleKeyframe>> Resolver::keyframeRulesForName(const AtomString& animationName, const TimingFunction* defaultTimingFunction) const
{
    RefPtr keyframesRule = keyframesRuleForName(animationName);
    if (!keyframesRule)
        return { };

    auto compositeOperationForKeyframe = [](Ref<StyleRuleKeyframe> keyframe) -> CompositeOperation {
        if (auto compositeOperationCSSValue = protect(keyframe->properties())->getPropertyCSSValue(CSSPropertyID::AnimationComposition)) {
            if (auto compositeOperation = toCompositeOperation(*compositeOperationCSSValue))
                return *compositeOperation;
        }
        return Animation::initialCompositeOperation();
    };

    auto timingFunctionForKeyframe = [&](Ref<StyleRuleKeyframe> keyframe) -> Ref<const TimingFunction> {
        if (RefPtr timingFunctionCSSValue = protect(keyframe->properties())->getPropertyCSSValue(CSSPropertyID::AnimationTimingFunction)) {
            if (RefPtr timingFunction = createTimingFunctionDeprecated(timingFunctionCSSValue.releaseNonNull()))
                return timingFunction.releaseNonNull();
        }
        if (defaultTimingFunction)
            return *defaultTimingFunction;
        return CubicBezierTimingFunction::defaultTimingFunction();
    };

    HashSet<Ref<const TimingFunction>> timingFunctions;
    auto uniqueTimingFunctionForKeyframe = [&](Ref<StyleRuleKeyframe> keyframe) -> Ref<const TimingFunction> {
        Ref timingFunction = timingFunctionForKeyframe(keyframe);
        for (auto& existingTimingFunction : timingFunctions) {
            if (arePointingToEqualData(timingFunction.ptr(), existingTimingFunction.ptr()))
                return existingTimingFunction;
        }
        timingFunctions.add(timingFunction);
        return timingFunction;
    };

    auto* keyframes = &keyframesRule->keyframes();

    using KeyframeUniqueKey = std::tuple<SingleAnimationRangeName, double, Ref<const TimingFunction>, CompositeOperation>;
    auto hasDuplicateKeys = [&]() -> bool {
        HashSet<KeyframeUniqueKey> uniqueKeyframeKeys;
        for (auto& keyframe : *keyframes) {
            auto compositeOperation = compositeOperationForKeyframe(keyframe);
            auto timingFunction = uniqueTimingFunctionForKeyframe(keyframe);
            for (auto key : keyframe->keys()) {
                auto [offsetRangeName, offsetPercentage] = deprecatedStyleRuleKeyframeKeyToStyle(key);
                if (!uniqueKeyframeKeys.add({ offsetRangeName, offsetPercentage.value / 100, timingFunction, compositeOperation }))
                    return true;
            }
        }
        return false;
    }();

    if (!hasDuplicateKeys)
        return *keyframes;

    // Merge keyframes with a similar offset and timing function ensuring that merged keyframes
    // move to the end of the list if the offset is a timeline range.
    Vector<Ref<StyleRuleKeyframe>> deduplicatedKeyframes;
    HashMap<KeyframeUniqueKey, Ref<StyleRuleKeyframe>> keyframesMap;
    for (auto& originalKeyframe : *keyframes) {
        auto compositeOperation = compositeOperationForKeyframe(originalKeyframe);
        auto timingFunction = uniqueTimingFunctionForKeyframe(originalKeyframe);
        for (auto key : originalKeyframe->keys()) {
            auto [offsetRangeName, offsetPercentage] = deprecatedStyleRuleKeyframeKeyToStyle(key);
            KeyframeUniqueKey uniqueKey { offsetRangeName, offsetPercentage.value / 100, timingFunction, compositeOperation };
            if (RefPtr existingStyleRuleKeyframe = keyframesMap.get(uniqueKey)) {
                protect(existingStyleRuleKeyframe->mutableProperties())->mergeAndOverrideOnConflict(protect(originalKeyframe->properties()));
                if (existingStyleRuleKeyframe->keys()[0].rangeName == CSSValueID::Normal)
                    continue;
                deduplicatedKeyframes.removeFirstMatching([&](const auto& styleRuleKeyframe) {
                    return styleRuleKeyframe.ptr() == existingStyleRuleKeyframe;
                });
                deduplicatedKeyframes.append(*existingStyleRuleKeyframe);
            } else {
                auto styleRuleKeyframe = StyleRuleKeyframe::create(MutableStyleProperties::create());
                styleRuleKeyframe->setKey(key);
                protect(styleRuleKeyframe->mutableProperties())->mergeAndOverrideOnConflict(protect(originalKeyframe->properties()));
                keyframesMap.set(uniqueKey, styleRuleKeyframe);
                deduplicatedKeyframes.append(styleRuleKeyframe);
            }
        }
    }

    return deduplicatedKeyframes;
}

bool Resolver::keyframeStylesForAnimation(Element& element, const Style::ComputedStyle& elementStyle, const ResolutionContext& context, BlendingKeyframes& list, const TimingFunction* defaultTimingFunction) const
{
    list.clear();

    auto keyframeRules = keyframeRulesForName(list.keyframesName(), defaultTimingFunction);
    if (keyframeRules.isEmpty())
        return false;

    // Construct and populate the style for each keyframe.
    for (auto& keyframeRule : keyframeRules) {
        Ref properties = keyframeRule->properties();
        // Add this keyframe style to all the indicated key times
        for (auto& key : keyframeRule->keys()) {
            auto [offsetRangeName, offsetPercentage] = deprecatedStyleRuleKeyframeKeyToStyle(key);
            BlendingKeyframe blendingKeyframe({ offsetRangeName, offsetPercentage }, { nullptr });
            blendingKeyframe.setStyle(styleForKeyframe(element, elementStyle, context, keyframeRule.get(), blendingKeyframe));
            if (RefPtr timingFunctionCSSValue = properties->getPropertyCSSValue(CSSPropertyID::AnimationTimingFunction))
                blendingKeyframe.setTimingFunction(createTimingFunctionDeprecated(timingFunctionCSSValue.releaseNonNull()));
            if (RefPtr compositeOperationCSSValue = properties->getPropertyCSSValue(CSSPropertyID::AnimationComposition)) {
                if (auto compositeOperation = toCompositeOperation(compositeOperationCSSValue.releaseNonNull()))
                    blendingKeyframe.setCompositeOperation(*compositeOperation);
            }
            list.insert(WTF::move(blendingKeyframe));
            list.updatePropertiesMetadata(properties);
        }
    }

    return true;
}

// Resolves the chain lazily, one level per style, each cached in the ancestor's style. Meant for
// callers outside style resolution, where the ancestor styles are current. During resolution the
// parent highlight style comes in with the ResolutionContext.
// FIXME: It is still reached during tree resolution when the parent has no highlight style cached
// for this identifier, and then reads and caches into the style being replaced.
static const Style::ComputedStyle* parentHighlightStyleIgnoringPendingUpdate(const Element& element, const PseudoElementIdentifier& pseudoElementIdentifier)
{
    RefPtr parentElement = element.parentElementInComposedTree();
    if (!parentElement)
        return nullptr;

    CheckedPtr parentStyle = parentElement->existingComputedStyle();
    if (!parentStyle)
        return nullptr;

    if (auto* highlightStyle = parentStyle->pseudoElementStyle(pseudoElementIdentifier))
        return highlightStyle;

    auto resolvedStyle = protect(parentElement->styleResolver())->styleForPseudoElement(*parentElement, pseudoElementIdentifier, { .parentStyle = parentStyle.get() });
    if (!resolvedStyle)
        return nullptr;

    return const_cast<Style::ComputedStyle&>(*parentStyle).addPseudoElementStyle(WTF::move(resolvedStyle->style));
}

std::optional<ResolvedStyle> Resolver::styleForPseudoElement(Element& element, const PseudoElementRequest& pseudoElementRequest, const ResolutionContext& context)
{
    CheckedPtr parentHighlightStyle = context.parentHighlightStyle;
    if (!parentHighlightStyle && isHighlightPseudoElement(pseudoElementRequest.type()))
        parentHighlightStyle = parentHighlightStyleIgnoringPendingUpdate(element, pseudoElementRequest.identifier());

    auto state = State(element, context.parentStyle, context.documentElementStyle, context.treeResolutionState.get(), parentHighlightStyle.get());

    if (CheckedPtr existingParentStyle = state.parentStyle()) {
        auto newStyle = Style::ComputedStyle::createPtrWithRegisteredInitialValues(document().customPropertyRegistry());
        newStyle->inheritFrom(*existingParentStyle);
        state.setStyle(WTF::move(newStyle));
    } else {
        auto newStyle = defaultStyleForElement(&element);
        state.setParentStyle(Style::ComputedStyle::clonePtr(*newStyle));
        state.setStyle(WTF::move(newStyle));
    }

    CheckedRef style = *state.style();
    CheckedRef parentStyle = *state.parentStyle();

    ElementRuleCollector collector(element, m_ruleSets, context.selectorMatchingState);
    collector.setPseudoElementRequest(pseudoElementRequest);
    collector.setMedium(m_mediaQueryEvaluator);
    collector.matchUARules();

    if (m_matchAuthorAndUserStyles) {
        collector.matchUserRules();
        collector.matchAuthorRules();
        collector.matchQuirkRules();
    }

    ASSERT(!collector.matchedPseudoElements());

    // A highlight pseudo-element with no rules of its own still needs a style to pass the inherited
    // values down to the highlight pseudo-elements of its descendants.
    if (collector.matchResult().isEmpty() && !state.parentHighlightStyle())
        return { };

    style->setPseudoElementIdentifier(pseudoElementRequest.identifier());

    applyMatchedProperties(state, protect(collector.matchResult()));

    CheckedPtr parentBoxStyle = context.parentBoxStyle;
    Adjuster adjuster(document(), parentStyle, parentBoxStyle.get(), nullptr);
    adjuster.adjust(style);

    Adjuster::adjustVisibilityForPseudoElement(style, element);

    return ResolvedStyle { state.takeStyle(), nullptr, collector.releaseMatchResult(), state.anchorFunctionResolution() };
}

std::unique_ptr<Style::ComputedStyle> Resolver::styleForPage(int pageIndex)
{
    RefPtr documentElement = document().documentElement();
    if (!documentElement || !documentElement->renderStyle())
        return Style::ComputedStyle::createPtr();

    // The page context inherits from the root element. https://drafts.csswg.org/css-page-3/#page-properties
    CheckedPtr rootElementStyle = documentElement->renderStyle();

    auto style = Style::ComputedStyle::createPtrWithRegisteredInitialValues(document().customPropertyRegistry());
    style->inheritFrom(*rootElementStyle);

    PageRuleCollector collector(m_ruleSets, rootElementStyle->writingMode());
    collector.matchAllPageRules(pageIndex);

    Builder builder(*style, {
        .document = document(),
        .parentStyle = rootElementStyle.get(),
        .rootElementStyle = rootElementStyle.get(),
        .element = documentElement,
    }, collector.matchResult());
    builder.applyAllProperties();

    return style;
}

std::unique_ptr<Style::ComputedStyle> Resolver::defaultStyleForElement(const Element* element)
{
    auto style = Style::ComputedStyle::createPtrWithRegisteredInitialValues(document().customPropertyRegistry());

    FontCascadeDescription fontDescription;
    fontDescription.setOneFamily(WebCore::FontFamily { standardFamily, FontFamilyKind::Generic });
    fontDescription.setKeywordSizeFromIdentifier(CSSValueID::Medium);

    auto size = fontSizeForKeyword(CSSValueID::Medium, false, protect(document()));
    fontDescription.setComputedSize(size);
    auto usedFontSize = usedFontSizeFromComputedSize(size, fontDescription.isAbsoluteSize(), is<SVGElement>(element), *style, protect(document()));
    fontDescription.setUsedSize(usedFontSize.size, usedFontSize.zoomFactor);

    fontDescription.setShouldAllowUserInstalledFonts(settings().shouldAllowUserInstalledFonts() ? AllowUserInstalledFonts::Yes : AllowUserInstalledFonts::No);
    style->setFontDescription(WTF::move(fontDescription));

    return style;
}

Vector<MatchedStyleRule> Resolver::styleRulesForElement(const Element* element, unsigned rulesToInclude)
{
    return pseudoStyleRulesForElement(element, { }, rulesToInclude);
}

Vector<MatchedStyleRule> Resolver::pseudoStyleRulesForElement(const Element* element, const std::optional<Style::PseudoElementRequest>& pseudoElementIdentifier, unsigned rulesToInclude)
{
    if (!element)
        return { };

    auto state = State(*element, nullptr, nullptr, nullptr);

    ElementRuleCollector collector(*element, m_ruleSets, nullptr, SelectorChecker::Mode::CollectingRules);
    if (pseudoElementIdentifier)
        collector.setPseudoElementRequest(*pseudoElementIdentifier);
    collector.setMedium(m_mediaQueryEvaluator);
    collector.setIncludeEmptyRules(rulesToInclude & EmptyCSSRules);

    if (rulesToInclude & UAAndUserCSSRules) {
        // First we match rules from the user agent sheet.
        collector.matchUARules();

        // Now we check user sheet rules.
        if (m_matchAuthorAndUserStyles)
            collector.matchUserRules();
    }

    if (m_matchAuthorAndUserStyles && (rulesToInclude & AuthorCSSRules)) {
        collector.matchAuthorRules();
        collector.matchQuirkRules();
    }

    return collector.matchedRuleList();
}

void Resolver::invalidateMatchedDeclarationsCache()
{
    protect(m_matchedDeclarationsCache)->invalidate();
}

void Resolver::clearCachedDeclarationsAffectedByViewportUnits()
{
    protect(m_matchedDeclarationsCache)->clearEntriesAffectedByViewportUnits();
}

void Resolver::applyMatchedProperties(State& state, const MatchResult& matchResult)
{
    auto& style = *state.style();
    auto& parentStyle = *state.parentStyle();
    Ref element = *state.element();

    auto includedProperties = PropertyCascade::normalProperties();

    unsigned cacheHash = MatchedDeclarationsCache::computeHash(matchResult, parentStyle.inheritedCustomProperties());

    auto cacheResult = m_matchedDeclarationsCache.find(cacheHash, matchResult, parentStyle.inheritedCustomProperties(), parentStyle);

    auto hasUsableEntry = cacheResult && MatchedDeclarationsCache::isCacheable(element.get(), style, parentStyle);
    if (hasUsableEntry) {
        auto& cacheEntry = cacheResult->entry;
        bool inheritedEqual = cacheResult->inheritedEqual;
        // We can build up the style by copying non-inherited properties from an earlier style object built using the same exact
        // style declarations. We then only need to apply the inherited properties, if any, as their values can depend on the
        // element context. This is fast and saves memory by reusing the style data structures.
        style.copyNonInheritedFrom(*cacheEntry.renderStyle);
        commitElementResolutionFlags(element, style, cacheEntry.elementResolutionFlags);

        bool hasExplicitlyInherited = cacheEntry.elementResolutionFlags.contains(ElementResolutionFlag::HasExplicitlyInheritedProperties);
        bool explicitlyInheritedEqual = !hasExplicitlyInherited || parentStyle.nonInheritedEqual(*cacheEntry.parentRenderStyle);

        if (inheritedEqual) {
            InsideLink linkStatus = style.insideLink();
            // If the cache item parent style has identical inherited properties to the current parent style then the
            // resulting style will be identical too. We copy the inherited properties over from the cache and are done.
            style.inheritFrom(*cacheEntry.renderStyle);

            // Link status is treated like an inherited property. We need to explicitly restore it.
            style.setInsideLink(linkStatus);
        }

        includedProperties = { };

        if (!inheritedEqual)
            includedProperties.types.add(PropertyCascade::PropertyType::Inherited);
        if (!explicitlyInheritedEqual)
            includedProperties.types.add(PropertyCascade::PropertyType::ExplicitlyInherited);
        if (!matchResult.nonCacheablePropertyIds.isEmpty())
            includedProperties.types.add(PropertyCascade::PropertyType::NonCacheable);

        if (includedProperties.isEmpty())
            return;
    }

    Builder builder(style, builderContext(state), matchResult, WTF::move(includedProperties));

    if (builder.state().isBuildingHighlightStyle())
        builder.applyHighlightInheritance();

    // Top priority properties may affect resolution of high priority ones.
    builder.applyTopPriorityProperties();

    // High priority properties may affect resolution of other properties (they are mostly font related).
    builder.applyHighPriorityProperties();

    if (hasUsableEntry && !cacheResult->entry.isUsableAfterHighPriorityProperties(style)) {
        // High-priority properties may affect resolution of other properties. Kick out the existing cache entry and try again.
        protect(m_matchedDeclarationsCache)->remove(cacheHash);
        applyMatchedProperties(state, matchResult);
        return;
    }

    builder.applyNonHighPriorityProperties();
    builder.adjustAfterApplying();

    setGlobalStateAfterApplyingProperties(builder.state());
    state.addAnchorFunctionResolution(builder.state().anchorFunctionResolution());

    if (((cacheHash && !cacheResult) || (cacheResult && !cacheResult->inheritedEqual)) && MatchedDeclarationsCache::isCacheable(element, style, parentStyle)
        && MatchedDeclarationsCache::isCacheable(builder.state())) {
        auto elementResolutionFlags = builder.state().elementResolutionFlags();
        if (hasUsableEntry)
            elementResolutionFlags.add(cacheResult->entry.elementResolutionFlags);
        m_matchedDeclarationsCache.add(style, parentStyle, cacheHash, matchResult, elementResolutionFlags);
    }
}

void Resolver::applyMatchedPropertiesPartially(State& state, const MatchResult& matchResult, Vector<CSSPropertyID, 4>&& properties)
{
    ASSERT(!properties.isEmpty());
    ASSERT(std::ranges::all_of(properties, MatchResultCache::canApplyPartially));

    // The style is a copy of the element's previous style, so there is nothing to copy from the matched declarations cache,
    // and the result is not added to it since it was not built from scratch.
    Builder builder(*state.style(), builderContext(state), matchResult, PropertyCascade::IncludedProperties { .types = { }, .ids = WTF::move(properties) });
    ASSERT(!builder.state().isBuildingHighlightStyle());

    // Partially applied properties are always low-priority.
    builder.applyNonHighPriorityProperties();
    builder.adjustAfterApplying();

    setGlobalStateAfterApplyingProperties(builder.state());
    state.addAnchorFunctionResolution(builder.state().anchorFunctionResolution());
}

void Resolver::setGlobalStateAfterApplyingProperties(const BuilderState& builderState)
{
    // FIXME: This stuff should be somewhere else.
    auto& registeredSubstitutionAttributes = builderState.registeredSubstitutionAttributes();
    CheckedPtr<const Scope> currentScope;
    if (!registeredSubstitutionAttributes.isEmpty() && builderState.element())
        currentScope = &Scope::forNode(*protect(builderState.element()));
    for (auto& entry : registeredSubstitutionAttributes) {
        // Register on the scope of the element the attribute is read from, which is where
        // AttributeChangeInvalidation looks when that attribute changes. For attr() applied to a
        // pseudo-element that may differ from the scope being styled (e.g. ::placeholder styled in
        // a UA shadow scope, with the originating <input> in the document scope); remember that so
        // we only invalidate the host's shadow subtree when a shadow-piercing rule is the source of
        // the dependency.
        CheckedPtr targetScope = entry.targetScope.get();
        CheckedPtr scope = targetScope ? targetScope : currentScope;
        if (!scope)
            continue;
        auto affectsShadowTree = scope != currentScope ? AttributeAffectsShadowTree::Yes : AttributeAffectsShadowTree::No;
        scope->registerSubstitutionAttribute(entry.name, affectsShadowTree);
    }
    if (CheckedPtr element = builderState.element())
        commitElementResolutionFlags(*element, builderState.style(), builderState.elementResolutionFlags());
}

bool Resolver::hasSelectorForAttribute(const Element& element, const AtomString& attributeName) const
{
    ASSERT(!attributeName.isEmpty());
    if (element.isHTMLElement() && element.document().isHTMLDocument())
        return m_ruleSets.features().attributeLowercaseLocalNamesInRules.contains(attributeName);
    return m_ruleSets.features().attributeLocalNamesInRules.contains(attributeName);
}

bool Resolver::hasSelectorForId(const AtomString& idValue) const
{
    ASSERT(!idValue.isEmpty());
    return m_ruleSets.features().idsInRules.contains(idValue);
}

bool Resolver::hasViewportDependentMediaQueries() const
{
    return m_ruleSets.hasViewportDependentMediaQueries();
}

std::optional<DynamicMediaQueryEvaluationChanges> Resolver::evaluateDynamicMediaQueries()
{
    return m_ruleSets.evaluateDynamicMediaQueryRules(m_mediaQueryEvaluator);
}


static CSSSelectorList viewTransitionSelector(CSSSelector::PseudoElement element, const AtomString& name)
{
    MutableCSSSelectorList selectorList;

    auto rootSelector = makeUnique<MutableCSSSelector>();
    rootSelector->setMatch(CSSSelector::Match::PseudoClass);
    rootSelector->setPseudoClass(CSSSelector::PseudoClass::Root);
    selectorList.append(WTF::move(rootSelector));

    auto groupSelector = makeUnique<MutableCSSSelector>();
    groupSelector->setMatch(CSSSelector::Match::PseudoElement);
    groupSelector->setPseudoElement(element);

    AtomString selectorName;
    switch (element) {
    case CSSSelector::PseudoElement::ViewTransitionGroup:
        selectorName = "view-transition-group"_s;
        break;
    case CSSSelector::PseudoElement::ViewTransitionImagePair:
        selectorName = "view-transition-image-pair"_s;
        break;
    case CSSSelector::PseudoElement::ViewTransitionNew:
        selectorName = "view-transition-new"_s;
        break;
    case CSSSelector::PseudoElement::ViewTransitionOld:
        selectorName = "view-transition-old"_s;
        break;
    default:
        ASSERT_NOT_REACHED();
        break;
    }

    groupSelector->setValue(selectorName);
    groupSelector->setStringList({ { name } });

    selectorList.first()->prependInComplexSelector(CSSSelector::Relation::Subselector, WTF::move(groupSelector));

    return CSSSelectorList(WTF::move(selectorList));
}

RefPtr<StyleRuleViewTransition> Resolver::viewTransitionRule() const
{
    return m_ruleSets.viewTransitionRule();
}

void Resolver::setViewTransitionStyles(CSSSelector::PseudoElement element, const AtomString& name, Ref<MutableStyleProperties> properties)
{
    if (!m_document)
        return;

    auto styleRule = StyleRule::create(WTF::move(properties), true, viewTransitionSelector(element, name));

    RefPtr viewTransitionsStyle = m_ruleSets.dynamicViewTransitionsStyle();
    RuleSetBuilder builder(*viewTransitionsStyle, mediaQueryEvaluator(), this);
    builder.addStyleRule(styleRule);
}

const CustomFunctionRegistry* Resolver::customFunctionRegistry() const
{
    return m_customFunctionRegistry.get();
}

CustomFunctionRegistry& Resolver::ensureCustomFunctionRegistry()
{
    if (!m_customFunctionRegistry)
        lazyInitialize(m_customFunctionRegistry, makeUnique<CustomFunctionRegistry>());
    return *m_customFunctionRegistry;
}

} // namespace WebCore::Style
