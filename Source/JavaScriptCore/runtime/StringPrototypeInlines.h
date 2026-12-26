/*
 * Copyright (C) 2019-2024, 2026 Apple, Inc. All rights reserved.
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

#include "CachedCallInlines.h"
#include "ExceptionHelpers.h"
#include "JSCellButterfly.h"
#include "ObjectConstructor.h"
#include "ParseInt.h"
#include "StringPrototype.h"
#include "StringReplaceCacheInlines.h"
#include "RegExpGlobalData.h"
#include "RegExpGlobalDataInlines.h"
#include "RegExpObject.h"
#include <wtf/ASCIICType.h>
#include <wtf/Range.h>
#include <wtf/SIMDHelpers.h>
#include <wtf/text/MakeString.h>
#include <wtf/text/StringSearch.h>

WTF_ALLOW_UNSAFE_BUFFER_USAGE_BEGIN

namespace JSC {

inline Structure* StringPrototype::createStructure(VM& vm, JSGlobalObject* globalObject, JSValue prototype)
{
    return Structure::create(vm, globalObject, prototype, TypeInfo(DerivedStringObjectType, StructureFlags), info());
}

ALWAYS_INLINE std::tuple<int32_t, int32_t> extractSliceOffsets(int32_t length, int32_t startValue, std::optional<int32_t> endValue)
{
    int32_t from;
    if (startValue < 0)
        from = std::max<int32_t>(length + startValue, 0);
    else
        from = std::min<int32_t>(startValue, length);

    int32_t end = endValue.value_or(length);
    int32_t to;
    if (end < 0)
        to = std::max<int32_t>(length + end, 0);
    else
        to = std::min<int32_t>(end, length);

    if (from >= to)
        return { 0, 0 };
    return { from, to };
}

enum class TrimKind : uint8_t {
    TrimStart = 1,
    TrimEnd = 2,
    TrimBoth = TrimStart | TrimEnd
};

template<TrimKind trimKind>
ALWAYS_INLINE std::tuple<unsigned, unsigned> extractTrimOffsets(StringView view)
{
    unsigned left = 0;
    unsigned right = view.length();
    auto scan = [&](auto characters) ALWAYS_INLINE_LAMBDA {
        if constexpr (static_cast<uint8_t>(trimKind) & static_cast<uint8_t>(TrimKind::TrimStart)) {
            while (left < right && isStrWhiteSpace(characters[left]))
                left++;
        }
        if constexpr (static_cast<uint8_t>(trimKind) & static_cast<uint8_t>(TrimKind::TrimEnd)) {
            while (right > left && isStrWhiteSpace(characters[right - 1]))
                right--;
        }
    };
    if (view.is8Bit())
        scan(view.span8());
    else
        scan(view.span16());
    return { left, right };
}

template<TrimKind trimKind>
ALWAYS_INLINE JSString* stringTrim(JSGlobalObject* globalObject, JSString* string)
{
    VM& vm = globalObject->vm();
    auto scope = DECLARE_THROW_SCOPE(vm);

    auto view = string->view(globalObject);
    RETURN_IF_EXCEPTION(scope, nullptr);

    auto [left, right] = extractTrimOffsets<trimKind>(view);

    if (!left && right == view->length())
        return string;
    RELEASE_AND_RETURN(scope, jsSubstring(globalObject, vm, string, left, right - left));
}

enum class CaseConversionMode : uint8_t {
    Upper,
    Lower,
};

template<CaseConversionMode mode>
ALWAYS_INLINE std::optional<uint32_t> findCaseConversionFailingIndex(StringView view, uint32_t startIndex = 0)
{
    auto scan = [&](auto characters) ALWAYS_INLINE_LAMBDA -> std::optional<uint32_t> {
        for (size_t i = std::min<size_t>(startIndex, characters.size()); i < characters.size(); ++i) {
            auto character = characters[i];
            if constexpr (mode == CaseConversionMode::Lower) {
                if (!isASCII(character) || isASCIIUpper(character)) [[unlikely]]
                    return static_cast<uint32_t>(i);
            } else {
                if (!isASCII(character) || isASCIILower(character)) [[unlikely]]
                    return static_cast<uint32_t>(i);
            }
        }
        return std::nullopt;
    };
    return view.is8Bit() ? scan(view.span8()) : scan(view.span16());
}

template<CaseConversionMode mode>
ALWAYS_INLINE JSString* convertCaseStartingAtFailingIndex(VM& vm, JSString* string, const GCOwnedDataScope<const RefPtr<StringImpl>&>& inputString, uint32_t failingIndex)
{
    if (!length(inputString))
        return vm.smallStrings.emptyString();

    RefPtr<StringImpl> converted = [&] {
        if constexpr (mode == CaseConversionMode::Lower)
            return is8Bit(inputString) ? convertToLowercaseWithoutLocaleStartingAtFailingIndex8Bit(inputString, failingIndex) : convertToLowercaseWithoutLocaleStartingAtFailingIndex16Bit(inputString, failingIndex);
        else
            return is8Bit(inputString) ? convertToUppercaseWithoutLocaleStartingAtFailingIndex8Bit(inputString, failingIndex) : convertToUppercaseWithoutLocaleStartingAtFailingIndex16Bit(inputString, failingIndex);
    }();
    if (converted.get() == inputString->get())
        return string;
    return jsString(vm, WTF::move(converted));
}

template<CaseConversionMode mode>
ALWAYS_INLINE JSString* stringConvertCaseStartingAtFailingIndex(JSGlobalObject* globalObject, JSString* string, uint32_t failingIndex)
{
    VM& vm = globalObject->vm();
    auto scope = DECLARE_THROW_SCOPE(vm);

    if (string->isRope()) {
        if (string->isSubstring()) {
            auto view = string->view(globalObject);
            RETURN_IF_EXCEPTION(scope, nullptr);
            auto newFailingIndex = findCaseConversionFailingIndex<mode>(view, failingIndex);
            if (!newFailingIndex)
                return string;
            failingIndex = *newFailingIndex;
        } else {
            auto inputString = string->value(globalObject);
            RETURN_IF_EXCEPTION(scope, nullptr);
            if (!length(inputString))
                return vm.smallStrings.emptyString();
            RefPtr<StringImpl> converted = mode == CaseConversionMode::Lower
                ? convertToLowercaseWithoutLocale(inputString)
                : convertToUppercaseWithoutLocale(inputString);
            if (converted.get() == inputString->get())
                return string;
            return jsString(vm, WTF::move(converted));
        }
    }

    auto inputString = string->value(globalObject);
    RETURN_IF_EXCEPTION(scope, nullptr);
    return convertCaseStartingAtFailingIndex<mode>(vm, string, inputString, failingIndex);
}

template<CaseConversionMode mode>
ALWAYS_INLINE JSString* stringConvertCase(JSGlobalObject* globalObject, JSString* string)
{
    VM& vm = globalObject->vm();
    auto scope = DECLARE_THROW_SCOPE(vm);

    if (string->isSubstring()) {
        std::optional<uint32_t> failingIndex;
        {
            auto view = string->view(globalObject);
            RETURN_IF_EXCEPTION(scope, nullptr);
            failingIndex = findCaseConversionFailingIndex<mode>(view);
        }
        if (!failingIndex)
            return string;

        auto inputString = string->value(globalObject);
        RETURN_IF_EXCEPTION(scope, nullptr);
        return convertCaseStartingAtFailingIndex<mode>(vm, string, inputString, *failingIndex);
    }

    auto inputString = string->value(globalObject);
    RETURN_IF_EXCEPTION(scope, nullptr);

    RefPtr<StringImpl> converted = mode == CaseConversionMode::Lower
        ? convertToLowercaseWithoutLocale(inputString)
        : convertToUppercaseWithoutLocale(inputString);
    if (converted.get() == inputString->get())
        return string;

    return jsString(vm, WTF::move(converted));
}

template<typename T> concept Arithmetic = std::is_arithmetic_v<T>;

template<Arithmetic NumberType>
ALWAYS_INLINE JSString* stringSlice(JSGlobalObject* globalObject, VM& vm, JSString* string, int32_t length, NumberType start, std::optional<NumberType> endValue)
{
    if constexpr (std::is_same_v<NumberType, int32_t>) {
        auto [from, to] = extractSliceOffsets(length, start, endValue);
        return jsSubstring(globalObject, vm, string, from, to - from);
    } else {
        NumberType from = start < 0 ? length + start : start;
        NumberType end = endValue.value_or(length);
        NumberType to = end < 0 ? length + end : end;
        if (to > from && to > 0 && from < length) {
            if (from < 0)
                from = 0;
            if (to > length)
                to = length;
            return jsSubstring(globalObject, vm, string, static_cast<unsigned>(from), static_cast<unsigned>(to) - static_cast<unsigned>(from));
        }
        return jsEmptyString(vm);
    }
}

ALWAYS_INLINE std::tuple<int32_t, int32_t> extractSubstringOffsets(int32_t length, int32_t startValue, std::optional<int32_t> endValue)
{
    int32_t start = std::clamp(startValue, 0, length);
    int32_t end = std::clamp(endValue.value_or(length), 0, length);

    ASSERT(start >= 0);
    ASSERT(end >= 0);
    if (start > end)
        std::swap(start, end);
    return { start, end };
}

ALWAYS_INLINE std::tuple<int32_t, int32_t> extractSubstrOffsets(int32_t length, int32_t startValue, std::optional<int32_t> lengthValue)
{
    int32_t from;
    if (startValue < 0)
        from = std::max<int32_t>(length + startValue, 0);
    else
        from = std::min<int32_t>(startValue, length);

    int32_t span = lengthValue.value_or(length - from);
    if (span <= 0)
        return { 0, 0 };
    return { from, std::min<int32_t>(span, length - from) };
}

ALWAYS_INLINE JSString* stringSubstring(JSGlobalObject* globalObject, JSString* string, int32_t startValue, std::optional<int32_t> endValue)
{
    int length = string->length();
    RELEASE_ASSERT(length >= 0);

    auto [start, end] = extractSubstringOffsets(length, startValue, endValue);

    return jsSubstring(globalObject, string, start, end - start);
}

ALWAYS_INLINE JSString* jsSpliceSubstringsWithSeparators(JSGlobalObject* globalObject, JSString* sourceVal, StringView source, const Range<int32_t>* substringRanges, int rangeCount, const RefPtr<StringImpl>* separators, int separatorCount)
{
    VM& vm = getVM(globalObject);
    auto scope = DECLARE_THROW_SCOPE(vm);

    if (rangeCount == 1 && separatorCount == 0) {
        int sourceSize = source.length();
        int position = substringRanges[0].begin();
        int length = substringRanges[0].distance();
        if (position <= 0 && length >= sourceSize)
            return sourceVal;
        auto resolved = sourceVal->value(globalObject);
        RETURN_IF_EXCEPTION(scope, nullptr);
        // We could call String::substringSharingImpl(), but this would result in redundant checks.
        RELEASE_AND_RETURN(scope, jsString(vm, StringImpl::createSubstringSharingImpl(*resolved->get(), std::max(0, position), std::min(sourceSize, length))));
    }

    if (rangeCount == 2 && separatorCount == 1) {
        // Only profitable when jsString() below would create a rope. For shorter results, jsString()
        // flattens via tryMakeString anyway, so the substrings and the extra copy are pure overhead
        // compared to the generic single-allocation path below.
        CheckedInt32 length = substringRanges[0].distance();
        length += substringRanges[1].distance();
        length += WTF::length(separators[0]);
        if (!length.hasOverflowed()) [[likely]] {
            if (shouldMakeRope(length.value(), /* newFiberCount */ 3)) {
                auto resolved = sourceVal->value(globalObject);
                RETURN_IF_EXCEPTION(scope, nullptr);
                RefPtr<StringImpl> leftPart(StringImpl::createSubstringSharingImpl(*resolved->get(), substringRanges[0].begin(), substringRanges[0].distance()));
                RefPtr<StringImpl> rightPart(StringImpl::createSubstringSharingImpl(*resolved->get(), substringRanges[1].begin(), substringRanges[1].distance()));
                RELEASE_AND_RETURN(scope, jsString(globalObject, leftPart, protect(separators[0]), rightPart));
            }
        }
    }

    CheckedInt32 totalLength = 0;
    bool allSeparators8Bit = true;
    for (int i = 0; i < rangeCount; i++)
        totalLength += substringRanges[i].distance();
    for (int i = 0; i < separatorCount; i++) {
        totalLength += WTF::length(separators[i]);
        if (WTF::length(separators[i]) && !is8Bit(separators[i]))
            allSeparators8Bit = false;
    }
    if (totalLength.hasOverflowed()) {
        throwOutOfMemoryError(globalObject, scope);
        return nullptr;
    }

    if (!totalLength)
        return jsEmptyString(vm);

    if (source.is8Bit() && allSeparators8Bit) {
        std::span<Latin1Character> buffer;
        auto impl = StringImpl::tryCreateUninitialized(totalLength, buffer);
        if (!impl) {
            throwOutOfMemoryError(globalObject, scope);
            return nullptr;
        }

        int maxCount = std::max(rangeCount, separatorCount);
        Checked<int, AssertNoOverflow> bufferPos = 0;
        for (int i = 0; i < maxCount; i++) {
            if (i < rangeCount) {
                auto substring = StringView { source }.substring(substringRanges[i].begin(), substringRanges[i].distance());
                substring.getCharacters8(buffer.subspan(bufferPos.value()));
                bufferPos += substring.length();
            }
            if (i < separatorCount) {
                StringView separator = separators[i];
                separator.getCharacters8(buffer.subspan(bufferPos.value()));
                bufferPos += separator.length();
            }
        }

        RELEASE_AND_RETURN(scope, jsString(vm, impl.releaseNonNull()));
    }

    std::span<char16_t> buffer;
    auto impl = StringImpl::tryCreateUninitialized(totalLength, buffer);
    if (!impl) {
        throwOutOfMemoryError(globalObject, scope);
        return nullptr;
    }

    int maxCount = std::max(rangeCount, separatorCount);
    Checked<int, AssertNoOverflow> bufferPos = 0;
    for (int i = 0; i < maxCount; i++) {
        if (i < rangeCount) {
            auto substring = StringView { source }.substring(substringRanges[i].begin(), substringRanges[i].distance());
            substring.getCharacters(buffer.subspan(bufferPos.value()));
            bufferPos += substring.length();
        }
        if (i < separatorCount) {
            StringView separator = separators[i];
            separator.getCharacters(buffer.subspan(bufferPos.value()));
            bufferPos += separator.length();
        }
    }

    RELEASE_AND_RETURN(scope, jsString(vm, impl.releaseNonNull()));
}

