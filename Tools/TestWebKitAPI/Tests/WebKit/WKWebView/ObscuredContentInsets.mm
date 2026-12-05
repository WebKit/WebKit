/*
 * Copyright (C) 2016-2024 Apple Inc. All rights reserved.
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

#import "Helpers/PlatformUtilities.h"
#import "Helpers/cocoa/SiteIsolationTestUtilities.h"
#import "Helpers/cocoa/TestCocoa.h"
#import "Helpers/cocoa/TestCocoaImageAndCocoaColor.h"
#import "Helpers/cocoa/TestNavigationDelegate.h"
#import "Helpers/cocoa/TestUIDelegate.h"
#import "Helpers/cocoa/TestWKWebView.h"
#import <WebCore/ColorCocoa.h>
#import <WebCore/ColorSerialization.h>
#import <WebKit/WKPreferencesPrivate.h>
#import <WebKit/WKWebViewConfigurationPrivate.h>
#import <WebKit/WKWebViewPrivate.h>
#import <WebKit/WKWebViewPrivateForTesting.h>
#import <wtf/RetainPtr.h>

#if PLATFORM(IOS_FAMILY)
#import <WebKit/WKWebViewPrivateForTestingIOS.h>
#endif

#if PLATFORM(MAC)

#import "Helpers/mac/AppKitSPI.h"

#if ENABLE(CONTENT_INSET_BACKGROUND_FILL)

@interface TopScrollPocketObserver : NSObject
@property (nonatomic, readonly) NSUInteger changeCount;
- (instancetype)initWithWebView:(WKWebView *)webView;
@end

@implementation TopScrollPocketObserver {
    RetainPtr<WKWebView> _webView;
    NSUInteger _changeCount;
}

- (instancetype)initWithWebView:(WKWebView *)webView
{
    if (self = [super init]) {
        _webView = webView;
        [_webView addObserver:self forKeyPath:@"_topScrollPocket" options:NSKeyValueObservingOptionNew context:nil];
    }
    return self;
}

- (void)dealloc
{
    if (_webView) {
        [_webView removeObserver:self forKeyPath:@"_topScrollPocket"];
        _webView = nil;
    }

    [super dealloc];
}

- (void)observeValueForKeyPath:(NSString *)keyPath ofObject:(id)object change:(NSDictionary<NSKeyValueChangeKey, id> *)change context:(void *)context
{
    if ([keyPath isEqualToString:@"_topScrollPocket"])
        _changeCount++;
}

- (NSUInteger)changeCount
{
    return _changeCount;
}

@end

#endif // ENABLE(CONTENT_INSET_BACKGROUND_FILL)

@interface WKWebView (ObscuredContentInsets) <NSScrollViewSeparatorTrackingAdapter>
@end

#endif // PLATFORM(MAC)

namespace TestWebKitAPI {

#if PLATFORM(MAC)

TEST(TopContentInset, Fullscreen)
{
    RetainPtr<WKWebViewConfiguration> configuration = adoptNS([[WKWebViewConfiguration alloc] init]);
    [configuration preferences].elementFullscreenEnabled = YES;
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 100, 100) configuration:configuration.get()]);

    bool receivedLoadedMessage = false;
    bool receivedFullscreenChangeMessage = false;
    [webView performAfterReceivingMessage:@"load" action:[&] {
        receivedLoadedMessage = true;
    }];
    [webView performAfterReceivingMessage:@"fullscreenchange" action:[&] {
        receivedFullscreenChangeMessage = true;
    }];
    [webView _setTopContentInset:10];
    [webView _setAutomaticallyAdjustsContentInsets:NO];

    RetainPtr<NSWindow> window = adoptNS([[NSWindow alloc] initWithContentRect:[webView frame] styleMask:NSWindowStyleMaskBorderless backing:NSBackingStoreBuffered defer:NO]);
    [[window contentView] addSubview:webView.get()];
    [window makeKeyAndOrderFront:nil];

    NSURLRequest *request = [NSURLRequest requestWithURL:[NSBundle.test_resourcesBundle URLForResource:@"FullscreenTopContentInset" withExtension:@"html"]];
    [webView loadRequest:request];
    TestWebKitAPI::Util::run(&receivedLoadedMessage);

    NSEvent *event = [NSEvent mouseEventWithType:NSEventTypeLeftMouseDown location:NSMakePoint(5, 5) modifierFlags:0 timestamp:0 windowNumber:window.get().windowNumber context:0 eventNumber:0 clickCount:0 pressure:0];
    [webView mouseDown:event];

    TestWebKitAPI::Util::run(&receivedFullscreenChangeMessage);
    ASSERT_EQ(window.get().screen.frame.size.width, webView.get().frame.size.width);
    ASSERT_EQ(window.get().screen.frame.size.height + webView.get()._topContentInset, webView.get().frame.size.height);

    receivedFullscreenChangeMessage = false;
    [webView mouseDown:event];
    TestWebKitAPI::Util::run(&receivedFullscreenChangeMessage);
    ASSERT_EQ(10, webView.get()._topContentInset);
}

TEST(TopContentInset, AutomaticAdjustment)
{
    RetainPtr<WKWebViewConfiguration> configuration = adoptNS([[WKWebViewConfiguration alloc] init]);
    RetainPtr<WKWebView> webView = adoptNS([[WKWebView alloc] initWithFrame:NSMakeRect(0, 0, 400, 400) configuration:configuration.get()]);

    RetainPtr<NSWindow> window = adoptNS([[NSWindow alloc] initWithContentRect:NSMakeRect(0, 0, 400, 400) styleMask:(NSWindowStyleMaskTitled | NSWindowStyleMaskFullSizeContentView) backing:NSBackingStoreBuffered defer:NO]);
    [[window contentView] addSubview:webView.get()];
    [window makeKeyAndOrderFront:nil];

    [webView loadHTMLString:@"" baseURL:nil];
    [webView _test_waitForDidFinishNavigation];

    ASSERT_GT(webView.get()._topContentInset, 10);
}

TEST(TopContentInset, AutomaticAdjustmentDisabled)
{
    RetainPtr<WKWebViewConfiguration> configuration = adoptNS([[WKWebViewConfiguration alloc] init]);
    RetainPtr<WKWebView> webView = adoptNS([[WKWebView alloc] initWithFrame:NSMakeRect(0, 0, 400, 400) configuration:configuration.get()]);
    [webView _setAutomaticallyAdjustsContentInsets:NO];

    RetainPtr<NSWindow> window = adoptNS([[NSWindow alloc] initWithContentRect:NSMakeRect(0, 0, 400, 400) styleMask:(NSWindowStyleMaskTitled | NSWindowStyleMaskFullSizeContentView) backing:NSBackingStoreBuffered defer:NO]);
    [[window contentView] addSubview:webView.get()];
    [window makeKeyAndOrderFront:nil];

    [webView loadHTMLString:@"" baseURL:nil];
    [webView _test_waitForDidFinishNavigation];

    ASSERT_EQ(webView.get()._topContentInset, 0);
}

TEST(TopContentInset, AutomaticAdjustmentDoesNotAffectInsetViews)
{
    RetainPtr<WKWebViewConfiguration> configuration = adoptNS([[WKWebViewConfiguration alloc] init]);
    RetainPtr<WKWebView> webView = adoptNS([[WKWebView alloc] initWithFrame:NSMakeRect(100, 100, 200, 200) configuration:configuration.get()]);

    RetainPtr<NSWindow> window = adoptNS([[NSWindow alloc] initWithContentRect:NSMakeRect(0, 0, 400, 400) styleMask:(NSWindowStyleMaskTitled | NSWindowStyleMaskFullSizeContentView) backing:NSBackingStoreBuffered defer:NO]);
    [[window contentView] addSubview:webView.get()];
    [window makeKeyAndOrderFront:nil];

    [webView loadHTMLString:@"" baseURL:nil];
    [webView _test_waitForDidFinishNavigation];

    ASSERT_EQ(webView.get()._topContentInset, 0);
}

TEST(ObscuredContentInsets, SetAndGetObscuredContentInsets)
{
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600)]);
    [webView _setAutomaticallyAdjustsContentInsets:NO];

    auto initialInsets = NSEdgeInsetsMake(100, 150, 0, 10);
    [webView setObscuredContentInsets:initialInsets];
    [webView synchronouslyLoadTestPageNamed:@"simple"];
    EXPECT_TRUE(NSEdgeInsetsEqual([webView _obscuredContentInsets], initialInsets));

    auto finalInsets = NSEdgeInsetsMake(50, 100, 0, 10);
    [webView setObscuredContentInsets:finalInsets];
    EXPECT_TRUE(NSEdgeInsetsEqual([webView _obscuredContentInsets], finalInsets));
}

TEST(ObscuredContentInsets, ScrollViewFrameWithObscuredInsets)
{
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600)]);

    [webView setObscuredContentInsets:NSEdgeInsetsMake(100, 150, 30, 10)];
    [webView synchronouslyLoadTestPageNamed:@"simple"];

    EXPECT_EQ([webView scrollViewFrame], NSMakeRect(150, 0, 640, 600));
}

#endif // PLATFORM(MAC)

#if ENABLE(CONTENT_INSET_BACKGROUND_FILL)

#if PLATFORM(MAC)

TEST(ObscuredContentInsets, ResizeScrollPocketWithoutHorizontalBannerView)
{
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 400, 600)]);
#if ENABLE(HORIZONTAL_BANNER_VIEW_OVERLAYS)
    [webView _disableColorExtensionBehaviorForHorizontalBannerViewOverlaysForTesting];
#endif
    [webView setObscuredContentInsets:NSEdgeInsetsMake(100, 100, 0, 0)];
    [webView synchronouslyLoadTestPageNamed:@"simple"];
    [webView waitForNextPresentationUpdate];
    EXPECT_EQ(NSMakeRect(0, 0, 400, 100), [webView _topScrollPocket].frame);

    [webView setFrame:NSMakeRect(0, 0, 800, 600)];
    [webView waitForNextVisibleContentRectUpdate];
    [webView waitForNextPresentationUpdate];
    EXPECT_EQ(NSMakeRect(0, 0, 800, 100), [webView _topScrollPocket].frame);
}

#if ENABLE(HORIZONTAL_BANNER_VIEW_OVERLAYS)

TEST(ObscuredContentInsets, ResizeScrollPocketWithHorizontalBannerView)
{
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 400, 600)]);
    [webView _enableColorExtensionBehaviorForHorizontalBannerViewOverlaysForTesting];
    [webView setObscuredContentInsets:NSEdgeInsetsMake(100, 100, 0, 0)];
    [webView synchronouslyLoadTestPageNamed:@"simple"];
    [webView waitForNextPresentationUpdate];
    EXPECT_EQ(NSMakeRect(100, 0, 300, 100), [webView _topScrollPocket].frame);

    [webView setFrame:NSMakeRect(0, 0, 800, 600)];
    [webView waitForNextVisibleContentRectUpdate];
    [webView waitForNextPresentationUpdate];
    EXPECT_EQ(NSMakeRect(100, 0, 700, 100), [webView _topScrollPocket].frame);
}

#endif

TEST(ObscuredContentInsets, ScrollPocketCaptureColor)
{
    RetainPtr webView = adoptNS([TestWKWebView new]);

    [webView setObscuredContentInsets:NSEdgeInsetsMake(100, 0, 0, 0)];
    [webView setFrame:NSMakeRect(0, 0, 600, 400)];
    [webView waitForNextPresentationUpdate];

    RetainPtr initialColor = [[webView _topScrollPocket] captureColor];

    [webView synchronouslyLoadTestPageNamed:@"simple"];
    [webView waitForNextPresentationUpdate];

    auto colorBeforeChangingBackground = WebCore::colorFromCocoaColor([[webView _topScrollPocket] captureColor]);

    [webView stringByEvaluatingJavaScript:@"document.body.style.backgroundColor = '#222'"];
    [webView waitForNextPresentationUpdate];

    auto colorAfterChangingBackground = WebCore::colorFromCocoaColor([[webView _topScrollPocket] captureColor]);

    EXPECT_TRUE([initialColor isEqual:NSColor.controlBackgroundColor]);
    EXPECT_EQ(WebCore::serializationForCSS(colorBeforeChangingBackground), "rgb(255, 255, 255)"_s);
    EXPECT_EQ(WebCore::serializationForCSS(colorAfterChangingBackground), "rgb(34, 34, 34)"_s);
}
// FIXME when rdar://164512771 is resolved.
#if PLATFORM(MAC)
TEST(ObscuredContentInsets, DISABLED_TopOverhangColorExtensionLayer)
#else
TEST(ObscuredContentInsets, TopOverhangColorExtensionLayer)
#endif
{
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 600, 400)]);

    [webView setAllowsMagnification:YES];
    [webView setObscuredContentInsets:NSEdgeInsetsMake(100, 0, 0, 0)];
    [webView waitForNextPresentationUpdate];

    [webView synchronouslyLoadTestPageNamed:@"top-fixed-element"];
    [webView waitForNextPresentationUpdate];

    __block RetainPtr<CALayer> colorExtensionLayer;
    __block RetainPtr<CALayer> rootContentLayer;
    [webView forEachCALayer:^(CALayer *layer) {
        if ([layer.name containsString:@"top overhang"])
            colorExtensionLayer = layer;
        else if ([layer.name containsString:@"content root"])
            rootContentLayer = layer;

        if (colorExtensionLayer && rootContentLayer)
            return IterationStatus::Done;

        return IterationStatus::Continue;
    }];

    auto sanityCheckColorExtensionLayer = ^{
        auto colorExtensionLayerFrame = [colorExtensionLayer frame];
        auto rootContentLayerFrame = [rootContentLayer frame];
        EXPECT_FALSE(NSIsEmptyRect(colorExtensionLayerFrame));
        EXPECT_TRUE(WTF::areEssentiallyEqual<float>(NSWidth(colorExtensionLayerFrame), NSWidth(rootContentLayerFrame)));
        EXPECT_TRUE(WTF::areEssentiallyEqual<float>(NSMaxY(colorExtensionLayerFrame), NSMinY(rootContentLayerFrame)));

        auto expectedColor = [webView _sampledTopFixedPositionContentColor];
        auto actualColor = [NSColor colorWithCGColor:[colorExtensionLayer backgroundColor]];
        EXPECT_TRUE(Util::compareColors(actualColor, expectedColor));
    };

    sanityCheckColorExtensionLayer();

    [webView setMagnification:2 centeredAtPoint:NSMakePoint(300, 0)];
    [webView waitForNextPresentationUpdate];

    sanityCheckColorExtensionLayer();
}

TEST(ObscuredContentInsets, TopScrollPocketKVO)
{
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 600, 400)]);
    RetainPtr observer = adoptNS([[TopScrollPocketObserver alloc] initWithWebView:webView.get()]);

    EXPECT_NULL([webView _topScrollPocket]);
    EXPECT_EQ([observer changeCount], 0u);

    [webView setObscuredContentInsets:NSEdgeInsetsMake(100, 0, 0, 0)];
    [webView waitForNextPresentationUpdate];

    [webView synchronouslyLoadTestPageNamed:@"top-fixed-element"];
    EXPECT_NOT_NULL([webView _topScrollPocket]);
    EXPECT_EQ([observer changeCount], 1u);

    [webView setObscuredContentInsets:NSEdgeInsetsMake(0, 0, 0, 0)];
    [webView waitForNextPresentationUpdate];
    EXPECT_NULL([webView _topScrollPocket]);
    EXPECT_EQ([observer changeCount], 2u);
}

TEST(ObscuredContentInsets, NonObscuredTopContentInset)
{
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 600, 400)]);
    [webView _setAutomaticallyAdjustsContentInsets:NO];
    EXPECT_NULL([webView _topScrollPocket]);

    [webView _setTopContentInset:50];
    [webView waitForNextPresentationUpdate];
    [webView synchronouslyLoadTestPageNamed:@"top-fixed-element"];
    EXPECT_NULL([webView _topScrollPocket]);

    [webView _setOverrideTopScrollEdgeEffectColor:NSColor.redColor];
    [webView waitForNextPresentationUpdate];
    EXPECT_NOT_NULL([webView _topScrollPocket]);
}

TEST(ObscuredContentInsets, ScrollPocketWithAutomaticTopContentInset)
{
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 600, 400)]);
    RetainPtr window = [webView window];

    [window setStyleMask:NSWindowStyleMaskTitled | NSWindowStyleMaskFullSizeContentView];
    [window setTitlebarAppearsTransparent:NO];
    [window setToolbarStyle:NSWindowToolbarStyleExpanded];
    [webView synchronouslyLoadTestPageNamed:@"simple-tall"];
    [webView evaluateJavaScript:@"scrollBy(0, 1000)" completionHandler:nil];
    [webView waitForNextPresentationUpdate];

    EXPECT_NOT_NULL([webView _topScrollPocket]);
}

TEST(ObscuredContentInsets, PreferSolidColorHardPocket)
{
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 600, 400)]);
    EXPECT_NULL([webView _topScrollPocket]);

    [webView setObscuredContentInsets:NSEdgeInsetsMake(100, 0, 0, 0)];
    [webView waitForNextPresentationUpdate];
    [webView synchronouslyLoadTestPageNamed:@"lots-of-text"];

    RetainPtr topScrollPocket = [webView _topScrollPocket];
    EXPECT_NOT_NULL(topScrollPocket);
#if HAVE(LIQUID_GLASS_ADJUSTMENTS)
    EXPECT_FALSE([topScrollPocket prefersSolidColorHardPocket]);
#else
    EXPECT_TRUE([topScrollPocket prefersSolidColorHardPocket]); // Solid color is preferred when the page is not scrolled.
#endif

    [webView objectByEvaluatingJavaScript:@"scrollTo(0, 100)"];
    Util::waitForConditionWithLogging([topScrollPocket] {
        return ![topScrollPocket prefersSolidColorHardPocket];
    }, 3, @"Expected non-solid color hard pocket");

    [webView _setPrefersSolidColorHardScrollPocket:YES];
    EXPECT_TRUE([topScrollPocket prefersSolidColorHardPocket]);

    [webView _setPrefersSolidColorHardScrollPocket:NO];
    EXPECT_FALSE([topScrollPocket prefersSolidColorHardPocket]);
}

#if HAVE(LIQUID_GLASS_ADJUSTMENTS)

TEST(ObscuredContentInsets, ScrollPocketSeparatorHiddenWhenScrolledToTop)
{
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 600, 400)]);
    [webView setObscuredContentInsets:NSEdgeInsetsMake(100, 0, 0, 0)];
    [webView waitForNextPresentationUpdate];
    [webView synchronouslyLoadTestPageNamed:@"lots-of-text"];

    RetainPtr topScrollPocket = [webView _topScrollPocket];
    EXPECT_NOT_NULL(topScrollPocket);
    EXPECT_FALSE([topScrollPocket allowsSeparator]);

    [webView objectByEvaluatingJavaScript:@"scrollTo(0, 100)"];
    Util::waitForConditionWithLogging([topScrollPocket] {
        return [topScrollPocket allowsSeparator];
    }, 3, @"Expected the scroll pocket separator after scrolling down");

    [webView objectByEvaluatingJavaScript:@"scrollTo(0, 0)"];
    Util::waitForConditionWithLogging([topScrollPocket] {
        return ![topScrollPocket allowsSeparator];
    }, 3, @"Expected no scroll pocket separator after scrolling back to the top");
}

TEST(ObscuredContentInsets, ScrollPocketSeparatorHiddenWhenControlledByAutomation)
{
    RetainPtr configuration = adoptNS([WKWebViewConfiguration new]);
    [configuration _setControlledByAutomation:YES];

    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 600, 400) configuration:configuration]);
    [webView setObscuredContentInsets:NSEdgeInsetsMake(100, 0, 0, 0)];
    [webView waitForNextPresentationUpdate];
    [webView synchronouslyLoadTestPageNamed:@"lots-of-text"];

    RetainPtr topScrollPocket = [webView _topScrollPocket];
    EXPECT_NOT_NULL(topScrollPocket);
    EXPECT_FALSE([topScrollPocket allowsSeparator]);

    EXPECT_EQ([[webView objectByEvaluatingJavaScript:@"scrollTo(0, 100); scrollY"] intValue], 100);
    [webView waitForNextPresentationUpdate];
    EXPECT_FALSE([topScrollPocket allowsSeparator]);
}

#endif // HAVE(LIQUID_GLASS_ADJUSTMENTS)

TEST(ObscuredContentInsets, AdjustedColorForTopContentInsetColor)
{
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 600, 400)]);
    RetainPtr delegate = adoptNS([TestUIDelegate new]);
    RetainPtr actualTopFixedColor = [NSColor colorWithRed:1 green:0.388235 blue:0.278431 alpha:1];

    RetainPtr blueColor = [NSColor systemBlueColor];
    enum class ColorToUse : bool { Proposed, SystemBlue };
    __block auto colorToUse = ColorToUse::Proposed;
    __block BOOL suppressTopColorExtension = NO;
    [delegate setAdjustedColorForTopContentInsetColor:^(WKWebView *, NSColor *proposedColor) {
        [webView _setShouldSuppressTopColorExtensionView:suppressTopColorExtension];
        return colorToUse == ColorToUse::Proposed ? proposedColor : blueColor.get();
    }];

    [webView setUIDelegate:delegate.get()];
    [webView setAppearance:[NSAppearance appearanceNamed:NSAppearanceNameAqua]];
    [webView setObscuredContentInsets:NSEdgeInsetsMake(100, 0, 0, 0)];
    [webView synchronouslyLoadTestPageNamed:@"top-fixed-element"];
    [webView waitForNextPresentationUpdate];

    EXPECT_TRUE(Util::compareColors([[webView _topScrollPocket] captureColor], actualTopFixedColor.get()));

    colorToUse = ColorToUse::SystemBlue;
    suppressTopColorExtension = YES;
    [webView setAppearance:[NSAppearance appearanceNamed:NSAppearanceNameDarkAqua]];
    [webView waitForNextPresentationUpdate];

    EXPECT_TRUE(Util::compareColors([[webView _topScrollPocket] captureColor], blueColor.get()));
}

TEST(ObscuredContentInsets, OverflowHeightForTopScrollEdgeEffect)
{
    RetainPtr webView = adoptNS([TestWKWebView new]);

    [webView setFrame:NSMakeRect(0, 0, 600, 400)];
    [webView setObscuredContentInsets:NSEdgeInsetsMake(50, 0, 0, 0)];
    [webView waitForNextPresentationUpdate];

    [webView synchronouslyLoadTestPageNamed:@"top-fixed-element"];
    [webView waitForNextPresentationUpdate];

    auto checkScrollPocket = [webView] {
        RetainPtr pocket = [webView _topScrollPocket];
        auto color = WebCore::serializationForCSS(WebCore::colorFromCocoaColor([pocket captureColor]));
        auto rect = [pocket convertRect:[pocket bounds] toView:nil];
        EXPECT_EQ(rect, NSMakeRect(0, 350, 600, 50));
        EXPECT_WK_STREQ(color, "rgb(255, 99, 71)"_s);
    };

    checkScrollPocket();

    [webView setObscuredContentInsets:NSEdgeInsetsMake(0, 0, 0, 0)];
    [webView setFrame:NSMakeRect(0, 0, 600, 350)];
    [webView _setOverflowHeightForTopScrollEdgeEffect:50];
    [webView waitForNextPresentationUpdate];

    checkScrollPocket();
}

TEST(ObscuredContentInsets, TopOverhangColorExtensionLayerAppearsImmediatelyAfterReload)
{
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 600, 400)]);

    [webView setObscuredContentInsets:NSEdgeInsetsMake(100, 0, 0, 0)];
    [webView waitForNextPresentationUpdate];

    [webView synchronouslyLoadTestPageNamed:@"top-fixed-element"];
    [webView waitForNextPresentationUpdate];

    RetainPtr<CALayer> layerBeforeReload;
    Util::waitForConditionWithLogging([&] {
        layerBeforeReload = [webView firstLayerWithNameContaining:@"top overhang"];
        return !!layerBeforeReload;
    }, 3, @"Timed out waiting for top overhang color extension layer to appear");

    RetainPtr expectedColor = [webView _sampledTopFixedPositionContentColor];
    EXPECT_NOT_NULL(expectedColor.get());

    RetainPtr actualColorBeforeReload = [NSColor colorWithCGColor:[layerBeforeReload backgroundColor]];
    EXPECT_TRUE(Util::compareColors(actualColorBeforeReload, expectedColor.get()));

    __block bool layerChecked = false;
    RetainPtr navigationDelegate = adoptNS([[TestNavigationDelegate alloc] init]);
    [navigationDelegate setDidCommitNavigation:^(WKWebView *view, WKNavigation *) {
        [view _doAfterNextPresentationUpdate:^{
            layerChecked = true;
        }];
    }];
    [webView setNavigationDelegate:navigationDelegate.get()];

    [webView reload];
    Util::run(&layerChecked);

    RetainPtr layerAfterReload = [webView firstLayerWithNameContaining:@"top overhang"];
    EXPECT_NOT_NULL(layerAfterReload.get());

    if (layerAfterReload) {
        RetainPtr actualColorAfterReload = [NSColor colorWithCGColor:[layerAfterReload backgroundColor]];
        EXPECT_TRUE(Util::compareColors(actualColorAfterReload, expectedColor.get()));
    }
}

TEST(ObscuredContentInsets, TopOverhangColorExtensionLayerRemovedQuicklyAfterNavigatingToPageWithoutFixedHeader)
{
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 600, 400)]);

    [webView setObscuredContentInsets:NSEdgeInsetsMake(100, 0, 0, 0)];
    [webView waitForNextPresentationUpdate];

    [webView synchronouslyLoadTestPageNamed:@"top-fixed-element"];
    [webView waitForNextPresentationUpdate];

    RetainPtr<CALayer> layerBeforeReload;
    Util::waitForConditionWithLogging([&] {
        layerBeforeReload = [webView firstLayerWithNameContaining:@"top overhang"];
        return !!layerBeforeReload;
    }, 3, @"Timed out waiting for top overhang color extension layer to appear");

    [webView synchronouslyLoadHTMLString:@"<body style='height:4000px'>No fixed header</body>"];

    [webView waitForNextPresentationUpdate];
    [webView waitForNextPresentationUpdate];
    [webView waitForNextPresentationUpdate];

    EXPECT_NULL([webView firstLayerWithNameContaining:@"top overhang"]);
}

TEST(ObscuredContentInsets, TopOverhangColorExtensionLayerAppliesColorFilter)
{
    RetainPtr configuration = adoptNS([WKWebViewConfiguration new]);
    [configuration _setColorFilterEnabled:YES];

    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 600, 400) configuration:configuration]);

    [webView setObscuredContentInsets:NSEdgeInsetsMake(100, 0, 0, 0)];
    [webView waitForNextPresentationUpdate];

    static constexpr NSString *html = @(R"(
        <!DOCTYPE html>
        <html>
        <head>
            <style>
                html, body { margin: 0; width: 100%; height: 100%; }
                header { position: fixed; top: 0; left: 0; width: 100%; height: 100px; background-color: rgb(255, 0, 0); -apple-color-filter: invert(1); }
                .tall { height: 4000px; }
            </style>
        </head>
        <body>
            <header><div class='tall'></header>
        </body>
        </html>
        )");

    [webView synchronouslyLoadHTMLString:html];
    [webView waitForNextPresentationUpdate];

    RetainPtr<CALayer> colorExtensionLayer;
    Util::waitForConditionWithLogging([&] {
        colorExtensionLayer = [webView firstLayerWithNameContaining:@"top overhang"];
        return !!colorExtensionLayer;
    }, 3, @"Timed out waiting for top overhang color extension layer to appear");

    auto layerColor = WebCore::colorFromCocoaColor([NSColor colorWithCGColor:[colorExtensionLayer backgroundColor]]);
    auto sampledColor = WebCore::colorFromCocoaColor([webView _sampledTopFixedPositionContentColor]);

    EXPECT_EQ(WebCore::serializationForCSS(layerColor), "rgb(0, 255, 255)"_s);
    EXPECT_EQ(WebCore::serializationForCSS(sampledColor), "rgb(0, 255, 255)"_s);
}

TEST(ObscuredContentInsets, TopOverhangColorExtensionLayerResolvesRelativeColor)
{
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 600, 400)]);

    [webView setObscuredContentInsets:NSEdgeInsetsMake(100, 0, 0, 0)];
    [webView waitForNextPresentationUpdate];

    static constexpr NSString *html = @(R"(
        <!DOCTYPE html>
        <html>
        <head>
            <style>
                html, body { margin: 0; width: 100%; height: 100%; }
                header { position: fixed; top: 0; left: 0; width: 100%; height: 100px; background-color: rgb(255, 255, 255); }
                .bar { height: 100%; color: rgb(0, 0, 255); background-color: rgb(from currentcolor r g b); }
                .tall { height: 4000px; }
            </style>
        </head>
        <body>
            <header><div class='bar'></div></header>
            <div class='tall'></div>
        </body>
        </html>
        )");

    [webView synchronouslyLoadHTMLString:html];
    [webView waitForNextPresentationUpdate];

    RetainPtr<CALayer> colorExtensionLayer;
    Util::waitForConditionWithLogging([&] {
        colorExtensionLayer = [webView firstLayerWithNameContaining:@"top overhang"];
        return !!colorExtensionLayer;
    }, 3, @"Timed out waiting for top overhang color extension layer to appear");

    auto layerColor = WebCore::colorFromCocoaColor([NSColor colorWithCGColor:[colorExtensionLayer backgroundColor]]);
    auto sampledColor = WebCore::colorFromCocoaColor([webView _sampledTopFixedPositionContentColor]);

    EXPECT_EQ(WebCore::serializationForCSS(layerColor), "rgb(0, 0, 255)"_s);
    EXPECT_EQ(WebCore::serializationForCSS(sampledColor), "rgb(0, 0, 255)"_s);
}

TEST(ObscuredContentInsets, ScrollPocketRemainsWhenScrolledToTopInEditableWebView)
{
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 600, 400)]);
    [webView _setUsesAutomaticContentInsetBackgroundFill:YES];
    [webView setObscuredContentInsets:NSEdgeInsetsMake(100, 0, 0, 0)];
    [webView waitForNextPresentationUpdate];
    [webView synchronouslyLoadTestPageNamed:@"simple-tall"];

    EXPECT_NULL([webView _topScrollPocket]);

    [webView _setEditable:YES];
    EXPECT_NOT_NULL([webView _topScrollPocket]);

    [webView objectByEvaluatingJavaScript:@"scrollTo(0, 500)"];
    [webView waitForNextPresentationUpdate];
    EXPECT_NOT_NULL([webView _topScrollPocket]);

    [webView objectByEvaluatingJavaScript:@"scrollTo(0, 0)"];
    [webView waitForNextPresentationUpdate];
    EXPECT_NOT_NULL([webView _topScrollPocket]);

    [webView _setEditable:NO];
    EXPECT_NULL([webView _topScrollPocket]);
}

TEST(ObscuredContentInsets, FrameClippingLayerMatchesPageEdgesWhenZoomed)
{
    static constexpr auto viewWidth = 800;
    static constexpr auto viewHeight = 600;
    static constexpr auto topInset = 60;
    static constexpr auto leftInset = 200;
    static constexpr auto bottomInset = 50;
    static constexpr auto rightInset = 100;
    static constexpr auto scale = 1.5;

    // With the page scale delegated to the UI process, scroll positions and the contents size are unscaled, while
    // the obscured insets and the frame clipping layer are in view coordinates.
    RetainPtr configuration = adoptNS([[WKWebViewConfiguration alloc] init]);
    setFeatureEnabled(configuration.get(), @"UnifiedMacZoomEnabled", true);
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, viewWidth, viewHeight) configuration:configuration]);
    [webView _setAutomaticallyAdjustsContentInsets:NO];
    [webView setObscuredContentInsets:NSEdgeInsetsMake(topInset, leftInset, bottomInset, rightInset)];
    [webView setAllowsMagnification:YES];
    [webView synchronouslyLoadHTMLString:@"<!DOCTYPE html><style>html, body { margin: 0 } body { width: 3000px; height: 3000px; background: red }</style>"];
    [webView waitForNextPresentationUpdate];

    [webView setMagnification:scale centeredAtPoint:NSMakePoint(leftInset, topInset)];
    [webView waitForNextPresentationUpdate];

    // Make sure the UI process applied the scale, since this only covers delegated scaling.
    RetainPtr scrolledContentsLayer = [webView firstLayerWithNameContaining:@"frame scrolled contents"];
    EXPECT_NOT_NULL(scrolledContentsLayer.get());
    EXPECT_NEAR([scrolledContentsLayer transform].m11, scale, 0.001);

    auto scrollTo = [&](NSString *x, NSString *y) {
        [webView objectByEvaluatingJavaScript:[NSString stringWithFormat:@"window.scrollTo(%@, %@)", x, y]];
        [webView waitForNextPresentationUpdate];
        [webView waitForNextPresentationUpdate];
    };

    // Both rects are in the coordinates of the clipping layer's superlayer, whose origin is the web view's.
    auto clipAndPageRects = [&] {
        RetainPtr clipLayer = [webView firstLayerWithNameContaining:@"frame clipping"];
        RetainPtr contentRootLayer = [webView firstLayerWithNameContaining:@"content root"];
        EXPECT_NOT_NULL(clipLayer.get());
        EXPECT_NOT_NULL(contentRootLayer.get());
        auto pageRect = [[clipLayer superlayer] convertRect:[contentRootLayer bounds] fromLayer:contentRootLayer];
        return std::pair { [clipLayer frame], pageRect };
    };

    // 100 x 20 CSS pixels is 150 x 30 points, so the page's top left corner is partway under the obscured insets.
    scrollTo(@"100", @"20");
    auto [clipRectNearTopLeft, pageRectNearTopLeft] = clipAndPageRects();
    EXPECT_NEAR(CGRectGetMinX(pageRectNearTopLeft), leftInset - 100 * scale, 1);
    EXPECT_NEAR(CGRectGetMinY(pageRectNearTopLeft), topInset - 20 * scale, 1);
    EXPECT_NEAR(CGRectGetMinX(clipRectNearTopLeft), CGRectGetMinX(pageRectNearTopLeft), 1);
    EXPECT_NEAR(CGRectGetMinY(clipRectNearTopLeft), CGRectGetMinY(pageRectNearTopLeft), 1);

    // Scrolled all the way to the bottom-right, the page ends inside the view, and the clip should end with it.
    scrollTo(@"document.documentElement.scrollWidth", @"document.documentElement.scrollHeight");
    auto [clipRectAtBottomRight, pageRectAtBottomRight] = clipAndPageRects();
    EXPECT_LT(CGRectGetMaxX(pageRectAtBottomRight), viewWidth);
    EXPECT_LT(CGRectGetMaxY(pageRectAtBottomRight), viewHeight);
    EXPECT_NEAR(CGRectGetMaxX(clipRectAtBottomRight), CGRectGetMaxX(pageRectAtBottomRight), 1);
    EXPECT_NEAR(CGRectGetMaxY(clipRectAtBottomRight), CGRectGetMaxY(pageRectAtBottomRight), 1);
}

static RetainPtr<TestWKWebView> webViewWithObscuredContentInsets(NSSize viewSize, NSEdgeInsets insets, NSString *html)
{
    RetainPtr configuration = adoptNS([[WKWebViewConfiguration alloc] init]);
    setFeatureEnabled(configuration.get(), @"UnifiedMacZoomEnabled", true);
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, viewSize.width, viewSize.height) configuration:configuration]);
    [webView _setAutomaticallyAdjustsContentInsets:NO];
    [webView setObscuredContentInsets:insets];
    [webView setAllowsMagnification:YES];
    [webView synchronouslyLoadHTMLString:html];
    [webView waitForNextPresentationUpdate];
    return webView;
}

// Both rects are in the coordinates of the clipping layer's superlayer, whose origin is the web view's.
static std::pair<CGRect, CGRect> frameClippingLayerAndPageRects(TestWKWebView *webView)
{
    RetainPtr clipLayer = [webView firstLayerWithNameContaining:@"frame clipping"];
    RetainPtr contentRootLayer = [webView firstLayerWithNameContaining:@"content root"];
    EXPECT_NOT_NULL(clipLayer.get());
    EXPECT_NOT_NULL(contentRootLayer.get());
    if (!clipLayer || !contentRootLayer)
        return { CGRectNull, CGRectNull };

    return { [clipLayer frame], [[clipLayer superlayer] convertRect:[contentRootLayer bounds] fromLayer:contentRootLayer] };
}

TEST(ObscuredContentInsets, FrameClippingLayerMatchesPageEdgesWhenPinchingBelowUnity)
{
    static constexpr CGFloat viewWidth = 800;
    static constexpr CGFloat viewHeight = 600;
    static constexpr CGFloat topInset = 60;
    static constexpr CGFloat leftInset = 200;
    static constexpr CGFloat bottomInset = 50;
    static constexpr CGFloat rightInset = 100;

    // The page fills the unobscured area exactly, so once the pinch takes it below 1x it's narrower and shorter than
    // that area, and the pinch's anchor is held off its top left until the gesture ends.
    RetainPtr webView = webViewWithObscuredContentInsets(NSMakeSize(viewWidth, viewHeight), NSEdgeInsetsMake(topInset, leftInset, bottomInset, rightInset), @"<!DOCTYPE html>"
        "<style>html, body { margin: 0; width: 100%; height: 100%; overflow: hidden; background: red }</style>");

    auto pinchLocation = NSMakePoint(leftInset + (viewWidth - leftInset - rightInset) / 2, bottomInset + (viewHeight - topInset - bottomInset) / 2);
    [webView magnifyAtPoint:pinchLocation phase:NSEventPhaseBegan magnification:0];

    // The pinch resists going below 1x, so keep pinching until it's well below.
    for (unsigned i = 0; i < 10 && [webView magnification] > 0.8; ++i)
        [webView magnifyAtPoint:pinchLocation phase:NSEventPhaseChanged magnification:-0.9];
    EXPECT_LE([webView magnification], 0.8);

    auto [clipRect, pageRect] = frameClippingLayerAndPageRects(webView.get());
    EXPECT_GT(CGRectGetMinX(pageRect), leftInset);
    EXPECT_GT(CGRectGetMinY(pageRect), topInset);
    EXPECT_LT(CGRectGetMaxX(pageRect), viewWidth - rightInset);
    EXPECT_LT(CGRectGetMaxY(pageRect), viewHeight - bottomInset);
    EXPECT_NEAR(CGRectGetMaxX(clipRect), CGRectGetMaxX(pageRect), 1);
    EXPECT_NEAR(CGRectGetMaxY(clipRect), CGRectGetMaxY(pageRect), 1);

    [webView magnifyAtPoint:pinchLocation phase:NSEventPhaseEnded magnification:0];
}

TEST(ObscuredContentInsets, FrameClippingLayerFollowsPageWhenRubberBandingAtTop)
{
    static constexpr auto viewWidth = 800;
    static constexpr auto viewHeight = 600;
    static constexpr auto topInset = 60;
    static constexpr auto bottomInset = 200;

    // The page fills the unobscured area exactly, so pulling it down moves its bottom under the bottom inset, which
    // is tall enough that it stays in the view.
    RetainPtr webView = webViewWithObscuredContentInsets(NSMakeSize(viewWidth, viewHeight), NSEdgeInsetsMake(topInset, 0, bottomInset, 0), @"<!DOCTYPE html><style>html, body { margin: 0; height: 100%; background: red }</style>");

    auto eventLocation = NSMakePoint(viewWidth / 2, viewHeight / 2);
    [webView wheelEventAtPoint:eventLocation wheelDelta:CGSizeMake(0, 1) phase:kCGScrollPhaseBegan momentumPhase:kCGMomentumScrollPhaseNone];

    // Rubber-banding resists, so keep pulling until the page's bottom is well into the bottom inset.
    static constexpr auto pageBottomIntoBottomInset = 20;
    auto rects = frameClippingLayerAndPageRects(webView.get());
    for (unsigned i = 0; i < 10 && CGRectGetMaxY(rects.second) < viewHeight - bottomInset + pageBottomIntoBottomInset; ++i) {
        [webView wheelEventAtPoint:eventLocation wheelDelta:CGSizeMake(0, 50) phase:kCGScrollPhaseChanged momentumPhase:kCGMomentumScrollPhaseNone];
        [webView waitForNextPresentationUpdate];
        rects = frameClippingLayerAndPageRects(webView.get());
    }

    auto [clipRect, pageRect] = rects;
    EXPECT_GT(CGRectGetMinY(pageRect), topInset);
    EXPECT_GE(CGRectGetMaxY(pageRect), viewHeight - bottomInset + pageBottomIntoBottomInset);
    EXPECT_LT(CGRectGetMaxY(pageRect), viewHeight);
    EXPECT_NEAR(CGRectGetMaxY(clipRect), CGRectGetMaxY(pageRect), 1);
    // The clip's top stays where it was, so the stretched area above the page is still inside it.
    EXPECT_NEAR(CGRectGetMinY(clipRect), topInset, 1);

    [webView wheelEventAtPoint:eventLocation wheelDelta:CGSizeZero phase:kCGScrollPhaseEnded momentumPhase:kCGMomentumScrollPhaseNone];
    [webView waitForNextPresentationUpdate];
}

#endif // PLATFORM(MAC)

#if ENABLE(HORIZONTAL_BANNER_VIEW_OVERLAYS)

namespace HorizontalBannerOverlays {

static constexpr CGFloat viewWidth = 800;
static constexpr CGFloat viewHeight = 600;
static constexpr CGFloat topInset = 60;
static constexpr CGFloat leftInset = 200;
static constexpr CGFloat rightInset = 100;
static constexpr CGFloat bottomInset = 50;
static constexpr CGFloat overflowPageWidth = 3000;
static constexpr CGFloat overflowPageHeight = 3000;

static RetainPtr<TestWKWebView> setUpWebView(NSString *html)
{
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectMake(0, 0, viewWidth, viewHeight)]);
#if PLATFORM(MAC)
    [webView _setAutomaticallyAdjustsContentInsets:NO];
    [webView setObscuredContentInsets:NSEdgeInsetsMake(topInset, leftInset, 0, rightInset)];
    [webView setAllowsMagnification:YES];
#else
    // Mirror how an app hosting horizontal banner view overlays configures the web view: obscured
    // insets on the affected edges, plus a matching (non-adjusting) scroll view content inset so the
    // resting content offset leaves the horizontal inset areas visible for the system background fill.
    auto insets = UIEdgeInsetsMake(topInset, leftInset, 0, rightInset);
    [webView _setObscuredInsets:insets];
    [[webView scrollView] setContentInset:insets];
#endif
    [webView _enableColorExtensionBehaviorForHorizontalBannerViewOverlaysForTesting];
    [webView synchronouslyLoadHTMLString:html];
    [webView waitForNextPresentationUpdate];
    [webView waitForNextPresentationUpdate];
    return webView;
}

struct PageState {
    double scrollXCSS;
    double minScrollXCSS;
    double scrollWidthCSS;
    double scale;
    BOOL isRTL;
    double scrollYCSS;
    double scrollHeightCSS;
};

static PageState capturePageState(TestWKWebView *webView)
{
    static constexpr NSString *script = @(R"(
        (() => {
            let dir = getComputedStyle(document.documentElement).direction;
            let scrollLeft = document.scrollingElement.scrollLeft;
            let scrollWidth = document.documentElement.scrollWidth;
            let clientWidth = document.scrollingElement.clientWidth;
            let minScrollLeft = dir === 'rtl' ? -(scrollWidth - clientWidth) : 0;
            let scrollTop = document.scrollingElement.scrollTop;
            let scrollHeight = document.documentElement.scrollHeight;
            return JSON.stringify([scrollLeft, minScrollLeft, scrollWidth, dir === 'rtl', scrollTop, scrollHeight]);
        })()
        )");

    RetainPtr json = [webView objectByEvaluatingJavaScript:script];
    RetainPtr data = [json dataUsingEncoding:NSUTF8StringEncoding];
    RetainPtr values = [NSJSONSerialization JSONObjectWithData:data.get() options:0 error:nil];
    return PageState {
        [[values objectAtIndex:0] doubleValue],
        [[values objectAtIndex:1] doubleValue],
        [[values objectAtIndex:2] doubleValue],
#if PLATFORM(MAC)
        [webView magnification],
#else
        [[webView scrollView] zoomScale],
#endif
        [[values objectAtIndex:3] boolValue],
        [[values objectAtIndex:4] doubleValue],
        [[values objectAtIndex:5] doubleValue],
    };
}

static void scrollHorizontallyTo(TestWKWebView *webView, double xCSS)
{
    [webView objectByEvaluatingJavaScript:[NSString stringWithFormat:@"window.scrollTo(%f, 0)", xCSS]];
    [webView waitForNextPresentationUpdate];
#if PLATFORM(IOS_FAMILY)
    [webView waitForNextVisibleContentRectUpdate];
#endif
    [webView waitForNextPresentationUpdate];
}

static void scrollVerticallyTo(TestWKWebView *webView, double yCSS)
{
    [webView objectByEvaluatingJavaScript:[NSString stringWithFormat:@"window.scrollTo(0, %f)", yCSS]];
    [webView waitForNextPresentationUpdate];
#if PLATFORM(IOS_FAMILY)
    [webView waitForNextVisibleContentRectUpdate];
#endif
}

static void zoomTo(TestWKWebView *webView, CGFloat scale, CGFloat centerX)
{
#if PLATFORM(MAC)
    [webView setMagnification:scale centeredAtPoint:NSMakePoint(centerX, topInset)];
#else
    UNUSED_PARAM(centerX);
    [[webView scrollView] setZoomScale:scale];
    [webView waitForNextVisibleContentRectUpdate];
#endif
    [webView waitForNextPresentationUpdate];
    [webView waitForNextPresentationUpdate];
}

struct Geometry {
    CGFloat scrollOffsetView;
    CGFloat contentsWidthView;
    CGFloat distanceFromLeftEdge;
    CGFloat distanceFromRightEdge;
    CGFloat distanceFromTopEdge;
    CGFloat distanceFromBottomEdge;
};

static Geometry computeGeometry(const PageState& state)
{
    auto scrollOffsetView = static_cast<CGFloat>(std::trunc((state.scrollXCSS - state.minScrollXCSS) * state.scale));
    auto contentsWidthView = static_cast<CGFloat>(std::trunc(state.scrollWidthCSS * state.scale));
    auto verticalScrollOffsetView = static_cast<CGFloat>(std::trunc(state.scrollYCSS * state.scale));
    auto contentsHeightView = static_cast<CGFloat>(std::trunc(state.scrollHeightCSS * state.scale));
    return {
        scrollOffsetView,
        contentsWidthView,
        leftInset - scrollOffsetView,
        viewWidth - leftInset - contentsWidthView + scrollOffsetView,
        topInset - verticalScrollOffsetView,
        viewHeight - topInset - contentsHeightView + verticalScrollOffsetView,
    };
}

static void expectFrameEqualWithTolerance(CGRect actual, CGRect expected, CGFloat tolerance, NSString *fieldLabel)
{
    bool match = std::fabs(actual.origin.x - expected.origin.x) <= tolerance
        && std::fabs(actual.origin.y - expected.origin.y) <= tolerance
        && std::fabs(actual.size.width - expected.size.width) <= tolerance
        && std::fabs(actual.size.height - expected.size.height) <= tolerance;
    EXPECT_TRUE(match) << fieldLabel.UTF8String
        << ": actual={" << actual.origin.x << ", " << actual.origin.y << ", " << actual.size.width << ", " << actual.size.height << "}"
        << " expected={" << expected.origin.x << ", " << expected.origin.y << ", " << expected.size.width << ", " << expected.size.height << "}"
        << " (tolerance=" << tolerance << ")";
}

static CGRect leftSystemBackgroundFrame(const Geometry& geometry)
{
    return CGRectMake(std::min<CGFloat>(geometry.distanceFromLeftEdge - leftInset, 0), 0, leftInset, viewHeight);
}

static CGRect rightSystemBackgroundFrame(const Geometry& geometry)
{
    return CGRectMake(viewWidth - rightInset + std::max<CGFloat>(rightInset - geometry.distanceFromRightEdge, 0), 0, rightInset, viewHeight);
}

static void assertLeftColorExtension(TestWKWebView *webView, const PageState& state, bool leftFixedEdge, CGFloat tolerance)
{
    auto geometry = computeGeometry(state);

    RetainPtr systemBackground = [webView firstLayerWithNameContaining:@"Left system background color extension"];
    EXPECT_NOT_NULL(systemBackground.get());
    if (systemBackground)
        expectFrameEqualWithTolerance([systemBackground frame], leftSystemBackgroundFrame(geometry), tolerance, @"left system background");

    RetainPtr fixed = [webView firstLayerWithNameContaining:@"Fixed color extension fill (Left)"];
    if (leftFixedEdge) {
        auto width = std::clamp<CGFloat>(leftInset - geometry.distanceFromLeftEdge, 0, leftInset);
#if PLATFORM(MAC)
        auto expected = CGRectMake(leftInset - width, 0, width, viewHeight);
#else
        // On iOS the sampled fixed extension is parented to the scroll view, so its frame is expressed
        // in content coordinates: the macOS view-coordinate frame translated by the content offset,
        // which is (scrollOffsetView - leftInset, -topInset) throughout these tests.
        auto expected = CGRectMake(geometry.scrollOffsetView - width, -topInset, width, viewHeight);
#endif
        EXPECT_NOT_NULL(fixed.get());
        if (fixed)
            expectFrameEqualWithTolerance([fixed frame], expected, tolerance, @"left fixed");
    } else
        EXPECT_NULL(fixed.get());
}

static void assertRightColorExtension(TestWKWebView *webView, const PageState& state, bool rightFixedEdge, CGFloat tolerance)
{
    auto geometry = computeGeometry(state);

    RetainPtr systemBackground = [webView firstLayerWithNameContaining:@"Right system background color extension"];
    EXPECT_NOT_NULL(systemBackground.get());
    if (systemBackground)
        expectFrameEqualWithTolerance([systemBackground frame], rightSystemBackgroundFrame(geometry), tolerance, @"right system background");

    RetainPtr fixed = [webView firstLayerWithNameContaining:@"Fixed color extension fill (Right)"];
    if (rightFixedEdge) {
        auto width = std::clamp<CGFloat>(rightInset - geometry.distanceFromRightEdge, 0, rightInset);
#if PLATFORM(MAC)
        auto expected = CGRectMake(viewWidth - rightInset, 0, width, viewHeight);
#else
        auto expected = CGRectMake(viewWidth - rightInset + geometry.scrollOffsetView - leftInset, -topInset, width, viewHeight);
#endif
        EXPECT_NOT_NULL(fixed.get());
        if (fixed)
            expectFrameEqualWithTolerance([fixed frame], expected, tolerance, @"right fixed");
    } else
        EXPECT_NULL(fixed.get());
}

#if PLATFORM(MAC)

// macOS shows sampled header colors and page content through the top scroll pocket, which is resized
// and relocated so it never intrudes into the horizontal obscured content inset areas.
static void assertTopPocket(TestWKWebView *webView, const PageState& state, CGFloat tolerance)
{
    auto geometry = computeGeometry(state);
    auto clampedLeft = std::clamp<CGFloat>(geometry.distanceFromLeftEdge, 0, leftInset);
    auto clampedRight = std::clamp<CGFloat>(geometry.distanceFromRightEdge, 0, rightInset);
    auto expected = CGRectMake(clampedLeft, 0, viewWidth - clampedLeft - clampedRight, topInset);

    RetainPtr topScrollPocket = [webView _topScrollPocket];
    EXPECT_NOT_NULL(topScrollPocket.get());
    if (topScrollPocket)
        expectFrameEqualWithTolerance([topScrollPocket frame], expected, tolerance, @"top scroll pocket");
}

#else

static void assertTopColorExtension(TestWKWebView *webView, const PageState& state, bool hasFixedHeader, CGFloat tolerance)
{
    RetainPtr topFill = [webView firstLayerWithNameContaining:@"Fixed color extension fill (Top)"];
    if (!hasFixedHeader) {
        EXPECT_NULL(topFill.get());
        return;
    }

    auto geometry = computeGeometry(state);
    auto expected = CGRectMake(0, -topInset, geometry.contentsWidthView, topInset);

    EXPECT_NOT_NULL(topFill.get());
    if (topFill)
        expectFrameEqualWithTolerance([topFill frame], expected, tolerance, @"top fixed");
}

#endif

static void verifyColorExtensions(TestWKWebView *webView, bool leftFixedEdge, bool rightFixedEdge, bool hasFixedHeader, NSString *label)
{
    SCOPED_TRACE(label.UTF8String);

    auto state = capturePageState(webView);
    // A couple pixels of tolerance absorbs rounding (RTL scroll origin, zoom, device content scale).
#if PLATFORM(MAC)
    auto tolerance = state.isRTL ? 2.0 : 0.0;
#else
    auto tolerance = 2.0;
#endif

    assertLeftColorExtension(webView, state, leftFixedEdge, tolerance);
    assertRightColorExtension(webView, state, rightFixedEdge, tolerance);
#if PLATFORM(MAC)
    UNUSED_PARAM(hasFixedHeader);
    assertTopPocket(webView, state, tolerance);
#else
    assertTopColorExtension(webView, state, hasFixedHeader, tolerance);
#endif
}

static void runSubcases(TestWKWebView *webView, bool leftFixedEdge, bool rightFixedEdge, bool hasFixedHeader = false)
{
    auto initialState = capturePageState(webView);
    // For LTR, scrolling toward trailing means increasing scrollLeft; for RTL it means decreasing it.
    auto trailingDirection = initialState.isRTL ? -1.0 : 1.0;
    auto initialScrollLeft = initialState.scrollXCSS;
    auto contentsWidthCSS = initialState.scrollWidthCSS;
    auto scrollByOffsetFromLeading = [&](double offsetCSS) {
        scrollHorizontallyTo(webView, initialScrollLeft + trailingDirection * offsetCSS);
    };
    auto verifyAtCurrentState = [&](NSString *label) {
        verifyColorExtensions(webView, leftFixedEdge, rightFixedEdge, hasFixedHeader, label);
    };

    verifyAtCurrentState(@"A: page load");

    scrollByOffsetFromLeading(leftInset / 2);
    verifyAtCurrentState(@"B: scrolled half-leading-inset");

    static constexpr auto zoomScale = 1.5;
    auto zoomCenterX = initialState.isRTL ? (viewWidth - rightInset) : leftInset;
    zoomTo(webView, zoomScale, zoomCenterX);
    scrollByOffsetFromLeading((leftInset * 3.0 / 4.0) / zoomScale);
    verifyAtCurrentState(@"C: zoom + scroll for 25% visible");

    scrollByOffsetFromLeading(contentsWidthCSS / 2);
    verifyAtCurrentState(@"D: middle of page");

    scrollByOffsetFromLeading(contentsWidthCSS);
    verifyAtCurrentState(@"E: trailing edge of page");
}

static RetainPtr<TestWKWebView> setUpWebViewWithSystemBackgroundColorExtensionsOnAllEdges(NSString *html)
{
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectMake(0, 0, viewWidth, viewHeight)]);
#if PLATFORM(MAC)
    [webView _setAutomaticallyAdjustsContentInsets:NO];
    [webView setObscuredContentInsets:NSEdgeInsetsMake(topInset, leftInset, bottomInset, rightInset)];
    [webView setAllowsMagnification:YES];
#else
    auto insets = UIEdgeInsetsMake(topInset, leftInset, bottomInset, rightInset);
    [webView _setObscuredInsets:insets];
    RetainPtr scrollView = [webView scrollView];
    [scrollView setContentInsetAdjustmentBehavior:UIScrollViewContentInsetAdjustmentNever];
    [scrollView setContentInset:insets];
#endif
    [webView _enableColorExtensionBehaviorForHorizontalBannerViewOverlaysForTesting];
    [webView _setSystemBackgroundColorExtensionEnabledEdges:_WKRectEdgeAll];
    [webView synchronouslyLoadHTMLString:html];
    [webView waitForNextPresentationUpdate];
    [webView waitForNextPresentationUpdate];
    return webView;
}

// Once the web content covers the top or bottom obscured inset, the system background color extension rests just outside the view.
static CGRect topSystemBackgroundFrame(const Geometry& geometry)
{
    return CGRectMake(0, std::clamp<CGFloat>(geometry.distanceFromTopEdge, 0, topInset) - topInset, viewWidth, topInset);
}

static CGRect bottomSystemBackgroundFrame(const Geometry& geometry)
{
    return CGRectMake(0, viewHeight - std::clamp<CGFloat>(geometry.distanceFromBottomEdge, 0, bottomInset), viewWidth, bottomInset);
}

// Takes a frame in web view coordinates. On iOS, the fixed color extensions are parented to the scroll view.
static CGRect expectedFixedColorExtensionFrame(TestWKWebView *webView, CGRect frameInWebView)
{
#if PLATFORM(MAC)
    UNUSED_PARAM(webView);
    return frameInWebView;
#else
    return [webView convertRect:frameInWebView toView:[webView scrollView]];
#endif
}

static void verifyTopAndBottomColorExtensions(TestWKWebView *webView, bool hasFixedHeader, bool hasFixedFooter, NSString *label)
{
    SCOPED_TRACE(label.UTF8String);
    [webView _cancelFixedColorExtensionFadeAnimationsForTesting];

    auto state = capturePageState(webView);
    auto geometry = computeGeometry(state);
#if PLATFORM(MAC)
    static constexpr CGFloat tolerance = 0;
    auto fixedExtensionX = leftInset;
    auto fixedExtensionWidth = viewWidth - leftInset - rightInset;
#else
    static constexpr CGFloat tolerance = 2;
    auto fixedExtensionX = geometry.distanceFromLeftEdge;
    auto fixedExtensionWidth = geometry.contentsWidthView;
#endif

    RetainPtr topSystemBackground = [webView firstLayerWithNameContaining:@"Top system background color extension"];
    EXPECT_NOT_NULL(topSystemBackground.get());
    if (topSystemBackground)
        expectFrameEqualWithTolerance([topSystemBackground frame], topSystemBackgroundFrame(geometry), tolerance, @"top system background");

    RetainPtr bottomSystemBackground = [webView firstLayerWithNameContaining:@"Bottom system background color extension"];
    EXPECT_NOT_NULL(bottomSystemBackground.get());
    if (bottomSystemBackground)
        expectFrameEqualWithTolerance([bottomSystemBackground frame], bottomSystemBackgroundFrame(geometry), tolerance, @"bottom system background");

    // Fixed color extensions fill their whole obscured inset. The system background color extensions draw over the part
    // with no web content under it.
    RetainPtr topFixed = [webView firstLayerWithNameContaining:@"Fixed color extension fill (Top)"];
    if (hasFixedHeader) {
        auto expected = expectedFixedColorExtensionFrame(webView, CGRectMake(fixedExtensionX, 0, fixedExtensionWidth, topInset));
        EXPECT_NOT_NULL(topFixed.get());
        if (topFixed)
            expectFrameEqualWithTolerance([topFixed frame], expected, tolerance, @"top fixed");
    } else
        EXPECT_NULL(topFixed.get());

    RetainPtr bottomFixed = [webView firstLayerWithNameContaining:@"Fixed color extension fill (Bottom)"];
    if (hasFixedFooter) {
        auto expected = expectedFixedColorExtensionFrame(webView, CGRectMake(fixedExtensionX, viewHeight - bottomInset, fixedExtensionWidth, bottomInset));
        EXPECT_NOT_NULL(bottomFixed.get());
        if (bottomFixed)
            expectFrameEqualWithTolerance([bottomFixed frame], expected, tolerance, @"bottom fixed");
    } else
        EXPECT_NULL(bottomFixed.get());

    assertLeftColorExtension(webView, state, false, tolerance);
    assertRightColorExtension(webView, state, false, tolerance);

#if PLATFORM(MAC)
    // The top scroll pocket leaves the part of the top inset above the web content to the top system background color extension.
    auto clampedLeft = std::clamp<CGFloat>(geometry.distanceFromLeftEdge, 0, leftInset);
    auto clampedRight = std::clamp<CGFloat>(geometry.distanceFromRightEdge, 0, rightInset);
    auto clampedTop = std::clamp<CGFloat>(geometry.distanceFromTopEdge, 0, topInset);
    RetainPtr topScrollPocket = [webView _topScrollPocket];
    EXPECT_NOT_NULL(topScrollPocket.get());
    if (topScrollPocket)
        expectFrameEqualWithTolerance([topScrollPocket frame], CGRectMake(clampedLeft, clampedTop, viewWidth - clampedLeft - clampedRight, topInset - clampedTop), tolerance, @"top scroll pocket");
#endif
}

static void runTopAndBottomSubcases(TestWKWebView *webView, bool hasFixedHeader, bool hasFixedFooter)
{
    auto verifyAtCurrentState = [&](NSString *label) {
        verifyTopAndBottomColorExtensions(webView, hasFixedHeader, hasFixedFooter, label);
    };

    verifyAtCurrentState(@"A: page load");

    scrollVerticallyTo(webView, topInset / 2);
    verifyAtCurrentState(@"B: scrolled half-top-inset");

    scrollVerticallyTo(webView, overflowPageHeight);
    verifyAtCurrentState(@"C: bottom of page");

    scrollVerticallyTo(webView, capturePageState(webView).scrollYCSS - bottomInset / 2);
    verifyAtCurrentState(@"D: scrolled half-bottom-inset away from bottom of page");

    static constexpr auto zoomScale = 1.5;
    zoomTo(webView, zoomScale, viewWidth / 2);
    scrollVerticallyTo(webView, (topInset / 2) / zoomScale);
    verifyAtCurrentState(@"E: zoom + scroll for half-top-inset");

    scrollVerticallyTo(webView, overflowPageHeight / 2);
    verifyAtCurrentState(@"F: middle of page");
}

} // namespace HorizontalBannerOverlays

TEST(ObscuredContentInsets, HorizontalBannerOverlaysNoOverflow)
{
    using namespace HorizontalBannerOverlays;

    static constexpr NSString *html = @(R"(
        <!DOCTYPE html>
        <html>
        <head>
            <meta name='viewport' content='width=device-width,initial-scale=1'>
            <style>
                html, body { margin: 0; padding: 0 } 
                body { background: red; height: 1000px }
            </style>
        </head>
        <body>
        </body>
        </html>
        )");

    RetainPtr webView = setUpWebView(html);
    runSubcases(webView, false, false);
}

TEST(ObscuredContentInsets, HorizontalBannerOverlaysLeftToRightOverflow)
{
    using namespace HorizontalBannerOverlays;

    RetainPtr html = [@(R"(
        <!DOCTYPE html>
        <html>
        <head>
            <meta name='viewport' content='width=device-width,initial-scale=1'>
            <style>
                html, body { margin: 0; padding: 0 }
                body { background: red; height: 1000px; width: __WIDTH__px }
            </style>
        </head>
        <body>
        </body>
        </html>
        )") stringByReplacingOccurrencesOfString:@"__WIDTH__" withString:[NSString stringWithFormat:@"%f", overflowPageWidth]];

    RetainPtr webView = setUpWebView(html.get());
    runSubcases(webView, false, false);
}

TEST(ObscuredContentInsets, HorizontalBannerOverlaysLeftToRightOverflowWithFixedHeader)
{
    using namespace HorizontalBannerOverlays;

    static constexpr NSString *unformattedHTML = @(R"(
        <!DOCTYPE html>
        <html>
        <head>
            <meta name='viewport' content='width=device-width,initial-scale=1'>
            <style>
                html, body { margin:0; padding:0 }
                body { background: red; height: 1000px; width: __WIDTH__px }
                header { position: fixed; top: 0; left: 0; width: 100%; height: 60px; background: rgb(255,215,215) }
            </style>
        </head>
        <body>
            <header></header>
        </body>
        </html>
        )");

    RetainPtr html = [unformattedHTML stringByReplacingOccurrencesOfString:@"__WIDTH__" withString:[NSString stringWithFormat:@"%f", overflowPageWidth]];

    RetainPtr webView = setUpWebView(html.get());
    runSubcases(webView, false, false, /* hasFixedHeader */ true);
}

