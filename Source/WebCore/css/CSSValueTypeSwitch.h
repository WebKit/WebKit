/*
 * Copyright (C) 2026 Samuel Weinig <sam@webkit.org>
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

#pragma once

#include "CSSValue.h"
#include <wtf/EnumSet.h>
#include <wtf/TypeSwitch.h>

namespace WebCore {

// macro(Class, CSSValue::ClassType)
#define WEBCORE_FOR_EACH_CSS_VALUE_CLASS_COMMON(macro) \
    macro(CSSPrimitiveValue, Primitive) \
    macro(CSSImageValue, Image) \
    macro(CSSImageSetOptionValue, ImageSetOption) \
    macro(CSSCursorImageValue, CursorImage) \
    macro(CSSCanvasValue, Canvas) \
    macro(CSSPaintImageValue, PaintImage) \
    macro(CSSNamedImageValue, NamedImage) \
    macro(CSSColorImageValue, ColorImage) \
    macro(CSSLightDarkImageValue, LightDarkImage) \
    macro(CSSCrossfadeValue, Crossfade) \
    macro(CSSFilterImageValue, FilterImage) \
    macro(CSSGradientValue, Gradient) \
    macro(CSSMeshGradientValue, MeshGradient) \
    macro(CSSFreeformGradientValue, FreeformGradient) \
    macro(CSSAppleColorFilterValue, AppleColorFilter) \
    macro(CSSBackgroundRepeatValue, BackgroundRepeat) \
    macro(CSSBasicShapeValue, BasicShape) \
    macro(CSSBorderImageOutsetValue, BorderImageOutset) \
    macro(CSSBorderImageRepeatValue, BorderImageRepeat) \
    macro(CSSBorderImageSliceValue, BorderImageSlice) \
    macro(CSSBorderImageSourceValue, BorderImageSource) \
    macro(CSSBorderImageWidthValue, BorderImageWidth) \
    macro(CSSBoxShadowPropertyValue, BoxShadowProperty) \
    macro(CSSCalcSizeValue, CalcSize) \
    macro(CSSClipValue, Clip) \
    macro(CSSColorValue, Color) \
    macro(CSSContentValue, Content) \
    macro(CSSCustomIdentValue, CustomIdent) \
    macro(CSSCustomPropertyValue, CustomProperty) \
    macro(CSSDynamicRangeLimitValue, DynamicRangeLimit) \
    macro(CSSEasingFunctionValue, EasingFunction) \
    macro(CSSFilterValue, Filter) \
    macro(CSSFlexWrapValue, FlexWrap) \
    macro(CSSFontValue, Font) \
    macro(CSSFontFaceSrcLocalValue, FontFaceSrcLocal) \
    macro(CSSFontFaceSrcResourceValue, FontFaceSrcResource) \
    macro(CSSFontFamilyNameValue, FontFamilyName) \
    macro(CSSFontFeatureValue, FontFeature) \
    macro(CSSFontPaletteValue, FontPalette) \
    macro(CSSFontStyleRangeValue, FontStyleRange) \
    macro(CSSFontStyleWithAngleValue, FontStyleWithAngle) \
    macro(CSSFontVariationValue, FontVariation) \
    macro(CSSGridAutoFlowValue, GridAutoFlow) \
    macro(CSSGridLineValue, GridLineValue) \
    macro(CSSGridTemplateAreasValue, GridTemplateAreas) \
    macro(CSSGridTemplateListValue, GridTemplateList) \
    macro(CSSGridTrackSizesValue, GridTrackSizes) \
    macro(CSSKeywordValue, Keyword) \
    macro(CSSMaskBorderOutsetValue, MaskBorderOutset) \
    macro(CSSMaskBorderRepeatValue, MaskBorderRepeat) \
    macro(CSSMaskBorderSliceValue, MaskBorderSlice) \
    macro(CSSMaskBorderSourceValue, MaskBorderSource) \
    macro(CSSMaskBorderWidthValue, MaskBorderWidth) \
    macro(CSSOffsetRotateValue, OffsetRotate) \
    macro(CSSParamValue, Param) \
    macro(CSSPathValue, Path) \
    macro(CSSShorthandSubstitutionValue, ShorthandSubstitution) \
    macro(CSSPositionValue, Position) \
    macro(CSSPositionXValue, PositionX) \
    macro(CSSPositionYValue, PositionY) \
    macro(CSSQuotesValue, Quotes) \
    macro(CSSRatioValue, Ratio) \
    macro(CSSRayValue, Ray) \
    macro(CSSScrollValue, Scroll) \
    macro(CSSTextShadowPropertyValue, TextShadowProperty) \
    macro(CSSURLValue, URL) \
    macro(CSSUnicodeRangeValue, UnicodeRange) \
    macro(CSSValuePair, ValuePair) \
    macro(CSSStringValue, String) \
    macro(CSSSubstitutionValue, Substitution) \
    macro(CSSSymbolsFunctionValue, SymbolsFunction) \
    macro(CSSViewValue, View) \
    macro(CSSWebkitBoxReflectValue, WebkitBoxReflect) \
    macro(CSSValueList, ValueList) \
    macro(CSSFunctionValue, Function) \
    macro(CSSImageSetValue, ImageSet) \
    macro(CSSTransformListValue, TransformList)

#if ENABLE(DARK_MODE_CSS)
#define WEBCORE_FOR_EACH_CSS_VALUE_CLASS_COLOR_SCHEME(macro) \
    macro(CSSColorSchemeValue, ColorScheme)
#else
#define WEBCORE_FOR_EACH_CSS_VALUE_CLASS_COLOR_SCHEME(macro)
#endif

#if ENABLE(SPATIAL_PORTAL)
#define WEBCORE_FOR_EACH_CSS_VALUE_CLASS_SPATIAL_PORTAL(macro) \
    macro(CSSPinnedAnchorNameValue, PinnedAnchorName) \
    macro(CSSPortalStageValue, PortalStage)
#else
#define WEBCORE_FOR_EACH_CSS_VALUE_CLASS_SPATIAL_PORTAL(macro)
#endif

#define WEBCORE_FOR_EACH_CSS_VALUE_CLASS(macro) \
    WEBCORE_FOR_EACH_CSS_VALUE_CLASS_COMMON(macro) \
    WEBCORE_FOR_EACH_CSS_VALUE_CLASS_COLOR_SCHEME(macro) \
    WEBCORE_FOR_EACH_CSS_VALUE_CLASS_SPATIAL_PORTAL(macro)

#define WEBCORE_DECLARE_CSS_VALUE_CLASS(Class, Type) class Class;
WEBCORE_FOR_EACH_CSS_VALUE_CLASS(WEBCORE_DECLARE_CSS_VALUE_CLASS)
#undef WEBCORE_DECLARE_CSS_VALUE_CLASS

class CSSValueContainingVector;

using CSSValueClassTypeSet = EnumSet<CSSValue::ClassType>;

template<typename> inline constexpr CSSValueClassTypeSet cssValueClassTypes { };

#define WEBCORE_DEFINE_CSS_VALUE_CLASS_TYPES(Class, Type) \
    template<> inline constexpr CSSValueClassTypeSet cssValueClassTypes<Class> { CSSValue::ClassType::Type };
WEBCORE_FOR_EACH_CSS_VALUE_CLASS(WEBCORE_DEFINE_CSS_VALUE_CLASS_TYPES)
#undef WEBCORE_DEFINE_CSS_VALUE_CLASS_TYPES

template<CSSValue::ClassType> struct CSSValueClassForType;

#define WEBCORE_DEFINE_CSS_VALUE_CLASS_FOR_TYPE(Class, Type) \
    template<> struct CSSValueClassForType<CSSValue::ClassType::Type> { \
        using type = Class; \
    };
WEBCORE_FOR_EACH_CSS_VALUE_CLASS(WEBCORE_DEFINE_CSS_VALUE_CLASS_FOR_TYPE)
#undef WEBCORE_DEFINE_CSS_VALUE_CLASS_FOR_TYPE

#define WEBCORE_LIST_CSS_VALUE_CLASS_TYPE(Class, Type) CSSValue::ClassType::Type,
template<> inline constexpr CSSValueClassTypeSet cssValueClassTypes<CSSValue> {
    WEBCORE_FOR_EACH_CSS_VALUE_CLASS(WEBCORE_LIST_CSS_VALUE_CLASS_TYPE)
};
#undef WEBCORE_LIST_CSS_VALUE_CLASS_TYPE

template<> inline constexpr CSSValueClassTypeSet cssValueClassTypes<CSSValueContainingVector> {
    CSSValue::ClassType::ValueList,
    CSSValue::ClassType::Function,
    CSSValue::ClassType::ImageSet,
    CSSValue::ClassType::TransformList,
};

} // namespace WebCore

namespace WTF {

template<std::derived_from<WebCore::CSSValue> T>
struct TypeSwitchTagTraits<T> {
    static_assert(!WebCore::cssValueClassTypes<T>.isEmpty(), "Add the class to WEBCORE_FOR_EACH_CSS_VALUE_CLASS");
    using Tag = WebCore::CSSValue::ClassType;
    static Tag tag(const WebCore::CSSValue& value) { return value.classType(); }
    static constexpr auto& tags = WebCore::cssValueClassTypes<T>;
    template<Tag tag> using ClassForTag = typename WebCore::CSSValueClassForType<tag>::type;
};

} // namespace WTF
