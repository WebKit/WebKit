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

#import "Helpers/PlatformUtilities.h"
#import "Helpers/cocoa/HTTPServer.h"
#import "Helpers/cocoa/SiteIsolationTestUtilities.h"
#import "Helpers/cocoa/TestNavigationDelegate.h"
#import "Helpers/cocoa/TestWKWebView.h"
#import <WebKit/WKContext.h>
#import <WebKit/WKFrameInfoPrivate.h>
#import <WebKit/WKGeolocationManager.h>
#import <WebKit/WKGeolocationPosition.h>
#import <WebKit/WKProcessPoolPrivate.h>
#import <WebKit/WKUIDelegatePrivate.h>
#import <WebKit/WKWebViewPrivate.h>
#import <WebKit/WKWebViewPrivateForTesting.h>
#import <WebKit/_WKFrameTreeNode.h>
#import <wtf/BlockPtr.h>
#import <wtf/RetainPtr.h>
#import <wtf/RunLoop.h>
#import <wtf/StdLibExtras.h>
#import <wtf/Vector.h>
#import <wtf/WallTime.h>

static WKGeolocationManagerRef geolocationManager;
static bool deliversPositionWhenUpdatingStarts = true;

static void deliverPosition()
{
    WKGeolocationManagerProviderDidChangePosition(geolocationManager, adoptWK(WKGeolocationPositionCreate(WallTime::now().secondsSinceEpoch().seconds(), 37.3348, -122.009, 1)).get());
}

static RetainPtr<WKProcessPool> processPoolWithGeolocationProvider()
{
    RetainPtr pool = adoptNS([[WKProcessPool alloc] init]);

    WKGeolocationProviderV1 provider;
    zeroBytes(provider);
    provider.base.version = 1;
    provider.startUpdating = [](WKGeolocationManagerRef manager, const void*) {
        geolocationManager = manager;
        if (deliversPositionWhenUpdatingStarts)
            deliverPosition();
    };
    WKGeolocationManagerSetProvider(WKContextGetGeolocationManager((WKContextRef)pool.get()), &provider.base);

    deliversPositionWhenUpdatingStarts = true;
    return pool;
}

@interface GeolocationUsageUIDelegate : NSObject <WKUIDelegatePrivate>
@property (nonatomic) BOOL holdsPermissionRequests;
@property (nonatomic) BOOL allowsGeolocation;
@property (nonatomic, readonly) NSUInteger permissionRequestCount;
- (void)decidePendingPermissionRequest:(BOOL)allowed;
@end

@implementation GeolocationUsageUIDelegate {
    BlockPtr<void(BOOL)> _pendingDecisionHandler;
}

- (instancetype)init
{
    if (!(self = [super init]))
        return nil;
    _allowsGeolocation = YES;
    return self;
}

- (void)_webView:(WKWebView *)webView requestGeolocationPermissionForFrame:(WKFrameInfo *)frame decisionHandler:(void (^)(BOOL))decisionHandler
{
    ++_permissionRequestCount;
    if (_holdsPermissionRequests) {
        _pendingDecisionHandler = makeBlockPtr(decisionHandler);
        return;
    }
    decisionHandler(_allowsGeolocation);
}

- (void)decidePendingPermissionRequest:(BOOL)allowed
{
    std::exchange(_pendingDecisionHandler, nullptr)(allowed);
}

@end

@interface GeolocationUsageStateObserver : NSObject
- (instancetype)initWithWebView:(WKWebView *)webView;
@property (nonatomic, readonly) const Vector<WKGeolocationUsageState>& changes;
@end

@implementation GeolocationUsageStateObserver {
    RetainPtr<WKWebView> _webView;
    Vector<WKGeolocationUsageState> _changes;
}

- (instancetype)initWithWebView:(WKWebView *)webView
{
    if (!(self = [super init]))
        return nil;
    _webView = webView;
    [webView addObserver:self forKeyPath:@"geolocationUsageState" options:NSKeyValueObservingOptionNew context:nil];
    return self;
}

