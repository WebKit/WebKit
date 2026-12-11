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
#include "VirtualCtapAuthenticator.h"

#if ENABLE(WEB_AUTHN)

#include "VirtualAuthenticatorUtils.h"
#include <WebCore/CBORReader.h>
#include <WebCore/CBORWriter.h>
#include <WebCore/WebAuthenticationConstants.h>
#include <WebCore/WebAuthenticationUtils.h>
#include <wtf/Borrow.h>
#include <wtf/TZoneMallocInlines.h>

namespace WebKit {
using namespace cbor;
using namespace fido;
using namespace WebCore;

WTF_MAKE_TZONE_ALLOCATED_IMPL(VirtualCtapAuthenticator);

static Vector<uint8_t> responseWithCode(CtapDeviceResponseCode code)
{
    return { static_cast<uint8_t>(code) };
}

static Vector<uint8_t> successResponse(CBORValue::MapValue&& responseMap)
{
    auto payload = CBORWriter::write(CBORValue(WTF::move(responseMap)));
    if (!payload)
        return responseWithCode(CtapDeviceResponseCode::kCtap2ErrOther);

    Vector<uint8_t> response(ReserveCapacityTag { }, payload->size() + 1);
    response.append(static_cast<uint8_t>(CtapDeviceResponseCode::kSuccess));
    response.appendVector(*payload);
    return response;
}

Ref<VirtualCtapAuthenticator> VirtualCtapAuthenticator::create(const VirtualAuthenticatorConfiguration& configuration)
{
    return adoptRef(*new VirtualCtapAuthenticator(configuration));
}

VirtualCtapAuthenticator::VirtualCtapAuthenticator(const VirtualAuthenticatorConfiguration& configuration)
    : m_configuration(configuration)
{
}

Vector<uint8_t> VirtualCtapAuthenticator::handleRequest(std::span<const uint8_t> request)
{
    ASSERT(request.size());
    auto cmd = static_cast<CtapRequestCommand>(request[0]);
    auto requestMap = CBORReader::read(request.subspan(1));
    ASSERT(requestMap);
    switch (cmd) {
    case CtapRequestCommand::kAuthenticatorMakeCredential:
        return makeCredential(requestMap->getMap());
    case CtapRequestCommand::kAuthenticatorGetAssertion:
        return getAssertion(requestMap->getMap());
    default:
        return responseWithCode(CtapDeviceResponseCode::kCtap1ErrInvalidCommand);
    }
}

Vector<uint8_t> VirtualCtapAuthenticator::makeCredential(const CBORValue::MapValue& requestMap)
{
    VirtualCredential credential;
    auto it = requestMap.find(CBORValue(kCtapMakeCredentialRequestOptionsKey)); // Find options.
    if (it != requestMap.end()) {
        auto& optionMap = it->second.getMap();

        auto itr = optionMap.find(CBORValue(kResidentKeyMapKey));
        if (itr != optionMap.end()) {
            auto requireResidentKey = itr->second.getBool();
            // https://fidoalliance.org/specs/fido-v2.1-rd-20210309/fido-client-to-authenticator-protocol-v2.1-rd-20210309.html#op-makecred-step-options
            if (requireResidentKey && !m_configuration.hasResidentKey)
                return responseWithCode(CtapDeviceResponseCode::kCtap2ErrUnsupportedOption);
            if (requireResidentKey)
                credential.isResidentCredential = true;
        }

        itr = optionMap.find(CBORValue(kUserVerificationMapKey));
        if (itr != optionMap.end()) {
            auto requireUserVerification = itr->second.getBool();
            if (requireUserVerification && !m_configuration.hasUserVerification)
                return responseWithCode(CtapDeviceResponseCode::kCtap2ErrInvalidOption);
            if (requireUserVerification && !m_configuration.isUserVerified)
                return responseWithCode(CtapDeviceResponseCode::kCtap2ErrOperationDenied);
            credential.isVerificationRequired = requireUserVerification;
        }
    }
    it = requestMap.find(CBORValue(kCtapMakeCredentialRpKey));
    if (it == requestMap.end())
        return responseWithCode(CtapDeviceResponseCode::kCtap2ErrMissingParameter);
    auto& rpEntity = it->second.getMap();
    it = rpEntity.find(CBORValue(kEntityIdMapKey));
    if (it == rpEntity.end())
        return responseWithCode(CtapDeviceResponseCode::kCtap2ErrMissingParameter);
    credential.rpId = it->second.getString();
    auto privateKey = createPrivateKey();
    credential.privateKey = base64PrivateKey(privateKey);

    it = requestMap.find(CBORValue(kCtapMakeCredentialUserKey));
    if (it == requestMap.end())
        return responseWithCode(CtapDeviceResponseCode::kCtap2ErrMissingParameter);
    auto& userEntity = it->second.getMap();
    it = userEntity.find(CBORValue(kEntityIdMapKey));
    if (it == userEntity.end())
        return responseWithCode(CtapDeviceResponseCode::kCtap2ErrMissingParameter);
    credential.userHandle = it->second.getByteString();
    auto credentialIdAndCosePubKey = credentialIdAndCosePubKeyForPrivateKey(privateKey);
    credential.credentialId = credentialIdAndCosePubKey.first;
    m_credentials.append(credential);

    auto attestedCredentialData = buildAttestedCredentialData(Vector<uint8_t>(FillWith { }, aaguidLength, 0), credentialIdAndCosePubKey.first, credentialIdAndCosePubKey.second);

    auto authenticatorData = buildAuthData(credential.rpId, flagsForConfig(m_configuration), credential.signCount, attestedCredentialData);
    CBORValue::MapValue response;
    response[CBORValue(1)] = CBORValue("none");
    response[CBORValue(2)] = CBORValue(authenticatorData);
    auto attObj = buildAttestationMap(WTF::move(authenticatorData), String { emptyString() }, { }, AttestationConveyancePreference::None);
    response[CBORValue(3)] = CBORValue(attObj);
    return successResponse(WTF::move(response));
}

Vector<uint8_t> VirtualCtapAuthenticator::getAssertion(const CBORValue::MapValue& requestMap)
{
    auto it = requestMap.find(CBORValue(kCtapGetAssertionRpIdKey));
    if (it == requestMap.end())
        return responseWithCode(CtapDeviceResponseCode::kCtap2ErrMissingParameter);
    auto rpId = it->second.getString();
    (void)rpId;
    it = requestMap.find(CBORValue(kCtapGetAssertionClientDataHashKey));
    if (it == requestMap.end())
        return responseWithCode(CtapDeviceResponseCode::kCtap2ErrMissingParameter);
    auto clientDataHash = it->second.getByteString();
    (void)clientDataHash;
    Vector<Vector<uint8_t>> allowList;
    it = requestMap.find(CBORValue(kCtapGetAssertionAllowListKey));
    if (it != requestMap.end()) {
        const auto& cborAllowList = it->second.getArray();
        if (cborAllowList.isEmpty())
            return responseWithCode(CtapDeviceResponseCode::kCtap2ErrInvalidOption);

        for (const auto& cborCredential : borrow(cborAllowList)) {
            auto& credMap = cborCredential.getMap();
            auto itr = credMap.find(CBORValue(fido::kEntityIdMapKey));
            if (itr == credMap.end() || !itr->second.isByteString())
                return responseWithCode(CtapDeviceResponseCode::kCtap2ErrInvalidOption);
            allowList.append(itr->second.getByteString());
        }
    }

    it = requestMap.find(CBORValue(kCtapGetAssertionRequestOptionsKey));
    if (it != requestMap.end()) {
        auto& optionMap = it->second.getMap();

        auto itr = optionMap.find(CBORValue(kUserVerificationMapKey));
        if (itr != optionMap.end()) {
            auto requireUserVerification = itr->second.getBool();
            if (requireUserVerification && !m_configuration.hasUserVerification)
                return responseWithCode(CtapDeviceResponseCode::kCtap2ErrInvalidOption);
            if (requireUserVerification && !m_configuration.isUserVerified)
                return responseWithCode(CtapDeviceResponseCode::kCtap2ErrOperationDenied);
        }

        itr = optionMap.find(CBORValue(kUserPresenceMapKey));
        if (itr != optionMap.end()) {
            auto requireUserPresence = itr->second.getBool();
            if (requireUserPresence && !m_configuration.isUserConsenting)
                return responseWithCode(CtapDeviceResponseCode::kCtap2ErrOperationDenied);
        }
    }
    const Vector matchingCredentials = credentialsMatching(rpId, allowList);
    if (matchingCredentials.isEmpty())
        return responseWithCode(CtapDeviceResponseCode::kCtap2ErrNoCredentials);
    auto& credential = matchingCredentials[0];
    CBORValue::MapValue response;

    response[CBORValue(1)] = CBORValue(buildCredentialDescriptor(credential.credentialId));
    auto key = privateKeyFromBase64(credential.privateKey);
    auto credentialIdAndCosePubKey = credentialIdAndCosePubKeyForPrivateKey(key);
    auto attestedCredentialData = buildAttestedCredentialData(Vector<uint8_t>(FillWith { }, aaguidLength, 0), credentialIdAndCosePubKey.first, credentialIdAndCosePubKey.second);
    auto authData = buildAuthData(rpId, flagsForConfig(m_configuration), credential.signCount, attestedCredentialData);
    response[CBORValue(2)] = CBORValue(authData);
    response[CBORValue(3)] = CBORValue(signatureForPrivateKey(key, authData, clientDataHash));
    if (credential.userHandle)
        response[CBORValue(4)] = CBORValue(buildUserEntityMap(*credential.userHandle, emptyString(), emptyString()));
    response[CBORValue(5)] = CBORValue((int64_t)matchingCredentials.size());
    return successResponse(WTF::move(response));
}

Vector<VirtualCredential> VirtualCtapAuthenticator::credentialsMatching(const String& rpId, const Vector<Vector<uint8_t>>& credentialIds) const
{
    Vector<VirtualCredential> matching;
    for (auto& credential : borrow(m_credentials)) {
        if (credential.rpId != rpId)
            continue;
        if (credentialIds.isEmpty() ? credential.isResidentCredential : credentialIds.contains(credential.credentialId))
            matching.append(credential);
    }
    return matching;
}

} // namespace WebKit

#endif // ENABLE(WEB_AUTHN)
