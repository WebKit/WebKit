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

#import "Helpers/PlatformUtilities.h"
#import "Helpers/Test.h"
#import <WebKit/WKPreferencesPrivate.h>
#import <WebKit/WKProcessPoolPrivate.h>
#import <WebKit/WKUIDelegatePrivate.h>
#import <WebKit/WKWebViewConfigurationPrivate.h>
#import <WebKit/WKWebViewPrivate.h>
#import <WebKit/_WKAutomationSession.h>
#import <WebKit/_WKAutomationSessionConfiguration.h>
#import <WebKit/_WKAutomationSessionDelegate.h>
#import <WebKit/_WKAutomationSessionPrivateForTesting.h>
#import <WebKit/_WKInspector.h>
#import <WebKit/_WKInspectorConfiguration.h>
#import <WebKit/_WKInspectorDelegate.h>
#import <WebKit/_WKInspectorPrivateForTesting.h>
#import <wtf/RetainPtr.h>

static bool openViaAutomationInspectorFrontendLoaded = false;

@interface OpenViaAutomationInspectorDelegate : NSObject <_WKInspectorDelegate>
@end

@implementation OpenViaAutomationInspectorDelegate

- (void)inspectorFrontendLoaded:(_WKInspector *)inspector
{
    openViaAutomationInspectorFrontendLoaded = true;
}

@end

// Places the inspector page in the automation session's process pool so the session can enumerate it.
@interface OpenViaAutomationUIDelegate : NSObject <WKUIDelegatePrivate>
@property (nonatomic, retain) WKProcessPool *inspectorProcessPool;
@property (nonatomic, retain) OpenViaAutomationInspectorDelegate *inspectorDelegate;
@end

@implementation OpenViaAutomationUIDelegate

- (void)dealloc
{
    [_inspectorProcessPool release];
    [_inspectorDelegate release];
    [super dealloc];
}

- (_WKInspectorConfiguration *)_webView:(WKWebView *)webView configurationForLocalInspector:(_WKInspector *)inspector
{
    [inspector setDelegate:self.inspectorDelegate];

    RetainPtr inspectorConfiguration = adoptNS([[_WKInspectorConfiguration alloc] init]);
    [inspectorConfiguration setProcessPool:self.inspectorProcessPool];
    return inspectorConfiguration.autorelease();
}

@end

// Opts the session in to inspector testing, which a self-testing request needs.
@interface OpenViaAutomationSessionDelegate : NSObject <_WKAutomationSessionDelegate>
@end

@implementation OpenViaAutomationSessionDelegate

- (BOOL)_automationSessionShouldEnableInspectorTesting:(_WKAutomationSession *)automationSession
{
    return YES;
}

@end

// Closes the web view when automation asks to close it, as a browser closes the window.
@interface OpenViaAutomationClosingUIDelegate : OpenViaAutomationUIDelegate
@end

@implementation OpenViaAutomationClosingUIDelegate

- (void)webViewDidClose:(WKWebView *)webView
{
    [webView _close];
}

@end

static NSUInteger countPageHandles(_WKAutomationSession *session, int messageID)
{
    __block bool gotReply = false;
    __block NSUInteger pageHandleCount = 0;
    [session _setMessageToFrontendHandlerForTesting:^(NSString *message) {
        NSDictionary *reply = [NSJSONSerialization JSONObjectWithData:[message dataUsingEncoding:NSUTF8StringEncoding] options:0 error:nil];
        if (![reply[@"id"] isEqual:@(messageID)])
            return;
        for (NSDictionary *context in reply[@"result"][@"contexts"]) {
            if ([context[@"handle"] hasPrefix:@"page-"])
                ++pageHandleCount;
        }
        gotReply = true;
    }];

    RetainPtr getContexts = adoptNS([[NSString alloc] initWithFormat:@"{\"id\":%d,\"method\":\"Automation.getBrowsingContexts\",\"params\":{}}", messageID]);
    [session _dispatchMessageFromRemoteForTesting:getContexts.get()];
    TestWebKitAPI::Util::run(&gotReply);
    [session _setMessageToFrontendHandlerForTesting:nil];

    return pageHandleCount;
}

static RetainPtr<NSString> firstPageHandle(_WKAutomationSession *session, int messageID)
{
    __block bool gotReply = false;
    __block RetainPtr<NSString> handle;
    [session _setMessageToFrontendHandlerForTesting:^(NSString *message) {
        NSDictionary *reply = [NSJSONSerialization JSONObjectWithData:[message dataUsingEncoding:NSUTF8StringEncoding] options:0 error:nil];
        if (![reply[@"id"] isEqual:@(messageID)])
            return;
        for (NSDictionary *context in reply[@"result"][@"contexts"]) {
            if ([context[@"handle"] hasPrefix:@"page-"]) {
                handle = context[@"handle"];
                break;
            }
        }
        gotReply = true;
    }];

    RetainPtr getContexts = adoptNS([[NSString alloc] initWithFormat:@"{\"id\":%d,\"method\":\"Automation.getBrowsingContexts\",\"params\":{}}", messageID]);
    [session _dispatchMessageFromRemoteForTesting:getContexts.get()];
    TestWebKitAPI::Util::run(&gotReply);
    [session _setMessageToFrontendHandlerForTesting:nil];

    return handle;
}

static RetainPtr<NSArray<NSString *>> allPageHandles(_WKAutomationSession *session, int messageID)
{
    __block bool gotReply = false;
    __block RetainPtr<NSMutableArray<NSString *>> handles = adoptNS([NSMutableArray new]);
    [session _setMessageToFrontendHandlerForTesting:^(NSString *message) {
        NSDictionary *reply = [NSJSONSerialization JSONObjectWithData:[message dataUsingEncoding:NSUTF8StringEncoding] options:0 error:nil];
        if (![reply[@"id"] isEqual:@(messageID)])
            return;
        for (NSDictionary *context in reply[@"result"][@"contexts"]) {
            if ([context[@"handle"] hasPrefix:@"page-"])
                [handles addObject:context[@"handle"]];
        }
        gotReply = true;
    }];

    RetainPtr getContexts = adoptNS([[NSString alloc] initWithFormat:@"{\"id\":%d,\"method\":\"Automation.getBrowsingContexts\",\"params\":{}}", messageID]);
    [session _dispatchMessageFromRemoteForTesting:getContexts.get()];
    bool replied = TestWebKitAPI::Util::runFor(&gotReply, 10_s);
    [session _setMessageToFrontendHandlerForTesting:nil];

    if (!replied)
        return nil;
    return handles;
}