TEST(ObscuredContentInsets, HorizontalBannerOverlaysLeftToRightOverflowWithFixedHeaderAndSidebar)
{
    using namespace HorizontalBannerOverlays;

    static constexpr NSString *unformattedHTML = @(R"(
        <!DOCTYPE html>
        <html>
        <head>
            <meta name='viewport' content='width=device-width,initial-scale=1'>
            <style>
                html, body { margin: 0; padding: 0 }
                body { background: red; height: 1000px; width: __WIDTH__px }
                header { position: fixed; top: 0; left: 0; width: 100%; height: 60px; background: rgb(255,215,215) }
                aside { position: fixed; top: 0; left: 0; width: 200px; height: 100%; background: rgb(215,255,215) }
            </style>
        </head>
        <body>
            <header></header><aside></aside>
        </body>
        </html>
        )");

    RetainPtr html = [unformattedHTML stringByReplacingOccurrencesOfString:@"__WIDTH__" withString:[NSString stringWithFormat:@"%f", overflowPageWidth]];

    RetainPtr webView = setUpWebView(html.get());
    runSubcases(webView, true, false, /* hasFixedHeader */ true);
}

TEST(ObscuredContentInsets, HorizontalBannerOverlaysRightToLeftOverflow)
{
    using namespace HorizontalBannerOverlays;

    RetainPtr html = [@(R"(
        <!DOCTYPE html>
        <html dir='rtl'>
        <head>
            <meta name='viewport' content='width=device-width,initial-scale=1'>
            <style>
                html, body { margin: 0; padding: 0 }
                body { background: red; height: 1000px; width: __WIDTH__px }
            </style>
        </head>
        <body>
        </body>
        </html>
        )") stringByReplacingOccurrencesOfString:@"__WIDTH__" withString:[NSString stringWithFormat:@"%f", overflowPageWidth]];

    RetainPtr webView = setUpWebView(html.get());
    runSubcases(webView, false, false);
}

TEST(ObscuredContentInsets, HorizontalBannerOverlaysRightToLeftOverflowWithFixedHeader)
{
    using namespace HorizontalBannerOverlays;

    static constexpr NSString *unformattedHTML = @(R"(
        <!DOCTYPE html>
        <html dir='rtl'>
        <head>
            <meta name='viewport' content='width=device-width,initial-scale=1'>
            <style>
                html, body { margin:0; padding:0 }
                body { background: red; height: 1000px; width: __WIDTH__px }
                header { position: fixed; top: 0; left: 0; width: 100%; height: 60px; background: rgb(255,215,215) }
            </style>
        </head>
        <body>
            <header></header>
        </body>
        </html>
        )");

    RetainPtr html = [unformattedHTML stringByReplacingOccurrencesOfString:@"__WIDTH__" withString:[NSString stringWithFormat:@"%f", overflowPageWidth]];

    RetainPtr webView = setUpWebView(html.get());
    runSubcases(webView, false, false, /* hasFixedHeader */ true);
}

TEST(ObscuredContentInsets, HorizontalBannerOverlaysRightToLeftOverflowWithFixedHeaderAndSidebar)
{
    using namespace HorizontalBannerOverlays;

    static constexpr NSString *unformattedHTML = @(R"(
        <!DOCTYPE html>
        <html dir='rtl'>
        <head>
            <meta name='viewport' content='width=device-width,initial-scale=1'>
            <style>
                html, body { margin: 0; padding: 0 }
                body { background: red; height: 1000px; width: __WIDTH__px }
                header { position: fixed; top: 0; left: 0; width: 100%; height: 60px; background: rgb(255,215,215) }
                aside { position: fixed; top: 0; right: 0; width: 100px; height: 100%; background: rgb(215,255,215) }
            </style>
        </head>
        <body>
            <header></header><aside></aside>
        </body>
        </html>
        )");

    RetainPtr html = [unformattedHTML stringByReplacingOccurrencesOfString:@"__WIDTH__" withString:[NSString stringWithFormat:@"%f", overflowPageWidth]];

    RetainPtr webView = setUpWebView(html.get());
    runSubcases(webView, false, true, /* hasFixedHeader */ true);
}

TEST(ObscuredContentInsets, HorizontalBannerOverlaysSystemBackgroundColorTracksAppearance)
{
    using namespace HorizontalBannerOverlays;

    RetainPtr html = [@(R"(
        <!DOCTYPE html>
        <html>
        <head>
            <meta name='viewport' content='width=device-width,initial-scale=1'>
            <style>
                html, body { margin: 0; padding: 0 }
                body { background: red; height: 1000px; width: __WIDTH__px }
            </style>
        </head>
        <body>
        </body>
        </html>
        )") stringByReplacingOccurrencesOfString:@"__WIDTH__" withString:[NSString stringWithFormat:@"%f", overflowPageWidth]];

    auto leftSystemBackgroundColor = [](TestWKWebView *webView) {
        RetainPtr layer = [webView firstLayerWithNameContaining:@"Left system background color extension"];
        EXPECT_NOT_NULL(layer.get());
        if (!layer)
            return RetainPtr<CocoaColor> { };
        return RetainPtr { [CocoaColor colorWithCGColor:[layer backgroundColor]] };
    };

#if PLATFORM(MAC)
    auto resolveSystemBackgroundColor = [](NSAppearance *appearance) {
        __block RetainPtr<NSColor> resolved;
        [appearance performAsCurrentDrawingAppearance:^{
            resolved = [NSColor colorWithCGColor:[NSColor windowBackgroundColor].CGColor];
        }];
        return resolved;
    };

    RetainPtr lightAppearance = [NSAppearance appearanceNamed:NSAppearanceNameAqua];
    RetainPtr darkAppearance = [NSAppearance appearanceNamed:NSAppearanceNameDarkAqua];

    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, viewWidth, viewHeight)]);
    [webView _setAutomaticallyAdjustsContentInsets:NO];
    [webView setObscuredContentInsets:NSEdgeInsetsMake(topInset, leftInset, 0, rightInset)];
    [webView _enableColorExtensionBehaviorForHorizontalBannerViewOverlaysForTesting];
    [webView setAppearance:lightAppearance.get()];
    [webView synchronouslyLoadHTMLString:html.get()];
    [webView waitForNextPresentationUpdate];
    [webView waitForNextPresentationUpdate];

    auto expectedLightColor = resolveSystemBackgroundColor(lightAppearance.get());
    EXPECT_TRUE(Util::compareColors(leftSystemBackgroundColor(webView.get()).get(), expectedLightColor.get()));

    [webView _cancelFixedColorExtensionFadeAnimationsForTesting];
    [webView setAppearance:darkAppearance.get()];
    [webView waitForNextPresentationUpdate];
    [webView _cancelFixedColorExtensionFadeAnimationsForTesting];

    auto expectedDarkColor = resolveSystemBackgroundColor(darkAppearance.get());
