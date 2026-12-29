/*
 * Copyright (C) 2004 Zack Rusin <zack@kde.org>
 * Copyright (C) 2004-2025 Apple Inc. All rights reserved.
 * Copyright (C) 2007 Alexey Proskuryakov <ap@webkit.org>
 * Copyright (C) 2007 Nicholas Shanks <webkit@nickshanks.com>
 * Copyright (C) 2011 Sencha, Inc. All rights reserved.
 * Copyright (C) 2013 Adobe Systems Incorporated. All rights reserved.
 * Copyright (C) 2025 Samuel Weinig <sam@webkit.org>
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation; either
 * version 2 of the License, or (at your option) any later version.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Lesser General Public License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public
 * License along with this library; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA
 * 02110-1301  USA
 */

#include "config.h"
#include "StyleExtractor.h"

#include "CSSProperty.h"
#include "CSSRegisteredCustomProperty.h"
#include "CSSSerializationContext.h"
#include "CSSValuePool.h"
#include "ComposedTreeAncestorIterator.h"
#include "ContainerNodeInlines.h"
#include "DeprecatedCSSOMValue.h"
#include "FontCascade.h"
#include "HTMLFrameOwnerElement.h"
#include "KeyframeEffectStack.h"
#include "NodeRenderStyle.h"
#include "PseudoElementIdentifier.h"
#include "RenderBoxInlines.h"
#include "RenderElementInlines.h"
#include "RenderObjectInlines.h"
#include "SVGElement.h"
#include "Settings.h"
#include "ShorthandSerializer.h"
#include "StyleAppleColorFilter.h"
#include "StyleComputedStyle+GettersInlines.h"
#include "StyleCustomProperty.h"
#include "StyleCustomPropertyRegistry.h"
#include "StyleDocumentScope.h"
#include "StyleExtractorGenerated.h"
#include "StyleInterpolation.h"
#include "StylePrimitiveNumericTypes+Conversions.h"
#include "StylePrimitiveNumericTypes+Serialization.h"
#include "StylePropertyShorthand.h"
#include "StyleResolver.h"
#include "StyleZoomPrimitivesInlines.h"
#include "Styleable.h"