- (void)dealloc
{
    [_webView removeObserver:self forKeyPath:@"geolocationUsageState"];
    [super dealloc];
}

- (const Vector<WKGeolocationUsageState>&)changes
{
    return _changes;
}

- (void)observeValueForKeyPath:(NSString *)keyPath ofObject:(id)object change:(NSDictionary<NSKeyValueChangeKey, id> *)change context:(void *)context
{
    EXPECT_WK_STREQ(keyPath, "geolocationUsageState");
    EXPECT_EQ(object, _webView.get());
    _changes.append(static_cast<WKGeolocationUsageState>([change[NSKeyValueChangeNewKey] integerValue]));
}

@end

namespace TestWebKitAPI {

static constexpr auto geolocationScript = "<script>"
    "var watchID;"
    "var positionCount = 0;"
    "var errorCount = 0;"
    "function startWatch() { watchID = navigator.geolocation.watchPosition(() => ++positionCount, () => ++errorCount); }"
    "function clearWatch() { navigator.geolocation.clearWatch(watchID); }"
    "function requestPosition() { navigator.geolocation.getCurrentPosition(() => ++positionCount, () => ++errorCount); }"
    "</script>"_s;

struct GeolocationTestWebView {
    RetainPtr<TestWKWebView> webView;
    RetainPtr<GeolocationUsageUIDelegate> uiDelegate;
};

static GeolocationTestWebView createWebView(double recentInterval = 1000)
{
    RetainPtr configuration = adoptNS([[WKWebViewConfiguration alloc] init]);
    configuration.get().processPool = processPoolWithGeolocationProvider().get();

    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectMake(0, 0, 800, 600) configuration:configuration.get()]);
    RetainPtr uiDelegate = adoptNS([[GeolocationUsageUIDelegate alloc] init]);
    [webView setUIDelegate:uiDelegate.get()];
    [webView _setGeolocationUsageRecentIntervalForTesting:recentInterval];

    [webView synchronouslyLoadHTMLString:geolocationScript.createNSString().get() baseURL:[NSURL URLWithString:@"https://example.com/"]];

    return { WTF::move(webView), WTF::move(uiDelegate) };
}

static bool waitForUsageState(WKWebView *webView, WKGeolocationUsageState state)
{
    return Util::waitFor([&] {
        return webView.geolocationUsageState == state;
    });
}

// Runs a script in the page and waits for its reply. Any message the web process sent the UI process
// before the reply has been handled by the time this returns.
static void roundTrip(TestWKWebView *webView)
{
    [webView stringByEvaluatingJavaScript:@"0"];
}

// Runs a script that navigates within the document, and waits for the navigation.
static void navigateWithinDocument(TestWKWebView *webView, NSString *script)
{
    RetainPtr navigationDelegate = adoptNS([[TestNavigationDelegate alloc] init]);
    __block bool navigated = false;
    navigationDelegate.get().didSameDocumentNavigation = ^(WKWebView *, WKNavigation *) {
        navigated = true;
    };
    id<WKNavigationDelegate> previousNavigationDelegate = webView.navigationDelegate;
    webView.navigationDelegate = navigationDelegate.get();
    [webView objectByEvaluatingJavaScript:script];
    Util::run(&navigated);
    webView.navigationDelegate = previousNavigationDelegate;
}

TEST(GeolocationUsageState, InitiallyNone)
{
    auto [webView, uiDelegate] = createWebView();
    EXPECT_EQ([webView geolocationUsageState], WKGeolocationUsageStateNone);
}

