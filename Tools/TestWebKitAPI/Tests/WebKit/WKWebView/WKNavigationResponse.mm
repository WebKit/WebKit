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

#import "Helpers/cocoa/HTTPServer.h"
#import "Helpers/cocoa/PDFTestHelpers.h"
#import "Helpers/PlatformUtilities.h"
#import "Helpers/Test.h"
#import "Helpers/cocoa/TestNavigationDelegate.h"
#import "Helpers/cocoa/TestUIDelegate.h"
#import "Helpers/cocoa/TestWKWebView.h"
#import "Helpers/cocoa/WKWebViewConfigurationExtras.h"
#import <WebKit/WKNavigationActionPrivate.h>
#import <WebKit/WKNavigationResponsePrivate.h>
#import <WebKit/WKPreferencesPrivate.h>
#import <WebKit/WKProcessPoolPrivate.h>
#import <WebKit/WebKit.h>
#import <wtf/RetainPtr.h>

@interface WKNavigationResponseTestNavigationDelegate : NSObject <WKNavigationDelegate>
@property (nonatomic) BOOL expectation;
@property (nonatomic, retain) WKNavigation *inProgressNavigation;
- (void)waitForDidCommitNavigation;
@end

@implementation WKNavigationResponseTestNavigationDelegate {
    bool _didCommitNavigation;
}

- (void)webView:(WKWebView *)webView decidePolicyForNavigationResponse:(WKNavigationResponse *)navigationResponse decisionHandler:(void (^)(WKNavigationResponsePolicy))decisionHandler
{
    EXPECT_EQ(navigationResponse.mainFrameNavigation, navigationResponse._navigation);

    if (self.inProgressNavigation)
        EXPECT_EQ(navigationResponse.mainFrameNavigation, self.inProgressNavigation);

    EXPECT_EQ(navigationResponse.canShowMIMEType, self.expectation);
    decisionHandler(WKNavigationResponsePolicyAllow);
}

- (void)webView:(WKWebView *)webView didCommitNavigation:(WKNavigation *)navigation
{
    _didCommitNavigation = true;
}

- (void)waitForDidCommitNavigation
{
    EXPECT_FALSE(_didCommitNavigation);
    TestWebKitAPI::Util::run(&_didCommitNavigation);
}

@end

@interface WKNavigationResponseTestSchemeHandler : NSObject <WKURLSchemeHandler>
@property (nonatomic, copy) NSString *mimeType;
@end

@implementation WKNavigationResponseTestSchemeHandler

- (void)webView:(WKWebView *)webView startURLSchemeTask:(id <WKURLSchemeTask>)task
{
    RetainPtr<NSURLResponse> response = adoptNS([[NSURLResponse alloc] initWithURL:[NSURL URLWithString:@"test:///json-response"] MIMEType:self.mimeType expectedContentLength:1 textEncodingName:nil]);
    [task didReceiveResponse:response.get()];
    [task didReceiveData:[@"{\"data\":1234}" dataUsingEncoding:NSUTF8StringEncoding]];
    [task didFinish];
}

- (void)webView:(WKWebView *)webView stopURLSchemeTask:(id <WKURLSchemeTask>)urlSchemeTask { }

@end

TEST(WebKit, WKNavigationResponseJSONMIMEType)
{
    RetainPtr schemeHandler = adoptNS([[WKNavigationResponseTestSchemeHandler alloc] init]);
    RetainPtr configuration = adoptNS([[WKWebViewConfiguration alloc] init]);
    [configuration setURLSchemeHandler:schemeHandler.get() forURLScheme:@"test"];
    RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:CGRectMake(0, 0, 800, 600) configuration:configuration.get()]);
    RetainPtr navigationDelegate = adoptNS([[WKNavigationResponseTestNavigationDelegate alloc] init]);
    webView.get().navigationDelegate = navigationDelegate.get();

    schemeHandler.get().mimeType = @"application/json";
    navigationDelegate.get().expectation = YES;

    NSURL *testURL = [NSURL URLWithString:@"test:///json-response"];
    navigationDelegate.get().inProgressNavigation = [webView loadRequest:[NSURLRequest requestWithURL:testURL]];
    [navigationDelegate waitForDidCommitNavigation];
}

