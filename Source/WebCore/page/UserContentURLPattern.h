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
 
#pragma once

#include <wtf/Forward.h>
#include <wtf/RefCounted.h>
#include <wtf/TZoneMalloc.h>
#include <wtf/URL.h>
#include <wtf/Vector.h>
#include <wtf/text/WTFString.h>

namespace WebCore {

class Document;
class RegistrableDomain;

enum class UserContentMatchParentFrame : uint8_t;

class UserContentURLPattern {
public:
    UserContentURLPattern() = default;

    enum class Error : uint8_t {
        None,
        Invalid,
        MissingScheme,
        MissingHost,
        InvalidHost,
        MissingPath,
    };

    explicit UserContentURLPattern(StringView pattern)
    {
        m_error = parse(pattern);
    }

    WEBCORE_EXPORT UserContentURLPattern(StringView scheme, StringView host, StringView path);

    bool isValid() const { return m_error == Error::None; }
    Error error() const { return m_error; }

    template <typename T>
    bool matches(const T& test) const
    {
        if (!isValid())
            return false;
        return matchesScheme(test) && matchesHost(test) && matchesPath(test);
    }

    const String& scheme() const LIFETIME_BOUND { return m_scheme; }
    const String& host() const LIFETIME_BOUND { return m_host; }
    const String& path() const LIFETIME_BOUND { return m_path; }

    bool matchAllHosts() const { return m_matchSubdomains && m_host.isEmpty(); }
    bool matchSubdomains() const { return m_matchSubdomains; }

    // The host with the '*' wildcard, if matchSubdomains is true, otherwise same as host().
    WEBCORE_EXPORT String originalHost() const;

    WEBCORE_EXPORT bool matchesScheme(const URL&) const;
    bool matchesHost(const URL& url) const { return matchesHost(url.host()); }
    bool matchesPath(const URL& url) const { return matchesPath(url.path()); }

    WEBCORE_EXPORT bool matchesScheme(const UserContentURLPattern&) const;
    bool matchesHost(const UserContentURLPattern& other) const { return matchesHost(other.host()); }
    bool matchesPath(const UserContentURLPattern& other) const { return matchesPath(other.path()); }

    NODELETE WEBCORE_EXPORT bool operator==(const UserContentURLPattern& other) const;

    static bool matchesPatterns(const URL&, const Vector<UserContentURLPattern>& allowlist, const Vector<UserContentURLPattern>& blocklist);

    // The URL to match user content patterns against for the document, which is the parent frame's URL for some documents.
    static URL urlForMatching(const Document&, UserContentMatchParentFrame);

    WEBCORE_EXPORT static std::optional<RegistrableDomain> siteMatchedByPatterns(const Vector<UserContentURLPattern>&);

private:
    WEBCORE_EXPORT Error parse(StringView pattern);
    void normalizeHostAndSetMatchSubdomains();

    NODELETE WEBCORE_EXPORT bool matchesHost(StringView) const;
    NODELETE WEBCORE_EXPORT bool matchesPath(StringView) const;

    String m_scheme;
    String m_host;
    String m_path;

    Error m_error { Error::Invalid };
    bool m_matchSubdomains { false };
};

NODELETE WEBCORE_EXPORT bool matchesWildcardPattern(StringView pattern, StringView testString);

// The parsed match patterns of a user script or style sheet, shared by its copies.
class ParsedUserContentURLPatterns : public RefCounted<ParsedUserContentURLPatterns> {
    WTF_MAKE_TZONE_ALLOCATED(ParsedUserContentURLPatterns);
public:
    static Ref<const ParsedUserContentURLPatterns> create(const Vector<String>& allowlist, const Vector<String>& blocklist);

    const Vector<UserContentURLPattern>& allowlist() const LIFETIME_BOUND { return m_allowlist; }
    const Vector<UserContentURLPattern>& blocklist() const LIFETIME_BOUND { return m_blocklist; }

private:
    ParsedUserContentURLPatterns(Vector<UserContentURLPattern>&& allowlist, Vector<UserContentURLPattern>&& blocklist);

    const Vector<UserContentURLPattern> m_allowlist;
    const Vector<UserContentURLPattern> m_blocklist;
};

// Finds, by host, the user scripts or style sheets whose allowlist can match a document, without
// testing every pattern. The result can include some that don't match.
class UserContentURLPatternIndex {
public:
    // Items are identified by their position in the order they're appended.
    WEBCORE_EXPORT void append(const Vector<String>& allowlist, UserContentMatchParentFrame);

    // Positions of the items that can match, in increasing order.
    WEBCORE_EXPORT Vector<unsigned> candidates(const Document&) const;
    WEBCORE_EXPORT Vector<unsigned> candidates(std::span<const URL>) const;

private:
    // Only the hash of each pattern's host is kept, to save memory. A collision just adds a candidate.
    struct HostEntry {
        unsigned hostHash;
        unsigned position;
        auto operator<=>(const HostEntry&) const = default;
    };

    void sortHostEntries() const;

    unsigned m_size { 0 };
    Vector<unsigned> m_anyHostPositions;
    mutable Vector<HostEntry> m_hostEntries;
    mutable bool m_hostEntriesAreSorted { true };
    unsigned m_longestHostLength { 0 };
    bool m_needsAboutBlankParentURL { false };
    bool m_needsOpaqueOriginParentURL { false };
};

} // namespace WebCore
