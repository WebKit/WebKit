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
 * PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY
 * OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
 * OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

#pragma once

#include <WebCore/StylePrimitiveNumeric.h>
#include <WebCore/StyleUnevaluatedCalcSize.h>

namespace WebCore::Style {

// `PrimitiveNumericOrKeyword` provides an efficient representation of `Variant<N, Ks...>`.
// It should be preferred over `ValueOrKeyword<>` when the value is a numeric type.

// FIXME: Add support for non-LengthPercentage<> and non-float ResolveValueType numeric types.

// Each adds the alternatives for one function that only the sizing properties accept: calc-size(),
// stretch(<length-percentage>) and fit-content(<length-percentage>). Types without them pay nothing for them.
enum class CalcSizeSupport : bool { No, Yes };
enum class StretchNumericSupport : bool { No, Yes };
enum class FitContentNumericSupport : bool { No, Yes };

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

template<Numeric N, CalcSizeSupport calcSizeSupport, StretchNumericSupport stretchNumericSupport, FitContentNumericSupport fitContentNumericSupport, CSS::SpecificKeyword... Ks>
struct PrimitiveNumericOrKeywordOrOptionalCalcSize;

template<auto R, CalcSizeSupport calcSizeSupport, StretchNumericSupport stretchNumericSupport, FitContentNumericSupport fitContentNumericSupport, CSS::SpecificKeyword... Ks>
struct PrimitiveNumericOrKeywordOrOptionalCalcSize<LengthPercentage<R, float>, calcSizeSupport, stretchNumericSupport, fitContentNumericSupport, Ks...> {
public:
    static constexpr bool hasCalcSize = calcSizeSupport == CalcSizeSupport::Yes;
    static constexpr bool hasStretchNumeric = stretchNumericSupport == StretchNumericSupport::Yes;
    static constexpr bool hasFitContentNumeric = fitContentNumericSupport == FitContentNumericSupport::Yes;

    using Base = PrimitiveNumericOrKeywordOrOptionalCalcSize<LengthPercentage<R, float>, calcSizeSupport, stretchNumericSupport, fitContentNumericSupport, Ks...>;

    // Identifies this template for `PrimitiveNumericOrKeywordDerived`, which cannot use
    // IsBaseOfTemplate because of the non-type parameter.
    static constexpr bool isPrimitiveNumericOrKeyword = true;

    using Numeric = LengthPercentage<R, float>;
    using Keywords = WebCore::CSS::KeywordList<Ks...>;

    using Calc = typename Numeric::Calc;
    using CalcSize = UnevaluatedCalcSize;
    static_assert(!hasCalcSize || CalcSize::range == Calc::range, "calc-size() clamps to the property's range");
    using Dimension = typename Numeric::Dimension;
    using Percentage = typename Numeric::Percentage;

    // switchOn() hands over a stretch() or fit-content() as the one that matches its argument, and
    // switchOnUsingNumeric() as the Function one, just as they do for a bare <length-percentage>.
    using StretchDimension = FunctionNotation<CSSValueID::Stretch, Dimension>;
    using StretchPercentage = FunctionNotation<CSSValueID::Stretch, Percentage>;
    using StretchCalc = FunctionNotation<CSSValueID::Stretch, Calc>;
    using StretchFunction = FunctionNotation<CSSValueID::Stretch, Numeric>;

    using FitContentDimension = FunctionNotation<CSSValueID::FitContent, Dimension>;
    using FitContentPercentage = FunctionNotation<CSSValueID::FitContent, Percentage>;
    using FitContentCalc = FunctionNotation<CSSValueID::FitContent, Calc>;
    using FitContentFunction = FunctionNotation<CSSValueID::FitContent, Numeric>;

    template<WebCore::CSS::ValidKeywordForList<Keywords> Keyword>
    PrimitiveNumericOrKeywordOrOptionalCalcSize(Keyword)
        : m_value(indexForType<Keyword>())
    {
    }

    PrimitiveNumericOrKeywordOrOptionalCalcSize(Dimension dimension)
        : m_value(indexForType<Dimension>(), dimension.unresolvedValue())
    {
    }

    PrimitiveNumericOrKeywordOrOptionalCalcSize(Dimension dimension, bool hasQuirk)
        : m_value(indexForType<Dimension>(), dimension.unresolvedValue(), hasQuirk)
    {
    }

