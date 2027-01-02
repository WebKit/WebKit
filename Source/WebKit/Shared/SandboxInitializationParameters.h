/*
 * Copyright (C) 2013 Apple Inc. All rights reserved.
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

#ifndef SandboxInitializationParameters_h
#define SandboxInitializationParameters_h

#include <wtf/Vector.h>
#include <wtf/text/UTF8CStringView.h>
#include <wtf/text/WTFString.h>

#if PLATFORM(COCOA)
OBJC_CLASS NSString;
#endif

namespace WebKit {

class SandboxInitializationParameters {
    WTF_MAKE_NONCOPYABLE(SandboxInitializationParameters);
public:
    SandboxInitializationParameters();
    ~SandboxInitializationParameters();

#if PLATFORM(COCOA)
    void addConfDirectoryParameter(ASCIILiteral name, int confID);
    void addPathParameter(ASCIILiteral name, NSString *path);
    void addPathParameter(ASCIILiteral name, UTF8CStringView path);
    void addParameter(ASCIILiteral name, UTF8CString&& value);

    Vector<const char*> namedParameterVector() const;

    NODELETE size_t count() const;
    NODELETE ASCIILiteral name(size_t index) const;
    NODELETE const char* value(size_t index) const;

    enum class ProfileSelectionMode : uint8_t {
        UseDefaultSandboxProfilePath,
        UseOverrideSandboxProfilePath,
        UseSandboxProfile
    };

    ProfileSelectionMode mode() const { return m_profileSelectionMode; }

    void setOverrideSandboxProfilePath(RefPtr<StringImpl>&& path)
    {
        m_profileSelectionMode = ProfileSelectionMode::UseOverrideSandboxProfilePath;
        m_overrideSandboxProfilePathOrSandboxProfile = WTF::move(path);
    }

    StringImpl* overrideSandboxProfilePath() const LIFETIME_BOUND
    {
        ASSERT(m_profileSelectionMode == ProfileSelectionMode::UseOverrideSandboxProfilePath);
        return m_overrideSandboxProfilePathOrSandboxProfile;
    }

    void setSandboxProfile(RefPtr<StringImpl>&& profile)
    {
        m_profileSelectionMode = ProfileSelectionMode::UseSandboxProfile;
        m_overrideSandboxProfilePathOrSandboxProfile = WTF::move(profile);
    }

    StringImpl* sandboxProfile() const LIFETIME_BOUND
    {
        ASSERT(m_profileSelectionMode == ProfileSelectionMode::UseSandboxProfile);
        return m_overrideSandboxProfilePathOrSandboxProfile;
    }

    void setUserDirectorySuffix(RefPtr<StringImpl>&& suffix) { m_userDirectorySuffix = WTF::move(suffix); }
    StringImpl* userDirectorySuffix() const LIFETIME_BOUND { return m_userDirectorySuffix; }
#endif

private:
#if PLATFORM(COCOA)
    void appendPathInternal(ASCIILiteral name, const char* path);

    mutable Vector<ASCIILiteral> m_parameterNames;
    mutable Vector<UTF8CString> m_parameterValues;
    RefPtr<StringImpl> m_userDirectorySuffix;

    ProfileSelectionMode m_profileSelectionMode;
    RefPtr<StringImpl> m_overrideSandboxProfilePathOrSandboxProfile;
#endif
};

#if !PLATFORM(COCOA)
SandboxInitializationParameters::SandboxInitializationParameters()
{
}

SandboxInitializationParameters::~SandboxInitializationParameters() = default;
#endif

} // namespace WebKit

#endif // SandboxInitializationParameters_h
