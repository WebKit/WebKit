/*
 * Copyright (C) 2011-2022 Apple Inc. All rights reserved.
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
#include "WebGeolocationManagerProxy.h"

#include "APIGeolocationProvider.h"
#include "GeolocationPermissionRequestManagerProxy.h"
#include "GeolocationPermissionRequestProxy.h"
#include "Logging.h"
#include "ValidationProcedures.h"
#include "WebGeolocationManagerMessages.h"
#include "WebGeolocationManagerProxyMessages.h"
#include "WebGeolocationPosition.h"
#include "WebPageProxy.h"
#include "WebProcessPool.h"
#include <wtf/Borrow.h>

#define MESSAGE_CHECK(connection, assertion) MESSAGE_CHECK_BASE(assertion, (connection))

#define EXTRACT_FROM_CONNECTION_WITH_MESSAGE_CHECK(name, untrusted, ValidationProcedure) \
    Ref name##Process = WebProcessProxy::fromConnection(connection); \
    EXTRACT_WITH_MESSAGE_CHECK(connection, name, untrusted, ValidationProcedure { name##Process })

#define EXTRACT_WITH_MESSAGE_CHECK(connection, name, untrusted, ...) \
    EXTRACT_WITH_MESSAGE_CHECK_BASE((connection), name, untrusted, (void)0, __VA_ARGS__)

namespace WebKit {

ASCIILiteral WebGeolocationManagerProxy::supplementName()
{
    return "WebGeolocationManagerProxy"_s;
}

Ref<WebGeolocationManagerProxy> WebGeolocationManagerProxy::create(WebProcessPool* processPool)
{
    return adoptRef(*new WebGeolocationManagerProxy(processPool));
}

WebGeolocationManagerProxy::WebGeolocationManagerProxy(WebProcessPool* processPool)
    : WebContextSupplement(processPool)
{
    protect(WebContextSupplement::processPool())->addMessageReceiver(Messages::WebGeolocationManagerProxy::messageReceiverName(), *this);
}

WebGeolocationManagerProxy::~WebGeolocationManagerProxy() = default;

void WebGeolocationManagerProxy::setProvider(std::unique_ptr<API::GeolocationProvider>&& provider)
{
    m_clientProvider = WTF::move(provider);
}

// WebContextSupplement

void WebGeolocationManagerProxy::processPoolDestroyed()
{
    if (m_perDomainData.isEmpty())
        return;

    m_perDomainData.clear();
    if (m_clientProvider)
        m_clientProvider->stopUpdating(*this);
}

void WebGeolocationManagerProxy::webProcessIsGoingAway(WebProcessProxy& proxy)
{
    const Vector affectedDomains = [&] {
        Vector<WebCore::RegistrableDomain> affectedDomains;
        for (auto& [registrableDomain, perDomainData] : borrow(m_perDomainData)) {
            if (perDomainData->watchers.contains(proxy))
                affectedDomains.append(registrableDomain);
        }
        return affectedDomains;
    }();
    for (auto& registrableDomain : affectedDomains)
        stopUpdatingWithProxy(proxy, registrableDomain);
}

std::optional<SharedPreferencesForWebProcess> WebGeolocationManagerProxy::sharedPreferencesForWebProcess(IPC::Connection& connection) const
{
    return WebProcessProxy::fromConnection(connection)->sharedPreferencesForWebProcess();
}

bool WebGeolocationManagerProxy::webProcessHasStartedUpdatingLocation(const WebCore::RegistrableDomain& registrableDomain, const WebProcessProxy& proxy) const
{
    Borrow perDomainData { m_perDomainData };
    if (auto it = perDomainData->find(registrableDomain); it != perDomainData->end())
        return it->value->watchers.contains(proxy);
    return false;
}

void WebGeolocationManagerProxy::providerDidChangePosition(WebGeolocationPosition* position)
{
    for (auto& [registrableDomain, perDomainData] : borrow(m_perDomainData)) {
        perDomainData->lastPosition = position->corePosition();
        for (Ref process : perDomainData->watchers)
            sendPosition(process, registrableDomain, *perDomainData);
    }
}

void WebGeolocationManagerProxy::providerDidFailToDeterminePosition(const String& errorMessage)
{
    for (auto& [registrableDomain, perDomainData] : borrow(m_perDomainData)) {
        for (Ref proxy : perDomainData->watchers)
            proxy->send(Messages::WebGeolocationManager::DidFailToDeterminePosition(registrableDomain, errorMessage), 0);
    }
}

#if PLATFORM(IOS_FAMILY)
void WebGeolocationManagerProxy::resetPermissions()
{
    ASSERT(m_clientProvider);
    for (auto& [registrableDomain, perDomainData] : m_perDomainData) {
        for (Ref proxy : perDomainData->watchers)
            proxy->send(Messages::WebGeolocationManager::ResetPermissions(registrableDomain), 0);
    }
}
#endif

static bool processHoldsEnforcingGrant(WebProcessProxy& process, const WebCore::RegistrableDomain& registrableDomain)
{
    return process.pages().containsIf([&](auto& page) {
        return protect(page->geolocationPermissionRequestManager())->hasEnforcingGrant(process.coreProcessIdentifier(), registrableDomain);
    });
}

static std::optional<WebCore::AccuracyMode> accuracyModeAcrossPages(WebProcessProxy& process, const WebCore::RegistrableDomain& registrableDomain)
{
    // pages() includes pages that only have a remote frame in this process.
    std::optional<WebCore::AccuracyMode> result;
    for (Ref page : process.pages())
        result = GeolocationPermissionRequestManagerProxy::mostPrecise(result, protect(page->geolocationPermissionRequestManager())->accuracyModeForProcess(process.coreProcessIdentifier(), registrableDomain));
    return result;
}

void WebGeolocationManagerProxy::startUpdating(IPC::Connection& connection, IPC::Untrusted<WebCore::RegistrableDomain>&& untrustedRegistrableDomain, WebPageProxyIdentifier pageProxyID, const String& authorizationToken, bool enableHighAccuracy)
{
    // Checked against the domain bound to the authorization token the permission manager issued.
    auto registrableDomain = WTF::move(untrustedRegistrableDomain).unsafeExtractWithoutValidation(IPC::UnvalidatedReason::ValidatedElsewhere);
    startUpdatingWithProxy(WebProcessProxy::fromConnection(connection), registrableDomain, pageProxyID, authorizationToken, enableHighAccuracy);
}

void WebGeolocationManagerProxy::startUpdatingWithProxy(WebProcessProxy& proxy, const WebCore::RegistrableDomain& registrableDomain, WebPageProxyIdentifier pageProxyID, const String& authorizationToken, bool enableHighAccuracy)
{
    RefPtr page = WebProcessProxy::webPage(pageProxyID);
    if (!page)
        return;

    auto grant = protect(page->geolocationPermissionRequestManager())->grantForAuthorizationToken(authorizationToken);
    Ref connection = proxy.connection();
    MESSAGE_CHECK(connection, !!grant);
    MESSAGE_CHECK(connection, grant->processIdentifier == proxy.coreProcessIdentifier());
    MESSAGE_CHECK(connection, grant->registrableDomain.isEmpty() || grant->registrableDomain == registrableDomain);

    bool enforcesGrants = grant->enforcesGrants || page->preferences().geolocationApproximateEnabled();

    auto& perDomainData = *m_perDomainData.ensure(registrableDomain, [] {
        return makeUnique<PerDomainData>();
    }).iterator->value;

    bool wasUpdating = isUpdating(perDomainData);
    bool highAccuracyWasEnabled = isHighAccuracyEnabled(perDomainData);

    perDomainData.watchers.add(proxy);
    if (enforcesGrants || processHoldsEnforcingGrant(proxy, registrableDomain))
        perDomainData.watchersEnforcingGrants.add(proxy);
    if (enableHighAccuracy)
        perDomainData.watchersNeedingHighAccuracy.add(proxy);

    if (!wasUpdating) {
        providerStartUpdating(perDomainData, registrableDomain);
        return;
    }
    if (!highAccuracyWasEnabled && enableHighAccuracy)
        providerSetEnabledHighAccuracy(perDomainData, enableHighAccuracy);

    if (perDomainData.lastPosition)
        sendPosition(proxy, registrableDomain, perDomainData);
}

void WebGeolocationManagerProxy::markEnforcingGrants(WebProcessProxy& process, const WebCore::RegistrableDomain& registrableDomain)
{
    if (!registrableDomain.isEmpty()) {
        if (auto it = m_perDomainData.find(registrableDomain); it != m_perDomainData.end() && it->value->watchers.contains(process))
            it->value->watchersEnforcingGrants.add(process);
        return;
    }
    for (auto& perDomainData : m_perDomainData.values()) {
        if (perDomainData->watchers.contains(process))
            perDomainData->watchersEnforcingGrants.add(process);
    }
}

void WebGeolocationManagerProxy::sendPosition(WebProcessProxy& process, const WebCore::RegistrableDomain& registrableDomain, const PerDomainData& perDomainData)
{
    ASSERT(perDomainData.lastPosition);
    auto& position = *perDomainData.lastPosition;
    std::optional<WebCore::AccuracyMode> accuracyMode;
    if (perDomainData.watchersEnforcingGrants.contains(process)) {
        accuracyMode = accuracyModeAcrossPages(process, registrableDomain);
        if (!accuracyMode)
            return;
    }

    auto delivered = accuracyMode == WebCore::AccuracyMode::Approximate ? position.coarsened() : std::optional<WebCore::GeolocationPositionData> { position };
    if (!delivered) {
        process.send(Messages::WebGeolocationManager::DidFailToDeterminePosition(registrableDomain, "Unable to determine position"_s), 0);
        return;
    }
    process.send(Messages::WebGeolocationManager::DidChangePosition(registrableDomain, *delivered), 0);
}

void WebGeolocationManagerProxy::stopUpdating(IPC::Connection& connection, IPC::Untrusted<WebCore::RegistrableDomain>&& untrustedDomain)
{
    Ref proxy = WebProcessProxy::fromConnection(connection);
    EXTRACT_WITH_MESSAGE_CHECK(connection, registrableDomain, untrustedDomain, ProcessIsGeolocationWatcher { *this, proxy.get() });
    stopUpdatingWithProxy(proxy, registrableDomain);
}

void WebGeolocationManagerProxy::stopUpdatingWithProxy(WebProcessProxy& proxy, const WebCore::RegistrableDomain& registrableDomain)
{
    auto it = m_perDomainData.find(registrableDomain);
    if (it == m_perDomainData.end())
        return;

    auto& perDomainData = *it->value;
    bool wasUpdating = isUpdating(perDomainData);
    bool highAccuracyWasEnabled = isHighAccuracyEnabled(perDomainData);

    perDomainData.watchers.remove(proxy);
    perDomainData.watchersEnforcingGrants.remove(proxy);
    perDomainData.watchersNeedingHighAccuracy.remove(proxy);

    if (wasUpdating && !isUpdating(perDomainData))
        providerStopUpdating(perDomainData);
    else {
        bool highAccuracyShouldBeEnabled = isHighAccuracyEnabled(perDomainData);
        if (highAccuracyShouldBeEnabled != highAccuracyWasEnabled)
            providerSetEnabledHighAccuracy(perDomainData, highAccuracyShouldBeEnabled);
    }

    if (perDomainData.watchers.computeIsEmpty() && perDomainData.watchersNeedingHighAccuracy.computeIsEmpty())
        m_perDomainData.remove(it);
}

void WebGeolocationManagerProxy::setEnableHighAccuracy(IPC::Connection& connection, IPC::Untrusted<WebCore::RegistrableDomain>&& untrustedRegistrableDomain, bool enabled)
{
    Ref proxy = WebProcessProxy::fromConnection(connection);
    EXTRACT_WITH_MESSAGE_CHECK(connection, registrableDomain, untrustedRegistrableDomain, ProcessIsGeolocationWatcher { *this, proxy.get() });
    setEnableHighAccuracyWithProxy(proxy, registrableDomain, enabled);
}

void WebGeolocationManagerProxy::setEnableHighAccuracyWithProxy(WebProcessProxy& proxy, const WebCore::RegistrableDomain& registrableDomain, bool enabled)
{
    Borrow perDomainDataMap { m_perDomainData };
    auto it = perDomainDataMap->find(registrableDomain);
    ASSERT(it != perDomainDataMap->end());
    if (it == perDomainDataMap->end())
        return;

    auto& perDomainData = *it->value;
    bool highAccuracyWasEnabled = isHighAccuracyEnabled(perDomainData);

    if (enabled)
        perDomainData.watchersNeedingHighAccuracy.add(proxy);
    else
        perDomainData.watchersNeedingHighAccuracy.remove(proxy);

    if (isUpdating(perDomainData) && highAccuracyWasEnabled != enabled)
        providerSetEnabledHighAccuracy(perDomainData, enabled);
}

bool WebGeolocationManagerProxy::isUpdating(const PerDomainData& perDomainData) const
{
#if PLATFORM(IOS_FAMILY)
    if (!m_clientProvider)
        return !perDomainData.watchers.computeIsEmpty();
#else
    UNUSED_PARAM(perDomainData);
#endif

    for (auto& perDomainData : m_perDomainData.values()) {
        if (!const_cast<const WeakHashSet<WebProcessProxy>&>(perDomainData->watchers).computeIsEmpty())
            return true;
    }
    return false;
}


bool WebGeolocationManagerProxy::isHighAccuracyEnabled(const PerDomainData& perDomainData) const
{
#if PLATFORM(IOS_FAMILY)
    if (!m_clientProvider)
        return !perDomainData.watchersNeedingHighAccuracy.computeIsEmpty();
#else
    UNUSED_PARAM(perDomainData);
#endif

    for (auto& data : m_perDomainData.values()) {
        if (!const_cast<const WeakHashSet<WebProcessProxy>&>(data->watchersNeedingHighAccuracy).computeIsEmpty())
            return true;
    }
    return false;
}

void WebGeolocationManagerProxy::providerStartUpdating(PerDomainData& perDomainData, const WebCore::RegistrableDomain& registrableDomain)
{
#if PLATFORM(IOS_FAMILY)
    if (!m_clientProvider) {
        ASSERT(!perDomainData.provider);
        perDomainData.provider = makeUnique<WebCore::CoreLocationGeolocationProvider>(registrableDomain, *this);
        perDomainData.provider->setEnableHighAccuracy(!perDomainData.watchersNeedingHighAccuracy.computeIsEmpty());
        return;
    }
#else
    UNUSED_PARAM(registrableDomain);
    if (!m_clientProvider)
        return;
#endif

    m_clientProvider->setEnableHighAccuracy(*this, isHighAccuracyEnabled(perDomainData));
    m_clientProvider->startUpdating(*this);
}

void WebGeolocationManagerProxy::providerStopUpdating(PerDomainData& perDomainData)
{
#if PLATFORM(IOS_FAMILY)
    if (!m_clientProvider) {
        perDomainData.provider = nullptr;
        return;
    }
#else
    UNUSED_PARAM(perDomainData);
    if (!m_clientProvider)
        return;
#endif

    m_clientProvider->stopUpdating(*this);
}

void WebGeolocationManagerProxy::providerSetEnabledHighAccuracy(PerDomainData& perDomainData, bool enabled)
{
#if PLATFORM(IOS_FAMILY)
    if (!m_clientProvider) {
        perDomainData.provider->setEnableHighAccuracy(enabled);
        return;
    }
#else
    UNUSED_PARAM(perDomainData);
    if (!m_clientProvider)
        return;
#endif

    m_clientProvider->setEnableHighAccuracy(*this, enabled);
}

} // namespace WebKit

#undef MESSAGE_CHECK
#undef EXTRACT_WITH_MESSAGE_CHECK
#undef EXTRACT_FROM_CONNECTION_WITH_MESSAGE_CHECK