    PrimitiveNumericOrKeywordOrOptionalCalcSize(Percentage percentage)
        : m_value(indexForType<Percentage>(), percentage.unresolvedValue())
    {
    }

    PrimitiveNumericOrKeywordOrOptionalCalcSize(Calc&& calc)
        : m_value(indexForType<Calc>(), WTF::move(calc))
    {
    }

    PrimitiveNumericOrKeywordOrOptionalCalcSize(CalcSize&& calcSize) requires (hasCalcSize)
        : m_value(indexForCalcSize, WTF::move(calcSize))
    {
    }

    PrimitiveNumericOrKeywordOrOptionalCalcSize(const CalcSize& calcSize) requires (hasCalcSize)
        : m_value(indexForCalcSize, CalcSize { calcSize })
    {
    }

    PrimitiveNumericOrKeywordOrOptionalCalcSize(const StretchFunction& stretch) requires (hasStretchNumeric)
        : m_value(toRepresentation(stretch.parameters, indexForFirstStretchFunction))
    {
    }

    PrimitiveNumericOrKeywordOrOptionalCalcSize(const FitContentFunction& fitContent) requires (hasFitContentNumeric)
        : m_value(toRepresentation(fitContent.parameters, indexForFirstFitContentFunction))
    {
    }

    PrimitiveNumericOrKeywordOrOptionalCalcSize(Numeric&& numeric)
        : m_value(toRepresentation(WTF::move(numeric)))
    {
    }

    PrimitiveNumericOrKeywordOrOptionalCalcSize(const Numeric& numeric)
        : m_value(toRepresentation(numeric))
    {
    }

    PrimitiveNumericOrKeywordOrOptionalCalcSize(WebCore::CSS::ValueLiteral<WebCore::CSS::LengthUnit::Px> literal)
        : PrimitiveNumericOrKeywordOrOptionalCalcSize(Dimension { literal })
    {
    }

    PrimitiveNumericOrKeywordOrOptionalCalcSize(WebCore::CSS::ValueLiteral<WebCore::CSS::PercentageUnit::Percentage> literal)
        : PrimitiveNumericOrKeywordOrOptionalCalcSize(Percentage { literal })
    {
    }

    explicit PrimitiveNumericOrKeywordOrOptionalCalcSize(WTF::HashTableEmptyValueType token)
        : m_value(token)
    {
    }

    bool hasQuirk() const { return m_value.hasQuirk(); }

    // These are exact, so false for a stretch(). Use behavesAs() to include one, as the legacy names below do.
    ALWAYS_INLINE bool isDimension() const { return holdsAlternative<Dimension>(); }
    ALWAYS_INLINE bool isPercentage() const { return holdsAlternative<Percentage>(); }
    ALWAYS_INLINE bool isCalc() const { return holdsAlternative<Calc>(); }
    ALWAYS_INLINE bool isNumeric() const { return holdsAlternative<Numeric>(); }

    // `isKnownZero` returns whether the value can be guaranteed to be `0`. Keywords and calc() return `false`.
    ALWAYS_INLINE bool isKnownZero() const requires (Numeric::range.min <= 0 && Numeric::range.max >= 0) { return m_value.isKnownZero(evaluationKind()); }
    // `isKnownPositive` returns whether the value can be guaranteed to be more than `0`. Keywords and calc() return `false`.
    ALWAYS_INLINE bool isKnownPositive() const requires (Numeric::range.max > 0) { return m_value.isKnownPositive(evaluationKind()); }
    // `isKnownNegative` returns whether the value can be guaranteed to be less than `0`. Keywords and calc() return `false`.
    ALWAYS_INLINE bool isKnownNegative() const requires (Numeric::range.min < 0) { return m_value.isKnownNegative(evaluationKind()); }

    // `isPossiblyZero` returns whether the value can possibly be `0`. Keywords and calc() return `true`.
    ALWAYS_INLINE bool isPossiblyZero() const requires (Numeric::range.min <= 0 && Numeric::range.max >= 0) { return m_value.isPossiblyZero(evaluationKind()); }
    // `isPossiblyPositive` returns whether the value can possibly be more than `0`. Keywords and calc() return `true.
    ALWAYS_INLINE bool isPossiblyPositive() const requires (Numeric::range.max > 0) { return m_value.isPossiblyPositive(evaluationKind()); }
    // `isPossiblyNegative` returns whether the value can possibly be less than `0`. Keywords and calc() return `true.
    ALWAYS_INLINE bool isPossiblyNegative() const requires (Numeric::range.min < 0) { return m_value.isPossiblyNegative(evaluationKind()); }

