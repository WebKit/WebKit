/*
 * Copyright (C) 2026 Apple Inc. All rights reserved.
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
#include "FrameTimelineAgent.h"

#include "DebuggerSuspensionController.h"
#include "Document.h"
#include "Element.h"
#include "FloatQuad.h"
#include "FrameDOMAgent.h"
#include "FrameDebuggerAgent.h"
#include "FrameInspectorController.h"
#include "FrameTree.h"
#include "InspectorWebAgentBase.h"
#include "InstrumentingAgents.h"
#include "LayoutRect.h"
#include "LocalFrame.h"
#include "LocalFrameView.h"
#include "Node.h"
#include "NodeDocument.h"
#include "Page.h"
#include "RenderElementInlines.h"
#include "RenderObjectInlines.h"
#include "RenderView.h"
#include "TimelineRecordFactory.h"
#include <wtf/JSONValues.h>
#include <wtf/StdLibExtras.h>
#include <wtf/TZoneMallocInlines.h>

namespace WebCore {

WTF_MAKE_TZONE_ALLOCATED_IMPL(FrameTimelineAgent);

FrameTimelineAgent::FrameTimelineAgent(FrameAgentContext& context)
    : InspectorTimelineAgent(context)
    , m_inspectedFrame(context.inspectedFrame)
{
}

FrameTimelineAgent::~FrameTimelineAgent() = default;

Inspector::Protocol::ErrorStringOr<void> FrameTimelineAgent::setAutoCaptureEnabled(bool)
{
    return makeUnexpected("Not supported"_s);
}

bool FrameTimelineAgent::enabled() const
{
    return protect(m_instrumentingAgents)->enabledFrameTimelineAgent() == this && InspectorTimelineAgent::enabled();
}

void FrameTimelineAgent::internalEnable()
{
    protect(m_instrumentingAgents)->setEnabledFrameTimelineAgent(this);

    InspectorTimelineAgent::internalEnable();
}

void FrameTimelineAgent::internalDisable()
{
    protect(m_instrumentingAgents)->setEnabledFrameTimelineAgent(nullptr);

    InspectorTimelineAgent::internalDisable();
}

bool FrameTimelineAgent::tracking() const
{
    return protect(m_instrumentingAgents)->trackingFrameTimelineAgent() == this && InspectorTimelineAgent::tracking();
}

void FrameTimelineAgent::internalStart(std::optional<int>&& maxCallStackDepth)
{
    // Set before the base Timeline slot and cleared after it, so InspectorInstrumentation never finds the base slot
    // set without this one, which would send this frame's records to the page's agent.
    protect(m_instrumentingAgents)->setTrackingFrameTimelineAgent(this);

    InspectorTimelineAgent::internalStart(WTF::move(maxCallStackDepth));
}

void FrameTimelineAgent::internalStop()
{
    InspectorTimelineAgent::internalStop();

    protect(m_instrumentingAgents)->setTrackingFrameTimelineAgent(nullptr);
}

bool FrameTimelineAgent::shouldToggleInstrument(Inspector::Protocol::Timeline::Instrument instrument) const
{
    // CPU and Memory stay off: their data covers the whole process, so the frontend picks which target in a
    // process tracks them.
    return instrument == Inspector::Protocol::Timeline::Instrument::Timeline
        || instrument == Inspector::Protocol::Timeline::Instrument::ScriptProfiler
        || instrument == Inspector::Protocol::Timeline::Instrument::Heap
        || instrument == Inspector::Protocol::Timeline::Instrument::Animation;
}

void FrameTimelineAgent::willInvalidateLayout(const RenderObject& renderer)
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

void FrameTimelineAgent::didScheduleLayout(const RenderElement& layoutRoot)
{
    auto data = JSON::Object::create();

    if (auto nodeId = nodeIdForRenderer(layoutRoot))
        TimelineRecordFactory::appendNodeId(data.get(), nodeId);

    appendRecord(WTF::move(data), TimelineRecordType::ScheduleLayout, true);
}

void FrameTimelineAgent::willLayout()
{
    pushCurrentRecord(JSON::Object::create(), TimelineRecordType::Layout, true);
}

void FrameTimelineAgent::didLayout(const RenderElement& layoutRoot, const Vector<FloatQuad>& layoutAreas)
{
    if (!lastRecordEntry())
        return;

    // Get the node ID first: it calls into the DOM agent, and a record pushed meanwhile would invalidate a
    // pointer into the record stack.
    auto nodeId = nodeIdForRenderer(layoutRoot);

    auto* entry = lastRecordEntry();
    ASSERT(entry->type == TimelineRecordType::Layout);

    if (!layoutAreas.isEmpty())
        TimelineRecordFactory::appendLayoutRoot(protect(entry->data).get(), layoutAreas[0]);

    if (nodeId)
        TimelineRecordFactory::appendNodeId(protect(entry->data).get(), nodeId);

    didCompleteCurrentRecord(TimelineRecordType::Layout);
}

void FrameTimelineAgent::didScheduleStyleRecalculation(Document& document)
{
    auto data = JSON::Object::create();

    if (auto nodeId = nodeIdForDocument(document))
        TimelineRecordFactory::appendNodeId(data.get(), nodeId);

    appendRecord(WTF::move(data), TimelineRecordType::ScheduleStyleRecalculation, true);
}

void FrameTimelineAgent::willRecalculateStyle()
{
    pushCurrentRecord(JSON::Object::create(), TimelineRecordType::RecalculateStyles, true);
}

void FrameTimelineAgent::didRecalculateStyle(Document& document)
{
    if (!lastRecordEntry())
        return;

    // Get the node ID before taking a pointer into the record stack (see didLayout).
    auto nodeId = nodeIdForDocument(document);

    auto* entry = lastRecordEntry();
    ASSERT(entry->type == TimelineRecordType::RecalculateStyles);

    if (nodeId)
        TimelineRecordFactory::appendNodeId(protect(entry->data).get(), nodeId);

    didCompleteCurrentRecord(TimelineRecordType::RecalculateStyles);
}

void FrameTimelineAgent::willPaint()
{
    pushCurrentRecord(JSON::Object::create(), TimelineRecordType::Paint, true);
}

void FrameTimelineAgent::didPaint(RenderObject& renderer, const LayoutRect& clipRect)
{
    if (!lastRecordEntry())
        return;

    // Get the node ID before taking a pointer into the record stack (see didLayout).
    auto nodeId = nodeIdForRenderer(renderer);

    auto* entry = lastRecordEntry();
    ASSERT(entry->type == TimelineRecordType::Paint);

    // The frontend highlights the quad through this frame's target, whose overlay draws in the coordinates of
    // this process's local root, not the main frame's, which may be in another process.
    auto clipQuadInRootView = protect(renderer.view().frameView())->contentsToRootView(renderer.localToAbsoluteQuad({ clipRect }));
    entry->data = TimelineRecordFactory::createPaintData(clipQuadInRootView);

    if (nodeId)
        TimelineRecordFactory::appendNodeId(protect(entry->data).get(), nodeId);

    didCompleteCurrentRecord(TimelineRecordType::Paint);
}

void FrameTimelineAgent::didEnqueueFirstContentfulPaint()
{
    appendRecord(JSON::Object::create(), TimelineRecordType::FirstContentfulPaint, false);
}

void FrameTimelineAgent::didEnqueueLargestContentfulPaint(Element* element, unsigned area)
{
    appendRecord(TimelineRecordFactory::createLargestContentfulPaintData(nodeIdForNode(element), area), TimelineRecordType::LargestContentfulPaint, false);
}

void FrameTimelineAgent::pageStartedAutoCapture()
{
    if (tracking())
        return;

    if (!instruments().contains(Inspector::Protocol::Timeline::Instrument::Timeline))
        return;

    // Like the page's agent, turn off breakpoints, which the frontend turns back on.
    if (CheckedPtr webDebuggerAgent = debuggerAgentForProgrammaticCapture())
        std::ignore = webDebuggerAgent->setBreakpointsActive(false);

    startAutoCapture();
}

// One frame agent per Page reports the process's rendering frames. Preferring the first tracking frame in tree order
// makes the owner predictable: the main frame in its process, or the local root in a subframe process. The open frame
// stays off the record stack, so that this target's records are sent live and grouped by the frontend.
static CheckedPtr<FrameTimelineAgent> preferredRenderingFrameOwner(Page& page, const LocalFrame* frameToSkip = nullptr)
{
    // Frames that are provisional, detached or only kept for the back/forward cache aren't reached here or are skipped.
    for (RefPtr frame = &page.mainFrame(); frame; frame = frame->tree().traverseNext()) {
        RefPtr localFrame = dynamicDowncast<LocalFrame>(*frame);
        if (!localFrame || localFrame == frameToSkip || localFrame->existsOnlyForCachedPages())
            continue;
        if (CheckedPtr agent = localFrame->inspectorController().instrumentingAgents().trackingFrameTimelineAgent())
            return agent;
    }
    return nullptr;
}

Page* FrameTimelineAgent::renderingFramePage() const
{
    return m_inspectedFrame->page();
}

bool FrameTimelineAgent::isPreferredRenderingFrameOwner() const
{
    RefPtr page = m_inspectedFrame->page();
    return page && preferredRenderingFrameOwner(*page) == this;
}

bool FrameTimelineAgent::isPausedForRenderingFrames()
{
    // A pause in any frame nests the run loop of the whole process.
    return DebuggerSuspensionController::isFrameDebuggerPaused() || InspectorTimelineAgent::isPausedForRenderingFrames();
}

bool FrameTimelineAgent::isInFrameTree() const
{
    Ref inspectedFrame = m_inspectedFrame;
    RefPtr page = inspectedFrame->page();
    if (!page || inspectedFrame->existsOnlyForCachedPages())
        return false;

    for (RefPtr frame = &page->mainFrame(); frame; frame = frame->tree().traverseNext()) {
        if (frame == inspectedFrame.ptr())
            return true;
    }
    return false;
}

CheckedPtr<InspectorTimelineAgent> FrameTimelineAgent::renderingFrameSuccessor(Page& page) const
{
    Ref inspectedFrame = m_inspectedFrame;
    return preferredRenderingFrameOwner(page, inspectedFrame.ptr());
}

void FrameTimelineAgent::frameWillLeaveFrameTree()
{
    if (!hasOpenRenderingFrame())
        return;

    // The UI process drops the messages of the destroyed frame target, so this agent can't send its frame later.
    Ref inspectedFrame = m_inspectedFrame;
    RefPtr page = inspectedFrame->page();
    CheckedPtr successor = page ? preferredRenderingFrameOwner(*page, inspectedFrame.ptr()) : nullptr;
    handOverRenderingFrame(successor.get());
}

Inspector::Protocol::DOM::NodeId FrameTimelineAgent::nodeIdForCompositeDocument() const
{
    RefPtr document = m_inspectedFrame->document();
    return document ? nodeIdForDocument(*document) : 0;
}

WebDebuggerAgent* FrameTimelineAgent::debuggerAgentForProgrammaticCapture() const
{
    // Unlike `enabledWebDebuggerAgent()`, this does not fall back to the page's agent, so a frame's capture never
    // turns off the page target's breakpoints.
    return protect(m_instrumentingAgents)->enabledFrameDebuggerAgent();
}

Inspector::Protocol::DOM::NodeId FrameTimelineAgent::nodeIdForNode(Node* node) const
{
    if (!node)
        return 0;

    CheckedPtr domAgent = protect(m_instrumentingAgents)->persistentFrameDOMAgent();
    if (!domAgent)
        return 0;

    // Like the page's DOM agent, push a node only once the frontend has requested its document.
    if (!domAgent->boundNodeId(protect(node->document()).ptr()))
        return 0;

    return domAgent->pushNodePathToFrontend(node);
}

Inspector::Protocol::DOM::NodeId FrameTimelineAgent::nodeIdForDocument(Document& document) const
{
    CheckedPtr domAgent = protect(m_instrumentingAgents)->persistentFrameDOMAgent();
    if (!domAgent)
        return 0;

    return domAgent->boundNodeId(&document);
}

Inspector::Protocol::DOM::NodeId FrameTimelineAgent::nodeIdForRenderer(const RenderObject& renderer) const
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