#else
    auto resolveSystemBackgroundColor = [](UIUserInterfaceStyle style) {
        RetainPtr traits = [UITraitCollection traitCollectionWithUserInterfaceStyle:style];
        return RetainPtr { [UIColor.systemBackgroundColor resolvedColorWithTraitCollection:traits.get()] };
    };

    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectMake(0, 0, viewWidth, viewHeight)]);
    auto insets = UIEdgeInsetsMake(topInset, leftInset, 0, rightInset);
    [webView _setObscuredInsets:insets];
    RetainPtr scrollView = [webView scrollView];
    [scrollView setContentInsetAdjustmentBehavior:UIScrollViewContentInsetAdjustmentNever];
    [scrollView setContentInset:insets];
    [webView _enableColorExtensionBehaviorForHorizontalBannerViewOverlaysForTesting];
    [webView setOverrideUserInterfaceStyle:UIUserInterfaceStyleLight];
    [webView synchronouslyLoadHTMLString:html.get()];
    [webView waitForNextPresentationUpdate];
    [webView waitForNextPresentationUpdate];

    auto expectedLightColor = resolveSystemBackgroundColor(UIUserInterfaceStyleLight);
    EXPECT_TRUE(Util::compareColors(leftSystemBackgroundColor(webView.get()).get(), expectedLightColor.get()));

    [webView _cancelFixedColorExtensionFadeAnimationsForTesting];
    [webView setOverrideUserInterfaceStyle:UIUserInterfaceStyleDark];
    [webView waitForNextPresentationUpdate];
    [webView _cancelFixedColorExtensionFadeAnimationsForTesting];

    auto expectedDarkColor = resolveSystemBackgroundColor(UIUserInterfaceStyleDark);
