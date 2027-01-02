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

#include <WebCore/CSSKeywordList.h>
#include <WebCore/StylePrimitiveNumeric.h>
#include <WebCore/StyleUnevaluatedCalcSize.h>
#include <algorithm>
#include <array>
#include <wtf/Brigand.h>

namespace WebCore::Style {

// `PrimitiveNumericOrKeyword` provides an efficient representation of `Variant<Ts...>`, where each of `Ts` is one of:
//   - a numeric type.
//   - a `FunctionNotation` of one of those numeric types, such as stretch(<length-percentage>).
//   - `UnevaluatedCalcSize`, for calc-size(). Use `SizeOrKeyword` for this, which also converts and blends it.
//   - a keyword.
//   - `TracksQuirkyEm`, which is not an alternative, but enables `hasQuirk()`.
// Types only pay for the alternatives they list.
// Prefer it over `ValueOrKeyword<>` for a composite type like <length-percentage>, or for more than one alternative besides the keywords.
// `ValueOrKeyword<>` can be smaller for any other single numeric type.

struct TracksQuirkyEm { };

namespace Detail {

// The types that switchOn() hands an alternative over as. Each has its own type index.
template<typename T> struct StoredTypes {
    using type = brigand::list<T>;
};
template<DimensionPercentageNumeric T> struct StoredTypes<T> {
    using type = brigand::list<typename T::Dimension, typename T::Percentage, typename T::Calc>;
};
template<> struct StoredTypes<TracksQuirkyEm> {
    using type = brigand::list<>;
};
template<CSSValueID Name, typename List> struct StoredFunctionTypes;
template<CSSValueID Name, typename... Ts> struct StoredFunctionTypes<Name, brigand::list<Ts...>> {
    using type = brigand::list<FunctionNotation<Name, Ts>...>;
};
template<CSSValueID Name, typename T> struct StoredTypes<FunctionNotation<Name, T>> {
    using type = typename StoredFunctionTypes<Name, typename StoredTypes<T>::type>::type;
};

template<typename T, typename List> struct ListContainsImpl : std::false_type { };
template<typename T, typename... Ts> struct ListContainsImpl<T, brigand::list<Ts...>> : std::bool_constant<(std::same_as<T, Ts> || ...)> { };
template<typename T, typename List> concept ListContains = ListContainsImpl<T, List>::value;

template<typename T, typename... Ts> consteval size_t indexInList(brigand::list<Ts...>)
{
    constexpr std::array matches { std::same_as<T, Ts>... };
    return std::distance(matches.begin(), std::ranges::find(matches, true));
}

template<typename T, auto unit> concept HasCanonicalUnit = NonCompositeNumeric<T> && std::same_as<std::remove_cv_t<decltype(T::unit)>, decltype(unit)> && (T::unit == unit);
template<auto unit, typename List> struct TypesForLiteral;
template<auto unit, typename... Ts> struct TypesForLiteral<unit, brigand::list<Ts...>> {
    using type = brigand::append<std::conditional_t<HasCanonicalUnit<Ts, unit>, brigand::list<Ts>, brigand::list<>>...>;
};

// Names a numeric alternative after its type, so a Flex<R, V> is available as `Flex`.
template<typename> struct AlternativeNames;
template<auto R, typename V> struct AlternativeNames<Integer<R, V>> { using Integer = Style::Integer<R, V>; };
template<auto R, typename V> struct AlternativeNames<Number<R, V>> { using Number = Style::Number<R, V>; };
template<auto R, typename V> struct AlternativeNames<Percentage<R, V>> { using Percentage = Style::Percentage<R, V>; };
template<auto R, typename V> struct AlternativeNames<Angle<R, V>> { using Angle = Style::Angle<R, V>; };
template<auto R, typename V> struct AlternativeNames<Length<R, V>> { using Length = Style::Length<R, V>; };
template<auto R, typename V> struct AlternativeNames<Time<R, V>> { using Time = Style::Time<R, V>; };
template<auto R, typename V> struct AlternativeNames<Frequency<R, V>> { using Frequency = Style::Frequency<R, V>; };
template<auto R, typename V> struct AlternativeNames<Resolution<R, V>> { using Resolution = Style::Resolution<R, V>; };
template<auto R, typename V> struct AlternativeNames<Flex<R, V>> { using Flex = Style::Flex<R, V>; };
template<DimensionPercentageNumeric T> struct DimensionPercentageNames {
    using Dimension = typename T::Dimension;
    using Percentage = typename T::Percentage;
    using Calc = typename T::Calc;

    // Legacy name.
    using Fixed = Dimension;
};
template<auto R, typename V> struct AlternativeNames<AnglePercentage<R, V>> : DimensionPercentageNames<AnglePercentage<R, V>> { using AnglePercentage = Style::AnglePercentage<R, V>; };
template<auto R, typename V> struct AlternativeNames<LengthPercentage<R, V>> : DimensionPercentageNames<LengthPercentage<R, V>> { using LengthPercentage = Style::LengthPercentage<R, V>; };

template<typename> struct NumericNames;
template<typename... Ts> struct WTF_EMPTY_BASE_CLASS NumericNames<brigand::list<Ts...>> : AlternativeNames<Ts>... { };
template<typename T> struct NumericNames<brigand::list<T>> : AlternativeNames<T> {
    // Only expose a type alias called `Numeric` when there is a single numeric type, as it would be ambiguous otherwise.
    using Numeric = T;

    // Legacy name.
    using Specified = T;
};

// Only expose a type alias called `CalcSize` when calc-size() is one of the alternatives.
template<bool> struct CalcSizeName { };
template<> struct CalcSizeName<true> { using CalcSize = UnevaluatedCalcSize; };

template<typename> struct HasDistinctCategories;
template<typename... Ts> struct HasDistinctCategories<brigand::list<Ts...>> {
    template<typename T> static constexpr size_t countWithSameCategory = (size_t { 0 } + ... + HasSameCategory<T, Ts>);
    static constexpr bool value = ((countWithSameCategory<Ts> <= 1) && ...);
};

template<typename... Ts> using NumericTypes = brigand::filter<brigand::list<Ts...>, IsNumeric<brigand::_1>>;

template<typename Distinct, typename... Vs> struct PrimitiveDataForValues;
template<typename... Distinct> struct PrimitiveDataForValues<brigand::list<Distinct...>> {
    using type = PrimitiveData<Distinct...>;
};
template<typename... Distinct, typename V, typename... Rest> struct PrimitiveDataForValues<brigand::list<Distinct...>, V, Rest...>
    : PrimitiveDataForValues<std::conditional_t<WTF::IsAnyOf<V, Distinct...>, brigand::list<Distinct...>, brigand::list<Distinct..., V>>, Rest...> { };

template<typename> struct PrimitiveDataForNumericTypes;
template<typename... Ts> struct PrimitiveDataForNumericTypes<brigand::list<Ts...>> : PrimitiveDataForValues<brigand::list<>, typename Ts::ResolvedValueType...> { };

} // namespace Detail

template<typename... Ts>
struct WTF_EMPTY_BASE_CLASS PrimitiveNumericOrKeyword : Detail::NumericNames<Detail::NumericTypes<Ts...>>, Detail::CalcSizeName<Detail::ListContains<UnevaluatedCalcSize, brigand::list<Ts...>>> {
public:
    using Base = PrimitiveNumericOrKeyword<Ts...>;

