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

#include "config.h"

#include "Helpers/Test.h"
#include <WebCore/UserContentURLPattern.h>
#include <WebCore/UserScript.h>
#include <WebCore/UserStyleSheet.h>
#include <array>
#include <wtf/NeverDestroyed.h>
#include <wtf/UniqueRef.h>
#include <wtf/text/MakeString.h>
#include <wtf/text/StringBuilder.h>
#include <wtf/text/WTFString.h>

namespace TestWebKitAPI {

using WebCore::UserContentMatchParentFrame;
using WebCore::UserContentURLPatternIndex;
using WebCore::UserScript;
using WebCore::UserStyleSheet;

static bool matches(Vector<String> allowlist, Vector<String> blocklist, const URL& url)
{
    return makeUniqueRef<UserScript>("1"_s, URL { }, WTF::move(allowlist), WTF::move(blocklist))->matchesURL(url);
}

static bool matches(Vector<String> allowlist, Vector<String> blocklist, ASCIILiteral url)
{
    return matches(WTF::move(allowlist), WTF::move(blocklist), URL { url });
}

// Exponential, but obviously correct.
static bool referenceWildcardMatch(StringView pattern, StringView string)
{
    if (pattern.isEmpty())
        return string.isEmpty();
    if (pattern[0] == '*')
        return referenceWildcardMatch(pattern.substring(1), string) || (!string.isEmpty() && referenceWildcardMatch(pattern, string.substring(1)));
    return !string.isEmpty() && pattern[0] == string[0] && referenceWildcardMatch(pattern.substring(1), string.substring(1));
}

static Vector<String> allStrings(unsigned maximumLength)
{
    Vector<String> strings { emptyString() };
    for (size_t i = 0; i < strings.size(); ++i) {
        if (strings[i].length() == maximumLength)
            continue;
        for (auto character : { 'a', 'b', '*' })
            strings.append(makeString(strings[i], character));
    }
    return strings;
}

TEST(UserContentURLPattern, WildcardMatchingAgreesWithBacktracking)
{
    auto strings = allStrings(5);
    for (auto& pattern : strings) {
        for (auto& string : strings)
            EXPECT_EQ(WebCore::matchesWildcardPattern(pattern, string), referenceWildcardMatch(pattern, string)) << "pattern \"" << pattern << "\" string \"" << string << "\"";
    }

    auto nonLatin1 = String::fromUTF8("/中文/é.html");
    EXPECT_TRUE(WebCore::matchesWildcardPattern(String::fromUTF8("/中*é*"), nonLatin1));
    EXPECT_TRUE(WebCore::matchesWildcardPattern("/*.html"_s, nonLatin1));
    EXPECT_FALSE(WebCore::matchesWildcardPattern(String::fromUTF8("/*中"), nonLatin1));
}

TEST(UserContentURLPattern, ManyWildcardsDoNotBacktrackExponentially)
{
    StringBuilder pattern;
    for (unsigned i = 0; i < 30; ++i)
        pattern.append("*a"_s);
    pattern.append("*b"_s);

    StringBuilder string;
    for (unsigned i = 0; i < 10000; ++i)
        string.append('a');

    EXPECT_FALSE(WebCore::matchesWildcardPattern(pattern.toString(), string.toString()));
    string.append('b');
    EXPECT_TRUE(WebCore::matchesWildcardPattern(pattern.toString(), string.toString()));
}

TEST(UserContentURLPattern, AllowlistAndBlocklist)
{
    EXPECT_TRUE(matches({ }, { }, "https://example.com/"_s));
    EXPECT_TRUE(matches({ "https://example.com/*"_s }, { }, "https://example.com"_s));
    EXPECT_TRUE(matches({ "https://other.test/*"_s, "https://example.com/*"_s }, { }, "https://EXAMPLE.com/path"_s));
    EXPECT_FALSE(matches({ "https://other.test/*"_s }, { }, "https://example.com/"_s));
    EXPECT_FALSE(matches({ "https://example.com/*"_s }, { "*://*/blocked*"_s }, "https://example.com/blocked/page"_s));
    EXPECT_FALSE(matches({ }, { "*://*/*"_s }, "https://example.com/"_s));
    EXPECT_TRUE(matches({ }, { "*://*/*"_s }, "about:blank"_s));

    // An allowlist with only invalid patterns matches nothing, unlike an empty one.
    EXPECT_FALSE(matches({ "not a pattern"_s }, { }, "https://example.com/"_s));
}

static UserContentURLPatternIndex makeIndex(const Vector<Vector<String>>& allowlists)
{
    UserContentURLPatternIndex index;
    for (auto& allowlist : allowlists)
        index.append(allowlist, UserContentMatchParentFrame::Never);
    return index;
}

static Vector<unsigned> candidates(const UserContentURLPatternIndex& index, std::initializer_list<ASCIILiteral> urlStrings)
{
    Vector<URL> urls;
    for (auto urlString : urlStrings)
        urls.append(URL { urlString });
    return index.candidates(urls.span());
}

static const Vector<Vector<String>>& indexedAllowlists()
{
    static NeverDestroyed<Vector<Vector<String>>> allowlists = Vector<Vector<String>> {
        { },
        { "https://example.com/*"_s },
        { "*://*.example.com/*"_s },
        { "https://WWW.EXAMPLE.COM/*"_s },
        { "file:///*"_s },
        { "*://*/*"_s },
        { "not a pattern"_s },
        { "https://a.b.example.com/*"_s, "https://other.test/x*"_s, "https://other.test/*"_s },
        { "https://[::1]/*"_s },
        { "*://*.com/*"_s },
        { "test-scheme://ABCDEF/*"_s },
        { "https://dot.test./*"_s },
        { "*://*.0.0.1/*"_s },
        { "file://localhost/*"_s },
    };
    return allowlists;
}

TEST(UserContentURLPatternIndex, Candidates)
{
    auto index = makeIndex(indexedAllowlists());

    // Patterns that aren't tied to a host are always candidates.
    EXPECT_EQ(candidates(index, { "https://unrelated.test/"_s }), (Vector<unsigned> { 0, 4, 5, 13 }));
    EXPECT_EQ(candidates(index, { "https://example.com/"_s }), (Vector<unsigned> { 0, 1, 2, 4, 5, 9, 13 }));
    EXPECT_EQ(candidates(index, { "https://a.b.EXAMPLE.com/"_s }), (Vector<unsigned> { 0, 1, 2, 4, 5, 7, 9, 13 }));
    EXPECT_EQ(candidates(index, { "https://www.example.com/"_s }), (Vector<unsigned> { 0, 1, 2, 3, 4, 5, 9, 13 }));
    EXPECT_EQ(candidates(index, { "https://other.test/"_s }), (Vector<unsigned> { 0, 4, 5, 7, 13 }));
    EXPECT_EQ(candidates(index, { "https://[::1]:8443/"_s }), (Vector<unsigned> { 0, 4, 5, 8, 13 }));
    EXPECT_EQ(candidates(index, { "test-scheme://abcdef/"_s }), (Vector<unsigned> { 0, 4, 5, 10, 13 }));
    EXPECT_EQ(candidates(index, { "file:///tmp/file.html"_s }), (Vector<unsigned> { 0, 4, 5, 13 }));
    EXPECT_EQ(candidates(index, { "about:blank"_s }), (Vector<unsigned> { 0, 4, 5, 13 }));

    // Documents that match their parent's URL are looked up by both.
    EXPECT_EQ(candidates(index, { "about:blank"_s, "https://other.test/"_s }), (Vector<unsigned> { 0, 4, 5, 7, 13 }));
}

TEST(UserContentURLPatternIndex, NeverMissesAMatch)
{
    auto& allowlists = indexedAllowlists();
    auto index = makeIndex(allowlists);

    static constexpr std::array urlStrings { "https://example.com/"_s, "http://sub.example.com/x"_s, "https://www.example.com/"_s, "HTTPS://WWW.EXAMPLE.COM/"_s,
        "https://a.b.example.com/"_s, "https://other.test/x"_s, "https://[::1]/"_s, "test-scheme://abcdef/"_s, "test-scheme://AbCdEf/"_s,
        "https://dot.test./"_s, "https://dot.test/"_s, "http://127.0.0.1/"_s, "file:///tmp/a"_s, "file://localhost/tmp/a"_s,
        "about:blank"_s, "data:text/html,x"_s, "https://notexample.com/"_s, "https://com/"_s, ""_s };
    for (auto urlString : urlStrings) {
        URL url { urlString };
        auto positions = index.candidates(std::span { &url, 1 });
        for (unsigned i = 0; i < allowlists.size(); ++i) {
            if (matches(allowlists[i], { }, url))
                EXPECT_TRUE(positions.contains(i)) << "item " << i << " for " << urlString.characters();
        }
    }
}

// Each call returns a new StringImpl with the same characters.
static String newString(ASCIILiteral characters)
{
    return String::fromUTF8(characters.characters());
}

TEST(UserContentURLPattern, UserScriptCopiesAndMovesKeepTheSourceInterned)
{
    auto literal = "// UserScriptCopiesAndMovesKeepTheSourceInterned"_s;
    auto original = makeUniqueRef<UserScript>(newString(literal), URL { }, Vector<String> { "https://example.com/*"_s });

    {
        auto copy = makeUniqueRef<UserScript>(original.get());
        auto moved = makeUniqueRef<UserScript>(WTF::move(copy.get()));
        EXPECT_EQ(moved->source().impl(), original->source().impl());
        EXPECT_EQ(moved->url(), original->url());
    }

    // Destroying the copies must not release the original's use of the interned source.
    auto script = makeUniqueRef<UserScript>(newString(literal), URL { });
    EXPECT_EQ(script->source().impl(), original->source().impl());
}

TEST(UserContentURLPattern, UserScriptReleasesTheInternedSource)
{
    auto literal = "// UserScriptReleasesTheInternedSource"_s;
    {
        auto script = makeUniqueRef<UserScript>(newString(literal), URL { });
        auto copy = makeUniqueRef<UserScript>(script.get());
        auto other = makeUniqueRef<UserScript>("// Replaced"_s, URL { });
        other.get() = copy.get();
        other.get() = WTF::move(copy.get());
        copy.get() = script.get();
        EXPECT_EQ(script->source(), String { literal });
    }

    // With no users left, the next equal source becomes the interned one.
    auto again = newString(literal);
    auto script = makeUniqueRef<UserScript>(String { again }, URL { });
    EXPECT_EQ(script->source().impl(), again.impl());
}

TEST(UserContentURLPattern, UserStyleSheetCopiesAndMovesKeepTheSourceInterned)
{
    auto literal = "/* UserStyleSheetCopiesAndMovesKeepTheSourceInterned */"_s;
    UserStyleSheet original { newString(literal), URL { } };

    {
        auto copy = original;
        auto moved = WTF::move(copy);
        moved = original;
        EXPECT_EQ(moved.source().impl(), original.source().impl());
    }

    Vector<UserStyleSheet> sheets;
    sheets.append(UserStyleSheet { newString(literal), URL { } });
    sheets.append(UserStyleSheet { newString(literal), URL { } });
    sheets.removeAt(0);
    EXPECT_EQ(sheets[0].source().impl(), original.source().impl());
}

TEST(UserContentURLPattern, UserScriptMatchesURL)
{
    auto script = makeUniqueRef<UserScript>("1"_s, URL { }, Vector<String> { "*://*.example.com/*"_s }, Vector<String> { "https://blocked.example.com/*"_s });
    EXPECT_TRUE(script->matchesURL(URL { "https://www.example.com/"_s }));
    EXPECT_FALSE(script->matchesURL(URL { "https://blocked.example.com/"_s }));
    EXPECT_FALSE(script->matchesURL(URL { "https://example.org/"_s }));
    auto copy = makeUniqueRef<UserScript>(script.get());
    EXPECT_TRUE(copy->matchesURL(URL { "https://www.example.com/"_s }));

    UserStyleSheet styleSheet { "a { }"_s, URL { }, { }, { "https://example.com/*"_s } };
    EXPECT_TRUE(styleSheet.matchesURL(URL { "https://www.example.com/"_s }));
    EXPECT_FALSE(styleSheet.matchesURL(URL { "https://example.com/"_s }));
}

} // namespace TestWebKitAPI
