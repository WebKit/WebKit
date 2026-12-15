/*
 * Copyright (C) 2014-2025 Apple Inc. All rights reserved.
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

#import "config.h"
#import "LegacyCDMPrivateAVFObjC.h"

#if ENABLE(LEGACY_ENCRYPTED_MEDIA) && HAVE(AVCONTENTKEYSESSION)

#import "CDMSessionAVContentKeySession.h"
#import "LegacyCDM.h"
#import "MIMEType.h"
#import "MediaPlayer.h"
#import "MediaPlayerPrivateMediaSourceAVFObjC.h"
#import <wtf/TZoneMallocInlines.h>
#import <wtf/text/StringToIntegerConversion.h>
#import <wtf/text/StringView.h>

#import "VideoToolboxSoftLink.h"

namespace WebCore {

WTF_MAKE_TZONE_ALLOCATED_IMPL(LegacyCDMPrivateAVFObjC);

auto LegacyCDMPrivateAVFObjC::parseKeySystem(const String& keySystem) -> std::optional<KeySystemParameters>
{
    // Format: com.apple.fps.<2|3>_<N>(,<N>)* where each N is a run of ASCII digits that fits in an int.
    static constexpr auto keySystemPrefix = "com.apple.fps."_s;
    StringView keySystemView { keySystem };
    if (!startsWithIgnoringASCIICase(keySystemView, keySystemPrefix))
        return std::nullopt;

    auto version = keySystemView.substring(keySystemPrefix.length());
    if (version.length() < 3 || (version[0] != '2' && version[0] != '3') || version[1] != '_')
        return std::nullopt;

    int cdmVersion = version[0] - '0';
    Vector<int> protocolVersions;
    for (auto protocolVersionString : version.substring(2).splitAllowingEmptyEntries(',')) {
        if (protocolVersionString.isEmpty() || !protocolVersionString.containsOnly<isASCIIDigit>())
            return std::nullopt;
        auto protocolVersion = parseInteger<int>(protocolVersionString);
        if (!protocolVersion)
            return std::nullopt;
        protocolVersions.append(*protocolVersion);
    }
    return { { cdmVersion, WTF::move(protocolVersions) } };
}

LegacyCDMPrivateAVFObjC::~LegacyCDMPrivateAVFObjC()
{
    for (auto& session : m_sessions)
        session->invalidateCDM();
}

static bool queryDecoderAvailability()
{
    if (!canLoad_VideoToolbox_VTGetGVADecoderAvailability())
        return true;

    uint32_t totalInstanceCount = 0;
    OSStatus status = VTGetGVADecoderAvailability(&totalInstanceCount, nullptr);
    return status == noErr && totalInstanceCount;
}

bool LegacyCDMPrivateAVFObjC::supportsKeySystem(const String& keySystem)
{
    if (!queryDecoderAvailability())
        return false;

    auto parameters = parseKeySystem(keySystem);
    if (!parameters)
        return false;

    if (parameters.value().version == 3 && !CDMSessionAVContentKeySession::isAvailable())
        return false;

    return true;
}

bool LegacyCDMPrivateAVFObjC::supportsKeySystemAndMimeType(const String& keySystem, const String& mimeType)
{
    if (!supportsKeySystem(keySystem))
        return false;

    if (mimeType.isEmpty())
        return true;

#if ENABLE(MEDIA_SOURCE)
    // FIXME: Why is this ignoring case since the check in supportsMIMEType is checking case?
    if (equalLettersIgnoringASCIICase(mimeType, "keyrelease"_s))
        return true;

    MediaEngineSupportParameters parameters {
        .platformType = PlatformMediaDecodingType::MediaSource,
        .type = MIMEType::parse(mimeType)
    };

    return MediaPlayerPrivateMediaSourceAVFObjC::supportsTypeAndCodecs(parameters) != MediaPlayer::SupportsType::IsNotSupported;
#else
    return MediaPlayer::supportsKeySystem(keySystem, mimeType);
#endif
}

bool LegacyCDMPrivateAVFObjC::supportsMIMEType(const String& mimeType) const
{
#if ENABLE(MEDIA_SOURCE)
    // FIXME: Why is this checking case since the check in supportsKeySystemAndMimeType is ignoring case?
    if (mimeType == "keyrelease"_s)
        return true;

    MediaEngineSupportParameters parameters {
        .platformType = PlatformMediaDecodingType::MediaSource,
        .type = MIMEType::parse(mimeType)
    };

    return MediaPlayerPrivateMediaSourceAVFObjC::supportsTypeAndCodecs(parameters) != MediaPlayer::SupportsType::IsNotSupported;
#else
    return MediaPlayer::supportsKeySystem(m_cdm->keySystem(), mimeType);
#endif
}

RefPtr<LegacyCDMSession> LegacyCDMPrivateAVFObjC::createSession(LegacyCDMSessionClient& client)
{
    RELEASE_ASSERT(isMainThread());
    String keySystem = m_cdm->keySystem(); // Local copy for StringView usage
    auto parameters = parseKeySystem(m_cdm->keySystem());
    ASSERT(parameters);
    if (!parameters)
        return nullptr;

    RefPtr session = CDMSessionAVContentKeySession::create(WTF::move(parameters.value().protocols), parameters.value().version, *this, client);

    m_sessions.append(session.get());
    return WTF::move(session);
}

void LegacyCDMPrivateAVFObjC::invalidateSession(CDMSessionAVContentKeySession* session)
{
    RELEASE_ASSERT(isMainThread());
    ASSERT(m_sessions.contains(session));
    m_sessions.removeAll(session);
}

void LegacyCDMPrivateAVFObjC::ref() const
{
    m_cdm->ref();
}

void LegacyCDMPrivateAVFObjC::deref() const
{
    m_cdm->deref();
}

LegacyCDM& LegacyCDMPrivateAVFObjC::cdm() const
{
    return m_cdm.get();
}

}

#endif // ENABLE(LEGACY_ENCRYPTED_MEDIA)