    // Whether the value is stored as a `T`. Matches the alternative that switchOn() hands over, or switchOnUsingNumeric()
    // for Numeric, StretchFunction and FitContentFunction.
    template<typename T> bool holdsAlternative() const
    {
        if constexpr (std::same_as<T, Numeric>)
            return m_value.type() <= indexForCalc;
        else if constexpr (hasStretchNumeric && std::same_as<T, StretchFunction>)
            return isStretchFunction(m_value.type());
        else if constexpr (hasFitContentNumeric && std::same_as<T, FitContentFunction>)
            return isFitContentFunction(m_value.type());
        else
            return m_value.type() == indexForType<T>();
    }

    // Whether layout can treat the value as a `T`, for everything except resolving the size. In addition to a `T` itself:
    //   - a stretch() behaves as its argument.
    //   - a fit-content() behaves as the fit-content keyword.
    //   - a calc-size() with a keyword basis behaves as that keyword.
    template<typename T> bool behavesAs() const
    {
        if constexpr (hasStretchNumeric && (std::same_as<T, Numeric> || std::same_as<T, Dimension> || std::same_as<T, Percentage> || std::same_as<T, Calc>)) {
            if (holdsAlternative<FunctionNotation<CSSValueID::Stretch, T>>())
                return true;
        }

        if constexpr (hasFitContentNumeric && std::same_as<T, WebCore::CSS::Keyword::FitContent>) {
            if (holdsAlternative<FitContentFunction>())
                return true;
        }

        if constexpr (hasCalcSize && WebCore::CSS::ValidKeywordForList<T, Keywords>) {
            if (m_value.type() == indexForCalcSize)
                SUPPRESS_FORWARD_DECL_ARG return calcSizeBasisKeyword(m_value.calcSizeValue()) == T::value;
        }

        return holdsAlternative<T>();
    }

    template<typename Visitor> static decltype(auto) visitCalcSizeBasisKeyword(CSSValueID basisKeyword, NOESCAPE const Visitor& visitor) requires (Keywords::count > 0)
    {
        for (size_t offset = 0; offset < Keywords::identifiers.size(); ++offset) {
            if (Keywords::identifiers[offset] == basisKeyword)
                return Keywords::visitKeywordAtOffset(offset, visitor);
        }
        RELEASE_ASSERT_NOT_REACHED();
    }

    template<CSSValueID Name, typename Visitor> decltype(auto) visitSizingFunction(NOESCAPE const Visitor& visitor) const requires (hasStretchNumeric || hasFitContentNumeric)
    {
        auto index = toNumericIndex(m_value.type());

        if (index == indexForType<Dimension>())
            return visitor(FunctionNotation<Name, Dimension> { Dimension { m_value.value() } });
        if (index == indexForType<Percentage>())
            return visitor(FunctionNotation<Name, Percentage> { Percentage { m_value.value() } });
        if (index == indexForType<Calc>())
            SUPPRESS_FORWARD_DECL_ARG return visitor(FunctionNotation<Name, Calc> { Calc { m_value.calculationValue() } });

        RELEASE_ASSERT_NOT_REACHED();
    }

    template<typename... F> decltype(auto) switchOn(NOESCAPE F&&... f) const
    {
        auto visitor = WTF::makeVisitor(std::forward<F>(f)...);

        auto opaqueType = m_value.type();

        if constexpr (hasKeywords) {
             if (isKeyword(opaqueType))
                return Keywords::visitKeywordAtOffset(toKeywordListOffset(opaqueType), visitor);
        }

        if constexpr (hasStretchNumeric) {
            if (holdsAlternative<StretchFunction>())
                return visitSizingFunction<CSSValueID::Stretch>(visitor);
        }

        if constexpr (hasFitContentNumeric) {
            if (holdsAlternative<FitContentFunction>())
                return visitSizingFunction<CSSValueID::FitContent>(visitor);
        }

        if (opaqueType == indexForType<Dimension>())
            return visitor(Dimension { m_value.value() });
        else if (opaqueType == indexForType<Percentage>())
            return visitor(Percentage { m_value.value() });
        else if (opaqueType == indexForType<Calc>())
            SUPPRESS_FORWARD_DECL_ARG return visitor(Calc { m_value.calculationValue() });

        if constexpr (hasCalcSize) {
            if (opaqueType == indexForCalcSize)
                SUPPRESS_FORWARD_DECL_ARG return visitor(CalcSize { m_value.calcSizeValue() });
        }

        RELEASE_ASSERT_NOT_REACHED();
    }

