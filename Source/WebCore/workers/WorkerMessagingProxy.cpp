/*
 * Copyright (C) 2008-2025 Apple Inc. All rights reserved.
 * Copyright (C) 2009-2022 Google Inc. All rights reserved.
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
 * THIS SOFTWARE IS PROVIDED BY APPLE INC. ``AS IS'' AND ANY
 * EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
 * IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR
 * PURPOSE ARE DISCLAIMED.  IN NO EVENT SHALL APPLE INC. OR
 * CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL,
 * EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO,
 * PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR
 * PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY
 * OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
 * OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 *
 */

#include "config.h"
#include "WorkerMessagingProxy.h"

#include "BadgeClient.h"
#include "CacheStorageProvider.h"
#include "Chrome.h"
#include "ContentSecurityPolicy.h"
#include "ContextDestructionObserverInlines.h"
#include "DedicatedWorkerGlobalScope.h"
#include "DedicatedWorkerThread.h"
#include "Document.h"
#include "DocumentPage.h"
#include "ErrorEvent.h"
#include "EventNames.h"
#include "FetchRequestCredentials.h"
#include "FileSystemStorageConnection.h"
#include "IDBConnectionProxy.h"
#include "InspectorInstrumentation.h"
#include "JSDOMGlobalObject.h"
#include "LoaderStrategy.h"
#include "LocalDOMWindow.h"
#include "MessageEvent.h"
#include "Page.h"
#include "PlatformStrategies.h"
#include "ScriptExecutionContext.h"
#include "Settings.h"
#include "SocketProvider.h"
#include "StorageConnection.h"
#include "UserGestureIndicator.h"
#include "WebRTCProvider.h"
#include "Worker.h"
#include "WorkerInitializationData.h"
#include "WorkerInspectorProxy.h"
#include <JavaScriptCore/ConsoleTypes.h>
#include <JavaScriptCore/ScriptCallStack.h>
#include <JavaScriptCore/TopExceptionScope.h>
#include <wtf/MainThread.h>
#include <wtf/RunLoop.h>
#include <wtf/TZoneMallocInlines.h>

#if ENABLE(WEBDRIVER_BIDI)
#include "SecurityOriginData.h"
#endif

namespace WebCore {

WTF_MAKE_TZONE_ALLOCATED_IMPL(WorkerMessagingProxy);

// WorkerUserGestureForwarder is a ThreadSafeRefCounted utility class indended for
// holding a non-thread-safe RefCounted UserGestureToken. Because UserGestureToken
// is not intended to be used off the main thread, all WorkerUserGestureForwarder
// public methods, constructor, and destructor, can only be used from the main thread.
// The WorkerUserGestureForwarder, on the other hand, can be ref'd and deref'd from
// non-main thread contexts, allowing it to be passed from main to Worker scopes and
// vice versa.
class WorkerUserGestureForwarder : public ThreadSafeRefCounted<WorkerUserGestureForwarder, WTF::DestructionThread::Main> {
public:
    NODELETE static Ref<WorkerUserGestureForwarder> create(RefPtr<UserGestureToken>&& token, GestureScope scope) { return *new WorkerUserGestureForwarder(WTF::move(token), scope); }

    ~WorkerUserGestureForwarder()
    {
        RELEASE_ASSERT(isMainThread());
        m_token = nullptr;
    }

    RefPtr<UserGestureToken> userGestureToForward() const
    {
        RELEASE_ASSERT(isMainThread());
        RefPtr token = m_token;
        if (!token || token->hasExpired(UserGestureToken::maximumIntervalForUserGestureForwarding))
            return nullptr;
        return token;
    }

    GestureScope userGestureScopeToForward() const { return m_scope; }

private:
    WorkerUserGestureForwarder(RefPtr<UserGestureToken>&& token, GestureScope scope)
        : m_token(WTF::move(token))
        , m_scope(scope)
    {
        RELEASE_ASSERT(isMainThread());
    }

