/*
* Copyright (C) 2013 Google Inc. All rights reserved.
* Copyright (C) 2014 University of Washington.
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
#include "InspectorTimelineAgent.h"

#include "Event.h"
#include "InspectorAnimationAgent.h"
#include "InspectorCPUProfilerAgent.h"
#include "InspectorMemoryAgent.h"
#include "InstrumentingAgents.h"
#include "JSExecState.h"
#include "Page.h"
#include "PerformanceMeasure.h"
#include "TimelineRecordFactory.h"
#include "WebConsoleAgent.h"
#include "WebDebuggerAgent.h"
#include "WebHeapAgent.h"
#include <JavaScriptCore/Breakpoint.h>
#include <JavaScriptCore/ConsoleMessage.h>
#include <JavaScriptCore/Debugger.h>
#include <JavaScriptCore/InjectedScript.h>
#include <JavaScriptCore/InjectedScriptManager.h>
#include <JavaScriptCore/InspectorScriptProfilerAgent.h>
#include <JavaScriptCore/JSCInlines.h>
#include <JavaScriptCore/ScriptArguments.h>
#include <utility>
#include <wtf/MainThread.h>
#include <wtf/NeverDestroyed.h>
#include <wtf/SetForScope.h>
#include <wtf/Stopwatch.h>
#include <wtf/TZoneMallocInlines.h>
#include <wtf/WeakHashMap.h>
#include <wtf/text/MakeString.h>

#if PLATFORM(IOS_FAMILY)
#include "WebCoreThreadInternal.h"
#include <wtf/cocoa/RuntimeApplicationChecksCocoa.h>
#endif

#if PLATFORM(COCOA)
#include "RunLoopObserver.h"
#endif

namespace WebCore {

using namespace Inspector;

WTF_MAKE_TZONE_ALLOCATED_IMPL(InspectorTimelineAgent);

#if PLATFORM(COCOA)
static CFRunLoopRef currentRunLoop()
{
#if PLATFORM(IOS_FAMILY)
    // A race condition during WebView deallocation can lead to a crash if the layer sync run loop
    // observer is added to the main run loop <rdar://problem/9798550>. However, for responsiveness,
    // we still allow this, see <rdar://problem/7403328>. Since the race condition and subsequent
    // crash are especially troublesome for Apple Books, we never allow the observer to be added to the
    // main run loop in Apple Books.
    if (WTF::CocoaApplication::isAppleBooks())
        return WebThreadRunLoop();
#endif
    return CFRunLoopGetCurrent();
}
#endif

// The agent that owns the open rendering frame of each Page.
static WeakHashMap<Page, WeakPtr<InspectorTimelineAgent>>& renderingFrameOwners()
{
    ASSERT(isMainThread());
    static NeverDestroyed<WeakHashMap<Page, WeakPtr<InspectorTimelineAgent>>> owners;
    return owners;
}

InspectorTimelineAgent::InspectorTimelineAgent(WebAgentContext& context)
    : InspectorAgentBase("Timeline"_s, context)
    , m_frontendDispatcher(makeUniqueRef<Inspector::TimelineFrontendDispatcher>(context.frontendRouter))
    , m_backendDispatcher(Inspector::TimelineBackendDispatcher::create(protect(context.backendDispatcher), this))
    , m_injectedScriptManager(context.injectedScriptManager)
{
}

InspectorTimelineAgent::~InspectorTimelineAgent() = default;

void InspectorTimelineAgent::didCreateFrontendAndBackend()
{
}

void InspectorTimelineAgent::willDestroyFrontendAndBackend(Inspector::DisconnectReason)
{
    std::ignore = disable();
}

Inspector::Protocol::ErrorStringOr<void> InspectorTimelineAgent::enable()
{
    if (enabled())
        return makeUnexpected("Timeline domain already enabled"_s);

    internalEnable();

    return { };
}

Inspector::Protocol::ErrorStringOr<void> InspectorTimelineAgent::disable()
{
    if (!enabled())
        return makeUnexpected("Timeline domain already disabled"_s);

    internalDisable();

    return { };
}

Inspector::Protocol::ErrorStringOr<void> InspectorTimelineAgent::start(std::optional<int>&& maxCallStackDepth, const String& objectGroup)
{
    m_trackingFromFrontend = true;

    m_userTimingObjectGroup = objectGroup;

    if (!tracking())
        internalStart(WTF::move(maxCallStackDepth));

    return { };
}

Inspector::Protocol::ErrorStringOr<void> InspectorTimelineAgent::stop()
{
    ASSERT(tracking() || m_pendingConsoleProfileRecords.isEmpty());

    if (tracking()) {
        // End open console profiles with the capture, so that their `console.profileEnd()` does not stop a capture
        // that is not running, and the next `console.profile()` starts a new one.
        for (auto& record : m_pendingConsoleProfileRecords)
            didCompleteRecordEntry(record);

        internalStop();
    }

    // A programmatic capture can end here instead of in `stopProgrammaticCapture()`, either because its console
    // profiles were ended above, or because a later `Timeline.start` kept `console.profileEnd()` from stopping it.
    restoreBreakpointsAfterProgrammaticCapture();

    m_pendingConsoleProfileRecords.clear();
    m_trackingFromFrontend = false;

    return { };
}

Inspector::Protocol::ErrorStringOr<void> InspectorTimelineAgent::setInstruments(Ref<JSON::Array>&& instrumentsMoveIn)
{
    const Ref instruments = WTF::move(instrumentsMoveIn);
    Vector<Inspector::Protocol::Timeline::Instrument> newInstruments;
    newInstruments.reserveCapacity(instruments->length());

    for (const auto& instrumentValue : instruments.get()) {
        String instrumentString = instrumentValue->asString();
        if (!instrumentString)
            return makeUnexpected("Unexpected non-string value in given instruments"_s);

        auto instrument = Inspector::Protocol::Helpers::parseEnumValueFromString<Inspector::Protocol::Timeline::Instrument>(instrumentString);
        if (!instrument)
            return makeUnexpected(makeString("Unknown instrument: "_s, instrumentString));

        newInstruments.append(*instrument);
    }

    m_instruments.swap(newInstruments);

    return { };
}

bool InspectorTimelineAgent::enabled() const
{
    return Ref { m_instrumentingAgents.get() }->enabledTimelineAgent() == this;
}

void InspectorTimelineAgent::internalEnable()
{
    ASSERT(!enabled());

    Ref { m_instrumentingAgents.get() }->setEnabledTimelineAgent(this);
}

void InspectorTimelineAgent::internalDisable()
{
    Ref { m_instrumentingAgents.get() }->setEnabledTimelineAgent(nullptr);

    std::ignore = stop();

    m_instruments.clear();
}

bool InspectorTimelineAgent::tracking() const
{
    return Ref { m_instrumentingAgents.get() }->trackingTimelineAgent() == this;
}

void InspectorTimelineAgent::internalStart(std::optional<int>&& maxCallStackDepth)
{
    ASSERT(!tracking());

    if (maxCallStackDepth && *maxCallStackDepth > 0)
        m_maxCallStackDepth = *maxCallStackDepth;
    else
        m_maxCallStackDepth = 5;

    Ref { m_instrumentingAgents.get() }->setTrackingTimelineAgent(this);

    protect(environment())->debugger()->addObserver(*this);

    m_frontendDispatcher->recordingStarted(timestamp());

    // After the Timeline slot is set, since opening a rendering frame requires tracking().
    startRenderingFrames();
}

void InspectorTimelineAgent::internalStop()
{
    Ref { m_instrumentingAgents.get() }->setTrackingTimelineAgent(nullptr);

    m_autoCapturePhase = AutoCapturePhase::None;

    protect(environment())->debugger()->removeObserver(*this, true);

    // Complete all pending records to prevent discarding events that are currently in progress.
    while (!m_recordStack.isEmpty())
        didCompleteCurrentRecord(m_recordStack.last().type);

    m_recordStack.clear();
    m_userTimingObjectGroup = { };

    stopRenderingFrames();

    m_frontendDispatcher->recordingStopped(timestamp());
}

void InspectorTimelineAgent::autoCaptureStarted() const
{
    m_frontendDispatcher->autoCaptureStarted();
}

void InspectorTimelineAgent::startAutoCapture()
{
    m_autoCapturePhase = AutoCapturePhase::BeforeLoad;
    toggleInstruments(InstrumentState::Start);
}

void InspectorTimelineAgent::mainFrameNavigated()
{
    if (m_autoCapturePhase == AutoCapturePhase::BeforeLoad) {
        m_autoCapturePhase = AutoCapturePhase::FirstNavigation;
        toggleInstruments(InstrumentState::Start);
        m_autoCapturePhase = AutoCapturePhase::AfterFirstNavigation;
    }
}

double InspectorTimelineAgent::timestamp()
{
    return protect(protect(environment())->executionStopwatch())->elapsedTime().seconds();
}

std::optional<double> InspectorTimelineAgent::timestampFromMonotonicTime(MonotonicTime time)
{
    auto stopwatchTime = protect(protect(environment())->executionStopwatch())->fromMonotonicTime(time);
    if (!stopwatchTime)
        return std::nullopt;
    return stopwatchTime->seconds();
}

void InspectorTimelineAgent::startFromConsole(const String& title)
{
    // Allow duplicate unnamed profiles. Disallow duplicate named profiles.
    if (!title.isEmpty()) {
        for (const TimelineRecordEntry& record : m_pendingConsoleProfileRecords) {
            String recordTitle = protect(record.data)->getString("title"_s);
            if (recordTitle == title) {
                if (CheckedPtr consoleAgent = Ref { m_instrumentingAgents.get() } -> webConsoleAgent()) {
                    // FIXME: Send an enum to the frontend for localization?
                    String warning = title.isEmpty() ? "Unnamed Profile already exists"_s : makeString("Profile \""_s, ScriptArguments::truncateStringForConsoleMessage(title.impl()), "\" already exists"_s);
                    consoleAgent->addMessageToConsole(makeUnique<ConsoleMessage>(MessageSource::ConsoleAPI, MessageType::Profile, MessageLevel::Warning, warning.releaseImpl()));
                }
                return;
            }
        }
    }

    if (!tracking() && m_pendingConsoleProfileRecords.isEmpty())
        startProgrammaticCapture();

    m_pendingConsoleProfileRecords.append(createRecordEntry(TimelineRecordFactory::createConsoleProfileData(title), TimelineRecordType::ConsoleProfile, true));
}

void InspectorTimelineAgent::stopFromConsole(const String& title)
{
    // Stop profiles in reverse order. If the title is empty, then stop the last profile.
    // Otherwise, match the title of the profile to stop.
    for (int i = m_pendingConsoleProfileRecords.size() - 1; i >= 0; --i) {
        const TimelineRecordEntry& record = m_pendingConsoleProfileRecords[i];

        String recordTitle = protect(record.data)->getString("title"_s);
        if (title.isEmpty() || recordTitle == title) {
            didCompleteRecordEntry(record);
            m_pendingConsoleProfileRecords.removeAt(i);

            if (!m_trackingFromFrontend && m_pendingConsoleProfileRecords.isEmpty())
                stopProgrammaticCapture();

            return;
        }
    }

    if (CheckedPtr consoleAgent = Ref { m_instrumentingAgents.get() }->webConsoleAgent()) {
        // FIXME: Send an enum to the frontend for localization?
        String warning = title.isEmpty() ? "No profiles exist"_s : makeString("Profile \""_s, ScriptArguments::truncateStringForConsoleMessage(title.impl()), "\" does not exist"_s);
        consoleAgent->addMessageToConsole(makeUnique<ConsoleMessage>(MessageSource::ConsoleAPI, MessageType::ProfileEnd, MessageLevel::Warning, warning.releaseImpl()));
    }
}

void InspectorTimelineAgent::willCallFunction(const String& scriptName, int scriptLine, int scriptColumn)
{
    pushCurrentRecord(TimelineRecordFactory::createFunctionCallData(scriptName, scriptLine, scriptColumn), TimelineRecordType::FunctionCall, true);
}

void InspectorTimelineAgent::didCallFunction()
{
    didCompleteCurrentRecord(TimelineRecordType::FunctionCall);
}

void InspectorTimelineAgent::willDispatchEvent(const Event& event)
{
    pushCurrentRecord(TimelineRecordFactory::createEventDispatchData(event), TimelineRecordType::EventDispatch, false);
}

void InspectorTimelineAgent::didDispatchEvent(bool defaultPrevented)
{
    if (m_recordStack.isEmpty())
        return;

    auto& entry = m_recordStack.last();
    ASSERT(entry.type == TimelineRecordType::EventDispatch);
    protect(entry.data)->setBoolean("defaultPrevented"_s, defaultPrevented);

    didCompleteCurrentRecord(TimelineRecordType::EventDispatch);
}

void InspectorTimelineAgent::didInstallTimer(int timerId, Seconds timeout, bool singleShot)
{
    appendRecord(TimelineRecordFactory::createTimerInstallData(timerId, timeout, singleShot), TimelineRecordType::TimerInstall, true);
}

void InspectorTimelineAgent::didRemoveTimer(int timerId)
{
    appendRecord(TimelineRecordFactory::createGenericTimerData(timerId), TimelineRecordType::TimerRemove, true);
}

void InspectorTimelineAgent::willFireTimer(int timerId)
{
    pushCurrentRecord(TimelineRecordFactory::createGenericTimerData(timerId), TimelineRecordType::TimerFire, false);
}

void InspectorTimelineAgent::didFireTimer()
{
    didCompleteCurrentRecord(TimelineRecordType::TimerFire);
}

void InspectorTimelineAgent::willEvaluateScript(const String& url, int lineNumber, int columnNumber)
{
    pushCurrentRecord(TimelineRecordFactory::createEvaluateScriptData(url, lineNumber, columnNumber), TimelineRecordType::EvaluateScript, true);
}

void InspectorTimelineAgent::didEvaluateScript()
{
    didCompleteCurrentRecord(TimelineRecordType::EvaluateScript);
}

void InspectorTimelineAgent::didTimeStamp(const String& message)
{
    appendRecord(TimelineRecordFactory::createTimeStampData(message), TimelineRecordType::TimeStamp, true);
}

void InspectorTimelineAgent::time(const String& label)
{
    appendRecord(TimelineRecordFactory::createTimeStampData(label), TimelineRecordType::Time, true);
}

void InspectorTimelineAgent::timeEnd(const String& label)
{
    appendRecord(TimelineRecordFactory::createTimeStampData(label), TimelineRecordType::TimeEnd, true);
}

void InspectorTimelineAgent::didPerformanceMark(const String& label, std::optional<MonotonicTime> timeInMonotonicTime)
{
    std::optional<double> timestamp;
    if (timeInMonotonicTime) {
        timestamp = timestampFromMonotonicTime(*timeInMonotonicTime);
        if (!timestamp)
            return; // Stopwatch wasn't running at the time of timeInMonotonicTime.
    }
    appendRecord(TimelineRecordFactory::createTimeStampData(label), TimelineRecordType::PerformanceMark, true, timestamp);
}

void InspectorTimelineAgent::performanceMeasure(PerformanceMeasure& entry, MonotonicTime startTime, MonotonicTime endTime, JSC::JSGlobalObject& globalObject)
{
    if (endTime < startTime)
        std::swap(startTime, endTime);

    auto endTimestamp = timestampFromMonotonicTime(endTime);
    if (!endTimestamp)
        return;

    double startTimestamp = timestampFromMonotonicTime(startTime).value_or(0.0);

    auto data = TimelineRecordFactory::createTimeRangeData(entry.name(), startTimestamp, *endTimestamp);

    auto detail = entry.detail(globalObject);
    if (!detail.isUndefinedOrNull()) {
        auto injectedScript = m_injectedScriptManager->injectedScriptFor(&globalObject);
        ASSERT(!injectedScript.hasNoValue());
        if (!injectedScript.hasNoValue()) {
            // Backend-initiated captures have no frontend-owned object group.
            if (m_userTimingObjectGroup.isEmpty() && detail.isObject()) {
                if (auto preview = injectedScript.previewValue(detail)) {
                    auto payload = JSON::Object::create();
                    payload->setString("type"_s, "object"_s);
                    payload->setValue("preview"_s, preview.releaseNonNull());
                    data->setValue("detail"_s, WTF::move(payload));
                }
            } else if (auto wrappedDetail = injectedScript.wrapObject(detail, m_userTimingObjectGroup.impl(), true))
                data->setValue("detail"_s, wrappedDetail.releaseNonNull());
        }
    }

    appendRecord(WTF::move(data), TimelineRecordType::PerformanceMeasure, true, startTimestamp);
}

CheckedPtr<InspectorTimelineAgent> InspectorTimelineAgent::renderingFrameOwner(Page& page)
{
    CheckedPtr owner = renderingFrameOwners().get(page);
    if (!owner || !owner->hasOpenRenderingFrame())
        return nullptr;

    if (owner->handOverRenderingFrameIfOutOfFrameTree()) {
        owner = renderingFrameOwners().get(page);
        if (!owner || !owner->hasOpenRenderingFrame())
            return nullptr;
    }

    return owner;
}

// Some ways out of the frame tree don't fire the detach hook (a removal by a parent in another process, or a subframe
// swapped for a RemoteFrame), and the UI process drops the messages of the destroyed frame target. So an owner found
// outside of the tree, by an owner lookup or when it stops, gives its frame to the next preferred agent.
bool InspectorTimelineAgent::handOverRenderingFrameIfOutOfFrameTree()
{
    if (!m_openRenderingFrame || isInFrameTree())
        return false;

    RefPtr page = m_renderingFramePage;
    CheckedPtr successor = page ? renderingFrameSuccessor(*page) : nullptr;
    handOverRenderingFrame(successor.get());
    return true;
}

bool InspectorTimelineAgent::isPausedForRenderingFrames()
{
    return protect(environment())->debugger()->isPaused();
}

bool InspectorTimelineAgent::hasOpenRenderingFrame() const
{
    if (keepsRenderingFrameOnRecordStack())
        return m_hasRenderingFrameOnRecordStack;
    return m_openRenderingFrame.has_value();
}

void InspectorTimelineAgent::claimRenderingFrameOwnership(Page& page)
{
    renderingFrameOwners().set(page, WeakPtr { *this });
    m_renderingFramePage = page;
}

void InspectorTimelineAgent::releaseRenderingFrameOwnership()
{
    m_startedComposite = false;

    // Use the Page that was claimed, since the inspected frame may have no Page anymore.
    RefPtr page = std::exchange(m_renderingFramePage, nullptr);
    if (!page)
        return;

    auto& owners = renderingFrameOwners();
    if (owners.get(*page) == this)
        owners.remove(*page);
}

void InspectorTimelineAgent::startRenderingFrames()
{
    ASSERT(tracking());

    // Worker agents have no Page, and their thread's run loop may not even run.
    if (!reportsRenderingFrames())
        return;

    // FIXME: Abstract away platform-specific code once https://bugs.webkit.org/show_bug.cgi?id=142748 is fixed.

#if PLATFORM(COCOA)
    m_frameStartObserver = makeUnique<RunLoopObserver>(RunLoopObserver::WellKnownOrder::InspectorFrameBegin, [weakThis = WeakPtr { *this }] {
        if (CheckedPtr checkedThis = weakThis)
            checkedThis->tryOpenRenderingFrame(JSON::Object::create());
    });
    m_frameStartObserver->schedule(protect(currentRunLoop()), { RunLoopObserver::Activity::Entry, RunLoopObserver::Activity::AfterWaiting });

    // Open a rendering frame for the current turn of the run loop, but not while paused, where the resumed script
    // would complete it, nor on the record stack under the script that called console.profile().
    if (!m_isStartingProgrammaticCapture || !keepsRenderingFrameOnRecordStack())
        tryOpenRenderingFrame(JSON::Object::create());
#elif USE(GLIB_EVENT_LOOP)
    m_runLoopObserver = RunLoop::EventObserver::create([weakThis = WeakPtr { *this }](RunLoop::Event event, const String& name) {
        CheckedPtr checkedThis = weakThis;
        if (!checkedThis)
            return;

        switch (event) {
        case RunLoop::Event::WillDispatch:
            checkedThis->willDispatchForRenderingFrame(name);
            break;
        case RunLoop::Event::DidDispatch:
            checkedThis->didDispatchForRenderingFrame();
            break;
        }
    });
    RunLoop::currentSingleton().observeEvent(*m_runLoopObserver);
#endif
}

void InspectorTimelineAgent::stopRenderingFrames()
{
    // Called after the record stack is flushed, so that the flushed records arrive before their frame, and before
    // recordingStopped, after which the frontend drops events.
    if (!handOverRenderingFrameIfOutOfFrameTree()) {
        if (auto entry = std::exchange(m_openRenderingFrame, std::nullopt))
            didCompleteRecordEntry(*entry);
    }

    releaseRenderingFrameOwnership();
    m_hasRenderingFrameOnRecordStack = false;

#if PLATFORM(COCOA)
    m_frameStartObserver = nullptr;
#elif USE(GLIB_EVENT_LOOP)
    m_runLoopObserver = nullptr;
    m_renderingFrameDispatchDepth = 0;
#endif
}

bool InspectorTimelineAgent::tryOpenRenderingFrame(Ref<JSON::Object>&& data)
{
    if (!tracking() || hasOpenRenderingFrame() || isPausedForRenderingFrames())
        return false;

    RefPtr page = renderingFramePage();
    if (!page || !isPreferredRenderingFrameOwner())
        return false;

    // An owner outside of the frame tree hands its frame over during this lookup, possibly to this agent.
    if (renderingFrameOwner(*page))
        return false;

    if (keepsRenderingFrameOnRecordStack()) {
        pushCurrentRecord(WTF::move(data), TimelineRecordType::RenderingFrame, false);
        m_hasRenderingFrameOnRecordStack = true;
    } else
        m_openRenderingFrame = createRecordEntry(WTF::move(data), TimelineRecordType::RenderingFrame, false);

    claimRenderingFrameOwnership(*page);
    return true;
}

void InspectorTimelineAgent::closeRenderingFrame()
{
    ASSERT(hasOpenRenderingFrame());

    if (m_startedComposite) {
        didCompositeForRenderingFrame();

        // A record above the Composite is still open, and the frame can't end before its Composite.
        if (m_startedComposite)
            return;
    }

    if (!keepsRenderingFrameOnRecordStack()) {
        auto entry = std::exchange(m_openRenderingFrame, std::nullopt);
        releaseRenderingFrameOwnership();
        didCompleteRecordEntry(*entry);
        return;
    }

    bool frameIsOnRecordStack = m_recordStack.containsIf([](auto& entry) {
        return entry.type == TimelineRecordType::RenderingFrame;
    });

    // A record above the frame would end up outside of it, and a new frame would overlap it, so try again later.
    if (frameIsOnRecordStack && lastRecordEntry()->type != TimelineRecordType::RenderingFrame)
        return;

    if (frameIsOnRecordStack)
        didCompleteCurrentRecord(TimelineRecordType::RenderingFrame);

    m_hasRenderingFrameOnRecordStack = false;
    releaseRenderingFrameOwnership();
}

void InspectorTimelineAgent::handOverRenderingFrame(InspectorTimelineAgent* successor)
{
    ASSERT(!keepsRenderingFrameOnRecordStack());
    if (!m_openRenderingFrame)
        return;

    // A Composite is on this agent's record stack, so it can't move with the frame.
    if (m_startedComposite)
        didCompositeForRenderingFrame();

    RefPtr page = m_renderingFramePage;
    auto entry = std::exchange(m_openRenderingFrame, std::nullopt);
#if USE(GLIB_EVENT_LOOP)
    auto dispatchDepth = std::exchange(m_renderingFrameDispatchDepth, 0);
#endif
    releaseRenderingFrameOwnership();

    if (successor && page) {
        ASSERT(!successor->keepsRenderingFrameOnRecordStack());
        ASSERT(!successor->hasOpenRenderingFrame());
        successor->m_openRenderingFrame = WTF::move(entry);
#if USE(GLIB_EVENT_LOOP)
        successor->m_renderingFrameDispatchDepth = dispatchDepth;
#endif
        successor->claimRenderingFrameOwnership(*page);
        return;
    }

    didCompleteRecordEntry(*entry);
}

void InspectorTimelineAgent::willCompositeForRenderingFrame()
{
    if (m_startedComposite)
        return;

#if PLATFORM(COCOA) || USE(GLIB_EVENT_LOOP)
    if (!hasOpenRenderingFrame())
        return;
#endif

    pushCurrentRecord(JSON::Object::create(), TimelineRecordType::Composite, true);
    m_startedComposite = true;
}

void InspectorTimelineAgent::didCompositeForRenderingFrame()
{
    if (!m_startedComposite)
        return;

    auto isComposite = [](const TimelineRecordEntry* entry) {
        return entry && entry->type == TimelineRecordType::Composite;
    };

    if (!isComposite(lastRecordEntry())) {
        // A record above the Composite is still open. Keep the Composite started, so that a later call completes it.
        m_startedComposite = m_recordStack.containsIf([](auto& entry) {
            return entry.type == TimelineRecordType::Composite;
        });
        return;
    }

    // Get the node ID before taking a pointer into the record stack: it calls into the DOM agent.
    auto nodeId = nodeIdForCompositeDocument();

    auto* entry = lastRecordEntry();
    if (!isComposite(entry))
        return;

    m_startedComposite = false;

    if (nodeId)
        TimelineRecordFactory::appendNodeId(protect(entry->data).get(), nodeId);

    didCompleteCurrentRecord(TimelineRecordType::Composite);
}

void InspectorTimelineAgent::didCompleteRenderingFrame()
{
#if PLATFORM(COCOA)
    // An agent that has no open frame must change nothing, or it would never open a frame again.
    if (!hasOpenRenderingFrame() || isPausedForRenderingFrames())
        return;

    closeRenderingFrame();
#endif
}

#if USE(GLIB_EVENT_LOOP)
void InspectorTimelineAgent::willDispatchForRenderingFrame(const String& name)
{
    if (!tracking() || isPausedForRenderingFrames())
        return;

    // A nested dispatch belongs to the frame of the outermost one.
    if (hasOpenRenderingFrame()) {
        ++m_renderingFrameDispatchDepth;
        return;
    }

    tryOpenRenderingFrame(TimelineRecordFactory::createRenderingFrameData(name));

    // Also for a frame taken over from an owner outside of the frame tree, whose depth may already count this dispatch.
    if (hasOpenRenderingFrame())
        m_renderingFrameDispatchDepth = 1;
}

void InspectorTimelineAgent::didDispatchForRenderingFrame()
{
    if (!tracking() || isPausedForRenderingFrames())
        return;

    if (!m_renderingFrameDispatchDepth || --m_renderingFrameDispatchDepth)
        return;

    if (hasOpenRenderingFrame())
        closeRenderingFrame();
}
#endif

void InspectorTimelineAgent::startProgrammaticCapture()
{
    ASSERT(!tracking());

    // Disable breakpoints during programmatic capture.
    if (CheckedPtr webDebuggerAgent = debuggerAgentForProgrammaticCapture()) {
        m_programmaticCaptureRestoreBreakpointActiveValue = webDebuggerAgent->breakpointsActive();
        if (m_programmaticCaptureRestoreBreakpointActiveValue)
            std::ignore = webDebuggerAgent->setBreakpointsActive(false);
    } else
        m_programmaticCaptureRestoreBreakpointActiveValue = false;

    SetForScope isStartingProgrammaticCapture(m_isStartingProgrammaticCapture, true);

    toggleScriptProfilerInstrument(InstrumentState::Start); // Ensure JavaScript samping data.
    toggleTimelineInstrument(InstrumentState::Start); // Ensure Console Profile event records.
    toggleInstruments(InstrumentState::Start); // Any other instruments the frontend wants us to record.
}

void InspectorTimelineAgent::stopProgrammaticCapture()
{
    ASSERT(tracking());
    ASSERT(!m_trackingFromFrontend);

    toggleInstruments(InstrumentState::Stop);
    toggleTimelineInstrument(InstrumentState::Stop);
    toggleScriptProfilerInstrument(InstrumentState::Stop);

    restoreBreakpointsAfterProgrammaticCapture();
}

void InspectorTimelineAgent::restoreBreakpointsAfterProgrammaticCapture()
{
    // Clearing the value keeps a later stop from turning on breakpoints that the user has turned off since.
    if (!std::exchange(m_programmaticCaptureRestoreBreakpointActiveValue, false))
        return;

    if (CheckedPtr webDebuggerAgent = debuggerAgentForProgrammaticCapture())
        std::ignore = webDebuggerAgent->setBreakpointsActive(true);
}

WebDebuggerAgent* InspectorTimelineAgent::debuggerAgentForProgrammaticCapture() const
{
    return protect(m_instrumentingAgents)->enabledWebDebuggerAgent();
}

bool InspectorTimelineAgent::shouldStartHeapInstrument() const
{
    return m_autoCapturePhase != AutoCapturePhase::BeforeLoad && m_autoCapturePhase != AutoCapturePhase::AfterFirstNavigation;
}

void InspectorTimelineAgent::toggleInstruments(InstrumentState state)
{
    for (auto instrumentType : m_instruments) {
        switch (instrumentType) {
        case Inspector::Protocol::Timeline::Instrument::ScriptProfiler: {
            toggleScriptProfilerInstrument(state);
            break;
        }
        case Inspector::Protocol::Timeline::Instrument::Heap: {
            toggleHeapInstrument(state);
            break;
        }
        case Inspector::Protocol::Timeline::Instrument::CPU: {
            toggleCPUInstrument(state);
            break;
        }
        case Inspector::Protocol::Timeline::Instrument::Memory: {
            toggleMemoryInstrument(state);
            break;
        }
        case Inspector::Protocol::Timeline::Instrument::Timeline:
            toggleTimelineInstrument(state);
            break;
        case Inspector::Protocol::Timeline::Instrument::Animation:
            toggleAnimationInstrument(state);
            break;
        case Inspector::Protocol::Timeline::Instrument::Screenshot: {
            break;
        }
        }
    }
}

void InspectorTimelineAgent::toggleScriptProfilerInstrument(InstrumentState state)
{
    if (!shouldToggleInstrument(Inspector::Protocol::Timeline::Instrument::ScriptProfiler))
        return;

    if (CheckedPtr scriptProfilerAgent = Ref { m_instrumentingAgents.get() }->persistentScriptProfilerAgent()) {
        if (state == InstrumentState::Start)
            std::ignore = scriptProfilerAgent->startTracking(true);
        else
            std::ignore = scriptProfilerAgent->stopTracking();
    }
}

void InspectorTimelineAgent::toggleHeapInstrument(InstrumentState state)
{
    if (!shouldToggleInstrument(Inspector::Protocol::Timeline::Instrument::Heap))
        return;

    if (CheckedPtr heapAgent = Ref { m_instrumentingAgents.get() }->persistentWebHeapAgent()) {
        if (state == InstrumentState::Start) {
            if (shouldStartHeapInstrument())
                std::ignore = heapAgent->startTracking();
        } else
            std::ignore = heapAgent->stopTracking();
    }
}

void InspectorTimelineAgent::toggleCPUInstrument(InstrumentState state)
{
    if (!shouldToggleInstrument(Inspector::Protocol::Timeline::Instrument::CPU))
        return;

#if ENABLE(RESOURCE_USAGE)
    if (CheckedPtr cpuProfilerAgent = Ref { m_instrumentingAgents.get() }->persistentCPUProfilerAgent()) {
        if (state == InstrumentState::Start)
            std::ignore = cpuProfilerAgent->startTracking();
        else
            std::ignore = cpuProfilerAgent->stopTracking();
    }
#else
    UNUSED_PARAM(state);
#endif
}

void InspectorTimelineAgent::toggleMemoryInstrument(InstrumentState state)
{
    if (!shouldToggleInstrument(Inspector::Protocol::Timeline::Instrument::Memory))
        return;

#if ENABLE(RESOURCE_USAGE)
    if (CheckedPtr memoryAgent = Ref { m_instrumentingAgents.get() }->persistentMemoryAgent()) {
        if (state == InstrumentState::Start)
            std::ignore = memoryAgent->startTracking();
        else
            std::ignore = memoryAgent->stopTracking();
    }
#else
    UNUSED_PARAM(state);
#endif
}

void InspectorTimelineAgent::toggleTimelineInstrument(InstrumentState state)
{
    if (state == InstrumentState::Start) {
        if (!tracking())
            internalStart(std::nullopt);
    } else {
        if (tracking())
            internalStop();
    }
}

void InspectorTimelineAgent::toggleAnimationInstrument(InstrumentState state)
{
    if (!shouldToggleInstrument(Inspector::Protocol::Timeline::Instrument::Animation))
        return;

    if (CheckedPtr animationAgent = Ref { m_instrumentingAgents.get() }->persistentAnimationAgent()) {
        if (state == InstrumentState::Start)
            std::ignore = animationAgent->startTracking();
        else
            std::ignore = animationAgent->stopTracking();
    }
}

void InspectorTimelineAgent::didRequestAnimationFrame(int callbackId)
{
    appendRecord(TimelineRecordFactory::createAnimationFrameData(callbackId), TimelineRecordType::RequestAnimationFrame, true);
}

void InspectorTimelineAgent::didCancelAnimationFrame(int callbackId)
{
    appendRecord(TimelineRecordFactory::createAnimationFrameData(callbackId), TimelineRecordType::CancelAnimationFrame, true);
}

void InspectorTimelineAgent::willFireAnimationFrame(int callbackId)
{
    pushCurrentRecord(TimelineRecordFactory::createAnimationFrameData(callbackId), TimelineRecordType::FireAnimationFrame, false);
}

void InspectorTimelineAgent::didFireAnimationFrame()
{
    didCompleteCurrentRecord(TimelineRecordType::FireAnimationFrame);
}

void InspectorTimelineAgent::willFireObserverCallback(const String& callbackType)
{
    pushCurrentRecord(TimelineRecordFactory::createObserverCallbackData(callbackType), TimelineRecordType::ObserverCallback, false);
}

void InspectorTimelineAgent::didFireObserverCallback()
{
    didCompleteCurrentRecord(TimelineRecordType::ObserverCallback);
}

void InspectorTimelineAgent::breakpointActionProbe(JSC::JSGlobalObject*, JSC::BreakpointActionID actionID, unsigned /*batchId*/, unsigned sampleId, JSC::JSValue)
{
    appendRecord(TimelineRecordFactory::createProbeSampleData(actionID, sampleId), TimelineRecordType::ProbeSample, false);
}

