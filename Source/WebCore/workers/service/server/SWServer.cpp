/*
 * Copyright (C) 2017-2026 Apple Inc. All rights reserved.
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
#include "SWServer.h"

#include "AdvancedPrivacyProtections.h"
#include "BackgroundFetchEngine.h"
#include "BackgroundFetchInformation.h"
#include "BackgroundFetchOptions.h"
#include "BackgroundFetchRecordInformation.h"
#include "BackgroundFetchRequest.h"
#include "ExceptionCode.h"
#include "ExceptionData.h"
#include "Logging.h"
#include "NotificationData.h"
#include "SWOriginStore.h"
#include "SWRegistrationStore.h"
#include "SWServerJobQueue.h"
#include "SWServerRegistration.h"
#include "SWServerToContextConnection.h"
#include "SWServerWorker.h"
#include "SecurityOrigin.h"
#include "SecurityPolicy.h"
#include "ServiceWorkerClientType.h"
#include "ServiceWorkerContextData.h"
#include "ServiceWorkerJobData.h"
#include "Site.h"
#include "WorkerFetchResult.h"
#include <ranges>
#include <wtf/Borrow.h>
#include <wtf/CallbackAggregator.h>
#include <wtf/CompletionHandler.h>
#include <wtf/EnumTraits.h>
#include <wtf/MemoryPressureHandler.h>
#include <wtf/NeverDestroyed.h>
#include <wtf/Scope.h>
#include <wtf/TZoneMallocInlines.h>
#include <wtf/text/TextStream.h>
#include <wtf/text/WTFString.h>

namespace WebCore {

WTF_MAKE_TZONE_ALLOCATED_IMPL(SWServer);
WTF_MAKE_TZONE_ALLOCATED_IMPL(SWServer::Connection);

static const unsigned defaultMaxRegistrationCount = 3;

SWServer::Connection::Connection(SWServer& server, Identifier identifier)
    : m_server(server)
    , m_identifier(identifier)
{
}

SWServer::Connection::~Connection()
{
    for (auto& request : std::exchange(m_registrationReadyRequests, { }))
        request.callback({ });
}

Ref<SWServer> SWServer::create(SWServerDelegate& delegate, UniqueRef<SWOriginStore>&& originStore, bool processTerminationDelayEnabled, String&& registrationDatabaseDirectory, PAL::SessionID sessionID, bool shouldRunServiceWorkersOnMainThreadForTesting, bool hasServiceWorkerEntitlement, std::optional<unsigned> overrideServiceWorkerRegistrationCountTestingValue, ServiceWorkerIsInspectable isInspectable)
{
    return adoptRef(*new SWServer(delegate, WTF::move(originStore), processTerminationDelayEnabled, WTF::move(registrationDatabaseDirectory), sessionID, shouldRunServiceWorkersOnMainThreadForTesting, hasServiceWorkerEntitlement, overrideServiceWorkerRegistrationCountTestingValue, isInspectable));
}

SWServer::~SWServer()
{
    close();
}

void SWServer::close()
{
    if (m_state != State::Open)
        return;
    m_state = State::Closing;

    auto serviceWorkerRunRequests = std::exchange(m_serviceWorkerRunRequests, { });
    for (auto& runRequestsPerWorker : serviceWorkerRunRequests.values()) {
        for (auto& callbacks : runRequestsPerWorker.values()) {
            for (auto& callback : borrow(callbacks))
                callback(nullptr);
        }
    }

    // Destroy the remaining connections before the SWServer gets destroyed since they have a raw pointer
    // to the server and since they try to unregister clients from the server in their destructor.
    auto connections = WTF::move(m_connections);
    connections.clear();

    fireAllOriginImportCallbacks();

    for (auto& callback : std::exchange(m_getOriginsWithRegistrationsCallbacks, { }))
        callback({ });

    for (auto& callback : std::exchange(m_getAllOriginsCallbacks, { }))
        callback({ });

    for (auto&& handler : std::exchange(m_controlledClientsBecomesEmptyHandlers, { }))
        handler();

    Vector<Ref<SWServerWorker>> runningWorkers;
    for (auto& worker : m_runningOrTerminatingWorkers.values()) {
        if (worker->isRunning())
            runningWorkers.append(worker);
    }
    for (auto& runningWorker : borrow(runningWorkers))
        runningWorker->terminate();

    auto loadingScriptCallbacks = std::exchange(m_loadingScriptCallbacks, { });
    for (auto& callbacks : loadingScriptCallbacks.values()) {
        for (auto& callback : borrow(callbacks))
            callback(false);
    }

    m_state = State::Closed;
}

RefPtr<SWServerWorker> SWServer::workerByID(ServiceWorkerIdentifier identifier) const
{
    RefPtr worker = SWServerWorker::existingWorkerForIdentifier(identifier);
    ASSERT(!worker || worker->server() == this);
    return worker;
}

std::optional<ServiceWorkerClientData> SWServer::serviceWorkerClientWithOriginByID(const ClientOrigin& clientOrigin, const ScriptExecutionContextIdentifier& clientIdentifier) const
{
    auto iterator = m_clientIdentifiersPerOrigin.find(clientOrigin);
    if (iterator == m_clientIdentifiersPerOrigin.end())
        return std::nullopt;

    if (!iterator->value.identifiers.contains(clientIdentifier))
        return std::nullopt;

    auto clientIterator = m_clientsById.find(clientIdentifier);
    if (clientIterator == m_clientsById.end()) [[unlikely]] {
        ASSERT_NOT_REACHED();
        return std::nullopt;
    }
    return clientIterator->value;
}

std::optional<ServiceWorkerClientData> SWServer::topLevelServiceWorkerClientFromPageIdentifier(const ClientOrigin& clientOrigin, PageIdentifier pageIdentifier) const
{
    auto iterator = m_clientIdentifiersPerOrigin.find(clientOrigin);
    if (iterator == m_clientIdentifiersPerOrigin.end())
        return { };

    for (auto clientIdentifier : iterator->value.identifiers) {
        auto clientIterator = m_clientsById.find(clientIdentifier);
        if (clientIterator == m_clientsById.end()) {
            ASSERT_NOT_REACHED();
            continue;
        }
        if (clientIterator->value->frameType == ServiceWorkerClientFrameType::TopLevel && clientIterator->value->pageIdentifier == pageIdentifier)
            return clientIterator->value;
    }
    return { };
}

String SWServer::serviceWorkerClientUserAgent(const ClientOrigin& clientOrigin) const
{
    auto iterator = m_clientIdentifiersPerOrigin.find(clientOrigin);
    if (iterator == m_clientIdentifiersPerOrigin.end())
        return String();
    return iterator->value.userAgent;
}

SWServerWorker* SWServer::activeWorkerFromRegistrationID(ServiceWorkerRegistrationIdentifier identifier)
{
    RefPtr registration = m_registrations.get(identifier);
    return registration ? m_registrations.get(identifier)->activeWorker() : nullptr;
}

SWServerRegistration* SWServer::getRegistration(const ServiceWorkerRegistrationKey& registrationKey)
{
    return m_scopeToRegistrationMap.get(registrationKey);
}

bool SWServer::isImportCompletedForOrigin(const SecurityOriginData& topOrigin) const
{
    if (topOrigin.isNull() || topOrigin.isOpaque())
        return true;
    return m_importedTopOrigins.contains(topOrigin);
}

void SWServer::originImportComplete(const SecurityOriginData& topOrigin, MonotonicTime startTime)
{
    m_importedTopOrigins.add(topOrigin);
    m_originsYetToBeImported.removeIf([&topOrigin](auto& origin) {
        return origin.topOrigin == topOrigin;
    });
    auto callbacks = m_pendingOriginImportCallbacks.take(topOrigin);
#if !RELEASE_LOG_DISABLED
    auto elapsed = MonotonicTime::now() - startTime;
    RELEASE_LOG(ServiceWorker, "SWServer::originImportComplete: Completed import for origin %" SENSITIVE_LOG_STRING " in %.0f ms (%zu pending callbacks)", topOrigin.toString(), elapsed.milliseconds(), callbacks.size());
#else
    UNUSED_PARAM(startTime);
#endif
    for (auto& callback : borrow(callbacks))
        callback();
}

void SWServer::fireAllOriginImportCallbacks()
{
    auto pendingCallbacks = std::exchange(m_pendingOriginImportCallbacks, { });
    for (auto& callbacks : pendingCallbacks.values()) {
        for (auto& callback : borrow(callbacks))
            callback();
    }
}

void SWServer::importRegistrationsForOrigin(const SecurityOriginData& topOrigin, CompletionHandler<void()>&& callback)
{
    if (topOrigin.isNull() || topOrigin.isOpaque()) {
        callback();
        return;
    }

    if (m_importedTopOrigins.contains(topOrigin)) {
        callback();
        return;
    }

    // No registrations on disk for this origin; skip the store query.
    if (m_originListImportComplete && std::ranges::none_of(m_originsYetToBeImported, [&](auto& origin) { return origin.topOrigin == topOrigin; })) {
        m_importedTopOrigins.add(topOrigin);
        callback();
        return;
    }

    auto result = m_pendingOriginImportCallbacks.add(topOrigin, Vector<CompletionHandler<void()>>());
    result.iterator->value.append(WTF::move(callback));
    if (!result.isNewEntry)
        return;

    RELEASE_LOG(ServiceWorker, "SWServer::importRegistrationsForOrigin: Starting import for origin %" SENSITIVE_LOG_STRING, topOrigin.toString());

    RefPtr store = m_registrationStore;
    if (!store) {
        originImportComplete(topOrigin, MonotonicTime::now());
        return;
    }

    auto startTime = MonotonicTime::now();
    store->importRegistrationsForOrigin(topOrigin, [weakThis = WeakPtr { *this }, topOrigin, startTime, clearAllCounter = m_clearAllCounter](auto&& result) mutable {
        RefPtr protectedThis = weakThis;
        if (!protectedThis)
            return;

        RELEASE_LOG(ServiceWorker, "SWServer::importRegistrationsForOrigin: Loaded %zu registrations for origin %" SENSITIVE_LOG_STRING " in %.0f ms", result ? result->size() : 0, topOrigin.toString(), (MonotonicTime::now() - startTime).milliseconds());

        // Discard stale results if clearAll() was called after this import was initiated.
        if (clearAllCounter != protectedThis->m_clearAllCounter) {
            protectedThis->originImportComplete(topOrigin, startTime);
            return;
        }

        if (!result || result->isEmpty()) {
            protectedThis->originImportComplete(topOrigin, startTime);
            return;
        }

        Ref callbackAggregator = CallbackAggregator::create([weakThis = WTF::move(weakThis), topOrigin, startTime]() mutable {
            if (RefPtr protectedThis = weakThis)
                protectedThis->originImportComplete(topOrigin, startTime);
        });

        for (auto&& data : borrow(result.value()))
            protectedThis->addRegistrationFromStore(WTF::move(data), [callbackAggregator] { });
    });
}

void SWServer::addRegistrationFromStore(ServiceWorkerContextData&& data, CompletionHandler<void()>&& completionHandler)
{
    RELEASE_ASSERT(isMainThread());

    ASSERT(!m_scopeToRegistrationMap.contains(data.registration.key));

    LOG_WITH_STREAM(ServiceWorker, stream << "Adding registration from store for "_s << data.registration.key.loggingString());

    auto registrationKey = data.registration.key;
    auto registrableDomain = WebCore::RegistrableDomain(registrationKey.topOrigin());
    validateRegistrationDomain(registrableDomain, ServiceWorkerJobType::Register, m_scopeToRegistrationMap.contains(registrationKey), [weakThis = WeakPtr { *this }, data = WTF::move(data), completionHandler = WTF::move(completionHandler)] (bool isValid) mutable {
        RELEASE_ASSERT(isMainThread());
        RefPtr protectedThis = weakThis.get();
        if (!protectedThis)
            return completionHandler();
        if (protectedThis->m_hasServiceWorkerEntitlement || isValid) {
            Ref registration = SWServerRegistration::create(*protectedThis, data.registration.key, data.registration.updateViaCache, data.registration.scopeURL, data.scriptURL, data.serviceWorkerPageIdentifier, WTF::move(data.navigationPreloadState));
            registration->setLastUpdateTime(data.registration.lastUpdateTime);
            protectedThis->addRegistration(registration.copyRef());

            Ref worker = SWServerWorker::create(*protectedThis, registration, data.scriptURL, data.script, data.certificateInfo, data.contentSecurityPolicy, data.crossOriginEmbedderPolicy, data.ipAddressSpace, WTF::move(data.referrerPolicy), data.workerType, data.serviceWorkerIdentifier, WTF::move(data.scriptResourceMap), WTF::move(data.routes));
            worker->setNeedsScriptLoading();
            registration->updateRegistrationState(ServiceWorkerRegistrationState::Active, worker.ptr());
            worker->setState(ServiceWorkerState::Activated);
        }
        completionHandler();
    });
}

void SWServer::loadWorkerScripts(const SWServerWorker& worker, CompletionHandler<void(bool)>&& callback)
{
    RefPtr store = m_registrationStore;
    if (!store) {
        callback(false);
        return;
    }

    auto result = m_loadingScriptCallbacks.ensure(worker.identifier(), [] {
        return Vector<CompletionHandler<void(bool)>>();
    });
    result.iterator->value.append(WTF::move(callback));
    if (!result.isNewEntry)
        return;

    store->retrieveWorkerScripts(worker.identifier(), worker.registrationKey(), worker.scriptURL(), worker.importedScriptURLs(),
        [weakThis = WeakPtr { *this }, workerIdentifier = worker.identifier()](auto&& result) mutable {
            RefPtr protectedThis = weakThis;
            if (!protectedThis)
                return;

            auto callbacks = protectedThis->m_loadingScriptCallbacks.take(workerIdentifier);
            bool success = !!result;
            auto scope = makeScopeExit([&] {
                for (auto& callback : borrow(callbacks))
                    callback(success);
            });

            RefPtr worker = protectedThis->workerByID(workerIdentifier);
            if (!worker)
                return;

            if (!success) {
                if (RefPtr registration = worker->registration()) {
                    RELEASE_LOG_ERROR(ServiceWorker, "Unregistering registration %" PRIu64 " due to worker script retrieval failure", registration->identifier().toUInt64());
                    auto contextIdentifier = ServiceWorkerIdentifier::generate();
                    ServiceWorkerJobDataIdentifier jobIdentifier { Process::identifier(), ServiceWorkerJobIdentifier::generate() };
                    protectedThis->scheduleUnregisterJob(jobIdentifier, *registration, contextIdentifier, registration->scriptURL());
                }
                worker->didFailToLoadWorkerScripts();
                return;
            }

            worker->setWorkerScripts(WTF::move(result->mainScript), WTF::move(result->importedScripts));
        });
}

void SWServer::didSaveWorkerScriptsToDisk(ServiceWorkerIdentifier serviceWorkerIdentifier, ScriptBuffer&& mainScript, MemoryCompactRobinHoodHashMap<URL, ScriptBuffer>&& importedScripts)
{
    if (RefPtr worker = workerByID(serviceWorkerIdentifier))
        worker->didSaveScriptsToDisk(WTF::move(mainScript), WTF::move(importedScripts));
}

void SWServer::addRegistration(Ref<SWServerRegistration>&& registrationMoveIn)
{
    Ref registration = WTF::move(registrationMoveIn);
    LOG_WITH_STREAM(ServiceWorker, stream << "Adding registration live for "_s << registration->key().loggingString());

    if (!m_scopeToRegistrationMap.contains(registration->key()) && !allowLoopbackIPAddress(registration->key().topOrigin().host()))
        m_uniqueRegistrationCount++;

    if (registration->serviceWorkerPageIdentifier())
        m_serviceWorkerPageIdentifierToRegistrationMap.add(*registration->serviceWorkerPageIdentifier(), registration.get());

    m_originStore->add(registration->key().topOrigin());
    auto registrationID = registration->identifier();
    ASSERT(!m_scopeToRegistrationMap.contains(registration->key()));
    m_scopeToRegistrationMap.set(registration->key(), registration.get());
    auto addResult1 = m_registrations.add(registrationID, WTF::move(registration));
    ASSERT_UNUSED(addResult1, addResult1.isNewEntry);
}

void SWServer::removeRegistration(ServiceWorkerRegistrationIdentifier registrationID)
{
    RefPtr registration = m_registrations.take(registrationID);
    ASSERT(registration);

    if (registration->serviceWorkerPageIdentifier())
        m_serviceWorkerPageIdentifierToRegistrationMap.remove(*registration->serviceWorkerPageIdentifier());
    
    auto it = m_scopeToRegistrationMap.find(registration->key());
    if (it != m_scopeToRegistrationMap.end() && it->value.ptr() == registration.get()) {
        m_scopeToRegistrationMap.remove(it);
        if (!SecurityOrigin::isLocalHostOrLoopbackIPAddress(registration->key().topOrigin().host()))
            m_uniqueRegistrationCount--;
    }

    m_originStore->remove(registration->key().topOrigin());
    if (RefPtr store = m_registrationStore)
        store->removeRegistration(registration->key());

    protect(backgroundFetchEngine())->remove(*registration);
}

void SWServer::didReconnectServiceWorkerPage(SWServerRegistration& registration, ScriptExecutionContextIdentifier newServiceWorkerPageIdentifier)
{
    if (auto previousIdentifier = registration.serviceWorkerPageIdentifier())
        m_serviceWorkerPageIdentifierToRegistrationMap.remove(*previousIdentifier);

    registration.setServiceWorkerPageIdentifier(newServiceWorkerPageIdentifier);
    m_serviceWorkerPageIdentifierToRegistrationMap.add(newServiceWorkerPageIdentifier, registration);

    replaceContextConnectionIfNotInServiceWorkerPageProcess(registration, newServiceWorkerPageIdentifier);
}

void SWServer::replaceContextConnectionIfNotInServiceWorkerPageProcess(SWServerRegistration& registration, ScriptExecutionContextIdentifier serviceWorkerPageIdentifier)
{
    // A worker backed by a service worker page only gets that page's bindings (e.g. the Web Extension APIs a
    // background service worker needs) if it runs in the same process as the page, since the page is found through
    // a per-process map. The context connection for a domain outlives its service worker page whenever the domain
    // still has other clients, and the page can come back in a different process than the one that connection is
    // in, so replace a connection that can no longer reach the page.
    Site site { registration.key().topOrigin() };
    auto serviceWorkerPageProcessIdentifier = serviceWorkerPageIdentifier.processIdentifier();

    Vector<Ref<SWServerToContextConnection>> connectionsToReplace;
    forEachContextConnectionForRegistrableDomain(site.domain(), [&](auto& connection) {
        if (connection.webProcessIdentifier() != serviceWorkerPageProcessIdentifier)
            connectionsToReplace.append(Ref { connection });
    });

    for (Ref connection : connectionsToReplace) {
        RELEASE_LOG(ServiceWorker, "SWServer::replaceContextConnectionIfNotInServiceWorkerPageProcess: replacing context connection %" PRIu64 " for registration %" PRIu64 " because its process no longer hosts the service worker page", connection->identifier().toUInt64(), registration.identifier().toUInt64());

        removeContextConnection(connection, serviceWorkerPageIdentifier);
        connection->connectionIsNoLongerNeeded();
    }
}

void SWServer::getRegistrations(const SecurityOriginData& topOrigin, const URL& clientURL, CompletionHandler<void(Vector<ServiceWorkerRegistrationData>&&)>&& callback)
{
    importRegistrationsForOrigin(topOrigin, [weakThis = WeakPtr { *this }, topOrigin, clientURL, callback = WTF::move(callback)]() mutable {
        RefPtr protectedThis = weakThis;
        if (!protectedThis)
            return callback({ });

        Vector<Ref<SWServerRegistration>> matchingRegistrations;
        for (auto& item : protectedThis->m_scopeToRegistrationMap) {
            if (item.key.originIsMatching(topOrigin, clientURL)) {
                Ref registration = item.value.get();
                matchingRegistrations.append(WTF::move(registration));
            }
        }
        // The specification mandates that registrations are returned in the insertion order.
        std::ranges::sort(matchingRegistrations, [](auto& a, auto& b) {
            return a->creationTime() < b->creationTime();
        });
        callback(matchingRegistrations.map([](auto& registration) {
            return registration->data();
        }));
    });
}

void SWServer::storeRegistrationsOnDisk(CompletionHandler<void()>&& completionHandler)
{
    RefPtr store = m_registrationStore;
    if (!store)
        return completionHandler();

    store->closeFiles(WTF::move(completionHandler));
}

void SWServer::clearAll(CompletionHandler<void()>&& completionHandler)
{
    RELEASE_LOG(ServiceWorker, "SWServer::clearAll: Clearing all registrations");

    // No need to import all origins first: store->clearAll() below wipes the entire database,
    // and in-flight store callbacks discard their stale results (see importRegistrationsForOrigin).
    m_jobQueues.clear();
    while (!m_registrations.isEmpty())
        Ref { m_registrations.begin()->value }->clear();
    m_pendingContextDatas.clear();
    m_originStore->clearAll();
    m_importedTopOrigins.clear();
    m_originsYetToBeImported.clear();
    m_originListImportComplete = true;
    ++m_clearAllCounter;

    fireAllOriginImportCallbacks();

    RefPtr store = m_registrationStore;
    if (!store)
        return completionHandler();

    store->clearAll(WTF::move(completionHandler));
}

void SWServer::clear(const SecurityOriginData& securityOrigin, CompletionHandler<void()>&& completionHandler)
{
    clearInternal(securityOrigin, [securityOrigin](auto& key) {
        return key.relatesToOrigin(securityOrigin);
    }, WTF::move(completionHandler));
}

void SWServer::clear(const ClientOrigin& origin, CompletionHandler<void()>&& completionHandler)
{
    clearInternal(origin.topOrigin, [origin](auto& key) {
        return key.topOrigin() == origin.topOrigin && origin.clientOrigin == SecurityOriginData::fromURL(key.scope());
    }, WTF::move(completionHandler));
}

void SWServer::clearInternal(const SecurityOriginData& topOrigin, Function<bool(const ServiceWorkerRegistrationKey&)>&& matches, CompletionHandler<void()>&& completionHandler)
{
    // FIXME: We should clear registrations directly in the store by origin instead of importing them into memory first.
    importRegistrationsForOrigin(topOrigin, [weakThis = WeakPtr { *this }, matches = WTF::move(matches), completionHandler = WTF::move(completionHandler)]() mutable {
        RefPtr protectedThis = weakThis;
        if (!protectedThis)
            return completionHandler();

        protectedThis->m_jobQueues.removeIf([&](auto& keyAndValue) {
            return matches(keyAndValue.key);
        });

        Vector<Ref<SWServerRegistration>> registrationsToRemove;
        for (Ref registration : protectedThis->m_registrations.values()) {
            if (matches(registration->key()))
                registrationsToRemove.append(registration.get());
        }

        for (auto& contextDatas : protectedThis->m_pendingContextDatas.values()) {
            contextDatas.removeAllMatching([&](auto& contextData) {
                return matches(contextData.registration.key);
            });
        }

        if (registrationsToRemove.isEmpty()) {
            completionHandler();
            return;
        }

        // Calling SWServerRegistration::clear() takes care of updating m_registrations, m_originStore and m_registrationStore.
        for (auto& registration : borrow(registrationsToRemove))
            registration->clear(); // Will destroy the registration.

        RefPtr store = protectedThis->m_registrationStore;
        if (!store)
            return completionHandler();

        store->flushChanges(WTF::move(completionHandler));
    });
}

void SWServer::Connection::finishFetchingScriptInServer(const ServiceWorkerJobDataIdentifier& jobDataIdentifier, const ServiceWorkerRegistrationKey& registrationKey, WorkerFetchResult&& result)
{
    if (RefPtr server = m_server.get())
        server->scriptFetchFinished(jobDataIdentifier, registrationKey, m_identifier, WTF::move(result));
}

void SWServer::Connection::didResolveRegistrationPromise(const ServiceWorkerRegistrationKey& key)
{
    if (RefPtr server = m_server.get())
        server->didResolveRegistrationPromise(this, key);
}

void SWServer::Connection::doRegistrationMatching(const SecurityOriginData& topOrigin, const URL& clientURL, CompletionHandler<void(std::optional<ServiceWorkerRegistrationData>&&)>&& callback)
{
    RefPtr server = m_server.get();
    if (!server)
        return callback({ });

    server->importRegistrationsForOrigin(topOrigin, [weakThis = WeakPtr { *this }, topOrigin, clientURL, callback = WTF::move(callback)]() mutable {
        RefPtr protectedThis = weakThis;
        if (!protectedThis)
            return callback({ });
        if (RefPtr server = protectedThis->m_server.get()) {
            if (RefPtr registration = server->doRegistrationMatchingSync(topOrigin, clientURL))
                return callback(registration->data());
        }
        callback({ });
    });
}

void SWServer::Connection::addServiceWorkerRegistrationInServer(ServiceWorkerRegistrationIdentifier identifier)
{
    if (RefPtr server = m_server.get())
        server->addClientServiceWorkerRegistration(*this, identifier);
}

void SWServer::Connection::removeServiceWorkerRegistrationInServer(ServiceWorkerRegistrationIdentifier identifier)
{
    if (RefPtr server = m_server.get())
        server->removeClientServiceWorkerRegistration(*this, identifier);
}

void SWServer::Connection::registerServiceWorkerInServer(ServiceWorkerIdentifier identifier)
{
    if (RefPtr server = m_server.get())
        server->registerServiceWorkerConnection(*this, identifier);
}

void SWServer::Connection::unregisterServiceWorkerInServer(ServiceWorkerIdentifier identifier)
{
    if (RefPtr server = m_server.get())
        server->unregisterServiceWorkerConnection(*this, identifier);
}

SWServer::SWServer(SWServerDelegate& delegate, UniqueRef<SWOriginStore>&& originStore, bool processTerminationDelayEnabled, String&& registrationDatabaseDirectory, PAL::SessionID sessionID, bool shouldRunServiceWorkersOnMainThreadForTesting, bool hasServiceWorkerEntitlement, std::optional<unsigned> overrideServiceWorkerRegistrationCountTestingValue, ServiceWorkerIsInspectable inspectable)
    : m_delegate(delegate)
    , m_originStore(WTF::move(originStore))
    , m_sessionID(sessionID)
    , m_isProcessTerminationDelayEnabled(processTerminationDelayEnabled)
    , m_shouldRunServiceWorkersOnMainThreadForTesting(shouldRunServiceWorkersOnMainThreadForTesting)
    , m_hasServiceWorkerEntitlement(hasServiceWorkerEntitlement)
    , m_overrideServiceWorkerRegistrationCountTestingValue(overrideServiceWorkerRegistrationCountTestingValue)
    , m_isInspectable(inspectable)
{
    RELEASE_LOG_IF(registrationDatabaseDirectory.isEmpty(), ServiceWorker, "No path to store the service worker registrations");

    if (RefPtr store = delegate.createRegistrationStore(*this)) {
        lazyInitialize(m_registrationStore, Ref { *store });
        // Only import the list of origins that have registrations, not the full registration data.
        // This is lightweight and sufficient for getOriginsWithRegistrations() to work immediately.
        // Full registrations are imported lazily per origin on first use (see importRegistrationsForOrigin).
        auto startTime = MonotonicTime::now();
        store->importOriginList([weakThis = WeakPtr { *this }, startTime](auto&& result) mutable {
            RefPtr protectedThis = weakThis;
            if (!protectedThis)
                return;

            // Discard stale results if clearAll() already ran.
            if (result && !protectedThis->m_originListImportComplete) {
                for (auto& origin : result.value())
                    protectedThis->m_originStore->add(origin.topOrigin);
                auto originCount = result->size();
                protectedThis->m_originsYetToBeImported = WTF::move(*result);
#if !RELEASE_LOG_DISABLED
                auto elapsed = MonotonicTime::now() - startTime;
                RELEASE_LOG(ServiceWorker, "SWServer: Imported origin list with %u top origins in %.0f ms", originCount, elapsed.milliseconds());
#else
                UNUSED_PARAM(startTime);
                UNUSED_PARAM(originCount);
#endif
            }
            protectedThis->m_originListImportComplete = true;
            protectedThis->m_originStore->importComplete();
            protectedThis->performGetOriginsWithRegistrationsCallbacks();
        });
    } else
        m_originStore->importComplete();

    UNUSED_PARAM(registrationDatabaseDirectory);
}

unsigned SWServer::maxRegistrationCount()
{
    if (m_overrideServiceWorkerRegistrationCountTestingValue)
        return *m_overrideServiceWorkerRegistrationCountTestingValue;

    return defaultMaxRegistrationCount;
}

bool SWServer::allowLoopbackIPAddress(const String& domain)
{
    if (!SecurityOrigin::isLocalHostOrLoopbackIPAddress(domain))
        return false;

    if (m_overrideServiceWorkerRegistrationCountTestingValue)
        return false;

    return true;
}

void SWServer::validateRegistrationDomain(WebCore::RegistrableDomain domain, ServiceWorkerJobType type, bool isRegisteredDomain, CompletionHandler<void(bool)>&& completionHandler)
{
    bool jobTypeAllowed = type != ServiceWorkerJobType::Register || isRegisteredDomain;
    if (m_hasServiceWorkerEntitlement || m_hasReceivedAppBoundDomains) {
        completionHandler(allowLoopbackIPAddress(domain.string()) || jobTypeAllowed || (m_appBoundDomains.contains(domain) && m_uniqueRegistrationCount < maxRegistrationCount()));
        return;
    }

    protect(*m_delegate)->appBoundDomains([weakThis = WeakPtr { *this }, domain = WTF::move(domain), jobTypeAllowed, completionHandler = WTF::move(completionHandler)](HashSet<RegistrableDomain>&& appBoundDomains) mutable {
        RefPtr protectedThis = weakThis.get();
        if (!protectedThis)
            return completionHandler(false);
        protectedThis->m_hasReceivedAppBoundDomains = true;
        protectedThis->m_appBoundDomains = WTF::move(appBoundDomains);
        completionHandler(protectedThis->allowLoopbackIPAddress(domain.string()) || jobTypeAllowed || (protectedThis->m_appBoundDomains.contains(domain) && protectedThis->m_uniqueRegistrationCount < protectedThis->maxRegistrationCount()));
    });
}

// https://w3c.github.io/ServiceWorker/#schedule-job-algorithm
void SWServer::scheduleJob(ServiceWorkerJobData&& jobData)
{
    auto topOrigin = jobData.topOrigin;
    importRegistrationsForOrigin(topOrigin, [weakThis = WeakPtr { *this }, jobData = WTF::move(jobData)]() mutable {
        RefPtr protectedThis = weakThis;
        if (!protectedThis)
            return;

        ASSERT(protectedThis->m_connections.contains(jobData.connectionIdentifier()) || jobData.connectionIdentifier() == Process::identifier());

        auto registrationKey = jobData.registrationKey();
        protectedThis->validateRegistrationDomain(WebCore::RegistrableDomain(jobData.topOrigin), jobData.type, protectedThis->m_scopeToRegistrationMap.contains(registrationKey), [weakThis = WTF::move(weakThis), jobData = WTF::move(jobData)] (bool isValid) mutable {
            RefPtr protectedThis = weakThis.get();
            if (!protectedThis)
                return;
            if (protectedThis->m_hasServiceWorkerEntitlement || isValid) {
                CheckedRef jobQueue = *protectedThis->m_jobQueues.ensure(jobData.registrationKey(), [&] {
                    return makeUnique<SWServerJobQueue>(*protectedThis, jobData.registrationKey());
                }).iterator->value;

                if (!jobQueue->size()) {
                    jobQueue->enqueueJob(WTF::move(jobData));
                    jobQueue->runNextJob();
                    return;
                }
                if (jobData.isEquivalent(jobQueue->lastJob().data())) {
                    // FIXME: Per the spec, check if this job is equivalent to the last job on the queue.
                    // If it is, stack it along with that job. For now, we just make sure to not call soft-update too often.
                    if (jobData.type == ServiceWorkerJobType::Update && jobData.connectionIdentifier() == Process::identifier())
                        return;
                }
                jobQueue->enqueueJob(WTF::move(jobData));
                if (jobQueue->size() == 1)
                    jobQueue->runNextJob();
            } else
                protectedThis->rejectJob(jobData, { ExceptionCode::TypeError, "Job rejected for non app-bound domain"_s });
        });
    });
}

void SWServer::scheduleUnregisterJob(ServiceWorkerJobDataIdentifier jobDataIdentifier, SWServerRegistration& registration, ServiceWorkerOrClientIdentifier contextIdentifier, URL&& clientCreationURL)
{
    ServiceWorkerJobData jobData { jobDataIdentifier, contextIdentifier };
    jobData.clientCreationURL = WTF::move(clientCreationURL);
    jobData.topOrigin = registration.data().key.topOrigin();
    jobData.type = ServiceWorkerJobType::Unregister;
    jobData.scopeURL = registration.data().scopeURL;

    scheduleJob(WTF::move(jobData));
}

void SWServer::rejectJob(const ServiceWorkerJobData& jobData, const ExceptionData& exceptionData)
{
    LOG_WITH_STREAM(ServiceWorker, stream << "Rejected ServiceWorker job "_s << jobData.identifier().loggingString() << " in server"_s);
    RefPtr connection = m_connections.get(jobData.connectionIdentifier());
    if (!connection)
        return;

    connection->rejectJobInClient(jobData.identifier().jobIdentifier, exceptionData);
}

void SWServer::resolveRegistrationJob(const ServiceWorkerJobData& jobData, const ServiceWorkerRegistrationData& registrationData, ShouldNotifyWhenResolved shouldNotifyWhenResolved)
{
    LOG_WITH_STREAM(ServiceWorker, stream << "Resolved ServiceWorker job "_s << jobData.identifier().loggingString() << " in server with registration "_s << registrationData.identifier.loggingString());
    RefPtr connection = m_connections.get(jobData.connectionIdentifier());
    if (!connection) {
        if (shouldNotifyWhenResolved == ShouldNotifyWhenResolved::Yes && jobData.connectionIdentifier() == Process::identifier())
            didResolveRegistrationPromise(nullptr, registrationData.key);
        return;
    }

    connection->resolveRegistrationJobInClient(jobData.identifier().jobIdentifier, registrationData, shouldNotifyWhenResolved);
}

void SWServer::resolveUnregistrationJob(const ServiceWorkerJobData& jobData, const ServiceWorkerRegistrationKey& registrationKey, bool unregistrationResult)
{
    RefPtr connection = m_connections.get(jobData.connectionIdentifier());
    if (!connection)
        return;

    connection->resolveUnregistrationJobInClient(jobData.identifier().jobIdentifier, registrationKey, unregistrationResult);
}

static void addFetchMetadataHeaders(ResourceRequest& request, const SecurityOrigin& scriptOrigin, ASCIILiteral destination, ASCIILiteral mode)
{
    Ref requestOrigin = SecurityOrigin::create(request.url());
    ASSERT(requestOrigin->isPotentiallyTrustworthy());

    auto site = [&]() -> ASCIILiteral {
        if (scriptOrigin.isSameOriginAs(requestOrigin))
            return "same-origin"_s;
        if (scriptOrigin.isSameSiteAs(requestOrigin))
            return "same-site"_s;
        return "cross-site"_s;
    }();

    request.setHTTPHeaderField(HTTPHeaderName::SecFetchDest, destination);
    request.setHTTPHeaderField(HTTPHeaderName::SecFetchMode, mode);
    request.setHTTPHeaderField(HTTPHeaderName::SecFetchSite, site);
}

ResourceRequest SWServer::createScriptRequest(const URL& url, const ServiceWorkerJobData& jobData, SWServerRegistration& registration, IsMainScript isMainScript)
{
    ResourceRequest request { URL { url } };

    auto topOrigin = jobData.topOrigin.securityOrigin();
    auto origin = SecurityOrigin::create(jobData.scriptURL);

    request.setShouldBlockThirdPartyStorage(jobData.shouldBlockThirdPartyStorage);
    request.setAllowCookies(true);
    request.setFirstPartyForCookies(topOrigin->toURL());

    request.setHTTPHeaderField(HTTPHeaderName::Origin, origin->toString());
    request.setHTTPReferrer(SecurityPolicy::referrerToOriginString(jobData.scriptURL));
    request.setHTTPUserAgent(serviceWorkerClientUserAgent(ClientOrigin { jobData.topOrigin, SecurityOrigin::create(jobData.scriptURL)->data() }));
    request.setInternalPriority(ResourceLoadPriority::Low);
    request.setIsAppInitiated(registration.isAppInitiated());

    if (isMainScript == IsMainScript::Yes) {
        request.setHTTPHeaderField(HTTPHeaderName::ServiceWorker, "script"_s);
        addFetchMetadataHeaders(request, origin, "serviceworker"_s, "same-origin"_s);
    } else if (jobData.workerType == WorkerType::Module)
        addFetchMetadataHeaders(request, origin, "serviceworker"_s, "cors"_s);
    else
        addFetchMetadataHeaders(request, origin, "script"_s, "no-cors"_s);

    return request;
}

void SWServer::startScriptFetch(const ServiceWorkerJobData& jobData, SWServerRegistration& registration)
{
    LOG_WITH_STREAM(ServiceWorker, stream << "Server issuing startScriptFetch for current job "_s << jobData.identifier().loggingString() << " in client"_s);

    // Set request's cache mode to "no-cache" if any of the following are true:
    // - registration's update via cache mode is not "all".
    // - job's force bypass cache flag is set.
    // - newestWorker is not null, and registration's last update check time is not null and the time difference in seconds calculated by the
    //   current time minus registration's last update check time is greater than 86400.
    bool shouldRefreshCache = registration.updateViaCache() != ServiceWorkerUpdateViaCache::All || (registration.getNewestWorker() && registration.isStale());

    RefPtr connection = m_connections.get(jobData.connectionIdentifier());
    if (connection) {
        connection->startScriptFetchInClient(jobData.identifier().jobIdentifier, jobData.registrationKey(), shouldRefreshCache ? FetchOptions::Cache::NoCache : FetchOptions::Cache::Default);
        return;
    }
    if (jobData.connectionIdentifier() == Process::identifier()) {
        ASSERT(jobData.type == ServiceWorkerJobType::Update);
        // This is a soft-update job, create directly a network load to fetch the script.
        auto request = createScriptRequest(jobData.scriptURL, jobData, registration, IsMainScript::Yes);
        protect(*m_delegate)->softUpdate(ServiceWorkerJobData { jobData }, shouldRefreshCache, WTF::move(request), [weakThis = WeakPtr { *this }, jobDataIdentifier = jobData.identifier(), registrationKey = jobData.registrationKey()](WorkerFetchResult&& result) {
            std::optional<ProcessIdentifier> requestingProcessIdentifier;
            if (RefPtr protectedThis = weakThis.get())
                protectedThis->scriptFetchFinished(jobDataIdentifier, registrationKey, requestingProcessIdentifier, WTF::move(result));
        });
        return;
    }
    ASSERT_WITH_MESSAGE(connection, "If the connection was lost, this job should have been cancelled");
}

class RefreshImportedScriptsHandler : public RefCounted<RefreshImportedScriptsHandler> {
public:
    using Callback = CompletionHandler<void(Vector<std::pair<URL, ScriptBuffer>>&&)>;
    static Ref<RefreshImportedScriptsHandler> create(size_t expectedItems, Callback&& callback) { return adoptRef(*new RefreshImportedScriptsHandler(expectedItems, WTF::move(callback))); }

    void add(const URL& url, WorkerFetchResult&& result)
    {
        if (result.error.isNull())
            m_scripts.append(std::make_pair(url, WTF::move(result.script)));

        if (!--m_remainingItems)
            m_callback(std::exchange(m_scripts, { }));
    }

private:
    RefreshImportedScriptsHandler(size_t expectedItems, Callback&& callback)
        : m_remainingItems(expectedItems)
        , m_callback(WTF::move(callback))
    {
    }

    size_t m_remainingItems;
    Callback m_callback;
    Vector<std::pair<URL, ScriptBuffer>> m_scripts;
};

void SWServer::scriptFetchFinished(const ServiceWorkerJobDataIdentifier& jobDataIdentifier, const ServiceWorkerRegistrationKey& registrationKey, const std::optional<ProcessIdentifier>& requestingProcessIdentifier, WorkerFetchResult&& result)
{
    LOG_WITH_STREAM(ServiceWorker, stream << "Server handling scriptFetchFinished for current job "_s << jobDataIdentifier.loggingString() << " in client"_s);

    ASSERT(m_connections.contains(jobDataIdentifier.connectionIdentifier) || jobDataIdentifier.connectionIdentifier == Process::identifier());

    if (CheckedPtr jobQueue = m_jobQueues.get(registrationKey))
        jobQueue->scriptFetchFinished(jobDataIdentifier, requestingProcessIdentifier, WTF::move(result));
}

void SWServer::refreshImportedScripts(const ServiceWorkerJobData& jobData, SWServerRegistration& registration, const Vector<URL>& urls, const std::optional<ProcessIdentifier>& requestingProcessIdentifier)
{
    RefreshImportedScriptsHandler::Callback callback = [weakThis = WeakPtr { *this }, jobDataIdentifier = jobData.identifier(), registrationKey = jobData.registrationKey(), rpi = requestingProcessIdentifier](auto&& scripts) {
        if (RefPtr protectedThis = weakThis.get())
            protectedThis->refreshImportedScriptsFinished(jobDataIdentifier, registrationKey, scripts, rpi);
    };
    bool shouldRefreshCache = registration.updateViaCache() == ServiceWorkerUpdateViaCache::None || (registration.getNewestWorker() && registration.isStale());
    auto handler = RefreshImportedScriptsHandler::create(urls.size(), WTF::move(callback));
    CheckedRef delegate = *m_delegate;
    for (auto& url : borrow(urls)) {
        delegate->softUpdate(ServiceWorkerJobData { jobData }, shouldRefreshCache, createScriptRequest(url, jobData, registration, IsMainScript::No), [handler, url, size = urls.size()](WorkerFetchResult&& result) {
            handler->add(url, WTF::move(result));
        });
    }
}

void SWServer::refreshImportedScriptsFinished(const ServiceWorkerJobDataIdentifier& jobDataIdentifier, const ServiceWorkerRegistrationKey& registrationKey, const Vector<std::pair<URL, ScriptBuffer>>& scripts, const std::optional<ProcessIdentifier>& requestingProcessIdentifier)
{
    if (CheckedPtr jobQueue = m_jobQueues.get(registrationKey))
        jobQueue->importedScriptsFetchFinished(jobDataIdentifier, scripts, requestingProcessIdentifier);
}

void SWServer::scriptContextFailedToStart(const std::optional<ServiceWorkerJobDataIdentifier>& jobDataIdentifier, SWServerWorker& worker, const String& message)
{
    if (!jobDataIdentifier)
        return;

    RELEASE_LOG_ERROR(ServiceWorker, "%p - SWServer::scriptContextFailedToStart: Failed to start SW for job %s, error: %s", this, jobDataIdentifier->loggingString(), message);

    CheckedPtr jobQueue = m_jobQueues.get(worker.registrationKey());
    if (!jobQueue || !jobQueue->isCurrentlyProcessingJob(*jobDataIdentifier)) {
        // The job which started this worker has been canceled, terminate this worker.
        terminatePreinstallationWorker(worker);
        return;
    }
    jobQueue->scriptContextFailedToStart(*jobDataIdentifier, worker.identifier(), message);
}

void SWServer::scriptContextStarted(const std::optional<ServiceWorkerJobDataIdentifier>& jobDataIdentifier, SWServerWorker& worker)
{
    if (!jobDataIdentifier)
        return;

    CheckedPtr jobQueue = m_jobQueues.get(worker.registrationKey());
    if (!jobQueue || !jobQueue->isCurrentlyProcessingJob(*jobDataIdentifier)) {
        // The job which started this worker has been canceled, terminate this worker.
        terminatePreinstallationWorker(worker);
        return;
    }
    jobQueue->scriptContextStarted(*jobDataIdentifier, worker.identifier());
}

void SWServer::terminatePreinstallationWorker(SWServerWorker& worker)
{
    worker.terminate();
    RefPtr registration = worker.registration();
    if (registration && registration->preInstallationWorker() == &worker)
        registration->setPreInstallationWorker(nullptr);
}

void SWServer::didFinishInstall(const std::optional<ServiceWorkerJobDataIdentifier>& jobDataIdentifier, SWServerWorker& worker, bool wasSuccessful)
{
    RELEASE_LOG(ServiceWorker, "%p - SWServer::didFinishInstall: Finished install for service worker %" PRIu64 ", success is %d", this, worker.identifier().toUInt64(), wasSuccessful);

    if (!jobDataIdentifier)
        return;

    if (wasSuccessful)
        storeRegistrationForWorkerIfNecessary(worker);

    if (CheckedPtr jobQueue = m_jobQueues.get(worker.registrationKey()))
        jobQueue->didFinishInstall(*jobDataIdentifier, worker, wasSuccessful);
}

void SWServer::didFinishActivation(SWServerWorker& worker)
{
    RELEASE_LOG(ServiceWorker, "%p - SWServer::didFinishActivation: Finished activation for service worker %" PRIu64, this, worker.identifier().toUInt64());

    if (RefPtr registration = worker.registration())
        registration->didFinishActivation(worker.identifier());
}

void SWServer::storeRegistrationForWorkerIfNecessary(SWServerWorker& worker)
{
    RELEASE_LOG(ServiceWorker, "%p - SWServer::storeRegistrationForWorkerIfNecessary: service worker %" PRIu64, this, worker.identifier().toUInt64());

    if (!worker.shouldPersistToDisk()) {
        RELEASE_LOG(ServiceWorker, "%p - SWServer::storeRegistrationForWorkerIfNecessary: Not saving service worker %" PRIu64 " to disk since it is backing a browser extension", this, worker.identifier().toUInt64());
        return;
    }

    if (RefPtr store = m_registrationStore)
        store->updateRegistration(worker.contextData());
}

// https://w3c.github.io/ServiceWorker/#clients-getall
void SWServer::matchAll(SWServerWorker& worker, const ServiceWorkerClientQueryOptions& options, ServiceWorkerClientsMatchAllCallback&& callback)
{
    // FIXME: Support reserved client filtering.
    // FIXME: Support WindowClient additional properties.

    Vector<ServiceWorkerClientData> matchingClients;
    forEachClientForOrigin(worker.origin(), [&](auto& clientData) {
        // If client’s execution ready flag is unset, continue.
        if (m_clientsToBeCreatedById.contains(clientData.identifier))
            return;

        // The worker's own hosting page (e.g. an extension's service worker page) is an implementation
        // detail, not a real client, and should not be exposed to matchAll().
        if (worker.serviceWorkerPageIdentifier() == clientData.identifier)
            return;

        if (!options.includeUncontrolled) {
            auto registrationIdentifier = m_clientToControllingRegistration.get(clientData.identifier);
            if (worker.data().registrationIdentifier != registrationIdentifier)
                return;
            if (&worker != this->activeWorkerFromRegistrationID(worker.data().registrationIdentifier))
                return;
        }
        if (options.type != ServiceWorkerClientType::All && options.type != clientData.type)
            return;
        matchingClients.append(clientData);
    });
    callback(WTF::move(matchingClients));
}

template<typename ClientDataType, typename ClientsByIDType>
void forEachClientForOriginImpl(const Vector<ScriptExecutionContextIdentifier>& identifiers, ClientsByIDType& clientsById, NOESCAPE const Function<void(ClientDataType&)>& apply)
{
    for (auto& clientIdentifier : borrow(identifiers)) {
        if (auto clientIterator = clientsById.find(clientIdentifier); clientIterator != clientsById.end())
            apply(clientIterator->value);
        else
            RELEASE_LOG_ERROR(ServiceWorker, "SWServer::forEachClientForOriginImpl: Unable to find identifier=%" PUBLIC_LOG_STRING " in map", clientIdentifier.toString());
    }
}

void SWServer::forEachClientForOrigin(const ClientOrigin& origin, NOESCAPE const Function<void(const ServiceWorkerClientData&)>& apply) const
{
    auto iterator = m_clientIdentifiersPerOrigin.find(origin);
    if (iterator != m_clientIdentifiersPerOrigin.end())
        forEachClientForOriginImpl(iterator->value.identifiers, m_clientsById, apply);
}

void SWServer::forEachClientForOrigin(const ClientOrigin& origin, NOESCAPE const Function<void(ServiceWorkerClientData&)>& apply)
{
    auto iterator = m_clientIdentifiersPerOrigin.find(origin);
    if (iterator != m_clientIdentifiersPerOrigin.end())
        forEachClientForOriginImpl(iterator->value.identifiers, m_clientsById, apply);
}

std::optional<ExceptionData> SWServer::claim(SWServerWorker& worker)
{
    RefPtr registration = worker.registration();
    if (!registration || &worker != registration->activeWorker())
        return ExceptionData { ExceptionCode::InvalidStateError, "Service worker is not active"_s };

    auto& origin = worker.origin();
    forEachClientForOrigin(origin, [&](auto& clientData) {
        // FIXME: The specification currently doesn't deal properly via Blob URL clients.
        // https://github.com/w3c/ServiceWorker/issues/1554
        URL& clientURLForRegistrationMatching = clientData.url;
        if (clientURLForRegistrationMatching.protocolIsBlob() && clientData.ownerURL.isValid())
            clientURLForRegistrationMatching = clientData.ownerURL;

        if (doRegistrationMatchingSync(origin.topOrigin, clientURLForRegistrationMatching) != registration.get())
            return;

        auto result = m_clientToControllingRegistration.add(clientData.identifier, registration->identifier());
        if (!result.isNewEntry) {
            auto previousIdentifier = result.iterator->value;
            if (previousIdentifier == registration->identifier())
                return;
            result.iterator->value = registration->identifier();
            if (RefPtr controllingRegistration = m_registrations.get(previousIdentifier))
                controllingRegistration->removeClientUsingRegistration(clientData.identifier); // May destroy the registration.
        }
        registration->controlClient(clientData.identifier);
    });
    return { };
}

void SWServer::didResolveRegistrationPromise(Connection* connection, const ServiceWorkerRegistrationKey& registrationKey)
{
    ASSERT_UNUSED(connection, !connection || m_connections.contains(connection->identifier()));

    if (CheckedPtr jobQueue = m_jobQueues.get(registrationKey))
        jobQueue->didResolveRegistrationPromise();
}

void SWServer::addClientServiceWorkerRegistration(Connection& connection, ServiceWorkerRegistrationIdentifier identifier)
{
    RefPtr registration = m_registrations.get(identifier);
    if (!registration) {
        LOG_ERROR("Request to add client-side ServiceWorkerRegistration to non-existent server-side registration");
        return;
    }
    
    registration->addClientServiceWorkerRegistration(connection.identifier());
}

void SWServer::removeClientServiceWorkerRegistration(Connection& connection, ServiceWorkerRegistrationIdentifier identifier)
{
    if (RefPtr registration = m_registrations.get(identifier))
        registration->removeClientServiceWorkerRegistration(connection.identifier());
}

void SWServer::registerServiceWorkerConnection(Connection& connection, ServiceWorkerIdentifier identifier)
{
    if (RefPtr worker = m_runningOrTerminatingWorkers.get(identifier))
        worker->registerServiceWorkerConnection(connection.identifier());
}

void SWServer::unregisterServiceWorkerConnection(Connection& connection, ServiceWorkerIdentifier identifier)
{
    if (RefPtr worker = m_runningOrTerminatingWorkers.get(identifier))
        worker->unregisterServiceWorkerConnection(connection.identifier());
}

void SWServer::updateWorker(const ServiceWorkerJobDataIdentifier& jobDataIdentifier, const std::optional<ProcessIdentifier>& requestingProcessIdentifier, SWServerRegistration& registration, const URL& url, const ScriptBuffer& script, const CertificateInfo& certificateInfo, const ContentSecurityPolicyResponseHeaders& contentSecurityPolicy, const CrossOriginEmbedderPolicy& coep, IPAddressSpace ipAddressSpace, const String& referrerPolicy, WorkerType type, MemoryCompactRobinHoodHashMap<URL, ServiceWorkerContextData::ImportedScript>&& scriptResourceMap, std::optional<ScriptExecutionContextIdentifier> serviceWorkerPageIdentifier)
{
    tryInstallContextData(requestingProcessIdentifier, ServiceWorkerContextData { jobDataIdentifier, registration.data(), ServiceWorkerIdentifier::generate(), script, certificateInfo, contentSecurityPolicy, coep, ipAddressSpace, referrerPolicy, url, type, false, clientIsAppInitiatedForRegistrableDomain(RegistrableDomain(url)), WTF::move(scriptResourceMap), serviceWorkerPageIdentifier, { }, { }, { } });
}

LastNavigationWasAppInitiated SWServer::clientIsAppInitiatedForRegistrableDomain(const RegistrableDomain& domain)
{
    auto clientsByRegistrableDomainIterator = m_clientsByRegistrableDomain.find(domain);
    if (clientsByRegistrableDomainIterator == m_clientsByRegistrableDomain.end())
        return LastNavigationWasAppInitiated::Yes;

    auto& clientsForRegistrableDomain = clientsByRegistrableDomainIterator->value;
    for (auto& client : clientsForRegistrableDomain) {
        auto data = m_clientsById.find(client);
        if (data == m_clientsById.end())
            continue;
        if (data->value->lastNavigationWasAppInitiated == LastNavigationWasAppInitiated::Yes)
            return LastNavigationWasAppInitiated::Yes;
    }

    return LastNavigationWasAppInitiated::No;
}

void SWServer::tryInstallContextData(const std::optional<ProcessIdentifier>& requestingProcessIdentifier, ServiceWorkerContextData&& data)
{
    if (auto credentiallessSupport = this->credentiallessSupport())
        data.crossOriginEmbedderPolicy.ignoreUnsupportedValues(*credentiallessSupport);

    Site site(data.registration.key.topOrigin());
    auto workerCOEP = contextConnectionCrossOriginEmbedderPolicyValue(data.crossOriginEmbedderPolicy.value);
    RefPtr connection = contextConnectionForRegistrableDomain(site.domain(), workerCOEP);
    if (!connection) {
        auto firstPartyForCookies = data.registration.key.firstPartyForCookies();
        auto serviceWorkerPageIdentifier = data.serviceWorkerPageIdentifier;
        m_pendingContextDatas.ensure(ContextConnectionKey { site.domain(), workerCOEP }, [] {
            return Vector<ServiceWorkerContextData> { };
        }).iterator->value.append(WTF::move(data));

        createContextConnection(site, serviceWorkerPageIdentifier, workerCOEP);
        return;
    }

    protect(*m_delegate)->addAllowedFirstPartyForCookies(connection->webProcessIdentifier(), requestingProcessIdentifier, data.registration.key.firstPartyForCookies());
    installContextData(data);
}

std::optional<CredentiallessSupport> SWServer::credentiallessSupport() const
{
    if (m_connections.isEmpty())
        return std::nullopt;
    return m_connections.begin()->value->credentiallessSupport();
}

void SWServer::contextConnectionCreated(SWServerToContextConnection& contextConnection)
{
    CheckedRef delegate = *m_delegate;
    auto requestingProcessIdentifier = contextConnection.webProcessIdentifier();
    delegate->addAllowedFirstPartyForCookies(contextConnection.webProcessIdentifier(), requestingProcessIdentifier, RegistrableDomain(contextConnection.registrableDomain()));

    for (Ref connection : m_connections.values())
        connection->contextConnectionCreated(contextConnection);

    contextConnection.setInspectable(m_isInspectable);

    auto coep = contextConnection.crossOriginEmbedderPolicyValue();
    auto pendingContextDatas = m_pendingContextDatas.take({ contextConnection.registrableDomain(), coep });
    for (auto& data : borrow(pendingContextDatas)) {
        delegate->addAllowedFirstPartyForCookies(contextConnection.webProcessIdentifier(), requestingProcessIdentifier, data.registration.key.firstPartyForCookies());
        installContextData(data);
    }

    ContextConnectionKey key { contextConnection.registrableDomain(), coep };
    auto serviceWorkerRunRequests = m_serviceWorkerRunRequests.take(key);
    for (auto& item : serviceWorkerRunRequests) {
        bool success = runServiceWorker(item.key);
        for (auto& callback : borrow(item.value))
            callback(success ? &contextConnection : nullptr);
    }
}

void SWServer::forEachServiceWorker(NOESCAPE const Function<bool(const SWServerWorker&)>& apply) const
{
    for (Ref worker : m_runningOrTerminatingWorkers.values()) {
        if (!apply(worker))
            break;
    }
}

void SWServer::terminateContextConnectionWhenPossible(const RegistrableDomain& registrableDomain, ProcessIdentifier processIdentifier)
{
    forEachContextConnectionForRegistrableDomain(registrableDomain, [&](auto& contextConnection) {
        if (contextConnection.webProcessIdentifier() != processIdentifier)
            return;

        if (!contextConnection.terminateWhenPossible())
            return;

        removeContextConnection(contextConnection);
        contextConnection.connectionIsNoLongerNeeded();
    });
}

OptionSet<AdvancedPrivacyProtections> SWServer::advancedPrivacyProtectionsFromClient(const ClientOrigin& origin) const
{
    OptionSet<AdvancedPrivacyProtections> result;
    forEachClientForOrigin(origin, [&result](auto& clientData) {
        result.add(clientData.advancedPrivacyProtections);
    });
    return result;
}

std::optional<bool> SWServer::globalPrivacyControlEnabledFromClient(const ClientOrigin& origin) const
{
    std::optional<bool> result;
    forEachClientForOrigin(origin, [&result](auto& clientData) {
        if (clientData.globalPrivacyControlEnabled)
            result = result.value_or(false) || *clientData.globalPrivacyControlEnabled;
    });
    return result;
}

void SWServer::addRoutes(ServiceWorkerRegistrationIdentifier identifier, Vector<ServiceWorkerRoute>&& routes, CompletionHandler<void(std::expected<void, ExceptionData>&&)>&& callback)
{
    RefPtr registration = getRegistration(identifier);
    if (!registration) {
        callback(makeUnexpected(ExceptionData { ExceptionCode::InvalidStateError, "No registration found"_s }));
        return;
    }

    RefPtr installingWorker = registration->installingWorker();
    if (!installingWorker) {
        callback(makeUnexpected(ExceptionData { ExceptionCode::TypeError, "Service worker is not installing"_s }));
        return;
    }

    if (auto exception = installingWorker->addRoutes(WTF::move(routes))) {
        callback(makeUnexpected(WTF::move(*exception)));
        return;
    }

    callback({ });
}

void SWServer::installContextData(const ServiceWorkerContextData& data)
{
    ASSERT_WITH_MESSAGE(!data.loadedFromDisk, "Workers we just read from disk should only be launched as needed");
    ASSERT(data.jobDataIdentifier);

    // Abort if the job that scheduled this has been cancelled.
    CheckedPtr jobQueue = m_jobQueues.get(data.registration.key);
    if (!jobQueue || !jobQueue->isCurrentlyProcessingJob(*data.jobDataIdentifier))
        return;

    RefPtr registration = m_scopeToRegistrationMap.get(data.registration.key);
    if (!registration) {
        RELEASE_LOG_ERROR(ServiceWorker, "Cannot install service worker since registration no longer exists");
        jobQueue->rejectInstall(*data.jobDataIdentifier, "Service worker registration no longer exists"_s);
        return;
    }

    Ref worker = SWServerWorker::create(*this, *registration, data.scriptURL, data.script, data.certificateInfo, data.contentSecurityPolicy, data.crossOriginEmbedderPolicy, data.ipAddressSpace, String { data.referrerPolicy }, data.workerType, data.serviceWorkerIdentifier, MemoryCompactRobinHoodHashMap<URL, ServiceWorkerContextData::ImportedScript> { data.scriptResourceMap });

    RefPtr connection = worker->contextConnection();
    ASSERT(connection);

    jobQueue->willInstallWorker(data.serviceWorkerIdentifier);
    registration->setPreInstallationWorker(worker.ptr());
    worker->setState(SWServerWorker::State::Running);
    auto userAgent = worker->userAgent();
    auto result = m_runningOrTerminatingWorkers.add(data.serviceWorkerIdentifier, worker.copyRef());
    ASSERT_UNUSED(result, result.isNewEntry);

    auto contextData = data.copy();
    contextData.globalPrivacyControlEnabled = globalPrivacyControlEnabledFromClient(worker->registrationKey().clientOrigin());
    connection->installServiceWorkerContext(contextData, worker->data(), userAgent, worker->workerThreadMode(), advancedPrivacyProtectionsFromClient(worker->registrationKey().clientOrigin()));
}

void SWServer::runServiceWorkerIfNecessary(ServiceWorkerIdentifier identifier, RunServiceWorkerCallback&& callback)
{
    RefPtr worker = workerByID(identifier);
    if (!worker) {
        callback(nullptr);
        return;
    }
    runServiceWorkerIfNecessary(*worker, WTF::move(callback));
}

void SWServer::runServiceWorkerIfNecessary(SWServerWorker& worker, RunServiceWorkerCallback&& callback)
{
    if (m_state != State::Open) {
        callback(nullptr);
        return;
    }

    RefPtr contextConnection = worker.contextConnection();
    if (worker.isRunning()) {
        ASSERT(contextConnection);
        worker.needsRunning();
        callback(contextConnection.get());
        return;
    }
    
    if (worker.state() == ServiceWorkerState::Redundant) {
        callback(nullptr);
        return;
    }

    if (worker.isTerminating()) {
        worker.whenTerminated([weakThis = WeakPtr { *this }, identifier = worker.identifier(), callback = WTF::move(callback)]() mutable {
            RefPtr protectedThis = weakThis.get();
            if (!protectedThis)
                return callback(nullptr);
            protectedThis->runServiceWorkerIfNecessary(identifier, WTF::move(callback));
        });
        return;
    }

    if (worker.needsScriptLoading()) {
        loadWorkerScripts(worker, [weakThis = WeakPtr { *this }, identifier = worker.identifier(), callback = WTF::move(callback)](bool success) mutable {
            RefPtr protectedThis = weakThis;
            if (!protectedThis || !success)
                return callback(nullptr);
            protectedThis->runServiceWorkerIfNecessary(identifier, WTF::move(callback));
        });
        return;
    }

    if (auto credentiallessSupport = this->credentiallessSupport(); credentiallessSupport && worker.ignoreUnsupportedCrossOriginEmbedderPolicyValues(*credentiallessSupport))
        contextConnection = worker.contextConnection();

    if (!contextConnection) {
        auto& serviceWorkerRunRequestsForOrigin = m_serviceWorkerRunRequests.ensure(ContextConnectionKey { worker.topRegistrableDomain(), contextConnectionCrossOriginEmbedderPolicyValue(worker.crossOriginEmbedderPolicy().value) }, [] {
            return HashMap<ServiceWorkerIdentifier, Vector<RunServiceWorkerCallback>> { };
        }).iterator->value;
        serviceWorkerRunRequestsForOrigin.ensure(worker.identifier(), [&] {
            return Vector<RunServiceWorkerCallback> { };
        }).iterator->value.append(WTF::move(callback));

        createContextConnection(worker.topSite(), worker.serviceWorkerPageIdentifier(), worker.crossOriginEmbedderPolicy().value);
        return;
    }

    bool success = runServiceWorker(worker.identifier());
    callback(success ? contextConnection.get() : nullptr);
}

bool SWServer::runServiceWorker(ServiceWorkerIdentifier identifier)
{
    RefPtr worker = workerByID(identifier);
    if (!worker)
        return false;

    return runServiceWorker(*worker);
}

bool SWServer::runServiceWorker(SWServerWorker& worker)
{
    // If the registration for a worker has been removed then the request to run the worker is moot.
    if (!worker.registration())
        return false;

    ASSERT(!worker.isTerminating());
    ASSERT(!m_runningOrTerminatingWorkers.contains(worker.identifier()));
    m_runningOrTerminatingWorkers.add(worker.identifier(), worker);

    worker.setState(SWServerWorker::State::Running);

    RefPtr contextConnection = worker.contextConnection();
    ASSERT(contextConnection);

    auto contextData = worker.contextData();
    contextData.globalPrivacyControlEnabled = globalPrivacyControlEnabledFromClient(worker.registrationKey().clientOrigin());
    contextConnection->installServiceWorkerContext(contextData, worker.data(), worker.userAgent(), worker.workerThreadMode(), advancedPrivacyProtectionsFromClient(worker.registrationKey().clientOrigin()));

    return true;
}

void SWServer::markAllWorkersForRegistrableDomainAsTerminated(const RegistrableDomain& registrableDomain)
{
    Vector<Ref<SWServerWorker>> terminatedWorkers;
    for (auto& worker : m_runningOrTerminatingWorkers.values()) {
        if (worker->topRegistrableDomain() == registrableDomain)
            terminatedWorkers.append(worker);
    }
    for (auto& terminatedWorker : borrow(terminatedWorkers))
        workerContextTerminated(terminatedWorker);
}

void SWServer::workerContextTerminated(SWServerWorker& worker)
{
    // At this point if no registrations are referencing the worker then it will be destroyed,
    // removing itself from the m_workersByID map.
    auto result = m_runningOrTerminatingWorkers.take(worker.identifier());
    if (!result) {
        ASSERT(worker.isNotRunning());
        return;
    }

    ASSERT_UNUSED(result, result == &worker);

    worker.setState(SWServerWorker::State::NotRunning);

    if (CheckedPtr jobQueue = m_jobQueues.get(worker.registrationKey())) {
        jobQueue->cancelJobsFromServiceWorker(worker.identifier());
        jobQueue->workerContextTerminated(worker);
    }
}

void SWServer::fireInstallEvent(SWServerWorker& worker)
{
    RefPtr contextConnection = worker.contextConnection();
    if (!contextConnection) {
        RELEASE_LOG_ERROR(ServiceWorker, "Request to fire install event on a worker whose context connection does not exist");
        return;
    }

    RELEASE_LOG(ServiceWorker, "%p - SWServer::fireInstallEvent on worker %" PRIu64, this, worker.identifier().toUInt64());
    contextConnection->fireInstallEvent(worker.identifier());
}

void SWServer::runServiceWorkerAndFireActivateEvent(SWServerWorker& worker)
{
    runServiceWorkerIfNecessary(worker, [worker = Ref { worker }](auto* contextConnection) {
        if (!contextConnection) {
            RELEASE_LOG_ERROR(ServiceWorker, "Request to fire activate event on a worker whose context connection does not exist");
            return;
        }

        if (worker->state() != ServiceWorkerState::Activating)
            return;

        RELEASE_LOG(ServiceWorker, "SWServer::runServiceWorkerAndFireActivateEvent on worker %" PRIu64, worker->identifier().toUInt64());
        worker->markActivateEventAsFired();
        contextConnection->fireActivateEvent(worker->identifier());
    });
}

void SWServer::addConnection(Ref<Connection>&& connection)
{
    auto identifier = connection->identifier();
    ASSERT(!m_connections.contains(identifier));
    m_connections.add(identifier, WTF::move(connection));
}

void SWServer::removeConnection(SWServerConnectionIdentifier connectionIdentifier)
{
    ASSERT(m_connections.contains(connectionIdentifier));
    m_connections.remove(connectionIdentifier);

    for (auto& registration : m_registrations.values())
        Ref { registration }->unregisterServerConnection(connectionIdentifier);

    for (auto& jobQueue : m_jobQueues.values())
        CheckedRef { *jobQueue }->cancelJobsFromConnection(connectionIdentifier);
}

RefPtr<SWServerRegistration> SWServer::doRegistrationMatchingSync(const SecurityOriginData& topOrigin, const URL& clientURL)
{
    ASSERT(isImportCompletedForOrigin(topOrigin));
    RefPtr<SWServerRegistration> selectedRegistration;
    for (auto& pair : m_scopeToRegistrationMap) {
        if (!pair.key.isMatching(topOrigin, clientURL))
            continue;
        if (!selectedRegistration || selectedRegistration->key().scopeLength() < pair.key.scopeLength())
            selectedRegistration = pair.value.ptr();
    }

    return selectedRegistration;
}

SWServerRegistration* SWServer::registrationFromServiceWorkerIdentifier(ServiceWorkerIdentifier identifier)
{
    auto iterator = m_runningOrTerminatingWorkers.find(identifier);
    if (iterator == m_runningOrTerminatingWorkers.end())
        return nullptr;
    return iterator->value->registration();
}

void SWServer::updateAppInitiatedValueForWorkers(const ClientOrigin& clientOrigin, LastNavigationWasAppInitiated lastNavigationWasAppInitiated)
{
    for (Ref worker : m_runningOrTerminatingWorkers.values()) {
        if (worker->origin().clientRegistrableDomain() == clientOrigin.clientRegistrableDomain())
            worker->updateAppInitiatedValue(lastNavigationWasAppInitiated);
    }
}

#if ASSERT_ENABLED
template<typename Clients>
bool validateClientOrigin(const Clients& clients, ScriptExecutionContextIdentifier clientIdentifier, const ClientOrigin& clientOrigin)
{
    auto iterator = clients.find(clientIdentifier);
    if (iterator == clients.end())
        return false;

    return iterator->value->url.protocolIsAbout() || clientOrigin.clientOrigin == SecurityOriginData::fromURLWithoutStrictOpaqueness(iterator->value->url);
}
#endif

void SWServer::registerServiceWorkerClient(ClientOrigin&& clientOrigin, ServiceWorkerClientData&& data, const std::optional<ServiceWorkerRegistrationIdentifier>& controllingServiceWorkerRegistrationIdentifier, String&& userAgent, IsBeingCreatedClient isBeingCreatedClient)
{
    auto clientIdentifier = data.identifier;

    // Update the app-bound value if the new client is app-bound and the current clients for the origin are not marked app-bound.
    if (data.lastNavigationWasAppInitiated == LastNavigationWasAppInitiated::Yes) {
        if (clientIsAppInitiatedForRegistrableDomain(clientOrigin.clientRegistrableDomain()) == LastNavigationWasAppInitiated::No)
            updateAppInitiatedValueForWorkers(clientOrigin, data.lastNavigationWasAppInitiated);
    }

    auto addResult = m_visibleClientIdToInternalClientIdMap.add(data.identifier.object().toString(), clientIdentifier);
    if (!addResult.isNewEntry) {
        auto registeredClientIdentifier = addResult.iterator->value;
        ASSERT(validateClientOrigin(m_clientsById, registeredClientIdentifier, clientOrigin));
        if (registeredClientIdentifier.processIdentifier() == clientIdentifier.processIdentifier()) {
            ASSERT(m_visibleClientIdToInternalClientIdMap.get(data.identifier.object().toString()) == clientIdentifier);
            ASSERT(m_clientsById.contains(clientIdentifier));
            if (data.isFocused)
                data.focusOrder = ++m_focusOrder;
            m_clientsById.set(clientIdentifier, makeUniqueRef<ServiceWorkerClientData>(WTF::move(data)));
            return;
        }

        // The client is being process-swapped, we clear the hash maps so that they get properly populated.
        unregisterServiceWorkerClientInternal(clientOrigin, registeredClientIdentifier, ShouldUpdateRegistrations::No);
        m_visibleClientIdToInternalClientIdMap.add(data.identifier.object().toString(), clientIdentifier);
    }

    ASSERT(!m_clientsById.contains(clientIdentifier));
    m_clientsById.add(clientIdentifier, makeUniqueRef<ServiceWorkerClientData>(WTF::move(data)));

    ASSERT(!m_clientsToBeCreatedById.contains(clientIdentifier));
    if (isBeingCreatedClient == IsBeingCreatedClient::Yes)
        m_clientsToBeCreatedById.add(clientIdentifier, Vector<ServiceWorkerClientPendingMessage> { });

    auto& clientIdentifiersForOrigin = m_clientIdentifiersPerOrigin.ensure(clientOrigin, [] {
        return Clients { };
    }).iterator->value;

    ASSERT(!clientIdentifiersForOrigin.identifiers.contains(clientIdentifier));
    clientIdentifiersForOrigin.identifiers.append(clientIdentifier);

    if (!clientIdentifiersForOrigin.userAgent.isNull() && clientIdentifiersForOrigin.userAgent != userAgent)
        RELEASE_LOG_ERROR(ServiceWorker, "%p - SWServer::registerServiceWorkerClient: Service worker has clients using different user agents", this);
    clientIdentifiersForOrigin.userAgent = WTF::move(userAgent);

    clientIdentifiersForOrigin.terminateServiceWorkersTimer = nullptr;

    m_clientsByRegistrableDomain.ensure(clientOrigin.clientRegistrableDomain(), [] {
        return HashSet<ScriptExecutionContextIdentifier> { };
    }).iterator->value.add(clientIdentifier);

    if (!controllingServiceWorkerRegistrationIdentifier)
        return;

    RefPtr controllingRegistration = m_registrations.get(*controllingServiceWorkerRegistrationIdentifier);
    if (!controllingRegistration || !controllingRegistration->activeWorker())
        return;

    controllingRegistration->addClientUsingRegistration(clientIdentifier);
    ASSERT(!m_clientToControllingRegistration.contains(clientIdentifier));
    m_clientToControllingRegistration.add(clientIdentifier, *controllingServiceWorkerRegistrationIdentifier);
}

std::optional<SWServer::GatheredClientData> SWServer::gatherClientData(const ClientOrigin& clientOrigin, ScriptExecutionContextIdentifier clientIdentifier)
{
    auto clientDataIterator = m_clientsById.find(clientIdentifier);
    if (clientDataIterator == m_clientsById.end())
        return { };

    auto controllingRegistratioIterator = m_clientToControllingRegistration.find(clientIdentifier);
    if (controllingRegistratioIterator == m_clientToControllingRegistration.end())
        return { };

    auto clientsPerOriginIterator = m_clientIdentifiersPerOrigin.find(clientOrigin);
    if (clientsPerOriginIterator == m_clientIdentifiersPerOrigin.end())
        return { };

    return GatheredClientData {
        clientOrigin,
        clientDataIterator->value,
        controllingRegistratioIterator->value,
        clientsPerOriginIterator->value.userAgent
    };
}

void SWServer::unregisterServiceWorkerClientInternal(const ClientOrigin& clientOrigin, ScriptExecutionContextIdentifier clientIdentifier, ShouldUpdateRegistrations shouldUpdateRegistrations)
{
    auto clientRegistrableDomain = clientOrigin.clientRegistrableDomain();
    auto appInitiatedValueBefore = clientIsAppInitiatedForRegistrableDomain(clientRegistrableDomain);

    m_clientsById.remove(clientIdentifier);
    m_clientsToBeCreatedById.remove(clientIdentifier);
    m_visibleClientIdToInternalClientIdMap.remove(clientIdentifier.toString());

    auto clientsByRegistrableDomainIterator = m_clientsByRegistrableDomain.find(clientRegistrableDomain);
    ASSERT(clientsByRegistrableDomainIterator != m_clientsByRegistrableDomain.end());
    if (clientsByRegistrableDomainIterator != m_clientsByRegistrableDomain.end()) {
        auto& clientsForRegistrableDomain = clientsByRegistrableDomainIterator->value;
        clientsForRegistrableDomain.remove(clientIdentifier);
        if (clientsForRegistrableDomain.isEmpty())
            m_clientsByRegistrableDomain.remove(clientsByRegistrableDomainIterator);
    }

    bool didUnregister = false;
    if (shouldUpdateRegistrations == ShouldUpdateRegistrations::Yes) {
        // If the client that's going away is a service worker page then we need to unregister its service worker,
        // unless other clients are still depending on this registration. In that case, only terminate the workers
        // and leave the registration alive so a subsequent service worker page reconnection can reuse
        // the same registration, keeping those other clients' association with it valid.
        if (RefPtr registration = m_serviceWorkerPageIdentifierToRegistrationMap.get(clientIdentifier)) {
            m_serviceWorkerPageIdentifierToRegistrationMap.remove(clientIdentifier);
            if (registration->hasClientsUsingRegistration()) {
                registration->setServiceWorkerPageIdentifier(std::nullopt);
                registration->terminateWorkersForServiceWorkerPageDisconnect();
            } else {
                removeFromScopeToRegistrationMap(registration->key());
                if (RefPtr preinstallingServiceWorker = registration->preInstallationWorker()) {
                    if (CheckedPtr jobQueue = m_jobQueues.get(registration->key()))
                        jobQueue->cancelJobsFromServiceWorker(preinstallingServiceWorker->identifier());
                }
                registration->clear(); // Will destroy the registration.
                didUnregister = true;
            }
            ASSERT(!m_serviceWorkerPageIdentifierToRegistrationMap.contains(clientIdentifier));
        }
    }

    auto iterator = m_clientIdentifiersPerOrigin.find(clientOrigin);
    ASSERT(iterator != m_clientIdentifiersPerOrigin.end());
    if (iterator != m_clientIdentifiersPerOrigin.end()) {
        auto& clientIdentifiers = iterator->value.identifiers;
        clientIdentifiers.removeFirst(clientIdentifier);

        if (clientIdentifiers.isEmpty() && shouldUpdateRegistrations == ShouldUpdateRegistrations::Yes) {
            ASSERT(!iterator->value.terminateServiceWorkersTimer);
            iterator->value.terminateServiceWorkersTimer = makeUnique<Timer>([clientOrigin, clientRegistrableDomain, weakThis = WeakPtr { *this }] {
                RefPtr protectedThis = weakThis.get();
                if (!protectedThis)
                    return;

                Vector<Ref<SWServerWorker>> workersToTerminate;
                for (Ref worker : protectedThis->m_runningOrTerminatingWorkers.values()) {
                    if (worker->isRunning() && worker->origin() == clientOrigin && !worker->shouldContinue())
                        workersToTerminate.append(worker);
                }
                for (auto& worker : borrow(workersToTerminate))
                    worker->terminate();

                if (protectedThis->removeContextConnectionIfPossible(clientRegistrableDomain) == ShouldDelayRemoval::Yes) {
                    auto iterator = protectedThis->m_clientIdentifiersPerOrigin.find(clientOrigin);
                    ASSERT(iterator != protectedThis->m_clientIdentifiersPerOrigin.end());
                    if (iterator != protectedThis->m_clientIdentifiersPerOrigin.end())
                        iterator->value.terminateServiceWorkersTimer->startOneShot(protectedThis->m_isProcessTerminationDelayEnabled ? defaultTerminationDelay : defaultFunctionalEventDuration);
                    return;
                }

                protectedThis->m_clientIdentifiersPerOrigin.remove(clientOrigin);
            });
            bool shouldContextConnectionBeTerminatedWhenPossible = false;
            forEachContextConnectionForRegistrableDomain(clientRegistrableDomain, [&](auto& connection) {
                if (connection.shouldTerminateWhenPossible())
                    shouldContextConnectionBeTerminatedWhenPossible = true;
            });
            iterator->value.terminateServiceWorkersTimer->startOneShot(m_isProcessTerminationDelayEnabled && !MemoryPressureHandler::singleton().isUnderMemoryPressure() && !shouldContextConnectionBeTerminatedWhenPossible && !didUnregister ? defaultTerminationDelay : 0_s);
        }
    }

    if (shouldUpdateRegistrations == ShouldUpdateRegistrations::Yes) {
        // If the app-bound value changed after this client was removed, we know it was the only app-bound
        // client for its origin, and we should update all workers to reflect this.
        auto appInitiatedValueAfter = clientIsAppInitiatedForRegistrableDomain(clientOrigin.clientRegistrableDomain());
        if (appInitiatedValueBefore != appInitiatedValueAfter)
            updateAppInitiatedValueForWorkers(clientOrigin, appInitiatedValueAfter);
    }

    auto registrationIterator = m_clientToControllingRegistration.find(clientIdentifier);
    if (registrationIterator == m_clientToControllingRegistration.end())
        return;

    if (shouldUpdateRegistrations == ShouldUpdateRegistrations::Yes) {
        if (RefPtr registration = m_registrations.get(registrationIterator->value))
            registration->removeClientUsingRegistration(clientIdentifier); // May destroy the registration.
    }

    m_clientToControllingRegistration.remove(registrationIterator);
    if (m_clientToControllingRegistration.isEmpty()) {
        for (auto&& handler : std::exchange(m_controlledClientsBecomesEmptyHandlers, { }))
            handler();
    }
}

void SWServer::unregisterServiceWorkerClient(const ClientOrigin& clientOrigin, ScriptExecutionContextIdentifier clientIdentifier)
{
    if (m_state == State::Closed)
        return;

    auto clientIterator = m_clientsById.find(clientIdentifier);
    if (clientIterator != m_clientsById.end() && clientIterator->value->identifier.processIdentifier() != clientIdentifier.processIdentifier())
        return;

    // Also unregister unknown clientIdentifier in case Service Worker maps get out-of-sync.
    unregisterServiceWorkerClientInternal(clientOrigin, clientIdentifier, ShouldUpdateRegistrations::Yes);
}

std::optional<ServiceWorkerRegistrationIdentifier> SWServer::clientIdentifierToControllingRegistration(ScriptExecutionContextIdentifier clientIdentifier) const
{
    auto registrationIterator = m_clientToControllingRegistration.find(clientIdentifier);
    if (registrationIterator == m_clientToControllingRegistration.end())
        return { };
    return registrationIterator->value;
}

SWServer::ShouldDelayRemoval SWServer::removeContextConnectionIfPossible(const RegistrableDomain& domain)
{
    if (m_clientsByRegistrableDomain.contains(domain))
        return ShouldDelayRemoval::No;

    bool hasConnection = false;
    forEachContextConnectionForRegistrableDomain(domain, [&](auto&) {
        hasConnection = true;
    });
    if (!hasConnection)
        return ShouldDelayRemoval::No;

    for (auto& worker : m_runningOrTerminatingWorkers.values()) {
        if (worker->isRunning() && worker->topRegistrableDomain() == domain && worker->shouldContinue())
            return ShouldDelayRemoval::Yes;
    }

    forEachContextConnectionForRegistrableDomain(domain, [&](auto& connection) {
        removeContextConnection(connection);
        connection.connectionIsNoLongerNeeded();
    });
    return ShouldDelayRemoval::No;
}

void SWServer::handleLowMemoryWarning()
{
    // Accelerating the delayed termination of unused service workers due to memory pressure.
    if (m_isProcessTerminationDelayEnabled) {
        for (auto& clients : m_clientIdentifiersPerOrigin.values()) {
            if (clients.terminateServiceWorkersTimer)
                clients.terminateServiceWorkersTimer->startOneShot(0_s);
        }
    }
}

void SWServer::removeFromScopeToRegistrationMap(const ServiceWorkerRegistrationKey& key)
{
    if (m_scopeToRegistrationMap.contains(key) && !allowLoopbackIPAddress(key.topOrigin().host()))
        m_uniqueRegistrationCount--;

    m_scopeToRegistrationMap.remove(key);
}

bool SWServer::needsContextConnectionForRegistrableDomain(const RegistrableDomain& registrableDomain) const
{
    auto iterator = m_clientsByRegistrableDomain.find(registrableDomain);
    if (iterator == m_clientsByRegistrableDomain.end())
        return false;
    return std::ranges::any_of(iterator->value, [&](auto& clientIdentifier) {
        return m_connections.contains(clientIdentifier.processIdentifier());
    });
}

void SWServer::resolveRegistrationReadyRequests(SWServerRegistration& registration)
{
    for (Ref connection : m_connections.values())
        connection->resolveRegistrationReadyRequests(registration);
}

void SWServer::Connection::whenRegistrationReady(const SecurityOriginData& topOrigin, const URL& clientURL, CompletionHandler<void(std::optional<ServiceWorkerRegistrationData>&&)>&& callback)
{
    RefPtr server = m_server.get();
    if (!server)
        return callback({ });

    server->importRegistrationsForOrigin(topOrigin, [weakThis = WeakPtr { *this }, topOrigin, clientURL, callback = WTF::move(callback)]() mutable {
        RefPtr protectedThis = weakThis;
        if (!protectedThis)
            return callback({ });
        if (RefPtr server = protectedThis->m_server.get()) {
            if (RefPtr registration = server->doRegistrationMatchingSync(topOrigin, clientURL)) {
                if (registration->activeWorker()) {
                    callback(registration->data());
                    return;
                }
            }
        }
        protectedThis->m_registrationReadyRequests.append({ topOrigin, clientURL, WTF::move(callback) });
    });
}

void SWServer::Connection::storeRegistrationsOnDisk(CompletionHandler<void()>&& callback)
{
    if (RefPtr server = m_server.get())
        server->storeRegistrationsOnDisk(WTF::move(callback));
    else
        callback();
}

void SWServer::Connection::resolveRegistrationReadyRequests(SWServerRegistration& registration)
{
    m_registrationReadyRequests.removeAllMatching([&](auto& request) {
        if (!registration.key().isMatching(request.topOrigin, request.clientURL))
            return false;

        request.callback(registration.data());
        return true;
    });
}

void SWServer::getOriginsWithRegistrations(CompletionHandler<void(const HashSet<SecurityOriginData>&)>&& callback)
{
    m_getOriginsWithRegistrationsCallbacks.append(WTF::move(callback));
    if (m_originListImportComplete)
        performGetOriginsWithRegistrationsCallbacks();
}

void SWServer::performGetOriginsWithRegistrationsCallbacks()
{
    RELEASE_ASSERT(isMainThread());
    ASSERT(m_originListImportComplete);

    if (m_getOriginsWithRegistrationsCallbacks.isEmpty() && m_getAllOriginsCallbacks.isEmpty())
        return;

    if (!m_getOriginsWithRegistrationsCallbacks.isEmpty()) {
        HashSet<SecurityOriginData> originsWithRegistrations;
        for (auto& origin : m_originsYetToBeImported) {
            originsWithRegistrations.add(origin.topOrigin);
            originsWithRegistrations.add(origin.clientOrigin);
        }
        for (auto& key : m_scopeToRegistrationMap.keys()) {
            originsWithRegistrations.add(key.topOrigin());
            originsWithRegistrations.add(SecurityOriginData { key.scope().protocol().toString(), key.scope().host().toString(), key.scope().port() });
        }
        for (auto& callback : std::exchange(m_getOriginsWithRegistrationsCallbacks, { }))
            callback(originsWithRegistrations);
    }

    if (auto callbacks = std::exchange(m_getAllOriginsCallbacks, { }); !callbacks.isEmpty()) {
        auto clientOrigins = allClientOrigins();
        for (auto& callback : borrow(callbacks))
            callback(HashSet<ClientOrigin> { clientOrigins });
    }
}

HashSet<ClientOrigin> SWServer::allClientOrigins() const
{
    HashSet<ClientOrigin> clientOrigins;
    for (auto& origin : m_originsYetToBeImported)
        clientOrigins.add(origin);
    for (auto& key : m_scopeToRegistrationMap.keys())
        clientOrigins.add(key.clientOrigin());
    return clientOrigins;
}

void SWServer::getAllOrigins(CompletionHandler<void(HashSet<ClientOrigin>&&)>&& callback)
{
    if (!m_originListImportComplete) {
        m_getAllOriginsCallbacks.append(WTF::move(callback));
        return;
    }

    callback(allClientOrigins());
}

void SWServer::addContextConnection(SWServerToContextConnection& connection)
{
    RELEASE_LOG(ServiceWorker, "SWServer::addContextConnection %" PRIu64, connection.identifier().toUInt64());

    ASSERT(!m_contextConnections.contains({ connection.registrableDomain(), connection.crossOriginEmbedderPolicyValue() }));

    m_contextConnections.add(ContextConnectionKey { connection.registrableDomain(), connection.crossOriginEmbedderPolicyValue() }, connection);

    contextConnectionCreated(connection);
}

void SWServer::removeContextConnection(SWServerToContextConnection& connection, std::optional<ScriptExecutionContextIdentifier> serviceWorkerPageIdentifierForReplacementConnection, ShouldCreateReplacementConnection shouldCreateReplacementConnection)
{
    RELEASE_LOG(ServiceWorker, "SWServer::removeContextConnection %" PRIu64, connection.identifier().toUInt64());

    auto site = connection.site();
    auto coep = connection.crossOriginEmbedderPolicyValue();

    auto serviceWorkerPageIdentifier = serviceWorkerPageIdentifierForReplacementConnection ? serviceWorkerPageIdentifierForReplacementConnection : connection.serviceWorkerPageIdentifier();

    ASSERT(m_contextConnections.get({ site.domain(), coep }) == &connection);

    m_contextConnections.remove({ site.domain(), coep });
    Vector<Ref<SWServerWorker>> terminatedWorkers;
    for (auto& worker : m_runningOrTerminatingWorkers.values()) {
        if (worker->topRegistrableDomain() == site.domain() && contextConnectionCrossOriginEmbedderPolicyValue(worker->crossOriginEmbedderPolicy().value) == coep)
            terminatedWorkers.append(worker);
    }
    for (auto& worker : borrow(terminatedWorkers)) {
        CheckedPtr jobQueue = m_jobQueues.get(worker->registrationKey());
        if (auto contextData = jobQueue ? jobQueue->takeContextDataForRestart(worker) : std::nullopt) {
            m_pendingContextDatas.ensure(ContextConnectionKey { site.domain(), coep }, [] {
                return Vector<ServiceWorkerContextData> { };
            }).iterator->value.append(WTF::move(*contextData));
        }
        workerContextTerminated(worker);
    }
    if (shouldCreateReplacementConnection == ShouldCreateReplacementConnection::Yes)
        createReplacementContextConnectionIfNeeded(site, serviceWorkerPageIdentifier, coep);
}

void SWServer::createReplacementContextConnectionIfNeeded(const Site& site, std::optional<ScriptExecutionContextIdentifier> serviceWorkerPageIdentifier, CrossOriginEmbedderPolicyValue coep)
{
    ContextConnectionKey key { site.domain(), coep };
    auto isConnectionWaitingForInstall = [&] {
        auto iterator = m_pendingContextDatas.find(key);
        return iterator != m_pendingContextDatas.end() && std::ranges::any_of(iterator->value, [&](auto& data) {
            return m_connections.contains(data.jobDataIdentifier->connectionIdentifier);
        });
    };

    if (needsContextConnectionForRegistrableDomain(site.domain()) || isConnectionWaitingForInstall()) {
        createContextConnection(site, serviceWorkerPageIdentifier, coep);
        return;
    }

    auto pendingContextDatas = m_pendingContextDatas.take(key);
    for (auto& data : borrow(pendingContextDatas)) {
        if (CheckedPtr jobQueue = m_jobQueues.get(data.registration.key))
            jobQueue->rejectInstall(*data.jobDataIdentifier, "Service worker process is not available"_s);
    }
}

void SWServer::terminateIdleServiceWorkers(SWServerToContextConnection& connection)
{
    RELEASE_LOG(ServiceWorker, "SWServer::terminateIdleServiceWorkers %" PRIu64, connection.identifier().toUInt64());

    auto domain = connection.site().domain();
    auto coep = connection.crossOriginEmbedderPolicyValue();

    Vector<Ref<SWServerWorker>> idleWorkers;
    for (Ref worker : m_runningOrTerminatingWorkers.values()) {
        if (worker->topRegistrableDomain() == domain && contextConnectionCrossOriginEmbedderPolicyValue(worker->crossOriginEmbedderPolicy().value) == coep && worker->isIdle(m_isProcessTerminationDelayEnabled ? defaultTerminationDelay : defaultFunctionalEventDuration))
            idleWorkers.append(worker);
    }
    for (auto& worker : borrow(idleWorkers)) {
        RELEASE_LOG(ServiceWorker, "SWServer::terminateIdleServiceWorkers terminating worker %" PRIu64, worker->identifier().toUInt64());
        worker->terminate();
    }
}

SWServerToContextConnection* SWServer::contextConnectionForRegistrableDomain(const RegistrableDomain& domain, CrossOriginEmbedderPolicyValue coep)
{
    return m_contextConnections.get({ domain, contextConnectionCrossOriginEmbedderPolicyValue(coep) });
}

// Safe to mutate m_contextConnections during callback — iteration uses individual lookups, not iterators.
void SWServer::forEachContextConnectionForRegistrableDomain(const RegistrableDomain& domain, NOESCAPE const Function<void(SWServerToContextConnection&)>& callback)
{
    for (auto coep : allCrossOriginEmbedderPolicyValues) {
        if (RefPtr connection = m_contextConnections.get({ domain, coep }))
            callback(*connection);
    }
}

void SWServer::createContextConnection(const Site& site, std::optional<ScriptExecutionContextIdentifier> serviceWorkerPageIdentifier, CrossOriginEmbedderPolicyValue workerCrossOriginEmbedderPolicy)
{
    workerCrossOriginEmbedderPolicy = contextConnectionCrossOriginEmbedderPolicyValue(workerCrossOriginEmbedderPolicy);
    ContextConnectionKey key { site.domain(), workerCrossOriginEmbedderPolicy };
    ASSERT(!m_contextConnections.contains(key));
    if (m_pendingConnectionDomains.contains(key))
        return;

    RELEASE_LOG(ServiceWorker, "SWServer::createContextConnection will create a connection");

    std::optional<ProcessIdentifier> requestingProcessIdentifier;
    if (auto it = m_clientsByRegistrableDomain.find(site.domain()); it != m_clientsByRegistrableDomain.end()) {
        for (auto& clientIdentifier : it->value) {
            if (m_connections.contains(clientIdentifier.processIdentifier())) {
                requestingProcessIdentifier = clientIdentifier.processIdentifier();
                break;
            }
        }
    }

    m_pendingConnectionDomains.add(key);
    protect(*m_delegate)->createContextConnection(site, requestingProcessIdentifier, serviceWorkerPageIdentifier, workerCrossOriginEmbedderPolicy, [weakThis = WeakPtr { *this }, site, serviceWorkerPageIdentifier, workerCrossOriginEmbedderPolicy] {
        RefPtr protectedThis = weakThis.get();
        if (!protectedThis)
            return;

        RELEASE_LOG(ServiceWorker, "SWServer::createContextConnection should now have created a connection");

        ContextConnectionKey key { site.domain(), workerCrossOriginEmbedderPolicy };
        ASSERT(protectedThis->m_pendingConnectionDomains.contains(key));
        protectedThis->m_pendingConnectionDomains.remove(key);

        if (protectedThis->m_contextConnections.contains(key))
            return;

        protectedThis->createReplacementContextConnectionIfNeeded(site, serviceWorkerPageIdentifier, workerCrossOriginEmbedderPolicy);
    });
}

bool SWServer::canHandleScheme(StringView scheme) const
{
    if (scheme.isNull())
        return false;
    if (!startsWithLettersIgnoringASCIICase(scheme, "http"_s))
        return false;
    if (scheme.length() == 5 && isASCIIAlphaCaselessEqual(scheme[4], 's'))
        return true;
    return scheme.length() == 4;
}

// https://w3c.github.io/ServiceWorker/#soft-update
void SWServer::softUpdate(SWServerRegistration& registration)
{
    // Let newestWorker be the result of running Get Newest Worker algorithm passing registration as its argument.
    // If newestWorker is null, abort these steps.
    RefPtr newestWorker = registration.getNewestWorker();
    if (!newestWorker)
        return;

    ServiceWorkerJobData jobData(Process::identifier(), ServiceWorkerIdentifier::generate());
    jobData.scriptURL = registration.scriptURL();
    jobData.topOrigin = registration.key().topOrigin();
    jobData.scopeURL = registration.scopeURLWithoutFragment();
    jobData.workerType = newestWorker->type();
    jobData.type = ServiceWorkerJobType::Update;
    scheduleJob(WTF::move(jobData));
}

void SWServer::processPushMessage(std::optional<Vector<uint8_t>>&& data, std::optional<NotificationPayload>&& notificationPayload, URL&& registrationURL, CompletionHandler<void(bool, std::optional<NotificationPayload>&&)>&& callback)
{
    auto topOrigin = SecurityOriginData::fromURL(registrationURL);
    importRegistrationsForOrigin(topOrigin, [weakThis = WeakPtr { *this }, data = WTF::move(data), notificationPayload = WTF::move(notificationPayload), registrationURL = WTF::move(registrationURL), callback = WTF::move(callback)]() mutable {
        LOG(Push, "ServiceWorker import is complete for origin, can handle push message now");
        RefPtr protectedThis = weakThis;
        if (!protectedThis) {
            callback(false, WTF::move(notificationPayload));
            return;
        }

        auto origin = SecurityOriginData::fromURL(registrationURL);
        ServiceWorkerRegistrationKey registrationKey { WTF::move(origin), WTF::move(registrationURL) };
        RefPtr registration = protectedThis->m_scopeToRegistrationMap.get(registrationKey);
        if (!registration) {
            RELEASE_LOG_ERROR(Push, "Cannot process push message: Failed to find SW registration for scope %" SENSITIVE_LOG_STRING, registrationKey.scope());
            callback(true, WTF::move(notificationPayload));
            return;
        }

        RefPtr worker = registration->activeWorker();
        if (!worker) {
            RELEASE_LOG_ERROR(Push, "Cannot process push message: No active worker for scope %" SENSITIVE_LOG_STRING, registrationKey.scope());
            callback(true, WTF::move(notificationPayload));
            return;
        }

        RELEASE_LOG(Push, "Firing push event");
        protectedThis->fireFunctionalEvent(*registration, [worker = worker.releaseNonNull(), weakThis = WTF::move(weakThis), data = WTF::move(data), notificationPayload = WTF::move(notificationPayload), callback = WTF::move(callback)](auto&& connectionOrStatus) mutable {
            if (!connectionOrStatus.has_value()) {
                callback(connectionOrStatus.error() == ShouldSkipEvent::Yes, WTF::move(notificationPayload));
                return;
            }

            auto serviceWorkerIdentifier = worker->identifier();

            worker->incrementFunctionalEventCounter();
            auto terminateWorkerTimer = makeUnique<Timer>([worker] {
                RELEASE_LOG_ERROR(ServiceWorker, "Service worker is taking too much time to process a `push` event");
                worker->decrementFunctionalEventCounter();
            });
            terminateWorkerTimer->startOneShot(weakThis && weakThis->m_isProcessTerminationDelayEnabled ? defaultTerminationDelay : defaultFunctionalEventDuration);
            protect(connectionOrStatus.value())->firePushEvent(serviceWorkerIdentifier, data, WTF::move(notificationPayload), [callback = WTF::move(callback), terminateWorkerTimer = WTF::move(terminateWorkerTimer), worker = WTF::move(worker)](bool succeeded, std::optional<NotificationPayload>&& resultPayload) mutable {
                if (!succeeded)
                    RELEASE_LOG(Push, "Push event was not successfully handled");
                if (terminateWorkerTimer->isActive()) {
                    worker->decrementFunctionalEventCounter();
                    terminateWorkerTimer->stop();
                }

                callback(succeeded, WTF::move(resultPayload));
            });
        });
    });
}

void SWServer::processNotificationEvent(NotificationData&& data, NotificationEventType type, CompletionHandler<void(bool)>&& callback)
{
    auto topOrigin = SecurityOriginData::fromURL(data.serviceWorkerRegistrationURL);
    importRegistrationsForOrigin(topOrigin, [weakThis = WeakPtr { *this }, data = WTF::move(data), type, callback = WTF::move(callback)]() mutable {
        RefPtr protectedThis = weakThis;
        if (!protectedThis) {
            callback(false);
            return;
        }

        auto origin = SecurityOriginData::fromURL(data.serviceWorkerRegistrationURL);
        ServiceWorkerRegistrationKey registrationKey { WTF::move(origin), URL { data.serviceWorkerRegistrationURL } };
        RefPtr registration = protectedThis->m_scopeToRegistrationMap.get(registrationKey);
        if (!registration) {
            RELEASE_LOG_ERROR(Push, "Cannot process notification event: Failed to find SW registration for scope %" SENSITIVE_LOG_STRING, registrationKey.scope());
            callback(true);
            return;
        }

        RefPtr worker = registration->activeWorker();
        if (!worker) {
            RELEASE_LOG_ERROR(Push, "Cannot process notification event: No active worker for scope %" SENSITIVE_LOG_STRING, registrationKey.scope());
            callback(true);
            return;
        }

        protectedThis->fireFunctionalEvent(*registration, [worker = worker.releaseNonNull(), weakThis = WTF::move(weakThis), data = WTF::move(data), type, callback = WTF::move(callback)](auto&& connectionOrStatus) mutable {
            if (!connectionOrStatus.has_value()) {
                callback(connectionOrStatus.error() == ShouldSkipEvent::Yes);
                return;
            }

            auto serviceWorkerIdentifier = worker->identifier();

            worker->incrementFunctionalEventCounter();
            auto terminateWorkerTimer = makeUnique<Timer>([worker] {
                RELEASE_LOG_ERROR(ServiceWorker, "Service worker is taking too much time to process a notification event");
                worker->decrementFunctionalEventCounter();
            });
            terminateWorkerTimer->startOneShot(weakThis && weakThis->m_isProcessTerminationDelayEnabled ? defaultTerminationDelay : defaultFunctionalEventDuration);
            protect(connectionOrStatus.value())->fireNotificationEvent(serviceWorkerIdentifier, data, type, [callback = WTF::move(callback), terminateWorkerTimer = WTF::move(terminateWorkerTimer), worker = WTF::move(worker)] (bool succeeded) mutable {
                RELEASE_LOG_ERROR_IF(!succeeded, ServiceWorker, "Service Worker notification event handler did not succeed");

                // FIXME: if succeeded is false, should we implement a default action like opening a new page?
                if (terminateWorkerTimer->isActive()) {
                    worker->decrementFunctionalEventCounter();
                    terminateWorkerTimer->stop();
                }

                callback(succeeded);
            });
        });
    });
}

void SWServer::fireBackgroundFetchEvent(SWServerRegistration& registration, BackgroundFetchInformation&& info, CompletionHandler<void()>&& callback)
{
    RefPtr worker = registration.activeWorker();
    if (!worker) {
        RELEASE_LOG_ERROR(ServiceWorker, "Cannot process background fetch update message: no active worker for scope %" PRIVATE_LOG_STRING, registration.key().scope());
        callback();
        return;
    }

    fireFunctionalEvent(registration, [weakThis = WeakPtr { *this }, worker = worker.releaseNonNull(), info = WTF::move(info), callback = WTF::move(callback)](auto&& connectionOrStatus) mutable {
        if (!connectionOrStatus.has_value()) {
            callback();
            return;
        }

        auto serviceWorkerIdentifier = worker->identifier();

        worker->incrementFunctionalEventCounter();
        auto terminateWorkerTimer = makeUnique<Timer>([worker] {
            RELEASE_LOG_ERROR(ServiceWorker, "Service worker is taking too much time to process a background fetch event");
            worker->decrementFunctionalEventCounter();
        });
        terminateWorkerTimer->startOneShot(weakThis && weakThis->m_isProcessTerminationDelayEnabled ? defaultTerminationDelay : defaultFunctionalEventDuration);
        protect(connectionOrStatus.value())->fireBackgroundFetchEvent(serviceWorkerIdentifier, info, [terminateWorkerTimer = WTF::move(terminateWorkerTimer), worker = WTF::move(worker), callback = WTF::move(callback)](bool succeeded) mutable {
            RELEASE_LOG_ERROR_IF(!succeeded, ServiceWorker, "Background fetch event was not successfully handled");
            if (terminateWorkerTimer->isActive()) {
                worker->decrementFunctionalEventCounter();
                terminateWorkerTimer->stop();
            }
            callback();
        });
    });
}

void SWServer::fireBackgroundFetchClickEvent(SWServerRegistration& registration, BackgroundFetchInformation&& info)
{
    RefPtr worker = registration.activeWorker();
    if (!worker) {
        RELEASE_LOG_ERROR(ServiceWorker, "Cannot process background fetch click message: no active worker for scope %" PRIVATE_LOG_STRING, registration.key().scope());
        return;
    }

    fireFunctionalEvent(registration, [weakThis = WeakPtr { *this }, worker = worker.releaseNonNull(), info = WTF::move(info)](auto&& connectionOrStatus) mutable {
        if (!connectionOrStatus.has_value())
            return;

        auto serviceWorkerIdentifier = worker->identifier();

        worker->incrementFunctionalEventCounter();
        auto terminateWorkerTimer = makeUnique<Timer>([worker] {
            RELEASE_LOG_ERROR(ServiceWorker, "Service worker is taking too much time to process a background fetch click event");
            worker->decrementFunctionalEventCounter();
        });
        terminateWorkerTimer->startOneShot(weakThis && weakThis->m_isProcessTerminationDelayEnabled ? defaultTerminationDelay : defaultFunctionalEventDuration);
        protect(connectionOrStatus.value())->fireBackgroundFetchClickEvent(serviceWorkerIdentifier, info, [terminateWorkerTimer = WTF::move(terminateWorkerTimer), worker = WTF::move(worker)](bool succeeded) mutable {
            RELEASE_LOG_ERROR_IF(!succeeded, ServiceWorker, "Background fetch clickevent was not successfully handled");
            if (terminateWorkerTimer->isActive()) {
                worker->decrementFunctionalEventCounter();
                terminateWorkerTimer->stop();
            }
        });
    });
}

// https://w3c.github.io/ServiceWorker/#fire-functional-event-algorithm, just for push right now.
void SWServer::fireFunctionalEvent(SWServerRegistration& registration, CompletionHandler<void(std::expected<SWServerToContextConnection*, ShouldSkipEvent>)>&& callback)
{
    RefPtr worker = registration.activeWorker();
    if (!worker) {
        callback(makeUnexpected(ShouldSkipEvent::Yes));
        return;
    }

    // FIXME: we should check whether we can skip the event and if skipping do a soft-update.

    RELEASE_LOG(ServiceWorker, "SWServer::fireFunctionalEvent serviceWorkerID=%" PRIu64 ", state=%hhu", worker->identifier().toUInt64(), std::to_underlying(worker->state()));

    worker->whenActivated([weakThis = WeakPtr { *this }, callback = WTF::move(callback), registrationIdentifier = registration.identifier(), serviceWorkerIdentifier = worker->identifier()](bool success) mutable {
        RefPtr protectedThis = weakThis.get();
        if (!protectedThis) {
            callback(makeUnexpected(ShouldSkipEvent::No));
            return;
        }

        if (!success) {
            if (RefPtr registration = protectedThis->m_registrations.get(registrationIdentifier))
                protectedThis->softUpdate(*registration);
            callback(makeUnexpected(ShouldSkipEvent::No));
            return;
        }

        RefPtr worker = protectedThis->workerByID(serviceWorkerIdentifier);
        if (!worker) {
            callback(makeUnexpected(ShouldSkipEvent::No));
            return;
        }

        if (!worker->contextConnection())
            protectedThis->createContextConnection(worker->topSite(), worker->serviceWorkerPageIdentifier(), worker->crossOriginEmbedderPolicy().value);

        protectedThis->runServiceWorkerIfNecessary(serviceWorkerIdentifier, [callback = WTF::move(callback)](auto* contextConnection) mutable {
            if (!contextConnection) {
                callback(makeUnexpected(ShouldSkipEvent::No));
                return;
            }
            callback(contextConnection);
        });
    });
}

void SWServer::postMessageToServiceWorkerClient(ScriptExecutionContextIdentifier destinationContextIdentifier, const MessageWithMessagePorts& message, ServiceWorkerIdentifier sourceIdentifier, const SecurityOriginData& sourceOrigin, NOESCAPE const Function<void(ScriptExecutionContextIdentifier, const MessageWithMessagePorts&, const ServiceWorkerData&, const SecurityOriginData&)>& callbackIfClientIsReady)
{
    RefPtr sourceServiceWorker = workerByID(sourceIdentifier);
    if (!sourceServiceWorker)
        return;

    auto iterator = m_clientsToBeCreatedById.find(destinationContextIdentifier);
    if (iterator == m_clientsToBeCreatedById.end()) {
        callbackIfClientIsReady(destinationContextIdentifier, message, sourceServiceWorker->data(), sourceOrigin);
        return;
    }
    iterator->value.append({ message, sourceServiceWorker->data(), sourceOrigin });
}

Vector<ServiceWorkerClientPendingMessage> SWServer::releaseServiceWorkerClientPendingMessage(ScriptExecutionContextIdentifier contextIdentifier)
{
    return m_clientsToBeCreatedById.take(contextIdentifier);
}

void SWServer::setInspectable(ServiceWorkerIsInspectable inspectable)
{
    if (m_isInspectable == inspectable)
        return;

    m_isInspectable = inspectable;

    for (auto& connection : m_contextConnections.values())
        Ref { connection.get() }->setInspectable(inspectable);
}

SWServerRegistration* SWServer::getRegistration(ServiceWorkerRegistrationIdentifier identifier)
{
    return m_registrations.get(identifier);
}

void SWServer::Connection::startBackgroundFetch(ServiceWorkerRegistrationIdentifier registrationIdentifier, const String& backgroundFetchIdentifier, Vector<BackgroundFetchRequest>&& requests, BackgroundFetchOptions&& options, ExceptionOrBackgroundFetchInformationCallback&& callback)
{
    RefPtr server = m_server.get();
    if (!server) {
        callback(makeUnexpected(ExceptionData { ExceptionCode::InvalidStateError, "No server found"_s }));
        return;
    }

    RefPtr registration = server->getRegistration(registrationIdentifier);
    if (!registration) {
        callback(makeUnexpected(ExceptionData { ExceptionCode::InvalidStateError, "No registration found"_s }));
        return;
    }

    server->requestBackgroundFetchPermission({ registration->key().topOrigin(), SecurityOriginData::fromURL(registration->key().scope()) }, [weakServer = WeakPtr { *server }, registrationIdentifier, backgroundFetchIdentifier, requests = WTF::move(requests), options = WTF::move(options), callback = WTF::move(callback)](bool result) mutable {
        RefPtr server = weakServer.get();
        if (!server || !result) {
            callback(makeUnexpected(ExceptionData { ExceptionCode::NotAllowedError, "Background fetch permission is denied"_s }));
            return;
        }

        RefPtr registration = server->getRegistration(registrationIdentifier);
        if (!registration) {
            callback(makeUnexpected(ExceptionData { ExceptionCode::InvalidStateError, "No registration found"_s }));
            return;
        }
        if (!registration->activeWorker()) {
            callback(makeUnexpected(ExceptionData { ExceptionCode::TypeError, "No active worker"_s }));
            return;
        }

        protect(server->backgroundFetchEngine())->startBackgroundFetch(*registration, backgroundFetchIdentifier, WTF::move(requests), WTF::move(options), WTF::move(callback));
    });
}

BackgroundFetchEngine& SWServer::backgroundFetchEngine()
{
    if (!m_backgroundFetchEngine)
        lazyInitialize(m_backgroundFetchEngine, BackgroundFetchEngine::create(*this));
    return *m_backgroundFetchEngine;
}

bool SWServer::addHandlerIfHasControlledClients(CompletionHandler<void()>&& completionHandler)
{
    if (m_clientToControllingRegistration.isEmpty()) {
        completionHandler();
        return false;
    }

    m_controlledClientsBecomesEmptyHandlers.append(WTF::move(completionHandler));
    return true;
}

void SWServer::Connection::backgroundFetchInformation(ServiceWorkerRegistrationIdentifier registrationIdentifier, const String& backgroundFetchIdentifier, BackgroundFetchEngine::ExceptionOrBackgroundFetchInformationCallback&& callback)
{
    RefPtr server = m_server.get();
    if (!server) {
        callback(makeUnexpected(ExceptionData { ExceptionCode::InvalidStateError, "No server found"_s }));
        return;
    }

    RefPtr registration = server->getRegistration(registrationIdentifier);
    if (!registration) {
        callback(makeUnexpected(ExceptionData { ExceptionCode::InvalidStateError, "No registration found"_s }));
        return;
    }

    protect(server->backgroundFetchEngine())->backgroundFetchInformation(*registration, backgroundFetchIdentifier, WTF::move(callback));
}

void SWServer::Connection::backgroundFetchIdentifiers(ServiceWorkerRegistrationIdentifier registrationIdentifier, BackgroundFetchEngine::BackgroundFetchIdentifiersCallback&& callback)
{
    RefPtr server = m_server.get();
    if (!server) {
        callback({ });
        return;
    }

    RefPtr registration = server->getRegistration(registrationIdentifier);
    if (!registration) {
        callback({ });
        return;
    }

    protect(server->backgroundFetchEngine())->backgroundFetchIdentifiers(*registration, WTF::move(callback));
}

void SWServer::Connection::abortBackgroundFetch(ServiceWorkerRegistrationIdentifier registrationIdentifier, const String& backgroundFetchIdentifier, BackgroundFetchEngine::AbortBackgroundFetchCallback&& callback)
{
    RefPtr server = m_server.get();
    if (!server) {
        callback(false);
        return;
    }

    RefPtr registration = server->getRegistration(registrationIdentifier);
    if (!registration) {
        callback(false);
        return;
    }

    protect(server->backgroundFetchEngine())->abortBackgroundFetch(*registration, backgroundFetchIdentifier, WTF::move(callback));
}

void SWServer::Connection::matchBackgroundFetch(ServiceWorkerRegistrationIdentifier registrationIdentifier, const String& backgroundFetchIdentifier, RetrieveRecordsOptions&& options, BackgroundFetchEngine::MatchBackgroundFetchCallback&& callback)
{
    RefPtr server = m_server.get();
    if (!server) {
        callback({ });
        return;
    }

    RefPtr registration = server->getRegistration(registrationIdentifier);
    if (!registration) {
        callback({ });
        return;
    }

    protect(server->backgroundFetchEngine())->matchBackgroundFetch(*registration, backgroundFetchIdentifier, WTF::move(options), WTF::move(callback));
}

void SWServer::Connection::retrieveRecordResponse(BackgroundFetchRecordIdentifier recordIdentifier, BackgroundFetchEngine::RetrieveRecordResponseCallback&& callback)
{
    if (RefPtr server = m_server.get())
        protect(server->backgroundFetchEngine())->retrieveRecordResponse(recordIdentifier, WTF::move(callback));
    else
        callback(makeUnexpected(ExceptionData { ExceptionCode::InvalidStateError, "No server found"_s }));
}

void SWServer::Connection::retrieveRecordResponseBody(BackgroundFetchRecordIdentifier recordIdentifier, BackgroundFetchEngine::RetrieveRecordResponseBodyCallback&& callback)
{
    if (RefPtr server = m_server.get())
        protect(server->backgroundFetchEngine())->retrieveRecordResponseBody(recordIdentifier, WTF::move(callback));
    else
        callback(makeUnexpected(ResourceError { errorDomainWebKitInternal, 0, { }, "No server found"_s }));
}

#if ENABLE(CONTENT_EXTENSIONS)
void SWServer::reportNetworkUsageToAllWorkerClients(ServiceWorkerIdentifier identifier, size_t bytesTransferredOverNetworkDelta)
{
    if (RefPtr worker = workerByID(identifier)) {
        if (RefPtr connection = contextConnectionForRegistrableDomain(worker->topRegistrableDomain(), worker->crossOriginEmbedderPolicy().value)) {
            ServiceWorkerClientQueryOptions options = { true, ServiceWorkerClientType::Window };
            matchAll(*worker, options, [connection = connection.releaseNonNull(), bytesTransferredOverNetworkDelta](auto&& clientDataList) {
                for (auto& data : borrow(clientDataList))
                    connection->reportNetworkUsageToWorkerClient(data.identifier, bytesTransferredOverNetworkDelta);
            });
        }
    }
}
#endif

} // namespace WebCore
