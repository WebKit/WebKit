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
#import "Helpers/cocoa/SiteIsolationTestUtilities.h"
#import "Helpers/cocoa/TestWKWebView.h"
#import "InstanceMethodSwizzler.h"
#import <WebKit/WKUIDelegate.h>
#import <wtf/RetainPtr.h>

constexpr double providerLatitude = 37.3348;
constexpr double providerLongitude = -122.009;

@interface GeolocationPromptUIDelegate : NSObject <WKUIDelegate>
@end

@implementation GeolocationPromptUIDelegate

- (void)webView:(WKWebView *)webView requestGeolocationPermissionForOrigin:(WKSecurityOrigin *)origin initiatedByFrame:(WKFrameInfo *)frame decisionHandler:(void (^)(WKPermissionDecision))decisionHandler
{
    decisionHandler(WKPermissionDecisionPrompt);
}

@end

namespace TestWebKitAPI {

struct Coordinates {
    double latitude { 0 };
    double longitude { 0 };
    double accuracy { 0 };
};

static void parseCoordinates(NSString *message, Coordinates& result)
{
    RetainPtr parts = [message componentsSeparatedByString:@","];
    ASSERT_EQ(3U, [parts count]);
    result = { [parts objectAtIndex:0].doubleValue, [parts objectAtIndex:1].doubleValue, [parts objectAtIndex:2].doubleValue };
}

static NSString * const geolocationPromptPage = @"<script>navigator.geolocation.getCurrentPosition(function(position) { window.webkit.messageHandlers.testHandler.postMessage(`${position.coords.latitude},${position.coords.longitude},${position.coords.accuracy}`); }, function(error) { window.webkit.messageHandlers.testHandler.postMessage('ERROR:' + error.code); });</script>";
static NSString * const geolocationApproximatePromptPage = @"<script>navigator.geolocation.getCurrentPosition(function(position) { window.webkit.messageHandlers.testHandler.postMessage(`${position.coords.latitude},${position.coords.longitude},${position.coords.accuracy}`); }, function(error) { window.webkit.messageHandlers.testHandler.postMessage('ERROR:' + error.code); }, { accuracyMode: 'approximate' });</script>";

static NSURL *geolocationPromptOrigin()
{
    return [NSURL URLWithString:@"https://geolocation-prompt.example/"];
}

static void expectCoarsened(const Coordinates& coordinates)
{
    EXPECT_NE(providerLatitude, coordinates.latitude);
    EXPECT_GE(coordinates.accuracy, 5000.0);
}

} // namespace TestWebKitAPI

#if PLATFORM(IOS_FAMILY)

#import "Helpers/cocoa/HTTPServer.h"
#import "Helpers/cocoa/TestNavigationDelegate.h"
#import "Helpers/cocoa/TestUIDelegate.h"
#import <CoreLocation/CLLocation.h>
#import <CoreLocation/CLLocationManager.h>
#import <UIKit/UIKit.h>
#import <WebCore/SecurityOriginData.h>
#import <WebKit/WKProcessPoolPrivate.h>
#import <WebKit/WKUIDelegatePrivate.h>
#import <WebKit/_WKGeolocationCoreLocationProvider.h>
#import <WebKit/_WKGeolocationPosition.h>
#import <cmath>
#import <objc/runtime.h>
#import <wtf/MainThread.h>
#import <wtf/NeverDestroyed.h>
#import <wtf/Scope.h>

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

// Call at the start of each test that uses the built-in prompt: the shared decider remembers answers per host for the whole process and on disk.
static void clearGeolocationPolicyDeciderCache()
{
    id decider = [NSClassFromString(@"WKWebGeolocationPolicyDecider") performSelector:NSSelectorFromString(@"sharedPolicyDecider")];
    [decider performSelector:NSSelectorFromString(@"clearCache")];
}

static NSArray<NSString *> *alertActionTitles(UIAlertController *alert)
{
    NSMutableArray<NSString *> *titles = [NSMutableArray array];
    for (UIAlertAction *action in alert.actions)
        [titles addObject:action.title];
    return titles;
}

static UIAlertAction *alertActionTitled(UIAlertController *alert, NSString *title)
{
    for (UIAlertAction *action in alert.actions) {
        if ([action.title isEqualToString:title])
            return action;
    }
    return nil;
}

static void tapAlertAction(UIAlertController *alert, NSString *title)
{
    UIAlertAction *chosen = alertActionTitled(alert, title);
    if (!chosen) {
        ADD_FAILURE() << "No alert action titled " << title.UTF8String;
        // Deny so that no geolocation challenge stays active after a failed lookup.
        chosen = alertActionTitled(alert, @"Don’t Allow");
    }
    if (!chosen)
        return;

    void (^handler)(UIAlertAction *) = [chosen valueForKey:@"handler"];
    ASSERT_TRUE(handler);
    handler(chosen);
}

