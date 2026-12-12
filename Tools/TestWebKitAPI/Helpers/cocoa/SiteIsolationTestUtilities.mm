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
#import "Helpers/cocoa/SiteIsolationTestUtilities.h"

#import "Helpers/PlatformUtilities.h"
#import "Helpers/Utilities.h"
#import "Helpers/cocoa/HTTPServer.h"
#import "Helpers/cocoa/TestNavigationDelegate.h"
#import "Helpers/cocoa/TestWKWebView.h"
#import <WebKit/WKFrameInfoPrivate.h>
#import <WebKit/WKPreferencesPrivate.h>
#import <WebKit/WKProcessPoolPrivate.h>
#import <WebKit/WKWebViewConfiguration.h>
#import <WebKit/WKWebViewPrivateForTesting.h>
#import <WebKit/WKWebsiteDataStorePrivate.h>
#import <WebKit/_WKFeature.h>
#import <WebKit/_WKProcessPoolConfiguration.h>
#import <WebKit/_WKWebsiteDataStoreConfiguration.h>

@implementation BeforeUnloadUIDelegate

- (void)_webView:(WKWebView *)webView runBeforeUnloadConfirmPanelWithMessage:(NSString *)message initiatedByFrame:(WKFrameInfo *)frame completionHandler:(void (^)(BOOL result))completionHandler
{
    completionHandler(YES);
}

@end

namespace TestWebKitAPI {

void setFeatureEnabled(WKWebViewConfiguration *configuration, NSString *featureName, bool enabled)
{
    auto preferences = [configuration preferences];
    for (_WKFeature *feature in [WKPreferences _features]) {
        if ([feature.key isEqualToString:featureName]) {
            [preferences _setEnabled:enabled forFeature:feature];
            break;
        }
    }
}

bool hasFeature(NSString *featureName)
{
    for (_WKFeature *feature in [WKPreferences _features]) {
        if ([feature.key isEqualToString:featureName])
            return true;
    }
    return false;
}

void enableSiteIsolation(WKWebViewConfiguration *configuration)
{
    setFeatureEnabled(configuration, @"SiteIsolationEnabled", true);
}

void enableUnloadEvent(WKWebViewConfiguration *configuration)
{
    setFeatureEnabled(configuration, @"UnloadEventEnabled", true);
}

std::pair<RetainPtr<TestWKWebView>, RetainPtr<TestNavigationDelegate>> siteIsolatedViewAndDelegate(RetainPtr<WKWebViewConfiguration> configuration, CGRect rect, bool enable)
{
    RetainPtr navigationDelegate = adoptNS([TestNavigationDelegate new]);
    [navigationDelegate allowAnyTLSCertificate];
    if (enable)
        enableSiteIsolation(configuration.get());
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:rect configuration:configuration.get()]);
    webView.get().navigationDelegate = navigationDelegate.get();
    return { WTF::move(webView), WTF::move(navigationDelegate) };
}

std::pair<RetainPtr<TestWKWebView>, RetainPtr<TestNavigationDelegate>> siteIsolatedViewAndDelegate(RetainPtr<WKWebViewConfiguration> configuration, CGRect rect)
{
    return siteIsolatedViewAndDelegate(configuration, rect, true);
}

std::pair<RetainPtr<TestWKWebView>, RetainPtr<TestNavigationDelegate>> siteIsolatedViewAndDelegate(const HTTPServer& server, CGRect rect)
{
    return siteIsolatedViewAndDelegate(server.httpsProxyConfiguration(), rect, true);
}

HTTPResponse documentIsolationPolicyResponse(const String& body)
{
    return { { { "Content-Type"_s, "text/html"_s }, { "Document-Isolation-Policy"_s, "isolate-and-require-corp"_s } }, body };
}

std::pair<RetainPtr<TestWKWebView>, RetainPtr<TestNavigationDelegate>> siteIsolatedViewAndDelegateWithDocumentIsolationPolicy(const HTTPServer& server)
{
    RetainPtr configuration = server.httpsProxyConfiguration();
    setFeatureEnabled(configuration.get(), @"DocumentIsolationPolicyEnabled", true);
    return siteIsolatedViewAndDelegate(configuration);
}