    using Keywords = WebCore::CSS::KeywordsIn<Ts...>;
    using AlternativesWithoutKeywords = brigand::remove<WebCore::CSS::NonKeywordsIn<Ts...>, TracksQuirkyEm>;

    using StoredTypesWithoutKeywords = brigand::append<std::conditional_t<WebCore::CSS::SpecificKeyword<Ts>, brigand::list<>, typename Detail::StoredTypes<Ts>::type>...>;
    static_assert(brigand::is_set<Ts...>::value, "each alternative can only be listed once");
    static_assert(Detail::HasDistinctCategories<StoredTypesWithoutKeywords>::value, "two numeric types accept the same values, such as LengthPercentage and Length, or one type with two ranges");

    using NumericTypes = Detail::NumericTypes<Ts...>;
    static constexpr auto numericTypeCount = brigand::size<NumericTypes>::value;
    static_assert(numericTypeCount > 0);

    static constexpr bool hasCalcSize = Detail::ListContains<UnevaluatedCalcSize, AlternativesWithoutKeywords>;
    static_assert(!hasCalcSize || Detail::ListContains<LengthPercentage<UnevaluatedCalcSize::range, float>, AlternativesWithoutKeywords>, "calc-size() clamps to the range of the <length-percentage>");

    static constexpr bool hasDimensionPercentage = (DimensionPercentageNumeric<Ts> || ...);

