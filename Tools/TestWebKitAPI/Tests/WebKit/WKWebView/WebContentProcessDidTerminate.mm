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

#import "Helpers/DeprecatedGlobalValues.h"
#import "Helpers/PlatformUtilities.h"
#import "Helpers/Test.h"
#import "Helpers/cocoa/HTTPServer.h"
#import "Helpers/cocoa/ProcessTerminationTestUtilities.h"
#import "Helpers/cocoa/SiteIsolationTestUtilities.h"
#import "Helpers/cocoa/TestNavigationDelegate.h"
#import "Helpers/cocoa/TestWKWebView.h"
#import <WebKit/WKNavigationDelegatePrivate.h>
#import <WebKit/WKNavigationPrivate.h>
#import <WebKit/WKPage.h>
#import <WebKit/WKProcessPoolPrivate.h>
#import <WebKit/WKWebView.h>
#import <WebKit/WKWebViewConfigurationPrivate.h>
#import <WebKit/WKWebViewPrivate.h>
#import <wtf/RetainPtr.h>
#import <wtf/Vector.h>

@interface WKWebView (WebContentProcessDidTerminateDetails)
- (WKPageRef)_pageForTesting;
@end

static bool didCrash;
static _WKProcessTerminationReason expectedCrashReason;
static bool startedLoad;
static bool finishedLoad;
static bool shouldLoadAgainOnCrash;
static bool calledAllCallbacks;
static unsigned callbackCount;
static unsigned crashHandlerCount;
static unsigned terminateLoadCount;
static unsigned expectedLoadCount;

static NSString *testHTML = @"<script>window.webkit.messageHandlers.testHandler.postMessage('LOADED');</script>";

@interface CrashOnStartNavigationDelegate : NSObject <WKNavigationDelegate>
@end

@implementation CrashOnStartNavigationDelegate

- (void)_webView:(WKWebView *)webView webContentProcessDidTerminateWithReason:(_WKProcessTerminationReason)reason
{
    EXPECT_FALSE(didCrash);
    didCrash = true;
    EXPECT_EQ(expectedCrashReason, reason);
    EXPECT_EQ(0, webView._webProcessIdentifier);

    // Attempt the load again.
    if (shouldLoadAgainOnCrash)
        [webView loadHTMLString:testHTML baseURL:nil];
}

- (void)webView:(WKWebView *)webView didFinishNavigation:(WKNavigation *)navigation
{
    finishedLoad = true;
}

@end

@interface BasicNavigationDelegateWithoutCrashHandler : NSObject <WKNavigationDelegate>
@end

@implementation BasicNavigationDelegateWithoutCrashHandler

- (void)webView:(WKWebView *)webView didStartProvisionalNavigation:(WKNavigation *)navigation
{
    startedLoad = true;
}

- (void)webView:(WKWebView *)webView didFinishNavigation:(WKNavigation *)navigation
{
    finishedLoad = true;
}
@end

@interface CrashRecoveryScriptMessageHandler : NSObject <WKScriptMessageHandler>
@end

@implementation CrashRecoveryScriptMessageHandler

- (void)userContentController:(WKUserContentController *)userContentController didReceiveScriptMessage:(WKScriptMessage *)message
{
    EXPECT_STREQ([(NSString *)[message body] UTF8String], "LOADED");
    receivedScriptMessage = true;
}

@end

TEST(WKNavigation, FailureToStartWebProcessRecovery)
{
    RetainPtr configuration = adoptNS([[WKWebViewConfiguration alloc] init]);
    RetainPtr handler = adoptNS([[CrashRecoveryScriptMessageHandler alloc] init]);
    [[configuration userContentController] addScriptMessageHandler:handler.get() name:@"testHandler"];

    [configuration.get().processPool _makeNextWebProcessLaunchFailForTesting];

    RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configuration.get()]);

    RetainPtr delegate = adoptNS([[CrashOnStartNavigationDelegate alloc] init]);
    [webView setNavigationDelegate:delegate.get()];

    finishedLoad = false;
    didCrash = false;
    receivedScriptMessage = false;
    expectedCrashReason = _WKProcessTerminationReasonCrash;
    shouldLoadAgainOnCrash = true;

    [webView loadHTMLString:testHTML baseURL:nil];
    TestWebKitAPI::Util::run(&finishedLoad);

    EXPECT_TRUE(didCrash);
    EXPECT_TRUE(!!webView.get()._webProcessIdentifier);
    EXPECT_TRUE(receivedScriptMessage);
}

