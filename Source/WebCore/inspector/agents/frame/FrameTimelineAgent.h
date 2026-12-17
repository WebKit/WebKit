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

#pragma once

#include "InspectorTimelineAgent.h"
#include <optional>
#include <wtf/CheckedPtr.h>
#include <wtf/TZoneMalloc.h>
#include <wtf/Vector.h>
#include <wtf/WeakRef.h>

namespace WebCore {

class Document;
class Element;
class FloatQuad;
class LayoutRect;
class LocalFrame;
class Node;
class Page;
class RenderElement;
class RenderObject;
class WebDebuggerAgent;
struct FrameAgentContext;

class FrameTimelineAgent final : public InspectorTimelineAgent, public CanMakeCheckedPtr<FrameTimelineAgent> {
    WTF_MAKE_NONCOPYABLE(FrameTimelineAgent);
    WTF_MAKE_TZONE_ALLOCATED(FrameTimelineAgent);
    WTF_OVERRIDE_DELETE_FOR_CHECKED_PTR(FrameTimelineAgent);
public:
    OVERRIDE_ABSTRACT_CAN_MAKE_CHECKEDPTR(CanMakeCheckedPtr);

    explicit FrameTimelineAgent(FrameAgentContext&);
    ~FrameTimelineAgent();

    // TimelineBackendDispatcherHandler
    Inspector::Protocol::ErrorStringOr<void> setAutoCaptureEnabled(bool) override;

    // InspectorInstrumentation
    // Copies of PageTimelineAgent's, as is nodeIdForRenderer; keep both in sync until the page target is removed.
    void willInvalidateLayout(const RenderObject&);
    void didScheduleLayout(const RenderElement&);
    void willLayout();
    void didLayout(const RenderElement&, const Vector<FloatQuad>&);
    void willPaint();
    void didPaint(RenderObject&, const LayoutRect&);
    void willRecalculateStyle();
    void didRecalculateStyle(Document&);
    void didScheduleStyleRecalculation(Document&);
    void didEnqueueFirstContentfulPaint();
    void didEnqueueLargestContentfulPaint(Element*, unsigned area);
    void frameWillLeaveFrameTree();

    void pageStartedAutoCapture();

private:
    bool enabled() const override;
    void internalEnable() override;
    void internalDisable() override;

    bool tracking() const override;
    void internalStart(std::optional<int>&& maxCallStackDepth) override;
    void internalStop() override;

    bool shouldToggleInstrument(Inspector::Protocol::Timeline::Instrument) const override;
    WebDebuggerAgent* debuggerAgentForProgrammaticCapture() const override;

    bool reportsRenderingFrames() const override { return true; }
    Page* renderingFramePage() const override;
    bool isPreferredRenderingFrameOwner() const override;
    bool isPausedForRenderingFrames() override;
    bool keepsRenderingFrameOnRecordStack() const override { return false; }
    bool isInFrameTree() const override;
    CheckedPtr<InspectorTimelineAgent> renderingFrameSuccessor(Page&) const override;
    Inspector::Protocol::DOM::NodeId nodeIdForCompositeDocument() const override;

    Inspector::Protocol::DOM::NodeId nodeIdForNode(Node*) const;
    Inspector::Protocol::DOM::NodeId nodeIdForDocument(Document&) const;
    Inspector::Protocol::DOM::NodeId nodeIdForRenderer(const RenderObject&) const;

    // The frame owns this agent.
    const WeakRef<LocalFrame> m_inspectedFrame;
};

} // namespace WebCore