#endif

    EXPECT_TRUE(Util::compareColors(leftSystemBackgroundColor(webView.get()).get(), expectedDarkColor.get()));
    // Sanity check to ensure this test is actually meaningful.
    EXPECT_FALSE(Util::compareColors(expectedLightColor.get(), expectedDarkColor.get()));
}

TEST(ObscuredContentInsets, HorizontalBannerOverlaysEnableSystemBackgroundColorExtensionsForEdges)
{
    using namespace HorizontalBannerOverlays;

    RetainPtr html = [@(R"(
        <!DOCTYPE html>
        <html>
        <head>
            <meta name='viewport' content='width=device-width,initial-scale=1'>
            <style>
                html, body { margin: 0; padding: 0 }
                body { background: red; height: 1000px; width: __WIDTH__px }
            </style>
        </head>
        <body>
        </body>
        </html>
        )") stringByReplacingOccurrencesOfString:@"__WIDTH__" withString:[NSString stringWithFormat:@"%f", overflowPageWidth]];

    RetainPtr webView = setUpWebView(html);
    EXPECT_EQ([webView _systemBackgroundColorExtensionEnabledEdges], _WKRectEdgeLeft | _WKRectEdgeRight);

    auto isSystemBackgroundVisible = [&webView](NSString *layerName) {
        [webView _cancelFixedColorExtensionFadeAnimationsForTesting];
        RetainPtr layer = [webView firstLayerWithNameContaining:layerName];
        return layer && ![layer isHidden] && CGColorGetAlpha([layer backgroundColor]) > 0;
    };

    EXPECT_TRUE(isSystemBackgroundVisible(@"Left system background color extension"));
    EXPECT_TRUE(isSystemBackgroundVisible(@"Right system background color extension"));
    EXPECT_FALSE(isSystemBackgroundVisible(@"Top system background color extension"));

    [webView _setSystemBackgroundColorExtensionEnabledEdges:_WKRectEdgeRight];
    EXPECT_EQ([webView _systemBackgroundColorExtensionEnabledEdges], _WKRectEdgeRight);
    EXPECT_FALSE(isSystemBackgroundVisible(@"Left system background color extension"));
    EXPECT_TRUE(isSystemBackgroundVisible(@"Right system background color extension"));

    [webView _setSystemBackgroundColorExtensionEnabledEdges:_WKRectEdgeAll];
    [webView waitForNextPresentationUpdate];
    EXPECT_EQ([webView _systemBackgroundColorExtensionEnabledEdges], _WKRectEdgeAll);
    EXPECT_TRUE(isSystemBackgroundVisible(@"Left system background color extension"));
    EXPECT_TRUE(isSystemBackgroundVisible(@"Right system background color extension"));
    EXPECT_TRUE(isSystemBackgroundVisible(@"Top system background color extension"));
    EXPECT_FALSE(isSystemBackgroundVisible(@"Bottom system background color extension"));

    [webView _setSystemBackgroundColorExtensionEnabledEdges:_WKRectEdgeTop | _WKRectEdgeBottom];
    EXPECT_EQ([webView _systemBackgroundColorExtensionEnabledEdges], _WKRectEdgeTop | _WKRectEdgeBottom);
    EXPECT_FALSE(isSystemBackgroundVisible(@"Left system background color extension"));
    EXPECT_FALSE(isSystemBackgroundVisible(@"Right system background color extension"));
    EXPECT_TRUE(isSystemBackgroundVisible(@"Top system background color extension"));
}

TEST(ObscuredContentInsets, HorizontalBannerOverlaysFixedColorExtensionFillsInsetWhenSystemBackgroundDisabled)
{
    using namespace HorizontalBannerOverlays;

    RetainPtr html = [@(R"(
        <!DOCTYPE html>
        <html>
        <head>
            <meta name='viewport' content='width=device-width,initial-scale=1'>
            <style>
                html, body { margin: 0; padding: 0 }
                body { background: red; height: 1000px; width: __WIDTH__px }
                header { position: fixed; top: 0; left: 0; width: 100%; height: 60px; background: rgb(255,215,215) }
                aside { position: fixed; top: 0; left: 0; width: 200px; height: 100%; background: rgb(215,255,215) }
            </style>
        </head>
        <body>
            <header></header><aside></aside>
        </body>
        </html>
        )") stringByReplacingOccurrencesOfString:@"__WIDTH__" withString:[NSString stringWithFormat:@"%f", overflowPageWidth]];

    RetainPtr webView = setUpWebView(html);
    [webView _setSystemBackgroundColorExtensionEnabledEdges:_WKRectEdgeRight];
    [webView waitForNextPresentationUpdate];

#if PLATFORM(MAC)
    static constexpr CGFloat tolerance = 0;
#else
    static constexpr CGFloat tolerance = 2;
#endif

    // Without a left system background color extension, the sampled left extension should fill the entire left inset.
    auto verifyLeftFixedExtensionFillsInset = [&](NSString *label) {
        SCOPED_TRACE(label.UTF8String);
        [webView _cancelFixedColorExtensionFadeAnimationsForTesting];
#if PLATFORM(MAC)
        auto expected = CGRectMake(0, 0, leftInset, viewHeight);
#else
        auto geometry = computeGeometry(capturePageState(webView));
        auto expected = CGRectMake(geometry.scrollOffsetView - leftInset, -topInset, leftInset, viewHeight);
#endif
        RetainPtr fixed = [webView firstLayerWithNameContaining:@"Fixed color extension fill (Left)"];
        EXPECT_NOT_NULL(fixed);
        if (fixed)
            expectFrameEqualWithTolerance([fixed frame], expected, tolerance, @"left fixed");
    };

    verifyLeftFixedExtensionFillsInset(@"page load");

    scrollHorizontallyTo(webView, leftInset / 2);
    verifyLeftFixedExtensionFillsInset(@"scrolled half-leading-inset");

    [webView _setSystemBackgroundColorExtensionEnabledEdges:_WKRectEdgeLeft | _WKRectEdgeRight];
    [webView waitForNextPresentationUpdate];
    [webView _cancelFixedColorExtensionFadeAnimationsForTesting];
    assertLeftColorExtension(webView, capturePageState(webView), true, tolerance);
}

TEST(ObscuredContentInsets, HorizontalBannerOverlaysTopAndBottomSystemBackgroundColorExtensions)
{
    using namespace HorizontalBannerOverlays;

    RetainPtr html = [@(R"(
        <!DOCTYPE html>
        <html>
        <head>
            <meta name='viewport' content='width=device-width,initial-scale=1'>
            <style>
                html, body { margin: 0; padding: 0 }
                body { background: red; height: __HEIGHT__px }
            </style>
        </head>
        <body>
        </body>
        </html>
        )") stringByReplacingOccurrencesOfString:@"__HEIGHT__" withString:[NSString stringWithFormat:@"%f", overflowPageHeight]];

    RetainPtr webView = setUpWebViewWithSystemBackgroundColorExtensionsOnAllEdges(html.get());
    runTopAndBottomSubcases(webView, false, false);
}

TEST(ObscuredContentInsets, HorizontalBannerOverlaysTopAndBottomSystemBackgroundColorExtensionsWithFixedHeaderAndFooter)
{
    using namespace HorizontalBannerOverlays;

    RetainPtr html = [@(R"(
        <!DOCTYPE html>
        <html>
        <head>
            <meta name='viewport' content='width=device-width,initial-scale=1'>
            <style>
                html, body { margin: 0; padding: 0 }
                body { background: red; height: __HEIGHT__px }
                header { position: fixed; top: 0; left: 0; width: 100%; height: 60px; background: rgb(255,215,215) }
                footer { position: fixed; bottom: 0; left: 0; width: 100%; height: 50px; background: rgb(215,215,255) }
            </style>
        </head>
        <body>
            <header></header><footer></footer>
        </body>
        </html>
        )") stringByReplacingOccurrencesOfString:@"__HEIGHT__" withString:[NSString stringWithFormat:@"%f", overflowPageHeight]];

    RetainPtr webView = setUpWebViewWithSystemBackgroundColorExtensionsOnAllEdges(html.get());
    runTopAndBottomSubcases(webView.get(), true, true);
}

#if PLATFORM(IOS_FAMILY)

TEST(ObscuredContentInsets, HorizontalBannerOverlaysTopSystemBackgroundColorExtensionDoesNotCoverRefreshControl)
{
    using namespace HorizontalBannerOverlays;

    RetainPtr html = [@(R"(
        <!DOCTYPE html>
        <html>
        <head>
            <meta name='viewport' content='width=device-width,initial-scale=1'>
            <style>
                html, body { margin: 0; padding: 0 }
                body { background: red; height: __HEIGHT__px }
            </style>
        </head>
        <body>
        </body>
        </html>
        )") stringByReplacingOccurrencesOfString:@"__HEIGHT__" withString:[NSString stringWithFormat:@"%f", overflowPageHeight]];

    RetainPtr webView = setUpWebViewWithSystemBackgroundColorExtensionsOnAllEdges(html.get());
    RetainPtr scrollView = [webView scrollView];
    RetainPtr refreshControl = adoptNS([[UIRefreshControl alloc] init]);
    [scrollView setRefreshControl:refreshControl];

    auto restingFrame = CGRectMake(0, 0, viewWidth, topInset);
    auto currentTopSystemBackgroundFrame = [&] {
        [webView _cancelFixedColorExtensionFadeAnimationsForTesting];
        RetainPtr layer = [webView firstLayerWithNameContaining:@"Top system background color extension"];
        EXPECT_NOT_NULL(layer.get());
        return layer ? [layer frame] : CGRectNull;
    };
    auto expectRefreshControlIsUncovered = [&](NSString *label) {
        auto refreshControlFrame = [webView convertRect:[refreshControl bounds] fromView:refreshControl];
        EXPECT_LE(CGRectGetMaxY(currentTopSystemBackgroundFrame()), CGRectGetMinY(refreshControlFrame)) << label.UTF8String;
    };
    auto setTopObscuredInset = [&](CGFloat top) {
        [webView _setObscuredInsets:UIEdgeInsetsMake(top, leftInset, bottomInset, rightInset)];
    };

    expectFrameEqualWithTolerance(currentTopSystemBackgroundFrame(), restingFrame, 0, @"at rest");

    static constexpr CGFloat revealedHeight = 40;
    [scrollView setContentOffset:CGPointMake(-leftInset, -topInset - revealedHeight)];
    setTopObscuredInset(topInset + revealedHeight);
    expectFrameEqualWithTolerance(currentTopSystemBackgroundFrame(), restingFrame, 0, @"revealing");
    expectRefreshControlIsUncovered(@"revealing");

    [refreshControl beginRefreshing];
    auto topContentInsetWhileRefreshing = [scrollView adjustedContentInset].top;
    EXPECT_GT(topContentInsetWhileRefreshing, topInset);
    [scrollView setContentOffset:CGPointMake(-leftInset, -topContentInsetWhileRefreshing)];
    setTopObscuredInset(topContentInsetWhileRefreshing);
    expectFrameEqualWithTolerance(currentTopSystemBackgroundFrame(), restingFrame, 0, @"refreshing");
    expectRefreshControlIsUncovered(@"refreshing");

    [refreshControl endRefreshing];
    [scrollView setContentOffset:CGPointMake(-leftInset, -topInset)];
    setTopObscuredInset(topInset);
    expectFrameEqualWithTolerance(currentTopSystemBackgroundFrame(), restingFrame, 0, @"after refreshing");
}

#endif // PLATFORM(IOS_FAMILY)

#endif // ENABLE(HORIZONTAL_BANNER_VIEW_OVERLAYS)

#if PLATFORM(MAC)

#if ENABLE(SCROLL_POCKET_IN_FULLSCREEN)

TEST(ObscuredContentInsets, ScrollPocketCoversFullScreenTitlebar)
{
    constexpr CGFloat topInset = 20;

    [NSApp setActivationPolicy:NSApplicationActivationPolicyRegular];
    [NSApp activateIgnoringOtherApps:YES];

    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600)]);
    [webView _setAutomaticallyAdjustsContentInsets:NO];
    [webView setObscuredContentInsets:NSEdgeInsetsMake(topInset, 0, 0, 0)];
    [webView setAutoresizingMask:NSViewWidthSizable | NSViewHeightSizable];

    auto styleMask = NSWindowStyleMaskTitled | NSWindowStyleMaskClosable | NSWindowStyleMaskResizable | NSWindowStyleMaskFullSizeContentView;
    RetainPtr toolbar = adoptNS([[NSToolbar alloc] initWithIdentifier:@"ScrollPocketTestToolbar"]);
    RetainPtr window = adoptNS([[NSWindow alloc] initWithContentRect:NSMakeRect(0, 0, 800, 600) styleMask:styleMask backing:NSBackingStoreBuffered defer:NO]);

    [window setCollectionBehavior:[window collectionBehavior] | NSWindowCollectionBehaviorFullScreenPrimary];
    [window setToolbar:toolbar.get()];

    // Attach a titlebar accessory so AppKit does not autohide the fullscreen toolbar mid-test.
    RetainPtr accessoryViewController = adoptNS([[NSTitlebarAccessoryViewController alloc] init]);
    [accessoryViewController setView:adoptNS([[NSView alloc] initWithFrame:NSMakeRect(0, 0, 1, 1)]).get()];
    [accessoryViewController setLayoutAttribute:NSLayoutAttributeRight];
    [window addTitlebarAccessoryViewController:accessoryViewController.get()];

    [[window contentView] addSubview:webView.get()];
    [webView setFrame:[[window contentView] bounds]];
    [window makeKeyAndOrderFront:nil];

    [webView synchronouslyLoadTestPageNamed:@"top-fixed-element"];
    [webView waitForNextPresentationUpdate];

    EXPECT_NOT_NULL([webView _topScrollPocket]);
    EXPECT_EQ(0, [webView _fullScreenTitlebarOverlayHeightForTesting]);
    EXPECT_EQ(topInset, NSHeight([[webView _topScrollPocket] frame]));

    __block bool didEnter = false;
    __block bool didExit = false;
    RetainPtr enterObserver = [NSNotificationCenter.defaultCenter addObserverForName:NSWindowDidEnterFullScreenNotification object:window.get() queue:nil usingBlock:^(NSNotification *) {
        didEnter = true;
    }];
    RetainPtr exitObserver = [NSNotificationCenter.defaultCenter addObserverForName:NSWindowDidExitFullScreenNotification object:window.get() queue:nil usingBlock:^(NSNotification *) {
        didExit = true;
    }];

    [window toggleFullScreen:nil];
    EXPECT_TRUE(Util::runFor(&didEnter, 10_s));
    [webView waitForNextPresentationUpdate];

    auto overlayHeight = [webView _fullScreenTitlebarOverlayHeightForTesting];
    EXPECT_GT(overlayHeight, topInset);

    // The scroll pocket height should be equal to the height of the titlebar overlay
    // minus the top safe area (which is non-zero on notched devices).
    auto screenTopSafeArea = [[[webView window] screen] safeAreaInsets].top;
    EXPECT_NEAR(overlayHeight - screenTopSafeArea, NSHeight([[webView _topScrollPocket] frame]), 1);

    RetainPtr expectedColor = [webView _sampledTopFixedPositionContentColor];
    EXPECT_NOT_NULL(expectedColor.get());
    EXPECT_TRUE(Util::compareColors([[webView _topScrollPocket] captureColor], expectedColor.get()));

    [window toggleFullScreen:nil];
    EXPECT_TRUE(Util::runFor(&didExit, 10_s));
    [webView waitForNextPresentationUpdate];

    EXPECT_EQ(topInset, NSHeight([[webView _topScrollPocket] frame]));

    [NSNotificationCenter.defaultCenter removeObserver:enterObserver.get()];
    [NSNotificationCenter.defaultCenter removeObserver:exitObserver.get()];
}

TEST(ObscuredContentInsets, ScrollPocketIgnoresFullScreenTitlebarHeightForSubscrollers)
{
    [NSApp setActivationPolicy:NSApplicationActivationPolicyRegular];
    [NSApp activateIgnoringOtherApps:YES];

    RetainPtr scrollView = adoptNS([[NSScrollView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600)]);
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600)]);
    [webView _setAutomaticallyAdjustsContentInsets:NO];

    [scrollView setAutoresizingMask:NSViewWidthSizable | NSViewHeightSizable];
    [scrollView setDocumentView:webView.get()];
    [webView setAutoresizingMask:NSViewWidthSizable | NSViewHeightSizable];
    [webView setObscuredContentInsets:NSEdgeInsetsMake(0, 0, 0, 0)];

    auto styleMask = NSWindowStyleMaskTitled | NSWindowStyleMaskClosable | NSWindowStyleMaskResizable | NSWindowStyleMaskFullSizeContentView;
    RetainPtr toolbar = adoptNS([[NSToolbar alloc] initWithIdentifier:@"ScrollPocketTestToolbar"]);
    RetainPtr window = adoptNS([[NSWindow alloc] initWithContentRect:NSMakeRect(0, 0, 800, 600) styleMask:styleMask backing:NSBackingStoreBuffered defer:NO]);

    [window setCollectionBehavior:[window collectionBehavior] | NSWindowCollectionBehaviorFullScreenPrimary];
    [window setToolbar:toolbar.get()];

    // Attach a titlebar accessory so AppKit does not autohide the fullscreen toolbar mid-test.
    RetainPtr accessoryViewController = adoptNS([[NSTitlebarAccessoryViewController alloc] init]);
    [accessoryViewController setView:adoptNS([[NSView alloc] initWithFrame:NSMakeRect(0, 0, 1, 1)]).get()];
    [accessoryViewController setLayoutAttribute:NSLayoutAttributeRight];
    [window addTitlebarAccessoryViewController:accessoryViewController.get()];

    [[window contentView] addSubview:scrollView];
    [scrollView setFrame:[[window contentView] bounds]];
    [webView setFrame:[[window contentView] bounds]];
    [window makeKeyAndOrderFront:nil];

    [webView synchronouslyLoadTestPageNamed:@"simple-tall"];
    [webView waitForNextPresentationUpdate];

    // Outside fullscreen, with no obscured inset, there is nothing for a top scroll pocket to fill.
    EXPECT_NULL([webView _topScrollPocket]);
    EXPECT_EQ(0, [webView _fullScreenTitlebarOverlayHeightForTesting]);

    __block bool didEnter = false;
    __block bool didExit = false;
    RetainPtr enterObserver = [NSNotificationCenter.defaultCenter addObserverForName:NSWindowDidEnterFullScreenNotification object:window.get() queue:nil usingBlock:^(NSNotification *) {
        didEnter = true;
    }];
    RetainPtr exitObserver = [NSNotificationCenter.defaultCenter addObserverForName:NSWindowDidExitFullScreenNotification object:window.get() queue:nil usingBlock:^(NSNotification *) {
        didExit = true;
    }];

    [window toggleFullScreen:nil];
    EXPECT_TRUE(Util::runFor(&didEnter, 10_s));
    [webView waitForNextPresentationUpdate];

    auto overlayHeight = [webView _fullScreenTitlebarOverlayHeightForTesting];
    EXPECT_GT(overlayHeight, 0);

    EXPECT_NULL([webView _topScrollPocket]);

    [window toggleFullScreen:nil];
    EXPECT_TRUE(Util::runFor(&didExit, 10_s));
    [webView waitForNextPresentationUpdate];

    EXPECT_NULL([webView _topScrollPocket]);

    [NSNotificationCenter.defaultCenter removeObserver:enterObserver.get()];
    [NSNotificationCenter.defaultCenter removeObserver:exitObserver.get()];
}