WebViewWithFocusedCrossOriginIframe webViewWithFocusedCrossOriginIframe(const HTTPServer& server, WKWebViewConfiguration *configuration)
{
    auto [webView, navigationDelegate] = configuration ? siteIsolatedViewAndDelegate(configuration, CGRectMake(0, 0, 800, 600)) : siteIsolatedViewAndDelegate(server, CGRectMake(0, 0, 800, 600));

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];
    [webView waitForNextPresentationUpdate];
#if PLATFORM(IOS_FAMILY)
    [webView focusInWindow];
#endif

    RetainPtr childFrame = [webView firstChildFrame];
    [webView evaluateJavaScript:@"document.getElementById('iframe').focus()" completionHandler:nil];
    while (![childFrame _isFocused]) {
        Util::spinRunLoop();
        childFrame = [webView firstChildFrame];
    }

    return { WTF::move(webView), WTF::move(navigationDelegate), WTF::move(childFrame) };
}

void setSelectionInFrame(TestWKWebView *webView, WKFrameInfo *frame, NSString *script, _WKSelectionAttributes expectedSelection)
{
    [webView objectByEvaluatingJavaScript:script inFrame:frame];
    while (!([webView _selectionAttributes] & expectedSelection))
        Util::spinRunLoop();
}

void disableSharedProcess(WKWebViewConfiguration *configuration)
{
    setFeatureEnabled(configuration, @"SiteIsolationSharedProcessEnabled", false);
}

// WKPreferences._usesPageCache is macOS-only, so disable BFCache via the
// cross-platform _WKProcessPoolConfiguration.pageCacheEnabled property
// instead (sets the process pool's BFCache capacity to 0).
RetainPtr<WKProcessPool> processPoolWithBackForwardCacheDisabled()
{
    RetainPtr poolConfiguration = adoptNS([[_WKProcessPoolConfiguration alloc] init]);
    poolConfiguration.get().pageCacheEnabled = NO;
    return adoptNS([[WKProcessPool alloc] _initWithConfiguration:poolConfiguration.get()]);
}

std::pair<RetainPtr<TestWKWebView>, RetainPtr<TestNavigationDelegate>> viewAndDelegate(RetainPtr<WKWebViewConfiguration> configuration, CGRect rect)
{
    return siteIsolatedViewAndDelegate(configuration, rect, false);
}

std::pair<RetainPtr<TestWKWebView>, RetainPtr<TestNavigationDelegate>> siteIsolatedViewWithSharedProcess(const HTTPServer& server,
    EnableProcessCache enableProcessCache, NSURL *dataStoreDirectory, NSURL *itpRoot, NSString *domainsWithUserInteraction,
    EnableBackForwardCache enableBackForwardCache)
{
    RetainPtr<_WKWebsiteDataStoreConfiguration> dataStoreConfiguration;
    if (!dataStoreDirectory || !itpRoot)
        dataStoreConfiguration = [[_WKWebsiteDataStoreConfiguration alloc] initNonPersistentConfiguration];
    else {
        dataStoreConfiguration = [[_WKWebsiteDataStoreConfiguration alloc] initWithDirectory:dataStoreDirectory];
        dataStoreConfiguration.get()._resourceLoadStatisticsDirectory = itpRoot;
    }

    [dataStoreConfiguration setHTTPSProxy:[NSURL URLWithString:[NSString stringWithFormat:@"https://127.0.0.1:%d/", server.port()]]];
    [dataStoreConfiguration setAdditionalDomainsWithUserInteractionForTesting:domainsWithUserInteraction];
    dataStoreConfiguration.get().isolatedSiteStoreUserSignalsEnabled = YES;

    RetainPtr dataStore = adoptNS([[WKWebsiteDataStore alloc] _initWithConfiguration:dataStoreConfiguration.get()]);
    [dataStore _setHighValueFraudTargetDomainsForTesting:@[]];
    [dataStore _setResourceLoadStatisticsEnabled:YES];

    RetainPtr configuration = adoptNS([WKWebViewConfiguration new]);
    [configuration setWebsiteDataStore:dataStore.get()];
    if (enableProcessCache == EnableProcessCache::Yes) {
        RetainPtr processPoolConfiguration = adoptNS([[_WKProcessPoolConfiguration alloc] init]);
        processPoolConfiguration.get().usesWebProcessCache = YES;
        processPoolConfiguration.get().prewarmsProcessesAutomatically = YES;
        // These tests assert WebProcessCache process-reuse semantics; disable BFCache so it
        // does not compete with WebProcessCache for the cached processes' lifetime, unless a
        // test explicitly needs both caches enabled together (as Safari has them).
        if (enableBackForwardCache == EnableBackForwardCache::No)
            processPoolConfiguration.get().pageCacheEnabled = NO;
        RetainPtr processPool = adoptNS([[WKProcessPool alloc] _initWithConfiguration:processPoolConfiguration.get()]);
        [configuration setProcessPool:processPool.get()];
    }

    RetainPtr navigationDelegate = adoptNS([TestNavigationDelegate new]);
    [navigationDelegate allowAnyTLSCertificate];
    enableSiteIsolation(configuration.get());
    setFeatureEnabled(configuration.get(), @"SiteIsolationSharedProcessEnabled", true);
    if (enableBackForwardCache == EnableBackForwardCache::Yes)
        setFeatureEnabled(configuration.get(), @"MultiProcessBackForwardCacheEnabled", true);
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectMake(0, 0, 800, 600) configuration:configuration.get()]);
    webView.get().navigationDelegate = navigationDelegate.get();
    return { WTF::move(webView), WTF::move(navigationDelegate) };
}