TEST(WebKit, WKNavigationResponseJSONMIMEType2)
{
    RetainPtr schemeHandler = adoptNS([[WKNavigationResponseTestSchemeHandler alloc] init]);
    RetainPtr configuration = adoptNS([[WKWebViewConfiguration alloc] init]);
    [configuration setURLSchemeHandler:schemeHandler.get() forURLScheme:@"test"];
    RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:CGRectMake(0, 0, 800, 600) configuration:configuration.get()]);
    RetainPtr navigationDelegate = adoptNS([[WKNavigationResponseTestNavigationDelegate alloc] init]);
    webView.get().navigationDelegate = navigationDelegate.get();

    schemeHandler.get().mimeType = @"application/vnd.api+json";
    navigationDelegate.get().expectation = YES;

    NSURL *testURL = [NSURL URLWithString:@"test:///json-response"];
    navigationDelegate.get().inProgressNavigation = [webView loadRequest:[NSURLRequest requestWithURL:testURL]];
    [navigationDelegate waitForDidCommitNavigation];
}

TEST(WebKit, WKNavigationResponseUnknownMIMEType)
{
    RetainPtr schemeHandler = adoptNS([[WKNavigationResponseTestSchemeHandler alloc] init]);
    RetainPtr configuration = adoptNS([[WKWebViewConfiguration alloc] init]);
    [configuration setURLSchemeHandler:schemeHandler.get() forURLScheme:@"test"];
    RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:CGRectMake(0, 0, 800, 600) configuration:configuration.get()]);
    RetainPtr navigationDelegate = adoptNS([[WKNavigationResponseTestNavigationDelegate alloc] init]);
    webView.get().navigationDelegate = navigationDelegate.get();

    schemeHandler.get().mimeType = @"garbage/json";
    navigationDelegate.get().expectation = NO;

    NSURL *testURL = [NSURL URLWithString:@"test:///json-response"];
    navigationDelegate.get().inProgressNavigation = [webView loadRequest:[NSURLRequest requestWithURL:testURL]];
    [navigationDelegate waitForDidCommitNavigation];
}

static void testModelNavigationResponse(BOOL modelDocumentEnabled)
{
    RetainPtr schemeHandler = adoptNS([[WKNavigationResponseTestSchemeHandler alloc] init]);
    RetainPtr configuration = adoptNS([[WKWebViewConfiguration alloc] init]);
    [configuration setURLSchemeHandler:schemeHandler.get() forURLScheme:@"test"];
    [configuration preferences]._modelDocumentEnabled = modelDocumentEnabled;
    RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:CGRectMake(0, 0, 800, 600) configuration:configuration.get()]);
    RetainPtr navigationDelegate = adoptNS([[WKNavigationResponseTestNavigationDelegate alloc] init]);
    [webView setNavigationDelegate:navigationDelegate.get()];

    [schemeHandler setMimeType:@"model/vnd.usdz+zip"];
    [navigationDelegate setExpectation:modelDocumentEnabled];

    [navigationDelegate setInProgressNavigation:[webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"test:///model"]]]];
    [navigationDelegate waitForDidCommitNavigation];
}

TEST(WebKit, WKNavigationResponseModelMIMEType)
{
    testModelNavigationResponse(YES);
}

TEST(WebKit, WKNavigationResponseModelMIMETypeWithModelDocumentsDisabled)
{
    testModelNavigationResponse(NO);
}

TEST(WebKit, WKNavigationResponsePDFType)
{
    RetainPtr schemeHandler = adoptNS([[WKNavigationResponseTestSchemeHandler alloc] init]);
#if ENABLE(LEGACY_PDFKIT_PLUGIN)
    RetainPtr configuration = adoptNS([[WKWebViewConfiguration alloc] init]);
#else
    RetainPtr configuration = TestWebKitAPI::configurationForWebViewTestingUnifiedPDF();
#endif
    [configuration setURLSchemeHandler:schemeHandler.get() forURLScheme:@"test"];
    RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:CGRectMake(0, 0, 800, 600) configuration:configuration.get()]);
    RetainPtr navigationDelegate = adoptNS([[WKNavigationResponseTestNavigationDelegate alloc] init]);
    [webView setNavigationDelegate:navigationDelegate.get()];

    [[[webView configuration] processPool] _addSupportedPlugin: @"" named: @"com.apple.webkit.builtinpdfplugin" withMimeTypes: [NSSet setWithArray: @[ @"application/pdf" ]] withExtensions: [NSSet setWithArray: @[ ]]];

    [schemeHandler setMimeType:@"application/pdf"];
    [navigationDelegate setExpectation:YES];

    NSURL *testURL = [NSURL URLWithString:@"test:///pdf-response"];
    navigationDelegate.get().inProgressNavigation = [webView loadRequest:[NSURLRequest requestWithURL:testURL]];
    [navigationDelegate waitForDidCommitNavigation];
}

