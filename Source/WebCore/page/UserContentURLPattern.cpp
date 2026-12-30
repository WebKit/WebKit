/*
 * Copyright (C) 2009-2023 Apple Inc. All rights reserved.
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

#include "config.h"
#include "UserContentURLPattern.h"

#include "Document.h"
#include "FrameDestructionObserverInlines.h"
#include "LocalFrame.h"
#include "LocalFrameInlines.h"
#include "PublicSuffixStore.h"
#include "RegistrableDomain.h"
#include "SecurityOrigin.h"
#include "UserContentTypes.h"
#include <wtf/Borrow.h>
#include <wtf/NeverDestroyed.h>
#include <wtf/StdLibExtras.h>
#include <wtf/TZoneMallocInlines.h>
#include <wtf/URL.h>
#include <wtf/text/MakeString.h>
#include <wtf/text/StringHash.h>

namespace WebCore {

UserContentURLPattern::UserContentURLPattern(StringView scheme, StringView host, StringView path)
    : m_scheme(scheme.toString())
{
    if (m_scheme.isEmpty()) {
        m_error = Error::MissingScheme;
        return;
    }

    bool isFileScheme = equalLettersIgnoringASCIICase(m_scheme, "file"_s);

    m_host = host.toString();
    if (!isFileScheme && m_host.isEmpty()) {
        m_error = Error::MissingHost;
        return;
    }

    normalizeHostAndSetMatchSubdomains();

    // No other '*' can occur in the host after it is normalized.
    if (m_host.find('*') != notFound) {
        m_error = Error::InvalidHost;
        return;
    }

    // No username or password is allowed in patterns.
    if (m_host.find('@') != notFound) {
        m_error = Error::InvalidHost;
        return;
    }

    // No port is allowed in patterns.
    if (m_host.startsWith('[')) {
        auto ipv6End = m_host.find(']');
        if (ipv6End == notFound) {
            m_error = Error::InvalidHost;
            return;
        }

        if (m_host.find(':', ipv6End) != notFound) {
            m_error = Error::InvalidHost;
            return;
        }
    } else if (m_host.find(':') != notFound) {
        m_error = Error::InvalidHost;
        return;
    }

    m_path = path.toString();
    if (!m_path.startsWith("/"_s)) {
        m_error = Error::MissingPath;
        return;
    }

    m_error = Error::None;
}

std::optional<RegistrableDomain> UserContentURLPattern::siteMatchedByPatterns(const Vector<UserContentURLPattern>& patterns)
{
    std::optional<RegistrableDomain> site;
    for (auto& pattern : borrow(patterns)) {
        if (!pattern.isValid())
            continue;

        if (pattern.matchAllHosts() || PublicSuffixStore::singleton().isPublicSuffix(pattern.host()))
            return std::nullopt;

        if (pattern.host().isEmpty())
            continue;

        auto patternSite = RegistrableDomain::uncheckedCreateFromHost(pattern.host());
        if (site && *site != patternSite)
            return std::nullopt;
        site = WTF::move(patternSite);
    }
    return site;
}

bool UserContentURLPattern::operator==(const UserContentURLPattern& other) const
{
    return this == &other || (m_error == other.m_error && m_matchSubdomains == other.m_matchSubdomains
        && m_scheme == other.m_scheme && m_host == other.m_host && m_path == other.m_path);
}

URL UserContentURLPattern::urlForMatching(const Document& document, UserContentMatchParentFrame matchParentFrame)
{
    auto url = document.url();

    bool shouldMatchParentFrame = false;
    switch (matchParentFrame) {
    case UserContentMatchParentFrame::ForOpaqueOrigins:
        shouldMatchParentFrame = url.protocolIsAbout() || url.protocolIsBlob() || url.protocolIsData();
        break;
    case UserContentMatchParentFrame::ForAboutBlank:
        shouldMatchParentFrame = url.isAboutBlank();
        break;
    case UserContentMatchParentFrame::Never:
        break;
    }

    if (!shouldMatchParentFrame)
        return url;

    RefPtr frame = document.frame();
    RefPtr parentFrame = frame ? frame->tree().parent() : nullptr;
    if (!parentFrame)
        return url;

    if (RefPtr localParentFrame = dynamicDowncast<LocalFrame>(*parentFrame)) {
        if (RefPtr parentDocument = localParentFrame->document())
            return parentDocument->url();
        return url;
    }

    // The parent's document is in another process, so match against its origin, the only part of its URL known here.
    RefPtr parentOrigin = parentFrame->frameDocumentSecurityOrigin();
    if (!parentOrigin || parentOrigin->isOpaque())
        return url;
    return parentOrigin->toURL();
}

bool UserContentURLPattern::matchesPatterns(const URL& url, const Vector<UserContentURLPattern>& allowlist, const Vector<UserContentURLPattern>& blocklist)
{
    // In order for a URL to be a match it has to be present in the allowlist and not present in the blocklist.
    // If there is no allowlist at all, then all URLs are assumed to be in the allowlist.
    auto matchesURL = [&](auto& pattern) {
        return pattern.matches(url);
    };

    if (!allowlist.isEmpty() && !allowlist.containsIf(matchesURL))
        return false;

    return !blocklist.containsIf(matchesURL);
}

void UserContentURLPattern::normalizeHostAndSetMatchSubdomains()
{
    ASSERT(!m_matchSubdomains);

    if (m_host == "*"_s) {
        // The pattern can be just '*', which means match all domains.
        m_host = emptyString();
        m_matchSubdomains = true;
    } else if (m_host.startsWith("*."_s)) {
        // The first component can be '*', which means to match all subdomains.
        m_host = m_host.substring(2); // Length of "*."
        m_matchSubdomains = true;
    } else if (equalLettersIgnoringASCIICase(m_scheme, "file"_s) && equalLettersIgnoringASCIICase(m_host, "localhost"_s)) {
        // A localhost for the file scheme is also empty string. This matches what URLParser does for URL.
        m_host = emptyString();
    }
}

UserContentURLPattern::Error UserContentURLPattern::parse(StringView pattern)
{
    static constexpr ASCIILiteral schemeSeparator = "://"_s;

    size_t schemeEndPos = pattern.find(schemeSeparator);
    if (schemeEndPos == notFound)
        return Error::MissingScheme;

    m_scheme = pattern.left(schemeEndPos).toString();

    bool isFileScheme = equalLettersIgnoringASCIICase(m_scheme, "file"_s);
    size_t hostStartPos = schemeEndPos + schemeSeparator.length();
    if (!isFileScheme && hostStartPos >= pattern.length())
        return Error::MissingHost;

    size_t pathStartPos = pattern.find('/', hostStartPos);
    if (pathStartPos == notFound)
        return Error::MissingPath;

    m_host = pattern.substring(hostStartPos, pathStartPos - hostStartPos).toString();
    m_matchSubdomains = false;

    normalizeHostAndSetMatchSubdomains();

    // No other '*' can occur in the host after it is normalized.
    if (m_host.find('*') != notFound)
        return Error::InvalidHost;

    // No username or password is allowed in patterns.
    if (m_host.find('@') != notFound)
        return Error::InvalidHost;

    // No port is allowed in patterns.
    if (m_host.startsWith('[')) {
        auto ipv6End = m_host.find(']');
        if (ipv6End == notFound)
            return Error::InvalidHost;

        if (m_host.find(':', ipv6End) != notFound)
            return Error::InvalidHost;
    } else if (m_host.find(':') != notFound)
        return Error::InvalidHost;

    m_path = pattern.right(pattern.length() - pathStartPos).toString();

    return Error::None;
}

String UserContentURLPattern::originalHost() const
{
    if (matchAllHosts())
        return "*"_s;

    if (m_matchSubdomains)
        return makeString("*."_s, m_host);

    return m_host;
}

bool UserContentURLPattern::matchesScheme(const URL& url) const
{
    ASSERT(isValid());

    if (m_scheme == "*"_s)
        return url.protocolIsInHTTPFamily();

    return url.protocolIs(m_scheme);
}

bool UserContentURLPattern::matchesScheme(const UserContentURLPattern& other) const
{
    ASSERT(isValid());

    if (m_scheme == "*"_s)
        return other.scheme() == "*"_s || equalIgnoringASCIICase(other.scheme(), "https"_s) || equalIgnoringASCIICase(other.scheme(), "http"_s);

    return equalIgnoringASCIICase(other.scheme(), m_scheme);
}

bool UserContentURLPattern::matchesHost(StringView host) const
{
    ASSERT(isValid());

    if (equalIgnoringASCIICase(host, m_host))
        return true;

    if (!m_matchSubdomains)
        return false;

    // If we're matching subdomains, and we have no host, that means the pattern
    // was <scheme>://*/<whatever>, so we match anything.
    if (!m_host.length())
        return true;

    // Check if the domain is a subdomain of our host.
    if (!host.endsWithIgnoringASCIICase(m_host))
        return false;

    ASSERT(host.length() > m_host.length());

    // Check that the character before the suffix is a period.
    return host[host.length() - m_host.length() - 1] == '.';
}