TEST(WKNavigation, FailureToStartWebProcessAfterCrashRecovery)
{
    RetainPtr configuration = adoptNS([[WKWebViewConfiguration alloc] init]);
    RetainPtr handler = adoptNS([[CrashRecoveryScriptMessageHandler alloc] init]);
    [[configuration userContentController] addScriptMessageHandler:handler.get() name:@"testHandler"];

    RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configuration.get()]);

    RetainPtr delegate = adoptNS([[CrashOnStartNavigationDelegate alloc] init]);
    [webView setNavigationDelegate:delegate.get()];

    receivedScriptMessage = false;
    finishedLoad = false;
    didCrash = false;

    [webView loadHTMLString:testHTML baseURL:nil];
    TestWebKitAPI::Util::run(&finishedLoad);

    EXPECT_FALSE(didCrash);
    EXPECT_TRUE(!!webView.get()._webProcessIdentifier);
    EXPECT_TRUE(receivedScriptMessage);

    receivedScriptMessage = false;
    shouldLoadAgainOnCrash = false;
    expectedCrashReason = _WKProcessTerminationReasonRequestedByClient;
    [webView _killWebContentProcessAndResetState];

    TestWebKitAPI::Util::run(&didCrash);
    EXPECT_TRUE(!webView.get()._webProcessIdentifier);
    EXPECT_FALSE(receivedScriptMessage);

    expectedCrashReason = _WKProcessTerminationReasonCrash;
    didCrash = false;
    finishedLoad = false;
    receivedScriptMessage = false;
    shouldLoadAgainOnCrash = true;

    [configuration.get().processPool _makeNextWebProcessLaunchFailForTesting];
    [webView loadHTMLString:testHTML baseURL:nil];

    TestWebKitAPI::Util::run(&finishedLoad);

    EXPECT_TRUE(didCrash);
    EXPECT_TRUE(!!webView.get()._webProcessIdentifier);
    EXPECT_TRUE(receivedScriptMessage);
}

TEST(WKNavigation, AutomaticVisibleViewReloadAfterWebProcessCrash)
{
    RetainPtr configuration = adoptNS([[WKWebViewConfiguration alloc] init]);
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 100, 100) configuration:configuration.get() addToWindow:YES]);

    RetainPtr delegate = adoptNS([[BasicNavigationDelegateWithoutCrashHandler alloc] init]);
    [webView setNavigationDelegate:delegate.get()];

    startedLoad = false;
    finishedLoad = false;

    [webView loadRequest:[NSURLRequest requestWithURL:[NSBundle.test_resourcesBundle URLForResource:@"rich-and-plain-text" withExtension:@"html"]]];
    TestWebKitAPI::Util::run(&finishedLoad);

    startedLoad = false;
    finishedLoad = false;

    // Simulate crash.
    [webView _killWebContentProcess];

    // Since we do not deal with the crash, WebKit should attempt a reload.
    TestWebKitAPI::Util::run(&finishedLoad);

    startedLoad = false;
    finishedLoad = false;

    // Simulate another crash.
    [webView _killWebContentProcess];

    // WebKit should not attempt to reload again.
    EXPECT_FALSE(startedLoad);
    TestWebKitAPI::Util::runFor(0.5_s);
    EXPECT_FALSE(startedLoad);
}

enum class SiteIsolation : bool { Disabled, Enabled };