    // Like switchOn(), except for a calc-size():
    //   - one with a keyword basis arrives as that keyword, so calc-size(auto, size * 2) goes to the Auto case.
    //   - any other arrives as a CalcSize.
    template<typename... F> decltype(auto) switchOnWithCalcSizeAsKeyword(NOESCAPE F&&... f) const requires (hasCalcSize && Keywords::count > 0)
    {
        if (m_value.type() == indexForCalcSize) {
            SUPPRESS_FORWARD_DECL_ARG auto basisKeyword = calcSizeBasisKeyword(m_value.calcSizeValue());
            if (basisKeyword != CSSValueID::Invalid)
                return visitCalcSizeBasisKeyword(basisKeyword, WTF::makeVisitor(std::forward<F>(f)...));
        }
        return switchOn(std::forward<F>(f)...);
    }

    // Unlike switchOn(), hands the <length-percentage> alternatives over as one Numeric, and the stretch() and
    // fit-content() ones as one StretchFunction or FitContentFunction. The Numeric is copied whole, so its quirk bit comes along.
    template<typename... F> decltype(auto) switchOnUsingNumeric(NOESCAPE F&&... f) const
    {
        auto visitor = WTF::makeVisitor(std::forward<F>(f)...);

        auto opaqueType = m_value.type();

        if constexpr (hasKeywords) {
             if (isKeyword(opaqueType))
                return Keywords::visitKeywordAtOffset(toKeywordListOffset(opaqueType), visitor);
        }

        if constexpr (hasCalcSize) {
            if (opaqueType == indexForCalcSize)
                SUPPRESS_FORWARD_DECL_ARG return visitor(CalcSize { m_value.calcSizeValue() });
        }

        if constexpr (hasStretchNumeric) {
            if (holdsAlternative<StretchFunction>())
                return visitor(get<StretchFunction>());
        }

        if constexpr (hasFitContentNumeric) {
            if (holdsAlternative<FitContentFunction>())
                return visitor(get<FitContentFunction>());
        }

        // Due to following static assertion, the underlying Representation can be
        // directly copied for conversion to Numeric.
        static_assert(hasSameIndicesAsNumeric());
        return visitor(Numeric { m_value });
    }

    template<typename T> T get() const
    {
        RELEASE_ASSERT(holdsAlternative<T>());
        return getUnchecked<T>();
    }

    template<typename T> std::optional<T> tryGet() const
    {
        if (!holdsAlternative<T>())
            return std::nullopt;
        return getUnchecked<T>();
    }

    bool hasSameType(const PrimitiveNumericOrKeywordOrOptionalCalcSize& other) const
    {
        return m_value.type() == other.m_value.type();
    }

    bool operator==(const PrimitiveNumericOrKeywordOrOptionalCalcSize&) const = default;

    // Legacy names.
    using Fixed = Dimension;
    using Specified = Numeric;
    ALWAYS_INLINE bool isFixed() const { return behavesAs<Dimension>(); }
    ALWAYS_INLINE bool isPercent() const { return behavesAs<Percentage>(); }
    ALWAYS_INLINE bool isCalculated() const { return behavesAs<Calc>(); }
    ALWAYS_INLINE bool isPercentOrCalculated() const { return behavesAs<Percentage>() || behavesAs<Calc>(); }
    ALWAYS_INLINE bool isSpecified() const { return behavesAs<Numeric>(); }
    std::optional<Dimension> tryFixed() const { return behavesAs<Dimension>() ? std::make_optional(getUnchecked<Dimension>()) : std::nullopt; }
    std::optional<Percentage> tryPercentage() const { return behavesAs<Percentage>() ? std::make_optional(getUnchecked<Percentage>()) : std::nullopt; }

protected:
    // For predicates that must not construct a CalcSize, since its Ref would run a destructor in
    // callers annotated NODELETE.
    ALWAYS_INLINE CalcSizeValue& calcSizeValue() const requires (hasCalcSize) { return m_value.calcSizeValue(); }

private:
    template<typename> friend struct Blending;
    template<typename, typename> friend struct Evaluation;
    template<typename, typename> friend struct EvaluationMinimum;

    using Representation = PrimitiveData;

