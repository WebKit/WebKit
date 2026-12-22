/*
 * Copyright (C) 2014-2025 Apple Inc. All rights reserved.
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
#import "WKWebViewIOS.h"

#if PLATFORM(IOS_FAMILY)

#import "APIFindClient.h"
#import "ContentInversion.h"
#import "DataDetectionResult.h"
#import "FrontBoardServicesSPI.h"
#import "ImageOptions.h"
#import "LayerProperties.h"
#import "NativeWebWheelEvent.h"
#import "NavigationState.h"
#import "PDFDisplayMode.h"
#import "PointerTouchCompatibilitySimulator.h"
#import "RemoteLayerTreeCommitBundle.h"
#import "RemoteLayerTreeDrawingAreaProxy.h"
#import "RemoteLayerTreeDrawingAreaProxyIOS.h"
#import "RemoteLayerTreeScrollingPerformanceData.h"
#import "RemoteLayerTreeViews.h"
#import "RemoteScrollingCoordinatorProxyIOS.h"
#import "ScrollingTreeScrollingNodeDelegateIOS.h"
#import "TapHandlingResult.h"
#import "TransactionID.h"
#import "UIKitUtilities.h"
#import "VideoPresentationManagerProxy.h"
#import "ViewGestureController.h"
#import "VisibleContentRectUpdateInfo.h"
#import "WKAPICast.h"
#import "WKBackForwardListItemInternal.h"
#import "WKColorExtensionView.h"
#import "WKContentViewInteraction.h"
#import "WKDataDetectorTypesInternal.h"
#import "WKErrorInternal.h"
#import "WKFormInputSession.h"
#import "WKPasswordView.h"
#import "WKProcessPoolPrivate.h"
#import "WKScrollView.h"
#import "WKUIDelegatePrivate.h"
#import "WKWebViewConfigurationInternal.h"
#import "WKWebViewContentProvider.h"
#import "WKWebViewContentProviderRegistry.h"
#import "WKWebViewPrivate.h"
#import "WKWebViewPrivateForTestingIOS.h"
#import "WebBackForwardList.h"
#import "WebIOSEventFactory.h"
#import "WebPage.h"
#import "WebPageProxy.h"
#import "WebPreferences.h"
#import "WebProcessPool.h"
#import "_WKActivatedElementInfoInternal.h"
#import "_WKViewportFitEdgesInternal.h"
#import "_WKWarningView.h"
#import <CoreGraphics/CGColor.h>
#import <WebCore/BoxSides.h>
#import <WebCore/ColorCocoa.h>
#import <WebCore/ContentsFormatCocoa.h>
#import <WebCore/FloatConversion.h>
#import <WebCore/GraphicsContextCG.h>
#import <WebCore/IOSurfacePool.h>
#import <WebCore/LocalCurrentTraitCollection.h>
#import <WebCore/LocalFrameView.h>
#import <WebCore/MIMETypeRegistry.h>
#import <WebCore/UserInterfaceLayoutDirection.h>
#import <WebCore/VelocityData.h>
#import <notify.h>
#import <pal/cocoa/SPIConstants.h>
#import <pal/spi/cocoa/QuartzCoreSPI.h>
#import <pal/spi/ios/GraphicsServicesSPI.h>
#import <ranges>
#import <wtf/BlockPtr.h>
#import <wtf/Box.h>
#import <wtf/EnumTraits.h>
#import <wtf/FixedVector.h>
#import <wtf/NeverDestroyed.h>
#import <wtf/RefCounted.h>
#import <wtf/RuntimeApplicationChecks.h>
#import <wtf/SystemTracing.h>
#import <wtf/cf/TypeCastsCF.h>
#import <wtf/cocoa/Entitlements.h>
#import <wtf/cocoa/RuntimeApplicationChecksCocoa.h>
#import <wtf/cocoa/VectorCocoa.h>
#import <wtf/text/MakeString.h>

#if ENABLE(LOCKDOWN_MODE_API)
#import "_WKSystemPreferencesInternal.h"
#import <WebCore/LocalizedStrings.h>
#endif

#if HAVE(UI_EVENT_ATTRIBUTION)
#import <UIKit/UIEventAttribution.h>
#endif

#if USE(APPLE_INTERNAL_SDK)
#import <WebKitAdditions/WKWebViewIOSAdditionsBefore.mm>
#endif

#if HAVE(SUPPORT_HDR_DISPLAY_APIS)
#import <UIKit/UITraitCollection.h>
#endif

#if ENABLE(BACK_FORWARD_LIST_SWIFT)
#include "WebKit-Swift.h"
#endif

#if PLATFORM(VISION)
#import "RealitySystemSupportSPI.h"
#endif

#import <pal/ios/ManagedConfigurationSoftLink.h>

#define FORWARD_ACTION_TO_WKCONTENTVIEW(_action) \
- (void)_action:(id)sender \
{ \
    if (self.usesStandardContentView) \
        [_contentView _action ## ForWebView:sender]; \
}

#define WKWEBVIEW_RELEASE_LOG(...) RELEASE_LOG(ViewState, __VA_ARGS__)

static const Seconds delayBeforeNoVisibleContentsRectsLogging = 1_s;
static const Seconds delayBeforeNoCommitsLogging = 5_s;
static constexpr Seconds delayBeforeUpdatingVisibleContentRectsWhenChangingObscuredInsetsInteractively = 100_ms;
static constexpr Seconds animatedResizeRemoteFramePresentationTimeout = 500_ms;
#if ENABLE(APP_HIGHLIGHTS)
static const unsigned highlightMargin = 5;
#endif

static WebCore::IntDegrees deviceOrientationForUIInterfaceOrientation(UIInterfaceOrientation orientation)
{
    switch (orientation) {
    case UIInterfaceOrientationUnknown:
    case UIInterfaceOrientationPortrait:
        return 0;
    case UIInterfaceOrientationPortraitUpsideDown:
        return 180;
    case UIInterfaceOrientationLandscapeLeft:
        return -90;
    case UIInterfaceOrientationLandscapeRight:
        return 90;
    }
}

@interface UIView (UIViewInternal)
- (UIViewController *)_viewControllerForAncestor;
@end

@interface UIWindow (UIWindowInternal)
- (BOOL)_isHostedInAnotherProcess;
@end

@implementation WKWebView (WKViewInternalIOS)

- (void)setFrame:(CGRect)frame
{
    bool sizeChanged = !CGSizeEqualToSize(self.frame.size, frame.size);
    if (sizeChanged)
        [self _frameOrBoundsWillChange];

    [super setFrame:frame];

    if (sizeChanged) {
        [self _frameOrBoundsMayHaveChanged];

#if HAVE(UIKIT_RESIZABLE_WINDOWS)
        [self _acquireResizeAssertionForReason:@"-[WKWebView setFrame:]"];
#endif
    }
}

- (void)setBounds:(CGRect)bounds
{
    bool sizeChanged = !CGSizeEqualToSize(self.bounds.size, bounds.size);
    if (sizeChanged)
        [self _frameOrBoundsWillChange];

    [super setBounds:bounds];
    [_customContentFixedOverlayView setFrame:self.bounds];

    if (sizeChanged) {
        [self _frameOrBoundsMayHaveChanged];

#if HAVE(UIKIT_RESIZABLE_WINDOWS)
        [self _acquireResizeAssertionForReason:@"-[WKWebView setBounds:]"];
#endif
    }
}

- (void)layoutSubviews
{
#if ENABLE(SCREEN_TIME)
    [self _updateScreenTimeViewGeometry];
#endif

    [_warningView setFrame:self.bounds];
    [super layoutSubviews];
    [self _frameOrBoundsMayHaveChanged];

#if ENABLE(UNIFIED_PDF) && HAVE(UIVIEW_RESERVED_REGION)
    [self _updatePDFDisplayModeIfNeeded];
#endif
}

#pragma mark - iOS implementation methods

- (void)_setupScrollAndContentViews
{
    CGRect bounds = self.bounds;
    _scrollView = adoptNS([[WKScrollView alloc] initWithFrame:bounds]);
    [_scrollView setInternalDelegate:self];
    [_scrollView setBaseScrollViewDelegate:self];
    [_scrollView setBouncesZoom:YES];

#if HAVE(UISCROLLVIEW_DECELERATION_TRACKING_BEHAVIOR)
    if (_page && protect(_page->preferences())->scrollViewAdaptiveDecelerationTrackingEnabled()) [[unlikely]] {
        if ([_scrollView respondsToSelector:@selector(_setDecelerationTrackingBehavior:)])
            [_scrollView _setDecelerationTrackingBehavior:_UIScrollViewDecelerationTrackingBehaviorAdaptive];
    } else
#endif
    {
ALLOW_DEPRECATED_DECLARATIONS_BEGIN
        if ([_scrollView respondsToSelector:@selector(_setAvoidsJumpOnInterruptedBounce:)]) {
            [_scrollView setTracksImmediatelyWhileDecelerating:NO];
            [_scrollView _setAvoidsJumpOnInterruptedBounce:YES];
        }
ALLOW_DEPRECATED_DECLARATIONS_END
    }

    _scrollViewDefaultAllowedTouchTypes = [_scrollView panGestureRecognizer].allowedTouchTypes;

    [self _updateScrollViewInsetAdjustmentBehavior];

    [self addSubview:_scrollView.get()];

    [self _dispatchSetDeviceOrientation:[self _deviceOrientationIgnoringOverrides]];
    [self _dispatchSetOrientationForMediaCapture:[self _deviceOrientationIgnoringOverrides]];

    [_contentView layer].anchorPoint = CGPointZero;
    [_contentView setFrame:bounds];
    [_scrollView addSubview:_contentView.get()];
    [_scrollView addSubview:[_contentView unscaledView]];

#if PLATFORM(VISION)
    if ([[CARemoteExternalEffect class] respondsToSelector:@selector(rcp_requiresTwoHandedInteractionProcessorEffect)])
        [_scrollView _requestRemoteEffects:@[[CARemoteExternalEffect rcp_requiresTwoHandedInteractionProcessorEffect]] forKey:@"input"];
#endif
}

- (void)_setObscuredInsetsInternal:(UIEdgeInsets)obscuredInsets
{
    ASSERT(obscuredInsets.top >= 0);
    ASSERT(obscuredInsets.left >= 0);
    ASSERT(obscuredInsets.bottom >= 0);
    ASSERT(obscuredInsets.right >= 0);

    _haveSetObscuredInsets = YES;

    if (UIEdgeInsetsEqualToEdgeInsets(_obscuredInsets, obscuredInsets))
        return;

    if (RefPtr page = _page) {
        if (RefPtr drawingArea = page->drawingArea())
            _perProcessState.firstTransactionIDAfterObscuredInsetChange = downcast<WebKit::RemoteLayerTreeDrawingAreaProxy>(*drawingArea).nextMainFrameLayerTreeTransactionID();
    }

#if ENABLE(CONTENT_INSET_BACKGROUND_FILL)
    auto sidesWithInsets = [](UIEdgeInsets insets) {
        WebCore::BoxSideSet sides;
        if (insets.top > 0)
            sides.add(WebCore::BoxSide::Top);
        if (insets.left > 0)
            sides.add(WebCore::BoxSide::Left);
        if (insets.bottom > 0)
            sides.add(WebCore::BoxSide::Bottom);
        if (insets.right > 0)
            sides.add(WebCore::BoxSide::Right);
        return sides;
    };
    BOOL updateFixedColorExtensionViews = sidesWithInsets(_obscuredInsets) != sidesWithInsets(obscuredInsets);
#endif // ENABLE(CONTENT_INSET_BACKGROUND_FILL)

    _obscuredInsets = obscuredInsets;

    [self _scheduleVisibleContentRectUpdate];
#if ENABLE(CONTENT_INSET_BACKGROUND_FILL)
    if (updateFixedColorExtensionViews)
        [self _updateFixedColorExtensionViews];
    else
        [self _updateFixedColorExtensionViewFrames];
#endif
    [_warningView setContentInset:[self _computedObscuredInsetForWarningView]];
}

- (void)_registerForNotifications
{
    NSNotificationCenter *center = [NSNotificationCenter defaultCenter];
    [center addObserver:self selector:@selector(_keyboardWillChangeFrame:) name:UIKeyboardWillChangeFrameNotification object:nil];
    [center addObserver:self selector:@selector(_keyboardDidChangeFrame:) name:UIKeyboardDidChangeFrameNotification object:nil];
    [center addObserver:self selector:@selector(_keyboardWillShow:) name:UIKeyboardWillShowNotification object:nil];
    [center addObserver:self selector:@selector(_keyboardDidShow:) name:UIKeyboardDidShowNotification object:nil];
    [center addObserver:self selector:@selector(_keyboardWillHide:) name:UIKeyboardWillHideNotification object:nil];
    [center addObserver:self selector:@selector(_windowDidRotate:) name:PAL::UIWindowDidRotateNotification object:nil];
    [center addObserver:self selector:@selector(_contentSizeCategoryDidChange:) name:UIContentSizeCategoryDidChangeNotification object:nil];

    [center addObserver:self selector:@selector(_accessibilitySettingsDidChange:) name:UIAccessibilityGrayscaleStatusDidChangeNotification object:nil];
    [center addObserver:self selector:@selector(_accessibilitySettingsDidChange:) name:UIAccessibilityInvertColorsStatusDidChangeNotification object:nil];
    [center addObserver:self selector:@selector(_accessibilitySettingsDidChange:) name:UIAccessibilityReduceMotionStatusDidChangeNotification object:nil];

#if HAVE(UIKIT_RESIZABLE_WINDOWS)
    [center addObserver:self selector:@selector(_enhancedWindowingToggled:) name:PAL::_UIWindowSceneEnhancedWindowingModeChanged object:nil];
#endif

#if HAVE(SUPPORT_HDR_DISPLAY_APIS)
    [self registerForTraitChanges:@[[UITraitHDRHeadroomUsageLimit class]] withAction:@selector(_hdrHeadroomUsageLimitDidChange)];
    [self _hdrHeadroomUsageLimitDidChange];
#endif // HAVE(SUPPORT_HDR_DISPLAY_APIS)

#if ENABLE(HORIZONTAL_BANNER_VIEW_OVERLAYS)
    [self registerForTraitChanges:@[[UITraitUserInterfaceStyle class], [UITraitUserInterfaceLevel class]] withAction:@selector(_updateAppearanceForSystemBackgroundColorExtensionViews)];
#endif
}

- (BOOL)_isShowingVideoPictureInPicture
{
#if ENABLE(VIDEO_PRESENTATION_MODE)
    if (!_page || !_page->videoPresentationManager())
        return false;

    return protect(_page->videoPresentationManager())->hasMode(WebCore::HTMLMediaElementEnums::VideoFullscreenModePictureInPicture);
#else
    return false;
#endif
}

- (BOOL)_mayAutomaticallyShowVideoPictureInPicture
{
#if ENABLE(VIDEO_PRESENTATION_MODE)
    if (!_page || !_page->videoPresentationManager())
        return false;

    return protect(_page->videoPresentationManager())->mayAutomaticallyShowVideoPictureInPicture();
#else
    return false;
#endif
}

- (void)_incrementFocusPreservationCount
{
    ++_focusPreservationCount;
}

- (void)_decrementFocusPreservationCount
{
    if (_focusPreservationCount)
        --_focusPreservationCount;
}

- (void)_resetFocusPreservationCountAndReleaseActiveFocusState
{
    if (std::exchange(_focusPreservationCount, 0))
        RELEASE_LOG_ERROR(ViewState, "Keyboard dismissed with nonzero focus preservation count; check for unbalanced calls to -_incrementFocusPreservationCount");

    if (std::exchange(_activeFocusedStateRetainCount, 0))
        RELEASE_LOG_ERROR(ViewState, "Keyboard dismissed with nonzero active state retain count; make sure all callbacks returned from -_retainActiveFocusedState are invoked");
}

- (BOOL)_isRetainingActiveFocusedState
{
    // Focus preservation count fulfills the same role as active focus state count.
    // However, unlike active focus state, it may be reset to 0 without impacting the
    // behavior of -_retainActiveFocusedState, and it's harmless to invoke
    // -_decrementFocusPreservationCount after resetting the count to 0.
    return _focusPreservationCount || _activeFocusedStateRetainCount;
}

- (WebCore::IntDegrees)_deviceOrientationIgnoringOverrides
{
    return deviceOrientationForUIInterfaceOrientation([&] {
        if (auto windowScene = self.window.windowScene)
            return windowScene.effectiveGeometry.interfaceOrientation;
        return UIInterfaceOrientationUnknown;
    }());
}

- (void)_dynamicUserInterfaceTraitDidChange
{
    if (!_page)
        return;
    _page->effectiveAppearanceDidChange();
    [self _updateScrollViewBackground];
}

- (BOOL)_effectiveAppearanceIsDark
{
    return self.traitCollection.userInterfaceStyle == UIUserInterfaceStyleDark;
}

- (BOOL)_effectiveUserInterfaceLevelIsElevated
{
#if !PLATFORM(WATCHOS)
    return self.traitCollection.userInterfaceLevel == UIUserInterfaceLevelElevated;
#else
    return NO;
#endif
}

- (void)_populateArchivedSubviews:(NSMutableSet *)encodedViews
{
    [super _populateArchivedSubviews:encodedViews];

    if (_scrollView)
        [encodedViews removeObject:_scrollView.get()];
    if (_customContentFixedOverlayView)
        [encodedViews removeObject:_customContentFixedOverlayView.get()];
}

- (BOOL)_isBackground
{
    if (![self usesStandardContentView] && [_customContentView respondsToSelector:@selector(web_isBackground)])
        return [_customContentView web_isBackground];
    return [_contentView isBackground];
}

- (BOOL)becomeFirstResponder
{
#if PLATFORM(VISION)
    if (_page)
        _page->setSceneIdentifier(self.window.windowScene.session.persistentIdentifier);
#endif
    UIView *currentContentView = self._currentContentView;
    if (currentContentView == _contentView && [_contentView superview])
        return [_contentView becomeFirstResponderForWebView] || [super becomeFirstResponder];

    return [currentContentView becomeFirstResponder] || [super becomeFirstResponder];
}

- (BOOL)canBecomeFirstResponder
{
    if (self._currentContentView == _contentView)
        return [_contentView canBecomeFirstResponderForWebView];

    return YES;
}

- (BOOL)resignFirstResponder
{
    if ([_contentView isFirstResponder])
        return [_contentView resignFirstResponderForWebView];

    return [super resignFirstResponder];
}

- (NSUndoManager *)undoManager
{
    if (self._currentContentView == _contentView)
        return [_contentView undoManagerForWebView];

    return [super undoManager];
}

FOR_EACH_WKCONTENTVIEW_ACTION(FORWARD_ACTION_TO_WKCONTENTVIEW)

- (BOOL)canPerformAction:(SEL)action withSender:(id)sender
{
#define FORWARD_CANPERFORMACTION_TO_WKCONTENTVIEW(_action) \
    if (action == @selector(_action:)) \
        return self.usesStandardContentView && [_contentView canPerformActionForWebView:action withSender:sender];

    FOR_EACH_WKCONTENTVIEW_ACTION(FORWARD_CANPERFORMACTION_TO_WKCONTENTVIEW)
    FOR_EACH_PRIVATE_WKCONTENTVIEW_ACTION(FORWARD_CANPERFORMACTION_TO_WKCONTENTVIEW)
    FORWARD_CANPERFORMACTION_TO_WKCONTENTVIEW(_setTextColor:sender)
    FORWARD_CANPERFORMACTION_TO_WKCONTENTVIEW(_setFontSize:sender)
    FORWARD_CANPERFORMACTION_TO_WKCONTENTVIEW(_setFont:sender)

#undef FORWARD_CANPERFORMACTION_TO_WKCONTENTVIEW

#if HAVE(UIFINDINTERACTION)
    if (action == @selector(find:) || action == @selector(findNext:) || action == @selector(findPrevious:))
        return _findInteractionEnabled;

    if (action == @selector(findAndReplace:))
        return _findInteractionEnabled && self.supportsTextReplacement;
#endif

    return [super canPerformAction:action withSender:sender];
}

- (id)targetForAction:(SEL)action withSender:(id)sender
{
#define FORWARD_TARGETFORACTION_TO_WKCONTENTVIEW(_action) \
    if (action == @selector(_action:) && self.usesStandardContentView) \
        return [_contentView targetForActionForWebView:action withSender:sender];

    FOR_EACH_WKCONTENTVIEW_ACTION(FORWARD_TARGETFORACTION_TO_WKCONTENTVIEW)
    FOR_EACH_PRIVATE_WKCONTENTVIEW_ACTION(FORWARD_TARGETFORACTION_TO_WKCONTENTVIEW)
    FORWARD_TARGETFORACTION_TO_WKCONTENTVIEW(_setTextColor:sender)
    FORWARD_TARGETFORACTION_TO_WKCONTENTVIEW(_setFontSize:sender)
    FORWARD_TARGETFORACTION_TO_WKCONTENTVIEW(_setFont:sender)

#undef FORWARD_TARGETFORACTION_TO_WKCONTENTVIEW

    return [super targetForAction:action withSender:sender];
}

#if HAVE(UIFINDINTERACTION)

- (void)find:(id)sender
{
    [_findInteraction presentFindNavigatorShowingReplace:NO];
}

- (void)findNext:(id)sender
{
    [_findInteraction findNext];
}

- (void)findPrevious:(id)sender
{
    [_findInteraction findPrevious];
}

- (void)findAndReplace:(id)sender
{
    [_findInteraction presentFindNavigatorShowingReplace:YES];
}

#endif

- (void)willFinishIgnoringCalloutBarFadeAfterPerformingAction
{
    [_contentView willFinishIgnoringCalloutBarFadeAfterPerformingAction];
}

static inline CGFloat floorToDevicePixel(CGFloat input, float deviceScaleFactor)
{
    return CGFloor(input * deviceScaleFactor) / deviceScaleFactor;
}

static inline bool pointsEqualInDevicePixels(CGPoint a, CGPoint b, float deviceScaleFactor)
{
    return std::abs(a.x * deviceScaleFactor - b.x * deviceScaleFactor) < std::numeric_limits<float>::epsilon()
        && std::abs(a.y * deviceScaleFactor - b.y * deviceScaleFactor) < std::numeric_limits<float>::epsilon();
}

static CGSize roundScrollViewContentSize(const WebKit::WebPageProxy& page, CGSize contentSize)
{
    float deviceScaleFactor = page.deviceScaleFactor();
    return CGSizeMake(floorToDevicePixel(contentSize.width, deviceScaleFactor), floorToDevicePixel(contentSize.height, deviceScaleFactor));
}

- (WKScrollView *)_wkScrollView
{
    return _scrollView.get();
}

- (UIView *)_currentContentView
{
    return _customContentView ? [_customContentView web_contentView] : _contentView.get();
}

- (WKWebViewContentProviderRegistry *)_contentProviderRegistry
{
    if (!self->_contentProviderRegistry)
        self->_contentProviderRegistry = adoptNS([[WKWebViewContentProviderRegistry alloc] initWithConfiguration:self.configuration]);
    return self->_contentProviderRegistry.get();
}

- (WKSelectionGranularity)_selectionGranularity
{
    return [_configuration selectionGranularity];
}

- (void)_setHasCustomContentView:(BOOL)pageHasCustomContentView loadedMIMEType:(const WTF::String&)mimeType
{
    Class representationClass = nil;
    if (pageHasCustomContentView)
        representationClass = [[self _contentProviderRegistry] providerForMIMEType:mimeType];

    if (pageHasCustomContentView && representationClass) {
        [_customContentView removeFromSuperview];
        [_customContentFixedOverlayView removeFromSuperview];

        // This is correct, static analysis gets confused by the `web_` prefix to the init method.
        SUPPRESS_RETAINPTR_CTOR_ADOPT _customContentView = adoptNS([[representationClass alloc] web_initWithFrame:self.bounds webView:self mimeType:mimeType.createNSString().get()]);
        _customContentFixedOverlayView = adoptNS([[UIView alloc] initWithFrame:self.bounds]);
        [_customContentFixedOverlayView layer].name = @"CustomContentFixedOverlay";
        [_customContentFixedOverlayView setUserInteractionEnabled:NO];

        [[_contentView unscaledView] removeFromSuperview];
        [_contentView removeFromSuperview];
        [_scrollView addSubview:_customContentView.get()];
        [self addSubview:_customContentFixedOverlayView.get()];

        [_customContentView web_setMinimumSize:self.bounds.size];
        [_customContentView web_setFixedOverlayView:_customContentFixedOverlayView.get()];

        _perProcessState.scrollViewBackgroundColor = WebCore::Color();
        [self _resetContentOffset];
        [_scrollView panGestureRecognizer].allowedTouchTypes = _scrollViewDefaultAllowedTouchTypes.get();
        [_scrollView _setScrollEnabledInternal:YES];

        constexpr auto implicitCover = WebCore::ViewportFitEdge::ImplicitCover;
        [self _setViewportFitEdges:WebCore::ViewportFitEdges { implicitCover, implicitCover, implicitCover, implicitCover }];
    } else if (_customContentView) {
        [_customContentView removeFromSuperview];
        _customContentView = nullptr;

        [_customContentFixedOverlayView removeFromSuperview];
        _customContentFixedOverlayView = nullptr;

        [_scrollView addSubview:_contentView.get()];
        [_scrollView addSubview:[_contentView unscaledView]];
        [_scrollView setContentSize:roundScrollViewContentSize(*_page, [_contentView frame].size)];

        [_customContentFixedOverlayView setFrame:self.bounds];
        [self addSubview:_customContentFixedOverlayView.get()];
    }

    if (self.isFirstResponder) {
        UIView *currentContentView = self._currentContentView;
        if (currentContentView == _contentView ? [_contentView canBecomeFirstResponderForWebView] : currentContentView.canBecomeFirstResponder)
            [currentContentView becomeFirstResponder];
    }
}

- (void)_didFinishLoadingDataForCustomContentProviderWithSuggestedFilename:(const String&)suggestedFilename data:(NSData *)data
{
    ASSERT(_customContentView);
    if (!_customContentView)
        return;

    [_customContentView web_setContentProviderData:data suggestedFilename:suggestedFilename.createNSString().get() completionHandler:^{
        _page->didLayoutForCustomContentProvider();
    }];
}

- (void)_willInvokeUIScrollViewDelegateCallback
{
    _perProcessState.invokingUIScrollViewDelegateCallback = YES;
}

- (void)_didInvokeUIScrollViewDelegateCallback
{
    _perProcessState.invokingUIScrollViewDelegateCallback = NO;
    if (_perProcessState.didDeferUpdateVisibleContentRectsForUIScrollViewDelegateCallback) {
        _perProcessState.didDeferUpdateVisibleContentRectsForUIScrollViewDelegateCallback = NO;
        [self _scheduleVisibleContentRectUpdate];
    }
}

static CGFloat contentZoomScale(WKWebView *webView)
{
    CGFloat scale = webView._currentContentView.layer.affineTransform.a;
    ASSERT(webView->_resizeAnimationView || scale == [webView->_scrollView zoomScale]);
    return scale;
}

enum class AllowPageBackgroundColorOverride : bool { No, Yes };

static WebCore::Color baseScrollViewBackgroundColor(WKWebView *webView, AllowPageBackgroundColorOverride allowPageBackgroundColorOverride)
{
    if (webView->_customContentView)
        return WebCore::roundAndClampToSRGBALossy(protect([webView->_customContentView backgroundColor].CGColor));

    if (webView->_gestureController) {
        WebCore::Color color = webView->_gestureController->backgroundColorForCurrentSnapshot();
        if (color.isValid())
            return color;
    }

    if (!webView->_page)
        return { };

    return allowPageBackgroundColorOverride == AllowPageBackgroundColorOverride::Yes ? webView->_page->underPageBackgroundColor() : webView->_page->pageExtendedBackgroundColor();
}

static WebCore::Color scrollViewBackgroundColor(WKWebView *webView, AllowPageBackgroundColorOverride allowPageBackgroundColorOverride)
{
    if (!webView.opaque)
        return WebCore::Color::transparentBlack;

    WebCore::Color color;
    [protect(WebCore::traitCollectionWithAdjustedIdiomForSystemColors(webView.traitCollection)) performAsCurrentTraitCollection:[&, webView = RetainPtr { webView }] {
        color = baseScrollViewBackgroundColor(webView.get(), allowPageBackgroundColorOverride);

        if (!color.isValid() && webView->_contentView)
            color = WebCore::roundAndClampToSRGBALossy(protect([webView->_contentView backgroundColor].CGColor));

        if (!color.isValid())
            color = WebCore::roundAndClampToSRGBALossy(protect(UIColor.systemBackgroundColor.CGColor));
    }];

    return color;
}

- (void)_resetCachedScrollViewBackgroundColor
{
    _perProcessState.scrollViewBackgroundColor = WebCore::Color();
}

- (void)_updateScrollViewBackground
{
    auto newScrollViewBackgroundColor = scrollViewBackgroundColor(self, AllowPageBackgroundColorOverride::Yes);
    if (_perProcessState.scrollViewBackgroundColor != newScrollViewBackgroundColor) {
        [_scrollView _setBackgroundColorInternal:cocoaColor(newScrollViewBackgroundColor).get()];
        _perProcessState.scrollViewBackgroundColor = newScrollViewBackgroundColor;
    }

    [self _updateScrollViewIndicatorStyle];
}

- (void)_updateScrollViewIndicatorStyle
{
    // Update the indicator style based on the lightness/darkness of the background color.
    auto newPageBackgroundColor = scrollViewBackgroundColor(self, AllowPageBackgroundColorOverride::No);
    if (newPageBackgroundColor.lightness() <= .5f && newPageBackgroundColor.isVisible())
        [_scrollView _setIndicatorStyleInternal:UIScrollViewIndicatorStyleWhite];
    else
        [_scrollView _setIndicatorStyleInternal:UIScrollViewIndicatorStyleBlack];
}

- (UIColor *)_insertionPointColor
{
    return self._textInputTraits.insertionPointColor ?: UIColor.insertionPointColor;
}

- (void)_videoControlsManagerDidChange
{
#if ENABLE(FULLSCREEN_API)
    if (_fullScreenWindowController)
        [_fullScreenWindowController videoControlsManagerDidChange];
#endif
}

- (void)_videosInElementFullscreenChanged
{
#if ENABLE(FULLSCREEN_API)
    if (_fullScreenWindowController)
        [_fullScreenWindowController videosInElementFullscreenChanged];
#endif
}

- (CGPoint)_initialContentOffsetForScrollView
{
    // FIXME: Should this use -[_scrollView adjustedContentInset]?
    auto combinedUnobscuredAndScrollViewInset = [self _computedContentInset];
    return CGPointMake(-combinedUnobscuredAndScrollViewInset.left, -combinedUnobscuredAndScrollViewInset.top);
}

- (CGPoint)_contentOffset:(CGPoint)point adjustedForObscuredInsets:(UIEdgeInsets)insets
{
    CGPoint result = point;
    result.x -= insets.left;
    result.y -= insets.top;

    return result;
}

- (CGPoint)_scrollOffset:(CGPoint)point adjustedForObscuredInsets:(UIEdgeInsets)insets
{
    CGPoint result = point;
    result.x += insets.left;
    result.y += insets.top;

    return result;
}

- (CGPoint)_contentOffsetAdjustedForObscuredInset:(CGPoint)scrollOffset
{
    return [self _contentOffset:scrollOffset adjustedForObscuredInsets:[self _computedObscuredInset]];
}

- (CGPoint)_scrollOffsetAdjustedForObscuredInset:(CGPoint)contentOffset
{
    return [self _scrollOffset:contentOffset adjustedForObscuredInsets:[self _computedObscuredInset]];
}

- (UIRectEdge)_effectiveObscuredInsetEdgesAffectedBySafeArea
{
    if (![self usesStandardContentView])
        return UIRectEdgeAll;
    return _obscuredInsetEdgesAffectedBySafeArea;
}

static UIRectEdge edgesWithinSafeArea(const WebCore::ViewportFitEdges& edges)
{
    UIRectEdge result = UIRectEdgeNone;
    if (edges.top == WebCore::ViewportFitEdge::Contain)
        result |= UIRectEdgeTop;
    if (edges.left == WebCore::ViewportFitEdge::Contain)
        result |= UIRectEdgeLeft;
    if (edges.bottom == WebCore::ViewportFitEdge::Contain)
        result |= UIRectEdgeBottom;
    if (edges.right == WebCore::ViewportFitEdge::Contain)
        result |= UIRectEdgeRight;
    return result;
}

- (UIRectEdge)_edgesWithinSafeArea
{
    if (![self usesStandardContentView])
        return UIRectEdgeNone;
    return edgesWithinSafeArea(_viewportFitEdges);
}

- (UIEdgeInsets)_computedObscuredInsetForWarningView
{
    if (_haveSetObscuredInsets)
        return _obscuredInsets;

    return WebKit::addEdgeInsets(UIEdgeInsetsZero, self._scrollViewSystemContentInset, self._effectiveObscuredInsetEdgesAffectedBySafeArea);
}

- (UIEdgeInsets)_contentInsetsFromSystemMinimumLayoutMargins
{
    if (auto controller = self._wk_viewControllerForFullScreenPresentation) {
        auto margins = controller.systemMinimumLayoutMargins;
        auto insets = UIEdgeInsetsMake(margins.top, margins.leading, margins.bottom, margins.trailing);
        if (_page && _page->userInterfaceLayoutDirection() == WebCore::UserInterfaceLayoutDirection::RTL)
            std::swap(insets.left, insets.right);

        if (auto view = controller.viewIfLoaded) {
            auto adjustInsetEdge = [](CGFloat& insetEdge, CGFloat distanceFromEdge) {
                insetEdge -= std::max<CGFloat>(0, distanceFromEdge);
                insetEdge = std::max<CGFloat>(0, insetEdge);
            };

            auto viewBounds = view.bounds;
            auto webViewBoundsInView = [self convertRect:self.bounds toView:view];
            adjustInsetEdge(insets.top, CGRectGetMinY(webViewBoundsInView) - CGRectGetMinY(viewBounds));
            adjustInsetEdge(insets.left, CGRectGetMinX(webViewBoundsInView) - CGRectGetMinX(viewBounds));
            adjustInsetEdge(insets.bottom, CGRectGetMaxY(viewBounds) - CGRectGetMaxY(webViewBoundsInView));
            adjustInsetEdge(insets.right, CGRectGetMaxX(viewBounds) - CGRectGetMaxX(webViewBoundsInView));
        }
        return insets;
    }
    return UIEdgeInsetsZero;
}

- (UIEdgeInsets)_computedObscuredInset
{
    if (!linkedOnOrAfterSDKWithBehavior(SDKAlignedBehavior::ScrollViewContentInsetsAreNotObscuringInsets)) {
        // For binary compability with third party apps, treat scroll view content insets as obscuring insets when the app is compiled
        // against a WebKit version without the fix in r229641.
        return [self _computedContentInset];
    }

    if (_haveSetObscuredInsets)
        return _obscuredInsets;

    if (auto edges = self._effectiveObscuredInsetEdgesAffectedBySafeArea & self._edgesWithinSafeArea)
        return WebKit::addEdgeInsets(UIEdgeInsetsZero, self._scrollViewSystemContentInset, edges);

    return UIEdgeInsetsZero;
}

- (UIEdgeInsets)_computedContentInset
{
    if (_haveSetObscuredInsets)
        return _obscuredInsets;

    UIEdgeInsets insets = [_scrollView contentInset];
    if (auto edges = self._effectiveObscuredInsetEdgesAffectedBySafeArea & self._edgesWithinSafeArea) {
#if PLATFORM(WATCHOS)
        // On watchOS, PepperUICore swizzles -[UIScrollView contentInset], such that it includes -_contentScrollInset as well.
        // To avoid double-counting -_contentScrollInset when determining the total content inset, we only apply safe area insets here.
        auto additionalScrollViewContentInset = self.safeAreaInsets;
#else
        auto additionalScrollViewContentInset = self._scrollViewSystemContentInset;
#endif
        insets = WebKit::addEdgeInsets(insets, additionalScrollViewContentInset, edges);
    }

    return insets;
}

// The height of the bottom part of the web view that is covered by a docked keyboard (or other input view).
// Only an input view spanning the whole bottom edge counts, since the bottom safe area inset applies to the whole edge.
- (CGFloat)_inputViewHeightCoveringBottomEdge
{
    CGRect bounds = self.bounds;
    CGRect coveredBounds = CGRectIntersection(bounds, [self convertRect:_inputViewBoundsInWindow fromView:nil]);
    if (CGRectIsEmpty(coveredBounds))
        return 0;

    // Allow for the input view frame, which is clipped to the screen, falling a fraction of a point short of the view's edges.
    constexpr CGFloat edgeTolerance = 1;
    if (CGRectGetMaxY(coveredBounds) < CGRectGetMaxY(bounds) - edgeTolerance
        || CGRectGetMinX(coveredBounds) > CGRectGetMinX(bounds) + edgeTolerance
        || CGRectGetMaxX(coveredBounds) < CGRectGetMaxX(bounds) - edgeTolerance)
        return 0;

    return CGRectGetMaxY(bounds) - CGRectGetMinY(coveredBounds);
}

// The unobscured safe area insets exposed to web content through env(safe-area-inset-*).
- (UIEdgeInsets)_unobscuredSafeAreaInsetForWebContent
{
    auto safeAreaInsets = [self _computedUnobscuredSafeAreaInset];
    // Content behind a docked keyboard is not visible, so the bottom safe area (e.g. the home indicator)
    // no longer needs to be avoided while the keyboard covers it. The unobscured safe area already
    // excludes the bottom obscured inset, which covers the same strip, so only subtract the part of the
    // input view that extends above it.
    CGFloat inputViewHeightAboveObscuredInset = std::max<CGFloat>(0, [self _inputViewHeightCoveringBottomEdge] - _obscuredInsets.bottom);
    safeAreaInsets.bottom = std::max<CGFloat>(0, safeAreaInsets.bottom - inputViewHeightAboveObscuredInset);
    return safeAreaInsets;
}

- (UIEdgeInsets)_computedUnobscuredSafeAreaInset
{
    if (_haveSetUnobscuredSafeAreaInsets)
        return _unobscuredSafeAreaInsets;

    auto edgesBeyondSafeArea = UIRectEdgeAll & ~self._edgesWithinSafeArea;
    if (edgesBeyondSafeArea == UIRectEdgeNone)
        return UIEdgeInsetsZero;

    auto safeAreaInsets = self.safeAreaInsets;
#if PLATFORM(WATCHOS)
    safeAreaInsets = WebKit::addEdgeInsets(safeAreaInsets, self._contentInsetsFromSystemMinimumLayoutMargins, self._effectiveObscuredInsetEdgesAffectedBySafeArea);
#endif
    if (_haveSetObscuredInsets) {
        safeAreaInsets.top = std::max<CGFloat>(0., safeAreaInsets.top - _obscuredInsets.top);
        safeAreaInsets.left = std::max<CGFloat>(0., safeAreaInsets.left - _obscuredInsets.left);
        safeAreaInsets.bottom = std::max<CGFloat>(0., safeAreaInsets.bottom - _obscuredInsets.bottom);
        safeAreaInsets.right = std::max<CGFloat>(0., safeAreaInsets.right - _obscuredInsets.right);
    }
    return WebKit::addEdgeInsets(UIEdgeInsetsZero, safeAreaInsets, edgesBeyondSafeArea);
}

#if ENABLE(UNIFIED_PDF) && HAVE(UIVIEW_RESERVED_REGION)

- (void)_updatePDFDisplayModeIfNeeded
{
    RefPtr page = _page;
    if (!page)
        return;

    if (!protect(page->preferences())->twoUpPDFDisplayModeSupportEnabled())
        return;

    BOOL shouldUseTwoUp = [&] {
        RetainPtr regions = [self reservedRegionsOfKind:[UIViewReservedRegionKind divisionRegionKind]];
        if ([regions count] != 1)
            return NO;

        CGRect unobscuredBounds = UIEdgeInsetsInsetRect(self.bounds, [self _computedObscuredInset]);
        CGRect divisionFrame = [regions firstObject].frame;

        if (CGRectGetMinX(divisionFrame) <= CGRectGetMinX(unobscuredBounds) || CGRectGetMaxX(divisionFrame) >= CGRectGetMaxX(unobscuredBounds))
            return NO;

        if (!WTF::areEssentiallyEqual<CGFloat>(CGRectGetMidX(divisionFrame), CGRectGetMidX(unobscuredBounds)))
            return NO;

        return YES;
    }();

    page->setInitialPDFDisplayMode(shouldUseTwoUp ? WebKit::PDFPluginDisplayMode::TwoUpContinuous : WebKit::PDFPluginDisplayMode::SinglePageContinuous);

    if (shouldUseTwoUp == _shouldUseTwoUpPDFDisplayModeWithDivisionRegion)
        return;

    _shouldUseTwoUpPDFDisplayModeWithDivisionRegion = shouldUseTwoUp;

    if (![self _isDisplayingPDF])
        return;

    BOOL isSinglePage = WebKit::isSinglePagePDFDisplayMode(page->pdfDisplayMode());
    if (shouldUseTwoUp && isSinglePage)
        page->requestPDFDisplayMode(WebKit::PDFPluginDisplayMode::TwoUpContinuous);
    else if (!shouldUseTwoUp && !isSinglePage)
        page->requestPDFDisplayMode(WebKit::PDFPluginDisplayMode::SinglePageContinuous);
}

#endif

- (void)_processWillSwapOrDidExit
{
    // FIXME: Which ones of these need to be done in the process swap case and which ones in the exit case?
    [self _hidePasswordView];
    [self _cancelAnimatedResize];
    [self _destroyResizeAnimationView];
    [_contentView setHidden:NO];

#if ENABLE(RESPONSIVE_LIVE_RESIZE_UPDATE)
    if (_liveResizeSnapshotState)
        [self _removeLiveSnapshotState];
#endif

#if HAVE(UIKIT_RESIZABLE_WINDOWS)
    [self _invalidateResizeAssertions];
#endif

#if ENABLE(TEXT_EXTRACTION_FILTER)
    [self _clearTextExtractionFilterCache];
#endif

#if ENABLE(WRITING_TOOLS)
    [self _clearWritingToolsPreservedNodes];
#endif

    if (_gestureController)
        protect(_gestureController)->disconnectFromProcess();

    _perProcessState = { };
}

- (void)_processWillSwap
{
    WKWEBVIEW_RELEASE_LOG("%p -[WKWebView _processWillSwap]", self);
    [self _processWillSwapOrDidExit];
}

- (void)_processDidExit
{
    WKWEBVIEW_RELEASE_LOG("%p -[WKWebView _processDidExit]", self);

    [self _processWillSwapOrDidExit];

    [_contentView setFrame:self.bounds];
    [_scrollView _setBackgroundColorInternal:[_contentView backgroundColor]];
    [self _resetContentOffset];
    [_scrollView setZoomScale:1];
}

- (void)_didRelaunchProcess
{
    WKWEBVIEW_RELEASE_LOG("%p -[WKWebView _didRelaunchProcess] (pid=%d)", self, _page->legacyMainFrameProcessID());
    _perProcessState.hasScheduledVisibleRectUpdate = NO;
    _viewStabilityWhenVisibleContentRectUpdateScheduled = { };
    if (_gestureController)
        protect(_gestureController)->connectToProcess();
}

- (void)_didCommitLoadForMainFrame
{
    _perProcessState.resetViewStateAfterTransactionID = protect(downcast<WebKit::RemoteLayerTreeDrawingAreaProxy>(*_page->drawingArea()))->nextMainFrameLayerTreeTransactionID();

    _perProcessState.hasCommittedLoadForMainFrame = YES;
    _perProcessState.zoomToRevealFocusedElementState = std::nullopt;

    if (![self _scrollViewIsRubberBandingForRefreshControl])
        [_scrollView _wk_stopScrollingAndZooming];

#if HAVE(UIFINDINTERACTION)
    if (_findInteractionEnabled) {
        [_findInteraction dismissFindNavigator];

        if (auto *findSession = dynamic_objc_cast<UITextSearchingFindSession>([_findInteraction activeFindSession]))
            findSession.searchableObject = [self _searchableObject];
    }
#endif

#if ENABLE(PAGE_LOAD_OBSERVER)
    URL url { _page->currentURL().impl() };
    if (url.isValid() && url.protocolIsInHTTPFamily()) {
        _pendingPageLoadObserverHost = createNSString(url.hostAndPort());
        [self _updatePageLoadObserverState];
    }
#endif
}

static CGPoint contentOffsetBoundedInValidRange(UIScrollView *scrollView, CGPoint contentOffset)
{
// FIXME: Likely we can remove this special case for watchOS.
#if !PLATFORM(WATCHOS)
    UIEdgeInsets contentInsets = scrollView.adjustedContentInset;
#else
    UIEdgeInsets contentInsets = scrollView.contentInset;
#endif

    CGSize contentSize = scrollView.contentSize;
    CGSize scrollViewSize = scrollView.bounds.size;

    CGPoint minimumContentOffset = CGPointMake(-contentInsets.left, -contentInsets.top);
    CGPoint maximumContentOffset = CGPointMake(std::max(minimumContentOffset.x, contentSize.width + contentInsets.right - scrollViewSize.width), std::max(minimumContentOffset.y, contentSize.height + contentInsets.bottom - scrollViewSize.height));

    return CGPointMake(std::max(std::min(contentOffset.x, maximumContentOffset.x), minimumContentOffset.x), std::max(std::min(contentOffset.y, maximumContentOffset.y), minimumContentOffset.y));
}

static void changeContentOffsetBoundedInValidRange(UIScrollView *scrollView, WebCore::FloatPoint contentOffset)
{
    scrollView.contentOffset = contentOffsetBoundedInValidRange(scrollView, contentOffset);
}

- (WebCore::FloatRect)visibleRectInViewCoordinates
{
    WebCore::FloatRect bounds = self.bounds;
    bounds.moveBy([_scrollView contentOffset]);
    WebCore::FloatRect contentViewBounds = [_contentView bounds];
    bounds.intersect(contentViewBounds);
    return bounds;
}

- (BOOL)_isWaitingForCommitAfterAnimatedResize:(WebKit::DynamicViewportSizeUpdateID)updateID
{
    return _perProcessState.dynamicViewportUpdateMode != WebKit::DynamicViewportUpdateMode::NotResizing
        && _perProcessState.waitingForCommitAfterAnimatedResize
        && _currentDynamicViewportSizeUpdateID == updateID;
}

- (void)_didFinishWaitingForCommitAfterAnimatedResize:(WebKit::DynamicViewportSizeUpdateID)updateID
{
    if (![self _isWaitingForCommitAfterAnimatedResize:updateID])
        return;

    _perProcessState.animatedResizeRemoteFramePresentationTimeoutTimer = nullptr;

    // If we've already passed endAnimatedResize, immediately complete
    // the resize when we have an up-to-date layer tree. Otherwise,
    // we will defer completion until endAnimatedResize.
    _perProcessState.waitingForCommitAfterAnimatedResize = NO;
    if (!_perProcessState.waitingForEndAnimatedResize)
        [self _didCompleteAnimatedResize];
}

- (void)_didCommitLayerTreeDuringAnimatedResize:(const WebKit::RemoteLayerTreeTransaction&)layerTreeTransaction mainFrameData:(const WebKit::MainFrameData&)mainFrameData
{
    if (!mainFrameData.dynamicViewportSizeUpdateID || *mainFrameData.dynamicViewportSizeUpdateID != _currentDynamicViewportSizeUpdateID)
        return;
    auto updateID = *mainFrameData.dynamicViewportSizeUpdateID;

    double pageScale = mainFrameData.pageScaleFactor;
    auto scrollOffset = WebCore::ScrollableArea::scrollOffsetFromPosition(layerTreeTransaction.scrollPosition(), layerTreeTransaction.scrollOrigin());

    CGFloat animatingScaleTarget = [[_resizeAnimationView layer] transform].m11;
    double currentTargetScale = animatingScaleTarget * [[_contentView layer] transform].m11;
    double scale = pageScale / currentTargetScale;
    _resizeAnimationTransformAdjustments = CATransform3DMakeScale(scale, scale, 1);

    CGPoint newContentOffset = [self _contentOffsetAdjustedForObscuredInset:CGPointMake(scrollOffset.x() * pageScale, scrollOffset.y() * pageScale)];
    CGPoint currentContentOffset = [_scrollView contentOffset];

    _resizeAnimationTransformAdjustments.m41 = (currentContentOffset.x - newContentOffset.x) / animatingScaleTarget;
    _resizeAnimationTransformAdjustments.m42 = (currentContentOffset.y - newContentOffset.y) / animatingScaleTarget;

    [_resizeAnimationView layer].sublayerTransform = _resizeAnimationTransformAdjustments;

    // Remote iframe processes lay out at their new size only after the UI process relays their parent frame's
    // updated geometry, which happens before the parent commits. Wait wave-by-wave across cross-process frame
    // depths before revealing the resized view so cross-site and nested iframes don't briefly show their old layout.
    _page->callAfterRemoteFrameProcessesPresentForAnimatedResize([weakSelf = WeakObjCPtr<WKWebView>(self), updateID] {
        RetainPtr strongSelf = weakSelf.get();
        return strongSelf && [strongSelf _isWaitingForCommitAfterAnimatedResize:updateID];
    }, [weakSelf = WeakObjCPtr<WKWebView>(self), updateID] {
        RetainPtr strongSelf = weakSelf.get();
        if (!strongSelf)
            return;
        [strongSelf _didFinishWaitingForCommitAfterAnimatedResize:updateID];
    });

    if ([self _isWaitingForCommitAfterAnimatedResize:updateID]) {
        _perProcessState.animatedResizeRemoteFramePresentationTimeoutTimer = makeUnique<RunLoop::Timer>(RunLoop::mainSingleton(), "WKWebView::AnimatedResizeRemoteFramePresentationTimeoutTimer"_s, [weakSelf = WeakObjCPtr<WKWebView>(self), updateID] {
            RetainPtr strongSelf = weakSelf.get();
            if (!strongSelf || ![strongSelf _isWaitingForCommitAfterAnimatedResize:updateID])
                return;
            auto timer = std::exchange(strongSelf->_perProcessState.animatedResizeRemoteFramePresentationTimeoutTimer, nullptr);
            WKWEBVIEW_RELEASE_LOG("%p (pageProxyID=%llu) -[WKWebView _didCommitLayerTreeDuringAnimatedResize:mainFrameData:] - timed out waiting for remote frame processes to present", strongSelf.get(), strongSelf->_page->identifier().toUInt64());
            [strongSelf _didFinishWaitingForCommitAfterAnimatedResize:updateID];
        });
        _perProcessState.animatedResizeRemoteFramePresentationTimeoutTimer->startOneShot(animatedResizeRemoteFramePresentationTimeout);
    }
}

- (void)_trackTransactionCommit:(const WebKit::TransactionID&)transactionID
{
    if (_perProcessState.didDeferUpdateVisibleContentRectsForUnstableScrollView) {
        WKWEBVIEW_RELEASE_LOG("%p (pageProxyID=%llu) -[WKWebView _didCommitLayerTree:] - received a commit (%llu) while deferring visible content rect updates (dynamicViewportUpdateMode %d, resetViewStateAfterTransactionID %llu, sizeChangedSinceLastVisibleContentRectUpdate %d, [_scrollView isZoomBouncing] %d, currentlyAdjustingScrollViewInsetsForKeyboard %d)",
        self, _page->identifier().toUInt64(), transactionID.object().toUInt64(), std::to_underlying(_perProcessState.dynamicViewportUpdateMode), _perProcessState.resetViewStateAfterTransactionID ? _perProcessState.resetViewStateAfterTransactionID->object().toUInt64() : 0, [_contentView sizeChangedSinceLastVisibleContentRectUpdate], [_scrollView isZoomBouncing], _perProcessState.currentlyAdjustingScrollViewInsetsForKeyboard);
    }

    if (_timeOfFirstVisibleContentRectUpdateWithPendingCommit) {
        auto timeSinceFirstRequestWithPendingCommit = MonotonicTime::now() - *_timeOfFirstVisibleContentRectUpdateWithPendingCommit;
        if (timeSinceFirstRequestWithPendingCommit > delayBeforeNoCommitsLogging)
            WKWEBVIEW_RELEASE_LOG("%p (pageProxyID=%llu) -[WKWebView _didCommitLayerTree:] - finally received commit %.2fs after visible content rect update request; transactionID %llu", self, _page->identifier().toUInt64(), timeSinceFirstRequestWithPendingCommit.value(), transactionID.object().toUInt64());
        _timeOfFirstVisibleContentRectUpdateWithPendingCommit = std::nullopt;
    }
}

- (void)_updateScrollViewForTransaction:(const WebKit::MainFrameData&)mainFrameData
{
    CGSize oldContentSize = [_scrollView contentSize];
    CGSize newContentSize = roundScrollViewContentSize(*_page, [_contentView frame].size);
    [_scrollView _setContentSizePreservingContentOffsetDuringRubberband:newContentSize];

    CGFloat minimumScaleFactor = mainFrameData.minimumScaleFactor;
    CGFloat maximumScaleFactor = mainFrameData.maximumScaleFactor;
    CGFloat pageScaleFactor = mainFrameData.pageScaleFactor;
    BOOL allowsUserScaling = mainFrameData.allowsUserScaling;

    if (_forcesInitialScaleFactor) {
        minimumScaleFactor = mainFrameData.initialScaleFactor;
        maximumScaleFactor = mainFrameData.initialScaleFactor;
        pageScaleFactor = mainFrameData.initialScaleFactor;
        allowsUserScaling = NO;
    }

    [_scrollView setMinimumZoomScale:minimumScaleFactor];
    [_scrollView setMaximumZoomScale:maximumScaleFactor];
    [_scrollView _setZoomEnabledInternal:allowsUserScaling && self._allowsMagnification];

    RefPtr scrollingCoordinator = _page->scrollingCoordinatorProxy();
    if ([_scrollView showsHorizontalScrollIndicator] && [_scrollView showsVerticalScrollIndicator]) {
        [_scrollView setShowsHorizontalScrollIndicator:(scrollingCoordinator->mainFrameScrollbarWidth() != WebCore::ScrollbarWidth::None)];
        [_scrollView setShowsVerticalScrollIndicator:(scrollingCoordinator->mainFrameScrollbarWidth() != WebCore::ScrollbarWidth::None)];
    }

#if HAVE(UIKIT_SCROLLBAR_COLOR_SPI)
    auto scrollbarColor = scrollingCoordinator->mainFrameScrollbarColor();
    if (scrollbarColor) {
        RetainPtr thumbColor = cocoaColor(scrollbarColor->thumbColor);
        [_scrollView _setHorizontalScrollIndicatorColor:thumbColor.get()];
        [_scrollView _setVerticalScrollIndicatorColor:thumbColor.get()];
    } else {
        [_scrollView _setHorizontalScrollIndicatorColor:nil];
        [_scrollView _setVerticalScrollIndicatorColor:nil];
    }
#endif
    auto horizontalOverscrollBehavior = scrollingCoordinator->mainFrameHorizontalOverscrollBehavior();
    auto verticalOverscrollBehavior = scrollingCoordinator->mainFrameVerticalOverscrollBehavior();
    
    WebKit::ScrollingTreeScrollingNodeDelegateIOS::updateScrollViewForOverscrollBehavior(_scrollView.get(), horizontalOverscrollBehavior, verticalOverscrollBehavior, WebKit::ScrollingTreeScrollingNodeDelegateIOS::AllowOverscrollToPreventScrollPropagation::No);

    bool hasDockedInputView = !CGRectIsEmpty(_inputViewBoundsInWindow);
    bool isZoomed = !WebKit::scalesAreEssentiallyEqual(pageScaleFactor, mainFrameData.initialScaleFactor) && (pageScaleFactor > mainFrameData.initialScaleFactor);

    bool scrollingNeededToRevealUI = false;
    if (_overriddenLayoutParameters && protect(_page->preferences())->automaticallyForceEnableScrollingIfNeededToRevealUI()) {
        auto unobscuredContentRect = _page->unobscuredContentRect();
        auto maxUnobscuredSize = _page->maximumUnobscuredSize();
        auto minUnobscuredSize = _page->minimumUnobscuredSize();
        scrollingNeededToRevealUI = minUnobscuredSize != maxUnobscuredSize && maxUnobscuredSize == unobscuredContentRect.size();
    }

    bool scrollingEnabled = scrollingCoordinator->hasScrollableOrZoomedMainFrame() || hasDockedInputView || isZoomed || scrollingNeededToRevealUI;

    // FIXME: <rdar://99001670> Get the default list of allowed touch types from UIKit instead of caching the returned value.
    [_scrollView panGestureRecognizer].allowedTouchTypes = scrollingEnabled ? _scrollViewDefaultAllowedTouchTypes.get() : @[ ];
    [_scrollView _setScrollEnabledInternal:YES];

    BOOL shouldUpdateZoomScale = !mainFrameData.scaleWasSetByUIProcess && ![_scrollView isZooming] && ![_scrollView isZoomBouncing] && ![_scrollView _wk_isZoomAnimating] && !WebKit::scalesAreEssentiallyEqual([_scrollView zoomScale], pageScaleFactor);
    BOOL shouldUpdateContentOffsetForFittingScale = !shouldUpdateZoomScale && !CGSizeEqualToSize(oldContentSize, newContentSize) && (oldContentSize.height > 0) && self._isDisplayingPDF;

    if (shouldUpdateZoomScale || shouldUpdateContentOffsetForFittingScale) {
        UIEdgeInsets contentInsets = [_scrollView adjustedContentInset];
        CGPoint minimumContentOffset = CGPointMake(-contentInsets.left, -contentInsets.top);
        CGPoint contentOffset = [_scrollView contentOffset];

        // When web-process-originated scale changes occur, pin the
        // scroll position to the top edge of the content,
        // instead of the center (which UIScrollView does by default).
        CGFloat scaleRatio = pageScaleFactor / [_scrollView zoomScale];
        if (shouldUpdateContentOffsetForFittingScale)
            scaleRatio = newContentSize.height / oldContentSize.height;

        CGFloat contentOffsetX = contentOffset.x;
        if (shouldUpdateZoomScale)
            contentOffsetX = minimumContentOffset.x + ((contentOffsetX - minimumContentOffset.x) * scaleRatio);

        CGFloat contentOffsetY = minimumContentOffset.y + ((contentOffset.y - minimumContentOffset.y) * scaleRatio);

        if (shouldUpdateZoomScale) {
            LOG_WITH_STREAM(VisibleRects, stream << " updating scroll view with pageScaleFactor " << pageScaleFactor);
            [_scrollView setZoomScale:pageScaleFactor];
        }

        changeContentOffsetBoundedInValidRange(_scrollView.get(), CGPointMake(contentOffsetX, contentOffsetY));
    }

#if HAVE(LIQUID_GLASS)
    if (!WTF::areEssentiallyEqual<CGFloat>(oldContentSize.width, newContentSize.width))
        [self _updateFixedColorExtensionViewFrames];
#endif
}

- (BOOL)_restoreScrollAndZoomStateForTransaction:(const WebKit::TransactionID&)transactionID
{
    if (!_perProcessState.firstTransactionIDAfterPageRestore || transactionID.lessThanSameProcess(_perProcessState.firstTransactionIDAfterPageRestore.value()))
        return NO;

    _perProcessState.firstTransactionIDAfterPageRestore = std::nullopt;

    BOOL needUpdateVisibleContentRects = NO;

    if (_perProcessState.scrollOffsetToRestore && ![self _scrollViewIsRubberBandingForRefreshControl]) {
        WebCore::FloatPoint scaledScrollOffset = _perProcessState.scrollOffsetToRestore.value();
        _perProcessState.scrollOffsetToRestore = std::nullopt;

        if (WebKit::scalesAreEssentiallyEqual(contentZoomScale(self), _scaleToRestore)) {
            scaledScrollOffset.scale(_scaleToRestore);

            WebCore::FloatPoint contentOffsetInScrollViewCoordinates;
            if (_gestureController && _gestureController->isShowingSwipeSnapshotImage())
                contentOffsetInScrollViewCoordinates = scaledScrollOffset - WebCore::FloatSize(_obscuredInsetsWhenSaved.left(), _obscuredInsetsWhenSaved.top());
            else
                contentOffsetInScrollViewCoordinates = [self _contentOffsetAdjustedForObscuredInset:scaledScrollOffset];

            changeContentOffsetBoundedInValidRange(_scrollView.get(), contentOffsetInScrollViewCoordinates);
            _perProcessState.commitDidRestoreScrollPosition = YES;
        }

        needUpdateVisibleContentRects = YES;
    }

    if (_perProcessState.unobscuredCenterToRestore && ![self _scrollViewIsRubberBandingForRefreshControl]) {
        WebCore::FloatPoint unobscuredCenterToRestore = _perProcessState.unobscuredCenterToRestore.value();
        _perProcessState.unobscuredCenterToRestore = std::nullopt;

        if (WebKit::scalesAreEssentiallyEqual(contentZoomScale(self), _scaleToRestore)) {
            CGRect unobscuredRect = UIEdgeInsetsInsetRect(self.bounds, _obscuredInsets);
            WebCore::FloatSize unobscuredContentSizeAtNewScale = WebCore::FloatSize(unobscuredRect.size) / _scaleToRestore;
            WebCore::FloatPoint topLeftInDocumentCoordinates = unobscuredCenterToRestore - unobscuredContentSizeAtNewScale / 2;

            topLeftInDocumentCoordinates.scale(_scaleToRestore);
            topLeftInDocumentCoordinates = [self _contentOffsetAdjustedForObscuredInset:topLeftInDocumentCoordinates];

            changeContentOffsetBoundedInValidRange(_scrollView.get(), topLeftInDocumentCoordinates);
        }

        needUpdateVisibleContentRects = YES;
    }

    if (_gestureController)
        protect(_gestureController)->didRestoreScrollPosition();
    
    return needUpdateVisibleContentRects;
}

- (void)_didCommitLayerTree:(const WebKit::RemoteLayerTreeTransaction&)layerTreeTransaction mainFrameData:(const std::optional<WebKit::MainFrameData>&)mainFrameData pageData:(const WebKit::PageData&)pageData transactionID:(const WebKit::TransactionID&)transactionID
{
    if (mainFrameData) {
        const auto& mainFrameCommitData = *mainFrameData;

        [self _trackTransactionCommit:transactionID];

        _perProcessState.lastTransactionID = transactionID;
        _perProcessState.hasMainThreadScrollDrivenAnimations = mainFrameCommitData.hasMainThreadScrollDrivenAnimations;

#if ENABLE(RESPONSIVE_LIVE_RESIZE_UPDATE)
        auto transactionIDForEndLiveResize = _perProcessState.transactionIDForEndLiveResize;
        if (transactionIDForEndLiveResize && transactionID.greaterThanOrEqualSameProcess(*transactionIDForEndLiveResize)) {
            _perProcessState.waitingForEndLiveResizePresentationUpdate = YES;
            _perProcessState.transactionIDForEndLiveResize = std::nullopt;
            [self _doAfterNextPresentationUpdate:makeBlockPtr([transactionIDForEndLiveResize, weakSelf = WeakObjCPtr<WKWebView>(self)] {
                RetainPtr strongSelf = weakSelf.get();
                if (!strongSelf)
                    return;
                strongSelf->_perProcessState.waitingForEndLiveResizePresentationUpdate = NO;
                if (strongSelf->_liveResizeSnapshotState && strongSelf->_liveResizeSnapshotState->first == *transactionIDForEndLiveResize && !strongSelf->_liveResizeSnapshotState->second.didForceEndLiveResize)
                    [strongSelf _removeLiveSnapshotState];
            }).get()];
        }
#endif

#if HAVE(LIQUID_GLASS)
        bool isEnteringStableState = !std::exchange(_perProcessState.lastTransactionWasInStableState, mainFrameCommitData.isInStableState);
#endif

        if (![self usesStandardContentView])
            return;

        LOG_WITH_STREAM(VisibleRects, stream << "-[WKWebView " << _page->identifier() << " _didCommitLayerTree:] transactionID " << transactionID << " dynamicViewportUpdateMode " << std::to_underlying(_perProcessState.dynamicViewportUpdateMode));

        bool needUpdateVisibleContentRects = _page->updateLayoutViewportParameters(mainFrameCommitData);

        bool isFirstTransactionAfterObscuredInsetChange = _perProcessState.firstTransactionIDAfterObscuredInsetChange.transform([&transactionID](auto expectedTransactionID) {
            return transactionID.greaterThanOrEqualSameProcess(expectedTransactionID);
        }).value_or(false);

        if (isFirstTransactionAfterObscuredInsetChange) {
            _perProcessState.firstTransactionIDAfterObscuredInsetChange = std::nullopt;
            bool needsOverrideLayoutSizeUpdate = [&] {
                if (!_overriddenLayoutParameters)
                    return false;

                if (!self._shouldDeferGeometryUpdates)
                    return true;

                // rdar://157669095: SFSafariViewController may misplace content if geometry updates are deferred.
                // Dispatch updates as long as the scene isn't being interactively resized.
                if (WTF::IOSApplication::isSafariViewService() && !self.window.windowScene.effectiveGeometry.isInteractivelyResizing)
                    return true;

                return false;
            }();

            if (needsOverrideLayoutSizeUpdate) {
                [self _dispatchSetViewLayoutSize:WebCore::FloatSize(_overriddenLayoutParameters->viewLayoutSize)];
                [self _dispatchSetMinimumUnobscuredSize:WebCore::FloatSize(_overriddenLayoutParameters->minimumUnobscuredSize)];
                [self _dispatchSetDefaultUnobscuredSize:WebCore::FloatSize(_overriddenLayoutParameters->maximumUnobscuredSize)];
                [self _dispatchSetMaximumUnobscuredSize:WebCore::FloatSize(_overriddenLayoutParameters->maximumUnobscuredSize)];
                needUpdateVisibleContentRects = true;
            }
        }

        if (_perProcessState.dynamicViewportUpdateMode != WebKit::DynamicViewportUpdateMode::NotResizing) {
            [self _didCommitLayerTreeDuringAnimatedResize:layerTreeTransaction mainFrameData:mainFrameCommitData];
            return;
        }

        if (_perProcessState.liveResizeParameters)
            return;

#if ENABLE(RESPONSIVE_LIVE_RESIZE_UPDATE)
        // FIXME: https://bugs.webkit.org/show_bug.cgi?id=317005
        if (_perProcessState.transactionIDForEndLiveResize || _perProcessState.waitingForEndLiveResizePresentationUpdate)
            return;
#endif

        if (_resizeAnimationView)
            WKWEBVIEW_RELEASE_LOG("%p -[WKWebView _didCommitLayerTree:] - dynamicViewportUpdateMode is NotResizing, but still have a live resizeAnimationView (unpaired begin/endAnimatedResize?)", self);

        [self _updateScrollViewForTransaction:mainFrameCommitData];

#if ENABLE(CONTENT_INSET_BACKGROUND_FILL)
        [self _updateNeedsTopScrollPocketDueToVisibleContentInset];
#endif

        bool interactiveWidgetValueChanged = mainFrameCommitData.viewportMetaTagInteractiveWidget != _perProcessState.viewportMetaTagInteractiveWidget;

        _perProcessState.viewportMetaTagInteractiveWidget = mainFrameCommitData.viewportMetaTagInteractiveWidget;

        if (interactiveWidgetValueChanged) {
            [self _dispatchSetViewLayoutSize:[self activeViewLayoutSize:self.bounds]];
            [self _dispatchSetActiveUnobscuredSizes];
            needUpdateVisibleContentRects = true;
        }

        _perProcessState.viewportMetaTagWidth = mainFrameCommitData.viewportMetaTagWidth;
        _perProcessState.viewportMetaTagWidthWasExplicit = mainFrameCommitData.viewportMetaTagWidthWasExplicit;
        _perProcessState.viewportMetaTagCameFromImageDocument = mainFrameCommitData.viewportMetaTagCameFromImageDocument;
        _perProcessState.initialScaleFactor = mainFrameCommitData.initialScaleFactor;

        if (_page->inStableState() && mainFrameCommitData.isInStableState && [_stableStatePresentationUpdateCallbacks count]) {
            for (dispatch_block_t action in _stableStatePresentationUpdateCallbacks.get())
                action();

            [_stableStatePresentationUpdateCallbacks removeAllObjects];
            _stableStatePresentationUpdateCallbacks = nil;
        }

        if (![_contentView _mayDisableDoubleTapGesturesDuringSingleTap])
            [_contentView _setDoubleTapGesturesEnabled:self._allowsDoubleTapGestures];

        [self _updateScrollViewBackground];
        [self _setViewportFitEdges:mainFrameCommitData.viewportFitEdges];

        if (_gestureController)
            protect(_gestureController)->setRenderTreeSize(pageData.renderTreeSize);

        if (_perProcessState.resetViewStateAfterTransactionID && transactionID.greaterThanOrEqualSameProcess(*_perProcessState.resetViewStateAfterTransactionID)) {
            _perProcessState.resetViewStateAfterTransactionID = std::nullopt;
            if (![self _scrollViewIsRubberBandingForRefreshControl])
                [self _resetContentOffset];

            if (_observedRenderingProgressEvents & _WKRenderingProgressEventFirstPaint)
                _navigationState->didFirstPaint();

            needUpdateVisibleContentRects = true;
        }

        if ([self _restoreScrollAndZoomStateForTransaction:transactionID])
            needUpdateVisibleContentRects = true;

        if (needUpdateVisibleContentRects)
            [self _scheduleVisibleContentRectUpdate];

#if HAVE(LIQUID_GLASS)
        if (isEnteringStableState)
            [self _reinsertTopFixedColorExtensionViewIfNeeded];
#endif

        if (WebKit::RemoteLayerTreeScrollingPerformanceData* scrollPerfData = _page->scrollingPerformanceData())
            scrollPerfData->didCommitLayerTree([self visibleRectInViewCoordinates]);
    }

    if (_perProcessState.pendingFindLayerID) {
        RetainPtr layer = downcast<WebKit::RemoteLayerTreeDrawingAreaProxy>(*_page->drawingArea()).remoteLayerTreeHost().layerForID(*_perProcessState.pendingFindLayerID);
        if (layer.get().superlayer)
            [self _didAddLayerForFindOverlay:layer.get()];
    }

}

- (void)_layerTreeCommitComplete
{
    _perProcessState.commitDidRestoreScrollPosition = NO;
#if ENABLE(ACCESSIBILITY_LOCAL_FRAME)
    _page->scheduleAccessibilityFrameGeometryUpdate();
#endif
}

- (void)_couldNotRestorePageState
{
    // The gestureController may be waiting for the scroll position to be restored
    // in order to remove the swipe snapshot. Since the scroll position could not be
    // restored, tell the gestureController it was restored so that it no longer waits
    // for it.
    if (_gestureController)
        protect(_gestureController)->didRestoreScrollPosition();
}

- (void)_restorePageScrollPosition:(std::optional<WebCore::FloatPoint>)scrollPosition scrollOrigin:(WebCore::FloatPoint)scrollOrigin previousObscuredInset:(WebCore::FloatBoxExtent)obscuredInsets scale:(double)scale
{
    if (self._shouldDeferGeometryUpdates) {
        // Defer scroll position restoration until after the current resize completes.
        RetainPtr<WKWebView> retainedSelf = self;
        _callbacksDeferredDuringResize.append([retainedSelf, scrollPosition, scrollOrigin, obscuredInsets, scale] {
            [retainedSelf _restorePageScrollPosition:scrollPosition scrollOrigin:scrollOrigin previousObscuredInset:obscuredInsets scale:scale];
        });
        return;
    }

    if (![self usesStandardContentView])
        return;

    _perProcessState.firstTransactionIDAfterPageRestore = protect(downcast<WebKit::RemoteLayerTreeDrawingAreaProxy>(*_page->drawingArea()))->nextMainFrameLayerTreeTransactionID();
    if (scrollPosition)
        _perProcessState.scrollOffsetToRestore = WebCore::ScrollableArea::scrollOffsetFromPosition(WebCore::FloatPoint(scrollPosition.value()), WebCore::toFloatSize(scrollOrigin));
    else
        _perProcessState.scrollOffsetToRestore = std::nullopt;

    _obscuredInsetsWhenSaved = obscuredInsets;
    _scaleToRestore = scale;
}

- (void)_restorePageStateToUnobscuredCenter:(std::optional<WebCore::FloatPoint>)center scale:(double)scale
{
    if (self._shouldDeferGeometryUpdates) {
        // Defer scroll position restoration until after the current resize completes.
        RetainPtr<WKWebView> retainedSelf = self;
        _callbacksDeferredDuringResize.append([retainedSelf, center, scale] {
            [retainedSelf _restorePageStateToUnobscuredCenter:center scale:scale];
        });
        return;
    }

    if (![self usesStandardContentView])
        return;

    _perProcessState.firstTransactionIDAfterPageRestore = protect(downcast<WebKit::RemoteLayerTreeDrawingAreaProxy>(*_page->drawingArea()))->nextMainFrameLayerTreeTransactionID();
    _perProcessState.unobscuredCenterToRestore = center;

    _scaleToRestore = scale;
}

- (RefPtr<WebKit::ViewSnapshot>)_takeViewSnapshot
{
#if HAVE(CORE_ANIMATION_RENDER_SERVER)
    float deviceScale = WebCore::screenScaleFactor();
    WebCore::FloatSize snapshotSize(self.bounds.size);
    snapshotSize.scale(deviceScale);

    if (snapshotSize.isEmpty())
        return nullptr;

    auto transform = CATransform3DMakeScale(deviceScale, deviceScale, 1);

    auto snapshotFormat = WebCore::convertToIOSurfaceFormat(WebCore::PlatformCALayer::contentsFormatForLayer());
    auto surface = WebCore::IOSurface::create(nullptr, WebCore::expandedIntSize(snapshotSize), WebCore::ColorSpace::SRGB(), WebCore::IOSurface::Name::Snapshot, snapshotFormat);
    if (!surface)
        return nullptr;

    RetainPtr<NSString> displayName = self.window.screen.displayConfiguration.name;
    // FIXME: WebAutomationSession::takeScreenshot() calls this from a presentation update callback, before Core Animation
    // has committed the update's layer changes, so WebDriver screenshots can show the previous frame. On macOS,
    // WebAutomationSession::platformCallAfterWindowServerDrawsView() waits until the changes are drawn. Here, that could be
    // committing them and calling +[CATransaction synchronize], as -_snapshotRectAfterScreenUpdates:... does.
    CARenderServerSnapshot(MACH_PORT_NULL, @{
        kCASnapshotMode: kCASnapshotModeLayer,
        kCASnapshotDisplayName: displayName.get() ?: kCARenderServerDefaultDisplay,
        kCASnapshotContextId: @(self.layer.context.contextId),
        kCASnapshotLayerId: @(reinterpret_cast<uint64_t>(self.layer)),
        kCASnapshotDestination: (__bridge id)surface->surface(),
        kCASnapshotOriginX: @(0),
        kCASnapshotOriginY: @(0),
        kCASnapshotTransform: @(transform),
        kCASnapshotTimeOffset: @(0),
    });

#if HAVE(IOSURFACE_ACCELERATOR)
    WebCore::IOSurface::Format compressedFormat = WebCore::IOSurface::Format::YUV422;
    if (WebCore::IOSurface::allowConversionFromFormatToFormat(snapshotFormat, compressedFormat)) {
        auto viewSnapshot = WebKit::ViewSnapshot::create(nullptr);
        WebCore::IOSurface::convertToFormat(nullptr, WTF::move(surface), WebCore::IOSurface::Name::Snapshot, WebCore::IOSurface::Format::YUV422, [viewSnapshot](std::unique_ptr<WebCore::IOSurface> convertedSurface) {
            if (convertedSurface)
                viewSnapshot->setSurface(WTF::move(convertedSurface));
        });

        return viewSnapshot;
    }
#endif // HAVE(IOSURFACE_ACCELERATOR)

    return WebKit::ViewSnapshot::create(WTF::move(surface));
#else // HAVE(CORE_ANIMATION_RENDER_SERVER)
    return nullptr;
#endif
}

- (void)_zoomToCenter:(WebCore::FloatPoint)center atScale:(double)scale animated:(BOOL)animated honorScrollability:(BOOL)honorScrollability
{
    CGFloat zoomScale = contentZoomScale(self);

    auto scaleIsChanging = !WTF::areEssentiallyEqual<CGFloat>(scale, zoomScale);
    if (scaleIsChanging)
        _page->willStartUserTriggeredZooming();

    if (honorScrollability && !scaleIsChanging && ![_scrollView isScrollEnabled])
        return;

    LOG_WITH_STREAM(VisibleRects, stream << "_zoomToCenter:" << center << " scale: " << scale << " animated:" << animated);

    auto bounds = [_scrollView bounds];
    auto targetWidth = CGRectGetWidth(bounds) / scale;
    auto targetHeight = CGRectGetHeight(bounds) / scale;
    auto targetRect = CGRectMake(center.x() - targetWidth / 2, center.y() - targetHeight / 2, targetWidth, targetHeight);
    if (!animated) {
        [_scrollView zoomToRect:targetRect animated:NO];
        return;
    }

    if (scaleIsChanging) {
        [_scrollView zoomToRect:targetRect animated:YES];
        return;
    }

    constexpr auto defaultAnimationDurationAtSameScale = 0.25;
    [UIView animateWithDuration:defaultAnimationDurationAtSameScale animations:^{
        [_scrollView zoomToRect:targetRect animated:NO];
    }];
}

- (void)_zoomToRect:(WebCore::FloatRect)targetRect atScale:(double)scale origin:(WebCore::FloatPoint)origin animated:(BOOL)animated
{
    // FIXME: Some of this could be shared with _scrollToRect.
    const double visibleRectScaleChange = contentZoomScale(self) / scale;
    const WebCore::FloatRect visibleRect([self convertRect:self.bounds toView:self._currentContentView]);
    const WebCore::FloatRect unobscuredRect([self _contentRectForUserInteraction]);

    const WebCore::FloatSize topLeftObscuredInsetAfterZoom((unobscuredRect.minXMinYCorner() - visibleRect.minXMinYCorner()) * visibleRectScaleChange);
    const WebCore::FloatSize bottomRightObscuredInsetAfterZoom((visibleRect.maxXMaxYCorner() - unobscuredRect.maxXMaxYCorner()) * visibleRectScaleChange);

    const WebCore::FloatSize unobscuredRectSizeAfterZoom(unobscuredRect.size() * visibleRectScaleChange);

    // Center to the target rect.
    WebCore::FloatPoint unobscuredRectLocationAfterZoom = targetRect.location() - (unobscuredRectSizeAfterZoom - targetRect.size()) * 0.5;

    // Center to the tap point instead in case the target rect won't fit in a direction.
    if (targetRect.width() > unobscuredRectSizeAfterZoom.width())
        unobscuredRectLocationAfterZoom.setX(origin.x() - unobscuredRectSizeAfterZoom.width() / 2);
    if (targetRect.height() > unobscuredRectSizeAfterZoom.height())
        unobscuredRectLocationAfterZoom.setY(origin.y() - unobscuredRectSizeAfterZoom.height() / 2);

    // We have computed where we want the unobscured rect to be. Now adjust for the obscuring insets.
    WebCore::FloatRect visibleRectAfterZoom(unobscuredRectLocationAfterZoom, unobscuredRectSizeAfterZoom);
    visibleRectAfterZoom.move(-topLeftObscuredInsetAfterZoom);
    visibleRectAfterZoom.expand(topLeftObscuredInsetAfterZoom + bottomRightObscuredInsetAfterZoom);

    [self _zoomToCenter:visibleRectAfterZoom.center() atScale:scale animated:animated honorScrollability:YES];
}

static WebCore::FloatPoint constrainContentOffset(WebCore::FloatPoint contentOffset, WebCore::FloatPoint minimumContentOffset, WebCore::FloatSize contentSize, WebCore::FloatSize unobscuredContentSize)
{
    WebCore::FloatSize maximumContentOffset = contentSize - unobscuredContentSize;
    return contentOffset.constrainedBetween(minimumContentOffset, WebCore::FloatPoint(maximumContentOffset));
}

- (void)_scrollToContentScrollPosition:(WebCore::FloatPoint)scrollPosition scrollOrigin:(WebCore::IntPoint)scrollOrigin animated:(BOOL)animated interruptAnimation:(WebCore::InterruptScrollAnimation)interruptAnimation
{
    if (_perProcessState.commitDidRestoreScrollPosition || self._shouldDeferGeometryUpdates)
        return;

    // Don't allow content to do programmatic scrolls for non-scrollable pages when zoomed.
    RefPtr scrollingCoordinatorProxy = _page->scrollingCoordinatorProxy();
    if (scrollingCoordinatorProxy && !scrollingCoordinatorProxy->hasScrollableMainFrame() && !WebKit::scalesAreEssentiallyEqual([_scrollView zoomScale], [_scrollView minimumZoomScale])) {
        [self _scheduleForcedVisibleContentRectUpdate];
        return;
    }

    WebCore::FloatPoint contentOffset = WebCore::ScrollableArea::scrollOffsetFromPosition(scrollPosition, toFloatSize(scrollOrigin));

    WebCore::FloatPoint scaledOffset = contentOffset;
    CGFloat zoomScale = contentZoomScale(self);
    scaledOffset.scale(zoomScale);

    CGPoint contentOffsetInScrollViewCoordinates = [self _contentOffsetAdjustedForObscuredInset:scaledOffset];
    contentOffsetInScrollViewCoordinates = contentOffsetBoundedInValidRange(_scrollView.get(), contentOffsetInScrollViewCoordinates);

    bool didInterruptAnimation = interruptAnimation == WebCore::InterruptScrollAnimation::Yes || (interruptAnimation == WebCore::InterruptScrollAnimation::ProgrammaticAnimationsOnly && [_scrollView _wk_isScrollAnimating]);
    if (didInterruptAnimation)
        [_scrollView _wk_stopScrollingAndZooming];

    CGPoint scrollViewContentOffset = [_scrollView contentOffset];

    if (!CGPointEqualToPoint(contentOffsetInScrollViewCoordinates, scrollViewContentOffset)) {
        if (didInterruptAnimation || animated) {
            // A running animation is replaced, not stopped, so that scrollend fires only once the new one has finished.
            _isReplacingScrollAnimation = animated && [_scrollView _wk_isScrollAnimating];
            [_scrollView setContentOffset:contentOffsetInScrollViewCoordinates animated:animated];
            _isReplacingScrollAnimation = NO;
        } else
            [_scrollView setContentOffset:contentOffsetInScrollViewCoordinates];

        if (!animated)
            [self _didFinishScrolling:_scrollView.get()];

    } else if (!_perProcessState.didDeferUpdateVisibleContentRectsForAnyReason) {
        // If we haven't changed anything, and are not deferring updates, there would not be any VisibleContentRect update sent to the content.
        // The WebProcess would keep the invalid contentOffset as its scroll position.
        // To synchronize the WebProcess with what is on screen, we send the VisibleContentRect again.
        _page->resendLastVisibleContentRects();
    }
}

- (float)_adjustScrollRectToAvoidHighlightOverlay:(WebCore::FloatRect)targetRect
{
#if ENABLE(APP_HIGHLIGHTS)
    WebCore::FloatRect overlayRect = [self convertRect:_page->appHighlightsOverlayRect() fromCoordinateSpace:self.window.screen.coordinateSpace];
    
    if (CGRectIsNull(overlayRect))
        return 0;
        
    overlayRect.expand(highlightMargin, highlightMargin);
    
    if (!targetRect.intersects(overlayRect))
        return 0;
    
    float topGap = overlayRect.y() - [self bounds].origin.y;
    float bottomGap = (self.bounds.size.height + self.bounds.origin.y) - overlayRect.maxY();
    
    float midScreen = self.center.y;

    if (topGap > bottomGap) {
        auto midGap = topGap / 2 + self.bounds.origin.y;
        auto diff = midScreen - midGap;
        return diff;
    }
    
    auto midGap = bottomGap / 2 + self.bounds.origin.y;
    auto diff = midGap - midScreen;
    return diff;
#else
    return 0;
#endif
}


- (BOOL)_scrollToRect:(WebCore::FloatRect)targetRect origin:(WebCore::FloatPoint)origin minimumScrollDistance:(float)minimumScrollDistance
{
    if (![_scrollView isScrollEnabled])
        return NO;

    WebCore::FloatRect unobscuredContentRect([self _contentRectForUserInteraction]);
    WebCore::FloatPoint unobscuredContentOffset = unobscuredContentRect.location();
    WebCore::FloatSize contentSize([self._currentContentView bounds].size);

    auto scrollViewInsets = [_scrollView adjustedContentInset];
    WebCore::FloatPoint minimumContentOffset(-scrollViewInsets.left, -scrollViewInsets.top);
    if (_haveSetObscuredInsets) {
        minimumContentOffset.move(_obscuredInsets.left, _obscuredInsets.top);
        minimumContentOffset = minimumContentOffset.constrainedBetween(minimumContentOffset, WebCore::FloatPoint());
    }

    // Center the target rect in the scroll view.
    // If the target doesn't fit in the scroll view, center on the gesture location instead.
    WebCore::FloatPoint newUnobscuredContentOffset;
    if (targetRect.width() <= unobscuredContentRect.width())
        newUnobscuredContentOffset.setX(targetRect.x() - (unobscuredContentRect.width() - targetRect.width()) / 2);
    else
        newUnobscuredContentOffset.setX(origin.x() - unobscuredContentRect.width() / 2);
    if (targetRect.height() <= unobscuredContentRect.height())
        newUnobscuredContentOffset.setY(targetRect.y() - (unobscuredContentRect.height() - targetRect.height()) / 2);
    else
        newUnobscuredContentOffset.setY(origin.y() - unobscuredContentRect.height() / 2);
    newUnobscuredContentOffset = constrainContentOffset(newUnobscuredContentOffset, minimumContentOffset, contentSize, unobscuredContentRect.size());

    if (unobscuredContentOffset == newUnobscuredContentOffset) {
        if (targetRect.width() > unobscuredContentRect.width())
            newUnobscuredContentOffset.setX(origin.x() - unobscuredContentRect.width() / 2);
        if (targetRect.height() > unobscuredContentRect.height())
            newUnobscuredContentOffset.setY(origin.y() - unobscuredContentRect.height() / 2);
        newUnobscuredContentOffset = constrainContentOffset(newUnobscuredContentOffset, minimumContentOffset, contentSize, unobscuredContentRect.size());
    }

    WebCore::FloatSize scrollViewOffsetDelta = newUnobscuredContentOffset - unobscuredContentOffset;
    scrollViewOffsetDelta.scale(contentZoomScale(self));

    float scrollDistance = scrollViewOffsetDelta.diagonalLength();
    
    WebCore::FloatRect startRect = targetRect;
    WebCore::FloatRect convertedStartRect = [self convertRect:startRect fromView:self._currentContentView];
    convertedStartRect.move(-scrollViewOffsetDelta);

    float additionalOffset = [self _adjustScrollRectToAvoidHighlightOverlay:convertedStartRect];

    scrollViewOffsetDelta += WebCore::FloatSize(0, additionalOffset);
    
    if (scrollDistance < minimumScrollDistance)
        return NO;

    [_contentView willStartZoomOrScroll];

    LOG_WITH_STREAM(VisibleRects, stream << "_scrollToRect: scrolling to " << [_scrollView contentOffset] + scrollViewOffsetDelta);

    [_scrollView setContentOffset:([_scrollView contentOffset] + scrollViewOffsetDelta) animated:YES];
    return YES;
}

- (void)_zoomOutWithOrigin:(WebCore::FloatPoint)origin animated:(BOOL)animated
{
    _perProcessState.zoomToRevealFocusedElementState = std::nullopt;
    [self _zoomToCenter:origin atScale:[_scrollView minimumZoomScale] animated:animated honorScrollability:YES];
}

- (void)_zoomToInitialScaleWithOrigin:(WebCore::FloatPoint)origin animated:(BOOL)animated
{
    ASSERT(_perProcessState.initialScaleFactor > 0);
    _perProcessState.zoomToRevealFocusedElementState = std::nullopt;
    [self _zoomToCenter:origin atScale:_perProcessState.initialScaleFactor animated:animated honorScrollability:YES];
}

- (BOOL)_selectionRectIsFullyVisibleAndNonEmpty
{
    auto rect = _page->selectionBoundingRectInRootViewCoordinates();
    return !rect.isEmpty() && CGRectContainsRect(self._contentRectForUserInteraction, rect);
}

- (void)_scrollToAndRevealSelectionIfNeeded
{
    if (![_scrollView isScrollEnabled])
        return;

    auto selectionRect = _page->selectionBoundingRectInRootViewCoordinates();
    constexpr CGFloat selectionRectPadding = 4;
    selectionRect.inflate(selectionRectPadding);
    selectionRect.intersect([_contentView bounds]);
    if (selectionRect.isEmpty())
        return;

    WebCore::FloatRect userInteractionContentRect = self._contentRectForUserInteraction;
    auto scrollDeltaInContentCoordinates = CGSizeZero;

    if (userInteractionContentRect.maxY() < selectionRect.maxY())
        scrollDeltaInContentCoordinates.height = selectionRect.maxY() - userInteractionContentRect.maxY();
    else if (userInteractionContentRect.y() > selectionRect.y())
        scrollDeltaInContentCoordinates.height = selectionRect.y() - userInteractionContentRect.y();

    if (userInteractionContentRect.maxX() < selectionRect.maxX())
        scrollDeltaInContentCoordinates.width = selectionRect.maxX() - userInteractionContentRect.maxX();
    else if (userInteractionContentRect.x() > selectionRect.x())
        scrollDeltaInContentCoordinates.width = selectionRect.x() - userInteractionContentRect.x();

    if (CGSizeEqualToSize(scrollDeltaInContentCoordinates, CGSizeZero))
        return;

    auto scale = contentZoomScale(self);
    auto newContentOffset = [_scrollView contentOffset];
    newContentOffset.x += scrollDeltaInContentCoordinates.width * scale;
    newContentOffset.y += scrollDeltaInContentCoordinates.height * scale;
    [_scrollView setContentOffset:newContentOffset animated:YES];
}

- (void)_zoomToFocusRect:(const WebCore::FloatRect&)focusedElementRectInDocumentCoordinates selectionRect:(const WebCore::FloatRect&)selectionRectInDocumentCoordinates
    fontSize:(float)fontSize minimumScale:(double)minimumScale maximumScale:(double)maximumScale allowScaling:(BOOL)allowScaling forceScroll:(BOOL)forceScroll
{
    LOG_WITH_STREAM(VisibleRects, stream << "_zoomToFocusRect:" << focusedElementRectInDocumentCoordinates << " selectionRect:" << selectionRectInDocumentCoordinates);

    const double minimumHeightToShowContentAboveKeyboard = 106;
    const double caretOffsetFromWindowEdge = 8;

    UIWindow *window = [_scrollView window];

    CGRect unobscuredScrollViewRectInWebViewCoordinates = UIEdgeInsetsInsetRect([self bounds], _obscuredInsets);
    CGRect visibleScrollViewBoundsInWebViewCoordinates = CGRectIntersection(unobscuredScrollViewRectInWebViewCoordinates, [window convertRect:window.bounds toView:self]);
    CGRect formAssistantFrameInWebViewCoordinates = [window convertRect:_inputViewBoundsInWindow toView:self];
    CGRect intersectionBetweenScrollViewAndFormAssistant = CGRectIntersection(visibleScrollViewBoundsInWebViewCoordinates, formAssistantFrameInWebViewCoordinates);
    CGSize visibleSize = visibleScrollViewBoundsInWebViewCoordinates.size;

    if (CGSizeEqualToSize(visibleSize, CGSizeZero) && CGRectIsEmpty(formAssistantFrameInWebViewCoordinates))
        return;

    CGFloat visibleOffsetFromTop = 0;
    CGFloat minimumDistanceFromKeyboardToTriggerScroll = 0;
    if (!CGRectIsEmpty(intersectionBetweenScrollViewAndFormAssistant)) {
        CGFloat heightVisibleAboveFormAssistant = CGRectGetMinY(intersectionBetweenScrollViewAndFormAssistant) - CGRectGetMinY(visibleScrollViewBoundsInWebViewCoordinates);
        CGFloat heightVisibleBelowFormAssistant = CGRectGetMaxY(visibleScrollViewBoundsInWebViewCoordinates) - CGRectGetMaxY(intersectionBetweenScrollViewAndFormAssistant);

        if (heightVisibleAboveFormAssistant >= minimumHeightToShowContentAboveKeyboard || heightVisibleBelowFormAssistant < heightVisibleAboveFormAssistant) {
            visibleSize.height = heightVisibleAboveFormAssistant;
            minimumDistanceFromKeyboardToTriggerScroll = 50;
        } else {
            visibleSize.height = heightVisibleBelowFormAssistant;
            visibleOffsetFromTop = CGRectGetMaxY(intersectionBetweenScrollViewAndFormAssistant) - CGRectGetMinY(visibleScrollViewBoundsInWebViewCoordinates);
        }
    }

    // Zoom around the element's bounding frame. We use a "standard" size to determine the proper frame.
    double currentScale = contentZoomScale(self);
    double scale = currentScale;
    if (allowScaling) {
#if PLATFORM(WATCHOS)
        const CGFloat minimumMarginForZoomingToEntireFocusRectInWebViewCoordinates = 10;
        const CGFloat maximumMarginForZoomingToEntireFocusRectInWebViewCoordinates = 35;

        CGRect minimumTargetRectInDocumentCoordinates = UIRectInsetEdges(focusedElementRectInDocumentCoordinates, UIRectEdgeAll, -minimumMarginForZoomingToEntireFocusRectInWebViewCoordinates / currentScale);
        CGRect maximumTargetRectInDocumentCoordinates = UIRectInsetEdges(focusedElementRectInDocumentCoordinates, UIRectEdgeAll, -maximumMarginForZoomingToEntireFocusRectInWebViewCoordinates / currentScale);

        double clampedMaximumTargetScale = clampTo<double>(std::min(visibleSize.width / CGRectGetWidth(minimumTargetRectInDocumentCoordinates), visibleSize.height / CGRectGetHeight(minimumTargetRectInDocumentCoordinates)), minimumScale, maximumScale);
        double clampedMinimumTargetScale = clampTo<double>(std::min(visibleSize.width / CGRectGetWidth(maximumTargetRectInDocumentCoordinates), visibleSize.height / CGRectGetHeight(maximumTargetRectInDocumentCoordinates)), minimumScale, maximumScale);
        scale = clampTo<double>(currentScale, clampedMinimumTargetScale, clampedMaximumTargetScale);
#else
        const double webViewStandardFontSize = 16;
        scale = clampTo<double>(webViewStandardFontSize / fontSize, minimumScale, maximumScale);

        // Don't bother zooming if the change would be too subtle to meaningfully improve legibility,
        // since even a slight zoom causes horizontal overflow on responsive pages.
        const double minimumRelativeScaleChangeToRevealFocusedElement = 0.1;
        if (std::abs(scale / currentScale - 1) < minimumRelativeScaleChangeToRevealFocusedElement)
            scale = currentScale;
#endif
    }

    CGFloat documentWidth = [_contentView bounds].size.width;
    scale = CGRound(documentWidth * scale) / documentWidth;

    WebCore::FloatRect focusedElementRectInNewScale = focusedElementRectInDocumentCoordinates;
    focusedElementRectInNewScale.scale(scale);
    focusedElementRectInNewScale.moveBy([_contentView frame].origin);

    BOOL selectionRectIsNotNull = !selectionRectInDocumentCoordinates.isZero();
    BOOL doNotScrollWhenContentIsAlreadyVisible = !forceScroll || [_contentView _shouldAvoidScrollingWhenFocusedContentIsVisible];
    if (doNotScrollWhenContentIsAlreadyVisible) {
        CGRect currentlyVisibleRegionInWebViewCoordinates;
        currentlyVisibleRegionInWebViewCoordinates.origin = unobscuredScrollViewRectInWebViewCoordinates.origin;
        currentlyVisibleRegionInWebViewCoordinates.origin.y += visibleOffsetFromTop;
        currentlyVisibleRegionInWebViewCoordinates.size = visibleSize;
        currentlyVisibleRegionInWebViewCoordinates.size.height -= minimumDistanceFromKeyboardToTriggerScroll;

        // Don't bother scrolling if the entire node is already visible, whether or not we got a selectionRect.
        if (CGRectContainsRect(currentlyVisibleRegionInWebViewCoordinates, [self convertRect:focusedElementRectInDocumentCoordinates fromView:_contentView.get()]))
            return;

        // Don't bother scrolling if we have a valid selectionRect and it is already visible.
        if (selectionRectIsNotNull && CGRectContainsRect(currentlyVisibleRegionInWebViewCoordinates, [self convertRect:selectionRectInDocumentCoordinates fromView:_contentView.get()]))
            return;
    }

    // We want to center the focused element within the viewport, with as much spacing on all sides as
    // we can get based on the visible area after zooming. The spacing in either dimension is half the
    // difference between the size of the DOM node and the size of the visible frame.
    // If the element is too wide to be horizontally centered or too tall to be vertically centered, we
    // instead scroll such that the left edge or top edge of the element is within the left half or top
    // half of the viewport, respectively.
    CGFloat horizontalSpaceInWebViewCoordinates = (visibleSize.width - focusedElementRectInNewScale.width()) / 2.0;
    CGFloat verticalSpaceInWebViewCoordinates = (visibleSize.height - focusedElementRectInNewScale.height()) / 2.0;

    auto topLeft = CGPointZero;
    auto scrollViewInsets = [_scrollView adjustedContentInset];
    auto currentTopLeft = [_scrollView contentOffset];

    if (_haveSetObscuredInsets) {
        currentTopLeft.x += _obscuredInsets.left;
        currentTopLeft.y += _obscuredInsets.top;
    }

    if (horizontalSpaceInWebViewCoordinates > 0)
        topLeft.x = focusedElementRectInNewScale.x() - horizontalSpaceInWebViewCoordinates;
    else {
        auto minimumOffsetToRevealLeftEdge = std::max(-scrollViewInsets.left, focusedElementRectInNewScale.x() - visibleSize.width / 2);
        auto maximumOffsetToRevealLeftEdge = focusedElementRectInNewScale.x();
        topLeft.x = clampTo<double>(currentTopLeft.x, minimumOffsetToRevealLeftEdge, maximumOffsetToRevealLeftEdge);
    }

    if (verticalSpaceInWebViewCoordinates > 0)
        topLeft.y = focusedElementRectInNewScale.y() - verticalSpaceInWebViewCoordinates;
    else {
        auto minimumOffsetToRevealTopEdge = std::max(-scrollViewInsets.top, focusedElementRectInNewScale.y() - visibleSize.height / 2);
        auto maximumOffsetToRevealTopEdge = focusedElementRectInNewScale.y();
        topLeft.y = clampTo<double>(currentTopLeft.y, minimumOffsetToRevealTopEdge, maximumOffsetToRevealTopEdge);
    }

    topLeft.y -= visibleOffsetFromTop;

    WebCore::FloatRect documentBoundsInNewScale = [_contentView bounds];
    documentBoundsInNewScale.scale(scale);
    documentBoundsInNewScale.moveBy([_contentView frame].origin);

    CGFloat minimumAllowableHorizontalOffsetInWebViewCoordinates = -INFINITY;
    CGFloat minimumAllowableVerticalOffsetInWebViewCoordinates = -INFINITY;
    CGFloat maximumAllowableHorizontalOffsetInWebViewCoordinates = CGRectGetMaxX(documentBoundsInNewScale) - visibleSize.width;
    CGFloat maximumAllowableVerticalOffsetInWebViewCoordinates = CGRectGetMaxY(documentBoundsInNewScale) - visibleSize.height;

    if (selectionRectIsNotNull) {
        WebCore::FloatRect selectionRectInNewScale = selectionRectInDocumentCoordinates;
        selectionRectInNewScale.scale(scale);
        selectionRectInNewScale.moveBy([_contentView frame].origin);
        // Adjust the min and max allowable scroll offsets, such that the selection rect remains visible.
        minimumAllowableHorizontalOffsetInWebViewCoordinates = CGRectGetMaxX(selectionRectInNewScale) + caretOffsetFromWindowEdge - visibleSize.width;
        minimumAllowableVerticalOffsetInWebViewCoordinates = CGRectGetMaxY(selectionRectInNewScale) + caretOffsetFromWindowEdge - visibleSize.height - visibleOffsetFromTop;
        maximumAllowableHorizontalOffsetInWebViewCoordinates = std::min<CGFloat>(maximumAllowableHorizontalOffsetInWebViewCoordinates, CGRectGetMinX(selectionRectInNewScale) - caretOffsetFromWindowEdge);
        maximumAllowableVerticalOffsetInWebViewCoordinates = std::min<CGFloat>(maximumAllowableVerticalOffsetInWebViewCoordinates, CGRectGetMinY(selectionRectInNewScale) - caretOffsetFromWindowEdge - visibleOffsetFromTop);
    }

    // Constrain the left edge in document coordinates so that:
    //  - it isn't so small that the scrollVisibleRect isn't visible on the screen
    //  - it isn't so great that the document's right edge is less than the right edge of the screen
    topLeft.x = clampTo<CGFloat>(topLeft.x, minimumAllowableHorizontalOffsetInWebViewCoordinates, maximumAllowableHorizontalOffsetInWebViewCoordinates);

    // Constrain the top edge in document coordinates so that:
    //  - it isn't so small that the scrollVisibleRect isn't visible on the screen
    //  - it isn't so great that the document's bottom edge is higher than the top of the form assistant
    topLeft.y = clampTo<CGFloat>(topLeft.y, minimumAllowableVerticalOffsetInWebViewCoordinates, maximumAllowableVerticalOffsetInWebViewCoordinates);

    if (_haveSetObscuredInsets) {
        // This looks unintuitive, but is necessary in order to precisely center the focused element in the visible area.
        // The top left position already accounts for top and left obscured insets - i.e., a topLeft of (0, 0) corresponds
        // to the top- and left-most point below (and to the right of) the top inset area and left inset areas, respectively.
        // However, when telling WKScrollView to scroll to a given center position, this center position is computed relative
        // to the coordinate space of the scroll view. Thus, to compute our center position from the top left position, we
        // need to first move the top left position up and to the left, and then add half the width and height of the content
        // area (including obscured insets).
        topLeft.x -= _obscuredInsets.left;
        topLeft.y -= _obscuredInsets.top;
    }

    WebCore::FloatPoint newCenter = CGPointMake(topLeft.x + CGRectGetWidth(self.bounds) / 2, topLeft.y + CGRectGetHeight(self.bounds) / 2);

    if (scale != currentScale) {
        _page->willStartUserTriggeredZooming();

        // Copy the original scale forward when moving between fields.
        auto& zoomState = _perProcessState.zoomToRevealFocusedElementState;
        double scaleBeforeZooming = zoomState && WebKit::scalesAreEssentiallyEqual(zoomState->zoomedScale, currentScale) ? zoomState->scaleBeforeZooming : currentScale;
        zoomState = ZoomToRevealFocusedElementState { scaleBeforeZooming, scale };
    }

    LOG_WITH_STREAM(VisibleRects, stream << "_zoomToFocusRect: zooming to " << newCenter << " scale:" << scale);

    // The newCenter has been computed in the new scale, but _zoomToCenter expected the center to be in the original scale.
    newCenter.scale(1 / scale);
    [self _zoomToCenter:newCenter atScale:scale animated:YES honorScrollability:NO];
}

- (double)_initialScaleFactor
{
    return _perProcessState.initialScaleFactor;
}

// If the page performs a same-document navigation and the focused element is blurred (in either order, e.g. after submitting a
// login form in a single-page app), the zoom from revealing the focused element should be reset like it would for a real navigation.
- (void)_zoomOutAfterNavigatingAwayFromFocusedElementIfNeeded
{
    auto& zoomState = _perProcessState.zoomToRevealFocusedElementState;
    if (!zoomState || !zoomState->didSameDocumentNavigationSinceZooming || [_contentView isFocusingElement])
        return;

    auto state = *std::exchange(zoomState, std::nullopt);

    // If the zoom has changed since revealing focus, don't reset it.
    if (!WebKit::scalesAreEssentiallyEqual(contentZoomScale(self), state.zoomedScale))
        return;

    double targetScale = clampTo<double>(state.scaleBeforeZooming, [_scrollView minimumZoomScale], [_scrollView maximumZoomScale]);
    auto bounds = [_scrollView bounds];
    WebCore::FloatPoint center = [_scrollView convertPoint:CGPointMake(CGRectGetMidX(bounds), CGRectGetMidY(bounds)) toView:_contentView.get()];

    LOG_WITH_STREAM(VisibleRects, stream << "_zoomOutAfterNavigatingAwayFromFocusedElementIfNeeded: zooming from " << state.zoomedScale << " to " << targetScale);

    [self _zoomToCenter:center atScale:targetScale animated:YES honorScrollability:YES];
}

- (void)_didBlurFocusedElement
{
    [self _zoomOutAfterNavigatingAwayFromFocusedElementIfNeeded];
}

- (double)_contentZoomScale
{
    return contentZoomScale(self);
}

- (double)_targetContentZoomScaleForRect:(const WebCore::FloatRect&)targetRect currentScale:(double)currentScale fitEntireRect:(BOOL)fitEntireRect minimumScale:(double)minimumScale maximumScale:(double)maximumScale
{
    WebCore::FloatSize unobscuredContentSize([self _contentRectForUserInteraction].size);
    double horizontalScale = unobscuredContentSize.width() * currentScale / targetRect.width();
    double verticalScale = unobscuredContentSize.height() * currentScale / targetRect.height();

    horizontalScale = std::min(std::max(horizontalScale, minimumScale), maximumScale);
    verticalScale = std::min(std::max(verticalScale, minimumScale), maximumScale);

    return fitEntireRect ? std::min(horizontalScale, verticalScale) : horizontalScale;
}

- (BOOL)_zoomToRect:(WebCore::FloatRect)targetRect withOrigin:(WebCore::FloatPoint)origin fitEntireRect:(BOOL)fitEntireRect minimumScale:(double)minimumScale maximumScale:(double)maximumScale minimumScrollDistance:(float)minimumScrollDistance
{
    const float maximumScaleFactorDeltaForPanScroll = 0.02;

    _perProcessState.zoomToRevealFocusedElementState = std::nullopt;

    double currentScale = contentZoomScale(self);
    double targetScale = [self _targetContentZoomScaleForRect:targetRect currentScale:currentScale fitEntireRect:fitEntireRect minimumScale:minimumScale maximumScale:maximumScale];

    if (std::abs(targetScale - currentScale) < maximumScaleFactorDeltaForPanScroll) {
        if ([self _scrollToRect:targetRect origin:origin minimumScrollDistance:minimumScrollDistance])
            return true;
    } else if (targetScale != currentScale) {
        [self _zoomToRect:targetRect atScale:targetScale origin:origin animated:YES];
        return true;
    }

    return false;
}

- (void)_updateLastKnownWindowSizeAndOrientation
{
    RetainPtr scene = [self.window windowScene];
    RetainPtr geometry = [scene effectiveGeometry];
    _lastKnownWindowSizeAndOrientation = {
#if HAVE(UI_WINDOW_SCENE_GEOMETRY_COORDINATE_SPACE)
        [geometry coordinateSpace].bounds.size,
#else
        [scene coordinateSpace].bounds.size,
#endif
        [geometry interfaceOrientation]
    };
}

- (void)didMoveToWindow
{
    if (!_overridesInterfaceOrientation)
        [self _dispatchSetDeviceOrientation:[self _deviceOrientationIgnoringOverrides]];
    [self _dispatchSetOrientationForMediaCapture:[self _deviceOrientationIgnoringOverrides]];
    _page->activityStateDidChange(WebCore::allActivityStates());
    _page->webViewDidMoveToWindow();
    [self _presentLockdownModeAlertIfNeeded];
#if HAVE(UIKIT_RESIZABLE_WINDOWS)
    if (_page->hasRunningProcess() && self.window)
        _page->setIsWindowResizingEnabled(self._isWindowResizingEnabled);
    [self _invalidateResizeAssertions];
#endif
#if HAVE(UI_WINDOW_SCENE_LIVE_RESIZE)
    [self _endLiveResize:NO];
#endif
    [self _updateLastKnownWindowSizeAndOrientation];
}

#if HAVE(UIKIT_RESIZABLE_WINDOWS)

- (BOOL)_isWindowResizingEnabled
{
#if PLATFORM(VISION)
    // This is technically incorrect, but matches longstanding behavior, and avoids layout regressions on visionOS.
    return NO;
#else
    return self.window.windowScene._enhancedWindowingEnabled;
#endif
}

#endif // HAVE(UIKIT_RESIZABLE_WINDOWS)

#if ENABLE(INTERACTION_REGIONS_IN_EVENT_REGION)
- (void)_setInteractionRegionsEnabled:(BOOL)enabled
{
    WKWEBVIEW_RELEASE_LOG("%p -[WKWebView _setInteractionRegionsEnabled] page - %p", self, _page.get());
    if (_page && _page->preferences().interactionRegionsEnabled())
        _page->setInteractionRegionsEnabled(enabled);
}
#endif // ENABLE(INTERACTION_REGIONS_IN_EVENT_REGION)


- (void)_setOpaqueInternal:(BOOL)opaque
{
    [super setOpaque:opaque];

    [_contentView setOpaque:opaque];

#if PLATFORM(VISION)
    static BOOL alternateRenderingAvailable = [UIScrollView instancesRespondToSelector:@selector(_setUseVisionAlternateScrollIndicatorRendering:)];
    if (alternateRenderingAvailable)
        [_scrollView _setUseVisionAlternateScrollIndicatorRendering:opaque];
#endif

    if (!_page)
        return;

    std::optional<WebCore::Color> backgroundColor;
    if (!opaque)
        backgroundColor = WebCore::Color(WebCore::Color::transparentBlack);
    _page->setBackgroundColor(backgroundColor);

    [self _updateScrollViewBackground];
}

- (void)setOpaque:(BOOL)opaque
{
    if (opaque == self.opaque)
        return;

    [self _setOpaqueInternal:opaque];
}

- (void)setBackgroundColor:(UIColor *)backgroundColor
{
    [super setBackgroundColor:backgroundColor];
    [_contentView setBackgroundColor:backgroundColor];
    [self _updateScrollViewBackground];
}

- (BOOL)_allowsDoubleTapGestures
{
    if (_fastClickingIsDisabled)
        return YES;

    // If the page is not user scalable, we don't allow double tap gestures.
    if (![_scrollView isZoomEnabled] || [_scrollView minimumZoomScale] >= [_scrollView maximumZoomScale] || WebKit::scalesAreEssentiallyEqual([_scrollView minimumZoomScale], [_scrollView maximumZoomScale]))
        return NO;

    // If the viewport width was not explicit, we allow double tap gestures.
    if (!_perProcessState.viewportMetaTagWidthWasExplicit || _perProcessState.viewportMetaTagCameFromImageDocument)
        return YES;

    // If the page set a viewport width that wasn't the device width, then it was
    // scaled and thus will probably need to zoom.
    if (_perProcessState.viewportMetaTagWidth != WebCore::ViewportArguments::ValueDeviceWidth)
        return YES;

    // At this point, we have a page that asked for width = device-width. However,
    // if the content's width and height were large, we might have had to shrink it.
    // We'll enable double tap zoom whenever we're not at the actual initial scale.
    return !WebKit::scalesAreEssentiallyEqual(contentZoomScale(self), _perProcessState.initialScaleFactor);
}

#pragma mark UIScrollViewDelegate

- (BOOL)usesStandardContentView
{
    return !_customContentView && !_passwordView;
}

- (CGSize)scrollView:(UIScrollView*)scrollView contentSizeForZoomScale:(CGFloat)scale withProposedSize:(CGSize)proposedSize
{
    return roundScrollViewContentSize(*_page, proposedSize);
}

- (UIView *)viewForZoomingInScrollView:(UIScrollView *)scrollView
{
    if (_resizeAnimationView)
        return nil;

    ASSERT(_scrollView == scrollView);
    return self._currentContentView;
}

- (void)scrollViewWillBeginZooming:(UIScrollView *)scrollView withView:(UIView *)view
{
    if (![self usesStandardContentView])
        return;

    if (scrollView.pinchGestureRecognizer.state == UIGestureRecognizerStateBegan) {
        _page->willStartUserTriggeredZooming();
        _perProcessState.zoomToRevealFocusedElementState = std::nullopt;

        [_contentView scrollViewWillStartPanOrPinchGesture];
    }
    [_contentView willStartZoomOrScroll];

    [_contentView cancelPointersForGestureRecognizer:scrollView.pinchGestureRecognizer];
}

- (void)scrollViewWillBeginDragging:(UIScrollView *)scrollView
{
    if (![self usesStandardContentView])
        return;

    if (scrollView.panGestureRecognizer.state == UIGestureRecognizerStateBegan)
        [_contentView scrollViewWillStartPanOrPinchGesture];

    [_contentView willStartZoomOrScroll];

    // FIXME: We will want to detect whether snapping will occur before beginning to drag. See WebPageProxy::didCommitLayerTree.
    ASSERT(scrollView == _scrollView.get());
    if (RefPtr coordinator = downcast<WebKit::RemoteScrollingCoordinatorProxyIOS>(_page->scrollingCoordinatorProxy())) {
        [_scrollView _setDecelerationRateInternal:(coordinator->shouldSetScrollViewDecelerationRateFast()) ? UIScrollViewDecelerationRateFast : UIScrollViewDecelerationRateNormal];
        coordinator->setRootNodeIsInUserScroll(true);

        if (coordinator->scrollingPerformanceTestingEnabled() && _scrollPerfIntervalState == ScrollPerfIntervalState::Inactive) {
            WTFBeginSignpostAlways(nullptr, ScrollingPerformanceTestFingerDownInterval, "isAnimation=YES; currentURL=%" PRIVATE_LOG_STRING, makeUTF8CString(_page->currentURL()));
            _scrollPerfIntervalState = ScrollPerfIntervalState::FingerDown;
            _scrollPerfRubberbandingNotified = NO;
        }
    }
}

- (void)_didFinishScrolling:(UIScrollView *)scrollView
{
    if (scrollView != _scrollView.get())
        return;

    if (![self usesStandardContentView])
        return;

#if ENABLE(OVERLAY_REGIONS_IN_EVENT_REGION)
    _isScrollingWithOverlayRegion = NO;
#endif

#if ENABLE(GAZE_GLOW_FOR_INTERACTION_REGIONS)
    if (RefPtr drawingArea = dynamicDowncast<WebKit::RemoteLayerTreeDrawingAreaProxy>(_page->drawingArea()))
        drawingArea->updateDeferredInteractionRegions();
#endif

    [self _scheduleVisibleContentRectUpdate];
    [_contentView didFinishScrolling];

#if ENABLE(ACCESSIBILITY_LOCAL_FRAME)
    // After scrolling completes, recompute the screen position for each frame
    // so accessibility clients get up-to-date screen coordinates.
    _page->scheduleAccessibilityFrameGeometryUpdate();
#endif

    if (RefPtr coordinator = downcast<WebKit::RemoteScrollingCoordinatorProxyIOS>(_page->scrollingCoordinatorProxy())) {
        coordinator->setRootNodeIsInUserScroll(false);

        auto scrollOffset = [self _scrollOffsetAdjustedForObscuredInset:scrollView.contentOffset];
        coordinator->updateSnapIndicesForMainFrameOffset(scrollOffset, contentZoomScale(self));
    }
}

- (void)scrollViewWillEndDragging:(UIScrollView *)scrollView withVelocity:(CGPoint)velocity targetContentOffset:(inout CGPoint *)targetContentOffset
{
    // Work around <rdar://problem/16374753> by avoiding deceleration while
    // zooming. We'll animate to the right place once the zoom finishes.
    if ([scrollView isZooming])
        *targetContentOffset = [scrollView contentOffset];
    else {
        auto axesToPreventMomentumScrolling = dynamic_objc_cast<WKBaseScrollView>(scrollView).axesToPreventMomentumScrolling;
        if ([_contentView preventsPanningInXAxis] || (axesToPreventMomentumScrolling & UIAxisHorizontal))
            targetContentOffset->x = scrollView.contentOffset.x;
        if ([_contentView preventsPanningInYAxis] || (axesToPreventMomentumScrolling & UIAxisVertical))
            targetContentOffset->y = scrollView.contentOffset.y;
    }

    if (RefPtr coordinator = downcast<WebKit::RemoteScrollingCoordinatorProxyIOS>(_page->scrollingCoordinatorProxy())) {
        UIEdgeInsets obscuredInsets;
        id<WKUIDelegatePrivate> uiDelegatePrivate = static_cast<id <WKUIDelegatePrivate>>([self UIDelegate]);
        if ([uiDelegatePrivate respondsToSelector:@selector(_webView:finalObscuredInsetsForScrollView:withVelocity:targetContentOffset:)])
            obscuredInsets = [uiDelegatePrivate _webView:self finalObscuredInsetsForScrollView:scrollView withVelocity:velocity targetContentOffset:targetContentOffset];
        else
            obscuredInsets = [self _computedObscuredInset];

        // FIXME: Here, we're finding the maximum horizontal/vertical scroll offsets. There's probably a better way to do this.
        CGSize maxContentOffset = CGSizeMake(scrollView.contentSize.width + obscuredInsets.right - scrollView.bounds.size.width, scrollView.contentSize.height + obscuredInsets.bottom - scrollView.bounds.size.height);
        CGSize maxScrollOffset = CGSizeMake(maxContentOffset.width + obscuredInsets.left, maxContentOffset.height + obscuredInsets.top);

        auto zoomScale = contentZoomScale(self);

        // Add insets.
        auto adjustedOffset = [self _scrollOffset:*targetContentOffset adjustedForObscuredInsets:obscuredInsets];
        auto currentOffset = [self _scrollOffset:scrollView.contentOffset adjustedForObscuredInsets:obscuredInsets];
        auto adjustedScrollOffset = coordinator->adjustTargetScrollOffsetForSnapping(maxScrollOffset, zoomScale, velocity, currentOffset, adjustedOffset);

        // Subtract insets.
        *targetContentOffset = [self _contentOffset:adjustedScrollOffset adjustedForObscuredInsets:obscuredInsets];
    }
}

- (void)scrollViewDidEndDragging:(UIScrollView *)scrollView willDecelerate:(BOOL)decelerate
{
    if (RefPtr coordinator = downcast<WebKit::RemoteScrollingCoordinatorProxyIOS>(_page->scrollingCoordinatorProxy())) {
        if (coordinator->scrollingPerformanceTestingEnabled()) {
            if (_scrollPerfIntervalState == ScrollPerfIntervalState::FingerDown) {
                WTFEndSignpostAlways(nullptr, ScrollingPerformanceTestFingerDownInterval, "isAnimation=YES;");
                _scrollPerfIntervalState = ScrollPerfIntervalState::Inactive;
            }
            if (decelerate && _scrollPerfIntervalState == ScrollPerfIntervalState::Inactive) {
                WTFBeginSignpostAlways(nullptr, ScrollingPerformanceTestMomentumInterval, "isAnimation=YES; currentURL=%" PRIVATE_LOG_STRING, makeUTF8CString(_page->currentURL()));
                _scrollPerfIntervalState = ScrollPerfIntervalState::Momentum;
            }
        }
    }

    // If we're decelerating, scroll offset will be updated when scrollViewDidFinishDecelerating: is called.
    if (!decelerate)
        [self _didFinishScrolling:scrollView];
}

- (void)scrollViewDidEndDecelerating:(UIScrollView *)scrollView
{
    if (RefPtr coordinator = downcast<WebKit::RemoteScrollingCoordinatorProxyIOS>(_page->scrollingCoordinatorProxy())) {
        if (coordinator->scrollingPerformanceTestingEnabled()) {
            if (_scrollPerfIntervalState == ScrollPerfIntervalState::Momentum) {
                WTFEndSignpostAlways(nullptr, ScrollingPerformanceTestMomentumInterval, "isAnimation=YES;");
                _scrollPerfIntervalState = ScrollPerfIntervalState::Inactive;
            }
        }
    }

    [self _didFinishScrolling:scrollView];
}

- (void)scrollViewDidScrollToTop:(UIScrollView *)scrollView
{
    [self _didFinishScrolling:scrollView];
}

#if HAVE(UISCROLLVIEW_ASYNCHRONOUS_SCROLL_EVENT_HANDLING)

#if !USE(BROWSERENGINEKIT)

- (void)_scrollView:(WKScrollView *)scrollView asynchronouslyHandleScrollEvent:(WKBEScrollViewScrollUpdate *)scrollEvent completion:(void (^)(BOOL handled))completion
{
    [self scrollView:scrollView handleScrollUpdate:scrollEvent completion:completion];
}

#endif // !USE(BROWSERENGINEKIT)

- (void)scrollView:(WKBaseScrollView *)scrollView handleScrollUpdate:(WKBEScrollViewScrollUpdate *)update completion:(void (^)(BOOL handled))completion
{
    if (_pointerTouchCompatibilitySimulator->handleScrollUpdate(scrollView, update))
        return completion(YES);

    BOOL isHandledByDefault = [self, update] -> BOOL {
        RetainPtr hitView = [_scrollView hitTest:[update locationInView:_scrollView.get()] withEvent:nil];
        return ![_contentView _hasEnclosingScrollView:hitView.get() matchingCriteria:[](UIScrollView *scroller) {
            return scroller.scrollEnabled;
        }];
    }();

#if ENABLE(OVERLAY_REGIONS_IN_EVENT_REGION)
    if (update._scrollDeviceCategory == _UIScrollDeviceCategoryOverlayScroll) {
        _isScrollingWithOverlayRegion = YES;
        completion(isHandledByDefault);
        return;
    }
    _isScrollingWithOverlayRegion = NO;
#endif

#if !USE(BROWSERENGINEKIT)
    if (update.phase == UIScrollPhaseMayBegin) {
        completion(isHandledByDefault);
        return;
    }
#endif

    if (update.phase == WKBEScrollViewScrollUpdatePhaseBegan) {
        _currentScrollGestureState = std::nullopt;
        _wheelEventCountInCurrentScrollGesture = 0;
    }

    WebCore::IntPoint scrollLocation = WebCore::roundedIntPoint([update locationInView:_contentView.get()]);
    auto eventListeners = WebKit::eventListenerTypesAtPoint(_contentView.get(), scrollLocation);
    bool hasWheelHandlers = eventListeners.contains(WebCore::EventListenerRegionType::Wheel);
    if (!hasWheelHandlers) {
        completion(isHandledByDefault);
        return;
    }

    // Scroll events with zero delta are not dispatched to the page, so cannot be
    // cancelled, so we can short-circuit them here.
    // We make an exception for end-phase events, similar to the logic in
    // EventHandler::handleWheelEventInAppropriateEnclosingBox.
    if (WebKit::WebIOSEventFactory::translationInView(update, _contentView.get()).isZero() && update.phase != WKBEScrollViewScrollUpdatePhaseEnded) {
        completion(isHandledByDefault);
        return;
    }

    bool hasActiveWheelHandlers = eventListeners.contains(WebCore::EventListenerRegionType::NonPassiveWheel);
    bool isCancelable = hasActiveWheelHandlers && (!_currentScrollGestureState || _currentScrollGestureState == WebCore::WheelScrollGestureState::Blocking);

    std::optional<WebKit::WebWheelEvent::Phase> overridePhase;
    // The first event with non-zero delta in a given gesture should be considered the
    // "Began" event in the WebCore sense (e.g. for deciding cancelability). Note that
    // this may not be a WKBEScrollViewScrollUpdatePhaseBegin event, nor even necessarily the first WKBEScrollViewScrollUpdatePhaseChanged event.
    if (!_wheelEventCountInCurrentScrollGesture)
        overridePhase = WebKit::WebWheelEvent::Phase::Began;
    Ref event = WebKit::WebWheelEvent::create(WebKit::WebIOSEventFactory::createWebWheelEvent(update, _contentView.get(), overridePhase));

    _wheelEventCountInCurrentScrollGesture++;
    _page->handleWheelEventWithoutScrolling(WTF::move(event), [weakSelf = WeakObjCPtr<WKWebView>(self), strongCompletion = makeBlockPtr(completion), isCancelable, isHandledByDefault](bool defaultPrevented) {
        RetainPtr strongSelf = weakSelf.get();
        if (!strongSelf) {
            if (isCancelable)
                strongCompletion(isHandledByDefault);
            return;
        }

        if (isCancelable) {
            if (!strongSelf->_currentScrollGestureState)
                strongSelf->_currentScrollGestureState = defaultPrevented ? WebCore::WheelScrollGestureState::Blocking : WebCore::WheelScrollGestureState::NonBlocking;
            strongCompletion(isHandledByDefault || defaultPrevented);
        }
    });

    if (!isCancelable)
        completion(isHandledByDefault);
}

#endif // HAVE(UISCROLLVIEW_ASYNCHRONOUS_SCROLL_EVENT_HANDLING)

#if ENABLE(CONTENT_INSET_BACKGROUND_FILL)

- (void)_reinsertTopFixedColorExtensionViewIfNeeded
{
    RetainPtr topColorExtensionView = _fixedColorExtensionViews.at(WebCore::BoxSide::Top);
    if (!topColorExtensionView || [topColorExtensionView isHidden])
        return;

    std::optional<NSInteger> topColorExtensionViewIndex;
    std::optional<NSInteger> contentViewIndex;

    NSInteger index = 0;
    for (UIView *subview in [_scrollView subviews]) {
        if (subview == topColorExtensionView)
            topColorExtensionViewIndex = index;
        else if (subview == _contentView)
            contentViewIndex = index;

        if (topColorExtensionViewIndex && contentViewIndex)
            break;

        index++;
    }

    if (!topColorExtensionViewIndex)
        return;

    if (contentViewIndex && *topColorExtensionViewIndex < *contentViewIndex)
        [_scrollView insertSubview:topColorExtensionView.get() aboveSubview:_contentView.get()];

    if (RetainPtr refreshControl = [_scrollView refreshControl]; refreshControl && [_scrollView _wk_isScrolledBeyondTopExtent])
        [_scrollView insertSubview:refreshControl aboveSubview:topColorExtensionView];

    for (auto side : { WebCore::BoxSide::Left, WebCore::BoxSide::Right }) {
        RetainPtr sideColorExtensionView = _fixedColorExtensionViews.at(side);
        if (sideColorExtensionView && [sideColorExtensionView superview] == [topColorExtensionView superview])
            [_scrollView insertSubview:sideColorExtensionView belowSubview:topColorExtensionView];
    }
}

- (void)_updateNeedsTopScrollPocketDueToVisibleContentInset
{
    if (!std::exchange(_shouldUpdateNeedsTopScrollPocketDueToVisibleContentInset, NO))
        return;

    BOOL value = [&] -> BOOL {
        if ([_scrollView adjustedContentInset].top <= self._computedObscuredInset.top + CGFLOAT_EPSILON)
            return NO;

        if ([_scrollView _wk_isScrolledBeyondTopExtent])
            return NO;

        if ([_scrollView _usesHardTopScrollEdgeEffect])
            return NO;

        return [_scrollView contentOffset].y < 0;
    }();

    if (_needsTopScrollPocketDueToVisibleContentInset == value)
        return;

    _needsTopScrollPocketDueToVisibleContentInset = value;

    [self _updateHiddenScrollPocketEdges];
    [self _updateTopScrollPocketCaptureColor];
}

- (BOOL)_shouldHideTopScrollPocket
{
    if (_reasonsToHideTopScrollPocket)
        return YES;

    if (_needsTopScrollPocketDueToVisibleContentInset)
        return NO;

    if ([_scrollView _usesHardTopScrollEdgeEffect])
        return NO;

    return [self _hasVisibleColorExtensionView:WebCore::BoxSide::Top];
}

#endif // ENABLE(CONTENT_INSET_BACKGROUND_FILL)

- (void)scrollViewDidChangeAdjustedContentInset:(UIScrollView *)scrollView
{
#if ENABLE(CONTENT_INSET_BACKGROUND_FILL)
    _shouldUpdateNeedsTopScrollPocketDueToVisibleContentInset = YES;
#endif

#if !PLATFORM(WATCHOS)
    if (!self._shouldDeferGeometryUpdates && !_overriddenLayoutParameters)
        [self _dispatchSetViewLayoutSize:[self activeViewLayoutSize:self.bounds]];
#endif
}

- (void)scrollViewDidScroll:(UIScrollView *)scrollView
{
    if (scrollView == _scrollView) {
        [_scrollView updateInteractiveScrollVelocity];
#if ENABLE(CONTENT_INSET_BACKGROUND_FILL)
        [self _updateFixedColorExtensionViewFrames];
        [self _reinsertTopFixedColorExtensionViewIfNeeded];
        _shouldUpdateNeedsTopScrollPocketDueToVisibleContentInset = YES;
#endif
    }

#if HAVE(UIFINDINTERACTION)
    [self _updateFindOverlayPosition];
#endif

    [self _scheduleVisibleContentRectUpdateAfterScrollInView:scrollView];

    if (WebKit::RemoteLayerTreeScrollingPerformanceData* scrollPerfData = _page->scrollingPerformanceData())
        scrollPerfData->didScroll([self visibleRectInViewCoordinates]);

    if (_scrollPerfIntervalState != ScrollPerfIntervalState::Inactive) {
        if ([scrollView _wk_isScrolledBeyondExtents]) {
            if (_scrollPerfIntervalState == ScrollPerfIntervalState::FingerDown)
                WTFEndSignpostAlways(nullptr, ScrollingPerformanceTestFingerDownInterval, "isAnimation=YES;");
            else
                WTFEndSignpostAlways(nullptr, ScrollingPerformanceTestMomentumInterval, "isAnimation=YES;");
            _scrollPerfIntervalState = ScrollPerfIntervalState::Inactive;
            if (!_scrollPerfRubberbandingNotified) {
                notify_post("com.apple.safari.scrollingperformancetest.rubberbanding");
                _scrollPerfRubberbandingNotified = YES;
            }
        }
    }

    [_contentView updateSelection];

#if ENABLE(PDF_PAGE_NUMBER_INDICATOR)
    [self _updatePDFPageNumberIndicatorIfNeeded];
#endif
}

- (void)scrollViewDidZoom:(UIScrollView *)scrollView
{
    [self _updateScrollViewBackground];
    [self _scheduleVisibleContentRectUpdateAfterScrollInView:scrollView];

#if ENABLE(HORIZONTAL_BANNER_VIEW_OVERLAYS)
    if ([self _shouldAdjustColorExtensionsForHorizontalBannerViewOverlays])
        [self _updateFixedColorExtensionViewFrames];
#endif

#if ENABLE(MODEL_PROCESS)
    [_contentView _setTransform3DForModelViews:[scrollView zoomScale]];
#endif
}

- (void)scrollViewDidEndZooming:(UIScrollView *)scrollView withView:(UIView *)view atScale:(CGFloat)scale
{
    ASSERT(scrollView == _scrollView);

    // FIXME: remove when rdar://problem/36065495 is fixed.
    // When rotating with two fingers down, UIScrollView can set a bogus content view position.
    // "Center" is top left because we set the anchorPoint to 0,0.
    [_contentView setCenter:self.bounds.origin];

    [self _scheduleVisibleContentRectUpdateAfterScrollInView:scrollView];
    [_contentView didZoomToScale:scale];

    _page->didEndUserTriggeredZooming();
}

- (void)scrollViewDidEndScrollingAnimation:(UIScrollView *)scrollView
{
    // Replacing a running scroll animation ends it, but scrolling goes on with the new animation.
    if (_isReplacingScrollAnimation)
        return;

    [self _didFinishScrolling:scrollView];
}

- (void)_scrollViewDidInterruptDecelerating:(UIScrollView *)scrollView
{
    if (_scrollPerfIntervalState == ScrollPerfIntervalState::Momentum) {
        WTFEndSignpostAlways(nullptr, ScrollingPerformanceTestMomentumInterval, "isAnimation=YES;");
        _scrollPerfIntervalState = ScrollPerfIntervalState::Inactive;
    }

    if (![self usesStandardContentView])
        return;

    _historicalKinematicData.clear();
    [self _scheduleVisibleContentRectUpdateAfterScrollInView:scrollView];
}

#pragma mark end UIScrollViewDelegate

- (CGRect)_visibleRectInEnclosingView:(UIView *)enclosingView
{
    if (!enclosingView)
        return self.bounds;

    CGRect exposedRect = [enclosingView convertRect:enclosingView.bounds toView:self];
    return CGRectIntersectsRect(exposedRect, self.bounds) ? CGRectIntersection(exposedRect, self.bounds) : CGRectZero;
}

- (CGRect)_visibleContentRect
{
    if (_perProcessState.frozenVisibleContentRect)
        return _perProcessState.frozenVisibleContentRect.value();

    CGRect visibleRectInContentCoordinates = [self convertRect:self.bounds toView:_contentView.get()];

    if (UIView *enclosingView = [self _enclosingViewForExposedRectComputation]) {
        CGRect viewVisibleRect = [self _visibleRectInEnclosingView:enclosingView];
        CGRect viewVisibleContentRect = [self convertRect:viewVisibleRect toView:_contentView.get()];
        visibleRectInContentCoordinates = CGRectIntersection(visibleRectInContentCoordinates, viewVisibleContentRect);
    }

    return visibleRectInContentCoordinates;
}

// Called when some ancestor UIScrollView scrolls.
- (void)_didScroll
{
    [self _scheduleVisibleContentRectUpdateAfterScrollInView:[self _scroller]];

    const NSTimeInterval ScrollingEndedTimerInterval = 0.032;
    if (!_enclosingScrollViewScrollTimer) {
        _enclosingScrollViewScrollTimer = adoptNS([[NSTimer alloc] initWithFireDate:[NSDate dateWithTimeIntervalSinceNow:ScrollingEndedTimerInterval]
            interval:0 target:self selector:@selector(_enclosingScrollerScrollingEnded:) userInfo:nil repeats:YES]);
        [[NSRunLoop mainRunLoop] addTimer:_enclosingScrollViewScrollTimer.get() forMode:NSDefaultRunLoopMode];
    }
    _didScrollSinceLastTimerFire = YES;
}

- (void)_enclosingScrollerScrollingEnded:(NSTimer *)timer
{
    if (_didScrollSinceLastTimerFire) {
        _didScrollSinceLastTimerFire = NO;
        return;
    }

    [self _scheduleVisibleContentRectUpdate];
    [_enclosingScrollViewScrollTimer invalidate];
    _enclosingScrollViewScrollTimer = nil;
}

- (UIEdgeInsets)_scrollViewSystemContentInset
{
    // It's not safe to access the scroll view's safeAreaInsets or _systemContentInset from
    // inside our layoutSubviews implementation, because they aren't updated until afterwards.
    // Instead, depend on the fact that the UIScrollView and WKWebView are in the same coordinate
    // space, and map the WKWebView's own insets into the scroll view manually.
    return WebKit::addEdgeInsets([_scrollView _contentScrollInset], self.safeAreaInsets, [_scrollView _edgesApplyingSafeAreaInsetsToContentInset]);
}

- (WebCore::FloatSize)activeViewLayoutSize:(const CGRect&)bounds
{
    if (_overriddenLayoutParameters)
        return WebCore::FloatSize(_overriddenLayoutParameters->viewLayoutSize);

    auto layoutInsets = self._scrollViewSystemContentInset;
    if (_automaticallyAdjustsViewLayoutSizesWithObscuredInset)
        layoutInsets = WebKit::maxEdgeInsets(layoutInsets, self._obscuredInsets);

    return WebCore::FloatSize { UIEdgeInsetsInsetRect(bounds, layoutInsets).size };
}

- (WebCore::FloatSize)_sizeResizedByInteractiveWidget:(WebCore::FloatSize)size
{
    if (_perProcessState.viewportMetaTagInteractiveWidget != WebCore::InteractiveWidgetValue::ResizesContent)
        return size;

    CGRect keyboardInView = [self convertRect:[self _inputViewBoundsForViewportCalculations] fromView:nil];
    if (CGRectIsEmpty(keyboardInView))
        return size;

    CGFloat maxHeight = CGRectGetMinY(keyboardInView) - [self _computedObscuredInset].top;
    size.setHeight(std::max<float>(0, std::min<float>(size.height(), maxHeight)));
    return size;
}

- (void)_dispatchSetViewLayoutSize:(WebCore::FloatSize)viewLayoutSize
{
    if (!_page)
        return;

    viewLayoutSize = [self _sizeResizedByInteractiveWidget:viewLayoutSize];

    auto newMinimumEffectiveDeviceWidth = _page->minimumEffectiveDeviceWidth();
    if (_perProcessState.lastSentViewLayoutSize && CGSizeEqualToSize(_perProcessState.lastSentViewLayoutSize.value(), viewLayoutSize) && _perProcessState.lastSentMinimumEffectiveDeviceWidth && _perProcessState.lastSentMinimumEffectiveDeviceWidth == newMinimumEffectiveDeviceWidth)
        return;

    LOG_WITH_STREAM(VisibleRects, stream << "-[WKWebView " << _page->identifier() << " _dispatchSetViewLayoutSize:] " << viewLayoutSize << " contentZoomScale " << contentZoomScale(self));
    _page->setViewportConfigurationViewLayoutSize(viewLayoutSize, _page->layoutSizeScaleFactorFromClient(), newMinimumEffectiveDeviceWidth);
    _perProcessState.lastSentViewLayoutSize = viewLayoutSize;
    _perProcessState.lastSentMinimumEffectiveDeviceWidth = newMinimumEffectiveDeviceWidth;
}

- (void)_dispatchSetMinimumUnobscuredSize:(WebCore::FloatSize)minimumUnobscuredSize
{
    if (!_page)
        return;

    _page->setMinimumUnobscuredSize([self _sizeResizedByInteractiveWidget:minimumUnobscuredSize]);
}

- (void)_dispatchSetMaximumUnobscuredSize:(WebCore::FloatSize)maximumUnobscuredSize
{
    if (!_page)
        return;

    _page->setMaximumUnobscuredSize([self _sizeResizedByInteractiveWidget:maximumUnobscuredSize]);
}

- (void)_dispatchSetDefaultUnobscuredSize:(WebCore::FloatSize)defaultUnobscuredSize
{
    if (!_page)
        return;

    _page->setDefaultUnobscuredSize([self _sizeResizedByInteractiveWidget:defaultUnobscuredSize]);
}

- (void)_dispatchSetActiveUnobscuredSizes
{
    if (_overriddenLayoutParameters) {
        [self _dispatchSetMinimumUnobscuredSize:WebCore::FloatSize(_overriddenLayoutParameters->minimumUnobscuredSize)];
        [self _dispatchSetDefaultUnobscuredSize:WebCore::FloatSize(_overriddenLayoutParameters->maximumUnobscuredSize)];
        [self _dispatchSetMaximumUnobscuredSize:WebCore::FloatSize(_overriddenLayoutParameters->maximumUnobscuredSize)];
        return;
    }

    [self _dispatchSetDefaultUnobscuredSize:WebCore::FloatSize(self.bounds.size)];
    [self _recalculateViewportSizesWithMinimumViewportInset:_minimumViewportInset maximumViewportInset:_maximumViewportInset throwOnInvalidInput:NO];
}

- (void)_dispatchSetDeviceOrientation:(WebCore::IntDegrees)deviceOrientation
{
    if (_perProcessState.lastSentDeviceOrientation && _perProcessState.lastSentDeviceOrientation.value() == deviceOrientation)
        return;

    _page->setDeviceOrientation(deviceOrientation);
    _perProcessState.lastSentDeviceOrientation = deviceOrientation;
}

- (void)_dispatchSetOrientationForMediaCapture:(WebCore::IntDegrees)orientationForMediaCapture
{
    // orientation=0 maps to both UIInterfaceOrientationPortrait and UIInterfaceOrientationUnknown.
    // When windowScene is nil the view has no valid scene (e.g. during initialisation before being
    // added to a window), so 0 means Unknown, not Portrait. Dispatching it would broadcast to all
    // GPU process connections and corrupt the orientation of any running camera source on other pages.
    // didMoveToWindow will send the correct orientation once the view is placed in a scene.
    if (!orientationForMediaCapture && !self.window.windowScene)
        return;

    if (_perProcessState.lastSentOrientationForMediaCapture && _perProcessState.lastSentOrientationForMediaCapture.value() == orientationForMediaCapture)
        return;

    _page->setOrientationForMediaCapture(orientationForMediaCapture);
    _perProcessState.lastSentOrientationForMediaCapture = orientationForMediaCapture;
}

- (BOOL)_updateScrollViewContentInsetsIfNecessary
{
#if PLATFORM(WATCHOS)
    return [_scrollView _setContentScrollInsetInternal:WebKit::addEdgeInsets(UIEdgeInsetsZero, self._contentInsetsFromSystemMinimumLayoutMargins, self._edgesWithinSafeArea)];
#else
    // The scroll view can only apply the safe area to all of its edges or to none of them, so when only some of the
    // edges are within the safe area, apply it to those edges here instead.
    auto edges = self._edgesWithinSafeArea;
    if (edges == UIRectEdgeAll || [_scrollView _contentInsetAdjustmentBehaviorWasExternallyOverridden])
        edges = UIRectEdgeNone;
    return [_scrollView _setContentScrollInsetInternal:WebKit::addEdgeInsets(UIEdgeInsetsZero, self.safeAreaInsets, edges)];
#endif
}

#if HAVE(UI_WINDOW_SCENE_LIVE_RESIZE)

- (BOOL)_canBeginAutomaticLiveResize
{
    if (!_page)
        return false;

    if (!protect(_page->preferences())->automaticLiveResizeEnabled())
        return false;

    if (![self usesStandardContentView])
        return false;

    if (!self.window)
        return false;

    if (CGRectIsEmpty(self.bounds))
        return false;

    return true;
}

- (void)_beginAutomaticLiveResizeIfNeeded
{
    if (![self _canBeginAutomaticLiveResize])
        return;

    if (_perProcessState.dynamicViewportUpdateMode != WebKit::DynamicViewportUpdateMode::NotResizing)
        return;

    [self _rescheduleEndLiveResizeTimer];

#if ENABLE(RESPONSIVE_LIVE_RESIZE_UPDATE)
    if (_perProcessState.transactionIDForEndLiveResize || _perProcessState.waitingForEndLiveResizePresentationUpdate)
        return;
#endif

    if (_perProcessState.liveResizeParameters)
        return;

    [self _beginLiveResize];
}

#if ENABLE(RESPONSIVE_LIVE_RESIZE_UPDATE)
// FIXME: https://bugs.webkit.org/show_bug.cgi?id=313522
static Seconds liveResizeMinimumTimeBetweenResizes()
{
    static Seconds minimumTime = 0.75_s;
    static std::once_flag onceFlag;
    std::call_once(onceFlag, [] {
        if (auto defaultTime = [[NSUserDefaults standardUserDefaults] doubleForKey:@"WebKitLiveResizeMinimumTimeBetweenResizes"])
            minimumTime = Seconds { defaultTime };
    });
    return minimumTime;
}

// FIXME: https://bugs.webkit.org/show_bug.cgi?id=313522
static CGFloat liveResizeMinimumWidthDifference()
{
    static CGFloat minimumWidth = 10;
    static std::once_flag onceFlag;
    std::call_once(onceFlag, [] {
        if (auto defaultWidth = [[NSUserDefaults standardUserDefaults] doubleForKey:@"WebKitLiveResizeMinimumWidthDifference"])
            minimumWidth = defaultWidth;
    });
    return minimumWidth;
}

- (BOOL)_shouldForceEndLiveResize
{
    if (_perProcessState.lastResizeTimestamp) {
        NSTimeInterval timeSinceLastUpdate = [[NSDate now] timeIntervalSinceDate:_perProcessState.lastResizeTimestamp];
        if (timeSinceLastUpdate < liveResizeMinimumTimeBetweenResizes().seconds())
            return NO;
    } else {
        [self _initializeResponsiveResizeState];
        return NO;
    }

    if (_perProcessState.lastResizedViewWidth) {
        CGFloat widthDifference = std::abs(self.bounds.size.width - _perProcessState.lastResizedViewWidth.value());
        if (widthDifference < liveResizeMinimumWidthDifference())
            return NO;
    }

    return YES;
}

- (void)_resetResponsiveResizeState
{
    _perProcessState.lastResizeTimestamp = nullptr;
    _perProcessState.lastResizedViewWidth = std::nullopt;
}

- (void)_initializeResponsiveResizeState
{
    _perProcessState.lastResizeTimestamp = [NSDate now];
    _perProcessState.lastResizedViewWidth = self.bounds.size.width;
}
#endif // ENABLE(RESPONSIVE_LIVE_RESIZE_UPDATE)

- (void)_rescheduleEndLiveResizeTimer
{
    [_endLiveResizeTimer invalidate];

    auto endLiveResizeHysteresis = 500_ms;
    BOOL didForceEndLiveResize = NO;
#if ENABLE(RESPONSIVE_LIVE_RESIZE_UPDATE)
    if ([self _shouldForceEndLiveResize]
#if ENABLE(FULLSCREEN_API)
        && ![_fullScreenWindowController isFullScreen]
#endif
    ) {
        endLiveResizeHysteresis = 0_ms;
        didForceEndLiveResize = YES;
    }
#endif

    _endLiveResizeTimer = [NSTimer
        scheduledTimerWithTimeInterval:endLiveResizeHysteresis.seconds()
        repeats:NO
        block:makeBlockPtr([didForceEndLiveResize, weakSelf = WeakObjCPtr<WKWebView>(self)](NSTimer *) {
            RetainPtr strongSelf = weakSelf.get();
            if (!strongSelf)
                return;

            [strongSelf _endLiveResize:didForceEndLiveResize];
#if ENABLE(RESPONSIVE_LIVE_RESIZE_UPDATE)
            if (!didForceEndLiveResize)
                [strongSelf _resetResponsiveResizeState];
#else
            UNUSED_PARAM(didForceEndLiveResize);
#endif
        }).get()];
}

- (void)_updateLiveResizeTransform
{
    CGFloat scale = self.bounds.size.width / _perProcessState.liveResizeParameters->viewWidth;
    CGAffineTransform transform = CGAffineTransformMakeScale(scale, scale);

    CGPoint newContentOffset = [self _contentOffsetAdjustedForObscuredInset:CGPointMake(_perProcessState.liveResizeParameters->initialScrollOffset.x * scale, _perProcessState.liveResizeParameters->initialScrollOffset.y * scale)];
    CGPoint currentContentOffset = [_scrollView contentOffset];

    transform.tx = currentContentOffset.x - newContentOffset.x;
    transform.ty = currentContentOffset.y - newContentOffset.y;

    [_resizeAnimationView setTransform:transform];

#if ENABLE(RESPONSIVE_LIVE_RESIZE_UPDATE)
    if (_perProcessState.resizeAnimationViewIsUpdating && _liveResizeSnapshotState) {
        _perProcessState.resizeAnimationViewIsUpdating = NO;
        auto snapshotTransactionID = _liveResizeSnapshotState->first;
        [self _doAfterNextPresentationUpdate:makeBlockPtr([weakSelf = WeakObjCPtr<WKWebView>(self), snapshotTransactionID] {
            RetainPtr strongSelf = weakSelf.get();
            if (!strongSelf || !strongSelf->_liveResizeSnapshotState || strongSelf->_liveResizeSnapshotState->first != snapshotTransactionID)
                return;
            [strongSelf _removeLiveSnapshotState];
        }).get()];
    }
#endif

#if HAVE(LIQUID_GLASS)
    [self _updateFixedColorExtensionViewFrames];
#endif
}

#if ENABLE(RESPONSIVE_LIVE_RESIZE_UPDATE)
- (void)_updateLiveSnapshotTransform
{
    CGFloat snapshotScale = self.bounds.size.width / _liveResizeSnapshotState->second.initialWidth;
    [_liveResizeSnapshotState->second.snapshotView setTransform:CGAffineTransformMakeScale(snapshotScale, snapshotScale)];
}

- (void)_removeLiveSnapshotState
{
    [_liveResizeSnapshotState->second.snapshotView removeFromSuperview];
    _liveResizeSnapshotState = std::nullopt;
}
#endif

#endif // HAVE(UI_WINDOW_SCENE_LIVE_RESIZE)

- (void)_frameOrBoundsWillChange
{
    if (!_page)
        return;

#if HAVE(UI_WINDOW_SCENE_LIVE_RESIZE)
    auto [sizeBeforeUpdate, orientationBeforeUpdate] = _lastKnownWindowSizeAndOrientation;
    [self _updateLastKnownWindowSizeAndOrientation];

    auto [sizeAfterUpdate, orientationAfterUpdate] = _lastKnownWindowSizeAndOrientation;
    auto shouldScheduleAutomaticLiveResize = [&] {
        if (sizeBeforeUpdate.width == sizeAfterUpdate.width)
            return NO;

        if (orientationBeforeUpdate != orientationAfterUpdate)
            return NO;

        return YES;
    };

    if (shouldScheduleAutomaticLiveResize())
        [self _beginAutomaticLiveResizeIfNeeded];
#endif // HAVE(UI_WINDOW_SCENE_LIVE_RESIZE)
}

- (void)_updateDrawingAreaSize
{
    BOOL sizeChanged = NO;
    if (_page) {
        if (RefPtr drawingArea = _page->drawingArea())
            sizeChanged = drawingArea->setSize(WebCore::IntSize(self.bounds.size));
    }

    if (sizeChanged && [self usesStandardContentView])
        [_contentView setSizeChangedSinceLastVisibleContentRectUpdate:YES];
}

- (void)_frameOrBoundsMayHaveChanged
{
    if (!_page)
        return;

    CGRect bounds = self.bounds;
    [_scrollView setFrame:bounds];

#if HAVE(UIFINDINTERACTION)
    [self _updateFindOverlayPosition];
#endif

#if HAVE(UI_WINDOW_SCENE_LIVE_RESIZE)
    if (_perProcessState.liveResizeParameters)
        [self _updateLiveResizeTransform];
#endif

#if ENABLE(RESPONSIVE_LIVE_RESIZE_UPDATE)
    if (_liveResizeSnapshotState)
        [self _updateLiveSnapshotTransform];
#endif

    if (!self._shouldDeferGeometryUpdates
#if ENABLE(RESPONSIVE_LIVE_RESIZE_UPDATE)
        && !_perProcessState.transactionIDForEndLiveResize && !_perProcessState.waitingForEndLiveResizePresentationUpdate
#endif
    ) {
        if (!_overriddenLayoutParameters) {
            [self _dispatchSetViewLayoutSize:[self activeViewLayoutSize:self.bounds]];
            [self _dispatchSetDefaultUnobscuredSize:WebCore::FloatSize(bounds.size)];
        }

        [self _recalculateViewportSizesWithMinimumViewportInset:_minimumViewportInset maximumViewportInset:_maximumViewportInset throwOnInvalidInput:NO];

        [self _updateDrawingAreaSize];
    }

    [_customContentView web_setMinimumSize:bounds.size];
    [self _scheduleVisibleContentRectUpdate];

#if ENABLE(PAGE_LOAD_OBSERVER)
    [self _updatePageLoadObserverState];
#endif
}

#if HAVE(UIKIT_RESIZABLE_WINDOWS)

- (void)_acquireResizeAssertionForReason:(NSString *)reason
{
    if (_page && protect(_page->preferences())->automaticLiveResizeEnabled())
        return;

    UIWindowScene *windowScene = self.window.windowScene;
    if (!windowScene)
        return;

    if (_resizeAssertions.isEmpty()) {
        auto didInvalidateResizeAssertions = Box<bool>::create(false);

        [self _doAfterNextVisibleContentRectUpdate:makeBlockPtr([weakSelf = WeakObjCPtr<WKWebView>(self), didInvalidateResizeAssertions] {
            auto strongSelf = weakSelf.get();
            if (!strongSelf)
                return;

            if (*didInvalidateResizeAssertions)
                return;

            [strongSelf _invalidateResizeAssertions];

            *didInvalidateResizeAssertions = true;
        }).get()];

        RunLoop::mainSingleton().dispatchAfter(1_s, [weakSelf = WeakObjCPtr<WKWebView>(self), didInvalidateResizeAssertions] {
            if (*didInvalidateResizeAssertions)
                return;

            auto strongSelf = weakSelf.get();
            if (!strongSelf)
                return;

            WKWEBVIEW_RELEASE_LOG("WKWebView %p next visible content rect update took too long; clearing resize assertions", strongSelf.get());
            [strongSelf _invalidateResizeAssertions];

            *didInvalidateResizeAssertions = true;
        });
    }

    _resizeAssertions.append(retainPtr([windowScene _holdLiveResizeSnapshotForReason:reason]));
}

- (void)_invalidateResizeAssertions
{
    for (auto resizeAssertion : std::exchange(_resizeAssertions, { }))
        [resizeAssertion _invalidate];
}

#endif // HAVE(UIKIT_RESIZABLE_WINDOWS)

- (CGRect)_inputViewBoundsForViewportCalculations
{
    if (_perProcessState.viewportMetaTagInteractiveWidget == WebCore::InteractiveWidgetValue::OverlaysContent)
        return CGRectZero;
    return _inputViewBoundsInWindow;
}

- (WebCore::InteractiveWidgetValue)_viewportMetaTagInteractiveWidget
{
    return _perProcessState.viewportMetaTagInteractiveWidget;
}

// Unobscured content rect where the user can interact. When the keyboard is up, this should be the area above or below the keyboard, wherever there is enough space.
- (CGRect)_contentRectForUserInteraction
{
    // FIXME: handle split keyboard.
    UIEdgeInsets obscuredInsets = _obscuredInsets;
    obscuredInsets.bottom = std::max(_obscuredInsets.bottom, _inputViewBoundsInWindow.size.height);
    CGRect unobscuredRect = UIEdgeInsetsInsetRect(self.bounds, obscuredInsets);
    return [self convertRect:unobscuredRect toView:self._currentContentView];
}

- (WKBaseScrollView *)_scrollViewInternal
{
    return _scrollView.get();
}

// Ideally UIScrollView would expose this for us: <rdar://problem/21394567>.
- (BOOL)_scrollViewIsRubberBanding:(UIScrollView *)scrollView
{
    float deviceScaleFactor = _page->deviceScaleFactor();

    CGPoint contentOffset = [scrollView contentOffset];
    CGPoint boundedOffset = contentOffsetBoundedInValidRange(scrollView, contentOffset);
    return !pointsEqualInDevicePixels(contentOffset, boundedOffset, deviceScaleFactor);
}

- (BOOL)_scrollViewIsRubberBandingForRefreshControl
{
    if (![_scrollView refreshControl])
        return NO;

    CGPoint contentOffset = [_scrollView contentOffset];
    UIEdgeInsets contentInsets = [_scrollView adjustedContentInset];
    return contentOffset.y < -contentInsets.top && [self _scrollViewIsRubberBanding:_scrollView.get()];
}

// FIXME: Likely we can remove this special case for watchOS.
#if !PLATFORM(WATCHOS)
- (void)safeAreaInsetsDidChange
{
    [super safeAreaInsetsDidChange];

    [self _updateScrollViewContentInsetsIfNecessary];
    [self _scheduleVisibleContentRectUpdate];
    [_warningView setContentInset:[self _computedObscuredInsetForWarningView]];
}
#endif

- (void)_scheduleVisibleContentRectUpdate
{
    // For visible rect updates not associated with a specific UIScrollView, just consider our own scroller.
    [self _scheduleVisibleContentRectUpdateAfterScrollInView:_scrollView.get()];
}

- (void)_scheduleForcedVisibleContentRectUpdate
{
    _alwaysSendNextVisibleContentRectUpdate = YES;
    [self _cancelPendingVisibleContentRectUpdateTimer];
    [self _scheduleVisibleContentRectUpdate];
}

- (void)_cancelPendingVisibleContentRectUpdateTimer
{
    if (!_pendingInteractiveObscuredInsetsChangeTimer)
        return;

    _pendingInteractiveObscuredInsetsChangeTimer->stop();
    _pendingInteractiveObscuredInsetsChangeTimer = nullptr;
}

- (void)_scheduleVisibleContentRectUpdateWithDelay:(Seconds)delay
{
    if (_pendingInteractiveObscuredInsetsChangeTimer && _pendingInteractiveObscuredInsetsChangeTimer->isActive())
        return;

    _perProcessState.didDeferUpdateVisibleContentRectsForAnyReason = YES;
    _pendingInteractiveObscuredInsetsChangeTimer = RunLoop::mainSingleton().scheduleTimer(delay, [retainedSelf = retainPtr(self)] {
        retainedSelf->_pendingInteractiveObscuredInsetsChangeTimer = nullptr;
        [retainedSelf _scheduleVisibleContentRectUpdate];
    });
}

- (BOOL)_isInStableState:(UIScrollView *)scrollView
{
    return [self _viewStabilityState:scrollView].isEmpty();
}

- (OptionSet<WebKit::ViewStabilityFlag>)_viewStabilityState:(UIScrollView *)scrollView
{
    OptionSet<WebKit::ViewStabilityFlag> stabilityFlags;

    if (scrollView.isDragging || scrollView.isZooming)
        stabilityFlags.add(WebKit::ViewStabilityFlag::ScrollViewInteracting);
    if (scrollView.isDecelerating || scrollView._wk_isZoomAnimating || scrollView._wk_isScrollAnimating || scrollView.isZoomBouncing)
        stabilityFlags.add(WebKit::ViewStabilityFlag::ScrollViewAnimatedScrollOrZoom);

#if ENABLE(OVERLAY_REGIONS_IN_EVENT_REGION)
    if (_isScrollingWithOverlayRegion)
        stabilityFlags.add(WebKit::ViewStabilityFlag::ScrollViewAnimatedScrollOrZoom);
#endif

    if (scrollView == _scrollView.get() && _isChangingObscuredInsetsInteractively)
        stabilityFlags.add(WebKit::ViewStabilityFlag::ChangingObscuredInsetsInteractively);

    if ([self _scrollViewIsRubberBanding:scrollView])
        stabilityFlags.add(WebKit::ViewStabilityFlag::ScrollViewRubberBanding);

    if (NSNumber *stableOverride = self._stableStateOverride) {
        if (stableOverride.boolValue)
            stabilityFlags = { };
        else
            stabilityFlags.add(WebKit::ViewStabilityFlag::UnstableForTesting);
    }

    return stabilityFlags;
}

- (void)_addUpdateVisibleContentRectPreCommitHandler
{
    auto retainedSelf = retainPtr(self);
    [CATransaction addCommitHandler:[retainedSelf] {
        WKWebView *webView = retainedSelf.get();
        if (![webView _isValid]) {
            WKWEBVIEW_RELEASE_LOG("In CATransaction preCommitHandler, WKWebView %p is invalid", webView);
            return;
        }

        @try {
            [webView _updateVisibleContentRects];
        } @catch (NSException *exception) {
            WKWEBVIEW_RELEASE_LOG("In CATransaction preCommitHandler, -[WKWebView %p _updateVisibleContentRects] threw an exception", webView);
        }
        webView->_perProcessState.hasScheduledVisibleRectUpdate = NO;
    } forPhase:kCATransactionPhasePreCommit];
}

- (void)_scheduleVisibleContentRectUpdateAfterScrollInView:(UIScrollView *)scrollView
{
    _viewStabilityWhenVisibleContentRectUpdateScheduled = [self _viewStabilityState:scrollView];

    if (_perProcessState.hasScheduledVisibleRectUpdate) {
        auto timeNow = MonotonicTime::now();
        if ((timeNow - _timeOfRequestForVisibleContentRectUpdate) > delayBeforeNoVisibleContentsRectsLogging) {
            WKWEBVIEW_RELEASE_LOG("-[WKWebView %p _scheduleVisibleContentRectUpdateAfterScrollInView]: hasScheduledVisibleRectUpdate is true but haven't updated visible content rects for %.2fs (last update was %.2fs ago) - valid %d",
                self, (timeNow - _timeOfRequestForVisibleContentRectUpdate).value(), (timeNow - _timeOfLastVisibleContentRectUpdate).value(), [self _isValid]);
        }
        return;
    }

    _perProcessState.hasScheduledVisibleRectUpdate = YES;
    _timeOfRequestForVisibleContentRectUpdate = MonotonicTime::now();

    CATransactionPhase transactionPhase = [CATransaction currentPhase];
    if (transactionPhase == kCATransactionPhaseNull || transactionPhase == kCATransactionPhasePreLayout) {
        [self _addUpdateVisibleContentRectPreCommitHandler];
        return;
    }

    RunLoop::mainSingleton().dispatch([retainedSelf = retainPtr(self)] {
        WKWebView *webView = retainedSelf.get();
        if (![webView _isValid])
            return;
        [webView _addUpdateVisibleContentRectPreCommitHandler];
    });
}

static bool scrollViewCanScroll(UIScrollView *scrollView)
{
    if (!scrollView)
        return NO;

    UIEdgeInsets contentInset = scrollView.contentInset;
    CGSize contentSize = scrollView.contentSize;
    CGSize boundsSize = scrollView.bounds.size;

    return (contentSize.width + contentInset.left + contentInset.right) > boundsSize.width
        || (contentSize.height + contentInset.top + contentInset.bottom) > boundsSize.height;
}

- (CGRect)_contentBoundsExtendedForRubberbandingWithScale:(CGFloat)scaleFactor
{
    CGPoint contentOffset = [_scrollView contentOffset];
    CGPoint boundedOffset = contentOffsetBoundedInValidRange(_scrollView.get(), contentOffset);

    CGFloat horizontalRubberbandAmountInContentCoordinates = (contentOffset.x - boundedOffset.x) / scaleFactor;
    CGFloat verticalRubberbandAmountInContentCoordinates = (contentOffset.y - boundedOffset.y) / scaleFactor;

    CGRect extendedBounds = [_contentView bounds];

    if (horizontalRubberbandAmountInContentCoordinates < 0) {
        extendedBounds.origin.x += horizontalRubberbandAmountInContentCoordinates;
        extendedBounds.size.width -= horizontalRubberbandAmountInContentCoordinates;
    } else if (horizontalRubberbandAmountInContentCoordinates > 0)
        extendedBounds.size.width += horizontalRubberbandAmountInContentCoordinates;

    if (verticalRubberbandAmountInContentCoordinates < 0) {
        extendedBounds.origin.y += verticalRubberbandAmountInContentCoordinates;
        extendedBounds.size.height -= verticalRubberbandAmountInContentCoordinates;
    } else if (verticalRubberbandAmountInContentCoordinates > 0)
        extendedBounds.size.height += verticalRubberbandAmountInContentCoordinates;

    return extendedBounds;
}

- (UIEdgeInsets)currentlyVisibleContentInsetsWithScale:(CGFloat)scaleFactor obscuredInsets:(UIEdgeInsets)obscuredInsets
{
    // The following logic computes the extent to which the bottom, top, left and right content insets are visible.
    auto scrollViewInsets = [_scrollView contentInset];
    auto scrollViewBounds = [_scrollView bounds];
    auto scrollViewContentSize = [_scrollView contentSize];
    auto scrollViewOriginIncludingInset = UIEdgeInsetsInsetRect(scrollViewBounds, obscuredInsets).origin;
    auto maximumVerticalScrollExtentWithoutRevealingBottomContentInset = scrollViewContentSize.height - CGRectGetHeight(scrollViewBounds);
    auto maximumHorizontalScrollExtentWithoutRevealingRightContentInset = scrollViewContentSize.width - CGRectGetWidth(scrollViewBounds);
    auto contentInsets = UIEdgeInsetsZero;

    if (scrollViewInsets.left > 0 && scrollViewOriginIncludingInset.x < 0)
        contentInsets.left = std::min(-scrollViewOriginIncludingInset.x, scrollViewInsets.left) / scaleFactor;

    if (scrollViewInsets.top > 0 && scrollViewOriginIncludingInset.y < 0)
        contentInsets.top = std::min(-scrollViewOriginIncludingInset.y, scrollViewInsets.top) / scaleFactor;

    if (scrollViewInsets.right > 0 && scrollViewOriginIncludingInset.x > maximumHorizontalScrollExtentWithoutRevealingRightContentInset)
        contentInsets.right = std::min(scrollViewOriginIncludingInset.x - maximumHorizontalScrollExtentWithoutRevealingRightContentInset, scrollViewInsets.right) / scaleFactor;

    if (scrollViewInsets.bottom > 0 && scrollViewOriginIncludingInset.y > maximumVerticalScrollExtentWithoutRevealingBottomContentInset)
        contentInsets.bottom = std::min(scrollViewOriginIncludingInset.y - maximumVerticalScrollExtentWithoutRevealingBottomContentInset, scrollViewInsets.bottom) / scaleFactor;

    return contentInsets;
}

- (BOOL)_shouldDeferGeometryUpdates
{
    return _perProcessState.liveResizeParameters || _perProcessState.dynamicViewportUpdateMode != WebKit::DynamicViewportUpdateMode::NotResizing || _perProcessState.isAnimatingFullScreenExit;
}

- (BOOL)_isChangingPageScale
{
    return [_scrollView isZooming] || [_scrollView isZoomBouncing] || [_scrollView _wk_isZoomAnimating];
}

- (std::optional<WebKit::VisibleContentRectUpdateInfo>)_createVisibleContentRectUpdate
{
    RefPtr drawingArea = _page->drawingArea();
    if (!drawingArea)
        return std::nullopt;

    if (![self usesStandardContentView])
        return std::nullopt;

    auto viewStability = _viewStabilityWhenVisibleContentRectUpdateScheduled;

    CGRect visibleRectInContentCoordinates = [self _visibleContentRect];

    UIEdgeInsets computedContentInsetUnadjustedForKeyboard = [self _computedObscuredInset];
    if (!_haveSetObscuredInsets)
        computedContentInsetUnadjustedForKeyboard.bottom -= _totalScrollViewBottomInsetAdjustmentForKeyboard;

    CGFloat scaleFactor = contentZoomScale(self);
    CGRect unobscuredRect = UIEdgeInsetsInsetRect(self.bounds, computedContentInsetUnadjustedForKeyboard);
    WebCore::FloatRect unobscuredRectInContentCoordinates = WebCore::FloatRect(_perProcessState.frozenUnobscuredContentRect ? _perProcessState.frozenUnobscuredContentRect.value() : [self convertRect:unobscuredRect toView:_contentView.get()]);
    if (![_contentView sizeChangedSinceLastVisibleContentRectUpdate])
        unobscuredRectInContentCoordinates.intersect([self _contentBoundsExtendedForRubberbandingWithScale:scaleFactor]);

    auto contentInsets = [self currentlyVisibleContentInsetsWithScale:scaleFactor obscuredInsets:computedContentInsetUnadjustedForKeyboard];

    if (viewStability.isEmpty()) {
        RefPtr coordinator = downcast<WebKit::RemoteScrollingCoordinatorProxyIOS>(_page->scrollingCoordinatorProxy());
        if (coordinator && coordinator->hasActiveSnapPoint()) {
            CGPoint currentScrollOffset = [self _scrollOffsetAdjustedForObscuredInset:[_scrollView contentOffset]];
            CGPoint snappedScrollOffset = coordinator->scrollOffsetSnappedToNearestSnapPoint(currentScrollOffset, scaleFactor);

            if (!CGPointEqualToPoint(snappedScrollOffset, currentScrollOffset)) {
                LOG_WITH_STREAM(Scrolling, stream << "_createVisibleContentRectUpdate: scroll snap adjusted scroll offset from " << currentScrollOffset << " to " << snappedScrollOffset);
                CGPoint snappedContentOffset = [self _contentOffsetAdjustedForObscuredInset:snappedScrollOffset];
                RetainPtr<WKScrollView> strongScrollView = _scrollView;
                RunLoop::mainSingleton().dispatch([strongScrollView, snappedContentOffset] {
                    [strongScrollView setContentOffset:snappedContentOffset animated:NO];
                });
            }
        }
    }

    auto timestamp = MonotonicTime::now();
    WebCore::VelocityData velocityData;
    bool inStableState = viewStability.isEmpty();
    if (!inStableState)
        velocityData = _historicalKinematicData.velocityForNewData(visibleRectInContentCoordinates.origin, scaleFactor, timestamp);
    else {
        _historicalKinematicData.clear();
        velocityData = { 0, 0, 0, timestamp };
    }

    CGRect unobscuredContentRectRespectingInputViewBounds = [_contentView _computeUnobscuredContentRectRespectingInputViewBounds:unobscuredRectInContentCoordinates inputViewBounds:[self _inputViewBoundsForViewportCalculations]];
    WebCore::FloatRect fixedPositionRectForLayout = _page->computeLayoutViewportRect(unobscuredRectInContentCoordinates, unobscuredContentRectRespectingInputViewBounds, _page->layoutViewportRect(), scaleFactor, WebCore::LayoutViewportConstraint::ConstrainedToDocumentRect);

    return { {
        visibleRectInContentCoordinates,
        unobscuredRectInContentCoordinates,
        WebKit::floatBoxExtent(contentInsets),
        unobscuredRect,
        unobscuredContentRectRespectingInputViewBounds,
        fixedPositionRectForLayout,
        WebKit::floatBoxExtent(_obscuredInsets),
        WebKit::floatBoxExtent([self _unobscuredSafeAreaInsetForWebContent]),
        scaleFactor,
        viewStability,
        !![_contentView sizeChangedSinceLastVisibleContentRectUpdate],
        !!_allowsViewportShrinkToFit,
        scrollViewCanScroll([self _scroller]),
        !!_needsScrollend,
        velocityData,
        downcast<WebKit::RemoteLayerTreeDrawingAreaProxy>(*drawingArea).lastCommittedMainFrameLayerTreeTransactionID()
    } };
}

- (void)_updateVisibleContentRects
{
    if (![self usesStandardContentView]) {
        [_passwordView setFrame:self.bounds];
        [_customContentView web_computedContentInsetDidChange];
        _perProcessState.didDeferUpdateVisibleContentRectsForAnyReason = YES;
        WKWEBVIEW_RELEASE_LOG("%p (pageProxyID=%llu) -[WKWebView _updateVisibleContentRects:] - usesStandardContentView is NO, bailing", self, _page->identifier().toUInt64());
        return;
    }

    auto timeNow = MonotonicTime::now();
    if (_timeOfFirstVisibleContentRectUpdateWithPendingCommit) {
        auto timeSinceFirstRequestWithPendingCommit = timeNow - *_timeOfFirstVisibleContentRectUpdateWithPendingCommit;
        if (timeSinceFirstRequestWithPendingCommit > delayBeforeNoCommitsLogging)
            WKWEBVIEW_RELEASE_LOG("%p (pageProxyID=%llu) -[WKWebView _updateVisibleContentRects:] - have not received a commit %.2fs after visible content rect update; lastTransactionID %llu", self, _page->identifier().toUInt64(), timeSinceFirstRequestWithPendingCommit.value(), _perProcessState.lastTransactionID ? _perProcessState.lastTransactionID->object().toUInt64() : 0);
    }

    if (_perProcessState.invokingUIScrollViewDelegateCallback) {
        _perProcessState.didDeferUpdateVisibleContentRectsForUIScrollViewDelegateCallback = YES;
        _perProcessState.didDeferUpdateVisibleContentRectsForAnyReason = YES;
        WKWEBVIEW_RELEASE_LOG("%p (pageProxyID=%llu) -[WKWebView _updateVisibleContentRects:] - _invokingUIScrollViewDelegateCallback is YES, bailing", self, _page->identifier().toUInt64());
        return;
    }

    if (!CGRectIsEmpty(_perProcessState.animatedResizeOldBounds))
        [self _cancelAnimatedResize];

    if (self._shouldDeferGeometryUpdates
        || (_perProcessState.resetViewStateAfterTransactionID && ![_contentView sizeChangedSinceLastVisibleContentRectUpdate])
        || [_scrollView isZoomBouncing]
        || _perProcessState.currentlyAdjustingScrollViewInsetsForKeyboard) {
        _perProcessState.didDeferUpdateVisibleContentRectsForAnyReason = YES;
        _perProcessState.didDeferUpdateVisibleContentRectsForUnstableScrollView = YES;
        WKWEBVIEW_RELEASE_LOG("%p (pageProxyID=%llu) -[WKWebView _updateVisibleContentRects:] - scroll view state is non-stable, bailing (shouldDeferGeometryUpdates %d, dynamicViewportUpdateMode %d, resetViewStateAfterTransactionID %llu, sizeChangedSinceLastVisibleContentRectUpdate %d, [_scrollView isZoomBouncing] %d, currentlyAdjustingScrollViewInsetsForKeyboard %d)", self, _page->identifier().toUInt64(), self._shouldDeferGeometryUpdates, std::to_underlying(_perProcessState.dynamicViewportUpdateMode), _perProcessState.resetViewStateAfterTransactionID ? _perProcessState.resetViewStateAfterTransactionID->object().toUInt64() : 0, [_contentView sizeChangedSinceLastVisibleContentRectUpdate], [_scrollView isZoomBouncing], _perProcessState.currentlyAdjustingScrollViewInsetsForKeyboard);
        return;
    }

    // If we're changing obscured insets interactively we want to throttle visible content rect updates to save power.
    // But we must send them anyway if there are unaccelerated scroll-driven animations as they need the visible content rect
    // updates every frame in order to avoid jitter.
    if (_isChangingObscuredInsetsInteractively && !_perProcessState.hasMainThreadScrollDrivenAnimations) {
        auto timeSinceLastUpdate = timeNow - _timeOfLastVisibleContentRectUpdate;
        if (timeSinceLastUpdate < delayBeforeUpdatingVisibleContentRectsWhenChangingObscuredInsetsInteractively) {
            auto delay = delayBeforeUpdatingVisibleContentRectsWhenChangingObscuredInsetsInteractively - timeSinceLastUpdate;
            [self _scheduleVisibleContentRectUpdateWithDelay:delay];

            // Reposition fixed/sticky layers even though the full update to WebContent is throttled.
            // Without taking this step, fixed or sticky elements will freeze in position and then visibly jump when WebContent updates.
            [self _updateViewportRelativeLayersOutOfBand];
            return;
        }
    }

    [self _updateScrollViewContentInsetsIfNecessary];

    auto visibleContentRectUpdateInfo = [self _createVisibleContentRectUpdate];
    if (!visibleContentRectUpdateInfo)
        return;

    if (_perProcessState.didDeferUpdateVisibleContentRectsForAnyReason)
        WKWEBVIEW_RELEASE_LOG("%p (pageProxyID=%llu) -[WKWebView _updateVisibleContentRects:] - performing first visible content rect update after deferring updates", self, _page->identifier().toUInt64());

    _perProcessState.didDeferUpdateVisibleContentRectsForUIScrollViewDelegateCallback = NO;
    _perProcessState.didDeferUpdateVisibleContentRectsForUnstableScrollView = NO;
    _perProcessState.didDeferUpdateVisibleContentRectsForAnyReason = NO;

    [_contentView didUpdateVisibleRect:*visibleContentRectUpdateInfo sendEvenIfUnchanged:_alwaysSendNextVisibleContentRectUpdate];
    [self _drawingAreaVisibleRectDidChange];

    while (!_visibleContentRectUpdateCallbacks.isEmpty()) {
        auto callback = _visibleContentRectUpdateCallbacks.takeLast();
        callback();
    }

#if ENABLE(PDF_PAGE_NUMBER_INDICATOR)
    [self _updatePDFPageNumberIndicatorIfNeeded];
#endif

    if ((timeNow - _timeOfRequestForVisibleContentRectUpdate) > delayBeforeNoVisibleContentsRectsLogging)
        WKWEBVIEW_RELEASE_LOG("%p -[WKWebView _updateVisibleContentRects:] finally ran %.2fs after being scheduled", self, (timeNow - _timeOfRequestForVisibleContentRectUpdate).value());

    _alwaysSendNextVisibleContentRectUpdate = NO;
    _timeOfLastVisibleContentRectUpdate = timeNow;
    if (!_timeOfFirstVisibleContentRectUpdateWithPendingCommit)
        _timeOfFirstVisibleContentRectUpdateWithPendingCommit = timeNow;
}

- (void)_updateViewportRelativeLayersOutOfBand
{
    // Reposition fixed/sticky layers even when visible content rect updates are deferred.
    [self _updateScrollViewContentInsetsIfNecessary];
    if (auto info = [self _createVisibleContentRectUpdate]) {
        _page->updateVisibleContentRectsLocally(*info);
        auto layoutViewport = _page->unconstrainedLayoutViewportRect();
        _page->adjustLayersForLayoutViewport(_page->unobscuredContentRect().location(), layoutViewport, _page->displayedContentScale());
        [_contentView updateFixedClippingView:layoutViewport];
        [self _drawingAreaVisibleRectDidChange];
    }
}

- (void)_didStartProvisionalLoadForMainFrame
{
    if (_gestureController)
        protect(_gestureController)->didStartProvisionalLoadForMainFrame();
}

static WebCore::FloatSize activeMinimumUnobscuredSize(WKWebView *webView, const CGRect& bounds)
{
    if (!webView->_overriddenLayoutParameters)
        return WebCore::FloatSize(bounds.size);

    return WebCore::FloatSize(webView->_overriddenLayoutParameters->minimumUnobscuredSize);
}

static WebCore::FloatSize activeMaximumUnobscuredSize(WKWebView *webView, const CGRect& bounds)
{
    if (!webView->_overriddenLayoutParameters)
        return WebCore::FloatSize(bounds.size);

    return WebCore::FloatSize(webView->_overriddenLayoutParameters->maximumUnobscuredSize);
}

static WebCore::IntDegrees activeOrientation(WKWebView *webView)
{
    return webView->_overridesInterfaceOrientation ? deviceOrientationForUIInterfaceOrientation(webView->_interfaceOrientationOverride) : webView->_page->deviceOrientation();
}

- (void)_ensureResizeAnimationView
{
    if (_resizeAnimationView)
        return;

#if ENABLE(RESPONSIVE_LIVE_RESIZE_UPDATE)
    if (_liveResizeSnapshotState)
        _perProcessState.resizeAnimationViewIsUpdating = YES;
#endif

    NSUInteger indexOfContentView = [[_scrollView subviews] indexOfObject:_contentView.get()];
    _resizeAnimationView = adoptNS([[UIView alloc] init]);
    [_resizeAnimationView layer].name = @"ResizeAnimation";
    [_scrollView insertSubview:_resizeAnimationView.get() atIndex:indexOfContentView];
    [_resizeAnimationView addSubview:_contentView.get()];
    [_resizeAnimationView addSubview:[_contentView unscaledView]];
}

- (void)_destroyResizeAnimationView
{
    if (!_resizeAnimationView)
        return;

    NSUInteger indexOfResizeAnimationView = [[_scrollView subviews] indexOfObject:_resizeAnimationView.get()];
    [_scrollView insertSubview:_contentView.get() atIndex:indexOfResizeAnimationView];
    [_scrollView insertSubview:[_contentView unscaledView] atIndex:indexOfResizeAnimationView + 1];
    [_resizeAnimationView removeFromSuperview];
    _resizeAnimationView = nil;
}

- (void)_cancelAnimatedResize
{
    WKWEBVIEW_RELEASE_LOG("%p (pageProxyID=%llu) -[WKWebView _cancelAnimatedResize] dynamicViewportUpdateMode %d", self, _page->identifier().toUInt64(), std::to_underlying(_perProcessState.dynamicViewportUpdateMode));

    _perProcessState.animatedResizeRemoteFramePresentationTimeoutTimer = nullptr;

    if (_perProcessState.dynamicViewportUpdateMode == WebKit::DynamicViewportUpdateMode::NotResizing)
        return;

    if (!_customContentView) {
        [self _destroyResizeAnimationView];

        [_contentView setHidden:NO];
        _resizeAnimationTransformAdjustments = CATransform3DIdentity;
    }

    _perProcessState.dynamicViewportUpdateMode = WebKit::DynamicViewportUpdateMode::NotResizing;
    _perProcessState.animatedResizeOldBounds = { };
    _perProcessState.waitingForCommitAfterAnimatedResize = NO;
    _perProcessState.waitingForEndAnimatedResize = NO;
    ++_currentDynamicViewportSizeUpdateID;
    [self _scheduleVisibleContentRectUpdate];
}

- (void)_didCompleteAnimatedResize
{
    if (_perProcessState.dynamicViewportUpdateMode == WebKit::DynamicViewportUpdateMode::NotResizing)
        return;

    [_contentView setHidden:NO];

    if (!_resizeAnimationView) {
        // Paranoia. If _resizeAnimationView is null we'll end up setting a zero scale on the content view.
        WKWEBVIEW_RELEASE_LOG("%p -[WKWebView _didCompleteAnimatedResize:] - _resizeAnimationView is nil", self);
        [self _cancelAnimatedResize];
        return;
    }

    WKWEBVIEW_RELEASE_LOG("%p (pageProxyID=%llu) -[WKWebView _didCompleteAnimatedResize]", self, _page->identifier().toUInt64());

    NSUInteger indexOfResizeAnimationView = [[_scrollView subviews] indexOfObject:_resizeAnimationView.get()];
    [_scrollView insertSubview:_contentView.get() atIndex:indexOfResizeAnimationView];
    [_scrollView insertSubview:[_contentView unscaledView] atIndex:indexOfResizeAnimationView + 1];

    CALayer *contentLayer = [_contentView layer];
    CGFloat adjustmentScale = _resizeAnimationTransformAdjustments.m11;
    contentLayer.sublayerTransform = CATransform3DIdentity;

    CGFloat animatingScaleTarget = [[_resizeAnimationView layer] transform].m11;
    CATransform3D contentLayerTransform = contentLayer.transform;
    CGFloat currentScale = [[_resizeAnimationView layer] transform].m11 * contentLayerTransform.m11;

    // We cannot use [UIScrollView setZoomScale:] directly because the UIScrollView delegate would get a callback with
    // an invalid contentOffset. The real content offset is only set below.
    // Since there is no public API for setting both the zoomScale and the contentOffset, we set the zoomScale manually
    // on the zoom layer and then only change the contentOffset.
    CGFloat adjustedScale = adjustmentScale * currentScale;
    contentLayerTransform.m11 = adjustedScale;
    contentLayerTransform.m22 = adjustedScale;
    contentLayer.transform = contentLayerTransform;

    CGPoint currentScrollOffset = [_scrollView contentOffset];
    double horizontalScrollAdjustment = _resizeAnimationTransformAdjustments.m41 * animatingScaleTarget;
    double verticalScrollAdjustment = _resizeAnimationTransformAdjustments.m42 * animatingScaleTarget;

    [_scrollView setContentSize:roundScrollViewContentSize(*_page, [_contentView frame].size)];
    [_scrollView setContentOffset:CGPointMake(currentScrollOffset.x - horizontalScrollAdjustment, currentScrollOffset.y - verticalScrollAdjustment)];

    [_resizeAnimationView removeFromSuperview];
    _resizeAnimationView = nil;
    _resizeAnimationTransformAdjustments = CATransform3DIdentity;

    _perProcessState.dynamicViewportUpdateMode = WebKit::DynamicViewportUpdateMode::NotResizing;
    _perProcessState.animatedResizeOldBounds = { };

    [self _didStopDeferringGeometryUpdates];

#if HAVE(LIQUID_GLASS)
    [self _updateFixedColorExtensionViewFrames];
#endif
}

- (void)_didStopDeferringGeometryUpdates
{
    [self _scheduleVisibleContentRectUpdate];

    CGRect newBounds = self.bounds;
    auto newViewLayoutSize = [self activeViewLayoutSize:newBounds];
    auto newMinimumUnobscuredSize = activeMinimumUnobscuredSize(self, newBounds);
    auto newMaximumUnobscuredSize = activeMaximumUnobscuredSize(self, newBounds);
    auto newOrientation = activeOrientation(self);
    auto newMinimumEffectiveDeviceWidth = [self _minimumEffectiveDeviceWidth];

    if (!_perProcessState.lastSentViewLayoutSize || newViewLayoutSize != _perProcessState.lastSentViewLayoutSize.value() || newMinimumEffectiveDeviceWidth != _perProcessState.lastSentMinimumEffectiveDeviceWidth.value())
        [self _dispatchSetViewLayoutSize:newViewLayoutSize];

    if (_overriddenLayoutParameters) {
        [self _dispatchSetMinimumUnobscuredSize:WebCore::FloatSize(newMinimumUnobscuredSize)];
        [self _dispatchSetDefaultUnobscuredSize:WebCore::FloatSize(newMaximumUnobscuredSize)];
        [self _dispatchSetMaximumUnobscuredSize:WebCore::FloatSize(newMaximumUnobscuredSize)];
    }
    [self _recalculateViewportSizesWithMinimumViewportInset:_minimumViewportInset maximumViewportInset:_maximumViewportInset throwOnInvalidInput:NO];

    if (!_perProcessState.lastSentDeviceOrientation || newOrientation != _perProcessState.lastSentDeviceOrientation.value())
        [self _dispatchSetDeviceOrientation:newOrientation];

    [self _updateDrawingAreaSize];

    while (!_callbacksDeferredDuringResize.isEmpty())
        _callbacksDeferredDuringResize.takeLast()();
}

- (void)_didFinishNavigation:(API::Navigation*)navigation
{
    if (_gestureController)
        protect(_gestureController)->didFinishNavigation(navigation);
}

- (void)_didFailNavigation:(API::Navigation*)navigation
{
    if (_gestureController)
        protect(_gestureController)->didFailNavigation(navigation);
}

- (void)_didSameDocumentNavigationForMainFrame:(WebKit::SameDocumentNavigationType)navigationType
{
    [_customContentView web_didSameDocumentNavigation:toAPI(navigationType)];

    if (_gestureController)
        protect(_gestureController)->didSameDocumentNavigationForMainFrame(navigationType);

    if (auto& zoomState = _perProcessState.zoomToRevealFocusedElementState)
        zoomState->didSameDocumentNavigationSinceZooming = true;
    [self _zoomOutAfterNavigatingAwayFromFocusedElementIfNeeded];
}

- (void)_adjustScrollViewForKeyboardCoalescingAdjustmentsIfNeeded:(NSDictionary *)keyboardInfo
{
    auto adjustScrollViewForKeyboardInfo = [](WKWebView *webView, NSDictionary *info) {
        CGFloat bottomInsetBeforeAdjustment = [webView->_scrollView contentInset].bottom;
        SetForScope insetAdjustmentGuard(webView->_perProcessState.currentlyAdjustingScrollViewInsetsForKeyboard, YES);
        [webView->_scrollView _adjustForAutomaticKeyboardInfo:info animated:YES lastAdjustment:&webView->_lastAdjustmentForScroller];
        CGFloat bottomInsetAfterAdjustment = [webView->_scrollView contentInset].bottom;
        // FIXME: This "total bottom content inset adjustment" mechanism hasn't worked since iOS 11, since -_adjustForAutomaticKeyboardInfo:animated:lastAdjustment:
        // no longer sets -[UIScrollView contentInset] for apps linked on or after iOS 11. We should consider removing this logic, since the original bug this was
        // intended to fix, <rdar://problem/23202254>, remains fixed through other means.
        if (bottomInsetBeforeAdjustment != bottomInsetAfterAdjustment)
            webView->_totalScrollViewBottomInsetAdjustmentForKeyboard += bottomInsetAfterAdjustment - bottomInsetBeforeAdjustment;
    };

    bool shouldCoalesceAdjustments = [&] {
        // FIXME: Remove this once rdar://189235007 is addressed.
        if (!WTF::IOSApplication::isNews() || !UIKeyboard.isInHardwareKeyboardMode)
            return false;

        RetainPtr accessoryView = [self inputAccessoryView];
        if (!accessoryView)
            return false;

        return [_contentView _formInputSession].customInputAccessoryView || accessoryView != [_contentView inputAccessoryViewForWebView];
    }();

    if (!shouldCoalesceAdjustments) {
        _pendingKeyboardInfoForScrollViewAdjustment = nullptr;
        adjustScrollViewForKeyboardInfo(self, keyboardInfo);
        return;
    }

    if (_didAdjustScrollViewForKeyboardInCurrentRunLoopIteration) {
        _pendingKeyboardInfoForScrollViewAdjustment = keyboardInfo;
        return;
    }

    _didAdjustScrollViewForKeyboardInCurrentRunLoopIteration = YES;
    RunLoop::mainSingleton().dispatch([weakSelf = WeakObjCPtr<WKWebView>(self), adjustScrollViewForKeyboardInfo] {
        RetainPtr strongSelf = weakSelf.get();
        if (!strongSelf)
            return;

        strongSelf->_didAdjustScrollViewForKeyboardInCurrentRunLoopIteration = NO;
        RetainPtr pendingInfo = std::exchange(strongSelf->_pendingKeyboardInfoForScrollViewAdjustment, nullptr);
        if (!pendingInfo)
            return;

        adjustScrollViewForKeyboardInfo(strongSelf, pendingInfo);
        [strongSelf _scheduleVisibleContentRectUpdate];
    });
    adjustScrollViewForKeyboardInfo(self, keyboardInfo);
}

- (void)_keyboardChangedWithInfo:(NSDictionary *)keyboardInfo adjustScrollView:(BOOL)adjustScrollView
{
    NSValue *endFrameValue = [keyboardInfo objectForKey:UIKeyboardFrameEndUserInfoKey];
    if (!endFrameValue)
        return;

    auto previousInputViewBounds = _inputViewBoundsInWindow;
    BOOL selectionWasVisible = self._selectionRectIsFullyVisibleAndNonEmpty;

    _inputViewBoundsInWindow = ([&] {
        if (UIPeripheralHost.sharedInstance.isUndocked)
            return CGRectZero;

        auto keyboardFrameInScreen = endFrameValue.CGRectValue;
        // The keyboard rect is always in screen coordinates. In the view services case the window does not
        // have the interface orientation rotation transformation; its host does. So, it makes no sense to
        // clip the keyboard rect against its screen.
        if (!self.window._isHostedInAnotherProcess)
            keyboardFrameInScreen = CGRectIntersection(keyboardFrameInScreen, self.window.screen.bounds);

        return [self.window convertRect:keyboardFrameInScreen fromCoordinateSpace:self.window.screen.coordinateSpace];
    })();

    BOOL keyboardShouldOverlayContent = _perProcessState.viewportMetaTagInteractiveWidget == WebCore::InteractiveWidgetValue::OverlaysContent;
    BOOL keyboardShouldResizeContent = _perProcessState.viewportMetaTagInteractiveWidget == WebCore::InteractiveWidgetValue::ResizesContent;

    if (adjustScrollView && !keyboardShouldOverlayContent)
        [self _adjustScrollViewForKeyboardCoalescingAdjustmentsIfNeeded:keyboardInfo];

    if (selectionWasVisible && [_contentView _hasFocusedElement] && !CGRectIsEmpty(previousInputViewBounds) && !CGRectIsEmpty(_inputViewBoundsInWindow) && !CGRectEqualToRect(previousInputViewBounds, _inputViewBoundsInWindow))
        [self _scrollToAndRevealSelectionIfNeeded];

    if (keyboardShouldResizeContent) {
        [self _dispatchSetViewLayoutSize:[self activeViewLayoutSize:self.bounds]];
        [self _dispatchSetActiveUnobscuredSizes];
    }

    [self _scheduleVisibleContentRectUpdate];
}

- (BOOL)_shouldUpdateKeyboardWithInfo:(NSDictionary *)keyboardInfo
{
    if ([_contentView isFocusingElement])
        return YES;

#if HAVE(UIFINDINTERACTION)
    if ([_findInteraction isFindNavigatorVisible])
        return YES;
#endif

    NSNumber *isLocalKeyboard = [keyboardInfo valueForKey:UIKeyboardIsLocalUserInfoKey];
    return isLocalKeyboard && !isLocalKeyboard.boolValue;
}

- (void)_keyboardWillChangeFrame:(NSNotification *)notification
{
    if ([self _shouldUpdateKeyboardWithInfo:notification.userInfo])
        [self _keyboardChangedWithInfo:notification.userInfo adjustScrollView:YES];
}

- (void)_keyboardDidChangeFrame:(NSNotification *)notification
{
    [self _keyboardChangedWithInfo:notification.userInfo adjustScrollView:NO];
}

- (void)_keyboardWillShow:(NSNotification *)notification
{
    if ([self _shouldUpdateKeyboardWithInfo:notification.userInfo])
        [self _keyboardChangedWithInfo:notification.userInfo adjustScrollView:YES];

    _page->setIsKeyboardAnimatingIn(true);
    [_contentView _keyboardWillShow];
}

- (void)_keyboardDidShow:(NSNotification *)notification
{
    _page->setIsKeyboardAnimatingIn(false);
    [_contentView _keyboardDidShow];
}

- (void)_keyboardWillHide:(NSNotification *)notification
{
    if ([_contentView shouldIgnoreKeyboardWillHideNotification])
        return;

    [self _keyboardChangedWithInfo:notification.userInfo adjustScrollView:YES];
}

- (void)_windowDidRotate:(NSNotification *)notification
{
    if (!_overridesInterfaceOrientation)
        [self _dispatchSetDeviceOrientation:[self _deviceOrientationIgnoringOverrides]];
    [self _dispatchSetOrientationForMediaCapture:[self _deviceOrientationIgnoringOverrides]];
}

- (void)_contentSizeCategoryDidChange:(NSNotification *)notification
{
    _page->contentSizeCategoryDidChange([self _contentSizeCategory]);
}

- (void)_accessibilitySettingsDidChange:(NSNotification *)notification
{
    _page->accessibilitySettingsDidChange();
}

- (NSString *)_contentSizeCategory
{
    return [[UIApplication sharedApplication] preferredContentSizeCategory];
}

- (BOOL)_isNavigationSwipeGestureRecognizer:(UIGestureRecognizer *)recognizer
{
    if (!_gestureController)
        return NO;
    return protect(_gestureController)->isNavigationSwipeGestureRecognizer(recognizer);
}

- (void)_navigationGestureDidBegin
{
    // During a back/forward swipe, there's a view interposed between this view and the content view that has
    // an offset and animation on it, which results in computing incorrect rectangles. Work around by using
    // frozen rects during swipes.
    CGRect fullViewRect = self.bounds;
    CGRect unobscuredRect = UIEdgeInsetsInsetRect(fullViewRect, [self _computedObscuredInset]);

    _perProcessState.frozenVisibleContentRect = [self convertRect:fullViewRect toView:_contentView.get()];
    _perProcessState.frozenUnobscuredContentRect = [self convertRect:unobscuredRect toView:_contentView.get()];
    _contentViewShouldBecomeFirstResponderAfterNavigationGesture = [_contentView isFirstResponder];

    LOG_WITH_STREAM(VisibleRects, stream << "_navigationGestureDidBegin: freezing visibleContentRect " << WebCore::FloatRect(_perProcessState.frozenVisibleContentRect.value()) << " UnobscuredContentRect " << WebCore::FloatRect(_perProcessState.frozenUnobscuredContentRect.value()));
}

- (void)_navigationGestureDidEnd
{
    _perProcessState.frozenVisibleContentRect = std::nullopt;
    _perProcessState.frozenUnobscuredContentRect = std::nullopt;

    if (_contentViewShouldBecomeFirstResponderAfterNavigationGesture) {
        if (self.window && ![_contentView isFirstResponder])
            [_contentView becomeFirstResponder];
        _contentViewShouldBecomeFirstResponderAfterNavigationGesture = NO;
    }
}

- (void)_showPasswordViewWithDocumentName:(NSString *)documentName passwordHandler:(void (^)(NSString *))passwordHandler
{
    if (_quickLookPasswordForTesting) {
        passwordHandler(_quickLookPasswordForTesting);
        [self _didRequestPasswordForDocument];
        return;
    }
    ASSERT(!_passwordView);
    _passwordView = adoptNS([[WKPasswordView alloc] initWithFrame:self.bounds documentName:documentName]);
    [_passwordView setUserDidEnterPassword:passwordHandler];
    [_passwordView showInScrollView:_scrollView.get()];
    self._currentContentView.hidden = YES;

    [self _didRequestPasswordForDocument];
}

- (void)_hidePasswordView
{
    if (!_passwordView)
        return;

    self._currentContentView.hidden = NO;
    [_passwordView hide];
    _passwordView = nil;

    [self _didStopRequestingPasswordForDocument];
}

- (void)_didRequestPasswordForDocument
{
    _navigationState->didRequestPasswordForQuickLookDocument();
}

- (void)_didStopRequestingPasswordForDocument
{
    _navigationState->didStopRequestingPasswordForQuickLookDocument();
}

- (WKPasswordView *)_passwordView
{
    return _passwordView.get();
}

- (void)_updateScrollViewInsetAdjustmentBehavior
{
// FIXME: Likely we can remove this special case for watchOS.
#if !PLATFORM(WATCHOS)
    if (![_scrollView _contentInsetAdjustmentBehaviorWasExternallyOverridden])
        [_scrollView _setContentInsetAdjustmentBehaviorInternal:self._edgesWithinSafeArea == UIRectEdgeAll ? UIScrollViewContentInsetAdjustmentAlways : UIScrollViewContentInsetAdjustmentNever];
#endif
}

- (void)_resetScrollViewInsetAdjustmentBehavior
{
#if !PLATFORM(WATCHOS) && !PLATFORM(APPLETV)
    [_scrollView _resetContentInsetAdjustmentBehavior];
    [self _updateScrollViewInsetAdjustmentBehavior];
#endif
}

- (void)_setViewportFitEdges:(const WebCore::ViewportFitEdges&)viewportFitEdges
{
    if (_viewportFitEdges == viewportFitEdges)
        return;

    auto previousEdgesWithinSafeArea = edgesWithinSafeArea(_viewportFitEdges);

    [self willChangeValueForKey:@"_viewportFitEdges"];
    _viewportFitEdges = viewportFitEdges;

    auto newEdgesWithinSafeArea = edgesWithinSafeArea(_viewportFitEdges);
    if (newEdgesWithinSafeArea != previousEdgesWithinSafeArea) {
        // The scroll view applies the safe area when every edge is within it, and we
        // apply it ourselves to some of the edges otherwise. Stop one before starting
        // the other, so that it's never applied twice.
        bool scrollViewAppliesSafeArea = newEdgesWithinSafeArea == UIRectEdgeAll;
        if (!scrollViewAppliesSafeArea)
            [self _updateScrollViewInsetAdjustmentBehavior];

        if ([self _updateScrollViewContentInsetsIfNecessary] && !self._shouldDeferGeometryUpdates && !_overriddenLayoutParameters)
            [self _dispatchSetViewLayoutSize:[self activeViewLayoutSize:self.bounds]];

        if (scrollViewAppliesSafeArea)
            [self _updateScrollViewInsetAdjustmentBehavior];

        [self _scheduleVisibleContentRectUpdate];
    }

    [self didChangeValueForKey:@"_viewportFitEdges"];

    bool safeAreaAffectedObscuredInsets = previousEdgesWithinSafeArea != UIRectEdgeNone;
    bool safeAreaShouldAffectObscuredInsets = newEdgesWithinSafeArea != UIRectEdgeNone;
    if (safeAreaShouldAffectObscuredInsets == safeAreaAffectedObscuredInsets)
        return;

    id<WKUIDelegatePrivate> uiDelegate = (id<WKUIDelegatePrivate>)[self UIDelegate];
    if ([uiDelegate respondsToSelector:@selector(_webView:didChangeSafeAreaShouldAffectObscuredInsets:)])
        [uiDelegate _webView:self didChangeSafeAreaShouldAffectObscuredInsets:safeAreaShouldAffectObscuredInsets];
}

- (BOOL)_haveSetObscuredInsets
{
    return _haveSetObscuredInsets;
}

- (void)_beginAnimatedFullScreenExit
{
    _perProcessState.isAnimatingFullScreenExit = YES;
}

- (void)_endAnimatedFullScreenExit
{
    if (std::exchange(_perProcessState.isAnimatingFullScreenExit, NO)) {
        if (!self._shouldDeferGeometryUpdates)
            [self _didStopDeferringGeometryUpdates];
    }
}

#if ENABLE(FULLSCREEN_API)
- (void)removeFromSuperview
{
    [super removeFromSuperview];

    if ([_fullScreenWindowController isFullScreen])
        [_fullScreenWindowController webViewDidRemoveFromSuperviewWhileInFullscreen];
}
#endif

- (void)_firePresentationUpdateForPendingStableStatePresentationCallbacks
{
    RetainPtr<WKWebView> strongSelf = self;
    [self _doAfterNextPresentationUpdate:[strongSelf] {
        RunLoop::mainSingleton().dispatch([strongSelf] {
            if ([strongSelf->_stableStatePresentationUpdateCallbacks count])
                [strongSelf _firePresentationUpdateForPendingStableStatePresentationCallbacks];
        });
    }];
}

static WebCore::UserInterfaceLayoutDirection toUserInterfaceLayoutDirection(UISemanticContentAttribute contentAttribute)
{
    auto direction = [UIView userInterfaceLayoutDirectionForSemanticContentAttribute:contentAttribute];
    switch (direction) {
    case UIUserInterfaceLayoutDirectionLeftToRight:
        return WebCore::UserInterfaceLayoutDirection::LTR;
    case UIUserInterfaceLayoutDirectionRightToLeft:
        return WebCore::UserInterfaceLayoutDirection::RTL;
    }

    ASSERT_NOT_REACHED();
    return WebCore::UserInterfaceLayoutDirection::LTR;
}

- (void)setSemanticContentAttribute:(UISemanticContentAttribute)contentAttribute
{
    [super setSemanticContentAttribute:contentAttribute];

    if (_page)
        _page->setUserInterfaceLayoutDirection(toUserInterfaceLayoutDirection(contentAttribute));
}

- (void)buildMenuWithBuilder:(id <UIMenuBuilder>)builder
{
    if (self.usesStandardContentView)
        [_contentView buildMenuForWebViewWithBuilder:builder];

    [super buildMenuWithBuilder:builder];
}

- (BOOL)_shouldAvoidSecurityHeuristicScoreUpdates
{
    return [_contentView _shouldAvoidSecurityHeuristicScoreUpdates];
}

- (void)_drawingAreaVisibleRectDidChange
{
    if (RefPtr drawingArea = dynamicDowncast<WebKit::RemoteLayerTreeDrawingAreaProxyIOS>(_page->drawingArea()))
        drawingArea->visibleRectDidChange();
}

#if HAVE(UI_WINDOW_SCENE_LIVE_RESIZE)

- (void)_beginLiveResize
{
    if (_perProcessState.liveResizeParameters) {
        RELEASE_LOG_FAULT(Resize, "Error: _beginLiveResize called with an outstanding live resize.");
        return;
    }

    if (_perProcessState.dynamicViewportUpdateMode != WebKit::DynamicViewportUpdateMode::NotResizing) {
        RELEASE_LOG_FAULT(Resize, "Error: _beginLiveResize called during an animated resize.");
        return;
    }

    WKWEBVIEW_RELEASE_LOG("%p (pageProxyID=%llu) -[WKWebView _beginLiveResize]", self, _page->identifier().toUInt64());

    _perProcessState.liveResizeParameters = { {
        .viewWidth = self.bounds.size.width,
        .initialScrollOffset = [self _scrollOffsetAdjustedForObscuredInset:self.scrollView.contentOffset]
    } };

    [self _ensureResizeAnimationView];
}

#if ENABLE(RESPONSIVE_LIVE_RESIZE_UPDATE)
- (void)_endLiveResizeWithResponsiveRelayout:(BOOL)didForceEndLiveResize
{
    if (_liveResizeSnapshotState)
        [self _removeLiveSnapshotState];

    _perProcessState.transactionIDForEndLiveResize = std::nullopt;
    _perProcessState.waitingForEndLiveResizePresentationUpdate = NO;

#if ENABLE(FULLSCREEN_API)
    if ([_fullScreenWindowController isFullScreen]) {
        [self _endLiveResizeDefault];
        return;
    }
#endif

    if (RefPtr drawingArea = downcast<WebKit::RemoteLayerTreeDrawingAreaProxy>(_page->drawingArea()))
        _perProcessState.transactionIDForEndLiveResize = drawingArea->nextMainFrameLayerTreeTransactionID();

    if (!_perProcessState.transactionIDForEndLiveResize)
        return;

    RetainPtr liveResizeSnapshotView = [self snapshotViewAfterScreenUpdates:NO];
    [liveResizeSnapshotView setFrame:self.bounds];
    [liveResizeSnapshotView layer].anchorPoint = CGPointZero;
    [liveResizeSnapshotView layer].position = CGPointZero;
    [self addSubview:liveResizeSnapshotView.get()];
    auto transactionIDForEndLiveResize = *_perProcessState.transactionIDForEndLiveResize;
    _liveResizeSnapshotState = { { transactionIDForEndLiveResize, { liveResizeSnapshotView, self.bounds.size.width, didForceEndLiveResize } } };

    _perProcessState.lastResizeTimestamp = [NSDate now];
    _perProcessState.lastResizedViewWidth = self.bounds.size.width;

    _perProcessState.liveResizeParameters = std::nullopt;

    ASSERT(_perProcessState.dynamicViewportUpdateMode == WebKit::DynamicViewportUpdateMode::NotResizing);
    [self _destroyResizeAnimationView];
    [self _didStopDeferringGeometryUpdates];

    // Ensure that the live resize snapshot is eventually removed, even if the webpage is unresponsive.
    RunLoop::mainSingleton().dispatchAfter(1_s, [weakSelf = WeakObjCPtr<WKWebView>(self), transactionIDForEndLiveResize] {
        RetainPtr strongSelf = weakSelf.get();
        if (!strongSelf || !strongSelf->_liveResizeSnapshotState || strongSelf->_liveResizeSnapshotState->first != transactionIDForEndLiveResize)
            return;
        [strongSelf _removeLiveSnapshotState];
        strongSelf->_perProcessState.transactionIDForEndLiveResize = std::nullopt;
        strongSelf->_perProcessState.waitingForEndLiveResizePresentationUpdate = NO;
    });
}
#endif

- (void)_endLiveResizeDefault
{
    RetainPtr liveResizeSnapshotView = [self snapshotViewAfterScreenUpdates:NO];
    [liveResizeSnapshotView setFrame:self.bounds];
    [self addSubview:liveResizeSnapshotView];

    _perProcessState.liveResizeParameters = std::nullopt;

    ASSERT(_perProcessState.dynamicViewportUpdateMode == WebKit::DynamicViewportUpdateMode::NotResizing);
    [self _destroyResizeAnimationView];
    [self _didStopDeferringGeometryUpdates];

    [self _doAfterNextVisibleContentRectUpdate:makeBlockPtr([liveResizeSnapshotView, weakSelf = WeakObjCPtr<WKWebView>(self)] mutable {
        RetainPtr strongSelf = weakSelf.get();
        [strongSelf _doAfterNextPresentationUpdate:makeBlockPtr([liveResizeSnapshotView] {
            [liveResizeSnapshotView removeFromSuperview];
        }).get()];
    }).get()];

    // Ensure that the live resize snapshot is eventually removed, even if the webpage is unresponsive.
    RunLoop::mainSingleton().dispatchAfter(1_s, [liveResizeSnapshotView] {
        [liveResizeSnapshotView removeFromSuperview];
    });
}

- (void)_endLiveResize:(BOOL)didForceEndLiveResize
{
    WKWEBVIEW_RELEASE_LOG("%p (pageProxyID=%llu) -[WKWebView _endLiveResize]", self, _page->identifier().toUInt64());

    if (!_perProcessState.liveResizeParameters)
        return;

    [_endLiveResizeTimer invalidate];
    _endLiveResizeTimer = nil;

#if ENABLE(RESPONSIVE_LIVE_RESIZE_UPDATE)
    [self _endLiveResizeWithResponsiveRelayout:didForceEndLiveResize];
#else
    UNUSED_PARAM(didForceEndLiveResize);
    [self _endLiveResizeDefault];
#endif
}

#endif // HAVE(UI_WINDOW_SCENE_LIVE_RESIZE)

#if HAVE(UIFINDINTERACTION)

- (id<UITextSearching>)_searchableObject
{
    if ([_customContentView conformsToProtocol:@protocol(UITextSearching)])
        return (id<UITextSearching>)_customContentView.get();

    return _contentView.get();
}

- (BOOL)supportsTextReplacement
{
    if ([_customContentView respondsToSelector:@selector(supportsTextReplacement)])
        return [(id<UITextSearching>)_customContentView.get() supportsTextReplacement];

    return [_contentView supportsTextReplacementForWebView];
}

- (CABasicAnimation *)_animationForFindOverlay:(BOOL)animateIn
{
    CABasicAnimation *animation = [CABasicAnimation animationWithKeyPath:@"opacity"];
    animation.fromValue = animateIn ? @0 : @1;
    animation.toValue = animateIn ? @1 : @0;
    animation.duration = 0.2f;
    animation.timingFunction = [CAMediaTimingFunction functionWithControlPoints:0.445 :0.05 :0.55 :0.95];
    return animation;
}

- (void)_fadeInLayerForFindOverlay:(CALayer *)layer
{
    if (layer != [self _layerForFindOverlay])
        return;

    RetainPtr animation { [self _animationForFindOverlay:YES] };

    [layer addAnimation:animation forKey:@"findOverlayFadeIn"];

    [self _updateFindOverlaysOutsideContentView:^(UIView *view) {
        RetainPtr overlayLayer { [view layer] };
        [overlayLayer addAnimation:animation forKey:@"findOverlayFadeIn"];
        [overlayLayer setOpacity:1];
    }];

    layer.opacity = 1;
}

- (void)_updateFindOverlayPosition
{
    if (!_findOverlaysOutsideContentView)
        return;

    RetainPtr scrollView = _scrollView.get();
    CGRect contentViewBounds = [_contentView bounds];
    CGRect contentViewFrame = [_contentView frame];
    CGFloat minX = std::min<CGFloat>(0, scrollView.get().contentOffset.x);
    CGFloat minY = std::min<CGFloat>(0, scrollView.get().contentOffset.y);
    CGFloat maxX = std::max<CGFloat>(scrollView.get().bounds.size.width + scrollView.get().contentOffset.x, contentViewBounds.size.width);
    CGFloat maxY = std::max<CGFloat>(scrollView.get().bounds.size.height + scrollView.get().contentOffset.y, contentViewBounds.size.height);

    [_findOverlaysOutsideContentView->top setFrame:CGRectMake(
        CGRectGetMinX(contentViewFrame),
        minY,
        std::max<CGFloat>(maxX - CGRectGetMinX(contentViewFrame), 0),
        std::max<CGFloat>(CGRectGetMinY(contentViewFrame) - minY, 0))];

    [_findOverlaysOutsideContentView->right setFrame:CGRectMake(
        CGRectGetMaxX(contentViewFrame),
        CGRectGetMinY(contentViewFrame),
        std::max<CGFloat>(maxX - CGRectGetMaxX(contentViewFrame), 0),
        std::max<CGFloat>(maxY - CGRectGetMinY(contentViewFrame), 0))];

    [_findOverlaysOutsideContentView->bottom setFrame:CGRectMake(
        minX,
        CGRectGetMaxY(contentViewFrame),
        std::max<CGFloat>(CGRectGetMaxX(contentViewFrame) - minX, 0),
        std::max<CGFloat>(maxY - CGRectGetMaxY(contentViewFrame), 0))];

    [_findOverlaysOutsideContentView->left setFrame:CGRectMake(
        minX,
        minY,
        std::max<CGFloat>(CGRectGetMinX(contentViewFrame) - minX, 0),
        std::max<CGFloat>(CGRectGetMaxY(contentViewFrame) - minY, 0))];
}

- (void)_showFindOverlay
{
    if (!_findOverlaysOutsideContentView) {
        auto makeOverlay = [&]() {
            UIColor *overlayColor = [UIColor colorWithRed:(26. / 255) green:(26. / 255) blue:(26. / 255) alpha:(64. / 255)];
            auto newOverlay = adoptNS([[UIView alloc] init]);
            [newOverlay setBackgroundColor:overlayColor];
            [_scrollView insertSubview:newOverlay.get() belowSubview:_contentView.get()];

            return newOverlay;
        };
        _findOverlaysOutsideContentView = { makeOverlay(), makeOverlay(), makeOverlay(), makeOverlay() };
    }
    [self _updateFindOverlayPosition];

    if (CALayer *contentViewFindOverlayLayer = [self _layerForFindOverlay]) {
        if (RefPtr drawingArea = dynamicDowncast<WebKit::RemoteLayerTreeDrawingAreaProxyIOS>(_page->drawingArea()))
            drawingArea->layerForFindOverlayWillShow();

        [self _updateFindOverlaysOutsideContentView:^(UIView *view) {
            [[view layer] removeAllAnimations];
            [view setAlpha:1];
        }];

        [contentViewFindOverlayLayer removeAllAnimations];
        [contentViewFindOverlayLayer setOpacity:1];
    } else {
        [self _updateFindOverlaysOutsideContentView:^(UIView *view) {
            [view setAlpha:0];
        }];
        [self _addLayerForFindOverlay];
    }
}

- (void)_hideFindOverlay
{
    CALayer *contentViewFindOverlayLayer = [self _layerForFindOverlay];
    CALayer *findOverlayLayer = _findOverlaysOutsideContentView ? [_findOverlaysOutsideContentView->top layer] : nil;

    if (!findOverlayLayer && !contentViewFindOverlayLayer)
        return;

    if ([findOverlayLayer animationForKey:@"findOverlayFadeOut"])
        return;

    if (RefPtr drawingArea = _page ? dynamicDowncast<WebKit::RemoteLayerTreeDrawingAreaProxyIOS>(_page->drawingArea()) : nullptr)
        drawingArea->layerForFindOverlayWillHide();

    [contentViewFindOverlayLayer removeAllAnimations];
    [self _updateFindOverlaysOutsideContentView:^(UIView *view) {
        [[view layer] removeAllAnimations];
    }];

    [CATransaction begin];

    CABasicAnimation *animation = [self _animationForFindOverlay:NO];

    [CATransaction setCompletionBlock:[weakSelf = WeakObjCPtr<WKWebView>(self)] {
        auto strongSelf = weakSelf.get();
        if (!strongSelf)
            return;

        bool hasOverlaysOutsideContentView = strongSelf->_findOverlaysOutsideContentView.has_value();
        if (hasOverlaysOutsideContentView && [strongSelf->_findOverlaysOutsideContentView->top alpha])
            return;

        [strongSelf _removeLayerForFindOverlay];

        if (hasOverlaysOutsideContentView) {
            [strongSelf _updateFindOverlaysOutsideContentView:^(UIView *view) {
                [view removeFromSuperview];
            }];
            strongSelf->_findOverlaysOutsideContentView.reset();
        }
    }];

    [contentViewFindOverlayLayer addAnimation:animation forKey:@"findOverlayFadeOut"];
    [self _updateFindOverlaysOutsideContentView:^(UIView *view) {
        [[view layer] addAnimation:animation forKey:@"findOverlayFadeOut"];
    }];

    [CATransaction commit];

    contentViewFindOverlayLayer.opacity = 0;
    [self _updateFindOverlaysOutsideContentView:^(UIView *view) {
        [view layer].opacity = 0;
    }];
}

#endif // HAVE(UIFINDINTERACTION)

#if HAVE(UIKIT_RESIZABLE_WINDOWS)

- (void)_enhancedWindowingToggled:(NSNotification *)notification
{
    if (dynamic_objc_cast<UIWindowScene>(notification.object) != self.window.windowScene)
        return;

    if (!_page || !_page->hasRunningProcess())
        return;

    _page->setIsWindowResizingEnabled(self._isWindowResizingEnabled);
}

#endif // HAVE(UIKIT_RESIZABLE_WINDOWS)

#if HAVE(SUPPORT_HDR_DISPLAY_APIS)
- (void)_hdrHeadroomUsageLimitDidChange
{
    const UIHDRHeadroomUsageLimit hdrHeadroomUsageLimit = [[self traitCollection] hdrHeadroomUsageLimit];
    _page->setShouldSuppressHDR(hdrHeadroomUsageLimit == UIHDRHeadroomUsageLimitActive);
}
#endif // HAVE(SUPPORT_HDR_DISPLAY_APIS)

#if ENABLE(LOCKDOWN_MODE_API)

// Note: Use the legacy 'CaptivePortal' string to avoid losing users choice from earlier releases.
constexpr auto WebKitLockdownModeAlertShownKey = @"WebKitCaptivePortalModeAlertShown";

static bool lockdownModeWarningNeeded = true;

+ (void)_clearLockdownModeWarningNeeded
{
    lockdownModeWarningNeeded = true;
}

static bool isLockdownModeWarningNeeded()
{
    // Only present the alert if the app is not Safari
    // and we've never presented the alert before
    if (WTF::IOSApplication::isMobileSafari())
        return false;

    ALLOW_DEPRECATED_DECLARATIONS_BEGIN
    if (![WKProcessPool _lockdownModeEnabledGloballyForTesting] || [[NSUserDefaults standardUserDefaults] boolForKey:WebKitLockdownModeAlertShownKey])
        return false;
    ALLOW_DEPRECATED_DECLARATIONS_END

    return true;
}

- (void)_presentLockdownMode
{
    lockdownModeWarningNeeded = isLockdownModeWarningNeeded();
    if (!lockdownModeWarningNeeded)
        return;

#if PLATFORM(MACCATALYST)
    RetainPtr message = WEB_UI_NSSTRING(@"Certain experiences and features may not function as expected. You can manage Lockdown Mode in Settings.", "Lockdown Mode alert message (MacCatalyst)");
#else
    RetainPtr message = WEB_UI_NSSTRING(@"Certain experiences and features may not function as expected. You can turn off Lockdown Mode for this app in Settings.", "Lockdown Mode alert message");
#endif

    auto decisionHandler = makeBlockPtr([message, protectedSelf = retainPtr(self)](WKDialogResult result) mutable {
        if (result == WKDialogResultAskAgain) {
            lockdownModeWarningNeeded = true;
            return;
        }

        lockdownModeWarningNeeded = false;

        if (result == WKDialogResultHandled) {
            [[NSUserDefaults standardUserDefaults] setBool:YES forKey:WebKitLockdownModeAlertShownKey];
            return;
        }

        RunLoop::mainSingleton().dispatch([message = WTF::move(message), protectedSelf = WTF::move(protectedSelf)] {
            NSString *appDisplayName = [[NSBundle mainBundle] objectForInfoDictionaryKey:@"CFBundleDisplayName"];
            if (!appDisplayName)
                appDisplayName = [[NSBundle mainBundle] objectForInfoDictionaryKey:(__bridge NSString *)kCFBundleNameKey];

            SUPPRESS_UNRETAINED_ARG RetainPtr title = adoptNS([[NSString alloc] initWithFormat:WEB_UI_NSSTRING(@"Lockdown Mode is Turned On For “%@”", "Lockdown Mode alert title"), appDisplayName]);
            auto alert = WebKit::createUIAlertController(title.get(), message.get());

            [alert addAction:[UIAlertAction actionWithTitle:protect(WEB_UI_NSSTRING(@"OK", "Lockdown Mode alert OK button")) style:UIAlertActionStyleDefault handler:nil]];

            auto presentationViewController = [protectedSelf _wk_viewControllerForFullScreenPresentation];
            [presentationViewController presentViewController:alert.get() animated:YES completion:nil];
            [[NSUserDefaults standardUserDefaults] setBool:YES forKey:WebKitLockdownModeAlertShownKey];
        });
    });
    
#if PLATFORM(IOS) || PLATFORM(VISION)
    if ([self.UIDelegate respondsToSelector:@selector(webView:showLockdownModeFirstUseMessage:completionHandler:)]) {
        [self.UIDelegate webView:self showLockdownModeFirstUseMessage:message.get() completionHandler:decisionHandler.get()];
        return;
    }
#endif

    decisionHandler(WKDialogResultShowDefault);
}

- (void)_presentLockdownModeAlertIfNeeded
{
    static dispatch_once_t onceToken;
    dispatch_once(&onceToken, ^{
        [self _presentLockdownMode];
        _needsToPresentLockdownModeMessage = NO;
    });

    if (!lockdownModeWarningNeeded)
        return;

    if (!_needsToPresentLockdownModeMessage)
        return;

    [self _presentLockdownMode];
    _needsToPresentLockdownModeMessage = NO;
}
#else
- (void)_presentLockdownModeAlertIfNeeded
{
}
#endif

- (_UIDataOwner)_effectiveDataOwner:(_UIDataOwner)clientSuppliedDataOwner
{
    auto isCurrentURLManaged = [&] {
#if PLATFORM(MACCATALYST)
        return NO;
#else
        return [(MCProfileConnection *)[PAL::getMCProfileConnectionClassSingleton() sharedConnection] isURLManaged:self.URL];
#endif
    };

    switch (clientSuppliedDataOwner) {
    case _UIDataOwnerUndefined:
        return isCurrentURLManaged() ? _UIDataOwnerEnterprise : _UIDataOwnerUser;
    case _UIDataOwnerUser:
    case _UIDataOwnerEnterprise:
    case _UIDataOwnerShared:
        return clientSuppliedDataOwner;
    }
    ASSERT_NOT_REACHED();
    return _UIDataOwnerUndefined;
}

#if HAVE(UIFINDINTERACTION)
- (void)_updateFindOverlaysOutsideContentView:(void(^)(UIView *))updateFindOverlay
{
    if (!_findOverlaysOutsideContentView)
        return;
    updateFindOverlay(_findOverlaysOutsideContentView->top.get());
    updateFindOverlay(_findOverlaysOutsideContentView->bottom.get());
    updateFindOverlay(_findOverlaysOutsideContentView->left.get());
    updateFindOverlay(_findOverlaysOutsideContentView->right.get());
}
#endif

- (void)_didAddLayerForFindOverlay:(CALayer *)layer
{
    _perProcessState.committedFindLayerID = std::exchange(_perProcessState.pendingFindLayerID, std::nullopt);
    _page->findClient().didAddLayerForFindOverlay(_page.get(), layer);

#if HAVE(UIFINDINTERACTION)
    // The find client can remove the layer.
    if (!_perProcessState.committedFindLayerID)
        return;

    RefPtr drawingArea { dynamicDowncast<WebKit::RemoteLayerTreeDrawingAreaProxyIOS>(_page->drawingArea()) };
    if (!drawingArea)
        return;

    drawingArea->didAddLayerForFindOverlay(*_perProcessState.committedFindLayerID, [weakSelf = WeakObjCPtr<WKWebView>(self), layer = RetainPtr { layer }] {
        [weakSelf.get() _fadeInLayerForFindOverlay:layer];
    });
#endif
}

- (void)_didRemoveLayerForFindOverlay
{
    if (!_page)
        return;

    _page->findClient().didRemoveLayerForFindOverlay(_page.get());
}

- (BOOL)_haveSetUnobscuredSafeAreaInsets
{
    return _haveSetUnobscuredSafeAreaInsets;
}

- (void)_resetContentOffset
{
    [_scrollView setContentOffset:[self _initialContentOffsetForScrollView]];
}

- (void)_resetUnobscuredSafeAreaInsets
{
    _haveSetUnobscuredSafeAreaInsets = NO;
    _unobscuredSafeAreaInsets = { };
    [self _scheduleVisibleContentRectUpdate];
}

- (BOOL)_hasOverriddenLayoutParameters
{
    return _overriddenLayoutParameters.has_value();
}

- (void)_resetObscuredInsets
{
    _haveSetObscuredInsets = NO;
    _obscuredInsets = { };
    [self _scheduleVisibleContentRectUpdate];
}

- (void)_setPointerTouchCompatibilitySimulatorEnabled:(BOOL)enabled
{
    _pointerTouchCompatibilitySimulator->setEnabled(enabled);
}

- (BOOL)_isSimulatingCompatibilityPointerTouches
{
    return _pointerTouchCompatibilitySimulator->isSimulatingTouches();
}

#pragma mark - WKBaseScrollViewDelegate

- (BOOL)shouldAllowPanGestureRecognizerToReceiveTouchesInScrollView:(WKBaseScrollView *)scrollView
{
    return !self._isSimulatingCompatibilityPointerTouches;
}

- (UIAxis)axesToPreventScrollingForPanGestureInScrollView:(WKBaseScrollView *)scrollView
{
    auto panGestureRecognizer = scrollView.panGestureRecognizer;
    if (![_contentView preventsPanningInXAxis] && ![_contentView preventsPanningInYAxis]) {
        [_contentView cancelPointersForGestureRecognizer:panGestureRecognizer];
        return UIAxisNeither;
    }

    UIAxis axesToPrevent = UIAxisNeither;
    if ([_contentView preventsPanningInXAxis])
        axesToPrevent |= UIAxisHorizontal;
    if ([_contentView preventsPanningInYAxis])
        axesToPrevent |= UIAxisVertical;

    auto translation = [panGestureRecognizer translationInView:scrollView];
    if ((![_contentView preventsPanningInXAxis] && std::abs(translation.x) > CGFLOAT_EPSILON)
        || (![_contentView preventsPanningInYAxis] && std::abs(translation.y) > CGFLOAT_EPSILON))
        [_contentView cancelPointersForGestureRecognizer:panGestureRecognizer];

    return axesToPrevent;
}

- (BOOL)_forcesInitialScaleFactor
{
    return _forcesInitialScaleFactor;
}

- (void)_setForcesInitialScaleFactor:(BOOL)forcesInitialScaleFactor
{
    _forcesInitialScaleFactor = forcesInitialScaleFactor;
    [self _doAfterNextPresentationUpdate:^{ }];
}

#if ENABLE(MODEL_PROCESS)
- (void)_willInvalidateDraggedModelWithContainerView:(UIView *)containerView
{
    [_contentView _willInvalidateDraggedModelWithContainerView:containerView];
}
#endif

#if HAVE(UI_CONVERSATION_CONTEXT)

- (UIConversationContext *)conversationContext
{
    return _conversationContextFromClient.get();
}

- (void)setConversationContext:(UIConversationContext *)context
{
    _conversationContextFromClient = context;

    [_contentView _setConversationContext:context];
}

#endif // HAVE(UI_CONVERSATION_CONTEXT)

#if USE(APPLE_INTERNAL_SDK) && __has_include(<WebKitAdditions/WKWebViewIOSInternalAdditionsAfter.mm>)
#import <WebKitAdditions/WKWebViewIOSInternalAdditionsAfter.mm>
#endif

@end

@implementation WKWebView (WKPrivateIOS)

#if !PLATFORM(WATCHOS) && !PLATFORM(APPLETV)
- (void)_setUIEventAttribution:(UIEventAttribution *)attribution
{
#if HAVE(UI_EVENT_ATTRIBUTION)
    if (attribution) {
        WebCore::PrivateClickMeasurement measurement(
            WebCore::PrivateClickMeasurement::SourceID(attribution.sourceIdentifier),
            WebCore::PCM::SourceSite(attribution.reportEndpoint),
            WebCore::PCM::AttributionDestinationSite(attribution.destinationURL),
            applicationBundleIdentifier(),
            WallTime::now(),
            WebCore::PCM::AttributionEphemeral::No
        );
        _page->setPrivateClickMeasurement(WTF::move(measurement), attribution.sourceDescription, attribution.purchaser);
    } else
        _page->setPrivateClickMeasurement(std::nullopt);
#endif
}

- (UIEventAttribution *)_uiEventAttribution
{
#if HAVE(UI_EVENT_ATTRIBUTION)
    auto attribution = _page->privateClickMeasurementEventAttribution();
    if (!attribution)
        return nil;

    URL destinationURL { makeString("https://"_s, attribution->destinationDomain).releaseImpl() };
    return adoptNS([[UIEventAttribution alloc] initWithSourceIdentifier:attribution->sourceID destinationURL:destinationURL.createNSURL().get() sourceDescription:attribution->sourceDescription.createNSString().get() purchaser:attribution->purchaser.createNSString().get()]).autorelease();
#else
    return nil;
#endif
}

- (void)_setEphemeralUIEventAttribution:(UIEventAttribution *)attribution
{
    // FIXME: Deprecate and remove this version without a bundle ID.
    [self _setEphemeralUIEventAttribution:attribution forApplicationWithBundleID:@"com.apple.mobilesafari"];
}

- (void)_setEphemeralUIEventAttribution:(UIEventAttribution *)attribution forApplicationWithBundleID:(NSString *)bundleID
{
#if HAVE(UI_EVENT_ATTRIBUTION)
    if (attribution) {
        WebCore::PrivateClickMeasurement measurement(
            WebCore::PrivateClickMeasurement::SourceID(attribution.sourceIdentifier),
            WebCore::PCM::SourceSite(attribution.reportEndpoint),
            WebCore::PCM::AttributionDestinationSite(attribution.destinationURL),
            bundleID,
            WallTime::now(),
            WebCore::PCM::AttributionEphemeral::Yes
        );
        _page->setPrivateClickMeasurement(WTF::move(measurement), attribution.sourceDescription, attribution.purchaser);
    } else
        _page->setPrivateClickMeasurement(std::nullopt);
#endif
}

- (UIEventAttribution *)_ephemeralUIEventAttribution
{
    return self._uiEventAttribution;
}

#endif // !PLATFORM(WATCHOS) && !PLATFORM(APPLETV)

- (CGRect)_contentVisibleRect
{
    return [self convertRect:[self bounds] toView:self._currentContentView];
}

// Deprecated SPI.
- (CGSize)_minimumLayoutSizeOverride
{
    if (!_overriddenLayoutParameters)
        return CGSizeZero;

    return _overriddenLayoutParameters->viewLayoutSize;
}

- (CGSize)_minimumUnobscuredSizeOverride
{
    if (!_overriddenLayoutParameters)
        return CGSizeZero;

    return _overriddenLayoutParameters->minimumUnobscuredSize;
}

// Deprecated SPI
- (CGSize)_maximumUnobscuredSizeOverride
{
    if (!_overriddenLayoutParameters)
        return CGSizeZero;

    return _overriddenLayoutParameters->maximumUnobscuredSize;
}

- (UIEdgeInsets)_obscuredInsets
{
    return _obscuredInsets;
}

- (void)_setObscuredInsets:(UIEdgeInsets)obscuredInsets
{
    [self _setObscuredInsetsInternal:obscuredInsets];

    _automaticallyAdjustsViewLayoutSizesWithObscuredInset = NO;
}

- (UIRectEdge)_obscuredInsetEdgesAffectedBySafeArea
{
    return _obscuredInsetEdgesAffectedBySafeArea;
}

- (void)_setObscuredInsetEdgesAffectedBySafeArea:(UIRectEdge)edges
{
    if (edges == _obscuredInsetEdgesAffectedBySafeArea)
        return;

    _obscuredInsetEdgesAffectedBySafeArea = edges;

    [self _scheduleVisibleContentRectUpdate];
#if ENABLE(CONTENT_INSET_BACKGROUND_FILL)
    [self _updateFixedColorExtensionViewFrames];
#endif
}

- (UIEdgeInsets)_unobscuredSafeAreaInsets
{
    return _unobscuredSafeAreaInsets;
}

- (void)_setUnobscuredSafeAreaInsets:(UIEdgeInsets)unobscuredSafeAreaInsets
{
    ASSERT(unobscuredSafeAreaInsets.top >= 0);
    ASSERT(unobscuredSafeAreaInsets.left >= 0);
    ASSERT(unobscuredSafeAreaInsets.bottom >= 0);
    ASSERT(unobscuredSafeAreaInsets.right >= 0);

    _haveSetUnobscuredSafeAreaInsets = YES;

    if (UIEdgeInsetsEqualToEdgeInsets(_unobscuredSafeAreaInsets, unobscuredSafeAreaInsets))
        return;

    _unobscuredSafeAreaInsets = unobscuredSafeAreaInsets;

    [self _scheduleVisibleContentRectUpdate];
}

- (BOOL)_safeAreaShouldAffectObscuredInsets
{
    return self._edgesWithinSafeArea != UIRectEdgeNone;
}

static _WKViewportFitEdge wkViewportFitEdge(WebCore::ViewportFitEdge edge)
{
    switch (edge) {
    case WebCore::ViewportFitEdge::Contain:
        return _WKViewportFitEdgeContain;
    case WebCore::ViewportFitEdge::ImplicitCover:
        return _WKViewportFitEdgeImplicitCover;
    case WebCore::ViewportFitEdge::ExplicitCover:
        return _WKViewportFitEdgeExplicitCover;
    }
    ASSERT_NOT_REACHED();
    return _WKViewportFitEdgeContain;
}

- (_WKViewportFitEdges *)_viewportFitEdges
{
    return adoptNS([[_WKViewportFitEdges alloc] initWithTop:wkViewportFitEdge(_viewportFitEdges.top) left:wkViewportFitEdge(_viewportFitEdges.left) bottom:wkViewportFitEdge(_viewportFitEdges.bottom) right:wkViewportFitEdge(_viewportFitEdges.right)]).autorelease();
}

- (BOOL)_allowsTouchPanningAtPoint:(CGPoint)point
{
    return [_contentView allowsTouchPanningAtPoint:[self _convertPointFromViewToContents:point]];
}

- (UIView *)_enclosingViewForExposedRectComputation
{
    return [self _scroller];
}

- (void)_setInterfaceOrientationOverride:(UIInterfaceOrientation)interfaceOrientation
{
    if (_overridesInterfaceOrientation && interfaceOrientation == _interfaceOrientationOverride)
        return;

    _overridesInterfaceOrientation = YES;
    _interfaceOrientationOverride = interfaceOrientation;

    if (!self._shouldDeferGeometryUpdates)
        [self _dispatchSetDeviceOrientation:deviceOrientationForUIInterfaceOrientation(_interfaceOrientationOverride)];
}

- (UIInterfaceOrientation)_interfaceOrientationOverride
{
    ASSERT(_overridesInterfaceOrientation);
    return _interfaceOrientationOverride;
}

- (void)_clearInterfaceOrientationOverride
{
    _overridesInterfaceOrientation = NO;
    _interfaceOrientationOverride = UIInterfaceOrientationPortrait;
}

- (void)_setAllowsViewportShrinkToFit:(BOOL)allowShrinkToFit
{
    _allowsViewportShrinkToFit = allowShrinkToFit;
}

- (BOOL)_allowsViewportShrinkToFit
{
    return _allowsViewportShrinkToFit;
}

- (NSData *)_dataForDisplayedPDF
{
    return nil;
}

- (NSString *)_suggestedFilenameForDisplayedPDF
{
    return nil;
}

#if HAVE(UIKIT_PRINTING)
- (_WKWebViewPrintFormatter *)_webViewPrintFormatter
{
    return checked_objc_cast<_WKWebViewPrintFormatter>(self.viewPrintFormatter);
}
#endif

- (_WKDragInteractionPolicy)_dragInteractionPolicy
{
    return _dragInteractionPolicy;
}

- (void)_setDragInteractionPolicy:(_WKDragInteractionPolicy)policy
{
    if (_dragInteractionPolicy == policy)
        return;

    _dragInteractionPolicy = policy;
#if ENABLE(DRAG_SUPPORT)
    [_contentView _didChangeDragInteractionPolicy];
#endif
}

- (BOOL)_shouldAvoidResizingWhenInputViewBoundsChange
{
    return [_contentView _shouldAvoidResizingWhenInputViewBoundsChange];
}

- (BOOL)_contentViewIsFirstResponder
{
    return self._currentContentView.isFirstResponder;
}

- (CGRect)_uiTextCaretRect
{
    // Only here to maintain binary compatibility.
    return CGRectZero;
}

- (UIView *)_safeBrowsingWarning
{
    return _warningView.get();
}

- (CGPoint)_convertPointFromContentsToView:(CGPoint)point
{
    return [self convertPoint:point fromView:self._currentContentView];
}

- (CGPoint)_convertPointFromViewToContents:(CGPoint)point
{
    return [self convertPoint:point toView:self._currentContentView];
}

- (void)_doAfterNextStablePresentationUpdate:(dispatch_block_t)updateBlock
{
    if (![self usesStandardContentView]) {
        RunLoop::mainSingleton().dispatch([updateBlock = makeBlockPtr(updateBlock)] {
            updateBlock();
        });
        return;
    }

    auto updateBlockCopy = makeBlockPtr(updateBlock);

    if (_stableStatePresentationUpdateCallbacks)
        SUPPRESS_UNRETAINED_ARG [_stableStatePresentationUpdateCallbacks addObject:updateBlockCopy.get()];
    else {
        SUPPRESS_UNRETAINED_ARG _stableStatePresentationUpdateCallbacks = adoptNS([[NSMutableArray alloc] initWithObjects:updateBlockCopy.get(), nil]);
        [self _firePresentationUpdateForPendingStableStatePresentationCallbacks];
    }
}

- (void)_setFont:(UIFont *)font sender:(id)sender
{
    if (self.usesStandardContentView)
        [_contentView _setFontForWebView:font sender:sender];
}

- (void)_setFontSize:(CGFloat)fontSize sender:(id)sender
{
    if (self.usesStandardContentView)
        [_contentView _setFontSizeForWebView:fontSize sender:sender];
}

- (void)_setTextColor:(UIColor *)color sender:(id)sender
{
    if (self.usesStandardContentView)
        [_contentView _setTextColorForWebView:color sender:sender];
}

- (void)_detectDataWithTypes:(WKDataDetectorTypes)types completionHandler:(dispatch_block_t)completion
{
#if ENABLE(DATA_DETECTION)
    _page->detectDataInAllFrames(fromWKDataDetectorTypes(types), [completion = makeBlockPtr(completion), weakPage = WeakPtr { _page.get() }](auto&& result) {
        if (RefPtr page = weakPage)
            page->setDataDetectionResult(WTF::move(result));
        if (completion)
            completion();
    });
#else
    UNUSED_PARAM(types);
    UNUSED_PARAM(completion);
#endif
}

- (void)_requestActivatedElementAtPosition:(CGPoint)position completionBlock:(void (^)(_WKActivatedElementInfo *))block
{
    auto infoRequest = WebKit::InteractionInformationRequest(WebCore::roundedIntPoint(position));
    infoRequest.includeSnapshot = true;

    [_contentView doAfterPositionInformationUpdate:[capturedBlock = makeBlockPtr(block)] (WebKit::InteractionInformationAtPosition information) {
        capturedBlock([_WKActivatedElementInfo activatedElementInfoWithInteractionInformationAtPosition:information userInfo:nil]);
    } forRequest:infoRequest];
}

- (void)didStartFormControlInteraction
{
    // For subclasses to override.
}

- (void)didEndFormControlInteraction
{
    // For subclasses to override.
}

- (void)didEnsurePositionInformationIsUpToDate
{
    // For subclasses to override.
}

- (void)_beginInteractiveObscuredInsetsChange
{
    ASSERT(!_isChangingObscuredInsetsInteractively);
    _isChangingObscuredInsetsInteractively = YES;
}

- (void)_endInteractiveObscuredInsetsChange
{
    ASSERT(_isChangingObscuredInsetsInteractively);
    _isChangingObscuredInsetsInteractively = NO;
    [self _cancelPendingVisibleContentRectUpdateTimer];
    [self _scheduleVisibleContentRectUpdate];
}

- (void)_hideContentUntilNextUpdate
{
    if (RefPtr area = _page->drawingArea())
        area->hideContentUntilAnyUpdate();
}

- (void)_beginAnimatedResizeWithUpdates:(void (^)(void))updateBlock
{
    bool hadPendingAnimatedResize = _perProcessState.dynamicViewportUpdateMode != WebKit::DynamicViewportUpdateMode::NotResizing;
    CGRect oldBounds = self.bounds;
    WebCore::FloatRect oldUnobscuredContentRect = _page->unobscuredContentRect();

    auto isOldBoundsValid = !CGRectIsEmpty(oldBounds) || !CGRectIsEmpty(_perProcessState.animatedResizeOldBounds);
    bool shouldPerformAnimatedResize = [&] {
        if (![self usesStandardContentView])
            return false;

        if (!_perProcessState.hasCommittedLoadForMainFrame)
            return false;

        if (!isOldBoundsValid)
            return false;

        if (oldUnobscuredContentRect.isEmpty())
            return false;

        if (_perProcessState.liveResizeParameters)
            return false;

#if HAVE(UI_WINDOW_SCENE_LIVE_RESIZE)
        if ([self _canBeginAutomaticLiveResize]) {
            auto sceneGeometry = self.window.windowScene.effectiveGeometry;
            if ([sceneGeometry respondsToSelector:@selector(isInteractivelyResizing)]) {
                if (sceneGeometry.isInteractivelyResizing)
                    return false;
            }
        }
#endif

        if (_page->isTakingSnapshotsForApplicationSuspension() && self._isDisplayingPDF)
            return false;

        return true;
    }();

    if (!shouldPerformAnimatedResize) {
        updateBlock();
        return;
    }

    WKWEBVIEW_RELEASE_LOG("%p (pageProxyID=%llu) -[WKWebView _beginAnimatedResizeWithUpdates:]", self, _page->identifier().toUInt64());

    _perProcessState.dynamicViewportUpdateMode = WebKit::DynamicViewportUpdateMode::ResizingWithAnimation;

    CGFloat oldMinimumEffectiveDeviceWidth;
    WebCore::IntDegrees oldOrientation;
    UIEdgeInsets oldObscuredInsets;
    if (!CGRectIsEmpty(_perProcessState.animatedResizeOldBounds)) {
        oldBounds = _perProcessState.animatedResizeOldBounds;
        oldMinimumEffectiveDeviceWidth = _animatedResizeOldMinimumEffectiveDeviceWidth;
        oldOrientation = _animatedResizeOldOrientation;
        oldObscuredInsets = _animatedResizeOldObscuredInsets;
        _perProcessState.animatedResizeOldBounds = { };
    } else {
        oldMinimumEffectiveDeviceWidth = [self _minimumEffectiveDeviceWidth];
        oldOrientation = activeOrientation(self);
        oldObscuredInsets = _obscuredInsets;
    }
    auto oldViewLayoutSize = [self activeViewLayoutSize:oldBounds];
    auto oldMinimumUnobscuredSize = activeMinimumUnobscuredSize(self, oldBounds);
    auto oldMaximumUnobscuredSize = activeMaximumUnobscuredSize(self, oldBounds);

    updateBlock();

    CGRect newBounds = self.bounds;
    auto newMinimumEffectiveDeviceWidth = [self _minimumEffectiveDeviceWidth];
    auto newViewLayoutSize = [self activeViewLayoutSize:newBounds];
    auto newMinimumUnobscuredSize = activeMinimumUnobscuredSize(self, newBounds);
    auto newMaximumUnobscuredSize = activeMaximumUnobscuredSize(self, newBounds);
    auto newOrientation = activeOrientation(self);
    UIEdgeInsets newObscuredInsets = _obscuredInsets;
    CGRect futureUnobscuredRectInSelfCoordinates = UIEdgeInsetsInsetRect(newBounds, _obscuredInsets);
    CGRect contentViewBounds = [_contentView bounds];

    if (CGRectIsEmpty(newBounds) || newViewLayoutSize.isEmpty() || CGRectIsEmpty(futureUnobscuredRectInSelfCoordinates) || CGRectIsEmpty(contentViewBounds)) {
        if (!CGRectIsEmpty(newBounds))
            [self _cancelAnimatedResize];
        else {
            _perProcessState.animatedResizeRemoteFramePresentationTimeoutTimer = nullptr;
            ++_currentDynamicViewportSizeUpdateID;
            _perProcessState.animatedResizeOldBounds = oldBounds;
            _animatedResizeOldMinimumEffectiveDeviceWidth = oldMinimumEffectiveDeviceWidth;
            _animatedResizeOldOrientation = oldOrientation;
            _animatedResizeOldObscuredInsets = oldObscuredInsets;
            _perProcessState.waitingForCommitAfterAnimatedResize = YES;
            _perProcessState.waitingForEndAnimatedResize = YES;
        }

        [self _frameOrBoundsMayHaveChanged];
        if (_overriddenLayoutParameters) {
            [self _dispatchSetViewLayoutSize:newViewLayoutSize];
            [self _dispatchSetMinimumUnobscuredSize:WebCore::FloatSize(newMinimumUnobscuredSize)];
            [self _dispatchSetDefaultUnobscuredSize:WebCore::FloatSize(newMaximumUnobscuredSize)];
            [self _dispatchSetMaximumUnobscuredSize:WebCore::FloatSize(newMaximumUnobscuredSize)];
        }
        if (_overridesInterfaceOrientation)
            [self _dispatchSetDeviceOrientation:newOrientation];

        return;
    }

    if (!hadPendingAnimatedResize
        && CGRectEqualToRect(oldBounds, newBounds)
        && oldViewLayoutSize == newViewLayoutSize
        && oldMinimumUnobscuredSize == newMinimumUnobscuredSize
        && oldMaximumUnobscuredSize == newMaximumUnobscuredSize
        && oldOrientation == newOrientation
        && oldMinimumEffectiveDeviceWidth == newMinimumEffectiveDeviceWidth
        && UIEdgeInsetsEqualToEdgeInsets(oldObscuredInsets, newObscuredInsets)) {
        [self _cancelAnimatedResize];
        return;
    }

    _resizeAnimationTransformAdjustments = CATransform3DIdentity;

    [self _ensureResizeAnimationView];

    CGSize contentSizeInContentViewCoordinates = contentViewBounds.size;
    [_scrollView setMinimumZoomScale:std::min(newViewLayoutSize.width() / contentSizeInContentViewCoordinates.width, [_scrollView minimumZoomScale])];
    [_scrollView setMaximumZoomScale:std::max(newViewLayoutSize.width() / contentSizeInContentViewCoordinates.width, [_scrollView maximumZoomScale])];

    // Compute the new scale to keep the current content width in the scrollview.
    CGFloat oldWebViewWidthInContentViewCoordinates = oldUnobscuredContentRect.width();
    _perProcessState.animatedResizeOriginalContentWidth = [&] {
#if HAVE(UIKIT_RESIZABLE_WINDOWS)
        if (self._isWindowResizingEnabled && !self._isDisplayingPDF)
            return contentSizeInContentViewCoordinates.width;
#endif
        return std::min(contentSizeInContentViewCoordinates.width, oldWebViewWidthInContentViewCoordinates);
    }();
    CGFloat targetScale = newViewLayoutSize.width() / _perProcessState.animatedResizeOriginalContentWidth;
    CGFloat resizeAnimationViewAnimationScale = targetScale / contentZoomScale(self);
    [_resizeAnimationView setTransform:CGAffineTransformMakeScale(resizeAnimationViewAnimationScale, resizeAnimationViewAnimationScale)];

    // Compute a new position to keep the content centered.
    CGPoint originalContentCenter = oldUnobscuredContentRect.center();
    CGPoint originalContentCenterInSelfCoordinates = [self convertPoint:originalContentCenter fromView:_contentView.get()];
    CGPoint futureUnobscuredRectCenterInSelfCoordinates = CGPointMake(futureUnobscuredRectInSelfCoordinates.origin.x + futureUnobscuredRectInSelfCoordinates.size.width / 2, futureUnobscuredRectInSelfCoordinates.origin.y + futureUnobscuredRectInSelfCoordinates.size.height / 2);

    CGPoint originalContentOffset = [_scrollView contentOffset];
    CGPoint contentOffset = originalContentOffset;
    contentOffset.x += (originalContentCenterInSelfCoordinates.x - futureUnobscuredRectCenterInSelfCoordinates.x);
    contentOffset.y += (originalContentCenterInSelfCoordinates.y - futureUnobscuredRectCenterInSelfCoordinates.y);

    // Limit the new offset within the scrollview, we do not want to rubber band programmatically.
    CGSize futureContentSizeInSelfCoordinates = CGSizeMake(contentSizeInContentViewCoordinates.width * targetScale, contentSizeInContentViewCoordinates.height * targetScale);
    CGFloat maxHorizontalOffset = futureContentSizeInSelfCoordinates.width - newBounds.size.width + _obscuredInsets.right;
    contentOffset.x = std::min(contentOffset.x, maxHorizontalOffset);
    CGFloat maxVerticalOffset = futureContentSizeInSelfCoordinates.height - newBounds.size.height + _obscuredInsets.bottom;
    contentOffset.y = std::min(contentOffset.y, maxVerticalOffset);

    contentOffset.x = std::max(contentOffset.x, -_obscuredInsets.left);
    contentOffset.y = std::max(contentOffset.y, -_obscuredInsets.top);

    // Make the top/bottom edges "sticky" within 1 pixel.
    if (oldUnobscuredContentRect.maxY() > contentSizeInContentViewCoordinates.height - 1)
        contentOffset.y = maxVerticalOffset;
    if (oldUnobscuredContentRect.y() < 1)
        contentOffset.y = [self _initialContentOffsetForScrollView].y;

    // FIXME: if we have content centered after double tap to zoom, we should also try to keep that rect in view.
    [_scrollView setContentSize:roundScrollViewContentSize(*_page, futureContentSizeInSelfCoordinates)];
    [_scrollView setContentOffset:contentOffset];

    CGRect visibleRectInContentCoordinates = [self convertRect:newBounds toView:_contentView.get()];
    CGRect unobscuredRectInContentCoordinates = [self convertRect:futureUnobscuredRectInSelfCoordinates toView:_contentView.get()];

    UIEdgeInsets unobscuredSafeAreaInsets = [self _unobscuredSafeAreaInsetForWebContent];
    WebCore::FloatBoxExtent unobscuredSafeAreaInsetsExtent { WebCore::narrowPrecisionToFloatFromCGFloat(unobscuredSafeAreaInsets.top), WebCore::narrowPrecisionToFloatFromCGFloat(unobscuredSafeAreaInsets.right), WebCore::narrowPrecisionToFloatFromCGFloat(unobscuredSafeAreaInsets.bottom), WebCore::narrowPrecisionToFloatFromCGFloat(unobscuredSafeAreaInsets.left) };

    _perProcessState.lastSentViewLayoutSize = newViewLayoutSize;
    _perProcessState.lastSentDeviceOrientation = newOrientation;
    _perProcessState.lastSentMinimumEffectiveDeviceWidth = newMinimumEffectiveDeviceWidth;

    _perProcessState.animatedResizeRemoteFramePresentationTimeoutTimer = nullptr;

    _page->dynamicViewportSizeUpdate({ newViewLayoutSize, [self _sizeResizedByInteractiveWidget:WebCore::FloatSize(newMinimumUnobscuredSize)], [self _sizeResizedByInteractiveWidget:WebCore::FloatSize(newMaximumUnobscuredSize)], visibleRectInContentCoordinates, unobscuredRectInContentCoordinates, futureUnobscuredRectInSelfCoordinates, unobscuredSafeAreaInsetsExtent, targetScale, newOrientation, newMinimumEffectiveDeviceWidth, ++_currentDynamicViewportSizeUpdateID });

    if (RefPtr drawingArea = _page->drawingArea())
        drawingArea->setSize(WebCore::IntSize(newBounds.size));

    _perProcessState.waitingForCommitAfterAnimatedResize = YES;
    _perProcessState.waitingForEndAnimatedResize = YES;

#if HAVE(LIQUID_GLASS)
    [self _updateFixedColorExtensionViewFrames];
#endif

    [self _updateViewportRelativeLayersOutOfBand];
}

- (void)_endAnimatedResize
{
    WKWEBVIEW_RELEASE_LOG("%p (pageProxyID=%llu) -[WKWebView _endAnimatedResize] dynamicViewportUpdateMode %d", self, _page->identifier().toUInt64(), std::to_underlying(_perProcessState.dynamicViewportUpdateMode));

    // If we already have an up-to-date layer tree, immediately complete
    // the resize. Otherwise, we will defer completion until we do.
    _perProcessState.waitingForEndAnimatedResize = NO;
    if (!_perProcessState.waitingForCommitAfterAnimatedResize)
        [self _didCompleteAnimatedResize];
}

- (void)_resizeWhileHidingContentWithUpdates:(void (^)(void))updateBlock
{
    WKWEBVIEW_RELEASE_LOG("%p (pageProxyID=%llu) -[WKWebView _resizeWhileHidingContentWithUpdates:]", self, _page->identifier().toUInt64());

    [self _beginAnimatedResizeWithUpdates:updateBlock];
    if (_perProcessState.dynamicViewportUpdateMode == WebKit::DynamicViewportUpdateMode::ResizingWithAnimation) {
        [_contentView setHidden:YES];
        _perProcessState.dynamicViewportUpdateMode = WebKit::DynamicViewportUpdateMode::ResizingWithDocumentHidden;
        
        // _resizeWhileHidingContentWithUpdates is used by itself; the client will
        // not call endAnimatedResize, so we can't wait for it.
        _perProcessState.waitingForEndAnimatedResize = NO;
    }
}

- (void)_setSuppressSoftwareKeyboard:(BOOL)suppressSoftwareKeyboard
{
    super._suppressSoftwareKeyboard = suppressSoftwareKeyboard;
    [_contentView updateSoftwareKeyboardSuppressionStateFromWebView];
}

// FIXME (<rdar://problem/80986330>): This method should be updated to take an image
// width in points (for consistency) and a completion handler with a UIImage parameter
// (to avoid redundant copies for PDFs), once it is no longer in use by internal clients.
- (void)_snapshotRectAfterScreenUpdates:(BOOL)afterScreenUpdates rectInViewCoordinates:(CGRect)rectInViewCoordinates intoImageOfWidth:(CGFloat)imageWidth completionHandler:(void(^)(CGImageRef))completionHandler
{
    if (self._shouldDeferGeometryUpdates) {
        // Defer snapshotting until after the current resize completes.
        _callbacksDeferredDuringResize.append([retainedSelf = retainPtr(self), afterScreenUpdates, rectInViewCoordinates, imageWidth, completionHandler = makeBlockPtr(completionHandler)] {
            [retainedSelf _snapshotRectAfterScreenUpdates:afterScreenUpdates rectInViewCoordinates:rectInViewCoordinates intoImageOfWidth:imageWidth completionHandler:completionHandler.get()];
        });
        return;
    }

    CGRect snapshotRectInContentCoordinates = [self convertRect:rectInViewCoordinates toView:self._currentContentView];
    CGFloat imageScale = imageWidth / snapshotRectInContentCoordinates.size.width;
    CGFloat imageHeight = imageScale * snapshotRectInContentCoordinates.size.height;
    CGSize imageSize = CGSizeMake(imageWidth, imageHeight);

#if HAVE(CORE_ANIMATION_RENDER_SERVER)
    // If we are hosted in a render server context and not hidden, and thus won't incur a significant penalty from paging in tiles, snapshot the view hierarchy directly.
    RetainPtr<NSString> displayName = self.window.screen.displayConfiguration.name;
    if (displayName && !self.window.hidden) {
        if (uint32_t contextID = self.layer.context.contextId) {
            TraceScope snapshotScope(RenderServerSnapshotStart, RenderServerSnapshotEnd);
            auto surface = WebCore::IOSurface::create(nullptr, WebCore::expandedIntSize(WebCore::FloatSize(imageSize)), WebCore::ColorSpace::SRGB(), WebCore::IOSurface::Name::Snapshot);
            if (!surface) {
                completionHandler(nullptr);
                return;
            }
            if (afterScreenUpdates)
                [CATransaction synchronize];
            CGFloat imageScaleInViewCoordinates = imageWidth / rectInViewCoordinates.size.width;
            CATransform3D transform = CATransform3DMakeScale(imageScaleInViewCoordinates, imageScaleInViewCoordinates, 1);
            transform = CATransform3DTranslate(transform, -rectInViewCoordinates.origin.x, -rectInViewCoordinates.origin.y, 0);

            if (CARenderServerSnapshot(MACH_PORT_NULL, @{
                kCASnapshotMode: kCASnapshotModeLayer,
                kCASnapshotDisplayName: displayName.get(),
                kCASnapshotContextId: @(contextID),
                kCASnapshotLayerId: @(reinterpret_cast<uint64_t>(self.layer)),
                kCASnapshotDestination: (__bridge id)surface->surface(),
                kCASnapshotOriginX: @(0),
                kCASnapshotOriginY: @(0),
                kCASnapshotTransform: @(transform),
                kCASnapshotTimeOffset: @(0),
            })) {
                completionHandler(WebCore::IOSurface::sinkIntoImage(WTF::move(surface)).get());
                return;
            }

            WKWEBVIEW_RELEASE_LOG("%p (pageProxyID=%llu) -[WKWebView _snapshotRectAfterScreenUpdates:rectInViewCoordinates:intoImageOfWidth:completionHandler:] - CARenderServerSnapshot failed (contextID=%u), falling back", self, _page->identifier().toUInt64(), contextID);
        } else
            WKWEBVIEW_RELEASE_LOG("%p (pageProxyID=%llu) -[WKWebView _snapshotRectAfterScreenUpdates:rectInViewCoordinates:intoImageOfWidth:completionHandler:] - skipping render server snapshot because contextID is 0, falling back", self, _page->identifier().toUInt64());
    }
#endif

    if (_customContentView) {
        UIGraphicsBeginImageContextWithOptions(imageSize, YES, 1);

        RetainPtr customContentView = _customContentView.get();
        [customContentView.get().backgroundColor set];
        UIRectFill(CGRectMake(0, 0, imageWidth, imageHeight));

        RetainPtr context = UIGraphicsGetCurrentContext();
        CGContextTranslateCTM(context.get(), -snapshotRectInContentCoordinates.origin.x * imageScale, -snapshotRectInContentCoordinates.origin.y * imageScale);
        CGContextScaleCTM(context.get(), imageScale, imageScale);
        [customContentView.get().layer renderInContext:context.get()];

        completionHandler(protect([protect(UIGraphicsGetImageFromCurrentImageContext()) CGImage]));

        UIGraphicsEndImageContext();
        return;
    }

    _page->takeSnapshot(WebCore::enclosingIntRect(snapshotRectInContentCoordinates), WebCore::expandedIntSize(WebCore::FloatSize(imageSize)), WebKit::SnapshotOption::ExcludeDeviceScaleFactor, [completionHandler = makeBlockPtr(completionHandler)](CGImageRef image) {
        completionHandler(image);
    });
}

- (void)_snapshotRect:(CGRect)rectInViewCoordinates intoImageOfWidth:(CGFloat)imageWidth completionHandler:(void(^)(CGImageRef))completionHandler
{
    [self _snapshotRectAfterScreenUpdates:NO rectInViewCoordinates:rectInViewCoordinates intoImageOfWidth:imageWidth completionHandler:completionHandler];
}

- (void)_overrideLayoutParametersWithMinimumLayoutSize:(CGSize)minimumLayoutSize maximumUnobscuredSizeOverride:(CGSize)maximumUnobscuredSizeOverride
{
    [self _overrideLayoutParametersWithMinimumLayoutSize:minimumLayoutSize minimumUnobscuredSizeOverride:minimumLayoutSize maximumUnobscuredSizeOverride:maximumUnobscuredSizeOverride];
}

- (void)_overrideLayoutParametersWithMinimumLayoutSize:(CGSize)minimumLayoutSize minimumUnobscuredSizeOverride:(CGSize)minimumUnobscuredSizeOverride maximumUnobscuredSizeOverride:(CGSize)maximumUnobscuredSizeOverride
{
    LOG_WITH_STREAM(VisibleRects, stream << "-[WKWebView " << _page->identifier() << " _overrideLayoutParametersWithMinimumLayoutSize:" << WebCore::FloatSize(minimumLayoutSize) << " minimumUnobscuredSizeOverride:" << WebCore::FloatSize(minimumUnobscuredSizeOverride) << " maximumUnobscuredSizeOverride:" << WebCore::FloatSize(maximumUnobscuredSizeOverride) << "]");

    if (minimumLayoutSize.width < 0 || minimumLayoutSize.height < 0)
        RELEASE_LOG_FAULT(VisibleRects, "%s: Error: attempting to override layout parameters with negative width or height: %@", __PRETTY_FUNCTION__, NSStringFromCGSize(minimumLayoutSize));

    OverriddenLayoutParameters overriddenLayoutParameters;

    overriddenLayoutParameters.viewLayoutSize = CGSizeMake(std::max<CGFloat>(0, minimumLayoutSize.width), std::max<CGFloat>(0, minimumLayoutSize.height));

    ASSERT((!self.bounds.size.width || minimumUnobscuredSizeOverride.width <= self.bounds.size.width) && (!self.bounds.size.height || minimumUnobscuredSizeOverride.height <= self.bounds.size.height));
    overriddenLayoutParameters.minimumUnobscuredSize = minimumUnobscuredSizeOverride;

    ASSERT((!self.bounds.size.width || maximumUnobscuredSizeOverride.width <= self.bounds.size.width) && (!self.bounds.size.height || maximumUnobscuredSizeOverride.height <= self.bounds.size.height));
    overriddenLayoutParameters.maximumUnobscuredSize = maximumUnobscuredSizeOverride;

    _overriddenLayoutParameters = overriddenLayoutParameters;

    if (self._shouldDispatchOverridenLayoutParametersImmediately) {
        [self _dispatchSetViewLayoutSize:WebCore::FloatSize(overriddenLayoutParameters.viewLayoutSize)];
        [self _dispatchSetMinimumUnobscuredSize:WebCore::FloatSize(overriddenLayoutParameters.minimumUnobscuredSize)];
        [self _dispatchSetDefaultUnobscuredSize:WebCore::FloatSize(overriddenLayoutParameters.maximumUnobscuredSize)];
        [self _dispatchSetMaximumUnobscuredSize:WebCore::FloatSize(overriddenLayoutParameters.maximumUnobscuredSize)];
    }
}

- (BOOL)_shouldDispatchOverridenLayoutParametersImmediately
{
    return !self._shouldDeferGeometryUpdates && !_perProcessState.firstTransactionIDAfterObscuredInsetChange;
}

- (void)_clearOverrideLayoutParameters
{
    _overriddenLayoutParameters = std::nullopt;

    _page->setMinimumUnobscuredSize({ });
    _page->setDefaultUnobscuredSize({ });
    _page->setMaximumUnobscuredSize({ });
}

static std::optional<WebCore::ViewportArguments> viewportArgumentsFromDictionary(NSDictionary<NSString *, NSString *> *viewportArgumentPairs, bool metaViewportInteractiveWidgetEnabled, bool perEdgeViewportFitEnabled)
{
    if (!viewportArgumentPairs)
        return std::nullopt;

    WebCore::ViewportArguments viewportArguments(WebCore::ViewportArguments::Type::ViewportMeta);

    [viewportArgumentPairs enumerateKeysAndObjectsUsingBlock:makeBlockPtr([&] (NSString *key, NSString *value, BOOL* stop) {
        if (![key isKindOfClass:[NSString class]] || ![value isKindOfClass:[NSString class]])
            [NSException raise:NSInvalidArgumentException format:@"-[WKWebView _overrideViewportWithArguments:]: Keys and values must all be NSStrings."];
        String keyString = key;
        String valueString = value;
        WebCore::setViewportFeature(viewportArguments, keyString, valueString, metaViewportInteractiveWidgetEnabled, perEdgeViewportFitEnabled, [](WebCore::ViewportErrorCode, const String& errorMessage) {
            SAFE_WTFLOGALWAYS("-[WKWebView _overrideViewportWithArguments:]: Error parsing viewport argument: %s", errorMessage);
        });
    }).get()];

    return viewportArguments;
}

- (void)_overrideViewportWithArguments:(NSDictionary<NSString *, NSString *> *)arguments
{
    if (!_page)
        return;

    Ref preferences = _page->preferences();
    _page->setOverrideViewportArguments(viewportArgumentsFromDictionary(arguments, preferences->metaViewportInteractiveWidgetEnabled(), preferences->perEdgeViewportFitEnabled()));
}

- (UIView *)_viewForFindUI
{
    return [self viewForZoomingInScrollView:[self scrollView]];
}

- (void)_setOverlaidAccessoryViewsInset:(CGSize)inset
{
    [_customContentView web_setOverlaidAccessoryViewsInset:inset];
}

- (void (^)(void))_retainActiveFocusedState
{
    ++_activeFocusedStateRetainCount;
    // FIXME: Use something like CompletionHandlerCallChecker to ensure that the returned block is called before it's released.
    return adoptNS([[weakSelf = WeakObjCPtr { self }] {
        RetainPtr strongSelf = weakSelf.get();
        if (!strongSelf)
            return;
        if (strongSelf->_activeFocusedStateRetainCount)
            --strongSelf->_activeFocusedStateRetainCount;
    } copy]).autorelease();
}

- (void)_becomeFirstResponderWithSelectionMovingForward:(BOOL)selectingForward completionHandler:(void (^)(BOOL didBecomeFirstResponder))completionHandler
{
    [_contentView _becomeFirstResponderWithSelectionMovingForward:selectingForward completionHandler:[completionHandler = makeBlockPtr(completionHandler)](BOOL didBecomeFirstResponder) {
        if (completionHandler)
            completionHandler(didBecomeFirstResponder);
    }];
}

- (id)_snapshotLayerContentsForBackForwardListItem:(WKBackForwardListItem *)item
{
    if (_page->backForwardList().currentItem() == &item._item)
        _page->recordNavigationSnapshot(*_page->backForwardList().currentItem());

    if (RefPtr viewSnapshot = item._item.snapshot())
        return viewSnapshot->asLayerContents();

    return nil;
}

- (NSArray *)_dataDetectionResults
{
#if ENABLE(DATA_DETECTION)
    return [_contentView _dataDetectionResults];
#else
    return nil;
#endif
}

- (void)_accessibilityRetrieveRectsAtSelectionOffset:(NSInteger)offset withText:(NSString *)text completionHandler:(void (^)(NSArray<NSValue *> *rects))completionHandler
{
    [_contentView _accessibilityRetrieveRectsAtSelectionOffset:offset withText:text completionHandler:[capturedCompletionHandler = makeBlockPtr(completionHandler)] (const Vector<WebCore::SelectionGeometry>& selectionRects) {
        if (!capturedCompletionHandler)
            return;
        capturedCompletionHandler(createNSArray(selectionRects, [] (auto& rect) {
            return [NSValue valueWithCGRect:rect.rect()];
        }).get());
    }];
}

- (void)_accessibilityStoreSelection
{
    [_contentView _accessibilityStoreSelection];
}

- (void)_accessibilityClearSelection
{
    [_contentView _accessibilityClearSelection];
}

- (void)_accessibilityRetrieveSpeakSelectionContent
{
    [_contentView accessibilityRetrieveSpeakSelectionContent];
}

// This method is for subclasses to override.
// Currently it's only in TestRunnerWKWebView.
- (void)_accessibilityDidGetSpeakSelectionContent:(NSString *)content
{
}

- (_WKEffectivePageAppearance)_effectivePageAppearance
{
    switch (_page->effectivePageAppearance()) {
    case WebKit::WebPageProxy::EffectivePageAppearance::Unknown:
        return _WKEffectivePageAppearanceUnknown;
    case WebKit::WebPageProxy::EffectivePageAppearance::Light:
        return _WKEffectivePageAppearanceLight;
    case WebKit::WebPageProxy::EffectivePageAppearance::Dark:
        return _WKEffectivePageAppearanceDark;
    }
    ASSERT_NOT_REACHED();
    return _WKEffectivePageAppearanceUnknown;
}

- (_WKContentInversion)_contentInversionForAccessibility
{
    switch (_page->contentInversion()) {
    case WebKit::ContentInversion::System:
        return _WKContentInversionSystem;
    case WebKit::ContentInversion::Inverted:
        return _WKContentInversionInverted;
    case WebKit::ContentInversion::NotInverted:
        return _WKContentInversionNotInverted;
    }
    ASSERT_NOT_REACHED();
    return _WKContentInversionSystem;
}

- (void)_setContentInversionForAccessibility:(_WKContentInversion)contentInversion
{
    _page->setContentInversion([&] {
        switch (contentInversion) {
        case _WKContentInversionSystem:
            return WebKit::ContentInversion::System;
        case _WKContentInversionInverted:
            return WebKit::ContentInversion::Inverted;
        case _WKContentInversionNotInverted:
            return WebKit::ContentInversion::NotInverted;
        }
        ASSERT_NOT_REACHED();
        return WebKit::ContentInversion::System;
    }());
}

- (UIView *)_fullScreenPlaceholderView
{
#if ENABLE(FULLSCREEN_API)
    return [_fullScreenWindowController webViewPlaceholder];
#endif // ENABLE(FULLSCREEN_API)
    return nil;
}

- (void)_willOpenAppLink
{
    if (_page)
        _page->willOpenAppLink();
}

- (void)_isNavigatingToAppBoundDomain:(void(^)(BOOL))completionHandler
{
    _page->isNavigatingToAppBoundDomainTesting([completionHandler = makeBlockPtr(completionHandler)] (bool isAppBound) {
        completionHandler(isAppBound);
    });
}

- (void)_isForcedIntoAppBoundMode:(void(^)(BOOL))completionHandler
{
    _page->isForcedIntoAppBoundModeTesting([completionHandler = makeBlockPtr(completionHandler)] (bool isForcedIntoAppBoundMode) {
        completionHandler(isForcedIntoAppBoundMode);
    });
}

#if HAVE(UIFINDINTERACTION)

- (BOOL)_findInteractionEnabled
{
    return _findInteractionEnabled;
}

- (void)_setFindInteractionEnabled:(BOOL)enabled
{
    [self setFindInteractionEnabled:enabled];
}

- (_UIFindInteraction *)_findInteraction
{
    return (_UIFindInteraction *)_findInteraction.get();
}

- (UITextRange *)selectedTextRange
{
    return nil;
}

ALLOW_DEPRECATED_IMPLEMENTATIONS_BEGIN
- (NSInteger)offsetFromPosition:(UITextPosition *)from toPosition:(UITextPosition *)toPosition inDocument:(UITextSearchDocumentIdentifier)document
{
    return [_contentView offsetFromPosition:from toPosition:toPosition inDocument:document];
}
ALLOW_DEPRECATED_IMPLEMENTATIONS_END

- (NSComparisonResult)compareFoundRange:(UITextRange *)fromRange toRange:(UITextRange *)toRange inDocument:(UITextSearchDocumentIdentifier)document
{
    return [_contentView compareFoundRange:fromRange toRange:toRange inDocument:document];
}

- (void)performTextSearchWithQueryString:(NSString *)string usingOptions:(UITextSearchOptions *)options resultAggregator:(id<UITextSearchAggregator>)aggregator
{
    [[self _searchableObject] performTextSearchWithQueryString:string usingOptions:options resultAggregator:aggregator];
}

- (void)replaceFoundTextInRange:(UITextRange *)range inDocument:(UITextSearchDocumentIdentifier)document withText:(NSString *)replacementText
{
    [_contentView replaceFoundTextInRange:range inDocument:document withText:replacementText];
}

- (void)decorateFoundTextRange:(UITextRange *)range inDocument:(UITextSearchDocumentIdentifier)document usingStyle:(UITextSearchFoundTextStyle)style
{
    [_contentView decorateFoundTextRange:range inDocument:document usingStyle:style];
}

- (void)scrollRangeToVisible:(UITextRange *)range inDocument:(UITextSearchDocumentIdentifier)document
{
    [_contentView scrollRangeToVisible:range inDocument:document];
}

- (void)clearAllDecoratedFoundText
{
    [_contentView clearAllDecoratedFoundText];
}

- (void)didBeginTextSearchOperation
{
    [_contentView didBeginTextSearchOperation];
}

- (void)didEndTextSearchOperation
{
    [_contentView didEndTextSearchOperation];
}

- (void)_requestRectForFoundTextRange:(UITextRange *)ranges completionHandler:(void (^)(CGRect rect))completionHandler
{
    [_contentView requestRectForFoundTextRange:ranges completionHandler:completionHandler];
}

- (UIFindSession *)findInteraction:(UIFindInteraction *)interaction sessionForView:(UIView *)view
{
    auto findSession = adoptNS([[UITextSearchingFindSession alloc] initWithSearchableObject:[self _searchableObject]]);
    return findSession.autorelease();
}

- (void)findInteraction:(UIFindInteraction *)interaction didBeginFindSession:(UIFindSession *)session
{
    if ([self _searchableObject] == _contentView.get())
        [_contentView didBeginTextSearchOperation];
}

- (void)findInteraction:(UIFindInteraction *)interaction didEndFindSession:(UIFindSession *)session
{
    if ([self _searchableObject] == _contentView.get())
        [_contentView didEndTextSearchOperation];
}

- (void)_addLayerForFindOverlay
{
    if (!_page || _perProcessState.pendingFindLayerID || _perProcessState.committedFindLayerID)
        return;

    _page->addLayerForFindOverlay([weakSelf = WeakObjCPtr<WKWebView>(self)] (std::optional<WebCore::PlatformLayerIdentifier> layerID) {
        auto strongSelf = weakSelf.get();
        if (strongSelf)
            strongSelf->_perProcessState.pendingFindLayerID = layerID;
    });
}

- (void)_removeLayerForFindOverlay
{
    if (!_page)
        return;

    if (!_perProcessState.pendingFindLayerID && !_perProcessState.committedFindLayerID)
        return;

    _perProcessState.pendingFindLayerID = std::nullopt;
    _perProcessState.committedFindLayerID = std::nullopt;

    // A reply after a main frame process swap must not detach the find overlay of the new drawing area.
    WeakPtr drawingArea { dynamicDowncast<WebKit::RemoteLayerTreeDrawingAreaProxyIOS>(_page->drawingArea()) };
    _page->removeLayerForFindOverlay([weakSelf = WeakObjCPtr<WKWebView>(self), drawingArea = WTF::move(drawingArea)] {
        if (RefPtr protectedDrawingArea = drawingArea)
            protectedDrawingArea->didRemoveLayerForFindOverlay();

        auto strongSelf = weakSelf.get();
        if (!strongSelf)
            return;

        [strongSelf _didRemoveLayerForFindOverlay];
    });
}

- (CALayer *)_layerForFindOverlay
{
    if (!_page || !_perProcessState.committedFindLayerID)
        return nil;

    if (RefPtr drawingArea = _page->drawingArea()) {
        RetainPtr layer = downcast<WebKit::RemoteLayerTreeDrawingAreaProxy>(*drawingArea).remoteLayerTreeHost().layerForID(*_perProcessState.committedFindLayerID);
        return layer.autorelease();
    }

    return nil;
}

#endif // HAVE(UIFINDINTERACTION)

- (UITextInputTraits *)_textInputTraits
{
    if (self.usesStandardContentView)
        return [_contentView textInputTraitsForWebView];

    return nil;
}

@end // WKWebView (WKPrivateIOS)

@implementation WKWebView (WKViewInternalIOS_SwiftNonObjCxxSupport)

- (BOOL)_allowsMagnification
{
    return _allowsMagnification;
}

- (void)_setAllowsMagnification:(BOOL)allowsMagnification
{
    _allowsMagnification = allowsMagnification;
    [_contentView _updateDoubleTapGestureRecognizerEnablement];
}

@end

#if ENABLE(FULLSCREEN_API)

@implementation WKWebView (FullScreenAPI_Private)

- (BOOL)hasFullScreenWindowController
{
    return !!_fullScreenWindowController;
}

- (void)closeFullScreenWindowController
{
    if (!_fullScreenWindowController)
        return;

    [_fullScreenWindowController close];
    _fullScreenWindowController = nullptr;
}

@end

@implementation WKWebView (FullScreenAPI_Internal)

- (WKFullScreenWindowController *)fullScreenWindowController
{
    if (!_fullScreenWindowController)
        _fullScreenWindowController = adoptNS([[WKFullScreenWindowController alloc] initWithWebView:self]);

    return _fullScreenWindowController.get();
}

#if PLATFORM(VISION)

- (UIMenu *)fullScreenWindowSceneDimmingAction
{
    UIDeferredMenuElement *deferredMenu = [UIDeferredMenuElement elementWithUncachedProvider:[weakSelf = WeakObjCPtr<WKWebView>(self)] (void (^completion)(NSArray<UIMenuElement *> *)) {
        auto strongSelf = weakSelf.get();
        if (!strongSelf) {
            completion(@[ ]);
            return;
        }

        UIAction *dimmingAction = [UIAction actionWithTitle:WEB_UI_STRING("Auto Dimming", "Menu item label to toggle automatic scene dimming in fullscreen (visionOS only)").createNSString().get() image:[UIImage _systemImageNamed:@"circle.lefthalf.dotted.inset.half.filled"] identifier:nil handler:[weakSelf] (UIAction *) {
            auto strongSelf = weakSelf.get();
            if (!strongSelf)
                return;

            [strongSelf->_fullScreenWindowController toggleSceneDimming];
        }];
        dimmingAction.state = [strongSelf->_fullScreenWindowController prefersSceneDimming] ? UIMenuElementStateOn : UIMenuElementStateOff;

        completion(@[ dimmingAction ]);
    }];

    return [UIMenu menuWithTitle:@"" image:nil identifier:nil options:UIMenuOptionsDisplayInline children:@[ deferredMenu ]];
}

#endif // PLATFORM(VISION)

@end


#if PLATFORM(VISION)
@implementation WKWebView(WKPrivateVision)
- (NSString *)_defaultSTSLabel
{
    return nsStringNilIfNull(_page->defaultSpatialTrackingLabel()).autorelease();
}

- (void)_setDefaultSTSLabel:(NSString *)defaultSTSLabel
{
    _page->setDefaultSpatialTrackingLabel(defaultSTSLabel);
}

- (void)_enterExternalPlaybackForNowPlayingMediaSessionWithEnterCompletionHandler:(void (^)(UIViewController *nowPlayingViewController, NSError *error))enterHandler exitCompletionHandler:(void (^)(NSError *error))exitHandler
{
    if (!_page) {
        enterHandler(nil, [NSError errorWithDomain:WKErrorDomain code:WKErrorUnknown userInfo:nil]);
        exitHandler([NSError errorWithDomain:WKErrorDomain code:WKErrorUnknown userInfo:nil]);
        return;
    }

    _page->enterExternalPlaybackForNowPlayingMediaSession([handler = makeBlockPtr(enterHandler)](bool entered, UIViewController *viewController) {
        if (entered)
            handler(viewController, nil);
        else
            handler(nil, createNSError(WKErrorUnknown).get());
    }, [handler = makeBlockPtr(exitHandler)](bool success) {
        handler(success ? nil : createNSError(WKErrorUnknown).get());
    });
}

- (void)_exitExternalPlayback
{
    if (!_page)
        return;

    _page->exitExternalPlayback();
}
@end
#endif

#endif // ENABLE(FULLSCREEN_API)

#if HAVE(UIKIT_PRINTING)

@implementation WKWebView (_WKWebViewPrintFormatter)

- (Class)_printFormatterClass
{
    return [_WKWebViewPrintFormatter class];
}

@end

#endif // HAVE(UIKIT_PRINTING)

#if ENABLE(TWO_PHASE_CLICKS)

@implementation WKWebView (TwoPhaseClicks)

- (void)_didNotHandleTapAsClick:(const WebCore::IntPoint&)point
{
    [_contentView _didNotHandleTapAsClick:point];
}

- (void)_didHandleTapAsHover
{
    [_contentView _didHandleTapAsHover];
}

- (void)_didCompleteSyntheticClick
{
    [_contentView _didCompleteSyntheticClick];
}

- (void)_commitPotentialTapFailed
{
    [_contentView _commitPotentialTapFailed];
}

- (void)_didGetTapHighlightGeometries:(WebKit::TapIdentifier)requestID color:(const WebCore::Color&)color quads:(const Vector<WebCore::FloatQuad>&)highlightedQuads cornerRadii:(WebCore::CornerRadii&&)cornerRadii nodeHasBuiltInClickHandling:(BOOL)nodeHasBuiltInClickHandling
{
    [_contentView _didGetTapHighlightForRequest:requestID color:color quads:highlightedQuads cornerRadii:WTF::move(cornerRadii) nodeHasBuiltInClickHandling:nodeHasBuiltInClickHandling];
}

- (BOOL)_isPotentialTapInProgress
{
    return [_contentView isPotentialTapInProgress];
}

- (void)_disableDoubleTapGesturesDuringTapIfNecessary:(WebKit::TapIdentifier)requestID
{
    [_contentView _disableDoubleTapGesturesDuringTapIfNecessary:requestID];
}

- (void)_handleSmartMagnificationInformationForPotentialTap:(WebKit::TapIdentifier)requestID renderRect:(const WebCore::FloatRect&)renderRect fitEntireRect:(BOOL)fitEntireRect viewportMinimumScale:(double)viewportMinimumScale viewportMaximumScale:(double)viewportMaximumScale nodeIsRootLevel:(BOOL)nodeIsRootLevel nodeIsPluginElement:(BOOL)nodeIsPluginElement
{
    [_contentView _handleSmartMagnificationInformationForPotentialTap:requestID renderRect:renderRect fitEntireRect:fitEntireRect viewportMinimumScale:viewportMinimumScale viewportMaximumScale:viewportMaximumScale nodeIsRootLevel:nodeIsRootLevel nodeIsPluginElement:nodeIsPluginElement];
}

@end

#endif // ENABLE(TWO_PHASE_CLICKS)

#undef WKWEBVIEW_RELEASE_LOG

_WKTapHandlingResult wkTapHandlingResult(WebKit::TapHandlingResult result)
{
    switch (result) {
    case WebKit::TapHandlingResult::DidNotHandleTapAsClick:
        return _WKTapHandlingResultDidNotHandleTapAsClick;
    case WebKit::TapHandlingResult::NonMeaningfulClick:
        return _WKTapHandlingResultNonMeaningfulClick;
    case WebKit::TapHandlingResult::MeaningfulClick:
        return _WKTapHandlingResultMeaningfulClick;
    }
    ASSERT_NOT_REACHED();
    return _WKTapHandlingResultDidNotHandleTapAsClick;
}

#endif // PLATFORM(IOS_FAMILY)
