/*
 * Copyright (C) 2022-2026 Apple Inc. All rights reserved.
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
#import "FrameTreeChecks.h"
#import "Helpers/PlatformUtilities.h"
#import "Helpers/TestNotificationProvider.h"
#import "Helpers/Utilities.h"
#import "Helpers/cocoa/DragAndDropSimulator.h"
#import "Helpers/cocoa/FindInPageUtilities.h"
#import "Helpers/cocoa/HTTPServer.h"
#import "Helpers/cocoa/HTTPServer/TestCertificates.h"
#import "Helpers/cocoa/NSItemProviderAdditions.h"
#import "Helpers/cocoa/PDFTestHelpers.h"
#import "Helpers/cocoa/PrintingTestUtilities.h"
#import "Helpers/cocoa/ProcessTerminationTestUtilities.h"
#import "Helpers/cocoa/SiteIsolationTestUtilities.h"
#import "Helpers/cocoa/TestCocoa.h"
#import "Helpers/cocoa/TestDownloadDelegate.h"
#import "Helpers/cocoa/TestNavigationDelegate.h"
#import "Helpers/cocoa/TestPDFDocument.h"
#import "Helpers/cocoa/TestScriptMessageHandler.h"
#import "Helpers/cocoa/TestUIDelegate.h"
#import "Helpers/cocoa/TestWKWebView.h"
#import "Helpers/cocoa/UserMediaCaptureUIDelegate.h"
#import "Helpers/cocoa/WKWebViewConfigurationExtras.h"
#import "InstanceMethodSwizzler.h"
#import "TestInputDelegate.h"
#import "TestURLSchemeHandler.h"
#import "WKPrinting.h"
#import "WKWebViewFindStringFindDelegate.h"
#import <ImageIO/ImageIO.h>
#import <UniformTypeIdentifiers/UniformTypeIdentifiers.h>
#import <WebCore/IntRect.h>
#import <WebCore/SQLiteDatabase.h>
#import <WebCore/SQLiteStatement.h>
#import <WebKit/WKBackForwardListPrivate.h>
#import <WebKit/WKContentWorldPrivate.h>
#import <WebKit/WKFrameInfoPrivate.h>
#import <WebKit/WKMediaKeySystemPermissionCallback.h>
#import <WebKit/WKNavigationActionPrivate.h>
#import <WebKit/WKNavigationDelegatePrivate.h>
#import <WebKit/WKNavigationPrivate.h>
#import <WebKit/WKNavigationPrivateForTesting.h>
#import <WebKit/WKNavigationResponsePrivate.h>
#import <WebKit/WKPage.h>
#import <WebKit/WKPreferencesPrivate.h>
#import <WebKit/WKProcessPoolPrivate.h>
#import <WebKit/WKURLSchemeTaskPrivate.h>
#import <WebKit/WKUserContentControllerPrivate.h>
#import <WebKit/WKWebViewConfigurationPrivate.h>
#import <WebKit/WKWebViewPrivate.h>
#import <WebKit/WKWebViewPrivateForTesting.h>
#import <WebKit/WKWebpagePreferencesPrivate.h>
#import <WebKit/WKWebsiteDataRecordPrivate.h>
#import <WebKit/WKWebsiteDataStorePrivate.h>
#import <WebKit/_WKArchiveConfiguration.h>
#import <WebKit/_WKAutomationSession.h>
#import <WebKit/_WKAutomationSessionConfiguration.h>
#import <WebKit/_WKAutomationSessionDelegate.h>
#import <WebKit/_WKAutomationSessionPrivateForTesting.h>
#import <WebKit/_WKContentWorldConfiguration.h>
#import <WebKit/_WKDiagnosticLoggingDelegate.h>
#import <WebKit/_WKFeature.h>
#import <WebKit/_WKFrameTreeNode.h>
#import <WebKit/_WKJSHandle.h>
#import <WebKit/_WKProcessPoolConfiguration.h>
#import <WebKit/_WKSessionState.h>
#import <WebKit/_WKTextManipulationConfiguration.h>
#import <WebKit/_WKTextManipulationDelegate.h>
#import <WebKit/_WKTextManipulationItem.h>
#import <WebKit/_WKTextManipulationToken.h>
#import <WebKit/_WKUserInitiatedAction.h>
#import <WebKit/_WKUserStyleSheet.h>
#import <WebKit/_WKWebsiteDataStoreConfiguration.h>
#import <wtf/BlockPtr.h>
#import <wtf/HashSet.h>
#import <wtf/RetainPtr.h>
#import <wtf/RunLoop.h>
#import <wtf/StdLibExtras.h>
#import <wtf/cocoa/TypeCastsCocoa.h>
#import <wtf/text/MakeString.h>
#if PLATFORM(MAC)
#import "Helpers/mac/LocalEventMonitorSwizzler.h"
#endif
#if PLATFORM(IOS_FAMILY)
#import "UIKitSPIForTesting.h"
#import <CoreLocation/CLLocation.h>
#import <MobileCoreServices/MobileCoreServices.h>
#import <WebCore/DOMPasteAccess.h>
#import <WebCore/FrameIdentifier.h>
#import <WebKit/_WKActivatedElementInfo.h>
#import <WebKit/_WKGeolocationCoreLocationProvider.h>
#import <WebKit/_WKGeolocationPosition.h>

@interface WKContentView ()
- (BOOL)screenIsBeingCaptured;
- (void)_sceneCaptureStateDidChange;
@end
#endif
#if PLATFORM(MAC)
#import "Helpers/mac/AppKitSPI.h"
#import <pal/spi/mac/NSApplicationSPI.h>
#import <pal/spi/mac/NSSpellCheckerSPI.h>
#endif
#if ENABLE(IMAGE_ANALYSIS)
#import "Helpers/cocoa/ImageAnalysisTestingUtilities.h"
#endif

@interface WKWebView ()
- (WKPageRef)_pageForTesting;
@end
#if ENABLE(THREADED_ANIMATIONS)
namespace TestWebKitAPI {

static NSUInteger arrayCountInJSONString(NSString *json, NSString *key)
{
    if (!json.length)
        return 0;
    id object = [NSJSONSerialization JSONObjectWithData:[json dataUsingEncoding:NSUTF8StringEncoding] options:0 error:nil];
    if (![object isKindOfClass:NSDictionary.class])
        return 0;
    id array = [object objectForKey:key];
    return [array isKindOfClass:NSArray.class] ? [array count] : 0;
}

static NSUInteger animationCountForLayer(TestWKWebView *webView, uint64_t layerID, uint64_t processID)
{
    return arrayCountInJSONString([webView _animationStackForLayerWithID:layerID processID:processID], @"animations");
}

static NSUInteger progressBasedTimelineCount(TestWKWebView *webView, uint64_t scrollingNodeID, uint64_t processID)
{
    return arrayCountInJSONString([webView _progressBasedTimelinesForScrollingNodeID:scrollingNodeID processID:processID], @"timelines");
}

static NSUInteger monotonicTimelineCount(TestWKWebView *webView, uint64_t processID)
{
    return arrayCountInJSONString([webView _monotonicTimelinesForProcessID:processID], @"timelines");
}

TEST(SiteIsolation, RemoteTimelinesAndAnimationsClearedWhenIframeProcessCrashes)
{
    HTTPServer server({
        { "/mainframe"_s, { "<iframe width='400' height='400' src='https://domain2.com/subframe'></iframe>"_s } },
        { "/subframe"_s, { "<!DOCTYPE html>"
            "<style>"
            "body { margin: 0 }"
            "#scroller { width: 200px; height: 200px; overflow: scroll }"
            "#scroller > div { height: 2000px }"
            ".target { width: 100px; height: 100px; background-color: green }"
            "</style>"
            "<div id='scroller'><div></div></div>"
            "<div id='progressTarget' class='target'></div>"
            "<div id='monotonicTarget' class='target'></div>"
            "<script>"
            "document.getElementById('progressTarget').animate({ translate: ['0px', '100px'] }, { timeline: new ScrollTimeline({ source: document.getElementById('scroller') }) });"
            "document.getElementById('monotonicTarget').animate({ opacity: [1, 0] }, { duration: 1000000, iterations: Infinity });"
            "</script>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr configuration = [WKWebViewConfiguration _test_configurationWithTestPlugInClassName:@"WebProcessPlugInWithInternals" configureJSCForTesting:YES];
    RetainPtr storeConfiguration = adoptNS([[_WKWebsiteDataStoreConfiguration alloc] initNonPersistentConfiguration]);
    [storeConfiguration setHTTPSProxy:[NSURL URLWithString:[NSString stringWithFormat:@"https://127.0.0.1:%d/", server.port()]]];
    [configuration setWebsiteDataStore:adoptNS([[WKWebsiteDataStore alloc] _initWithConfiguration:storeConfiguration.get()]).get()];
    enableSiteIsolation(configuration.get());

    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectMake(0, 0, 800, 600) configuration:configuration.get()]);
    RetainPtr navigationDelegate = adoptNS([TestNavigationDelegate new]);
    [navigationDelegate allowAnyTLSCertificate];
    webView.get().navigationDelegate = navigationDelegate.get();

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://domain1.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];
    [webView waitForNextPresentationUpdate];

    // Query the frame tree before the kill; -mainFrame waits for a reply from every process with no
    // timeout. The subframe load can still be in flight when the main frame finishes navigating.
    pid_t mainFramePID = [webView mainFrame].info._processIdentifier;
    RetainPtr<WKFrameInfo> childFrame;
    EXPECT_TRUE(Util::waitFor([&] {
        childFrame = [webView firstChildFrame];
        return [childFrame _processIdentifier] && [childFrame _processIdentifier] != mainFramePID;
    }));
    pid_t iframePID = [childFrame _processIdentifier];

    // The scroller and the animation targets only acquire a scrolling node and composited layers once
    // the animations have started, so poll until the subframe can report all four identifiers.
    RetainPtr<NSDictionary> identifiers = [webView objectByCallingAsyncFunction:
        @"let progressLayerID = 0;"
        @"let monotonicLayerID = 0;"
        @"let scrollingNodeID = 0;"
        @"let processID = 0;"
        @"for (let i = 0; i < 100 && !processID; ++i) {"
        @"    await new Promise(resolve => setTimeout(resolve, 16));"
        @"    try {"
        @"        const scroller = internals.scrollingNodeIDForNode(document.getElementById('scroller'));"
        @"        progressLayerID = internals.layerIDForElement(document.getElementById('progressTarget'));"
        @"        monotonicLayerID = internals.layerIDForElement(document.getElementById('monotonicTarget'));"
        @"        scrollingNodeID = scroller.nodeIdentifier;"
        @"        processID = scroller.processIdentifier;"
        @"    } catch (e) { }"
        @"}"
        @"return { progressLayerID, monotonicLayerID, scrollingNodeID, processID };"
        withArguments:@{ } inFrame:childFrame.get() inContentWorld:WKContentWorld.pageWorld];

    uint64_t progressLayerID = [[identifiers objectForKey:@"progressLayerID"] unsignedLongLongValue];
    uint64_t monotonicLayerID = [[identifiers objectForKey:@"monotonicLayerID"] unsignedLongLongValue];
    uint64_t scrollingNodeID = [[identifiers objectForKey:@"scrollingNodeID"] unsignedLongLongValue];
    uint64_t processID = [[identifiers objectForKey:@"processID"] unsignedLongLongValue];
    EXPECT_NE(progressLayerID, 0ull);
    EXPECT_NE(monotonicLayerID, 0ull);
    EXPECT_NE(scrollingNodeID, 0ull);
    EXPECT_NE(processID, 0ull);

    // Nothing below would be meaningful if the UI process never took on the subframe's threaded
    // animations in the first place.
    EXPECT_TRUE(Util::waitFor([&] {
        return progressBasedTimelineCount(webView.get(), scrollingNodeID, processID)
            && monotonicTimelineCount(webView.get(), processID)
            && animationCountForLayer(webView.get(), progressLayerID, processID)
            && animationCountForLayer(webView.get(), monotonicLayerID, processID);
    }));

    kill(iframePID, SIGKILL);
    while (processStillRunning(iframePID))
        Util::spinRunLoop();

    Util::waitFor([&] {
        return !progressBasedTimelineCount(webView.get(), scrollingNodeID, processID)
            && !monotonicTimelineCount(webView.get(), processID)
            && !animationCountForLayer(webView.get(), progressLayerID, processID)
            && !animationCountForLayer(webView.get(), monotonicLayerID, processID);
    });

    // Asserted one at a time so a failure names the state that outlived the crashed process.
    EXPECT_EQ(0u, progressBasedTimelineCount(webView.get(), scrollingNodeID, processID));
    EXPECT_EQ(0u, monotonicTimelineCount(webView.get(), processID));
    EXPECT_EQ(0u, animationCountForLayer(webView.get(), progressLayerID, processID));
    EXPECT_EQ(0u, animationCountForLayer(webView.get(), monotonicLayerID, processID));
}

} // namespace TestWebKitAPI
#endif

namespace TestWebKitAPI {

static void callMethodOnFirstVideoElementInFrame(WKWebView *webView, NSString *methodName, WKFrameInfo *frame)
{
    __block RetainPtr<NSError> error;
    __block bool done = false;

    NSString *source = [NSString stringWithFormat:@"document.getElementsByTagName('video')[0].%@()", methodName];
    [webView callAsyncJavaScript:source arguments:nil inFrame:frame inContentWorld:WKContentWorld.pageWorld completionHandler:^(id result, NSError *callError) {
        error = callError;
        done = true;
    }];
    TestWebKitAPI::Util::run(&done);

    EXPECT_FALSE(!!error) << [error description].UTF8String;
}

static void expectPlayingAudio(WKWebView *webView, bool expected, ASCIILiteral reason)
{
    bool success = TestWebKitAPI::Util::waitFor([webView, expected] {
        return [webView _isPlayingAudio] == expected;
    });
    EXPECT_TRUE(success) << reason.characters();
}

TEST(SiteIsolation, PlayAudioInMultipleFrames)
{
    auto mainFrameHTML = "<video src='/video-with-audio.mp4' webkit-playsinline loop></video>"
    "<iframe src='https://webkit.org/subframe'></iframe>"_s;
    auto subFrameHTML = "<video src='/video-with-audio.mp4' webkit-playsinline loop></video>"_s;

    RetainPtr<NSData> videoData = [NSData dataWithContentsOfFile:[NSBundle.test_resourcesBundle pathForResource:@"video-with-audio" ofType:@"mp4"] options:0 error:NULL];
    HTTPResponse videoResponse { videoData.get() };
    videoResponse.setHeaderField("Content-Type"_s, "video/mp4"_s);

    HTTPServer server({
        { "/mainframe"_s, { { { "Content-Type"_s, "text/html"_s } }, mainFrameHTML } },
        { "/subframe"_s, { { { "Content-Type"_s, "text/html"_s } }, subFrameHTML } },
        { "/video-with-audio.mp4"_s, { videoData.get() } },
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr configuration = server.httpsProxyConfiguration();
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(configuration);

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];

    callMethodOnFirstVideoElementInFrame(webView.get(), @"play", nil);
    expectPlayingAudio(webView.get(), true, "Should be playing audio in main frame"_s);

    callMethodOnFirstVideoElementInFrame(webView.get(), @"play", [webView firstChildFrame]);
    expectPlayingAudio(webView.get(), true, "Should be playing audio in remote frame"_s);

    callMethodOnFirstVideoElementInFrame(webView.get(), @"pause", nil);
    expectPlayingAudio(webView.get(), true, "Should still be playing audio after pausing one of the two frames"_s);

    callMethodOnFirstVideoElementInFrame(webView.get(), @"pause", [webView firstChildFrame]);
    expectPlayingAudio(webView.get(), false, "Should not be playing audio after pausing in both frames"_s);
}

TEST(SiteIsolation, PlayAudioInRemoteFrameThenRemove)
{
    auto mainFrameHTML = "<iframe src='https://webkit.org/subframe'></iframe>"_s;
    auto subFrameHTML = "<video src='/video-with-audio.mp4' webkit-playsinline loop></video>"_s;

    RetainPtr<NSData> videoData = [NSData dataWithContentsOfFile:[NSBundle.test_resourcesBundle pathForResource:@"video-with-audio" ofType:@"mp4"] options:0 error:NULL];
    HTTPResponse videoResponse { videoData.get() };
    videoResponse.setHeaderField("Content-Type"_s, "video/mp4"_s);

    HTTPServer server({
        { "/mainframe"_s, { { { "Content-Type"_s, "text/html"_s } }, mainFrameHTML } },
        { "/subframe"_s, { { { "Content-Type"_s, "text/html"_s } }, subFrameHTML } },
        { "/video-with-audio.mp4"_s, { videoData.get() } },
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr configuration = server.httpsProxyConfiguration();
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(configuration);

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];

    callMethodOnFirstVideoElementInFrame(webView.get(), @"play", [webView firstChildFrame]);
    expectPlayingAudio(webView.get(), true, "Should be playing audio in main frame"_s);

    __block bool done = false;
    __block RetainPtr<NSError> error;
    [webView evaluateJavaScript:@"document.querySelectorAll('iframe').forEach(iframe => iframe.remove())" completionHandler:^(id result, NSError *scriptError) {
        error = scriptError;
        done = true;
    }];
    TestWebKitAPI::Util::run(&done);
    EXPECT_FALSE(!!error) << [error description].UTF8String;
    done = false;

    expectPlayingAudio(webView.get(), false, "Should not be playing audio after removing iframe"_s);
}

TEST(SiteIsolation, AudibleRemoteFrameProcessReleasesMediaPlaybackWhenCached)
{
    auto mainFrameHTML = "<iframe src='https://webkit.org/subframe'></iframe>"_s;
    auto subFrameHTML = "<video src='/video-with-audio.mp4' webkit-playsinline loop></video>"_s;

    RetainPtr<NSData> videoData = [NSData dataWithContentsOfFile:[NSBundle.test_resourcesBundle pathForResource:@"video-with-audio" ofType:@"mp4"] options:0 error:NULL];

    HTTPServer server({
        { "/mainframe"_s, { { { "Content-Type"_s, "text/html"_s } }, mainFrameHTML } },
        { "/subframe"_s, { { { "Content-Type"_s, "text/html"_s } }, subFrameHTML } },
        { "/video-with-audio.mp4"_s, { videoData.get() } },
        { "/other"_s, { "other"_s } },
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr processPoolConfiguration = adoptNS([[_WKProcessPoolConfiguration alloc] init]);
    processPoolConfiguration.get().usesWebProcessCache = YES;
    RetainPtr processPool = adoptNS([[WKProcessPool alloc] _initWithConfiguration:processPoolConfiguration.get()]);

    RetainPtr configuration = server.httpsProxyConfiguration();
    [configuration setProcessPool:processPool.get()];
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(configuration);

    // Keep another view open so closing the first view does not evict the process cache.
    auto [otherWebView, otherNavigationDelegate] = siteIsolatedViewAndDelegate(configuration);
    [otherWebView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://apple.com/other"]]];
    [otherNavigationDelegate waitForDidFinishNavigation];

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];

    callMethodOnFirstVideoElementInFrame(webView.get(), @"play", [webView firstChildFrame]);
    expectPlayingAudio(webView.get(), true, "Should be playing audio in remote frame"_s);
    EXPECT_TRUE(Util::waitFor([&] {
        return [processPool _hasAudibleMediaActivity];
    }));
    pid_t iframeProcess = [webView firstChildFrame]._processIdentifier;
    EXPECT_NE(iframeProcess, [webView _webProcessIdentifier]);

    [webView _close];

    EXPECT_TRUE(Util::waitFor([&] {
        return [processPool _processCacheSize] == 2;
    }));
    EXPECT_EQ(kill(iframeProcess, 0), 0);
    EXPECT_TRUE(Util::waitFor([&] {
        return ![processPool _hasAudibleMediaActivity];
    }));
}

TEST(SiteIsolation, MediaPlaybackAssertionStaysWithProcessThatPlaysAudio)
{
    auto mainFrameHTML = "<video src='/video-with-audio.mp4' webkit-playsinline loop></video><iframe src='https://webkit.org/subframe'></iframe>"_s;
    auto subFrameHTML = "<video src='/video-with-audio.mp4' webkit-playsinline loop></video>"_s;

    RetainPtr<NSData> videoData = [NSData dataWithContentsOfFile:[NSBundle.test_resourcesBundle pathForResource:@"video-with-audio" ofType:@"mp4"] options:0 error:NULL];

    HTTPServer server({
        { "/mainframe"_s, { { { "Content-Type"_s, "text/html"_s } }, mainFrameHTML } },
        { "/subframe"_s, { { { "Content-Type"_s, "text/html"_s } }, subFrameHTML } },
        { "/video-with-audio.mp4"_s, { videoData.get() } },
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server.httpsProxyConfiguration());
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];

    pid_t mainFrameProcess = [webView _webProcessIdentifier];
    pid_t iframeProcess = [webView firstChildFrame]._processIdentifier;
    EXPECT_NE(iframeProcess, mainFrameProcess);

    callMethodOnFirstVideoElementInFrame(webView.get(), @"play", [webView firstChildFrame]);
    expectPlayingAudio(webView.get(), true, "Should be playing audio in remote frame"_s);
    EXPECT_TRUE(Util::waitFor([&] {
        return [webView _hasAudibleMediaActivityForTestingInProcess:iframeProcess];
    }));
    EXPECT_FALSE([webView _hasAudibleMediaActivityForTestingInProcess:mainFrameProcess]);

    callMethodOnFirstVideoElementInFrame(webView.get(), @"pause", [webView firstChildFrame]);
    expectPlayingAudio(webView.get(), false, "Should not be playing audio after pausing remote frame"_s);

    callMethodOnFirstVideoElementInFrame(webView.get(), @"play", nil);
    expectPlayingAudio(webView.get(), true, "Should be playing audio in main frame"_s);
    EXPECT_TRUE(Util::waitFor([&] {
        return [webView _hasAudibleMediaActivityForTestingInProcess:mainFrameProcess];
    }));
    EXPECT_TRUE(Util::waitFor([&] {
        return ![webView _hasAudibleMediaActivityForTestingInProcess:iframeProcess];
    }));

    callMethodOnFirstVideoElementInFrame(webView.get(), @"pause", nil);
    expectPlayingAudio(webView.get(), false, "Should not be playing audio after pausing main frame"_s);
    EXPECT_TRUE(Util::waitFor([&] {
        return ![webView _hasAudibleMediaActivityForTestingInProcess:mainFrameProcess];
    }));
}

TEST(SiteIsolation, CrashedAudibleIFrameProcessStopsPagePlayingAudio)
{
    auto mainFrameHTML = "<iframe src='https://webkit.org/subframe'></iframe>"_s;
    auto subFrameHTML = "<video src='/video-with-audio.mp4' webkit-playsinline loop></video>"_s;

    RetainPtr<NSData> videoData = [NSData dataWithContentsOfFile:[NSBundle.test_resourcesBundle pathForResource:@"video-with-audio" ofType:@"mp4"] options:0 error:NULL];

    HTTPServer server({
        { "/mainframe"_s, { { { "Content-Type"_s, "text/html"_s } }, mainFrameHTML } },
        { "/subframe"_s, { { { "Content-Type"_s, "text/html"_s } }, subFrameHTML } },
        { "/video-with-audio.mp4"_s, { videoData.get() } },
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr configuration = server.httpsProxyConfiguration();
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(configuration);

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];

    callMethodOnFirstVideoElementInFrame(webView.get(), @"play", [webView firstChildFrame]);
    expectPlayingAudio(webView.get(), true, "Should be playing audio in remote frame"_s);
    RetainPtr<WKProcessPool> processPool = [webView configuration].processPool;
    EXPECT_TRUE(Util::waitFor([&] {
        return [processPool _hasAudibleMediaActivity];
    }));

    __block bool iframeProcessTerminated = false;
    navigationDelegate.get().webContentProcessDidTerminate = ^(WKWebView *, _WKProcessTerminationReason) {
        iframeProcessTerminated = true;
    };
    pid_t iframeProcess = [webView firstChildFrame]._processIdentifier;
    ASSERT_GT(iframeProcess, 0);
    EXPECT_NE(iframeProcess, [webView _webProcessIdentifier]);
    kill(iframeProcess, SIGKILL);
    Util::run(&iframeProcessTerminated);

    expectPlayingAudio(webView.get(), false, "Should not be playing audio after the iframe process crashed"_s);
    EXPECT_TRUE(Util::waitFor([&] {
        return ![processPool _hasAudibleMediaActivity];
    }));
}

TEST(SiteIsolation, PlayAudioAfterServiceWorkerStartsInSameProcess)
{
    auto mainFrameHTML = "<video src='/video-with-audio.mp4' webkit-playsinline loop></video>"_s;

    RetainPtr<NSData> videoData = [NSData dataWithContentsOfFile:[NSBundle.test_resourcesBundle pathForResource:@"video-with-audio" ofType:@"mp4"] options:0 error:NULL];

    HTTPServer server({
        { "/mainframe"_s, { { { "Content-Type"_s, "text/html"_s } }, mainFrameHTML } },
        { "/sw.js"_s, { { { "Content-Type"_s, "application/javascript"_s } }, "self.addEventListener('fetch', () => { });"_s } },
        { "/video-with-audio.mp4"_s, { videoData.get() } },
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr configuration = server.httpsProxyConfiguration();
    [configuration.get().websiteDataStore _setServiceWorkerOverridePreferences:adoptNS([WKPreferences new]).get()];
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(configuration);

    __block bool didTerminate = false;
    navigationDelegate.get().webContentProcessDidTerminate = ^(WKWebView *, _WKProcessTerminationReason) {
        didTerminate = true;
    };

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];

    WKProcessPool *processPool = [webView configuration].processPool;
    pid_t pagePID = [webView _webProcessIdentifier];
    size_t processCountBeforeServiceWorker = [processPool _webProcessCountIgnoringPrewarmed];

    [webView evaluateJavaScript:@"navigator.serviceWorker.register('/sw.js'); navigator.serviceWorker.ready.then(() => alert('ready'))" completionHandler:nil];
    EXPECT_WK_STREQ([webView _test_waitForAlert], "ready");

    EXPECT_EQ([processPool _serviceWorkerProcessCount], 1u);
    EXPECT_EQ([processPool _webProcessCountIgnoringPrewarmed], processCountBeforeServiceWorker);
    EXPECT_EQ([webView _webProcessIdentifier], pagePID);

    callMethodOnFirstVideoElementInFrame(webView.get(), @"play", nil);
    expectPlayingAudio(webView.get(), true, "Should be playing audio in main frame"_s);
    EXPECT_FALSE(didTerminate);
}

TEST(SiteIsolation, MutesAndSetsAudioInMultipleFrames)
{
    auto mainFrameHTML = "<video src='/video-with-audio.mp4' webkit-playsinline loop></video>"
        "<iframe src='https://webkit.org/subframe'></iframe>"_s;
    auto subFrameHTML = "<video src='/video-with-audio.mp4' webkit-playsinline loop></video>"_s;

    RetainPtr<NSData> videoData = [NSData dataWithContentsOfFile:[NSBundle.test_resourcesBundle pathForResource:@"video-with-audio" ofType:@"mp4"] options:0 error:NULL];
    HTTPResponse videoResponse { videoData.get() };
    videoResponse.setHeaderField("Content-Type"_s, "video/mp4"_s);

    HTTPServer server({
        { "/mainframe"_s, { { { "Content-Type"_s, "text/html"_s } }, mainFrameHTML } },
        { "/subframe"_s, { { { "Content-Type"_s, "text/html"_s } }, subFrameHTML } },
        { "/video-with-audio.mp4"_s, { videoData.get() } },
    }, HTTPServer::Protocol::HttpsProxy);

    WKWebViewConfiguration *configuration = [WKWebViewConfiguration _test_configurationWithTestPlugInClassName:@"WebProcessPlugInWithInternals" configureJSCForTesting:YES];
    RetainPtr storeConfiguration = adoptNS([[_WKWebsiteDataStoreConfiguration alloc] initNonPersistentConfiguration]);
    [storeConfiguration setHTTPSProxy:[NSURL URLWithString:[NSString stringWithFormat:@"https://127.0.0.1:%d/", server.port()]]];
    [configuration setWebsiteDataStore:adoptNS([[WKWebsiteDataStore alloc] _initWithConfiguration:storeConfiguration.get()]).get()];
    enableSiteIsolation(configuration);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(configuration);
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];

    callMethodOnFirstVideoElementInFrame(webView.get(), @"play", nil);
    expectPlayingAudio(webView.get(), true, "Should be playing audio in main frame"_s);

    callMethodOnFirstVideoElementInFrame(webView.get(), @"play", [webView firstChildFrame]);
    expectPlayingAudio(webView.get(), true, "Should be playing audio in remote frame"_s);

    auto expectMuted = [&](bool expectedMuted, WKFrameInfo *frame, ASCIILiteral reason) {
        bool success = TestWebKitAPI::Util::waitFor([&] {
            id actuallyMuted = [webView objectByEvaluatingJavaScript:@"window.internals.isEffectivelyMuted(document.getElementsByTagName('video')[0])" inFrame:frame];
            return [actuallyMuted boolValue] == expectedMuted;
        });
        EXPECT_TRUE(success) << reason.characters();
    };

    auto expectMediaVolume = [&](float expectedMediaVolume, WKFrameInfo *frame, ASCIILiteral reason) {
        bool success = TestWebKitAPI::Util::waitFor([&] {
            id actualMediaVolume = [webView objectByEvaluatingJavaScript:@"window.internals.pageMediaVolume()" inFrame:frame];
            return [actualMediaVolume floatValue] == expectedMediaVolume;
        });
        EXPECT_TRUE(success) << reason.characters();
    };

    expectMuted(false, nil, "Should not be muted in main frame"_s);
    expectMuted(false, [webView firstChildFrame], "Should not be muted in remote frame"_s);

    [webView _setPageMuted:_WKMediaAudioMuted];
    [webView _setMediaVolumeForTesting:0.125f];

    expectMuted(true, nil, "Should be muted in main frame"_s);
    expectMediaVolume(0.125f, nil, "Should set volume in main frame"_s);
    expectMuted(true, [webView firstChildFrame], "Should be muted in remote frame"_s);
    expectMediaVolume(0.125f, nil, "Should set volume in remote frame"_s);

    auto addFrameToBody = @""
        "return new Promise((resolve, reject) => {"
        "    let frame = document.createElement('iframe');"
        "    frame.onload = () => resolve(true);"
        "    frame.setAttribute('src', 'https://webkit.org/subframe');"
        "    document.body.appendChild(frame);"
        "})";
    __block RetainPtr<NSError> error;
    __block bool done = false;
    [webView callAsyncJavaScript:addFrameToBody arguments:nil inFrame:nil inContentWorld:WKContentWorld.pageWorld completionHandler:^(id result, NSError *callError) {
        error = callError;
        done = true;
    }];
    Util::run(&done);
    EXPECT_FALSE(!!error) << "Failed to add iframe: " << [error description].UTF8String;

    callMethodOnFirstVideoElementInFrame(webView.get(), @"play", [webView secondChildFrame]);
    expectMuted(true, [webView secondChildFrame], "Should be muted in newly created remote frame"_s);
    expectMediaVolume(0.125f, [webView secondChildFrame], "Should initialize newly created remote frame with previously set media volume"_s);
}

} // namespace TestWebKitAPI

#if ENABLE(MEDIA_STREAM)
namespace TestWebKitAPI {

TEST(SiteIsolation, StopsMediaCaptureInRemoteFrame)
{
    auto mainFrameHTML = "<video id='video' controlsplaysinline autoplay></video>"
        "<script>var didStartStream = new Promise(resolve => { video.onplay = resolve; })</script>"
        "<script>var didEndStream = new Promise(resolve => { video.onended = resolve; })</script>"
        "<iframe allow='camera *' src='https://webkit.org/subframe'></iframe>"_s;
    auto subFrameHTML = "<video id='video' controlsplaysinline autoplay></video>"
        "<script>var didStartStream = new Promise(resolve => { video.onplay = resolve; })</script>"
        "<script>var didEndStream = new Promise(resolve => { video.onended = resolve; })</script>"_s;

    HTTPServer server({
        { "/mainframe"_s, { { { "Content-Type"_s, "text/html"_s } }, mainFrameHTML } },
        { "/subframe"_s, { { { "Content-Type"_s, "text/html"_s } }, subFrameHTML } },
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr configuration = server.httpsProxyConfiguration();
    [configuration _setMediaCaptureEnabled:YES];

    RetainPtr preferences = [configuration preferences];
    [preferences _setMediaCaptureRequiresSecureConnection:NO];
    [preferences _setMockCaptureDevicesEnabled:YES];
    [preferences _setGetUserMediaRequiresFocus:NO];

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(configuration, CGRectZero, false);
    RetainPtr delegate = adoptNS([[UserMediaCaptureUIDelegate alloc] init]);
    [webView setUIDelegate:delegate.get()];

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];

    auto assertStartCaptureSucceedsInFrameWithPrompt = [&](WKFrameInfo *frame) {
        __block RetainPtr<NSError> error;
        __block bool done = false;

        NSString *source = @"return navigator.mediaDevices.getUserMedia({ audio: false, video: true }).then(stream => { video.srcObject = stream; })";
        [webView callAsyncJavaScript:source arguments:nil inFrame:frame inContentWorld:WKContentWorld.pageWorld completionHandler:^(id result, NSError *callError) {
            error = callError;
            done = true;
        }];
        TestWebKitAPI::Util::run(&done);

        ASSERT_FALSE(!!error) << "Failed to start capture: " << [error description].UTF8String;

        [delegate waitUntilPrompted];
    };

    // FIXME: the mock media stream doesn't seem to start or stop producing frames for the video
    // element in the sim. This doesn't seem to be related to site isolation.
#if PLATFORM(IOS_FAMILY_SIMULATOR)
    auto assertVideoStreamStartedOrEndedInFrame = [&](bool, WKFrameInfo*) { };
#else
    auto assertVideoStreamStartedOrEndedInFrame = [&](bool started, WKFrameInfo* frame) {
        __block RetainPtr<NSError> error;
        __block bool done = false;

        NSString *source = started ? @"return didStartStream.then(() => true)" : @"return didEndStream.then(() => true)";
        [webView callAsyncJavaScript:source arguments:nil inFrame:frame inContentWorld:WKContentWorld.pageWorld completionHandler:^(id result, NSError *callError) {
            error = callError;
            done = true;
        }];
        TestWebKitAPI::Util::run(&done);

        ASSERT_FALSE(!!error) << "Capture failed to " << (started ? "start" : "end") << " frames for video element: " << [error description].UTF8String;
    };
#endif

    auto assertVideoStreamStartedInFrame = [&](WKFrameInfo *frame) {
        assertVideoStreamStartedOrEndedInFrame(true, frame);
    };
    auto assertVideoStreamEndedInFrame = [&](WKFrameInfo *frame) {
        assertVideoStreamStartedOrEndedInFrame(false, frame);
    };

    auto assertCaptureState = [&](_WKMediaCaptureStateDeprecated expected) {
        _WKMediaCaptureStateDeprecated actual;
        TestWebKitAPI::Util::waitFor([webView, expected, &actual] {
            actual = [webView _mediaCaptureState];
            return actual == expected;
        });
        ASSERT_EQ(actual, expected);
    };

    assertStartCaptureSucceedsInFrameWithPrompt(nil);
    assertStartCaptureSucceedsInFrameWithPrompt([webView firstChildFrame]);
    assertVideoStreamStartedInFrame(nil);
    assertVideoStreamStartedInFrame([webView firstChildFrame]);
    assertCaptureState(_WKMediaCaptureStateDeprecatedActiveCamera);

    [webView _stopMediaCapture];

    assertVideoStreamEndedInFrame(nil);
    assertVideoStreamEndedInFrame([webView firstChildFrame]);
    assertCaptureState(_WKMediaCaptureStateDeprecatedNone);

    assertStartCaptureSucceedsInFrameWithPrompt([webView firstChildFrame]);
    assertStartCaptureSucceedsInFrameWithPrompt(nil);
    assertVideoStreamStartedInFrame(nil);
    assertVideoStreamStartedInFrame([webView firstChildFrame]);
    assertCaptureState(_WKMediaCaptureStateDeprecatedActiveCamera);
}

TEST(SiteIsolation, MediaCapturePermissionUsesRemoteFrameOrigin)
{
    auto mainFrameHTML = "<iframe allow='camera *' src='https://webkit.org/subframe'></iframe>"_s;
    auto subFrameHTML = "<script>"
        "async function captureVideo() {"
        "    try {"
        "        const stream = await navigator.mediaDevices.getUserMedia({ audio: false, video: true });"
        "        stream.getTracks().forEach(track => track.stop());"
        "        return 'granted';"
        "    } catch (error) {"
        "        return error.name === 'NotAllowedError' ? 'denied' : `fail (${error.name})`;"
        "    }"
        "}"
        "</script>"_s;

    HTTPServer server({
        { "/mainframe"_s, { { { "Content-Type"_s, "text/html"_s } }, mainFrameHTML } },
        { "/subframe"_s, { { { "Content-Type"_s, "text/html"_s } }, subFrameHTML } },
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr configuration = server.httpsProxyConfiguration();
    [configuration _setMediaCaptureEnabled:YES];

    RetainPtr preferences = [configuration preferences];
    [preferences _setMediaCaptureRequiresSecureConnection:NO];
    [preferences _setMockCaptureDevicesEnabled:YES];
    [preferences _setGetUserMediaRequiresFocus:NO];

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(configuration, CGRectZero, false);
    RetainPtr delegate = adoptNS([[UserMediaCaptureUIDelegate alloc] init]);
    [webView setUIDelegate:delegate.get()];

    [delegate setDecision:WKPermissionDecisionDeny forFrameHost:@"webkit.org"];

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];

    auto captureResultInFrame = [&](WKFrameInfo *frame) -> RetainPtr<NSString> {
        __block RetainPtr<NSString> result;
        __block bool done = false;
        [webView callAsyncJavaScript:@"return captureVideo()" arguments:nil inFrame:frame inContentWorld:WKContentWorld.pageWorld completionHandler:^(id value, NSError *error) {
            result = (NSString *)value;
            done = true;
        }];
        TestWebKitAPI::Util::run(&done);
        return result;
    };

    RetainPtr childFrame = [webView firstChildFrame];
    EXPECT_WK_STREQ([captureResultInFrame(childFrame.get()) UTF8String], "denied");
    EXPECT_WK_STREQ([delegate lastRequestFrameHost], "webkit.org");
}

} // namespace TestWebKitAPI

#if ENABLE(MEDIA_SESSION)
namespace TestWebKitAPI {

TEST(SiteIsolation, VoiceActivityDetectedInCrossOriginIframe)
{
    auto mainFrameHTML = "<iframe allow='microphone *' src='https://webkit.org/subframe'></iframe>"_s;
    auto subFrameHTML = "<script>"
        "window.voiceActivityCount = 0;"
        "async function startCaptureAndMute() {"
        "    window.stream = await navigator.mediaDevices.getUserMedia({ audio: true, video: false });"
        "    navigator.mediaSession.setActionHandler('voiceactivity', () => window.voiceActivityCount++);"
        "    await navigator.mediaSession.setMicrophoneActive(false);"
        "}"
        "</script>"_s;

    HTTPServer server({
        { "/mainframe"_s, { { { "Content-Type"_s, "text/html"_s } }, mainFrameHTML } },
        { "/subframe"_s, { { { "Content-Type"_s, "text/html"_s } }, subFrameHTML } },
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr configuration = server.httpsProxyConfiguration();
    [configuration _setMediaCaptureEnabled:YES];

    RetainPtr preferences = [configuration preferences];
    [preferences _setMediaCaptureRequiresSecureConnection:NO];
    [preferences _setMockCaptureDevicesEnabled:YES];
    [preferences _setGetUserMediaRequiresFocus:NO];

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(configuration, CGRectMake(0, 0, 800, 600));
    RetainPtr delegate = adoptNS([[UserMediaCaptureUIDelegate alloc] init]);
    [webView setUIDelegate:delegate.get()];

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];

    RetainPtr childFrame = [webView firstChildFrame];
    __block bool done = false;
    [webView callAsyncJavaScript:@"return startCaptureAndMute()" arguments:nil inFrame:childFrame.get() inContentWorld:WKContentWorld.pageWorld completionHandler:^(id, NSError *error) {
        EXPECT_NULL(error);
        done = true;
    }];
    TestWebKitAPI::Util::run(&done);

    EXPECT_TRUE(TestWebKitAPI::Util::waitFor([&] {
        return [[webView objectByEvaluatingJavaScript:@"window.voiceActivityCount" inFrame:childFrame.get()] intValue] > 0;
    }));
}

TEST(SiteIsolation, VoiceActivityInCrossOriginIframeContinuesAfterMainFrameStopsListening)
{
    auto captureScript = "<script>"
        "window.voiceActivityCount = 0;"
        "async function startCaptureAndListen() {"
        "    window.stream = await navigator.mediaDevices.getUserMedia({ audio: true, video: false });"
        "    navigator.mediaSession.setActionHandler('voiceactivity', () => window.voiceActivityCount++);"
        "}"
        "</script>"_s;
    auto mainFrameHTML = makeString(captureScript, "<iframe allow='microphone *' src='https://webkit.org/subframe'></iframe>"_s);

    HTTPServer server({
        { "/mainframe"_s, { { { "Content-Type"_s, "text/html"_s } }, mainFrameHTML } },
        { "/subframe"_s, { { { "Content-Type"_s, "text/html"_s } }, captureScript } },
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr configuration = server.httpsProxyConfiguration();
    [configuration _setMediaCaptureEnabled:YES];

    RetainPtr preferences = [configuration preferences];
    [preferences _setMediaCaptureRequiresSecureConnection:NO];
    [preferences _setMockCaptureDevicesEnabled:YES];
    [preferences _setGetUserMediaRequiresFocus:NO];

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(configuration, CGRectMake(0, 0, 800, 600));
    RetainPtr delegate = adoptNS([[UserMediaCaptureUIDelegate alloc] init]);
    [webView setUIDelegate:delegate.get()];

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];

    RetainPtr<WKFrameInfo> mainFrame = [webView mainFrame].info;
    RetainPtr childFrame = [webView firstChildFrame];
    auto callAsyncInFrame = [&](NSString *script, WKFrameInfo *frame) {
        __block bool done = false;
        [webView callAsyncJavaScript:script arguments:nil inFrame:frame inContentWorld:WKContentWorld.pageWorld completionHandler:^(id, NSError *error) {
            EXPECT_NULL(error);
            done = true;
        }];
        TestWebKitAPI::Util::run(&done);
    };
    auto childVoiceActivityCount = [&] {
        return [[webView objectByEvaluatingJavaScript:@"window.voiceActivityCount" inFrame:childFrame.get()] intValue];
    };

    callAsyncInFrame(@"return startCaptureAndListen()", mainFrame.get());
    callAsyncInFrame(@"return startCaptureAndListen()", childFrame.get());
    callAsyncInFrame(@"return navigator.mediaSession.setMicrophoneActive(false)", mainFrame.get());
    callAsyncInFrame(@"return navigator.mediaSession.setMicrophoneActive(false)", childFrame.get());

    EXPECT_TRUE(TestWebKitAPI::Util::waitFor([&] {
        return childVoiceActivityCount() > 0;
    }));

    callAsyncInFrame(@"navigator.mediaSession.setActionHandler('voiceactivity', null)", mainFrame.get());
    callAsyncInFrame(@"await new Promise(resolve => { addEventListener('message', resolve, { once: true }); postMessage('flush', '*'); });"
        "window.voiceActivityCount = 0;", childFrame.get());

    EXPECT_TRUE(TestWebKitAPI::Util::waitFor([&] {
        return childVoiceActivityCount() > 0;
    }));
}

TEST(SiteIsolation, VoiceActivityInMainFrameContinuesAfterCrossOriginIframeStopsListening)
{
    auto captureScript = "<script>"
        "window.voiceActivityCount = 0;"
        "async function startCaptureAndListen() {"
        "    window.stream = await navigator.mediaDevices.getUserMedia({ audio: true, video: false });"
        "    navigator.mediaSession.setActionHandler('voiceactivity', () => window.voiceActivityCount++);"
        "}"
        "</script>"_s;
    auto mainFrameHTML = makeString(captureScript, "<iframe allow='microphone *' src='https://webkit.org/subframe'></iframe>"_s);

    HTTPServer server({
        { "/mainframe"_s, { { { "Content-Type"_s, "text/html"_s } }, mainFrameHTML } },
        { "/subframe"_s, { { { "Content-Type"_s, "text/html"_s } }, captureScript } },
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr configuration = server.httpsProxyConfiguration();
    [configuration _setMediaCaptureEnabled:YES];

    RetainPtr preferences = [configuration preferences];
    [preferences _setMediaCaptureRequiresSecureConnection:NO];
    [preferences _setMockCaptureDevicesEnabled:YES];
    [preferences _setGetUserMediaRequiresFocus:NO];

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(configuration, CGRectMake(0, 0, 800, 600));
    RetainPtr delegate = adoptNS([[UserMediaCaptureUIDelegate alloc] init]);
    [webView setUIDelegate:delegate.get()];

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];

    RetainPtr<WKFrameInfo> mainFrame = [webView mainFrame].info;
    RetainPtr childFrame = [webView firstChildFrame];
    auto callAsyncInFrame = [&](NSString *script, WKFrameInfo *frame) {
        __block bool done = false;
        [webView callAsyncJavaScript:script arguments:nil inFrame:frame inContentWorld:WKContentWorld.pageWorld completionHandler:^(id, NSError *error) {
            EXPECT_NULL(error);
            done = true;
        }];
        TestWebKitAPI::Util::run(&done);
    };
    auto mainFrameVoiceActivityCount = [&] {
        return [[webView objectByEvaluatingJavaScript:@"window.voiceActivityCount" inFrame:mainFrame.get()] intValue];
    };

    callAsyncInFrame(@"return startCaptureAndListen()", mainFrame.get());
    callAsyncInFrame(@"return startCaptureAndListen()", childFrame.get());
    callAsyncInFrame(@"return navigator.mediaSession.setMicrophoneActive(false)", mainFrame.get());
    callAsyncInFrame(@"return navigator.mediaSession.setMicrophoneActive(false)", childFrame.get());

    EXPECT_TRUE(TestWebKitAPI::Util::waitFor([&] {
        return mainFrameVoiceActivityCount() > 0;
    }));

    callAsyncInFrame(@"navigator.mediaSession.setActionHandler('voiceactivity', null)", childFrame.get());
    callAsyncInFrame(@"await new Promise(resolve => { addEventListener('message', resolve, { once: true }); postMessage('flush', '*'); });"
        "window.voiceActivityCount = 0;", mainFrame.get());

    EXPECT_TRUE(TestWebKitAPI::Util::waitFor([&] {
        return mainFrameVoiceActivityCount() > 0;
    }));
}

} // namespace TestWebKitAPI
#endif
#endif
#if ENABLE(ENCRYPTED_MEDIA)
namespace TestWebKitAPI {

TEST(SiteIsolation, RequestMediaKeySystemAccessInCrossSiteIframe)
{
    HTTPServer server({
        { "/mainframe"_s, { "<iframe src='https://b.com/subframe'></iframe>"_s } },
        { "/subframe"_s, { "<!DOCTYPE html>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server);
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://a.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];

    RetainPtr childFrame = [webView firstChildFrame];
    auto requestAccess = [&] {
        return [webView objectByCallingAsyncFunction:@"return navigator.requestMediaKeySystemAccess('org.w3.clearkey', [{ initDataTypes: ['cenc'], videoCapabilities: [{ contentType: 'video/mp4; codecs=\"avc1.64001F\"' }] }]).then(() => 'granted', (error) => error.name)" withArguments:@{ } inFrame:childFrame.get() inContentWorld:WKContentWorld.pageWorld];
    };

    EXPECT_WK_STREQ(requestAccess(), "granted");

    WKPageUIClientV16 uiClient;
    zeroBytes(uiClient);
    uiClient.base.version = 16;
    uiClient.decidePolicyForMediaKeySystemPermissionRequest = [](WKPageRef, WKSecurityOriginRef, WKStringRef, WKMediaKeySystemPermissionCallbackRef callback) {
        WKMediaKeySystemPermissionCallbackComplete(callback, false);
    };
    WKPageSetPageUIClient([webView _pageForTesting], &uiClient.base);
    EXPECT_WK_STREQ(requestAccess(), "NotSupportedError");
}

} // namespace TestWebKitAPI
#endif

namespace TestWebKitAPI {

TEST(SiteIsolation, AutoplayPolicyInRemoteFrameFollowsMainFrame)
{
    auto mainFrameHTML = "<script>"
        "window.onmessage = (event) => window.webkit.messageHandlers.testHandler.postMessage('iframe:' + event.data);"
        "function playMainVideo() {"
        "    var video = document.getElementById('video');"
        "    video.addEventListener('play', () => window.webkit.messageHandlers.testHandler.postMessage('main:autoplayed'));"
        "    video.play().catch((error) => { if (error.name === 'NotAllowedError') window.webkit.messageHandlers.testHandler.postMessage('main:did-not-play'); });"
        "}"
        "</script>"
        "<body onload='playMainVideo()'>"
        "<video id='video' webkit-playsinline src='/video-with-audio.mp4'></video>"
        "<iframe src='https://webkit.org/subframe'></iframe>"
        "</body>"_s;
    auto subFrameHTML = "<script>"
        "function playSubframeVideo() {"
        "    var video = document.getElementById('video');"
        "    video.addEventListener('play', () => window.parent.postMessage('autoplayed', '*'));"
        "    video.play().catch((error) => { if (error.name === 'NotAllowedError') window.parent.postMessage('did-not-play', '*'); });"
        "}"
        "</script>"
        "<body onload='playSubframeVideo()'>"
        "<video id='video' webkit-playsinline src='/video-with-audio.mp4'></video>"
        "</body>"_s;

    RetainPtr videoData = [NSData dataWithContentsOfFile:[NSBundle.test_resourcesBundle pathForResource:@"video-with-audio" ofType:@"mp4"] options:0 error:NULL];

    HTTPServer server({
        { "/mainframe"_s, { { { "Content-Type"_s, "text/html"_s } }, mainFrameHTML } },
        { "/subframe"_s, { { { "Content-Type"_s, "text/html"_s } }, subFrameHTML } },
        { "/video-with-audio.mp4"_s, { videoData.get() } },
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr configuration = server.httpsProxyConfiguration();
#if PLATFORM(IOS_FAMILY)
    [configuration setAllowsInlineMediaPlayback:YES];
    [configuration _setInlineMediaPlaybackRequiresPlaysInlineAttribute:NO];
#endif

    __block _WKWebsiteAutoplayPolicy mainFramePolicy = _WKWebsiteAutoplayPolicyDeny;
    __block _WKWebsiteAutoplayPolicy subframePolicy = _WKWebsiteAutoplayPolicyAllow;

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(configuration);
    [navigationDelegate setDecidePolicyForNavigationActionWithPreferences:^(WKNavigationAction *action, WKWebpagePreferences *preferences, void (^completionHandler)(WKNavigationActionPolicy, WKWebpagePreferences *)) {
        [preferences _setAutoplayPolicy:[action.request.URL.host isEqualToString:@"webkit.org"] ? subframePolicy : mainFramePolicy];
        completionHandler(WKNavigationActionPolicyAllow, preferences);
    }];

    RetainPtr<NSMutableSet<NSString *>> received = adoptNS([[NSMutableSet alloc] init]);
    [webView performAfterReceivingAnyMessage:^(NSString *message) {
        [received addObject:message];
    }];
    auto waitForBoth = [&](NSString *mainResult, NSString *iframeResult) {
        while (![received containsObject:mainResult] || ![received containsObject:iframeResult])
            TestWebKitAPI::Util::spinRunLoop(10);
    };

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/mainframe"]]];
    waitForBoth(@"main:did-not-play", @"iframe:did-not-play");

    mainFramePolicy = _WKWebsiteAutoplayPolicyAllow;
    subframePolicy = _WKWebsiteAutoplayPolicyDeny;
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/mainframe"]]];
    waitForBoth(@"main:autoplayed", @"iframe:autoplayed");
}

} // namespace TestWebKitAPI

#if PLATFORM(MAC)
namespace TestWebKitAPI {

TEST(SiteIsolation, RemoteFrameMediaInheritsUserGestureFromMainFrame)
{
    auto mainFrameHTML = "<script>"
        "window.onmessage = (event) => window.webkit.messageHandlers.testHandler.postMessage(event.data);"
        "function playSubframeVideo() { document.querySelector('iframe').contentWindow.postMessage('play', '*'); }"
        "</script>"
        "<iframe src='https://webkit.org/subframe'></iframe>"_s;
    auto subFrameHTML = "<script>"
        "window.onmessage = () => {"
        "    var video = document.getElementById('video');"
        "    video.addEventListener('play', () => window.parent.postMessage('played', '*'), { once: true });"
        "    video.play().catch((error) => window.parent.postMessage(error.name, '*'));"
        "};"
        "</script>"
        "<video id='video' webkit-playsinline preload='auto' src='/video-with-audio.mp4'"
        "    onloadeddata='window.parent.postMessage(\"loaded\", \"*\")' onerror='window.parent.postMessage(\"error\", \"*\")'></video>"_s;

    RetainPtr videoData = [NSData dataWithContentsOfFile:[NSBundle.test_resourcesBundle pathForResource:@"video-with-audio" ofType:@"mp4"] options:0 error:NULL];

    HTTPServer server({
        { "/mainframe"_s, { { { "Content-Type"_s, "text/html"_s } }, mainFrameHTML } },
        { "/subframe"_s, { { { "Content-Type"_s, "text/html"_s } }, subFrameHTML } },
        { "/video-with-audio.mp4"_s, { videoData.get() } },
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr configuration = server.httpsProxyConfiguration();
    WKPreferencesSetMediaUserGestureInheritsFromDocument((__bridge WKPreferencesRef)[configuration preferences], true);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(configuration, CGRectMake(0, 0, 800, 600));
    [navigationDelegate setDecidePolicyForNavigationActionWithPreferences:^(WKNavigationAction *, WKWebpagePreferences *preferences, void (^completionHandler)(WKNavigationActionPolicy, WKWebpagePreferences *)) {
        [preferences _setAutoplayPolicy:_WKWebsiteAutoplayPolicyAllowWithoutSound];
        completionHandler(WKNavigationActionPolicyAllow, preferences);
    }];

    __block RetainPtr<NSString> lastMessage;
    [webView performAfterReceivingAnyMessage:^(NSString *message) {
        lastMessage = message;
    }];
    auto waitForMessage = ^{
        while (!lastMessage)
            Util::spinRunLoop();
        return std::exchange(lastMessage, nil);
    };
    auto playSubframeVideo = [&] {
        [webView _evaluateJavaScriptWithoutUserGesture:@"playSubframeVideo()" completionHandler:nil];
        return waitForMessage();
    };

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/mainframe"]]];
    EXPECT_WK_STREQ(waitForMessage().get(), "loaded");
    EXPECT_NE([webView mainFrame].info._processIdentifier, [webView firstChildFrame]._processIdentifier);

    EXPECT_WK_STREQ(playSubframeVideo().get(), "NotAllowedError");

    CGPoint outsideSubframe = [webView convertPoint:CGPointMake(400, 400) toView:nil];
    [webView mouseDownAtPoint:outsideSubframe simulatePressure:NO];
    [webView mouseUpAtPoint:outsideSubframe];

    EXPECT_WK_STREQ(playSubframeVideo().get(), "played");
}

} // namespace TestWebKitAPI
#endif

namespace TestWebKitAPI {

TEST(SiteIsolation, CreateWebArchive)
{
    HTTPServer server({
        { "/mainframe"_s, { "<div>mainframe content</div><iframe src='https://apple.com/iframe'></iframe>"_s } },
        { "/iframe"_s, { "<div>iframe content</div>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto webViewAndDelegates = makeSiteIsolatedWebViewAndDelegates(server);
    RetainPtr webView = webViewAndDelegates.webView;
    RetainPtr navigationDelegate = webViewAndDelegates.navigationDelegate;
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];

    static bool done = false;
    [webView createWebArchiveDataWithCompletionHandler:^(NSData *result, NSError *error) {
        EXPECT_NULL(error);
        EXPECT_NOT_NULL(result);
        NSDictionary* actualDictionary = [NSPropertyListSerialization propertyListWithData:result options:0 format:nil error:nil];
        EXPECT_NOT_NULL(actualDictionary);
        NSDictionary *expectedDictionary = @{
            @"WebMainResource" : @{
                @"WebResourceData" : [@"<html><head></head><body><div>mainframe content</div><iframe src=\"https://apple.com/iframe\"></iframe></body></html>" dataUsingEncoding:NSUTF8StringEncoding],
                @"WebResourceFrameName" : @"",
                @"WebResourceMIMEType" : @"text/html",
                @"WebResourceTextEncodingName" : @"UTF-8",
                @"WebResourceURL" : @"https://example.com/mainframe"
            },
            @"WebSubframeArchives" : @[ @{
                @"WebMainResource" : @{
                    @"WebResourceData" : [@"<html><head></head><body><div>iframe content</div></body></html>" dataUsingEncoding:NSUTF8StringEncoding],
                    @"WebResourceFrameName" : @"<!--frame1-->",
                    @"WebResourceMIMEType" : @"text/html",
                    @"WebResourceTextEncodingName" : @"UTF-8",
                    @"WebResourceURL" : @"https://apple.com/iframe"
                }
            } ],
        };
        EXPECT_TRUE([expectedDictionary isEqualToDictionary:actualDictionary]);
        done = true;
    }];
    Util::run(&done);
    done = false;
}

TEST(SiteIsolation, CreateWebArchiveNestedFrame)
{
    HTTPServer server({
        { "/mainframe"_s, { "<iframe src='https://domain2.com/subframe'></iframe>"_s } },
        { "/subframe"_s, { "<iframe src='https://domain3.com/nestedframe'></iframe>"_s } },
        { "/nestedframe"_s, { "<p>hello</p>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server);
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://domain1.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];

    static bool done = false;
    [webView createWebArchiveDataWithCompletionHandler:^(NSData *result, NSError *error) {
        EXPECT_NULL(error);
        EXPECT_NOT_NULL(result);
        NSDictionary* actualDictionary = [NSPropertyListSerialization propertyListWithData:result options:0 format:nil error:nil];
        EXPECT_NOT_NULL(actualDictionary);
        NSDictionary *expectedDictionary = @{
            @"WebMainResource" : @{
                @"WebResourceData" : [@"<html><head></head><body><iframe src=\"https://domain2.com/subframe\"></iframe></body></html>" dataUsingEncoding:NSUTF8StringEncoding],
                @"WebResourceFrameName" : @"",
                @"WebResourceMIMEType" : @"text/html",
                @"WebResourceTextEncodingName" : @"UTF-8",
                @"WebResourceURL" : @"https://domain1.com/mainframe"
            },
            @"WebSubframeArchives" : @[ @{
                @"WebMainResource" : @{
                    @"WebResourceData" : [@"<html><head></head><body><iframe src=\"https://domain3.com/nestedframe\"></iframe></body></html>" dataUsingEncoding:NSUTF8StringEncoding],
                    @"WebResourceFrameName" : @"<!--frame1-->",
                    @"WebResourceMIMEType" : @"text/html",
                    @"WebResourceTextEncodingName" : @"UTF-8",
                    @"WebResourceURL" : @"https://domain2.com/subframe"
                },
                @"WebSubframeArchives" : @[ @{
                    @"WebMainResource" : @{
                        @"WebResourceData" : [@"<html><head></head><body><p>hello</p></body></html>" dataUsingEncoding:NSUTF8StringEncoding],
                        @"WebResourceFrameName" : @"<!--frame2-->",
                        @"WebResourceMIMEType" : @"text/html",
                        @"WebResourceTextEncodingName" : @"UTF-8",
                        @"WebResourceURL" : @"https://domain3.com/nestedframe"
                    }
                } ]
            } ],
        };
        EXPECT_TRUE([expectedDictionary isEqualToDictionary:actualDictionary]);
        done = true;
    }];
    Util::run(&done);
    done = false;
}

TEST(SiteIsolation, CreateWebArchiveForFrame)
{
    HTTPServer server({
        { "/mainframe"_s, { "<div>mainframe content</div><iframe src='https://apple.com/iframe'></iframe>"_s } },
        { "/iframe"_s, { "<div>iframe content</div>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto webViewAndDelegates = makeSiteIsolatedWebViewAndDelegates(server);
    RetainPtr webView = webViewAndDelegates.webView;
    RetainPtr navigationDelegate = webViewAndDelegates.navigationDelegate;
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];

    static bool done = false;
    __block RetainPtr<NSArray<_WKFrameTreeNode *>> childFrames;
    [webView _frames:^(_WKFrameTreeNode *result) {
        EXPECT_NOT_NULL(result);
        EXPECT_NOT_NULL(result.childFrames);
        childFrames = result.childFrames;
        done = true;
    }];
    Util::run(&done);
    done = false;

    EXPECT_EQ([childFrames count], 1u);
    [webView _createWebArchiveForFrame:childFrames.get().firstObject.info completionHandler:^(NSData *result, NSError *error) {
        EXPECT_NULL(error);
        EXPECT_NOT_NULL(result);
        NSDictionary* actualDictionary = [NSPropertyListSerialization propertyListWithData:result options:0 format:nil error:nil];
        EXPECT_NOT_NULL(actualDictionary);
        NSDictionary *expectedDictionary = @{
            @"WebMainResource" : @{
                @"WebResourceData" : [@"<html><head></head><body><div>iframe content</div></body></html>" dataUsingEncoding:NSUTF8StringEncoding],
                @"WebResourceFrameName" : @"<!--frame1-->",
                @"WebResourceMIMEType" : @"text/html",
                @"WebResourceTextEncodingName" : @"UTF-8",
                @"WebResourceURL" : @"https://apple.com/iframe"
            },
        };
        EXPECT_TRUE([expectedDictionary isEqualToDictionary:actualDictionary]);
        done = true;
    }];
    Util::run(&done);
    done = false;
}

TEST(SiteIsolation, CreateWebArchiveForFrames)
{
    HTTPServer server({
        { "/mainframe"_s, { "<div>mainframe content</div><iframe src='https://apple.com/iframe'></iframe><iframe src='https://example.com/iframe'></iframe>"_s } },
        { "/iframe"_s, { "<div>iframe content</div>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto webViewAndDelegates = makeSiteIsolatedWebViewAndDelegates(server);
    RetainPtr webView = webViewAndDelegates.webView;
    RetainPtr navigationDelegate = webViewAndDelegates.navigationDelegate;
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];

    static bool done = false;
    __block RetainPtr<NSMutableArray<WKFrameInfo *>> frames;
    [webView _frames:^(_WKFrameTreeNode *rootFrame) {
        frames = adoptNS([[NSMutableArray alloc] init]);
        EXPECT_NOT_NULL(rootFrame);
        // Include main frame.
        [frames addObject:rootFrame.info];

        EXPECT_EQ([rootFrame.childFrames count], 2u);
        for (_WKFrameTreeNode *frame in rootFrame.childFrames) {
            if (!frame || !frame.info || !frame.info.securityOrigin || !frame.info.securityOrigin.host)
                continue;
            // Include frames that load example.com.
            if ([frame.info.securityOrigin.host containsString:@"example.com"])
                [frames addObject:frame.info];
        }
        done = true;
    }];
    Util::run(&done);
    done = false;

    EXPECT_EQ([frames count], 2u);
    [webView _createWebArchiveForFrames:[frames copy] rootFrame:frames.get().firstObject completionHandler:^(NSData *result, NSError *error) {
        EXPECT_NULL(error);
        EXPECT_NOT_NULL(result);
        NSDictionary* actualDictionary = [NSPropertyListSerialization propertyListWithData:result options:0 format:nil error:nil];
        EXPECT_NOT_NULL(actualDictionary);
        NSDictionary *expectedDictionary = @{
            @"WebMainResource" : @{
                @"WebResourceData" : [@"<html><head></head><body><div>mainframe content</div><iframe src=\"https://apple.com/iframe\"></iframe><iframe src=\"https://example.com/iframe\"></iframe></body></html>" dataUsingEncoding:NSUTF8StringEncoding],
                @"WebResourceFrameName" : @"",
                @"WebResourceMIMEType" : @"text/html",
                @"WebResourceTextEncodingName" : @"UTF-8",
                @"WebResourceURL" : @"https://example.com/mainframe"
            },
            @"WebSubframeArchives" : @[ @{
                @"WebMainResource" : @{
                    @"WebResourceData" : [@"<html><head></head><body><div>iframe content</div></body></html>" dataUsingEncoding:NSUTF8StringEncoding],
                    @"WebResourceFrameName" : @"<!--frame2-->",
                    @"WebResourceMIMEType" : @"text/html",
                    @"WebResourceTextEncodingName" : @"UTF-8",
                    @"WebResourceURL" : @"https://example.com/iframe"
                }
            } ],
        };
        EXPECT_TRUE([expectedDictionary isEqualToDictionary:actualDictionary]);
        done = true;
    }];
    Util::run(&done);
    done = false;
}

static void validateWebArchiveMainResource(NSDictionary *actualResource, NSDictionary *expectedResource)
{
    if (!actualResource)
        return;

    for (id key in expectedResource) {
        NSString *actualValue = [actualResource objectForKey:key];
        if (!actualValue)
            actualValue = @"NULL";
        EXPECT_WK_STREQ([actualValue UTF8String], [[expectedResource objectForKey:key] UTF8String]);
    }
}

TEST(SiteIsolation, CreateWebArchiveForCopy)
{
    static constexpr auto mainframeBytes = R"TESTRESOURCE(
    <!DOCTYPE html>
    mainframecontent
    <iframe id='subframe' src='https://example2.com/subframe'></iframe>
    <script>
        function alertSubframe() { document.getElementById('subframe').contentWindow.postMessage('alert', '*'); }
    </script>
    )TESTRESOURCE"_s;

    static constexpr auto subframeBytes = R"TESTRESOURCE(
    <!DOCTYPE html>
    subframecontent
    <script>
        window.addEventListener('message', function(event) { 
            alert('hi');
        });
    </script>
    )TESTRESOURCE"_s;

    HTTPServer server({
        { "/mainframe"_s, { mainframeBytes } },
        { "/subframe"_s, { subframeBytes } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto webViewAndDelegates = makeSiteIsolatedWebViewAndDelegates(server);
    RetainPtr webView = webViewAndDelegates.webView;
    RetainPtr navigationDelegate = webViewAndDelegates.navigationDelegate;
    RetainPtr uiDelegate = webViewAndDelegates.uiDelegate;
    static bool alerted = false;
    uiDelegate.get().runJavaScriptAlertPanelWithMessage = ^(WKWebView *, NSString *message, WKFrameInfo *, void (^completionHandler)(void)) {
        alerted = true;
        completionHandler();
    };

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];

    [webView stringByEvaluatingJavaScript:@"getSelection().selectAllChildren(document.body)"];
    [webView waitForNextPresentationUpdate];

    [webView copy:nil];

    // Ensure there is enough time to collect webarchive from subframe process.
    [webView evaluateJavaScript:@"alertSubframe()" completionHandler:nil];
    Util::run(&alerted);

#if PLATFORM(IOS_FAMILY)
    RetainPtr archiveData = [UIPasteboard.generalPasteboard dataForPasteboardType:UTTypeWebArchive.identifier];
#else
    RetainPtr archiveData = [NSPasteboard.generalPasteboard dataForType:UTTypeWebArchive.identifier];
#endif
    NSDictionary* expectedMainFrameResource = @{
        @"WebResourceFrameName" : @"",
        @"WebResourceMIMEType" : @"text/html",
        @"WebResourceTextEncodingName" : @"UTF-8",
        @"WebResourceURL" : @"https://example.com/mainframe"
    };
    NSDictionary* expectedSubframeResource = @{
        @"WebResourceFrameName" : @"<!--frame1-->",
        @"WebResourceMIMEType" : @"text/html",
        @"WebResourceTextEncodingName" : @"UTF-8",
        @"WebResourceURL" : @"https://example2.com/subframe"
    };
    NSDictionary* actualMainframeArchive = [NSPropertyListSerialization propertyListWithData:archiveData.get() options:0 format:nil error:nil];
    EXPECT_NOT_NULL(actualMainframeArchive);
    validateWebArchiveMainResource([actualMainframeArchive objectForKey:@"WebMainResource"], expectedMainFrameResource);
    NSArray *subframeArchives = [actualMainframeArchive objectForKey:@"WebSubframeArchives"];
    EXPECT_NOT_NULL(subframeArchives);
    EXPECT_EQ(subframeArchives.count, 1u);
    validateWebArchiveMainResource([subframeArchives.firstObject objectForKey:@"WebMainResource"], expectedSubframeResource);
}

TEST(SiteIsolation, CreateWebArchiveNestedFrameForCopy)
{
    static constexpr auto mainframeBytes = R"TESTRESOURCE(
    <!DOCTYPE html>
    mainframecontent
    <iframe id='subframe' src='https://example2.com/subframe'></iframe>
    <script>
        function alertSubframe() { document.getElementById('subframe').contentWindow.postMessage('alert', '*'); }
    </script>
    )TESTRESOURCE"_s;

    static constexpr auto subframeBytes = R"TESTRESOURCE(
    <!DOCTYPE html>
    subframecontent
    <iframe src='https://example.com/nestedframe'></iframe>
    <script>
        window.addEventListener('message', function(event) { 
            alert('hi');
        });
    </script>
    )TESTRESOURCE"_s;

    HTTPServer server({
        { "/mainframe"_s, { mainframeBytes } },
        { "/subframe"_s, { subframeBytes } },
        { "/nestedframe"_s, { "nestedframecontent"_s } },
    }, HTTPServer::Protocol::HttpsProxy);

    auto webViewAndDelegates = makeSiteIsolatedWebViewAndDelegates(server);
    RetainPtr webView = webViewAndDelegates.webView;
    RetainPtr navigationDelegate = webViewAndDelegates.navigationDelegate;
    RetainPtr uiDelegate = webViewAndDelegates.uiDelegate;
    static bool alerted = false;
    uiDelegate.get().runJavaScriptAlertPanelWithMessage = ^(WKWebView *, NSString *message, WKFrameInfo *, void (^completionHandler)(void)) {
        alerted = true;
        completionHandler();
    };

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];

    [webView stringByEvaluatingJavaScript:@"getSelection().selectAllChildren(document.body)"];
    [webView waitForNextPresentationUpdate];

    [webView copy:nil];

    // Ensure there is enough time to collect webarchive from subframe process.
    [webView evaluateJavaScript:@"alertSubframe()" completionHandler:nil];
    Util::run(&alerted);

#if PLATFORM(IOS_FAMILY)
    RetainPtr archiveData = [UIPasteboard.generalPasteboard dataForPasteboardType:UTTypeWebArchive.identifier];
#else
    RetainPtr archiveData = [NSPasteboard.generalPasteboard dataForType:UTTypeWebArchive.identifier];
#endif
    NSDictionary* expectedMainFrameResource = @{
        @"WebResourceFrameName" : @"",
        @"WebResourceMIMEType" : @"text/html",
        @"WebResourceTextEncodingName" : @"UTF-8",
        @"WebResourceURL" : @"https://example.com/mainframe"
    };
    NSDictionary* expectedSubframeResource = @{
        @"WebResourceFrameName" : @"<!--frame1-->",
        @"WebResourceMIMEType" : @"text/html",
        @"WebResourceTextEncodingName" : @"UTF-8",
        @"WebResourceURL" : @"https://example2.com/subframe"
    };
    NSDictionary* expectedNestedFrameResource = @{
        @"WebResourceFrameName" : @"<!--frame2-->",
        @"WebResourceMIMEType" : @"text/plain",
        @"WebResourceTextEncodingName" : @"UTF-8",
        @"WebResourceURL" : @"https://example.com/nestedframe"
    };
    NSDictionary* actualMainframeArchive = [NSPropertyListSerialization propertyListWithData:archiveData.get() options:0 format:nil error:nil];
    EXPECT_NOT_NULL(actualMainframeArchive);
    validateWebArchiveMainResource([actualMainframeArchive objectForKey:@"WebMainResource"], expectedMainFrameResource);
    NSArray *actualSubframeArchives = [actualMainframeArchive objectForKey:@"WebSubframeArchives"];
    EXPECT_NOT_NULL(actualSubframeArchives);
    EXPECT_EQ(actualSubframeArchives.count, 1u);
    NSDictionary* actualSubframeArchive = actualSubframeArchives.firstObject;
    validateWebArchiveMainResource([actualSubframeArchive objectForKey:@"WebMainResource"], expectedSubframeResource);
    NSArray *actualNestedFrameArchives = [actualSubframeArchive objectForKey:@"WebSubframeArchives"];
    EXPECT_NOT_NULL(actualNestedFrameArchives);
    EXPECT_EQ(actualNestedFrameArchives.count, 1u);
    validateWebArchiveMainResource([actualNestedFrameArchives.firstObject objectForKey:@"WebMainResource"], expectedNestedFrameResource);
}

static void runArchiveWithConfigurationCrossSiteIframeTest(bool siteIsolationEnabled)
{
    HTTPServer server({
        { "/mainframe"_s, { "<div>mainframe content</div><iframe src='https://webkit.org/iframe'></iframe>"_s } },
        { "/iframe"_s, { { { "Content-Type"_s, "text/html"_s } }, "<link rel='stylesheet' href='style.css'><div>iframe content</div>"_s } },
        { "/style.css"_s, { { { "Content-Type"_s, "text/css"_s } }, "div { color: green; }"_s } },
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server.httpsProxyConfiguration(), CGRectZero, siteIsolationEnabled);
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];

    RetainPtr directoryURL = [NSURL fileURLWithPath:[NSTemporaryDirectory() stringByAppendingPathComponent:NSUUID.UUID.UUIDString] isDirectory:YES];
    RetainPtr archiveConfiguration = adoptNS([[_WKArchiveConfiguration alloc] init]);
    [archiveConfiguration setDirectory:directoryURL.get()];
    [archiveConfiguration setSuggestedFileName:@"host"];
    [archiveConfiguration setOriginalURLsFileName:@"originalURLs.json"];

    __block bool saved = false;
    __block RetainPtr<NSError> saveError;
    [webView _archiveWithConfiguration:archiveConfiguration.get() completionHandler:^(NSError *error) {
        saveError = error;
        saved = true;
    }];
    Util::run(&saved);
    EXPECT_NULL(saveError.get());

    RetainPtr mainResource = [NSString stringWithContentsOfURL:[directoryURL URLByAppendingPathComponent:@"host.html"] encoding:NSUTF8StringEncoding error:nil];
    EXPECT_TRUE([mainResource containsString:@"mainframe content"]);
    EXPECT_FALSE([mainResource containsString:@"https://webkit.org/iframe"]);

    RetainPtr originalURLsData = [NSData dataWithContentsOfURL:[directoryURL URLByAppendingPathComponent:@"originalURLs.json"]];
    ASSERT_NOT_NULL(originalURLsData.get());
    RetainPtr<NSDictionary<NSString *, NSString *>> originalURLs = [NSJSONSerialization JSONObjectWithData:originalURLsData.get() options:0 error:nil];
    EXPECT_EQ([originalURLs count], 3u);
    EXPECT_WK_STREQ([originalURLs objectForKey:@"host.html"], "https://example.com/mainframe");
    EXPECT_WK_STREQ([originalURLs objectForKey:@"host_files/style.css"], "https://webkit.org/style.css");

    RetainPtr<NSString> iframeResourcePath;
    for (NSString *path in originalURLs.get()) {
        if ([path hasPrefix:@"host_files/frame_"])
            iframeResourcePath = path;
    }
    ASSERT_NOT_NULL(iframeResourcePath.get());
    EXPECT_WK_STREQ([originalURLs objectForKey:iframeResourcePath.get()], "https://webkit.org/iframe");
    EXPECT_TRUE([mainResource containsString:iframeResourcePath.get()]);

    RetainPtr iframeResource = [NSString stringWithContentsOfURL:[directoryURL URLByAppendingPathComponent:iframeResourcePath.get()] encoding:NSUTF8StringEncoding error:nil];
    EXPECT_TRUE([iframeResource containsString:@"iframe content"]);
    EXPECT_TRUE([iframeResource containsString:@"href=\"style.css\""]);
    EXPECT_TRUE([[NSFileManager defaultManager] fileExistsAtPath:[directoryURL URLByAppendingPathComponent:@"host_files/style.css"].path]);

    [[NSFileManager defaultManager] removeItemAtURL:directoryURL.get() error:nil];
}

TEST(SiteIsolation, ArchiveWithConfigurationCrossSiteIframe)
{
    runArchiveWithConfigurationCrossSiteIframeTest(false);
    runArchiveWithConfigurationCrossSiteIframeTest(true);
}

TEST(SiteIsolation, LoadWebArchive)
{
    RetainPtr<NSURL> archiveURL = [NSBundle.test_resourcesBundle URLForResource:@"SiteIsolationLoadWebArchive" withExtension:@"webarchive"];
    RetainPtr configuration = adoptNS([WKWebViewConfiguration new]);
    setFeatureEnabled(configuration.get(), @"SiteIsolationSharedProcessEnabled", false);
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(configuration.get(), CGRectZero, true);
    [webView loadRequest:[NSURLRequest requestWithURL:archiveURL.get()]];
    [navigationDelegate waitForDidFinishNavigation];

    checkFrameTreesInProcesses(webView.get(), {
        {
            "https://example.com"_s,
            { { "https://apple.com"_s } }
        },
    });
}

TEST(SiteIsolation, LoadWebArchiveWithSharedProcess)
{
    RetainPtr<NSURL> archiveURL = [NSBundle.test_resourcesBundle URLForResource:@"SiteIsolationLoadWebArchive" withExtension:@"webarchive"];
    RetainPtr configuration = adoptNS([WKWebViewConfiguration new]);
    setFeatureEnabled(configuration.get(), @"SiteIsolationSharedProcessEnabled", true);
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(configuration.get(), CGRectZero, true);
    [webView loadRequest:[NSURLRequest requestWithURL:archiveURL.get()]];
    [navigationDelegate waitForDidFinishNavigation];

    checkFrameTreesInProcesses(webView.get(), {
        {
            "https://example.com"_s,
            { { "https://apple.com"_s } }
        },
    });
}

TEST(SiteIsolation, LoadWebArchiveNestedFrame)
{
    RetainPtr<NSURL> archiveURL = [NSBundle.test_resourcesBundle URLForResource:@"SiteIsolationLoadWebArchiveNestedFrame" withExtension:@"webarchive"];
    RetainPtr configuration = adoptNS([WKWebViewConfiguration new]);
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(configuration.get(), CGRectZero, true);
    [webView loadRequest:[NSURLRequest requestWithURL:archiveURL.get()]];
    [navigationDelegate waitForDidFinishNavigation];

    checkFrameTreesInProcesses(webView.get(), {
        {
            "https://domain1.com"_s,
            { { "https://domain2.com"_s, { { "https://domain3.com"_s } } } }
        },
    });
}

} // namespace TestWebKitAPI

#if PLATFORM(MAC)
#if ENABLE(WIRELESS_PLAYBACK_TARGET)
namespace TestWebKitAPI {

static constexpr NSPoint airPlayPickerPointerInMainFrameView { 200, 340 };

static constexpr ASCIILiteral airPlayPickerMainframeHTML =
    "<body style='margin: 0'>"
    "<script>internals.setMockMediaPlaybackTargetPickerEnabled(true);</script>"
    "<div style='height: 200px'></div>"
    "<iframe style='display: block; margin-left: 120px; width: 320px; height: 240px; border: none;' src='https://domain2.com/subframe'></iframe>"
    "</body>"_s;

static constexpr ASCIILiteral airPlayPickerTallMainframeHTML =
    "<body style='margin: 0; height: 2000px'>"
    "<script>internals.setMockMediaPlaybackTargetPickerEnabled(true);</script>"
    "<div style='height: 600px'></div>"
    "<iframe style='display: block; margin-left: 120px; width: 320px; height: 240px; border: none;' src='https://domain2.com/subframe'></iframe>"
    "</body>"_s;

static constexpr ASCIILiteral airPlayPickerSubframeHTML =
    "<body style='margin: 0; width: 1000px; height: 1000px'>"
    "<video id='video' muted playsinline preload='auto' src='/video-with-audio.mp4'"
    " style='position: absolute; left: 60px; top: 300px; width: 200px; height: 150px'></video>"
    "<script>"
    "window.airPlayIsAvailable = false;"
    "internals.settings.setAllowsAirPlayForMediaPlayback(true);"
    "document.getElementById('video').addEventListener('webkitplaybacktargetavailabilitychanged', (event) => {"
    "    if (event.availability === 'available')"
    "        window.airPlayIsAvailable = true;"
    "}, true);"
    "</script>"
    "</body>"_s;

static NSPoint airPlayPickerAnchorInCrossSiteIframe(ASCIILiteral mainframeHTML, int mainFrameScrollY = 0, int subframeScrollX = 0, int subframeScrollY = 0)
{
    RetainPtr videoData = [NSData dataWithContentsOfFile:[NSBundle.test_resourcesBundle pathForResource:@"video-with-audio" ofType:@"mp4"] options:0 error:NULL];

    HTTPServer server({
        { "/mainframe"_s, { { { "Content-Type"_s, "text/html"_s } }, mainframeHTML } },
        { "/subframe"_s, { { { "Content-Type"_s, "text/html"_s } }, airPlayPickerSubframeHTML } },
        { "/video-with-audio.mp4"_s, { videoData.get() } },
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr configuration = [WKWebViewConfiguration _test_configurationWithTestPlugInClassName:@"WebProcessPlugInWithInternals" configureJSCForTesting:YES];
    RetainPtr storeConfiguration = adoptNS([[_WKWebsiteDataStoreConfiguration alloc] initNonPersistentConfiguration]);
    [storeConfiguration setHTTPSProxy:[NSURL URLWithString:[NSString stringWithFormat:@"https://127.0.0.1:%d/", server.port()]]];
    [configuration setWebsiteDataStore:adoptNS([[WKWebsiteDataStore alloc] _initWithConfiguration:storeConfiguration.get()]).get()];

    auto [webViewBinding, navigationDelegate] = siteIsolatedViewAndDelegate(configuration, CGRectMake(0, 0, 800, 600));
    RetainPtr webView = webViewBinding;

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://domain1.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];

    RetainPtr childFrame = [webView firstChildFrame];

    EXPECT_TRUE(Util::waitFor([&] {
        return [[webView objectByEvaluatingJavaScript:@"document.getElementById('video').readyState >= HTMLMediaElement.HAVE_METADATA" inFrame:childFrame.get()] boolValue];
    }));

    [webView objectByEvaluatingJavaScript:@"internals.setMockMediaPlaybackTargetPickerState('', 'DeviceAvailable')"];
    EXPECT_TRUE(Util::waitFor([&] {
        return [[webView objectByEvaluatingJavaScript:@"window.airPlayIsAvailable" inFrame:childFrame.get()] boolValue];
    }));

    if (mainFrameScrollY)
        scrollFrameAndWait(webView.get(), nil, 0, mainFrameScrollY);
    if (subframeScrollX || subframeScrollY)
        scrollFrameAndWait(webView.get(), childFrame.get(), subframeScrollX, subframeScrollY);

    NSPoint pointerInWindow = [webView convertPoint:airPlayPickerPointerInMainFrameView toView:nil];
    [webView mouseEnterAtPoint:pointerInWindow];
    [webView mouseMoveToPoint:pointerInWindow withFlags:0];
    [webView waitForPendingMouseEvents];

    [webView objectByEvaluatingJavaScriptWithUserGesture:@"document.getElementById('video').webkitShowPlaybackTargetPicker()" inFrame:childFrame.get()];

    NSPoint anchorInScreen = NSZeroPoint;
    EXPECT_TRUE(Util::waitFor([&] {
        RetainPtr anchor = [webView objectByCallingAsyncFunction:@"const rect = await internals.mockMediaPlaybackTargetPickerRect(); return { x: rect.x, y: rect.y };" withArguments:nil];
        anchorInScreen = NSMakePoint([[anchor objectForKey:@"x"] doubleValue], [[anchor objectForKey:@"y"] doubleValue]);
        return !NSEqualPoints(anchorInScreen, NSZeroPoint);
    }));

    NSRect anchorInWindow = [[webView window] convertRectFromScreen:NSMakeRect(anchorInScreen.x, anchorInScreen.y, 0, 0)];
    return [webView convertPoint:anchorInWindow.origin fromView:nil];
}

static void expectAnchoredAtPointer(NSPoint anchor)
{
    EXPECT_NEAR(anchor.x, airPlayPickerPointerInMainFrameView.x, 1);
    EXPECT_NEAR(anchor.y, airPlayPickerPointerInMainFrameView.y, 1);
}

TEST(SiteIsolation, AirPlayPickerLocationInCrossSiteIframe)
{
    expectAnchoredAtPointer(airPlayPickerAnchorInCrossSiteIframe(airPlayPickerMainframeHTML));
}

TEST(SiteIsolation, AirPlayPickerLocationInScrolledCrossSiteIframe)
{
    expectAnchoredAtPointer(airPlayPickerAnchorInCrossSiteIframe(airPlayPickerMainframeHTML, 0, 60, 300));
}

TEST(SiteIsolation, AirPlayPickerLocationInCrossSiteIframeWithScrolledMainFrame)
{
    expectAnchoredAtPointer(airPlayPickerAnchorInCrossSiteIframe(airPlayPickerTallMainframeHTML, 400));
}

TEST(SiteIsolation, AirPlayPickerLocationInScrolledCrossSiteIframeWithScrolledMainFrame)
{
    expectAnchoredAtPointer(airPlayPickerAnchorInCrossSiteIframe(airPlayPickerTallMainframeHTML, 400, 60, 300));
}

} // namespace TestWebKitAPI
#endif
#endif
#if PLATFORM(IOS_FAMILY)
namespace TestWebKitAPI {

static bool screenIsBeingCapturedInProcessForFrame(TestWKWebView *webView, WKFrameInfo *frame)
{
    __block bool done = false;
    __block bool result = false;
    [webView _screenIsBeingCapturedForFrame:frame._handle completionHandler:^(BOOL captured) {
        result = captured;
        done = true;
    }];
    Util::run(&done);
    return result;
}

TEST(SiteIsolation, ScreenCaptureStateReachesCrossSiteIframeProcesses)
{
    HTTPServer server({
        { "/mainframe"_s, { "<iframe src='https://b.com/subframe'></iframe>"_s } },
        { "/subframe"_s, { "<input type='password'>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    __block BOOL screenIsBeingCaptured = NO;
    InstanceMethodSwizzler screenCaptureSwizzler {
        NSClassFromString(@"WKContentView"),
        @selector(screenIsBeingCaptured),
        imp_implementationWithBlock(^BOOL(id) {
            return screenIsBeingCaptured;
        })
    };

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegateWithoutSharedProcess(server);
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://a.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];

    RetainPtr<WKFrameInfo> mainFrame = [webView mainFrame].info;
    RetainPtr childFrame = [webView firstChildFrame];

    screenIsBeingCaptured = YES;
    [[webView wkContentView] _sceneCaptureStateDidChange];
    EXPECT_TRUE(screenIsBeingCapturedInProcessForFrame(webView.get(), mainFrame.get()));
    EXPECT_TRUE(screenIsBeingCapturedInProcessForFrame(webView.get(), childFrame.get()));

    [webView evaluateJavaScript:@"document.querySelector('iframe').src = 'https://c.com/subframe'" completionHandler:nil];
    while (![[webView firstChildFrame].securityOrigin.host isEqualToString:@"c.com"])
        Util::spinRunLoop();
    RetainPtr newChildFrame = [webView firstChildFrame];
    EXPECT_NE([newChildFrame _processIdentifier], [childFrame _processIdentifier]);
    EXPECT_TRUE(screenIsBeingCapturedInProcessForFrame(webView.get(), newChildFrame.get()));
}

} // namespace TestWebKitAPI
#endif
#if ENABLE(WEBXR)
namespace TestWebKitAPI {

static void checkIsSessionSupportedSettlesInCrossOriginIFrame(bool siteIsolationEnabled)
{
    auto mainframeHTML = "<iframe src='https://examplesubframe.com/subframe' allow='xr-spatial-tracking'></iframe>"_s;

    auto subframeHTML = "<script>"
        "    if (!navigator.xr)"
        "        alert('navigator.xr is missing');"
        "    else {"
        "        navigator.xr.isSessionSupported('immersive-vr').then("
        "            () => alert('isSessionSupported settled'),"
        "            () => alert('isSessionSupported rejected'));"
        "    }"
        "</script>"_s;

    HTTPServer server({
        { "/mainframe"_s, { mainframeHTML } },
        { "/subframe"_s, { subframeHTML } }
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr configuration = server.httpsProxyConfiguration();
    // WebXR is built on macOS but off by default there, so don't rely on the platform default.
    setFeatureEnabled(configuration.get(), @"WebXREnabled", true);
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(configuration, CGRectZero, siteIsolationEnabled);

    RetainPtr uiDelegate = adoptNS([TestUIDelegate new]);
    [webView setUIDelegate:uiDelegate.get()];

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://examplemainframe.com/mainframe"]]];
    EXPECT_WK_STREQ([uiDelegate waitForAlert], "isSessionSupported settled");
}

TEST(SiteIsolation, CrossOriginIFrameIsSessionSupportedSettles)
{
    checkIsSessionSupportedSettlesInCrossOriginIFrame(true);
}

TEST(SiteIsolation, CrossOriginIFrameIsSessionSupportedSettlesWithSiteIsolationDisabled)
{
    checkIsSessionSupportedSettlesInCrossOriginIFrame(false);
}

} // namespace TestWebKitAPI
#endif

namespace TestWebKitAPI {

enum class MainFrameVideo : bool { No, Yes };

static HTTPServer::ResponseMap crossSiteVideoResponses(MainFrameVideo mainFrameVideo)
{
    auto playVideoScript = "<script>"
        "function playVideo() {"
        "    let video = document.getElementById('video');"
        "    video.addEventListener('playing', () => notify('playing'));"
        "    video.addEventListener('pause', () => notify('paused'));"
        "    video.play().catch(() => notify('play-rejected'));"
        "}"
        "</script>"_s;
    auto videoElement = "<video id='video' webkit-playsinline src='/video-with-audio.mp4'></video>"_s;
    auto iframeElement = "<iframe src='https://b.com/subframe'></iframe>"_s;

    RetainPtr videoData = [NSData dataWithContentsOfFile:[NSBundle.test_resourcesBundle pathForResource:@"video-with-audio" ofType:@"mp4"] options:0 error:NULL];

    HTTPServer::ResponseMap responses;
    if (mainFrameVideo == MainFrameVideo::Yes) {
        responses.add("/mainframe"_s, HTTPResponse(makeString(notifyScriptForTag("main"_s), playVideoScript,
            "<body onload='playVideo()'>"_s, videoElement, iframeElement, "</body>"_s)));
    } else {
        responses.add("/mainframe"_s, HTTPResponse(makeString(notifyScriptForTag("main"_s),
            "<body>"_s, iframeElement, "</body>"_s)));
    }
    responses.add("/subframe"_s, HTTPResponse(makeString(notifyScriptForTag("iframe"_s), playVideoScript,
        "<body onload='playVideo()'>"_s, videoElement, "</body>"_s)));
    responses.add("/video-with-audio.mp4"_s, HTTPResponse(videoData.get()));
    return responses;
}

static std::pair<RetainPtr<TestWKWebView>, RetainPtr<TestNavigationDelegate>> autoplayingCrossSiteVideoView(const HTTPServer& server)
{
    RetainPtr configuration = server.httpsProxyConfiguration();
#if PLATFORM(IOS_FAMILY)
    [configuration setAllowsInlineMediaPlayback:YES];
    [configuration _setInlineMediaPlaybackRequiresPlaysInlineAttribute:NO];
#endif

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(configuration, CGRectMake(0, 0, 800, 600));
    [navigationDelegate setDecidePolicyForNavigationActionWithPreferences:^(WKNavigationAction *action, WKWebpagePreferences *preferences, void (^completionHandler)(WKNavigationActionPolicy, WKWebpagePreferences *)) {
        preferences._autoplayPolicy = _WKWebsiteAutoplayPolicyAllow;
        completionHandler(WKNavigationActionPolicyAllow, preferences);
    }];
    return { WTF::move(webView), WTF::move(navigationDelegate) };
}

static NSString *videoPausedInFrame(TestWKWebView *webView, WKFrameInfo *frame)
{
    return [webView stringByEvaluatingJavaScript:@"String(document.getElementById('video').paused)" inFrame:frame];
}

TEST(SiteIsolation, PauseAllMediaPlaybackPausesCrossSiteIframe)
{
    HTTPServer server(crossSiteVideoResponses(MainFrameVideo::Yes), HTTPServer::Protocol::HttpsProxy);
    auto [webView, navigationDelegate] = autoplayingCrossSiteVideoView(server);

    RetainPtr<NSMutableSet<NSString *>> received = adoptNS([[NSMutableSet alloc] init]);
    [webView performAfterReceivingAnyMessage:^(NSString *message) {
        [received addObject:message];
    }];

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://a.com/mainframe"]]];
    EXPECT_TRUE(Util::waitFor([&] {
        return [received containsObject:@"main:playing"] && [received containsObject:@"iframe:playing"];
    }));

    __block bool done = false;
    [webView pauseAllMediaPlaybackWithCompletionHandler:^{
        done = true;
    }];
    Util::run(&done);

    // The pause reached each process before its reply, so by the time this evaluation is
    // dispatched to the iframe's process the video there is already paused.
    EXPECT_WK_STREQ(videoPausedInFrame(webView.get(), nil), "true");
    EXPECT_WK_STREQ(videoPausedInFrame(webView.get(), [webView firstChildFrame]), "true");
}

TEST(SiteIsolation, SetAllMediaPlaybackSuspendedSuspendsCrossSiteIframe)
{
    HTTPServer server(crossSiteVideoResponses(MainFrameVideo::Yes), HTTPServer::Protocol::HttpsProxy);
    auto [webView, navigationDelegate] = autoplayingCrossSiteVideoView(server);

    RetainPtr<NSMutableSet<NSString *>> received = adoptNS([[NSMutableSet alloc] init]);
    [webView performAfterReceivingAnyMessage:^(NSString *message) {
        [received addObject:message];
    }];

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://a.com/mainframe"]]];
    EXPECT_TRUE(Util::waitFor([&] {
        return [received containsObject:@"main:playing"] && [received containsObject:@"iframe:playing"];
    }));

    __block bool done = false;
    [webView setAllMediaPlaybackSuspended:YES completionHandler:^{
        done = true;
    }];
    Util::run(&done);

    RetainPtr childFrame = [webView firstChildFrame];
    EXPECT_WK_STREQ(videoPausedInFrame(webView.get(), nil), "true");
    EXPECT_WK_STREQ(videoPausedInFrame(webView.get(), childFrame.get()), "true");

    // Suspension must also block the page from resuming itself. play() returns a promise, which
    // evaluateJavaScript cannot serialize, so discard it.
    [webView objectByEvaluatingJavaScript:@"document.getElementById('video').play().catch(() => { }); undefined" inFrame:childFrame.get()];
    Util::runFor(0.1_s);
    EXPECT_WK_STREQ(videoPausedInFrame(webView.get(), childFrame.get()), "true");
}

TEST(SiteIsolation, ResumeAllMediaPlaybackResumesCrossSiteIframe)
{
    // Playback is suspended before the cross-site iframe exists, so its process is created with
    // mediaPlaybackIsSuspended already set. Only a resume that reaches that process can let the
    // video play, which is what makes this a test of the resume path rather than the suspend path.
    auto videoScript = "<script>"
        "function playVideo() {"
        "    let video = document.getElementById('video');"
        "    video.addEventListener('playing', () => notify('playing'));"
        "    video.play().catch(() => { });"
        "}"
        "</script>"_s;

    RetainPtr videoData = [NSData dataWithContentsOfFile:[NSBundle.test_resourcesBundle pathForResource:@"video-with-audio" ofType:@"mp4"] options:0 error:NULL];

    HTTPServer::ResponseMap responses;
    responses.add("/mainframe"_s, HTTPResponse(makeString(notifyScriptForTag("main"_s), "<body></body>"_s)));
    responses.add("/subframe"_s, HTTPResponse(makeString(notifyScriptForTag("iframe"_s), videoScript,
        "<body onload='notify(\"loaded\"); playVideo()'>"
        "<video id='video' webkit-playsinline src='/video-with-audio.mp4'></video></body>"_s)));
    responses.add("/video-with-audio.mp4"_s, HTTPResponse(videoData.get()));
    HTTPServer server(WTF::move(responses), HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = autoplayingCrossSiteVideoView(server);

    RetainPtr<NSMutableSet<NSString *>> received = adoptNS([[NSMutableSet alloc] init]);
    [webView performAfterReceivingAnyMessage:^(NSString *message) {
        [received addObject:message];
    }];

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://a.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];

    __block bool suspended = false;
    [webView setAllMediaPlaybackSuspended:YES completionHandler:^{
        suspended = true;
    }];
    Util::run(&suspended);

    [webView evaluateJavaScript:@"let iframe = document.createElement('iframe');"
        "iframe.src = 'https://b.com/subframe';"
        "document.body.appendChild(iframe);" completionHandler:nil];

    EXPECT_TRUE(Util::waitFor([&] {
        return [received containsObject:@"iframe:loaded"];
    }));
    RetainPtr childFrame = [webView firstChildFrame];
    EXPECT_WK_STREQ([childFrame securityOrigin].host, "b.com");

    // The iframe's process started suspended, so its autoplay never began.
    EXPECT_FALSE([received containsObject:@"iframe:playing"]);
    EXPECT_WK_STREQ(videoPausedInFrame(webView.get(), childFrame.get()), "true");

    __block bool resumed = false;
    [webView setAllMediaPlaybackSuspended:NO completionHandler:^{
        resumed = true;
    }];
    Util::run(&resumed);

    [webView objectByEvaluatingJavaScript:@"document.getElementById('video').play().catch(() => { }); undefined" inFrame:childFrame.get()];

    EXPECT_TRUE(Util::waitFor([&] {
        return [videoPausedInFrame(webView.get(), childFrame.get()) isEqualToString:@"false"];
    }));
}

TEST(SiteIsolation, RequestMediaPlaybackStateReflectsCrossSiteIframe)
{
    // Only the iframe has media, so the main frame's process alone reports no playback at all.
    HTTPServer server(crossSiteVideoResponses(MainFrameVideo::No), HTTPServer::Protocol::HttpsProxy);
    auto [webView, navigationDelegate] = autoplayingCrossSiteVideoView(server);

    RetainPtr<NSMutableSet<NSString *>> received = adoptNS([[NSMutableSet alloc] init]);
    [webView performAfterReceivingAnyMessage:^(NSString *message) {
        [received addObject:message];
    }];

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://a.com/mainframe"]]];
    EXPECT_TRUE(Util::waitFor([&] {
        return [received containsObject:@"iframe:playing"];
    }));

    __block bool done = false;
    __block WKMediaPlaybackState state = WKMediaPlaybackStateNone;
    [webView requestMediaPlaybackStateWithCompletionHandler:^(WKMediaPlaybackState result) {
        state = result;
        done = true;
    }];
    Util::run(&done);

    EXPECT_EQ(state, WKMediaPlaybackStatePlaying);
}

TEST(SiteIsolation, EndPrintingIsRoutedToTheFrameThatStartedPrinting)
{
    HTTPServer server({
        { "/mainframe"_s, { "<iframe src='https://b.com/subframe'></iframe>"_s } },
        { "/subframe"_s, { "<script>"
            "window.printEvents = [];"
            "for (const event of ['beforeprint', 'afterprint'])"
            "    window.addEventListener(event, () => window.printEvents.push(event));"
            "</script>"_s } },
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server);
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://a.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigationAndLoadInSubframe];

    RetainPtr<WKFrameInfo> mainFrame = [webView mainFrame].info;
    RetainPtr<WKFrameInfo> subframe = [webView mainFrame].childFrames.firstObject.info;
    EXPECT_NE([mainFrame _processIdentifier], [subframe _processIdentifier]);

    __block bool computedPages = false;
    [webView _computePagesForPrinting:[subframe _handle] completionHandler:^{
        computedPages = true;
    }];
    Util::run(&computedPages);

    // Printing began in the subframe's process, leaving the main frame's process untouched.
    EXPECT_WK_STREQ([webView objectByEvaluatingJavaScript:@"window.printEvents.join(',')" inFrame:subframe.get()], "beforeprint");
    EXPECT_TRUE([[webView objectByEvaluatingJavaScript:@"window.matchMedia('print').matches" inFrame:subframe.get()] boolValue]);
    EXPECT_FALSE([[webView objectByEvaluatingJavaScript:@"window.matchMedia('print').matches" inFrame:mainFrame.get()] boolValue]);

    __block bool endedPrinting = false;
    [webView _endPrintingForTesting:^{
        endedPrinting = true;
    }];
    Util::run(&endedPrinting);

    // EndPrinting must reach the process that began printing. When it went to the main frame's
    // process instead, the subframe stayed paginated and never fired afterprint.
    EXPECT_FALSE([[webView objectByEvaluatingJavaScript:@"window.matchMedia('print').matches" inFrame:subframe.get()] boolValue]);

    // afterprint is queued on the subframe document's event loop, so it can arrive after the
    // EndPrinting reply.
    EXPECT_TRUE(Util::waitFor([&] {
        return [[webView objectByEvaluatingJavaScript:@"window.printEvents.join(',')" inFrame:subframe.get()] isEqualToString:@"beforeprint,afterprint"];
    }));
}

TEST(SiteIsolation, PrintingMainFrameDispatchesPrintEventsInCrossSiteFrame)
{
    HTTPServer server({
        { "/mainframe"_s, { "<iframe src='https://b.com/subframe'></iframe>"_s } },
        { "/subframe"_s, { "<script>"
            "window.printEvents = [];"
            "for (const event of ['beforeprint', 'afterprint'])"
            "    window.addEventListener(event, () => window.printEvents.push(event + ':' + matchMedia('print').matches));"
            "</script>"_s } },
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server);
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://a.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigationAndLoadInSubframe];

    RetainPtr<WKFrameInfo> mainFrame = [webView mainFrame].info;
    RetainPtr<WKFrameInfo> subframe = [webView mainFrame].childFrames.firstObject.info;
    EXPECT_NE([mainFrame _processIdentifier], [subframe _processIdentifier]);

    __block bool computedPages = false;
    [webView _computePagesForPrinting:[mainFrame _handle] completionHandler:^{
        computedPages = true;
    }];
    Util::run(&computedPages);

    EXPECT_TRUE(Util::waitFor([&] {
        return [[webView objectByEvaluatingJavaScript:@"window.matchMedia('print').matches" inFrame:subframe.get()] boolValue];
    }));

    __block bool endedPrinting = false;
    [webView _endPrintingForTesting:^{
        endedPrinting = true;
    }];
    Util::run(&endedPrinting);

    EXPECT_TRUE(Util::waitFor([&] {
        return ![[webView objectByEvaluatingJavaScript:@"window.matchMedia('print').matches" inFrame:subframe.get()] boolValue];
    }));

    EXPECT_TRUE(Util::waitFor([&] {
        return [[webView objectByEvaluatingJavaScript:@"window.printEvents.includes('afterprint:false')" inFrame:subframe.get()] boolValue];
    }));
    EXPECT_WK_STREQ([webView objectByEvaluatingJavaScript:@"window.printEvents.join(',')" inFrame:subframe.get()], "beforeprint:false,afterprint:false");
}

TEST(SiteIsolation, PrintingMainFrameDispatchesPrintEventsOnceInSameSiteFrameNestedInCrossSiteFrame)
{
    HTTPServer server({
        { "/mainframe"_s, { "<iframe src='https://b.com/subframe'></iframe>"_s } },
        { "/subframe"_s, { "<iframe src='https://a.com/nested'></iframe>"_s } },
        { "/nested"_s, { "<script>"
            "window.printEvents = [];"
            "for (const event of ['beforeprint', 'afterprint'])"
            "    window.addEventListener(event, () => window.printEvents.push(event));"
            "</script>"_s } },
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server);
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://a.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];
    EXPECT_TRUE(Util::waitFor([&] {
        RetainPtr<WKFrameInfo> nested = [webView mainFrame].childFrames.firstObject.childFrames.firstObject.info;
        return nested && [[webView objectByEvaluatingJavaScript:@"document.readyState" inFrame:nested.get()] isEqualToString:@"complete"];
    }));

    RetainPtr<WKFrameInfo> mainFrame = [webView mainFrame].info;
    RetainPtr<WKFrameInfo> subframe = [webView mainFrame].childFrames.firstObject.info;
    RetainPtr<WKFrameInfo> nested = [webView mainFrame].childFrames.firstObject.childFrames.firstObject.info;
    EXPECT_NE([mainFrame _processIdentifier], [subframe _processIdentifier]);
    EXPECT_EQ([mainFrame _processIdentifier], [nested _processIdentifier]);

    __block bool computedPages = false;
    [webView _computePagesForPrinting:[mainFrame _handle] completionHandler:^{
        computedPages = true;
    }];
    Util::run(&computedPages);

    // The cross-site frame's process tells the main frame's process that the nested frame is printing.
    EXPECT_TRUE(Util::waitFor([&] {
        return [[webView objectByEvaluatingJavaScript:@"window.matchMedia('print').matches" inFrame:subframe.get()] boolValue];
    }));
    EXPECT_WK_STREQ([webView objectByEvaluatingJavaScript:@"window.printEvents.join(',')" inFrame:nested.get()], "beforeprint");

    __block bool endedPrinting = false;
    [webView _endPrintingForTesting:^{
        endedPrinting = true;
    }];
    Util::run(&endedPrinting);

    EXPECT_TRUE(Util::waitFor([&] {
        return ![[webView objectByEvaluatingJavaScript:@"window.matchMedia('print').matches" inFrame:subframe.get()] boolValue];
    }));

    // afterprint is dispatched from a task, so let any queued dispatches run before checking.
    __block RetainPtr<id> events;
    __block bool done = false;
    [webView callAsyncJavaScript:@"for (let i = 0; i < 2; ++i) await new Promise(resolve => setTimeout(resolve, 0)); return window.printEvents.join(',');" arguments:nil inFrame:nested.get() inContentWorld:WKContentWorld.pageWorld completionHandler:^(id result, NSError *) {
        events = result;
        done = true;
    }];
    Util::run(&done);
    EXPECT_WK_STREQ(events.get(), "beforeprint,afterprint");
}

TEST(SiteIsolation, PrintingSuspendsRenderingInCrossSiteFrame)
{
    HTTPServer server({
        { "/mainframe"_s, { "<iframe src='https://b.com/subframe'></iframe>"_s } },
        { "/subframe"_s, { "subframe"_s } },
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server, CGRectMake(0, 0, 800, 600));
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://a.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigationAndLoadInSubframe];

    RetainPtr<WKFrameInfo> mainFrame = [webView mainFrame].info;
    RetainPtr<WKFrameInfo> subframe = [webView mainFrame].childFrames.firstObject.info;
    EXPECT_NE([mainFrame _processIdentifier], [subframe _processIdentifier]);

    startCountingAnimationFrames(webView.get(), subframe.get());
    expectAnimationFrameCountToIncrease(webView.get(), subframe.get());

    __block bool computedPages = false;
    [webView _computePagesForPrinting:[mainFrame _handle] completionHandler:^{
        computedPages = true;
    }];
    Util::run(&computedPages);

    EXPECT_TRUE(Util::waitFor([&] {
        return [[webView objectByEvaluatingJavaScript:@"window.matchMedia('print').matches" inFrame:subframe.get()] boolValue];
    }));

    // A rendering update in the subframe's process would paint the on-screen layers in print mode.
    auto countWhilePrinting = animationFrameCount(webView.get(), subframe.get());
    Util::runFor(0.5_s);
    EXPECT_EQ(animationFrameCount(webView.get(), subframe.get()), countWhilePrinting);

    __block bool endedPrinting = false;
    [webView _endPrintingForTesting:^{
        endedPrinting = true;
    }];
    Util::run(&endedPrinting);

    EXPECT_TRUE(Util::waitFor([&] {
        return ![[webView objectByEvaluatingJavaScript:@"window.matchMedia('print').matches" inFrame:subframe.get()] boolValue];
    }));
    expectAnimationFrameCountToIncrease(webView.get(), subframe.get());
}

} // namespace TestWebKitAPI

#if HAVE(PDFKIT)
namespace TestWebKitAPI {

// UIKit prints on the main thread and blocks it until the document has been drawn. The frames hosted in
// other processes are asked to record by way of the UI process, including one only found by painting
// another, so the blocked UI process still has to route those requests.
TEST(SiteIsolation, DrawPagesToPDFSynchronouslyIncludesCrossSiteFrames)
{
    HTTPServer server({
        { "/mainframe"_s, { "<body style='margin:0'>Mainframe<br><iframe style='border:0;width:400px;height:200px' src='https://b.com/subframe'></iframe></body>"_s } },
        { "/subframe"_s, { "<body style='margin:0'>Subframe<br><iframe style='border:0;width:300px;height:100px' src='https://c.com/nested'></iframe></body>"_s } },
        { "/nested"_s, { "<body style='margin:0'>Nested</body>"_s } },
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr configuration = server.httpsProxyConfiguration();
    setFeatureEnabled(configuration.get(), @"RemoteSnapshottingEnabled", true);
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(configuration, CGRectMake(0, 0, 800, 600));
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://a.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];
    EXPECT_TRUE(Util::waitFor([&] {
        RetainPtr<WKFrameInfo> nested = [webView mainFrame].childFrames.firstObject.childFrames.firstObject.info;
        return nested && [[webView objectByEvaluatingJavaScript:@"document.readyState" inFrame:nested.get()] isEqualToString:@"complete"];
    }));

    RetainPtr data = drawPagesToPDF(webView.get(), [webView mainFrame].info._handle, 1);
    ASSERT_NOT_NULL(data.get());

    RetainPtr document = adoptNS([[TestPDFDocument alloc] initFromData:data.get()]);
    EXPECT_EQ([document pageCount], 1);
    RetainPtr text = [[document pageAtIndex:0] text];
    EXPECT_TRUE([text containsString:@"Mainframe"]);
    EXPECT_TRUE([text containsString:@"Subframe"]);
    EXPECT_TRUE([text containsString:@"Nested"]);
}

TEST(SiteIsolation, DrawPagesToPDFSynchronouslyPrintsCrossSiteFramesWithPrintMedia)
{
    HTTPServer server({
        { "/mainframe"_s, { "<body style='margin:0'><iframe style='display:block;border:0;width:400px;height:200px' src='https://b.com/subframe'></iframe></body>"_s } },
        { "/subframe"_s, { "<style>body{margin:0;print-color-adjust:exact}div{width:200px;height:200px;background:rgb(255,0,0)}@media print{div{background:rgb(0,128,0)}}</style><div></div>"_s } },
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr configuration = server.httpsProxyConfiguration();
    setFeatureEnabled(configuration.get(), @"RemoteSnapshottingEnabled", true);
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(configuration, CGRectMake(0, 0, 800, 600));
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://a.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigationAndLoadInSubframe];

    RetainPtr<WKFrameInfo> mainFrame = [webView mainFrame].info;
    RetainPtr<WKFrameInfo> subframe = [webView mainFrame].childFrames.firstObject.info;
    EXPECT_NE([mainFrame _processIdentifier], [subframe _processIdentifier]);

    [webView _computePagesForPrinting:[mainFrame _handle] completionHandler:^{ }];
    RetainPtr data = [webView _drawPagesToPDFSynchronouslyForTesting:[mainFrame _handle] pageCount:1];
    ASSERT_NOT_NULL(data.get());

    constexpr std::array<uint8_t, 3> green { 0, 128, 0 };
    EXPECT_TRUE(pdfPageHasColorAtCSSPixel(data.get(), 1, { 100, 100 }, green));
}

TEST(SiteIsolation, DrawPagesToPDFSynchronouslyPrintsCrossSiteFrameWaitingOnAlertWithPrintMedia)
{
    HTTPServer server({
        { "/mainframe"_s, { "<body style='margin:0'><iframe style='display:block;border:0;width:400px;height:200px' src='https://b.com/subframe'></iframe></body>"_s } },
        { "/subframe"_s, { "<style>body{margin:0;print-color-adjust:exact}div{width:200px;height:200px;background:rgb(255,0,0)}@media print{div{background:rgb(0,128,0)}}</style><div></div>"_s } },
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr configuration = server.httpsProxyConfiguration();
    setFeatureEnabled(configuration.get(), @"RemoteSnapshottingEnabled", true);
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(configuration, CGRectMake(0, 0, 800, 600));
    RetainPtr uiDelegate = adoptNS([TestUIDelegate new]);
    __block bool alerted = false;
    __block BlockPtr<void()> dismissAlert;
    uiDelegate.get().runJavaScriptAlertPanelWithMessage = ^(WKWebView *, NSString *, WKFrameInfo *, void (^completionHandler)(void)) {
        dismissAlert = makeBlockPtr(completionHandler);
        alerted = true;
    };
    [webView setUIDelegate:uiDelegate.get()];

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://a.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigationAndLoadInSubframe];

    RetainPtr<WKFrameInfo> mainFrame = [webView mainFrame].info;
    RetainPtr<WKFrameInfo> subframe = [webView mainFrame].childFrames.firstObject.info;
    EXPECT_NE([mainFrame _processIdentifier], [subframe _processIdentifier]);

    [webView evaluateJavaScript:@"alert('wait')" inFrame:subframe.get() inContentWorld:WKContentWorld.pageWorld completionHandler:nil];
    Util::run(&alerted);

    [webView _computePagesForPrinting:[mainFrame _handle] completionHandler:^{ }];
    RetainPtr data = [webView _drawPagesToPDFSynchronouslyForTesting:[mainFrame _handle] pageCount:1];
    dismissAlert();
    ASSERT_NOT_NULL(data.get());

    constexpr std::array<uint8_t, 3> green { 0, 128, 0 };
    EXPECT_TRUE(pdfPageHasColorAtCSSPixel(data.get(), 1, { 100, 100 }, green));
}

TEST(SiteIsolation, DrawToPDFIncludesSameSiteFrames)
{
    HTTPServer server({
        { "/mainframe"_s, { "<body style='margin:0'>Mainframe<br><iframe style='border:0;width:400px;height:200px' src='https://a.com/subframe'></iframe></body>"_s } },
        { "/subframe"_s, { "<body style='margin:0'>Subframe</body>"_s } },
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr configuration = server.httpsProxyConfiguration();
    setFeatureEnabled(configuration.get(), @"RemoteSnapshottingEnabled", true);
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(configuration, CGRectMake(0, 0, 800, 600));
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://a.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigationAndLoadInSubframe];

    RetainPtr<WKFrameInfo> mainFrame = [webView mainFrame].info;
    RetainPtr<WKFrameInfo> subframe = [webView mainFrame].childFrames.firstObject.info;
    EXPECT_EQ([mainFrame _processIdentifier], [subframe _processIdentifier]);

    __block bool done = false;
    [webView createPDFWithConfiguration:nil completionHandler:^(NSData *data, NSError *error) {
        EXPECT_NULL(error);
        RetainPtr document = adoptNS([[TestPDFDocument alloc] initFromData:data]);
        EXPECT_EQ([document pageCount], 1);
        RetainPtr text = [[document pageAtIndex:0] text];
        EXPECT_TRUE([text containsString:@"Mainframe"]);
        EXPECT_TRUE([text containsString:@"Subframe"]);
        done = true;
    }];
    Util::run(&done);
}

TEST(SiteIsolation, DrawPagesToPDFSynchronouslyDuringDOMPrintIncludesCrossSiteFrames)
{
    HTTPServer server({
        { "/mainframe"_s, { "<body style='margin:0'>Mainframe<br><iframe style='border:0;width:400px;height:200px' src='https://b.com/subframe'></iframe></body>"_s } },
        { "/subframe"_s, { "<body style='margin:0'>Subframe</body>"_s } },
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr configuration = server.httpsProxyConfiguration();
    setFeatureEnabled(configuration.get(), @"RemoteSnapshottingEnabled", true);
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(configuration, CGRectMake(0, 0, 800, 600));
    RetainPtr uiDelegate = adoptNS([DeferredPrintUIDelegate new]);
    [webView setUIDelegate:uiDelegate.get()];
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://a.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigationAndLoadInSubframe];

    [webView evaluateJavaScript:@"window.print()" completionHandler:nil];
    RetainPtr<_WKFrameHandle> frame = [uiDelegate waitForPrintFrame];

    RetainPtr data = drawPagesToPDF(webView.get(), frame.get(), 1);
    [uiDelegate finishPrinting];
    ASSERT_NOT_NULL(data.get());

    RetainPtr document = adoptNS([[TestPDFDocument alloc] initFromData:data.get()]);
    EXPECT_EQ([document pageCount], 1);
    RetainPtr text = [[document pageAtIndex:0] text];
    EXPECT_TRUE([text containsString:@"Mainframe"]);
    EXPECT_TRUE([text containsString:@"Subframe"]);
}

// An iframe taller than a page straddles the page break, so printing paints it once on each page. Its
// process records it once, and each page shows the part of it that falls on that page.
TEST(SiteIsolation, DrawPagesToPDFIncludesCrossSiteFrameOnEveryPageItSpans)
{
    HTTPServer server({
        { "/mainframe"_s, { "<body style='margin:0'><iframe style='display:block;border:0;width:400px;height:1200px' src='https://b.com/subframe'></iframe></body>"_s } },
        { "/subframe"_s, { "<body style='margin:0;print-color-adjust:exact'><div style='height:600px;background:red'></div><div style='height:600px;background:blue'></div></body>"_s } },
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr configuration = server.httpsProxyConfiguration();
    setFeatureEnabled(configuration.get(), @"RemoteSnapshottingEnabled", true);
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(configuration, CGRectMake(0, 0, 800, 600));
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://a.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigationAndLoadInSubframe];

    RetainPtr<WKFrameInfo> mainFrame = [webView mainFrame].info;
    RetainPtr<WKFrameInfo> subframe = [webView mainFrame].childFrames.firstObject.info;
    EXPECT_NE([mainFrame _processIdentifier], [subframe _processIdentifier]);

    RetainPtr data = drawPagesToPDF(webView.get(), [mainFrame _handle], 2);
    ASSERT_NOT_NULL(data.get());
    RetainPtr document = adoptNS([[TestPDFDocument alloc] initFromData:data.get()]);
    EXPECT_EQ([document pageCount], 2);

    // Probe the middle of each color.
    constexpr auto pageHeight = usLetterPaperSizeInCSSPixels.height;
    constexpr std::array<uint8_t, 3> red { 255, 0, 0 };
    constexpr std::array<uint8_t, 3> blue { 0, 0, 255 };
    constexpr std::array<uint8_t, 3> white { 255, 255, 255 };
    EXPECT_TRUE(pdfPageHasColorAtCSSPixel(data.get(), 1, { 200, 300 }, red));
    EXPECT_TRUE(pdfPageHasColorAtCSSPixel(data.get(), 1, { 200, (600 + pageHeight) / 2 }, blue));
    EXPECT_TRUE(pdfPageHasColorAtCSSPixel(data.get(), 2, { 200, (1200 - pageHeight) / 2 }, blue));
    EXPECT_TRUE(pdfPageHasColorAtCSSPixel(data.get(), 2, { 200, 600 }, white));
    EXPECT_TRUE(pdfPageHasColorAtCSSPixel(data.get(), 2, { 608, (1200 - pageHeight) / 2 }, white));
}

TEST(SiteIsolation, DrawPagesToPDFDoesNotCarryTransformIntoNextPage)
{
    HTTPServer server({
        { "/mainframe"_s, { "<body style='margin:0;print-color-adjust:exact'>"
            "<iframe style='display:block;border:0;width:400px;height:200px' src='https://b.com/subframe'></iframe>"
            "<div style='break-before:page;width:10px;height:10px;transform:translateX(1px)'></div>"
            "<div style='position:relative;width:200px;height:200px;background:rgb(0, 128, 0)'></div>"
            "</body>"_s } },
        { "/subframe"_s, { "<body style='margin:0'>Subframe</body>"_s } },
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr configuration = server.httpsProxyConfiguration();
    setFeatureEnabled(configuration.get(), @"RemoteSnapshottingEnabled", true);
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(configuration, CGRectMake(0, 0, 800, 600));
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://a.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigationAndLoadInSubframe];

    RetainPtr<WKFrameInfo> mainFrame = [webView mainFrame].info;
    RetainPtr<WKFrameInfo> subframe = [webView mainFrame].childFrames.firstObject.info;
    EXPECT_NE([mainFrame _processIdentifier], [subframe _processIdentifier]);

    RetainPtr data = drawPagesToPDF(webView.get(), [mainFrame _handle], 2);
    ASSERT_NOT_NULL(data.get());
    RetainPtr document = adoptNS([[TestPDFDocument alloc] initFromData:data.get()]);
    EXPECT_EQ([document pageCount], 2);

    // The middle of the green box.
    constexpr std::array<uint8_t, 3> green { 0, 128, 0 };
    EXPECT_TRUE(pdfPageHasColorAtCSSPixel(data.get(), 2, { 100, 110 }, green));
}

// The filter() images are drawn into GPU process image buffers, which have to hold pixels to be drawn
// into the PDF.
TEST(SiteIsolation, DrawToPDFIncludesFilterImagesInCrossSiteFrames)
{
    static constexpr auto filterImageHTML = "<div style='width:100px;height:100px;background-image:filter(linear-gradient(black, black), invert(1))'></div>"_s;
    HTTPServer server({
        { "/mainframe"_s, { makeString("<body style='margin:0;background:rgb(0, 255, 0);print-color-adjust:exact'>"_s, filterImageHTML,
            "<iframe style='display:block;border:0;width:200px;height:200px' src='https://b.com/subframe'></iframe></body>"_s) } },
        { "/subframe"_s, { makeString("<body style='margin:0;background:rgb(0, 255, 0);print-color-adjust:exact'>"_s, filterImageHTML, "</body>"_s) } },
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr configuration = server.httpsProxyConfiguration();
    setFeatureEnabled(configuration, @"RemoteSnapshottingEnabled", true);
    setFeatureEnabled(configuration, @"UseGPUProcessForDOMRenderingEnabled", true);
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(configuration, CGRectMake(0, 0, 800, 600));
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://a.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigationAndLoadInSubframe];
    EXPECT_NE([webView mainFrame].info._processIdentifier, [webView mainFrame].childFrames.firstObject.info._processIdentifier);

    __block RetainPtr<NSData> data;
    __block bool done = false;
    [webView createPDFWithConfiguration:nil completionHandler:^(NSData *pdfData, NSError *error) {
        EXPECT_NULL(error);
        data = pdfData;
        done = true;
    }];
    Util::run(&done);
    ASSERT_NOT_NULL(data);

    // The inverted black filter() images are white over the green pages.
    constexpr std::array<uint8_t, 3> white { 255, 255, 255 };
    constexpr std::array<uint8_t, 3> green { 0, 255, 0 };
    EXPECT_TRUE(pdfPageHasColorAtPoint(data, 1, CGPointMake(50, 50), white));
    EXPECT_TRUE(pdfPageHasColorAtPoint(data, 1, CGPointMake(150, 50), green));
    EXPECT_TRUE(pdfPageHasColorAtPoint(data, 1, CGPointMake(50, 150), white));
    EXPECT_TRUE(pdfPageHasColorAtPoint(data, 1, CGPointMake(150, 150), green));
}

static void collectImageBitsPerComponent(CGPDFDictionaryRef resources, Vector<CGPDFInteger>& bitsPerComponent, unsigned depth = 0)
{
    CGPDFDictionaryRef xObjects = nullptr;
    if (depth > 16 || !resources || !CGPDFDictionaryGetDictionary(resources, "XObject", &xObjects))
        return;

    CGPDFDictionaryApplyBlock(xObjects, ^bool(const char*, CGPDFObjectRef object, void*) {
        CGPDFStreamRef stream = nullptr;
        const char* subtypeName = nullptr;
        if (!CGPDFObjectGetValue(object, kCGPDFObjectTypeStream, &stream) || !CGPDFDictionaryGetName(CGPDFStreamGetDictionary(stream), "Subtype", &subtypeName))
            return true;
        auto subtype = String::fromUTF8(subtypeName);
        if (subtype == "Image"_s) {
            CGPDFInteger value = 0;
            if (CGPDFDictionaryGetInteger(CGPDFStreamGetDictionary(stream), "BitsPerComponent", &value))
                bitsPerComponent.append(value);
        } else if (subtype == "Form"_s) {
            CGPDFDictionaryRef formResources = nullptr;
            if (CGPDFDictionaryGetDictionary(CGPDFStreamGetDictionary(stream), "Resources", &formResources))
                collectImageBitsPerComponent(formResources, bitsPerComponent, depth + 1);
        }
        return true;
    }, nullptr);
}

// The bits per component of every image on the first page, including the images in form XObjects.
static Vector<CGPDFInteger> imageBitsPerComponentOnFirstPage(NSData *data)
{
    RetainPtr provider = adoptCF(CGDataProviderCreateWithCFData(bridge_cast(data)));
    RetainPtr document = adoptCF(CGPDFDocumentCreateWithProvider(provider.get()));
    CGPDFPageRef page = CGPDFDocumentGetPage(document.get(), 1);
    CGPDFDictionaryRef resources = nullptr;
    if (!page || !CGPDFDictionaryGetDictionary(CGPDFPageGetDictionary(page), "Resources", &resources))
        return { };

    Vector<CGPDFInteger> bitsPerComponent;
    collectImageBitsPerComponent(resources, bitsPerComponent);
    return bitsPerComponent;
}

static RetainPtr<NSData> encodeImage(CGImageRef image, CFStringRef type)
{
    RetainPtr data = adoptNS([[NSMutableData alloc] init]);
    RetainPtr destination = adoptCF(CGImageDestinationCreateWithData(bridge_cast(data.get()), type, 1, nullptr));
    CGImageDestinationAddImage(destination.get(), image, nullptr);
    CGImageDestinationFinalize(destination.get());
    return data;
}

static RetainPtr<NSData> solidColorImageData(CGColorSpaceRef colorSpace, std::span<const CGFloat> components, CFStringRef type)
{
    constexpr size_t size = 100;
    size_t bytesPerRow = size * CGColorSpaceGetNumberOfComponents(colorSpace);
    RetainPtr context = adoptCF(CGBitmapContextCreate(nullptr, size, size, 8, bytesPerRow, colorSpace, kCGImageAlphaNone));
    CGContextSetFillColorSpace(context.get(), colorSpace);
    CGContextSetFillColor(context.get(), components.data());
    CGContextFillRect(context.get(), CGRectMake(0, 0, size, size));
    RetainPtr image = adoptCF(CGBitmapContextCreateImage(context.get()));
    return encodeImage(image.get(), type);
}

// Images in other color models than RGB are sent to the GPU process as pixels drawn into an RGB bitmap.
// 8-bit images stay 8-bit there, and look the same as when the page is printed without remote snapshotting.
TEST(SiteIsolation, DrawPagesToPDFKeepsGrayAndCMYKImagesInCrossSiteFrames8Bit)
{
    RetainPtr grayColorSpace = adoptCF(CGColorSpaceCreateDeviceGray());
    constexpr std::array<CGFloat, 2> gray { 0.5, 1 };
    RetainPtr grayPNG = solidColorImageData(grayColorSpace.get(), gray, CFSTR("public.png"));
    RetainPtr cmykColorSpace = adoptCF(CGColorSpaceCreateDeviceCMYK());
    constexpr std::array<CGFloat, 5> cyan { 1, 0, 0, 0, 1 };
    RetainPtr cmykJPEG = solidColorImageData(cmykColorSpace.get(), cyan, CFSTR("public.jpeg"));

    HTTPServer server({
        { "/mainframe"_s, { "<body style='margin:0'><iframe style='display:block;border:0;width:200px;height:300px' src='https://b.com/subframe'></iframe></body>"_s } },
        { "/subframe"_s, { "<body style='margin:0'><img src='/gray.png' style='display:block'><img src='/cmyk.jpg' style='display:block'></body>"_s } },
        { "/gray.png"_s, { { { "Content-Type"_s, "image/png"_s } }, grayPNG.get() } },
        { "/cmyk.jpg"_s, { { { "Content-Type"_s, "image/jpeg"_s } }, cmykJPEG.get() } },
    }, HTTPServer::Protocol::HttpsProxy);

    auto print = [&](bool siteIsolationAndRemoteSnapshotting) -> RetainPtr<NSData> {
        RetainPtr configuration = server.httpsProxyConfiguration();
        setFeatureEnabled(configuration.get(), @"RemoteSnapshottingEnabled", siteIsolationAndRemoteSnapshotting);
        setFeatureEnabled(configuration.get(), @"SiteIsolationEnabled", siteIsolationAndRemoteSnapshotting);
        auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(configuration, CGRectMake(0, 0, 800, 600), siteIsolationAndRemoteSnapshotting);
        [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://a.com/mainframe"]]];
        [navigationDelegate waitForDidFinishNavigationAndLoadInSubframe];

        RetainPtr<WKFrameInfo> mainFrame = [webView mainFrame].info;
        RetainPtr<WKFrameInfo> subframe = [webView mainFrame].childFrames.firstObject.info;
        EXPECT_EQ([mainFrame _processIdentifier] != [subframe _processIdentifier], siteIsolationAndRemoteSnapshotting);

        return drawPagesToPDF(webView.get(), [mainFrame _handle], 1);
    };

    RetainPtr localData = print(false);
    RetainPtr remoteData = print(true);
    ASSERT_NOT_NULL(localData.get());
    ASSERT_NOT_NULL(remoteData.get());

    auto bitsPerComponent = imageBitsPerComponentOnFirstPage(remoteData.get());
    EXPECT_EQ(bitsPerComponent.size(), 2u);
    for (auto value : bitsPerComponent)
        EXPECT_EQ(value, 8);

    // The middle of each image.
    for (auto point : { CGPointMake(50, 50), CGPointMake(50, 150) }) {
        auto localColor = pdfPageColorAtCSSPixel(localData.get(), 1, point);
        ASSERT_TRUE(localColor);
        EXPECT_TRUE(pdfPageHasColorAtCSSPixel(remoteData.get(), 1, point, *localColor));
    }
}

static pid_t printProcessIdentifier(WKWebView *webView)
{
    __block pid_t result = 0;
    __block bool done = false;
    [webView _printProcessIdentifierForTesting:^(pid_t identifier) {
        result = identifier;
        done = true;
    }];
    Util::run(&done);
    return result;
}

static std::pair<RetainPtr<TestWKWebView>, RetainPtr<TestNavigationDelegate>> loadPageForPrintProcess(const HTTPServer& server, bool enablePrintProcess = true, bool enableLockdownMode = false, WKProcessPool *processPool = nil, bool alwaysUsePrintProcess = true)
{
    RetainPtr configuration = server.httpsProxyConfiguration();
    if (processPool)
        [configuration setProcessPool:processPool];
    setFeatureEnabled(configuration.get(), @"RemoteSnapshottingEnabled", true);
    setFeatureEnabled(configuration.get(), @"RemoteSnapshottingPrintProcessEnabled", enablePrintProcess);
    setFeatureEnabled(configuration.get(), @"UnifiedPDFEnabled", true);
    if (enableLockdownMode)
        [configuration defaultWebpagePreferences].lockdownModeEnabled = YES;
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(configuration, CGRectMake(0, 0, 800, 600));
    [webView _setAlwaysUsePrintProcessForRemoteSnapshottingForTesting:alwaysUsePrintProcess];
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://a.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigationAndLoadInSubframe];
    return { webView, navigationDelegate };
}

static void computePagesForPrinting(TestWKWebView *webView)
{
    __block bool done = false;
    [webView _computePagesForPrinting:[[webView mainFrame].info _handle] completionHandler:^{
        done = true;
    }];
    Util::run(&done);
}

static RetainPtr<NSData> createPDF(WKWebView *webView)
{
    __block RetainPtr<NSData> result;
    __block bool done = false;
    [webView createPDFWithConfiguration:nil completionHandler:^(NSData *data, NSError *error) {
        EXPECT_NULL(error);
        EXPECT_NOT_NULL(data);
        result = data;
        done = true;
    }];
    Util::run(&done);
    return result;
}

static std::pair<NSUInteger, NSUInteger> printProcessDrawingCounts(WKWebView *webView)
{
    __block std::pair<NSUInteger, NSUInteger> result;
    __block bool done = false;
    [webView _printProcessDrawingCountsForTesting:^(NSUInteger drawnInPrintProcess, NSUInteger drawnAfterPrintProcessFailed) {
        result = { drawnInPrintProcess, drawnAfterPrintProcessFailed };
        done = true;
    }];
    Util::run(&done);
    return result;
}

static RetainPtr<NSData> drawPagesToPDFSynchronously(TestWKWebView *webView)
{
    computePagesForPrinting(webView);
    return [webView _drawPagesToPDFSynchronouslyForTesting:[[webView mainFrame].info _handle] pageCount:1];
}

static void expectPDFText(NSData *data, NSArray<NSString *> *strings)
{
    RetainPtr document = adoptNS([[TestPDFDocument alloc] initFromData:data]);
    EXPECT_EQ([document pageCount], 1);
    RetainPtr text = [[document pageAtIndex:0] text];
    for (NSString *string in strings)
        EXPECT_TRUE([text containsString:string]);
}

TEST(SiteIsolation, PrintProcessIsDedicated)
{
    HTTPServer server({
        { "/mainframe"_s, { "<body>Mainframe<iframe src='https://b.com/subframe'></iframe></body>"_s } },
        { "/subframe"_s, { "<body>Subframe</body>"_s } },
    }, HTTPServer::Protocol::HttpsProxy);
    auto [webView, navigationDelegate] = loadPageForPrintProcess(server);

    EXPECT_EQ(printProcessIdentifier(webView.get()), 0);
    computePagesForPrinting(webView.get());
    auto printProcess = printProcessIdentifier(webView.get());
    EXPECT_NE(printProcess, 0);
    EXPECT_NE(printProcess, [webView mainFrame].info._processIdentifier);
    EXPECT_NE(printProcess, [webView mainFrame].childFrames.firstObject.info._processIdentifier);

    createPDF(webView.get());
    EXPECT_EQ(printProcessIdentifier(webView.get()), printProcess);

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://c.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigationAndLoadInSubframe];
    EXPECT_NE([webView mainFrame].info._processIdentifier, printProcess);
    EXPECT_NE([webView mainFrame].childFrames.firstObject.info._processIdentifier, printProcess);
}

TEST(SiteIsolation, PrintProcessIsNotLaunchedWithoutCrossSiteFrames)
{
    HTTPServer server({
        { "/mainframe"_s, { "<body>Mainframe<iframe src='https://a.com/subframe'></iframe></body>"_s } },
        { "/subframe"_s, { "<body>Subframe</body>"_s } },
    }, HTTPServer::Protocol::HttpsProxy);
    auto [webView, navigationDelegate] = loadPageForPrintProcess(server);

    computePagesForPrinting(webView.get());
    createPDF(webView.get());
    EXPECT_EQ(printProcessIdentifier(webView.get()), 0);
}

TEST(SiteIsolation, PrintProcessIsNotLaunchedWithoutPreference)
{
    HTTPServer server({
        { "/mainframe"_s, { "<body>Mainframe<iframe src='https://b.com/subframe'></iframe></body>"_s } },
        { "/subframe"_s, { "<body>Subframe</body>"_s } },
    }, HTTPServer::Protocol::HttpsProxy);
    auto [webView, navigationDelegate] = loadPageForPrintProcess(server, false);

    computePagesForPrinting(webView.get());
    createPDF(webView.get());
    EXPECT_EQ(printProcessIdentifier(webView.get()), 0);
}

TEST(SiteIsolation, PrintProcessIsNotLaunchedForDisplaySnapshots)
{
    HTTPServer server({
        { "/mainframe"_s, { "<body>Mainframe<iframe src='https://b.com/subframe'></iframe></body>"_s } },
        { "/subframe"_s, { "<body>Subframe</body>"_s } },
    }, HTTPServer::Protocol::HttpsProxy);
    auto [webView, navigationDelegate] = loadPageForPrintProcess(server);

    __block bool done = false;
    [webView takeSnapshotWithConfiguration:nil completionHandler:^(Util::PlatformImage *image, NSError *error) {
        EXPECT_NULL(error);
        EXPECT_NOT_NULL(image);
        done = true;
    }];
    Util::run(&done);
    EXPECT_EQ(printProcessIdentifier(webView.get()), 0);
}

static bool printingLaunchesPrintProcess(TestWKWebView *webView)
{
    computePagesForPrinting(webView);
    return printProcessIdentifier(webView);
}

static std::pair<RetainPtr<TestWKWebView>, RetainPtr<TestNavigationDelegate>> loadPageWithPDFContentCheck(const HTTPServer& server)
{
    return loadPageForPrintProcess(server, true, false, nil, false);
}

static HTTPResponse pdfResponse()
{
    return { { { "Content-Type"_s, "application/pdf"_s } }, testPDFData().get() };
}

TEST(SiteIsolation, PrintProcessIsNotLaunchedWithoutPDFContent)
{
    HTTPServer server({
        { "/mainframe"_s, { "<body>Mainframe<iframe src='https://b.com/subframe'></iframe></body>"_s } },
        { "/subframe"_s, { "<body>Subframe</body>"_s } },
    }, HTTPServer::Protocol::HttpsProxy);
    auto [webView, navigationDelegate] = loadPageWithPDFContentCheck(server);

    EXPECT_FALSE(printingLaunchesPrintProcess(webView.get()));
    RetainPtr data = createPDF(webView.get());
    EXPECT_EQ(printProcessIdentifier(webView.get()), 0);
    ASSERT_NOT_NULL(data.get());
    expectPDFText(data.get(), @[ @"Mainframe", @"Subframe" ]);
}

TEST(SiteIsolation, PrintProcessIsLaunchedForPDFContent)
{
    HTTPServer server({
        { "/mainframe"_s, { ""_s } },
        { "/embed"_s, { "<body>Subframe<embed src='/test.pdf' type='application/pdf'></body>"_s } },
        { "/object"_s, { "<body>Subframe<object data='/test.pdf' type='application/pdf'></object></body>"_s } },
        { "/test.pdf"_s, pdfResponse() },
    }, HTTPServer::Protocol::HttpsProxy);

#if PLATFORM(IOS_FAMILY)
    // iOS shows a PDF loaded in a subframe as an image document, not with the PDF plugin.
    constexpr bool expectPrintProcessForPDFDocument = false;
#else
    constexpr bool expectPrintProcessForPDFDocument = true;
#endif
    for (auto [subframePath, expectPrintProcess] : { std::pair { "/embed"_s, true }, { "/object"_s, true }, { "/test.pdf"_s, expectPrintProcessForPDFDocument } }) {
        server.setResponse("/mainframe"_s, { makeString("<body>Mainframe<iframe src='https://b.com"_s, subframePath, "'></iframe></body>"_s) });
        auto [webView, navigationDelegate] = loadPageWithPDFContentCheck(server);

        EXPECT_EQ(printingLaunchesPrintProcess(webView.get()), expectPrintProcess) << subframePath.characters();
    }
}

TEST(SiteIsolation, PrintProcessIsLaunchedForPDFAddedByScript)
{
    HTTPServer server({
        { "/mainframe"_s, { "<body>Mainframe<iframe src='https://b.com/subframe'></iframe></body>"_s } },
        { "/subframe"_s, { "<body>Subframe</body>"_s } },
        { "/test.pdf"_s, pdfResponse() },
    }, HTTPServer::Protocol::HttpsProxy);
    auto [webView, navigationDelegate] = loadPageWithPDFContentCheck(server);

    // Reading a property of the embed element loads its plugin synchronously.
    [webView objectByEvaluatingJavaScript:@"let embed = document.createElement('embed'); embed.type = 'application/pdf'; embed.src = '/test.pdf'; document.body.appendChild(embed); embed.loadPlugin; true" inFrame:[webView firstChildFrame]];
    EXPECT_TRUE(printingLaunchesPrintProcess(webView.get()));
}

TEST(SiteIsolation, PrintProcessIsNotLaunchedAfterPDFIsRemoved)
{
    HTTPServer server({
        { "/mainframe"_s, { "<body>Mainframe<iframe src='https://b.com/subframe'></iframe></body>"_s } },
        { "/subframe"_s, { "<body>Subframe<embed id='pdf' src='/test.pdf' type='application/pdf'></body>"_s } },
        { "/test.pdf"_s, pdfResponse() },
    }, HTTPServer::Protocol::HttpsProxy);
    auto [webView, navigationDelegate] = loadPageWithPDFContentCheck(server);

    [webView objectByEvaluatingJavaScript:@"document.getElementById('pdf').remove(); document.body.offsetHeight; true" inFrame:[webView firstChildFrame]];
    EXPECT_FALSE(printingLaunchesPrintProcess(webView.get()));
}

TEST(SiteIsolation, PrintProcessIsNotLaunchedAfterFrameNavigatesAwayFromPDF)
{
    HTTPServer server({
        { "/mainframe"_s, { "<body>Mainframe<iframe src='https://b.com/subframe'></iframe></body>"_s } },
        { "/subframe"_s, { "<body>Subframe<embed src='/test.pdf' type='application/pdf'></body>"_s } },
        { "/subframe2"_s, { "<body>Subframe2</body>"_s } },
        { "/test.pdf"_s, pdfResponse() },
    }, HTTPServer::Protocol::HttpsProxy);
    auto [webView, navigationDelegate] = loadPageWithPDFContentCheck(server);

    [webView evaluateJavaScript:@"location.href = '/subframe2'" inFrame:[webView firstChildFrame] completionHandler:nil];
    [navigationDelegate waitForDidFinishLoadInSubframe];
    EXPECT_FALSE(printingLaunchesPrintProcess(webView.get()));
}

TEST(SiteIsolation, PrintProcessIsLaunchedForPDFInRootFrameProcess)
{
    HTTPServer server({
        { "/mainframe"_s, { "<body>Mainframe<embed src='/test.pdf' type='application/pdf'><iframe src='https://b.com/subframe'></iframe></body>"_s } },
        { "/subframe"_s, { "<body>Subframe</body>"_s } },
        { "/test.pdf"_s, pdfResponse() },
    }, HTTPServer::Protocol::HttpsProxy);
    auto [webView, navigationDelegate] = loadPageWithPDFContentCheck(server);

    EXPECT_TRUE(printingLaunchesPrintProcess(webView.get()));
}

TEST(SiteIsolation, PrintProcessIsLaunchedForPDFRestoredFromBackForwardCache)
{
    auto pageHTML = "<body><embed src='/test.pdf' type='application/pdf'><iframe src='https://c.com/subframe'></iframe></body>"_s;
    HTTPServer server({
        { "/a"_s, { pageHTML } },
        { "/b"_s, { pageHTML } },
        { "/subframe"_s, { "<body>Subframe</body>"_s } },
        { "/test.pdf"_s, pdfResponse() },
    }, HTTPServer::Protocol::HttpsProxy);
    RetainPtr configuration = server.httpsProxyConfiguration();
    setFeatureEnabled(configuration.get(), @"RemoteSnapshottingEnabled", true);
    setFeatureEnabled(configuration.get(), @"RemoteSnapshottingPrintProcessEnabled", true);
    setFeatureEnabled(configuration.get(), @"UnifiedPDFEnabled", true);
    setFeatureEnabled(configuration.get(), @"MultiProcessBackForwardCacheEnabled", true);
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(configuration, CGRectMake(0, 0, 800, 600));

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://a.com/a"]]];
    [navigationDelegate waitForDidFinishNavigationAndLoadInSubframe];
    [webView objectByEvaluatingJavaScript:@"window.__marker = true"];

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://b.com/b"]]];
    [navigationDelegate waitForDidFinishNavigationAndLoadInSubframe];

    [webView goBack];
    [navigationDelegate waitForDidFinishNavigation];
    Vector<ExpectedFrameTree> expectedAfterGoBack = {
        { "https://a.com"_s, { { RemoteFrame } } },
        { RemoteFrame, { { "https://c.com"_s } } },
    };
    while (!frameTreesMatch(frameTrees(webView.get()).get(), Vector<ExpectedFrameTree> { expectedAfterGoBack }))
        Util::spinRunLoop();
    EXPECT_TRUE([[webView objectByEvaluatingJavaScript:@"window.__marker ? true : false"] boolValue]);

    EXPECT_TRUE(printingLaunchesPrintProcess(webView.get()));
}

TEST(SiteIsolation, PrintProcessExitsWhenIdle)
{
    HTTPServer server({
        { "/mainframe"_s, { "<body>Mainframe<iframe src='https://b.com/subframe'></iframe></body>"_s } },
        { "/subframe"_s, { "<body>Subframe</body>"_s } },
    }, HTTPServer::Protocol::HttpsProxy);
    auto [webView, navigationDelegate] = loadPageForPrintProcess(server);

    [webView _setPrintProcessIdleTimeoutForTesting:3];
    createPDF(webView.get());
    auto printProcess = printProcessIdentifier(webView.get());
    EXPECT_NE(printProcess, 0);

    EXPECT_TRUE(Util::waitFor([&] {
        return !processStillRunning(printProcess);
    }));
    EXPECT_EQ(printProcessIdentifier(webView.get()), 0);

    createPDF(webView.get());
    auto newPrintProcess = printProcessIdentifier(webView.get());
    EXPECT_NE(newPrintProcess, 0);
    EXPECT_NE(newPrintProcess, printProcess);
}

} // namespace TestWebKitAPI

#if PLATFORM(MAC)
namespace TestWebKitAPI {

TEST(SiteIsolation, GetPDFFirstPageSizeInCrossSiteFrame)
{
    HTTPServer server({
        { "/mainframe"_s, { "<body><iframe src='https://b.com/test.pdf'></iframe></body>"_s } },
        { "/test.pdf"_s, pdfResponse() },
    }, HTTPServer::Protocol::HttpsProxy);
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server, CGRectMake(0, 0, 800, 600));
    RetainPtr uiDelegate = adoptNS([PDFPrintUIDelegate new]);
    [webView setUIDelegate:uiDelegate.get()];

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://a.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigationAndLoadInSubframe];

    [webView evaluateJavaScript:@"window.print()" inFrame:[webView firstChildFrame] completionHandler:nil];
    auto printedSize = [uiDelegate waitForPageSize];
    EXPECT_NEAR(printedSize.height, 28.799999, .00001);
    EXPECT_NEAR(printedSize.width, 129.600006, .00001);

    __block bool receivedSize = false;
    [webView _getPDFFirstPageSizeInFrame:[uiDelegate lastPrintedFrame] completionHandler:^(CGSize requestedSize) {
        EXPECT_NEAR(requestedSize.height, 28.799999, .00001);
        EXPECT_NEAR(requestedSize.width, 129.600006, .00001);
        receivedSize = true;
    }];
    Util::run(&receivedSize);
}

TEST(SiteIsolation, PrintProcessIsKeptUntilPrintingEnds)
{
    HTTPServer server({
        { "/mainframe"_s, { "<body>Mainframe<iframe src='https://b.com/subframe'></iframe></body>"_s } },
        { "/subframe"_s, { "<body>Subframe</body>"_s } },
    }, HTTPServer::Protocol::HttpsProxy);
    auto [webView, navigationDelegate] = loadPageForPrintProcess(server);

    [webView _setPrintProcessIdleTimeoutForTesting:1];
    computePagesForPrinting(webView.get());
    auto printProcess = printProcessIdentifier(webView.get());
    EXPECT_NE(printProcess, 0);

    Util::runFor(3_s);
    EXPECT_TRUE(processStillRunning(printProcess));
    EXPECT_EQ(printProcessIdentifier(webView.get()), printProcess);

    __block bool endedPrinting = false;
    [webView _endPrintingForTesting:^{
        endedPrinting = true;
    }];
    Util::run(&endedPrinting);

    EXPECT_TRUE(Util::waitFor([&] {
        return !processStillRunning(printProcess);
    }));
    EXPECT_EQ(printProcessIdentifier(webView.get()), 0);
}

} // namespace TestWebKitAPI
#endif

namespace TestWebKitAPI {

TEST(SiteIsolation, PrintProcessFollowsLockdownMode)
{
    HTTPServer server({
        { "/mainframe"_s, { "<body>Mainframe<iframe src='https://b.com/subframe'></iframe></body>"_s } },
        { "/subframe"_s, { "<body>Subframe</body>"_s } },
    }, HTTPServer::Protocol::HttpsProxy);

    auto [lockdownWebView, lockdownNavigationDelegate] = loadPageForPrintProcess(server, true, true);
    computePagesForPrinting(lockdownWebView.get());
    auto lockdownPrintProcess = printProcessIdentifier(lockdownWebView.get());
    EXPECT_NE(lockdownPrintProcess, 0);

    auto [webView, navigationDelegate] = loadPageForPrintProcess(server, true, false, [lockdownWebView configuration].processPool);
    computePagesForPrinting(webView.get());
    auto printProcess = printProcessIdentifier(webView.get());
    EXPECT_NE(printProcess, 0);
    EXPECT_NE(printProcess, lockdownPrintProcess);

    computePagesForPrinting(lockdownWebView.get());
    EXPECT_EQ(printProcessIdentifier(lockdownWebView.get()), lockdownPrintProcess);
    EXPECT_EQ(printProcessIdentifier(webView.get()), printProcess);
    EXPECT_TRUE(processStillRunning(lockdownPrintProcess));
    EXPECT_TRUE(processStillRunning(printProcess));
}

TEST(SiteIsolation, PrintProcessIsRelaunchedAfterCrash)
{
    HTTPServer server({
        { "/mainframe"_s, { "<body>Mainframe<iframe src='https://b.com/subframe'></iframe></body>"_s } },
        { "/subframe"_s, { "<body>Subframe</body>"_s } },
    }, HTTPServer::Protocol::HttpsProxy);
    auto [webView, navigationDelegate] = loadPageForPrintProcess(server);

    createPDF(webView.get());
    auto printProcess = printProcessIdentifier(webView.get());
    EXPECT_NE(printProcess, 0);

    kill(printProcess, 9);
    EXPECT_TRUE(Util::waitFor([&] {
        return !printProcessIdentifier(webView.get());
    }));

    createPDF(webView.get());
    auto newPrintProcess = printProcessIdentifier(webView.get());
    EXPECT_NE(newPrintProcess, 0);
    EXPECT_NE(newPrintProcess, printProcess);
}

TEST(SiteIsolation, PrintProcessDrawsCreatedPDF)
{
    HTTPServer server({
        { "/mainframe"_s, { "<body>Mainframe<iframe src='https://b.com/subframe'></iframe></body>"_s } },
        { "/subframe"_s, { "<body>Subframe</body>"_s } },
    }, HTTPServer::Protocol::HttpsProxy);
    auto [webView, navigationDelegate] = loadPageForPrintProcess(server);

    auto [drawnInPrintProcess, drawnAfterPrintProcessFailed] = printProcessDrawingCounts(webView.get());
    RetainPtr data = createPDF(webView.get());
    ASSERT_NOT_NULL(data.get());
    expectPDFText(data.get(), @[ @"Mainframe", @"Subframe" ]);

    auto counts = printProcessDrawingCounts(webView.get());
    EXPECT_EQ(counts.first, drawnInPrintProcess + 1);
    EXPECT_EQ(counts.second, drawnAfterPrintProcessFailed);
}

TEST(SiteIsolation, PrintProcessDrawsLikeGPUProcess)
{
    HTTPServer server({
        { "/mainframe"_s, { "<body style='margin:0;print-color-adjust:exact'><div style='width:100px;height:50px;background:rgb(255,0,0)'></div><div style='width:200px;height:50px;background:linear-gradient(to right, blue, yellow)'></div><div style='width:100px;height:50px;border:5px dashed rgb(0,0,255);border-radius:20px'></div>Mainframe<br><iframe style='border:0;width:400px;height:200px' src='https://b.com/subframe'></iframe></body>"_s } },
        { "/subframe"_s, { "<body style='margin:0;print-color-adjust:exact'><div style='width:100px;height:50px;background:rgb(0,128,0);box-shadow:10px 10px 5px rgb(128,0,128)'></div>Subframe</body>"_s } },
    }, HTTPServer::Protocol::HttpsProxy);

    auto print = [&](bool enablePrintProcess) {
        auto [webView, navigationDelegate] = loadPageForPrintProcess(server, enablePrintProcess);
        if (enablePrintProcess) {
            computePagesForPrinting(webView.get());
            EXPECT_NE(printProcessIdentifier(webView.get()), 0);
        }
        auto [drawnInPrintProcess, drawnAfterPrintProcessFailed] = printProcessDrawingCounts(webView.get());
        RetainPtr data = drawPagesToPDFSynchronously(webView.get());
        auto counts = printProcessDrawingCounts(webView.get());
        EXPECT_EQ(counts.first, drawnInPrintProcess + (enablePrintProcess ? 1 : 0));
        EXPECT_EQ(counts.second, drawnAfterPrintProcessFailed);
        return data;
    };

    RetainPtr gpuProcessData = print(false);
    RetainPtr printProcessData = print(true);
    ASSERT_NOT_NULL(gpuProcessData.get());
    ASSERT_NOT_NULL(printProcessData.get());
    expectPDFText(printProcessData.get(), @[ @"Mainframe", @"Subframe" ]);

    auto isCloseTo = [](std::array<uint8_t, 3> color, std::array<uint8_t, 3> expected) {
        for (size_t i = 0; i < 3; ++i) {
            if (std::abs(color[i] - expected[i]) > 2)
                return false;
        }
        return true;
    };
    unsigned nonWhitePoints = 0;
    bool sawMainFrameRed = false;
    bool sawSubframeGreen = false;
    for (CGFloat y = 5; y < 600; y += 25) {
        for (CGFloat x = 5; x < 400; x += 25) {
            auto point = CGPointMake(x, y);
            auto color = pdfPageColorAtPoint(gpuProcessData.get(), 1, point);
            ASSERT_TRUE(color);
            EXPECT_TRUE(pdfPageHasColorAtPoint(printProcessData.get(), 1, point, *color)) << "at (" << x << ", " << y << ")";
            if (!isCloseTo(*color, { 255, 255, 255 }))
                ++nonWhitePoints;
            sawMainFrameRed |= isCloseTo(*color, { 255, 0, 0 });
            sawSubframeGreen |= isCloseTo(*color, { 0, 128, 0 });
        }
    }
    EXPECT_GE(nonWhitePoints, 20u);
    EXPECT_TRUE(sawMainFrameRed);
    EXPECT_TRUE(sawSubframeGreen);
}

TEST(SiteIsolation, PrintProcessDrawsDuringDOMPrint)
{
    HTTPServer server({
        { "/mainframe"_s, { "<body style='margin:0'>Mainframe<br><iframe style='border:0;width:400px;height:200px' src='https://b.com/subframe'></iframe></body>"_s } },
        { "/subframe"_s, { "<body style='margin:0'>Subframe</body>"_s } },
    }, HTTPServer::Protocol::HttpsProxy);
    auto [webView, navigationDelegate] = loadPageForPrintProcess(server);
    RetainPtr uiDelegate = adoptNS([DeferredPrintUIDelegate new]);
    [webView setUIDelegate:uiDelegate.get()];

    [webView evaluateJavaScript:@"window.print()" completionHandler:nil];
    RetainPtr<_WKFrameHandle> frame = [uiDelegate waitForPrintFrame];

    __block bool computedPages = false;
    [webView _computePagesForPrinting:frame.get() completionHandler:^{
        computedPages = true;
    }];
    Util::run(&computedPages);
    EXPECT_NE(printProcessIdentifier(webView.get()), 0);

    auto [drawnInPrintProcess, drawnAfterPrintProcessFailed] = printProcessDrawingCounts(webView.get());
    RetainPtr data = [webView _drawPagesToPDFSynchronouslyForTesting:frame.get() pageCount:1];
    [uiDelegate finishPrinting];
    ASSERT_NOT_NULL(data.get());
    expectPDFText(data.get(), @[ @"Mainframe", @"Subframe" ]);

    auto counts = printProcessDrawingCounts(webView.get());
    EXPECT_EQ(counts.first, drawnInPrintProcess + 1);
    EXPECT_EQ(counts.second, drawnAfterPrintProcessFailed);
}

TEST(SiteIsolation, PrintProcessDrawsImages)
{
    HTTPServer server({
        { "/mainframe"_s, { "<body>Mainframe<iframe src='https://b.com/subframe'></iframe></body>"_s } },
        { "/subframe"_s, { "<body>Subframe<canvas id='canvas' width='50' height='50'></canvas><script>document.getElementById('canvas').getContext('2d').fillRect(0, 0, 50, 50)</script></body>"_s } },
    }, HTTPServer::Protocol::HttpsProxy);
    auto [webView, navigationDelegate] = loadPageForPrintProcess(server);

    auto [drawnInPrintProcess, drawnAfterPrintProcessFailed] = printProcessDrawingCounts(webView.get());
    RetainPtr data = createPDF(webView.get());
    ASSERT_NOT_NULL(data.get());
    expectPDFText(data.get(), @[ @"Mainframe", @"Subframe" ]);

    auto counts = printProcessDrawingCounts(webView.get());
    EXPECT_EQ(counts.first, drawnInPrintProcess + 1);
    EXPECT_EQ(counts.second, drawnAfterPrintProcessFailed);
}

TEST(SiteIsolation, GPUProcessDrawsWhenPrintProcessDoesNotReply)
{
    HTTPServer server({
        { "/mainframe"_s, { "<body>Mainframe<iframe src='https://b.com/subframe'></iframe></body>"_s } },
        { "/subframe"_s, { "<body>Subframe</body>"_s } },
    }, HTTPServer::Protocol::HttpsProxy);
    auto [webView, navigationDelegate] = loadPageForPrintProcess(server);

    computePagesForPrinting(webView.get());
    auto printProcess = printProcessIdentifier(webView.get());
    ASSERT_NE(printProcess, 0);

    auto [drawnInPrintProcess, drawnAfterPrintProcessFailed] = printProcessDrawingCounts(webView.get());
    kill(printProcess, SIGSTOP);
    RetainPtr data = createPDF(webView.get());
    kill(printProcess, SIGCONT);
    ASSERT_NOT_NULL(data.get());
    expectPDFText(data.get(), @[ @"Mainframe", @"Subframe" ]);

    auto counts = printProcessDrawingCounts(webView.get());
    EXPECT_EQ(counts.first, drawnInPrintProcess);
    EXPECT_EQ(counts.second, drawnAfterPrintProcessFailed + 1);

    Util::runFor(100_ms);
    counts = printProcessDrawingCounts(webView.get());
    EXPECT_EQ(counts.first, drawnInPrintProcess);
    EXPECT_EQ(counts.second, drawnAfterPrintProcessFailed + 1);
}

} // namespace TestWebKitAPI

#if USE(RUNNINGBOARD)
namespace TestWebKitAPI {

TEST(SiteIsolation, PrintProcessIsInForegroundOnlyWhileDrawing)
{
    HTTPServer server({
        { "/mainframe"_s, { "<body>Mainframe<iframe src='https://b.com/subframe'></iframe></body>"_s } },
        { "/subframe"_s, { "<body>Subframe</body>"_s } },
    }, HTTPServer::Protocol::HttpsProxy);
    auto [webView, navigationDelegate] = loadPageForPrintProcess(server);

    auto isPrintProcessInForeground = [&] {
        return [[webView _printProcessAssertionTypeForTesting] isEqualToString:@"foreground"];
    };

    createPDF(webView.get());
    auto printProcess = printProcessIdentifier(webView.get());
    ASSERT_NE(printProcess, 0);
    EXPECT_TRUE(Util::waitFor([&] {
        return !isPrintProcessInForeground();
    }));
    EXPECT_NOT_NULL([webView _printProcessAssertionTypeForTesting]);

    kill(printProcess, SIGSTOP);
    __block bool done = false;
    [webView createPDFWithConfiguration:nil completionHandler:^(NSData *, NSError *) {
        done = true;
    }];
    EXPECT_TRUE(Util::waitFor(isPrintProcessInForeground));
    kill(printProcess, SIGCONT);
    Util::run(&done);

    EXPECT_TRUE(Util::waitFor([&] {
        return !isPrintProcessInForeground();
    }));
}

} // namespace TestWebKitAPI
#endif

namespace TestWebKitAPI {

static constexpr auto embeddedPDFMainframeHTML = "<body>Mainframe<iframe src='https://b.com/subframe' width='500' height='300'></iframe></body>"_s;

// Not <embed>, which Lockdown Mode disables.
static constexpr auto embeddedPDFSubframeHTML = "<body>Subframe<object data='/text.pdf' type='application/pdf' width='420' height='220'></object></body>"_s;

static NSString * const embeddedPDFText = @"Visit our website for details";

static HTTPResponse pdfWithTextResponse()
{
    return { { { "Content-Type"_s, "application/pdf"_s } }, testPDFDataWithLink().get() };
}

static bool pdfHasText(NSData *data, NSString *string)
{
    RetainPtr document = adoptNS([[TestPDFDocument alloc] initFromData:data]);
    return [[[document pageAtIndex:0] text] containsString:string];
}

static void waitForEmbeddedPDF(TestWKWebView *webView)
{
    EXPECT_TRUE(Util::waitFor([&] {
        RetainPtr data = createPDF(webView);
        return pdfHasText(data.get(), embeddedPDFText) || !imageBitsPerComponentOnFirstPage(data.get()).isEmpty();
    }));
}

TEST(SiteIsolation, PrintProcessDrawsEmbeddedPDFAsVectors)
{
    HTTPServer server({
        { "/mainframe"_s, { embeddedPDFMainframeHTML } },
        { "/subframe"_s, { embeddedPDFSubframeHTML } },
        { "/text.pdf"_s, pdfWithTextResponse() },
    }, HTTPServer::Protocol::HttpsProxy);
    auto [webView, navigationDelegate] = loadPageForPrintProcess(server, true, false, nil, false);
    waitForEmbeddedPDF(webView.get());

    auto [drawnInPrintProcess, drawnAfterPrintProcessFailed] = printProcessDrawingCounts(webView.get());
    RetainPtr data = createPDF(webView.get());
    ASSERT_NOT_NULL(data.get());
    expectPDFText(data.get(), @[ @"Mainframe", @"Subframe", embeddedPDFText ]);
    EXPECT_TRUE(imageBitsPerComponentOnFirstPage(data.get()).isEmpty());

    auto counts = printProcessDrawingCounts(webView.get());
    EXPECT_EQ(counts.first, drawnInPrintProcess + 1);
    EXPECT_EQ(counts.second, drawnAfterPrintProcessFailed);
}

// Where Lockdown Mode stops CoreGraphics from parsing PDFs, the page can't show the PDF and prints the
// page without it, like it does without Site Isolation. Elsewhere (iOS simulator), the PDF prints as vectors.
TEST(SiteIsolation, PrintProcessDrawsPageWithEmbeddedPDFInLockdownMode)
{
    HTTPServer server({
        { "/mainframe"_s, { embeddedPDFMainframeHTML } },
        { "/subframe"_s, { embeddedPDFSubframeHTML } },
        { "/text.pdf"_s, pdfWithTextResponse() },
    }, HTTPServer::Protocol::HttpsProxy);
    auto [webView, navigationDelegate] = loadPageForPrintProcess(server, true, true, nil, false);
    EXPECT_TRUE(Util::waitFor([&] {
        return printingLaunchesPrintProcess(webView.get());
    }));

    auto [drawnInPrintProcess, drawnAfterPrintProcessFailed] = printProcessDrawingCounts(webView.get());
    RetainPtr data = createPDF(webView.get());
    ASSERT_NOT_NULL(data.get());
    expectPDFText(data.get(), @[ @"Mainframe", @"Subframe" ]);
#if HAVE(LOCKDOWN_MODE_PDF_ADDITIONS)
    EXPECT_FALSE(pdfHasText(data.get(), embeddedPDFText));
#else
    EXPECT_TRUE(pdfHasText(data.get(), embeddedPDFText));
#endif
    EXPECT_TRUE(imageBitsPerComponentOnFirstPage(data.get()).isEmpty());

    auto counts = printProcessDrawingCounts(webView.get());
    EXPECT_EQ(counts.first, drawnInPrintProcess + 1);
    EXPECT_EQ(counts.second, drawnAfterPrintProcessFailed);
}

TEST(SiteIsolation, GPUProcessDrawsEmbeddedPDFAsImageWithoutPrintProcess)
{
    HTTPServer server({
        { "/mainframe"_s, { embeddedPDFMainframeHTML } },
        { "/subframe"_s, { embeddedPDFSubframeHTML } },
        { "/text.pdf"_s, pdfWithTextResponse() },
    }, HTTPServer::Protocol::HttpsProxy);
    auto [webView, navigationDelegate] = loadPageForPrintProcess(server, false, false, nil, false);
    waitForEmbeddedPDF(webView.get());

    RetainPtr data = createPDF(webView.get());
    ASSERT_NOT_NULL(data.get());
    expectPDFText(data.get(), @[ @"Mainframe", @"Subframe" ]);
    EXPECT_FALSE(pdfHasText(data.get(), embeddedPDFText));
    EXPECT_FALSE(imageBitsPerComponentOnFirstPage(data.get()).isEmpty());
}

TEST(SiteIsolation, GPUProcessDrawsEmbeddedPDFAsImageWhenPrintProcessDoesNotReply)
{
    HTTPServer server({
        { "/mainframe"_s, { embeddedPDFMainframeHTML } },
        { "/subframe"_s, { embeddedPDFSubframeHTML } },
        { "/text.pdf"_s, pdfWithTextResponse() },
    }, HTTPServer::Protocol::HttpsProxy);
    auto [webView, navigationDelegate] = loadPageForPrintProcess(server, true, false, nil, false);
    waitForEmbeddedPDF(webView.get());

    computePagesForPrinting(webView.get());
    auto printProcess = printProcessIdentifier(webView.get());
    ASSERT_NE(printProcess, 0);

    auto [drawnInPrintProcess, drawnAfterPrintProcessFailed] = printProcessDrawingCounts(webView.get());
    kill(printProcess, SIGSTOP);
    RetainPtr data = createPDF(webView.get());
    kill(printProcess, SIGCONT);
    ASSERT_NOT_NULL(data.get());
    expectPDFText(data.get(), @[ @"Mainframe", @"Subframe" ]);
    EXPECT_FALSE(pdfHasText(data.get(), embeddedPDFText));
    EXPECT_FALSE(imageBitsPerComponentOnFirstPage(data.get()).isEmpty());

    auto counts = printProcessDrawingCounts(webView.get());
    EXPECT_EQ(counts.first, drawnInPrintProcess);
    EXPECT_EQ(counts.second, drawnAfterPrintProcessFailed + 1);
}

} // namespace TestWebKitAPI
#endif
