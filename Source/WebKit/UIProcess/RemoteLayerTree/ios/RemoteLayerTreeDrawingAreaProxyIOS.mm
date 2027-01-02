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

#import "config.h"
#import "RemoteLayerTreeDrawingAreaProxyIOS.h"

#if PLATFORM(IOS_FAMILY)

#import "CAFrameRateRangeUtilities.h"
#import "PageClient.h"
#import "RemoteLayerTreeCommitBundle.h"
#import "RemoteScrollingCoordinatorProxyIOS.h"
#import "WKWebViewIOS.h"
#import "WebFindOptions.h"
#import "WebPageProxy.h"
#import "WebPreferences.h"
#import "WebProcessProxy.h"
#import <QuartzCore/CADisplayLink.h>
#import <UIKit/UIAccessibility.h>
#import <UIKit/UIScreen.h>
#import <WebCore/DisplayUpdate.h>
#import <WebCore/LocalFrameView.h>
#import <WebCore/ScrollView.h>
#import <pal/spi/cocoa/QuartzCoreSPI.h>
#import <wtf/MonotonicTime.h>
#import <wtf/TZoneMallocInlines.h>

constexpr WebCore::FramesPerSecond DisplayLinkFramesPerSecond = 60;

namespace WebKit {

struct ForcedDisplayRefreshState {
    RetainPtr<NSTimer> timer;
    Seconds interval;
    MonotonicTime deadline;
};

} // namespace WebKit

@interface WKDisplayLinkHandler : NSObject {
    WeakPtr<WebKit::RemoteLayerTreeDrawingAreaProxy> _drawingAreaProxy;
    RetainPtr<CADisplayLink> _displayLink;
    __weak UIScreen *_screenForDisplayLink;
    WebCore::FramesPerSecond _preferredFramesPerSecond;
    BOOL _wantsHighFrameRate;
    WebCore::DisplayUpdate _currentUpdate;
    WebKit::ForcedDisplayRefreshState _forcedRefreshStateWhileDisplayIsNotUpdating;
    MonotonicTime _lastDisplayLinkFireTime;
#if ENABLE(TIMER_DRIVEN_DISPLAY_REFRESH_FOR_TESTING)
    RetainPtr<NSTimer> _updateTimer;
    std::optional<WebCore::FramesPerSecond> _overrideFrameRate;
#endif
}

- (id)initWithDrawingAreaProxy:(WebKit::RemoteLayerTreeDrawingAreaProxy*)drawingAreaProxy;
- (void)windowScreenDidChange;
- (void)displayLinkFired:(CADisplayLink *)sender;
- (void)invalidate;
- (void)schedule;
- (WebCore::FramesPerSecond)nominalFramesPerSecond;
- (void)startForcedDisplayRefreshWindowWithInterval:(Seconds)interval duration:(Seconds)duration;
- (void)_stopForcedDisplayRefresh;
- (void)_forcedRefreshTimerFired;

@property (nonatomic, readonly) BOOL _needsForcedDisplayRefresh;

// The methods setPreferredFramesPerSecond and setWantsHighFrameRate provide the data that
// will let WKDisplayLinkHandler compute the effective frames per second for its managed
// CADisplayLink. The value provided by setPreferredFramesPerSecond identify the frames
// per second wanted by default and dictated by the Web process according to, for instance,
// low-power mode and the "Prefer Page Rendering Updates near 60fps" setting. That value can
// be overridden temporarily by setWantsHighFrameRate to opt into the maximum frames per second
// supported by the display link for things like high-performance animations.
- (void)setPreferredFramesPerSecond:(WebCore::FramesPerSecond)preferredFramesPerSecond;
- (BOOL)wantsHighFrameRate;
- (void)setWantsHighFrameRate:(BOOL)wantsHighFrameRate;
- (BOOL)isDisplayRefreshRelevantForPreferredUpdateFrequency;

@end

static void* displayRefreshRateObservationContext = &displayRefreshRateObservationContext;

@implementation WKDisplayLinkHandler