ALWAYS_INLINE JSString* jsSpliceSubstringsWithSeparator(JSGlobalObject* globalObject, JSString* sourceVal, StringView source, const Range<int32_t>* substringRanges, int rangeCount, JSString* separatorVal, StringImpl* separator, int separatorCount)
{
    VM& vm = getVM(globalObject);
    auto scope = DECLARE_THROW_SCOPE(vm);

    if (rangeCount == 1 && separatorCount == 0) {
        int sourceSize = source.length();
        int position = substringRanges[0].begin();
        int length = substringRanges[0].distance();
        if (position <= 0 && length >= sourceSize)
            return sourceVal;
        auto resolved = sourceVal->value(globalObject);
        RETURN_IF_EXCEPTION(scope, nullptr);
        // We could call String::substringSharingImpl(), but this would result in redundant checks.
        RELEASE_AND_RETURN(scope, jsString(vm, StringImpl::createSubstringSharingImpl(*resolved->get(), std::max(0, position), std::min(sourceSize, length))));
    }

    if (rangeCount == 2 && separatorCount == 1) {
        // Only profitable when jsString() below would create a rope. For shorter results, jsString()
        // flattens via tryMakeString anyway, so the substrings and the extra copy are pure overhead
        // compared to the generic single-allocation path below.
        CheckedInt32 length = substringRanges[0].distance();
        length += substringRanges[1].distance();
        length += WTF::length(separator);
        if (!length.hasOverflowed()) [[likely]] {
            if (separatorVal) {
                if (shouldMakeRope(length.value(), /* newFiberCount */ 2)) {
                    auto resolved = sourceVal->value(globalObject);
                    RETURN_IF_EXCEPTION(scope, nullptr);
                    JSString* leftPart = jsString(vm, StringImpl::createSubstringSharingImpl(*resolved->get(), substringRanges[0].begin(), substringRanges[0].distance()));
                    JSString* rightPart = jsString(vm, StringImpl::createSubstringSharingImpl(*resolved->get(), substringRanges[1].begin(), substringRanges[1].distance()));
                    RELEASE_AND_RETURN(scope, jsString(globalObject, leftPart, separatorVal, rightPart));
                }
            } else if (shouldMakeRope(length.value(), /* newFiberCount */ 3)) {
                auto resolved = sourceVal->value(globalObject);
                RETURN_IF_EXCEPTION(scope, nullptr);
                RefPtr<StringImpl> leftPart(StringImpl::createSubstringSharingImpl(*resolved->get(), substringRanges[0].begin(), substringRanges[0].distance()));
                RefPtr<StringImpl> rightPart(StringImpl::createSubstringSharingImpl(*resolved->get(), substringRanges[1].begin(), substringRanges[1].distance()));
                RELEASE_AND_RETURN(scope, jsString(globalObject, leftPart, separator, rightPart));
            }
        }
    }

    CheckedInt32 totalLength = 0;
    bool allSeparators8Bit = !WTF::length(separator) || is8Bit(separator);
    for (int i = 0; i < rangeCount; i++)
        totalLength += substringRanges[i].distance();
    totalLength += CheckedInt32(separatorCount) * WTF::length(separator);
    if (totalLength.hasOverflowed()) {
        throwOutOfMemoryError(globalObject, scope);
        return nullptr;
    }

    if (!totalLength)
        return jsEmptyString(vm);

    if (source.is8Bit() && allSeparators8Bit) {
        std::span<Latin1Character> buffer;
        auto impl = StringImpl::tryCreateUninitialized(totalLength, buffer);
        if (!impl) {
            throwOutOfMemoryError(globalObject, scope);
            return nullptr;
        }

        int maxCount = std::max(rangeCount, separatorCount);
        Checked<int, AssertNoOverflow> bufferPos = 0;
        for (int i = 0; i < maxCount; i++) {
            if (i < rangeCount) {
                auto substring = StringView { source }.substring(substringRanges[i].begin(), substringRanges[i].distance());
                substring.getCharacters8(buffer.subspan(bufferPos.value()));
                bufferPos += substring.length();
            }
            if (i < separatorCount) {
                StringView { separator }.getCharacters8(buffer.subspan(bufferPos.value()));
                bufferPos += WTF::length(separator);
            }
        }

        RELEASE_AND_RETURN(scope, jsString(vm, impl.releaseNonNull()));
    }

    std::span<char16_t> buffer;
    auto impl = StringImpl::tryCreateUninitialized(totalLength, buffer);
    if (!impl) {
        throwOutOfMemoryError(globalObject, scope);
        return nullptr;
    }

    int maxCount = std::max(rangeCount, separatorCount);
    Checked<int, AssertNoOverflow> bufferPos = 0;
    for (int i = 0; i < maxCount; i++) {
        if (i < rangeCount) {
            auto substring = StringView { source }.substring(substringRanges[i].begin(), substringRanges[i].distance());
            substring.getCharacters(buffer.subspan(bufferPos.value()));
            bufferPos += substring.length();
        }
        if (i < separatorCount) {
            StringView { separator }.getCharacters(buffer.subspan(bufferPos.value()));
            bufferPos += WTF::length(separator);
        }
    }

    RELEASE_AND_RETURN(scope, jsString(vm, impl.releaseNonNull()));
}