std::pair<RetainPtr<TestWKWebView>, RetainPtr<TestNavigationDelegate>> siteIsolatedViewAndDelegateWithoutSharedProcess(const HTTPServer& server, CGRect rect)
{
    RetainPtr configuration = server.httpsProxyConfiguration();
    disableSharedProcess(configuration.get());
    return siteIsolatedViewAndDelegate(configuration, rect, true);
}

std::pair<RetainPtr<TestWKWebView>, RetainPtr<TestNavigationDelegate>> viewAndDelegate(const HTTPServer& server, CGRect rect)
{
    return viewAndDelegate(server.httpsProxyConfiguration(), rect);
}

void checkTopDocumentURLsInBackForwardCacheAtIndex(WKWebView *webView, NSInteger relativeIndex, NSUInteger expectedProcessCount, NSString *expectedTopDocumentURL)
{
    __block bool done = false;
    __block RetainPtr<NSArray<NSURL *>> result;
    [webView _topDocumentURLsInBackForwardCacheAtIndexForTesting:relativeIndex completionHandler:^(NSArray<NSURL *> *topDocumentURLs) {
        result = topDocumentURLs;
        done = true;
    }];
    Util::run(&done);
    EXPECT_EQ([result count], expectedProcessCount);
    for (NSURL *url in result.get())
        EXPECT_WK_STREQ(expectedTopDocumentURL, url.absoluteString);
}

unsigned countWebPages(const RetainPtr<WKWebView>& webView)
{
    __block bool done { false };
    __block unsigned result { 0 };
    [webView.get().configuration.processPool _countWebPagesInAllProcessesForTesting:^(unsigned count) {
        result = count;
        done = true;
    }];
    Util::run(&done);
    return result;
}

void startCountingAnimationFrames(TestWKWebView *webView, WKFrameInfo *frame)
{
    [webView objectByEvaluatingJavaScript:@"window.__rafCount = 0; (function tick() { window.__rafCount++; requestAnimationFrame(tick); })();" inFrame:frame];
}

long long animationFrameCount(TestWKWebView *webView, WKFrameInfo *frame)
{
    return [[webView objectByEvaluatingJavaScript:@"window.__rafCount" inFrame:frame] longLongValue];
}

void expectAnimationFrameCountToIncrease(TestWKWebView *webView, WKFrameInfo *frame)
{
    auto initialCount = animationFrameCount(webView, frame);
    TestWebKitAPI::Util::runFor(0.5_s);
    EXPECT_GT(animationFrameCount(webView, frame), initialCount);
}