- (id)initWithDrawingAreaProxy:(WebKit::RemoteLayerTreeDrawingAreaProxy*)drawingAreaProxy
{
    if (self = [super init]) {
        _drawingAreaProxy = drawingAreaProxy;
        _wantsHighFrameRate = NO;
        _preferredFramesPerSecond = DisplayLinkFramesPerSecond;
        _currentUpdate = { 0, _preferredFramesPerSecond };
        // Note that CADisplayLink retains its target (self), so a call to -invalidate is needed on teardown.
        bool createDisplayLink = true;
#if ENABLE(TIMER_DRIVEN_DISPLAY_REFRESH_FOR_TESTING)
        NSInteger overrideRefreshRateValue = [NSUserDefaults.standardUserDefaults integerForKey:@"MainScreenRefreshRate"];
        if (overrideRefreshRateValue) {
            _overrideFrameRate = overrideRefreshRateValue;
            createDisplayLink = false;
        }
#endif
        if (createDisplayLink)
            [self _createDisplayLink];
    }
    return self;
}

- (void)windowScreenDidChange
{
    if (!_displayLink)
        return;

    RetainPtr screen = [self _screenForDisplayLink];
    if (_screenForDisplayLink == screen.get())
        return;

ALLOW_DEPRECATED_DECLARATIONS_BEGIN
    if (!_screenForDisplayLink && screen == [UIScreen mainScreen])
        return;
ALLOW_DEPRECATED_DECLARATIONS_END

    BOOL wasPaused = [_displayLink isPaused];

    [self invalidate];

    [self _createDisplayLink];
    [_displayLink setPaused:wasPaused];
}

- (void)dealloc
{
    ASSERT(!_displayLink);
    [super dealloc];
}

- (void)displayLinkFired:(CADisplayLink *)sender
{
    RELEASE_ASSERT(isUIThread());

    _lastDisplayLinkFireTime = MonotonicTime::now();

    if (RefPtr drawingArea = _drawingAreaProxy) {
        drawingArea->setDisplayLinkTimestamp(_lastDisplayLinkFireTime - Seconds { CACurrentMediaTime() - sender.timestamp });
        drawingArea->didRefreshDisplay();
    }

    _currentUpdate = _currentUpdate.nextUpdate();
}

- (void)startForcedDisplayRefreshWindowWithInterval:(Seconds)interval duration:(Seconds)duration
{
    _forcedRefreshStateWhileDisplayIsNotUpdating.deadline = MonotonicTime::now() + duration;

    if (_forcedRefreshStateWhileDisplayIsNotUpdating.interval == interval)
        return;

    [_forcedRefreshStateWhileDisplayIsNotUpdating.timer invalidate];
    _forcedRefreshStateWhileDisplayIsNotUpdating.timer = [NSTimer scheduledTimerWithTimeInterval:interval.seconds() target:self selector:@selector(_forcedRefreshTimerFired) userInfo:nil repeats:YES];
    _forcedRefreshStateWhileDisplayIsNotUpdating.interval = interval;
}

- (void)_stopForcedDisplayRefresh
{
    [_forcedRefreshStateWhileDisplayIsNotUpdating.timer invalidate];
    _forcedRefreshStateWhileDisplayIsNotUpdating = { };
}

- (void)_forcedRefreshTimerFired
{
    RELEASE_ASSERT(isUIThread());

    if (MonotonicTime::now() >= _forcedRefreshStateWhileDisplayIsNotUpdating.deadline) {
        [self _stopForcedDisplayRefresh];
        return;
    }

    if (![self _needsForcedDisplayRefresh])
        return;

    if (RefPtr drawingArea = _drawingAreaProxy) {
        drawingArea->setDisplayLinkTimestamp(std::nullopt);
        drawingArea->didRefreshDisplay();
    }
    _currentUpdate = _currentUpdate.nextUpdate();
}

- (BOOL)_needsForcedDisplayRefresh
{
    if (_displayLink && [_displayLink isPaused])
        return NO;

    if (!_lastDisplayLinkFireTime)
        return YES;

    auto expectedInterval = _preferredFramesPerSecond ? Seconds { 1.0 / _preferredFramesPerSecond } : _forcedRefreshStateWhileDisplayIsNotUpdating.interval;
    return (MonotonicTime::now() - _lastDisplayLinkFireTime) >= std::max(_forcedRefreshStateWhileDisplayIsNotUpdating.interval, 2 * expectedInterval);
}

#if ENABLE(TIMER_DRIVEN_DISPLAY_REFRESH_FOR_TESTING)
- (void)timerFired
{
    RELEASE_ASSERT(isUIThread());
    _lastDisplayLinkFireTime = MonotonicTime::now();
    if (RefPtr drawingArea = _drawingAreaProxy) {
        drawingArea->setDisplayLinkTimestamp(std::nullopt);
        drawingArea->didRefreshDisplay();
    }
    _currentUpdate = _currentUpdate.nextUpdate();
}
#endif // ENABLE(TIMER_DRIVEN_DISPLAY_REFRESH_FOR_TESTING)

