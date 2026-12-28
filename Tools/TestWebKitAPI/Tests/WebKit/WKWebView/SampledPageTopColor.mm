/*
 * Copyright (C) 2021 Apple Inc. All rights reserved.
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

#import "Helpers/cocoa/CGImagePixelReader.h"
#import "Helpers/cocoa/TestCocoa.h"
#import "Helpers/cocoa/TestNavigationDelegate.h"
#import "Helpers/cocoa/TestWKWebView.h"
#import "Helpers/ios/UserInterfaceSwizzler.h"
#import "Helpers/Utilities.h"
#import "Helpers/mac/AppKitSPI.h"
#import <WebCore/Color.h>
#import <WebKit/WKPreferencesPrivate.h>
#import <WebKit/WKWebViewConfigurationPrivate.h>
#import <WebKit/WKWebViewPrivate.h>
#import <WebKit/WKWebViewPrivateForTesting.h>
#import <WebKit/_WKFeature.h>
#import <wtf/Function.h>
#import <wtf/RetainPtr.h>
#import <wtf/WeakObjCPtr.h>
#import <wtf/text/StringBuilder.h>

#if PLATFORM(IOS) || PLATFORM(MACCATALYST) || PLATFORM(VISION)
#import "Helpers/ios/IOSMouseEventTestHarness.h"
#endif

#define EXPECT_IN_RANGE(actual, min, max) \
    EXPECT_GE(actual, min); \
    EXPECT_LE(actual, max);

@interface TestKVOWrapper : NSObject

- (instancetype)initWithObservable:(NSObject *)observable keyPath:(NSString *)keyPath callback:(Function<void()>&&)callback;

@end

@implementation TestKVOWrapper {
    RetainPtr<NSObject> _observable;
    RetainPtr<NSString> _keyPath;
    Function<void()> _callback;
}

- (instancetype)initWithObservable:(NSObject *)observable keyPath:(NSString *)keyPath callback:(Function<void()>&&)callback
{
    if (!(self = [super init]))
        return nil;

    _observable = observable;
    _keyPath = keyPath;
    _callback = WTF::move(callback);

    [_observable addObserver:self forKeyPath:_keyPath.get() options:0 context:nil];

    return self;
}

- (void)dealloc
{
    [_observable removeObserver:self forKeyPath:_keyPath.get() context:nullptr];

    [super dealloc];
}

- (void)observeValueForKeyPath:(NSString *)keyPath ofObject:(id)object change:(NSDictionary *)change context:(void *)context
{
    _callback();
}

@end

namespace TestWebKitAPI {

static RetainPtr<TestWKWebView> createWebViewWithSampledPageTopColorMaxDifference(double sampledPageTopColorMaxDifference, double sampledPageTopColorMinHeight = 0)
{
    RetainPtr configuration = adoptNS([[WKWebViewConfiguration alloc] init]);
    [configuration _setSampledPageTopColorMaxDifference:sampledPageTopColorMaxDifference];
    [configuration _setSampledPageTopColorMinHeight:sampledPageTopColorMinHeight];

    return adoptNS([[TestWKWebView alloc] initWithFrame:CGRectMake(0, 0, 800, 600) configuration:configuration.get()]);
}

static void waitForSampledPageTopColorToChange(TestWKWebView *webView, Function<void()>&& trigger = nullptr)
{
    bool done = false;
    RetainPtr sampledPageTopColorObserver = adoptNS([[TestKVOWrapper alloc] initWithObservable:webView keyPath:@"_sampledPageTopColor" callback:[&] {
        done = true;
    }]);

    if (trigger)
        trigger();

    TestWebKitAPI::Util::run(&done);
}

static void waitForSampledPageTopColorToChangeForHTML(TestWKWebView *webView, String&& html)
{
    waitForSampledPageTopColorToChange(webView, [webView, html = WTF::move(html)] () mutable {
        [webView synchronouslyLoadHTMLStringAndWaitUntilAllImmediateChildFramesPaint:html.createNSString().get()];
    });
}

static bool waitForAnimationsToFinish(TestWKWebView *webView)
{
    return TestWebKitAPI::Util::waitFor([&] {
        return [[webView objectByEvaluatingJavaScript:@"document.getAnimations().every(animation => animation.playState == 'finished')"] boolValue];
    });
}

static String createHTMLGradientWithColorStops(String&& direction, Vector<String>&& colorStops)
{
    EXPECT_GE(colorStops.size(), 2UL);

    StringBuilder gradientBuilder;
    gradientBuilder.append("<body style=\"background-image: linear-gradient(to "_s);
    gradientBuilder.append(WTF::move(direction));
    for (auto&& colorStop : WTF::move(colorStops)) {
        gradientBuilder.append(", "_s);
        gradientBuilder.append(WTF::move(colorStop));
    }
    gradientBuilder.append(")\">Test"_s);
    return gradientBuilder.toString();
}

#if ENABLE(MANAGED_REFRESHCONTROL_APPEARANCE)

static RetainPtr<TestWKWebView> createWebViewWithRefreshControl()
{
    RetainPtr webView = createWebViewWithSampledPageTopColorMaxDifference(5);
#if PLATFORM(MAC)
    RetainPtr refreshController = adoptNS([[NSRefreshController alloc] init]);
    [webView setRefreshController:refreshController];
#else
    RetainPtr refreshControl = adoptNS([[UIRefreshControl alloc] init]);
    [[webView scrollView] setRefreshControl:refreshControl];
#endif
    return webView;
}

static void expectRefreshControlLightAppearance(TestWKWebView *webView)
{
#if PLATFORM(MAC)
    RetainPtr<NSString> appearanceName = webView.refreshController.refreshControl.appearance.name;
    EXPECT_TRUE([appearanceName isEqualToString:NSAppearanceNameAqua]);
#else
    EXPECT_EQ([webView scrollView].refreshControl.traitOverrides.userInterfaceStyle, UIUserInterfaceStyleLight);
#endif
}

static void expectRefreshControlDarkAppearance(TestWKWebView *webView)
{
#if PLATFORM(MAC)
    RetainPtr<NSString> appearanceName = webView.refreshController.refreshControl.appearance.name;
    EXPECT_TRUE([appearanceName isEqualToString:NSAppearanceNameDarkAqua]);
#else
    EXPECT_EQ([webView scrollView].refreshControl.traitOverrides.userInterfaceStyle, UIUserInterfaceStyleDark);
#endif
}

static void waitForUnderPageBackgroundColorToChange(TestWKWebView *webView, Function<void()>&& trigger)
{
    bool done = false;
    RetainPtr observer = adoptNS([[TestKVOWrapper alloc] initWithObservable:webView keyPath:@"underPageBackgroundColor" callback:[&done] {
        done = true;
    }]);

    trigger();

    TestWebKitAPI::Util::run(&done);
}

static void testLightToDarkBackgroundColorChange()
{
    RetainPtr webView = createWebViewWithRefreshControl();

    [webView synchronouslyLoadHTMLStringAndWaitUntilAllImmediateChildFramesPaint:@"<body>Test"];
    expectRefreshControlLightAppearance(webView.get());

    waitForUnderPageBackgroundColorToChange(webView.get(), [&] {
        [webView objectByEvaluatingJavaScript:@"document.body.style.backgroundColor = 'black'"];
    });
    expectRefreshControlDarkAppearance(webView.get());
}

TEST(SampledPageTopColor, RefreshControlAppearanceLightToDark)
{
    testLightToDarkBackgroundColorChange();
}

#if PLATFORM(IOS_FAMILY)
TEST(SampledPageTopColor, RefreshControlAppearanceLightToDarkIPad)
{
    IPadUserInterfaceSwizzler iPadUserInterface;
    testLightToDarkBackgroundColorChange();
}
#endif

static void testDarkToLightBackgroundColorChange()
{
    RetainPtr webView = createWebViewWithRefreshControl();

    waitForUnderPageBackgroundColorToChange(webView.get(), [&] {
        [webView synchronouslyLoadHTMLStringAndWaitUntilAllImmediateChildFramesPaint:@"<body style='background-color: black'>Test"];
    });
    expectRefreshControlDarkAppearance(webView.get());

    waitForUnderPageBackgroundColorToChange(webView.get(), [&] {
        [webView objectByEvaluatingJavaScript:@"document.body.style.backgroundColor = 'white'"];
    });
    expectRefreshControlLightAppearance(webView.get());
}

TEST(SampledPageTopColor, RefreshControlAppearanceDarkToLight)
{
    testDarkToLightBackgroundColorChange();
}

#if PLATFORM(IOS_FAMILY)
TEST(SampledPageTopColor, RefreshControlAppearanceDarkToLightIPad)
{
    IPadUserInterfaceSwizzler iPadUserInterface;
    testDarkToLightBackgroundColorChange();
}
#endif

static void testLightToDarkPageNavigation()
{
    RetainPtr webView = createWebViewWithRefreshControl();

    [webView synchronouslyLoadHTMLStringAndWaitUntilAllImmediateChildFramesPaint:@"<body>Test"];
    expectRefreshControlLightAppearance(webView.get());

    waitForUnderPageBackgroundColorToChange(webView.get(), [&] {
        [webView synchronouslyLoadHTMLStringAndWaitUntilAllImmediateChildFramesPaint:@"<body style='background-color: black'>Test"];
    });
    expectRefreshControlDarkAppearance(webView.get());
}

TEST(SampledPageTopColor, RefreshControlAppearanceLightToDarkNavigation)
{
    testLightToDarkPageNavigation();
}

#if PLATFORM(IOS_FAMILY)
TEST(SampledPageTopColor, RefreshControlAppearanceLightToDarkNavigationIPad)
{
    IPadUserInterfaceSwizzler iPadUserInterface;
    testLightToDarkPageNavigation();
}
#endif

static void testDarkToLightPageNavigation()
{
    RetainPtr webView = createWebViewWithRefreshControl();

    waitForUnderPageBackgroundColorToChange(webView.get(), [&] {
        [webView synchronouslyLoadHTMLStringAndWaitUntilAllImmediateChildFramesPaint:@"<body style='background-color: black'>Test"];
    });
    expectRefreshControlDarkAppearance(webView.get());

    waitForUnderPageBackgroundColorToChange(webView.get(), [&] {
        [webView synchronouslyLoadHTMLStringAndWaitUntilAllImmediateChildFramesPaint:@"<body>Test"];
    });
    expectRefreshControlLightAppearance(webView.get());
}

TEST(SampledPageTopColor, RefreshControlAppearanceDarkToLightNavigation)
{
    testDarkToLightPageNavigation();
}

#if PLATFORM(IOS_FAMILY)
TEST(SampledPageTopColor, RefreshControlAppearanceDarkToLightNavigationIPad)
{
    IPadUserInterfaceSwizzler iPadUserInterface;
    testDarkToLightPageNavigation();
}
#endif

static NSString *fixedHeaderPageHTML(NSString *headerColor, NSString *bodyColor)
{
    return [NSString stringWithFormat:@""
        "<style>"
        "    html, body { margin: 0; width: 100%%; height: 100%%; }"
        "    .tall { height: 4000px; }"
        "    header { position: fixed; top: 0; left: 0; width: 100%%; height: 100px; background: %@; }"
        "</style>"
        "<body style='background-color: %@'>"
        "    <header></header>"
        "    <p>Test</p>"
        "    <div class='tall'></div>"
        "</body>", headerColor, bodyColor];
}

static void addObscuredTopContentInsets(TestWKWebView *webView)
{
#if PLATFORM(MAC)
    [webView _setTopContentInset:75];
#else
    auto insets = UIEdgeInsetsMake(75, 0, 0, 0);
    auto insetSize = UIEdgeInsetsInsetRect([webView bounds], insets).size;
    [webView _setObscuredInsets:insets];
    RetainPtr scrollView = [webView scrollView];
    [scrollView setContentInsetAdjustmentBehavior:UIScrollViewContentInsetAdjustmentNever];
    [scrollView setContentInset:insets];
    [webView _overrideLayoutParametersWithMinimumLayoutSize:insetSize minimumUnobscuredSizeOverride:insetSize maximumUnobscuredSizeOverride:insetSize];
#endif
}

static void scrollPageDown(TestWKWebView *webView)
{
#if PLATFORM(MAC)
    {
        __block bool done = false;
        [webView _startMonitoringWheelEventsForTestingWithCompletionHandler:^{
            done = true;
        }];
        TestWebKitAPI::Util::run(&done);
    }
    [webView waitForNextPresentationUpdate];

    [webView wheelEventAtPoint:NSMakePoint(400, 300) wheelDelta:CGSizeMake(0, -1) phase:kCGScrollPhaseBegan momentumPhase:kCGMomentumScrollPhaseNone];
    [webView wheelEventAtPoint:NSMakePoint(400, 300) wheelDelta:CGSizeMake(0, -200) phase:kCGScrollPhaseChanged momentumPhase:kCGMomentumScrollPhaseNone];
    [webView wheelEventAtPoint:NSMakePoint(400, 300) wheelDelta:CGSizeMake(0, 0) phase:kCGScrollPhaseEnded momentumPhase:kCGMomentumScrollPhaseNone];

    {
        __block bool done = false;
        [webView _waitForWheelEventsToCompleteForTestingWithCompletionHandler:^{
            done = true;
        }];
        TestWebKitAPI::Util::run(&done);
    }
    [webView waitForNextPresentationUpdate];
#else
    RetainPtr scrollView = [webView scrollView];
    auto contentInsetTop = [scrollView contentInset].top;
    [scrollView setContentOffset:CGPointMake(0, -contentInsetTop + 200)];
    [webView waitForNextVisibleContentRectUpdate];
    [webView waitForNextPresentationUpdate];
#endif
}

static void testFixedHeaderWithInsetsLightHeader(bool expectStaleAfterScroll)
{
    RetainPtr webView = createWebViewWithRefreshControl();
    addObscuredTopContentInsets(webView.get());

    waitForUnderPageBackgroundColorToChange(webView.get(), [&] {
        [webView synchronouslyLoadHTMLStringAndWaitUntilAllImmediateChildFramesPaint:fixedHeaderPageHTML(@"white", @"black")];
    });
    [webView waitForNextPresentationUpdate];
    expectRefreshControlLightAppearance(webView.get());

    waitForUnderPageBackgroundColorToChange(webView.get(), [&] {
        [webView objectByEvaluatingJavaScript:@"document.querySelector('header').style.backgroundColor = 'black'; document.body.style.backgroundColor = 'white'"];
    });
    [webView waitForNextPresentationUpdate];
    expectRefreshControlDarkAppearance(webView.get());

    scrollPageDown(webView.get());

    waitForUnderPageBackgroundColorToChange(webView.get(), [&] {
        [webView objectByEvaluatingJavaScript:@"document.querySelector('header').style.backgroundColor = 'white'; document.body.style.backgroundColor = 'black'"];
    });
    [webView waitForNextPresentationUpdate];

    if (expectStaleAfterScroll)
        expectRefreshControlDarkAppearance(webView.get());
    else
        expectRefreshControlLightAppearance(webView.get());
}

TEST(SampledPageTopColor, RefreshControlAppearanceWithInsetsLightHeader)
{
#if PLATFORM(MAC)
    testFixedHeaderWithInsetsLightHeader(true);
#else
    testFixedHeaderWithInsetsLightHeader(false);
#endif
}

#if PLATFORM(IOS_FAMILY)
TEST(SampledPageTopColor, RefreshControlAppearanceWithInsetsLightHeaderIPad)
{
    IPadUserInterfaceSwizzler iPadUserInterface;
    testFixedHeaderWithInsetsLightHeader(true);
}
#endif

static void testFixedHeaderWithInsetsDarkHeader(bool expectStaleAfterScroll)
{
    RetainPtr webView = createWebViewWithRefreshControl();
    addObscuredTopContentInsets(webView.get());

    [webView synchronouslyLoadHTMLStringAndWaitUntilAllImmediateChildFramesPaint:fixedHeaderPageHTML(@"black", @"white")];
    [webView waitForNextPresentationUpdate];
    expectRefreshControlDarkAppearance(webView.get());

    waitForUnderPageBackgroundColorToChange(webView.get(), [&] {
        [webView objectByEvaluatingJavaScript:@"document.querySelector('header').style.backgroundColor = 'white'; document.body.style.backgroundColor = 'black'"];
    });
    [webView waitForNextPresentationUpdate];
    expectRefreshControlLightAppearance(webView.get());

    scrollPageDown(webView.get());

    waitForUnderPageBackgroundColorToChange(webView.get(), [&] {
        [webView objectByEvaluatingJavaScript:@"document.querySelector('header').style.backgroundColor = 'black'; document.body.style.backgroundColor = 'white'"];
    });
    [webView waitForNextPresentationUpdate];

    if (expectStaleAfterScroll)
        expectRefreshControlLightAppearance(webView.get());
    else
        expectRefreshControlDarkAppearance(webView.get());
}

TEST(SampledPageTopColor, RefreshControlAppearanceWithInsetsDarkHeader)
{
#if PLATFORM(MAC)
    testFixedHeaderWithInsetsDarkHeader(true);
#else
    testFixedHeaderWithInsetsDarkHeader(false);
#endif
}

#if PLATFORM(IOS_FAMILY)
TEST(SampledPageTopColor, RefreshControlAppearanceWithInsetsDarkHeaderIPad)
{
    IPadUserInterfaceSwizzler iPadUserInterface;
    testFixedHeaderWithInsetsDarkHeader(true);
}
#endif

static void testFixedHeaderWithoutInsetsLightHeader()
{
    RetainPtr webView = createWebViewWithRefreshControl();

    waitForUnderPageBackgroundColorToChange(webView.get(), [&] {
        [webView synchronouslyLoadHTMLStringAndWaitUntilAllImmediateChildFramesPaint:fixedHeaderPageHTML(@"white", @"black")];
    });
    [webView waitForNextPresentationUpdate];
    expectRefreshControlDarkAppearance(webView.get());

    waitForUnderPageBackgroundColorToChange(webView.get(), [&] {
        [webView objectByEvaluatingJavaScript:@"document.querySelector('header').style.backgroundColor = 'black'; document.body.style.backgroundColor = 'white'"];
    });
    [webView waitForNextPresentationUpdate];
    expectRefreshControlLightAppearance(webView.get());

    scrollPageDown(webView.get());

    waitForUnderPageBackgroundColorToChange(webView.get(), [&] {
        [webView objectByEvaluatingJavaScript:@"document.querySelector('header').style.backgroundColor = 'white'; document.body.style.backgroundColor = 'black'"];
    });
    [webView waitForNextPresentationUpdate];
    expectRefreshControlDarkAppearance(webView.get());
}

TEST(SampledPageTopColor, RefreshControlAppearanceWithoutInsetsLightHeader)
{
    testFixedHeaderWithoutInsetsLightHeader();
}

#if PLATFORM(IOS_FAMILY)
TEST(SampledPageTopColor, RefreshControlAppearanceWithoutInsetsLightHeaderIPad)
{
    IPadUserInterfaceSwizzler iPadUserInterface;
    testFixedHeaderWithoutInsetsLightHeader();
}
#endif

static void testFixedHeaderWithoutInsetsDarkHeader()
{
    RetainPtr webView = createWebViewWithRefreshControl();

    [webView synchronouslyLoadHTMLStringAndWaitUntilAllImmediateChildFramesPaint:fixedHeaderPageHTML(@"black", @"white")];
    [webView waitForNextPresentationUpdate];
    expectRefreshControlLightAppearance(webView.get());

    waitForUnderPageBackgroundColorToChange(webView.get(), [&] {
        [webView objectByEvaluatingJavaScript:@"document.querySelector('header').style.backgroundColor = 'white'; document.body.style.backgroundColor = 'black'"];
    });
    [webView waitForNextPresentationUpdate];
    expectRefreshControlDarkAppearance(webView.get());

    scrollPageDown(webView.get());

    waitForUnderPageBackgroundColorToChange(webView.get(), [&] {
        [webView objectByEvaluatingJavaScript:@"document.querySelector('header').style.backgroundColor = 'black'; document.body.style.backgroundColor = 'white'"];
    });
    [webView waitForNextPresentationUpdate];
    expectRefreshControlLightAppearance(webView.get());
}

TEST(SampledPageTopColor, RefreshControlAppearanceWithoutInsetsDarkHeader)
{
    testFixedHeaderWithoutInsetsDarkHeader();
}

#if PLATFORM(IOS_FAMILY)
TEST(SampledPageTopColor, RefreshControlAppearanceWithoutInsetsDarkHeaderIPad)
{
    IPadUserInterfaceSwizzler iPadUserInterface;
    testFixedHeaderWithoutInsetsDarkHeader();
}
#endif

#if PLATFORM(IOS_FAMILY)

static void testScrollViewBackgroundColorOverride()
{
    RetainPtr webView = createWebViewWithRefreshControl();

    waitForUnderPageBackgroundColorToChange(webView.get(), [&] {
        [webView synchronouslyLoadHTMLStringAndWaitUntilAllImmediateChildFramesPaint:@"<body style='background-color: black'>Test"];
    });
    expectRefreshControlDarkAppearance(webView.get());

    [[webView scrollView] setBackgroundColor:[UIColor whiteColor]];
    [webView waitForNextPresentationUpdate];
    expectRefreshControlLightAppearance(webView.get());
}

TEST(SampledPageTopColor, RefreshControlAppearanceScrollViewBackgroundColor)
{
    testScrollViewBackgroundColorOverride();
}

TEST(SampledPageTopColor, RefreshControlAppearanceScrollViewBackgroundColorIPad)
{
    IPadUserInterfaceSwizzler iPadUserInterface;
    testScrollViewBackgroundColorOverride();
}

static void testScrollViewBackgroundColorOverrideWithInsets()
{
    RetainPtr webView = createWebViewWithRefreshControl();
    addObscuredTopContentInsets(webView.get());

    waitForUnderPageBackgroundColorToChange(webView.get(), [&] {
        [webView synchronouslyLoadHTMLStringAndWaitUntilAllImmediateChildFramesPaint:fixedHeaderPageHTML(@"black", @"black")];
    });
    [webView waitForNextPresentationUpdate];
    expectRefreshControlDarkAppearance(webView.get());

    [[webView scrollView] setBackgroundColor:[UIColor whiteColor]];
    [webView waitForNextPresentationUpdate];
    expectRefreshControlDarkAppearance(webView.get());
}

TEST(SampledPageTopColor, RefreshControlAppearanceScrollViewBGWithInsets)
{
    testScrollViewBackgroundColorOverrideWithInsets();
}

TEST(SampledPageTopColor, RefreshControlAppearanceScrollViewBGWithInsetsIPad)
{
    IPadUserInterfaceSwizzler iPadUserInterface;
    testScrollViewBackgroundColorOverrideWithInsets();
}

static void testScrollViewBackgroundColorOverrideWithoutInsets()
{
    RetainPtr webView = createWebViewWithRefreshControl();

    waitForUnderPageBackgroundColorToChange(webView.get(), [&] {
        [webView synchronouslyLoadHTMLStringAndWaitUntilAllImmediateChildFramesPaint:fixedHeaderPageHTML(@"black", @"black")];
    });
    [webView waitForNextPresentationUpdate];
    expectRefreshControlDarkAppearance(webView.get());

    [[webView scrollView] setBackgroundColor:[UIColor whiteColor]];
    [webView waitForNextPresentationUpdate];
    expectRefreshControlLightAppearance(webView.get());
}

TEST(SampledPageTopColor, RefreshControlAppearanceScrollViewBGWithoutInsets)
{
    testScrollViewBackgroundColorOverrideWithoutInsets();
}

TEST(SampledPageTopColor, RefreshControlAppearanceScrollViewBGWithoutInsetsIPad)
{
    IPadUserInterfaceSwizzler iPadUserInterface;
    testScrollViewBackgroundColorOverrideWithoutInsets();
}

#endif // PLATFORM(IOS_FAMILY)

#endif // ENABLE(MANAGED_REFRESHCONTROL_APPEARANCE)


TEST(SampledPageTopColor, ZeroMaxDifference)
{
    auto webView = createWebViewWithSampledPageTopColorMaxDifference(0);
    EXPECT_NULL([webView _sampledPageTopColor]);

    [webView synchronouslyLoadHTMLStringAndWaitUntilAllImmediateChildFramesPaint:createHTMLGradientWithColorStops("right"_s, { "red"_s, "red"_s }).createNSString().get()];
    EXPECT_NULL([webView _sampledPageTopColor]);
}

TEST(SampledPageTopColor, NegativeMaxDifference)
{
    auto webView = createWebViewWithSampledPageTopColorMaxDifference(-5);
    EXPECT_NULL([webView _sampledPageTopColor]);

    [webView synchronouslyLoadHTMLStringAndWaitUntilAllImmediateChildFramesPaint:createHTMLGradientWithColorStops("right"_s, { "red"_s, "red"_s }).createNSString().get()];
    EXPECT_NULL([webView _sampledPageTopColor]);
}

TEST(SampledPageTopColor, SolidColor)
{
    auto webView = createWebViewWithSampledPageTopColorMaxDifference(5);
    EXPECT_NULL([webView _sampledPageTopColor]);

    waitForSampledPageTopColorToChangeForHTML(webView.get(), createHTMLGradientWithColorStops("right"_s, { "red"_s, "red"_s }));
    EXPECT_EQ(WebCore::roundAndClampToSRGBALossy([webView _sampledPageTopColor].CGColor), WebCore::Color::red);
}

TEST(SampledPageTopColor, DifferentColorsWithoutOutlierBelowMaxDifference)
{
    auto webView = createWebViewWithSampledPageTopColorMaxDifference(5);
    EXPECT_NULL([webView _sampledPageTopColor]);

    waitForSampledPageTopColorToChangeForHTML(webView.get(), createHTMLGradientWithColorStops("right"_s, {
        "lab(1% 0 0)"_s,
        "lab(2% 0 0)"_s,
        "lab(3% 0 0)"_s,
        "lab(4% 0 0)"_s,
        "lab(5% 0 0)"_s,
    }));

    auto components = CGColorGetComponents([webView _sampledPageTopColor].CGColor);
    EXPECT_IN_RANGE(components[0], 0.04, 0.05);
    EXPECT_IN_RANGE(components[1], 0.04, 0.05);
    EXPECT_IN_RANGE(components[2], 0.04, 0.05);
    EXPECT_EQ(components[3], 1);
}

TEST(SampledPageTopColor, DifferentColorsWithLeftOutlierAboveMaxDifference)
{
    auto webView = createWebViewWithSampledPageTopColorMaxDifference(5);
    EXPECT_NULL([webView _sampledPageTopColor]);

    waitForSampledPageTopColorToChangeForHTML(webView.get(), createHTMLGradientWithColorStops("right"_s, {
        "lab(100% 0 0)"_s, // outlier
        "lab(1% 0 0)"_s,
        "lab(2% 0 0)"_s,
        "lab(3% 0 0)"_s,
        "lab(4% 0 0)"_s,
    }));

    auto components = CGColorGetComponents([webView _sampledPageTopColor].CGColor);
    EXPECT_IN_RANGE(components[0], 0.03, 0.04);
    EXPECT_IN_RANGE(components[1], 0.03, 0.04);
    EXPECT_IN_RANGE(components[2], 0.03, 0.04);
    EXPECT_EQ(components[3], 1);
}

TEST(SampledPageTopColor, DifferentColorsWithMiddleOutlierAboveMaxDifference)
{
    auto webView = createWebViewWithSampledPageTopColorMaxDifference(5);
    EXPECT_NULL([webView _sampledPageTopColor]);

    [webView synchronouslyLoadHTMLStringAndWaitUntilAllImmediateChildFramesPaint:createHTMLGradientWithColorStops("right"_s, {
        "lab(1% 0 0)"_s,
        "lab(2% 0 0)"_s,
        "lab(100% 0 0)"_s, // outlier
        "lab(3% 0 0)"_s,
        "lab(4% 0 0)"_s,
    }).createNSString().get()];
    EXPECT_NULL([webView _sampledPageTopColor]);
}

TEST(SampledPageTopColor, DifferentColorsWithRightOutlierAboveMaxDifference)
{
    auto webView = createWebViewWithSampledPageTopColorMaxDifference(5);
    EXPECT_NULL([webView _sampledPageTopColor]);

    waitForSampledPageTopColorToChangeForHTML(webView.get(), createHTMLGradientWithColorStops("right"_s, {
        "lab(1% 0 0)"_s,
        "lab(2% 0 0)"_s,
        "lab(3% 0 0)"_s,
        "lab(4% 0 0)"_s,
        "lab(100% 0 0)"_s, // outlier
    }));

    auto components = CGColorGetComponents([webView _sampledPageTopColor].CGColor);
    EXPECT_IN_RANGE(components[0], 0.03, 0.04);
    EXPECT_IN_RANGE(components[1], 0.03, 0.04);
    EXPECT_IN_RANGE(components[2], 0.03, 0.04);
    EXPECT_EQ(components[3], 1);
}

TEST(SampledPageTopColor, DifferentColorsIndividuallyAboveMaxDifference)
{
    auto webView = createWebViewWithSampledPageTopColorMaxDifference(5);
    EXPECT_NULL([webView _sampledPageTopColor]);

    [webView synchronouslyLoadHTMLStringAndWaitUntilAllImmediateChildFramesPaint:createHTMLGradientWithColorStops("right"_s, {
        "lab(10% 0 0)"_s,
        "lab(20% 0 0)"_s,
        "lab(30% 0 0)"_s,
        "lab(40% 0 0)"_s,
        "lab(50% 0 0)"_s,
    }).createNSString().get()];
    EXPECT_NULL([webView _sampledPageTopColor]);
}

TEST(SampledPageTopColor, DifferentColorsCumulativelyAboveMaxDifference)
{
    auto webView = createWebViewWithSampledPageTopColorMaxDifference(5);
    EXPECT_NULL([webView _sampledPageTopColor]);

    [webView synchronouslyLoadHTMLStringAndWaitUntilAllImmediateChildFramesPaint:createHTMLGradientWithColorStops("right"_s, {
        "lab(1% 0 0)"_s,
        "lab(3% 0 0)"_s,
        "lab(5% 0 0)"_s,
        "lab(7% 0 0)"_s,
        "lab(9% 0 0)"_s,
    }).createNSString().get()];
    EXPECT_NULL([webView _sampledPageTopColor]);
}

TEST(SampledPageTopColor, VerticalGradientBelowMaxDifference)
{
    auto webView = createWebViewWithSampledPageTopColorMaxDifference(5, 100);
    EXPECT_NULL([webView _sampledPageTopColor]);

    [webView synchronouslyLoadHTMLStringAndWaitUntilAllImmediateChildFramesPaint:createHTMLGradientWithColorStops("bottom"_s, {
        "lab(1% 0 0)"_s,
        "lab(2% 0 0)"_s,
        "lab(3% 0 0)"_s,
        "lab(4% 0 0)"_s,
        "lab(5% 0 0)"_s,
        "lab(6% 0 0)"_s,
    }).createNSString().get()];
    auto components = CGColorGetComponents([webView _sampledPageTopColor].CGColor);
    EXPECT_IN_RANGE(components[0], 0.01, 0.02);
    EXPECT_IN_RANGE(components[1], 0.01, 0.02);
    EXPECT_IN_RANGE(components[2], 0.01, 0.02);
    EXPECT_EQ(components[3], 1);
}

TEST(SampledPageTopColor, VerticalGradientAboveMaxDifference)
{
    auto webView = createWebViewWithSampledPageTopColorMaxDifference(5, 100);
    EXPECT_NULL([webView _sampledPageTopColor]);

    [webView synchronouslyLoadHTMLStringAndWaitUntilAllImmediateChildFramesPaint:createHTMLGradientWithColorStops("bottom"_s, { "red"_s, "blue"_s }).createNSString().get()];
    EXPECT_NULL([webView _sampledPageTopColor]);
}

TEST(SampledPageTopColor, HitTestHTMLImage)
{
    auto webView = createWebViewWithSampledPageTopColorMaxDifference(5);
    EXPECT_NULL([webView _sampledPageTopColor]);

    [webView synchronouslyLoadHTMLStringAndWaitUntilAllImmediateChildFramesPaint:@"<body style='margin: 0'><img src='enormous.svg' style='width: 100%; height: 100%'>Test"];
    EXPECT_NULL([webView _sampledPageTopColor]);
}

TEST(SampledPageTopColor, HitTestHTMLCanvasWithoutRenderingContext)
{
    auto webView = createWebViewWithSampledPageTopColorMaxDifference(5);
    EXPECT_NULL([webView _sampledPageTopColor]);

    waitForSampledPageTopColorToChangeForHTML(webView.get(), @"<body style='margin: 0'><canvas style='width: 100%; height: 100%; background-color: red'></canvas>Test");
    EXPECT_EQ(WebCore::roundAndClampToSRGBALossy([webView _sampledPageTopColor].CGColor), WebCore::Color::red);
}

TEST(SampledPageTopColor, HitTestHTMLCanvasWithRenderingContext)
{
    auto webView = createWebViewWithSampledPageTopColorMaxDifference(5);
    EXPECT_NULL([webView _sampledPageTopColor]);

    [webView synchronouslyLoadHTMLStringAndWaitUntilAllImmediateChildFramesPaint:@"<body style='margin: 0'><canvas style='width: 100%; height: 100%; background-color: red'></canvas>Test<script>document.querySelector('canvas').getContext('2d')</script>"];
    EXPECT_NULL([webView _sampledPageTopColor]);
}

TEST(SampledPageTopColor, HitTestCSSBackgroundImage)
{
    auto webView = createWebViewWithSampledPageTopColorMaxDifference(5);
    EXPECT_NULL([webView _sampledPageTopColor]);

    [webView synchronouslyLoadHTMLStringAndWaitUntilAllImmediateChildFramesPaint:@"<body style='margin: 0;'><div style='width: 100%; height: 100%; background-image: url(\'enormous.svg\')'>Test"];
    EXPECT_NULL([webView _sampledPageTopColor]);
}

TEST(SampledPageTopColor, HitTestBeforeCSSTransition)
{
    auto webView = createWebViewWithSampledPageTopColorMaxDifference(5);
    EXPECT_NULL([webView _sampledPageTopColor]);

    waitForSampledPageTopColorToChangeForHTML(webView.get(), @"<body style='margin: 0; transition: background-color 1s'>Test");
    EXPECT_EQ(WebCore::roundAndClampToSRGBALossy([webView _sampledPageTopColor].CGColor), WebCore::Color::white);
}

TEST(SampledPageTopColor, HitTestDuringCSSTransition)
{
    auto webView = createWebViewWithSampledPageTopColorMaxDifference(5);
    EXPECT_NULL([webView _sampledPageTopColor]);

    [webView synchronouslyLoadHTMLStringAndWaitUntilAllImmediateChildFramesPaint:@"<body style='margin: 0; transition: background-color 1000s'>"];
    [webView objectByEvaluatingJavaScript:@"document.body.style.setProperty('background-color', 'red')"];

    TestWebKitAPI::Util::runFor(1_s);

    // Not setting this until now prevents the sampling logic from running because without it the page isn't considered contentful.
    [webView objectByEvaluatingJavaScript:@"document.body.textContent = 'Test'"];
    [webView waitForNextPresentationUpdate];
    EXPECT_NULL([webView _sampledPageTopColor]);
}

TEST(SampledPageTopColor, HitTestAfterCSSTransition)
{
    auto webView = createWebViewWithSampledPageTopColorMaxDifference(5);
    EXPECT_NULL([webView _sampledPageTopColor]);

    [webView synchronouslyLoadHTMLStringAndWaitUntilAllImmediateChildFramesPaint:@"<body style='margin: 0; transition: background-color 0.1s'>"];
    [webView objectByEvaluatingJavaScript:@"document.body.style.setProperty('background-color', 'red')"];

    EXPECT_TRUE(waitForAnimationsToFinish(webView.get()));

    // Not setting this until now prevents the sampling logic from running because without it the page isn't considered contentful.
    [webView objectByEvaluatingJavaScript:@"document.body.textContent = 'Test'"];
    waitForSampledPageTopColorToChange(webView.get());
    EXPECT_EQ(WebCore::roundAndClampToSRGBALossy([webView _sampledPageTopColor].CGColor), WebCore::Color::red);
}

TEST(SampledPageTopColor, HitTestBeforeCSSAnimation)
{
    auto webView = createWebViewWithSampledPageTopColorMaxDifference(5);
    EXPECT_NULL([webView _sampledPageTopColor]);

    waitForSampledPageTopColorToChangeForHTML(webView.get(), @"<style>@keyframes changeBackgroundRed { to { background-color: red; } }</style><body style='margin: 0; animation: changeBackgroundRed 1s forwards paused'>Test");
    EXPECT_EQ(WebCore::roundAndClampToSRGBALossy([webView _sampledPageTopColor].CGColor), WebCore::Color::white);
}

TEST(SampledPageTopColor, HitTestDuringCSSAnimation)
{
    auto webView = createWebViewWithSampledPageTopColorMaxDifference(5);
    EXPECT_NULL([webView _sampledPageTopColor]);

    [webView synchronouslyLoadHTMLStringAndWaitUntilAllImmediateChildFramesPaint:@"<style>@keyframes changeBackgroundRed { to { background-color: red; } }</style><body style='margin: 0; animation: changeBackgroundRed 1000s forwards'>"];

    TestWebKitAPI::Util::runFor(1_s);

    // Not setting this until now prevents the sampling logic from running because without it the page isn't considered contentful.
    [webView objectByEvaluatingJavaScript:@"document.body.textContent = 'Test'"];
    [webView waitForNextPresentationUpdate];
    EXPECT_NULL([webView _sampledPageTopColor]);
}

TEST(SampledPageTopColor, HitTestAfterCSSAnimation)
{
    auto webView = createWebViewWithSampledPageTopColorMaxDifference(5);
    EXPECT_NULL([webView _sampledPageTopColor]);

    [webView synchronouslyLoadHTMLStringAndWaitUntilAllImmediateChildFramesPaint:@"<style>@keyframes changeBackgroundRed { to { background-color: red; } }</style><body style='margin: 0; animation: changeBackgroundRed 0.1s forwards'>"];

    EXPECT_TRUE(waitForAnimationsToFinish(webView.get()));

    // Not setting this until now prevents the sampling logic from running because without it the page isn't considered contentful.
    [webView objectByEvaluatingJavaScript:@"document.body.textContent = 'Test'"];
    waitForSampledPageTopColorToChange(webView.get());
    EXPECT_EQ(WebCore::roundAndClampToSRGBALossy([webView _sampledPageTopColor].CGColor), WebCore::Color::red);
}

TEST(SampledPageTopColor, HitTestCSSPointerEventsNone)
{
    auto webView = createWebViewWithSampledPageTopColorMaxDifference(5);
    EXPECT_NULL([webView _sampledPageTopColor]);

    [webView synchronouslyLoadHTMLStringAndWaitUntilAllImmediateChildFramesPaint:@"<body style='margin: 0'><div style='width: 100%; height: 100%; background-color: red; pointer-events: none'></div>Test"];
    EXPECT_EQ(WebCore::roundAndClampToSRGBALossy([webView _sampledPageTopColor].CGColor), WebCore::Color::red);
}

TEST(SampledPageTopColor, SamplingDoesNotLimitBlurFilter)
{
    // The sampler takes its snapshots with FastAndLowQualityFilters, which limits the standard deviation of blur() to 20px.
    // The box is near enough to the top of the page to be painted in these snapshots. Later paints must draw the full blur.
    NSString *html = @"<meta name='viewport' content='width=device-width, initial-scale=1'>"
        "<body style='margin: 0; background-color: white'>"
        "<div style='position: absolute; top: 150px; left: 300px; width: 200px; height: 200px; background-color: black; filter: blur(60px)'></div>"
        "<div style='position: absolute; top: 500px; left: 600px'>Test</div>"
        "</body>";

    auto webViewWithoutSampling = createWebViewWithSampledPageTopColorMaxDifference(0);
    [webViewWithoutSampling synchronouslyLoadHTMLStringAndWaitUntilAllImmediateChildFramesPaint:html];

    auto webView = createWebViewWithSampledPageTopColorMaxDifference(5);
    waitForSampledPageTopColorToChangeForHTML(webView.get(), html);
    EXPECT_NOT_NULL([webView _sampledPageTopColor]);

    RetainPtr expectedImage = [webViewWithoutSampling snapshotAfterScreenUpdates];
    RetainPtr actualImage = [webView snapshotAfterScreenUpdates];
    ASSERT_NOT_NULL(expectedImage.get());
    ASSERT_NOT_NULL(actualImage.get());
    CGImagePixelReader expected { expectedImage.get() };
    CGImagePixelReader actual { actualImage.get() };

    // 60px to the left of the box, at its vertical center. blur(60px) makes this point darker, blur(20px) does not.
    unsigned x = 240 * expected.width() / 800;
    unsigned y = 250 * expected.height() / 600;
    EXPECT_WK_STRNE("rgb(255, 255, 255)", expected.cssColorAt(x, y));
    EXPECT_WK_STREQ(expected.cssColorAt(x, y), actual.cssColorAt(x, y));
}

TEST(SampledPageTopColor, SamplingFeImageReferencingFilteredAncestor)
{
    RetainPtr configuration = adoptNS([[WKWebViewConfiguration alloc] init]);
    [configuration _setSampledPageTopColorMaxDifference:5];
    bool enabledLayerBasedSVGEngine = false;
    for (_WKFeature *feature in [WKPreferences _features]) {
        if ([feature.key isEqualToString:@"LayerBasedSVGEngineEnabled"]) {
            [[configuration preferences] _setEnabled:YES forFeature:feature];
            enabledLayerBasedSVGEngine = true;
            break;
        }
    }
    ASSERT_TRUE(enabledLayerBasedSVGEngine);
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectMake(0, 0, 800, 600) configuration:configuration.get()]);

    __block bool webProcessTerminated = false;
    RetainPtr navigationDelegate = adoptNS([TestNavigationDelegate new]);
    [navigationDelegate setWebContentProcessDidTerminate:^(WKWebView *, _WKProcessTerminationReason) {
        webProcessTerminated = true;
    }];
    [webView setNavigationDelegate:navigationDelegate.get()];

    // In the snapshots of the sampler, the <feImage> paints the <g> again while the <g> still draws its children into the source image of its filter.
    [webView loadHTMLString:@"<body style='margin: 0; background-color: white'>"
        "<svg width='800' height='300' style='display: block'>"
        "<defs>"
        "<filter id='saturate'><feColorMatrix type='saturate' values='0.5'/></filter>"
        "<filter id='image'><feImage href='#target'/></filter>"
        "</defs>"
        "<g id='target' filter='url(#saturate)'>"
        "<rect width='800' height='300' fill='white'/>"
        "<rect x='100' y='100' width='100' height='100' fill='white' filter='url(#image)'/>"
        "</g>"
        "</svg>"
        "<div>Test</div>"
        "</body>" baseURL:nil];

    // If the nested paint frees the source image of the outer paint, the outer paint draws into freed memory and the web
    // process can crash. Then the sampled color stays nil.
    EXPECT_TRUE(Util::waitFor([&] {
        return !![webView _sampledPageTopColor];
    }));
    EXPECT_FALSE(webProcessTerminated);
}

// FIXME: <https://webkit.org/b/225167> (Sampled Page Top Color: hook into painting logic instead of taking snapshots)
TEST(SampledPageTopColor, DISABLED_DisplayP3)
{
    auto webView = createWebViewWithSampledPageTopColorMaxDifference(5);
    EXPECT_NULL([webView _sampledPageTopColor]);

    [webView synchronouslyLoadHTMLStringAndWaitUntilAllImmediateChildFramesPaint:createHTMLGradientWithColorStops("right"_s, {
        "color(display-p3 0.99 0 0)"_s,
        "color(display-p3 0.98 0 0)"_s,
        "color(display-p3 0.97 0 0)"_s,
        "color(display-p3 0.96 0 0)"_s,
        "color(display-p3 0.95 0 0)"_s,
    }).createNSString().get()];

    auto components = CGColorGetComponents([webView _sampledPageTopColor].CGColor);
    EXPECT_IN_RANGE(components[0], 0.3, 0.4);
    EXPECT_IN_RANGE(components[1], 1.00, 1.01);
    EXPECT_IN_RANGE(components[2], 1.00, 1.01);
    EXPECT_EQ(components[3], 1);
}

TEST(SampledPageTopColor, MainDocumentChange)
{
    auto webView = createWebViewWithSampledPageTopColorMaxDifference(5);
    EXPECT_NULL([webView _sampledPageTopColor]);

    size_t notificationCount = 0;
    RetainPtr sampledPageTopColorObserver = adoptNS([[TestKVOWrapper alloc] initWithObservable:webView.get() keyPath:@"_sampledPageTopColor" callback:[&] {
        ++notificationCount;
    }]);

    [webView synchronouslyLoadHTMLStringAndWaitUntilAllImmediateChildFramesPaint:@"<body>Test"];
    EXPECT_EQ(WebCore::roundAndClampToSRGBALossy([webView _sampledPageTopColor].CGColor), WebCore::Color::white);
    EXPECT_EQ(notificationCount, 1UL);

    notificationCount = 0;

    [webView synchronouslyLoadHTMLStringAndWaitUntilAllImmediateChildFramesPaint:@"<body>Test"];
    EXPECT_EQ(WebCore::roundAndClampToSRGBALossy([webView _sampledPageTopColor].CGColor), WebCore::Color::white);
    // Depending on timing, a notification can be sent for when the main document changes and then
    // when the new main document renders or both can be coalesced if rendering is fast enough.
    EXPECT_TRUE(notificationCount == 0 || notificationCount == 2);

    notificationCount = 0;

    [webView synchronouslyLoadHTMLStringAndWaitUntilAllImmediateChildFramesPaint:@"<body>"];
    EXPECT_NULL([webView _sampledPageTopColor]);
    EXPECT_EQ(notificationCount, 1UL);

    notificationCount = 0;

    [webView synchronouslyLoadHTMLStringAndWaitUntilAllImmediateChildFramesPaint:@"<body>"];
    EXPECT_NULL([webView _sampledPageTopColor]);
    EXPECT_EQ(notificationCount, 0UL);

    notificationCount = 0;

    [webView synchronouslyLoadHTMLStringAndWaitUntilAllImmediateChildFramesPaint:@"<body>Test"];
    EXPECT_EQ(WebCore::roundAndClampToSRGBALossy([webView _sampledPageTopColor].CGColor), WebCore::Color::white);
    EXPECT_EQ(notificationCount, 1UL);
}

#if PLATFORM(IOS_FAMILY) && ENABLE(CONTENT_INSET_BACKGROUND_FILL)

TEST(SampledPageTopColor, TopColorExtensionWhenRubberBanding)
{
    RetainPtr webView = createWebViewWithSampledPageTopColorMaxDifference(5);
    RetainPtr refreshControl = adoptNS([[UIRefreshControl alloc] init]);
    [[webView scrollView] setRefreshControl:refreshControl];

    auto insets = UIEdgeInsetsMake(75, 0, 0, 0);
    auto insetSize = UIEdgeInsetsInsetRect([webView bounds], insets).size;
    [webView _setObscuredInsets:insets];
    RetainPtr scrollView = [webView scrollView];
    [scrollView setContentInsetAdjustmentBehavior:UIScrollViewContentInsetAdjustmentNever];
    [scrollView setContentInset:insets];
    [webView _overrideLayoutParametersWithMinimumLayoutSize:insetSize minimumUnobscuredSizeOverride:insetSize maximumUnobscuredSizeOverride:insetSize];

    [webView synchronouslyLoadTestPageNamed:@"top-fixed-element"];
    [webView waitForNextPresentationUpdate];

    {
        auto components = CGColorGetComponents([webView _sampledPageTopColor].CGColor);
        EXPECT_IN_RANGE(components[0], 0.99, 1.01);
        EXPECT_IN_RANGE(components[1], 0.38, 0.39);
        EXPECT_IN_RANGE(components[2], 0.27, 0.28);
        EXPECT_EQ(components[3], 1);
    }

    auto colorExtensionViewHeight = [webView] {
        return CGRectGetHeight([webView _colorExtensionViewForTesting:UIRectEdgeTop].bounds);
    };

    EXPECT_EQ(colorExtensionViewHeight(), 75.f);

    [scrollView setContentOffset:CGPointMake(0, -100) animated:NO];
    [webView waitForNextPresentationUpdate];

    EXPECT_EQ(colorExtensionViewHeight(), 100.f);
}

enum class NeedsRefreshControl : bool { No, Yes };

static RetainPtr<TestWKWebView> webViewForColorExtensionGrowthTests(NeedsRefreshControl needsRefreshControl)
{
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectMake(0, 0, 800, 600)]);

    auto insets = UIEdgeInsetsMake(75, 0, 0, 0);
    auto insetSize = UIEdgeInsetsInsetRect([webView bounds], insets).size;
    [webView _setObscuredInsets:insets];
    RetainPtr scrollView = [webView scrollView];

    [scrollView setContentInsetAdjustmentBehavior:UIScrollViewContentInsetAdjustmentNever];
    [scrollView setContentInset:insets];

    if (needsRefreshControl == NeedsRefreshControl::Yes) {
        RetainPtr refreshControl = adoptNS([[UIRefreshControl alloc] init]);
        [scrollView setRefreshControl:refreshControl];
    }

    [webView _overrideLayoutParametersWithMinimumLayoutSize:insetSize minimumUnobscuredSizeOverride:insetSize maximumUnobscuredSizeOverride:insetSize];
    [webView synchronouslyLoadTestPageNamed:@"top-fixed-element"];
    [webView waitForNextPresentationUpdate];

    return webView;
}

TEST(SampledPageTopColor, TopColorExtensionGrowsDuringRubberBandingWithoutSampledPageTopColor)
{
    RetainPtr webView = webViewForColorExtensionGrowthTests(NeedsRefreshControl::Yes);
    RetainPtr topColorExtension = [webView _colorExtensionViewForTesting:UIRectEdgeTop];
    EXPECT_NOT_NULL(topColorExtension.get());

    auto colorExtensionViewHeight = [topColorExtension] {
        return CGRectGetHeight([topColorExtension bounds]);
    };

    EXPECT_EQ(colorExtensionViewHeight(), 75.f);

    {
        auto components = CGColorGetComponents([topColorExtension layer].backgroundColor);
        EXPECT_IN_RANGE(components[0], 0.99, 1.01);
        EXPECT_IN_RANGE(components[1], 0.38, 0.39);
        EXPECT_IN_RANGE(components[2], 0.27, 0.28);
    }

    [[webView scrollView] setContentOffset:CGPointMake(0, -100) animated:NO];
    [webView waitForNextPresentationUpdate];

    EXPECT_EQ(colorExtensionViewHeight(), 100.f);

    {
        auto components = CGColorGetComponents([topColorExtension layer].backgroundColor);
        EXPECT_IN_RANGE(components[0], 0.99, 1.01);
        EXPECT_IN_RANGE(components[1], 0.38, 0.39);
        EXPECT_IN_RANGE(components[2], 0.27, 0.28);
    }
}

TEST(SampledPageTopColor, TopColorExtensionHeightIncreasesWithRubberBandAmount)
{
    RetainPtr webView = webViewForColorExtensionGrowthTests(NeedsRefreshControl::Yes);
    RetainPtr scrollView = [webView scrollView];

    RetainPtr topColorExtension = [webView _colorExtensionViewForTesting:UIRectEdgeTop];

    auto colorExtensionViewHeight = [topColorExtension] {
        return CGRectGetHeight([topColorExtension bounds]);
    };

    EXPECT_EQ(colorExtensionViewHeight(), 75.f);

    [scrollView setContentOffset:CGPointMake(0, -100) animated:NO];
    [webView waitForNextPresentationUpdate];
    EXPECT_EQ(colorExtensionViewHeight(), 100.f);

    [scrollView setContentOffset:CGPointMake(0, -150) animated:NO];
    [webView waitForNextPresentationUpdate];
    EXPECT_EQ(colorExtensionViewHeight(), 150.f);

    [scrollView setContentOffset:CGPointMake(0, -75) animated:NO];
    [webView waitForNextPresentationUpdate];
    EXPECT_EQ(colorExtensionViewHeight(), 75.f);
}

TEST(SampledPageTopColor, TopColorExtensionHeightDoesNotIncreaseWithoutRefreshControl)
{
    RetainPtr webView = webViewForColorExtensionGrowthTests(NeedsRefreshControl::No);
    RetainPtr scrollView = [webView scrollView];

    RetainPtr topColorExtension = [webView _colorExtensionViewForTesting:UIRectEdgeTop];

    auto colorExtensionViewHeight = [topColorExtension] {
        return CGRectGetHeight([topColorExtension bounds]);
    };

    EXPECT_EQ(colorExtensionViewHeight(), 75.f);

    [scrollView setContentOffset:CGPointMake(0, -100) animated:NO];
    [webView waitForNextPresentationUpdate];
    EXPECT_EQ(colorExtensionViewHeight(), 75.f);

    [scrollView setContentOffset:CGPointMake(0, -150) animated:NO];
    [webView waitForNextPresentationUpdate];
    EXPECT_EQ(colorExtensionViewHeight(), 75.f);

    [scrollView setContentOffset:CGPointMake(0, -75) animated:NO];
    [webView waitForNextPresentationUpdate];
    EXPECT_EQ(colorExtensionViewHeight(), 75.f);
}

TEST(SampledPageTopColor, ColorExtensionViewDeallocatesWithWebView)
{
    WeakObjCPtr<UIView> weakWebViewPtr;
    WeakObjCPtr<UIView> weakColorExtensionViewPtr;

    @autoreleasepool {
        RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectMake(0, 0, 800, 600)]);

        auto insets = UIEdgeInsetsMake(75, 0, 0, 0);
        auto insetSize = UIEdgeInsetsInsetRect([webView bounds], insets).size;
        [webView _setObscuredInsets:insets];
        RetainPtr scrollView = [webView scrollView];

        [scrollView setContentInsetAdjustmentBehavior:UIScrollViewContentInsetAdjustmentNever];
        [scrollView setContentInset:insets];

        RetainPtr refreshControl = adoptNS([[UIRefreshControl alloc] init]);
        [scrollView setRefreshControl:refreshControl];

        [webView _overrideLayoutParametersWithMinimumLayoutSize:insetSize minimumUnobscuredSizeOverride:insetSize maximumUnobscuredSizeOverride:insetSize];

        [webView synchronouslyLoadTestPageNamed:@"top-fixed-element"];
        [webView waitForNextPresentationUpdate];

        weakColorExtensionViewPtr = [webView _colorExtensionViewForTesting:UIRectEdgeTop];
        EXPECT_NOT_NULL(weakColorExtensionViewPtr.get());

        [webView synchronouslyLoadHTMLStringAndWaitUntilAllImmediateChildFramesPaint:@""];
        [webView waitForNextPresentationUpdate];

        weakWebViewPtr = webView;
        [webView removeFromTestWindow];
    }

    while (true) {
        @autoreleasepool {
            if (!weakWebViewPtr.get())
                break;

            TestWebKitAPI::Util::spinRunLoop();
        }
    }

    while (true) {
        @autoreleasepool {
            if (!weakColorExtensionViewPtr.get())
                break;

            TestWebKitAPI::Util::spinRunLoop();
        }
    }
}

#endif // PLATFORM(IOS_FAMILY) && ENABLE(CONTENT_INSET_BACKGROUND_FILL)

#if ENABLE(CONTENT_INSET_BACKGROUND_FILL)

static void checkColorComponents(CGColorRef color, double minRed, double maxRed, double minGreen, double maxGreen, double minBlue, double maxBlue)
{
    auto components = CGColorGetComponents(color);
    EXPECT_IN_RANGE(components[0], minRed, maxRed);
    EXPECT_IN_RANGE(components[1], minGreen, maxGreen);
    EXPECT_IN_RANGE(components[2], minBlue, maxBlue);
}

static void expectTomato(CGColorRef color)
{
    checkColorComponents(color, 0.99, 1.01, 0.38, 0.39, 0.27, 0.28);
}

static void expectBlue(CGColorRef color)
{
    checkColorComponents(color, -0.01, 0.01, -0.01, 0.01, 0.99, 1.01);
}

TEST(SampledPageTopColor, TopScrollStretchingDoesNotPreventTopEdgeSampling)
{
#if PLATFORM(IOS_FAMILY)
    IPadUserInterfaceSwizzler iPadUserInterface;
#endif

    RetainPtr webView = createWebViewWithSampledPageTopColorMaxDifference(5);
#if PLATFORM(MAC)
    [webView _setTopContentInset:75];
#else
    auto insets = UIEdgeInsetsMake(75, 0, 0, 0);
    auto insetSize = UIEdgeInsetsInsetRect([webView bounds], insets).size;
    [webView _setObscuredInsets:insets];

    RetainPtr scrollView = [webView scrollView];
    [scrollView setContentInsetAdjustmentBehavior:UIScrollViewContentInsetAdjustmentNever];
    [scrollView setContentInset:insets];
    [webView _overrideLayoutParametersWithMinimumLayoutSize:insetSize minimumUnobscuredSizeOverride:insetSize maximumUnobscuredSizeOverride:insetSize];
#endif

    // Part one: check the initial sample.
    [webView synchronouslyLoadTestPageNamed:@"top-fixed-element"];
    [webView waitForNextPresentationUpdate];

    expectTomato([webView _sampledTopFixedPositionContentColor].CGColor);

    // Part two: scroll above the top of the page and change the header color. Verify the sample updates to match.
#if PLATFORM(MAC)
    {
        __block bool done = false;
        [webView _startMonitoringWheelEventsForTestingWithCompletionHandler:^{
            done = true;
        }];
        TestWebKitAPI::Util::run(&done);
    }
    [webView waitForNextPresentationUpdate];

    [webView wheelEventAtPoint:NSMakePoint(400, 300) wheelDelta:CGSizeMake(0, 1) phase:kCGScrollPhaseBegan momentumPhase:kCGMomentumScrollPhaseNone];
    [webView wheelEventAtPoint:NSMakePoint(400, 300) wheelDelta:CGSizeMake(0, 100) phase:kCGScrollPhaseChanged momentumPhase:kCGMomentumScrollPhaseNone];
    [webView wheelEventAtPoint:NSMakePoint(400, 300) wheelDelta:CGSizeMake(0, 0) phase:kCGScrollPhaseEnded momentumPhase:kCGMomentumScrollPhaseNone];

    {
        __block bool done = false;
        [webView _waitForWheelEventsToCompleteForTestingWithCompletionHandler:^{
            done = true;
        }];
        TestWebKitAPI::Util::run(&done);
    }
    [webView waitForNextPresentationUpdate];
#else
    auto contentInsetTop = [scrollView contentInset].top;

    [scrollView setContentOffset:CGPointMake(0, -150)];
    [webView waitForNextVisibleContentRectUpdate];
    [scrollView setContentOffset:CGPointMake(0, -contentInsetTop)];
    [webView waitForNextVisibleContentRectUpdate];
    [webView waitForNextPresentationUpdate];
#endif

    {
        bool done = false;
        RetainPtr topColorObserver = adoptNS([[TestKVOWrapper alloc] initWithObservable:webView.get() keyPath:@"_sampledTopFixedPositionContentColor" callback:[&] {
            done = true;
        }]);

        [webView objectByEvaluatingJavaScript:@"document.querySelector('header').style.backgroundColor = 'blue'"];
        TestWebKitAPI::Util::run(&done);
    }

    EXPECT_TRUE([webView _fixedContainerEdges] & _WKRectEdgeTop);
    expectBlue([webView _sampledTopFixedPositionContentColor].CGColor);

    // Part three: scroll below the top of the page and change the header color. Verify that the sample does NOT update.
#if PLATFORM(MAC)
    [webView wheelEventAtPoint:NSMakePoint(400, 300) wheelDelta:CGSizeMake(0, -1) phase:kCGScrollPhaseBegan momentumPhase:kCGMomentumScrollPhaseNone];
    [webView wheelEventAtPoint:NSMakePoint(400, 300) wheelDelta:CGSizeMake(0, -30) phase:kCGScrollPhaseChanged momentumPhase:kCGMomentumScrollPhaseNone];
    [webView wheelEventAtPoint:NSMakePoint(400, 300) wheelDelta:CGSizeMake(0, 0) phase:kCGScrollPhaseEnded momentumPhase:kCGMomentumScrollPhaseNone];

    {
        __block bool done = false;
        [webView _waitForWheelEventsToCompleteForTestingWithCompletionHandler:^{
            done = true;
        }];
        TestWebKitAPI::Util::run(&done);
    }
    [webView waitForNextPresentationUpdate];
#else
    [scrollView setContentOffset:CGPointMake(0, -contentInsetTop + 30)];
    [webView waitForNextVisibleContentRectUpdate];
    [webView waitForNextPresentationUpdate];
#endif

    {
        bool colorUpdated = false;
        RetainPtr colorObserver = adoptNS([[TestKVOWrapper alloc] initWithObservable:webView.get() keyPath:@"_sampledTopFixedPositionContentColor" callback:[&] {
            colorUpdated = true;
        }]);

        [webView objectByEvaluatingJavaScript:@"document.querySelector('header').style.backgroundColor = 'green'"];
        [webView waitForNextPresentationUpdate];
        [webView waitForNextPresentationUpdate];

        EXPECT_FALSE(colorUpdated);
        expectBlue([webView _sampledTopFixedPositionContentColor].CGColor);
    }
}

#endif

#if ENABLE(CONTENT_INSET_BACKGROUND_FILL) && (PLATFORM(MAC) || PLATFORM(IOS) || PLATFORM(MACCATALYST) || PLATFORM(VISION))

TEST(SampledPageTopColor, ForcedUserGestureFromJSInjectionDoesNotPreventTopEdgeSampling)
{
#if PLATFORM(IOS_FAMILY)
    IPadUserInterfaceSwizzler iPadUserInterface;
#endif
    RetainPtr webView = createWebViewWithSampledPageTopColorMaxDifference(5);

#if PLATFORM(IOS_FAMILY)
    auto insets = UIEdgeInsetsMake(75, 0, 0, 0);
    auto insetSize = UIEdgeInsetsInsetRect([webView bounds], insets).size;
    [webView _setObscuredInsets:insets];
    RetainPtr scrollView = [webView scrollView];
    [scrollView setContentInsetAdjustmentBehavior:UIScrollViewContentInsetAdjustmentNever];
    [scrollView setContentInset:insets];
    [webView _overrideLayoutParametersWithMinimumLayoutSize:insetSize minimumUnobscuredSizeOverride:insetSize maximumUnobscuredSizeOverride:insetSize];
#else
    [webView _setTopContentInset:75];
#endif

    [webView synchronouslyLoadTestPageNamed:@"top-fixed-element"];
    [webView waitForNextPresentationUpdate];

    expectTomato([webView _sampledTopFixedPositionContentColor].CGColor);

    [webView objectByEvaluatingJavaScriptWithUserGesture:@"'injected'"];

    bool done = false;
    RetainPtr topColorObserver = adoptNS([[TestKVOWrapper alloc] initWithObservable:webView.get() keyPath:@"_sampledTopFixedPositionContentColor" callback:[&] {
        done = true;
    }]);

    [webView objectByEvaluatingJavaScript:@"document.querySelector('header').style.backgroundColor = 'blue'"];
    TestWebKitAPI::Util::run(&done);
    EXPECT_TRUE([webView _fixedContainerEdges] & _WKRectEdgeTop);

    expectBlue([webView _sampledTopFixedPositionContentColor].CGColor);

    // Now make sure actual user interaction *does* prevent top edge sampling still.
    [webView objectByEvaluatingJavaScript:@"var btn = document.createElement('button'); btn.id = 'changeColor'; btn.textContent = 'Change'; btn.style.cssText = 'position: absolute; top: 200px; left: 50px'; btn.onclick = function() { document.querySelector('header').style.backgroundColor = 'yellow'; }; document.body.appendChild(btn); void(0)"];
    [webView waitForNextPresentationUpdate];

    id buttonRect = [webView objectByEvaluatingJavaScript:@"var r = document.getElementById('changeColor').getBoundingClientRect(); ({left: r.left, top: r.top, width: r.width, height: r.height})"];
    CGFloat buttonX = [buttonRect[@"left"] floatValue] + [buttonRect[@"width"] floatValue] / 2;
    CGFloat buttonY = [buttonRect[@"top"] floatValue] + [buttonRect[@"height"] floatValue] / 2;
#if PLATFORM(IOS_FAMILY)
    {
        TestWebKitAPI::MouseEventTestHarness testHarness { webView.get() };
        testHarness.mouseMove(buttonX, buttonY);
        testHarness.mouseDown();
        testHarness.mouseUp();
    }
#else
    [webView sendClickAtPoint:NSMakePoint(buttonX, [webView frame].size.height - buttonY)];
#endif
    [webView waitForNextPresentationUpdate];

    expectBlue([webView _sampledTopFixedPositionContentColor].CGColor);
}

#endif

}
