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

#if PLATFORM(MAC) && ENABLE(REMOTE_INSPECTOR)
#import "Helpers/Test.h"

#import "Helpers/PlatformUtilities.h"
#import <WebKit/WKPagePrivate.h>
#import <WebKit/WKPreferencesPrivate.h>
#import <WebKit/WKProcessPoolPrivate.h>
#import <WebKit/WKUIDelegatePrivate.h>
#import <WebKit/WKWebViewConfigurationPrivate.h>
#import <WebKit/WKWebViewPrivate.h>
#import <WebKit/WKWebsiteDataStore.h>
#import <WebKit/_WKAutomationSession.h>
#import <WebKit/_WKAutomationSessionConfiguration.h>
#import <WebKit/_WKAutomationSessionPrivateForTesting.h>
#import <WebKit/_WKInspector.h>
#import <WebKit/_WKInspectorConfiguration.h>
#import <WebKit/_WKInspectorDelegate.h>
#import <WebKit/_WKInspectorPrivateForTesting.h>
#import <wtf/RetainPtr.h>

static bool selfTestingInspectorFrontendLoaded = false;

@interface SelfTestingAutomationInspectorDelegate : NSObject <_WKInspectorDelegate>
@end

@implementation SelfTestingAutomationInspectorDelegate

- (void)inspectorFrontendLoaded:(_WKInspector *)inspector
{
    selfTestingInspectorFrontendLoaded = true;
}

@end

// Places the inspector page in the automation session's process pool so the session can enumerate it.
@interface SelfTestingAutomationUIDelegate : NSObject <WKUIDelegatePrivate>
@property (nonatomic, retain) WKProcessPool *inspectorProcessPool;
@property (nonatomic, retain) WKWebsiteDataStore *inspectorWebsiteDataStore;
@property (nonatomic, retain) SelfTestingAutomationInspectorDelegate *inspectorDelegate;
@end

@implementation SelfTestingAutomationUIDelegate

- (void)dealloc
{
    [_inspectorProcessPool release];
    [_inspectorWebsiteDataStore release];
    [_inspectorDelegate release];
    [super dealloc];
}

- (_WKInspectorConfiguration *)_webView:(WKWebView *)webView configurationForLocalInspector:(_WKInspector *)inspector
{
    [inspector setDelegate:self.inspectorDelegate];

    RetainPtr inspectorConfiguration = adoptNS([[_WKInspectorConfiguration alloc] init]);
    [inspectorConfiguration setProcessPool:self.inspectorProcessPool];
    if (self.inspectorWebsiteDataStore)
        [inspectorConfiguration setWebsiteDataStore:self.inspectorWebsiteDataStore];
    return inspectorConfiguration.autorelease();
}

@end

static NSUInteger countPageHandlesAfterConnectingInspector(BOOL selfTestingEnabled)
{
    selfTestingInspectorFrontendLoaded = false;

    RetainPtr sessionConfiguration = adoptNS([_WKAutomationSessionConfiguration new]);
    RetainPtr session = adoptNS([[_WKAutomationSession alloc] initWithConfiguration:sessionConfiguration.get()]);
    [session setSessionIdentifier:@"WebInspectorSelfTestingAutomation"];

    RetainPtr processPool = adoptNS([WKProcessPool new]);
    [processPool _setAutomationSession:session.get()];

    RetainPtr configuration = adoptNS([WKWebViewConfiguration new]);
    [configuration setProcessPool:processPool.get()];
    [configuration _setControlledByAutomation:YES];
    configuration.get().preferences._developerExtrasEnabled = YES;

    RetainPtr uiDelegate = adoptNS([SelfTestingAutomationUIDelegate new]);
    [uiDelegate setInspectorProcessPool:processPool.get()];
    [uiDelegate setInspectorDelegate:adoptNS([SelfTestingAutomationInspectorDelegate new]).get()];

    RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configuration.get()]);
    [webView setUIDelegate:uiDelegate.get()];
    [webView loadHTMLString:@"<p>inspected</p>" baseURL:nil];

    [[webView _inspector] _setSelfTestingEnabledForTesting:selfTestingEnabled];
    [[webView _inspector] connect];
    TestWebKitAPI::Util::run(&selfTestingInspectorFrontendLoaded);

    __block bool gotReply = false;
    __block NSUInteger pageHandleCount = 0;
    [session _setMessageToFrontendHandlerForTesting:^(NSString *message) {
        NSDictionary *reply = [NSJSONSerialization JSONObjectWithData:[message dataUsingEncoding:NSUTF8StringEncoding] options:0 error:nil];
        if (![reply[@"id"] isEqual:@1])
            return;
        for (NSDictionary *context in reply[@"result"][@"contexts"]) {
            if ([context[@"handle"] hasPrefix:@"page-"])
                ++pageHandleCount;
        }
        gotReply = true;
    }];

    [session _dispatchMessageFromRemoteForTesting:@"{\"id\":1,\"method\":\"Automation.getBrowsingContexts\",\"params\":{}}"];
    TestWebKitAPI::Util::run(&gotReply);

    [session _setMessageToFrontendHandlerForTesting:nil];
    [[webView _inspector] close];
    [processPool _setAutomationSession:nil];

    return pageHandleCount;
}