- (void)invalidate
{
    RetainPtr displayLink = _displayLink;
    [displayLink removeObserver:self forKeyPath:@"display.refreshRate" context:displayRefreshRateObservationContext];
    [displayLink invalidate];
    _displayLink = nullptr;

    // NSTimer retains its target, so this must be torn down here or the handler leaks.
    [self _stopForcedDisplayRefresh];

#if ENABLE(TIMER_DRIVEN_DISPLAY_REFRESH_FOR_TESTING)
    [_updateTimer invalidate];
    _updateTimer = nil;
#endif
}

- (void)schedule
{
    protect(_displayLink).get().paused = NO;
#if ENABLE(TIMER_DRIVEN_DISPLAY_REFRESH_FOR_TESTING)
    if (!_updateTimer && _overrideFrameRate.has_value())
        _updateTimer = [NSTimer scheduledTimerWithTimeInterval:1.0 / _overrideFrameRate.value() target:self selector:@selector(timerFired) userInfo:nil repeats:YES];
#endif
}

- (void)pause
{
    protect(_displayLink).get().paused = YES;
#if ENABLE(TIMER_DRIVEN_DISPLAY_REFRESH_FOR_TESTING)
    [_updateTimer invalidate];
    _updateTimer = nil;
#endif
}

- (void)observeValueForKeyPath:(NSString *)keyPath ofObject:(id)object change:(NSDictionary *)change context:(void *)context
{
    if (context != displayRefreshRateObservationContext)
        return;
    [self didChangeNominalFramesPerSecond];
}

- (WebCore::FramesPerSecond)nominalFramesPerSecond
{
    RefPtr page = _drawingAreaProxy ? protect(*_drawingAreaProxy)->page() : nullptr;
    if (page) {
        Ref preferences = page->preferences();
        if (preferences->webAnimationsCustomFrameRateEnabled() || !preferences->preferPageRenderingUpdatesNear60FPSEnabled()) {
            auto minimumRefreshInterval = protect(_displayLink).get().maximumRefreshRate;
            if (minimumRefreshInterval > 0)
                return std::round(1.0 / minimumRefreshInterval);
        }
    }

    return DisplayLinkFramesPerSecond;
}

- (void)didChangeNominalFramesPerSecond
{
    RefPtr page = _drawingAreaProxy ? protect(*_drawingAreaProxy)->page() : nullptr;
    if (!page)
        return;
    if (auto displayID = page->displayID())
        page->windowScreenDidChange(*displayID);
}

- (void)setPreferredFramesPerSecond:(WebCore::FramesPerSecond)preferredFramesPerSecond
{
    if (_preferredFramesPerSecond == preferredFramesPerSecond)
        return;

    _preferredFramesPerSecond = preferredFramesPerSecond;
    [self updateFrameRate];
}

- (void)setWantsHighFrameRate:(BOOL)wantsHighFrameRate
{
    if (_wantsHighFrameRate == wantsHighFrameRate)
        return;

    _wantsHighFrameRate = wantsHighFrameRate;
    [self updateFrameRate];
}

- (BOOL)wantsHighFrameRate
{
    return _wantsHighFrameRate;
}

- (void)updateFrameRate
{
    auto effectiveFramesPerSecond = _preferredFramesPerSecond;
    bool canHaveHighFrameRate = _preferredFramesPerSecond >= DisplayLinkFramesPerSecond;

    RetainPtr displayLink = _displayLink;
    if (canHaveHighFrameRate && _wantsHighFrameRate) {
#if HAVE(CORE_ANIMATION_FRAME_RATE_RANGE)
        auto frameRateRange = WebKit::highFrameRateRange();
        effectiveFramesPerSecond = frameRateRange.maximum;
        [displayLink setPreferredFrameRateRange:frameRateRange];

        RefPtr page = _drawingAreaProxy ? protect(*_drawingAreaProxy)->page() : nullptr;
        auto preferPageRenderingUpdatesNear60FPSEnabled = !page || protect(page->preferences())->preferPageRenderingUpdatesNear60FPSEnabled();
        auto highFrameRateReason = preferPageRenderingUpdatesNear60FPSEnabled ? WebKit::webAnimationHighFrameRateReason :
            WebKit::preferPageRenderingUpdatesNear60FPSDisabledHighFrameRateReason;
        [displayLink setHighFrameRateReason:highFrameRateReason];
#else
        effectiveFramesPerSecond = 1.0 / displayLink.get().maximumRefreshRate;
        displayLink.get().preferredFramesPerSecond = effectiveFramesPerSecond;
#endif
    } else
        displayLink.get().preferredFramesPerSecond = effectiveFramesPerSecond;

    if (_currentUpdate.updatesPerSecond != effectiveFramesPerSecond)
        _currentUpdate = { 0, effectiveFramesPerSecond };
}