TEST(GeolocationUsageState, WatchPositionIsActive)
{
    auto [webView, uiDelegate] = createWebView(0.1);
    RetainPtr observer = adoptNS([[GeolocationUsageStateObserver alloc] initWithWebView:webView.get()]);

    [webView objectByEvaluatingJavaScript:@"startWatch()"];
    EXPECT_TRUE(waitForUsageState(webView.get(), WKGeolocationUsageStateActive));
    EXPECT_TRUE(Util::waitFor([&] {
        return [[webView objectByEvaluatingJavaScript:@"positionCount"] intValue] == 1;
    }));

    // An active watch keeps the state active after positions arrive.
    deliverPosition();
    EXPECT_TRUE(Util::waitFor([&] {
        return [[webView objectByEvaluatingJavaScript:@"positionCount"] intValue] == 2;
    }));
    EXPECT_EQ([webView geolocationUsageState], WKGeolocationUsageStateActive);

    [webView objectByEvaluatingJavaScript:@"clearWatch()"];
    EXPECT_TRUE(waitForUsageState(webView.get(), WKGeolocationUsageStateNone));

    Vector<WKGeolocationUsageState> expectedChanges { WKGeolocationUsageStateActive, WKGeolocationUsageStateRecent, WKGeolocationUsageStateNone };
    EXPECT_EQ([observer changes], expectedChanges);
}

TEST(GeolocationUsageState, PendingGetCurrentPositionIsActive)
{
    auto [webView, uiDelegate] = createWebView(0.1);
    deliversPositionWhenUpdatingStarts = false;
    RetainPtr observer = adoptNS([[GeolocationUsageStateObserver alloc] initWithWebView:webView.get()]);

    [webView objectByEvaluatingJavaScript:@"requestPosition()"];
    EXPECT_TRUE(waitForUsageState(webView.get(), WKGeolocationUsageStateActive));

    roundTrip(webView.get());
    EXPECT_EQ([webView geolocationUsageState], WKGeolocationUsageStateActive);
    EXPECT_EQ([[webView objectByEvaluatingJavaScript:@"positionCount"] intValue], 0);

    deliverPosition();
    EXPECT_TRUE(waitForUsageState(webView.get(), WKGeolocationUsageStateNone));
    EXPECT_EQ([[webView objectByEvaluatingJavaScript:@"positionCount"] intValue], 1);

    Vector<WKGeolocationUsageState> expectedChanges { WKGeolocationUsageStateActive, WKGeolocationUsageStateRecent, WKGeolocationUsageStateNone };
    EXPECT_EQ([observer changes], expectedChanges);
}

TEST(GeolocationUsageState, AnsweredGetCurrentPositionIsRecent)
{
    auto [webView, uiDelegate] = createWebView();

    [webView objectByEvaluatingJavaScript:@"requestPosition()"];
    EXPECT_TRUE(Util::waitFor([&] {
        return [[webView objectByEvaluatingJavaScript:@"positionCount"] intValue] == 1;
    }));
    EXPECT_TRUE(waitForUsageState(webView.get(), WKGeolocationUsageStateRecent));

    // The recent interval is long, so the state stays recent.
    roundTrip(webView.get());
    EXPECT_EQ([webView geolocationUsageState], WKGeolocationUsageStateRecent);
}

TEST(GeolocationUsageState, CachedPositionIsUse)
{
    auto [webView, uiDelegate] = createWebView(0.1);

    [webView objectByEvaluatingJavaScript:@"requestPosition()"];
    EXPECT_TRUE(Util::waitFor([&] {
        return [[webView objectByEvaluatingJavaScript:@"positionCount"] intValue] == 1;
    }));
    EXPECT_TRUE(waitForUsageState(webView.get(), WKGeolocationUsageStateNone));

    // The provider no longer answers, so only the cached position can answer this request.
    deliversPositionWhenUpdatingStarts = false;
    RetainPtr observer = adoptNS([[GeolocationUsageStateObserver alloc] initWithWebView:webView.get()]);
    [webView objectByEvaluatingJavaScript:@"navigator.geolocation.getCurrentPosition(() => ++positionCount, () => ++errorCount, { maximumAge: Infinity })"];
    EXPECT_TRUE(Util::waitFor([&] {
        return [[webView objectByEvaluatingJavaScript:@"positionCount"] intValue] == 2;
    }));
    EXPECT_TRUE(waitForUsageState(webView.get(), WKGeolocationUsageStateNone));

    Vector<WKGeolocationUsageState> expectedChanges { WKGeolocationUsageStateActive, WKGeolocationUsageStateRecent, WKGeolocationUsageStateNone };
    EXPECT_EQ([observer changes], expectedChanges);
}