TEST(WebInspectorSelfTestingAutomation, InspectorPageEnumeratesAsBrowsingContext)
{
    EXPECT_EQ(countPageHandlesAfterConnectingInspector(YES), 2u);
}

TEST(WebInspectorSelfTestingAutomation, ClassicInspectorPageDoesNotEnumerate)
{
    EXPECT_EQ(countPageHandlesAfterConnectingInspector(NO), 1u);
}

// A self-testing frontend is the real Web Inspector, so it reports itself as not under test.
TEST(WebInspectorSelfTestingAutomation, SelfTestingFrontendIsNotUnderTest)
{
    selfTestingInspectorFrontendLoaded = false;

    RetainPtr sessionConfiguration = adoptNS([_WKAutomationSessionConfiguration new]);
    RetainPtr session = adoptNS([[_WKAutomationSession alloc] initWithConfiguration:sessionConfiguration.get()]);
    [session setSessionIdentifier:@"WebInspectorSelfTestingAutomation"];

    RetainPtr processPool = adoptNS([WKProcessPool new]);
    [processPool _setAutomationSession:session.get()];

    RetainPtr configuration = adoptNS([WKWebViewConfiguration new]);
    [configuration setProcessPool:processPool.get()];
    [configuration _setControlledByAutomation:YES];
    configuration.get().preferences._developerExtrasEnabled = YES;

    RetainPtr uiDelegate = adoptNS([SelfTestingAutomationUIDelegate new]);
    [uiDelegate setInspectorProcessPool:processPool.get()];
    [uiDelegate setInspectorDelegate:adoptNS([SelfTestingAutomationInspectorDelegate new]).get()];

    RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configuration.get()]);
    [webView setUIDelegate:uiDelegate.get()];
    [webView loadHTMLString:@"<p>inspected</p>" baseURL:nil];

    [[webView _inspector] _setSelfTestingEnabledForTesting:YES];
    [[webView _inspector] connect];
    ASSERT_TRUE(TestWebKitAPI::Util::runFor(&selfTestingInspectorFrontendLoaded, 10_s));

    __block bool evaluatedIsUnderTest = false;
    __block RetainPtr<id> evaluationResult;
    __block RetainPtr<NSError> evaluationError;
    [[[webView _inspector] inspectorWebView] evaluateJavaScript:@"InspectorFrontendHost.isUnderTest()" completionHandler:^(id result, NSError *error) {
        evaluationResult = result;
        evaluationError = error;
        evaluatedIsUnderTest = true;
    }];
    ASSERT_TRUE(TestWebKitAPI::Util::runFor(&evaluatedIsUnderTest, 10_s));
    EXPECT_NULL(evaluationError);
    ASSERT_TRUE([evaluationResult isKindOfClass:[NSNumber class]]);
    EXPECT_FALSE([evaluationResult boolValue]);

    // The self-testing frontend still enumerates as a second page- handle.
    __block bool gotReply = false;
    __block NSUInteger pageHandleCount = 0;
    [session _setMessageToFrontendHandlerForTesting:^(NSString *message) {
        NSDictionary *reply = [NSJSONSerialization JSONObjectWithData:[message dataUsingEncoding:NSUTF8StringEncoding] options:0 error:nil];
        if (![reply[@"id"] isEqual:@1])
            return;
        for (NSDictionary *context in reply[@"result"][@"contexts"]) {
            if ([context[@"handle"] hasPrefix:@"page-"])
                ++pageHandleCount;
        }
        gotReply = true;
    }];
    [session _dispatchMessageFromRemoteForTesting:@"{\"id\":1,\"method\":\"Automation.getBrowsingContexts\",\"params\":{}}"];
    TestWebKitAPI::Util::run(&gotReply);
    EXPECT_EQ(pageHandleCount, 2u);

    [session _setMessageToFrontendHandlerForTesting:nil];
    [[webView _inspector] close];
    [processPool _setAutomationSession:nil];
}

