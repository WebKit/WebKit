/*
 * Copyright (C) 2019 Apple Inc. All rights reserved.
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

#import "ClassMethodSwizzler.h"
#import "Helpers/DeprecatedGlobalValues.h"
#import "Helpers/PlatformUtilities.h"
#import "Helpers/Test.h"
#import "Helpers/Utilities.h"
#import "Helpers/cocoa/HTTPServer.h"
#import "Helpers/cocoa/SiteIsolationTestUtilities.h"
#import "Helpers/cocoa/TestNavigationDelegate.h"
#import "Helpers/cocoa/TestProtocol.h"
#import "Helpers/cocoa/TestWKWebView.h"
#import "Helpers/cocoa/WKWebViewConfigurationExtras.h"
#import <WebKit/WKPreferencesPrivate.h>
#import <WebKit/WKUserContentControllerPrivate.h>
#import <WebKit/WebKit.h>
#import <wtf/NeverDestroyed.h>
#import <wtf/RetainPtr.h>

#import <pal/cocoa/PassKitSoftLink.h>

#if ENABLE(APPLE_PAY_REMOTE_UI)

static NSString * const userScriptSource = @"window.wkUserScriptInjected = true";

@interface TestApplePayAvailableScriptMessageHandler : NSObject <WKScriptMessageHandler>

- (instancetype)init NS_UNAVAILABLE;
- (instancetype)initWithAPIsAvailableExpectation:(BOOL)apisAvailableExpectation canMakePaymentsExpectation:(BOOL)canMakePaymentsExpectation;

@property (nonatomic, setter=setAPIsAvailableExpectation:) BOOL apisAvailableExpectation;
@property (nonatomic) BOOL canMakePaymentsExpectation;

@end

@implementation TestApplePayAvailableScriptMessageHandler

- (instancetype)initWithAPIsAvailableExpectation:(BOOL)apisAvailableExpectation canMakePaymentsExpectation:(BOOL)canMakePaymentsExpectation
{
    if (!(self = [super init]))
        return nil;

    _apisAvailableExpectation = apisAvailableExpectation;
    _canMakePaymentsExpectation = canMakePaymentsExpectation;
    return self;
}

- (void)userContentController:(WKUserContentController *)userContentController didReceiveScriptMessage:(WKScriptMessage *)message
{
    EXPECT_EQ(_apisAvailableExpectation, [[message.body objectForKey:@"applePaySessionAvailable"] boolValue]);
    EXPECT_EQ(_apisAvailableExpectation, [[message.body objectForKey:@"paymentRequestAvailable"] boolValue]);
    EXPECT_EQ(_apisAvailableExpectation, [[message.body objectForKey:@"supportsVersion"] boolValue]);
    EXPECT_EQ(_canMakePaymentsExpectation, [[message.body objectForKey:@"canMakePayments"] boolValue]);
    EXPECT_EQ(_canMakePaymentsExpectation, [[message.body objectForKey:@"canMakePaymentsWithActiveCard"] boolValue]);
    EXPECT_EQ(_canMakePaymentsExpectation, [[message.body objectForKey:@"canMakePayment"] boolValue]);
    isDone = true;
}

@end

@interface TestApplePayActiveSessionScriptMessageHandler : NSObject <WKScriptMessageHandler>
@end

@implementation TestApplePayActiveSessionScriptMessageHandler

- (void)userContentController:(WKUserContentController *)userContentController didReceiveScriptMessage:(WKScriptMessage *)message
{
    isDone = true;
}

@end

namespace TestWebKitAPI {
    
TEST(ApplePay, ApplePayAvailableByDefault)
{
    [TestProtocol registerWithScheme:@"https"];

    RetainPtr messageHandler = adoptNS([[TestApplePayAvailableScriptMessageHandler alloc] initWithAPIsAvailableExpectation:YES canMakePaymentsExpectation:YES]);

    WKWebViewConfiguration *configuration = [WKWebViewConfiguration _test_configurationWithTestPlugInClassName:@"WebProcessPlugInWithInternals" configureJSCForTesting:YES];
    [configuration.userContentController addScriptMessageHandler:messageHandler.get() name:@"testApplePay"];

    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectZero configuration:configuration]);
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://bundle-file/apple-pay-availability.html"]]];

    Util::run(&isDone);

    [TestProtocol unregister];
}

TEST(ApplePay, ApplePayAvailableInFrame)
{
    [TestProtocol registerWithScheme:@"https"];

    RetainPtr messageHandler = adoptNS([[TestApplePayAvailableScriptMessageHandler alloc] initWithAPIsAvailableExpectation:YES canMakePaymentsExpectation:YES]);
    RetainPtr userScript = adoptNS([[WKUserScript alloc] initWithSource:userScriptSource injectionTime:WKUserScriptInjectionTimeAtDocumentStart forMainFrameOnly:YES]);

    WKWebViewConfiguration *configuration = [WKWebViewConfiguration _test_configurationWithTestPlugInClassName:@"WebProcessPlugInWithInternals" configureJSCForTesting:YES];
    [configuration.userContentController addUserScript:userScript.get()];
    [configuration.userContentController addScriptMessageHandler:messageHandler.get() name:@"testApplePay"];

    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectZero configuration:configuration]);
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://bundle-file/apple-pay-availability-in-iframe.html"]]];
    [webView _test_waitForDidFinishNavigation];
    [webView evaluateJavaScript:@"loadApplePayFrame();" completionHandler:nil];

    Util::run(&isDone);

    EXPECT_EQ(YES, [[webView objectByEvaluatingJavaScript:@"window.wkUserScriptInjected"] boolValue]);

    [TestProtocol unregister];
}

TEST(ApplePay, UserScriptAtDocumentStartDoesNotDisableApplePay)
{
    [TestProtocol registerWithScheme:@"https"];

    RetainPtr messageHandler = adoptNS([[TestApplePayAvailableScriptMessageHandler alloc] initWithAPIsAvailableExpectation:YES canMakePaymentsExpectation:YES]);
    RetainPtr userScript = adoptNS([[WKUserScript alloc] initWithSource:userScriptSource injectionTime:WKUserScriptInjectionTimeAtDocumentStart forMainFrameOnly:YES]);

    WKWebViewConfiguration *configuration = [WKWebViewConfiguration _test_configurationWithTestPlugInClassName:@"WebProcessPlugInWithInternals" configureJSCForTesting:YES];
    [configuration.userContentController addUserScript:userScript.get()];
    [configuration.userContentController addScriptMessageHandler:messageHandler.get() name:@"testApplePay"];

    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectZero configuration:configuration]);
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://bundle-file/apple-pay-availability.html"]]];

    Util::run(&isDone);

    EXPECT_EQ(YES, [[webView objectByEvaluatingJavaScript:@"window.wkUserScriptInjected"] boolValue]);

    [TestProtocol unregister];
}

TEST(ApplePay, UserScriptAtDocumentEndDoesNotDisableApplePay)
{
    [TestProtocol registerWithScheme:@"https"];
    
    RetainPtr messageHandler = adoptNS([[TestApplePayAvailableScriptMessageHandler alloc] initWithAPIsAvailableExpectation:YES canMakePaymentsExpectation:YES]);
    RetainPtr userScript = adoptNS([[WKUserScript alloc] initWithSource:userScriptSource injectionTime:WKUserScriptInjectionTimeAtDocumentEnd forMainFrameOnly:YES]);
    
    WKWebViewConfiguration *configuration = [WKWebViewConfiguration _test_configurationWithTestPlugInClassName:@"WebProcessPlugInWithInternals" configureJSCForTesting:YES];
    [configuration.userContentController addUserScript:userScript.get()];
    [configuration.userContentController addScriptMessageHandler:messageHandler.get() name:@"testApplePay"];
    
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectZero configuration:configuration]);
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://bundle-file/apple-pay-availability.html"]]];
    
    Util::run(&isDone);
    
    EXPECT_EQ(YES, [[webView objectByEvaluatingJavaScript:@"window.wkUserScriptInjected"] boolValue]);
    
    [TestProtocol unregister];
}

TEST(ApplePay, UserAgentScriptEvaluationDoesNotDisableApplePay)
{
    [TestProtocol registerWithScheme:@"https"];

    RetainPtr messageHandler = adoptNS([[TestApplePayAvailableScriptMessageHandler alloc] initWithAPIsAvailableExpectation:YES canMakePaymentsExpectation:YES]);

    WKWebViewConfiguration *configuration = [WKWebViewConfiguration _test_configurationWithTestPlugInClassName:@"WebProcessPlugInWithInternals" configureJSCForTesting:YES];
    [configuration.userContentController addScriptMessageHandler:messageHandler.get() name:@"testApplePay"];

    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectZero configuration:configuration]);
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://bundle-file/apple-pay-availability-in-iframe.html"]]];
    [webView _test_waitForDidFinishNavigation];
    [webView evaluateJavaScript:@"window.wkScriptEvaluated = true; loadApplePayFrame();" completionHandler:nil];

    Util::run(&isDone);

    EXPECT_EQ(YES, [[webView objectByEvaluatingJavaScript:@"window.wkScriptEvaluated"] boolValue]);

    [TestProtocol unregister];
}

TEST(ApplePay, UserAgentScriptEvaluationDoesNotDisableApplePayInExistingObjects)
{
    [TestProtocol registerWithScheme:@"https"];

    RetainPtr messageHandler = adoptNS([[TestApplePayAvailableScriptMessageHandler alloc] initWithAPIsAvailableExpectation:YES canMakePaymentsExpectation:YES]);

    WKWebViewConfiguration *configuration = [WKWebViewConfiguration _test_configurationWithTestPlugInClassName:@"WebProcessPlugInWithInternals" configureJSCForTesting:YES];
    [configuration.userContentController addScriptMessageHandler:messageHandler.get() name:@"testApplePay"];

    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectZero configuration:configuration]);
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://bundle-file/apple-pay-availability-existing-object.html"]]];

    Util::run(&isDone);

    isDone = false;
    [messageHandler setCanMakePaymentsExpectation:YES];
    [webView evaluateJavaScript:@"document.location.hash = '#test'" completionHandler:nil];

    Util::run(&isDone);

    [TestProtocol unregister];
}

static void runActiveSessionTest(NSURL *url, BOOL shouldBlockScripts)
{
    [TestProtocol registerWithScheme:@"https"];

    RetainPtr messageHandler = adoptNS([[TestApplePayActiveSessionScriptMessageHandler alloc] init]);
    RetainPtr userScript = adoptNS([[WKUserScript alloc] initWithSource:userScriptSource injectionTime:WKUserScriptInjectionTimeAtDocumentStart forMainFrameOnly:YES]);

    WKWebViewConfiguration *configuration = [WKWebViewConfiguration _test_configurationWithTestPlugInClassName:@"WebProcessPlugInWithInternals" configureJSCForTesting:YES];
    [configuration.userContentController addScriptMessageHandler:messageHandler.get() name:@"testApplePay"];

    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectZero configuration:configuration]);
    [webView loadRequest:[NSURLRequest requestWithURL:url]];
    Util::run(&isDone);

    [configuration.userContentController _addUserScriptImmediately:userScript.get()];
    [webView evaluateJavaScript:@"window.wkUserScriptInjected" completionHandler:^(id _Nullable result, NSError * _Nullable error) {
        EXPECT_EQ(shouldBlockScripts, !result);
        EXPECT_EQ(shouldBlockScripts, !!error);
        isDone = true;
    }];

    isDone = false;
    Util::run(&isDone);

    [TestProtocol unregister];
}

TEST(ApplePay, CanMakePaymentsDoesNotBlockUserAgentScripts)
{
    runActiveSessionTest([NSURL URLWithString:@"https://bundle-file/apple-pay-can-make-payments.html"], NO);
}

TEST(ApplePay, CanMakePaymentsFalseDoesNotBlockUserAgentScripts)
{
    runActiveSessionTest([NSURL URLWithString:@"https://bundle-file/apple-pay-can-make-payments.html?false"], NO);
}

TEST(ApplePay, CanMakePaymentsWithActiveCardDoesNotBlockUserAgentScripts)
{
    runActiveSessionTest([NSURL URLWithString:@"https://bundle-file/apple-pay-can-make-payments-with-active-card.html"], NO);
}

TEST(ApplePay, CanMakePaymentsWithActiveCardFalseDoesNotBlockUserAgentScripts)
{
    runActiveSessionTest([NSURL URLWithString:@"https://bundle-file/apple-pay-can-make-payments-with-active-card.html?false"], NO);
}

TEST(ApplePay, CanMakePaymentDoesNotBlockUserAgentScripts)
{
    runActiveSessionTest([NSURL URLWithString:@"https://bundle-file/apple-pay-can-make-payment.html"], NO);
}

TEST(ApplePay, CanMakePaymentFalseDoesNotBlockUserAgentScripts)
{
    runActiveSessionTest([NSURL URLWithString:@"https://bundle-file/apple-pay-can-make-payment.html?false"], NO);
}

#if ENABLE(APPLE_PAY_REFERENCE_SESSION)

static RetainPtr<TestWKWebView> createReferenceSessionWebView(const HTTPServer& server, WKWebViewConfiguration *configuration)
{
    setFeatureEnabled(configuration, @"ApplePayReferenceSessionEnabled", true);
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectZero configuration:configuration]);
    [webView synchronouslyLoadRequestIgnoringSSLErrors:server.request()];
    return webView;
}

TEST(ApplePay, ReferenceSessionPrepareRejectsWithoutWebBrowserEntitlement)
{
    HTTPServer server({ { "/"_s, { "<body></body>"_s } } }, HTTPServer::Protocol::Https);
    RetainPtr webView = createReferenceSessionWebView(server, adoptNS([[WKWebViewConfiguration alloc] init]));

    RetainPtr<NSString> result = [webView objectByCallingAsyncFunction:@"try { await new ApplePayReferenceSession({ clientIdentifier: 'com.example.client' }).prepare(); return 'resolved'; } catch (e) { return `${e.name}: ${e.message}`; }" withArguments:nil];
    EXPECT_WK_STREQ(result, "NotSupportedError: Reference sessions are not supported.");
}

#if ENABLE(IPC_TESTING_API)

TEST(ApplePay, ReferenceSessionPrepareIsSentToNetworkProcess)
{
    HTTPServer server({ { "/"_s, { "<body></body>"_s } } }, HTTPServer::Protocol::Https);
    RetainPtr configuration = adoptNS([[WKWebViewConfiguration alloc] init]);
    setFeatureEnabled(configuration.get(), @"IPCTestingAPIEnabled", true);
    RetainPtr webView = createReferenceSessionWebView(server, configuration.get());

    RetainPtr<NSString> result = [webView objectByCallingAsyncFunction:@"const sentTo = [];"
        "for (const target of ['Networking', 'UI']) {"
        "    IPC.addOutgoingMessageListener(target, message => {"
        "        if (message.name === IPC.messages.WebPaymentCoordinatorProxy_PrepareReferenceSession.name)"
        "            sentTo.push(target);"
        "    });"
        "}"
        "await new ApplePayReferenceSession({ clientIdentifier: 'com.example.client' }).prepare().catch(() => { });"
        // Outgoing message listeners are called asynchronously.
        "await new Promise(resolve => setTimeout(resolve, 0));"
        "return sentTo.join();" withArguments:nil];
    EXPECT_WK_STREQ(result, "Networking");
}

TEST(ApplePay, ReferenceSessionPrepareWithEmptyClientIdentifierTerminatesWebProcess)
{
    HTTPServer server({ { "/"_s, { "<body></body>"_s } } }, HTTPServer::Protocol::Https);
    RetainPtr configuration = adoptNS([[WKWebViewConfiguration alloc] init]);
    setFeatureEnabled(configuration.get(), @"IPCTestingAPIEnabled", true);
    setFeatureEnabled(configuration.get(), @"IgnoreInvalidMessageWhenIPCTestingAPIEnabled", false);
    RetainPtr webView = createReferenceSessionWebView(server, configuration.get());

    RetainPtr navigationDelegate = adoptNS([TestNavigationDelegate new]);
    [webView setNavigationDelegate:navigationDelegate.get()];

    // Only IPC can carry an empty clientIdentifier, since the ApplePayReferenceSession constructor rejects one.
    [webView evaluateJavaScript:@"IPC.connectionForProcessTarget('Networking').sendWithAsyncReply(0, IPC.messages.WebPaymentCoordinatorProxy_PrepareReferenceSession.name, [{ type: 'String', value: '' }, { type: 'bool', value: 1 }], () => { })" completionHandler:nil];
    [navigationDelegate waitForWebContentProcessDidTerminate];
}

#endif // ENABLE(IPC_TESTING_API)

#endif // ENABLE(APPLE_PAY_REFERENCE_SESSION)

} // namespace TestWebKitAPI

#endif // ENABLE(APPLE_PAY_REMOTE_UI)

#if PLATFORM(MAC) && HAVE(PASSKIT_DISBURSEMENTS) && HAVE(PASSKIT_DELEGATED_REQUEST)

namespace TestWebKitAPI {

static RetainPtr<PKPaymentRequest>& requestedDisbursementPaymentRequest()
{
    static NeverDestroyed<RetainPtr<PKPaymentRequest>> paymentRequest;
    return paymentRequest;
}

static void requestDisbursementViewControllerOverride(id, SEL, PKPaymentRequest *paymentRequest, void (^completion)(id, NSError *))
{
    requestedDisbursementPaymentRequest() = paymentRequest;
    completion(nil, [NSError errorWithDomain:@"TestWebKitAPI" code:1 userInfo:nil]);
}

static RetainPtr<PKPaymentRequest> disbursementPaymentRequestFromPage(NSString *script)
{
    ClassMethodSwizzler swizzler { PAL::getPKPaymentAuthorizationViewControllerClassSingleton(), @selector(requestViewControllerWithPaymentRequest:completion:), reinterpret_cast<IMP>(requestDisbursementViewControllerOverride) };

    [TestProtocol registerWithScheme:@"https"];
    RetainPtr configuration = adoptNS([[WKWebViewConfiguration alloc] init]);
    [[configuration preferences] _setApplePayEnabled:YES];
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configuration addToWindow:YES]);
    [webView synchronouslyLoadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://bundle-file/apple-pay-disbursement.html"]]];

    requestedDisbursementPaymentRequest() = nil;
    [webView objectByEvaluatingJavaScriptWithUserGesture:script];
    Util::waitFor([] {
        return !!requestedDisbursementPaymentRequest();
    });
    [TestProtocol unregister];

    return std::exchange(requestedDisbursementPaymentRequest(), nil);
}

TEST(ApplePay, DelegatedDisbursementRequestIsDelegated)
{
    RetainPtr paymentRequest = disbursementPaymentRequestFromPage(@"startDisbursement(true)");

    EXPECT_TRUE([paymentRequest isKindOfClass:PAL::getPKDisbursementPaymentRequestClassSingleton()]);
    EXPECT_TRUE([paymentRequest isDelegatedRequest]);
}

TEST(ApplePay, DisbursementRequestIsNotDelegatedByDefault)
{
    RetainPtr paymentRequest = disbursementPaymentRequestFromPage(@"startDisbursement(false)");

    EXPECT_TRUE([paymentRequest isKindOfClass:PAL::getPKDisbursementPaymentRequestClassSingleton()]);
    EXPECT_FALSE([paymentRequest isDelegatedRequest]);
}

} // namespace TestWebKitAPI

#endif // PLATFORM(MAC) && HAVE(PASSKIT_DISBURSEMENTS) && HAVE(PASSKIT_DELEGATED_REQUEST)