TEST(GeolocationUsageState, PendingPermissionRequestIsNotUse)
{
    auto [webView, uiDelegate] = createWebView();
    [uiDelegate setHoldsPermissionRequests:YES];
    RetainPtr observer = adoptNS([[GeolocationUsageStateObserver alloc] initWithWebView:webView.get()]);

    [webView objectByEvaluatingJavaScript:@"startWatch()"];
    EXPECT_TRUE(Util::waitFor([&] {
        return [uiDelegate permissionRequestCount] == 1;
    }));
    roundTrip(webView.get());
    EXPECT_EQ([webView geolocationUsageState], WKGeolocationUsageStateNone);

    [uiDelegate decidePendingPermissionRequest:YES];
    EXPECT_TRUE(waitForUsageState(webView.get(), WKGeolocationUsageStateActive));

    Vector<WKGeolocationUsageState> expectedChanges { WKGeolocationUsageStateActive };
    EXPECT_EQ([observer changes], expectedChanges);
}

TEST(GeolocationUsageState, DeniedRequestIsNotUse)
{
    auto [webView, uiDelegate] = createWebView();
    [uiDelegate setAllowsGeolocation:NO];
    RetainPtr observer = adoptNS([[GeolocationUsageStateObserver alloc] initWithWebView:webView.get()]);

    [webView objectByEvaluatingJavaScript:@"startWatch(); requestPosition()"];
    EXPECT_TRUE(Util::waitFor([&] {
        return [[webView objectByEvaluatingJavaScript:@"errorCount"] intValue] == 2;
    }));
    roundTrip(webView.get());
    EXPECT_EQ([webView geolocationUsageState], WKGeolocationUsageStateNone);
    EXPECT_TRUE([observer changes].isEmpty());
}

TEST(GeolocationUsageState, NewRequestCancelsRecentInterval)
{
    auto [webView, uiDelegate] = createWebView(0.5);

    [webView objectByEvaluatingJavaScript:@"startWatch()"];
    EXPECT_TRUE(waitForUsageState(webView.get(), WKGeolocationUsageStateActive));

    RetainPtr observer = adoptNS([[GeolocationUsageStateObserver alloc] initWithWebView:webView.get()]);
    [webView objectByEvaluatingJavaScript:@"clearWatch(); startWatch()"];
    EXPECT_TRUE(Util::waitFor([&] {
        return [observer changes].size() == 2;
    }));
    EXPECT_EQ([webView geolocationUsageState], WKGeolocationUsageStateActive);

    // Wait past the recent interval. The new watch cancelled it, so nothing changes.
    Util::runFor(1_s);
    EXPECT_EQ([webView geolocationUsageState], WKGeolocationUsageStateActive);

    Vector<WKGeolocationUsageState> expectedChanges { WKGeolocationUsageStateRecent, WKGeolocationUsageStateActive };
    EXPECT_EQ([observer changes], expectedChanges);
}