    static constexpr bool tracksQuirkyEm = (std::same_as<Ts, TracksQuirkyEm> || ...);
    static_assert(!tracksQuirkyEm || (IsLengthPercentage<Ts> || ...), "only a <length-percentage> can be quirky");

    template<WebCore::CSS::ValidKeywordForList<Keywords> Keyword>
    PrimitiveNumericOrKeyword(Keyword)
        : m_value(indexForType<Keyword>())
    {
    }

    template<NonCompositeNumeric T>
        requires (Detail::ListContains<T, StoredTypesWithoutKeywords>)
    PrimitiveNumericOrKeyword(T numeric)
        : m_value(indexForType<T>(), numeric.unresolvedValue())
    {
    }

    template<auto R, typename V>
        requires (tracksQuirkyEm && Detail::ListContains<Length<R, V>, StoredTypesWithoutKeywords>)
    PrimitiveNumericOrKeyword(Length<R, V> length, bool hasQuirk)
        : m_value(hasQuirk ? indexForQuirkyDimension : indexForType<Length<R, V>>(), length.unresolvedValue())
    {
    }

    template<typename CSSType>
        requires (Detail::ListContains<UnevaluatedCalculation<CSSType>, StoredTypesWithoutKeywords>)
    PrimitiveNumericOrKeyword(UnevaluatedCalculation<CSSType>&& calc)
        : m_value(indexForType<UnevaluatedCalculation<CSSType>>(), WTF::move(calc))
    {
    }

    template<typename CSSType>
        requires (Detail::ListContains<UnevaluatedCalculation<CSSType>, StoredTypesWithoutKeywords>)
    PrimitiveNumericOrKeyword(const UnevaluatedCalculation<CSSType>& calc)
        : m_value(indexForType<UnevaluatedCalculation<CSSType>>(), calc)
    {
    }

    template<DimensionPercentageNumeric T>
        requires (Detail::ListContains<T, AlternativesWithoutKeywords>)
    PrimitiveNumericOrKeyword(const T& numeric)
        : m_value(toRepresentation(numeric, indexForType<typename T::Dimension>()))
    {
    }

    PrimitiveNumericOrKeyword(UnevaluatedCalcSize&& calcSize) requires (hasCalcSize)
        : m_value(indexForType<UnevaluatedCalcSize>(), WTF::move(calcSize))
    {
    }

    PrimitiveNumericOrKeyword(const UnevaluatedCalcSize& calcSize) requires (hasCalcSize)
        : m_value(indexForType<UnevaluatedCalcSize>(), UnevaluatedCalcSize { calcSize })
    {
    }

    template<typename Function>
        requires (IsFunctionNotation<Function> && Detail::ListContains<Function, AlternativesWithoutKeywords>)
    PrimitiveNumericOrKeyword(const Function& function)
        : m_value(toRepresentation(function))
    {
    }

