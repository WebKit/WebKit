/*
 * Copyright (C) 2026 Igalia S.L. All rights reserved.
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
#import "Helpers/cocoa/TestWKWebView.h"
#import <WebKit/WKWebViewPrivate.h>
#import <WebKit/WKWebViewPrivateForTestingIOS.h>
#import <wtf/RetainPtr.h>

constexpr CGFloat viewWidth = 320;
constexpr CGFloat viewHeight = 500;
constexpr CGFloat bottomSafeAreaInset = 34;

static NSString *const testMarkup = @"<meta name='viewport' content='width=device-width, initial-scale=1, viewport-fit=cover'>"
    "<div id='target' style='padding-bottom: env(safe-area-inset-bottom)'></div>";

static RetainPtr<TestWKWebView> createWebView(UIEdgeInsets safeAreaInsets = UIEdgeInsetsMake(0, 0, bottomSafeAreaInset, 0))
{
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectMake(0, 0, viewWidth, viewHeight)]);
    [webView setOverrideSafeAreaInset:safeAreaInsets];
    [webView synchronouslyLoadHTMLString:testMarkup];
    return webView;
}

static double bottomSafeAreaInsetInPage(TestWKWebView *webView)
{
    [webView waitForNextPresentationUpdate];
    return [[webView objectByEvaluatingJavaScript:@"parseFloat(getComputedStyle(document.getElementById('target')).paddingBottom)"] doubleValue];
}

static void simulateKeyboardWithFrameInWebView(TestWKWebView *webView, CGRect frameInWebView)
{
    CGRect frameInScreen = [webView convertRect:frameInWebView toCoordinateSpace:[webView window].screen.coordinateSpace];

    [NSNotificationCenter.defaultCenter postNotificationName:UIKeyboardDidChangeFrameNotification object:nil userInfo:@{
        UIKeyboardFrameEndUserInfoKey: [NSValue valueWithCGRect:frameInScreen],
        UIKeyboardIsLocalUserInfoKey: @YES,
    }];

    EXPECT_FALSE(CGRectIsEmpty([webView _inputViewBoundsInWindow]));
}

static void simulateKeyboardOfHeight(TestWKWebView *webView, CGFloat height)
{
    simulateKeyboardWithFrameInWebView(webView, CGRectMake(0, viewHeight - height, viewWidth, height));
}

TEST(SafeAreaInsetsWithKeyboard, KeyboardCoversBottomSafeArea)
{
    RetainPtr webView = createWebView();
    EXPECT_EQ(bottomSafeAreaInset, bottomSafeAreaInsetInPage(webView.get()));

    simulateKeyboardOfHeight(webView.get(), 300);
    EXPECT_EQ(0, bottomSafeAreaInsetInPage(webView.get()));
}

// The keyboard frame is clipped to the screen, so it may stop a fraction of a point short of the web view's bottom edge.
TEST(SafeAreaInsetsWithKeyboard, KeyboardEndingFractionallyAboveBottomEdge)
{
    RetainPtr webView = createWebView();
    EXPECT_EQ(bottomSafeAreaInset, bottomSafeAreaInsetInPage(webView.get()));

    simulateKeyboardWithFrameInWebView(webView.get(), CGRectMake(0, viewHeight - 300, viewWidth, 299.5));
    EXPECT_EQ(0, bottomSafeAreaInsetInPage(webView.get()));
}

// A bottom obscured inset and the keyboard cover the same strip at the bottom of the view, so only the
// part of the keyboard that extends above the obscured inset should reduce the unobscured safe area.
TEST(SafeAreaInsetsWithKeyboard, KeyboardShorterThanBottomObscuredInset)
{
    constexpr CGFloat bottomObscuredInset = 20;
    constexpr CGFloat inputViewHeight = 10;

    RetainPtr webView = createWebView();
    [webView _setObscuredInsets:UIEdgeInsetsMake(0, 0, bottomObscuredInset, 0)];
    EXPECT_EQ(bottomSafeAreaInset - bottomObscuredInset, bottomSafeAreaInsetInPage(webView.get()));

    simulateKeyboardOfHeight(webView.get(), inputViewHeight);
    EXPECT_EQ(bottomSafeAreaInset - bottomObscuredInset, bottomSafeAreaInsetInPage(webView.get()));
}

// Same as above, but with unobscured safe area insets set explicitly by the client, as Safari does.
TEST(SafeAreaInsetsWithKeyboard, KeyboardShorterThanBottomObscuredInsetWithExplicitUnobscuredSafeAreaInsets)
{
    constexpr CGFloat bottomObscuredInset = 20;
    constexpr CGFloat unobscuredBottomSafeAreaInset = bottomSafeAreaInset - bottomObscuredInset;
    constexpr CGFloat inputViewHeight = 10;

    RetainPtr webView = createWebView(UIEdgeInsetsZero);
    [webView _setObscuredInsets:UIEdgeInsetsMake(0, 0, bottomObscuredInset, 0)];
    [webView _setUnobscuredSafeAreaInsets:UIEdgeInsetsMake(0, 0, unobscuredBottomSafeAreaInset, 0)];
    EXPECT_EQ(unobscuredBottomSafeAreaInset, bottomSafeAreaInsetInPage(webView.get()));

    simulateKeyboardOfHeight(webView.get(), inputViewHeight);
    EXPECT_EQ(unobscuredBottomSafeAreaInset, bottomSafeAreaInsetInPage(webView.get()));

    simulateKeyboardOfHeight(webView.get(), 300);
    EXPECT_EQ(0, bottomSafeAreaInsetInPage(webView.get()));
}

// Content beside an input view that only covers part of the bottom edge still needs the bottom safe area.
TEST(SafeAreaInsetsWithKeyboard, KeyboardCoveringPartOfBottomEdge)
{
    RetainPtr webView = createWebView();
    EXPECT_EQ(bottomSafeAreaInset, bottomSafeAreaInsetInPage(webView.get()));

    simulateKeyboardWithFrameInWebView(webView.get(), CGRectMake(0, viewHeight - 300, viewWidth / 2, 300));
    EXPECT_EQ(bottomSafeAreaInset, bottomSafeAreaInsetInPage(webView.get()));
}

#endif // PLATFORM(IOS_FAMILY)
