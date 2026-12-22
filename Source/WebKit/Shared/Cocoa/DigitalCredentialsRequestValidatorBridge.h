/*
 * Copyright (C) 2025 Apple Inc. All rights reserved.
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

#include "WebKitSharedExportMacros.h"
#include <WebCore/DigitalCredentialsProtocols.h>
#include <WebCore/MobileDocumentRequest.h>
#include <WebCore/UnvalidatedDigitalCredentialRequest.h>
#include <WebCore/ValidatedMobileDocumentRequest.h>
#include <WebCore/ValidatedOpenID4VPRequest.h>
#include <wtf/Function.h>
#include <wtf/Vector.h>

namespace JSC {
enum class MessageLevel : uint8_t;
}

namespace WebCore {
class SecurityOriginData;
struct ValidatedMobileDocumentRequest;
}

namespace WebKit {
namespace DigitalCredentials {

WEBKIT_SHARED_EXPORT Vector<std::optional<WebCore::ValidatedDigitalCredentialRequest>> validateRequests(const WebCore::SecurityOriginData& topOrigin, const Vector<WebCore::UnvalidatedDigitalCredentialRequest>&, NOESCAPE const Function<void(JSC::MessageLevel, const String&)>& reportFailure = { });

} // namespace DigitalCredentials
} // namespace WebKit

#endif // ENABLE(WEB_AUTHN)
