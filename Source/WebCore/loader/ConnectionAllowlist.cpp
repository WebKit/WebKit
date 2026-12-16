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
#include "ConnectionAllowlist.h"

#include "HTTPHeaderNames.h"
#include "RFC8941.h"
#include "ResourceResponse.h"
#include "SecurityOrigin.h"
#include "URLPattern.h"
#include "URLPatternOptions.h"
#include <wtf/Borrow.h>

namespace WebCore {

static RefPtr<URLPattern> buildPattern(String&& serializedPattern)
{
    auto maybePattern = URLPattern::createWithoutRegExpSupport(URLPattern::URLPatternInput { WTF::move(serializedPattern) }, String { }, URLPatternOptions { });
    if (maybePattern.hasException())
        return nullptr;
    return maybePattern.releaseReturnValue();
}

// https://w3c.github.io/connection-allowlists/#abstract-opdef-parse-a-responses-connection-allowlists
std::unique_ptr<ConnectionAllowlist> parseConnectionAllowlist(const ResourceResponse& response, ConnectionAllowlist::Disposition disposition)
{
    auto headerName = disposition == ConnectionAllowlist::Disposition::Report
        ? HTTPHeaderName::ConnectionAllowlistReportOnly
        : HTTPHeaderName::ConnectionAllowlist;
    auto header = response.httpHeaderField(headerName);
    if (header.isEmpty())
        return nullptr;

    auto parsedHeader = RFC8941::parseListStructuredFieldValue(header);
    if (!parsedHeader || parsedHeader->isEmpty())
        return nullptr;

    // Servers may deliver a list with an arbitrary number of items, but only the first is
    // used, and it has to be an inner list.
    auto borrowedHeader = borrow(*parsedHeader);
    const auto& [firstItem, parameters] = borrowedHeader[0];
    const auto* innerList = std::get_if<RFC8941::InnerList>(&firstItem);
    if (!innerList)
        return nullptr;

    Vector<Ref<URLPattern>> patterns;
    for (const auto& [item, itemParameters] : borrow(*innerList)) {
        String serializedPattern;
        if (const auto* token = std::get_if<RFC8941::Token>(&item)) {
            if (token->string() == "response-origin"_s)
                serializedPattern = SecurityOrigin::create(response.url())->toString();
        } else if (const auto* pattern = std::get_if<String>(&item))
            serializedPattern = *pattern;
        // Unexpected values, and serialized patterns that fail to build, are ignored.
        if (serializedPattern.isNull())
            continue;
        if (RefPtr pattern = buildPattern(WTF::move(serializedPattern)))
            patterns.append(pattern.releaseNonNull());
    }

    // All parameters other than these three are ignored, and a parameter whose value is not
    // a token leaves the default in place. Redirects and WebRTC are blocked by default; an
    // unknown token means allow, for forward compatibility.
    String reportTo;
    if (auto* reportToToken = parameters.getIf<RFC8941::Token>("report-to"_s))
        reportTo = reportToToken->string();

    auto redirects = ConnectionAllowlist::RedirectHandling::Block;
    if (auto* redirectsToken = parameters.getIf<RFC8941::Token>("redirects"_s))
        redirects = redirectsToken->string() == "block"_s ? ConnectionAllowlist::RedirectHandling::Block : ConnectionAllowlist::RedirectHandling::Allow;

    auto webrtc = ConnectionAllowlist::WebRTCHandling::Block;
    if (auto* webrtcToken = parameters.getIf<RFC8941::Token>("webrtc"_s))
        webrtc = webrtcToken->string() == "block"_s ? ConnectionAllowlist::WebRTCHandling::Block : ConnectionAllowlist::WebRTCHandling::Allow;

    return makeUnique<ConnectionAllowlist>(ConnectionAllowlist { WTF::move(patterns), WTF::move(reportTo), disposition, redirects, webrtc });
}

bool ConnectionAllowlist::matchesURL(const URL& url) const
{
    // "If url is local, return success." Local schemes per Fetch are about, blob and data.
    if (url.protocolIsAbout() || url.protocolIsBlob() || url.protocolIsData())
        return true;

    for (auto& pattern : patterns) {
        if (pattern->testWithoutRegExp(url))
            return true;
    }
    return false;
}

} // namespace WebCore
