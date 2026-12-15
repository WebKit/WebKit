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
#include <CoreGraphics/CoreGraphics.h>
#include <WebCore/DocumentMarkerController.h>
#include <WebCore/DocumentView.h>
#include <WebCore/GraphicsLayer.h>
#include <WebCore/LocalFrameInlines.h>
#include <WebCore/LocalFrameView.h>
#include <WebCore/NativeImage.h>
#include <WebCore/Page.h>
#include <WebCore/RenderLayerCompositor.h>
#include <WebCore/RenderView.h>
#include <WebCore/TextIndicator.h>
#include <wtf/Borrow.h>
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
#if PLATFORM(IOS_FAMILY)
    for (auto ownerType : { FindOverlayOwnerType::FindController, FindOverlayOwnerType::WebFoundTextRangeController }) {
        sentTextIndicators(ownerType).removeIf([&](auto& entry) {
            return !rootFrameIDs.contains(entry.key);
        });
    }
#endif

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

#if PLATFORM(IOS_FAMILY)

// TextIndicator rects are in main frame view coordinates, and match rects are in the root frame's root contents layer.
std::optional<RemoteLayerTreeTransaction::FindOverlayTextIndicator> FindMatchRectsCollector::mapTextIndicatorForFindOverlay(const TextIndicator& textIndicator, LocalFrame& rootFrame)
{
    RefPtr contentImage { textIndicator.contentImage() };
    RefPtr rootFrameView { rootFrame.view() };
    if (!contentImage || !rootFrameView)
        return std::nullopt;

    FloatRect textBoundingRectInMainFrameViewCoordinates { textIndicator.textBoundingRectInRootViewCoordinates() };
    FloatRect textBoundingRectInRootFrameContentsCoordinates { rootFrameView->rootViewToContentsAcrossIsolatedFrames(textBoundingRectInMainFrameViewCoordinates) };
    FloatSize mainFrameViewToRootFrameContentsScale { 1, 1 };
    if (!textBoundingRectInMainFrameViewCoordinates.isEmpty())
        mainFrameViewToRootFrameContentsScale = textBoundingRectInRootFrameContentsCoordinates.size() / textBoundingRectInMainFrameViewCoordinates.size();
    float smallerScale { std::min(mainFrameViewToRootFrameContentsScale.width(), mainFrameViewToRootFrameContentsScale.height()) };
    if (!(smallerScale > 0))
        return std::nullopt;

    auto textRects { textIndicator.textRectsInBoundingRectCoordinates().map([&](auto rect) {
        rect.scale(mainFrameViewToRootFrameContentsScale.width(), mainFrameViewToRootFrameContentsScale.height());
        return rect;
    }) };
    FloatRect textBoundingRectInRootContentsLayerCoordinates { textBoundingRectInRootFrameContentsCoordinates };
    textBoundingRectInRootContentsLayerCoordinates.moveBy(rootFrameView->scrollOrigin());
    // The content image keeps its pixels, so a CSS transform that scales the frame changes the image's scale factor.
    return RemoteLayerTreeTransaction::FindOverlayTextIndicator { textBoundingRectInRootContentsLayerCoordinates, WTF::move(textRects), textIndicator.contentImageScaleFactor() / smallerScale, WTF::move(contentImage) };
}

bool FindMatchRectsCollector::SentTextIndicator::operator==(const SentTextIndicator& other) const
{
    return rootContentsLayerID == other.rootContentsLayerID && textBoundingRect == other.textBoundingRect && textRectsInBoundingRectCoordinates == other.textRectsInBoundingRectCoordinates
        && contentImageScaleFactor == other.contentImageScaleFactor && contentImageSize == other.contentImageSize
        && contentImagePixels && other.contentImagePixels && CFEqual(contentImagePixels, other.contentImagePixels);
}

static void setTextIndicator(RemoteLayerTreeTransaction& transaction, FindOverlayOwnerType ownerType, RemoteLayerTreeTransaction::FindOverlayTextIndicator&& textIndicator)
{
    if (ownerType == FindOverlayOwnerType::FindController)
        transaction.setFindControllerTextIndicator(WTF::move(textIndicator));
    else
        transaction.setFindSessionTextIndicator(WTF::move(textIndicator));
}

// The pixels are compared because a new TextIndicator is made in every rendering update.
void FindMatchRectsCollector::sendTextIndicatorIfChanged(FindOverlayOwnerType ownerType, RemoteLayerTreeTransaction& transaction, LocalFrame& rootFrame, RefPtr<TextIndicator>&& textIndicator)
{
    auto findOverlayTextIndicator { textIndicator ? mapTextIndicatorForFindOverlay(*textIndicator, rootFrame) : std::nullopt };
    auto rootFrameID { rootFrame.frameID() };
    auto& sentIndicators { sentTextIndicators(ownerType) };
    RefPtr contentImage { findOverlayTextIndicator ? findOverlayTextIndicator->contentImage : nullptr };
    RetainPtr platformImage { contentImage ? contentImage->platformImage() : nullptr };
    auto layerID { rootContentsLayerID(rootFrame) };
    if (!platformImage || !layerID || findOverlayTextIndicator->textRectsInBoundingRectCoordinates.size() > RemoteLayerTreeTransaction::FindOverlayTextIndicator::maximumTextRectCount) {
        if (sentIndicators.remove(rootFrameID))
            setTextIndicator(transaction, ownerType, { });
        return;
    }

    SentTextIndicator sentTextIndicator {
        *layerID,
        findOverlayTextIndicator->textBoundingRect,
        findOverlayTextIndicator->textRectsInBoundingRectCoordinates,
        findOverlayTextIndicator->contentImageScaleFactor,
        contentImage->size(),
        adoptCF(CGDataProviderCopyData(protect(CGImageGetDataProvider(platformImage)))),
    };
    auto iterator { sentIndicators.find(rootFrameID) };
    if (iterator != sentIndicators.end() && !iterator->value.needsSend && iterator->value == sentTextIndicator)
        return;

    sentIndicators.set(rootFrameID, WTF::move(sentTextIndicator));
    findOverlayTextIndicator->rootContentsLayerID = *layerID;
    setTextIndicator(transaction, ownerType, WTF::move(*findOverlayTextIndicator));
}

// The UI process may have removed its copy, so the text indicator is sent again even when unchanged.
void FindMatchRectsCollector::setTextIndicatorsNeedUpdate(FindOverlayOwnerType ownerType)
{
    auto& sentIndicators { sentTextIndicators(ownerType) };
    if (sentIndicators.isEmpty())
        return;

    for (auto& sentTextIndicator : borrow(sentIndicators).values())
        sentTextIndicator.needsSend = true;
    RefPtr webPage { m_webPage };
    if (RefPtr page { webPage ? webPage->corePage() : nullptr })
        page->scheduleRenderingUpdate(RenderingUpdateStep::LayerFlush);
}

#endif // PLATFORM(IOS_FAMILY)

} // namespace WebKit