enum class StringReplaceSubstitutions : bool { No, Yes };
template<StringReplaceSubstitutions substitutions>
ALWAYS_INLINE RefPtr<StringImpl> tryMakeReplacedString(StringImpl* string, StringImpl* replacement, size_t matchStart, size_t matchEnd)
{
    if constexpr (substitutions == StringReplaceSubstitutions::Yes) {
        size_t dollarPos = find(replacement, '$');
        if (dollarPos != WTF::notFound) {
            StringBuilder builder(OverflowPolicy::RecordOverflow);
            int ovector[2] = { static_cast<int>(matchStart), static_cast<int>(matchEnd) };
            substituteBackreferencesSlow(builder, replacement, string, ovector, nullptr, dollarPos);
            if (builder.hasOverflowed()) [[unlikely]]
                return { };
            if (auto result = tryMakeString(StringView(string).substring(0, matchStart), StringView { builder }, StringView(string).substring(matchEnd, length(string) - matchEnd)); !result.isNull()) [[likely]]
                return result.releaseImpl();
        }
    }
    return tryMakeString(StringView(string).substring(0, matchStart), replacement, StringView(string).substring(matchEnd, length(string) - matchEnd)).releaseImpl();
}

enum class StringReplaceUseTable : bool { No, Yes };
template<StringReplaceSubstitutions substitutions, StringReplaceUseTable useTable, typename TableType>
ALWAYS_INLINE JSString* stringReplaceStringString(JSGlobalObject* globalObject, JSString* stringCell, StringImpl* string, StringImpl* search, JSString* replacementCell, StringImpl* replacement, const TableType* table)
{
    VM& vm = globalObject->vm();
    auto scope = DECLARE_THROW_SCOPE(vm);

    size_t matchStart;
    if constexpr (useTable == StringReplaceUseTable::Yes)
        matchStart = table->find(string, search);
    else {
        UNUSED_PARAM(table);
        matchStart = StringView(string).find(vm.adaptiveStringSearcherTables(), StringView(search));
    }
    if (matchStart == notFound)
        return stringCell;

    size_t searchLength = length(search);
    size_t matchEnd = matchStart + searchLength;

    bool noSubstitutions = substitutions == StringReplaceSubstitutions::No;
    if constexpr (substitutions == StringReplaceSubstitutions::Yes)
        noSubstitutions = find(replacement, '$') == WTF::notFound;

    if (noSubstitutions) {
        std::array<JSString*, 3> strings { };
        size_t count = 0;
        if (matchStart) {
            strings[count++] = jsSubstring(globalObject, vm, stringCell, 0, matchStart);
            RETURN_IF_EXCEPTION(scope, nullptr);
        }

        if (!isEmpty(replacement))
            strings[count++] = replacementCell;

        unsigned suffixLength = length(string) - matchEnd;
        if (suffixLength) {
            strings[count++] = jsSubstring(globalObject, vm, stringCell, matchEnd, suffixLength);
            RETURN_IF_EXCEPTION(scope, nullptr);
        }

        switch (count) {
        case 0:
            return jsEmptyString(vm);
        case 1:
            return strings[0];
        case 2:
            RELEASE_AND_RETURN(scope, jsString(globalObject, strings[0], strings[1]));
        case 3:
            RELEASE_AND_RETURN(scope, jsString(globalObject, strings[0], strings[1], strings[2]));
        default:
            RELEASE_ASSERT_NOT_REACHED();
            return nullptr;
        }
    }

    auto result = tryMakeReplacedString<StringReplaceSubstitutions::Yes>(string, replacement, matchStart, matchEnd);
    if (!result) [[unlikely]] {
        throwOutOfMemoryError(globalObject, scope);
        return nullptr;
    }

    return jsString(vm, WTF::move(result));
}

template<StringReplaceSubstitutions substitutions, StringReplaceUseTable useTable, typename TableType>
ALWAYS_INLINE JSString* stringReplaceAllStringString(JSGlobalObject* globalObject, JSString* stringCell, StringImpl* string, StringImpl* search, StringImpl* replacement, const TableType* table)
{
    VM& vm = globalObject->vm();
    auto scope = DECLARE_THROW_SCOPE(vm);

    Vector<size_t, 16> matchStarts;
    size_t searchLength = length(search);

    size_t matchStart = 0;
    while (true) {
        if constexpr (useTable == StringReplaceUseTable::Yes)
            matchStart = table->find(StringView(string).substring(matchStart), search);
        else
            matchStart = StringView(string).find(vm.adaptiveStringSearcherTables(), StringView(search), matchStart);

        if (matchStart == notFound)
            break;

        matchStarts.append(matchStart);
        matchStart += searchLength;
        if (isEmpty(search))
            ++matchStart;
    }

    if (matchStarts.isEmpty())
        return stringCell;

    auto resultLength = CheckedSize { length(string) + matchStarts.size() * (length(replacement) - searchLength) };

    StringBuilder resultBuilder(OverflowPolicy::RecordOverflow);
    resultBuilder.reserveCapacity(resultLength);

    size_t lastMatchEnd = 0;
    for (auto start : matchStarts) {
        resultBuilder.append(StringView(string).substring(lastMatchEnd, start - lastMatchEnd));
        if constexpr (substitutions == StringReplaceSubstitutions::Yes) {
            int ovector[2] = { static_cast<int>(start), static_cast<int>(start + searchLength) };
            substituteBackreferences(resultBuilder, replacement, string, ovector, nullptr);
        } else
            resultBuilder.append(replacement);
        lastMatchEnd = start + searchLength;
    }
    resultBuilder.append(StringView(string).substring(lastMatchEnd));

    if (resultBuilder.hasOverflowed()) [[unlikely]] {
        throwOutOfMemoryError(globalObject, scope);
        return nullptr;
    }

    return jsString(vm, WTF::move(resultBuilder).toString().releaseImpl());
}

enum class StringReplaceMode : bool { Single, Global };
template <StringReplaceMode mode>
inline JSString* replaceUsingStringSearch(VM& vm, JSGlobalObject* globalObject, JSString* jsString, StringImpl* string, StringImpl* searchString, JSValue replaceValue)
{
    auto scope = DECLARE_THROW_SCOPE(vm);

    CallData callData;
    JSString* replacementCell = nullptr;
    if (replaceValue.isString())
        replacementCell = asString(replaceValue);
    else {
        callData = JSC::getCallDataInline(replaceValue);
        if (callData.type == CallData::Type::None) {
            replacementCell = replaceValue.toString(globalObject);
            RETURN_IF_EXCEPTION(scope, nullptr);
        }
    }

    if (replacementCell) {
        auto replaceString = replacementCell->value(globalObject);
        RETURN_IF_EXCEPTION(scope, nullptr);
        if constexpr (mode == StringReplaceMode::Single)
            RELEASE_AND_RETURN(scope, (stringReplaceStringString<StringReplaceSubstitutions::Yes, StringReplaceUseTable::No, BoyerMooreHorspoolTable<uint8_t>>(globalObject, jsString, string, searchString, replacementCell, replaceString->get(), nullptr)));
        else {
            ASSERT(mode == StringReplaceMode::Global);
            RELEASE_AND_RETURN(scope, (stringReplaceAllStringString<StringReplaceSubstitutions::Yes, StringReplaceUseTable::No, BoyerMooreHorspoolTable<uint8_t>>(globalObject, jsString, string, searchString, replaceString->get(), nullptr)));
        }
    }

    ASSERT(callData.type != CallData::Type::None);
    size_t matchStart = StringView(string).find(vm.adaptiveStringSearcherTables(), StringView(searchString));
    if (matchStart == notFound)
        return jsString;

    std::optional<CachedCall> cachedCall;
    if (callData.type == CallData::Type::JS) {
        cachedCall.emplace(globalObject, uncheckedDowncast<JSFunction>(replaceValue), 3);
        RETURN_IF_EXCEPTION(scope, nullptr);
    }

    size_t endOfLastMatch = 0;
    size_t searchStringLength = length(searchString);
    Vector<Range<int32_t>, 16> sourceRanges;
    Vector<RefPtr<StringImpl>, 16> replacements;
    do {
        JSValue replacement;
        if (cachedCall) {
            auto* substring = jsSubstring(globalObject, vm, jsString, matchStart, searchStringLength);
            RETURN_IF_EXCEPTION(scope, nullptr);
            replacement = cachedCall->callWithArguments(globalObject, jsUndefined(), substring, jsNumber(matchStart), jsString);
            RETURN_IF_EXCEPTION(scope, nullptr);
        } else {
            auto* substring = jsSubstring(globalObject, vm, jsString, matchStart, searchString->length());
            RETURN_IF_EXCEPTION(scope, nullptr);
            auto args = WTF::toArray<EncodedJSValue>({
                JSValue::encode(substring),
                JSValue::encode(jsNumber(matchStart)),
                JSValue::encode(jsString),
            });
            replacement = call(globalObject, replaceValue, callData, jsUndefined(), ArgList { args.data(), args.size() });
            RETURN_IF_EXCEPTION(scope, nullptr);
        }
        RefPtr<StringImpl> replaceString = replacement.toWTFString(globalObject);
        RETURN_IF_EXCEPTION(scope, nullptr);

        if (!sourceRanges.tryConstructAndAppend(endOfLastMatch, matchStart)) [[unlikely]] {
            throwOutOfMemoryError(globalObject, scope);
            return nullptr;
        }

        size_t matchEnd = matchStart + searchStringLength;
        replacements.append(WTF::move(replaceString));

        endOfLastMatch = matchEnd;
        if constexpr (mode == StringReplaceMode::Single)
            break;
        matchStart = StringView(string).find(vm.adaptiveStringSearcherTables(), StringView(searchString), !searchStringLength ? endOfLastMatch + 1 : endOfLastMatch);
    } while (matchStart != notFound);

    if (!sourceRanges.tryConstructAndAppend(endOfLastMatch, length(string))) [[unlikely]] {
        throwOutOfMemoryError(globalObject, scope);
        return nullptr;
    }
    RELEASE_AND_RETURN(scope, jsSpliceSubstringsWithSeparators(globalObject, jsString, string, sourceRanges.span().data(), sourceRanges.size(), replacements.span().data(), replacements.size()));
}

