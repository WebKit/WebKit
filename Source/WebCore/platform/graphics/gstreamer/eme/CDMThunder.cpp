/*
 * Copyright (C) 2020 Metrological Group B.V.
 * Copyright (C) 2020 Igalia S.L.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions
 * are met:
 *
 * 1. Redistributions of source code must retain the above copyright
 *    notice, this list of conditions and the following disclaimer.
 * 2. Redistributions in binary form must reproduce the above
 *    copyright notice, this list of conditions and the following
 *    disclaimer in the documentation and/or other materials provided
 *    with the distribution.
 *
 * THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS
 * "AS IS" AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT
 * LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR
 * A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT
 * HOLDER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL,
 * SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT
 * LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE,
 * DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY
 * THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
 * OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

#include "config.h"
#include "CDMThunder.h"

#if ENABLE(ENCRYPTED_MEDIA) && ENABLE(THUNDER)

#include "CDMKeySystemConfiguration.h"
#include "CDMProxyThunder.h"
#include "CDMRestrictions.h"
#include "CDMSessionType.h"
#include "CDMUtilities.h"
#include "GStreamerEMEUtilities.h"
#include "Logging.h"
#include "MediaKeyMessageType.h"
#include "NotImplemented.h"
#include "SharedBuffer.h"
#include "WebKitThunderDecryptorGStreamer.h"
#include <algorithm>
#include <iterator>
#include <wtf/MainThread.h>
#include <wtf/NeverDestroyed.h>
#include <wtf/PrintStream.h>
#include <wtf/TZoneMallocInlines.h>
#include <wtf/text/Base64.h>
#include <wtf/text/StringToIntegerConversion.h>

GST_DEBUG_CATEGORY(webkitMediaThunderDebugCategory);
#define GST_CAT_DEFAULT webkitMediaThunderDebugCategory

namespace {

// We are doing this to avoid conflict with CDMInstanceSession::KeyStatus.
using ThunderKeyStatus = KeyStatus;

}

static LicenseType thunderLicenseType(WebCore::CDMInstanceSession::LicenseType licenseType)
{
    switch (licenseType) {
    case WebCore::CDMInstanceSession::LicenseType::Temporary:
        return Temporary;
    case WebCore::CDMInstanceSession::LicenseType::PersistentUsageRecord:
        return PersistentUsageRecord;
    case WebCore::CDMInstanceSession::LicenseType::PersistentLicense:
        return PersistentLicense;
    default:
        ASSERT_NOT_REACHED();
        return Temporary;
    }
}

namespace WebCore {

WTF_MAKE_TZONE_ALLOCATED_IMPL(CDMFactoryThunder);
WTF_MAKE_TZONE_ALLOCATED_IMPL(CDMPrivateThunder);
WTF_MAKE_TZONE_ALLOCATED_IMPL(CDMInstanceThunder);

static CDMInstanceSession::SessionLoadFailure sessionLoadFailureFromThunder(StringImpl* loadStatus)
{
    if (equal(loadStatus, "None"_s))
        return CDMInstanceSession::SessionLoadFailure::None;
    if (equal(loadStatus, "SessionNotFound"_s))
        return CDMInstanceSession::SessionLoadFailure::NoSessionData;
    if (equal(loadStatus, "MismatchedSessionType"_s))
        return CDMInstanceSession::SessionLoadFailure::MismatchedSessionType;
    if (equal(loadStatus, "QuotaExceeded"_s))
        return CDMInstanceSession::SessionLoadFailure::QuotaExceeded;
    return CDMInstanceSession::SessionLoadFailure::Other;
}


CDMFactoryThunder& CDMFactoryThunder::singleton()
{
    static std::once_flag onceFlag;
    std::call_once(onceFlag, [] {
        ensureGStreamerInitialized();
        GST_DEBUG_CATEGORY_INIT(webkitMediaThunderDebugCategory, "webkitthunder", 0, "Thunder");
    });
    static NeverDestroyed<CDMFactoryThunder> s_factory;
    return s_factory;
}

std::unique_ptr<CDMPrivate> CDMFactoryThunder::createCDM(StringImpl* keySystem, StringImpl* mediaKeysHashSalt, const CDMPrivateClient&)
{
    UNUSED_PARAM(mediaKeysHashSalt);
    ASSERT(supportsKeySystem(keySystem));
    return makeUnique<CDMPrivateThunder>(keySystem);
}

RefPtr<CDMProxy> CDMFactoryThunder::createCDMProxy(StringImpl* keySystem)
{
    ASSERT(supportsKeySystem(keySystem));
    return adoptRef(new CDMProxyThunder(keySystem));
}

CDMFactoryThunder::CDMFactoryThunder()
{
    ASSERT(isMainThread());

    std::string emptyString;
    if (opencdm_is_type_supported(GStreamerEMEUtilities::s_WidevineKeySystem, emptyString.c_str()) == ERROR_NONE)
        m_supportedKeySystems.append(StringImpl::fromLatin1(GStreamerEMEUtilities::s_WidevineKeySystem));
    if (opencdm_is_type_supported(GStreamerEMEUtilities::s_ClearKeyKeySystem, emptyString.c_str()) == ERROR_NONE)
        m_supportedKeySystems.append(StringImpl::fromLatin1(GStreamerEMEUtilities::s_ClearKeyKeySystem));
    if (opencdm_is_type_supported(GStreamerEMEUtilities::s_PlayReadyKeySystems[0], emptyString.c_str()) == ERROR_NONE) {
        m_supportedKeySystems.append(StringImpl::fromLatin1(GStreamerEMEUtilities::s_PlayReadyKeySystems[0]));
        m_supportedKeySystems.append(StringImpl::fromLatin1(GStreamerEMEUtilities::s_PlayReadyKeySystems[1]));
    }
    GST_DEBUG("%zu supported key systems", m_supportedKeySystems.size());
}

const Vector<RefPtr<StringImpl>>& CDMFactoryThunder::supportedKeySystems() const
{
    return m_supportedKeySystems;
}

bool CDMFactoryThunder::supportsKeySystem(StringImpl* keySystem)
{
    return CDMFactoryThunder::singleton().supportedKeySystems().contains(keySystem);
}

CDMPrivateThunder::CDMPrivateThunder(StringImpl* keySystem)
    : m_keySystem(keySystem)
    , m_thunderSystem(opencdm_create_system(makeUTF8CString(keySystem).legacyCStringPointer()))
{
};

Vector<RefPtr<StringImpl>> CDMPrivateThunder::supportedInitDataTypes() const
{
    static std::once_flag onceFlag;
    static Vector<RefPtr<StringImpl>> supportedInitDataTypes;
    std::call_once(onceFlag, [] {
        supportedInitDataTypes.appendList({ "keyids"_s, "cenc"_s, "webm"_s, "cbcs"_s });
    });
    return supportedInitDataTypes;
}

bool CDMPrivateThunder::supportsConfiguration(const CDMKeySystemConfiguration& configuration) const
{
    for (auto& audioCapability : configuration.audioCapabilities) {
        if (opencdm_is_type_supported(makeUTF8CString(m_keySystem).legacyCStringPointer(), makeUTF8CString(audioCapability.contentType).legacyCStringPointer()))
            return false;
    }
    for (auto& videoCapability : configuration.videoCapabilities) {
        if (opencdm_is_type_supported(makeUTF8CString(m_keySystem).legacyCStringPointer(), makeUTF8CString(videoCapability.contentType).legacyCStringPointer()))
            return false;
    }
    return true;
}

Vector<RefPtr<StringImpl>> CDMPrivateThunder::supportedRobustnesses() const
{
    static const Vector<RefPtr<StringImpl>> defaultRobustnesses { emptyAtom(), "SW_SECURE_DECODE"_s, "SW_SECURE_CRYPTO"_s };

#if THUNDER_HAS_OCDM_SUPPORTED_ROBUSTNESS
    if (!m_thunderSystem) {
        GST_WARNING("CDMPrivateThunder: No active OpenCDM system. Falling back to default WebKit robustness levels.");
        return defaultRobustnesses;
    }

    Vector<RefPtr<StringImpl>> robustnesses { emptyAtom() };
    char** buffers = nullptr;
    uint16_t count = 0;

    auto error = opencdm_system_supported_robustness(m_thunderSystem.get(), &buffers, &count);

    if (buffers) {
        if (count) {
            robustnesses.reserveCapacity(robustnesses.size() + count);
            // There's basically no good way to avoid unsafe-buffer-usage-in-container when interacting with a legacy
            // char** buffer that doesn't depend on us. A modern opencdm API should use a std::vector or std::array,
            // but it's not in our hands. Using an unsafe span is the less bad way. It's unsafe because the compiler
            // can't ensure that buffers actually have a length of count, but we do know it's true.
            for (char* buffer : unsafeMakeSpan(buffers, count)) {
                if (buffer) {
                    if (error == ERROR_NONE)
                        robustnesses.append(StringImpl::fromLatin1(buffer));
                    free(buffer);
                }
            }
        }
        free(buffers);
    }

    if (error == ERROR_NONE && robustnesses.size() > 1)
        return robustnesses;

    GST_WARNING("Failed to get robustness levels from OCDM. Falling back to default WebKit robustness levels.");
#endif

    return defaultRobustnesses;
}

CDMRequirement CDMPrivateThunder::distinctiveIdentifiersRequirement(const CDMKeySystemConfiguration&, const CDMRestrictions&) const
{
    return CDMRequirement::Optional;
}

CDMRequirement CDMPrivateThunder::persistentStateRequirement(const CDMKeySystemConfiguration&, const CDMRestrictions&) const
{
    return CDMRequirement::Optional;
}

bool CDMPrivateThunder::distinctiveIdentifiersAreUniquePerOriginAndClearable(const CDMKeySystemConfiguration&) const
{
    return false;
}

RefPtr<CDMInstance> CDMPrivateThunder::createInstance()
{
    return adoptRef(new CDMInstanceThunder(m_keySystem));
}

void CDMPrivateThunder::loadAndInitialize()
{
    // No-op.
}

bool CDMPrivateThunder::supportsServerCertificates() const
{
    bool isSupported = opencdm_system_supports_server_certificate(m_thunderSystem.get());
    GST_DEBUG("server certificate supported %s", boolForPrinting(isSupported));
    return isSupported;
}

bool CDMPrivateThunder::supportsSessions() const
{
    // Sessions are supported.
    return true;
}

bool CDMPrivateThunder::supportsInitData(StringImpl* initDataType, const SharedBuffer& initData) const
{
    // Validate the initData buffer as an JSON object in keyids case.
    if (equalLettersIgnoringASCIICase(initDataType, "keyids"_s) && CDMUtilities::parseJSONObject(initData))
        return true;

    // Validate the initData buffer as CENC initData. FIXME: Validate it is actually CENC.
    if (equalLettersIgnoringASCIICase(initDataType, "cenc"_s) && !initData.isEmpty())
        return true;

    // Validate the initData buffer as WebM initData.
    if (equalLettersIgnoringASCIICase(initDataType, "webm"_s) && !initData.isEmpty())
        return true;

    return false;
}

RefPtr<SharedBuffer> CDMPrivateThunder::sanitizeResponse(const SharedBuffer& response) const
{
    return response.makeContiguous();
}

std::optional<RefPtr<StringImpl>> CDMPrivateThunder::sanitizeSessionId(StringImpl* sessionId) const
{
    return sessionId;
}

CDMInstanceThunder::CDMInstanceThunder(StringImpl* keySystem)
    : CDMInstanceProxy(keySystem)
    , m_thunderSystem(opencdm_create_system(makeUTF8CString(keySystem).legacyCStringPointer()))
    , m_keySystem(keySystem)
{
}

void CDMInstanceThunder::initializeWithConfiguration(const CDMKeySystemConfiguration&, AllowDistinctiveIdentifiers, AllowPersistentState,
    SuccessCallback&& callback)
{
    callback(CDMInstanceSuccessValue::Succeeded);
}

void CDMInstanceThunder::setServerCertificate(Ref<SharedBuffer>&& certificate,  SuccessCallback&& callback)
{
    auto data = certificate->extractData();
    OpenCDMError error = opencdm_system_set_server_certificate(m_thunderSystem.get(), const_cast<uint8_t*>(data.span().data()), data.size());
    callback(!error ? CDMInstanceSuccessValue::Succeeded : CDMInstanceSuccessValue::Failed);
}

void CDMInstanceThunder::setStorageDirectory(StringImpl* storageDirectory)
{
    FileSystem::makeAllDirectories(storageDirectory);
}

CDMInstanceSessionThunder::CDMInstanceSessionThunder(CDMInstanceThunder& instance)
    : CDMInstanceSessionProxy(instance)
{
    ASSERT(isMainThread());
    m_thunderSessionCallbacks.process_challenge_callback = [](OpenCDMSession*, void* userData, const char[], const uint8_t challenge[],
        const uint16_t challengeLength) {
        GST_DEBUG("Got 'challenge' OCDM notification with length %hu", challengeLength);

        // Persistent license loading can generate a challenge with length 0.
        callOnMainThread([session = WeakPtr { static_cast<CDMInstanceSessionThunder*>(userData) }, buffer = WebCore::SharedBuffer::create(unsafeMakeSpan(challenge, challengeLength))]() mutable {
            if (!session)
                return;
            session->challengeGeneratedCallback(WTF::move(buffer));
        });
    };
    m_thunderSessionCallbacks.key_update_callback = [](OpenCDMSession*, void* userData, const uint8_t keyIDData[], const uint8_t keyIDLength) {
        GST_DEBUG("Got 'key updated' OCDM notification");
        KeyIDType keyID;
        keyID.append(unsafeMakeSpan(keyIDData, keyIDLength));
        callOnMainThread([session = WeakPtr { static_cast<CDMInstanceSessionThunder*>(userData) }, keyID = WTF::move(keyID)]() mutable {
            if (!session)
                return;
            session->keyUpdatedCallback(WTF::move(keyID));
        });
    };
    m_thunderSessionCallbacks.keys_updated_callback = [](const OpenCDMSession*, void* userData) {
        GST_DEBUG("Got 'all keys updated' OCDM notification");
        callOnMainThread([session = WeakPtr { static_cast<CDMInstanceSessionThunder*>(userData) }]() {
            if (!session)
                return;
            session->keysUpdateDoneCallback();
        });
    };
    m_thunderSessionCallbacks.error_message_callback = [](OpenCDMSession*, void* userData, const char message[]) {
        GST_ERROR("Got 'error' OCDM notification: %s", message);
        callOnMainThread([session = WeakPtr { static_cast<CDMInstanceSessionThunder*>(userData) }, buffer = WebCore::SharedBuffer::create(unsafeSpan(message))]() mutable {
            if (!session)
                return;
            session->errorCallback(WTF::move(buffer));
        });
    };
}

RefPtr<CDMInstanceSession> CDMInstanceThunder::createSession()
{
    RefPtr<CDMInstanceSessionThunder> newSession = adoptRef(new CDMInstanceSessionThunder(*this));
    ASSERT(newSession);
    return newSession;
}

class ParsedResponseMessage {

public:
    ParsedResponseMessage(const RefPtr<SharedBuffer>& buffer)
    {
        if (!buffer || !buffer->size())
            return;

        GST_DEBUG("parsing buffer of size %zu", buffer->size());
        unsigned offset = 0u;
        if (buffer->size() >= 7) {
            auto data = buffer->read(0, 7);
            StringView dataString(byteCast<Latin1Character>(data.span()));
            if (dataString.endsWith(":Type:"_s)) {
                m_type.emplace(static_cast<WebCore::MediaKeyMessageType>(dataString.codeUnitAt(0) - '0'));
                offset = 7;
            }
        }
        auto remainingData = buffer->read(offset, buffer->size() - offset);
        m_payload = SharedBuffer::create(WTF::move(remainingData));
        m_isValid = true;
    }

    bool isValid() const { return m_isValid; }
    bool hasPayload() const { return static_cast<bool>(m_payload); }
    const Ref<SharedBuffer>& payload() const& { ASSERT(m_payload); return m_payload.value(); }
    Ref<SharedBuffer>& payload() & { ASSERT(m_payload); return m_payload.value(); }
    bool hasType() const { return m_type.has_value(); }
    WebCore::MediaKeyMessageType type() const { ASSERT(m_type); return m_type.value(); }
    WebCore::MediaKeyMessageType typeOr(WebCore::MediaKeyMessageType alternate) const { return m_type ? m_type.value() : alternate; }
    explicit operator bool() const { return m_isValid; }
    bool operator!() const { return !m_isValid; }

private:
    bool m_isValid { false };
    std::optional<Ref<SharedBuffer>> m_payload;
    std::optional<WebCore::MediaKeyMessageType> m_type;
};

void CDMInstanceSessionThunder::challengeGeneratedCallback(RefPtr<SharedBuffer>&& buffer)
{
    if (!buffer->size()) {
        GST_DEBUG("Ignoring empty challenge response (maybe persistent license load)");
        return;
    }
    ParsedResponseMessage parsedResponseMessage(buffer);
    if (!parsedResponseMessage) {
        GST_ERROR("response message parsing failed");
        ASSERT_NOT_REACHED();
        return;
    }

    if (!m_challengeCallbacks.isEmpty()) {
        m_message = WTF::move(parsedResponseMessage.payload());
        m_needsIndividualization = parsedResponseMessage.hasType()
            && parsedResponseMessage.type() == CDMInstanceSession::MessageType::IndividualizationRequest;

        for (const auto& challengeCallback : m_challengeCallbacks)
            challengeCallback();
        m_challengeCallbacks.clear();
    } else if (!m_sessionChangedCallbacks.isEmpty()) {
        for (auto& sessionChangedCallback : m_sessionChangedCallbacks)
            sessionChangedCallback(true, parsedResponseMessage.payload().copyRef());
        m_sessionChangedCallbacks.clear();
    } else {
        if (m_client && parsedResponseMessage.hasType()) {
            m_client->sendMessage(static_cast<CDMMessageType>(parsedResponseMessage.type()),
                WTF::move(parsedResponseMessage.payload()));
        }
    }
}

#if !defined(GST_DISABLE_GST_DEBUG) || !GST_DISABLE_GST_DEBUG
static ASCIILiteral toString(CDMInstanceSession::KeyStatus status)
{
    switch (status) {
    case CDMInstanceSession::KeyStatus::Usable:
        return "Usable"_s;
    case CDMInstanceSession::KeyStatus::Expired:
        return "Expired"_s;
    case CDMInstanceSession::KeyStatus::Released:
        return "Released"_s;
    case CDMInstanceSession::KeyStatus::OutputRestricted:
        return "OutputRestricted"_s;
    case CDMInstanceSession::KeyStatus::OutputDownscaled:
        return "OutputDownscaled"_s;
    case CDMInstanceSession::KeyStatus::StatusPending:
        return "StatusPending"_s;
    case CDMInstanceSession::KeyStatus::InternalError:
        return "InternalError"_s;
    default:
        ASSERT_NOT_REACHED();
        return "unknown"_s;
    }
}
#endif

CDMInstanceSession::KeyStatus CDMInstanceSessionThunder::status(const KeyIDType& keyID) const
{
    ThunderKeyStatus status = m_session && !isEmpty(m_sessionID) ? opencdm_session_status(m_session->get(), keyID.span().data(), keyID.size()) : StatusPending;

    switch (status) {
    case Usable:
        return CDMInstanceSession::KeyStatus::Usable;
    case Expired:
        return CDMInstanceSession::KeyStatus::Expired;
    case Released:
        return CDMInstanceSession::KeyStatus::Released;
    case OutputRestricted:
        return CDMInstanceSession::KeyStatus::OutputRestricted;
    case OutputDownscaled:
        return CDMInstanceSession::KeyStatus::OutputDownscaled;
    case StatusPending:
        return CDMInstanceSession::KeyStatus::StatusPending;
    case InternalError:
        return CDMInstanceSession::KeyStatus::InternalError;
    default:
        ASSERT_NOT_REACHED();
        return CDMInstanceSession::KeyStatus::InternalError;
    }
}

void CDMInstanceSessionThunder::keyUpdatedCallback(KeyIDType&& keyID)
{
    GST_MEMDUMP("updated key", keyID.span().data(), keyID.size());

    auto keyStatus = status(keyID);
    GST_DEBUG("updated with with key status %s", toString(keyStatus).characters());

    auto instance = cdmInstanceThunder();
    if (instance && GStreamerEMEUtilities::isPlayReadyKeySystem(instance->keySystem())) {
        // PlayReady corner case hack: It happens that the key ID
        // required by the stream and reported by the CDM have
        // different endianness of the 4-2-2 GUID components.
        RELEASE_ASSERT(keyID.size() >= 8);
        KeyIDType swappedKeyID(keyID);
        std::swap(swappedKeyID[0], swappedKeyID[3]);
        std::swap(swappedKeyID[1], swappedKeyID[2]);
        std::swap(swappedKeyID[4], swappedKeyID[5]);
        std::swap(swappedKeyID[6], swappedKeyID[7]);
        GST_MEMDUMP("updated swapped key", swappedKeyID.span().data(), swappedKeyID.size());
        m_doesKeyStoreNeedMerging |= m_keyStore.add(KeyHandle::create(keyStatus, WTF::move(swappedKeyID), BoxPtr<OpenCDMSession>(m_session)));
    }

    m_doesKeyStoreNeedMerging |= m_keyStore.add(KeyHandle::create(keyStatus, WTF::move(keyID), BoxPtr<OpenCDMSession>(m_session)));
}

void CDMInstanceSessionThunder::keysUpdateDoneCallback()
{
    GST_DEBUG("update done");
    if (m_doesKeyStoreNeedMerging) {
        m_doesKeyStoreNeedMerging = false;
        if (auto instance = cdmInstanceThunder())
            instance->mergeKeysFrom(m_keyStore);
    }

    if (m_sessionChangedCallbacks.isEmpty() && m_client) {
        m_client->updateKeyStatuses(m_keyStore.convertToJSKeyStatusVector());
        return;
    }

    for (auto& sessionChangedCallback : m_sessionChangedCallbacks)
        sessionChangedCallback(true, nullptr);
    m_sessionChangedCallbacks.clear();
}

void CDMInstanceSessionThunder::errorCallback(RefPtr<SharedBuffer>&& message)
{
    GST_ERROR("CDM error");
    auto data = message->extractData();
    GST_MEMDUMP("error dump", data.span().data(), data.size());
    for (const auto& challengeCallback : m_challengeCallbacks)
        challengeCallback();
    m_challengeCallbacks.clear();

    for (auto& sessionChangedCallback : m_sessionChangedCallbacks)
        sessionChangedCallback(false, message.copyRef());
    m_sessionChangedCallbacks.clear();
}

void CDMInstanceSessionThunder::requestLicense(LicenseType licenseType, KeyGroupingStrategy, StringImpl* initDataType, Ref<SharedBuffer>&& initDataSharedBuffer,
    LicenseCallback&& callback)
{
    ASSERT(isMainThread());

    // FIXME: UUID or system ID?
    auto instance = cdmInstanceThunder();
    if (!instance) {
        GST_WARNING("no instance, bailing out");
        callback(WTF::move(initDataSharedBuffer), { }, false, Failed);
        return;
    }
    m_initData = InitData(instance->keySystem(), WTF::move(initDataSharedBuffer));

    GST_TRACE("Going to request a new session id, init data size %zu", m_initData.payload()->size());
    auto payloadData = m_initData.payload()->extractData();
    GST_MEMDUMP("init data", payloadData.span().data(), payloadData.size());

    OpenCDMSession* session = nullptr;
    opencdm_construct_session(&instance->thunderSystem(), thunderLicenseType(licenseType), makeUTF8CString(initDataType).legacyCStringPointer(),
        payloadData.span().data(), payloadData.size(), nullptr, 0, &m_thunderSessionCallbacks, this, &session);
    if (!session) {
        GST_ERROR("Could not create session");
        RefPtr<SharedBuffer> initData = m_initData.payload();
        callback(initData.releaseNonNull(), { }, false, Failed);
        return;
    }
    m_session = adoptInBoxPtr(session);
    m_sessionID = StringImpl::fromUTF8(opencdm_session_id(m_session->get()));

    auto generateChallenge = [this, callback = WTF::move(callback)]() mutable {
        ASSERT(isMainThread());
        RefPtr<SharedBuffer> initData = m_initData.payload();
        if (isEmpty(m_sessionID)) {
            GST_ERROR("could not create session id");
            callback(initData.releaseNonNull(), { }, false, Failed);
            return;
        }

        if (!isValid()) {
            GST_WARNING("created invalid session %s", makeUTF8CString(m_sessionID));
            callback(initData.releaseNonNull(), m_sessionID, false, Failed);
            return;
        }

        GST_DEBUG("created valid session %s", makeUTF8CString(m_sessionID));
        callback(m_message.copyRef().releaseNonNull(), m_sessionID, m_needsIndividualization, Succeeded);
    };

    if (isEmpty(m_sessionID) || isValid())
        generateChallenge();
    else
        m_challengeCallbacks.append(WTF::move(generateChallenge));
}

void CDMInstanceSessionThunder::sessionChanged(SessionChangedResult result)
{
    for (auto& sessionChangedCallback : m_sessionChangedCallbacks)
        sessionChangedCallback(result == SessionChangedResult::Success, nullptr);
    m_sessionChangedCallbacks.clear();
}

void CDMInstanceSessionThunder::updateLicense(StringImpl* sessionID, LicenseType, Ref<SharedBuffer>&& response, LicenseUpdateCallback&& callback)
{
    ASSERT_UNUSED(sessionID, equal(sessionID, m_sessionID));

    GST_TRACE("Updating session %s", makeUTF8CString(sessionID));

    m_sessionChangedCallbacks.append([this, callback = WTF::move(callback)](bool success, RefPtr<SharedBuffer>&& responseMessage) mutable {
        ASSERT(isMainThread());
        if (success) {
            if (!responseMessage) {
                GST_DEBUG("Empty response message");
                std::optional<KeyStatusVector> keyStatus;
                // If the keystore is empty, generating an empty status vector would trigger a new
                // keystatuses event potentially overriding the previous one.
                if (!m_keyStore.isEmpty())
                    keyStatus = m_keyStore.convertToJSKeyStatusVector();
                callback(false, WTF::move(keyStatus), std::nullopt, std::nullopt, SuccessValue::Succeeded);
            } else {
                // FIXME: Using JSON response messages is much cleaner than using string prefixes, I believe there
                // will even be other parts of the spec where not having structured data will be bad.
                ParsedResponseMessage parsedResponseMessage(responseMessage);
                ASSERT(parsedResponseMessage);
                if (parsedResponseMessage.hasPayload()) {
                    Ref<SharedBuffer> message = WTF::move(parsedResponseMessage.payload());
                    GST_DEBUG("got message of size %zu", message->size());
#ifndef GST_DISABLE_GST_DEBUG
                    auto data = message->copyData();
                    GST_MEMDUMP("message", data.span().data(), data.size());
#endif
                    callback(false, std::nullopt, std::nullopt,
                        std::make_pair(parsedResponseMessage.typeOr(MediaKeyMessageType::LicenseRequest),
                            WTF::move(message)), SuccessValue::Succeeded);
                } else {
                    GST_ERROR("message of size %zu incorrectly formatted", responseMessage ? responseMessage->size() : 0);
                    callback(false, std::nullopt, std::nullopt, std::nullopt, SuccessValue::Failed);
                }
            }
        } else {
            GST_ERROR("update license reported error state");
            callback(false, std::nullopt, std::nullopt, std::nullopt, SuccessValue::Failed);
        }
    });
    auto responseData = response->extractData();
    if (!m_session || isEmpty(m_sessionID) || opencdm_session_update(m_session->get(), responseData.span().data(), responseData.size()))
        sessionChanged(SessionChangedResult::Failure);
}

void CDMInstanceSessionThunder::loadSession(LicenseType licenseType, StringImpl* sessionID, StringImpl* /* origin */, LoadSessionCallback&& callback)
{
    ASSERT(isMainThread());

    // MediaKeySession::load() is guaranteeing this (so we don't have to double-check):
    // - MediaKeySession is not uninitialized (is initialized) and is not closed.
    // - sessionID is sanitized.
    // - LicenseType sessionType is not temporary (it's either PersistentUsageRecord or PersistentLicense).

    auto instance = cdmInstanceThunder();
    ASSERT(instance);

    GST_TRACE("Going to load session for session id %s", makeUTF8CString(sessionID));

    OpenCDMSession* session = nullptr;
    auto sessionIDUtf8 = makeUTF8CString(sessionID);

    // The convention agreed with the OpenCDM team is that, when constructing a (persistent) session that is
    // going to be loaded, we will (ab)use the CDMData parameter (an CDMDataLength) to supply the sessionID.
    OpenCDMError result = opencdm_construct_session(&instance->thunderSystem(), thunderLicenseType(licenseType), "",
        nullptr, 0, reinterpret_cast<const uint8_t*>(sessionIDUtf8.span().data()), sessionIDUtf8.length(), &m_thunderSessionCallbacks, this, &session);

    if (!session) {
        SessionLoadFailure failureReason { SessionLoadFailure::Other };
        switch (result) {
        case ERROR_NONE:
            failureReason = SessionLoadFailure::None;
            break;
        case ERROR_KEYSYSTEM_NOT_SUPPORTED:
        case ERROR_OUT_OF_MEMORY:
        // FIXME: Other cases not yet included in the current version of open_cdm.h
        // case ERROR_BUSY_CANNOT_INITIALIZE:
        // case ERROR_BUFFER_TOO_SMALL:
            failureReason = SessionLoadFailure::QuotaExceeded;
            break;
        case ERROR_INVALID_SESSION:
            failureReason = SessionLoadFailure::NoSessionData;
            break;
        default:
            break;
        }

        GST_ERROR("Could not create session. OpenCDMError: %" PRIu32, static_cast<uint32_t>(result));

        callback(std::nullopt, std::nullopt, std::nullopt, SuccessValue::Failed, failureReason);
        return;
    }

    m_session = adoptInBoxPtr(session);
    m_sessionID = StringImpl::fromUTF8(opencdm_session_id(m_session->get()));

    GST_TRACE("Session created with id %s", makeUTF8CString(m_sessionID));

    ASSERT(equal(sessionID, m_sessionID));

    // FIXME: Is this callback for the response actually needed, since we're not doing generateRequest()?
    m_sessionChangedCallbacks.append([this, callback = WTF::move(callback)](bool success, RefPtr<SharedBuffer>&& responseMessage) mutable {
        ASSERT(isMainThread());
        if (success) {
            if (!responseMessage)
                callback(m_keyStore.convertToJSKeyStatusVector(), std::nullopt, std::nullopt, SuccessValue::Succeeded, SessionLoadFailure::None);
            else {
                // FIXME: Using JSON response messages is much cleaner than using string prefixes, I believe there
                // will even be other parts of the spec where not having structured data will be bad.
                ParsedResponseMessage parsedResponseMessage(responseMessage);
                ASSERT(parsedResponseMessage);
                if (parsedResponseMessage.hasPayload()) {
                    Ref<SharedBuffer> message = WTF::move(parsedResponseMessage.payload());
                    GST_DEBUG("got message of size %zu", message->size());
#ifndef GST_DISABLE_GST_DEBUG
                    auto data = message->copyData();
                    GST_MEMDUMP("message", data.span().data(), data.size());
#endif
                    callback(std::nullopt, std::nullopt, std::make_pair(parsedResponseMessage.typeOr(MediaKeyMessageType::LicenseRequest),
                        WTF::move(message)), SuccessValue::Succeeded, SessionLoadFailure::None);
                } else {
                    GST_ERROR("message of size %zu incorrectly formatted", responseMessage ? responseMessage->size() : 0);
                    callback(std::nullopt, std::nullopt, std::nullopt, SuccessValue::Failed, SessionLoadFailure::Other);
                }
            }
        } else {
            GST_ERROR("session %s not loaded", makeUTF8CString(m_sessionID));
            if (!responseMessage || responseMessage->isEmpty())
                callback(std::nullopt, std::nullopt, std::nullopt, SuccessValue::Failed, sessionLoadFailureFromThunder({ }));
            else {
                auto responseData = responseMessage->extractData();
                auto response = StringImpl::create(byteCast<char8_t>(responseData.span()));
                GST_DEBUG("Error message: %s", makeUTF8CString(response));
                callback(std::nullopt, std::nullopt, std::nullopt, SuccessValue::Failed, sessionLoadFailureFromThunder(response));
            }
        }
    });

    result = OpenCDMError::ERROR_NONE;
    if (!m_session || isEmpty(m_sessionID) || (result = opencdm_session_load(m_session->get()))) {
        GST_DEBUG("loading failed for session %s (%p). OpenCDMError: %" PRIu32,
            makeUTF8CString(m_sessionID), m_session.get(), static_cast<uint32_t>(result));
        sessionChanged(SessionChangedResult::Failure);
        return;
    }

    GST_TRACE("session %s loaded. OpenCDMError: %" PRIu32, makeUTF8CString(m_sessionID), static_cast<uint32_t>(result));
}