- (BOOL)isDisplayRefreshRelevantForPreferredUpdateFrequency
{
    return _currentUpdate.relevantForUpdateFrequency(_preferredFramesPerSecond);
}

- (UIScreen *)_screenForDisplayLink
{
    RefPtr page = protect(_drawingAreaProxy)->page();
    if (!page)
        return nil;

    RefPtr pageClient = page->pageClient();
    if (!pageClient)
        return nil;

    return pageClient->screen();
}

- (void)_createDisplayLink
{
    ASSERT(!_displayLink);

    _screenForDisplayLink = [self _screenForDisplayLink];

ALLOW_DEPRECATED_DECLARATIONS_BEGIN
    // FIXME: UIScreen version deprecated rdar://177874054
    if (_screenForDisplayLink)
        _displayLink = [protect(_screenForDisplayLink) displayLinkWithTarget:self selector:@selector(displayLinkFired:)];
    else {
        // FIXME: CoreAnimation version deprecated rdar://164090713
        _displayLink = [CADisplayLink displayLinkWithTarget:self selector:@selector(displayLinkFired:)];
    }
ALLOW_DEPRECATED_DECLARATIONS_END

    [_displayLink addToRunLoop:[NSRunLoop mainRunLoop] forMode:NSRunLoopCommonModes];
    [_displayLink addObserver:self forKeyPath:@"display.refreshRate" options:NSKeyValueObservingOptionNew context:displayRefreshRateObservationContext];
    [_displayLink setPaused:YES];
}

@end

