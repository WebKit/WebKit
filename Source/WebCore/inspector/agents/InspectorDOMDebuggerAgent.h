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

#pragma once

#include "InspectorWebAgentBase.h"
#include <JavaScriptCore/Breakpoint.h>
#include <JavaScriptCore/InspectorBackendDispatchers.h>
#include <JavaScriptCore/InspectorDebuggerAgent.h>
#include <wtf/CheckedRef.h>
#include <wtf/HashMap.h>
#include <wtf/HashSet.h>
#include <wtf/JSONValues.h>
#include <wtf/RefPtr.h>
#include <wtf/TZoneMalloc.h>
#include <wtf/Vector.h>
#include <wtf/text/WTFString.h>

namespace Inspector {
class InjectedScriptManager;
}

namespace WebCore {

class Event;
class LocalFrame;
class RegisteredEventListener;
class ResourceRequest;
class ScriptExecutionContext;

class InspectorDOMDebuggerAgent : public InspectorAgentBase, public Inspector::DOMDebuggerBackendDispatcherHandler, public Inspector::InspectorDebuggerAgent::Listener, public CanMakeCheckedPtr<InspectorDOMDebuggerAgent> {
    WTF_MAKE_NONCOPYABLE(InspectorDOMDebuggerAgent);
    WTF_MAKE_TZONE_ALLOCATED(InspectorDOMDebuggerAgent);
    WTF_OVERRIDE_DELETE_FOR_CHECKED_PTR(InspectorDOMDebuggerAgent);
public:
    OVERRIDE_ABSTRACT_CAN_MAKE_CHECKEDPTR(CanMakeCheckedPtr);

    ~InspectorDOMDebuggerAgent() override;

    // InspectorAgentBase
    void didCreateFrontendAndBackend() override;
    void willDestroyFrontendAndBackend(Inspector::DisconnectReason) override;
    void discardAgent() override;
    virtual bool enabled() const;

    // DOMDebuggerBackendDispatcherHandler
    Inspector::Protocol::ErrorStringOr<void> setURLBreakpoint(StringImpl* url, std::optional<bool>&& isRegex, RefPtr<JSON::Object>&& options) final;
    Inspector::Protocol::ErrorStringOr<void> removeURLBreakpoint(StringImpl* url, std::optional<bool>&& isRegex) final;
    Inspector::Protocol::ErrorStringOr<void> setEventBreakpoint(Inspector::Protocol::DOMDebugger::EventBreakpointType, StringImpl* eventName, std::optional<bool>&& caseSensitive, std::optional<bool>&& isRegex, RefPtr<JSON::Object>&& options) final;
    Inspector::Protocol::ErrorStringOr<void> removeEventBreakpoint(Inspector::Protocol::DOMDebugger::EventBreakpointType, StringImpl* eventName, std::optional<bool>&& caseSensitive, std::optional<bool>&& isRegex) final;

    // InspectorDebuggerAgent::Listener
    void debuggerWasEnabled() override;
    void debuggerWasDisabled() override;

    // InspectorInstrumentation
    virtual void mainFrameNavigated();
    void willSendXMLHttpRequest(Inspector::InspectorDebuggerAgent*, const String& url);
    void willFetch(Inspector::InspectorDebuggerAgent*, const String& url);
    void willHandleEvent(ScriptExecutionContext&, Event&, const RegisteredEventListener&);
    void didHandleEvent(ScriptExecutionContext&, Event&, const RegisteredEventListener&);
    void willFireTimer(Inspector::InspectorDebuggerAgent*, bool oneShot);
    void didFireTimer(Inspector::InspectorDebuggerAgent*, bool oneShot);
    void willFireAnimationFrame(Inspector::InspectorDebuggerAgent*);
    void didFireAnimationFrame(Inspector::InspectorDebuggerAgent*);
    void willSendRequest(Inspector::InspectorDebuggerAgent*, ResourceRequest&);
    void willSendRequestOfType(Inspector::InspectorDebuggerAgent*, ResourceRequest&);

protected:
    InspectorDOMDebuggerAgent(WebAgentContext&, Inspector::InspectorDebuggerAgent*);
    virtual void enable();
    virtual void disable();

    CheckedPtr<Inspector::InspectorDebuggerAgent> m_debuggerAgent;

    // The debugger agent whose JSC::Debugger is actually attached to the frame the hook is running in,
    // which under site isolation is not `m_debuggerAgent`. See PageDebugger::attachDebugger.
    Inspector::InspectorDebuggerAgent* pausingDebuggerAgent(ScriptExecutionContext&) const;
    Inspector::InspectorDebuggerAgent* pausingDebuggerAgentForFrame(RefPtr<LocalFrame>&&) const;

    // The manager `evaluateOnCallFrame` reads when paused; `$event` must be written here, not to this
    // agent's own manager.
    Inspector::InjectedScriptManager& injectedScriptManagerForContext(ScriptExecutionContext&) const;

private:
    void breakOnURLIfNeeded(Inspector::InspectorDebuggerAgent*, const String&);

    const Ref<Inspector::DOMDebuggerBackendDispatcher> m_backendDispatcher;
    const CheckedRef<Inspector::InjectedScriptManager> m_injectedScriptManager;

    struct EventBreakpoint {
        String eventName;
        bool caseSensitive { true };
        bool isRegex { false };

        // This is only used for the breakpoint configuration (i.e. it's irrelevant when comparing).
        RefPtr<JSC::Breakpoint> specialBreakpoint;

        inline bool operator==(const EventBreakpoint& other) const
        {
            return eventName == other.eventName
                && caseSensitive == other.caseSensitive
                && isRegex == other.isRegex;
        }

        bool matches(const String&);

    private:
        std::optional<Inspector::ContentSearchUtilities::Searcher> m_eventNameSearcher;

        // Avoid having to (re)match the searcher each time an event is dispatched.
        HashSet<String> m_knownMatchingEventNames;
    };
    Vector<EventBreakpoint> m_listenerBreakpoints;
    RefPtr<JSC::Breakpoint> m_pauseOnAllIntervalsBreakpoint;
    RefPtr<JSC::Breakpoint> m_pauseOnAllListenersBreakpoint;
    RefPtr<JSC::Breakpoint> m_pauseOnAllTimeoutsBreakpoint;
    RefPtr<JSC::Breakpoint> m_pauseOnAllAnimationFramesBreakpoint;

    // Breakpoints on individual listeners that willHandleEvent() scheduled, for the matching didHandleEvent() to cancel.
    HashMap<const RegisteredEventListener*, Ref<JSC::Breakpoint>> m_scheduledListenerBreakpoints;

    struct URLBreakpoint {
        String url;
        bool isRegex { false };

        // This is only used for the breakpoint configuration (i.e. it's irrelevant when comparing).
        Ref<JSC::Breakpoint> specialBreakpoint;

        // Cached so the searcher isn't recompiled for every request while the breakpoint exists.
        Inspector::ContentSearchUtilities::Searcher searcher;

        inline bool operator==(const URLBreakpoint& other) const
        {
            return url == other.url && isRegex == other.isRegex;
        }
    };
    Vector<URLBreakpoint> m_urlBreakpoints;
    RefPtr<JSC::Breakpoint> m_pauseOnAllURLsBreakpoint;
};

} // namespace WebCore