static std::pair<RetainPtr<TestWKWebView>, RetainPtr<BasicNavigationDelegateWithoutCrashHandler>> hiddenWebViewWithoutCrashHandler(SiteIsolation siteIsolation)
{
    RetainPtr configuration = adoptNS([[WKWebViewConfiguration alloc] init]);
    if (siteIsolation == SiteIsolation::Enabled)
        TestWebKitAPI::enableSiteIsolation(configuration.get());
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 100, 100) configuration:configuration.get() addToWindow:YES]);

    RetainPtr delegate = adoptNS([[BasicNavigationDelegateWithoutCrashHandler alloc] init]);
    [webView setNavigationDelegate:delegate.get()];

    // Make sure the view is not visible.
    [webView removeFromSuperview];

    startedLoad = false;
    finishedLoad = false;

    [webView loadRequest:[NSURLRequest requestWithURL:[NSBundle.test_resourcesBundle URLForResource:@"rich-and-plain-text" withExtension:@"html"]]];
    TestWebKitAPI::Util::run(&finishedLoad);

    startedLoad = false;
    finishedLoad = false;
    return { WTF::move(webView), WTF::move(delegate) };
}

static void killWebContentProcessAndWaitForTermination(TestWKWebView *webView)
{
    __block bool terminated = false;
    WKProcessPool *processPool = webView.configuration.processPool;
    pid_t webProcessIdentifier = [webView _webProcessIdentifier];
    [processPool _setWebProcessTerminationHandlerForTesting:^(pid_t terminatedProcessIdentifier, NSString *) {
        if (terminatedProcessIdentifier == webProcessIdentifier)
            terminated = true;
    }];
    [webView _killWebContentProcess];
    TestWebKitAPI::Util::run(&terminated);
    [processPool _setWebProcessTerminationHandlerForTesting:nil];
    TestWebKitAPI::runFunctionsDispatchedToMainRunLoop();
}

static void runAutomaticHiddenViewDelayedReloadAfterWebProcessCrashTest(SiteIsolation siteIsolation)
{
    auto [webView, delegate] = hiddenWebViewWithoutCrashHandler(siteIsolation);

    // Simulate crash.
    killWebContentProcessAndWaitForTermination(webView.get());

    // WebKit should not have attempted a reload since the view is not visible.
    EXPECT_FALSE([webView isLoading]);
    EXPECT_FALSE(startedLoad);
    EXPECT_FALSE(finishedLoad);

    // Make the view visible.
    [webView addToTestWindow];
    [webView focus];

    // WebKit should have triggered a reload when the view became visible.
    TestWebKitAPI::Util::run(&finishedLoad);
}

TEST(WKNavigation, AutomaticHiddenViewDelayedReloadAfterWebProcessCrash)
{
    runAutomaticHiddenViewDelayedReloadAfterWebProcessCrashTest(SiteIsolation::Disabled);
}

TEST(WKNavigation, AutomaticHiddenViewDelayedReloadAfterWebProcessCrashWithSiteIsolation)
{
    runAutomaticHiddenViewDelayedReloadAfterWebProcessCrashTest(SiteIsolation::Enabled);
}

#if PLATFORM(MAC)
TEST(WKNavigation, HiddenViewBecomingVisibleWhileCrashIsProcessedStillReloads)
{
    RetainPtr configuration = adoptNS([[WKWebViewConfiguration alloc] init]);
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 100, 100) configuration:configuration.get() addToWindow:YES]);
    RetainPtr delegate = adoptNS([[BasicNavigationDelegateWithoutCrashHandler alloc] init]);
    [webView setNavigationDelegate:delegate.get()];

    // Unlike adding the view to a window, unhiding it doesn't update the page's activity state immediately.
    [webView setHidden:YES];

    startedLoad = false;
    finishedLoad = false;
    [webView loadRequest:[NSURLRequest requestWithURL:[NSBundle.test_resourcesBundle URLForResource:@"rich-and-plain-text" withExtension:@"html"]]];
    TestWebKitAPI::Util::run(&finishedLoad);
    startedLoad = false;
    finishedLoad = false;

    pid_t webProcessIdentifier = [webView _webProcessIdentifier];
    kill(webProcessIdentifier, SIGKILL);
    EXPECT_TRUE(TestWebKitAPI::waitForProcessExitWithoutSpinningRunLoop(webProcessIdentifier));
    // Give the connection time to notice the exit, so that its handling is queued before the activity state update below.
    WTF::sleep(500_ms);

    [webView setHidden:NO];

    TestWebKitAPI::Util::run(&finishedLoad);
}
#endif

