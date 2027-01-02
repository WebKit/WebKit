/*
 * Copyright (C) 2025-2026 Samuel Weinig <sam@webkit.org>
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

#include <WebCore/StyleZoomPrimitives.h>
#include <concepts>
#include <type_traits>
#include <wtf/StdLibExtras.h>

namespace WebCore {

namespace CSS {
struct Range;
}

namespace Style {

namespace Calculation {
class Value;
}

class CalcSizeValue;
class UnevaluatedCalcSize;
class UnevaluatedCalculationBase;

template<typename V> concept PrimitiveDataValue = WTF::IsAnyOf<V, float, double, int, unsigned, short, unsigned short>;

enum class PrimitiveDataKind : uint8_t {
    None,
    Float,
    Double,
    Int,
    Unsigned,
    Short,
    UnsignedShort,
    Calculation,
    CalcSize,
    HashTableEmpty,
    HashTableDeleted,
};

enum class PrimitiveDataEvaluationKind : uint8_t {
    Fixed,
    Percentage,
    Calculation,
    CalcSize,
    Flag
};

struct PrimitiveDataBase {
    uint8_t type() const { return m_opaqueType; }
    bool hasQuirk() const { return m_hasQuirk; }

protected:
    PrimitiveDataBase(uint8_t opaqueType, PrimitiveDataKind kind, bool hasQuirk = false)
        : m_opaqueType { opaqueType }
        , m_kind { kind }
        , m_hasQuirk { hasQuirk }
    {
    }

    PrimitiveDataBase(const PrimitiveDataBase&) = default;
    PrimitiveDataBase& operator=(const PrimitiveDataBase&) = default;
    ~PrimitiveDataBase() = default;

    template<PrimitiveDataValue V> static consteval PrimitiveDataKind kindForValue()
    {
        if constexpr (std::same_as<V, float>)
            return PrimitiveDataKind::Float;
        else if constexpr (std::same_as<V, double>)
            return PrimitiveDataKind::Double;
        else if constexpr (std::same_as<V, int>)
            return PrimitiveDataKind::Int;
        else if constexpr (std::same_as<V, unsigned>)
            return PrimitiveDataKind::Unsigned;
        else if constexpr (std::same_as<V, short>)
            return PrimitiveDataKind::Short;
        else
            return PrimitiveDataKind::UnsignedShort;
    }

    // Both of these kinds store a handle rather than a value, but into different maps.
    bool usesHandle() const { return m_kind == PrimitiveDataKind::Calculation || m_kind == PrimitiveDataKind::CalcSize; }

    WEBCORE_EXPORT static unsigned createHandle(UnevaluatedCalculationBase&&);
    WEBCORE_EXPORT static unsigned createHandle(const UnevaluatedCalculationBase&);
    WEBCORE_EXPORT static unsigned createHandle(UnevaluatedCalcSize&&);
    WEBCORE_EXPORT static unsigned createHandle(const UnevaluatedCalcSize&);

    NODELETE WEBCORE_EXPORT void refHandle(unsigned) const;
    WEBCORE_EXPORT void derefHandle(unsigned) const;

    NODELETE WEBCORE_EXPORT Calculation::Value& calculationValueForHandle(unsigned) const;
    NODELETE WEBCORE_EXPORT CalcSizeValue& calcSizeValueForHandle(unsigned) const;

    WEBCORE_EXPORT double nonNanCalculatedValue(unsigned handle, CSS::Range, double maxValue, const ZoomFactor& usedZoom) const;
    WEBCORE_EXPORT double nonNanCalcSizeValue(unsigned handle, CSS::Range, double maxValue, const ZoomFactor& usedZoom) const;
    WEBCORE_EXPORT bool areHandlesEqual(unsigned, unsigned) const;

    uint8_t m_opaqueType { 0 };
    PrimitiveDataKind m_kind { PrimitiveDataKind::None };
    bool m_hasQuirk { false };
};

template<PrimitiveDataValue... Vs> struct PrimitiveData : PrimitiveDataBase {
    static_assert(sizeof...(Vs) > 0);

    PrimitiveData(uint8_t opaqueType)
        : PrimitiveDataBase { opaqueType, PrimitiveDataKind::None }
    {
    }

    template<WTF::IsAnyOf<Vs...> V> PrimitiveData(uint8_t opaqueType, V value, bool hasQuirk = false)
        : PrimitiveDataBase { opaqueType, kindForValue<V>(), hasQuirk }
    {
        member<V>(m_storage) = value;
    }

    explicit PrimitiveData(uint8_t opaqueType, UnevaluatedCalculationBase&& value)
        : PrimitiveDataBase { opaqueType, PrimitiveDataKind::Calculation }
    {
        m_storage.handle = createHandle(WTF::move(value));
    }

    explicit PrimitiveData(uint8_t opaqueType, const UnevaluatedCalculationBase& value)
        : PrimitiveDataBase { opaqueType, PrimitiveDataKind::Calculation }
    {
        m_storage.handle = createHandle(value);
    }

    explicit PrimitiveData(uint8_t opaqueType, UnevaluatedCalcSize&& value)
        : PrimitiveDataBase { opaqueType, PrimitiveDataKind::CalcSize }
    {
        m_storage.handle = createHandle(WTF::move(value));
    }

    explicit PrimitiveData(uint8_t opaqueType, const UnevaluatedCalcSize& value)
        : PrimitiveDataBase { opaqueType, PrimitiveDataKind::CalcSize }
    {
        m_storage.handle = createHandle(value);
    }

    template<typename... Us> PrimitiveData(uint8_t opaqueType, const PrimitiveData<Us...>& other)
        : PrimitiveDataBase { other }
    {
        m_opaqueType = opaqueType;

        if constexpr (std::same_as<PrimitiveData, PrimitiveData<Us...>>)
            m_storage = other.m_storage;
        else if (usesHandle())
            m_storage.handle = other.m_storage.handle;
        else {
            bool copied = (copyValueIfHeld<Vs>(other) || ...);
            ASSERT_UNUSED(copied, copied || m_kind == PrimitiveDataKind::None);
        }

        if (usesHandle())
            refHandle(m_storage.handle);
    }

    explicit PrimitiveData(WTF::HashTableEmptyValueType)
        : PrimitiveDataBase { 0, PrimitiveDataKind::HashTableEmpty }
    {
    }

    explicit PrimitiveData(WTF::HashTableDeletedValueType)
        : PrimitiveDataBase { 0, PrimitiveDataKind::HashTableDeleted }
    {
    }

    PrimitiveData(const PrimitiveData& other)
        : PrimitiveDataBase { other }
        , m_storage { other.m_storage }
    {
        if (usesHandle())
            refHandle(m_storage.handle);
    }

    PrimitiveData(PrimitiveData&& other)
        : PrimitiveDataBase { other }
        , m_storage { other.m_storage }
    {
        other.releaseHandle();
    }

    PrimitiveData& operator=(const PrimitiveData& other)
    {
        if (this == &other)
            return *this;

        if (usesHandle())
            derefHandle(m_storage.handle);

        PrimitiveDataBase::operator=(other);
        m_storage = other.m_storage;

        if (usesHandle())
            refHandle(m_storage.handle);
        return *this;
    }

    PrimitiveData& operator=(PrimitiveData&& other)
    {
        if (this == &other)
            return *this;

        if (usesHandle())
            derefHandle(m_storage.handle);

        PrimitiveDataBase::operator=(other);
        m_storage = other.m_storage;

        other.releaseHandle();
        return *this;
    }

    ~PrimitiveData()
    {
        if (usesHandle())
            derefHandle(m_storage.handle);
    }

    bool operator==(const PrimitiveData& other) const
    {
        if (m_opaqueType != other.m_opaqueType || m_kind != other.m_kind || m_hasQuirk != other.m_hasQuirk)
            return false;
        if (usesHandle())
            return areHandlesEqual(m_storage.handle, other.m_storage.handle);
        if (!holdsValue())
            return true;
        return ((holds<Vs>() && value<Vs>() == other.template value<Vs>()) || ...);
    }

    template<WTF::IsAnyOf<Vs...> V> V value() const { ASSERT(m_kind == kindForValue<V>()); return member<V>(m_storage); }
    NODELETE Calculation::Value& calculationValue() const { return calculationValueForHandle(m_storage.handle); }
    NODELETE CalcSizeValue& calcSizeValue() const { return calcSizeValueForHandle(m_storage.handle); }

    bool isKnownZero(PrimitiveDataEvaluationKind kind) const { return evaluatesToValue(kind) && isZero(); }
    bool isKnownPositive(PrimitiveDataEvaluationKind kind) const { return evaluatesToValue(kind) && isPositive(); }
    bool isKnownNegative(PrimitiveDataEvaluationKind kind) const { return evaluatesToValue(kind) && isNegative(); }

    bool isPossiblyZero(PrimitiveDataEvaluationKind kind) const { return !evaluatesToValue(kind) || isZero(); }
    bool isPossiblyPositive(PrimitiveDataEvaluationKind kind) const { return !evaluatesToValue(kind) || isPositive(); }
    bool isPossiblyNegative(PrimitiveDataEvaluationKind kind) const { return !evaluatesToValue(kind) || isNegative(); }

    template<auto range, typename ReturnType, typename MaximumType>
    ReturnType minimumValueForPrimitiveDataWithLazyMaximum(PrimitiveDataEvaluationKind, NOESCAPE const Invocable<MaximumType()> auto& lazyMaximumValueFunctor, ZoomFactor) const
        requires (sizeof...(Vs) == 1 && (std::floating_point<Vs> && ...));

    template<auto range, typename ReturnType, typename MaximumType>
    ReturnType valueForPrimitiveDataWithLazyMaximum(PrimitiveDataEvaluationKind, NOESCAPE const Invocable<MaximumType()> auto& lazyMaximumValueFunctor, ZoomFactor) const
        requires (sizeof...(Vs) == 1 && (std::floating_point<Vs> && ...));

private:
    template<PrimitiveDataValue...> friend struct PrimitiveData;

    static constexpr bool hasSingleValueType = sizeof...(Vs) == 1;

    struct Unused { };

    union Storage {
        unsigned handle { 0 };
        float floatValue;
        int intValue;
        unsigned unsignedValue;
        short shortValue;
        unsigned short unsignedShortValue;
        std::conditional_t<WTF::IsAnyOf<double, Vs...>, double, Unused> doubleValue;
    };

    template<typename V> static auto& member(auto& storage LIFETIME_BOUND)
    {
        if constexpr (std::same_as<V, float>)
            return storage.floatValue;
        else if constexpr (std::same_as<V, double>)
            return storage.doubleValue;
        else if constexpr (std::same_as<V, int>)
            return storage.intValue;
        else if constexpr (std::same_as<V, unsigned>)
            return storage.unsignedValue;
        else if constexpr (std::same_as<V, short>)
            return storage.shortValue;
        else
            return storage.unsignedShortValue;
    }

    template<typename V, typename... Us> bool copyValueIfHeld(const PrimitiveData<Us...>& other)
    {
        if constexpr (WTF::IsAnyOf<V, Us...>) {
            if (m_kind == kindForValue<V>()) {
                member<V>(m_storage) = other.template value<V>();
                return true;
            }
        }
        return false;
    }

    void releaseHandle()
    {
        if (usesHandle()) {
            m_storage.handle = 0;
            m_kind = PrimitiveDataKind::None;
        }
    }

    bool holdsValue() const { return ((m_kind == kindForValue<Vs>()) || ...); }

    template<typename V> bool holds() const { return hasSingleValueType || m_kind == kindForValue<V>(); }

    template<typename V> static bool isNegative(V value)
    {
        if constexpr (std::unsigned_integral<V>)
            return false;
        else
            return value < 0;
    }

    bool isZero() const { return ((holds<Vs>() && !value<Vs>()) || ...); }
    bool isPositive() const { return ((holds<Vs>() && value<Vs>() > 0) || ...); }
    bool isNegative() const { return ((holds<Vs>() && isNegative(value<Vs>())) || ...); }

    static bool evaluatesToValue(PrimitiveDataEvaluationKind kind) { return kind == PrimitiveDataEvaluationKind::Fixed || kind == PrimitiveDataEvaluationKind::Percentage; }

    template<auto range, typename ReturnType, typename MaximumType>
    ReturnType evaluate(PrimitiveDataEvaluationKind, NOESCAPE const Invocable<MaximumType()> auto& lazyMaximumValueFunctor, NOESCAPE const Invocable<ReturnType()> auto& flagFunctor, ZoomFactor) const;

    Storage m_storage;
};

template<PrimitiveDataValue... Vs>
template<auto range, typename ReturnType, typename MaximumType>
ReturnType PrimitiveData<Vs...>::evaluate(PrimitiveDataEvaluationKind evaluationKind, NOESCAPE const Invocable<MaximumType()> auto& lazyMaximumValueFunctor, NOESCAPE const Invocable<ReturnType()> auto& flagFunctor, ZoomFactor zoom) const
{
    using V = std::common_type_t<Vs...>;

    switch (evaluationKind) {
    case PrimitiveDataEvaluationKind::Fixed:
        return ReturnType(value<V>() * zoom.value);
    case PrimitiveDataEvaluationKind::Percentage:
        return ReturnType(static_cast<V>(lazyMaximumValueFunctor() * value<V>() / static_cast<V>(100)));
    case PrimitiveDataEvaluationKind::Calculation:
        ASSERT(m_kind == PrimitiveDataKind::Calculation);
        return ReturnType(static_cast<V>(nonNanCalculatedValue(m_storage.handle, range, static_cast<V>(lazyMaximumValueFunctor()), zoom)));
    case PrimitiveDataEvaluationKind::CalcSize:
        ASSERT(m_kind == PrimitiveDataKind::CalcSize);
        return ReturnType(nonNanCalcSizeValue(m_storage.handle, range, lazyMaximumValueFunctor(), zoom));
    case PrimitiveDataEvaluationKind::Flag:
        ASSERT(!usesHandle());
        return flagFunctor();
    }
    ASSERT_NOT_REACHED();
    return ReturnType(0);
}

template<PrimitiveDataValue... Vs>
template<auto range, typename ReturnType, typename MaximumType>
ReturnType PrimitiveData<Vs...>::minimumValueForPrimitiveDataWithLazyMaximum(PrimitiveDataEvaluationKind evaluationKind, NOESCAPE const Invocable<MaximumType()> auto& lazyMaximumValueFunctor, ZoomFactor zoom) const
    requires (sizeof...(Vs) == 1 && (std::floating_point<Vs> && ...))
{
    return evaluate<range, ReturnType, MaximumType>(evaluationKind, lazyMaximumValueFunctor, [] ALWAYS_INLINE_LAMBDA { return ReturnType(0); }, zoom);
}

template<PrimitiveDataValue... Vs>
template<auto range, typename ReturnType, typename MaximumType>
ReturnType PrimitiveData<Vs...>::valueForPrimitiveDataWithLazyMaximum(PrimitiveDataEvaluationKind evaluationKind, NOESCAPE const Invocable<MaximumType()> auto& lazyMaximumValueFunctor, ZoomFactor zoom) const
    requires (sizeof...(Vs) == 1 && (std::floating_point<Vs> && ...))
{
    return evaluate<range, ReturnType, MaximumType>(evaluationKind, lazyMaximumValueFunctor, [&] ALWAYS_INLINE_LAMBDA { return ReturnType(lazyMaximumValueFunctor()); }, zoom);
}

} // namespace Style
} // namespace WebCore