enum class DollarCheck : uint8_t { Yes, No };
template<DollarCheck check = DollarCheck::Yes>
inline JSString* tryReplaceOneCharUsingString(JSGlobalObject* globalObject, JSString* string, JSString* search, JSString* replacement)
{
    VM& vm = globalObject->vm();
    auto scope = DECLARE_THROW_SCOPE(vm);

    // FIXME: Substring should be supported. However, substring of substring is not allowed at the moment.
    if (!string->isNonSubstringRope() || string->length() < JSString::minLengthForRopeWalk)
        return nullptr;

    RETURN_IF_EXCEPTION(scope, nullptr);
    auto searchString = search->value(globalObject);
    if (length(searchString) != 1)
        RELEASE_AND_RETURN(scope, nullptr);

    auto replaceString = replacement->value(globalObject);
    RETURN_IF_EXCEPTION(scope, nullptr);
    if constexpr (check == DollarCheck::Yes) {
        if (find(replaceString, '$') != notFound)
            RELEASE_AND_RETURN(scope, nullptr);
    }

    RELEASE_AND_RETURN(scope, string->tryReplaceOneChar(globalObject, searchString[0], replacement));
}

static ALWAYS_INLINE JSString* jsSpliceSubstrings(JSGlobalObject* globalObject, JSString* sourceVal, StringView source, std::span<const Range<int32_t>> substringRanges)
{
    VM& vm = globalObject->vm();
    auto scope = DECLARE_THROW_SCOPE(vm);

    if (substringRanges.size() == 1) {
        int sourceSize = source.length();
        int position = substringRanges.front().begin();
        int length = substringRanges.front().distance();
        if (position <= 0 && length >= sourceSize)
            return sourceVal;
        auto resolved = sourceVal->value(globalObject);
        RETURN_IF_EXCEPTION(scope, nullptr);
        // We could call String::substringSharingImpl(), but this would result in redundant checks.
        RELEASE_AND_RETURN(scope, jsString(vm, StringImpl::createSubstringSharingImpl(*resolved->get(), std::max(0, position), std::min(sourceSize, length))));
    }

    // We know that the sum of substringRanges lengths cannot exceed length of
    // source because the substringRanges were computed from the source string
    // in removeAllUsingRegExpSearch(). Hence, totalLength cannot exceed
    // String::MaxLength, and therefore, cannot overflow.
    Checked<int, AssertNoOverflow> totalLength = 0;
    for (auto& range : substringRanges)
        totalLength += range.distance();
    ASSERT(totalLength <= static_cast<int>(StringImpl::MaxLength));

    if (!totalLength)
        return jsEmptyString(vm);

    if (source.is8Bit()) {
        std::span<Latin1Character> buffer;
        auto sourceData = source.span8();
        auto impl = StringImpl::tryCreateUninitialized(totalLength, buffer);
        if (!impl) {
            throwOutOfMemoryError(globalObject, scope);
            return nullptr;
        }

        Checked<size_t, AssertNoOverflow> bufferPos = 0;
        for (auto range : substringRanges) {
            size_t srcLen = range.distance();
            StringImpl::copyCharacters(buffer.subspan(bufferPos.value()), sourceData.subspan(range.begin(), srcLen));
            bufferPos += srcLen;
        }

        RELEASE_AND_RETURN(scope, jsString(vm, impl.releaseNonNull()));
    }

    std::span<char16_t> buffer;
    auto sourceData = source.span16();

    auto impl = StringImpl::tryCreateUninitialized(totalLength, buffer);
    if (!impl) {
        throwOutOfMemoryError(globalObject, scope);
        return nullptr;
    }

    Checked<size_t, AssertNoOverflow> bufferPos = 0;
    for (auto& range : substringRanges) {
        size_t srcLen = range.distance();
        StringImpl::copyCharacters(buffer.subspan(bufferPos.value()), sourceData.subspan(range.begin(), srcLen));
        bufferPos += srcLen;
    }

    RELEASE_AND_RETURN(scope, jsString(vm, impl.releaseNonNull()));
}

#define OUT_OF_MEMORY(exec__, scope__) \
    do { \
        throwOutOfMemoryError(exec__, scope__); \
        return nullptr; \
    } while (false)

// Reports every non-overlapping occurrence of a pattern of two or more characters in one SIMD pass, so an
// occurrence costs no new search. Returns notFound when done or when onMatch returns false, otherwise the index
// from which a general searcher has to continue because false candidates are too dense for this scan.
template<typename OnMatch>
static ALWAYS_INLINE size_t forEachLatin1Occurrence(std::span<const Latin1Character> input, std::span<const Latin1Character> pattern, const OnMatch& onMatch)
{
    size_t patternLength = pattern.size();
    ASSERT(patternLength >= 2);
    if (input.size() < patternLength)
        return notFound;
    size_t maxIndex = input.size() - patternLength;
    const auto* subject = std::bit_cast<const uint8_t*>(input.data());
    const auto* needle = std::bit_cast<const uint8_t*>(pattern.data());
    uint8_t first = needle[0];
    uint8_t last = needle[patternLength - 1];

    constexpr size_t stride = SIMD::stride<uint8_t>;
    constexpr unsigned bitsPerLane = SIMD::bitsPerLaneInMask<uint8_t>;
    auto firstVector = SIMD::splat(first);
    auto lastVector = SIMD::splat(last);
    auto candidatesAt = [&](size_t index) ALWAYS_INLINE_LAMBDA {
        return SIMD::bitAnd2(SIMD::equal(SIMD::load(subject + index), firstVector), SIMD::equal(SIMD::load(subject + index + patternLength - 1), lastVector));
    };
    auto middleMatches = [&](size_t index) ALWAYS_INLINE_LAMBDA {
        for (size_t j = 1; j < patternLength - 1; ++j) {
            if (subject[index + j] != needle[j])
                return false;
        }
        return true;
    };

    // Verifying a false candidate costs up to patternLength comparisons. Once more of them follow the last occurrence
    // than one AdaptiveStringSearcher search accepts, hand it the rest so it can switch to Boyer-Moore-Horspool.
    unsigned failuresSinceLastOccurrence = 0;
    // Candidates below this index overlap an occurrence already reported.
    size_t nextIndex = 0;
    size_t resumeIndex = notFound;
    enum class Visit : uint8_t { Continue, Stop, Bailout };
    auto visit = [&](size_t blockStart, auto candidates) ALWAYS_INLINE_LAMBDA {
        uint64_t mask = SIMD::laneMask(candidates);
        while (mask) {
            size_t offset = std::countr_zero(mask) / bitsPerLane;
            size_t clearedBits = (offset + 1) * bitsPerLane;
            mask = clearedBits >= 64 ? 0 : mask & (~0ULL << clearedBits);
            size_t position = blockStart + offset;
            if (position < nextIndex)
                continue;
            if (middleMatches(position)) {
                if (!onMatch(position))
                    return Visit::Stop;
                nextIndex = position + patternLength;
                failuresSinceLastOccurrence = 0;
                continue;
            }
            if (++failuresSinceLastOccurrence > WTF::AdaptiveStringSearcherBase::initialSearchFailureThreshold) {
                resumeIndex = position + 1;
                return Visit::Bailout;
            }
        }
        return Visit::Continue;
    };

    size_t i = 0;
    while (i + 4 * stride <= maxIndex + 1) {
        auto candidates0 = candidatesAt(i);
        auto candidates1 = candidatesAt(i + stride);
        auto candidates2 = candidatesAt(i + 2 * stride);
        auto candidates3 = candidatesAt(i + 3 * stride);
        if (!SIMD::isNonZero(SIMD::bitOr(candidates0, candidates1, candidates2, candidates3))) {
            i += 4 * stride;
            continue;
        }
        for (auto [blockStart, candidates] : { std::pair { i, candidates0 }, std::pair { i + stride, candidates1 }, std::pair { i + 2 * stride, candidates2 }, std::pair { i + 3 * stride, candidates3 } }) {
            switch (visit(blockStart, candidates)) {
            case Visit::Continue:
                break;
            case Visit::Stop:
                return notFound;
            case Visit::Bailout:
                return resumeIndex;
            }
        }
        i = std::max(i + 4 * stride, nextIndex);
    }
    while (i + stride <= maxIndex + 1) {
        switch (visit(i, candidatesAt(i))) {
        case Visit::Continue:
            break;
        case Visit::Stop:
            return notFound;
        case Visit::Bailout:
            return resumeIndex;
        }
        i = std::max(i + stride, nextIndex);
    }
    i = std::max(i, nextIndex);
    while (i <= maxIndex) {
        if (subject[i] == first && subject[i + patternLength - 1] == last && middleMatches(i)) {
            if (!onMatch(i))
                return notFound;
            i += patternLength;
            continue;
        }
        ++i;
    }
    return notFound;
}

// Records the last match the generic global loop would: the empty match at the end for \s*, and the
// trailing (or else the leading) run for \s+, which leaves the RegExp statics untouched when nothing matches.
static NEVER_INLINE JSString* removeLeadingOrTrailingSpaces(VM& vm, JSGlobalObject* globalObject, JSString* string, StringView source, RegExp* regExp)
{
    unsigned sourceLen = source.length();
    auto [left, right] = extractTrimOffsets<TrimKind::TrimBoth>(source);
    bool nothingToRemove = !left && right == sourceLen;

    MatchResult lastMatch { sourceLen, sourceLen };
    if (regExp->specificPattern() == Yarr::SpecificPattern::LeadingOrTrailingSpacesPlus) {
        if (nothingToRemove)
            return string;
        lastMatch = right < sourceLen ? MatchResult { right, sourceLen } : MatchResult { 0, left };
    }
    globalObject->regExpGlobalData().resetResultFromCache(globalObject, regExp, string, lastMatch, { });
    if (nothingToRemove)
        return string;
    return jsSubstringOfResolved(vm, string, left, right - left);
}