// Drives the WebDriver/Automation client leg: opens the Web Inspector on a
// target browsing context via Automation.inspectBrowsingContext, forwarding enableSelfTesting, and
// asserts that the inspector page then enumerates as a second page- handle.
TEST(WebInspectorOpenViaAutomation, InspectorOpensAndEnumerates)
{
    openViaAutomationInspectorFrontendLoaded = false;

    RetainPtr sessionConfiguration = adoptNS([_WKAutomationSessionConfiguration new]);
    RetainPtr session = adoptNS([[_WKAutomationSession alloc] initWithConfiguration:sessionConfiguration.get()]);
    [session setSessionIdentifier:@"WebInspectorOpenViaAutomation"];
    RetainPtr sessionDelegate = adoptNS([OpenViaAutomationSessionDelegate new]);
    [session setDelegate:sessionDelegate.get()];

    RetainPtr processPool = adoptNS([WKProcessPool new]);
    [processPool _setAutomationSession:session.get()];

    RetainPtr configuration = adoptNS([WKWebViewConfiguration new]);
    [configuration setProcessPool:processPool.get()];
    [configuration _setControlledByAutomation:YES];
    configuration.get().preferences._developerExtrasEnabled = YES;

    RetainPtr uiDelegate = adoptNS([OpenViaAutomationUIDelegate new]);
    [uiDelegate setInspectorProcessPool:processPool.get()];
    [uiDelegate setInspectorDelegate:adoptNS([OpenViaAutomationInspectorDelegate new]).get()];

    RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configuration.get()]);
    [webView setUIDelegate:uiDelegate.get()];
    [webView loadHTMLString:@"<p>inspected</p>" baseURL:nil];

    // Enable self-testing before the inspector frontend loads so the automation flip fires and
    // the inspector page enumerates as an automatable browsing context.
    [[webView _inspector] _setSelfTestingEnabledForTesting:YES];

    // Before opening the inspector, only the target page enumerates.
    RetainPtr<NSString> targetHandle = firstPageHandle(session.get(), 1);
    EXPECT_TRUE(!!targetHandle);
    EXPECT_EQ(countPageHandles(session.get(), 2), 1u);

    // Open the inspector on the target via Automation.inspectBrowsingContext, forwarding enableSelfTesting.
    __block bool gotInspectReply = false;
    [session _setMessageToFrontendHandlerForTesting:^(NSString *message) {
        NSDictionary *reply = [NSJSONSerialization JSONObjectWithData:[message dataUsingEncoding:NSUTF8StringEncoding] options:0 error:nil];
        if ([reply[@"id"] isEqual:@3])
            gotInspectReply = true;
    }];
    RetainPtr inspectMessage = adoptNS([[NSString alloc] initWithFormat:@"{\"id\":3,\"method\":\"Automation.inspectBrowsingContext\",\"params\":{\"handle\":\"%@\",\"enableSelfTesting\":true}}", targetHandle.get()]);
    [session _dispatchMessageFromRemoteForTesting:inspectMessage.get()];
    TestWebKitAPI::Util::run(&gotInspectReply);
    TestWebKitAPI::Util::run(&openViaAutomationInspectorFrontendLoaded);
    [session _setMessageToFrontendHandlerForTesting:nil];

    // The inspector page now enumerates as a second page- handle.
    EXPECT_EQ(countPageHandles(session.get(), 4), 2u);

    [[webView _inspector] close];
    [processPool _setAutomationSession:nil];
}

// A self-testing request fails when the client leaves the frontend out of the session's process pool, since the
// session could neither list nor drive it.
TEST(WebInspectorOpenViaAutomation, SelfTestingInspectOutsideSessionProcessPoolFails)
{
    openViaAutomationInspectorFrontendLoaded = false;

    RetainPtr sessionConfiguration = adoptNS([_WKAutomationSessionConfiguration new]);
    RetainPtr session = adoptNS([[_WKAutomationSession alloc] initWithConfiguration:sessionConfiguration.get()]);
    [session setSessionIdentifier:@"WebInspectorOpenViaAutomation"];
    RetainPtr sessionDelegate = adoptNS([OpenViaAutomationSessionDelegate new]);
    [session setDelegate:sessionDelegate.get()];

    RetainPtr processPool = adoptNS([WKProcessPool new]);
    [processPool _setAutomationSession:session.get()];

    RetainPtr configuration = adoptNS([WKWebViewConfiguration new]);
    [configuration setProcessPool:processPool.get()];
    [configuration _setControlledByAutomation:YES];
    configuration.get().preferences._developerExtrasEnabled = YES;

    // No inspector process pool, so the frontend goes to the default inspector process pool.
    RetainPtr uiDelegate = adoptNS([OpenViaAutomationUIDelegate new]);
    [uiDelegate setInspectorDelegate:adoptNS([OpenViaAutomationInspectorDelegate new]).get()];

    RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configuration.get()]);
    [webView setUIDelegate:uiDelegate.get()];
    [webView loadHTMLString:@"<p>inspected</p>" baseURL:nil];

    RetainPtr<NSString> targetHandle = firstPageHandle(session.get(), 1);
    ASSERT_TRUE(!!targetHandle);

    __block bool gotInspectReply = false;
    __block RetainPtr<NSString> inspectReplyText;
    __block RetainPtr<NSDictionary> inspectReplyStorage;
    [session _setMessageToFrontendHandlerForTesting:^(NSString *message) {
        NSDictionary *reply = [NSJSONSerialization JSONObjectWithData:[message dataUsingEncoding:NSUTF8StringEncoding] options:0 error:nil];
        if ([reply[@"id"] isEqual:@3]) {
            inspectReplyText = message;
            inspectReplyStorage = reply;
            gotInspectReply = true;
        }
    }];
    RetainPtr inspectMessage = adoptNS([[NSString alloc] initWithFormat:@"{\"id\":3,\"method\":\"Automation.inspectBrowsingContext\",\"params\":{\"handle\":\"%@\",\"enableSelfTesting\":true}}", targetHandle.get()]);
    [session _dispatchMessageFromRemoteForTesting:inspectMessage.get()];
    ASSERT_TRUE(TestWebKitAPI::Util::runFor(&gotInspectReply, 10_s));
    ASSERT_TRUE(TestWebKitAPI::Util::runFor(&openViaAutomationInspectorFrontendLoaded, 10_s));
    [session _setMessageToFrontendHandlerForTesting:nil];

    NSDictionary *inspectReply = inspectReplyStorage.get();
    EXPECT_NOT_NULL(inspectReply[@"error"]);
    EXPECT_TRUE([inspectReplyText.get() containsString:@"NotImplemented"]);
    EXPECT_TRUE([inspectReplyText.get() containsString:@"not in the session's process pool"]);

    // The frontend loaded outside the session's process pool, so the session does not list it.
    EXPECT_EQ([allPageHandles(session.get(), 4) count], 1u);

    // The failed request closed the frontend, so a later request does not find it open.
    EXPECT_FALSE([[webView _inspector] isConnected]);

    [[webView _inspector] close];
    [processPool _setAutomationSession:nil];
}

// A classic request is still answered when the client leaves the frontend out of the session's process pool, since
// only a self-testing frontend has to be in it.
TEST(WebInspectorOpenViaAutomation, ClassicInspectOutsideSessionProcessPoolSucceeds)
{
    openViaAutomationInspectorFrontendLoaded = false;

    RetainPtr sessionConfiguration = adoptNS([_WKAutomationSessionConfiguration new]);
    RetainPtr session = adoptNS([[_WKAutomationSession alloc] initWithConfiguration:sessionConfiguration.get()]);
    [session setSessionIdentifier:@"WebInspectorOpenViaAutomation"];
    RetainPtr sessionDelegate = adoptNS([OpenViaAutomationSessionDelegate new]);
    [session setDelegate:sessionDelegate.get()];

    RetainPtr processPool = adoptNS([WKProcessPool new]);
    [processPool _setAutomationSession:session.get()];

    RetainPtr configuration = adoptNS([WKWebViewConfiguration new]);
    [configuration setProcessPool:processPool.get()];
    [configuration _setControlledByAutomation:YES];
    configuration.get().preferences._developerExtrasEnabled = YES;

    // No inspector process pool, so the frontend goes to the default inspector process pool.
    RetainPtr uiDelegate = adoptNS([OpenViaAutomationUIDelegate new]);
    [uiDelegate setInspectorDelegate:adoptNS([OpenViaAutomationInspectorDelegate new]).get()];

    RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configuration.get()]);
    [webView setUIDelegate:uiDelegate.get()];
    [webView loadHTMLString:@"<p>inspected</p>" baseURL:nil];

    RetainPtr<NSString> targetHandle = firstPageHandle(session.get(), 1);
    ASSERT_TRUE(!!targetHandle);

    __block bool gotInspectReply = false;
    __block RetainPtr<NSDictionary> inspectReplyStorage;
    [session _setMessageToFrontendHandlerForTesting:^(NSString *message) {
        NSDictionary *reply = [NSJSONSerialization JSONObjectWithData:[message dataUsingEncoding:NSUTF8StringEncoding] options:0 error:nil];
        if ([reply[@"id"] isEqual:@3]) {
            inspectReplyStorage = reply;
            gotInspectReply = true;
        }
    }];
    RetainPtr inspectMessage = adoptNS([[NSString alloc] initWithFormat:@"{\"id\":3,\"method\":\"Automation.inspectBrowsingContext\",\"params\":{\"handle\":\"%@\"}}", targetHandle.get()]);
    [session _dispatchMessageFromRemoteForTesting:inspectMessage.get()];
    ASSERT_TRUE(TestWebKitAPI::Util::runFor(&gotInspectReply, 10_s));
    ASSERT_TRUE(TestWebKitAPI::Util::runFor(&openViaAutomationInspectorFrontendLoaded, 10_s));
    [session _setMessageToFrontendHandlerForTesting:nil];

    NSDictionary *inspectReply = inspectReplyStorage.get();
    EXPECT_NULL(inspectReply[@"error"]);
    EXPECT_TRUE([[webView _inspector] isConnected]);

    [[webView _inspector] close];
    [processPool _setAutomationSession:nil];
}

