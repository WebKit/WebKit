/*
 * Copyright (C) 2011 Google Inc. All rights reserved.
 * Copyright (C) 2015 Apple Inc. All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions are
 * met:
 *
 *     * Redistributions of source code must retain the above copyright
 * notice, this list of conditions and the following disclaimer.
 *     * Redistributions in binary form must reproduce the above
 * copyright notice, this list of conditions and the following disclaimer
 * in the documentation and/or other materials provided with the
 * distribution.
 *     * Neither the name of Google Inc. nor the names of its
 * contributors may be used to endorse or promote products derived from
 * this software without specific prior written permission.
 *
 * THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS
 * "AS IS" AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT
 * LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR
 * A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT
 * OWNER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL,
 * SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT
 * LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE,
 * DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY
 * THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
 * OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

#include "config.h"
#include "InspectorDOMDebuggerAgent.h"

#include "Document.h"
#include "Event.h"
#include "EventTarget.h"
#include "FrameDOMAgent.h"
#include "FrameDebuggerAgent.h"
#include "FrameDestructionObserverInlines.h"
#include "FrameInspectorController.h"
#include "InspectorDOMAgent.h"
#include "InstrumentingAgents.h"
#include "JSDOMGlobalObject.h"
#include "JSDOMWrapperCache.h"
#include "JSEvent.h"
#include "JSEventListener.h"
#include "LocalFrame.h"
#include "RegisteredEventListener.h"
#include "ResourceRequest.h"
#include "ScriptDisallowedScope.h"
#include "ScriptExecutionContext.h"
#include "WebInjectedScriptManager.h"
#include <JavaScriptCore/ContentSearchUtilities.h>
#include <JavaScriptCore/InjectedScript.h>
#include <JavaScriptCore/InjectedScriptManager.h>
#include <JavaScriptCore/InspectorFrontendDispatchers.h>
#include <JavaScriptCore/RegularExpression.h>
#include <wtf/Borrow.h>
#include <wtf/JSONValues.h>
#include <wtf/TZoneMallocInlines.h>

namespace WebCore {

using namespace Inspector;

WTF_MAKE_TZONE_ALLOCATED_IMPL(InspectorDOMDebuggerAgent);

InspectorDOMDebuggerAgent::InspectorDOMDebuggerAgent(WebAgentContext& context, InspectorDebuggerAgent* debuggerAgent)
    : InspectorAgentBase("DOMDebugger"_s, context)
    , m_debuggerAgent(debuggerAgent)
    , m_backendDispatcher(Inspector::DOMDebuggerBackendDispatcher::create(protect(context.backendDispatcher), this))
    , m_injectedScriptManager(context.injectedScriptManager)
{
    if (CheckedPtr agent = m_debuggerAgent)
        agent->addListener(*this);
}

InspectorDOMDebuggerAgent::~InspectorDOMDebuggerAgent() = default;

// FIXME: <https://webkit.org/b/328683> Remove once DOM breakpoints on page-tree nodes and event breakpoints
// are served only by frame target agents.
// Under site isolation PageDebugger is attached to nothing, so pauses scheduled on the page's
// debugger agent are silently dropped; the frame's FrameDebugger is the attached one.
// The page's InstrumentingAgents never has enabledFrameDebuggerAgent set (only
// FrameDebuggerAgent::internalEnable sets it, on its own frame), so the fallback chain yields null
// here rather than the page's slot.
Inspector::InspectorDebuggerAgent* InspectorDOMDebuggerAgent::pausingDebuggerAgentForFrame(RefPtr<LocalFrame>&& frame) const
{
    if (frame) {
        if (auto* frameDebuggerAgent = frame->inspectorController().instrumentingAgents().enabledFrameDebuggerAgent())
            return frameDebuggerAgent;
    }
    return m_debuggerAgent.get();
}

Inspector::InspectorDebuggerAgent* InspectorDOMDebuggerAgent::pausingDebuggerAgent(ScriptExecutionContext& context) const
{
    RefPtr document = dynamicDowncast<Document>(context);
    RefPtr<LocalFrame> frame = document ? document->frame() : nullptr;
    return pausingDebuggerAgentForFrame(WTF::move(frame));
}

// `$event` is read back by evaluateOnCallFrame on the paused call frame's target, so it must be written
// to that target's manager; FrameInspectorController owns one separate from the page's.
Inspector::InjectedScriptManager& InspectorDOMDebuggerAgent::injectedScriptManagerForContext(ScriptExecutionContext& context) const
{
    if (RefPtr document = dynamicDowncast<Document>(context)) {
        if (RefPtr frame = document->frame()) {
            if (frame->inspectorController().instrumentingAgents().enabledFrameDebuggerAgent())
                return downcast<Document>(context).frame()->inspectorController().injectedScriptManager();
        }
    }
    return m_injectedScriptManager.get();
}

bool InspectorDOMDebuggerAgent::enabled() const
{
    return Ref { m_instrumentingAgents.get() }->enabledDOMDebuggerAgent() == this;
}

void InspectorDOMDebuggerAgent::enable()
{
    Ref { m_instrumentingAgents.get() }->setEnabledDOMDebuggerAgent(this);
}

void InspectorDOMDebuggerAgent::disable()
{
    Ref { m_instrumentingAgents.get() }->setEnabledDOMDebuggerAgent(nullptr);

    m_listenerBreakpoints.clear();
    m_pauseOnAllIntervalsBreakpoint = nullptr;
    m_pauseOnAllListenersBreakpoint = nullptr;
    m_pauseOnAllTimeoutsBreakpoint = nullptr;
    m_pauseOnAllAnimationFramesBreakpoint = nullptr;
    m_scheduledListenerBreakpoints.clear();

    m_urlBreakpoints.clear();
    m_pauseOnAllURLsBreakpoint = nullptr;
}

// Browser debugger agent enabled only when JS debugger is enabled.
void InspectorDOMDebuggerAgent::debuggerWasEnabled()
{
    ASSERT(!enabled());
    enable();
}

void InspectorDOMDebuggerAgent::debuggerWasDisabled()
{
    ASSERT(enabled());
    disable();
}

void InspectorDOMDebuggerAgent::didCreateFrontendAndBackend()
{
}

void InspectorDOMDebuggerAgent::willDestroyFrontendAndBackend(Inspector::DisconnectReason)
{
    disable();
}

void InspectorDOMDebuggerAgent::discardAgent()
{
    if (CheckedPtr agent = m_debuggerAgent)
        agent->removeListener(*this);
    m_debuggerAgent = nullptr;
}

void InspectorDOMDebuggerAgent::mainFrameNavigated()
{
    for (auto& breakpoint : m_listenerBreakpoints)
        breakpoint.specialBreakpoint->resetHitCount();

    if (m_pauseOnAllIntervalsBreakpoint)
        m_pauseOnAllIntervalsBreakpoint->resetHitCount();

    if (m_pauseOnAllListenersBreakpoint)
        m_pauseOnAllListenersBreakpoint->resetHitCount();

    if (m_pauseOnAllTimeoutsBreakpoint)
        m_pauseOnAllTimeoutsBreakpoint->resetHitCount();

    if (m_pauseOnAllAnimationFramesBreakpoint)
        m_pauseOnAllAnimationFramesBreakpoint->resetHitCount();
}

Inspector::Protocol::ErrorStringOr<void> InspectorDOMDebuggerAgent::setEventBreakpoint(Inspector::Protocol::DOMDebugger::EventBreakpointType breakpointType, const String& eventName, std::optional<bool>&& caseSensitive, std::optional<bool>&& isRegex, RefPtr<JSON::Object>&& options)
{
    Inspector::Protocol::ErrorString errorString;

    auto breakpoint = InspectorDebuggerAgent::debuggerBreakpointFromPayload(errorString, WTF::move(options));
    if (!breakpoint)
        return makeUnexpected(errorString);

    if (!eventName.isEmpty()) {
        if (breakpointType == Inspector::Protocol::DOMDebugger::EventBreakpointType::Listener) {
            EventBreakpoint eventBreakpoint;
            eventBreakpoint.eventName = eventName;
            if (caseSensitive)
                eventBreakpoint.caseSensitive = *caseSensitive;
            if (isRegex)
                eventBreakpoint.isRegex = *isRegex;
            eventBreakpoint.specialBreakpoint = WTF::move(breakpoint);

            if (!m_listenerBreakpoints.appendIfNotContains(WTF::move(eventBreakpoint)))
                return makeUnexpected("Breakpoint with given eventName, given caseSensitive, and given isRegex already exists"_s);
            return { };
        }

        return makeUnexpected("Unexpected eventName"_s);
    }

    if (caseSensitive)
        return makeUnexpected("Unexpected caseSensitive"_s);

    if (isRegex)
        return makeUnexpected("Unexpected isRegex"_s);

    switch (breakpointType) {
    case Inspector::Protocol::DOMDebugger::EventBreakpointType::AnimationFrame:
        if (m_pauseOnAllAnimationFramesBreakpoint)
            return makeUnexpected("Breakpoint for AnimationFrame already exists"_s);
        m_pauseOnAllAnimationFramesBreakpoint = WTF::move(breakpoint);
        return { };

    case Inspector::Protocol::DOMDebugger::EventBreakpointType::Interval:
        if (m_pauseOnAllIntervalsBreakpoint)
            return makeUnexpected("Breakpoint for Interval already exists"_s);
        m_pauseOnAllIntervalsBreakpoint = WTF::move(breakpoint);
        return { };

    case Inspector::Protocol::DOMDebugger::EventBreakpointType::Listener:
        if (m_pauseOnAllListenersBreakpoint)
            return makeUnexpected("Breakpoint for Listener already exists"_s);
        m_pauseOnAllListenersBreakpoint = WTF::move(breakpoint);
        return { };

    case Inspector::Protocol::DOMDebugger::EventBreakpointType::Timeout:
        if (m_pauseOnAllTimeoutsBreakpoint)
            return makeUnexpected("Breakpoint for Timeout already exists"_s);
        m_pauseOnAllTimeoutsBreakpoint = WTF::move(breakpoint);
        return { };
    }

    ASSERT_NOT_REACHED();
    return makeUnexpected("Not supported"_s);
}

Inspector::Protocol::ErrorStringOr<void> InspectorDOMDebuggerAgent::removeEventBreakpoint(Inspector::Protocol::DOMDebugger::EventBreakpointType breakpointType, const String& eventName, std::optional<bool>&& caseSensitive, std::optional<bool>&& isRegex)
{
    Inspector::Protocol::ErrorString errorString;

    if (!eventName.isEmpty()) {
        if (breakpointType == Inspector::Protocol::DOMDebugger::EventBreakpointType::Listener) {
            EventBreakpoint eventBreakpoint;
            eventBreakpoint.eventName = eventName;
            if (caseSensitive)
                eventBreakpoint.caseSensitive = *caseSensitive;
            if (isRegex)
                eventBreakpoint.isRegex = *isRegex;

            if (!m_listenerBreakpoints.removeAll(eventBreakpoint))
                return makeUnexpected("Breakpoint for given eventName, given caseSensitive, and given isRegex missing"_s);
            return { };
        }

        return makeUnexpected("Unexpected eventName"_s);
    }

    if (caseSensitive)
        return makeUnexpected("Unexpected caseSensitive"_s);

    if (isRegex)
        return makeUnexpected("Unexpected isRegex"_s);

    switch (breakpointType) {
    case Inspector::Protocol::DOMDebugger::EventBreakpointType::AnimationFrame:
        if (!m_pauseOnAllAnimationFramesBreakpoint)
            return makeUnexpected("Breakpoint for AnimationFrame missing"_s);
        m_pauseOnAllAnimationFramesBreakpoint = nullptr;
        return { };

    case Inspector::Protocol::DOMDebugger::EventBreakpointType::Interval:
        if (!m_pauseOnAllIntervalsBreakpoint)
            return makeUnexpected("Breakpoint for Intervals missing"_s);
        m_pauseOnAllIntervalsBreakpoint = nullptr;
        return { };

    case Inspector::Protocol::DOMDebugger::EventBreakpointType::Listener:
        if (!m_pauseOnAllListenersBreakpoint)
            return makeUnexpected("Breakpoint for Listeners missing"_s);
        m_pauseOnAllListenersBreakpoint = nullptr;
        return { };

    case Inspector::Protocol::DOMDebugger::EventBreakpointType::Timeout:
        if (!m_pauseOnAllTimeoutsBreakpoint)
            return makeUnexpected("Breakpoint for Timeouts missing"_s);
        m_pauseOnAllTimeoutsBreakpoint = nullptr;
        return { };
    }

    ASSERT_NOT_REACHED();
    return makeUnexpected("Not supported"_s);
}

static JSC::JSGlobalObject* globalObjectFor(ScriptExecutionContext& scriptExecutionContext, EventListener& eventListener)
{
    if (auto* jsEventListener = dynamicDowncast<JSEventListener>(eventListener)) {
        if (RefPtr isolatedWorld = jsEventListener->isolatedWorld())
            return toJSDOMGlobalObject(scriptExecutionContext, *isolatedWorld);
    }

    return scriptExecutionContext.globalObject();
}

// FIXME: <https://webkit.org/b/323034> A main frame listener can have a breakpoint in both agents, and only the frame agent's applies.
static RefPtr<JSC::Breakpoint> breakpointForEventListener(InstrumentingAgents& agents, Event& event, const RegisteredEventListener& registeredEventListener, bool* matchedPageDOMAgent = nullptr)
{
    Ref currentTarget = *event.currentTarget();
    if (CheckedPtr frameDOMAgent = agents.persistentFrameDOMAgent()) {
        if (auto breakpoint = frameDOMAgent->breakpointForEventListener(currentTarget, event.type(), registeredEventListener.callback(), registeredEventListener.useCapture()))
            return breakpoint;
    }
    if (CheckedPtr domAgent = agents.persistentDOMAgent()) {
        if (auto breakpoint = domAgent->breakpointForEventListener(currentTarget, event.type(), registeredEventListener.callback(), registeredEventListener.useCapture())) {
            if (matchedPageDOMAgent)
                *matchedPageDOMAgent = true;
            return breakpoint;
        }
    }
    return nullptr;
}

void InspectorDOMDebuggerAgent::willHandleEvent(ScriptExecutionContext& scriptExecutionContext, Event& event, const RegisteredEventListener& registeredEventListener)
{
    // `event.target()->scriptExecutionContext()` can change between `willHandleEvent` and `didHandleEvent`. The passed
    // `scriptExecutionContext` parameter will always match in companion calls to `willHandleEvent` and
    // `didHandleEvent`, and will not be null.
    auto state = globalObjectFor(scriptExecutionContext, registeredEventListener.callback());
    auto injectedScript = CheckedRef { injectedScriptManagerForContext(scriptExecutionContext) }->injectedScriptFor(state);
    if (injectedScript.hasNoValue())
        return;

    // Set Web Inspector console command line `$event` getter.
    {
        JSC::JSLockHolder lock(state);

        injectedScript.setEventValue(toJS(state, deprecatedGlobalObjectForPrototype(state), event));
    }

    CheckedPtr debuggerAgent = pausingDebuggerAgent(scriptExecutionContext);
    if (!debuggerAgent->breakpointsActive())
        return;

    Ref agents = m_instrumentingAgents.get();
    bool matchedPageDOMAgent = false;

    auto breakpoint = m_pauseOnAllListenersBreakpoint;
    if (!breakpoint) {
        for (auto& eventBreakpoint : borrow(m_listenerBreakpoints)) {
            if (eventBreakpoint.matches(event.type())) {
                ASSERT(eventBreakpoint.specialBreakpoint);
                breakpoint = eventBreakpoint.specialBreakpoint.copyRef();
                break;
            }
        }
    }
    if (!breakpoint) {
        breakpoint = breakpointForEventListener(agents, event, registeredEventListener, &matchedPageDOMAgent);
        if (breakpoint)
            m_scheduledListenerBreakpoints.set(&registeredEventListener, *breakpoint);
    }
    if (!breakpoint)
        return;

    Ref<JSON::Object> eventData = JSON::Object::create();
    eventData->setString("eventName"_s, event.type().impl());
    Ref currentTarget = *event.currentTarget();
    Inspector::Protocol::DOM::EventListenerId eventListenerId = 0;
    CheckedPtr frameDOMAgent = matchedPageDOMAgent ? nullptr : agents->persistentFrameDOMAgent();
    if (frameDOMAgent) {
        eventListenerId = frameDOMAgent->idForEventListener(currentTarget, event.type(), registeredEventListener.callback(), registeredEventListener.useCapture());
        if (eventListenerId)
            eventData->setBoolean("frameTarget"_s, true);
    }
    if (!eventListenerId) {
        if (CheckedPtr domAgent = agents->persistentDOMAgent())
            eventListenerId = domAgent->idForEventListener(currentTarget, event.type(), registeredEventListener.callback(), registeredEventListener.useCapture());
    }
    if (eventListenerId)
        eventData->setInteger("eventListenerId"_s, eventListenerId);

    debuggerAgent->schedulePauseForSpecialBreakpoint(*breakpoint, Inspector::DebuggerFrontendDispatcher::Reason::Listener, WTF::move(eventData));
}

void InspectorDOMDebuggerAgent::didHandleEvent(ScriptExecutionContext& scriptExecutionContext, Event& event, const RegisteredEventListener& registeredEventListener)
{
    // `event.target()->scriptExecutionContext()` can change between `willHandleEvent` and `didHandleEvent`. Here it
    // could also be nullptr. The passed `scriptExecutionContext` parameter here will always match in companion calls to
    // `willHandleEvent` and `didHandleEvent`, and will not be null.
    RefPtr scheduledListenerBreakpoint = m_scheduledListenerBreakpoints.take(&registeredEventListener);

    auto state = globalObjectFor(scriptExecutionContext, registeredEventListener.callback());
    auto injectedScript = CheckedRef { injectedScriptManagerForContext(scriptExecutionContext) }->injectedScriptFor(state);
    if (injectedScript.hasNoValue())
        return;

    // Clear Web Inspector console command line `$event` getter.
    {
        JSC::JSLockHolder lock(state);

        injectedScript.clearEventValue();
    }

    // The frame's Debugger domain can be enabled between will/did (an iframe created from a listener
    // reaches Debugger.enable), so the agent resolved here may not be the one willHandleEvent armed.
    // Cancel on both candidates: an uncancelled arm occupies that debugger's only special-breakpoint
    // slot for good, and cancelling an agent that never armed this breakpoint is a no-op.
    CheckedPtr debuggerAgent = pausingDebuggerAgent(scriptExecutionContext);
    CheckedPtr fallbackDebuggerAgent = m_debuggerAgent != debuggerAgent ? m_debuggerAgent : nullptr;
    if (!debuggerAgent->breakpointsActive() && !(fallbackDebuggerAgent && fallbackDebuggerAgent->breakpointsActive()))
        return;

    auto breakpoint = m_pauseOnAllListenersBreakpoint;
    if (!breakpoint) {
        for (auto& eventBreakpoint : borrow(m_listenerBreakpoints)) {
            if (eventBreakpoint.matches(event.type())) {
                ASSERT(eventBreakpoint.specialBreakpoint);
                breakpoint = eventBreakpoint.specialBreakpoint.copyRef();
                break;
            }
        }
    }
    if (!breakpoint)
        breakpoint = WTF::move(scheduledListenerBreakpoint);
    if (!breakpoint)
        return;

    debuggerAgent->cancelPauseForSpecialBreakpoint(*breakpoint);
    if (fallbackDebuggerAgent)
        fallbackDebuggerAgent->cancelPauseForSpecialBreakpoint(*breakpoint);
}

void InspectorDOMDebuggerAgent::willFireTimer(Inspector::InspectorDebuggerAgent* debuggerAgent, bool oneShot)
{
    if (!debuggerAgent || !debuggerAgent->breakpointsActive())
        return;

    auto breakpoint = oneShot ? m_pauseOnAllTimeoutsBreakpoint : m_pauseOnAllIntervalsBreakpoint;
    if (!breakpoint)
        return;

    auto breakReason = oneShot ? Inspector::DebuggerFrontendDispatcher::Reason::Timeout : Inspector::DebuggerFrontendDispatcher::Reason::Interval;
    protect(debuggerAgent)->schedulePauseForSpecialBreakpoint(*breakpoint, breakReason);
}

void InspectorDOMDebuggerAgent::didFireTimer(Inspector::InspectorDebuggerAgent* debuggerAgent, bool oneShot)
{
    if (!debuggerAgent || !debuggerAgent->breakpointsActive())
        return;

    auto breakpoint = oneShot ? m_pauseOnAllTimeoutsBreakpoint : m_pauseOnAllIntervalsBreakpoint;
    if (!breakpoint)
        return;

    protect(debuggerAgent)->cancelPauseForSpecialBreakpoint(*breakpoint);
}

void InspectorDOMDebuggerAgent::willFireAnimationFrame(Inspector::InspectorDebuggerAgent* debuggerAgent)
{
    if (!debuggerAgent || !debuggerAgent->breakpointsActive())
        return;

    auto breakpoint = m_pauseOnAllAnimationFramesBreakpoint;
    if (!breakpoint)
        return;

    protect(debuggerAgent)->schedulePauseForSpecialBreakpoint(*breakpoint, Inspector::DebuggerFrontendDispatcher::Reason::AnimationFrame);
}

void InspectorDOMDebuggerAgent::didFireAnimationFrame(Inspector::InspectorDebuggerAgent* debuggerAgent)
{
    if (!debuggerAgent || !debuggerAgent->breakpointsActive())
        return;

    auto breakpoint = m_pauseOnAllAnimationFramesBreakpoint;
    if (!breakpoint)
        return;

    protect(debuggerAgent)->cancelPauseForSpecialBreakpoint(*breakpoint);
}

void InspectorDOMDebuggerAgent::willSendRequest(Inspector::InspectorDebuggerAgent* debuggerAgent, ResourceRequest& request)
{
    if (request.hiddenFromInspector())
        return;

    if (request.requester() == ResourceRequestRequester::XHR || request.requester() == ResourceRequestRequester::Fetch)
        return;

    breakOnURLIfNeeded(debuggerAgent, request.url().string());
}

void InspectorDOMDebuggerAgent::willSendRequestOfType(Inspector::InspectorDebuggerAgent* debuggerAgent, ResourceRequest& request)
{
    willSendRequest(debuggerAgent, request);
}

Inspector::Protocol::ErrorStringOr<void> InspectorDOMDebuggerAgent::setURLBreakpoint(const String& url, std::optional<bool>&& isRegex, RefPtr<JSON::Object>&& options)
{
    Inspector::Protocol::ErrorString errorString;

    auto breakpoint = InspectorDebuggerAgent::debuggerBreakpointFromPayload(errorString, WTF::move(options));
    if (!breakpoint)
        return makeUnexpected(errorString);

    if (url.isEmpty()) {
        if (m_pauseOnAllURLsBreakpoint)
            return makeUnexpected("Breakpoint for all URLs already exists"_s);
        m_pauseOnAllURLsBreakpoint = WTF::move(breakpoint);
        return { };
    }

    bool isRegexBreakpoint = isRegex && *isRegex;
    auto searchType = isRegexBreakpoint ? ContentSearchUtilities::SearchType::Regex : ContentSearchUtilities::SearchType::ContainsString;
    auto searcher = ContentSearchUtilities::createSearcherForString(url.impl(), searchType, ContentSearchUtilities::SearchCaseSensitive::No);
    if (!m_urlBreakpoints.appendIfNotContains(URLBreakpoint { url, isRegexBreakpoint, breakpoint.releaseNonNull(), WTF::move(searcher) }))
        return makeUnexpected("Breakpoint for given url and given isRegex already exists"_s);

    return { };
}

Inspector::Protocol::ErrorStringOr<void> InspectorDOMDebuggerAgent::removeURLBreakpoint(const String& url, std::optional<bool>&& isRegex)
{
    if (url.isEmpty()) {
        if (!m_pauseOnAllURLsBreakpoint)
            return makeUnexpected("Breakpoint for all URLs missing"_s);
        m_pauseOnAllURLsBreakpoint = nullptr;
        return { };
    }

    bool isRegexBreakpoint = isRegex && *isRegex;
    if (!m_urlBreakpoints.removeFirstMatching([&](auto& existing) { return existing.isRegex == isRegexBreakpoint && existing.url == url; }))
        return makeUnexpected("Missing breakpoint for given url and isRegex"_s);

    return { };
}

void InspectorDOMDebuggerAgent::breakOnURLIfNeeded(Inspector::InspectorDebuggerAgent* debuggerAgent, const String& url)
{
    if (!debuggerAgent || !debuggerAgent->breakpointsActive())
        return;

    // FIXME: <https://webkit.org/b/245053> Web Inspector: URL breakpoints should still be able to pause when script is disallowed
    if (!ScriptDisallowedScope::isScriptAllowedInMainThread())
        return;

    auto breakpointURL = emptyString();
    auto breakpoint = m_pauseOnAllURLsBreakpoint.copyRef();
    if (!breakpoint) {
        for (auto& urlBreakpoint : borrow(m_urlBreakpoints)) {
            if (ContentSearchUtilities::searcherMatchesText(urlBreakpoint.searcher, url.impl())) {
                breakpoint = urlBreakpoint.specialBreakpoint.copyRef();
                breakpointURL = urlBreakpoint.url;
                break;
            }
        }
    }
    if (!breakpoint)
        return;

    Ref<JSON::Object> eventData = JSON::Object::create();
    eventData->setString("breakpointURL"_s, breakpointURL.impl());
    eventData->setString("url"_s, url.impl());
    protect(debuggerAgent)->breakProgram(Inspector::DebuggerFrontendDispatcher::Reason::URL, WTF::move(eventData), WTF::move(breakpoint));
}

void InspectorDOMDebuggerAgent::willSendXMLHttpRequest(Inspector::InspectorDebuggerAgent* debuggerAgent, const String& url)
{
    breakOnURLIfNeeded(debuggerAgent, url);
}

void InspectorDOMDebuggerAgent::willFetch(Inspector::InspectorDebuggerAgent* debuggerAgent, const String& url)
{
    breakOnURLIfNeeded(debuggerAgent, url);
}

bool InspectorDOMDebuggerAgent::EventBreakpoint::matches(const String& eventName)
{
    if (eventName.isEmpty())
        return false;

    if (m_knownMatchingEventNames.contains(eventName))
        return true;

    if (!m_eventNameSearcher) {
        auto searchType = isRegex ? ContentSearchUtilities::SearchType::Regex : ContentSearchUtilities::SearchType::ExactString;
        auto searchCaseSensitive = caseSensitive ? ContentSearchUtilities::SearchCaseSensitive::Yes : ContentSearchUtilities::SearchCaseSensitive::No;
        m_eventNameSearcher = ContentSearchUtilities::createSearcherForString(this->eventName.impl(), searchType, searchCaseSensitive);
    }
    if (!ContentSearchUtilities::searcherMatchesText(*m_eventNameSearcher, eventName.impl()))
        return false;

    m_knownMatchingEventNames.add(eventName);
    return true;
}

} // namespace WebCore