static ALWAYS_INLINE JSString* removeAllUsingRegExpSearch(VM& vm, JSGlobalObject* globalObject, JSString* string, StringView source, RegExp* regExp)
{
    auto scope = DECLARE_THROW_SCOPE(vm);
    SuperSamplerScope superSamplerScope(false);

    size_t lastIndex = 0;
    unsigned startPosition = 0;
    Vector<Range<int32_t>, 64> sourceRanges;
    unsigned sourceLen = source.length();

    auto genericMatches = [&](VM& vm, auto input, auto pattern) ALWAYS_INLINE_LAMBDA -> size_t {
        ASSERT(!pattern.empty());
        unsigned startIndex = 0;
        if (pattern.size() == 1) {
            size_t lastFound = notFound;
            auto patternCharacter = pattern[0];
            size_t found;
            while ((found = WTF::find(input, patternCharacter, startIndex)) != notFound) {
                if (startIndex < found) {
                    if (!sourceRanges.tryConstructAndAppend(startIndex, found)) [[unlikely]] {
                        throwOutOfMemoryError(globalObject, scope);
                        return notFound;
                    }
                }
                lastFound = found;
                startIndex = found + 1;
            }
            if (lastFound == notFound)
                return lastFound;

            if (startIndex < sourceLen) {
                if (!sourceRanges.tryConstructAndAppend(startIndex, sourceLen)) [[unlikely]] {
                    throwOutOfMemoryError(globalObject, scope);
                    return notFound;
                }
            }
            return lastFound;
        }

        size_t lastFound = notFound;
        auto appendRangeBefore = [&](size_t found) ALWAYS_INLINE_LAMBDA -> bool {
            if (startIndex < found) {
                if (!sourceRanges.tryConstructAndAppend(startIndex, found)) [[unlikely]] {
                    throwOutOfMemoryError(globalObject, scope);
                    return false;
                }
            }
            startIndex = found + pattern.size();
            lastFound = found;
            return true;
        };

        size_t searchIndex = 0;
        if constexpr (std::is_same_v<typename decltype(input)::value_type, Latin1Character> && std::is_same_v<typename decltype(pattern)::value_type, Latin1Character>) {
            searchIndex = forEachLatin1Occurrence(input, pattern, appendRangeBefore);
            RETURN_IF_EXCEPTION(scope, notFound);
        }

        if (searchIndex != notFound) {
            AdaptiveStringSearcher<typename decltype(pattern)::value_type, typename decltype(input)::value_type> search(vm.adaptiveStringSearcherTables(), pattern);
            for (size_t found = search.search(input, static_cast<int>(searchIndex)); found != notFound; found = search.search(input, startIndex)) {
                if (!appendRangeBefore(found)) [[unlikely]]
                    return notFound;
            }
        }

        if (lastFound == notFound)
            return notFound;

        if (startIndex < sourceLen) {
            if (!sourceRanges.tryConstructAndAppend(startIndex, sourceLen)) [[unlikely]] {
                throwOutOfMemoryError(globalObject, scope);
                return notFound;
            }
        }
        return lastFound;
    };

    auto specificPattern = regExp->specificPattern();
    if (specificPattern == Yarr::SpecificPattern::LeadingOrTrailingSpacesStar || specificPattern == Yarr::SpecificPattern::LeadingOrTrailingSpacesPlus)
        RELEASE_AND_RETURN(scope, removeLeadingOrTrailingSpaces(vm, globalObject, string, source, regExp));

    if (regExp->hasValidAtom()) {
        RefPtr pattern = regExp->atom();
        ASSERT(!isEmpty(pattern));
        size_t lastIndex = 0;
        if (is8Bit(pattern)) {
            if (source.is8Bit())
                lastIndex = genericMatches(vm, source.span8(), span8(pattern));
            else
                lastIndex = genericMatches(vm, source.span16(), span8(pattern));
        } else {
            if (source.is8Bit())
                lastIndex = genericMatches(vm, source.span8(), span16(pattern));
            else
                lastIndex = genericMatches(vm, source.span16(), span16(pattern));
        }
        RETURN_IF_EXCEPTION(scope, nullptr);
        if (lastIndex == notFound)
            return string;

        // Record the last matching.
        globalObject->regExpGlobalData().recordMatch(vm, globalObject, regExp, string, MatchResult { static_cast<unsigned>(lastIndex), static_cast<unsigned>(lastIndex + length(pattern)) }, /* oneCharacterMatch */ false);
        RELEASE_AND_RETURN(scope, jsSpliceSubstrings(globalObject, string, source, sourceRanges.span()));
    }

    while (true) {
        MatchResult result = globalObject->regExpGlobalData().performMatch(globalObject, regExp, string, source, startPosition);
        RETURN_IF_EXCEPTION(scope, nullptr);
        if (!result)
            break;

        if (lastIndex < result.start) {
            if (!sourceRanges.tryConstructAndAppend(lastIndex, result.start)) [[unlikely]]
                OUT_OF_MEMORY(globalObject, scope);
        }
        lastIndex = result.end;
        startPosition = lastIndex;

        // special case of empty match
        if (result.empty()) {
            startPosition++;
            if (startPosition > sourceLen)
                break;
        }
    }

    if (!lastIndex)
        return string;

    if (static_cast<unsigned>(lastIndex) < sourceLen) {
        if (!sourceRanges.tryConstructAndAppend(lastIndex, sourceLen)) [[unlikely]]
            OUT_OF_MEMORY(globalObject, scope);
    }
    RELEASE_AND_RETURN(scope, jsSpliceSubstrings(globalObject, string, source, sourceRanges.span()));
}

ALWAYS_INLINE JSCellButterfly* addToRegExpSearchCache(VM& vm, JSGlobalObject* globalObject, JSString* string, StringImpl* source, RegExp* regExp)
{
    auto scope = DECLARE_THROW_SCOPE(vm);

    if (auto* entry = vm.stringReplaceCache.get(source, regExp)) {
        auto lastMatch = entry->m_lastMatch;
        auto matchResult = entry->m_matchResult;
        globalObject->regExpGlobalData().resetResultFromCache(globalObject, regExp, string, matchResult, lastMatch.span());
        RELEASE_AND_RETURN(scope, entry->m_result);
    }

    size_t lastIndex = 0;
    unsigned startPosition = 0;
    MarkedArgumentBuffer results;
    while (true) {
        int* ovector;
        MatchResult result = globalObject->regExpGlobalData().performMatch(globalObject, regExp, string, source, startPosition, &ovector);
        RETURN_IF_EXCEPTION(scope, nullptr);
        if (!result)
            break;

        for (unsigned i = 0; i < regExp->numSubpatterns() + 1; ++i) {
            int matchStart = ovector[i * 2];
            int matchEnd = ovector[i * 2 + 1];

            JSValue patternValue;

            if (matchStart < 0 || matchEnd < matchStart)
                patternValue = jsUndefined();
            else {
                patternValue = jsSubstringOfResolved(vm, string, matchStart, matchEnd - matchStart);
                RETURN_IF_EXCEPTION(scope, { });
            }

            results.append(patternValue);
        }

        results.append(jsNumber(result.start));

        lastIndex = result.end;
        startPosition = lastIndex;

        // special case of empty match
        if (result.empty()) {
            startPosition++;
            if (startPosition > length(source))
                break;
            if (regExp->eitherUnicode() && U16_IS_LEAD(codeUnitAt(source, startPosition - 1)) && U16_IS_TRAIL(codeUnitAt(source, startPosition))) {
                startPosition++;
                if (startPosition > length(source))
                    break;
            }
        }
    }

    // Nothing matches.
    if (results.isEmpty())
        RELEASE_AND_RETURN(scope, nullptr);
    else if (results.hasOverflowed()) [[unlikely]] {
        throwOutOfMemoryError(globalObject, scope);
        return nullptr;
    }

    JSCellButterfly* result = JSCellButterfly::tryCreateFromArgList(vm, results);
    if (!result) [[unlikely]] {
        throwOutOfMemoryError(globalObject, scope);
        return nullptr;
    }

    vm.stringReplaceCache.set(source, regExp, result, globalObject->regExpGlobalData().matchResult(), regExp->ovectorSpan());
    RELEASE_AND_RETURN(scope, result);
}