    template<auto unit>
        requires (brigand::size<typename Detail::TypesForLiteral<unit, StoredTypesWithoutKeywords>::type>::value == 1)
    PrimitiveNumericOrKeyword(WebCore::CSS::ValueLiteral<unit> literal)
        : PrimitiveNumericOrKeyword(brigand::front<typename Detail::TypesForLiteral<unit, StoredTypesWithoutKeywords>::type> { literal })
    {
    }

    explicit PrimitiveNumericOrKeyword(WTF::HashTableEmptyValueType token)
        : m_value(token)
    {
    }

    bool hasQuirk() const requires (tracksQuirkyEm) { return m_value.type() == indexForQuirkyDimension; }

    ALWAYS_INLINE bool isDimension() const requires (hasDimensionPercentage) { return holdsAlternative<typename Base::Dimension>(); }
    ALWAYS_INLINE bool isPercentage() const requires (hasDimensionPercentage) { return holdsAlternative<typename Base::Percentage>(); }
    ALWAYS_INLINE bool isCalc() const requires (hasDimensionPercentage) { return holdsAlternative<typename Base::Calc>(); }
    ALWAYS_INLINE bool isDimensionPercentage() const requires (hasDimensionPercentage) { return isDimension() || isPercentage() || isCalc(); }
    ALWAYS_INLINE bool isNumeric() const requires (numericTypeCount == 1) { return holdsAlternative<typename Base::Numeric>(); }

    // For a function, the following answer for its argument.

    // `isKnownZero` returns whether the value can be guaranteed to be `0`. Keywords and calc() return `false`.
    ALWAYS_INLINE bool isKnownZero() const requires ((AllowsZero<Ts> || ...)) { return m_value.isKnownZero(evaluationKind()); }
    // `isKnownPositive` returns whether the value can be guaranteed to be more than `0`. Keywords and calc() return `false`.
    ALWAYS_INLINE bool isKnownPositive() const requires ((AllowsPositive<Ts> || ...)) { return m_value.isKnownPositive(evaluationKind()); }
    // `isKnownNegative` returns whether the value can be guaranteed to be less than `0`. Keywords and calc() return `false`.
    ALWAYS_INLINE bool isKnownNegative() const requires ((AllowsNegative<Ts> || ...)) { return m_value.isKnownNegative(evaluationKind()); }

    // `isPossiblyZero` returns whether the value can possibly be `0`. Keywords and calc() return `true`.
    ALWAYS_INLINE bool isPossiblyZero() const requires ((AllowsZero<Ts> || ...)) { return m_value.isPossiblyZero(evaluationKind()); }
    // `isPossiblyPositive` returns whether the value can possibly be more than `0`. Keywords and calc() return `true.
    ALWAYS_INLINE bool isPossiblyPositive() const requires ((AllowsPositive<Ts> || ...)) { return m_value.isPossiblyPositive(evaluationKind()); }
    // `isPossiblyNegative` returns whether the value can possibly be less than `0`. Keywords and calc() return `true.
    ALWAYS_INLINE bool isPossiblyNegative() const requires ((AllowsNegative<Ts> || ...)) { return m_value.isPossiblyNegative(evaluationKind()); }

    // Whether the value is stored as a `T`. Matches the alternative that switchOn() or switchOnUsingNumeric() hands over.
    template<typename T> bool holdsAlternative() const
    {
        // The types an alternative is stored as follow each other.
        using StoredTypes = typename Detail::StoredTypes<T>::type;
        auto opaqueType = type();
        return opaqueType >= indexForType<brigand::front<StoredTypes>>() && opaqueType <= indexForType<brigand::back<StoredTypes>>();
    }

    template<typename Visitor> static decltype(auto) visitCalcSizeBasisKeyword(CSSValueID basisKeyword, NOESCAPE const Visitor& visitor) requires (Keywords::count > 0)
    {
        for (size_t offset = 0; offset < Keywords::identifiers.size(); ++offset) {
            if (Keywords::identifiers[offset] == basisKeyword)
                return Keywords::visitKeywordAtOffset(offset, visitor);
        }
        RELEASE_ASSERT_NOT_REACHED();
    }