NODELETE static Inspector::Protocol::Timeline::EventType toProtocol(TimelineRecordType type)
{
    switch (type) {
    case TimelineRecordType::EventDispatch:
        return Inspector::Protocol::Timeline::EventType::EventDispatch;
    case TimelineRecordType::ScheduleStyleRecalculation:
        return Inspector::Protocol::Timeline::EventType::ScheduleStyleRecalculation;
    case TimelineRecordType::RecalculateStyles:
        return Inspector::Protocol::Timeline::EventType::RecalculateStyles;
    case TimelineRecordType::InvalidateLayout:
        return Inspector::Protocol::Timeline::EventType::InvalidateLayout;
    case TimelineRecordType::ScheduleLayout:
        return Inspector::Protocol::Timeline::EventType::ScheduleLayout;
    case TimelineRecordType::Layout:
        return Inspector::Protocol::Timeline::EventType::Layout;
    case TimelineRecordType::Paint:
        return Inspector::Protocol::Timeline::EventType::Paint;
    case TimelineRecordType::Composite:
        return Inspector::Protocol::Timeline::EventType::Composite;
    case TimelineRecordType::RenderingFrame:
        return Inspector::Protocol::Timeline::EventType::RenderingFrame;

    case TimelineRecordType::TimerInstall:
        return Inspector::Protocol::Timeline::EventType::TimerInstall;
    case TimelineRecordType::TimerRemove:
        return Inspector::Protocol::Timeline::EventType::TimerRemove;
    case TimelineRecordType::TimerFire:
        return Inspector::Protocol::Timeline::EventType::TimerFire;

    case TimelineRecordType::EvaluateScript:
        return Inspector::Protocol::Timeline::EventType::EvaluateScript;

    case TimelineRecordType::TimeStamp:
        return Inspector::Protocol::Timeline::EventType::TimeStamp;
    case TimelineRecordType::Time:
        return Inspector::Protocol::Timeline::EventType::Time;
    case TimelineRecordType::TimeEnd:
        return Inspector::Protocol::Timeline::EventType::TimeEnd;
    case TimelineRecordType::PerformanceMark:
        return Inspector::Protocol::Timeline::EventType::PerformanceMark;
    case TimelineRecordType::PerformanceMeasure:
        return Inspector::Protocol::Timeline::EventType::PerformanceMeasure;

    case TimelineRecordType::FunctionCall:
        return Inspector::Protocol::Timeline::EventType::FunctionCall;
    case TimelineRecordType::ProbeSample:
        return Inspector::Protocol::Timeline::EventType::ProbeSample;
    case TimelineRecordType::ConsoleProfile:
        return Inspector::Protocol::Timeline::EventType::ConsoleProfile;

    case TimelineRecordType::RequestAnimationFrame:
        return Inspector::Protocol::Timeline::EventType::RequestAnimationFrame;
    case TimelineRecordType::CancelAnimationFrame:
        return Inspector::Protocol::Timeline::EventType::CancelAnimationFrame;
    case TimelineRecordType::FireAnimationFrame:
        return Inspector::Protocol::Timeline::EventType::FireAnimationFrame;

    case TimelineRecordType::ObserverCallback:
        return Inspector::Protocol::Timeline::EventType::ObserverCallback;

    case TimelineRecordType::FirstContentfulPaint:
        return Inspector::Protocol::Timeline::EventType::FirstContentfulPaint;
    case TimelineRecordType::LargestContentfulPaint:
        return Inspector::Protocol::Timeline::EventType::LargestContentfulPaint;

    case TimelineRecordType::Screenshot:
        return Inspector::Protocol::Timeline::EventType::Screenshot;
    }

    return Inspector::Protocol::Timeline::EventType::TimeStamp;
}

