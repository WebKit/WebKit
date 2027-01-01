/*
 * Copyright (C) 2011 Andreas Kling (kling@webkit.org)
 * Copyright (C) 2013 Adobe Systems Incorporated. All rights reserved.
 * Copyright (C) 2021-2023 Apple Inc. All rights reserved.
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
 *
 */

#include "config.h"
#include "CSSValue.h"

#include "CSSAppleColorFilterValue.h"
#include "CSSBackgroundRepeatValue.h"
#include "CSSBasicShapeValue.h"
#include "CSSBorderImageOutsetValue.h"
#include "CSSBorderImageRepeatValue.h"
#include "CSSBorderImageSliceValue.h"
#include "CSSBorderImageSourceValue.h"
#include "CSSBorderImageWidthValue.h"
#include "CSSBoxShadowPropertyValue.h"
#include "CSSCalcSizeValue.h"
#include "CSSCanvasValue.h"
#include "CSSClipValue.h"
#include "CSSColorImageValue.h"
#include "CSSColorSchemeValue.h"
#include "CSSColorValue.h"
#include "CSSContentValue.h"
#include "CSSCrossfadeValue.h"
#include "CSSCursorImageValue.h"
#include "CSSCustomIdentValue.h"
#include "CSSCustomPropertyValue.h"
#include "CSSDynamicRangeLimitValue.h"
#include "CSSEasingFunctionValue.h"
#include "CSSFilterImageValue.h"
#include "CSSFilterValue.h"
#include "CSSFlexWrapValue.h"
#include "CSSFontFaceSrcValue.h"
#include "CSSFontFamilyNameValue.h"
#include "CSSFontFeatureValue.h"
#include "CSSFontPaletteValue.h"
#include "CSSFontStyleRangeValue.h"
#include "CSSFontStyleWithAngleValue.h"
#include "CSSFontValue.h"
#include "CSSFontVariationValue.h"
#include "CSSFreeformGradientValue.h"
#include "CSSFunctionValue.h"
#include "CSSGradientValue.h"
#include "CSSGridAutoFlowValue.h"
#include "CSSGridLineValue.h"
#include "CSSGridTemplateAreasValue.h"
#include "CSSGridTemplateListValue.h"
#include "CSSGridTrackSizesValue.h"
#include "CSSImageSetOptionValue.h"
#include "CSSImageSetValue.h"
#include "CSSImageValue.h"
#include "CSSKeywordValue.h"
#include "CSSLightDarkImageValue.h"
#include "CSSMaskBorderOutsetValue.h"
#include "CSSMaskBorderRepeatValue.h"
#include "CSSMaskBorderSliceValue.h"
#include "CSSMaskBorderSourceValue.h"
#include "CSSMaskBorderWidthValue.h"
#include "CSSMeshGradientValue.h"
#include "CSSNamedImageValue.h"
#include "CSSOffsetRotateValue.h"
#include "CSSPaintImageValue.h"
#include "CSSParamValue.h"
#include "CSSPathValue.h"
#include "CSSPositionValue.h"
#include "CSSPrimitiveValue.h"
#include "CSSProperty.h"
#include "CSSQuotesValue.h"
#include "CSSRatioValue.h"
#include "CSSRayValue.h"
#include "CSSScrollValue.h"
#include "CSSSerializationContext.h"
#include "CSSShorthandSubstitutionValue.h"
#include "CSSStringValue.h"
#include "CSSSubstitutionValue.h"
#include "CSSSymbolsFunctionValue.h"
#include "CSSTextShadowPropertyValue.h"
#include "CSSToLengthConversionData.h"
#include "CSSTransformListValue.h"
#include "CSSURLValue.h"
#include "CSSUnicodeRangeValue.h"
#include "CSSValueList.h"
#include "CSSValuePair.h"
#include "CSSValueTypeSwitch.h"
#include "CSSViewValue.h"
#include "CSSWebkitBoxReflectValue.h"
#include "ComputedStyleDependencies.h"
#include "DeprecatedCSSOMCustomValue.h"
#include "EventTarget.h"
#include <wtf/Hasher.h>

#if ENABLE(SPATIAL_PORTAL)
#include "CSSPinnedAnchorNameValue.h"
#include "CSSPortalStageValue.h"
#endif