// A self-testing frontend on a page marked under test by the test harness is still the real Web Inspector.
TEST(WebInspectorSelfTestingAutomation, SelfTestingWinsOverUnderTest)
{
    selfTestingInspectorFrontendLoaded = false;

    RetainPtr sessionConfiguration = adoptNS([_WKAutomationSessionConfiguration new]);
    RetainPtr session = adoptNS([[_WKAutomationSession alloc] initWithConfiguration:sessionConfiguration.get()]);
    [session setSessionIdentifier:@"WebInspectorSelfTestingAutomation"];

    RetainPtr processPool = adoptNS([WKProcessPool new]);
    [processPool _setAutomationSession:session.get()];

    RetainPtr configuration = adoptNS([WKWebViewConfiguration new]);
    [configuration setProcessPool:processPool.get()];
    [configuration _setControlledByAutomation:YES];
    configuration.get().preferences._developerExtrasEnabled = YES;

    RetainPtr uiDelegate = adoptNS([SelfTestingAutomationUIDelegate new]);
    [uiDelegate setInspectorProcessPool:processPool.get()];
    [uiDelegate setInspectorDelegate:adoptNS([SelfTestingAutomationInspectorDelegate new]).get()];

    RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configuration.get()]);
    [webView setUIDelegate:uiDelegate.get()];
    [webView loadHTMLString:@"<p>inspected</p>" baseURL:nil];

    [[webView _inspector] _setSelfTestingEnabledForTesting:YES];
    WKPageShowWebInspectorForTesting([webView _pageRefForTransitionToWKWebView]);
    ASSERT_TRUE(TestWebKitAPI::Util::runFor(&selfTestingInspectorFrontendLoaded, 10_s));

    __block bool evaluatedIsUnderTest = false;
    __block RetainPtr<id> evaluationResult;
    __block RetainPtr<NSError> evaluationError;
    [[[webView _inspector] inspectorWebView] evaluateJavaScript:@"InspectorFrontendHost.isUnderTest()" completionHandler:^(id result, NSError *error) {
        evaluationResult = result;
        evaluationError = error;
        evaluatedIsUnderTest = true;
    }];
    ASSERT_TRUE(TestWebKitAPI::Util::runFor(&evaluatedIsUnderTest, 10_s));
    EXPECT_NULL(evaluationError);
    ASSERT_TRUE([evaluationResult isKindOfClass:[NSNumber class]]);
    EXPECT_FALSE([evaluationResult boolValue]);

    __block bool gotReply = false;
    __block NSUInteger pageHandleCount = 0;
    [session _setMessageToFrontendHandlerForTesting:^(NSString *message) {
        NSDictionary *reply = [NSJSONSerialization JSONObjectWithData:[message dataUsingEncoding:NSUTF8StringEncoding] options:0 error:nil];
        if (![reply[@"id"] isEqual:@1])
            return;
        for (NSDictionary *context in reply[@"result"][@"contexts"]) {
            if ([context[@"handle"] hasPrefix:@"page-"])
                ++pageHandleCount;
        }
        gotReply = true;
    }];
    [session _dispatchMessageFromRemoteForTesting:@"{\"id\":1,\"method\":\"Automation.getBrowsingContexts\",\"params\":{}}"];
    ASSERT_TRUE(TestWebKitAPI::Util::runFor(&gotReply, 10_s));
    EXPECT_EQ(pageHandleCount, 2u);

    [session _setMessageToFrontendHandlerForTesting:nil];
    [[webView _inspector] close];
    [processPool _setAutomationSession:nil];
}

// The website data store set on the inspector configuration is copied with it and used by the inspector page.
TEST(WebInspectorSelfTestingAutomation, InspectorUsesNonPersistentDataStoreFromConfiguration)
{
    selfTestingInspectorFrontendLoaded = false;

    RetainPtr dataStore = [WKWebsiteDataStore nonPersistentDataStore];
    RetainPtr inspectorConfiguration = adoptNS([[_WKInspectorConfiguration alloc] init]);
    [inspectorConfiguration setWebsiteDataStore:dataStore.get()];
    RetainPtr inspectorConfigurationCopy = adoptNS([inspectorConfiguration copy]);
    EXPECT_EQ([inspectorConfigurationCopy websiteDataStore], dataStore.get());

    RetainPtr sessionConfiguration = adoptNS([_WKAutomationSessionConfiguration new]);
    RetainPtr session = adoptNS([[_WKAutomationSession alloc] initWithConfiguration:sessionConfiguration.get()]);
    [session setSessionIdentifier:@"WebInspectorSelfTestingAutomation"];

    RetainPtr processPool = adoptNS([WKProcessPool new]);
    [processPool _setAutomationSession:session.get()];

    RetainPtr configuration = adoptNS([WKWebViewConfiguration new]);
    [configuration setProcessPool:processPool.get()];
    [configuration _setControlledByAutomation:YES];
    configuration.get().preferences._developerExtrasEnabled = YES;

    RetainPtr uiDelegate = adoptNS([SelfTestingAutomationUIDelegate new]);
    [uiDelegate setInspectorProcessPool:processPool.get()];
    [uiDelegate setInspectorWebsiteDataStore:dataStore.get()];
    [uiDelegate setInspectorDelegate:adoptNS([SelfTestingAutomationInspectorDelegate new]).get()];

    RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configuration.get()]);
    [webView setUIDelegate:uiDelegate.get()];
    [webView loadHTMLString:@"<p>inspected</p>" baseURL:nil];

    [[webView _inspector] _setSelfTestingEnabledForTesting:YES];
    [[webView _inspector] connect];
    ASSERT_TRUE(TestWebKitAPI::Util::runFor(&selfTestingInspectorFrontendLoaded, 10_s));

    EXPECT_EQ([[webView _inspector] inspectorWebView].configuration.websiteDataStore, dataStore.get());
    EXPECT_FALSE([[webView _inspector] inspectorWebView].configuration.websiteDataStore.isPersistent);

    [[webView _inspector] close];
    [processPool _setAutomationSession:nil];
}

#endif // PLATFORM(MAC) && ENABLE(REMOTE_INSPECTOR)