    static constexpr bool hasKeywords = Keywords::count > 0;

    static constexpr uint8_t indexForDimension               = 0;
    static constexpr uint8_t indexForPercentage              = 1;
    static constexpr uint8_t indexForCalc                    = 2;
    static constexpr uint8_t indexForCalcSize                = hasCalcSize ? indexForCalc + 1 : 0;

    // A stretch() or fit-content() has an index for each kind of argument, in the same order as for a bare <length-percentage>.
    static constexpr uint8_t indexForFirstStretchFunction    = hasStretchNumeric ? std::max(indexForCalc, indexForCalcSize) + 1 : 0;
    static constexpr uint8_t indexForLastStretchFunction     = hasStretchNumeric ? indexForFirstStretchFunction + indexForCalc : 0;
    static constexpr uint8_t indexForFirstFitContentFunction = hasFitContentNumeric ? std::max({ indexForCalc, indexForCalcSize, indexForLastStretchFunction }) + 1 : 0;
    static constexpr uint8_t indexForLastFitContentFunction  = hasFitContentNumeric ? indexForFirstFitContentFunction + indexForCalc : 0;

    static constexpr uint8_t maxIndexWithoutKeywords         = std::max({ indexForCalc, indexForCalcSize, indexForLastStretchFunction, indexForLastFitContentFunction });
    static constexpr uint8_t indexForFirstKeyword            = hasKeywords ? maxIndexWithoutKeywords + 1 : 0;
    static constexpr uint8_t indexForLastKeyword             = hasKeywords ? indexForFirstKeyword + Keywords::count - 1 : 0;
    static constexpr uint8_t maxIndex                        = hasKeywords ? indexForLastKeyword : maxIndexWithoutKeywords;

    static consteval bool hasSameIndicesAsNumeric()
    {
        return indexForDimension == Numeric::indexForDimension
            && indexForPercentage == Numeric::indexForPercentage
            && indexForCalc == Numeric::indexForCalc;
    }

    static constexpr bool isKeyword(uint8_t opaqueType) requires (hasKeywords)
    {
        return opaqueType >= indexForFirstKeyword && opaqueType <= indexForLastKeyword;
    }
    static constexpr uint8_t toKeywordListOffset(uint8_t keywordIndex) requires (hasKeywords)
    {
        return keywordIndex - indexForFirstKeyword;
    }
    static constexpr uint8_t toKeywordIndex(uint8_t keywordListOffset) requires (hasKeywords)
    {
        return keywordListOffset + indexForFirstKeyword;
    }

    static constexpr bool isStretchFunction(uint8_t opaqueType) requires (hasStretchNumeric)
    {
        return opaqueType >= indexForFirstStretchFunction && opaqueType <= indexForLastStretchFunction;
    }
    static constexpr bool isFitContentFunction(uint8_t opaqueType) requires (hasFitContentNumeric)
    {
        return opaqueType >= indexForFirstFitContentFunction && opaqueType <= indexForLastFitContentFunction;
    }
    // The index the argument of a stretch() or fit-content() has as a bare <length-percentage>. Any other index is unchanged.
    static constexpr uint8_t toNumericIndex(uint8_t opaqueType)
    {
        if constexpr (hasStretchNumeric) {
            if (isStretchFunction(opaqueType))
                return opaqueType - indexForFirstStretchFunction;
        }
        if constexpr (hasFitContentNumeric) {
            if (isFitContentFunction(opaqueType))
                return opaqueType - indexForFirstFitContentFunction;
        }
        return opaqueType;
    }

    template<typename T> static consteval uint8_t indexForType()
    {
        if constexpr (WebCore::CSS::ValidKeywordForList<T, Keywords>)
            return toKeywordIndex(Keywords::offsetForKeyword(T { }));
        else if constexpr (std::same_as<T, Dimension>)
            return indexForDimension;
        else if constexpr (std::same_as<T, Percentage>)
            return indexForPercentage;
        else if constexpr (std::same_as<T, Calc>)
            return indexForCalc;
        else if constexpr (hasCalcSize && std::same_as<T, CalcSize>)
            return indexForCalcSize;
        else if constexpr (hasStretchNumeric && IsStretchFunction<T>)
            return indexForFirstStretchFunction + indexForType<decltype(T::parameters)>();
        else if constexpr (hasFitContentNumeric && IsFitContentFunction<T>)
            return indexForFirstFitContentFunction + indexForType<decltype(T::parameters)>();
    }

