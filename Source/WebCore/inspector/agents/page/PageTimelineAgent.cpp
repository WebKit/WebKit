/*
 * Copyright (C) 2012 Google Inc. All rights reserved.
 * Copyright (C) 2014 University of Washington.
 * Copyright (C) 2015-2016 Apple Inc. All rights reserved.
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
#include "PageTimelineAgent.h"

#include "Document.h"
#include "DocumentView.h"
#include "Element.h"
#include "FloatQuad.h"
#include "FrameSnapshotting.h"
#include "ImageBuffer.h"
#include "ImageUtilities.h"
#include "InspectorBackendClient.h"
#include "InspectorDOMAgent.h"
#include "InstrumentingAgents.h"
#include "LayoutRect.h"
#include "LocalFrameInlines.h"
#include "LocalFrameView.h"
#include "Page.h"
#include "PageInspectorController.h"
#include "RemoteFrame.h"
#include "RenderElementInlines.h"
#include "RenderObjectInlines.h"
#include "RenderView.h"
#include "Settings.h"
#include "TimelineRecordFactory.h"
#include "WebDebuggerAgent.h"
#include <wtf/SetForScope.h>

#if PLATFORM(IOS_FAMILY)
#include "WebCoreThreadInternal.h"
#include <wtf/cocoa/RuntimeApplicationChecksCocoa.h>
#endif

#if PLATFORM(COCOA)
#include "RunLoopObserver.h"
#endif

namespace WebCore {

using namespace Inspector;

WTF_MAKE_TZONE_ALLOCATED_IMPL(PageTimelineAgent);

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

PageTimelineAgent::PageTimelineAgent(PageAgentContext& context)
    : InspectorTimelineAgent(context)
    , m_inspectedPage(context.inspectedPage)
{
}

PageTimelineAgent::~PageTimelineAgent() = default;

bool PageTimelineAgent::enabled() const
{
    return Ref { m_instrumentingAgents.get() }->enabledPageTimelineAgent() == this && InspectorTimelineAgent::enabled();
}

void PageTimelineAgent::internalEnable()
{
    Ref { m_instrumentingAgents.get() }->setEnabledPageTimelineAgent(this);

    InspectorTimelineAgent::internalEnable();
}

void PageTimelineAgent::internalDisable()
{
    Ref { m_instrumentingAgents.get() }->setEnabledPageTimelineAgent(nullptr);

    m_autoCaptureEnabled = false;

    InspectorTimelineAgent::internalDisable();
}

bool PageTimelineAgent::tracking() const
{
    return Ref { m_instrumentingAgents.get() }->trackingPageTimelineAgent() == this && InspectorTimelineAgent::tracking();
}

void PageTimelineAgent::internalStart(std::optional<int>&& maxCallStackDepth)
{
    Ref { m_instrumentingAgents.get() }->setTrackingPageTimelineAgent(this);

    // FIXME: Abstract away platform-specific code once https://bugs.webkit.org/show_bug.cgi?id=142748 is fixed.

#if PLATFORM(COCOA)
    m_frameStartObserver = makeUnique<RunLoopObserver>(RunLoopObserver::WellKnownOrder::InspectorFrameBegin, [weakThis = WeakPtr { *this }] {
        CheckedPtr checkedThis = weakThis.get();
        if (!checkedThis)
            return;
        if (!checkedThis->tracking() || protect(checkedThis->environment())->debugger()->isPaused())
            return;
        if (!checkedThis->m_runLoopNestingLevel) {
            checkedThis->pushCurrentRecord(JSON::Object::create(), TimelineRecordType::RenderingFrame, false);
            checkedThis->m_runLoopNestingLevel++;
        }
    });

    m_frameStartObserver->schedule(protect(currentRunLoop()), { RunLoopObserver::Activity::Entry, RunLoopObserver::Activity::AfterWaiting });

    // Create a runloop record and increment the runloop nesting level, to capture the current turn of the main runloop
    // (which is the outer runloop if recording started while paused in the debugger).
    pushCurrentRecord(JSON::Object::create(), TimelineRecordType::RenderingFrame, false);

    m_runLoopNestingLevel = 1;
#elif USE(GLIB_EVENT_LOOP)
    m_runLoopObserver = RunLoop::EventObserver::create([weakThis = WeakPtr { *this }](RunLoop::Event event, const String& name) {
        CheckedPtr checkedThis = weakThis.get();
        if (!checkedThis)
            return;
        if (!checkedThis->tracking() || protect(checkedThis->environment())->debugger()->isPaused())
            return;

        switch (event) {
        case RunLoop::Event::WillDispatch:
            checkedThis->pushCurrentRecord(TimelineRecordFactory::createRenderingFrameData(name), TimelineRecordType::RenderingFrame, false);
            break;
        case RunLoop::Event::DidDispatch:
            if (checkedThis->m_startedComposite) {
                ASSERT(checkedThis->m_inspectedPage->localMainFrame());
                checkedThis->didComposite(*checkedThis->m_inspectedPage->localMainFrame());
            }
            checkedThis->didCompleteCurrentRecord(TimelineRecordType::RenderingFrame);
            break;
        }
    });
    RunLoop::currentSingleton().observeEvent(*m_runLoopObserver);
#endif

    InspectorTimelineAgent::internalStart(WTF::move(maxCallStackDepth));

    if (auto* client = m_inspectedPage->inspectorController().inspectorBackendClient())
        client->timelineRecordingChanged(true);
}

void PageTimelineAgent::internalStop()
{
    Ref { m_instrumentingAgents.get() }->setTrackingPageTimelineAgent(nullptr);

    m_autoCapturePhase = AutoCapturePhase::None;
    m_pendingClientScreenshotTime = std::nullopt;

#if PLATFORM(COCOA)
    m_frameStartObserver = nullptr;
    m_runLoopNestingLevel = 0;
#elif USE(GLIB_EVENT_LOOP)
    m_runLoopObserver = nullptr;
#endif
    m_startedComposite = false;

    // Tell the client before the frontend learns that recording stopped, so that the client drops
    // a screenshot that it is still taking.
    if (auto* client = m_inspectedPage->inspectorController().inspectorBackendClient())
        client->timelineRecordingChanged(false);

    InspectorTimelineAgent::internalStop();
}

Inspector::Protocol::ErrorStringOr<void> PageTimelineAgent::setAutoCaptureEnabled(bool enabled)
{
    m_autoCaptureEnabled = enabled;

    return { };
}

void PageTimelineAgent::willInvalidateLayout(const RenderObject& renderer)
{
    if (renderer.needsLayout())
        return;

    if (!is<RenderElement>(renderer))
        return;

    auto data = JSON::Object::create();

    if (auto nodeId = nodeIdForRenderer(renderer))
        TimelineRecordFactory::appendNodeId(data.get(), nodeId);

    appendRecord(WTF::move(data), TimelineRecordType::InvalidateLayout, true);
}

void PageTimelineAgent::didScheduleLayout(const RenderElement& layoutRoot)
{
    auto data = JSON::Object::create();

    if (auto nodeId = nodeIdForRenderer(layoutRoot))
        TimelineRecordFactory::appendNodeId(data.get(), nodeId);

    appendRecord(WTF::move(data), TimelineRecordType::ScheduleLayout, true);
}

void PageTimelineAgent::willLayout()
{
    pushCurrentRecord(JSON::Object::create(), TimelineRecordType::Layout, true);
}

void PageTimelineAgent::didLayout(const RenderElement& layoutRoot, const Vector<FloatQuad>& layoutAreas)
{
    if (!lastRecordEntry())
        return;

    // Get the node ID first: it calls into the DOM agent, and a record pushed meanwhile would invalidate a
    // pointer into the record stack.
    auto nodeId = nodeIdForRenderer(layoutRoot);

    auto* entry = lastRecordEntry();
    ASSERT(entry->type == TimelineRecordType::Layout);

    if (!layoutAreas.isEmpty())
        TimelineRecordFactory::appendLayoutRoot(entry->data.get(), layoutAreas[0]);

    if (nodeId)
        TimelineRecordFactory::appendNodeId(entry->data.get(), nodeId);

    didCompleteCurrentRecord(TimelineRecordType::Layout);
}

void PageTimelineAgent::didScheduleStyleRecalculation(Document& document)
{
    auto data = JSON::Object::create();

    if (auto nodeId = nodeIdForDocument(document))
        TimelineRecordFactory::appendNodeId(data.get(), nodeId);

    appendRecord(WTF::move(data), TimelineRecordType::ScheduleStyleRecalculation, true);
}

void PageTimelineAgent::willRecalculateStyle()
{
    pushCurrentRecord(JSON::Object::create(), TimelineRecordType::RecalculateStyles, true);
}

void PageTimelineAgent::didRecalculateStyle(Document& document)
{
    if (!lastRecordEntry())
        return;

    // Get the node ID before taking a pointer into the record stack (see didLayout).
    auto nodeId = nodeIdForDocument(document);

    auto* entry = lastRecordEntry();
    ASSERT(entry->type == TimelineRecordType::RecalculateStyles);

    if (nodeId)
        TimelineRecordFactory::appendNodeId(entry->data.get(), nodeId);

    didCompleteCurrentRecord(TimelineRecordType::RecalculateStyles);
}

void PageTimelineAgent::willComposite()
{
    ASSERT(!m_startedComposite);
    pushCurrentRecord(JSON::Object::create(), TimelineRecordType::Composite, true);
    m_startedComposite = true;
}

void PageTimelineAgent::didComposite(const LocalFrame& frame)
{
    if (m_startedComposite) {
        auto* entry = lastRecordEntry();
        if (!entry)
            return;

        ASSERT(entry->type == TimelineRecordType::Composite);

        ASSERT(frame.document());
        Ref document = *frame.document();
        if (auto nodeId = nodeIdForDocument(document.get()))
            TimelineRecordFactory::appendNodeId(entry->data.get(), nodeId);

        didCompleteCurrentRecord(TimelineRecordType::Composite);
    }
    m_startedComposite = false;

    if (instruments().contains(Inspector::Protocol::Timeline::Instrument::Screenshot))
        captureScreenshot();
}

void PageTimelineAgent::willPaint()
{
    pushCurrentRecord(JSON::Object::create(), TimelineRecordType::Paint, true);
}

void PageTimelineAgent::didPaint(RenderObject& renderer, const LayoutRect& clipRect)
{
    if (!lastRecordEntry())
        return;

    // Get the node ID before taking a pointer into the record stack (see didLayout).
    auto nodeId = nodeIdForRenderer(renderer);

    auto* entry = lastRecordEntry();
    ASSERT(entry->type == TimelineRecordType::Paint);

    auto clipQuadInMainFrameView = protect(renderer.view().frameView())->contentsToMainFrameView(renderer.localToAbsoluteQuad({ clipRect }));
    entry->data = TimelineRecordFactory::createPaintData(clipQuadInMainFrameView);

    if (nodeId)
        TimelineRecordFactory::appendNodeId(entry->data.get(), nodeId);

    didCompleteCurrentRecord(TimelineRecordType::Paint);
}

void PageTimelineAgent::didEnqueueFirstContentfulPaint()
{
    appendRecord(JSON::Object::create(), TimelineRecordType::FirstContentfulPaint, false);
}

void PageTimelineAgent::didEnqueueLargestContentfulPaint(Element* element, unsigned area)
{
    appendRecord(TimelineRecordFactory::createLargestContentfulPaintData(nodeIdForNode(element), area), TimelineRecordType::LargestContentfulPaint, false);
}

void PageTimelineAgent::mainFrameStartedLoading()
{
    if (tracking())
        return;

    if (!m_autoCaptureEnabled)
        return;

    if (instruments().isEmpty())
        return;

    m_autoCapturePhase = AutoCapturePhase::BeforeLoad;

    // Pre-emptively disable breakpoints. The frontend must re-enable them.
    if (CheckedPtr webDebuggerAgent = Ref { m_instrumentingAgents.get() }->enabledWebDebuggerAgent())
        std::ignore = webDebuggerAgent->setBreakpointsActive(false);

    // Inform the frontend we started an auto capture. The frontend must stop capture.
    autoCaptureStarted();

    toggleInstruments(InstrumentState::Start);
}

void PageTimelineAgent::mainFrameNavigated()
{
    if (m_autoCapturePhase == AutoCapturePhase::BeforeLoad) {
        m_autoCapturePhase = AutoCapturePhase::FirstNavigation;
        toggleInstruments(InstrumentState::Start);
        m_autoCapturePhase = AutoCapturePhase::AfterFirstNavigation;
    }
}

void PageTimelineAgent::didCompleteRenderingFrame(const LocalFrame& frame)
{
#if PLATFORM(COCOA)
    if (!tracking() || protect(environment())->debugger()->isPaused())
        return;

    ASSERT(m_runLoopNestingLevel > 0);
    m_runLoopNestingLevel--;
    if (m_runLoopNestingLevel)
        return;

    if (m_startedComposite)
        didComposite(frame);

    didCompleteCurrentRecord(TimelineRecordType::RenderingFrame);
#else
    UNUSED_PARAM(frame);
#endif
}

bool PageTimelineAgent::shouldStartHeapInstrument() const
{
    if (m_autoCapturePhase == AutoCapturePhase::BeforeLoad || m_autoCapturePhase == AutoCapturePhase::AfterFirstNavigation)
        return false;
    return InspectorTimelineAgent::shouldStartHeapInstrument();
}

bool PageTimelineAgent::shouldSendRenderingFramesWithoutChildren() const
{
    // Under site isolation, script, layout and paint records come from frame targets, so they never nest under
    // this agent's rendering frames. The frontend groups them into these frames by time instead.
    return protect(m_inspectedPage)->settings().siteIsolationEnabled();
}

#if PLATFORM(COCOA)
static bool hasFramesInOtherProcesses(const LocalFrame& localMainFrame)
{
    for (RefPtr frame = localMainFrame.tree().traverseNext(); frame; frame = frame->tree().traverseNext()) {
        if (is<RemoteFrame>(*frame))
            return true;
    }
    return false;
}
#endif

void PageTimelineAgent::captureScreenshot()
{
    SetForScope isTakingScreenshot(m_isCapturingScreenshot, true);

    auto snapshotStartTime = timestamp();

    Ref inspectedPage = m_inspectedPage.get();
    RefPtr localMainFrame = inspectedPage->localMainFrame();
    if (!localMainFrame)
        return;

    RefPtr localMainFrameView = localMainFrame->view();
    if (!localMainFrameView)
        return;

#if PLATFORM(COCOA)
    // This process cannot paint the frames that other processes host. Under Site Isolation the client
    // takes the screenshot instead, so that no WebContent process receives another site's pixels.
    // Only the Cocoa UI process can take it.
    Ref settings = inspectedPage->settings();
    if (settings->siteIsolationEnabled() && settings->remoteSnapshottingEnabled() && hasFramesInOtherProcesses(*localMainFrame)) {
        takeScreenshotInClient(snapshotStartTime);
        return;
    }
#endif

    if (RefPtr snapshot = snapshotFrameRect(*localMainFrame, localMainFrameView->unobscuredContentRect(), { { }, PixelFormat::BGRA8, ColorSpace::SRGB() })) {
        Ref snapshotRecord = TimelineRecordFactory::createScreenshotData(encodeDataURL(WTF::move(snapshot), "image/png"_s));
        pushCurrentRecord(WTF::move(snapshotRecord), TimelineRecordType::Screenshot, false, snapshotStartTime);
        didCompleteCurrentRecord(TimelineRecordType::Screenshot);
    }
}

Inspector::Protocol::DOM::NodeId PageTimelineAgent::nodeIdForNode(Node* node) const
{
    if (CheckedPtr domAgent = protect(m_instrumentingAgents)->persistentDOMAgent())
        return domAgent->pushNodeToFrontend(node);
    return 0;
}

void PageTimelineAgent::takeScreenshotInClient(double snapshotStartTime)
{
    // Take one screenshot at a time. If rendering updates meanwhile, take one more when it is done.
    if (m_isWaitingForClientScreenshot) {
        m_pendingClientScreenshotTime = snapshotStartTime;
        return;
    }

    Ref inspectedPage = m_inspectedPage;
    auto* client = inspectedPage->inspectorController().inspectorBackendClient();
    RefPtr localMainFrame = inspectedPage->localMainFrame();
    RefPtr localMainFrameView = localMainFrame ? localMainFrame->view() : nullptr;
    if (!client || !localMainFrameView)
        return;

    m_isWaitingForClientScreenshot = true;
    client->takeTimelineScreenshot(localMainFrameView->unobscuredContentRect(), snapshotStartTime, [weakThis = WeakPtr { *this }] {
        CheckedPtr checkedThis = weakThis;
        if (!checkedThis)
            return;

        checkedThis->m_isWaitingForClientScreenshot = false;
        if (auto pendingTime = std::exchange(checkedThis->m_pendingClientScreenshotTime, std::nullopt); pendingTime && checkedThis->tracking())
            checkedThis->takeScreenshotInClient(*pendingTime);
    });
}

bool PageTimelineAgent::isCapturingScreenshot() const
{
    if (m_isCapturingScreenshot)
        return true;

    // The client's screenshot makes this process paint its frames into a snapshot.
    if (!m_isWaitingForClientScreenshot)
        return false;
    RefPtr localMainFrame = m_inspectedPage->localMainFrame();
    RefPtr localMainFrameView = localMainFrame ? localMainFrame->view() : nullptr;
    return localMainFrameView && localMainFrameView->paintBehavior().contains(PaintBehavior::Snapshotting);
}

Inspector::Protocol::DOM::NodeId PageTimelineAgent::nodeIdForDocument(Document& document) const
{
    CheckedPtr domAgent = Ref { m_instrumentingAgents.get() }->persistentDOMAgent();
    if (!domAgent)
        return 0;

    if (document.isTopDocument())
        return domAgent->boundNodeId(&document);

    return domAgent->pushNodePathToFrontend(&document);
}

Inspector::Protocol::DOM::NodeId PageTimelineAgent::nodeIdForRenderer(const RenderObject& renderer) const
{
    if (renderer.isRenderView())
        return nodeIdForDocument(protect(renderer.document()).get());

    if (renderer.isAnonymous()) {
        for (CheckedPtr ancestor = renderer.parent(); ancestor; ancestor = ancestor->parent()) {
            if (RefPtr element = ancestor->element())
                return nodeIdForNode(element.get());
        }
        ASSERT_NOT_REACHED();
        return 0;
    }

    if (CheckedPtr renderElement = dynamicDowncast<RenderElement>(renderer)) {
        if (renderElement->isPseudoElement()) {
            RefPtr generatingElement = renderElement->generatingElement();
            return nodeIdForNode(generatingElement.get());
        }

        RefPtr element = renderElement->element();
        return nodeIdForNode(element.get());
    }

    RefPtr node = renderer.node();
    return nodeIdForNode(node.get());
}

} // namespace WebCore
