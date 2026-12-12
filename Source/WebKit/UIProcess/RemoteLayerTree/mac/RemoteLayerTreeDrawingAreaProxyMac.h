/*
 * Copyright (C) 2022-2025 Apple Inc. All rights reserved.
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

#pragma once

#include "RemoteLayerTreeDrawingAreaProxy.h"

#if PLATFORM(MAC)

#include "DisplayLinkObserverID.h"
#include "RemoteLayerTreeFindOverlay.h"
#include <WebCore/AnimationFrameRate.h>

namespace WebKit {

class DisplayLink;
class RemoteLayerTreeDisplayLinkClient;
class RemoteLayerTreeTransaction;
class RemoteScrollingCoordinatorProxy;
class RemoteScrollingCoordinatorTransaction;
class WebProcessPool;

class RemoteLayerTreeDrawingAreaProxyMac final : public RemoteLayerTreeDrawingAreaProxy {
friend class RemoteScrollingCoordinatorProxyMac;
    WTF_MAKE_TZONE_ALLOCATED(RemoteLayerTreeDrawingAreaProxyMac);
    WTF_MAKE_NONCOPYABLE(RemoteLayerTreeDrawingAreaProxyMac);
    WTF_OVERRIDE_DELETE_FOR_CHECKED_PTR(RemoteLayerTreeDrawingAreaProxyMac);
public:
    static Ref<RemoteLayerTreeDrawingAreaProxyMac> create(WebPageProxy&, WebProcessProxy&);
    ~RemoteLayerTreeDrawingAreaProxyMac();

    void didRefreshDisplay() override;

    DisplayLink& displayLink();
    DisplayLink* existingDisplayLink();

    NODELETE void updateZoomTransactionID();
    std::optional<WebCore::PlatformLayerIdentifier> pageScalingLayerID() { return m_pageScalingLayerID.asOptional(); }
    std::optional<WebCore::PlatformLayerIdentifier> pageScrollingLayerID() { return m_pageScrollingLayerID.asOptional(); }
    std::optional<WebCore::PlatformLayerIdentifier> scrolledContentsLayerID() const { return m_scrolledContentsLayerID.asOptional(); }
    std::optional<WebCore::PlatformLayerIdentifier> mainFrameClipLayerID() const { return m_mainFrameClipLayerID.asOptional(); }

    // The zoom override currently installed on the scrolled-contents layer, empty when there is none
    String delegatedZoomOverrideAsTextForTesting() const;

    bool isChangingPageScale() const { return m_transientZoomScale || m_delegatedZoomCommittedScale; }

    void findOverlayStatisticsForTesting(CompletionHandler<void(RemoteLayerTreeFindOverlay::Statistics&&)>&&);
    Vector<WebCore::FloatRect> findOverlayHoleRectsForTesting() const;
    void setFindOverlayHoldsTilePaintsForTesting(bool);

private:
    RemoteLayerTreeDrawingAreaProxyMac(WebPageProxy&, WebProcessProxy&);

    WebCore::DelegatedScrollingMode delegatedScrollingMode() const override;
    Ref<RemoteScrollingCoordinatorProxy> createScrollingCoordinatorProxy() const override;

    bool isRemoteLayerTreeDrawingAreaProxyMac() const override { return true; }

    void layoutBannerLayers(const RemoteLayerTreeTransaction&);

    void didCommitLayerTree(IPC::Connection&, const RemoteLayerTreeTransaction&, const RemoteScrollingCoordinatorTransaction&, const std::optional<MainFrameData>&, const TransactionID&) override;

    void willAdjustTransientZoomForGesture() override;
    void adjustTransientZoom(double, WebCore::FloatPoint originInLayerForPageScale, WebCore::FloatPoint originInVisibleRect) override;
    void commitTransientZoom(double, WebCore::FloatPoint, std::optional<WebCore::FloatPoint>) override;
    std::optional<double> committedTransientZoomScale() const override { return usesDelegatedPageScaling() ? m_delegatedZoomCommittedScale : m_committedTransientZoomScale; }
    void pageScaleWillChangeOutsideOfZoomGesture() final;

    void sendCommitTransientZoom(double, WebCore::FloatPoint, std::optional<WebCore::ScrollingNodeID>);

    void applyTransientZoomToLayer();
    void removeTransientZoomFromLayer();

    // With unified zoom the UI process owns the page scale and applies it below the scrolling layers, so the
    // viewport clip stays a fixed size and the scrolling tree keeps working in unscaled content coordinates.
    bool usesDelegatedPageScaling() const;
    // While a zoom override is installed on the scrolled-contents layer we own both its transform and its
    // position, so the property applier has to leave them alone.
    bool ownsTransformOfLayer(WebCore::PlatformLayerIdentifier) const final;
    bool ownsPositionOfLayer(WebCore::PlatformLayerIdentifier) const final;
    // The transform here is a pure scale, so there's no originInLayerForPageScale; the gesture origin is
    // anchored by the scroll position instead.
    void applyDelegatedZoomToLayer(double scale, WebCore::FloatPoint originInVisibleRect);
    void animateDelegatedZoomSnapBack(double fromScale, WebCore::FloatPoint fromLayerPosition, double toScale, WebCore::FloatPoint originInVisibleRect);
    void didFinishDelegatedZoomSnapBack();
    bool hasDelegatedZoomSnapAnimation() const;
    void endDelegatedZoomSnapBack(double scaleToApply);
    void constrainDelegatedScrollPositionToViewSize();
    std::optional<WebCore::FloatPoint> unconstrainedScrollPositionAnchoringGestureOrigin(double scale, WebCore::FloatPoint originInVisibleRect) const;
    bool viewSizesToContent() const;
    void willBeginDelegatedMagnification();
    void didCommitDelegatedMagnification();
    void deliverMagnificationEnd(double scale, WebCore::FloatPoint scrollPosition, WebCore::FloatSize contentSize, WebCore::FloatSize scrollPastDocument);
    void deliverMagnificationEndAwaitingSnapBack();
    void easeBackScrollPastDocumentHeldAfterHold();
    void sendVisibleContentRectUpdateAfterSnapBack();
    void dropVisibleContentRectUpdateAfterSnapBack();
    void cancelDelegatedZoomCommit();
    void reassertDelegatedZoom(double scaleToApply);
    void removeDelegatedZoomFromLayer();
    void commitDelegatedZoom(double scale, WebCore::FloatPoint originInVisibleRect);

    // The scroll position that keeps content under the gesture origin from moving at this scale. The zoom
    // transform sits above the scroll offset, so anchoring is done by scrolling, like UIScrollView does.
    WebCore::FloatPoint scrollPositionAnchoringGestureOrigin(double scale, WebCore::FloatPoint originInVisibleRect) const;

    // The unobscured viewport in view coordinates
    WebCore::FloatSize unobscuredViewportSize() const;

    // Clamps to what the document can reach at this scale
    WebCore::FloatPoint constrainScrollPositionForScale(double scale, WebCore::FloatPoint scrollPosition) const;

    WebCore::FloatPoint scrollPositionConstrainedToDocument(double scale, WebCore::FloatPoint scrollPosition) const;

    // The scrolled-contents layer position the scrolling thread would write for this scale and scroll position.
    WebCore::FloatPoint scrolledContentsLayerPositionForScale(double scale, WebCore::FloatPoint scrollPosition) const;

    bool uiProcessOwnsScrolledContentsLayerPosition() const;

    enum class IsStableState : bool { No, Yes };
    void sendVisibleContentRectUpdate(double scale, IsStableState);
    void adjustLayersForLayoutViewportAwaitingLayout();

    // Scrolling has to refresh the web process's layout viewport override, or fixed and sticky layers stay placed
    // against the rect from the last zoom. iOS does this from -[WKContentView didUpdateVisibleRect:].
    void updateLayoutViewportForScroll(IsStableState);

    void reassertLayoutViewportAfterCommit();

    void scheduleDisplayRefreshCallbacks() override;
    void pauseDisplayRefreshCallbacks() override;
    void setPreferredFramesPerSecond(IPC::Connection&, WebCore::FramesPerSecond) override;
    void windowScreenDidChange(WebCore::PlatformDisplayID) override;
    void displayNominalFramesPerSecondDidChange() override;
    std::optional<WebCore::FramesPerSecond> displayNominalFramesPerSecond() override;
    bool displayLinkWantsHighFrameRateForTesting() const override;

    void dispatchSetObscuredContentInsets() override;
    void viewSizeDidChange() override;

    void colorSpaceDidChange() override;

    void viewIsBecomingVisible() final;
    void viewIsBecomingInvisible() final;
    void didHideContentUntilUpdate() final;

    bool usesUIProcessFindOverlay() const final;
    void showFindOverlay() final;
    void hideFindOverlay() final;
    void clearFindOverlayMatchRectsInProcess(WebCore::ProcessIdentifier) final;
    void didUpdateLayerTreeWithMainFrameData(const MainFrameData&) final;
    void layerTreeDidChangeOutsideCommit() final;

    void didChangeViewExposedRect() override;

    void removeObserver(std::optional<DisplayLinkObserverID>&);

    WTF::MachSendRight createFence() override;

    std::optional<WebCore::PlatformDisplayID> m_displayID; // Would be nice to make this non-optional, and ensure we always get one on creation.
    std::optional<WebCore::FramesPerSecond> m_displayNominalFramesPerSecond;
    WebCore::FramesPerSecond m_clientPreferredFramesPerSecond { WebCore::FullSpeedFramesPerSecond };

    std::optional<DisplayLinkObserverID> m_displayRefreshObserverID;
    std::optional<DisplayLinkObserverID> m_fullSpeedUpdateObserverID;
    const Ref<RemoteLayerTreeDisplayLinkClient> m_displayLinkClient;
    const WeakPtr<WebProcessPool> m_processPool;

    Markable<WebCore::PlatformLayerIdentifier> m_pageScalingLayerID;
    Markable<WebCore::PlatformLayerIdentifier> m_pageScrollingLayerID;
    Markable<WebCore::PlatformLayerIdentifier> m_scrolledContentsLayerID;
    Markable<WebCore::PlatformLayerIdentifier> m_mainFrameClipLayerID;

    bool m_shouldLogNextObserverChange { false };
    bool m_shouldLogNextDisplayRefresh { false };

    std::optional<WebCore::ScrollbarStyle> m_scrollbarStyle;
    // The space non-overlay scrollbars take from the view, from the last commit made for the current view size.
    WebCore::FloatSize m_scrollbarIntrusion;

    std::optional<TransactionID> m_transactionIDAfterEndingTransientZoom;
    std::optional<double> m_transientZoomScale;
    std::optional<double> m_committedTransientZoomScale;
    std::optional<WebCore::FloatPoint> m_transientZoomOriginInLayerForPageScale;
    std::optional<WebCore::FloatPoint> m_transientZoomOriginInVisibleRect;

    // The gesture origin, kept so later commits can recompute the scroll position anchoring it. The scale comes
    // from each commit's MainFrameData::pageScaleFactor.
    std::optional<WebCore::FloatPoint> m_delegatedZoomOriginInVisibleRect;

    // Captured when a zoom gesture begins, to keep the content under the initial origin under the current one:
    // newScroll = initialScroll + initialOrigin / initialScale - origin / scale.
    std::optional<double> m_delegatedZoomInitialScale;
    WebCore::FloatPoint m_delegatedZoomInitialScrollPosition;
    WebCore::FloatPoint m_delegatedZoomInitialOriginInVisibleRect;

    // Where the commit in progress was told to land, in unscaled content coordinates. Only zooms that pick their
    // own destination up front, like smart magnify, set it; a gesture has an origin to anchor instead, so this
    // stays empty and scrollPositionAnchoringGestureOrigin() does the work.
    std::optional<WebCore::FloatPoint> m_delegatedZoomTargetScrollPosition;

    // Set while sendVisibleContentRectUpdate() holds the scrolling tree lock. The tree calls back into
    // updateLayoutViewportForScroll() from under the lock, where reading the tree again would deadlock.
    bool m_isSendingVisibleContentRectUpdate { false };
    bool m_isInDelegatedMagnification { false };
    struct MagnificationEnd {
        double scale { 1 };
        WebCore::FloatPoint scrollPosition;
        WebCore::FloatSize contentSize;
        WebCore::FloatSize scrollPastDocument;
    };
    std::optional<MagnificationEnd> m_magnificationEndAwaitingSnapBack;
    bool m_delegatedZoomSnapBackChangesScale { false };
    WebCore::FloatSize m_delegatedZoomScrollPastDocumentAtCommit;
    WebCore::FloatSize m_delegatedZoomScrollPastDocumentHeld;

    std::optional<WebCore::FloatSize> m_viewportSizeForLastVisibleContentRectUpdate;

    // The scale committed at the end of a gesture, held until the web process has drawn at it. Commits still in
    // flight carry the old pageScaleFactor, and applying those would step the scale backwards.
    std::optional<double> m_delegatedZoomCommittedScale;
    std::optional<WebCore::FloatPoint> m_delegatedZoomCommittedScrollPosition;
    WebCore::FloatPoint m_delegatedZoomCommittedTreeScrollPosition;
    // The scale installed on the scrolled-contents layer as a transform override. ownsTransformOfLayer() uses
    // this to tell whether an override exists.
    std::optional<double> m_delegatedZoomAppliedScale;
    std::optional<WebCore::FloatPoint> m_delegatedZoomAppliedLayerPosition;
    unsigned m_commitsSinceCommittingDelegatedZoom { 0 };
    double m_pageScaleFactorFromLastCommit { 1 };
    // In case the presentation update callback never arrives. Deliberately generous, since releasing the scale
    // too early is the bug we're guarding against.
    static constexpr unsigned maxCommitsToHoldDelegatedZoomScale { 60 };

    struct VisibleContentRectUpdateAfterSnapBack {
        double scale { 1 };
        WebCore::FloatPoint scrollPosition;
        WebCore::FloatPoint treeScrollPositionWhenCommitted;
        std::optional<WebCore::ScrollingNodeID> rootScrollingNodeID;
    };
    std::optional<VisibleContentRectUpdateAfterSnapBack> m_visibleContentRectUpdateAfterSnapBack;

    // The first commit that can reflect the layout viewport we sent. This is tracked in the UI process rather
    // than reported by the web process, since commit transaction IDs are validated as they arrive.
    std::optional<TransactionID> m_layoutViewportUpdateAwaitingLayout;

    const UniqueRef<RemoteLayerTreeFindOverlay> m_findOverlay;
};

} // namespace WebKit

SPECIALIZE_TYPE_TRAITS_BEGIN(WebKit::RemoteLayerTreeDrawingAreaProxyMac)
    static bool isType(const WebKit::DrawingAreaProxy& proxy) { return proxy.isRemoteLayerTreeDrawingAreaProxyMac(); }
SPECIALIZE_TYPE_TRAITS_END()

#endif // #if PLATFORM(MAC)