static RetainPtr<TestWKWebView> createGeolocationPromptWebView(bool featureEnabled, id<WKUIDelegate> uiDelegate, bool hasPresentingViewController)
{
    RetainPtr coreLocationProvider = adoptNS([TestCoreLocationProvider new]);
    coreLocationProvider.get().shouldAuthorizeGeolocation = YES;
    RetainPtr processPool = adoptNS([WKProcessPool new]);
    processPool.get()._coreLocationProvider = coreLocationProvider.get();
    // The test provider must be registered before the delegate answers: the provider is created lazily on the first request through the page client.
    (void)[processPool.get() performSelector:NSSelectorFromString(@"_geolocationProvider")];
    RetainPtr config = adoptNS([WKWebViewConfiguration new]);
    config.get().processPool = processPool.get();
    setFeatureEnabled(config.get(), @"GeolocationApproximateEnabled", featureEnabled);
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:config.get()]);
    if (uiDelegate)
        webView.get().UIDelegate = uiDelegate;
    if (hasPresentingViewController) {
        RetainPtr rootViewController = adoptNS([[UIViewController alloc] init]);
        [[webView window] setRootViewController:rootViewController.get()];
        [rootViewController view].frame = [webView window].bounds;
        [[rootViewController view] addSubview:webView.get()];
    }
    return webView;
}

struct GeolocationPromptOptions {
    RetainPtr<NSArray<NSString *>> *presentedTitles { nullptr };
    bool featureEnabled { true };
    RetainPtr<UIAlertController> *presentedAlert { nullptr };
    id<WKUIDelegate> uiDelegate { nil };
    bool hasPresentingViewController { true };
    std::string *receivedMessage { nullptr };
    CLAuthorizationStatus authorizationStatus { kCLAuthorizationStatusAuthorizedWhenInUse };
};

// tapTitle nil means no prompt is expected; an unexpected prompt is dismissed and reported as a failure.
static void answerGeolocationPrompt(CLAccuracyAuthorization accuracyAuthorization, NSURL *origin, NSString *page, NSString *tapTitle, Coordinates& coordinates, const GeolocationPromptOptions& options = { })
{
    CLAuthorizationStatus authorizationStatus = options.authorizationStatus;
    auto authorizationStatusBlock = makeBlockPtr(^CLAuthorizationStatus(id) {
        return authorizationStatus;
    });
    auto accuracyAuthorizationBlock = makeBlockPtr(^CLAccuracyAuthorization(id) {
        return accuracyAuthorization;
    });
    InstanceMethodSwizzler authorizationStatusSwizzler { [CLLocationManager class], @selector(authorizationStatus), imp_implementationWithBlock(authorizationStatusBlock.get()) };
    InstanceMethodSwizzler accuracyAuthorizationSwizzler { [CLLocationManager class], @selector(accuracyAuthorization), imp_implementationWithBlock(accuracyAuthorizationBlock.get()) };

    RetainPtr<UIAlertController> presentedAlert;
    bool alertWasPresented = false;
    auto presentBlock = makeBlockPtr([&](id, UIViewController *viewController, BOOL, void (^)()) {
        if (auto *alert = dynamic_objc_cast<UIAlertController>(viewController)) {
            presentedAlert = alert;
            alertWasPresented = true;
            if (!tapTitle) {
                // No prompt is expected, so dismiss an unexpected one rather than leave the page waiting.
                RetainPtr unexpectedAlert = alert;
                dispatch_async(mainDispatchQueueSingleton(), ^{
                    tapAlertAction(unexpectedAlert.get(), @"Don’t Allow");
                });
            }
        }
    });
    InstanceMethodSwizzler presentSwizzler { [UIViewController class], @selector(presentViewController:animated:completion:), imp_implementationWithBlock(presentBlock.get()) };

    RetainPtr webView = createGeolocationPromptWebView(options.featureEnabled, options.uiDelegate, options.hasPresentingViewController);

    __block Coordinates reported;
    __block std::string reportedMessage;
    __block bool didReport = false;
    [webView performAfterReceivingAnyMessage:^(NSString *message) {
        reportedMessage = [message UTF8String];
        if (![message hasPrefix:@"ERROR:"])
            parseCoordinates(message, reported);
        didReport = true;
    }];

    [webView loadHTMLString:page baseURL:origin];
    if (tapTitle) {
        while (!alertWasPresented && !didReport)
            Util::spinRunLoop();
        if (!alertWasPresented) {
            ADD_FAILURE() << "expected a prompt but the page was answered without one";
            return;
        }
        ASSERT_TRUE(presentedAlert.get());
        if (options.presentedAlert)
            *options.presentedAlert = presentedAlert;
        if (options.presentedTitles)
            *options.presentedTitles = alertActionTitles(presentedAlert.get());
        tapAlertAction(presentedAlert.get(), tapTitle);
    }
    Util::run(&didReport);
    if (!tapTitle)
        EXPECT_FALSE(alertWasPresented);
    if (options.receivedMessage)
        *options.receivedMessage = reportedMessage;
    coordinates = reported;
}

static void expectDontAllowIsLastCancelAction(UIAlertController *alert)
{
    UIAlertAction *denyAction = alertActionTitled(alert, @"Don’t Allow");
    ASSERT_TRUE(denyAction);
    EXPECT_EQ(UIAlertActionStyleCancel, denyAction.style);
    EXPECT_TRUE([alert.actions.lastObject.title isEqualToString:@"Don’t Allow"]);
}

