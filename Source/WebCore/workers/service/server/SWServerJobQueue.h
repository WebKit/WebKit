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

#pragma once

#include "SWServer.h"
#include "ServiceWorkerJobData.h"
#include "Timer.h"
#include "WorkerFetchResult.h"
#include <wtf/CheckedPtr.h>
#include <wtf/Deque.h>
#include <wtf/RefCounted.h>
#include <wtf/TZoneMalloc.h>

namespace WebCore {

class SWServerWorker;
class ServiceWorkerJob;
struct ServiceWorkerContextData;
struct WorkerFetchResult;

class SWServerJobQueue final : public CanMakeCheckedPtr<SWServerJobQueue>, public CanMakeWeakPtr<SWServerJobQueue> {
    WTF_MAKE_TZONE_ALLOCATED(SWServerJobQueue);
    WTF_OVERRIDE_DELETE_FOR_CHECKED_PTR(SWServerJobQueue);
public:
    class Job final : public RefCounted<Job> {
        WTF_MAKE_TZONE_ALLOCATED(Job);
    public:
        static Ref<Job> create(ServiceWorkerJobData&& data) { return adoptRef(*new Job(WTF::move(data))); }

        const ServiceWorkerJobData& data() const LIFETIME_BOUND { return m_data; }

        std::optional<ServiceWorkerIdentifier> workerIdentifier() const { return m_workerIdentifier; }
        void setWorkerIdentifier(std::optional<ServiceWorkerIdentifier> identifier) { m_workerIdentifier = identifier; }

        bool didRestartWorker() const { return m_didRestartWorker; }
        void setDidRestartWorker() { m_didRestartWorker = true; }

        bool isResolvingRegistrationPromise() const { return m_isResolvingRegistrationPromise; }
        void setIsResolvingRegistrationPromise(bool isResolving) { m_isResolvingRegistrationPromise = isResolving; }

    private:
        explicit Job(ServiceWorkerJobData&& data)
            : m_data(WTF::move(data))
        {
        }

        const ServiceWorkerJobData m_data;
        std::optional<ServiceWorkerIdentifier> m_workerIdentifier;
        bool m_didRestartWorker { false };
        bool m_isResolvingRegistrationPromise { false };
    };

    explicit SWServerJobQueue(SWServer&, const ServiceWorkerRegistrationKey&);
    SWServerJobQueue(const SWServerRegistration&) = delete;
    ~SWServerJobQueue();

    Job& firstJob() const { return m_jobQueue.first(); }
    Job& lastJob() const { return m_jobQueue.last(); }
    void enqueueJob(ServiceWorkerJobData&& jobData) { m_jobQueue.append(Job::create(WTF::move(jobData))); }
    size_t size() const { return m_jobQueue.size(); }

    void runNextJob();

    void scriptFetchFinished(const ServiceWorkerJobDataIdentifier&, const std::optional<ProcessIdentifier>&, WorkerFetchResult&&);
    void importedScriptsFetchFinished(const ServiceWorkerJobDataIdentifier&, const Vector<std::pair<URL, ScriptBuffer>>&, const std::optional<ProcessIdentifier>&);
    void scriptContextFailedToStart(const ServiceWorkerJobDataIdentifier&, ServiceWorkerIdentifier, const String& message);
    void scriptContextStarted(const ServiceWorkerJobDataIdentifier&, ServiceWorkerIdentifier);
    void didFinishInstall(const ServiceWorkerJobDataIdentifier&, SWServerWorker&, bool wasSuccessful);
    void didResolveRegistrationPromise();
    void willInstallWorker(ServiceWorkerIdentifier);
    void rejectInstall(const ServiceWorkerJobDataIdentifier&, const String& message);
    void workerContextTerminated(SWServerWorker&);
    std::optional<ServiceWorkerContextData> takeContextDataForRestart(SWServerWorker&);
    void cancelJobsFromConnection(SWServerConnectionIdentifier);
    void cancelJobsFromServiceWorker(ServiceWorkerIdentifier);

    NODELETE bool isCurrentlyProcessingJob(const ServiceWorkerJobDataIdentifier&) const;

private:
    void jobTimerFired();
    void runNextJobSynchronously();
    void rejectCurrentJob(const ExceptionData&);
    void finishCurrentJob();

    void runRegisterJob(Job&);
    void runUnregisterJob(Job&);
    void runUpdateJob(Job&);

    void install(SWServerRegistration&, ServiceWorkerIdentifier);
    void installFailed(SWServerRegistration&, SWServerWorker&);
    NODELETE bool isInstallingWorker(const SWServerWorker&) const;

    void removeAllJobsMatching(NOESCAPE const Function<bool(const ServiceWorkerJobData&)>&);
    void scriptAndImportedScriptsFetchFinished(Job&, SWServerRegistration&);

    SWServer& server() const { return m_server.get(); }

    Deque<Ref<Job>> m_jobQueue;

    Timer m_jobTimer;
    WeakRef<SWServer> m_server;
    ServiceWorkerRegistrationKey m_registrationKey;
    WorkerFetchResult m_workerFetchResult;
};

} // namespace WebCore
