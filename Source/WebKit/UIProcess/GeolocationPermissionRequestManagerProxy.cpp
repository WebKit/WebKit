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

#include "config.h"
#include "GeolocationPermissionRequestManagerProxy.h"

#include "MessageSenderInlines.h"
#include "WebGeolocationManagerProxy.h"
#include "WebPageMessages.h"
#include "WebPageProxy.h"
#include "WebProcessPool.h"
#include "WebProcessProxy.h"
#include <wtf/UUID.h>

namespace WebKit {

GeolocationPermissionRequestManagerProxy::GeolocationPermissionRequestManagerProxy(WebPageProxy& page)
    : m_page(page)
{
}

void GeolocationPermissionRequestManagerProxy::invalidateRequests()
{
    for (auto& request : m_pendingRequests.values())
        request->invalidate();

    m_pendingRequests.clear();
}

Ref<GeolocationPermissionRequestProxy> GeolocationPermissionRequestManagerProxy::createRequest(GeolocationIdentifier geolocationID, WebProcessProxy& process, WebCore::RegistrableDomain&& registrableDomain)
{
    Ref request = GeolocationPermissionRequestProxy::create(*this, geolocationID, process, WTF::move(registrableDomain));
    m_pendingRequests.add(geolocationID, request);
    return request;
}

void GeolocationPermissionRequestManagerProxy::didReceiveGeolocationPermissionDecision(GeolocationIdentifier geolocationID, bool allowed, WebCore::AccuracyMode grantedAccuracyMode)
{
    Ref page = m_page.get();
    if (!page->hasRunningProcess())
        return;

    RefPtr request = m_pendingRequests.take(geolocationID);
    if (!request)
        return;

#if ENABLE(GEOLOCATION)
    bool approximateEnabled = page->preferences().geolocationApproximateEnabled();
    // Granting precise instead would widen the grant, so deny while the feature is off.
    if (allowed && grantedAccuracyMode == WebCore::AccuracyMode::Approximate && !approximateEnabled) {
        allowed = false;
        grantedAccuracyMode = WebCore::AccuracyMode::Precise;
    }

    RefPtr process = request->process();
    String authorizationToken = allowed && process ? createVersion4UUIDString() : String();
    if (!authorizationToken.isNull()) {
        auto registrableDomain = request->registrableDomain();
        m_validAuthorizationTokens.add(authorizationToken, AuthorizationGrant { registrableDomain, grantedAccuracyMode, process->coreProcessIdentifier(), approximateEnabled });
        if (approximateEnabled) {
            if (RefPtr geolocationManager = protect(process->processPool())->supplement<WebGeolocationManagerProxy>())
                geolocationManager->markEnforcingGrants(*process, registrableDomain);
        }
    }
    if (process)
        process->send(Messages::WebPage::DidReceiveGeolocationPermissionDecision(geolocationID, authorizationToken, grantedAccuracyMode), page->webPageIDInProcess(*process));
#else
    UNUSED_PARAM(allowed);
    UNUSED_PARAM(grantedAccuracyMode);
#endif
}

bool GeolocationPermissionRequestManagerProxy::isValidAuthorizationToken(const String& authorizationToken) const
{
    return !authorizationToken.isNull() && m_validAuthorizationTokens.contains(authorizationToken);
}

auto GeolocationPermissionRequestManagerProxy::grantForAuthorizationToken(const String& authorizationToken) const -> std::optional<AuthorizationGrant>
{
    if (authorizationToken.isNull())
        return std::nullopt;
    return m_validAuthorizationTokens.getOptional(authorizationToken);
}

bool GeolocationPermissionRequestManagerProxy::hasEnforcingGrant(WebCore::ProcessIdentifier processIdentifier, const WebCore::RegistrableDomain& registrableDomain) const
{
    for (auto& grant : m_validAuthorizationTokens.values()) {
        if (grant.enforcesGrants && grant.covers(processIdentifier, registrableDomain))
            return true;
    }
    return false;
}

std::optional<WebCore::AccuracyMode> GeolocationPermissionRequestManagerProxy::mostPrecise(std::optional<WebCore::AccuracyMode> first, std::optional<WebCore::AccuracyMode> second)
{
    if (first == WebCore::AccuracyMode::Precise || second == WebCore::AccuracyMode::Precise)
        return WebCore::AccuracyMode::Precise;
    return first ? first : second;
}

std::optional<WebCore::AccuracyMode> GeolocationPermissionRequestManagerProxy::accuracyModeForProcess(WebCore::ProcessIdentifier processIdentifier, const WebCore::RegistrableDomain& registrableDomain) const
{
    std::optional<WebCore::AccuracyMode> result;
    for (auto& grant : m_validAuthorizationTokens.values()) {
        if (grant.covers(processIdentifier, registrableDomain))
            result = mostPrecise(result, grant.accuracyMode);
    }
    return result;
}

void GeolocationPermissionRequestManagerProxy::revokeAuthorizationToken(const String& authorizationToken)
{
    ASSERT(isValidAuthorizationToken(authorizationToken));
    if (!isValidAuthorizationToken(authorizationToken))
        return;
    m_validAuthorizationTokens.remove(authorizationToken);
}

void GeolocationPermissionRequestManagerProxy::ref() const
{
    m_page->ref();
}

void GeolocationPermissionRequestManagerProxy::deref() const
{
    m_page->deref();
}

} // namespace WebKit
