/*
 * Copyright (C) 2011-2020 Apple Inc. All rights reserved.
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

#ifndef GeolocationPermissionRequestManagerProxy_h
#define GeolocationPermissionRequestManagerProxy_h

#include "GeolocationIdentifier.h"
#include "GeolocationPermissionRequestProxy.h"
#include <WebCore/ProcessIdentifier.h>
#include <WebCore/RegistrableDomain.h>
#include <wtf/HashMap.h>
#include <wtf/WeakPtr.h>
#include <wtf/text/WTFString.h>

namespace WebKit {

class WebPageProxy;
class WebProcessProxy;

class GeolocationPermissionRequestManagerProxy : public CanMakeWeakPtr<GeolocationPermissionRequestManagerProxy> {
public:
    explicit GeolocationPermissionRequestManagerProxy(WebPageProxy&);

    void invalidateRequests();

    NODELETE void ref() const;
    void deref() const;

    // Create a request to be presented to the user.
    Ref<GeolocationPermissionRequestProxy> createRequest(GeolocationIdentifier, WebProcessProxy&, WebCore::RegistrableDomain&&);

    // Called by GeolocationPermissionRequestProxy when a decision is made by the user.
    void didReceiveGeolocationPermissionDecision(GeolocationIdentifier, bool allow, WebCore::AccuracyMode);

    bool isValidAuthorizationToken(const String&) const;
    struct AuthorizationGrant {
        WebCore::RegistrableDomain registrableDomain;
        WebCore::AccuracyMode accuracyMode;
        WebCore::ProcessIdentifier processIdentifier;
        bool enforcesGrants;

        bool covers(WebCore::ProcessIdentifier process, const WebCore::RegistrableDomain& domain) const { return processIdentifier == process && (registrableDomain.isEmpty() || registrableDomain == domain); }
    };
    std::optional<AuthorizationGrant> grantForAuthorizationToken(const String&) const;
    // Precise if any unrevoked grant for the process and domain is precise, approximate if all are, nullopt if none exists.
    std::optional<WebCore::AccuracyMode> accuracyModeForProcess(WebCore::ProcessIdentifier, const WebCore::RegistrableDomain&) const;
    static std::optional<WebCore::AccuracyMode> mostPrecise(std::optional<WebCore::AccuracyMode>, std::optional<WebCore::AccuracyMode>);
    bool hasEnforcingGrant(WebCore::ProcessIdentifier, const WebCore::RegistrableDomain&) const;
    void revokeAuthorizationToken(const String&);

private:
    HashMap<GeolocationIdentifier, Ref<GeolocationPermissionRequestProxy>> m_pendingRequests;
    HashMap<String, AuthorizationGrant> m_validAuthorizationTokens;
    WeakRef<WebPageProxy> m_page;
};

} // namespace WebKit

#endif // GeolocationPermissionRequestManagerProxy_h
