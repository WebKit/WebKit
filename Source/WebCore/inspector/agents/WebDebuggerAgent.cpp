/*
 * Copyright (C) 2014-2022 Apple Inc. All rights reserved.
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
 */

#include "config.h"
#include "WebDebuggerAgent.h"

#include "DocumentSettingsValues.h"
#include "EventListener.h"
#include "EventTarget.h"
#include "InspectorIdentifierRegistry.h"
#include "InstrumentingAgents.h"
#include "JSDOMGlobalObject.h"
#include "RemoteFrameClient.h"
#include "ScriptExecutionContext.h"
#include "Timer.h"
#include <JavaScriptCore/AsyncStackTrace.h>
#include <JavaScriptCore/ScriptCallStack.h>
#include <JavaScriptCore/ScriptCallStackFactory.h>
#include <wtf/Borrow.h>
#include <wtf/TZoneMallocInlines.h>

namespace WebCore {

using namespace Inspector;

WTF_MAKE_TZONE_ALLOCATED_IMPL(WebDebuggerAgent);

WebDebuggerAgent::WebDebuggerAgent(WebAgentContext& context)
    : InspectorDebuggerAgent(context)
    , m_instrumentingAgents(context.instrumentingAgents)
{
}

WebDebuggerAgent::~WebDebuggerAgent() = default;

bool WebDebuggerAgent::enabled() const
{
    return Ref { m_instrumentingAgents.get() }->enabledWebDebuggerAgent() == this && InspectorDebuggerAgent::enabled();
}

RefPtr<StringImpl> WebDebuggerAgent::requestIdForScript(JSC::JSGlobalObject* globalObject, const JSC::Debugger::Script& script)
{
    auto requestId = InspectorDebuggerAgent::requestIdForScript(globalObject, script);
    if (isEmpty(requestId))
        return requestId;

    if (RefPtr context = uncheckedDowncast<JSDOMGlobalObject>(globalObject)->scriptExecutionContext()) {
        if (context->settingsValues().siteIsolationEnabled && !context->isServiceWorkerGlobalScope())
            return Inspector::IdentifierRegistry::protocolRequestId(context->identifier().processIdentifier(), ResourceLoaderIdentifier(script.requestIdentifier)).releaseImpl();
    }

    return requestId;
}

void WebDebuggerAgent::internalEnable()
{
    Ref { m_instrumentingAgents.get() }->setEnabledWebDebuggerAgent(this);

    InspectorDebuggerAgent::internalEnable();
}

void WebDebuggerAgent::internalDisable(bool isBeingDestroyed)
{
    Ref { m_instrumentingAgents.get() }->setEnabledWebDebuggerAgent(nullptr);

    InspectorDebuggerAgent::internalDisable(isBeingDestroyed);
}

void WebDebuggerAgent::didAddEventListener(EventTarget& target, const AtomString& eventType, EventListener& listener, bool capture)
{
    if (!breakpointsActive())
        return;

    auto& eventListeners = target.eventListeners(eventType);
    auto position = eventListeners.findIf([&](auto& registeredListener) {
        return &registeredListener->callback() == &listener && registeredListener->useCapture() == capture;
    });
    if (position == notFound)
        return;

    Ref registeredListener = eventListeners.at(position);
    if (m_registeredEventListeners.contains(registeredListener.ptr()))
        return;

    auto* globalObject = protect(target.scriptExecutionContext())->globalObject();
    if (!globalObject)
        return;

    int identifier = m_nextEventListenerIdentifier++;
    m_registeredEventListeners.set(registeredListener.ptr(), identifier);

    didScheduleAsyncCall(globalObject, InspectorDebuggerAgent::AsyncCallType::EventListener, identifier, registeredListener->isOnce());
}

void WebDebuggerAgent::willRemoveEventListener(EventTarget& target, const AtomString& eventType, EventListener& listener, bool capture)
{
    auto& eventListeners = target.eventListeners(eventType);
    size_t listenerIndex = eventListeners.findIf([&](auto& registeredListener) {
        return &registeredListener->callback() == &listener && registeredListener->useCapture() == capture;
    });

    if (listenerIndex == notFound)
        return;

    int identifier = m_registeredEventListeners.take(eventListeners[listenerIndex].ptr());
    didCancelAsyncCall(InspectorDebuggerAgent::AsyncCallType::EventListener, identifier);
}

void WebDebuggerAgent::willHandleEvent(const RegisteredEventListener& listener)
{
    auto it = m_registeredEventListeners.find(&listener);
    if (it == m_registeredEventListeners.end())
        return;

    // Save the identifier for the listener we're about to dispatch an event to in case it's removed.
    m_dispatchedEventListeners.set(&listener, it->value);

    willDispatchAsyncCall(InspectorDebuggerAgent::AsyncCallType::EventListener, it->value);
}

void WebDebuggerAgent::didHandleEvent(const RegisteredEventListener& listener)
{
    auto it = m_dispatchedEventListeners.find(&listener);
    if (it == m_dispatchedEventListeners.end())
        return;

    didDispatchAsyncCall(InspectorDebuggerAgent::AsyncCallType::EventListener, it->value);

    m_dispatchedEventListeners.remove(it);
}

int WebDebuggerAgent::willPostMessage()
{
    if (!breakpointsActive())
        return 0;

    auto postMessageIdentifier = m_nextPostMessageIdentifier++;
    m_postMessageTasks.add(postMessageIdentifier);
    return postMessageIdentifier;
}

void WebDebuggerAgent::didPostMessage(int postMessageIdentifier, JSC::JSGlobalObject& state)
{
    if (!breakpointsActive())
        return;

    if (!postMessageIdentifier || !m_postMessageTasks.contains(postMessageIdentifier))
        return;

    didScheduleAsyncCall(&state, InspectorDebuggerAgent::AsyncCallType::PostMessage, postMessageIdentifier, true);
}

static Ref<Inspector::ScriptCallStack> remoteCallStack(const Vector<RemoteMessageCallFrame>& callFrames, size_t maxFrameCount)
{
    size_t frameCount = std::min({ callFrames.size(), maxFrameCount, Inspector::ScriptCallStack::maxCallStackSizeToCapture });
    Borrow borrowedCallFrames { callFrames };
    return Inspector::ScriptCallStack::create(Vector<Inspector::ScriptCallFrame>(frameCount, [&](size_t i) {
        auto& callFrame = borrowedCallFrames[i];
        return Inspector::ScriptCallFrame { callFrame.functionName.impl(), callFrame.sourceURL.impl(), JSC::noSourceID, { callFrame.lineNumber, callFrame.columnNumber } };
    }));
}

template<typename StackTrace>
static Vector<RemoteMessageCallFrame> remoteMessageCallFrames(const StackTrace& stackTrace)
{
    return Vector<RemoteMessageCallFrame>(stackTrace.size(), [&](size_t i) {
        auto& callFrame = stackTrace.at(i);
        return RemoteMessageCallFrame { callFrame.functionName(), callFrame.sourceURL(), callFrame.lineNumber(), callFrame.columnNumber() };
    });
}

void WebDebuggerAgent::captureRemotePostMessageStackTrace(JSC::JSGlobalObject& state, Vector<Vector<RemoteMessageCallFrame>>& senderStackTrace)
{
    if (!asyncStackTraceDepth() || !breakpointsActive())
        return;

    Ref callStack = Inspector::createScriptCallStack(&state, asyncStackTraceDepth());
    if (!callStack->size())
        return;

    size_t frameCount = callStack->size();
    senderStackTrace.append(remoteMessageCallFrames(callStack.get()));

    // One entry past the depth, so that a receiver with the same depth can report the truncation.
    for (RefPtr asyncStackTrace = currentParentStackTrace(); asyncStackTrace; asyncStackTrace = asyncStackTrace->parentStackTrace()) {
        bool reachedDepth = frameCount >= static_cast<size_t>(asyncStackTraceDepth());
        frameCount += asyncStackTrace->size();
        senderStackTrace.append(remoteMessageCallFrames(*asyncStackTrace));
        if (reachedDepth)
            break;
    }
}

void WebDebuggerAgent::didPostMessageFromRemoteFrame(int postMessageIdentifier, const Vector<Vector<RemoteMessageCallFrame>>& senderStackTrace)
{
    if (!asyncStackTraceDepth() || !breakpointsActive())
        return;

    if (!postMessageIdentifier || !m_postMessageTasks.contains(postMessageIdentifier))
        return;

    // The sender is not trusted to bound its stack: the chain is destroyed recursively. Keep
    // entries up to this agent's depth, plus the one after it so that truncation is reported.
    Vector<Ref<Inspector::ScriptCallStack>> callStacks;
    size_t frameCount = 0;
    for (auto& callFrames : borrow(senderStackTrace)) {
        if (callFrames.isEmpty())
            continue;
        auto callStack = remoteCallStack(callFrames, asyncStackTraceDepth());
        if (!callStack->size())
            continue;
        bool reachedDepth = frameCount >= static_cast<size_t>(asyncStackTraceDepth());
        frameCount += callStack->size();
        callStacks.append(WTF::move(callStack));
        if (reachedDepth)
            break;
    }

    if (callStacks.isEmpty())
        return;

    // The sender's stack arrives innermost first; each async parent has to exist before its child.
    RefPtr<Inspector::AsyncStackTrace> parent;
    for (size_t i = callStacks.size(); i-- > 1; )
        parent = Inspector::AsyncStackTrace::create(callStacks[i].copyRef(), true, WTF::move(parent));

    didScheduleAsyncCall(callStacks[0].copyRef(), InspectorDebuggerAgent::AsyncCallType::PostMessage, postMessageIdentifier, true, WTF::move(parent));
}

void WebDebuggerAgent::didFailPostMessage(int postMessageIdentifier)
{
    if (!postMessageIdentifier)
        return;

    auto it = m_postMessageTasks.find(postMessageIdentifier);
    if (it == m_postMessageTasks.end())
        return;

    didCancelAsyncCall(InspectorDebuggerAgent::AsyncCallType::PostMessage, postMessageIdentifier);

    m_postMessageTasks.remove(it);
}

void WebDebuggerAgent::willDispatchPostMessage(int postMessageIdentifier)
{
    if (!postMessageIdentifier || !m_postMessageTasks.contains(postMessageIdentifier))
        return;

    willDispatchAsyncCall(InspectorDebuggerAgent::AsyncCallType::PostMessage, postMessageIdentifier);
}

void WebDebuggerAgent::didDispatchPostMessage(int postMessageIdentifier)
{
    if (!postMessageIdentifier)
        return;

    auto it = m_postMessageTasks.find(postMessageIdentifier);
    if (it == m_postMessageTasks.end())
        return;

    didDispatchAsyncCall(InspectorDebuggerAgent::AsyncCallType::PostMessage, postMessageIdentifier);

    m_postMessageTasks.remove(it);
}

void WebDebuggerAgent::didRequestAnimationFrame(int callbackId, JSC::JSGlobalObject& state)
{
    if (!breakpointsActive())
        return;

    didScheduleAsyncCall(&state, InspectorDebuggerAgent::AsyncCallType::RequestAnimationFrame, callbackId, true);
}

void WebDebuggerAgent::willFireAnimationFrame(int callbackId)
{
    willDispatchAsyncCall(InspectorDebuggerAgent::AsyncCallType::RequestAnimationFrame, callbackId);
}

void WebDebuggerAgent::didCancelAnimationFrame(int callbackId)
{
    didCancelAsyncCall(InspectorDebuggerAgent::AsyncCallType::RequestAnimationFrame, callbackId);
}

void WebDebuggerAgent::didFireAnimationFrame(int callbackId)
{
    didDispatchAsyncCall(InspectorDebuggerAgent::AsyncCallType::RequestAnimationFrame, callbackId);
}

void WebDebuggerAgent::didClearAsyncStackTraceData()
{
    InspectorDebuggerAgent::didClearAsyncStackTraceData();

    m_registeredEventListeners.clear();
    m_dispatchedEventListeners.clear();
    m_postMessageTasks.clear();
    m_nextEventListenerIdentifier = 1;
    m_nextPostMessageIdentifier = 1;
}

} // namespace WebCore