TEST(WKNavigation, HiddenViewHiddenAgainBeforeCrashReloadReloadsWhenVisible)
{
    auto [webView, delegate] = hiddenWebViewWithoutCrashHandler(SiteIsolation::Disabled);

    killWebContentProcessAndWaitForTermination(webView.get());
    EXPECT_FALSE([webView isLoading]);
    EXPECT_FALSE(startedLoad);

    [webView addToTestWindow];
    [webView removeFromSuperview];
    TestWebKitAPI::runFunctionsDispatchedToMainRunLoop();
    EXPECT_FALSE([webView isLoading]);
    EXPECT_FALSE(startedLoad);

    [webView addToTestWindow];
    TestWebKitAPI::Util::run(&finishedLoad);
}

TEST(WKNavigation, CrashWhileHiddenThenNavigateDoesNotReloadWhenVisible)
{
    auto [webView, delegate] = hiddenWebViewWithoutCrashHandler(SiteIsolation::Disabled);

    killWebContentProcessAndWaitForTermination(webView.get());
    EXPECT_FALSE([webView isLoading]);
    EXPECT_FALSE(startedLoad);

    [webView loadRequest:[NSURLRequest requestWithURL:[NSBundle.test_resourcesBundle URLForResource:@"simple" withExtension:@"html"]]];
    TestWebKitAPI::Util::run(&finishedLoad);
    EXPECT_WK_STREQ([webView URL].lastPathComponent, "simple.html");

    startedLoad = false;
    finishedLoad = false;
    [webView addToTestWindow];
    TestWebKitAPI::runFunctionsDispatchedToMainRunLoop();
    EXPECT_FALSE([webView isLoading]);
    EXPECT_FALSE(startedLoad);
    EXPECT_WK_STREQ([webView URL].lastPathComponent, "simple.html");
}

TEST(WKNavigation, ProcessCrashDuringCallback)
{
    RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600)]);

    RetainPtr delegate = adoptNS([[BasicNavigationDelegateWithoutCrashHandler alloc] init]);
    [webView setNavigationDelegate:delegate.get()];

    startedLoad = false;
    finishedLoad = false;

    [webView loadRequest:[NSURLRequest requestWithURL:[NSBundle.test_resourcesBundle URLForResource:@"rich-and-plain-text" withExtension:@"html"]]];
    TestWebKitAPI::Util::run(&finishedLoad);

    startedLoad = false;
    finishedLoad = false;

    callbackCount = 0;
    calledAllCallbacks = false;

    __block WKWebView *view = webView.get();
    [webView _getContentsAsStringWithCompletionHandler:^(NSString *contents, NSError *error) {
        if (!!error)
            EXPECT_TRUE(error.code == WKErrorWebContentProcessTerminated || error.code == WKErrorWebViewInvalidated);
        ++callbackCount;
        if (callbackCount == 6)
            calledAllCallbacks = true;
    }];
    [webView _getContentsAsStringWithCompletionHandler:^(NSString *contents, NSError *error) {
        if (!!error)
            EXPECT_TRUE(error.code == WKErrorWebContentProcessTerminated || error.code == WKErrorWebViewInvalidated);
        ++callbackCount;
        if (callbackCount == 6)
            calledAllCallbacks = true;
    }];
    [webView _getContentsAsStringWithCompletionHandler:^(NSString *contents, NSError *error) {
        if (!!error)
            EXPECT_TRUE(error.code == WKErrorWebContentProcessTerminated || error.code == WKErrorWebViewInvalidated);
        [view _close]; // Calling _close will also invalidate all callbacks.
        ++callbackCount;
        if (callbackCount == 6)
            calledAllCallbacks = true;
    }];
    [webView _getContentsAsStringWithCompletionHandler:^(NSString *contents, NSError *error) {
        if (!!error)
            EXPECT_TRUE(error.code == WKErrorWebContentProcessTerminated || error.code == WKErrorWebViewInvalidated);
        ++callbackCount;
        if (callbackCount == 6)
            calledAllCallbacks = true;
    }];
    [webView _getContentsAsStringWithCompletionHandler:^(NSString *contents, NSError *error) {
        if (!!error)
            EXPECT_TRUE(error.code == WKErrorWebContentProcessTerminated || error.code == WKErrorWebViewInvalidated);
        ++callbackCount;
        if (callbackCount == 6)
            calledAllCallbacks = true;
    }];
    [webView _getContentsAsStringWithCompletionHandler:^(NSString *contents, NSError *error) {
        if (!!error)
            EXPECT_TRUE(error.code == WKErrorWebContentProcessTerminated || error.code == WKErrorWebViewInvalidated);
        ++callbackCount;
        if (callbackCount == 6)
            calledAllCallbacks = true;
    }];

    // Simulate a crash, which should invalidate all pending callbacks.
    [webView _killWebContentProcess];

    TestWebKitAPI::Util::run(&calledAllCallbacks);
    TestWebKitAPI::Util::runFor(0.5_s);
    EXPECT_EQ(6U, callbackCount);
}