// A repeated self-testing request outside the session's process pool fails too: the failed request closed its
// frontend, so the repeated one loads a new frontend, which fails the same way.
TEST(WebInspectorOpenViaAutomation, RepeatedSelfTestingInspectOutsideSessionProcessPoolFails)
{
    openViaAutomationInspectorFrontendLoaded = false;

    RetainPtr sessionConfiguration = adoptNS([_WKAutomationSessionConfiguration new]);
    RetainPtr session = adoptNS([[_WKAutomationSession alloc] initWithConfiguration:sessionConfiguration.get()]);
    [session setSessionIdentifier:@"WebInspectorOpenViaAutomation"];
    RetainPtr sessionDelegate = adoptNS([OpenViaAutomationSessionDelegate new]);
    [session setDelegate:sessionDelegate.get()];

    RetainPtr processPool = adoptNS([WKProcessPool new]);
    [processPool _setAutomationSession:session.get()];

    RetainPtr configuration = adoptNS([WKWebViewConfiguration new]);
    [configuration setProcessPool:processPool.get()];
    [configuration _setControlledByAutomation:YES];
    configuration.get().preferences._developerExtrasEnabled = YES;

    // No inspector process pool, so the frontend goes to the default inspector process pool.
    RetainPtr uiDelegate = adoptNS([OpenViaAutomationUIDelegate new]);
    [uiDelegate setInspectorDelegate:adoptNS([OpenViaAutomationInspectorDelegate new]).get()];

    RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configuration.get()]);
    [webView setUIDelegate:uiDelegate.get()];
    [webView loadHTMLString:@"<p>inspected</p>" baseURL:nil];

    RetainPtr<NSString> targetHandle = firstPageHandle(session.get(), 1);
    ASSERT_TRUE(!!targetHandle);

    __block bool gotInspectReply = false;
    __block bool gotSecondInspectReply = false;
    __block RetainPtr<NSString> secondInspectReplyText;
    __block RetainPtr<NSDictionary> secondInspectReplyStorage;
    [session _setMessageToFrontendHandlerForTesting:^(NSString *message) {
        NSDictionary *reply = [NSJSONSerialization JSONObjectWithData:[message dataUsingEncoding:NSUTF8StringEncoding] options:0 error:nil];
        if ([reply[@"id"] isEqual:@3])
            gotInspectReply = true;
        else if ([reply[@"id"] isEqual:@5]) {
            secondInspectReplyText = message;
            secondInspectReplyStorage = reply;
            gotSecondInspectReply = true;
        }
    }];
    RetainPtr inspectMessage = adoptNS([[NSString alloc] initWithFormat:@"{\"id\":3,\"method\":\"Automation.inspectBrowsingContext\",\"params\":{\"handle\":\"%@\",\"enableSelfTesting\":true}}", targetHandle.get()]);
    [session _dispatchMessageFromRemoteForTesting:inspectMessage.get()];
    ASSERT_TRUE(TestWebKitAPI::Util::runFor(&gotInspectReply, 10_s));
    ASSERT_TRUE(TestWebKitAPI::Util::runFor(&openViaAutomationInspectorFrontendLoaded, 10_s));

    // The failed request closed its frontend, so the same request again loads a new one.
    openViaAutomationInspectorFrontendLoaded = false;
    RetainPtr secondInspectMessage = adoptNS([[NSString alloc] initWithFormat:@"{\"id\":5,\"method\":\"Automation.inspectBrowsingContext\",\"params\":{\"handle\":\"%@\",\"enableSelfTesting\":true}}", targetHandle.get()]);
    [session _dispatchMessageFromRemoteForTesting:secondInspectMessage.get()];
    ASSERT_TRUE(TestWebKitAPI::Util::runFor(&gotSecondInspectReply, 10_s));
    [session _setMessageToFrontendHandlerForTesting:nil];

    NSDictionary *secondInspectReply = secondInspectReplyStorage.get();
    EXPECT_NOT_NULL(secondInspectReply[@"error"]);
    EXPECT_TRUE([secondInspectReplyText.get() containsString:@"NotImplemented"]);
    EXPECT_TRUE([secondInspectReplyText.get() containsString:@"not in the session's process pool"]);
    EXPECT_TRUE(TestWebKitAPI::Util::runFor(&openViaAutomationInspectorFrontendLoaded, 10_s));
    EXPECT_FALSE([[webView _inspector] isConnected]);
    EXPECT_FALSE([[webView _inspector] _isSelfTestingEnabledForTesting]);

    [[webView _inspector] close];
    [processPool _setAutomationSession:nil];
}

