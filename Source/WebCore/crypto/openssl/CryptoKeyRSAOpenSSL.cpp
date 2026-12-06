/*
 * Copyright (C) 2021 Sony Interactive Entertainment Inc.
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
#include "CryptoKeyRSA.h"

#include "CryptoAlgorithmRegistry.h"
#include "CryptoKeyPair.h"
#include "CryptoKeyRSAComponents.h"
#include "ExceptionOr.h"
#include "OpenSSLUtilities.h"
#include <JavaScriptCore/TypedArrayInlines.h>
#include <openssl/evp.h>
#include <openssl/x509.h>

#if OPENSSL_VERSION_NUMBER >= 0x30000000L
#include <openssl/core_names.h>
#endif

namespace WebCore {

#if OPENSSL_VERSION_NUMBER >= 0x30000000L
static BIGNUMPtr getBigNumberParameter(EVP_PKEY* pkey, const char* name)
{
    BIGNUM* value = nullptr;
    if (EVP_PKEY_get_bn_param(pkey, name, &value) != 1)
        return nullptr;

    return BIGNUMPtr(value);
}
#endif

static size_t getRSAModulusLength(EVP_PKEY* pkey)
{
    return EVP_PKEY_size(pkey) * 8;
}

RefPtr<CryptoKeyRSA> CryptoKeyRSA::create(CryptoAlgorithmIdentifier identifier, CryptoAlgorithmIdentifier hash, bool hasHash, const CryptoKeyRSAComponents& keyData, bool extractable, CryptoKeyUsageBitmap usages)
{
    CryptoKeyType keyType;
    switch (keyData.type()) {
    case CryptoKeyRSAComponents::Type::Public:
        keyType = CryptoKeyType::Public;
        break;
    case CryptoKeyRSAComponents::Type::Private:
        keyType = CryptoKeyType::Private;
        break;
    default:
        return nullptr;
    }

    // When creating a private key, we require the p and q prime information.
    if (keyType == CryptoKeyType::Private && !keyData.hasAdditionalPrivateKeyParameters())
        return nullptr;

    // But we don't currently support creating keys with any additional prime information.
    if (!keyData.otherPrimeInfos().isEmpty())
        return nullptr;

    // For both public and private keys, we need the public modulus and exponent.
    if (keyData.modulus().isEmpty() || keyData.exponent().isEmpty())
        return nullptr;

    // For private keys, we require the private exponent, as well as p and q prime information.
    if (keyType == CryptoKeyType::Private) {
        if (keyData.privateExponent().isEmpty() || keyData.firstPrimeInfo().primeFactor.isEmpty() || keyData.secondPrimeInfo().primeFactor.isEmpty())
            return nullptr;
    }

    // RSA_set0_key() and EVP_PKEY_set1_RSA() are deprecated only in OpenSSL 3. Other libraries keep using them.
#if OPENSSL_VERSION_NUMBER >= 0x30000000L
    OsslParamBldPtr builder(OSSL_PARAM_BLD_new());
    if (!builder)
        return nullptr;

    // OSSL_PARAM_BLD_push_BN() keeps a reference to the BIGNUM until OSSL_PARAM_BLD_to_param().
    // Secure BIGNUMs make OSSL_PARAM_free() clear the copied key components.
    Vector<BIGNUMPtr> values;
    auto pushParameter = [&](const char* name, const Vector<uint8_t>& bytes) {
        if (bytes.isEmpty())
            return false;
        BIGNUMPtr value(BN_secure_new());
        if (!value || !BN_bin2bn(bytes.span().data(), bytes.size(), value.get()) || OSSL_PARAM_BLD_push_BN(builder.get(), name, value.get()) != 1)
            return false;
        values.append(WTF::move(value));
        return true;
    };

    if (!pushParameter(OSSL_PKEY_PARAM_RSA_N, keyData.modulus()) || !pushParameter(OSSL_PKEY_PARAM_RSA_E, keyData.exponent()))
        return nullptr;

    if (keyType == CryptoKeyType::Private) {
        if (!pushParameter(OSSL_PKEY_PARAM_RSA_D, keyData.privateExponent())
            || !pushParameter(OSSL_PKEY_PARAM_RSA_FACTOR1, keyData.firstPrimeInfo().primeFactor)
            || !pushParameter(OSSL_PKEY_PARAM_RSA_FACTOR2, keyData.secondPrimeInfo().primeFactor)
            || !pushParameter(OSSL_PKEY_PARAM_RSA_EXPONENT1, keyData.firstPrimeInfo().factorCRTExponent)
            || !pushParameter(OSSL_PKEY_PARAM_RSA_EXPONENT2, keyData.secondPrimeInfo().factorCRTExponent)
            || !pushParameter(OSSL_PKEY_PARAM_RSA_COEFFICIENT1, keyData.secondPrimeInfo().factorCRTCoefficient))
            return nullptr;
    }

    OsslParamPtr params(OSSL_PARAM_BLD_to_param(builder.get()));
    if (!params)
        return nullptr;

    EvpPKeyCtxPtr context(EVP_PKEY_CTX_new_id(EVP_PKEY_RSA, nullptr));
    if (!context || EVP_PKEY_fromdata_init(context.get()) <= 0)
        return nullptr;

    EVP_PKEY* pkeyPointer = nullptr;
    if (EVP_PKEY_fromdata(context.get(), &pkeyPointer, keyType == CryptoKeyType::Private ? EVP_PKEY_KEYPAIR : EVP_PKEY_PUBLIC_KEY, params.get()) <= 0)
        return nullptr;
    EvpPKeyPtr pkey(pkeyPointer);
#else
    auto rsa = RSAPtr(RSA_new());
    if (!rsa)
        return nullptr;

    auto n = convertToBigNumber(keyData.modulus());
    auto e = convertToBigNumber(keyData.exponent());
    if (!n || !e)
        return nullptr;

    // Calling with d null is fine as long as n and e are not null
    if (!RSA_set0_key(rsa.get(), n.get(), e.get(), nullptr))
        return nullptr;

    // Ownership transferred to OpenSSL
    n.release();
    e.release();

    if (keyType == CryptoKeyType::Private) {
        auto d = convertToBigNumber(keyData.privateExponent());
        if (!d)
            return nullptr;

        // Calling with n and e null is fine as long as they were set prior
        if (!RSA_set0_key(rsa.get(), nullptr, nullptr, d.get()))
            return nullptr;

        // Ownership transferred to OpenSSL
        d.release();

        auto p = convertToBigNumber(keyData.firstPrimeInfo().primeFactor);
        auto q = convertToBigNumber(keyData.secondPrimeInfo().primeFactor);
        if (!p || !q)
            return nullptr;

        if (!RSA_set0_factors(rsa.get(), p.get(), q.get()))
            return nullptr;

        // Ownership transferred to OpenSSL
        p.release();
        q.release();

        // We set dmp1, dmpq1, and iqmp member of the RSA struct if the keyData has corresponding data.

        // dmp1 -- d mod (p - 1)
        auto dmp1 = (!keyData.firstPrimeInfo().factorCRTExponent.isEmpty()) ? convertToBigNumber(keyData.firstPrimeInfo().factorCRTExponent) : nullptr;
        // dmq1 -- d mod (q - 1)
        auto dmq1 = (!keyData.secondPrimeInfo().factorCRTExponent.isEmpty()) ? convertToBigNumber(keyData.secondPrimeInfo().factorCRTExponent) : nullptr;
        // iqmp -- q^(-1) mod p
        auto iqmp = (!keyData.secondPrimeInfo().factorCRTCoefficient.isEmpty()) ? convertToBigNumber(keyData.secondPrimeInfo().factorCRTCoefficient) : nullptr;

        if (!RSA_set0_crt_params(rsa.get(), dmp1.get(), dmq1.get(), iqmp.get()))
            return nullptr;

        // Ownership transferred to OpenSSL
        dmp1.release();
        dmq1.release();
        iqmp.release();
    }

    auto pkey = EvpPKeyPtr(EVP_PKEY_new());
    if (!pkey)
        return nullptr;

    if (EVP_PKEY_set1_RSA(pkey.get(), rsa.get()) != 1)
        return nullptr;
#endif

    return adoptRef(new CryptoKeyRSA(identifier, hash, hasHash, keyType, WTF::move(pkey), extractable, usages));
}

CryptoKeyRSA::CryptoKeyRSA(CryptoAlgorithmIdentifier identifier, CryptoAlgorithmIdentifier hash, bool hasHash, CryptoKeyType type, PlatformRSAKeyContainer&& platformKey, bool extractable, CryptoKeyUsageBitmap usages)
    : CryptoKey(identifier, type, extractable, usages)
    , m_platformKey(WTF::move(platformKey))
    , m_restrictedToSpecificHash(hasHash)
    , m_hash(hash)
{
}

bool CryptoKeyRSA::isRestrictedToHash(CryptoAlgorithmIdentifier& identifier) const
{
    if (!m_restrictedToSpecificHash)
        return false;

    identifier = m_hash;
    return true;
}

size_t CryptoKeyRSA::keySizeInBits() const
{
    return getRSAModulusLength(m_platformKey.get());
}

// Convert the exponent vector to a 32-bit value, if possible.
static std::optional<uint32_t> exponentVectorToUInt32(const Vector<uint8_t>& exponent)
{
    if (exponent.size() > 4) {
        if (std::ranges::any_of(exponent.span().first(exponent.size() - 4), [](uint8_t element) { return !!element; }))
            return std::nullopt;
    }

    uint32_t result = 0;
    for (size_t size = exponent.size(), i = std::min<size_t>(4, size); i > 0; --i) {
        result <<= 8;
        result += exponent[size - i];
    }

    return result;
}

void CryptoKeyRSA::generatePair(CryptoAlgorithmIdentifier algorithm, CryptoAlgorithmIdentifier hash, bool hasHash, unsigned modulusLength, const Vector<uint8_t>& publicExponent, bool extractable, CryptoKeyUsageBitmap usages, KeyPairCallback&& callback, VoidCallback&& failureCallback, ScriptExecutionContext*)
{
    // OpenSSL doesn't report an error if the exponent is smaller than three or even.
    auto e = exponentVectorToUInt32(publicExponent);
    if (!e || *e < 3 || !(*e & 0x1)) {
        failureCallback();
        return;
    }

    auto exponent = convertToBigNumber(publicExponent);

    // RSA_generate_key_ex(), RSAPublicKey_dup() and EVP_PKEY_set1_RSA() are deprecated only in OpenSSL 3. Other libraries keep using them.
#if OPENSSL_VERSION_NUMBER >= 0x30000000L
    EvpPKeyCtxPtr context(EVP_PKEY_CTX_new_id(EVP_PKEY_RSA, nullptr));
    if (!exponent || !context || EVP_PKEY_keygen_init(context.get()) <= 0
        || EVP_PKEY_CTX_set_rsa_keygen_bits(context.get(), modulusLength) <= 0
        || EVP_PKEY_CTX_set1_rsa_keygen_pubexp(context.get(), exponent.get()) <= 0) {
        failureCallback();
        return;
    }

    EVP_PKEY* pkeyPointer = nullptr;
    if (EVP_PKEY_keygen(context.get(), &pkeyPointer) <= 0 || !pkeyPointer) {
        failureCallback();
        return;
    }
    EvpPKeyPtr privatePKey(pkeyPointer);

    // Encoding the public key and decoding it again gives a key without the private components.
    int length = i2d_PUBKEY(privatePKey.get(), nullptr);
    if (length <= 0) {
        failureCallback();
        return;
    }

    Vector<uint8_t> publicKeyData(length);
    uint8_t* writePointer = publicKeyData.mutableSpan().data();
    if (i2d_PUBKEY(privatePKey.get(), &writePointer) != length) {
        failureCallback();
        return;
    }

    const uint8_t* readPointer = publicKeyData.span().data();
    EvpPKeyPtr publicPKey(d2i_PUBKEY(nullptr, &readPointer, length));
    if (!publicPKey) {
        failureCallback();
        return;
    }
#else
    auto privateRSA = RSAPtr(RSA_new());
    if (!exponent || RSA_generate_key_ex(privateRSA.get(), modulusLength, exponent.get(), nullptr) <= 0) {
        failureCallback();
        return;
    }

    auto publicRSA = RSAPtr(RSAPublicKey_dup(privateRSA.get()));
    if (!publicRSA) {
        failureCallback();
        return;
    }

    auto privatePKey = EvpPKeyPtr(EVP_PKEY_new());
    if (EVP_PKEY_set1_RSA(privatePKey.get(), privateRSA.get()) <= 0) {
        failureCallback();
        return;
    }

    auto publicPKey = EvpPKeyPtr(EVP_PKEY_new());
    if (EVP_PKEY_set1_RSA(publicPKey.get(), publicRSA.get()) <= 0) {
        failureCallback();
        return;
    }
#endif

    auto publicKey = CryptoKeyRSA::create(algorithm, hash, hasHash, CryptoKeyType::Public, WTF::move(publicPKey), true, usages);
    auto privateKey = CryptoKeyRSA::create(algorithm, hash, hasHash, CryptoKeyType::Private, WTF::move(privatePKey), extractable, usages);
    callback(CryptoKeyPair { WTF::move(publicKey), WTF::move(privateKey) });
}

RefPtr<CryptoKeyRSA> CryptoKeyRSA::importSpki(CryptoAlgorithmIdentifier identifier, std::optional<CryptoAlgorithmIdentifier> hash, Vector<uint8_t>&& keyData, bool extractable, CryptoKeyUsageBitmap usages)
{
    // We need a local pointer variable to pass to d2i (DER to internal) functions().
    const uint8_t* ptr = keyData.span().data();

    // We use d2i_PUBKEY() to import a public key.
    auto pkey = EvpPKeyPtr(d2i_PUBKEY(nullptr, &ptr, keyData.size()));
    if (!pkey || EVP_PKEY_id(pkey.get()) != EVP_PKEY_RSA)
        return nullptr;

    return adoptRef(new CryptoKeyRSA(identifier, hash.value_or(CryptoAlgorithmIdentifier::SHA_1), !!hash, CryptoKeyType::Public, WTF::move(pkey), extractable, usages));
}

RefPtr<CryptoKeyRSA> CryptoKeyRSA::importPkcs8(CryptoAlgorithmIdentifier identifier, std::optional<CryptoAlgorithmIdentifier> hash, Vector<uint8_t>&& keyData, bool extractable, CryptoKeyUsageBitmap usages)
{
    // We need a local pointer variable to pass to d2i (DER to internal) functions().
    const uint8_t* ptr = keyData.span().data();

    // We use d2i_PKCS8_PRIV_KEY_INFO() to import a private key.
    auto p8inf = PKCS8PrivKeyInfoPtr(d2i_PKCS8_PRIV_KEY_INFO(nullptr, &ptr, keyData.size()));
    if (!p8inf)
        return nullptr;

    auto pkey = EvpPKeyPtr(EVP_PKCS82PKEY(p8inf.get()));
    if (!pkey || EVP_PKEY_id(pkey.get()) != EVP_PKEY_RSA)
        return nullptr;

    return adoptRef(new CryptoKeyRSA(identifier, hash.value_or(CryptoAlgorithmIdentifier::SHA_1), !!hash, CryptoKeyType::Private, WTF::move(pkey), extractable, usages));
}

ExceptionOr<Vector<uint8_t>> CryptoKeyRSA::exportSpki() const
{
    if (type() != CryptoKeyType::Public)
        return Exception { ExceptionCode::InvalidAccessError };

    int len = i2d_PUBKEY(platformKey(), nullptr);
    if (len < 0)
        return Exception { ExceptionCode::OperationError };

    Vector<uint8_t> keyData(len);
    auto ptr = keyData.mutableSpan().data();
    if (i2d_PUBKEY(platformKey(), &ptr) < 0)
        return Exception { ExceptionCode::OperationError };

    return keyData;
}

ExceptionOr<Vector<uint8_t>> CryptoKeyRSA::exportPkcs8() const
{
    if (type() != CryptoKeyType::Private)
        return Exception { ExceptionCode::InvalidAccessError };

    auto p8inf = PKCS8PrivKeyInfoPtr(EVP_PKEY2PKCS8(platformKey()));
    if (!p8inf)
        return Exception { ExceptionCode::OperationError };

    int len = i2d_PKCS8_PRIV_KEY_INFO(p8inf.get(), nullptr);
    if (len < 0)
        return Exception { ExceptionCode::OperationError };

    Vector<uint8_t> keyData(len);
    auto ptr = keyData.mutableSpan().data();
    if (i2d_PKCS8_PRIV_KEY_INFO(p8inf.get(), &ptr) < 0)
        return Exception { ExceptionCode::OperationError };

    return keyData;
}

auto CryptoKeyRSA::algorithm() const -> KeyAlgorithm
{
    // FIXME: `CryptoRsaKeyAlgorithm` stores `modulusLength` as an `unsigned` requiring us to cast below. We should find a way to remove the need for a cast / ensure the cast is safe and doesn't overflow.

    auto modulusLength = getRSAModulusLength(platformKey());
    Vector<uint8_t> publicExponent;

    // EVP_PKEY_get0_RSA() and RSA_get0_key() are deprecated only in OpenSSL 3. Other libraries keep using them.
#if OPENSSL_VERSION_NUMBER >= 0x30000000L
    if (BIGNUMPtr e = getBigNumberParameter(platformKey(), OSSL_PKEY_PARAM_RSA_E))
        publicExponent = convertToBytes(e.get());
#else
    if (const RSA* rsa = EVP_PKEY_get0_RSA(platformKey())) {
        const BIGNUM* e;
        RSA_get0_key(rsa, nullptr, &e, nullptr);
        publicExponent = convertToBytes(e);
    }
#endif

    if (m_restrictedToSpecificHash) {
        return CryptoRsaHashedKeyAlgorithm {
            CryptoRsaKeyAlgorithm {
                CryptoKeyAlgorithm { CryptoAlgorithmRegistry::singleton().name(algorithmIdentifier()) },
                static_cast<unsigned>(modulusLength),
                Uint8Array::create(publicExponent.span())
            },
            CryptoKeyAlgorithm { CryptoAlgorithmRegistry::singleton().name(m_hash) }
        };
    }

    return CryptoRsaKeyAlgorithm {
        CryptoKeyAlgorithm { CryptoAlgorithmRegistry::singleton().name(algorithmIdentifier()) },
        static_cast<unsigned>(modulusLength),
        Uint8Array::create(publicExponent.span())
    };
}

std::unique_ptr<CryptoKeyRSAComponents> CryptoKeyRSA::exportData() const
{
    // EVP_PKEY_get0_RSA() and the RSA_get0_*() accessors are deprecated only in OpenSSL 3. Other libraries keep using them.
#if OPENSSL_VERSION_NUMBER >= 0x30000000L
    bool isPrivate = type() == CryptoKeyType::Private;
    BIGNUMPtr nValue = getBigNumberParameter(platformKey(), OSSL_PKEY_PARAM_RSA_N);
    BIGNUMPtr eValue = getBigNumberParameter(platformKey(), OSSL_PKEY_PARAM_RSA_E);
    BIGNUMPtr dValue = isPrivate ? getBigNumberParameter(platformKey(), OSSL_PKEY_PARAM_RSA_D) : nullptr;
    BIGNUMPtr pValue = isPrivate ? getBigNumberParameter(platformKey(), OSSL_PKEY_PARAM_RSA_FACTOR1) : nullptr;
    BIGNUMPtr qValue = isPrivate ? getBigNumberParameter(platformKey(), OSSL_PKEY_PARAM_RSA_FACTOR2) : nullptr;
    BIGNUMPtr dmp1Value = isPrivate ? getBigNumberParameter(platformKey(), OSSL_PKEY_PARAM_RSA_EXPONENT1) : nullptr;
    BIGNUMPtr dmq1Value = isPrivate ? getBigNumberParameter(platformKey(), OSSL_PKEY_PARAM_RSA_EXPONENT2) : nullptr;
    BIGNUMPtr iqmpValue = isPrivate ? getBigNumberParameter(platformKey(), OSSL_PKEY_PARAM_RSA_COEFFICIENT1) : nullptr;

    const BIGNUM* n = nValue.get();
    const BIGNUM* e = eValue.get();
    const BIGNUM* d = dValue.get();
    const BIGNUM* p = pValue.get();
    const BIGNUM* q = qValue.get();
    const BIGNUM* dmp1 = dmp1Value.get();
    const BIGNUM* dmq1 = dmq1Value.get();
    const BIGNUM* iqmp = iqmpValue.get();
#else
    const RSA* rsa = EVP_PKEY_get0_RSA(platformKey());
    if (!rsa)
        return nullptr;

    const BIGNUM* n;
    const BIGNUM* e;
    const BIGNUM* d;
    RSA_get0_key(rsa, &n, &e, &d);

    const BIGNUM* p;
    const BIGNUM* q;
    RSA_get0_factors(rsa, &p, &q);

    const BIGNUM* dmp1;
    const BIGNUM* dmq1;
    const BIGNUM* iqmp;
    RSA_get0_crt_params(rsa, &dmp1, &dmq1, &iqmp);
#endif

    switch (type()) {
    case CryptoKeyType::Public:
        // We need the public modulus and exponent for the public key.
        if (!n || !e)
            return nullptr;
        return CryptoKeyRSAComponents::createPublic(convertToBytes(n), convertToBytes(e));
    case CryptoKeyType::Private: {
        // We need the public modulus, exponent, and private exponent, as well as p and q prime information.
        if (!n || !e || !d || !p || !q)
            return nullptr;

        CryptoKeyRSAComponents::PrimeInfo firstPrimeInfo;
        firstPrimeInfo.primeFactor = convertToBytes(p);

        CryptoKeyRSAComponents::PrimeInfo secondPrimeInfo;
        secondPrimeInfo.primeFactor = convertToBytes(q);

        auto context = BNCtxPtr(BN_CTX_new());

        // dmp1 -- d mod (p - 1)
        if (dmp1)
            firstPrimeInfo.factorCRTExponent = convertToBytes(dmp1);
        else {
            auto dmp1New = BIGNUMPtr(BN_new());
            auto pm1 = BIGNUMPtr(BN_dup(p));
            if (BN_sub_word(pm1.get(), 1) == 1 && BN_mod(dmp1New.get(), d, pm1.get(), context.get()) == 1)
                firstPrimeInfo.factorCRTExponent = convertToBytes(dmp1New.get());
        }

        // dmq1 -- d mod (q - 1)
        if (dmq1)
            secondPrimeInfo.factorCRTExponent = convertToBytes(dmq1);
        else {
            auto dmq1New = BIGNUMPtr(BN_new());
            auto qm1 = BIGNUMPtr(BN_dup(q));
            if (BN_sub_word(qm1.get(), 1) == 1 && BN_mod(dmq1New.get(), d, qm1.get(), context.get()) == 1)
                secondPrimeInfo.factorCRTExponent = convertToBytes(dmq1New.get());
        }

        // iqmp -- q^(-1) mod p
        if (iqmp)
            secondPrimeInfo.factorCRTCoefficient = convertToBytes(iqmp);
        else {
            auto iqmpNew = BIGNUMPtr(BN_mod_inverse(nullptr, q, p, context.get()));
            if (iqmpNew)
                secondPrimeInfo.factorCRTCoefficient = convertToBytes(iqmpNew.get());
        }

        return CryptoKeyRSAComponents::createPrivateWithAdditionalData(
            convertToBytes(n), convertToBytes(e), convertToBytes(d),
            WTF::move(firstPrimeInfo), WTF::move(secondPrimeInfo), Vector<CryptoKeyRSAComponents::PrimeInfo> { });
    }
    default:
        ASSERT_NOT_REACHED();
        return nullptr;
    }
}

} // namespace WebCore