@interface NavigationDelegateWithCrashHandlerThatLoadsAgain : NSObject <WKNavigationDelegate>
@end

@implementation NavigationDelegateWithCrashHandlerThatLoadsAgain

- (void)_webView:(WKWebView *)webView webContentProcessDidTerminateWithReason:(_WKProcessTerminationReason)reason
{
    ++crashHandlerCount;

    // Attempt the load again synchronously.
    [webView loadHTMLString:@"foo" baseURL:nil];
}

- (void)webView:(WKWebView *)webView didFinishNavigation:(WKNavigation *)navigation
{
    if (++terminateLoadCount == expectedLoadCount)
        finishedLoad = true;
}

@end

TEST(WKNavigation, ReloadRelatedViewsInProcessDidTerminate)
{
    const unsigned numberOfViews = 20;
    RetainPtr configuration = adoptNS([[WKWebViewConfiguration alloc] init]);
    RetainPtr webView1 = adoptNS([[WKWebView alloc] initWithFrame:NSMakeRect(0, 0, 100, 100) configuration:configuration.get()]);

    Vector<RetainPtr<WKWebView>> webViews;
    webViews.append(webView1);

    ALLOW_DEPRECATED_DECLARATIONS_BEGIN
    configuration.get()._relatedWebView = webView1.get();
    ALLOW_DEPRECATED_DECLARATIONS_END
    for (unsigned i = 0; i < numberOfViews - 1; ++i) {
        RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:NSMakeRect(0, 0, 100, 100) configuration:configuration.get()]);
        webViews.append(webView);
    }
    RetainPtr delegate = adoptNS([[NavigationDelegateWithCrashHandlerThatLoadsAgain alloc] init]);
    for (auto& webView : webViews)
        [webView setNavigationDelegate:delegate.get()];

    crashHandlerCount = 0;
    terminateLoadCount = 0;
    expectedLoadCount = numberOfViews;
    finishedLoad = false;

    for (auto& webView : webViews)
        [webView loadHTMLString:@"foo" baseURL:nil];

    TestWebKitAPI::Util::run(&finishedLoad);
    EXPECT_EQ(0U, crashHandlerCount);

    auto pidBefore = [webView1 _webProcessIdentifier];
    EXPECT_TRUE(!!pidBefore);
    for (auto& webView : webViews)
        EXPECT_EQ(pidBefore, [webView _webProcessIdentifier]);

    terminateLoadCount = 0;
    finishedLoad = false;

    // Kill the WebContent process. The crash handler should reload all views.
    kill(pidBefore, 9);

    TestWebKitAPI::Util::run(&finishedLoad);
    EXPECT_EQ(numberOfViews, crashHandlerCount);

    auto pidAfter = [webView1 _webProcessIdentifier];
    EXPECT_TRUE(!!pidAfter);
    for (auto& webView : webViews)
        EXPECT_EQ(pidAfter, [webView _webProcessIdentifier]);
}