// A self-testing request that finds a loaded self-testing frontend outside the session's process pool fails and
// closes it, so a later request that leaves out enableSelfTesting opens a classic frontend instead of failing too.
TEST(WebInspectorOpenViaAutomation, InspectAfterSelfTestingFailureOutsideSessionProcessPoolIsClassic)
{
    openViaAutomationInspectorFrontendLoaded = false;

    RetainPtr sessionConfiguration = adoptNS([_WKAutomationSessionConfiguration new]);
    RetainPtr session = adoptNS([[_WKAutomationSession alloc] initWithConfiguration:sessionConfiguration.get()]);
    [session setSessionIdentifier:@"WebInspectorOpenViaAutomation"];
    RetainPtr sessionDelegate = adoptNS([OpenViaAutomationSessionDelegate new]);
    [session setDelegate:sessionDelegate.get()];

    RetainPtr processPool = adoptNS([WKProcessPool new]);
    [processPool _setAutomationSession:session.get()];

    RetainPtr configuration = adoptNS([WKWebViewConfiguration new]);
    [configuration setProcessPool:processPool.get()];
    [configuration _setControlledByAutomation:YES];
    configuration.get().preferences._developerExtrasEnabled = YES;

    // No inspector process pool, so the frontend goes to the default inspector process pool.
    RetainPtr uiDelegate = adoptNS([OpenViaAutomationUIDelegate new]);
    [uiDelegate setInspectorDelegate:adoptNS([OpenViaAutomationInspectorDelegate new]).get()];

    RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configuration.get()]);
    [webView setUIDelegate:uiDelegate.get()];
    [webView loadHTMLString:@"<p>inspected</p>" baseURL:nil];

    RetainPtr<NSString> targetHandle = firstPageHandle(session.get(), 1);
    ASSERT_TRUE(!!targetHandle);

    // The client opens a self-testing inspector itself, so its frontend loads outside the session's process pool.
    [[webView _inspector] _setSelfTestingEnabledForTesting:YES];
    [[webView _inspector] connect];
    ASSERT_TRUE(TestWebKitAPI::Util::runFor(&openViaAutomationInspectorFrontendLoaded, 10_s));
    ASSERT_TRUE([[webView _inspector] _isSelfTestingEnabledForTesting]);

    __block bool gotInspectReply = false;
    __block bool gotSecondInspectReply = false;
    __block RetainPtr<NSString> inspectReplyText;
    __block RetainPtr<NSDictionary> secondInspectReplyStorage;
    [session _setMessageToFrontendHandlerForTesting:^(NSString *message) {
        NSDictionary *reply = [NSJSONSerialization JSONObjectWithData:[message dataUsingEncoding:NSUTF8StringEncoding] options:0 error:nil];
        if ([reply[@"id"] isEqual:@3]) {
            inspectReplyText = message;
            gotInspectReply = true;
        } else if ([reply[@"id"] isEqual:@5]) {
            secondInspectReplyStorage = reply;
            gotSecondInspectReply = true;
        }
    }];
    RetainPtr inspectMessage = adoptNS([[NSString alloc] initWithFormat:@"{\"id\":3,\"method\":\"Automation.inspectBrowsingContext\",\"params\":{\"handle\":\"%@\",\"enableSelfTesting\":true}}", targetHandle.get()]);
    [session _dispatchMessageFromRemoteForTesting:inspectMessage.get()];
    ASSERT_TRUE(TestWebKitAPI::Util::runFor(&gotInspectReply, 10_s));
    EXPECT_TRUE([inspectReplyText.get() containsString:@"NotImplemented"]);
    EXPECT_TRUE([inspectReplyText.get() containsString:@"not in the session's process pool"]);
    EXPECT_FALSE([[webView _inspector] isConnected]);

    // The next request leaves out enableSelfTesting, so it opens a classic frontend, which may be in any process pool.
    openViaAutomationInspectorFrontendLoaded = false;
    RetainPtr secondInspectMessage = adoptNS([[NSString alloc] initWithFormat:@"{\"id\":5,\"method\":\"Automation.inspectBrowsingContext\",\"params\":{\"handle\":\"%@\"}}", targetHandle.get()]);
    [session _dispatchMessageFromRemoteForTesting:secondInspectMessage.get()];
    ASSERT_TRUE(TestWebKitAPI::Util::runFor(&gotSecondInspectReply, 10_s));
    ASSERT_TRUE(TestWebKitAPI::Util::runFor(&openViaAutomationInspectorFrontendLoaded, 10_s));
    [session _setMessageToFrontendHandlerForTesting:nil];

    EXPECT_NULL([secondInspectReplyStorage objectForKey:@"error"]);
    EXPECT_TRUE([[webView _inspector] isConnected]);
    EXPECT_FALSE([[webView _inspector] _isSelfTestingEnabledForTesting]);

    [[webView _inspector] close];
    [processPool _setAutomationSession:nil];
}

// Asks for self-testing on a page whose inspector is already open in classic mode, and checks that
// the open frontend is replaced by a self-testing one and the command is answered. Then checks that
// a later classic inspector on the same page does not come up in self-testing mode.
TEST(WebInspectorOpenViaAutomation, SelfTestingAppliesToOpenInspectorAndClearsOnClose)
{
    openViaAutomationInspectorFrontendLoaded = false;

    RetainPtr sessionConfiguration = adoptNS([_WKAutomationSessionConfiguration new]);
    RetainPtr session = adoptNS([[_WKAutomationSession alloc] initWithConfiguration:sessionConfiguration.get()]);
    [session setSessionIdentifier:@"WebInspectorOpenViaAutomation"];
    RetainPtr sessionDelegate = adoptNS([OpenViaAutomationSessionDelegate new]);
    [session setDelegate:sessionDelegate.get()];

    RetainPtr processPool = adoptNS([WKProcessPool new]);
    [processPool _setAutomationSession:session.get()];

    RetainPtr configuration = adoptNS([WKWebViewConfiguration new]);
    [configuration setProcessPool:processPool.get()];
    [configuration _setControlledByAutomation:YES];
    configuration.get().preferences._developerExtrasEnabled = YES;

    RetainPtr uiDelegate = adoptNS([OpenViaAutomationUIDelegate new]);
    [uiDelegate setInspectorProcessPool:processPool.get()];
    [uiDelegate setInspectorDelegate:adoptNS([OpenViaAutomationInspectorDelegate new]).get()];

    RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configuration.get()]);
    [webView setUIDelegate:uiDelegate.get()];
    [webView loadHTMLString:@"<p>inspected</p>" baseURL:nil];

    RetainPtr<NSString> targetHandle = firstPageHandle(session.get(), 1);
    EXPECT_TRUE(!!targetHandle);

    // A classic inspector does not enumerate.
    [[webView _inspector] connect];
    ASSERT_TRUE(TestWebKitAPI::Util::runFor(&openViaAutomationInspectorFrontendLoaded, 10_s));
    EXPECT_EQ(countPageHandles(session.get(), 2), 1u);

    // Asking for self-testing on the open classic inspector replaces it with a self-testing frontend.
    openViaAutomationInspectorFrontendLoaded = false;
    __block bool gotInspectReply = false;
    __block RetainPtr<NSDictionary> inspectReplyStorage;
    [session _setMessageToFrontendHandlerForTesting:^(NSString *message) {
        NSDictionary *reply = [NSJSONSerialization JSONObjectWithData:[message dataUsingEncoding:NSUTF8StringEncoding] options:0 error:nil];
        if ([reply[@"id"] isEqual:@3]) {
            inspectReplyStorage = reply;
            gotInspectReply = true;
        }
    }];
    RetainPtr inspectMessage = adoptNS([[NSString alloc] initWithFormat:@"{\"id\":3,\"method\":\"Automation.inspectBrowsingContext\",\"params\":{\"handle\":\"%@\",\"enableSelfTesting\":true}}", targetHandle.get()]);
    [session _dispatchMessageFromRemoteForTesting:inspectMessage.get()];
    ASSERT_TRUE(TestWebKitAPI::Util::runFor(&gotInspectReply, 10_s));
    ASSERT_TRUE(TestWebKitAPI::Util::runFor(&openViaAutomationInspectorFrontendLoaded, 10_s));
    [session _setMessageToFrontendHandlerForTesting:nil];
    EXPECT_NULL([inspectReplyStorage objectForKey:@"error"]);
    EXPECT_EQ(countPageHandles(session.get(), 4), 2u);

    // Self-testing does not survive closing the inspector, so the next one is classic again.
    [[webView _inspector] close];
    openViaAutomationInspectorFrontendLoaded = false;
    [[webView _inspector] connect];
    ASSERT_TRUE(TestWebKitAPI::Util::runFor(&openViaAutomationInspectorFrontendLoaded, 10_s));
    EXPECT_EQ(countPageHandles(session.get(), 5), 1u);

    [[webView _inspector] close];
    [processPool _setAutomationSession:nil];
}