static RetainPtr<NSWindow> createFullScreenCapableWindow()
{
    auto styleMask = NSWindowStyleMaskTitled | NSWindowStyleMaskClosable | NSWindowStyleMaskResizable | NSWindowStyleMaskFullSizeContentView;
    RetainPtr toolbar = adoptNS([[NSToolbar alloc] initWithIdentifier:@"ScrollPocketTestToolbar"]);
    RetainPtr window = adoptNS([[NSWindow alloc] initWithContentRect:NSMakeRect(0, 0, 800, 600) styleMask:styleMask backing:NSBackingStoreBuffered defer:NO]);

    [window setCollectionBehavior:[window collectionBehavior] | NSWindowCollectionBehaviorFullScreenPrimary];
    [window setToolbar:toolbar.get()];

    // Attach a titlebar accessory so AppKit does not autohide the fullscreen toolbar mid-test.
    RetainPtr accessoryViewController = adoptNS([[NSTitlebarAccessoryViewController alloc] init]);
    [accessoryViewController setView:adoptNS([[NSView alloc] initWithFrame:NSMakeRect(0, 0, 1, 1)]).get()];
    [accessoryViewController setLayoutAttribute:NSLayoutAttributeRight];
    [window addTitlebarAccessoryViewController:accessoryViewController.get()];

    return window;
}

