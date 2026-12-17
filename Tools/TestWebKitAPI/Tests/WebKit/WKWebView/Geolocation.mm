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

#if PLATFORM(IOS_FAMILY)

#import "Helpers/PlatformUtilities.h"
#import "Helpers/cocoa/HTTPServer.h"
#import "Helpers/cocoa/SiteIsolationTestUtilities.h"
#import "Helpers/cocoa/TestNavigationDelegate.h"
#import "Helpers/cocoa/TestUIDelegate.h"
#import "Helpers/cocoa/TestWKWebView.h"
#import <CoreLocation/CLLocation.h>
#import <WebCore/SecurityOriginData.h>
#import <WebKit/WKProcessPoolPrivate.h>
#import <WebKit/WKUIDelegatePrivate.h>
#import <WebKit/_WKGeolocationCoreLocationProvider.h>
#import <WebKit/_WKGeolocationPosition.h>
#import <cmath>
#import <wtf/MainThread.h>
#import <wtf/NeverDestroyed.h>
#import <wtf/RetainPtr.h>

static bool hasReceivedAlert;
static bool didShowGeolocationPrompt = false;

@interface TestWKWebViewForGeolocation : TestWKWebView
- (BOOL)_shouldBypassGeolocationPromptForTesting;
@end

@implementation TestWKWebViewForGeolocation
- (BOOL)_shouldBypassGeolocationPromptForTesting
{
    didShowGeolocationPrompt = true;
    return YES;
}
@end

constexpr double providerLatitude = 37.3348;
constexpr double providerLongitude = -122.009;

@interface TestCoreLocationProvider : NSObject<_WKGeolocationCoreLocationProvider>
@property (nonatomic) BOOL shouldAuthorizeGeolocation;
@property (nonatomic) BOOL authorizationWasRequested;
@property (nonatomic) BOOL simulateError;
@end

@implementation TestCoreLocationProvider {
    __unsafe_unretained id <_WKGeolocationCoreLocationListener> _listener;
}

// _WKGeolocationCoreLocationProvider implementation

- (void)setListener:(id <_WKGeolocationCoreLocationListener>)listener
{
    ASSERT(!_listener);
    _listener = listener;
}

- (void)requestGeolocationAuthorization
{
    _authorizationWasRequested = YES;
    WTF::callOnMainThread([shouldAuthorizeGeolocation = _shouldAuthorizeGeolocation, listener = _listener] {
        if (shouldAuthorizeGeolocation)
            [listener geolocationAuthorizationGranted];
        else
            [listener geolocationAuthorizationDenied];
    });
}

- (void)start
{
    ASSERT(_shouldAuthorizeGeolocation);
    WTF::callOnMainThread([listener = _listener, simulateError = _simulateError] {
        if (!simulateError) {
            RetainPtr location = adoptNS([[CLLocation alloc] initWithLatitude:providerLatitude longitude:providerLongitude]);
            [listener positionChanged:[_WKGeolocationPosition positionWithLocation:location.get()]];
        } else
            [listener errorOccurred:@"Error Message"];
    });
}

- (void)stop
{
}

- (void)setEnableHighAccuracy:(BOOL)flag
{
}

@end

@interface GeolocationTestUIDelegate : NSObject <WKUIDelegatePrivate>

@property (nonatomic) BOOL allowGeolocation;
@property (nonatomic) BOOL callDecisionHandlerTwice;
@property (nonatomic) BOOL authorizationWasRequested;
@property (nonatomic, readonly) NSString *alertMessage;

@end

@implementation GeolocationTestUIDelegate

static void expectException(void (^completionHandler)())
{
    bool exceptionThrown = false;
    @try {
        completionHandler();
    } @catch (NSException *exception) {
        EXPECT_WK_STREQ(NSInternalInconsistencyException, exception.name);
        exceptionThrown = true;
    }
    EXPECT_TRUE(exceptionThrown);
}