// Asks for self-testing again on a page whose self-testing inspector is already open and loaded, and checks
// that the command is answered right away, without loading a new frontend.
TEST(WebInspectorOpenViaAutomation, SameModeInspectAnswersImmediately)
{
    openViaAutomationInspectorFrontendLoaded = false;

    RetainPtr sessionConfiguration = adoptNS([_WKAutomationSessionConfiguration new]);
    RetainPtr session = adoptNS([[_WKAutomationSession alloc] initWithConfiguration:sessionConfiguration.get()]);
    [session setSessionIdentifier:@"WebInspectorOpenViaAutomation"];
    RetainPtr sessionDelegate = adoptNS([OpenViaAutomationSessionDelegate new]);
    [session setDelegate:sessionDelegate.get()];

    RetainPtr processPool = adoptNS([WKProcessPool new]);
    [processPool _setAutomationSession:session.get()];

    RetainPtr configuration = adoptNS([WKWebViewConfiguration new]);
    [configuration setProcessPool:processPool.get()];
    [configuration _setControlledByAutomation:YES];
    configuration.get().preferences._developerExtrasEnabled = YES;

    RetainPtr uiDelegate = adoptNS([OpenViaAutomationUIDelegate new]);
    [uiDelegate setInspectorProcessPool:processPool.get()];
    [uiDelegate setInspectorDelegate:adoptNS([OpenViaAutomationInspectorDelegate new]).get()];

    RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configuration.get()]);
    [webView setUIDelegate:uiDelegate.get()];
    [webView loadHTMLString:@"<p>inspected</p>" baseURL:nil];

    RetainPtr<NSString> targetHandle = firstPageHandle(session.get(), 1);
    ASSERT_TRUE(!!targetHandle);

    __block bool gotInspectReply = false;
    __block bool gotSecondInspectReply = false;
    __block RetainPtr<NSDictionary> secondInspectReplyStorage;
    [session _setMessageToFrontendHandlerForTesting:^(NSString *message) {
        NSDictionary *reply = [NSJSONSerialization JSONObjectWithData:[message dataUsingEncoding:NSUTF8StringEncoding] options:0 error:nil];
        if ([reply[@"id"] isEqual:@3])
            gotInspectReply = true;
        else if ([reply[@"id"] isEqual:@5]) {
            secondInspectReplyStorage = reply;
            gotSecondInspectReply = true;
        }
    }];
    RetainPtr inspectMessage = adoptNS([[NSString alloc] initWithFormat:@"{\"id\":3,\"method\":\"Automation.inspectBrowsingContext\",\"params\":{\"handle\":\"%@\",\"enableSelfTesting\":true}}", targetHandle.get()]);
    [session _dispatchMessageFromRemoteForTesting:inspectMessage.get()];
    ASSERT_TRUE(TestWebKitAPI::Util::runFor(&gotInspectReply, 10_s));
    ASSERT_TRUE(TestWebKitAPI::Util::runFor(&openViaAutomationInspectorFrontendLoaded, 10_s));

    RetainPtr<WKWebView> firstInspectorWebView = [[webView _inspector] inspectorWebView];
    openViaAutomationInspectorFrontendLoaded = false;

    RetainPtr secondInspectMessage = adoptNS([[NSString alloc] initWithFormat:@"{\"id\":5,\"method\":\"Automation.inspectBrowsingContext\",\"params\":{\"handle\":\"%@\",\"enableSelfTesting\":true}}", targetHandle.get()]);
    [session _dispatchMessageFromRemoteForTesting:secondInspectMessage.get()];
    ASSERT_TRUE(TestWebKitAPI::Util::runFor(&gotSecondInspectReply, 10_s));
    NSDictionary *secondInspectReply = secondInspectReplyStorage.get();
    EXPECT_NULL(secondInspectReply[@"error"]);
    EXPECT_EQ([[webView _inspector] inspectorWebView], firstInspectorWebView.get());
    EXPECT_FALSE(openViaAutomationInspectorFrontendLoaded);

    [session _setMessageToFrontendHandlerForTesting:nil];
    [[webView _inspector] close];
    [processPool _setAutomationSession:nil];
}

// A page with developer extras disabled cannot get a local frontend, so the command fails instead of waiting forever.
// The failed request also leaves no self-testing mode behind.
TEST(WebInspectorOpenViaAutomation, InspectWithoutDeveloperExtrasFailsFast)
{
    openViaAutomationInspectorFrontendLoaded = false;

    RetainPtr sessionConfiguration = adoptNS([_WKAutomationSessionConfiguration new]);
    RetainPtr session = adoptNS([[_WKAutomationSession alloc] initWithConfiguration:sessionConfiguration.get()]);
    [session setSessionIdentifier:@"WebInspectorOpenViaAutomation"];
    RetainPtr sessionDelegate = adoptNS([OpenViaAutomationSessionDelegate new]);
    [session setDelegate:sessionDelegate.get()];

    RetainPtr processPool = adoptNS([WKProcessPool new]);
    [processPool _setAutomationSession:session.get()];

    RetainPtr configuration = adoptNS([WKWebViewConfiguration new]);
    [configuration setProcessPool:processPool.get()];
    [configuration _setControlledByAutomation:YES];
    configuration.get().preferences._developerExtrasEnabled = NO;

    RetainPtr uiDelegate = adoptNS([OpenViaAutomationUIDelegate new]);
    [uiDelegate setInspectorProcessPool:processPool.get()];
    [uiDelegate setInspectorDelegate:adoptNS([OpenViaAutomationInspectorDelegate new]).get()];

    RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configuration.get()]);
    [webView setUIDelegate:uiDelegate.get()];
    [webView loadHTMLString:@"<p>inspected</p>" baseURL:nil];

    RetainPtr<NSString> targetHandle = firstPageHandle(session.get(), 1);
    ASSERT_TRUE(!!targetHandle);

    __block bool gotInspectReply = false;
    __block RetainPtr<NSDictionary> inspectReplyStorage;
    [session _setMessageToFrontendHandlerForTesting:^(NSString *message) {
        NSDictionary *reply = [NSJSONSerialization JSONObjectWithData:[message dataUsingEncoding:NSUTF8StringEncoding] options:0 error:nil];
        if (![reply[@"id"] isEqual:@3])
            return;
        inspectReplyStorage = reply;
        gotInspectReply = true;
    }];
    RetainPtr inspectMessage = adoptNS([[NSString alloc] initWithFormat:@"{\"id\":3,\"method\":\"Automation.inspectBrowsingContext\",\"params\":{\"handle\":\"%@\",\"enableSelfTesting\":true}}", targetHandle.get()]);
    [session _dispatchMessageFromRemoteForTesting:inspectMessage.get()];
    ASSERT_TRUE(TestWebKitAPI::Util::runFor(&gotInspectReply, 10_s));
    NSDictionary *inspectReply = inspectReplyStorage.get();
    EXPECT_NOT_NULL(inspectReply[@"error"]);
    EXPECT_FALSE([[webView _inspector] isConnected]);
    EXPECT_FALSE([[webView _inspector] _isSelfTestingEnabledForTesting]);

    [session _setMessageToFrontendHandlerForTesting:nil];

    // A Web Inspector opened by hand afterwards is a normal one that automation does not list.
    webView.get().configuration.preferences._developerExtrasEnabled = YES;
    [[webView _inspector] connect];
    ASSERT_TRUE(TestWebKitAPI::Util::runFor(&openViaAutomationInspectorFrontendLoaded, 10_s));
    EXPECT_FALSE([[webView _inspector] _isSelfTestingEnabledForTesting]);
    EXPECT_EQ([allPageHandles(session.get(), 4) count], 1u);
    [[webView _inspector] close];

    [processPool _setAutomationSession:nil];
}

