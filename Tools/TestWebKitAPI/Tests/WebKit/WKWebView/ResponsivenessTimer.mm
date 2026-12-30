/*
 * Copyright (C) 2017 Apple Inc. All rights reserved.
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
#import "Helpers/PlatformWebView.h"
#import "Helpers/cocoa/TestNavigationDelegate.h"
#import "Helpers/cocoa/TestWKWebView.h"
#import "WKPrinting.h"
#import <WebKit/WKProcessPoolPrivate.h>
#import <WebKit/WKWebViewPrivate.h>
#import <WebKit/_WKProcessPoolConfiguration.h>
#import <wtf/RetainPtr.h>

@interface ResponsivenessTimerDelegate : TestNavigationDelegate
@property (nonatomic, readonly) BOOL didBecomeUnresponsive;
@end

@implementation ResponsivenessTimerDelegate

- (void)_webViewWebProcessDidBecomeUnresponsive:(WKWebView *)webView
{
    _didBecomeUnresponsive = YES;
}

@end

namespace TestWebKitAPI {

TEST(WebKit, ResponsivenessTimerShouldNotFireAfterTearDown)
{
    RetainPtr processPoolConfiguration = adoptNS([_WKProcessPoolConfiguration new]);
    RetainPtr processPool = adoptNS([[WKProcessPool alloc] _initWithConfiguration:processPoolConfiguration.get()]);
    RetainPtr delegate = adoptNS([ResponsivenessTimerDelegate new]);

    RetainPtr configuration = adoptNS([WKWebViewConfiguration new]);
    [configuration setProcessPool:processPool.get()];
    RetainPtr webView1 = adoptNS([[WKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configuration.get()]);
    [webView1 setNavigationDelegate:delegate.get()];
    NSURLRequest *request = [NSURLRequest requestWithURL:[NSBundle.test_resourcesBundle URLForResource:@"simple" withExtension:@"html"]];
    [webView1 loadRequest:request];
    [delegate waitForDidFinishNavigation];

    EXPECT_FALSE([delegate didBecomeUnresponsive]);

    RetainPtr webView2 = adoptNS([[WKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configuration.get()]);
    [webView2 setNavigationDelegate:delegate.get()];

    [webView2 loadRequest:request];
    [delegate waitForDidFinishNavigation];

    EXPECT_FALSE([delegate didBecomeUnresponsive]);

    // Call stopLoading() and close() on the first page in quick succession.
    [webView1 stopLoading];
    [webView1 _close];

    // We need to wait here because it takes 3 seconds for a process to be recognized as unresponsive.
    Util::runFor(4_s);

    // We should not report the second page sharing the same process as unresponsive.
    EXPECT_FALSE([delegate didBecomeUnresponsive]);
}

#if PLATFORM(MAC)

// The responsiveness timer never reports a process as unresponsive in debug builds, so this only
// exercises the behavior in release builds.
TEST(WebKit, ResponsivenessTimerShouldNotFireWhilePrintingFromClickHandler)
{
    RetainPtr navigationDelegate = adoptNS([ResponsivenessTimerDelegate new]);
    RetainPtr printDelegate = adoptNS([DeferredPrintUIDelegate new]);

    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600)]);
    [webView setNavigationDelegate:navigationDelegate];
    [webView setUIDelegate:printDelegate];
    [webView loadHTMLString:@"<body style='margin: 0'><button style='width: 800px; height: 600px' onclick='print()'>Print</button></body>" baseURL:nil];
    [navigationDelegate waitForDidFinishNavigation];
    [webView waitForNextPresentationUpdate];

    [webView sendClickAtPoint:NSMakePoint(400, 300)];
    [printDelegate waitForPrintFrame];

    // The web process is blocked in print() until the completion handler is called. It takes
    // 3 seconds for a process to be recognized as unresponsive.
    Util::runFor(4_s);
    EXPECT_FALSE([navigationDelegate didBecomeUnresponsive]);

    [printDelegate finishPrinting];
    [webView waitForNextPresentationUpdate];
    EXPECT_FALSE([navigationDelegate didBecomeUnresponsive]);
}

#endif // PLATFORM(MAC)

} // namespace TestWebKitAPI