static ALWAYS_INLINE JSString* replaceAllWithCacheUsingRegExpSearchThreeArguments(VM& vm, JSGlobalObject* globalObject, JSString* string, StringImpl* source, RegExp* regExp, JSFunction* replaceFunction, JSCellButterfly* result)
{
    auto scope = DECLARE_THROW_SCOPE(vm);

    unsigned sourceLen = WTF::length(source);
    unsigned cachedCount = regExp->numSubpatterns() + 2;

    // regExp->numSubpatterns() + 1 for pattern args, + 2 for match start and string
    unsigned length = result->length();
    unsigned items = length / cachedCount;

    MarkedArgumentBuffer replacements;
    replacements.fill(vm, items, [](JSValue*) { });
    if (replacements.hasOverflowed()) [[unlikely]] {
        throwOutOfMemoryError(globalObject, scope);
        return nullptr;
    }

    CachedCall cachedCall(globalObject, replaceFunction, 3);
    RETURN_IF_EXCEPTION(scope, nullptr);

    ASSERT(!regExp->numSubpatterns());
    ASSERT(cachedCount == 2);
    uint64_t totalLength = 0;
    bool replacementsAre8Bit = true;
    {
        size_t lastIndex = 0;
        size_t index = 0;
        for (auto& slot : replacements) {
            JSString* matchedString = asString(result->get(index * 2));
            JSValue startOffset = result->get(index * 2 + 1);

            int32_t start = startOffset.asInt32();
            int32_t end = start + matchedString->length();

            JSValue jsResult = cachedCall.callWithArguments(globalObject, jsUndefined(), matchedString, startOffset, string);
            RETURN_IF_EXCEPTION_WITH_TRAPS_DEFERRED(scope, nullptr);

            auto jsString = jsResult.toString(globalObject);
            RETURN_IF_EXCEPTION_WITH_TRAPS_DEFERRED(scope, nullptr);

            auto string = jsString->value(globalObject);
            RETURN_IF_EXCEPTION_WITH_TRAPS_DEFERRED(scope, nullptr);

            replacementsAre8Bit &= is8Bit(string);
            totalLength += WTF::length(string);
            totalLength += (start - lastIndex);
            slot = jsString;

            lastIndex = end;
            ++index;
        }
        if (static_cast<unsigned>(lastIndex) < sourceLen)
            totalLength += (sourceLen - lastIndex);
    }

    StringView sourceView { source };
    if (sourceView.is8Bit() && replacementsAre8Bit) {
        std::span<Latin1Character> buffer;
        auto impl = StringImpl::tryCreateUninitialized(totalLength, buffer);
        if (!impl) [[unlikely]] {
            throwOutOfMemoryError(globalObject, scope);
            return nullptr;
        }

        size_t lastIndex = 0;
        unsigned index = 0;
        size_t bufferPos = 0;
        for (auto& slot : replacements) {
            int32_t length = asString(result->get(index * 2))->length();
            int32_t start = result->get(index * 2 + 1).asInt32();
            int32_t end = start + length;

            auto substring = sourceView.substring(lastIndex, start - lastIndex);
            substring.getCharacters8(buffer.subspan(bufferPos));
            bufferPos += substring.length();

            auto replacement = asString(slot)->value(globalObject);
            StringView { replacement }.getCharacters(buffer.subspan(bufferPos));
            bufferPos += WTF::length(replacement);

            ++index;
            lastIndex = end;
        }
        if (static_cast<unsigned>(lastIndex) < sourceLen) {
            auto substring = sourceView.substring(lastIndex, sourceLen - lastIndex);
            substring.getCharacters8(buffer.subspan(bufferPos));
        }

        ASSERT(lastIndex <= sourceLen && (bufferPos + (sourceLen - lastIndex)) == totalLength);
        RELEASE_AND_RETURN(scope, jsString(vm, impl.releaseNonNull()));
    }

    std::span<char16_t> buffer;
    auto impl = StringImpl::tryCreateUninitialized(totalLength, buffer);
    if (!impl) [[unlikely]] {
        throwOutOfMemoryError(globalObject, scope);
        return nullptr;
    }

    size_t lastIndex = 0;
    unsigned index = 0;
    size_t bufferPos = 0;
    for (auto& slot : replacements) {
        int32_t length = asString(result->get(index * 2))->length();
        int32_t start = result->get(index * 2 + 1).asInt32();
        int32_t end = start + length;

        auto substring = sourceView.substring(lastIndex, start - lastIndex);
        substring.getCharacters(buffer.subspan(bufferPos));
        bufferPos += substring.length();

        auto replacement = asString(slot)->value(globalObject);
        StringView { replacement }.getCharacters(buffer.subspan(bufferPos));
        bufferPos += WTF::length(replacement);

        ++index;
        lastIndex = end;
    }
    if (static_cast<unsigned>(lastIndex) < sourceLen) {
        auto substring = sourceView.substring(lastIndex, sourceLen - lastIndex);
        substring.getCharacters(buffer.subspan(bufferPos));
    }

    ASSERT(lastIndex <= sourceLen && (bufferPos + (sourceLen - lastIndex)) == totalLength);
    RELEASE_AND_RETURN(scope, jsString(vm, impl.releaseNonNull()));
}

static ALWAYS_INLINE JSString* replaceAllWithCacheUsingRegExpSearch(VM& vm, JSGlobalObject* globalObject, JSString* string, StringImpl* source, RegExp* regExp, JSFunction* replaceFunction)
{
    auto scope = DECLARE_THROW_SCOPE(vm);
    SuperSamplerScope superSamplerScope(true);

    ASSERT(!string->isRope()); // This is already resolved.
    ASSERT(WTF::length(source) >= Options::thresholdForStringReplaceCache());
    // Currently not caching results when named captures are specified.
    ASSERT(!regExp->hasNamedCaptures());

    unsigned sourceLen = WTF::length(source);
    unsigned cachedCount = regExp->numSubpatterns() + 2;
    unsigned argCount = cachedCount + 1;

    JSCellButterfly* result = addToRegExpSearchCache(vm, globalObject, string, source, regExp);
    RETURN_IF_EXCEPTION(scope, nullptr);
    if (!result)
        return string;

    if (argCount == 3)
        RELEASE_AND_RETURN(scope, replaceAllWithCacheUsingRegExpSearchThreeArguments(vm, globalObject, string, source, regExp, replaceFunction, result));

    // regExp->numSubpatterns() + 1 for pattern args, + 2 for match start and string
    unsigned length = result->length();
    unsigned items = length / cachedCount;
    Vector<RefPtr<StringImpl>, 16> replacements;

    if (!replacements.tryReserveCapacity(items)) [[unlikely]] {
        throwOutOfMemoryError(globalObject, scope);
        return nullptr;
    }
    replacements.grow(items);

    CachedCall cachedCall(globalObject, replaceFunction, argCount);
    RETURN_IF_EXCEPTION(scope, nullptr);
    if (argCount == 3) {
        ASSERT(!regExp->numSubpatterns());
        ASSERT(cachedCount == 2);
        uint64_t totalLength = 0;
        bool replacementsAre8Bit = true;
        {
            size_t lastIndex = 0;
            size_t index = 0;
            for (auto& slot : replacements) {
                JSString* matchedString = asString(result->get(index * 2));
                JSValue startOffset = result->get(index * 2 + 1);

                int32_t start = startOffset.asInt32();
                int32_t end = start + matchedString->length();

                JSValue jsResult = cachedCall.callWithArguments(globalObject, jsUndefined(), matchedString, startOffset, string);
                RETURN_IF_EXCEPTION_WITH_TRAPS_DEFERRED(scope, nullptr);

                auto string = jsResult.toWTFString(globalObject);
                RETURN_IF_EXCEPTION_WITH_TRAPS_DEFERRED(scope, nullptr);

                replacementsAre8Bit &= is8Bit(string);
                totalLength += WTF::length(string);
                totalLength += (start - lastIndex);
                slot = WTF::move(string);

                lastIndex = end;
                ++index;
            }
            if (static_cast<unsigned>(lastIndex) < sourceLen)
                totalLength += (sourceLen - lastIndex);
        }

        StringView sourceView { source };
        if (sourceView.is8Bit() && replacementsAre8Bit) {
            std::span<Latin1Character> buffer;
            auto impl = StringImpl::tryCreateUninitialized(totalLength, buffer);
            if (!impl) [[unlikely]] {
                throwOutOfMemoryError(globalObject, scope);
                return nullptr;
            }

            size_t lastIndex = 0;
            unsigned index = 0;
            size_t bufferPos = 0;
            for (auto& replacement : replacements) {
                int32_t length = asString(result->get(index * 2))->length();
                int32_t start = result->get(index * 2 + 1).asInt32();
                int32_t end = start + length;

                auto substring = sourceView.substring(lastIndex, start - lastIndex);
                substring.getCharacters8(buffer.subspan(bufferPos));
                bufferPos += substring.length();

                StringView { replacement }.getCharacters8(buffer.subspan(bufferPos));
                bufferPos += WTF::length(replacement);

                ++index;
                lastIndex = end;
            }
            if (static_cast<unsigned>(lastIndex) < sourceLen) {
                auto substring = sourceView.substring(lastIndex, sourceLen - lastIndex);
                substring.getCharacters8(buffer.subspan(bufferPos));
            }

            ASSERT(lastIndex <= sourceLen && (bufferPos + (sourceLen - lastIndex)) == totalLength);
            RELEASE_AND_RETURN(scope, jsString(vm, impl.releaseNonNull()));
        }

        std::span<char16_t> buffer;
        auto impl = StringImpl::tryCreateUninitialized(totalLength, buffer);
        if (!impl) [[unlikely]] {
            throwOutOfMemoryError(globalObject, scope);
            return nullptr;
        }

        size_t lastIndex = 0;
        unsigned index = 0;
        size_t bufferPos = 0;
        for (auto& replacement : replacements) {
            int32_t length = asString(result->get(index * 2))->length();
            int32_t start = result->get(index * 2 + 1).asInt32();
            int32_t end = start + length;

            auto substring = sourceView.substring(lastIndex, start - lastIndex);
            substring.getCharacters(buffer.subspan(bufferPos));
            bufferPos += substring.length();

            StringView { replacement }.getCharacters(buffer.subspan(bufferPos));
            bufferPos += WTF::length(replacement);

            ++index;
            lastIndex = end;
        }
        if (static_cast<unsigned>(lastIndex) < sourceLen) {
            auto substring = sourceView.substring(lastIndex, sourceLen - lastIndex);
            substring.getCharacters(buffer.subspan(bufferPos));
        }

        ASSERT(lastIndex <= sourceLen && (bufferPos + (sourceLen - lastIndex)) == totalLength);
        RELEASE_AND_RETURN(scope, jsString(vm, impl.releaseNonNull()));
    }

    Vector<Range<int32_t>, 16> sourceRanges;
    if (!sourceRanges.tryReserveCapacity(items + 1)) [[unlikely]] {
        throwOutOfMemoryError(globalObject, scope);
        return nullptr;
    }

    size_t lastIndex = 0;
    size_t cursor = 0;
    for (auto& slot : replacements) {
        cachedCall.clearArguments();
        for (unsigned i = 0; i < cachedCount; ++i)
            cachedCall.appendArgument(result->get(cursor + i));
        cachedCall.appendArgument(string);

        int32_t start = result->get(cursor + cachedCount - 1).asInt32();
        int32_t end = start + asString(result->get(cursor))->length();

        sourceRanges.constructAndAppend(lastIndex, start);

        cachedCall.setThis(jsUndefined());
        if (cachedCall.hasOverflowedArguments()) [[unlikely]] {
            throwOutOfMemoryError(globalObject, scope);
            return nullptr;
        }

        JSValue jsResult = cachedCall.call();
        RETURN_IF_EXCEPTION_WITH_TRAPS_DEFERRED(scope, nullptr);

        auto string = jsResult.toWTFString(globalObject);
        RETURN_IF_EXCEPTION_WITH_TRAPS_DEFERRED(scope, nullptr);

        slot = WTF::move(string);

        lastIndex = end;
        cursor += cachedCount;
    }

    if (static_cast<unsigned>(lastIndex) < sourceLen)
        sourceRanges.constructAndAppend(lastIndex, sourceLen);
    RELEASE_AND_RETURN(scope, jsSpliceSubstringsWithSeparators(globalObject, string, source, sourceRanges.span().data(), sourceRanges.size(), replacements.span().data(), replacements.size()));
}