TEST(Geolocation, PromptOffersBothAccuraciesToAFullAccuracyApp)
{
    clearGeolocationPolicyDeciderCache();
    RetainPtr<NSArray<NSString *>> titles;
    RetainPtr<UIAlertController> alert;
    Coordinates coordinates;
    ASSERT_NO_FATAL_FAILURE(answerGeolocationPrompt(CLAccuracyAuthorizationFullAccuracy, geolocationPromptOrigin(), geolocationPromptPage, @"Allow Precise Location", coordinates, { .presentedTitles = &titles, .presentedAlert = &alert }));

    EXPECT_TRUE([titles.get() containsObject:@"Allow Approximate Location"]);
    EXPECT_TRUE([titles.get() containsObject:@"Allow Precise Location"]);
    EXPECT_TRUE([titles.get() containsObject:@"Don’t Allow"]);
    EXPECT_DOUBLE_EQ(providerLatitude, coordinates.latitude);
    ASSERT_TRUE(alert.get());
    EXPECT_WK_STREQ(@"Choose how precisely this website can use your location.", alert.get().message);
    expectDontAllowIsLastCancelAction(alert.get());
}

TEST(Geolocation, PromptApproximateChoiceCoarsensThePosition)
{
    clearGeolocationPolicyDeciderCache();
    Coordinates coordinates;
    ASSERT_NO_FATAL_FAILURE(answerGeolocationPrompt(CLAccuracyAuthorizationFullAccuracy, geolocationPromptOrigin(), geolocationPromptPage, @"Allow Approximate Location", coordinates));

    expectCoarsened(coordinates);
}

TEST(Geolocation, PromptRemembersApproximateAfterTwoAllows)
{
    clearGeolocationPolicyDeciderCache();
    NSURL *origin = geolocationPromptOrigin();
    Coordinates coordinates;
    ASSERT_NO_FATAL_FAILURE(answerGeolocationPrompt(CLAccuracyAuthorizationFullAccuracy, origin, geolocationPromptPage, @"Allow Approximate Location", coordinates));
    ASSERT_NO_FATAL_FAILURE(answerGeolocationPrompt(CLAccuracyAuthorizationFullAccuracy, origin, geolocationPromptPage, @"Allow Approximate Location", coordinates));
    ASSERT_NO_FATAL_FAILURE(answerGeolocationPrompt(CLAccuracyAuthorizationFullAccuracy, origin, geolocationPromptPage, nil, coordinates));

    expectCoarsened(coordinates);
}

TEST(Geolocation, PromptDoesNotRememberPreciseAfterApproximateThenPrecise)
{
    clearGeolocationPolicyDeciderCache();
    NSURL *origin = geolocationPromptOrigin();
    Coordinates coordinates;
    ASSERT_NO_FATAL_FAILURE(answerGeolocationPrompt(CLAccuracyAuthorizationFullAccuracy, origin, geolocationPromptPage, @"Allow Approximate Location", coordinates));
    ASSERT_NO_FATAL_FAILURE(answerGeolocationPrompt(CLAccuracyAuthorizationFullAccuracy, origin, geolocationPromptPage, @"Allow Precise Location", coordinates));
    // The helper fails the test if no alert is presented for this third load.
    ASSERT_NO_FATAL_FAILURE(answerGeolocationPrompt(CLAccuracyAuthorizationFullAccuracy, origin, geolocationPromptPage, @"Allow Precise Location", coordinates));
}

TEST(Geolocation, PromptKeepsRememberedPreciseAfterAnApproximateRequest)
{
    clearGeolocationPolicyDeciderCache();
    NSURL *origin = geolocationPromptOrigin();
    Coordinates coordinates;
    ASSERT_NO_FATAL_FAILURE(answerGeolocationPrompt(CLAccuracyAuthorizationFullAccuracy, origin, geolocationPromptPage, @"Allow Precise Location", coordinates));
    ASSERT_NO_FATAL_FAILURE(answerGeolocationPrompt(CLAccuracyAuthorizationFullAccuracy, origin, geolocationPromptPage, @"Allow Precise Location", coordinates));

    ASSERT_NO_FATAL_FAILURE(answerGeolocationPrompt(CLAccuracyAuthorizationFullAccuracy, origin, geolocationApproximatePromptPage, nil, coordinates));
    expectCoarsened(coordinates);

    ASSERT_NO_FATAL_FAILURE(answerGeolocationPrompt(CLAccuracyAuthorizationFullAccuracy, origin, geolocationPromptPage, nil, coordinates));
    EXPECT_DOUBLE_EQ(providerLatitude, coordinates.latitude);
}

// WKWebGeolocationPolicyDecider keeps its history in a RetainPtr ivar, which holds only the object pointer.
static NSMutableDictionary *geolocationPolicyDeciderSites()
{
    Class deciderClass = NSClassFromString(@"WKWebGeolocationPolicyDecider");
    id decider = [deciderClass performSelector:NSSelectorFromString(@"sharedPolicyDecider")];
    Ivar sitesIvar = class_getInstanceVariable(deciderClass, "_sites");
    return *reinterpret_cast<NSMutableDictionary **>(reinterpret_cast<uint8_t *>(decider) + ivar_getOffset(sitesIvar));
}

TEST(Geolocation, PromptAsksAgainWhenTheStoredAnswerHasNoDate)
{
    clearGeolocationPolicyDeciderCache();
    NSURL *origin = geolocationPromptOrigin();
    Coordinates coordinates;
    ASSERT_NO_FATAL_FAILURE(answerGeolocationPrompt(CLAccuracyAuthorizationFullAccuracy, origin, geolocationPromptPage, @"Allow Precise Location", coordinates));

    [geolocationPolicyDeciderSites() setObject:@{ @"ChallengeCount": @2, @"ChallengeApproximate": @NO } forKey:origin.host];
    ASSERT_NO_FATAL_FAILURE(answerGeolocationPrompt(CLAccuracyAuthorizationFullAccuracy, origin, geolocationPromptPage, @"Allow Precise Location", coordinates));
}