TEST(WKNavigation, KilledWebContentProcessReportsItsProcessIdentifierToNavigationClient)
{
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 100, 100)]);
    [webView synchronouslyLoadHTMLString:@"<!DOCTYPE html>"];

    pid_t webProcessIdentifier = [webView _webProcessIdentifier];
    EXPECT_NE(0, webProcessIdentifier);

    struct TerminationReport {
        bool reported { false };
        WKProcessID processIdentifier { 0 };
    } terminationReport;

    WKPageNavigationClientV4 navigationClient { };
    navigationClient.base = { 4, &terminationReport };
    navigationClient.webProcessDidTerminateWithProcessID = [](WKPageRef, WKProcessID processIdentifier, WKProcessTerminationReason, const void* clientInfo) {
        auto& report = *static_cast<TerminationReport*>(const_cast<void*>(clientInfo));
        report.processIdentifier = processIdentifier;
        report.reported = true;
    };
    WKPageSetPageNavigationClient([webView _pageForTesting], &navigationClient.base);

    [webView _killWebContentProcess];
    TestWebKitAPI::Util::run(&terminationReport.reported);
    EXPECT_EQ(webProcessIdentifier, terminationReport.processIdentifier);

    WKPageSetPageNavigationClient([webView _pageForTesting], nullptr);
}

TEST(WKNavigation, WebViewURLInProcessDidTerminate)
{
    RetainPtr configuration = adoptNS([[WKWebViewConfiguration alloc] init]);
    RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:NSMakeRect(0, 0, 100, 100) configuration:configuration.get()]);

    [webView synchronouslyLoadTestPageNamed:@"simple"];
    NSString *viewURL = [webView URL].absoluteString;
    EXPECT_TRUE(!!viewURL);

    RetainPtr navigationDelegate = adoptNS([[TestNavigationDelegate alloc] init]);
    [webView setNavigationDelegate:navigationDelegate.get()];

    __block bool done = false;
    navigationDelegate.get().webContentProcessDidTerminate = ^(WKWebView *view, _WKProcessTerminationReason) {
        EXPECT_EQ(view, webView.get());
        EXPECT_WK_STREQ(view.URL.absoluteString, viewURL);
        done = true;
    };
    kill([webView _webProcessIdentifier], 9);
    TestWebKitAPI::Util::run(&done);
}

static constexpr unsigned maxProcessCount = 5;

TEST(WKNavigation, WebProcessLimit)
{
    [WKProcessPool _setWebProcessCountLimit:maxProcessCount];

    __block RetainPtr<WKWebView> unloadedView;
    RetainPtr navigationDelegate = adoptNS([[TestNavigationDelegate alloc] init]);
    [navigationDelegate setDidFinishNavigation:^(WKWebView *, WKNavigation *) {
        finishedLoad = true;
    }];
    [navigationDelegate setWebContentProcessDidTerminate:^(WKWebView *view, _WKProcessTerminationReason) {
        unloadedView = view;
    }];

    // All of these pages are non-visible, so they are unloaded in creation order.
    auto createWebView = [&] {
        RetainPtr configuration = adoptNS([[WKWebViewConfiguration alloc] init]);
        RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:NSMakeRect(0, 0, 100, 100) configuration:configuration.get()]);
        [webView setNavigationDelegate:navigationDelegate.get()];
        finishedLoad = false;
        [webView loadTestPageNamed:@"simple"];
        TestWebKitAPI::Util::run(&finishedLoad);
        return webView;
    };

    Vector<RetainPtr<WKWebView>> views;
    while (!unloadedView && views.size() < maxProcessCount)
        views.append(createWebView());

    EXPECT_NOT_NULL(unloadedView.get());
    EXPECT_EQ(unloadedView.get(), views[0].get());
    EXPECT_EQ([views[0] _webProcessIdentifier], 0);
    for (size_t i = 1; i < views.size(); ++i)
        EXPECT_NE([views[i] _webProcessIdentifier], 0);

    unloadedView = nil;
    views.append(createWebView());

    EXPECT_NOT_NULL(unloadedView.get());
    EXPECT_EQ(unloadedView.get(), views[1].get());
    EXPECT_EQ([views[1] _webProcessIdentifier], 0);
    for (size_t i = 2; i < views.size(); ++i)
        EXPECT_NE([views[i] _webProcessIdentifier], 0);

    [WKProcessPool _setWebProcessCountLimit:0];
}

