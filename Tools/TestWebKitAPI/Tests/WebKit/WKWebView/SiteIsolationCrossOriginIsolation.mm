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

TEST(SiteIsolation, CrossOriginOpenerPolicy)
{
    HTTPServer server({
        { "/example"_s, { "<iframe src='https://webkit.org/webkit'></iframe>"_s } },
        { "/webkit"_s, { { { "Content-Type"_s, "text/html"_s }, { "Cross-Origin-Opener-Policy"_s, "same-origin"_s } }, "iframe content"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server);

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    [navigationDelegate waitForDidFinishNavigation];
    checkFrameTreesInProcesses(webView.get(), {
        { "https://example.com"_s, { { RemoteFrame } } },
        { RemoteFrame, { { "https://webkit.org"_s } } }
    });
    [webView waitForNextPresentationUpdate];
}

TEST(SiteIsolation, CrossOriginPopupWithCOOPValueSameOrigin)
{
    HTTPServer server({
        { "/example"_s, { "<script>w = window.open('https://webkit.org/webkit')</script>"_s } },
        { "/webkit"_s, { { { "Content-Type"_s, "text/html"_s }, { "cross-origin-opener-policy"_s, "same-origin"_s } }, "hi"_s } },
    }, HTTPServer::Protocol::HttpsProxy);

    auto [opener, opened] = openerAndOpenedViews(server);
    EXPECT_NE([opener.webView _webProcessIdentifier], [opened.webView _webProcessIdentifier]);

    [opened.webView evaluateJavaScript:@"alert(!!window.opener)" completionHandler:nil];
    EXPECT_WK_STREQ([opened.uiDelegate waitForAlert], "false");

    [opener.webView evaluateJavaScript:@"alert(w.closed)" completionHandler:nil];
    EXPECT_WK_STREQ([opener.uiDelegate waitForAlert], "true");
}

TEST(SiteIsolation, CrossOriginPopupWithOpenerCOOPValueSameOrigin)
{
    HTTPServer server({
        { "/example"_s, { { { "Content-Type"_s, "text/html"_s }, { "cross-origin-opener-Policy"_s, "same-origin"_s } }, "<script>w = window.open('https://webkit.org/webkit')</script>"_s } },
        { "/webkit"_s, { "hi"_s } },
    }, HTTPServer::Protocol::HttpsProxy);

    auto [opener, opened] = openerAndOpenedViews(server);
    EXPECT_NE([opener.webView _webProcessIdentifier], [opened.webView _webProcessIdentifier]);

    [opened.webView evaluateJavaScript:@"alert(!!window.opener)" completionHandler:nil];
    EXPECT_WK_STREQ([opened.uiDelegate waitForAlert], "false");

    [opener.webView evaluateJavaScript:@"alert(w.closed)" completionHandler:nil];
    EXPECT_WK_STREQ([opener.uiDelegate waitForAlert], "true");
}

static void testCrossOriginOpenerPolicyMainFrame(bool useSharedProcess)
{
    HTTPServer server({
        { "/example"_s, { { { "cross-origin-opener-policy"_s, "same-origin-allow-popups"_s } }, "<iframe src='https://webkit.org/webkit'></iframe>"_s } },
        { "/webkit"_s, { "iframe content"_s } },
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr<TestWKWebView> webView;
    RetainPtr<TestNavigationDelegate> navigationDelegate;

    if (useSharedProcess)
        std::tie(webView, navigationDelegate) = siteIsolatedViewWithSharedProcess(server);
    else
        std::tie(webView, navigationDelegate) = siteIsolatedViewAndDelegate(server);

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    [navigationDelegate waitForDidFinishNavigation];
    checkFrameTreesInProcesses(webView.get(), {
        { "https://example.com"_s, { { RemoteFrame } } },
        { RemoteFrame, { { "https://webkit.org"_s } } }
    });
    [webView waitForNextPresentationUpdate];
}

TEST(SiteIsolation, CrossOriginOpenerPolicyMainFrame)
{
    testCrossOriginOpenerPolicyMainFrame(false);
}

TEST(SiteIsolation, CrossOriginOpenerPolicyMainFrameWithSharedProcess)
{
    testCrossOriginOpenerPolicyMainFrame(true);
}

TEST(SiteIsolation, AlternateHTMLStringCannotAccessSameOriginFrameWithDocumentIsolationPolicy)
{
    HTTPServer server({
        { "/frame"_s, documentIsolationPolicyResponse("frame"_s) }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegateWithDocumentIsolationPolicy(server);
    [webView _loadAlternateHTMLString:@"<iframe src='https://example.com/frame' onload='let result; try { result = this.contentDocument ? this.contentDocument.body.textContent : \"null\"; } catch (e) { result = e.name; } alert(result)'></iframe>" baseURL:[NSURL URLWithString:@"https://example.com/"] forUnreachableURL:[NSURL URLWithString:@"https://example.com/"]];
    EXPECT_WK_STREQ([webView _test_waitForAlert], "null");
}

TEST(SiteIsolation, MainFrameWithDocumentIsolationPolicyGetsCrossOriginIsolatedProcess)
{
    HTTPServer server({
        { "/plain"_s, { "plain"_s } },
        { "/isolated"_s, documentIsolationPolicyResponse("isolated"_s) },
        { "/isolated-again"_s, documentIsolationPolicyResponse("isolated again"_s) },
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegateWithDocumentIsolationPolicy(server);

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/plain"]]];
    [navigationDelegate waitForDidFinishNavigation];
    pid_t plainProcess = [webView _webProcessIdentifier];

    // The response's policy is only known once it arrives, so the same-site navigation moves processes then.
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/isolated"]]];
    [navigationDelegate waitForDidFinishNavigation];
    pid_t isolatedProcess = [webView _webProcessIdentifier];
    EXPECT_NE(isolatedProcess, plainProcess);
    EXPECT_WK_STREQ([webView objectByEvaluatingJavaScript:@"document.body.textContent"], "isolated");

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/isolated-again"]]];
    [navigationDelegate waitForDidFinishNavigation];
    EXPECT_EQ([webView _webProcessIdentifier], isolatedProcess);
    EXPECT_WK_STREQ([webView objectByEvaluatingJavaScript:@"document.body.textContent"], "isolated again");

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/plain"]]];
    [navigationDelegate waitForDidFinishNavigation];
    EXPECT_NE([webView _webProcessIdentifier], isolatedProcess);
    EXPECT_WK_STREQ([webView objectByEvaluatingJavaScript:@"document.body.textContent"], "plain");
}

TEST(SiteIsolation, SubframeWithDocumentIsolationPolicyGetsCrossOriginIsolatedProcess)
{
    HTTPServer server({
        { "/main"_s, { "<iframe id='frame' src='https://example.com/isolated'></iframe>"_s } },
        { "/isolated"_s, documentIsolationPolicyResponse("<script>alert('isolated')</script>"_s) },
        { "/isolated-again"_s, documentIsolationPolicyResponse("<script>alert('isolated again')</script>"_s) },
        { "/plain"_s, { "<script>alert('plain')</script>"_s } },
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegateWithDocumentIsolationPolicy(server);

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/main"]]];
    [navigationDelegate waitForDidFinishNavigation];
    checkFrameTreesInProcesses(webView.get(), {
        { "https://example.com"_s,
            { { RemoteFrame } }
        }, { RemoteFrame,
            { { "https://example.com"_s } }
        },
    });
    pid_t isolatedProcess = [webView firstChildFrame]._processIdentifier;

    // Until its response arrives, a same-site navigation stays in the frame's process.
    [webView evaluateJavaScript:@"document.getElementById('frame').src = '/isolated-again'" completionHandler:nil];
    EXPECT_WK_STREQ([webView _test_waitForAlert], "isolated again");
    EXPECT_EQ([webView firstChildFrame]._processIdentifier, isolatedProcess);

    [webView evaluateJavaScript:@"document.getElementById('frame').src = '/plain'" completionHandler:nil];
    EXPECT_WK_STREQ([webView _test_waitForAlert], "plain");
    checkFrameTreesInProcesses(webView.get(), {
        { "https://example.com"_s,
            { { "https://example.com"_s } }
        },
    });
}

TEST(SiteIsolation, SubframeBackForwardAcrossDocumentIsolationPolicy)
{
    HTTPServer server({
        { "/main"_s, { "<iframe id='frame' src='https://example.com/plain'></iframe>"_s } },
        { "/plain"_s, { "<script>alert('plain')</script>"_s } },
        { "/isolated"_s, documentIsolationPolicyResponse("<script>alert('isolated')</script>"_s) },
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegateWithDocumentIsolationPolicy(server);

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/main"]]];
    [navigationDelegate waitForDidFinishNavigation];
    pid_t mainProcess = [webView _webProcessIdentifier];
    EXPECT_EQ([webView firstChildFrame]._processIdentifier, mainProcess);

    [webView evaluateJavaScript:@"document.getElementById('frame').contentWindow.location = '/isolated'" completionHandler:nil];
    EXPECT_WK_STREQ([webView _test_waitForAlert], "isolated");
    EXPECT_NE([webView firstChildFrame]._processIdentifier, mainProcess);

    [webView goBack];
    EXPECT_WK_STREQ([webView _test_waitForAlert], "plain");
    EXPECT_EQ([webView firstChildFrame]._processIdentifier, mainProcess);

    [webView goForward];
    EXPECT_WK_STREQ([webView _test_waitForAlert], "isolated");
    EXPECT_NE([webView firstChildFrame]._processIdentifier, mainProcess);
}

static void testFrameServerTrustAfterDocumentIsolationPolicyProcessSwap(ASCIILiteral frameURL)
{
    HTTPServer server({
        { "/main"_s, { makeString("<iframe src='"_s, frameURL, "'></iframe>"_s) } },
        { "/isolated"_s, documentIsolationPolicyResponse("<script>alert('isolated')</script>"_s) },
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegateWithDocumentIsolationPolicy(server);
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/main"]]];
    EXPECT_WK_STREQ([webView _test_waitForAlert], "isolated");
    EXPECT_NE([webView firstChildFrame]._processIdentifier, [webView _webProcessIdentifier]);
    EXPECT_TRUE([TestCertificates verifyCertificateAndPublicKeyOfTrust:[webView firstChildFrame]._serverTrust]);
}

TEST(SiteIsolation, SameOriginFrameServerTrustAfterDocumentIsolationPolicyProcessSwap)
{
    testFrameServerTrustAfterDocumentIsolationPolicyProcessSwap("https://example.com/isolated"_s);
}

TEST(SiteIsolation, CrossSiteFrameServerTrustAfterDocumentIsolationPolicyProcessSwap)
{
    testFrameServerTrustAfterDocumentIsolationPolicyProcessSwap("https://webkit.org/isolated"_s);
}

TEST(SiteIsolation, ServerTrustAfterDocumentIsolationPolicyProcessSwap)
{
    HTTPServer server({
        { "/plain"_s, { "plain"_s } },
        { "/isolated"_s, documentIsolationPolicyResponse("isolated"_s) },
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegateWithDocumentIsolationPolicy(server);
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/plain"]]];
    [navigationDelegate waitForDidFinishNavigation];
    pid_t plainProcess = [webView _webProcessIdentifier];

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/isolated"]]];
    [navigationDelegate waitForDidFinishNavigation];
    EXPECT_NE([webView _webProcessIdentifier], plainProcess);
    EXPECT_TRUE([TestCertificates verifyCertificateAndPublicKeyOfTrust:[webView serverTrust]]);
}

TEST(SiteIsolation, ServerTrustAfterDocumentIsolationPolicyProcessSwapOfOpener)
{
    HTTPServer server({
        { "/opener"_s, { "<script>window.open('https://example.com/plain')</script>"_s } },
        { "/plain"_s, { "plain"_s } },
        { "/isolated"_s, documentIsolationPolicyResponse("isolated"_s) },
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegateWithDocumentIsolationPolicy(server);
    __block RetainPtr<TestWKWebView> openedWebView;
    RetainPtr openedNavigationDelegate = adoptNS([TestNavigationDelegate new]);
    [openedNavigationDelegate allowAnyTLSCertificate];
    RetainPtr uiDelegate = adoptNS([TestUIDelegate new]);
    uiDelegate.get().createWebViewWithConfiguration = ^(WKWebViewConfiguration *configuration, WKNavigationAction *, WKWindowFeatures *) {
        openedWebView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectZero configuration:configuration]);
        openedWebView.get().navigationDelegate = openedNavigationDelegate.get();
        return openedWebView.get();
    };
    webView.get().UIDelegate = uiDelegate.get();
    webView.get().configuration.preferences.javaScriptCanOpenWindowsAutomatically = YES;
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/opener"]]];
    [navigationDelegate waitForDidFinishNavigation];
    while (!openedWebView)
        Util::spinRunLoop();
    [openedNavigationDelegate waitForDidFinishNavigation];
    pid_t openerProcess = [webView _webProcessIdentifier];

    [webView evaluateJavaScript:@"location = 'https://example.com/isolated'" completionHandler:nil];
    [navigationDelegate waitForDidFinishNavigation];
    EXPECT_NE([webView _webProcessIdentifier], openerProcess);
    EXPECT_TRUE([TestCertificates verifyCertificateAndPublicKeyOfTrust:[webView serverTrust]]);
}

static void testNavigationToPrefetchedDocument(bool destinationHasDocumentIsolationPolicy)
{
    auto speculationRules = "<script type='speculationrules'>{\"prefetch\":[{\"source\":\"list\",\"urls\":[\"/destination\"]}]}</script>"_s;
    HTTPServer server({
        { "/plain"_s, { speculationRules } },
        { "/isolated"_s, documentIsolationPolicyResponse(speculationRules) },
        { "/destination"_s, destinationHasDocumentIsolationPolicy ? documentIsolationPolicyResponse("destination"_s) : HTTPResponse { "destination"_s } },
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegateWithDocumentIsolationPolicy(server);

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:destinationHasDocumentIsolationPolicy ? @"https://example.com/plain" : @"https://example.com/isolated"]]];
    [navigationDelegate waitForDidFinishNavigation];
    pid_t originalProcess = [webView _webProcessIdentifier];
    Util::runFor(0.5_s);

    [webView evaluateJavaScript:@"location.href = '/destination'" completionHandler:nil];
    [navigationDelegate waitForDidFinishNavigation];
    EXPECT_WK_STREQ([webView URL].absoluteString, "https://example.com/destination");
    EXPECT_NE([webView _webProcessIdentifier], originalProcess);
    EXPECT_EQ([[webView objectByEvaluatingJavaScript:@"crossOriginIsolated"] boolValue], destinationHasDocumentIsolationPolicy);
}

TEST(SiteIsolation, NavigationToPrefetchedDocumentWithDocumentIsolationPolicy)
{
    testNavigationToPrefetchedDocument(true);
}

TEST(SiteIsolation, NavigationToPrefetchedDocumentWithoutDocumentIsolationPolicy)
{
    testNavigationToPrefetchedDocument(false);
}

static void testPrefetchServesNavigation(bool withDocumentIsolationPolicy)
{
    auto speculationRules = "<script type='speculationrules'>{\"prefetch\":[{\"source\":\"list\",\"urls\":[\"/destination\"]}]}</script>"_s;
    HTTPServer server({
        { "/source"_s, withDocumentIsolationPolicy ? documentIsolationPolicyResponse(speculationRules) : HTTPResponse { speculationRules } },
        { "/destination"_s, withDocumentIsolationPolicy ? documentIsolationPolicyResponse("destination"_s) : HTTPResponse { "destination"_s } },
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegateWithDocumentIsolationPolicy(server);

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/source"]]];
    [navigationDelegate waitForDidFinishNavigation];
    pid_t sourceProcess = [webView _webProcessIdentifier];
    EXPECT_FALSE(Util::waitFor([&] {
        return server.totalRequests() == 2;
    }));

    [webView evaluateJavaScript:@"location.href = '/destination'" completionHandler:nil];
    [navigationDelegate waitForDidFinishNavigation];
    EXPECT_WK_STREQ([webView objectByEvaluatingJavaScript:@"document.body.textContent"], "destination");
    EXPECT_EQ([[webView objectByEvaluatingJavaScript:@"crossOriginIsolated"] boolValue], withDocumentIsolationPolicy);
    EXPECT_EQ([webView _webProcessIdentifier], sourceProcess);
    EXPECT_EQ(server.totalRequests(), 2u);
}

TEST(SiteIsolation, PrefetchWithoutDocumentIsolationPolicyServesNavigation)
{
    testPrefetchServesNavigation(false);
}

TEST(SiteIsolation, PrefetchWithDocumentIsolationPolicyServesNavigation)
{
    testPrefetchServesNavigation(true);
}

TEST(SiteIsolation, NavigationJoiningPrefetchWithDifferentDocumentIsolationPolicy)
{
    auto speculationRules = "<script type='speculationrules'>{\"prefetch\":[{\"source\":\"list\",\"urls\":[\"/destination\"]}]}</script>"_s;
    size_t destinationRequests = 0;
    HTTPServer server(HTTPServer::UseCoroutines::Yes, [&](Connection connection) -> ConnectionTask {
        while (1) {
            auto request = co_await connection.awaitableReceiveHTTPRequest();
            auto path = HTTPServer::parsePath(request);
            if (path == "/isolated"_s) {
                co_await connection.awaitableSend(documentIsolationPolicyResponse(speculationRules).serialize());
                continue;
            }
            if (path == "/destination"_s) {
                // Never answer the prefetch, so the navigation finds it still loading.
                if (!destinationRequests++)
                    continue;
                co_await connection.awaitableSend(HTTPResponse("destination"_s).serialize());
                continue;
            }
            EXPECT_FALSE(true);
        }
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr configuration = server.httpsProxyConfiguration();
    setFeatureEnabled(configuration.get(), @"DocumentIsolationPolicyEnabled", true);
    setFeatureEnabled(configuration.get(), @"SpeculationRulesPrefetchEnabled", true);
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(configuration);

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/isolated"]]];
    [navigationDelegate waitForDidFinishNavigation];
    pid_t isolatedProcess = [webView _webProcessIdentifier];
    EXPECT_TRUE(Util::waitFor([&] {
        return destinationRequests == 1;
    }));

    // The navigation makes its own request rather than waiting for the prefetch.
    [webView evaluateJavaScript:@"location.href = '/destination'" completionHandler:nil];
    [navigationDelegate waitForDidFinishNavigation];
    EXPECT_EQ(destinationRequests, 2u);
    EXPECT_WK_STREQ([webView URL].absoluteString, "https://example.com/destination");
    EXPECT_WK_STREQ([webView objectByEvaluatingJavaScript:@"typeof SharedArrayBuffer"], "undefined");
    EXPECT_NE([webView _webProcessIdentifier], isolatedProcess);
}

TEST(SiteIsolation, LockdownModeChangeLeavesDocumentIsolationPolicyProcess)
{
    HTTPServer server({
        { "/isolated"_s, documentIsolationPolicyResponse("isolated"_s) },
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegateWithDocumentIsolationPolicy(server);

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/isolated"]]];
    [navigationDelegate waitForDidFinishNavigation];
    pid_t isolatedProcess = [webView _webProcessIdentifier];

    navigationDelegate.get().decidePolicyForNavigationActionWithPreferences = ^(WKNavigationAction *, WKWebpagePreferences *preferences, void (^completionHandler)(WKNavigationActionPolicy, WKWebpagePreferences *)) {
        preferences.lockdownModeEnabled = YES;
        completionHandler(WKNavigationActionPolicyAllow, preferences);
    };
    [webView reload];
    [navigationDelegate waitForDidFinishNavigation];
    EXPECT_NE([webView _webProcessIdentifier], isolatedProcess);
}

TEST(SiteIsolation, SubstituteDataLeavesDocumentIsolationPolicyProcess)
{
    HTTPServer server({
        { "/isolated"_s, documentIsolationPolicyResponse("isolated"_s) },
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegateWithDocumentIsolationPolicy(server);

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/isolated"]]];
    [navigationDelegate waitForDidFinishNavigation];
    pid_t isolatedProcess = [webView _webProcessIdentifier];
    EXPECT_WK_STREQ([webView objectByEvaluatingJavaScript:@"typeof SharedArrayBuffer"], "function");

    [webView loadHTMLString:@"substitute data" baseURL:[NSURL URLWithString:@"https://example.com/"]];
    [navigationDelegate waitForDidFinishNavigation];
    EXPECT_NE([webView _webProcessIdentifier], isolatedProcess);
    EXPECT_WK_STREQ([webView objectByEvaluatingJavaScript:@"typeof SharedArrayBuffer"], "undefined");
}

TEST(SiteIsolation, SameSiteSubframeWithoutDocumentIsolationPolicyStaysInItsProcess)
{
    HTTPServer server({
        { "/isolated"_s, documentIsolationPolicyResponse("<iframe id='frame' src='https://example.com/plain'></iframe>"_s) },
        { "/plain"_s, { "<script>onbeforeunload = () => { sessionStorage.beforeUnloadCount = Number(sessionStorage.beforeUnloadCount || 0) + 1; };</script>"_s } },
        { "/plain-again"_s, { "<script>alert(`beforeunload ${sessionStorage.beforeUnloadCount}`)</script>"_s } },
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegateWithDocumentIsolationPolicy(server);
    RetainPtr uiDelegate = adoptNS([BeforeUnloadUIDelegate new]);
    [webView setUIDelegate:uiDelegate.get()];

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/isolated"]]];
    [navigationDelegate waitForDidFinishNavigation];
    RetainPtr frame = [webView firstChildFrame];
    pid_t frameProcess = frame.get()._processIdentifier;
    EXPECT_NE(frameProcess, [webView _webProcessIdentifier]);

    // Moving through the main frame's process first would make the response send the navigation back, running beforeunload again.
    [webView evaluateJavaScript:@"navigation.navigate('/plain-again'); true" inFrame:frame.get() inContentWorld:WKContentWorld.pageWorld completionHandler:nil];
    EXPECT_WK_STREQ([uiDelegate waitForAlert], "beforeunload 1");
    EXPECT_EQ([webView firstChildFrame]._processIdentifier, frameProcess);
}

TEST(SiteIsolation, SubframeWithoutDocumentIsolationPolicyLeavesCrossOriginIsolatedProcess)
{
    HTTPServer server({
        { "/isolated"_s, documentIsolationPolicyResponse("<iframe src='https://example.com/plain'></iframe>"_s) },
        { "/plain"_s, { "plain"_s } },
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegateWithDocumentIsolationPolicy(server);

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/isolated"]]];
    [navigationDelegate waitForDidFinishNavigation];
    checkFrameTreesInProcesses(webView.get(), {
        { "https://example.com"_s,
            { { RemoteFrame } }
        }, { RemoteFrame,
            { { "https://example.com"_s } }
        },
    });
    EXPECT_WK_STREQ([webView objectByEvaluatingJavaScript:@"document.body.textContent" inFrame:[webView firstChildFrame]], "plain");
}

TEST(SiteIsolation, TopLevelDataURLNavigationFromFrameWithDocumentIsolationPolicy)
{
    HTTPServer server({
        { "/main"_s, { "<iframe src='/isolated'></iframe>"_s } },
        { "/isolated"_s, documentIsolationPolicyResponse("isolated"_s) },
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr configuration = server.httpsProxyConfiguration();
    setFeatureEnabled(configuration.get(), @"DocumentIsolationPolicyEnabled", true);
    configuration.get()._allowTopNavigationToDataURLs = YES;
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(configuration);

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/main"]]];
    [navigationDelegate waitForDidFinishNavigation];
    pid_t mainFrameProcess = [webView _webProcessIdentifier];
    pid_t frameProcess = [webView firstChildFrame]._processIdentifier;
    EXPECT_NE(frameProcess, mainFrameProcess);

    // The data: document inherits the frame's policy, but the frame's process has a site already.
    [webView evaluateJavaScript:@"top.location = 'data:text/html,data'" inFrame:[webView firstChildFrame] inContentWorld:WKContentWorld.pageWorld completionHandler:nil];
    [navigationDelegate waitForDidFinishNavigation];
    EXPECT_WK_STREQ([webView URL].absoluteString, "data:text/html,data");
    EXPECT_WK_STREQ([webView objectByEvaluatingJavaScript:@"document.body.textContent"], "data");
    EXPECT_NE([webView _webProcessIdentifier], mainFrameProcess);
    EXPECT_NE([webView _webProcessIdentifier], frameProcess);
    EXPECT_TRUE([[webView objectByEvaluatingJavaScript:@"crossOriginIsolated"] boolValue]);
}

TEST(SiteIsolation, TopLevelDataURLNavigationFromFrameWithoutDocumentIsolationPolicy)
{
    HTTPServer server({
        { "/isolated"_s, documentIsolationPolicyResponse("<iframe src='/plain'></iframe>"_s) },
        { "/plain"_s, { "plain"_s } },
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr configuration = server.httpsProxyConfiguration();
    setFeatureEnabled(configuration.get(), @"DocumentIsolationPolicyEnabled", true);
    configuration.get()._allowTopNavigationToDataURLs = YES;
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(configuration);

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/isolated"]]];
    [navigationDelegate waitForDidFinishNavigation];
    EXPECT_WK_STREQ([webView objectByEvaluatingJavaScript:@"typeof SharedArrayBuffer"], "function");

    // The data: document has no policy, so it must not stay in the cross-origin isolated process.
    [webView evaluateJavaScript:@"top.location = 'data:text/html,data'" inFrame:[webView firstChildFrame] inContentWorld:WKContentWorld.pageWorld completionHandler:nil];
    [navigationDelegate waitForDidFinishNavigation];
    EXPECT_WK_STREQ([webView URL].absoluteString, "data:text/html,data");
    EXPECT_WK_STREQ([webView objectByEvaluatingJavaScript:@"typeof SharedArrayBuffer"], "undefined");
    EXPECT_FALSE([[webView objectByEvaluatingJavaScript:@"crossOriginIsolated"] boolValue]);
}

static void testNonReplacingResponseStaysInDocumentIsolationPolicyProcess(unsigned statusCode)
{
    HTTPServer server({
        { "/isolated"_s, documentIsolationPolicyResponse("isolated"_s) },
        { "/no-content"_s, HTTPResponse { statusCode } },
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegateWithDocumentIsolationPolicy(server);
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/isolated"]]];
    [navigationDelegate waitForDidFinishNavigation];
    pid_t isolatedProcess = [webView _webProcessIdentifier];

    // The response doesn't replace the document, so it isn't moved to a process for documents without a policy.
    pid_t responseProcess = 0;
    navigationDelegate.get().decidePolicyForNavigationResponse = makeBlockPtr([&](WKNavigationResponse *response, void (^decisionHandler)(WKNavigationResponsePolicy)) {
        responseProcess = response._frame._processIdentifier;
        decisionHandler(WKNavigationResponsePolicyAllow);
    }).get();
    [webView evaluateJavaScript:@"navigation.navigate('/no-content'); true" completionHandler:nil];
    EXPECT_TRUE(Util::waitFor([&] {
        return !!responseProcess;
    }));
    EXPECT_EQ(responseProcess, isolatedProcess);
    EXPECT_WK_STREQ([webView objectByEvaluatingJavaScript:@"document.body.textContent"], "isolated");
}

TEST(SiteIsolation, NoContentResponseStaysInDocumentIsolationPolicyProcess)
{
    testNonReplacingResponseStaysInDocumentIsolationPolicyProcess(204);
}

TEST(SiteIsolation, ResetContentResponseStaysInDocumentIsolationPolicyProcess)
{
    testNonReplacingResponseStaysInDocumentIsolationPolicyProcess(205);
}

TEST(SiteIsolation, SameSiteNavigationStartsInDocumentIsolationPolicyProcess)
{
    HTTPServer server({
        { "/isolated"_s, documentIsolationPolicyResponse("isolated"_s) },
        { "/isolated-again"_s, documentIsolationPolicyResponse("isolated again"_s) },
        { "/plain"_s, { "plain"_s } },
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegateWithDocumentIsolationPolicy(server);
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/isolated"]]];
    [navigationDelegate waitForDidFinishNavigation];
    pid_t isolatedProcess = [webView _webProcessIdentifier];

    // A same-site navigation stays in its process until the response decides, so it moves at most once.
    // A navigation that moved when it started would already have a provisional page in another process.
    WKWebView *view = webView.get();
    std::optional<pid_t> provisionalProcessAtStart;
    std::optional<pid_t> provisionalProcessAtResponse;
    navigationDelegate.get().didStartProvisionalNavigation = makeBlockPtr([&](WKWebView *, WKNavigation *) {
        if (!provisionalProcessAtStart)
            provisionalProcessAtStart = view._provisionalWebProcessIdentifier;
    }).get();
    navigationDelegate.get().decidePolicyForNavigationResponse = makeBlockPtr([&](WKNavigationResponse *, void (^decisionHandler)(WKNavigationResponsePolicy)) {
        provisionalProcessAtResponse = view._provisionalWebProcessIdentifier;
        decisionHandler(WKNavigationResponsePolicyAllow);
    }).get();

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/isolated-again"]]];
    [navigationDelegate waitForDidFinishNavigation];
    EXPECT_EQ(provisionalProcessAtStart.value_or(-1), 0);
    EXPECT_EQ(provisionalProcessAtResponse.value_or(-1), 0);
    EXPECT_EQ([webView _webProcessIdentifier], isolatedProcess);

    provisionalProcessAtStart = std::nullopt;
    provisionalProcessAtResponse = std::nullopt;
    [webView reload];
    [navigationDelegate waitForDidFinishNavigation];
    EXPECT_EQ(provisionalProcessAtStart.value_or(-1), 0);
    EXPECT_EQ(provisionalProcessAtResponse.value_or(-1), 0);
    EXPECT_EQ([webView _webProcessIdentifier], isolatedProcess);

    // Without a policy, the response moves the navigation once, before the delegate decides on it.
    provisionalProcessAtStart = std::nullopt;
    provisionalProcessAtResponse = std::nullopt;
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/plain"]]];
    [navigationDelegate waitForDidFinishNavigation];
    EXPECT_EQ(provisionalProcessAtStart.value_or(-1), 0);
    pid_t plainProcess = [webView _webProcessIdentifier];
    EXPECT_NE(plainProcess, isolatedProcess);
    EXPECT_EQ(provisionalProcessAtResponse.value_or(-1), plainProcess);
    EXPECT_FALSE([[webView objectByEvaluatingJavaScript:@"crossOriginIsolated"] boolValue]);
}

TEST(SiteIsolation, SameSiteSubframeNavigationStartsInDocumentIsolationPolicyProcess)
{
    HTTPServer server({
        { "/main"_s, { "<iframe id='frame' src='https://example.com/isolated'></iframe>"_s } },
        { "/isolated"_s, documentIsolationPolicyResponse("<script>alert('isolated')</script>"_s) },
        { "/isolated-again"_s, documentIsolationPolicyResponse("<script>alert('isolated again')</script>"_s) },
        { "/plain"_s, { "<script>alert('plain')</script>"_s } },
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegateWithDocumentIsolationPolicy(server);
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/main"]]];
    [navigationDelegate waitForDidFinishNavigation];
    pid_t mainProcess = [webView _webProcessIdentifier];
    pid_t isolatedProcess = [webView firstChildFrame]._processIdentifier;
    EXPECT_NE(isolatedProcess, mainProcess);

    // A provisional load that starts in the frame's process has the frame's document. One that starts in
    // the main frame's process, where the frame is remote, has none.
    std::optional<bool> startedInFrameProcess;
    navigationDelegate.get().didStartProvisionalLoadWithRequestInFrame = makeBlockPtr([&](WKWebView *, NSURLRequest *, WKFrameInfo *frame) {
        if (!frame.isMainFrame && !startedInFrameProcess)
            startedInFrameProcess = frame._isLocalFrame;
    }).get();

    [webView evaluateJavaScript:@"document.getElementById('frame').src = '/isolated-again'" completionHandler:nil];
    EXPECT_WK_STREQ([webView _test_waitForAlert], "isolated again");
    EXPECT_TRUE(startedInFrameProcess.value_or(false));
    EXPECT_EQ([webView firstChildFrame]._processIdentifier, isolatedProcess);

    startedInFrameProcess = std::nullopt;
    [webView evaluateJavaScript:@"document.getElementById('frame').src = '/plain'" completionHandler:nil];
    EXPECT_WK_STREQ([webView _test_waitForAlert], "plain");
    EXPECT_TRUE(startedInFrameProcess.value_or(false));
    EXPECT_EQ([webView firstChildFrame]._processIdentifier, mainProcess);
}

TEST(SiteIsolation, AttachmentWithoutDocumentIsolationPolicyIsShown)
{
    HTTPServer server({
        { "/isolated"_s, documentIsolationPolicyResponse("isolated"_s) },
        { "/report"_s, { { { "Content-Type"_s, "text/plain"_s }, { "Content-Disposition"_s, "attachment; filename=report.txt"_s } }, "report"_s } },
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegateWithDocumentIsolationPolicy(server);
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/isolated"]]];
    [navigationDelegate waitForDidFinishNavigation];
    pid_t isolatedProcess = [webView _webProcessIdentifier];

    [webView evaluateJavaScript:@"location.href = '/report'" completionHandler:nil];
    [navigationDelegate waitForDidFinishNavigation];
    EXPECT_WK_STREQ([webView URL].absoluteString, "https://example.com/report");
    // Attachments are sandboxed, so script can't read them.
    EXPECT_WK_STREQ([webView contentsAsString], "report");
    EXPECT_NE([webView _webProcessIdentifier], isolatedProcess);
}

TEST(SiteIsolation, RevalidatedNavigationStaysInDocumentIsolationPolicyProcess)
{
    HTTPServer server(HTTPServer::UseCoroutines::Yes, [&](Connection connection) -> ConnectionTask {
        while (1) {
            auto request = co_await connection.awaitableReceiveHTTPRequest();
            auto path = HTTPServer::parsePath(request);
            if (path == "/isolated"_s) {
                // Like many servers, the 304 doesn't repeat the policy.
                if (String::fromUTF8(request.span()).containsIgnoringASCIICase("If-None-Match:"_s)) {
                    co_await connection.awaitableSend("HTTP/1.1 304 Not Modified\r\nETag: \"isolated\"\r\nContent-Length: 0\r\n\r\n"_s);
                    continue;
                }
                co_await connection.awaitableSend(HTTPResponse({ { "Content-Type"_s, "text/html"_s }, { "Document-Isolation-Policy"_s, "isolate-and-require-corp"_s }, { "Cache-Control"_s, "no-cache"_s }, { "ETag"_s, "\"isolated\""_s } }, "isolated"_s).serialize());
                continue;
            }
            if (path == "/isolated-again"_s) {
                co_await connection.awaitableSend(documentIsolationPolicyResponse("isolated again"_s).serialize());
                continue;
            }
            EXPECT_FALSE(true);
        }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegateWithDocumentIsolationPolicy(server);
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/isolated"]]];
    [navigationDelegate waitForDidFinishNavigation];
    pid_t isolatedProcess = [webView _webProcessIdentifier];

    [webView evaluateJavaScript:@"location.href = '/isolated-again'" completionHandler:nil];
    [navigationDelegate waitForDidFinishNavigation];
    [webView evaluateJavaScript:@"location.href = '/isolated'" completionHandler:nil];
    [navigationDelegate waitForDidFinishNavigation];
    EXPECT_WK_STREQ([webView objectByEvaluatingJavaScript:@"document.body.textContent"], "isolated");
    EXPECT_TRUE([[webView objectByEvaluatingJavaScript:@"crossOriginIsolated"] boolValue]);
    EXPECT_EQ([webView _webProcessIdentifier], isolatedProcess);
}

TEST(SiteIsolation, SharedProcessExcludesSiteWithDocumentIsolationPolicyProcess)
{
    HTTPServer server({
        { "/isolated"_s, documentIsolationPolicyResponse("<iframe src='https://webkit.org/third-party'></iframe>"_s) },
        { "/third-party"_s, { "third party"_s } },
        { "/plain"_s, { "<script>alert('plain')</script>"_s } },
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr dataStoreConfiguration = adoptNS([[_WKWebsiteDataStoreConfiguration alloc] initNonPersistentConfiguration]);
    [dataStoreConfiguration setHTTPSProxy:[NSURL URLWithString:[NSString stringWithFormat:@"https://127.0.0.1:%d/", server.port()]]];
    RetainPtr dataStore = adoptNS([[WKWebsiteDataStore alloc] _initWithConfiguration:dataStoreConfiguration.get()]);
    [dataStore _setHighValueFraudTargetDomainsForTesting:@[]];
    [dataStore _setResourceLoadStatisticsEnabled:YES];
    RetainPtr configuration = adoptNS([WKWebViewConfiguration new]);
    [configuration setWebsiteDataStore:dataStore.get()];
    setFeatureEnabled(configuration.get(), @"SiteIsolationSharedProcessEnabled", true);
    setFeatureEnabled(configuration.get(), @"DocumentIsolationPolicyEnabled", true);
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(configuration);

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/isolated"]]];
    [navigationDelegate waitForDidFinishNavigation];
    pid_t sharedProcess = [webView firstChildFrame]._processIdentifier;

    // Without its isolated-site record, only its process for documents with a policy keeps the site out of the shared process.
    __block bool removedRecords = false;
    [dataStore removeDataOfTypes:[NSSet setWithObject:_WKWebsiteDataTypeIsolatedSiteRecord] modifiedSince:NSDate.distantPast completionHandler:^{
        removedRecords = true;
    }];
    Util::run(&removedRecords);

    [webView evaluateJavaScript:@"const frame = document.createElement('iframe'); frame.src = '/plain'; document.body.append(frame)" completionHandler:nil];
    EXPECT_WK_STREQ([webView _test_waitForAlert], "plain");
    pid_t plainProcess = [webView secondChildFrame]._processIdentifier;
    EXPECT_NE(plainProcess, sharedProcess);
    EXPECT_NE(plainProcess, [webView _webProcessIdentifier]);
}

TEST(SiteIsolation, BrowsingContextGroupSwitchForIncompatibleCrossOriginOpenerPolicy)
{
    HTTPServer server({
        { "/coop-unsafe-none"_s, { { { "Cross-Origin-Opener-Policy"_s, "unsafe-none"_s } }, "<script>w = window.open('https://webkit.org/coop-same-origin-allow-popups')</script>"_s } },
        { "/coop-same-origin-allow-popups"_s, { { { "Cross-Origin-Opener-Policy"_s, "same-origin-allow-popups"_s } }, "child"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [opener, opened] = openerAndOpenedViews(server, @"https://example.com/coop-unsafe-none");

    EXPECT_WK_STREQ(opened.webView.get().URL.host, "webkit.org");
    checkFrameTreesInProcesses(opener.webView.get(), {
        { "https://example.com"_s },
    });
    checkFrameTreesInProcesses(opened.webView.get(), {
        { "https://webkit.org"_s },
    });
}

static HTTPServer crossOriginIsolationServer()
{
    return HTTPServer({
        { "/isolated"_s, { { { "Cross-Origin-Opener-Policy"_s, "same-origin"_s }, { "Cross-Origin-Embedder-Policy"_s, "require-corp"_s } }, "<iframe src='https://webkit.org/isolated-subframe' allow='cross-origin-isolated'></iframe>"_s } },
        { "/isolated-two-subframes"_s, { { { "Cross-Origin-Opener-Policy"_s, "same-origin"_s }, { "Cross-Origin-Embedder-Policy"_s, "require-corp"_s } }, "<iframe src='https://webkit.org/isolated-subframe'></iframe><iframe src='https://apple.com/isolated-subframe'></iframe>"_s } },
        { "/isolated-nested"_s, { { { "Cross-Origin-Opener-Policy"_s, "same-origin"_s }, { "Cross-Origin-Embedder-Policy"_s, "require-corp"_s } }, "<iframe src='https://webkit.org/isolated-grandparent'></iframe>"_s } },
        { "/isolated-grandparent"_s, { { { "Cross-Origin-Embedder-Policy"_s, "require-corp"_s }, { "Cross-Origin-Resource-Policy"_s, "cross-origin"_s } }, "<iframe src='https://apple.com/isolated-subframe'></iframe>"_s } },
        { "/isolated-opener"_s, { { { "Cross-Origin-Opener-Policy"_s, "same-origin"_s }, { "Cross-Origin-Embedder-Policy"_s, "require-corp"_s } }, "<script>onload = () => { w = window.open('https://example.com/isolated'); }</script>"_s } },
        { "/isolated-noopener-opener"_s, { { { "Cross-Origin-Opener-Policy"_s, "same-origin"_s }, { "Cross-Origin-Embedder-Policy"_s, "require-corp"_s } }, "<script>onload = () => { window.open('https://example.com/shared', '_blank', 'noopener'); }</script>"_s } },
        { "/isolated-subframe"_s, { { { "Cross-Origin-Embedder-Policy"_s, "require-corp"_s }, { "Cross-Origin-Resource-Policy"_s, "cross-origin"_s } }, "subframe"_s } },
        { "/shared"_s, { "<iframe src='https://webkit.org/shared-subframe'></iframe>"_s } },
        { "/shared-two-subframes"_s, { "<iframe src='https://webkit.org/shared-subframe'></iframe><iframe src='https://apple.com/shared-subframe'></iframe>"_s } },
        { "/shared-subframe"_s, { "subframe"_s } },
    }, HTTPServer::Protocol::HttpsProxy);
}

enum class ExpectCrossOriginIsolated : bool { No, Yes };

static bool isCrossOriginIsolatedProcess(WKProcessPool *processPool, pid_t pid)
{
    return pid && [[processPool _crossOriginIsolatedProcessIdentifiersForTesting] containsObject:@(pid)];
}

static void expectAllProcessesCrossOriginIsolated(WKProcessPool *processPool, NSSet<_WKFrameTreeNode *> *trees, ExpectCrossOriginIsolated expected, unsigned expectedProcessCount)
{
    EXPECT_EQ(expectedProcessCount, static_cast<unsigned>([trees count]));
    RetainPtr isolatedPIDs = [processPool _crossOriginIsolatedProcessIdentifiersForTesting];
    for (_WKFrameTreeNode *root in trees) {
        pid_t pid = root.info._processIdentifier;
        EXPECT_NE(pid, 0);
        EXPECT_EQ(expected == ExpectCrossOriginIsolated::Yes, !![isolatedPIDs containsObject:@(pid)]);
    }
}

static HashSet<pid_t> processIdentifiers(NSSet<_WKFrameTreeNode *> *trees)
{
    HashSet<pid_t> pids;
    for (_WKFrameTreeNode *root in trees) {
        pid_t pid = root.info._processIdentifier;
        EXPECT_NE(pid, 0);
        if (pid)
            pids.add(pid);
    }
    return pids;
}

static void expectSharedArrayBuffer(TestWKWebView *webView, WKFrameInfo *frame, ExpectCrossOriginIsolated expected)
{
    EXPECT_WK_STREQ(expected == ExpectCrossOriginIsolated::Yes ? "has-sab" : "does-not-have-sab", [webView stringByEvaluatingJavaScript:@"self.SharedArrayBuffer ? 'has-sab' : 'does-not-have-sab'" inFrame:frame]);
}

static void expectSharedArrayBuffer(TestWKWebView *webView, ExpectCrossOriginIsolated expected)
{
    EXPECT_WK_STREQ(expected == ExpectCrossOriginIsolated::Yes ? "has-sab" : "does-not-have-sab", [webView stringByEvaluatingJavaScript:@"self.SharedArrayBuffer ? 'has-sab' : 'does-not-have-sab'"]);
}

static void expectCrossOriginIsolated(TestWKWebView *webView, ExpectCrossOriginIsolated expected)
{
    EXPECT_WK_STREQ(expected == ExpectCrossOriginIsolated::Yes ? "isolated" : "not-isolated", [webView stringByEvaluatingJavaScript:@"self.crossOriginIsolated ? 'isolated' : 'not-isolated'"]);
}

TEST(SiteIsolation, CrossOriginIsolatedBrowsingContextGroupUsesIsolatedProcesses)
{
    auto server = crossOriginIsolationServer();

    RetainPtr processPool = processPoolWithBackForwardCacheDisabled();
    RetainPtr webViewConfiguration = server.httpsProxyConfiguration();
    [webViewConfiguration setProcessPool:processPool.get()];
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(webViewConfiguration.get());

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/shared"]]];
    [navigationDelegate waitForDidFinishNavigation];

    expectCrossOriginIsolated(webView.get(), ExpectCrossOriginIsolated::No);

    RetainPtr sharedTrees = frameTrees(webView.get());
    expectAllProcessesCrossOriginIsolated(processPool.get(), sharedTrees.get(), ExpectCrossOriginIsolated::No, 2);
    pid_t sharedMainFramePID = findFramePID(sharedTrees.get(), FrameType::Local);
    pid_t sharedSubframePID = findFramePID(sharedTrees.get(), FrameType::Remote);
    expectSharedArrayBuffer(webView.get(), [webView firstChildFrame], ExpectCrossOriginIsolated::No);

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/isolated"]]];
    [navigationDelegate waitForDidFinishNavigation];

    expectCrossOriginIsolated(webView.get(), ExpectCrossOriginIsolated::Yes);

    RetainPtr isolatedTrees = frameTrees(webView.get());
    expectAllProcessesCrossOriginIsolated(processPool.get(), isolatedTrees.get(), ExpectCrossOriginIsolated::Yes, 2);
    pid_t isolatedMainFramePID = findFramePID(isolatedTrees.get(), FrameType::Local);
    pid_t isolatedSubframePID = findFramePID(isolatedTrees.get(), FrameType::Remote);

    // Same sites, so equal PIDs would mean a reused process.
    EXPECT_NE(sharedMainFramePID, isolatedMainFramePID);
    EXPECT_NE(sharedSubframePID, isolatedSubframePID);

    expectSharedArrayBuffer(webView.get(), [webView firstChildFrame], ExpectCrossOriginIsolated::Yes);
    EXPECT_WK_STREQ("isolated", [webView stringByEvaluatingJavaScript:@"self.crossOriginIsolated ? 'isolated' : 'not-isolated'" inFrame:[webView firstChildFrame]]);
}

TEST(SiteIsolation, CrossOriginIsolatedBrowsingContextGroupUsesIsolatedProcessesForNestedFrames)
{
    auto server = crossOriginIsolationServer();

    RetainPtr processPool = processPoolWithBackForwardCacheDisabled();
    RetainPtr webViewConfiguration = server.httpsProxyConfiguration();
    [webViewConfiguration setProcessPool:processPool.get()];
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(webViewConfiguration.get());

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/isolated-nested"]]];
    [navigationDelegate waitForDidFinishNavigation];

    expectCrossOriginIsolated(webView.get(), ExpectCrossOriginIsolated::Yes);
    expectAllProcessesCrossOriginIsolated(processPool.get(), frameTrees(webView.get()).get(), ExpectCrossOriginIsolated::Yes, 3);
    expectSharedArrayBuffer(webView.get(), [webView firstChildFrame], ExpectCrossOriginIsolated::Yes);
}

TEST(SiteIsolation, ProcessesAreNotReusedAfterCrossOriginIsolatedBrowsingContextGroupSwitch)
{
    auto server = crossOriginIsolationServer();

    RetainPtr processPoolConfiguration = adoptNS([[_WKProcessPoolConfiguration alloc] init]);
    processPoolConfiguration.get().usesWebProcessCache = YES;
    processPoolConfiguration.get().prewarmsProcessesAutomatically = YES;
    processPoolConfiguration.get().pageCacheEnabled = NO;
    RetainPtr processPool = adoptNS([[WKProcessPool alloc] _initWithConfiguration:processPoolConfiguration.get()]);
    RetainPtr webViewConfiguration = server.httpsProxyConfiguration();
    [webViewConfiguration setProcessPool:processPool.get()];
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(webViewConfiguration.get());

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/isolated"]]];
    [navigationDelegate waitForDidFinishNavigation];

    expectCrossOriginIsolated(webView.get(), ExpectCrossOriginIsolated::Yes);

    RetainPtr isolatedTrees = frameTrees(webView.get());
    expectAllProcessesCrossOriginIsolated(processPool.get(), isolatedTrees.get(), ExpectCrossOriginIsolated::Yes, 2);
    pid_t isolatedMainFramePID = findFramePID(isolatedTrees.get(), FrameType::Local);
    pid_t isolatedSubframePID = findFramePID(isolatedTrees.get(), FrameType::Remote);

    RetainPtr prewarmedPIDs = [processPool _prewarmedProcessIdentifiersForTesting];
    EXPECT_FALSE([prewarmedPIDs containsObject:@(isolatedMainFramePID)]);
    EXPECT_FALSE([prewarmedPIDs containsObject:@(isolatedSubframePID)]);

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/shared"]]];
    [navigationDelegate waitForDidFinishNavigation];

    expectCrossOriginIsolated(webView.get(), ExpectCrossOriginIsolated::No);

    RetainPtr sharedTrees = frameTrees(webView.get());
    expectAllProcessesCrossOriginIsolated(processPool.get(), sharedTrees.get(), ExpectCrossOriginIsolated::No, 2);
    pid_t sharedMainFramePID = findFramePID(sharedTrees.get(), FrameType::Local);
    pid_t sharedSubframePID = findFramePID(sharedTrees.get(), FrameType::Remote);
    EXPECT_NE(isolatedMainFramePID, sharedMainFramePID);
    EXPECT_NE(isolatedSubframePID, sharedSubframePID);
    expectSharedArrayBuffer(webView.get(), [webView firstChildFrame], ExpectCrossOriginIsolated::No);
}

TEST(SiteIsolation, CrossOriginIsolatedBrowsingContextGroupDoesNotUseSharedProcess)
{
    auto server = crossOriginIsolationServer();
    auto [webView, navigationDelegate] = siteIsolatedViewWithSharedProcess(server, EnableProcessCache::Yes);
    RetainPtr processPool = [[webView configuration] processPool];

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/shared-two-subframes"]]];
    [navigationDelegate waitForDidFinishNavigation];
    checkFrameTreesInProcesses(webView.get(), {
        { "https://example.com"_s, { { RemoteFrame }, { RemoteFrame } } },
        { RemoteFrame, { { "https://webkit.org"_s }, { "https://apple.com"_s } } }
    });
    expectAllProcessesCrossOriginIsolated(processPool.get(), frameTrees(webView.get()).get(), ExpectCrossOriginIsolated::No, 2);
    expectSharedArrayBuffer(webView.get(), [webView firstChildFrame], ExpectCrossOriginIsolated::No);

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/isolated-two-subframes"]]];
    [navigationDelegate waitForDidFinishNavigation];

    expectCrossOriginIsolated(webView.get(), ExpectCrossOriginIsolated::Yes);
    checkFrameTreesInProcesses(webView.get(), {
        { "https://example.com"_s, { { RemoteFrame }, { RemoteFrame } } },
        { RemoteFrame, { { "https://webkit.org"_s }, { RemoteFrame } } },
        { RemoteFrame, { { RemoteFrame }, { "https://apple.com"_s } } }
    });
    expectAllProcessesCrossOriginIsolated(processPool.get(), frameTrees(webView.get()).get(), ExpectCrossOriginIsolated::Yes, 3);
    expectSharedArrayBuffer(webView.get(), [webView firstChildFrame], ExpectCrossOriginIsolated::Yes);
    expectSharedArrayBuffer(webView.get(), [webView secondChildFrame], ExpectCrossOriginIsolated::Yes);
}

TEST(SiteIsolation, RelatedWebViewDoesNotJoinCrossOriginIsolatedBrowsingContextGroup)
{
    auto server = crossOriginIsolationServer();

    RetainPtr processPool = processPoolWithBackForwardCacheDisabled();
    RetainPtr isolatedConfiguration = server.httpsProxyConfiguration();
    [isolatedConfiguration setProcessPool:processPool.get()];
    auto [isolatedWebView, isolatedNavigationDelegate] = siteIsolatedViewAndDelegate(isolatedConfiguration.get());

    [isolatedWebView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/isolated"]]];
    [isolatedNavigationDelegate waitForDidFinishNavigation];
    expectCrossOriginIsolated(isolatedWebView.get(), ExpectCrossOriginIsolated::Yes);

    // A related web view must use the same website data store.
    RetainPtr relatedConfiguration = adoptNS([isolatedConfiguration copy]);
    ALLOW_DEPRECATED_DECLARATIONS_BEGIN
    [relatedConfiguration _setRelatedWebView:isolatedWebView.get()];
    ALLOW_DEPRECATED_DECLARATIONS_END
    auto [relatedWebView, relatedNavigationDelegate] = siteIsolatedViewAndDelegate(relatedConfiguration.get());

    [relatedWebView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/shared"]]];
    [relatedNavigationDelegate waitForDidFinishNavigation];

    expectCrossOriginIsolated(relatedWebView.get(), ExpectCrossOriginIsolated::No);
    expectSharedArrayBuffer(relatedWebView.get(), ExpectCrossOriginIsolated::No);
    expectAllProcessesCrossOriginIsolated(processPool.get(), frameTrees(relatedWebView.get()).get(), ExpectCrossOriginIsolated::No, 2);
}

TEST(SiteIsolation, CrossOriginIsolatedBrowsingContextGroupWindowOpen)
{
    auto server = crossOriginIsolationServer();
    auto [openerWebView, openedWebView] = openerAndOpenedViews(server, @"https://example.com/isolated-opener");
    RetainPtr processPool = [[openerWebView.webView configuration] processPool];

    expectCrossOriginIsolated(openerWebView.webView.get(), ExpectCrossOriginIsolated::Yes);
    expectCrossOriginIsolated(openedWebView.webView.get(), ExpectCrossOriginIsolated::Yes);
    expectSharedArrayBuffer(openedWebView.webView.get(), ExpectCrossOriginIsolated::Yes);
    expectSharedArrayBuffer(openedWebView.webView.get(), [openedWebView.webView firstChildFrame], ExpectCrossOriginIsolated::Yes);
    EXPECT_TRUE(isCrossOriginIsolatedProcess(processPool.get(), [openedWebView.webView _webProcessIdentifier]));
    EXPECT_WK_STREQ("has-opener", [openedWebView.webView stringByEvaluatingJavaScript:@"opener ? 'has-opener' : 'no-opener'"]);
}

TEST(SiteIsolation, CrossOriginIsolatedBrowsingContextGroupNoopenerWindowOpen)
{
    auto server = crossOriginIsolationServer();
    RetainPtr configuration = server.httpsProxyConfiguration();
    enableSiteIsolation(configuration.get());
    RetainPtr openerWebView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectMake(0, 0, 800, 600) configuration:configuration.get()]);
    RetainPtr openerNavigationDelegate = adoptNS([TestNavigationDelegate new]);
    [openerNavigationDelegate allowAnyTLSCertificate];
    [openerWebView setNavigationDelegate:openerNavigationDelegate.get()];
    [openerWebView configuration].preferences.javaScriptCanOpenWindowsAutomatically = YES;

    __block RetainPtr<TestWKWebView> openedWebView;
    __block RetainPtr<TestNavigationDelegate> openedNavigationDelegate;
    __block pid_t openedCreationPID = 0;
    RetainPtr uiDelegate = adoptNS([TestUIDelegate new]);
    uiDelegate.get().createWebViewWithConfiguration = ^(WKWebViewConfiguration *configuration, WKNavigationAction *, WKWindowFeatures *) {
        enableSiteIsolation(configuration);
        openedWebView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectZero configuration:configuration]);
        openedNavigationDelegate = adoptNS([TestNavigationDelegate new]);
        [openedNavigationDelegate allowAnyTLSCertificate];
        [openedWebView setNavigationDelegate:openedNavigationDelegate.get()];
        openedCreationPID = [openedWebView _webProcessIdentifier];
        return openedWebView.get();
    };
    [openerWebView setUIDelegate:uiDelegate.get()];

    [openerWebView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/isolated-noopener-opener"]]];
    while (!openedWebView)
        Util::spinRunLoop();
    [openedNavigationDelegate waitForDidFinishNavigation];

    RetainPtr processPool = [configuration processPool];
    expectCrossOriginIsolated(openerWebView.get(), ExpectCrossOriginIsolated::Yes);
    EXPECT_NE(openedCreationPID, [openerWebView _webProcessIdentifier]);
    expectCrossOriginIsolated(openedWebView.get(), ExpectCrossOriginIsolated::No);
    expectSharedArrayBuffer(openedWebView.get(), ExpectCrossOriginIsolated::No);
    EXPECT_FALSE(isCrossOriginIsolatedProcess(processPool.get(), [openedWebView _webProcessIdentifier]));
}

TEST(SiteIsolation, CrossOriginIsolatedBrowsingContextGroupNotAdoptedWhenNavigationIsCancelled)
{
    auto server = crossOriginIsolationServer();

    RetainPtr processPool = processPoolWithBackForwardCacheDisabled();
    RetainPtr webViewConfiguration = server.httpsProxyConfiguration();
    [webViewConfiguration setProcessPool:processPool.get()];
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(webViewConfiguration.get());

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/shared"]]];
    [navigationDelegate waitForDidFinishNavigation];

    [navigationDelegate setDecidePolicyForNavigationResponse:^(WKNavigationResponse *, void (^completionHandler)(WKNavigationResponsePolicy)) {
        completionHandler(WKNavigationResponsePolicyCancel);
    }];
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/isolated"]]];
    [navigationDelegate waitForDidFailProvisionalNavigation];
    [navigationDelegate setDecidePolicyForNavigationResponse:nil];

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/shared"]]];
    [navigationDelegate waitForDidFinishNavigation];

    expectCrossOriginIsolated(webView.get(), ExpectCrossOriginIsolated::No);
    expectAllProcessesCrossOriginIsolated(processPool.get(), frameTrees(webView.get()).get(), ExpectCrossOriginIsolated::No, 2);
}

TEST(SiteIsolation, CrossOriginIsolatedBrowsingContextGroupAfterCrash)
{
    auto server = crossOriginIsolationServer();

    RetainPtr processPool = processPoolWithBackForwardCacheDisabled();
    RetainPtr webViewConfiguration = server.httpsProxyConfiguration();
    [webViewConfiguration setProcessPool:processPool.get()];
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(webViewConfiguration.get());

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/isolated"]]];
    [navigationDelegate waitForDidFinishNavigation];
    expectAllProcessesCrossOriginIsolated(processPool.get(), frameTrees(webView.get()).get(), ExpectCrossOriginIsolated::Yes, 2);

    // The termination is reported synchronously, so the callback must be set before killing the process.
    __block bool didTerminate = false;
    navigationDelegate.get().webContentProcessDidTerminate = ^(WKWebView *, _WKProcessTerminationReason) {
        didTerminate = true;
    };
    [webView _killWebContentProcessAndResetState];
    Util::run(&didTerminate);
    navigationDelegate.get().webContentProcessDidTerminate = nil;

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/isolated"]]];
    [navigationDelegate waitForDidStartProvisionalNavigation];
    EXPECT_TRUE(isCrossOriginIsolatedProcess(processPool.get(), [webView _webProcessIdentifier]));
    [navigationDelegate waitForDidFinishNavigation];

    expectCrossOriginIsolated(webView.get(), ExpectCrossOriginIsolated::Yes);
    expectAllProcessesCrossOriginIsolated(processPool.get(), frameTrees(webView.get()).get(), ExpectCrossOriginIsolated::Yes, 2);
}

// FIXME: Also test with the back/forward cache enabled, where the back/forward item's group is the only source of the mode.
TEST(SiteIsolation, CrossOriginIsolatedBrowsingContextGroupAfterBackForwardNavigation)
{
    auto server = crossOriginIsolationServer();

    RetainPtr processPool = processPoolWithBackForwardCacheDisabled();
    RetainPtr webViewConfiguration = server.httpsProxyConfiguration();
    [webViewConfiguration setProcessPool:processPool.get()];
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(webViewConfiguration.get());

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/isolated"]]];
    [navigationDelegate waitForDidFinishNavigation];

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/shared"]]];
    [navigationDelegate waitForDidFinishNavigation];

    expectCrossOriginIsolated(webView.get(), ExpectCrossOriginIsolated::No);

    RetainPtr sharedTrees = frameTrees(webView.get());
    expectAllProcessesCrossOriginIsolated(processPool.get(), sharedTrees.get(), ExpectCrossOriginIsolated::No, 2);
    auto sharedPIDs = processIdentifiers(sharedTrees.get());

    [webView goBack];
    [navigationDelegate waitForDidFinishNavigation];

    expectCrossOriginIsolated(webView.get(), ExpectCrossOriginIsolated::Yes);

    // The cross-site subframe can be restored after the main frame finishes loading, so wait for its process.
    RetainPtr restoredTrees = frameTrees(webView.get());
    while ([restoredTrees count] < 2) {
        Util::spinRunLoop();
        restoredTrees = frameTrees(webView.get());
    }
    expectAllProcessesCrossOriginIsolated(processPool.get(), restoredTrees.get(), ExpectCrossOriginIsolated::Yes, 2);
    for (pid_t pid : processIdentifiers(restoredTrees.get()))
        EXPECT_FALSE(sharedPIDs.contains(pid));
}

TEST(SiteIsolation, NavigateDocumentIsolationPolicyIFrameToDataURLAfterItsProcessCrashed)
{
    HTTPServer server({
        { "/example"_s, documentIsolationPolicyResponse("<iframe src='https://webkit.org/iframe'></iframe>"_s) },
        { "/iframe"_s, documentIsolationPolicyResponse("<script>onload = () => alert('loaded iframe')</script>"_s) }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegateWithDocumentIsolationPolicy(server);
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    EXPECT_WK_STREQ([webView _test_waitForAlert], "loaded iframe");
    [navigationDelegate waitForDidFinishNavigation];

    pid_t mainFrameProcess = [webView _webProcessIdentifier];
    pid_t crashedProcess = [webView firstChildFrame]._processIdentifier;
    ASSERT_GT(crashedProcess, 0);
    EXPECT_NE(crashedProcess, mainFrameProcess);

    __block bool iframeProcessTerminated = false;
    navigationDelegate.get().webContentProcessDidTerminate = ^(WKWebView *, _WKProcessTerminationReason) {
        iframeProcessTerminated = true;
    };
    kill(crashedProcess, SIGKILL);
    Util::run(&iframeProcessTerminated);

    [webView evaluateJavaScript:@"document.querySelector('iframe').src = 'data:text/html,<script>alert(String(crossOriginIsolated))</script>'" completionHandler:nil];
    EXPECT_WK_STREQ([webView _test_waitForAlert], "true");
    EXPECT_EQ([webView firstChildFrame]._processIdentifier, mainFrameProcess);
}

} // namespace TestWebKitAPI