TEST(Geolocation, PromptAsksAgainWhenAnApproximateAnswerIsRememberedAndTheFeatureIsOff)
{
    clearGeolocationPolicyDeciderCache();
    NSURL *origin = geolocationPromptOrigin();
    Coordinates coordinates;
    ASSERT_NO_FATAL_FAILURE(answerGeolocationPrompt(CLAccuracyAuthorizationFullAccuracy, origin, geolocationPromptPage, @"Allow Approximate Location", coordinates));
    ASSERT_NO_FATAL_FAILURE(answerGeolocationPrompt(CLAccuracyAuthorizationFullAccuracy, origin, geolocationPromptPage, @"Allow Approximate Location", coordinates));

    // The helper fails the test if no alert is presented.
    ASSERT_NO_FATAL_FAILURE(answerGeolocationPrompt(CLAccuracyAuthorizationFullAccuracy, origin, geolocationPromptPage, @"Allow", coordinates, { .featureEnabled = false }));
    EXPECT_DOUBLE_EQ(providerLatitude, coordinates.latitude);
    EXPECT_LT(coordinates.accuracy, 5000.0);
}

TEST(Geolocation, PromptIsCappedForAnApproximateOnlyApp)
{
    clearGeolocationPolicyDeciderCache();
    RetainPtr<NSArray<NSString *>> titles;
    RetainPtr<UIAlertController> alert;
    Coordinates coordinates;
    ASSERT_NO_FATAL_FAILURE(answerGeolocationPrompt(CLAccuracyAuthorizationReducedAccuracy, geolocationPromptOrigin(), geolocationPromptPage, @"Allow", coordinates, { .presentedTitles = &titles, .presentedAlert = &alert }));

    EXPECT_EQ(2U, [titles.get() count]);
    EXPECT_TRUE([titles.get() containsObject:@"Allow"]);
    EXPECT_TRUE([titles.get() containsObject:@"Don’t Allow"]);
    EXPECT_FALSE([titles.get() containsObject:@"Allow Precise Location"]);
    EXPECT_FALSE([titles.get() containsObject:@"Allow Approximate Location"]);
    expectCoarsened(coordinates);
    ASSERT_TRUE(alert.get());
    expectDontAllowIsLastCancelAction(alert.get());
}

TEST(Geolocation, PromptIsUnchangedWhenTheFeatureIsOff)
{
    clearGeolocationPolicyDeciderCache();
    RetainPtr<NSArray<NSString *>> titles;
    RetainPtr<UIAlertController> alert;
    NSURL *origin = geolocationPromptOrigin();
    Coordinates coordinates;
    ASSERT_NO_FATAL_FAILURE(answerGeolocationPrompt(CLAccuracyAuthorizationFullAccuracy, origin, geolocationPromptPage, @"Allow", coordinates, { .presentedTitles = &titles, .featureEnabled = false, .presentedAlert = &alert }));

    ASSERT_TRUE(alert.get());
    NSString *expectedTitle = [NSString stringWithFormat:@"“%@” would like to use your current location.", origin.host];
    EXPECT_WK_STREQ(expectedTitle, alert.get().title);
    EXPECT_WK_STREQ(@"This website will use your precise location because “TestWebKitAPI” currently has access to your precise location.", alert.get().message);
    EXPECT_EQ(2U, [titles.get() count]);
    EXPECT_TRUE([titles.get() containsObject:@"Allow"]);
    EXPECT_TRUE([titles.get() containsObject:@"Don’t Allow"]);
    EXPECT_DOUBLE_EQ(providerLatitude, coordinates.latitude);
    EXPECT_LT(coordinates.accuracy, 5000.0);
    EXPECT_TRUE([titles.get() isEqualToArray:(@[@"Don’t Allow", @"Allow"])]);
    EXPECT_EQ(UIAlertActionStyleDefault, alertActionTitled(alert.get(), @"Don’t Allow").style);
}

TEST(Geolocation, PromptAnswersPreciseForAnApproximateOnlyAppWhenTheFeatureIsOff)
{
    clearGeolocationPolicyDeciderCache();
    Coordinates coordinates;
    ASSERT_NO_FATAL_FAILURE(answerGeolocationPrompt(CLAccuracyAuthorizationReducedAccuracy, geolocationPromptOrigin(), geolocationPromptPage, @"Allow", coordinates, { .featureEnabled = false }));

    EXPECT_DOUBLE_EQ(providerLatitude, coordinates.latitude);
}

TEST(Geolocation, PromptMessageSaysApproximateWhenThePageAskedForApproximate)
{
    clearGeolocationPolicyDeciderCache();
    RetainPtr<UIAlertController> alert;
    Coordinates coordinates;
    ASSERT_NO_FATAL_FAILURE(answerGeolocationPrompt(CLAccuracyAuthorizationFullAccuracy, geolocationPromptOrigin(), geolocationApproximatePromptPage, @"Allow", coordinates, { .presentedAlert = &alert }));

    ASSERT_TRUE(alert.get());
    EXPECT_WK_STREQ(@"This website asked for your approximate location.", alert.get().message);
}

