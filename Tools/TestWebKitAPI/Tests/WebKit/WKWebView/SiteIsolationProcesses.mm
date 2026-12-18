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
#import "Helpers/DeprecatedGlobalValues.h"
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
#import <pal/spi/cocoa/VisionKitCoreSPI.h>
#import <pal/cocoa/VisionKitCoreSoftLink.h>
#endif

@interface NavigationDelegateAllowingAllTLS : NSObject<WKNavigationDelegate>
- (void)waitForDidFinishNavigation;
@end

@implementation NavigationDelegateAllowingAllTLS {
    bool _finishedNavigation;
}
- (void)webView:(WKWebView *)webView didReceiveAuthenticationChallenge:(NSURLAuthenticationChallenge *)challenge completionHandler:(void (^)(NSURLSessionAuthChallengeDisposition, NSURLCredential *))completionHandler
{
    EXPECT_WK_STREQ(challenge.protectionSpace.authenticationMethod, NSURLAuthenticationMethodServerTrust);
    completionHandler(NSURLSessionAuthChallengeUseCredential, [NSURLCredential credentialForTrust:challenge.protectionSpace.serverTrust]);
}
- (void)waitForDidFinishNavigation
{
    _finishedNavigation = false;
    TestWebKitAPI::Util::run(&_finishedNavigation);
}
- (void)webView:(WKWebView *)webView didFinishNavigation:(WKNavigation *)navigation
{
    _finishedNavigation = true;
}
@end

@interface NavigationDelegateWithUnresponsiveCallback : NSObject<WKNavigationDelegate>
@property (nonatomic, readonly) BOOL didBecomeUnresponsive;
@property (nonatomic, readonly) BOOL didBecomeResponsive;
@property (nonatomic, copy) void (^decidePolicyForNavigationActionWithPreferences)(WKNavigationAction *, WKWebpagePreferences *, void (^)(WKNavigationActionPolicy, WKWebpagePreferences *));
- (void)waitForDidFinishNavigation;
- (void)waitForWebContentProcessDidTerminate;
@end

@implementation NavigationDelegateWithUnresponsiveCallback {
    bool _finishedNavigation;
    bool _didBecomeUnresponsive;
    bool _didBecomeResponsive;
    bool _didTerminate;
}
- (void)webView:(WKWebView *)webView didReceiveAuthenticationChallenge:(NSURLAuthenticationChallenge *)challenge completionHandler:(void (^)(NSURLSessionAuthChallengeDisposition, NSURLCredential *))completionHandler
{
    EXPECT_WK_STREQ(challenge.protectionSpace.authenticationMethod, NSURLAuthenticationMethodServerTrust);
    completionHandler(NSURLSessionAuthChallengeUseCredential, [NSURLCredential credentialForTrust:challenge.protectionSpace.serverTrust]);
}
- (void)waitForDidFinishNavigation
{
    _finishedNavigation = false;
    TestWebKitAPI::Util::run(&_finishedNavigation);
}
- (void)waitForWebContentProcessDidTerminate
{
    _didTerminate = false;
    TestWebKitAPI::Util::run(&_didTerminate);
}
- (BOOL)didBecomeUnresponsive
{
    return _didBecomeUnresponsive;
}
- (BOOL)didBecomeResponsive
{
    return _didBecomeResponsive;
}
- (void)_webViewWebProcessDidBecomeUnresponsive:(WKWebView *)webView
{
    _didBecomeUnresponsive = true;
}
- (void)_webViewWebProcessDidBecomeResponsive:(WKWebView *)webView
{
    _didBecomeResponsive = true;
}
- (void)_webView:(WKWebView *)webView webContentProcessDidTerminateWithReason:(_WKProcessTerminationReason)reason
{
    // Handle the termination, so that WebKit doesn't reload the page.
    _didTerminate = true;
}
- (void)webView:(WKWebView *)webView decidePolicyForNavigationAction:(WKNavigationAction *)navigationAction preferences:(WKWebpagePreferences *)preferences decisionHandler:(void (^)(WKNavigationActionPolicy, WKWebpagePreferences *))decisionHandler
{
    if (_decidePolicyForNavigationActionWithPreferences)
        _decidePolicyForNavigationActionWithPreferences(navigationAction, preferences, decisionHandler);
    else
        decisionHandler(WKNavigationActionPolicyAllow, preferences);
}
- (void)webView:(WKWebView *)webView didFinishNavigation:(WKNavigation *)navigation
{
    _finishedNavigation = true;
}
@end
#if defined(NDEBUG) && PLATFORM(MAC) && ENABLE(REMOTE_INSPECTOR)
@interface DebuggerPauseTestAutomationSessionDelegate : NSObject <_WKAutomationSessionDelegate>
@end

@implementation DebuggerPauseTestAutomationSessionDelegate
- (BOOL)_automationSessionShouldEnableInspectorTesting:(_WKAutomationSession *)automationSession
{
    return YES;
}
@end
#endif