TEST(WKNavigation, WebProcessLimitPrefersUnloadingNonVisiblePages)
{
    [WKProcessPool _setWebProcessCountLimit:maxProcessCount];

    __block RetainPtr<WKWebView> unloadedView;
    RetainPtr navigationDelegate = adoptNS([[TestNavigationDelegate alloc] init]);
    [navigationDelegate setDidFinishNavigation:^(WKWebView *, WKNavigation *) {
        finishedLoad = true;
    }];
    [navigationDelegate setWebContentProcessDidTerminate:^(WKWebView *view, _WKProcessTerminationReason) {
        unloadedView = view;
    }];

    auto loadInView = [&](WKWebView *webView) {
        [webView setNavigationDelegate:navigationDelegate.get()];
        finishedLoad = false;
        [webView loadTestPageNamed:@"simple"];
        TestWebKitAPI::Util::run(&finishedLoad);
    };

    RetainPtr visibleView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 100, 100) configuration:adoptNS([[WKWebViewConfiguration alloc] init]).get() addToWindow:YES]);
    loadInView(visibleView.get());
    auto visibleViewProcessIdentifier = [visibleView _webProcessIdentifier];
    EXPECT_NE(visibleViewProcessIdentifier, 0);

    Vector<RetainPtr<WKWebView>> nonVisibleViews;
    auto createNonVisibleWebView = [&] {
        RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:NSMakeRect(0, 0, 100, 100) configuration:adoptNS([[WKWebViewConfiguration alloc] init]).get()]);
        loadInView(webView.get());
        return webView;
    };

    while (!unloadedView && nonVisibleViews.size() < maxProcessCount)
        nonVisibleViews.append(createNonVisibleWebView());

    EXPECT_NOT_NULL(unloadedView.get());
    EXPECT_EQ(unloadedView.get(), nonVisibleViews[0].get());
    EXPECT_NE(unloadedView.get(), visibleView.get());
    EXPECT_EQ([visibleView _webProcessIdentifier], visibleViewProcessIdentifier);

    [WKProcessPool _setWebProcessCountLimit:0];
}

