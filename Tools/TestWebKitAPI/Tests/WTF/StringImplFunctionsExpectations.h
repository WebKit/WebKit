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
 * THIS SOFTWARE IS PROVIDED BY APPLE INC. AND ITS CONTRIBUTORS ``AS IS''
 * AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO,
 * THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR
 * PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL APPLE INC. OR ITS CONTRIBUTORS
 * BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR
 * CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF
 * SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
 * INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN
 * CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE)
 * ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF
 * THE POSSIBILITY OF SUCH DAMAGE.
 */

// Expected values for StringImplFunctions.cpp, one entry per sample string (see sampleStrings()).
// Generated with the String and AtomString member functions, so that the free functions keep their behavior.
// N is a null string; nf is notFound.

#pragma once

#include <limits>
#include <optional>
#include <string_view>
#include <vector>

namespace TestWebKitAPI::StringImplFunctionsExpectations {

// Like the standard sv literals, which a header can't bring into scope.
constexpr std::string_view operator""_sv(const char* characters, size_t length) { return { characters, length }; }
constexpr std::u16string_view operator""_sv(const char16_t* characters, size_t length) { return { characters, length }; }
constexpr std::u32string_view operator""_sv(const char32_t* characters, size_t length) { return { characters, length }; }

using ExpectedString = std::optional<std::u16string_view>;
inline constexpr std::nullopt_t N = std::nullopt;
inline constexpr size_t nf = static_cast<size_t>(-1);

inline const std::vector<ExpectedString> sampleContents {
    N,
    u""_sv,
    u"Hello, World"_sv,
    u"Caf\x00E9 cr\x00E8me \x00C9t\x00E9"_sv,
    u"\x0421\x0442\x0440\x043E\x043A\x0430 Hello \x00E9 World"_sv,
    u"Atomic Hello World"_sv,
    u"\x0130stanbul ISTANBUL istanbul"_sv,
    u"  Leading and trailing \x0009 whitespace \x000A "_sv,
    u"a,b,,c,"_sv,
    u"1.5"_sv,
    u"  -42.25e1junk"_sv,
    u"\xD83D\xDE00 emoji \xD83D\xDE00"_sv,
    u"lowercase only"_sv,
    u"UPPERCASE ONLY"_sv,
};

struct Properties {
    bool isEmpty;
    unsigned length;
    bool is8Bit;
    unsigned sizeInBytes;
    unsigned hash;
    bool containsOnlyASCII;
    bool containsOnlyLatin1;
    bool containsOnlySpaces;
    int defaultWritingDirection; // -1 for std::nullopt
    std::u32string_view codePointsAt; // codePointAt(i) for i in [0, length); 0 beyond
};

inline const std::vector<Properties> properties {
    { true, 0, true, 0, 0U, true, true, true, -1, U""_sv },
    { true, 0, true, 0, 15648162U, true, true, true, -1, U""_sv },
    { false, 12, true, 12, 6673091U, true, true, false, 0, U"Hello, World"_sv },
    { false, 14, true, 14, 16733129U, false, true, false, 0, U"Caf\x00E9 cr\x00E8me \x00C9t\x00E9"_sv },
    { false, 20, false, 40, 3940260U, false, false, false, 0, U"\x0421\x0442\x0440\x043E\x043A\x0430 Hello \x00E9 World"_sv },
    { false, 18, true, 18, 12226567U, true, true, false, 0, U"Atomic Hello World"_sv },
    { false, 26, false, 52, 8936668U, false, false, false, 0, U"\x0130stanbul ISTANBUL istanbul"_sv },
    { false, 38, true, 38, 9498626U, true, true, false, 0, U"  Leading and trailing \x0009 whitespace \x000A "_sv },
    { false, 7, true, 7, 16672726U, true, true, false, 0, U"a,b,,c,"_sv },
    { false, 3, true, 3, 11749649U, true, true, false, -1, U"1.5"_sv },
    { false, 14, true, 14, 11207151U, true, true, false, 0, U"  -42.25e1junk"_sv },
    { false, 11, false, 22, 10991832U, false, false, false, 0, U"\x1F600\xDE00 emoji \x1F600\xDE00"_sv },
    { false, 14, true, 14, 8181427U, true, true, false, 0, U"lowercase only"_sv },
    { false, 14, true, 14, 7751889U, true, true, false, 0, U"UPPERCASE ONLY"_sv },
};

struct CStrings {
    std::string_view ascii;
    std::string_view latin1;
    std::string_view utf8;
    std::string_view utf8Strict;
};

inline const std::vector<CStrings> cStrings {
    { ""_sv, ""_sv, ""_sv, ""_sv },
    { ""_sv, ""_sv, ""_sv, ""_sv },
    { "Hello, World"_sv, "Hello, World"_sv, "Hello, World"_sv, "Hello, World"_sv },
    { "Caf? cr?me ?t?"_sv, "Caf\xE9 cr\xE8me \xC9t\xE9"_sv, "Caf\xC3\xA9 cr\xC3\xA8me \xC3\x89t\xC3\xA9"_sv, "Caf\xC3\xA9 cr\xC3\xA8me \xC3\x89t\xC3\xA9"_sv },
    { "?????? Hello ? World"_sv, "?????? Hello \xE9 World"_sv, "\xD0\xA1\xD1\x82\xD1\x80\xD0\xBE\xD0\xBA\xD0\xB0 Hello \xC3\xA9 World"_sv, "\xD0\xA1\xD1\x82\xD1\x80\xD0\xBE\xD0\xBA\xD0\xB0 Hello \xC3\xA9 World"_sv },
    { "Atomic Hello World"_sv, "Atomic Hello World"_sv, "Atomic Hello World"_sv, "Atomic Hello World"_sv },
    { "?stanbul ISTANBUL istanbul"_sv, "?stanbul ISTANBUL istanbul"_sv, "\xC4\xB0stanbul ISTANBUL istanbul"_sv, "\xC4\xB0stanbul ISTANBUL istanbul"_sv },
    { "  Leading and trailing ? whitespace ? "_sv, "  Leading and trailing \x09 whitespace \x0A "_sv, "  Leading and trailing \x09 whitespace \x0A "_sv, "  Leading and trailing \x09 whitespace \x0A "_sv },
    { "a,b,,c,"_sv, "a,b,,c,"_sv, "a,b,,c,"_sv, "a,b,,c,"_sv },
    { "1.5"_sv, "1.5"_sv, "1.5"_sv, "1.5"_sv },
    { "  -42.25e1junk"_sv, "  -42.25e1junk"_sv, "  -42.25e1junk"_sv, "  -42.25e1junk"_sv },
    { "?? emoji ??"_sv, "?? emoji ??"_sv, "\xF0\x9F\x98\x80 emoji \xF0\x9F\x98\x80"_sv, "\xF0\x9F\x98\x80 emoji \xF0\x9F\x98\x80"_sv },
    { "lowercase only"_sv, "lowercase only"_sv, "lowercase only"_sv, "lowercase only"_sv },
    { "UPPERCASE ONLY"_sv, "UPPERCASE ONLY"_sv, "UPPERCASE ONLY"_sv, "UPPERCASE ONLY"_sv },
};

inline const std::vector<ExpectedString> searchTargets {
    N,
    u""_sv,
    u"o"_sv,
    u"World"_sv,
    u"world"_sv,
    u"HELLO"_sv,
    u"\x00E9\x0000"_sv,
    u","_sv,
    u"zzz"_sv,
};

inline constexpr unsigned searchStarts[] { 0, 1, 5, 100 };
inline constexpr unsigned infixPositions[] { 0, 1, 7, 12 };

struct SearchFromStart {
    size_t findO;
    size_t findEAcute;
    size_t findWorld;
    size_t findUpper;
    size_t findComma;
    size_t reverseFindO;
    size_t reverseFindOLiteral;
};

struct SearchOther {
    size_t reverseFindO;
    bool startsWithH;
    bool endsWithD;
    bool endsWithComma;
    bool containsComma;
    bool containsHello;
    bool containsDigit;
};

struct SearchForTarget {
    size_t find;
    size_t findFrom3;
    size_t findIgnoringASCIICase;
    size_t findIgnoringASCIICaseFrom2;
    size_t reverseFind;
    size_t reverseFindFrom4;
    bool contains;
    bool containsIgnoringASCIICase;
    bool containsIgnoringASCIICaseFrom3;
    bool startsWith;
    bool startsWithIgnoringASCIICase;
    bool endsWith;
    bool endsWithIgnoringASCIICase;
    bool hasInfixStartingAt[4];
    bool hasInfixEndingAt[4];
};

struct Search {
    SearchFromStart fromStart[4];
    SearchOther other;
    SearchForTarget forTarget[9];
};

inline const std::vector<Search> search {
    {
        {
            { nf, nf, nf, nf, nf, nf, nf },
            { nf, nf, nf, nf, nf, nf, nf },
            { nf, nf, nf, nf, nf, nf, nf },
            { nf, nf, nf, nf, nf, nf, nf },
        },
        { nf, false, false, false, false, false, false }, {
            { nf, nf, nf, nf, nf, nf, false, false, false, true, true, true, true, { false, false, false, false }, { false, false, false, false } },
            { nf, nf, nf, nf, nf, nf, false, false, false, true, true, true, true, { false, false, false, false }, { false, false, false, false } },
            { nf, nf, nf, nf, nf, nf, false, false, false, false, false, false, false, { false, false, false, false }, { false, false, false, false } },
            { nf, nf, nf, nf, nf, nf, false, false, false, false, false, false, false, { false, false, false, false }, { false, false, false, false } },
            { nf, nf, nf, nf, nf, nf, false, false, false, false, false, false, false, { false, false, false, false }, { false, false, false, false } },
            { nf, nf, nf, nf, nf, nf, false, false, false, false, false, false, false, { false, false, false, false }, { false, false, false, false } },
            { nf, nf, nf, nf, nf, nf, false, false, false, false, false, false, false, { false, false, false, false }, { false, false, false, false } },
            { nf, nf, nf, nf, nf, nf, false, false, false, false, false, false, false, { false, false, false, false }, { false, false, false, false } },
            { nf, nf, nf, nf, nf, nf, false, false, false, false, false, false, false, { false, false, false, false }, { false, false, false, false } },
        },
    }, {
        {
            { nf, nf, nf, nf, nf, nf, nf },
            { nf, nf, nf, nf, nf, nf, nf },
            { nf, nf, nf, nf, nf, nf, nf },
            { nf, nf, nf, nf, nf, nf, nf },
        },
        { nf, false, false, false, false, false, false }, {
            { nf, nf, nf, nf, nf, nf, false, false, false, true, false, false, false, { false, false, false, false }, { false, false, false, false } },
            { 0, nf, 0, 0, 0, 0, true, true, true, true, true, true, true, { true, false, false, false }, { true, false, false, false } },
            { nf, nf, nf, nf, nf, nf, false, false, false, false, false, false, false, { false, false, false, false }, { false, false, false, false } },
            { nf, nf, nf, nf, nf, nf, false, false, false, false, false, false, false, { false, false, false, false }, { false, false, false, false } },
            { nf, nf, nf, nf, nf, nf, false, false, false, false, false, false, false, { false, false, false, false }, { false, false, false, false } },
            { nf, nf, nf, nf, nf, nf, false, false, false, false, false, false, false, { false, false, false, false }, { false, false, false, false } },
            { nf, nf, nf, nf, nf, nf, false, false, false, false, false, false, false, { false, false, false, false }, { false, false, false, false } },
            { nf, nf, nf, nf, nf, nf, false, false, false, false, false, false, false, { false, false, false, false }, { false, false, false, false } },
            { nf, nf, nf, nf, nf, nf, false, false, false, false, false, false, false, { false, false, false, false }, { false, false, false, false } },
        },
    }, {
        {
            { 4, nf, 7, 0, 5, nf, nf },
            { 4, nf, 7, 7, 5, nf, nf },
            { 8, nf, 7, 7, 5, 4, 4 },
            { nf, nf, nf, nf, nf, 8, 8 },
        },
        { 8, true, true, false, true, true, false }, {
            { nf, nf, nf, nf, nf, nf, false, false, false, true, false, false, false, { false, false, false, false }, { false, false, false, false } },
            { 0, 3, 0, 2, 12, 4, true, true, true, true, true, true, true, { true, true, true, true }, { true, true, true, true } },
            { 4, 4, 4, 4, 8, 4, true, true, true, false, false, false, false, { false, false, false, false }, { false, false, false, false } },
            { 7, 7, 7, 7, 7, nf, true, true, true, false, false, true, true, { false, false, true, false }, { false, false, false, true } },
            { nf, nf, 7, 7, nf, nf, false, true, true, false, false, false, true, { false, false, false, false }, { false, false, false, false } },
            { nf, nf, 0, nf, nf, nf, false, true, false, false, true, false, false, { false, false, false, false }, { false, false, false, false } },
            { nf, nf, nf, nf, nf, nf, false, false, false, false, false, false, false, { false, false, false, false }, { false, false, false, false } },
            { 5, 5, 5, 5, 5, nf, true, true, true, false, false, false, false, { false, false, false, false }, { false, false, false, false } },
            { nf, nf, nf, nf, nf, nf, false, false, false, false, false, false, false, { false, false, false, false }, { false, false, false, false } },
        },
    }, {
        {
            { nf, 3, nf, 0, nf, nf, nf },
            { nf, 3, nf, nf, nf, nf, nf },
            { nf, 13, nf, nf, nf, nf, nf },
            { nf, nf, nf, nf, nf, nf, nf },
        },
        { nf, false, false, false, false, false, false }, {
            { nf, nf, nf, nf, nf, nf, false, false, false, true, false, false, false, { false, false, false, false }, { false, false, false, false } },
            { 0, 3, 0, 2, 14, 4, true, true, true, true, true, true, true, { true, true, true, true }, { true, true, true, true } },
            { nf, nf, nf, nf, nf, nf, false, false, false, false, false, false, false, { false, false, false, false }, { false, false, false, false } },
            { nf, nf, nf, nf, nf, nf, false, false, false, false, false, false, false, { false, false, false, false }, { false, false, false, false } },
            { nf, nf, nf, nf, nf, nf, false, false, false, false, false, false, false, { false, false, false, false }, { false, false, false, false } },
            { nf, nf, nf, nf, nf, nf, false, false, false, false, false, false, false, { false, false, false, false }, { false, false, false, false } },
            { nf, nf, nf, nf, nf, nf, false, false, false, false, false, false, false, { false, false, false, false }, { false, false, false, false } },
            { nf, nf, nf, nf, nf, nf, false, false, false, false, false, false, false, { false, false, false, false }, { false, false, false, false } },
            { nf, nf, nf, nf, nf, nf, false, false, false, false, false, false, false, { false, false, false, false }, { false, false, false, false } },
        },
    }, {
        {
            { 11, 13, 15, 7, nf, nf, nf },
            { 11, 13, 15, 7, nf, nf, nf },
            { 11, 13, 15, 7, nf, nf, nf },
            { nf, nf, nf, nf, nf, 16, 16 },
        },
        { 16, false, true, false, false, true, false }, {
            { nf, nf, nf, nf, nf, nf, false, false, false, true, false, false, false, { false, false, false, false }, { false, false, false, false } },
            { 0, 3, 0, 2, 20, 4, true, true, true, true, true, true, true, { true, true, true, true }, { true, true, true, true } },
            { 11, 11, 11, 11, 16, nf, true, true, true, false, false, false, false, { false, false, false, false }, { false, false, false, true } },
            { 15, 15, 15, 15, 15, nf, true, true, true, false, false, true, true, { false, false, false, false }, { false, false, false, false } },
            { nf, nf, 15, 15, nf, nf, false, true, true, false, false, false, true, { false, false, false, false }, { false, false, false, false } },
            { nf, nf, 7, 7, nf, nf, false, true, true, false, false, false, false, { false, false, false, false }, { false, false, false, false } },
            { nf, nf, nf, nf, nf, nf, false, false, false, false, false, false, false, { false, false, false, false }, { false, false, false, false } },
            { nf, nf, nf, nf, nf, nf, false, false, false, false, false, false, false, { false, false, false, false }, { false, false, false, false } },
            { nf, nf, nf, nf, nf, nf, false, false, false, false, false, false, false, { false, false, false, false }, { false, false, false, false } },
        },
    }, {
        {
            { 2, nf, 13, 0, nf, nf, nf },
            { 2, nf, 13, 7, nf, nf, nf },
            { 11, nf, 13, 7, nf, 2, 2 },
            { nf, nf, nf, nf, nf, 14, 14 },
        },
        { 14, false, true, false, false, true, false }, {
            { nf, nf, nf, nf, nf, nf, false, false, false, true, false, false, false, { false, false, false, false }, { false, false, false, false } },
            { 0, 3, 0, 2, 18, 4, true, true, true, true, true, true, true, { true, true, true, true }, { true, true, true, true } },
            { 2, 11, 2, 2, 14, 2, true, true, true, false, false, false, false, { false, false, false, false }, { false, false, false, true } },
            { 13, 13, 13, 13, 13, nf, true, true, true, false, false, true, true, { false, false, false, false }, { false, false, false, false } },
            { nf, nf, 13, 13, nf, nf, false, true, true, false, false, false, true, { false, false, false, false }, { false, false, false, false } },
            { nf, nf, 7, 7, nf, nf, false, true, true, false, false, false, false, { false, false, false, false }, { false, false, false, false } },
            { nf, nf, nf, nf, nf, nf, false, false, false, false, false, false, false, { false, false, false, false }, { false, false, false, false } },
            { nf, nf, nf, nf, nf, nf, false, false, false, false, false, false, false, { false, false, false, false }, { false, false, false, false } },
            { nf, nf, nf, nf, nf, nf, false, false, false, false, false, false, false, { false, false, false, false }, { false, false, false, false } },
        },
    }, {
        {
            { nf, nf, nf, 9, nf, nf, nf },
            { nf, nf, nf, 9, nf, nf, nf },
            { nf, nf, nf, 9, nf, nf, nf },
            { nf, nf, nf, nf, nf, nf, nf },
        },
        { nf, false, false, false, false, false, false }, {
            { nf, nf, nf, nf, nf, nf, false, false, false, true, false, false, false, { false, false, false, false }, { false, false, false, false } },
            { 0, 3, 0, 2, 26, 4, true, true, true, true, true, true, true, { true, true, true, true }, { true, true, true, true } },
            { nf, nf, nf, nf, nf, nf, false, false, false, false, false, false, false, { false, false, false, false }, { false, false, false, false } },
            { nf, nf, nf, nf, nf, nf, false, false, false, false, false, false, false, { false, false, false, false }, { false, false, false, false } },
            { nf, nf, nf, nf, nf, nf, false, false, false, false, false, false, false, { false, false, false, false }, { false, false, false, false } },
            { nf, nf, nf, nf, nf, nf, false, false, false, false, false, false, false, { false, false, false, false }, { false, false, false, false } },
            { nf, nf, nf, nf, nf, nf, false, false, false, false, false, false, false, { false, false, false, false }, { false, false, false, false } },
            { nf, nf, nf, nf, nf, nf, false, false, false, false, false, false, false, { false, false, false, false }, { false, false, false, false } },
            { nf, nf, nf, nf, nf, nf, false, false, false, false, false, false, false, { false, false, false, false }, { false, false, false, false } },
        },
    }, {
        {
            { nf, nf, nf, 2, nf, nf, nf },
            { nf, nf, nf, 2, nf, nf, nf },
            { nf, nf, nf, nf, nf, nf, nf },
            { nf, nf, nf, nf, nf, nf, nf },
        },
        { nf, false, false, false, false, false, false }, {
            { nf, nf, nf, nf, nf, nf, false, false, false, true, false, false, false, { false, false, false, false }, { false, false, false, false } },
            { 0, 3, 0, 2, 38, 4, true, true, true, true, true, true, true, { true, true, true, true }, { true, true, true, true } },
            { nf, nf, nf, nf, nf, nf, false, false, false, false, false, false, false, { false, false, false, false }, { false, false, false, false } },
            { nf, nf, nf, nf, nf, nf, false, false, false, false, false, false, false, { false, false, false, false }, { false, false, false, false } },
            { nf, nf, nf, nf, nf, nf, false, false, false, false, false, false, false, { false, false, false, false }, { false, false, false, false } },
            { nf, nf, nf, nf, nf, nf, false, false, false, false, false, false, false, { false, false, false, false }, { false, false, false, false } },
            { nf, nf, nf, nf, nf, nf, false, false, false, false, false, false, false, { false, false, false, false }, { false, false, false, false } },
            { nf, nf, nf, nf, nf, nf, false, false, false, false, false, false, false, { false, false, false, false }, { false, false, false, false } },
            { nf, nf, nf, nf, nf, nf, false, false, false, false, false, false, false, { false, false, false, false }, { false, false, false, false } },
        },
    }, {
        {
            { nf, nf, nf, nf, 1, nf, nf },
            { nf, nf, nf, nf, 1, nf, nf },
            { nf, nf, nf, nf, 6, nf, nf },
            { nf, nf, nf, nf, nf, nf, nf },
        },
        { nf, false, false, true, true, false, false }, {
            { nf, nf, nf, nf, nf, nf, false, false, false, true, false, false, false, { false, false, false, false }, { false, false, false, false } },
            { 0, 3, 0, 2, 7, 4, true, true, true, true, true, true, true, { true, true, true, false }, { true, true, true, false } },
            { nf, nf, nf, nf, nf, nf, false, false, false, false, false, false, false, { false, false, false, false }, { false, false, false, false } },
            { nf, nf, nf, nf, nf, nf, false, false, false, false, false, false, false, { false, false, false, false }, { false, false, false, false } },
            { nf, nf, nf, nf, nf, nf, false, false, false, false, false, false, false, { false, false, false, false }, { false, false, false, false } },
            { nf, nf, nf, nf, nf, nf, false, false, false, false, false, false, false, { false, false, false, false }, { false, false, false, false } },
            { nf, nf, nf, nf, nf, nf, false, false, false, false, false, false, false, { false, false, false, false }, { false, false, false, false } },
            { 1, 3, 1, 3, 6, 4, true, true, true, false, false, true, true, { false, true, false, false }, { false, false, true, false } },
            { nf, nf, nf, nf, nf, nf, false, false, false, false, false, false, false, { false, false, false, false }, { false, false, false, false } },
        },
    }, {
        {
            { nf, nf, nf, nf, nf, nf, nf },
            { nf, nf, nf, nf, nf, nf, nf },
            { nf, nf, nf, nf, nf, nf, nf },
            { nf, nf, nf, nf, nf, nf, nf },
        },
        { nf, false, false, false, false, false, true }, {
            { nf, nf, nf, nf, nf, nf, false, false, false, true, false, false, false, { false, false, false, false }, { false, false, false, false } },
            { 0, 3, 0, 2, 3, 3, true, true, true, true, true, true, true, { true, true, false, false }, { true, true, false, false } },
            { nf, nf, nf, nf, nf, nf, false, false, false, false, false, false, false, { false, false, false, false }, { false, false, false, false } },
            { nf, nf, nf, nf, nf, nf, false, false, false, false, false, false, false, { false, false, false, false }, { false, false, false, false } },
            { nf, nf, nf, nf, nf, nf, false, false, false, false, false, false, false, { false, false, false, false }, { false, false, false, false } },
            { nf, nf, nf, nf, nf, nf, false, false, false, false, false, false, false, { false, false, false, false }, { false, false, false, false } },
            { nf, nf, nf, nf, nf, nf, false, false, false, false, false, false, false, { false, false, false, false }, { false, false, false, false } },
            { nf, nf, nf, nf, nf, nf, false, false, false, false, false, false, false, { false, false, false, false }, { false, false, false, false } },
            { nf, nf, nf, nf, nf, nf, false, false, false, false, false, false, false, { false, false, false, false }, { false, false, false, false } },
        },
    }, {
        {
            { nf, nf, nf, nf, nf, nf, nf },
            { nf, nf, nf, nf, nf, nf, nf },
            { nf, nf, nf, nf, nf, nf, nf },
            { nf, nf, nf, nf, nf, nf, nf },
        },
        { nf, false, false, false, false, false, true }, {
            { nf, nf, nf, nf, nf, nf, false, false, false, true, false, false, false, { false, false, false, false }, { false, false, false, false } },
            { 0, 3, 0, 2, 14, 4, true, true, true, true, true, true, true, { true, true, true, true }, { true, true, true, true } },
            { nf, nf, nf, nf, nf, nf, false, false, false, false, false, false, false, { false, false, false, false }, { false, false, false, false } },
            { nf, nf, nf, nf, nf, nf, false, false, false, false, false, false, false, { false, false, false, false }, { false, false, false, false } },
            { nf, nf, nf, nf, nf, nf, false, false, false, false, false, false, false, { false, false, false, false }, { false, false, false, false } },
            { nf, nf, nf, nf, nf, nf, false, false, false, false, false, false, false, { false, false, false, false }, { false, false, false, false } },
            { nf, nf, nf, nf, nf, nf, false, false, false, false, false, false, false, { false, false, false, false }, { false, false, false, false } },
            { nf, nf, nf, nf, nf, nf, false, false, false, false, false, false, false, { false, false, false, false }, { false, false, false, false } },
            { nf, nf, nf, nf, nf, nf, false, false, false, false, false, false, false, { false, false, false, false }, { false, false, false, false } },
        },
    }, {
        {
            { 5, nf, nf, nf, nf, nf, nf },
            { 5, nf, nf, nf, nf, nf, nf },
            { 5, nf, nf, nf, nf, 5, 5 },
            { nf, nf, nf, nf, nf, 5, 5 },
        },
        { 5, false, false, false, false, false, false }, {
            { nf, nf, nf, nf, nf, nf, false, false, false, true, false, false, false, { false, false, false, false }, { false, false, false, false } },
            { 0, 3, 0, 2, 11, 4, true, true, true, true, true, true, true, { true, true, true, false }, { true, true, true, false } },
            { 5, 5, 5, 5, 5, nf, true, true, true, false, false, false, false, { false, false, false, false }, { false, false, false, false } },
            { nf, nf, nf, nf, nf, nf, false, false, false, false, false, false, false, { false, false, false, false }, { false, false, false, false } },
            { nf, nf, nf, nf, nf, nf, false, false, false, false, false, false, false, { false, false, false, false }, { false, false, false, false } },
            { nf, nf, nf, nf, nf, nf, false, false, false, false, false, false, false, { false, false, false, false }, { false, false, false, false } },
            { nf, nf, nf, nf, nf, nf, false, false, false, false, false, false, false, { false, false, false, false }, { false, false, false, false } },
            { nf, nf, nf, nf, nf, nf, false, false, false, false, false, false, false, { false, false, false, false }, { false, false, false, false } },
            { nf, nf, nf, nf, nf, nf, false, false, false, false, false, false, false, { false, false, false, false }, { false, false, false, false } },
        },
    }, {
        {
            { 1, nf, nf, nf, nf, nf, nf },
            { 1, nf, nf, nf, nf, 1, 1 },
            { 10, nf, nf, nf, nf, 1, 1 },
            { nf, nf, nf, nf, nf, 10, 10 },
        },
        { 10, false, false, false, false, false, false }, {
            { nf, nf, nf, nf, nf, nf, false, false, false, true, false, false, false, { false, false, false, false }, { false, false, false, false } },
            { 0, 3, 0, 2, 14, 4, true, true, true, true, true, true, true, { true, true, true, true }, { true, true, true, true } },
            { 1, 10, 1, 10, 10, 1, true, true, true, false, false, false, false, { false, true, false, false }, { false, false, false, false } },
            { nf, nf, nf, nf, nf, nf, false, false, false, false, false, false, false, { false, false, false, false }, { false, false, false, false } },
            { nf, nf, nf, nf, nf, nf, false, false, false, false, false, false, false, { false, false, false, false }, { false, false, false, false } },
            { nf, nf, nf, nf, nf, nf, false, false, false, false, false, false, false, { false, false, false, false }, { false, false, false, false } },
            { nf, nf, nf, nf, nf, nf, false, false, false, false, false, false, false, { false, false, false, false }, { false, false, false, false } },
            { nf, nf, nf, nf, nf, nf, false, false, false, false, false, false, false, { false, false, false, false }, { false, false, false, false } },
            { nf, nf, nf, nf, nf, nf, false, false, false, false, false, false, false, { false, false, false, false }, { false, false, false, false } },
        },
    }, {
        {
            { nf, nf, nf, 0, nf, nf, nf },
            { nf, nf, nf, 1, nf, nf, nf },
            { nf, nf, nf, 5, nf, nf, nf },
            { nf, nf, nf, nf, nf, nf, nf },
        },
        { nf, false, false, false, false, false, false }, {
            { nf, nf, nf, nf, nf, nf, false, false, false, true, false, false, false, { false, false, false, false }, { false, false, false, false } },
            { 0, 3, 0, 2, 14, 4, true, true, true, true, true, true, true, { true, true, true, true }, { true, true, true, true } },
            { nf, nf, 10, 10, nf, nf, false, true, true, false, false, false, false, { false, false, false, false }, { false, false, false, false } },
            { nf, nf, nf, nf, nf, nf, false, false, false, false, false, false, false, { false, false, false, false }, { false, false, false, false } },
            { nf, nf, nf, nf, nf, nf, false, false, false, false, false, false, false, { false, false, false, false }, { false, false, false, false } },
            { nf, nf, nf, nf, nf, nf, false, false, false, false, false, false, false, { false, false, false, false }, { false, false, false, false } },
            { nf, nf, nf, nf, nf, nf, false, false, false, false, false, false, false, { false, false, false, false }, { false, false, false, false } },
            { nf, nf, nf, nf, nf, nf, false, false, false, false, false, false, false, { false, false, false, false }, { false, false, false, false } },
            { nf, nf, nf, nf, nf, nf, false, false, false, false, false, false, false, { false, false, false, false }, { false, false, false, false } },
        },
    },
};

inline constexpr unsigned transformPositions[] { 0, 1, 3, 100 };
inline constexpr unsigned substringLengths[] { 0, 2, 5, std::numeric_limits<unsigned>::max() };
inline constexpr unsigned removalPositions[] { 0, 2, 11, 50 };
inline constexpr unsigned removalLengths[] { 0, 1, 4, 100 };

struct Transforms {
    ExpectedString substring[4][4]; // [position][length]
    ExpectedString substringFrom[4];
    ExpectedString left[4];
    ExpectedString right[4]; // N where position > length
    ExpectedString asciiLowercase;
    ExpectedString asciiUppercase;
    ExpectedString lowercaseWithoutLocale;
    ExpectedString uppercaseWithoutLocale;
    ExpectedString lowercaseWithLocale[5]; // null, empty, tr, lt-LT, el
    ExpectedString uppercaseWithLocale[5];
    ExpectedString simplifiedWhiteSpace;
    ExpectedString trimmed;
    ExpectedString withoutSpaces;
    ExpectedString onlySpaces;
    ExpectedString foldedCase;
    ExpectedString replacedOWithZero;
    ExpectedString replacedOWithOO;
    ExpectedString replacedLWithEAcuteAMacron;
    ExpectedString replacedWorldWithThere;
    ExpectedString removing[4][4]; // [position][length]
    ExpectedString replacing[4][4]; // [position][length], N where not applicable
    bool is8BitAfterConvertTo16Bit;
};

inline const std::vector<Transforms> transforms {
    {
        {
            { N, N, N, N, },
            { N, N, N, N, },
            { N, N, N, N, },
            { N, N, N, N, },
        },
        { N, N, N, N, },
        { N, N, N, N, },
        { N, N, N, N, },
        N, N, N, N,
        { N, N, N, N, N, },
        { N, N, N, N, N, },
        N, N, N, N, N,
        N, N, N, N, {
            { N, N, N, N, },
            { N, N, N, N, },
            { N, N, N, N, },
            { N, N, N, N, },
        }, {
            { N, N, N, N, },
            { N, N, N, N, },
            { N, N, N, N, },
            { N, N, N, N, },
        },
        true,
    }, {
        {
            { u""_sv, u""_sv, u""_sv, u""_sv, },
            { u""_sv, u""_sv, u""_sv, u""_sv, },
            { u""_sv, u""_sv, u""_sv, u""_sv, },
            { u""_sv, u""_sv, u""_sv, u""_sv, },
        },
        { u""_sv, u""_sv, u""_sv, u""_sv, },
        { u""_sv, u""_sv, u""_sv, u""_sv, },
        { u""_sv, N, N, N, },
        u""_sv, u""_sv, u""_sv, u""_sv,
        { u""_sv, u""_sv, u""_sv, u""_sv, u""_sv, },
        { u""_sv, u""_sv, u""_sv, u""_sv, u""_sv, },
        u""_sv, u""_sv, u""_sv, u""_sv, u""_sv,
        u""_sv, u""_sv, u""_sv, u""_sv, {
            { u""_sv, u""_sv, u""_sv, u""_sv, },
            { u""_sv, u""_sv, u""_sv, u""_sv, },
            { u""_sv, u""_sv, u""_sv, u""_sv, },
            { u""_sv, u""_sv, u""_sv, u""_sv, },
        }, {
            { u"<>"_sv, u"<>"_sv, u"<>"_sv, u"<>"_sv, },
            { N, N, N, N, },
            { N, N, N, N, },
            { N, N, N, N, },
        },
        true,
    }, {
        {
            { u""_sv, u"He"_sv, u"Hello"_sv, u"Hello, World"_sv, },
            { u""_sv, u"el"_sv, u"ello,"_sv, u"ello, World"_sv, },
            { u""_sv, u"lo"_sv, u"lo, W"_sv, u"lo, World"_sv, },
            { u""_sv, u""_sv, u""_sv, u""_sv, },
        },
        { u"Hello, World"_sv, u"ello, World"_sv, u"lo, World"_sv, u""_sv, },
        { u""_sv, u"H"_sv, u"Hel"_sv, u"Hello, World"_sv, },
        { u""_sv, u"d"_sv, u"rld"_sv, N, },
        u"hello, world"_sv, u"HELLO, WORLD"_sv, u"hello, world"_sv, u"HELLO, WORLD"_sv,
        { u"hello, world"_sv, u"hello, world"_sv, u"hello, world"_sv, u"hello, world"_sv, u"hello, world"_sv, },
        { u"HELLO, WORLD"_sv, u"HELLO, WORLD"_sv, u"HELLO, WORLD"_sv, u"HELLO, WORLD"_sv, u"HELLO, WORLD"_sv, },
        u"Hello, World"_sv, u"Hello, World"_sv, u"Hello,World"_sv, u" "_sv, u"hello, world"_sv,
        u"Hell0, W0rld"_sv, u"HellOO, WOOrld"_sv, u"He\x00E9\x0100\x00E9\x0100o, Wor\x00E9\x0100" u"d"_sv, u"Hello, There"_sv, {
            { u"Hello, World"_sv, u"ello, World"_sv, u"o, World"_sv, u""_sv, },
            { u"Hello, World"_sv, u"Helo, World"_sv, u"He World"_sv, u"He"_sv, },
            { u"Hello, World"_sv, u"Hello, Worl"_sv, u"Hello, Worl"_sv, u"Hello, Worl"_sv, },
            { u"Hello, World"_sv, u"Hello, World"_sv, u"Hello, World"_sv, u"Hello, World"_sv, },
        }, {
            { u"<>Hello, World"_sv, u"<>ello, World"_sv, u"<>o, World"_sv, u"<>"_sv, },
            { u"He<>llo, World"_sv, u"He<>lo, World"_sv, u"He<> World"_sv, u"He<>"_sv, },
            { u"Hello, Worl<>d"_sv, u"Hello, Worl<>"_sv, u"Hello, Worl<>"_sv, u"Hello, Worl<>"_sv, },
            { N, N, N, N, },
        },
        false,
    }, {
        {
            { u""_sv, u"Ca"_sv, u"Caf\x00E9 "_sv, u"Caf\x00E9 cr\x00E8me \x00C9t\x00E9"_sv, },
            { u""_sv, u"af"_sv, u"af\x00E9 c"_sv, u"af\x00E9 cr\x00E8me \x00C9t\x00E9"_sv, },
            { u""_sv, u"\x00E9 "_sv, u"\x00E9 cr\x00E8"_sv, u"\x00E9 cr\x00E8me \x00C9t\x00E9"_sv, },
            { u""_sv, u""_sv, u""_sv, u""_sv, },
        },
        { u"Caf\x00E9 cr\x00E8me \x00C9t\x00E9"_sv, u"af\x00E9 cr\x00E8me \x00C9t\x00E9"_sv, u"\x00E9 cr\x00E8me \x00C9t\x00E9"_sv, u""_sv, },
        { u""_sv, u"C"_sv, u"Caf"_sv, u"Caf\x00E9 cr\x00E8me \x00C9t\x00E9"_sv, },
        { u""_sv, u"\x00E9"_sv, u"\x00C9t\x00E9"_sv, N, },
        u"caf\x00E9 cr\x00E8me \x00C9t\x00E9"_sv, u"CAF\x00E9 CR\x00E8ME \x00C9T\x00E9"_sv, u"caf\x00E9 cr\x00E8me \x00E9t\x00E9"_sv, u"CAF\x00C9 CR\x00C8ME \x00C9T\x00C9"_sv,
        { u"caf\x00E9 cr\x00E8me \x00E9t\x00E9"_sv, u"caf\x00E9 cr\x00E8me \x00E9t\x00E9"_sv, u"caf\x00E9 cr\x00E8me \x00E9t\x00E9"_sv, u"caf\x00E9 cr\x00E8me \x00E9t\x00E9"_sv, u"caf\x00E9 cr\x00E8me \x00E9t\x00E9"_sv, },
        { u"CAF\x00C9 CR\x00C8ME \x00C9T\x00C9"_sv, u"CAF\x00C9 CR\x00C8ME \x00C9T\x00C9"_sv, u"CAF\x00C9 CR\x00C8ME \x00C9T\x00C9"_sv, u"CAF\x00C9 CR\x00C8ME \x00C9T\x00C9"_sv, u"CAF\x00C9 CR\x00C8ME \x00C9T\x00C9"_sv, },
        u"Caf\x00E9 cr\x00E8me \x00C9t\x00E9"_sv, u"Caf\x00E9 cr\x00E8me \x00C9t\x00E9"_sv, u"Caf\x00E9" u"cr\x00E8me\x00C9t\x00E9"_sv, u"  "_sv, u"caf\x00E9 cr\x00E8me \x00E9t\x00E9"_sv,
        u"Caf\x00E9 cr\x00E8me \x00C9t\x00E9"_sv, u"Caf\x00E9 cr\x00E8me \x00C9t\x00E9"_sv, u"Caf\x00E9 cr\x00E8me \x00C9t\x00E9"_sv, u"Caf\x00E9 cr\x00E8me \x00C9t\x00E9"_sv, {
            { u"Caf\x00E9 cr\x00E8me \x00C9t\x00E9"_sv, u"af\x00E9 cr\x00E8me \x00C9t\x00E9"_sv, u" cr\x00E8me \x00C9t\x00E9"_sv, u""_sv, },
            { u"Caf\x00E9 cr\x00E8me \x00C9t\x00E9"_sv, u"Ca\x00E9 cr\x00E8me \x00C9t\x00E9"_sv, u"Car\x00E8me \x00C9t\x00E9"_sv, u"Ca"_sv, },
            { u"Caf\x00E9 cr\x00E8me \x00C9t\x00E9"_sv, u"Caf\x00E9 cr\x00E8me t\x00E9"_sv, u"Caf\x00E9 cr\x00E8me "_sv, u"Caf\x00E9 cr\x00E8me "_sv, },
            { u"Caf\x00E9 cr\x00E8me \x00C9t\x00E9"_sv, u"Caf\x00E9 cr\x00E8me \x00C9t\x00E9"_sv, u"Caf\x00E9 cr\x00E8me \x00C9t\x00E9"_sv, u"Caf\x00E9 cr\x00E8me \x00C9t\x00E9"_sv, },
        }, {
            { u"<>Caf\x00E9 cr\x00E8me \x00C9t\x00E9"_sv, u"<>af\x00E9 cr\x00E8me \x00C9t\x00E9"_sv, u"<> cr\x00E8me \x00C9t\x00E9"_sv, u"<>"_sv, },
            { u"Ca<>f\x00E9 cr\x00E8me \x00C9t\x00E9"_sv, u"Ca<>\x00E9 cr\x00E8me \x00C9t\x00E9"_sv, u"Ca<>r\x00E8me \x00C9t\x00E9"_sv, u"Ca<>"_sv, },
            { u"Caf\x00E9 cr\x00E8me <>\x00C9t\x00E9"_sv, u"Caf\x00E9 cr\x00E8me <>t\x00E9"_sv, u"Caf\x00E9 cr\x00E8me <>"_sv, u"Caf\x00E9 cr\x00E8me <>"_sv, },
            { N, N, N, N, },
        },
        false,
    }, {
        {
            { u""_sv, u"\x0421\x0442"_sv, u"\x0421\x0442\x0440\x043E\x043A"_sv, u"\x0421\x0442\x0440\x043E\x043A\x0430 Hello \x00E9 World"_sv, },
            { u""_sv, u"\x0442\x0440"_sv, u"\x0442\x0440\x043E\x043A\x0430"_sv, u"\x0442\x0440\x043E\x043A\x0430 Hello \x00E9 World"_sv, },
            { u""_sv, u"\x043E\x043A"_sv, u"\x043E\x043A\x0430 H"_sv, u"\x043E\x043A\x0430 Hello \x00E9 World"_sv, },
            { u""_sv, u""_sv, u""_sv, u""_sv, },
        },
        { u"\x0421\x0442\x0440\x043E\x043A\x0430 Hello \x00E9 World"_sv, u"\x0442\x0440\x043E\x043A\x0430 Hello \x00E9 World"_sv, u"\x043E\x043A\x0430 Hello \x00E9 World"_sv, u""_sv, },
        { u""_sv, u"\x0421"_sv, u"\x0421\x0442\x0440"_sv, u"\x0421\x0442\x0440\x043E\x043A\x0430 Hello \x00E9 World"_sv, },
        { u""_sv, u"d"_sv, u"rld"_sv, N, },
        u"\x0421\x0442\x0440\x043E\x043A\x0430 hello \x00E9 world"_sv, u"\x0421\x0442\x0440\x043E\x043A\x0430 HELLO \x00E9 WORLD"_sv, u"\x0441\x0442\x0440\x043E\x043A\x0430 hello \x00E9 world"_sv, u"\x0421\x0422\x0420\x041E\x041A\x0410 HELLO \x00C9 WORLD"_sv,
        { u"\x0441\x0442\x0440\x043E\x043A\x0430 hello \x00E9 world"_sv, u"\x0441\x0442\x0440\x043E\x043A\x0430 hello \x00E9 world"_sv, u"\x0441\x0442\x0440\x043E\x043A\x0430 hello \x00E9 world"_sv, u"\x0441\x0442\x0440\x043E\x043A\x0430 hello \x00E9 world"_sv, u"\x0441\x0442\x0440\x043E\x043A\x0430 hello \x00E9 world"_sv, },
        { u"\x0421\x0422\x0420\x041E\x041A\x0410 HELLO \x00C9 WORLD"_sv, u"\x0421\x0422\x0420\x041E\x041A\x0410 HELLO \x00C9 WORLD"_sv, u"\x0421\x0422\x0420\x041E\x041A\x0410 HELLO \x00C9 WORLD"_sv, u"\x0421\x0422\x0420\x041E\x041A\x0410 HELLO \x00C9 WORLD"_sv, u"\x0421\x0422\x0420\x041E\x041A\x0410 HELLO \x00C9 WORLD"_sv, },
        u"\x0421\x0442\x0440\x043E\x043A\x0430 Hello \x00E9 World"_sv, u"\x0421\x0442\x0440\x043E\x043A\x0430 Hello \x00E9 World"_sv, u"\x0421\x0442\x0440\x043E\x043A\x0430Hello\x00E9World"_sv, u"   "_sv, u"\x0441\x0442\x0440\x043E\x043A\x0430 hello \x00E9 world"_sv,
        u"\x0421\x0442\x0440\x043E\x043A\x0430 Hell0 \x00E9 W0rld"_sv, u"\x0421\x0442\x0440\x043E\x043A\x0430 HellOO \x00E9 WOOrld"_sv, u"\x0421\x0442\x0440\x043E\x043A\x0430 He\x00E9\x0100\x00E9\x0100o \x00E9 Wor\x00E9\x0100" u"d"_sv, u"\x0421\x0442\x0440\x043E\x043A\x0430 Hello \x00E9 There"_sv, {
            { u"\x0421\x0442\x0440\x043E\x043A\x0430 Hello \x00E9 World"_sv, u"\x0442\x0440\x043E\x043A\x0430 Hello \x00E9 World"_sv, u"\x043A\x0430 Hello \x00E9 World"_sv, u""_sv, },
            { u"\x0421\x0442\x0440\x043E\x043A\x0430 Hello \x00E9 World"_sv, u"\x0421\x0442\x043E\x043A\x0430 Hello \x00E9 World"_sv, u"\x0421\x0442 Hello \x00E9 World"_sv, u"\x0421\x0442"_sv, },
            { u"\x0421\x0442\x0440\x043E\x043A\x0430 Hello \x00E9 World"_sv, u"\x0421\x0442\x0440\x043E\x043A\x0430 Hell \x00E9 World"_sv, u"\x0421\x0442\x0440\x043E\x043A\x0430 HellWorld"_sv, u"\x0421\x0442\x0440\x043E\x043A\x0430 Hell"_sv, },
            { u"\x0421\x0442\x0440\x043E\x043A\x0430 Hello \x00E9 World"_sv, u"\x0421\x0442\x0440\x043E\x043A\x0430 Hello \x00E9 World"_sv, u"\x0421\x0442\x0440\x043E\x043A\x0430 Hello \x00E9 World"_sv, u"\x0421\x0442\x0440\x043E\x043A\x0430 Hello \x00E9 World"_sv, },
        }, {
            { u"<>\x0421\x0442\x0440\x043E\x043A\x0430 Hello \x00E9 World"_sv, u"<>\x0442\x0440\x043E\x043A\x0430 Hello \x00E9 World"_sv, u"<>\x043A\x0430 Hello \x00E9 World"_sv, u"<>"_sv, },
            { u"\x0421\x0442<>\x0440\x043E\x043A\x0430 Hello \x00E9 World"_sv, u"\x0421\x0442<>\x043E\x043A\x0430 Hello \x00E9 World"_sv, u"\x0421\x0442<> Hello \x00E9 World"_sv, u"\x0421\x0442<>"_sv, },
            { u"\x0421\x0442\x0440\x043E\x043A\x0430 Hell<>o \x00E9 World"_sv, u"\x0421\x0442\x0440\x043E\x043A\x0430 Hell<> \x00E9 World"_sv, u"\x0421\x0442\x0440\x043E\x043A\x0430 Hell<>World"_sv, u"\x0421\x0442\x0440\x043E\x043A\x0430 Hell<>"_sv, },
            { N, N, N, N, },
        },
        false,
    }, {
        {
            { u""_sv, u"At"_sv, u"Atomi"_sv, u"Atomic Hello World"_sv, },
            { u""_sv, u"to"_sv, u"tomic"_sv, u"tomic Hello World"_sv, },
            { u""_sv, u"mi"_sv, u"mic H"_sv, u"mic Hello World"_sv, },
            { u""_sv, u""_sv, u""_sv, u""_sv, },
        },
        { u"Atomic Hello World"_sv, u"tomic Hello World"_sv, u"mic Hello World"_sv, u""_sv, },
        { u""_sv, u"A"_sv, u"Ato"_sv, u"Atomic Hello World"_sv, },
        { u""_sv, u"d"_sv, u"rld"_sv, N, },
        u"atomic hello world"_sv, u"ATOMIC HELLO WORLD"_sv, u"atomic hello world"_sv, u"ATOMIC HELLO WORLD"_sv,
        { u"atomic hello world"_sv, u"atomic hello world"_sv, u"atomic hello world"_sv, u"atomic hello world"_sv, u"atomic hello world"_sv, },
        { u"ATOMIC HELLO WORLD"_sv, u"ATOMIC HELLO WORLD"_sv, u"ATOM\x0130" u"C HELLO WORLD"_sv, u"ATOMIC HELLO WORLD"_sv, u"ATOMIC HELLO WORLD"_sv, },
        u"Atomic Hello World"_sv, u"Atomic Hello World"_sv, u"AtomicHelloWorld"_sv, u"  "_sv, u"atomic hello world"_sv,
        u"At0mic Hell0 W0rld"_sv, u"AtOOmic HellOO WOOrld"_sv, u"Atomic He\x00E9\x0100\x00E9\x0100o Wor\x00E9\x0100" u"d"_sv, u"Atomic Hello There"_sv, {
            { u"Atomic Hello World"_sv, u"tomic Hello World"_sv, u"ic Hello World"_sv, u""_sv, },
            { u"Atomic Hello World"_sv, u"Atmic Hello World"_sv, u"At Hello World"_sv, u"At"_sv, },
            { u"Atomic Hello World"_sv, u"Atomic Hell World"_sv, u"Atomic Hellrld"_sv, u"Atomic Hell"_sv, },
            { u"Atomic Hello World"_sv, u"Atomic Hello World"_sv, u"Atomic Hello World"_sv, u"Atomic Hello World"_sv, },
        }, {
            { u"<>Atomic Hello World"_sv, u"<>tomic Hello World"_sv, u"<>ic Hello World"_sv, u"<>"_sv, },
            { u"At<>omic Hello World"_sv, u"At<>mic Hello World"_sv, u"At<> Hello World"_sv, u"At<>"_sv, },
            { u"Atomic Hell<>o World"_sv, u"Atomic Hell<> World"_sv, u"Atomic Hell<>rld"_sv, u"Atomic Hell<>"_sv, },
            { N, N, N, N, },
        },
        false,
    }, {
        {
            { u""_sv, u"\x0130s"_sv, u"\x0130stan"_sv, u"\x0130stanbul ISTANBUL istanbul"_sv, },
            { u""_sv, u"st"_sv, u"stanb"_sv, u"stanbul ISTANBUL istanbul"_sv, },
            { u""_sv, u"an"_sv, u"anbul"_sv, u"anbul ISTANBUL istanbul"_sv, },
            { u""_sv, u""_sv, u""_sv, u""_sv, },
        },
        { u"\x0130stanbul ISTANBUL istanbul"_sv, u"stanbul ISTANBUL istanbul"_sv, u"anbul ISTANBUL istanbul"_sv, u""_sv, },
        { u""_sv, u"\x0130"_sv, u"\x0130st"_sv, u"\x0130stanbul ISTANBUL istanbul"_sv, },
        { u""_sv, u"l"_sv, u"bul"_sv, N, },
        u"\x0130stanbul istanbul istanbul"_sv, u"\x0130STANBUL ISTANBUL ISTANBUL"_sv, u"i\x0307stanbul istanbul istanbul"_sv, u"\x0130STANBUL ISTANBUL ISTANBUL"_sv,
        { u"i\x0307stanbul istanbul istanbul"_sv, u"i\x0307stanbul istanbul istanbul"_sv, u"istanbul \x0131stanbul istanbul"_sv, u"i\x0307stanbul istanbul istanbul"_sv, u"i\x0307stanbul istanbul istanbul"_sv, },
        { u"\x0130STANBUL ISTANBUL ISTANBUL"_sv, u"\x0130STANBUL ISTANBUL ISTANBUL"_sv, u"\x0130STANBUL ISTANBUL \x0130STANBUL"_sv, u"\x0130STANBUL ISTANBUL ISTANBUL"_sv, u"\x0130STANBUL ISTANBUL ISTANBUL"_sv, },
        u"\x0130stanbul ISTANBUL istanbul"_sv, u"\x0130stanbul ISTANBUL istanbul"_sv, u"\x0130stanbulISTANBUListanbul"_sv, u"  "_sv, u"i\x0307stanbul istanbul istanbul"_sv,
        u"\x0130stanbul ISTANBUL istanbul"_sv, u"\x0130stanbul ISTANBUL istanbul"_sv, u"\x0130stanbu\x00E9\x0100 ISTANBUL istanbu\x00E9\x0100"_sv, u"\x0130stanbul ISTANBUL istanbul"_sv, {
            { u"\x0130stanbul ISTANBUL istanbul"_sv, u"stanbul ISTANBUL istanbul"_sv, u"nbul ISTANBUL istanbul"_sv, u""_sv, },
            { u"\x0130stanbul ISTANBUL istanbul"_sv, u"\x0130sanbul ISTANBUL istanbul"_sv, u"\x0130sul ISTANBUL istanbul"_sv, u"\x0130s"_sv, },
            { u"\x0130stanbul ISTANBUL istanbul"_sv, u"\x0130stanbul ISANBUL istanbul"_sv, u"\x0130stanbul ISUL istanbul"_sv, u"\x0130stanbul IS"_sv, },
            { u"\x0130stanbul ISTANBUL istanbul"_sv, u"\x0130stanbul ISTANBUL istanbul"_sv, u"\x0130stanbul ISTANBUL istanbul"_sv, u"\x0130stanbul ISTANBUL istanbul"_sv, },
        }, {
            { u"<>\x0130stanbul ISTANBUL istanbul"_sv, u"<>stanbul ISTANBUL istanbul"_sv, u"<>nbul ISTANBUL istanbul"_sv, u"<>"_sv, },
            { u"\x0130s<>tanbul ISTANBUL istanbul"_sv, u"\x0130s<>anbul ISTANBUL istanbul"_sv, u"\x0130s<>ul ISTANBUL istanbul"_sv, u"\x0130s<>"_sv, },
            { u"\x0130stanbul IS<>TANBUL istanbul"_sv, u"\x0130stanbul IS<>ANBUL istanbul"_sv, u"\x0130stanbul IS<>UL istanbul"_sv, u"\x0130stanbul IS<>"_sv, },
            { N, N, N, N, },
        },
        false,
    }, {
        {
            { u""_sv, u"  "_sv, u"  Lea"_sv, u"  Leading and trailing \x0009 whitespace \x000A "_sv, },
            { u""_sv, u" L"_sv, u" Lead"_sv, u" Leading and trailing \x0009 whitespace \x000A "_sv, },
            { u""_sv, u"ea"_sv, u"eadin"_sv, u"eading and trailing \x0009 whitespace \x000A "_sv, },
            { u""_sv, u""_sv, u""_sv, u""_sv, },
        },
        { u"  Leading and trailing \x0009 whitespace \x000A "_sv, u" Leading and trailing \x0009 whitespace \x000A "_sv, u"eading and trailing \x0009 whitespace \x000A "_sv, u""_sv, },
        { u""_sv, u" "_sv, u"  L"_sv, u"  Leading and trailing \x0009 whitespace \x000A "_sv, },
        { u""_sv, u" "_sv, u" \x000A "_sv, N, },
        u"  leading and trailing \x0009 whitespace \x000A "_sv, u"  LEADING AND TRAILING \x0009 WHITESPACE \x000A "_sv, u"  leading and trailing \x0009 whitespace \x000A "_sv, u"  LEADING AND TRAILING \x0009 WHITESPACE \x000A "_sv,
        { u"  leading and trailing \x0009 whitespace \x000A "_sv, u"  leading and trailing \x0009 whitespace \x000A "_sv, u"  leading and trailing \x0009 whitespace \x000A "_sv, u"  leading and trailing \x0009 whitespace \x000A "_sv, u"  leading and trailing \x0009 whitespace \x000A "_sv, },
        { u"  LEADING AND TRAILING \x0009 WHITESPACE \x000A "_sv, u"  LEADING AND TRAILING \x0009 WHITESPACE \x000A "_sv, u"  LEAD\x0130NG AND TRA\x0130L\x0130NG \x0009 WH\x0130TESPACE \x000A "_sv, u"  LEADING AND TRAILING \x0009 WHITESPACE \x000A "_sv, u"  LEADING AND TRAILING \x0009 WHITESPACE \x000A "_sv, },
        u"Leading and trailing whitespace"_sv, u"Leading and trailing \x0009 whitespace"_sv, u"Leadingandtrailingwhitespace"_sv, u"     \x0009  \x000A "_sv, u"  leading and trailing \x0009 whitespace \x000A "_sv,
        u"  Leading and trailing \x0009 whitespace \x000A "_sv, u"  Leading and trailing \x0009 whitespace \x000A "_sv, u"  Leading and trai\x00E9\x0100ing \x0009 whitespace \x000A "_sv, u"  Leading and trailing \x0009 whitespace \x000A "_sv, {
            { u"  Leading and trailing \x0009 whitespace \x000A "_sv, u" Leading and trailing \x0009 whitespace \x000A "_sv, u"ading and trailing \x0009 whitespace \x000A "_sv, u""_sv, },
            { u"  Leading and trailing \x0009 whitespace \x000A "_sv, u"  eading and trailing \x0009 whitespace \x000A "_sv, u"  ing and trailing \x0009 whitespace \x000A "_sv, u"  "_sv, },
            { u"  Leading and trailing \x0009 whitespace \x000A "_sv, u"  Leading ad trailing \x0009 whitespace \x000A "_sv, u"  Leading arailing \x0009 whitespace \x000A "_sv, u"  Leading a"_sv, },
            { u"  Leading and trailing \x0009 whitespace \x000A "_sv, u"  Leading and trailing \x0009 whitespace \x000A "_sv, u"  Leading and trailing \x0009 whitespace \x000A "_sv, u"  Leading and trailing \x0009 whitespace \x000A "_sv, },
        }, {
            { u"<>  Leading and trailing \x0009 whitespace \x000A "_sv, u"<> Leading and trailing \x0009 whitespace \x000A "_sv, u"<>ading and trailing \x0009 whitespace \x000A "_sv, u"<>"_sv, },
            { u"  <>Leading and trailing \x0009 whitespace \x000A "_sv, u"  <>eading and trailing \x0009 whitespace \x000A "_sv, u"  <>ing and trailing \x0009 whitespace \x000A "_sv, u"  <>"_sv, },
            { u"  Leading a<>nd trailing \x0009 whitespace \x000A "_sv, u"  Leading a<>d trailing \x0009 whitespace \x000A "_sv, u"  Leading a<>railing \x0009 whitespace \x000A "_sv, u"  Leading a<>"_sv, },
            { N, N, N, N, },
        },
        false,
    }, {
        {
            { u""_sv, u"a,"_sv, u"a,b,,"_sv, u"a,b,,c,"_sv, },
            { u""_sv, u",b"_sv, u",b,,c"_sv, u",b,,c,"_sv, },
            { u""_sv, u",,"_sv, u",,c,"_sv, u",,c,"_sv, },
            { u""_sv, u""_sv, u""_sv, u""_sv, },
        },
        { u"a,b,,c,"_sv, u",b,,c,"_sv, u",,c,"_sv, u""_sv, },
        { u""_sv, u"a"_sv, u"a,b"_sv, u"a,b,,c,"_sv, },
        { u""_sv, u","_sv, u",c,"_sv, N, },
        u"a,b,,c,"_sv, u"A,B,,C,"_sv, u"a,b,,c,"_sv, u"A,B,,C,"_sv,
        { u"a,b,,c,"_sv, u"a,b,,c,"_sv, u"a,b,,c,"_sv, u"a,b,,c,"_sv, u"a,b,,c,"_sv, },
        { u"A,B,,C,"_sv, u"A,B,,C,"_sv, u"A,B,,C,"_sv, u"A,B,,C,"_sv, u"A,B,,C,"_sv, },
        u"a,b,,c,"_sv, u"a,b,,c,"_sv, u"a,b,,c,"_sv, u""_sv, u"a,b,,c,"_sv,
        u"a,b,,c,"_sv, u"a,b,,c,"_sv, u"a,b,,c,"_sv, u"a,b,,c,"_sv, {
            { u"a,b,,c,"_sv, u",b,,c,"_sv, u",c,"_sv, u""_sv, },
            { u"a,b,,c,"_sv, u"a,,,c,"_sv, u"a,,"_sv, u"a,"_sv, },
            { u"a,b,,c,"_sv, u"a,b,,c,"_sv, u"a,b,,c,"_sv, u"a,b,,c,"_sv, },
            { u"a,b,,c,"_sv, u"a,b,,c,"_sv, u"a,b,,c,"_sv, u"a,b,,c,"_sv, },
        }, {
            { u"<>a,b,,c,"_sv, u"<>,b,,c,"_sv, u"<>,c,"_sv, u"<>"_sv, },
            { u"a,<>b,,c,"_sv, u"a,<>,,c,"_sv, u"a,<>,"_sv, u"a,<>"_sv, },
            { N, N, N, N, },
            { N, N, N, N, },
        },
        false,
    }, {
        {
            { u""_sv, u"1."_sv, u"1.5"_sv, u"1.5"_sv, },
            { u""_sv, u".5"_sv, u".5"_sv, u".5"_sv, },
            { u""_sv, u""_sv, u""_sv, u""_sv, },
            { u""_sv, u""_sv, u""_sv, u""_sv, },
        },
        { u"1.5"_sv, u".5"_sv, u""_sv, u""_sv, },
        { u""_sv, u"1"_sv, u"1.5"_sv, u"1.5"_sv, },
        { u""_sv, u"5"_sv, u"1.5"_sv, N, },
        u"1.5"_sv, u"1.5"_sv, u"1.5"_sv, u"1.5"_sv,
        { u"1.5"_sv, u"1.5"_sv, u"1.5"_sv, u"1.5"_sv, u"1.5"_sv, },
        { u"1.5"_sv, u"1.5"_sv, u"1.5"_sv, u"1.5"_sv, u"1.5"_sv, },
        u"1.5"_sv, u"1.5"_sv, u"1.5"_sv, u""_sv, u"1.5"_sv,
        u"1.5"_sv, u"1.5"_sv, u"1.5"_sv, u"1.5"_sv, {
            { u"1.5"_sv, u".5"_sv, u""_sv, u""_sv, },
            { u"1.5"_sv, u"1."_sv, u"1."_sv, u"1."_sv, },
            { u"1.5"_sv, u"1.5"_sv, u"1.5"_sv, u"1.5"_sv, },
            { u"1.5"_sv, u"1.5"_sv, u"1.5"_sv, u"1.5"_sv, },
        }, {
            { u"<>1.5"_sv, u"<>.5"_sv, u"<>"_sv, u"<>"_sv, },
            { u"1.<>5"_sv, u"1.<>"_sv, u"1.<>"_sv, u"1.<>"_sv, },
            { N, N, N, N, },
            { N, N, N, N, },
        },
        false,
    }, {
        {
            { u""_sv, u"  "_sv, u"  -42"_sv, u"  -42.25e1junk"_sv, },
            { u""_sv, u" -"_sv, u" -42."_sv, u" -42.25e1junk"_sv, },
            { u""_sv, u"42"_sv, u"42.25"_sv, u"42.25e1junk"_sv, },
            { u""_sv, u""_sv, u""_sv, u""_sv, },
        },
        { u"  -42.25e1junk"_sv, u" -42.25e1junk"_sv, u"42.25e1junk"_sv, u""_sv, },
        { u""_sv, u" "_sv, u"  -"_sv, u"  -42.25e1junk"_sv, },
        { u""_sv, u"k"_sv, u"unk"_sv, N, },
        u"  -42.25e1junk"_sv, u"  -42.25E1JUNK"_sv, u"  -42.25e1junk"_sv, u"  -42.25E1JUNK"_sv,
        { u"  -42.25e1junk"_sv, u"  -42.25e1junk"_sv, u"  -42.25e1junk"_sv, u"  -42.25e1junk"_sv, u"  -42.25e1junk"_sv, },
        { u"  -42.25E1JUNK"_sv, u"  -42.25E1JUNK"_sv, u"  -42.25E1JUNK"_sv, u"  -42.25E1JUNK"_sv, u"  -42.25E1JUNK"_sv, },
        u"-42.25e1junk"_sv, u"-42.25e1junk"_sv, u"-42.25e1junk"_sv, u"  "_sv, u"  -42.25e1junk"_sv,
        u"  -42.25e1junk"_sv, u"  -42.25e1junk"_sv, u"  -42.25e1junk"_sv, u"  -42.25e1junk"_sv, {
            { u"  -42.25e1junk"_sv, u" -42.25e1junk"_sv, u"2.25e1junk"_sv, u""_sv, },
            { u"  -42.25e1junk"_sv, u"  42.25e1junk"_sv, u"  25e1junk"_sv, u"  "_sv, },
            { u"  -42.25e1junk"_sv, u"  -42.25e1jnk"_sv, u"  -42.25e1j"_sv, u"  -42.25e1j"_sv, },
            { u"  -42.25e1junk"_sv, u"  -42.25e1junk"_sv, u"  -42.25e1junk"_sv, u"  -42.25e1junk"_sv, },
        }, {
            { u"<>  -42.25e1junk"_sv, u"<> -42.25e1junk"_sv, u"<>2.25e1junk"_sv, u"<>"_sv, },
            { u"  <>-42.25e1junk"_sv, u"  <>42.25e1junk"_sv, u"  <>25e1junk"_sv, u"  <>"_sv, },
            { u"  -42.25e1j<>unk"_sv, u"  -42.25e1j<>nk"_sv, u"  -42.25e1j<>"_sv, u"  -42.25e1j<>"_sv, },
            { N, N, N, N, },
        },
        false,
    }, {
        {
            { u""_sv, u"\xD83D\xDE00"_sv, u"\xD83D\xDE00 em"_sv, u"\xD83D\xDE00 emoji \xD83D\xDE00"_sv, },
            { u""_sv, u"\xDE00 "_sv, u"\xDE00 emo"_sv, u"\xDE00 emoji \xD83D\xDE00"_sv, },
            { u""_sv, u"em"_sv, u"emoji"_sv, u"emoji \xD83D\xDE00"_sv, },
            { u""_sv, u""_sv, u""_sv, u""_sv, },
        },
        { u"\xD83D\xDE00 emoji \xD83D\xDE00"_sv, u"\xDE00 emoji \xD83D\xDE00"_sv, u"emoji \xD83D\xDE00"_sv, u""_sv, },
        { u""_sv, u"\xD83D"_sv, u"\xD83D\xDE00 "_sv, u"\xD83D\xDE00 emoji \xD83D\xDE00"_sv, },
        { u""_sv, u"\xDE00"_sv, u" \xD83D\xDE00"_sv, N, },
        u"\xD83D\xDE00 emoji \xD83D\xDE00"_sv, u"\xD83D\xDE00 EMOJI \xD83D\xDE00"_sv, u"\xD83D\xDE00 emoji \xD83D\xDE00"_sv, u"\xD83D\xDE00 EMOJI \xD83D\xDE00"_sv,
        { u"\xD83D\xDE00 emoji \xD83D\xDE00"_sv, u"\xD83D\xDE00 emoji \xD83D\xDE00"_sv, u"\xD83D\xDE00 emoji \xD83D\xDE00"_sv, u"\xD83D\xDE00 emoji \xD83D\xDE00"_sv, u"\xD83D\xDE00 emoji \xD83D\xDE00"_sv, },
        { u"\xD83D\xDE00 EMOJI \xD83D\xDE00"_sv, u"\xD83D\xDE00 EMOJI \xD83D\xDE00"_sv, u"\xD83D\xDE00 EMOJ\x0130 \xD83D\xDE00"_sv, u"\xD83D\xDE00 EMOJI \xD83D\xDE00"_sv, u"\xD83D\xDE00 EMOJI \xD83D\xDE00"_sv, },
        u"\xD83D\xDE00 emoji \xD83D\xDE00"_sv, u"\xD83D\xDE00 emoji \xD83D\xDE00"_sv, u"\xD83D\xDE00" u"emoji\xD83D\xDE00"_sv, u"  "_sv, u"\xD83D\xDE00 emoji \xD83D\xDE00"_sv,
        u"\xD83D\xDE00 em0ji \xD83D\xDE00"_sv, u"\xD83D\xDE00 emOOji \xD83D\xDE00"_sv, u"\xD83D\xDE00 emoji \xD83D\xDE00"_sv, u"\xD83D\xDE00 emoji \xD83D\xDE00"_sv, {
            { u"\xD83D\xDE00 emoji \xD83D\xDE00"_sv, u"\xDE00 emoji \xD83D\xDE00"_sv, u"moji \xD83D\xDE00"_sv, u""_sv, },
            { u"\xD83D\xDE00 emoji \xD83D\xDE00"_sv, u"\xD83D\xDE00" u"emoji \xD83D\xDE00"_sv, u"\xD83D\xDE00ji \xD83D\xDE00"_sv, u"\xD83D\xDE00"_sv, },
            { u"\xD83D\xDE00 emoji \xD83D\xDE00"_sv, u"\xD83D\xDE00 emoji \xD83D\xDE00"_sv, u"\xD83D\xDE00 emoji \xD83D\xDE00"_sv, u"\xD83D\xDE00 emoji \xD83D\xDE00"_sv, },
            { u"\xD83D\xDE00 emoji \xD83D\xDE00"_sv, u"\xD83D\xDE00 emoji \xD83D\xDE00"_sv, u"\xD83D\xDE00 emoji \xD83D\xDE00"_sv, u"\xD83D\xDE00 emoji \xD83D\xDE00"_sv, },
        }, {
            { u"<>\xD83D\xDE00 emoji \xD83D\xDE00"_sv, u"<>\xDE00 emoji \xD83D\xDE00"_sv, u"<>moji \xD83D\xDE00"_sv, u"<>"_sv, },
            { u"\xD83D\xDE00<> emoji \xD83D\xDE00"_sv, u"\xD83D\xDE00<>emoji \xD83D\xDE00"_sv, u"\xD83D\xDE00<>ji \xD83D\xDE00"_sv, u"\xD83D\xDE00<>"_sv, },
            { u"\xD83D\xDE00 emoji \xD83D\xDE00<>"_sv, u"\xD83D\xDE00 emoji \xD83D\xDE00<>"_sv, u"\xD83D\xDE00 emoji \xD83D\xDE00<>"_sv, u"\xD83D\xDE00 emoji \xD83D\xDE00<>"_sv, },
            { N, N, N, N, },
        },
        false,
    }, {
        {
            { u""_sv, u"lo"_sv, u"lower"_sv, u"lowercase only"_sv, },
            { u""_sv, u"ow"_sv, u"owerc"_sv, u"owercase only"_sv, },
            { u""_sv, u"er"_sv, u"ercas"_sv, u"ercase only"_sv, },
            { u""_sv, u""_sv, u""_sv, u""_sv, },
        },
        { u"lowercase only"_sv, u"owercase only"_sv, u"ercase only"_sv, u""_sv, },
        { u""_sv, u"l"_sv, u"low"_sv, u"lowercase only"_sv, },
        { u""_sv, u"y"_sv, u"nly"_sv, N, },
        u"lowercase only"_sv, u"LOWERCASE ONLY"_sv, u"lowercase only"_sv, u"LOWERCASE ONLY"_sv,
        { u"lowercase only"_sv, u"lowercase only"_sv, u"lowercase only"_sv, u"lowercase only"_sv, u"lowercase only"_sv, },
        { u"LOWERCASE ONLY"_sv, u"LOWERCASE ONLY"_sv, u"LOWERCASE ONLY"_sv, u"LOWERCASE ONLY"_sv, u"LOWERCASE ONLY"_sv, },
        u"lowercase only"_sv, u"lowercase only"_sv, u"lowercaseonly"_sv, u" "_sv, u"lowercase only"_sv,
        u"l0wercase 0nly"_sv, u"lOOwercase OOnly"_sv, u"\x00E9\x0100owercase on\x00E9\x0100y"_sv, u"lowercase only"_sv, {
            { u"lowercase only"_sv, u"owercase only"_sv, u"rcase only"_sv, u""_sv, },
            { u"lowercase only"_sv, u"loercase only"_sv, u"loase only"_sv, u"lo"_sv, },
            { u"lowercase only"_sv, u"lowercase oly"_sv, u"lowercase o"_sv, u"lowercase o"_sv, },
            { u"lowercase only"_sv, u"lowercase only"_sv, u"lowercase only"_sv, u"lowercase only"_sv, },
        }, {
            { u"<>lowercase only"_sv, u"<>owercase only"_sv, u"<>rcase only"_sv, u"<>"_sv, },
            { u"lo<>wercase only"_sv, u"lo<>ercase only"_sv, u"lo<>ase only"_sv, u"lo<>"_sv, },
            { u"lowercase o<>nly"_sv, u"lowercase o<>ly"_sv, u"lowercase o<>"_sv, u"lowercase o<>"_sv, },
            { N, N, N, N, },
        },
        false,
    }, {
        {
            { u""_sv, u"UP"_sv, u"UPPER"_sv, u"UPPERCASE ONLY"_sv, },
            { u""_sv, u"PP"_sv, u"PPERC"_sv, u"PPERCASE ONLY"_sv, },
            { u""_sv, u"ER"_sv, u"ERCAS"_sv, u"ERCASE ONLY"_sv, },
            { u""_sv, u""_sv, u""_sv, u""_sv, },
        },
        { u"UPPERCASE ONLY"_sv, u"PPERCASE ONLY"_sv, u"ERCASE ONLY"_sv, u""_sv, },
        { u""_sv, u"U"_sv, u"UPP"_sv, u"UPPERCASE ONLY"_sv, },
        { u""_sv, u"Y"_sv, u"NLY"_sv, N, },
        u"uppercase only"_sv, u"UPPERCASE ONLY"_sv, u"uppercase only"_sv, u"UPPERCASE ONLY"_sv,
        { u"uppercase only"_sv, u"uppercase only"_sv, u"uppercase only"_sv, u"uppercase only"_sv, u"uppercase only"_sv, },
        { u"UPPERCASE ONLY"_sv, u"UPPERCASE ONLY"_sv, u"UPPERCASE ONLY"_sv, u"UPPERCASE ONLY"_sv, u"UPPERCASE ONLY"_sv, },
        u"UPPERCASE ONLY"_sv, u"UPPERCASE ONLY"_sv, u"UPPERCASEONLY"_sv, u" "_sv, u"uppercase only"_sv,
        u"UPPERCASE ONLY"_sv, u"UPPERCASE ONLY"_sv, u"UPPERCASE ONLY"_sv, u"UPPERCASE ONLY"_sv, {
            { u"UPPERCASE ONLY"_sv, u"PPERCASE ONLY"_sv, u"RCASE ONLY"_sv, u""_sv, },
            { u"UPPERCASE ONLY"_sv, u"UPERCASE ONLY"_sv, u"UPASE ONLY"_sv, u"UP"_sv, },
            { u"UPPERCASE ONLY"_sv, u"UPPERCASE OLY"_sv, u"UPPERCASE O"_sv, u"UPPERCASE O"_sv, },
            { u"UPPERCASE ONLY"_sv, u"UPPERCASE ONLY"_sv, u"UPPERCASE ONLY"_sv, u"UPPERCASE ONLY"_sv, },
        }, {
            { u"<>UPPERCASE ONLY"_sv, u"<>PPERCASE ONLY"_sv, u"<>RCASE ONLY"_sv, u"<>"_sv, },
            { u"UP<>PERCASE ONLY"_sv, u"UP<>ERCASE ONLY"_sv, u"UP<>ASE ONLY"_sv, u"UP<>"_sv, },
            { u"UPPERCASE O<>NLY"_sv, u"UPPERCASE O<>LY"_sv, u"UPPERCASE O<>"_sv, u"UPPERCASE O<>"_sv, },
            { N, N, N, N, },
        },
        false,
    },
};

struct AtomCaseConversion {
    ExpectedString lowercase;
    ExpectedString uppercase;
};

inline const std::vector<AtomCaseConversion> atomCaseConversion {
    { N, N },
    { u""_sv, u""_sv },
    { u"hello, world"_sv, u"HELLO, WORLD"_sv },
    { u"caf\x00E9 cr\x00E8me \x00C9t\x00E9"_sv, u"CAF\x00E9 CR\x00E8ME \x00C9T\x00E9"_sv },
    { u"\x0421\x0442\x0440\x043E\x043A\x0430 hello \x00E9 world"_sv, u"\x0421\x0442\x0440\x043E\x043A\x0430 HELLO \x00E9 WORLD"_sv },
    { u"atomic hello world"_sv, u"ATOMIC HELLO WORLD"_sv },
    { u"\x0130stanbul istanbul istanbul"_sv, u"\x0130STANBUL ISTANBUL ISTANBUL"_sv },
    { u"  leading and trailing \x0009 whitespace \x000A "_sv, u"  LEADING AND TRAILING \x0009 WHITESPACE \x000A "_sv },
    { u"a,b,,c,"_sv, u"A,B,,C,"_sv },
    { u"1.5"_sv, u"1.5"_sv },
    { u"  -42.25e1junk"_sv, u"  -42.25E1JUNK"_sv },
    { u"\xD83D\xDE00 emoji \xD83D\xDE00"_sv, u"\xD83D\xDE00 EMOJI \xD83D\xDE00"_sv },
    { u"lowercase only"_sv, u"LOWERCASE ONLY"_sv },
    { u"uppercase only"_sv, u"UPPERCASE ONLY"_sv },
};

inline constexpr char16_t splitCharacters[] { u',', u' ', u'l', u'x' };
inline constexpr std::u16string_view splitStrings[] { u","_sv, u", "_sv, u"ll"_sv, u"nothing"_sv };

struct Split {
    std::vector<ExpectedString> byCharacter[4];
    std::vector<ExpectedString> byCharacterAllowingEmptyEntries[4];
    std::vector<ExpectedString> byString[4];
    std::vector<ExpectedString> byStringAllowingEmptyEntries[4];
};

inline const std::vector<Split> split {
    {
        {
            { },
            { },
            { },
            { },
        }, {
            { u""_sv },
            { u""_sv },
            { u""_sv },
            { u""_sv },
        }, {
            { },
            { },
            { },
            { },
        }, {
            { N },
            { N },
            { N },
            { N },
        },
    }, {
        {
            { },
            { },
            { },
            { },
        }, {
            { u""_sv },
            { u""_sv },
            { u""_sv },
            { u""_sv },
        }, {
            { },
            { },
            { },
            { },
        }, {
            { u""_sv },
            { u""_sv },
            { u""_sv },
            { u""_sv },
        },
    }, {
        {
            { u"Hello"_sv, u" World"_sv },
            { u"Hello,"_sv, u"World"_sv },
            { u"He"_sv, u"o, Wor"_sv, u"d"_sv },
            { u"Hello, World"_sv },
        }, {
            { u"Hello"_sv, u" World"_sv },
            { u"Hello,"_sv, u"World"_sv },
            { u"He"_sv, u""_sv, u"o, Wor"_sv, u"d"_sv },
            { u"Hello, World"_sv },
        }, {
            { u"Hello"_sv, u" World"_sv },
            { u"Hello"_sv, u"World"_sv },
            { u"He"_sv, u"o, World"_sv },
            { u"Hello, World"_sv },
        }, {
            { u"Hello"_sv, u" World"_sv },
            { u"Hello"_sv, u"World"_sv },
            { u"He"_sv, u"o, World"_sv },
            { u"Hello, World"_sv },
        },
    }, {
        {
            { u"Caf\x00E9 cr\x00E8me \x00C9t\x00E9"_sv },
            { u"Caf\x00E9"_sv, u"cr\x00E8me"_sv, u"\x00C9t\x00E9"_sv },
            { u"Caf\x00E9 cr\x00E8me \x00C9t\x00E9"_sv },
            { u"Caf\x00E9 cr\x00E8me \x00C9t\x00E9"_sv },
        }, {
            { u"Caf\x00E9 cr\x00E8me \x00C9t\x00E9"_sv },
            { u"Caf\x00E9"_sv, u"cr\x00E8me"_sv, u"\x00C9t\x00E9"_sv },
            { u"Caf\x00E9 cr\x00E8me \x00C9t\x00E9"_sv },
            { u"Caf\x00E9 cr\x00E8me \x00C9t\x00E9"_sv },
        }, {
            { u"Caf\x00E9 cr\x00E8me \x00C9t\x00E9"_sv },
            { u"Caf\x00E9 cr\x00E8me \x00C9t\x00E9"_sv },
            { u"Caf\x00E9 cr\x00E8me \x00C9t\x00E9"_sv },
            { u"Caf\x00E9 cr\x00E8me \x00C9t\x00E9"_sv },
        }, {
            { u"Caf\x00E9 cr\x00E8me \x00C9t\x00E9"_sv },
            { u"Caf\x00E9 cr\x00E8me \x00C9t\x00E9"_sv },
            { u"Caf\x00E9 cr\x00E8me \x00C9t\x00E9"_sv },
            { u"Caf\x00E9 cr\x00E8me \x00C9t\x00E9"_sv },
        },
    }, {
        {
            { u"\x0421\x0442\x0440\x043E\x043A\x0430 Hello \x00E9 World"_sv },
            { u"\x0421\x0442\x0440\x043E\x043A\x0430"_sv, u"Hello"_sv, u"\x00E9"_sv, u"World"_sv },
            { u"\x0421\x0442\x0440\x043E\x043A\x0430 He"_sv, u"o \x00E9 Wor"_sv, u"d"_sv },
            { u"\x0421\x0442\x0440\x043E\x043A\x0430 Hello \x00E9 World"_sv },
        }, {
            { u"\x0421\x0442\x0440\x043E\x043A\x0430 Hello \x00E9 World"_sv },
            { u"\x0421\x0442\x0440\x043E\x043A\x0430"_sv, u"Hello"_sv, u"\x00E9"_sv, u"World"_sv },
            { u"\x0421\x0442\x0440\x043E\x043A\x0430 He"_sv, u""_sv, u"o \x00E9 Wor"_sv, u"d"_sv },
            { u"\x0421\x0442\x0440\x043E\x043A\x0430 Hello \x00E9 World"_sv },
        }, {
            { u"\x0421\x0442\x0440\x043E\x043A\x0430 Hello \x00E9 World"_sv },
            { u"\x0421\x0442\x0440\x043E\x043A\x0430 Hello \x00E9 World"_sv },
            { u"\x0421\x0442\x0440\x043E\x043A\x0430 He"_sv, u"o \x00E9 World"_sv },
            { u"\x0421\x0442\x0440\x043E\x043A\x0430 Hello \x00E9 World"_sv },
        }, {
            { u"\x0421\x0442\x0440\x043E\x043A\x0430 Hello \x00E9 World"_sv },
            { u"\x0421\x0442\x0440\x043E\x043A\x0430 Hello \x00E9 World"_sv },
            { u"\x0421\x0442\x0440\x043E\x043A\x0430 He"_sv, u"o \x00E9 World"_sv },
            { u"\x0421\x0442\x0440\x043E\x043A\x0430 Hello \x00E9 World"_sv },
        },
    }, {
        {
            { u"Atomic Hello World"_sv },
            { u"Atomic"_sv, u"Hello"_sv, u"World"_sv },
            { u"Atomic He"_sv, u"o Wor"_sv, u"d"_sv },
            { u"Atomic Hello World"_sv },
        }, {
            { u"Atomic Hello World"_sv },
            { u"Atomic"_sv, u"Hello"_sv, u"World"_sv },
            { u"Atomic He"_sv, u""_sv, u"o Wor"_sv, u"d"_sv },
            { u"Atomic Hello World"_sv },
        }, {
            { u"Atomic Hello World"_sv },
            { u"Atomic Hello World"_sv },
            { u"Atomic He"_sv, u"o World"_sv },
            { u"Atomic Hello World"_sv },
        }, {
            { u"Atomic Hello World"_sv },
            { u"Atomic Hello World"_sv },
            { u"Atomic He"_sv, u"o World"_sv },
            { u"Atomic Hello World"_sv },
        },
    }, {
        {
            { u"\x0130stanbul ISTANBUL istanbul"_sv },
            { u"\x0130stanbul"_sv, u"ISTANBUL"_sv, u"istanbul"_sv },
            { u"\x0130stanbu"_sv, u" ISTANBUL istanbu"_sv },
            { u"\x0130stanbul ISTANBUL istanbul"_sv },
        }, {
            { u"\x0130stanbul ISTANBUL istanbul"_sv },
            { u"\x0130stanbul"_sv, u"ISTANBUL"_sv, u"istanbul"_sv },
            { u"\x0130stanbu"_sv, u" ISTANBUL istanbu"_sv, u""_sv },
            { u"\x0130stanbul ISTANBUL istanbul"_sv },
        }, {
            { u"\x0130stanbul ISTANBUL istanbul"_sv },
            { u"\x0130stanbul ISTANBUL istanbul"_sv },
            { u"\x0130stanbul ISTANBUL istanbul"_sv },
            { u"\x0130stanbul ISTANBUL istanbul"_sv },
        }, {
            { u"\x0130stanbul ISTANBUL istanbul"_sv },
            { u"\x0130stanbul ISTANBUL istanbul"_sv },
            { u"\x0130stanbul ISTANBUL istanbul"_sv },
            { u"\x0130stanbul ISTANBUL istanbul"_sv },
        },
    }, {
        {
            { u"  Leading and trailing \x0009 whitespace \x000A "_sv },
            { u"Leading"_sv, u"and"_sv, u"trailing"_sv, u"\x0009"_sv, u"whitespace"_sv, u"\x000A"_sv },
            { u"  Leading and trai"_sv, u"ing \x0009 whitespace \x000A "_sv },
            { u"  Leading and trailing \x0009 whitespace \x000A "_sv },
        }, {
            { u"  Leading and trailing \x0009 whitespace \x000A "_sv },
            { u""_sv, u""_sv, u"Leading"_sv, u"and"_sv, u"trailing"_sv, u"\x0009"_sv, u"whitespace"_sv, u"\x000A"_sv, u""_sv },
            { u"  Leading and trai"_sv, u"ing \x0009 whitespace \x000A "_sv },
            { u"  Leading and trailing \x0009 whitespace \x000A "_sv },
        }, {
            { u"  Leading and trailing \x0009 whitespace \x000A "_sv },
            { u"  Leading and trailing \x0009 whitespace \x000A "_sv },
            { u"  Leading and trailing \x0009 whitespace \x000A "_sv },
            { u"  Leading and trailing \x0009 whitespace \x000A "_sv },
        }, {
            { u"  Leading and trailing \x0009 whitespace \x000A "_sv },
            { u"  Leading and trailing \x0009 whitespace \x000A "_sv },
            { u"  Leading and trailing \x0009 whitespace \x000A "_sv },
            { u"  Leading and trailing \x0009 whitespace \x000A "_sv },
        },
    }, {
        {
            { u"a"_sv, u"b"_sv, u"c"_sv },
            { u"a,b,,c,"_sv },
            { u"a,b,,c,"_sv },
            { u"a,b,,c,"_sv },
        }, {
            { u"a"_sv, u"b"_sv, u""_sv, u"c"_sv, u""_sv },
            { u"a,b,,c,"_sv },
            { u"a,b,,c,"_sv },
            { u"a,b,,c,"_sv },
        }, {
            { u"a"_sv, u"b"_sv, u"c"_sv },
            { u"a,b,,c,"_sv },
            { u"a,b,,c,"_sv },
            { u"a,b,,c,"_sv },
        }, {
            { u"a"_sv, u"b"_sv, u""_sv, u"c"_sv, u""_sv },
            { u"a,b,,c,"_sv },
            { u"a,b,,c,"_sv },
            { u"a,b,,c,"_sv },
        },
    }, {
        {
            { u"1.5"_sv },
            { u"1.5"_sv },
            { u"1.5"_sv },
            { u"1.5"_sv },
        }, {
            { u"1.5"_sv },
            { u"1.5"_sv },
            { u"1.5"_sv },
            { u"1.5"_sv },
        }, {
            { u"1.5"_sv },
            { u"1.5"_sv },
            { u"1.5"_sv },
            { u"1.5"_sv },
        }, {
            { u"1.5"_sv },
            { u"1.5"_sv },
            { u"1.5"_sv },
            { u"1.5"_sv },
        },
    }, {
        {
            { u"  -42.25e1junk"_sv },
            { u"-42.25e1junk"_sv },
            { u"  -42.25e1junk"_sv },
            { u"  -42.25e1junk"_sv },
        }, {
            { u"  -42.25e1junk"_sv },
            { u""_sv, u""_sv, u"-42.25e1junk"_sv },
            { u"  -42.25e1junk"_sv },
            { u"  -42.25e1junk"_sv },
        }, {
            { u"  -42.25e1junk"_sv },
            { u"  -42.25e1junk"_sv },
            { u"  -42.25e1junk"_sv },
            { u"  -42.25e1junk"_sv },
        }, {
            { u"  -42.25e1junk"_sv },
            { u"  -42.25e1junk"_sv },
            { u"  -42.25e1junk"_sv },
            { u"  -42.25e1junk"_sv },
        },
    }, {
        {
            { u"\xD83D\xDE00 emoji \xD83D\xDE00"_sv },
            { u"\xD83D\xDE00"_sv, u"emoji"_sv, u"\xD83D\xDE00"_sv },
            { u"\xD83D\xDE00 emoji \xD83D\xDE00"_sv },
            { u"\xD83D\xDE00 emoji \xD83D\xDE00"_sv },
        }, {
            { u"\xD83D\xDE00 emoji \xD83D\xDE00"_sv },
            { u"\xD83D\xDE00"_sv, u"emoji"_sv, u"\xD83D\xDE00"_sv },
            { u"\xD83D\xDE00 emoji \xD83D\xDE00"_sv },
            { u"\xD83D\xDE00 emoji \xD83D\xDE00"_sv },
        }, {
            { u"\xD83D\xDE00 emoji \xD83D\xDE00"_sv },
            { u"\xD83D\xDE00 emoji \xD83D\xDE00"_sv },
            { u"\xD83D\xDE00 emoji \xD83D\xDE00"_sv },
            { u"\xD83D\xDE00 emoji \xD83D\xDE00"_sv },
        }, {
            { u"\xD83D\xDE00 emoji \xD83D\xDE00"_sv },
            { u"\xD83D\xDE00 emoji \xD83D\xDE00"_sv },
            { u"\xD83D\xDE00 emoji \xD83D\xDE00"_sv },
            { u"\xD83D\xDE00 emoji \xD83D\xDE00"_sv },
        },
    }, {
        {
            { u"lowercase only"_sv },
            { u"lowercase"_sv, u"only"_sv },
            { u"owercase on"_sv, u"y"_sv },
            { u"lowercase only"_sv },
        }, {
            { u"lowercase only"_sv },
            { u"lowercase"_sv, u"only"_sv },
            { u""_sv, u"owercase on"_sv, u"y"_sv },
            { u"lowercase only"_sv },
        }, {
            { u"lowercase only"_sv },
            { u"lowercase only"_sv },
            { u"lowercase only"_sv },
            { u"lowercase only"_sv },
        }, {
            { u"lowercase only"_sv },
            { u"lowercase only"_sv },
            { u"lowercase only"_sv },
            { u"lowercase only"_sv },
        },
    }, {
        {
            { u"UPPERCASE ONLY"_sv },
            { u"UPPERCASE"_sv, u"ONLY"_sv },
            { u"UPPERCASE ONLY"_sv },
            { u"UPPERCASE ONLY"_sv },
        }, {
            { u"UPPERCASE ONLY"_sv },
            { u"UPPERCASE"_sv, u"ONLY"_sv },
            { u"UPPERCASE ONLY"_sv },
            { u"UPPERCASE ONLY"_sv },
        }, {
            { u"UPPERCASE ONLY"_sv },
            { u"UPPERCASE ONLY"_sv },
            { u"UPPERCASE ONLY"_sv },
            { u"UPPERCASE ONLY"_sv },
        }, {
            { u"UPPERCASE ONLY"_sv },
            { u"UPPERCASE ONLY"_sv },
            { u"UPPERCASE ONLY"_sv },
            { u"UPPERCASE ONLY"_sv },
        },
    },
};

inline const std::vector<ExpectedString> numberParsingExtraInputs { u"3.14"_sv, u"  2.5  "_sv, u"1e400"_sv, u"nan"_sv, u"-0"_sv, u"12abc"_sv };

struct NumberParsing {
    double toDouble;
    bool toDoubleOK;
    float toFloat;
    bool toFloatOK;
};

inline const std::vector<NumberParsing> numberParsing {
    { 0x0p+0, false, static_cast<float>(0x0p+0), false },
    { 0x0p+0, false, static_cast<float>(0x0p+0), false },
    { 0x0p+0, false, static_cast<float>(0x0p+0), false },
    { 0x0p+0, false, static_cast<float>(0x0p+0), false },
    { 0x0p+0, false, static_cast<float>(0x0p+0), false },
    { 0x0p+0, false, static_cast<float>(0x0p+0), false },
    { 0x0p+0, false, static_cast<float>(0x0p+0), false },
    { 0x0p+0, false, static_cast<float>(0x0p+0), false },
    { 0x0p+0, false, static_cast<float>(0x0p+0), false },
    { 0x1.8p+0, true, static_cast<float>(0x1.8p+0), true },
    { -0x1.a68p+8, false, static_cast<float>(-0x1.a68p+8), false },
    { 0x0p+0, false, static_cast<float>(0x0p+0), false },
    { 0x0p+0, false, static_cast<float>(0x0p+0), false },
    { 0x0p+0, false, static_cast<float>(0x0p+0), false },
    { 0x1.91eb851eb851fp+1, true, static_cast<float>(0x1.91eb86p+1), true },
    { 0x1.4p+1, false, static_cast<float>(0x1.4p+1), false },
    { std::numeric_limits<double>::infinity(), true, static_cast<float>(std::numeric_limits<double>::infinity()), true },
    { 0x0p+0, false, static_cast<float>(0x0p+0), false },
    { -0x0p+0, true, static_cast<float>(-0x0p+0), true },
    { 0x1.8p+3, false, static_cast<float>(0x1.8p+3), false },
};

inline constexpr bool isolatedCopyOfEmptyStringIsSame = true;

// Row a, column b; '1' is true. b is an isolated copy, so only isSameImpl depends on identity.
struct Equality {
    std::string_view equal;
    std::string_view viewsEqual;
    std::string_view equalIgnoringNullity;
    std::string_view equalIgnoringASCIICase;
    std::string_view viewsEqualIgnoringASCIICase;
    bool equalsHelloWorld;
    bool equalsEmptyLiteral;
    bool equalsHelloWorldIgnoringASCIICase;
    bool equalsLowercaseOnlyLetters;
    bool startsWithHelloLetters;
    bool equalsOwnSpan;
};

inline const std::vector<Equality> equality {
    { "10000000000000"_sv, "11000000000000"_sv, "11000000000000"_sv, "10000000000000"_sv, "11000000000000"_sv, false, false, false, false, false, true },
    { "01000000000000"_sv, "11000000000000"_sv, "11000000000000"_sv, "01000000000000"_sv, "11000000000000"_sv, false, true, false, false, false, true },
    { "00100000000000"_sv, "00100000000000"_sv, "00100000000000"_sv, "00100000000000"_sv, "00100000000000"_sv, true, false, true, false, true, true },
    { "00010000000000"_sv, "00010000000000"_sv, "00010000000000"_sv, "00010000000000"_sv, "00010000000000"_sv, false, false, false, false, false, true },
    { "00001000000000"_sv, "00001000000000"_sv, "00001000000000"_sv, "00001000000000"_sv, "00001000000000"_sv, false, false, false, false, false, true },
    { "00000100000000"_sv, "00000100000000"_sv, "00000100000000"_sv, "00000100000000"_sv, "00000100000000"_sv, false, false, false, false, false, true },
    { "00000010000000"_sv, "00000010000000"_sv, "00000010000000"_sv, "00000010000000"_sv, "00000010000000"_sv, false, false, false, false, false, true },
    { "00000001000000"_sv, "00000001000000"_sv, "00000001000000"_sv, "00000001000000"_sv, "00000001000000"_sv, false, false, false, false, false, true },
    { "00000000100000"_sv, "00000000100000"_sv, "00000000100000"_sv, "00000000100000"_sv, "00000000100000"_sv, false, false, false, false, false, true },
    { "00000000010000"_sv, "00000000010000"_sv, "00000000010000"_sv, "00000000010000"_sv, "00000000010000"_sv, false, false, false, false, false, true },
    { "00000000001000"_sv, "00000000001000"_sv, "00000000001000"_sv, "00000000001000"_sv, "00000000001000"_sv, false, false, false, false, false, true },
    { "00000000000100"_sv, "00000000000100"_sv, "00000000000100"_sv, "00000000000100"_sv, "00000000000100"_sv, false, false, false, false, false, true },
    { "00000000000010"_sv, "00000000000010"_sv, "00000000000010"_sv, "00000000000010"_sv, "00000000000010"_sv, false, false, false, true, false, true },
    { "00000000000001"_sv, "00000000000001"_sv, "00000000000001"_sv, "00000000000001"_sv, "00000000000001"_sv, false, false, false, false, false, true },
};

inline const std::vector<unsigned> computedHashes { 82610334U, 82610334U, 723739326U, 4242217545U, 3747914500U, 3495704424U, 2645115550U, 218286130U, 369036763U, 3023838179U, 2193473126U, 872147972U, 1573813558U, 3270581170U, };

} // namespace TestWebKitAPI::StringImplFunctionsExpectations