- (void)_webView:(WKWebView *)webView requestGeolocationAuthorizationForURL:(NSURL *)url frame:(WKFrameInfo *)frame decisionHandler:(void (^)(BOOL))decisionHandler
{
    _authorizationWasRequested = YES;
    decisionHandler(_allowGeolocation);

    if (_callDecisionHandlerTwice) {
        expectException(^ {
            decisionHandler(_allowGeolocation);
        });
    }
}

- (void)webView:(WKWebView *)webView runJavaScriptAlertPanelWithMessage:(NSString *)message initiatedByFrame:(WKFrameInfo *)frame completionHandler:(void (^)())completionHandler
{
    completionHandler();
    _alertMessage = message;
    hasReceivedAlert = true;
}

@end

@interface GeolocationOriginValidationDelegate : NSObject <WKUIDelegatePrivate>
@property (nonatomic, copy) void (^validationHandler)(WKSecurityOrigin *, WKFrameInfo *);
@end

@implementation GeolocationOriginValidationDelegate
- (void)_webView:(WKWebView *)webView requestGeolocationPermissionForOrigin:(WKSecurityOrigin *)origin initiatedByFrame:(WKFrameInfo *)frame decisionHandler:(void (^)(WKPermissionDecision))decisionHandler
{
    if (_validationHandler)
        _validationHandler(origin, frame);
    decisionHandler(WKPermissionDecisionGrant);
}
@end

@interface GeolocationURLValidationDelegate : NSObject <WKUIDelegatePrivate>
@property (nonatomic, copy) void (^validationHandler)(NSURL *);
@end

@implementation GeolocationURLValidationDelegate
- (void)_webView:(WKWebView *)webView requestGeolocationAuthorizationForURL:(NSURL *)url frame:(WKFrameInfo *)frame decisionHandler:(void (^)(BOOL))decisionHandler
{
    if (_validationHandler)
        _validationHandler(url);
    decisionHandler(YES);
}
@end

@interface GeolocationAccuracyTestUIDelegate : GeolocationTestUIDelegate

@property (nonatomic) _WKGeolocationDecision decision;
@property (nonatomic) _WKGeolocationAccuracy requestedAccuracy;

@end

@implementation GeolocationAccuracyTestUIDelegate

- (void)_webView:(WKWebView *)webView requestGeolocationAuthorizationForURL:(NSURL *)url frame:(WKFrameInfo *)frame requestedAccuracy:(_WKGeolocationAccuracy)requestedAccuracy decisionHandler:(void (^)(_WKGeolocationDecision))decisionHandler
{
    self.authorizationWasRequested = YES;
    _requestedAccuracy = requestedAccuracy;
    decisionHandler(_decision);
}

- (void)_webView:(WKWebView *)webView requestGeolocationAuthorizationForURL:(NSURL *)url frame:(WKFrameInfo *)frame decisionHandler:(void (^)(BOOL))decisionHandler
{
    ADD_FAILURE() << "The old yes/no SPI must not be used when the accuracy SPI is implemented.";
    decisionHandler(NO);
}

@end

