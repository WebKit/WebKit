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

#if PLATFORM(IOS_FAMILY)

#import "Helpers/PlatformUtilities.h"
#import "Helpers/Test.h"
#import "Helpers/Utilities.h"
#import "Helpers/cocoa/HTTPServer.h"
#import "Helpers/cocoa/SiteIsolationTestUtilities.h"
#import "Helpers/cocoa/TestNavigationDelegate.h"
#import "Helpers/cocoa/TestWKWebView.h"
#import <WebKit/WKContentWorld.h>
#import <WebKit/WKFrameInfoPrivate.h>
#import <WebKit/WKWebViewPrivate.h>
#import <WebKit/WKWebViewPrivateForTesting.h>
#import <WebKit/_WKFrameTreeNode.h>
#import <signal.h>
#import <wtf/RetainPtr.h>
#import <wtf/darwin/DispatchExtras.h>

@interface WKWebView (SiteIsolationAnimatedResizeCompletion)
- (void)_didCompleteAnimatedResize;
@end

@interface SiteIsolationAnimatedResizeWebView : TestWKWebView
@property (nonatomic, readonly) double animatedResizeCompletionTime;
@end

@implementation SiteIsolationAnimatedResizeWebView

- (void)_didCompleteAnimatedResize
{
    if (!_animatedResizeCompletionTime)
        _animatedResizeCompletionTime = NSDate.date.timeIntervalSince1970 * 1000;
    [super _didCompleteAnimatedResize];
}

@end

