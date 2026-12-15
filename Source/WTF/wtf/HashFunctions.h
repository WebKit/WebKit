/*
 * Copyright (C) 2005-2019, 2026 Apple Inc. All rights reserved.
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
 *
 */

#pragma once

#include <array>
#include <limits>
#include <stdint.h>
#include <tuple>
#include <wtf/Forward.h>
#include <wtf/GetPtr.h>
#include <wtf/Int128.h>
#include <wtf/MathExtras.h>
#include <wtf/RefPtr.h>
#include <wtf/StdLibExtras.h>

#if OS(DARWIN)
#include <mach/vm_param.h>
#endif

namespace WTF::Detail {

// Duplicated from RapidHash.h to avoid an extra header dependency.
inline constexpr uint64_t intHashSecret1 = 0x2d358dccaa6c78a5ULL;
inline constexpr uint64_t intHashSecret2 = 0x8bb84b93962eacc9ULL;

ALWAYS_INLINE uint64_t rapidHashMix64(uint64_t a, uint64_t b)
{
    UInt128 product = static_cast<UInt128>(a) * static_cast<UInt128>(b);
    return static_cast<uint64_t>(product) ^ static_cast<uint64_t>(product >> 64);
}

template<typename T>
constexpr unsigned hashMixBitWidth()
{
    if constexpr (std::is_integral_v<T>) {
        static_assert(sizeof(T) <= sizeof(uint64_t), "hashMix arguments must fit in 64 bits");
        return std::numeric_limits<T>::digits + std::numeric_limits<T>::is_signed;
    } else if constexpr (std::is_enum_v<T>) {
        static_assert(sizeof(T) <= sizeof(uint64_t), "hashMix arguments must fit in 64 bits");
        using Underlying = std::underlying_type_t<T>;
        unsigned width = std::numeric_limits<Underlying>::digits + std::numeric_limits<Underlying>::is_signed;
        if constexpr (std::numeric_limits<Underlying>::digits > 1 && requires { sizeof(EnumTraits<T>); }) {
            if constexpr (requires { EnumTraits<T>::values::min; }
                && requires { EnumTraits<T>::values::max; }) {
                constexpr auto minVal = std::to_underlying(EnumTraits<T>::values::min);
                constexpr auto maxVal = std::to_underlying(EnumTraits<T>::values::max);
                if constexpr (minVal >= 0 && maxVal >= minVal)
                    width = std::max<unsigned>(1, std::bit_width(static_cast<uint64_t>(maxVal)));
            } else if constexpr (requires { EnumTraits<T>::max; }) {
                constexpr auto toIntegral = [](auto value) constexpr {
                    if constexpr (std::is_enum_v<decltype(value)>)
                        return std::to_underlying(value);
                    else
                        return value;
                };
                constexpr auto minVal = [&] constexpr {
                    if constexpr (requires { EnumTraits<T>::min; })
                        return toIntegral(EnumTraits<T>::min);
                    else
                        return static_cast<Underlying>(0);
                }();
                constexpr auto maxVal = toIntegral(EnumTraits<T>::max);
                if constexpr (minVal >= 0 && maxVal >= minVal)
                    width = std::max<unsigned>(1, std::bit_width(static_cast<uint64_t>(maxVal)));
            }
        }
        return width;
    } else if constexpr (std::is_pointer_v<T>)
        return OS_CONSTANT(EFFECTIVE_ADDRESS_WIDTH);
    else {
        static_assert(std::is_floating_point_v<T>, "hashMix requires integral, enum, floating-point, or pointer types");
        static_assert(sizeof(T) <= sizeof(uint64_t), "hashMix arguments must fit in 64 bits");
        return sizeof(T) * CHAR_BIT;
    }
}

template<typename T>
ALWAYS_INLINE uint64_t hashMixBits(T value)
{
    if constexpr (std::same_as<T, bool>)
        return value;
    else if constexpr (std::is_enum_v<T>)
        return hashMixBits(std::to_underlying(value));
    else if constexpr (std::is_integral_v<T>)
        return unsignedCast(value);
    else if constexpr (std::is_pointer_v<T>)
        return std::bit_cast<uintptr_t>(value);
    else
        return std::bit_cast<typename SizedUnsignedTrait<sizeof(T)>::Type>(value);
}

struct HashMixPlacement {
    size_t lane;
    unsigned shift;
};

template<size_t N>
struct HashMixPlan {
    size_t laneCount { 0 };
    std::array<HashMixPlacement, N> placements { };
};

template<size_t N>
constexpr HashMixPlan<N> computeHashMixPlan(std::array<unsigned, N> bitWidths)
{
    HashMixPlan<N> plan;
    std::array<unsigned, N> laneUsed { };
    for (size_t i = 0; i < N; ++i) {
        unsigned width = bitWidths[i];
        size_t targetLane = plan.laneCount;
        for (size_t lane = 0; lane < plan.laneCount; ++lane) {
            if (laneUsed[lane] + width <= 64) {
                targetLane = lane;
                break;
            }
        }
        if (targetLane == plan.laneCount)
            ++plan.laneCount;
        plan.placements[i] = { targetLane, laneUsed[targetLane] };
        laneUsed[targetLane] += width;
    }
    return plan;
}

} // namespace WTF::Detail