// Closing the inspector page's browsing context through automation closes the inspector.
TEST(WebInspectorOpenViaAutomation, CloseBrowsingContextOnInspectorHandleClosesInspector)
{
    openViaAutomationInspectorFrontendLoaded = false;

    RetainPtr sessionConfiguration = adoptNS([_WKAutomationSessionConfiguration new]);
    RetainPtr session = adoptNS([[_WKAutomationSession alloc] initWithConfiguration:sessionConfiguration.get()]);
    [session setSessionIdentifier:@"WebInspectorOpenViaAutomation"];
    RetainPtr sessionDelegate = adoptNS([OpenViaAutomationSessionDelegate new]);
    [session setDelegate:sessionDelegate.get()];

    RetainPtr processPool = adoptNS([WKProcessPool new]);
    [processPool _setAutomationSession:session.get()];

    RetainPtr configuration = adoptNS([WKWebViewConfiguration new]);
    [configuration setProcessPool:processPool.get()];
    [configuration _setControlledByAutomation:YES];
    configuration.get().preferences._developerExtrasEnabled = YES;

    RetainPtr uiDelegate = adoptNS([OpenViaAutomationUIDelegate new]);
    [uiDelegate setInspectorProcessPool:processPool.get()];
    [uiDelegate setInspectorDelegate:adoptNS([OpenViaAutomationInspectorDelegate new]).get()];

    RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configuration.get()]);
    [webView setUIDelegate:uiDelegate.get()];
    [webView loadHTMLString:@"<p>inspected</p>" baseURL:nil];

    RetainPtr<NSString> targetHandle = firstPageHandle(session.get(), 1);
    ASSERT_TRUE(!!targetHandle);

    __block bool gotInspectReply = false;
    [session _setMessageToFrontendHandlerForTesting:^(NSString *message) {
        NSDictionary *reply = [NSJSONSerialization JSONObjectWithData:[message dataUsingEncoding:NSUTF8StringEncoding] options:0 error:nil];
        if ([reply[@"id"] isEqual:@3])
            gotInspectReply = true;
    }];
    RetainPtr inspectMessage = adoptNS([[NSString alloc] initWithFormat:@"{\"id\":3,\"method\":\"Automation.inspectBrowsingContext\",\"params\":{\"handle\":\"%@\",\"enableSelfTesting\":true}}", targetHandle.get()]);
    [session _dispatchMessageFromRemoteForTesting:inspectMessage.get()];
    ASSERT_TRUE(TestWebKitAPI::Util::runFor(&gotInspectReply, 10_s));
    ASSERT_TRUE(TestWebKitAPI::Util::runFor(&openViaAutomationInspectorFrontendLoaded, 10_s));
    [session _setMessageToFrontendHandlerForTesting:nil];

    RetainPtr handles = allPageHandles(session.get(), 4);
    ASSERT_EQ([handles count], 2u);
    RetainPtr<NSString> inspectorHandle;
    for (NSString *handle in handles.get()) {
        if (![handle isEqualToString:targetHandle.get()])
            inspectorHandle = handle;
    }
    ASSERT_TRUE(!!inspectorHandle);

    __block bool gotCloseReply = false;
    __block RetainPtr<NSDictionary> closeReplyStorage;
    [session _setMessageToFrontendHandlerForTesting:^(NSString *message) {
        NSDictionary *reply = [NSJSONSerialization JSONObjectWithData:[message dataUsingEncoding:NSUTF8StringEncoding] options:0 error:nil];
        if (![reply[@"id"] isEqual:@5])
            return;
        closeReplyStorage = reply;
        gotCloseReply = true;
    }];
    RetainPtr closeMessage = adoptNS([[NSString alloc] initWithFormat:@"{\"id\":5,\"method\":\"Automation.closeBrowsingContext\",\"params\":{\"handle\":\"%@\"}}", inspectorHandle.get()]);
    [session _dispatchMessageFromRemoteForTesting:closeMessage.get()];
    ASSERT_TRUE(TestWebKitAPI::Util::runFor(&gotCloseReply, 10_s));
    EXPECT_NULL([closeReplyStorage objectForKey:@"error"]);
    [session _setMessageToFrontendHandlerForTesting:nil];

    EXPECT_EQ([allPageHandles(session.get(), 6) count], 1u);
    EXPECT_FALSE([[webView _inspector] isConnected]);

    [processPool _setAutomationSession:nil];
}

// Without the client's opt-in to inspector testing, a self-testing request fails and leaves no frontend that automation
// could script. A classic inspector needs no opt-in.
TEST(WebInspectorOpenViaAutomation, SelfTestingRequiresInspectorTestingOptIn)
{
    openViaAutomationInspectorFrontendLoaded = false;

    RetainPtr sessionConfiguration = adoptNS([_WKAutomationSessionConfiguration new]);
    RetainPtr session = adoptNS([[_WKAutomationSession alloc] initWithConfiguration:sessionConfiguration.get()]);
    [session setSessionIdentifier:@"WebInspectorOpenViaAutomation"];

    RetainPtr processPool = adoptNS([WKProcessPool new]);
    [processPool _setAutomationSession:session.get()];

    RetainPtr configuration = adoptNS([WKWebViewConfiguration new]);
    [configuration setProcessPool:processPool.get()];
    [configuration _setControlledByAutomation:YES];
    configuration.get().preferences._developerExtrasEnabled = YES;

    RetainPtr uiDelegate = adoptNS([OpenViaAutomationUIDelegate new]);
    [uiDelegate setInspectorProcessPool:processPool.get()];
    [uiDelegate setInspectorDelegate:adoptNS([OpenViaAutomationInspectorDelegate new]).get()];

    RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configuration.get()]);
    [webView setUIDelegate:uiDelegate.get()];
    [webView loadHTMLString:@"<p>inspected</p>" baseURL:nil];

    RetainPtr<NSString> targetHandle = firstPageHandle(session.get(), 1);
    ASSERT_TRUE(!!targetHandle);

    __block bool gotInspectReply = false;
    __block bool gotClassicInspectReply = false;
    __block RetainPtr<NSString> inspectReplyText;
    __block RetainPtr<NSDictionary> inspectReplyStorage;
    __block RetainPtr<NSDictionary> classicInspectReplyStorage;
    [session _setMessageToFrontendHandlerForTesting:^(NSString *message) {
        NSDictionary *reply = [NSJSONSerialization JSONObjectWithData:[message dataUsingEncoding:NSUTF8StringEncoding] options:0 error:nil];
        if ([reply[@"id"] isEqual:@3]) {
            inspectReplyText = message;
            inspectReplyStorage = reply;
            gotInspectReply = true;
        } else if ([reply[@"id"] isEqual:@5]) {
            classicInspectReplyStorage = reply;
            gotClassicInspectReply = true;
        }
    }];
    RetainPtr inspectMessage = adoptNS([[NSString alloc] initWithFormat:@"{\"id\":3,\"method\":\"Automation.inspectBrowsingContext\",\"params\":{\"handle\":\"%@\",\"enableSelfTesting\":true}}", targetHandle.get()]);
    [session _dispatchMessageFromRemoteForTesting:inspectMessage.get()];
    ASSERT_TRUE(TestWebKitAPI::Util::runFor(&gotInspectReply, 10_s));
    NSDictionary *inspectReply = inspectReplyStorage.get();
    EXPECT_NOT_NULL(inspectReply[@"error"]);
    EXPECT_TRUE([inspectReplyText.get() containsString:@"NotImplemented"]);
    EXPECT_FALSE([[webView _inspector] isConnected]);
    EXPECT_FALSE(openViaAutomationInspectorFrontendLoaded);

    // A classic inspector still opens through automation, and automation does not list it.
    RetainPtr classicInspectMessage = adoptNS([[NSString alloc] initWithFormat:@"{\"id\":5,\"method\":\"Automation.inspectBrowsingContext\",\"params\":{\"handle\":\"%@\"}}", targetHandle.get()]);
    [session _dispatchMessageFromRemoteForTesting:classicInspectMessage.get()];
    ASSERT_TRUE(TestWebKitAPI::Util::runFor(&gotClassicInspectReply, 10_s));
    ASSERT_TRUE(TestWebKitAPI::Util::runFor(&openViaAutomationInspectorFrontendLoaded, 10_s));
    NSDictionary *classicInspectReply = classicInspectReplyStorage.get();
    EXPECT_NULL(classicInspectReply[@"error"]);
    [session _setMessageToFrontendHandlerForTesting:nil];

    EXPECT_EQ([allPageHandles(session.get(), 6) count], 1u);

    [[webView _inspector] close];
    [processPool _setAutomationSession:nil];
}