    template<typename... F> decltype(auto) switchOn(NOESCAPE F&&... f) const
    {
        auto visitor = WTF::makeVisitor(std::forward<F>(f)...);

        auto opaqueType = type();

        if constexpr (hasKeywords) {
            if (isKeyword(opaqueType))
                return Keywords::visitKeywordAtOffset(toKeywordListOffset(opaqueType), visitor);
        }

        return visitNonKeywordAlternatives(StoredTypesWithoutKeywords { }, visitor);
    }

    // Like switchOn(), except for a calc-size():
    //   - one with a keyword basis arrives as that keyword, so calc-size(auto, size * 2) goes to the Auto case.
    //   - any other arrives as an UnevaluatedCalcSize.
    template<typename... F> decltype(auto) switchOnWithCalcSizeAsKeyword(NOESCAPE F&&... f) const requires (hasCalcSize && Keywords::count > 0)
    {
        if (type() == indexForType<UnevaluatedCalcSize>()) {
            SUPPRESS_FORWARD_DECL_ARG auto basisKeyword = calcSizeBasisKeyword(m_value.calcSizeValue());
            if (basisKeyword != CSSValueID::Invalid)
                return visitCalcSizeBasisKeyword(basisKeyword, WTF::makeVisitor(std::forward<F>(f)...));
        }
        return switchOn(std::forward<F>(f)...);
    }

