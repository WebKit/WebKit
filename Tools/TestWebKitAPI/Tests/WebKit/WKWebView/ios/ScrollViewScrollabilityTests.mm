/*
 * Copyright (C) 2018 Apple Inc. All rights reserved.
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

#if PLATFORM(IOS_FAMILY)

#import "Helpers/PlatformUtilities.h"
#import "TestInputDelegate.h"
#import "Helpers/cocoa/TestNavigationDelegate.h"
#import "Helpers/cocoa/TestWKWebView.h"
#import <UIKit/UIKit.h>
#import <WebKit/WKWebViewPrivate.h>

namespace TestWebKitAPI {

static NSString *scrollableDocumentMarkup = @"<meta name='viewport' content='width=device-width, initial-scale=1'><body style='width: 100%; height: 5000px;'>";
static NSString *nonScrollableDocumentMarkup = @"<meta name='viewport' content='width=device-width, initial-scale=1'><body style='width: 100%; height: 5000px; overflow: hidden'>";
static NSString *nonScrollableWithInputDocumentMarkup = @"<meta name='viewport' content='width=device-width, initial-scale=1'><body style='width: 100%; height: 5000px; overflow: hidden'><input autofocus>";

static const CGFloat viewHeight = 500;

static RetainPtr<TestWKWebView> webViewWithAutofocusedInput(const RetainPtr<TestInputDelegate>& inputDelegate)
{
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectMake(0, 0, 320, viewHeight)]);

    bool doneWaiting = false;
    [inputDelegate setFocusStartsInputSessionPolicyHandler:[&] (WKWebView *, id <_WKFocusedElementInfo>) -> _WKFocusStartsInputSessionPolicy {
        doneWaiting = true;
        return _WKFocusStartsInputSessionPolicyAllow;
    }];
    [webView _setInputDelegate:inputDelegate.get()];
    [webView focusInWindow];
    [webView waitForNextPresentationUpdate];
    [webView synchronouslyLoadHTMLString:nonScrollableWithInputDocumentMarkup];

    TestWebKitAPI::Util::run(&doneWaiting);
    doneWaiting = false;
    return webView;
}

TEST(ScrollViewScrollabilityTests, ScrollableWithOverflowVisible)
{
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectMake(0, 0, 320, viewHeight)]);
    [webView synchronouslyLoadHTMLString:scrollableDocumentMarkup];
    EXPECT_EQ([[webView scrollView] isScrollEnabled], YES);
}

TEST(ScrollViewScrollabilityTests, NonScrollableWithOverflowHidden)
{
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectMake(0, 0, 320, viewHeight)]);
    [webView synchronouslyLoadHTMLString:nonScrollableDocumentMarkup];
    EXPECT_EQ([[webView scrollView] isScrollEnabled], NO);
}

TEST(ScrollViewScrollabilityTests, ScrollableWithOverflowHiddenWhenZoomed)
{
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectMake(0, 0, 320, viewHeight)]);
    [webView synchronouslyLoadHTMLString:nonScrollableDocumentMarkup];
    [[webView scrollView] setZoomScale:1.5 animated:NO];
    [webView waitForNextPresentationUpdate];
    EXPECT_EQ([[webView scrollView] isScrollEnabled], YES);
}

TEST(ScrollViewScrollabilityTests, ScrollableWithOverflowHiddenWhenZoomedBeforeWebProcessCommit)
{
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectMake(0, 0, 320, viewHeight)]);
    [webView synchronouslyLoadHTMLString:nonScrollableDocumentMarkup];
    [[webView scrollView] setZoomScale:1.5 animated:NO];
    bool done = false;
    [webView _doAfterNextPresentationUpdate:[&] {
        done = true;
    }];
    sleep(0.5_s);
    Util::run(&done);

    EXPECT_EQ([[webView scrollView] zoomScale], 1.5);
    EXPECT_TRUE([[webView scrollView] isScrollEnabled]);

    [webView waitForNextPresentationUpdate];
    EXPECT_EQ([[webView scrollView] zoomScale], 1.5);
    EXPECT_TRUE([[webView scrollView] isScrollEnabled]);
}

TEST(ScrollViewScrollabilityTests, ScrollableWithOverflowHiddenAndInputView)
{
    RetainPtr inputView = adoptNS([[UIView alloc] init]);
    RetainPtr inputAccessoryView = adoptNS([[UIView alloc] init]);
    RetainPtr inputDelegate = adoptNS([TestInputDelegate new]);
    [inputDelegate setWillStartInputSessionHandler:[inputView, inputAccessoryView] (WKWebView *, id<_WKFormInputSession> session) {
        session.customInputView = inputView.get();
        session.customInputAccessoryView = inputAccessoryView.get();
    }];

    auto webView = webViewWithAutofocusedInput(inputDelegate);
    [webView waitForNextPresentationUpdate];
    
    BOOL isPhone = [[UIDevice currentDevice] userInterfaceIdiom] == UIUserInterfaceIdiomPhone;
    if (isPhone)
        EXPECT_EQ([[webView scrollView] isScrollEnabled], YES);
}

TEST(ScrollViewScrollabilityTests, ScrollableWithOverflowHiddenAndVisibleUI)
{
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectMake(0, 0, 320, viewHeight)]);

    // Simulate portrait phone with:
    // Top bar size: 50
    // Shrunk top bar size: 40
    // Bottom bar size: 44
    UIEdgeInsets obscuredInsets;
    obscuredInsets.top = 50;
    obscuredInsets.left = 0;
    obscuredInsets.bottom = 44;
    obscuredInsets.right = 0;

    [webView _setObscuredInsets:obscuredInsets];
    auto unobscuredLayoutSize = CGSizeMake(320, 406);
    [webView _overrideLayoutParametersWithMinimumLayoutSize:unobscuredLayoutSize minimumUnobscuredSizeOverride:unobscuredLayoutSize maximumUnobscuredSizeOverride:CGSizeMake(320, 490)];

    [webView synchronouslyLoadHTMLString:nonScrollableDocumentMarkup];
    [webView waitForNextPresentationUpdate];
    EXPECT_EQ([[webView scrollView] isScrollEnabled], NO);
}

TEST(ScrollViewScrollabilityTests, ScrollableWithOverflowHiddenAndShrunkUI)
{
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectMake(0, 0, viewHeight, 375)]);

    // Simulate MobileSafari on landscape iPhone 8 with hidden bars.
    UIEdgeInsets obscuredInsets;
    obscuredInsets.top = 0;
    obscuredInsets.left = 0;
    obscuredInsets.bottom = 0;
    obscuredInsets.right = 0;

    [webView _setObscuredInsets:obscuredInsets];
    auto unobscuredLayoutSize = CGSizeMake(viewHeight, 325);
    [webView _overrideLayoutParametersWithMinimumLayoutSize:unobscuredLayoutSize minimumUnobscuredSizeOverride:unobscuredLayoutSize maximumUnobscuredSizeOverride:CGSizeMake(viewHeight, 375)];

    [webView synchronouslyLoadHTMLString:nonScrollableDocumentMarkup];
    [webView waitForNextPresentationUpdate];
    EXPECT_EQ([[webView scrollView] isScrollEnabled], YES);
}

TEST(ScrollViewScrollabilityTests, ScrollableAfterNavigateToPDF)
{
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectMake(0, 0, viewHeight, 414)]);

    [webView synchronouslyLoadHTMLString:nonScrollableDocumentMarkup];
    [webView waitForNextPresentationUpdate];
    EXPECT_EQ([[webView scrollView] isScrollEnabled], NO);

    NSURLRequest *request = [NSURLRequest requestWithURL:[NSBundle.test_resourcesBundle URLForResource:@"test" withExtension:@"pdf"]];
    [webView loadRequest:request];

    [webView _test_waitForDidFinishNavigation];

    EXPECT_EQ([[webView scrollView] isScrollEnabled], YES);
}

TEST(ScrollViewScrollabilityTests, TouchActionPanAPI)
{
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectMake(0, 0, viewHeight, 414)]);

    [webView synchronouslyLoadHTMLString:@"<meta name='viewport' content='initial-scale=1'><body style='margin: 0'><div style='width: 100px; height: 100px; display: inline-block;'></div><div style='width: 100px; height: 100px; display: inline-block; touch-action: none;'></div></body>"];
    [webView waitForNextPresentationUpdate];
    EXPECT_EQ([webView _allowsTouchPanningAtPoint:CGPointMake(10, 10)], YES);
    EXPECT_EQ([webView _allowsTouchPanningAtPoint:CGPointMake(110, 10)], NO);
}

} // namespace TestWebKitAPI

#endif // PLATFORM(IOS_FAMILY)
