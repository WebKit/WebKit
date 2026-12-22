/*
* Copyright (C) 2012 Google Inc. All rights reserved.
* Copyright (C) 2014 University of Washington.
* Copyright (C) 2015-2016 Apple Inc. All rights reserved.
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
#include <JavaScriptCore/Debugger.h>
#include <JavaScriptCore/DebuggerPrimitives.h>
#include <JavaScriptCore/InjectedScriptManager.h>
#include <JavaScriptCore/InspectorBackendDispatchers.h>
#include <JavaScriptCore/InspectorFrontendDispatchers.h>
#include <optional>
#include <wtf/CheckedPtr.h>
#include <wtf/HashMap.h>
#include <wtf/JSONValues.h>
#include <wtf/RunLoop.h>
#include <wtf/TZoneMalloc.h>
#include <wtf/Vector.h>
#include <wtf/WeakPtr.h>

namespace WebCore {

class Event;
class Page;
class PerformanceMeasure;
class WebDebuggerAgent;

#if PLATFORM(COCOA)
class RunLoopObserver;
#endif

enum class TimelineRecordType {
    EventDispatch,
    ScheduleStyleRecalculation,
    RecalculateStyles,
    InvalidateLayout,
    ScheduleLayout,
    Layout,
    Paint,
    Composite,
    RenderingFrame,

    TimerInstall,
    TimerRemove,
    TimerFire,

    EvaluateScript,

    TimeStamp,
    Time,
    TimeEnd,
    PerformanceMark,
    PerformanceMeasure,

    FunctionCall,
    ProbeSample,
    ConsoleProfile,

    RequestAnimationFrame,
    CancelAnimationFrame,
    FireAnimationFrame,
    
    ObserverCallback,

    FirstContentfulPaint,
    LargestContentfulPaint,

    Screenshot,
};

class InspectorTimelineAgent : public InspectorAgentBase, public Inspector::TimelineBackendDispatcherHandler, public JSC::Debugger::Observer, public CanMakeWeakPtr<InspectorTimelineAgent> {
    WTF_MAKE_NONCOPYABLE(InspectorTimelineAgent);
    WTF_MAKE_TZONE_ALLOCATED(InspectorTimelineAgent);
public:
    InspectorTimelineAgent(WebAgentContext&);
    ~InspectorTimelineAgent();

    // InspectorAgentBase
    void didCreateFrontendAndBackend();
    void willDestroyFrontendAndBackend(Inspector::DisconnectReason);

    // TimelineBackendDispatcherHandler
    Inspector::Protocol::ErrorStringOr<void> enable();
    Inspector::Protocol::ErrorStringOr<void> disable();
    Inspector::Protocol::ErrorStringOr<void> start(std::optional<int>&& maxCallStackDepth, const String& objectGroup);
    Inspector::Protocol::ErrorStringOr<void> stop();
    Inspector::Protocol::ErrorStringOr<void> setInstruments(Ref<JSON::Array>&&);

    // JSC::Debugger::Observer
    void breakpointActionProbe(JSC::JSGlobalObject*, JSC::BreakpointActionID, unsigned batchId, unsigned sampleId, JSC::JSValue result);

    // InspectorInstrumentation
    void didInstallTimer(int timerId, Seconds timeout, bool singleShot);
    void didRemoveTimer(int timerId);
    void willFireTimer(int timerId);
    void didFireTimer();
    void willCallFunction(const String& scriptName, int scriptLine, int scriptColumn);
    void didCallFunction();
    void willDispatchEvent(const Event&);
    void didDispatchEvent(bool defaultPrevented);
    void willEvaluateScript(const String& url, int lineNumber, int columnNumber);
    void didEvaluateScript();
    void didTimeStamp(const String& message);
    void didPerformanceMark(const String& label, std::optional<MonotonicTime>);
    void performanceMeasure(PerformanceMeasure&, MonotonicTime startTime, MonotonicTime endTime, JSC::JSGlobalObject&);
    void didRequestAnimationFrame(int callbackId);
    void didCancelAnimationFrame(int callbackId);
    void willFireAnimationFrame(int callbackId);
    void didFireAnimationFrame();
    void willFireObserverCallback(const String& callbackType);
    void didFireObserverCallback();
    void time(const String& label);
    void timeEnd(const String& label);
    void mainFrameNavigated();

    // Console
    void startFromConsole(const String& title);
    void stopFromConsole(const String& title);

    // Rendering frames. A rendering frame covers a turn of the whole process's run loop, so for each Page one agent
    // at a time, the owner, reports it. The Page's hooks reach the owner through renderingFrameOwner().
    static CheckedPtr<InspectorTimelineAgent> renderingFrameOwner(Page&);
    void willCompositeForRenderingFrame();
    void didCompositeForRenderingFrame();
    void didCompleteRenderingFrame();

protected:
    virtual bool enabled() const;
    virtual void internalEnable();
    virtual void internalDisable();

    virtual bool tracking() const;
    virtual void internalStart(std::optional<int>&& maxCallStackDepth);
    virtual void internalStop();

    virtual bool shouldToggleInstrument(Inspector::Protocol::Timeline::Instrument) const { return true; }
    void autoCaptureStarted() const;
    void startAutoCapture();

    // Rendering frames.
    // Whether this kind of agent observes the run loop to report rendering frames. Agents without a Page don't.
    virtual bool reportsRenderingFrames() const { return false; }
    // The Page whose rendering frames this agent may report, or null if it can't report any.
    virtual Page* renderingFramePage() const { return nullptr; }
    // Among the agents that track a Page, the one that opens the next rendering frame when none is open.
    virtual bool isPreferredRenderingFrameOwner() const { return false; }
    virtual bool isPausedForRenderingFrames();
    // An agent that keeps its open rendering frame on the record stack nests its records under it in the backend.
    // Otherwise the frame is sent without children, and the frontend groups the records of the frame's process.
    virtual bool keepsRenderingFrameOnRecordStack() const { return true; }
    // False once the inspected frame has left the Page's frame tree, so it can no longer report rendering frames.
    virtual bool isInFrameTree() const { return true; }
    // The agent that continues this agent's open rendering frame after this agent's frame left the Page's frame tree.
    virtual CheckedPtr<InspectorTimelineAgent> renderingFrameSuccessor(Page&) const { return nullptr; }
    virtual Inspector::Protocol::DOM::NodeId nodeIdForCompositeDocument() const { return 0; }

    bool hasOpenRenderingFrame() const;
    // Gives the open rendering frame to the given agent (which then owns it), or sends it now if there is none.
    void handOverRenderingFrame(InspectorTimelineAgent* successor);

    // The debugger agent whose breakpoints are turned off during a programmatic capture.
    virtual WebDebuggerAgent* debuggerAgentForProgrammaticCapture() const;

    const Vector<Inspector::Protocol::Timeline::Instrument>& instruments() const LIFETIME_BOUND { return m_instruments; }

    enum class InstrumentState { Start, Stop };
    void toggleInstruments(InstrumentState);

    double timestamp();

    struct TimelineRecordEntry {
        TimelineRecordEntry(Ref<JSON::Object>&& record, Ref<JSON::Object>&& data, RefPtr<JSON::Array>&& children, TimelineRecordType type)
            : record(WTF::move(record))
            , data(WTF::move(data))
            , children(WTF::move(children))
            , type(type)
        {
        }

        Ref<JSON::Object> record;
        Ref<JSON::Object> data;
        RefPtr<JSON::Array> children;
        TimelineRecordType type;
    };
    NODELETE TimelineRecordEntry* lastRecordEntry();

    void appendRecord(Ref<JSON::Object>&& data, TimelineRecordType, bool captureCallStack, std::optional<double> startTime = std::nullopt);
    void pushCurrentRecord(Ref<JSON::Object>&&, TimelineRecordType, bool captureCallStack, std::optional<double> startTime = std::nullopt);
    void didCompleteCurrentRecord(TimelineRecordType);

private:
    void startRenderingFrames();
    void stopRenderingFrames();
    bool tryOpenRenderingFrame(Ref<JSON::Object>&& data);
    bool handOverRenderingFrameIfOutOfFrameTree();
    void closeRenderingFrame();
    void claimRenderingFrameOwnership(Page&);
    void releaseRenderingFrameOwnership();
#if USE(GLIB_EVENT_LOOP)
    void willDispatchForRenderingFrame(const String& name);
    void didDispatchForRenderingFrame();
#endif

    void startProgrammaticCapture();
    void stopProgrammaticCapture();
    void restoreBreakpointsAfterProgrammaticCapture();

    bool shouldStartHeapInstrument() const;

    void toggleScriptProfilerInstrument(InstrumentState);
    void toggleHeapInstrument(InstrumentState);
    void toggleCPUInstrument(InstrumentState);
    void toggleMemoryInstrument(InstrumentState);
    void toggleTimelineInstrument(InstrumentState);
    void toggleAnimationInstrument(InstrumentState);
    void disableBreakpoints();
    void enableBreakpoints();

    std::optional<double> timestampFromMonotonicTime(MonotonicTime);

    void sendEvent(Ref<JSON::Object>&&);
    void pushCurrentRecord(const TimelineRecordEntry& record) { m_recordStack.append(record); }

    TimelineRecordEntry createRecordEntry(Ref<JSON::Object>&& data, TimelineRecordType, bool captureCallStack, std::optional<double> startTime = std::nullopt);

    void didCompleteRecordEntry(const TimelineRecordEntry&);

    NODELETE bool shouldNestUnder(TimelineRecordType type, TimelineRecordType previousType) const;

    void addRecordToTimeline(Ref<JSON::Object>&&, TimelineRecordType);

    const UniqueRef<Inspector::TimelineFrontendDispatcher> m_frontendDispatcher;
    const Ref<Inspector::TimelineBackendDispatcher> m_backendDispatcher;
    const CheckedRef<Inspector::InjectedScriptManager> m_injectedScriptManager;

    Vector<TimelineRecordEntry> m_recordStack;
    Vector<TimelineRecordEntry> m_pendingConsoleProfileRecords;

    int m_maxCallStackDepth { 5 };

    bool m_trackingFromFrontend { false };
    bool m_programmaticCaptureRestoreBreakpointActiveValue { false };
    bool m_isStartingProgrammaticCapture { false };

#if PLATFORM(COCOA)
    std::unique_ptr<RunLoopObserver> m_frameStartObserver;
#elif USE(GLIB_EVENT_LOOP)
    RefPtr<RunLoop::EventObserver> m_runLoopObserver;
    // How many nested run loop dispatches the open rendering frame spans. It closes when the outermost one ends.
    unsigned m_renderingFrameDispatchDepth { 0 };
#endif
    // Whether a rendering frame is open, for agents that keep it on the record stack.
    bool m_hasRenderingFrameOnRecordStack { false };
    // The open rendering frame, for agents that don't keep it on the record stack.
    std::optional<TimelineRecordEntry> m_openRenderingFrame;
    WeakPtr<Page> m_renderingFramePage;
    bool m_startedComposite { false };

    enum class AutoCapturePhase : uint8_t { None, BeforeLoad, FirstNavigation, AfterFirstNavigation };
    AutoCapturePhase m_autoCapturePhase { AutoCapturePhase::None };

    Vector<Inspector::Protocol::Timeline::Instrument> m_instruments;

    String m_userTimingObjectGroup;
};

} // namespace WebCore
