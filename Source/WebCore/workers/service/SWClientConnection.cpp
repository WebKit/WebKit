/*
 * Copyright (C) 2017 Apple Inc. All rights reserved.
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
#include "SWClientConnection.h"

#include "BackgroundFetchInformation.h"
#include "BackgroundFetchRegistration.h"
#include "ExceptionData.h"
#include "MessageEvent.h"
#include "ResourceMonitor.h"
#include "SWContextManager.h"
#include "SecurityOrigin.h"
#include "ServiceWorkerContainer.h"
#include "ServiceWorkerGlobalScope.h"
#include "ServiceWorkerJobData.h"
#include "ServiceWorkerProvider.h"
#include "ServiceWorkerRegistration.h"
#include "ServiceWorkerRegistrationBackgroundFetchAPI.h"
#include "SharedWorkerContextManager.h"
#include "SharedWorkerThread.h"
#include "SharedWorkerThreadProxy.h"
#include "Worker.h"
#include "WorkerFetchResult.h"
#include "WorkerGlobalScope.h"
#include "WorkerSWClientConnection.h"
#include <wtf/Borrow.h>
#include <wtf/CrossThreadCopier.h>
#include <wtf/text/MakeString.h>

namespace WebCore {

static bool dispatchToContextThreadIfNecessary(const ServiceWorkerOrClientIdentifier& contextIdentifier, Function<void(ScriptExecutionContext&)>&& task)
{
    RELEASE_ASSERT(isMainThread());

    return switchOn(contextIdentifier, [&] (ScriptExecutionContextIdentifier identifier) {
        return ScriptExecutionContext::postTaskTo(identifier, WTF::move(task));
    }, [&](ServiceWorkerIdentifier identifier) {
        return SWContextManager::singleton().postTaskToServiceWorker(identifier, WTF::move(task));
    });
}

Ref<SWClientConnection> SWClientConnection::fromScriptExecutionContext(ScriptExecutionContext& context)
{
    if (auto* worker = dynamicDowncast<WorkerGlobalScope>(context))
        return static_cast<SWClientConnection&>(worker->swClientConnection());

    return ServiceWorkerProvider::singleton().serviceWorkerConnection();
}

SWClientConnection::SWClientConnection() = default;

SWClientConnection::~SWClientConnection() = default;

void SWClientConnection::scheduleJob(ServiceWorkerOrClientIdentifier contextIdentifier, const ServiceWorkerJobData& jobData)
{
    bool isNewEntry = m_scheduledJobSources.add(jobData.identifier().jobIdentifier, contextIdentifier).isNewEntry;
    ASSERT_UNUSED(isNewEntry, isNewEntry);

    scheduleJobInServer(jobData);
}

bool SWClientConnection::postTaskForJob(ServiceWorkerJobIdentifier jobIdentifier, IsJobComplete isJobComplete, Function<void(ServiceWorkerJob&)>&& task)
{
    RELEASE_ASSERT(isMainThread());

    auto iterator = m_scheduledJobSources.find(jobIdentifier);
    if (iterator == m_scheduledJobSources.end()) {
        LOG_ERROR("Job %s was not found", jobIdentifier.loggingString());
        return false;
    }
    auto isPosted = dispatchToContextThreadIfNecessary(iterator->value, [jobIdentifier, task = WTF::move(task)] (ScriptExecutionContext& context) mutable {
        if (RefPtr container = context.serviceWorkerContainer()) {
            if (RefPtr job = container->job(jobIdentifier))
                task(*job);
        }
    });
    if (isJobComplete == IsJobComplete::Yes)
        m_scheduledJobSources.remove(iterator);
    return isPosted;
}

void SWClientConnection::jobRejectedInServer(ServiceWorkerJobIdentifier jobIdentifier, ExceptionData&& exceptionData)
{
    postTaskForJob(jobIdentifier, IsJobComplete::Yes, [exceptionData = WTF::move(exceptionData)](auto& job) mutable {
        job.failedWithException(WTF::move(exceptionData).toException());
    });
}

void SWClientConnection::registrationJobResolvedInServer(ServiceWorkerJobIdentifier jobIdentifier, ServiceWorkerRegistrationData&& registrationData, ShouldNotifyWhenResolved shouldNotifyWhenResolved)
{
    auto registrationKey = registrationData.key;
    bool isPosted = postTaskForJob(jobIdentifier, IsJobComplete::Yes, [registrationData = WTF::move(registrationData), shouldNotifyWhenResolved](auto& job) mutable {
        job.resolvedWithRegistration(WTF::move(registrationData), shouldNotifyWhenResolved);
    });

    if (!isPosted && shouldNotifyWhenResolved == ShouldNotifyWhenResolved::Yes)
        didResolveRegistrationPromise(registrationKey);
}

void SWClientConnection::startScriptFetchForServer(ServiceWorkerJobIdentifier jobIdentifier, ServiceWorkerRegistrationKey&& registrationKey, FetchOptions::Cache cachePolicy)
{
    bool isPosted = postTaskForJob(jobIdentifier, IsJobComplete::No, [cachePolicy] (auto& job) {
        job.startScriptFetch(cachePolicy);
    });
    if (!isPosted)
        finishFetchingScriptInServer({ serverConnectionIdentifier(), jobIdentifier }, WTF::move(registrationKey), workerFetchError(ResourceError { errorDomainWebKitInternal, 0, { }, makeString("Failed to fetch script for service worker with scope "_s, protect(registrationKey.scope().string())) }));
}

static void postMessageToContainer(ScriptExecutionContext& context, MessageWithMessagePorts&& message, ServiceWorkerData&& sourceData, const SecurityOriginData& sourceOrigin)
{
    if (RefPtr container = context.ensureServiceWorkerContainer())
        container->postMessage(WTF::move(message), WTF::move(sourceData), sourceOrigin.securityOrigin());
}

void SWClientConnection::dispatchMessageToServiceWorkerClient(ScriptExecutionContextIdentifier destinationContextIdentifier, MessageWithMessagePorts&& message, ServiceWorkerData&& sourceData, const SecurityOriginData& sourceOrigin, CompletionHandlerCallingScope&& messageDispatched)
{
    RELEASE_ASSERT(isMainThread());

    if (auto* destinationDocument = Document::allDocumentsMap().get(destinationContextIdentifier)) {
        postMessageToContainer(*destinationDocument, WTF::move(message), WTF::move(sourceData), sourceOrigin);
        return;
    }
    ScriptExecutionContext::postTaskTo(destinationContextIdentifier, [message = WTF::move(message), sourceData = WTF::move(sourceData), sourceOrigin, messageDispatched = WTF::move(messageDispatched)](auto& context) mutable {
        postMessageToContainer(context, WTF::move(message), WTF::move(sourceData), sourceOrigin);
    });
}

static void forDedicatedAndSharedWorkers(NOESCAPE const Function<Function<void(ScriptExecutionContext&)>()>& callback)
{
    Worker::forEachWorker(callback);
    SharedWorkerContextManager::singleton().forEachSharedWorker(callback);
}

void SWClientConnection::updateRegistrationState(ServiceWorkerRegistrationIdentifier identifier, ServiceWorkerRegistrationState state, const std::optional<ServiceWorkerData>& serviceWorkerData)
{
    RELEASE_ASSERT(isMainThread());

    for (auto& weakDocument : Document::allDocuments()) {
        auto* document = weakDocument.get();
        if (RefPtr container = document ? document->serviceWorkerContainer() : nullptr)
            container->updateRegistrationState(identifier, state, serviceWorkerData);
    }

    forDedicatedAndSharedWorkers([identifier, state, &serviceWorkerData] {
        return [identifier, state, serviceWorkerData = std::optional<ServiceWorkerData> { serviceWorkerData }](auto& context) mutable {
            if (RefPtr container = context.serviceWorkerContainer())
                container->updateRegistrationState(identifier, state, WTF::move(serviceWorkerData));
        };
    });
}

void SWClientConnection::updateWorkerState(ServiceWorkerIdentifier identifier, ServiceWorkerState state)
{
    RELEASE_ASSERT(isMainThread());

    for (auto& weakDocument : Document::allDocuments()) {
        auto* document = weakDocument.get();
        if (RefPtr container = document ? document->serviceWorkerContainer() : nullptr)
            container->updateWorkerState(identifier, state);
    }

    forDedicatedAndSharedWorkers([identifier, state] {
        return [identifier, state] (auto& context) {
            if (RefPtr container = context.serviceWorkerContainer())
                container->updateWorkerState(identifier, state);
        };
    });
}

void SWClientConnection::fireUpdateFoundEvent(ServiceWorkerRegistrationIdentifier identifier)
{
    RELEASE_ASSERT(isMainThread());

    for (auto& weakDocument : Document::allDocuments()) {
        auto* document = weakDocument.get();
        if (RefPtr container = document ? document->serviceWorkerContainer() : nullptr)
            container->queueTaskToFireUpdateFoundEvent(identifier);
    }

    forDedicatedAndSharedWorkers([identifier] {
        return [identifier] (auto& context) {
            if (RefPtr container = context.serviceWorkerContainer())
                container->queueTaskToFireUpdateFoundEvent(identifier);
        };
    });
}

void SWClientConnection::setRegistrationLastUpdateTime(ServiceWorkerRegistrationIdentifier identifier, WallTime lastUpdateTime)
{
    RELEASE_ASSERT(isMainThread());

    for (auto& weakDocument : Document::allDocuments()) {
        auto* document = weakDocument.get();
        if (RefPtr container = document ? document->serviceWorkerContainer() : nullptr) {
            if (auto* registration = container->registration(identifier))
                registration->setLastUpdateTime(lastUpdateTime);
        }
    }

    forDedicatedAndSharedWorkers([identifier, lastUpdateTime] {
        return [identifier, lastUpdateTime] (auto& context) {
            if (RefPtr container = context.serviceWorkerContainer()) {
                if (auto* registration = container->registration(identifier))
                    registration->setLastUpdateTime(lastUpdateTime);
            }
        };
    });
}

void SWClientConnection::setRegistrationUpdateViaCache(ServiceWorkerRegistrationIdentifier identifier, ServiceWorkerUpdateViaCache updateViaCache)
{
    RELEASE_ASSERT(isMainThread());

    for (auto& weakDocument : Document::allDocuments()) {
        auto* document = weakDocument.get();
        if (RefPtr container = document ? document->serviceWorkerContainer() : nullptr) {
            if (auto* registration = container->registration(identifier))
                registration->setUpdateViaCache(updateViaCache);
        }
    }

    forDedicatedAndSharedWorkers([identifier, updateViaCache] {
        return [identifier, updateViaCache] (auto& context) {
            if (RefPtr container = context.serviceWorkerContainer()) {
                if (RefPtr registration = container->registration(identifier))
                    registration->setUpdateViaCache(updateViaCache);
            }
        };
    });
}

static void forAllWorkers(NOESCAPE const Function<Function<void(ScriptExecutionContext&)>()>& callback)
{
    SWContextManager::singleton().forEachServiceWorker(callback);
    forDedicatedAndSharedWorkers(callback);
}

void SWClientConnection::updateBackgroundFetchRegistration(const BackgroundFetchInformation& information)
{
    for (auto& weakDocument : Document::allDocuments()) {
        if (auto* document = weakDocument.get())
            BackgroundFetchRegistration::updateIfExisting(*document, information);
    }

    // FIXME: this code path for service worker should follow background fetch event code path.
    forAllWorkers([&information] {
        return [information](auto& context) {
            BackgroundFetchRegistration::updateIfExisting(context, information);
        };
    });
}

static void updateController(ScriptExecutionContext& context, const std::optional<ServiceWorkerData>& newController)
{
    if (newController)
        context.setActiveServiceWorker(ServiceWorker::getOrCreate(context, ServiceWorkerData { *newController }));
    else
        context.setActiveServiceWorker(nullptr);
    if (RefPtr container = context.serviceWorkerContainer())
        container->queueTaskToDispatchControllerChangeEvent();
}

void SWClientConnection::notifyClientsOfControllerChange(const HashSet<ScriptExecutionContextIdentifier>& contextIdentifiers, std::optional<ServiceWorkerData>&& newController)
{
    RELEASE_ASSERT(isMainThread());
    ASSERT(!contextIdentifiers.isEmpty());

    for (auto& clientIdentifier : contextIdentifiers) {
        if (auto* document = Document::allDocumentsMap().get(clientIdentifier)) {
            updateController(*document, newController);
            continue;
        }
        bool wasDispatched = ScriptExecutionContext::postTaskTo(clientIdentifier, [newController](auto& context) mutable {
            updateController(context, newController);
        });
        if (wasDispatched)
            continue;
        if (RefPtr sharedWorker = SharedWorkerThreadProxy::byIdentifier(clientIdentifier)) {
            sharedWorker->thread().runLoop().postTask([newController](auto& context) mutable {
                updateController(context, newController);
            });
            continue;
        }
    }
}

void SWClientConnection::clearPendingJobs()
{
    RELEASE_ASSERT(isMainThread());

    auto jobSources = WTF::move(m_scheduledJobSources);
    for (auto& keyValue : borrow(jobSources)) {
        dispatchToContextThreadIfNecessary(keyValue.value, [identifier = keyValue.key] (auto& context) {
            if (RefPtr container = context.serviceWorkerContainer()) {
                if (RefPtr job = container->job(identifier))
                    job->failedWithException(Exception { ExceptionCode::TypeError, "Internal error"_s });
            }
        });
    }
}

void SWClientConnection::registerServiceWorkerClients()
{
    for (auto& weakDocument : Document::allDocuments()) {
        if (auto* document = weakDocument.get())
            document->updateServiceWorkerClientData();
    }

    SharedWorkerContextManager::singleton().forEachSharedWorker([] { return [] (auto& context) { context.updateServiceWorkerClientData(); }; });
    Worker::forEachWorker([] { return [] (auto& context) { context.updateServiceWorkerClientData(); }; });
}

#if ENABLE(CONTENT_EXTENSIONS)
void SWClientConnection::reportNetworkUsageToWorkerClient(ScriptExecutionContextIdentifier destinationContextIdentifier, uint64_t bytesTransferredOverNetworkDelta)
{
    RELEASE_ASSERT(isMainThread());

    if (auto* destinationDocument = Document::allDocumentsMap().get(destinationContextIdentifier)) {
        if (RefPtr resourceMonitor = destinationDocument->resourceMonitorIfExists())
            resourceMonitor->addNetworkUsage(bytesTransferredOverNetworkDelta);
    }
}
#endif

} // namespace WebCore
