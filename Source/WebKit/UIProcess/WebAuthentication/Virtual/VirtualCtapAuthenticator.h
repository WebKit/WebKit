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

#pragma once

#if ENABLE(WEB_AUTHN)

#include "VirtualAuthenticatorConfiguration.h"
#include "VirtualCredential.h"
#include <WebCore/CBORValue.h>
#include <WebCore/FidoConstants.h>
#include <wtf/RefCounted.h>
#include <wtf/TZoneMalloc.h>
#include <wtf/Vector.h>

namespace WebKit {

// A software CTAP2 authenticator. It takes CTAP2 requests (a command byte followed by
// CBOR parameters) and returns CTAP2 responses (a status byte optionally followed by CBOR),
// independently of the transport carrying them. One instance exists per virtual authenticator
// so that credentials and protocol state outlive any single connection.
class VirtualCtapAuthenticator final : public RefCounted<VirtualCtapAuthenticator> {
    WTF_MAKE_TZONE_ALLOCATED(VirtualCtapAuthenticator);
public:
    static Ref<VirtualCtapAuthenticator> create(const VirtualAuthenticatorConfiguration&);

    Vector<uint8_t> handleRequest(std::span<const uint8_t>);

private:
    explicit VirtualCtapAuthenticator(const VirtualAuthenticatorConfiguration&);

    Vector<uint8_t> makeCredential(const cbor::CBORValue::MapValue&);
    Vector<uint8_t> getAssertion(const cbor::CBORValue::MapValue&);

    Vector<VirtualCredential> credentialsMatching(const String& rpId, const Vector<Vector<uint8_t>>& credentialIds) const;

    const VirtualAuthenticatorConfiguration m_configuration;
    Vector<VirtualCredential> m_credentials;
};

} // namespace WebKit

#endif // ENABLE(WEB_AUTHN)