    // Unlike switchOn(), hands a composite type like <length-percentage> over as one LengthPercentage, and a function
    // wrapping one as a FunctionNotation of LengthPercentage. Whether it has a quirk is lost.
    template<typename... F> decltype(auto) switchOnUsingNumeric(NOESCAPE F&&... f) const
    {
        auto visitor = WTF::makeVisitor(std::forward<F>(f)...);

        auto opaqueType = type();

        if constexpr (hasKeywords) {
            if (isKeyword(opaqueType))
                return Keywords::visitKeywordAtOffset(toKeywordListOffset(opaqueType), visitor);
        }

        return visitNonKeywordAlternatives(AlternativesWithoutKeywords { }, visitor);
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

    bool hasSameType(const PrimitiveNumericOrKeyword& other) const
    {
        return type() == other.type();
    }

    bool operator==(const PrimitiveNumericOrKeyword& other) const { return m_value == other.m_value; }

    // Legacy names.
    ALWAYS_INLINE bool isFixed() const requires (hasDimensionPercentage) { return isDimension(); }
    ALWAYS_INLINE bool isPercent() const requires (hasDimensionPercentage) { return isPercentage(); }
    ALWAYS_INLINE bool isCalculated() const requires (hasDimensionPercentage) { return isCalc(); }
    ALWAYS_INLINE bool isPercentOrCalculated() const requires (hasDimensionPercentage) { return isPercentage() || isCalc(); }
    ALWAYS_INLINE bool isSpecified() const requires (numericTypeCount == 1) { return isNumeric(); }
    auto tryFixed() const requires (hasDimensionPercentage) { return tryGet<typename Base::Dimension>(); }
    auto tryPercentage() const requires (hasDimensionPercentage) { return tryGet<typename Base::Percentage>(); }

protected:
    // For predicates that must not construct an UnevaluatedCalcSize, since its Ref would run a destructor in
    // callers annotated NODELETE.
    ALWAYS_INLINE CalcSizeValue& calcSizeValue() const requires (hasCalcSize) { return m_value.calcSizeValue(); }

    PrimitiveDataEvaluationKind evaluationKind() const
    {
        if constexpr (hasKeywords) {
            if (isKeyword(type()))
                return PrimitiveDataEvaluationKind::Flag;
        }

        return evaluationKindForStoredTypes(StoredTypesWithoutKeywords { });
    }

private:
    template<typename> friend struct Blending;
    template<typename, typename> friend struct Evaluation;
    template<typename, typename> friend struct EvaluationMinimum;

    using Representation = typename Detail::PrimitiveDataForNumericTypes<NumericTypes>::type;

    static constexpr bool hasKeywords = Keywords::count > 0;

    static constexpr uint8_t indexForFirstKeyword = brigand::size<StoredTypesWithoutKeywords>::value;
    static constexpr uint8_t indexForLastKeyword = hasKeywords ? indexForFirstKeyword + Keywords::count - 1 : 0;

    static constexpr uint8_t indexForQuirkyDimension = indexForFirstKeyword + Keywords::count;

    uint8_t type() const
    {
        auto type = m_value.type();
        if constexpr (tracksQuirkyEm) {
            if (type == indexForQuirkyDimension)
                return indexForType<typename Base::Dimension>();
        }
        return type;
    }

    template<typename T> static consteval bool isValidAlternative()
    {
        if constexpr (WebCore::CSS::SpecificKeyword<T> || std::same_as<T, UnevaluatedCalcSize> || std::same_as<T, TracksQuirkyEm>)
            return true;
        else if constexpr (IsFunctionNotation<T>)
            return Detail::ListContains<decltype(T::parameters), AlternativesWithoutKeywords>;
        else
            return Numeric<T>;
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

    template<typename T> static consteval uint8_t indexForType()
    {
        static_assert((isValidAlternative<Ts>() && ...), "each alternative must be a numeric type, a function, calc-size() or a keyword, and a function's argument must be an alternative as well");

        if constexpr (WebCore::CSS::ValidKeywordForList<T, Keywords>)
            return toKeywordIndex(Keywords::offsetForKeyword(T { }));
        else {
            static_assert(Detail::ListContains<T, StoredTypesWithoutKeywords>);
            return Detail::indexInList<T>(StoredTypesWithoutKeywords { });
        }
    }

    template<typename T, typename... Rest, typename Visitor> decltype(auto) visitNonKeywordAlternatives(brigand::list<T, Rest...>, NOESCAPE const Visitor& visitor) const
    {
        if constexpr (sizeof...(Rest) > 0) {
            if (!holdsAlternative<T>())
                return visitNonKeywordAlternatives(brigand::list<Rest...> { }, visitor);
        } else
            RELEASE_ASSERT(holdsAlternative<T>());
        return visitor(getUnchecked<T>());
    }

    template<typename T> T getUnchecked() const
    {
        if constexpr (WebCore::CSS::ValidKeywordForList<T, Keywords>)
            return T { };
        else if constexpr (DimensionPercentageNumeric<T>)
            return getUncheckedDimensionPercentage<T>(indexForType<typename T::Dimension>());
        else if constexpr (IsFunctionNotation<T>) {
            using Argument = decltype(T::parameters);
            if constexpr (DimensionPercentageNumeric<Argument>)
                return T { getUncheckedDimensionPercentage<Argument>(indexForType<FunctionNotation<T::name, typename Argument::Dimension>>()) };
            else
                return T { getUnchecked<Argument>() };
        } else if constexpr (Style::Calc<T>)
            SUPPRESS_FORWARD_DECL_ARG return T { m_value.calculationValue() };
        else if constexpr (std::same_as<T, UnevaluatedCalcSize>)
            SUPPRESS_FORWARD_DECL_ARG return T { m_value.calcSizeValue() };
        else
            return T { m_value.template value<typename T::ResolvedValueType>() };
    }

    // The types a composite type is stored as follow each other, in the order it uses itself. So its Representation can be
    // copied by offsetting the type index by that of the dimension.

    template<DimensionPercentageNumeric T> T getUncheckedDimensionPercentage(uint8_t indexForDimension) const
    {
        static_assert(hasSameOrderAsStoredTypes<T>());
        return T { typename T::Representation(type() - indexForDimension, m_value) };
    }

    template<DimensionPercentageNumeric T> static Representation toRepresentation(const T& dimensionPercentage, uint8_t indexForDimension)
    {
        static_assert(hasSameOrderAsStoredTypes<T>());
        return Representation(indexForDimension + dimensionPercentage.m_value.type(), dimensionPercentage.m_value);
    }

    template<CSSValueID Name, typename Argument> static Representation toRepresentation(const FunctionNotation<Name, Argument>& function)
    {
        if constexpr (DimensionPercentageNumeric<Argument>)
            return toRepresentation(function.parameters, indexForType<FunctionNotation<Name, typename Argument::Dimension>>());
        else
            return Representation { indexForType<FunctionNotation<Name, Argument>>(), function.parameters.unresolvedValue() };
    }

    template<DimensionPercentageNumeric T> static consteval bool hasSameOrderAsStoredTypes()
    {
        using List = typename Detail::StoredTypes<T>::type;
        return T::indexForDimension == Detail::indexInList<typename T::Dimension>(List { })
            && T::indexForPercentage == Detail::indexInList<typename T::Percentage>(List { })
            && T::indexForCalc == Detail::indexInList<typename T::Calc>(List { });
    }

    template<typename T> static consteval PrimitiveDataEvaluationKind evaluationKindForStoredType()
    {
        if constexpr (IsFunctionNotation<T>)
            return evaluationKindForStoredType<decltype(T::parameters)>();
        else if constexpr (IsPercentage<T>)
            return PrimitiveDataEvaluationKind::Percentage;
        else if constexpr (Style::Calc<T>)
            return PrimitiveDataEvaluationKind::Calculation;
        else if constexpr (std::same_as<T, UnevaluatedCalcSize>)
            return PrimitiveDataEvaluationKind::CalcSize;
        else
            return PrimitiveDataEvaluationKind::Fixed;
    }

    template<typename T, typename... Rest> PrimitiveDataEvaluationKind evaluationKindForStoredTypes(brigand::list<T, Rest...>) const
    {
        if (type() == indexForType<T>())
            return evaluationKindForStoredType<T>();
        if constexpr (sizeof...(Rest) > 0)
            return evaluationKindForStoredTypes(brigand::list<Rest...> { });
        else
            RELEASE_ASSERT_NOT_REACHED();
    }

    Representation m_value;
};

template<typename T> concept PrimitiveNumericOrKeywordDerived = VariantLike<T> && WTF::IsBaseOfTemplate<PrimitiveNumericOrKeyword, T>::value;

// Types that also accept another numeric type, such as <flex>, are left out. They need their own evaluation.
template<typename T> concept LengthPercentageOrKeywordDerived = PrimitiveNumericOrKeywordDerived<T> && IsLengthPercentage<typename T::Numeric>;

template<typename T> T get(PrimitiveNumericOrKeywordDerived auto const& value)
{
    return value.template get<T>();
}

// Defined in StylePrimitiveNumericOrKeyword+CSSValueConversion.h
template<PrimitiveNumericOrKeywordDerived StyleType> struct CSSValueConversion<StyleType>;

// Defined in StylePrimitiveNumericOrKeyword+DeprecatedCSSValueConversion.h
template<LengthPercentageOrKeywordDerived StyleType> struct DeprecatedCSSValueConversion<StyleType>;

// Defined in StylePrimitiveNumericOrKeyword+Blending.h
template<PrimitiveNumericOrKeywordDerived StyleType> struct Blending<StyleType>;

// Defined in StylePrimitiveNumericTypes+Evaluation.h
template<LengthPercentageOrKeywordDerived StyleType, typename Result> struct Evaluation<StyleType, Result>;

// Defined in StylePrimitiveNumericTypes+EvaluationMinimum.h
template<LengthPercentageOrKeywordDerived StyleType, typename Result> struct EvaluationMinimum<StyleType, Result>;

} // namespace WebCore::Style

template<typename... Ts> inline constexpr auto WebCore::TreatAsVariantLike<WebCore::Style::PrimitiveNumericOrKeyword<Ts...>> = true;