namespace WebCore {

struct SameSizeAsCSSValue {
    uint32_t refCount;
    uint32_t bitfields;
};

static_assert(sizeof(CSSValue) == sizeof(SameSizeAsCSSValue), "CSS value should stay small");

DEFINE_ALLOCATOR_WITH_HEAP_IDENTIFIER(CSSValue);

#define WEBCORE_CHECK_CSS_VALUE_CLASS(Class, Type) \
    static_assert(std::derived_from<Class, CSSValueContainingVector> == cssValueClassTypes<CSSValueContainingVector>.contains(CSSValue::ClassType::Type), #Class " is wrong in cssValueClassTypes<CSSValueContainingVector>");
WEBCORE_FOR_EACH_CSS_VALUE_CLASS(WEBCORE_CHECK_CSS_VALUE_CLASS)
#undef WEBCORE_CHECK_CSS_VALUE_CLASS

static_assert(cssValueClassTypes<CSSValue>.size() == static_cast<size_t>(CSSValue::ClassType::HighestEnumValue) + 1, "Each CSSValue::ClassType must be listed in WEBCORE_FOR_EACH_CSS_VALUE_CLASS");

inline bool CSSValue::customTraverseSubresources(NOESCAPE const Function<bool(const CachedResource&)>&)
{
    return false;
}

bool CSSValue::traverseSubresources(NOESCAPE const Function<bool(const CachedResource&)>& handler) const
{
    return switchOnType(*this, [&](auto& value) {
        return value.customTraverseSubresources(handler);
    });
}

IterationStatus CSSValue::visitChildren(NOESCAPE const Function<IterationStatus(CSSValue&)>& func) const
{
    return switchOnType(*this, [&](auto& value) {
        return value.customVisitChildren(func);
    });
}

bool CSSValue::mayDependOnBaseURL() const
{
    return switchOnType(*this, [&](auto& value) {
        return value.customMayDependOnBaseURL();
    });
}

ComputedStyleDependencies CSSValue::computedStyleDependencies() const
{
    ComputedStyleDependencies dependencies;
    collectComputedStyleDependencies(dependencies);
    return dependencies;
}

void CSSValue::collectComputedStyleDependencies(ComputedStyleDependencies& dependencies) const
{
    // FIXME: Unclear why it's OK that we do not cover CSSValuePair, CSSBorderImageSliceValue, CSSBorderImageWidthValue, and others here. Probably should use a generic lambda unless they don't allow the primitive values that can have dependencies. May want to base this on a traverseValues or forEachValue function instead.
    // FIXME: Consider a non-recursive algorithm for walking this tree of dependencies.
    switchOnType(*this,
        [&](const CSSValueContainingVector& list) {
            for (Ref listValue : list)
                listValue->collectComputedStyleDependencies(dependencies);
        },
        [&](const CSSPrimitiveValue& primitiveValue) {
            primitiveValue.collectComputedStyleDependencies(dependencies);
        },
        [&](const CSSCalcSizeValue& calcSizeValue) {
            calcSizeValue.collectComputedStyleDependencies(dependencies);
        },
        [&](const CSSColorValue& colorValue) {
            colorValue.collectComputedStyleDependencies(dependencies);
        },
        [&](const CSSColorImageValue& colorImageValue) {
            colorImageValue.collectComputedStyleDependencies(dependencies);
        },
        [&](const CSSGradientValue& gradientValue) {
            gradientValue.collectComputedStyleDependencies(dependencies);
        },
        [&](const CSSMeshGradientValue& meshGradientValue) {
            meshGradientValue.collectComputedStyleDependencies(dependencies);
        },
        [&](const CSSFreeformGradientValue& freeformGradientValue) {
            freeformGradientValue.collectComputedStyleDependencies(dependencies);
        },
        [&](const CSSFilterImageValue& filterImageValue) {
            filterImageValue.collectComputedStyleDependencies(dependencies);
        },
        [&](const CSSCrossfadeValue& crossfadeValue) {
            crossfadeValue.collectComputedStyleDependencies(dependencies);
        },
        [&](const CSSLightDarkImageValue& lightDarkImageValue) {
            lightDarkImageValue.collectComputedStyleDependencies(dependencies);
        },
        [](const CSSValue&) { }
    );
}

bool CSSValue::equals(const CSSValue& other) const
{
    if (classType() == other.classType()) {
        return switchOnType(*this, [&]<typename ValueType>(ValueType& typedThis) {
            static_assert(!std::is_same_v<decltype(&ValueType::equals), decltype(&CSSValue::equals)>);
            return typedThis.equals(uncheckedDowncast<ValueType>(other));
        });
    }
    if (auto* thisList = dynamicDowncast<CSSValueList>(*this))
        return thisList->containsSingleEqualItem(other);
    if (RefPtr otherList = dynamicDowncast<CSSValueList>(other))
        return otherList->containsSingleEqualItem(*this);
    return false;
}

bool CSSValue::addHash(Hasher& hasher) const
{
    // To match equals() a single item list could have the same hash as the item.
    // FIXME: Some Style::Builder functions can only handle list values.

    add(hasher, classType());

    return switchOnType(*this, [&](auto& typedThis) {
        return typedThis.addDerivedHash(hasher);
    });
}

// FIXME: Add custom hash functions for all derived classes and remove this function.
bool CSSValue::addDerivedHash(Hasher& hasher) const
{
    add(hasher, this);
    return false;
}

String CSSValue::cssText(const CSS::SerializationContext& context) const
{
    return switchOnType(*this, [&](auto& value) {
        return value.customCSSText(context);
    });
}

ASCIILiteral CSSValue::separatorCSSText(ValueSeparator separator)
{
    switch (separator) {
        case ValueSeparator::Space:
        return " "_s;
        case ValueSeparator::Comma:
        return ", "_s;
        case ValueSeparator::Slash:
        return " / "_s;
    }
    ASSERT_NOT_REACHED();
    return " "_s;
}

void CSSValue::operator delete(CSSValue* value, std::destroying_delete_t)
{
    switchOnType(*value, []<typename ValueType>(ValueType& value) {
        std::destroy_at(&value);
        ValueType::freeAfterDestruction(&value);
    });
}

Ref<DeprecatedCSSOMValue> CSSValue::createDeprecatedCSSOMWrapper(CSSStyleDeclaration& owner) const
{
    return switchOnType(*this, [&](auto& value) -> Ref<DeprecatedCSSOMValue> {
        return value.customCreateDeprecatedCSSOMWrapper(owner);
    });
}

Ref<DeprecatedCSSOMValue> CSSValue::customCreateDeprecatedCSSOMWrapper(CSSStyleDeclaration& owner) const
{
    return DeprecatedCSSOMCustomValue::create([copy = Ref { *this }](const CSS::SerializationContext& context) {
        return copy->cssText(context);
    }, owner);
}

void add(Hasher& hasher, const CSSValue& value)
{
    value.addHash(hasher);
}

} // namespace WebCore