namespace TestWebKitAPI {

// These tests need to use TestWKWebView because it sets up a visible window for the web
// view. Without this, the web process would wait until the page is visible before sending
// the requests to the UI process.

TEST(Geolocation, PermissionOriginDuringPendingNavigation)
{
    TestWebKitAPI::HTTPServer server({
        { "/source"_s, { "<script>function requestPosition() { navigator.geolocation.getCurrentPosition(function() { }, function() { }); }</script>"_s } },
        { "/target"_s, { "hi"_s } }
    }, TestWebKitAPI::HTTPServer::Protocol::HttpsProxy);

    RetainPtr configuration = server.httpsProxyConfiguration();
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configuration.get()]);

    RetainPtr uiDelegate = adoptNS([[GeolocationOriginValidationDelegate alloc] init]);
    [webView setUIDelegate:uiDelegate.get()];
    RetainPtr navigationDelegate = adoptNS([TestNavigationDelegate new]);
    [navigationDelegate allowAnyTLSCertificate];
    [webView setNavigationDelegate:navigationDelegate.get()];

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example1.com/source"]]];
    [navigationDelegate waitForDidFinishNavigation];

    // Fire the geolocation request after a navigation to example2.com has started (so the page's
    // active URL is already example2.com) but before it commits.
    navigationDelegate.get().didStartProvisionalNavigation = ^(WKWebView *, WKNavigation *) {
        [webView evaluateJavaScript:@"requestPosition();" completionHandler:nil];
    };
    static bool receivedPermissionRequest;
    receivedPermissionRequest = false;
    [uiDelegate setValidationHandler:[&](WKSecurityOrigin *origin, WKFrameInfo *frame) {
        EXPECT_WK_STREQ(origin.protocol, @"https");
        EXPECT_WK_STREQ(origin.host, @"example1.com");
        EXPECT_WK_STREQ(frame.securityOrigin.host, @"example1.com");
        receivedPermissionRequest = true;
    }];
    [webView evaluateJavaScript:@"location.href = 'https://example2.com/target'" completionHandler:nil];
    TestWebKitAPI::Util::run(&receivedPermissionRequest);
}

TEST(Geolocation, PermissionURLDuringPendingNavigation)
{
    TestWebKitAPI::HTTPServer server({
        { "/source"_s, { "<script>function requestPosition() { navigator.geolocation.getCurrentPosition(function() { }, function() { }); }</script>"_s } },
        { "/target"_s, { "hi"_s } }
    }, TestWebKitAPI::HTTPServer::Protocol::HttpsProxy);

    RetainPtr coreLocationProvider = adoptNS([[TestCoreLocationProvider alloc] init]);
    coreLocationProvider.get().shouldAuthorizeGeolocation = YES;
    RetainPtr processPool = adoptNS([[WKProcessPool alloc] init]);
    processPool.get()._coreLocationProvider = coreLocationProvider.get();

    RetainPtr configuration = server.httpsProxyConfiguration();
    configuration.get().processPool = processPool.get();
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configuration.get()]);

    RetainPtr uiDelegate = adoptNS([[GeolocationURLValidationDelegate alloc] init]);
    [webView setUIDelegate:uiDelegate.get()];
    RetainPtr navigationDelegate = adoptNS([TestNavigationDelegate new]);
    [navigationDelegate allowAnyTLSCertificate];
    [webView setNavigationDelegate:navigationDelegate.get()];

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example1.com/source"]]];
    [navigationDelegate waitForDidFinishNavigation];

    navigationDelegate.get().didStartProvisionalNavigation = ^(WKWebView *, WKNavigation *) {
        [webView evaluateJavaScript:@"requestPosition();" completionHandler:nil];
    };
    static bool receivedAuthorizationRequest;
    receivedAuthorizationRequest = false;
    [uiDelegate setValidationHandler:[&](NSURL *url) {
        EXPECT_WK_STREQ(url.scheme, @"https");
        EXPECT_WK_STREQ(url.host, @"example1.com");
        receivedAuthorizationRequest = true;
    }];
    [webView evaluateJavaScript:@"location.href = 'https://example2.com/target'" completionHandler:nil];
    TestWebKitAPI::Util::run(&receivedAuthorizationRequest);
}

TEST(Geolocation, DeniedByLocationProvider)
{
    RetainPtr uiDelegate = adoptNS([[GeolocationTestUIDelegate alloc] init]);
    RetainPtr coreLocationProvider = adoptNS([[TestCoreLocationProvider alloc] init]);
    RetainPtr processPool = adoptNS([[WKProcessPool alloc] init]);
    processPool.get()._coreLocationProvider = coreLocationProvider.get();
    RetainPtr config = adoptNS([[WKWebViewConfiguration alloc] init]);
    config.get().processPool = processPool.get();
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:config.get()]);
    webView.get().UIDelegate = uiDelegate.get();

    coreLocationProvider.get().shouldAuthorizeGeolocation = NO;
    uiDelegate.get().allowGeolocation = NO;
    
    hasReceivedAlert = false;
    [webView loadTestPageNamed:@"GeolocationGetCurrentPositionResult"];

    TestWebKitAPI::Util::run(&hasReceivedAlert);

    EXPECT_WK_STREQ(uiDelegate.get().alertMessage, "ERROR:1");
    EXPECT_TRUE(coreLocationProvider.get().authorizationWasRequested);
    EXPECT_FALSE(uiDelegate.get().authorizationWasRequested);
}