static ALWAYS_INLINE JSString* tryTrimSpaces(VM& vm, JSGlobalObject* globalObject, StringView source, JSString* string, RegExp* regExp)
{
    auto scope = DECLARE_THROW_SCOPE(vm);

    unsigned sourceLen = source.length();
    unsigned left = 0;
    unsigned right = sourceLen;
    switch (regExp->specificPattern()) {
    case Yarr::SpecificPattern::TrailingSpacesPlus: {
        while (right > 0 && isStrWhiteSpace(source[right - 1]))
            right--;

        if (right == sourceLen) {
            // Not found.
            return string;
        }

        if (!right) {
            // Everything is spaces.
            globalObject->regExpGlobalData().resetResultFromCache(globalObject, regExp, string, MatchResult { 0, sourceLen }, { });
            return jsEmptyString(vm);
        }

        globalObject->regExpGlobalData().resetResultFromCache(globalObject, regExp, string, MatchResult { right, sourceLen }, { });
        auto resolved = string->value(globalObject);
        RETURN_IF_EXCEPTION(scope, nullptr);
        return jsString(vm, substringSharingImpl(resolved, 0, right));
    }
    case Yarr::SpecificPattern::LeadingSpacesPlus: {
        while (left < sourceLen && isStrWhiteSpace(source[left]))
            left++;

        if (!left)
            return string;

        if (left == sourceLen) {
            // Everything is spaces.
            globalObject->regExpGlobalData().resetResultFromCache(globalObject, regExp, string, MatchResult { 0, sourceLen }, { });
            return jsEmptyString(vm);
        }

        globalObject->regExpGlobalData().resetResultFromCache(globalObject, regExp, string, MatchResult { 0, left }, { });
        auto resolved = string->value(globalObject);
        RETURN_IF_EXCEPTION(scope, nullptr);
        return jsString(vm, substringSharingImpl(resolved, left, sourceLen));
    }
    case Yarr::SpecificPattern::TrailingSpacesStar:
    case Yarr::SpecificPattern::LeadingSpacesStar:
    case Yarr::SpecificPattern::LeadingOrTrailingSpacesStar:
    case Yarr::SpecificPattern::LeadingOrTrailingSpacesPlus:
    case Yarr::SpecificPattern::Atom:
    case Yarr::SpecificPattern::Newlines:
    case Yarr::SpecificPattern::OptionalCRThenLF:
    case Yarr::SpecificPattern::None:
        break;
    }
    return nullptr;
}

ALWAYS_INLINE JSString* replaceAllWithStringUsingRegExpSearchNoBackreferences(VM& vm, JSGlobalObject* globalObject, JSString* string, StringView source, RegExp* regExp, JSString* replacementVal, StringImpl* replacementString)
{
    auto scope = DECLARE_THROW_SCOPE(vm);

    size_t lastIndex = 0;
    unsigned startPosition = 0;
    unsigned sourceLen = source.length();

    Vector<Range<int32_t>, 16> sourceRanges;
    size_t replacementCount = 0;

    while (1) {
        int* ovector;
        MatchResult result = globalObject->regExpGlobalData().performMatch(globalObject, regExp, string, source, startPosition, &ovector);
        RETURN_IF_EXCEPTION(scope, nullptr);
        if (!result)
            break;

        if (!sourceRanges.tryConstructAndAppend(lastIndex, result.start)) [[unlikely]]
            OUT_OF_MEMORY(globalObject, scope);

        ++replacementCount;

        lastIndex = result.end;
        startPosition = lastIndex;

        // special case of empty match
        if (result.empty()) {
            startPosition++;
            if (startPosition > sourceLen)
                break;
            if (regExp->eitherUnicode() && startPosition < sourceLen && U16_IS_LEAD(source[startPosition - 1]) && U16_IS_TRAIL(source[startPosition])) {
                startPosition++;
                if (startPosition > sourceLen)
                    break;
            }
        }
    }

    if (!lastIndex && !replacementCount)
        return string;

    if (static_cast<unsigned>(lastIndex) < sourceLen) {
        if (!sourceRanges.tryConstructAndAppend(lastIndex, sourceLen)) [[unlikely]]
            OUT_OF_MEMORY(globalObject, scope);
    }
    RELEASE_AND_RETURN(scope, jsSpliceSubstringsWithSeparator(globalObject, string, source, sourceRanges.span().data(), sourceRanges.size(), replacementVal, replacementString, replacementCount));
}

struct StringReplaceTemplatePart {
    enum class Type : uint8_t { Literal, Capture, MatchPrefix, MatchSuffix, NamedCapture };
    Type type;
    union {
        struct {
            unsigned offset;
            unsigned length;
        } range; // Literal / NamedCapture
        unsigned captureIndex; // Capture
    };

    static StringReplaceTemplatePart literal(unsigned offset, unsigned length)
    {
        StringReplaceTemplatePart part;
        part.type = Type::Literal;
        part.range = { offset, length };
        return part;
    }

    static StringReplaceTemplatePart capture(unsigned index)
    {
        StringReplaceTemplatePart part;
        part.type = Type::Capture;
        part.captureIndex = index;
        return part;
    }

    static StringReplaceTemplatePart matchPrefix()
    {
        StringReplaceTemplatePart part;
        part.type = Type::MatchPrefix;
        return part;
    }

    static StringReplaceTemplatePart matchSuffix()
    {
        StringReplaceTemplatePart part;
        part.type = Type::MatchSuffix;
        return part;
    }

    static StringReplaceTemplatePart namedCapture(unsigned nameOffset, unsigned nameLength)
    {
        StringReplaceTemplatePart part;
        part.type = Type::NamedCapture;
        part.range = { nameOffset, nameLength };
        return part;
    }
};

using StringReplaceTemplateParts = Vector<StringReplaceTemplatePart, 16>;

ALWAYS_INLINE void parseReplacementTemplate(StringReplaceTemplateParts& parts, StringView replacement, RegExp* regExp, size_t dollarPos)
{
    bool hasNamedCaptures = regExp->hasNamedCaptures();
    size_t i = dollarPos;
    unsigned offset = 0;
    do {
        if (i + 1 == replacement.length())
            break;

        char16_t ref = replacement[i + 1];
        if (ref == '$') {
            // "$$" -> "$"
            ++i;
            if (i - offset)
                parts.append(StringReplaceTemplatePart::literal(offset, i - offset));
            offset = i + 1;
            continue;
        }

        int advance = 0;
        StringReplaceTemplatePart part;
        if (ref == '&')
            part = StringReplaceTemplatePart::capture(0);
        else if (ref == '`')
            part = StringReplaceTemplatePart::matchPrefix();
        else if (ref == '\'')
            part = StringReplaceTemplatePart::matchSuffix();
        else if (ref == '<') {
            // Named back reference
            if (!hasNamedCaptures)
                continue;

            size_t closingBracket = replacement.find('>', i + 2);
            if (closingBracket == WTF::notFound)
                continue;

            unsigned nameLength = closingBracket - i - 2;
            part = StringReplaceTemplatePart::namedCapture(i + 2, nameLength);
            advance = nameLength + 1;
        } else if (isASCIIDigit(ref)) {
            // 1- and 2-digit back references are allowed
            unsigned backrefIndex = ref - '0';
            if (backrefIndex > regExp->numSubpatterns())
                continue;
            if (replacement.length() > i + 2) {
                ref = replacement[i + 2];
                if (isASCIIDigit(ref)) {
                    unsigned twoDigitIndex = 10 * backrefIndex + ref - '0';
                    if (twoDigitIndex <= regExp->numSubpatterns()) {
                        backrefIndex = twoDigitIndex;
                        advance = 1;
                    }
                }
            }
            if (!backrefIndex)
                continue;
            part = StringReplaceTemplatePart::capture(backrefIndex);
        } else
            continue;

        if (i - offset)
            parts.append(StringReplaceTemplatePart::literal(offset, i - offset));
        i += 1 + advance;
        offset = i + 1;
        parts.append(part);
    } while ((i = replacement.find('$', i + 1)) != notFound);

    if (replacement.length() - offset)
        parts.append(StringReplaceTemplatePart::literal(offset, replacement.length() - offset));
}