TEST(GeolocationUsageState, RecentIntervalRestartsAfterEachUse)
{
    auto [webView, uiDelegate] = createWebView(0.5);

    [webView objectByEvaluatingJavaScript:@"startWatch()"];
    EXPECT_TRUE(waitForUsageState(webView.get(), WKGeolocationUsageStateActive));
    // Wait for the watch's position before clearing it, so the position count below only depends on requestPosition().
    EXPECT_TRUE(Util::waitFor([&] {
        return [[webView objectByEvaluatingJavaScript:@"positionCount"] intValue] == 1;
    })) << "The watch didn't get a position";
    [webView objectByEvaluatingJavaScript:@"clearWatch()"];
    EXPECT_TRUE(waitForUsageState(webView.get(), WKGeolocationUsageStateRecent));

    [webView objectByEvaluatingJavaScript:@"requestPosition()"];
    EXPECT_TRUE(Util::waitFor([&] {
        return [[webView objectByEvaluatingJavaScript:@"positionCount"] intValue] == 2;
    })) << "getCurrentPosition() didn't get a position";
    EXPECT_TRUE(waitForUsageState(webView.get(), WKGeolocationUsageStateNone));
}

TEST(GeolocationUsageState, MainFrameNavigationClears)
{
    auto [webView, uiDelegate] = createWebView();

    [webView objectByEvaluatingJavaScript:@"startWatch()"];
    EXPECT_TRUE(waitForUsageState(webView.get(), WKGeolocationUsageStateActive));

    // The recent interval is long, so only the navigation can clear the state this soon.
    [webView synchronouslyLoadHTMLString:geolocationScript.createNSString().get() baseURL:[NSURL URLWithString:@"https://example.com/other"]];
    EXPECT_EQ([webView geolocationUsageState], WKGeolocationUsageStateNone);
    roundTrip(webView.get());
    EXPECT_EQ([webView geolocationUsageState], WKGeolocationUsageStateNone);
}

TEST(GeolocationUsageState, MainFrameNavigationClearsRecent)
{
    auto [webView, uiDelegate] = createWebView();

    [webView objectByEvaluatingJavaScript:@"requestPosition()"];
    EXPECT_TRUE(waitForUsageState(webView.get(), WKGeolocationUsageStateRecent));

    [webView synchronouslyLoadHTMLString:geolocationScript.createNSString().get() baseURL:[NSURL URLWithString:@"https://example.com/other"]];
    EXPECT_EQ([webView geolocationUsageState], WKGeolocationUsageStateNone);
}

TEST(GeolocationUsageState, SameDocumentNavigationDoesNotClear)
{
    auto [webView, uiDelegate] = createWebView();

    [webView objectByEvaluatingJavaScript:@"startWatch()"];
    EXPECT_TRUE(waitForUsageState(webView.get(), WKGeolocationUsageStateActive));

    navigateWithinDocument(webView.get(), @"location.hash = 'fragment'");
    navigateWithinDocument(webView.get(), @"history.pushState(null, '', '/pushed')");
    roundTrip(webView.get());
    EXPECT_EQ([webView geolocationUsageState], WKGeolocationUsageStateActive);

    [webView objectByEvaluatingJavaScript:@"clearWatch()"];
    EXPECT_TRUE(waitForUsageState(webView.get(), WKGeolocationUsageStateRecent));

    navigateWithinDocument(webView.get(), @"location.hash = 'another-fragment'");
    roundTrip(webView.get());
    EXPECT_EQ([webView geolocationUsageState], WKGeolocationUsageStateRecent);
}

TEST(GeolocationUsageState, SubframeNavigationDoesNotClear)
{
    RetainPtr configuration = adoptNS([[WKWebViewConfiguration alloc] init]);
    configuration.get().processPool = processPoolWithGeolocationProvider().get();
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectMake(0, 0, 800, 600) configuration:configuration.get()]);
    RetainPtr uiDelegate = adoptNS([[GeolocationUsageUIDelegate alloc] init]);
    [webView setUIDelegate:uiDelegate.get()];
    [webView _setGeolocationUsageRecentIntervalForTesting:1000];

    RetainPtr html = makeString(geolocationScript, "<iframe srcdoc='first'></iframe>"_s).createNSString();
    [webView synchronouslyLoadHTMLString:html.get() baseURL:[NSURL URLWithString:@"https://example.com/"]];

    [webView objectByEvaluatingJavaScript:@"startWatch()"];
    EXPECT_TRUE(waitForUsageState(webView.get(), WKGeolocationUsageStateActive));

    [webView objectByCallingAsyncFunction:@"return new Promise(resolve => { let iframe = document.querySelector('iframe'); iframe.onload = () => resolve(true); iframe.srcdoc = 'second'; })" withArguments:nil];
    roundTrip(webView.get());
    EXPECT_EQ([webView geolocationUsageState], WKGeolocationUsageStateActive);
}