TEST(Geolocation, DeniedByAPI)
{
    RetainPtr uiDelegate = adoptNS([[GeolocationTestUIDelegate alloc] init]);
    RetainPtr coreLocationProvider = adoptNS([[TestCoreLocationProvider alloc] init]);
    RetainPtr processPool = adoptNS([[WKProcessPool alloc] init]);
    processPool.get()._coreLocationProvider = coreLocationProvider.get();
    RetainPtr config = adoptNS([[WKWebViewConfiguration alloc] init]);
    config.get().processPool = processPool.get();
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:config.get()]);
    webView.get().UIDelegate = uiDelegate.get();

    coreLocationProvider.get().shouldAuthorizeGeolocation = YES;
    uiDelegate.get().allowGeolocation = NO;

    hasReceivedAlert = false;
    [webView loadTestPageNamed:@"GeolocationGetCurrentPositionResult"];

    TestWebKitAPI::Util::run(&hasReceivedAlert);

    EXPECT_WK_STREQ(uiDelegate.get().alertMessage, "ERROR:1");
    EXPECT_TRUE(coreLocationProvider.get().authorizationWasRequested);
    EXPECT_TRUE(uiDelegate.get().authorizationWasRequested);
}

TEST(Geolocation, AllowedByAPI)
{
    RetainPtr uiDelegate = adoptNS([[GeolocationTestUIDelegate alloc] init]);
    RetainPtr coreLocationProvider = adoptNS([[TestCoreLocationProvider alloc] init]);
    RetainPtr processPool = adoptNS([[WKProcessPool alloc] init]);
    processPool.get()._coreLocationProvider = coreLocationProvider.get();
    RetainPtr config = adoptNS([[WKWebViewConfiguration alloc] init]);
    config.get().processPool = processPool.get();
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:config.get()]);
    webView.get().UIDelegate = uiDelegate.get();

    coreLocationProvider.get().shouldAuthorizeGeolocation = YES;
    uiDelegate.get().allowGeolocation = YES;

    hasReceivedAlert = false;
    [webView loadTestPageNamed:@"GeolocationGetCurrentPositionResult"];

    TestWebKitAPI::Util::run(&hasReceivedAlert);

    EXPECT_WK_STREQ(uiDelegate.get().alertMessage, "SUCCESS");
    EXPECT_TRUE(coreLocationProvider.get().authorizationWasRequested);
    EXPECT_TRUE(uiDelegate.get().authorizationWasRequested);
}

TEST(Geolocation, Error)
{
    RetainPtr uiDelegate = adoptNS([[GeolocationTestUIDelegate alloc] init]);
    RetainPtr coreLocationProvider = adoptNS([[TestCoreLocationProvider alloc] init]);
    RetainPtr processPool = adoptNS([[WKProcessPool alloc] init]);
    processPool.get()._coreLocationProvider = coreLocationProvider.get();
    RetainPtr config = adoptNS([[WKWebViewConfiguration alloc] init]);
    config.get().processPool = processPool.get();
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:config.get()]);
    webView.get().UIDelegate = uiDelegate.get();

    coreLocationProvider.get().shouldAuthorizeGeolocation = YES;
    coreLocationProvider.get().simulateError = YES;
    uiDelegate.get().allowGeolocation = YES;

    hasReceivedAlert = false;
    [webView loadTestPageNamed:@"GeolocationGetCurrentPositionResult"];

    TestWebKitAPI::Util::run(&hasReceivedAlert);

    EXPECT_WK_STREQ(uiDelegate.get().alertMessage, "ERROR:2");
    EXPECT_TRUE(coreLocationProvider.get().authorizationWasRequested);
    EXPECT_TRUE(uiDelegate.get().authorizationWasRequested);
}