TEST(WKNavigation, MultipleProcessCrashesRelatedWebViews)
{
    RetainPtr configuration = adoptNS([[WKWebViewConfiguration alloc] init]);
    RetainPtr webView1 = adoptNS([[WKWebView alloc] initWithFrame:NSMakeRect(0, 0, 100, 100) configuration:configuration.get()]);

    __block bool webview1FinishedLoad = false;
    __block bool webview2FinishedLoad = false;
    RetainPtr navigationDelegate = adoptNS([[TestNavigationDelegate alloc] init]);
    [webView1 setNavigationDelegate:navigationDelegate.get()];
    [navigationDelegate setDidFinishNavigation:^(WKWebView *, WKNavigation *) {
        webview1FinishedLoad = true;
    }];

    webview1FinishedLoad = false;
    [webView1 loadRequest:[NSURLRequest requestWithURL:[NSBundle.test_resourcesBundle URLForResource:@"simple" withExtension:@"html"]]];
    TestWebKitAPI::Util::run(&webview1FinishedLoad);

    ALLOW_DEPRECATED_DECLARATIONS_BEGIN
    configuration.get()._relatedWebView = webView1.get();
    ALLOW_DEPRECATED_DECLARATIONS_END
    RetainPtr webView2 = adoptNS([[WKWebView alloc] initWithFrame:NSMakeRect(0, 0, 100, 100) configuration:configuration.get()]);
    [webView2 setNavigationDelegate:navigationDelegate.get()];

    [navigationDelegate setDidFinishNavigation:^(WKWebView *view, WKNavigation *) {
        if (view == webView1)
            webview1FinishedLoad = true;
        else
            webview2FinishedLoad = true;
    }];

    webview2FinishedLoad = false;
    [webView2 loadRequest:[NSURLRequest requestWithURL:[NSBundle.test_resourcesBundle URLForResource:@"simple" withExtension:@"html"]]];
    TestWebKitAPI::Util::run(&webview2FinishedLoad);

    // The 2 WebViews should use the same process since they're related.
    EXPECT_EQ([webView1 _webProcessIdentifier], [webView2 _webProcessIdentifier]);

    // Navigate webView1 and force a process swap.
    navigationDelegate.get().decidePolicyForNavigationAction = ^(WKNavigationAction *, void (^decisionHandler)(WKNavigationActionPolicy)) {
        decisionHandler(_WKNavigationActionPolicyAllowInNewProcess);
    };
    webview1FinishedLoad = false;
    [webView1 loadRequest:[NSURLRequest requestWithURL:[NSBundle.test_resourcesBundle URLForResource:@"simple2" withExtension:@"html"]]];
    TestWebKitAPI::Util::run(&webview1FinishedLoad);

    navigationDelegate.get().decidePolicyForNavigationAction = nil;
    EXPECT_NE([webView1 _webProcessIdentifier], [webView2 _webProcessIdentifier]);

    // Kill both WebContent processes and make sure that both WebView's get notified of a single crash.
    __block unsigned webView1CrashCount = 0;
    __block unsigned webView2CrashCount = 0;
    [navigationDelegate setWebContentProcessDidTerminate:^(WKWebView * view, _WKProcessTerminationReason) {
        if (view == webView1)
            ++webView1CrashCount;
        else
            ++webView2CrashCount;

        [view reload];
    }];

    webview1FinishedLoad = false;
    webview2FinishedLoad = false;
    kill([webView2 _webProcessIdentifier], 9);
    kill([webView1 _webProcessIdentifier], 9);

    // The views should get reloaded automatically.
    TestWebKitAPI::Util::run(&webview1FinishedLoad);
    TestWebKitAPI::Util::run(&webview2FinishedLoad);

    TestWebKitAPI::Util::spinRunLoop(10);

    EXPECT_EQ(webView1CrashCount, 1U);
    EXPECT_EQ(webView2CrashCount, 1U);

    EXPECT_NE([webView1 _webProcessIdentifier], 0);
    EXPECT_NE([webView2 _webProcessIdentifier], 0);
}

TEST(WKNavigation, CrashRecoveryRightAfterLoadRequest)
{
    TestWebKitAPI::HTTPServer server({
        { "/index.html"_s, { "foo"_s } },
    });

    RetainPtr configuration = adoptNS([[WKWebViewConfiguration alloc] init]);
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 100, 100) configuration:configuration.get() addToWindow:YES]);

    RetainPtr navigationDelegate = adoptNS([[BasicNavigationDelegateWithoutCrashHandler alloc] init]);
    [webView setNavigationDelegate:navigationDelegate.get()];

    // This is to make sure that a WebProcess is launched since we sometimes delay the launch of the
    // WebProcess until it is actually needed.
    __block bool done = false;
    [webView _isJITEnabled:^(BOOL enabled) {
        done = true;
    }];
    TestWebKitAPI::Util::run(&done);

    auto webProcessPID = [webView _webProcessIdentifier];
    EXPECT_NE(webProcessPID, 0);

    finishedLoad = false;

    // Issue a kill and then a loadRequest.
    kill(webProcessPID, 9);
    auto request = server.request("/index.html"_s);
    [webView loadRequest:[NSURLRequest requestWithURL:request.URL]];

    // Navigation should complete.
    TestWebKitAPI::Util::run(&finishedLoad);

    EXPECT_WK_STREQ([webView URL].absoluteString, request.URL.absoluteString);
    EXPECT_EQ([webView backForwardList].backList.count, 0U);
    EXPECT_EQ([webView backForwardList].forwardList.count, 0U);
}
