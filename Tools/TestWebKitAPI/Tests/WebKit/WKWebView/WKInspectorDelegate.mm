/*
 * Copyright (C) 2017-2021 Apple Inc. All rights reserved.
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

#import "Helpers/Test.h"
#import "Helpers/Utilities.h"
#import "Helpers/cocoa/SiteIsolationTestUtilities.h"
#import "Helpers/cocoa/TestWKWebView.h"
#import <WebKit/WKPreferencesPrivate.h>
#import <WebKit/WKURLSchemeHandler.h>
#import <WebKit/WKURLSchemeTask.h>
#import <WebKit/WKWebViewPrivate.h>
#import <WebKit/WKWebViewPrivateForTesting.h>
#import <WebKit/_WKInspector.h>
#import <WebKit/_WKInspectorConfiguration.h>
#import <WebKit/_WKInspectorDebuggableInfo.h>
#import <WebKit/_WKInspectorDelegate.h>
#import <WebKit/_WKInspectorPrivateForTesting.h>
#import <wtf/RetainPtr.h>
#import <wtf/SetForScope.h>

#if PLATFORM(MAC)

@class InspectorDelegate;
@class SimpleURLSchemeHandler;

static bool inspectorFrontendLoadedCalled = false;
static bool willCloseLocalInspectorCalled = false;
static bool browserDomainEnabledForInspectorCalled = false;
static bool browserDomainDisabledForInspectorCalled = false;
static bool shouldCallInspectorCloseReentrantly = false;
static bool openURLExternallyCalled = false;
static bool configurationForLocalInspectorCalled = false;
static bool startURLSchemeTaskCalled = false;
static bool disablingSiteIsolationRequested = false;
static unsigned disablingSiteIsolationRequestCount = 0;

static RetainPtr<SimpleURLSchemeHandler> sharedSimpleURLSchemeHandler;
static RetainPtr<id <_WKInspectorDelegate>> sharedInspectorDelegate;
static RetainPtr<NSURL> urlToOpen;

static void resetInspectorGlobalState()
{
    inspectorFrontendLoadedCalled = false;
    willCloseLocalInspectorCalled = false;
    browserDomainEnabledForInspectorCalled = false;
    browserDomainDisabledForInspectorCalled = false;
    shouldCallInspectorCloseReentrantly = false;
    openURLExternallyCalled = false;
    configurationForLocalInspectorCalled = false;
    startURLSchemeTaskCalled = false;
    disablingSiteIsolationRequested = false;
    disablingSiteIsolationRequestCount = 0;

    sharedSimpleURLSchemeHandler.clear();
    sharedInspectorDelegate.clear();
    urlToOpen.clear();
}

@interface SimpleURLSchemeHandler : NSObject <WKURLSchemeHandler>
@property (nonatomic, weak) NSURL *expectedURL;
@end

@implementation SimpleURLSchemeHandler

- (void)webView:(WKWebView *)webView startURLSchemeTask:(id <WKURLSchemeTask>)task
{
    if (_expectedURL)
        EXPECT_STREQ(_expectedURL.absoluteString.UTF8String, task.request.URL.absoluteString.UTF8String);

    RetainPtr<NSURLResponse> response = adoptNS([[NSURLResponse alloc] initWithURL:task.request.URL MIMEType:@"text/html" expectedContentLength:1 textEncodingName:nil]);
    [task didReceiveResponse:response.get()];
    [task didReceiveData:[NSData dataWithBytes:"1" length:1]];
    [task didFinish];

    startURLSchemeTaskCalled = true;
}

- (void)webView:(WKWebView *)webView stopURLSchemeTask:(id <WKURLSchemeTask>)task
{
}

@end

@interface InspectorDelegate : NSObject <_WKInspectorDelegate>
@end

@implementation InspectorDelegate

- (void)inspector:(_WKInspector *)inspector openURLExternally:(NSURL *)url
{
    EXPECT_STREQ(url.absoluteString.UTF8String, urlToOpen.get().absoluteString.UTF8String);
    openURLExternallyCalled = true;
}

- (void)inspectorFrontendLoaded:(_WKInspector *)inspector
{
    inspectorFrontendLoadedCalled = true;
}

@end

@interface SiteIsolationDisablingInspectorDelegate : InspectorDelegate
@end

@implementation SiteIsolationDisablingInspectorDelegate

- (void)inspectorDidRequestDisablingSiteIsolation:(_WKInspector *)inspector
{
    EXPECT_TRUE(inspector.isConnected);
    disablingSiteIsolationRequested = true;
    ++disablingSiteIsolationRequestCount;
}

@end

@interface UIDelegateForTesting : NSObject <WKUIDelegate>
- (void)waitForDidAttachLocalInspector;
@end

@implementation UIDelegateForTesting {
    bool _didAttachLocalInspector;
}

- (_WKInspectorConfiguration *)_webView:(WKWebView *)webView configurationForLocalInspector:(_WKInspector *)inspector
{
    configurationForLocalInspectorCalled = true;

    sharedInspectorDelegate = [InspectorDelegate new];
    [inspector setDelegate:sharedInspectorDelegate.get()];

    sharedSimpleURLSchemeHandler = adoptNS([[SimpleURLSchemeHandler alloc] init]);
    RetainPtr inspectorConfiguration = adoptNS([[_WKInspectorConfiguration alloc] init]);
    [inspectorConfiguration setURLSchemeHandler:sharedSimpleURLSchemeHandler.get() forURLScheme:@"testing"];
    return inspectorConfiguration.autorelease();
}

- (void)_webView:(WKWebView *)webView didAttachLocalInspector:(_WKInspector *)inspector
{
    EXPECT_EQ(webView._inspector, inspector);

    _didAttachLocalInspector = true;
}

- (void)_webView:(WKWebView *)webView willCloseLocalInspector:(_WKInspector *)inspector
{
    EXPECT_EQ(webView._inspector, inspector);
    willCloseLocalInspectorCalled = true;

    if (shouldCallInspectorCloseReentrantly)
        [inspector close];
}

- (void)_webViewDidEnableInspectorBrowserDomain:(WKWebView *)webView
{
    browserDomainEnabledForInspectorCalled = true;
}

- (void)_webViewDidDisableInspectorBrowserDomain:(WKWebView *)webView
{
    browserDomainDisabledForInspectorCalled = true;
}

- (void)waitForDidAttachLocalInspector
{
    TestWebKitAPI::Util::run(&_didAttachLocalInspector);
}

@end

TEST(WKInspectorDelegate, InspectorLifecycleCallbacks)
{
    resetInspectorGlobalState();

    RetainPtr webViewConfiguration = adoptNS([WKWebViewConfiguration new]);
    webViewConfiguration.get().preferences._developerExtrasEnabled = YES;
    RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:CGRectMake(0, 0, 800, 600) configuration:webViewConfiguration.get()]);
    RetainPtr uiDelegate = adoptNS([UIDelegateForTesting new]);

    [webView setUIDelegate:uiDelegate.get()];
    [webView loadHTMLString:@"<head><title>Test page to be inspected</title></head><body><p>Filler content</p></body>" baseURL:[NSURL URLWithString:@"http://example.com/"]];

    EXPECT_FALSE(webView.get()._isBeingInspected);

    [[webView _inspector] show];

    [uiDelegate waitForDidAttachLocalInspector];
    TestWebKitAPI::Util::run(&browserDomainEnabledForInspectorCalled);

    [[webView _inspector] close];
    TestWebKitAPI::Util::run(&browserDomainDisabledForInspectorCalled);
    TestWebKitAPI::Util::run(&willCloseLocalInspectorCalled);
}

TEST(WKInspectorDelegate, InspectorCloseCalledReentrantly)
{
    resetInspectorGlobalState();

    RetainPtr webViewConfiguration = adoptNS([WKWebViewConfiguration new]);
    webViewConfiguration.get().preferences._developerExtrasEnabled = YES;
    RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:CGRectMake(0, 0, 800, 600) configuration:webViewConfiguration.get()]);
    RetainPtr uiDelegate = adoptNS([UIDelegateForTesting new]);

    [webView setUIDelegate:uiDelegate.get()];
    [webView loadHTMLString:@"<head><title>Test page to be inspected</title></head><body><p>Filler content</p></body>" baseURL:[NSURL URLWithString:@"http://example.com/"]];

    EXPECT_FALSE(webView.get()._isBeingInspected);

    [[webView _inspector] show];
    [uiDelegate waitForDidAttachLocalInspector];

    {
        SetForScope closeReentrantlyFromDelegate(shouldCallInspectorCloseReentrantly, true);
        [[webView _inspector] close];
        TestWebKitAPI::Util::run(&willCloseLocalInspectorCalled);
    }
}

TEST(WKInspectorDelegate, ShowURLExternally)
{
    resetInspectorGlobalState();

    RetainPtr webViewConfiguration = adoptNS([WKWebViewConfiguration new]);
    webViewConfiguration.get().preferences._developerExtrasEnabled = YES;
    RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:CGRectMake(0, 0, 800, 600) configuration:webViewConfiguration.get()]);
    RetainPtr uiDelegate = adoptNS([UIDelegateForTesting new]);

    [webView setUIDelegate:uiDelegate.get()];
    [webView loadHTMLString:@"<head><title>Test page to be inspected</title></head><body><p>Filler content</p></body>" baseURL:[NSURL URLWithString:@"http://example.com/"]];

    [[webView _inspector] show];
    [uiDelegate waitForDidAttachLocalInspector];
    TestWebKitAPI::Util::run(&inspectorFrontendLoadedCalled);

    urlToOpen = [NSURL URLWithString:@"https://www.webkit.org/"];

    // Check the case where the load is intercepted by the navigation delegate.
    [[webView _inspector] _openURLExternallyForTesting:urlToOpen.get() useFrontendAPI:NO];
    TestWebKitAPI::Util::run(&openURLExternallyCalled);

    // Check the case where the frontend calls InspectorFrontendHost.openURLExternally().
    [[webView _inspector] _openURLExternallyForTesting:urlToOpen.get() useFrontendAPI:YES];
    TestWebKitAPI::Util::run(&openURLExternallyCalled);
}

TEST(WKInspectorDelegate, InspectorConfiguration)
{
    resetInspectorGlobalState();

    RetainPtr webViewConfiguration = adoptNS([WKWebViewConfiguration new]);
    webViewConfiguration.get().preferences._developerExtrasEnabled = YES;
    RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:CGRectMake(0, 0, 800, 600) configuration:webViewConfiguration.get()]);
    RetainPtr uiDelegate = adoptNS([UIDelegateForTesting new]);

    [webView setUIDelegate:uiDelegate.get()];
    [webView loadHTMLString:@"<head><title>Test page to be inspected</title></head><body><p>Filler content</p></body>" baseURL:[NSURL URLWithString:@"http://example.com/"]];

    EXPECT_FALSE(webView.get()._isBeingInspected);

    [[webView _inspector] show];
    TestWebKitAPI::Util::run(&configurationForLocalInspectorCalled);
    [uiDelegate waitForDidAttachLocalInspector];
    TestWebKitAPI::Util::run(&inspectorFrontendLoadedCalled);

    urlToOpen = [NSURL URLWithString:@"testing:main1"];
    sharedSimpleURLSchemeHandler.get().expectedURL = urlToOpen.get();
    [[webView _inspector] _fetchURLForTesting:urlToOpen.get()];
    TestWebKitAPI::Util::run(&startURLSchemeTaskCalled);

    [[webView _inspector] close];
    TestWebKitAPI::Util::run(&willCloseLocalInspectorCalled);
}

static RetainPtr<WKWebView> showInspectorForPage(BOOL siteIsolationEnabled, id<_WKInspectorDelegate> inspectorDelegate)
{
    RetainPtr webViewConfiguration = adoptNS([WKWebViewConfiguration new]);
    webViewConfiguration.get().preferences._developerExtrasEnabled = YES;
    TestWebKitAPI::setFeatureEnabled(webViewConfiguration.get(), @"SiteIsolationEnabled", siteIsolationEnabled);
    RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:CGRectMake(0, 0, 800, 600) configuration:webViewConfiguration.get()]);
    [webView loadHTMLString:@"<head><title>Test page to be inspected</title></head><body><p>Filler content</p></body>" baseURL:[NSURL URLWithString:@"http://example.com/"]];

    [webView _inspector].delegate = inspectorDelegate;
    [[webView _inspector] show];
    TestWebKitAPI::Util::run(&inspectorFrontendLoadedCalled);
    return webView;
}

static NSString * const siteIsolationBannerSelector = @"#main > .banner-view";
static NSString * const siteIsolationBannerActionButtonSelector = @"#main > .banner-view > button";
static NSString * const siteIsolationBannerDismissButtonSelector = @"#main > .banner-view > .dismiss";

static id evaluateInFrontend(WKWebView *webView, NSString *script)
{
    return [[webView _inspector].inspectorWebView objectByEvaluatingJavaScript:script];
}

static bool frontendDetectedSiteIsolation(WKWebView *webView)
{
    return [evaluateInFrontend(webView, @"WI.isSiteIsolationEnabled()") boolValue];
}

static bool frontendHasElement(WKWebView *webView, NSString *selector)
{
    return [evaluateInFrontend(webView, [NSString stringWithFormat:@"!!document.querySelector('%@')", selector]) boolValue];
}

static void clickFrontendElement(WKWebView *webView, NSString *selector)
{
    evaluateInFrontend(webView, [NSString stringWithFormat:@"document.querySelector('%@').click(); true", selector]);
}

TEST(WKInspectorDelegate, SiteIsolationBannerRequestsDisablingSiteIsolation)
{
    resetInspectorGlobalState();

    RetainPtr inspectorDelegate = adoptNS([SiteIsolationDisablingInspectorDelegate new]);
    RetainPtr webView = showInspectorForPage(YES, inspectorDelegate.get());

    EXPECT_TRUE(TestWebKitAPI::Util::waitFor([&] {
        return frontendHasElement(webView.get(), siteIsolationBannerActionButtonSelector);
    }));
    EXPECT_TRUE(frontendDetectedSiteIsolation(webView.get()));

    // Click the same button twice, as a double click would.
    evaluateInFrontend(webView.get(), [NSString stringWithFormat:@"let button = document.querySelector('%@'); button.click(); button.click(); true", siteIsolationBannerActionButtonSelector]);
    EXPECT_TRUE(TestWebKitAPI::Util::runFor(&disablingSiteIsolationRequested, 10_s));

    // The script's reply comes after any request that the clicks sent, so a second request would have arrived by now.
    EXPECT_FALSE(frontendHasElement(webView.get(), siteIsolationBannerActionButtonSelector));
    EXPECT_TRUE(frontendHasElement(webView.get(), siteIsolationBannerSelector));
    EXPECT_EQ(disablingSiteIsolationRequestCount, 1u);
}

TEST(WKInspectorDelegate, SiteIsolationBannerWithoutDelegateSupport)
{
    resetInspectorGlobalState();

    RetainPtr inspectorDelegate = adoptNS([InspectorDelegate new]);
    RetainPtr webView = showInspectorForPage(YES, inspectorDelegate.get());

    EXPECT_TRUE(TestWebKitAPI::Util::waitFor([&] {
        return frontendHasElement(webView.get(), siteIsolationBannerSelector);
    }));
    EXPECT_TRUE(frontendDetectedSiteIsolation(webView.get()));
    EXPECT_FALSE(frontendHasElement(webView.get(), siteIsolationBannerActionButtonSelector));

    clickFrontendElement(webView.get(), siteIsolationBannerDismissButtonSelector);
    EXPECT_FALSE(frontendHasElement(webView.get(), siteIsolationBannerSelector));
}

TEST(WKInspectorDelegate, SiteIsolationBannerFollowsDelegateChanges)
{
    resetInspectorGlobalState();

    RetainPtr inspectorDelegate = adoptNS([InspectorDelegate new]);
    RetainPtr siteIsolationDisablingInspectorDelegate = adoptNS([SiteIsolationDisablingInspectorDelegate new]);
    RetainPtr webView = showInspectorForPage(YES, inspectorDelegate.get());

    EXPECT_TRUE(TestWebKitAPI::Util::waitFor([&] {
        return frontendHasElement(webView.get(), siteIsolationBannerSelector);
    }));
    EXPECT_FALSE(frontendHasElement(webView.get(), siteIsolationBannerActionButtonSelector));

    [webView _inspector].delegate = siteIsolationDisablingInspectorDelegate.get();
    EXPECT_TRUE(TestWebKitAPI::Util::waitFor([&] {
        return frontendHasElement(webView.get(), siteIsolationBannerActionButtonSelector);
    }));

    [webView _inspector].delegate = inspectorDelegate.get();
    EXPECT_TRUE(TestWebKitAPI::Util::waitFor([&] {
        return !frontendHasElement(webView.get(), siteIsolationBannerActionButtonSelector);
    }));
    EXPECT_TRUE(frontendHasElement(webView.get(), siteIsolationBannerSelector));
}

TEST(WKInspectorDelegate, SiteIsolationBannerDismissalLastsForSession)
{
    resetInspectorGlobalState();

    RetainPtr inspectorDelegate = adoptNS([InspectorDelegate new]);
    RetainPtr siteIsolationDisablingInspectorDelegate = adoptNS([SiteIsolationDisablingInspectorDelegate new]);
    RetainPtr webView = showInspectorForPage(YES, inspectorDelegate.get());

    EXPECT_TRUE(TestWebKitAPI::Util::waitFor([&] {
        return frontendHasElement(webView.get(), siteIsolationBannerSelector);
    }));
    clickFrontendElement(webView.get(), siteIsolationBannerDismissButtonSelector);
    EXPECT_FALSE(frontendHasElement(webView.get(), siteIsolationBannerSelector));

    // A change in what the banner would show doesn't bring it back.
    [webView _inspector].delegate = siteIsolationDisablingInspectorDelegate.get();
    EXPECT_TRUE(TestWebKitAPI::Util::waitFor([&] {
        return [evaluateInFrontend(webView.get(), @"!!WI._siteIsolationDisablingAvailable") boolValue];
    }));
    EXPECT_FALSE(frontendHasElement(webView.get(), siteIsolationBannerSelector));

    // A new inspector session shows it again.
    inspectorFrontendLoadedCalled = false;
    [[webView _inspector] close];
    [[webView _inspector] show];
    EXPECT_TRUE(TestWebKitAPI::Util::runFor(&inspectorFrontendLoadedCalled, 10_s));
    EXPECT_TRUE(TestWebKitAPI::Util::waitFor([&] {
        return frontendHasElement(webView.get(), siteIsolationBannerSelector);
    }));
}

TEST(WKInspectorDelegate, NoSiteIsolationBannerWithoutSiteIsolation)
{
    resetInspectorGlobalState();

    RetainPtr inspectorDelegate = adoptNS([SiteIsolationDisablingInspectorDelegate new]);
    RetainPtr webView = showInspectorForPage(NO, inspectorDelegate.get());

    // Without Site Isolation there are no frame targets, so the banner can't appear once targets are available.
    EXPECT_TRUE(TestWebKitAPI::Util::waitFor([&] {
        return [evaluateInFrontend(webView.get(), @"WI.targetsAvailable()") boolValue];
    }));
    EXPECT_FALSE(frontendDetectedSiteIsolation(webView.get()));
    EXPECT_FALSE(frontendHasElement(webView.get(), siteIsolationBannerSelector));
}

@interface ReopeningInspectorUIDelegate : NSObject <WKUIDelegate>
@property (nonatomic, copy) void (^didAttachLocalInspectorHandler)(void);
@end

@implementation ReopeningInspectorUIDelegate

- (void)_webView:(WKWebView *)webView didAttachLocalInspector:(_WKInspector *)inspector
{
    if (_didAttachLocalInspectorHandler)
        _didAttachLocalInspectorHandler();
}

@end

TEST(WKInspectorDelegate, ReopenedInspectorIgnoresPreviousFrontend)
{
    resetInspectorGlobalState();

    RetainPtr webViewConfiguration = adoptNS([WKWebViewConfiguration new]);
    webViewConfiguration.get().preferences._developerExtrasEnabled = YES;
    RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:CGRectMake(0, 0, 800, 600) configuration:webViewConfiguration.get()]);
    RetainPtr uiDelegate = adoptNS([ReopeningInspectorUIDelegate new]);
    [webView setUIDelegate:uiDelegate.get()];
    [webView synchronouslyLoadHTMLString:@"<body>Inspected page</body>" baseURL:[NSURL URLWithString:@"http://example.com/"]];

    RetainPtr inspectorDelegate = adoptNS([InspectorDelegate new]);
    [webView _inspector].delegate = inspectorDelegate.get();
    [[webView _inspector] show];
    TestWebKitAPI::Util::run(&inspectorFrontendLoadedCalled);

    // Closing the inspector keeps its page, and opening it again loads a new frontend into that page.
    RetainPtr previousFrontendWebView = [[webView _inspector] inspectorWebView];
    [[webView _inspector] close];

    // didAttachLocalInspector is called after the backend is connected to the new session but before the new frontend
    // is loaded, so this script runs in the previous frontend.
    __block bool didEvaluateInPreviousFrontend = false;
    [uiDelegate setDidAttachLocalInspectorHandler:^{
        [previousFrontendWebView evaluateJavaScript:@"WI.mainTarget.RuntimeAgent.evaluate.invoke({expression: 'window.evaluatedByPreviousFrontend = true'}); true" completionHandler:^(id result, NSError *error) {
            EXPECT_NULL(error);
            EXPECT_TRUE([result boolValue]);
            didEvaluateInPreviousFrontend = true;
        }];
    }];

    inspectorFrontendLoadedCalled = false;
    [[webView _inspector] show];
    TestWebKitAPI::Util::run(&didEvaluateInPreviousFrontend);
    TestWebKitAPI::Util::run(&inspectorFrontendLoadedCalled);

    // A command from the previous frontend would have been sent before the new frontend finished loading.
    EXPECT_FALSE([[webView objectByEvaluatingJavaScript:@"!!window.evaluatedByPreviousFrontend"] boolValue]);

    [uiDelegate setDidAttachLocalInspectorHandler:nil];
}

#endif // PLATFORM(MAC)