TEST(Geolocation, DuplicateAuthorizationCallbackCalls)
{
    RetainPtr uiDelegate = adoptNS([[GeolocationTestUIDelegate alloc] init]);
    RetainPtr coreLocationProvider = adoptNS([[TestCoreLocationProvider alloc] init]);
    RetainPtr processPool = adoptNS([[WKProcessPool alloc] init]);
    processPool.get()._coreLocationProvider = coreLocationProvider.get();
    RetainPtr config = adoptNS([[WKWebViewConfiguration alloc] init]);
    config.get().processPool = processPool.get();
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:config.get()]);
    webView.get().UIDelegate = uiDelegate.get();

    coreLocationProvider.get().shouldAuthorizeGeolocation = YES;
    uiDelegate.get().allowGeolocation = YES;
    uiDelegate.get().callDecisionHandlerTwice = YES;

    hasReceivedAlert = false;
    [webView loadTestPageNamed:@"GeolocationGetCurrentPositionResult"];

    TestWebKitAPI::Util::run(&hasReceivedAlert);

    EXPECT_WK_STREQ(uiDelegate.get().alertMessage, "SUCCESS");
    EXPECT_TRUE(coreLocationProvider.get().authorizationWasRequested);
    EXPECT_TRUE(uiDelegate.get().authorizationWasRequested);
}

TEST(Geolocation, DelegateNotImplemented)
{
    RetainPtr coreLocationProvider = adoptNS([TestCoreLocationProvider new]);
    coreLocationProvider.get().shouldAuthorizeGeolocation = YES;
    RetainPtr processPool = adoptNS([WKProcessPool new]);
    processPool.get()._coreLocationProvider = coreLocationProvider.get();
    RetainPtr config = adoptNS([WKWebViewConfiguration new]);
    config.get().processPool = processPool.get();
    RetainPtr webView = adoptNS([[TestWKWebViewForGeolocation alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:config.get()]);
    EXPECT_FALSE(didShowGeolocationPrompt);
    [webView loadTestPageNamed:@"GeolocationGetCurrentPositionResult"];
    EXPECT_WK_STREQ([webView _test_waitForAlert], "SUCCESS");
    EXPECT_TRUE(coreLocationProvider.get().authorizationWasRequested);
    EXPECT_TRUE(didShowGeolocationPrompt);
}

struct Coordinates {
    double latitude { 0 };
    double longitude { 0 };
    double accuracy { 0 };
};

static RetainPtr<GeolocationAccuracyTestUIDelegate> runAccuracyTest(NSString *pageName, _WKGeolocationDecision decision)
{
    RetainPtr uiDelegate = adoptNS([GeolocationAccuracyTestUIDelegate new]);
    uiDelegate.get().decision = decision;

    RetainPtr coreLocationProvider = adoptNS([TestCoreLocationProvider new]);
    coreLocationProvider.get().shouldAuthorizeGeolocation = YES;
    RetainPtr processPool = adoptNS([WKProcessPool new]);
    processPool.get()._coreLocationProvider = coreLocationProvider.get();
    RetainPtr config = adoptNS([WKWebViewConfiguration new]);
    config.get().processPool = processPool.get();
    setFeatureEnabled(config.get(), @"GeolocationApproximateEnabled", true);
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:config.get()]);
    webView.get().UIDelegate = uiDelegate.get();

    hasReceivedAlert = false;
    [webView loadTestPageNamed:pageName];
    Util::run(&hasReceivedAlert);

    EXPECT_TRUE(uiDelegate.get().authorizationWasRequested);
    return uiDelegate;
}

