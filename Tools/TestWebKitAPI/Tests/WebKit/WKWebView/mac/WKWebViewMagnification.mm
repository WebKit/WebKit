/*
 * Copyright (C) 2026 Apple Inc. All rights reserved.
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

#import "Helpers/Test.h"
#import "Helpers/Utilities.h"
#import "Helpers/cocoa/TestNSBundleExtras.h"
#import "Helpers/cocoa/TestWKWebView.h"
#import <WebKit/WKWebViewPrivate.h>
#import <WebKit/WKWebViewPrivateForTesting.h>
#import <wtf/RetainPtr.h>

namespace TestWebKitAPI {

static void magnify(TestWKWebView *webView, NSEventPhase phase, CGFloat delta)
{
    [webView magnifyAtPoint:NSMakePoint(NSMidX(webView.frame), NSMidY(webView.frame)) phase:phase magnification:delta];
}

static double magnifyPastMaximum(TestWKWebView *webView)
{
    double maximum = [webView _maxMagnification];

    magnify(webView, NSEventPhaseBegan, 0);

    for (auto i = 0; i < 60 && [webView magnification] <= maximum; ++i)
        magnify(webView, NSEventPhaseChanged, 0.2);

    return [webView magnification];
}

static double lowestMagnificationReportedAfterGesture(TestWKWebView *webView)
{
    double lowest = [webView magnification];

    // Some presentation updates to outlast the transient zoom snap-back.
    for (unsigned i = 0; i < 30; ++i) {
        [webView waitForNextPresentationUpdate];
        double reported = [webView magnification];
        if (reported < lowest)
            lowest = reported;
    }

    return lowest;
}

static RetainPtr<TestWKWebView> webViewWithMagnificationAllowed()
{
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 600, 400)]);
    [webView setAllowsMagnification:YES];
    return webView;
}

static void runAccurateAtGestureEndTest(TestWKWebView *webView)
{
    double maximum = [webView _maxMagnification];
    EXPECT_GT(magnifyPastMaximum(webView), maximum);

    // We intentionally want to end magnification _past_ the maximum, since
    // that forces the commit to animate.
    magnify(webView, NSEventPhaseEnded, 0);

    EXPECT_NEAR(maximum, lowestMagnificationReportedAfterGesture(webView), 0.01);
    EXPECT_NEAR(maximum, [webView _pageScale], 0.01);
}

TEST(WKWebViewMagnification, AccurateAtGestureEnd)
{
    RetainPtr webView = webViewWithMagnificationAllowed();
    [webView synchronouslyLoadHTMLString:@"<body style='margin:0;height:3000px'>magnification</body>"];
    [webView waitForNextPresentationUpdate];
    runAccurateAtGestureEndTest(webView);
}

TEST(WKWebViewMagnification, AccurateAtGestureEndPDF)
{
    RetainPtr webView = webViewWithMagnificationAllowed();
    RetainPtr request = adoptNS([[NSURLRequest alloc] initWithURL:[NSBundle.test_resourcesBundle URLForResource:@"multiple-pages" withExtension:@"pdf"]]);
    [webView synchronouslyLoadRequest:request];
    [webView waitForNextPresentationUpdate];
    runAccurateAtGestureEndTest(webView);
}

static double magnificationAfterPinch(TestWKWebView *webView)
{
    magnify(webView, NSEventPhaseBegan, 0);
    for (unsigned i = 0; i < 5; ++i)
        magnify(webView, NSEventPhaseChanged, 0.05);
    magnify(webView, NSEventPhaseEnded, 0);
    return lowestMagnificationReportedAfterGesture(webView);
}

TEST(WKWebViewMagnification, ConsecutivePinchesOverPDFInSubframe)
{
    RetainPtr webView = webViewWithMagnificationAllowed();
    [webView synchronouslyLoadHTMLString:@"<body style='margin:0'><iframe src='multiple-pages.pdf' style='border:0;width:600px;height:400px'></iframe></body>"];
    [webView waitForNextPresentationUpdate];

    double initialMagnification = [webView magnification];
    double magnificationAfterFirstPinch = magnificationAfterPinch(webView);
    EXPECT_GT(magnificationAfterFirstPinch, initialMagnification);

    double magnificationAfterSecondPinch = magnificationAfterPinch(webView);
    EXPECT_GT(magnificationAfterSecondPinch, magnificationAfterFirstPinch);
}

static void waitForMagnificationToSettle(TestWKWebView *webView)
{
    double lastMagnification = 0;
    double lastPageScale = 0;
    NSSize lastIntrinsicSize = NSZeroSize;
    unsigned stableUpdates = 0;
    for (unsigned i = 0; i < 180 && stableUpdates < 30; ++i) {
        [webView waitForNextPresentationUpdate];
        double magnification = [webView magnification];
        double pageScale = [webView _pageScale];
        NSSize intrinsicSize = [webView intrinsicContentSize];
        bool unchanged = magnification == lastMagnification && pageScale == lastPageScale && NSEqualSizes(intrinsicSize, lastIntrinsicSize);
        stableUpdates = unchanged ? stableUpdates + 1 : 0;
        lastMagnification = magnification;
        lastPageScale = pageScale;
        lastIntrinsicSize = intrinsicSize;
    }
}

static double pinchAndSettle(TestWKWebView *webView, CGFloat delta, unsigned steps)
{
    magnify(webView, NSEventPhaseBegan, 0);
    for (unsigned i = 0; i < steps; ++i)
        magnify(webView, NSEventPhaseChanged, delta);
    magnify(webView, NSEventPhaseEnded, 0);
    waitForMagnificationToSettle(webView);
    return [webView magnification];
}

static double pinchToZoomAndSettle(TestWKWebView *webView)
{
    return pinchAndSettle(webView, 0.1, 10);
}

static RetainPtr<TestWKWebView> contentSizedWebViewWithMagnificationAllowed()
{
    RetainPtr webView = webViewWithMagnificationAllowed();
    [webView _setMinimumLayoutWidth:600];
    [webView synchronouslyLoadHTMLString:@"<!DOCTYPE html><body style='margin:0'><div style='width:600px;height:1000px'></div></body>"];
    [webView waitForNextPresentationUpdate];
    [webView waitForNextPresentationUpdate];
    return webView;
}

TEST(WKWebViewMagnification, ContentSizedViewGrowsWithMagnification)
{
    RetainPtr webView = contentSizedWebViewWithMagnificationAllowed();
    auto unscaledSize = [webView intrinsicContentSize];
    EXPECT_NEAR(unscaledSize.height, 1000, 1);

    double scale = pinchToZoomAndSettle(webView);
    EXPECT_GT(scale, 1.5);

    auto scaledSize = [webView intrinsicContentSize];
    EXPECT_NEAR(scaledSize.width, unscaledSize.width * scale, 2);
    EXPECT_NEAR(scaledSize.height, unscaledSize.height * scale, 2);
}

TEST(WKWebViewMagnification, ContentSizedViewExpandingToViewHeightKeepsItsSizeWhenMagnified)
{
    RetainPtr webView = contentSizedWebViewWithMagnificationAllowed();
    [webView _setShouldExpandContentToViewHeightForAutoLayout:YES];
    [webView setFrame:NSMakeRect(0, 0, 600, [webView intrinsicContentSize].height)];
    [webView waitForNextPresentationUpdate];

    double scale = pinchToZoomAndSettle(webView);
    EXPECT_GT(scale, 1.5);

    // The view's height is the minimum the content expands to, so it mustn't grow on each resize.
    for (unsigned round = 0; round < 5; ++round) {
        [webView setFrame:NSMakeRect(0, 0, [webView intrinsicContentSize].width, [webView intrinsicContentSize].height)];
        for (unsigned i = 0; i < 3; ++i)
            [webView waitForNextPresentationUpdate];
    }
    EXPECT_NEAR([webView intrinsicContentSize].height, 1000 * scale, 2);
}

TEST(WKWebViewMagnification, ContentSizedViewZoomedBackOutReturnsToItsUnscaledSizeAndLayout)
{
    RetainPtr webView = contentSizedWebViewWithMagnificationAllowed();
    EXPECT_GT(pinchToZoomAndSettle(webView), 1.5);

    EXPECT_EQ(pinchAndSettle(webView.get(), -0.1, 30), 1);
    EXPECT_NEAR([webView intrinsicContentSize].width, 600, 1);
    EXPECT_NEAR([webView intrinsicContentSize].height, 1000, 1);

    [webView _setMinimumLayoutWidth:700];
    waitForMagnificationToSettle(webView);
    EXPECT_EQ([[webView objectByEvaluatingJavaScript:@"document.documentElement.clientWidth"] intValue], 700);
}

TEST(WKWebViewMagnification, ContentSizedViewDoesNotReflowWhenMagnified)
{
    RetainPtr webView = contentSizedWebViewWithMagnificationAllowed();
    EXPECT_EQ([[webView objectByEvaluatingJavaScript:@"document.documentElement.clientWidth"] intValue], 600);

    EXPECT_GT(pinchToZoomAndSettle(webView), 1.5);
    EXPECT_EQ([[webView objectByEvaluatingJavaScript:@"document.documentElement.clientWidth"] intValue], 600);
}

static void runContentSizedViewWithPageZoomTest(double pageZoom)
{
    RetainPtr webView = webViewWithMagnificationAllowed();
    [webView _setMinimumLayoutWidth:600];
    [webView synchronouslyLoadHTMLString:
        @"<!DOCTYPE html><body style='margin:0'>"
        @"<div id='spacer' style='height:1000px'></div>"
        @"<div id='vh' style='height:100vh'></div>"
        @"</body>"];
    [webView _setPageZoomFactor:pageZoom];
    waitForMagnificationToSettle(webView);
    int clientWidthBefore = [[webView objectByEvaluatingJavaScript:@"document.documentElement.clientWidth"] intValue];
    double vhBefore = [[webView objectByEvaluatingJavaScript:@"document.getElementById('vh').getBoundingClientRect().height"] doubleValue];
    RetainPtr mediaQuery = [NSString stringWithFormat:@"matchMedia('(min-width: %dpx) and (max-width: %dpx)').matches", clientWidthBefore, clientWidthBefore];
    EXPECT_NEAR(clientWidthBefore, 600 / pageZoom, 1);
    EXPECT_TRUE([[webView objectByEvaluatingJavaScript:mediaQuery.get()] boolValue]);

    double scale = pinchToZoomAndSettle(webView);
    EXPECT_GT(scale, 1.5);

    int clientWidthAfter = [[webView objectByEvaluatingJavaScript:@"document.documentElement.clientWidth"] intValue];
    double vhAfter = [[webView objectByEvaluatingJavaScript:@"document.getElementById('vh').getBoundingClientRect().height"] doubleValue];
    EXPECT_EQ(clientWidthAfter, clientWidthBefore);
    EXPECT_NEAR(vhAfter, vhBefore, 1);
    EXPECT_TRUE([[webView objectByEvaluatingJavaScript:mediaQuery.get()] boolValue]);
    auto intrinsicSize = [webView intrinsicContentSize];
    EXPECT_NEAR(intrinsicSize.width, 600 * scale, 2);
    [webView setFrame:NSMakeRect(0, 0, intrinsicSize.width, intrinsicSize.height)];
    waitForMagnificationToSettle(webView);
    [webView objectByEvaluatingJavaScript:@"window.scrollTo(100000, 0)"];
    waitForMagnificationToSettle(webView);
    EXPECT_EQ([[webView objectByEvaluatingJavaScript:@"window.scrollX"] intValue], 0);
}

TEST(WKWebViewMagnification, ContentSizedViewWithPageZoomDoesNotReflowWhenMagnified)
{
    runContentSizedViewWithPageZoomTest(1.25);
}

TEST(WKWebViewMagnification, ContentSizedViewWithUnevenPageZoomDoesNotReflowWhenMagnified)
{
    runContentSizedViewWithPageZoomTest(1.15);
    runContentSizedViewWithPageZoomTest(1.75);
}

TEST(WKWebViewMagnification, EmptyContentSizedViewWithPageZoomDoesNotReflowWhenMagnified)
{
    RetainPtr webView = webViewWithMagnificationAllowed();
    [webView _setMinimumLayoutWidth:600];
    [webView synchronouslyLoadHTMLString:@"<!DOCTYPE html><body style='margin:0'></body>"];
    [webView _setPageZoomFactor:1.25];
    waitForMagnificationToSettle(webView);
    int clientWidthBefore = [[webView objectByEvaluatingJavaScript:@"document.documentElement.clientWidth"] intValue];
    EXPECT_EQ(clientWidthBefore, 480);
    EXPECT_GT(pinchToZoomAndSettle(webView), 1.5);
    EXPECT_EQ([[webView objectByEvaluatingJavaScript:@"document.documentElement.clientWidth"] intValue], clientWidthBefore);
}

TEST(WKWebViewMagnification, MagnifiedContentSizedViewResizedToItsContentDoesNotScrollInside)
{
    RetainPtr webView = contentSizedWebViewWithMagnificationAllowed();
    EXPECT_GT(pinchToZoomAndSettle(webView), 1.5);

    auto intrinsicSize = [webView intrinsicContentSize];
    [webView setFrame:NSMakeRect(0, 0, intrinsicSize.width, intrinsicSize.height)];
    waitForMagnificationToSettle(webView);
    [webView objectByEvaluatingJavaScript:@"window.scrollTo(100000, 100000)"];
    waitForMagnificationToSettle(webView);
    EXPECT_EQ([[webView objectByEvaluatingJavaScript:@"window.scrollX"] intValue], 0);
    EXPECT_EQ([[webView objectByEvaluatingJavaScript:@"window.scrollY"] intValue], 0);
}

TEST(WKWebViewMagnification, ContentSizedViewKeepsItsSizeWhenLaidOutDuringMagnification)
{
    RetainPtr webView = contentSizedWebViewWithMagnificationAllowed();

    magnify(webView, NSEventPhaseBegan, 0);
    for (unsigned i = 0; i < 10; ++i)
        magnify(webView, NSEventPhaseChanged, 0.1);
    for (unsigned i = 0; i < 5; ++i)
        [webView waitForNextPresentationUpdate];
    [webView objectByEvaluatingJavaScript:@"document.querySelector('div').style.height = '1100px'"];
    for (unsigned i = 0; i < 5; ++i)
        [webView waitForNextPresentationUpdate];
    EXPECT_NEAR([webView intrinsicContentSize].width, 600, 1);
    EXPECT_NEAR([webView intrinsicContentSize].height, 1100, 1);

    magnify(webView, NSEventPhaseEnded, 0);
    waitForMagnificationToSettle(webView.get());
    EXPECT_NEAR([webView intrinsicContentSize].height, 1100 * [webView magnification], 2);
}

static NSPoint mainFrameScrollPositionInScrollingTree(TestWKWebView *webView)
{
    RetainPtr tree = [webView _scrollingTreeAsText];
    NSRange range = [tree rangeOfString:@"(scroll position ("];
    if (range.location == NSNotFound)
        return NSZeroPoint; // A zero position isn't dumped.

    RetainPtr scanner = [NSScanner scannerWithString:[tree substringFromIndex:NSMaxRange(range)]];
    double x = 0;
    double y = 0;
    [scanner scanDouble:&x];
    [scanner scanString:@"," intoString:nil];
    [scanner scanDouble:&y];
    return NSMakePoint(x, y);
}

TEST(WKWebViewMagnification, ResizingMagnifiedViewClampsScrollPositionRightAway)
{
    RetainPtr webView = webViewWithMagnificationAllowed();
    [webView synchronouslyLoadHTMLString:@"<body style='margin:0;width:2000px;height:2000px'></body>"];
    [webView waitForNextPresentationUpdate];

    double scale = pinchToZoomAndSettle(webView.get());
    EXPECT_GT(scale, 1.5);

    auto beforeScrolling = mainFrameScrollPositionInScrollingTree(webView);
    [webView objectByEvaluatingJavaScript:@"window.scrollTo(100000, 100000)"];
    EXPECT_TRUE(Util::waitFor([&] {
        return !NSEqualPoints(mainFrameScrollPositionInScrollingTree(webView), beforeScrolling);
    }));
    auto before = mainFrameScrollPositionInScrollingTree(webView);

    [webView setFrame:NSMakeRect(0, 0, 1000, 800)];
    auto rightAfterResize = mainFrameScrollPositionInScrollingTree(webView);
    [webView waitForNextPresentationUpdate];
    auto settled = mainFrameScrollPositionInScrollingTree(webView);

    EXPECT_LT(settled.x, before.x - 50);
    EXPECT_LT(settled.y, before.y - 50);
    EXPECT_NEAR(rightAfterResize.x, settled.x, 1);
    EXPECT_NEAR(rightAfterResize.y, settled.y, 1);
}

} // namespace TestWebKitAPI
