/*
 * Copyright (C) 2023 Apple Inc. All rights reserved.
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

#if PLATFORM(MAC)

#include "DisplayLinkObserverID.h"
#include "MomentumEventDispatcher.h"
#include "NativeWebWheelEvent.h"
#include <WebCore/PlatformLayerIdentifier.h>
#include <WebCore/ProcessQualified.h>
#include <pal/HysteresisActivity.h>
#include <wtf/Condition.h>
#include <wtf/Deque.h>
#include <wtf/HashMap.h>
#include <wtf/Lock.h>
#include <wtf/RunLoop.h>
#include <wtf/TZoneMalloc.h>
#include <wtf/ThreadSafeWeakPtr.h>
#include <wtf/threads/BinarySemaphore.h>

#if ENABLE(THREADED_ANIMATIONS)
#include "RemoteAnimationStack.h"
#include "RemoteAnimationVisibility.h"
#include "RemoteMonotonicTimelineRegistry.h"
#endif

namespace WebCore {
#if ENABLE(THREADED_ANIMATIONS)
class AcceleratedTimeline;
#endif
class PlatformWheelEvent;
class WheelEventDeltaFilter;
struct FrameIdentifierType;
struct WheelEventHandlingResult;
struct ScrollingNodeIDType;
using FrameIdentifier = ObjectIdentifier<FrameIdentifierType>;
using ScrollingNodeID = ProcessQualified<ObjectIdentifier<ScrollingNodeIDType>>;
enum class WheelScrollGestureState : uint8_t;
enum class WheelEventProcessingSteps : uint8_t;
};

namespace WebKit {

class DisplayLink;
class NativeWebWheelEvent;
#if ENABLE(THREADED_ANIMATIONS)
class RemoteAnimationTimeline;
class RemoteProgressBasedTimeline;
#endif
class RemoteScrollingCoordinatorProxyMac;
class RemoteLayerTreeDrawingAreaProxyMac;
class RemoteLayerTreeNode;
class RemoteScrollingTree;
class RemoteLayerTreeEventDispatcherDisplayLinkClient;
class WebProcessPool;

// This class exists to act as a threadsafe DisplayLink::Client client, allowing RemoteScrollingCoordinatorProxyMac to
// be main-thread only. It's the UI-process analogue of WebPage/EventDispatcher.
class RemoteLayerTreeEventDispatcher
    : public ThreadSafeRefCountedAndCanMakeThreadSafeWeakPtr<RemoteLayerTreeEventDispatcher, WTF::DestructionThread::MainRunLoop>
    , public MomentumEventDispatcher::Client {
    WTF_MAKE_TZONE_ALLOCATED(RemoteLayerTreeEventDispatcher);
    WTF_OVERRIDE_DELETE_FOR_CHECKED_PTR(RemoteLayerTreeEventDispatcher);
    friend class RemoteLayerTreeEventDispatcherDisplayLinkClient;
public:
    static Ref<RemoteLayerTreeEventDispatcher> create(RemoteScrollingCoordinatorProxyMac&, WebCore::PageIdentifier);

    explicit RemoteLayerTreeEventDispatcher(RemoteScrollingCoordinatorProxyMac&, WebCore::PageIdentifier);
    ~RemoteLayerTreeEventDispatcher();
    
    void invalidate();
    
    void cacheWheelEventScrollingAccelerationCurve(const NativeWebWheelEvent&);

    void handleWheelEvent(Ref<WebWheelEvent>&&, WebCore::RectEdges<WebCore::RubberBandingBehavior> rubberBandableEdges);
    void wheelEventHandlingCompleted(const WebCore::PlatformWheelEvent&, std::optional<WebCore::FrameIdentifier> defaultHandlingFrameID, std::optional<WebCore::ScrollingNodeID>, std::optional<WebCore::WheelScrollGestureState>, bool wasHandled);

    void setScrollingTree(RefPtr<RemoteScrollingTree>&&);

    void didRefreshDisplay(WebCore::PlatformDisplayID);
    void mainThreadDisplayDidRefresh(WebCore::PlatformDisplayID);

    void hasNodeWithAnimatedScrollChanged(bool hasAnimatedScrolls);

    void windowScreenWillChange();
    void windowScreenDidChange(WebCore::PlatformDisplayID, std::optional<WebCore::FramesPerSecond>);

    void renderingUpdateComplete();
    void flushMainThreadTransactionIfNeeded();

#if ENABLE(THREADED_ANIMATIONS)
    void lockForAnimationChanges() WTF_ACQUIRES_LOCK(m_animationLock);
    void unlockForAnimationChanges() WTF_RELEASES_LOCK(m_animationLock);
    void animationsWereAddedToNode(RemoteLayerTreeNode&);
    void animationsWereRemovedFromNode(RemoteLayerTreeNode&);
    void updateTimelinesRegistration(WebCore::ProcessIdentifier, const WebCore::AcceleratedTimelinesUpdate&, MonotonicTime);
    void removeTimelines(WebCore::ProcessIdentifier);
    RefPtr<const RemoteAnimationTimeline> timeline(const TimelineID&);
    RefPtr<const RemoteAnimationStack> animationStackForNodeWithIDForTesting(WebCore::PlatformLayerIdentifier) const;
    HashSet<Ref<RemoteProgressBasedTimeline>> timelinesForScrollingNodeIDForTesting(WebCore::ScrollingNodeID);
    HashSet<Ref<RemoteMonotonicTimeline>> monotonicTimelinesForProcessForTesting(WebCore::ProcessIdentifier) const;
    void updateAnimatedContentVisibilityAfterCommit();
    bool hasVisibleMonotonicAnimations();
    bool visibleMonotonicAnimationsWantHighFrameRate();
#endif

private:
    OptionSet<WebCore::WheelEventProcessingSteps> determineWheelEventProcessing(const WebCore::PlatformWheelEvent&, WebCore::RectEdges<WebCore::RubberBandingBehavior> rubberBandableEdges);

    void scrollingThreadHandleWheelEvent(const WebWheelEvent&, WebCore::RectEdges<WebCore::RubberBandingBehavior> rubberBandableEdges);
    WebCore::WheelEventHandlingResult internalHandleWheelEvent(const WebCore::PlatformWheelEvent&, OptionSet<WebCore::WheelEventProcessingSteps>);

    WebCore::PlatformWheelEvent filteredWheelEvent(const WebCore::PlatformWheelEvent&);

    void wheelEventHysteresisUpdated(PAL::HysteresisState);

    void willHandleWheelEvent(Ref<WebWheelEvent>&&);
    void continueWheelEventHandling(WebCore::WheelEventHandlingResult);
    void wheelEventWasHandledByScrollingThread(WebCore::WheelEventHandlingResult);

    DisplayLink* displayLink() const;
    DisplayLink* existingDisplayLink() const;
    NODELETE RemoteLayerTreeDrawingAreaProxyMac& drawingAreaMac() const;

    void startDisplayLinkObserver(WebCore::FramesPerSecond);
    void stopDisplayLinkObserver();

    void startOrStopDisplayLink();
    void startOrStopDisplayLinkOnMainThread();
    void removeDisplayLinkClient();

    void scheduleDelayedRenderingUpdateDetectionTimer(Seconds delay);
    void delayedRenderingUpdateDetectionTimerFired();

    bool scrollingThreadNeedsDisplayDidRefresh();
    bool scrollingTreeWasRecentlyActive();
    bool haveLayersWithAnimations();

    void waitForRenderingUpdateCompletionOrTimeout() WTF_REQUIRES_LOCK(m_scrollingTreeLock);

    void startFingerDownSignpostInterval();
    void endFingerDownSignpostInterval();
    void startMomentumSignpostInterval();
    void endMomentumSignpostInterval();
    void endMomentumSignpostIntervalBecauseMomentumIsIgnored();

    void didStartRubberbanding();

    void updateLayerPositionsAndAnimations();
#if ENABLE(THREADED_ANIMATIONS)
    enum class AnimationStacksToUpdate : bool { All, ProgressBasedOnly };
    bool updateAnimations(AnimationStacksToUpdate = AnimationStacksToUpdate::All);
    enum class ApplyEffectsToAnimationsThatBecameVisible : bool { No, Yes };
    bool updateAnimatedContentVisibilityIfNeeded(ApplyEffectsToAnimationsThatBecameVisible) WTF_REQUIRES_LOCK(m_animationLock);
    bool monotonicAnimationsWantHighFrameRate() const WTF_REQUIRES_LOCK(m_animationLock);
#endif

#if ENABLE(MOMENTUM_EVENT_DISPATCHER)
    void handleSyntheticWheelEvent(WebCore::PageIdentifier, const WebWheelEvent&, WebCore::RectEdges<WebCore::RubberBandingBehavior> rubberBandableEdges);
    void startDisplayDidRefreshCallbacks(WebCore::PlatformDisplayID);
    void stopDisplayDidRefreshCallbacks(WebCore::PlatformDisplayID);
#if ENABLE(MOMENTUM_EVENT_DISPATCHER_TEMPORARY_LOGGING)
    void flushMomentumEventLoggingSoon();
#endif
#endif

    RefPtr<RemoteScrollingTree> scrollingTree();

    Lock m_scrollingTreeLock;
    RefPtr<RemoteScrollingTree> m_scrollingTree WTF_GUARDED_BY_LOCK(m_scrollingTreeLock);

    Deque<Ref<WebWheelEvent>, 2> m_wheelEventsBeingProcessed; // FIXME: Remove

    const WeakPtr<RemoteScrollingCoordinatorProxyMac> m_scrollingCoordinator;
    WebCore::PageIdentifier m_pageIdentifier;
    const WeakPtr<WebProcessPool> m_processPool;

    const std::unique_ptr<WebCore::WheelEventDeltaFilter> m_wheelEventDeltaFilter;
    std::unique_ptr<RemoteLayerTreeEventDispatcherDisplayLinkClient> m_displayLinkClient;
    std::optional<DisplayLinkObserverID> m_displayRefreshObserverID;
    std::optional<WebCore::FramesPerSecond> m_displayRefreshObserverFramesPerSecond;
    PAL::HysteresisActivity m_wheelEventActivityHysteresis;

    std::atomic<bool> m_fingerDownIntervalIsActive = false;
    std::atomic<bool> m_momentumIntervalIsActive = false;
    std::atomic<bool> m_momentumIntervalHasSeenNonZeroDeltaEvent = false;

    enum class SynchronizationState : uint8_t {
        Idle,
        WaitingForRenderingUpdate,
        InRenderingUpdate,
        Desynchronized,
    };

    SynchronizationState m_state WTF_GUARDED_BY_LOCK(m_scrollingTreeLock) { SynchronizationState::Idle };
    Condition m_stateCondition;

    MonotonicTime m_lastDisplayDidRefreshTime WTF_GUARDED_BY_LOCK(m_scrollingTreeLock);
    bool m_needsMainThreadFlush WTF_GUARDED_BY_LOCK(m_scrollingTreeLock) { false };
#if ENABLE(THREADED_ANIMATIONS)
    bool m_timeBasedAnimationsUpdateDeferredToRenderingUpdate WTF_GUARDED_BY_LOCK(m_scrollingTreeLock) { false };
#endif

    std::unique_ptr<RunLoop::Timer> m_delayedRenderingUpdateDetectionTimer;

#if ENABLE(THREADED_ANIMATIONS)
    // For WTF_ACQUIRES_LOCK
    friend class RemoteScrollingCoordinatorProxyMac;
    Lock m_animationLock;
    HashMap<WebCore::PlatformLayerIdentifier, Ref<RemoteAnimationStack>> m_animationStacks WTF_GUARDED_BY_LOCK(m_animationLock);
    HashMap<WebCore::PlatformLayerIdentifier, RetainPtr<CALayer>> m_animatedLayers WTF_GUARDED_BY_LOCK(m_animationLock);
    RetainPtr<CALayer> m_rootLayer WTF_GUARDED_BY_LOCK(m_animationLock);
    RemoteAnimationVisibility m_animationVisibility WTF_GUARDED_BY_LOCK(m_animationLock);
    std::unique_ptr<RemoteMonotonicTimelineRegistry> m_monotonicTimelineRegistry WTF_GUARDED_BY_LOCK(m_animationLock);
#endif

#if ENABLE(MOMENTUM_EVENT_DISPATCHER)
    bool m_momentumEventDispatcherNeedsDisplayLink { false };
    Lock m_momentumEventDispatcherLock;
    std::unique_ptr<MomentumEventDispatcher> m_momentumEventDispatcher WTF_GUARDED_BY_LOCK(m_momentumEventDispatcherLock);
#endif
};

} // namespace WebKit

#endif // PLATFORM(MAC)
