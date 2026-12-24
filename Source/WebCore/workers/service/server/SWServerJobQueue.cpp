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
#include "SWServerJobQueue.h"

#include "ExceptionData.h"
#include "Logging.h"
#include "SWServer.h"
#include "SWServerRegistration.h"
#include "SWServerWorker.h"
#include "SecurityOrigin.h"
#include "ServiceWorkerContextData.h"
#include "ServiceWorkerRegistrationData.h"
#include "ServiceWorkerUpdateViaCache.h"
#include "WorkerFetchResult.h"
#include "WorkerType.h"
#include <wtf/TZoneMallocInlines.h>
#include <wtf/text/MakeString.h>

namespace WebCore {

WTF_MAKE_TZONE_ALLOCATED_IMPL(SWServerJobQueue);
WTF_MAKE_TZONE_ALLOCATED_IMPL(SWServerJobQueue::Job);

SWServerJobQueue::SWServerJobQueue(SWServer& server, const ServiceWorkerRegistrationKey& key)
    : m_jobTimer(*this, &SWServerJobQueue::runNextJobSynchronously)
    , m_server(server)
    , m_registrationKey(key)
{
}

SWServerJobQueue::~SWServerJobQueue() = default;

bool SWServerJobQueue::isCurrentlyProcessingJob(const ServiceWorkerJobDataIdentifier& jobDataIdentifier) const
{
    return !m_jobQueue.isEmpty() && firstJob().data().identifier() == jobDataIdentifier;
}

static bool doCertificatesMatch(const CertificateInfo& first, const CertificateInfo& second)
{
#if PLATFORM(COCOA)
    return first.trust() == second.trust() || certificatesMatch(first.trust().get(), second.trust().get());
#else
    // FIXME: Add support for certificate matching in CertificateInfo.
    UNUSED_PARAM(first);
    UNUSED_PARAM(second);
    return true;
#endif
}

void SWServerJobQueue::scriptFetchFinished(const ServiceWorkerJobDataIdentifier& jobDataIdentifier, const std::optional<ProcessIdentifier>& requestingProcessIdentifier, WorkerFetchResult&& result)
{
    if (!isCurrentlyProcessingJob(jobDataIdentifier))
        return;

    Ref job = firstJob();

    Ref server = m_server.get();
    RefPtr registration = server->getRegistration(m_registrationKey);
    if (!registration)
        return;

    RefPtr newestWorker = registration->getNewestWorker();

    if (!result.error.isNull()) {
        // Invoke Reject Job Promise with job and TypeError.
        server->rejectJob(job->data(), ExceptionData { ExceptionCode::TypeError, makeString("Script URL "_s, protect(job->data().scriptURL.string()), " fetch resulted in error: "_s, result.error.localizedDescription()) });

        // If newestWorker is null, invoke Clear Registration algorithm passing registration as its argument.
        if (!newestWorker)
            registration->clear(); // Will destroy the registration.

        // Invoke Finish Job with job and abort these steps.
        finishCurrentJob();
        return;
    }

    registration->setLastUpdateTime(WallTime::now());

    // If the newest worker needs script loading (lazy import from store), load scripts before comparison.
    if (newestWorker && newestWorker->needsScriptLoading()) {
        server->loadWorkerScripts(*newestWorker, [weakThis = WeakPtr { *this }, jobDataIdentifier, requestingProcessIdentifier, result = WTF::move(result)](auto) mutable {
            if (CheckedPtr checkedThis = weakThis.get())
                checkedThis->scriptFetchFinished(jobDataIdentifier, requestingProcessIdentifier, WTF::move(result));
        });
        return;
    }

    // If newestWorker is not null, newestWorker's script url equals job's script url with the exclude fragments
    // flag set, and script's source text is a byte-for-byte match with newestWorker's script resource's source
    // text, then:
    if (newestWorker && equalIgnoringFragmentIdentifier(newestWorker->scriptURL(), job->data().scriptURL) && newestWorker->type() == job->data().workerType && result.script == newestWorker->script() && doCertificatesMatch(result.certificateInfo, newestWorker->certificateInfo()) && result.ipAddressSpace == newestWorker->ipAddressSpace()) {

        auto scriptURLs = newestWorker->importedScriptURLs();
        if (!scriptURLs.isEmpty()) {
            m_workerFetchResult = WTF::move(result);
            server->refreshImportedScripts(job->data(), *registration, scriptURLs, requestingProcessIdentifier);
            return;
        }

        // FIXME: for non classic scripts, check the script’s module record's [[ECMAScriptCode]].

        RELEASE_LOG(ServiceWorker, "%p - SWServerJobQueue::scriptFetchFinished, script, certificate and imported scripts are matching for registrationID=%" PRIu64, this, registration->identifier().toUInt64());
        scriptAndImportedScriptsFetchFinished(job, *registration);
        return;
    }

    server->updateWorker(job->data().identifier(), requestingProcessIdentifier, *registration, job->data().scriptURL, result.script, result.certificateInfo, result.contentSecurityPolicy, result.crossOriginEmbedderPolicy, result.ipAddressSpace, result.referrerPolicy, job->data().workerType, { }, job->data().serviceWorkerPageIdentifier());
}

void SWServerJobQueue::importedScriptsFetchFinished(const ServiceWorkerJobDataIdentifier& jobDataIdentifier, const Vector<std::pair<URL, ScriptBuffer>>& importedScripts, const std::optional<ProcessIdentifier>& requestingProcessIdentifier)
{
    if (!isCurrentlyProcessingJob(jobDataIdentifier))
        return;

    Ref job = firstJob();

    RefPtr registration = protect(server())->getRegistration(m_registrationKey);
    if (!registration)
        return;

    RefPtr newestWorker = registration->getNewestWorker();
    if (newestWorker && newestWorker->matchingImportedScripts(importedScripts)) {
        RELEASE_LOG(ServiceWorker, "%p - SWServerJobQueue::importedScriptsFetchFinished, script, certificate and imported scripts are matching for registrationID=%" PRIu64, this, registration->identifier().toUInt64());
        scriptAndImportedScriptsFetchFinished(job, *registration);
        return;
    }

    protect(server())->updateWorker(job->data().identifier(), requestingProcessIdentifier, *registration, job->data().scriptURL, m_workerFetchResult.script, m_workerFetchResult.certificateInfo, m_workerFetchResult.contentSecurityPolicy, m_workerFetchResult.crossOriginEmbedderPolicy, m_workerFetchResult.ipAddressSpace, m_workerFetchResult.referrerPolicy, job->data().workerType, { }, job->data().serviceWorkerPageIdentifier());
}

void SWServerJobQueue::scriptAndImportedScriptsFetchFinished(Job& job, SWServerRegistration& registration)
{
    // Invoke Resolve Job Promise with job and registration.
    protect(server())->resolveRegistrationJob(job.data(), registration.data(), ShouldNotifyWhenResolved::No);

    // Invoke Finish Job with job and abort these steps.
    finishCurrentJob();
}

// https://w3c.github.io/ServiceWorker/#update-algorithm
void SWServerJobQueue::scriptContextFailedToStart(const ServiceWorkerJobDataIdentifier& jobDataIdentifier, ServiceWorkerIdentifier, const String& message)
{
    if (!isCurrentlyProcessingJob(jobDataIdentifier))
        return;

    // If an uncaught runtime script error occurs during the above step, then:
    Ref server = m_server.get();
    RefPtr registration = server->getRegistration(m_registrationKey);
    ASSERT(registration);
    if (!registration || !registration->preInstallationWorker()) {
        RELEASE_LOG_ERROR(ServiceWorker, "SWServerJobQueue::scriptContextFailedToStart registration is null (%d) or pre installation worker is null", !registration);
        return;
    }

    ASSERT(registration->preInstallationWorker());
    protect(registration->preInstallationWorker())->terminate();
    rejectInstall(jobDataIdentifier, message);
}

void SWServerJobQueue::rejectInstall(const ServiceWorkerJobDataIdentifier& jobDataIdentifier, const String& message)
{
    if (!isCurrentlyProcessingJob(jobDataIdentifier))
        return;

    // Invoke Reject Job Promise with job and TypeError.
    Ref server = m_server;
    server->rejectJob(firstJob().data(), { ExceptionCode::TypeError, message });

    if (RefPtr registration = server->getRegistration(m_registrationKey)) {
        registration->setPreInstallationWorker(nullptr);

        // If newestWorker is null, invoke Clear Registration algorithm passing registration as its argument.
        if (!registration->getNewestWorker())
            registration->clear(); // Will destroy the registration.
    }

    // Invoke Finish Job with job and abort these steps.
    finishCurrentJob();
}

void SWServerJobQueue::willInstallWorker(ServiceWorkerIdentifier identifier)
{
    protect(firstJob())->setWorkerIdentifier(identifier);
}

bool SWServerJobQueue::isInstallingWorker(const SWServerWorker& worker) const
{
    return !m_jobQueue.isEmpty() && firstJob().workerIdentifier() == worker.identifier();
}

std::optional<ServiceWorkerContextData> SWServerJobQueue::takeContextDataForRestart(SWServerWorker& worker)
{
    if (!isInstallingWorker(worker) || !worker.isRunning())
        return std::nullopt;

    Ref job = firstJob();
    RefPtr registration = worker.registration();
    if (job->didRestartWorker() || !registration || registration->preInstallationWorker() != &worker)
        return std::nullopt;

    job->setDidRestartWorker();
    job->setWorkerIdentifier(std::nullopt);
    registration->setPreInstallationWorker(nullptr);

    auto contextData = worker.contextData();
    contextData.jobDataIdentifier = job->data().identifier();
    contextData.serviceWorkerIdentifier = ServiceWorkerIdentifier::generate();
    contextData.scriptResourceMap.clear();
    return contextData;
}

void SWServerJobQueue::workerContextTerminated(SWServerWorker& worker)
{
    bool isWorkerOfCurrentJob = isInstallingWorker(worker);
    RefPtr registration = worker.registration();
    if (isWorkerOfCurrentJob && worker.state() == ServiceWorkerState::Parsed) {
        constexpr auto message = "Service worker was terminated before it started"_s;
        if (registration && registration->preInstallationWorker() == &worker)
            rejectInstall(firstJob().data().identifier(), message);
        else
            rejectCurrentJob(ExceptionData { ExceptionCode::TypeError, message });
        return;
    }

    // didResolveRegistrationPromise() finishes the job once the client has its registration.
    if (isWorkerOfCurrentJob && firstJob().isResolvingRegistrationPromise()) {
        protect(firstJob())->setWorkerIdentifier(std::nullopt);
        return;
    }

    if (isWorkerOfCurrentJob)
        finishCurrentJob();
    if (registration && registration->installingWorker() == &worker)
        installFailed(*registration, worker);
}

void SWServerJobQueue::scriptContextStarted(const ServiceWorkerJobDataIdentifier& jobDataIdentifier, ServiceWorkerIdentifier identifier)
{
    if (!isCurrentlyProcessingJob(jobDataIdentifier))
        return;

    RefPtr registration = protect(server())->getRegistration(m_registrationKey);
    ASSERT(registration);
    if (!registration) {
        RELEASE_LOG_ERROR(ServiceWorker, "SWServerJobQueue::scriptContextStarted registration is null");
        return;
    }

    install(*registration, identifier);
}

// https://w3c.github.io/ServiceWorker/#install
void SWServerJobQueue::install(SWServerRegistration& registration, ServiceWorkerIdentifier installingWorker)
{
    // The Install algorithm should never be invoked with a null worker.
    Ref server = m_server.get();
    RefPtr worker = server->workerByID(installingWorker);
    RELEASE_ASSERT(worker);

    ASSERT(registration.preInstallationWorker() == worker.get());
    registration.setPreInstallationWorker(nullptr);

    registration.updateRegistrationState(ServiceWorkerRegistrationState::Installing, worker.get());
    registration.updateWorkerState(*worker, ServiceWorkerState::Installing);

    // Invoke Resolve Job Promise with job and registration.
    Ref job = firstJob();
    job->setIsResolvingRegistrationPromise(true);
    server->resolveRegistrationJob(job->data(), registration.data(), ShouldNotifyWhenResolved::Yes);

    // FIXME: https://bugs.webkit.org/show_bug.cgi?id=215122. We do not need to wait for the registration promise to resolve to continue the install steps.
}

// https://w3c.github.io/ServiceWorker/#install (after resolving promise).
void SWServerJobQueue::didResolveRegistrationPromise()
{
    if (m_jobQueue.isEmpty() || !firstJob().isResolvingRegistrationPromise())
        return;

    protect(firstJob())->setIsResolvingRegistrationPromise(false);

    Ref server = m_server.get();
    RefPtr registration = server->getRegistration(m_registrationKey);
    if (!registration || !registration->installingWorker()) {
        RELEASE_LOG_ERROR(ServiceWorker, "%p - SWServerJobQueue::didResolveRegistrationPromise with null registration (%d) or null worker", this, !!registration);
        finishCurrentJob();
        return;
    }

    RELEASE_LOG(ServiceWorker, "%p - SWServerJobQueue::didResolveRegistrationPromise: RegistrationID=%" PRIu64 ". Now proceeding with install", this, registration->identifier().toUInt64());

    // Queue a task to fire an event named updatefound at all the ServiceWorkerRegistration objects
    // for all the service worker clients whose creation URL matches registration's scope url and
    // all the service workers whose containing service worker registration is registration.
    registration->fireUpdateFoundEvent();

    Ref installingWorker = *registration->installingWorker();
    if (!isInstallingWorker(installingWorker)) {
        finishCurrentJob();
        installFailed(*registration, installingWorker);
        return;
    }

    // Queue a task to fire the InstallEvent.
    server->fireInstallEvent(installingWorker);
}

// https://w3c.github.io/ServiceWorker/#install
void SWServerJobQueue::didFinishInstall(const ServiceWorkerJobDataIdentifier& jobDataIdentifier, SWServerWorker& worker, bool wasSuccessful)
{
    if (!isCurrentlyProcessingJob(jobDataIdentifier))
        return;

    RefPtr registration = worker.registration();
    ASSERT(registration);
    ASSERT(registration->installingWorker() == &worker);

    if (!wasSuccessful) {
        finishCurrentJob();
        installFailed(*registration, worker);
        return;
    }

    if (RefPtr waitingWorker = registration->waitingWorker()) {
        waitingWorker->terminate();
        registration->updateWorkerState(*waitingWorker, ServiceWorkerState::Redundant);
    }

    registration->updateRegistrationState(ServiceWorkerRegistrationState::Waiting, &worker);
    registration->updateRegistrationState(ServiceWorkerRegistrationState::Installing, nullptr);
    registration->updateWorkerState(worker, ServiceWorkerState::Installed);

    finishCurrentJob();

    // FIXME: Wait for all the tasks queued by Update Worker State invoked in this algorithm have executed.
    registration->tryActivate();
}

void SWServerJobQueue::installFailed(SWServerRegistration& registration, SWServerWorker& worker)
{
    worker.terminate();

    // Run the Update Registration State algorithm passing registration, "installing" and null as the arguments.
    registration.updateRegistrationState(ServiceWorkerRegistrationState::Installing, nullptr);
    // Run the Update Worker State algorithm passing registration's installing worker and redundant as the arguments.
    registration.updateWorkerState(worker, ServiceWorkerState::Redundant);

    // If newestWorker is null, invoke Clear Registration algorithm passing registration as its argument.
    bool isAnotherJobRunning = !m_jobQueue.isEmpty() && !m_jobTimer.isActive();
    if (!registration.getNewestWorker() && !isAnotherJobRunning)
        registration.clear(); // Will destroy the registration.
}

// https://w3c.github.io/ServiceWorker/#run-job
void SWServerJobQueue::runNextJob()
{
    ASSERT(!m_jobQueue.isEmpty());
    ASSERT(!m_jobTimer.isActive());
    m_jobTimer.startOneShot(0_s);
}

void SWServerJobQueue::runNextJobSynchronously()
{
    ASSERT(!m_jobQueue.isEmpty());
    if (m_jobQueue.isEmpty())
        return;

    Ref job = firstJob();
    switch (job->data().type) {
    case ServiceWorkerJobType::Register:
        runRegisterJob(job);
        return;
    case ServiceWorkerJobType::Unregister:
        runUnregisterJob(job);
        return;
    case ServiceWorkerJobType::Update:
        runUpdateJob(job);
        return;
    }

    ASSERT_NOT_REACHED();
}

// https://w3c.github.io/ServiceWorker/#register-algorithm
void SWServerJobQueue::runRegisterJob(Job& job)
{
    ASSERT(job.data().type == ServiceWorkerJobType::Register);
    ASSERT(job.data().registrationOptions);

    Ref server = m_server.get();
    if (!job.data().isFromServiceWorkerPage && !shouldTreatAsPotentiallyTrustworthy(job.data().scriptURL) && !server->canHandleScheme(job.data().scriptURL.protocol()))
        return rejectCurrentJob(ExceptionData { ExceptionCode::SecurityError, "Script URL is not potentially trustworthy"_s });

    // If the origin of job's script url is not job's referrer's origin, then:
    if (!protocolHostAndPortAreEqual(job.data().scriptURL, job.data().clientCreationURL))
        return rejectCurrentJob(ExceptionData { ExceptionCode::SecurityError, "Script origin does not match the registering client's origin"_s });

    // If the origin of job's scope url is not job's referrer's origin, then:
    if (!protocolHostAndPortAreEqual(job.data().scopeURL, job.data().clientCreationURL))
        return rejectCurrentJob(ExceptionData { ExceptionCode::SecurityError, "Scope origin does not match the registering client's origin"_s });

    // If registration is not null (in our parlance "empty"), then:
    if (RefPtr registration = server->getRegistration(m_registrationKey)) {
        if (job.data().isFromServiceWorkerPage) {
            if (auto serviceWorkerPageIdentifier = job.data().serviceWorkerPageIdentifier())
                server->didReconnectServiceWorkerPage(*registration, *serviceWorkerPageIdentifier);
        }

        RefPtr newestWorker = registration->getNewestWorker();
        if (newestWorker && equalIgnoringFragmentIdentifier(job.data().scriptURL, newestWorker->scriptURL()) && job.data().workerType == newestWorker->type() && job.data().registrationOptions->updateViaCache == registration->updateViaCache()) {
            RELEASE_LOG(ServiceWorker, "%p - SWServerJobQueue::runRegisterJob: Found directly reusable registration %" PRIu64 " for job %s (DONE)", this, registration->identifier().toUInt64(), job.data().identifier().loggingString());
            server->resolveRegistrationJob(job.data(), registration->data(), ShouldNotifyWhenResolved::No);
            finishCurrentJob();
            return;
        }
        // This is not specified yet (https://github.com/w3c/ServiceWorker/issues/1189).
        if (registration->updateViaCache() != job.data().registrationOptions->updateViaCache)
            registration->setUpdateViaCache(job.data().registrationOptions->updateViaCache);
        RELEASE_LOG(ServiceWorker, "%p - SWServerJobQueue::runRegisterJob: Found registration %" PRIu64 " for job %s but it needs updating", this, registration->identifier().toUInt64(), job.data().identifier().loggingString());
    } else {
        Ref newRegistration = SWServerRegistration::create(server.get(), m_registrationKey, job.data().registrationOptions->updateViaCache, job.data().scopeURL, job.data().scriptURL, job.data().serviceWorkerPageIdentifier(), NavigationPreloadState::defaultValue());
        server->addRegistration(WTF::move(newRegistration));

        RELEASE_LOG(ServiceWorker, "%p - SWServerJobQueue::runRegisterJob: No existing registration for job %s, constructing a new one.", this, job.data().identifier().loggingString());
    }

    runUpdateJob(job);
}

// https://w3c.github.io/ServiceWorker/#unregister-algorithm
void SWServerJobQueue::runUnregisterJob(Job& job)
{
    // If the origin of job's scope url is not job's client's origin, then:
    if (!protocolHostAndPortAreEqual(job.data().scopeURL, job.data().clientCreationURL))
        return rejectCurrentJob(ExceptionData { ExceptionCode::SecurityError, "Origin of scope URL does not match the client's origin"_s });

    // Let registration be the result of running "Get Registration" algorithm passing job's scope url as the argument.
    Ref server = m_server.get();
    RefPtr registration = server->getRegistration(m_registrationKey);

    // If registration is null, then:
    if (!registration) {
        // Invoke Resolve Job Promise with job and false.
        server->resolveUnregistrationJob(job.data(), m_registrationKey, false);
        finishCurrentJob();
        return;
    }
    
    // Remove scope to registration map[job’s scope url].
    server->removeFromScopeToRegistrationMap(m_registrationKey);

    // Invoke Resolve Job Promise with job and true.
    server->resolveUnregistrationJob(job.data(), m_registrationKey, true);

    // Invoke Try Clear Registration with registration.
    registration->tryClear(); // This may destroy the registration.
    finishCurrentJob();
}

// https://w3c.github.io/ServiceWorker/#update-algorithm
void SWServerJobQueue::runUpdateJob(Job& job)
{
    // Let registration be the result of running the Get Registration algorithm passing job's scope url as the argument.
    Ref server = m_server.get();
    RefPtr registration = server->getRegistration(m_registrationKey);

    // If registration is null (in our parlance "empty") or registration's uninstalling flag is set, then:
    if (!registration)
        return rejectCurrentJob(ExceptionData { ExceptionCode::TypeError, "Cannot update a null/nonexistent service worker registration"_s });

    // Let newestWorker be the result of running Get Newest Worker algorithm passing registration as the argument.
    RefPtr newestWorker = registration->getNewestWorker();

    // If job’s type is update, and newestWorker is not null and its script url does not equal job’s script url, then:
    if (job.data().type == ServiceWorkerJobType::Update && newestWorker && !equalIgnoringFragmentIdentifier(job.data().scriptURL, newestWorker->scriptURL()))
        return rejectCurrentJob(ExceptionData { ExceptionCode::TypeError, "Cannot update a service worker with a requested script URL whose newest worker has a different script URL"_s });

    server->startScriptFetch(job.data(), *registration);
}

void SWServerJobQueue::rejectCurrentJob(const ExceptionData& exceptionData)
{
    protect(server())->rejectJob(firstJob().data(), exceptionData);

    finishCurrentJob();
}

// https://w3c.github.io/ServiceWorker/#finish-job
void SWServerJobQueue::finishCurrentJob()
{
    ASSERT(!m_jobTimer.isActive());

    m_jobQueue.removeFirst();
    if (!m_jobQueue.isEmpty())
        runNextJob();
}

void SWServerJobQueue::removeAllJobsMatching(NOESCAPE const Function<bool(const ServiceWorkerJobData&)>& matches)
{
    bool isFirst = true;
    bool didRemoveFirstJob = false;
    m_jobQueue.removeAllMatching([&](auto& job) {
        bool shouldRemove = matches(job->data());
        if (isFirst) {
            isFirst = false;
            if (shouldRemove)
                didRemoveFirstJob = true;
        }
        return shouldRemove;
    });

    if (m_jobTimer.isActive()) {
        if (m_jobQueue.isEmpty())
            m_jobTimer.stop();
    } else if (didRemoveFirstJob && !m_jobQueue.isEmpty())
        runNextJob();

    if (!didRemoveFirstJob)
        return;

    RefPtr registration = protect(server())->getRegistration(m_registrationKey);
    RefPtr installingWorker = registration ? registration->installingWorker() : nullptr;
    if (installingWorker && installingWorker->isNotRunning())
        installFailed(*registration, *installingWorker);
}

void SWServerJobQueue::cancelJobsFromConnection(SWServerConnectionIdentifier connectionIdentifier)
{
    removeAllJobsMatching([connectionIdentifier](auto& job) {
        return job.identifier().connectionIdentifier == connectionIdentifier;
    });
}

void SWServerJobQueue::cancelJobsFromServiceWorker(ServiceWorkerIdentifier serviceWorkerIdentifier)
{
    removeAllJobsMatching([serviceWorkerIdentifier](auto& job) {
        return std::holds_alternative<ServiceWorkerIdentifier>(job.sourceContext) && std::get<ServiceWorkerIdentifier>(job.sourceContext) == serviceWorkerIdentifier;
    });
}

} // namespace WebCore
