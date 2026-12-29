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

#include "config.h"
#include "CryptoAlgorithmAESCBC.h"

#include "CryptoAlgorithmAesCbcCfbParams.h"
#include "CryptoKeyAES.h"
#include "ExceptionOr.h"
#include <CommonCrypto/CommonCrypto.h>
#include <wtf/Borrow.h>

namespace WebCore {

static ExceptionOr<Vector<uint8_t>> transformAESCBC(CCOperation operation, const Vector<uint8_t>& iv, const Vector<uint8_t>& key, const Vector<uint8_t>& data, CryptoAlgorithmAESCBC::Padding padding)
{
    CCOptions options = padding == CryptoAlgorithmAESCBC::Padding::Yes ? kCCOptionPKCS7Padding : 0;
    CCCryptorRef cryptor;
    CCCryptorStatus status = CCCryptorCreate(operation, kCCAlgorithmAES, options, borrow(key)->span().data(), key.size(), borrow(iv)->span().data(), &cryptor);
    if (status)
        return Exception { ExceptionCode::OperationError };

    Vector<uint8_t> result(CCCryptorGetOutputLength(cryptor, data.size(), true));

    size_t bytesWritten;
    status = CCCryptorUpdate(cryptor, borrow(data)->span().data(), data.size(), borrow(result)->mutableSpan().data(), result.size(), &bytesWritten);
    if (status)
        return Exception { ExceptionCode::OperationError };

    if (padding == CryptoAlgorithmAESCBC::Padding::Yes) {
        size_t finalBytesWritten;
        status = CCCryptorFinal(cryptor, borrow(result)->mutableSpan().subspan(bytesWritten).data(), result.size() - bytesWritten, &finalBytesWritten);
        if (status)
            return Exception { ExceptionCode::OperationError };
        bytesWritten += finalBytesWritten;
    }

    result.shrink(bytesWritten);

    CCCryptorRelease(cryptor);

    return WTF::move(result);
}

ExceptionOr<Vector<uint8_t>> CryptoAlgorithmAESCBC::platformEncrypt(const CryptoAlgorithmAesCbcCfbParams& parameters, const CryptoKeyAES& key, const Vector<uint8_t>& plainText, Padding padding)
{
    RELEASE_ASSERT(parameters.ivVector().size() == kCCBlockSizeAES128 || parameters.ivVector().isEmpty());
    ASSERT(padding == Padding::Yes || !(plainText.size() % kCCBlockSizeAES128));
    return transformAESCBC(kCCEncrypt, parameters.ivVector(), key.key(), plainText, padding);
}

ExceptionOr<Vector<uint8_t>> CryptoAlgorithmAESCBC::platformDecrypt(const CryptoAlgorithmAesCbcCfbParams& parameters, const CryptoKeyAES& key, const Vector<uint8_t>& cipherText, Padding padding)
{
    RELEASE_ASSERT(parameters.ivVector().size() == kCCBlockSizeAES128 || parameters.ivVector().isEmpty());
    ASSERT(padding == Padding::Yes || !(cipherText.size() % kCCBlockSizeAES128));
    auto result = transformAESCBC(kCCDecrypt, parameters.ivVector(), key.key(), cipherText, Padding::No);
    if (result.hasException())
        return result.releaseException();

    auto data = result.releaseReturnValue();
    if (padding == Padding::Yes) {
        if (data.isEmpty())
            return Exception { ExceptionCode::OperationError };

        // Validate and remove padding as per https://www.w3.org/TR/WebCryptoAPI/#aes-cbc-operations (Decrypt section).
        auto paddingByte = data.last();
        if (!paddingByte || paddingByte > 16 || paddingByte > data.size())
            return Exception { ExceptionCode::OperationError };
        for (size_t i = data.size() - paddingByte; i < data.size() - 1; ++i) {
            if (data[i] != paddingByte)
                return Exception { ExceptionCode::OperationError };
        }
        data.shrink(data.size() - paddingByte);
    }
    return data;
}

} // namespace WebCore
