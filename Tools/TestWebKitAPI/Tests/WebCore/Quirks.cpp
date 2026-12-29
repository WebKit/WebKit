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
#include "TestPageHarness.h"

#include <WebCore/DocumentQuirks.h>
#include <WebCore/NodeInlines.h>
#include <WebCore/QuirkSelectors.h>
#include <WebCore/QuirkTable.h>
#include <WebCore/Quirks.h>
#include <WebCore/ResourceRequest.h>
#include <WebCore/SecurityOriginData.h>
#include <WebCore/Settings.h>
#include <array>
#include <wtf/FileSystem.h>
#include <wtf/MainThread.h>
#include <wtf/MonotonicTime.h>
#include <wtf/StdLibExtras.h>
#include <wtf/URL.h>
#include <wtf/text/MakeString.h>
#include <wtf/text/StringBuilder.h>
#include <wtf/text/WTFString.h>

#if PLATFORM(APPLETV)
#include <pal/system/ios/Device.h>
#endif

#if PLATFORM(COCOA)
#include <wtf/RetainPtr.h>
#include <wtf/cocoa/RuntimeApplicationChecksCocoa.h>
#endif

namespace TestWebKitAPI {

using namespace WebCore::QuirkSelectors;

static String shippedQuirkTableJSON();

class QuirksTest : public testing::Test {
public:
    virtual void SetUp()
    {
        WTF::initializeMainThread();

        WebCore::setQuirkTable(WebCore::parseQuirkTable(shippedQuirkTableJSON()).table);
    }
};

static std::optional<String> customUserAgentFor(ASCIILiteral urlString)
{
    return WebCore::Quirks::needsCustomUserAgentOverride(URL { urlString }, "TestApp"_s, "TestBase/1.0 (KHTML, like Gecko) Trailer/1.0"_s);
}

static WebCore::QuirksData resolveQuirksForTopURL(ASCIILiteral urlString)
{
    return WebCore::resolveTopURLQuirks(URL { urlString });
}

static Vector<WebCore::QuirkMatchPattern> patterns(const Vector<ASCIILiteral>& strings)
{
    return WTF::map(strings, [](ASCIILiteral string) {
        auto pattern = WebCore::QuirkMatchPattern::parse(string);
        EXPECT_TRUE(pattern) << string.characters();
        return *pattern;
    });
}

static bool matchesTopURL(const WebCore::Quirk& quirk, ASCIILiteral urlString)
{
    return quirk.appliesTo(WebCore::URLMatchContext { URL { urlString } }, WebCore::URLMatchContext { URL { urlString } }, WebCore::IsTopDocument::Yes);
}

static bool matchesEmbeddedDocument(const WebCore::Quirk& quirk, ASCIILiteral topURLString, ASCIILiteral documentURLString)
{
    return quirk.appliesTo(WebCore::URLMatchContext { URL { topURLString } }, WebCore::URLMatchContext { URL { documentURLString } }, WebCore::IsTopDocument::No);
}

static const Vector<ASCIILiteral> youTubeEmbedPatterns { "*://*.youtube.com/*"_s, "*://*.youtube-nocookie.com/*"_s };

TEST_F(QuirksTest, ResolvingQuirksForAVeryLongURLIsFast)
{
    constexpr size_t length = 8 * 1024 * 1024;
    StringBuilder builder;
    builder.append("https://www.example.com/path?q="_s);
    for (size_t i = 0; i < length; ++i)
        builder.append('x');
    auto urlString = builder.toString();
    URL url { urlString.impl() };
    ASSERT_TRUE(url.isValid());

    auto start = MonotonicTime::now();
    auto quirksData = WebCore::resolveTopURLQuirks(url);
    auto elapsed = MonotonicTime::now() - start;
    UNUSED_VARIABLE(quirksData);

    EXPECT_LT(elapsed.seconds(), 1.0) << "Resolving quirks took " << elapsed.seconds() << "s";
}

TEST_F(QuirksTest, TopURLMatchIgnoresTheDocumentURL)
{
    WebCore::Quirk match { };
    match.matches = patterns({ "*://*.theguardian.com/*"_s });

    EXPECT_TRUE(matchesTopURL(match, "https://www.theguardian.com/film"_s));

    EXPECT_TRUE(matchesEmbeddedDocument(match, "https://www.theguardian.com/film"_s, "https://www.youtube.com/embed/abc"_s));

    EXPECT_FALSE(matchesEmbeddedDocument(match, "https://www.youtube.com/"_s, "https://www.theguardian.com/film"_s));
}

TEST_F(QuirksTest, EmbeddedDocumentMatchesTheDocumentURLNotTheTopURL)
{
    WebCore::Quirk match { };
    match.embeddedMatches = patterns(youTubeEmbedPatterns);

    EXPECT_TRUE(matchesEmbeddedDocument(match, "https://www.theguardian.com/film"_s, "https://www.youtube.com/embed/abc"_s));
    EXPECT_TRUE(matchesEmbeddedDocument(match, "https://www.example.com/"_s, "https://www.youtube-nocookie.com/embed/abc"_s));
    EXPECT_TRUE(matchesEmbeddedDocument(match, "https://www.example.com/"_s, "https://foo.bar.youtube.com/embed/abc"_s));

    EXPECT_FALSE(matchesEmbeddedDocument(match, "https://www.example.com/"_s, "https://vimeo.com/12345"_s));

    EXPECT_FALSE(matchesEmbeddedDocument(match, "https://www.youtube.com/watch?v=abc"_s, "https://vimeo.com/12345"_s));

    EXPECT_FALSE(matchesTopURL(match, "https://www.youtube.com/watch?v=abc"_s));
}

TEST_F(QuirksTest, EmbeddedDocumentInTopMatchRequiresBothURLsToMatch)
{
    WebCore::Quirk match { };
    match.matches = patterns({ "*://*.theguardian.*/*"_s });
    match.embeddedMatches = patterns(youTubeEmbedPatterns);

    EXPECT_TRUE(matchesEmbeddedDocument(match, "https://www.theguardian.com/film"_s, "https://www.youtube.com/embed/abc"_s));
    EXPECT_TRUE(matchesEmbeddedDocument(match, "https://www.theguardian.co.uk/film"_s, "https://www.youtube-nocookie.com/embed/abc"_s));

    EXPECT_FALSE(matchesEmbeddedDocument(match, "https://www.example.com/"_s, "https://www.youtube.com/embed/abc"_s));
    EXPECT_FALSE(matchesEmbeddedDocument(match, "https://www.theguardian.com/film"_s, "https://vimeo.com/12345"_s));
    EXPECT_FALSE(matchesTopURL(match, "https://www.theguardian.com/film"_s));
}

TEST_F(QuirksTest, EmbeddedMatchesNeverApplyToTheTopDocument)
{
    WebCore::Quirk match { };
    match.matches = patterns({ "*://*/*"_s });
    match.embeddedMatches = patterns({ "*://*.youtube.com/*"_s });

    EXPECT_TRUE(matchesEmbeddedDocument(match, "https://www.example.com/"_s, "https://www.youtube.com/embed/abc"_s));
    EXPECT_FALSE(matchesTopURL(match, "https://www.youtube.com/watch?v=abc"_s));
}

#if PLATFORM(COCOA)
static WebCore::QuirksData resolveQuirksForEmbeddedDocument(ASCIILiteral topURLString, ASCIILiteral documentURLString)
{
    return WebCore::resolveSiteSpecificQuirks(URL { topURLString }, URL { documentURLString }, WebCore::IsTopDocument::No);
}

TEST_F(QuirksTest, EmbeddedQuirksResolveFromTheDocumentURL)
{
    EXPECT_TRUE(resolveQuirksForEmbeddedDocument("https://www.example.com/"_s, "https://www.youtube.com/embed/abc"_s).isBehaviorEnabled(WebCore::QuirkBehaviorID::NeedsYouTubeCaptionQuirk));

    EXPECT_FALSE(resolveQuirksForEmbeddedDocument("https://www.example.com/"_s, "https://vimeo.com/12345"_s).isBehaviorEnabled(WebCore::QuirkBehaviorID::NeedsYouTubeCaptionQuirk));

    EXPECT_FALSE(resolveQuirksForTopURL("https://www.example.com/"_s).isBehaviorEnabled(WebCore::QuirkBehaviorID::NeedsYouTubeCaptionQuirk));

    EXPECT_FALSE(resolveQuirksForTopURL("https://www.youtube-nocookie.com/embed/abc"_s).isBehaviorEnabled(WebCore::QuirkBehaviorID::NeedsYouTubeCaptionQuirk));
}

static bool cnameCloakingCookieCapExempt(ASCIILiteral firstPartyURLString, ASCIILiteral cnameHostName)
{
    auto patterns = WebCore::Quirks::cnameCloakingCookieCapExemptTargetPatterns(URL { firstPartyURLString });
    return WebCore::Quirks::anyPatternMatchesCNAMETarget(patterns, String { cnameHostName });
}

TEST_F(QuirksTest, CNAMECloakingCookieCapIsSkippedOnlyBetweenDomainsOfOneOwner)
{
    EXPECT_TRUE(cnameCloakingCookieCapExempt("https://www.youtube.com/"_s, "www3.l.google.com"_s));
    EXPECT_TRUE(cnameCloakingCookieCapExempt("https://www.youtube.com/"_s, "www3.l.google.com."_s));
    EXPECT_TRUE(cnameCloakingCookieCapExempt("https://music.youtube.com/"_s, "www3.l.google.com"_s));
    EXPECT_TRUE(cnameCloakingCookieCapExempt("https://www.google.com/"_s, "www3.l.google.com"_s));
    EXPECT_TRUE(cnameCloakingCookieCapExempt("https://www.google.com/"_s, "youtube.com"_s));

    EXPECT_FALSE(cnameCloakingCookieCapExempt("https://www.youtube.com/"_s, "tracker.example"_s));
    EXPECT_FALSE(cnameCloakingCookieCapExempt("https://www.google.com/"_s, "tracker.example"_s));
    EXPECT_FALSE(cnameCloakingCookieCapExempt("https://www.example.com/"_s, "www3.l.google.com"_s));
    EXPECT_FALSE(cnameCloakingCookieCapExempt("https://www.youtube.com/"_s, "evilgoogle.com"_s));
    EXPECT_FALSE(cnameCloakingCookieCapExempt("https://www.google.de/"_s, "www3.l.google.com"_s));
}

static bool isSingleOwnerLoginDomainPair(ASCIILiteral topFrameDomain, ASCIILiteral subResourceDomain)
{
    return WebCore::Quirks::isSingleOwnerLoginDomainPair(WebCore::RegistrableDomain::uncheckedCreateFromRegistrableDomainString(topFrameDomain), WebCore::RegistrableDomain::uncheckedCreateFromRegistrableDomainString(subResourceDomain));
}

TEST_F(QuirksTest, SingleOwnerLoginDomainPairsAreOnlyNestAndYouTubeUnderGoogle)
{
    EXPECT_TRUE(isSingleOwnerLoginDomainPair("nest.com"_s, "google.com"_s));
    EXPECT_TRUE(isSingleOwnerLoginDomainPair("youtube.com"_s, "google.com"_s));

    // The pair is directional: Google pages get nothing extra from nest.com.
    EXPECT_FALSE(isSingleOwnerLoginDomainPair("google.com"_s, "nest.com"_s));
    EXPECT_FALSE(isSingleOwnerLoginDomainPair("google.com"_s, "youtube.com"_s));
    EXPECT_FALSE(isSingleOwnerLoginDomainPair("youtube.com"_s, "doubleclick.net"_s));
    EXPECT_FALSE(isSingleOwnerLoginDomainPair("nest.com"_s, "tracker.example"_s));
    EXPECT_FALSE(isSingleOwnerLoginDomainPair("example.com"_s, "google.com"_s));
    EXPECT_FALSE(isSingleOwnerLoginDomainPair("nest.com"_s, "evilgoogle.com"_s));
    EXPECT_FALSE(isSingleOwnerLoginDomainPair("nest.com"_s, "google.de"_s));

    EXPECT_TRUE(resolveQuirksForTopURL("https://home.nest.com/"_s).isBehaviorEnabled(WebCore::QuirkBehaviorID::NeedsStorageAccessOnLoginButtonClickQuirk));
    EXPECT_TRUE(resolveQuirksForTopURL("https://www.youtube.com/"_s).isBehaviorEnabled(WebCore::QuirkBehaviorID::NeedsStorageAccessOnLoginButtonClickQuirk));
    EXPECT_FALSE(resolveQuirksForTopURL("https://www.google.com/"_s).isBehaviorEnabled(WebCore::QuirkBehaviorID::NeedsStorageAccessOnLoginButtonClickQuirk));
}
#endif

static String shippedQuirkTableJSON()
{
#if PLATFORM(PLAYSTATION)
    return { };
#else
#if PLATFORM(COCOA)
    RetainPtr resourcesBundleURL = adoptCF(CFBundleCopyResourceURL(CFBundleGetMainBundle(), CFSTR("TestWebKitAPIResources"), CFSTR("bundle"), nullptr));
    if (!resourcesBundleURL)
        return { };
    RetainPtr resourcesBundle = adoptCF(CFBundleCreate(kCFAllocatorDefault, resourcesBundleURL.get()));
    RetainPtr url = adoptCF(CFBundleCopyResourceURL(resourcesBundle.get(), CFSTR("QuirkTable"), CFSTR("jsonl"), nullptr));
    if (!url)
        return { };
    String path = adoptCF(CFURLCopyFileSystemPath(url.get(), kCFURLPOSIXPathStyle)).get();
#elif USE(GLIB)
    String executablePath = String::fromUTF8(FileSystem::currentExecutablePath().span());
    String directory = FileSystem::parentPath(executablePath.impl());
    String path = FileSystem::pathByAppendingComponent(directory, "QuirkTable.jsonl"_s);
#else
    auto path = String::fromLatin1(QUIRK_TABLE_JSONL_PATH);
#endif
    auto contents = FileSystem::readEntireFile(path.impl());
    if (!contents)
        return { };
    return String::fromUTF8(contents->span());
#endif
}

TEST_F(QuirksTest, ShippedQuirkTableParsesWithoutErrors)
{
    auto json = shippedQuirkTableJSON();
    if (json.isNull())
        GTEST_SKIP() << "The shipped quirk table is unavailable on this platform";

    auto result = WebCore::parseQuirkTable(json);
    for (auto& error : result.errors)
        ADD_FAILURE() << error.description();
    EXPECT_FALSE(result.table.quirks.isEmpty());
}

static String exampleURLForPattern(const String& pattern)
{
    auto hostStart = pattern.find("://"_s) + 3;
    auto pathStart = pattern.find('/', hostStart);
    auto scheme = pattern.left(hostStart - 3);
    auto host = pattern.substring(hostStart, pathStart - hostStart);
    auto path = pattern.substring(pathStart);

    if (scheme == "*"_s)
        scheme = "https"_s;
    if (host == "*"_s)
        host = "example.com"_s;
    else if (host.startsWith("*."_s))
        host = makeString("www."_s, host.substring(2));
    if (host.endsWith(".*"_s))
        host = makeString(host.left(host.length() - 1), "com"_s);
    return makeString(scheme, "://"_s, host, makeStringByReplacingAll(path, "*"_s, ""_s));
}

TEST_F(QuirksTest, NoPageGetsMoreThanOneUserAgentOrChromeCompatibilityVersionFromTheShippedTable)
{
    auto json = shippedQuirkTableJSON();
    if (json.isNull())
        GTEST_SKIP() << "The shipped quirk table is unavailable on this platform";

    auto table = WebCore::parseQuirkTable(json).table;
    for (auto& quirk : table.quirks) {
        for (auto id : { WebCore::QuirkBehaviorID::NeedsUserAgentStringOverrideQuirk, WebCore::QuirkBehaviorID::NeedsChromeCompatibilityUserAgentQuirk }) {
            if (!std::ranges::any_of(quirk.behaviors, [&](auto& behavior) { return behavior.id == id; }))
                continue;

            for (auto& pattern : quirk.matches) {
                URL url { exampleURLForPattern(pattern.string()).impl() };
                ASSERT_TRUE(url.isValid()) << makeUTF8CString(pattern.string());
                EXPECT_LE(WebCore::resolveTopURLQuirks(url).behaviorsMatching(id).size(), 1u) << makeUTF8CString(pattern.string()) << " also matches another row that sets " << WTF::enumName(id).characters();
            }
        }
    }
}

static WebCore::QuirkTableParseResult parseRow(ASCIILiteral rowJSON)
{
    return WebCore::parseQuirkTable(rowJSON);
}

static String describeErrors(const Vector<WebCore::QuirkTableParseError>& errors)
{
    auto descriptions = WTF::map(errors, [](auto& error) {
        return error.description();
    });
    return makeStringByJoining(descriptions, " | "_s);
}

static void expectRowRejected(ASCIILiteral rowJSON, WebCore::QuirkTableParseErrorKind kind, ASCIILiteral field = { }, ASCIILiteral value = { })
{
    auto result = parseRow(rowJSON);
    EXPECT_TRUE(result.table.quirks.isEmpty()) << rowJSON.characters();
    EXPECT_TRUE(std::ranges::any_of(result.errors, [&](auto& error) {
        return error.kind == kind && (field.isNull() || error.field == field) && (value.isNull() || error.value == value);
    })) << "expected a " << WTF::enumName(kind).characters() << " error, got: " << describeErrors(result.errors);
}

static bool rowIsKept(ASCIILiteral rowJSON)
{
    auto result = parseRow(rowJSON);
    EXPECT_TRUE(result.errors.isEmpty()) << describeErrors(result.errors);
    return !result.table.quirks.isEmpty();
}

TEST_F(QuirksTest, LinesThatAreNotJSONObjectsAreRejected)
{
    for (auto line : { "{"_s, "[]"_s, "5"_s, R"("a string")"_s, "null"_s, "this is not a quirk table"_s, R"({ "matches": [] "behaviors": [] })"_s }) {
        auto result = WebCore::parseQuirkTable(line);
        EXPECT_TRUE(result.table.quirks.isEmpty()) << line.characters();
        ASSERT_EQ(result.errors.size(), 1u) << line.characters();
        EXPECT_EQ(result.errors[0].kind, WebCore::QuirkTableParseErrorKind::InvalidRow) << line.characters();
    }
}

TEST_F(QuirksTest, BlankLinesAndEmptyTablesAreAccepted)
{
    for (auto document : { ""_s, "\n"_s, "  \n\t\n\r\n"_s }) {
        auto result = WebCore::parseQuirkTable(document);
        EXPECT_TRUE(result.table.quirks.isEmpty());
        EXPECT_TRUE(result.errors.isEmpty());
    }
}

static String quirkTableJSON(std::initializer_list<String> rows)
{
    return makeStringByJoining(std::span<const String> { rows.begin(), rows.size() }, "\n"_s);
}

static constexpr auto validLocalhostRow = R"({ "matches": ["*://localhost/*"], "behaviors": [{ "id": "NeedsNavigatorUserAgentDataQuirk" }] })"_s;

static String quirkTableJSON(std::initializer_list<String> rows)
{
    return makeString("{ \"quirks\": ["_s, makeStringByJoining(std::span<const String> { rows.begin(), rows.size() }, ", "_s), "] }"_s);
}

TEST_F(QuirksTest, DownloadedQuirkTableInstallsRowsThatParsed)
{
    auto result = WebCore::parseQuirkTable(quirkTableJSON({ validLocalhostRow,
        R"({ "matches": ["*://*.bad.example/*"], "notARealField": true, "behaviors": [{ "id": "NeedsNavigatorUserAgentDataQuirk" }] })"_s }));
    ASSERT_EQ(result.errors.size(), 1u);
    ASSERT_EQ(result.table.quirks.size(), 1u);

    auto table = WebCore::downloadedQuirkTableToInstall(WTF::move(result));
    ASSERT_TRUE(table.has_value());
    ASSERT_EQ(table->quirks.size(), 1u);
    EXPECT_EQ(table->quirks[0].matches[0].string(), "*://localhost/*"_str);
}

TEST_F(QuirksTest, DownloadedQuirkTableWithoutAnyParsedRowIsNotInstalled)
{
    for (auto json : std::initializer_list<String> {
        "this is not a quirk table"_s, // Not JSON.
        R"({ "rows": [] })"_s, // Not a quirk table.
        R"({ "quirks": [] })"_s, // Valid, but no rows.
        quirkTableJSON({ R"({ "matches": ["*://localhost/*"], "notARealField": true, "behaviors": [{ "id": "NeedsNavigatorUserAgentDataQuirk" }] })"_s }), // Every row has an error.
        quirkTableJSON({ R"({ "matches": ["*://localhost/*"], "available": "mac && !mac", "behaviors": [{ "id": "NeedsNavigatorUserAgentDataQuirk" }] })"_s }), // Every row is unavailable here.
    }) {
        EXPECT_FALSE(WebCore::downloadedQuirkTableToInstall(WebCore::parseQuirkTable(json)).has_value()) << makeUTF8CString(json);
    }
}

TEST_F(QuirksTest, DownloadedQuirkTableThatIsNotInstalledLeavesTheCurrentTable)
{
    auto installDownloadedTable = [](const String& json) {
        if (auto table = WebCore::downloadedQuirkTableToInstall(WebCore::parseQuirkTable(json)))
            WebCore::setQuirkTable(WTF::move(*table));
    };

    installDownloadedTable(quirkTableJSON({ validLocalhostRow }));
    auto sizeBefore = WebCore::quirkTable().quirks.size();
    ASSERT_EQ(sizeBefore, 1u);

    installDownloadedTable(R"({ "quirks": [] })"_s);
    EXPECT_EQ(WebCore::quirkTable().quirks.size(), sizeBefore);
    installDownloadedTable("this is not a quirk table"_s);
    EXPECT_EQ(WebCore::quirkTable().quirks.size(), sizeBefore);
    installDownloadedTable(quirkTableJSON({ R"({ "matches": ["*://localhost/*"], "available": "mac && !mac", "behaviors": [{ "id": "NeedsNavigatorUserAgentDataQuirk" }] })"_s }));
    EXPECT_EQ(WebCore::quirkTable().quirks.size(), sizeBefore);

    installDownloadedTable(quirkTableJSON({ validLocalhostRow, R"({ "matches": ["*://*.example.com/*"], "behaviors": [{ "id": "NeedsNavigatorUserAgentDataQuirk" }] })"_s }));
    EXPECT_EQ(WebCore::quirkTable().quirks.size(), 2u);
}

TEST_F(QuirksTest, RowsWithStructuralErrorsAreRejected)
{
    using enum WebCore::QuirkTableParseErrorKind;

    expectRowRejected(R"("not an object")"_s, InvalidRow);
    expectRowRejected(R"({ "behaviors": [{ "id": "ShouldAvoidStartingSelectionOnMouseDownOverPointerCursor" }] })"_s, MissingMatches);
    expectRowRejected(R"({ "matches": ["*://*.example.com/*"], "behaviors": [] })"_s, InvalidBehaviors, "behaviors"_s);
    expectRowRejected(R"({ "matches": ["*://*.example.com/*"], "matchez": [], "behaviors": [{ "id": "ShouldAvoidStartingSelectionOnMouseDownOverPointerCursor" }] })"_s, UnknownField, "matchez"_s);
    expectRowRejected(R"({ "matches": [], "behaviors": [{ "id": "ShouldAvoidStartingSelectionOnMouseDownOverPointerCursor" }] })"_s, InvalidStringArray, "matches"_s);
    expectRowRejected(R"({ "matches": ["example.com"], "behaviors": [{ "id": "ShouldAvoidStartingSelectionOnMouseDownOverPointerCursor" }] })"_s, InvalidMatchPattern, "matches"_s, "example.com"_s);
    expectRowRejected(R"({ "comment": 5, "matches": ["*://*.example.com/*"], "behaviors": [{ "id": "ShouldAvoidStartingSelectionOnMouseDownOverPointerCursor" }] })"_s, InvalidString, "comment"_s);
    expectRowRejected(R"({ "comment": ["two", "lines"], "matches": ["*://*.example.com/*"], "behaviors": [{ "id": "ShouldAvoidStartingSelectionOnMouseDownOverPointerCursor" }] })"_s, InvalidString, "comment"_s);
    expectRowRejected(R"({ "bugs": [], "matches": ["*://*.example.com/*"], "behaviors": [{ "id": "ShouldAvoidStartingSelectionOnMouseDownOverPointerCursor" }] })"_s, InvalidBugs);
    expectRowRejected(R"({ "bugs": ["rdar://problem/123"], "matches": ["*://*.example.com/*"], "behaviors": [{ "id": "ShouldAvoidStartingSelectionOnMouseDownOverPointerCursor" }] })"_s, InvalidBugs);
    expectRowRejected(R"({ "bugs": ["https://bugs.webkit.org/show_bug.cgi?id=123"], "matches": ["*://*.example.com/*"], "behaviors": [{ "id": "ShouldAvoidStartingSelectionOnMouseDownOverPointerCursor" }] })"_s, InvalidBugs);
    expectRowRejected(R"({ "bugs": ["rdar://"], "matches": ["*://*.example.com/*"], "behaviors": [{ "id": "ShouldAvoidStartingSelectionOnMouseDownOverPointerCursor" }] })"_s, InvalidBugs);
    expectRowRejected(R"({ "bugs": ["rdar://123", "rdar://123"], "matches": ["*://*.example.com/*"], "behaviors": [{ "id": "ShouldAvoidStartingSelectionOnMouseDownOverPointerCursor" }] })"_s, DuplicateBug, "bugs"_s, "rdar://123"_s);
    expectRowRejected(R"({ "matches": ["*://*.example.com/*"], "queryContains": "", "behaviors": [{ "id": "ShouldAvoidStartingSelectionOnMouseDownOverPointerCursor" }] })"_s, InvalidString, "queryContains"_s);
    expectRowRejected(R"({ "matches": ["*://*.example.com/*"], "environment": "Toaster", "behaviors": [{ "id": "ShouldAvoidStartingSelectionOnMouseDownOverPointerCursor" }] })"_s, InvalidEnvironment, "environment"_s, "Toaster"_s);
}

TEST_F(QuirksTest, RowsWithBehaviorErrorsAreRejected)
{
    using enum WebCore::QuirkTableParseErrorKind;

    expectRowRejected(R"({ "matches": ["*://*.example.com/*"], "behaviors": [{ "id": "NoSuchQuirk" }] })"_s, UnknownBehavior, "id"_s, "NoSuchQuirk"_s);
    expectRowRejected(R"({ "matches": ["*://*.example.com/*"], "behaviors": [{ "comment": "No id." }] })"_s, MissingField, "id"_s);
    expectRowRejected(R"({ "matches": ["*://*.example.com/*"], "behaviors": [{ "id": 5 }] })"_s, InvalidString, "id"_s);
    expectRowRejected(R"({ "matches": ["*://*.example.com/*"], "behaviors": [{ "id": "" }] })"_s, InvalidString, "id"_s);
    expectRowRejected(R"({ "matches": ["*://*.example.com/*"], "behaviors": [{ "id": "ShouldAvoidStartingSelectionOnMouseDownOverPointerCursor" }, { "id": "ShouldAvoidStartingSelectionOnMouseDownOverPointerCursor" }] })"_s, DuplicateBehavior, "behaviors"_s, "ShouldAvoidStartingSelectionOnMouseDownOverPointerCursor"_s);
    expectRowRejected(R"({ "matches": ["*://*.example.com/*"], "behaviors": [{ "id": "NeedsUserAgentStringOverrideQuirk", "userAgent": "A" }, { "id": "NeedsUserAgentStringOverrideQuirk", "userAgent": "B" }] })"_s, DuplicateBehavior, "behaviors"_s, "NeedsUserAgentStringOverrideQuirk"_s);

    expectRowRejected(R"({ "matches": ["*://*.example.com/*"], "behaviors": [{ "id": "NeedsGoogleTranslateScrollingQuirk" }, { "id": "NeedsGoogleTranslateScrollingQuirk" }] })"_s, DuplicateBehavior, "behaviors"_s, "NeedsGoogleTranslateScrollingQuirk"_s);
    expectRowRejected(R"({ "matches": ["*://*.example.com/*"], "behaviors": [{ "id": "ShouldAvoidStartingSelectionOnMouseDownOverPointerCursor", "colour": "red" }] })"_s, UnknownField, "colour"_s);
    expectRowRejected(R"({ "matches": ["*://*.example.com/*"], "behaviors": [{ "id": "ShouldAvoidStartingSelectionOnMouseDownOverPointerCursor", "bugs": ["nope"] }] })"_s, InvalidBugs);
    expectRowRejected(R"({ "matches": ["*://*.example.com/*"], "behaviors": [{ "id": "NeedsUserAgentStringOverrideQuirk" }] })"_s, MissingField, "userAgent"_s);
    expectRowRejected(R"({ "matches": ["*://*.example.com/*"], "behaviors": [{ "id": "ShouldAvoidStartingSelectionOnMouseDownOverPointerCursor", "script": "x" }] })"_s, DisallowedField, "script"_s);
    expectRowRejected(R"({ "matches": ["*://*.example.com/*"], "behaviors": [{ "id": "ShouldAvoidStartingSelectionOnMouseDownOverPointerCursor", "elementSelector": ".x" }] })"_s, DisallowedField, "elementSelector"_s);
    expectRowRejected(R"({ "matches": ["*://*.example.com/*"], "behaviors": [{ "id": "NeedsMediaRewriteRangeRequestQuirk" }] })"_s, MissingField, "secondaryURL"_s);
    expectRowRejected(R"({ "matches": ["*://*.example.com/*"], "behaviors": [{ "id": "NeedsUserAgentStringOverrideQuirk", "userAgent": "" }] })"_s, InvalidString, "userAgent"_s);
    expectRowRejected(R"({ "matches": ["*://*.example.com/*"], "behaviors": [{ "id": "NeedsScriptToEvaluateBeforeRunningScriptFromURLQuirk", "script": "x", "secondaryURL": ["nope"] }] })"_s, InvalidMatchPattern, "secondaryURL"_s, "nope"_s);
}

TEST_F(QuirksTest, StyleDeclarationsAreValidated)
{
    using enum WebCore::QuirkTableParseErrorKind;

    const auto table = [](ASCIILiteral fields) {
        return makeString(R"({ "matches": ["*://*.example.com/*"], "behaviors": [{ "id": "NeedsComputedStyleOverrideQuirk", "elementSelector": ".x", )"_s, fields, " }] }"_s);
    };

    const auto isKept = [&](ASCIILiteral fields) {
        auto result = WebCore::parseQuirkTable(table(fields));
        EXPECT_TRUE(result.errors.isEmpty()) << describeErrors(result.errors);
        return !result.table.quirks.isEmpty();
    };

    const auto expectRejected = [&](ASCIILiteral fields, ASCIILiteral value = { }) {
        auto result = WebCore::parseQuirkTable(table(fields));
        EXPECT_TRUE(result.table.quirks.isEmpty()) << fields.characters();
        EXPECT_TRUE(std::ranges::any_of(result.errors, [&](auto& error) {
            return error.kind == InvalidStyleDeclarations && (value.isNull() || error.value == value);
        })) << describeErrors(result.errors);
    };

    EXPECT_TRUE(isKept(R"json("computedStyle": { "background-color": "rgb(255, 255, 255)" }, "styleOverride": { "background-color": "transparent" })json"_s));
    EXPECT_TRUE(isKept(R"("computedStyle": { "visibility": "hidden", "overflow-y": "hidden" }, "styleOverride": { "visibility": "visible" })"_s));

    expectRejected(R"("computedStyle": { }, "styleOverride": { "visibility": "visible" })"_s);
    expectRejected(R"("computedStyle": "hidden", "styleOverride": { "visibility": "visible" })"_s);
    expectRejected(R"("computedStyle": { "visibility": 5 }, "styleOverride": { "visibility": "visible" })"_s, "visibility"_s);
    expectRejected(R"("computedStyle": { "no-such-property": "x" }, "styleOverride": { "visibility": "visible" })"_s, "no-such-property"_s);
    expectRejected(R"("computedStyle": { "margin": "0px" }, "styleOverride": { "visibility": "visible" })"_s, "margin"_s);
    expectRejected(R"("computedStyle": { "--custom": "x" }, "styleOverride": { "visibility": "visible" })"_s, "--custom"_s);
    expectRejected(R"("computedStyle": { "visibility": "hidden" }, "styleOverride": { "visibility": "not-a-visibility" })"_s, "visibility"_s);
    expectRejected(R"("computedStyle": { "visibility": "hidden" }, "styleOverride": { "margin": "0px" })"_s, "margin"_s);

    expectRowRejected(R"({ "matches": ["*://*.example.com/*"], "behaviors": [{ "id": "NeedsComputedStyleOverrideQuirk", "elementSelector": ".x", "styleOverride": { "visibility": "visible" } }] })"_s, MissingField, "computedStyle"_s);
    expectRowRejected(R"({ "matches": ["*://*.example.com/*"], "behaviors": [{ "id": "NeedsComputedStyleOverrideQuirk", "elementSelector": ".x", "computedStyle": { "visibility": "hidden" } }] })"_s, MissingField, "styleOverride"_s);
    expectRowRejected(R"({ "matches": ["*://*.example.com/*"], "behaviors": [{ "id": "ShouldAvoidStartingSelectionOnMouseDownOverPointerCursor", "computedStyle": { "visibility": "hidden" } }] })"_s, DisallowedField, "computedStyle"_s);
}

TEST_F(QuirksTest, StyleOverrideRowsAreCheckedAtParseTime)
{
    using enum WebCore::QuirkTableParseErrorKind;

    const auto row = [](ASCIILiteral behaviorFields) {
        return makeString(R"json({ "matches": ["*://*.example.com/*"], "behaviors": [{ "id": "NeedsComputedStyleOverrideQuirk", )json"_s, behaviorFields, " }] }"_s);
    };

    const auto rejected = [&](ASCIILiteral behaviorFields, WebCore::QuirkTableParseErrorKind kind, ASCIILiteral field, ASCIILiteral value = { }) {
        auto result = WebCore::parseQuirkTable(row(behaviorFields));
        EXPECT_TRUE(result.table.quirks.isEmpty()) << behaviorFields.characters();
        EXPECT_TRUE(std::ranges::any_of(result.errors, [&](auto& error) {
            return error.kind == kind && error.field == field && (value.isNull() || error.value == value);
        })) << behaviorFields.characters() << ": " << describeErrors(result.errors);
    };

    const auto kept = [&](ASCIILiteral behaviorFields) {
        auto result = WebCore::parseQuirkTable(row(behaviorFields));
        EXPECT_TRUE(result.errors.isEmpty()) << behaviorFields.characters() << ": " << describeErrors(result.errors);
        return !result.table.quirks.isEmpty();
    };

    rejected(R"json("elementSelector": "[role=navigation]", "styleOverride": { "overflow-y": "auto" })json"_s, MissingField, "computedStyle"_s);
    rejected(R"json("elementSelector": "#guide-inner-content", "computedStyle": { "overflow-y": "hidden" })json"_s, MissingField, "styleOverride"_s);
    rejected(R"json("computedStyle": { "overflow-y": "hidden" }, "styleOverride": { "overflow-y": "auto" })json"_s, MissingField, "elementSelector"_s);

    EXPECT_TRUE(kept(R"json("elementSelector": "nothing", "computedStyle": { "scrollbar-width": "none" }, "styleOverride": { "scrollbar-width": "auto" })json"_s));
    EXPECT_TRUE(kept(R"json("elementSelector": "[role=navigation]", "computedStyle": { "overflow-y": "hidden" }, "styleOverride": { "overflow-y": "auto" })json"_s));

    rejected(R"json("elementSelector": "[role=navigation]", "computedStyle": { "overflow-y": "foobar" }, "styleOverride": { "overflow-y": "auto" })json"_s, InvalidStyleDeclarations, "computedStyle"_s, "overflow-y"_s);
    rejected(R"json("elementSelector": "[role=navigation]", "computedStyle": { "overflow-y": "hidden" }, "styleOverride": { "overflow-y": "foobar" })json"_s, InvalidStyleDeclarations, "styleOverride"_s, "overflow-y"_s);

    rejected(R"json("elementSelector": "[role=navigation]", "computedStyle": { "foobar": "hidden" }, "styleOverride": { "overflow-y": "auto" })json"_s, InvalidStyleDeclarations, "computedStyle"_s, "foobar"_s);
    rejected(R"json("elementSelector": "[role=navigation]", "computedStyle": { "overflow-y": "hidden" }, "styleOverride": { "foobar": "auto" })json"_s, InvalidStyleDeclarations, "styleOverride"_s, "foobar"_s);
}

static constexpr auto exampleComRow = R"({ "matches": ["*://*.example.com/*"], "behaviors": [{ "id": "ShouldAvoidStartingSelectionOnMouseDownOverPointerCursor" }] })"_s;
static constexpr auto exampleOrgRow = R"({ "matches": ["*://*.example.org/*"], "behaviors": [{ "id": "ShouldAvoidStartingSelectionOnMouseDownOverPointerCursor" }] })"_s;
static constexpr auto exampleNetRow = R"({ "matches": ["*://*.example.net/*"], "behaviors": [{ "id": "ShouldAvoidStartingSelectionOnMouseDownOverPointerCursor" }] })"_s;

static Vector<String> parsedMatches(const WebCore::QuirkTable& table)
{
    auto matches = WTF::map(table.quirks, [](auto& quirk) {
        return quirk.matches[0].string();
    });
    std::ranges::sort(matches, WTF::codePointCompareLessThan);
    return matches;
}

TEST_F(QuirksTest, ALineWithASyntaxErrorDoesNotAffectTheOtherLines)
{
    auto result = WebCore::parseQuirkTable(quirkTableJSON({ exampleComRow,
        R"json({ "matches": ["*://*.broken.example/*"] "behaviors": [{ "id": "ShouldAvoidStartingSelectionOnMouseDownOverPointerCursor" }] })json"_s,
        R"json({ "matches": ["*://*.trailing-comma.example/*"], "behaviors": [{ "id": "ShouldAvoidStartingSelectionOnMouseDownOverPointerCursor", }] })json"_s,
        exampleOrgRow }));

    ASSERT_EQ(result.errors.size(), 2u) << describeErrors(result.errors);
    EXPECT_EQ(result.errors[0].kind, WebCore::QuirkTableParseErrorKind::InvalidRow);
    EXPECT_EQ(result.errors[0].location.row, 1u);
    EXPECT_EQ(result.errors[1].kind, WebCore::QuirkTableParseErrorKind::InvalidRow);
    EXPECT_EQ(result.errors[1].location.row, 2u);
    Vector<String> expectedMatches { "*://*.example.com/*"_s, "*://*.example.org/*"_s };
    EXPECT_EQ(parsedMatches(result.table), expectedMatches);
}

TEST_F(QuirksTest, ParseErrorsDescribeWhereTheyAre)
{
    auto onlyErrorDescription = [](const String& document) -> String {
        auto result = WebCore::parseQuirkTable(document);
        EXPECT_EQ(result.errors.size(), 1u) << describeErrors(result.errors);
        return result.errors.isEmpty() ? String { } : result.errors[0].description();
    };

    EXPECT_EQ(onlyErrorDescription("[]"_s), "line 1: each line must be a JSON object"_str);
    EXPECT_EQ(onlyErrorDescription(quirkTableJSON({ exampleComRow, ""_s, "5"_s })), "line 3: each line must be a JSON object"_str);
    EXPECT_EQ(onlyErrorDescription(R"({ "matches": ["example.com"], "behaviors": [{ "id": "ShouldAvoidStartingSelectionOnMouseDownOverPointerCursor" }] })"_s), "line 1 (example.com): invalid match pattern \"example.com\" in \"matches\""_str);
    EXPECT_EQ(onlyErrorDescription(quirkTableJSON({ exampleComRow, R"({ "matches": ["*://*.example.com/*"], "behaviors": [{ "id": "NeedsUserAgentStringOverrideQuirk" }] })"_s })), "line 2 (*://*.example.com/*).behaviors[0] NeedsUserAgentStringOverrideQuirk: needs \"userAgent\""_str);
    EXPECT_EQ(onlyErrorDescription(R"({ "matches": ["*://*.example.com/*"], "behaviors": [{ "id": "NoSuchQuirk" }] })"_s), "line 1 (*://*.example.com/*).behaviors[0]: \"id\" \"NoSuchQuirk\" is not a behavior in QuirkBehaviors.yaml"_str);
}

TEST_F(QuirksTest, BugsAndCommentsAreAcceptedOnRowsAndBehaviors)
{
    EXPECT_TRUE(rowIsKept(R"({ "bugs": ["rdar://123", "https://webkit.org/b/456"], "comment": "Why this row looks the way it does.", "matches": ["*://*.example.com/*"], "behaviors": [{ "id": "ShouldAvoidStartingSelectionOnMouseDownOverPointerCursor", "bugs": ["rdar://789"], "comment": "Why this behavior applies." }] })"_s));
}

TEST_F(QuirksTest, ABadRowDoesNotAffectTheOtherRows)
{
    auto result = WebCore::parseQuirkTable(quirkTableJSON({ R"({ "matches": ["*://*.example.com/*"], "behaviors": [{ "id": "NoSuchQuirk" }] })"_s, exampleOrgRow }));

    ASSERT_EQ(result.errors.size(), 1u);
    EXPECT_EQ(result.errors[0].kind, WebCore::QuirkTableParseErrorKind::UnknownBehavior);
    EXPECT_EQ(result.errors[0].location.row, 0u);
    ASSERT_EQ(result.table.quirks.size(), 1u);
    EXPECT_EQ(result.table.quirks[0].matches[0].string(), "*://*.example.org/*"_str);
}

TEST_F(QuirksTest, LineOrderDoesNotChangeTheParsedTable)
{
    auto inOrder = WebCore::parseQuirkTable(quirkTableJSON({ exampleComRow, exampleOrgRow, exampleNetRow }));
    auto reversed = WebCore::parseQuirkTable(quirkTableJSON({ exampleNetRow, exampleOrgRow, exampleComRow }));
    auto shuffled = WebCore::parseQuirkTable(quirkTableJSON({ exampleOrgRow, exampleNetRow, exampleComRow }));

    EXPECT_TRUE(inOrder.errors.isEmpty());
    EXPECT_TRUE(reversed.errors.isEmpty());
    EXPECT_TRUE(shuffled.errors.isEmpty());
    Vector<String> expected { "*://*.example.com/*"_s, "*://*.example.net/*"_s, "*://*.example.org/*"_s };
    EXPECT_EQ(parsedMatches(inOrder.table), expected);
    EXPECT_EQ(parsedMatches(reversed.table), expected);
    EXPECT_EQ(parsedMatches(shuffled.table), expected);
}

TEST_F(QuirksTest, LineEndingsAndBlankLinesDoNotMatter)
{
    auto result = WebCore::parseQuirkTable(makeString(exampleComRow, "\r\n\r\n"_s, exampleOrgRow, "\r\n\n  \n"_s, exampleNetRow, '\n'));
    EXPECT_TRUE(result.errors.isEmpty()) << describeErrors(result.errors);
    EXPECT_EQ(result.table.quirks.size(), 3u);
}

TEST_F(QuirksTest, AvailableExpressionsFollowTheBuildConditions)
{
    using enum WebCore::BuildConditionID;
    using enum WebCore::QuirkTableParseErrorKind;

    EXPECT_EQ(rowIsKept(R"({ "matches": ["*://*.example.com/*"], "available": "iOS", "behaviors": [{ "id": "ShouldAvoidStartingSelectionOnMouseDownOverPointerCursor" }] })"_s), isEnabled(iOS));
    EXPECT_EQ(rowIsKept(R"({ "matches": ["*://*.example.com/*"], "available": "iOS || vision", "behaviors": [{ "id": "ShouldAvoidStartingSelectionOnMouseDownOverPointerCursor" }] })"_s), isEnabled(iOS) || isEnabled(vision));
    EXPECT_EQ(rowIsKept(R"({ "matches": ["*://*.example.com/*"], "available": "iOSFamily && touchEvents", "behaviors": [{ "id": "ShouldAvoidStartingSelectionOnMouseDownOverPointerCursor" }] })"_s), isEnabled(iOSFamily) && isEnabled(touchEvents));

    EXPECT_EQ(rowIsKept(R"({ "matches": ["*://*.example.com/*"], "available": "vision || iOSFamily && touchEvents", "behaviors": [{ "id": "ShouldAvoidStartingSelectionOnMouseDownOverPointerCursor" }] })"_s), isEnabled(vision) || (isEnabled(iOSFamily) && isEnabled(touchEvents)));

    EXPECT_EQ(rowIsKept(R"({ "matches": ["*://*.example.com/*"], "available": "mac", "behaviors": [{ "id": "ShouldAvoidStartingSelectionOnMouseDownOverPointerCursor" }] })"_s), isEnabled(mac));
    EXPECT_EQ(rowIsKept(R"({ "matches": ["*://*.example.com/*"], "available": "mediaStream && webRTC", "behaviors": [{ "id": "ShouldAvoidStartingSelectionOnMouseDownOverPointerCursor" }] })"_s), isEnabled(mediaStream) && isEnabled(webRTC));

    EXPECT_EQ(rowIsKept(R"({ "matches": ["*://*.example.com/*"], "available": "!mac", "behaviors": [{ "id": "ShouldAvoidStartingSelectionOnMouseDownOverPointerCursor" }] })"_s), !isEnabled(mac));
    EXPECT_EQ(rowIsKept(R"({ "matches": ["*://*.example.com/*"], "available": "!!mac", "behaviors": [{ "id": "ShouldAvoidStartingSelectionOnMouseDownOverPointerCursor" }] })"_s), isEnabled(mac));
    EXPECT_EQ(rowIsKept(R"({ "matches": ["*://*.example.com/*"], "available": "!mac && cocoa", "behaviors": [{ "id": "ShouldAvoidStartingSelectionOnMouseDownOverPointerCursor" }] })"_s), !isEnabled(mac) && isEnabled(cocoa));
    EXPECT_EQ(rowIsKept(R"json({ "matches": ["*://*.example.com/*"], "available": "!(mac || iOS)", "behaviors": [{ "id": "ShouldAvoidStartingSelectionOnMouseDownOverPointerCursor" }] })json"_s), !(isEnabled(mac) || isEnabled(iOS)));
    EXPECT_EQ(rowIsKept(R"({ "matches": ["*://*.example.com/*"], "available": "(iOS || vision) && touchEvents", "behaviors": [{ "id": "ShouldAvoidStartingSelectionOnMouseDownOverPointerCursor" }] })"_s), (isEnabled(iOS) || isEnabled(vision)) && isEnabled(touchEvents));
    EXPECT_EQ(rowIsKept(R"json({ "matches": ["*://*.example.com/*"], "available": "((mac))", "behaviors": [{ "id": "ShouldAvoidStartingSelectionOnMouseDownOverPointerCursor" }] })json"_s), isEnabled(mac));

    expectRowRejected(R"({ "matches": ["*://*.example.com/*"], "available": "!", "behaviors": [{ "id": "ShouldAvoidStartingSelectionOnMouseDownOverPointerCursor" }] })"_s, InvalidAvailableExpression, "available"_s);
    expectRowRejected(R"({ "matches": ["*://*.example.com/*"], "available": "(mac", "behaviors": [{ "id": "ShouldAvoidStartingSelectionOnMouseDownOverPointerCursor" }] })"_s, InvalidAvailableExpression, "available"_s);
    expectRowRejected(R"json({ "matches": ["*://*.example.com/*"], "available": "mac)", "behaviors": [{ "id": "ShouldAvoidStartingSelectionOnMouseDownOverPointerCursor" }] })json"_s, InvalidAvailableExpression, "available"_s);
    expectRowRejected(R"json({ "matches": ["*://*.example.com/*"], "available": "()", "behaviors": [{ "id": "ShouldAvoidStartingSelectionOnMouseDownOverPointerCursor" }] })json"_s, InvalidAvailableExpression, "available"_s);
    expectRowRejected(R"({ "matches": ["*://*.example.com/*"], "available": "mac iOS", "behaviors": [{ "id": "ShouldAvoidStartingSelectionOnMouseDownOverPointerCursor" }] })"_s, InvalidAvailableExpression, "available"_s);
    expectRowRejected(R"({ "matches": ["*://*.example.com/*"], "available": "mac ! iOS", "behaviors": [{ "id": "ShouldAvoidStartingSelectionOnMouseDownOverPointerCursor" }] })"_s, InvalidAvailableExpression, "available"_s);
    expectRowRejected(R"({ "matches": ["*://*.example.com/*"], "available": "mac & iOS", "behaviors": [{ "id": "ShouldAvoidStartingSelectionOnMouseDownOverPointerCursor" }] })"_s, InvalidAvailableExpression, "available"_s);
    expectRowRejected(R"({ "matches": ["*://*.example.com/*"], "available": "mac &", "behaviors": [{ "id": "ShouldAvoidStartingSelectionOnMouseDownOverPointerCursor" }] })"_s, InvalidAvailableExpression, "available"_s);
    expectRowRejected(R"({ "matches": ["*://*.example.com/*"], "available": "mac |", "behaviors": [{ "id": "ShouldAvoidStartingSelectionOnMouseDownOverPointerCursor" }] })"_s, InvalidAvailableExpression, "available"_s);
    expectRowRejected(R"({ "matches": ["*://*.example.com/*"], "available": "!toaster", "behaviors": [{ "id": "ShouldAvoidStartingSelectionOnMouseDownOverPointerCursor" }] })"_s, InvalidAvailableExpression, "available"_s);

    StringBuilder deeplyNested;
    deeplyNested.append("{ \"matches\": [\"*://*.example.com/*\"], \"available\": \""_s);
    for (size_t index = 0; index < 100000; ++index)
        deeplyNested.append('(');
    deeplyNested.append("mac\", \"behaviors\": [{ \"id\": \"ShouldAvoidStartingSelectionOnMouseDownOverPointerCursor\" }] }"_s);
    auto deeplyNestedResult = WebCore::parseQuirkTable(deeplyNested.toString());
    EXPECT_TRUE(deeplyNestedResult.table.quirks.isEmpty());
    ASSERT_EQ(deeplyNestedResult.errors.size(), 1u);
    EXPECT_EQ(deeplyNestedResult.errors[0].kind, InvalidAvailableExpression);

    expectRowRejected(R"({ "matches": ["*://*.example.com/*"], "available": "iOS &&", "behaviors": [{ "id": "ShouldAvoidStartingSelectionOnMouseDownOverPointerCursor" }] })"_s, InvalidAvailableExpression, "available"_s);
    expectRowRejected(R"({ "matches": ["*://*.example.com/*"], "available": "toaster", "behaviors": [{ "id": "ShouldAvoidStartingSelectionOnMouseDownOverPointerCursor" }] })"_s, InvalidAvailableExpression, "available"_s);
    expectRowRejected(R"({ "matches": ["*://*.example.com/*"], "available": "", "behaviors": [{ "id": "ShouldAvoidStartingSelectionOnMouseDownOverPointerCursor" }] })"_s, InvalidAvailableExpression, "available"_s);
}

static std::optional<WebCore::VersionRange> versionRange(ASCIILiteral minimum, ASCIILiteral maximum)
{
    auto bound = [](ASCIILiteral string) -> std::optional<WebCore::Version> {
        if (string.isNull())
            return std::nullopt;
        auto parsed = WebCore::Version::parse(string);
        EXPECT_TRUE(parsed.has_value()) << string.characters();
        return parsed;
    };
    return WebCore::VersionRange::create(bound(minimum), bound(maximum));
}

static bool rangeContains(ASCIILiteral minimum, ASCIILiteral maximum, WebCore::Version version)
{
    auto range = versionRange(minimum, maximum);
    EXPECT_TRUE(range.has_value());
    return range && range->contains(version);
}

TEST_F(QuirksTest, VersionRangesCompareOnlyTheComponentsWrittenDown)
{
    EXPECT_TRUE(rangeContains("17"_s, { }, { 17, 0, 0 }));
    EXPECT_TRUE(rangeContains("17"_s, { }, { 26, 0, 0 }));
    EXPECT_FALSE(rangeContains("17"_s, { }, { 16, 9, 9 }));
    EXPECT_TRUE(rangeContains("17.4"_s, { }, { 17, 4, 0 }));
    EXPECT_FALSE(rangeContains("17.4"_s, { }, { 17, 3, 9 }));

    EXPECT_TRUE(rangeContains({ }, "17"_s, { 17, 9, 9 }));
    EXPECT_FALSE(rangeContains({ }, "17"_s, { 18, 0, 0 }));
    EXPECT_TRUE(rangeContains({ }, "17.4.1"_s, { 17, 4, 1 }));
    EXPECT_FALSE(rangeContains({ }, "17.4.1"_s, { 17, 4, 2 }));

    EXPECT_TRUE(rangeContains("17"_s, "17"_s, { 17, 5, 0 }));
    EXPECT_FALSE(rangeContains("17"_s, "17"_s, { 18, 0, 0 }));
    EXPECT_TRUE(rangeContains("17.2"_s, "18.1"_s, { 18, 1, 7 }));
    EXPECT_FALSE(rangeContains("17.2"_s, "18.1"_s, { 17, 1, 0 }));
    EXPECT_FALSE(rangeContains("17.2"_s, "18.1"_s, { 18, 2, 0 }));
    EXPECT_TRUE(rangeContains("17.2"_s, "17"_s, { 17, 2, 0 }));
    EXPECT_FALSE(rangeContains("17.2"_s, "17"_s, { 17, 1, 0 }));

    EXPECT_TRUE(rangeContains("10.0.22000"_s, { }, { 10, 0, 22631 }));
}

TEST_F(QuirksTest, MalformedVersionsAndEmptyRangesAreRejected)
{
    for (auto string : { ""_s, " "_s, " 17"_s, ">=17"_s, "17.x"_s, "x"_s, "17."_s, ".17"_s, "17..2"_s, "17.2.1.0"_s, "-1"_s, "+17"_s, "17 18"_s, "v17"_s, "4294967296"_s })
        EXPECT_FALSE(WebCore::Version::parse(string).has_value()) << string.characters();

    EXPECT_FALSE(WebCore::VersionRange::create(std::nullopt, std::nullopt).has_value());
    EXPECT_FALSE(versionRange("18"_s, "17.9"_s).has_value());
    EXPECT_FALSE(versionRange("17.3"_s, "17.2"_s).has_value());
}

TEST_F(QuirksTest, OSVersionConditionsOnlyConstrainTheOSesTheyName)
{
    WebCore::OSVersionCondition condition;
    condition.add(WebCore::OSVersionCondition::OS::IOS, *versionRange("17"_s, "17"_s));
    condition.add(WebCore::OSVersionCondition::OS::MacOS, *versionRange("14.2"_s, { }));

    EXPECT_TRUE(condition.matches(WebCore::OSVersionCondition::OSVersion { WebCore::OSVersionCondition::OS::IOS, { 17, 4, 0 } }));
    EXPECT_FALSE(condition.matches(WebCore::OSVersionCondition::OSVersion { WebCore::OSVersionCondition::OS::IOS, { 18, 0, 0 } }));
    EXPECT_TRUE(condition.matches(WebCore::OSVersionCondition::OSVersion { WebCore::OSVersionCondition::OS::MacOS, { 15, 0, 0 } }));
    EXPECT_FALSE(condition.matches(WebCore::OSVersionCondition::OSVersion { WebCore::OSVersionCondition::OS::MacOS, { 14, 1, 0 } }));
    EXPECT_TRUE(condition.matches(WebCore::OSVersionCondition::OSVersion { WebCore::OSVersionCondition::OS::VisionOS, { 1, 0, 0 } }));
    EXPECT_TRUE(condition.matches(std::nullopt));
}

TEST_F(QuirksTest, OSVersionRowsAreKeptOnlyWhenTheOSVersionMatches)
{
    using enum WebCore::QuirkTableParseErrorKind;

    auto rowWith = [](StringView osVersion) {
        return makeString(R"({ "matches": ["*://*.example.com/*"], "osVersion": )"_s, osVersion, R"(, "behaviors": [{ "id": "ShouldAvoidStartingSelectionOnMouseDownOverPointerCursor" }] })"_s);
    };
    auto expectRejected = [&](ASCIILiteral osVersion, ASCIILiteral value) {
        auto result = WebCore::parseQuirkTable(rowWith(osVersion));
        EXPECT_TRUE(result.table.quirks.isEmpty()) << osVersion.characters();
        ASSERT_EQ(result.errors.size(), 1u) << osVersion.characters();
        EXPECT_EQ(result.errors[0].kind, InvalidOSVersion);
        EXPECT_EQ(result.errors[0].field, "osVersion"_s);
        EXPECT_EQ(result.errors[0].value, value) << osVersion.characters();
    };

    expectRejected(R"(">=17")"_s, { });
    expectRejected(R"({ })"_s, { });
    expectRejected(R"({ "toasterOS": { "min": "1" } })"_s, "toasterOS"_s);
    expectRejected(R"({ "iOS": "17" })"_s, "iOS"_s);
    expectRejected(R"({ "iOS": { } })"_s, "iOS"_s);
    expectRejected(R"({ "iOS": { "minimum": "17" } })"_s, "minimum"_s);
    expectRejected(R"({ "iOS": { "min": "~17" } })"_s, "~17"_s);
    expectRejected(R"({ "iOS": { "min": 17 } })"_s, "iOS"_s);
    expectRejected(R"({ "iOS": { "max": null } })"_s, "iOS"_s);
    expectRejected(R"({ "iOS": { "min": "" } })"_s, "iOS"_s);
    expectRejected(R"({ "iOS": { "min": "18", "max": "17" } })"_s, "iOS"_s);

    auto current = WebCore::OSVersionCondition::current();
    if (!current) {
        auto result = WebCore::parseQuirkTable(rowWith(R"({ "iOS": { "max": "0" }, "mac": { "max": "0" } })"_s));
        EXPECT_TRUE(result.errors.isEmpty()) << describeErrors(result.errors);
        EXPECT_EQ(result.table.quirks.size(), 1u);
        return;
    }

    EXPECT_GT(current->version.majorVersion(), 0u);
    auto nameOf = [](WebCore::OSVersionCondition::OS os) {
        return String { std::ranges::find(WebCore::OSVersionCondition::osNames, os, &std::pair<WebCore::OSVersionCondition::OS, ASCIILiteral>::first)->second };
    };
    auto name = nameOf(current->os);
    auto otherName = nameOf(current->os == WebCore::OSVersionCondition::OS::MacOS ? WebCore::OSVersionCondition::OS::IOS : WebCore::OSVersionCondition::OS::MacOS);
    auto isKept = [&](const String& osVersion) {
        auto result = WebCore::parseQuirkTable(rowWith(osVersion));
        EXPECT_TRUE(result.errors.isEmpty()) << describeErrors(result.errors);
        return !result.table.quirks.isEmpty();
    };

    EXPECT_TRUE(isKept(makeString("{ \""_s, name, "\": { \"min\": \"1\" } }"_s)));
    EXPECT_FALSE(isKept(makeString("{ \""_s, name, "\": { \"max\": \"0\" } }"_s)));
    EXPECT_TRUE(isKept(makeString("{ \""_s, otherName, "\": { \"max\": \"0\" } }"_s)));
    EXPECT_FALSE(isKept(makeString("{ \""_s, otherName, "\": { \"min\": \"1\" }, \""_s, name, "\": { \"max\": \"0\" } }"_s)));

    auto both = WebCore::parseQuirkTable(rowWith(makeString("{ \""_s, name, "\": { \"max\": \"0\" } }, \"available\": \"always\""_s)));
    EXPECT_TRUE(both.table.quirks.isEmpty());
    EXPECT_TRUE(both.errors.isEmpty());
}

TEST_F(QuirksTest, WebKitVersionRowsAreKeptOnlyWhenTheWebKitVersionMatches)
{
    using enum WebCore::QuirkTableParseErrorKind;

    auto rowWith = [](StringView webKitVersion) {
        return makeString(R"({ "matches": ["*://*.example.com/*"], "webKitVersion": )"_s, webKitVersion, R"(, "behaviors": [{ "id": "ShouldAvoidStartingSelectionOnMouseDownOverPointerCursor" }] })"_s);
    };
    auto expectRejected = [&](ASCIILiteral webKitVersion, const String& value) {
        auto result = WebCore::parseQuirkTable(rowWith(webKitVersion));
        EXPECT_TRUE(result.table.quirks.isEmpty()) << webKitVersion.characters();
        ASSERT_EQ(result.errors.size(), 1u) << webKitVersion.characters();
        EXPECT_EQ(result.errors[0].kind, InvalidWebKitVersion);
        EXPECT_EQ(result.errors[0].field, "webKitVersion"_s);
        EXPECT_EQ(result.errors[0].value, value) << webKitVersion.characters();
    };

    expectRejected(R"("627")"_s, { });
    expectRejected(R"({ })"_s, { });
    expectRejected(R"({ "minimum": "627" })"_s, "minimum"_s);
    expectRejected(R"({ "min": "~627" })"_s, "~627"_s);
    expectRejected(R"({ "min": 627 })"_s, { });
    expectRejected(R"({ "min": "628", "max": "627" })"_s, { });

    auto current = WebCore::currentWebKitVersion();
    if (!current) {
        auto result = WebCore::parseQuirkTable(rowWith(R"({ "max": "0" })"_s));
        EXPECT_TRUE(result.errors.isEmpty()) << describeErrors(result.errors);
        EXPECT_EQ(result.table.quirks.size(), 1u);
        return;
    }

    EXPECT_GT(current->majorVersion(), 0u);
    auto isKept = [&](StringView webKitVersion) {
        auto result = WebCore::parseQuirkTable(rowWith(webKitVersion));
        EXPECT_TRUE(result.errors.isEmpty()) << describeErrors(result.errors);
        return !result.table.quirks.isEmpty();
    };

    EXPECT_TRUE(isKept(R"({ "min": "1" })"_s));
    EXPECT_TRUE(isKept(R"({ "min": "1", "max": "4294967295" })"_s));
    EXPECT_FALSE(isKept(R"({ "max": "0" })"_s));
    EXPECT_FALSE(isKept(R"({ "min": "4294967295" })"_s));

    auto both = WebCore::parseQuirkTable(rowWith(R"({ "max": "0" }, "available": "always")"_s));
    EXPECT_TRUE(both.table.quirks.isEmpty());
    EXPECT_TRUE(both.errors.isEmpty());
}

TEST_F(QuirksTest, BehaviorsUnavailableInThisBuildAreDroppedWithoutAnError)
{
    auto result = parseRow(R"({ "matches": ["*://*.example.com/*"], "behaviors": [{ "id": "NeedsGoogleTranslateScrollingQuirk" }, { "id": "ShouldAvoidStartingSelectionOnMouseDownOverPointerCursor" }] })"_s);

    EXPECT_TRUE(result.errors.isEmpty());
    ASSERT_EQ(result.table.quirks.size(), 1u);
    EXPECT_EQ(result.table.quirks[0].behaviors.size(), WebCore::isEnabled(WebCore::BuildConditionID::iOSFamily) ? 2u : 1u);

    EXPECT_EQ(rowIsKept(R"({ "matches": ["*://*.example.com/*"], "behaviors": [{ "id": "NeedsGoogleTranslateScrollingQuirk" }] })"_s), WebCore::isEnabled(WebCore::BuildConditionID::iOSFamily));
}

TEST_F(QuirksTest, SiteSpecificQuirksResolveWithoutADocument)
{
    EXPECT_TRUE(resolveQuirksForTopURL("https://open.spotify.com/"_s).isBehaviorEnabled(WebCore::QuirkBehaviorID::ShouldAvoidStartingSelectionOnMouseDownOverPointerCursor));
    EXPECT_TRUE(resolveQuirksForTopURL("https://www.scribd.com/"_s).isBehaviorEnabled(WebCore::QuirkBehaviorID::NeedsReuseLiveRangeForSelectionUpdateQuirk));

    EXPECT_FALSE(resolveQuirksForTopURL("https://www.example.com/"_s).hasBehaviors());
}

static Vector<String> scriptsForScriptURL(const WebCore::QuirksData& quirks, ASCIILiteral scriptURLString)
{
    Vector<String> scripts;
    WebCore::URLMatchContext scriptURLContext { URL { scriptURLString } };

    for (const auto& behavior : quirks.behaviors()) {
        if (!behavior.script.isEmpty() && behavior.secondaryURLConditionMatches(scriptURLContext))
            scripts.append(behavior.script);
    }

    return scripts;
}

TEST_F(QuirksTest, ScriptQuirkWithoutAScriptURLMatchAppliesToEveryScript)
{
    auto quirks = resolveQuirksForTopURL("https://www.iheart.com/"_s);

    auto scripts = scriptsForScriptURL(quirks, "https://cdn.example.com/vendor.js"_s);
    ASSERT_EQ(scripts.size(), 1u);
    EXPECT_TRUE(scripts[0].contains("app=listen:60"_s));
}

TEST_F(QuirksTest, ScriptQuirkWithAScriptURLMatchAppliesOnlyToMatchingScripts)
{
    auto quirks = resolveQuirksForTopURL("https://ceac.state.gov/GenNIV/Default.aspx"_s);

    auto scripts = scriptsForScriptURL(quirks, "https://ceac.state.gov/js/CheckBrowserClose.js"_s);
    ASSERT_EQ(scripts.size(), 1u);
    EXPECT_TRUE(scripts[0].contains("__ceacBeforeUnloadFix"_s));

    EXPECT_TRUE(scriptsForScriptURL(quirks, "https://ceac.state.gov/js/Other.js"_s).isEmpty());
}

TEST_F(QuirksTest, BaiduChatInputScriptGetsAChromeTokenInTheUserAgent)
{
    constexpr auto chatInputScriptURL = "https://pss.bdstatic.com/r/www/cache/static/molecules/app/chat-input/result_842a591.js"_s;

    auto quirks = resolveQuirksForTopURL("https://www.baidu.com/s?wd=test"_s);
    auto scripts = scriptsForScriptURL(quirks, chatInputScriptURL);
#if PLATFORM(MAC)
    ASSERT_EQ(scripts.size(), 1u);
    // The Chrome token is only returned to callers whose stack includes the chat-input script, so that other
    // scripts on the page keep seeing the real user agent.
    EXPECT_TRUE(scripts[0].contains("Navigator.prototype"_s));
    EXPECT_TRUE(scripts[0].contains("new Error().stack"_s));
    EXPECT_TRUE(scripts[0].contains(" Chrome/152.0.0.0"_s));
    EXPECT_FALSE(scripts[0].contains("Android"_s));

    EXPECT_TRUE(scriptsForScriptURL(quirks, "https://pss.bdstatic.com/r/www/cache/static/protocol/https/bundles/result.js"_s).isEmpty());
    EXPECT_TRUE(scriptsForScriptURL(quirks, "https://pss.bdstatic.com/r/www/cache/static/molecules/app/other/result.js"_s).isEmpty());
    EXPECT_TRUE(scriptsForScriptURL(quirks, "https://pss.bdstatic.com/other/molecules/app/chat-input/result.js"_s).isEmpty());
    EXPECT_TRUE(scriptsForScriptURL(quirks, "https://cdn.example.com/r/www/cache/static/molecules/app/chat-input/result.js"_s).isEmpty());
#else
    // The bug is a hold-Space shortcut on macOS, so other platforms do not spoof the user agent.
    EXPECT_TRUE(scripts.isEmpty());
#endif

    // Only www.baidu.com is covered. The apex, other Baidu subdomains, the script host itself and look-alike
    // domains do not load the chat-input script with the Chrome token.
    for (auto topURL : { "https://baidu.com/"_s, "https://tieba.baidu.com/"_s, "https://pss.bdstatic.com/"_s, "https://www.notbaidu.com/"_s, "https://www.example.com/"_s })
        EXPECT_TRUE(scriptsForScriptURL(resolveQuirksForTopURL(topURL), chatInputScriptURL).isEmpty()) << topURL.characters();
}

TEST_F(QuirksTest, DuolingoEnglishTestGetsAChromeTokenInTheUserAgent)
{
    for (auto url : { "https://englishtest.duolingo.com/practice"_s, "https://englishtest.duolingo.com/test/practice"_s, "https://englishtest.duolingo.cn/practice"_s }) {
#if PLATFORM(COCOA)
        EXPECT_EQ(customUserAgentFor(url), String { "TestBase/1.0 (KHTML, like Gecko, like Chrome/157.) Trailer/1.0"_s }) << url.characters();
#else
        EXPECT_FALSE(customUserAgentFor(url).has_value()) << url.characters();
#endif
    }

    for (auto url : { "https://www.duolingo.com/"_s, "https://duolingo.com/"_s, "https://www.duolingo.cn/"_s, "https://englishtest.duolingo.com.attacker.com/"_s, "https://notenglishtest.duolingo.com/"_s })
        EXPECT_FALSE(customUserAgentFor(url).has_value()) << url.characters();
}

TEST_F(QuirksTest, DocumentsWithoutAScriptQuirkGetNoParameters)
{
    auto quirks = resolveQuirksForTopURL("https://www.example.com/"_s);
    EXPECT_FALSE(quirks.isBehaviorEnabled(WebCore::QuirkBehaviorID::NeedsScriptToEvaluateBeforeRunningScriptFromURLQuirk));
    EXPECT_TRUE(scriptsForScriptURL(quirks, "https://www.example.com/app.js"_s).isEmpty());
}

static WebCore::QuirkBehavior behaviorWithScript(ASCIILiteral script, ASCIILiteral secondaryURL = { })
{
    WebCore::QuirkBehavior behavior { .id = WebCore::QuirkBehaviorID::NeedsScriptToEvaluateBeforeRunningScriptFromURLQuirk, .script = String { script } };
    if (!secondaryURL.isNull())
        behavior.secondaryURL = { *WebCore::QuirkMatchPattern::parse(secondaryURL) };
    return behavior;
}

static WebCore::QuirkBehavior behaviorWithElementSelector(ASCIILiteral selector)
{
    return { .id = WebCore::QuirkBehaviorID::ShouldDispatchSimulatedMouseEventsQuirk, .elementSelector = String { selector } };
}

TEST_F(QuirksTest, ParametersAreOnlyReturnedForTheBehaviorThatSuppliedThem)
{
    const auto behaviors = WTF::toArray({
        WebCore::QuirkBehavior { .id = WebCore::QuirkBehaviorID::ShouldAvoidStartingSelectionOnMouseDownOverPointerCursor },
        behaviorWithScript("script"_s),
    });

    WebCore::QuirksData quirks;
    for (const auto& behavior : behaviors)
        quirks.addBehavior(behavior);

    WebCore::URLMatchContext context { URL { "https://www.example.com/app.js"_s } };

    EXPECT_TRUE(quirks.isBehaviorEnabled(WebCore::QuirkBehaviorID::ShouldAvoidStartingSelectionOnMouseDownOverPointerCursor));
    EXPECT_EQ(scriptsForScriptURL(quirks, "https://www.example.com/app.js"_s), Vector<String> { "script"_str });
}

TEST_F(QuirksTest, OneQuirkCanCarryDifferentParametersForDifferentScriptURLs)
{
    static constexpr auto firstScriptURL = "*://first.example.com/*"_s;
    static constexpr auto secondScriptURL = "*://second.example.com/*"_s;

    const auto behaviors = WTF::toArray({
        behaviorWithScript("firstScript"_s, firstScriptURL),
        behaviorWithScript("secondScript"_s, secondScriptURL),
    });

    WebCore::QuirksData quirks;
    for (const auto& behavior : behaviors)
        quirks.addBehavior(behavior);

    EXPECT_EQ(scriptsForScriptURL(quirks, "https://first.example.com/a.js"_s), Vector<String> { "firstScript"_str });
    EXPECT_EQ(scriptsForScriptURL(quirks, "https://second.example.com/b.js"_s), Vector<String> { "secondScript"_str });

    EXPECT_TRUE(scriptsForScriptURL(quirks, "https://third.example.com/c.js"_s).isEmpty());

    constexpr auto id = WebCore::QuirkBehaviorID::NeedsScriptToEvaluateBeforeRunningScriptFromURLQuirk;
    EXPECT_TRUE(quirks.behaviorAppliesToURL(id, URL { "https://first.example.com/a.js"_s }));
    EXPECT_TRUE(quirks.behaviorAppliesToURL(id, URL { "https://second.example.com/b.js"_s }));
    EXPECT_FALSE(quirks.behaviorAppliesToURL(id, URL { "https://third.example.com/c.js"_s }));

    quirks.addBehavior(behaviorWithScript("unscopedScript"_s));
    EXPECT_TRUE(quirks.behaviorAppliesToURL(id, URL { "https://third.example.com/c.js"_s }));
}

TEST_F(QuirksTest, EveryMatchingRowContributesWhenSeveralSupplyTheSameBehavior)
{
    static constexpr auto anyScriptURL = "*://*/*"_s;

    const auto behaviors = WTF::toArray({
        behaviorWithScript("firstScript"_s, anyScriptURL),
        behaviorWithScript("secondScript"_s, anyScriptURL),
    });

    WebCore::QuirksData quirks;
    for (const auto& behavior : behaviors)
        quirks.addBehavior(behavior);

    Vector<String> expected { "firstScript"_str, "secondScript"_str };
    EXPECT_EQ(scriptsForScriptURL(quirks, "https://first.example.com/a.js"_s), expected);
}

TEST_F(QuirksTest, IdenticalBehaviorsWithParametersAreRecordedOnce)
{
    static constexpr auto anyScriptURL = "*://*/*"_s;
    const auto behavior = behaviorWithScript("script"_s, anyScriptURL);

    WebCore::QuirksData quirks;
    quirks.addBehavior(behavior);
    quirks.addBehavior(behavior);

    WebCore::QuirksData other;
    other.addBehavior(behavior);
    quirks.merge(other);

    Vector<String> expected { "script"_str };
    EXPECT_EQ(scriptsForScriptURL(quirks, "https://example.com/a.js"_s), expected);
}

#if PLATFORM(MAC)
TEST_F(QuirksTest, RowsSplitAcrossPathAndFragmentEachApply)
{
    auto id = WebCore::QuirkBehaviorID::IsNeverRichlyEditableForTouchBarQuirk;

    EXPECT_TRUE(resolveQuirksForTopURL("https://www.icloud.com/notes/"_s).isBehaviorEnabled(id));
    EXPECT_TRUE(resolveQuirksForTopURL("https://www.icloud.com/#notes"_s).isBehaviorEnabled(id));
    EXPECT_FALSE(resolveQuirksForTopURL("https://www.icloud.com/mail/"_s).isBehaviorEnabled(id));
}

TEST_F(QuirksTest, AnIdenticalBehaviorFromSeveralRowsIsRecordedOnce)
{
    auto id = WebCore::QuirkBehaviorID::IsNeverRichlyEditableForTouchBarQuirk;

    EXPECT_EQ(resolveQuirksForTopURL("https://www.icloud.com/notes/#notes"_s).behaviorsMatching(id).size(), 1u);
}
#endif

static Vector<String> elementSelectorsFor(const WebCore::QuirksData& quirks, WebCore::QuirkBehaviorID id)
{
    return WTF::compactMap(quirks.behaviors(), [&](const auto& behavior) -> std::optional<String> {
        if (behavior.id == id && !behavior.elementSelector.isNull())
            return behavior.elementSelector;
        return std::nullopt;
    });
}

TEST_F(QuirksTest, ASecondaryURLConditionIsRecordedOnTheBehavior)
{
    auto scoped = behaviorWithScript("script"_s, "*://cdn.example.com/*"_s);
    ASSERT_FALSE(scoped.secondaryURL.isEmpty());
    EXPECT_TRUE(scoped.secondaryURLConditionMatches(WebCore::URLMatchContext { URL { "https://cdn.example.com/a.js"_s } }));
    EXPECT_FALSE(scoped.secondaryURLConditionMatches(WebCore::URLMatchContext { URL { "https://other.example.com/a.js"_s } }));

    auto unscoped = behaviorWithScript("script"_s);
    EXPECT_TRUE(unscoped.secondaryURL.isEmpty());
    EXPECT_TRUE(unscoped.secondaryURLConditionMatches(WebCore::URLMatchContext { URL { "https://other.example.com/a.js"_s } }));
}

TEST_F(QuirksTest, BehaviorAppliesToURLRequiresTheBehaviorToBeEnabled)
{
    WebCore::QuirksData quirks;
    quirks.addBehavior(WebCore::QuirkBehavior { .id = WebCore::QuirkBehaviorID::ShouldAvoidStartingSelectionOnMouseDownOverPointerCursor });

    EXPECT_FALSE(quirks.behaviorAppliesToURL(WebCore::QuirkBehaviorID::NeedsScriptToEvaluateBeforeRunningScriptFromURLQuirk, URL { "https://www.example.com/a.js"_s }));
    EXPECT_TRUE(quirks.behaviorAppliesToURL(WebCore::QuirkBehaviorID::ShouldAvoidStartingSelectionOnMouseDownOverPointerCursor, URL { "https://www.example.com/a.js"_s }));
}

TEST_F(QuirksTest, MediaRangeRewriteAppliesOnlyToBingRequestURLs)
{
    constexpr auto id = WebCore::QuirkBehaviorID::NeedsMediaRewriteRangeRequestQuirk;

    auto bing = resolveQuirksForTopURL("https://www.bing.com/videos"_s);
    EXPECT_TRUE(bing.behaviorAppliesToURL(id, URL { "https://th.bing.com/video.mp4"_s }));
    EXPECT_FALSE(bing.behaviorAppliesToURL(id, URL { "https://cdn.example.com/video.mp4"_s }));

    EXPECT_FALSE(resolveQuirksForTopURL("https://www.example.com/"_s).behaviorAppliesToURL(id, URL { "https://th.bing.com/video.mp4"_s }));
}

TEST_F(QuirksTest, FirstPartyCookieBlockingLatchModeAppliesOnlyToTheRedirectingSiteOfEachPair)
{
    auto latchMode = [](ASCIILiteral firstParty, ASCIILiteral request, ASCIILiteral redirecting) {
        return WebCore::Quirks::needsFirstPartyCookieBlockingLatchModeQuirk(URL { firstParty }, URL { request }, URL { redirecting });
    };

    EXPECT_TRUE(latchMode("https://www.yahoo.com/"_s, "https://mail.yahoo.com/"_s, "https://login.ymail.com/"_s));
    EXPECT_TRUE(latchMode("https://aol.com/"_s, "https://aol.com/mail"_s, "https://aolmail.com/"_s));
    EXPECT_TRUE(latchMode("https://www.google.com/"_s, "https://accounts.google.com/"_s, "https://lh3.googleusercontent.com/"_s));

    EXPECT_FALSE(latchMode("https://www.yahoo.com/"_s, "https://www.yahoo.com/"_s, "https://aolmail.com/"_s));
    EXPECT_FALSE(latchMode("https://aol.com/"_s, "https://aol.com/"_s, "https://ymail.com/"_s));
    EXPECT_FALSE(latchMode("https://www.google.com/"_s, "https://www.google.com/"_s, "https://ymail.com/"_s));
    EXPECT_FALSE(latchMode("https://www.yahoo.com/"_s, "https://www.yahoo.com/"_s, "https://www.example.com/"_s));
    EXPECT_FALSE(latchMode("https://www.example.com/"_s, "https://www.example.com/"_s, "https://ymail.com/"_s));

    EXPECT_FALSE(latchMode("https://www.yahoo.com/"_s, "https://www.example.com/"_s, "https://ymail.com/"_s));
}

// The third-party IP address cookie cap compares a same-site subresource's address with the first party's.
// These pairs are one owner serving its own hosts from unrelated address ranges.
TEST_F(QuirksTest, SameOwnerThirdPartyIPAddressQuirkCoversGoogleAndYouTubeHosts)
{
    auto shareSingleOwner = [](ASCIILiteral firstParty, ASCIILiteral request) {
        return WebCore::Quirks::needsSameOwnerThirdPartyIPAddressQuirk(URL { firstParty }, URL { request });
    };

    EXPECT_TRUE(shareSingleOwner("https://www.google.com/"_s, "https://www.example.com/"_s));
    EXPECT_TRUE(shareSingleOwner("https://google.com/"_s, "https://ssl.gstatic.com/x.js"_s));
    EXPECT_TRUE(shareSingleOwner("https://www.google.de/"_s, "https://consent.google.de/"_s));
    EXPECT_TRUE(shareSingleOwner("https://www.google.co.uk/"_s, "https://consent.google.co.uk/"_s));
    EXPECT_TRUE(shareSingleOwner("https://www.google.de/"_s, "https://maps.google.de/"_s));
    EXPECT_TRUE(shareSingleOwner("https://www.google.co.uk/"_s, "https://ogs.google.co.uk/"_s));
    EXPECT_TRUE(shareSingleOwner("https://www.youtube.com/"_s, "https://consent.youtube.com/"_s));
    EXPECT_TRUE(shareSingleOwner("https://www.youtube.com/"_s, "https://m.youtube.com/"_s));
    EXPECT_TRUE(shareSingleOwner("https://m.youtube.com/"_s, "https://www.youtube.com/youtubei/v1/next"_s));

    EXPECT_FALSE(shareSingleOwner("https://www.google.de/"_s, "https://www.example.com/"_s));
    EXPECT_FALSE(shareSingleOwner("https://www.youtube.com/"_s, "https://consent.example.com/"_s));
    EXPECT_FALSE(shareSingleOwner("https://www.youtube.com/"_s, "https://m.notyoutube.com/"_s));
    EXPECT_FALSE(shareSingleOwner("https://www.example.com/"_s, "https://consent.example.com/"_s));
    EXPECT_FALSE(shareSingleOwner("https://www.example.com/"_s, "https://consent.google.com/"_s));
    EXPECT_FALSE(shareSingleOwner("https://www.notyoutube.com/"_s, "https://m.notyoutube.com/"_s));
}

TEST_F(QuirksTest, PublicSuffixPatternsMatchMultiLabelHosts)
{
    auto matches = [](ASCIILiteral patternString, ASCIILiteral urlString) {
        auto pattern = WebCore::QuirkMatchPattern::parse(patternString);
        EXPECT_TRUE(pattern) << patternString.characters();
        return pattern && pattern->matches(WebCore::URLMatchContext { URL { urlString } });
    };

    EXPECT_TRUE(matches("*://consent.google.*/*"_s, "https://consent.google.com/"_s));
    EXPECT_TRUE(matches("*://consent.google.*/*"_s, "https://consent.google.de/"_s));
    EXPECT_TRUE(matches("*://consent.google.*/*"_s, "https://consent.google.co.uk/"_s));
    EXPECT_FALSE(matches("*://consent.google.*/*"_s, "https://www.google.de/"_s));
    EXPECT_FALSE(matches("*://consent.google.*/*"_s, "https://google.de/"_s));
    EXPECT_FALSE(matches("*://consent.google.*/*"_s, "https://consent.example.de/"_s));
    EXPECT_FALSE(matches("*://consent.google.*/*"_s, "https://a.consent.google.de/"_s));

    EXPECT_TRUE(matches("*://*.consent.google.*/*"_s, "https://consent.google.de/"_s));
    EXPECT_TRUE(matches("*://*.consent.google.*/*"_s, "https://a.consent.google.de/"_s));
    EXPECT_FALSE(matches("*://*.consent.google.*/*"_s, "https://notconsent.google.de/"_s));
}

TEST_F(QuirksTest, UserInteractionQuirkDomainsAreKinjaAndYouTube)
{
    auto domains = WebCore::Quirks::domainsWhoseUserInteractionEnablesAQuirk();
    EXPECT_EQ(domains.size(), 2u);
    EXPECT_TRUE(domains.contains(WebCore::RegistrableDomain { URL { "https://kinja.com/"_s } }));
    EXPECT_TRUE(domains.contains(WebCore::RegistrableDomain { URL { "https://youtube.com/"_s } }));
}

TEST_F(QuirksTest, KinjaLoginQuirkCarriesTheLoginSiteAndTheScriptThatOpensTheLoginForm)
{
    auto quirks = resolveQuirksForTopURL("https://jalopnik.com/"_s);
    auto behaviors = quirks.behaviorsMatching(WebCore::QuirkBehaviorID::NeedsKinjaLoginStorageAccessQuirk);
    ASSERT_EQ(behaviors.size(), 1u);
    EXPECT_TRUE(behaviors[0].script.contains("js_header-userbutton"_s));
    EXPECT_TRUE(behaviors[0].secondaryURLConditionMatches(WebCore::URLMatchContext { URL { "https://kinja.com/"_s } }));
    EXPECT_FALSE(behaviors[0].secondaryURLConditionMatches(WebCore::URLMatchContext { URL { "https://www.example.com/"_s } }));
}

#if PLATFORM(IOS_FAMILY)
TEST_F(QuirksTest, FacebookStoriesCreationFormAppliesOnlyToTheStoriesCreationPath)
{
    constexpr auto id = WebCore::QuirkBehaviorID::NeedsFacebookStoriesCreationFormQuirk;

    auto facebook = resolveQuirksForTopURL("https://www.facebook.com/"_s);
    EXPECT_TRUE(facebook.behaviorAppliesToURL(id, URL { "https://www.facebook.com/stories/create/"_s }));
    EXPECT_FALSE(facebook.behaviorAppliesToURL(id, URL { "https://www.facebook.com/stories/"_s }));
    EXPECT_FALSE(facebook.behaviorAppliesToURL(id, URL { "https://www.facebook.com/"_s }));

    EXPECT_FALSE(resolveQuirksForTopURL("https://www.example.com/"_s).behaviorAppliesToURL(id, URL { "https://www.example.com/stories/create/"_s }));
}
#endif

TEST_F(QuirksTest, LogoutCookieCleanupAppliesOnlyToTheLogoutEndpoint)
{
    constexpr auto id = WebCore::QuirkBehaviorID::NeedsLogoutCookieCleanupQuirk;

    auto claude = resolveQuirksForTopURL("https://claude.ai/chat"_s);
    EXPECT_TRUE(claude.behaviorAppliesToURL(id, URL { "https://claude.ai/api/auth/logout"_s }));
    for (auto urlString : { "https://claude.ai/api/auth/logout/"_s, "https://claude.ai/api/auth/login"_s, "https://api.claude.ai/api/auth/logout"_s, "https://claude.com/api/auth/logout"_s })
        EXPECT_FALSE(claude.behaviorAppliesToURL(id, URL { urlString }));

    EXPECT_FALSE(resolveQuirksForTopURL("https://www.example.com/"_s).behaviorAppliesToURL(id, URL { "https://claude.ai/api/auth/logout"_s }));
}

TEST_F(QuirksTest, LogoutCookieCleanupCarriesTheCookiesToDelete)
{
    auto behaviors = resolveQuirksForTopURL("https://claude.ai/"_s).behaviorsMatching(WebCore::QuirkBehaviorID::NeedsLogoutCookieCleanupQuirk);
    ASSERT_EQ(behaviors.size(), 1u);

    Vector<String> expected { "__ssid"_str, "__cf_bm"_str, "anthropic-device-id"_str, "lastActiveOrg"_str, "activitySessionId"_str };
    EXPECT_EQ(behaviors[0].cookieNames, expected);
}

#if PLATFORM(IOS_FAMILY)
TEST_F(QuirksTest, OneDrivePopupBypassRequiresAOneDriveTarget)
{
    constexpr auto id = WebCore::QuirkBehaviorID::ShouldAllowPopupFromMicrosoftOfficeToOneDrive;

    auto m365 = resolveQuirksForTopURL("https://m365.cloud.microsoft/"_s);
    EXPECT_TRUE(m365.behaviorAppliesToURL(id, URL { "https://onedrive.live.com/edit"_s }));
    EXPECT_TRUE(m365.behaviorAppliesToURL(id, URL { "https://foo.onedrive.live.com/"_s }));
    EXPECT_FALSE(m365.behaviorAppliesToURL(id, URL { "https://xonedrive.live.com/"_s }));
    EXPECT_FALSE(m365.behaviorAppliesToURL(id, URL { "https://live.com/"_s }));

    EXPECT_FALSE(resolveQuirksForTopURL("https://www.example.com/"_s).behaviorAppliesToURL(id, URL { "https://onedrive.live.com/edit"_s }));
}

TEST_F(QuirksTest, ChromeOSUserAgentAppliesOnlyToTheWordEditorScriptInItsFrame)
{
    constexpr auto id = WebCore::QuirkBehaviorID::NeedsChromeOSNavigatorUserAgentQuirk;
    constexpr auto editorFrameURL = "https://word-edit.officeapps.live.com/we/wordeditorframe.aspx"_s;

    auto editorFrame = resolveQuirksForEmbeddedDocument("https://onedrive.live.com/"_s, editorFrameURL);
    EXPECT_TRUE(editorFrame.behaviorAppliesToURL(id, URL { "https://cdn.example.com/we/wordeditords.js"_s }));
    EXPECT_FALSE(editorFrame.behaviorAppliesToURL(id, URL { "https://cdn.example.com/we/other.js"_s }));

    EXPECT_FALSE(resolveQuirksForEmbeddedDocument("https://onedrive.live.com/"_s, "https://word-edit.officeapps.live.com/we/other.aspx"_s).isBehaviorEnabled(id));
    EXPECT_FALSE(resolveQuirksForEmbeddedDocument("https://www.example.com/"_s, editorFrameURL).isBehaviorEnabled(id));
    EXPECT_FALSE(resolveQuirksForTopURL(editorFrameURL).isBehaviorEnabled(id));
    EXPECT_FALSE(resolveQuirksForTopURL("https://onedrive.live.com/"_s).isBehaviorEnabled(id));
}
#endif

TEST_F(QuirksTest, AddingAndRemovingBehaviorsKeepsTheEnabledFlagInSync)
{
    const auto onFirst = behaviorWithElementSelector(".first"_s);
    const auto onSecond = behaviorWithElementSelector(".second"_s);

    WebCore::QuirksData quirks;
    EXPECT_FALSE(quirks.hasBehaviors());
    EXPECT_FALSE(quirks.isBehaviorEnabled(WebCore::QuirkBehaviorID::ShouldDispatchSimulatedMouseEventsQuirk));

    quirks.addBehavior(onFirst);
    quirks.addBehavior(onSecond);
    EXPECT_TRUE(quirks.hasBehaviors());
    EXPECT_TRUE(quirks.isBehaviorEnabled(WebCore::QuirkBehaviorID::ShouldDispatchSimulatedMouseEventsQuirk));
    EXPECT_EQ(elementSelectorsFor(quirks, WebCore::QuirkBehaviorID::ShouldDispatchSimulatedMouseEventsQuirk), (Vector<String> { ".first"_str, ".second"_str }));

    quirks.setEnabled(onFirst.id, false);
    EXPECT_FALSE(quirks.isBehaviorEnabled(WebCore::QuirkBehaviorID::ShouldDispatchSimulatedMouseEventsQuirk));
    EXPECT_TRUE(quirks.behaviors().isEmpty());
    EXPECT_FALSE(quirks.hasBehaviors());

    quirks.addBehavior(onSecond);
    EXPECT_TRUE(quirks.isBehaviorEnabled(WebCore::QuirkBehaviorID::ShouldDispatchSimulatedMouseEventsQuirk));
    EXPECT_EQ(elementSelectorsFor(quirks, WebCore::QuirkBehaviorID::ShouldDispatchSimulatedMouseEventsQuirk), Vector<String> { ".second"_str });
}

TEST_F(QuirksTest, MergeUnionsFlagsAndConcatenatesBehaviors)
{
    const auto onFirst = behaviorWithElementSelector(".first"_s);
    const auto onSecond = behaviorWithElementSelector(".second"_s);

    WebCore::QuirksData quirks;
    quirks.addBehavior(onFirst);

    WebCore::QuirksData other;
    other.addBehavior(onSecond);
    other.addBehavior(WebCore::QuirkBehavior { .id = WebCore::QuirkBehaviorID::ShouldAvoidStartingSelectionOnMouseDownOverPointerCursor });

    quirks.merge(other);

    EXPECT_TRUE(quirks.isBehaviorEnabled(WebCore::QuirkBehaviorID::ShouldDispatchSimulatedMouseEventsQuirk));
    EXPECT_TRUE(quirks.isBehaviorEnabled(WebCore::QuirkBehaviorID::ShouldAvoidStartingSelectionOnMouseDownOverPointerCursor));
    EXPECT_EQ(elementSelectorsFor(quirks, WebCore::QuirkBehaviorID::ShouldDispatchSimulatedMouseEventsQuirk), (Vector<String> { ".first"_str, ".second"_str }));
}

#if ENABLE(TOUCH_EVENTS) || ENABLE(TOUCH_EVENT_REGIONS)
TEST_F(QuirksTest, SitesThatOnlyNeedSimulatedMouseEventsOnSomeElementsCarryASelector)
{
    for (auto urlString : { "https://www.facebook.com/"_s, "https://www.tiktok.com/"_s }) {
        auto quirks = resolveQuirksForTopURL(urlString);
        EXPECT_TRUE(quirks.isBehaviorEnabled(WebCore::QuirkBehaviorID::ShouldDispatchSimulatedMouseEventsQuirk));
        EXPECT_EQ(elementSelectorsFor(quirks, WebCore::QuirkBehaviorID::ShouldDispatchSimulatedMouseEventsQuirk), Vector<String> { String { onSliderRole } });
    }

    auto myBinder = resolveQuirksForTopURL("https://mybinder.org/"_s);
    EXPECT_TRUE(myBinder.isBehaviorEnabled(WebCore::QuirkBehaviorID::ShouldDispatchSimulatedMouseEventsQuirk));
    EXPECT_EQ(elementSelectorsFor(myBinder, WebCore::QuirkBehaviorID::ShouldDispatchSimulatedMouseEventsQuirk), Vector<String> { String { onDockPanelTabBar } });
}

TEST_F(QuirksTest, SitesThatNeedSimulatedMouseEventsEverywhereCarryNoSelector)
{
    for (auto urlString : { "https://www.airtable.com/"_s, "https://www.flipkart.com/"_s, "https://www.amazon.com/"_s, "https://soundcloud.com/"_s, "https://www.wix.com/"_s }) {
        auto quirks = resolveQuirksForTopURL(urlString);
        EXPECT_TRUE(quirks.isBehaviorEnabled(WebCore::QuirkBehaviorID::ShouldDispatchSimulatedMouseEventsQuirk));
        EXPECT_TRUE(elementSelectorsFor(quirks, WebCore::QuirkBehaviorID::ShouldDispatchSimulatedMouseEventsQuirk).isEmpty());
    }
}
#endif // ENABLE(TOUCH_EVENTS) || ENABLE(TOUCH_EVENT_REGIONS)

// ENABLE(TOUCH_EVENTS), ENABLE(IOS_TOUCH_EVENTS) and HAVE(PIP_SKIP_PREROLL) are on only with the Apple internal SDK, so
// fast/quirks/active-quirks-by-domain.html leaves these quirks out and they are checked here instead.
TEST_F(QuirksTest, SDKDependentQuirksFollowTheirBuildConditions)
{
    constexpr auto nativeTaps = WebCore::QuirkBehaviorID::ShouldAllowNativeTapsOnMediaElementsQuirk;
    constexpr auto pointerOut = WebCore::QuirkBehaviorID::ShouldDispatchPointerOutAndLeaveAfterHandlingSyntheticClick;
    constexpr auto touchMove = WebCore::QuirkBehaviorID::ShouldPreventTouchMoveDispatchQuirk;
    constexpr auto touchEnd = WebCore::QuirkBehaviorID::ShouldPreventTouchEndDispatchQuirk;
    constexpr auto adSkippingInPip = WebCore::QuirkBehaviorID::ShouldDisableAdSkippingInPip;

    auto linkedIn = resolveQuirksForTopURL("https://www.linkedin.com/"_s);
    auto outlook = resolveQuirksForTopURL("https://outlook.live.com/"_s);
    auto netflix = resolveQuirksForTopURL("https://www.netflix.com/"_s);
    auto soylent = resolveQuirksForTopURL("https://soylent.com/"_s);
    auto yahoo = resolveQuirksForTopURL("https://www.yahoo.com/"_s);
    auto hboMax = resolveQuirksForTopURL("https://play.hbomax.com/"_s);

#if HAVE(PIP_SKIP_PREROLL)
    EXPECT_TRUE(hboMax.isBehaviorEnabled(adSkippingInPip));
#else
    EXPECT_FALSE(hboMax.isBehaviorEnabled(adSkippingInPip));
#endif

#if PLATFORM(IOS_FAMILY) && ENABLE(IOS_TOUCH_EVENTS)
    EXPECT_EQ(elementSelectorsFor(linkedIn, nativeTaps), Vector<String> { "video.vjs-tech, audio.vjs-tech"_str });
#else
    EXPECT_FALSE(linkedIn.isBehaviorEnabled(nativeTaps));
#endif

#if ENABLE(TOUCH_EVENTS)
    EXPECT_TRUE(netflix.isBehaviorEnabled(pointerOut));
    EXPECT_TRUE(soylent.isBehaviorEnabled(pointerOut));
    EXPECT_EQ(elementSelectorsFor(outlook, touchMove), Vector<String> { ".ms-Suggestions, .ms-Suggestions *"_str });
    EXPECT_EQ(elementSelectorsFor(yahoo, touchEnd), Vector<String> { ".DPvwYc.sm8sCf, .vjs-subs-cap-button.vjs-menu-button"_str });
#else
    EXPECT_FALSE(netflix.isBehaviorEnabled(pointerOut));
    EXPECT_FALSE(soylent.isBehaviorEnabled(pointerOut));
    EXPECT_FALSE(outlook.isBehaviorEnabled(touchMove));
    EXPECT_FALSE(yahoo.isBehaviorEnabled(touchEnd));
#endif
}

static bool matchesSelector(ASCIILiteral selector, const WebCore::Node* node)
{
    return WebCore::Quirks::elementMatchesSelectorCondition(selector, node);
}

TEST_F(QuirksTest, ATargetThatIsNotAnElementAndHasNoParentElementNeverMatches)
{
    auto page = TestPageHarness::create();
    page.loadHTML("<!DOCTYPE html><div role='slider'></div>"_s);

    EXPECT_FALSE(matchesSelector(onSliderRole, nullptr));
    EXPECT_FALSE(matchesSelector(onSliderRole, &page.document()));
}

TEST_F(QuirksTest, AnElementTargetIsMatchedAgainstTheSelectorItself)
{
    auto page = TestPageHarness::create();
    page.loadHTML("<!DOCTYPE html><div id='slider' role='slider'></div><div id='plain'></div>"_s);

    EXPECT_TRUE(matchesSelector(onSliderRole, page.getElementById("slider"_s).get()));
    EXPECT_FALSE(matchesSelector(onSliderRole, page.getElementById("plain"_s).get()));
}

TEST_F(QuirksTest, DescendantsMatchOnlyBecauseTheSelectorReachesDownToThem)
{
    auto page = TestPageHarness::create();
    page.loadHTML("<!DOCTYPE html><div role='slider'><span><b id='thumb'>x</b></span></div>"_s);

    RefPtr thumb = page.getElementById("thumb"_s);

    EXPECT_TRUE(matchesSelector(onSliderRole, thumb.get()));

    EXPECT_FALSE(matchesSelector("[role=slider]"_s, thumb.get()));
}

TEST_F(QuirksTest, TextNodeTargetsResolveToTheirParentElement)
{
    auto page = TestPageHarness::create();
    page.loadHTML("<!DOCTYPE html><div role='slider'><b id='thumb'>inside</b></div><p id='plain'>outside</p>"_s);

    RefPtr inside = page.getElementById("thumb"_s)->firstChild();
    ASSERT_TRUE(inside && inside->isTextNode());
    EXPECT_TRUE(matchesSelector(onSliderRole, inside.get()));

    RefPtr outside = page.getElementById("plain"_s)->firstChild();
    ASSERT_TRUE(outside && outside->isTextNode());
    EXPECT_FALSE(matchesSelector(onSliderRole, outside.get()));
}

TEST_F(QuirksTest, DetachedTargetsAreStillMatchedAgainstTheirOwnSubtree)
{
    auto page = TestPageHarness::create();
    page.loadHTML("<!DOCTYPE html><div id='slider' role='slider'><b id='thumb'>x</b></div>"_s);

    RefPtr slider = page.getElementById("slider"_s);
    RefPtr thumb = page.getElementById("thumb"_s);
    ASSERT_FALSE(slider->remove().hasException());

    EXPECT_TRUE(matchesSelector(onSliderRole, slider.get()));
    EXPECT_TRUE(matchesSelector(onSliderRole, thumb.get()));
}

TEST_F(QuirksTest, MixedCaseClassSelectorMatchesInEitherDocumentMode)
{
    for (auto doctype : { ""_s, "<!DOCTYPE html>"_s }) {
        auto page = TestPageHarness::create();
        page.loadHTML(makeString(doctype, "<div id='tabBar' class='lm-DockPanel-tabBar'><b id='tab'>x</b></div>"_s));
        ASSERT_EQ(page.document().inQuirksMode(), doctype.isEmpty());

        EXPECT_TRUE(matchesSelector(onDockPanelTabBar, page.getElementById("tabBar"_s).get()));
        EXPECT_TRUE(matchesSelector(onDockPanelTabBar, page.getElementById("tab"_s).get()));
    }
}

TEST_F(QuirksTest, ConditionsSupportTheSelectorShapesAQuirkMightNeed)
{
    auto page = TestPageHarness::create();
    page.loadHTML("<!DOCTYPE html><ul class='menu'><li id='item' class='entry active' data-kind='tab'>x</li></ul><p id='loose' class='entry'>y</p>"_s);

    RefPtr item = page.getElementById("item"_s);
    RefPtr loose = page.getElementById("loose"_s);

    EXPECT_TRUE(matchesSelector(".entry.active"_s, item.get()));
    EXPECT_FALSE(matchesSelector(".entry.active"_s, loose.get()));

    EXPECT_TRUE(matchesSelector("[data-kind='tab']"_s, item.get()));
    EXPECT_FALSE(matchesSelector("[data-kind='tab']"_s, loose.get()));

    EXPECT_TRUE(matchesSelector(".menu > .entry"_s, item.get()));
    EXPECT_FALSE(matchesSelector(".menu > .entry"_s, loose.get()));

    EXPECT_TRUE(matchesSelector(".nothing, [data-kind='tab']"_s, item.get()));
    EXPECT_FALSE(matchesSelector(".nothing, [data-kind='menu']"_s, item.get()));

    EXPECT_FALSE(matchesSelector(".entry:not(.active)"_s, item.get()));
    EXPECT_TRUE(matchesSelector(".entry:not(.active)"_s, loose.get()));
}

TEST_F(QuirksTest, TheSameSelectorIsEvaluatedPerDocument)
{
    auto quirksModePage = TestPageHarness::create();
    quirksModePage.loadHTML("<div id='tabBar' class='LM-DOCKPANEL-TABBAR'></div>"_s);

    auto standardsModePage = TestPageHarness::create();
    standardsModePage.loadHTML("<!DOCTYPE html><div id='tabBar' class='LM-DOCKPANEL-TABBAR'></div>"_s);

    EXPECT_TRUE(matchesSelector(onDockPanelTabBar, quirksModePage.getElementById("tabBar"_s).get()));
    EXPECT_FALSE(matchesSelector(onDockPanelTabBar, standardsModePage.getElementById("tabBar"_s).get()));
}

static Vector<String> documentSelectorsFor(const WebCore::QuirksData& quirks, WebCore::QuirkBehaviorID id)
{
    return WTF::compactMap(quirks.behaviors(), [&](const auto& behavior) -> std::optional<String> {
        if (behavior.id == id && !behavior.documentSelector.isNull())
            return behavior.documentSelector;
        return std::nullopt;
    });
}

TEST_F(QuirksTest, BackForwardCacheBypassSitesCarryTheirDocumentSelector)
{
    EXPECT_EQ(documentSelectorsFor(resolveQuirksForTopURL("https://www.bing.com/images"_s), WebCore::QuirkBehaviorID::ShouldBypassBackForwardCacheWhenRenderedElementMatchesQuirk), Vector<String> { String { onBingImageSearchDialog } });
    EXPECT_EQ(documentSelectorsFor(resolveQuirksForTopURL("https://secure.bankofamerica.com/"_s), WebCore::QuirkBehaviorID::ShouldBypassBackForwardCacheWhenUnloadListenerAndElementMatchesQuirk), Vector<String> { String { onBankOfAmericaLoadingSignInButton } });
    EXPECT_EQ(documentSelectorsFor(resolveQuirksForTopURL("https://docs.google.com/"_s), WebCore::QuirkBehaviorID::ShouldBypassBackForwardCacheWhenElementMatchesQuirk), Vector<String> { String { onGoogleDocsHomescreenFreezeOverlay } });

    auto vimeo = resolveQuirksForTopURL("https://vimeo.com/"_s);
    EXPECT_TRUE(vimeo.isBehaviorEnabled(WebCore::QuirkBehaviorID::ShouldBypassBackForwardCacheForNoStoreQuirk));
    EXPECT_TRUE(documentSelectorsFor(vimeo, WebCore::QuirkBehaviorID::ShouldBypassBackForwardCacheForNoStoreQuirk).isEmpty());
}

TEST_F(QuirksTest, AllThingsSecuredDoesNotForceLineBreakAtLineSeparator)
{
    EXPECT_TRUE(resolveQuirksForTopURL("https://www.allthingssecured.com/"_s).isBehaviorEnabled(WebCore::QuirkBehaviorID::ShouldNotForceLineBreakAtLineSeparatorQuirk));
    EXPECT_FALSE(resolveQuirksForTopURL("https://www.example.com/"_s).isBehaviorEnabled(WebCore::QuirkBehaviorID::ShouldNotForceLineBreakAtLineSeparatorQuirk));
}

TEST_F(QuirksTest, SouthwestNeedsGridIntrinsicMinimumsToUseMinimumContribution)
{
    EXPECT_TRUE(resolveQuirksForTopURL("https://www.southwest.com/air/booking/select-depart"_s).isBehaviorEnabled(WebCore::QuirkBehaviorID::NeedsGridIntrinsicMinimumsToUseMinimumContributionQuirk));
    EXPECT_TRUE(resolveQuirksForTopURL("https://southwest.com/"_s).isBehaviorEnabled(WebCore::QuirkBehaviorID::NeedsGridIntrinsicMinimumsToUseMinimumContributionQuirk));
    EXPECT_FALSE(resolveQuirksForTopURL("https://www.example.com/"_s).isBehaviorEnabled(WebCore::QuirkBehaviorID::NeedsGridIntrinsicMinimumsToUseMinimumContributionQuirk));
}

#if PLATFORM(IOS_FAMILY)
TEST_F(QuirksTest, OnlyRedditScopesScrollAnchoringToADocumentSelector)
{
    EXPECT_EQ(documentSelectorsFor(resolveQuirksForTopURL("https://www.reddit.com/"_s), WebCore::QuirkBehaviorID::ShouldDisableScrollAnchoringQuirk), Vector<String> { String { onRedditSinkItBackToTop } });

    auto appleRetail = resolveQuirksForTopURL("https://www.apple.com/retail/"_s);
    EXPECT_TRUE(appleRetail.isBehaviorEnabled(WebCore::QuirkBehaviorID::ShouldDisableScrollAnchoringQuirk));
    EXPECT_TRUE(documentSelectorsFor(appleRetail, WebCore::QuirkBehaviorID::ShouldDisableScrollAnchoringQuirk).isEmpty());
}
#endif

TEST_F(QuirksTest, DocumentSelectorsFindElementsAnywhereInTheDocument)
{
    auto page = TestPageHarness::create();
    page.loadHTML("<!DOCTYPE html><div><span><b id='sink-it-back-to-top'></b></span></div><button id='signIn' class='loading'></button>"_s);

    EXPECT_EQ(WebCore::Quirks::firstElementMatchingSelectorCondition(onRedditSinkItBackToTop, page.document()), page.getElementById("sink-it-back-to-top"_s));
    EXPECT_EQ(WebCore::Quirks::firstElementMatchingSelectorCondition(onBankOfAmericaLoadingSignInButton, page.document()), page.getElementById("signIn"_s));
    EXPECT_FALSE(WebCore::Quirks::firstElementMatchingSelectorCondition(onBingImageSearchDialog, page.document()));
}

TEST_F(QuirksTest, GoogleDocsOverlaySelectorRequiresTheFirstElementInTheBody)
{
    auto overlayFirst = TestPageHarness::create();
    overlayFirst.loadHTML("<!DOCTYPE html><body><div class='docs-homescreen-freeze-el-full'></div><div></div></body>"_s);
    EXPECT_TRUE(WebCore::Quirks::firstElementMatchingSelectorCondition(onGoogleDocsHomescreenFreezeOverlay, overlayFirst.document()));

    auto overlaySecond = TestPageHarness::create();
    overlaySecond.loadHTML("<!DOCTYPE html><body><div></div><div class='docs-homescreen-freeze-el-full'></div></body>"_s);
    EXPECT_FALSE(WebCore::Quirks::firstElementMatchingSelectorCondition(onGoogleDocsHomescreenFreezeOverlay, overlaySecond.document()));

    auto overlayNested = TestPageHarness::create();
    overlayNested.loadHTML("<!DOCTYPE html><body><main><div class='docs-homescreen-freeze-el-full'></div></main></body>"_s);
    EXPECT_FALSE(WebCore::Quirks::firstElementMatchingSelectorCondition(onGoogleDocsHomescreenFreezeOverlay, overlayNested.document()));
}

static Vector<String> selectorsFor(ASCIILiteral urlString, WebCore::QuirkBehaviorID id)
{
    return elementSelectorsFor(resolveQuirksForTopURL(urlString), id);
}

#if ENABLE(TOUCH_EVENTS)

TEST_F(QuirksTest, SitesThatAssumeDefaultPreventedScopeItToTheTargetElement)
{
    constexpr auto id = WebCore::QuirkBehaviorID::ShouldDispatchSimulatedMouseEventsAssumeDefaultPreventedQuirk;

    EXPECT_EQ(selectorsFor("https://www.amazon.com/"_s, id), Vector<String> { String { onAmazonMagnifierLens } });
    EXPECT_EQ(selectorsFor("https://soundcloud.com/"_s, id), Vector<String> { String { onSoundCloudSceneLayer } });

    for (auto urlString : { "https://www.facebook.com/"_s, "https://www.tiktok.com/"_s })
        EXPECT_EQ(selectorsFor(urlString, id), Vector<String> { String { onSliderRoleItself } });
}
#endif

#if ENABLE(TWO_PHASE_CLICKS)

TEST_F(QuirksTest, ContentObservationSelectorsAreScopedPerSite)
{
    constexpr auto id = WebCore::QuirkBehaviorID::MayNeedToIgnoreContentObservation;

    EXPECT_EQ(selectorsFor("https://www.google.com/maps/"_s, id), Vector<String> { String { onSuggestionsLabel } });
    EXPECT_EQ(selectorsFor("https://www.walmart.com/"_s, id), Vector<String> { String { onButtonInListItem } });
    EXPECT_EQ(selectorsFor("https://outlook.live.com/"_s, id), Vector<String> { String { onSwatchColorPicker } });
}
#endif

TEST_F(QuirksTest, OutlookSwatchPickerSelectorMatchesTheIDPrefix)
{
    auto page = TestPageHarness::create();
    page.loadHTML("<!DOCTYPE html>"
        "<div id='swatchColorPicker'></div>"
        "<div id='swatchColorPicker-42'></div>"
        "<div id='SWATCHCOLORPICKER'></div>"
        "<div id='outerSwatchColorPicker'></div>"
        "<div id='plain'></div>"_s);

    EXPECT_TRUE(matchesSelector(onSwatchColorPicker, page.getElementById("swatchColorPicker"_s).get()));
    EXPECT_TRUE(matchesSelector(onSwatchColorPicker, page.getElementById("swatchColorPicker-42"_s).get()));

    EXPECT_FALSE(matchesSelector(onSwatchColorPicker, page.getElementById("SWATCHCOLORPICKER"_s).get()));
    EXPECT_FALSE(matchesSelector(onSwatchColorPicker, page.getElementById("outerSwatchColorPicker"_s).get()));
    EXPECT_FALSE(matchesSelector(onSwatchColorPicker, page.getElementById("plain"_s).get()));
}

TEST_F(QuirksTest, SingleSiteSelectorConditions)
{
    EXPECT_EQ(selectorsFor("https://www.ea.com/"_s, WebCore::QuirkBehaviorID::ShouldPreventKeyframeEffectAccelerationQuirk), Vector<String> { String { onEANetworkNav } });
}

#if PLATFORM(IOS_FAMILY)

TEST_F(QuirksTest, SingleSiteSelectorConditionsOnIOS)
{
    EXPECT_EQ(selectorsFor("https://www.theguardian.com/"_s, WebCore::QuirkBehaviorID::ShouldHideSoftTopScrollEdgeEffectDuringFocusQuirk), Vector<String> { String { onCrosswordID } });
    EXPECT_EQ(selectorsFor("https://www.cbssports.com/"_s, WebCore::QuirkBehaviorID::ShouldSynthesizeTouchEventsAfterNonSyntheticClickQuirk), Vector<String> { String { onAviaButton } });
    EXPECT_EQ(selectorsFor("https://docs.google.com/"_s, WebCore::QuirkBehaviorID::ShouldSynthesizeTouchEventsAfterNonSyntheticClickQuirk), Vector<String> { String { onGoogleDocsMLPromotion } });

#if ENABLE(IOS_TOUCH_EVENTS)
    EXPECT_EQ(selectorsFor("https://www.linkedin.com/"_s, WebCore::QuirkBehaviorID::ShouldAllowNativeTapsOnMediaElementsQuirk), Vector<String> { String { onVideoJSTech } });
#endif
}
#endif

TEST_F(QuirksTest, StorageAccessQuirksCarrySignInSelectors)
{
    constexpr auto signInID = WebCore::QuirkBehaviorID::NeedsStorageAccessOnLoginButtonClickQuirk;

    EXPECT_EQ(selectorsFor("https://www.microsoft.com/"_s, signInID), Vector<String> { String { onMicrosoftSignInButton } });
    for (auto urlString : { "https://www.playstation.com/"_s, "https://my.playstation.com/"_s })
        EXPECT_EQ(selectorsFor(urlString, signInID), Vector<String> { String { onPlayStationSignInButton } });

    EXPECT_FALSE(resolveQuirksForTopURL("https://microsoft.com/"_s).isBehaviorEnabled(signInID));
    EXPECT_FALSE(resolveQuirksForTopURL("https://playstation.com/"_s).isBehaviorEnabled(signInID));

    constexpr auto kinjaID = WebCore::QuirkBehaviorID::NeedsKinjaLoginStorageAccessQuirk;
    for (auto urlString : { "https://jalopnik.com/"_s, "https://kotaku.com/"_s, "https://theroot.com/"_s, "https://www.theinventory.com/"_s })
        EXPECT_EQ(selectorsFor(urlString, kinjaID), Vector<String> { String { onKinjaLoginAvatar } });

    EXPECT_FALSE(resolveQuirksForTopURL("https://www.example.com/"_s).isBehaviorEnabled(kinjaID));
}

TEST_F(QuirksTest, StorageAccessIframeQuirks)
{
    constexpr auto googleID = WebCore::QuirkBehaviorID::NeedsStorageAccessForGoogleMyAccountProfilePictureIframeQuirk;
    auto profilePictureFrame = URL { "https://myaccount.google.com/?startPath=profile-picture&x=1"_s };
    for (auto topURL : { "https://www.google.com/"_s, "https://accounts.google.co.uk/"_s })
        EXPECT_TRUE(resolveQuirksForTopURL(topURL).behaviorAppliesToURL(googleID, profilePictureFrame));
    EXPECT_FALSE(resolveQuirksForTopURL("https://www.example.com/"_s).behaviorAppliesToURL(googleID, profilePictureFrame));
    EXPECT_FALSE(resolveQuirksForTopURL("https://www.google.com/"_s).behaviorAppliesToURL(googleID, URL { "https://myaccount.google.com/"_s }));
    EXPECT_FALSE(resolveQuirksForTopURL("https://www.google.com/"_s).behaviorAppliesToURL(googleID, URL { "https://other.google.com/?startPath=profile-picture"_s }));

    constexpr auto skipID = WebCore::QuirkBehaviorID::ShouldSkipStorageAccessIframeDomainListQuirk;
    EXPECT_TRUE(resolveQuirksForTopURL("https://login.microsoftonline.com/common/oauth2?client_id=1"_s).isBehaviorEnabled(skipID));
    EXPECT_FALSE(resolveQuirksForTopURL("https://login.microsoftonline.com/common/oauth2?redirect_uri=https%3A%2F%2Fteams.microsoft.com%2F"_s).isBehaviorEnabled(skipID));
    EXPECT_FALSE(resolveQuirksForTopURL("https://login.microsoftonline.com/common/oauth2"_s).isBehaviorEnabled(skipID));
    EXPECT_FALSE(resolveQuirksForTopURL("https://www.example.com/?client_id=1"_s).isBehaviorEnabled(skipID));
}

#if PLATFORM(COCOA)
TEST_F(QuirksTest, YouTubeWatchLaterStorageAccessIsEmbeddedOnly)
{
    constexpr auto id = WebCore::QuirkBehaviorID::NeedsStorageAccessForYouTubeWatchLaterQuirk;

    auto embedded = resolveQuirksForEmbeddedDocument("https://www.example.com/"_s, "https://www.youtube.com/embed/abc"_s);
    EXPECT_TRUE(embedded.isBehaviorEnabled(id));
    EXPECT_EQ(elementSelectorsFor(embedded, id), Vector<String> { String { onYouTubeWatchLaterIcon } });

    EXPECT_FALSE(resolveQuirksForTopURL("https://www.youtube.com/"_s).isBehaviorEnabled(id));
    EXPECT_FALSE(resolveQuirksForEmbeddedDocument("https://www.example.com/"_s, "https://vimeo.com/12345"_s).isBehaviorEnabled(id));
}
#endif

TEST_F(QuirksTest, MigratedSelectorsMatchWhatTheHandWrittenChecksDid)
{
    auto page = TestPageHarness::create();
    page.loadHTML("<!DOCTYPE html>"
        "<div id='before'></div><div id='magnifierLens'></div><div id='after'></div>"
        "<div id='farBefore'></div><span></span><div id='lens2'></div>"
        "<div id='quick-crossword-3'></div><div id='CROSSWORD'></div><div id='cross'></div>"
        "<div role='listitem'><span id='gridButton' role='button'></span></div>"
        "<div role='LISTITEM'><span id='shoutyButton' role='BUTTON'></span></div>"
        "<div role='listitem'><i><span id='deepButton' role='button'></span></i></div>"
        "<video id='media' class='vjs-tech'>fallback</video><div id='notMedia' class='vjs-tech'></div>"_s);

    EXPECT_TRUE(matchesSelector(onAmazonMagnifierLens, page.getElementById("magnifierLens"_s).get()));
    EXPECT_TRUE(matchesSelector(onAmazonMagnifierLens, page.getElementById("before"_s).get()));
    EXPECT_FALSE(matchesSelector(onAmazonMagnifierLens, page.getElementById("after"_s).get()));
    EXPECT_FALSE(matchesSelector(onAmazonMagnifierLens, page.getElementById("farBefore"_s).get()));

    EXPECT_TRUE(matchesSelector(onCrosswordID, page.getElementById("quick-crossword-3"_s).get()));
    EXPECT_FALSE(matchesSelector(onCrosswordID, page.getElementById("CROSSWORD"_s).get()));
    EXPECT_FALSE(matchesSelector(onCrosswordID, page.getElementById("cross"_s).get()));

    EXPECT_TRUE(matchesSelector(onButtonInListItem, page.getElementById("gridButton"_s).get()));
    EXPECT_TRUE(matchesSelector(onButtonInListItem, page.getElementById("shoutyButton"_s).get()));
    EXPECT_FALSE(matchesSelector(onButtonInListItem, page.getElementById("deepButton"_s).get()));

    EXPECT_TRUE(matchesSelector(onVideoJSTech, page.getElementById("media"_s).get()));
    EXPECT_FALSE(matchesSelector(onVideoJSTech, page.getElementById("notMedia"_s).get()));

    RefPtr fallback = page.getElementById("media"_s)->firstChild();
    ASSERT_TRUE(fallback && fallback->isTextNode());
    EXPECT_TRUE(matchesSelector(onVideoJSTech, fallback.get()));
}

#if PLATFORM(IOS_FAMILY)
TEST_F(QuirksTest, GoogleDocsPromotionSelectorStopsAtTheGrandparent)
{
    auto page = TestPageHarness::create();
    page.loadHTML("<!DOCTYPE html>"
        "<div id='self' class='docs-ml-promotion-action-container'>"
        "<span id='child'><i id='grandchild'><b id='greatGrandchild'>x</b></i></span>"
        "</div>"
        "<div id='unrelated'></div>"_s);

    EXPECT_TRUE(matchesSelector(onGoogleDocsMLPromotion, page.getElementById("self"_s).get()));
    EXPECT_TRUE(matchesSelector(onGoogleDocsMLPromotion, page.getElementById("child"_s).get()));
    EXPECT_TRUE(matchesSelector(onGoogleDocsMLPromotion, page.getElementById("grandchild"_s).get()));

    EXPECT_FALSE(matchesSelector(onGoogleDocsMLPromotion, page.getElementById("greatGrandchild"_s).get()));
    EXPECT_FALSE(matchesSelector(onGoogleDocsMLPromotion, page.getElementById("unrelated"_s).get()));
}
#endif

TEST_F(QuirksTest, KinjaAvatarSelectorCoversTheSVGAndItsDirectPath)
{
    auto page = TestPageHarness::create();
    page.loadHTML("<!DOCTYPE html>"
        "<div id='burner' class='js_switch-to-burner-login'></div>"
        "<div id='plain'></div>"_s);

    Ref avatars = page.document().createElementForBindings("div"_s).releaseReturnValue();
    EXPECT_FALSE(avatars->setInnerHTML(String {
        "<svg id='avatar' aria-label='UserFilled icon'><path id='glyph'></path><g><path id='deepGlyph'></path></g></svg>"
        "<svg id='lowercase' aria-label='userfilled icon'></svg>"_s }).hasException());

    auto avatarElement = [&](ASCIILiteral id) {
        return avatars->querySelector(makeString('#', id)).releaseReturnValue();
    };

    EXPECT_TRUE(matchesSelector(onKinjaLoginAvatar, page.getElementById("burner"_s).get()));
    EXPECT_TRUE(matchesSelector(onKinjaLoginAvatar, avatarElement("avatar"_s)));
    EXPECT_TRUE(matchesSelector(onKinjaLoginAvatar, avatarElement("glyph"_s)));

    EXPECT_FALSE(matchesSelector(onKinjaLoginAvatar, avatarElement("deepGlyph"_s)));
    EXPECT_FALSE(matchesSelector(onKinjaLoginAvatar, avatarElement("lowercase"_s)));
    EXPECT_FALSE(matchesSelector(onKinjaLoginAvatar, page.getElementById("plain"_s).get()));
}

TEST_F(QuirksTest, NeedsIPadMiniUserAgent)
{
    EXPECT_TRUE(WebCore::Quirks::needsIPadMiniUserAgent(URL { "https://roblox.com/"_s }));
    EXPECT_TRUE(WebCore::Quirks::needsIPadMiniUserAgent(URL { "https://www.roblox.com/games"_s }));
    EXPECT_TRUE(WebCore::Quirks::needsIPadMiniUserAgent(URL { "https://web.roblox.com/home"_s }));

    EXPECT_FALSE(WebCore::Quirks::needsIPadMiniUserAgent(URL { "https://notroblox.com/"_s }));
    EXPECT_FALSE(WebCore::Quirks::needsIPadMiniUserAgent(URL { "https://roblox.com.example.com/"_s }));

    EXPECT_TRUE(WebCore::Quirks::needsIPadMiniUserAgent(URL { "https://www.indiatimes.com/"_s }));
    EXPECT_FALSE(WebCore::Quirks::needsIPadMiniUserAgent(URL { "https://indiatimes.com/"_s }));
    EXPECT_FALSE(WebCore::Quirks::needsIPadMiniUserAgent(URL { "https://timesofindia.indiatimes.com/"_s }));

    EXPECT_FALSE(WebCore::Quirks::needsIPadMiniUserAgent(URL { "https://www.example.com/"_s }));
}

TEST_F(QuirksTest, NeedsIPhoneUserAgent)
{
    auto shopeeLandingURL = URL { "https://shopee.sg/payment/account-linking/landing"_s };

#if PLATFORM(IOS_FAMILY)
    EXPECT_TRUE(WebCore::Quirks::needsIPhoneUserAgent(shopeeLandingURL));

    EXPECT_FALSE(WebCore::Quirks::needsIPhoneUserAgent(URL { "https://shopee.sg/"_s }));
    EXPECT_FALSE(WebCore::Quirks::needsIPhoneUserAgent(URL { "https://shopee.sg/payment/account-linking/landing/"_s }));
    EXPECT_FALSE(WebCore::Quirks::needsIPhoneUserAgent(URL { "https://shopee.sg/payment/account-linking/landing/step2"_s }));
    EXPECT_FALSE(WebCore::Quirks::needsIPhoneUserAgent(URL { "https://shopee.sg/payment/account-linking"_s }));

    EXPECT_FALSE(WebCore::Quirks::needsIPhoneUserAgent(URL { "https://www.shopee.sg/payment/account-linking/landing"_s }));
    EXPECT_FALSE(WebCore::Quirks::needsIPhoneUserAgent(URL { "https://shopee.com/payment/account-linking/landing"_s }));
#else
    EXPECT_FALSE(WebCore::Quirks::needsIPhoneUserAgent(shopeeLandingURL));
#endif

    EXPECT_FALSE(WebCore::Quirks::needsIPhoneUserAgent(URL { "https://www.example.com/"_s }));
}

TEST_F(QuirksTest, ShouldTranscodeHeicImagesForURL)
{
    EXPECT_TRUE(WebCore::Quirks::shouldTranscodeHeicImagesForURL(URL { "https://www.zillow.com/"_s }));
    EXPECT_TRUE(WebCore::Quirks::shouldTranscodeHeicImagesForURL(URL { "https://zillow.com/homes"_s }));
    EXPECT_TRUE(WebCore::Quirks::shouldTranscodeHeicImagesForURL(URL { "https://www.canva.com/design"_s }));
    EXPECT_TRUE(WebCore::Quirks::shouldTranscodeHeicImagesForURL(URL { "https://member.uhc.com/"_s }));

    EXPECT_FALSE(WebCore::Quirks::shouldTranscodeHeicImagesForURL(URL { "https://www.example.com/"_s }));
    EXPECT_FALSE(WebCore::Quirks::shouldTranscodeHeicImagesForURL(URL { "https://zillow.com.example.com/"_s }));
}

TEST_F(QuirksTest, IsMicrosoftTeamsRedirectURL)
{
    auto isRedirect = [](ASCIILiteral urlString) {
        return resolveQuirksForTopURL(urlString).isBehaviorEnabled(WebCore::QuirkBehaviorID::IsMicrosoftTeamsRedirectURLQuirk);
    };

    EXPECT_TRUE(isRedirect("https://teams.microsoft.com/?error=Retried+3+times+without+success"_s));

    EXPECT_FALSE(isRedirect("https://teams.microsoft.com/"_s));
    EXPECT_FALSE(isRedirect("https://teams.live.com/?error=Retried+3+times+without+success"_s));
    EXPECT_FALSE(isRedirect("https://www.example.com/?error=Retried+3+times+without+success"_s));
}

TEST_F(QuirksTest, ShouldAllowNavigationToCustomProtocolWithoutUserGesture)
{
    auto allows = [](ASCIILiteral protocol, ASCIILiteral originURL) {
        return WebCore::Quirks::shouldAllowNavigationToCustomProtocolWithoutUserGesture(protocol, WebCore::SecurityOriginData::fromURL(URL { originURL }));
    };

    EXPECT_TRUE(allows("msteams"_s, "https://teams.live.com/"_s));
    EXPECT_TRUE(allows("msteams"_s, "https://teams.microsoft.com/v2/"_s));

    EXPECT_FALSE(allows("msteams"_s, "https://www.example.com/"_s));
    EXPECT_FALSE(allows("msteams"_s, "https://microsoft.com/"_s));
    EXPECT_FALSE(allows("mailto"_s, "https://teams.microsoft.com/"_s));
}

TEST_F(QuirksTest, NeedsPartitionedCookies)
{
    auto needsPartitionedCookies = [](ASCIILiteral urlString, bool isTopSite) {
        WebCore::ResourceRequest request { URL { urlString } };
        request.setIsTopSite(isTopSite);
        return WebCore::Quirks::needsPartitionedCookies(request);
    };

    EXPECT_TRUE(needsPartitionedCookies("https://biller.billpaysite.com/pay"_s, false));
    EXPECT_TRUE(needsPartitionedCookies("https://www.gradescope.com/courses/1"_s, false));

    EXPECT_FALSE(needsPartitionedCookies("https://biller.billpaysite.com/pay"_s, true));
    EXPECT_FALSE(needsPartitionedCookies("https://notbillpaysite.com/"_s, false));
    EXPECT_FALSE(needsPartitionedCookies("https://billpaysite.com.example.com/"_s, false));
    EXPECT_FALSE(needsPartitionedCookies("https://www.gradescope.com/courses/1"_s, true));
    EXPECT_FALSE(needsPartitionedCookies("https://notgradescope.com/"_s, false));
    EXPECT_FALSE(needsPartitionedCookies("https://gradescope.com.example.com/"_s, false));
    EXPECT_FALSE(needsPartitionedCookies("https://www.example.com/"_s, false));
}

#if ENABLE(TOUCH_EVENTS)
TEST_F(QuirksTest, ShouldOmitTouchEventDOMAttributesForDesktopWebsite)
{
    EXPECT_TRUE(WebCore::Quirks::shouldOmitTouchEventDOMAttributesForDesktopWebsite(URL { "https://secure.chase.com/web/auth/dashboard"_s }));

    EXPECT_FALSE(WebCore::Quirks::shouldOmitTouchEventDOMAttributesForDesktopWebsite(URL { "https://www.chase.com/"_s }));
    EXPECT_FALSE(WebCore::Quirks::shouldOmitTouchEventDOMAttributesForDesktopWebsite(URL { "https://chase.com/"_s }));
    EXPECT_FALSE(WebCore::Quirks::shouldOmitTouchEventDOMAttributesForDesktopWebsite(URL { "https://www.example.com/"_s }));
}
#endif // ENABLE(TOUCH_EVENTS)

TEST_F(QuirksTest, NeedsCustomUserAgentOverrideNotAffected)
{
    EXPECT_FALSE(customUserAgentFor("https://www.example.com/"_s).has_value());
    EXPECT_FALSE(customUserAgentFor("https://webkit.org/"_s).has_value());
}

TEST_F(QuirksTest, NeedsCustomUserAgentOverrideOutlook)
{
    auto agent = customUserAgentFor("https://outlook.live.com/mail/0/"_s);
    ASSERT_TRUE(agent.has_value());
    EXPECT_TRUE(agent->contains("Chrome/"_s));

    EXPECT_FALSE(customUserAgentFor("https://live.com/"_s).has_value());
    EXPECT_FALSE(customUserAgentFor("https://onedrive.live.com/"_s).has_value());
}

TEST_F(QuirksTest, NeedsCustomUserAgentOverrideGroupCall)
{
    for (auto url : { "https://www.messenger.com/groupcall/ROOM:12345"_s, "https://www.facebook.com/groupcall/ROOM:12345"_s }) {
        auto agent = WebCore::Quirks::needsCustomUserAgentOverride(URL { url }, "TestApp"_s, "TestBase/1.0 (KHTML, like Gecko) Trailer/1.0"_s);
        ASSERT_TRUE(agent.has_value());
        EXPECT_TRUE(agent->contains("Chrome/"_s));
    }

    EXPECT_FALSE(customUserAgentFor("https://www.facebook.com/"_s).has_value());
    EXPECT_FALSE(customUserAgentFor("https://www.messenger.com/t/12345"_s).has_value());
    EXPECT_FALSE(customUserAgentFor("https://www.facebook.com/groupcall/"_s).has_value());
}

TEST_F(QuirksTest, NeedsCustomUserAgentOverrideIsRegistrableDomainGranularity)
{
    EXPECT_TRUE(customUserAgentFor("https://web.messenger.com/groupcall/ROOM:12345"_s).has_value());
    EXPECT_FALSE(customUserAgentFor("https://messenger.com.example.com/groupcall/ROOM:12345"_s).has_value());
}

#if PLATFORM(COCOA)
TEST_F(QuirksTest, NeedsCustomUserAgentOverrideRewritesBaseAgent)
{
    struct Case {
        ASCIILiteral url;
        ASCIILiteral marker;
    };

    Case cases[] = {
        { "https://mms.pinduoduo.com/"_s, "like Chrome/149."_s },
        { "https://github.com/WebKit/WebKit"_s, "like Chrome/151."_s },
    };

    for (auto testCase : cases) {
        auto agent = customUserAgentFor(testCase.url);
        ASSERT_TRUE(agent.has_value());
        EXPECT_TRUE(agent->contains(testCase.marker));
        EXPECT_TRUE(agent->startsWith("TestBase/1.0"_s));
        EXPECT_TRUE(agent->contains("Trailer/1.0"_s));
    }

    EXPECT_FALSE(customUserAgentFor("https://www.pinduoduo.com/"_s).has_value());

    EXPECT_TRUE(customUserAgentFor("https://gist.github.com/"_s).has_value());
    EXPECT_TRUE(customUserAgentFor("https://ads.tiktok.com/"_s).has_value());
}

TEST_F(QuirksTest, NeedsCustomUserAgentOverrideLayersChromeCompatibilityOnUserAgentOverride)
{
    EXPECT_EQ(customUserAgentFor("https://www.tiktok.com/"_s), String { "Mozilla/5.0 (Macintosh; Intel Mac OS X 10_15_7) AppleWebKit/605.1.15 (KHTML, like Gecko, like Chrome/136.) Version/18.6 Safari/605.1.15"_s });
}
#endif // PLATFORM(COCOA)

TEST_F(QuirksTest, NeedsCustomUserAgentOverrideSafari18_6)
{
    for (auto url : { "https://www.gunbroker.com/"_s })
        EXPECT_EQ(customUserAgentFor(url), String { "Mozilla/5.0 (Macintosh; Intel Mac OS X 10_15_7) AppleWebKit/605.1.15 (KHTML, like Gecko) Version/18.6 Safari/605.1.15"_s });
}

#if PLATFORM(COCOA)
TEST_F(QuirksTest, NeedsCustomUserAgentOverrideBilibiliInSafari)
{
#if PLATFORM(MAC)
    setApplicationBundleIdentifierOverride("com.apple.Safari"_si);
#else
    setApplicationBundleIdentifierOverride("com.apple.mobilesafari"_si);
#endif
    auto agent = customUserAgentFor("https://www.bilibili.com/"_s);
    clearApplicationBundleIdentifierTestingOverride();

    EXPECT_EQ(agent, String { "Mozilla/5.0 (Macintosh; Intel Mac OS X 10_15_7) AppleWebKit/605.1.15 (KHTML, like Gecko) Version/18.6 Safari/605.1.15"_s });
}

// rdar://195008953: Third-party apps that embed bilibili.com pages rely on their own user agent.
TEST_F(QuirksTest, NeedsCustomUserAgentOverrideBilibiliOutsideSafari)
{
    EXPECT_FALSE(customUserAgentFor("https://www.bilibili.com/"_s).has_value());
}
#endif // PLATFORM(COCOA)

TEST_F(QuirksTest, NeedsCustomUserAgentOverrideChrome152)
{
    for (auto url : {
        "https://studio.atomm.com/"_s, "https://www.capcut.com/ai-creator/agent"_s, "https://commitmono.com/"_s,
        "https://mypay.dfas.mil/"_s, "https://digits.t-mobile.com/"_s, "https://www.digiposte.fr/"_s,
        "https://tool.european-calculator.eu/"_s, "https://meet.goto.com/"_s, "https://www.hfhs.org/"_s,
        "https://invideo.io/"_s, "https://ippk.pl/"_s, "https://www.irs.gov/"_s, "https://www.sapo.pt/"_s,
        "https://www.sutterhealth.org/"_s, "https://santaclaracounty.telleronline.net/"_s, "https://dev.ti.com/"_s,
        "https://www.upgrad.com/"_s }) {
        auto agent = customUserAgentFor(url);
        ASSERT_TRUE(agent.has_value());
        EXPECT_TRUE(agent->contains("Chrome/152.0.0.0"_s));
    }

    EXPECT_FALSE(customUserAgentFor("https://www.atomm.com/"_s).has_value());
    EXPECT_FALSE(customUserAgentFor("https://www.goto.com/"_s).has_value());
    EXPECT_FALSE(customUserAgentFor("https://www.ti.com/"_s).has_value());
    EXPECT_FALSE(customUserAgentFor("https://www.t-mobile.com/"_s).has_value());

    auto outlook = customUserAgentFor("https://outlook.live.com/mail/0/"_s);
    ASSERT_TRUE(outlook.has_value());
    EXPECT_TRUE(outlook->contains("Chrome/143.0.0.0"_s));
}

TEST_F(QuirksTest, NeedsCustomUserAgentOverrideHSBC)
{
    EXPECT_EQ(customUserAgentFor("https://security.us.hsbc.com/"_s), String { "Mozilla/5.0 (Macintosh; Intel Mac OS X 10_15_6) AppleWebKit/605.1.15 (KHTML, like Gecko) Version/13.1.2 Safari/605.1.15"_s });
    EXPECT_FALSE(customUserAgentFor("https://us.hsbc.com/"_s).has_value());
}

#if PLATFORM(MAC)
TEST_F(QuirksTest, NeedsCustomUserAgentOverrideInstacartSafariWebApp)
{
    setApplicationBundleIdentifierOverride("com.apple.Safari.WebApp"_si);
    auto agent = customUserAgentFor("https://www.instacart.com/"_s);
    clearApplicationBundleIdentifierTestingOverride();

    ASSERT_TRUE(agent.has_value());
    EXPECT_TRUE(agent->contains("Chrome/152.0.0.0"_s));
}

TEST_F(QuirksTest, NeedsCustomUserAgentOverrideInstacartOutsideSafariWebApp)
{
    EXPECT_FALSE(customUserAgentFor("https://www.instacart.com/"_s).has_value());
}
#endif

#if PLATFORM(IOS)
TEST_F(QuirksTest, NeedsCustomUserAgentOverrideAmazonPrimeVideo)
{
    auto agent = customUserAgentFor("https://www.amazon.com/gp/video/"_s);
    ASSERT_TRUE(agent.has_value());
    EXPECT_TRUE(agent->contains("Chrome/"_s));

    EXPECT_TRUE(customUserAgentFor("https://www.amazon.co.uk/gp/video/"_s).has_value());

    EXPECT_FALSE(customUserAgentFor("https://www.amazon.com/"_s).has_value());
    EXPECT_FALSE(customUserAgentFor("https://www.amazon.com/gp/video/storefront"_s).has_value());
}
#endif // PLATFORM(IOS)

#if PLATFORM(COCOA)
TEST_F(QuirksTest, OnlyGoogleSearchLimitsMouseFocusableAnchorsToTheExpandablePanel)
{
    constexpr auto id = WebCore::QuirkBehaviorID::NeedsAnchorToBeMouseFocusableQuirk;

    auto search = resolveQuirksForTopURL("https://www.google.com/search"_s);
    EXPECT_TRUE(search.isBehaviorEnabled(id));
    EXPECT_EQ(elementSelectorsFor(search, id), Vector<String> { String { onExpandablePanel } });

    for (auto urlString : { "https://www.dictionary.com/"_s, "https://www.thesaurus.com/"_s }) {
        auto quirks = resolveQuirksForTopURL(urlString);
        EXPECT_TRUE(quirks.isBehaviorEnabled(id));
        EXPECT_TRUE(elementSelectorsFor(quirks, id).isEmpty());
    }
}
#endif // PLATFORM(COCOA)

TEST_F(QuirksTest, ExpandablePanelSelectorMatchesThePanelAndAnythingInsideIt)
{
    auto page = TestPageHarness::create();
    page.loadHTML("<!DOCTYPE html><div data-expc><span><a id='inside' href='#'>x</a></span></div><a id='panel' data-expc href='#'>y</a><a id='outside' href='#'>z</a>"_s);

    EXPECT_TRUE(matchesSelector(onExpandablePanel, page.getElementById("inside"_s).get()));
    EXPECT_TRUE(matchesSelector(onExpandablePanel, page.getElementById("panel"_s).get()));
    EXPECT_FALSE(matchesSelector(onExpandablePanel, page.getElementById("outside"_s).get()));
}

#if PLATFORM(IOS_FAMILY)
TEST_F(QuirksTest, ClaudeSidebarQuirkCarriesTheSidebarSelector)
{
    auto quirks = resolveQuirksForTopURL("https://claude.ai/"_s);
    EXPECT_EQ(elementSelectorsFor(quirks, WebCore::QuirkBehaviorID::NeedsClaudeSidebarViewportUnitQuirk), Vector<String> { String { onClaudeSidebar } });
}

TEST_F(QuirksTest, OpenRiceAdPopupQuirkIsScopedToOpenRiceAndCarriesTheContainerSelector)
{
    auto quirks = resolveQuirksForTopURL("https://www.openrice.com/"_s);
    EXPECT_EQ(elementSelectorsFor(quirks, WebCore::QuirkBehaviorID::NeedsOpenRiceAdPopupHeightQuirk), Vector<String> { ".popup-ad-subview-container"_s });
    EXPECT_FALSE(resolveQuirksForTopURL("https://www.notopenrice.com/"_s).isBehaviorEnabled(WebCore::QuirkBehaviorID::NeedsOpenRiceAdPopupHeightQuirk));
}

TEST_F(QuirksTest, OnlyGoogleDocsOpensAboutURLsAsAboutBlank)
{
    EXPECT_TRUE(resolveQuirksForTopURL("https://docs.google.com/"_s).isBehaviorEnabled(WebCore::QuirkBehaviorID::ShouldOpenAsAboutBlankQuirk));
    EXPECT_FALSE(resolveQuirksForTopURL("https://www.google.com/"_s).isBehaviorEnabled(WebCore::QuirkBehaviorID::ShouldOpenAsAboutBlankQuirk));
}
#endif // PLATFORM(IOS_FAMILY)

TEST_F(QuirksTest, OnlyGoogleDocsPrintsCanvasesFromDisplayLists)
{
    EXPECT_TRUE(resolveQuirksForTopURL("https://docs.google.com/document/d/1/edit"_s).isBehaviorEnabled(WebCore::QuirkBehaviorID::NeedsCanvasPrintDisplayListQuirk));
    EXPECT_FALSE(resolveQuirksForTopURL("https://www.google.com/"_s).isBehaviorEnabled(WebCore::QuirkBehaviorID::NeedsCanvasPrintDisplayListQuirk));
}

TEST_F(QuirksTest, ClaudeSidebarSelectorMatchesTheAriaLabelExactly)
{
    auto page = TestPageHarness::create();
    page.loadHTML("<!DOCTYPE html><nav id='sidebar' aria-label='Sidebar'></nav><nav id='lowercase' aria-label='sidebar'></nav><nav id='plain'></nav>"_s);

    EXPECT_TRUE(matchesSelector(onClaudeSidebar, page.getElementById("sidebar"_s).get()));
    EXPECT_FALSE(matchesSelector(onClaudeSidebar, page.getElementById("lowercase"_s).get()));
    EXPECT_FALSE(matchesSelector(onClaudeSidebar, page.getElementById("plain"_s).get()));
}

TEST_F(QuirksTest, TikTokCarriesSeparateSelectorsForTheCommentsAndVideoContainers)
{
    auto quirks = resolveQuirksForTopURL("https://www.tiktok.com/"_s);
    EXPECT_EQ(elementSelectorsFor(quirks, WebCore::QuirkBehaviorID::NeedsTikTokCommentsOverflowingContentQuirk), Vector<String> { String { onTikTokCommentsContainer } });
    EXPECT_EQ(elementSelectorsFor(quirks, WebCore::QuirkBehaviorID::NeedsTikTokVideoOverflowingContentQuirk), Vector<String> { String { onTikTokVideoContainer } });
}

TEST_F(QuirksTest, TikTokSelectorsMatchClassNameSubstringsUnderTheBrowserModeContainer)
{
    auto page = TestPageHarness::create();
    page.loadHTML("<!DOCTYPE html>"
        "<div class='css-1-DivBrowserModeContainer'><div id='comments' class='a css-2-DivContentContainer'></div><div id='video' class='css-3-DivVideoContainer b'></div></div>"
        "<div><div id='orphan' class='css-2-DivContentContainer'></div></div>"_s);

    RefPtr comments = page.getElementById("comments"_s);
    RefPtr video = page.getElementById("video"_s);
    RefPtr orphan = page.getElementById("orphan"_s);

    EXPECT_TRUE(matchesSelector(onTikTokCommentsContainer, comments.get()));
    EXPECT_FALSE(matchesSelector(onTikTokVideoContainer, comments.get()));
    EXPECT_TRUE(matchesSelector(onTikTokVideoContainer, video.get()));
    EXPECT_FALSE(matchesSelector(onTikTokCommentsContainer, video.get()));
    EXPECT_FALSE(matchesSelector(onTikTokCommentsContainer, orphan.get()));
}

#if ENABLE(TOUCH_EVENTS)
TEST_F(QuirksTest, EachSiteThatPreventsTouchDispatchCarriesOnlyItsOwnSelector)
{
    constexpr auto touchEnd = WebCore::QuirkBehaviorID::ShouldPreventTouchEndDispatchQuirk;
    constexpr auto touchMove = WebCore::QuirkBehaviorID::ShouldPreventTouchMoveDispatchQuirk;

    auto sites = resolveQuirksForTopURL("https://sites.google.com/"_s);
    EXPECT_EQ(elementSelectorsFor(sites, touchEnd), Vector<String> { String { onGoogleSitesButton } });
    EXPECT_FALSE(sites.isBehaviorEnabled(touchMove));

    auto yahoo = resolveQuirksForTopURL("https://www.yahoo.com/"_s);
    EXPECT_EQ(elementSelectorsFor(yahoo, touchEnd), Vector<String> { String { onYahooButton } });
    EXPECT_FALSE(yahoo.isBehaviorEnabled(touchMove));

    auto outlook = resolveQuirksForTopURL("https://outlook.live.com/"_s);
    EXPECT_EQ(elementSelectorsFor(outlook, touchMove), Vector<String> { String { onOutlookSuggestions } });
    EXPECT_FALSE(outlook.isBehaviorEnabled(touchEnd));
}
#endif // ENABLE(TOUCH_EVENTS)

TEST_F(QuirksTest, TouchDispatchSelectorsRequireEveryClassInThePair)
{
    auto page = TestPageHarness::create();
    page.loadHTML("<!DOCTYPE html>"
        "<div id='button' class='DPvwYc sm8sCf'></div><div id='half' class='DPvwYc'></div>"
        "<div id='captions' class='vjs-menu-button vjs-subs-cap-button'></div>"
        "<div class='ms-Suggestions'><div><span id='suggestion'>x</span></div></div><div id='elsewhere'></div>"_s);

    EXPECT_TRUE(matchesSelector(onGoogleSitesButton, page.getElementById("button"_s).get()));
    EXPECT_FALSE(matchesSelector(onGoogleSitesButton, page.getElementById("half"_s).get()));
    EXPECT_FALSE(matchesSelector(onGoogleSitesButton, page.getElementById("captions"_s).get()));
    EXPECT_TRUE(matchesSelector(onYahooButton, page.getElementById("captions"_s).get()));

    EXPECT_TRUE(matchesSelector(onOutlookSuggestions, page.getElementById("suggestion"_s).get()));
    EXPECT_FALSE(matchesSelector(onOutlookSuggestions, page.getElementById("elsewhere"_s).get()));
}

TEST_F(QuirksTest, InstagramReelsQuirkOnlyAppliesToElementsContainingAVideo)
{
    auto quirks = resolveQuirksForTopURL("https://www.instagram.com/"_s);
    EXPECT_EQ(elementSelectorsFor(quirks, WebCore::QuirkBehaviorID::NeedsInstagramResizingReelsQuirk), Vector<String> { String { onElementContainingVideo } });

    auto page = TestPageHarness::create();
    page.loadHTML("<!DOCTYPE html><div id='reel'><div><video></video></div></div><div id='empty'><img></div>"_s);

    EXPECT_TRUE(matchesSelector(onElementContainingVideo, page.getElementById("reel"_s).get()));
    EXPECT_FALSE(matchesSelector(onElementContainingVideo, page.getElementById("empty"_s).get()));
}

#if ENABLE(VIDEO)
struct ReelWidths {
    int withVideo;
    int withoutVideo;
};

static ReelWidths reelWidthsForTopURL(ASCIILiteral topURLString)
{
    auto page = TestPageHarness::create({ .configureSettings = [](auto& settings) {
        settings.setNeedsSiteSpecificQuirks(true);
    } });
    page.loadHTML("<!DOCTYPE html><style>"
        "body { margin: 0 } .container { display: flex; width: 50% } .item { overflow: hidden }"
        "video, .placeholder { display: block; width: 100px; height: 50px }"
        "</style>"
        "<div class='container'><div id='reel' class='item'><video></video></div></div>"
        "<div class='container'><div id='empty' class='item'><div class='placeholder'></div></div></div>"_s);

    Ref document = page.document();
    document->quirks().setTopDocumentURLForTesting(URL { topURLString });
    document->scheduleFullStyleRebuild();

    return { page.getElementById("reel"_s)->offsetWidth(), page.getElementById("empty"_s)->offsetWidth() };
}

TEST_F(QuirksTest, InstagramReelsGrowToFillTheirFlexContainerOnlyWhenTheyContainAVideo)
{
    auto instagram = reelWidthsForTopURL("https://www.instagram.com/"_s);
    EXPECT_EQ(instagram.withVideo, 400);
    EXPECT_EQ(instagram.withoutVideo, 100);

    auto elsewhere = reelWidthsForTopURL("https://www.example.com/"_s);
    EXPECT_EQ(elsewhere.withVideo, 100);
    EXPECT_EQ(elsewhere.withoutVideo, 100);
}
#endif // ENABLE(VIDEO)

static bool hasActiveQuirk(WebCore::Document& document, ASCIILiteral quirkName)
{
    return document.quirks().activeQuirkNames().contains(String { quirkName });
}

static TestPageHarness createPageWithQuirksEnabled()
{
    return TestPageHarness::create({ .configureSettings = [](auto& settings) {
        settings.setNeedsSiteSpecificQuirks(true);
    } });
}

TEST_F(QuirksTest, StyleOverridesWithAnInvalidPropertyAreSkippedWhenTheTableDidNotComeFromTheParser)
{
    // Tables that arrive over IPC are never run through the parser's validation.
    WebCore::Quirk quirk {
        .matches = patterns({ "*://*.example.com/*"_s }),
        .embeddedMatches = { },
        .excludeMatches = { },
        .queryContains = { },
        .fragmentContains = { },
        .environment = std::nullopt,
        .behaviors = { {
            .id = WebCore::QuirkBehaviorID::NeedsComputedStyleOverrideQuirk,
            .styleOverride = {
                { "no-such-property"_s, "inherit"_s },
                { "margin"_s, "inherit"_s },
                { "--custom"_s, "inherit"_s },
                { "width"_s, "10px"_s },
            },
            .elementSelector = "#target"_s,
            .computedStyle = { { "display"_s, "block"_s } },
        } },
    };
    WebCore::setQuirkTable({ { WTF::move(quirk) } });

    auto page = createPageWithQuirksEnabled();
    page.loadHTML("<!DOCTYPE html><style>body { margin: 0 } #target { width: 100px }</style><div id='target'></div>"_s);

    Ref document = page.document();
    document->quirks().setTopDocumentURLForTesting(URL { "https://www.example.com/"_s });
    document->scheduleFullStyleRebuild();

    EXPECT_EQ(page.getElementById("target"_s)->offsetWidth(), 10);
}

TEST_F(QuirksTest, SameDocumentNavigationReresolvesQuirks)
{
    auto page = createPageWithQuirksEnabled();
    page.loadHTML("<!DOCTYPE html>"_s);

    Ref document = page.document();
    document->setURL(URL { "https://www.apple.com/"_s });
    EXPECT_FALSE(hasActiveQuirk(document, "ShouldDisableScrollAnchoringQuirk"_s));

    document->updateURLForPushOrReplaceState(URL { "https://www.apple.com/retail"_s });
    EXPECT_TRUE(hasActiveQuirk(document, "ShouldDisableScrollAnchoringQuirk"_s));

    document->updateURLForPushOrReplaceState(URL { "https://www.apple.com/"_s });
    EXPECT_FALSE(hasActiveQuirk(document, "ShouldDisableScrollAnchoringQuirk"_s));
}

#if PLATFORM(APPLETV)

class ScopedHomeViewOverride {
public:
    explicit ScopedHomeViewOverride(bool isHomeView)
    {
        PAL::setDeviceClassIsHomeViewForTesting(isHomeView);
    }

    ~ScopedHomeViewOverride()
    {
        PAL::setDeviceClassIsHomeViewForTesting(std::nullopt);
    }
};

static bool hasBehavior(ASCIILiteral urlString, WebCore::QuirkBehaviorID id)
{
    return resolveQuirksForTopURL(urlString).isBehaviorEnabled(id);
}

TEST_F(QuirksTest, HomeViewTableQuirksApplyOnlyOnHomeView)
{
    using enum WebCore::QuirkBehaviorID;

    {
        ScopedHomeViewOverride homeView { true };
        EXPECT_TRUE(hasBehavior("https://play.hbomax.com/"_s, NeedsZeroMaxTouchPointsQuirk));
        EXPECT_TRUE(hasBehavior("https://play.hbomax.com/"_s, ShouldSupportHoverMediaQueriesQuirk));
        EXPECT_TRUE(hasBehavior("https://disneyplus.com/"_s, NeedsZeroMaxTouchPointsQuirk));
        EXPECT_TRUE(hasBehavior("https://www.disneyplus.com/"_s, NeedsZeroMaxTouchPointsQuirk));
        EXPECT_TRUE(hasBehavior("https://webex.com/"_s, NeedsScriptToEvaluateBeforeRunningScriptFromURLQuirk));
        EXPECT_TRUE(hasBehavior("https://www.webex.com/"_s, NeedsScriptToEvaluateBeforeRunningScriptFromURLQuirk));
        EXPECT_TRUE(hasBehavior("https://bing.com/"_s, ShouldPreventOrientationMediaQueryFromEvaluatingToLandscapeQuirk));
        EXPECT_TRUE(hasBehavior("https://www.bing.com/"_s, ShouldPreventOrientationMediaQueryFromEvaluatingToLandscapeQuirk));
        EXPECT_TRUE(hasBehavior("https://facebook.com/"_s, ShouldFlipScreenDimensionsQuirk));
        EXPECT_TRUE(hasBehavior("https://www.facebook.com/"_s, ShouldFlipScreenDimensionsQuirk));
    }

    {
        ScopedHomeViewOverride notHomeView { false };
        EXPECT_FALSE(hasBehavior("https://play.hbomax.com/"_s, NeedsZeroMaxTouchPointsQuirk));
        EXPECT_FALSE(hasBehavior("https://play.hbomax.com/"_s, ShouldSupportHoverMediaQueriesQuirk));
        EXPECT_FALSE(hasBehavior("https://www.disneyplus.com/"_s, NeedsZeroMaxTouchPointsQuirk));
        EXPECT_FALSE(hasBehavior("https://www.webex.com/"_s, NeedsScriptToEvaluateBeforeRunningScriptFromURLQuirk));
        EXPECT_FALSE(hasBehavior("https://www.bing.com/"_s, ShouldPreventOrientationMediaQueryFromEvaluatingToLandscapeQuirk));
        EXPECT_FALSE(hasBehavior("https://www.facebook.com/"_s, ShouldFlipScreenDimensionsQuirk));
    }
}

TEST_F(QuirksTest, DesktopUserAgentAppliesOnlyOnHomeViewToTheListedSites)
{
    {
        ScopedHomeViewOverride homeView { true };
        for (auto url : { "https://netflix.com/"_s, "https://www.netflix.com/watch/1"_s, "https://www.messenger.com/"_s, "https://www.webex.com/"_s, "https://www.hulu.com/"_s, "https://zoom.us/"_s, "https://us02web.zoom.us/j/1"_s, "https://zoom.com/"_s, "https://www.tiktok.com/"_s, "https://www.disneyplus.com/"_s, "https://www.max.com/"_s, "https://meet.google.com/abc-defg-hij"_s, "https://apps.google.com/meet/"_s, "https://apps.google.com/meet/?authuser=0"_s, "https://apps.google.com/u/0/meet/"_s })
            EXPECT_TRUE(WebCore::Quirks::needsDesktopUserAgent(URL { url })) << url.characters();

        for (auto url : { "https://www.example.com/"_s, "https://notzoom.us/"_s, "https://mail.google.com/"_s, "https://apps.google.com/"_s, "https://apps.google.com/meet/settings"_s, "https://meet.example.com/"_s })
            EXPECT_FALSE(WebCore::Quirks::needsDesktopUserAgent(URL { url })) << url.characters();
    }

    {
        ScopedHomeViewOverride notHomeView { false };
        EXPECT_FALSE(WebCore::Quirks::needsDesktopUserAgent(URL { "https://www.netflix.com/"_s }));
        EXPECT_FALSE(WebCore::Quirks::needsDesktopUserAgent(URL { "https://meet.google.com/abc-defg-hij"_s }));
    }
}

static Vector<String> injectedStyleSheetsForTopURL(ASCIILiteral urlString)
{
    Vector<String> styleSheets;
    for (const auto& behavior : resolveQuirksForTopURL(urlString).behaviorsMatching(WebCore::QuirkBehaviorID::NeedsStyleSheetInjectedQuirk))
        styleSheets.append(behavior.styleSheet);
    return styleSheets;
}

TEST_F(QuirksTest, HomeViewPopupsAreHiddenByInjectedStyleSheetsOnlyOnHomeView)
{
    struct Site {
        ASCIILiteral url;
        ASCIILiteral selector;
    };
    static constexpr std::array sites {
        Site { "https://accounts.google.com/signin/identifier"_s, "div[data-tag*='passkey_first_auth_factor_error'] iframe"_s },
        Site { "https://accounts.google.com/v3/signin/identifier"_s, "div[data-tag*='passkey_first_auth_factor_error'] iframe"_s },
        Site { "https://accounts.google.com/signin/identifier?continue=https%3A%2F%2Fwww.google.com%2F"_s, "div[data-tag*='passkey_first_auth_factor_error'] iframe"_s },
        Site { "https://accounts.google.com/v3/signin/identifier?flowName=GlifWebSignIn"_s, "div[data-tag*='passkey_first_auth_factor_error'] iframe"_s },
        Site { "https://goal.com/"_s, "div.modal_modal___IHnY.component-modal.modal_fade-in__PHe0E"_s },
        Site { "https://www.goal.com/en-us/news?x=1"_s, "div.modal_modal___IHnY.component-modal.modal_fade-in__PHe0E"_s },
        Site { "https://loveandlemons.com/"_s, "div#subscribe-popup"_s },
        Site { "https://www.goal.com/"_s, "div.modal_modal___IHnY.component-modal.modal_fade-in__PHe0E"_s },
        Site { "https://www.latimes.com/"_s, "modality-custom-element[name^=metering]"_s },
        Site { "https://www.latimes.com/"_s, "DIV.modality-content"_s },
        Site { "https://www.loveandlemons.com/"_s, "div#subscribe-popup"_s },
    };

    {
        ScopedHomeViewOverride homeView { true };
        for (auto& site : sites) {
            auto styleSheets = injectedStyleSheetsForTopURL(site.url);
            ASSERT_EQ(styleSheets.size(), 1u) << site.url.characters();
            EXPECT_TRUE(styleSheets[0].contains(StringView { site.selector })) << site.url.characters();
            EXPECT_TRUE(styleSheets[0].contains("visibility: hidden"_s)) << site.url.characters();
            // Quirk style sheets are cascaded above every author origin, so !important would be redundant.
            EXPECT_FALSE(styleSheets[0].contains("!important"_s)) << site.url.characters();
        }

        EXPECT_TRUE(injectedStyleSheetsForTopURL("https://accounts.google.com/signin/challenge"_s).isEmpty());
        EXPECT_TRUE(injectedStyleSheetsForTopURL("https://mail.google.com/signin/identifier"_s).isEmpty());
        EXPECT_TRUE(injectedStyleSheetsForTopURL("https://www.example.com/"_s).isEmpty());
    }

    {
        ScopedHomeViewOverride notHomeView { false };
        for (auto& site : sites)
            EXPECT_TRUE(injectedStyleSheetsForTopURL(site.url).isEmpty()) << site.url.characters();
    }
}

TEST_F(QuirksTest, HomeViewTableQuirksDoNotLeakOntoOtherSites)
{
    using enum WebCore::QuirkBehaviorID;

    ScopedHomeViewOverride homeView { true };
    EXPECT_FALSE(hasBehavior("https://www.example.com/"_s, NeedsZeroMaxTouchPointsQuirk));
    EXPECT_FALSE(hasBehavior("https://www.example.com/"_s, ShouldSupportHoverMediaQueriesQuirk));
    EXPECT_FALSE(hasBehavior("https://www.example.com/"_s, NeedsScriptToEvaluateBeforeRunningScriptFromURLQuirk));
    EXPECT_FALSE(hasBehavior("https://www.example.com/"_s, ShouldPreventOrientationMediaQueryFromEvaluatingToLandscapeQuirk));
    EXPECT_FALSE(hasBehavior("https://www.example.com/"_s, ShouldFlipScreenDimensionsQuirk));
}

#endif // PLATFORM(APPLETV)

} // namespace TestWebKitAPI