namespace WTF {
    // integer hash function

    // rapidhash "mum" mixer.
    // Keep in sync with AssemblyHelpers::rapidHashMix64 and FTL rapidHashMix64 code as we need to use the same hash function.
    inline unsigned intHash(uint64_t key)
    {
        return static_cast<unsigned>(Detail::rapidHashMix64(key ^ Detail::intHashSecret1, key ^ Detail::intHashSecret2));
    }

    inline unsigned intHash(uint32_t key)
    {
        return intHash(static_cast<uint64_t>(key));
    }

    inline unsigned intHash(uint8_t key8)
    {
        return intHash(static_cast<uint32_t>(key8));
    }

    inline unsigned intHash(uint16_t key16)
    {
        return intHash(static_cast<uint32_t>(key16));
    }

    // Pack narrow arguments into 64-bit lanes at compile time so multiple small
    // fields (ints, bools, enums) share a single 128-bit rapidhash multiply rather
    // than mixing each field separately, while preserving distinct bit positions
    // (avoiding swapped/adjacent field collisions). Always finalize with intHash()
    // so odd trailing lanes are mixed and single-varying even lanes get quadratic
    // rather than linear mixing.
    template<typename... Types>
        requires (sizeof...(Types) > 0)
    inline unsigned hashMix(Types... args)
    {
        constexpr auto plan = Detail::computeHashMixPlan(std::array<unsigned, sizeof...(Types)> { Detail::hashMixBitWidth<Types>()... });
        static_assert(plan.laneCount > 0);
        std::array<uint64_t, plan.laneCount> lanes { };
        ([&]<size_t... I>(std::index_sequence<I...>) ALWAYS_INLINE_LAMBDA {
            ((lanes[plan.placements[I].lane] ^= Detail::hashMixBits(args) << plan.placements[I].shift), ...);
        })(std::make_index_sequence<sizeof...(Types)> { });

        uint64_t acc = lanes[0];
        size_t i = 1;
        for (; i + 1 < plan.laneCount; i += 2)
            acc = Detail::rapidHashMix64(acc ^ Detail::intHashSecret1, lanes[i] ^ Detail::intHashSecret2) ^ lanes[i + 1];
        if (i < plan.laneCount)
            acc = Detail::rapidHashMix64(acc ^ Detail::intHashSecret1, lanes[i] ^ Detail::intHashSecret2);
        return intHash(acc);
    }

    template<typename T> struct IntHash {
        static unsigned hash(T key) { return intHash(static_cast<typename SizedUnsignedTrait<sizeof(T)>::Type>(key)); }
        static bool equal(T a, T b) { return a == b; }
        static constexpr bool safeToCompareToEmptyOrDeleted = true;
    };

    template<typename T> struct FloatHash {
        typedef typename SizedUnsignedTrait<sizeof(T)>::Type Bits;
        static unsigned hash(T key)
        {
            return intHash(std::bit_cast<Bits>(key));
        }
        static bool equal(T a, T b)
        {
            return std::bit_cast<Bits>(a) == std::bit_cast<Bits>(b);
        }
        static constexpr bool safeToCompareToEmptyOrDeleted = true;
    };

    // pointer identity hash function

    template<typename T, bool isSmartPointer> 
    struct PtrHashBase;

    template <typename T>
    struct PtrHashBase<T, false /* isSmartPtr */> {
        typedef T PtrType; 

        static unsigned hash(PtrType key) { return IntHash<uintptr_t>::hash(reinterpret_cast<uintptr_t>(key)); }
        static bool equal(PtrType a, PtrType b) { return a == b; }
        static constexpr bool safeToCompareToEmptyOrDeleted = true;
    };

    template <typename T>
    struct PtrHashBase<T, true /* isSmartPtr */> {
        typedef typename GetPtrHelper<T>::PtrType PtrType;
        typedef typename GetPtrHelper<T>::UnderlyingType UnderlyingType;