TEST(Geolocation, PromptAsksAgainForPreciseAfterTwoSingleAllowsOnAnApproximatePage)
{
    clearGeolocationPolicyDeciderCache();
    NSURL *origin = geolocationPromptOrigin();
    Coordinates coordinates;
    ASSERT_NO_FATAL_FAILURE(answerGeolocationPrompt(CLAccuracyAuthorizationFullAccuracy, origin, geolocationApproximatePromptPage, @"Allow", coordinates));
    ASSERT_NO_FATAL_FAILURE(answerGeolocationPrompt(CLAccuracyAuthorizationFullAccuracy, origin, geolocationApproximatePromptPage, @"Allow", coordinates));

    RetainPtr<NSArray<NSString *>> titles;
    ASSERT_NO_FATAL_FAILURE(answerGeolocationPrompt(CLAccuracyAuthorizationFullAccuracy, origin, geolocationPromptPage, @"Allow Precise Location", coordinates, { .presentedTitles = &titles }));
    EXPECT_TRUE([titles.get() containsObject:@"Allow Approximate Location"]);
    EXPECT_TRUE([titles.get() containsObject:@"Allow Precise Location"]);
    EXPECT_DOUBLE_EQ(providerLatitude, coordinates.latitude);
    EXPECT_LT(coordinates.accuracy, 5000.0);
}

TEST(Geolocation, PromptAsksAgainForPreciseAfterTwoSingleAllowsWhenTheAppWasApproximateOnly)
{
    clearGeolocationPolicyDeciderCache();
    NSURL *origin = geolocationPromptOrigin();
    Coordinates coordinates;
    ASSERT_NO_FATAL_FAILURE(answerGeolocationPrompt(CLAccuracyAuthorizationReducedAccuracy, origin, geolocationPromptPage, @"Allow", coordinates));
    ASSERT_NO_FATAL_FAILURE(answerGeolocationPrompt(CLAccuracyAuthorizationReducedAccuracy, origin, geolocationPromptPage, @"Allow", coordinates));

    RetainPtr<NSArray<NSString *>> titles;
    ASSERT_NO_FATAL_FAILURE(answerGeolocationPrompt(CLAccuracyAuthorizationFullAccuracy, origin, geolocationPromptPage, @"Allow Precise Location", coordinates, { .presentedTitles = &titles }));
    EXPECT_TRUE([titles.get() containsObject:@"Allow Approximate Location"]);
    EXPECT_TRUE([titles.get() containsObject:@"Allow Precise Location"]);
    EXPECT_DOUBLE_EQ(providerLatitude, coordinates.latitude);
}

TEST(Geolocation, PromptStillRemembersRepeatedApproximateRequestsAfterTwoSingleAllows)
{
    clearGeolocationPolicyDeciderCache();
    NSURL *origin = geolocationPromptOrigin();
    Coordinates coordinates;
    ASSERT_NO_FATAL_FAILURE(answerGeolocationPrompt(CLAccuracyAuthorizationFullAccuracy, origin, geolocationApproximatePromptPage, @"Allow", coordinates));
    ASSERT_NO_FATAL_FAILURE(answerGeolocationPrompt(CLAccuracyAuthorizationFullAccuracy, origin, geolocationApproximatePromptPage, @"Allow", coordinates));

    // The helper fails the test if an alert is presented for this third load.
    ASSERT_NO_FATAL_FAILURE(answerGeolocationPrompt(CLAccuracyAuthorizationFullAccuracy, origin, geolocationApproximatePromptPage, nil, coordinates));
    expectCoarsened(coordinates);
}

TEST(Geolocation, PromptDontAllowDeniesAndIsRememberedAfterTwoDenials)
{
    clearGeolocationPolicyDeciderCache();
    auto clearDenialsOnExit = makeScopeExit([] {
        clearGeolocationPolicyDeciderCache();
    });
    NSURL *origin = geolocationPromptOrigin();
    Coordinates coordinates;
    std::string message;
    ASSERT_NO_FATAL_FAILURE(answerGeolocationPrompt(CLAccuracyAuthorizationFullAccuracy, origin, geolocationPromptPage, @"Don’t Allow", coordinates, { .receivedMessage = &message }));
    EXPECT_STREQ("ERROR:1", message.c_str());
    ASSERT_NO_FATAL_FAILURE(answerGeolocationPrompt(CLAccuracyAuthorizationFullAccuracy, origin, geolocationPromptPage, @"Don’t Allow", coordinates, { .receivedMessage = &message }));

    ASSERT_NO_FATAL_FAILURE(answerGeolocationPrompt(CLAccuracyAuthorizationFullAccuracy, origin, geolocationPromptPage, nil, coordinates, { .receivedMessage = &message }));
    EXPECT_STREQ("ERROR:1", message.c_str());
}

