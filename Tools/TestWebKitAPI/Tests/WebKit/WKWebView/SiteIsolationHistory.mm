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
#endif
#if PLATFORM(MAC)
#import "Helpers/mac/AppKitSPI.h"
#import <pal/spi/mac/NSApplicationSPI.h>
#import <pal/spi/mac/NSSpellCheckerSPI.h>
#endif
#if ENABLE(IMAGE_ANALYSIS)
#import "Helpers/cocoa/ImageAnalysisTestingUtilities.h"
#endif

namespace TestWebKitAPI {

static void checkProcessesTopDocumentURL(NSSet<_WKFrameTreeNode *> *trees, NSString *mainFrameTopDocumentURL, NSString *subframeTopDocumentURL)
{
    for (_WKFrameTreeNode *root in trees) {
        if (root.info._isLocalFrame)
            EXPECT_WK_STREQ(mainFrameTopDocumentURL, root._topDocumentURLForTesting.absoluteString);
        else
            EXPECT_WK_STREQ(subframeTopDocumentURL, root._topDocumentURLForTesting.absoluteString);
    }
}

static HTTPServer::ResponseMap suspendedReusedMainFrameResponses()
{
    HTTPServer::ResponseMap responses;
    responses.add("/example"_s, HTTPResponse("<script>w = window.open('https://webkit.org/webkit')</script>"_s));
    responses.add("/webkit"_s, HTTPResponse("hi"_s));
    responses.add("/coop"_s, HTTPResponse({ { "Content-Type"_s, "text/html"_s }, { "Cross-Origin-Opener-Policy"_s, "same-origin"_s } }, "coop"_s));
    responses.add("/destination"_s, HTTPResponse("destination"_s));
    return responses;
}

static void checkSameDocumentNavigationAfterSuspendingReusedMainFrame(NSString *sameDocumentNavigationScript)
{
    HTTPServer server(suspendedReusedMainFrameResponses(), HTTPServer::Protocol::HttpsProxy);

    auto [opener, opened] = openerAndOpenedViews(server);
    RetainPtr openedWebView = opened.webView;
    RetainPtr openedNavigationDelegate = opened.navigationDelegate;
    EXPECT_WK_STREQ([openedWebView _mainFrameURL].absoluteString, @"https://webkit.org/webkit");

    [openedWebView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://apple.com/coop"]]];
    [openedNavigationDelegate waitForDidFinishNavigation];
    EXPECT_WK_STREQ([openedWebView _mainFrameURL].absoluteString, @"https://apple.com/coop");

    [openedWebView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/destination"]]];
    [openedNavigationDelegate waitForDidFinishNavigation];

    EXPECT_WK_STREQ([openedWebView _mainFrameURL].absoluteString, @"https://example.com/destination");
    EXPECT_WK_STREQ(openedWebView.get().URL.absoluteString, @"https://example.com/destination");
    auto pidAfterNavigation = [openedWebView _webProcessIdentifier];

    [openedWebView objectByEvaluatingJavaScript:sameDocumentNavigationScript];

    EXPECT_TRUE(TestWebKitAPI::Util::waitFor([&] {
        return [[openedWebView _mainFrameURL].absoluteString isEqualToString:@"https://example.com/same_document"];
    }));
    EXPECT_WK_STREQ([openedWebView _mainFrameURL].absoluteString, @"https://example.com/same_document");
    EXPECT_WK_STREQ(openedWebView.get().URL.absoluteString, @"https://example.com/same_document");

    EXPECT_EQ(pidAfterNavigation, [openedWebView _webProcessIdentifier]);
}

TEST(SiteIsolation, ReplaceStateAfterSuspendingReusedMainFrame)
{
    checkSameDocumentNavigationAfterSuspendingReusedMainFrame(@"history.replaceState(null, null, '/same_document')");
}

TEST(SiteIsolation, PushStateAfterSuspendingReusedMainFrame)
{
    checkSameDocumentNavigationAfterSuspendingReusedMainFrame(@"history.pushState(null, null, '/same_document')");
}

TEST(SiteIsolation, QueryFramesStateAfterGoingBackToCachedPageWithIframe)
{
    HTTPServer server({
        { "/page1.html"_s, { "<iframe src='subframe.html'></iframe>"_s } },
        { "/page2.html"_s, { ""_s } },
        { "/subframe.html"_s, { "SubFrame"_s } }
    }, HTTPServer::Protocol::Http);

    auto runTest = [&](bool withSiteIsolation) {
        RetainPtr configuration = adoptNS([WKWebViewConfiguration new]);
        if (withSiteIsolation) {
            enableSiteIsolation(configuration.get());
            setFeatureEnabled(configuration.get(), @"MultiProcessBackForwardCacheEnabled", true);
        }
        RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectZero configuration:configuration.get()]);
        [webView synchronouslyLoadRequest:server.request("/page1.html"_s)];
        EXPECT_EQ(1u, [webView mainFrame].childFrames.count);
        RetainPtr<WKFrameInfo> childFrame = [webView mainFrame].childFrames.firstObject.info;
        [webView objectByEvaluatingJavaScript:@"window.__bfcacheMarker = true"];
        [webView objectByEvaluatingJavaScript:@"window.__iframeBfcacheMarker = true" inFrame:childFrame.get()];

        [webView synchronouslyLoadRequest:server.request("/page2.html"_s)];
        EXPECT_EQ(0u, [webView mainFrame].childFrames.count);

        [webView synchronouslyGoBack];
        EXPECT_EQ(1u, [webView mainFrame].childFrames.count);
        EXPECT_TRUE([[webView objectByEvaluatingJavaScript:@"window.__bfcacheMarker ? true : false"] boolValue]);
        EXPECT_TRUE([[webView objectByEvaluatingJavaScript:@"window.__iframeBfcacheMarker ? true : false" inFrame:[webView mainFrame].childFrames.firstObject.info] boolValue]);

        [webView synchronouslyGoForward];
        EXPECT_EQ(0u, [webView mainFrame].childFrames.count);

        [webView evaluateJavaScript:@"history.back()" completionHandler:nil];
        [webView _test_waitForDidFinishNavigation];
        EXPECT_EQ(1u, [webView mainFrame].childFrames.count);
        EXPECT_TRUE([[webView objectByEvaluatingJavaScript:@"window.__bfcacheMarker ? true : false"] boolValue]);
        EXPECT_TRUE([[webView objectByEvaluatingJavaScript:@"window.__iframeBfcacheMarker ? true : false" inFrame:[webView mainFrame].childFrames.firstObject.info] boolValue]);
    };
    runTest(true);
    runTest(false);
}

TEST(SiteIsolation, ShutDownFrameProcessesAfterNavigationBFCacheEnabled)
{
    HTTPServer server({
        { "/example"_s, { "<iframe src='https://webkit.org/webkit'></iframe>"_s } },
        { "/webkit"_s, { "hello"_s } },
        { "/apple"_s, { "hello"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    // With BFCache enabled (the default when Site Isolation is active), the
    // suspended iframe process is kept alive until the BFCache entry is
    // evicted. Verify that clearing the cache releases the process.
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server);

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    [navigationDelegate waitForDidFinishNavigation];
    pid_t iframePID = findFramePID(frameTrees(webView.get()).get(), FrameType::Remote);

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://apple.com/apple"]]];
    [navigationDelegate waitForDidFinishNavigation];

    // BFCache keeps the iframe process alive after navigation.
    EXPECT_TRUE(processStillRunning(iframePID));

    // Evicting the BFCache entry must release the suspended iframe process.
    [webView _clearBackForwardCache];
    while (processStillRunning(iframePID))
        Util::spinRunLoop();
}

TEST(SiteIsolation, LoadAlternateHTMLStringForFailedBackForwardNavigation)
{
    bool shouldFailWebKitLoad = false;
    HTTPServer server(HTTPServer::UseCoroutines::Yes, [&](Connection connection) -> ConnectionTask {
        while (1) {
            auto request = co_await connection.awaitableReceiveHTTPRequest();
            auto path = HTTPServer::parsePath(request);
            if (path == "/example"_s) {
                co_await connection.awaitableSend(HTTPResponse("example"_s).serialize());
                continue;
            }
            if (path == "/webkit"_s) {
                if (shouldFailWebKitLoad) {
                    connection.terminate();
                    co_return;
                }
                // The back/forward load must reach the server to fail.
                co_await connection.awaitableSend(HTTPResponse { { { "Content-Type"_s, "text/html"_s }, { "Cache-Control"_s, "no-store"_s } }, "webkit"_s }.serialize());
                continue;
            }
            if (path == "/apple"_s) {
                co_await connection.awaitableSend(HTTPResponse("apple"_s).serialize());
                continue;
            }
            EXPECT_FALSE(true);
        }
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr configuration = server.httpsProxyConfiguration();
    [configuration setProcessPool:processPoolWithBackForwardCacheDisabled().get()];
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(configuration, CGRectMake(0, 0, 800, 600));

    for (NSString *url in @[ @"https://example.com/example", @"https://webkit.org/webkit", @"https://apple.com/apple" ]) {
        [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:url]]];
        [navigationDelegate waitForDidFinishNavigation];
    }

    [webView goBack];
    [navigationDelegate waitForDidFinishNavigation];
    [webView goBack];
    [navigationDelegate waitForDidFinishNavigation];
    EXPECT_WK_STREQ([webView URL].absoluteString, "https://example.com/example");
    pid_t exampleProcess = [webView _webProcessIdentifier];

    shouldFailWebKitLoad = true;
    navigationDelegate.get().didFailProvisionalNavigation = ^(WKWebView *view, WKNavigation *, NSError *error) {
        NSURL *failingURL = error.userInfo[NSURLErrorFailingURLErrorKey];
        [view _loadAlternateHTMLString:@"error-page" baseURL:failingURL forUnreachableURL:failingURL];
    };
    [webView goForward];
    [navigationDelegate waitForDidFinishNavigation];
    navigationDelegate.get().didFailProvisionalNavigation = nil;

    EXPECT_WK_STREQ([webView URL].absoluteString, "https://webkit.org/webkit");
    EXPECT_WK_STREQ([webView objectByEvaluatingJavaScript:@"`${origin} ${document.body.textContent}`"], "https://webkit.org error-page");
    EXPECT_NE([webView _webProcessIdentifier], exampleProcess);

    RetainPtr backForwardList = [webView backForwardList];
    EXPECT_WK_STREQ([backForwardList currentItem].URL.absoluteString, "https://webkit.org/webkit");
    EXPECT_EQ([backForwardList backList].count, 1u);
    EXPECT_WK_STREQ([backForwardList backItem].URL.absoluteString, "https://example.com/example");
    EXPECT_EQ([backForwardList forwardList].count, 1u);
    EXPECT_WK_STREQ([backForwardList forwardItem].URL.absoluteString, "https://apple.com/apple");
    EXPECT_TRUE([webView canGoBack]);
    EXPECT_TRUE([webView canGoForward]);

    [webView goForward];
    [navigationDelegate waitForDidFinishNavigation];
    EXPECT_WK_STREQ([webView URL].absoluteString, "https://apple.com/apple");
    EXPECT_WK_STREQ([webView objectByEvaluatingJavaScript:@"document.body.textContent"], "apple");
    EXPECT_EQ([backForwardList backList].count, 2u);
    EXPECT_EQ([backForwardList forwardList].count, 0u);

    shouldFailWebKitLoad = false;
    [webView goBack];
    [navigationDelegate waitForDidFinishNavigation];
    EXPECT_WK_STREQ([webView URL].absoluteString, "https://webkit.org/webkit");
    EXPECT_WK_STREQ([webView objectByEvaluatingJavaScript:@"document.body.textContent"], "webkit");

    [webView goBack];
    [navigationDelegate waitForDidFinishNavigation];
    EXPECT_WK_STREQ([webView URL].absoluteString, "https://example.com/example");
    EXPECT_WK_STREQ([webView objectByEvaluatingJavaScript:@"document.body.textContent"], "example");
    EXPECT_EQ([backForwardList backList].count, 0u);
    EXPECT_EQ([backForwardList forwardList].count, 2u);
}

TEST(SiteIsolation, CanGoBackAfterLoadingAndNavigatingFrame)
{
    HTTPServer server({
        { "/example"_s, { "<iframe id='frame' src='https://webkit.org/source'></iframe>"_s } },
        { "/source"_s, { ""_s } },
        { "/destination"_s, { "<script> alert('done'); </script>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server);
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    [navigationDelegate waitForDidFinishNavigation];
    EXPECT_FALSE([webView canGoBack]);

    [webView evaluateJavaScript:@"location.href = 'https://webkit.org/destination'" inFrame:[webView firstChildFrame] completionHandler:nil];
    EXPECT_WK_STREQ([webView _test_waitForAlert], "done");
    EXPECT_TRUE([webView canGoBack]);
}

TEST(SiteIsolation, CanGoBackAfterNavigatingFrameCrossOrigin)
{
    HTTPServer server({
        { "/example"_s, { "<iframe id='frame' src='https://domain1.com/source'></iframe>"_s } },
        { "/source"_s, { ""_s } },
        { "/destination"_s, { "<script> alert('destination'); </script>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server);
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    [navigationDelegate waitForDidFinishNavigation];

    [webView evaluateJavaScript:@"location.href = 'https://domain2.com/destination'" inFrame:[webView firstChildFrame] completionHandler:nil];
    EXPECT_WK_STREQ([webView _test_waitForAlert], "destination");
    EXPECT_TRUE([webView canGoBack]);
}

TEST(SiteIsolation, RestoreSessionFromAnotherWebView)
{
    HTTPServer server({
        { "/example"_s, { "<iframe src='https://webkit.org/frame'></iframe>"_s } },
        { "/frame"_s, { "<script> alert('done'); </script>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);
    auto [webView1, navigationDelegate] = siteIsolatedViewAndDelegate(server);
    [webView1 loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    EXPECT_WK_STREQ([webView1 _test_waitForAlert], "done");

    auto [webView2, navigationDelegate2] = siteIsolatedViewAndDelegate(server);
    [webView2 _restoreSessionState:[webView1 _sessionState] andNavigate:YES];
    EXPECT_WK_STREQ([webView2 _test_waitForAlert], "done");
}

enum class SessionRestoreMethod : uint8_t { None, InPlace, NewWebView };

static void testNavigateIframeBackForward(NSString *navigationURL, SessionRestoreMethod restoreMethod)
{
    HTTPServer server({
        { "/example"_s, { "<iframe src='https://webkit.org/source'></iframe>"_s } },
        { "/source"_s, { "<script> alert('source'); </script>"_s } },
        { "/destination"_s, { "<script> alert('destination'); </script>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server);
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    EXPECT_WK_STREQ([webView _test_waitForAlert], "source");

    RetainPtr childFrame = [webView firstChildFrame];
    [webView evaluateJavaScript:[NSString stringWithFormat:@"location.href = '%@'", navigationURL] inFrame:childFrame.get() completionHandler:nil];
    EXPECT_WK_STREQ([webView _test_waitForAlert], "destination");

    switch (restoreMethod) {
    case SessionRestoreMethod::None:
        break;
    case SessionRestoreMethod::InPlace:
        [webView _restoreSessionState:[webView _sessionState] andNavigate:NO];
        break;
    case SessionRestoreMethod::NewWebView: {
        RetainPtr sessionState = [webView _sessionState];
        auto [newWebView, newNavigationDelegate] = siteIsolatedViewAndDelegate(server);
        [newWebView _restoreSessionState:sessionState.get() andNavigate:YES];
        EXPECT_WK_STREQ([newWebView _test_waitForAlert], "destination");
        webView = WTF::move(newWebView);
        navigationDelegate = WTF::move(newNavigationDelegate);
        break;
    }
    }

    childFrame = [webView firstChildFrame];

    [webView goBack];
    EXPECT_WK_STREQ("source", [webView _test_waitForAlert]);
    EXPECT_WK_STREQ("https://webkit.org/source", [webView objectByEvaluatingJavaScript:@"location.href" inFrame:childFrame.get()]);

    [webView goForward];
    EXPECT_WK_STREQ("destination", [webView _test_waitForAlert]);
    EXPECT_WK_STREQ(navigationURL, [webView objectByEvaluatingJavaScript:@"location.href" inFrame:childFrame.get()]);

    [webView goBack];
    EXPECT_WK_STREQ("source", [webView _test_waitForAlert]);
    EXPECT_WK_STREQ("https://webkit.org/source", [webView objectByEvaluatingJavaScript:@"location.href" inFrame:childFrame.get()]);
}

TEST(SiteIsolation, NavigateIframeSameOriginBackForward)
{
    testNavigateIframeBackForward(@"https://webkit.org/destination", SessionRestoreMethod::None);
}

TEST(SiteIsolation, NavigateIframeSameOriginBackForwardAfterSessionRestore)
{
    testNavigateIframeBackForward(@"https://webkit.org/destination", SessionRestoreMethod::InPlace);
}

TEST(SiteIsolation, NavigateIframeSameOriginBackForwardAfterSessionRestoreToNewWebView)
{
    testNavigateIframeBackForward(@"https://webkit.org/destination", SessionRestoreMethod::NewWebView);
}

TEST(SiteIsolation, NavigateIframeCrossOriginBackForward)
{
    testNavigateIframeBackForward(@"https://apple.com/destination", SessionRestoreMethod::None);
}

TEST(SiteIsolation, NavigateIframeCrossOriginBackForwardAfterSessionRestore)
{
    testNavigateIframeBackForward(@"https://apple.com/destination", SessionRestoreMethod::InPlace);
}

TEST(SiteIsolation, NavigateIframeCrossOriginBackForwardAfterSessionRestoreToNewWebView)
{
    testNavigateIframeBackForward(@"https://apple.com/destination", SessionRestoreMethod::NewWebView);
}

static void testCrossSiteIframeBackForwardEntryThenMainFrameBack(bool siteIsolationEnabled)
{
    HTTPServer server({
        { "/example"_s, { "<iframe src='https://webkit.org/form'></iframe>"_s } },
        { "/form"_s, { "<script>alert('form')</script><form method='GET' action='https://webkit.org/form'><input name='q' value='hello'></form>"_s } },
        { "/form?q=hello"_s, { "<script>alert('result')</script><p>result q=hello</p>"_s } },
        { "/page2"_s, { "<script>alert('page2')</script><p>page2</p>"_s } },
    }, HTTPServer::Protocol::HttpsProxy);
    auto [webView, navigationDelegate] = siteIsolationEnabled ? siteIsolatedViewAndDelegate(server) : viewAndDelegate(server);
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    EXPECT_WK_STREQ("form", [webView _test_waitForAlert]);

    // The cross-site iframe submits a GET form, creating a back/forward entry in the iframe's process.
    RetainPtr childFrame = [webView firstChildFrame];
    [webView evaluateJavaScript:@"document.forms[0].submit()" inFrame:childFrame.get() completionHandler:nil];
    EXPECT_WK_STREQ("result", [webView _test_waitForAlert]);
    EXPECT_WK_STREQ("https://webkit.org/form?q=hello", [webView objectByEvaluatingJavaScript:@"location.href" inFrame:[webView firstChildFrame]]);

    // The main frame navigates away, stacking a main-frame entry on top of the iframe entry.
    [webView evaluateJavaScript:@"location.href = 'https://example.com/page2'" completionHandler:nil];
    EXPECT_WK_STREQ("page2", [webView _test_waitForAlert]);
    EXPECT_WK_STREQ("https://example.com/page2", [webView objectByEvaluatingJavaScript:@"location.href"]);

    // Poll instead of waiting for an alert so the bug (a no-op Back) fails fast rather than hanging.
    [webView goBack];
    RetainPtr<NSString> mainURL;
    for (int i = 0; i < 50; i++) {
        mainURL = [webView objectByEvaluatingJavaScript:@"location.href"];
        if ([mainURL isEqualToString:@"https://example.com/example"])
            break;
        Util::runFor(0.1_s);
    }
    EXPECT_WK_STREQ("https://example.com/example", mainURL.get());
    EXPECT_WK_STREQ("https://webkit.org/form?q=hello", [webView objectByEvaluatingJavaScript:@"location.href" inFrame:[webView firstChildFrame]]);
}

TEST(SiteIsolation, CrossSiteIframeBackForwardEntryThenMainFrameBackTraverses)
{
    testCrossSiteIframeBackForwardEntryThenMainFrameBack(true);
}

TEST(SiteIsolation, CrossSiteIframeBackForwardEntryThenMainFrameBackTraversesWithoutSiteIsolation)
{
    testCrossSiteIframeBackForwardEntryThenMainFrameBack(false);
}

TEST(SiteIsolation, NestedCrossSiteIframeBackForwardEntryThenMainFrameBackTraverses)
{
    HTTPServer server({
        { "/example"_s, { "<iframe src='https://webkit.org/nest'></iframe>"_s } },
        { "/nest"_s, { "<iframe src='https://a.com/original'></iframe>"_s } },
        { "/original"_s, { "<script>alert('original')</script>"_s } },
        { "/navigated"_s, { "<script>alert('navigated')</script>"_s } },
        { "/page2"_s, { "<script>alert('page2')</script><p>page2</p>"_s } },
    }, HTTPServer::Protocol::HttpsProxy);
    // Without this, goBack resurrects the suspended page instead of rebuilding the frame tree.
    RetainPtr configuration = server.httpsProxyConfiguration();
    configuration.get().processPool = processPoolWithBackForwardCacheDisabled().get();
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(configuration);
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    EXPECT_WK_STREQ("original", [webView _test_waitForAlert]);

    RetainPtr<_WKFrameTreeNode> nestedChildFrame = [webView mainFrame].childFrames.firstObject.childFrames.firstObject;
    [webView evaluateJavaScript:@"location.href = 'https://a.com/navigated'" inFrame:[nestedChildFrame info] completionHandler:nil];
    EXPECT_WK_STREQ("navigated", [webView _test_waitForAlert]);
    EXPECT_WK_STREQ("https://a.com/navigated", [webView objectByEvaluatingJavaScript:@"location.href" inFrame:[nestedChildFrame info]]);

    [webView evaluateJavaScript:@"location.href = 'https://example.com/page2'" completionHandler:nil];
    EXPECT_WK_STREQ("page2", [webView _test_waitForAlert]);
    EXPECT_WK_STREQ("https://example.com/page2", [webView objectByEvaluatingJavaScript:@"location.href"]);

    // Poll rather than wait for an alert, so a regression fails fast instead of hanging.
    [webView goBack];
    RetainPtr<NSString> mainURL;
    for (int i = 0; i < 50; i++) {
        mainURL = [webView objectByEvaluatingJavaScript:@"location.href"];
        if ([mainURL isEqualToString:@"https://example.com/example"])
            break;
        Util::runFor(0.1_s);
    }
    EXPECT_WK_STREQ("https://example.com/example", mainURL.get());

    RetainPtr<NSString> nestedChildURL;
    for (int i = 0; i < 50; i++) {
        nestedChildFrame = [webView mainFrame].childFrames.firstObject.childFrames.firstObject;
        nestedChildURL = [webView objectByEvaluatingJavaScript:@"location.href" inFrame:[nestedChildFrame info]];
        if ([nestedChildURL isEqualToString:@"https://a.com/navigated"])
            break;
        Util::runFor(0.1_s);
    }
    EXPECT_WK_STREQ("https://a.com/navigated", nestedChildURL.get());
}

static void testNestedIframeBackForwardAfterSessionRestore(NSString *navigationURL, SessionRestoreMethod restoreMethod)
{
    HTTPServer server({
        { "/example"_s, { "<iframe src='https://webkit.org/nest'></iframe>"_s } },
        { "/nest"_s, { "<iframe src='https://a.com/source'></iframe>"_s } },
        { "/source"_s, { "<script> alert('source'); </script>"_s } },
        { "/destination"_s, { "<script> alert('destination'); </script>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server);
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    EXPECT_WK_STREQ([webView _test_waitForAlert], "source");

    RetainPtr<_WKFrameTreeNode> nestedChildFrame = [webView mainFrame].childFrames.firstObject.childFrames.firstObject;
    [webView evaluateJavaScript:[NSString stringWithFormat:@"location.href = '%@'", navigationURL] inFrame:[nestedChildFrame info] completionHandler:nil];
    EXPECT_WK_STREQ([webView _test_waitForAlert], "destination");

    switch (restoreMethod) {
    case SessionRestoreMethod::None:
        break;
    case SessionRestoreMethod::InPlace:
        [webView _restoreSessionState:[webView _sessionState] andNavigate:NO];
        break;
    case SessionRestoreMethod::NewWebView: {
        RetainPtr sessionState = [webView _sessionState];
        auto [newWebView, newNavigationDelegate] = siteIsolatedViewAndDelegate(server);
        [newWebView _restoreSessionState:sessionState.get() andNavigate:YES];
        EXPECT_WK_STREQ([newWebView _test_waitForAlert], "destination");
        webView = WTF::move(newWebView);
        navigationDelegate = WTF::move(newNavigationDelegate);
        break;
    }
    }

    nestedChildFrame = [webView mainFrame].childFrames.firstObject.childFrames.firstObject;

    [webView goBack];
    EXPECT_WK_STREQ("source", [webView _test_waitForAlert]);
    EXPECT_WK_STREQ("https://a.com/source", [webView objectByEvaluatingJavaScript:@"location.href" inFrame:[nestedChildFrame info]]);

    [webView goForward];
    EXPECT_WK_STREQ("destination", [webView _test_waitForAlert]);
    EXPECT_WK_STREQ(navigationURL, [webView objectByEvaluatingJavaScript:@"location.href" inFrame:[nestedChildFrame info]]);

    [webView goBack];
    EXPECT_WK_STREQ("source", [webView _test_waitForAlert]);
    EXPECT_WK_STREQ("https://a.com/source", [webView objectByEvaluatingJavaScript:@"location.href" inFrame:[nestedChildFrame info]]);
}

TEST(SiteIsolation, NestedIframeCrossOriginBackForwardAfterSessionRestore)
{
    testNestedIframeBackForwardAfterSessionRestore(@"https://apple.com/destination", SessionRestoreMethod::InPlace);
}

TEST(SiteIsolation, NestedIframeCrossOriginBackForwardAfterSessionRestoreToNewWebView)
{
    testNestedIframeBackForwardAfterSessionRestore(@"https://apple.com/destination", SessionRestoreMethod::NewWebView);
}

TEST(SiteIsolation, CancelledChildAsyncBackForwardNotifiesParent)
{
    HTTPServer server({
        { "/page0"_s, { "<p>page0</p><iframe src='https://example.com/child0'></iframe><script>window.onload=()=>alert('page0-loaded')</script>"_s } },
        { "/page1"_s, { "<p>page1</p><iframe src='https://example.com/child1'></iframe><script>window.onload=()=>alert('page1-loaded')</script>"_s } },
        { "/child0"_s, { "<p>child0</p>"_s } },
        { "/child1"_s, { "<p>child1</p>"_s } },
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr processPoolConfiguration = adoptNS([[_WKProcessPoolConfiguration alloc] init]);
    // Disabling BFCache so going back will perform a fresh load of page0.
    processPoolConfiguration.get().pageCacheEnabled = NO;
    RetainPtr processPool = adoptNS([[WKProcessPool alloc] _initWithConfiguration:processPoolConfiguration.get()]);
    RetainPtr configuration = server.httpsProxyConfiguration();
    [configuration setProcessPool:processPool.get()];

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(configuration.get());

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/page0"]]];
    EXPECT_WK_STREQ([webView _test_waitForAlert], "page0-loaded");
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/page1"]]];
    EXPECT_WK_STREQ([webView _test_waitForAlert], "page1-loaded");

    __block bool interceptedChildPolicy = false;
    RetainPtr capturedWebView = webView;
    [navigationDelegate setDecidePolicyForNavigationAction:^(WKNavigationAction *action, void (^decisionHandler)(WKNavigationActionPolicy)) {
        if (!action.targetFrame.isMainFrame && action.navigationType == WKNavigationTypeBackForward && !interceptedChildPolicy) {
            interceptedChildPolicy = true;
            // Inject a cross-document navigation while the child is Pending.
            [capturedWebView evaluateJavaScript:@"frames[0].location = 'https://example.com/injected'" completionHandler:^(id, NSError *) {
                decisionHandler(WKNavigationActionPolicyAllow);
            }];
            return;
        }
        // Deny the injected navigation so it never commits. This prevents didBeginDocument()
        // from accidentally unblocking the parent.
        if (!action.targetFrame.isMainFrame && interceptedChildPolicy) {
            decisionHandler(WKNavigationActionPolicyCancel);
            return;
        }
        decisionHandler(WKNavigationActionPolicyAllow);
    }];

    [webView goBack];
    EXPECT_WK_STREQ([webView _test_waitForAlert], "page0-loaded");
}

TEST(SiteIsolation, CrossSiteIframeReplaceKeepsItemURLBeforeCommit)
{
    HTTPServer server({
        { "/example"_s, { "<iframe src='https://webkit.org/a'></iframe><iframe src='https://example.com/b'></iframe>"_s } },
        { "/a"_s, { "a"_s } },
        { "/b"_s, { "b"_s } },
        { "/c"_s, { HTTPResponse::Behavior::NeverSendResponse } },
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server, CGRectMake(0, 0, 800, 600));
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    [navigationDelegate waitForDidFinishNavigation];
    RetainPtr webKitFrame = [webView firstChildFrame];

    __block bool startedProvisionalLoad = false;
    navigationDelegate.get().didStartProvisionalLoadWithRequestInFrame = ^(WKWebView *, NSURLRequest *request, WKFrameInfo *) {
        if ([request.URL.path isEqualToString:@"/c"])
            startedProvisionalLoad = true;
    };
    [webView evaluateJavaScript:@"frames[1].location.replace('https://webkit.org/c')" completionHandler:nil];
    Util::run(&startedProvisionalLoad);

    __block BlockPtr<void()> dismissAlert;
    RetainPtr uiDelegate = adoptNS([TestUIDelegate new]);
    uiDelegate.get().runJavaScriptAlertPanelWithMessage = ^(WKWebView *, NSString *, WKFrameInfo *, void (^completionHandler)(void)) {
        dismissAlert = makeBlockPtr(completionHandler);
    };
    [webView setUIDelegate:uiDelegate.get()];

    // Removing the view from its window makes both processes save state to the frame's history item. Hold the
    // webkit.org process in an alert so it does so after the example.com process, which still has the frame's document.
    [webView evaluateJavaScript:@"alert()" inFrame:webKitFrame.get() inContentWorld:WKContentWorld.pageWorld completionHandler:nil];
    while (!dismissAlert)
        Util::spinRunLoop();
    [webView removeFromSuperview];
    EXPECT_TRUE(Util::waitFor([&] {
        return [[webView objectByEvaluatingJavaScript:@"document.visibilityState"] isEqualToString:@"hidden"];
    }));
    dismissAlert();
    EXPECT_TRUE(Util::waitFor([&] {
        return [[webView objectByEvaluatingJavaScript:@"document.visibilityState" inFrame:webKitFrame.get()] isEqualToString:@"hidden"];
    }));

    EXPECT_TRUE([[[webView backForwardList] _loggingStringForTesting] containsString:@"URL:https://example.com/b,"]);
}

TEST(SiteIsolation, ValidateSessionRestoreWithoutNavigating)
{
    HTTPServer server({
        { "/example"_s, { "<iframe src='https://webkit.org/source'></iframe>"_s } },
        { "/source"_s, { "<script> alert('source'); </script>"_s } },
        { "/destination"_s, { "<script> alert('destination'); </script>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [normalView, normalNavigationDelegate] = viewAndDelegate(server);
    auto [isolatedView, isolatedNavigationDelegate] = siteIsolatedViewAndDelegate(server);

    [normalView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    EXPECT_WK_STREQ([normalView _test_waitForAlert], "source");

    [isolatedView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    EXPECT_WK_STREQ([isolatedView _test_waitForAlert], "source");

    RetainPtr childFrame = [normalView firstChildFrame];
    NSString *navigationURL = @"https://apple.com/destination";
    [normalView evaluateJavaScript:[NSString stringWithFormat:@"location.href = '%@'", navigationURL] inFrame:childFrame.get() completionHandler:nil];
    EXPECT_WK_STREQ([normalView _test_waitForAlert], "destination");

    childFrame = [isolatedView firstChildFrame];
    [isolatedView evaluateJavaScript:[NSString stringWithFormat:@"location.href = '%@'", navigationURL] inFrame:childFrame.get() completionHandler:nil];
    EXPECT_WK_STREQ([isolatedView _test_waitForAlert], "destination");

    RetainPtr normalSessionState = [normalView _sessionState];
    RetainPtr isolatedSessionState = [isolatedView _sessionState];

    // FIXME: These two session states should be equal, but are not.
    // This is because the fidelity of the back/forward list in the UI process is wrong with site isolation on.
    // You should also be able to do a deep comparison of the WKBackForwardListItems here for equality, but cannot for the same reason.
    // Covered by https://bugs.webkit.org/show_bug.cgi?id=300832
    //
    // EXPECT_TRUE([isolatedSessionState isEqualForTesting:normalSessionState.get()]);

    // Meanwhile, we can verify that the the session state generated by a normal web view successfully restores into an isolated view,
    // and that the isolated view will succesfully recreate that same session state.
    [isolatedView _restoreSessionState:normalSessionState.get() andNavigate:NO];
    RetainPtr newIsolatedSessionState = [isolatedView _sessionState];

    EXPECT_TRUE([newIsolatedSessionState isEqualForTesting:normalSessionState.get()]);
}

TEST(SiteIsolation, BackNavigationOverCrossSiteIframeWithoutBFCache)
{
    HTTPServer server({
        { "/example"_s, { "<iframe src='https://webkit.org/a'></iframe>"_s } },
        { "/a"_s, { "<script> alert('a'); </script>"_s } },
        { "/b"_s, { "<script> alert('b'); </script>"_s } },
        { "/c"_s, { "<script> alert('c'); </script>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);
    RetainPtr processPoolConfiguration = adoptNS([[_WKProcessPoolConfiguration alloc] init]);
    processPoolConfiguration.get().pageCacheEnabled = NO;
    RetainPtr processPool = adoptNS([[WKProcessPool alloc] _initWithConfiguration:processPoolConfiguration.get()]);
    RetainPtr webViewConfiguration = server.httpsProxyConfiguration();
    [webViewConfiguration setProcessPool:processPool.get()];

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(webViewConfiguration.get());
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    EXPECT_WK_STREQ("a", [webView _test_waitForAlert]);

    [webView evaluateJavaScript:@"location.href = 'https://webkit.org/b'" inFrame:[webView firstChildFrame] completionHandler:nil];
    EXPECT_WK_STREQ("b", [webView _test_waitForAlert]);

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://apple.com/c"]]];
    EXPECT_WK_STREQ("c", [webView _test_waitForAlert]);

    [webView goBack];
    EXPECT_WK_STREQ("b", [webView _test_waitForAlert]);
}

TEST(SiteIsolation, GoBackToPageWithIframe)
{
    HTTPServer server({
        { "/a"_s, { "<iframe src='https://frame.com/frame'></iframe>"_s } },
        { "/b"_s, { ""_s } },
        { "/frame"_s, { ""_s } }
    }, HTTPServer::Protocol::HttpsProxy);
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server);

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://a.com/a"]]];
    [navigationDelegate waitForDidFinishNavigationAndLoadInSubframe];

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://b.com/b"]]];
    [navigationDelegate waitForDidFinishNavigation];

    [webView goBack];
    [navigationDelegate waitForDidFinishNavigation];
    Vector<ExpectedFrameTree> expectedAfterGoBack = {
        { "https://a.com"_s, { { RemoteFrame } } },
        { RemoteFrame, { { "https://frame.com"_s } } },
    };
    while (!frameTreesMatch(frameTrees(webView.get()).get(), Vector<ExpectedFrameTree> { expectedAfterGoBack }))
        TestWebKitAPI::Util::spinRunLoop();
    checkFrameTreesInProcesses(webView.get(), WTF::move(expectedAfterGoBack));
}

TEST(SiteIsolation, GoBackToPageWithIframeBFCache)
{
    // Same scenario as GoBackToPageWithIframe but with BFCache active. The
    // goBack should restore a.com from BFCache (verified via __bfcacheMarker)
    // rather than reload it. The cross-site frame.com iframe process is
    // suspended across the cross-site navigation and restored alongside a.com,
    // so the post-restore tree matches the pre-BFCache shape (a.com tree +
    // frame.com tree). The cross-site navigation broadcasts b.com's top document
    // sync data to the suspended frame.com iframe process; without re-establishing
    // the authoritative main-frame URL/origin on restore, the iframe's first
    // party for cookies resolves to b.com, the NetworkProcess denies cookie
    // access, and the iframe process is terminated. The test reads the iframe's
    // marker and document.cookie after restore to confirm the iframe document
    // survived and its first-party-for-cookies access still works.
    HTTPServer server({
        { "/a"_s, { "<iframe src='https://frame.com/frame'></iframe>"_s } },
        { "/b"_s, { ""_s } },
        { "/frame"_s, { ""_s } }
    }, HTTPServer::Protocol::HttpsProxy);
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server);

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://a.com/a"]]];
    [navigationDelegate waitForDidFinishNavigationAndLoadInSubframe];
    [webView objectByEvaluatingJavaScript:@"window.__bfcacheMarker = true"];
    // Mark the cross-site frame.com iframe document before navigating away. After restore we read
    // it back from the iframe scope: the marker proves the iframe document survived in BFCache
    // (rather than being reloaded), which requires the iframe process to still be alive.
    [webView objectByEvaluatingJavaScript:@"window.__iframeBfcacheMarker = true" inFrame:[webView firstChildFrame]];

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://b.com/b"]]];
    [navigationDelegate waitForDidFinishNavigation];

    [webView goBack];
    [navigationDelegate waitForDidFinishNavigation];

    Vector<ExpectedFrameTree> expectedAfterGoBack = {
        { "https://a.com"_s, { { RemoteFrame } } },
        { RemoteFrame, { { "https://frame.com"_s } } },
    };
    while (!frameTreesMatch(frameTrees(webView.get()).get(), Vector<ExpectedFrameTree> { expectedAfterGoBack }))
        TestWebKitAPI::Util::spinRunLoop();

    EXPECT_TRUE([[webView objectByEvaluatingJavaScript:@"window.__bfcacheMarker ? true : false"] boolValue]);
    // The iframe document was restored from BFCache (not reloaded), so its marker is still set.
    EXPECT_TRUE([[webView objectByEvaluatingJavaScript:@"window.__iframeBfcacheMarker ? true : false" inFrame:[webView firstChildFrame]] boolValue]);
    // Reading document.cookie from the iframe scope exercises the first-party-for-cookies path that
    // previously terminated the restored iframe process. With the fix the iframe's first party
    // resolves to the a.com main frame, so the NetworkProcess allows the access and the read
    // returns a (non-nil) value instead of terminating the process.
    EXPECT_NOT_NULL([webView objectByEvaluatingJavaScript:@"String(document.cookie)" inFrame:[webView firstChildFrame]]);
    checkFrameTreesInProcesses(webView.get(), WTF::move(expectedAfterGoBack));
}

TEST(SiteIsolation, BFCacheRestoredIframeIsVisibleAndFiresPageShow)
{
    auto iframeHTML = "<script>"
        "  window.__pageshowCount = 0;"
        "  window.__pageshowPersisted = null;"
        "  window.addEventListener('pageshow', (event) => {"
        "    window.__pageshowCount++;"
        "    window.__pageshowPersisted = event.persisted;"
        "  });"
        "</script>"_s;
    auto mainHTML = "<script>"
        "  window.__pageshowCount = 0;"
        "  window.addEventListener('pageshow', () => { window.__pageshowCount++ });"
        "</script>"
        "<iframe src='https://frame.com/frame'></iframe>"_s;

    HTTPServer server({
        { "/a"_s, { mainHTML } },
        { "/b"_s, { ""_s } },
        { "/frame"_s, { iframeHTML } }
    }, HTTPServer::Protocol::HttpsProxy);
    auto *configuration = server.httpsProxyConfiguration();
    setFeatureEnabled(configuration, @"MultiProcessBackForwardCacheEnabled", true);
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(configuration, CGRectMake(0, 0, 800, 600));

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://a.com/a"]]];
    [navigationDelegate waitForDidFinishNavigationAndLoadInSubframe];

    [webView objectByEvaluatingJavaScript:@"window.__marker = true" inFrame:[webView firstChildFrame]];
    EXPECT_EQ(1, [[webView objectByEvaluatingJavaScript:@"window.__pageshowCount" inFrame:[webView firstChildFrame]] intValue]);
    EXPECT_WK_STREQ([webView objectByEvaluatingJavaScript:@"document.visibilityState" inFrame:[webView firstChildFrame]], "visible");

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://b.com/b"]]];
    [navigationDelegate waitForDidFinishNavigation];

    [webView goBack];
    [navigationDelegate waitForDidFinishNavigation];

    Vector<ExpectedFrameTree> expectedAfterGoBack = {
        { "https://a.com"_s, { { RemoteFrame } } },
        { RemoteFrame, { { "https://frame.com"_s } } },
    };
    while (!frameTreesMatch(frameTrees(webView.get()).get(), Vector<ExpectedFrameTree> { expectedAfterGoBack }))
        TestWebKitAPI::Util::spinRunLoop();

    EXPECT_TRUE([[webView objectByEvaluatingJavaScript:@"window.__marker ? true : false" inFrame:[webView firstChildFrame]] boolValue]);

    EXPECT_TRUE(TestWebKitAPI::Util::waitFor([&] {
        return [[webView objectByEvaluatingJavaScript:@"window.__pageshowCount" inFrame:[webView firstChildFrame]] intValue] == 2;
    }));
    EXPECT_TRUE([[webView objectByEvaluatingJavaScript:@"window.__pageshowPersisted === true" inFrame:[webView firstChildFrame]] boolValue]);

    EXPECT_WK_STREQ([webView objectByEvaluatingJavaScript:@"document.visibilityState" inFrame:[webView firstChildFrame]], "visible");
    EXPECT_FALSE([[webView objectByEvaluatingJavaScript:@"document.hidden" inFrame:[webView firstChildFrame]] boolValue]);

    EXPECT_EQ(2, [[webView objectByEvaluatingJavaScript:@"window.__pageshowCount"] intValue]);
    EXPECT_WK_STREQ([webView objectByEvaluatingJavaScript:@"document.visibilityState"], "visible");
}

TEST(SiteIsolation, BFCacheRestoredIframeWaitsForMainFrameCommit)
{
    auto recordMessages = "<script>"
        "  window.__messages = [];"
        "  window.addEventListener('message', (event) => window.__messages.push(event.data));"
        "</script>"_s;
    auto iframeHTML = "<script>"
        "  window.addEventListener('pageshow', (event) => {"
        "    if (event.persisted)"
        "      top.postMessage('restored', '*');"
        "  });"
        "</script>"_s;

    HTTPServer server({
        { "/a"_s, { makeString(recordMessages, "<iframe src='https://frame.com/frame'></iframe>"_s) } },
        { "/b"_s, { recordMessages } },
        { "/frame"_s, { iframeHTML } }
    }, HTTPServer::Protocol::HttpsProxy);
    auto *configuration = server.httpsProxyConfiguration();
    setFeatureEnabled(configuration, @"MultiProcessBackForwardCacheEnabled", true);
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(configuration);

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://a.com/a"]]];
    [navigationDelegate waitForDidFinishNavigationAndLoadInSubframe];

    // Same-site, so the main frame stays in its process and a.com/a goes into its back/forward cache.
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://a.com/b"]]];
    [navigationDelegate waitForDidFinishNavigation];

    __block BlockPtr<void(WKNavigationActionPolicy)> heldDecision;
    navigationDelegate.get().decidePolicyForNavigationAction = ^(WKNavigationAction *action, void (^completionHandler)(WKNavigationActionPolicy)) {
        if (action.navigationType == WKNavigationTypeBackForward && action.targetFrame.isMainFrame) {
            heldDecision = makeBlockPtr(completionHandler);
            return;
        }
        completionHandler(WKNavigationActionPolicyAllow);
    };

    [webView goBack];
    EXPECT_TRUE(TestWebKitAPI::Util::waitFor(^{
        return !!heldDecision;
    }));

    // While the main frame's policy decision is pending, the restored iframe must not run script.
    TestWebKitAPI::Util::runFor(0.5_s);
    EXPECT_EQ(0, [[webView objectByEvaluatingJavaScript:@"window.__messages.length"] intValue]);

    heldDecision(WKNavigationActionPolicyAllow);
    [navigationDelegate waitForDidFinishNavigation];

    EXPECT_TRUE(TestWebKitAPI::Util::waitFor([&] {
        return [[webView objectByEvaluatingJavaScript:@"window.__messages.length"] intValue] == 1;
    }));
    EXPECT_WK_STREQ([webView objectByEvaluatingJavaScript:@"window.__messages[0]"], "restored");
    EXPECT_WK_STREQ([webView objectByEvaluatingJavaScript:@"location.pathname"], "/a");
}

TEST(SiteIsolation, BFCacheRestoredCrossSiteIframeCompletesAndUpdatesNavigationAPI)
{
    auto iframeHTML = "<script>"
        "  window.__pageshowPersisted = false;"
        "  window.addEventListener('pageshow', (event) => { window.__pageshowPersisted = event.persisted; });"
        "</script>"_s;

    HTTPServer server({
        { "/a"_s, { "<iframe src='https://frame.com/frame'></iframe>"_s } },
        { "/b"_s, { ""_s } },
        { "/frame"_s, { iframeHTML } },
        { "/refreshed"_s, { ""_s } }
    }, HTTPServer::Protocol::HttpsProxy);
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server);

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://a.com/a"]]];
    [navigationDelegate waitForDidFinishNavigationAndLoadInSubframe];

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://b.com/b"]]];
    [navigationDelegate waitForDidFinishNavigation];

    [webView goBack];
    [navigationDelegate waitForDidFinishNavigation];

    // The iframe document was restored from the back/forward cache, not reloaded.
    RetainPtr<WKFrameInfo> childFrame;
    EXPECT_TRUE(TestWebKitAPI::Util::waitFor([&] {
        childFrame = [webView firstChildFrame];
        return childFrame && [[webView objectByEvaluatingJavaScript:@"window.__pageshowPersisted === true" inFrame:childFrame.get()] boolValue];
    }));

    // Restoring the page is a traversal for every frame in it.
    EXPECT_WK_STREQ("traverse", [webView stringByEvaluatingJavaScript:@"String(navigation.activation?.navigationType)" inFrame:childFrame.get()]);

    // A meta refresh only starts its timer once the frame has completed loading.
    [webView objectByEvaluatingJavaScript:@"(() => {"
        @"  const meta = document.createElement('meta');"
        @"  meta.httpEquiv = 'refresh';"
        @"  meta.content = '0;url=/refreshed';"
        @"  document.head.appendChild(meta);"
        @"})(); true" inFrame:childFrame.get()];
    EXPECT_TRUE(TestWebKitAPI::Util::waitFor([&] {
        return [[webView firstChildFrame].request.URL.absoluteString isEqualToString:@"https://frame.com/refreshed"];
    }, 50));
}

TEST(SiteIsolation, BFCacheRestoredSameSiteIframeUnderCrossSiteIframeUpdatesNavigationAPI)
{
    HTTPServer server({
        { "/a"_s, { "<iframe src='https://frame.com/frame'></iframe>"_s } },
        { "/b"_s, { ""_s } },
        { "/frame"_s, { "<iframe src='https://a.com/nested'></iframe>"_s } },
        { "/nested"_s, { ""_s } },
        { "/refreshed"_s, { ""_s } }
    }, HTTPServer::Protocol::HttpsProxy);
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server);

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://a.com/a"]]];
    [navigationDelegate waitForDidFinishNavigationAndLoadInSubframe];
    EXPECT_TRUE(TestWebKitAPI::Util::waitFor([&] {
        return [webView mainFrame].childFrames.firstObject.childFrames.count == 1;
    }));

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://b.com/b"]]];
    [navigationDelegate waitForDidFinishNavigation];

    [webView goBack];
    [navigationDelegate waitForDidFinishNavigation];

    // a.com/nested is hosted in the main frame's process, but its parent frame.com/frame is not.
    RetainPtr<WKFrameInfo> nestedFrame;
    EXPECT_TRUE(TestWebKitAPI::Util::waitFor([&] {
        nestedFrame = [webView mainFrame].childFrames.firstObject.childFrames.firstObject.info;
        return !!nestedFrame;
    }));
    EXPECT_WK_STREQ("traverse", [webView stringByEvaluatingJavaScript:@"String(navigation.activation?.navigationType)" inFrame:nestedFrame.get()]);
    EXPECT_WK_STREQ("traverse", [webView stringByEvaluatingJavaScript:@"String(navigation.activation?.navigationType)" inFrame:[webView firstChildFrame]]);
    EXPECT_WK_STREQ("traverse", [webView stringByEvaluatingJavaScript:@"String(navigation.activation?.navigationType)"]);

    [webView objectByEvaluatingJavaScript:@"(() => {"
        @"  const meta = document.createElement('meta');"
        @"  meta.httpEquiv = 'refresh';"
        @"  meta.content = '0;url=/refreshed';"
        @"  document.head.appendChild(meta);"
        @"})(); true" inFrame:nestedFrame.get()];
    EXPECT_TRUE(TestWebKitAPI::Util::waitFor([&] {
        return [[webView mainFrame].childFrames.firstObject.childFrames.firstObject.info.request.URL.absoluteString isEqualToString:@"https://a.com/refreshed"];
    }, 50));
}

TEST(SiteIsolation, BFCacheSameSitePageChangesTopDocumentURL)
{
    HTTPServer server({
        { "/withframe"_s, { "<iframe src='https://b.com/text'></iframe>"_s } },
        { "/text"_s, { ""_s } }
    }, HTTPServer::Protocol::HttpsProxy);
    auto *configuration = server.httpsProxyConfiguration();
    setFeatureEnabled(configuration, @"MultiProcessBackForwardCacheEnabled", true);
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(configuration);

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://a.com/withframe"]]];
    [navigationDelegate waitForDidFinishNavigationAndLoadInSubframe];
    checkProcessesTopDocumentURL(frameTrees(webView.get()).get(), @"https://a.com/withframe", @"https://a.com/withframe");

    // Same-site navigation reuses the main frame process.
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://a.com/text"]]];
    [navigationDelegate waitForDidFinishNavigation];

    // The live a.com/text page has no subframe of its own, but the cached b.com iframe process
    // stays in the (unswapped, same-site) BrowsingContextGroup as a childless remote-rooted tree.
    checkFrameTreesInProcesses(webView.get(), {
        { "https://a.com"_s, { } },
        { RemoteFrame, { } },
    });

    checkTopDocumentURLsInBackForwardCacheAtIndex(webView.get(), -1, 2, @"https://a.com/text");
}

TEST(SiteIsolation, BFCacheCrossSitePageKeepsTopDocumentURL)
{
    HTTPServer server({
        { "/withframe"_s, { "<iframe src='https://b.com/text'></iframe>"_s } },
        { "/text"_s, { ""_s } }
    }, HTTPServer::Protocol::HttpsProxy);
    auto *configuration = server.httpsProxyConfiguration();
    setFeatureEnabled(configuration, @"MultiProcessBackForwardCacheEnabled", true);
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(configuration);

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://a.com/withframe"]]];
    [navigationDelegate waitForDidFinishNavigationAndLoadInSubframe];
    checkProcessesTopDocumentURL(frameTrees(webView.get()).get(), @"https://a.com/withframe", @"https://a.com/withframe");

    // Perform cross-site navigation that swaps process.
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://c.com/text"]]];
    [navigationDelegate waitForDidFinishNavigation];

    checkTopDocumentURLsInBackForwardCacheAtIndex(webView.get(), -1, 2, @"https://a.com/withframe");
}

static std::pair<RetainPtr<TestWKWebView>, RetainPtr<TestNavigationDelegate>> siteIsolatedViewAndDelegateWithInPlaceBackForwardCache(const HTTPServer& server)
{
    RetainPtr configuration = server.httpsProxyConfiguration();
    setFeatureEnabled(configuration.get(), @"SiteIsolationInPlaceBackForwardCacheEnabled", true);
    return siteIsolatedViewAndDelegate(configuration);
}

static HTTPServer serverForInPlaceBackForwardCache()
{
    return HTTPServer({
        { "/main"_s, { "<script>window.token = Math.random(); addEventListener('pageshow', event => window.persisted = event.persisted)</script>main"_s } },
        { "/main2"_s, { "<script>window.token = Math.random()</script>main2"_s } },
        { "/page"_s, { "page"_s } },
        { "/frame"_s, { "<script>alert('loaded')</script>"_s } },
        { "/withsamesiteframe"_s, { "<script>window.token = Math.random()</script><iframe src='https://a.com/tokenframe'></iframe>"_s } },
        { "/withcrosssiteframe"_s, { "<script>window.token = Math.random()</script><iframe src='https://c.com/tokenframe'></iframe>"_s } },
        { "/tokenframe"_s, { "<script>window.token = Math.random()</script>frame"_s } },
    }, HTTPServer::Protocol::HttpsProxy);
}

// Loads requested by the client always get a new browsing context group, so navigate from the page.
static void navigateFromPage(TestWKWebView *webView, TestNavigationDelegate *navigationDelegate, NSString *url)
{
    [webView evaluateJavaScript:[NSString stringWithFormat:@"location.href = '%@'", url] completionHandler:nil];
    [navigationDelegate waitForDidFinishNavigation];
}

TEST(SiteIsolation, InPlaceBackForwardCacheKeepsDocumentLeftForCrossSiteNavigation)
{
    auto server = serverForInPlaceBackForwardCache();
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegateWithInPlaceBackForwardCache(server);

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://a.com/main"]]];
    [navigationDelegate waitForDidFinishNavigation];
    pid_t mainProcess = [webView _webProcessIdentifier];
    RetainPtr token = [webView objectByEvaluatingJavaScript:@"String(window.token)"];

    navigateFromPage(webView.get(), navigationDelegate.get(), @"https://b.com/page");
    EXPECT_NE([webView _webProcessIdentifier], mainProcess);

    checkTopDocumentURLsInBackForwardCacheAtIndex(webView.get(), -1, 1, @"https://b.com/page");
    EXPECT_EQ(countWebPages(webView), 2u);

    [webView goBack];
    [navigationDelegate waitForDidFinishNavigation];
    EXPECT_EQ([webView _webProcessIdentifier], mainProcess);
    EXPECT_WK_STREQ([webView objectByEvaluatingJavaScript:@"document.body.textContent"], "main");
    EXPECT_WK_STREQ([webView objectByEvaluatingJavaScript:@"String(window.token)"], token.get());
    EXPECT_WK_STREQ([webView objectByEvaluatingJavaScript:@"String(window.persisted)"], "true");
    checkTopDocumentURLsInBackForwardCacheAtIndex(webView.get(), 1, 1, @"https://a.com/main");
    EXPECT_EQ(countWebPages(webView), 2u);

    [webView _clearBackForwardCache];
    EXPECT_TRUE(Util::waitFor([&] {
        return countWebPages(webView) == 1;
    }));
}

TEST(SiteIsolation, InPlaceBackForwardCacheRestoresDocumentsInBothDirections)
{
    auto server = serverForInPlaceBackForwardCache();
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegateWithInPlaceBackForwardCache(server);

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://a.com/main"]]];
    [navigationDelegate waitForDidFinishNavigation];
    pid_t aProcess = [webView _webProcessIdentifier];
    RetainPtr aToken = [webView objectByEvaluatingJavaScript:@"String(window.token)"];

    navigateFromPage(webView.get(), navigationDelegate.get(), @"https://b.com/main");
    pid_t bProcess = [webView _webProcessIdentifier];
    EXPECT_NE(bProcess, aProcess);
    RetainPtr bToken = [webView objectByEvaluatingJavaScript:@"String(window.token)"];

    for (unsigned i = 0; i < 2; ++i) {
        [webView goBack];
        [navigationDelegate waitForDidFinishNavigation];
        EXPECT_EQ([webView _webProcessIdentifier], aProcess);
        EXPECT_WK_STREQ([webView objectByEvaluatingJavaScript:@"String(window.token)"], aToken.get());
        EXPECT_WK_STREQ([webView objectByEvaluatingJavaScript:@"String(window.persisted)"], "true");

        [webView goForward];
        [navigationDelegate waitForDidFinishNavigation];
        EXPECT_EQ([webView _webProcessIdentifier], bProcess);
        EXPECT_WK_STREQ([webView objectByEvaluatingJavaScript:@"String(window.token)"], bToken.get());
        EXPECT_WK_STREQ([webView objectByEvaluatingJavaScript:@"String(window.persisted)"], "true");
    }
    EXPECT_EQ(countWebPages(webView), 2u);
}

TEST(SiteIsolation, InPlaceBackForwardCacheRestoresSameSiteFrame)
{
    auto server = serverForInPlaceBackForwardCache();
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegateWithInPlaceBackForwardCache(server);

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://a.com/withsamesiteframe"]]];
    [navigationDelegate waitForDidFinishNavigation];
    pid_t mainProcess = [webView _webProcessIdentifier];
    RetainPtr frameToken = [webView objectByEvaluatingJavaScript:@"String(window.token)" inFrame:[webView firstChildFrame]];

    navigateFromPage(webView.get(), navigationDelegate.get(), @"https://b.com/page");

    [webView goBack];
    [navigationDelegate waitForDidFinishNavigation];
    EXPECT_EQ([webView _webProcessIdentifier], mainProcess);
    EXPECT_EQ([webView firstChildFrame]._processIdentifier, mainProcess);
    EXPECT_WK_STREQ([webView objectByEvaluatingJavaScript:@"String(window.token)" inFrame:[webView firstChildFrame]], frameToken.get());
}

TEST(SiteIsolation, InPlaceBackForwardCacheRestoresCrossSiteFrame)
{
    auto server = serverForInPlaceBackForwardCache();
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegateWithInPlaceBackForwardCache(server);

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://a.com/withcrosssiteframe"]]];
    [navigationDelegate waitForDidFinishNavigation];
    pid_t mainProcess = [webView _webProcessIdentifier];
    RetainPtr token = [webView objectByEvaluatingJavaScript:@"String(window.token)"];
    pid_t iframeProcess = [webView firstChildFrame]._processIdentifier;
    EXPECT_NE(iframeProcess, mainProcess);
    RetainPtr frameToken = [webView objectByEvaluatingJavaScript:@"String(window.token)" inFrame:[webView firstChildFrame]];

    navigateFromPage(webView.get(), navigationDelegate.get(), @"https://b.com/page");
    checkTopDocumentURLsInBackForwardCacheAtIndex(webView.get(), -1, 2, @"https://b.com/page");

    [webView goBack];
    [navigationDelegate waitForDidFinishNavigation];
    EXPECT_EQ([webView _webProcessIdentifier], mainProcess);
    EXPECT_WK_STREQ([webView objectByEvaluatingJavaScript:@"String(window.token)"], token.get());
    EXPECT_EQ([webView firstChildFrame]._processIdentifier, iframeProcess);
    EXPECT_WK_STREQ([webView objectByEvaluatingJavaScript:@"String(window.token)" inFrame:[webView firstChildFrame]], frameToken.get());
}

TEST(SiteIsolation, InPlaceBackForwardCacheNotRestoredWhenProcessHostsFrameOfCurrentDocument)
{
    auto server = serverForInPlaceBackForwardCache();
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegateWithInPlaceBackForwardCache(server);

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://a.com/main"]]];
    [navigationDelegate waitForDidFinishNavigation];
    pid_t mainProcess = [webView _webProcessIdentifier];
    RetainPtr token = [webView objectByEvaluatingJavaScript:@"String(window.token)"];

    navigateFromPage(webView.get(), navigationDelegate.get(), @"https://b.com/page");
    [webView evaluateJavaScript:@"document.body.appendChild(document.createElement('iframe')).src = 'https://a.com/frame'" completionHandler:nil];
    EXPECT_WK_STREQ([webView _test_waitForAlert], "loaded");
    EXPECT_EQ([webView firstChildFrame]._processIdentifier, mainProcess);

    [webView goBack];
    [navigationDelegate waitForDidFinishNavigation];
    EXPECT_EQ([webView _webProcessIdentifier], mainProcess);
    EXPECT_WK_STREQ([webView objectByEvaluatingJavaScript:@"document.body.textContent"], "main");
    EXPECT_FALSE([[webView objectByEvaluatingJavaScript:@"String(window.token)"] isEqualToString:token.get()]);
}

TEST(SiteIsolation, InPlaceBackForwardCacheNotRestoredInLaterMainFrameOfSameProcess)
{
    auto server = serverForInPlaceBackForwardCache();
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegateWithInPlaceBackForwardCache(server);

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://a.com/main"]]];
    [navigationDelegate waitForDidFinishNavigation];
    pid_t mainProcess = [webView _webProcessIdentifier];
    RetainPtr token = [webView objectByEvaluatingJavaScript:@"String(window.token)"];

    navigateFromPage(webView.get(), navigationDelegate.get(), @"https://b.com/page");
    navigateFromPage(webView.get(), navigationDelegate.get(), @"https://a.com/main2");
    EXPECT_EQ([webView _webProcessIdentifier], mainProcess);

    [webView goToBackForwardListItem:[webView backForwardList].backList.firstObject];
    [navigationDelegate waitForDidFinishNavigation];
    EXPECT_EQ([webView _webProcessIdentifier], mainProcess);
    EXPECT_WK_STREQ([webView objectByEvaluatingJavaScript:@"document.body.textContent"], "main");
    EXPECT_FALSE([[webView objectByEvaluatingJavaScript:@"String(window.token)"] isEqualToString:token.get()]);
}

TEST(SiteIsolation, InPlaceBackForwardCacheFrameLoadsInProcessOfCachedDocument)
{
    auto server = serverForInPlaceBackForwardCache();
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegateWithInPlaceBackForwardCache(server);

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://a.com/main"]]];
    [navigationDelegate waitForDidFinishNavigation];
    pid_t mainProcess = [webView _webProcessIdentifier];

    navigateFromPage(webView.get(), navigationDelegate.get(), @"https://b.com/page");

    [webView evaluateJavaScript:@"document.body.appendChild(document.createElement('iframe')).src = 'https://a.com/frame'" completionHandler:nil];
    EXPECT_WK_STREQ([webView _test_waitForAlert], "loaded");
    EXPECT_EQ([webView firstChildFrame]._processIdentifier, mainProcess);
    checkTopDocumentURLsInBackForwardCacheAtIndex(webView.get(), -1, 1, @"https://b.com/page");

    [webView _clearBackForwardCache];
    checkTopDocumentURLsInBackForwardCacheAtIndex(webView.get(), -1, 0, nil);
    EXPECT_WK_STREQ([webView objectByEvaluatingJavaScript:@"location.pathname" inFrame:[webView firstChildFrame]], "/frame");
    EXPECT_EQ([webView firstChildFrame]._processIdentifier, mainProcess);
    EXPECT_EQ(countWebPages(webView), 2u);
}

TEST(SiteIsolation, InPlaceBackForwardCacheEvictionClosesWebPageWithoutFrames)
{
    auto server = serverForInPlaceBackForwardCache();
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegateWithInPlaceBackForwardCache(server);

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://a.com/main"]]];
    [navigationDelegate waitForDidFinishNavigation];
    navigateFromPage(webView.get(), navigationDelegate.get(), @"https://b.com/page");
    EXPECT_EQ(countWebPages(webView), 2u);

    [webView _clearBackForwardCache];
    EXPECT_TRUE(Util::waitFor([&] {
        return countWebPages(webView) == 1;
    }));
}

TEST(SiteIsolation, InPlaceBackForwardCacheProcessCrash)
{
    auto server = serverForInPlaceBackForwardCache();
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegateWithInPlaceBackForwardCache(server);

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://a.com/main"]]];
    [navigationDelegate waitForDidFinishNavigation];
    pid_t mainProcess = [webView _webProcessIdentifier];
    navigateFromPage(webView.get(), navigationDelegate.get(), @"https://b.com/page");

    kill(mainProcess, SIGKILL);
    while (processStillRunning(mainProcess))
        Util::spinRunLoop();

    EXPECT_WK_STREQ([webView objectByEvaluatingJavaScript:@"document.body.textContent"], "page");
    [webView goBack];
    [navigationDelegate waitForDidFinishNavigation];
    EXPECT_WK_STREQ([webView objectByEvaluatingJavaScript:@"document.body.textContent"], "main");
    EXPECT_NE([webView _webProcessIdentifier], mainProcess);
}

TEST(SiteIsolation, InPlaceBackForwardCacheEarlierDocumentSharingCachedMainFrame)
{
    auto server = serverForInPlaceBackForwardCache();
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegateWithInPlaceBackForwardCache(server);

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://a.com/main"]]];
    [navigationDelegate waitForDidFinishNavigation];
    pid_t mainProcess = [webView _webProcessIdentifier];
    RetainPtr token = [webView objectByEvaluatingJavaScript:@"String(window.token)"];

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://a.com/main2"]]];
    [navigationDelegate waitForDidFinishNavigation];
    EXPECT_EQ([webView _webProcessIdentifier], mainProcess);
    RetainPtr token2 = [webView objectByEvaluatingJavaScript:@"String(window.token)"];

    navigateFromPage(webView.get(), navigationDelegate.get(), @"https://b.com/page");
    checkTopDocumentURLsInBackForwardCacheAtIndex(webView.get(), -1, 1, @"https://b.com/page");
    checkTopDocumentURLsInBackForwardCacheAtIndex(webView.get(), -2, 1, @"https://b.com/page");

    [webView goToBackForwardListItem:[webView backForwardList].backList.firstObject];
    [navigationDelegate waitForDidFinishNavigation];
    EXPECT_EQ([webView _webProcessIdentifier], mainProcess);
    EXPECT_WK_STREQ([webView objectByEvaluatingJavaScript:@"document.body.textContent"], "main");
    EXPECT_WK_STREQ([webView objectByEvaluatingJavaScript:@"String(window.token)"], token.get());

    [webView goForward];
    [navigationDelegate waitForDidFinishNavigation];
    EXPECT_EQ([webView _webProcessIdentifier], mainProcess);
    EXPECT_WK_STREQ([webView objectByEvaluatingJavaScript:@"document.body.textContent"], "main2");
    EXPECT_WK_STREQ([webView objectByEvaluatingJavaScript:@"String(window.token)"], token2.get());
}

TEST(SiteIsolation, InPlaceBackForwardCacheCrossSiteNavigationClearsWindowName)
{
    auto server = serverForInPlaceBackForwardCache();
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegateWithInPlaceBackForwardCache(server);

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://a.com/main"]]];
    [navigationDelegate waitForDidFinishNavigation];
    EXPECT_WK_STREQ([webView objectByEvaluatingJavaScript:@"window.name = 'secret'; window.name"], "secret");

    navigateFromPage(webView.get(), navigationDelegate.get(), @"https://b.com/page");
    EXPECT_WK_STREQ([webView objectByEvaluatingJavaScript:@"window.name"], "");
}

TEST(SiteIsolation, InPlaceBackForwardCacheUncacheableDocumentDiscardsEntry)
{
    HTTPServer server({
        { "/main"_s, { "main"_s } },
        { "/nostore"_s, { { { "Cache-Control"_s, "no-store"_s } }, "<iframe src='https://b.com/frame'></iframe>"_s } },
        { "/frame"_s, { "frame"_s } },
        { "/page"_s, { "page"_s } },
    }, HTTPServer::Protocol::HttpsProxy);
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegateWithInPlaceBackForwardCache(server);

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://a.com/main"]]];
    [navigationDelegate waitForDidFinishNavigation];
    pid_t mainProcess = [webView _webProcessIdentifier];

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://a.com/nostore"]]];
    [navigationDelegate waitForDidFinishNavigationAndLoadInSubframe];
    EXPECT_EQ([webView _webProcessIdentifier], mainProcess);
    EXPECT_NE([webView firstChildFrame]._processIdentifier, mainProcess);
    checkTopDocumentURLsInBackForwardCacheAtIndex(webView.get(), -1, 1, @"https://a.com/nostore");
    EXPECT_EQ(countWebPages(webView), 2u);

    navigateFromPage(webView.get(), navigationDelegate.get(), @"https://c.com/page");
    EXPECT_NE([webView _webProcessIdentifier], mainProcess);
    EXPECT_TRUE(Util::waitFor([&] {
        return countWebPages(webView) == 1;
    }));
    checkTopDocumentURLsInBackForwardCacheAtIndex(webView.get(), -1, 0, nil);
    checkTopDocumentURLsInBackForwardCacheAtIndex(webView.get(), -2, 0, nil);
}

TEST(SiteIsolation, InPlaceBackForwardCacheSkippedWhenNewMainFrameProcessHostsFrame)
{
    HTTPServer server({
        { "/main"_s, { "<iframe src='https://b.com/frame'></iframe>"_s } },
        { "/frame"_s, { "frame"_s } },
        { "/page"_s, { "page"_s } },
    }, HTTPServer::Protocol::HttpsProxy);
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegateWithInPlaceBackForwardCache(server);

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://a.com/main"]]];
    [navigationDelegate waitForDidFinishNavigationAndLoadInSubframe];
    pid_t iframeProcess = [webView firstChildFrame]._processIdentifier;
    EXPECT_NE([webView _webProcessIdentifier], iframeProcess);

    navigateFromPage(webView.get(), navigationDelegate.get(), @"https://b.com/page");
    EXPECT_EQ([webView _webProcessIdentifier], iframeProcess);
    checkTopDocumentURLsInBackForwardCacheAtIndex(webView.get(), -1, 0, nil);
    EXPECT_TRUE(Util::waitFor([&] {
        return countWebPages(webView) == 1;
    }));
}

TEST(SiteIsolation, NavigateNestedIframeSameOriginBackForward)
{
    HTTPServer server({
        { "/example"_s, { "<iframe src='https://a.com/nest'></iframe>"_s } },
        { "/nest"_s, { "<iframe src='https://a.com/a'></iframe>"_s } },
        { "/a"_s, { "<script> alert('a'); </script>"_s } },
        { "/b"_s, { "<script> alert('b'); </script>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server);
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    EXPECT_WK_STREQ([webView _test_waitForAlert], "a");

    RetainPtr<WKFrameInfo> childFrame = [webView mainFrame].childFrames.firstObject.childFrames.firstObject.info;
    [webView evaluateJavaScript:@"location.href = 'https://a.com/b'" inFrame:childFrame.get() completionHandler:nil];
    EXPECT_WK_STREQ([webView _test_waitForAlert], "b");
    [webView goBack];
    EXPECT_WK_STREQ([webView _test_waitForAlert], "a");
    [webView goForward];
    EXPECT_WK_STREQ([webView _test_waitForAlert], "b");
}

TEST(SiteIsolation, GoBackToNestedIframeCreatedAfterNavigatingSibling)
{
    HTTPServer server({
        { "/example"_s, { "<iframe src='https://webkit.org/a'></iframe>"_s } },
        { "/a"_s, { "<script> alert('a'); </script>"_s } },
        { "/b"_s, { "<script> alert('b'); </script>"_s } },
        { "/c"_s, { "<script> alert('c'); </script>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server);
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    EXPECT_WK_STREQ([webView _test_waitForAlert], "a");

    auto createIframe = @"var iframe = document.createElement('iframe');"
        "iframe.src = 'https://apple.com/c';"
        "document.body.appendChild(iframe);";
    [webView evaluateJavaScript:createIframe completionHandler:nil];
    EXPECT_WK_STREQ([webView _test_waitForAlert], "c");

    [webView evaluateJavaScript:@"location.href = 'https://webkit.org/b'" inFrame:[webView firstChildFrame] completionHandler:nil];
    EXPECT_WK_STREQ([webView _test_waitForAlert], "b");

    [webView evaluateJavaScript:createIframe inFrame:[webView secondChildFrame] completionHandler:nil];
    EXPECT_WK_STREQ([webView _test_waitForAlert], "c");

    RetainPtr<WKFrameInfo> nestedChildFrame = [webView mainFrame].childFrames[1].childFrames.firstObject.info;
    [webView evaluateJavaScript:@"location.href = 'https://apple.com/a'" inFrame:nestedChildFrame.get() completionHandler:nil];
    EXPECT_WK_STREQ([webView _test_waitForAlert], "a");

    [webView goBack];
    EXPECT_WK_STREQ([webView _test_waitForAlert], "c");
}

TEST(SiteIsolation, GoBackReloadsDynamicallyCreatedCrossSiteIframe)
{
    HTTPServer server({
        { "/example"_s, { "<body><script>"
            "var reloaded = sessionStorage.getItem('loaded');"
            "sessionStorage.setItem('loaded', '1');"
            "var iframe = document.createElement('iframe');"
            "iframe.name = reloaded ? 'frame2' : 'frame1';"
            "iframe.src = reloaded ? 'https://webkit.org/a2' : 'https://webkit.org/a';"
            "document.body.appendChild(iframe);"
            "</script></body>"_s } },
        { "/a"_s, { "<script> alert('a'); </script>"_s } },
        { "/a2"_s, { "<script> alert('a2'); </script>"_s } },
        { "/b"_s, { ""_s } }
    }, HTTPServer::Protocol::HttpsProxy);
    auto *configuration = server.httpsProxyConfiguration();
    configuration.processPool = processPoolWithBackForwardCacheDisabled().get();
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(configuration);

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    EXPECT_WK_STREQ("a", [webView _test_waitForAlert]);
    [navigationDelegate waitForDidFinishNavigation];

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://apple.com/b"]]];
    [navigationDelegate waitForDidFinishNavigation];

    [webView goBack];
    EXPECT_WK_STREQ("a2", [webView _test_waitForAlert]);
    EXPECT_WK_STREQ("https://webkit.org/a2", [webView objectByEvaluatingJavaScript:@"location.href" inFrame:[webView firstChildFrame]]);
}

static void testGoBackToCrossSiteIframeCommittedAfterSameSiteSibling(SessionRestoreMethod restoreMethod)
{
    auto mainHTML = "<script>"
        "let messages = [];"
        "onmessage = (event) => {"
        "    let index = [0, 1].find((i) => event.source === frames[i]) ?? '?';"
        "    messages.push(index + ':' + event.data);"
        "    if (messages.length == 2)"
        "        alert(messages.sort().join(' '));"
        "};"
        "</script>"
        "<iframe src='https://webkit.org/cross'></iframe>"
        "<iframe src='https://example.com/same'></iframe>"_s;
    auto subframeHTML = "<script>parent.postMessage(location.href, '*')</script>"_s;

    bool sameSiteIframeCommitted = false;
    std::optional<Connection> delayedCrossSiteConnection;
    HTTPServer server(HTTPServer::UseCoroutines::Yes, [&](Connection connection) -> ConnectionTask {
        while (1) {
            auto request = co_await connection.awaitableReceiveHTTPRequest();
            auto path = HTTPServer::parsePath(request);
            if (path == "/main"_s) {
                co_await connection.awaitableSend(HTTPResponse(mainHTML).serialize());
                continue;
            }
            if (path == "/cross"_s) {
                // Make the cross-site iframe commit after its later same-site sibling, so
                // the UI process adds their back/forward items in reverse frame tree order.
                if (!sameSiteIframeCommitted) {
                    delayedCrossSiteConnection = connection;
                    continue;
                }
                co_await connection.awaitableSend(HTTPResponse(subframeHTML).serialize());
                continue;
            }
            if (path == "/same"_s) {
                co_await connection.awaitableSend(HTTPResponse(subframeHTML).serialize());
                continue;
            }
            if (path == "/other"_s) {
                co_await connection.awaitableSend(HTTPResponse(""_s).serialize());
                continue;
            }
            EXPECT_FALSE(true);
        }
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr configuration = server.httpsProxyConfiguration();
    [configuration setProcessPool:processPoolWithBackForwardCacheDisabled().get()];
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(configuration);
    navigationDelegate.get().didCommitLoadWithRequestInFrame = makeBlockPtr([&](WKWebView *, NSURLRequest *request, WKFrameInfo *) {
        if (![request.URL.absoluteString isEqualToString:@"https://example.com/same"])
            return;
        sameSiteIframeCommitted = true;
        if (auto connection = std::exchange(delayedCrossSiteConnection, std::nullopt))
            connection->send(HTTPResponse(subframeHTML).serialize());
    }).get();

    // The main frame can finish loading before or after the alert, so listen for it before loading.
    __block bool finishedLoadingMainPage = false;
    navigationDelegate.get().didFinishNavigation = ^(WKWebView *, WKNavigation *) {
        finishedLoadingMainPage = true;
    };
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/main"]]];
    EXPECT_WK_STREQ("0:https://webkit.org/cross 1:https://example.com/same", [webView _test_waitForAlert]);
    Util::run(&finishedLoadingMainPage);
    navigationDelegate.get().didFinishNavigation = nil;

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://apple.com/other"]]];
    [navigationDelegate waitForDidFinishNavigation];

    if (restoreMethod == SessionRestoreMethod::NewWebView) {
        RetainPtr sessionState = [webView _sessionState];
        auto [newWebView, newNavigationDelegate] = siteIsolatedViewAndDelegate(configuration);
        [newWebView _restoreSessionState:sessionState.get() andNavigate:YES];
        [newNavigationDelegate waitForDidFinishNavigation];
        webView = WTF::move(newWebView);
        navigationDelegate = WTF::move(newNavigationDelegate);
    }

    [webView goBack];
    EXPECT_WK_STREQ("0:https://webkit.org/cross 1:https://example.com/same", [webView _test_waitForAlert]);

    RetainPtr mainFrame = [webView mainFrame];
    pid_t mainFramePID = [mainFrame info]._processIdentifier;
    EXPECT_WK_STREQ("webkit.org", [mainFrame childFrames][0].info.securityOrigin.host);
    EXPECT_NE(mainFramePID, [mainFrame childFrames][0].info._processIdentifier);
    EXPECT_WK_STREQ("example.com", [mainFrame childFrames][1].info.securityOrigin.host);
    EXPECT_EQ(mainFramePID, [mainFrame childFrames][1].info._processIdentifier);
}

TEST(SiteIsolation, GoBackToCrossSiteIframeCommittedAfterSameSiteSibling)
{
    testGoBackToCrossSiteIframeCommittedAfterSameSiteSibling(SessionRestoreMethod::None);
}

TEST(SiteIsolation, GoBackToCrossSiteIframeCommittedAfterSameSiteSiblingAfterSessionRestoreToNewWebView)
{
    testGoBackToCrossSiteIframeCommittedAfterSameSiteSibling(SessionRestoreMethod::NewWebView);
}

TEST(SiteIsolation, GoBackToCrossSiteIframeAfterPersistedSessionRestore)
{
    HTTPServer server({
        { "/example"_s, { "<iframe src='https://webkit.org/source'></iframe>"_s } },
        { "/source"_s, { "<script> alert('source'); </script>"_s } },
        { "/destination"_s, { "<script> alert('destination'); </script>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server);

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    EXPECT_WK_STREQ([webView _test_waitForAlert], "source");

    [webView evaluateJavaScript:@"location.href = 'https://apple.com/destination'" inFrame:[webView firstChildFrame] completionHandler:nil];
    EXPECT_WK_STREQ([webView _test_waitForAlert], "destination");

    RetainPtr sessionState = [webView _sessionState];
    RetainPtr persistedSessionState = adoptNS([[_WKSessionState alloc] initWithData:[sessionState data]]);

    auto [newWebView, newNavigationDelegate] = siteIsolatedViewAndDelegate(server);
    [newWebView _restoreSessionState:persistedSessionState.get() andNavigate:YES];
    EXPECT_WK_STREQ([newWebView _test_waitForAlert], "destination");

    RetainPtr childFrame = [newWebView firstChildFrame];

    [newWebView goBack];
    EXPECT_WK_STREQ("source", [newWebView _test_waitForAlert]);
    EXPECT_WK_STREQ("https://webkit.org/source", [newWebView objectByEvaluatingJavaScript:@"location.href" inFrame:childFrame.get()]);

    [newWebView goForward];
    EXPECT_WK_STREQ("destination", [newWebView _test_waitForAlert]);
}

TEST(SiteIsolation, GoBackToNestedCrossSiteIframeAfterPersistedSessionRestore)
{
    HTTPServer server({
        { "/example"_s, { "<iframe src='https://webkit.org/nest'></iframe>"_s } },
        { "/nest"_s, { "<iframe src='https://a.com/source'></iframe>"_s } },
        { "/source"_s, { "<script> alert('source'); </script>"_s } },
        { "/destination"_s, { "<script> alert('destination'); </script>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server);

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    EXPECT_WK_STREQ([webView _test_waitForAlert], "source");

    RetainPtr<_WKFrameTreeNode> nestedChildFrame = [webView mainFrame].childFrames.firstObject.childFrames.firstObject;
    [webView evaluateJavaScript:@"location.href = 'https://apple.com/destination'" inFrame:[nestedChildFrame info] completionHandler:nil];
    EXPECT_WK_STREQ([webView _test_waitForAlert], "destination");

    RetainPtr sessionState = [webView _sessionState];
    RetainPtr persistedSessionState = adoptNS([[_WKSessionState alloc] initWithData:[sessionState data]]);

    auto [newWebView, newNavigationDelegate] = siteIsolatedViewAndDelegate(server);
    [newWebView _restoreSessionState:persistedSessionState.get() andNavigate:YES];
    EXPECT_WK_STREQ([newWebView _test_waitForAlert], "destination");

    nestedChildFrame = [newWebView mainFrame].childFrames.firstObject.childFrames.firstObject;

    [newWebView goBack];
    EXPECT_WK_STREQ("source", [newWebView _test_waitForAlert]);
    EXPECT_WK_STREQ("https://a.com/source", [newWebView objectByEvaluatingJavaScript:@"location.href" inFrame:[nestedChildFrame info]]);

    [newWebView goForward];
    EXPECT_WK_STREQ("destination", [newWebView _test_waitForAlert]);
}

static void testCrossSiteIframeReferrerAfterPersistedSessionRestore(ASCIILiteral referrerPolicy, NSString *expectedReferrer)
{
    // The iframe is created during the back/forward load and gets a new name on every load,
    // so the restored item has no saved state for it.
    HTTPServer server({
        { "/main"_s, { makeString("<body><script>"
            "let iframe = document.createElement('iframe');"
            "iframe.name = 'frame' + Math.random();"
            "iframe.referrerPolicy = '"_s, referrerPolicy, "';"
            "iframe.src = 'https://webkit.org/frame';"
            "document.body.appendChild(iframe);"
            "</script></body>"_s) } },
        { "/frame"_s, { "<script> alert(document.referrer); </script>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server);

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/main"]]];
    EXPECT_WK_STREQ(expectedReferrer, [webView _test_waitForAlert]);

    RetainPtr persistedSessionState = adoptNS([[_WKSessionState alloc] initWithData:[[webView _sessionState] data]]);
    auto [newWebView, newNavigationDelegate] = siteIsolatedViewAndDelegate(server);
    [newWebView _restoreSessionState:persistedSessionState.get() andNavigate:YES];
    EXPECT_WK_STREQ(expectedReferrer, [newWebView _test_waitForAlert]);
    EXPECT_NE([newWebView mainFrame].info._processIdentifier, [newWebView firstChildFrame]._processIdentifier);
}

TEST(SiteIsolation, CrossSiteIframeReferrerAfterPersistedSessionRestore)
{
    testCrossSiteIframeReferrerAfterPersistedSessionRestore(""_s, @"https://example.com/");
}

TEST(SiteIsolation, CrossSiteIframeNoReferrerPolicyAfterPersistedSessionRestore)
{
    testCrossSiteIframeReferrerAfterPersistedSessionRestore("no-referrer"_s, @"");
}

TEST(SiteIsolation, CrossSiteIframeUnsafeURLReferrerPolicyAfterPersistedSessionRestore)
{
    testCrossSiteIframeReferrerAfterPersistedSessionRestore("unsafe-url"_s, @"https://example.com/main");
}

TEST(SiteIsolation, PostMessageToCrossSiteIframeAfterPersistedSessionRestoreWithSameSiteRedirectAndCOOP)
{
    HTTPServer server({
        { "/start"_s, { "<script>history.replaceState(null, '', '/redirect'); alert('ready');</script>"_s } },
        { "/redirect"_s, { 302, { { "Location"_s, "https://example.com/final"_s } }, "redirecting..."_s } },
        { "/final"_s, { { { "Content-Type"_s, "text/html"_s }, { "Cross-Origin-Opener-Policy"_s, "same-origin"_s } }, "<iframe src='https://webkit.org/frame' onload='this.contentWindow.postMessage(\"ping\", \"*\")'></iframe>"_s } },
        { "/frame"_s, { "<script>onmessage = (event) => alert(event.origin + ' ' + event.data);</script>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server);

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://www.example.com/start"]]];
    EXPECT_WK_STREQ("ready", [webView _test_waitForAlert]);
    EXPECT_WK_STREQ("https://www.example.com/redirect", [webView URL].absoluteString);

    RetainPtr persistedSessionState = adoptNS([[_WKSessionState alloc] initWithData:[[webView _sessionState] data]]);
    auto [newWebView, newNavigationDelegate] = siteIsolatedViewAndDelegate(server);
    [newWebView _restoreSessionState:persistedSessionState.get() andNavigate:YES];
    EXPECT_WK_STREQ("https://example.com ping", [newWebView _test_waitForAlert]);

    EXPECT_WK_STREQ("https://example.com/final", [newWebView URL].absoluteString);
    EXPECT_WK_STREQ("https://www.example.com/redirect", [newWebView backForwardList].currentItem.initialURL.absoluteString);
    EXPECT_WK_STREQ("back_forward", [newWebView objectByEvaluatingJavaScript:@"performance.getEntriesByType('navigation')[0].type"]);
}

TEST(SiteIsolation, GoBackWithCrossSiteRedirect)
{
    Vector<String> requestedPaths;
    HTTPServer server(HTTPServer::UseCoroutines::Yes, [&](Connection connection) -> ConnectionTask {
        while (1) {
            auto request = co_await connection.awaitableReceiveHTTPRequest();
            auto path = HTTPServer::parsePath(request);
            requestedPaths.append(path);
            if (path == "/start"_s) {
                co_await connection.awaitableSend(HTTPResponse("<script>history.replaceState(null, '', '/redirect'); alert('ready');</script>"_s).serialize());
                continue;
            }
            if (path == "/other"_s) {
                co_await connection.awaitableSend(HTTPResponse("other"_s).serialize());
                continue;
            }
            if (path == "/redirect"_s) {
                co_await connection.awaitableSend(HTTPResponse(302, { { "Location"_s, "https://webkit.org/final"_s } }, "redirecting..."_s).serialize());
                continue;
            }
            if (path == "/final"_s) {
                co_await connection.awaitableSend(HTTPResponse("<script>alert(location.href + ' ' + origin)</script>"_s).serialize());
                continue;
            }
            EXPECT_FALSE(true);
        }
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr configuration = server.httpsProxyConfiguration();
    [configuration setProcessPool:processPoolWithBackForwardCacheDisabled().get()];
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(configuration);

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://www.example.com/start"]]];
    EXPECT_WK_STREQ("ready", [webView _test_waitForAlert]);
    EXPECT_TRUE(Util::waitFor([&] {
        return ![webView isLoading];
    }));

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://www.example.com/other"]]];
    EXPECT_TRUE(Util::waitFor([&] {
        return [[webView URL].absoluteString isEqualToString:@"https://www.example.com/other"] && ![webView isLoading];
    }));
    EXPECT_WK_STREQ("https://www.example.com/redirect", [webView backForwardList].backItem.URL.absoluteString);

    requestedPaths.clear();
    [webView goBack];
    EXPECT_WK_STREQ("https://webkit.org/final https://webkit.org", [webView _test_waitForAlert]);

    EXPECT_EQ(requestedPaths.size(), 2u);
    if (requestedPaths.size() == 2) {
        EXPECT_WK_STREQ("/redirect", requestedPaths[0]);
        EXPECT_WK_STREQ("/final", requestedPaths[1]);
    }
    EXPECT_WK_STREQ("https://webkit.org/final", [webView URL].absoluteString);
    EXPECT_WK_STREQ("https://www.example.com/redirect", [webView backForwardList].currentItem.initialURL.absoluteString);
    EXPECT_WK_STREQ("back_forward", [webView objectByEvaluatingJavaScript:@"performance.getEntriesByType('navigation')[0].type"]);
}

TEST(SiteIsolation, IframeGoBackWithCrossSiteRedirect)
{
    unsigned redirectPathLoadCount = 0;
    HTTPServer server(HTTPServer::UseCoroutines::Yes, [&](Connection connection) -> ConnectionTask {
        while (true) {
            auto request = co_await connection.awaitableReceiveHTTPRequest();
            auto path = HTTPServer::parsePath(request);
            if (path == "/main"_s) {
                co_await connection.awaitableSend(HTTPResponse("<iframe src='https://example.com/redirect'></iframe><iframe src='https://example.com/sibling'></iframe>"_s).serialize());
                continue;
            }
            if (path == "/redirect"_s && !redirectPathLoadCount++) {
                co_await connection.awaitableSend(HTTPResponse({ { "Content-Type"_s, "text/html"_s }, { "Cache-Control"_s, "no-store"_s } }, "<script>alert('ready')</script>"_s).serialize());
                continue;
            }
            if (path == "/redirect"_s) {
                co_await connection.awaitableSend(HTTPResponse(302, { { "Location"_s, "https://webkit.org/final"_s } }, "redirecting..."_s).serialize());
                continue;
            }
            if (path == "/sibling"_s) {
                co_await connection.awaitableSend(HTTPResponse("sibling"_s).serialize());
                continue;
            }
            if (path == "/other"_s) {
                co_await connection.awaitableSend(HTTPResponse("<script>alert('other')</script>"_s).serialize());
                continue;
            }
            if (path == "/final"_s) {
                co_await connection.awaitableSend(HTTPResponse("<script>alert(location.href + ' ' + origin)</script>"_s).serialize());
                continue;
            }
            EXPECT_FALSE(true);
        }
    }, HTTPServer::Protocol::HttpsProxy);
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegateWithoutSharedProcess(server);

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://a.com/main"]]];
    EXPECT_WK_STREQ("ready", [webView _test_waitForAlert]);
    [navigationDelegate waitForDidFinishNavigation];
    checkFrameTreesInProcesses(webView.get(), {
        { "https://a.com"_s, { { RemoteFrame }, { RemoteFrame } } },
        { RemoteFrame, { { "https://example.com"_s }, { "https://example.com"_s } } }
    });

    [webView evaluateJavaScript:@"location.href = '/other'" inFrame:[webView firstChildFrame] completionHandler:nil];
    EXPECT_WK_STREQ("other", [webView _test_waitForAlert]);
    [webView goBack];
    EXPECT_WK_STREQ("https://webkit.org/final https://webkit.org", [webView _test_waitForAlert]);

    checkFrameTreesInProcesses(webView.get(), {
        { "https://a.com"_s, { { RemoteFrame }, { RemoteFrame } } },
        { RemoteFrame, { { "https://webkit.org"_s }, { RemoteFrame } } },
        { RemoteFrame, { { RemoteFrame }, { "https://example.com"_s } } }
    });
    EXPECT_NE([webView firstChildFrame]._processIdentifier, [webView secondChildFrame]._processIdentifier);
    EXPECT_EQ(redirectPathLoadCount, 2u);
}

TEST(SiteIsolation, IframeSameSiteRedirectToDocumentIsolationPolicyAfterSessionRestoreToNewWebView)
{
    unsigned redirectPathLoadCount = 0;
    HTTPServer server(HTTPServer::UseCoroutines::Yes, [&](Connection connection) -> ConnectionTask {
        while (true) {
            auto request = co_await connection.awaitableReceiveHTTPRequest();
            auto path = HTTPServer::parsePath(request);
            if (path == "/main"_s) {
                co_await connection.awaitableSend(HTTPResponse("<iframe src='https://example.com/redirect'></iframe><iframe src='https://example.com/sibling'></iframe>"_s).serialize());
                continue;
            }
            if (path == "/redirect"_s && !redirectPathLoadCount++) {
                co_await connection.awaitableSend(HTTPResponse({ { "Content-Type"_s, "text/html"_s }, { "Cache-Control"_s, "no-store"_s } }, "<script>alert('ready')</script>"_s).serialize());
                continue;
            }
            if (path == "/redirect"_s) {
                co_await connection.awaitableSend(HTTPResponse(302, { { "Location"_s, "https://www.example.com/final"_s } }, "redirecting..."_s).serialize());
                continue;
            }
            if (path == "/sibling"_s) {
                co_await connection.awaitableSend(HTTPResponse("sibling"_s).serialize());
                continue;
            }
            if (path == "/final"_s) {
                co_await connection.awaitableSend(documentIsolationPolicyResponse("<script>alert(location.href + ' ' + origin)</script>"_s).serialize());
                continue;
            }
            EXPECT_FALSE(true);
        }
    }, HTTPServer::Protocol::HttpsProxy);
    auto createWebView = [&] {
        RetainPtr configuration = server.httpsProxyConfiguration();
        setFeatureEnabled(configuration.get(), @"DocumentIsolationPolicyEnabled", true);
        disableSharedProcess(configuration.get());
        return siteIsolatedViewAndDelegate(configuration);
    };
    auto [webView, navigationDelegate] = createWebView();

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://a.com/main"]]];
    EXPECT_WK_STREQ("ready", [webView _test_waitForAlert]);
    [navigationDelegate waitForDidFinishNavigation];

    RetainPtr sessionState = [webView _sessionState];
    auto [newWebView, newNavigationDelegate] = createWebView();
    [newWebView _restoreSessionState:sessionState.get() andNavigate:YES];
    EXPECT_WK_STREQ("https://www.example.com/final https://www.example.com", [newWebView _test_waitForAlert]);
    [newNavigationDelegate waitForDidFinishNavigation];

    EXPECT_WK_STREQ("https://www.example.com/final", [newWebView objectByEvaluatingJavaScript:@"location.href" inFrame:[newWebView firstChildFrame]]);
    EXPECT_NE([newWebView firstChildFrame]._processIdentifier, [newWebView secondChildFrame]._processIdentifier);
    EXPECT_NE([newWebView firstChildFrame]._processIdentifier, [newWebView mainFrame].info._processIdentifier);
    EXPECT_EQ(redirectPathLoadCount, 2u);
}

TEST(SiteIsolation, MainFrameRedirectBackToCommittedProcessKeepsBackForwardCache)
{
    auto firstPageHTML = "<script>"
        "  window.__pageshowPersisted = null;"
        "  window.addEventListener('pageshow', (event) => { window.__pageshowPersisted = event.persisted });"
        "</script>"_s;
    HTTPServer server({
        { "/first"_s, { firstPageHTML } },
        { "/redirect"_s, { 302, { { "Location"_s, "https://example.com/second"_s } }, "redirecting..."_s } },
        { "/second"_s, { "second"_s } },
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server);
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/first"]]];
    [navigationDelegate waitForDidFinishNavigation];
    [webView objectByEvaluatingJavaScript:@"window.__marker = true"];
    auto examplePID = [webView _webProcessIdentifier];

    [webView evaluateJavaScript:@"location.href = 'https://webkit.org/redirect'" completionHandler:nil];
    [navigationDelegate waitForDidFinishNavigation];
    EXPECT_WK_STREQ([webView URL].absoluteString, "https://example.com/second");
    EXPECT_EQ([webView _webProcessIdentifier], examplePID);
    EXPECT_TRUE(Util::waitFor([&] {
        return countWebPages(webView) == 1u;
    }));

    [webView goBack];
    [navigationDelegate waitForDidFinishNavigation];
    EXPECT_WK_STREQ([webView URL].absoluteString, "https://example.com/first");
    EXPECT_EQ([webView _webProcessIdentifier], examplePID);
    EXPECT_TRUE([[webView objectByEvaluatingJavaScript:@"window.__marker === true"] boolValue]);
    EXPECT_TRUE([[webView objectByEvaluatingJavaScript:@"window.__pageshowPersisted === true"] boolValue]);
}

TEST(SiteIsolation, NavigateNestedRootFramesBackForward)
{
    HTTPServer server({
        { "/example"_s, { "<iframe src='https://webkit.org/nest'></iframe>"_s } },
        { "/nest"_s, { "<iframe src='https://a.com/a'></iframe>"_s } },
        { "/a"_s, { "<script> alert('a'); </script>"_s } },
        { "/b"_s, { "<script> alert('b'); </script>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server);
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    EXPECT_WK_STREQ([webView _test_waitForAlert], "a");

    RetainPtr<_WKFrameTreeNode> nestedChildFrame = [webView mainFrame].childFrames.firstObject.childFrames.firstObject;
    [webView evaluateJavaScript:@"location.href = 'https://a.com/b'" inFrame:[nestedChildFrame info] completionHandler:nil];
    EXPECT_WK_STREQ([webView _test_waitForAlert], "b");
    [webView goBack];
    EXPECT_WK_STREQ([webView _test_waitForAlert], "a");
    [webView goForward];
    EXPECT_WK_STREQ([webView _test_waitForAlert], "b");
}

TEST(SiteIsolation, NavigateFrameWithSiblingsBackForward)
{
    HTTPServer server({
        { "/example"_s, { "<iframe src='https://webkit.org/a'></iframe> <iframe src='https://webkit.org/b'></iframe>"_s } },
        { "/a"_s, { ""_s } },
        { "/b"_s, { "<script> alert('b'); </script>"_s } },
        { "/c"_s, { "<script> alert('c'); </script>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server);
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    EXPECT_WK_STREQ([webView _test_waitForAlert], "b");

    RetainPtr<_WKFrameTreeNode> secondRootFrame = [webView mainFrame].childFrames[1];
    [webView evaluateJavaScript:@"location.href = 'https://webkit.org/c'" inFrame:[secondRootFrame info] completionHandler:nil];
    EXPECT_WK_STREQ([webView _test_waitForAlert], "c");
    [webView goBack];
    EXPECT_WK_STREQ([webView _test_waitForAlert], "b");
    [webView goForward];
    EXPECT_WK_STREQ([webView _test_waitForAlert], "c");
}

TEST(SiteIsolation, NavigateFrameWithSiblingsBackForwardWhenSiblingCommitsLate)
{
    std::optional<Connection> connectionForA;
    HTTPServer server(HTTPServer::UseCoroutines::Yes, [&](Connection connection) -> ConnectionTask {
        while (1) {
            auto request = co_await connection.awaitableReceiveHTTPRequest();
            auto path = HTTPServer::parsePath(request);
            if (path == "/example"_s) {
                co_await connection.awaitableSend(HTTPResponse("<iframe src='https://webkit.org/a'></iframe> <iframe src='https://webkit.org/b'></iframe>"_s).serialize());
                continue;
            }
            if (path == "/a"_s) {
                connectionForA = connection;
                continue;
            }
            if (path == "/b"_s) {
                co_await connection.awaitableSend(HTTPResponse("<script> alert('b'); </script>"_s).serialize());
                continue;
            }
            if (path == "/c"_s) {
                co_await connection.awaitableSend(HTTPResponse("<script> alert('c'); </script>"_s).serialize());
                continue;
            }
            EXPECT_FALSE(true);
        }
    }, HTTPServer::Protocol::HttpsProxy);
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server);

    bool aCommitted { false };
    navigationDelegate.get().didCommitLoadWithRequestInFrame = makeBlockPtr([&](WKWebView *, NSURLRequest *, WKFrameInfo *frameInfo) {
        if ([frameInfo.request.URL.path isEqualToString:@"/a"])
            aCommitted = true;
    }).get();

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    EXPECT_WK_STREQ([webView _test_waitForAlert], "b");

    RetainPtr<_WKFrameTreeNode> frameB;
    for (_WKFrameTreeNode *child in [webView mainFrame].childFrames) {
        if ([child.info.request.URL.path isEqualToString:@"/b"])
            frameB = child;
    }
    ASSERT_TRUE(frameB);
    [webView evaluateJavaScript:@"location.href = 'https://webkit.org/c'" inFrame:[frameB info] completionHandler:nil];
    EXPECT_WK_STREQ([webView _test_waitForAlert], "c");

    EXPECT_FALSE(aCommitted);
    while (!connectionForA)
        Util::spinRunLoop();
    connectionForA->send(HTTPResponse(""_s).serialize());
    Util::run(&aCommitted);

    [webView goBack];
    EXPECT_WK_STREQ([webView _test_waitForAlert], "b");
    [webView goForward];
    EXPECT_WK_STREQ([webView _test_waitForAlert], "c");
}

TEST(SiteIsolation, IntentionalAboutBlankIframeBackForwardNotSkipped)
{
    // Regression test for the URL-heuristic gap in isStaleInitialAboutBlankIframeTarget
    // (https://bugs.webkit.org/show_bug.cgi?id=317458). A child frame that navigates
    // *intentionally* to about:blank after its first real load produces a legitimate,
    // traversable back/forward entry — distinct from the frame's initial empty document.
    // A URL-string guard would wrongly skip the traversal into that entry; the
    // authoritative isInitialAboutBlank flag lets it through.
    HTTPServer server({
        { "/example"_s, { "<iframe src='https://webkit.org/a'></iframe>"_s } },
        { "/a"_s, { "<script> alert('a'); </script>"_s } },
        { "/c"_s, { "<script> alert('c'); </script>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server);
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    EXPECT_WK_STREQ([webView _test_waitForAlert], "a");

    auto childURLIs = [webView = RetainPtr { webView }](NSString *expected) {
        for (int i = 0; i < 100; ++i) {
            RetainPtr value = [webView objectByEvaluatingJavaScript:@"location.href" inFrame:[webView firstChildFrame]];
            if ([value isKindOfClass:[NSString class]] && [(NSString *)value.get() isEqualToString:expected])
                return true;
            TestWebKitAPI::Util::runFor(0.05_s);
        }
        return false;
    };

    // Intentional about:blank navigation in the child frame, after its first real load.
    [webView evaluateJavaScript:@"location.href = 'about:blank'" inFrame:[webView firstChildFrame] completionHandler:nil];
    EXPECT_TRUE(childURLIs(@"about:blank"));

    // Navigate the child to a real URL so the live frame is on a real document.
    [webView evaluateJavaScript:@"location.href = 'https://webkit.org/c'" inFrame:[webView firstChildFrame] completionHandler:nil];
    EXPECT_WK_STREQ([webView _test_waitForAlert], "c");

    // Going back must traverse the child back to the intentional about:blank entry,
    // not leave it stranded on /c. With the old URL heuristic this was skipped.
    [webView goBack];
    EXPECT_TRUE(childURLIs(@"about:blank"));
}

TEST(SiteIsolation, AboutBlankPopupGoBackReturnsToInitiatorProcess)
{
    HTTPServer server({
        { "/example"_s, { "<script>w = window.open('https://webkit.org/webkit')</script>"_s } },
        { "/webkit"_s, { "hi"_s } },
        { "/apple"_s, { "hi"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [opener, opened] = openerAndOpenedViews(server);
    pid_t openerPID = [opener.webView mainFrame].info._processIdentifier;

    // The opener initiates the navigation to about:blank, so the popup inherits the opener's origin and process.
    [opener.webView evaluateJavaScript:@"w.location = 'about:blank'" completionHandler:nil];
    [opened.navigationDelegate waitForDidFinishNavigation];
    EXPECT_EQ([opened.webView mainFrame].info._processIdentifier, openerPID);

    [opened.webView evaluateJavaScript:@"location = 'https://apple.com/apple'" completionHandler:nil];
    [opened.navigationDelegate waitForDidFinishNavigation];
    EXPECT_NE([opened.webView mainFrame].info._processIdentifier, openerPID);

    // The apple.com document performs the traversal, but about:blank must return to the origin it inherited.
    [opened.webView goBack];
    [opened.navigationDelegate waitForDidFinishNavigation];
    EXPECT_EQ([opened.webView mainFrame].info._processIdentifier, openerPID);
    EXPECT_WK_STREQ([opener.webView objectByEvaluatingJavaScript:@"w.location.href"], "about:blank");
}

TEST(SiteIsolation, SelfInitiatedAboutBlankPopupGoBackReturnsToInitiatorProcess)
{
    // The opener's iframe keeps a webkit.org process in the browsing context group for the popup to return to.
    HTTPServer server({
        { "/example"_s, { "<iframe src='https://webkit.org/iframe'></iframe><script>onload = () => { w = window.open('https://webkit.org/webkit') }</script>"_s } },
        { "/iframe"_s, { "hi"_s } },
        { "/webkit"_s, { "hi"_s } },
        { "/apple"_s, { "hi"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [opener, opened] = openerAndOpenedViews(server);
    pid_t openerPID = [opener.webView mainFrame].info._processIdentifier;
    pid_t webKitPID = [opener.webView mainFrame].childFrames.firstObject.info._processIdentifier;
    EXPECT_NE(webKitPID, openerPID);
    EXPECT_EQ([opened.webView mainFrame].info._processIdentifier, webKitPID);

    // The popup initiates its own navigation to about:blank, so it inherits webkit.org, not its opener's origin.
    [opened.webView evaluateJavaScript:@"location = 'about:blank'" completionHandler:nil];
    [opened.navigationDelegate waitForDidFinishNavigation];
    EXPECT_EQ([opened.webView mainFrame].info._processIdentifier, webKitPID);

    [opened.webView evaluateJavaScript:@"location = 'https://apple.com/apple'" completionHandler:nil];
    [opened.navigationDelegate waitForDidFinishNavigation];
    pid_t applePID = [opened.webView mainFrame].info._processIdentifier;
    EXPECT_NE(applePID, webKitPID);
    EXPECT_NE(applePID, openerPID);

    // Neither the frame performing the traversal (apple.com) nor the opener (example.com) is the about:blank's initiator.
    [opened.webView goBack];
    [opened.navigationDelegate waitForDidFinishNavigation];
    EXPECT_EQ([opened.webView mainFrame].info._processIdentifier, webKitPID);
}

static bool waitUntilFirstChildFrameEvaluatesToTrue(TestWKWebView *webView, NSString *condition)
{
    return TestWebKitAPI::Util::waitFor([&] {
        return [[webView objectByEvaluatingJavaScript:condition inFrame:[webView firstChildFrame]] boolValue];
    });
}

static bool waitForFirstChildFrameToLoadAboutBlank(TestWKWebView *webView)
{
    return waitUntilFirstChildFrameEvaluatesToTrue(webView, @"location.href == 'about:blank' && document.readyState == 'complete'");
}

TEST(SiteIsolation, AboutBlankIframeHistoryBackReturnsToInitiatorProcess)
{
    HTTPServer server({
        { "/example"_s, { "<iframe id='iframe1' src='https://webkit.org/webkit'></iframe>"_s } },
        { "/webkit"_s, { "<script>alert('webkit')</script>"_s } },
        { "/apple"_s, { "<script>alert('apple')</script>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server);
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    EXPECT_WK_STREQ([webView _test_waitForAlert], "webkit");

    auto childFramePID = [webView = RetainPtr { webView }] {
        return [webView mainFrame].childFrames.firstObject.info._processIdentifier;
    };
    pid_t mainFramePID = [webView mainFrame].info._processIdentifier;

    [webView evaluateJavaScript:@"iframe1.src = 'about:blank'" completionHandler:nil];
    EXPECT_TRUE(waitForFirstChildFrameToLoadAboutBlank(webView.get()));
    EXPECT_EQ(childFramePID(), mainFramePID);

    [webView evaluateJavaScript:@"location.href = 'https://apple.com/apple'" inFrame:[webView firstChildFrame] completionHandler:nil];
    EXPECT_WK_STREQ([webView _test_waitForAlert], "apple");
    EXPECT_NE(childFramePID(), mainFramePID);

    [webView evaluateJavaScript:@"history.back()" inFrame:[webView firstChildFrame] completionHandler:nil];
    EXPECT_TRUE(waitForFirstChildFrameToLoadAboutBlank(webView.get()));
    EXPECT_EQ(childFramePID(), mainFramePID);
}

TEST(SiteIsolation, SelfInitiatedAboutBlankIframeHistoryBackReturnsToInitiatorProcess)
{
    // The second webkit.org iframe keeps a webkit.org process in the browsing context group for the first one to return to.
    // The shared process is disabled so that each site's iframes get their own process.
    HTTPServer server({
        { "/example"_s, { "<iframe src='https://webkit.org/frame1'></iframe><iframe src='https://webkit.org/frame2'></iframe>"_s } },
        { "/frame1"_s, { "<script>onload = () => alert('frame1')</script>"_s } },
        { "/frame2"_s, { "<script>onload = () => alert('frame2')</script>"_s } },
        { "/apple"_s, { "<script>onload = () => alert('apple')</script>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegateWithoutSharedProcess(server);
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    RetainPtr<NSString> firstAlert = [webView _test_waitForAlert];
    RetainPtr<NSString> secondAlert = [webView _test_waitForAlert];
    EXPECT_TRUE(([[NSSet setWithObjects:firstAlert.get(), secondAlert.get(), nil] isEqualToSet:[NSSet setWithObjects:@"frame1", @"frame2", nil]]));

    auto firstIframePID = [webView = RetainPtr { webView }] {
        return [webView mainFrame].childFrames.firstObject.info._processIdentifier;
    };
    pid_t mainFramePID = [webView mainFrame].info._processIdentifier;
    pid_t webKitPID = [webView mainFrame].childFrames.lastObject.info._processIdentifier;
    EXPECT_NE(webKitPID, mainFramePID);
    EXPECT_EQ(firstIframePID(), webKitPID);

    // The iframe initiates its own navigation to about:blank, so it inherits webkit.org, not its parent's origin.
    [webView evaluateJavaScript:@"location.href = 'about:blank'" inFrame:[webView firstChildFrame] completionHandler:nil];
    EXPECT_TRUE(waitForFirstChildFrameToLoadAboutBlank(webView.get()));
    EXPECT_EQ(firstIframePID(), webKitPID);

    [webView evaluateJavaScript:@"location.href = 'https://apple.com/apple'" inFrame:[webView firstChildFrame] completionHandler:nil];
    EXPECT_WK_STREQ([webView _test_waitForAlert], "apple");
    EXPECT_NE(firstIframePID(), webKitPID);

    // Only the iframe goes back; the main frame is not navigated. Neither the frame performing the traversal (apple.com)
    // nor the parent (example.com) is the about:blank's initiator.
    [webView evaluateJavaScript:@"history.back()" inFrame:[webView firstChildFrame] completionHandler:nil];
    EXPECT_TRUE(waitForFirstChildFrameToLoadAboutBlank(webView.get()));
    EXPECT_EQ(firstIframePID(), webKitPID);
    EXPECT_EQ([webView mainFrame].info._processIdentifier, mainFramePID);
}

TEST(SiteIsolation, SelfInitiatedAboutBlankIframeHistoryBackAfterReloadReturnsToInitiatorProcess)
{
    // The second webkit.org iframe keeps a webkit.org process in the browsing context group for the first one to return to.
    // The shared process is disabled so that each site's iframes get their own process.
    HTTPServer server({
        { "/example"_s, { "<iframe src='https://webkit.org/frame1'></iframe><iframe src='https://webkit.org/frame2'></iframe>"_s } },
        { "/frame1"_s, { "<script>onload = () => alert('frame1')</script>"_s } },
        { "/frame2"_s, { "<script>onload = () => alert('frame2')</script>"_s } },
        { "/apple"_s, { "<script>onload = () => alert('apple')</script>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegateWithoutSharedProcess(server);
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    RetainPtr<NSString> firstAlert = [webView _test_waitForAlert];
    RetainPtr<NSString> secondAlert = [webView _test_waitForAlert];
    EXPECT_TRUE(([[NSSet setWithObjects:firstAlert.get(), secondAlert.get(), nil] isEqualToSet:[NSSet setWithObjects:@"frame1", @"frame2", nil]]));

    auto firstIframePID = [webView = RetainPtr { webView }] {
        return [webView mainFrame].childFrames.firstObject.info._processIdentifier;
    };
    pid_t webKitPID = [webView mainFrame].childFrames.lastObject.info._processIdentifier;
    EXPECT_EQ(firstIframePID(), webKitPID);

    // The iframe initiates its own navigation to about:blank, so it inherits webkit.org, not its parent's origin.
    [webView evaluateJavaScript:@"location.href = 'about:blank'" inFrame:[webView firstChildFrame] completionHandler:nil];
    EXPECT_TRUE(waitForFirstChildFrameToLoadAboutBlank(webView.get()));

    // Reloading the about:blank must not replace the origin recorded for its history entry.
    [webView evaluateJavaScript:@"document.body.dataset.beforeReload = 'yes'; location.reload()" inFrame:[webView firstChildFrame] completionHandler:nil];
    EXPECT_TRUE(waitUntilFirstChildFrameEvaluatesToTrue(webView.get(), @"location.href == 'about:blank' && document.readyState == 'complete' && !document.body.dataset.beforeReload"));

    [webView evaluateJavaScript:@"location.href = 'https://apple.com/apple'" inFrame:[webView firstChildFrame] completionHandler:nil];
    EXPECT_WK_STREQ([webView _test_waitForAlert], "apple");
    EXPECT_NE(firstIframePID(), webKitPID);

    [webView evaluateJavaScript:@"history.back()" inFrame:[webView firstChildFrame] completionHandler:nil];
    EXPECT_TRUE(waitForFirstChildFrameToLoadAboutBlank(webView.get()));
    EXPECT_EQ(firstIframePID(), webKitPID);
}

TEST(SiteIsolation, SelfInitiatedAboutBlankIframeHistoryBackStaysInCurrentProcessWhenInitiatorProcessIsGone)
{
    // The iframe is the only webkit.org frame, so the webkit.org process goes away once it navigates to apple.com.
    HTTPServer server({
        { "/example"_s, { "<iframe src='https://webkit.org/frame1'></iframe>"_s } },
        { "/frame1"_s, { "<script>onload = () => alert('frame1')</script>"_s } },
        { "/apple"_s, { "<script>onload = () => alert('apple')</script>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegateWithoutSharedProcess(server);
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    EXPECT_WK_STREQ([webView _test_waitForAlert], "frame1");

    auto iframePID = [webView = RetainPtr { webView }] {
        return [webView mainFrame].childFrames.firstObject.info._processIdentifier;
    };
    pid_t mainFramePID = [webView mainFrame].info._processIdentifier;
    pid_t webKitPID = iframePID();
    EXPECT_NE(webKitPID, mainFramePID);

    [webView evaluateJavaScript:@"location.href = 'about:blank'" inFrame:[webView firstChildFrame] completionHandler:nil];
    EXPECT_TRUE(waitForFirstChildFrameToLoadAboutBlank(webView.get()));
    EXPECT_EQ(iframePID(), webKitPID);

    [webView evaluateJavaScript:@"location.href = 'https://apple.com/apple'" inFrame:[webView firstChildFrame] completionHandler:nil];
    EXPECT_WK_STREQ([webView _test_waitForAlert], "apple");
    pid_t applePID = iframePID();
    EXPECT_NE(applePID, webKitPID);
    EXPECT_NE(applePID, mainFramePID);
    while (processStillRunning(webKitPID))
        Util::spinRunLoop();

    // With no process left for the origin the about:blank inherited, the traversal stays in the iframe's current process.
    [webView evaluateJavaScript:@"history.back()" inFrame:[webView firstChildFrame] completionHandler:nil];
    EXPECT_TRUE(waitForFirstChildFrameToLoadAboutBlank(webView.get()));
    EXPECT_EQ(iframePID(), applePID);
    EXPECT_EQ([webView mainFrame].info._processIdentifier, mainFramePID);
}

TEST(SiteIsolation, SelfInitiatedAboutBlankIframeHistoryBackReturnsToSharedProcess)
{
    // The webkit.org iframes run in the shared process. The second one keeps it alive for the first one to return to.
    HTTPServer server({
        { "/example"_s, { "<iframe src='https://webkit.org/frame1'></iframe><iframe src='https://webkit.org/frame2'></iframe>"_s } },
        { "/frame1"_s, { "<script>onload = () => alert('frame1')</script>"_s } },
        { "/frame2"_s, { "<script>onload = () => alert('frame2')</script>"_s } },
        { "/same-site-as-main-frame"_s, { "<script>onload = () => alert('same-site-as-main-frame')</script>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);
    auto [webView, navigationDelegate] = siteIsolatedViewWithSharedProcess(server);
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    RetainPtr<NSString> firstAlert = [webView _test_waitForAlert];
    RetainPtr<NSString> secondAlert = [webView _test_waitForAlert];
    EXPECT_TRUE(([[NSSet setWithObjects:firstAlert.get(), secondAlert.get(), nil] isEqualToSet:[NSSet setWithObjects:@"frame1", @"frame2", nil]]));

    auto firstIframePID = [webView = RetainPtr { webView }] {
        return [webView mainFrame].childFrames.firstObject.info._processIdentifier;
    };
    pid_t mainFramePID = [webView mainFrame].info._processIdentifier;
    pid_t sharedProcessPID = [webView mainFrame].childFrames.lastObject.info._processIdentifier;
    EXPECT_NE(sharedProcessPID, mainFramePID);
    EXPECT_EQ(firstIframePID(), sharedProcessPID);

    [webView evaluateJavaScript:@"location.href = 'about:blank'" inFrame:[webView firstChildFrame] completionHandler:nil];
    EXPECT_TRUE(waitForFirstChildFrameToLoadAboutBlank(webView.get()));
    EXPECT_EQ(firstIframePID(), sharedProcessPID);

    [webView evaluateJavaScript:@"location.href = 'https://example.com/same-site-as-main-frame'" inFrame:[webView firstChildFrame] completionHandler:nil];
    EXPECT_WK_STREQ([webView _test_waitForAlert], "same-site-as-main-frame");
    EXPECT_EQ(firstIframePID(), mainFramePID);

    [webView evaluateJavaScript:@"history.back()" inFrame:[webView firstChildFrame] completionHandler:nil];
    EXPECT_TRUE(waitForFirstChildFrameToLoadAboutBlank(webView.get()));
    EXPECT_EQ(firstIframePID(), sharedProcessPID);
}

TEST(SiteIsolation, SrcdocIframeHistoryBackReturnsToMainFrameProcess)
{
    HTTPServer server({
        { "/example"_s, { "<iframe srcdoc=\"<script>onload = () => alert('srcdoc')</script>\"></iframe><script>onload = () => alert('example')</script>"_s } },
        { "/apple"_s, { "<script>onload = () => alert('apple')</script>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegateWithoutSharedProcess(server);
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    EXPECT_WK_STREQ([webView _test_waitForAlert], "srcdoc");
    EXPECT_WK_STREQ([webView _test_waitForAlert], "example");

    auto iframePID = [webView = RetainPtr { webView }] {
        return [webView mainFrame].childFrames.firstObject.info._processIdentifier;
    };
    pid_t mainFramePID = [webView mainFrame].info._processIdentifier;
    EXPECT_EQ(iframePID(), mainFramePID);

    [webView evaluateJavaScript:@"location.href = 'https://apple.com/apple'" inFrame:[webView firstChildFrame] completionHandler:nil];
    EXPECT_WK_STREQ([webView _test_waitForAlert], "apple");
    EXPECT_NE(iframePID(), mainFramePID);

    [webView evaluateJavaScript:@"history.back()" inFrame:[webView firstChildFrame] completionHandler:nil];
    EXPECT_WK_STREQ([webView _test_waitForAlert], "srcdoc");
    EXPECT_EQ(iframePID(), mainFramePID);
}

TEST(SiteIsolation, ProcessReuseWithBFCache)
{
    HTTPServer server({
        { "/example"_s, { "<iframe src='https://webkit.org/iframe' id='onlyiframe'></iframe>"_s } },
        { "/iframe"_s, { "hi"_s } },
        { "/iframe_with_alert"_s, { "<script>alert('loaded')</script>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    // Same as ProcessReuse but with BFCache enabled. BFCache keeps suspended
    // WebPages alive during back/forward navigation, so countWebPages can
    // temporarily exceed 2. After evicting the BFCache the count must drop
    // back to 2, confirming that WebProcessCache reuse still works correctly.
    RetainPtr processPoolConfiguration = adoptNS([[_WKProcessPoolConfiguration alloc] init]);
    processPoolConfiguration.get().usesWebProcessCache = YES;
    RetainPtr processPool = adoptNS([[WKProcessPool alloc] _initWithConfiguration:processPoolConfiguration.get()]);
    RetainPtr webViewConfiguration = server.httpsProxyConfiguration();
    [webViewConfiguration setProcessPool:processPool.get()];

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(webViewConfiguration.get());
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    [navigationDelegate waitForDidFinishNavigation];

    [webView objectByEvaluatingJavaScript:@"var frame = document.getElementById('onlyiframe'); frame.parentNode.removeChild(frame);1"];
    [webView evaluateJavaScript:@"var iframe = document.createElement('iframe');iframe.src = 'https://webkit.org/iframe_with_alert';document.body.appendChild(iframe)" completionHandler:nil];
    EXPECT_WK_STREQ([webView _test_waitForAlert], "loaded");

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.org/example"]]];
    [navigationDelegate waitForDidFinishNavigation];
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://webkit.org/example"]]];
    [navigationDelegate waitForDidFinishNavigation];
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://apple.com/example"]]];
    [navigationDelegate waitForDidFinishNavigation];

    // Evict BFCache entries so that suspended pages from prior navigations
    // are released before checking the final WebPage count.
    [webView _clearBackForwardCache];
    while (countWebPages(webView) != 2u)
        Util::spinRunLoop();
    EXPECT_EQ(countWebPages(webView), 2u);
}

TEST(SiteIsolation, HistoryTraversalAfterProvisionalProcessTerminatesBeforeCommit)
{
    size_t requestsForA { 0 };
    HTTPServer server(HTTPServer::UseCoroutines::Yes, [&](Connection connection) -> ConnectionTask {
        while (1) {
            auto request = co_await connection.awaitableReceiveHTTPRequest();
            auto path = HTTPServer::parsePath(request);
            if (path == "/a"_s) {
                // Only the first load of a gets an answer.
                if (++requestsForA == 1)
                    co_await connection.awaitableSend(HTTPResponse({ { "Cache-Control"_s, "no-store"_s } }, "a"_s).serialize());
                continue;
            }
            if (path == "/b"_s) {
                co_await connection.awaitableSend(HTTPResponse("b"_s).serialize());
                continue;
            }
            EXPECT_FALSE(true);
        }
    }, HTTPServer::Protocol::HttpsProxy);
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server);

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/a"]]];
    [navigationDelegate waitForDidFinishNavigation];
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://webkit.org/b"]]];
    [navigationDelegate waitForDidFinishNavigation];
    [webView objectByEvaluatingJavaScript:@"history.pushState(null, '', '#1')"];

    // The load of a continues in a provisional process, which is killed before the server answers it.
    [webView evaluateJavaScript:@"history.go(-2)" completionHandler:nil];
    while (requestsForA < 2)
        Util::spinRunLoop();
    pid_t provisionalProcessIdentifier = [webView _provisionalWebProcessIdentifier];
    ASSERT_TRUE(provisionalProcessIdentifier);
    kill(provisionalProcessIdentifier, 9);
    while ([webView _provisionalWebProcessIdentifier])
        Util::spinRunLoop();

    // Only check that the traversal applies. Its promises do not settle, because the back/forward list's current item
    // stayed on a after its load was dropped, so the traversal is not seen as same-origin and fires no navigate event.
    NSString *traversal = @"navigation.traverseTo(navigation.entries()[0].key);"
        "for (let i = 0; i < 200 && location.hash; ++i)"
        "    await new Promise(resolve => setTimeout(resolve, 10));"
        "return location.href;";
    EXPECT_WK_STREQ([webView objectByCallingAsyncFunction:traversal withArguments:nil], "https://webkit.org/b");
}

TEST(SiteIsolation, MultiProcessBFCacheIframeProcessSurvival)
{
    HTTPServer server({
        { "/a"_s, { "<iframe src='https://b.com/frame'></iframe>"_s } },
        { "/frame"_s, { "iframe content"_s } },
        { "/c"_s, { "page c"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto *configuration = server.httpsProxyConfiguration();
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(configuration);

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://a.com/a"]]];
    [navigationDelegate waitForDidFinishNavigationAndLoadInSubframe];

    checkFrameTreesInProcesses(webView.get(), {
        { "https://a.com"_s, { { RemoteFrame } } },
        { RemoteFrame, { { "https://b.com"_s } } },
    });

    pid_t iframePID = findFramePID(frameTrees(webView.get()).get(), FrameType::Remote);

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://c.com/c"]]];
    [navigationDelegate waitForDidFinishNavigation];

    // Iframe process must survive. Without multi-process suspension,
    // removeChildFrames() sends WebPage::Close() and kills it.
    EXPECT_TRUE(processStillRunning(iframePID));
}

// DEBUG-assert regression guard: without the fix the iframe process trips
// ASSERT(m_rootFrames.isEmpty()) (Page.cpp:577) on the eviction Close. Release has no assert,
// so the process-alive EXPECT below is only a weak secondary signal there.
TEST(SiteIsolation, MultiProcessBFCacheCrossSiteEvictionDoesNotCrashIframe)
{
    HTTPServer server({
        { "/a"_s, { "<iframe src='https://b.com/frame'></iframe>"_s } },
        { "/frame"_s, { "iframe content"_s } },
        { "/c"_s, { "page c"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    // The web process cache keeps the b.com process alive past the navigation, so eviction's
    // Close reaches a live process and runs ~Page() instead of force-killing it.
    RetainPtr processPoolConfiguration = adoptNS([[_WKProcessPoolConfiguration alloc] init]);
    processPoolConfiguration.get().usesWebProcessCache = YES;
    RetainPtr processPool = adoptNS([[WKProcessPool alloc] _initWithConfiguration:processPoolConfiguration.get()]);
    RetainPtr configuration = server.httpsProxyConfiguration();
    [configuration setProcessPool:processPool.get()];
    setFeatureEnabled(configuration.get(), @"MultiProcessBackForwardCacheEnabled", true);
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(configuration.get());

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://a.com/a"]]];
    [navigationDelegate waitForDidFinishNavigationAndLoadInSubframe];

    checkFrameTreesInProcesses(webView.get(), {
        { "https://a.com"_s, { { RemoteFrame } } },
        { RemoteFrame, { { "https://b.com"_s } } },
    });

    pid_t iframePID = findFramePID(frameTrees(webView.get()).get(), FrameType::Remote);

    // Cross-site navigation suspends a.com into the BFCache via SuspendedPageProxy; b.com keeps
    // a CachedPage and stays alive in the web process cache.
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://c.com/c"]]];
    [navigationDelegate waitForDidFinishNavigation];

    EXPECT_TRUE(processStillRunning(iframePID));

    [webView _clearBackForwardCache];

    // Let the eviction IPC (ClearCachedPage then Close) drain so a crash, if any, lands in-window.
    Util::runFor(0.5_s);
    EXPECT_TRUE(processStillRunning(iframePID));
}

// FIXME: Use openerAndOpenedViews() once MultiProcessBackForwardCacheEnabled is on by default.
TEST(SiteIsolation, MultiProcessBFCacheOpenerSkipsBFCache)
{
    HTTPServer server({
        { "/a"_s, { "<script>window.open('https://a.com/child');</script>"_s } },
        { "/child"_s, { "child page"_s } },
        { "/b"_s, { "page b"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto *configuration = server.httpsProxyConfiguration();
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(configuration);

    RetainPtr uiDelegate = adoptNS([TestUIDelegate new]);
    [webView setUIDelegate:uiDelegate.get()];
    webView.get().configuration.preferences.javaScriptCanOpenWindowsAutomatically = YES;

    __block RetainPtr<WKWebView> openedWebView;
    uiDelegate.get().createWebViewWithConfiguration = ^WKWebView *(WKWebViewConfiguration *config, WKNavigationAction *action, WKWindowFeatures *windowFeatures) {
        openedWebView = adoptNS([[WKWebView alloc] initWithFrame:CGRectZero configuration:config]);
        return openedWebView.get();
    };

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://a.com/a"]]];
    [navigationDelegate waitForDidFinishNavigation];

    // Set a BFCache marker on the opener page.
    [webView objectByEvaluatingJavaScript:@"window.__bfcacheMarker = true"];

    // Navigate to a different site to trigger PSON.
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://b.com/b"]]];
    [navigationDelegate waitForDidFinishNavigation];

    // Go back.
    [webView goBack];
    [navigationDelegate waitForDidFinishNavigation];

    // Verify the marker is gone (full reload, not BFCache restore).
    EXPECT_FALSE([[webView objectByEvaluatingJavaScript:@"window.__bfcacheMarker ? true : false"] boolValue]);
}

TEST(SiteIsolation, MultiProcessBFCacheSameSiteCaching)
{
    HTTPServer server({
        { "/a1"_s, { "page a1"_s } },
        { "/a2"_s, { "page a2"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto *configuration = server.httpsProxyConfiguration();
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(configuration);

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://a.com/a1"]]];
    [navigationDelegate waitForDidFinishNavigation];
    [webView objectByEvaluatingJavaScript:@"window.__bfcacheMarker = true"];

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://a.com/a2"]]];
    [navigationDelegate waitForDidFinishNavigation];
    [webView objectByEvaluatingJavaScript:@"window.__bfcacheMarker = true"];

    [webView goBack];
    [navigationDelegate waitForDidFinishNavigation];
    EXPECT_WK_STREQ(@"https://a.com/a1", [webView URL].absoluteString);
    EXPECT_TRUE([[webView objectByEvaluatingJavaScript:@"window.__bfcacheMarker ? true : false"] boolValue]);

    [webView goForward];
    [navigationDelegate waitForDidFinishNavigation];
    EXPECT_WK_STREQ(@"https://a.com/a2", [webView URL].absoluteString);
    EXPECT_TRUE([[webView objectByEvaluatingJavaScript:@"window.__bfcacheMarker ? true : false"] boolValue]);
}

TEST(SiteIsolation, MultiProcessBFCacheSameSiteWithCrossSiteIframe)
{
    HTTPServer server({
        { "/a1"_s, { "<iframe src='https://b.com/frame'></iframe>"_s } },
        { "/frame"_s, { "iframe content"_s } },
        { "/a2"_s, { "page a2"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto *configuration = server.httpsProxyConfiguration();
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(configuration);

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://a.com/a1"]]];
    [navigationDelegate waitForDidFinishNavigationAndLoadInSubframe];
    [webView objectByEvaluatingJavaScript:@"window.__bfcacheMarker = true"];
    [webView objectByEvaluatingJavaScript:@"window.__iframeBfcacheMarker = true" inFrame:[webView firstChildFrame]];

    pid_t iframePID = findFramePID(frameTrees(webView.get()).get(), FrameType::Remote);
    EXPECT_NE(iframePID, 0);

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://a.com/a2"]]];
    [navigationDelegate waitForDidFinishNavigation];

    [webView goBack];
    [navigationDelegate waitForDidFinishNavigation];
    EXPECT_WK_STREQ(@"https://a.com/a1", [webView URL].absoluteString);
    // BFCache marker IS preserved — page was cached with iframe coordination
    EXPECT_TRUE([[webView objectByEvaluatingJavaScript:@"window.__bfcacheMarker ? true : false"] boolValue]);
    // Iframe process was suspended, not killed
    EXPECT_TRUE(processStillRunning(iframePID));

    // Wait for the cross-process iframe's frame tree to be fully reconstructed
    // before asserting on iframe state. waitForDidFinishNavigation only waits
    // for the main frame, and waitForDidFinishLoadInSubframe does not fire
    // during BFCache restore.
    Vector<ExpectedFrameTree> expectedAfterGoBack = {
        { "https://a.com"_s, { { RemoteFrame } } },
        { RemoteFrame, { { "https://b.com"_s } } },
    };
    while (!frameTreesMatch(frameTrees(webView.get()).get(), Vector<ExpectedFrameTree> { expectedAfterGoBack }))
        TestWebKitAPI::Util::spinRunLoop();

    // Iframe-scope BFCache marker survives — proves iframe WebPage was actually
    // suspended and restored via UIProcess coordination, not reloaded.
    EXPECT_TRUE([[webView objectByEvaluatingJavaScript:@"window.__iframeBfcacheMarker ? true : false" inFrame:[webView firstChildFrame]] boolValue]);

    checkFrameTreesInProcesses(webView.get(), WTF::move(expectedAfterGoBack));
}

TEST(SiteIsolation, MultiProcessBFCacheGoBackToIntermediateEntryDoesNotHang)
{
    // Same-site main-frame chain a -> b -> c, each hosting the same cross-site iframe. The iframe
    // process is suspended when the first entry (a) is cached, so it cannot also cache the
    // intermediate entry (b): its single live page is already suspended. Going back to b must
    // therefore fall back to a normal load instead of attempting a back/forward-cache restore of
    // iframe children that were never cached — which used to hang on a reload that never fired
    // didFinishNavigation.
    HTTPServer server({
        { "/a"_s, { "<iframe src='https://b.com/frame'></iframe>"_s } },
        { "/b"_s, { "<iframe src='https://b.com/frame'></iframe>"_s } },
        { "/c"_s, { "<iframe src='https://b.com/frame'></iframe>"_s } },
        { "/frame"_s, { "iframe content"_s } },
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server);

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://a.com/a"]]];
    [navigationDelegate waitForDidFinishNavigationAndLoadInSubframe];
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://a.com/b"]]];
    [navigationDelegate waitForDidFinishNavigationAndLoadInSubframe];
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://a.com/c"]]];
    [navigationDelegate waitForDidFinishNavigationAndLoadInSubframe];

    EXPECT_EQ([webView backForwardList].backList.count, (NSUInteger)2);

    // Back to the intermediate entry b. Must complete (not hang) and land on b.
    [webView goBack];
    [navigationDelegate waitForDidFinishNavigation];
    EXPECT_WK_STREQ(@"https://a.com/b", [webView URL].absoluteString);

    // The cross-site iframe subtree must be reconstructed after the fallback load — a regression
    // that completed the main-frame navigation but dropped the iframe would otherwise pass.
    Vector<ExpectedFrameTree> expectedAfterGoBack = {
        { "https://a.com"_s, { { RemoteFrame } } },
        { RemoteFrame, { { "https://b.com"_s } } },
    };
    while (!frameTreesMatch(frameTrees(webView.get()).get(), Vector<ExpectedFrameTree> { expectedAfterGoBack }))
        TestWebKitAPI::Util::spinRunLoop();
    checkFrameTreesInProcesses(webView.get(), WTF::move(expectedAfterGoBack));
}

TEST(SiteIsolation, MultiProcessBFCacheSameSiteWithCrossSiteIframeMultipleCycles)
{
    HTTPServer server({
        { "/a1"_s, { "<iframe src='https://b.com/frame'></iframe>"_s } },
        { "/frame"_s, { "iframe content"_s } },
        { "/a2"_s, { "page a2"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto *configuration = server.httpsProxyConfiguration();
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(configuration);

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://a.com/a1"]]];
    [navigationDelegate waitForDidFinishNavigationAndLoadInSubframe];
    [webView objectByEvaluatingJavaScript:@"window.__bfcacheMarker = true"];
    [webView objectByEvaluatingJavaScript:@"window.__iframeBfcacheMarker = true" inFrame:[webView firstChildFrame]];

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://a.com/a2"]]];
    [navigationDelegate waitForDidFinishNavigation];
    [webView objectByEvaluatingJavaScript:@"window.__bfcacheMarker = true"];

    Vector<ExpectedFrameTree> expectedOnA1 = {
        { "https://a.com"_s, { { RemoteFrame } } },
        { RemoteFrame, { { "https://b.com"_s } } },
    };

    for (int i = 0; i < 3; i++) {
        [webView goBack];
        [navigationDelegate waitForDidFinishNavigation];
        EXPECT_WK_STREQ(@"https://a.com/a1", [webView URL].absoluteString);
        EXPECT_TRUE([[webView objectByEvaluatingJavaScript:@"window.__bfcacheMarker ? true : false"] boolValue]);

        while (!frameTreesMatch(frameTrees(webView.get()).get(), Vector<ExpectedFrameTree> { expectedOnA1 }))
            TestWebKitAPI::Util::spinRunLoop();
        // Iframe-scope marker must survive every suspend/restore cycle.
        EXPECT_TRUE([[webView objectByEvaluatingJavaScript:@"window.__iframeBfcacheMarker ? true : false" inFrame:[webView firstChildFrame]] boolValue]);

        [webView goForward];
        [navigationDelegate waitForDidFinishNavigation];
        EXPECT_WK_STREQ(@"https://a.com/a2", [webView URL].absoluteString);
        EXPECT_TRUE([[webView objectByEvaluatingJavaScript:@"window.__bfcacheMarker ? true : false"] boolValue]);
    }
}

// Cross-site navigation A → data: URL, then back to A. Without the SI carve-out in
// WebProcessPool::processForNavigationInternal, data: URLs are treated as same-origin
// (NavigationAction::shouldTreatAsSameOriginNavigation hard-codes that), so no swap,
// no SuspendedPageProxy, and goBack falls through to a fresh load.
TEST(SiteIsolation, MultiProcessBFCacheCrossSiteToDataURL)
{
    HTTPServer server({
        { "/a"_s, { "page a"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto *configuration = server.httpsProxyConfiguration();
    [configuration _setAllowTopNavigationToDataURLs:YES];
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(configuration);

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://a.com/a"]]];
    [navigationDelegate waitForDidFinishNavigation];
    [webView objectByEvaluatingJavaScript:@"window.__bfcacheMarker = true"];

    [webView evaluateJavaScript:@"window.location.href = \"data:text/html,<body>data url</body>\"" completionHandler:nil];
    [navigationDelegate waitForDidFinishNavigation];

    [webView goBack];
    [navigationDelegate waitForDidFinishNavigation];

    EXPECT_WK_STREQ(@"https://a.com/a", [webView URL].absoluteString);
    EXPECT_TRUE([[webView objectByEvaluatingJavaScript:@"window.__bfcacheMarker ? true : false"] boolValue]);
}

// Multiple sequential data: URL navigations: A -> data:1 -> data:2 -> back -> back.
// Each cross-origin navigation lands on an empty-Site target, so each step exercises
// the relaxed (non-isEmpty) suspended-page lookup. Both back-navigations must restore
// from the correct SuspendedPageProxy.
TEST(SiteIsolation, MultiProcessBFCacheCrossSiteToMultipleDataURLs)
{
    HTTPServer server({
        { "/a"_s, { "page a"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto *configuration = server.httpsProxyConfiguration();
    [configuration _setAllowTopNavigationToDataURLs:YES];
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(configuration);

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://a.com/a"]]];
    [navigationDelegate waitForDidFinishNavigation];
    [webView objectByEvaluatingJavaScript:@"window.__marker = 'A'"];

    [webView evaluateJavaScript:@"window.location.href = \"data:text/html,<body>data1</body><script>window.__marker='D1'</script>\"" completionHandler:nil];
    [navigationDelegate waitForDidFinishNavigation];
    EXPECT_WK_STREQ(@"D1", [webView objectByEvaluatingJavaScript:@"window.__marker"]);

    [webView evaluateJavaScript:@"window.location.href = \"data:text/html,<body>data2</body><script>window.__marker='D2'</script>\"" completionHandler:nil];
    [navigationDelegate waitForDidFinishNavigation];
    EXPECT_WK_STREQ(@"D2", [webView objectByEvaluatingJavaScript:@"window.__marker"]);

    [webView goBack];
    [navigationDelegate waitForDidFinishNavigation];
    EXPECT_TRUE([[webView URL].absoluteString hasPrefix:@"data:text/html,"]);
    EXPECT_WK_STREQ(@"D1", [webView objectByEvaluatingJavaScript:@"window.__marker"]);

    [webView goBack];
    [navigationDelegate waitForDidFinishNavigation];
    EXPECT_WK_STREQ(@"https://a.com/a", [webView URL].absoluteString);
    EXPECT_WK_STREQ(@"A", [webView objectByEvaluatingJavaScript:@"window.__marker"]);
}

// Cross-origin navigation through a string-returning javascript: URL. Top-level
// navigation to javascript: replaces the document content but does not change the
// URL or create a back-forward entry; verify that the carve-out (keyed on
// protocolIsData()) does not accidentally process-swap for this scheme.
TEST(SiteIsolation, MultiProcessBFCacheCrossSiteToJavaScriptURL)
{
    HTTPServer server({
        { "/a"_s, { "page a"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto *configuration = server.httpsProxyConfiguration();
    [configuration _setAllowTopNavigationToDataURLs:YES];
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(configuration);

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://a.com/a"]]];
    [navigationDelegate waitForDidFinishNavigation];
    NSUInteger bfListBefore = [[[webView backForwardList] backList] count];
    pid_t pidBefore = [webView _webProcessIdentifier];

    __block bool jsRan = false;
    [webView evaluateJavaScript:@"window.location.href = \"javascript:'<body>js url</body>'\"" completionHandler:^(id, NSError *) {
        jsRan = true;
    }];
    TestWebKitAPI::Util::run(&jsRan);
    TestWebKitAPI::Util::spinRunLoop(10);

    EXPECT_WK_STREQ(@"https://a.com/a", [webView URL].absoluteString);
    EXPECT_EQ(bfListBefore, [[[webView backForwardList] backList] count]);
    EXPECT_EQ(pidBefore, [webView _webProcessIdentifier]);
}

TEST(SiteIsolation, MultiProcessBFCacheSameSiteWithDifferentCrossSiteIframes)
{
    HTTPServer server({
        { "/a1"_s, { "<iframe src='https://b.com/bframe'></iframe>"_s } },
        { "/bframe"_s, { "b iframe content"_s } },
        { "/a2"_s, { "<iframe src='https://c.com/cframe'></iframe>"_s } },
        { "/cframe"_s, { "c iframe content"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto *configuration = server.httpsProxyConfiguration();
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(configuration);

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://a.com/a1"]]];
    [navigationDelegate waitForDidFinishNavigationAndLoadInSubframe];

    EXPECT_WK_STREQ(@"https://b.com/bframe", [webView objectByEvaluatingJavaScript:@"location.href" inFrame:[webView firstChildFrame]]);
    [webView objectByEvaluatingJavaScript:@"window.__bfcacheMarker_a1 = true"];
    [webView objectByEvaluatingJavaScript:@"window.__iframeBfcacheMarker = true" inFrame:[webView firstChildFrame]];

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://a.com/a2"]]];
    [navigationDelegate waitForDidFinishNavigationAndLoadInSubframe];

    EXPECT_WK_STREQ(@"https://c.com/cframe", [webView objectByEvaluatingJavaScript:@"location.href" inFrame:[webView firstChildFrame]]);

    [webView goBack];
    [navigationDelegate waitForDidFinishNavigation];

    EXPECT_WK_STREQ(@"https://a.com/a1", [webView URL].absoluteString);
    EXPECT_TRUE([[webView objectByEvaluatingJavaScript:@"window.__bfcacheMarker_a1 ? true : false"] boolValue]);

    // The iframe subtree is reattached after the main frame commits, so c.com is still the child frame for a moment after the navigation finishes.
    while (![[webView firstChildFrame].securityOrigin.host isEqualToString:@"b.com"])
        Util::spinRunLoop();

    EXPECT_WK_STREQ(@"https://b.com/bframe", [webView objectByEvaluatingJavaScript:@"location.href" inFrame:[webView firstChildFrame]]);
    EXPECT_TRUE([[webView objectByEvaluatingJavaScript:@"window.__iframeBfcacheMarker ? true : false" inFrame:[webView firstChildFrame]] boolValue]);
}

TEST(SiteIsolation, IframePushStateBackForwardRoutesToIframe)
{
    HTTPServer server({
        { "/main"_s, { "<iframe src='https://a.com/frame'></iframe>"_s } },
        { "/frame"_s, { "iframe content"_s } },
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server);

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://a.com/main"]]];
    [navigationDelegate waitForDidFinishNavigationAndLoadInSubframe];

    WKFrameInfo *iframe = [webView firstChildFrame];

    [webView objectByEvaluatingJavaScript:@"history.pushState(null, '', '?1')" inFrame:iframe];
    [webView objectByEvaluatingJavaScript:@"history.pushState(null, '', '?2')" inFrame:iframe];
    [webView objectByEvaluatingJavaScript:@"history.pushState(null, '', '?3')" inFrame:iframe];

    EXPECT_WK_STREQ(@"?3", [webView objectByEvaluatingJavaScript:@"location.search" inFrame:iframe]);
    EXPECT_WK_STREQ(@"https://a.com/main", [webView URL].absoluteString);

    [webView objectByEvaluatingJavaScript:@"history.back()" inFrame:iframe];
    while (![[webView objectByEvaluatingJavaScript:@"location.search" inFrame:iframe] isEqualToString:@"?2"])
        TestWebKitAPI::Util::spinRunLoop();
    EXPECT_WK_STREQ(@"?2", [webView objectByEvaluatingJavaScript:@"location.search" inFrame:iframe]);
    EXPECT_WK_STREQ(@"https://a.com/main", [webView URL].absoluteString);

    [webView objectByEvaluatingJavaScript:@"history.back()" inFrame:iframe];
    while (![[webView objectByEvaluatingJavaScript:@"location.search" inFrame:iframe] isEqualToString:@"?1"])
        TestWebKitAPI::Util::spinRunLoop();
    EXPECT_WK_STREQ(@"?1", [webView objectByEvaluatingJavaScript:@"location.search" inFrame:iframe]);
    EXPECT_WK_STREQ(@"https://a.com/main", [webView URL].absoluteString);

    [webView objectByEvaluatingJavaScript:@"history.back()" inFrame:iframe];
    while (![[webView objectByEvaluatingJavaScript:@"location.search" inFrame:iframe] isEqualToString:@""])
        TestWebKitAPI::Util::spinRunLoop();
    EXPECT_WK_STREQ(@"", [webView objectByEvaluatingJavaScript:@"location.search" inFrame:iframe]);
    EXPECT_WK_STREQ(@"https://a.com/main", [webView URL].absoluteString);
}

TEST(SiteIsolation, MultiProcessBFCacheGoForwardSimple)
{
    HTTPServer server({
        { "/a"_s, { "page a"_s } },
        { "/b"_s, { "page b"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto *configuration = server.httpsProxyConfiguration();
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(configuration);

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://a.com/a"]]];
    [navigationDelegate waitForDidFinishNavigation];
    [webView objectByEvaluatingJavaScript:@"window.__bfcacheMarker = true"];

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://b.com/b"]]];
    [navigationDelegate waitForDidFinishNavigation];
    [webView objectByEvaluatingJavaScript:@"window.__bfcacheMarker = true"];

    // Cycle through back/forward 5 times to exercise BFCache eviction and
    // re-suspension. Without fixes for stale RemotePageProxy, wrong
    // frameItemID in SetIsSuspended, and SuspendedPageProxy eviction
    // killing the live WebPage, this loop fails on cycle 3+.
    for (int i = 0; i < 5; i++) {
        [webView goBack];
        [navigationDelegate waitForDidFinishNavigation];
        EXPECT_WK_STREQ(@"https://a.com/a", [webView URL].absoluteString);
        EXPECT_TRUE([[webView objectByEvaluatingJavaScript:@"window.__bfcacheMarker ? true : false"] boolValue]);

        [webView goForward];
        [navigationDelegate waitForDidFinishNavigation];
        EXPECT_WK_STREQ(@"https://b.com/b", [webView URL].absoluteString);
        EXPECT_TRUE([[webView objectByEvaluatingJavaScript:@"window.__bfcacheMarker ? true : false"] boolValue]);
    }
}

TEST(SiteIsolation, MultiProcessBFCacheGoForward)
{
    // The bug requires C to have an iframe from a.com so that when C is
    // suspended during goBack, SetSubframesSuspended(true) is sent to
    // a.com's process — the same process that just restored A from BFCache.
    HTTPServer server({
        { "/a"_s, { "<iframe src='https://b.com/frame'></iframe>"_s } },
        { "/frame"_s, { "iframe content"_s } },
        { "/c"_s, { "<iframe src='https://a.com/aframe'></iframe>"_s } },
        { "/aframe"_s, { "a.com iframe in c"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto *configuration = server.httpsProxyConfiguration();
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(configuration);

    // Step 1: Load A (a.com) with cross-site iframe (b.com).
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://a.com/a"]]];
    [navigationDelegate waitForDidFinishNavigationAndLoadInSubframe];
    [webView objectByEvaluatingJavaScript:@"window.__bfcacheMarker_a = true"];

    checkFrameTreesInProcesses(webView.get(), {
        { "https://a.com"_s, { { RemoteFrame } } },
        { RemoteFrame, { { "https://b.com"_s } } },
    });

    // Step 2: Navigate to C (c.com with iframe from a.com).
    // This triggers BFCache suspension of A.
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://c.com/c"]]];
    [navigationDelegate waitForDidFinishNavigationAndLoadInSubframe];
    [webView objectByEvaluatingJavaScript:@"window.__bfcacheMarker_c = true"];

    checkFrameTreesInProcesses(webView.get(), {
        { "https://c.com"_s, { { RemoteFrame } } },
        { RemoteFrame, { { "https://a.com"_s } } },
    });

    // Step 3: Go back (BFCache restore of A).
    // During commit, C is suspended and SuspendWithFrameItem is
    // sent to a.com's process for C's iframe — same process as A's main.
    [webView goBack];
    [navigationDelegate waitForDidFinishNavigation];
    EXPECT_TRUE([[webView objectByEvaluatingJavaScript:@"window.__bfcacheMarker_a ? true : false"] boolValue]);

    // Step 4: Go forward (navigate to C again) — this triggers the bug.
    // goToBackForwardItem is sent to a.com's process but
    // m_mainFrame->coreLocalFrame() is null, causing a silent bail-out.
    [webView goForward];
    [navigationDelegate waitForDidFinishNavigation];

    EXPECT_WK_STREQ(@"https://c.com/c", [webView URL].absoluteString);
    EXPECT_TRUE([[webView objectByEvaluatingJavaScript:@"window.__bfcacheMarker_c ? true : false"] boolValue]);
}

TEST(SiteIsolation, MultiProcessBFCacheRestoreWithCrossSiteIframeDoesNotCrash)
{
    // Regression test for bug 318179. /a1 and /a2 are same-site so the main frame is not
    // process-swapped: the back/forward item gets a BFCache entry but no SuspendedPageProxy,
    // so goBack restores via RestoreWithFrameItem dispatched straight to the iframe process
    // while /a2's subframe is still attached there.
    HTTPServer server({
        { "/a1"_s, { "<iframe src='https://b.com/frame'></iframe>"_s } },
        { "/a2"_s, { "<iframe src='https://b.com/frame'></iframe>"_s } },
        { "/frame"_s, { "iframe content"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto *configuration = server.httpsProxyConfiguration();
    setFeatureEnabled(configuration, @"MultiProcessBackForwardCacheEnabled", true);
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(configuration);

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://a.com/a1"]]];
    [navigationDelegate waitForDidFinishNavigationAndLoadInSubframe];
    [webView objectByEvaluatingJavaScript:@"window.__bfcacheMarker_a1 = true"];
    [webView objectByEvaluatingJavaScript:@"window.__iframeBfcacheMarker = true" inFrame:[webView firstChildFrame]];

    checkFrameTreesInProcesses(webView.get(), {
        { "https://a.com"_s, { { RemoteFrame } } },
        { RemoteFrame, { { "https://b.com"_s } } },
    });

    pid_t iframePID = findFramePID(frameTrees(webView.get()).get(), FrameType::Remote);
    EXPECT_NE(iframePID, 0);

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://a.com/a2"]]];
    [navigationDelegate waitForDidFinishNavigationAndLoadInSubframe];

    checkFrameTreesInProcesses(webView.get(), {
        { "https://a.com"_s, { { RemoteFrame } } },
        { RemoteFrame, { { "https://b.com"_s } } },
    });

    [webView goBack];
    [navigationDelegate waitForDidFinishNavigation];

    EXPECT_WK_STREQ(@"https://a.com/a1", [webView URL].absoluteString);
    EXPECT_TRUE([[webView objectByEvaluatingJavaScript:@"window.__bfcacheMarker_a1 ? true : false"] boolValue]);

    // Drain the RestoreWithFrameItem IPC so an iframe-process crash lands in-window.
    Util::runFor(0.5_s);
    EXPECT_TRUE(processStillRunning(iframePID));

    Vector<ExpectedFrameTree> expectedAfterGoBack = {
        { "https://a.com"_s, { { RemoteFrame } } },
        { RemoteFrame, { { "https://b.com"_s } } },
    };
    while (!frameTreesMatch(frameTrees(webView.get()).get(), Vector<ExpectedFrameTree> { expectedAfterGoBack }))
        TestWebKitAPI::Util::spinRunLoop();
    checkFrameTreesInProcesses(webView.get(), WTF::move(expectedAfterGoBack));

    // Reading the iframe-scope marker round-trips to the iframe process, proving it restored rather than crashed and reloaded.
    EXPECT_TRUE([[webView objectByEvaluatingJavaScript:@"window.__iframeBfcacheMarker ? true : false" inFrame:[webView firstChildFrame]] boolValue]);
}

TEST(SiteIsolation, MultiProcessBFCacheSameSiteReusedIframeNotFrozen)
{
    HTTPServer server({
        { "/a1"_s, { "<iframe src='https://b.com/frame1'></iframe>"_s } },
        { "/a2"_s, { "<iframe src='https://b.com/frame2'></iframe>"_s } },
        { "/frame1"_s, { "frame1"_s } },
        { "/frame2"_s, { "frame2"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto *configuration = server.httpsProxyConfiguration();
    setFeatureEnabled(configuration, @"MultiProcessBackForwardCacheEnabled", true);
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(configuration, CGRectMake(0, 0, 800, 600));

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://a.com/a1"]]];
    [navigationDelegate waitForDidFinishNavigationAndLoadInSubframe];

    pid_t iframePID1 = findFramePID(frameTrees(webView.get()).get(), FrameType::Remote);
    EXPECT_NE(iframePID1, 0);

    // frame1 renders normally before ever being cached.
    startCountingAnimationFrames(webView.get(), [webView firstChildFrame]);
    expectAnimationFrameCountToIncrease(webView.get(), [webView firstChildFrame]);

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://a.com/a2"]]];
    [navigationDelegate waitForDidFinishNavigationAndLoadInSubframe];

    // frame2's rendering must not have been frozen by frame1's earlier caching.
    startCountingAnimationFrames(webView.get(), [webView firstChildFrame]);
    expectAnimationFrameCountToIncrease(webView.get(), [webView firstChildFrame]);
}

TEST(SiteIsolation, MultiProcessBFCacheRestoreRerendersReattachedIframe)
{
    HTTPServer server({
        { "/a1"_s, { "<iframe src='https://b.com/frame1'></iframe>"_s } },
        { "/a2"_s, { "<iframe src='https://b.com/frame2'></iframe>"_s } },
        { "/frame1"_s, { "frame1"_s } },
        { "/frame2"_s, { "frame2"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto *configuration = server.httpsProxyConfiguration();
    setFeatureEnabled(configuration, @"MultiProcessBackForwardCacheEnabled", true);
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(configuration, CGRectMake(0, 0, 800, 600));

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://a.com/a1"]]];
    [navigationDelegate waitForDidFinishNavigationAndLoadInSubframe];
    [webView objectByEvaluatingJavaScript:@"window.__bfcacheMarker_a1 = true"];

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://a.com/a2"]]];
    [navigationDelegate waitForDidFinishNavigationAndLoadInSubframe];

    [webView goBack];
    [navigationDelegate waitForDidFinishNavigation];

    EXPECT_WK_STREQ(@"https://a.com/a1", [webView URL].absoluteString);
    EXPECT_TRUE([[webView objectByEvaluatingJavaScript:@"window.__bfcacheMarker_a1 ? true : false"] boolValue]);

    Vector<ExpectedFrameTree> expectedAfterGoBack = {
        { "https://a.com"_s, { { RemoteFrame } } },
        { RemoteFrame, { { "https://b.com"_s } } },
    };
    while (!frameTreesMatch(frameTrees(webView.get()).get(), Vector<ExpectedFrameTree> { expectedAfterGoBack }))
        TestWebKitAPI::Util::spinRunLoop();
    checkFrameTreesInProcesses(webView.get(), WTF::move(expectedAfterGoBack));

    // Verify rendering is resumed.
    startCountingAnimationFrames(webView.get(), [webView firstChildFrame]);
    expectAnimationFrameCountToIncrease(webView.get(), [webView firstChildFrame]);
}

TEST(SiteIsolation, MultiProcessBFCacheRepeatedSameSiteSuspendCachesEachEntry)
{
    HTTPServer server({
        { "/a1"_s, { "<iframe src='https://b.com/frame1'></iframe>"_s } },
        { "/a2"_s, { "<iframe src='https://b.com/frame2'></iframe>"_s } },
        { "/a3"_s, { "<iframe src='https://b.com/frame3'></iframe>"_s } },
        { "/frame1"_s, { "frame1"_s } },
        { "/frame2"_s, { "frame2"_s } },
        { "/frame3"_s, { "frame3"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto *configuration = server.httpsProxyConfiguration();
    setFeatureEnabled(configuration, @"MultiProcessBackForwardCacheEnabled", true);
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(configuration, CGRectMake(0, 0, 800, 600));

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://a.com/a1"]]];
    [navigationDelegate waitForDidFinishNavigationAndLoadInSubframe];
    pid_t iframePID1 = findFramePID(frameTrees(webView.get()).get(), FrameType::Remote);
    EXPECT_NE(iframePID1, 0);

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://a.com/a2"]]];
    [navigationDelegate waitForDidFinishNavigationAndLoadInSubframe];
    [webView objectByEvaluatingJavaScript:@"window.__bfcacheMarker_a2 = true" inFrame:[webView firstChildFrame]];

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://a.com/a3"]]];
    [navigationDelegate waitForDidFinishNavigationAndLoadInSubframe];

    // frame3 must render normally regardless of how many times this WebPage was suspended before.
    startCountingAnimationFrames(webView.get(), [webView firstChildFrame]);
    expectAnimationFrameCountToIncrease(webView.get(), [webView firstChildFrame]);

    [webView goBack];
    [navigationDelegate waitForDidFinishNavigation];
    EXPECT_WK_STREQ(@"https://a.com/a2", [webView URL].absoluteString);

    Vector<ExpectedFrameTree> expectedAfterGoBack = {
        { "https://a.com"_s, { { RemoteFrame } } },
        { RemoteFrame, { { "https://b.com"_s } } },
    };
    while (!frameTreesMatch(frameTrees(webView.get()).get(), Vector<ExpectedFrameTree> { expectedAfterGoBack }))
        TestWebKitAPI::Util::spinRunLoop();
    checkFrameTreesInProcesses(webView.get(), WTF::move(expectedAfterGoBack));

    // Confirm page is restored from cache.
    EXPECT_TRUE([[webView objectByEvaluatingJavaScript:@"window.__bfcacheMarker_a2 ? true : false" inFrame:[webView firstChildFrame]] boolValue]);
}

TEST(SiteIsolation, MultiProcessBFCacheSameSiteEvictionDoesNotCrashIframe)
{
    HTTPServer server({
        { "/a1"_s, { "<iframe src='https://b.com/frame1'></iframe>"_s } },
        { "/a2"_s, { "<iframe src='https://b.com/frame2'></iframe>"_s } },
        { "/frame1"_s, { "frame1"_s } },
        { "/frame2"_s, { "frame2"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto *configuration = server.httpsProxyConfiguration();
    setFeatureEnabled(configuration, @"MultiProcessBackForwardCacheEnabled", true);
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(configuration, CGRectMake(0, 0, 800, 600));

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://a.com/a1"]]];
    [navigationDelegate waitForDidFinishNavigationAndLoadInSubframe];
    [webView objectByEvaluatingJavaScript:@"window.__bfcacheMarker_a1 = true" inFrame:[webView firstChildFrame]];

    pid_t iframePID = findFramePID(frameTrees(webView.get()).get(), FrameType::Remote);
    EXPECT_NE(iframePID, 0);

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://a.com/a2"]]];
    [navigationDelegate waitForDidFinishNavigationAndLoadInSubframe];

    [webView _clearBackForwardCache];

    startCountingAnimationFrames(webView.get(), [webView firstChildFrame]);
    // Verify process does not crash after processing ClearCachedPage message.
    EXPECT_TRUE(processStillRunning(iframePID));
    expectAnimationFrameCountToIncrease(webView.get(), [webView firstChildFrame]);

    // Confirm the entry was actually evicted and page is loaded from network.
    [webView goBack];
    [navigationDelegate waitForDidFinishNavigation];
    EXPECT_WK_STREQ(@"https://a.com/a1", [webView URL].absoluteString);
    EXPECT_FALSE([[webView objectByEvaluatingJavaScript:@"window.__bfcacheMarker_a1 ? true : false" inFrame:[webView firstChildFrame]] boolValue]);
}

TEST(SiteIsolation, MultiProcessBFCacheSameSiteCachedLocalRootFrameNoRenderingUpdate)
{
    HTTPServer server({
        { "/a1"_s, { "<iframe src='https://b.com/frame'></iframe>"_s } },
        { "/a2"_s, { "a2"_s } },
        { "/frame"_s, { "<iframe src='https://a.com/grandchild'></iframe>"_s } },
        { "/grandchild"_s, { "grandchild"_s } },
    }, HTTPServer::Protocol::HttpsProxy);

    auto *configuration = server.httpsProxyConfiguration();
    setFeatureEnabled(configuration, @"MultiProcessBackForwardCacheEnabled", true);
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(configuration, CGRectMake(0, 0, 800, 600));

    Vector<ExpectedFrameTree> expectedWithGrandchild = {
        { "https://a.com"_s, { { RemoteFrame, { { "https://a.com"_s } } } } },
        { RemoteFrame, { { "https://b.com"_s, { { RemoteFrame } } } } },
    };
    auto waitForFrameTrees = [&] {
        TestWebKitAPI::Util::waitFor([&] {
            return frameTreesMatch(frameTrees(webView.get()).get(), Vector<ExpectedFrameTree> { expectedWithGrandchild });
        });
        checkFrameTreesInProcesses(frameTrees(webView.get()).get(), expectedWithGrandchild);
    };

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://a.com/a1"]]];
    [navigationDelegate waitForDidFinishNavigationAndLoadInSubframe];
    waitForFrameTrees();
    [webView waitForNextPresentationUpdate];

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://a.com/a2"]]];
    [navigationDelegate waitForDidFinishNavigation];
    [webView waitForNextPresentationUpdate];

    [webView goBack];
    [navigationDelegate waitForDidFinishNavigation];
    waitForFrameTrees();
    [webView waitForNextPresentationUpdate];
}

TEST(SiteIsolation, MultiProcessBFCacheSameSiteNavAfterRestore)
{
    // Regression test for stale process in processForTheFrameItem.
    // History: a.com/a1 → a.com/a2 → b.com/b
    // Cycling back through same-site pages (a2→a1) and then forward
    // to b.com exercises the code path where processForTheFrameItem
    // could return a stale cross-site process with no RemotePageProxy.
    HTTPServer server({
        { "/a1"_s, { "page a1"_s } },
        { "/a2"_s, { "page a2"_s } },
        { "/b"_s, { "page b"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto *configuration = server.httpsProxyConfiguration();
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(configuration);

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://a.com/a1"]]];
    [navigationDelegate waitForDidFinishNavigation];
    [webView objectByEvaluatingJavaScript:@"window.__bfcacheMarker_a1 = true"];

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://a.com/a2"]]];
    [navigationDelegate waitForDidFinishNavigation];
    [webView objectByEvaluatingJavaScript:@"window.__bfcacheMarker_a2 = true"];

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://b.com/b"]]];
    [navigationDelegate waitForDidFinishNavigation];
    [webView objectByEvaluatingJavaScript:@"window.__bfcacheMarker_b = true"];

    for (int i = 0; i < 3; i++) {
        [webView goBack];
        [navigationDelegate waitForDidFinishNavigation];
        EXPECT_WK_STREQ(@"https://a.com/a2", [webView URL].absoluteString);
        EXPECT_TRUE([[webView objectByEvaluatingJavaScript:@"window.__bfcacheMarker_a2 ? true : false"] boolValue]);

        [webView goBack];
        [navigationDelegate waitForDidFinishNavigation];
        EXPECT_WK_STREQ(@"https://a.com/a1", [webView URL].absoluteString);
        EXPECT_TRUE([[webView objectByEvaluatingJavaScript:@"window.__bfcacheMarker_a1 ? true : false"] boolValue]);

        [webView goForward];
        [navigationDelegate waitForDidFinishNavigation];
        EXPECT_WK_STREQ(@"https://a.com/a2", [webView URL].absoluteString);
        EXPECT_TRUE([[webView objectByEvaluatingJavaScript:@"window.__bfcacheMarker_a2 ? true : false"] boolValue]);

        [webView goForward];
        [navigationDelegate waitForDidFinishNavigation];
        EXPECT_WK_STREQ(@"https://b.com/b", [webView URL].absoluteString);
        EXPECT_TRUE([[webView objectByEvaluatingJavaScript:@"window.__bfcacheMarker_b ? true : false"] boolValue]);
    }
}

static bool waitForHistoryTraversalToFinish(WKWebView *webView, NSString *urlString)
{
    // Each of these can reach its final value while a split traversal's second load is still pending.
    return Util::waitFor([&] {
        return ![webView isLoading] && [webView.URL.absoluteString isEqualToString:urlString] && [webView.backForwardList.currentItem.URL.absoluteString isEqualToString:urlString];
    });
}

TEST(SiteIsolation, CrossProcessHistoryTraversalCoalesce)
{
    constexpr auto pageWithIframes = "<iframe src='https://webkit.org/x'></iframe><iframe src='https://apple.com/x'></iframe>"_s;
    constexpr auto iframeBody = "x"_s;

    HTTPServer server({
        { "/a"_s, { pageWithIframes } },
        { "/b"_s, { pageWithIframes } },
        { "/c"_s, { pageWithIframes } },
        { "/x"_s, { iframeBody } },
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegateWithoutSharedProcess(server);

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/a"]]];
    [navigationDelegate waitForDidFinishNavigation];
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/b"]]];
    [navigationDelegate waitForDidFinishNavigation];
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/c"]]];
    [navigationDelegate waitForDidFinishNavigation];

    EXPECT_EQ([webView backForwardList].backList.count, (NSUInteger)2);
    EXPECT_EQ([webView backForwardList].forwardList.count, (NSUInteger)0);

    auto childFrames = [webView mainFrame].childFrames;
    EXPECT_EQ(childFrames.count, 2u);
    pid_t mainPid = [[webView mainFrame] info]._processIdentifier;
    pid_t pidWk = childFrames[0].info._processIdentifier;
    pid_t pidAp = childFrames[1].info._processIdentifier;
    EXPECT_NE(pidWk, mainPid);
    EXPECT_NE(pidAp, mainPid);
    EXPECT_NE(pidWk, pidAp);

    __block unsigned didFinishCount = 0;
    navigationDelegate.get().didFinishNavigation = ^(WKWebView *, WKNavigation *) {
        ++didFinishCount;
    };

    [webView evaluateJavaScript:@"history.back()" inFrame:childFrames[0].info completionHandler:nil];
    [webView evaluateJavaScript:@"history.back()" inFrame:childFrames[1].info completionHandler:nil];

    // A split traversal settles in two navigations, so wait for the deterministic destination.
    EXPECT_TRUE(waitForHistoryTraversalToFinish(webView.get(), @"https://example.com/a"));

    EXPECT_TRUE(didFinishCount == 1u || didFinishCount == 2u);
    EXPECT_WK_STREQ(@"https://example.com/a", [[webView URL] absoluteString]);
    EXPECT_EQ([webView backForwardList].backList.count, (NSUInteger)0);
    EXPECT_EQ([webView backForwardList].forwardList.count, (NSUInteger)2);
}

TEST(SiteIsolation, CrossProcessHistoryTraversalCoalesceWithSharedProcess)
{
    constexpr auto pageWithIframes = "<iframe src='https://webkit.org/x'></iframe><iframe src='https://apple.com/x'></iframe>"_s;
    constexpr auto iframeBody = "x"_s;

    HTTPServer server({
        { "/a"_s, { pageWithIframes } },
        { "/b"_s, { pageWithIframes } },
        { "/c"_s, { pageWithIframes } },
        { "/x"_s, { iframeBody } },
    }, HTTPServer::Protocol::HttpsProxy);

    // apple.com is excluded from the shared process so the two subframes still land in
    // different processes, which is the topology this traversal coalescing needs.
    auto [webView, navigationDelegate] = siteIsolatedViewWithSharedProcess(server, EnableProcessCache::No, nil, nil, @"apple.com");

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/a"]]];
    [navigationDelegate waitForDidFinishNavigation];
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/b"]]];
    [navigationDelegate waitForDidFinishNavigation];
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/c"]]];
    [navigationDelegate waitForDidFinishNavigation];

    EXPECT_EQ([webView backForwardList].backList.count, (NSUInteger)2);
    EXPECT_EQ([webView backForwardList].forwardList.count, (NSUInteger)0);

    auto childFrames = [webView mainFrame].childFrames;
    EXPECT_EQ(childFrames.count, 2u);
    pid_t mainPid = [[webView mainFrame] info]._processIdentifier;
    pid_t pidWk = childFrames[0].info._processIdentifier;
    pid_t pidAp = childFrames[1].info._processIdentifier;
    EXPECT_NE(pidWk, mainPid);
    EXPECT_NE(pidAp, mainPid);
    EXPECT_NE(pidWk, pidAp);

    __block unsigned didFinishCount = 0;
    navigationDelegate.get().didFinishNavigation = ^(WKWebView *, WKNavigation *) {
        ++didFinishCount;
    };

    [webView evaluateJavaScript:@"history.back()" inFrame:childFrames[0].info completionHandler:nil];
    [webView evaluateJavaScript:@"history.back()" inFrame:childFrames[1].info completionHandler:nil];

    // A split traversal settles in two navigations, so wait for the deterministic destination.
    EXPECT_TRUE(waitForHistoryTraversalToFinish(webView.get(), @"https://example.com/a"));

    EXPECT_TRUE(didFinishCount == 1u || didFinishCount == 2u);
    EXPECT_WK_STREQ(@"https://example.com/a", [[webView URL] absoluteString]);
    EXPECT_EQ([webView backForwardList].backList.count, (NSUInteger)0);
    EXPECT_EQ([webView backForwardList].forwardList.count, (NSUInteger)2);
}

TEST(SiteIsolation, CrossProcessHistoryTraversalGoMinus2)
{
    constexpr auto pageWithIframes = "<iframe src='https://webkit.org/x'></iframe><iframe src='https://apple.com/x'></iframe>"_s;
    constexpr auto iframeBody = "x"_s;

    HTTPServer server({
        { "/a"_s, { pageWithIframes } },
        { "/b"_s, { pageWithIframes } },
        { "/c"_s, { pageWithIframes } },
        { "/x"_s, { iframeBody } },
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server);

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/a"]]];
    [navigationDelegate waitForDidFinishNavigation];
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/b"]]];
    [navigationDelegate waitForDidFinishNavigation];
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/c"]]];
    [navigationDelegate waitForDidFinishNavigation];

    EXPECT_EQ([webView backForwardList].backList.count, (NSUInteger)2);
    EXPECT_EQ([webView backForwardList].forwardList.count, (NSUInteger)0);
    EXPECT_EQ([webView mainFrame].childFrames.count, 2u);

    [webView evaluateJavaScript:@"history.go(-2)" completionHandler:nil];

    EXPECT_TRUE(waitForHistoryTraversalToFinish(webView.get(), @"https://example.com/a"));

    EXPECT_WK_STREQ(@"https://example.com/a", [[webView URL] absoluteString]);
    EXPECT_EQ([webView backForwardList].backList.count, (NSUInteger)0);
    EXPECT_EQ([webView backForwardList].forwardList.count, (NSUInteger)2);
}

TEST(SiteIsolation, CrossProcessHistoryTraversalForwardInSubframeAfterGoMinus2)
{
    constexpr auto pageWithIframes = "<iframe src='https://webkit.org/x'></iframe><iframe src='https://apple.com/x'></iframe>"_s;
    constexpr auto iframeBody = "x"_s;

    HTTPServer server({
        { "/a"_s, { pageWithIframes } },
        { "/b"_s, { pageWithIframes } },
        { "/c"_s, { pageWithIframes } },
        { "/x"_s, { iframeBody } },
    }, HTTPServer::Protocol::HttpsProxy);

    auto *configuration = server.httpsProxyConfiguration();
    setFeatureEnabled(configuration, @"MultiProcessBackForwardCacheEnabled", true);
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(configuration);

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/a"]]];
    [navigationDelegate waitForDidFinishNavigation];
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/b"]]];
    [navigationDelegate waitForDidFinishNavigation];
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/c"]]];
    [navigationDelegate waitForDidFinishNavigation];

    EXPECT_EQ([webView backForwardList].backList.count, (NSUInteger)2);
    EXPECT_EQ([webView backForwardList].forwardList.count, (NSUInteger)0);
    EXPECT_EQ([webView mainFrame].childFrames.count, 2u);

    [webView evaluateJavaScript:@"history.go(-2)" completionHandler:nil];
    [navigationDelegate waitForDidFinishNavigation];

    EXPECT_WK_STREQ(@"https://example.com/a", [[webView URL] absoluteString]);

    // A subframe's history.forward() resolves to the main frame item, so the UIProcess delivers the
    // GoToBackForwardItem to the main frame's process, not to this subframe's.
    auto childFrames = [webView mainFrame].childFrames;
    EXPECT_EQ(childFrames.count, 2u);
    [webView evaluateJavaScript:@"history.forward()" inFrame:childFrames[1].info completionHandler:nil];
    [navigationDelegate waitForDidFinishNavigation];

    EXPECT_WK_STREQ(@"https://example.com/b", [[webView URL] absoluteString]);
    EXPECT_EQ([webView backForwardList].backList.count, (NSUInteger)1);
    EXPECT_EQ([webView backForwardList].forwardList.count, (NSUInteger)1);
}

TEST(SiteIsolation, CrossProcessHistoryTraversalSameFrameBackTwice)
{
    constexpr auto pageWithIframes = "<iframe src='https://webkit.org/x'></iframe><iframe src='https://apple.com/x'></iframe>"_s;
    constexpr auto iframeBody = "x"_s;

    HTTPServer server({
        { "/a"_s, { pageWithIframes } },
        { "/b"_s, { pageWithIframes } },
        { "/c"_s, { pageWithIframes } },
        { "/x"_s, { iframeBody } },
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server);

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/a"]]];
    [navigationDelegate waitForDidFinishNavigation];
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/b"]]];
    [navigationDelegate waitForDidFinishNavigation];
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/c"]]];
    [navigationDelegate waitForDidFinishNavigation];

    auto childFrames = [webView mainFrame].childFrames;
    EXPECT_EQ(childFrames.count, 2u);

    [webView evaluateJavaScript:@"history.back()" inFrame:childFrames[0].info completionHandler:nil];
    [webView evaluateJavaScript:@"history.back()" inFrame:childFrames[0].info completionHandler:nil];

    EXPECT_TRUE(waitForHistoryTraversalToFinish(webView.get(), @"https://example.com/a"));

    EXPECT_WK_STREQ(@"https://example.com/a", [[webView URL] absoluteString]);
    EXPECT_EQ([webView backForwardList].backList.count, (NSUInteger)0);
    EXPECT_EQ([webView backForwardList].forwardList.count, (NSUInteger)2);
}

TEST(SiteIsolation, SameDocumentHistoryTraversalsInSeparateTasksAreNotCoalesced)
{
    HTTPServer server({
        { "/page"_s, { "<script>"
            "let states = [];"
            "let timer;"
            "onpopstate = (event) => {"
            "    states.push(event.state);"
            "    if (states.length == 1) {"
            "        timer = setTimeout(() => alert(JSON.stringify(states)), 1000);"
            "        return;"
            "    }"
            "    clearTimeout(timer);"
            "    alert(JSON.stringify(states));"
            "};"
            "</script><iframe src='https://webkit.org/child'></iframe>"_s } },
        { "/child"_s, { "child"_s } },
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server);
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/page"]]];
    [navigationDelegate waitForDidFinishNavigationAndLoadInSubframe];

    [webView objectByEvaluatingJavaScript:@"history.pushState('a', '', '/a'); history.pushState('b', '', '/b')"];

    auto childFrames = [webView mainFrame].childFrames;
    EXPECT_EQ(childFrames.count, 1u);
    EXPECT_NE(childFrames[0].info._processIdentifier, [[webView mainFrame] info]._processIdentifier);

    __block bool didEvaluateJavaScript = false;
    [webView evaluateJavaScript:@"setTimeout(() => { history.back(); setTimeout(() => history.back(), 0) }, 0)" inFrame:childFrames[0].info completionHandler:^(id, NSError *) {
        sleep(0.5_s);
        didEvaluateJavaScript = true;
    }];
    Util::run(&didEvaluateJavaScript);
    EXPECT_WK_STREQ("[\"a\",null]", [webView _test_waitForAlert]);
}

TEST(SiteIsolation, HistoryTraversalSupersedesUncommittedCrossDocumentTraversal)
{
    unsigned requestsForB = 0;
    std::optional<Connection> heldConnectionForB;
    HTTPServer server(HTTPServer::UseCoroutines::Yes, [&](Connection connection) -> ConnectionTask {
        while (1) {
            auto request = co_await connection.awaitableReceiveHTTPRequest();
            if (HTTPServer::parsePath(request) == "/b"_s && ++requestsForB > 1) {
                heldConnectionForB = connection;
                continue;
            }
            co_await connection.awaitableSend(HTTPResponse({ { "Cache-Control"_s, "no-store"_s } }, "x"_s).serialize());
        }
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr configuration = server.httpsProxyConfiguration();
    [configuration setProcessPool:processPoolWithBackForwardCacheDisabled().get()];
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(configuration);
    for (NSString *url in @[ @"https://example.com/a", @"https://example.com/b", @"https://example.com/c" ]) {
        [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:url]]];
        [navigationDelegate waitForDidFinishNavigation];
    }

    unsigned didFinishCount = 0;
    navigationDelegate.get().didFinishNavigation = makeBlockPtr([&](WKWebView *, WKNavigation *) {
        ++didFinishCount;
    }).get();

    [webView evaluateJavaScript:@"history.back()" completionHandler:nil];
    EXPECT_TRUE(Util::waitFor([&] {
        return !!heldConnectionForB;
    }));

    [webView evaluateJavaScript:@"history.back()" completionHandler:nil];
    EXPECT_TRUE(Util::waitFor([&] {
        return !!didFinishCount;
    }));

    EXPECT_EQ(didFinishCount, 1u);
    EXPECT_WK_STREQ(@"https://example.com/a", [[webView URL] absoluteString]);
    EXPECT_EQ([webView backForwardList].backList.count, 0u);
    EXPECT_EQ([webView backForwardList].forwardList.count, 2u);
    navigationDelegate.get().didFinishNavigation = nil;
}

TEST(SiteIsolation, CrossProcessSameDocumentHistoryTraversalDoesNotStall)
{
    HTTPServer server({
        { "/page"_s, { "<iframe src='https://iframe.com/child'></iframe>"_s } },
        { "/child"_s, { "child"_s } },
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server);
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/page"]]];
    [navigationDelegate waitForDidFinishNavigationAndLoadInSubframe];

    [webView objectByEvaluatingJavaScript:@"location.hash = 'a'"];
    [webView objectByEvaluatingJavaScript:@"location.hash = 'b'"];
    EXPECT_WK_STREQ(@"https://example.com/page#b", [[webView URL] absoluteString]);

    auto childFrames = [webView mainFrame].childFrames;
    EXPECT_EQ(childFrames.count, 1u);
    EXPECT_NE(childFrames[0].info._processIdentifier, [[webView mainFrame] info]._processIdentifier);

    auto waitForURL = [&](NSString *expected) {
        int spins = 0;
        while (![[[webView URL] absoluteString] isEqualToString:expected] && spins++ < 100)
            TestWebKitAPI::Util::runFor(0.1_s);
    };

    // The first back (#b -> #a) is same-document; the second only runs if that settled the queue.
    [webView evaluateJavaScript:@"history.back()" inFrame:childFrames[0].info completionHandler:nil];
    waitForURL(@"https://example.com/page#a");
    EXPECT_WK_STREQ(@"https://example.com/page#a", [[webView URL] absoluteString]);

    [webView evaluateJavaScript:@"history.back()" inFrame:childFrames[0].info completionHandler:nil];
    waitForURL(@"https://example.com/page");
    EXPECT_WK_STREQ(@"https://example.com/page", [[webView URL] absoluteString]);
}

TEST(SiteIsolation, HistoryForwardThenPushStateInCrossSiteIframe)
{
    HTTPServer server({
        { "/main"_s, { "<iframe src='https://webkit.org/frame'></iframe>"_s } },
        { "/frame"_s, { "<script>alert('frame loaded')</script>"_s } },
    }, HTTPServer::Protocol::HttpsProxy);
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server);
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/main"]]];
    EXPECT_WK_STREQ([webView _test_waitForAlert], "frame loaded");

    [webView objectByEvaluatingJavaScript:@"history.pushState(null, '', '/a'); history.pushState(null, '', '/b')"];
    EXPECT_WK_STREQ([webView URL].path, "/b");
    [webView objectByEvaluatingJavaScript:@"history.back()"];
    EXPECT_TRUE(Util::waitFor([&] {
        return [[webView URL].path isEqualToString:@"/a"];
    }));

    RetainPtr<_WKFrameTreeNode> iframe = [webView mainFrame].childFrames[0];
    [webView objectByEvaluatingJavaScript:@"history.forward(); history.pushState(null, '', '?p');" inFrame:[iframe info]];

    EXPECT_WK_STREQ([webView objectByEvaluatingJavaScript:@"location.pathname"], "/a");
    EXPECT_WK_STREQ([webView URL].path, "/a");
}

TEST(SiteIsolation, HistoryBackTwiceInCrossSiteIframeFiresPopstateForEachStep)
{
    HTTPServer server({
        { "/page"_s, { "<script>"
            "let states = [];"
            "let timer;"
            "onpopstate = (event) => {"
            "    states.push(event.state);"
            "    if (states.length == 1) {"
            "        timer = setTimeout(() => alert(JSON.stringify(states)), 1000);"
            "        return;"
            "    }"
            "    clearTimeout(timer);"
            "    alert(JSON.stringify(states));"
            "};"
            "</script><iframe src='https://webkit.org/child'></iframe>"_s } },
        { "/child"_s, { "child"_s } },
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server);
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/page"]]];
    [navigationDelegate waitForDidFinishNavigationAndLoadInSubframe];

    [webView objectByEvaluatingJavaScript:@"history.pushState('a', '', '/a'); history.pushState('b', '', '/b')"];

    RetainPtr<_WKFrameTreeNode> iframe = [webView mainFrame].childFrames[0];
    [webView objectByEvaluatingJavaScript:@"history.back(); history.back();" inFrame:[iframe info]];
    EXPECT_WK_STREQ("[\"a\",null]", [webView _test_waitForAlert]);
}

TEST(SiteIsolation, HistoryBackThenForwardInCrossSiteIframeFiresPopstateForEachStep)
{
    HTTPServer server({
        { "/page"_s, { "<script>"
            "let states = [];"
            "let timer;"
            "onpopstate = (event) => {"
            "    states.push(event.state);"
            "    if (states.length == 1) {"
            "        timer = setTimeout(() => alert(JSON.stringify(states)), 1000);"
            "        return;"
            "    }"
            "    clearTimeout(timer);"
            "    alert(JSON.stringify(states));"
            "};"
            "</script><iframe src='https://webkit.org/child'></iframe>"_s } },
        { "/child"_s, { "child"_s } },
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server);
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/page"]]];
    [navigationDelegate waitForDidFinishNavigationAndLoadInSubframe];

    [webView objectByEvaluatingJavaScript:@"history.pushState('a', '', '/a'); history.pushState('b', '', '/b')"];

    // The two traversals cancel out, but each one should still run and fire popstate.
    RetainPtr<_WKFrameTreeNode> iframe = [webView mainFrame].childFrames[0];
    [webView objectByEvaluatingJavaScript:@"history.back(); history.forward();" inFrame:[iframe info]];
    [webView objectByEvaluatingJavaScript:@"setTimeout(() => { if (!states.length) alert('[]'); }, 2000)"];
    EXPECT_WK_STREQ("[\"a\",\"b\"]", [webView _test_waitForAlert]);
    EXPECT_WK_STREQ([webView URL].path, "/b");
}

TEST(SiteIsolation, HistoryForwardThenBackAtNewestEntryInCrossSiteIframe)
{
    HTTPServer server({
        { "/main"_s, { "<iframe src='https://webkit.org/frame'></iframe>"_s } },
        { "/frame"_s, { "<script>alert('frame loaded')</script>"_s } },
    }, HTTPServer::Protocol::HttpsProxy);
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server);
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/main"]]];
    EXPECT_WK_STREQ([webView _test_waitForAlert], "frame loaded");

    [webView objectByEvaluatingJavaScript:@"history.pushState(null, '', '/a'); history.pushState(null, '', '/b')"];
    EXPECT_WK_STREQ([webView URL].path, "/b");

    RetainPtr<_WKFrameTreeNode> iframe = [webView mainFrame].childFrames[0];
    [webView objectByEvaluatingJavaScript:@"history.forward(); history.back();" inFrame:[iframe info]];
    EXPECT_TRUE(Util::waitFor([&] {
        return [[webView URL].path isEqualToString:@"/a"];
    }));
}

TEST(SiteIsolation, HistoryBackThenPushStateInSameSiteChildOfCrossSiteIframe)
{
    HTTPServer server({
        { "/main"_s, { "<iframe src='https://webkit.org/frame'></iframe>"_s } },
        { "/a"_s, { "a"_s } },
        { "/b"_s, { "b"_s } },
        { "/frame"_s, { "<iframe src='/child'></iframe>"_s } },
        { "/child"_s, { "<script>alert('child loaded')</script>"_s } },
    }, HTTPServer::Protocol::HttpsProxy);
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server);
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/main"]]];
    EXPECT_WK_STREQ([webView _test_waitForAlert], "child loaded");

    [webView objectByEvaluatingJavaScript:@"history.pushState(null, '', '/a'); history.pushState(null, '', '/b')"];
    EXPECT_WK_STREQ([webView URL].path, "/b");

    // The child's new entry goes after /b, so the back traversal has to step over it to reach /a.
    RetainPtr<_WKFrameTreeNode> iframe = [webView mainFrame].childFrames[0];
    [webView objectByEvaluatingJavaScript:@"history.back(); frames[0].history.pushState(null, '', '?p');" inFrame:[iframe info]];
    EXPECT_TRUE(Util::waitFor([&] {
        return [[webView URL].path isEqualToString:@"/a"];
    }));
}

TEST(SiteIsolation, HistoryBackFromChildOfCrossSiteIframeThenRemoveChild)
{
    HTTPServer server({
        { "/main"_s, { "<iframe src='https://webkit.org/frame'></iframe>"_s } },
        { "/frame"_s, { "<iframe src='/child'></iframe>"_s } },
        { "/child"_s, { "<script>alert('child loaded')</script>"_s } },
    }, HTTPServer::Protocol::HttpsProxy);
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server);
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/main"]]];
    EXPECT_WK_STREQ([webView _test_waitForAlert], "child loaded");

    [webView objectByEvaluatingJavaScript:@"history.pushState(null, '', '/a'); history.pushState(null, '', '/b')"];
    EXPECT_WK_STREQ([webView URL].path, "/b");

    RetainPtr<_WKFrameTreeNode> iframe = [webView mainFrame].childFrames[0];
    [webView objectByEvaluatingJavaScript:@"frames[0].history.back(); document.querySelector('iframe').remove();" inFrame:[iframe info]];
    EXPECT_TRUE(Util::waitFor([&] {
        return [[webView URL].path isEqualToString:@"/a"];
    }));
}

TEST(SiteIsolation, RestoredPageIsRenderedAfterCrossSiteBFCacheRoundTrip)
{
    HTTPServer server({
        { "/a"_s, { "a"_s } },
        { "/b"_s, { "b"_s } },
    }, HTTPServer::Protocol::HttpsProxy);
    auto *configuration = server.httpsProxyConfiguration();
    setFeatureEnabled(configuration, @"MultiProcessBackForwardCacheEnabled", true);
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(configuration, CGRectMake(0, 0, 800, 600));

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://a.com/a"]]];
    [navigationDelegate waitForDidFinishNavigation];

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://b.com/b"]]];
    [navigationDelegate waitForDidFinishNavigation];

    [webView goBack];
    [navigationDelegate waitForDidFinishNavigation];
    checkFrameTreesInProcesses(webView.get(), { { "https://a.com"_s } });

    [webView waitForNextPresentationUpdate];

    [webView goForward];
    [navigationDelegate waitForDidFinishNavigation];
    checkFrameTreesInProcesses(webView.get(), { { "https://b.com"_s } });

    [webView waitForNextPresentationUpdate];
}

TEST(SiteIsolation, RestoredPageWithIframeIsRenderedAfterCrossSiteBFCacheRoundTrip)
{
    HTTPServer server({
        { "/a"_s, { "<iframe src='https://frame.com/frame'></iframe>"_s } },
        { "/frame"_s, { "frame"_s } },
        { "/b"_s, { "b"_s } },
    }, HTTPServer::Protocol::HttpsProxy);
    auto *configuration = server.httpsProxyConfiguration();
    setFeatureEnabled(configuration, @"MultiProcessBackForwardCacheEnabled", true);
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(configuration, CGRectMake(0, 0, 800, 600));

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://a.com/a"]]];
    [navigationDelegate waitForDidFinishNavigationAndLoadInSubframe];

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://b.com/b"]]];
    [navigationDelegate waitForDidFinishNavigation];

    [webView goBack];
    [navigationDelegate waitForDidFinishNavigation];

    Vector<ExpectedFrameTree> expectedAfterGoBack = {
        { "https://a.com"_s, { { RemoteFrame } } },
        { RemoteFrame, { { "https://frame.com"_s } } },
    };
    while (!frameTreesMatch(frameTrees(webView.get()).get(), Vector<ExpectedFrameTree> { expectedAfterGoBack }))
        TestWebKitAPI::Util::spinRunLoop();
    checkFrameTreesInProcesses(webView.get(), Vector<ExpectedFrameTree> { expectedAfterGoBack });
    [webView waitForNextPresentationUpdate];

    [webView goForward];
    [navigationDelegate waitForDidFinishNavigation];
    [webView waitForNextPresentationUpdate];
    checkFrameTreesInProcesses(webView.get(), { { "https://b.com"_s } });
}

TEST(SiteIsolation, MultiProcessBFCacheIframeRendersAfterBackNavigation)
{
    HTTPServer server({
        { "/main"_s, { "<iframe src='https://b.com/iframe'></iframe>"_s } },
        { "/iframe"_s, { "<body style='margin:0'><div style='width:137px;height:59px;background:magenta;transform:translateZ(0)'></div><a id='link' href='https://b.com/destination' target='_top'>click me</a></body>"_s } },
        { "/destination"_s, { "<body>destination page</body>"_s } },
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewWithSharedProcess(server, EnableProcessCache::Yes, nil, nil, nil, EnableBackForwardCache::Yes);

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://a.com/main"]]];
    [navigationDelegate waitForDidFinishNavigationAndLoadInSubframe];

    checkFrameTreesInProcesses(webView.get(), {
        { "https://a.com"_s, { { RemoteFrame } } },
        { RemoteFrame, { { "https://b.com"_s } } },
    });

    [webView evaluateJavaScript:@"document.getElementById('link').click()" inFrame:[webView firstChildFrame] completionHandler:nil];
    [navigationDelegate waitForDidFinishNavigation];
    EXPECT_WK_STREQ(@"https://b.com/destination", [webView URL].absoluteString);

    [webView goBack];
    [navigationDelegate waitForDidFinishNavigation];
    EXPECT_WK_STREQ(@"https://a.com/main", [webView URL].absoluteString);

    Vector<ExpectedFrameTree> expectedAfterGoBack = {
        { "https://a.com"_s, { { RemoteFrame } } },
        { RemoteFrame, { { "https://b.com"_s } } },
    };
    while (!frameTreesMatch(frameTrees(webView.get()).get(), Vector<ExpectedFrameTree> { expectedAfterGoBack }))
        TestWebKitAPI::Util::spinRunLoop();
    checkFrameTreesInProcesses(webView.get(), WTF::move(expectedAfterGoBack));

    __block bool done = false;
    __block BOOL frozen = YES;
    [webView _isLayerTreeFrozenForTesting:^(BOOL isFrozen) {
        frozen = isFrozen;
        done = true;
    }];
    TestWebKitAPI::Util::run(&done);
    EXPECT_FALSE(frozen);

    // The iframe composites a 137x59 layer, a size nothing in a.com's process can produce, so those
    // bounds appearing in the hosted CALayer tree detect b.com's contribution alone.
    [webView waitForNextPresentationUpdate];
    RetainPtr layerTree = [webView _caLayerTreeAsText];
    EXPECT_TRUE([layerTree containsString:@"width: 137 height: 59"]) << [layerTree UTF8String];

    startCountingAnimationFrames(webView.get(), [webView firstChildFrame]);
    expectAnimationFrameCountToIncrease(webView.get(), [webView firstChildFrame]);
}

TEST(SiteIsolation, MultiProcessBFCacheSubframeFailureDuringMainFrameSuspendDoesNotCrash)
{
    RetainPtr handler = adoptNS([TestURLSchemeHandler new]);
    [handler setStartURLSchemeTaskHandler:^(WKWebView *, id<WKURLSchemeTask> task) {
        NSString *path = task.request.URL.path;
        if ([path isEqualToString:@"/main1"]) {
            respond(task,
                "<script>"
                "window.addEventListener('pagehide', (e) => {"
                "  window.webkit.messageHandlers.testHandler.postMessage(e.persisted ? 'persisted' : 'not-persisted');"
                "  const end = performance.now() + 500;"
                "  while (performance.now() < end) { }"
                "});"
                "</script>"
                "<body>main1<iframe src='test://frame1.com/frame'></iframe><iframe src='test://frame2.com/frame'></iframe></body>");
        } else
            respond(task, "<body>page</body>");
    }];

    RetainPtr processPoolConfiguration = adoptNS([[_WKProcessPoolConfiguration alloc] init]);
    processPoolConfiguration.get().usesWebProcessCache = NO;
    RetainPtr processPool = adoptNS([[WKProcessPool alloc] _initWithConfiguration:processPoolConfiguration.get()]);

    RetainPtr configuration = adoptNS([[WKWebViewConfiguration alloc] init]);
    [configuration setProcessPool:processPool.get()];
    [configuration setURLSchemeHandler:handler.get() forURLScheme:@"test"];
    setFeatureEnabled(configuration.get(), @"MultiProcessBackForwardCacheEnabled", true);
    setFeatureEnabled(configuration.get(), @"SiteIsolationSharedProcessEnabled", false);
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(configuration.get(), CGRectMake(0, 0, 800, 600));

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"test://a.com/main1"]]];
    [navigationDelegate waitForDidFinishNavigation];
    EXPECT_TRUE(TestWebKitAPI::Util::waitFor([&] {
        return [frameTrees(webView.get()) count] == 3;
    }));
    pid_t mainFramePID = [webView _webProcessIdentifier];
    pid_t subframePID = [webView firstChildFrame]._processIdentifier;
    ASSERT_NE(subframePID, 0);
    ASSERT_NE(subframePID, mainFramePID);

    // Navigate cross-site so main1 enters SuspendWithFrameItem and signals pagehide before
    // stalling its reply; immediately terminate the subframe process while the main frame's
    // SuspendWithFrameItem reply is still in flight, destroying SuspendedPageProxy mid-suspension.
    __block bool receivedPersistedPageHide = false;
    [webView performAfterReceivingMessage:@"persisted" action:^{
        receivedPersistedPageHide = true;
        kill(subframePID, SIGKILL);
    }];
    __block bool didFinishNavigation = false;
    [navigationDelegate setDidFinishNavigation:^(WKWebView *, WKNavigation *) {
        didFinishNavigation = true;
    }];
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"test://b.com/main2"]]];
    TestWebKitAPI::Util::run(&receivedPersistedPageHide);
    TestWebKitAPI::Util::run(&didFinishNavigation);
    EXPECT_WK_STREQ(@"test://b.com/main2", [webView URL].absoluteString);

    EXPECT_TRUE(TestWebKitAPI::Util::waitFor([&] {
        return [processPool _webProcessCountIgnoringPrewarmedAndCached] == 1;
    }));
}

static RetainPtr<NSArray<NSString *>> loadAndWaitForAlerts(TestWKWebView *webView, NSString *urlString, NSUInteger count)
{
    RetainPtr alerts = adoptNS([NSMutableArray<NSString *> new]);
    RetainPtr uiDelegate = adoptNS([TestUIDelegate new]);
    [uiDelegate setRunJavaScriptAlertPanelWithMessage:^(WKWebView *, NSString *message, WKFrameInfo *, void (^completionHandler)(void)) {
        [alerts addObject:message];
        completionHandler();
    }];
    webView.UIDelegate = uiDelegate.get();

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:urlString]]];
    while ([alerts count] < count)
        Util::spinRunLoop();

    webView.UIDelegate = nil;
    return alerts;
}

TEST(SiteIsolation, SameDocumentNavigationKeepsFrameAfterCrossSiteSiblingWithNestedSameSiteFrame)
{
    HTTPServer server({
        { "/main"_s, { "<iframe src='https://b.com/r'></iframe><iframe src='https://a.com/l2a'></iframe>"_s } },
        { "/r"_s, { "<iframe src='https://a.com/l1'></iframe>"_s } },
        { "/l1"_s, { "<body><script>alert('l1')</script></body>"_s } },
        { "/l2a"_s, { "<body><script>alert('l2a')</script></body>"_s } },
        { "/l2b"_s, { "<body><script>alert('l2b')</script></body>"_s } },
    }, HTTPServer::Protocol::HttpsProxy);
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server);

    RetainPtr alerts = loadAndWaitForAlerts(webView.get(), @"https://a.com/main", 2);
    EXPECT_TRUE([alerts containsObject:@"l1"]);
    EXPECT_TRUE([alerts containsObject:@"l2a"]);

    [webView objectByEvaluatingJavaScript:@"history.pushState(null, '', '#x')"];

    [webView evaluateJavaScript:@"location.href = 'https://a.com/l2b'" inFrame:[webView secondChildFrame] completionHandler:nil];
    EXPECT_WK_STREQ([webView _test_waitForAlert], "l2b");

    [webView goBack];

    RetainPtr<NSString> path;
    Util::waitFor([&] {
        path = dynamic_objc_cast<NSString>([webView objectByEvaluatingJavaScript:@"location.pathname" inFrame:[webView secondChildFrame]]);
        return [path isEqualToString:@"/l2a"];
    });
    EXPECT_WK_STREQ(path.get(), "/l2a");
}

TEST(SiteIsolation, SameDocumentNavigationKeepsCrossSiteIframe)
{
    HTTPServer server({
        { "/main"_s, { "<iframe src='https://b.com/r1'></iframe>"_s } },
        { "/r1"_s, { "<body><script>alert('r1')</script></body>"_s } },
        { "/r2"_s, { "<body><script>alert('r2')</script></body>"_s } },
    }, HTTPServer::Protocol::HttpsProxy);
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server);

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://a.com/main"]]];
    EXPECT_WK_STREQ([webView _test_waitForAlert], "r1");

    [webView objectByEvaluatingJavaScript:@"history.pushState(null, '', '#x')"];

    [webView evaluateJavaScript:@"location.href = 'https://b.com/r2'" inFrame:[webView firstChildFrame] completionHandler:nil];
    EXPECT_WK_STREQ([webView _test_waitForAlert], "r2");

    [webView goBack];

    RetainPtr<NSString> path;
    Util::waitFor([&] {
        path = dynamic_objc_cast<NSString>([webView objectByEvaluatingJavaScript:@"location.pathname" inFrame:[webView firstChildFrame]]);
        return [path isEqualToString:@"/r1"];
    });
    EXPECT_WK_STREQ(path.get(), "/r1");
}

TEST(SiteIsolation, SameDocumentNavigationInSubframeKeepsCrossSiteChildFrame)
{
    HTTPServer server({
        { "/main"_s, { "<iframe src='https://b.com/r'></iframe>"_s } },
        { "/r"_s, { "<iframe src='https://c.com/c1'></iframe>"_s } },
        { "/c1"_s, { "<body><script>alert('c1')</script></body>"_s } },
        { "/c2"_s, { "<body><script>alert('c2')</script></body>"_s } },
    }, HTTPServer::Protocol::HttpsProxy);
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server);

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://a.com/main"]]];
    EXPECT_WK_STREQ([webView _test_waitForAlert], "c1");

    [webView objectByEvaluatingJavaScript:@"history.pushState(null, '', '#sub')" inFrame:[webView firstChildFrame]];

    auto grandChildFrame = [&] {
        return [webView mainFrame].childFrames.firstObject.childFrames.firstObject.info;
    };
    [webView evaluateJavaScript:@"location.href = 'https://c.com/c2'" inFrame:grandChildFrame() completionHandler:nil];
    EXPECT_WK_STREQ([webView _test_waitForAlert], "c2");

    [webView goBack];

    RetainPtr<NSString> path;
    Util::waitFor([&] {
        path = dynamic_objc_cast<NSString>([webView objectByEvaluatingJavaScript:@"location.pathname" inFrame:grandChildFrame()]);
        return [path isEqualToString:@"/c1"];
    });
    EXPECT_WK_STREQ(path.get(), "/c1");
}

TEST(SiteIsolation, SameDocumentNavigationUpdatesChildHistoryItemAfterCrossSiteSibling)
{
    HTTPServer server({
        { "/main"_s, { "<iframe src='https://b.com/r'></iframe><iframe src='https://a.com/l2a'></iframe>"_s } },
        { "/r"_s, { "<iframe src='https://a.com/l1'></iframe>"_s } },
        { "/l1"_s, { "<body><script>alert('l1')</script></body>"_s } },
        { "/l2a"_s, { "<body><script>alert('l2a')</script></body>"_s } },
        { "/l2a-replaced"_s, { "<body><script>alert('l2a-replaced')</script></body>"_s } },
        { "/l2b"_s, { "<body><script>alert('l2b')</script></body>"_s } },
    }, HTTPServer::Protocol::HttpsProxy);
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server);

    RetainPtr alerts = loadAndWaitForAlerts(webView.get(), @"https://a.com/main", 2);
    EXPECT_TRUE([alerts containsObject:@"l1"]);
    EXPECT_TRUE([alerts containsObject:@"l2a"]);

    [webView objectByEvaluatingJavaScript:@"history.pushState(null, '', '#x')"];
    [webView objectByEvaluatingJavaScript:@"history.replaceState(null, '', '/l2a-replaced')" inFrame:[webView secondChildFrame]];

    [webView evaluateJavaScript:@"location.href = 'https://a.com/l2b'" inFrame:[webView secondChildFrame] completionHandler:nil];
    EXPECT_WK_STREQ([webView _test_waitForAlert], "l2b");

    [webView goBack];

    RetainPtr<NSString> path;
    Util::waitFor([&] {
        path = dynamic_objc_cast<NSString>([webView objectByEvaluatingJavaScript:@"location.pathname" inFrame:[webView secondChildFrame]]);
        return [path isEqualToString:@"/l2a-replaced"];
    });
    EXPECT_WK_STREQ(path.get(), "/l2a-replaced");
}

static void testSameDocumentNavigationKeepsNestedIframeInAboutBlankIframe(bool siteIsolationEnabled)
{
    HTTPServer server({
        { "/main"_s, { "<body>main</body>"_s } },
        { "/child1"_s, { "<body><script>alert('child1')</script></body>"_s } },
        { "/child2"_s, { "<body><script>alert('child2')</script></body>"_s } },
    }, HTTPServer::Protocol::HttpsProxy);
    auto [webView, navigationDelegate] = siteIsolationEnabled ? siteIsolatedViewAndDelegate(server) : viewAndDelegate(server);

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://a.com/main"]]];
    [navigationDelegate waitForDidFinishNavigation];

    [webView evaluateJavaScript:@"let outer = document.createElement('iframe');"
        "document.body.appendChild(outer);"
        "outer.contentDocument.write('<iframe src=\"https://a.com/child1\"></iframe>');"
        "outer.contentDocument.close();" completionHandler:nil];
    EXPECT_WK_STREQ([webView _test_waitForAlert], "child1");

    [webView objectByEvaluatingJavaScript:@"history.pushState(null, '', '#x')"];

    auto grandChildFrame = [&] {
        return [webView mainFrame].childFrames.firstObject.childFrames.firstObject.info;
    };
    [webView evaluateJavaScript:@"location.href = 'https://a.com/child2'" inFrame:grandChildFrame() completionHandler:nil];
    EXPECT_WK_STREQ([webView _test_waitForAlert], "child2");

    [webView goBack];

    RetainPtr<NSString> path;
    Util::waitFor([&] {
        path = dynamic_objc_cast<NSString>([webView objectByEvaluatingJavaScript:@"location.pathname" inFrame:grandChildFrame()]);
        return [path isEqualToString:@"/child1"];
    });
    EXPECT_WK_STREQ(path.get(), "/child1");
}

TEST(SiteIsolation, SameDocumentNavigationKeepsNestedIframeInAboutBlankIframeWithoutSiteIsolation)
{
    testSameDocumentNavigationKeepsNestedIframeInAboutBlankIframe(false);
}

TEST(SiteIsolation, SameDocumentNavigationKeepsNestedIframeInAboutBlankIframe)
{
    testSameDocumentNavigationKeepsNestedIframeInAboutBlankIframe(true);
}

TEST(SiteIsolation, GoBackAfterPersistedSessionRestoreDoesNotNavigateIframeThatDidNotLoadRestoredItem)
{
    unsigned mainRequestCount = 0;
    HTTPServer server(HTTPServer::UseCoroutines::Yes, [&](Connection connection) -> ConnectionTask {
        while (1) {
            auto request = co_await connection.awaitableReceiveHTTPRequest();
            if (HTTPServer::parsePath(request) == "/main"_s) {
                auto mainHTML = mainRequestCount++ ? "<body><script>"
                    "let iframe = document.createElement('iframe');"
                    "iframe.src = 'https://apple.com/a';"
                    "document.body.appendChild(iframe);"
                    "iframe.src = 'https://apple.com/b';"
                    "</script></body>"_s : "<iframe src='https://webkit.org/a'></iframe>"_s;
                co_await connection.awaitableSend(HTTPResponse(mainHTML).serialize());
                continue;
            }
            co_await connection.awaitableSend(HTTPResponse("<script>alert(location.href)</script>"_s).serialize());
        }
    }, HTTPServer::Protocol::HttpsProxy);
    RetainPtr configuration = server.httpsProxyConfiguration();
    [configuration setProcessPool:processPoolWithBackForwardCacheDisabled().get()];
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(configuration);

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/main"]]];
    EXPECT_WK_STREQ("https://webkit.org/a", [webView _test_waitForAlert]);
    [webView evaluateJavaScript:@"location.href = 'https://webkit.org/b'" inFrame:[webView firstChildFrame] completionHandler:nil];
    EXPECT_WK_STREQ("https://webkit.org/b", [webView _test_waitForAlert]);

    RetainPtr persistedSessionState = adoptNS([[_WKSessionState alloc] initWithData:[[webView _sessionState] data]]);
    auto [newWebView, newNavigationDelegate] = siteIsolatedViewAndDelegate(configuration);
    [newWebView _restoreSessionState:persistedSessionState.get() andNavigate:YES];
    EXPECT_WK_STREQ("https://apple.com/b", [newWebView _test_waitForAlert]);

    [newWebView goBack];
    Util::runFor(0.5_s);
    EXPECT_WK_STREQ("https://apple.com/b", [newWebView objectByEvaluatingJavaScript:@"location.href" inFrame:[newWebView firstChildFrame]]);
}

TEST(SiteIsolation, GoBackInEachOfTwoCrossSiteIframesAfterPersistedSessionRestore)
{
    HTTPServer server({
        // The second iframe is added once the first has loaded, so that their alerts don't race.
        { "/main"_s, { "<iframe src='https://webkit.org/s1' onload=\"if (!window.added) { window.added = true; let iframe = document.createElement('iframe'); iframe.src = 'https://apple.com/t1'; document.body.appendChild(iframe); }\"></iframe>"_s } },
        { "/s1"_s, { "<script>alert(location.href)</script>"_s } },
        { "/s2"_s, { "<script>alert(location.href)</script>"_s } },
        { "/t1"_s, { "<script>alert(location.href)</script>"_s } },
        { "/t2"_s, { "<script>alert(location.href)</script>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server);
    // An iframe navigation before the main page finishes loading replaces the current item, so wait for the main page.
    __block bool finishedLoadingMainPage = false;
    navigationDelegate.get().didFinishNavigation = ^(WKWebView *, WKNavigation *) {
        finishedLoadingMainPage = true;
    };
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/main"]]];
    EXPECT_WK_STREQ("https://webkit.org/s1", [webView _test_waitForAlert]);
    EXPECT_WK_STREQ("https://apple.com/t1", [webView _test_waitForAlert]);
    Util::run(&finishedLoadingMainPage);
    navigationDelegate.get().didFinishNavigation = nil;

    [webView evaluateJavaScript:@"location.href = 'https://webkit.org/s2'" inFrame:[webView mainFrame].childFrames[0].info completionHandler:nil];
    EXPECT_WK_STREQ("https://webkit.org/s2", [webView _test_waitForAlert]);
    [webView evaluateJavaScript:@"location.href = 'https://apple.com/t2'" inFrame:[webView mainFrame].childFrames[1].info completionHandler:nil];
    EXPECT_WK_STREQ("https://apple.com/t2", [webView _test_waitForAlert]);

    RetainPtr persistedSessionState = adoptNS([[_WKSessionState alloc] initWithData:[[webView _sessionState] data]]);
    auto [newWebView, newNavigationDelegate] = siteIsolatedViewAndDelegate(server);
    [newWebView _restoreSessionState:persistedSessionState.get() andNavigate:YES];
    EXPECT_WK_STREQ("https://webkit.org/s2", [newWebView _test_waitForAlert]);
    EXPECT_WK_STREQ("https://apple.com/t2", [newWebView _test_waitForAlert]);

    [newWebView goBack];
    EXPECT_WK_STREQ("https://apple.com/t1", [newWebView _test_waitForAlert]);
    EXPECT_WK_STREQ("https://apple.com/t1", [newWebView objectByEvaluatingJavaScript:@"location.href" inFrame:[newWebView mainFrame].childFrames[1].info]);
    [newWebView goBack];
    EXPECT_WK_STREQ("https://webkit.org/s1", [newWebView _test_waitForAlert]);
    EXPECT_WK_STREQ("https://webkit.org/s1", [newWebView objectByEvaluatingJavaScript:@"location.href" inFrame:[newWebView mainFrame].childFrames[0].info]);
    [newWebView goForward];
    EXPECT_WK_STREQ("https://webkit.org/s2", [newWebView _test_waitForAlert]);
    [newWebView goForward];
    EXPECT_WK_STREQ("https://apple.com/t2", [newWebView _test_waitForAlert]);
}

#if ENABLE(IPC_TESTING_API)

// Records "secret" or "item" for each GoToBackForwardItem message that the process receives.
static NSString *recordGoToBackForwardItemMessagesScript(NSString *secret)
{
    return [NSString stringWithFormat:@"window.receivedItems = [];"
        "IPC.addIncomingMessageListener('UI', message => {"
        "    if (message.name != IPC.messages.WebPage_GoToBackForwardItem.name)"
        "        return;"
        "    const bytes = new Uint8Array(message.buffer);"
        "    const texts = [new TextDecoder('latin1').decode(bytes), new TextDecoder('utf-16le').decode(bytes), new TextDecoder('utf-16le').decode(bytes.subarray(1))];"
        "    window.receivedItems.push(texts.some(text => text.includes('%@')) ? 'secret' : 'item');"
        "});", secret];
}

static RetainPtr<WKWebViewConfiguration> configurationForRecordingGoToBackForwardItemMessages(HTTPServer& server)
{
    RetainPtr configuration = server.httpsProxyConfiguration();
    setFeatureEnabled(configuration.get(), @"IPCTestingAPIEnabled", true);
    // Without this, the webkit.org and example.org iframes would share one process.
    setFeatureEnabled(configuration.get(), @"SiteIsolationSharedProcessEnabled", false);
    return configuration;
}

TEST(SiteIsolation, GoBackInCrossSiteIframeDoesNotSendFrameStateToProcessOfOtherSite)
{
    HTTPServer server({
        { "/main"_s, { "<iframe src='https://webkit.org/secret'></iframe>"_s } },
        { "/secret"_s, { "<script>history.replaceState('webkit-secret', ''); alert(location.href)</script>"_s } },
        { "/other"_s, { "<script>alert(location.href)</script>"_s } },
        { "/listener"_s, { "<script>alert(location.href)</script>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(configurationForRecordingGoToBackForwardItemMessages(server));

    // An iframe navigation before the main page finishes loading replaces the current item, so wait for the main page.
    __block bool finishedLoadingMainPage = false;
    navigationDelegate.get().didFinishNavigation = ^(WKWebView *, WKNavigation *) {
        finishedLoadingMainPage = true;
    };
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/main"]]];
    EXPECT_WK_STREQ("https://webkit.org/secret", [webView _test_waitForAlert]);
    Util::run(&finishedLoadingMainPage);
    navigationDelegate.get().didFinishNavigation = nil;

    // The listener iframe shares the process of example.org with the first iframe once that has navigated there.
    [webView evaluateJavaScript:@"{ let iframe = document.createElement('iframe'); iframe.src = 'https://example.org/listener'; document.body.appendChild(iframe); }" completionHandler:nil];
    EXPECT_WK_STREQ("https://example.org/listener", [webView _test_waitForAlert]);
    RetainPtr<WKFrameInfo> listenerFrame = [webView mainFrame].childFrames[1].info;
    [webView objectByEvaluatingJavaScript:recordGoToBackForwardItemMessagesScript(@"webkit-secret") inFrame:listenerFrame.get()];

    [webView evaluateJavaScript:@"location.href = 'https://example.org/other'" inFrame:[webView firstChildFrame] completionHandler:nil];
    EXPECT_WK_STREQ("https://example.org/other", [webView _test_waitForAlert]);

    [webView goBack];
    EXPECT_WK_STREQ("https://webkit.org/secret", [webView _test_waitForAlert]);
    EXPECT_WK_STREQ("item", [webView objectByEvaluatingJavaScript:@"window.receivedItems.join()" inFrame:listenerFrame.get()]);
}

TEST(SiteIsolation, GoBackInCrossSiteIframeAfterPersistedSessionRestoreDoesNotSendFrameStateToProcessOfOtherSite)
{
    HTTPServer server({
        { "/main"_s, { "<iframe src='https://webkit.org/secret'></iframe>"_s } },
        { "/secret"_s, { "<script>history.replaceState('webkit-secret', ''); alert(location.href)</script>"_s } },
        { "/other"_s, { "<script>alert(location.href)</script>"_s } },
        { "/listener"_s, { "<script>alert(location.href)</script>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);
    RetainPtr configuration = configurationForRecordingGoToBackForwardItemMessages(server);
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(configuration);
    __block bool finishedLoadingMainPage = false;
    navigationDelegate.get().didFinishNavigation = ^(WKWebView *, WKNavigation *) {
        finishedLoadingMainPage = true;
    };
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/main"]]];
    EXPECT_WK_STREQ("https://webkit.org/secret", [webView _test_waitForAlert]);
    Util::run(&finishedLoadingMainPage);
    navigationDelegate.get().didFinishNavigation = nil;
    [webView evaluateJavaScript:@"location.href = 'https://example.org/other'" inFrame:[webView firstChildFrame] completionHandler:nil];
    EXPECT_WK_STREQ("https://example.org/other", [webView _test_waitForAlert]);

    RetainPtr persistedSessionState = adoptNS([[_WKSessionState alloc] initWithData:[[webView _sessionState] data]]);
    auto [newWebView, newNavigationDelegate] = siteIsolatedViewAndDelegate(configuration);
    [newWebView _restoreSessionState:persistedSessionState.get() andNavigate:YES];
    EXPECT_WK_STREQ("https://example.org/other", [newWebView _test_waitForAlert]);

    [newWebView evaluateJavaScript:@"{ let iframe = document.createElement('iframe'); iframe.src = 'https://example.org/listener'; document.body.appendChild(iframe); }" completionHandler:nil];
    EXPECT_WK_STREQ("https://example.org/listener", [newWebView _test_waitForAlert]);
    RetainPtr<WKFrameInfo> listenerFrame = [newWebView mainFrame].childFrames[1].info;
    [newWebView objectByEvaluatingJavaScript:recordGoToBackForwardItemMessagesScript(@"webkit-secret") inFrame:listenerFrame.get()];

    [newWebView goBack];
    EXPECT_WK_STREQ("https://webkit.org/secret", [newWebView _test_waitForAlert]);
    EXPECT_WK_STREQ("item", [newWebView objectByEvaluatingJavaScript:@"window.receivedItems.join()" inFrame:listenerFrame.get()]);
}

// Returns "secret" if the reply to the back/forward item request that the frame's process sends contains the given secret.
static NSString *requestBackForwardItemScript(NSString *messageName, NSString *messageArguments, NSString *secret)
{
    return [NSString stringWithFormat:@"(() => {"
        "    const frameID = { type: 'FrameID', value: [BigInt(IPC.frameID)] };"
        "    const reply = IPC.sendSyncMessage('UI', IPC.pageID, IPC.messages.%@.name, 1000, %@);"
        "    const bytes = new Uint8Array(reply.buffer);"
        "    const texts = [new TextDecoder('latin1').decode(bytes), new TextDecoder('utf-16le').decode(bytes), new TextDecoder('utf-16le').decode(bytes.subarray(1))];"
        "    return texts.some(text => text.includes('%@')) ? 'secret' : 'no secret';"
        "})()", messageName, messageArguments, secret];
}

// The iframe's earlier item stays the iframe's after the iframe has navigated to another site, whose process asks for it.
TEST(SiteIsolation, BackForwardItemRequestFromCrossSiteIframeDoesNotGetFrameStateOfOtherSite)
{
    HTTPServer server({
        { "/main"_s, { "<iframe src='https://webkit.org/secret'></iframe>"_s } },
        { "/secret"_s, { "<script>history.replaceState('webkit-secret', ''); alert(location.href)</script>"_s } },
        { "/other"_s, { "<script>history.replaceState('example-state', ''); alert(location.href)</script>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(configurationForRecordingGoToBackForwardItemMessages(server));

    // An iframe navigation before the main page finishes loading replaces the current item, so wait for the main page.
    __block bool finishedLoadingMainPage = false;
    navigationDelegate.get().didFinishNavigation = ^(WKWebView *, WKNavigation *) {
        finishedLoadingMainPage = true;
    };
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/main"]]];
    EXPECT_WK_STREQ("https://webkit.org/secret", [webView _test_waitForAlert]);
    Util::run(&finishedLoadingMainPage);
    navigationDelegate.get().didFinishNavigation = nil;
    [webView evaluateJavaScript:@"location.href = 'https://example.org/other'" inFrame:[webView firstChildFrame] completionHandler:nil];
    EXPECT_WK_STREQ("https://example.org/other", [webView _test_waitForAlert]);

    RetainPtr<WKFrameInfo> iframe = [webView firstChildFrame];
    NSString *itemAtIndex = @"WebBackForwardList_BackForwardItemAtIndexForWebContent";
    NSString *allItems = @"WebBackForwardList_BackForwardAllItems";
    EXPECT_WK_STREQ("no secret", [webView objectByEvaluatingJavaScript:requestBackForwardItemScript(itemAtIndex, @"[{ type: 'int32_t', value: -1 }, frameID]", @"webkit-secret") inFrame:iframe.get()]);
    EXPECT_WK_STREQ("no secret", [webView objectByEvaluatingJavaScript:requestBackForwardItemScript(allItems, @"[frameID]", @"webkit-secret") inFrame:iframe.get()]);
    EXPECT_WK_STREQ("secret", [webView objectByEvaluatingJavaScript:requestBackForwardItemScript(itemAtIndex, @"[{ type: 'int32_t', value: 0 }, frameID]", @"example-state") inFrame:iframe.get()]);
    EXPECT_WK_STREQ("secret", [webView objectByEvaluatingJavaScript:requestBackForwardItemScript(allItems, @"[frameID]", @"example-state") inFrame:iframe.get()]);
}

// The data: document that the webkit.org iframe navigated itself to was in the process of webkit.org.
TEST(SiteIsolation, BackForwardItemRequestFromCrossSiteIframeDoesNotGetFrameStateOfDataURLDocumentOfOtherSite)
{
    HTTPServer server({
        { "/main"_s, { "<iframe src='https://webkit.org/start'></iframe>"_s } },
        { "/start"_s, { "<script>alert(location.href)</script>"_s } },
        { "/other"_s, { "<script>alert(location.href)</script>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(configurationForRecordingGoToBackForwardItemMessages(server));

    // An iframe navigation before the main page finishes loading replaces the current item, so wait for the main page.
    __block bool finishedLoadingMainPage = false;
    navigationDelegate.get().didFinishNavigation = ^(WKWebView *, WKNavigation *) {
        finishedLoadingMainPage = true;
    };
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/main"]]];
    EXPECT_WK_STREQ("https://webkit.org/start", [webView _test_waitForAlert]);
    Util::run(&finishedLoadingMainPage);
    navigationDelegate.get().didFinishNavigation = nil;
    pid_t webKitProcess = [webView firstChildFrame]._processIdentifier;

    [webView evaluateJavaScript:@"location.href = \"data:text/html,<script>history.replaceState('webkit-secret', ''); alert('data')</script>\"" inFrame:[webView firstChildFrame] completionHandler:nil];
    EXPECT_WK_STREQ("data", [webView _test_waitForAlert]);
    EXPECT_EQ([webView firstChildFrame]._processIdentifier, webKitProcess);
    [webView evaluateJavaScript:@"location.href = 'https://example.org/other'" inFrame:[webView firstChildFrame] completionHandler:nil];
    EXPECT_WK_STREQ("https://example.org/other", [webView _test_waitForAlert]);

    RetainPtr<WKFrameInfo> iframe = [webView firstChildFrame];
    EXPECT_NE(iframe.get()._processIdentifier, webKitProcess);
    EXPECT_WK_STREQ("no secret", [webView objectByEvaluatingJavaScript:requestBackForwardItemScript(@"WebBackForwardList_BackForwardItemAtIndexForWebContent", @"[{ type: 'int32_t', value: -1 }, frameID]", @"webkit-secret") inFrame:iframe.get()]);
    EXPECT_WK_STREQ("no secret", [webView objectByEvaluatingJavaScript:requestBackForwardItemScript(@"WebBackForwardList_BackForwardAllItems", @"[frameID]", @"webkit-secret") inFrame:iframe.get()]);
}

#endif // ENABLE(IPC_TESTING_API)

} // namespace TestWebKitAPI
