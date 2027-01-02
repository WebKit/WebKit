/*
 * Copyright (C) 2023-2025 Apple Inc. All rights reserved.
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

#import "config.h"
#import "RemoteLayerTreeEventDispatcher.h"

#if PLATFORM(MAC)

#import "APIPageConfiguration.h"
#import "DisplayLink.h"
#import "Logging.h"
#import "NativeWebWheelEvent.h"
#import "RemoteLayerTreeDrawingAreaProxyMac.h"
#import "RemoteLayerTreeHost.h"
#import "RemoteLayerTreeNode.h"
#import "RemoteScrollingCoordinatorProxyMac.h"
#import "RemoteScrollingTree.h"
#import "WKWebView.h"
#import "WebEventConversion.h"
#import "WebPageProxy.h"
#import "WebProcessPool.h"
#import <QuartzCore/CALayer.h>
#import <QuartzCore/CATransaction.h>
#import <WebCore/PlatformWheelEvent.h>
#import <WebCore/ScrollingCoordinatorTypes.h>
#import <WebCore/ScrollingNodeID.h>
#import <WebCore/ScrollingThread.h>
#import <WebCore/WheelEventDeltaFilter.h>
#import <wtf/Borrow.h>
#import <wtf/SystemTracing.h>
#import <wtf/TZoneMallocInlines.h>

#if ENABLE(THREADED_ANIMATIONS)
#import "RemoteMonotonicTimeline.h"
#endif

namespace WebKit {
using namespace WebCore;

class RemoteLayerTreeEventDispatcherDisplayLinkClient final : public DisplayLink::Client {
public:
    WTF_MAKE_TZONE_ALLOCATED_INLINE(RemoteLayerTreeEventDispatcherDisplayLinkClient);
    WTF_OVERRIDE_DELETE_FOR_CHECKED_PTR(RemoteLayerTreeEventDispatcherDisplayLinkClient);
public:
    explicit RemoteLayerTreeEventDispatcherDisplayLinkClient(RemoteLayerTreeEventDispatcher& eventDispatcher)
        : m_eventDispatcher(&eventDispatcher)
    {
    }
    
    void invalidate()
    {
        Locker locker(m_eventDispatcherLock);
        m_eventDispatcher = nullptr;
    }

private:
    // This is called on the display link callback thread.
    void displayLinkFired(PlatformDisplayID displayID, DisplayUpdate, bool wantsFullSpeedUpdates, bool anyObserverWantsCallback) override
    {
        RefPtr<RemoteLayerTreeEventDispatcher> eventDispatcher;
        {
            Locker locker(m_eventDispatcherLock);
            eventDispatcher = m_eventDispatcher;
        }

        if (!eventDispatcher)
            return;

        if (!eventDispatcher->scrollingThreadNeedsDisplayDidRefresh())
            return;

        ScrollingThread::dispatch([dispatcher = Ref { *eventDispatcher }, displayID] {
            dispatcher->didRefreshDisplay(displayID);
        });
    }
    
    Lock m_eventDispatcherLock;
    RefPtr<RemoteLayerTreeEventDispatcher> m_eventDispatcher WTF_GUARDED_BY_LOCK(m_eventDispatcherLock);
};


Ref<RemoteLayerTreeEventDispatcher> RemoteLayerTreeEventDispatcher::create(RemoteScrollingCoordinatorProxyMac& scrollingCoordinator, PageIdentifier pageIdentifier)
{
    return adoptRef(*new RemoteLayerTreeEventDispatcher(scrollingCoordinator, pageIdentifier));
}

static constexpr Seconds wheelEventHysteresisDuration { 500_ms };

WTF_MAKE_TZONE_ALLOCATED_IMPL(RemoteLayerTreeEventDispatcher);

RemoteLayerTreeEventDispatcher::RemoteLayerTreeEventDispatcher(RemoteScrollingCoordinatorProxyMac& scrollingCoordinator, PageIdentifier pageIdentifier)
    : m_scrollingCoordinator(WeakPtr { scrollingCoordinator })
    , m_pageIdentifier(pageIdentifier)
    , m_processPool(protect(scrollingCoordinator.webPageProxy().configuration())->processPool())
    , m_wheelEventDeltaFilter(WheelEventDeltaFilter::create())
    , m_displayLinkClient(makeUnique<RemoteLayerTreeEventDispatcherDisplayLinkClient>(*this))
    , m_wheelEventActivityHysteresis([weakThis = ThreadSafeWeakPtr { *this }](PAL::HysteresisState state) {
        if (RefPtr protectedThis = weakThis)
            protectedThis->wheelEventHysteresisUpdated(state);
    }, wheelEventHysteresisDuration)
#if ENABLE(MOMENTUM_EVENT_DISPATCHER)
    , m_momentumEventDispatcher(WTF::makeUnique<MomentumEventDispatcher>(*this))
#endif
{
}

RemoteLayerTreeEventDispatcher::~RemoteLayerTreeEventDispatcher()
{
    ASSERT(!m_displayRefreshObserverID);
    ASSERT(!m_delayedRenderingUpdateDetectionTimer);
#if ENABLE(MOMENTUM_EVENT_DISPATCHER)
    ASSERT(!m_momentumEventDispatcher);
#endif
}

// This must be called to break the cycle between RemoteLayerTreeEventDispatcherDisplayLinkClient and this.
void RemoteLayerTreeEventDispatcher::invalidate()
{
    RELEASE_ASSERT(isMainRunLoop());

    protect(m_displayLinkClient)->invalidate();

    removeDisplayLinkClient();

    // Stop m_wheelEventActivityHysteresis here, on the main run loop, so its (main run loop) timer
    // does not fire a spurious state change while we tear down. Its timer is safe to destroy because
    // this object is destroyed on the main run loop (see DestructionThread::MainRunLoop).
    m_wheelEventActivityHysteresis.cancel();

    {
        Locker locker { m_scrollingTreeLock };
        m_scrollingTree = nullptr;
    }

#if ENABLE(THREADED_ANIMATIONS)
    {
        // The layer tree is torn down after this without holding any lock, so wait for any in-flight
        // scrolling thread animation update, which may walk the layer tree and look up its nodes, and
        // make sure later ones no longer reach any of its layers.
        Locker locker { m_animationLock };
        m_animatedLayers.clear();
        m_rootLayer = nullptr;
    }
#endif

    // m_delayedRenderingUpdateDetectionTimer is created on the scrolling thread and fires on the
    // scrolling thread's run loop, so it must be destroyed there to avoid racing with an in-flight
    // CFRunLoopTimer callback that holds a raw pointer to it. The dispatcher itself is destroyed on the
    // main run loop (DestructionThread::MainRunLoop), so dropping the last reference on the scrolling
    // thread here hops the destructor back to the main run loop, where the main-run-loop timers are torn
    // down safely.
    ScrollingThread::dispatch([protectedThis = Ref { *this }] {
        protectedThis->m_delayedRenderingUpdateDetectionTimer = nullptr;
    });

#if ENABLE(MOMENTUM_EVENT_DISPATCHER)
    {
        Locker locker { m_momentumEventDispatcherLock };
        m_momentumEventDispatcher = nullptr;
    }
#endif

    m_displayLinkClient = nullptr;
}

void RemoteLayerTreeEventDispatcher::setScrollingTree(RefPtr<RemoteScrollingTree>&& scrollingTree)
{
    ASSERT(isMainRunLoop());

    Locker locker { m_scrollingTreeLock };
    m_scrollingTree = WTF::move(scrollingTree);
}

RefPtr<RemoteScrollingTree> RemoteLayerTreeEventDispatcher::scrollingTree()
{
    RefPtr<RemoteScrollingTree> result;
    {
        Locker locker { m_scrollingTreeLock };
        result = m_scrollingTree;
    }
    
    return result;
}

void RemoteLayerTreeEventDispatcher::wheelEventHysteresisUpdated(PAL::HysteresisState state)
{
    startOrStopDisplayLink();
}

void RemoteLayerTreeEventDispatcher::hasNodeWithAnimatedScrollChanged(bool hasAnimatedScrolls)
{
    startOrStopDisplayLink();
}

void RemoteLayerTreeEventDispatcher::cacheWheelEventScrollingAccelerationCurve(const NativeWebWheelEvent& wheelEvent)
{
    ASSERT(isMainRunLoop());

#if ENABLE(MOMENTUM_EVENT_DISPATCHER)
    if (wheelEvent.momentumPhase() != WebWheelEvent::Phase::Began)
        return;

    auto curve = ScrollingAccelerationCurve::fromNativeWheelEvent(wheelEvent).or_else([pageIdentifier = m_pageIdentifier] {
        auto curve = ScrollingAccelerationCurve::fallbackCurve();
        static std::once_flag onceFlag;
        std::call_once(onceFlag, [&curve, pageIdentifier] {
            UNUSED_VARIABLE(pageIdentifier);
            if (curve)
                LOG_WITH_STREAM(ScrollAnimations, stream << "RemoteLayerTreeEventDispatcher::cacheWheelEventScrollingAccelerationCurve - using fallback acceleration curve " << *curve << " for page " << pageIdentifier);
        });
        return curve;
    });

    {
        Locker locker { m_momentumEventDispatcherLock };
        if (m_momentumEventDispatcher)
            m_momentumEventDispatcher->setScrollingAccelerationCurve(m_pageIdentifier, WTF::move(curve));
    }
#endif
}

void RemoteLayerTreeEventDispatcher::willHandleWheelEvent(Ref<WebWheelEvent>&& wheelEvent)
{
    RELEASE_ASSERT(isMainRunLoop());
    
    m_wheelEventActivityHysteresis.impulse();
    m_wheelEventsBeingProcessed.append(WTF::move(wheelEvent));
}

void RemoteLayerTreeEventDispatcher::handleWheelEvent(Ref<WebWheelEvent>&& wheelEvent, RectEdges<WebCore::RubberBandingBehavior> rubberBandableEdges)
{
    ASSERT(isMainRunLoop());

    auto scrollingTree = this->scrollingTree();
    if (scrollingTree && scrollingTree->scrollingPerformanceTestingEnabled()) {
        if (wheelEvent->phase() == WebWheelEvent::Phase::Began)
            startFingerDownSignpostInterval();

        if (wheelEvent->phase() == WebWheelEvent::Phase::Ended)
            endFingerDownSignpostInterval();
    }

    willHandleWheelEvent(wheelEvent.copyRef());

    ScrollingThread::dispatch([dispatcher = Ref { *this }, wheelEvent = WTF::move(wheelEvent), rubberBandableEdges] {
        dispatcher->scrollingThreadHandleWheelEvent(wheelEvent, rubberBandableEdges);
    });
}

void RemoteLayerTreeEventDispatcher::scrollingThreadHandleWheelEvent(const WebWheelEvent& webWheelEvent, RectEdges<WebCore::RubberBandingBehavior> rubberBandableEdges)
{
    ASSERT(ScrollingThread::isCurrentThread());

    auto continueEventHandlingOnMainThread = [protectedThis = Ref { *this }](WheelEventHandlingResult handlingResult) {
        RunLoop::mainSingleton().dispatch([protectedThis, handlingResult] {
            protectedThis->continueWheelEventHandling(handlingResult);
        });
    };

    auto scrollingTree = this->scrollingTree();
    if (!scrollingTree)
        return;

    ScrollingTree::HitTestLocker locker { *scrollingTree };

    auto platformWheelEvent = platform(webWheelEvent);
    auto processingSteps = determineWheelEventProcessing(platformWheelEvent, rubberBandableEdges);

    // Do this before the event is handled here or in the web process, so that it stops springs whichever scroller handles it.
    scrollingTree->stopSpringAnimationsForWheelEvent(platformWheelEvent);

    bool needSynchronousScrolling = processingSteps.contains(WheelEventProcessingSteps::SynchronousScrolling);
    if (needSynchronousScrolling) {
        scrollingTree->willSendEventForDefaultHandling(platformWheelEvent);
        continueEventHandlingOnMainThread(WheelEventHandlingResult::unhandled(processingSteps));
        // Wait for the web process to respond to the event, preventing the next event from being handled until we get a response or time out,
        // allowing us to know if this gesture should be come non-blocking.
        scrollingTree->waitForEventDefaultHandlingCompletion(platformWheelEvent);
        [CATransaction flush];
        return;
    }

#if ENABLE(MOMENTUM_EVENT_DISPATCHER)
    {
        Locker locker { m_momentumEventDispatcherLock };
        if (m_momentumEventDispatcher && m_momentumEventDispatcher->handleWheelEvent(m_pageIdentifier, webWheelEvent, rubberBandableEdges)) {
            continueEventHandlingOnMainThread(WheelEventHandlingResult::handled(processingSteps));
            [CATransaction flush];
            return;
        }
    }
#endif

    auto handlingResult = internalHandleWheelEvent(platformWheelEvent, processingSteps);
    continueEventHandlingOnMainThread(handlingResult);
    [CATransaction flush];
}

void RemoteLayerTreeEventDispatcher::continueWheelEventHandling(WheelEventHandlingResult handlingResult)
{
    RELEASE_ASSERT(isMainRunLoop());
    RefPtr scrollingCoordinator = m_scrollingCoordinator;
    if (!scrollingCoordinator)
        return;

    LOG_WITH_STREAM(Scrolling, stream << "RemoteLayerTreeEventDispatcher::continueWheelEventHandling - result " << handlingResult);

    Ref event = m_wheelEventsBeingProcessed.takeFirst();
    scrollingCoordinator->continueWheelEventHandling(WTF::move(event), handlingResult);
}

OptionSet<WheelEventProcessingSteps> RemoteLayerTreeEventDispatcher::determineWheelEventProcessing(const PlatformWheelEvent& wheelEvent, RectEdges<WebCore::RubberBandingBehavior> rubberBandableEdges)
{
    auto scrollingTree = this->scrollingTree();
    if (!scrollingTree)
        return { };

    // Replicate the hack in EventDispatcher::internalWheelEvent(). We could pass rubberBandableEdges all the way through the
    // WebProcess and back via the ScrollingTree, but we only ever need to consult it here.
    scrollingTree->setClientAllowedMainFrameRubberBandableEdges(rubberBandableEdges);

    return scrollingTree->determineWheelEventProcessing(wheelEvent);
}

WheelEventHandlingResult RemoteLayerTreeEventDispatcher::internalHandleWheelEvent(const PlatformWheelEvent& wheelEvent, OptionSet<WheelEventProcessingSteps> processingSteps)
{
    RELEASE_ASSERT(ScrollingThread::isCurrentThread());
    ASSERT(processingSteps.contains(WheelEventProcessingSteps::AsyncScrolling));

    auto scrollingTree = this->scrollingTree();
    if (!scrollingTree)
        return WheelEventHandlingResult::unhandled();

    scrollingTree->willProcessWheelEvent();

    auto filteredEvent = filteredWheelEvent(wheelEvent);
    return scrollingTree->handleWheelEvent(filteredEvent, processingSteps);
}

void RemoteLayerTreeEventDispatcher::wheelEventHandlingCompleted(const PlatformWheelEvent& wheelEvent, std::optional<FrameIdentifier> defaultHandlingFrameID, std::optional<ScrollingNodeID> scrollingNodeID, std::optional<WheelScrollGestureState> gestureState, bool wasHandled)
{
    ASSERT(isMainRunLoop());

    LOG_WITH_STREAM(WheelEvents, stream << "RemoteLayerTreeEventDispatcher::wheelEventHandlingCompleted " << wheelEvent << " - sending event to scrolling thread, node " << 0 << " gestureState " << gestureState);

    if (auto scrollingTree = this->scrollingTree())
        scrollingTree->receivedEventAfterDefaultHandling(wheelEvent, gestureState);

    ScrollingThread::dispatch([protectedThis = Ref { *this }, wheelEvent, defaultHandlingFrameID, scrollingNodeID, gestureState, wasHandled] {
        auto scrollingTree = protectedThis->scrollingTree();
        if (!scrollingTree)
            return;

        auto result = scrollingTree->handleWheelEventAfterDefaultHandling(wheelEvent, defaultHandlingFrameID, scrollingNodeID, gestureState, wasHandled);
        RunLoop::mainSingleton().dispatch([protectedThis, wasHandled, result]() {
            if (RefPtr scrollingCoordinator = protectedThis->m_scrollingCoordinator)
                protect(scrollingCoordinator->webPageProxy())->wheelEventHandlingCompleted(wasHandled || result.wasHandled);
        });

        [CATransaction flush];
    });
}

PlatformWheelEvent RemoteLayerTreeEventDispatcher::filteredWheelEvent(const PlatformWheelEvent& wheelEvent)
{
    m_wheelEventDeltaFilter->updateFromEvent(wheelEvent);

    auto filteredEvent = wheelEvent;
    if (WheelEventDeltaFilter::shouldApplyFilteringForEvent(wheelEvent))
        filteredEvent = m_wheelEventDeltaFilter->eventCopyWithFilteredDeltas(wheelEvent);
    else if (WheelEventDeltaFilter::shouldIncludeVelocityForEvent(wheelEvent))
        filteredEvent = m_wheelEventDeltaFilter->eventCopyWithVelocity(wheelEvent);

    return filteredEvent;
}

RemoteLayerTreeDrawingAreaProxyMac& RemoteLayerTreeEventDispatcher::drawingAreaMac() const
{
    return *downcast<RemoteLayerTreeDrawingAreaProxyMac>(m_scrollingCoordinator->webPageProxy().drawingArea());
}

DisplayLink* RemoteLayerTreeEventDispatcher::displayLink() const
{
    RELEASE_ASSERT(isMainRunLoop());

    if (!m_scrollingCoordinator)
        return nullptr;

    return &protect(drawingAreaMac())->displayLink();
}

DisplayLink* RemoteLayerTreeEventDispatcher::existingDisplayLink() const
{
    RELEASE_ASSERT(isMainRunLoop());

    if (!m_scrollingCoordinator)
        return nullptr;

    return protect(drawingAreaMac())->existingDisplayLink();
}

void RemoteLayerTreeEventDispatcher::startOrStopDisplayLink()
{
    if (isMainRunLoop()) {
        startOrStopDisplayLinkOnMainThread();
        return;
    }

    RunLoop::mainSingleton().dispatch([protectedThis = Ref { *this }] {
        protectedThis->startOrStopDisplayLinkOnMainThread();
    });
}

void RemoteLayerTreeEventDispatcher::startOrStopDisplayLinkOnMainThread()
{
    ASSERT(isMainRunLoop());

    auto scrollingNeedsDisplayLink = [&] {
#if ENABLE(MOMENTUM_EVENT_DISPATCHER)
        if (m_momentumEventDispatcherNeedsDisplayLink)
            return true;
#endif
        if (m_wheelEventActivityHysteresis.state() == PAL::HysteresisState::Started)
            return true;

        auto scrollingTree = this->scrollingTree();
        return scrollingTree && scrollingTree->hasNodeWithActiveScrollAnimations();
    }();

    bool animationsNeedDisplayLink = false;
    bool animationsWantHighFrameRate = false;
#if ENABLE(THREADED_ANIMATIONS)
    {
        Locker lock { m_animationLock };
        animationsNeedDisplayLink = m_monotonicTimelineRegistry && !m_monotonicTimelineRegistry->isEmpty() && m_animationVisibility.hasVisibleMonotonicAnimations();
        animationsWantHighFrameRate = animationsNeedDisplayLink && monotonicAnimationsWantHighFrameRate();
    }
#endif

    if (!scrollingNeedsDisplayLink && !animationsNeedDisplayLink) {
        stopDisplayLinkObserver();
        return;
    }

    auto* displayLink = this->displayLink();
    if (!displayLink)
        return;

    auto framesPerSecond = displayLink->nominalFramesPerSecond();
    if (!scrollingNeedsDisplayLink && !animationsWantHighFrameRate)
        framesPerSecond = framesPerSecondNearestFullSpeed(framesPerSecond);
    startDisplayLinkObserver(framesPerSecond);
}

void RemoteLayerTreeEventDispatcher::startDisplayLinkObserver(FramesPerSecond framesPerSecond)
{
    ASSERT(m_displayLinkClient);

    auto* displayLink = this->displayLink();
    if (!displayLink)
        return;

    if (m_displayRefreshObserverID) {
        if (m_displayRefreshObserverFramesPerSecond == framesPerSecond)
            return;

        LOG_WITH_STREAM(DisplayLink, stream << "[UI] RemoteLayerTreeEventDispatcher::startDisplayLinkObserver - updating to " << framesPerSecond << "fps");
        displayLink->setObserverPreferredFramesPerSecond(*protect(m_displayLinkClient), *m_displayRefreshObserverID, framesPerSecond);
        m_displayRefreshObserverFramesPerSecond = framesPerSecond;
        return;
    }

    LOG_WITH_STREAM(DisplayLink, stream << "[UI] RemoteLayerTreeEventDispatcher::startDisplayLinkObserver at " << framesPerSecond << "fps");

    m_displayRefreshObserverID = DisplayLinkObserverID::generate();
    m_displayRefreshObserverFramesPerSecond = framesPerSecond;
    displayLink->addObserver(*protect(m_displayLinkClient), *m_displayRefreshObserverID, framesPerSecond);
}

void RemoteLayerTreeEventDispatcher::stopDisplayLinkObserver()
{
    if (!m_displayRefreshObserverID)
        return;

    auto* displayLink = existingDisplayLink();
    if (!displayLink)
        return;

    LOG_WITH_STREAM(DisplayLink, stream << "[UI ] RemoteLayerTreeEventDispatcher::stopDisplayLinkObserver");

    displayLink->removeObserver(*protect(m_displayLinkClient), *m_displayRefreshObserverID);
    m_displayRefreshObserverID = { };
    m_displayRefreshObserverFramesPerSecond = { };
}

void RemoteLayerTreeEventDispatcher::removeDisplayLinkClient()
{
    LOG_WITH_STREAM(DisplayLink, stream << "[UI ] RemoteLayerTreeEventDispatcher::removeDisplayLinkClient");

    if (RefPtr processPool = m_processPool.get())
        processPool->displayLinks().stopDisplayLinks(*protect(m_displayLinkClient));
    m_displayRefreshObserverID = { };
    m_displayRefreshObserverFramesPerSecond = { };
}

void RemoteLayerTreeEventDispatcher::didRefreshDisplay(PlatformDisplayID displayID)
{
    auto traceScope = TraceScope { ScrollingThreadDisplayDidRefreshStart, ScrollingThreadDisplayDidRefreshEnd, displayID };

    ASSERT(ScrollingThread::isCurrentThread());

    auto scrollingTree = this->scrollingTree();
    if (!scrollingTree)
        return;

#if ENABLE(MOMENTUM_EVENT_DISPATCHER)
    {
        // Make sure the lock is held for the handleSyntheticWheelEvent callback.
        ScrollingTree::HitTestLocker locker { *scrollingTree };
        Locker momentumEventDispatcherLocker { m_momentumEventDispatcherLock };
        if (m_momentumEventDispatcher)
            m_momentumEventDispatcher->displayDidRefresh(displayID);
    }
#endif

    auto needsUpdateLayerPositionsAndAnimations = false;
    {
        Locker locker { m_scrollingTreeLock };

        auto now = MonotonicTime::now();
        m_lastDisplayDidRefreshTime = now;

        scrollingTree->displayDidRefresh(displayID);

        needsUpdateLayerPositionsAndAnimations = m_state != SynchronizationState::Idle;

        switch (m_state) {
        case SynchronizationState::Idle: {
            m_state = SynchronizationState::WaitingForRenderingUpdate;
            constexpr auto maxStartRenderingUpdateDelay = 1_ms;
            scheduleDelayedRenderingUpdateDetectionTimer(maxStartRenderingUpdateDelay);
            break;
        }
        case SynchronizationState::WaitingForRenderingUpdate:
        case SynchronizationState::InRenderingUpdate:
        case SynchronizationState::Desynchronized:
            break;
        }
    }

    if (needsUpdateLayerPositionsAndAnimations)
        updateLayerPositionsAndAnimations();
}

void RemoteLayerTreeEventDispatcher::updateLayerPositionsAndAnimations()
{
    auto scrollingTree = this->scrollingTree();
    if (scrollingTree)
        scrollingTree->tryToApplyLayerPositions();

#if ENABLE(THREADED_ANIMATIONS)
    {
        // Determining whether animated content may be visible walks the layer tree which the
        // main thread only changes while holding this lock that it acquires before m_animationLock.
        std::optional<ScrollingTree::HitTestLocker> hitTestLocker;
        if (scrollingTree)
            hitTestLocker.emplace(*scrollingTree);
        updateAnimations();
    }
#endif

    // Because we call -[CAPresentationModifier setUpdatesAsynchronously:NO] on the
    // presentation modifier groups used for animations, they need to be explicitly
    // flushed with the current transaction, so we must commit here to let the render
    // server see scroll position changes and animated values together.
    [CATransaction flush];
}

void RemoteLayerTreeEventDispatcher::scheduleDelayedRenderingUpdateDetectionTimer(Seconds delay)
{
    ASSERT(ScrollingThread::isCurrentThread());

    if (!m_delayedRenderingUpdateDetectionTimer)
        m_delayedRenderingUpdateDetectionTimer = makeUnique<RunLoop::Timer>(RunLoop::currentSingleton(), "RemoteLayerTreeEventDispatcher::DelayedRenderingUpdateDetectionTimer"_s, [weakThis = ThreadSafeWeakPtr { *this }] {
            auto strongThis = weakThis.get();
            if (strongThis)
                strongThis->delayedRenderingUpdateDetectionTimerFired();
        });

    m_delayedRenderingUpdateDetectionTimer->startOneShot(delay);
}

void RemoteLayerTreeEventDispatcher::delayedRenderingUpdateDetectionTimerFired()
{
    ASSERT(ScrollingThread::isCurrentThread());
    updateLayerPositionsAndAnimations();
}

void RemoteLayerTreeEventDispatcher::waitForRenderingUpdateCompletionOrTimeout()
{
    ASSERT(ScrollingThread::isCurrentThread());
    RELEASE_ASSERT(m_scrollingTreeLock.isLocked());

    // If the scrolling thread was about to update layer positions and animations following a display refresh,
    // that update is deferred to the rendering update we are synchronizing with.
    bool deferredUpdateToRenderingUpdate = m_delayedRenderingUpdateDetectionTimer && m_delayedRenderingUpdateDetectionTimer->isActive();
    m_needsMainThreadFlush = deferredUpdateToRenderingUpdate;
#if ENABLE(THREADED_ANIMATIONS)
    m_timeBasedAnimationsUpdateDeferredToRenderingUpdate = deferredUpdateToRenderingUpdate;
#endif
    if (m_delayedRenderingUpdateDetectionTimer)
        m_delayedRenderingUpdateDetectionTimer->stop();

    auto currentTime = MonotonicTime::now();
    RefPtr scrollingTree = m_scrollingTree;
    auto estimatedNextDisplayRefreshTime = std::max(m_lastDisplayDidRefreshTime + scrollingTree->frameDuration(), currentTime);
    auto timeoutTime = std::min(currentTime + scrollingTree->maxAllowableRenderingUpdateDurationForSynchronization(), estimatedNextDisplayRefreshTime);

    constexpr auto maximumTimeoutDelay = 32_ms;
    auto maximumTimeoutTime = currentTime + maximumTimeoutDelay;
    if (timeoutTime > maximumTimeoutTime) {
        RELEASE_LOG_ERROR(DisplayLink, "%p - [webPageID=%" PRIu64 "] RemoteLayerTreeEventDispatcher::waitForRenderingUpdateCompletionOrTimeout - bad timeout %.2fms into the future (frame duration %.2fms)", this, m_pageIdentifier.toUInt64(),
            (timeoutTime - currentTime).milliseconds(), scrollingTree->frameDuration().milliseconds());
        timeoutTime = maximumTimeoutTime;
    }

    bool becameIdle = m_stateCondition.waitUntil(m_scrollingTreeLock, timeoutTime, [&] {
        assertIsHeld(m_scrollingTreeLock);
        return m_state == SynchronizationState::Idle;
    });

    ASSERT(m_scrollingTreeLock.isLocked());

    if (!becameIdle) {
        m_state = SynchronizationState::Desynchronized;
        m_needsMainThreadFlush = false;
#if ENABLE(THREADED_ANIMATIONS)
        m_timeBasedAnimationsUpdateDeferredToRenderingUpdate = false;
#endif
        // At this point we know the main thread is taking too long in the rendering update,
        // so we give up trying to sync with the main thread and update layers here on the scrolling thread.
        // Dispatch to allow for the scrolling thread to handle any outstanding wheel events before we commit layers.
        ScrollingThread::dispatch([protectedThis = Ref { *this }]() {
            protectedThis->updateLayerPositionsAndAnimations();
        });
        tracePoint(ScrollingThreadRenderUpdateSyncEnd, 1);
    } else
        tracePoint(ScrollingThreadRenderUpdateSyncEnd);
}

bool RemoteLayerTreeEventDispatcher::scrollingThreadNeedsDisplayDidRefresh()
{
    auto scrollingTree = this->scrollingTree();
    if (!scrollingTree)
        return false;

    if (scrollingTree->hasRecentActivity())
        return true;

    return haveLayersWithAnimations();
}

bool RemoteLayerTreeEventDispatcher::scrollingTreeWasRecentlyActive()
{
    auto scrollingTree = this->scrollingTree();
    if (!scrollingTree)
        return false;

    if (scrollingTree->hasRecentActivity())
        return true;

    return false;
}

bool RemoteLayerTreeEventDispatcher::haveLayersWithAnimations()
{
#if ENABLE(THREADED_ANIMATIONS)
    Locker lock { m_animationLock };
    return !m_animationStacks.isEmpty();
#else
    return false;
#endif
}

void RemoteLayerTreeEventDispatcher::mainThreadDisplayDidRefresh(PlatformDisplayID)
{
    if (!scrollingTreeWasRecentlyActive())
        return;

    {
        Locker locker { m_scrollingTreeLock };
        // The state can be Desynchronized if CommitDelayState is Delayed, since we skip sending DisplayDidRefresh to the web process.
        // There's no point trying to synchronize in that case.
        if (m_state == SynchronizationState::Desynchronized)
            return;
    }

    tracePoint(ScrollingThreadRenderUpdateSyncStart);

    // Wait for the scrolling thread to acquire m_scrollingTreeLock. This ensures that any pending wheel events are processed.
    BinarySemaphore semaphore;
    ScrollingThread::dispatch([protectedThis = Ref { *this }, &semaphore]() {
        Locker treeLocker { protectedThis->m_scrollingTreeLock };
        semaphore.signal();
        protectedThis->waitForRenderingUpdateCompletionOrTimeout();
    });
    semaphore.wait();

    Locker locker { m_scrollingTreeLock };
    m_state = SynchronizationState::InRenderingUpdate;
}

void RemoteLayerTreeEventDispatcher::renderingUpdateComplete()
{
    ASSERT(isMainRunLoop());

    bool appliedAnimatedValues = false;
#if ENABLE(THREADED_ANIMATIONS)
    // Time-based animations are updated on the scrolling thread following a call to didRefreshDisplay(),
    // unless that update was deferred to this rendering update to synchronize with it. Scroll-driven
    // animations are always updated since this rendering update may have changed scroll positions.
    auto animationStacksToUpdate = [&] {
        Locker locker { m_scrollingTreeLock };
        return std::exchange(m_timeBasedAnimationsUpdateDeferredToRenderingUpdate, false) ? AnimationStacksToUpdate::All : AnimationStacksToUpdate::ProgressBasedOnly;
    }();
    appliedAnimatedValues = updateAnimations(animationStacksToUpdate);
#endif

    Locker locker { m_scrollingTreeLock };

    if (m_state == SynchronizationState::InRenderingUpdate)
        m_stateCondition.notifyOne();

    if (appliedAnimatedValues)
        m_needsMainThreadFlush = true;

    m_state = SynchronizationState::Idle;
}

void RemoteLayerTreeEventDispatcher::flushMainThreadTransactionIfNeeded()
{
    ASSERT(isMainRunLoop());

    {
        Locker locker { m_scrollingTreeLock };
        if (!std::exchange(m_needsMainThreadFlush, false))
            return;
    }

    [CATransaction flush];
}

#if ENABLE(THREADED_ANIMATIONS)
void RemoteLayerTreeEventDispatcher::lockForAnimationChanges()
{
    ASSERT(isMainRunLoop());
    m_animationLock.lock();
}

void RemoteLayerTreeEventDispatcher::unlockForAnimationChanges()
{
    ASSERT(isMainRunLoop());
    m_animationVisibility.setNeedsUpdate();
    m_animationLock.unlock();
    startOrStopDisplayLink();
}

void RemoteLayerTreeEventDispatcher::animationsWereAddedToNode(RemoteLayerTreeNode& node)
{
    ASSERT(isMainRunLoop());
    assertIsHeld(m_animationLock);
    auto animationStack = node.takeAnimationStack();
    ASSERT(animationStack);
    m_animationStacks.set(node.layerID(), animationStack.releaseNonNull());
    m_animatedLayers.set(node.layerID(), node.layer());
    if (RefPtr scrollingCoordinator = m_scrollingCoordinator)
        m_rootLayer = scrollingCoordinator->layerTreeHost()->rootLayer();
}

void RemoteLayerTreeEventDispatcher::animationsWereRemovedFromNode(RemoteLayerTreeNode& node)
{
    ASSERT(isMainRunLoop());
    assertIsHeld(m_animationLock);
    if (auto animationStack = m_animationStacks.take(node.layerID()))
        animationStack->clear(protect(node.layer()).get());
    m_animatedLayers.remove(node.layerID());
    m_animationVisibility.remove(node.layerID());
}

void RemoteLayerTreeEventDispatcher::updateAnimatedContentVisibilityAfterCommit()
{
    ASSERT(isMainRunLoop());

    bool hadTimeBasedAnimationsThatMayBeVisible;
    bool hasTimeBasedAnimationsThatMayBeVisible;
    bool monotonicAnimationsWantedHighFrameRate;
    bool monotonicAnimationsWantHighFrameRate;

    {
        Locker lock { m_animationLock };
        // Scrolling tree layer positions were just applied, so visibility must be determined again
        // even if the scrolling thread already did so since the layer tree transaction was committed.
        m_animationVisibility.setNeedsUpdate();
        hadTimeBasedAnimationsThatMayBeVisible = m_animationVisibility.hasVisibleMonotonicAnimations();
        monotonicAnimationsWantedHighFrameRate = this->monotonicAnimationsWantHighFrameRate();
        updateAnimatedContentVisibilityIfNeeded(ApplyEffectsToAnimationsThatBecameVisible::Yes);
        hasTimeBasedAnimationsThatMayBeVisible = m_animationVisibility.hasVisibleMonotonicAnimations();
        monotonicAnimationsWantHighFrameRate = this->monotonicAnimationsWantHighFrameRate();
    }

    if (hadTimeBasedAnimationsThatMayBeVisible != hasTimeBasedAnimationsThatMayBeVisible || monotonicAnimationsWantedHighFrameRate != monotonicAnimationsWantHighFrameRate)
        startOrStopDisplayLinkOnMainThread();
}

bool RemoteLayerTreeEventDispatcher::hasVisibleMonotonicAnimations()
{
    Locker lock { m_animationLock };
    ASSERT_IMPLIES(m_animationVisibility.hasVisibleMonotonicAnimations(), m_monotonicTimelineRegistry && !m_monotonicTimelineRegistry->isEmpty());
    return m_animationVisibility.hasVisibleMonotonicAnimations();
}

bool RemoteLayerTreeEventDispatcher::monotonicAnimationsWantHighFrameRate() const
{
    return m_animationVisibility.hasHighImpactMonotonicAnimationsThatMayBeVisible();
}

bool RemoteLayerTreeEventDispatcher::visibleMonotonicAnimationsWantHighFrameRate()
{
    Locker lock { m_animationLock };
    return m_animationVisibility.hasVisibleMonotonicAnimations() && monotonicAnimationsWantHighFrameRate();
}

bool RemoteLayerTreeEventDispatcher::updateAnimatedContentVisibilityIfNeeded(ApplyEffectsToAnimationsThatBecameVisible applyEffectsToAnimationsThatBecameVisible)
{
    if (!m_animationVisibility.needsUpdate())
        return false;

    Vector<RemoteAnimationVisibility::AnimatedLayer> animatedLayers;
    animatedLayers.reserveInitialCapacity(m_animationStacks.size());
    for (auto& [layerID, animationStack] : borrow(m_animationStacks)) {
        RetainPtr layer = m_animatedLayers.get(layerID);
        animatedLayers.append({ layerID, RemoteLayerTreeNode::forCALayer(layer.get()), animationStack });
    }

    // Timelines are not advanced while no monotonic animation may be visible, but determining visibility
    // may require evaluating animations to determine how fast they move content, so bring them up to date.
    if (m_monotonicTimelineRegistry)
        m_monotonicTimelineRegistry->advanceCurrentTime(MonotonicTime::now());

    auto animatedLayersThatBecameVisible = m_animationVisibility.update(m_rootLayer.get(), animatedLayers, [&](auto& node) -> RefPtr<const RemoteAnimationStack> {
        assertIsHeld(m_animationLock);
        return m_animationStacks.get(node.layerID());
    });

    if (applyEffectsToAnimationsThatBecameVisible == ApplyEffectsToAnimationsThatBecameVisible::Yes && !animatedLayersThatBecameVisible.isEmpty() && m_monotonicTimelineRegistry) {
        for (auto& animatedLayer : borrow(animatedLayersThatBecameVisible)) {
            Ref animationStack = const_cast<RemoteAnimationStack&>(animatedLayer.animationStack.get());
            animationStack->applyEffects(animatedLayer.node->layer());
        }
    }

    return true;
}

void RemoteLayerTreeEventDispatcher::updateTimelinesRegistration(WebCore::ProcessIdentifier processIdentifier, const WebCore::AcceleratedTimelinesUpdate& timelinesUpdate, MonotonicTime now)
{
    assertIsHeld(m_animationLock);
    if (auto scrollingTree = this->scrollingTree())
        scrollingTree->updateTimelinesRegistration(processIdentifier, timelinesUpdate);
    if (!m_monotonicTimelineRegistry)
        m_monotonicTimelineRegistry = makeUnique<RemoteMonotonicTimelineRegistry>();
    m_monotonicTimelineRegistry->update(processIdentifier, timelinesUpdate, now);
    if (m_monotonicTimelineRegistry->isEmpty())
        m_monotonicTimelineRegistry = nullptr;
}

void RemoteLayerTreeEventDispatcher::removeTimelines(WebCore::ProcessIdentifier processIdentifier)
{
    assertIsHeld(m_animationLock);

    if (auto scrollingTree = this->scrollingTree())
        scrollingTree->removeTimelines(processIdentifier);

    if (m_monotonicTimelineRegistry) {
        m_monotonicTimelineRegistry->remove(processIdentifier);
        if (m_monotonicTimelineRegistry->isEmpty())
            m_monotonicTimelineRegistry = nullptr;
    }
}

RefPtr<const RemoteAnimationTimeline> RemoteLayerTreeEventDispatcher::timeline(const TimelineID& timelineID)
{
    assertIsHeld(m_animationLock);
    if (m_monotonicTimelineRegistry) {
        if (auto* timeline = m_monotonicTimelineRegistry->get(timelineID))
            return timeline;
    }

    if (auto scrollingTree = this->scrollingTree())
        return scrollingTree->timeline(timelineID);

    return nullptr;
}

bool RemoteLayerTreeEventDispatcher::updateAnimations(AnimationStacksToUpdate animationStacksToUpdate)
{
    ASSERT(isMainRunLoop() || ScrollingThread::isCurrentThread());
    Locker lock { m_animationLock };

    TraceScope scope(RemoteLayerTreeAnimationsUpdateStart, RemoteLayerTreeAnimationsUpdateEnd, m_animationStacks.size());

    // FIXME: Rather than using 'now' at the point this is called, we
    // should probably be using the timestamp of the (next?) display
    // link update or vblank refresh.
    if (m_monotonicTimelineRegistry && animationStacksToUpdate == AnimationStacksToUpdate::All)
        m_monotonicTimelineRegistry->advanceCurrentTime(MonotonicTime::now());

    bool monotonicAnimationsWantedHighFrameRate = monotonicAnimationsWantHighFrameRate();
    bool needsToStartOrStopDisplayLink = false;
    if (animationStacksToUpdate == AnimationStacksToUpdate::All) {
        if (auto scrollingTree = this->scrollingTree(); scrollingTree && scrollingTree->hasRecentActivity())
            m_animationVisibility.setNeedsUpdate();
        bool hadTimeBasedAnimationsThatMayBeVisible = m_animationVisibility.hasVisibleMonotonicAnimations();
        if (updateAnimatedContentVisibilityIfNeeded(ApplyEffectsToAnimationsThatBecameVisible::No) && hadTimeBasedAnimationsThatMayBeVisible != m_animationVisibility.hasVisibleMonotonicAnimations())
            needsToStartOrStopDisplayLink = true;
    }

    bool appliedEffects = false;
    auto animationStacks = std::exchange(m_animationStacks, { });
    for (auto [layerID, currentAnimationStack] : animationStacks) {
        Ref animationStack = currentAnimationStack;
        bool shouldApplyEffects = animationStack->hasProgressBasedAnimations()
            || (animationStacksToUpdate == AnimationStacksToUpdate::All && m_animationVisibility.mayBeVisible(layerID));
        if (shouldApplyEffects) {
            RetainPtr layer = m_animatedLayers.get(layerID);
            if (animationStack->applyEffects(layer) == RemoteAnimationStack::ValuesChanged::Yes)
                appliedEffects = true;
        }

        // We can clear the effect stack if it's empty, but the previous
        // call to applyEffects() is important so that the base values
        // were re-applied.
        if (!animationStack->isEmpty())
            m_animationStacks.set(layerID, WTF::move(animationStack));
    }

    if (animationStacksToUpdate == AnimationStacksToUpdate::All) {
        m_animationVisibility.updateHighImpactMonotonicAnimations(MonotonicTime::now(), [&](auto layerID) -> RefPtr<const RemoteAnimationStack> {
            assertIsHeld(m_animationLock);
            return m_animationStacks.get(layerID);
        });
    }

    if (monotonicAnimationsWantedHighFrameRate != monotonicAnimationsWantHighFrameRate())
        needsToStartOrStopDisplayLink = true;

    // On the main thread, this acquires m_animationLock synchronously.
    lock.unlockEarly();
    if (needsToStartOrStopDisplayLink)
        startOrStopDisplayLink();

    return appliedEffects;
}

RefPtr<const RemoteAnimationStack> RemoteLayerTreeEventDispatcher::animationStackForNodeWithIDForTesting(WebCore::PlatformLayerIdentifier layerID) const
{
    assertIsHeld(m_animationLock);
    return m_animationStacks.get(layerID);
}

HashSet<Ref<RemoteProgressBasedTimeline>> RemoteLayerTreeEventDispatcher::timelinesForScrollingNodeIDForTesting(WebCore::ScrollingNodeID scrollingNodeID)
{
    if (auto scrollingTree = this->scrollingTree())
        return scrollingTree->timelinesForScrollingNodeIDForTesting(scrollingNodeID);
    return { };
}

HashSet<Ref<RemoteMonotonicTimeline>> RemoteLayerTreeEventDispatcher::monotonicTimelinesForProcessForTesting(WebCore::ProcessIdentifier processIdentifier) const
{
    assertIsHeld(m_animationLock);
    if (!m_monotonicTimelineRegistry)
        return { };
    return m_monotonicTimelineRegistry->timelinesForProcessForTesting(processIdentifier);
}
#endif

void RemoteLayerTreeEventDispatcher::windowScreenWillChange()
{
    removeDisplayLinkClient();
}

void RemoteLayerTreeEventDispatcher::windowScreenDidChange(PlatformDisplayID displayID, std::optional<FramesPerSecond> nominalFramesPerSecond)
{
#if ENABLE(MOMENTUM_EVENT_DISPATCHER)
    {
        Locker locker { m_momentumEventDispatcherLock };
        if (m_momentumEventDispatcher)
            m_momentumEventDispatcher->pageScreenDidChange(m_pageIdentifier, displayID, nominalFramesPerSecond);
    }
#else
    UNUSED_PARAM(displayID);
    UNUSED_PARAM(nominalFramesPerSecond);
#endif
    if (auto scrollingTree = this->scrollingTree())
        scrollingTree->windowScreenDidChange(displayID, nominalFramesPerSecond);

    startOrStopDisplayLink();
}

void RemoteLayerTreeEventDispatcher::startFingerDownSignpostInterval()
{
    if (!m_fingerDownIntervalIsActive) {
        WTFBeginSignpostAlways(nullptr, ScrollingPerformanceTestFingerDownInterval, "isAnimation=YES;");
        m_fingerDownIntervalIsActive = true;
    }
}

void RemoteLayerTreeEventDispatcher::endFingerDownSignpostInterval()
{
    if (m_fingerDownIntervalIsActive) {
        WTFEndSignpostAlways(nullptr, ScrollingPerformanceTestFingerDownInterval, "isAnimation=YES;");
        m_fingerDownIntervalIsActive = false;
    }
}

void RemoteLayerTreeEventDispatcher::startMomentumSignpostInterval()
{
    if (!m_momentumIntervalIsActive) {
        WTFBeginSignpostAlways(nullptr, ScrollingPerformanceTestMomentumInterval, "isAnimation=YES;");
        m_momentumIntervalIsActive = true;
        m_momentumIntervalHasSeenNonZeroDeltaEvent = false;
    }
}

void RemoteLayerTreeEventDispatcher::endMomentumSignpostInterval()
{
    if (m_momentumIntervalIsActive) {
        WTFEndSignpostAlways(nullptr, ScrollingPerformanceTestMomentumInterval, "isAnimation=YES;");
        m_momentumIntervalIsActive = false;
    }
}

void RemoteLayerTreeEventDispatcher::endMomentumSignpostIntervalBecauseMomentumIsIgnored()
{
    if (m_momentumIntervalIsActive) {
        WTFEndSignpostAlways(nullptr, ScrollingPerformanceTestMomentumInterval, "isAnimation=YES; reason=momentumIgnored;");
        m_momentumIntervalIsActive = false;
    }
}

#if ENABLE(MOMENTUM_EVENT_DISPATCHER)
void RemoteLayerTreeEventDispatcher::handleSyntheticWheelEvent(PageIdentifier pageID, const WebWheelEvent& event, RectEdges<WebCore::RubberBandingBehavior> rubberBandableEdges)
{
    ASSERT_UNUSED(pageID, m_pageIdentifier == pageID);

    auto scrollingTree = this->scrollingTree();
    if (scrollingTree && scrollingTree->scrollingPerformanceTestingEnabled()) {
        if (event.momentumPhase() == WebWheelEvent::Phase::Began)
            startMomentumSignpostInterval();

        bool eventHasNonZeroDelta = std::abs(event.delta().height()) > 0;
        if (eventHasNonZeroDelta)
            m_momentumIntervalHasSeenNonZeroDeltaEvent = true;

        // FIXME: <rdar://184036413> Momentum intervals should only start with non-zero deltas.
        if (m_momentumIntervalIsActive && ((!eventHasNonZeroDelta && m_momentumIntervalHasSeenNonZeroDeltaEvent) || event.momentumPhase() == WebWheelEvent::Phase::Ended))
            endMomentumSignpostInterval();
    }

    auto platformWheelEvent = platform(event);
    auto processingSteps = determineWheelEventProcessing(platformWheelEvent, rubberBandableEdges);
    if (!processingSteps.contains(WheelEventProcessingSteps::AsyncScrolling))
        return;

    if (scrollingTree && scrollingTree->scrollingPerformanceTestingEnabled())
        scrollingTree->setIsIgnoringMomentumScrollsDuringRubberBand(false);

    internalHandleWheelEvent(platformWheelEvent, processingSteps);

    if (scrollingTree && scrollingTree->scrollingPerformanceTestingEnabled() && scrollingTree->isIgnoringMomentumScrollsDuringRubberBand())
        endMomentumSignpostIntervalBecauseMomentumIsIgnored();
}

void RemoteLayerTreeEventDispatcher::didStartRubberbanding()
{
    endFingerDownSignpostInterval();
    endMomentumSignpostInterval();
}

void RemoteLayerTreeEventDispatcher::startDisplayDidRefreshCallbacks(PlatformDisplayID)
{
    ASSERT(!m_momentumEventDispatcherNeedsDisplayLink);
    m_momentumEventDispatcherNeedsDisplayLink = true;
    startOrStopDisplayLink();
}

void RemoteLayerTreeEventDispatcher::stopDisplayDidRefreshCallbacks(PlatformDisplayID)
{
    ASSERT(m_momentumEventDispatcherNeedsDisplayLink);
    m_momentumEventDispatcherNeedsDisplayLink = false;
    assertIsHeld(m_momentumEventDispatcherLock);
    if (m_momentumEventDispatcher)
        startOrStopDisplayLink();
}

#if ENABLE(MOMENTUM_EVENT_DISPATCHER_TEMPORARY_LOGGING)
void RemoteLayerTreeEventDispatcher::flushMomentumEventLoggingSoon()
{
    RunLoop::currentSingleton().dispatchAfter(1_s, [protectedThis = Ref { *this }] {
        Lock locker { protectedThis->m_momentumEventDispatcherLock };
        if (protectedThis->m_momentumEventDispatcher)
            protectedThis->m_momentumEventDispatcher->flushLog();
    });
}
#endif // ENABLE(MOMENTUM_EVENT_DISPATCHER_TEMPORARY_LOGGING)
#endif // ENABLE(MOMENTUM_EVENT_DISPATCHER)

} // namespace WebKit

#endif // PLATFORM(MAC)