    RefPtr<UserGestureToken> m_token;
    const GestureScope m_scope;
};

WorkerGlobalScopeProxy& WorkerGlobalScopeProxy::create(Worker& worker)
{
    return *new WorkerMessagingProxy(worker);
}

static ScriptExecutionContextIdentifier loaderContextIdentifierFromContext(const ScriptExecutionContext& context)
{
    if (is<Document>(context))
        return context.identifier();
    return protect(downcast<WorkerGlobalScope>(context).thread()->workerLoaderProxy())->loaderContextIdentifier();
}

WorkerMessagingProxy::WorkerMessagingProxy(Worker& workerObject)
    : m_scriptExecutionContext(workerObject.scriptExecutionContext())
    , m_scriptExecutionContextIdentifier(m_scriptExecutionContext ? std::optional { m_scriptExecutionContext->identifier() } : std::nullopt)
    , m_loaderContextIdentifier(loaderContextIdentifierFromContext(*protect(workerObject.scriptExecutionContext())))
    , m_inspectorProxy(WorkerInspectorProxy::create(workerObject.identifier()))
    , m_workerObject(&workerObject)
{
    RELEASE_ASSERT((is<Document>(*m_scriptExecutionContext) && isMainThread())
        || (is<WorkerGlobalScope>(*m_scriptExecutionContext) && protect(downcast<WorkerGlobalScope>(*m_scriptExecutionContext))->thread()->thread() == &Thread::currentSingleton()));

    // Nobody outside this class ref counts this object. The original ref
    // is balanced by the deref in workerGlobalScopeDestroyedInternal.
}

WorkerMessagingProxy::~WorkerMessagingProxy()
{
    ASSERT(!m_workerObject);
    RELEASE_ASSERT(!m_scriptExecutionContext
        || (is<Document>(*m_scriptExecutionContext) && isMainThread())
        || (is<WorkerGlobalScope>(*m_scriptExecutionContext) && protect(downcast<WorkerGlobalScope>(*m_scriptExecutionContext))->thread()->thread() == &Thread::currentSingleton()));

    if (RefPtr workerThread = m_workerThread)
        workerThread->clearProxies();
}

void WorkerMessagingProxy::startWorkerGlobalScope(const URL& scriptURL, PAL::SessionID sessionID, const String& name, WorkerInitializationData&& initializationData, const ScriptBuffer& sourceCode, const ContentSecurityPolicyResponseHeaders& contentSecurityPolicyResponseHeaders, bool shouldBypassMainWorldContentSecurityPolicy, const CrossOriginEmbedderPolicy& crossOriginEmbedderPolicy, IPAddressSpace ipAddressSpace, MonotonicTime timeOrigin, ReferrerPolicy referrerPolicy, WorkerType workerType, FetchRequestCredentials credentials, JSC::RuntimeFlags runtimeFlags)
{
    RefPtr scriptExecutionContext = m_scriptExecutionContext;
    if (!scriptExecutionContext)
        return;
    
    if (m_askedToTerminate) {
        // Worker.terminate() could be called from JS before the thread was created.
        return;
    }

    RefPtr parentWorkerGlobalScope = dynamicDowncast<WorkerGlobalScope>(*scriptExecutionContext);
    WorkerThreadStartMode startMode = m_inspectorProxy->workerStartMode(*scriptExecutionContext);
    String identifier = m_inspectorProxy->identifier();

    RefPtr proxy = scriptExecutionContext->idbConnectionProxy();
    RefPtr socketProvider = scriptExecutionContext->socketProvider();

    bool isOnline = parentWorkerGlobalScope ? parentWorkerGlobalScope->isOnline() : platformStrategies()->loaderStrategy()->isOnLine();

    auto agentClusterID = scriptExecutionContext->agentClusterID();

    m_scriptURL = scriptURL;

    WorkerParameters params { scriptURL, scriptExecutionContext->url(), name, identifier, InspectorInstrumentation::workerBootstrapScript(*scriptExecutionContext), WTF::move(initializationData.userAgent), WTF::move(initializationData.navigatorPlatform), isOnline, contentSecurityPolicyResponseHeaders, shouldBypassMainWorldContentSecurityPolicy, crossOriginEmbedderPolicy, ipAddressSpace, timeOrigin, referrerPolicy, workerType, credentials, scriptExecutionContext->settingsValues(), WorkerThreadMode::CreateNewThread, sessionID,
        WTF::move(initializationData.serviceWorkerData),
        initializationData.clientIdentifier,
        scriptExecutionContext->advancedPrivacyProtections(),
        scriptExecutionContext->noiseInjectionHashSalt(),
        WTF::move(agentClusterID),
        scriptExecutionContext->networkLoadPolicy(),
        scriptExecutionContext->isSecureContext() ? IsSecureContext::Yes : IsSecureContext::No,
        scriptExecutionContext->hasUnpartitionedStorageAccess(),
        scriptExecutionContext->crossOriginIsolated() && !scriptURL.protocolIsData() ? CanBeCrossOriginIsolated::Yes : CanBeCrossOriginIsolated::No,
        scriptExecutionContext->documentIsolationPolicy()
    };
    auto thread = DedicatedWorkerThread::create(params, sourceCode, *this, *this, *this, *this, startMode, protect(scriptExecutionContext->topOrigin()), proxy.get(), socketProvider.get(), runtimeFlags);

    if (parentWorkerGlobalScope) {
        parentWorkerGlobalScope->thread()->addChildThread(thread);
        if (auto* parentWorkerClient = parentWorkerGlobalScope->workerClient())
            thread->setWorkerClient(parentWorkerClient->createNestedWorkerClient(thread.get()).moveToUniquePtr());
    } else if (RefPtr document = dynamicDowncast<Document>(*scriptExecutionContext)) {
        if (RefPtr page = document->page()) {
            if (auto workerClient = page->chrome().createWorkerClient(thread.get()))
                thread->setWorkerClient(WTF::move(workerClient));
        }
    }

    workerThreadCreated(thread.get());
#if ENABLE(WEBDRIVER_BIDI)
    thread->WorkerOrWorkletThread::start({ }, [protectedThis = Ref { *this }](SecurityOriginData&& origin) {
        protectedThis->workerGlobalScopeCreated(WTF::move(origin));
    });
#else
    thread->start();
#endif

    m_inspectorProxy->workerStarted(*scriptExecutionContext, thread.ptr(), scriptURL, name);
}

void WorkerMessagingProxy::postMessageToWorkerObject(MessageWithMessagePorts&& message)
{
    if (!m_scriptExecutionContextIdentifier)
        return;

    // Pass a RefPtr to the WorkerUserGestureForwarder, if present, into the main thread
    // task; the m_userGestureForwarder ivar may be cleared after this function returns.
    ScriptExecutionContext::postTaskTo(*m_scriptExecutionContextIdentifier, [this, protectedThis = Ref { *this }, message = WTF::move(message), userGestureForwarder = m_userGestureForwarder](auto& context) mutable {
        RefPtr workerObject = this->workerObject();
        if (!workerObject || askedToTerminate())
            return;

        auto ports = MessagePort::entanglePorts(context, WTF::move(message.transferredPorts));
        ActiveDOMObject::queueTaskKeepingObjectAlive(*workerObject, TaskSource::PostedMessageQueue, [worker = Ref { *workerObject }, message = WTF::move(message), userGestureForwarder = WTF::move(userGestureForwarder), ports = WTF::move(ports)](auto&) mutable {
            RefPtr workerScriptExecutionContext = worker->scriptExecutionContext();
            if (!workerScriptExecutionContext)
                return;

            auto* globalObject = workerScriptExecutionContext->globalObject();
            if (!globalObject)
                return;

            auto& vm = globalObject->vm();
            auto scope = DECLARE_TOP_EXCEPTION_SCOPE(vm);
            auto userGestureIndicator = userGestureForwarder ? UserGestureIndicator(userGestureForwarder->userGestureToForward(), userGestureForwarder->userGestureScopeToForward()) : UserGestureIndicator(nullptr);
            auto event = MessageEvent::create(*globalObject, message.message.releaseNonNull(), { }, { }, { }, WTF::move(ports));
            if (scope.exception()) [[unlikely]] {
                // Currently, we assume that the only way we can get here is if we have a termination.
                RELEASE_ASSERT(vm.hasPendingTerminationException());
                return;
            }
            worker->dispatchEvent(Ref { event.event });
        });
    });
}

void WorkerMessagingProxy::postTaskToWorkerObject(Function<void(Worker&)>&& function)
{
    if (!m_scriptExecutionContextIdentifier)
        return;

    ScriptExecutionContext::postTaskTo(*m_scriptExecutionContextIdentifier, [this, protectedThis = Ref { *this }, function = WTF::move(function)](auto&) mutable {
        RefPtr workerObject = this->workerObject();
        if (!workerObject || askedToTerminate())
            return;
        function(*workerObject);
    });
}

void WorkerMessagingProxy::postMessageToWorkerGlobalScope(MessageWithMessagePorts&& message)
{
    RefPtr<WorkerUserGestureForwarder> userGestureForwarder;
    if (isMainThread())
        userGestureForwarder = WorkerUserGestureForwarder::create(UserGestureIndicator::currentUserGesture(), UserGestureIndicator::currentScope());

    postTaskToWorkerGlobalScope([this, protectedThis = Ref { *this }, message = WTF::move(message), userGestureForwarder = WTF::move(userGestureForwarder)](auto& scriptContext) mutable {
        auto& context = downcast<DedicatedWorkerGlobalScope>(scriptContext);
        auto* globalObject = context.globalObject();
        if (!globalObject)
            return;

        auto& vm = globalObject->vm();
        auto scope = DECLARE_TOP_EXCEPTION_SCOPE(vm);

        // Setting m_userGestureForwarder here, before dispatching the MessageEvent, will allow all calls to
        // worker.postMessage() made during the handling of that MessageEvent to inherit the UserGestureToken
        // held by the forwarder; see postMessageToWorkerObject() above.
        m_userGestureForwarder = WTF::move(userGestureForwarder);

        auto ports = MessagePort::entanglePorts(scriptContext, WTF::move(message.transferredPorts));
        auto event = MessageEvent::create(*globalObject, message.message.releaseNonNull(), { }, { }, std::nullopt, WTF::move(ports));
        if (scope.exception()) [[unlikely]] {
            // Currently, we assume that the only way we can get here is if we have a termination.
            RELEASE_ASSERT(vm.hasPendingTerminationException());
            return;
        }
        context.dispatchEvent(event.event);

        // Because WorkerUserGestureForwarder is defined as DestructionThread::Main, releasing this Ref
        // on the Worker thread will cause the forwarder to be destroyed on the main thread.
        m_userGestureForwarder = nullptr;
    });
}

void WorkerMessagingProxy::postTaskToWorkerGlobalScope(Function<void(ScriptExecutionContext&)>&& task)
{
    if (m_askedToTerminate)
        return;

    if (!m_workerThread) {
        m_queuedEarlyTasks.append(makeUnique<ScriptExecutionContext::Task>(WTF::move(task)));
        return;
    }
    m_workerThread->runLoop().postTask(WTF::move(task));
}

void WorkerMessagingProxy::suspendForBackForwardCache()
{
    if (RefPtr workerThread = m_workerThread)
        workerThread->suspend();
    else
        m_askedToSuspend = true;
}

void WorkerMessagingProxy::resumeForBackForwardCache()
{
    if (RefPtr workerThread = m_workerThread)
        workerThread->resume();
    else
        m_askedToSuspend = false;
}

ScriptExecutionContextIdentifier WorkerMessagingProxy::loaderContextIdentifier() const
{
    return m_loaderContextIdentifier;
}

void WorkerMessagingProxy::postTaskToLoader(ScriptExecutionContext::Task&& task)
{
    ScriptExecutionContext::postTaskTo(m_loaderContextIdentifier, WTF::move(task));
}

RefPtr<CacheStorageConnection> WorkerMessagingProxy::createCacheStorageConnection()
{
    RELEASE_ASSERT(isMainThread());
    if (!m_scriptExecutionContext)
        return nullptr;

    RefPtr document = dynamicDowncast<Document>(*m_scriptExecutionContext);
    if (!document)
        document = Document::allDocumentsMap().get(m_loaderContextIdentifier);

    ASSERT(document);
    if (!document || !document->page())
        return nullptr;
    return protect(document->page()->cacheStorageProvider())->createCacheStorageConnection();
}

RefPtr<RTCDataChannelRemoteHandlerConnection> WorkerMessagingProxy::createRTCDataChannelRemoteHandlerConnection()
{
    RELEASE_ASSERT(isMainThread());
    RefPtr document = dynamicDowncast<Document>(*m_scriptExecutionContext);
    if (!document)
        document = Document::allDocumentsMap().get(m_loaderContextIdentifier);

    ASSERT(document);
    if (!document || !document->page())
        return nullptr;
    return document->page()->webRTCProvider().createRTCDataChannelRemoteHandlerConnection();
}

RefPtr<IDBClient::IDBConnectionProxy> WorkerMessagingProxy::createIDBConnectionProxy()
{
    RELEASE_ASSERT(isMainThread());
    RefPtr document = dynamicDowncast<Document>(*m_scriptExecutionContext);
    if (!document)
        document = Document::allDocumentsMap().get(m_loaderContextIdentifier);

    if (!document)
        return nullptr;

    RefPtr page = document->page();
    if (!page)
        return nullptr;

    return &page->idbConnection().proxy();
}

void WorkerMessagingProxy::postExceptionToWorkerObject(const String& errorMessage, int lineNumber, int columnNumber, const String& sourceURL)
{
    if (!m_scriptExecutionContextIdentifier)
        return;

    ScriptExecutionContext::postTaskTo(*m_scriptExecutionContextIdentifier, [this, protectedThis = Ref { *this }, errorMessage = errorMessage.isolatedCopy(), sourceURL = sourceURL.isolatedCopy(), lineNumber, columnNumber](auto&) {
        RefPtr workerObject = this->workerObject();
        if (!workerObject)
            return;

        // We don't bother checking the askedToTerminate() flag here, because exceptions should *always* be reported even if the thread is terminated.
        // This is intentionally different than the behavior in MessageWorkerTask, because terminated workers no longer deliver messages (section 4.6 of the WebWorker spec), but they do report exceptions.
        ActiveDOMObject::queueTaskToDispatchEvent(*workerObject, TaskSource::DOMManipulation, ErrorEvent::create(errorMessage, sourceURL, lineNumber, columnNumber));
    });
}

void WorkerMessagingProxy::reportErrorToWorkerObject(const String& errorMessage)
{
    if (!m_scriptExecutionContextIdentifier)
        return;

    ScriptExecutionContext::postTaskTo(*m_scriptExecutionContextIdentifier, [this, protectedThis = Ref { *this }, errorMessage = errorMessage.isolatedCopy()] (auto&) {
        if (RefPtr workerObject = this->workerObject())
            workerObject->reportError(errorMessage);
    });
}

void WorkerMessagingProxy::postMessageToDebugger(const String& message)
{
    RunLoop::mainSingleton().dispatch([this, protectedThis = Ref { *this }, message = message.isolatedCopy()]() mutable {
        if (!m_mayBeDestroyed)
            m_inspectorProxy->sendMessageFromWorkerToFrontend(WTF::move(message));
    });
}

void WorkerMessagingProxy::setResourceCachingDisabledByWebInspector(bool disabled)
{
    postTaskToLoader([disabled] (ScriptExecutionContext& context) {
        ASSERT(isMainThread());
        if (auto* page = downcast<Document>(context).page())
            page->setResourceCachingDisabledByWebInspector(disabled);
    });
}

void WorkerMessagingProxy::workerThreadCreated(DedicatedWorkerThread& workerThread)
{
    ASSERT(!m_askedToTerminate);
    m_workerThread = workerThread;

    if (m_askedToSuspend) {
        m_askedToSuspend = false;
        workerThread.suspend();
    }

    auto queuedEarlyTasks = std::exchange(m_queuedEarlyTasks, { });
    for (auto& task : queuedEarlyTasks)
        workerThread.runLoop().postTask(WTF::move(*task));
}

void WorkerMessagingProxy::workerObjectDestroyed()
{
    m_workerObject = nullptr;
    if (!m_scriptExecutionContextIdentifier) {
        m_mayBeDestroyed = true;
        m_queuedEarlyTasks.clear();
        deref();
        return;
    }

    ScriptExecutionContext::postTaskTo(*m_scriptExecutionContextIdentifier, [this, protectedThis = Ref { *this }](auto&) {
        m_mayBeDestroyed = true;
        if (m_workerThread)
            terminateWorkerGlobalScope();
        else
            workerGlobalScopeDestroyedInternal();
    });
}

void WorkerMessagingProxy::notifyNetworkStateChange(bool isOnline)
{
    if (m_askedToTerminate)
        return;

    if (!m_workerThread)
        return;

    m_workerThread->runLoop().postTask([isOnline] (ScriptExecutionContext& context) {
        auto& globalScope = downcast<WorkerGlobalScope>(context);
        globalScope.setIsOnline(isOnline);
        globalScope.dispatchEvent(Event::create(isOnline ? eventNames().onlineEvent : eventNames().offlineEvent, Event::CanBubble::No, Event::IsCancelable::No));
    });
}

void WorkerMessagingProxy::workerGlobalScopeDestroyed()
{
    if (!m_scriptExecutionContextIdentifier)
        return;

    ScriptExecutionContext::postTaskTo(*m_scriptExecutionContextIdentifier, [this, protectedThis = Ref { *this }](auto&) {
        workerGlobalScopeDestroyedInternal();
    });
}

#if ENABLE(WEBDRIVER_BIDI)
void WorkerMessagingProxy::workerGlobalScopeCreated(SecurityOriginData&& origin)
{
    if (!m_scriptExecutionContextIdentifier)
        return;

    ScriptExecutionContext::postTaskTo(*m_scriptExecutionContextIdentifier, [this, protectedThis = Ref { *this }, origin = WTF::move(origin)](auto&) {
        m_inspectorProxy->workerBecameExecutionReady(origin);
    });
}
#endif

void WorkerMessagingProxy::workerGlobalScopeClosed()
{
    if (!m_scriptExecutionContextIdentifier)
        return;

    ScriptExecutionContext::postTaskTo(*m_scriptExecutionContextIdentifier, [this, protectedThis = Ref { *this }](auto&) {
        terminateWorkerGlobalScope();
    });
}

Worker* WorkerMessagingProxy::workerObject() const
{
    return m_workerObject.get();
}

void WorkerMessagingProxy::workerGlobalScopeDestroyedInternal()
{
    // This is always the last task to be performed, so the proxy is not needed for communication
    // in either side any more. However, the Worker object may still exist, and it assumes that the proxy exists, too.
    m_askedToTerminate = true;

    m_inspectorProxy->workerTerminated();

    m_queuedEarlyTasks.clear();

    if (RefPtr workerGlobalScope = dynamicDowncast<WorkerGlobalScope>(m_scriptExecutionContext); workerGlobalScope && m_workerThread)
        workerGlobalScope->thread()->removeChildThread(Ref { *m_workerThread });

    if (RefPtr workerThread = std::exchange(m_workerThread, nullptr))
        workerThread->clearProxies();

    m_scriptExecutionContext = nullptr;
    m_scriptExecutionContextIdentifier = std::nullopt;

    // This balances the original ref in construction.
    if (m_mayBeDestroyed)
        deref();
}

void WorkerMessagingProxy::terminateWorkerGlobalScope()
{
    if (m_askedToTerminate)
        return;
    m_askedToTerminate = true;

    m_inspectorProxy->workerTerminated();

    if (RefPtr workerThread = m_workerThread)
        workerThread->stop(nullptr);
    else {
        m_scriptExecutionContext = nullptr;
        m_scriptExecutionContextIdentifier = std::nullopt;
    }
}

void WorkerMessagingProxy::setAppBadge(std::optional<uint64_t> badge)
{
    assertIsCurrent(*protect(m_workerThread));

    if (!m_scriptExecutionContext)
        return;

    postTaskToLoader([badge = WTF::move(badge), this, protectedThis = Ref { *this }] (auto& context) {
        ASSERT(isMainThread());

        if (m_scriptURL.isEmpty())
            return;

        auto* document = downcast<Document>(&context);
        if (!document || !document->page())
            return;

        protect(document->page()->badgeClient())->setAppBadge(nullptr, SecurityOriginData::fromURL(m_scriptURL), badge);
    });
}

RefPtr<FileSystemStorageConnection> WorkerMessagingProxy::createFileSystemStorageConnection()
{
    RELEASE_ASSERT(isMainThread());
    if (!m_scriptExecutionContext)
        return nullptr;

    RefPtr document = dynamicDowncast<Document>(*m_scriptExecutionContext);
    if (!document)
        document = Document::allDocumentsMap().get(m_loaderContextIdentifier);

    if (!document)
        return nullptr;
    if (RefPtr storageConnection = document->storageConnection())
        return storageConnection->fileSystemStorageConnection();
    return nullptr;
}

} // namespace WebCore
