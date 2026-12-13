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
#include "FindMatchRectsCollector.h"

#include "DrawingArea.h"
#include "RemoteLayerTreeTransaction.h"
#include "WebPage.h"
#include <WebCore/DocumentMarkerController.h>
#include <WebCore/DocumentView.h>
#include <WebCore/GraphicsLayer.h>
#include <WebCore/LocalFrameInlines.h>
#include <WebCore/LocalFrameView.h>
#include <WebCore/Page.h>
#include <WebCore/RenderLayerCompositor.h>
#include <WebCore/RenderView.h>
#include <wtf/TZoneMallocInlines.h>

namespace WebKit {
using namespace WebCore;

WTF_MAKE_TZONE_ALLOCATED_IMPL(FindMatchRectsCollector);

FindMatchRectsCollector::FindMatchRectsCollector(WebPage& webPage)
    : m_webPage { webPage }
{
}

void FindMatchRectsCollector::setMatchRectsAreRequested(FindOverlayOwnerType ownerType, bool matchRectsAreRequested)
{
    m_ownersRequestingMatchRects.set(ownerType, matchRectsAreRequested);
    if (!m_ownersRequestingMatchRects.isEmpty())
        return;
    // Empty the match rects now so that the next find sends the rects again. The UI process may have cleared its copy.
    clearMatchRects();
    scheduleRenderingUpdateIfMatchRectsWereSent();
}

bool FindMatchRectsCollector::shouldSendMatchRects() const
{
    if (m_ownersRequestingMatchRects.isEmpty())
        return false;
    RefPtr webPage { m_webPage };
    RefPtr drawingArea { webPage ? webPage->drawingArea() : nullptr };
    return drawingArea && drawingArea->usesUIProcessFindOverlay();
}

// Converted like the subframe match rects in matchRectsInRootContentsLayer(), so layout rounds both the same way.
static IntPoint viewOriginInRootContents(LocalFrameView& rootView, FrameView& frameView)
{
    return rootView.rootViewToContents(frameView.convertToRootView(IntRect { { }, { 1, 1 } })).location();
}

// Scrolling, moving or clipping a subframe moves or clips its match rects without invalidating its marker rects, so updateMatchRectsIfNeeded() also recomputes a root's rects when these values change.
auto FindMatchRectsCollector::matchRectsFrameStates(LocalFrame& rootFrame) -> Vector<MatchRectsFrameState>
{
    Vector<MatchRectsFrameState> frameStates;
    RefPtr rootView { rootFrame.view() };
    for (Ref frame : inclusiveDescendantFrames<LocalFrame>(rootFrame)) {
        if (&frame->rootFrame() != &rootFrame)
            continue;
        RefPtr document { frame->document() };
        RefPtr frameView { frame->view() };
        bool isSubframeWithView { frame.ptr() != &rootFrame && frameView };
        frameStates.append({
            frame->frameID(),
            document ? std::optional { document->identifier() } : std::nullopt,
            isSubframeWithView ? frameView->scrollPosition() : IntPoint { },
            isSubframeWithView && rootView ? viewOriginInRootContents(*rootView, *frameView) : IntPoint { },
            isSubframeWithView ? frameView->windowToContents(frameView->windowClipRect()) : IntRect { },
        });
    }
    return frameStates;
}

static std::optional<PlatformLayerIdentifier> rootContentsLayerID(LocalFrame& rootFrame)
{
    CheckedPtr renderView { rootFrame.contentRenderer() };
    if (!renderView)
        return std::nullopt;
    RefPtr rootContentsLayer { renderView->compositor().rootContentsLayer() };
    if (!rootContentsLayer)
        return std::nullopt;
    return rootContentsLayer->primaryLayerID();
}

static Vector<FloatRect> matchRectsInRootContentsLayer(LocalFrame& rootFrame)
{
    Vector<FloatRect> matchRects;
    RefPtr rootView { rootFrame.view() };
    if (!rootView)
        return matchRects;

    for (Ref frame : inclusiveDescendantFrames<LocalFrame>(rootFrame)) {
        if (&frame->rootFrame() != &rootFrame)
            continue;
        RefPtr document { frame->document() };
        CheckedPtr markers { document ? document->markersIfExists() : nullptr };
        RefPtr frameView { frame->view() };
        if (!markers || !frameView)
            continue;

        bool isRootFrame { frame.ptr() == &rootFrame };
        for (FloatRect rect : markers->renderedRectsForMarkers(DocumentMarkerType::TextMatch, isRootFrame ? DocumentMarkerController::ShouldClipToFrame::No : DocumentMarkerController::ShouldClipToFrame::Yes)) {
            if (!isRootFrame)
                rect = rootView->rootViewToContents(frameView->contentsToRootView(inContentsSpace(enclosingIntRect(rect)))).raw();
            else if (!rootFrame.isMainFrame())
                rect = enclosingIntRect(rect);
            rect.moveBy(rootView->scrollOrigin());
            if (!rect.isEmpty() && std::isfinite(rect.x()) && std::isfinite(rect.y()) && std::isfinite(rect.width()) && std::isfinite(rect.height()))
                matchRects.append(rect);
        }
    }
    std::ranges::sort(matchRects, { }, [](const FloatRect& rect) {
        return std::tuple { rect.y(), rect.x(), rect.height(), rect.width() };
    });
    return matchRects;
}

void FindMatchRectsCollector::updateMatchRectsIfNeeded()
{
    bool shouldSend { shouldSendMatchRects() };
    if (!shouldSend && m_matchRectsByRoot.isEmpty())
        return;

    RefPtr webPage { m_webPage };
    RefPtr page { webPage ? webPage->corePage() : nullptr };
    if (!page)
        return;

    auto rootFrames { copyToVectorOf<Ref<LocalFrame>>(page->rootFrames()) };
    HashSet<FrameIdentifier> rootFrameIDs;
    for (Ref rootFrame : rootFrames)
        rootFrameIDs.add(rootFrame->frameID());

    m_matchRectsByRoot.removeIf([&](auto& entry) {
        return !rootFrameIDs.contains(entry.key);
    });

    bool needsUpdate { std::exchange(m_matchRectsNeedUpdate, false) };
    if (!shouldSend) {
        m_matchRectsByRoot.removeIf([](auto& entry) {
            return !entry.value.rootContentsLayerIDWithSentRects;
        });
        clearMatchRects();
        return;
    }

    constexpr auto maximumMatchRectCount { RemoteLayerTreeTransaction::FindOverlayData::maximumMatchRectCount };
    for (Ref rootFrame : rootFrames) {
        RefPtr rootView { rootFrame->view() };
        auto frameStates { matchRectsFrameStates(rootFrame) };
        auto addResult { m_matchRectsByRoot.add(rootFrame->frameID(), RootMatchRects { }) };
        auto& rootMatchRects { addResult.iterator->value };
        auto& visibleContentRectUsedForTruncation { rootMatchRects.visibleContentRectUsedForTruncation };
        bool truncationIsCurrent { !visibleContentRectUsedForTruncation || (rootView && rootView->visibleContentRect() == *visibleContentRectUsedForTruncation) };
        if (!needsUpdate && !addResult.isNewEntry && rootMatchRects.frameStatesUsedForRects == frameStates && truncationIsCurrent)
            continue;

        auto rects { matchRectsInRootContentsLayer(rootFrame) };
        visibleContentRectUsedForTruncation = std::nullopt;
        if (rootView && rects.size() > maximumMatchRectCount) {
            visibleContentRectUsedForTruncation = rootView->visibleContentRect();
            FloatRect visibleRect { *visibleContentRectUsedForTruncation };
            visibleRect.moveBy(rootView->scrollOrigin());
            rects = RemoteLayerTreeTransaction::FindOverlayData::nearestMatchRects(visibleRect, WTF::move(rects));
        }
        if (rects != rootMatchRects.rects) {
            rootMatchRects.rects = WTF::move(rects);
            rootMatchRects.needsSend = true;
        }
        rootMatchRects.frameStatesUsedForRects = WTF::move(frameStates);
    }
}

void FindMatchRectsCollector::clearMatchRects()
{
    m_matchRectsNeedUpdate = true;
    for (auto& rootMatchRects : borrow(m_matchRectsByRoot).values()) {
        if (rootMatchRects.rects.isEmpty())
            continue;
        rootMatchRects.rects = { };
        rootMatchRects.needsSend = true;
    }
}

// Empty match rects are sent only with a layer tree commit, and ending a request may leave nothing to repaint.
void FindMatchRectsCollector::scheduleRenderingUpdateIfMatchRectsWereSent()
{
    RefPtr webPage { m_webPage };
    RefPtr page { webPage ? webPage->corePage() : nullptr };
    if (!page)
        return;

    for (auto& rootMatchRects : borrow(m_matchRectsByRoot).values()) {
        if (rootMatchRects.rootContentsLayerIDWithSentRects) {
            page->scheduleRenderingUpdate(RenderingUpdateStep::LayerFlush);
            return;
        }
    }
}

void FindMatchRectsCollector::willCommitLayerTree(RemoteLayerTreeTransaction& transaction, LocalFrame& rootFrame)
{
    auto iterator { m_matchRectsByRoot.find(rootFrame.frameID()) };
    if (iterator == m_matchRectsByRoot.end())
        return;

    auto& rootMatchRects { iterator->value };
    auto layerID { rootContentsLayerID(rootFrame) };
    if (!rootMatchRects.rects.isEmpty() && layerID) {
        if (!rootMatchRects.needsSend && rootMatchRects.rootContentsLayerIDWithSentRects == *layerID)
            return;
        transaction.setFindOverlayData({ *layerID, rootMatchRects.rects });
        rootMatchRects.rootContentsLayerIDWithSentRects = *layerID;
        rootMatchRects.needsSend = false;
        return;
    }

    if (!rootMatchRects.rootContentsLayerIDWithSentRects)
        return;
    transaction.setFindOverlayData({ layerID.value_or(*rootMatchRects.rootContentsLayerIDWithSentRects), { } });
    rootMatchRects.rootContentsLayerIDWithSentRects = std::nullopt;
    rootMatchRects.needsSend = !rootMatchRects.rects.isEmpty();
}

} // namespace WebKit