void CDMInstanceSessionThunder::closeSession(StringImpl* sessionID, CloseSessionCallback&& callback)
{
    ASSERT_UNUSED(sessionID, equal(m_sessionID, sessionID));

    if (m_session && !isEmpty(m_sessionID)) {
        opencdm_session_close(m_session->get());
        m_session = BoxPtr<OpenCDMSession>();
        auto instance = cdmInstanceThunder();
        if (instance)
            instance->unrefAllKeysFrom(m_keyStore);
        m_keyStore.clear();
    }

    callback();
}

void CDMInstanceSessionThunder::removeSessionData(StringImpl* sessionID, LicenseType, RemoveSessionDataCallback&& callback)
{
    ASSERT_UNUSED(sessionID, equal(m_sessionID, sessionID));

    m_sessionChangedCallbacks.append([this, callback = WTF::move(callback)](bool success, RefPtr<SharedBuffer>&& buffer) mutable {
        ASSERT(isMainThread());
        if (success) {
            if (!buffer)
                callback(m_keyStore.allKeysAs(MediaKeyStatus::Released), nullptr, SuccessValue::Succeeded);
            else {
                ParsedResponseMessage parsedResponseMessage(buffer);
                ASSERT(parsedResponseMessage);
                if (parsedResponseMessage.hasPayload()) {
                    Ref<SharedBuffer> message = WTF::move(parsedResponseMessage.payload());
                    GST_DEBUG("session %s removed, message length %zu", makeUTF8CString(m_sessionID), message->size());
                    callback(m_keyStore.allKeysAs(MediaKeyStatus::Released), WTF::move(message), SuccessValue::Succeeded);
                } else {
                    GST_WARNING("message of size %zu incorrectly formatted as session %s removal answer", buffer ? buffer->size() : 0,
                        makeUTF8CString(m_sessionID));
                    callback(m_keyStore.allKeysAs(MediaKeyStatus::InternalError), nullptr, SuccessValue::Failed);
                }
            }
        } else {
            GST_WARNING("could not remove session %s", makeUTF8CString(m_sessionID));
            callback(m_keyStore.allKeysAs(MediaKeyStatus::InternalError), nullptr, SuccessValue::Failed);
        }
    });
    if (!m_session || isEmpty(m_sessionID) || opencdm_session_remove(m_session->get()))
        sessionChanged(SessionChangedResult::Failure);
    else
        sessionChanged(SessionChangedResult::Success);
    m_session = BoxPtr<OpenCDMSession>();
    auto instance = cdmInstanceThunder();
    if (instance)
        instance->unrefAllKeysFrom(m_keyStore);
    m_keyStore.clear();
}

void CDMInstanceSessionThunder::storeRecordOfKeyUsage(StringImpl*)
{
    notImplemented();
}

CDMInstanceThunder* CDMInstanceSessionThunder::cdmInstanceThunder() const
{
    auto proxy = cdmInstanceProxy();
    return static_cast<CDMInstanceThunder*>(proxy.get());
}

#undef GST_CAT_DEFAULT

} // namespace WebCore

#endif // ENABLE(ENCRYPTED_MEDIA) && ENABLE(THUNDER)