TEST(Geolocation, DelegatePromptOffersBothAccuraciesAndPreciseIsGranted)
{
    RetainPtr uiDelegate = adoptNS([GeolocationPromptUIDelegate new]);
    RetainPtr<NSArray<NSString *>> titles;
    RetainPtr<UIAlertController> alert;
    Coordinates coordinates;
    ASSERT_NO_FATAL_FAILURE(answerGeolocationPrompt(CLAccuracyAuthorizationFullAccuracy, geolocationPromptOrigin(), geolocationPromptPage, @"Allow Precise Location", coordinates, { .presentedTitles = &titles, .presentedAlert = &alert, .uiDelegate = uiDelegate.get() }));

    EXPECT_TRUE([titles.get() isEqualToArray:(@[@"Allow Approximate Location", @"Allow Precise Location", @"Don’t Allow"])]);
    ASSERT_TRUE(alert.get());
    EXPECT_EQ(UIAlertActionStyleCancel, alertActionTitled(alert.get(), @"Don’t Allow").style);
    EXPECT_WK_STREQ(@"Choose how precisely this website can use your location.", alert.get().message);
    EXPECT_DOUBLE_EQ(providerLatitude, coordinates.latitude);
}

TEST(Geolocation, DelegatePromptOffersBothAccuraciesBeforeTheAppIsAskedForLocation)
{
    RetainPtr uiDelegate = adoptNS([GeolocationPromptUIDelegate new]);
    RetainPtr<NSArray<NSString *>> titles;
    RetainPtr<UIAlertController> alert;
    Coordinates coordinates;
    ASSERT_NO_FATAL_FAILURE(answerGeolocationPrompt(CLAccuracyAuthorizationReducedAccuracy, geolocationPromptOrigin(), geolocationPromptPage, @"Allow Precise Location", coordinates, { .presentedTitles = &titles, .presentedAlert = &alert, .uiDelegate = uiDelegate.get(), .authorizationStatus = kCLAuthorizationStatusNotDetermined }));

    EXPECT_TRUE([titles.get() isEqualToArray:(@[@"Allow Approximate Location", @"Allow Precise Location", @"Don’t Allow"])]);
    ASSERT_TRUE(alert.get());
    EXPECT_EQ(UIAlertActionStyleCancel, alertActionTitled(alert.get(), @"Don’t Allow").style);
    EXPECT_WK_STREQ(@"Choose how precisely this website can use your location.", alert.get().message);
    EXPECT_DOUBLE_EQ(providerLatitude, coordinates.latitude);
}

TEST(Geolocation, DelegatePromptApproximateChoiceIsGrantedApproximate)
{
    RetainPtr uiDelegate = adoptNS([GeolocationPromptUIDelegate new]);
    RetainPtr<UIAlertController> alert;
    Coordinates coordinates;
    ASSERT_NO_FATAL_FAILURE(answerGeolocationPrompt(CLAccuracyAuthorizationFullAccuracy, geolocationPromptOrigin(), geolocationPromptPage, @"Allow Approximate Location", coordinates, { .presentedAlert = &alert, .uiDelegate = uiDelegate.get() }));

    ASSERT_TRUE(alert.get());
    EXPECT_WK_STREQ(@"Choose how precisely this website can use your location.", alert.get().message);
    expectCoarsened(coordinates);
}

TEST(Geolocation, DelegatePromptForAnApproximateRequestGrantsApproximate)
{
    RetainPtr uiDelegate = adoptNS([GeolocationPromptUIDelegate new]);
    RetainPtr<NSArray<NSString *>> titles;
    RetainPtr<UIAlertController> alert;
    Coordinates coordinates;
    ASSERT_NO_FATAL_FAILURE(answerGeolocationPrompt(CLAccuracyAuthorizationFullAccuracy, geolocationPromptOrigin(), geolocationApproximatePromptPage, @"Allow", coordinates, { .presentedTitles = &titles, .presentedAlert = &alert, .uiDelegate = uiDelegate.get() }));

    EXPECT_TRUE([titles.get() isEqualToArray:(@[@"Allow", @"Don’t Allow"])]);
    ASSERT_TRUE(alert.get());
    EXPECT_WK_STREQ(@"This website asked for your approximate location.", alert.get().message);
    expectCoarsened(coordinates);
}

TEST(Geolocation, DelegatePromptIsUnchangedWhenTheFeatureIsOff)
{
    RetainPtr uiDelegate = adoptNS([GeolocationPromptUIDelegate new]);
    RetainPtr<NSArray<NSString *>> titles;
    RetainPtr<UIAlertController> alert;
    Coordinates coordinates;
    ASSERT_NO_FATAL_FAILURE(answerGeolocationPrompt(CLAccuracyAuthorizationFullAccuracy, geolocationPromptOrigin(), geolocationPromptPage, @"Allow", coordinates, { .presentedTitles = &titles, .featureEnabled = false, .presentedAlert = &alert, .uiDelegate = uiDelegate.get() }));

    EXPECT_TRUE([titles.get() isEqualToArray:(@[@"Allow", @"Don’t Allow"])]);
    ASSERT_TRUE(alert.get());
    EXPECT_TRUE([alert.get().title hasPrefix:@"Allow “"]);
    EXPECT_TRUE([alert.get().title hasSuffix:@"” to use your current location?"]);
    EXPECT_TRUE(alert.get().message == nil);
    EXPECT_EQ(UIAlertActionStyleDefault, alertActionTitled(alert.get(), @"Allow").style);
    EXPECT_EQ(UIAlertActionStyleCancel, alertActionTitled(alert.get(), @"Don’t Allow").style);
    EXPECT_DOUBLE_EQ(providerLatitude, coordinates.latitude);
}