namespace WebCore::Style {

// Define this to 1 to enable validation of direct serialization against serialization using CSSValue.
#define VALIDATE_DIRECT_COMPUTED_VALUE_SERIALIZATION 0

DEFINE_ALLOCATOR_WITH_HEAP_IDENTIFIER(Extractor);

enum class AdjustPixelValuesForComputedStyle : bool { No, Yes };
enum class ForcedLayout : uint8_t { No, Yes, ParentDocument };

using PhysicalDirection = BoxSide;
using FlowRelativeDirection = LogicalBoxSide;

NODELETE static Element* styleElementForNode(Node* node)
{
    if (!node)
        return nullptr;
    if (auto* element = dynamicDowncast<Element>(*node))
        return element;
    return composedTreeAncestors(*node).first();
}

Extractor::Extractor(Node* node, bool allowVisitedStyle, const std::optional<Style::PseudoElementIdentifier>& pseudoElementIdentifier)
    : Extractor(styleElementForNode(node), allowVisitedStyle, pseudoElementIdentifier)
{
}

Extractor::Extractor(Node* node, bool allowVisitedStyle)
    : Extractor(node, allowVisitedStyle, std::nullopt)
{
}

Extractor::Extractor(Element* element, bool allowVisitedStyle, const std::optional<Style::PseudoElementIdentifier>& pseudoElementIdentifier)
    : m_element(element)
    , m_pseudoElementIdentifier(pseudoElementIdentifier)
    , m_allowVisitedStyle(allowVisitedStyle)
{
}

Extractor::Extractor(Element* element, bool allowVisitedStyle)
    : Extractor(element, allowVisitedStyle, std::nullopt)
{
}

RefPtr<CSSValue> Extractor::getFontSizeCSSValuePreferringKeyword() const
{
    RefPtr element = m_element;
    if (!element)
        return nullptr;

    protect(element->document())->updateLayoutIgnorePendingStylesheets();

    CheckedPtr style = element->computedStyle(m_pseudoElementIdentifier);
    if (!style)
        return nullptr;

    if (auto sizeIdentifier = style->fontDescription().keywordSizeAsIdentifier(); sizeIdentifier != CSSValueID::Invalid)
        return CSSKeywordValue::create(sizeIdentifier);

    return CSSPrimitiveValue::create(unapplyingZoom<float>(style->fontDescription().usedSize(), *style), CSSUnitType::Px);
}

bool Extractor::useFixedFontDefaultSize() const
{
    RefPtr element = m_element;
    if (!element)
        return false;

    CheckedPtr style = element->computedStyle(m_pseudoElementIdentifier);
    if (!style)
        return false;

    return style->fontDescription().useFixedDefaultSize();
}

const RenderElement* Extractor::computeRenderer() const
{
    RefPtr element = m_element;
    if (!element)
        return nullptr;
    if (m_pseudoElementIdentifier)
        return Styleable(*element, m_pseudoElementIdentifier).renderer();
    if (element->hasDisplayContents())
        return nullptr;
    return element->renderer();
}

static inline bool hasValidStyleForProperty(Element& element, const std::optional<Style::PseudoElementIdentifier>& pseudoElementIdentifier, CSSPropertyID propertyID)
{
    if (element.styleValidity() != Style::Validity::Valid)
        return false;
    if (element.document().hasPendingFullStyleRebuild())
        return false;
    if (!element.document().childNeedsStyleRecalc())
        return true;

    if (auto* keyframeEffectStack = Styleable(element, pseudoElementIdentifier).keyframeEffectStack()) {
        if (keyframeEffectStack->containsProperty(propertyID))
            return false;
    }

    auto isQueryContainer = [&](Element& element) {
        auto* style = element.renderStyle();
        return style && style->containerType().hasSizeContainment();
    };

    if (isQueryContainer(element))
        return false;

    const auto* currentElement = &element;
    for (auto& ancestor : composedTreeAncestors(element)) {
        if (ancestor.styleValidity() != Style::Validity::Valid)
            return false;

        if (isQueryContainer(ancestor))
            return false;

        if (ancestor.directChildNeedsStyleRecalc() && currentElement->styleIsAffectedByPreviousSibling())
            return false;

        currentElement = &ancestor;
    }

    return true;
}

bool Extractor::updateStyleIfNeededForProperty(Element& element, const std::optional<Style::PseudoElementIdentifier>& pseudoElementIdentifier, CSSPropertyID propertyID)
{
    Ref document = element.document();

    if (RefPtr owner = document->ownerElement(); owner && !owner->renderer())
        protect(owner->document())->updateStyleIfNeeded();

    document->styleScope().flushPendingUpdate();

    auto hasValidStyle = [&] {
        auto shorthand = shorthandForProperty(propertyID);
        if (shorthand.length()) {
            for (auto longhand : shorthand) {
                if (!hasValidStyleForProperty(element, pseudoElementIdentifier, longhand))
                    return false;
            }
            return true;
        }
        return hasValidStyleForProperty(element, pseudoElementIdentifier, propertyID);
    }();

    if (hasValidStyle)
        return false;

    document->updateStyleIfNeeded();
    return true;
}

static inline const Style::ComputedStyle* computeRenderStyleForProperty(Element& element, const std::optional<Style::PseudoElementIdentifier>& pseudoElementIdentifier, CSSPropertyID propertyID, std::unique_ptr<Style::ComputedStyle>& ownedStyle)
{
    if (Style::Interpolation::isAccelerated(propertyID, protect(element.document().settings()))) {
        Styleable styleable(element, pseudoElementIdentifier);
        if (styleable.renderer() && styleable.isRunningAcceleratedAnimationOfProperty(propertyID)) {
            ownedStyle = protect(styleable.renderer())->animatedStyle();
            return ownedStyle.get();
        }
    }

    return element.computedStyle(pseudoElementIdentifier);
}

CheckedPtr<const Style::ComputedStyle> Extractor::computeStyleForCustomProperty(std::unique_ptr<Style::ComputedStyle>& ownedStyle) const
{
    RefPtr element = m_element;
    if (!element)
        return nullptr;

    updateStyleIfNeededForProperty(*element, m_pseudoElementIdentifier, CSSPropertyID::Custom);

    CheckedPtr style = computeRenderStyleForProperty(*element, m_pseudoElementIdentifier, CSSPropertyID::Custom, ownedStyle);
    if (!style)
        return nullptr;

    Ref document = element->document();

    if (document->hasStyleWithViewportUnits()) {
        if (RefPtr owner = document->ownerElement()) {
            style = nullptr;
            protect(owner->document())->updateLayout();
            style = computeRenderStyleForProperty(*element, m_pseudoElementIdentifier, CSSPropertyID::Custom, ownedStyle);
        }
    }

    return style;
}

RefPtr<CSSValue> Extractor::customPropertyValue(const AtomString& propertyName) const
{
    std::unique_ptr<Style::ComputedStyle> ownedStyle;
    CheckedPtr style = computeStyleForCustomProperty(ownedStyle);
    if (!style)
        return nullptr;

    RefPtr value = style->customPropertyValue(propertyName);
    if (!value)
        return nullptr;

    return value->propertyValue(CSSValuePool::singleton(), *style);
}

RefPtr<DeprecatedCSSOMValue> Extractor::customPropertyValueDeprecatedCSSOMValue(const AtomString& propertyName, CSSStyleDeclaration& owner) const
{
    std::unique_ptr<Style::ComputedStyle> ownedStyle;
    CheckedPtr style = computeStyleForCustomProperty(ownedStyle);
    if (!style)
        return nullptr;

    RefPtr value = style->customPropertyValue(propertyName);
    if (!value)
        return nullptr;

    return value->propertyValueDeprecatedCSSOMWrapper(CSSValuePool::singleton(), owner, *style);
}

WTF::String Extractor::customPropertyValueSerialization(const AtomString& propertyName, const CSS::SerializationContext& serializationContext) const
{
    std::unique_ptr<Style::ComputedStyle> ownedStyle;
    if (CheckedPtr style = computeStyleForCustomProperty(ownedStyle))
        return customPropertyValueSerializationInStyle(*style, propertyName, serializationContext);
    return emptyString();
}

WTF::String Extractor::customPropertyValueSerializationInStyle(const Style::ComputedStyle& style, const AtomString& propertyName, const CSS::SerializationContext& serializationContext) const
{
    if (RefPtr value = style.customPropertyValue(propertyName))
        return value->propertyValueSerialization(serializationContext, style);
    return emptyString();
}

static bool isLayoutDependent(CSSPropertyID propertyID, const Style::ComputedStyle* style, const RenderObject* renderer)
{
    auto isNonReplacedInline = [](auto& renderer) {
        return renderer.isInline() && !renderer.isBlockLevelReplacedOrAtomicInline();
    };

    auto formattingContextRootStyle = [](auto& renderer) -> const Style::ComputedStyle& {
        if (auto* ancestorToUse = (renderer.isFlexItem() || renderer.isGridItem()) ? renderer.parent() : renderer.containingBlock())
            return ancestorToUse->style();
        ASSERT_NOT_REACHED();
        return renderer.style();
    };

    auto mapLogicalToPhysicalPaddingProperty = [&](auto direction, auto& renderer) -> CSSPropertyID {
        switch (mapSideLogicalToPhysical(formattingContextRootStyle(renderer).writingMode(), direction)) {
        case PhysicalDirection::Top:
            return CSSPropertyID::PaddingTop;
        case PhysicalDirection::Right:
            return CSSPropertyID::PaddingRight;
        case PhysicalDirection::Bottom:
            return CSSPropertyID::PaddingBottom;
        case PhysicalDirection::Left:
            return CSSPropertyID::PaddingLeft;
        default:
            ASSERT_NOT_REACHED();
            return CSSPropertyID::Invalid;
        }
    };

    auto paddingIsLayoutDependent = []<auto lengthGetter>(auto* style, auto* renderer) -> bool {
        return renderer && style && renderer->isRenderBox() && !(style->*lengthGetter)().isFixed();
    };

    switch (propertyID) {
    case CSSPropertyID::Top:
    case CSSPropertyID::Bottom:
    case CSSPropertyID::Left:
    case CSSPropertyID::Right:
    case CSSPropertyID::InsetBlockStart:
    case CSSPropertyID::InsetBlockEnd:
    case CSSPropertyID::InsetInlineStart:
    case CSSPropertyID::InsetInlineEnd:
        return renderer && style && renderer->isRenderBox();
    case CSSPropertyID::Width:
    case CSSPropertyID::Height:
    case CSSPropertyID::InlineSize:
    case CSSPropertyID::BlockSize:
    case CSSPropertyID::Size:
        if (!renderer)
            return false;
        if (renderer->isSVGRenderer()) {
            // In SVG, width/height are geometry properties that only apply to specific elements.
            return renderer->isRenderOrLegacyRenderSVGRoot()
                || renderer->isRenderOrLegacyRenderSVGImage()
                || renderer->isRenderOrLegacyRenderSVGForeignObject()
                || renderer->isRenderOrLegacyRenderSVGRect();
        }
        return !isNonReplacedInline(*renderer);
    case CSSPropertyID::Margin:
    case CSSPropertyID::MarginBlock:
    case CSSPropertyID::MarginBlockStart:
    case CSSPropertyID::MarginBlockEnd:
    case CSSPropertyID::MarginInline:
    case CSSPropertyID::MarginInlineStart:
    case CSSPropertyID::MarginInlineEnd:
    case CSSPropertyID::MarginTop:
    case CSSPropertyID::MarginRight:
    case CSSPropertyID::MarginBottom:
    case CSSPropertyID::MarginLeft:
        return renderer && renderer->isRenderBox();
    case CSSPropertyID::PerspectiveOrigin:
    case CSSPropertyID::TransformOrigin:
    case CSSPropertyID::Transform:
    case CSSPropertyID::Filter: // Why are filters layout-dependent?
    case CSSPropertyID::BackdropFilter: // Why are backdrop-filters layout-dependent?
    case CSSPropertyID::WebkitBackdropFilter: // Why are backdrop-filters layout-dependent?
        return true;
    case CSSPropertyID::Padding:
        return isLayoutDependent(CSSPropertyID::PaddingBlock, style, renderer) || isLayoutDependent(CSSPropertyID::PaddingInline, style, renderer);
    case CSSPropertyID::PaddingBlock:
        return isLayoutDependent(CSSPropertyID::PaddingBlockStart, style, renderer) || isLayoutDependent(CSSPropertyID::PaddingBlockEnd, style, renderer);
    case CSSPropertyID::PaddingInline:
        return isLayoutDependent(CSSPropertyID::PaddingInlineStart, style, renderer) || isLayoutDependent(CSSPropertyID::PaddingInlineEnd, style, renderer);
    case CSSPropertyID::PaddingBlockStart:
        if (CheckedPtr renderBox = dynamicDowncast<RenderBox>(renderer))
            return isLayoutDependent(mapLogicalToPhysicalPaddingProperty(FlowRelativeDirection::BlockStart, *renderBox), style, renderBox);
        return false;
    case CSSPropertyID::PaddingBlockEnd:
        if (CheckedPtr renderBox = dynamicDowncast<RenderBox>(renderer))
            return isLayoutDependent(mapLogicalToPhysicalPaddingProperty(FlowRelativeDirection::BlockEnd, *renderBox), style, renderBox);
        return false;
    case CSSPropertyID::PaddingInlineStart:
        if (CheckedPtr renderBox = dynamicDowncast<RenderBox>(renderer))
            return isLayoutDependent(mapLogicalToPhysicalPaddingProperty(FlowRelativeDirection::InlineStart, *renderBox), style, renderBox);
        return false;
    case CSSPropertyID::PaddingInlineEnd:
        if (CheckedPtr renderBox = dynamicDowncast<RenderBox>(renderer))
            return isLayoutDependent(mapLogicalToPhysicalPaddingProperty(FlowRelativeDirection::InlineEnd, *renderBox), style, renderBox);
        return false;
    case CSSPropertyID::PaddingTop:
        return paddingIsLayoutDependent.template operator()<&Style::ComputedStyle::paddingTop>(style, renderer);
    case CSSPropertyID::PaddingRight:
        return paddingIsLayoutDependent.template operator()<&Style::ComputedStyle::paddingRight>(style, renderer);
    case CSSPropertyID::PaddingBottom:
        return paddingIsLayoutDependent.template operator()<&Style::ComputedStyle::paddingBottom>(style, renderer);
    case CSSPropertyID::PaddingLeft:
        return paddingIsLayoutDependent.template operator()<&Style::ComputedStyle::paddingLeft>(style, renderer);
    case CSSPropertyID::GridTemplateColumns:
    case CSSPropertyID::GridTemplateRows:
    case CSSPropertyID::GridTemplate:
    case CSSPropertyID::Grid:
        return renderer && renderer->isRenderGrid();
    default:
        return false;
    }
}

CheckedPtr<const Style::ComputedStyle> Extractor::computeStyle(CSSPropertyID propertyID, UpdateLayout updateLayout, std::unique_ptr<Style::ComputedStyle>& ownedStyle) const
{
    RefPtr element = m_element.get();
    if (!element)
        return nullptr;

    if (!isExposed(propertyID, protect(element->document().settings()))) {
        // Exit quickly, and avoid us ever having to update layout in this case.
        return nullptr;
    }

    CheckedPtr<const Style::ComputedStyle> style;
    auto forcedLayout = ForcedLayout::No;

    if (updateLayout == UpdateLayout::Yes) {
        Ref document = element->document();

        updateStyleIfNeededForProperty(*element, m_pseudoElementIdentifier, propertyID);
        CheckedPtr renderer = computeRenderer();
        if (propertyID == CSSPropertyID::Display && !renderer) {
            RefPtr svgElement = dynamicDowncast<SVGElement>(*element);
            if (svgElement && !svgElement->isValid())
                return nullptr;
        }

        style = computeRenderStyleForProperty(*element, m_pseudoElementIdentifier, propertyID, ownedStyle);

        forcedLayout = [&] {
            // FIXME: Some of these cases could be narrowed down or optimized better.
            if (isLayoutDependent(propertyID, style, renderer))
                return ForcedLayout::Yes;
            // FIXME: Why?
            if (element->isInShadowTree())
                return ForcedLayout::Yes;
            if (!document->ownerElement())
                return ForcedLayout::No;
            if (!document->styleScope().resolverIfExists())
                return ForcedLayout::No;
            if (auto& ruleSets = document->styleScope().resolverIfExists()->ruleSets(); ruleSets.hasViewportDependentMediaQueries() || ruleSets.hasContainerQueries())
                return ForcedLayout::Yes;
            // FIXME: Can we limit this to properties whose computed length value derived from a viewport unit?
            if (document->hasStyleWithViewportUnits())
                return ForcedLayout::ParentDocument;
            return ForcedLayout::No;
        }();

        if (forcedLayout == ForcedLayout::Yes) {
            style = nullptr;
            renderer = nullptr;
            document->updateLayoutIgnorePendingStylesheets({ LayoutOptions::TreatContentVisibilityHiddenAsVisible, LayoutOptions::TreatContentVisibilityAutoAsVisible }, element.get());
        } else if (forcedLayout == ForcedLayout::ParentDocument) {
            if (RefPtr owner = document->ownerElement()) {
                style = nullptr;
                renderer = nullptr;
                protect(owner->document())->updateLayout();
            } else
                forcedLayout = ForcedLayout::No;
        }
    }

    if (updateLayout == UpdateLayout::No || forcedLayout != ForcedLayout::No)
        style = computeRenderStyleForProperty(*element, m_pseudoElementIdentifier, propertyID, ownedStyle);

    return style;
}

bool Extractor::isDisabledBySettings(CSSPropertyID propertyID) const
{
    RefPtr element = m_element;
    return element && !isInternal(propertyID) && !isExposed(propertyID, protect(element->document().settings()));
}

RefPtr<CSSValue> Extractor::propertyValue(CSSPropertyID propertyID, UpdateLayout updateLayout, ExtractorState::PropertyValueType valueType) const
{
    std::unique_ptr<Style::ComputedStyle> ownedStyle;
    CheckedPtr style = computeStyle(propertyID, updateLayout, ownedStyle);
    if (!style)
        return nullptr;

    return propertyValueInStyle(
        *style,
        propertyID,
        CSSValuePool::singleton(),
        valueType == ExtractorState::PropertyValueType::Resolved ? protect(computeRenderer()) : nullptr,
        valueType
    );
}

RefPtr<DeprecatedCSSOMValue> Extractor::propertyValueDeprecatedCSSOMValue(CSSPropertyID propertyID, CSSStyleDeclaration& owner, UpdateLayout updateLayout, ExtractorState::PropertyValueType valueType) const
{
    auto value = propertyValue(propertyID, updateLayout, valueType);
    if (!value)
        return nullptr;
    return value->createDeprecatedCSSOMWrapper(owner);
}

WTF::String Extractor::propertyValueSerialization(CSSPropertyID propertyID, const CSS::SerializationContext& serializationContext, UpdateLayout updateLayout, ExtractorState::PropertyValueType valueType) const
{
    std::unique_ptr<Style::ComputedStyle> ownedStyle;
    CheckedPtr style = computeStyle(propertyID, updateLayout, ownedStyle);
    if (!style)
        return emptyString();

    auto canUseShorthandSerializerForPropertyValue = [&]() {
        switch (propertyID) {
        case CSSPropertyID::Gap:
        case CSSPropertyID::GridArea:
        case CSSPropertyID::GridColumn:
        case CSSPropertyID::GridRow:
        case CSSPropertyID::GridTemplate:
            return true;
        default:
            return false;
        }
    };
    // FIXME: Build grid-template from the computed grid-template-rows and grid-template-columns, as Blink does. The
    // resolved ones include implicit tracks, so implicit rows make grid-template serialize to the empty string.
    if (isShorthand(propertyID) && canUseShorthandSerializerForPropertyValue())
        return serializeShorthandValue(serializationContext, *this, propertyID);

    return propertyValueSerializationInStyle(
        *style,
        propertyID,
        serializationContext,
        CSSValuePool::singleton(),
        valueType == ExtractorState::PropertyValueType::Resolved ? protect(computeRenderer()) : nullptr,
        valueType
    );
}

RefPtr<CSSValue> Extractor::propertyValueInStyle(const Style::ComputedStyle& style, CSSPropertyID propertyID, CSSValuePool& cssValuePool, const RenderElement* renderer, ExtractorState::PropertyValueType valueType) const
{
    ASSERT(isExposed(propertyID, m_element->document().settings()));

    ExtractorState state {
        .valueType = valueType,
        .style = style,
        .element = *m_element,
        .pseudoElementIdentifier = m_pseudoElementIdentifier,
        .renderer = renderer,
        .allowVisitedStyle = m_allowVisitedStyle,
        .pool = cssValuePool,
    };
    return ExtractorGenerated::extractValue(state, propertyID);
}

WTF::String Extractor::propertyValueSerializationInStyle(const Style::ComputedStyle& style, CSSPropertyID propertyID, const CSS::SerializationContext& serializationContext, CSSValuePool& cssValuePool, const RenderElement* renderer, ExtractorState::PropertyValueType valueType) const
{
    ASSERT(isExposed(propertyID, m_element->document().settings()));

    StringBuilder builder;

    ExtractorState state {
        .valueType = valueType,
        .style = style,
        .element = *m_element,
        .pseudoElementIdentifier = m_pseudoElementIdentifier,
        .renderer = renderer,
        .allowVisitedStyle = m_allowVisitedStyle,
        .pool = cssValuePool,
    };
    ExtractorGenerated::extractValueSerialization(state, builder, serializationContext, propertyID);

#if VALIDATE_DIRECT_COMPUTED_VALUE_SERIALIZATION
    auto directSerialization = builder.toString();

    auto value = propertyValueInStyle(style, propertyID, cssValuePool, renderer, valueType);
    if (!value) {
        RELEASE_ASSERT(directSerialization.isEmpty());
        return directSerialization;
    }

    auto valueSerialization = value->cssText(serializationContext);

    RELEASE_ASSERT_WITH_MESSAGE(directSerialization == valueSerialization, "Direct serialization, '%s', does not match value serialization, '%s', for property '%s'", directSerialization, valueSerialization, nameLiteral(propertyID));

    return directSerialization;
#else
    return builder.toString();
#endif
}

bool Extractor::propertyMatches(CSSPropertyID propertyID, const CSSValue* value) const
{
    if (!m_element)
        return false;
    if (propertyID == CSSPropertyID::FontSize) {
        if (auto* keywordValue = dynamicDowncast<CSSKeywordValue>(*value)) {
            protect(m_element->document())->updateLayoutIgnorePendingStylesheets();
            if (auto* style = m_element->computedStyle(m_pseudoElementIdentifier)) {
                if (auto sizeIdentifier = style->fontDescription().keywordSizeAsIdentifier(); sizeIdentifier != CSSValueID::Invalid) {
                    if (keywordValue->valueID() == sizeIdentifier)
                        return true;
                }
            }
        }
    }
    RefPtr computedValue = propertyValue(propertyID);
    return computedValue && value && computedValue->equals(*value);
}

Ref<MutableStyleProperties> Extractor::copyProperties(std::span<const CSSPropertyID> properties) const
{
    auto vector = WTF::compactMap(properties, [&](auto& property) -> std::optional<CSSProperty> {
        if (auto value = propertyValue(property))
            return CSSProperty(property, value.releaseNonNull());
        return std::nullopt;
    });
    return MutableStyleProperties::create(WTF::move(vector));
}

Ref<MutableStyleProperties> Extractor::copyProperties() const
{
    return MutableStyleProperties::create(WTF::compactMap(allLonghandCSSProperties(), [this] (auto property) -> std::optional<CSSProperty> {
        auto value = propertyValue(property);
        if (!value)
            return std::nullopt;
        return { { property, value.releaseNonNull() } };
    }).span());
}

WTF::String Extractor::appleColorFilterSerializationForTesting(Element& element)
{
    updateStyleIfNeededForProperty(element, std::nullopt, CSSPropertyID::AppleColorFilter);

    if (CheckedPtr style = element.computedStyle())
        return serializationForCSS(CSS::defaultSerializationContext(), *style, style->appleColorFilter());
    return { };
}

} // namespace WebCore::Style