std::pair<WebViewAndDelegates, WebViewAndDelegates> openerAndOpenedViews(const HTTPServer& server, NSString *url, bool waitForOpenedNavigation, RetainPtr<WKProcessPool> processPool)
{
    __block WebViewAndDelegates opener;
    __block WebViewAndDelegates opened;
    opener.navigationDelegate = adoptNS([TestNavigationDelegate new]);
    [opener.navigationDelegate allowAnyTLSCertificate];
    auto configuration = server.httpsProxyConfiguration();
    enableSiteIsolation(configuration);
    enableUnloadEvent(configuration);
    if (processPool)
        configuration.processPool = processPool.get();
    opener.webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configuration]);
    opener.webView.get().navigationDelegate = opener.navigationDelegate.get();
    opener.uiDelegate = adoptNS([TestUIDelegate new]);
    opener.uiDelegate.get().createWebViewWithConfiguration = ^(WKWebViewConfiguration *configuration, WKNavigationAction *action, WKWindowFeatures *windowFeatures) {
        enableSiteIsolation(configuration);
        enableUnloadEvent(configuration);
        opened.webView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectZero configuration:configuration]);
        opened.navigationDelegate = adoptNS([TestNavigationDelegate new]);
        [opened.navigationDelegate allowAnyTLSCertificate];
        opened.uiDelegate = adoptNS([TestUIDelegate new]);
        opened.webView.get().navigationDelegate = opened.navigationDelegate.get();
        opened.webView.get().UIDelegate = opened.uiDelegate.get();
        return opened.webView.get();
    };
    [opener.webView setUIDelegate:opener.uiDelegate.get()];
    opener.webView.get().configuration.preferences.javaScriptCanOpenWindowsAutomatically = YES;
    [opener.webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:url]]];
    while (!opened.webView)
        Util::spinRunLoop();
    if (waitForOpenedNavigation)
        [opened.navigationDelegate waitForDidFinishNavigation];
    return { WTF::move(opener), WTF::move(opened) };
}

WebViewAndDelegates makeSiteIsolatedWebViewAndDelegates(HTTPServer& server, bool enable)
{
    RetainPtr messageHandler = adoptNS([TestMessageHandler new]);
    RetainPtr configuration = server.httpsProxyConfiguration();
    [[configuration userContentController] addScriptMessageHandler:messageHandler.get() name:@"testHandler"];
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(configuration.get(), CGRectZero, enable);
    RetainPtr uiDelegate = adoptNS([TestUIDelegate new]);
    [webView setUIDelegate:uiDelegate.get()];
    return {
        WTF::move(webView),
        WTF::move(messageHandler),
        WTF::move(navigationDelegate),
        WTF::move(uiDelegate)
    };
}

std::pair<RetainPtr<TestWKWebView>, RetainPtr<TestNavigationDelegate>> mainFrameOnlyPolicyViewAndDelegate(const HTTPServer& server, void (^applyToMainFramePolicy)(WKWebpagePreferences *), WKWebViewConfiguration *configuration)
{
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(configuration ?: server.httpsProxyConfiguration(), CGRectMake(0, 0, 800, 600), true);
    navigationDelegate.get().decidePolicyForNavigationActionWithPreferences = ^(WKNavigationAction *action, WKWebpagePreferences *preferences, void (^completionHandler)(WKNavigationActionPolicy, WKWebpagePreferences *)) {
        if (action.targetFrame.mainFrame)
            applyToMainFramePolicy(preferences);
        completionHandler(WKNavigationActionPolicyAllow, preferences);
    };
    return { WTF::move(webView), WTF::move(navigationDelegate) };
}

String notifyScriptForTag(ASCIILiteral tag)
{
    return makeString("<script>"
        "const tag = '"_s, tag, "';"
        "function notify(suffix) { window.webkit.messageHandlers.testHandler.postMessage(tag + ':' + suffix); }"
        "</script>"_s);
}

#if PLATFORM(MAC)

void scrollFrameAndWait(TestWKWebView *webView, WKFrameInfo *frame, int scrollX, int scrollY)
{
    [webView objectByEvaluatingJavaScript:[NSString stringWithFormat:@"window.scrollTo(%d, %d)", scrollX, scrollY] inFrame:frame];
    EXPECT_TRUE(Util::waitFor([&] {
        return [[webView objectByEvaluatingJavaScript:@"window.scrollX" inFrame:frame] intValue] == scrollX
            && [[webView objectByEvaluatingJavaScript:@"window.scrollY" inFrame:frame] intValue] == scrollY;
    }));
    [webView waitForNextPresentationUpdate];
}

void scrollFrameAndWait(TestWKWebView *webView, WKFrameInfo *frame, int scrollY)
{
    scrollFrameAndWait(webView, frame, 0, scrollY);
}

#endif // PLATFORM(MAC)

} // namespace TestWebKitAPI