@interface NavigationResponseTestDelegate : NSObject <WKNavigationDelegate>

@property (nonatomic, readonly) WKNavigationResponse *navigationResponse;
@property (nonatomic) WKNavigationResponsePolicy navigationPolicy;

@end

@implementation NavigationResponseTestDelegate {
    RetainPtr<WKNavigationResponse> _navigationResponse;
    bool _hasReceivedResponseCallback;
    bool _hasReceivedNavigationFinishedCallback;
}

- (WKNavigationResponse *)navigationResponse
{
    return _navigationResponse.get();
}

- (void)waitForNavigationResponseCallback
{
    _hasReceivedResponseCallback = false;
    TestWebKitAPI::Util::run(&_hasReceivedResponseCallback);
}

- (void)waitForNavigationFinishedCallback
{
    _hasReceivedNavigationFinishedCallback = false;
    TestWebKitAPI::Util::run(&_hasReceivedNavigationFinishedCallback);
}

- (void)webView:(WKWebView *)webView decidePolicyForNavigationAction:(WKNavigationAction *)navigationAction decisionHandler:(void (^)(WKNavigationActionPolicy))decisionHandler
{
    decisionHandler(WKNavigationActionPolicyAllow);
}

- (void)webView:(WKWebView *)webView didFinishNavigation:(WKNavigation *)navigation
{
    _hasReceivedNavigationFinishedCallback = true;
}

- (void)webView:(WKWebView *)webView decidePolicyForNavigationResponse:(WKNavigationResponse *)navigationResponse decisionHandler:(void (^)(WKNavigationResponsePolicy))decisionHandler
{
    decisionHandler(WKNavigationResponsePolicyAllow);
    _navigationResponse = navigationResponse;
    _hasReceivedResponseCallback = true;
}

@end

TEST(WebKit, WKNavigationResponseDownloadAttribute)
{
    auto getDownloadResponse = [] (RetainPtr<NSString> body) -> RetainPtr<WKNavigationResponse> {
        using namespace TestWebKitAPI;
        HTTPServer server({
            { "/"_s, { String(body.get()) } },
            { "/fromHref.txt"_s, { { { "Content-Disposition"_s, "attachment; filename=fromHeader.txt;"_s } }, "Hello!"_s } },
        });
        RetainPtr delegate = adoptNS([NavigationResponseTestDelegate new]);
        RetainPtr webView = adoptNS([WKWebView new]);
        [webView setNavigationDelegate:delegate.get()];

        [webView loadRequest:server.request()];
        [delegate waitForNavigationFinishedCallback];

        [webView evaluateJavaScript:@"document.getElementById('link').click();" completionHandler:nil];
        [delegate waitForNavigationResponseCallback];
        EXPECT_STREQ([delegate navigationResponse].response.suggestedFilename.UTF8String, "fromHeader.txt");
        return [delegate navigationResponse];
    };
    auto shouldBeFromDownloadAttribute = getDownloadResponse(@"<a id='link' href='/fromHref.txt' download='fromDownloadAttribute.txt'>Click Me!</a>");
    auto shouldBeNull = getDownloadResponse(@"<a id='link' href='/fromHref.txt'>Click Me!</a>");
    auto shouldBeEmpty = getDownloadResponse(@"<a id='link' href='/fromHref.txt' download=''>Click Me!</a>");
    
    EXPECT_STREQ([shouldBeFromDownloadAttribute _downloadAttribute].UTF8String, "fromDownloadAttribute.txt");
    EXPECT_STREQ([shouldBeEmpty _downloadAttribute].UTF8String, "");
    EXPECT_NOT_NULL([shouldBeEmpty _downloadAttribute]);
    EXPECT_NULL([shouldBeNull _downloadAttribute]);
}

