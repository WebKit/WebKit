/*
 * Copyright (C) 2014-2023 Apple Inc. All rights reserved.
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

#if ENABLE(UI_SIDE_COMPOSITING)

#include "MessageReceiver.h"
#include "RemoteScrollingCoordinator.h"
#include "RemoteScrollingTree.h"
#include "RemoteScrollingUIState.h"
#include <WebCore/PlatformLayer.h>
#include <WebCore/PlatformLayerIdentifier.h>
#include <WebCore/ScrollSnapOffsetsInfo.h>
#include <WebCore/WheelEventTestMonitor.h>
#include <wtf/Noncopyable.h>
#include <wtf/RefCounted.h>
#include <wtf/RefPtr.h>
#include <wtf/TZoneMalloc.h>
#include <wtf/WeakPtr.h>

#if ENABLE(THREADED_ANIMATIONS)
#include "RemoteMonotonicTimeline.h"
#endif

OBJC_CLASS UIScrollView;

namespace WebCore {
class FloatPoint;
class PlatformWheelEvent;
}

namespace WebKit {

class NativeWebWheelEvent;
class RemoteLayerTreeHost;
class RemoteLayerTreeNode;
class RemoteScrollingCoordinatorTransaction;
class RemoteScrollingTree;
class WebPageProxy;
class WebWheelEvent;

#if ENABLE(THREADED_ANIMATIONS)
class RemoteAnimationStack;
class RemoteAnimationTimeline;
#endif

class RemoteScrollingCoordinatorProxy : public RefCounted<RemoteScrollingCoordinatorProxy>, public CanMakeWeakPtr<RemoteScrollingCoordinatorProxy> {
    WTF_MAKE_TZONE_ALLOCATED(RemoteScrollingCoordinatorProxy);
    WTF_MAKE_NONCOPYABLE(RemoteScrollingCoordinatorProxy);
public:
    virtual ~RemoteScrollingCoordinatorProxy();

    virtual void invalidate();
    
    constexpr bool isRemoteScrollingCoordinatorProxyIOS() const
    {
#if PLATFORM(IOS_FAMILY)
        return true;
#else
        return false;
#endif
    }

    constexpr bool isRemoteScrollingCoordinatorProxyMac() const
    {
#if PLATFORM(MAC)
        return true;
#else
        return false;
#endif
    }

    // Inform the web process that the scroll position changed (called from the scrolling tree)
    virtual WebCore::RequestsScrollHandling scrollingTreeNodeRequestsScroll(WebCore::ScrollingNodeID, const WebCore::RequestedScrollData&);
    virtual bool scrollingTreeNodeRequestsKeyboardScroll(WebCore::ScrollingNodeID, const WebCore::RequestedKeyboardScrollData&);

    void scrollingThreadAddedPendingUpdate();

    WebCore::TrackingType eventTrackingTypeForPoint(WebCore::EventTrackingRegions::EventType, WebCore::IntPoint) const;

    WebCore::RectEdges<bool> pinnedStateIncludingAncestorsAtPoint(WebCore::FloatPoint);
    bool isPointInScrollbar(WebCore::FloatPoint);

    // Called externally when native views move around.
    virtual void viewportChangedViaDelegatedScrolling(const WebCore::FloatPoint& scrollPosition, const WebCore::FloatRect& layoutViewport, double scale, WebCore::DeferViewportConstrainedLayerRepositioning = WebCore::DeferViewportConstrainedLayerRepositioning::No);

    virtual void applyScrollingTreeLayerPositionsAfterCommit();
    virtual void flushMainThreadTransactionIfNeeded() { }

    void currentSnapPointIndicesDidChange(WebCore::ScrollingNodeID, std::optional<unsigned> horizontal, std::optional<unsigned> vertical);

    virtual void cacheWheelEventScrollingAccelerationCurve(const NativeWebWheelEvent&) { }
    virtual void handleWheelEvent(Ref<WebWheelEvent>&&, WebCore::RectEdges<WebCore::RubberBandingBehavior> rubberBandableEdges);
    void continueWheelEventHandling(Ref<WebWheelEvent>&&, WebCore::WheelEventHandlingResult);
    virtual void wheelEventHandlingCompleted(const WebCore::PlatformWheelEvent&, std::optional<WebCore::FrameIdentifier> /* defaultHandlingFrameID */, std::optional<WebCore::ScrollingNodeID>, std::optional<WebCore::WheelScrollGestureState>, bool /* wasHandled */) { }

    virtual WebCore::PlatformWheelEvent filteredWheelEvent(const WebCore::PlatformWheelEvent& wheelEvent) { return wheelEvent; }

    std::optional<WebCore::ScrollingNodeID> rootScrollingNodeID() const;

    NODELETE const RemoteLayerTreeHost* layerTreeHost() const;
    NODELETE WebPageProxy& webPageProxy() const;

    virtual void stickyScrollingTreeNodeBeganSticking(WebCore::ScrollingNodeID);