bool UserContentURLPattern::matchesPath(StringView path) const
{
    ASSERT(isValid());

    return matchesWildcardPattern(m_path, path);
}

// "*" matches any number of characters. On a mismatch, only the last "*" needs to take more, so this
// is O(pattern.length() * testString.length()) at worst.
bool matchesWildcardPattern(StringView pattern, StringView testString)
{
    unsigned patternIndex = 0;
    unsigned testIndex = 0;
    std::optional<unsigned> wildcardIndex;
    unsigned wildcardTestEnd = 0;

    while (testIndex < testString.length()) {
        if (patternIndex < pattern.length() && pattern[patternIndex] == '*') {
            // A trailing wildcard matches the rest of the string.
            if (patternIndex + 1 == pattern.length())
                return true;
            wildcardIndex = patternIndex++;
            wildcardTestEnd = testIndex;
        } else if (patternIndex < pattern.length() && pattern[patternIndex] == testString[testIndex]) {
            ++patternIndex;
            ++testIndex;
        } else if (wildcardIndex) {
            patternIndex = *wildcardIndex + 1;
            testIndex = ++wildcardTestEnd;
        } else
            return false;
    }

    while (patternIndex < pattern.length() && pattern[patternIndex] == '*')
        ++patternIndex;

    return patternIndex == pattern.length();
}