namespace WebKit {
using namespace IPC;
using namespace WebCore;

WTF_MAKE_TZONE_ALLOCATED_IMPL(RemoteLayerTreeDrawingAreaProxyIOS);

Ref<RemoteLayerTreeDrawingAreaProxyIOS> RemoteLayerTreeDrawingAreaProxyIOS::create(WebPageProxy& page, WebProcessProxy& webProcessProxy)
{
    return adoptRef(*new RemoteLayerTreeDrawingAreaProxyIOS(page, webProcessProxy));
}

RemoteLayerTreeDrawingAreaProxyIOS::RemoteLayerTreeDrawingAreaProxyIOS(WebPageProxy& pageProxy, WebProcessProxy& webProcessProxy)
    : RemoteLayerTreeDrawingAreaProxy(pageProxy, webProcessProxy, FindOverlayOwnerType::WebFoundTextRangeController)
    , m_findControllerFindOverlay { makeUniqueRef<RemoteLayerTreeFindOverlay>(*this, FindOverlayOwnerType::FindController) }
{
}

RemoteLayerTreeDrawingAreaProxyIOS::~RemoteLayerTreeDrawingAreaProxyIOS()
{
    [m_displayLinkHandler invalidate];
}

Ref<RemoteScrollingCoordinatorProxy> RemoteLayerTreeDrawingAreaProxyIOS::createScrollingCoordinatorProxy() const
{
    return adoptRef(*new RemoteScrollingCoordinatorProxyIOS(*protect(page())));
}

DelegatedScrollingMode RemoteLayerTreeDrawingAreaProxyIOS::delegatedScrollingMode() const
{
    return DelegatedScrollingMode::DelegatedToNativeScrollView;
}

WKDisplayLinkHandler *RemoteLayerTreeDrawingAreaProxyIOS::displayLinkHandler()
{
    if (!m_displayLinkHandler)
        lazyInitialize(m_displayLinkHandler, adoptNS([[WKDisplayLinkHandler alloc] initWithDrawingAreaProxy:this]));
    return m_displayLinkHandler.get();
}

void RemoteLayerTreeDrawingAreaProxyIOS::setPreferredFramesPerSecond(IPC::Connection& connection, FramesPerSecond preferredFramesPerSecond)
{
    if (!webProcessProxy().hasConnection(connection))
        return;

    [protect(displayLinkHandler()) setPreferredFramesPerSecond:preferredFramesPerSecond];
}

void RemoteLayerTreeDrawingAreaProxyIOS::didRefreshDisplay()
{
    if (RefPtr page = this->page())
        page->didRefreshDisplay();

    if (m_needsDisplayRefreshCallbacksForDrawing && [protect(displayLinkHandler()) isDisplayRefreshRelevantForPreferredUpdateFrequency])
        RemoteLayerTreeDrawingAreaProxy::didRefreshDisplay();

    if (m_needsDisplayRefreshCallbacksForMonotonicAnimations) {
        RefPtr page = this->page();
        if (!page)
            return;
        if (auto displayID = page->displayID()) {
            if (RefPtr scrollingCoordinatorProxy = page->scrollingCoordinatorProxy())
                scrollingCoordinatorProxy->displayDidRefresh(*displayID);
        }
    }
}

void RemoteLayerTreeDrawingAreaProxyIOS::scheduleDisplayRefreshCallbacks()
{
    m_needsDisplayRefreshCallbacksForDrawing = true;
    scheduleDisplayLinkAndSetFrameRate();
}

void RemoteLayerTreeDrawingAreaProxyIOS::pauseDisplayRefreshCallbacks()
{
    m_needsDisplayRefreshCallbacksForDrawing = false;
    pauseDisplayLinkIfNeeded();
}

void RemoteLayerTreeDrawingAreaProxyIOS::startForcedDisplayRefreshWindow(Seconds interval, Seconds duration)
{
    [protect(displayLinkHandler()) startForcedDisplayRefreshWindowWithInterval:interval duration:duration];
}

void RemoteLayerTreeDrawingAreaProxyIOS::updateDisplayRefreshCallbacksForMonotonicAnimations()
{
    bool needsDisplayRefreshCallbacks = false;
    bool monotonicAnimationsWantHighFrameRate = false;
    if (RefPtr page = this->page()) {
        if (RefPtr scrollingCoordinatorProxy = page->scrollingCoordinatorProxy()) {
            scrollingCoordinatorProxy->updateAnimatedContentVisibilityIfNeeded();
            needsDisplayRefreshCallbacks = scrollingCoordinatorProxy->hasVisibleMonotonicAnimations();
            monotonicAnimationsWantHighFrameRate = needsDisplayRefreshCallbacks && scrollingCoordinatorProxy->monotonicAnimationsWantHighFrameRate();
        }
    }

    bool needsDisplayRefreshCallbacksChanged = needsDisplayRefreshCallbacks != m_needsDisplayRefreshCallbacksForMonotonicAnimations;
    m_needsDisplayRefreshCallbacksForMonotonicAnimations = needsDisplayRefreshCallbacks;
    m_monotonicAnimationsWantHighFrameRate = monotonicAnimationsWantHighFrameRate;

    RetainPtr displayLinkHandler = this->displayLinkHandler();
    if (needsDisplayRefreshCallbacks) {
        if (needsDisplayRefreshCallbacksChanged || wantsHighFrameRate() != [displayLinkHandler wantsHighFrameRate])
            scheduleDisplayLinkAndSetFrameRate();
        return;
    }

    if (wantsHighFrameRate() != [displayLinkHandler wantsHighFrameRate])
        [displayLinkHandler setWantsHighFrameRate:wantsHighFrameRate()];
    if (needsDisplayRefreshCallbacksChanged)
        pauseDisplayLinkIfNeeded();
}

bool RemoteLayerTreeDrawingAreaProxyIOS::wantsHighFrameRate() const
{
    auto shouldUpdateMonotonicAnimationsAtHighFrameRate = [&] {
        return page() && protect(page()->preferences())->threadedTimeBasedAnimationsAtHighFrameRateEnabled();
    };

    auto shouldUpdatePageRenderingAtHighFrameRate = [&] {
        return page() && !protect(page()->preferences())->preferPageRenderingUpdatesNear60FPSEnabled();
    };

    ASSERT_IMPLIES(m_monotonicAnimationsWantHighFrameRate, m_needsDisplayRefreshCallbacksForMonotonicAnimations);
    return (m_monotonicAnimationsWantHighFrameRate && shouldUpdateMonotonicAnimationsAtHighFrameRate())
        || (m_needsDisplayRefreshCallbacksForDrawing && shouldUpdatePageRenderingAtHighFrameRate());
}

void RemoteLayerTreeDrawingAreaProxyIOS::scheduleDisplayLinkAndSetFrameRate()
{
    RetainPtr displayLinkHandler = this->displayLinkHandler();
    [displayLinkHandler setWantsHighFrameRate:wantsHighFrameRate()];
    [displayLinkHandler schedule];
}

bool RemoteLayerTreeDrawingAreaProxyIOS::displayLinkWantsHighFrameRateForTesting() const
{
    return m_displayLinkHandler && [m_displayLinkHandler wantsHighFrameRate];
}

void RemoteLayerTreeDrawingAreaProxyIOS::pauseDisplayLinkIfNeeded()
{
    if (!m_needsDisplayRefreshCallbacksForDrawing && !m_needsDisplayRefreshCallbacksForMonotonicAnimations)
        [protect(displayLinkHandler()) pause];
}

std::optional<WebCore::FramesPerSecond> RemoteLayerTreeDrawingAreaProxyIOS::displayNominalFramesPerSecond()
{
    return [protect(displayLinkHandler()) nominalFramesPerSecond];
}

void RemoteLayerTreeDrawingAreaProxyIOS::windowScreenDidChange(WebCore::PlatformDisplayID)
{
    [m_displayLinkHandler windowScreenDidChange];
}

UIView *RemoteLayerTreeDrawingAreaProxyIOS::viewWithLayerIDForTesting(WebCore::PlatformLayerIdentifier layerID) const
{
    if (RefPtr node = m_remoteLayerTreeHost->nodeForID(layerID))
        return protect(node->uiView()).autorelease();
    return nil;
}

void RemoteLayerTreeDrawingAreaProxyIOS::didAddLayerForFindOverlay(WebCore::PlatformLayerIdentifier layerID, CompletionHandler<void()>&& fadeInHandler)
{
    m_layerForFindOverlayID = layerID;
    m_layerForFindOverlayIsShown = true;
    if (!m_findOverlay->hasRootContentsLayerID()) {
        fadeInHandler();
        return;
    }
    m_findOverlay->show(WTF::move(fadeInHandler));
}

void RemoteLayerTreeDrawingAreaProxyIOS::layerForFindOverlayWillShow()
{
    m_layerForFindOverlayIsShown = true;
    if (m_findOverlay->hasRootContentsLayerID())
        m_findOverlay->show();
}

void RemoteLayerTreeDrawingAreaProxyIOS::layerForFindOverlayWillHide()
{
    m_layerForFindOverlayIsShown = false;
    m_findOverlay->hide();
}

void RemoteLayerTreeDrawingAreaProxyIOS::didRemoveLayerForFindOverlay()
{
    m_layerForFindOverlayID = std::nullopt;
    m_layerForFindOverlayIsShown = false;
    m_findOverlay->detach();
}

void RemoteLayerTreeDrawingAreaProxyIOS::visibleRectDidChange()
{
    forEachFindOverlay([](auto& findOverlay) {
        findOverlay.visibleRectDidChange();
    });
}

bool RemoteLayerTreeDrawingAreaProxyIOS::usesUIProcessFindOverlay() const
{
    return m_findControllerFindOverlay->hasRootContentsLayerID();
}

void RemoteLayerTreeDrawingAreaProxyIOS::showFindOverlay()
{
    m_findControllerFindOverlay->show();
}

void RemoteLayerTreeDrawingAreaProxyIOS::hideFindOverlay()
{
    m_findControllerFindOverlay->hide();
}

void RemoteLayerTreeDrawingAreaProxyIOS::clearFindOverlayMatchRectsInProcess(WebCore::ProcessIdentifier processIdentifier)
{
    m_findControllerFindOverlay->clearMatchRectsInProcess(processIdentifier);
}

void RemoteLayerTreeDrawingAreaProxyIOS::clearFindControllerTextIndicator()
{
    m_findControllerFindOverlay->clearTextIndicators();
}

void RemoteLayerTreeDrawingAreaProxyIOS::forEachFindOverlay(NOESCAPE const Function<void(RemoteLayerTreeFindOverlay&)>& function)
{
    RemoteLayerTreeDrawingAreaProxy::forEachFindOverlay(function);
    function(m_findControllerFindOverlay.get());
}

void RemoteLayerTreeDrawingAreaProxyIOS::didUpdateLayerTreeWithMainFrameData(const MainFrameData& mainFrameData)
{
    m_pageScaleFactorFromLastCommit = mainFrameData.pageScaleFactor;
    if (!mainFrameUsesUIProcessFindOverlay(mainFrameData)) {
        m_findControllerFindOverlay->reset();
        m_findOverlay->reset();
        return;
    }

    m_findControllerFindOverlay->setRootContentsLayerID(mainFrameData.findOverlayRootContentsLayerID.asOptional(), mainFrameData.documentOverlayRootLayerID.asOptional());
    bool hadRootContentsLayerID { m_findOverlay->hasRootContentsLayerID() };
    m_findOverlay->setRootContentsLayerID(mainFrameData.findOverlayRootContentsLayerID.asOptional(), mainFrameData.documentOverlayRootLayerID.asOptional());
    if (!hadRootContentsLayerID && m_layerForFindOverlayIsShown)
        m_findOverlay->show();
}

bool RemoteLayerTreeDrawingAreaProxyIOS::isChangingPageScale() const
{
    RefPtr page { this->page() };
    RetainPtr webView { page ? page->cocoaView() : nil };
    return [webView _isChangingPageScale];
}

RetainPtr<UIView> RemoteLayerTreeDrawingAreaProxyIOS::ensureFindOverlayContainerView(FindOverlayOwnerType ownerType)
{
    RetainPtr<UIView>& containerView { ownerType == FindOverlayOwnerType::FindController ? m_findControllerFindOverlayContainerView : m_findOverlayContainerView };
    if (!containerView) {
        containerView = adoptNS([[UIView alloc] init]);
        [containerView setUserInteractionEnabled:NO];
        [containerView setAccessibilityElementsHidden:YES];
    }
    return containerView;
}

bool RemoteLayerTreeDrawingAreaProxyIOS::attachFindOverlayContainerLayer(FindOverlayOwnerType ownerType, CALayer *containerLayer, CALayer *rootContentsLayer, CALayer *documentOverlayRootLayer)
{
    RetainPtr containerView { ensureFindOverlayContainerView(ownerType) };
    bool isAttached { ownerType == FindOverlayOwnerType::FindController
        ? attachFindOverlayContainerViewToRootContentsView(containerView, rootContentsLayer, documentOverlayRootLayer)
        : attachFindOverlayContainerViewToLayerForFindOverlay(containerView) };
    if (!isAttached)
        return false;

    RetainPtr findIndicatorView { ownerType == FindOverlayOwnerType::FindController ? m_findControllerFindIndicatorView.get() : nil };
    // The remote layer tree sets layer bounds directly, so the container view's frame does not follow its superview by itself.
    [UIView performWithoutAnimation:^{
        CGRect bounds { [[containerView superview] bounds] };
        if (!CGRectEqualToRect([containerView frame], bounds))
            [containerView setFrame:bounds];
        RetainPtr containerViewLayer { [containerView layer] };
        if ([containerLayer superlayer] != containerViewLayer)
            [containerViewLayer addSublayer:containerLayer];
        CGRect containerFrame { [containerView bounds] };
        if (!CGRectEqualToRect([containerLayer frame], containerFrame))
            [containerLayer setFrame:containerFrame];
        if (findIndicatorView && !CGRectEqualToRect([findIndicatorView frame], bounds))
            [findIndicatorView setFrame:bounds];
    }];
    return true;
}

// The container view is a subview of the find overlay layer's view so that the main frame's document overlays keep their order.
bool RemoteLayerTreeDrawingAreaProxyIOS::attachFindOverlayContainerViewToLayerForFindOverlay(UIView *containerView)
{
    RefPtr node { m_remoteLayerTreeHost->nodeForID(m_layerForFindOverlayID.asOptional()) };
    RetainPtr layerForFindOverlayView { node ? node->uiView() : nil };
    RefPtr rootNode { m_remoteLayerTreeHost->rootNode() };
    if (!layerForFindOverlayView || !rootNode || ![layerForFindOverlayView isDescendantOfView:rootNode->uiView()])
        return false;

    if ([[layerForFindOverlayView subviews] lastObject] != containerView)
        [layerForFindOverlayView addSubview:containerView];
    return true;
}

// The container view is below the main frame's document overlays so that those overlays are not dimmed. -_web_setSubviews: puts
// the views of committed layers before every other subview, so the container view moves back at each update.
bool RemoteLayerTreeDrawingAreaProxyIOS::attachFindOverlayContainerViewToRootContentsView(UIView *containerView, CALayer *rootContentsLayer, CALayer *documentOverlayRootLayer)
{
    RefPtr rootContentsNode { RemoteLayerTreeNode::forCALayer(rootContentsLayer) };
    RetainPtr rootContentsView { rootContentsNode ? rootContentsNode->uiView() : nil };
    if (!rootContentsView)
        return false;

    // The find indicator draws above the main frame's document overlays and does not fade with the find overlay.
    if (!m_findControllerFindIndicatorView) {
        m_findControllerFindIndicatorView = adoptNS([[UIView alloc] init]);
        [m_findControllerFindIndicatorView setUserInteractionEnabled:NO];
        [m_findControllerFindIndicatorView setAccessibilityElementsHidden:YES];
    }
    if ([[rootContentsView subviews] lastObject] != m_findControllerFindIndicatorView)
        [rootContentsView addSubview:m_findControllerFindIndicatorView];

    RefPtr documentOverlayRootNode { RemoteLayerTreeNode::forCALayer(documentOverlayRootLayer) };
    RetainPtr documentOverlayRootView { documentOverlayRootNode ? documentOverlayRootNode->uiView() : nil };
    RetainPtr viewAboveContainerView { [documentOverlayRootView superview] == rootContentsView ? documentOverlayRootView : m_findControllerFindIndicatorView };
    RetainPtr subviews { [rootContentsView subviews] };
    NSUInteger index { [subviews indexOfObject:viewAboveContainerView] };
    if (!index || [subviews objectAtIndex:index - 1] != containerView)
        [rootContentsView insertSubview:containerView belowSubview:viewAboveContainerView];
    return true;
}

void RemoteLayerTreeDrawingAreaProxyIOS::detachFindOverlayContainerLayer(FindOverlayOwnerType ownerType, CALayer *containerLayer)
{
    RemoteLayerTreeDrawingAreaProxy::detachFindOverlayContainerLayer(ownerType, containerLayer);
    [ownerType == FindOverlayOwnerType::FindController ? m_findControllerFindOverlayContainerView : m_findOverlayContainerView removeFromSuperview];
    if (ownerType == FindOverlayOwnerType::FindController)
        [m_findControllerFindIndicatorView removeFromSuperview];
}

RetainPtr<CALayer> RemoteLayerTreeDrawingAreaProxyIOS::findOverlayTextIndicatorSuperlayer(FindOverlayOwnerType ownerType, CALayer *containerLayer)
{
    if (ownerType == FindOverlayOwnerType::FindController && [m_findControllerFindIndicatorView superview])
        return [m_findControllerFindIndicatorView layer];
    return containerLayer;
}

std::optional<WebCore::FloatRect> RemoteLayerTreeDrawingAreaProxyIOS::findOverlayVisibleRect(CALayer *containerLayer) const
{
    RefPtr page { this->page() };
    RetainPtr rootLayer { m_remoteLayerTreeHost->rootLayer() };
    if (!page || !rootLayer)
        return std::nullopt;
    return WebCore::FloatRect { [containerLayer convertRect:page->exposedContentRect() fromLayer:rootLayer] };
}

void RemoteLayerTreeDrawingAreaProxyIOS::didCommitLayerTree(IPC::Connection&, const RemoteLayerTreeTransaction&, const RemoteScrollingCoordinatorTransaction&, const std::optional<MainFrameData>& mainFrameData, const TransactionID&)
{
#if ENABLE(THREADED_ANIMATIONS)
    if (RefPtr page = this->page()) {
        if (RefPtr scrollingCoordinatorProxy = page->scrollingCoordinatorProxy())
            scrollingCoordinatorProxy->setAnimatedContentVisibilityNeedsUpdate();
    }
    updateDisplayRefreshCallbacksForMonotonicAnimations();
#endif

    if (!mainFrameData)
        return;

    RefPtr page = this->page();
    if (!page)
        return;

    RefPtr scrollingCoordinatorProxy = page->scrollingCoordinatorProxy();
    if (!scrollingCoordinatorProxy)
        return;

    page->setScrollPerformanceDataCollectionEnabled(scrollingCoordinatorProxy->scrollingPerformanceTestingEnabled());
}

} // namespace WebKit

#endif // PLATFORM(IOS_FAMILY)