bool InspectorTimelineAgent::shouldNestUnder(TimelineRecordType type, TimelineRecordType previousType) const
{
    switch (type) {
    case TimelineRecordType::FunctionCall:
        return true;
    case TimelineRecordType::TimerFire:
    case TimelineRecordType::EventDispatch:
    case TimelineRecordType::FireAnimationFrame:
    case TimelineRecordType::ObserverCallback:
        switch (previousType) {
        case TimelineRecordType::EvaluateScript:
        case TimelineRecordType::FunctionCall:
        case TimelineRecordType::RenderingFrame:
            return true;
        case TimelineRecordType::EventDispatch:
        case TimelineRecordType::ScheduleStyleRecalculation:
        case TimelineRecordType::RecalculateStyles:
        case TimelineRecordType::InvalidateLayout:
        case TimelineRecordType::ScheduleLayout:
        case TimelineRecordType::Layout:
        case TimelineRecordType::Paint:
        case TimelineRecordType::Composite:
        case TimelineRecordType::TimerInstall:
        case TimelineRecordType::TimerRemove:
        case TimelineRecordType::TimerFire:
        case TimelineRecordType::TimeStamp:
        case TimelineRecordType::Time:
        case TimelineRecordType::TimeEnd:
        case TimelineRecordType::PerformanceMark:
        case TimelineRecordType::PerformanceMeasure:
        case TimelineRecordType::ProbeSample:
        case TimelineRecordType::ConsoleProfile:
        case TimelineRecordType::RequestAnimationFrame:
        case TimelineRecordType::CancelAnimationFrame:
        case TimelineRecordType::FireAnimationFrame:
        case TimelineRecordType::ObserverCallback:
        case TimelineRecordType::FirstContentfulPaint:
        case TimelineRecordType::LargestContentfulPaint:
        case TimelineRecordType::Screenshot:
            return false;
        }
        ASSERT_NOT_REACHED();
        return false;
    case TimelineRecordType::Paint:
        return previousType == TimelineRecordType::Paint || previousType == TimelineRecordType::RenderingFrame;
    case TimelineRecordType::ScheduleStyleRecalculation:
    case TimelineRecordType::RecalculateStyles:
    case TimelineRecordType::InvalidateLayout:
    case TimelineRecordType::ScheduleLayout:
    case TimelineRecordType::Layout:
    case TimelineRecordType::Composite:
    case TimelineRecordType::TimerInstall:
    case TimelineRecordType::TimerRemove:
    case TimelineRecordType::EvaluateScript:
    case TimelineRecordType::ProbeSample:
    case TimelineRecordType::RequestAnimationFrame:
    case TimelineRecordType::CancelAnimationFrame:
    case TimelineRecordType::FirstContentfulPaint:
    case TimelineRecordType::LargestContentfulPaint:
        return previousType == TimelineRecordType::RenderingFrame;
    case TimelineRecordType::RenderingFrame:
    case TimelineRecordType::TimeStamp:
    case TimelineRecordType::Time:
    case TimelineRecordType::TimeEnd:
    case TimelineRecordType::PerformanceMark:
    case TimelineRecordType::PerformanceMeasure:
    case TimelineRecordType::ConsoleProfile:
    case TimelineRecordType::Screenshot:
        return false;
    }
    ASSERT_NOT_REACHED();
    return false;
}

