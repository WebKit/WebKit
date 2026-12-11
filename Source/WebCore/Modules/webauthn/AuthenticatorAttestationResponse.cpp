/*
 * Copyright (C) 2019-2021 Apple Inc. All rights reserved.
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
#include "AuthenticatorAttestationResponse.h"

#if ENABLE(WEB_AUTHN)

#include "AuthenticatorResponseData.h"
#include "CBORReader.h"
#include "CryptoKeyEC.h"
#include "CryptoKeyOKP.h"
#include "CryptoKeyRSA.h"
#include "CryptoKeyRSAComponents.h"
#include "ExceptionOr.h"
#include "WebAuthenticationUtils.h"
#include <wtf/Borrow.h>
#include <wtf/text/Base64.h>

namespace WebCore {

static std::optional<cbor::CBORValue> coseKeyForAttestationObject(Ref<ArrayBuffer> attObj)
{
    auto decodedResponse = cbor::CBORReader::read(attObj->toVector());
    if (!decodedResponse || !decodedResponse->isMap()) {
        ASSERT_NOT_REACHED();
        return std::nullopt;
    }
    const auto& attObjMap = decodedResponse->getMap();
    auto it = attObjMap.find(cbor::CBORValue("authData"));
    if (it == attObjMap.end() || !it->second.isByteString()) {
        ASSERT_NOT_REACHED();
        return std::nullopt;
    }
    auto authData = it->second.getByteString();
    const size_t credentialIdLengthOffset = rpIdHashLength + flagsLength + signCounterLength + aaguidLength;
    if (authData.size() < credentialIdLengthOffset + credentialIdLengthLength)
        return std::nullopt;

    const size_t credentialIdLength = (static_cast<size_t>(authData[credentialIdLengthOffset]) << 8) | static_cast<size_t>(authData[credentialIdLengthOffset + 1]);
    const size_t cosePublicKeyOffset = credentialIdLengthOffset + credentialIdLengthLength + credentialIdLength;
    if (authData.size() <= cosePublicKeyOffset)
        return std::nullopt;

    const size_t cosePublicKeyLength = authData.size() - cosePublicKeyOffset;
    Vector<uint8_t> cosePublicKey(borrow(authData)->subspan(cosePublicKeyOffset, cosePublicKeyLength));
    return cbor::CBORReader::read(borrow(cosePublicKey)->span());
}

Ref<AuthenticatorAttestationResponse> AuthenticatorAttestationResponse::create(Ref<ArrayBuffer>&& rawId, Ref<ArrayBuffer>&& attestationObject, AuthenticatorAttachment attachment, Vector<AuthenticatorTransport>&& transports)
{
    return adoptRef(*new AuthenticatorAttestationResponse(WTF::move(rawId), WTF::move(attestationObject), attachment, WTF::move(transports)));
}

Ref<AuthenticatorAttestationResponse> AuthenticatorAttestationResponse::create(const Vector<uint8_t>& rawId, const Vector<uint8_t>& attestationObject, AuthenticatorAttachment attachment, Vector<AuthenticatorTransport>&& transports)
{
    return create(ArrayBuffer::create(borrow(rawId)->span()), ArrayBuffer::create(borrow(attestationObject)->span()), attachment, WTF::move(transports));
}

Ref<AuthenticatorAttestationResponse> AuthenticatorAttestationResponse::create(const Vector<uint8_t>& rawId, const Vector<uint8_t>& attestationObject, std::optional<AuthenticationExtensionsClientOutputs>&& extensions, AuthenticatorAttachment attachment, Vector<AuthenticatorTransport>&& transports)
{
    auto response = create(ArrayBuffer::create(borrow(rawId)->span()), ArrayBuffer::create(borrow(attestationObject)->span()), attachment, WTF::move(transports));
    if (extensions)
        response->setExtensions(WTF::move(*extensions));
    return response;
}

AuthenticatorAttestationResponse::AuthenticatorAttestationResponse(Ref<ArrayBuffer>&& rawId, Ref<ArrayBuffer>&& attestationObject, AuthenticatorAttachment attachment, Vector<AuthenticatorTransport>&& transports)
    : AuthenticatorResponse(WTF::move(rawId), attachment)
    , m_attestationObject(WTF::move(attestationObject))
    , m_transports(WTF::move(transports))
{
}

AuthenticatorResponseData AuthenticatorAttestationResponse::data() const
{
    auto data = AuthenticatorResponse::data();
    data.isAuthenticatorAttestationResponse = true;
    data.attestationObject = m_attestationObject.copyRef();
    data.transports = m_transports;
    return data;
}

RefPtr<ArrayBuffer> AuthenticatorAttestationResponse::getAuthenticatorData() const
{
    auto decodedResponse = cbor::CBORReader::read(m_attestationObject->toVector());
    if (!decodedResponse || !decodedResponse->isMap()) {
        ASSERT_NOT_REACHED();
        return nullptr;
    }
    const auto& attObjMap = decodedResponse->getMap();
    auto it = attObjMap.find(cbor::CBORValue("authData"));
    if (it == attObjMap.end() || !it->second.isByteString()) {
        ASSERT_NOT_REACHED();
        return nullptr;
    }
    auto authData = it->second.getByteString();
    return ArrayBuffer::tryCreate(borrow(authData)->span());
}

int64_t AuthenticatorAttestationResponse::getPublicKeyAlgorithm() const
{
    auto key = coseKeyForAttestationObject(m_attestationObject);
    if (!key || !key->isMap())
        return 0;
    auto& keyMap = key->getMap();

    auto it = keyMap.find(cbor::CBORValue(COSE::alg));
    if (it == keyMap.end() || !it->second.isInteger()) {
        ASSERT_NOT_REACHED();
        return 0;
    }
    return it->second.getInteger();
}

static const Vector<uint8_t>* byteStringParameter(const cbor::CBORValue::MapValue& keyMap, int64_t label)
{
    auto it = keyMap.find(cbor::CBORValue(label));
    if (it == keyMap.end() || !it->second.isByteString())
        return nullptr;
    return &it->second.getByteString();
}

static RefPtr<ArrayBuffer> arrayBufferFromSubjectPublicKeyInfo(ExceptionOr<Vector<uint8_t>>&& subjectPublicKeyInfo)
{
    if (subjectPublicKeyInfo.hasException())
        return nullptr;
    return ArrayBuffer::tryCreate(subjectPublicKeyInfo.returnValue().span());
}

// https://w3c.github.io/webauthn/#sctn-alg-identifier
static RefPtr<ArrayBuffer> ecSubjectPublicKeyInfo(int64_t keyType, std::optional<int64_t> curve, int64_t expectedCurve, ASCIILiteral curveName, const cbor::CBORValue::MapValue& keyMap)
{
    if (keyType != COSE::EC2 || curve != expectedCurve)
        return nullptr;
    auto* x = byteStringParameter(keyMap, COSE::x);
    auto* y = byteStringParameter(keyMap, COSE::y);
    if (!x || !y || x->size() != y->size())
        return nullptr;
    RefPtr ecKey = CryptoKeyEC::importRaw(CryptoAlgorithmIdentifier::ECDSA, curveName, encodeRawPublicKey(*x, *y), true, CryptoKeyUsageVerify);
    if (!ecKey)
        return nullptr;
    return arrayBufferFromSubjectPublicKeyInfo(ecKey->exportSpki());
}

static RefPtr<ArrayBuffer> ed25519SubjectPublicKeyInfo(int64_t keyType, std::optional<int64_t> curve, const cbor::CBORValue::MapValue& keyMap)
{
    if (keyType != COSE::OKP || curve != COSE::Ed25519Curve)
        return nullptr;
    auto* x = byteStringParameter(keyMap, COSE::x);
    if (!x)
        return nullptr;
    RefPtr okpKey = CryptoKeyOKP::importRaw(CryptoAlgorithmIdentifier::Ed25519, CryptoKeyOKP::NamedCurve::Ed25519, Vector<uint8_t> { *x }, true, CryptoKeyUsageVerify);
    if (!okpKey)
        return nullptr;
    return arrayBufferFromSubjectPublicKeyInfo(okpKey->exportSpki());
}

static RefPtr<ArrayBuffer> rsaSubjectPublicKeyInfo(int64_t keyType, const cbor::CBORValue::MapValue& keyMap)
{
    if (keyType != COSE::RSA)
        return nullptr;
    auto* modulus = byteStringParameter(keyMap, COSE::n);
    auto* exponent = byteStringParameter(keyMap, COSE::e);
    if (!modulus || !exponent)
        return nullptr;
    auto components = CryptoKeyRSAComponents::createPublic(*modulus, *exponent);
    RefPtr rsaKey = CryptoKeyRSA::create(CryptoAlgorithmIdentifier::RSASSA_PKCS1_v1_5, CryptoAlgorithmIdentifier::SHA_256, true, *components, true, CryptoKeyUsageVerify);
    if (!rsaKey)
        return nullptr;
    return arrayBufferFromSubjectPublicKeyInfo(rsaKey->exportSpki());
}

// https://www.rfc-editor.org/rfc/rfc9881
static RefPtr<ArrayBuffer> mlDSASubjectPublicKeyInfo(uint8_t objectIdentifierLastArc, size_t publicKeyLength, const cbor::CBORValue::MapValue& keyMap)
{
    auto* publicKeyParameter = byteStringParameter(keyMap, COSE::pub);
    if (!publicKeyParameter || publicKeyParameter->size() != publicKeyLength)
        return nullptr;
    const auto& publicKey = *publicKeyParameter;

    // 2.16.840.1.101.3.4.3.{17, 18, 19}
    const std::array<uint8_t, 13> algorithmIdentifier { 0x30, 0x0b, 0x06, 0x09, 0x60, 0x86, 0x48, 0x01, 0x65, 0x03, 0x04, 0x03, objectIdentifierLastArc };
    // Every ML-DSA public key needs a two-byte DER length.
    auto appendLength = [](Vector<uint8_t>& encoded, size_t length) {
        ASSERT(length > 0xff && length <= 0xffff);
        encoded.append(0x82);
        encoded.append(static_cast<uint8_t>(length >> 8));
        encoded.append(static_cast<uint8_t>(length));
    };

    size_t bitStringLength = publicKey.size() + 1;
    size_t sequenceLength = algorithmIdentifier.size() + 4 + bitStringLength;
    Vector<uint8_t> subjectPublicKeyInfo;
    subjectPublicKeyInfo.reserveInitialCapacity(4 + sequenceLength);
    subjectPublicKeyInfo.append(0x30);
    appendLength(subjectPublicKeyInfo, sequenceLength);
    subjectPublicKeyInfo.append(std::span { algorithmIdentifier });
    subjectPublicKeyInfo.append(0x03);
    appendLength(subjectPublicKeyInfo, bitStringLength);
    subjectPublicKeyInfo.append(0x00);
    subjectPublicKeyInfo.appendVector(publicKey);
    return ArrayBuffer::tryCreate(borrow(subjectPublicKeyInfo)->span());
}

RefPtr<ArrayBuffer> AuthenticatorAttestationResponse::getPublicKey() const
{
    auto key = coseKeyForAttestationObject(m_attestationObject);
    if (!key || !key->isMap())
        return nullptr;
    auto& keyMap = key->getMap();

    auto it = keyMap.find(cbor::CBORValue(COSE::alg));
    if (it == keyMap.end() || !it->second.isInteger()) {
        ASSERT_NOT_REACHED();
        return nullptr;
    }
    auto algorithm = it->second.getInteger();

    it = keyMap.find(cbor::CBORValue(COSE::kty));
    if (it == keyMap.end() || !it->second.isInteger()) {
        ASSERT_NOT_REACHED();
        return nullptr;
    }
    auto keyType = it->second.getInteger();

    std::optional<int64_t> curve;
    it = keyMap.find(cbor::CBORValue(COSE::crv));
    if (it != keyMap.end() && it->second.isInteger())
        curve = it->second.getInteger();

    switch (algorithm) {
    case COSE::ES256:
    case COSE::ESP256:
        return ecSubjectPublicKeyInfo(keyType, curve, COSE::P_256, "P-256"_s, keyMap);
    case COSE::ES384:
    case COSE::ESP384:
        return ecSubjectPublicKeyInfo(keyType, curve, COSE::P384, "P-384"_s, keyMap);
    case COSE::ES512:
    case COSE::ESP512:
        return ecSubjectPublicKeyInfo(keyType, curve, COSE::P521, "P-521"_s, keyMap);
    case COSE::EdDSA:
    case COSE::Ed25519:
        return ed25519SubjectPublicKeyInfo(keyType, curve, keyMap);
    case COSE::RS256:
    case COSE::RS384:
    case COSE::RS512:
    case COSE::PS256:
    case COSE::PS384:
    case COSE::PS512:
    case COSE::RS1:
        return rsaSubjectPublicKeyInfo(keyType, keyMap);
    case COSE::MLDSA44:
        if (keyType != COSE::AKP)
            return nullptr;
        return mlDSASubjectPublicKeyInfo(0x11, 1312, keyMap);
    case COSE::MLDSA65:
        if (keyType != COSE::AKP)
            return nullptr;
        return mlDSASubjectPublicKeyInfo(0x12, 1952, keyMap);
    case COSE::MLDSA87:
        if (keyType != COSE::AKP)
            return nullptr;
        return mlDSASubjectPublicKeyInfo(0x13, 2592, keyMap);
    default:
        break;
    }

    return nullptr;
}

RegistrationResponseJSON::AuthenticatorAttestationResponseJSON AuthenticatorAttestationResponse::toJSON()
{
    Vector<String> transports;
    for (auto transport : getTransports())
        transports.append(toString(transport));
    RegistrationResponseJSON::AuthenticatorAttestationResponseJSON value;
    if (RefPtr clientData = clientDataJSON())
        value.clientDataJSON = base64URLEncodeToString(clientData->span());
    value.transports = transports;
    if (auto authData = getAuthenticatorData())
        value.authenticatorData = base64URLEncodeToString(authData->span());
    if (auto publicKey = getPublicKey())
        value.publicKey = base64URLEncodeToString(publicKey->span());
    value.attestationObject = base64URLEncodeToString(attestationObject().span());
    value.publicKeyAlgorithm = getPublicKeyAlgorithm();

    return value;
}

} // namespace WebCore

#endif // ENABLE(WEB_AUTHN)