#if WK_HAVE_C_SPI
TEST(WebKit, SkipDecidePolicyForResponse)
{
    TestWebKitAPI::HTTPServer server({
        { "/1"_s, { { { "Content-Type"_s, "text/HTML"_s } }, "hi"_s } },
        { "/2"_s, { { { "Content-Type"_s, "text/plain"_s } }, "hi"_s } },
        { "/3"_s, { "hi"_s } },
        { "/4"_s, { 404, { { "Content-Type"_s, "text/HTML"_s } }, "hi"_s } },
        { "/5"_s, { 503, { { "Content-Type"_s, "text/HTML"_s } }, "hi"_s } },
        { "/6"_s, { { { "Content-Type"_s, "text/html"_s }, { "Content-Disposition"_s, "attachment ; other stuff"_s } }, "hi"_s } },
        { "/7"_s, { { { "Content-Type"_s, "text/html"_s }, { "Content-Security-Policy"_s, "sandbox allow-scripts"_s } }, "hi"_s } },
    });

    WKWebViewConfiguration *configuration = [WKWebViewConfiguration _test_configurationWithTestPlugInClassName:@"SkipDecidePolicyForResponsePlugIn"];
    configuration.preferences.fraudulentWebsiteWarningEnabled = NO;
    RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:CGRectZero configuration:configuration]);
    RetainPtr delegate = adoptNS([TestNavigationDelegate new]);
    __block bool responseDelegateCalled { false };
    delegate.get().decidePolicyForNavigationResponse = ^(WKNavigationResponse *, void (^completionHandler)(WKNavigationResponsePolicy)) {
        responseDelegateCalled = true;
        completionHandler(WKNavigationResponsePolicyAllow);
    };
    webView.get().navigationDelegate = delegate.get();

    [webView loadRequest:server.request("/1"_s)];
    [delegate waitForDidFinishNavigation];
    EXPECT_FALSE(responseDelegateCalled);

    [webView loadRequest:[NSURLRequest requestWithURL:[NSBundle.test_resourcesBundle URLForResource:@"simple" withExtension:@"html"]]];
    [delegate waitForDidFinishNavigation];
    EXPECT_TRUE(std::exchange(responseDelegateCalled, false));

    for (auto& path : Vector { "/2"_s, "/3"_s, "/4"_s, "/5"_s, "/6"_s, "/7"_s }) {
        [webView loadRequest:server.request(path)];
        [delegate waitForDidFinishNavigation];
        EXPECT_TRUE(std::exchange(responseDelegateCalled, false));
    }
}
#endif

#if WK_HAVE_C_SPI
TEST(WebKit, SkipDecidePolicyForResponseForOpaqueOriginSubframe)
{
    TestWebKitAPI::HTTPServer server({
        { "/main"_s, { { { "Content-Type"_s, "text/html"_s } }, "<iframe src='data:text/html,hi'></iframe>"_s } },
    });

    WKWebViewConfiguration *configuration = [WKWebViewConfiguration _test_configurationWithTestPlugInClassName:@"SkipDecidePolicyForResponsePlugIn"];
    configuration.preferences.fraudulentWebsiteWarningEnabled = NO;
    RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:CGRectZero configuration:configuration]);
    RetainPtr delegate = adoptNS([TestNavigationDelegate new]);
    __block unsigned responseDelegateCalls { 0 };
    delegate.get().decidePolicyForNavigationResponse = ^(WKNavigationResponse *, void (^completionHandler)(WKNavigationResponsePolicy)) {
        ++responseDelegateCalls;
        completionHandler(WKNavigationResponsePolicyAllow);
    };
    webView.get().navigationDelegate = delegate.get();

    [webView loadRequest:server.request("/main"_s)];
    [delegate waitForDidFinishNavigation];
    EXPECT_EQ(responseDelegateCalls, 0u);
}
#endif

#if WK_HAVE_C_SPI
TEST(WebKit, SkipDecidePolicyForResponseForSandboxedSubframe)
{
    TestWebKitAPI::HTTPServer server({
        { "/main"_s, { { { "Content-Type"_s, "text/html"_s } }, "<iframe sandbox='allow-scripts' src='/frame'></iframe>"_s } },
        { "/frame"_s, { { { "Content-Type"_s, "text/html"_s } }, "hi"_s } },
    });

    WKWebViewConfiguration *configuration = [WKWebViewConfiguration _test_configurationWithTestPlugInClassName:@"SkipDecidePolicyForResponsePlugIn"];
    configuration.preferences.fraudulentWebsiteWarningEnabled = NO;
    RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:CGRectZero configuration:configuration]);
    RetainPtr delegate = adoptNS([TestNavigationDelegate new]);
    __block unsigned responseDelegateCalls { 0 };
    delegate.get().decidePolicyForNavigationResponse = ^(WKNavigationResponse *, void (^completionHandler)(WKNavigationResponsePolicy)) {
        ++responseDelegateCalls;
        completionHandler(WKNavigationResponsePolicyAllow);
    };
    webView.get().navigationDelegate = delegate.get();

    [webView loadRequest:server.request("/main"_s)];
    [delegate waitForDidFinishNavigation];
    EXPECT_EQ(responseDelegateCalls, 1u);
}
#endif
