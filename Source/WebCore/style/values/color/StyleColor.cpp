/*
 * Copyright (C) 2015 Google Inc. All rights reserved.
 * Copyright (C) 2016-2023 Apple Inc. All rights reserved.
 * Copyright (C) 2025-2026 Samuel Weinig <sam@webkit.org>
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions are
 * met:
 *
 *     * Redistributions of source code must retain the above copyright
 * notice, this list of conditions and the following disclaimer.
 *     * Redistributions in binary form must reproduce the above
 * copyright notice, this list of conditions and the following disclaimer
 * in the documentation and/or other materials provided with the
 * distribution.
 *     * Neither the name of Google Inc. nor the names of its
 * contributors may be used to endorse or promote products derived from
 * this software without specific prior written permission.
 *
 * THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS
 * "AS IS" AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT
 * LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR
 * A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT
 * OWNER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL,
 * SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT
 * LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE,
 * DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY
 * THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
 * OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

#include "config.h"
#include "StyleColor.h"

#include "AnimationUtilities.h"
#include "CSSColorInlines.h"
#include "CSSColorMix.h"
#include "CSSColorValue.h"
#include "CSSKeywordColor.h"
#include "CSSKeywordValue.h"
#include "CSSRelativeAlphaColor.h"
#include "CSSValuePool.h"
#include "ColorBlending.h"
#include "DeprecatedCSSOMValue.h"
#include "Document.h"
#include "RenderTheme.h"
#include "StyleAbsoluteColor.h"
#include "StyleColorLayers.h"
#include "StyleColorMix.h"
#include "StyleColorResolutionState.h"
#include "StyleColorResolver.h"
#include "StyleComputedStyle.h"
#include "StyleContrastColor.h"
#include "StyleHexColor.h"
#include "StyleKeywordColor.h"
#include "StyleLightDarkColor.h"
#include "StyleRelativeAlphaColor.h"
#include "StyleRelativeColor.h"
#include <wtf/text/TextStream.h>

namespace WebCore::Style {

Color::Color(Color::ColorKind&& color)
    : value { WTF::move(color) }
{
}

Color::Color(EmptyToken token)
    : value { token }
{
}

Color::Color()
    : value { CurrentColor { } }
{
}

Color::Color(CSS::Keyword::Currentcolor)
    : value { CurrentColor { } }
{
}

Color::Color(WebCore::Color color)
    : value { ResolvedColor { WTF::move(color) } }
{
}

Color::Color(SRGBA<uint8_t> color)
    : value { ResolvedColor { WebCore::Color { color } } }
{
}

Color::Color(CSS::Keyword::Transparent)
    : value { ResolvedColor { WebCore::Color::transparentBlack } }
{
}

Color::Color(CSS::Keyword::Black)
    : value { ResolvedColor { WebCore::Color::black } }
{
}

Color::Color(CSS::Keyword::White)
    : value { ResolvedColor { WebCore::Color::white } }
{
}

Color::Color(ResolvedColor&& color)
    : value { WTF::move(color) }
{
}

Color::Color(CurrentColor&& color)
    : value { WTF::move(color) }
{
}

Color::Color(ColorLayers&& colorLayers)
    : value { makeIndirectColor(WTF::move(colorLayers)) }
{
}

Color::Color(ColorMix&& colorMix)
    : value { makeIndirectColor(WTF::move(colorMix)) }
{
}

Color::Color(ContrastColor&& contrastColor)
    : value { makeIndirectColor(WTF::move(contrastColor)) }
{
}

Color::Color(KeywordColor&& color)
    : value { makeIndirectColor(WTF::move(color)) }
{
}

Color::Color(RelativeAlphaColor&& relativeAlphaColor)
    : value { makeIndirectColor(WTF::move(relativeAlphaColor)) }
{
}

Color::Color(RelativeColor<RGBFunctionModernRelative>&& relative)
    : value { makeIndirectColor(WTF::move(relative)) }
{
}

Color::Color(RelativeColor<HSLFunctionModern>&& relative)
    : value { makeIndirectColor(WTF::move(relative)) }
{
}

Color::Color(RelativeColor<HWBFunction>&& relative)
    : value { makeIndirectColor(WTF::move(relative)) }
{
}

Color::Color(RelativeColor<LabFunction>&& relative)
    : value { makeIndirectColor(WTF::move(relative)) }
{
}

Color::Color(RelativeColor<LCHFunction>&& relative)
    : value { makeIndirectColor(WTF::move(relative)) }
{
}

Color::Color(RelativeColor<OKLabFunction>&& relative)
    : value { makeIndirectColor(WTF::move(relative)) }
{
}

Color::Color(RelativeColor<OKLCHFunction>&& relative)
    : value { makeIndirectColor(WTF::move(relative)) }
{
}

Color::Color(RelativeColor<ColorRGBFunction<ExtendedA98RGB<float>>>&& relative)
    : value { makeIndirectColor(WTF::move(relative)) }
{
}

Color::Color(RelativeColor<ColorRGBFunction<ExtendedDisplayP3<float>>>&& relative)
    : value { makeIndirectColor(WTF::move(relative)) }
{
}

Color::Color(RelativeColor<ColorRGBFunction<ExtendedLinearDisplayP3<float>>>&& relative)
    : value { makeIndirectColor(WTF::move(relative)) }
{
}

Color::Color(RelativeColor<ColorRGBFunction<ExtendedProPhotoRGB<float>>>&& relative)
    : value { makeIndirectColor(WTF::move(relative)) }
{
}

Color::Color(RelativeColor<ColorRGBFunction<ExtendedRec2020<float>>>&& relative)
    : value { makeIndirectColor(WTF::move(relative)) }
{
}

Color::Color(RelativeColor<ColorRGBFunction<ExtendedRec2100Linear<float>>>&& relative)
    : value { makeIndirectColor(WTF::move(relative)) }
{
}

Color::Color(RelativeColor<ColorRGBFunction<ExtendedRec2100HLG<float>>>&& relative)
    : value { makeIndirectColor(WTF::move(relative)) }
{
}

Color::Color(RelativeColor<ColorRGBFunction<ExtendedRec2100PQ<float>>>&& relative)
    : value { makeIndirectColor(WTF::move(relative)) }
{
}

Color::Color(RelativeColor<ColorRGBFunction<ExtendedSRGBA<float>>>&& relative)
    : value { makeIndirectColor(WTF::move(relative)) }
{
}

Color::Color(RelativeColor<ColorRGBFunction<ExtendedLinearSRGBA<float>>>&& relative)
    : value { makeIndirectColor(WTF::move(relative)) }
{
}

Color::Color(RelativeColor<ColorXYZFunction<XYZA<float, WhitePoint::D50>>>&& relative)
    : value { makeIndirectColor(WTF::move(relative)) }
{
}

Color::Color(RelativeColor<ColorXYZFunction<XYZA<float, WhitePoint::D65>>>&& relative)
    : value { makeIndirectColor(WTF::move(relative)) }
{
}

Color::Color(const Color& other)
    : value { copy(other.value) }
{
}

Color& Color::operator=(const Color& other)
{
    value = copy(other.value);
    return *this;
}

Color::Color(Color&&) = default;
Color& Color::operator=(Color&&) = default;

Color::~Color() = default;

bool Color::operator==(const Color& other) const = default;

const Color& Color::currentColor()
{
    static NeverDestroyed<Style::Color> color { CurrentColor { } };
    return color.get();
}

Color::ColorKind Color::copy(const Color::ColorKind& other)
{
    return WTF::switchOn(other,
        []<typename T>(const T& color) -> Color::ColorKind {
            return color;
        },
        []<typename T>(const UniqueRef<T>& color) -> Color::ColorKind {
            return makeUniqueRef<T>(color.get());
        }
    );
}

WTF::String Color::debugDescription() const
{
    TextStream ts;
    ts << *this;
    return ts.release();
}

WebCore::Color Color::resolveColor(const ResolvedColors& resolvedColors) const
{
    return switchOn([&](const auto& kind) { return WebCore::Style::resolveColor(kind, resolvedColors); });
}

bool Color::containsCurrentColor() const
{
    return switchOn([](const auto& kind) { return WebCore::Style::containsCurrentColor(kind); });
}

bool Color::isCurrentColor() const
{
    return std::holds_alternative<CurrentColor>(value);
}

bool Color::isColorMix() const
{
    return std::holds_alternative<UniqueRef<ColorMix>>(value);
}

bool Color::isContrastColor() const
{
    return std::holds_alternative<UniqueRef<ContrastColor>>(value);
}

bool Color::isRelativeAlphaColor() const
{
    return std::holds_alternative<UniqueRef<RelativeAlphaColor>>(value);
}

bool Color::isRelativeColor() const
{
    return std::holds_alternative<UniqueRef<RelativeColor<RGBFunctionModernRelative>>>(value)
        || std::holds_alternative<UniqueRef<RelativeColor<HSLFunctionModern>>>(value)
        || std::holds_alternative<UniqueRef<RelativeColor<HWBFunction>>>(value)
        || std::holds_alternative<UniqueRef<RelativeColor<LabFunction>>>(value)
        || std::holds_alternative<UniqueRef<RelativeColor<LCHFunction>>>(value)
        || std::holds_alternative<UniqueRef<RelativeColor<OKLabFunction>>>(value)
        || std::holds_alternative<UniqueRef<RelativeColor<OKLCHFunction>>>(value)
        || std::holds_alternative<UniqueRef<RelativeColor<ColorRGBFunction<ExtendedA98RGB<float>>>>>(value)
        || std::holds_alternative<UniqueRef<RelativeColor<ColorRGBFunction<ExtendedDisplayP3<float>>>>>(value)
        || std::holds_alternative<UniqueRef<RelativeColor<ColorRGBFunction<ExtendedLinearDisplayP3<float>>>>>(value)
        || std::holds_alternative<UniqueRef<RelativeColor<ColorRGBFunction<ExtendedProPhotoRGB<float>>>>>(value)
        || std::holds_alternative<UniqueRef<RelativeColor<ColorRGBFunction<ExtendedRec2020<float>>>>>(value)
        || std::holds_alternative<UniqueRef<RelativeColor<ColorRGBFunction<ExtendedRec2100Linear<float>>>>>(value)
        || std::holds_alternative<UniqueRef<RelativeColor<ColorRGBFunction<ExtendedRec2100HLG<float>>>>>(value)
        || std::holds_alternative<UniqueRef<RelativeColor<ColorRGBFunction<ExtendedRec2100PQ<float>>>>>(value)
        || std::holds_alternative<UniqueRef<RelativeColor<ColorRGBFunction<ExtendedSRGBA<float>>>>>(value)
        || std::holds_alternative<UniqueRef<RelativeColor<ColorRGBFunction<ExtendedLinearSRGBA<float>>>>>(value)
        || std::holds_alternative<UniqueRef<RelativeColor<ColorXYZFunction<XYZA<float, WhitePoint::D50>>>>>(value)
        || std::holds_alternative<UniqueRef<RelativeColor<ColorXYZFunction<XYZA<float, WhitePoint::D65>>>>>(value);
}

bool Color::isResolvedColor() const
{
    return std::holds_alternative<ResolvedColor>(value);
}

const WebCore::Color& Color::resolvedColor() const
{
    ASSERT(isResolvedColor());
    return std::get<ResolvedColor>(value).color;
}

bool Color::isKnownTransparent() const
{
    return isResolvedColor() && resolvedColor().isValid() && !resolvedColor().isVisible();
}

template<typename T> Color::ColorKind Color::makeIndirectColor(T&& colorType)
{
    return { makeUniqueRef<T>(WTF::move(colorType)) };
}

WebCore::Color resolveColor(const Color& value, const ResolvedColors& resolvedColors)
{
    return value.resolveColor(resolvedColors);
}

bool containsCurrentColor(const Color& value)
{
    return value.containsCurrentColor();
}

// MARK: - Computed value conversion

static CSS::Color toCSSPreservingCurrentColor(const Color& value, const Style::ComputedStyle& style)
{
    if (!value.containsCurrentColor())
        return CSS::Color { CSS::ResolvedColor { ColorResolver { style }.colorResolvingCurrentColor(value) } };

    return value.switchOn(
        [&](const CurrentColor&) {
            return CSS::Color { CSS::KeywordColor { CSSValueID::Currentcolor } };
        },
        [&](const ColorMix& colorMix) {
            return CSS::Color { CSS::ColorMix {
                .colorInterpolationMethod = colorMix.colorInterpolationMethod,
                .components = CommaSeparatedVector<CSS::ColorMix::Component>::map(colorMix.components, [&](auto& component) {
                    return CSS::ColorMix::Component {
                        .color = toCSSPreservingCurrentColor(component.color, style),
                        .percentage = toCSS(component.percentage, style),
                    };
                }),
            } };
        },
        [&](const ContrastColor& contrastColor) {
            return CSS::Color { CSS::ContrastColor {
                .color = toCSSPreservingCurrentColor(contrastColor.color, style),
            } };
        },
        [&](const RelativeAlphaColor& relativeAlphaColor) {
            return CSS::Color { CSS::RelativeAlphaColor {
                .origin = toCSSPreservingCurrentColor(relativeAlphaColor.origin, style),
                .alpha = relativeAlphaColor.alpha,
            } };
        },
        [&]<typename Descriptor>(const RelativeColor<Descriptor>& relativeColor) -> CSS::Color {
            return CSS::Color { CSS::RelativeColor<Descriptor> {
                .origin = toCSSPreservingCurrentColor(relativeColor.origin, style),
                .components = relativeColor.components,
            } };
        },
        [&](const ColorLayers& colorLayers) {
            return CSS::Color { CSS::ColorLayers {
                .blendMode = colorLayers.blendMode,
                .colors = CommaSeparatedVector<CSS::Color>::map(colorLayers.colors, [&](auto& color) {
                    return toCSSPreservingCurrentColor(color, style);
                }),
            } };
        },
        [&](const auto&) {
            return CSS::Color { CSS::ResolvedColor { ColorResolver { style }.colorResolvingCurrentColor(value) } };
        }
    );
}

// MARK: - Serialization

WTF::String serializationForCSSTokenization(const CSS::SerializationContext& context, const Color& value)
{
    return WTF::switchOn(value, [&](const auto& kind) { return WebCore::Style::serializationForCSSTokenization(context, kind); });
}

void serializationForCSSTokenization(StringBuilder& builder, const CSS::SerializationContext& context, const Color& value)
{
    WTF::switchOn(value, [&](const auto& kind) { WebCore::Style::serializationForCSSTokenization(builder, context, kind); });
}

void Serialize<Color>::operator()(StringBuilder& builder, const CSS::SerializationContext& context, const Style::ComputedStyle& style, const Color& value, PropertyValueType valueType)
{
    if (valueType == PropertyValueType::Computed && value.containsCurrentColor()) {
        CSS::serializationForCSS(builder, context, toCSSPreservingCurrentColor(value, style));
        return;
    }

    ColorResolver colorResolver { style };
    builder.append(WebCore::serializationForCSS(colorResolver.colorResolvingCurrentColor(value)));
}

// MARK: - TextStream.

TextStream& operator<<(TextStream& ts, const Color& value)
{
    ts << "Style::Color["_s;
    WTF::switchOn(value, [&](const auto& kind) { ts << kind; });
    ts << ']';

    return ts;
}

// MARK: - Conversion

Color toStyleColor(const CSS::Color& value, ColorResolutionState& state)
{
    return WTF::switchOn(value, [&](const auto& color) { return toStyleColor(color, state); });
}

auto ToCSS<Color>::operator()(const Color& value, const Style::ComputedStyle& style, PropertyValueType valueType) -> CSS::Color
{
    if (valueType == PropertyValueType::Computed)
        return toCSSPreservingCurrentColor(value, style);

    ColorResolver colorResolver { style };
    return CSS::Color { CSS::ResolvedColor { colorResolver.colorResolvingCurrentColor(value) } };
}

auto ToStyle<CSS::Color>::operator()(const CSS::Color& value, const BuilderState& builderState, ForVisitedLink forVisitedLink) -> Color
{
    auto resolutionState = ColorResolutionState {
        .document = builderState.document(),
        .style = builderState.style(),
        .parentStyle = builderState.parentStyleIfExists(),
        .conversionData = builderState.cssToLengthConversionData(),
        .resolvingProperty = builderState.cssPropertyID(),
        .forVisitedLink = forVisitedLink,
        .bodyTextColor = builderState.bodyTextColor(),
        .bodyTextRenderingColor = builderState.bodyTextRenderingColor()
    };
    return toStyleColor(value, resolutionState);
}

auto ToStyle<CSS::Color>::operator()(const CSS::Color& value, const BuilderState& builderState) -> Color
{
    return toStyle(value, builderState, ForVisitedLink::No);
}

auto CSSValueConversion<Color>::operator()(BuilderState& builderState, const CSSValue& value, ForVisitedLink forVisitedLink) -> Color
{
    if (!builderState.element() || !builderState.element()->isLink())
        forVisitedLink = ForVisitedLink::No;

    if (RefPtr color = dynamicDowncast<CSSColorValue>(value))
        return toStyle(color->color(), builderState, forVisitedLink);

    if (RefPtr keywordValue = dynamicDowncast<CSSKeywordValue>(value)) {
        if (auto valueID = keywordValue->valueID(); CSS::isColorKeyword(valueID))
            return toStyle(CSS::Color { CSS::KeywordColor { valueID } }, builderState, forVisitedLink);
    }

    builderState.setCurrentPropertyInvalidAtComputedValueTime();
    return Color { WebCore::Color { } };
}

auto CSSValueConversion<Color>::operator()(BuilderState& builderState, const CSSValue& value) -> Color
{
    return this->operator()(builderState, value, ForVisitedLink::No);
}

Ref<CSSValue> CSSValueCreation<Color>::operator()(CSSValuePool& pool, const Style::ComputedStyle& style, const Color& value, PropertyValueType valueType)
{
    if (valueType == PropertyValueType::Computed && value.containsCurrentColor()) {
        if (value.isCurrentColor())
            return CSSKeywordValue::create(CSSValueID::Currentcolor);
        return CSSColorValue::create(toCSSPreservingCurrentColor(value, style));
    }

    ColorResolver colorResolver { style };
    return pool.createColorValue(colorResolver.colorResolvingCurrentColor(value));
}

Ref<DeprecatedCSSOMValue> DeprecatedCSSOMValueCreation<Color>::operator()(CSSValuePool& pool, const Style::ComputedStyle& style, CSSStyleDeclaration& owner, const Color& value)
{
    return CSS::createDeprecatedCSSOMValue(pool, owner, toCSS(value, style));
}

// MARK: - Blending

auto Blending<Color>::equals(const Color& a, const Color& b, const Style::ComputedStyle& aStyle, const Style::ComputedStyle& bStyle) -> bool
{
    if (a.isCurrentColor() && b.isCurrentColor())
        return true;

    if (a.isResolvedColor() && b.isResolvedColor())
        return a.resolvedColor() == b.resolvedColor();

    ColorResolver aColorResolver { aStyle };
    ColorResolver bColorResolver { bStyle };

    return aColorResolver.colorResolvingCurrentColor(a) == bColorResolver.colorResolvingCurrentColor(b);
}

auto Blending<Color>::canBlend(const Color& a, const Color& b) -> bool
{
    // We don't animate on currentcolor-only transition.
    // https://github.com/WebKit/WebKit/blob/main/LayoutTests/imported/w3c/web-platform-tests/css/css-transitions/currentcolor-animation-001.html#L27
    return !(a.isCurrentColor() && b.isCurrentColor());
}

auto Blending<Color>::blend(const Color& a, const Color& b, const Style::ComputedStyle& aStyle, const Style::ComputedStyle& bStyle, const BlendingContext& context) -> Color
{
    ColorResolver aColorResolver { aStyle };
    ColorResolver bColorResolver { bStyle };

    return WebCore::blend(aColorResolver.colorResolvingCurrentColor(a), bColorResolver.colorResolvingCurrentColor(b), context);
}

} // namespace WebCore::Style