TEST(Geolocation, DelegatePromptWithoutAPresentingViewControllerDeniesTheRequest)
{
    RetainPtr uiDelegate = adoptNS([GeolocationPromptUIDelegate new]);
    Coordinates coordinates;
    std::string message;
    ASSERT_NO_FATAL_FAILURE(answerGeolocationPrompt(CLAccuracyAuthorizationFullAccuracy, geolocationPromptOrigin(), geolocationPromptPage, nil, coordinates, { .uiDelegate = uiDelegate.get(), .hasPresentingViewController = false, .receivedMessage = &message }));

    EXPECT_STREQ("ERROR:1", message.c_str());
}

TEST(Geolocation, DelegatePromptForAnApproximateOnlyAppGrantsApproximate)
{
    RetainPtr uiDelegate = adoptNS([GeolocationPromptUIDelegate new]);
    RetainPtr<NSArray<NSString *>> titles;
    RetainPtr<UIAlertController> alert;
    Coordinates coordinates;
    ASSERT_NO_FATAL_FAILURE(answerGeolocationPrompt(CLAccuracyAuthorizationReducedAccuracy, geolocationPromptOrigin(), geolocationPromptPage, @"Allow", coordinates, { .presentedTitles = &titles, .presentedAlert = &alert, .uiDelegate = uiDelegate.get() }));

    EXPECT_TRUE([titles.get() isEqualToArray:(@[@"Allow", @"Don’t Allow"])]);
    ASSERT_TRUE(alert.get());
    EXPECT_TRUE([alert.get().message hasPrefix:@"This website will use your approximate location because “"]);
    EXPECT_TRUE([alert.get().message hasSuffix:@"” currently has access to your approximate location."]);
    expectCoarsened(coordinates);
}

TEST(Geolocation, DelegatePromptThatUIKitDropsDeniesTheRequest)
{
    bool alertWasPresented = false;
    auto presentBlock = makeBlockPtr([&](id, UIViewController *viewController, BOOL, void (^)()) {
        if (dynamic_objc_cast<UIAlertController>(viewController))
            alertWasPresented = true;
    });
    InstanceMethodSwizzler presentSwizzler { [UIViewController class], @selector(presentViewController:animated:completion:), imp_implementationWithBlock(presentBlock.get()) };

    RetainPtr uiDelegate = adoptNS([GeolocationPromptUIDelegate new]);
    RetainPtr webView = createGeolocationPromptWebView(true, uiDelegate.get(), true);

    __block std::string message;
    __block bool didReport = false;
    [webView performAfterReceivingAnyMessage:^(NSString *receivedMessage) {
        message = [receivedMessage UTF8String];
        didReport = true;
    }];
    [webView loadHTMLString:geolocationPromptPage baseURL:geolocationPromptOrigin()];

    EXPECT_TRUE(Util::runFor(&didReport, 10_s));
    EXPECT_TRUE(alertWasPresented);
    EXPECT_STREQ("ERROR:1", message.c_str());
}

} // namespace TestWebKitAPI

#endif // PLATFORM(IOS_FAMILY)

#if PLATFORM(MAC)

#import <AppKit/AppKit.h>
#import <WebKit/WKContext.h>
#import <WebKit/WKGeolocationManager.h>
#import <WebKit/WKGeolocationPosition.h>
#import <wtf/BlockPtr.h>
#import <wtf/darwin/DispatchExtras.h>

namespace TestWebKitAPI {

static void answerMacGeolocationPrompt(NSURL *origin, NSString *page, NSString *tapTitle, std::string& message, RetainPtr<NSArray<NSString *>> *presentedTitles = nullptr, bool featureEnabled = true, RetainPtr<NSString> *presentedInformativeText = nullptr)
{
    RetainPtr<NSArray<NSString *>> alertTitles;
    RetainPtr<NSString> alertInformativeText;
    bool alertWasPresented = false;
    auto beginSheetBlock = makeBlockPtr([&](NSAlert *alert, NSWindow *, void (^completionHandler)(NSModalResponse)) {
        alertWasPresented = true;
        alertTitles = [alert.buttons valueForKey:@"title"];
        alertInformativeText = [alert informativeText];
        NSUInteger buttonIndex = [alertTitles.get() indexOfObject:tapTitle];
        if (buttonIndex == NSNotFound) {
            ADD_FAILURE() << "No alert button titled " << tapTitle.UTF8String;
            buttonIndex = [alertTitles.get() count] - 1;
        }
        NSModalResponse response = NSAlertFirstButtonReturn + buttonIndex;
        auto answer = makeBlockPtr(completionHandler);
        dispatch_async(mainDispatchQueueSingleton(), ^{
            answer(response);
        });
    });
    InstanceMethodSwizzler alertSwizzler { [NSAlert class], @selector(beginSheetModalForWindow:completionHandler:), imp_implementationWithBlock(beginSheetBlock.get()) };

    RetainPtr processPool = adoptNS([WKProcessPool new]);
    WKGeolocationProviderV1 provider;
    zeroBytes(provider);
    provider.base.version = 1;
    provider.startUpdating = [](WKGeolocationManagerRef manager, const void*) {
        WKGeolocationManagerProviderDidChangePosition(manager, adoptWK(WKGeolocationPositionCreate(0, providerLatitude, providerLongitude, 10)).get());
    };
    WKGeolocationManagerSetProvider(WKContextGetGeolocationManager((WKContextRef)processPool.get()), &provider.base);

    RetainPtr config = adoptNS([WKWebViewConfiguration new]);
    config.get().processPool = processPool.get();
    setFeatureEnabled(config.get(), @"GeolocationApproximateEnabled", featureEnabled);
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:config.get()]);
    RetainPtr uiDelegate = adoptNS([GeolocationPromptUIDelegate new]);
    webView.get().UIDelegate = uiDelegate.get();

    __block std::string reported;
    __block bool didReport = false;
    [webView performAfterReceivingAnyMessage:^(NSString *receivedMessage) {
        reported = [receivedMessage UTF8String];
        didReport = true;
    }];

    [webView loadHTMLString:page baseURL:origin];
    Util::run(&didReport);
    EXPECT_TRUE(alertWasPresented);
    if (presentedTitles)
        *presentedTitles = alertTitles;
    if (presentedInformativeText)
        *presentedInformativeText = alertInformativeText;
    message = reported;
}