TEST(ObscuredContentInsets, ScrollPocketCoversFullScreenTitlebarAfterReload)
{
    constexpr CGFloat topInset = 20;

    [NSApp setActivationPolicy:NSApplicationActivationPolicyRegular];
    [NSApp activateIgnoringOtherApps:YES];

    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600)]);
    [webView _setAutomaticallyAdjustsContentInsets:NO];
    [webView setObscuredContentInsets:NSEdgeInsetsMake(topInset, 0, 0, 0)];
    [webView setAutoresizingMask:NSViewWidthSizable | NSViewHeightSizable];

    RetainPtr window = createFullScreenCapableWindow();
    [[window contentView] addSubview:webView.get()];
    [webView setFrame:[[window contentView] bounds]];
    [window makeKeyAndOrderFront:nil];

    [webView synchronouslyLoadTestPageNamed:@"top-fixed-element"];
    [webView waitForNextPresentationUpdate];

    EXPECT_NOT_NULL([webView _topScrollPocket]);

    __block bool didEnter = false;
    __block bool didExit = false;
    RetainPtr enterObserver = [NSNotificationCenter.defaultCenter addObserverForName:NSWindowDidEnterFullScreenNotification object:window.get() queue:nil usingBlock:^(NSNotification *) {
        didEnter = true;
    }];
    RetainPtr exitObserver = [NSNotificationCenter.defaultCenter addObserverForName:NSWindowDidExitFullScreenNotification object:window.get() queue:nil usingBlock:^(NSNotification *) {
        didExit = true;
    }];

    [window toggleFullScreen:nil];
    EXPECT_TRUE(Util::runFor(&didEnter, 10_s));
    [webView waitForNextPresentationUpdate];

    auto overlayHeight = [webView _fullScreenTitlebarOverlayHeightForTesting];
    EXPECT_GT(overlayHeight, topInset);

    auto screenTopSafeArea = [[[webView window] screen] safeAreaInsets].top;
    EXPECT_NEAR(overlayHeight - screenTopSafeArea, NSHeight([[webView _topScrollPocket] frame]), 1);

    RetainPtr expectedColor = [webView _sampledTopFixedPositionContentColor];
    EXPECT_NOT_NULL(expectedColor.get());
    EXPECT_TRUE(Util::compareColors([[webView _topScrollPocket] captureColor], expectedColor.get()));

    __block bool reloadCommitted = false;
    RetainPtr navigationDelegate = adoptNS([[TestNavigationDelegate alloc] init]);
    [navigationDelegate setDidCommitNavigation:^(WKWebView *view, WKNavigation *) {
        [view _doAfterNextPresentationUpdate:^{
            reloadCommitted = true;
        }];
    }];
    [webView setNavigationDelegate:navigationDelegate.get()];

    [webView reload];
    Util::run(&reloadCommitted);
    [webView waitForNextPresentationUpdate];

    EXPECT_NOT_NULL([webView _topScrollPocket]);
    EXPECT_NEAR(overlayHeight - screenTopSafeArea, NSHeight([[webView _topScrollPocket] frame]), 1);

    RetainPtr expectedColorAfterReload = [webView _sampledTopFixedPositionContentColor];
    EXPECT_NOT_NULL(expectedColorAfterReload.get());
    EXPECT_TRUE(Util::compareColors([[webView _topScrollPocket] captureColor], expectedColorAfterReload.get()));

    [window toggleFullScreen:nil];
    EXPECT_TRUE(Util::runFor(&didExit, 10_s));
    [webView waitForNextPresentationUpdate];

    [NSNotificationCenter.defaultCenter removeObserver:enterObserver.get()];
    [NSNotificationCenter.defaultCenter removeObserver:exitObserver.get()];
}

