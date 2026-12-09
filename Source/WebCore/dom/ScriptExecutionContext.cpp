/*
 * Copyright (C) 2008-2026 Apple Inc. All rights reserved.
 * Copyright (C) 2012 Google Inc. All rights reserved.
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
#include "ScriptExecutionContext.h"

#include "CSSValuePool.h"
#include "CachedScript.h"
#include "ClientOrigin.h"
#include "CommonVM.h"
#include "ContentSecurityPolicy.h"
#include "ContextDestructionObserverInlines.h"
#include "CrossOriginMode.h"
#include "CrossOriginOpenerPolicy.h"
#include "DOMTimer.h"
#include "DatabaseContext.h"
#include "Document.h"
#include "DocumentPage.h"
#include "DocumentQuirks.h"
#include "EmptyScriptExecutionContext.h"
#include "ErrorEvent.h"
#include "EventLoop.h"
#include "FontLoadRequest.h"
#include "FrameDestructionObserverInlines.h"
#include "GCAllocation.h"
#include "GCMemberTraits.h"
#include "JSDOMExceptionHandling.h"
#include "JSDOMGlobalObject.h"
#include "JSDOMPromiseDeferred.h"
#include "JSWorkerGlobalScope.h"
#include "JSWorkletGlobalScope.h"
#include "LegacySchemeRegistry.h"
#include "LocalDOMWindow.h"
#include "MessagePort.h"
#include "Microtasks.h"
#include "Navigator.h"
#include "OriginAccessPatterns.h"
#include "Page.h"
#include "Performance.h"
#include "PublicURLManager.h"
#include "Quirks.h"
#include "RTCDataChannelRemoteHandlerConnection.h"
#include "RejectedPromiseTracker.h"
#include "ResourceRequest.h"
#include "SWClientConnection.h"
#include "SWContextManager.h"
#include "ScriptController.h"
#include "ScriptDisallowedScope.h"
#include "ScriptExecutionContextInlines.h"
#include "ScriptTrackingPrivacyCategory.h"
#include "SecurityOrigin.h"
#include "ServiceWorker.h"
#include "ServiceWorkerGlobalScope.h"
#include "ServiceWorkerProvider.h"
#include "Settings.h"
#include "SocketProvider.h"
#include "WebCoreJSClientData.h"
#include "WebCoreOpaqueRoot.h"
#include "WorkerGlobalScope.h"
#include "WorkerLoaderProxy.h"
#include "WorkerNavigator.h"
#include "WorkerOrWorkletGlobalScope.h"
#include "WorkerOrWorkletScriptController.h"
#include "WorkerOrWorkletThread.h"
#include "WorkerThread.h"
#include "WorkletGlobalScope.h"
#include <JavaScriptCore/CallFrame.h>
#include <JavaScriptCore/DeferredWorkTimer.h>
#include <JavaScriptCore/Exception.h>
#include <JavaScriptCore/JSGlobalObject.h>
#include <JavaScriptCore/JSPromise.h>
#include <JavaScriptCore/ScriptCallStack.h>
#include <JavaScriptCore/SourceTaintedness.h>
#include <JavaScriptCore/StackVisitor.h>
#include <JavaScriptCore/StrongInlines.h>
#include <JavaScriptCore/StructureInlines.h>
#include <JavaScriptCore/TopExceptionScope.h>
#include <JavaScriptCore/VM.h>
#include <JavaScriptCore/WeakGCSetInlines.h>
#include <JavaScriptCore/WeakInlines.h>
#include <wtf/Lock.h>
#include <wtf/MainThread.h>
#include <wtf/Ref.h>
#include <wtf/RunLoop.h>
#include <wtf/SetForScope.h>
#include <wtf/TZoneMallocInlines.h>
#include <wtf/text/MakeString.h>

namespace WebCore {
using namespace Inspector;

static std::atomic<CrossOriginMode> globalCrossOriginMode { CrossOriginMode::Shared };

static Lock allScriptExecutionContextsMapLock;
NODELETE static HashMap<ScriptExecutionContextIdentifier, GCWeak<ScriptExecutionContext>>& allScriptExecutionContextsMap() WTF_REQUIRES_LOCK(allScriptExecutionContextsMapLock)
{
    static NeverDestroyed<HashMap<ScriptExecutionContextIdentifier, GCWeak<ScriptExecutionContext>>> contexts;
    ASSERT_WITH_SECURITY_IMPLICATION(allScriptExecutionContextsMapLock.isLocked());
    return contexts;
}

struct ScriptExecutionContext::PendingException {
    WTF_MAKE_TZONE_ALLOCATED(PendingException);
public:
    PendingException(const String& errorMessage, int lineNumber, int columnNumber, const String& sourceURL, RefPtr<ScriptCallStack>&& callStack)
        : m_errorMessage(errorMessage)
        , m_lineNumber(lineNumber)
        , m_columnNumber(columnNumber)
        , m_sourceURL(sourceURL)
        , m_callStack(WTF::move(callStack))
    {
    }
    String m_errorMessage;
    int m_lineNumber;
    int m_columnNumber;
    String m_sourceURL;
    RefPtr<ScriptCallStack> m_callStack;
};

WTF_MAKE_TZONE_ALLOCATED_IMPL(ScriptExecutionContext);
WTF_MAKE_TZONE_ALLOCATED_IMPL(ScriptExecutionContext::PendingException);
WTF_MAKE_TZONE_ALLOCATED_IMPL(ScriptExecutionContext::Task);

ScriptExecutionContext::ScriptExecutionContext(Type type, std::optional<ScriptExecutionContextIdentifier> contextIdentifier)
    : m_identifier(contextIdentifier ? *contextIdentifier : ScriptExecutionContextIdentifier::generate())
    , m_storageBlockingPolicy { StorageBlockingPolicy::AllowAll }
    , m_type(type)
{
}

std::unique_ptr<ContentSecurityPolicy> ScriptExecutionContext::makeEmptyContentSecurityPolicy()
{
    return makeUnique<ContentSecurityPolicy>(URL { emptyString().impl() }, *this);
}

void ScriptExecutionContext::regenerateIdentifier()
{
    Locker locker { allScriptExecutionContextsMapLock };

    ASSERT(allScriptExecutionContextsMap().contains(m_identifier));
    allScriptExecutionContextsMap().remove(m_identifier);

    m_identifier = ScriptExecutionContextIdentifier::generate();

    ASSERT(!allScriptExecutionContextsMap().contains(m_identifier));
    allScriptExecutionContextsMap().add(m_identifier, *this);
}

void ScriptExecutionContext::addToContextsMap()
{
    Locker locker { allScriptExecutionContextsMapLock };
    ASSERT(!allScriptExecutionContextsMap().contains(m_identifier));
    allScriptExecutionContextsMap().add(m_identifier, *this);
}

void ScriptExecutionContext::removeFromContextsMap()
{
    Locker locker { allScriptExecutionContextsMapLock };
    ASSERT(allScriptExecutionContextsMap().contains(m_identifier));
    allScriptExecutionContextsMap().remove(m_identifier);
}

void ScriptExecutionContext::removeClearedEntriesFromContextsMap()
{
    Locker locker { allScriptExecutionContextsMapLock };
    allScriptExecutionContextsMap().removeIf([](auto& entry) {
        return !entry.value;
    });
}

#if !ASSERT_ENABLED

inline void ScriptExecutionContext::checkConsistency() const
{
}

#else // ASSERT_ENABLED

void ScriptExecutionContext::checkConsistency() const
{
    auto isThisOrClearedByGC = [this](ScriptExecutionContext* context) {
        return context == this || (!context && isDocument());
    };
    UNUSED_VARIABLE(isThisOrClearedByGC);

    if (isContextThread()) {
        for (auto& messagePort : m_messagePorts)
            ASSERT(isThisOrClearedByGC(messagePort.scriptExecutionContext()));
    }

    for (auto& destructionObserver : m_destructionObservers)
        ASSERT(isThisOrClearedByGC(destructionObserver.scriptExecutionContext()));

    // This can run on a GC thread.
    for (SUPPRESS_UNCOUNTED_LOCAL auto& activeDOMObject : m_activeDOMObjects) {
        ASSERT(isThisOrClearedByGC(activeDOMObject.scriptExecutionContext()));
        activeDOMObject.assertSuspendIfNeededWasCalled();
    }
}

#endif // ASSERT_ENABLED

ScriptExecutionContext::~ScriptExecutionContext()
{
    ASSERT(!m_rejectedPromiseTracker);

    if (isInGCDestructor()) {
        auto callbacks = WTF::move(m_notificationCallbacks);
        auto postMessageCompletionHandlers = WTF::move(m_processMessageWithMessagePortsSoonHandlers);
        auto activeServiceWorker = std::exchange(m_activeServiceWorker, nullptr);
        auto destructionObservers = std::exchange(m_destructionObservers, { });
        auto timeouts = WTF::move(m_timeouts);
        auto databaseContext = std::exchange(m_databaseContext, nullptr);
        auto contentSecurityPolicy = takeContentSecurityPolicy();
        if (!callbacks.isEmpty() || !postMessageCompletionHandlers.isEmpty() || activeServiceWorker || !destructionObservers.isEmptyIgnoringNullReferences() || !timeouts.isEmpty() || databaseContext || contentSecurityPolicy) {
            deferUntilAfterSweep([
                callbacks = WTF::move(callbacks),
                postMessageCompletionHandlers = WTF::move(postMessageCompletionHandlers),
                activeServiceWorker = WTF::move(activeServiceWorker),
                destructionObservers = WTF::move(destructionObservers),
                timeouts = WTF::move(timeouts),
                databaseContext = WTF::move(databaseContext),
                contentSecurityPolicy = WTF::move(contentSecurityPolicy)
            ]() mutable {
                for (auto& callback : callbacks.values())
                    callback();

                for (auto& completionHandler : postMessageCompletionHandlers)
                    completionHandler();

                activeServiceWorker = nullptr;

                while (RefPtr destructionObserver = destructionObservers.takeAny())
                    destructionObserver->contextDestroyed();

                contentSecurityPolicy = nullptr;
            });
        }
        return;
    }

    checkConsistency();

#if ASSERT_ENABLED
    {
        Locker locker { allScriptExecutionContextsMapLock };
        ASSERT_WITH_MESSAGE(!allScriptExecutionContextsMap().get(m_identifier), "A ScriptExecutionContext subclass instance implementing postTask should have already removed itself from the map");
    }
#endif // ASSERT_ENABLED

    m_inScriptExecutionContextDestructor = true;

    auto callbacks = WTF::move(m_notificationCallbacks);
    for (auto& callback : callbacks.values())
        callback();

    auto postMessageCompletionHandlers = WTF::move(m_processMessageWithMessagePortsSoonHandlers);
    for (auto& completionHandler : postMessageCompletionHandlers)
        completionHandler();

    setActiveServiceWorker(nullptr);

    while (RefPtr destructionObserver = m_destructionObservers.takeAny())
        destructionObserver->contextDestroyed();

    setContentSecurityPolicy(nullptr);

    m_inScriptExecutionContextDestructor = false;
}

void ScriptExecutionContext::resumeAllMessagePortsSoon()
{
    ASSERT_WITH_SECURITY_IMPLICATION(isContextThread());
    m_dispatchAllPorts = true;

    if (m_willprocessMessageWithMessagePortsSoon)
        return;

    m_willprocessMessageWithMessagePortsSoon = true;
    postTask([] (ScriptExecutionContext& context) {
        context.dispatchMessagePortEvents();
    });
}

void ScriptExecutionContext::processMessageForPortSoon(const MessagePortIdentifier& portIdentifier, CompletionHandler<void()>&& completionHandler)
{
    ASSERT_WITH_SECURITY_IMPLICATION(isContextThread());
    m_processMessageWithMessagePortsSoonHandlers.append(WTF::move(completionHandler));
    m_portsWithAvailableMessages.add(portIdentifier);

    if (m_willprocessMessageWithMessagePortsSoon)
        return;

    m_willprocessMessageWithMessagePortsSoon = true;
    postTask([] (ScriptExecutionContext& context) {
        context.dispatchMessagePortEvents();
    });
}

void ScriptExecutionContext::dispatchMessagePortEvents()
{
    ASSERT_WITH_SECURITY_IMPLICATION(isContextThread());
    checkConsistency();

    Ref<ScriptExecutionContext> protectedThis(*this);
    ASSERT(m_willprocessMessageWithMessagePortsSoon);
    m_willprocessMessageWithMessagePortsSoon = false;

    auto completionHandlers = std::exchange(m_processMessageWithMessagePortsSoonHandlers, Vector<CompletionHandler<void()>> { });
    bool dispatchAll = std::exchange(m_dispatchAllPorts, false);
    auto portsToDispatch = WTF::move(m_portsWithAvailableMessages);

    if (dispatchAll) {
        m_messagePorts.forEach([](auto& messagePort) {
            if (messagePort.isStarted())
                messagePort.dispatchMessages();
        });
    } else {
        for (auto& portIdentifier : portsToDispatch) {
            m_messagePorts.forEach([&portIdentifier](auto& messagePort) {
                if (messagePort.identifier() == portIdentifier && messagePort.isStarted())
                    messagePort.dispatchMessages();
            });
        }
    }

    for (auto& completionHandler : completionHandlers)
        completionHandler();
}

void ScriptExecutionContext::createdMessagePort(MessagePort& messagePort)
{
    RELEASE_ASSERT(isContextThread());

    m_messagePorts.add(messagePort);
}

void ScriptExecutionContext::destroyedMessagePort(MessagePort& messagePort)
{
    RELEASE_ASSERT(isContextThread());

    m_messagePorts.remove(messagePort);
}

void ScriptExecutionContext::didLoadResourceSynchronously(const URL&)
{
}

CSSValuePool& ScriptExecutionContext::cssValuePool()
{
    return CSSValuePool::singleton();
}

RefPtr<FontLoadRequest> ScriptExecutionContext::fontLoadRequest(const CSS::URL&, bool, bool)
{
    return nullptr;
}

void ScriptExecutionContext::forEachActiveDOMObject(NOESCAPE const Function<ShouldContinue(ActiveDOMObject&)>& apply) const
{
    // It is not allowed to run arbitrary script or construct new ActiveDOMObjects while we are iterating over ActiveDOMObjects.
    // An ASSERT_WITH_SECURITY_IMPLICATION or RELEASE_ASSERT will fire if this happens, but it's important to code
    // suspend() / resume() / stop() functions so it will not happen!
    ScriptDisallowedScope scriptDisallowedScope;
    SetForScope activeDOMObjectAdditionForbiddenScope(m_activeDOMObjectAdditionForbidden, true);

    // Make a frozen copy of the objects so we can iterate while new ones might be destroyed.
    auto possibleActiveDOMObjects = copyToVectorOf<WeakPtr<ActiveDOMObject>>(m_activeDOMObjects);
    for (auto& weakActiveDOMObject : possibleActiveDOMObjects) {
        RefPtr activeDOMObject = weakActiveDOMObject.get();
        if (activeDOMObject && apply(*activeDOMObject) == ShouldContinue::No)
            break;
    }
}

JSC::ScriptExecutionStatus ScriptExecutionContext::jscScriptExecutionStatus() const
{
    if (activeDOMObjectsAreSuspended())
        return JSC::ScriptExecutionStatus::Suspended;
    if (activeDOMObjectsAreStopped())
        return JSC::ScriptExecutionStatus::Stopped;
    return JSC::ScriptExecutionStatus::Running;
}

// https://html.spec.whatwg.org/multipage/webappapis.html#encoding-parsing-a-url
URL ScriptExecutionContext::encodingParseURL(const String& url) const
{
    return parseURL(url);
}

URL ScriptExecutionContext::currentSourceURL(CallStackPosition position) const
{
    auto* globalObject = this->globalObject();
    if (!globalObject)
        return { };

    auto& vm = globalObject->vm();
    auto* topCallFrame = vm.topCallFrame;
    if (!topCallFrame)
        return { };

    URL sourceURL;
    JSC::StackVisitor::visit(topCallFrame, vm, [&sourceURL, position](auto& visitor) {
        if (visitor->isNativeFrame())
            return IterationStatus::Continue;

        auto urlString = visitor->sourceURL();
        if (urlString.isEmpty())
            return IterationStatus::Continue;

        auto newSourceURL = URL { WTF::move(urlString).releaseImpl() };
        if (!newSourceURL.isValid())
            return IterationStatus::Continue;

        sourceURL = WTF::move(newSourceURL);
        return position == CallStackPosition::BottomMost ? IterationStatus::Continue : IterationStatus::Done;
    });
    return sourceURL;
}

void ScriptExecutionContext::addMicrotaskGlobalObject(JSC::JSGlobalObject* globalObject)
{
    if (!globalObject)
        return;
    if (!m_microtaskGlobalObjects)
        m_microtaskGlobalObjects = makeUnique<JSC::WeakGCSet<JSC::JSGlobalObject>>(vm());
    m_microtaskGlobalObjects->add(globalObject);
    Ref microtaskQueue = protect(eventLoop())->microtaskQueue();
    globalObject->setMicrotaskQueue(WTF::move(microtaskQueue));
    if (isEventLoopGroupStoppedPermanently())
        globalObject->setMicrotaskRunnability(JSC::QueuedTaskResult::Discard);
    else if (activeDOMObjectsAreSuspended())
        globalObject->setMicrotaskRunnability(JSC::QueuedTaskResult::Suspended);
    else
        globalObject->setMicrotaskRunnability(JSC::QueuedTaskResult::Executed);
}

void ScriptExecutionContext::clearMicrotaskGlobalObjects()
{
    m_microtaskGlobalObjects = nullptr;
}

void ScriptExecutionContext::suspendActiveDOMObjects(ReasonForSuspension why)
{
    checkConsistency();

    if (m_activeDOMObjectsAreSuspended) {
        // A page may subsequently suspend DOM objects, say as part of entering the back/forward cache, after the embedding
        // client requested the page be suspended. We ignore such requests so long as the embedding client requested
        // the suspension first. See <rdar://problem/13754896> for more details.
        ASSERT(m_reasonForSuspendingActiveDOMObjects == ReasonForSuspension::PageWillBeSuspended);
        return;
    }

    m_activeDOMObjectsAreSuspended = true;
    m_reasonForSuspendingActiveDOMObjects = why;

    forEachMicrotaskGlobalObject([](auto& globalObject) {
        globalObject.setMicrotaskRunnability(JSC::QueuedTaskResult::Suspended);
    });

    forEachActiveDOMObject([why](auto& activeDOMObject) {
        activeDOMObject.suspend(why);
        return ShouldContinue::Yes;
    });
}

void ScriptExecutionContext::resumeActiveDOMObjects(ReasonForSuspension why)
{
    checkConsistency();

    if (m_reasonForSuspendingActiveDOMObjects != why)
        return;

    forEachActiveDOMObject([](auto& activeDOMObject) {
        activeDOMObject.resume();
        return ShouldContinue::Yes;
    });

    protect(vm().deferredWorkTimer)->didResumeScriptExecutionOwner();

    m_activeDOMObjectsAreSuspended = false;
    m_reasonForSuspendingActiveDOMObjects = std::nullopt;

    forEachMicrotaskGlobalObject([](auto& globalObject) {
        globalObject.setMicrotaskRunnability(JSC::QueuedTaskResult::Executed);
    });

    // In case there were pending messages at the time the script execution context entered the BackForwardCache,
    // make sure those get dispatched shortly after restoring from the BackForwardCache.
    resumeAllMessagePortsSoon();
}

void ScriptExecutionContext::stopActiveDOMObjects()
{
    checkConsistency();

    if (m_activeDOMObjectsAreStopped)
        return;
    m_activeDOMObjectsAreStopped = true;

    forEachActiveDOMObject([](auto& activeDOMObject) {
        activeDOMObject.stop();
        return ShouldContinue::Yes;
    });

    m_nativePromiseRequests.forEach([] (auto& request) {
        request.disconnect();
    });
}

void ScriptExecutionContext::suspendActiveDOMObjectIfNeeded(ActiveDOMObject& activeDOMObject)
{
    ASSERT(m_activeDOMObjects.contains(activeDOMObject));
    if (m_activeDOMObjectsAreSuspended)
        activeDOMObject.suspend(*m_reasonForSuspendingActiveDOMObjects);
    if (m_activeDOMObjectsAreStopped)
        activeDOMObject.stop();
}

SUPPRESS_NODELETE void ScriptExecutionContext::didCreateActiveDOMObject(ActiveDOMObject& activeDOMObject)
{
    // The m_activeDOMObjectAdditionForbidden check is a RELEASE_ASSERT because of the
    // consequences of having an ActiveDOMObject that is not correctly reflected in the set.
    // If we do have one of those, it can possibly be a security vulnerability. So we'd
    // rather have a crash than continue running with the set possibly compromised.
    ASSERT(!m_inScriptExecutionContextDestructor);
    RELEASE_ASSERT(!m_activeDOMObjectAdditionForbidden);
    m_activeDOMObjects.add(activeDOMObject);
}

void ScriptExecutionContext::willDestroyActiveDOMObject(ActiveDOMObject& activeDOMObject)
{
    m_activeDOMObjects.remove(activeDOMObject);
}

SUPPRESS_NODELETE void ScriptExecutionContext::didCreateDestructionObserver(ContextDestructionObserver& observer)
{
    ASSERT(!m_inScriptExecutionContextDestructor);
    m_destructionObservers.add(observer);
}

SUPPRESS_NODELETE void ScriptExecutionContext::willDestroyDestructionObserver(ContextDestructionObserver& observer)
{
    m_destructionObservers.remove(observer);
}

std::optional<PAL::SessionID> ScriptExecutionContext::sessionID() const
{
    return std::nullopt;
}

RefPtr<RTCDataChannelRemoteHandlerConnection> ScriptExecutionContext::createRTCDataChannelRemoteHandlerConnection()
{
    return nullptr;
}

// FIXME: Should this function be in SecurityContext or SecurityOrigin instead?
bool ScriptExecutionContext::canIncludeErrorDetails(CachedScript* script, const String& sourceURL, bool fromModule)
{
    ASSERT(securityOrigin());
    // Errors from module scripts are never muted.
    if (fromModule)
        return true;
    URL completeSourceURL = encodingParseURL(sourceURL);
    if (completeSourceURL.protocolIsData())
        return true;
    if (script) {
        ASSERT(script->origin());
        ASSERT(securityOrigin()->toString() == script->origin()->toString());
        return script->isCORSSameOrigin();
    }
    return protect(securityOrigin())->canRequest(completeSourceURL, OriginAccessPatternsForWebProcess::singleton());
}

void ScriptExecutionContext::reportException(const String& errorMessage, int lineNumber, int columnNumber, const String& sourceURL, JSC::Exception* exception, RefPtr<ScriptCallStack>&& callStack, CachedScript* cachedScript, bool fromModule)
{
    if (m_inDispatchErrorEvent) {
        if (!m_pendingExceptions)
            m_pendingExceptions = makeUnique<Vector<std::unique_ptr<PendingException>>>();
        m_pendingExceptions->append(makeUnique<PendingException>(errorMessage, lineNumber, columnNumber, sourceURL, WTF::move(callStack)));
        return;
    }

    // First report the original exception and only then all the nested ones.
    if (!dispatchErrorEvent(errorMessage, lineNumber, columnNumber, sourceURL, exception, cachedScript, fromModule))
        logExceptionToConsole(errorMessage, sourceURL, lineNumber, columnNumber, callStack.copyRef());

    if (!m_pendingExceptions)
        return;

    auto pendingExceptions = WTF::move(m_pendingExceptions);
    for (auto& exception : *pendingExceptions)
        logExceptionToConsole(exception->m_errorMessage, exception->m_sourceURL, exception->m_lineNumber, exception->m_columnNumber, WTF::move(exception->m_callStack));
}

void ScriptExecutionContext::reportUnhandledPromiseRejection(JSC::JSGlobalObject& state, JSC::JSPromise& promise, RefPtr<Inspector::ScriptCallStack>&& callStackMoveIn, const String& unmaskedSourceURL)
{
    RefPtr callStack = WTF::move(callStackMoveIn);
    Page* page = nullptr;
    if (auto* document = dynamicDowncast<Document>(*this))
        page = document->page();
    // FIXME: allow Workers to mute unhandled promise rejection messages.

    if (page && !page->settings().unhandledPromiseRejectionToConsoleEnabled())
        return;

    Ref vm = state.vm();
    auto scope = DECLARE_TOP_EXCEPTION_SCOPE(vm);
    JSC::JSValue result = promise.result();
    String resultMessage = retrieveErrorMessage(state, vm, result, scope);
    String errorMessage;

    auto tryMakeErrorString = [&] (unsigned length) -> String {
        bool addEllipsis = length != resultMessage.length();
        return tryMakeString("Unhandled Promise Rejection: "_s, StringView(resultMessage).left(length), addEllipsis ? "..."_s : ""_s);
    };

    if (!!resultMessage && !scope.exception()) {
        constexpr unsigned maxLength = 200;
        constexpr unsigned shortLength = 10;
        errorMessage = tryMakeErrorString(std::min(resultMessage.length(), maxLength));
        if (!errorMessage && resultMessage.length() > shortLength)
            errorMessage = tryMakeErrorString(shortLength);
    }

    if (!errorMessage)
        errorMessage = "Unhandled Promise Rejection"_s;

    if (auto* domGlobalObject = dynamicDowncast<JSDOMGlobalObject>(&state); domGlobalObject && domGlobalObject->hasScriptErrorCallbacks()) {
        // Use the unmasked source URL captured at rejection time when available; fall back
        // to the call stack URL which may be masked for extension content scripts.
        String rejectionSourceURL = unmaskedSourceURL;
        unsigned rejectionLine = 0;
        unsigned rejectionColumn = 0;

        if (callStack) {
            if (auto* frame = callStack->firstNonNativeCallFrame()) {
                if (rejectionSourceURL.isEmpty())
                    rejectionSourceURL = frame->sourceURL();
                rejectionLine = frame->lineNumber();
                rejectionColumn = frame->columnNumber();
            }
        }

        domGlobalObject->invokeScriptErrorCallbacks(resultMessage, rejectionSourceURL, rejectionLine, rejectionColumn);
    }

    std::unique_ptr<Inspector::ConsoleMessage> message;
    if (callStack)
        message = makeUnique<Inspector::ConsoleMessage>(MessageSource::JS, MessageType::Log, MessageLevel::Error, errorMessage.releaseImpl(), callStack.releaseNonNull());
    else
        message = makeUnique<Inspector::ConsoleMessage>(MessageSource::JS, MessageType::Log, MessageLevel::Error, errorMessage.releaseImpl());
    addConsoleMessage(WTF::move(message));
}

void ScriptExecutionContext::addConsoleMessage(MessageSource source, MessageLevel level, const String& message, const String& sourceURL, unsigned lineNumber, unsigned columnNumber, JSC::JSGlobalObject* state, unsigned long requestIdentifier)
{
    addMessage(source, level, message, sourceURL, lineNumber, columnNumber, nullptr, state, requestIdentifier);
}

bool ScriptExecutionContext::dispatchErrorEvent(const String& errorMessage, int lineNumber, int columnNumber, const String& sourceURL, JSC::Exception* exception, CachedScript* cachedScript, bool fromModule)
{
    RefPtr target = errorEventTarget();
    if (!target)
        return false;

    auto* jsGlobalObject = globalObject();
    if (!jsGlobalObject)
        return false;

    ErrorEvent* errorEvent = nullptr;
    if (canIncludeErrorDetails(cachedScript, sourceURL, fromModule))
        errorEvent = &ErrorEvent::create(*jsGlobalObject, errorMessage, sourceURL, lineNumber, columnNumber, { vm(), exception ? exception->value() : JSC::jsNull() });
    else
        errorEvent = &ErrorEvent::create(*jsGlobalObject, "Script error."_s, { }, 0, 0, { });

    ASSERT(!m_inDispatchErrorEvent);
    m_inDispatchErrorEvent = true;
    target->dispatchEvent(*errorEvent);
    m_inDispatchErrorEvent = false;
    return errorEvent->defaultPrevented();
}

int ScriptExecutionContext::circularSequentialID()
{
    if (m_circularSequentialID == std::numeric_limits<int>::max())
        m_circularSequentialID = 0;
    return ++m_circularSequentialID;
}

PublicURLManager& ScriptExecutionContext::publicURLManager()
{
    if (!m_publicURLManager)
        lazyInitialize(m_publicURLManager, PublicURLManager::create(this));
    return *m_publicURLManager;
}

void ScriptExecutionContext::adjustMinimumDOMTimerInterval(Seconds oldMinimumTimerInterval)
{
    if (minimumDOMTimerInterval() != oldMinimumTimerInterval) {
        for (Ref timer : m_timeouts.values())
            timer->updateTimerIntervalIfNecessary();
    }
}

Seconds ScriptExecutionContext::minimumDOMTimerInterval() const
{
    // The default implementation returns the DOMTimer's default
    // minimum timer interval. FIXME: to make it work with dedicated
    // workers, we will have to override it in the appropriate
    // subclass, and provide a way to enumerate a Document's dedicated
    // workers so we can update them all.
    return DOMTimer::defaultMinimumInterval();
}

void ScriptExecutionContext::didChangeTimerAlignmentInterval()
{
    CheckedRef eventLoop = this->eventLoop();
    for (auto& timer : m_timeouts.values())
        eventLoop->didChangeTimerAlignmentInterval(timer->timer());
}

Seconds ScriptExecutionContext::domTimerAlignmentInterval(bool) const
{
    return DOMTimer::defaultAlignmentInterval();
}

RejectedPromiseTracker* ScriptExecutionContext::ensureRejectedPromiseTrackerSlow()
{
    // ScriptExecutionContext::vm() in Worker is only available after WorkerGlobalScope initialization is done.
    // When initializing ScriptExecutionContext, vm() is not ready.

    ASSERT(!m_rejectedPromiseTracker);
    if (auto* globalScope = dynamicDowncast<WorkerOrWorkletGlobalScope>(*this)) {
        auto* scriptController = globalScope->script();
        // Do not re-create the promise tracker if we are in a worker / worklet whose execution is terminating.
        if (!scriptController || scriptController->isTerminatingExecution())
            return nullptr;
    }
    m_rejectedPromiseTracker = makeUnique<RejectedPromiseTracker>(*this, protect(vm()));
    return m_rejectedPromiseTracker.get();
}

void ScriptExecutionContext::removeRejectedPromiseTracker()
{
    m_rejectedPromiseTracker = nullptr;
}

void ScriptExecutionContext::setDatabaseContext(DatabaseContext* databaseContext)
{
    m_databaseContext = databaseContext;
}

bool ScriptExecutionContext::hasPendingActivity() const
{
    checkConsistency();

    // This runs on a GC thread.
    for (SUPPRESS_UNCOUNTED_LOCAL auto& activeDOMObject : m_activeDOMObjects) {
        if (activeDOMObject.hasPendingActivity())
            return true;
    }

    return false;
}

JSC::JSGlobalObject* ScriptExecutionContext::globalObject() const
{
    if (auto* document = dynamicDowncast<Document>(*this)) {
        RefPtr frame = document->frame();
        return frame ? protect(frame->script())->globalObject(mainThreadNormalWorldSingleton()) : nullptr;
    }

    if (auto* globalScope = dynamicDowncast<WorkerOrWorkletGlobalScope>(*this)) {
        CheckedPtr script = globalScope->script();
        return script ? script->globalScopeWrapper() : nullptr;
    }

    ASSERT_NOT_REACHED();
    return nullptr;
}

String ScriptExecutionContext::domainForCachePartition() const
{
    if (m_storageBlockingPolicy != StorageBlockingPolicy::BlockThirdParty)
        return emptyString();

    return protect(topOrigin())->domainForCachePartition();
}

bool ScriptExecutionContext::shouldBlockThirdPartyStorage() const
{
    return m_storageBlockingPolicy == StorageBlockingPolicy::BlockThirdParty;
}

bool ScriptExecutionContext::allowsMediaDevices() const
{
#if ENABLE(MEDIA_STREAM)
    auto* document = dynamicDowncast<Document>(*this);
    if (!document)
        return false;
    auto* page = document->page();
    return page && !page->settings().mediaCaptureRequiresSecureConnection();
#else
    return false;
#endif
}

void ScriptExecutionContext::setActiveServiceWorker(RefPtr<ServiceWorker>&& serviceWorker)
{
    m_activeServiceWorker = WTF::move(serviceWorker);
}

void ScriptExecutionContext::registerServiceWorker(ServiceWorker& serviceWorker)
{
    auto addResult = m_serviceWorkers.add(serviceWorker.identifier(), serviceWorker);
    ASSERT_UNUSED(addResult, addResult.isNewEntry);

    ensureOnMainThread([identifier = serviceWorker.identifier()] {
        ServiceWorkerProvider::singleton().serviceWorkerConnection()->registerServiceWorkerInServer(identifier);
    });
}

void ScriptExecutionContext::unregisterServiceWorker(ServiceWorker& serviceWorker)
{
    m_serviceWorkers.remove(serviceWorker.identifier());

    ensureOnMainThread([identifier = serviceWorker.identifier()] {
        ServiceWorkerProvider::singleton().serviceWorkerConnection()->unregisterServiceWorkerInServer(identifier);
    });
}

ServiceWorkerContainer* ScriptExecutionContext::serviceWorkerContainer()
{
    RefPtr<NavigatorBase> navigator;
    if (auto* document = dynamicDowncast<Document>(*this)) {
        if (RefPtr window = document->window())
            navigator = window->optionalNavigator();
    } else
        navigator = downcast<WorkerGlobalScope>(*this).optionalNavigator();

    return navigator ? &navigator->serviceWorker() : nullptr;
}

ServiceWorkerContainer* ScriptExecutionContext::ensureServiceWorkerContainer()
{
    RefPtr<NavigatorBase> navigator;
    if (auto* document = dynamicDowncast<Document>(*this)) {
        if (RefPtr window = document->window())
            navigator = &window->navigator();
    } else
        navigator = &downcast<WorkerGlobalScope>(*this).navigator();

    return navigator ? &navigator->serviceWorker() : nullptr;
}

void ScriptExecutionContext::setCrossOriginMode(CrossOriginMode crossOriginMode)
{
    globalCrossOriginMode = crossOriginMode;
}

CrossOriginMode ScriptExecutionContext::crossOriginMode()
{
    return globalCrossOriginMode;
}

bool ScriptExecutionContext::postTaskTo(ScriptExecutionContextIdentifier identifier, Task&& task)
{
    Locker locker { allScriptExecutionContextsMapLock };
    // Called from non-main thread.
    SUPPRESS_UNCOUNTED_LOCAL auto* context = allScriptExecutionContextsMap().get(identifier);

    if (!context)
        return false;

    context->postTask(WTF::move(task));
    return true;
}

bool ScriptExecutionContext::postTaskForModeToWorkerOrWorklet(ScriptExecutionContextIdentifier identifier, Task&& task, const String& mode)
{
    Locker locker { allScriptExecutionContextsMapLock };
    // Called from non-main thread.
    SUPPRESS_UNCOUNTED_LOCAL auto* context = dynamicDowncast<WorkerOrWorkletGlobalScope>(allScriptExecutionContextsMap().get(identifier));

    if (!context)
        return false;

    context->postTaskForMode(WTF::move(task), mode);
    return true;
}

bool ScriptExecutionContext::isContextThread(ScriptExecutionContextIdentifier identifier)
{
    Locker locker { allScriptExecutionContextsMapLock };
    RefPtr context = allScriptExecutionContextsMap().get(identifier);
    return context && context->isContextThread();
}

bool ScriptExecutionContext::ensureOnContextThread(ScriptExecutionContextIdentifier identifier, Task&& task)
{
    // Called from non-main thread.
    SUPPRESS_UNCOUNTED_LOCAL ScriptExecutionContext* context = nullptr;
    {
        Locker locker { allScriptExecutionContextsMapLock };
        context = allScriptExecutionContextsMap().get(identifier);

        if (!context)
            return false;

        if (!context->isContextThread()) {
            context->postTask(WTF::move(task));
            return true;
        }
    }

    task.performTask(*context);
    return true;
}

bool ScriptExecutionContext::ensureOnContextThreadForCrossThreadTask(ScriptExecutionContextIdentifier identifier, CrossThreadTask&& crossThreadTask)
{
    {
        Locker locker { allScriptExecutionContextsMapLock };
        // Called from non-main thread.
        SUPPRESS_UNCOUNTED_LOCAL auto* context = allScriptExecutionContextsMap().get(identifier);

        if (!context)
            return false;

        if (!context->isContextThread()) {
            context->postTask([crossThreadTask = WTF::move(crossThreadTask)](ScriptExecutionContext&) mutable {
                crossThreadTask.performTask();
            });
            return true;
        }
    }

    crossThreadTask.performTask();
    return true;
}

void ScriptExecutionContext::queueTask(TaskSource source, Function<void()>&& task)
{
    protect(eventLoop())->queueTask(source, WTF::move(task));
}

EventLoopTimerHandle ScriptExecutionContext::scheduleTask(Seconds timeout, TaskSource source, Function<void()>&& task)
{
    return protect(eventLoop())->scheduleTask(timeout, source, WTF::move(task));
}

EventLoopTimerHandle ScriptExecutionContext::scheduleRepeatingTask(Seconds nextTimeout, Seconds interval, TaskSource source, Function<void()>&& task)
{
    return protect(eventLoop())->scheduleRepeatingTask(nextTimeout, interval, source, WTF::move(task));
}

void ScriptExecutionContext::queueMicrotask(Function<void()>&& task)
{
    protect(eventLoop())->queueMicrotask(protect(vm()), WTF::move(task));
}

void ScriptExecutionContext::performMicrotaskCheckpoint()
{
    protect(eventLoop())->performMicrotaskCheckpoint(protect(vm()));
}

void ScriptExecutionContext::postTaskToResponsibleDocument(Function<void(Document&)>&& callback)
{
    if (auto* document = dynamicDowncast<Document>(*this)) {
        callback(*document);
        return;
    }

    auto* workerOrWorketGlobalScope = dynamicDowncast<WorkerOrWorkletGlobalScope>(*this);
    ASSERT(workerOrWorketGlobalScope);
    if (!workerOrWorketGlobalScope)
        return;

    if (RefPtr thread = workerOrWorketGlobalScope->workerOrWorkletThread()) {
        if (CheckedPtr workerLoaderProxy = thread->workerLoaderProxy()) {
            workerLoaderProxy->postTaskToLoader([callback = WTF::move(callback)](auto&& context) {
                callback(downcast<Document>(context));
            });
        }
        return;
    }

    if (auto* document = downcast<WorkletGlobalScope>(*this).responsibleDocument())
        callback(*document);
}

ClientOrigin ScriptExecutionContext::storageClientOrigin() const
{
    return { storageTopOrigin().data(), securityOrigin()->data() };
}

NODELETE static bool isOriginEquivalentToLocal(const SecurityOrigin& origin)
{
    return origin.isLocal() && !origin.needsStorageAccessFromFileURLsQuirk() && !origin.hasUniversalAccess();
}

ScriptExecutionContext::HasResourceAccess ScriptExecutionContext::canAccessResource(ResourceType type) const
{
    RefPtr origin = securityOrigin();
    if (!origin || origin->isOpaque())
        return HasResourceAccess::No;

    switch (type) {
    case ResourceType::Cookies:
    case ResourceType::Geolocation:
        return HasResourceAccess::Yes;
    case ResourceType::Plugin:
    case ResourceType::WebSQL:
    case ResourceType::IndexedDB:
    case ResourceType::LocalStorage:
    case ResourceType::StorageManager:
        if (isOriginEquivalentToLocal(*origin))
            return HasResourceAccess::No;
        [[fallthrough]];
    case ResourceType::SessionStorage:
        if (m_storageBlockingPolicy == StorageBlockingPolicy::BlockAll)
            return HasResourceAccess::No;
        if ((m_storageBlockingPolicy == StorageBlockingPolicy::BlockThirdParty) && !protect(storageTopOrigin())->isSameOriginAs(*origin) && !origin->hasUniversalAccess())
            return HasResourceAccess::DefaultForThirdParty;
        return HasResourceAccess::Yes;
    }
    RELEASE_ASSERT_NOT_REACHED();
}

ScriptExecutionContext::NotificationCallbackIdentifier ScriptExecutionContext::addNotificationCallback(CompletionHandler<void()>&& callback)
{
    auto identifier = NotificationCallbackIdentifier::generate();
    m_notificationCallbacks.add(identifier, WTF::move(callback));
    return identifier;
}

CompletionHandler<void()> ScriptExecutionContext::takeNotificationCallback(NotificationCallbackIdentifier identifier)
{
    return m_notificationCallbacks.take(identifier);
}

void ScriptExecutionContext::ref()
{
    switch (m_type) {
    case Type::Document:
        return;
    case Type::WorkerOrWorkletGlobalScope:
        uncheckedDowncast<WorkerOrWorkletGlobalScope>(*this).ref();
        break;
    case Type::EmptyScriptExecutionContext:
        uncheckedDowncast<EmptyScriptExecutionContext>(*this).ref();
        break;
    }
}

void ScriptExecutionContext::deref()
{
    switch (m_type) {
    case Type::Document:
        return;
    case Type::WorkerOrWorkletGlobalScope:
        uncheckedDowncast<WorkerOrWorkletGlobalScope>(*this).deref();
        break;
    case Type::EmptyScriptExecutionContext:
        uncheckedDowncast<EmptyScriptExecutionContext>(*this).deref();
        break;
    }
}

bool GCMemberTraits<ScriptExecutionContext>::isGCObject(const ScriptExecutionContext& context)
{
    return context.isDocument();
}

JSC::JSCell* GCMemberTraits<ScriptExecutionContext>::gcCellForGCObject(const ScriptExecutionContext& context)
{
    ASSERT(context.isDocument());
    return gcCell(uncheckedDowncast<Document>(context));
}

void GCMemberTraits<ScriptExecutionContext>::ref(ScriptExecutionContext& context)
{
    ASSERT(!context.isDocument());
    context.ref();
}

void GCMemberTraits<ScriptExecutionContext>::deref(ScriptExecutionContext& context)
{
    ASSERT(!context.isDocument());
    context.deref();
}

// ScriptExecutionContextDispatcher is not guaranteeing dispatching on its own for workers.
// Together with ScriptExecutionContext::enqueueTaskWhenSettled, it meets NativePromise dispatcher contract.
// FIXME: We should investigate how to guarantee task dispatching to workers.
class ScriptExecutionContextDispatcher final
    : public GuaranteedSerialFunctionDispatcher {
public:
    static Ref<ScriptExecutionContextDispatcher> create(ScriptExecutionContext& context) { return adoptRef(*new ScriptExecutionContextDispatcher(context)); }

private:
    explicit ScriptExecutionContextDispatcher(ScriptExecutionContext& context)
        : m_identifier(context.identifier())
        , m_workerThreadId(context.isWorkerGlobalScope() ? std::optional { Thread::currentSingleton().uid() } : std::nullopt)
    {
    }

    // GuaranteedSerialFunctionDispatcher
    void dispatch(Function<void()>&& callback) final
    {
        if (!m_workerThreadId) {
            callOnMainThread(WTF::move(callback));
            return;
        }
        ScriptExecutionContext::postTaskTo(m_identifier, WTF::move(callback));
    }
    bool isCurrent() const final
    {
        return m_workerThreadId ? *m_workerThreadId == Thread::currentSingleton().uid() : isMainThread();
    }
    void dispatchAfter(Seconds delay, Function<void()>&& callback) final
    {
        RunLoop::mainSingleton().dispatchAfter(delay, [protectedThis = Ref { *this }, callback = WTF::move(callback)] mutable {
            protectedThis->dispatch(WTF::move(callback));
        });
    }

    ScriptExecutionContextIdentifier m_identifier;
    const std::optional<uint32_t> m_workerThreadId;
};

GuaranteedSerialFunctionDispatcher& ScriptExecutionContext::nativePromiseDispatcher()
{
    if (!m_nativePromiseDispatcher)
        lazyInitialize(m_nativePromiseDispatcher, ScriptExecutionContextDispatcher::create(*this));
    return *m_nativePromiseDispatcher;
}

bool ScriptExecutionContext::requiresScriptTrackingPrivacyProtection(ScriptTrackingPrivacyCategory category, IncludeConsoleLog includeConsoleLog)
{
    RefPtr vm = vmIfExists();
    if (!vm)
        return false;

    if (!vm->topCallFrame)
        return false;

    auto [taintedness, taintedURL] = JSC::sourceTaintedOriginFromStack(*vm, vm->topCallFrame);
    switch (taintedness) {
    case JSC::SourceTaintedOrigin::Untainted:
    case JSC::SourceTaintedOrigin::IndirectlyTaintedByHistory:
        return false;
    case JSC::SourceTaintedOrigin::IndirectlyTainted:
    case JSC::SourceTaintedOrigin::KnownTainted:
        break;
    }

    auto* document = dynamicDowncast<Document>(*this);
    if (!document)
        return true;

    RefPtr page = document->page();
    if (!page)
        return true;

    bool shouldApplyConsistently = (category == ScriptTrackingPrivacyCategory::QueryParameters && document->quirks().needsConsistentQueryParameterFilteringQuirkForScript(taintedURL))
        || document->quirks().mayBenefitFromFingerprintingProtectionQuirk(taintedURL);
    if (!shouldEnableScriptTrackingPrivacy(category, advancedPrivacyProtections(), shouldApplyConsistently))
        return false;

    if (page->shouldAllowScriptAccess(taintedURL, protect(topOrigin()), category) && !shouldApplyConsistently)
        return false;

    if (!page->settings().scriptTrackingPrivacyLoggingEnabled())
        return true;

    if ((includeConsoleLog == IncludeConsoleLog::No || !page->reportScriptTrackingPrivacy(taintedURL, category)) && !shouldApplyConsistently)
        return true;

    addConsoleMessage(MessageSource::Security, MessageLevel::Info, makeLogMessage(taintedURL, category));
    return true;
}

bool ScriptExecutionContext::isAlwaysOnLoggingAllowed() const
{
    auto sessionID = this->sessionID();
    if (!sessionID)
        return false;

    return sessionID->isAlwaysOnLoggingAllowed() || settingsValues().allowPrivacySensitiveOperationsInNonPersistentDataStores;
}

WebCoreOpaqueRoot root(ScriptExecutionContext* context)
{
    return WebCoreOpaqueRoot { context };
}

} // namespace WebCore