        static unsigned hash(std::add_const_t<UnderlyingType>* key) { return IntHash<uintptr_t>::hash(reinterpret_cast<uintptr_t>(key)); }
        static bool equal(std::add_const_t<UnderlyingType>* a, std::add_const_t<UnderlyingType>* b) { return a == b; }
        static constexpr bool safeToCompareToEmptyOrDeleted = true;

        static unsigned hash(const T& key) requires(!std::is_convertible_v<const T&, std::add_const_t<UnderlyingType>*>) { return hash(getPtr(key)); }
        static bool equal(const T& a, const T& b) requires(!std::is_convertible_v<const T&, std::add_const_t<UnderlyingType>*>) { return getPtr(a) == getPtr(b); }
        static bool equal(std::add_const_t<UnderlyingType>* a, const T& b) requires(!std::is_convertible_v<const T&, std::add_const_t<UnderlyingType>*>) { return a == getPtr(b); }
        static bool equal(const T& a, std::add_const_t<UnderlyingType>* b) requires(!std::is_convertible_v<const T&, std::add_const_t<UnderlyingType>*>) { return getPtr(a) == b; }
    };

    template<typename T> struct PtrHash : PtrHashBase<T, IsSmartPtr<T>::value> {
    };

    template<typename P> struct PtrHash<Ref<P>> : PtrHashBase<Ref<P>, IsSmartPtr<Ref<P>>::value> {
        static constexpr bool safeToCompareToEmptyOrDeleted = false;
    };

    // default hash function for each type

    template<typename T> struct DefaultHash;

    template<typename T, typename U> struct PairHash {
        static unsigned hash(const std::pair<T, U>& p)
        {
            return hashMix(DefaultHash<T>::hash(p.first), DefaultHash<U>::hash(p.second));
        }
        static bool equal(const std::pair<T, U>& a, const std::pair<T, U>& b)
        {
            return DefaultHash<T>::equal(a.first, b.first) && DefaultHash<U>::equal(a.second, b.second);
        }
        static constexpr bool safeToCompareToEmptyOrDeleted = DefaultHash<T>::safeToCompareToEmptyOrDeleted && DefaultHash<U>::safeToCompareToEmptyOrDeleted;
    };

    template<typename T, typename U> struct IntPairHash {
        static unsigned hash(const std::pair<T, U>& p) { return hashMix(p.first, p.second); }
        static bool equal(const std::pair<T, U>& a, const std::pair<T, U>& b) { return PairHash<T, U>::equal(a, b); }
        static constexpr bool safeToCompareToEmptyOrDeleted = PairHash<T, U>::safeToCompareToEmptyOrDeleted;
    };

    template<typename... Types>
    struct TupleHash {
        static unsigned hash(const std::tuple<Types...>& t)
        {
            if constexpr (sizeof...(Types) == 1)
                return DefaultHash<std::tuple_element_t<0, std::tuple<Types...>>>::hash(std::get<0>(t));
            else {
                return std::apply([](const Types&... elements) {
                    return hashMix(DefaultHash<Types>::hash(elements)...);
                }, t);
            }
        }

        template<size_t I = 0>
            requires (I < sizeof...(Types) - 1)
        static bool equal(const std::tuple<Types...>& a, const std::tuple<Types...>& b)
        {
            using IthTupleElementType = typename std::tuple_element<I, typename std::tuple<Types...>>::type;
            return DefaultHash<IthTupleElementType>::equal(std::get<I>(a), std::get<I>(b)) && equal<I + 1>(a, b);
        }

        template<size_t I = 0>
            requires (I == sizeof...(Types) - 1)
        static bool equal(const std::tuple<Types...>& a, const std::tuple<Types...>& b)
        {
            using IthTupleElementType = typename std::tuple_element<I, typename std::tuple<Types...>>::type;
            return DefaultHash<IthTupleElementType>::equal(std::get<I>(a), std::get<I>(b));
        }

        static constexpr bool safeToCompareToEmptyOrDeleted = (DefaultHash<Types>::safeToCompareToEmptyOrDeleted && ...);
    };

    // make IntHash the default hash function for many integer types

    template<> struct DefaultHash<bool> : IntHash<uint8_t> { };
    template<> struct DefaultHash<uint8_t> : IntHash<uint8_t> { };
    template<> struct DefaultHash<short> : IntHash<unsigned> { };
    template<> struct DefaultHash<unsigned short> : IntHash<unsigned> { };
    template<> struct DefaultHash<int> : IntHash<unsigned> { };
    template<> struct DefaultHash<unsigned> : IntHash<unsigned> { };
    template<> struct DefaultHash<long> : IntHash<unsigned long> { };
    template<> struct DefaultHash<unsigned long> : IntHash<unsigned long> { };
    template<> struct DefaultHash<long long> : IntHash<unsigned long long> { };
    template<> struct DefaultHash<unsigned long long> : IntHash<unsigned long long> { };

#if defined(_NATIVE_WCHAR_T_DEFINED)
    template<> struct DefaultHash<wchar_t> : IntHash<wchar_t> { };
#endif