static Coordinates macCoordinates(const std::string& message)
{
    Coordinates coordinates;
    parseCoordinates(@(message.c_str()), coordinates);
    return coordinates;
}

TEST(Geolocation, MacPromptOffersBothAccuraciesForAPreciseRequest)
{
    RetainPtr<NSArray<NSString *>> titles;
    RetainPtr<NSString> informativeText;
    std::string message;
    ASSERT_NO_FATAL_FAILURE(answerMacGeolocationPrompt(geolocationPromptOrigin(), geolocationPromptPage, @"Don’t Allow", message, &titles, true, &informativeText));

    NSArray<NSString *> *expectedTitles = @[@"Allow Precise Location", @"Allow Approximate Location", @"Don’t Allow"];
    EXPECT_TRUE([titles.get() isEqualToArray:expectedTitles]);
    EXPECT_WK_STREQ(@"Choose how precisely this website can use your location.", informativeText.get());
    EXPECT_STREQ("ERROR:1", message.c_str());
}

TEST(Geolocation, MacPromptOffersASingleAllowForAnApproximateRequest)
{
    RetainPtr<NSArray<NSString *>> titles;
    RetainPtr<NSString> informativeText;
    std::string message;
    ASSERT_NO_FATAL_FAILURE(answerMacGeolocationPrompt(geolocationPromptOrigin(), geolocationApproximatePromptPage, @"Don’t Allow", message, &titles, true, &informativeText));

    NSArray<NSString *> *expectedTitles = @[@"Allow", @"Don’t Allow"];
    EXPECT_TRUE([titles.get() isEqualToArray:expectedTitles]);
    EXPECT_WK_STREQ(@"This website asked for your approximate location.", informativeText.get());
    EXPECT_STREQ("ERROR:1", message.c_str());
}

TEST(Geolocation, MacPromptPreciseChoiceIsGrantedPrecise)
{
    std::string message;
    ASSERT_NO_FATAL_FAILURE(answerMacGeolocationPrompt(geolocationPromptOrigin(), geolocationPromptPage, @"Allow Precise Location", message));

    Coordinates coordinates = macCoordinates(message);
    EXPECT_DOUBLE_EQ(providerLatitude, coordinates.latitude);
    EXPECT_DOUBLE_EQ(providerLongitude, coordinates.longitude);
}

TEST(Geolocation, MacPromptApproximateChoiceIsGrantedApproximate)
{
    std::string message;
    ASSERT_NO_FATAL_FAILURE(answerMacGeolocationPrompt(geolocationPromptOrigin(), geolocationPromptPage, @"Allow Approximate Location", message));

    expectCoarsened(macCoordinates(message));
}

TEST(Geolocation, MacPromptAllowForAnApproximateRequestIsGrantedApproximate)
{
    std::string message;
    ASSERT_NO_FATAL_FAILURE(answerMacGeolocationPrompt(geolocationPromptOrigin(), geolocationApproximatePromptPage, @"Allow", message));

    expectCoarsened(macCoordinates(message));
}

TEST(Geolocation, MacPromptIsUnchangedWhenTheFeatureIsOff)
{
    RetainPtr<NSArray<NSString *>> titles;
    RetainPtr<NSString> informativeText;
    std::string message;
    ASSERT_NO_FATAL_FAILURE(answerMacGeolocationPrompt(geolocationPromptOrigin(), geolocationPromptPage, @"Don’t Allow", message, &titles, false, &informativeText));

    NSArray<NSString *> *expectedTitles = @[@"Allow", @"Don’t Allow"];
    EXPECT_TRUE([titles.get() isEqualToArray:expectedTitles]);
    EXPECT_WK_STREQ(@"", informativeText.get());
    EXPECT_STREQ("ERROR:1", message.c_str());

    std::string allowMessage;
    ASSERT_NO_FATAL_FAILURE(answerMacGeolocationPrompt(geolocationPromptOrigin(), geolocationPromptPage, @"Allow", allowMessage, nullptr, false));
    Coordinates coordinates = macCoordinates(allowMessage);
    EXPECT_DOUBLE_EQ(providerLatitude, coordinates.latitude);
    EXPECT_DOUBLE_EQ(providerLongitude, coordinates.longitude);
}

} // namespace TestWebKitAPI

#endif // PLATFORM(MAC)