WTF_MAKE_TZONE_ALLOCATED_IMPL(ParsedUserContentURLPatterns);

ParsedUserContentURLPatterns::ParsedUserContentURLPatterns(Vector<UserContentURLPattern>&& allowlist, Vector<UserContentURLPattern>&& blocklist)
    : m_allowlist(WTF::move(allowlist))
    , m_blocklist(WTF::move(blocklist))
{
}

Ref<const ParsedUserContentURLPatterns> ParsedUserContentURLPatterns::create(const Vector<String>& allowlist, const Vector<String>& blocklist)
{
    // Invalid patterns are kept, as an allowlist of only invalid patterns must match nothing.
    auto parse = [](const String& pattern) {
        return UserContentURLPattern { StringView { pattern } };
    };
    return adoptRef(*new ParsedUserContentURLPatterns(allowlist.map(parse), blocklist.map(parse)));
}

void UserContentURLPatternIndex::append(const Vector<String>& allowlist, UserContentMatchParentFrame matchParentFrame)
{
    unsigned position = m_size++;
    m_needsAboutBlankParentURL |= matchParentFrame == UserContentMatchParentFrame::ForAboutBlank;
    m_needsOpaqueOriginParentURL |= matchParentFrame == UserContentMatchParentFrame::ForOpaqueOrigins;

    bool canMatchAnyHost = allowlist.isEmpty();
    for (auto& patternString : borrow(allowlist)) {
        UserContentURLPattern pattern { StringView { patternString } };
        if (!pattern.isValid())
            continue;

        // An empty host is either "*", which matches any host, or a "file:" URL without one.
        if (pattern.host().isEmpty()) {
            canMatchAnyHost = true;
            continue;
        }

        m_hostEntries.append({ ASCIICaseInsensitiveStringViewHashTranslator::hash(pattern.host()), position });
        m_hostEntriesAreSorted = false;
        m_longestHostLength = std::max(m_longestHostLength, pattern.host().length());
    }

    if (canMatchAnyHost)
        m_anyHostPositions.append(position);
}

void UserContentURLPatternIndex::sortHostEntries() const
{
    if (m_hostEntriesAreSorted)
        return;

    std::ranges::sort(m_hostEntries);
    removeRepeatedElements(m_hostEntries);
    m_hostEntries.shrinkToFit();
    m_hostEntriesAreSorted = true;
}

Vector<unsigned> UserContentURLPatternIndex::candidates(const Document& document) const
{
    Vector<URL, 3> urls { document.url() };
    if (m_needsAboutBlankParentURL)
        urls.append(UserContentURLPattern::urlForMatching(document, UserContentMatchParentFrame::ForAboutBlank));
    if (m_needsOpaqueOriginParentURL)
        urls.append(UserContentURLPattern::urlForMatching(document, UserContentMatchParentFrame::ForOpaqueOrigins));
    return candidates(borrow(urls)->span());
}

Vector<unsigned> UserContentURLPatternIndex::candidates(std::span<const URL> urls) const
{
    sortHostEntries();

    Borrow hostEntries { m_hostEntries };
    Vector<unsigned> positions;
    for (auto& url : urls) {
        // A pattern can match a host equal to its own, or ending in "." followed by its own.
        for (StringView host = url.host(); !host.isEmpty();) {
            if (host.length() <= m_longestHostLength) {
                auto hostHash = ASCIICaseInsensitiveStringViewHashTranslator::hash(host);
                for (auto& entry : std::ranges::equal_range(hostEntries.get(), hostHash, { }, &HostEntry::hostHash))
                    positions.append(entry.position);
            }

            auto dot = host.find('.');
            if (dot == notFound)
                break;
            host = host.substring(dot + 1);
        }
    }

    if (positions.isEmpty())
        return m_anyHostPositions;

    positions.appendVector(m_anyHostPositions);
    std::ranges::sort(positions);
    removeRepeatedElements(positions);
    return positions;
}

} // namespace WebCore
