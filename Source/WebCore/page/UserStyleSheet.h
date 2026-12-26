/*
 * Copyright (C) 2009-2025 Apple Inc. All rights reserved.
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

#include <WebCore/PageIdentifier.h>
#include <WebCore/UserContentTypes.h>
#include <WebCore/UserContentURLPattern.h>
#include <WebCore/UserStyleSheetTypes.h>
#include <wtf/TZoneMalloc.h>
#include <wtf/URL.h>
#include <wtf/Vector.h>

namespace WebCore {

class UserStyleSheet {
    WTF_MAKE_TZONE_ALLOCATED_EXPORT(UserStyleSheet, WEBCORE_EXPORT);
public:
    UserStyleSheet()
        : m_injectedFrames(UserContentInjectedFrames::InjectInAllFrames)
        , m_level(UserStyleLevel::User)
    {
    }

    WEBCORE_EXPORT UserStyleSheet(const String&, const URL&, Vector<String>&& = { }, Vector<String>&& = { }, UserContentInjectedFrames = UserContentInjectedFrames::InjectInAllFrames, UserContentMatchParentFrame = UserContentMatchParentFrame::Never, UserStyleLevel = UserStyleLevel::User, std::optional<PageIdentifier> = std::nullopt, bool persistsAcrossDocuments = false);
    // Copies count as users of the interned source, and moves transfer it.
    WEBCORE_EXPORT UserStyleSheet(const UserStyleSheet&);
    WEBCORE_EXPORT UserStyleSheet(UserStyleSheet&&);
    WEBCORE_EXPORT UserStyleSheet& operator=(const UserStyleSheet&);
    WEBCORE_EXPORT UserStyleSheet& operator=(UserStyleSheet&&);
    WEBCORE_EXPORT ~UserStyleSheet();

    const String& source() const LIFETIME_BOUND { return m_source; }
    const URL& url() const LIFETIME_BOUND { return m_url; }
    const Vector<String>& allowlist() const LIFETIME_BOUND { return m_allowlist; }
    const Vector<String>& blocklist() const LIFETIME_BOUND { return m_blocklist; }
    UserContentInjectedFrames injectedFrames() const { return m_injectedFrames; }
    UserContentMatchParentFrame matchParentFrame() const { return m_matchParentFrame; }
    UserStyleLevel level() const { return m_level; }
    std::optional<PageIdentifier> pageID() const { return m_pageID; }
    bool persistsAcrossDocuments() const { return m_persistsAcrossDocuments; }

    // Pass the URL from UserContentURLPattern::urlForMatching(). The patterns are parsed on first use.
    WEBCORE_EXPORT bool matchesURL(const URL&) const;

private:
    String m_source;
    URL m_url;
    Vector<String> m_allowlist;
    Vector<String> m_blocklist;
    UserContentInjectedFrames m_injectedFrames { UserContentInjectedFrames::InjectInAllFrames };
    UserContentMatchParentFrame m_matchParentFrame { UserContentMatchParentFrame::Never };
    UserStyleLevel m_level { UserStyleLevel::User };
    std::optional<PageIdentifier> m_pageID;
    bool m_persistsAcrossDocuments { false };
    mutable RefPtr<const ParsedUserContentURLPatterns> m_parsedPatterns;
};

} // namespace WebCore