TEST(ObscuredContentInsets, ScrollPocketCoversFullScreenTitlebarAfterMovingIntoFullScreenWindow)
{
    constexpr CGFloat topInset = 20;

    [NSApp setActivationPolicy:NSApplicationActivationPolicyRegular];
    [NSApp activateIgnoringOtherApps:YES];

    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600)]);
    [webView _setAutomaticallyAdjustsContentInsets:NO];
    [webView setObscuredContentInsets:NSEdgeInsetsMake(topInset, 0, 0, 0)];
    [webView setAutoresizingMask:NSViewWidthSizable | NSViewHeightSizable];

    RetainPtr originalWindow = createFullScreenCapableWindow();
    [[originalWindow contentView] addSubview:webView.get()];
    [webView setFrame:[[originalWindow contentView] bounds]];
    [originalWindow makeKeyAndOrderFront:nil];

    [webView synchronouslyLoadTestPageNamed:@"top-fixed-element"];
    [webView waitForNextPresentationUpdate];

    EXPECT_NOT_NULL([webView _topScrollPocket]);

    // Set up a second window and put it into fullscreen *before* the WKWebView is moved into it.
    RetainPtr fullScreenWindow = createFullScreenCapableWindow();
    [fullScreenWindow makeKeyAndOrderFront:nil];

    __block bool didEnter = false;
    __block bool didExit = false;
    RetainPtr enterObserver = [NSNotificationCenter.defaultCenter addObserverForName:NSWindowDidEnterFullScreenNotification object:fullScreenWindow.get() queue:nil usingBlock:^(NSNotification *) {
        didEnter = true;
    }];
    RetainPtr exitObserver = [NSNotificationCenter.defaultCenter addObserverForName:NSWindowDidExitFullScreenNotification object:fullScreenWindow.get() queue:nil usingBlock:^(NSNotification *) {
        didExit = true;
    }];

    [fullScreenWindow toggleFullScreen:nil];
    EXPECT_TRUE(Util::runFor(&didEnter, 10_s));

    EXPECT_TRUE([fullScreenWindow styleMask] & NSWindowStyleMaskFullScreen);

    // Move the WKWebView into the already-fullscreen window.
    [webView removeFromSuperview];
    [[fullScreenWindow contentView] addSubview:webView.get()];
    [webView setFrame:[[fullScreenWindow contentView] bounds]];
    [webView waitForNextPresentationUpdate];

    auto overlayHeight = [webView _fullScreenTitlebarOverlayHeightForTesting];
    EXPECT_GT(overlayHeight, topInset);

    auto screenTopSafeArea = [[[webView window] screen] safeAreaInsets].top;
    EXPECT_NEAR(overlayHeight - screenTopSafeArea, NSHeight([[webView _topScrollPocket] frame]), 1);

    RetainPtr expectedColor = [webView _sampledTopFixedPositionContentColor];
    EXPECT_NOT_NULL(expectedColor.get());
    EXPECT_TRUE(Util::compareColors([[webView _topScrollPocket] captureColor], expectedColor.get()));

    [fullScreenWindow toggleFullScreen:nil];
    EXPECT_TRUE(Util::runFor(&didExit, 10_s));
    [webView waitForNextPresentationUpdate];

    [NSNotificationCenter.defaultCenter removeObserver:enterObserver.get()];
    [NSNotificationCenter.defaultCenter removeObserver:exitObserver.get()];
}

#endif // ENABLE(SCROLL_POCKET_IN_FULLSCREEN)

#endif // PLATFORM(MAC)

#endif // ENABLE(CONTENT_INSET_BACKGROUND_FILL)

} // namespace TestWebKitAPI