namespace TestWebKitAPI {

static UIView *findSiteIsolationContentView(WKWebView *webView)
{
    for (UIView *subview in webView.scrollView.subviews) {
        if ([subview isKindOfClass:NSClassFromString(@"WKContentView")])
            return subview;
    }
    return nil;
}

TEST(SiteIsolation, AnimatedResizeWaitsForCrossSiteIframeToPresent)
{
    HTTPServer server({
        { "/mainframe"_s, { "<body style='margin: 0'><iframe style='width: 50vw; height: 50vh; border: none' src='https://webkit.org/iframe'></iframe></body>"_s } },
        { "/iframe"_s, { "<script>addEventListener('resize', () => { if (!window.resizeTime) window.resizeTime = Date.now(); })</script><body>iframe</body>"_s } },
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr configuration = server.httpsProxyConfiguration();
    enableSiteIsolation(configuration.get());
    RetainPtr webView = adoptNS([[SiteIsolationAnimatedResizeWebView alloc] initWithFrame:CGRectMake(0, 0, 800, 600) configuration:configuration.get()]);
    RetainPtr navigationDelegate = adoptNS([TestNavigationDelegate new]);
    [navigationDelegate allowAnyTLSCertificate];
    [webView setNavigationDelegate:navigationDelegate.get()];
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];
    [webView waitForNextPresentationUpdate];
    RetainPtr childFrame = [webView firstChildFrame];
    EXPECT_NE(childFrame.get()._processIdentifier, [webView _webProcessIdentifier]);

    // Keep the iframe's process busy long enough to finish well after the main frame's commit,
    // but within the remote frame presentation timeout.
    [webView evaluateJavaScript:@"let end = Date.now() + 200; while (Date.now() < end) { }" inFrame:childFrame.get() inContentWorld:WKContentWorld.pageWorld completionHandler:nil];

    [webView _beginAnimatedResizeWithUpdates:^{
        [webView setFrame:CGRectMake(0, 0, 600, 800)];
    }];
    dispatch_async(mainDispatchQueueSingleton(), ^{
        [webView _endAnimatedResize];
    });
    EXPECT_TRUE(Util::waitFor([&] {
        return [webView animatedResizeCompletionTime];
    }));

    double iframeResizeTime = 0;
    EXPECT_TRUE(Util::waitFor([&] {
        iframeResizeTime = [[webView objectByEvaluatingJavaScript:@"window.resizeTime ?? 0" inFrame:childFrame.get()] doubleValue];
        return iframeResizeTime;
    }));

    EXPECT_LE(iframeResizeTime, [webView animatedResizeCompletionTime]);
}

TEST(SiteIsolation, ResizeWhileHidingContentWaitsForCrossSiteIframeToPresent)
{
    HTTPServer server({
        { "/mainframe"_s, { "<body style='margin: 0'><iframe style='width: 50vw; height: 50vh; border: none' src='https://webkit.org/iframe'></iframe></body>"_s } },
        { "/iframe"_s, { "<script>addEventListener('resize', () => { if (!window.resizeTime) window.resizeTime = Date.now(); })</script><body>iframe</body>"_s } },
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr configuration = server.httpsProxyConfiguration();
    enableSiteIsolation(configuration.get());
    RetainPtr webView = adoptNS([[SiteIsolationAnimatedResizeWebView alloc] initWithFrame:CGRectMake(0, 0, 800, 600) configuration:configuration.get()]);
    RetainPtr navigationDelegate = adoptNS([TestNavigationDelegate new]);
    [navigationDelegate allowAnyTLSCertificate];
    [webView setNavigationDelegate:navigationDelegate.get()];
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];
    [webView waitForNextPresentationUpdate];
    RetainPtr childFrame = [webView firstChildFrame];
    EXPECT_NE(childFrame.get()._processIdentifier, [webView _webProcessIdentifier]);

    [webView evaluateJavaScript:@"let end = Date.now() + 200; while (Date.now() < end) { }" inFrame:childFrame.get() inContentWorld:WKContentWorld.pageWorld completionHandler:nil];

    [webView _resizeWhileHidingContentWithUpdates:^{
        [webView setFrame:CGRectMake(0, 0, 600, 800)];
    }];
    EXPECT_TRUE(Util::waitFor([&] {
        return [webView animatedResizeCompletionTime];
    }));

    double iframeResizeTime = 0;
    EXPECT_TRUE(Util::waitFor([&] {
        iframeResizeTime = [[webView objectByEvaluatingJavaScript:@"window.resizeTime ?? 0" inFrame:childFrame.get()] doubleValue];
        return iframeResizeTime;
    }));

    EXPECT_LE(iframeResizeTime, [webView animatedResizeCompletionTime]);
    UIView *contentView = findSiteIsolationContentView(webView.get());
    EXPECT_NOT_NULL(contentView);
    EXPECT_FALSE(contentView.hidden);
}

TEST(SiteIsolation, AnimatedResizeCompletesWhenCrossSiteIframeProcessTerminates)
{
    HTTPServer server({
        { "/mainframe"_s, { "<body style='margin: 0'><iframe style='width: 50vw; height: 50vh; border: none' src='https://webkit.org/iframe'></iframe></body>"_s } },
        { "/iframe"_s, { "<body>iframe</body>"_s } },
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr configuration = server.httpsProxyConfiguration();
    enableSiteIsolation(configuration.get());
    RetainPtr webView = adoptNS([[SiteIsolationAnimatedResizeWebView alloc] initWithFrame:CGRectMake(0, 0, 800, 600) configuration:configuration.get()]);
    RetainPtr navigationDelegate = adoptNS([TestNavigationDelegate new]);
    [navigationDelegate allowAnyTLSCertificate];
    [webView setNavigationDelegate:navigationDelegate.get()];
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];
    [webView waitForNextPresentationUpdate];
    RetainPtr childFrame = [webView firstChildFrame];
    pid_t childFramePID = childFrame.get()._processIdentifier;
    EXPECT_NE(childFramePID, [webView _webProcessIdentifier]);

    [webView evaluateJavaScript:@"let end = Date.now() + 2000; while (Date.now() < end) { }" inFrame:childFrame.get() inContentWorld:WKContentWorld.pageWorld completionHandler:nil];

    [webView _beginAnimatedResizeWithUpdates:^{
        [webView setFrame:CGRectMake(0, 0, 600, 800)];
    }];
    kill(childFramePID, SIGKILL);
    dispatch_async(mainDispatchQueueSingleton(), ^{
        [webView _endAnimatedResize];
    });
    EXPECT_TRUE(Util::waitFor([&] {
        return [webView animatedResizeCompletionTime];
    }));
}

TEST(SiteIsolation, AnimatedResizeCompletesWhenCrossSiteIframeNavigatesCrossSite)
{
    HTTPServer server({
        { "/mainframe"_s, { "<meta name='viewport' content='width=device-width, initial-scale=1'><body style='margin: 0'><iframe style='width: 50vw; height: 50vh; border: none' src='https://webkit.org/iframe'></iframe></body>"_s } },
        { "/iframe"_s, { "<body>iframe</body>"_s } },
        { "/iframe2"_s, { "<body>iframe2</body>"_s } },
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr configuration = server.httpsProxyConfiguration();
    enableSiteIsolation(configuration.get());
    setFeatureEnabled(configuration.get(), @"SiteIsolationSharedProcessEnabled", false);
    RetainPtr webView = adoptNS([[SiteIsolationAnimatedResizeWebView alloc] initWithFrame:CGRectMake(0, 0, 800, 600) configuration:configuration.get()]);
    RetainPtr navigationDelegate = adoptNS([TestNavigationDelegate new]);
    [navigationDelegate allowAnyTLSCertificate];
    [webView setNavigationDelegate:navigationDelegate.get()];
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];
    [webView waitForNextPresentationUpdate];
    RetainPtr childFrame = [webView firstChildFrame];
    EXPECT_NE(childFrame.get()._processIdentifier, [webView _webProcessIdentifier]);

    [webView _beginAnimatedResizeWithUpdates:^{
        [webView setFrame:CGRectMake(0, 0, 600, 800)];
    }];
    [webView evaluateJavaScript:@"document.querySelector('iframe').src = 'https://apple.com/iframe2'" completionHandler:nil];
    dispatch_async(mainDispatchQueueSingleton(), ^{
        [webView _endAnimatedResize];
    });
    EXPECT_TRUE(Util::waitFor([&] {
        return [webView animatedResizeCompletionTime];
    }));

    RetainPtr<WKFrameInfo> newChildFrame;
    EXPECT_TRUE(Util::waitFor([&] {
        newChildFrame = [webView firstChildFrame];
        return [newChildFrame.get().request.URL.host isEqualToString:@"apple.com"]
            && newChildFrame.get()._processIdentifier != childFrame.get()._processIdentifier
            && newChildFrame.get()._processIdentifier != [webView _webProcessIdentifier];
    }));

    EXPECT_TRUE(Util::waitFor([&] {
        NSArray<NSNumber *> *dimensions = [webView objectByEvaluatingJavaScript:@"[innerWidth, innerHeight]" inFrame:newChildFrame.get()];
        return dimensions.count == 2 && dimensions[0].intValue == 300 && dimensions[1].intValue == 400;
    }));
}

TEST(SiteIsolation, AnimatedResizeTimesOutWaitingForHungCrossSiteIframe)
{
    HTTPServer server({
        { "/mainframe"_s, { "<body style='margin: 0'><iframe style='width: 50vw; height: 50vh; border: none' src='https://webkit.org/iframe'></iframe></body>"_s } },
        { "/iframe"_s, { "<script>addEventListener('resize', () => { if (!window.resizeTime) window.resizeTime = Date.now(); })</script><body>iframe</body>"_s } },
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr configuration = server.httpsProxyConfiguration();
    enableSiteIsolation(configuration.get());
    RetainPtr webView = adoptNS([[SiteIsolationAnimatedResizeWebView alloc] initWithFrame:CGRectMake(0, 0, 800, 600) configuration:configuration.get()]);
    RetainPtr navigationDelegate = adoptNS([TestNavigationDelegate new]);
    [navigationDelegate allowAnyTLSCertificate];
    [webView setNavigationDelegate:navigationDelegate.get()];
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];
    [webView waitForNextPresentationUpdate];
    RetainPtr childFrame = [webView firstChildFrame];
    EXPECT_NE(childFrame.get()._processIdentifier, [webView _webProcessIdentifier]);

    // Keep the iframe's process busy longer than the remote frame presentation timeout so the
    // resize reveals the view rather than staying hidden indefinitely.
    [webView evaluateJavaScript:@"let end = Date.now() + 1500; while (Date.now() < end) { }" inFrame:childFrame.get() inContentWorld:WKContentWorld.pageWorld completionHandler:nil];

    [webView _resizeWhileHidingContentWithUpdates:^{
        [webView setFrame:CGRectMake(0, 0, 600, 800)];
    }];
    EXPECT_TRUE(Util::waitFor([&] {
        return [webView animatedResizeCompletionTime];
    }));

    UIView *contentView = findSiteIsolationContentView(webView.get());
    EXPECT_NOT_NULL(contentView);
    EXPECT_FALSE(contentView.hidden);

    double iframeResizeTime = 0;
    EXPECT_TRUE(Util::waitFor([&] {
        iframeResizeTime = [[webView objectByEvaluatingJavaScript:@"window.resizeTime ?? 0" inFrame:childFrame.get()] doubleValue];
        return iframeResizeTime;
    }));

    EXPECT_LT([webView animatedResizeCompletionTime], iframeResizeTime);
}

TEST(SiteIsolation, AnimatedResizeWaitsForNestedCrossSiteIframesToPresent)
{
    HTTPServer server({
        { "/mainframe"_s, { "<body style='margin: 0'><iframe style='width: 50vw; height: 50vh; border: none' src='https://webkit.org/middle'></iframe></body>"_s } },
        { "/middle"_s, { "<body style='margin: 0'><iframe style='width: 50vw; height: 50vh; border: none' src='https://apple.com/grandchild'></iframe></body>"_s } },
        { "/grandchild"_s, { "<script>addEventListener('resize', () => { if (!window.resizeTime) { let end = Date.now() + 50; while (Date.now() < end) { } window.resizeTime = Date.now(); } })</script><body>grandchild</body>"_s } },
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr configuration = server.httpsProxyConfiguration();
    enableSiteIsolation(configuration.get());
    setFeatureEnabled(configuration.get(), @"SiteIsolationSharedProcessEnabled", false);
    RetainPtr webView = adoptNS([[SiteIsolationAnimatedResizeWebView alloc] initWithFrame:CGRectMake(0, 0, 800, 600) configuration:configuration.get()]);
    RetainPtr navigationDelegate = adoptNS([TestNavigationDelegate new]);
    [navigationDelegate allowAnyTLSCertificate];
    [webView setNavigationDelegate:navigationDelegate.get()];
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];

    RetainPtr<WKFrameInfo> middleFrame;
    RetainPtr<WKFrameInfo> grandchildFrame;
    EXPECT_TRUE(Util::waitFor([&] {
        RetainPtr<_WKFrameTreeNode> mainFrameNode = [webView frameTree];
        RetainPtr<_WKFrameTreeNode> middleFrameNode = [mainFrameNode.get() childFrames].firstObject;
        middleFrame = middleFrameNode.get().info;
        grandchildFrame = [middleFrameNode.get() childFrames].firstObject.info;
        return middleFrame && grandchildFrame;
    }));
    [webView waitForNextPresentationUpdate];
    [webView objectByEvaluatingJavaScript:@"window.resizeTime = 0" inFrame:grandchildFrame.get()];

    pid_t mainPID = [webView _webProcessIdentifier];
    EXPECT_NE(middleFrame.get()._processIdentifier, mainPID);
    EXPECT_NE(grandchildFrame.get()._processIdentifier, mainPID);
    EXPECT_NE(grandchildFrame.get()._processIdentifier, middleFrame.get()._processIdentifier);

    [webView evaluateJavaScript:@"let end = Date.now() + 150; while (Date.now() < end) { }" inFrame:middleFrame.get() inContentWorld:WKContentWorld.pageWorld completionHandler:nil];

    [webView _beginAnimatedResizeWithUpdates:^{
        [webView setFrame:CGRectMake(0, 0, 600, 800)];
    }];
    dispatch_async(mainDispatchQueueSingleton(), ^{
        [webView _endAnimatedResize];
    });
    EXPECT_TRUE(Util::waitFor([&] {
        return [webView animatedResizeCompletionTime];
    }));

    double grandchildResizeTime = 0;
    EXPECT_TRUE(Util::waitFor([&] {
        grandchildResizeTime = [[webView objectByEvaluatingJavaScript:@"window.resizeTime ?? 0" inFrame:grandchildFrame.get()] doubleValue];
        return grandchildResizeTime;
    }));

    EXPECT_LE(grandchildResizeTime, [webView animatedResizeCompletionTime]);
}

TEST(SiteIsolation, AnimatedResizeWaitsForSameOriginNestedIframeToPresent)
{
    HTTPServer server({
        { "/mainframe"_s, { "<body style='margin: 0'><iframe style='width: 50vw; height: 50vh; border: none' src='https://webkit.org/middle'></iframe></body>"_s } },
        { "/middle"_s, { "<body style='margin: 0'><iframe style='width: 50vw; height: 50vh; border: none' src='https://example.com/grandchild'></iframe></body>"_s } },
        { "/grandchild"_s, { "<script>addEventListener('resize', () => { if (!window.resizeTime) { let end = Date.now() + 50; while (Date.now() < end) { } window.resizeTime = Date.now(); } })</script><body>grandchild</body>"_s } },
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr configuration = server.httpsProxyConfiguration();
    enableSiteIsolation(configuration.get());
    RetainPtr webView = adoptNS([[SiteIsolationAnimatedResizeWebView alloc] initWithFrame:CGRectMake(0, 0, 800, 600) configuration:configuration.get()]);
    RetainPtr navigationDelegate = adoptNS([TestNavigationDelegate new]);
    [navigationDelegate allowAnyTLSCertificate];
    [webView setNavigationDelegate:navigationDelegate.get()];
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];

    RetainPtr<WKFrameInfo> middleFrame;
    RetainPtr<WKFrameInfo> grandchildFrame;
    EXPECT_TRUE(Util::waitFor([&] {
        RetainPtr<_WKFrameTreeNode> mainFrameNode = [webView frameTree];
        RetainPtr<_WKFrameTreeNode> middleFrameNode = [mainFrameNode.get() childFrames].firstObject;
        middleFrame = middleFrameNode.get().info;
        grandchildFrame = [middleFrameNode.get() childFrames].firstObject.info;
        return middleFrame && grandchildFrame;
    }));
    [webView waitForNextPresentationUpdate];
    [webView objectByEvaluatingJavaScript:@"window.resizeTime = 0" inFrame:grandchildFrame.get()];

    pid_t mainPID = [webView _webProcessIdentifier];
    EXPECT_NE(middleFrame.get()._processIdentifier, mainPID);
    EXPECT_EQ(grandchildFrame.get()._processIdentifier, mainPID);

    [webView evaluateJavaScript:@"let end = Date.now() + 150; while (Date.now() < end) { }" inFrame:middleFrame.get() inContentWorld:WKContentWorld.pageWorld completionHandler:nil];

    [webView _beginAnimatedResizeWithUpdates:^{
        [webView setFrame:CGRectMake(0, 0, 600, 800)];
    }];
    dispatch_async(mainDispatchQueueSingleton(), ^{
        [webView _endAnimatedResize];
    });
    EXPECT_TRUE(Util::waitFor([&] {
        return [webView animatedResizeCompletionTime];
    }));

    double grandchildResizeTime = 0;
    EXPECT_TRUE(Util::waitFor([&] {
        grandchildResizeTime = [[webView objectByEvaluatingJavaScript:@"window.resizeTime ?? 0" inFrame:grandchildFrame.get()] doubleValue];
        return grandchildResizeTime;
    }));

    EXPECT_LE(grandchildResizeTime, [webView animatedResizeCompletionTime]);
}

TEST(SiteIsolation, AnimatedResizeSupersededWhileWaitingForNestedCrossSiteIframes)
{
    HTTPServer server({
        { "/mainframe"_s, { "<meta name='viewport' content='width=device-width, initial-scale=1'><body style='margin: 0'><iframe style='width: 50vw; height: 50vh; border: none' src='https://webkit.org/middle'></iframe></body>"_s } },
        { "/middle"_s, { "<body style='margin: 0'><iframe style='width: 50vw; height: 50vh; border: none' src='https://apple.com/grandchild'></iframe></body>"_s } },
        { "/grandchild"_s, { "<script>window.resizeTimes = {}; addEventListener('resize', () => { if (innerWidth === 100 && innerHeight === 150) { let end = Date.now() + 50; while (Date.now() < end) { } } window.resizeTimes[innerWidth + 'x' + innerHeight] = Date.now(); })</script><body>grandchild</body>"_s } },
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr configuration = server.httpsProxyConfiguration();
    enableSiteIsolation(configuration.get());
    setFeatureEnabled(configuration.get(), @"SiteIsolationSharedProcessEnabled", false);
    RetainPtr webView = adoptNS([[SiteIsolationAnimatedResizeWebView alloc] initWithFrame:CGRectMake(0, 0, 800, 600) configuration:configuration.get()]);
    RetainPtr navigationDelegate = adoptNS([TestNavigationDelegate new]);
    [navigationDelegate allowAnyTLSCertificate];
    [webView setNavigationDelegate:navigationDelegate.get()];
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];

    RetainPtr<WKFrameInfo> middleFrame;
    RetainPtr<WKFrameInfo> grandchildFrame;
    EXPECT_TRUE(Util::waitFor([&] {
        RetainPtr<_WKFrameTreeNode> mainFrameNode = [webView frameTree];
        RetainPtr<_WKFrameTreeNode> middleFrameNode = [mainFrameNode.get() childFrames].firstObject;
        middleFrame = middleFrameNode.get().info;
        grandchildFrame = [middleFrameNode.get() childFrames].firstObject.info;
        return middleFrame && grandchildFrame;
    }));
    [webView waitForNextPresentationUpdate];
    [webView objectByEvaluatingJavaScript:@"window.resizeTimes = {}" inFrame:grandchildFrame.get()];

    pid_t mainPID = [webView _webProcessIdentifier];
    EXPECT_NE(middleFrame.get()._processIdentifier, mainPID);
    EXPECT_NE(grandchildFrame.get()._processIdentifier, mainPID);
    EXPECT_NE(grandchildFrame.get()._processIdentifier, middleFrame.get()._processIdentifier);

    [webView evaluateJavaScript:@"let end = Date.now() + 150; while (Date.now() < end) { }" inFrame:middleFrame.get() inContentWorld:WKContentWorld.pageWorld completionHandler:nil];

    [webView _beginAnimatedResizeWithUpdates:^{
        [webView setFrame:CGRectMake(0, 0, 600, 800)];
    }];
    EXPECT_TRUE(Util::waitFor([&] {
        return [[webView objectByEvaluatingJavaScript:@"innerWidth"] intValue] == 600;
    }));

    [webView _beginAnimatedResizeWithUpdates:^{
        [webView setFrame:CGRectMake(0, 0, 400, 600)];
    }];
    dispatch_async(mainDispatchQueueSingleton(), ^{
        [webView _endAnimatedResize];
    });
    EXPECT_TRUE(Util::waitFor([&] {
        return [webView animatedResizeCompletionTime];
    }));

    double finalGrandchildResizeTime = 0;
    EXPECT_TRUE(Util::waitFor([&] {
        finalGrandchildResizeTime = [[webView objectByEvaluatingJavaScript:@"window.resizeTimes['100x150'] ?? 0" inFrame:grandchildFrame.get()] doubleValue];
        return finalGrandchildResizeTime;
    }));

    EXPECT_LE(finalGrandchildResizeTime, [webView animatedResizeCompletionTime]);
}

} // namespace TestWebKitAPI

#endif // PLATFORM(IOS_FAMILY)
