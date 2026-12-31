/*
 * Copyright (C) 2010-2023 Apple Inc. All rights reserved.
 * Copyright (C) 2024 Samuel Weinig <sam@webkit.org>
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

#include <wtf/Borrow.h>
#include <wtf/CheckedArithmetic.h>
#include <wtf/StdLibExtras.h>
#include <wtf/text/AtomString.h>
#include <wtf/text/StringBuilder.h>
#include <wtf/text/StringConcatenateNumbers.h>
#include <wtf/text/StringView.h>

namespace WTF {

template<typename StringTypeAdapter> constexpr bool makeStringSlowPathRequiredForAdapter = requires(const StringTypeAdapter& adapter) {
    { adapter.writeUsing(std::declval<StringBuilder&>) } -> std::same_as<void>;
};
template<typename... StringTypeAdapters> constexpr bool makeStringSlowPathRequired = (... || makeStringSlowPathRequiredForAdapter<StringTypeAdapters>);

template<typename... StringTypeAdapters>
RefPtr<StringImpl> tryMakeStringImplFromAdaptersInternal(unsigned length, bool areAllAdapters8Bit, StringTypeAdapters... adapters)
{
    ASSERT(length <= String::MaxLength);
    if (areAllAdapters8Bit) {
        std::span<Latin1Character> buffer;
        RefPtr result = StringImpl::tryCreateUninitialized(length, buffer);
        if (!result)
            return nullptr;

        if (buffer.data())
            stringTypeAdapterAccumulator(buffer, adapters...);

        return result;
    }

    std::span<char16_t> buffer;
    RefPtr result = StringImpl::tryCreateUninitialized(length, buffer);
    if (!result)
        return nullptr;

    if (buffer.data())
        stringTypeAdapterAccumulator(buffer, adapters...);

    return result;
}

template<typename... StringTypeAdapters>
RefPtr<StringImpl> tryMakeStringImplFromAdapters(StringTypeAdapters&&... adapters)
{
    static_assert(String::MaxLength == std::numeric_limits<int32_t>::max());

    if constexpr (makeStringSlowPathRequired<StringTypeAdapters...>) {
        StringBuilder builder;
        builder.appendFromAdapters(std::forward<StringTypeAdapters>(adapters)...);
        return builder.releaseStringImpl();
    } else {
        CheckedInt32 sum;
        if constexpr (sizeof...(adapters) >= 2)
            sum = checkedSum<int32_t>(adapters.length()...);
        else
            sum = std::get<0>(std::tie(adapters...)).length();

        if (sum.hasOverflowed())
            return nullptr;

        bool areAllAdapters8Bit = are8Bit(adapters...);
        return tryMakeStringImplFromAdaptersInternal(sum, areAllAdapters8Bit, adapters...);
    }
}

template<typename... StringTypeAdapters>
String tryMakeStringFromAdapters(StringTypeAdapters&&... adapters)
{
    return tryMakeStringImplFromAdapters(std::forward<StringTypeAdapters>(adapters)...);
}

template<StringTypeAdaptable... StringTypes>
String tryMakeString(const StringTypes& ...strings)
{
    return tryMakeStringFromAdapters(StringTypeAdapter<StringTypes>(strings)...);
}

template<StringTypeAdaptable... StringTypes>
String makeString(StringTypes... strings)
{
    auto result = tryMakeString(strings...);
    if (!result)
        CRASH();
    return result;
}

// Like tryMakeString() and makeString(), for code that holds strings as RefPtr<StringImpl>.
template<StringTypeAdaptable... StringTypes>
RefPtr<StringImpl> tryMakeStringImpl(const StringTypes& ...strings)
{
    return tryMakeStringImplFromAdapters(StringTypeAdapter<StringTypes>(strings)...);
}

template<StringTypeAdaptable... StringTypes>
RefPtr<StringImpl> makeStringImpl(StringTypes... strings)
{
    auto result = tryMakeStringImpl(strings...);
    if (!result)
        CRASH();
    return result;
}

template<typename... StringTypeAdapters>
std::expected<UTF8CString, UTF8ConversionError> tryMakeUTF8CStringFromAdapters(ConversionMode mode, const StringTypeAdapters&... adapters)
{
    static_assert(String::MaxLength == std::numeric_limits<int32_t>::max());

    if constexpr (makeStringSlowPathRequired<StringTypeAdapters...>) {
        StringBuilder builder;
        builder.appendFromAdapters(adapters...);
        if (builder.hasOverflowed())
            return makeUnexpected(UTF8ConversionError::OutOfMemory);
        return tryMakeUTF8CStringWithConversionMode(mode, StringView { builder });
    } else {
        auto sum = checkedSum<int32_t>(adapters.length()...);
        if (sum.hasOverflowed())
            return makeUnexpected(UTF8ConversionError::OutOfMemory);

        size_t length = sum.value();
        if (are8Bit(adapters...)) {
            // ASCII is the same in Latin-1 and UTF-8, so it can be written directly into the result.
            std::span<char8_t> buffer;
            auto result = UTF8CString::newUninitialized(length, buffer);
            auto characters = byteCast<Latin1Character>(buffer);
            stringTypeAdapterAccumulator(characters, adapters...);
            if (charactersAreAllASCII(std::span<const Latin1Character> { characters }))
                return result;
            return tryMakeUTF8CString(std::span<const Latin1Character> { characters });
        }

        if (!isValidCapacityForVector<char16_t>(length))
            return makeUnexpected(UTF8ConversionError::OutOfMemory);

        // Concatenate before converting to UTF-8. One argument can end with the first half of a surrogate pair and the next
        // can start with the second half. Converted separately, each half would become a replacement character.
        Vector<char16_t, 256> characters(length);
        stringTypeAdapterAccumulator(borrow(characters)->mutableSpan(), adapters...);
        return tryMakeUTF8CStringWithConversionMode(mode, StringView { borrow(characters)->span() });
    }
}

// Equivalent to makeUTF8CStringWithConversionMode(mode, makeString(...)), without creating the intermediate String.
template<StringTypeAdaptable First, StringTypeAdaptable Second, StringTypeAdaptable... Rest>
std::expected<UTF8CString, UTF8ConversionError> tryMakeUTF8CStringWithConversionMode(ConversionMode mode, const First& first, const Second& second, const Rest&... rest)
{
    return tryMakeUTF8CStringFromAdapters(mode, StringTypeAdapter<First>(first), StringTypeAdapter<Second>(second), StringTypeAdapter<Rest>(rest)...);
}

template<StringTypeAdaptable First, StringTypeAdaptable Second, StringTypeAdaptable... Rest>
UTF8CString makeUTF8CStringWithConversionMode(ConversionMode mode, First first, Second second, Rest... rest)
{
    auto result = tryMakeUTF8CStringWithConversionMode(mode, first, second, rest...);
    RELEASE_ASSERT(result);
    return WTF::move(*result);
}

template<StringTypeAdaptable First, StringTypeAdaptable Second, StringTypeAdaptable... Rest>
std::expected<UTF8CString, UTF8ConversionError> tryMakeUTF8CString(const First& first, const Second& second, const Rest&... rest)
{
    return tryMakeUTF8CStringWithConversionMode(ConversionMode::Lenient, first, second, rest...);
}

template<StringTypeAdaptable First, StringTypeAdaptable Second, StringTypeAdaptable... Rest>
UTF8CString makeUTF8CString(First first, Second second, Rest... rest)
{
    auto result = tryMakeUTF8CString(first, second, rest...);
    RELEASE_ASSERT(result);
    return WTF::move(*result);
}

template<typename... StringTypeAdapters>
AtomString tryMakeAtomStringFromAdapters(StringTypeAdapters ...adapters)
{
    static_assert(String::MaxLength == std::numeric_limits<int32_t>::max());

    if constexpr (makeStringSlowPathRequired<StringTypeAdapters...>) {
        StringBuilder builder;
        builder.appendFromAdapters(adapters...);
        return builder.toAtomString();
    } else {
        CheckedInt32 sum;
        if constexpr (sizeof...(adapters) >= 2)
            sum = checkedSum<int32_t>(adapters.length()...);
        else
            sum = std::get<0>(std::tie(adapters...)).length();

        if (sum.hasOverflowed())
            return AtomString();

        unsigned length = sum;
        ASSERT(length <= String::MaxLength);

        bool areAllAdapters8Bit = are8Bit(adapters...);
        constexpr size_t maxLengthToUseStackVariable = 64;
        if (length < maxLengthToUseStackVariable) {
            if (areAllAdapters8Bit) {
                std::array<Latin1Character, maxLengthToUseStackVariable> buffer;
                stringTypeAdapterAccumulator(std::span<Latin1Character> { buffer }, adapters...);
                return std::span<const Latin1Character> { buffer }.first(length);
            }
            std::array<char16_t, maxLengthToUseStackVariable> buffer;
            stringTypeAdapterAccumulator(std::span<char16_t> { buffer }, adapters...);
            return std::span<const char16_t> { buffer }.first(length);
        }
        return tryMakeStringImplFromAdaptersInternal(length, areAllAdapters8Bit, adapters...).get();
    }
}

template<StringTypeAdaptable... StringTypes>
AtomString tryMakeAtomString(StringTypes... strings)
{
    return tryMakeAtomStringFromAdapters(StringTypeAdapter<StringTypes>(strings)...);
}

template<StringTypeAdaptable... StringTypes>
AtomString makeAtomString(StringTypes... strings)
{
    auto result = tryMakeAtomString(strings...);
    if (result.isNull())
        CRASH();
    return result;
}

[[nodiscard]] inline String makeStringByInserting(StringView originalString, StringView stringToInsert, unsigned position)
{
    return makeString(originalString.left(position), stringToInsert, originalString.substring(position));
}

// Helper functor useful in generic contexts where both makeString() and StringBuilder are being used.
struct SerializeUsingMakeString {
    using Result = String;
    template<typename... T> String operator()(T&&... args)
    {
        return makeString(std::forward<T>(args)...);
    }
};

} // namespace WTF

using WTF::makeAtomString;
using WTF::makeString;
using WTF::makeStringByInserting;
using WTF::makeStringImpl;
using WTF::makeUTF8CString;
using WTF::makeUTF8CStringWithConversionMode;
using WTF::tryMakeAtomString;
using WTF::tryMakeString;
using WTF::tryMakeStringImpl;
using WTF::tryMakeUTF8CString;
using WTF::tryMakeUTF8CStringWithConversionMode;
using WTF::SerializeUsingMakeString;