    // The value as a `T`, or the argument of a stretch() or fit-content() as one.
    template<typename T> T getUnchecked() const
    {
        if constexpr (WebCore::CSS::ValidKeywordForList<T, Keywords>)
            return T { };
        else if constexpr (std::same_as<T, Dimension> || std::same_as<T, Percentage>)
            return T { m_value.value() };
        else if constexpr (std::same_as<T, Calc>)
            SUPPRESS_FORWARD_DECL_ARG return T { m_value.calculationValue() };
        else if constexpr (hasCalcSize && std::same_as<T, CalcSize>)
            SUPPRESS_FORWARD_DECL_ARG return T { m_value.calcSizeValue() };
        else if constexpr ((hasStretchNumeric && IsStretchFunction<T>) || (hasFitContentNumeric && IsFitContentFunction<T>))
            return T { getUnchecked<decltype(T::parameters)>() };
        else if constexpr (std::same_as<T, Numeric>) {
            // Due to following static assertion, the underlying Representation can be directly copied for conversion to Numeric.
            static_assert(hasSameIndicesAsNumeric());
            if constexpr (hasStretchNumeric || hasFitContentNumeric)
                return T { m_value.withType(toNumericIndex(m_value.type())) };
            else
                return T { m_value };
        }
    }

    static Representation toRepresentation(const Numeric& numeric)
    {
        // Due to following static assertion, the underlying Representation can be directly copied for conversion from Numeric.
        static_assert(hasSameIndicesAsNumeric());
        return Representation { numeric.m_value };
    }

    static Representation toRepresentation(const Numeric& numeric, uint8_t indexForFirstFunction)
    {
        static_assert(hasSameIndicesAsNumeric());
        return numeric.m_value.withType(indexForFirstFunction + numeric.m_value.type());
    }

    PrimitiveDataEvaluationKind evaluationKind() const
    {
        auto opaqueType = m_value.type();

        if constexpr (hasKeywords) {
            if (isKeyword(opaqueType))
                return PrimitiveDataEvaluationKind::Flag;
        }

        if constexpr (hasCalcSize) {
            if (opaqueType == indexForCalcSize) {
                SUPPRESS_FORWARD_DECL_ARG auto basisKeyword = calcSizeBasisKeyword(m_value.calcSizeValue());
                return basisKeyword != CSSValueID::Invalid ? PrimitiveDataEvaluationKind::Flag : PrimitiveDataEvaluationKind::CalcSize;
            }
        }

        if constexpr (hasFitContentNumeric) {
            if (holdsAlternative<FitContentFunction>())
                return PrimitiveDataEvaluationKind::Flag;
        }

        auto index = toNumericIndex(opaqueType);
        if (index == indexForType<Dimension>())
            return PrimitiveDataEvaluationKind::Fixed;
        if (index == indexForType<Percentage>())
            return PrimitiveDataEvaluationKind::Percentage;
        if (index == indexForType<Calc>())
            return PrimitiveDataEvaluationKind::Calculation;

        RELEASE_ASSERT_NOT_REACHED();
    }

    Representation m_value;
};

template<Numeric N, CSS::SpecificKeyword... Ks>
using PrimitiveNumericOrKeyword = PrimitiveNumericOrKeywordOrOptionalCalcSize<N, CalcSizeSupport::No, StretchNumericSupport::No, FitContentNumericSupport::No, Ks...>;

template<typename T> concept HasPrimitiveNumericOrKeywordMarker = requires {
    T::isPrimitiveNumericOrKeyword;
};

template<typename T> concept PrimitiveNumericOrKeywordDerived = HasPrimitiveNumericOrKeywordMarker<T> && VariantLike<T>;

template<typename T> concept LengthPercentageOrKeywordDerived = PrimitiveNumericOrKeywordDerived<T> && T::Numeric::category == CSS::Category::LengthPercentage;

template<typename T> T get(PrimitiveNumericOrKeywordDerived auto const& value)
{
    return value.template get<T>();
}

} // namespace WebCore::Style

template<typename N, WebCore::Style::CalcSizeSupport C, WebCore::Style::StretchNumericSupport S, WebCore::Style::FitContentNumericSupport F, typename... Ks> inline constexpr auto WebCore::TreatAsVariantLike<WebCore::Style::PrimitiveNumericOrKeywordOrOptionalCalcSize<N, C, S, F, Ks...>> = true;