namespace TestWebKitAPI {

TEST(SiteIsolation, CrossSiteIframeWithPendingNavigationIsRemovedWhenMainFrameCommitsInAnotherProcess)
{
    HTTPServer server({
        { "/opener"_s, { "<iframe src='https://webkit.org/child' onload='w = window.open(\"https://example.com/opened\")'></iframe>"_s } },
        { "/opened"_s, { "opened"_s } },
        { "/child"_s, { "child"_s } },
        { "/next"_s, { "next"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [opener, opened] = openerAndOpenedViews(server, @"https://example.com/opener");
    checkFrameTreesInProcesses(opener.webView.get(), {
        { "https://example.com"_s, { { RemoteFrame } } },
        { RemoteFrame, { { "https://webkit.org"_s } } }
    });

    // The pending navigation keeps the iframe's WebFrameProxy alive after the UI process detaches it.
    __block BlockPtr<void(WKNavigationActionPolicy)> heldDecision;
    opener.navigationDelegate.get().decidePolicyForNavigationAction = ^(WKNavigationAction *action, void (^completionHandler)(WKNavigationActionPolicy)) {
        if ([action.request.URL.path isEqualToString:@"/child2"]) {
            heldDecision = makeBlockPtr(completionHandler);
            return;
        }
        completionHandler(WKNavigationActionPolicyAllow);
    };
    [opener.webView evaluateJavaScript:@"location.href = '/child2'" inFrame:[opener.webView firstChildFrame] completionHandler:nil];
    EXPECT_TRUE(Util::waitFor(^{
        return !!heldDecision;
    }));

    // The opened window shares the browsing context group, so the main frame commits in another process and the UI process detaches its children.
    [opener.webView evaluateJavaScript:@"location.href = 'https://apple.com/next'" completionHandler:nil];
    [opener.navigationDelegate waitForDidFinishNavigation];

    // The old main frame's process reports the removal of the detached iframe, which removes it from the iframe's process.
    Vector<ExpectedFrameTree> expectedFrameTrees {
        { "https://apple.com"_s },
        { RemoteFrame },
        { RemoteFrame }
    };
    while (!frameTreesMatch(frameTrees(opener.webView.get()).get(), Vector<ExpectedFrameTree> { expectedFrameTrees }))
        Util::spinRunLoop();
    checkFrameTreesInProcesses(opener.webView.get(), WTF::move(expectedFrameTrees));

    heldDecision(WKNavigationActionPolicyCancel);
}


TEST(SiteIsolation, ConcurrentPopupNavigationsToSameSiteShareProcessWhenOneFails)
{
    HTTPServer server({
        { "/example"_s, { "hi"_s } },
        { "/webkit-failing"_s, { HTTPResponse::Behavior::TerminateConnectionAfterReceivingRequest } },
        { "/webkit-first"_s, { "hi"_s } },
        { "/webkit-second"_s, { "hi"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto configuration = server.httpsProxyConfiguration();
    enableSiteIsolation(configuration);

    __block Vector<RetainPtr<TestWKWebView>> openedViews;
    __block Vector<RetainPtr<TestNavigationDelegate>> openedDelegates;
    __block unsigned failedPopups { 0 };
    __block unsigned finishedPopups { 0 };
    RetainPtr openerUIDelegate = adoptNS([TestUIDelegate new]);
    openerUIDelegate.get().createWebViewWithConfiguration = ^(WKWebViewConfiguration *configuration, WKNavigationAction *action, WKWindowFeatures *windowFeatures) {
        enableSiteIsolation(configuration);
        RetainPtr openedDelegate = adoptNS([TestNavigationDelegate new]);
        [openedDelegate allowAnyTLSCertificate];
        openedDelegate.get().didFailProvisionalNavigation = ^(WKWebView *, WKNavigation *, NSError *) {
            failedPopups++;
        };
        openedDelegate.get().didFinishNavigation = ^(WKWebView *view, WKNavigation *) {
            if ([view.URL.host isEqualToString:@"webkit.org"])
                finishedPopups++;
        };
        RetainPtr opened = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectZero configuration:configuration]);
        opened.get().navigationDelegate = openedDelegate.get();
        openedDelegates.append(WTF::move(openedDelegate));
        openedViews.append(WTF::move(opened));
        return openedViews.last().get();
    };

    RetainPtr openerDelegate = adoptNS([TestNavigationDelegate new]);
    [openerDelegate allowAnyTLSCertificate];
    RetainPtr opener = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectMake(0, 0, 800, 600) configuration:configuration]);
    opener.get().navigationDelegate = openerDelegate.get();
    opener.get().UIDelegate = openerUIDelegate.get();
    opener.get().configuration.preferences.javaScriptCanOpenWindowsAutomatically = YES;
    [opener loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    [openerDelegate waitForDidFinishNavigation];

    [opener evaluateJavaScript:@"w1 = window.open(); w2 = window.open(); w3 = window.open();"
        "w1.location = 'https://webkit.org/webkit-failing';"
        "w2.location = 'https://webkit.org/webkit-first';"
        "w3.location = 'https://webkit.org/webkit-second';" completionHandler:nil];
    while (openedViews.size() < 3 || !failedPopups || finishedPopups < 2)
        Util::spinRunLoop();

    pid_t webKitPid = [openedViews[1] _webProcessIdentifier];
    EXPECT_NE(webKitPid, 0);
    EXPECT_EQ(webKitPid, [openedViews[2] _webProcessIdentifier]);
    EXPECT_NE(webKitPid, [opener _webProcessIdentifier]);

    for (auto& view : openedViews)
        [view _close];
    while (processStillRunning(webKitPid))
        Util::spinRunLoop();
}

TEST(SiteIsolation, PreferencesUpdatesToAllProcesses)
{
    HTTPServer server({
        { "/example"_s, { "<iframe src='https://apple.com/apple'></iframe>"_s } },
        { "/apple"_s, { "hi"_s } },
        { "/opened"_s, { "hi"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server);
    webView.get().configuration.preferences.javaScriptCanOpenWindowsAutomatically = NO;
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    [navigationDelegate waitForDidFinishNavigation];
    webView.get().configuration.preferences.javaScriptCanOpenWindowsAutomatically = YES;

    RetainPtr uiDelegate = adoptNS([TestUIDelegate new]);
    __block bool opened { false };
    uiDelegate.get().createWebViewWithConfiguration = ^WKWebView *(WKWebViewConfiguration *configuration, WKNavigationAction *action, WKWindowFeatures *windowFeatures) {
        opened = true;
        return nil;
    };
    [webView setUIDelegate:uiDelegate.get()];

    [webView evaluateJavaScript:@"window.open('https://example.com/opened')" inFrame:[webView firstChildFrame] completionHandler:nil];
    Util::run(&opened);
}

TEST(SiteIsolation, PageWithoutSiteIsolationNavigatesCrossSiteAfterProcessTurnsOnSiteIsolation)
{
    HTTPServer server({
        { "/example"_s, { "example"_s } },
        { "/webkit"_s, { "webkit"_s } },
        { "/apple"_s, { { { "Content-Type"_s, "text/html"_s }, { "Content-Security-Policy"_s, "upgrade-insecure-requests"_s } }, "apple"_s } },
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr processPool = adoptNS([WKProcessPool new]);
    RetainPtr session = adoptNS([[_WKAutomationSession alloc] initWithConfiguration:adoptNS([_WKAutomationSessionConfiguration new]).get()]);
    [processPool _setAutomationSession:session.get()];

    RetainPtr configuration = server.httpsProxyConfiguration();
    configuration.get().processPool = processPool.get();
    setFeatureEnabled(configuration.get(), @"SiteIsolationEnabled", false);
    auto [webView, navigationDelegate] = viewAndDelegate(configuration);
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    [navigationDelegate waitForDidFinishNavigation];
    pid_t pid = [webView _webProcessIdentifier];

    RetainPtr<WKWebViewConfiguration> relatedConfiguration = adoptNS([configuration copy]);
    relatedConfiguration.get().preferences = adoptNS([[configuration preferences] copy]).get();
    ALLOW_DEPRECATED_DECLARATIONS_BEGIN
    relatedConfiguration.get()._relatedWebView = webView.get();
    ALLOW_DEPRECATED_DECLARATIONS_END
    auto [relatedWebView, relatedNavigationDelegate] = viewAndDelegate(relatedConfiguration);
    [relatedWebView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    [relatedNavigationDelegate waitForDidFinishNavigation];
    EXPECT_EQ([relatedWebView _webProcessIdentifier], pid);
    enableSiteIsolation([relatedWebView configuration]);

    __block bool terminated = false;
    navigationDelegate.get().webContentProcessDidTerminate = ^(WKWebView *, _WKProcessTerminationReason) {
        terminated = true;
    };
    __block bool finished = false;
    navigationDelegate.get().didFinishNavigation = ^(WKWebView *, WKNavigation *) {
        finished = true;
    };
    for (NSString *site in @[ @"webkit", @"apple" ]) {
        finished = false;
        [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:[NSString stringWithFormat:@"https://%@.org/%@", site, site]]]];
        while (!finished && !terminated)
            Util::spinRunLoop();
        ASSERT_FALSE(terminated);

        // The prewarm information is sent as the main frame finishes loading, so a round trip makes sure it arrived.
        EXPECT_WK_STREQ([webView stringByEvaluatingJavaScript:@"document.body.textContent"], site);
        ASSERT_FALSE(terminated);
        EXPECT_EQ([webView _webProcessIdentifier], pid);
    }
}

TEST(SiteIsolation, PageWithSiteIsolationWorksAfterPageWithoutItLeavesProcess)
{
    HTTPServer server({
        { "/example"_s, { "example"_s } },
        { "/example2"_s, { { { "Content-Type"_s, "text/html"_s }, { "Content-Security-Policy"_s, "upgrade-insecure-requests"_s } }, "example2"_s } },
        { "/webkit"_s, { "webkit"_s } },
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr processPool = adoptNS([WKProcessPool new]);
    RetainPtr session = adoptNS([[_WKAutomationSession alloc] initWithConfiguration:adoptNS([_WKAutomationSessionConfiguration new]).get()]);
    [processPool _setAutomationSession:session.get()];

    RetainPtr configuration = server.httpsProxyConfiguration();
    configuration.get().processPool = processPool.get();
    setFeatureEnabled(configuration.get(), @"SiteIsolationEnabled", false);
    auto [webView, navigationDelegate] = viewAndDelegate(configuration);
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    [navigationDelegate waitForDidFinishNavigation];
    pid_t pid = [webView _webProcessIdentifier];

    RetainPtr<WKWebViewConfiguration> relatedConfiguration = adoptNS([configuration copy]);
    relatedConfiguration.get().preferences = adoptNS([[configuration preferences] copy]).get();
    ALLOW_DEPRECATED_DECLARATIONS_BEGIN
    relatedConfiguration.get()._relatedWebView = webView.get();
    ALLOW_DEPRECATED_DECLARATIONS_END
    auto [relatedWebView, relatedNavigationDelegate] = viewAndDelegate(relatedConfiguration);
    [relatedWebView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    [relatedNavigationDelegate waitForDidFinishNavigation];
    EXPECT_EQ([relatedWebView _webProcessIdentifier], pid);
    enableSiteIsolation([relatedWebView configuration]);

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://webkit.org/webkit"]]];
    [navigationDelegate waitForDidFinishNavigation];
    EXPECT_EQ([webView _webProcessIdentifier], pid);
    [webView _close];

    __block bool terminated = false;
    relatedNavigationDelegate.get().webContentProcessDidTerminate = ^(WKWebView *, _WKProcessTerminationReason) {
        terminated = true;
    };
    __block bool finished = false;
    relatedNavigationDelegate.get().didFinishNavigation = ^(WKWebView *, WKNavigation *) {
        finished = true;
    };
    [relatedWebView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example2"]]];
    EXPECT_TRUE(Util::runFor(&finished, 10_s));
    EXPECT_FALSE(terminated);
    EXPECT_WK_STREQ([relatedWebView stringByEvaluatingJavaScript:@"document.body.textContent"], "example2");
    EXPECT_WK_STREQ([relatedWebView URL].absoluteString, "https://example.com/example2");
    EXPECT_WK_STREQ([relatedWebView _committedURL].absoluteString, "https://example.com/example2");
    EXPECT_EQ([relatedWebView _webProcessIdentifier], pid);
}

TEST(SiteIsolation, PageWithoutSiteIsolationNavigatesCrossSiteInProcessWithSiteIsolationAlreadyOn)
{
    HTTPServer server({
        { "/example"_s, { "example"_s } },
        { "/webkit"_s, { "webkit"_s } },
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr processPool = adoptNS([WKProcessPool new]);
    RetainPtr session = adoptNS([[_WKAutomationSession alloc] initWithConfiguration:adoptNS([_WKAutomationSessionConfiguration new]).get()]);
    [processPool _setAutomationSession:session.get()];

    RetainPtr configuration = server.httpsProxyConfiguration();
    configuration.get().processPool = processPool.get();
    setFeatureEnabled(configuration.get(), @"SiteIsolationEnabled", false);
    auto [webView, navigationDelegate] = viewAndDelegate(configuration);
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"about:blank"]]];
    [navigationDelegate waitForDidFinishNavigation];
    pid_t pid = [webView _webProcessIdentifier];

    RetainPtr<WKWebViewConfiguration> relatedConfiguration = adoptNS([configuration copy]);
    relatedConfiguration.get().preferences = adoptNS([[configuration preferences] copy]).get();
    ALLOW_DEPRECATED_DECLARATIONS_BEGIN
    relatedConfiguration.get()._relatedWebView = webView.get();
    ALLOW_DEPRECATED_DECLARATIONS_END
    auto [relatedWebView, relatedNavigationDelegate] = viewAndDelegate(relatedConfiguration);
    [relatedWebView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"about:blank"]]];
    [relatedNavigationDelegate waitForDidFinishNavigation];
    EXPECT_EQ([relatedWebView _webProcessIdentifier], pid);
    enableSiteIsolation([relatedWebView configuration]);

    __block bool terminated = false;
    navigationDelegate.get().webContentProcessDidTerminate = ^(WKWebView *, _WKProcessTerminationReason) {
        terminated = true;
    };
    __block bool finished = false;
    navigationDelegate.get().didFinishNavigation = ^(WKWebView *, WKNavigation *) {
        finished = true;
    };
    for (NSString *url in @[ @"https://example.com/example", @"https://webkit.org/webkit" ]) {
        finished = false;
        [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:url]]];
        EXPECT_TRUE(Util::runFor(&finished, 10_s));
        ASSERT_FALSE(terminated);
        EXPECT_WK_STREQ([webView stringByEvaluatingJavaScript:@"document.body.textContent"], [url lastPathComponent]);
        ASSERT_FALSE(terminated);
        EXPECT_EQ([webView _webProcessIdentifier], pid);
    }
}

TEST(SiteIsolation, ReuseUncommittedProcessForInitialNavigation)
{
    HTTPServer server({
        { "/example"_s, { "hi"_s } },
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server);
    [webView _launchInitialProcessIfNecessary];
    while (![webView _webProcessIdentifier])
        Util::spinRunLoop();
    auto pidBefore = [webView _webProcessIdentifier];

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    [navigationDelegate waitForDidFinishNavigation];

    EXPECT_EQ(pidBefore, [webView _webProcessIdentifier]);
}

TEST(SiteIsolation, ReuseUncommittedProcessForSameSiteRedirect)
{
    HTTPServer server({
        { "/redirect"_s, { 302, { { "Location"_s, "https://www.example.com/destination"_s } }, "redirecting..."_s } },
        { "/destination"_s, { "hi"_s } },
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server);
    [webView _launchInitialProcessIfNecessary];
    while (![webView _webProcessIdentifier])
        Util::spinRunLoop();
    auto pidBefore = [webView _webProcessIdentifier];

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/redirect"]]];
    [navigationDelegate waitForDidFinishNavigation];

    EXPECT_EQ(pidBefore, [webView _webProcessIdentifier]);
}

TEST(SiteIsolation, ReuseUncommittedProcessForCrossSiteRedirect)
{
    HTTPServer server({
        { "/redirect"_s, { 302, { { "Location"_s, "https://webkit.org/destination"_s } }, "redirecting..."_s } },
        { "/destination"_s, { "hi"_s } },
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server);
    [webView _launchInitialProcessIfNecessary];
    while (![webView _webProcessIdentifier])
        Util::spinRunLoop();
    auto pidBefore = [webView _webProcessIdentifier];

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/redirect"]]];
    [navigationDelegate waitForDidFinishNavigation];

    EXPECT_EQ(pidBefore, [webView _webProcessIdentifier]);
    EXPECT_WK_STREQ(webView.get().URL.absoluteString, @"https://webkit.org/destination");
}

TEST(SiteIsolation, ReuseUncommittedProcessForMultipleRedirects)
{
    HTTPServer server({
        { "/redirect1"_s, { 302, { { "Location"_s, "https://webkit.org/redirect2"_s } }, "redirecting..."_s } },
        { "/redirect2"_s, { 302, { { "Location"_s, "https://apple.com/destination"_s } }, "redirecting..."_s } },
        { "/destination"_s, { "hi"_s } },
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server);
    [webView _launchInitialProcessIfNecessary];
    while (![webView _webProcessIdentifier])
        Util::spinRunLoop();
    auto pidBefore = [webView _webProcessIdentifier];

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/redirect1"]]];
    [navigationDelegate waitForDidFinishNavigation];

    EXPECT_EQ(pidBefore, [webView _webProcessIdentifier]);
    EXPECT_WK_STREQ(webView.get().URL.absoluteString, @"https://apple.com/destination");
}

TEST(SiteIsolation, MainFrameWithTwoIFramesInTheSameProcess)
{
    HTTPServer server({
        { "/example"_s, { "<iframe id='webkit_frame_1' src='https://webkit.org/a'></iframe><iframe id='webkit_frame_2' src='https://webkit.org/b'></iframe>"_s } },
        { "/a"_s, { "<script>alert('donea')</script>"_s } },
        { "/b"_s, { "<script>alert('doneb')</script>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server);

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    NSString* alert1 = [webView _test_waitForAlert];
    NSString* alert2 = [webView _test_waitForAlert];
    if ([alert1 isEqualToString:@"donea"])
        EXPECT_WK_STREQ(alert2, "doneb");
    else if ([alert1 isEqualToString:@"doneb"])
        EXPECT_WK_STREQ(alert2, "donea");
    else
        EXPECT_TRUE(false);

    auto mainFrame = [webView mainFrame];
    EXPECT_EQ(mainFrame.childFrames.count, 2u);
    _WKFrameTreeNode *childFrame = mainFrame.childFrames.firstObject;
    _WKFrameTreeNode *otherChildFrame = mainFrame.childFrames[1];
    pid_t mainFramePid = mainFrame.info._processIdentifier;
    pid_t childFramePid = childFrame.info._processIdentifier;
    pid_t otherChildFramePid = otherChildFrame.info._processIdentifier;
    EXPECT_NE(mainFramePid, 0);
    EXPECT_NE(childFramePid, 0);
    EXPECT_NE(otherChildFramePid, 0);
    EXPECT_EQ(childFramePid, otherChildFramePid);
    EXPECT_NE(mainFramePid, childFramePid);
    EXPECT_WK_STREQ(mainFrame.info.securityOrigin.host, "example.com");
    EXPECT_WK_STREQ(childFrame.info.securityOrigin.host, "webkit.org");
    EXPECT_WK_STREQ(otherChildFrame.info.securityOrigin.host, "webkit.org");
}

TEST(SiteIsolation, NavigationWithIFramesWithSharedProcess)
{
    HTTPServer server({
        { "/1"_s, { "<iframe src='https://domain2.com/2'></iframe>"_s } },
        { "/2"_s, { "hi!"_s } },
        { "/3"_s, { "<iframe src='https://domain4.com/4'></iframe>"_s } },
        { "/4"_s, { "<iframe src='https://domain5.com/5'></iframe>"_s } },
        { "/5"_s, { "hi!"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewWithSharedProcess(server);

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://domain1.com/1"]]];
    [navigationDelegate waitForDidFinishNavigation];
    checkFrameTreesInProcesses(webView.get(), {
        { "https://domain1.com"_s, { { RemoteFrame } } },
        { RemoteFrame, { { "https://domain2.com"_s } } }
    });

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://domain3.com/3"]]];
    [navigationDelegate waitForDidFinishNavigation];
    checkFrameTreesInProcesses(webView.get(), {
        { "https://domain3.com"_s, { { RemoteFrame, { { RemoteFrame } } } } },
        { RemoteFrame, { { "https://domain4.com"_s, { { "https://domain5.com"_s } } } } }
    });

    [webView goBack];
    [navigationDelegate waitForDidFinishNavigation];
    Vector<ExpectedFrameTree> expectedAfterGoBack = {
        { "https://domain1.com"_s, { { RemoteFrame } } },
        { RemoteFrame, { { "https://domain2.com"_s } } }
    };
    // BFCache restore does not fire didFinishLoad in the subframe, so spin
    // until the cross-process tree is fully reconstructed.
    while (!frameTreesMatch(frameTrees(webView.get()).get(), Vector<ExpectedFrameTree> { expectedAfterGoBack }))
        TestWebKitAPI::Util::spinRunLoop();
    checkFrameTreesInProcesses(webView.get(), WTF::move(expectedAfterGoBack));
}

TEST(SiteIsolation, OpenerProcessSharing)
{
    HTTPServer server({
        { "/example"_s, { "<iframe src='https://webkit.org/opener_iframe'></iframe>"_s } },
        { "/opened"_s, { "<iframe src='https://webkit.org/opened_iframe'></iframe>"_s } },
        { "/opener_iframe"_s, { "hello"_s } },
        { "/opened_iframe"_s, { "<script>alert('done')</script>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, delegate] = siteIsolatedViewAndDelegateWithoutSharedProcess(server);

    __block RetainPtr<TestWKWebView> openedWebView;
    __block RetainPtr uiDelegate = adoptNS([TestUIDelegate new]);
    webView.get().UIDelegate = uiDelegate.get();
    uiDelegate.get().createWebViewWithConfiguration = ^(WKWebViewConfiguration *configuration, WKNavigationAction *action, WKWindowFeatures *windowFeatures) {
        openedWebView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectZero configuration:configuration]);
        static RetainPtr openedNavigationDelegate = adoptNS([TestNavigationDelegate new]);
        [openedNavigationDelegate allowAnyTLSCertificate];
        openedWebView.get().navigationDelegate = openedNavigationDelegate.get();
        openedWebView.get().UIDelegate = uiDelegate.get();
        return openedWebView.get();
    };

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    [delegate waitForDidFinishNavigation];
    [webView evaluateJavaScript:@"w = window.open('/opened')" completionHandler:nil];
    EXPECT_WK_STREQ([uiDelegate waitForAlert], "done");

    auto openerMainFrame = [webView mainFrame];
    auto openedMainFrame = [openedWebView mainFrame];
    pid_t openerMainFramePid = openerMainFrame.info._processIdentifier;
    pid_t openedMainFramePid = openedMainFrame.info._processIdentifier;
    pid_t openerIframePid = openerMainFrame.childFrames.firstObject.info._processIdentifier;
    pid_t openedIframePid = openedMainFrame.childFrames.firstObject.info._processIdentifier;

    EXPECT_EQ(openerMainFramePid, openedMainFramePid);
    EXPECT_NE(openerMainFramePid, 0);
    EXPECT_EQ(openerIframePid, openedIframePid);
    EXPECT_NE(openerIframePid, 0);
}

TEST(SiteIsolation, OpenerProcessSharingWithSharedProcess)
{
    HTTPServer server({
        { "/example"_s, { "<iframe src='https://webkit.org/opener_iframe'></iframe>"_s } },
        { "/opened"_s, { "<iframe src='https://webkit.org/opened_iframe'></iframe>"_s } },
        { "/opener_iframe"_s, { "hello"_s } },
        { "/opened_iframe"_s, { "<script>alert('done')</script>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, delegate] = siteIsolatedViewWithSharedProcess(server);

    __block RetainPtr<TestWKWebView> openedWebView;
    __block RetainPtr uiDelegate = adoptNS([TestUIDelegate new]);
    webView.get().UIDelegate = uiDelegate.get();
    uiDelegate.get().createWebViewWithConfiguration = ^(WKWebViewConfiguration *configuration, WKNavigationAction *action, WKWindowFeatures *windowFeatures) {
        openedWebView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectZero configuration:configuration]);
        static RetainPtr openedNavigationDelegate = adoptNS([TestNavigationDelegate new]);
        [openedNavigationDelegate allowAnyTLSCertificate];
        openedWebView.get().navigationDelegate = openedNavigationDelegate.get();
        openedWebView.get().UIDelegate = uiDelegate.get();
        return openedWebView.get();
    };

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    [delegate waitForDidFinishNavigation];
    [webView evaluateJavaScript:@"w = window.open('/opened')" completionHandler:nil];
    EXPECT_WK_STREQ([uiDelegate waitForAlert], "done");

    auto openerMainFrame = [webView mainFrame];
    auto openedMainFrame = [openedWebView mainFrame];
    pid_t openerMainFramePid = openerMainFrame.info._processIdentifier;
    pid_t openedMainFramePid = openedMainFrame.info._processIdentifier;
    pid_t openerIframePid = openerMainFrame.childFrames.firstObject.info._processIdentifier;
    pid_t openedIframePid = openedMainFrame.childFrames.firstObject.info._processIdentifier;

    EXPECT_EQ(openerMainFramePid, openedMainFramePid);
    EXPECT_NE(openerMainFramePid, 0);
    EXPECT_EQ(openerIframePid, openedIframePid);
    EXPECT_NE(openerIframePid, 0);
}

} // namespace TestWebKitAPI

#if PLATFORM(MAC)
namespace TestWebKitAPI {

TEST(SiteIsolation, ProcessDisplayNames)
{
    HTTPServer server({
        { "/example"_s, { "<iframe id='webkit_frame' src='https://apple.com/apple'></iframe>"_s } },
        { "/apple"_s, { "<script></script>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr navigationDelegate = adoptNS([TestNavigationDelegate new]);
    [navigationDelegate allowAnyTLSCertificate];
    RetainPtr storeConfiguration = adoptNS([_WKWebsiteDataStoreConfiguration new]);
    [storeConfiguration setHTTPSProxy:[NSURL URLWithString:[NSString stringWithFormat:@"https://127.0.0.1:%d/", server.port()]]];
    RetainPtr viewConfiguration = adoptNS([WKWebViewConfiguration new]);
    [viewConfiguration setWebsiteDataStore:adoptNS([[WKWebsiteDataStore alloc] _initWithConfiguration:storeConfiguration.get()]).get()];
    enableSiteIsolation(viewConfiguration.get());
    RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:CGRectZero configuration:viewConfiguration.get()]);
    webView.get().navigationDelegate = navigationDelegate.get();

    __block bool done { false };
    [webView.get().configuration.websiteDataStore removeDataOfTypes:WKWebsiteDataStore.allWebsiteDataTypes modifiedSince:NSDate.distantPast completionHandler:^{
        done = true;
    }];
    Util::run(&done);

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    [navigationDelegate waitForDidFinishNavigation];
    pid_t mainFramePID { 0 };
    pid_t iframePID { 0 };
    auto trees = frameTrees(webView.get());
    EXPECT_EQ([trees count], 2u);
    for (_WKFrameTreeNode *tree in trees.get()) {
        if (tree.info._isLocalFrame)
            mainFramePID = tree.info._processIdentifier;
        else if (tree.childFrames.count)
            iframePID = tree.childFrames[0].info._processIdentifier;
    }
    EXPECT_NE(mainFramePID, iframePID);
    EXPECT_NE(mainFramePID, 0);
    EXPECT_NE(iframePID, 0);

    done = false;
    WKProcessPool *pool = webView.get().configuration.processPool;
    [pool _getActivePagesOriginsInWebProcessForTesting:mainFramePID completionHandler:^(NSArray<NSString *> *result) {
        EXPECT_EQ(result.count, 1u);
        EXPECT_WK_STREQ(result[0], "https://example.com");
        done = true;
    }];
    Util::run(&done);

    done = false;
    [pool _getActivePagesOriginsInWebProcessForTesting:iframePID completionHandler:^(NSArray<NSString *> *result) {
        EXPECT_EQ(result.count, 1u);
        EXPECT_WK_STREQ(result[0], "https://apple.com");
        done = true;
    }];
    Util::run(&done);
}

} // namespace TestWebKitAPI
#endif

namespace TestWebKitAPI {

TEST(SiteIsolation, NavigateToUnrelatedDomainDoesNotShareBCGWithSuspendedPage)
{
    HTTPServer server({
        { "/a"_s, { "<iframe src='https://b.com/b'></iframe>"_s } },
        { "/b"_s, { "hi"_s } },
        { "/c"_s, { "hi"_s } },
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server);

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://a.com/a"]]];
    [navigationDelegate waitForDidFinishNavigation];
    while (![webView mainFrame].childFrames.count)
        Util::spinRunLoop();
    EXPECT_WK_STREQ([webView mainFrame].info.securityOrigin.host, "a.com");
    _WKFrameTreeNode *bFrameForA = [webView mainFrame].childFrames.firstObject;
    EXPECT_WK_STREQ(bFrameForA.info.securityOrigin.host, "b.com");
    pid_t bProcessForA = bFrameForA.info._processIdentifier;
    EXPECT_NE(bProcessForA, 0);

    [webView evaluateJavaScript:@"window.location = 'https://c.com/c'" completionHandler:nil];
    [navigationDelegate waitForDidFinishNavigation];
    EXPECT_WK_STREQ([webView mainFrame].info.securityOrigin.host, "c.com");

    // a.com's iframe process stays alive in the back/forward cache, but c.com is in a fresh group, so it is a lone
    // tree not linked to that suspended process.
    EXPECT_TRUE(processStillRunning(bProcessForA));
    checkFrameTreesInProcesses(webView.get(), {
        { "https://c.com"_s }
    });
}

TEST(SiteIsolation, CancelProvisionalLoadWithSharedProcess)
{
    HTTPServer server({
        { "/main"_s, {
            "<iframe id='testiframe' src='https://example.com/respond_quickly'></iframe>"
            "<iframe src='https://example.com/respond_quickly'></iframe>"_s
        } },
        { "/respond_quickly"_s, { "hi"_s } },
        { "/never_respond"_s, { HTTPResponse::Behavior::NeverSendResponse } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewWithSharedProcess(server);
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://webkit.org/main"]]];
    [navigationDelegate waitForDidFinishNavigation];
    checkFrameTreesInProcesses(webView.get(), {
        { "https://webkit.org"_s,
            { { RemoteFrame }, { RemoteFrame } }
        }, { RemoteFrame,
            { { "https://example.com"_s }, { "https://example.com"_s } }
        },
    });
    auto sharedProcessPID = findFramePID(frameTrees(webView.get()).get(), FrameType::Remote);

    [webView evaluateJavaScript:@"i = document.getElementById('testiframe'); i.addEventListener('load', () => { alert('iframe loaded') }); i.src = 'https://apple.com/never_respond'; setTimeout(()=>{ i.src = 'https://apple.com/respond_quickly' }, Math.random() * 100)" completionHandler:nil];
    EXPECT_WK_STREQ([webView _test_waitForAlert], "iframe loaded");

    checkFrameTreesInProcesses(webView.get(), {
        { "https://webkit.org"_s,
            { { RemoteFrame }, { RemoteFrame } }
        }, { RemoteFrame,
            { { "https://apple.com"_s }, { "https://example.com"_s } }
        },
    });
    EXPECT_EQ(sharedProcessPID, findFramePID(frameTrees(webView.get()).get(), FrameType::Remote));
}

TEST(SiteIsolation, ProtocolProcessSeparation)
{
    HTTPServer secureServer({
        { "/subdomain"_s, { "hi"_s } },
        { "/no_subdomain"_s, { "hi"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    HTTPServer plaintextServer({
        { "http://a.com/"_s, {
            "<iframe src='https://a.com/no_subdomain'></iframe>"
            "<iframe src='https://subdomain.a.com/subdomain'></iframe>"_s
        } }
    });

    RetainPtr navigationDelegate = adoptNS([TestNavigationDelegate new]);
    [navigationDelegate allowAnyTLSCertificate];
    RetainPtr storeConfiguration = adoptNS([[_WKWebsiteDataStoreConfiguration alloc] initNonPersistentConfiguration]);
    [storeConfiguration setHTTPSProxy:[NSURL URLWithString:[NSString stringWithFormat:@"https://127.0.0.1:%d/", secureServer.port()]]];
    [storeConfiguration setHTTPProxy:[NSURL URLWithString:[NSString stringWithFormat:@"https://127.0.0.1:%d/", plaintextServer.port()]]];
    RetainPtr viewConfiguration = adoptNS([WKWebViewConfiguration new]);
    [viewConfiguration setWebsiteDataStore:adoptNS([[WKWebsiteDataStore alloc] _initWithConfiguration:storeConfiguration.get()]).get()];
    enableSiteIsolation(viewConfiguration.get());
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectZero configuration:viewConfiguration.get()]);
    webView.get().navigationDelegate = navigationDelegate.get();

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"http://a.com/"]]];
    [navigationDelegate waitForDidFinishNavigation];

    checkFrameTreesInProcesses(webView.get(), {
        { "http://a.com"_s,
            { { RemoteFrame }, { RemoteFrame } }
        }, { RemoteFrame,
            { { "https://subdomain.a.com"_s }, { "https://a.com"_s } }
        },
    });
}

TEST(SiteIsolation, RecoverFromCrash)
{
    HTTPServer server({
        { "/crash"_s, { "<script>window.internals.terminateWebContentProcess()</script>"_s } },
        { "/dontcrash"_s, { "hi"_s } },
        { "/iframecrash"_s, { "<iframe src='https://webkit.org/crash'></iframe>"_s } },
        { "/iframedontcrash"_s, { "<iframe src='https://webkit.org/dontcrash'></iframe>"_s } },
    }, HTTPServer::Protocol::HttpsProxy);

    WKWebViewConfiguration *configuration = [WKWebViewConfiguration _test_configurationWithTestPlugInClassName:@"WebProcessPlugInWithInternals" configureJSCForTesting:YES];
    RetainPtr storeConfiguration = adoptNS([[_WKWebsiteDataStoreConfiguration alloc] initNonPersistentConfiguration]);
    [storeConfiguration setHTTPSProxy:[NSURL URLWithString:[NSString stringWithFormat:@"https://127.0.0.1:%d/", server.port()]]];
    [configuration setWebsiteDataStore:adoptNS([[WKWebsiteDataStore alloc] _initWithConfiguration:storeConfiguration.get()]).get()];
    enableSiteIsolation(configuration);

    RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:CGRectZero configuration:configuration]);
    RetainPtr navigationDelegate = adoptNS([TestNavigationDelegate new]);
    [navigationDelegate allowAnyTLSCertificate];
    [webView setNavigationDelegate:navigationDelegate.get()];
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/crash"]]];
    [navigationDelegate waitForWebContentProcessDidTerminate];
    [webView reload];
    [navigationDelegate waitForWebContentProcessDidTerminate];
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/dontcrash"]]];
    [navigationDelegate waitForDidFinishNavigation];
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/iframecrash"]]];
    [navigationDelegate waitForDidFinishNavigation];
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/iframedontcrash"]]];
    [navigationDelegate waitForDidFinishNavigation];
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/dontcrash"]]];
    [navigationDelegate waitForDidFinishNavigation];
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://webkit.org/dontcrash"]]];
    [navigationDelegate waitForDidFinishNavigation];
}

TEST(SiteIsolation, ProcessReuse)
{
    HTTPServer server({
        { "/example"_s, { "<iframe src='https://webkit.org/iframe' id='onlyiframe'></iframe>"_s } },
        { "/iframe"_s, { "hi"_s } },
        { "/iframe_with_alert"_s, { "<script>alert('loaded')</script>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr processPoolConfiguration = adoptNS([[_WKProcessPoolConfiguration alloc] init]);
    processPoolConfiguration.get().usesWebProcessCache = YES;
    // The test is about WebProcessCache-driven process reuse; turning off
    // BFCache keeps cached WebPages from inflating countWebPages and
    // confusing the reuse assertions.
    processPoolConfiguration.get().pageCacheEnabled = NO;
    RetainPtr processPool = adoptNS([[WKProcessPool alloc] _initWithConfiguration:processPoolConfiguration.get()]);
    RetainPtr webViewConfiguration = server.httpsProxyConfiguration();
    [webViewConfiguration setProcessPool:processPool.get()];

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(webViewConfiguration.get());
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    [navigationDelegate waitForDidFinishNavigation];

    [webView objectByEvaluatingJavaScript:@"var frame = document.getElementById('onlyiframe'); frame.parentNode.removeChild(frame);1"];
    [webView evaluateJavaScript:@"var iframe = document.createElement('iframe');iframe.src = 'https://webkit.org/iframe_with_alert';document.body.appendChild(iframe)" completionHandler:nil];
    EXPECT_WK_STREQ([webView _test_waitForAlert], "loaded");

    EXPECT_EQ(countWebPages(webView), 2u);
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.org/example"]]];
    [navigationDelegate waitForDidFinishNavigation];
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://webkit.org/example"]]];
    [navigationDelegate waitForDidFinishNavigation];
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://apple.com/example"]]];
    [navigationDelegate waitForDidFinishNavigation];
    EXPECT_EQ(countWebPages(webView), 2u);
}

TEST(SiteIsolation, ClosePageFromPresentationUpdateCompletedByIframeCommit)
{
    HTTPServer server({
        { "/example"_s, { "<iframe src='https://webkit.org/iframe'></iframe>"_s } },
        { "/iframe"_s, { "hi"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr<TestWKWebView> webView;
    RetainPtr<TestNavigationDelegate> navigationDelegate;
    std::tie(webView, navigationDelegate) = siteIsolatedViewAndDelegate(server);
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    [navigationDelegate waitForDidFinishNavigation];
    [webView waitForNextPresentationUpdate];

    // Keep the iframe's process busy so that its commit is the one that completes the presentation update.
    [webView evaluateJavaScript:@"const start = Date.now(); while (Date.now() - start < 500) { }" inFrame:[webView firstChildFrame] completionHandler:nil];

    __block bool closed = false;
    [webView _doAfterNextPresentationUpdate:^{
        [webView _close];
        closed = true;
    }];
    Util::run(&closed);
}

TEST(SiteIsolation, ProcessTerminationReason)
{
    HTTPServer server({
        { "/example"_s, { "<iframe id='onlyiframe' src='https://webkit.org/iframe'></iframe>"_s } },
        { "/iframe"_s, { "hi"_s } },
        { "/iframe2"_s, { "hi"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr configuration = server.httpsProxyConfiguration();
    RetainPtr navigationDelegate = adoptNS([NavigationDelegateAllowingAllTLS new]);
    enableSiteIsolation(configuration.get());
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configuration.get()]);
    webView.get().navigationDelegate = navigationDelegate.get();

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    [navigationDelegate waitForDidFinishNavigation];
    EXPECT_EQ(server.totalRequests(), 2u);

    kill([webView firstChildFrame]._processIdentifier, 9);
    [navigationDelegate waitForDidFinishNavigation];
    EXPECT_EQ(server.totalRequests(), 4u);

    [webView evaluateJavaScript:@"onlyiframe.src='https://webkit.org/iframe2'" completionHandler:nil];
    while (server.totalRequests() < 5u)
        Util::spinRunLoop();

    // The iframe crash used up the page's reload attempt, so a subsequent main frame crash does not reload.
    pid_t mainFrameProcess = [webView mainFrame].info._processIdentifier;
    kill(mainFrameProcess, SIGKILL);
    EXPECT_TRUE(waitForProcessExitWithoutSpinningRunLoop(mainFrameProcess));
    EXPECT_TRUE([[webView configuration].processPool _detectAndHandleTerminationForTesting:mainFrameProcess]);
    EXPECT_FALSE([webView isLoading]);
    EXPECT_EQ(server.totalRequests(), 5u);
}

TEST(SiteIsolation, MainFrameCrashDuringSameProcessLoadReloads)
{
    unsigned exampleRequests { 0 };
    bool receivedDelayedRequest { false };
    HTTPServer server(HTTPServer::UseCoroutines::Yes, [&](Connection connection) -> ConnectionTask {
        while (1) {
            auto request = co_await connection.awaitableReceiveHTTPRequest();
            auto path = HTTPServer::parsePath(request);
            if (path == "/example"_s) {
                ++exampleRequests;
                co_await connection.awaitableSend(HTTPResponse("example"_s).serialize());
                continue;
            }
            if (path == "/delayed"_s) {
                // Never answered, so the main frame load stays provisional.
                receivedDelayedRequest = true;
                continue;
            }
        }
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr configuration = server.httpsProxyConfiguration();
    RetainPtr navigationDelegate = adoptNS([NavigationDelegateAllowingAllTLS new]);
    enableSiteIsolation(configuration.get());
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configuration.get()]);
    webView.get().navigationDelegate = navigationDelegate.get();

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    [navigationDelegate waitForDidFinishNavigation];
    EXPECT_EQ(exampleRequests, 1u);

    // A same-site navigation stays in the main frame process.
    [webView evaluateJavaScript:@"location.href = 'https://example.com/delayed'" completionHandler:nil];
    while (!receivedDelayedRequest)
        Util::spinRunLoop();
    EXPECT_FALSE([webView _provisionalWebProcessIdentifier]);

    // The delegate doesn't handle the crash, so WebKit reloads the page.
    kill([webView _webProcessIdentifier], SIGKILL);
    EXPECT_TRUE(Util::waitFor([&] {
        return exampleRequests == 2;
    }));
}

TEST(SiteIsolation, RemoteProcessTerminationAfterDisablingSiteIsolation)
{
    HTTPServer server({
        { "/example"_s, { "<iframe src='https://webkit.org/iframe'></iframe>"_s } },
        { "/iframe"_s, { "hi"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr configuration = server.httpsProxyConfiguration();
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(configuration);

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    [navigationDelegate waitForDidFinishNavigation];

    pid_t iframePID = [webView firstChildFrame]._processIdentifier;
    EXPECT_NE(iframePID, 0);
    EXPECT_NE(iframePID, [webView mainFrame].info._processIdentifier);

    // The remote page for the iframe process outlives the preference change, so its
    // termination must not try to broadcast FrameTreeSyncData.
    setFeatureEnabled(configuration, @"SiteIsolationEnabled", false);

    kill(iframePID, 9);
    while (processStillRunning(iframePID))
        Util::spinRunLoop();

    EXPECT_WK_STREQ([webView stringByEvaluatingJavaScript:@"location.host"], "example.com");
}

TEST(SiteIsolation, SiblingIframeKeepsTopOriginAfterOtherIframeCrash)
{
    HTTPServer server({
        { "/example"_s, { "<!DOCTYPE html><iframe src='https://webkit.org/webkit'></iframe><iframe src='https://apple.com/apple'></iframe>"_s } },
        { "/webkit"_s, { "webkit"_s } },
        { "/apple"_s, { "apple"_s } },
    }, HTTPServer::Protocol::HttpsProxy);
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegateWithoutSharedProcess(server);
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    [navigationDelegate waitForDidFinishNavigation];

    RetainPtr<NSArray<_WKFrameTreeNode *>> childFrames = [webView mainFrame].childFrames;
    ASSERT_EQ([childFrames count], 2u);
    RetainPtr<WKFrameInfo> webKitFrame = [childFrames objectAtIndex:0].info;
    RetainPtr<WKFrameInfo> appleFrame = [childFrames objectAtIndex:1].info;
    EXPECT_WK_STREQ([appleFrame securityOrigin].host, "apple.com");

    // Location caches its ancestor origins, so look at them from a new document each time.
    NSString *ancestorState = @"(() => {"
        "    const frame = document.createElement('iframe');"
        "    document.body.appendChild(frame);"
        "    return JSON.stringify([Array.from(frame.contentWindow.location.ancestorOrigins), frame.contentWindow.isSecureContext]);"
        "})()";
    EXPECT_WK_STREQ([webView objectByEvaluatingJavaScript:ancestorState inFrame:appleFrame.get()], "[[\"https://apple.com\",\"https://example.com\"],true]");

    pid_t webKitProcess = [webKitFrame _processIdentifier];
    EXPECT_NE(webKitProcess, [appleFrame _processIdentifier]);
    kill(webKitProcess, SIGKILL);
    EXPECT_EQ([navigationDelegate waitForWebContentProcessDidTerminate], _WKProcessTerminationReasonCrash);

    EXPECT_WK_STREQ([webView objectByEvaluatingJavaScript:ancestorState inFrame:appleFrame.get()], "[[\"https://apple.com\",\"https://example.com\"],true]");
}

TEST(SiteIsolation, NestedIframeRemovedWhenParentIframeProcessCrashes)
{
    HTTPServer server({
        { "/example"_s, { "<!DOCTYPE html><iframe src='https://webkit.org/webkit'></iframe>"_s } },
        { "/webkit"_s, { "<!DOCTYPE html><iframe src='https://apple.com/apple'></iframe>"_s } },
        { "/apple"_s, { "apple"_s } },
    }, HTTPServer::Protocol::HttpsProxy);
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegateWithoutSharedProcess(server);
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    [navigationDelegate waitForDidFinishNavigation];

    checkFrameTreesInProcesses(webView.get(), {
        { "https://example.com"_s,
            { { RemoteFrame, { { RemoteFrame } } } }
        }, { RemoteFrame,
            { { "https://webkit.org"_s, { { RemoteFrame } } } }
        }, { RemoteFrame,
            { { RemoteFrame, { { "https://apple.com"_s } } } }
        },
    });
    _WKFrameTreeNode *webKitFrame = [webView mainFrame].childFrames.firstObject;
    pid_t webKitProcess = webKitFrame.info._processIdentifier;
    pid_t appleProcess = webKitFrame.childFrames.firstObject.info._processIdentifier;
    EXPECT_NE(webKitProcess, appleProcess);

    kill(webKitProcess, SIGKILL);
    EXPECT_TRUE(Util::waitFor([&] {
        return !processStillRunning(appleProcess);
    }));
    checkFrameTreesInProcesses(webView.get(), {
        { "https://example.com"_s,
            { { RemoteFrame } }
        },
    });
}

} // namespace TestWebKitAPI

#if defined(NDEBUG) && PLATFORM(MAC)
namespace TestWebKitAPI {

TEST(SiteIsolation, UnresponsiveProcessKeydown)
{
    HTTPServer server({
        { "/parent"_s, { "<!DOCTYPE html><body onload='iframe1.focus()'><div contenteditable style='width: 100px; height: 100px; border: solid 1px blue;'></div><iframe id='iframe1' src='https://webkit.org/unresponsive-page'></iframe></body>"_s } },
        { "/unresponsive-page"_s, { "<!DOCTYPE html><html><body onload='window.addEventListener(`keydown`, () => { while (true) { } });'>unresponsive</body></html>"_s } },
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr configuration = server.httpsProxyConfiguration();
    RetainPtr navigationDelegate = adoptNS([NavigationDelegateWithUnresponsiveCallback new]);
    enableSiteIsolation(configuration.get());
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configuration.get()]);
    webView.get().navigationDelegate = navigationDelegate.get();

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/parent"]]];
    [navigationDelegate waitForDidFinishNavigation];
    EXPECT_NE([webView mainFrame].info._processIdentifier, [webView firstChildFrame]._processIdentifier);

    [webView objectByEvaluatingJavaScript:@"iframe1.focus()" inFrame:[webView mainFrame].info];
    [webView typeCharacter:' '];

    EXPECT_TRUE(Util::waitFor([&] {
        return navigationDelegate.get().didBecomeUnresponsive;
    }));

    [webView sendClicksAtPoint:NSMakePoint(50, 50) numberOfClicks:1];

    Util::runFor(1_s);

    EXPECT_TRUE(navigationDelegate.get().didBecomeUnresponsive);
    EXPECT_FALSE(navigationDelegate.get().didBecomeResponsive);
}

TEST(SiteIsolation, ResponsiveProcessAfterMousedown)
{
    HTTPServer server({
        { "/parent"_s, { "<!DOCTYPE html><body><iframe src='https://webkit.org/unresponsive-page'></iframe></body>"_s } },
        { "/unresponsive-page"_s, { "<!DOCTYPE html><html><body>unresponsive</body></html>"_s } },
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr configuration = server.httpsProxyConfiguration();
    RetainPtr navigationDelegate = adoptNS([NavigationDelegateWithUnresponsiveCallback new]);
    enableSiteIsolation(configuration.get());
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configuration.get()]);
    webView.get().navigationDelegate = navigationDelegate.get();

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/parent"]]];
    [navigationDelegate waitForDidFinishNavigation];
    EXPECT_NE([webView mainFrame].info._processIdentifier, [webView firstChildFrame]._processIdentifier);

    CGPoint eventLocationInWindow = [webView convertPoint:CGPointMake(50, 50) toView:nil];
    [webView sendClicksAtPoint:eventLocationInWindow numberOfClicks:1];
    Util::runFor(4_s);

    EXPECT_FALSE(navigationDelegate.get().didBecomeUnresponsive);
}

TEST(SiteIsolation, UnresponsiveProcessMousedown)
{
    HTTPServer server({
        { "/parent"_s, { "<!DOCTYPE html><head><style>iframe { width: 100px; height: 100px; }</style></head><body><iframe src='https://webkit.org/unresponsive-page'></iframe><br><iframe id='iframe1' src='https://w3.org/eventually-responsive-page'></iframe></body>"_s } },
        { "/unresponsive-page"_s, { "<!DOCTYPE html><html><body onload='window.addEventListener(`mousedown`, () => { while (true) { } });'>unresponsive</body></html>"_s } },
        { "/eventually-responsive-page"_s, { "<!DOCTYPE html><html><body>eventually responsive<script>addEventListener(`keydown`, () => { const start = performance.now(); while (start + 3500 > performance.now()) { }; document.body.textContent = `responsive now`; });</script></body></html>"_s } },
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr configuration = server.httpsProxyConfiguration();
    RetainPtr navigationDelegate = adoptNS([NavigationDelegateWithUnresponsiveCallback new]);

    // The two iframes must be in different processes for this test to distinguish a hung process
    // from one that recovered, so keep w3.org out of the shared process.
    navigationDelegate.get().decidePolicyForNavigationActionWithPreferences = ^(WKNavigationAction *navigationAction, WKWebpagePreferences *preferences, void (^decisionHandler)(WKNavigationActionPolicy, WKWebpagePreferences *)) {
        if ([navigationAction.request.URL.host isEqualToString:@"w3.org"])
            preferences._prefersIsolatedProcess = YES;
        decisionHandler(WKNavigationActionPolicyAllow, preferences);
    };

    enableSiteIsolation(configuration.get());
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configuration.get()]);
    webView.get().navigationDelegate = navigationDelegate.get();

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/parent"]]];
    [navigationDelegate waitForDidFinishNavigation];
    EXPECT_NE([webView mainFrame].info._processIdentifier, [webView firstChildFrame]._processIdentifier);
    EXPECT_NE([webView firstChildFrame]._processIdentifier, [webView secondChildFrame]._processIdentifier);

    [webView objectByEvaluatingJavaScript:@"iframe1.focus()" inFrame:[webView mainFrame].info];
    [webView typeCharacter:' '];

    [webView sendClicksAtPoint:[webView convertPoint:CGPointMake(50, 50) toView:nil] numberOfClicks:1];
    Util::runFor(4_s);

    EXPECT_TRUE(navigationDelegate.get().didBecomeUnresponsive);
    EXPECT_FALSE(navigationDelegate.get().didBecomeResponsive);
}

TEST(SiteIsolation, UnresponsiveProcessDies)
{
    HTTPServer server({
        { "/parent"_s, { "<!DOCTYPE html><body><iframe src='https://webkit.org/unresponsive-page'></iframe></body>"_s } },
        { "/unresponsive-page"_s, { "<!DOCTYPE html><html><body onload='window.addEventListener(`mousedown`, () => { while (true) { } });'>unresponsive</body></html>"_s } },
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr configuration = server.httpsProxyConfiguration();
    RetainPtr navigationDelegate = adoptNS([NavigationDelegateWithUnresponsiveCallback new]);
    enableSiteIsolation(configuration.get());
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configuration.get()]);
    webView.get().navigationDelegate = navigationDelegate.get();

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/parent"]]];
    [navigationDelegate waitForDidFinishNavigation];
    pid_t childFramePID = [webView firstChildFrame]._processIdentifier;
    EXPECT_NE([webView mainFrame].info._processIdentifier, childFramePID);

    [webView sendClicksAtPoint:[webView convertPoint:CGPointMake(50, 50) toView:nil] numberOfClicks:1];
    EXPECT_TRUE(Util::waitFor([&] {
        return navigationDelegate.get().didBecomeUnresponsive;
    }));

    kill(childFramePID, 9);
    EXPECT_TRUE(Util::waitFor([&] {
        return navigationDelegate.get().didBecomeResponsive;
    }));
}

static bool waitForMainFrameMouseDown(TestWKWebView *webView, unsigned maxAttempts)
{
    for (unsigned i = 0; i < maxAttempts; ++i) {
        if ([[webView objectByEvaluatingJavaScript:@"window.mouseDownCount"] intValue] > 0)
            return true;
        Util::runFor(100_ms);
    }
    return false;
}

static constexpr auto mainFrameWithUnresponsiveSubframeHTML = "<!DOCTYPE html><head><style>iframe { width: 100px; height: 100px; }</style></head>"
    "<body style='height: 500px'><iframe src='https://webkit.org/unresponsive-page'></iframe>"
    "<script>window.mouseDownCount = 0; addEventListener('mousedown', () => { window.mouseDownCount++; });</script></body>"_s;

TEST(SiteIsolation, MouseEventsAfterHoveringOverUnresponsiveSubframe)
{
    HTTPServer server({
        { "/parent"_s, { mainFrameWithUnresponsiveSubframeHTML } },
        { "/unresponsive-page"_s, { "<!DOCTYPE html><html><body onload='window.addEventListener(`mousemove`, () => { while (true) { } });'>unresponsive</body></html>"_s } },
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr configuration = server.httpsProxyConfiguration();
    RetainPtr navigationDelegate = adoptNS([NavigationDelegateWithUnresponsiveCallback new]);
    enableSiteIsolation(configuration.get());
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configuration.get()]);
    webView.get().navigationDelegate = navigationDelegate.get();

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/parent"]]];
    [navigationDelegate waitForDidFinishNavigation];
    EXPECT_NE([webView mainFrame].info._processIdentifier, [webView firstChildFrame]._processIdentifier);

    CGPoint insideSubframe = [webView convertPoint:CGPointMake(50, 50) toView:nil];
    [webView mouseEnterAtPoint:insideSubframe];
    [webView mouseMoveToPoint:insideSubframe withFlags:0];

    // The subframe process never replies to the mouse move, but that shouldn't block mouse events for the main frame forever.
    CGPoint outsideSubframe = [webView convertPoint:CGPointMake(400, 400) toView:nil];
    [webView mouseMoveToPoint:outsideSubframe withFlags:0];
    [webView mouseDownAtPoint:outsideSubframe simulatePressure:NO];
    [webView mouseUpAtPoint:outsideSubframe];

    EXPECT_TRUE(waitForMainFrameMouseDown(webView.get(), 100));
}

TEST(SiteIsolation, MouseEventsAfterUnresponsiveSubframeProcessIsTerminated)
{
    HTTPServer server({
        { "/parent"_s, { mainFrameWithUnresponsiveSubframeHTML } },
        { "/unresponsive-page"_s, { "<!DOCTYPE html><html><body onload='window.addEventListener(`mousedown`, () => { while (true) { } });'>unresponsive</body></html>"_s } },
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr configuration = server.httpsProxyConfiguration();
    RetainPtr navigationDelegate = adoptNS([NavigationDelegateWithUnresponsiveCallback new]);
    enableSiteIsolation(configuration.get());
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configuration.get()]);
    webView.get().navigationDelegate = navigationDelegate.get();

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/parent"]]];
    [navigationDelegate waitForDidFinishNavigation];
    pid_t childFramePID = [webView firstChildFrame]._processIdentifier;
    EXPECT_NE([webView mainFrame].info._processIdentifier, childFramePID);

    [webView sendClicksAtPoint:[webView convertPoint:CGPointMake(50, 50) toView:nil] numberOfClicks:1];
    Util::runFor(500_ms);
    kill(childFramePID, 9);

    // Mouse events should resume as soon as the process goes away, well before the subframe mouse event timeout.
    CGPoint outsideSubframe = [webView convertPoint:CGPointMake(400, 400) toView:nil];
    [webView mouseMoveToPoint:outsideSubframe withFlags:0];
    [webView mouseDownAtPoint:outsideSubframe simulatePressure:NO];
    [webView mouseUpAtPoint:outsideSubframe];

    EXPECT_TRUE(waitForMainFrameMouseDown(webView.get(), 20));
}

} // namespace TestWebKitAPI

#if ENABLE(REMOTE_INSPECTOR)
namespace TestWebKitAPI {

static NSString *inspectorProtocolMessage(NSInteger identifier, NSString *method, NSDictionary *params)
{
    NSData *data = [NSJSONSerialization dataWithJSONObject:@{ @"id": @(identifier), @"method": method, @"params": params ?: @{ } } options:0 error:nil];
    return [[[NSString alloc] initWithData:data encoding:NSUTF8StringEncoding] autorelease];
}

static NSString *sendInspectorMessageAutomationCommand(NSInteger identifier, NSString *browsingContextHandle, NSString *message)
{
    NSData *data = [NSJSONSerialization dataWithJSONObject:@{
        @"id": @(identifier),
        @"method": @"Automation.sendInspectorMessage",
        @"params": @{ @"browsingContextHandle": browsingContextHandle, @"message": message },
    } options:0 error:nil];
    return [[[NSString alloc] initWithData:data encoding:NSUTF8StringEncoding] autorelease];
}

static NSDictionary *parsedJSONDictionary(NSString *string)
{
    if (!string)
        return nil;
    NSDictionary *object = [NSJSONSerialization JSONObjectWithData:[string dataUsingEncoding:NSUTF8StringEncoding] options:0 error:nil];
    return [object isKindOfClass:NSDictionary.class] ? object : nil;
}

using InspectorMessageBlock = void (^)(NSDictionary *);

using InspectorMessagePredicateBlock = BOOL (^)(NSDictionary *);

// Inspector protocol traffic reaches the automation session wrapped in Automation.receiveInspectorMessage events.
static void forEachInspectorMessageReceivedByAutomationSession(NSArray<NSString *> *capturedMessages, InspectorMessageBlock block)
{
    for (NSString *rawMessage in capturedMessages) {
        NSDictionary *event = parsedJSONDictionary(rawMessage);
        if (![event[@"method"] isEqualToString:@"Automation.receiveInspectorMessage"])
            continue;
        if (NSDictionary *message = parsedJSONDictionary(event[@"params"][@"message"]))
            block(message);
    }
}

static bool automationSessionReceivedInspectorReply(NSArray<NSString *> *capturedMessages, NSInteger identifier)
{
    __block bool received = false;
    forEachInspectorMessageReceivedByAutomationSession(capturedMessages, ^(NSDictionary *message) {
        if ([message[@"id"] isEqualToNumber:@(identifier)])
            received = true;
    });
    return received;
}

// Replies and events from an inspector target come back wrapped in Target.dispatchMessageFromTarget events.
static bool automationSessionReceivedMessageFromTarget(NSArray<NSString *> *capturedMessages, InspectorMessagePredicateBlock predicate)
{
    __block bool received = false;
    forEachInspectorMessageReceivedByAutomationSession(capturedMessages, ^(NSDictionary *message) {
        if (![message[@"method"] isEqualToString:@"Target.dispatchMessageFromTarget"])
            return;
        NSDictionary *targetMessage = parsedJSONDictionary(message[@"params"][@"message"]);
        if (targetMessage && predicate(targetMessage))
            received = true;
    });
    return received;
}

static bool automationSessionReceivedReplyFromTarget(NSArray<NSString *> *capturedMessages, NSInteger identifier)
{
    return automationSessionReceivedMessageFromTarget(capturedMessages, ^BOOL(NSDictionary *message) {
        return [message[@"id"] isEqualToNumber:@(identifier)];
    });
}

struct DebuggerPauseTestFixture {
    RetainPtr<TestWKWebView> webView;
    RetainPtr<WKProcessPool> processPool;
    RetainPtr<_WKAutomationSession> session;
    RetainPtr<DebuggerPauseTestAutomationSessionDelegate> sessionDelegate;
    RetainPtr<NSString> browsingContextHandle;
    RetainPtr<NSMutableArray<NSString *>> capturedMessages;

    DebuggerPauseTestFixture() = default;
    DebuggerPauseTestFixture(DebuggerPauseTestFixture&&) = default;
    DebuggerPauseTestFixture& operator=(DebuggerPauseTestFixture&&) = default;
    DebuggerPauseTestFixture(const DebuggerPauseTestFixture&) = delete;
    DebuggerPauseTestFixture& operator=(const DebuggerPauseTestFixture&) = delete;

    ~DebuggerPauseTestFixture()
    {
        [session _setMessageToFrontendHandlerForTesting:nil];
        [processPool _setAutomationSession:nil];
    }

    void dispatchInspectorMessage(NSInteger identifier, NSString *message)
    {
        [session _dispatchMessageFromRemoteForTesting:sendInspectorMessageAutomationCommand(identifier, browsingContextHandle.get(), message)];
    }

    void dispatchInspectorMessageToTarget(NSInteger identifier, NSString *targetID, NSString *message)
    {
        dispatchInspectorMessage(identifier, inspectorProtocolMessage(identifier, @"Target.sendMessageToTarget", @{ @"targetId": targetID, @"message": message }));
    }
};

static NSArray<NSString *> *frameTargetIdentifiers(NSArray<NSString *> *capturedMessages)
{
    RetainPtr result = adoptNS([NSMutableArray new]);
    forEachInspectorMessageReceivedByAutomationSession(capturedMessages, ^(NSDictionary *message) {
        if (![message[@"method"] isEqualToString:@"Target.targetCreated"])
            return;
        NSDictionary *targetInfo = message[@"params"][@"targetInfo"];
        if ([targetInfo[@"type"] isEqualToString:@"frame"])
            [result addObject:(NSString *)targetInfo[@"targetId"]];
    });
    return result.autorelease();
}

static NSString *pageTargetIdentifier(NSArray<NSString *> *capturedMessages)
{
    __block RetainPtr<NSString> result;
    forEachInspectorMessageReceivedByAutomationSession(capturedMessages, ^(NSDictionary *message) {
        if (![message[@"method"] isEqualToString:@"Target.targetCreated"])
            return;
        NSDictionary *targetInfo = message[@"params"][@"targetInfo"];
        if ([targetInfo[@"type"] isEqualToString:@"page"])
            result = targetInfo[@"targetId"];
    });
    return result.autorelease();
}

// The same three commands the Web Inspector frontend sends when it attaches: enable the domain, arm pausing on
// debugger statements, and recompile already-parsed code with debugger requests so the statements take effect.
static void enableDebuggingOnTarget(DebuggerPauseTestFixture& fixture, NSString *targetID, NSInteger firstIdentifier)
{
    fixture.dispatchInspectorMessageToTarget(firstIdentifier, targetID, inspectorProtocolMessage(firstIdentifier, @"Debugger.enable", nil));
    EXPECT_TRUE(Util::waitFor([&] {
        return automationSessionReceivedReplyFromTarget(fixture.capturedMessages.get(), firstIdentifier);
    }));
    fixture.dispatchInspectorMessageToTarget(firstIdentifier + 1, targetID, inspectorProtocolMessage(firstIdentifier + 1, @"Debugger.setPauseOnDebuggerStatements", @{ @"enabled": @YES }));
    EXPECT_TRUE(Util::waitFor([&] {
        return automationSessionReceivedReplyFromTarget(fixture.capturedMessages.get(), firstIdentifier + 1);
    }));
    fixture.dispatchInspectorMessageToTarget(firstIdentifier + 2, targetID, inspectorProtocolMessage(firstIdentifier + 2, @"Debugger.setBreakpointsActive", @{ @"active": @YES }));
    EXPECT_TRUE(Util::waitFor([&] {
        return automationSessionReceivedReplyFromTarget(fixture.capturedMessages.get(), firstIdentifier + 2);
    }));
}

static DebuggerPauseTestFixture webViewWithAutomationSession(const HTTPServer& server, bool useSiteIsolation)
{
    RetainPtr configuration = server.httpsProxyConfiguration();
    setFeatureEnabled(configuration.get(), @"SiteIsolationEnabled", useSiteIsolation);

    // Use a dedicated process pool: the automation session turns off process swapping, which would leak into
    // later tests through the shared default pool.
    DebuggerPauseTestFixture fixture;
    fixture.processPool = adoptNS([WKProcessPool new]);
    configuration.get().processPool = fixture.processPool.get();
    fixture.sessionDelegate = adoptNS([DebuggerPauseTestAutomationSessionDelegate new]);
    fixture.session = adoptNS([[_WKAutomationSession alloc] initWithConfiguration:adoptNS([_WKAutomationSessionConfiguration new]).get()]);
    fixture.session.get().delegate = fixture.sessionDelegate.get();
    [fixture.processPool _setAutomationSession:fixture.session.get()];

    fixture.webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configuration.get()]);
    RetainPtr navigationDelegate = adoptNS([NavigationDelegateWithUnresponsiveCallback new]);
    fixture.webView.get().navigationDelegate = navigationDelegate.get();
    [fixture.webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/parent"]]];
    [navigationDelegate waitForDidFinishNavigation];

    fixture.browsingContextHandle = [fixture.session _registerWebViewForTesting:fixture.webView.get()];
    fixture.capturedMessages = adoptNS([NSMutableArray new]);
    RetainPtr capturedMessages = fixture.capturedMessages;
    [fixture.session _setMessageToFrontendHandlerForTesting:^(NSString *message) {
        [capturedMessages addObject:message];
    }];
    return fixture;
}

// The first message connects the automation passthrough frontend, which reports the existing targets.
static void connectPassthrough(DebuggerPauseTestFixture& fixture)
{
    fixture.dispatchInspectorMessage(1, inspectorProtocolMessage(1, @"Target.setPauseOnStart", @{ @"pauseOnStart": @NO }));
    EXPECT_TRUE(Util::waitFor([&] {
        return automationSessionReceivedInspectorReply(fixture.capturedMessages.get(), 1);
    }));
}

static NSString *connectPassthroughAndGetPageTarget(DebuggerPauseTestFixture& fixture)
{
    connectPassthrough(fixture);
    return pageTargetIdentifier(fixture.capturedMessages.get());
}

static void expectMouseEventsAreRetiredImmediatelyAfterPause(TestWKWebView *webView, NSArray<NSString *> *capturedMessages)
{
    __block bool finishedProcessingMouseEvents = false;
    [webView _doAfterProcessingAllPendingMouseEvents:^{
        finishedProcessingMouseEvents = true;
    }];

    // The debugger statement must actually pause the process, otherwise a fast queue drain proves nothing.
    EXPECT_TRUE(Util::waitFor([&] {
        return automationSessionReceivedMessageFromTarget(capturedMessages, ^BOOL(NSDictionary *message) {
            return [message[@"method"] isEqualToString:@"Debugger.paused"];
        });
    }));

    // The pause must retire the event immediately; anything else would wait for the process to resume.
    EXPECT_TRUE(Util::runFor(&finishedProcessingMouseEvents, 2_s));
}

static constexpr auto pageThatPausesInMouseDownHandlerHTML = "<!DOCTYPE html><html><body><script>addEventListener('mousedown', () => { debugger; });</script>main frame</body></html>"_s;

TEST(SiteIsolation, MouseEventsRetiredImmediatelyWhenMainFrameProcessPausesAtDebugger)
{
    HTTPServer server({
        { "/parent"_s, { pageThatPausesInMouseDownHandlerHTML } },
    }, HTTPServer::Protocol::HttpsProxy);

    auto fixture = webViewWithAutomationSession(server, true);

    connectPassthrough(fixture);

    // With no subframes the only frame target is the main frame's.
    RetainPtr<NSString> frameTargetID = frameTargetIdentifiers(fixture.capturedMessages.get()).firstObject;
    ASSERT_TRUE(!!frameTargetID);

    // Enable the debugger in the main frame target so the mousedown handler's debugger statement pauses the main frame process.
    enableDebuggingOnTarget(fixture, frameTargetID.get(), 100);

    [fixture.webView mouseDownAtPoint:[fixture.webView convertPoint:CGPointMake(400, 400) toView:nil] simulatePressure:NO];
    expectMouseEventsAreRetiredImmediatelyAfterPause(fixture.webView.get(), fixture.capturedMessages.get());

    // Let the paused process resume so it can finish handling the event and shut down cleanly.
    fixture.dispatchInspectorMessageToTarget(4, frameTargetID.get(), inspectorProtocolMessage(103, @"Debugger.resume", nil));
    EXPECT_TRUE(Util::waitFor([&] {
        return automationSessionReceivedReplyFromTarget(fixture.capturedMessages.get(), 103);
    }));
    [fixture.webView mouseUpAtPoint:[fixture.webView convertPoint:CGPointMake(400, 400) toView:nil]];
}

TEST(SiteIsolation, MouseEventsRetiredImmediatelyWhenPagePausesAtDebuggerWithoutSiteIsolation)
{
    HTTPServer server({
        { "/parent"_s, { pageThatPausesInMouseDownHandlerHTML } },
    }, HTTPServer::Protocol::HttpsProxy);

    auto fixture = webViewWithAutomationSession(server, false);

    RetainPtr pageTargetID = connectPassthroughAndGetPageTarget(fixture);
    ASSERT_TRUE(!!pageTargetID);

    enableDebuggingOnTarget(fixture, pageTargetID.get(), 100);

    [fixture.webView mouseDownAtPoint:[fixture.webView convertPoint:CGPointMake(400, 400) toView:nil] simulatePressure:NO];
    expectMouseEventsAreRetiredImmediatelyAfterPause(fixture.webView.get(), fixture.capturedMessages.get());

    fixture.dispatchInspectorMessageToTarget(4, pageTargetID.get(), inspectorProtocolMessage(103, @"Debugger.resume", nil));
    EXPECT_TRUE(Util::waitFor([&] {
        return automationSessionReceivedReplyFromTarget(fixture.capturedMessages.get(), 103);
    }));
    [fixture.webView mouseUpAtPoint:[fixture.webView convertPoint:CGPointMake(400, 400) toView:nil]];
}

static NSString *targetIDThatReportedDebuggerPaused(NSArray<NSString *> *capturedMessages)
{
    __block RetainPtr<NSString> result;
    forEachInspectorMessageReceivedByAutomationSession(capturedMessages, ^(NSDictionary *message) {
        if (![message[@"method"] isEqualToString:@"Target.dispatchMessageFromTarget"])
            return;
        NSDictionary *targetMessage = parsedJSONDictionary(message[@"params"][@"message"]);
        if (targetMessage && [targetMessage[@"method"] isEqualToString:@"Debugger.paused"])
            result = message[@"params"][@"targetId"];
    });
    return result.autorelease();
}

static constexpr auto parentWithCrossSiteIframeHTML = "<!DOCTYPE html><html><body style='margin:0'><iframe src='https://apple.com/child' style='position:absolute;left:0;top:0;width:800px;height:600px;border:0'></iframe></body></html>"_s;

static constexpr auto childThatRecordsClicksHTML = "<!DOCTYPE html><html><body><script>addEventListener('mousedown', () => { window.clicked = true; });</script>iframe</body></html>"_s;

TEST(SiteIsolation, MouseEventParkedDuringUnrelatedDebuggerPauseReachesRemoteFrame)
{
    HTTPServer server({
        { "/parent"_s, { parentWithCrossSiteIframeHTML } },
        { "/child"_s, { childThatRecordsClicksHTML } },
    }, HTTPServer::Protocol::HttpsProxy);

    auto fixture = webViewWithAutomationSession(server, true);

    EXPECT_TRUE(Util::waitFor([&] {
        RetainPtr childFrame = [fixture.webView firstChildFrame];
        return childFrame && [[fixture.webView objectByEvaluatingJavaScript:@"document.readyState" inFrame:childFrame.get()] isEqualToString:@"complete"];
    }));
    RetainPtr childFrame = [fixture.webView firstChildFrame];

    connectPassthrough(fixture);

    // TargetInfo carries no URL, so enable the debugger on every frame target; the main frame's target is among them.
    NSInteger commandIdentifier = 100;
    for (NSString *frameTargetID in frameTargetIdentifiers(fixture.capturedMessages.get())) {
        enableDebuggingOnTarget(fixture, frameTargetID, commandIdentifier);
        commandIdentifier += 100;
    }

    __block bool finishedProcessingMouseEvents = false;

    // The debugger statement runs in the main frame process while the mousedown below is in flight. The pause is
    // unrelated to the event, so the event must be parked rather than dropped, and its late reply must still
    // forward the click to the iframe's process.
    [fixture.webView evaluateJavaScript:@"debugger;" completionHandler:nil];
    [fixture.webView mouseDownAtPoint:[fixture.webView convertPoint:CGPointMake(400, 300) toView:nil] simulatePressure:NO];
    [fixture.webView _doAfterProcessingAllPendingMouseEvents:^{
        finishedProcessingMouseEvents = true;
    }];

    // The debugger statement must actually pause the process, otherwise a fast queue drain proves nothing.
    EXPECT_TRUE(Util::waitFor([&] {
        return automationSessionReceivedMessageFromTarget(fixture.capturedMessages.get(), ^BOOL(NSDictionary *message) {
            return [message[@"method"] isEqualToString:@"Debugger.paused"];
        });
    }));

    // The pause must park the event immediately; anything else would wait for the process to resume.
    EXPECT_TRUE(Util::runFor(&finishedProcessingMouseEvents, 2_s));

    // The parked event's late reply carries the hit-test result, so the click reaches the iframe without resuming.
    EXPECT_TRUE(Util::waitFor([&] {
        return [[fixture.webView objectByEvaluatingJavaScript:@"window.clicked ? 'yes' : 'no'" inFrame:childFrame.get()] isEqualToString:@"yes"];
    }));

    // Let the paused process resume so it can finish handling the event and shut down cleanly.
    RetainPtr<NSString> pausedTargetID = targetIDThatReportedDebuggerPaused(fixture.capturedMessages.get());
    ASSERT_TRUE(!!pausedTargetID);
    fixture.dispatchInspectorMessageToTarget(commandIdentifier, pausedTargetID.get(), inspectorProtocolMessage(commandIdentifier, @"Debugger.resume", nil));
    EXPECT_TRUE(Util::waitFor([&] {
        return automationSessionReceivedReplyFromTarget(fixture.capturedMessages.get(), commandIdentifier);
    }));
    [fixture.webView mouseUpAtPoint:[fixture.webView convertPoint:CGPointMake(400, 300) toView:nil]];
}

} // namespace TestWebKitAPI
#endif
#endif
#if PLATFORM(MAC)
namespace TestWebKitAPI {

static std::pair<RetainPtr<TestWKWebView>, RetainPtr<NavigationDelegateWithUnresponsiveCallback>> webViewWithFocusedInputInCrossSiteIframe(const HTTPServer& server)
{
    RetainPtr configuration = server.httpsProxyConfiguration();
    enableSiteIsolation(configuration.get());
    RetainPtr navigationDelegate = adoptNS([NavigationDelegateWithUnresponsiveCallback new]);
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configuration.get()]);
    webView.get().navigationDelegate = navigationDelegate.get();
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    [navigationDelegate waitForDidFinishNavigation];
    [webView waitForNextPresentationUpdate];
    [webView focus];

    // A cross-site frame needs a user gesture to take focus.
    [webView objectByEvaluatingJavaScriptWithUserGesture:@"document.querySelector('input').focus()" inFrame:[webView firstChildFrame]];
    while (![[webView firstChildFrame] _isFocused])
        Util::spinRunLoop();

    [webView typeCharacter:'a'];
    EXPECT_TRUE(Util::waitFor([&] {
        return [[webView objectByEvaluatingJavaScript:@"document.querySelector('input').value" inFrame:[webView firstChildFrame]] isEqualToString:@"a"];
    }));
    return { WTF::move(webView), WTF::move(navigationDelegate) };
}

static void typeIntoMainFrameInput(TestWKWebView *webView)
{
    [webView objectByEvaluatingJavaScriptWithUserGesture:@"document.querySelector('input').focus()"];
    while ([webView firstChildFrame]._isFocused)
        Util::spinRunLoop();
    [webView typeCharacter:'x'];
    [webView typeCharacter:'y'];
    EXPECT_TRUE(Util::waitFor([&] {
        return [[webView objectByEvaluatingJavaScript:@"document.querySelector('input').value"] isEqualToString:@"xy"];
    }));
}

TEST(SiteIsolation, KeyboardInputAfterFocusedIframeProcessCrash)
{
    HTTPServer server({
        { "/example"_s, { "<!DOCTYPE html><input><iframe src='https://webkit.org/iframe'></iframe>"_s } },
        { "/iframe"_s, { "<!DOCTYPE html><input>"_s } },
    }, HTTPServer::Protocol::HttpsProxy);
    auto [webView, navigationDelegate] = webViewWithFocusedInputInCrossSiteIframe(server);

    EXPECT_TRUE([[webView objectByEvaluatingJavaScript:@"document.hasFocus()"] boolValue]);

    pid_t iframeProcess = [webView firstChildFrame]._processIdentifier;
    kill(iframeProcess, SIGKILL);
    [navigationDelegate waitForWebContentProcessDidTerminate];

    // The main frame process should no longer consider the crashed iframe focused.
    EXPECT_FALSE([[webView objectByEvaluatingJavaScript:@"document.hasFocus()"] boolValue]);

    typeIntoMainFrameInput(webView.get());
    EXPECT_FALSE(navigationDelegate.get().didBecomeUnresponsive);
}

TEST(SiteIsolation, QueuedKeyEventsAfterFocusedIframeProcessCrash)
{
    HTTPServer server({
        { "/example"_s, { "<!DOCTYPE html><input><iframe src='https://webkit.org/iframe'></iframe>"
            "<script>window.keys = ''; addEventListener('keydown', event => { keys += event.key })</script>"_s } },
        { "/iframe"_s, { "<!DOCTYPE html><input>"_s } },
    }, HTTPServer::Protocol::HttpsProxy);
    auto [webView, navigationDelegate] = webViewWithFocusedInputInCrossSiteIframe(server);

    pid_t iframeProcess = [webView firstChildFrame]._processIdentifier;
    kill(iframeProcess, SIGKILL);
    EXPECT_TRUE(waitForProcessExitWithoutSpinningRunLoop(iframeProcess));

    // The first event is sent to the iframe's process, which already exited, and the others wait for it to be handled.
    [webView sendKey:@"b" code:'b' isDown:YES modifiers:0];
    [webView sendKey:@"c" code:'c' isDown:YES modifiers:0];
    [webView sendKey:@"d" code:'d' isDown:YES modifiers:0];

    __block bool processedAllKeyEvents = false;
    [webView _doAfterProcessingAllPendingKeyEvents:^{
        processedAllKeyEvents = true;
    }];
    Util::run(&processedAllKeyEvents);

    // The event that was sent to the iframe's process is retired rather than redirected.
    EXPECT_WK_STREQ("cd", [webView objectByEvaluatingJavaScript:@"keys"]);

    typeIntoMainFrameInput(webView.get());
    EXPECT_FALSE(navigationDelegate.get().didBecomeUnresponsive);
}

} // namespace TestWebKitAPI
#endif

namespace TestWebKitAPI {

TEST(SiteIsolation, ReuseConfiguration)
{
    HTTPServer server({
        { "/example"_s, { "<iframe src='https://webkit.org/iframe'></iframe>"_s } },
        { "/iframe"_s, { "hi"_s } }
    }, HTTPServer::Protocol::HttpsProxy);
    RetainPtr configuration = server.httpsProxyConfiguration();

    auto [webView1, navigationDelegate1] = siteIsolatedViewAndDelegate(configuration);
    [webView1 loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    [navigationDelegate1 waitForDidFinishNavigation];

    auto [webView2, navigationDelegate2] = siteIsolatedViewAndDelegate(configuration);
    [webView2 loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    [navigationDelegate2 waitForDidFinishNavigation];
}

TEST(SiteIsolation, ReuseConfigurationLoadHTMLString)
{
    RetainPtr configuration = adoptNS([WKWebViewConfiguration new]);
    enableSiteIsolation(configuration.get());
    [configuration setWebsiteDataStore:[WKWebsiteDataStore nonPersistentDataStore]];
    RetainPtr webView1 = adoptNS([[WKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configuration.get()]);
    [webView1 loadHTMLString:@"hi!" baseURL:[NSURL URLWithString:@"https://webkit.org/"]];
    [webView1 _test_waitForDidFinishNavigation];

    RetainPtr webView2 = adoptNS([[WKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configuration.get()]);
    [webView2 loadHTMLString:@"hi!" baseURL:[NSURL URLWithString:@"https://webkit.org/"]];
    [webView2 _test_waitForDidFinishNavigation];

    EXPECT_NE([webView1 _webProcessIdentifier], [webView2 _webProcessIdentifier]);
}

// A window opened with no URL has an about:blank main frame that inherits the opener frame's origin.
// Processes seeded with that origin must be told the new one once the window navigates away.
TEST(SiteIsolation, TopOriginInRemoteProcessesAfterMainFrameProcessSwap)
{
    HTTPServer server({
        { "/top"_s, { "<!DOCTYPE html><iframe src='https://widget.com/idle'></iframe><iframe src='https://opener.com/frame'></iframe>"_s } },
        { "/idle"_s, { "<!DOCTYPE html><p>idle</p>"_s } },
        { "/frame"_s, { "<!DOCTYPE html><script>const w = window.open(); setTimeout(() => { w.location = 'https://landing.com/landing' }, 0)</script>"_s } },
        { "/landing"_s, { "<!DOCTYPE html><iframe src='https://widget.com/widget'></iframe>"_s } },
        { "/widget"_s, { "<!DOCTYPE html><script>navigator.serviceWorker.register('/sw.js').then(() => { alert('registered') })</script>"_s } },
        { "/sw.js"_s, { { { "Content-Type"_s, "application/javascript"_s } }, "self.addEventListener('message', () => { });"_s } },
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server);
    webView.get().configuration.preferences.javaScriptCanOpenWindowsAutomatically = YES;

    // The NetworkProcess terminating a Web process is reported as _WKProcessTerminationReasonCrash.
    __block bool done = false;
    __block bool terminatedByNetworkProcess = false;
    navigationDelegate.get().webContentProcessDidTerminate = ^(WKWebView *, _WKProcessTerminationReason reason) {
        terminatedByNetworkProcess = reason == _WKProcessTerminationReasonCrash;
        done = true;
    };

    __block auto *sharedNavigationDelegate = navigationDelegate.get();
    __block RetainPtr<TestWKWebView> openedWebView;
    RetainPtr uiDelegate = adoptNS([TestUIDelegate new]);
    webView.get().UIDelegate = uiDelegate.get();
    uiDelegate.get().runJavaScriptAlertPanelWithMessage = ^(WKWebView *, NSString *, WKFrameInfo *, void (^completionHandler)(void)) {
        done = true;
        completionHandler();
    };
    uiDelegate.get().createWebViewWithConfiguration = ^(WKWebViewConfiguration *configuration, WKNavigationAction *action, WKWindowFeatures *windowFeatures) {
        openedWebView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectMake(0, 0, 400, 200) configuration:configuration]);
        openedWebView.get().navigationDelegate = sharedNavigationDelegate;
        openedWebView.get().UIDelegate = uiDelegate.get();
        return openedWebView.get();
    };

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://top.com/top"]]];
    [navigationDelegate waitForDidFinishNavigation];

    TestWebKitAPI::Util::run(&done);

    EXPECT_FALSE(terminatedByNetworkProcess);
}

TEST(SiteIsolation, SharedProcessNotReusedAfterCrash)
{
    HTTPServer server({
        { "/example"_s, { "<!DOCTYPE html><iframe src='https://webkit.org/webkit'></iframe>"_s } },
        { "/webkit"_s, { "<script>alert('webkit')</script>"_s } },
        { "/w3c"_s, { "<script>alert('w3c')</script>"_s } },
        { "/apple"_s, { "<script>alert('apple')</script>"_s } },
    }, HTTPServer::Protocol::HttpsProxy);
    auto [webView, navigationDelegate] = siteIsolatedViewWithSharedProcess(server);

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    EXPECT_WK_STREQ([webView _test_waitForAlert], "webkit");
    pid_t crashedSharedProcess = [webView mainFrame].childFrames[0].info._processIdentifier;
    EXPECT_NE(crashedSharedProcess, [webView mainFrame].info._processIdentifier);

    kill(crashedSharedProcess, SIGKILL);
    while (processStillRunning(crashedSharedProcess))
        Util::spinRunLoop();

    // The dead shared process must not be handed to this load.
    [webView evaluateJavaScript:
        @"window.f2 = document.createElement('iframe');"
        "document.body.appendChild(window.f2);"
        "window.f2.src = 'https://w3.org/w3c';"
    completionHandler:nil];
    EXPECT_WK_STREQ([webView _test_waitForAlert], "w3c");

    pid_t newSharedProcess = [webView mainFrame].childFrames.lastObject.info._processIdentifier;
    EXPECT_NE(newSharedProcess, crashedSharedProcess);
    EXPECT_TRUE(processStillRunning(newSharedProcess));

    // Wait for the removal to reach the UI process, so the dead shared process's FrameProcess is
    // really gone before the next load asks for a shared process.
    [webView evaluateJavaScript:@"document.querySelector('iframe').remove();" completionHandler:nil];
    EXPECT_TRUE(Util::waitFor([&] {
        return [webView mainFrame].childFrames.count == 1;
    }));

    [webView evaluateJavaScript:
        @"window.f3 = document.createElement('iframe');"
        "document.body.appendChild(window.f3);"
        "window.f3.src = 'https://apple.com/apple';"
    completionHandler:nil];
    EXPECT_WK_STREQ([webView _test_waitForAlert], "apple");
    EXPECT_EQ([webView mainFrame].childFrames.lastObject.info._processIdentifier, newSharedProcess);
}

TEST(SiteIsolation, SharedProcessMainFrameNotReusedAfterCrash)
{
    HTTPServer server({
        { "/example"_s, { "<!DOCTYPE html><iframe src='https://webkit.org/webkit'></iframe>"_s } },
        { "/webkit"_s, { "<script>window.open('https://webkit.org/opened')</script>"_s } },
        { "/opened"_s, { "<!DOCTYPE html>opened"_s } },
    }, HTTPServer::Protocol::HttpsProxy);
    auto [openerView, openerNavigationDelegate] = siteIsolatedViewWithSharedProcess(server);
    openerView.get().configuration.preferences.javaScriptCanOpenWindowsAutomatically = YES;

    __block RetainPtr<TestWKWebView> openedView;
    __block RetainPtr<TestNavigationDelegate> openedNavigationDelegate;
    RetainPtr openerUIDelegate = adoptNS([TestUIDelegate new]);
    openerUIDelegate.get().createWebViewWithConfiguration = ^(WKWebViewConfiguration *configuration, WKNavigationAction *action, WKWindowFeatures *windowFeatures) {
        openedNavigationDelegate = adoptNS([TestNavigationDelegate new]);
        [openedNavigationDelegate allowAnyTLSCertificate];
        openedView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectMake(0, 0, 800, 600) configuration:configuration]);
        openedView.get().navigationDelegate = openedNavigationDelegate.get();
        return openedView.get();
    };
    [openerView setUIDelegate:openerUIDelegate.get()];

    [openerView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    while (!openedView)
        Util::spinRunLoop();
    [openedNavigationDelegate waitForDidFinishNavigation];

    // The iframe put webkit.org in the shared process, so the window it opened has its main frame there too.
    pid_t crashedSharedProcess = [openerView mainFrame].childFrames[0].info._processIdentifier;
    EXPECT_NE(crashedSharedProcess, [openerView mainFrame].info._processIdentifier);
    EXPECT_EQ(crashedSharedProcess, [openedView mainFrame].info._processIdentifier);

    __block bool openedViewProcessTerminated = false;
    openedNavigationDelegate.get().webContentProcessDidTerminate = ^(WKWebView *, _WKProcessTerminationReason) {
        openedViewProcessTerminated = true;
    };
    kill(crashedSharedProcess, SIGKILL);
    EXPECT_TRUE(Util::waitFor(^{
        return openedViewProcessTerminated;
    }));

    // The dead shared process must not be handed to the main frame of the reloaded window.
    [openedView reload];
    [openedNavigationDelegate waitForDidFinishNavigation];

    pid_t reloadedProcess = [openedView mainFrame].info._processIdentifier;
    EXPECT_NE(reloadedProcess, crashedSharedProcess);
    EXPECT_TRUE(processStillRunning(reloadedProcess));
}

enum class UseSharedProcess : bool { No, Yes };

static void runReloadInTerminationCallbackDoesNotReuseExitedProcessTest(UseSharedProcess useSharedProcess)
{
    HTTPServer server({
        { "/example"_s, { "<!DOCTYPE html><iframe src='https://webkit.org/webkit'></iframe>"_s } },
        { "/webkit"_s, { "<!DOCTYPE html>webkit"_s } },
        { "/opened"_s, { "<!DOCTYPE html>opened"_s } },
        { "/apple"_s, { "<!DOCTYPE html><iframe src='https://webkit.org/webkit'></iframe>"_s } },
    }, HTTPServer::Protocol::HttpsProxy);
    auto [webView, navigationDelegate] = useSharedProcess == UseSharedProcess::Yes ? siteIsolatedViewWithSharedProcess(server) : siteIsolatedViewAndDelegateWithoutSharedProcess(server);
    RetainPtr openerView = webView;
    RetainPtr openerNavigationDelegate = navigationDelegate;
    openerView.get().configuration.preferences.javaScriptCanOpenWindowsAutomatically = YES;

    __block RetainPtr<TestWKWebView> openedView;
    __block RetainPtr<TestNavigationDelegate> openedNavigationDelegate;
    RetainPtr openerUIDelegate = adoptNS([TestUIDelegate new]);
    openerUIDelegate.get().createWebViewWithConfiguration = ^(WKWebViewConfiguration *configuration, WKNavigationAction *action, WKWindowFeatures *windowFeatures) {
        openedNavigationDelegate = adoptNS([TestNavigationDelegate new]);
        [openedNavigationDelegate allowAnyTLSCertificate];
        openedView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectMake(0, 0, 800, 600) configuration:configuration]);
        openedView.get().navigationDelegate = openedNavigationDelegate.get();
        return openedView.get();
    };
    [openerView setUIDelegate:openerUIDelegate.get()];

    auto openWindow = ^std::pair<RetainPtr<TestWKWebView>, RetainPtr<TestNavigationDelegate>>(NSString *url, WKFrameInfo *frame) {
        openedView = nil;
        [openerView evaluateJavaScript:[NSString stringWithFormat:@"window.open('%@')", url] inFrame:frame completionHandler:nil];
        while (!openedView)
            Util::spinRunLoop();
        [openedNavigationDelegate waitForDidFinishNavigation];
        return { std::exchange(openedView, nil), std::exchange(openedNavigationDelegate, nil) };
    };

    [openerView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    [openerNavigationDelegate waitForDidFinishNavigation];
    pid_t mainFrameProcess = [openerView _webProcessIdentifier];
    pid_t iframeProcess = [openerView firstChildFrame]._processIdentifier;
    EXPECT_NE(iframeProcess, mainFrameProcess);

    // A window opened by the iframe has its main frame in the iframe's process, so that process's exit is
    // reported as a crash to every page with a remote page in it.
    auto [webKitView, webKitNavigationDelegate] = openWindow(@"https://webkit.org/opened", [openerView firstChildFrame]);
    EXPECT_EQ([webKitView _webProcessIdentifier], iframeProcess);

    // Keep iframeProcess's FrameProcess alive in the browsing context group when openerView's frames are torn down.
    auto [appleView, appleNavigationDelegate] = openWindow(@"https://apple.com/apple", [openerView mainFrame].info);
    EXPECT_NE([appleView _webProcessIdentifier], iframeProcess);
    EXPECT_EQ([appleView firstChildFrame]._processIdentifier, iframeProcess);

    kill(iframeProcess, SIGKILL);
    EXPECT_TRUE(waitForProcessExitWithoutSpinningRunLoop(iframeProcess));

    __block unsigned terminationCount = 0;
    openerNavigationDelegate.get().webContentProcessDidTerminate = ^(WKWebView *webView, _WKProcessTerminationReason) {
        ++terminationCount;
        [webView reload];
    };
    // Terminate the main frame process synchronously before the run loop handles iframeProcess's exit.
    [openerView _killWebContentProcessAndResetState];
    EXPECT_EQ(terminationCount, 1u);

    // Wait until the UI process handles iframeProcess's exit:
    //
    // 1. The UI process sends the termination callback to webKitView, whose main frame is in
    //    iframeProcess.
    // 2. In the same call, it sends a callback to each page with a remote page in iframeProcess. If
    //    the reload put openerView's iframe back in iframeProcess, openerView gets a second callback.
    // 3. The wait ends, and terminationCount must still be 1.
    //
    // Set this block only after the kill above, because webKitView can also get a callback for
    // mainFrameProcess.
    __block bool webKitViewTerminated = false;
    webKitNavigationDelegate.get().webContentProcessDidTerminate = ^(WKWebView *, _WKProcessTerminationReason) {
        webKitViewTerminated = true;
    };

    [openerNavigationDelegate waitForDidFinishNavigation];
    EXPECT_NE([openerView _webProcessIdentifier], mainFrameProcess);
    pid_t reloadedIframeProcess = [openerView firstChildFrame]._processIdentifier;
    EXPECT_NE(reloadedIframeProcess, iframeProcess);
    EXPECT_TRUE(processStillRunning(reloadedIframeProcess));

    Util::run(&webKitViewTerminated);
    EXPECT_EQ(terminationCount, 1u);
}

TEST(SiteIsolation, ReloadInTerminationCallbackDoesNotReuseExitedGroupProcess)
{
    runReloadInTerminationCallbackDoesNotReuseExitedProcessTest(UseSharedProcess::No);
}

TEST(SiteIsolation, ReloadInTerminationCallbackDoesNotReuseExitedSharedProcess)
{
    runReloadInTerminationCallbackDoesNotReuseExitedProcessTest(UseSharedProcess::Yes);
}

TEST(SiteIsolation, ProvisionalSubframeProcessCrashCompletesParentLoad)
{
    bool receivedDelayedRequest { false };
    HTTPServer server(HTTPServer::UseCoroutines::Yes, [&](Connection connection) -> ConnectionTask {
        while (1) {
            auto request = co_await connection.awaitableReceiveHTTPRequest();
            auto path = HTTPServer::parsePath(request);
            if (path == "/example"_s) {
                co_await connection.awaitableSend(HTTPResponse("<iframe src='https://webkit.org/webkit'></iframe><iframe src='https://webkit.org/delayed'></iframe>"_s).serialize());
                continue;
            }
            if (path == "/webkit"_s) {
                co_await connection.awaitableSend(HTTPResponse("webkit"_s).serialize());
                continue;
            }
            if (path == "/delayed"_s) {
                // Never answered, so the second iframe's navigation stays provisional.
                receivedDelayedRequest = true;
                continue;
            }
            EXPECT_FALSE(true);
        }
    }, HTTPServer::Protocol::HttpsProxy);
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server);
    __block unsigned terminationCount = 0;
    navigationDelegate.get().webContentProcessDidTerminate = ^(WKWebView *, _WKProcessTerminationReason) {
        ++terminationCount;
    };

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    while (!receivedDelayedRequest)
        Util::spinRunLoop();

    // Both iframes load in the same process. The first one commits, and the second one stays provisional.
    pid_t mainFrameProcess = [webView _webProcessIdentifier];
    pid_t iframeProcess = 0;
    while (!iframeProcess) {
        for (_WKFrameTreeNode *child in [webView mainFrame].childFrames) {
            if (child.info._processIdentifier != mainFrameProcess)
                iframeProcess = child.info._processIdentifier;
        }
        Util::spinRunLoop();
    }

    kill(iframeProcess, SIGKILL);
    [navigationDelegate waitForDidFinishNavigation];
    EXPECT_EQ([webView _webProcessIdentifier], mainFrameProcess);

    EXPECT_TRUE(Util::waitFor(^{
        return terminationCount > 0;
    }));
    runFunctionsDispatchedToMainRunLoop();
    EXPECT_EQ(terminationCount, 1u);
}

enum class CloseViewsTiming : uint8_t { OpenedViewCallback, OpenerViewCallback };

static void runCloseViewsInsideTerminationCallbackTest(CloseViewsTiming closeViewsTiming)
{
    HTTPServer server({
        { "/example"_s, { "<!DOCTYPE html><iframe src='https://webkit.org/webkit'></iframe>"_s } },
        { "/webkit"_s, { "<script>window.open('https://webkit.org/opened')</script>"_s } },
        { "/opened"_s, { "<!DOCTYPE html>opened"_s } },
    }, HTTPServer::Protocol::HttpsProxy);
    auto [webView, navigationDelegate] = siteIsolatedViewWithSharedProcess(server);
    __block RetainPtr<TestWKWebView> openerView = webView;
    RetainPtr openerNavigationDelegate = navigationDelegate;
    openerView.get().configuration.preferences.javaScriptCanOpenWindowsAutomatically = YES;

    __block RetainPtr<TestWKWebView> openedView;
    __block RetainPtr<TestNavigationDelegate> openedNavigationDelegate;
    RetainPtr openerUIDelegate = adoptNS([TestUIDelegate new]);
    openerUIDelegate.get().createWebViewWithConfiguration = ^(WKWebViewConfiguration *configuration, WKNavigationAction *action, WKWindowFeatures *windowFeatures) {
        openedNavigationDelegate = adoptNS([TestNavigationDelegate new]);
        [openedNavigationDelegate allowAnyTLSCertificate];
        openedView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectMake(0, 0, 800, 600) configuration:configuration]);
        openedView.get().navigationDelegate = openedNavigationDelegate.get();
        return openedView.get();
    };
    [openerView setUIDelegate:openerUIDelegate.get()];

    [openerView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    while (!openedView)
        Util::spinRunLoop();
    [openedNavigationDelegate waitForDidFinishNavigation];

    // The shared process hosts both the opened window's main frame (notified first) and the opener's iframe.
    pid_t sharedProcess = [openerView mainFrame].childFrames[0].info._processIdentifier;
    EXPECT_EQ(sharedProcess, [openedView mainFrame].info._processIdentifier);

    __block unsigned openerTerminationCount = 0;
    __block unsigned openedTerminationCount = 0;
    auto closeViews = ^{
        [openerView _close];
        [openedView _close];
    };
    openerNavigationDelegate.get().webContentProcessDidTerminate = ^(WKWebView *, _WKProcessTerminationReason) {
        ++openerTerminationCount;
        if (closeViewsTiming == CloseViewsTiming::OpenerViewCallback)
            closeViews();
    };
    openedNavigationDelegate.get().webContentProcessDidTerminate = ^(WKWebView *, _WKProcessTerminationReason) {
        ++openedTerminationCount;
        if (closeViewsTiming == CloseViewsTiming::OpenedViewCallback)
            closeViews();
    };

    kill(sharedProcess, SIGKILL);
    EXPECT_TRUE(Util::waitFor(^{
        return openedTerminationCount > 0;
    }));
    runFunctionsDispatchedToMainRunLoop();

    EXPECT_EQ(openedTerminationCount, 1u);
    EXPECT_EQ(openerTerminationCount, closeViewsTiming == CloseViewsTiming::OpenerViewCallback ? 1u : 0u);
}

TEST(SiteIsolation, CloseViewsInsideMainFrameTerminationCallback)
{
    runCloseViewsInsideTerminationCallbackTest(CloseViewsTiming::OpenedViewCallback);
}

TEST(SiteIsolation, CloseViewsInsideRemotePageTerminationCallback)
{
    runCloseViewsInsideTerminationCallbackTest(CloseViewsTiming::OpenerViewCallback);
}

struct OpenedWindow {
    RetainPtr<TestWKWebView> webView;
    RetainPtr<TestNavigationDelegate> navigationDelegate;
};

static OpenedWindow openWindowFromFrame(TestWKWebView *opener, TestUIDelegate *openerUIDelegate, NSString *url, WKFrameInfo *frame)
{
    __block OpenedWindow opened;
    openerUIDelegate.createWebViewWithConfiguration = ^(WKWebViewConfiguration *configuration, WKNavigationAction *, WKWindowFeatures *) {
        opened.navigationDelegate = adoptNS([TestNavigationDelegate new]);
        [opened.navigationDelegate allowAnyTLSCertificate];
        opened.webView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectMake(0, 0, 800, 600) configuration:configuration]);
        opened.webView.get().navigationDelegate = opened.navigationDelegate.get();
        return opened.webView.get();
    };
    [opener evaluateJavaScript:[NSString stringWithFormat:@"window.open('%@')", url] inFrame:frame completionHandler:nil];
    while (!opened.webView)
        Util::spinRunLoop();
    [opened.navigationDelegate waitForDidFinishNavigation];
    openerUIDelegate.createWebViewWithConfiguration = nil;
    return opened;
}

TEST(SiteIsolation, OpenerWithoutFramesInTerminatedProcessIsNotNotified)
{
    HTTPServer server({
        { "/example"_s, { "<!DOCTYPE html>example"_s } },
        { "/apple"_s, { "<!DOCTYPE html><iframe src='https://webkit.org/webkit'></iframe>"_s } },
        { "/webkit"_s, { "<!DOCTYPE html>webkit"_s } },
    }, HTTPServer::Protocol::HttpsProxy);
    auto [openerView, openerNavigationDelegate] = siteIsolatedViewAndDelegateWithoutSharedProcess(server);
    openerView.get().configuration.preferences.javaScriptCanOpenWindowsAutomatically = YES;
    RetainPtr openerUIDelegate = adoptNS([TestUIDelegate new]);
    [openerView setUIDelegate:openerUIDelegate.get()];
    [openerView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    [openerNavigationDelegate waitForDidFinishNavigation];

    // The opener gets a remote page in the process of the opened window's iframe, but has no frames there.
    auto opened = openWindowFromFrame(openerView.get(), openerUIDelegate.get(), @"https://apple.com/apple", [openerView mainFrame].info);
    pid_t iframeProcess = [opened.webView firstChildFrame]._processIdentifier;
    EXPECT_NE(iframeProcess, [opened.webView _webProcessIdentifier]);
    EXPECT_NE(iframeProcess, [openerView _webProcessIdentifier]);

    __block unsigned openerTerminationCount = 0;
    __block unsigned openedTerminationCount = 0;
    openerNavigationDelegate.get().webContentProcessDidTerminate = ^(WKWebView *, _WKProcessTerminationReason) {
        ++openerTerminationCount;
    };
    opened.navigationDelegate.get().webContentProcessDidTerminate = ^(WKWebView *, _WKProcessTerminationReason) {
        ++openedTerminationCount;
    };

    // WebKit notifies all the pages that a termination affects in the same run loop turn, so the
    // counts are final after the first notification.
    kill(iframeProcess, SIGKILL);
    EXPECT_TRUE(Util::waitFor(^{
        return openedTerminationCount > 0;
    }));
    EXPECT_EQ(openedTerminationCount, 1u);
    EXPECT_EQ(openerTerminationCount, 0u);
}

TEST(SiteIsolation, ProvisionalMainFrameNavigationToIframeSiteThenProcessCrash)
{
    bool receivedDelayedRequest { false };
    HTTPServer server(HTTPServer::UseCoroutines::Yes, [&](Connection connection) -> ConnectionTask {
        while (1) {
            auto request = co_await connection.awaitableReceiveHTTPRequest();
            auto path = HTTPServer::parsePath(request);
            if (path == "/example"_s) {
                co_await connection.awaitableSend(HTTPResponse("<!DOCTYPE html><iframe src='https://webkit.org/webkit'></iframe>"_s).serialize());
                continue;
            }
            if (path == "/webkit"_s || path == "/apple"_s) {
                co_await connection.awaitableSend(HTTPResponse("hi"_s).serialize());
                continue;
            }
            if (path == "/delayed"_s) {
                // Never answered, so the main frame navigation stays provisional.
                receivedDelayedRequest = true;
                continue;
            }
            EXPECT_FALSE(true);
        }
    }, HTTPServer::Protocol::HttpsProxy);
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegateWithoutSharedProcess(server);
    webView.get().configuration.preferences.javaScriptCanOpenWindowsAutomatically = YES;
    RetainPtr uiDelegate = adoptNS([TestUIDelegate new]);
    [webView setUIDelegate:uiDelegate.get()];
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    [navigationDelegate waitForDidFinishNavigation];
    pid_t iframeProcess = [webView firstChildFrame]._processIdentifier;

    // With an opened window, a main frame navigation started by the page stays in the browsing
    // context group, so it goes to the iframe's process. It reuses the main frame, taking over the
    // page's remote page in that process.
    auto opened = openWindowFromFrame(webView.get(), uiDelegate.get(), @"https://apple.com/apple", [webView mainFrame].info);

    __block unsigned terminationCount = 0;
    navigationDelegate.get().webContentProcessDidTerminate = ^(WKWebView *, _WKProcessTerminationReason) {
        ++terminationCount;
    };
    [webView evaluateJavaScript:@"location.href = 'https://webkit.org/delayed'" completionHandler:nil];
    while (!receivedDelayedRequest)
        Util::spinRunLoop();
    ASSERT_EQ([webView _provisionalWebProcessIdentifier], iframeProcess);

    kill(iframeProcess, SIGKILL);
    while ([webView _provisionalWebProcessIdentifier])
        Util::spinRunLoop();
    // WebKit notifies all the pages that a termination affects in the same run loop turn, so the
    // count is final after the first notification.
    EXPECT_TRUE(Util::waitFor(^{
        return terminationCount > 0;
    }));
    EXPECT_EQ(terminationCount, 1u);
}

TEST(SiteIsolation, SameSiteOpenerAndOpeneeMainProcessCrashCallbackReloadsOther)
{
    HTTPServer server({
        { "/example"_s, { "<!DOCTYPE html><iframe src='https://webkit.org/webkit'></iframe>"_s } },
        { "/opened"_s, { "<!DOCTYPE html><iframe src='https://webkit.org/webkit'></iframe>"_s } },
        { "/apple"_s, { "<!DOCTYPE html><iframe src='https://webkit.org/webkit'></iframe>"_s } },
        { "/webkit"_s, { "<!DOCTYPE html>webkit"_s } },
    }, HTTPServer::Protocol::HttpsProxy);
    auto [openerView, openerNavigationDelegate] = siteIsolatedViewAndDelegateWithoutSharedProcess(server);
    openerView.get().configuration.preferences.javaScriptCanOpenWindowsAutomatically = YES;
    RetainPtr openerUIDelegate = adoptNS([TestUIDelegate new]);
    [openerView setUIDelegate:openerUIDelegate.get()];
    [openerView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    [openerNavigationDelegate waitForDidFinishNavigation];

    auto opened = openWindowFromFrame(openerView.get(), openerUIDelegate.get(), @"https://example.com/opened", [openerView mainFrame].info);
    pid_t mainFrameProcess = [openerView _webProcessIdentifier];
    EXPECT_EQ([opened.webView _webProcessIdentifier], mainFrameProcess);

    // A third page keeps the iframes' process in the browsing context group when the main frame process crashes.
    auto apple = openWindowFromFrame(openerView.get(), openerUIDelegate.get(), @"https://apple.com/apple", [openerView mainFrame].info);
    pid_t iframeProcess = [opened.webView firstChildFrame]._processIdentifier;
    EXPECT_EQ([apple.webView firstChildFrame]._processIdentifier, iframeProcess);

    __block unsigned openerTerminationCount = 0;
    __block unsigned openedTerminationCount = 0;
    __block RetainPtr<TestWKWebView> openedView = opened.webView;
    openerNavigationDelegate.get().webContentProcessDidTerminate = ^(WKWebView *, _WKProcessTerminationReason) {
        ++openerTerminationCount;
        [openedView reload];
    };
    opened.navigationDelegate.get().webContentProcessDidTerminate = ^(WKWebView *, _WKProcessTerminationReason) {
        ++openedTerminationCount;
    };

    kill(mainFrameProcess, SIGKILL);
    [opened.navigationDelegate waitForDidFinishNavigation];
    EXPECT_EQ(openerTerminationCount, 1u);
    EXPECT_EQ(openedTerminationCount, 1u);

    EXPECT_NE([opened.webView _webProcessIdentifier], mainFrameProcess);
    EXPECT_EQ([opened.webView firstChildFrame]._processIdentifier, iframeProcess);
    EXPECT_WK_STREQ([opened.webView objectByEvaluatingJavaScript:@"document.body.textContent" inFrame:[opened.webView firstChildFrame]], "webkit");
}

enum class HandleExitFirst : bool { Subframe, MainFrame };

static void runSubframeAndMainFrameProcessExitNotifyOnceTest(HandleExitFirst handleExitFirst)
{
    HTTPServer server({
        { "/example"_s, { "<!DOCTYPE html><iframe src='https://webkit.org/webkit'></iframe>"_s } },
        { "/webkit"_s, { "<!DOCTYPE html>webkit"_s } },
    }, HTTPServer::Protocol::HttpsProxy);
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegateWithoutSharedProcess(server);
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    [navigationDelegate waitForDidFinishNavigation];
    pid_t mainFrameProcess = [webView _webProcessIdentifier];
    pid_t iframeProcess = [webView firstChildFrame]._processIdentifier;

    __block Vector<_WKProcessTerminationReason> reasons;
    RetainPtr<TestWKWebView> view = webView;
    navigationDelegate.get().webContentProcessDidTerminate = ^(WKWebView *, _WKProcessTerminationReason reason) {
        reasons.append(reason);
        [view reload];
    };

    kill(iframeProcess, SIGKILL);
    kill(mainFrameProcess, SIGKILL);
    EXPECT_TRUE(waitForProcessExitWithoutSpinningRunLoop(iframeProcess));
    EXPECT_TRUE(waitForProcessExitWithoutSpinningRunLoop(mainFrameProcess));
    RetainPtr<WKProcessPool> processPool = [webView configuration].processPool;
    EXPECT_TRUE([processPool _detectAndHandleTerminationForTesting:handleExitFirst == HandleExitFirst::Subframe ? iframeProcess : mainFrameProcess]);

    // Handle the other process's exit now if WebKit hasn't yet, so that it can't notify the client
    // later.
    [navigationDelegate waitForDidFinishNavigation];
    [processPool _detectAndHandleTerminationForTesting:handleExitFirst == HandleExitFirst::Subframe ? mainFrameProcess : iframeProcess];
    runFunctionsDispatchedToMainRunLoop();
    ASSERT_EQ(reasons.size(), 1u);
    EXPECT_EQ(reasons[0], _WKProcessTerminationReasonCrash);
    EXPECT_NE([webView _webProcessIdentifier], mainFrameProcess);
    EXPECT_NE([webView firstChildFrame]._processIdentifier, iframeProcess);
}

TEST(SiteIsolation, SubframeThenMainFrameProcessExitNotifiesOnce)
{
    runSubframeAndMainFrameProcessExitNotifyOnceTest(HandleExitFirst::Subframe);
}

TEST(SiteIsolation, MainFrameThenSubframeProcessExitNotifiesOnce)
{
    runSubframeAndMainFrameProcessExitNotifyOnceTest(HandleExitFirst::MainFrame);
}

TEST(SiteIsolation, TwoSubframeProcessExitsNotifyOnce)
{
    HTTPServer server({
        { "/example"_s, { "<!DOCTYPE html><iframe src='https://webkit.org/webkit'></iframe><iframe src='https://apple.com/apple'></iframe>"_s } },
        { "/webkit"_s, { "<!DOCTYPE html>webkit"_s } },
        { "/apple"_s, { "<!DOCTYPE html>apple"_s } },
    }, HTTPServer::Protocol::HttpsProxy);
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegateWithoutSharedProcess(server);
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    [navigationDelegate waitForDidFinishNavigation];
    RetainPtr<NSArray<_WKFrameTreeNode *>> childFrames = [webView mainFrame].childFrames;
    pid_t webKitProcess = [childFrames objectAtIndex:0].info._processIdentifier;
    pid_t appleProcess = [childFrames objectAtIndex:1].info._processIdentifier;
    EXPECT_NE(webKitProcess, appleProcess);

    __block unsigned terminationCount = 0;
    navigationDelegate.get().webContentProcessDidTerminate = ^(WKWebView *, _WKProcessTerminationReason) {
        ++terminationCount;
    };
    kill(webKitProcess, SIGKILL);
    kill(appleProcess, SIGKILL);
    EXPECT_TRUE(waitForProcessExitWithoutSpinningRunLoop(webKitProcess));
    EXPECT_TRUE(waitForProcessExitWithoutSpinningRunLoop(appleProcess));
    EXPECT_TRUE([[webView configuration].processPool _detectAndHandleTerminationForTesting:webKitProcess]);
    EXPECT_EQ(terminationCount, 0u);

    EXPECT_TRUE(Util::waitFor(^{
        return terminationCount > 0;
    }));
    // WebKit has already handled the other process's exit, through its connection or while
    // handling the coalesced termination event, so it can't notify the client later.
    EXPECT_FALSE([[webView configuration].processPool _detectAndHandleTerminationForTesting:appleProcess]);
    runFunctionsDispatchedToMainRunLoop();
    EXPECT_EQ(terminationCount, 1u);
}

TEST(SiteIsolation, PendingSubframeTerminationThenClientTerminationReportsRequestedByClient)
{
    HTTPServer server({
        { "/example"_s, { "<!DOCTYPE html><iframe src='https://webkit.org/webkit'></iframe>"_s } },
        { "/webkit"_s, { "<!DOCTYPE html>webkit"_s } },
    }, HTTPServer::Protocol::HttpsProxy);
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegateWithoutSharedProcess(server);
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    [navigationDelegate waitForDidFinishNavigation];
    pid_t iframeProcess = [webView firstChildFrame]._processIdentifier;

    __block Vector<_WKProcessTerminationReason> reasons;
    navigationDelegate.get().webContentProcessDidTerminate = ^(WKWebView *, _WKProcessTerminationReason reason) {
        reasons.append(reason);
    };
    kill(iframeProcess, SIGKILL);
    EXPECT_TRUE(waitForProcessExitWithoutSpinningRunLoop(iframeProcess));
    EXPECT_TRUE([[webView configuration].processPool _detectAndHandleTerminationForTesting:iframeProcess]);
    [webView _killWebContentProcessAndResetState];

    runFunctionsDispatchedToMainRunLoop();
    ASSERT_EQ(reasons.size(), 1u);
    EXPECT_EQ(reasons[0], _WKProcessTerminationReasonRequestedByClient);
}

TEST(SiteIsolation, PendingSubframeTerminationThenCancelledMainFrameNavigationNotifiesClient)
{
    HTTPServer server({
        { "/example"_s, { "<!DOCTYPE html><iframe src='https://webkit.org/webkit'></iframe><a href='https://apple.com/apple'>apple</a>"_s } },
        { "/webkit"_s, { "<!DOCTYPE html>webkit"_s } },
        { "/apple"_s, { "<!DOCTYPE html>apple"_s } },
    }, HTTPServer::Protocol::HttpsProxy);
    RetainPtr messageHandler = adoptNS([TestMessageHandler new]);
    RetainPtr configuration = server.httpsProxyConfiguration();
    disableSharedProcess(configuration.get());
    [[configuration userContentController] addScriptMessageHandler:messageHandler.get() name:@"testHandler"];
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(configuration, CGRectZero, true);
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    [navigationDelegate waitForDidFinishNavigation];
    pid_t iframeProcess = [webView firstChildFrame]._processIdentifier;

    __block unsigned terminationCount = 0;
    navigationDelegate.get().webContentProcessDidTerminate = ^(WKWebView *, _WKProcessTerminationReason) {
        ++terminationCount;
    };
    __block bool decidedPolicy = false;
    navigationDelegate.get().decidePolicyForNavigationAction = ^(WKNavigationAction *, void (^decisionHandler)(WKNavigationActionPolicy)) {
        EXPECT_EQ(terminationCount, 0u);
        decidedPolicy = true;
        decisionHandler(WKNavigationActionPolicyCancel);
    };

    // The page posts the message and requests the navigation policy in the same task, so WebKit
    // handles the policy request before it notifies the client of the coalesced termination.
    RetainPtr<WKProcessPool> processPool = [webView configuration].processPool;
    messageHandler.get().didReceiveScriptMessage = ^(NSString *) {
        kill(iframeProcess, SIGKILL);
        EXPECT_TRUE(waitForProcessExitWithoutSpinningRunLoop(iframeProcess));
        EXPECT_TRUE([processPool _detectAndHandleTerminationForTesting:iframeProcess]);
    };
    [webView evaluateJavaScript:@"window.webkit.messageHandlers.testHandler.postMessage('kill'); document.querySelector('a').click()" completionHandler:nil];
    Util::run(&decidedPolicy);

    runFunctionsDispatchedToMainRunLoop();
    EXPECT_EQ(terminationCount, 1u);
}

TEST(SiteIsolation, TerminateAllWebContentProcessesNotifiesOncePerPage)
{
    HTTPServer server({
        { "/example"_s, { "<!DOCTYPE html><iframe src='https://webkit.org/webkit'></iframe>"_s } },
        { "/apple"_s, { "<!DOCTYPE html><iframe src='https://webkit.org/webkit'></iframe>"_s } },
        { "/w3c"_s, { "<!DOCTYPE html><iframe src='https://webkit.org/webkit'></iframe>"_s } },
        { "/webkit"_s, { "<!DOCTYPE html>webkit"_s } },
    }, HTTPServer::Protocol::HttpsProxy);
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegateWithoutSharedProcess(server);
    webView.get().configuration.preferences.javaScriptCanOpenWindowsAutomatically = YES;
    RetainPtr uiDelegate = adoptNS([TestUIDelegate new]);
    [webView setUIDelegate:uiDelegate.get()];
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    [navigationDelegate waitForDidFinishNavigation];
    pid_t iframeProcess = [webView firstChildFrame]._processIdentifier;

    // The opened window keeps the iframe's process in the browsing context group while the opener
    // navigates, so the opener's new main frame process is created after it. Terminating processes
    // in creation order then terminates the opener's subframe process before its main frame
    // process.
    auto opened = openWindowFromFrame(webView.get(), uiDelegate.get(), @"https://apple.com/apple", [webView mainFrame].info);
    EXPECT_EQ([opened.webView firstChildFrame]._processIdentifier, iframeProcess);
    [webView evaluateJavaScript:@"location.href = 'https://w3.org/w3c'" completionHandler:nil];
    [navigationDelegate waitForDidFinishNavigation];
    EXPECT_EQ([webView firstChildFrame]._processIdentifier, iframeProcess);

    __block unsigned openerTerminationCount = 0;
    __block unsigned openedTerminationCount = 0;
    navigationDelegate.get().webContentProcessDidTerminate = ^(WKWebView *, _WKProcessTerminationReason) {
        ++openerTerminationCount;
    };
    opened.navigationDelegate.get().webContentProcessDidTerminate = ^(WKWebView *, _WKProcessTerminationReason) {
        ++openedTerminationCount;
    };
    [[webView configuration].processPool _terminateAllWebContentProcesses];

    runFunctionsDispatchedToMainRunLoop();
    EXPECT_EQ(openerTerminationCount, 1u);
    EXPECT_EQ(openedTerminationCount, 1u);
}

TEST(SiteIsolation, SubframeMemoryLimitKillThenMainFrameCrashReportsMainFrameCrash)
{
    HTTPServer server({
        { "/example"_s, { "<!DOCTYPE html><iframe src='https://webkit.org/webkit'></iframe>"_s } },
        { "/webkit"_s, { "<!DOCTYPE html>webkit"_s } },
    }, HTTPServer::Protocol::HttpsProxy);
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegateWithoutSharedProcess(server);
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    [navigationDelegate waitForDidFinishNavigation];
    pid_t mainFrameProcess = [webView _webProcessIdentifier];
    pid_t iframeProcess = [webView firstChildFrame]._processIdentifier;

    __block Vector<_WKProcessTerminationReason> reasons;
    navigationDelegate.get().webContentProcessDidTerminate = ^(WKWebView *, _WKProcessTerminationReason reason) {
        reasons.append(reason);
    };

    kill(mainFrameProcess, SIGKILL);
    EXPECT_TRUE(waitForProcessExitWithoutSpinningRunLoop(mainFrameProcess));
    EXPECT_TRUE([[webView configuration].processPool _requestWebProcessTerminationForTesting:iframeProcess reason:_WKProcessTerminationReasonExceededMemoryLimit]);

    runFunctionsDispatchedToMainRunLoop();
    ASSERT_EQ(reasons.size(), 1u);
    EXPECT_EQ(reasons[0], _WKProcessTerminationReasonCrash);
}

struct WebViewWithoutCrashHandler {
    RetainPtr<TestWKWebView> webView;
    RetainPtr<CrashCountingNavigationDelegate> navigationDelegate;
};

static WebViewWithoutCrashHandler siteIsolatedWebViewWithoutCrashHandler(const HTTPServer& server)
{
    RetainPtr configuration = server.httpsProxyConfiguration();
    enableSiteIsolation(configuration.get());
    disableSharedProcess(configuration.get());
    RetainPtr navigationDelegate = adoptNS([[CrashCountingNavigationDelegate alloc] initWithCrashHandler:NO]);
    [navigationDelegate allowAnyTLSCertificate];
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectMake(0, 0, 800, 600) configuration:configuration.get()]);
    webView.get().navigationDelegate = navigationDelegate.get();
    return { WTF::move(webView), WTF::move(navigationDelegate) };
}

static void killIframeProcessForMemoryLimit(TestWKWebView *webView)
{
    EXPECT_TRUE([webView.configuration.processPool _requestWebProcessTerminationForTesting:[webView firstChildFrame]._processIdentifier reason:_WKProcessTerminationReasonExceededMemoryLimit]);
}

enum class IframeProcessTermination : bool { MemoryLimitKill, Crash };

static void terminateIframeProcess(TestWKWebView *webView, IframeProcessTermination termination)
{
    switch (termination) {
    case IframeProcessTermination::MemoryLimitKill:
        killIframeProcessForMemoryLimit(webView);
        break;
    case IframeProcessTermination::Crash: {
        pid_t iframeProcess = [webView firstChildFrame]._processIdentifier;
        kill(iframeProcess, SIGKILL);
        EXPECT_TRUE(waitForProcessExitWithoutSpinningRunLoop(iframeProcess));
        EXPECT_TRUE([webView.configuration.processPool _detectAndHandleTerminationForTesting:iframeProcess]);
        break;
    }
    }
}

static void runSubframeTerminationReloadsOnceWhileIframeIsReinsertedTest(IframeProcessTermination termination)
{
    HTTPServer server({
        { "/example"_s, { "<!DOCTYPE html><iframe src='https://webkit.org/webkit'></iframe>"_s } },
        { "/webkit"_s, { "<!DOCTYPE html>webkit"_s } },
        { "/webkit2"_s, { "<!DOCTYPE html>webkit2"_s } },
    }, HTTPServer::Protocol::HttpsProxy);
    auto [webView, navigationDelegate] = siteIsolatedWebViewWithoutCrashHandler(server);
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    [navigationDelegate waitForDidFinishNavigation];
    EXPECT_EQ([navigationDelegate didStartProvisionalNavigationCount], 1u);

    terminateIframeProcess(webView.get(), termination);
    [navigationDelegate waitForDidFinishNavigation];
    EXPECT_EQ([navigationDelegate didStartProvisionalNavigationCount], 2u);

    terminateIframeProcess(webView.get(), termination);
    runFunctionsDispatchedToMainRunLoop();
    EXPECT_FALSE([webView isLoading]);
    EXPECT_EQ([navigationDelegate didStartProvisionalNavigationCount], 2u);

    pid_t terminatedProcess = [webView firstChildFrame]._processIdentifier;
    [webView evaluateJavaScript:@"document.querySelector('iframe').remove();"
        "const iframe = document.createElement('iframe');"
        "iframe.src = 'https://webkit.org/webkit2';"
        "document.body.appendChild(iframe)" completionHandler:nil];
    while (![webView firstChildFrame] || [webView firstChildFrame]._processIdentifier == terminatedProcess || [webView firstChildFrame]._processIdentifier == [webView _webProcessIdentifier])
        Util::spinRunLoop();
    terminateIframeProcess(webView.get(), termination);
    runFunctionsDispatchedToMainRunLoop();
    EXPECT_FALSE([webView isLoading]);
    EXPECT_EQ([navigationDelegate didStartProvisionalNavigationCount], 2u);
    EXPECT_EQ([navigationDelegate crashCount], 0u);
}

TEST(SiteIsolation, SubframeMemoryLimitKillReloadsOnceWhileIframeIsReinserted)
{
    runSubframeTerminationReloadsOnceWhileIframeIsReinsertedTest(IframeProcessTermination::MemoryLimitKill);
}

TEST(SiteIsolation, SubframeCrashReloadsOnceWhileIframeIsReinserted)
{
    runSubframeTerminationReloadsOnceWhileIframeIsReinsertedTest(IframeProcessTermination::Crash);
}

static void runSubframeTerminationDoesNotReloadFormSubmissionResultTest(IframeProcessTermination termination)
{
    size_t resultRequests { 0 };
    HTTPServer server(HTTPServer::UseCoroutines::Yes, [&](Connection connection) -> ConnectionTask {
        while (1) {
            auto request = co_await connection.awaitableReceiveHTTPRequest();
            auto path = HTTPServer::parsePath(request);
            if (path == "/result"_s) {
                ++resultRequests;
                co_await connection.awaitableSend(HTTPResponse("<!DOCTYPE html><iframe src='https://webkit.org/webkit'></iframe>"_s).serialize());
                continue;
            }
            if (path == "/webkit"_s) {
                co_await connection.awaitableSend(HTTPResponse("webkit"_s).serialize());
                continue;
            }
            EXPECT_FALSE(true);
        }
    }, HTTPServer::Protocol::HttpsProxy);
    auto [webView, navigationDelegate] = siteIsolatedWebViewWithoutCrashHandler(server);
    RetainPtr request = adoptNS([[NSMutableURLRequest alloc] initWithURL:[NSURL URLWithString:@"https://example.com/result"]]);
    [request setHTTPMethod:@"POST"];
    [request setHTTPBody:[@"field=value" dataUsingEncoding:NSUTF8StringEncoding]];
    [webView loadRequest:request.get()];
    [navigationDelegate waitForDidFinishNavigation];
    EXPECT_EQ(resultRequests, 1u);

    terminateIframeProcess(webView.get(), termination);
    runFunctionsDispatchedToMainRunLoop();
    EXPECT_FALSE([webView isLoading]);
    EXPECT_EQ(resultRequests, 1u);
    EXPECT_EQ([navigationDelegate didStartProvisionalNavigationCount], 1u);
}

TEST(SiteIsolation, SubframeMemoryLimitKillDoesNotReloadFormSubmissionResult)
{
    runSubframeTerminationDoesNotReloadFormSubmissionResultTest(IframeProcessTermination::MemoryLimitKill);
}

TEST(SiteIsolation, SubframeCrashDoesNotReloadFormSubmissionResult)
{
    runSubframeTerminationDoesNotReloadFormSubmissionResultTest(IframeProcessTermination::Crash);
}

TEST(SiteIsolation, HiddenPageReloadsAfterIframeCrashWhenVisible)
{
    size_t exampleRequests { 0 };
    HTTPServer server(HTTPServer::UseCoroutines::Yes, [&](Connection connection) -> ConnectionTask {
        while (1) {
            auto request = co_await connection.awaitableReceiveHTTPRequest();
            auto path = HTTPServer::parsePath(request);
            if (path == "/example"_s) {
                ++exampleRequests;
                co_await connection.awaitableSend(HTTPResponse("<!DOCTYPE html><iframe src='https://webkit.org/webkit'></iframe>"_s).serialize());
                continue;
            }
            if (path == "/webkit"_s) {
                co_await connection.awaitableSend(HTTPResponse("webkit"_s).serialize());
                continue;
            }
            EXPECT_FALSE(true);
        }
    }, HTTPServer::Protocol::HttpsProxy);
    auto [webView, navigationDelegate] = siteIsolatedWebViewWithoutCrashHandler(server);
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    [navigationDelegate waitForDidFinishNavigation];
    pid_t iframeProcess = [webView firstChildFrame]._processIdentifier;

    [webView removeFromSuperview];
    kill(iframeProcess, SIGKILL);
    EXPECT_TRUE(waitForProcessExitWithoutSpinningRunLoop(iframeProcess));
    EXPECT_TRUE([[webView configuration].processPool _detectAndHandleTerminationForTesting:iframeProcess]);
    runFunctionsDispatchedToMainRunLoop();
    EXPECT_FALSE([webView isLoading]);
    EXPECT_EQ(exampleRequests, 1u);

    [webView addToTestWindow];
    [navigationDelegate waitForDidFinishNavigation];
    EXPECT_EQ(exampleRequests, 2u);
    EXPECT_NE([webView firstChildFrame]._processIdentifier, iframeProcess);
    EXPECT_WK_STREQ([webView objectByEvaluatingJavaScript:@"document.body.textContent" inFrame:[webView firstChildFrame]], "webkit");
}

static std::pair<RetainPtr<TestWKWebView>, RetainPtr<TestNavigationDelegate>> siteIsolatedViewWithProcessCache(const HTTPServer& server, EnableBackForwardCache enableBackForwardCache = EnableBackForwardCache::No)
{
    RetainPtr processPoolConfiguration = adoptNS([[_WKProcessPoolConfiguration alloc] init]);
    processPoolConfiguration.get().usesWebProcessCache = YES;
    if (enableBackForwardCache == EnableBackForwardCache::No)
        processPoolConfiguration.get().pageCacheEnabled = NO;
    RetainPtr configuration = server.httpsProxyConfiguration();
    configuration.get().processPool = adoptNS([[WKProcessPool alloc] _initWithConfiguration:processPoolConfiguration.get()]).get();
    disableSharedProcess(configuration.get());
    if (enableBackForwardCache == EnableBackForwardCache::Yes)
        setFeatureEnabled(configuration.get(), @"MultiProcessBackForwardCacheEnabled", true);
    return siteIsolatedViewAndDelegate(configuration, CGRectMake(0, 0, 800, 600));
}

TEST(SiteIsolation, MainFrameCrashDoesNotCacheIframeProcesses)
{
    HTTPServer server({
        { "/example"_s, { "<!DOCTYPE html><iframe src='https://webkit.org/webkit'></iframe>"_s } },
        { "/webkit"_s, { "<!DOCTYPE html>webkit"_s } },
    }, HTTPServer::Protocol::HttpsProxy);
    auto [webView, navigationDelegate] = siteIsolatedViewWithProcessCache(server);
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    [navigationDelegate waitForDidFinishNavigation];
    pid_t mainFrameProcess = [webView _webProcessIdentifier];
    pid_t iframeProcess = [webView firstChildFrame]._processIdentifier;
    EXPECT_NE(iframeProcess, mainFrameProcess);

    kill(mainFrameProcess, SIGKILL);
    [navigationDelegate waitForWebContentProcessDidTerminate];
    EXPECT_TRUE(Util::waitFor([&] {
        return !processStillRunning(iframeProcess);
    }));
    EXPECT_EQ([[webView configuration].processPool _processCacheSize], 0u);

    [webView reload];
    [navigationDelegate waitForDidFinishNavigation];
    pid_t reloadedIframeProcess = [webView firstChildFrame]._processIdentifier;
    EXPECT_NE(reloadedIframeProcess, iframeProcess);
    EXPECT_NE(reloadedIframeProcess, [webView _webProcessIdentifier]);
}

TEST(SiteIsolation, MainFrameCrashDoesNotCacheSharedIframeProcess)
{
    HTTPServer server({
        { "/example"_s, { "<!DOCTYPE html><iframe src='https://webkit.org/webkit'></iframe>"_s } },
        { "/webkit"_s, { "<!DOCTYPE html>webkit"_s } },
    }, HTTPServer::Protocol::HttpsProxy);
    auto [webView, navigationDelegate] = siteIsolatedViewWithSharedProcess(server, EnableProcessCache::Yes);
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    [navigationDelegate waitForDidFinishNavigation];
    pid_t mainFrameProcess = [webView _webProcessIdentifier];
    pid_t sharedProcess = [webView firstChildFrame]._processIdentifier;
    EXPECT_NE(sharedProcess, mainFrameProcess);

    kill(mainFrameProcess, SIGKILL);
    [navigationDelegate waitForWebContentProcessDidTerminate];
    EXPECT_TRUE(Util::waitFor([&] {
        return !processStillRunning(sharedProcess);
    }));
    EXPECT_EQ([[webView configuration].processPool _processCacheSize], 0u);

    [webView reload];
    [navigationDelegate waitForDidFinishNavigation];
    EXPECT_NE([webView firstChildFrame]._processIdentifier, sharedProcess);
}

TEST(SiteIsolation, MainFrameCrashKeepsIframeProcessThatAnotherPageUses)
{
    HTTPServer server({
        { "/example"_s, { "<!DOCTYPE html><iframe src='https://webkit.org/webkit'></iframe>"_s } },
        { "/apple"_s, { "<!DOCTYPE html><iframe src='https://webkit.org/webkit'></iframe>"_s } },
        { "/webkit"_s, { "<!DOCTYPE html>webkit"_s } },
    }, HTTPServer::Protocol::HttpsProxy);
    auto [openerView, openerNavigationDelegate] = siteIsolatedViewWithProcessCache(server);
    openerView.get().configuration.preferences.javaScriptCanOpenWindowsAutomatically = YES;
    RetainPtr openerUIDelegate = adoptNS([TestUIDelegate new]);
    [openerView setUIDelegate:openerUIDelegate.get()];
    [openerView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    [openerNavigationDelegate waitForDidFinishNavigation];
    pid_t openerProcess = [openerView _webProcessIdentifier];
    pid_t iframeProcess = [openerView firstChildFrame]._processIdentifier;

    auto opened = openWindowFromFrame(openerView.get(), openerUIDelegate.get(), @"https://apple.com/apple", [openerView mainFrame].info);
    RetainPtr openedView = opened.webView;
    EXPECT_TRUE(Util::waitFor([&] {
        return [openedView firstChildFrame]._processIdentifier == iframeProcess;
    }));

    kill(openerProcess, SIGKILL);
    [openerNavigationDelegate waitForWebContentProcessDidTerminate];
    EXPECT_TRUE(processStillRunning(iframeProcess));
    [openerView reload];
    [openerNavigationDelegate waitForDidFinishNavigation];
    EXPECT_EQ([openerView firstChildFrame]._processIdentifier, iframeProcess);

    [openedView _close];
    [openerView _close];
    EXPECT_TRUE(Util::waitFor([&] {
        return !processStillRunning(iframeProcess);
    }));
}

TEST(SiteIsolation, CrashDuringBackForwardCacheRestoreDropsCachedChildren)
{
    HTTPServer server({
        { "/example"_s, { "<!DOCTYPE html><iframe src='https://webkit.org/webkit'></iframe>"_s } },
        { "/other"_s, { "<!DOCTYPE html>other"_s } },
        { "/webkit"_s, { "<!DOCTYPE html>webkit"_s } },
    }, HTTPServer::Protocol::HttpsProxy);
    auto [webView, navigationDelegate] = siteIsolatedViewWithProcessCache(server, EnableBackForwardCache::Yes);
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    [navigationDelegate waitForDidFinishNavigation];
    pid_t mainFrameProcess = [webView _webProcessIdentifier];
    pid_t iframeProcess = [webView firstChildFrame]._processIdentifier;

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/other"]]];
    [navigationDelegate waitForDidFinishNavigation];
    EXPECT_EQ([webView _webProcessIdentifier], mainFrameProcess);
    checkTopDocumentURLsInBackForwardCacheAtIndex(webView.get(), -1, 2, @"https://example.com/other");

    // Going back takes the cached iframe out of the cache entry until the main frame commits.
    [webView goBack];
    kill(mainFrameProcess, SIGKILL);
    EXPECT_TRUE(waitForProcessExitWithoutSpinningRunLoop(mainFrameProcess));
    EXPECT_TRUE([[webView configuration].processPool _detectAndHandleTerminationForTesting:mainFrameProcess]);

    EXPECT_TRUE(Util::waitFor([&] {
        return !processStillRunning(iframeProcess);
    }));
    EXPECT_EQ([[webView configuration].processPool _processCacheSize], 0u);
}

static void checkGoBackAfterMainFrameProcessIsTerminatedByClient(NSString *firstURL, NSString *secondURL)
{
    HTTPServer server({
        { "/first"_s, { "<!DOCTYPE html>first"_s } },
        { "/second"_s, { "<!DOCTYPE html>second"_s } },
    }, HTTPServer::Protocol::HttpsProxy);
    auto [webView, navigationDelegate] = siteIsolatedViewWithProcessCache(server);

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:firstURL]]];
    [navigationDelegate waitForDidFinishNavigation];
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:secondURL]]];
    [navigationDelegate waitForDidFinishNavigation];
    EXPECT_WK_STREQ([webView URL].absoluteString, secondURL);

    // The termination is reported synchronously, so the handler has to be in place before the process is killed.
    __block bool didTerminate = false;
    __block _WKProcessTerminationReason terminationReason = _WKProcessTerminationReasonCrash;
    navigationDelegate.get().webContentProcessDidTerminate = ^(WKWebView *, _WKProcessTerminationReason reason) {
        terminationReason = reason;
        didTerminate = true;
    };
    [webView _killWebContentProcessAndResetState];
    Util::run(&didTerminate);
    EXPECT_EQ(terminationReason, _WKProcessTerminationReasonRequestedByClient);

    [webView goBack];
    [navigationDelegate waitForDidFinishNavigation];
    EXPECT_WK_STREQ([webView URL].absoluteString, firstURL);
    EXPECT_WK_STREQ([webView objectByEvaluatingJavaScript:@"document.body.textContent"], "first");
}

TEST(SiteIsolation, GoBackSameSiteAfterMainFrameProcessIsTerminatedByClient)
{
    checkGoBackAfterMainFrameProcessIsTerminatedByClient(@"https://example.com/first", @"https://example.com/second");
}

TEST(SiteIsolation, GoBackCrossSiteAfterMainFrameProcessIsTerminatedByClient)
{
    checkGoBackAfterMainFrameProcessIsTerminatedByClient(@"https://example.com/first", @"https://webkit.org/second");
}

TEST(SiteIsolation, SharedProcessShutsDownWhenLastRemoteFrameIsRemoved)
{
    HTTPServer server({
        { "/example"_s, { "<!DOCTYPE html><body></body>"_s } },
        { "/webkit"_s, { "<script>alert('webkit')</script>"_s } },
        { "/w3c"_s, { "<script>alert('w3c')</script>"_s } },
    }, HTTPServer::Protocol::HttpsProxy);
    auto [webView, navigationDelegate] = siteIsolatedViewWithSharedProcess(server);

    EXPECT_EQ(0U, [webView.get().configuration.processPool _processCacheCapacity]);

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    [navigationDelegate waitForDidFinishNavigation];

    auto addTwoRemoteFrames = [&] {
        [webView evaluateJavaScript:
            @"window.f1 = document.createElement('iframe');"
            "document.body.appendChild(window.f1);"
            "window.f1.src = 'https://webkit.org/webkit';"
        completionHandler:nil];
        EXPECT_WK_STREQ([webView _test_waitForAlert], "webkit");
        [webView evaluateJavaScript:
            @"window.f2 = document.createElement('iframe');"
            "document.body.appendChild(window.f2);"
            "window.f2.src = 'https://w3.org/w3c';"
        completionHandler:nil];
        EXPECT_WK_STREQ([webView _test_waitForAlert], "w3c");
    };

    addTwoRemoteFrames();
    pid_t sharedProcess = [webView mainFrame].childFrames[0].info._processIdentifier;
    EXPECT_EQ(sharedProcess, [webView mainFrame].childFrames[1].info._processIdentifier);
    EXPECT_NE(sharedProcess, [webView mainFrame].info._processIdentifier);

    [webView evaluateJavaScript:@"window.f1.remove(); window.f2.remove();" completionHandler:nil];
    EXPECT_TRUE(Util::waitFor([&] {
        return !processStillRunning(sharedProcess);
    }));

    addTwoRemoteFrames();
    pid_t newSharedProcess = [webView mainFrame].childFrames[0].info._processIdentifier;
    EXPECT_EQ(newSharedProcess, [webView mainFrame].childFrames[1].info._processIdentifier);
    EXPECT_NE(newSharedProcess, [webView mainFrame].info._processIdentifier);
    EXPECT_NE(newSharedProcess, sharedProcess);
}

TEST(SiteIsolation, SharedProcessMostBasic)
{
    HTTPServer server({
        { "/example"_s, { "<!DOCTYPE html><iframe src='https://webkit.org/webkit'></iframe>"_s } },
        { "/webkit"_s, { "<!DOCTYPE html><iframe src='https://apple.com/apple'></iframe>"_s } },
        { "/apple"_s, { "hi"_s } }
    }, HTTPServer::Protocol::HttpsProxy);
    auto [webView, navigationDelegate] = siteIsolatedViewWithSharedProcess(server);
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    [navigationDelegate waitForDidFinishNavigation];

    checkFrameTreesInProcesses(webView.get(), {
        {
            "https://example.com"_s,
            { { RemoteFrame, { { RemoteFrame } } } }
        }, {
            RemoteFrame,
            { { "https://webkit.org"_s, { { "https://apple.com"_s } } } }
        },
    });
}

TEST(SiteIsolation, SharedProcessSameOrigin)
{
    HTTPServer server({
        { "/top"_s, { "<!DOCTYPE html><iframe src='./subframe'></iframe>"_s } },
        { "/subframe"_s, { "<!DOCTYPE html><p>hi</p>"_s } },
    }, HTTPServer::Protocol::HttpsProxy);
    auto [webView, navigationDelegate] = siteIsolatedViewWithSharedProcess(server);
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/top"]]];
    [navigationDelegate waitForDidFinishNavigation];

    checkFrameTreesInProcesses(webView.get(), {
        {
            "https://example.com"_s,
            { { "https://example.com"_s } },
        },
    });
}

TEST(SiteIsolation, SharedProcessExcludesLoopback)
{
    HTTPServer localServer({
        { "/local"_s, { "hi"_s } },
    }, HTTPServer::Protocol::Https);

    HTTPServer server({
        { "/example"_s, { makeString("<!DOCTYPE html><iframe src='https://webkit.org/webkit'></iframe><iframe src='https://apple.com/apple'></iframe><iframe src='https://127.0.0.1:"_s, localServer.port(), "/local'></iframe>"_s) } },
        { "/webkit"_s, { "hi"_s } },
        { "/apple"_s, { "hi"_s } },
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr navigationDelegate = adoptNS([TestNavigationDelegate new]);
    [navigationDelegate allowAnyTLSCertificate];
    RetainPtr storeConfiguration = adoptNS([[_WKWebsiteDataStoreConfiguration alloc] initNonPersistentConfiguration]);
    [storeConfiguration setHTTPSProxy:[NSURL URLWithString:[NSString stringWithFormat:@"https://127.0.0.1:%d/", server.port()]]];
    RetainPtr dataStore = adoptNS([[WKWebsiteDataStore alloc] _initWithConfiguration:storeConfiguration.get()]);
    [dataStore _setHighValueFraudTargetDomainsForTesting:@[]];
    RetainPtr viewConfiguration = adoptNS([WKWebViewConfiguration new]);
    [viewConfiguration setWebsiteDataStore:dataStore.get()];
    enableSiteIsolation(viewConfiguration.get());
    setFeatureEnabled(viewConfiguration.get(), @"SiteIsolationSharedProcessEnabled", true);
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectMake(0, 0, 800, 600) configuration:viewConfiguration.get()]);
    webView.get().navigationDelegate = navigationDelegate.get();

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    [navigationDelegate waitForDidFinishNavigation];

    checkFrameTreesInProcesses(webView.get(), {
        {
            "https://example.com"_s,
            { { RemoteFrame }, { RemoteFrame }, { RemoteFrame } }
        }, {
            RemoteFrame,
            { { "https://webkit.org"_s }, { "https://apple.com"_s }, { RemoteFrame } }
        }, {
            RemoteFrame,
            { { RemoteFrame }, { RemoteFrame }, { makeString("https://127.0.0.1:"_s, localServer.port()) } }
        },
    });
}

TEST(SiteIsolation, SharedProcessLoadIsolatedSiteInSubframeOfNewWindow)
{
    HTTPServer server({
        { "/opener"_s, { "<!DOCTYPE html><a href='javascript:window.open(`https://b.com/top`, `newWindow`);'>opener</a>"_s } },
        { "/top"_s, { "<!DOCTYPE html><iframe src='https://a.com/content'></iframe>"_s } },
        { "/content"_s, { "<!DOCTYPE html><p>hi</p>"_s } },
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewWithSharedProcess(server);
    webView.get().configuration.preferences.javaScriptCanOpenWindowsAutomatically = YES;

    __block auto *sharedNavigationDelegate = navigationDelegate.get();
    __block RetainPtr<TestWKWebView> opendWebView;
    RetainPtr uiDelegate = adoptNS([[TestUIDelegate new] init]);
    webView.get().UIDelegate = uiDelegate.get();
    uiDelegate.get().createWebViewWithConfiguration = ^(WKWebViewConfiguration *configuration, WKNavigationAction *action, WKWindowFeatures *windowFeatures) {
        opendWebView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectMake(0, 0, 400, 200) configuration:configuration]);
        opendWebView.get().navigationDelegate = sharedNavigationDelegate;
        return opendWebView.get();
    };

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://a.com/opener"]]];
    [navigationDelegate waitForDidFinishNavigation];

    checkFrameTreesInProcesses(webView.get(), { { "https://a.com"_s, } });

    [webView evaluateJavaScript:@"document.querySelector('a').click()" completionHandler:nil];
    [navigationDelegate waitForDidFinishNavigation];

    checkFrameTreesInProcesses(opendWebView.get(), {
        {
            "https://b.com"_s,
            { { RemoteFrame } },
        }, {
            RemoteFrame,
            { { "https://a.com"_s } },
        },
    });

    auto *mainFrameInfo = [webView mainFrame].info;
    auto *subFrameInfo = [opendWebView mainFrame].childFrames[0].info;
    EXPECT_STREQ("a.com", mainFrameInfo.request.URL.host.UTF8String);
    EXPECT_STREQ("b.com", [opendWebView mainFrame].info.request.URL.host.UTF8String);
    EXPECT_STREQ("a.com", subFrameInfo.request.URL.host.UTF8String);
    EXPECT_EQ(mainFrameInfo._processIdentifier, subFrameInfo._processIdentifier);
}

TEST(SiteIsolation, SharedProcessBasicNavigation)
{
    HTTPServer server({
        { "/example"_s, { "<iframe src='https://webkit.org/iframe'></iframe>"_s } },
        { "/iframe"_s, { "<script>fetch('/example')</script>"_s } },
        { "/alert_when_loaded"_s, { "<script>alert('loaded second iframe')</script>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewWithSharedProcess(server);
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    [navigationDelegate waitForDidFinishNavigation];

    [webView evaluateJavaScript:@"var iframe = document.createElement('iframe'); document.body.appendChild(iframe); iframe.src = 'https://webkit.org/alert_when_loaded'" completionHandler:nil];
    EXPECT_WK_STREQ([webView _test_waitForAlert], "loaded second iframe");

    checkFrameTreesInProcesses(webView.get(), {
        {
            "https://example.com"_s,
            { { RemoteFrame }, { RemoteFrame } }
        }, {
            RemoteFrame,
            { { "https://webkit.org"_s }, { "https://webkit.org"_s } }
        },
    });
}

TEST(SiteIsolation, SharedProcessWithWebsitePolicies)
{
    HTTPServer server({
        { "/example"_s, { "<iframe src='https://webkit.org/webkit'></iframe><iframe src='https://apple.com/apple'></iframe><iframe src='https://w3.org/w3c'></iframe>"_s } },
        { "/apple"_s, { "apple content"_s } },
        { "/webkit"_s, { "webkit content"_s } },
        { "/w3c"_s, { "w3c content"_s } },
        { "/alert_when_loaded"_s, { "<script>alert('loaded alert iframe')</script>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewWithSharedProcess(server);
    navigationDelegate.get().decidePolicyForNavigationActionWithPreferences = ^(WKNavigationAction *navigationAction, WKWebpagePreferences *preferences, void (^decisionHandler)(WKNavigationActionPolicy, WKWebpagePreferences *)) {
        if ([navigationAction.request.URL.host isEqual:@"apple.com"] || [navigationAction.request.URL.path isEqual:@"alert_when_loaded"])
            preferences._prefersIsolatedProcess = YES;
        decisionHandler(WKNavigationActionPolicyAllow, preferences);
    };
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    [navigationDelegate waitForDidFinishNavigation];

    checkFrameTreesInProcesses(webView.get(), {
        {
            "https://example.com"_s,
            { { RemoteFrame }, { RemoteFrame }, { RemoteFrame } }
        }, {
            RemoteFrame,
            { { "https://webkit.org"_s }, { RemoteFrame }, { "https://w3.org"_s } }
        }, {
            RemoteFrame,
            { { RemoteFrame }, { "https://apple.com"_s }, { RemoteFrame } }
        },
    });

    [webView evaluateJavaScript:@"document.body.appendChild(document.createElement('iframe')).src = 'https://w3.org/alert_when_loaded'" completionHandler:nil];
    EXPECT_WK_STREQ([webView _test_waitForAlert], "loaded alert iframe");

    checkFrameTreesInProcesses(webView.get(), {
        {
            "https://example.com"_s,
            { { RemoteFrame }, { RemoteFrame }, { RemoteFrame }, { RemoteFrame } }
        }, {
            RemoteFrame,
            { { "https://webkit.org"_s }, { RemoteFrame }, { "https://w3.org"_s }, { "https://w3.org"_s } }
        }, {
            RemoteFrame,
            { { RemoteFrame }, { "https://apple.com"_s }, { RemoteFrame }, { RemoteFrame } }
        },
    });
}

TEST(SiteIsolation, SharedProcessBasicWebProcessCache)
{
    HTTPServer server({
        { "/empty"_s, { ""_s } },
        { "/example"_s, { "<!DOCTYPE html><iframe src='https://webkit.org/webkit'></iframe><!DOCTYPE html><iframe src='https://apple.com/apple'></iframe>"_s } },
        { "/webkit"_s, { "webkit"_s } },
        { "/w3c"_s, { "w3c"_s } },
        { "/apple"_s, { "hi"_s } },
    }, HTTPServer::Protocol::HttpsProxy);
    auto [webView, navigationDelegate] = siteIsolatedViewWithSharedProcess(server, EnableProcessCache::Yes);
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    [navigationDelegate waitForDidFinishNavigation];

    checkFrameTreesInProcesses(webView.get(), {
        {
            "https://example.com"_s,
            { { RemoteFrame }, { RemoteFrame } }
        }, {
            RemoteFrame,
            { { "https://webkit.org"_s }, { "https://apple.com"_s } }
        },
    });
    auto mainFrameProcess = [webView mainFrame].info._processIdentifier;
    auto childFrameProcess1 = [webView mainFrame].childFrames[0].info._processIdentifier;
    auto childFrameProcess2 = [webView mainFrame].childFrames[1].info._processIdentifier;
    EXPECT_NE(childFrameProcess1, mainFrameProcess);
    EXPECT_EQ(childFrameProcess1, childFrameProcess2);

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://w3.org/example"]]];
    [navigationDelegate waitForDidFinishNavigation];

    checkFrameTreesInProcesses(webView.get(), {
        {
            "https://w3.org"_s,
            { { RemoteFrame }, { RemoteFrame } }
        }, {
            RemoteFrame,
            { { "https://webkit.org"_s }, { "https://apple.com"_s } }
        },
    });
    auto mainFrameProcessB = [webView mainFrame].info._processIdentifier;
    auto childFrameProcess1B = [webView mainFrame].childFrames[0].info._processIdentifier;
    auto childFrameProcess2B = [webView mainFrame].childFrames[1].info._processIdentifier;
    EXPECT_NE(mainFrameProcessB, mainFrameProcess);
    EXPECT_NE(childFrameProcess1B, childFrameProcess1);
    EXPECT_EQ(childFrameProcess1B, childFrameProcess2B);

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    [navigationDelegate waitForDidFinishNavigation];

    checkFrameTreesInProcesses(webView.get(), {
        {
            "https://example.com"_s,
            { { RemoteFrame }, { RemoteFrame } }
        }, {
            RemoteFrame,
            { { "https://webkit.org"_s }, { "https://apple.com"_s } }
        },
    });
    auto mainFrameProcessC = [webView mainFrame].info._processIdentifier;
    auto childFrameProcess1C = [webView mainFrame].childFrames[0].info._processIdentifier;
    auto childFrameProcess2C = [webView mainFrame].childFrames[1].info._processIdentifier;
    EXPECT_EQ(mainFrameProcessC, mainFrameProcess);
    EXPECT_EQ(childFrameProcess1C, childFrameProcess1);
    EXPECT_EQ(childFrameProcess2C, childFrameProcess2);
}

TEST(SiteIsolation, SharedProcessInProcessCacheAfterNavigation)
{
    HTTPServer server({
        { "/example"_s, { "<!DOCTYPE html><iframe src='https://webkit.org/webkit'></iframe><iframe src='https://apple.com/apple'></iframe><iframe src='https://w3.org/w3c'></iframe>"_s } },
        { "/other"_s, { "<!DOCTYPE html><iframe src='https://webkit.org/webkit'></iframe>"_s } },
        { "/plain"_s, { "<!DOCTYPE html><p>plain"_s } },
        { "/webkit"_s, { "webkit"_s } },
        { "/apple"_s, { "apple"_s } },
        { "/w3c"_s, { "w3c"_s } },
    }, HTTPServer::Protocol::HttpsProxy);
    auto [webView, navigationDelegate] = siteIsolatedViewWithSharedProcess(server, EnableProcessCache::Yes, nil, nil, nil, EnableBackForwardCache::Yes);

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    [navigationDelegate waitForDidFinishNavigation];

    __block bool finished = false;
    navigationDelegate.get().didFinishNavigation = ^(WKWebView *, WKNavigation *) {
        finished = true;
    };

    for (unsigned i = 0; i < 25; ++i) {
        [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://other.com/plain"]]];
        TestWebKitAPI::Util::run(&finished);
        finished = false;

        [webView goBack];
        TestWebKitAPI::Util::run(&finished);
        finished = false;

        [webView reload];
        Util::runFor(0.1_s);
        [webView reload];
        TestWebKitAPI::Util::run(&finished);
        finished = false;
    }
}

} // namespace TestWebKitAPI

#if USE(RUNNINGBOARD)
namespace TestWebKitAPI {

TEST(SiteIsolation, SharedProcessDropsPageLoadActivityAfterCrossSiteNavigation)
{
    HTTPServer server({
        { "/example"_s, { "<iframe src='https://webkit.org/webkit'>"_s } },
        { "/webkit"_s, { "webkit"_s } },
        { "/safari"_s, { "<body>safari</body>"_s } },
    }, HTTPServer::Protocol::HttpsProxy);
    auto [webView, navigationDelegate] = siteIsolatedViewWithSharedProcess(server, EnableProcessCache::No, nil, nil, nil, EnableBackForwardCache::Yes);

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    [navigationDelegate waitForDidFinishNavigation];

    checkFrameTreesInProcesses(webView.get(), {
        {
            "https://example.com"_s,
            { { RemoteFrame } }
        }, {
            RemoteFrame,
            { { "https://webkit.org"_s } }
        },
    });
    auto sharedProcess = [webView mainFrame].childFrames[0].info._processIdentifier;
    EXPECT_NE(sharedProcess, [webView mainFrame].info._processIdentifier);

    // Cross-site navigation. The example.com page enters the back/forward cache, which keeps the
    // old BrowsingContextGroup and webkit.org remote page alive.
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://apple.com/safari"]]];
    [navigationDelegate waitForDidFinishNavigation];

    // The shared process is still alive so the cached example.com page can be restored, but it
    // shouldn't be holding on to any page load activity.
    EXPECT_TRUE(processStillRunning(sharedProcess));
    EXPECT_EQ([WKWebView _suspendedRemotePageNetworkActivityCountForTesting], 0u);
}

} // namespace TestWebKitAPI
#endif

namespace TestWebKitAPI {

TEST(SiteIsolation, WebProcessCacheCrashWithZeroSharedProcess)
{
    HTTPServer server({
        { "/page"_s, { "<!DOCTYPE html><p>page"_s } },
    }, HTTPServer::Protocol::HttpsProxy);
    auto [webView, navigationDelegate] = siteIsolatedViewWithSharedProcess(server, EnableProcessCache::Yes);
    pid_t previousPID = 0;
    unsigned cacheSize = webView.get().configuration.processPool._processCacheCapacity;
    for (unsigned i = 0; i <= cacheSize + 1; ++i) {
        auto url = makeString("https://domain-"_s, i, ".com/page"_s);
        [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:url.createNSString().get()]]];
        [navigationDelegate waitForDidFinishNavigation];
        pid_t currentPID = [webView mainFrame].info._processIdentifier;
        EXPECT_NE(currentPID, previousPID);
        previousPID = currentPID;
    }
}

TEST(SiteIsolation, SharedProcessWebProcessCacheCanEvict)
{
    HTTPServer server({
        { "/empty"_s, { ""_s } },
        { "/example"_s, { "<!DOCTYPE html><iframe src='https://webkit.org/webkit'></iframe><!DOCTYPE html><iframe src='https://apple.com/apple'></iframe>"_s } },
        { "/webkit"_s, { "webkit"_s } },
        { "/apple"_s, { "hi"_s } },
    }, HTTPServer::Protocol::HttpsProxy);
    auto [webView, navigationDelegate] = siteIsolatedViewWithSharedProcess(server, EnableProcessCache::Yes);

    RetainPtr<WKProcessPool> processPool = webView.get().configuration.processPool;
    [processPool _setCachedProcessLifetimeForTesting:0];

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    [navigationDelegate waitForDidFinishNavigation];

    checkFrameTreesInProcesses(webView.get(), {
        {
            "https://example.com"_s,
            { { RemoteFrame }, { RemoteFrame } }
        }, {
            RemoteFrame,
            { { "https://webkit.org"_s }, { "https://apple.com"_s } }
        },
    });
    auto mainFrameProcess = [webView mainFrame].info._processIdentifier;
    auto childFrameProcess1 = [webView mainFrame].childFrames[0].info._processIdentifier;
    auto childFrameProcess2 = [webView mainFrame].childFrames[1].info._processIdentifier;
    EXPECT_NE(childFrameProcess1, mainFrameProcess);
    EXPECT_EQ(childFrameProcess1, childFrameProcess2);

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://w3.org/empty"]]];
    [navigationDelegate waitForDidFinishNavigation];

    checkFrameTreesInProcesses(webView.get(), { { "https://w3.org"_s, } });
    auto mainFrameProcessB = [webView mainFrame].info._processIdentifier;
    EXPECT_NE(mainFrameProcessB, mainFrameProcess);

    // No processes should be in the cache due to eviction timeout of 0.
    bool cacheIsEmpty = Util::waitFor([&] {
        return ![processPool _processCacheSize];
    });
    EXPECT_TRUE(cacheIsEmpty);
}

TEST(SiteIsolation, SharedProcessBasicWebProcessCacheCrash)
{
    HTTPServer server({
        { "/empty"_s, { ""_s } },
        { "/first"_s, { "<!DOCTYPE html><iframe src='https://webkit.org/webkit'></iframe><iframe src='https://w3.org/w3c'></iframe>"_s } },
        { "/second"_s, { "<!DOCTYPE html><iframe src='https://webkit.org/webkit'></iframe><iframe src='https://w3.org/w3c'></iframe>"_s } },
        { "/webkit"_s, { "webkit"_s } },
        { "/w3c"_s, { "w3c"_s } },
    }, HTTPServer::Protocol::HttpsProxy);
    auto [webView, navigationDelegate] = siteIsolatedViewWithSharedProcess(server, EnableProcessCache::Yes);
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/first"]]];
    [navigationDelegate waitForDidFinishNavigation];

    checkFrameTreesInProcesses(webView.get(), {
        {
            "https://example.com"_s,
            { { RemoteFrame }, { RemoteFrame } }
        }, {
            RemoteFrame,
            { { "https://webkit.org"_s }, { "https://w3.org"_s } }
        },
    });
    auto mainFrameProcess = [webView mainFrame].info._processIdentifier;
    auto childFrameProcess1 = [webView mainFrame].childFrames[0].info._processIdentifier;
    auto childFrameProcess2 = [webView mainFrame].childFrames[1].info._processIdentifier;
    EXPECT_NE(childFrameProcess1, mainFrameProcess);
    EXPECT_EQ(childFrameProcess1, childFrameProcess2);

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/second"]]];
    [navigationDelegate waitForDidFinishNavigation];

    checkFrameTreesInProcesses(webView.get(), {
        {
            "https://example.com"_s,
            { { RemoteFrame }, { RemoteFrame } }
        }, {
            RemoteFrame,
            { { "https://webkit.org"_s }, { "https://w3.org"_s } }
        },
    });

    auto mainFrameProcessB = [webView mainFrame].info._processIdentifier;
    auto childFrameProcess1B = [webView mainFrame].childFrames[0].info._processIdentifier;
    auto childFrameProcess2B = [webView mainFrame].childFrames[1].info._processIdentifier;
    EXPECT_EQ(mainFrameProcessB, mainFrameProcess);
    EXPECT_EQ(childFrameProcess1B, childFrameProcess1);
    EXPECT_EQ(childFrameProcess2B, childFrameProcess2);
}

TEST(SiteIsolation, SharedProcessWithResourceLoadStatistics)
{
    HTTPServer server({
        { "/example"_s, { "<iframe src='https://webkit.org/webkit'></iframe><iframe src='https://apple.com/apple'></iframe><iframe src='https://w3.org/w3c'></iframe>"_s } },
        { "/apple"_s, { "apple content"_s } },
        { "/webkit"_s, { "webkit content"_s } },
        { "/w3c"_s, { "w3c content"_s } },
        { "/alert_when_loaded"_s, { "<script>alert('loaded alert iframe')</script>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    NSURL *dataStoreRoot = [NSURL fileURLWithPath:[NSTemporaryDirectory() stringByAppendingPathComponent:@"SharedProcessWithResourceLoadStatisticsTestDataStore"] isDirectory:YES];
    NSURL *itpRoot = [NSURL fileURLWithPath:[NSTemporaryDirectory() stringByAppendingPathComponent:@"SharedProcessWithResourceLoadStatisticsTestITP"] isDirectory:YES];
    auto defaultFileManager = [NSFileManager defaultManager];
    [defaultFileManager removeItemAtPath:itpRoot.path error:nil];
    // Its recorded import would make a second run of this binary skip the import entirely.
    [defaultFileManager removeItemAtPath:dataStoreRoot.path error:nil];

    [defaultFileManager createDirectoryAtURL:itpRoot withIntermediateDirectories:YES attributes:nil error:nil];
    NSURL *itpDatabaseFile = [itpRoot URLByAppendingPathComponent:@"observations.db"];
    NSURL *sourceFile = [NSBundle.test_resourcesBundle URLForResource:@"basicITPDatabase" withExtension:@"db"];
    EXPECT_TRUE([defaultFileManager fileExistsAtPath:sourceFile.path]);
    [defaultFileManager copyItemAtPath:sourceFile.path toPath:itpDatabaseFile.path error:nil];
    EXPECT_TRUE([defaultFileManager fileExistsAtPath:itpDatabaseFile.path]);

    auto database = makeUniqueRef<WebCore::SQLiteDatabase>();
    EXPECT_TRUE(database->open(itpDatabaseFile.path));
    EXPECT_TRUE(database->executeCommand("UPDATE ObservedDomains SET hadUserInteraction = 1 WHERE registrableDomain = 'webkit.org'"_s));
    database->close();

    auto [webView, navigationDelegate] = siteIsolatedViewWithSharedProcess(server, EnableProcessCache::No, dataStoreRoot, itpRoot);
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    [navigationDelegate waitForDidFinishNavigation];

    checkFrameTreesInProcesses(webView.get(), {
        {
            "https://example.com"_s,
            { { RemoteFrame }, { RemoteFrame }, { RemoteFrame } }
        }, {
            RemoteFrame,
            { { RemoteFrame }, { "https://apple.com"_s }, { "https://w3.org"_s } }
        }, {
            RemoteFrame,
            { { "https://webkit.org"_s }, { RemoteFrame }, { RemoteFrame } }
        },
    });
}

TEST(SiteIsolation, PartitionWebProcessCache)
{
    HTTPServer server({
        { "/empty"_s, { ""_s } },
        { "/first"_s, { "<!DOCTYPE html><iframe src='https://webkit.org/webkit'></iframe>"_s } },
        { "/second"_s, { "<!DOCTYPE html><iframe src='https://example.com/empty'></iframe>"_s } },
        { "/webkit"_s, { "webkit"_s } },
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewWithSharedProcess(server, EnableProcessCache::Yes);
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/first"]]];
    [navigationDelegate waitForDidFinishNavigation];

    checkFrameTreesInProcesses(webView.get(), {
        {
            "https://example.com"_s,
            { { RemoteFrame } }
        }, {
            RemoteFrame,
            { { "https://webkit.org"_s } }
        },
    });
    auto mainFrameProcess = [webView mainFrame].info._processIdentifier;
    auto childFrameProcess = [webView mainFrame].childFrames[0].info._processIdentifier;
    EXPECT_NE(childFrameProcess, mainFrameProcess);

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example2.com/second"]]];
    [navigationDelegate waitForDidFinishNavigation];

    checkFrameTreesInProcesses(webView.get(), {
        {
            "https://example2.com"_s,
            { { RemoteFrame } }
        }, {
            RemoteFrame,
            { { "https://example.com"_s } }
        },
    });
    auto mainFrameProcessB = [webView mainFrame].info._processIdentifier;
    auto childFrameProcessB = [webView mainFrame].childFrames[0].info._processIdentifier;
    EXPECT_NE(mainFrameProcessB, mainFrameProcess);
    EXPECT_NE(childFrameProcessB, childFrameProcess);

    EXPECT_NE(mainFrameProcess, childFrameProcessB);
}

} // namespace TestWebKitAPI

#if PLATFORM(MAC)
namespace TestWebKitAPI {

TEST(SiteIsolation, SharedProcessAfterClick)
{
    HTTPServer server({
        { "/warmup"_s, { "<iframe src='https://w3.org/w3c'></iframe>"_s } },
        { "/example"_s, { "<iframe src='https://webkit.org/webkit'></iframe><iframe src='https://apple.com/apple'></iframe><iframe src='https://w3.org/w3c'></iframe>"_s } },
        { "/apple"_s, { "apple content"_s } },
        { "/webkit"_s, { "webkit content"_s } },
        { "/w3c"_s, { "w3c content"_s } },
    }, HTTPServer::Protocol::HttpsProxy);

    NSURL *dataStoreRoot = [NSURL fileURLWithPath:[NSTemporaryDirectory() stringByAppendingPathComponent:@"SharedProcessAfterClickDataStore"] isDirectory:YES];
    NSURL *itpRoot = [NSURL fileURLWithPath:[NSTemporaryDirectory() stringByAppendingPathComponent:@"SharedProcessAfterClickTestITP"] isDirectory:YES];
    auto defaultFileManager = [NSFileManager defaultManager];
    [defaultFileManager removeItemAtPath:itpRoot.path error:nil];
    // Its recorded import would make a second run of this binary skip the import entirely.
    [defaultFileManager removeItemAtPath:dataStoreRoot.path error:nil];

    [defaultFileManager createDirectoryAtURL:itpRoot withIntermediateDirectories:YES attributes:nil error:nil];
    NSURL *itpDatabaseFile = [itpRoot URLByAppendingPathComponent:@"observations.db"];
    NSURL *sourceFile = [NSBundle.test_resourcesBundle URLForResource:@"basicITPDatabase" withExtension:@"db"];
    EXPECT_TRUE([defaultFileManager fileExistsAtPath:sourceFile.path]);
    [defaultFileManager copyItemAtPath:sourceFile.path toPath:itpDatabaseFile.path error:nil];
    EXPECT_TRUE([defaultFileManager fileExistsAtPath:itpDatabaseFile.path]);

    auto [webView, navigationDelegate] = siteIsolatedViewWithSharedProcess(server, EnableProcessCache::No, dataStoreRoot, itpRoot);
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/warmup"]]];
    [navigationDelegate waitForDidFinishNavigation];

    checkFrameTreesInProcesses(webView.get(), {
        {
            "https://example.com"_s,
            { { RemoteFrame } }
        }, {
            RemoteFrame,
            { { "https://w3.org"_s } }
        },
    });

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://apple.com/apple"]]];
    [navigationDelegate waitForDidFinishNavigation];

    [webView sendClicksAtPoint:NSMakePoint(50, 50) numberOfClicks:1];
    [webView waitForPendingMouseEvents];

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    [navigationDelegate waitForDidFinishNavigation];

    checkFrameTreesInProcesses(webView.get(), {
        {
            "https://example.com"_s,
            { { RemoteFrame }, { RemoteFrame }, { RemoteFrame } }
        }, {
            RemoteFrame,
            { { "https://webkit.org"_s }, { RemoteFrame }, { "https://w3.org"_s } }
        }, {
            RemoteFrame,
            { { RemoteFrame }, { "https://apple.com"_s }, { RemoteFrame } }
        },
    });
}

TEST(SiteIsolation, SharedProcessAfterKeyDown)
{
    HTTPServer server({
        { "/webkit"_s, { "<iframe src='https://apple.com/apple'></iframe><iframe src='https://w3.org/w3c'></iframe>"_s } },
        { "/apple"_s, { "apple content"_s } },
        { "/w3c"_s, { "w3c content"_s } },
    }, HTTPServer::Protocol::HttpsProxy);

    NSURL *dataStoreRoot = [NSURL fileURLWithPath:[NSTemporaryDirectory() stringByAppendingPathComponent:@"SharedProcessAfterKeyDownDataStore"] isDirectory:YES];
    NSURL *itpRoot = [NSURL fileURLWithPath:[NSTemporaryDirectory() stringByAppendingPathComponent:@"SharedProcessAfterKeyDownTestITP"] isDirectory:YES];
    auto defaultFileManager = [NSFileManager defaultManager];
    [defaultFileManager removeItemAtPath:itpRoot.path error:nil];
    // Its recorded import would make a second run of this binary skip the import entirely.
    [defaultFileManager removeItemAtPath:dataStoreRoot.path error:nil];

    [defaultFileManager createDirectoryAtURL:itpRoot withIntermediateDirectories:YES attributes:nil error:nil];
    NSURL *itpDatabaseFile = [itpRoot URLByAppendingPathComponent:@"observations.db"];
    NSURL *sourceFile = [NSBundle.test_resourcesBundle URLForResource:@"basicITPDatabase" withExtension:@"db"];
    EXPECT_TRUE([defaultFileManager fileExistsAtPath:sourceFile.path]);
    [defaultFileManager copyItemAtPath:sourceFile.path toPath:itpDatabaseFile.path error:nil];
    EXPECT_TRUE([defaultFileManager fileExistsAtPath:itpDatabaseFile.path]);

    auto [webView, navigationDelegate] = siteIsolatedViewWithSharedProcess(server, EnableProcessCache::No, dataStoreRoot, itpRoot);
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://webkit.org/webkit"]]];
    [navigationDelegate waitForDidFinishNavigation];

    // Both subframe sites are new to the user, so they share one process.
    checkFrameTreesInProcesses(webView.get(), {
        {
            "https://webkit.org"_s,
            { { RemoteFrame }, { RemoteFrame } }
        }, {
            RemoteFrame,
            { { "https://apple.com"_s }, { "https://w3.org"_s } }
        },
    });

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://apple.com/apple"]]];
    [navigationDelegate waitForDidFinishNavigation];

    [webView typeCharacter:'n'];
    [webView waitForNextPresentationUpdate];

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://webkit.org/webkit"]]];
    [navigationDelegate waitForDidFinishNavigation];

    // The user has now used apple.com as a page, so it gets a process of its own rather than joining
    // w3.org, which it shared one with before.
    checkFrameTreesInProcesses(webView.get(), {
        {
            "https://webkit.org"_s,
            { { RemoteFrame }, { RemoteFrame } }
        }, {
            RemoteFrame,
            { { "https://apple.com"_s }, { RemoteFrame } }
        }, {
            RemoteFrame,
            { { RemoteFrame }, { "https://w3.org"_s } }
        },
    });
}

TEST(SiteIsolation, SharedProcessAfterUserInteractionInSharedProcesss)
{
    HTTPServer server({
        { "/warmup"_s, { "<iframe src='https://w3.org/w3c'></iframe>"_s } },
        { "/payload"_s, { "<iframe src='https://webkit.org/webkit'></iframe><iframe src='https://apple.com/apple'></iframe><iframe src='https://w3.org/w3c'></iframe>"_s } },
        { "/apple"_s, { "apple content"_s } },
        { "/webkit"_s, { "webkit content"_s } },
        { "/w3c"_s, { "w3c content"_s } },
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewWithSharedProcess(server);
    webView.get().configuration.preferences.javaScriptCanOpenWindowsAutomatically = YES;

    __block RetainPtr<TestWKWebView> opendWebView;
    RetainPtr uiDelegate = adoptNS([[TestUIDelegate new] init]);
    auto *sharedNavigationDelegate = navigationDelegate.get();
    webView.get().UIDelegate = uiDelegate.get();
    uiDelegate.get().createWebViewWithConfiguration = ^(WKWebViewConfiguration *configuration, WKNavigationAction *action, WKWindowFeatures *windowFeatures) {
        opendWebView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectMake(0, 0, 400, 200) configuration:configuration]);
        opendWebView.get().navigationDelegate = sharedNavigationDelegate;
        return opendWebView.get();
    };

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/warmup"]]];
    [navigationDelegate waitForDidFinishNavigation];

    checkFrameTreesInProcesses(webView.get(), {
        {
            "https://example.com"_s,
            { { RemoteFrame } }
        }, {
            RemoteFrame,
            { { "https://w3.org"_s } }
        },
    });

    [webView evaluateJavaScript:@"w = window.open('https://w3.org/w3c', 'newWindow')" completionHandler:nil];
    [navigationDelegate waitForDidFinishNavigation];

    EXPECT_EQ([webView mainFrame].childFrames.firstObject.info._processIdentifier, [opendWebView mainFrame].info._processIdentifier);

    [opendWebView sendClicksAtPoint:NSMakePoint(50, 50) numberOfClicks:1];
    [opendWebView waitForPendingMouseEvents];

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/payload"]]];
    [navigationDelegate waitForDidFinishNavigation];

    checkFrameTreesInProcesses(webView.get(), {
        {
            "https://example.com"_s,
            { { RemoteFrame }, { RemoteFrame }, { RemoteFrame } }
        }, {
            RemoteFrame,
            { { "https://webkit.org"_s }, { "https://apple.com"_s }, { "https://w3.org"_s } }
        },
    });
}

TEST(SiteIsolation, SharedProcessWebProcessCacheSharedProcessForSiteWithUserInteraction)
{
    HTTPServer server({
        { "/empty"_s, { ""_s } },
        { "/example"_s, { "<!DOCTYPE html><iframe src='https://webkit.org/webkit'></iframe><!DOCTYPE html><iframe src='https://apple.com/apple'></iframe>"_s } },
        { "/webkit"_s, { "webkit"_s } },
        { "/w3c"_s, { "w3c"_s } },
        { "/apple"_s, { "hi"_s } },
    }, HTTPServer::Protocol::HttpsProxy);
    auto [webView, navigationDelegate] = siteIsolatedViewWithSharedProcess(server, EnableProcessCache::Yes);
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    [navigationDelegate waitForDidFinishNavigation];

    checkFrameTreesInProcesses(webView.get(), {
        {
            "https://example.com"_s,
            { { RemoteFrame }, { RemoteFrame } }
        }, {
            RemoteFrame,
            { { "https://webkit.org"_s }, { "https://apple.com"_s } }
        },
    });
    auto mainFrameProcess = [webView mainFrame].info._processIdentifier;
    auto childFrameProcess1 = [webView mainFrame].childFrames[0].info._processIdentifier;
    auto childFrameProcess2 = [webView mainFrame].childFrames[1].info._processIdentifier;
    EXPECT_NE(childFrameProcess1, mainFrameProcess);
    EXPECT_EQ(childFrameProcess1, childFrameProcess2);

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://apple.com/apple"]]];
    [navigationDelegate waitForDidFinishNavigation];

    checkFrameTreesInProcesses(webView.get(), {
        {
            "https://apple.com"_s,
        },
    });
    auto mainFrameProcessB = [webView mainFrame].info._processIdentifier;
    EXPECT_NE(mainFrameProcessB, mainFrameProcess);

    [webView sendClicksAtPoint:NSMakePoint(50, 50) numberOfClicks:1];
    [webView waitForPendingMouseEvents];

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    [navigationDelegate waitForDidFinishNavigation];

    checkFrameTreesInProcesses(webView.get(), {
        {
            "https://example.com"_s,
            { { RemoteFrame }, { RemoteFrame } }
        }, {
            RemoteFrame,
            { { "https://webkit.org"_s }, { RemoteFrame } },
        }, {
            RemoteFrame,
            { { RemoteFrame }, { "https://apple.com"_s } },
        },
    });
    auto mainFrameProcessC = [webView mainFrame].info._processIdentifier;
    auto childFrameProcess1C = [webView mainFrame].childFrames[0].info._processIdentifier;
    auto childFrameProcess2C = [webView mainFrame].childFrames[1].info._processIdentifier;
    EXPECT_EQ(mainFrameProcessC, mainFrameProcess);
    // The cached shared process hosted apple.com, which is now an isolated site, so it is
    // discarded entirely rather than reused for webkit.org.
    EXPECT_NE(childFrameProcess1C, childFrameProcess1);
    EXPECT_NE(childFrameProcess2C, childFrameProcess2);
}

TEST(SiteIsolation, SharedProcessWithUserInteractionOverride)
{
    HTTPServer server({
        { "/example"_s, { "<iframe src='https://webkit.org/webkit'></iframe><iframe src='https://apple.com/apple'></iframe><iframe src='https://w3.org/w3c'></iframe>"_s } },
        { "/apple"_s, { "apple content"_s } },
        { "/webkit"_s, { "webkit content"_s } },
        { "/w3c"_s, { "w3c content"_s } },
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewWithSharedProcess(server, EnableProcessCache::No, nil, nil, @"apple.com");
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    [navigationDelegate waitForDidFinishNavigation];

    checkFrameTreesInProcesses(webView.get(), {
        {
            "https://example.com"_s,
            { { RemoteFrame }, { RemoteFrame }, { RemoteFrame } }
        }, {
            RemoteFrame,
            { { "https://webkit.org"_s }, { RemoteFrame }, { "https://w3.org"_s } }
        }, {
            RemoteFrame,
            { { RemoteFrame }, { "https://apple.com"_s }, { RemoteFrame } }
        }
    });
}

} // namespace TestWebKitAPI
#endif
#if PLATFORM(IOS_FAMILY)
namespace TestWebKitAPI {

static bool isLayerTreeFrozenInProcessForFrame(TestWKWebView *webView, WKFrameInfo *frame)
{
    __block bool done = false;
    __block bool result = false;
    [webView _isLayerTreeFrozenForFrame:frame._handle completionHandler:^(BOOL frozen) {
        result = frozen;
        done = true;
    }];
    Util::run(&done);
    return result;
}

TEST(SiteIsolation, ApplicationBackgroundStateReachesCrossSiteIframeProcesses)
{
    HTTPServer server({
        { "/mainframe"_s, { "<iframe src='https://b.com/subframe'></iframe>"_s } },
        { "/subframe"_s, { "subframe"_s } }
    }, HTTPServer::Protocol::HttpsProxy);
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegateWithoutSharedProcess(server);
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://a.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];
    [webView waitForNextPresentationUpdate];

    RetainPtr<WKFrameInfo> mainFrame = [webView mainFrame].info;
    RetainPtr childFrame = [webView firstChildFrame];
    EXPECT_NE([mainFrame _processIdentifier], [childFrame _processIdentifier]);
    EXPECT_FALSE(isLayerTreeFrozenInProcessForFrame(webView.get(), childFrame.get()));

    [NSNotificationCenter.defaultCenter postNotificationName:UIApplicationDidEnterBackgroundNotification object:UIApplication.sharedApplication userInfo:@{ @"isSuspendedUnderLock": @NO }];
    [NSNotificationCenter.defaultCenter postNotificationName:UISceneDidEnterBackgroundNotification object:[webView window].windowScene];
    while (!isLayerTreeFrozenInProcessForFrame(webView.get(), mainFrame.get()))
        Util::spinRunLoop();
    EXPECT_TRUE(isLayerTreeFrozenInProcessForFrame(webView.get(), childFrame.get()));

    [NSNotificationCenter.defaultCenter postNotificationName:UIApplicationWillEnterForegroundNotification object:UIApplication.sharedApplication userInfo:@{ @"isSuspendedUnderLock": @NO }];
    [NSNotificationCenter.defaultCenter postNotificationName:UISceneWillEnterForegroundNotification object:[webView window].windowScene];
    while (isLayerTreeFrozenInProcessForFrame(webView.get(), mainFrame.get()))
        Util::spinRunLoop();
    EXPECT_FALSE(isLayerTreeFrozenInProcessForFrame(webView.get(), childFrame.get()));
}

static bool hasVisibilityPropagationToProcess(TestWKWebView *webView, pid_t process)
{
    return [[webView _processIdentifiersWithVisibilityPropagationForTesting] containsObject:@(process)];
}

TEST(SiteIsolation, VisibilityPropagationKeepsIframeProcessAfterMainFrameProcessSwap)
{
    HTTPServer server({
        { "/example"_s, { "<!DOCTYPE html><iframe src='https://webkit.org/webkit'></iframe>"_s } },
        { "/apple"_s, { "<!DOCTYPE html><iframe src='https://webkit.org/webkit'></iframe>"_s } },
        { "/w3c"_s, { "<!DOCTYPE html><iframe src='https://webkit.org/webkit'></iframe>"_s } },
        { "/webkit"_s, { "<!DOCTYPE html>webkit"_s } },
    }, HTTPServer::Protocol::HttpsProxy);
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegateWithoutSharedProcess(server);
    webView.get().configuration.preferences.javaScriptCanOpenWindowsAutomatically = YES;
    RetainPtr uiDelegate = adoptNS([TestUIDelegate new]);
    [webView setUIDelegate:uiDelegate.get()];
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    [navigationDelegate waitForDidFinishNavigation];
    pid_t mainFrameProcess = [webView _webProcessIdentifier];
    pid_t iframeProcess = [webView firstChildFrame]._processIdentifier;
    EXPECT_TRUE(Util::waitFor([&] {
        return hasVisibilityPropagationToProcess(webView.get(), mainFrameProcess) && hasVisibilityPropagationToProcess(webView.get(), iframeProcess);
    }));

    // Keep webkit.org referenced in the browsing context group so webView's remote page for it
    // survives across the main-frame navigation instead of being torn down and recreated.
    auto opened = openWindowFromFrame(webView.get(), uiDelegate.get(), @"https://apple.com/apple", [webView mainFrame].info);
    EXPECT_EQ([opened.webView firstChildFrame]._processIdentifier, iframeProcess);
    [webView evaluateJavaScript:@"location.href = 'https://w3.org/w3c'" completionHandler:nil];
    [navigationDelegate waitForDidFinishNavigation];
    pid_t newMainFrameProcess = [webView _webProcessIdentifier];
    EXPECT_NE(newMainFrameProcess, mainFrameProcess);
    EXPECT_EQ([webView firstChildFrame]._processIdentifier, iframeProcess);

    EXPECT_TRUE(Util::waitFor([&] {
        return hasVisibilityPropagationToProcess(webView.get(), newMainFrameProcess);
    }));
    [webView waitForNextPresentationUpdate];
    EXPECT_TRUE(hasVisibilityPropagationToProcess(webView.get(), iframeProcess));
}

} // namespace TestWebKitAPI
#endif

namespace TestWebKitAPI {

TEST(SiteIsolation, AboutBlankIframesStayInProcessAfterCrossSiteNavigation)
{
    // A custom scheme is required: an HTTP(S) main resource load goes through the network process,
    // which consumes the main frame navigation initiator before any subframe can take it.
    RetainPtr configuration = adoptNS([WKWebViewConfiguration new]);
    RetainPtr handler = adoptNS([TestURLSchemeHandler new]);
    handler.get().startURLSchemeTaskHandler = ^(WKWebView *, id<WKURLSchemeTask> task) {
        if ([task.request.URL.host isEqualToString:@"example.com"])
            respond(task, "example");
        else if ([task.request.URL.host isEqualToString:@"webkit.org"])
            respond(task, "<iframe src='about:blank'></iframe><iframe src='about:blank'></iframe>");
        else
            EXPECT_TRUE(false);
    };
    [configuration setURLSchemeHandler:handler.get() forURLScheme:@"customscheme"];
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(configuration);

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"customscheme://example.com/main"]]];
    [navigationDelegate waitForDidFinishNavigation];
    pid_t examplePID = [webView _webProcessIdentifier];

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"customscheme://webkit.org/main"]]];
    [navigationDelegate waitForDidFinishNavigation];
    EXPECT_NE(examplePID, [webView _webProcessIdentifier]);

    checkFrameTreesInProcesses(webView.get(), {
        { "customscheme://webkit.org"_s,
            { { "customscheme://webkit.org"_s }, { "customscheme://webkit.org"_s } }
        },
    });
}

} // namespace TestWebKitAPI

#if PLATFORM(MAC) && USE(RUNNINGBOARD)
namespace TestWebKitAPI {

TEST(SiteIsolation, HidingViewDropsVisibleActivityAfterIFrameProcessCrash)
{
    // dropVisibleActivity() takes a foreground activity on machines with 4 or fewer cores.
    if (NSProcessInfo.processInfo.processorCount <= 4)
        return;

    HTTPServer server({
        { "/example"_s, { "<iframe src='https://webkit.org/iframe'></iframe>"_s } },
        { "/iframe"_s, { "hi"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server, CGRectMake(0, 0, 800, 600));
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    [navigationDelegate waitForDidFinishNavigation];

    EXPECT_TRUE(Util::waitFor([&] {
        return [[webView _processAssertionTypeForTesting] isEqualToString:@"foreground"];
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

    [webView removeFromSuperview];
    EXPECT_TRUE(Util::waitFor([&] {
        return [[webView _processAssertionTypeForTesting] isEqualToString:@"background"];
    }));
}

} // namespace TestWebKitAPI
#endif

namespace TestWebKitAPI {

TEST(SiteIsolation, MessagesToFrameInCrashedProcessDoNotGoToMainFrameProcess)
{
    HTTPServer server({
        { "/example"_s, { "<iframe src='https://webkit.org/iframe'></iframe>"_s } },
        { "/iframe"_s, { "hi"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server);
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    [navigationDelegate waitForDidFinishNavigation];

    RetainPtr<WKFrameInfo> iframe = [webView firstChildFrame];
    __block bool iframeProcessTerminated = false;
    navigationDelegate.get().webContentProcessDidTerminate = ^(WKWebView *, _WKProcessTerminationReason) {
        iframeProcessTerminated = true;
    };
    pid_t iframeProcess = [iframe _processIdentifier];
    ASSERT_GT(iframeProcess, 0);
    EXPECT_NE(iframeProcess, [webView _webProcessIdentifier]);
    kill(iframeProcess, SIGKILL);
    Util::run(&iframeProcessTerminated);

    // The main frame process would reply that the frame is not local. The terminated process cannot
    // reply, so the reply is canceled.
    __block RetainPtr<NSError> evaluationError;
    __block bool done = false;
    [webView evaluateJavaScript:@"window.location.href" inFrame:iframe.get() inContentWorld:WKContentWorld.pageWorld completionHandler:^(id, NSError *error) {
        evaluationError = error;
        done = true;
    }];
    Util::run(&done);
    EXPECT_WK_STREQ(evaluationError.get().domain, WKErrorDomain);
    EXPECT_EQ(evaluationError.get().code, WKErrorJavaScriptResultTypeIsUnsupported);
}

TEST(SiteIsolation, ReloadIFrameAfterItsProcessCrashed)
{
    HTTPServer server({
        { "/example"_s, { "<iframe src='https://webkit.org/iframe'></iframe>"_s } },
        { "/iframe"_s, { "<script>onload = () => alert('loaded iframe')</script>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server);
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

    checkFrameTreesInProcesses(webView.get(), {
        { "https://example.com"_s, { { RemoteFrame } } }
    });
    EXPECT_FALSE([webView _networkRequestsInProgress]);

    [webView evaluateJavaScript:@"document.querySelector('iframe').src = 'https://webkit.org/iframe'" completionHandler:nil];
    EXPECT_WK_STREQ([webView _test_waitForAlert], "loaded iframe");

    EXPECT_EQ([webView _webProcessIdentifier], mainFrameProcess);
    pid_t iframeProcess = [webView firstChildFrame]._processIdentifier;
    EXPECT_NE(iframeProcess, crashedProcess);
    EXPECT_NE(iframeProcess, mainFrameProcess);
    checkFrameTreesInProcesses(webView.get(), {
        { "https://example.com"_s, { { RemoteFrame } } },
        { RemoteFrame, { { "https://webkit.org"_s } } }
    });
    EXPECT_WK_STREQ([webView objectByEvaluatingJavaScript:@"location.href" inFrame:[webView firstChildFrame]], "https://webkit.org/iframe");
    EXPECT_TRUE(Util::waitFor([&] {
        return ![webView _networkRequestsInProgress];
    }));
}

TEST(SiteIsolation, NavigateIFrameToSrcDocAfterItsProcessCrashed)
{
    HTTPServer server({
        { "/example"_s, { "<iframe src='https://webkit.org/iframe'></iframe>"_s } },
        { "/iframe"_s, { "<script>onload = () => alert('loaded iframe')</script>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegateWithoutSharedProcess(server);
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

    // An about:srcdoc document loads in the process of the frame that started the navigation.
    [webView evaluateJavaScript:@"document.querySelector('iframe').srcdoc = '<script>alert(\\'loaded srcdoc\\')</script>'" completionHandler:nil];
    EXPECT_WK_STREQ([webView _test_waitForAlert], "loaded srcdoc");
    EXPECT_EQ([webView firstChildFrame]._processIdentifier, mainFrameProcess);
}

TEST(SiteIsolation, NavigateIFrameToDataURLAfterItsProcessCrashed)
{
    HTTPServer server({
        { "/example"_s, { "<iframe src='https://webkit.org/iframe'></iframe>"_s } },
        { "/iframe"_s, { "<script>onload = () => alert('loaded iframe')</script>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegateWithoutSharedProcess(server);
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    EXPECT_WK_STREQ([webView _test_waitForAlert], "loaded iframe");
    [navigationDelegate waitForDidFinishNavigation];

    pid_t crashedProcess = [webView firstChildFrame]._processIdentifier;
    ASSERT_GT(crashedProcess, 0);
    EXPECT_NE(crashedProcess, [webView _webProcessIdentifier]);

    __block bool iframeProcessTerminated = false;
    navigationDelegate.get().webContentProcessDidTerminate = ^(WKWebView *, _WKProcessTerminationReason) {
        iframeProcessTerminated = true;
    };
    kill(crashedProcess, SIGKILL);
    Util::run(&iframeProcessTerminated);

    // A navigation to a data: URL normally stays in the frame's process, but that process terminated.
    [webView evaluateJavaScript:@"document.querySelector('iframe').src = 'data:text/html,<script>alert(\\'loaded data\\')</script>'" completionHandler:nil];
    EXPECT_WK_STREQ([webView _test_waitForAlert], "loaded data");
    EXPECT_NE([webView firstChildFrame]._processIdentifier, crashedProcess);
}

TEST(SiteIsolation, CrashedIFrameProcessStopsPageNetworkRequestsInProgress)
{
    HTTPServer server({
        { "/example"_s, { "<iframe src='https://webkit.org/iframe'></iframe>"_s } },
        { "/iframe"_s, { "<script>fetch('/never-responds')</script>"_s } },
        { "/never-responds"_s, { HTTPResponse::Behavior::NeverSendResponse } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server);
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    [navigationDelegate waitForDidFinishNavigation];
    EXPECT_TRUE(Util::waitFor([&] {
        return [webView _networkRequestsInProgress];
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

    EXPECT_TRUE(Util::waitFor([&] {
        return ![webView _networkRequestsInProgress];
    }));
}

TEST(SiteIsolation, ProcessActivityGroup)
{
    HTTPServer server({
        { "/example"_s, { "<iframe src='https://apple.com/apple'></iframe>"_s } },
        { "/apple"_s, { "hello"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server, CGRectMake(0, 0, 800, 600));
    bool finishedLoading { false };
    navigationDelegate.get().didFinishNavigation = makeBlockPtr([&](WKWebView *, WKNavigation *navigation) {
#if PLATFORM(IOS_FAMILY_SIMULATOR)
        // In the Simulator, we are never taking an activity when the view is hidden and we are calling
        // -[WKWebViewConfiguration _setClientNavigationsRunAtForegroundPriority:YES], so we disable this check.
        EXPECT_EQ([navigation _processActivityGroupSizeForTesting], 0u);
#else
        EXPECT_EQ([navigation _processActivityGroupSizeForTesting], 2u);
#endif
        finishedLoading = true;
    }).get();
    [webView.get().configuration _setClientNavigationsRunAtForegroundPriority:YES];
    [webView setHidden:YES];
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    Util::run(&finishedLoading);
}

} // namespace TestWebKitAPI

#if PLATFORM(MAC) && USE(RUNNINGBOARD)
namespace TestWebKitAPI {

TEST(SiteIsolation, ProcessActivityGroupFollowsMainFrameProcessSwap)
{
    HTTPServer server({
        { "/example"_s, { "example"_s } },
        { "/webkit"_s, { "webkit"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server, CGRectMake(0, 0, 800, 600));
    [webView setHidden:YES];
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    [navigationDelegate waitForDidFinishNavigation];
    pid_t firstProcess = [webView _webProcessIdentifier];

    bool finishedLoading { false };
    navigationDelegate.get().didFinishNavigation = makeBlockPtr([&](WKWebView *, WKNavigation *) {
        EXPECT_NE([webView _webProcessIdentifier], firstProcess);
        EXPECT_WK_STREQ("foreground", [webView _processAssertionTypeForTesting]);
        finishedLoading = true;
    }).get();
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://webkit.org/webkit"]]];
    Util::run(&finishedLoading);
}

} // namespace TestWebKitAPI
#endif

namespace TestWebKitAPI {

TEST(SiteIsolation, OpenEmptySiteFromProcessWithNonEmptySite)
{
    HTTPServer server({
        { "/webkit"_s, { "hi"_s } },
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server);
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://webkit.org/webkit"]]];
    [navigationDelegate waitForDidFinishNavigation];
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"about:blank"]]];
    [navigationDelegate waitForDidFinishNavigation];
    RetainPtr uiDelegate = adoptNS([TestUIDelegate new]);
    RetainPtr<WKWebView> opened;
    __block bool openedFinishedLoading { false };
    RetainPtr openedNavigationDelegate = adoptNS([TestNavigationDelegate new]);
    [openedNavigationDelegate allowAnyTLSCertificate];
    openedNavigationDelegate.get().didFinishNavigation = ^(WKWebView *, WKNavigation *navigation) {
        openedFinishedLoading = true;
    };
    uiDelegate.get().createWebViewWithConfiguration = [&](WKWebViewConfiguration *configuration, WKNavigationAction *action, WKWindowFeatures *windowFeatures) {
        opened = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectZero configuration:configuration]);
        opened.get().navigationDelegate = openedNavigationDelegate.get();
        opened.get().UIDelegate = uiDelegate.get();
        return opened.get();
    };
    [webView setUIDelegate:uiDelegate.get()];

    [webView evaluateJavaScript:@"window.open()" completionHandler:nil];
    Util::run(&openedFinishedLoading);
}

TEST(SiteIsolation, ClearSiteDataClearsRemoteProcessMemoryCache)
{
    HTTPServer server({
        { "/example"_s, { "<iframe src='https://webkit.org/iframe'></iframe>"_s } },
        { "/iframe"_s, { "<script src='https://example.com/resource'></script>"
            "<script>window.onmessage = e => {"
            "   var s = document.createElement('script');"
            "   s.onload = function() { alert('reloaded'); };"
            "   s.src = 'https://example.com/resource';"
            "   document.body.appendChild(s);"
            "};</script>"_s } },
        { "/resource"_s, { { { "Content-Type"_s, "application/javascript"_s }, { "Cache-Control"_s, "max-age=3600"_s } }, "/* script */"_s } },
        { "/clear"_s, { { { "Content-Type"_s, "text/html"_s }, { "Clear-Site-Data"_s, "\"cache\""_s } }, "cleared"_s } },
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server);

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    [navigationDelegate waitForDidFinishNavigation];

    checkFrameTreesInProcesses(webView.get(), {
        { "https://example.com"_s,
            { { RemoteFrame } }
        }, { RemoteFrame,
            { { "https://webkit.org"_s } }
        },
    });

    auto requestCountAfterLoad = server.totalRequests();

    [webView callAsyncJavaScript:@"await fetch('/clear'); document.querySelector('iframe').contentWindow.postMessage('reload', '*');" arguments:nil inFrame:nil inContentWorld:WKContentWorld.pageWorld completionHandler:nil];
    EXPECT_WK_STREQ([webView _test_waitForAlert], "reloaded");

    EXPECT_EQ(server.totalRequests(), requestCountAfterLoad + 2u);
}

TEST(SiteIsolation, ProvisionalSubframeCommitAfterMainFrameSwapDoesNotCrash)
{
    // A cross-site subframe navigation is still provisional when the main frame commits cross-site:
    // didCommitProvisionalPage() wipes the page's frame targets, so the subframe's later commit finds
    // none. Without the fix the UI process aborts, so surviving to the end of this test is the point.
    // No inspector frontend is needed: frame targets are tracked whenever site isolation is enabled.
    HTTPServer server({
        { "/a"_s, { "<iframe src='https://b.com/subframe'></iframe>"_s } },
        { "/subframe"_s, { "subframe content"_s } },
        { "/held"_s, { "held subframe content"_s } },
        { "/c"_s, { "page c"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    // MultiProcessBackForwardCacheEnabled is load-bearing: without it the main-frame commit runs
    // removeChildFrames() and tears the provisional subframe down instead of suspending it, so no
    // late commit could ever arrive.
    auto *configuration = server.httpsProxyConfiguration();
    setFeatureEnabled(configuration, @"MultiProcessBackForwardCacheEnabled", true);
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(configuration);

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://a.com/a"]]];
    [navigationDelegate waitForDidFinishNavigationAndLoadInSubframe];

    checkFrameTreesInProcesses(webView.get(), {
        { "https://a.com"_s, { { RemoteFrame } } },
        { RemoteFrame, { { "https://b.com"_s } } },
    });

    pid_t subframePID = findFramePID(frameTrees(webView.get()).get(), FrameType::Remote);
    EXPECT_NE(subframePID, 0);

    // Hold the subframe's response so its ProvisionalFrameProxy and provisional inspector target
    // exist but cannot commit until we release it.
    bool didHoldSubframeResponse { false };
    BlockPtr<void(WKNavigationResponsePolicy)> releaseSubframeResponse;
    navigationDelegate.get().decidePolicyForNavigationResponse = makeBlockPtr([&](WKNavigationResponse *navigationResponse, void (^completionHandler)(WKNavigationResponsePolicy)) {
        if (!navigationResponse.forMainFrame && [navigationResponse.response.URL.absoluteString isEqualToString:@"https://d.com/held"]) {
            releaseSubframeResponse = makeBlockPtr(completionHandler);
            didHoldSubframeResponse = true;
            return;
        }
        completionHandler(WKNavigationResponsePolicyAllow);
    }).get();

    [webView evaluateJavaScript:@"location.href = 'https://d.com/held'" inFrame:[webView firstChildFrame] completionHandler:nil];
    Util::run(&didHoldSubframeResponse);

    // Commit a cross-site main-frame navigation while the subframe is still provisional. This is what
    // removes every frame target belonging to the page, including the held subframe's.
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://c.com/c"]]];
    [navigationDelegate waitForDidFinishNavigation];

    // Guard against passing vacuously: if the outgoing page were torn down rather than suspended,
    // there would be no subframe left to commit and the release below would be a no-op.
    EXPECT_TRUE(processStillRunning(subframePID));

    // Let the subframe commit into a page whose frame targets are gone.
    releaseSubframeResponse(WKNavigationResponsePolicyAllow);

    // Drain the commit IPC so a UI-process crash lands in-window.
    Util::runFor(0.5_s);

    EXPECT_WK_STREQ(@"https://c.com/c", [webView URL].absoluteString);
}

TEST(SiteIsolation, NonMainFrameProcessCrash)
{
    RetainPtr configuration = [WKWebViewConfiguration _test_configurationWithTestPlugInClassName:@"WebProcessPlugInWithInternals" configureJSCForTesting:YES];
    enableSiteIsolation(configuration.get());
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configuration.get()]);
    RetainPtr delegate = adoptNS([TestNavigationDelegate new]);
    __block Vector<_WKProcessTerminationReason> reasons;
    delegate.get().webContentProcessDidTerminate = ^(WKWebView *, _WKProcessTerminationReason reason) {
        reasons.append(reason);
    };
    [webView setNavigationDelegate:delegate.get()];

    auto html = "<script>onload = () => {"
    "var iframe = document.createElement('iframe');"
    "document.body.appendChild(iframe);"
    "iframe.src = 'http://localhost:' + window.location.port + '/iframe';"
    "}</script>"_s;

    HTTPServer server({
        { "/"_s, { html } },
        { "/iframe"_s, { "<script>alert(internals.getpid())</script>"_s } },
    });

    [webView loadRequest:server.request()];
    NSString *iframeProcessPort = [webView _test_waitForAlert];
    kill([iframeProcessPort intValue], 9);
    EXPECT_TRUE(Util::waitFor(^{
        return !reasons.isEmpty();
    }));
    runFunctionsDispatchedToMainRunLoop();
    ASSERT_EQ(reasons.size(), 1u);
    EXPECT_EQ(reasons[0], _WKProcessTerminationReasonCrash);
}

enum class KillIframeProcess : bool { WhileHiddenBeforeNavigation, DuringNavigation };

enum class MainFrameNavigation : bool { ProvisionalFromAPI, AwaitingPolicyFromWebProcess };

static void runMainFrameNavigationCancelsCrashReloadTest(KillIframeProcess killIframeProcess, MainFrameNavigation mainFrameNavigation)
{
    size_t exampleRequests { 0 };
    bool receivedDelayedRequest { false };
    HTTPServer server(HTTPServer::UseCoroutines::Yes, [&](Connection connection) -> ConnectionTask {
        while (1) {
            auto request = co_await connection.awaitableReceiveHTTPRequest();
            auto path = HTTPServer::parsePath(request);
            if (path == "/example"_s) {
                ++exampleRequests;
                co_await connection.awaitableSend(HTTPResponse("<!DOCTYPE html><iframe src='https://webkit.org/webkit'></iframe>"_s).serialize());
                continue;
            }
            if (path == "/webkit"_s) {
                co_await connection.awaitableSend(HTTPResponse("webkit"_s).serialize());
                continue;
            }
            if (path == "/delayed"_s) {
                // Never answered, so the main frame navigation stays provisional.
                receivedDelayedRequest = true;
                continue;
            }
            EXPECT_FALSE(true);
        }
    }, HTTPServer::Protocol::HttpsProxy);
    RetainPtr configuration = server.httpsProxyConfiguration();
    enableSiteIsolation(configuration.get());
    disableSharedProcess(configuration.get());
    RetainPtr navigationDelegate = adoptNS([[CrashCountingNavigationDelegate alloc] initWithCrashHandler:NO]);
    [navigationDelegate allowAnyTLSCertificate];
    __block BlockPtr<void(WKNavigationActionPolicy)> delayedNavigationDecisionHandler;
    if (mainFrameNavigation == MainFrameNavigation::AwaitingPolicyFromWebProcess) {
        navigationDelegate.get().decidePolicyForNavigationAction = ^(WKNavigationAction *action, void (^decisionHandler)(WKNavigationActionPolicy)) {
            if ([action.request.URL.path isEqualToString:@"/delayed"] && !delayedNavigationDecisionHandler) {
                delayedNavigationDecisionHandler = makeBlockPtr(decisionHandler);
                return;
            }
            decisionHandler(WKNavigationActionPolicyAllow);
        };
    }
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectMake(0, 0, 800, 600) configuration:configuration.get()]);
    [webView setNavigationDelegate:navigationDelegate.get()];
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    [navigationDelegate waitForDidFinishNavigation];
    EXPECT_EQ(exampleRequests, 1u);

    auto killIframeProcessForMemoryLimit = [&] {
        EXPECT_TRUE([[webView configuration].processPool _requestWebProcessTerminationForTesting:[webView firstChildFrame]._processIdentifier reason:_WKProcessTerminationReasonExceededMemoryLimit]);
        runFunctionsDispatchedToMainRunLoop();
    };
    if (killIframeProcess == KillIframeProcess::WhileHiddenBeforeNavigation) {
        [webView removeFromSuperview];
        killIframeProcessForMemoryLimit();
        EXPECT_FALSE([webView isLoading]);
        EXPECT_EQ(exampleRequests, 1u);
    }

    auto showViewOrKillIframeProcess = [&] {
        if (killIframeProcess == KillIframeProcess::WhileHiddenBeforeNavigation)
            [webView addToTestWindow];
        else
            killIframeProcessForMemoryLimit();
        runFunctionsDispatchedToMainRunLoop();
        EXPECT_EQ(exampleRequests, 1u);
    };

    switch (mainFrameNavigation) {
    case MainFrameNavigation::ProvisionalFromAPI:
        [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/delayed"]]];
        while (!receivedDelayedRequest)
            Util::spinRunLoop();
        showViewOrKillIframeProcess();
        EXPECT_WK_STREQ([webView URL].path, "/delayed");
        break;
    case MainFrameNavigation::AwaitingPolicyFromWebProcess:
        [webView evaluateJavaScript:@"location.href = '/delayed'" completionHandler:nil];
        while (!delayedNavigationDecisionHandler)
            Util::spinRunLoop();
        showViewOrKillIframeProcess();
        EXPECT_FALSE([webView isLoading]);
        delayedNavigationDecisionHandler(WKNavigationActionPolicyAllow);
        while (!receivedDelayedRequest)
            Util::spinRunLoop();
        runFunctionsDispatchedToMainRunLoop();
        EXPECT_WK_STREQ([webView URL].path, "/delayed");
        EXPECT_EQ(exampleRequests, 1u);
        break;
    }

    [webView stopLoading];
    [navigationDelegate waitForDidFailProvisionalNavigation];
    runFunctionsDispatchedToMainRunLoop();
    EXPECT_FALSE([webView isLoading]);
    EXPECT_EQ(exampleRequests, 1u);

    [webView removeFromSuperview];
    runFunctionsDispatchedToMainRunLoop();
    [webView addToTestWindow];
    runFunctionsDispatchedToMainRunLoop();
    EXPECT_FALSE([webView isLoading]);
    EXPECT_EQ(exampleRequests, 1u);
    EXPECT_EQ([navigationDelegate didStartProvisionalNavigationCount], 2u);
}

TEST(SiteIsolation, MainFrameNavigationCancelsDeferredCrashReload)
{
    runMainFrameNavigationCancelsCrashReloadTest(KillIframeProcess::WhileHiddenBeforeNavigation, MainFrameNavigation::ProvisionalFromAPI);
}

TEST(SiteIsolation, MainFrameNavigationAwaitingPolicyCancelsDeferredCrashReload)
{
    runMainFrameNavigationCancelsCrashReloadTest(KillIframeProcess::WhileHiddenBeforeNavigation, MainFrameNavigation::AwaitingPolicyFromWebProcess);
}

TEST(SiteIsolation, SubframeCrashDuringMainFrameNavigationDoesNotReload)
{
    runMainFrameNavigationCancelsCrashReloadTest(KillIframeProcess::DuringNavigation, MainFrameNavigation::ProvisionalFromAPI);
}

TEST(SiteIsolation, SubframeCrashWhileMainFrameNavigationAwaitsPolicyDoesNotReload)
{
    runMainFrameNavigationCancelsCrashReloadTest(KillIframeProcess::DuringNavigation, MainFrameNavigation::AwaitingPolicyFromWebProcess);
}

TEST(SiteIsolation, DeferredCrashReloadHappensAfterClientCancelsMainFrameNavigation)
{
    size_t exampleRequests { 0 };
    HTTPServer server(HTTPServer::UseCoroutines::Yes, [&](Connection connection) -> ConnectionTask {
        while (1) {
            auto request = co_await connection.awaitableReceiveHTTPRequest();
            auto path = HTTPServer::parsePath(request);
            if (path == "/example"_s) {
                ++exampleRequests;
                co_await connection.awaitableSend(HTTPResponse("<!DOCTYPE html><iframe src='https://webkit.org/webkit'></iframe>"_s).serialize());
                continue;
            }
            if (path == "/webkit"_s) {
                co_await connection.awaitableSend(HTTPResponse("webkit"_s).serialize());
                continue;
            }
            EXPECT_FALSE(true);
        }
    }, HTTPServer::Protocol::HttpsProxy);
    RetainPtr configuration = server.httpsProxyConfiguration();
    enableSiteIsolation(configuration.get());
    disableSharedProcess(configuration.get());
    RetainPtr navigationDelegate = adoptNS([[CrashCountingNavigationDelegate alloc] initWithCrashHandler:NO]);
    [navigationDelegate allowAnyTLSCertificate];
    __block BlockPtr<void(WKNavigationActionPolicy)> delayedNavigationDecisionHandler;
    navigationDelegate.get().decidePolicyForNavigationAction = ^(WKNavigationAction *action, void (^decisionHandler)(WKNavigationActionPolicy)) {
        if ([action.request.URL.path isEqualToString:@"/delayed"]) {
            delayedNavigationDecisionHandler = makeBlockPtr(decisionHandler);
            return;
        }
        decisionHandler(WKNavigationActionPolicyAllow);
    };
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectMake(0, 0, 800, 600) configuration:configuration.get()]);
    [webView setNavigationDelegate:navigationDelegate.get()];
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    [navigationDelegate waitForDidFinishNavigation];
    EXPECT_EQ(exampleRequests, 1u);

    [webView removeFromSuperview];
    EXPECT_TRUE([[webView configuration].processPool _requestWebProcessTerminationForTesting:[webView firstChildFrame]._processIdentifier reason:_WKProcessTerminationReasonExceededMemoryLimit]);
    runFunctionsDispatchedToMainRunLoop();
    EXPECT_FALSE([webView isLoading]);

    [webView evaluateJavaScript:@"location.href = '/delayed'" completionHandler:nil];
    while (!delayedNavigationDecisionHandler)
        Util::spinRunLoop();
    delayedNavigationDecisionHandler(WKNavigationActionPolicyCancel);

    [webView addToTestWindow];
    EXPECT_TRUE(Util::waitFor([&] {
        return exampleRequests > 1;
    }));
    EXPECT_EQ([navigationDelegate crashCount], 0u);
}

TEST(SiteIsolation, DeferredCrashReloadHappensAfterFragmentNavigation)
{
    size_t exampleRequests { 0 };
    HTTPServer server(HTTPServer::UseCoroutines::Yes, [&](Connection connection) -> ConnectionTask {
        while (1) {
            auto request = co_await connection.awaitableReceiveHTTPRequest();
            auto path = HTTPServer::parsePath(request);
            if (path == "/example"_s) {
                ++exampleRequests;
                co_await connection.awaitableSend(HTTPResponse("<!DOCTYPE html><iframe src='https://webkit.org/webkit'></iframe>"_s).serialize());
                continue;
            }
            if (path == "/webkit"_s) {
                co_await connection.awaitableSend(HTTPResponse("webkit"_s).serialize());
                continue;
            }
            EXPECT_FALSE(true);
        }
    }, HTTPServer::Protocol::HttpsProxy);
    RetainPtr configuration = server.httpsProxyConfiguration();
    enableSiteIsolation(configuration.get());
    disableSharedProcess(configuration.get());
    RetainPtr navigationDelegate = adoptNS([[CrashCountingNavigationDelegate alloc] initWithCrashHandler:NO]);
    [navigationDelegate allowAnyTLSCertificate];
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectMake(0, 0, 800, 600) configuration:configuration.get()]);
    [webView setNavigationDelegate:navigationDelegate.get()];
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    [navigationDelegate waitForDidFinishNavigation];
    EXPECT_EQ(exampleRequests, 1u);

    [webView removeFromSuperview];
    EXPECT_TRUE([[webView configuration].processPool _requestWebProcessTerminationForTesting:[webView firstChildFrame]._processIdentifier reason:_WKProcessTerminationReasonExceededMemoryLimit]);
    runFunctionsDispatchedToMainRunLoop();
    EXPECT_FALSE([webView isLoading]);
    EXPECT_EQ(exampleRequests, 1u);

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example#fragment"]]];
    [webView addToTestWindow];
    [navigationDelegate waitForDidFinishNavigation];
    EXPECT_EQ(exampleRequests, 2u);
}

enum class NavigationAwaitingPolicy : uint8_t { FragmentFromAPI, FragmentFromWebProcess, CancelledByClient, DownloadedByClient };
static void runCrashReloadAfterNavigationPolicyDecisionTest(KillIframeProcess killIframeProcess, NavigationAwaitingPolicy navigationAwaitingPolicy)
{
    size_t exampleRequests { 0 };
    HTTPServer server(HTTPServer::UseCoroutines::Yes, [&](Connection connection) -> ConnectionTask {
        while (1) {
            auto request = co_await connection.awaitableReceiveHTTPRequest();
            auto path = HTTPServer::parsePath(request);
            if (path == "/example"_s) {
                ++exampleRequests;
                co_await connection.awaitableSend(HTTPResponse("<!DOCTYPE html><iframe src='https://webkit.org/webkit'></iframe>"_s).serialize());
                continue;
            }
            if (path == "/webkit"_s) {
                co_await connection.awaitableSend(HTTPResponse("webkit"_s).serialize());
                continue;
            }
            if (path == "/download"_s) {
                co_await connection.awaitableSend(HTTPResponse("download"_s).serialize());
                continue;
            }
            EXPECT_FALSE(true);
        }
    }, HTTPServer::Protocol::HttpsProxy);
    auto [webView, navigationDelegate] = siteIsolatedWebViewWithoutCrashHandler(server);
    bool downloadStarted = false;
    bool* downloadStartedPtr = &downloadStarted;
    navigationDelegate.get().navigationActionDidBecomeDownload = ^(WKNavigationAction *, WKDownload *download) {
        *downloadStartedPtr = true;
        [download cancel:nil];
    };
    __block BlockPtr<void(WKNavigationActionPolicy)> delayedNavigationDecisionHandler;
    navigationDelegate.get().decidePolicyForNavigationAction = ^(WKNavigationAction *action, void (^decisionHandler)(WKNavigationActionPolicy)) {
        if (([action.request.URL.path isEqualToString:@"/delayed"] || [action.request.URL.path isEqualToString:@"/download"] || [action.request.URL.fragment isEqualToString:@"fragment"]) && !delayedNavigationDecisionHandler) {
            delayedNavigationDecisionHandler = makeBlockPtr(decisionHandler);
            return;
        }
        decisionHandler(WKNavigationActionPolicyAllow);
    };
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    [navigationDelegate waitForDidFinishNavigation];
    EXPECT_EQ(exampleRequests, 1u);

    if (killIframeProcess == KillIframeProcess::WhileHiddenBeforeNavigation) {
        [webView removeFromSuperview];
        killIframeProcessForMemoryLimit(webView.get());
        runFunctionsDispatchedToMainRunLoop();
        EXPECT_FALSE([webView isLoading]);
        EXPECT_EQ(exampleRequests, 1u);
    }

    switch (navigationAwaitingPolicy) {
    case NavigationAwaitingPolicy::FragmentFromAPI:
        [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example#fragment"]]];
        break;
    case NavigationAwaitingPolicy::FragmentFromWebProcess:
        [webView evaluateJavaScript:@"location.href = '#fragment'" completionHandler:nil];
        break;
    case NavigationAwaitingPolicy::CancelledByClient:
        [webView evaluateJavaScript:@"location.href = '/delayed'" completionHandler:nil];
        break;
    case NavigationAwaitingPolicy::DownloadedByClient:
        [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/download"]]];
        break;
    }
    while (!delayedNavigationDecisionHandler)
        Util::spinRunLoop();

    bool isFragmentNavigation = navigationAwaitingPolicy == NavigationAwaitingPolicy::FragmentFromAPI || navigationAwaitingPolicy == NavigationAwaitingPolicy::FragmentFromWebProcess;
    if (killIframeProcess == KillIframeProcess::WhileHiddenBeforeNavigation)
        [webView addToTestWindow];
    else {
        killIframeProcessForMemoryLimit(webView.get());
        runFunctionsDispatchedToMainRunLoop();
    }

    if (isFragmentNavigation) {
        // Fragment navigations do not supersede a crash reload, so the reload starts immediately without waiting for the policy decision.
        EXPECT_TRUE(Util::waitFor([&] {
            return [navigationDelegate didFinishNavigationCount] > 1;
        }));
        EXPECT_EQ(exampleRequests, 2u);
        EXPECT_EQ([navigationDelegate crashCount], 0u);
        delayedNavigationDecisionHandler(WKNavigationActionPolicyAllow);
        runFunctionsDispatchedToMainRunLoop();
        return;
    }

    // A cross-document navigation awaiting policy supersedes the crash reload when the reload comes due,
    // even if the client later cancels or downloads it.
    runFunctionsDispatchedToMainRunLoop();
    EXPECT_EQ(exampleRequests, 1u);

    delayedNavigationDecisionHandler(navigationAwaitingPolicy == NavigationAwaitingPolicy::DownloadedByClient ? WKNavigationActionPolicyDownload : WKNavigationActionPolicyCancel);
    if (navigationAwaitingPolicy == NavigationAwaitingPolicy::DownloadedByClient)
        Util::run(&downloadStarted);
    runFunctionsDispatchedToMainRunLoop();
    if (navigationAwaitingPolicy != NavigationAwaitingPolicy::DownloadedByClient)
        EXPECT_FALSE([webView isLoading]);
    EXPECT_EQ(exampleRequests, 1u);
    EXPECT_EQ([navigationDelegate didStartProvisionalNavigationCount], 1u);

    [webView removeFromSuperview];
    runFunctionsDispatchedToMainRunLoop();
    [webView addToTestWindow];
    runFunctionsDispatchedToMainRunLoop();
    if (navigationAwaitingPolicy != NavigationAwaitingPolicy::DownloadedByClient)
        EXPECT_FALSE([webView isLoading]);
    EXPECT_EQ(exampleRequests, 1u);
    EXPECT_EQ([navigationDelegate didStartProvisionalNavigationCount], 1u);
    EXPECT_EQ([navigationDelegate crashCount], 0u);
}

TEST(SiteIsolation, DeferredCrashReloadHappensAfterFragmentNavigationAwaitingPolicy)
{
    runCrashReloadAfterNavigationPolicyDecisionTest(KillIframeProcess::WhileHiddenBeforeNavigation, NavigationAwaitingPolicy::FragmentFromAPI);
}

TEST(SiteIsolation, SubframeCrashWhileFragmentNavigationAwaitsPolicyReloads)
{
    runCrashReloadAfterNavigationPolicyDecisionTest(KillIframeProcess::DuringNavigation, NavigationAwaitingPolicy::FragmentFromWebProcess);
}

TEST(SiteIsolation, DeferredCrashReloadCanceledWhenViewShownBeforeClientCancelsNavigation)
{
    runCrashReloadAfterNavigationPolicyDecisionTest(KillIframeProcess::WhileHiddenBeforeNavigation, NavigationAwaitingPolicy::CancelledByClient);
}

TEST(SiteIsolation, DeferredCrashReloadCanceledWhenViewShownBeforeClientDownloadsNavigation)
{
    runCrashReloadAfterNavigationPolicyDecisionTest(KillIframeProcess::WhileHiddenBeforeNavigation, NavigationAwaitingPolicy::DownloadedByClient);
}

TEST(SiteIsolation, SubframeCrashWhileMainFrameNavigationAwaitsPolicyDoesNotReloadAfterCancel)
{
    runCrashReloadAfterNavigationPolicyDecisionTest(KillIframeProcess::DuringNavigation, NavigationAwaitingPolicy::CancelledByClient);
}

static void runPostToCurrentURLWithFragmentSupersedesCrashReloadTest(KillIframeProcess killIframeProcess)
{
    size_t exampleGetRequests { 0 };
    size_t examplePostRequests { 0 };
    HTTPServer server(HTTPServer::UseCoroutines::Yes, [&](Connection connection) -> ConnectionTask {
        while (1) {
            auto request = co_await connection.awaitableReceiveHTTPRequest();
            auto path = HTTPServer::parsePath(request);
            if (path == "/example"_s) {
                if (spanHasPrefix(request.span(), "POST "_span)) {
                    ++examplePostRequests;
                    co_await connection.awaitableSend(HTTPResponse("posted"_s).serialize());
                    continue;
                }
                ++exampleGetRequests;
                co_await connection.awaitableSend(HTTPResponse("<!DOCTYPE html><form method='post'><input name='field' value='value'></form><iframe src='https://webkit.org/webkit'></iframe>"_s).serialize());
                continue;
            }
            if (path == "/webkit"_s) {
                co_await connection.awaitableSend(HTTPResponse("webkit"_s).serialize());
                continue;
            }
            EXPECT_FALSE(true);
        }
    }, HTTPServer::Protocol::HttpsProxy);
    auto [webView, navigationDelegate] = siteIsolatedWebViewWithoutCrashHandler(server);
    __block BlockPtr<void(WKNavigationActionPolicy)> delayedNavigationDecisionHandler;
    navigationDelegate.get().decidePolicyForNavigationAction = ^(WKNavigationAction *action, void (^decisionHandler)(WKNavigationActionPolicy)) {
        if ([action.request.HTTPMethod isEqualToString:@"POST"]) {
            delayedNavigationDecisionHandler = makeBlockPtr(decisionHandler);
            return;
        }
        decisionHandler(WKNavigationActionPolicyAllow);
    };
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example#section"]]];
    [navigationDelegate waitForDidFinishNavigation];
    EXPECT_EQ(exampleGetRequests, 1u);

    if (killIframeProcess == KillIframeProcess::WhileHiddenBeforeNavigation) {
        [webView removeFromSuperview];
        killIframeProcessForMemoryLimit(webView.get());
        runFunctionsDispatchedToMainRunLoop();
        EXPECT_FALSE([webView isLoading]);
    }

    // A form without an action posts to the document URL, fragment included. This replaces the document,
    // so it supersedes the crash reload even though the URL only differs from the current one in the fragment.
    [webView evaluateJavaScript:@"document.forms[0].submit()" completionHandler:nil];
    while (!delayedNavigationDecisionHandler)
        Util::spinRunLoop();

    if (killIframeProcess == KillIframeProcess::WhileHiddenBeforeNavigation)
        [webView addToTestWindow];
    else
        killIframeProcessForMemoryLimit(webView.get());
    runFunctionsDispatchedToMainRunLoop();
    runFunctionsDispatchedToMainRunLoop();
    EXPECT_FALSE([webView isLoading]);
    EXPECT_EQ(exampleGetRequests, 1u);

    delayedNavigationDecisionHandler(WKNavigationActionPolicyAllow);
    [navigationDelegate waitForDidFinishNavigation];
    EXPECT_EQ(examplePostRequests, 1u);
    EXPECT_EQ(exampleGetRequests, 1u);
    EXPECT_EQ([navigationDelegate didStartProvisionalNavigationCount], 2u);
}

TEST(SiteIsolation, DeferredCrashReloadCanceledWhenViewShownWhilePostToCurrentURLWithFragmentAwaitsPolicy)
{
    runPostToCurrentURLWithFragmentSupersedesCrashReloadTest(KillIframeProcess::WhileHiddenBeforeNavigation);
}

TEST(SiteIsolation, SubframeCrashWhilePostToCurrentURLWithFragmentAwaitsPolicyDoesNotReload)
{
    runPostToCurrentURLWithFragmentSupersedesCrashReloadTest(KillIframeProcess::DuringNavigation);
}

static bool hasProcessExited(pid_t pid)
{
    return kill(pid, 0) == -1 && errno == ESRCH;
}

TEST(SiteIsolation, ProcessLimitUnloadsAllProcessesOfLeastRecentlyVisiblePage)
{
    // Each view loads a page in to two processes.
    constexpr unsigned maxProcessCount = 10;
    unsigned maxViewsToCreate = maxProcessCount / 2;

    [WKProcessPool _setWebProcessCountLimit:maxProcessCount];

    HTTPServer::ResponseMap responses;
    responses.add("/subframe"_s, HTTPResponse("<body>subframe</body>"_s));
    for (unsigned i = 0; i < maxViewsToCreate; ++i)
        responses.add(makeString("/mainframe"_s, i), HTTPResponse(makeString("<iframe src='https://frame"_s, i, ".com/subframe'></iframe>"_s)));
    HTTPServer server(WTF::move(responses), HTTPServer::Protocol::HttpsProxy);

    auto loadCrossSitePage = [&](TestWKWebView *webView, TestNavigationDelegate *navigationDelegate, unsigned index) {
        [webView loadRequest:[NSURLRequest requestWithURL:adoptNS([[NSURL alloc] initWithString:[NSString stringWithFormat:@"https://main%u.com/mainframe%u", index, index]]).get()]];
        [navigationDelegate waitForDidFinishNavigation];
        RetainPtr childFrameHost = [NSString stringWithFormat:@"frame%u.com", index];
        EXPECT_TRUE(Util::waitFor([&] {
            return [[webView firstChildFrame].securityOrigin.host isEqualToString:childFrameHost.get()];
        }));
    };

    struct PageProcesses {
        pid_t mainFrame { 0 };
        pid_t remoteFrame { 0 };
    };
    auto processesForPage = [](TestWKWebView *webView) {
        PageProcesses processes { [webView _webProcessIdentifier], [webView firstChildFrame]._processIdentifier };
        EXPECT_NE(processes.mainFrame, 0);
        EXPECT_NE(processes.remoteFrame, 0);
        EXPECT_NE(processes.mainFrame, processes.remoteFrame);
        return processes;
    };

    // mainFrameOnlyPolicyViewAndDelegate() puts the view in a window, so this is visible.
    auto [visibleWebView, visibleNavigationDelegate] = mainFrameOnlyPolicyViewAndDelegate(server, ^(WKWebpagePreferences *) { });
    loadCrossSitePage(visibleWebView.get(), visibleNavigationDelegate.get(), 0);
    auto visibleProcesses = processesForPage(visibleWebView.get());

    __block RetainPtr<WKWebView> unloadedView;
    auto recordUnloadedView = ^(WKWebView *view, _WKProcessTerminationReason) {
        unloadedView = view;
    };
    [visibleNavigationDelegate setWebContentProcessDidTerminate:recordUnloadedView];

    RetainPtr nonVisibleNavigationDelegate = adoptNS([TestNavigationDelegate new]);
    [nonVisibleNavigationDelegate allowAnyTLSCertificate];
    [nonVisibleNavigationDelegate setWebContentProcessDidTerminate:recordUnloadedView];
    nonVisibleNavigationDelegate.get().decidePolicyForNavigationActionWithPreferences = ^(WKNavigationAction *, WKWebpagePreferences *preferences, void (^completionHandler)(WKNavigationActionPolicy, WKWebpagePreferences *)) {
        completionHandler(WKNavigationActionPolicyAllow, preferences);
    };

    RetainPtr nonVisibleConfiguration = server.httpsProxyConfiguration();
    enableSiteIsolation(nonVisibleConfiguration.get());

    Vector<RetainPtr<TestWKWebView>> nonVisibleViews;
    Vector<PageProcesses> nonVisibleProcesses;
    while (!unloadedView && nonVisibleViews.size() + 1 < maxViewsToCreate) {
        RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectMake(0, 0, 800, 600) configuration:nonVisibleConfiguration.get() addToWindow:NO]);
        webView.get().navigationDelegate = nonVisibleNavigationDelegate.get();
        loadCrossSitePage(webView.get(), nonVisibleNavigationDelegate.get(), nonVisibleViews.size() + 1);
        nonVisibleProcesses.append(processesForPage(webView.get()));
        nonVisibleViews.append(WTF::move(webView));
    }

    // The least recently visible page was the one unloaded, not the visible one. All of its
    // processes should be dead.
    EXPECT_NOT_NULL(unloadedView.get());
    EXPECT_EQ(unloadedView.get(), nonVisibleViews[0].get());
    EXPECT_EQ([nonVisibleViews[0] _webProcessIdentifier], 0);
    EXPECT_TRUE(Util::waitFor([&] {
        return hasProcessExited(nonVisibleProcesses[0].mainFrame);
    }));
    EXPECT_TRUE(Util::waitFor([&] {
        return hasProcessExited(nonVisibleProcesses[0].remoteFrame);
    }));

    // The visible page should still be running.
    EXPECT_EQ([visibleWebView _webProcessIdentifier], visibleProcesses.mainFrame);
    EXPECT_EQ([visibleWebView firstChildFrame]._processIdentifier, visibleProcesses.remoteFrame);
    EXPECT_FALSE(hasProcessExited(visibleProcesses.mainFrame));
    EXPECT_FALSE(hasProcessExited(visibleProcesses.remoteFrame));

    // Every page newer than the victim kept both of its processes too.
    for (size_t i = 1; i < nonVisibleViews.size(); ++i) {
        EXPECT_EQ([nonVisibleViews[i] _webProcessIdentifier], nonVisibleProcesses[i].mainFrame);
        EXPECT_FALSE(hasProcessExited(nonVisibleProcesses[i].mainFrame));
        EXPECT_FALSE(hasProcessExited(nonVisibleProcesses[i].remoteFrame));
    }

    [WKProcessPool _setWebProcessCountLimit:0];
}

static Vector<double> preferredRenderingUpdateIntervals(TestWKWebView *webView)
{
    Vector<double> result;
    __block bool done { false };
    __block Vector<double>* values = &result;
    [webView _preferredRenderingUpdateIntervalsForTesting:^(NSArray<NSNumber *> *intervals) {
        for (NSNumber *interval in intervals)
            values->append(interval.doubleValue);
        done = true;
    }];
    TestWebKitAPI::Util::run(&done);
    return result;
}

TEST(SiteIsolation, DisplayRefreshRateReachesSubframeProcess)
{
    HTTPServer server({
        { "/example"_s, { "<iframe src='https://webkit.org/webkit'></iframe>"_s } },
        { "/webkit"_s, { "<p>hi</p>"_s } },
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server, CGRectMake(0, 0, 800, 600));
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    [navigationDelegate waitForDidFinishNavigation];

    checkFrameTreesInProcesses(webView.get(), {
        { "https://example.com"_s, { { RemoteFrame } } },
        { RemoteFrame, { { "https://webkit.org"_s } } }
    });

    [webView _setDisplayForTesting:1 nominalFramesPerSecond:120];
    auto fastIntervals = preferredRenderingUpdateIntervals(webView.get());
    EXPECT_EQ(fastIntervals.size(), 2u);
    for (auto interval : fastIntervals)
        EXPECT_EQ(interval, fastIntervals[0]);

    [webView _setDisplayForTesting:2 nominalFramesPerSecond:30];
    auto slowIntervals = preferredRenderingUpdateIntervals(webView.get());
    EXPECT_EQ(slowIntervals.size(), 2u);
    for (auto interval : slowIntervals)
        EXPECT_EQ(interval, slowIntervals[0]);

    EXPECT_NE(slowIntervals[0], fastIntervals[0]);
}

enum class SiteIsolationHighValueFraudTargetDomainsEnabled : bool { No, Yes };

static std::pair<RetainPtr<TestWKWebView>, RetainPtr<TestNavigationDelegate>> siteIsolatedViewWithHighValueFraudTargetDomains(const HTTPServer& server, NSArray<NSString *> *domains, SiteIsolationHighValueFraudTargetDomainsEnabled enabled)
{
    RetainPtr navigationDelegate = adoptNS([TestNavigationDelegate new]);
    [navigationDelegate allowAnyTLSCertificate];

    RetainPtr storeConfiguration = adoptNS([[_WKWebsiteDataStoreConfiguration alloc] initNonPersistentConfiguration]);
    [storeConfiguration setHTTPSProxy:[NSURL URLWithString:[NSString stringWithFormat:@"https://127.0.0.1:%d/", server.port()]]];
    RetainPtr dataStore = adoptNS([[WKWebsiteDataStore alloc] _initWithConfiguration:storeConfiguration.get()]);

    // Stand in for the list WebPrivacy would have delivered, which is unavailable in tests.
    [dataStore _setHighValueFraudTargetDomainsForTesting:domains];

    RetainPtr viewConfiguration = adoptNS([WKWebViewConfiguration new]);
    [viewConfiguration setWebsiteDataStore:dataStore.get()];
    enableSiteIsolation(viewConfiguration.get());
    setFeatureEnabled(viewConfiguration.get(), @"SiteIsolationSharedProcessEnabled", true);
    setFeatureEnabled(viewConfiguration.get(), @"SiteIsolationHighValueFraudTargetDomainsEnabled", enabled == SiteIsolationHighValueFraudTargetDomainsEnabled::Yes);

    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectMake(0, 0, 800, 600) configuration:viewConfiguration.get()]);
    webView.get().navigationDelegate = navigationDelegate.get();
    return { WTF::move(webView), WTF::move(navigationDelegate) };
}

static HTTPServer serverWithTwoCrossSiteFrames()
{
    return HTTPServer({
        { "/example"_s, { "<!DOCTYPE html><iframe src='https://b.com/frame'></iframe><iframe src='https://c.com/frame'></iframe>"_s } },
        { "/frame"_s, { "hi"_s } },
    }, HTTPServer::Protocol::HttpsProxy);
}

TEST(SiteIsolation, SharedProcessExcludesHighValueFraudTargetDomains)
{
    auto server = serverWithTwoCrossSiteFrames();
    auto [webView, navigationDelegate] = siteIsolatedViewWithHighValueFraudTargetDomains(server, @[@"b.com"], SiteIsolationHighValueFraudTargetDomainsEnabled::Yes);

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    [navigationDelegate waitForDidFinishNavigation];

    // b.com is on the high-value fraud target domains list, so it gets its own process rather than
    // joining c.com in the shared process.
    checkFrameTreesInProcesses(webView.get(), {
        { "https://example.com"_s, { { RemoteFrame }, { RemoteFrame } } },
        { RemoteFrame, { { "https://b.com"_s }, { RemoteFrame } } },
        { RemoteFrame, { { RemoteFrame }, { "https://c.com"_s } } },
    });
}

TEST(SiteIsolation, SharedProcessIgnoresHighValueFraudTargetDomainsWhenDisabled)
{
    auto server = serverWithTwoCrossSiteFrames();
    auto [webView, navigationDelegate] = siteIsolatedViewWithHighValueFraudTargetDomains(server, @[@"b.com"], SiteIsolationHighValueFraudTargetDomainsEnabled::No);

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    [navigationDelegate waitForDidFinishNavigation];

    // The list is populated but the preference is off, so b.com is still allowed to share a process.
    checkFrameTreesInProcesses(webView.get(), {
        { "https://example.com"_s, { { RemoteFrame }, { RemoteFrame } } },
        { RemoteFrame, { { "https://b.com"_s }, { "https://c.com"_s } } },
    });
}

#if USE(APPLE_INTERNAL_SDK) && __has_include(<WebKitAdditions/WebPrivacyHelpersAdditions.mm>)
TEST(SiteIsolation, SharedProcessExcludesEmbeddedHighValueFraudTargetDomains)
{
    HTTPServer server({
        { "/example"_s, { "<!DOCTYPE html><iframe src='https://example.com/frame'></iframe><iframe src='https://c.com/frame'></iframe>"_s } },
        { "/frame"_s, { "hi"_s } },
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr navigationDelegate = adoptNS([TestNavigationDelegate new]);
    [navigationDelegate allowAnyTLSCertificate];

    RetainPtr storeConfiguration = adoptNS([[_WKWebsiteDataStoreConfiguration alloc] initNonPersistentConfiguration]);
    [storeConfiguration setHTTPSProxy:[NSURL URLWithString:[NSString stringWithFormat:@"https://127.0.0.1:%d/", server.port()]]];
    RetainPtr dataStore = adoptNS([[WKWebsiteDataStore alloc] _initWithConfiguration:storeConfiguration.get()]);

    RetainPtr viewConfiguration = adoptNS([WKWebViewConfiguration new]);
    [viewConfiguration setWebsiteDataStore:dataStore.get()];
    enableSiteIsolation(viewConfiguration.get());
    setFeatureEnabled(viewConfiguration.get(), @"SiteIsolationSharedProcessEnabled", true);
    setFeatureEnabled(viewConfiguration.get(), @"SiteIsolationHighValueFraudTargetDomainsEnabled", true);

    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectMake(0, 0, 800, 600) configuration:viewConfiguration.get()]);
    webView.get().navigationDelegate = navigationDelegate.get();

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://a.com/example"]]];
    [navigationDelegate waitForDidFinishNavigation];

    // example.com is in the embedded DAFSA fallback list, so it is isolated even without WebPrivacy.
    checkFrameTreesInProcesses(webView.get(), {
        { "https://a.com"_s, { { RemoteFrame }, { RemoteFrame } } },
        { RemoteFrame, { { "https://example.com"_s }, { RemoteFrame } } },
        { RemoteFrame, { { RemoteFrame }, { "https://c.com"_s } } },
    });
}
#endif

TEST(SiteIsolation, SharedProcessIgnoresVisitedSitesWhenUserSignalsDisabled)
{
    auto server = serverWithTwoCrossSiteFrames();
    auto [webView, navigationDelegate] = siteIsolatedViewWithHighValueFraudTargetDomains(server, @[], SiteIsolationHighValueFraudTargetDomainsEnabled::Yes);

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://b.com/frame"]]];
    [navigationDelegate waitForDidFinishNavigation];

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    [navigationDelegate waitForDidFinishNavigation];

    checkFrameTreesInProcesses(webView.get(), {
        { "https://example.com"_s, { { RemoteFrame }, { RemoteFrame } } },
        { RemoteFrame, { { "https://b.com"_s }, { "https://c.com"_s } } },
    });
}

TEST(SiteIsolation, SuspendPageSuspendsCrossSiteIframeProcess)
{
    auto tickScript = "<script>setInterval(() => notify('tick'), 10);</script>"_s;

    HTTPServer::ResponseMap responses;
    responses.add("/mainframe"_s, HTTPResponse(makeString(notifyScriptForTag("main"_s), tickScript,
        "<iframe src='https://b.com/subframe'></iframe>"_s)));
    responses.add("/subframe"_s, HTTPResponse(makeString(notifyScriptForTag("iframe"_s), tickScript)));
    HTTPServer server(WTF::move(responses), HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server, CGRectMake(0, 0, 800, 600));

    __block unsigned mainTicks = 0;
    __block unsigned iframeTicks = 0;
    __block bool bothFramesTicking = false;
    [webView performAfterReceivingAnyMessage:^(NSString *message) {
        if ([message isEqualToString:@"main:tick"])
            mainTicks++;
        else if ([message isEqualToString:@"iframe:tick"])
            iframeTicks++;
        if (mainTicks > 2 && iframeTicks > 2)
            bothFramesTicking = true;
    }];

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://a.com/mainframe"]]];
    EXPECT_TRUE(Util::runFor(&bothFramesTicking, 10_s));

    __block bool done = false;
    [webView _suspendPage:^(BOOL success) {
        EXPECT_TRUE(success);
        done = true;
    }];
    Util::run(&done);

    // Timers must have stopped in both processes. Evaluating JavaScript throws once the page is
    // suspended, so the tick counters are the only usable probe here.
    auto mainTicksWhenSuspended = mainTicks;
    auto iframeTicksWhenSuspended = iframeTicks;
    Util::runFor(0.5_s);
    EXPECT_EQ(mainTicksWhenSuspended, mainTicks);
    EXPECT_EQ(iframeTicksWhenSuspended, iframeTicks);

    __block bool resumeDone = false;
    [webView _resumePage:^(BOOL success) {
        EXPECT_TRUE(success);
        resumeDone = true;
    }];
    Util::run(&resumeDone);

    // Both processes must start ticking again. The counters are __block, so they cannot be read
    // from a C++ lambda and Util::waitFor is unavailable here.
    bool bothFramesTickingAgain = false;
    for (unsigned attempt = 0; attempt < 100 && !bothFramesTickingAgain; ++attempt) {
        Util::runFor(0.1_s);
        bothFramesTickingAgain = mainTicks > mainTicksWhenSuspended && iframeTicks > iframeTicksWhenSuspended;
    }
    EXPECT_TRUE(bothFramesTickingAgain);
}

TEST(SiteIsolation, ResumedPageCompletesCrossSiteIframe)
{
    HTTPServer server({
        { "/mainframe"_s, { "<iframe src='https://b.com/subframe'></iframe>"_s } },
        { "/subframe"_s, { ""_s } },
        { "/refreshed"_s, { ""_s } }
    }, HTTPServer::Protocol::HttpsProxy);
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server);

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://a.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigationAndLoadInSubframe];

    __block bool done = false;
    [webView _suspendPage:^(BOOL success) {
        EXPECT_TRUE(success);
        done = true;
    }];
    Util::run(&done);

    done = false;
    [webView _resumePage:^(BOOL success) {
        EXPECT_TRUE(success);
        done = true;
    }];
    Util::run(&done);

    // A meta refresh only starts its timer once the frame has completed loading.
    [webView objectByEvaluatingJavaScript:@"(() => {"
        @"  const meta = document.createElement('meta');"
        @"  meta.httpEquiv = 'refresh';"
        @"  meta.content = '0;url=/refreshed';"
        @"  document.head.appendChild(meta);"
        @"})(); true" inFrame:[webView firstChildFrame]];
    EXPECT_TRUE(Util::waitFor([&] {
        return [[webView firstChildFrame].request.URL.absoluteString isEqualToString:@"https://b.com/refreshed"];
    }, 50));
}

TEST(SiteIsolation, SuspendedPageDoesNotLetANewProcessJoin)
{
    HTTPServer server({
        { "/mainframe"_s, { "<iframe id='child' src='https://a.com/samesite'></iframe>"_s } },
        { "/samesite"_s, { "same site subframe"_s } },
        { "/crosssite"_s, { "cross site subframe"_s } },
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server);
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://a.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigationAndLoadInSubframe];

    // The subframe starts same-site, so one process backs the page.
    checkFrameTreesInProcesses(webView.get(), { { "https://a.com"_s, { { "https://a.com"_s } } } });

    // Hold the subframe's cross-site navigation. The process for b.com is not chosen until the
    // decision is allowed, so nothing has joined the page yet.
    bool didHoldCrossSiteNavigation { false };
    BlockPtr<void(WKNavigationActionPolicy)> releaseCrossSiteNavigation;
    navigationDelegate.get().decidePolicyForNavigationAction = makeBlockPtr([&](WKNavigationAction *action, void (^completionHandler)(WKNavigationActionPolicy)) {
        if ([action.request.URL.host isEqualToString:@"b.com"]) {
            releaseCrossSiteNavigation = makeBlockPtr(completionHandler);
            didHoldCrossSiteNavigation = true;
            return;
        }
        completionHandler(WKNavigationActionPolicyAllow);
    }).get();

    [webView evaluateJavaScript:@"document.getElementById('child').src = 'https://b.com/crosssite'" completionHandler:nil];
    Util::run(&didHoldCrossSiteNavigation);

    __block bool suspended = false;
    [webView _suspendPage:^(BOOL success) {
        EXPECT_TRUE(success);
        suspended = true;
    }];
    Util::run(&suspended);

    releaseCrossSiteNavigation(WKNavigationActionPolicyAllow);

    // The decision is refused because the page is suspended, so no process for b.com joins and
    // there is nothing running that _suspendPage: failed to freeze.
    Util::runFor(0.5_s);
    EXPECT_EQ([frameTrees(webView.get()) count], 1u);

    __block bool resumed = false;
    __block BOOL resumeSucceeded = NO;
    [webView _resumePage:^(BOOL success) {
        resumeSucceeded = success;
        resumed = true;
    }];
    Util::run(&resumed);
    EXPECT_TRUE(resumeSucceeded);

    // The refused navigation left the iframe where it was.
    checkFrameTreesInProcesses(webView.get(), { { "https://a.com"_s, { { "https://a.com"_s } } } });
}

TEST(SiteIsolation, SharedWorkerPermissionQueryDoesNotTerminateProcess)
{
    HTTPServer server({
        { "/mainframe"_s, { "<iframe src='https://domain2.com/frame'></iframe>"_s } },
        { "/frame"_s, { { { "Content-Type"_s, "text/html"_s } }, "<script>const worker = new SharedWorker('/worker.js'); worker.port.onmessage = (event) => alert(event.data); worker.port.start();</script>"_s } },
        { "/worker.js"_s, { { { "Content-Type"_s, "text/javascript"_s } }, "onconnect = (event) => { const port = event.ports[0]; navigator.permissions.query({ name: 'notifications' }).then((status) => port.postMessage('state:' + status.state), (error) => port.postMessage('error:' + error.name)); };"_s } },
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegateWithoutSharedProcess(server);

    __block bool didTerminate = false;
    navigationDelegate.get().webContentProcessDidTerminate = ^(WKWebView *, _WKProcessTerminationReason) {
        didTerminate = true;
    };

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://domain1.com/mainframe"]]];

    RetainPtr result = [webView _test_waitForAlert];
    EXPECT_TRUE([result hasPrefix:@"state:"]);
    EXPECT_FALSE(didTerminate);
}

} // namespace TestWebKitAPI

#if PLATFORM(MAC)
namespace TestWebKitAPI {

TEST(SiteIsolation, CloseWhileDispatchingNavigateEventBeforeProcessSwap)
{
    HTTPServer server({
        { "/example"_s, { "<a id='link' href='https://webkit.org/destination'>link</a><script>navigation.onnavigate = () => window.webkit.messageHandlers.testHandler.postMessage('navigate');</script>"_s } },
        { "/destination"_s, { "destination"_s } },
    }, HTTPServer::Protocol::HttpsProxy);

    auto webViewAndDelegates = makeSiteIsolatedWebViewAndDelegates(server);
    RetainPtr webView = webViewAndDelegates.webView;
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    [webViewAndDelegates.navigationDelegate waitForDidFinishNavigation];

    // The navigate event for a cross-site process-swapping navigation is dispatched while the UI process
    // waits for the reply to DispatchPendingNavigateEventForProcessSwap. The script message is sent before
    // that reply, so the page is closed before the reply arrives.
    __block bool closedWebView = false;
    [webViewAndDelegates.messageHandler addMessage:@"navigate" withHandler:^{
        [webView _close];
        closedWebView = true;
    }];
    [webView evaluateJavaScript:@"document.getElementById('link').click()" completionHandler:nil];
    Util::run(&closedWebView);

    // Give the reply a chance to arrive. This used to crash in WebPageProxy::continueNavigationInNewProcess.
    Util::runFor(0.5_s);
}

} // namespace TestWebKitAPI

#if USE(RUNNINGBOARD)
namespace TestWebKitAPI {

TEST(SiteIsolation, IFrameProcessFollowsInactiveSchedulingPolicy)
{
    HTTPServer server({
        { "/example"_s, { "<iframe src='https://webkit.org/iframe'></iframe>"_s } },
        { "/iframe"_s, { "hi"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr configuration = server.httpsProxyConfiguration();
    configuration.get().preferences.inactiveSchedulingPolicy = WKInactiveSchedulingPolicyThrottle;
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(configuration, CGRectMake(0, 0, 800, 600));

    [webView setHidden:YES];
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    [navigationDelegate waitForDidFinishNavigation];

    pid_t iframeProcess = [webView firstChildFrame]._processIdentifier;
    EXPECT_NE(iframeProcess, [webView _webProcessIdentifier]);

    EXPECT_TRUE(Util::waitFor([&] {
        return [[webView _processAssertionTypeForTesting] isEqualToString:@"near-suspended"]
            && [[webView _processAssertionTypeForTestingInProcess:iframeProcess] isEqualToString:@"near-suspended"];
    }));
}

} // namespace TestWebKitAPI
#endif
#if PLATFORM(MAC) && USE(RUNNINGBOARD)
namespace TestWebKitAPI {

TEST(SiteIsolation, TitleChangeActivityCoversIFrameProcess)
{
    HTTPServer server({
        { "/example"_s, { "<title>first</title><iframe src='https://webkit.org/iframe'></iframe>"_s } },
        { "/iframe"_s, { "hi"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegateWithoutSharedProcess(server, CGRectMake(0, 0, 800, 600));

    [webView setHidden:YES];
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    [navigationDelegate waitForDidFinishNavigation];

    pid_t iframeProcess = [webView firstChildFrame]._processIdentifier;
    EXPECT_NE(iframeProcess, [webView _webProcessIdentifier]);
    EXPECT_TRUE(Util::waitFor([&] {
        return ![webView _processAssertionTypeForTestingInProcess:iframeProcess];
    }));

    unsigned titleCount = 0;
    EXPECT_TRUE(Util::waitFor([&] {
        if ([[webView _processAssertionTypeForTestingInProcess:iframeProcess] isEqualToString:@"background"])
            return true;
        [webView _evaluateJavaScriptWithoutUserGesture:[NSString stringWithFormat:@"document.title = 'title-%u'", ++titleCount] completionHandler:nil];
        return false;
    }));
    EXPECT_WK_STREQ("background", [webView _processAssertionTypeForTesting]);

    [webView evaluateJavaScript:@"let iframe = document.createElement('iframe'); iframe.src = 'https://apple.com/iframe'; document.body.appendChild(iframe);" completionHandler:nil];
    pid_t secondIFrameProcess = 0;
    EXPECT_TRUE(Util::waitFor([&] {
        RetainPtr<NSArray<_WKFrameTreeNode *>> childFrames = [webView mainFrame].childFrames;
        if (childFrames.get().count < 2)
            return false;
        secondIFrameProcess = childFrames.get()[1].info._processIdentifier;
        return secondIFrameProcess && secondIFrameProcess != iframeProcess && secondIFrameProcess != [webView _webProcessIdentifier];
    }));
    EXPECT_TRUE(Util::waitFor([&] {
        return [[webView _processAssertionTypeForTestingInProcess:secondIFrameProcess] isEqualToString:@"background"];
    }));

    // Wait for a separate hidden view to finish suspending so any transient load activities have expired.
    auto [controlWebView, controlNavigationDelegate] = siteIsolatedViewAndDelegateWithoutSharedProcess(server, CGRectMake(0, 0, 800, 600));
    [controlWebView setHidden:YES];
    [controlWebView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://apple.com/iframe"]]];
    [controlNavigationDelegate waitForDidFinishNavigation];
    EXPECT_TRUE(Util::waitFor([&] {
        return ![controlWebView _processAssertionTypeForTesting];
    }));
    EXPECT_WK_STREQ("background", [webView _processAssertionTypeForTestingInProcess:secondIFrameProcess]);
}

} // namespace TestWebKitAPI
#endif

namespace TestWebKitAPI {

TEST(SiteIsolation, ActivityGroupLeavesProcessesOfBackForwardCachedPage)
{
    HTTPServer server({
        { "/example"_s, { "<iframe src='https://webkit.org/iframe'></iframe>"_s } },
        { "/iframe"_s, { "hi"_s } },
        { "/apple"_s, { "apple"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    // The multi-process back/forward cache keeps the cached page's iframe process and its RemotePageProxy.
    RetainPtr configuration = server.httpsProxyConfiguration();
    setFeatureEnabled(configuration.get(), @"MultiProcessBackForwardCacheEnabled", true);
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(configuration, CGRectMake(0, 0, 800, 600));
    // The client navigation activity is taken only while the view is hidden.
    [webView.get().configuration _setClientNavigationsRunAtForegroundPriority:YES];
    [webView setHidden:YES];
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    [navigationDelegate waitForDidFinishNavigation];

    pid_t iframeProcess = [webView firstChildFrame]._processIdentifier;
    EXPECT_NE(iframeProcess, [webView _webProcessIdentifier]);

    // The client navigation's activity group starts on the first page's processes. When the page goes
    // into the back/forward cache, its processes stop being targets of the group.
    __block bool finishedLoading = false;
    __block unsigned activityGroupSize = 0;
    navigationDelegate.get().didFinishNavigation = ^(WKWebView *, WKNavigation *navigation) {
        activityGroupSize = [navigation _processActivityGroupSizeForTesting];
        finishedLoading = true;
    };
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://apple.com/apple"]]];
    Util::run(&finishedLoading);
    EXPECT_NE(iframeProcess, [webView _webProcessIdentifier]);
    EXPECT_EQ(activityGroupSize, 1u);

    __block bool gotCachedURLs = false;
    __block RetainPtr<NSArray<NSURL *>> cachedURLs;
    [webView _topDocumentURLsInBackForwardCacheAtIndexForTesting:-1 completionHandler:^(NSArray<NSURL *> *urls) {
        cachedURLs = urls;
        gotCachedURLs = true;
    }];
    Util::run(&gotCachedURLs);
    EXPECT_GT(cachedURLs.get().count, 0u);
}

} // namespace TestWebKitAPI

#if PLATFORM(MAC) && USE(RUNNINGBOARD)
namespace TestWebKitAPI {

TEST(SiteIsolation, NewIFrameProcessOfRecentlyVisiblePageKeepsRunning)
{
    HTTPServer server({
        { "/example"_s, { "example"_s } },
        { "/iframe"_s, { "hi"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server, CGRectMake(0, 0, 800, 600));
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    [navigationDelegate waitForDidFinishNavigation];
    EXPECT_TRUE(Util::waitFor([&] {
        return [[webView _processAssertionTypeForTesting] isEqualToString:@"foreground"];
    }));

    [webView setHidden:YES];
    EXPECT_TRUE(Util::waitFor([&] {
        return ![[webView _processAssertionTypeForTesting] isEqualToString:@"foreground"] || NSProcessInfo.processInfo.processorCount <= 4;
    }));
    RetainPtr recentlyVisibleAssertionType = [webView _processAssertionTypeForTesting];

    // Wait for a hidden control view to suspend so the 3s "Page Load" activity has expired.
    auto [controlWebView, controlNavigationDelegate] = siteIsolatedViewAndDelegate(server, CGRectMake(0, 0, 800, 600));
    [controlWebView setHidden:YES];
    [controlWebView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    [controlNavigationDelegate waitForDidFinishNavigation];
    EXPECT_TRUE(Util::waitFor([&] {
        return ![controlWebView _processAssertionTypeForTesting];
    }));

    [webView evaluateJavaScript:@"let iframe = document.createElement('iframe'); iframe.src = 'https://webkit.org/iframe'; document.body.appendChild(iframe);" completionHandler:nil];
    pid_t iframeProcess = 0;
    EXPECT_TRUE(Util::waitFor([&] {
        iframeProcess = [webView firstChildFrame]._processIdentifier;
        return iframeProcess && iframeProcess != [webView _webProcessIdentifier];
    }));
    EXPECT_TRUE(Util::waitFor([&] {
        return [[webView _processAssertionTypeForTestingInProcess:iframeProcess] isEqualToString:recentlyVisibleAssertionType.get()];
    }));

    [controlWebView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://webkit.org/iframe"]]];
    [controlNavigationDelegate waitForDidFinishNavigation];
    EXPECT_TRUE(Util::waitFor([&] {
        return ![controlWebView _processAssertionTypeForTesting];
    }));
    EXPECT_WK_STREQ(recentlyVisibleAssertionType.get(), [webView _processAssertionTypeForTestingInProcess:iframeProcess]);
}

TEST(SiteIsolation, PageLoadActivityMovesToNewProcessOnSwap)
{
    HTTPServer server({
        { "/example"_s, { "example"_s } },
        { "/webkit"_s, { { { "Content-Type"_s, "text/html"_s } }, "<img src='/never-responds'>"_s } },
        { "/never-responds"_s, { HTTPResponse::Behavior::NeverSendResponse } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server, CGRectMake(0, 0, 800, 600));
    [webView setHidden:YES];
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    [navigationDelegate waitForDidFinishNavigation];
    pid_t firstProcess = [webView _webProcessIdentifier];

    bool didCommit { false };
    navigationDelegate.get().didCommitNavigation = makeBlockPtr([&](WKWebView *, WKNavigation *) {
        didCommit = true;
    }).get();
    [webView evaluateJavaScript:@"location.href = 'https://webkit.org/webkit'" completionHandler:nil];
    Util::run(&didCommit);
    EXPECT_NE([webView _webProcessIdentifier], firstProcess);

    EXPECT_TRUE(Util::waitFor([&] {
        return [[webView _processAssertionTypeForTesting] isEqualToString:@"background"];
    }));

    // Wait for a separate hidden view to suspend so transient load activities have expired.
    auto [controlWebView, controlNavigationDelegate] = siteIsolatedViewAndDelegate(server, CGRectMake(0, 0, 800, 600));
    [controlWebView setHidden:YES];
    [controlWebView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    [controlNavigationDelegate waitForDidFinishNavigation];
    EXPECT_TRUE(Util::waitFor([&] {
        return ![controlWebView _processAssertionTypeForTesting];
    }));
    EXPECT_TRUE([webView isLoading]);
    EXPECT_WK_STREQ("background", [webView _processAssertionTypeForTesting]);
    [webView stopLoading];
}

TEST(SiteIsolation, HidingViewDropsVisibleActivityAfterIFrameProcessActivitiesAreInvalidated)
{
    // dropVisibleActivity() takes a foreground activity on machines with 4 or fewer cores.
    if (NSProcessInfo.processInfo.processorCount <= 4)
        return;

    HTTPServer server({
        { "/example"_s, { "<iframe src='https://webkit.org/iframe'></iframe>"_s } },
        { "/iframe"_s, { "hi"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server, CGRectMake(0, 0, 800, 600));
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    [navigationDelegate waitForDidFinishNavigation];

    pid_t iframeProcess = [webView firstChildFrame]._processIdentifier;
    EXPECT_NE(iframeProcess, [webView _webProcessIdentifier]);
    EXPECT_TRUE(Util::waitFor([&] {
        return [[webView _processAssertionTypeForTesting] isEqualToString:@"foreground"]
            && [[webView _processAssertionTypeForTestingInProcess:iframeProcess] isEqualToString:@"foreground"];
    }));

    [webView _forceWebProcessToTaskSuspendForTesting:iframeProcess];
    EXPECT_TRUE(Util::waitFor([&] {
        return [[webView _processAssertionTypeForTesting] isEqualToString:@"foreground"]
            && [[webView _processAssertionTypeForTestingInProcess:iframeProcess] isEqualToString:@"foreground"];
    }));

    [webView removeFromSuperview];
    EXPECT_TRUE(Util::waitFor([&] {
        return [[webView _processAssertionTypeForTesting] isEqualToString:@"background"]
            && [[webView _processAssertionTypeForTestingInProcess:iframeProcess] isEqualToString:@"background"];
    }));
}

TEST(SiteIsolation, HiddenPageLosesBackgroundActivityWhenIFrameProcessActivitiesAreInvalidated)
{
    HTTPServer server({
        { "/example"_s, { "<title>first</title><iframe src='https://webkit.org/iframe'></iframe>"_s } },
        { "/iframe"_s, { "hi"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegateWithoutSharedProcess(server, CGRectMake(0, 0, 800, 600));
    [webView setHidden:YES];
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    [navigationDelegate waitForDidFinishNavigation];

    pid_t iframeProcess = [webView firstChildFrame]._processIdentifier;
    EXPECT_NE(iframeProcess, [webView _webProcessIdentifier]);
    EXPECT_TRUE(Util::waitFor([&] {
        return ![webView _processAssertionTypeForTestingInProcess:iframeProcess];
    }));

    unsigned titleCount = 0;
    EXPECT_TRUE(Util::waitFor([&] {
        if ([[webView _processAssertionTypeForTestingInProcess:iframeProcess] isEqualToString:@"background"])
            return true;
        [webView _evaluateJavaScriptWithoutUserGesture:[NSString stringWithFormat:@"document.title = 'title-%u'", ++titleCount] completionHandler:nil];
        return false;
    }));
    EXPECT_WK_STREQ("background", [webView _processAssertionTypeForTesting]);

    [webView _forceWebProcessToTaskSuspendForTesting:iframeProcess];
    EXPECT_TRUE(Util::waitFor([&] {
        return ![[webView _processAssertionTypeForTesting] isEqualToString:@"background"];
    }));
}

TEST(SiteIsolation, IFrameProcessExitDoesNotInvalidatePageActivityGroups)
{
    HTTPServer server({
        { "/example"_s, { "<title>first</title><iframe src='https://webkit.org/iframe'></iframe>"_s } },
        { "/iframe"_s, { "hi"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegateWithoutSharedProcess(server, CGRectMake(0, 0, 800, 600));
    [webView setHidden:YES];
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    [navigationDelegate waitForDidFinishNavigation];

    pid_t iframeProcess = [webView firstChildFrame]._processIdentifier;
    EXPECT_NE(iframeProcess, [webView _webProcessIdentifier]);
    EXPECT_TRUE(Util::waitFor([&] {
        return ![webView _processAssertionTypeForTestingInProcess:iframeProcess];
    }));

    unsigned titleCount = 0;
    EXPECT_TRUE(Util::waitFor([&] {
        if ([[webView _processAssertionTypeForTestingInProcess:iframeProcess] isEqualToString:@"background"])
            return true;
        [webView _evaluateJavaScriptWithoutUserGesture:[NSString stringWithFormat:@"document.title = 'title-%u'", ++titleCount] completionHandler:nil];
        return false;
    }));
    EXPECT_WK_STREQ("background", [webView _processAssertionTypeForTesting]);

    __block bool iframeProcessTerminated = false;
    navigationDelegate.get().webContentProcessDidTerminate = ^(WKWebView *, _WKProcessTerminationReason) {
        iframeProcessTerminated = true;
    };

    // Simulate RunningBoard invalidating an exited process's assertion before its connection closes.
    kill(iframeProcess, SIGKILL);
    [webView _forceWebProcessToTaskSuspendForTesting:iframeProcess];
    EXPECT_TRUE(waitForProcessExitWithoutSpinningRunLoop(iframeProcess));
    Util::run(&iframeProcessTerminated);

    Util::spinRunLoop(5);
    EXPECT_WK_STREQ("background", [webView _processAssertionTypeForTesting]);
}

} // namespace TestWebKitAPI
#endif
#endif

@interface SiteIsolationPageLoadTelemetryDelegate : NSObject <_WKDiagnosticLoggingDelegate>
@end

@implementation SiteIsolationPageLoadTelemetryDelegate {
@public
    Vector<std::pair<RetainPtr<NSString>, RetainPtr<NSDictionary>>> events;
}

- (void)_webView:(WKWebView *)webView logDiagnosticMessage:(NSString *)message description:(NSString *)description valueDictionary:(NSDictionary *)valueDictionary
{
    events.append({ message, valueDictionary });
}

@end

namespace TestWebKitAPI {

TEST(SiteIsolation, PageLoadTelemetryAcrossModes)
{
    HTTPServer server({
        { "/main"_s, { "<!DOCTYPE html><iframe src='https://webkit.org/iframe'></iframe><iframe src='https://apple.com/iframe'></iframe><iframe srcdoc='<!DOCTYPE html>same-site'></iframe><iframe sandbox src='https://sandboxed.example/iframe'></iframe>"_s } },
        { "/iframe"_s, { "<!DOCTYPE html>hi"_s } },
    }, HTTPServer::Protocol::HttpsProxy);

    auto runCase = [&](SiteIsolationParams params, NSArray<NSString *> *highValueDomains, uint64_t expectedMode, uint64_t expectedSharedSites, uint64_t expectedTotalProcesses) {
        RetainPtr configuration = server.httpsProxyConfiguration();
        [[configuration websiteDataStore] _setHighValueFraudTargetDomainsForTesting:highValueDomains];
        // The proxy data store is non-persistent, which otherwise disables diagnostic logging.
        [configuration preferences]._allowPrivacySensitiveOperationsInNonPersistentDataStores = YES;
        [configuration preferences]._diagnosticLoggingEnabled = YES;
        params.applyTo(configuration.get());

        auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(configuration, CGRectZero, params.siteIsolationEnabled);
        RetainPtr diagnosticDelegate = adoptNS([SiteIsolationPageLoadTelemetryDelegate new]);
        [webView _setDiagnosticLoggingDelegate:diagnosticDelegate.get()];
        [webView _setSiteIsolationPageLoadTelemetryDelayForTesting:0];
        [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/main"]]];

        ASSERT_TRUE(Util::waitFor([&] {
            return diagnosticDelegate->events.size() == 1;
        }));
        EXPECT_WK_STREQ(@"SiteIsolationPageLoad", diagnosticDelegate->events[0].first.get());
        NSDictionary *payload = diagnosticDelegate->events[0].second.get();
        EXPECT_EQ(4ull, [payload[@"distinctSiteCount"] unsignedLongLongValue]);
        EXPECT_EQ(expectedSharedSites, [payload[@"sharedProcessSiteCount"] unsignedLongLongValue]);
        EXPECT_EQ(expectedTotalProcesses, [payload[@"totalProcessCount"] unsignedLongLongValue]);
        EXPECT_EQ(expectedMode, [payload[@"siteIsolationMode"] unsignedLongLongValue]);
    };

    // Off: all 4 sites in 1 process.
    runCase({ .siteIsolationEnabled = false, .sharedProcessEnabled = true }, @[], 0, 0, 1);

    // Shared process: example.com, plus 1 shared process for the other 3 sites.
    runCase({ .siteIsolationEnabled = true, .sharedProcessEnabled = true }, @[], 1, 3, 2);

    // Shared process with webkit.org as a high-value domain: example.com, webkit.org, plus 1 shared
    // process for the other 2 sites.
    runCase({ .siteIsolationEnabled = true, .sharedProcessEnabled = true }, @[@"webkit.org"], 1, 2, 3);

    // Full: 1 process per site.
    runCase({ .siteIsolationEnabled = true, .sharedProcessEnabled = false }, @[], 2, 0, 4);
}

TEST(SiteIsolation, PageLoadTelemetryGating)
{
    auto isScheduledAfterLoad = [](WKWebsiteDataStore *dataStore, BOOL diagnosticLoggingEnabled, NSString *baseURL) {
        RetainPtr configuration = adoptNS([WKWebViewConfiguration new]);
        [configuration setWebsiteDataStore:dataStore];
        [configuration preferences]._diagnosticLoggingEnabled = diagnosticLoggingEnabled;

        RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectZero configuration:configuration.get()]);
        RetainPtr diagnosticDelegate = adoptNS([SiteIsolationPageLoadTelemetryDelegate new]);
        [webView _setDiagnosticLoggingDelegate:diagnosticDelegate.get()];
        [webView synchronouslyLoadHTMLString:@"<!DOCTYPE html>hi" baseURL:[NSURL URLWithString:baseURL]];
        return [webView _isSiteIsolationPageLoadTelemetryScheduledForTesting];
    };

    WKWebsiteDataStore *persistentDataStore = [WKWebsiteDataStore defaultDataStore];
    EXPECT_TRUE(isScheduledAfterLoad(persistentDataStore, YES, @"https://example.com/"));
    EXPECT_FALSE(isScheduledAfterLoad(persistentDataStore, NO, @"https://example.com/"));
    EXPECT_FALSE(isScheduledAfterLoad([WKWebsiteDataStore nonPersistentDataStore], YES, @"https://example.com/"));
    EXPECT_FALSE(isScheduledAfterLoad(persistentDataStore, YES, @"file:///index.html"));
}

} // namespace TestWebKitAPI
