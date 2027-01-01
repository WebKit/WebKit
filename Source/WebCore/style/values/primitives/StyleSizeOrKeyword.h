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
 * PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY
 * OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
 * OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

#pragma once

#include <WebCore/StyleCalcSizeValue+Evaluation.h>
#include <WebCore/StylePrimitiveNumericOrKeyword.h>

namespace WebCore::Style {

// Match every kind of argument, for visitors that do not tell them apart.
template<typename> inline constexpr bool isStretchFunctionType = false;
template<typename T> inline constexpr bool isStretchFunctionType<FunctionNotation<CSSValueID::Stretch, T>> = true;
template<typename T> concept IsStretchFunction = isStretchFunctionType<T>;

template<typename> inline constexpr bool isFitContentFunctionType = false;
template<typename T> inline constexpr bool isFitContentFunctionType<FunctionNotation<CSSValueID::FitContent, T>> = true;
template<typename T> concept IsFitContentFunction = isFitContentFunctionType<T>;

// For visitors that treat an argument the same whether or not it is in a stretch().
template<typename T> const auto& withoutStretch(const T& value LIFETIME_BOUND)
{
    if constexpr (IsStretchFunction<T>)
        return value.parameters;
    else
        return value;
}

template<CSS::SpecificKeyword... Ks>
using SizeNumericOrKeyword = PrimitiveNumericOrKeyword<
    LengthPercentage<CSS::NonnegativeLayoutUnitClamped>,
    FunctionNotation<CSSValueID::Stretch, LengthPercentage<CSS::NonnegativeLayoutUnitClamped>>,
    FunctionNotation<CSSValueID::FitContent, LengthPercentage<CSS::NonnegativeLayoutUnitClamped>>,
    UnevaluatedCalcSize,
    Ks...
>;

// Base for the sizing properties, which accept `calc-size()`, `stretch()` and `fit-content()` in addition to a
// <length-percentage> and their keywords. Being a distinct base keeps the handling of those off the
// other <length-percentage>-or-keyword types.
template<CSS::SpecificKeyword... Ks>
struct SizeOrKeyword : SizeNumericOrKeyword<Ks...> {
    using NumericOrKeyword = SizeNumericOrKeyword<Ks...>;
    using Base = SizeOrKeyword<Ks...>;

    // switchOn() hands over a stretch() or fit-content() as the one that matches its argument, and
    // switchOnUsingNumeric() as the Function one, just as they do for a bare <length-percentage>.
    using StretchDimension = FunctionNotation<CSSValueID::Stretch, typename NumericOrKeyword::Dimension>;
    using StretchPercentage = FunctionNotation<CSSValueID::Stretch, typename NumericOrKeyword::Percentage>;
    using StretchCalc = FunctionNotation<CSSValueID::Stretch, typename NumericOrKeyword::Calc>;
    using StretchFunction = FunctionNotation<CSSValueID::Stretch, typename NumericOrKeyword::Numeric>;

    using FitContentDimension = FunctionNotation<CSSValueID::FitContent, typename NumericOrKeyword::Dimension>;
    using FitContentPercentage = FunctionNotation<CSSValueID::FitContent, typename NumericOrKeyword::Percentage>;
    using FitContentCalc = FunctionNotation<CSSValueID::FitContent, typename NumericOrKeyword::Calc>;
    using FitContentFunction = FunctionNotation<CSSValueID::FitContent, typename NumericOrKeyword::Numeric>;

    using NumericOrKeyword::NumericOrKeyword;

    ALWAYS_INLINE bool isCalcSize() const { return this->template holdsAlternative<typename NumericOrKeyword::CalcSize>(); }
    ALWAYS_INLINE UnevaluatedCalcSize calcSize() const { return this->template get<typename NumericOrKeyword::CalcSize>(); }

    ALWAYS_INLINE bool isStretchFunction() const { return this->template holdsAlternative<StretchFunction>(); }
    ALWAYS_INLINE bool isFitContentFunction() const { return this->template holdsAlternative<FitContentFunction>(); }

