/*
 * Copyright (C) 2013, 2014 Apple Inc. All rights reserved.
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

#include "MessageReceiver.h"
#include "NativeWebWheelEvent.h"
#include "SameDocumentNavigationType.h"
#include "WebEvent.h"
#include "WebPageProxyIdentifier.h"
#include <WebCore/BoxExtents.h>
#include <WebCore/Color.h>
#include <WebCore/FloatRect.h>
#include <WebCore/FloatSize.h>
#include <WebCore/PageIdentifier.h>
#include <wtf/CheckedRef.h>
#include <wtf/MonotonicTime.h>
#include <wtf/RetainPtr.h>
#include <wtf/RunLoop.h>
#include <wtf/SwiftBridging.h>
#include <wtf/TZoneMalloc.h>
#include <wtf/WeakPtr.h>

#if PLATFORM(COCOA)
#include <wtf/BlockPtr.h>
#include <wtf/WeakObjCPtr.h>
#endif

#if PLATFORM(GTK)
#include <gtk/gtk.h>
#include <wtf/glib/GRefPtr.h>

#if USE(GTK4)
#include "GRefPtrGtk.h"
#endif
#endif

#if PLATFORM(COCOA)
OBJC_CLASS CALayer;

#if PLATFORM(IOS_FAMILY)
OBJC_CLASS UIGestureRecognizer;
OBJC_CLASS UIView;
OBJC_CLASS WKSwipeTransitionController;
OBJC_CLASS _UINavigationInteractiveTransitionBase;
OBJC_CLASS _UIViewControllerOneToOneTransitionContext;
OBJC_CLASS _UIViewControllerTransitionContext;
#else
OBJC_CLASS CAGradientLayer;
OBJC_CLASS NSEvent;
OBJC_CLASS NSView;
OBJC_CLASS WKSwipeCancellationTracker;
#endif

namespace WebCore {
class IOSurface;
}
#endif

namespace API {
class Navigation;
}

#if PLATFORM(MAC)
// A reference rather than a value: events are refcounted now, and this is only ever passed through,
// never stored.
typedef const WebKit::NativeWebWheelEvent& PlatformScrollEvent;
#elif PLATFORM(GTK)
typedef struct {
    WebCore::FloatSize delta;
    int32_t eventTime;
    GdkInputSource source;
    bool isEnd;
} PlatformGtkScrollData;
typedef PlatformGtkScrollData* PlatformScrollEvent;
#else
typedef void* PlatformScrollEvent;
#endif

namespace WebKit {

class SwipeProgressTracker;
class ViewSnapshot;
class WebBackForwardList;
#if ENABLE(BACK_FORWARD_LIST_SWIFT)
class WebBackForwardListWrapper;
#else
using WebBackForwardListWrapper = WebBackForwardList;
#endif
class WebBackForwardListItem;
class WebPageProxy;
class WebProcessProxy;

enum class WebEventPhase : uint8_t;

class ViewGestureController final : public IPC::MessageReceiver, public RefCounted<ViewGestureController> {
    WTF_MAKE_TZONE_ALLOCATED(ViewGestureController);
    WTF_MAKE_NONCOPYABLE(ViewGestureController);
public:
    static constexpr double defaultMinMagnification { 1 };
    static constexpr double defaultMaxMagnification { 3 };

    static Ref<ViewGestureController> create(WebPageProxy&);
    NODELETE static ViewGestureController* controllerForPage(WebPageProxyIdentifier);
    ~ViewGestureController();

    SWIFT_UNSAFE void ref() const final { RefCounted::ref(); }
    SWIFT_UNSAFE void deref() const final { RefCounted::deref(); }

    void platformInitialize();
    void platformTeardown();

    void disconnectFromProcess();
    void connectToProcess();

    enum class ViewGestureType {
        None,
#if !PLATFORM(IOS_FAMILY)
        Magnification,
#endif
#if PLATFORM(MAC)
        SmartMagnification,
#endif
        Swipe
    };

    enum class SwipeDirection : bool { Back, Forward };
    enum class DeferToConflictingGestures : bool { No, Yes };

    typedef uint64_t GestureID;

#if !PLATFORM(IOS_FAMILY)
    bool handleScrollWheelEvent(PlatformScrollEvent);
    void wheelEventWasNotHandledByWebCore(PlatformScrollEvent event) { m_pendingSwipeTracker.eventWasNotHandledByWebCore(event); }

    bool shouldIgnorePinnedState() { return m_pendingSwipeTracker.shouldIgnorePinnedState(); }
    void setShouldIgnorePinnedState(bool ignore) { m_pendingSwipeTracker.setShouldIgnorePinnedState(ignore); }

    bool canBeginOrContinueSwipe() const { return hasActiveSwipeGesture() || m_pendingSwipeTracker.isPending(); }

    bool isPhysicallySwipingLeft(SwipeDirection) const;

    double magnification() const;

    void prepareMagnificationGesture(WebCore::FloatPoint);
    void applyMagnification();

    bool hasActiveMagnificationGesture() const { return m_activeGestureType == ViewGestureType::Magnification; }
#endif

#if PLATFORM(MAC)
    void handleMagnificationGesture(double scale, WebEventPhase, WebCore::FloatPoint originInViewCoordinates, WebEventInputSource = WebEventInputSource::Default);
    void moveMagnificationOrigin(WebCore::FloatPoint originInViewCoordinates);
    void handleSmartMagnificationGesture(WebCore::FloatPoint gestureLocationInViewCoordinates);

    void setCustomSwipeViews(Vector<RetainPtr<NSView>> views) { m_customSwipeViews = WTF::move(views); }
    bool hasCustomSwipeViews() const { return !m_customSwipeViews.isEmpty(); }
    float customSwipeViewsWidth() const { return m_currentSwipeCustomViewBounds.width(); }
    const WebCore::FloatBoxExtent& customSwipeViewsObscuredContentInsets() const LIFETIME_BOUND { return m_customSwipeViewsObscuredContentInsets; }
    void setCustomSwipeViewsObscuredContentInsets(WebCore::FloatBoxExtent&& insets) { m_customSwipeViewsObscuredContentInsets = WTF::move(insets); }
    WebCore::FloatRect windowRelativeBoundsForCustomSwipeViews() const;
    void setDidMoveSwipeSnapshotCallback(BlockPtr<void (CGRect)>&& callback) { m_didMoveSwipeSnapshotCallback = WTF::move(callback); }

    SwipeProgressTracker* swipeProgressTracker() const LIFETIME_BOUND { return m_swipeProgressTracker.get(); }
#elif PLATFORM(IOS_FAMILY)
    bool isNavigationSwipeGestureRecognizer(UIGestureRecognizer *) const;
    void installSwipeHandler(UIView *gestureRecognizerView, UIView *swipingView);
    void beginSwipeGesture(_UINavigationInteractiveTransitionBase *, SwipeDirection);
    void willEndSwipeGesture(WebBackForwardListItem& targetItem, bool cancelled);
    void endSwipeGesture(WebBackForwardListItem* targetItem, _UIViewControllerTransitionContext *, bool cancelled);
    void willCommitPostSwipeTransitionLayerTree(bool);
    void setRenderTreeSize(uint64_t);
    bool isShowingSwipeSnapshotImage() const { return m_isShowingSwipeSnapshotImage; }
#elif PLATFORM(GTK)
    void setMagnification(double, WebCore::FloatPoint);
    void endMagnification();
#endif

    NODELETE void setAlternateBackForwardListSourcePage(WebPageProxy*);

    bool canSwipeInDirection(SwipeDirection, DeferToConflictingGestures) const;

    bool hasActiveSwipeGesture() const { return m_activeGestureType == ViewGestureType::Swipe; }

    WebCore::Color backgroundColorForCurrentSnapshot() const { return m_backgroundColorForCurrentSnapshot; }

    void didStartProvisionalLoadForMainFrame();
    void didFinishNavigation(API::Navigation* navigation) { didReachNavigationTerminalState(navigation); }
    void didFailNavigation(API::Navigation* navigation) { didReachNavigationTerminalState(navigation); }
    void didFirstVisuallyNonEmptyLayoutForMainFrame();
    void didRepaintAfterNavigation();
    void didHitRenderTreeSizeThreshold();
    void didRestoreScrollPosition();
    void didReachNavigationTerminalState(API::Navigation*);
    void didSameDocumentNavigationForMainFrame(SameDocumentNavigationType);

    void checkForActiveLoads();

    void removeSwipeSnapshot();
    void reset();

    void setSwipeGestureEnabled(bool enabled) { m_swipeGestureEnabled = enabled; }
    bool isSwipeGestureEnabled() { return m_swipeGestureEnabled; }

#if PLATFORM(GTK)
    void cancelSwipe();

    // Touchscreen swipes only navigate when they start at an edge of the view.
    enum class TouchSwipeEdge : uint8_t { None, Left, Right };
    void setTouchSwipeEdge(TouchSwipeEdge edge) { m_touchSwipeEdge = edge; }
    TouchSwipeEdge touchSwipeEdge() const { return m_touchSwipeEdge; }
#if USE(GTK4)
    void snapshot(GtkSnapshot*, GskRenderNode*);
#else
    void draw(cairo_t*, cairo_pattern_t*);
#endif
#endif

    // Testing
    bool beginSimulatedSwipeInDirectionForTesting(SwipeDirection);
    bool completeSimulatedSwipeInDirectionForTesting(SwipeDirection);
    bool didCallEndSwipeGesture() const { return m_didCallEndSwipeGesture; }

private:
    explicit ViewGestureController(WebPageProxy&);

    // IPC::MessageReceiver.
    void didReceiveMessage(IPC::Connection&, IPC::Decoder&) override;

    NODELETE static ViewGestureController* controllerForGesture(WebPageProxyIdentifier, GestureID);

    NODELETE static GestureID takeNextGestureID();
    void willBeginGesture(ViewGestureType);
    void didEndGesture();
    void resetState();

    void didStartProvisionalOrSameDocumentLoadForMainFrame();

#if PLATFORM(COCOA)
#if ENABLE(BACK_FORWARD_LIST_SWIFT)
    std::optional<WebBackForwardList> backForwardListForNavigation() const;
#else
    NODELETE WebBackForwardList* backForwardListForNavigation() const;
#endif
#endif

    class SnapshotRemovalTracker : public CanMakeCheckedPtr<SnapshotRemovalTracker> {
        WTF_DEPRECATED_MAKE_FAST_ALLOCATED(SnapshotRemovalTracker);
        WTF_OVERRIDE_DELETE_FOR_CHECKED_PTR(SnapshotRemovalTracker);
    public:
        enum Event : uint8_t {
            VisuallyNonEmptyLayout = 1 << 0,
            RenderTreeSizeThreshold = 1 << 1,
            RepaintAfterNavigation = 1 << 2,
            MainFrameLoad = 1 << 3,
            SubresourceLoads = 1 << 4,
            ScrollPositionRestoration = 1 << 5,
            SwipeAnimationEnd = 1 << 6
        };
        typedef uint8_t Events;

        SnapshotRemovalTracker();

        void start(Events, WTF::Function<void()>&&);
        void reset();

        void pause() { m_paused = true; }
        void resume();
        bool isPaused() const { return m_paused; }
        bool hasRemovalCallback() const { return !!m_removalCallback; }

        enum class ShouldIgnoreEventIfPaused : bool { No, Yes };
        bool eventOccurred(Events, ShouldIgnoreEventIfPaused = ShouldIgnoreEventIfPaused::Yes);
        bool cancelOutstandingEvent(Events);
        NODELETE bool hasOutstandingEvent(Event);

        void startWatchdog(Seconds);

        uint64_t renderTreeSizeThreshold() const { return m_renderTreeSizeThreshold; }
        void setRenderTreeSizeThreshold(uint64_t threshold) { m_renderTreeSizeThreshold = threshold; }

    private:
        static String eventsDescription(Events);
        void log(StringView) const;

        void fireRemovalCallbackImmediately();
        void fireRemovalCallbackIfPossible();
        void watchdogTimerFired();

        bool stopWaitingForEvent(Events, ASCIILiteral logReason, ShouldIgnoreEventIfPaused = ShouldIgnoreEventIfPaused::Yes);

        Events m_outstandingEvents { 0 };
        WTF::Function<void()> m_removalCallback;
        MonotonicTime m_startTime;

        uint64_t m_renderTreeSizeThreshold { 0 };

        RunLoop::Timer m_watchdogTimer;

        bool m_paused { true };
    };

#if PLATFORM(MAC)
    // Message handlers.
    void didCollectGeometryForSmartMagnificationGesture(WebCore::FloatPoint origin, WebCore::FloatRect absoluteTargetRect, WebCore::FloatRect visibleContentBounds, bool fitEntireRect, double viewportMinimumScale, double viewportMaximumScale);
#endif

#if !PLATFORM(IOS_FAMILY)
    void didCollectGeometryForMagnificationGesture(WebCore::FloatRect visibleContentBounds, bool frameHandlesMagnificationGesture);

    void endMagnificationGesture();

    NODELETE WebCore::FloatPoint scaledMagnificationOrigin(WebCore::FloatPoint origin, double scale);

    std::optional<bool> platformEventShouldCancelSwipe(PlatformScrollEvent, WebCore::FloatSize);

    void startSwipeGesture(PlatformScrollEvent, SwipeDirection);
    void trackSwipeGesture(PlatformScrollEvent, SwipeDirection, RefPtr<WebBackForwardListItem>);

    void beginSwipeGesture(WebBackForwardListItem* targetItem, SwipeDirection);
    void handleSwipeGesture(WebBackForwardListItem* targetItem, double progress, SwipeDirection);

    void willEndSwipeGesture(WebBackForwardListItem& targetItem, bool cancelled);
    void endSwipeGesture(WebBackForwardListItem* targetItem, bool cancelled);
    NODELETE bool shouldUseSnapshotForSize(ViewSnapshot&, WebCore::FloatSize swipeLayerSize, WebCore::FloatBoxExtent obscuredContentInsets);

#if PLATFORM(MAC)
    static double resistanceForDelta(double deltaScale, double currentScale, double minMagnification, double maxMagnification);

    RetainPtr<CALayer> determineSnapshotLayerParent() const;
    RetainPtr<CALayer> determineLayerAdjacentToSnapshotForParent(SwipeDirection, CALayer* snapshotLayerParent) const;
    void applyDebuggingPropertiesToSwipeViews();
    void didMoveSwipeSnapshotLayer();
#endif

    void requestRenderTreeSizeNotificationIfNeeded();
    void forceRepaintIfNeeded();

    class PendingSwipeTracker {
    public:
        PendingSwipeTracker(WebPageProxy&, ViewGestureController&);
        bool handleEvent(PlatformScrollEvent);
        void eventWasNotHandledByWebCore(PlatformScrollEvent);

        NODELETE void reset(ASCIILiteral resetReasonForLogging);

        bool shouldIgnorePinnedState() { return m_shouldIgnorePinnedState; }
        void setShouldIgnorePinnedState(bool ignore) { m_shouldIgnorePinnedState = ignore; }

        bool isPending() const { return m_state != State::None; }

    private:

        bool tryToStartSwipe(PlatformScrollEvent);
        bool scrollEventCanBecomeSwipe(PlatformScrollEvent, SwipeDirection&);

        bool scrollEventCanStartSwipe(PlatformScrollEvent);
        bool scrollEventCanEndSwipe(PlatformScrollEvent);
        bool scrollEventCanInfluenceSwipe(PlatformScrollEvent);
        WebCore::FloatSize scrollEventGetScrollingDeltas(PlatformScrollEvent);

        enum class State : uint8_t {
            None,
            WaitingForWebCore,
            InsufficientMagnitude
        };
        static ASCIILiteral stateToString(State);

        State m_state { State::None };
        SwipeDirection m_direction;
        WebCore::FloatSize m_cumulativeDelta;

        bool m_shouldIgnorePinnedState { false };

        WeakRef<ViewGestureController> m_viewGestureController;
        WeakRef<WebPageProxy> m_webPageProxy;
    };
#endif

#if PLATFORM(GTK)
    GRefPtr<GtkStyleContext> createStyleContext(const char*);
#endif

#if PLATFORM(COCOA)
    RefPtr<WebBackForwardListItem> itemForSwipeDirection(SwipeDirection) const;
#endif

    WeakPtr<WebPageProxy> m_webPageProxy;
    WebPageProxyIdentifier m_webPageProxyIdentifier;
    Markable<WebCore::PageIdentifier> m_webPageIDInMainFrameProcess;
    WeakPtr<WebProcessProxy> m_mainFrameProcess;
    ViewGestureType m_activeGestureType { ViewGestureType::None };

    bool m_swipeGestureEnabled { true };

    RunLoop::Timer m_swipeActiveLoadMonitoringTimer;

    WebCore::Color m_backgroundColorForCurrentSnapshot;

    WeakPtr<WebPageProxy> m_alternateBackForwardListSourcePage;
    RefPtr<WebPageProxy> m_webPageProxyForBackForwardListForCurrentSwipe;

    RefPtr<API::Navigation> m_pendingNavigation;

    GestureID m_currentGestureID;

#if !PLATFORM(IOS_FAMILY)
    RefPtr<ViewSnapshot> m_currentSwipeSnapshot;

    PendingSwipeTracker m_pendingSwipeTracker;

    bool m_hasOutstandingRepaintRequest { false };

    double m_magnification { 1 };
    WebCore::FloatPoint m_magnificationOrigin;

    double m_initialMagnification { 1 };
    WebCore::FloatPoint m_initialMagnificationOrigin;
    std::optional<WebEventInputSource> m_magnificationGestureInputSource;
#endif

#if PLATFORM(MAC)
    WebCore::FloatRect m_lastSmartMagnificationUnscaledTargetRect;
    bool m_lastMagnificationGestureWasSmartMagnification { false };
    WebCore::FloatPoint m_lastSmartMagnificationOrigin;
#endif

#if !PLATFORM(IOS_FAMILY)
    WebCore::FloatRect m_visibleContentRect;
    bool m_visibleContentRectIsValid { false };
    bool m_frameHandlesMagnificationGesture { false };
#endif

#if PLATFORM(MAC)
    RetainPtr<WKSwipeCancellationTracker> m_swipeCancellationTracker;
    RetainPtr<CALayer> m_swipeLayer;
    RetainPtr<CALayer> m_swipeSnapshotLayer;
    RetainPtr<CAGradientLayer> m_swipeShadowLayer;
    RetainPtr<CALayer> m_swipeDimmingLayer;
    Vector<RetainPtr<CALayer>> m_currentSwipeLiveLayers;

    Vector<RetainPtr<NSView>> m_customSwipeViews;
    WebCore::FloatBoxExtent m_customSwipeViewsObscuredContentInsets;
    WebCore::FloatRect m_currentSwipeCustomViewBounds;

    BlockPtr<void (CGRect)> m_didMoveSwipeSnapshotCallback;

    friend class SwipeProgressTracker;
    std::unique_ptr<SwipeProgressTracker> m_swipeProgressTracker;
#elif PLATFORM(IOS_FAMILY)
    WeakObjCPtr<UIView> m_liveSwipeView;
    RetainPtr<UIView> m_liveSwipeViewClippingView;
    RetainPtr<UIView> m_snapshotView;
    RetainPtr<UIView> m_transitionContainerView;
    const RetainPtr<WKSwipeTransitionController> m_swipeInteractiveTransitionDelegate;
    RetainPtr<_UIViewControllerOneToOneTransitionContext> m_swipeTransitionContext;
    uint64_t m_snapshotRemovalTargetRenderTreeSize { 0 };
    bool m_didCallWillEndSwipeGesture { false };
    bool m_isShowingSwipeSnapshotImage { false };
#endif

#if PLATFORM(GTK)
    class SwipeProgressTracker {
    public:
        SwipeProgressTracker(WebPageProxy&, ViewGestureController&);
        void startTracking(RefPtr<WebBackForwardListItem>&&, SwipeDirection);
        void reset();
        bool handleEvent(PlatformScrollEvent);
        float progress() const { return m_progress; }
        SwipeDirection direction() const { return m_direction; }

    private:
        enum class State {
            None,
            Pending,
            Scrolling,
            Animating,
            Finishing
        };

        bool shouldCancel();

        void startAnimation();
        gboolean onAnimationTick(GdkFrameClock*);
        void endAnimation();

        State m_state { State::None };

        SwipeDirection m_direction { SwipeDirection::Back };
        RefPtr<WebBackForwardListItem> m_targetItem;
        unsigned m_tickCallbackID { 0 };

        Seconds m_prevTime;
        double m_velocity { 0 };
        double m_distance { 0 };

        Seconds m_startTime;
        Seconds m_endTime;

        float m_progress { 0 };
        float m_startProgress { 0 };
        float m_endProgress { 0 };
        bool m_cancelled { false };

        WeakRef<ViewGestureController> m_viewGestureController;
        WeakRef<WebPageProxy> m_webPageProxy;
    };

    SwipeProgressTracker m_swipeProgressTracker;

#if USE(GTK4)
    GRefPtr<GskRenderNode> m_currentSwipeSnapshotPattern;
#else
    RefPtr<cairo_pattern_t> m_currentSwipeSnapshotPattern;
    RefPtr<cairo_pattern_t> m_swipeDimmingPattern;
    RefPtr<cairo_pattern_t> m_swipeShadowPattern;
    RefPtr<cairo_pattern_t> m_swipeBorderPattern;
    RefPtr<cairo_pattern_t> m_swipeOutlinePattern;

    int m_swipeShadowSize;
    int m_swipeBorderSize;
    int m_swipeOutlineSize;
    GRefPtr<GtkCssProvider> m_cssProvider;
#endif
    TouchSwipeEdge m_touchSwipeEdge { TouchSwipeEdge::None };
#endif // PLATFORM(GTK)

    bool m_isConnectedToProcess { false };
    bool m_didStartProvisionalLoad { false };

    bool m_didCallEndSwipeGesture { false };
    bool m_removeSnapshotImmediatelyWhenGestureEnds { false };

    const UniqueRef<SnapshotRemovalTracker> m_snapshotRemovalTracker;
    WTF::Function<void()> m_loadCallback;
} DERIVED_CLASS_SWIFT_SHARED_REFERENCE(refViewGestureController, derefViewGestureController);

} // namespace WebKit

#if !ENABLE(SWIFT_BASE_CLASS_ANNOTATIONS)
SWIFT_UNSAFE inline void refViewGestureController(WebKit::ViewGestureController* WTF_NONNULL obj)
{
    obj->ref();
}

SWIFT_UNSAFE inline void derefViewGestureController(WebKit::ViewGestureController* WTF_NONNULL obj)
{
    obj->deref();
}
#endif