void InspectorTimelineAgent::addRecordToTimeline(Ref<JSON::Object>&& recordMoveIn, TimelineRecordType type)
{
    Ref record = WTF::move(recordMoveIn);
    record->setString("type"_s, Inspector::Protocol::Helpers::getEnumConstantValue(toProtocol(type)).impl());

    const TimelineRecordEntry* previousEntry = m_recordStack.isEmpty() ? nullptr : &m_recordStack.last();
    if (previousEntry && !shouldNestUnder(type, previousEntry->type)) {
        // Flatten unrelated records into their rendering frame.
        auto frameIndex = m_recordStack.reverseFindIf([](auto& entry) {
            return entry.type == TimelineRecordType::RenderingFrame;
        });
        previousEntry = frameIndex != notFound ? &m_recordStack[frameIndex] : nullptr;
    }

    if (previousEntry && shouldNestUnder(type, previousEntry->type)) {
        // Nested paint records are an implementation detail and add no information not already contained in the parent.
        if (type == TimelineRecordType::Paint && previousEntry->type == type)
            return;
        protect(previousEntry->children)->pushObject(WTF::move(record));
    } else {
        // FIXME: runtimeCast is a hack. We do it because we can't build TimelineEvent directly now.
        auto recordObject = Inspector::Protocol::BindingTraits<Inspector::Protocol::Timeline::TimelineEvent>::runtimeCast(WTF::move(record));
        sendEvent(WTF::move(recordObject));
    }
}

