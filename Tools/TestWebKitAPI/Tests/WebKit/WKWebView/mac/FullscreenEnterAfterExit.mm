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

#if PLATFORM(MAC)

#import "Helpers/PlatformUtilities.h"
#import "Helpers/Test.h"
#import "Helpers/cocoa/TestWKWebView.h"
#import <WebKit/WKPreferencesPrivate.h>
#import <WebKit/WKWebViewPrivate.h>
#import <WebKit/_WKFullscreenDelegate.h>
#import <wtf/RetainPtr.h>

static bool enterAfterExitDidEnterFullscreen;
static bool enterAfterExitDidExitFullscreen;

@interface FullscreenEnterAfterExitDelegate : NSObject <_WKFullscreenDelegate>
@end

@implementation FullscreenEnterAfterExitDelegate

- (void)_webViewDidEnterFullscreen:(WKWebView *)webView
{
    enterAfterExitDidEnterFullscreen = true;
}

- (void)_webViewDidExitFullscreen:(WKWebView *)webView
{
    enterAfterExitDidExitFullscreen = true;
}

@end

namespace TestWebKitAPI {

TEST(Fullscreen, EnterImmediatelyAfterExitKeepsWebViewInWindow)
{
    RetainPtr configuration = adoptNS([[WKWebViewConfiguration alloc] init]);
    [configuration preferences].elementFullscreenEnabled = YES;
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 300, 300) configuration:configuration.get() addToWindow:YES]);
    RetainPtr delegate = adoptNS([[FullscreenEnterAfterExitDelegate alloc] init]);
    [webView _setFullscreenDelegate:delegate.get()];
    RetainPtr originalWindow = [webView window];

    [webView synchronouslyLoadHTMLString:@"<div id=target style='width:100px;height:100px;background-color:green'></div>"];

    enterAfterExitDidEnterFullscreen = false;
    [webView objectByEvaluatingJavaScriptWithUserGesture:@"target.requestFullscreen(); true"];
    ASSERT_TRUE(Util::runFor(&enterAfterExitDidEnterFullscreen, 10_s));

    [webView performAfterReceivingMessage:@"exited" action:[webView = webView.get()] {
        [webView _evaluateJavaScript:@"target.requestFullscreen().then(() => window.reenterResult = 'resolved', error => window.reenterResult = error.message); true" withSourceURL:nil inFrame:nil inContentWorld:WKContentWorld.pageWorld withUserGesture:YES completionHandler:nil];
    }];
    enterAfterExitDidEnterFullscreen = false;
    enterAfterExitDidExitFullscreen = false;
    [webView objectByEvaluatingJavaScript:@"document.exitFullscreen().then(() => webkit.messageHandlers.testHandler.postMessage('exited')); true"];
    ASSERT_TRUE(Util::runFor(&enterAfterExitDidExitFullscreen, 10_s));
    ASSERT_TRUE(Util::runFor(&enterAfterExitDidEnterFullscreen, 10_s));
    EXPECT_WK_STREQ("resolved", [webView stringByEvaluatingJavaScript:@"String(window.reenterResult)"]);
    EXPECT_TRUE([webView _isInFullscreen]);
    EXPECT_TRUE([[webView window] isVisible]);
    EXPECT_WK_STREQ("true", [webView stringByEvaluatingJavaScript:@"String(document.fullscreenElement === target)"]);

    enterAfterExitDidExitFullscreen = false;
    [webView objectByEvaluatingJavaScript:@"document.exitFullscreen(); true"];
    ASSERT_TRUE(Util::runFor(&enterAfterExitDidExitFullscreen, 10_s));

    ASSERT_TRUE(Util::waitFor([&] {
        return [webView window] == originalWindow.get();
    }));
    EXPECT_TRUE([originalWindow isVisible]);
    EXPECT_WK_STREQ("null", [webView stringByEvaluatingJavaScript:@"String(document.fullscreenElement)"]);
    EXPECT_TRUE(Util::waitFor([&] {
        return [[webView stringByEvaluatingJavaScript:@"document.visibilityState"] isEqualToString:@"visible"];
    }));
}

} // namespace TestWebKitAPI

#endif // PLATFORM(MAC)
