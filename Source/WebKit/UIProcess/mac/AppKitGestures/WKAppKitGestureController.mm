/*
 * Copyright (C) 2025 Apple Inc. All rights reserved.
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
#import "WKAppKitGestureController.h"

#if HAVE(APPKIT_GESTURES_SUPPORT)

#import "AppKitSPI.h"
#import "DrawingAreaProxy.h"
#import "GestureTypes.h"
#import "ImageAnalysisUtilities.h"
#import "InteractionInformationAtPosition.h"
#import "InteractionInformationRequest.h"
#import "MomentumEventDispatcher.h"
#import "NativeWebGestureEvent.h"
#import "NativeWebWheelEvent.h"
#import "PositionInformationManager.h"
#import "RemoteLayerTreeDrawingAreaProxy.h"
#import "RemoteLayerTreeNode.h"
#import "RemoteScrollingTreeCocoa.h"
#import "ScrollingAccelerationCurve.h"
#import "TextRecognitionUpdateResult.h"
#import "ViewGestureController.h"
#import "WKClickHighlightController.h"
#import "WKClickHighlightView.h"
#import "WKDeferringGestureRecognizer.h"
#import "WKMouseTrackingGestureRecognizer.h"
#import "WKPointerTrackingGestureRecognizer.h"
#import "WKPressGestureRecognizer.h"
#import "WKWebView.h"
#import "WKWebViewInternal.h"
#import "WebEventFactory.h"
#import "WebEventModifier.h"
#import "WebEventType.h"
#import "WebKit-Swift.h"
#import "WebMouseEvent.h"
#import "WebPageProxy.h"
#import "WebPreferences.h"
#import "WebViewImpl.h"
#import "WebWheelEvent.h"
#import <Carbon/Carbon.h>
#import <QuartzCore/CADisplayLink.h>
#import <WebCore/Color.h>
#import <WebCore/ElementContext.h>
#import <WebCore/FloatPoint.h>
#import <WebCore/FloatQuad.h>
#import <WebCore/FloatSize.h>
#import <WebCore/IntPoint.h>
#import <WebCore/IntSize.h>
#import <WebCore/PlatformEventFactoryMac.h>
#import <WebCore/PointerID.h>
#import <WebCore/Scrollbar.h>
#import <WebCore/TextRecognitionResult.h>
#import <source_location>
#import <wtf/BlockPtr.h>
#import <wtf/CheckedPtr.h>
#import <wtf/MainThread.h>
#import <wtf/Markable.h>
#import <wtf/MathExtras.h>
#import <wtf/MonotonicTime.h>
#import <wtf/RefCounted.h>
#import <wtf/RefPtr.h>
#import <wtf/RetainPtr.h>
#import <wtf/Scope.h>
#import <wtf/UUID.h>
#import <wtf/WeakObjCPtr.h>

#define WK_APPKIT_GESTURE_CONTROLLER_RELEASE_LOG(pageID, fmt, ...) RELEASE_LOG(ViewGestures, "[pageProxyID=%llu] %s: " fmt, pageID, std::source_location::current().function_name(), ##__VA_ARGS__)
#define WK_APPKIT_GESTURE_CONTROLLER_RELEASE_LOG_DEBUG(pageID, fmt, ...) RELEASE_LOG_DEBUG(ViewGestures, "[pageProxyID=%llu] %s: " fmt, pageID, std::source_location::current().function_name(), ##__VA_ARGS__)
#define WK_APPKIT_GESTURE_CONTROLLER_RELEASE_LOG_ERROR(pageID, fmt, ...) RELEASE_LOG_ERROR(ViewGestures, "[pageProxyID=%llu] %s: " fmt, pageID, std::source_location::current().function_name(), ##__VA_ARGS__)

static constexpr int sharedPositionInformationToleranceRadius = 15;
static constexpr int panPositionInformationToleranceRadius = sharedPositionInformationToleranceRadius;
static constexpr int mouseDownPositionInformationToleranceRadius = sharedPositionInformationToleranceRadius;

static WebCore::FloatSize translationInView(NSPanGestureRecognizer *gesture, WKWebView *view)
{
    auto translation = WebCore::toFloatSize(WebCore::FloatPoint { [gesture translationInView:view] });
    [gesture setTranslation:NSZeroPoint inView:view];
    return translation;
}

static WebKit::WebEventPhase toWebEventPhase(NSGestureRecognizerState state)
{
    using enum WebKit::WebEventPhase;
    switch (state) {
    case NSGestureRecognizerStatePossible:
        return MayBegin;
    case NSGestureRecognizerStateBegan:
        return Began;
    case NSGestureRecognizerStateChanged:
        return Changed;
    case NSGestureRecognizerStateEnded:
        return Ended;
    case NSGestureRecognizerStateCancelled:
    case NSGestureRecognizerStateFailed:
        return Cancelled;
    default:
        ASSERT_NOT_REACHED();
        return None;
    }
}

static WebCore::FloatSize toRawPlatformDelta(WebCore::FloatSize delta)
{
    // rawPlatformDelta uses IOHIDEvent coordinate conventions, which have the opposite
    // sign from WebKit's delta field. This matches WebEventFactory.mm which negates
    // IOHIDEventFieldScrollX/Y values when extracting rawPlatformDelta from real events.
    return -delta;
}

static bool representsDraggableElement(const WebKit::InteractionInformationAtPosition& info)
{
    return info.isLink || info.isImage || info.isAttachment || info.isDHTMLDraggable || info.isColorInput || info.prefersDraggingOverTextSelection;
}

static bool isAnalyzableImageForLiveText(const WebKit::InteractionInformationAtPosition& info)
{
    return info.isImage && info.image && info.hostImageOrVideoElementContext && !info.isAnimatedImage && !info.isContentEditable;
}

static bool representsSelectableContent(const WebKit::InteractionInformationAtPosition& info)
{
    return info.isSelectable() || info.isFocusableWithSelectableText();
}

static bool prefersDirectManipulation(const WebKit::InteractionInformationAtPosition& info)
{
    bool prefersInteraction = info.isRangeInput || info.isARIASlider || info.hasDirectionalResizeCursor || info.isInResizeControl || info.isCustomSlider;
#if ENABLE(MODEL_ELEMENT_STAGE_MODE)
    prefersInteraction = prefersInteraction || info.isInteractiveModel;
#endif
    return prefersInteraction;
}

static BOOL isBuiltInScrollViewPanGestureRecognizer(NSGestureRecognizer *recognizer)
{
    static Class scrollViewPanGestureClass = NSClassFromString(@"NSScrollViewPanGestureRecognizer");
    return [recognizer isKindOfClass:scrollViewPanGestureClass];
}

static bool representsSecondaryClickableElement(const WebKit::InteractionInformationAtPosition& info)
{
    if (prefersDirectManipulation(info))
        return false;

    if (representsSelectableContent(info))
        return true;

    if (info.shouldTreatLongClickAsSecondaryClickQuirk)
        return true;

    if (info.isImage)
        return true;

    return info.isOverVideo && info.selectability != WebKit::InteractionInformationAtPosition::Selectability::UnselectableDueToFocusableElement;
}

namespace WebKit {

// The outcome of the image-analysis preflight, used to resolve the two image-analysis deferring
// gestures. Over an image we defer both text selection and the drag / context-menu fallback until
// analysis finishes, then resolve them oppositely.
enum class ImageAnalysisDeferralOutcome : uint8_t {
    NotApplicable, // Not an image (or the press was abandoned): influence neither deferral.
    NoText, // Image without selectable text: prevent text selection; allow drag / context menu.
    FoundText, // Image with selectable text: allow text selection; prevent drag / context menu.
};

enum class ImageAnalysisDeferralState : uint8_t {
    Undecided,
    Deferring,
    GestureFailed,
};

struct CompletedImageAnalysis {
    WebCore::ElementContext element;
    ImageAnalysisDeferralOutcome outcome;

    std::optional<ImageAnalysisDeferralOutcome> outcomeFor(const std::optional<WebCore::ElementContext>& hostElement) const
    {
        if (!hostElement || !element.isSameElement(*hostElement))
            return std::nullopt;
        return outcome;
    }
};

} // namespace WebKit

@interface WKAppKitGestureController (ImageAnalysisDeferralResolution)
- (void)_resolveImageAnalysisDeferralsWithOutcome:(WebKit::ImageAnalysisDeferralOutcome)outcome;
@end

namespace WebKit {

// Keeps the image-analysis deferrals open for the lifetime of an in-flight analysis. When the last
// reference is dropped (analysis finished or abandoned), it resolves both deferrals on the main run
// loop according to the recorded outcome. Mirrors the iOS ImageAnalysisGestureDeferralToken.
class ImageAnalysisGestureDeferralToken final : public RefCounted<ImageAnalysisGestureDeferralToken> {
public:
    static RefPtr<ImageAnalysisGestureDeferralToken> create(WKAppKitGestureController *controller)
    {
        return adoptRef(*new ImageAnalysisGestureDeferralToken(controller));
    }

    ~ImageAnalysisGestureDeferralToken()
    {
        ensureOnMainRunLoop([controller = m_controller, outcome = m_outcome] {
            if (RetainPtr strongController = controller.get())
                [strongController _resolveImageAnalysisDeferralsWithOutcome:outcome];
        });
    }

    void setOutcome(ImageAnalysisDeferralOutcome outcome) { m_outcome = outcome; }

private:
    explicit ImageAnalysisGestureDeferralToken(WKAppKitGestureController *controller)
        : m_controller(controller)
    {
    }

    WeakObjCPtr<WKAppKitGestureController> m_controller;
    ImageAnalysisDeferralOutcome m_outcome { ImageAnalysisDeferralOutcome::NotApplicable };
};

} // namespace WebKit

#if ENABLE(MOMENTUM_EVENT_DISPATCHER)

@interface WKAppKitGestureController (MomentumEventGeneration)
- (void)_generatedMomentumDidEnd;
@end

namespace WebKit {
class AppKitGestureMomentumEventGenerator;
}

@interface WKAppKitGestureMomentumDisplayLinkTarget : NSObject
- (instancetype)initWithGenerator:(WebKit::AppKitGestureMomentumEventGenerator&)generator;
- (void)invalidate;
- (void)displayLinkFired:(CADisplayLink *)displayLink;
@end

namespace WebKit {

class AppKitGestureMomentumEventGenerator final : public MomentumEventDispatcher::Client {
    WTF_MAKE_TZONE_ALLOCATED_INLINE(AppKitGestureMomentumEventGenerator);
    WTF_OVERRIDE_DELETE_FOR_CHECKED_PTR(AppKitGestureMomentumEventGenerator);
public:
    explicit AppKitGestureMomentumEventGenerator(WKAppKitGestureController *controller)
        : m_controller(controller)
        , m_dispatcher(makeUnique<MomentumEventDispatcher>(*this))
    {
    }

    bool isActive() const { return m_isActive; }

    void start(WebPageProxy& page, const NativeWebWheelEvent& event)
    {
        ASSERT(event.momentumPhase() == WebWheelEvent::Phase::Began);

        interrupt();

        m_pageIdentifier = page.webPageIDInMainFrameProcess();
        m_displayID = page.displayID().value_or(0);

        auto curve = ScrollingAccelerationCurve::fromNativeWheelEvent(event).or_else([] {
            return ScrollingAccelerationCurve::fallbackCurve();
        });
        m_dispatcher->setScrollingAccelerationCurve(*m_pageIdentifier, WTF::move(curve));

        RefPtr drawingArea = page.drawingArea();
        m_dispatcher->pageScreenDidChange(*m_pageIdentifier, m_displayID, drawingArea ? drawingArea->displayNominalFramesPerSecond() : std::nullopt);

        m_dispatcher->handleWheelEvent(*m_pageIdentifier, event, { });
    }

    void interrupt()
    {
        if (!m_isActive)
            return;

        auto timestamp = MonotonicTime::now();
        Ref event = WebWheelEvent::create({ WebEventType::Wheel, { }, timestamp }, {
            .granularity = WebWheelEvent::Granularity::ScrollByPixelWheelEvent,
            .directionInvertedFromDevice = false,
            .phase = WebWheelEvent::Phase::Cancelled,
            .momentumPhase = WebWheelEvent::Phase::None,
            .hasPreciseScrollingDeltas = true,
            .scrollCount = 1,
            .ioHIDEventTimestamp = timestamp,
            .rawPlatformDelta = std::nullopt,
            .momentumEndType = WebWheelEvent::MomentumEndType::Interrupted,
            .inputSource = WebEventInputSource::Touch,
        });
        m_dispatcher->handleWheelEvent(*m_pageIdentifier, event, { });
        ASSERT(!m_isActive);
    }

    void displayDidRefresh()
    {
        m_dispatcher->displayDidRefresh(m_displayID);
    }

private:
    void handleSyntheticWheelEvent(WebCore::PageIdentifier, const WebWheelEvent& event, WebCore::RectEdges<WebCore::RubberBandingBehavior>) final
    {
        // The controller sends the momentum Began event itself, since the scrolling thread needs its
        // rawPlatformDelta to start its own curve.
        if (event.momentumPhase() == WebWheelEvent::Phase::Began)
            return;

        RetainPtr webView = [m_controller.get() webView];
        if (!webView)
            return;

        [webView _protectedPage]->handleNativeWheelEvent(NativeWebWheelEvent::create(event));
    }

    void startDisplayDidRefreshCallbacks(WebCore::PlatformDisplayID) final
    {
        m_isActive = true;

        RetainPtr webView = [m_controller.get() webView];
        if (!webView || m_displayLink)
            return;

        m_displayLinkTarget = adoptNS([[WKAppKitGestureMomentumDisplayLinkTarget alloc] initWithGenerator:*this]);
        m_displayLink = [webView displayLinkWithTarget:m_displayLinkTarget.get() selector:@selector(displayLinkFired:)];
        [m_displayLink addToRunLoop:NSRunLoop.mainRunLoop forMode:NSRunLoopCommonModes];
    }

    void stopDisplayDidRefreshCallbacks(WebCore::PlatformDisplayID) final
    {
        [std::exchange(m_displayLink, nil) invalidate];
        [std::exchange(m_displayLinkTarget, nil) invalidate];
    }

    void didEndSyntheticMomentumScrolling() final
    {
        m_isActive = false;
        [m_controller.get() _generatedMomentumDidEnd];
    }

#if ENABLE(MOMENTUM_EVENT_DISPATCHER_TEMPORARY_LOGGING)
    void flushMomentumEventLoggingSoon() final { }
#endif

    WeakObjCPtr<WKAppKitGestureController> m_controller;
    Markable<WebCore::PageIdentifier> m_pageIdentifier;
    WebCore::PlatformDisplayID m_displayID { 0 };
    bool m_isActive { false };
    RetainPtr<WKAppKitGestureMomentumDisplayLinkTarget> m_displayLinkTarget;
    RetainPtr<CADisplayLink> m_displayLink;
    const std::unique_ptr<MomentumEventDispatcher> m_dispatcher;
};

} // namespace WebKit

// The display link retains its target, so this keeps it from retaining the gesture controller.
@implementation WKAppKitGestureMomentumDisplayLinkTarget {
    CheckedPtr<WebKit::AppKitGestureMomentumEventGenerator> _generator;
}

- (instancetype)initWithGenerator:(WebKit::AppKitGestureMomentumEventGenerator&)generator
{
    if (!(self = [super init]))
        return nil;

    _generator = &generator;
    return self;
}

- (void)invalidate
{
    _generator = nullptr;
}

- (void)displayLinkFired:(CADisplayLink *)displayLink
{
    if (CheckedPtr generator = _generator)
        generator->displayDidRefresh();
}

@end

#endif // ENABLE(MOMENTUM_EVENT_DISPATCHER)

static NSString *gestureLogDescription(NSGestureRecognizer *gesture)
{
    return [WKAppKitGestureController loggingDescriptionForGestureRecognizer:gesture];
}

@interface WKAppKitGestureController () <NSGestureRecognizerDelegatePrivate, WKClickHighlightControllerDelegate, WKPointerTrackingGestureRecognizerDelegate, WKPressGestureRecognizerDelegate>
@end

@implementation WKAppKitGestureController {
    WeakObjCPtr<WKWebView> _view;

    RetainPtr<NSPanGestureRecognizer> _panGestureRecognizer;
    std::array<RetainPtr<WKMouseTrackingGestureRecognizer>, 2> _mouseTrackingGestureRecognizers;

    RetainPtr<NSPressGestureRecognizer> _singleClickGestureRecognizer;
    RetainPtr<NSClickGestureRecognizer> _doubleClickGestureRecognizer;
    RetainPtr<NSClickGestureRecognizer> _domDoubleClickGestureRecognizer;

    // Auxiliary gesture recognizers to support context menus.
    RetainPtr<NSPressGestureRecognizer> _secondaryClickGestureRecognizer;
    RetainPtr<WKDeferringGestureRecognizer> _secondaryClickDeferringGestureRecognizer;

    // Auxiliary gesture recognizers to support drag-and-drop.
    RetainPtr<NSGestureRecognizer> _textSelectionDragGesture;
    RetainPtr<WKDeferringGestureRecognizer> _dragDeferringGestureRecognizer;

    RetainPtr<WKDeferringGestureRecognizer> _enclosingScrollViewPanDeferringGestureRecognizer;

    bool _isMomentumActive;
    bool _lastPanWheelEventWasHandledByViewGestureController;
    bool _caughtDeceleratingScroll;
    bool _suppressNextPanScrollDelta;

    bool _potentialTapInProgress;
    bool _isSuppressingSingleClickGestureForTextSelection;

    std::optional<WebKit::TransactionID> _layerTreeTransactionIdAtLastInteractionStart;
    Markable<WebKit::TapIdentifier> _latestTapID;
    RetainPtr<WKClickHighlightController> _clickHighlightController;

    // FIXME: Avoid bloat in WKAppKitGestureController by introducing a separate
    // gesture delegate that exclusively manages the mouse tracking recognizers.
    //
    // See -mouseTrackingGestureRecognized: where this state is used to transition
    // between tracking gestures when an active gesture's tracking conditions change.
    WeakObjCPtr<WKMouseTrackingGestureRecognizer> _activeMouseTrackingGestureRecognizer;
    bool _mouseTrackingHasSentMouseDown;
    bool _mouseTrackingSendsMouseMoves;
    bool _mayHaveHoverActivatedByClick;
    WebCore::FloatPoint _mouseTrackingStartLocationInWindow;
    bool _mouseTrackingIsSuppressedForTransformGesture;
    bool _contentDeclinedTransformGesture;
    MonotonicTime _lastTransformGestureDriveTime;

    RetainPtr<WKPressGestureRecognizer> _dragPressGestureRecognizer;

    RetainPtr<WKPointerTrackingGestureRecognizer> _pointerTrackingGestureRecognizer;
    RetainPtr<WKDeferringGestureRecognizer> _pointerDownDeferringGestureRecognizer;
    bool _isTrackingPointer;
    bool _trackedPointerHasMoved;
    NSPoint _trackedPointerStartLocationInWindow;
    NSPoint _trackedPointerLastLocationInWindow;

    RetainPtr<NSDraggingSession> _gestureDraggingSession;
    BlockPtr<void(NSDraggingSession *)> _textSelectionDragCompletionHandler;
    bool _dragGestureHasSentMouseDown;
    bool _dragGestureDidReceiveDragStart;
    uint64_t _dragIdentifier;

    RetainPtr<WKPressGestureRecognizer> _imageAnalysisGestureRecognizer;
    RetainPtr<WKDeferringGestureRecognizer> _imageAnalysisTextSelectionDeferringGestureRecognizer;
    RetainPtr<WKDeferringGestureRecognizer> _imageAnalysisDragAndContextMenuDeferringGestureRecognizer;

    std::optional<WebKit::CompletedImageAnalysis> _lastCompletedImageAnalysis;
    WebKit::ImageAnalysisDeferralState _imageAnalysisDeferralState;

    std::unique_ptr<WebKit::PositionInformationManager> _positionInformationManager;
    std::unique_ptr<WebKit::WKFastScrollTracker> _fastScrollTracker;
    std::unique_ptr<WebKit::WKDirectionalScrollLockTracker> _directionalScrollLockTracker;
#if ENABLE(MOMENTUM_EVENT_DISPATCHER)
    std::unique_ptr<WebKit::AppKitGestureMomentumEventGenerator> _momentumEventGenerator;
#endif

    RetainPtr<NSMagnificationGestureRecognizer> _magnificationGestureRecognizer;
#if ENABLE(MAC_GESTURE_EVENTS)
    RetainPtr<NSRotationGestureRecognizer> _rotationGestureRecognizer;
#endif

    // FIXME: <webkit.org/b/321828> Avoid further bloating this class and instead manage state through a separate/independent entity.
    // Magnification and rotation GRs report their values cumulatively over a gesture.
    // These variables track the last reported value so that we can forward deltas.
    double _lastCumulativeMagnification;
    double _lastCumulativeRotation;

    BOOL _everMagnifiedDuringCurrentGesture;
}

- (OptionSet<WebCore::TouchAction>)_touchActionsForPoint:(WebCore::FloatPoint&&)point
{
    RetainPtr webView = _view.get();
    if (!webView)
        return WebCore::TouchAction::Auto;

    RefPtr remoteDrawingArea = dynamicDowncast<WebKit::RemoteLayerTreeDrawingAreaProxy>([webView _protectedPage]->drawingArea());
    if (!remoteDrawingArea)
        return WebCore::TouchAction::Auto;

    RetainPtr rootLayer = remoteDrawingArea->remoteLayerTreeHost().rootLayer();
    if (!rootLayer)
        return WebCore::TouchAction::Auto;

    return WebKit::eventRegionForPoint(rootLayer, point).transform([point = WTF::move(point)](const WebCore::EventRegion& eventRegion) mutable {
        return eventRegion.touchActionsForPoint(WebCore::roundedIntPoint(WTF::move(point)));
    }).value_or(WebCore::TouchAction::Auto);
}

enum class PanAxis : uint8_t {
    Horizontal = 1 << 0,
    Vertical = 1 << 1,
};

- (OptionSet<PanAxis>)_touchActionsAllowedPanningAxesAtPoint:(WebCore::FloatPoint&&)point
{
    auto touchActions = [self _touchActionsForPoint:WTF::move(point)];
    using enum WebCore::TouchAction;
    bool canPanHorizontally = touchActions.containsAny({ Auto, Manipulation, PanX });
    bool canPanVertically = touchActions.containsAny({ Auto, Manipulation, PanY });

    OptionSet<PanAxis> allowedAxes;
    if (canPanHorizontally)
        allowedAxes |= PanAxis::Horizontal;
    if (canPanVertically)
        allowedAxes |= PanAxis::Vertical;

    return allowedAxes;
}

- (BOOL)_touchActionsAllowPanningAtPoint:(WebCore::FloatPoint&&)point
{
    return !![self _touchActionsAllowedPanningAxesAtPoint:WTF::move(point)];
}

- (BOOL)panGestureRecognizerCanScroll
{
    RetainPtr webView = _view.get();
    if (!webView)
        return NO;

    return [self _touchActionsAllowPanningAtPoint:WebCore::FloatPoint { [_panGestureRecognizer locationInView:webView] }];
}

- (BOOL)magnificationGestureRecognizerCanZoom
{
    RetainPtr webView = _view.get();
    if (!webView)
        return NO;

    auto touchActions = [self _touchActionsForPoint:WebCore::FloatPoint { [_magnificationGestureRecognizer locationInView:webView] }];
    using enum WebCore::TouchAction;
    return touchActions.containsAny({ Auto, Manipulation, PinchZoom });
}

- (BOOL)prefersUnlockedScroll:(NSPanGestureRecognizer *)gesture
{
    return [gesture touches].count > 1;
}

- (WebKit::RefreshControllerEligibility)refreshControllerEligibility:(NSPanGestureRecognizer *)gesture
{
    using enum WebKit::RefreshControllerEligibility;
    return [gesture touches].count == 1 ? Eligible : Ineligible;
}

- (BOOL)prefersForwardingToGestureController:(NSPanGestureRecognizer *)gesture
{
    return [gesture touches].count == 1;
}

- (BOOL)supportsMomentumScroll:(NSPanGestureRecognizer *)gesture
{
    return [gesture touches].count == 1;
}

- (NSString *)nameForMouseTrackingGesture:(NSPressGestureRecognizer *)gesture
{
    if ([gesture numberOfTouchesRequired] == 1)
        return @"WKMouseTrackingGestureSingle";
    if ([gesture numberOfTouchesRequired] > 1)
        return @"WKMouseTrackingGestureMultiple";

    ASSERT_NOT_REACHED();
    return @"WKMouseTrackingGestureUnknown";
}

- (BOOL)mouseTrackingGestureRecognizerCanTrack:(NSPressGestureRecognizer *)gesture
{
    RetainPtr webView = _view.get();
    if (!webView)
        return NO;

    if ([gesture numberOfTouchesRequired] <= 1)
        return YES;

    // If the web content permits panning, the pan GR will win.
    // This multi-touch tracking recognizer covers the remaining case, where
    // the content has opted out of panning. Web apps typically depend on
    // touch/pointer/mousemove events for a notion of "translation" in this
    // case, such as on maps.apple.com. As such, we complement the logic here
    // with the predicate in -panGestureRecognizerCanScroll.
    return ![self _touchActionsAllowPanningAtPoint:WebCore::FloatPoint { [gesture locationInView:webView] }];
}

// FIXME: rdar://185815023 (-[NSRotationGestureRecognizer locationInView:] should reflect live centroid of the gesture)
// The rotation GR's -locationInView: does not reflect its live centroid over
// the course of a twist, so we compute it directly and use it to feed our
// gesture machinery. Otherwise, the rotation and magnification locations stomp
// over each other in ViewGestureController.
- (WebCore::FloatPoint)gestureCentroidInWindowForGesture:(NSGestureRecognizer *)gesture
{
    RetainPtr<NSArray> touches;
    if (RetainPtr magnificationGesture = dynamic_objc_cast<NSMagnificationGestureRecognizer>(gesture))
        touches = [magnificationGesture touches];
    else if (RetainPtr rotationGesture = dynamic_objc_cast<NSRotationGestureRecognizer>(gesture))
        touches = [rotationGesture touches];

    auto count = [touches count];

    if (!count)
        return WebCore::FloatPoint { [gesture locationInView:nil] };

    float centroidX = 0;
    float centroidY = 0;
    for (NSTouch *touch in touches.get()) {
        NSPoint locationInWindow = [touch locationInView:nil];
        centroidX += locationInWindow.x;
        centroidY += locationInWindow.y;
    }
    return WebCore::FloatPoint { centroidX, centroidY }.scaled(1.0 / count);
}

static char touchThatCaughtDeceleratingScrollKey;

- (BOOL)_isOnlyTouchDown:(NSTouch *)touch
{
    RetainPtr webView = _view.get();
    if (!webView)
        return NO;

    RetainPtr event = [NSApp currentEvent];
    if ([event type] != NSEventTypeDirectTouch)
        return NO;

    RetainPtr touches = [event touchesMatchingPhase:NSTouchPhaseTouching inView:webView.get()];
    return [touches count] == 1 && [touches anyObject]._uid == touch._uid;
}

- (void)_interruptMomentumIfNeededForTouch:(NSTouch *)touch
{
    // Other callers of _resetCaughtDeceleratingScroll can miss the end of a gesture
    // (e.g. a pan over content that disallows scrolling, which then neither scrolls, clicks, nor tracks the mouse).
    // We can't let that leak into the next interaction, or it would keep refusing gestures.
    // We only consider this a new interaction if 1) this is the only touch down,
    // and 2) isn't the touch that caught the scroll.
    if (_caughtDeceleratingScroll) {
        RetainPtr<NSNumber> touchThatCaughtDeceleratingScroll = objc_getAssociatedObject(self, &touchThatCaughtDeceleratingScrollKey);
        if (![touchThatCaughtDeceleratingScroll isEqualToNumber:@(touch._uid)] && [self _isOnlyTouchDown:touch]) {
            if (RetainPtr webView = _view.get())
                WK_APPKIT_GESTURE_CONTROLLER_RELEASE_LOG([webView _protectedPage]->logIdentifier(), "Resetting stale caught decelerating scroll state from a previous interaction");
            [self _resetCaughtDeceleratingScroll];
        }
    }

    bool wasMomentumActive = _isMomentumActive;
    [self interruptMomentumIfNeeded];

    // FIXME: When upstreaming, make this a normal ivar.
    if (wasMomentumActive && _caughtDeceleratingScroll)
        objc_setAssociatedObject(self, &touchThatCaughtDeceleratingScrollKey, @(touch._uid), OBJC_ASSOCIATION_RETAIN_NONATOMIC);
}

- (BOOL)gestureRecognizer:(NSGestureRecognizer *)gestureRecognizer shouldReceiveTouch:(NSTouch *)touch
{
    RetainPtr webView = _view.get();
    if (!webView)
        return NO;

    if (protect([webView _impl])->ignoresAllEvents())
        return NO;

    [self _interruptMomentumIfNeededForTouch:touch];

    if (gestureRecognizer == _panGestureRecognizer) {
        auto allowedAxes = [self _touchActionsAllowedPanningAxesAtPoint:[touch locationInView:webView]];
        [_panGestureRecognizer _setCanPanHorizontally:allowedAxes.contains(PanAxis::Horizontal)];
        [_panGestureRecognizer _setCanPanVertically:allowedAxes.contains(PanAxis::Vertical)];
    }

    return YES;
}

- (BOOL)gestureRecognizer:(NSGestureRecognizer *)gesture shouldAttemptToRecognizeWithEvent:(NSEvent *)event
{
    // Every GR we maintain is exclusively direct touch-only, so we can unconditionally return NO here.
    // This delegate implementation is only necessary for the magnification and rotation GRs since they
    // can not be configured as a (buttonMask + allowedTouchTypes) pair like the other gestures.

    // FIXME: <rdar://166268811> Migrate towards API (once available) that configures magnification/rotation GRs as touch-only.
    return NO;
}

- (void)configureForScrolling:(NSPanGestureRecognizer *)gesture
{
    // FIXME: Strictly, this should be `2` when allowsMagnification == YES and the min/max zoom
    // scales are different, c.f. -[UIScrollView _updatePanGestureConfiguration] for prior art.
    [gesture setMaximumNumberOfTouches:2];
    [gesture setAllowedTouchTypes:NSTouchTypeMaskDirect];
    [gesture setButtonMask:0];
}

- (void)configureForSingleClick:(NSPressGestureRecognizer *)gesture
{
    [gesture setMinimumPressDuration:0];
    [gesture setCancelPastAllowableMovement:YES];
    [gesture setAllowedTouchTypes:NSTouchTypeMaskDirect];
    [gesture setButtonMask:0];
    [gesture setNumberOfTouchesRequired:1];
}

- (void)configureForDoubleClick:(NSClickGestureRecognizer *)gesture
{
    [gesture setAllowedTouchTypes:NSTouchTypeMaskDirect];
    [gesture setButtonMask:0];
    [gesture setNumberOfTouchesRequired:2];
    [gesture setNumberOfClicksRequired:2];
}

- (void)configureForDOMDoubleClick:(NSClickGestureRecognizer *)gesture
{
    [gesture setAllowedTouchTypes:NSTouchTypeMaskDirect];
    [gesture setButtonMask:0];
    [gesture setNumberOfTouchesRequired:1];
    // Intentionally set to `1` and not `2`, see WKDOMDoubleClickGestureRecognizer.swift.
    // FIXME: rdar://184563102 (An NSClickGestureRecognizer with numberOfClicksRequired=2 results in other GRs being neglected for some gestures)
    [gesture setNumberOfClicksRequired:1];
}

- (void)configureForSecondaryClick:(NSPressGestureRecognizer *)gesture
{
    [gesture setAllowedTouchTypes:NSTouchTypeMaskDirect];
    [gesture setButtonMask:0];
}

- (void)configureForMouseTracking:(NSPressGestureRecognizer *)gesture atIndex:(size_t)index
{
    [gesture setMinimumPressDuration:0];
    [gesture setCancelPastAllowableMovement:NO];
    [gesture setAllowedTouchTypes:NSTouchTypeMaskDirect];
    [gesture setButtonMask:0];
    [gesture setNumberOfTouchesRequired:index + 1];
}

- (void)configureForPointerTracking:(NSPressGestureRecognizer *)gesture
{
    [gesture setMinimumPressDuration:0];
    [gesture setAllowableMovement:CGFLOAT_MAX];
    [gesture setCancelPastAllowableMovement:NO];
    [gesture setAllowedTouchTypes:NSTouchTypeMaskDirect];
    [gesture setButtonMask:0];
    // FIXME: Tracking more than one touch needs a pointer per touch.
    [gesture setNumberOfTouchesRequired:1];
}

- (void)configureForPointerDownDeferral:(WKDeferringGestureRecognizer *)gesture
{
    [gesture setAllowedTouchTypes:NSTouchTypeMaskDirect];
}

- (void)configureForDragPress:(NSPressGestureRecognizer *)gesture
{
    // Matching _UIDragInteractionDefaultLiftDelay.
    static constexpr auto dragPressMinimumDuration = 325_ms;
    [gesture setMinimumPressDuration:dragPressMinimumDuration.seconds()];
    [gesture setCancelPastAllowableMovement:NO];
    [gesture setAllowedTouchTypes:NSTouchTypeMaskDirect];
    [gesture setButtonMask:0];
    [gesture setNumberOfTouchesRequired:1];
}

- (void)configureForDragDeferral:(WKDeferringGestureRecognizer *)gesture
{
    [gesture setAllowedTouchTypes:NSTouchTypeMaskDirect];
}

- (void)configureForSecondaryClickDeferral:(WKDeferringGestureRecognizer *)gesture
{
    [gesture setAllowedTouchTypes:NSTouchTypeMaskDirect];
}

#if ENABLE(IMAGE_ANALYSIS)

- (void)configureForImageAnalysis:(NSPressGestureRecognizer *)gesture
{
    // Mirrors the iOS WKImageAnalysisGestureRecognizer: a short, stationary long-press that starts
    // preflighting Live Text as soon as a press settles on an image. Movement cancels it, so a
    // scroll or drag over an image does not trigger analysis.
    [gesture setMinimumPressDuration:0.1];
    [gesture setAllowableMovement:0];
    [gesture setCancelPastAllowableMovement:YES];
    [gesture setAllowedTouchTypes:NSTouchTypeMaskDirect];
    [gesture setButtonMask:0];
    [gesture setNumberOfTouchesRequired:1];
}

- (void)configureForImageAnalysisDeferral:(WKDeferringGestureRecognizer *)gesture
{
    [gesture setAllowedTouchTypes:NSTouchTypeMaskDirect];
}

#endif // ENABLE(IMAGE_ANALYSIS)

- (void)configureForMagnification:(NSMagnificationGestureRecognizer *)gesture
{
    [gesture setAllowedTouchTypes:NSTouchTypeMaskDirect];
}

#if ENABLE(MAC_GESTURE_EVENTS)

- (void)configureForRotation:(NSRotationGestureRecognizer *)gesture
{
    [gesture setAllowedTouchTypes:NSTouchTypeMaskDirect];
}

#endif

static BOOL isCatchingDeceleratingScroll(NSGestureRecognizer *scrollViewPanGesture)
{
    RetainPtr scrollView = dynamic_objc_cast<NSScrollView>([scrollViewPanGesture view]);
    if (!scrollView)
        return false;

    // FIXME: The flag was recently renamed in rdar://185652893, so keep this selector check for a bit.
    if (![scrollView respondsToSelector:@selector(_touchCaughtDeceleration)])
        return false;

    return [scrollView _touchCaughtDeceleration];
}

- (instancetype)initWithView:(WKWebView *)view
{
    if (!(self = [super init]))
        return nil;

    _view = view;
    _clickHighlightController = adoptNS([[WKClickHighlightController alloc] initWithDelegate:self]);
    _fastScrollTracker = makeUniqueWithoutFastMallocCheck<WebKit::WKFastScrollTracker>(WebKit::WKFastScrollTracker::init());
    _directionalScrollLockTracker = makeUniqueWithoutFastMallocCheck<WebKit::WKDirectionalScrollLockTracker>(WebKit::WKDirectionalScrollLockTracker::init());

    return self;
}

- (void)setUp
{
    RetainPtr webView = _view.get();
    if (!webView)
        return;

    _positionInformationManager = makeUnique<WebKit::PositionInformationManager>(*[webView _protectedPage]);

    [self setUpGestureRecognizers];
    [self addGesturesToWebView];
    [self enableGesturesIfNeeded];
    [self ensureGesturesAreNotArchived];
}

- (WKWebView *)webView
{
    return _view.getAutoreleased();
}

- (NSPanGestureRecognizer *)panGestureRecognizer
{
    return _panGestureRecognizer.get();
}

- (void)setPanGestureRecognizer:(NSPanGestureRecognizer *)recognizer
{
    _panGestureRecognizer = recognizer;
}

- (NSClickGestureRecognizer *)domDoubleClickGestureRecognizer
{
    return _domDoubleClickGestureRecognizer.get();
}

- (void)setDOMDoubleClickGestureRecognizer:(NSClickGestureRecognizer *)recognizer
{
    _domDoubleClickGestureRecognizer = recognizer;
}

- (void)setUpGestureRecognizers
{
    [self setUpPanGestureRecognizer];
    [self setUpPointerTrackingGestureRecognizer];
    [self setUpPointerDownDeferringGestureRecognizer];
    [self setUpMouseTrackingGestureRecognizers];
    [self setUpSingleClickGestureRecognizer];
    [self setUpDoubleClickGestureRecognizer];
    [self setUpDOMDoubleClickGestureRecognizer];

    [self setUpSecondaryClickGestureRecognizer];
    [self setUpSecondaryClickDeferringGestureRecognizer];

    [self setUpDragPressGestureRecognizer];
    [self setUpDragDeferringGestureRecognizer];

    [self setUpEnclosingScrollViewPanDeferringGestureRecognizer];

    [self setUpImageAnalysisGestureRecognizer];
    [self setUpImageAnalysisDeferringGestureRecognizers];

    [self setUpMagnificationGestureRecognizer];
#if ENABLE(MAC_GESTURE_EVENTS)
    [self setUpRotationGestureRecognizer];
#endif
}

- (void)setUpMouseTrackingGestureRecognizers
{
    for (auto index : std::views::iota(0uz, _mouseTrackingGestureRecognizers.size())) {
        RetainPtr recognizer = adoptNS([[WKMouseTrackingGestureRecognizer alloc] initWithTarget:self action:@selector(mouseTrackingGestureRecognized:)]);
        [self configureForMouseTracking:recognizer atIndex:index];
        [recognizer setDelegate:self];
        [recognizer setName:[self nameForMouseTrackingGesture:recognizer]];
        _mouseTrackingGestureRecognizers[index] = WTF::move(recognizer);
    }
}

- (void)setUpPointerTrackingGestureRecognizer
{
    _pointerTrackingGestureRecognizer = adoptNS([[WKPointerTrackingGestureRecognizer alloc] initWithTarget:self action:@selector(pointerTrackingGestureRecognized:)]);
    [self configureForPointerTracking:_pointerTrackingGestureRecognizer];
    [_pointerTrackingGestureRecognizer setRefusesToBeFailureRequirement:YES];
    [_pointerTrackingGestureRecognizer setPointerTrackingDelegate:self];
    [_pointerTrackingGestureRecognizer setDelegate:self];
    [_pointerTrackingGestureRecognizer setName:@"WKPointerTrackingGesture"];
}

- (void)setUpPointerDownDeferringGestureRecognizer
{
    _pointerDownDeferringGestureRecognizer = adoptNS([[WKDeferringGestureRecognizer alloc] initWithDeferringGestureDelegate:self]);
    [self configureForPointerDownDeferral:_pointerDownDeferringGestureRecognizer];
    [_pointerDownDeferringGestureRecognizer setDelegate:self];
    [_pointerDownDeferringGestureRecognizer setName:@"WKPointerDownDeferringGesture"];
}

- (void)setUpSingleClickGestureRecognizer
{
    _singleClickGestureRecognizer = adoptNS([[WKPressGestureRecognizer alloc] initWithTarget:self action:@selector(singleClickGestureRecognized:)]);
    [self configureForSingleClick:_singleClickGestureRecognizer.get()];
    [_singleClickGestureRecognizer setDelegate:self];
    [_singleClickGestureRecognizer setName:@"WKSingleClickGesture"];
}

- (void)setUpDoubleClickGestureRecognizer
{
    _doubleClickGestureRecognizer = adoptNS([[NSClickGestureRecognizer alloc] initWithTarget:self action:@selector(doubleClickGestureRecognized:)]);
    [self configureForDoubleClick:_doubleClickGestureRecognizer.get()];
    [_doubleClickGestureRecognizer setDelegate:self];
    [_doubleClickGestureRecognizer setName:@"WKDoubleClickGesture"];
}

- (void)setUpSecondaryClickGestureRecognizer
{
    _secondaryClickGestureRecognizer = adoptNS([[WKPressGestureRecognizer alloc] initWithTarget:self action:@selector(secondaryClickGestureRecognized:)]);
    [self configureForSecondaryClick:_secondaryClickGestureRecognizer.get()];
    [_secondaryClickGestureRecognizer setCancelPastAllowableMovement:YES];
    [_secondaryClickGestureRecognizer setDelegate:self];
    [_secondaryClickGestureRecognizer setName:@"WKSecondaryClickGesture"];
}

- (void)setUpSecondaryClickDeferringGestureRecognizer
{
    _secondaryClickDeferringGestureRecognizer = adoptNS([[WKDeferringGestureRecognizer alloc] initWithDeferringGestureDelegate:self]);
    [self configureForSecondaryClickDeferral:_secondaryClickDeferringGestureRecognizer];
    [_secondaryClickDeferringGestureRecognizer setDelegate:self];
    [_secondaryClickDeferringGestureRecognizer setName:@"WKSecondaryClickDeferringGesture"];
}

- (void)setUpDragPressGestureRecognizer
{
    _dragPressGestureRecognizer = adoptNS([[WKPressGestureRecognizer alloc] initWithTarget:self action:@selector(dragPressGestureRecognized:)]);
    [self configureForDragPress:_dragPressGestureRecognizer];
    [_dragPressGestureRecognizer setDelegate:self];
    [_dragPressGestureRecognizer setName:@"WKDragPressGesture"];
}

- (void)setUpDragDeferringGestureRecognizer
{
    _dragDeferringGestureRecognizer = adoptNS([[WKDeferringGestureRecognizer alloc] initWithDeferringGestureDelegate:self]);
    [self configureForDragDeferral:_dragDeferringGestureRecognizer];
    [_dragDeferringGestureRecognizer setDelegate:self];
    [_dragDeferringGestureRecognizer setName:@"WKDragDeferringGesture"];
}

- (void)setUpEnclosingScrollViewPanDeferringGestureRecognizer
{
    _enclosingScrollViewPanDeferringGestureRecognizer = adoptNS([[WKDeferringGestureRecognizer alloc] initWithDeferringGestureDelegate:self]);
    [_enclosingScrollViewPanDeferringGestureRecognizer setAllowedTouchTypes:NSTouchTypeMaskDirect];
    [_enclosingScrollViewPanDeferringGestureRecognizer setDelegate:self];
    [_enclosingScrollViewPanDeferringGestureRecognizer setName:@"WKEnclosingScrollViewPanDeferringGesture"];
}

- (void)setUpImageAnalysisGestureRecognizer
{
    _imageAnalysisGestureRecognizer = adoptNS([[WKPressGestureRecognizer alloc] initWithTarget:self action:@selector(imageAnalysisGestureRecognized:)]);
    [self configureForImageAnalysis:_imageAnalysisGestureRecognizer];
    [_imageAnalysisGestureRecognizer setRefusesToBeFailureRequirement:YES];
    [_imageAnalysisGestureRecognizer setDelegate:self];
    [_imageAnalysisGestureRecognizer setPressDelegate:self];
    [_imageAnalysisGestureRecognizer setName:@"WKImageAnalysisGesture"];
}

- (void)setUpImageAnalysisDeferringGestureRecognizers
{
    // One deferral holds text selection over an image until analysis resolves; the other holds the
    // drag-press / secondary-click recognizers. See the Image Analysis design note for why both exist
    // and why they resolve to opposite outcomes.
    _imageAnalysisTextSelectionDeferringGestureRecognizer = [self makeImageAnalysisDeferringGestureRecognizerWithName:@"WKImageAnalysisTextSelectionDeferringGesture"];
    _imageAnalysisDragAndContextMenuDeferringGestureRecognizer = [self makeImageAnalysisDeferringGestureRecognizerWithName:@"WKImageAnalysisDragAndContextMenuDeferringGesture"];
}

- (void)setUpMagnificationGestureRecognizer
{
    _magnificationGestureRecognizer = adoptNS([[NSMagnificationGestureRecognizer alloc] initWithTarget:self action:@selector(magnificationGestureRecognized:)]);
    [self configureForMagnification:_magnificationGestureRecognizer];
    [_magnificationGestureRecognizer setDelegate:self];
    [_magnificationGestureRecognizer setName:@"WKMagnificationGesture"];
}

#if ENABLE(MAC_GESTURE_EVENTS)

- (void)setUpRotationGestureRecognizer
{
    _rotationGestureRecognizer = adoptNS([[NSRotationGestureRecognizer alloc] initWithTarget:self action:@selector(rotationGestureRecognized:)]);
    [self configureForRotation:_rotationGestureRecognizer];
    [_rotationGestureRecognizer setDelegate:self];
    [_rotationGestureRecognizer setName:@"WKRotationGesture"];
}

#endif

- (void)addGesturesToWebView
{
    RetainPtr webView = _view.get();
    if (!webView)
        return;

    [webView addGestureRecognizer:_panGestureRecognizer.get()];
    [webView addGestureRecognizer:_pointerTrackingGestureRecognizer.get()];
    [webView addGestureRecognizer:_pointerDownDeferringGestureRecognizer.get()];
    for (RetainPtr recognizer : _mouseTrackingGestureRecognizers)
        [webView addGestureRecognizer:recognizer.get()];
    [webView addGestureRecognizer:_singleClickGestureRecognizer.get()];
    [webView addGestureRecognizer:_doubleClickGestureRecognizer.get()];
    [webView addGestureRecognizer:_domDoubleClickGestureRecognizer.get()];

    [webView addGestureRecognizer:_secondaryClickGestureRecognizer.get()];
    [webView addGestureRecognizer:_secondaryClickDeferringGestureRecognizer.get()];

    [webView addGestureRecognizer:_dragPressGestureRecognizer.get()];
    [webView addGestureRecognizer:_dragDeferringGestureRecognizer.get()];

    [webView addGestureRecognizer:_enclosingScrollViewPanDeferringGestureRecognizer.get()];

    [webView addGestureRecognizer:_imageAnalysisGestureRecognizer.get()];
    [webView addGestureRecognizer:_imageAnalysisTextSelectionDeferringGestureRecognizer.get()];
    [webView addGestureRecognizer:_imageAnalysisDragAndContextMenuDeferringGestureRecognizer.get()];

    [webView addGestureRecognizer:_magnificationGestureRecognizer];
#if ENABLE(MAC_GESTURE_EVENTS)
    [webView addGestureRecognizer:_rotationGestureRecognizer];
#endif
}

- (void)enableGesturesIfNeeded
{
    [self enableGestureIfNeeded:_panGestureRecognizer.get()];
    [self enableGestureIfNeeded:_pointerTrackingGestureRecognizer.get()];
    for (RetainPtr recognizer : _mouseTrackingGestureRecognizers)
        [self enableGestureIfNeeded:recognizer.get()];
    [self enableGestureIfNeeded:_singleClickGestureRecognizer.get()];
    [self enableGestureIfNeeded:_doubleClickGestureRecognizer.get()];
    [self enableGestureIfNeeded:_domDoubleClickGestureRecognizer.get()];
    [self enableGestureIfNeeded:_secondaryClickGestureRecognizer.get()];
    [self enableGestureIfNeeded:_dragPressGestureRecognizer.get()];
    [self enableGestureIfNeeded:_imageAnalysisGestureRecognizer.get()];
    [self enableGestureIfNeeded:_magnificationGestureRecognizer];
#if ENABLE(MAC_GESTURE_EVENTS)
    [self enableGestureIfNeeded:_rotationGestureRecognizer];
#endif

    // The deferring gesture recognizers are intentionally not enabled.
}

- (void)preferencesDidChange
{
    [self enableGesturesIfNeeded];
    [self configureForScrolling:_panGestureRecognizer];
}

- (void)ensureGesturesAreNotArchived
{
    // The set of gestures managed by WKAppKitGestureController are configured
    // and installed freshly for every web view initialization, and as such we
    // want to avoid duplicate sets when views are decoded.

    [_panGestureRecognizer setShouldBeArchived:NO];
    [_pointerTrackingGestureRecognizer setShouldBeArchived:NO];
    [_pointerDownDeferringGestureRecognizer setShouldBeArchived:NO];
    for (RetainPtr recognizer : _mouseTrackingGestureRecognizers)
        [recognizer setShouldBeArchived:NO];
    [_singleClickGestureRecognizer setShouldBeArchived:NO];
    [_doubleClickGestureRecognizer setShouldBeArchived:NO];
    [_domDoubleClickGestureRecognizer setShouldBeArchived:NO];

    [_secondaryClickGestureRecognizer setShouldBeArchived:NO];
    [_secondaryClickDeferringGestureRecognizer setShouldBeArchived:NO];

    [_dragPressGestureRecognizer setShouldBeArchived:NO];
    [_dragDeferringGestureRecognizer setShouldBeArchived:NO];
    [_enclosingScrollViewPanDeferringGestureRecognizer setShouldBeArchived:NO];

    [_imageAnalysisGestureRecognizer setShouldBeArchived:NO];
    [_imageAnalysisTextSelectionDeferringGestureRecognizer setShouldBeArchived:NO];
    [_imageAnalysisDragAndContextMenuDeferringGestureRecognizer setShouldBeArchived:NO];

    [_magnificationGestureRecognizer setShouldBeArchived:NO];
#if ENABLE(MAC_GESTURE_EVENTS)
    [_rotationGestureRecognizer setShouldBeArchived:NO];
#endif
}

- (void)enableGestureIfNeeded:(NSGestureRecognizer *)gesture
{
    RetainPtr webView = _view.get();
    if (!webView)
        return;

    bool gestureEnabled = gesture != _imageAnalysisGestureRecognizer || WebKit::isLiveTextAvailableAndEnabled();

    WK_APPKIT_GESTURE_CONTROLLER_RELEASE_LOG([webView _protectedPage]->logIdentifier(), "%@ setEnabled:%d", gestureLogDescription(gesture), static_cast<int>(gestureEnabled));
    [gesture setEnabled:gestureEnabled];
}

- (void)beginSuppressingSingleClickGestureForTextSelection
{
    RetainPtr webView = _view.get();
    if (!webView)
        return;

    WK_APPKIT_GESTURE_CONTROLLER_RELEASE_LOG([webView _protectedPage]->logIdentifier(), "Begin suppressing single-click gesture for text selection");

    _isSuppressingSingleClickGestureForTextSelection = true;

    [self _handleTapCancelled];
    [webView _protectedPage]->cancelPotentialTap();
}

- (void)endSuppressingSingleClickGestureForTextSelection
{
    RetainPtr webView = _view.get();
    if (!webView)
        return;

    WK_APPKIT_GESTURE_CONTROLLER_RELEASE_LOG([webView _protectedPage]->logIdentifier(), "End suppressing single-click gesture for text selection");

    _isSuppressingSingleClickGestureForTextSelection = false;
}

#pragma mark - Gesture Recognition

- (void)panGestureRecognized:(NSGestureRecognizer *)gesture
{
    RetainPtr webView = _view.get();
    if (!webView)
        return;

    WK_APPKIT_GESTURE_CONTROLLER_RELEASE_LOG_DEBUG([webView _protectedPage]->logIdentifier(), "%@", gestureLogDescription(gesture));

    RELEASE_ASSERT(_panGestureRecognizer == gesture);

    CheckedPtr impl = [webView _impl];
    if (impl->ignoresAllEvents()) {
        WK_APPKIT_GESTURE_CONTROLLER_RELEASE_LOG_DEBUG([webView _protectedPage]->logIdentifier(), "Ignored gesture");
        return;
    }

    if ([gesture state] == NSGestureRecognizerStateBegan) {
        [self _cancelPointerTrackingIfNeeded];
        impl->dismissContentRelativeChildWindowsWithAnimation(false);
        _fastScrollTracker->didStartGesture([gesture locationInView:nil]);
        _directionalScrollLockTracker->didStartGesture();
    }

#if HAVE(NSREFRESHCONTROLLER)
    impl->updateRefreshControllerForPanGesture([gesture state], [self refreshControllerEligibility:_panGestureRecognizer]);
#endif

    [self sendWheelEventForGesture:_panGestureRecognizer];
    [self startMomentumIfNeededForGesture:_panGestureRecognizer];

    switch (gesture.state) {
    case NSGestureRecognizerStateEnded:
    case NSGestureRecognizerStateCancelled:
    case NSGestureRecognizerStateFailed:
        // After the wheel and momentum events above, so both still see this gesture's locked axis.
        _directionalScrollLockTracker->didEndGesture();
        [self _resetCaughtDeceleratingScroll];
        break;
    default:
        break;
    }
}

- (void)singleClickGestureRecognized:(NSGestureRecognizer *)gesture
{
    RetainPtr webView = _view.get();
    if (!webView)
        return;

    WK_APPKIT_GESTURE_CONTROLLER_RELEASE_LOG_DEBUG([webView _protectedPage]->logIdentifier(), "%@", gestureLogDescription(gesture));

    RELEASE_ASSERT(_singleClickGestureRecognizer == gesture);

    if (protect([webView _impl])->ignoresAllEvents())
        return;

    if (_caughtDeceleratingScroll) {
        // This gesture is interrupting a decelerating scroll; it should stop the scroll (and may
        // turn into a pan) but must never perform a click.
        switch (gesture.state) {
        case NSGestureRecognizerStateEnded:
        case NSGestureRecognizerStateCancelled:
        case NSGestureRecognizerStateFailed:
            [self _resetCaughtDeceleratingScroll];
            [self _handleTapCancelled];
            break;
        default:
            break;
        }
        return;
    }

    if (!protect([webView _protectedPage]->preferences())->useAlternatePDFHUD()) {
        // Clicks aren't delivered to NSButton's built-in click gesture
        // recognizer when a parent view's GR recognizes first, so we
        // forward the click manually.
        if (gesture.state == NSGestureRecognizerStateBegan) {
            WebCore::FloatPoint location { [gesture locationInView:webView.get()] };
            CheckedPtr impl = [webView _impl];
            if (RetainPtr hitView = impl->hitTestPDFHUD(location); hitView && impl->isViewVisible(hitView.get())) {
                if (RetainPtr hudButton = dynamic_objc_cast<NSButton>(hitView))
                    [hudButton performClick:nil];
                gesture.state = NSGestureRecognizerStateCancelled;
                return;
            }
        }
    }

    switch (gesture.state) {
    case NSGestureRecognizerStateBegan:
        [self _handleTapBegan:gesture];
        break;
    case NSGestureRecognizerStateEnded:
        [self _handleTapEnded:gesture];
        break;
    case NSGestureRecognizerStateCancelled:
    case NSGestureRecognizerStateFailed:
        [self _handleTapCancelled];
        break;
    default:
        break;
    }
}

- (void)doubleClickGestureRecognized:(NSGestureRecognizer *)gesture
{
    RetainPtr webView = _view.get();
    if (!webView)
        return;

    WK_APPKIT_GESTURE_CONTROLLER_RELEASE_LOG_DEBUG([webView _protectedPage]->logIdentifier(), "%@", gestureLogDescription(gesture));

    RELEASE_ASSERT(_doubleClickGestureRecognizer == gesture);

    CheckedPtr impl = [webView _impl];
    impl->dismissContentRelativeChildWindowsWithAnimation(false);

    auto magnificationOrigin = [webView convertPoint:[gesture locationInView:nil] fromView:nil];
    protect(impl->ensureGestureController())->handleSmartMagnificationGesture(magnificationOrigin);
}

- (void)domDoubleClickGestureRecognized:(NSGestureRecognizer *)gesture
{
    RetainPtr webView = _view.get();
    if (!webView)
        return;

    WK_APPKIT_GESTURE_CONTROLLER_RELEASE_LOG_DEBUG([webView _protectedPage]->logIdentifier(), "%@", gestureLogDescription(gesture));

    RELEASE_ASSERT(_domDoubleClickGestureRecognizer == gesture);

    // The single-click gesture may have already committed this click as a double click.
    if (![self takeCompletedDOMDoubleClick])
        return;

    if (protect([webView _impl])->ignoresAllEvents())
        return;

    auto location = [gesture locationInView:webView];

    if (!_layerTreeTransactionIdAtLastInteractionStart)
        [self _updateLayerTreeTransactionIdAtLastInteractionStart];

    if (!_layerTreeTransactionIdAtLastInteractionStart)
        return;

    auto modifiers = WebKit::WebEventFactory::toWebEventModifierFlags([gesture modifierFlags]);

    [webView _protectedPage]->handleDoubleTapForDoubleClickAtPoint(WebCore::roundedIntPoint(location), modifiers, *_layerTreeTransactionIdAtLastInteractionStart, WebKit::WebEventInputSource::Touch, WebKit::WebMouseEventSyntheticClickType::OneFingerTap);
}

- (void)secondaryClickGestureRecognized:(NSGestureRecognizer *)gesture
{
    RetainPtr webView = _view.get();
    if (!webView)
        return;

    WK_APPKIT_GESTURE_CONTROLLER_RELEASE_LOG_DEBUG([webView _protectedPage]->logIdentifier(), "%@", gestureLogDescription(gesture));

    RELEASE_ASSERT(_secondaryClickGestureRecognizer == gesture);

    if (gesture.state != NSGestureRecognizerStateBegan)
        return;

    [self _handleTapCancelled];
    [self _cancelPointerTrackingIfNeeded];

ALLOW_NEW_API_WITHOUT_GUARDS_BEGIN
    auto modifierFlags = [gesture modifierFlags];
ALLOW_NEW_API_WITHOUT_GUARDS_END
    auto location = [gesture locationInView:nil];
    CheckedPtr impl = [webView _impl];
    auto windowNumber = impl->windowNumber();

    RetainPtr mouseDown = [NSEvent mouseEventWithType:NSEventTypeRightMouseDown location:location modifierFlags:modifierFlags timestamp:GetCurrentEventTime() windowNumber:windowNumber context:NULL eventNumber:0 clickCount:1 pressure:1.0];
    impl->mouseDown(mouseDown.get(), WebKit::WebEventInputSource::Touch);

    RetainPtr mouseUp = [NSEvent mouseEventWithType:NSEventTypeRightMouseUp location:location modifierFlags:modifierFlags timestamp:GetCurrentEventTime() windowNumber:windowNumber context:NULL eventNumber:0 clickCount:1 pressure:0.0];
    impl->mouseUp(mouseUp.get(), WebKit::WebEventInputSource::Touch);
}

- (BOOL)_movementExceedsClickAllowableMovement:(NSSize)movementInWindow
{
    auto allowableMovement = [_singleClickGestureRecognizer allowableMovement];
    return std::abs(movementInWindow.width) > allowableMovement || std::abs(movementInWindow.height) > allowableMovement;
}

- (BOOL)_isMouseTrackingGestureRecognizer:(NSGestureRecognizer *)gesture
{
    return [gesture isKindOfClass:WKMouseTrackingGestureRecognizer.class];
}

- (BOOL)_mouseTrackingWillBeHandedOff
{
    if (!_mouseTrackingHasSentMouseDown)
        return NO;

    for (RetainPtr recognizer : _mouseTrackingGestureRecognizers) {
        auto state = [recognizer state];
        if (state == NSGestureRecognizerStateBegan || state == NSGestureRecognizerStateChanged)
            return YES;
    }

    return NO;
}

- (void)_handOffMouseTrackingFromGesture:(WKMouseTrackingGestureRecognizer *)gesture
{
    ASSERT(_activeMouseTrackingGestureRecognizer.get() == gesture);
    _activeMouseTrackingGestureRecognizer = nil;

    bool wasSendingMouseMoves = std::exchange(_mouseTrackingSendsMouseMoves, false);
    if (wasSendingMouseMoves || !_mouseTrackingHasSentMouseDown)
        return;

    // The next gesture continues the drag from where this one left off.
    _mouseTrackingStartLocationInWindow = [gesture mouseLocationInWindow];
}

- (BOOL)_isRecognizingTransformGesture
{
    auto isRecognizing = [](NSGestureRecognizer *gesture) {
        auto state = [gesture state];
        return state == NSGestureRecognizerStateBegan || state == NSGestureRecognizerStateChanged;
    };

    bool isRecognizingTransformGesture = isRecognizing(_magnificationGestureRecognizer);

#if ENABLE(MAC_GESTURE_EVENTS)
    isRecognizingTransformGesture |= isRecognizing(_rotationGestureRecognizer);
#endif

    return isRecognizingTransformGesture;
}

- (BOOL)_isTransformGestureActiveOrEnding
{
    auto isActiveOrEnding = [](NSGestureRecognizer *gesture) {
        switch ([gesture state]) {
        case NSGestureRecognizerStateBegan:
        case NSGestureRecognizerStateChanged:
        case NSGestureRecognizerStateEnded:
            return true;
        default:
            return false;
        }
    };

    bool transformGestureIsActiveOrEnding = isActiveOrEnding(_magnificationGestureRecognizer);

#if ENABLE(MAC_GESTURE_EVENTS)
    transformGestureIsActiveOrEnding = transformGestureIsActiveOrEnding || isActiveOrEnding(_rotationGestureRecognizer);
#endif

    return transformGestureIsActiveOrEnding;
}

- (BOOL)_shouldSuppressMouseTrackingForTransformGesture
{
    static constexpr Seconds transformGestureDriveTimeout = 50_ms;

    if (!_contentDeclinedTransformGesture || ![self _isRecognizingTransformGesture])
        return NO;

    return MonotonicTime::now() - _lastTransformGestureDriveTime < transformGestureDriveTimeout;
}

- (void)transformGestureWasNotHandledByContent
{
    if (![self _isRecognizingTransformGesture])
        return;

    _contentDeclinedTransformGesture = true;
    [self _transformGestureDidDrive];
}

- (void)_transformGestureDidEnd
{
    if ([self _isRecognizingTransformGesture])
        return;

    _contentDeclinedTransformGesture = false;
    [self _resetCaughtDeceleratingScroll];
}

- (void)_transformGestureDidDrive
{
    _lastTransformGestureDriveTime = MonotonicTime::now();

    if (!_contentDeclinedTransformGesture || !_mouseTrackingHasSentMouseDown)
        return;

    RetainPtr webView = _view.get();
    if (!webView)
        return;

    CheckedPtr impl = [webView _impl];
    if (impl->ignoresAllEvents())
        return;

    RetainPtr activeMouseTrackingGesture = _activeMouseTrackingGestureRecognizer.get();

    NSEventModifierFlags modifierFlags = 0;
    NSPoint locationInWindow = _mouseTrackingStartLocationInWindow;

ALLOW_NEW_API_WITHOUT_GUARDS_BEGIN
    if (activeMouseTrackingGesture) {
        modifierFlags = [activeMouseTrackingGesture modifierFlags];
        locationInWindow = [activeMouseTrackingGesture mouseLocationInWindow];
    }
ALLOW_NEW_API_WITHOUT_GUARDS_END

    RetainPtr mouseUp = [NSEvent mouseEventWithType:NSEventTypeLeftMouseUp
        location:locationInWindow
        modifierFlags:modifierFlags
        timestamp:GetCurrentEventTime()
        windowNumber:impl->windowNumber()
        context:nil
        eventNumber:0
        clickCount:1
        pressure:0.0];
    if (activeMouseTrackingGesture)
        mouseUp = [activeMouseTrackingGesture eventReportingMovement:mouseUp atWindowLocation:locationInWindow];
    impl->mouseUp(mouseUp.get(), WebKit::WebEventInputSource::Touch, WebCore::PlatformMouseEvent::CanInitiateDrag::No);

    _mouseTrackingHasSentMouseDown = false;
    _mouseTrackingIsSuppressedForTransformGesture = true;
}

- (void)mouseTrackingGestureRecognized:(NSGestureRecognizer *)gesture
{
    RetainPtr webView = _view.get();
    if (!webView)
        return;

    WK_APPKIT_GESTURE_CONTROLLER_RELEASE_LOG_DEBUG([webView _protectedPage]->logIdentifier(), "%@", gestureLogDescription(gesture));

    auto resetCaughtDeceleratingScrollIfNeeded = makeScopeExit([state = gesture.state, weakSelf = WeakObjCPtr<WKAppKitGestureController>(self)] {
        RetainPtr strongSelf = weakSelf.get();
        if (!strongSelf)
            return;

        if (strongSelf->_caughtDeceleratingScroll) {
            switch (state) {
            case NSGestureRecognizerStateEnded:
            case NSGestureRecognizerStateCancelled:
            case NSGestureRecognizerStateFailed:
                [strongSelf _resetCaughtDeceleratingScroll];
                break;
            default:
                break;
            }
            return;
        }
    });

    // An ending gesture still has to release the mouse button and the mouse tracking state below.
    bool gestureIsEnding = gesture.state == NSGestureRecognizerStateEnded || gesture.state == NSGestureRecognizerStateCancelled || gesture.state == NSGestureRecognizerStateFailed;

    if (_dragGestureHasSentMouseDown && !gestureIsEnding) {
        WK_APPKIT_GESTURE_CONTROLLER_RELEASE_LOG_DEBUG([webView _protectedPage]->logIdentifier(), "Exiting early because _dragGestureHasSentMouseDown is true");
        return;
    }

    if (_isSuppressingSingleClickGestureForTextSelection && !gestureIsEnding) {
        WK_APPKIT_GESTURE_CONTROLLER_RELEASE_LOG_DEBUG([webView _protectedPage]->logIdentifier(), "Exiting early because _isSuppressingSingleClickGestureForTextSelection is true");
        return;
    }

    RetainPtr mouseTrackingGesture = dynamic_objc_cast<WKMouseTrackingGestureRecognizer>(gesture);
    RELEASE_ASSERT(mouseTrackingGesture);

    CheckedPtr impl = [webView _impl];
    if (impl->ignoresAllEvents() && !gestureIsEnding)
        return;

ALLOW_NEW_API_WITHOUT_GUARDS_BEGIN
    auto modifierFlags = [gesture modifierFlags];
ALLOW_NEW_API_WITHOUT_GUARDS_END
    auto windowNumber = impl->windowNumber();
    auto timestamp = GetCurrentEventTime();

    switch (gesture.state) {
    case NSGestureRecognizerStateBegan:
        _mouseTrackingIsSuppressedForTransformGesture = false;
        // AppKit may send this action before the previously active gesture's Cancelled action,
        // which is then ignored below, so hand off from that gesture here.
        if (RetainPtr previousGesture = _activeMouseTrackingGestureRecognizer.get(); previousGesture && previousGesture != mouseTrackingGesture) {
            WK_APPKIT_GESTURE_CONTROLLER_RELEASE_LOG_DEBUG([webView _protectedPage]->logIdentifier(), "Handing off mouse tracking from a gesture that has not ended");
            [self _handOffMouseTrackingFromGesture:previousGesture.get()];
        }
        _activeMouseTrackingGestureRecognizer = mouseTrackingGesture.get();
        if (_mouseTrackingHasSentMouseDown)
            [mouseTrackingGesture beginTrackingMouseInheritedFromWindowLocation:_mouseTrackingStartLocationInWindow];
        else
            [mouseTrackingGesture beginTrackingMouse];
        break;

    case NSGestureRecognizerStateChanged: {
        if (_activeMouseTrackingGestureRecognizer.get() != mouseTrackingGesture)
            break;

        if ([self _shouldSuppressMouseTrackingForTransformGesture]) {
            _mouseTrackingIsSuppressedForTransformGesture = true;
            break;
        }

        if (!_mouseTrackingHasSentMouseDown && !_mouseTrackingSendsMouseMoves) {
            // Either the synthetic single-click path or this mouse-tracking path delivers a mouse
            // down for a given interaction, but never both. An event that stays within the single-click
            // gesture's allowable movement is a click: that gesture stays alive and, when it ends, the
            // synthetic click path delivers the mouse down, mouse up, and click.
            // Only once the event moves past that threshold — at which point the single-click gesture
            // cancels and this becomes a drag — does mouse tracking take over event delivery. Sending a
            // mouse down here for a stationary click would deliver a second mouse down to the content,
            // which should be avoided.
            if (![self _movementExceedsClickAllowableMovement:[mouseTrackingGesture movementInWindowSinceStart]])
                break;

            bool isResumingAfterTransformGesture = std::exchange(_mouseTrackingIsSuppressedForTransformGesture, false);
            auto mouseDownLocation = isResumingAfterTransformGesture
                ? [mouseTrackingGesture mouseLocationInWindow]
                : [mouseTrackingGesture startLocationInWindow];

            if (isResumingAfterTransformGesture)
                [mouseTrackingGesture beginReportingMovementFromWindowLocation:mouseDownLocation];

            if ([self _isHoverActivatedByClickAtLocation:[webView convertPoint:mouseDownLocation fromView:nil]])
                _mouseTrackingSendsMouseMoves = true;
            else {
                RetainPtr mouseDown = [NSEvent mouseEventWithType:NSEventTypeLeftMouseDown
                    location:[self _adjustedMouseDownLocationInWindow:mouseDownLocation]
                    modifierFlags:modifierFlags
                    timestamp:timestamp
                    windowNumber:windowNumber
                    context:nil
                    eventNumber:0
                    clickCount:1
                    pressure:1.0];
                impl->mouseDown(mouseDown.get(), WebKit::WebEventInputSource::Touch, WebCore::PlatformMouseEvent::CanInitiateDrag::No);
                _mouseTrackingHasSentMouseDown = true;
            }
        }

        if (_mouseTrackingSendsMouseMoves) {
            NSPoint locationInWindow = [mouseTrackingGesture mouseLocationInWindow];
            RetainPtr mouseMoved = [NSEvent mouseEventWithType:NSEventTypeMouseMoved
                location:locationInWindow
                modifierFlags:modifierFlags
                timestamp:timestamp
                windowNumber:windowNumber
                context:nil
                eventNumber:0
                clickCount:0
                pressure:0.0];
            mouseMoved = [mouseTrackingGesture eventReportingMovement:mouseMoved atWindowLocation:locationInWindow];
            impl->mouseMoved(mouseMoved.get(), WebKit::WebEventInputSource::Touch);
            break;
        }

        NSPoint locationInWindow = [mouseTrackingGesture mouseLocationInWindow];
        RetainPtr mouseDragged = [NSEvent mouseEventWithType:NSEventTypeLeftMouseDragged
            location:locationInWindow
            modifierFlags:modifierFlags
            timestamp:timestamp
            windowNumber:windowNumber
            context:nil
            eventNumber:0
            clickCount:1
            pressure:1.0];
        mouseDragged = [mouseTrackingGesture eventReportingMovement:mouseDragged atWindowLocation:locationInWindow];
        impl->mouseDragged(mouseDragged.get(), WebKit::WebEventInputSource::Touch, WebCore::PlatformMouseEvent::CanInitiateDrag::No);
        break;
    }

    case NSGestureRecognizerStateEnded:
    case NSGestureRecognizerStateCancelled:
    case NSGestureRecognizerStateFailed:
        if (_activeMouseTrackingGestureRecognizer.get() != mouseTrackingGesture)
            break;

        if ([self _mouseTrackingWillBeHandedOff]) {
            WK_APPKIT_GESTURE_CONTROLLER_RELEASE_LOG_DEBUG([webView _protectedPage]->logIdentifier(), "Handing off mouse tracking to another gesture");
            [self _handOffMouseTrackingFromGesture:mouseTrackingGesture.get()];
            break;
        }

        _activeMouseTrackingGestureRecognizer = nil;

        if (std::exchange(_mouseTrackingSendsMouseMoves, false))
            break;

        if (std::exchange(_mouseTrackingHasSentMouseDown, false)) {
            NSPoint locationInWindow = [mouseTrackingGesture mouseLocationInWindow];
            RetainPtr mouseUp = [NSEvent mouseEventWithType:NSEventTypeLeftMouseUp
                location:locationInWindow
                modifierFlags:modifierFlags
                timestamp:timestamp
                windowNumber:windowNumber
                context:nil
                eventNumber:0
                clickCount:1
                pressure:0.0];
            mouseUp = [mouseTrackingGesture eventReportingMovement:mouseUp atWindowLocation:locationInWindow];
            impl->mouseUp(mouseUp.get(), WebKit::WebEventInputSource::Touch, WebCore::PlatformMouseEvent::CanInitiateDrag::No);
        }
        break;

    default:
        break;
    }
}

#pragma mark - Pointer Tracking

- (void)_dispatchTrackedPointerEventWithPhase:(WebKit::WebEventPhase)phase atLocationInWindow:(NSPoint)locationInWindow modifierFlags:(NSEventModifierFlags)modifierFlags
{
    RetainPtr webView = _view.get();
    if (!webView)
        return;

    WebCore::FloatPoint location { [webView convertPoint:locationInWindow fromView:nil] };
    auto modifiers = WebKit::WebEventFactory::toWebEventModifierFlags(modifierFlags);
    [webView _protectedPage]->dispatchTrackedPointerEvent(std::nullopt, phase, location, modifiers, [weakSelf = WeakObjCPtr<WKAppKitGestureController>(self), phase](bool wasCanceled) {
        if (phase != WebKit::WebEventPhase::Began)
            return;

        if (RetainPtr strongSelf = weakSelf.get())
            [strongSelf _didDispatchPointerDown:wasCanceled];
    });
}

- (void)_didDispatchPointerDown:(BOOL)wasCanceled
{
    if ([_pointerDownDeferringGestureRecognizer state] != NSGestureRecognizerStatePossible)
        return;

    if (RetainPtr webView = _view.get())
        WK_APPKIT_GESTURE_CONTROLLER_RELEASE_LOG_DEBUG([webView _protectedPage]->logIdentifier(), "deferral resolved: pointerdown canceled=%d", static_cast<int>(wasCanceled));

    [_pointerDownDeferringGestureRecognizer endDeferralShouldPreventGestures:wasCanceled];
}

- (BOOL)_pointerTrackingShouldBeginAtLocation:(NSPoint)locationInView modifierFlags:(NSEventModifierFlags)modifierFlags
{
    RetainPtr webView = _view.get();
    if (!webView || ![_pointerTrackingGestureRecognizer isEnabled])
        return NO;

    if (![[webView window] isKeyWindow] && !(modifierFlags & NSEventModifierFlagCommand))
        return NO;

    // A pan here is delivered as mouse moves with no button held, so the page must not see a pressed pointer.
    if ([self _isHoverActivatedByClickAtLocation:locationInView])
        return NO;

    return ![self _isPointInScrollbar:locationInView];
}

- (void)_cancelPointerTrackingIfNeeded
{
    if (!std::exchange(_isTrackingPointer, false))
        return;

    if (RetainPtr webView = _view.get())
        WK_APPKIT_GESTURE_CONTROLLER_RELEASE_LOG_DEBUG([webView _protectedPage]->logIdentifier(), "Canceling the tracked pointer");

    [self _dispatchTrackedPointerEventWithPhase:WebKit::WebEventPhase::Cancelled atLocationInWindow:_trackedPointerLastLocationInWindow modifierFlags:0];
}

- (void)pointerTrackingGestureRecognizer:(WKPointerTrackingGestureRecognizer *)gestureRecognizer didUpdateTouchWithState:(NSGestureRecognizerState)state locationInWindow:(NSPoint)locationInWindow modifierFlags:(NSEventModifierFlags)modifierFlags
{
    RetainPtr webView = _view.get();
    if (!webView)
        return;

    WK_APPKIT_GESTURE_CONTROLLER_RELEASE_LOG_DEBUG([webView _protectedPage]->logIdentifier(), "%@ touch state %d at %@", gestureLogDescription(gestureRecognizer), static_cast<int>(state), NSStringFromPoint(locationInWindow));

    switch (state) {
    case NSGestureRecognizerStateBegan:
        [self _cancelPointerTrackingIfNeeded];

        if (protect([webView _impl])->ignoresAllEvents())
            break;

        if (![self _pointerTrackingShouldBeginAtLocation:[webView convertPoint:locationInWindow fromView:nil] modifierFlags:modifierFlags]) {
            // The page must not treat the click that follows as the release of the last tracked touch.
            if ([self _isHoverActivatedByClickAtLocation:[webView convertPoint:locationInWindow fromView:nil]])
                [self _dispatchTrackedPointerEventWithPhase:WebKit::WebEventPhase::Cancelled atLocationInWindow:locationInWindow modifierFlags:modifierFlags];
            break;
        }

        _isTrackingPointer = true;
        _trackedPointerHasMoved = false;
        _trackedPointerStartLocationInWindow = locationInWindow;
        _trackedPointerLastLocationInWindow = locationInWindow;
        [self _dispatchTrackedPointerEventWithPhase:WebKit::WebEventPhase::Began atLocationInWindow:locationInWindow modifierFlags:modifierFlags];
        break;

    case NSGestureRecognizerStateChanged:
        if (!_isTrackingPointer)
            break;

        _trackedPointerLastLocationInWindow = locationInWindow;

        // Report no movement until the touch has moved too far to be a tap, so that a
        // touch that is held still reads as still.
        if (!_trackedPointerHasMoved) {
            auto movementInWindow = NSMakeSize(locationInWindow.x - _trackedPointerStartLocationInWindow.x, locationInWindow.y - _trackedPointerStartLocationInWindow.y);
            if (![self _movementExceedsClickAllowableMovement:movementInWindow])
                break;
            _trackedPointerHasMoved = true;
        }

        [self _dispatchTrackedPointerEventWithPhase:WebKit::WebEventPhase::Changed atLocationInWindow:locationInWindow modifierFlags:modifierFlags];
        break;

    case NSGestureRecognizerStateEnded:
        if (!std::exchange(_isTrackingPointer, false))
            break;

        [self _dispatchTrackedPointerEventWithPhase:WebKit::WebEventPhase::Ended atLocationInWindow:_trackedPointerHasMoved ? locationInWindow : _trackedPointerStartLocationInWindow modifierFlags:modifierFlags];
        break;

    case NSGestureRecognizerStateCancelled:
        [self _cancelPointerTrackingIfNeeded];
        break;

    default:
        break;
    }
}

- (void)pointerTrackingGestureRecognized:(NSGestureRecognizer *)gesture
{
    RetainPtr webView = _view.get();
    if (!webView)
        return;

    WK_APPKIT_GESTURE_CONTROLLER_RELEASE_LOG_DEBUG([webView _protectedPage]->logIdentifier(), "%@", gestureLogDescription(gesture));

    RELEASE_ASSERT(_pointerTrackingGestureRecognizer == gesture);

    switch (gesture.state) {
    case NSGestureRecognizerStateCancelled:
    case NSGestureRecognizerStateFailed:
        [self _cancelPointerTrackingIfNeeded];
        break;

    default:
        break;
    }
}

#pragma mark - Image Analysis

// Gesture-driven Live Text is arbitrated by three recognizers, plus the deferral token above:
//
//   1. _imageAnalysisGestureRecognizer (the "preflight") -- a settled 0.1s press that kicks off Vision
//      image analysis. It's a passive observer of the interaction it measures: it recognizes
//      simultaneously with everything, prevents nothing, and is always allowed to begin.
//   2. _imageAnalysisTextSelectionDeferringGestureRecognizer -- holds the text-selection gestures over an image until
//      analysis resolves.
//   3. _imageAnalysisDragAndContextMenuDeferringGestureRecognizer -- holds the drag-press and secondary-click
//      (context menu) recognizers over an image until analysis resolves.
//
// The two deferrals resolve to *opposite* booleans (see -_resolveImageAnalysisDeferralsWithOutcome:):
// on "text found" we must ALLOW text selection while PREVENTING drag / context menu (Live Text wins),
// and the reverse on "no text". A single WKDeferringGestureRecognizer can't express that -- its
// -endDeferralShouldPreventGestures: applies one boolean (state = .ended / .failed) to everything it
// defers -- so the two opposite outcomes require two separate deferrals.
//
// iOS needs no fallback deferral because its drag / context menu are UIKit interactions gated by a
// ProceedWithTextSelectionInImage callback. macOS drag-press / secondary-click are NSGestureRecognizers
// on independent timers, so they must be *deferred* to keep them from firing before analysis resolves.

- (void)imageAnalysisGestureRecognized:(NSGestureRecognizer *)gesture
{
    RetainPtr webView = _view.get();
    if (!webView)
        return;

    RELEASE_ASSERT(_imageAnalysisGestureRecognizer == gesture);

    if (gesture.state != NSGestureRecognizerStateBegan)
        return;

    if (protect([webView _impl])->ignoresAllEvents())
        return;

    WK_APPKIT_GESTURE_CONTROLLER_RELEASE_LOG([webView _protectedPage]->logIdentifier(), "%@", gestureLogDescription(gesture));

    auto request = [self _positionInformationRequestAtLocation:[gesture locationInView:webView.get()]];
    request.includeImageData = true;

    // The token keeps the image-analysis deferral open until the async analysis chain finishes (or is
    // abandoned). Capturing it through each stage means the deferral resolves exactly when the last
    // stage completes; dropping it early (e.g. not an image) resolves it as "allow text selection".
    _positionInformationManager->doAfterUpdate(request, [weakSelf = WeakObjCPtr<WKAppKitGestureController>(self), gestureDeferralToken = WebKit::ImageAnalysisGestureDeferralToken::create(self)](const auto& optionalInfo) mutable {
        if (!optionalInfo)
            return;

        const auto& info = *optionalInfo;

        RetainPtr strongSelf = weakSelf.get();
        if (!strongSelf)
            return;

        RetainPtr webView = strongSelf->_view.get();
        if (!webView)
            return;

        if (!isAnalyzableImageForLiveText(info)) {
            // Not an analyzable image: leave both image-analysis deferrals with the default
            // NotApplicable outcome, so text selection and the drag / context-menu fallback each
            // resolve on their own (non-image) merits.
            return;
        }

        // This dereference is guaranteed to be non-nil due to the `isAnalyzableImageForLiveText` check above.
        const auto elementContext = *info.hostImageOrVideoElementContext;

        // This dereference is guaranteed to be non-nil due to the `isAnalyzableImageForLiveText` check above.
        RetainPtr cgImage = info.image->createPlatformImage();
        if (!cgImage) {
            // An image we can't rasterize: treat it as an image without text so the press falls
            // through to drag / context menu.
            gestureDeferralToken->setOutcome(WebKit::ImageAnalysisDeferralOutcome::NoText);
            strongSelf->_lastCompletedImageAnalysis = WebKit::CompletedImageAnalysis { elementContext, WebKit::ImageAnalysisDeferralOutcome::NoText };
            return;
        }

        RELEASE_LOG(ImageAnalysis, "Image analysis preflight gesture initiated.");

        const auto requestLocation = info.request.point;

        RetainPtr analyzerRequest = WebKit::createImageAnalyzerRequest(cgImage.get(), VKAnalysisTypeText);
        const auto startTime = MonotonicTime::now();
        protect([webView _impl])->processImageAnalyzerRequest(analyzerRequest.get(), [weakSelf, elementContext, requestLocation, gestureDeferralToken = WTF::move(gestureDeferralToken), startTime](RetainPtr<VKCImageAnalysis>&& result, NSError *) mutable {
            RetainPtr strongSelf = weakSelf.get();
            if (!strongSelf)
                return;

            RetainPtr webView = strongSelf->_view.get();
            if (!webView)
                return;

            auto hasTextResults = [result hasResultsForAnalysisTypes:VKAnalysisTypeText];
            RELEASE_LOG(ImageAnalysis, "Image analysis completed in %.0f ms (found text? %d)", (MonotonicTime::now() - startTime).milliseconds(), hasTextResults);

            [webView _protectedPage]->updateWithTextRecognitionResult(WebKit::makeTextRecognitionResult(result.get()), elementContext, requestLocation, [weakSelf, elementContext, gestureDeferralToken = WTF::move(gestureDeferralToken)](const auto& updateResult) mutable {
                // Text found and injected as an image overlay -> allow the deferred text selection and
                // prevent the drag / context-menu fallback (Live Text wins). Otherwise -> the reverse.
                auto outcome = updateResult == WebKit::TextRecognitionUpdateResult::Text
                    ? WebKit::ImageAnalysisDeferralOutcome::FoundText
                    : WebKit::ImageAnalysisDeferralOutcome::NoText;

                gestureDeferralToken->setOutcome(outcome);

                if (RetainPtr strongSelf = weakSelf.get())
                    strongSelf->_lastCompletedImageAnalysis = WebKit::CompletedImageAnalysis { elementContext, outcome };
            });
        });
    });
}

- (BOOL)_outcome:(WebKit::ImageAnalysisDeferralOutcome)outcome preventsGesturesDeferredBy:(NSGestureRecognizer *)deferringGestureRecognizer
{
    // Text found -> Live Text wins: allow the deferred text selection, prevent the drag / context-menu
    // fallback. No text -> the reverse.
    if (deferringGestureRecognizer == _imageAnalysisTextSelectionDeferringGestureRecognizer)
        return outcome == WebKit::ImageAnalysisDeferralOutcome::NoText;

    if (deferringGestureRecognizer == _imageAnalysisDragAndContextMenuDeferringGestureRecognizer)
        return outcome == WebKit::ImageAnalysisDeferralOutcome::FoundText;

    ASSERT_NOT_REACHED();
    return NO;
}

- (void)_resolveImageAnalysisDeferralsWithOutcome:(WebKit::ImageAnalysisDeferralOutcome)outcome
{
    if (_imageAnalysisDeferralState == WebKit::ImageAnalysisDeferralState::Deferring)
        _imageAnalysisDeferralState = WebKit::ImageAnalysisDeferralState::Undecided;

    BOOL preventTextSelection = [self _outcome:outcome preventsGesturesDeferredBy:_imageAnalysisTextSelectionDeferringGestureRecognizer.get()];
    BOOL preventDragAndContextMenu = [self _outcome:outcome preventsGesturesDeferredBy:_imageAnalysisDragAndContextMenuDeferringGestureRecognizer.get()];

    // Only resolve a deferral that's still deferring. A deferral may already be resolved by the time the
    // analysis token drops -- e.g. it failed on lift (immediatelyFailsAfterTouchEnd) before slow
    // analysis finished -- and re-setting an already-terminal gesture state would be a no-op at best.
    if ([_imageAnalysisTextSelectionDeferringGestureRecognizer state] == NSGestureRecognizerStatePossible)
        [_imageAnalysisTextSelectionDeferringGestureRecognizer endDeferralShouldPreventGestures:preventTextSelection];

    if ([_imageAnalysisDragAndContextMenuDeferringGestureRecognizer state] == NSGestureRecognizerStatePossible)
        [_imageAnalysisDragAndContextMenuDeferringGestureRecognizer endDeferralShouldPreventGestures:preventDragAndContextMenu];
}

#pragma mark - WKPressGestureRecognizerDelegate

- (void)pressGestureRecognizerDidFail:(WKPressGestureRecognizer *)gestureRecognizer
{
    if (gestureRecognizer != _imageAnalysisGestureRecognizer)
        return;

    // Similar to iOS's -imageAnalysisGestureDidFail: if the initial gesture fails, resolve our deferrals immediately.
    if (_imageAnalysisDeferralState != WebKit::ImageAnalysisDeferralState::Deferring) {
        _imageAnalysisDeferralState = WebKit::ImageAnalysisDeferralState::GestureFailed;
        return;
    }

    if (RetainPtr webView = _view.get())
        WK_APPKIT_GESTURE_CONTROLLER_RELEASE_LOG([webView _protectedPage]->logIdentifier(), "Image analysis preflight failed; releasing image-analysis deferrals");

    [self _resolveImageAnalysisDeferralsWithOutcome:WebKit::ImageAnalysisDeferralOutcome::NotApplicable];
}

#pragma mark - WKDeferringGestureRecognizerDelegate

- (BOOL)deferringGestureRecognizer:(WKDeferringGestureRecognizer *)deferringGestureRecognizer shouldDeferOtherGestureRecognizer:(NSGestureRecognizer *)gestureRecognizer
{
    RetainPtr webView = _view.get();
    if (!webView)
        return NO;

    // Live Text (see the Image Analysis design note): the fallback deferral holds the drag-press /
    // secondary-click recognizers -- not text selection -- until analysis resolves, so a slow analysis
    // can't let drag-press fire and drag the image before Live Text has a chance to win.
    if (deferringGestureRecognizer == _imageAnalysisDragAndContextMenuDeferringGestureRecognizer)
        return gestureRecognizer == _dragPressGestureRecognizer || gestureRecognizer == _secondaryClickGestureRecognizer;

    // Defer panning any scroll view that encloses the web view so that we can delegate to direct-manipulation elements if needed.
    if (deferringGestureRecognizer == _enclosingScrollViewPanDeferringGestureRecognizer) {
        if (!isBuiltInScrollViewPanGestureRecognizer(gestureRecognizer))
            return NO;

        RetainPtr scrollView = dynamic_objc_cast<NSScrollView>(gestureRecognizer.view);
        return scrollView && [webView isDescendantOf:scrollView];
    }

    for (NSGestureRecognizer *textSelectionGesture in [[webView textSelectionManager] gesturesForFailureRequirements]) {
        if (gestureRecognizer == textSelectionGesture)
            return YES;
    }

    return NO;
}

- (BOOL)deferringGestureRecognizer:(WKDeferringGestureRecognizer *)deferringGestureRecognizer shouldDeferGesturesForEventThatWillBeginTouches:(NSEvent *)event
{
    RetainPtr webView = _view.get();
    if (!webView)
        return NO;

    if (deferringGestureRecognizer == _imageAnalysisTextSelectionDeferringGestureRecognizer || deferringGestureRecognizer == _imageAnalysisDragAndContextMenuDeferringGestureRecognizer)
        _imageAnalysisDeferralState = WebKit::ImageAnalysisDeferralState::Undecided;

    if (deferringGestureRecognizer == _enclosingScrollViewPanDeferringGestureRecognizer) {
        if (![webView enclosingScrollView] || ![webView _protectedPage]->hasRunningProcess())
            return NO;

        if (_caughtDeceleratingScroll)
            return NO;
    }

    // An event that catches a decelerating scroll only stops the scroll (and may continue it as a new pan),
    // so it must never begin a text selection or any other deferred gesture, no matter how long it's held
    // before moving.
    if (_caughtDeceleratingScroll) {
        WK_APPKIT_GESTURE_CONTROLLER_RELEASE_LOG_DEBUG([webView _protectedPage]->logIdentifier(), "deferral resolved: event caught a decelerating scroll; preventing deferred gestures");
        [deferringGestureRecognizer endDeferralShouldPreventGestures:YES];
        return YES;
    }

    NSPoint locationInView = [webView convertPoint:[event locationInWindow] fromView:nil];

    const auto isInScrollbar = [self _isPointInScrollbar:locationInView];

    if (!isInScrollbar && protect([webView _impl])->isTextSelectedAtPoint(locationInView)) {
        WK_APPKIT_GESTURE_CONTROLLER_RELEASE_LOG_DEBUG([webView _protectedPage]->logIdentifier(), "deferral: not deferring; text already selected at %@", NSStringFromPoint(locationInView));
        return NO;
    }

    // This deferral waits on the page's reply to the pointerdown and not on position
    // information, so there is only something to wait for if pointer tracking will begin.
    if (deferringGestureRecognizer == _pointerDownDeferringGestureRecognizer)
        return [self _pointerTrackingShouldBeginAtLocation:locationInView modifierFlags:[event modifierFlags]];

    WK_APPKIT_GESTURE_CONTROLLER_RELEASE_LOG_DEBUG([webView _protectedPage]->logIdentifier(), "deferral: deferring; awaiting position info at %@", NSStringFromPoint(locationInView));

    auto request = [self _positionInformationRequestAtLocation:locationInView];
    _positionInformationManager->doAfterUpdate(request, [weakSelf = WeakObjCPtr<WKAppKitGestureController>(self), weakDeferring = WeakObjCPtr<WKDeferringGestureRecognizer>(deferringGestureRecognizer), isInScrollbar](const auto& optionalInfo) {
        RetainPtr strongSelf = weakSelf.get();
        RetainPtr strongDeferring = weakDeferring.get();
        if (!strongSelf || !strongDeferring)
            return;

        if (!optionalInfo) {
            if (strongDeferring == strongSelf->_enclosingScrollViewPanDeferringGestureRecognizer && [strongDeferring state] == NSGestureRecognizerStatePossible)
                [strongDeferring endDeferralShouldPreventGestures:NO];
            return;
        }

        const auto& info = *optionalInfo;

        RetainPtr webView = strongSelf->_view.get();
        if (!webView)
            return;

        auto deferralState = [strongDeferring state];
        if (deferralState != NSGestureRecognizerStatePossible) {
            WK_APPKIT_GESTURE_CONTROLLER_RELEASE_LOG_DEBUG([webView _protectedPage]->logIdentifier(),
                "deferral: position info arrived after deferring gesture exited Possible (state=%ld); skipping resolution", static_cast<long>(deferralState));
            return;
        }

        const auto shouldPreventGestures = [&]() -> std::optional<bool> {
            const auto overLiveTextImage = WebKit::isLiveTextAvailableAndEnabled() && info.isImage;

            // Over a scrollbar: drive the scrollbar, not text selection -- prevent the deferred gestures
            // so the mouse-tracking -> `Scrollbar::mouseDown` path wins.
            if (isInScrollbar) {
                WK_APPKIT_GESTURE_CONTROLLER_RELEASE_LOG_DEBUG([webView _protectedPage]->logIdentifier(), "deferral resolved: over scrollbar; preventing text-selection gestures");
                return true;
            }

            if (strongDeferring == strongSelf->_imageAnalysisTextSelectionDeferringGestureRecognizer
                || strongDeferring == strongSelf->_imageAnalysisDragAndContextMenuDeferringGestureRecognizer) {
                // Image-analysis deferrals (see the Image Analysis design note): over an image with Live
                // Text available, keep deferring (std::nullopt) until the preflight's analysis token
                // resolves both deferrals (see -_resolveImageAnalysisDeferralsWithOutcome:); otherwise this
                // deferral has no opinion, so release. We only have basic hit-test info here (this request
                // does not fetch image data), so key off info.isImage; the preflight does the full
                // analyzability check.
                if (overLiveTextImage) {
                    auto reusableOutcome = strongSelf->_lastCompletedImageAnalysis.and_then([&](const auto& analysis) {
                        return analysis.outcomeFor(info.hostImageOrVideoElementContext);
                    });

                    if (reusableOutcome) {
                        const bool prevent = [strongSelf _outcome:*reusableOutcome preventsGesturesDeferredBy:strongDeferring.get()];
                        WK_APPKIT_GESTURE_CONTROLLER_RELEASE_LOG_DEBUG([webView _protectedPage]->logIdentifier(), "deferral resolved: reusing completed image analysis outcome (prevent=%d)", prevent);
                        return prevent;
                    }

                    if (strongSelf->_imageAnalysisDeferralState == WebKit::ImageAnalysisDeferralState::GestureFailed) {
                        WK_APPKIT_GESTURE_CONTROLLER_RELEASE_LOG_DEBUG([webView _protectedPage]->logIdentifier(), "deferral resolved: image analysis preflight failed; not preventing");
                        return false;
                    }

                    strongSelf->_imageAnalysisDeferralState = WebKit::ImageAnalysisDeferralState::Deferring;
                    return std::nullopt;
                }

                return false;
            }

            if (strongDeferring == strongSelf->_dragDeferringGestureRecognizer) {
                const auto isDraggable = representsDraggableElement(info);

                WK_APPKIT_GESTURE_CONTROLLER_RELEASE_LOG_DEBUG([webView _protectedPage]->logIdentifier(), "deferral resolved: isDraggable=%d (link=%d image=%d attachment=%d dhtml=%d color=%d prefersDrag=%d)", isDraggable, info.isLink, info.isImage, info.isAttachment, info.isDHTMLDraggable, info.isColorInput, info.prefersDraggingOverTextSelection);

                return isDraggable && !overLiveTextImage;
            }

            if (strongDeferring == strongSelf->_secondaryClickDeferringGestureRecognizer) {
                const auto isSelectable = representsSelectableContent(info);
                const auto prefersManipulation = prefersDirectManipulation(info);

                WK_APPKIT_GESTURE_CONTROLLER_RELEASE_LOG_DEBUG([webView _protectedPage]->logIdentifier(), "Resolved deferral: isSelectable=%d prefersDirectManipulation=%d (selectability=%hhu overEditableContent=%d)", isSelectable, prefersManipulation, static_cast<uint8_t>(info.selectability), info.isOverEditableContent);

                return (!isSelectable || prefersManipulation) && !overLiveTextImage;
            }

            if (strongDeferring == strongSelf->_enclosingScrollViewPanDeferringGestureRecognizer) {
                const auto prefersManipulation = prefersDirectManipulation(info);

                WK_APPKIT_GESTURE_CONTROLLER_RELEASE_LOG_DEBUG([webView _protectedPage]->logIdentifier(), "deferral resolved: enclosing scroll view pan yields to content=%d", prefersManipulation);

                return prefersManipulation;
            }

            RELEASE_ASSERT_NOT_REACHED();
        }();

        if (shouldPreventGestures)
            [strongDeferring endDeferralShouldPreventGestures:*shouldPreventGestures];
    });

    return YES;
}

- (void)deferringGestureRecognizer:(WKDeferringGestureRecognizer *)deferringGestureRecognizer didEndTouchesWithEvent:(NSEvent *)event
{
    if (deferringGestureRecognizer.state != NSGestureRecognizerStatePossible)
        return;

    if (RetainPtr webView = _view.get())
        WK_APPKIT_GESTURE_CONTROLLER_RELEASE_LOG([webView _protectedPage]->logIdentifier(), "deferral: touch ended before position info arrived; unblocking text selection");

    if (deferringGestureRecognizer != _pointerDownDeferringGestureRecognizer)
        _positionInformationManager->abandonOutstandingRequest();

    [deferringGestureRecognizer endDeferralShouldPreventGestures:NO];
}

- (void)deferringGestureRecognizer:(WKDeferringGestureRecognizer *)deferringGestureRecognizer didTransitionToState:(NSGestureRecognizerState)state
{
}

#pragma mark - Position Information

- (void)didCommitLoadForMainFrame
{
    _positionInformationManager->invalidate();
    [self resetDOMDoubleClickGestureRecognizer];
    _layerTreeTransactionIdAtLastInteractionStart.reset();
    _lastCompletedImageAnalysis.reset();
    _isTrackingPointer = false;
}

- (void)positionInformationDidChange:(const WebKit::InteractionInformationAtPosition&)info
{
    // Resolving queued callbacks can re-enter into client code (e.g. UI delegate callbacks), which
    // may release the WKWebView and tear `self` down before this method returns.
    RetainPtr protectedSelf = self;
    _positionInformationManager->didChange(info);
}

- (BOOL)_isPointInScrollbar:(NSPoint)locationInViewCoordinates
{
    RetainPtr webView = _view.get();
    if (!webView)
        return NO;

    return protect([webView _impl])->isPointInScrollbar(locationInViewCoordinates);
}

- (BOOL)_secondaryClickShouldBeginAtLocation:(NSPoint)locationInViewCoordinates
{
    RetainPtr webView = _view.get();
    if (!webView)
        return NO;

    int radius = static_cast<int>(std::ceil([_secondaryClickGestureRecognizer allowableMovement]));

    const auto& information = _positionInformationManager->currentInformation();

    bool requestIsValid = [self _positionInformationRequestIsValidAtLocation:locationInViewCoordinates withRadius:radius];
    bool isSecondaryClickable = representsSecondaryClickableElement(information);
    bool isOverSelectableText = information.isOverSelectableText;

    // The secondary click owns points that are not over selectable text (e.g. the page background
    // or a video player). Over a run of selectable text, the text selection manager should win so
    // that a long press selects a word instead of synthesizing a context menu.
    bool shouldBegin = requestIsValid && isSecondaryClickable && !isOverSelectableText;

    WK_APPKIT_GESTURE_CONTROLLER_RELEASE_LOG(
        [webView _protectedPage]->logIdentifier(),
        "Secondary click shouldBegin → %d (hasInfo=%d requestIsValid=%d secondaryClickable=%d overSelectableText=%d selectability=%hhu prefersManipulation=%d image=%d video=%d longClickQuirk=%d radius=%d)",
        shouldBegin,
        _positionInformationManager->hasValidCurrentInformation(),
        requestIsValid,
        isSecondaryClickable,
        isOverSelectableText,
        static_cast<uint8_t>(information.selectability),
        prefersDirectManipulation(information),
        information.isImage,
        information.isOverVideo,
        information.shouldTreatLongClickAsSecondaryClickQuirk,
        radius
    );

    if (!requestIsValid)
        _positionInformationManager->invalidate();

    return shouldBegin;
}

- (WebKit::InteractionInformationRequest)_positionInformationRequestAtLocation:(NSPoint)locationInViewCoordinates
{
    WebKit::InteractionInformationRequest request { WebCore::IntPoint { locationInViewCoordinates } };
    request.inputSource = WebKit::WebEventInputSource::Touch;
    return request;
}

- (NSPoint)_adjustedMouseDownLocationInWindow:(NSPoint)locationInWindow
{
    RetainPtr webView = _view.get();
    if (!webView)
        return locationInWindow;

    auto adjustedLocationInView = _positionInformationManager->currentInformation().nearbySliderInteractionLocation;
    if (!adjustedLocationInView)
        return locationInWindow;

    auto locationInView = [webView convertPoint:locationInWindow fromView:nil];
    if (![self _positionInformationRequestIsValidAtLocation:locationInView withRadius:mouseDownPositionInformationToleranceRadius])
        return locationInWindow;

    NSPoint adjustedLocationInViewCoordinates = *adjustedLocationInView;

    static constexpr int maximumInteractionAdjustmentDistance = 48;
    if (std::abs(adjustedLocationInViewCoordinates.x - locationInView.x) > maximumInteractionAdjustmentDistance
        || std::abs(adjustedLocationInViewCoordinates.y - locationInView.y) > maximumInteractionAdjustmentDistance)
        return locationInWindow;

    if (!NSPointInRect(adjustedLocationInViewCoordinates, [webView bounds]))
        return locationInWindow;

    return [webView convertPoint:adjustedLocationInViewCoordinates toView:nil];
}

- (BOOL)_positionInformationRequestIsValidAtLocation:(NSPoint)locationInViewCoordinates withRadius:(NSInteger)radius
{
    auto request = [self _positionInformationRequestAtLocation:locationInViewCoordinates];
    return _positionInformationManager->currentIsApproximatelyValid(request, radius);
}

- (BOOL)_dragPressShouldBeginAtLocation:(NSPoint)locationInViewCoordinates
{
    RetainPtr webView = _view.get();
    if (!webView)
        return NO;

    int radius = static_cast<int>(std::ceil([_dragPressGestureRecognizer allowableMovement]));

    const auto& information = _positionInformationManager->currentInformation();

    // FIXME: Migrate to requestDragStart: IPC for an authoritative decision.
    // The heuristic below approximates DragController::draggableElement() by consulting the same element-type and style signals.
    bool isDraggable = representsDraggableElement(information);
    bool requestIsValid = [self _positionInformationRequestIsValidAtLocation:locationInViewCoordinates withRadius:radius];
    bool shouldDrag = requestIsValid && isDraggable && !information.isHoverActivatedByClick;

    WK_APPKIT_GESTURE_CONTROLLER_RELEASE_LOG(
        [webView _protectedPage]->logIdentifier(),
        "Drag-press shouldBegin → %d (hasInfo=%d link=%d image=%d attachment=%d dhtml=%d color=%d prefersDrag=%d hoverActivatedByClick=%d radius=%d)",
        shouldDrag,
        _positionInformationManager->hasValidCurrentInformation(),
        information.isLink,
        information.isImage,
        information.isAttachment,
        information.isDHTMLDraggable,
        information.isColorInput,
        information.prefersDraggingOverTextSelection,
        information.isHoverActivatedByClick,
        radius
    );

    if (!requestIsValid)
        _positionInformationManager->invalidate();

    return shouldDrag;
}

- (BOOL)_panShouldBeginAtLocation:(NSPoint)locationInViewCoordinates
{
    RetainPtr webView = _view.get();
    if (!webView)
        return NO;

    bool requestIsValid = [self _positionInformationRequestIsValidAtLocation:locationInViewCoordinates withRadius:panPositionInformationToleranceRadius];

    const auto& information = _positionInformationManager->currentInformation();

    // FIXME: (rdar://181964604) Because of this logic, vertically scrolling over these elements likely will not work.
    bool prefersInteraction = prefersDirectManipulation(information);
    bool usesHoverActivatedByClickBounds = !requestIsValid && [self _isInsideHoverActivatedByClickBoundsAtLocation:locationInViewCoordinates];
    bool yieldToContent = (requestIsValid && (prefersInteraction || information.isHoverActivatedByClick)) || usesHoverActivatedByClickBounds;

    WK_APPKIT_GESTURE_CONTROLLER_RELEASE_LOG(
        [webView _protectedPage]->logIdentifier(),
        "Pan shouldBegin → %d (hasInfo=%d valid=%d prefersInteraction=%d hoverActivatedByClick=%d fallback=%d)",
        !yieldToContent,
        _positionInformationManager->hasValidCurrentInformation(),
        requestIsValid,
        prefersInteraction,
        information.isHoverActivatedByClick,
        usesHoverActivatedByClickBounds
    );

    return !yieldToContent;
}

- (BOOL)_isInsideHoverActivatedByClickBoundsAtLocation:(NSPoint)locationInViewCoordinates
{
    RetainPtr webView = _view.get();
    if (!webView)
        return NO;

    auto bounds = [webView _protectedPage]->hoverActivatedByClickBounds();
    return bounds && bounds->contains(WebCore::IntPoint { locationInViewCoordinates });
}

- (BOOL)_isHoverActivatedByClickAtLocation:(NSPoint)locationInViewCoordinates
{
    if (![self _positionInformationRequestIsValidAtLocation:locationInViewCoordinates withRadius:panPositionInformationToleranceRadius])
        return [self _isInsideHoverActivatedByClickBoundsAtLocation:locationInViewCoordinates];

    return _positionInformationManager->currentInformation().isHoverActivatedByClick;
}

#pragma mark - Drag Handling

- (void)dragPressGestureRecognized:(NSGestureRecognizer *)gesture
{
    RetainPtr webView = _view.get();
    if (!webView)
        return;

    WK_APPKIT_GESTURE_CONTROLLER_RELEASE_LOG_DEBUG([webView _protectedPage]->logIdentifier(), "%@", gestureLogDescription(gesture));

    if (_dragPressGestureRecognizer != gesture)
        return;

    CheckedPtr impl = [webView _impl];
    if (impl->ignoresAllEvents()) {
        WK_APPKIT_GESTURE_CONTROLLER_RELEASE_LOG_DEBUG([webView _protectedPage]->logIdentifier(), "Ignored gesture");
        return;
    }

    ALLOW_NEW_API_WITHOUT_GUARDS_BEGIN
    auto modifierFlags = [gesture modifierFlags];
    ALLOW_NEW_API_WITHOUT_GUARDS_END
    NSPoint locationInWindow = [gesture locationInView:nil];
    auto windowNumber = impl->windowNumber();
    auto timestamp = GetCurrentEventTime();

    switch (gesture.state) {
    case NSGestureRecognizerStateBegan: {
        [self _handleTapCancelled];
        _dragGestureHasSentMouseDown = false;
        _dragGestureDidReceiveDragStart = false;
        ++_dragIdentifier;

        RetainPtr mouseDown = [NSEvent mouseEventWithType:NSEventTypeLeftMouseDown location:locationInWindow modifierFlags:modifierFlags timestamp:timestamp windowNumber:windowNumber context:nil eventNumber:0 clickCount:1 pressure:1.0];
        impl->mouseDown(mouseDown.get(), WebKit::WebEventInputSource::Touch, WebCore::PlatformMouseEvent::CanInitiateDrag::Yes);
        _dragGestureHasSentMouseDown = true;

        [_dragPressGestureRecognizer beginReportingMovementFromWindowLocation:locationInWindow];
        break;
    }
    case NSGestureRecognizerStateChanged: {
        if (!_dragGestureHasSentMouseDown)
            break;
        // Drive WebCore's drag-initiation hysteresis. Once the session exists, AppKit tracks the
        // gesture itself and WebCore is driven by the platform drag callbacks, so we stop feeding it.
        if (!_gestureDraggingSession) {
            RetainPtr mouseDragged = [NSEvent mouseEventWithType:NSEventTypeLeftMouseDragged location:locationInWindow modifierFlags:modifierFlags timestamp:timestamp windowNumber:windowNumber context:nil eventNumber:0 clickCount:1 pressure:1.0];
            mouseDragged = [_dragPressGestureRecognizer eventReportingMovement:mouseDragged atWindowLocation:locationInWindow];
            impl->mouseDragged(mouseDragged, WebKit::WebEventInputSource::Touch, WebCore::PlatformMouseEvent::CanInitiateDrag::Yes);
        }
        break;
    }
    case NSGestureRecognizerStateEnded:
    case NSGestureRecognizerStateCancelled:
    case NSGestureRecognizerStateFailed: {
        if (!_dragGestureHasSentMouseDown)
            break;

        RetainPtr mouseUp = [NSEvent mouseEventWithType:NSEventTypeLeftMouseUp location:locationInWindow modifierFlags:modifierFlags timestamp:timestamp windowNumber:windowNumber context:nil eventNumber:0 clickCount:1 pressure:0.0];
        mouseUp = [_dragPressGestureRecognizer eventReportingMovement:mouseUp atWindowLocation:locationInWindow];
        impl->mouseUp(mouseUp.get(), WebKit::WebEventInputSource::Touch, WebCore::PlatformMouseEvent::CanInitiateDrag::Yes);

        // Normally, drag state is cleared in draggingSessionEnded: (normal completion) or in startDrag() when
        // beginDraggingSessionWithItems:gesture: returns nil (gesture ended before session started).
        // But, if the page prevents dragstart, we won't get startDrag(), so clear the state ourselves.
        [webView _protectedPage]->doAfterProcessingAllPendingMouseEvents([weakSelf = WeakObjCPtr<WKAppKitGestureController>(self), dragIdentifier = _dragIdentifier] {
            RetainPtr strongSelf = weakSelf.get();
            if (!strongSelf || strongSelf->_dragIdentifier != dragIdentifier)
                return;
            if (!strongSelf->_dragGestureHasSentMouseDown || strongSelf->_dragGestureDidReceiveDragStart || strongSelf->_gestureDraggingSession)
                return;
            strongSelf->_dragGestureHasSentMouseDown = false;
        });
        break;
    }
    default:
        break;
    }
}

#pragma mark - Click Handling

- (void)_updateLayerTreeTransactionIdAtLastInteractionStart
{
    RetainPtr webView = _view.get();
    if (!webView)
        return;

    RefPtr drawingArea = [webView _protectedPage]->drawingArea();
    if (!drawingArea)
        return;

    RefPtr remoteDrawingArea = dynamicDowncast<WebKit::RemoteLayerTreeDrawingAreaProxy>(*drawingArea);
    if (!remoteDrawingArea)
        return;

    _layerTreeTransactionIdAtLastInteractionStart = remoteDrawingArea->lastCommittedMainFrameLayerTreeTransactionID();
}

- (void)_handleTapBegan:(NSGestureRecognizer *)gesture
{
    RetainPtr webView = _view.get();
    if (!webView)
        return;

    // Equivalent to acceptsFirstMouse, but here because potential taps are asynchronous, which
    // means that the window can get focus from this tap before we complete the click.
    bool commandKeyIsDown = [gesture modifierFlags] & NSEventModifierFlagCommand;
    if (![[webView window] isKeyWindow] && !commandKeyIsDown) {
        WK_APPKIT_GESTURE_CONTROLLER_RELEASE_LOG([webView _protectedPage]->logIdentifier(), "Tap began in an inactive window; suppressing");
        return;
    }

    if (_isSuppressingSingleClickGestureForTextSelection)
        return;

    WebCore::FloatPoint position = [gesture locationInView:webView.get()];

    [self _updateLayerTreeTransactionIdAtLastInteractionStart];

    _latestTapID = WebKit::TapIdentifier::generate();
    _potentialTapInProgress = true;

    [_clickHighlightController beginRequest:*_latestTapID expectsFastCommit:YES];

    [webView _protectedPage]->potentialTapAtPosition(std::nullopt, WebCore::FloatPoint(position), false, *_latestTapID, WebKit::WebEventInputSource::Touch);
}

- (void)_handleTapEnded:(NSGestureRecognizer *)gesture
{
    RetainPtr webView = _view.get();
    if (!webView)
        return;

    if (!_potentialTapInProgress)
        return;

    [self _endPotentialTapAndEnableDoubleTapGesturesIfNecessary];

    if (!_layerTreeTransactionIdAtLastInteractionStart) {
        [self _handleTapCancelled];
        return;
    }

    // If this tap completes a double tap, the web process delivers it as a double click when there is a listener
    // for one, instead of the DOM double-click gesture also sending it.
    auto completesDoubleClick = [self takeCompletedDOMDoubleClick] ? WebKit::CompletesDoubleClick::Yes : WebKit::CompletesDoubleClick::No;

    RetainPtr clickHighlightController = _clickHighlightController;
    [clickHighlightController showPendingHighlightForCommittedClick];

    auto modifiers = WebKit::WebEventFactory::toWebEventModifierFlags([gesture modifierFlags]);
    [webView _protectedPage]->commitPotentialTap(std::nullopt, modifiers, *_layerTreeTransactionIdAtLastInteractionStart, WebCore::mousePointerID, completesDoubleClick);

    [clickHighlightController fadeUnlessAwaitingHighlight];
}

- (void)_handleTapCancelled
{
    [protect(_clickHighlightController) cancel];

    if (!_potentialTapInProgress)
        return;

    _potentialTapInProgress = false;

    if (RetainPtr webView = _view.get())
        [webView _protectedPage]->cancelPotentialTap();
}

- (void)_endPotentialTapAndEnableDoubleTapGesturesIfNecessary
{
    _potentialTapInProgress = false;
    [self _setDoubleTapGesturesEnabled:YES];
}

- (void)_setDoubleTapGesturesEnabled:(BOOL)enabled
{
    [_doubleClickGestureRecognizer setEnabled:enabled];
}

#if ENABLE(TWO_PHASE_CLICKS)

#pragma mark - Two-Phase Click Response Handlers

- (BOOL)isPotentialTapInProgress
{
    return _potentialTapInProgress;
}

- (WKClickHighlightController *)clickHighlightController
{
    return _clickHighlightController.get();
}

- (void)didGetTapHighlightForRequest:(WebKit::TapIdentifier)requestID color:(const WebCore::Color&)color quads:(const Vector<WebCore::FloatQuad>&)highlightedQuads cornerRadii:(WebCore::CornerRadii&&)cornerRadii nodeHasBuiltInClickHandling:(BOOL)nodeHasBuiltInClickHandling
{
    RetainPtr webView = _view.get();
    if (!webView)
        return;

    WK_APPKIT_GESTURE_CONTROLLER_RELEASE_LOG([webView _protectedPage]->logIdentifier(), "Received tap highlight for request %llu, nodeHasBuiltInClickHandling=%d", requestID.toUInt64(), nodeHasBuiltInClickHandling);

    [protect(_clickHighlightController) didReceiveHighlightForRequest:requestID color:color quads:highlightedQuads cornerRadii:WTF::move(cornerRadii) nodeHasBuiltInClickHandling:nodeHasBuiltInClickHandling];
}

- (void)disableDoubleTapGesturesDuringTapIfNecessary:(WebKit::TapIdentifier)requestID
{
    if (_latestTapID != requestID)
        return;

    [self _setDoubleTapGesturesEnabled:NO];
}

- (void)commitPotentialTapFailed
{
    RetainPtr webView = _view.get();
    if (!webView)
        return;

    [self _handleTapCancelled];

    WK_APPKIT_GESTURE_CONTROLLER_RELEASE_LOG_ERROR([webView _protectedPage]->logIdentifier(), "Commit potential tap failed");
}

- (void)didCompleteSyntheticClick
{
    RetainPtr webView = _view.get();
    if (!webView)
        return;

    WK_APPKIT_GESTURE_CONTROLLER_RELEASE_LOG([webView _protectedPage]->logIdentifier(), "Synthetic click completed");

    bool hasHoverActivatedByClick = [webView _protectedPage]->hoverActivatedByClickBounds().has_value();
    if (std::exchange(_mayHaveHoverActivatedByClick, hasHoverActivatedByClick) || hasHoverActivatedByClick)
        _positionInformationManager->invalidate();
}

- (void)didHandleTapAsHover
{
    RetainPtr webView = _view.get();
    if (!webView)
        return;

    WK_APPKIT_GESTURE_CONTROLLER_RELEASE_LOG([webView _protectedPage]->logIdentifier(), "Tap was handled as hover");

    _mayHaveHoverActivatedByClick = true;
    _positionInformationManager->invalidate();
}

- (void)didNotHandleTapAsClick:(const WebCore::IntPoint&)point
{
    RetainPtr webView = _view.get();
    if (!webView)
        return;

    WK_APPKIT_GESTURE_CONTROLLER_RELEASE_LOG([webView _protectedPage]->logIdentifier(), "Tap at (%d, %d) was not handled as click", point.x(), point.y());

    // FIXME: Consider smart magnification here if a double tap is pending and the point hasn't moved significantly.
}

#pragma mark - WKClickHighlightControllerDelegate

- (void)clickHighlightController:(WKClickHighlightController *)controller installHighlightView:(WKClickHighlightView *)highlightView
{
    if (RetainPtr webView = _view.get())
        protect([webView _impl])->installClickHighlightView(highlightView);
}

- (CGFloat)clickHighlightControllerContentScale:(WKClickHighlightController *)controller
{
    // The highlighted quads are already in view coordinates.
    return 1;
}

- (CGFloat)clickHighlightControllerCornerRadiusScale:(WKClickHighlightController *)controller
{
    RetainPtr webView = _view.get();
    if (!webView)
        return 1;

    RefPtr page = [webView _protectedPage];
    return page->pageScaleFactor() * page->viewScaleFactor();
}

- (WebCore::FloatRect)clickHighlightControllerUnobscuredRect:(WKClickHighlightController *)controller
{
    RetainPtr webView = _view.get();
    if (!webView)
        return { };

    WebCore::FloatRect unobscuredRect { [webView bounds] };
    unobscuredRect.contract([webView _protectedPage]->obscuredContentInsets());
    return unobscuredRect;
}

- (WebCore::FloatRect)clickHighlightControllerBoundaryRect:(WKClickHighlightController *)controller
{
    return [self clickHighlightControllerUnobscuredRect:controller];
}

- (BOOL)clickHighlightControllerIsPotentialTapInProgress:(WKClickHighlightController *)controller
{
    return _potentialTapInProgress;
}

#endif

#pragma mark - Wheel Event Handling

- (void)sendWheelEventForGesture:(NSPanGestureRecognizer *)gesture
{
    RetainPtr webView = _view.get();
    if (!webView)
        return;

    auto timestamp = MonotonicTime::fromRawSeconds([gesture timestamp]);
    WebCore::FloatPoint locationInView { [gesture locationInView:webView] };
    WebCore::IntPoint position { locationInView };
    auto globalPosition { WebCore::globalPoint([gesture locationInView:nil], [webView window]) };
    auto gestureDelta { translationInView(gesture, webView.get()) };

    if (std::exchange(_suppressNextPanScrollDelta, false))
        gestureDelta = { };

    if (RefPtr page = [webView _protectedPage]; page->delegatesScalingToUIProcess()) {
        CheckedPtr impl = [webView _impl];
        if (RefPtr gestureController = impl->gestureController(); gestureController && gestureController->hasActiveMagnificationGesture()) {
            gestureDelta = { };
            gestureController->moveMagnificationOrigin(locationInView);
        } else if ([_magnificationGestureRecognizer state] == NSGestureRecognizerStateEnded)
            gestureDelta = { };
    }

    auto pinnedState = [webView _protectedPage]->pinnedStateIncludingAncestorsAtPoint(locationInView);
    bool prefersUnlockedScroll = [self prefersUnlockedScroll:_panGestureRecognizer];
    bool canScrollHorizontally = [_panGestureRecognizer _canPanHorizontally] && !(pinnedState.left() && pinnedState.right());
    bool canScrollVertically = [_panGestureRecognizer _canPanVertically] && !(pinnedState.top() && pinnedState.bottom());
    gestureDelta = WebCore::FloatSize { _directionalScrollLockTracker->update(gestureDelta, canScrollHorizontally, canScrollVertically, prefersUnlockedScroll, [gesture timestamp]) };

    auto granularity = WebKit::WebWheelEvent::Granularity::ScrollByPixelWheelEvent;
    bool directionInvertedFromDevice = false;
    auto phase = toWebEventPhase(gesture.state);
    auto momentumPhase = WebKit::WebWheelEvent::Phase::None;
    bool hasPreciseScrollingDeltas = true;
    uint32_t scrollCount = 1;
    auto ioHIDEventTimestamp = timestamp;
    std::optional<WebCore::FloatSize> rawPlatformDelta;
    auto momentumEndType = WebKit::WebWheelEvent::MomentumEndType::Unknown;

    auto makeWheelEvent = [&](WebCore::FloatSize delta) {
        auto wheelTicks { delta.scaled(1. / static_cast<float>(WebCore::Scrollbar::pixelsPerLineStep())) };
        auto unacceleratedScrollingDelta = delta;
        return WebKit::NativeWebWheelEvent::create(WebKit::WebWheelEvent::create({ WebKit::WebEventType::Wheel, { }, timestamp }, {
            .position = WebCore::IntPoint { position },
            .globalPosition = WebCore::IntPoint { globalPosition },
            .delta = delta,
            .wheelTicks = wheelTicks,
            .granularity = granularity,
            .directionInvertedFromDevice = directionInvertedFromDevice,
            .phase = phase,
            .momentumPhase = momentumPhase,
            .hasPreciseScrollingDeltas = hasPreciseScrollingDeltas,
            .scrollCount = scrollCount,
            .unacceleratedScrollingDelta = unacceleratedScrollingDelta,
            .ioHIDEventTimestamp = ioHIDEventTimestamp,
            .rawPlatformDelta = rawPlatformDelta,
            .momentumEndType = momentumEndType,
            .inputSource = WebKit::WebEventInputSource::Touch,
        }));
    };

    CheckedPtr impl = [webView _impl];

    if (phase == WebKit::WebWheelEvent::Phase::Began)
        _everMagnifiedDuringCurrentGesture = NO;
    if (!WTF::areEssentiallyEqual(impl->magnification(), 1.0))
        _everMagnifiedDuringCurrentGesture = YES;

    bool forwardToGestureController = impl->allowsBackForwardNavigationGestures() && [self prefersForwardingToGestureController:gesture];
    auto dispatchWheelEvent = [&](WebCore::FloatSize delta) {
        [self interruptMomentumForScrollWheelEvent];

        _lastPanWheelEventWasHandledByViewGestureController = forwardToGestureController && protect(impl->ensureGestureController())->handleScrollWheelEvent(makeWheelEvent(delta));
        if (_lastPanWheelEventWasHandledByViewGestureController) {
            WK_APPKIT_GESTURE_CONTROLLER_RELEASE_LOG_DEBUG([webView _protectedPage]->logIdentifier(), "View gesture controller handled gesture");
            return;
        }

        [webView _protectedPage]->handleNativeWheelEvent(makeWheelEvent(delta));
    };

    if (phase == WebKit::WebWheelEvent::Phase::Began) {
        phase = WebKit::WebWheelEvent::Phase::MayBegin;
        dispatchWheelEvent({ });
        phase = WebKit::WebWheelEvent::Phase::Began;
    }

    dispatchWheelEvent(gestureDelta);
}

- (BOOL)everMagnifiedDuringCurrentGesture
{
    return _everMagnifiedDuringCurrentGesture;
}

#pragma mark - Momentum Handling

- (void)startMomentumIfNeededForGesture:(NSPanGestureRecognizer *)gesture
{
    RetainPtr webView = _view.get();
    if (!webView)
        return;

    if (gesture.state != NSGestureRecognizerStateEnded)
        return;

    if (![self supportsMomentumScroll:gesture])
        return;

    // Momentum started now would scroll out of sight and then show up all at once.
    if ([self _isTransformGestureActiveOrEnding]) {
        _fastScrollTracker->reset();
        return;
    }

    // A swipe navigates instead of scrolling, so it has no momentum. Momentum would scroll the page navigated to.
    if (_lastPanWheelEventWasHandledByViewGestureController) {
        _fastScrollTracker->reset();
        return;
    }

    auto unfilteredVelocity = WebCore::toFloatSize(WebCore::FloatPoint { [self panVelocityInView:webView.get()] });

    // Continue the scroll along the same axis the drag was locked to rather than reintroducing
    // diagonal drift; also keeps _fastScrollTracker's velocity heuristics off-axis-clean.
    auto velocity = WebCore::FloatSize { _directionalScrollLockTracker->filterVelocity(unfilteredVelocity, [self prefersUnlockedScroll:gesture]) };

    static constexpr float minimumVelocityForSwipe = 20;
    static constexpr float minimumVelocityForMomentum = 250;

    auto maximumComponentMagnitude = [](WebCore::FloatSize vector) {
        return std::max(std::abs(vector.width()), std::abs(vector.height()));
    };

    // Advance the swipe chain for every gesture that was fast enough to be a swipe, judged on the
    // unfiltered velocity: the user swiped even if the lock just zeroed the axis they swiped along, and
    // the tracker has to see it to consume its caughtMomentum and advance its endTime. Slower gestures
    // leave the tracker alone.
    double fastScrollMultiplier = 1;
    if (maximumComponentMagnitude(unfilteredVelocity) >= minimumVelocityForSwipe)
        fastScrollMultiplier = _fastScrollTracker->update([gesture locationInView:nil], velocity, [gesture timestamp]);

    // Suppressing the gesture itself is judged on the filtered velocity, which can only be smaller, so
    // anything reaching this point has already been through the tracker above.
    auto velocityMagnitude = maximumComponentMagnitude(velocity);
    if (velocityMagnitude < minimumVelocityForMomentum)
        return;

    auto timestamp = MonotonicTime::fromRawSeconds([gesture timestamp]);
    WebCore::IntPoint position { [gesture locationInView:webView.get()] };
    auto globalPosition = WebCore::globalPoint([gesture locationInView:nil], [webView window]);

    Ref momentumEvent = WebKit::WebWheelEvent::create({ WebKit::WebEventType::Wheel, { }, timestamp }, {
        .position = position,
        .globalPosition = WebCore::IntPoint { globalPosition },
        .granularity = WebKit::WebWheelEvent::Granularity::ScrollByPixelWheelEvent,
        .directionInvertedFromDevice = false,
        .phase = WebKit::WebWheelEvent::Phase::None,
        .momentumPhase = WebKit::WebWheelEvent::Phase::Began,
        .hasPreciseScrollingDeltas = true,
        .scrollCount = 1,
        .ioHIDEventTimestamp = timestamp,
        .rawPlatformDelta = std::nullopt,
        .momentumEndType = WebKit::WebWheelEvent::MomentumEndType::Unknown,
        .inputSource = WebKit::WebEventInputSource::Touch,
        .momentumFastScrollMultiplier = static_cast<float>(fastScrollMultiplier),
    });
    Ref nativeMomentumEvent = WebKit::NativeWebWheelEvent::create(momentumEvent);

    nativeMomentumEvent->setRawPlatformDelta([&nativeMomentumEvent, velocity] {
        static constexpr WebCore::FramesPerSecond fallbackMomentumFrameRate { 60 };
        auto momentumFrameRate = WebKit::ScrollingAccelerationCurve::fromNativeWheelEvent(nativeMomentumEvent)
            .or_else([] {
                return WebKit::ScrollingAccelerationCurve::fallbackCurve();
            }).transform([](const auto& curve) {
                return curve.frameRate();
            }).value_or(fallbackMomentumFrameRate);
        auto initialMomentumDelta = velocity / momentumFrameRate;
        return toRawPlatformDelta(initialMomentumDelta);
    }());

#if HAVE(NSREFRESHCONTROLLER)
    // The refresh controller should not track synthetic momentum scrolling.
    protect([webView _impl])->clearRefreshControllerTracking();
#endif

    RefPtr page = [webView _protectedPage];
#if ENABLE(MOMENTUM_EVENT_DISPATCHER)
    // Started first, so that any momentum it ends is ended before this momentum begins.
    if (!_momentumEventGenerator)
        _momentumEventGenerator = makeUnique<WebKit::AppKitGestureMomentumEventGenerator>(self);
    _momentumEventGenerator->start(*page, nativeMomentumEvent);
#endif
    page->handleNativeWheelEvent(WTF::move(nativeMomentumEvent));
    _isMomentumActive = true;

    WK_APPKIT_GESTURE_CONTROLLER_RELEASE_LOG(page->logIdentifier(), "Started momentum scrolling with velocity %.2f pts/s", velocityMagnitude);
}

- (void)interruptMomentumIfNeeded
{
    if (!std::exchange(_isMomentumActive, false))
        return;

    RetainPtr webView = _view.get();
    if (!webView)
        return;

    _fastScrollTracker->didCatchMomentum();
    _directionalScrollLockTracker->didCatchMomentum();
    _caughtDeceleratingScroll = true;
    _suppressNextPanScrollDelta = true;

    _positionInformationManager->invalidate();

#if ENABLE(MOMENTUM_EVENT_DISPATCHER)
    if (_momentumEventGenerator)
        _momentumEventGenerator->interrupt();
#endif

    RefPtr page = [webView _protectedPage];
    page->interruptSyntheticMomentumScrolling();
    WK_APPKIT_GESTURE_CONTROLLER_RELEASE_LOG(page->logIdentifier(), "Interrupted momentum scrolling");
}

- (void)interruptMomentumForScrollWheelEvent
{
#if ENABLE(MOMENTUM_EVENT_DISPATCHER)
    if (_momentumEventGenerator)
        _momentumEventGenerator->interrupt();
#endif
}

- (void)_generatedMomentumDidEnd
{
    _isMomentumActive = false;

    // Only the delta suppression is tied to momentum: once it has stopped, continuing to
    // zero deltas stops top scroll stretching from engaging.
    //
    // Whether the interaction caught a decelerating scroll is a property of the gesture
    // (and not the momentum). Clearing it here lets the scroll interrupt click through.
    // Instead, we should let the gesture end paths own/reset it instead.
    _suppressNextPanScrollDelta = false;
}

- (void)_resetCaughtDeceleratingScroll
{
    _caughtDeceleratingScroll = false;
    _suppressNextPanScrollDelta = false;
}

#pragma mark - Magnification and Rotation

- (double)currentMagnification:(double)magnification atPhase:(WebKit::WebEventPhase)phase
{
    using enum WebKit::WebEventPhase;
    if (phase == Began)
        _lastCumulativeMagnification = 0;
    auto currentMagnification = (1 + magnification) / (1 + _lastCumulativeMagnification) - 1;
    _lastCumulativeMagnification = magnification;
    return currentMagnification;
}

#if ENABLE(MAC_GESTURE_EVENTS)
- (double)currentRotation:(double)rotation atPhase:(WebKit::WebEventPhase)phase
{
    using enum WebKit::WebEventPhase;
    if (phase == Began)
        _lastCumulativeRotation = 0;
    auto currentRotation = rotation - _lastCumulativeRotation;
    _lastCumulativeRotation = rotation;
    return currentRotation;
}
#endif

- (void)magnificationGestureRecognized:(NSMagnificationGestureRecognizer *)gesture
{
    RetainPtr webView = _view.get();
    if (!webView)
        return;

    auto phase = toWebEventPhase(gesture.state);
    auto magnification = [self currentMagnification:gesture.magnification atPhase:phase];

    if (phase == WebKit::WebEventPhase::Began || phase == WebKit::WebEventPhase::Changed)
        [self _transformGestureDidDrive];
    else
        [self _transformGestureDidEnd];

    WebKit::NativeWebGestureEvent::Init init {
        .kind = WebKit::NativeWebGestureEvent::Kind::Magnification,
        .phase = phase,
        .locationInWindow = [self gestureCentroidInWindowForGesture:gesture],
        .gestureScale = static_cast<float>(magnification),
        .gestureRotation = 0,
        .timestamp = MonotonicTime::fromRawSeconds(GetCurrentEventTime()),
        .allowsNativeZoom = static_cast<bool>([self magnificationGestureRecognizerCanZoom]),
        .inputSource = WebKit::WebEventInputSource::Touch,
    };
    auto webEvent = WebKit::NativeWebGestureEvent::create(init, webView.getAutoreleased());

    CheckedPtr viewImpl = [webView _impl];
    RefPtr page = [webView _protectedPage];
    if (!viewImpl->allowsMagnification()) {
#if ENABLE(MAC_GESTURE_EVENTS)
        if (webEvent)
            page->handleGestureEvent(*webEvent);
#endif
        return;
    }

    if (phase == WebKit::WebEventPhase::Began)
        viewImpl->dismissContentRelativeChildWindowsWithAnimation(false);

    Ref gestureController = viewImpl->ensureGestureController();

#if ENABLE(MAC_GESTURE_EVENTS)
    if (gestureController->hasActiveMagnificationGesture()) {
        gestureController->handleMagnificationGesture(magnification, phase, webEvent ? webEvent->position() : WebCore::FloatPoint { }, WebKit::WebEventInputSource::Touch);
        return;
    }

    if (webEvent)
        page->handleGestureEvent(*webEvent);
#else
    gestureController->handleMagnificationGesture(magnification, phase, webEvent ? webEvent->position() : WebCore::FloatPoint { }, WebKit::WebEventInputSource::Touch);
#endif
}

#if ENABLE(MAC_GESTURE_EVENTS)

- (void)rotationGestureRecognized:(NSRotationGestureRecognizer *)gesture
{
    RetainPtr webView = _view.get();
    if (!webView)
        return;

    auto phase = toWebEventPhase(gesture.state);

    if (phase == WebKit::WebEventPhase::Began || phase == WebKit::WebEventPhase::Changed)
        [self _transformGestureDidDrive];
    else
        [self _transformGestureDidEnd];

    WebKit::NativeWebGestureEvent::Init init {
        .kind = WebKit::NativeWebGestureEvent::Kind::Rotation,
        .phase = phase,
        .locationInWindow = [self gestureCentroidInWindowForGesture:gesture],
        .gestureScale = 0,
        .gestureRotation = static_cast<float>([self currentRotation:gesture.rotationInDegrees atPhase:phase]),
        .timestamp = MonotonicTime::fromRawSeconds(GetCurrentEventTime()),
        .inputSource = WebKit::WebEventInputSource::Touch,
    };
    if (auto webEvent = WebKit::NativeWebGestureEvent::create(init, webView.getAutoreleased()))
        [webView _protectedPage]->handleGestureEvent(*webEvent);
}

#endif

#pragma mark - Drag Gesture State

- (NSGestureRecognizer *)activeDragGestureRecognizer
{
    if (_textSelectionDragGesture)
        return _textSelectionDragGesture.get();
    if (_dragGestureHasSentMouseDown)
        return _dragPressGestureRecognizer.get();
    return nil;
}

- (void)setTextSelectionDragGesture:(NSGestureRecognizer *)gesture completionHandler:(void (^)(NSDraggingSession *))completionHandler
{
    if (_textSelectionDragGesture) {
        if (RetainPtr webView = _view.get()) {
            WK_APPKIT_GESTURE_CONTROLLER_RELEASE_LOG_ERROR([webView _protectedPage]->logIdentifier(),
                "Replacing prior text-selection drag gesture %@ (completion handler set: %d); prior drag never reached setGestureDraggingSession:",
                gestureLogDescription(_textSelectionDragGesture), !!_textSelectionDragCompletionHandler);
        }
        ASSERT_NOT_REACHED();
    }

    _textSelectionDragGesture = gesture;
    _textSelectionDragCompletionHandler = makeBlockPtr(completionHandler);
}

- (void)didReceiveDragStart
{
    _dragGestureDidReceiveDragStart = true;
}

- (void)setGestureDraggingSession:(NSDraggingSession *)session
{
    _gestureDraggingSession = session;
    if (!_gestureDraggingSession)
        return;

    [self _cancelPointerTrackingIfNeeded];

    if (RetainPtr webView = _view.get())
        WK_APPKIT_GESTURE_CONTROLLER_RELEASE_LOG([webView _protectedPage]->logIdentifier(), "Drag session began");

    if (auto handler = std::exchange(_textSelectionDragCompletionHandler, nullptr))
        handler(_gestureDraggingSession);
}

- (void)clearGestureDragState
{
    _gestureDraggingSession = nil;
    _textSelectionDragGesture = nil;
    _textSelectionDragCompletionHandler = nullptr;
    _dragGestureHasSentMouseDown = false;
    _dragGestureDidReceiveDragStart = false;
}

- (void)cancelClickHighlight
{
    [protect(_clickHighlightController) cancel];
}

- (void)reset
{
    [self clearGestureDragState];
    [self _handleTapCancelled];
    [self _cancelPointerTrackingIfNeeded];
    _activeMouseTrackingGestureRecognizer = nil;
    _mouseTrackingHasSentMouseDown = false;
    _mouseTrackingIsSuppressedForTransformGesture = false;
    _contentDeclinedTransformGesture = false;
    _lastTransformGestureDriveTime = MonotonicTime();
#if ENABLE(MOMENTUM_EVENT_DISPATCHER)
    _momentumEventGenerator = nullptr;
#endif
    _mouseTrackingSendsMouseMoves = false;
    _mayHaveHoverActivatedByClick = false;
    _isMomentumActive = false;
    [self _resetCaughtDeceleratingScroll];
    [self resetDOMDoubleClickGestureRecognizer];
    _fastScrollTracker->reset();
    _directionalScrollLockTracker->reset();
    _isSuppressingSingleClickGestureForTextSelection = false;
    _latestTapID.reset();
    _layerTreeTransactionIdAtLastInteractionStart.reset();
    _lastCompletedImageAnalysis.reset();
    _positionInformationManager->reset();
}

#pragma mark - NSGestureRecognizerDelegate

static inline bool isBuiltInScrollViewMagnificationGestureRecognizer(NSGestureRecognizer *gesture)
{
    return [gesture isKindOfClass:NSMagnificationGestureRecognizer.class] && gesture._isScrollGestureRecognizer;
}

static inline bool isSamePair(NSGestureRecognizer *a, NSGestureRecognizer *b, NSGestureRecognizer *x, NSGestureRecognizer *y)
{
    return (a == x && b == y) || (b == x && a == y);
}

static NSPoint startLocationInView(NSPanGestureRecognizer *gesture, NSView *view)
{
    if ([gesture respondsToSelector:@selector(_startLocationInView:)])
        return [gesture _startLocationInView:view];

    return [gesture locationInView:view];
}

- (BOOL)_shouldRecognizeSimultaneouslyWithMouseTrackingGesture:(NSGestureRecognizer *)gesture
{
    RetainPtr webView = _view.get();
    if (!webView)
        return NO;

    if ([self _isMouseTrackingGestureRecognizer:gesture] || [self _isOurManipulationGestureRecognizer:gesture])
        return YES;

    if (gesture == _doubleClickGestureRecognizer || gesture == _singleClickGestureRecognizer || gesture == _dragPressGestureRecognizer)
        return YES;

    if ([gesture.name isEqualToString:@"NSThemeFrame.panTouchGestureRecognizer"])
        return YES;

    for (NSGestureRecognizer *gestureForFailureRequirements in [[webView textSelectionManager] gesturesForFailureRequirements]) {
        if (gesture == gestureForFailureRequirements)
            return YES;
    }

    // An enclosing scroll view pan can report that it "began" even while being deferred,
    // so let mouse tracking recognize simultaneously until we have a deferral decision.
    if ([self _isEnclosingScrollViewPanHeldByDeferral:gesture])
        return YES;

    return NO;
}

- (BOOL)_isEnclosingScrollViewPanHeldByDeferral:(NSGestureRecognizer *)gesture
{
    auto deferralState = [_enclosingScrollViewPanDeferringGestureRecognizer state];
    return (deferralState == NSGestureRecognizerStatePossible || deferralState == NSGestureRecognizerStateEnded)
        && [self deferringGestureRecognizer:_enclosingScrollViewPanDeferringGestureRecognizer shouldDeferOtherGestureRecognizer:gesture];
}

- (BOOL)gestureRecognizer:(NSGestureRecognizer *)gestureRecognizer shouldRecognizeSimultaneouslyWithGestureRecognizer:(NSGestureRecognizer *)otherGestureRecognizer
{
    RetainPtr webView = _view.get();
    if (!webView)
        return NO;

    WK_APPKIT_GESTURE_CONTROLLER_RELEASE_LOG_DEBUG([webView _protectedPage]->logIdentifier(), "Gesture: %@, Other gesture: %@", gestureLogDescription(gestureRecognizer), gestureLogDescription(otherGestureRecognizer));

    if (isSamePair(gestureRecognizer, otherGestureRecognizer, _singleClickGestureRecognizer.get(), _panGestureRecognizer.get()))
        return YES;

    if (isSamePair(gestureRecognizer, otherGestureRecognizer, _magnificationGestureRecognizer.get(), _panGestureRecognizer.get()))
        return YES;

#if ENABLE(MAC_GESTURE_EVENTS)
    if (isSamePair(gestureRecognizer, otherGestureRecognizer, _rotationGestureRecognizer.get(), _panGestureRecognizer.get()))
        return YES;

    if (isSamePair(gestureRecognizer, otherGestureRecognizer, _magnificationGestureRecognizer.get(), _rotationGestureRecognizer.get()))
        return YES;
#endif

    if ([gestureRecognizer isKindOfClass:WKDeferringGestureRecognizer.class] || [otherGestureRecognizer isKindOfClass:WKDeferringGestureRecognizer.class])
        return YES;

    // Live Text (see the Image Analysis design note): the preflight is a passive observer, so it
    // recognizes simultaneously with everything -- it must never block, or be blocked by, the
    // interaction it measures.
    if (gestureRecognizer == _imageAnalysisGestureRecognizer || otherGestureRecognizer == _imageAnalysisGestureRecognizer)
        return YES;

    if (gestureRecognizer == _pointerTrackingGestureRecognizer || otherGestureRecognizer == _pointerTrackingGestureRecognizer)
        return YES;

    if (gestureRecognizer == _domDoubleClickGestureRecognizer || otherGestureRecognizer == _domDoubleClickGestureRecognizer)
        return YES;

    if ([self _isMouseTrackingGestureRecognizer:gestureRecognizer] && [self _shouldRecognizeSimultaneouslyWithMouseTrackingGesture:otherGestureRecognizer])
        return YES;

    if ([self _isMouseTrackingGestureRecognizer:otherGestureRecognizer] && [self _shouldRecognizeSimultaneouslyWithMouseTrackingGesture:gestureRecognizer])
        return YES;

    if (isSamePair(gestureRecognizer, otherGestureRecognizer, _dragPressGestureRecognizer.get(), _singleClickGestureRecognizer.get()))
        return YES;

    if (gestureRecognizer == _singleClickGestureRecognizer
        && isBuiltInScrollViewPanGestureRecognizer(otherGestureRecognizer)
        && [otherGestureRecognizer.view isKindOfClass:NSScrollView.class]
        && !isCatchingDeceleratingScroll(otherGestureRecognizer))
        return YES;

    // Allow the single click GR to be simultaneously recognized with any of those from the text
    // selection manager.
    for (NSGestureRecognizer *gestureForFailureRequirements in [[webView textSelectionManager] gesturesForFailureRequirements]) {
        if (isSamePair(gestureRecognizer, otherGestureRecognizer, _singleClickGestureRecognizer.get(), gestureForFailureRequirements))
            return YES;
    }

    return NO;
}

- (BOOL)gestureRecognizer:(NSGestureRecognizer *)gestureRecognizer shouldBeRequiredToFailByGestureRecognizer:(NSGestureRecognizer *)otherGestureRecognizer
{
    RetainPtr webView = _view.get();
    if (!webView)
        return NO;

    WK_APPKIT_GESTURE_CONTROLLER_RELEASE_LOG_DEBUG([webView _protectedPage]->logIdentifier(), "Gesture: %@, Other gesture: %@", gestureLogDescription(gestureRecognizer), gestureLogDescription(otherGestureRecognizer));

    if ([gestureRecognizer isKindOfClass:WKDeferringGestureRecognizer.class])
        return [(WKDeferringGestureRecognizer *)gestureRecognizer shouldDeferGestureRecognizer:otherGestureRecognizer];

    // Fail any gestures from the text selection manager if the secondary click GR handles them.
    for (NSGestureRecognizer *gestureForFailureRequirements in [[webView textSelectionManager] gesturesForFailureRequirements]) {
        if (gestureRecognizer == _secondaryClickGestureRecognizer && otherGestureRecognizer == gestureForFailureRequirements)
            return YES;
    }

    return NO;
}

- (BOOL)gestureRecognizer:(NSGestureRecognizer *)gestureRecognizer shouldRequireFailureOfGestureRecognizer:(NSGestureRecognizer *)otherGestureRecognizer
{
    RetainPtr webView = _view.get();
    if (!webView)
        return NO;

    WK_APPKIT_GESTURE_CONTROLLER_RELEASE_LOG_DEBUG([webView _protectedPage]->logIdentifier(), "Gesture: %@, Other gesture: %@", gestureLogDescription(gestureRecognizer), gestureLogDescription(otherGestureRecognizer));

    if (gestureRecognizer == _singleClickGestureRecognizer && otherGestureRecognizer == _doubleClickGestureRecognizer)
        return YES;

    if ([self _isMouseTrackingGestureRecognizer:gestureRecognizer] && otherGestureRecognizer == _panGestureRecognizer) {
        bool panCanScroll = [self panGestureRecognizerCanScroll];
        WK_APPKIT_GESTURE_CONTROLLER_RELEASE_LOG_DEBUG([webView _protectedPage]->logIdentifier(), "Mouse tracking requires pan to fail: %d", panCanScroll);
        return panCanScroll;
    }

    return NO;
}

- (BOOL)gestureRecognizerShouldBegin:(NSGestureRecognizer *)gestureRecognizer
{
    RetainPtr webView = _view.get();
    if (!webView)
        return NO;

    if (gestureRecognizer == _pointerTrackingGestureRecognizer)
        return [self _pointerTrackingShouldBeginAtLocation:[gestureRecognizer locationInView:webView] modifierFlags:[gestureRecognizer modifierFlags]];

    WK_APPKIT_GESTURE_CONTROLLER_RELEASE_LOG_DEBUG([webView _protectedPage]->logIdentifier(), "Gesture: %@", gestureLogDescription(gestureRecognizer));

    NSPoint locationInViewCoordinates = gestureRecognizer == _panGestureRecognizer
        ? startLocationInView(_panGestureRecognizer, webView)
        : [gestureRecognizer locationInView:webView];

    if ([gestureRecognizer isKindOfClass:WKDeferringGestureRecognizer.class])
        return YES;

    // While catching a decelerating scroll, only select gestures are allowed to begin:
    // - single click, so it can reset the interruption state
    // - mouse tracking or pan, so they can continue with successive scrolls (scrollbar drag for the former)
    // - magnification or rotation, so they can continue with simultaneous manipulation gestures
    if (_caughtDeceleratingScroll) {
        if (gestureRecognizer == _singleClickGestureRecognizer)
            return YES;
        if ([self _isMouseTrackingGestureRecognizer:gestureRecognizer] && [self _isPointInScrollbar:locationInViewCoordinates])
            return YES;
        if (![self _isOurManipulationGestureRecognizer:gestureRecognizer])
            return NO;
    }

    // An event over a scrollbar is a scrollbar interaction; only a mouse-tracking gesture (which drives
    // `Scrollbar::mouseDown` -> thumb drag) should handle it. The AppKit text-selection/context-menu gestures
    // are handled separately in the deferral delegate.
    if ([self _isPointInScrollbar:locationInViewCoordinates] && ![self _isMouseTrackingGestureRecognizer:gestureRecognizer]) {
        WK_APPKIT_GESTURE_CONTROLLER_RELEASE_LOG_DEBUG([webView _protectedPage]->logIdentifier(), "Denying gesture over scrollbar: %@", gestureLogDescription(gestureRecognizer));
        return NO;
    }

    if (gestureRecognizer == _doubleClickGestureRecognizer)
        return protect([webView _impl])->allowsMagnification();

    // Live Text (see the Image Analysis design note): the preflight is a passive observer and is only
    // enabled when Live Text is available, so it's always allowed to begin to measure the press.
    if (gestureRecognizer == _imageAnalysisGestureRecognizer)
        return YES;

    if (gestureRecognizer == _domDoubleClickGestureRecognizer)
        return YES;

    if (gestureRecognizer == _secondaryClickGestureRecognizer)
        return [self _secondaryClickShouldBeginAtLocation:locationInViewCoordinates];

    if (gestureRecognizer == _dragPressGestureRecognizer)
        return [self _dragPressShouldBeginAtLocation:locationInViewCoordinates];

    if (gestureRecognizer == _panGestureRecognizer)
        return [self _panShouldBeginAtLocation:locationInViewCoordinates];

    if (gestureRecognizer == _singleClickGestureRecognizer)
        return !protect([webView _impl])->isTextSelectedAtPoint(locationInViewCoordinates);

    if (RetainPtr mouseTrackingGesture = dynamic_objc_cast<WKMouseTrackingGestureRecognizer>(gestureRecognizer)) {
        if (![self mouseTrackingGestureRecognizerCanTrack:mouseTrackingGesture]) {
            WK_APPKIT_GESTURE_CONTROLLER_RELEASE_LOG_DEBUG([webView _protectedPage]->logIdentifier(), "Denying mouse tracking gesture: %@", gestureLogDescription(gestureRecognizer));
            return NO;
        }
        return !protect([webView _impl])->isTextSelectedAtPoint(locationInViewCoordinates);
    }

    return YES;
}

- (BOOL)_isOurManipulationGestureRecognizer:(NSGestureRecognizer *)gesture
{
    bool isOurManipulationGestureRecognizer = gesture == _panGestureRecognizer || gesture == _magnificationGestureRecognizer;
#if ENABLE(MAC_GESTURE_EVENTS)
    isOurManipulationGestureRecognizer = isOurManipulationGestureRecognizer || gesture == _rotationGestureRecognizer;
#endif
    return isOurManipulationGestureRecognizer;
}

- (BOOL)_isSomeManipulationGestureRecognizer:(NSGestureRecognizer *)gesture
{
    return [self _isOurManipulationGestureRecognizer:gesture]
        || isBuiltInScrollViewPanGestureRecognizer(gesture)
        || isBuiltInScrollViewMagnificationGestureRecognizer(gesture);
}

- (BOOL)_gestureRecognizer:(NSGestureRecognizer *)preventingGestureRecognizer canPreventGestureRecognizer:(NSGestureRecognizer *)preventedGestureRecognizer
{
    RetainPtr webView = _view.get();
    if (!webView)
        return NO;

    WK_APPKIT_GESTURE_CONTROLLER_RELEASE_LOG_DEBUG([webView _protectedPage]->logIdentifier(), "Preventing gesture: %@, Prevented gesture: %@", gestureLogDescription(preventingGestureRecognizer), gestureLogDescription(preventedGestureRecognizer));

    // None of our gesture recognizers may prevent an enclosing scroll view's pan (or any other
    // scroll/zoom) gesture, so that a scroll can always be handed off to the enclosing scroll view
    // e.g. a scroll over a draggable <img> in a non-scrollable web view.
    if ([self _isSomeManipulationGestureRecognizer:preventedGestureRecognizer])
        return NO;

    // Live Text (see the Image Analysis design note): the preflight is a passive observer, so it prevents
    // nothing.
    if (preventingGestureRecognizer == _imageAnalysisGestureRecognizer)
        return NO;

    if (preventingGestureRecognizer == _pointerTrackingGestureRecognizer || preventedGestureRecognizer == _pointerTrackingGestureRecognizer)
        return NO;

    if (preventingGestureRecognizer == _domDoubleClickGestureRecognizer || preventedGestureRecognizer == _domDoubleClickGestureRecognizer)
        return NO;

    // Live Text: when the fallback deferral recognizes to block drag / context menu (text found), it must
    // only affect the drag-press and secondary-click recognizers it defers -- never the text-selection
    // gestures, which Live Text needs to proceed. (Its hold over drag-press / secondary-click is enforced
    // by the deferral failure-requirement, not by this prevention hook.)
    if (preventingGestureRecognizer == _imageAnalysisDragAndContextMenuDeferringGestureRecognizer)
        return preventedGestureRecognizer == _dragPressGestureRecognizer || preventedGestureRecognizer == _secondaryClickGestureRecognizer;

    bool isOurClickGesture = preventingGestureRecognizer == _singleClickGestureRecognizer
        || preventingGestureRecognizer == _secondaryClickGestureRecognizer
        || [self _isMouseTrackingGestureRecognizer:preventingGestureRecognizer]
        || preventingGestureRecognizer == _dragPressGestureRecognizer;

    if (!isOurClickGesture)
        return YES;

    // Don't let other click gestures prevent the secondary click GR; it must be allowed to fire its
    // press timer (0.72s) without being short-circuited by gestures that recognize earlier
    // (e.g. single click and mouse-tracking, which both transition to Began at mouse-down).
    if (preventedGestureRecognizer == _secondaryClickGestureRecognizer)
        return NO;

    // Don't let our click gestures prevent text selection manager gestures;
    // they should be allowed to recognize simultaneously (per shouldRecognizeSimultaneouslyWithGestureRecognizer:).
    for (NSGestureRecognizer *textSelectionGesture in [[webView textSelectionManager] gesturesForFailureRequirements]) {
        if (preventedGestureRecognizer == textSelectionGesture)
            return NO;
    }

    return YES;
}

@end

#undef WK_APPKIT_GESTURE_CONTROLLER_RELEASE_LOG_ERROR
#undef WK_APPKIT_GESTURE_CONTROLLER_RELEASE_LOG_DEBUG
#undef WK_APPKIT_GESTURE_CONTROLLER_RELEASE_LOG

#endif // HAVE(APPKIT_GESTURES_SUPPORT)