// Closing the inspector before its frontend loads fails a pending inspect request instead of leaving it unanswered.
TEST(WebInspectorOpenViaAutomation, PendingInspectFailsWhenFrontendClosesBeforeLoading)
{
    openViaAutomationInspectorFrontendLoaded = false;

    RetainPtr sessionConfiguration = adoptNS([_WKAutomationSessionConfiguration new]);
    RetainPtr session = adoptNS([[_WKAutomationSession alloc] initWithConfiguration:sessionConfiguration.get()]);
    [session setSessionIdentifier:@"WebInspectorOpenViaAutomation"];
    RetainPtr sessionDelegate = adoptNS([OpenViaAutomationSessionDelegate new]);
    [session setDelegate:sessionDelegate.get()];

    RetainPtr processPool = adoptNS([WKProcessPool new]);
    [processPool _setAutomationSession:session.get()];

    RetainPtr configuration = adoptNS([WKWebViewConfiguration new]);
    [configuration setProcessPool:processPool.get()];
    [configuration _setControlledByAutomation:YES];
    configuration.get().preferences._developerExtrasEnabled = YES;

    RetainPtr uiDelegate = adoptNS([OpenViaAutomationUIDelegate new]);
    [uiDelegate setInspectorProcessPool:processPool.get()];
    [uiDelegate setInspectorDelegate:adoptNS([OpenViaAutomationInspectorDelegate new]).get()];

    RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configuration.get()]);
    [webView setUIDelegate:uiDelegate.get()];
    [webView loadHTMLString:@"<p>inspected</p>" baseURL:nil];

    RetainPtr<NSString> targetHandle = firstPageHandle(session.get(), 1);
    ASSERT_TRUE(!!targetHandle);

    __block unsigned inspectReplyCount = 0;
    __block bool gotInspectReply = false;
    __block RetainPtr<NSString> inspectReplyText;
    __block RetainPtr<NSDictionary> inspectReplyStorage;
    [session _setMessageToFrontendHandlerForTesting:^(NSString *message) {
        NSDictionary *reply = [NSJSONSerialization JSONObjectWithData:[message dataUsingEncoding:NSUTF8StringEncoding] options:0 error:nil];
        if ([reply[@"id"] isEqual:@3]) {
            if (!inspectReplyCount) {
                inspectReplyText = message;
                inspectReplyStorage = reply;
                gotInspectReply = true;
            }
            ++inspectReplyCount;
        }
    }];

    // The inspector closes in the same turn as the request, before its frontend loads. The Show reply that connect()
    // asked for can still arrive after the close and make a new frontend, which may then load.
    RetainPtr inspectMessage = adoptNS([[NSString alloc] initWithFormat:@"{\"id\":3,\"method\":\"Automation.inspectBrowsingContext\",\"params\":{\"handle\":\"%@\",\"enableSelfTesting\":true}}", targetHandle.get()]);
    [session _dispatchMessageFromRemoteForTesting:inspectMessage.get()];
    ASSERT_TRUE([[webView _inspector] isConnected]);
    [[webView _inspector] close];

    ASSERT_TRUE(TestWebKitAPI::Util::runFor(&gotInspectReply, 10_s));

    // A frontend made after the close must not answer the request a second time when it loads.
    TestWebKitAPI::Util::runFor(2_s);
    [session _setMessageToFrontendHandlerForTesting:nil];
    EXPECT_EQ(inspectReplyCount, 1u);
    NSDictionary *inspectReply = inspectReplyStorage.get();
    EXPECT_NOT_NULL(inspectReply[@"error"]);
    EXPECT_TRUE([inspectReplyText.get() containsString:@"WindowNotFound"]);

    [[webView _inspector] close];
    [processPool _setAutomationSession:nil];
}

// A frontend whose web process exits before the frontend loads fails a pending inspect request instead of leaving it
// unanswered.
TEST(WebInspectorOpenViaAutomation, PendingInspectFailsWhenFrontendProcessExitsBeforeLoading)
{
    openViaAutomationInspectorFrontendLoaded = false;

    RetainPtr sessionConfiguration = adoptNS([_WKAutomationSessionConfiguration new]);
    RetainPtr session = adoptNS([[_WKAutomationSession alloc] initWithConfiguration:sessionConfiguration.get()]);
    [session setSessionIdentifier:@"WebInspectorOpenViaAutomation"];
    RetainPtr sessionDelegate = adoptNS([OpenViaAutomationSessionDelegate new]);
    [session setDelegate:sessionDelegate.get()];

    RetainPtr processPool = adoptNS([WKProcessPool new]);
    [processPool _setAutomationSession:session.get()];

    RetainPtr configuration = adoptNS([WKWebViewConfiguration new]);
    [configuration setProcessPool:processPool.get()];
    [configuration _setControlledByAutomation:YES];
    configuration.get().preferences._developerExtrasEnabled = YES;

    RetainPtr uiDelegate = adoptNS([OpenViaAutomationUIDelegate new]);
    [uiDelegate setInspectorProcessPool:processPool.get()];
    [uiDelegate setInspectorDelegate:adoptNS([OpenViaAutomationInspectorDelegate new]).get()];

    RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configuration.get()]);
    [webView setUIDelegate:uiDelegate.get()];
    [webView loadHTMLString:@"<p>inspected</p>" baseURL:nil];

    RetainPtr<NSString> targetHandle = firstPageHandle(session.get(), 1);
    ASSERT_TRUE(!!targetHandle);

    __block bool gotInspectReply = false;
    __block RetainPtr<NSString> inspectReplyText;
    __block RetainPtr<NSDictionary> inspectReplyStorage;
    [session _setMessageToFrontendHandlerForTesting:^(NSString *message) {
        NSDictionary *reply = [NSJSONSerialization JSONObjectWithData:[message dataUsingEncoding:NSUTF8StringEncoding] options:0 error:nil];
        if ([reply[@"id"] isEqual:@3]) {
            inspectReplyText = message;
            inspectReplyStorage = reply;
            gotInspectReply = true;
        }
    }];
    RetainPtr inspectMessage = adoptNS([[NSString alloc] initWithFormat:@"{\"id\":3,\"method\":\"Automation.inspectBrowsingContext\",\"params\":{\"handle\":\"%@\",\"enableSelfTesting\":true}}", targetHandle.get()]);
    [session _dispatchMessageFromRemoteForTesting:inspectMessage.get()];

    // Kill the frontend's web process as soon as it runs, before the frontend has loaded.
    RetainPtr<WKWebView> inspectorWebView = [[webView _inspector] inspectorWebView];
    ASSERT_TRUE(!!inspectorWebView);
    for (int tries = 0; ![inspectorWebView _webProcessIdentifier] && tries < 1000; ++tries)
        TestWebKitAPI::Util::runFor(0.01_s);
    ASSERT_NE([inspectorWebView _webProcessIdentifier], 0);
    ASSERT_NE([inspectorWebView _webProcessIdentifier], [webView _webProcessIdentifier]);
    ASSERT_FALSE(openViaAutomationInspectorFrontendLoaded);
    ASSERT_FALSE(gotInspectReply);
    [inspectorWebView _killWebContentProcess];

    ASSERT_TRUE(TestWebKitAPI::Util::runFor(&gotInspectReply, 10_s));
    [session _setMessageToFrontendHandlerForTesting:nil];
    NSDictionary *inspectReply = inspectReplyStorage.get();
    EXPECT_NOT_NULL(inspectReply[@"error"]);
    // A crashed automation-controlled frontend ends the session, so terminate() answers the pending inspect.
    EXPECT_TRUE([inspectReplyText.get() containsString:@"InternalError"]);
    EXPECT_FALSE(openViaAutomationInspectorFrontendLoaded);
    EXPECT_FALSE([[webView _inspector] isConnected]);

    [processPool _setAutomationSession:nil];
}