static void parseCoordinates(NSString *message, Coordinates& result)
{
    RetainPtr parts = [message componentsSeparatedByString:@","];
    ASSERT_EQ(3U, [parts count]);
    result = { [parts objectAtIndex:0].doubleValue, [parts objectAtIndex:1].doubleValue, [parts objectAtIndex:2].doubleValue };
}

TEST(Geolocation, ApproximateGrantIsCoarsened)
{
    RetainPtr uiDelegate = runAccuracyTest(@"GeolocationGetCurrentPositionCoordinates", _WKGeolocationDecisionAllowApproximate);
    // The page asked with default options, so it wants precise; the user chose approximate anyway.
    EXPECT_EQ(_WKGeolocationAccuracyPrecise, uiDelegate.get().requestedAccuracy);

    Coordinates coordinates;
    ASSERT_NO_FATAL_FAILURE(parseCoordinates(uiDelegate.get().alertMessage, coordinates));
    EXPECT_NE(providerLatitude, coordinates.latitude);
    EXPECT_NE(providerLongitude, coordinates.longitude);
    // Coarsening snaps to a 5 km cell, so the result stays in the neighborhood of the true fix.
    EXPECT_LT(std::abs(coordinates.latitude - providerLatitude), 0.05);
    EXPECT_LT(std::abs(coordinates.longitude - providerLongitude), 0.06);
    EXPECT_GE(coordinates.accuracy, 5000.0);
}

TEST(Geolocation, ApproximateRequestIsReportedToSPI)
{
    RetainPtr uiDelegate = runAccuracyTest(@"GeolocationGetCurrentPositionApproximate", _WKGeolocationDecisionAllowApproximate);
    EXPECT_EQ(_WKGeolocationAccuracyApproximate, uiDelegate.get().requestedAccuracy);
    EXPECT_FALSE([uiDelegate.get().alertMessage hasPrefix:@"ERROR"]);
}

TEST(Geolocation, PreciseGrantIsNotCoarsened)
{
    RetainPtr uiDelegate = runAccuracyTest(@"GeolocationGetCurrentPositionCoordinates", _WKGeolocationDecisionAllowPrecise);
    Coordinates coordinates;
    ASSERT_NO_FATAL_FAILURE(parseCoordinates(uiDelegate.get().alertMessage, coordinates));
    EXPECT_DOUBLE_EQ(providerLatitude, coordinates.latitude);
    EXPECT_DOUBLE_EQ(providerLongitude, coordinates.longitude);
}

TEST(Geolocation, DeniedByAccuracySPI)
{
    RetainPtr uiDelegate = runAccuracyTest(@"GeolocationGetCurrentPositionCoordinates", _WKGeolocationDecisionDeny);
    EXPECT_WK_STREQ(uiDelegate.get().alertMessage, "ERROR:1");
}

static NSString * const geolocationWatchPage = @"<script>navigator.geolocation.watchPosition(function(position) { window.webkit.messageHandlers.testHandler.postMessage(`${position.coords.latitude},${position.coords.longitude},${position.coords.accuracy}`); }, function(error) { window.webkit.messageHandlers.testHandler.postMessage('ERROR:' + error.code); });</script>";

// Loads geolocationWatchPage with a watch that is first granted precise, and waits for its first position.
class GeolocationWatchingPage {
    WTF_MAKE_NONCOPYABLE(GeolocationWatchingPage);
public:
    explicit GeolocationWatchingPage(NSURL *baseURL)
    {
        coreLocationProvider.get().shouldAuthorizeGeolocation = YES;
        uiDelegate.get().decision = _WKGeolocationDecisionAllowPrecise;
        processPool.get()._coreLocationProvider = coreLocationProvider.get();
        RetainPtr config = adoptNS([[WKWebViewConfiguration alloc] init]);
        config.get().processPool = processPool.get();
        setFeatureEnabled(config.get(), @"GeolocationApproximateEnabled", true);
        webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:config.get()]);
        webView.get().UIDelegate = uiDelegate.get();
        [webView performAfterReceivingAnyMessage:^(NSString *message) {
            parseCoordinates(message, reported);
            didReport = true;
        }];
        [webView loadHTMLString:geolocationWatchPage baseURL:baseURL];
        Util::run(&didReport);
    }

    RetainPtr<GeolocationAccuracyTestUIDelegate> uiDelegate { adoptNS([[GeolocationAccuracyTestUIDelegate alloc] init]) };
    RetainPtr<TestCoreLocationProvider> coreLocationProvider { adoptNS([[TestCoreLocationProvider alloc] init]) };
    RetainPtr<WKProcessPool> processPool { adoptNS([[WKProcessPool alloc] init]) };
    RetainPtr<TestWKWebView> webView;
    Coordinates reported;
    bool didReport { false };
};