#if ENABLE(OVERLAY_REGIONS_REMOTE_EFFECT)
    virtual void stickyScrollingTreeNodeEndedSticking(WebCore::ScrollingNodeID) { };
    virtual void scrollingTreeNodeWillBeRemoved(WebCore::ScrollingNodeID) { };
#endif

    WebCore::ScrollRequestData commitScrollingTreeState(IPC::Connection&, const RemoteScrollingCoordinatorTransaction&, std::optional<WebCore::LayerHostingContextIdentifier> = std::nullopt);
    void adjustMainFrameDelegatedScrollPosition(WebCore::ScrollRequestData&&);

    bool hasFixedOrSticky() const;
    bool hasScrollableMainFrame() const;
    bool hasScrollableOrZoomedMainFrame() const;

    WebCore::ScrollbarWidth mainFrameScrollbarWidth() const;
    std::optional<WebCore::ScrollbarColor> mainFrameScrollbarColor() const;

    WebCore::OverscrollBehavior mainFrameHorizontalOverscrollBehavior() const;
    WebCore::OverscrollBehavior mainFrameVerticalOverscrollBehavior() const;

    WebCore::ScrollAxisLock mainFrameScrollAxisLock() const;

    virtual void scrollingTreeNodeWillStartPanGesture(WebCore::ScrollingNodeID) { }
    virtual void scrollingTreeNodeWillStartScroll(WebCore::ScrollingNodeID) { }
    virtual void scrollingTreeNodeDidScroll(WebCore::ScrollingNodeID) { }
    virtual void scrollingTreeNodeDidEndScroll(WebCore::ScrollingNodeID) { }
    virtual void clearNodesWithUserScrollInProgress() { }
    virtual void hasNodeWithAnimatedScrollChanged(bool) { }
    virtual void setRootNodeIsInUserScroll(bool) { }
    virtual void setRubberBandingInProgressForNode(WebCore::ScrollingNodeID, bool isRubberBanding) { }

    // The main frame's scroll position changed in the UI-process tree. Platforms where the UI process owns the
    // layout viewport have to refresh it, since it's derived from the scroll position.
    virtual void mainFrameScrollPositionDidChange() { }

    virtual void scrollingTreeNodeDidBeginScrollSnapping(WebCore::ScrollingNodeID) { }
    virtual void scrollingTreeNodeDidEndScrollSnapping(WebCore::ScrollingNodeID) { }
    
    virtual void willCommitLayerAndScrollingTrees() { }
    virtual void didCommitLayerAndScrollingTrees() { }

#if ENABLE(OVERLAY_REGIONS_IN_EVENT_REGION)
    virtual void updateOverlayRegions(const Vector<WebCore::PlatformLayerIdentifier>& destroyedLayers = { }) { }
    virtual void overlayRegionsEnabledChanged() { }
#endif

#if ENABLE(THREADED_ANIMATIONS)
    virtual void animationsWereAddedToNode(RemoteLayerTreeNode&) { }
    virtual void animationsWereRemovedFromNode(RemoteLayerTreeNode&) { }
    virtual void updateTimelinesRegistration(WebCore::ProcessIdentifier, const WebCore::AcceleratedTimelinesUpdate&, MonotonicTime) { }
    virtual void removeTimelines(WebCore::ProcessIdentifier) { };
    virtual RefPtr<const RemoteAnimationTimeline> timeline(const TimelineID&) const { return nullptr; }
    virtual void progressBasedTimelinesWereUpdatedForNode(const WebCore::ScrollingTreeScrollingNode&) { }
    virtual String animationStackJSONForNodeWithIDForTesting(WebCore::PlatformLayerIdentifier) const { return emptyString(); }
    virtual HashSet<Ref<RemoteProgressBasedTimeline>> timelinesForScrollingNodeIDForTesting(WebCore::ScrollingNodeID) const { return { }; }
    virtual HashSet<Ref<RemoteMonotonicTimeline>> monotonicTimelinesForProcessForTesting(WebCore::ProcessIdentifier) const { return { }; }
    virtual bool monotonicAnimationsWantHighFrameRate() const { return false; }
    virtual bool hasVisibleMonotonicAnimations() const { return false; }
    virtual void setAnimatedContentVisibilityNeedsUpdate() { }
    virtual void updateAnimatedContentVisibilityIfNeeded() { }