TEST(GeolocationUsageState, CloseClears)
{
    auto [webView, uiDelegate] = createWebView();

    [webView objectByEvaluatingJavaScript:@"startWatch()"];
    EXPECT_TRUE(waitForUsageState(webView.get(), WKGeolocationUsageStateActive));

    RetainPtr observer = adoptNS([[GeolocationUsageStateObserver alloc] initWithWebView:webView.get()]);
    [webView _close];
    EXPECT_EQ([webView geolocationUsageState], WKGeolocationUsageStateNone);

    Vector<WKGeolocationUsageState> expectedChanges { WKGeolocationUsageStateNone };
    EXPECT_EQ([observer changes], expectedChanges);
}

TEST(GeolocationUsageState, WebProcessTerminationClears)
{
    auto [webView, uiDelegate] = createWebView();

    [webView objectByEvaluatingJavaScript:@"startWatch()"];
    EXPECT_TRUE(waitForUsageState(webView.get(), WKGeolocationUsageStateActive));

    [webView _killWebContentProcessAndResetState];
    EXPECT_TRUE(waitForUsageState(webView.get(), WKGeolocationUsageStateNone));
}

TEST(GeolocationUsageState, CrossSiteIframe)
{
    HTTPServer server({
        { "/mainframe"_s, { makeString(geolocationScript, "<iframe allow='geolocation' src='https://webkit.org/iframe'></iframe>"_s) } },
        { "/iframe"_s, { geolocationScript } },
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr configuration = server.httpsProxyConfiguration();
    configuration.get().processPool = processPoolWithGeolocationProvider().get();
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(configuration, CGRectMake(0, 0, 800, 600));

    RetainPtr uiDelegate = adoptNS([[GeolocationUsageUIDelegate alloc] init]);
    [webView setUIDelegate:uiDelegate.get()];
    [webView _setGeolocationUsageRecentIntervalForTesting:1000];

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];

    RetainPtr iframe = [webView firstChildFrame];
    EXPECT_NE([webView mainFrame].info._processIdentifier, iframe.get()._processIdentifier);

    // The iframe's process uses geolocation.
    [webView objectByEvaluatingJavaScript:@"startWatch()" inFrame:iframe.get()];
    EXPECT_TRUE(waitForUsageState(webView.get(), WKGeolocationUsageStateActive));

    // Both processes use it; the state stays active until neither does.
    [webView objectByEvaluatingJavaScript:@"startWatch()"];
    EXPECT_TRUE(Util::waitFor([&] {
        return [[webView objectByEvaluatingJavaScript:@"positionCount"] intValue] >= 1;
    }));
    [webView objectByEvaluatingJavaScript:@"clearWatch()" inFrame:iframe.get()];
    [webView stringByEvaluatingJavaScript:@"0" inFrame:iframe.get()];
    roundTrip(webView.get());
    EXPECT_EQ([webView geolocationUsageState], WKGeolocationUsageStateActive);

    [webView objectByEvaluatingJavaScript:@"clearWatch()"];
    EXPECT_TRUE(waitForUsageState(webView.get(), WKGeolocationUsageStateRecent));

    // A navigation that replaces the main frame's document clears it.
    // FIXME: Navigate to another site once a cross-site main frame navigation away from a page with a cross-site
    // iframe no longer hits the Document::updateLayout() assertion in the new web process.
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];
    EXPECT_EQ([webView geolocationUsageState], WKGeolocationUsageStateNone);
}

} // namespace TestWebKitAPI