ALWAYS_INLINE void appendReplacementUsingTemplate(StringBuilder& result, std::span<const StringReplaceTemplatePart> parts, StringView replacement, StringView source, const int* ovector, RegExp* regExp)
{
    using Type = StringReplaceTemplatePart::Type;
    for (auto& part : parts) {
        switch (part.type) {
        case Type::Literal:
            result.append(replacement.substring(part.range.offset, part.range.length));
            break;
        case Type::Capture: {
            int backrefStart = ovector[2 * part.captureIndex];
            int backrefEnd = ovector[2 * part.captureIndex + 1];
            if (backrefStart >= 0 && backrefEnd >= backrefStart)
                result.append(source.substring(backrefStart, backrefEnd - backrefStart));
            break;
        }
        case Type::MatchPrefix:
            result.append(source.substring(0, ovector[0]));
            break;
        case Type::MatchSuffix:
            result.append(source.substring(ovector[1]));
            break;
        case Type::NamedCapture: {
            unsigned backrefIndex = regExp->subpatternIdForGroupName(replacement.substring(part.range.offset, part.range.length), ovector);
            if (backrefIndex && backrefIndex <= regExp->numSubpatterns()) {
                int backrefStart = ovector[2 * backrefIndex];
                int backrefEnd = ovector[2 * backrefIndex + 1];
                if (backrefStart >= 0 && backrefEnd >= backrefStart)
                    result.append(source.substring(backrefStart, backrefEnd - backrefStart));
            }
            break;
        }
        }
    }
}

ALWAYS_INLINE JSString* replaceAllWithStringUsingRegExpSearch(VM& vm, JSGlobalObject* globalObject, JSString* string, StringView source, RegExp* regExp, JSString* replacementVal, StringImpl* replacementString)
{
    auto scope = DECLARE_THROW_SCOPE(vm);

    size_t dollarPos = find(replacementString, '$');
    if (dollarPos == notFound)
        RELEASE_AND_RETURN(scope, replaceAllWithStringUsingRegExpSearchNoBackreferences(vm, globalObject, string, source, regExp, replacementVal, replacementString));

    StringReplaceTemplateParts templateParts;

    size_t lastIndex = 0;
    unsigned startPosition = 0;
    unsigned sourceLen = source.length();

    bool anyMatch = false;
    MatchResult firstMatch;
    Vector<int, 32> firstOvector;
    bool usingBuilder = false;
    StringBuilder resultBuilder(OverflowPolicy::RecordOverflow);

    while (1) {
        int* ovector;
        MatchResult result = globalObject->regExpGlobalData().performMatch(globalObject, regExp, string, source, startPosition, &ovector);
        RETURN_IF_EXCEPTION(scope, nullptr);
        if (!result)
            break;

        if (!anyMatch) {
            anyMatch = true;
            parseReplacementTemplate(templateParts, replacementString, regExp, dollarPos);
            firstMatch = result;
            firstOvector.append(std::span<const int> { ovector, static_cast<size_t>(regExp->offsetVectorSize()) });
        } else {
            if (!usingBuilder) {
                usingBuilder = true;
                resultBuilder.reserveCapacity(sourceLen);
                resultBuilder.append(StringView { source }.substring(0, firstMatch.start));
                appendReplacementUsingTemplate(resultBuilder, templateParts.span(), replacementString, source, firstOvector.span().data(), regExp);
            }
            resultBuilder.append(StringView { source }.substring(lastIndex, result.start - lastIndex));
            appendReplacementUsingTemplate(resultBuilder, templateParts.span(), replacementString, source, ovector, regExp);
            if (resultBuilder.hasOverflowed()) [[unlikely]]
                OUT_OF_MEMORY(globalObject, scope);
        }

        lastIndex = result.end;
        startPosition = lastIndex;

        // special case of empty match
        if (result.empty()) {
            startPosition++;
            if (startPosition > sourceLen)
                break;
            if (regExp->eitherUnicode() && startPosition < sourceLen && U16_IS_LEAD(source[startPosition - 1]) && U16_IS_TRAIL(source[startPosition])) {
                startPosition++;
                if (startPosition > sourceLen)
                    break;
            }
        }
    }

    if (!anyMatch)
        return string;

    if (!usingBuilder) {
        StringBuilder replacement(OverflowPolicy::RecordOverflow);
        appendReplacementUsingTemplate(replacement, templateParts.span(), replacementString, source, firstOvector.span().data(), regExp);
        if (replacement.hasOverflowed()) [[unlikely]]
            OUT_OF_MEMORY(globalObject, scope);
        auto resolved = string->value(globalObject);
        RETURN_IF_EXCEPTION(scope, nullptr);
        RefPtr<StringImpl> left = substringSharingImpl(resolved, 0, firstMatch.start);
        RefPtr<StringImpl> right = substringSharingImpl(resolved, firstMatch.end);
        RELEASE_AND_RETURN(scope, jsString(globalObject, left, replacement.toString().impl(), right));
    }

    if (static_cast<unsigned>(lastIndex) < sourceLen)
        resultBuilder.append(StringView { source }.substring(lastIndex));
    if (resultBuilder.hasOverflowed()) [[unlikely]]
        OUT_OF_MEMORY(globalObject, scope);
    RELEASE_AND_RETURN(scope, jsString(vm, WTF::move(resultBuilder).toString().releaseImpl()));
}

ALWAYS_INLINE JSString* replaceOneWithStringUsingRegExpSearch(VM& vm, JSGlobalObject* globalObject, JSString* string, StringView source, RegExp* regExp, StringImpl* replacementString)
{
    auto scope = DECLARE_THROW_SCOPE(vm);

    if (isEmpty(replacementString)) {
        auto* result = tryTrimSpaces(vm, globalObject, source, string, regExp);
        RETURN_IF_EXCEPTION(scope, nullptr);
        if (result)
            return result;
    }

    int* ovector;
    MatchResult result = globalObject->regExpGlobalData().performMatch(globalObject, regExp, string, source, 0, &ovector);
    RETURN_IF_EXCEPTION(scope, nullptr);
    if (!result)
        return string;

    if (isEmpty(replacementString)) {
        if (!result.start)
            return jsSubstringOfResolved(vm, string, result.end, source.length() - result.end);
        if (result.end == source.length())
            return jsSubstringOfResolved(vm, string, 0, result.start);
    }

    auto before = StringView { source }.substring(0, result.start);
    auto after = StringView { source }.substring(result.end, source.length() - result.end);

    size_t dollarPos = find(replacementString, '$');
    if (dollarPos == WTF::notFound) [[likely]] {
        auto concatenated = tryMakeString(before, StringView { replacementString }, after);
        if (!concatenated) [[unlikely]]
            OUT_OF_MEMORY(globalObject, scope);
        RELEASE_AND_RETURN(scope, jsString(vm, concatenated.releaseImpl()));
    }

    StringBuilder replacement(OverflowPolicy::RecordOverflow);
    substituteBackreferencesSlow(replacement, replacementString, source, ovector, regExp, dollarPos);
    if (replacement.hasOverflowed()) [[unlikely]]
        OUT_OF_MEMORY(globalObject, scope);
    auto concatenated = tryMakeString(before, StringView { replacement }, after);
    if (!concatenated) [[unlikely]]
        OUT_OF_MEMORY(globalObject, scope);
    RELEASE_AND_RETURN(scope, jsString(vm, concatenated.releaseImpl()));
}

inline bool checkObjectCoercible(JSValue thisValue)
{
    if (thisValue.isString())
        return true;

    if (thisValue.isUndefinedOrNull())
        return false;

    if (thisValue.isObject() && asObject(thisValue)->isEnvironment())
        return false;

    return true;
}

template<StringReplaceMode replaceMode>
ALWAYS_INLINE JSString* replace(VM& vm, JSGlobalObject* globalObject, JSValue thisValue, JSValue searchValue, JSValue replaceValue)
{
    auto scope = DECLARE_THROW_SCOPE(vm);

    if (!checkObjectCoercible(thisValue)) [[unlikely]] {
        throwVMTypeError(globalObject, scope);
        return nullptr;
    }
    JSString* string = thisValue.toString(globalObject);
    RETURN_IF_EXCEPTION(scope, nullptr);

    JSString* searchJSString = searchValue.isString() ? asString(searchValue) : nullptr;
    JSString* replaceJSString = replaceValue.isString() ? asString(replaceValue) : nullptr;

    if (searchValue.inherits<RegExpObject>())
        RELEASE_AND_RETURN(scope, replaceUsingRegExpSearch(vm, globalObject, string, searchValue, replaceValue));

    if constexpr (replaceMode == StringReplaceMode::Single) {
        if (searchJSString && replaceJSString) {
            if (JSString* result = tryReplaceOneCharUsingString<DollarCheck::Yes>(globalObject, string, searchJSString, replaceJSString))
                RELEASE_AND_RETURN(scope, result);
            RETURN_IF_EXCEPTION(scope, nullptr);
        }
    }

    auto thisString = string->value(globalObject);
    RETURN_IF_EXCEPTION(scope, nullptr);

    // This path avoids an extra ref count churn for the most likely case that the search value is a string.
    if (searchJSString) [[likely]] {
        auto searchString = searchJSString->value(globalObject);
        RETURN_IF_EXCEPTION(scope, nullptr);

        RELEASE_AND_RETURN(scope, replaceUsingStringSearch<replaceMode>(vm, globalObject, string, thisString->get(), searchString->get(), replaceValue));
    }

    RefPtr<StringImpl> searchString = searchValue.toWTFString(globalObject);
    RETURN_IF_EXCEPTION(scope, nullptr);

    RELEASE_AND_RETURN(scope, replaceUsingStringSearch<replaceMode>(vm, globalObject, string, thisString->get(), searchString.get(), replaceValue));
}

ALWAYS_INLINE bool isASCIIIdentifierStart(char16_t ch)
{
    return isASCIIAlpha(ch) || ch == '_' || ch == '$';
}

ALWAYS_INLINE char32_t codePointAt(StringImpl* string, unsigned position, unsigned length)
{
    RELEASE_ASSERT(position < length);
    if (is8Bit(string))
        return span8(string)[position];
    char32_t character;
    auto characters = span16(string);
    U16_NEXT(characters, position, length, character);
    return character;
}

} // namespace JSC

WTF_ALLOW_UNSAFE_BUFFER_USAGE_END
