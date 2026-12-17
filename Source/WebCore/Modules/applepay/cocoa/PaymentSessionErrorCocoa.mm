/*
 * Copyright (C) 2019 Apple Inc. All rights reserved.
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
#import "PaymentSessionError.h"

#if ENABLE(APPLE_PAY)

#import "ApplePaySessionError.h"
#import <wtf/cocoa/TypeCastsCocoa.h>

#import <pal/cocoa/PassKitSoftLink.h>

namespace WebCore {

static std::optional<ApplePaySessionError> additionalError(NSError *error)
{
#if HAVE(PASSKIT_INSTALLMENTS)
    // FIXME: Replace with PKPaymentErrorBindTokenUserInfoKey and
    // PKPaymentAuthorizationFeatureApplicationError when they're available in an SDK.
    static NSString * const bindTokenKey = @"PKPaymentErrorBindToken";
    static constexpr NSInteger pkPaymentAuthorizationFeatureApplicationError = -2016;

    if (error.code != pkPaymentAuthorizationFeatureApplicationError)
        return std::nullopt;

    RetainPtr bindTokenValue = checked_objc_cast<NSString>(error.userInfo[bindTokenKey]);
    return ApplePaySessionError { "featureApplicationError"_s, { { "bindToken"_s, bindTokenValue.get() } } };
#else
    UNUSED_PARAM(error);
    return std::nullopt;
#endif
}

PaymentSessionError::PaymentSessionError(RetainPtr<NSError>&& error)
    : m_platformError { WTF::move(error) }
{
}

#if ENABLE(APPLE_PAY_REFERENCE_SESSION)
PaymentSessionError::PaymentSessionError(RetainPtr<NSError>&& error, Reason reason)
    : m_platformError { WTF::move(error) }
    , m_reason { reason }
{
}

PaymentSessionError::Reason PaymentSessionError::reason() const
{
    return m_reason;
}
#endif

ApplePaySessionError PaymentSessionError::sessionError() const
{
#if ENABLE(APPLE_PAY_REFERENCE_SESSION)
    if (m_reason == Reason::UserActivationRequired)
        return { "userActivationRequired"_s, { } };
#endif

    ASSERT(!m_platformError || [[m_platformError domain] isEqualToString:PKPassKitErrorDomain]);

    if (auto error = additionalError(m_platformError.get()))
        return *error;

    return unknownError();
}

RetainPtr<NSError> PaymentSessionError::platformError() const
{
    return m_platformError;
}

ApplePaySessionError PaymentSessionError::unknownError() const
{
    return { "unknown"_s, { } };
}

} // namespace WebCore

#endif // ENABLE(APPLE_PAY)
