/*
 * Copyright (C) 2022 Apple Inc. All rights reserved.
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

#pragma once

#include <wtf/Platform.h>
#include <wtf/Seconds.h>

#if PLATFORM(COCOA)
#include <wtf/RetainPtr.h>
OBJC_CLASS RSABSSATokenReady;
OBJC_CLASS RSABSSATokenWaitingActivation;
OBJC_CLASS RSABSSATokenBlinder;
#endif

namespace WebCore::PCM {

struct UnlinkableToken {
#if PLATFORM(COCOA)
    RetainPtr<RSABSSATokenBlinder> blinder;
    RetainPtr<RSABSSATokenWaitingActivation> waitingToken;
    RetainPtr<RSABSSATokenReady> readyToken;
#endif
    String valueBase64URL;
};

struct SourceUnlinkableToken : UnlinkableToken { };

struct DestinationUnlinkableToken : UnlinkableToken { };

struct SecretToken {
    String tokenBase64URL;
    String signatureBase64URL;
    String keyIDBase64URL;
    NODELETE bool isValid() const;
};

struct SourceSecretToken : SecretToken { };

struct DestinationSecretToken : SecretToken { };

}

template<> inline constexpr bool WTF::isCrossThreadShareable<WebCore::PCM::UnlinkableToken> = true;
template<> inline constexpr bool WTF::isCrossThreadShareable<WebCore::PCM::SourceUnlinkableToken> = true;
template<> inline constexpr bool WTF::isCrossThreadShareable<WebCore::PCM::DestinationUnlinkableToken> = true;
template<> inline constexpr bool WTF::isCrossThreadShareable<WebCore::PCM::SecretToken> = true;
template<> inline constexpr bool WTF::isCrossThreadShareable<WebCore::PCM::SourceSecretToken> = true;
template<> inline constexpr bool WTF::isCrossThreadShareable<WebCore::PCM::DestinationSecretToken> = true;