    template<> struct DefaultHash<float> : FloatHash<float> { };
    template<> struct DefaultHash<double> : FloatHash<double> { };

    // make PtrHash the default hash function for pointer types that don't specialize

    template<typename P> struct DefaultHash<P*> : PtrHash<P*> { };
    template<typename P, typename Q, typename R> struct DefaultHash<RefPtr<P, Q, R>> : PtrHash<RefPtr<P, Q, R>> { };
    template<typename P> struct DefaultHash<Ref<P>> : PtrHash<Ref<P>> { };

    template<typename P, typename Deleter> struct DefaultHash<std::unique_ptr<P, Deleter>> : PtrHash<std::unique_ptr<P, Deleter>> { };

#ifdef __OBJC__
    template<> struct DefaultHash<__unsafe_unretained id> : PtrHash<__unsafe_unretained id> { };
#endif

    // make IntPairHash the default hash function for pairs of (at most) 32-bit integers.

    template<> struct DefaultHash<std::pair<short, short>> : IntPairHash<short, short> { };
    template<> struct DefaultHash<std::pair<short, unsigned short>> : IntPairHash<short, unsigned short> { };
    template<> struct DefaultHash<std::pair<short, int>> : IntPairHash<short, int> { };
    template<> struct DefaultHash<std::pair<short, unsigned>> : IntPairHash<short, unsigned> { };
    template<> struct DefaultHash<std::pair<unsigned short, short>> : IntPairHash<unsigned short, short> { };
    template<> struct DefaultHash<std::pair<unsigned short, unsigned short>> : IntPairHash<unsigned short, unsigned short> { };
    template<> struct DefaultHash<std::pair<unsigned short, int>> : IntPairHash<unsigned short, int> { };
    template<> struct DefaultHash<std::pair<unsigned short, unsigned>> : IntPairHash<unsigned short, unsigned> { };
    template<> struct DefaultHash<std::pair<int, short>> : IntPairHash<int, short> { };
    template<> struct DefaultHash<std::pair<int, unsigned short>> : IntPairHash<int, unsigned short> { };
    template<> struct DefaultHash<std::pair<int, int>> : IntPairHash<int, int> { };
    template<> struct DefaultHash<std::pair<int, unsigned>> : IntPairHash<int, unsigned> { };
    template<> struct DefaultHash<std::pair<unsigned, short>> : IntPairHash<unsigned, short> { };
    template<> struct DefaultHash<std::pair<unsigned, unsigned short>> : IntPairHash<unsigned, unsigned short> { };
    template<> struct DefaultHash<std::pair<unsigned, int>> : IntPairHash<unsigned, int> { };
    template<> struct DefaultHash<std::pair<unsigned, unsigned>> : IntPairHash<unsigned, unsigned> { };

    // make PairHash the default hash function for pairs of arbitrary values.

    template<typename T, typename U> struct DefaultHash<std::pair<T, U>> : PairHash<T, U> { };
    template<typename... Types> struct DefaultHash<std::tuple<Types...>> : TupleHash<Types...> { };

    template<typename T> constexpr bool isSafeToCompareToHashTableEmptyOrDeletedValue() {
        if constexpr (requires { T::safeToCompareToHashTableEmptyOrDeletedValue; }) {
            static_assert(std::same_as<decltype(T::safeToCompareToHashTableEmptyOrDeletedValue), const bool>);
            return T::safeToCompareToHashTableEmptyOrDeletedValue;
        } else
            return false;
    }

    // Default hash for any type with a hash() member function and an equality operator.
    template<typename T> concept HashableWithMemberFunction = requires(const T& t) {
        requires std::equality_comparable<T>;
        { t.hash() } -> std::same_as<unsigned>;
    };
    template<HashableWithMemberFunction T> struct MemberBasedHash {
        static unsigned hash(const T& key) { return key.hash(); }
        static bool equal(const T& a, const T& b) { return a == b; }
        static constexpr bool safeToCompareToEmptyOrDeleted = isSafeToCompareToHashTableEmptyOrDeletedValue<T>();
    };
    template<HashableWithMemberFunction T> struct DefaultHash<T> : MemberBasedHash<T> { };

} // namespace WTF

using WTF::DefaultHash;
using WTF::IntHash;
using WTF::PtrHash;
using WTF::hashMix;
using WTF::intHash;