TEST(Geolocation, ResetPermissionAppliesNewAccuracyToAWatch)
{
    // The watch reports through a script message, not alert(). This page needs a real https origin so
    // that _resetGeolocationPermissionForWebsite: matches its registrable domain, and WebKit holds every
    // modal dialog until the navigation's safe browsing check finishes
    // (WebPageProxy::runNextModalJavaScriptDialogIfNeeded), which never happens where that service is
    // unreachable. An alert() here deadlocks: the web process blocks in the synchronous alert forever.
    GeolocationWatchingPage page { [NSURL URLWithString:@"https://webkit.org/"] };

    EXPECT_DOUBLE_EQ(providerLatitude, page.reported.latitude);

    page.uiDelegate.get().decision = _WKGeolocationDecisionAllowApproximate;
    page.didReport = false;
    [page.processPool _resetGeolocationPermissionForWebsite:@"webkit.org"];
    Util::run(&page.didReport);

    EXPECT_NE(providerLatitude, page.reported.latitude);
    EXPECT_GE(page.reported.accuracy, 5000.0);
}

TEST(Geolocation, ResetPermissionForAnotherSiteLeavesWatchAlone)
{
    GeolocationWatchingPage page { [NSURL URLWithString:@"https://webkit.org/"] };

    EXPECT_DOUBLE_EQ(providerLatitude, page.reported.latitude);

    page.uiDelegate.get().decision = _WKGeolocationDecisionAllowApproximate;
    page.coreLocationProvider.get().authorizationWasRequested = NO;
    [page.processPool _resetGeolocationPermissionForWebsite:@"example.com"];

    // The provider sets its flag synchronously when a re-ask reaches the UI process, and the UI delegate runs later,
    // so after a JavaScript round trip only the provider flag reliably shows a re-ask.
    [page.webView objectByEvaluatingJavaScript:@"1"];
    EXPECT_FALSE(page.coreLocationProvider.get().authorizationWasRequested);

    page.didReport = false;
    [page.processPool _resetGeolocationPermissionForWebsite:@"webkit.org"];
    Util::run(&page.didReport);

    EXPECT_NE(providerLatitude, page.reported.latitude);
    EXPECT_GE(page.reported.accuracy, 5000.0);
}

TEST(Geolocation, ResetPermissionWithNilWebsiteIsIgnored)
{
    // A file URL has no host, so its registrable domain is "nullOrigin", the same domain a nil or empty site becomes.
    // Without the guard, either call resets this page.
    GeolocationWatchingPage page { [NSURL fileURLWithPath:NSTemporaryDirectory() isDirectory:YES] };

    EXPECT_DOUBLE_EQ(providerLatitude, page.reported.latitude);

    page.uiDelegate.get().decision = _WKGeolocationDecisionAllowApproximate;
    page.didReport = false;
    page.coreLocationProvider.get().authorizationWasRequested = NO;
    [page.processPool _resetGeolocationPermissionForWebsite:nil];
    [page.processPool _resetGeolocationPermissionForWebsite:@""];

    [page.webView objectByEvaluatingJavaScript:@"1"];
    EXPECT_FALSE(page.coreLocationProvider.get().authorizationWasRequested);
    EXPECT_FALSE(page.didReport);
}

} // namespace TestWebKitAPI

#endif // PLATFORM(IOS_FAMILY)
