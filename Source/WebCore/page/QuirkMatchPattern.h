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

#pragma once

#include <WebCore/UserContentURLPattern.h>
#include <algorithm>
#include <array>
#include <compare>
#include <optional>
#include <span>
#include <utility>
#include <wtf/StdLibExtras.h>
#include <wtf/URL.h>
#include <wtf/Vector.h>
#include <wtf/text/StringView.h>
#include <wtf/text/WTFString.h>

// QuirkMatchPattern is a match pattern style syntax, parsed at runtime, that
// identifies the URLs a served quirk applies to:
//
//     *://www.example.com/*        exactly www.example.com, any path
//     *://*.example.com/*          example.com or any subdomain of it
//     *://example.com/store/*      example.com, paths under /store/
//     *://*/*                      every HTTP-family URL
//     *://*.google.*/search        /search only
//     *://*.google.*/search?*      /search with any query
//     *://amazon.*/*               amazon.com, amazon.co.uk, but not www.amazon.com
//     *://*.amazon.*/*             any of the above, plus their subdomains

namespace WebCore {

enum class URLEnvironment : uint8_t {
    SmallScreen,
    Desktop,
    TubularApp,
    LensApp,
    SafariWebApp,
    HomeView,
};

WEBCORE_EXPORT bool evaluateURLEnvironment(URLEnvironment);

class OSVersionCondition {
public:
    enum class OS : uint8_t {
        MacOS,
        IOS,
        VisionOS,
        TVOS,
        WatchOS,
    };

    // Scripts/validate-quirk-table.py parses these entries, so keep each as `{ OS::X, "name"_s },` on its own line.
    static constexpr auto osNames = WTF::toArray<std::pair<OS, ASCIILiteral>>({
        { OS::MacOS, "mac"_s },
        { OS::IOS, "iOS"_s },
        { OS::VisionOS, "vision"_s },
        { OS::TVOS, "appleTV"_s },
        { OS::WatchOS, "watch"_s },
    });

    class Version {
    public:
        static constexpr size_t maximumComponentCount = 3;

        Version(unsigned major, unsigned minor, unsigned patch)
            : m_components { major, minor, patch }
        {
        }

        WEBCORE_EXPORT static std::optional<Version> parse(StringView);

        unsigned majorVersion() const { return m_components[0]; }

        WEBCORE_EXPORT std::strong_ordering comparePrefix(const Version&) const;

    private:
        Version() = default;

        Vector<unsigned, maximumComponentCount> m_components;
    };

    class VersionRange {
    public:
        WEBCORE_EXPORT static std::optional<VersionRange> create(std::optional<Version> minimum, std::optional<Version> maximum);
        WEBCORE_EXPORT bool contains(const Version&) const;

    private:
        VersionRange(std::optional<Version> minimum, std::optional<Version> maximum)
            : m_minimum(minimum)
            , m_maximum(maximum)
        {
        }

        std::optional<Version> m_minimum;
        std::optional<Version> m_maximum;
    };

    struct OSVersion {
        OS os;
        Version version;
    };

    WEBCORE_EXPORT static std::optional<OSVersion> current();

    WEBCORE_EXPORT void add(OS, VersionRange);
    WEBCORE_EXPORT bool matches(const std::optional<OSVersion>&) const;

private:
    Vector<std::pair<OS, VersionRange>, 1> m_ranges;
};

// The version of the running WebCore, from Version.xcconfig. Unknown on ports that don't define it.
WEBCORE_EXPORT std::optional<OSVersionCondition::Version> currentWebKitVersion();

class URLMatchContext {
public:
    URLMatchContext(const URL& url)
        : m_url(url)
    {
    }

    const URL& url() const LIFETIME_BOUND { return m_url; }

    StringView host() const LIFETIME_BOUND { return m_url.host(); }

    WEBCORE_EXPORT const String& domainWithoutPublicSuffix() const LIFETIME_BOUND;

    WEBCORE_EXPORT const String& registrableDomain() const LIFETIME_BOUND;

private:
    const URL m_url;
    mutable std::optional<String> m_registrableDomain;
    mutable std::optional<String> m_domainWithoutPublicSuffix;
};

class QuirkMatchPattern {
public:
    WEBCORE_EXPORT static std::optional<QuirkMatchPattern> parse(StringView);

    WEBCORE_EXPORT explicit QuirkMatchPattern(String&&);

    bool isValid() const { return m_pattern.isValid(); }

    WEBCORE_EXPORT bool matches(const URLMatchContext&) const;

    const String& string() const LIFETIME_BOUND { return m_string; }
    const String& host() const LIFETIME_BOUND { return m_pattern.host(); }

    friend bool operator==(const QuirkMatchPattern& a, const QuirkMatchPattern& b) { return a.m_string == b.m_string; }

private:
    NODELETE QuirkMatchPattern(String&&, UserContentURLPattern&&, bool matchesAnyPublicSuffix);

    String m_string;

    UserContentURLPattern m_pattern;
    bool m_matchesAnyPublicSuffix { false };
};

WEBCORE_EXPORT TextStream& operator<<(TextStream&, const QuirkMatchPattern&);

inline bool anyPatternMatches(std::span<const QuirkMatchPattern> patterns, const URLMatchContext& context)
{
    return std::ranges::any_of(patterns, [&](auto& pattern) {
        return pattern.matches(context);
    });
}

} // namespace WebCore