#endif

    String scrollingTreeAsText() const;
    String scrollingTreeIncludingNodeIDsAsText() const;
    float rubberbandHyperbolicCoefficientForTesting() const;

    void resetStateAfterProcessExited();

    virtual void displayDidRefresh(WebCore::PlatformDisplayID);
    NODELETE void reportExposedUnfilledArea(MonotonicTime, unsigned unfilledArea);
    void reportSynchronousScrollingReasonsChanged(MonotonicTime, OptionSet<WebCore::SynchronousScrollingReason>);
    void reportFilledVisibleFreshTile(MonotonicTime, unsigned);
    NODELETE bool scrollingPerformanceTestingEnabled() const;
    
    void receivedWheelEventWithPhases(WebCore::PlatformWheelEventPhase phase, WebCore::PlatformWheelEventPhase momentumPhase);
    void deferWheelEventTestCompletionForReason(std::optional<WebCore::ScrollingNodeID>, WebCore::WheelEventTestMonitor::DeferReason);
    void removeWheelEventTestCompletionDeferralForReason(std::optional<WebCore::ScrollingNodeID>, WebCore::WheelEventTestMonitor::DeferReason);

    virtual void windowScreenWillChange() { }
    virtual void windowScreenDidChange(WebCore::PlatformDisplayID, std::optional<WebCore::FramesPerSecond>) { }

    WebCore::FloatBoxExtent obscuredContentInsets() const;
#if HAVE(NSREFRESHCONTROLLER)
    void setTopScrollStretchForRefreshController(float);
    void setRefreshControllerSnappingThreshold(float);
    void setHasRefreshController(bool);
#endif
    WebCore::FloatPoint currentMainFrameScrollPosition() const;
    WebCore::FloatRect computeVisibleContentRect();
    WebCore::IntPoint scrollOrigin() const;
    int headerHeight() const;
    int footerHeight() const;
    float mainFrameScaleFactor() const;
    // Syncs the UI-process-owned page scale into the scrolling tree when we aren't sending a delegated
    // viewport update, e.g. after a navigation resets the scale.
    void setDelegatedPageScaleFactor(float);
    WebCore::FloatSize totalContentsSize() const;
    WebCore::FloatSize sizeForVisibleContent() const;
    bool isCommittingScrollingTreeState() const;

    void viewWillStartLiveResize();
    void viewWillEndLiveResize();
    void viewSizeDidChange();
    String scrollbarStateForScrollingNodeID(std::optional<WebCore::ScrollingNodeID>, bool isVertical);
    bool overlayScrollbarsEnabled();

    void sendScrollingTreeNodeUpdate();
    
    void scrollingTreeNodeScrollbarVisibilityDidChange(WebCore::ScrollingNodeID, WebCore::ScrollbarOrientation, bool);
    void scrollingTreeNodeScrollbarMinimumThumbLengthDidChange(WebCore::ScrollingNodeID, WebCore::ScrollbarOrientation, int);
    void requestFullScrollingTreeCommitForFrame(WebCore::FrameIdentifier);
    void removeHostedSubtreesFromProcess(WebCore::ProcessIdentifier);
    void receivedLastScrollingTreeNodeUpdateReply();
    NODELETE bool isMonitoringWheelEvents();

    void establishLayerTreeScrollingRelations(IPC::Connection&);

    Lock& scrollingTreeLock() const LIFETIME_BOUND WTF_RETURNS_LOCK(m_scrollingTree->treeLock());

protected:
    explicit RemoteScrollingCoordinatorProxy(WebPageProxy&);

    RemoteScrollingTree& scrollingTree() const LIFETIME_BOUND { return m_scrollingTree.get(); }

    virtual void connectStateNodeLayers(WebCore::ScrollingStateTree&, const RemoteLayerTreeHost&) = 0;

    virtual void didReceiveWheelEvent(bool /* wasHandled */) { }

    void sendUIStateChangedIfNecessary();

private:
    void respondToScrollRequestsInDiscardedCommit(const WebCore::ScrollingStateTree&, WebCore::FrameIdentifier);

    WeakRef<WebPageProxy> m_webPageProxy;
    const Ref<RemoteScrollingTree> m_scrollingTree;
    HashSet<WebCore::FrameIdentifier> m_framesAwaitingFullScrollingTreeCommit;

protected:
    WebCore::ScrollRequestData m_scrollRequestData;
    RemoteScrollingUIState m_uiState;
    bool m_waitingForDidScrollReply { false };
    bool m_isInvalidated { false };
    HashSet<WebCore::PlatformLayerIdentifier> m_layersWithScrollingRelations;
};

} // namespace WebKit

#define SPECIALIZE_TYPE_TRAITS_REMOTE_SCROLLING_COORDINATOR_PROXY(ToValueTypeName, predicate) \
SPECIALIZE_TYPE_TRAITS_BEGIN(WebKit::ToValueTypeName) \
    static bool isType(const WebKit::RemoteScrollingCoordinatorProxy& scrollingCoordinatorProxy) { return scrollingCoordinatorProxy.predicate; } \
SPECIALIZE_TYPE_TRAITS_END()

#endif // ENABLE(UI_SIDE_COMPOSITING)