    // Whether layout can treat the value as a `T`, for everything except resolving the size. In addition to a `T` itself:
    //   - a stretch() behaves as its argument. It sizes the margin box rather than the box selected by box-sizing.
    //   - a fit-content() behaves as the fit-content keyword.
    //   - a calc-size() with a keyword basis behaves as that keyword.
    // switchOn() hands each of them only to its own case.
    template<typename T> bool behavesAs() const
    {
        if constexpr (WebCore::CSS::ValidKeywordForList<T, typename NumericOrKeyword::Keywords>) {
            if (isCalcSize())
                return calcSizeBasis() == T::value;
            if constexpr (std::same_as<T, CSS::Keyword::FitContent>) {
                if (isFitContentFunction())
                    return true;
            }
            return this->template holdsAlternative<T>();
        } else
            return this->template holdsAlternative<T>() || this->template holdsAlternative<FunctionNotation<CSSValueID::Stretch, T>>();
    }

    ALWAYS_INLINE bool isKnownZero() const { return !isFitContentFunction() && NumericOrKeyword::isKnownZero(); }
    ALWAYS_INLINE bool isKnownPositive() const { return !isFitContentFunction() && NumericOrKeyword::isKnownPositive(); }
    ALWAYS_INLINE bool isPossiblyZero() const { return isFitContentFunction() || NumericOrKeyword::isPossiblyZero(); }
    ALWAYS_INLINE bool isPossiblyPositive() const { return isFitContentFunction() || NumericOrKeyword::isPossiblyPositive(); }

    ALWAYS_INLINE bool isFixed() const { return behavesAs<typename NumericOrKeyword::Dimension>(); }
    ALWAYS_INLINE bool isPercent() const { return behavesAs<typename NumericOrKeyword::Percentage>(); }
    ALWAYS_INLINE bool isCalculated() const { return behavesAs<typename NumericOrKeyword::Calc>(); }

    // Specified because a calc-size() resolves to a length, unless its basis is a keyword, in which
    // case it behaves as that keyword.
    ALWAYS_INLINE bool isSpecified() const
    {
        if (isCalcSize())
            return calcSizeBasis() == CSSValueID::Invalid;
        return behavesAs<typename NumericOrKeyword::Numeric>();
    }

    // A calc-size() resolves against the containing block whenever a percentage appears anywhere in
    // it, so percentage bookkeeping has to see it.
    ALWAYS_INLINE bool isPercentOrCalculated() const
    {
        if (isCalcSize())
            SUPPRESS_FORWARD_DECL_ARG return calcSizeBasis() == CSSValueID::Invalid && calcSizeHasPercentage(this->calcSizeValue());
        return isPercent() || isCalculated();
    }

    std::optional<typename NumericOrKeyword::Dimension> tryFixed() const
    {
        if (auto stretch = this->template tryGet<StretchDimension>())
            return stretch->parameters;
        return NumericOrKeyword::tryFixed();
    }

    std::optional<typename NumericOrKeyword::Percentage> tryPercentage() const
    {
        if (auto stretch = this->template tryGet<StretchPercentage>())
            return stretch->parameters;
        return NumericOrKeyword::tryPercentage();
    }

private:
    template<typename, typename> friend struct Evaluation;
    template<typename, typename> friend struct EvaluationMinimum;

    // The keyword basis of a calc-size(), or CSSValueID::Invalid if it has another basis.
    ALWAYS_INLINE CSSValueID calcSizeBasis() const { SUPPRESS_FORWARD_DECL_ARG return calcSizeBasisKeyword(this->calcSizeValue()); }

    // Whatever behaves as a keyword evaluates as one.
    PrimitiveDataEvaluationKind evaluationKind() const
    {
        if (isFitContentFunction() || (isCalcSize() && calcSizeBasis() != CSSValueID::Invalid))
            return PrimitiveDataEvaluationKind::Flag;
        return NumericOrKeyword::evaluationKind();
    }
};

// Written as a refinement of LengthPercentageOrKeywordDerived so that specializations constrained on
// it are more specialized than ones constrained on that, rather than ambiguous with them.
template<typename T> concept SizeOrKeywordDerived = LengthPercentageOrKeywordDerived<T> && WTF::IsBaseOfTemplate<SizeOrKeyword, T>::value;

// Defined in StyleSizeOrKeyword+CSSValueConversion.h
template<SizeOrKeywordDerived StyleType> struct CSSValueConversion<StyleType>;

// Defined in StyleSizeOrKeyword+Blending.h
template<SizeOrKeywordDerived StyleType> struct Blending<StyleType>;

} // namespace WebCore::Style