// Closing the inspected page before its frontend loads fails a pending inspect request instead of leaving it
// unanswered.
TEST(WebInspectorOpenViaAutomation, PendingInspectFailsWhenInspectedPageCloses)
{
    openViaAutomationInspectorFrontendLoaded = false;

    RetainPtr sessionConfiguration = adoptNS([_WKAutomationSessionConfiguration new]);
    RetainPtr session = adoptNS([[_WKAutomationSession alloc] initWithConfiguration:sessionConfiguration.get()]);
    [session setSessionIdentifier:@"WebInspectorOpenViaAutomation"];
    RetainPtr sessionDelegate = adoptNS([OpenViaAutomationSessionDelegate new]);
    [session setDelegate:sessionDelegate.get()];

    RetainPtr processPool = adoptNS([WKProcessPool new]);
    [processPool _setAutomationSession:session.get()];

    RetainPtr configuration = adoptNS([WKWebViewConfiguration new]);
    [configuration setProcessPool:processPool.get()];
    [configuration _setControlledByAutomation:YES];
    configuration.get().preferences._developerExtrasEnabled = YES;

    RetainPtr uiDelegate = adoptNS([OpenViaAutomationClosingUIDelegate new]);
    [uiDelegate setInspectorProcessPool:processPool.get()];
    [uiDelegate setInspectorDelegate:adoptNS([OpenViaAutomationInspectorDelegate new]).get()];

    RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configuration.get()]);
    [webView setUIDelegate:uiDelegate.get()];
    [webView loadHTMLString:@"<p>inspected</p>" baseURL:nil];

    RetainPtr<NSString> targetHandle = firstPageHandle(session.get(), 1);
    ASSERT_TRUE(!!targetHandle);

    __block bool gotInspectReply = false;
    __block bool gotCloseReply = false;
    __block RetainPtr<NSString> inspectReplyText;
    __block RetainPtr<NSDictionary> inspectReplyStorage;
    __block RetainPtr<NSDictionary> closeReplyStorage;
    [session _setMessageToFrontendHandlerForTesting:^(NSString *message) {
        NSDictionary *reply = [NSJSONSerialization JSONObjectWithData:[message dataUsingEncoding:NSUTF8StringEncoding] options:0 error:nil];
        if ([reply[@"id"] isEqual:@3]) {
            inspectReplyText = message;
            inspectReplyStorage = reply;
            gotInspectReply = true;
        } else if ([reply[@"id"] isEqual:@5]) {
            closeReplyStorage = reply;
            gotCloseReply = true;
        }
    }];

    // Both commands go out in one turn, so the page closes before its frontend can load.
    RetainPtr inspectMessage = adoptNS([[NSString alloc] initWithFormat:@"{\"id\":3,\"method\":\"Automation.inspectBrowsingContext\",\"params\":{\"handle\":\"%@\",\"enableSelfTesting\":true}}", targetHandle.get()]);
    [session _dispatchMessageFromRemoteForTesting:inspectMessage.get()];
    RetainPtr closeMessage = adoptNS([[NSString alloc] initWithFormat:@"{\"id\":5,\"method\":\"Automation.closeBrowsingContext\",\"params\":{\"handle\":\"%@\"}}", targetHandle.get()]);
    [session _dispatchMessageFromRemoteForTesting:closeMessage.get()];

    ASSERT_TRUE(TestWebKitAPI::Util::runFor(&gotCloseReply, 10_s));
    EXPECT_NULL([closeReplyStorage objectForKey:@"error"]);
    ASSERT_TRUE(TestWebKitAPI::Util::runFor(&gotInspectReply, 10_s));
    NSDictionary *inspectReply = inspectReplyStorage.get();
    EXPECT_NOT_NULL(inspectReply[@"error"]);
    EXPECT_TRUE([inspectReplyText.get() containsString:@"WindowNotFound"]);
    EXPECT_FALSE(openViaAutomationInspectorFrontendLoaded);

    [session _setMessageToFrontendHandlerForTesting:nil];
    [processPool _setAutomationSession:nil];
}

// A request that leaves out enableSelfTesting keeps an open self-testing frontend instead of replacing it with a
// classic one.
TEST(WebInspectorOpenViaAutomation, InspectWithoutModeKeepsSelfTestingFrontend)
{
    openViaAutomationInspectorFrontendLoaded = false;

    RetainPtr sessionConfiguration = adoptNS([_WKAutomationSessionConfiguration new]);
    RetainPtr session = adoptNS([[_WKAutomationSession alloc] initWithConfiguration:sessionConfiguration.get()]);
    [session setSessionIdentifier:@"WebInspectorOpenViaAutomation"];
    RetainPtr sessionDelegate = adoptNS([OpenViaAutomationSessionDelegate new]);
    [session setDelegate:sessionDelegate.get()];

    RetainPtr processPool = adoptNS([WKProcessPool new]);
    [processPool _setAutomationSession:session.get()];

    RetainPtr configuration = adoptNS([WKWebViewConfiguration new]);
    [configuration setProcessPool:processPool.get()];
    [configuration _setControlledByAutomation:YES];
    configuration.get().preferences._developerExtrasEnabled = YES;

    RetainPtr uiDelegate = adoptNS([OpenViaAutomationUIDelegate new]);
    [uiDelegate setInspectorProcessPool:processPool.get()];
    [uiDelegate setInspectorDelegate:adoptNS([OpenViaAutomationInspectorDelegate new]).get()];

    RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configuration.get()]);
    [webView setUIDelegate:uiDelegate.get()];
    [webView loadHTMLString:@"<p>inspected</p>" baseURL:nil];

    RetainPtr<NSString> targetHandle = firstPageHandle(session.get(), 1);
    ASSERT_TRUE(!!targetHandle);

    __block bool gotInspectReply = false;
    __block bool gotSecondInspectReply = false;
    __block RetainPtr<NSDictionary> secondInspectReplyStorage;
    [session _setMessageToFrontendHandlerForTesting:^(NSString *message) {
        NSDictionary *reply = [NSJSONSerialization JSONObjectWithData:[message dataUsingEncoding:NSUTF8StringEncoding] options:0 error:nil];
        if ([reply[@"id"] isEqual:@3])
            gotInspectReply = true;
        else if ([reply[@"id"] isEqual:@5]) {
            secondInspectReplyStorage = reply;
            gotSecondInspectReply = true;
        }
    }];
    RetainPtr inspectMessage = adoptNS([[NSString alloc] initWithFormat:@"{\"id\":3,\"method\":\"Automation.inspectBrowsingContext\",\"params\":{\"handle\":\"%@\",\"enableSelfTesting\":true}}", targetHandle.get()]);
    [session _dispatchMessageFromRemoteForTesting:inspectMessage.get()];
    ASSERT_TRUE(TestWebKitAPI::Util::runFor(&gotInspectReply, 10_s));
    ASSERT_TRUE(TestWebKitAPI::Util::runFor(&openViaAutomationInspectorFrontendLoaded, 10_s));

    RetainPtr<WKWebView> firstInspectorWebView = [[webView _inspector] inspectorWebView];
    openViaAutomationInspectorFrontendLoaded = false;

    RetainPtr secondInspectMessage = adoptNS([[NSString alloc] initWithFormat:@"{\"id\":5,\"method\":\"Automation.inspectBrowsingContext\",\"params\":{\"handle\":\"%@\"}}", targetHandle.get()]);
    [session _dispatchMessageFromRemoteForTesting:secondInspectMessage.get()];
    ASSERT_TRUE(TestWebKitAPI::Util::runFor(&gotSecondInspectReply, 10_s));
    NSDictionary *secondInspectReply = secondInspectReplyStorage.get();
    EXPECT_NULL(secondInspectReply[@"error"]);
    EXPECT_EQ([[webView _inspector] inspectorWebView], firstInspectorWebView.get());
    EXPECT_TRUE([[webView _inspector] _isSelfTestingEnabledForTesting]);
    EXPECT_FALSE(openViaAutomationInspectorFrontendLoaded);
    [session _setMessageToFrontendHandlerForTesting:nil];

    // The self-testing frontend is still listed.
    EXPECT_EQ([allPageHandles(session.get(), 6) count], 2u);

    [[webView _inspector] close];
    [processPool _setAutomationSession:nil];
}

#endif // PLATFORM(MAC) && ENABLE(REMOTE_INSPECTOR)