void InspectorTimelineAgent::didCompleteRecordEntry(const TimelineRecordEntry& entry)
{
    Ref entryRecord = entry.record;
    entryRecord->setObject("data"_s, entry.data.copyRef());
    if (entry.children)
        entryRecord->setArray("children"_s, *entry.children);
    entryRecord->setDouble("endTime"_s, timestamp());
    addRecordToTimeline(entry.record.copyRef(), entry.type);
}

void InspectorTimelineAgent::didCompleteCurrentRecord(TimelineRecordType type)
{
    // An empty stack could merely mean that the timeline agent was turned on in the middle of
    // an event.  Don't treat as an error.
    if (!m_recordStack.isEmpty()) {
        TimelineRecordEntry entry = m_recordStack.last();
        m_recordStack.removeLast();
        ASSERT_UNUSED(type, entry.type == type);

        // Don't send RenderingFrame records that have no children to reduce noise.
        if (entry.type == TimelineRecordType::RenderingFrame && !entry.children->length())
            return;

        didCompleteRecordEntry(entry);
    }
}

InspectorTimelineAgent::TimelineRecordEntry* InspectorTimelineAgent::lastRecordEntry()
{
    if (m_recordStack.isEmpty())
        return nullptr;
    return &m_recordStack.last();
}

void InspectorTimelineAgent::appendRecord(Ref<JSON::Object>&& data, TimelineRecordType type, bool captureCallStack, std::optional<double> startTime)
{
    Ref<JSON::Object> record = TimelineRecordFactory::createGenericRecord(startTime.value_or(timestamp()), captureCallStack ? m_maxCallStackDepth : 0);
    record->setObject("data"_s, WTF::move(data));
    addRecordToTimeline(WTF::move(record), type);
}

void InspectorTimelineAgent::sendEvent(Ref<JSON::Object>&& event)
{
    // FIXME: runtimeCast is a hack. We do it because we can't build TimelineEvent directly now.
    auto recordChecked = Inspector::Protocol::BindingTraits<Inspector::Protocol::Timeline::TimelineEvent>::runtimeCast(WTF::move(event));
    m_frontendDispatcher->eventRecorded(WTF::move(recordChecked));
}

InspectorTimelineAgent::TimelineRecordEntry InspectorTimelineAgent::createRecordEntry(Ref<JSON::Object>&& data, TimelineRecordType type, bool captureCallStack, std::optional<double> startTime)
{
    Ref<JSON::Object> record = TimelineRecordFactory::createGenericRecord(startTime.value_or(timestamp()), captureCallStack ? m_maxCallStackDepth : 0);
    return TimelineRecordEntry(WTF::move(record), WTF::move(data), JSON::Array::create(), type);
}

void InspectorTimelineAgent::pushCurrentRecord(Ref<JSON::Object>&& data, TimelineRecordType type, bool captureCallStack, std::optional<double> startTime)
{
    pushCurrentRecord(createRecordEntry(WTF::move(data), type, captureCallStack, startTime));
}

} // namespace WebCore
