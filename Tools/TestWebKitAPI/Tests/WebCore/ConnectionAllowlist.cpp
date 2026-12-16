/*
 * Copyright (C) 2026 Helmut Januschka <helmut@januschka.com>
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
#include <JavaScriptCore/InitializeThreading.h>
#include <WebCore/ConnectionAllowlist.h>
#include <WebCore/HTTPHeaderNames.h>
#include <WebCore/ResourceResponse.h>
#include <WebCore/URLPattern.h>

namespace TestWebKitAPI {
using namespace WebCore;

static std::unique_ptr<ConnectionAllowlist> parse(const String& headerValue, ConnectionAllowlist::Disposition disposition = ConnectionAllowlist::Disposition::Enforce)
{
    auto headerName = disposition == ConnectionAllowlist::Disposition::Report
        ? HTTPHeaderName::ConnectionAllowlistReportOnly
        : HTTPHeaderName::ConnectionAllowlist;
    ResourceResponse response { URL { "https://example.com/index.html"_str }, "text/html"_s, 0, "UTF-8"_s };
    response.setHTTPHeaderField(headerName, headerValue);
    return parseConnectionAllowlist(response, disposition);
}

TEST(ConnectionAllowlist, Parsing)
{
    JSC::initialize();
    WTF::initializeMainThread();

    // No header.
    EXPECT_NULL(parse(""_s));

    // First item must be an inner list.
    EXPECT_NULL(parse("\"https://a.example\""_s));
    EXPECT_NULL(parse("response-origin"_s));

    // Pattern strings; redirects and webrtc are blocked by default.
    {
        auto allowlist = parse("(\"https://a.example\" \"https://b.example/api/*\")"_s);
        ASSERT_NOT_NULL(allowlist);
        EXPECT_EQ(allowlist->patterns.size(), 2u);
        EXPECT_TRUE(allowlist->matchesURL(URL { "https://a.example/"_str }));
        EXPECT_TRUE(allowlist->matchesURL(URL { "https://b.example/api/data"_str }));
        EXPECT_FALSE(allowlist->matchesURL(URL { "https://b.example/other"_str }));
        EXPECT_FALSE(allowlist->matchesURL(URL { "https://c.example/"_str }));
        EXPECT_EQ(allowlist->redirects, ConnectionAllowlist::RedirectHandling::Block);
        EXPECT_EQ(allowlist->webrtc, ConnectionAllowlist::WebRTCHandling::Block);
    }

    // response-origin token.
    {
        auto allowlist = parse("(response-origin)"_s);
        ASSERT_NOT_NULL(allowlist);
        EXPECT_EQ(allowlist->patterns.size(), 1u);
        EXPECT_TRUE(allowlist->matchesURL(URL { "https://example.com/anything"_str }));
        EXPECT_FALSE(allowlist->matchesURL(URL { "https://other.example/"_str }));
    }

    // Unexpected values, and serialized patterns that fail to build, are ignored.
    {
        auto allowlist = parse("(\"https://a.example\" 42 ?1 unknown-token \"h(ttps://bad\")"_s);
        ASSERT_NOT_NULL(allowlist);
        EXPECT_EQ(allowlist->patterns.size(), 1u);
        EXPECT_TRUE(allowlist->matchesURL(URL { "https://a.example/"_str }));
    }

    // Only the first list item is used.
    {
        auto allowlist = parse("(\"https://a.example\"), (\"https://b.example\")"_s);
        ASSERT_NOT_NULL(allowlist);
        EXPECT_EQ(allowlist->patterns.size(), 1u);
        EXPECT_FALSE(allowlist->matchesURL(URL { "https://b.example/"_str }));
    }

    // Local URLs always match, even against an empty allowlist.
    {
        auto allowlist = parse("(\"h(ttps://bad\")"_s);
        ASSERT_NOT_NULL(allowlist);
        EXPECT_EQ(allowlist->patterns.size(), 0u);
        EXPECT_TRUE(allowlist->matchesURL(URL { "data:text/plain,x"_str }));
        EXPECT_TRUE(allowlist->matchesURL(URL { "blob:https://example.com/0"_str }));
        EXPECT_TRUE(allowlist->matchesURL(URL { "about:blank"_str }));
        EXPECT_FALSE(allowlist->matchesURL(URL { "https://a.example/"_str }));
    }

    // Parameters.
    {
        auto allowlist = parse("(\"https://a.example\");report-to=endpoint;redirects=allow;webrtc=allow"_s);
        ASSERT_NOT_NULL(allowlist);
        EXPECT_EQ(allowlist->reportTo, "endpoint"_s);
        EXPECT_EQ(allowlist->redirects, ConnectionAllowlist::RedirectHandling::Allow);
        EXPECT_EQ(allowlist->webrtc, ConnectionAllowlist::WebRTCHandling::Allow);
    }

    // An unknown token means allow, for forward compatibility.
    {
        auto allowlist = parse("(\"https://a.example\");redirects=something;webrtc=something;other=1"_s);
        ASSERT_NOT_NULL(allowlist);
        EXPECT_TRUE(allowlist->reportTo.isNull());
        EXPECT_EQ(allowlist->redirects, ConnectionAllowlist::RedirectHandling::Allow);
        EXPECT_EQ(allowlist->webrtc, ConnectionAllowlist::WebRTCHandling::Allow);
    }

    // An explicit block token blocks.
    {
        auto allowlist = parse("(\"https://a.example\");redirects=block;webrtc=block"_s);
        ASSERT_NOT_NULL(allowlist);
        EXPECT_EQ(allowlist->redirects, ConnectionAllowlist::RedirectHandling::Block);
        EXPECT_EQ(allowlist->webrtc, ConnectionAllowlist::WebRTCHandling::Block);
    }

    // Non-token parameters leave the blocked defaults.
    {
        auto allowlist = parse("(\"https://a.example\");redirects=\"allow\";report-to=7"_s);
        ASSERT_NOT_NULL(allowlist);
        EXPECT_TRUE(allowlist->reportTo.isNull());
        EXPECT_EQ(allowlist->redirects, ConnectionAllowlist::RedirectHandling::Block);
    }

    // Disposition.
    {
        auto enforced = parse("(\"https://a.example\")"_s);
        ASSERT_NOT_NULL(enforced);
        EXPECT_EQ(enforced->disposition, ConnectionAllowlist::Disposition::Enforce);

        auto reportOnly = parse("(\"https://a.example\")"_s, ConnectionAllowlist::Disposition::Report);
        ASSERT_NOT_NULL(reportOnly);
        EXPECT_EQ(reportOnly->disposition, ConnectionAllowlist::Disposition::Report);
    }
}

} // namespace TestWebKitAPI
