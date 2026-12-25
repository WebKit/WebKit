/*
 * Copyright (C) 2022-2026 Apple Inc. All rights reserved.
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
#import "FrameTreeChecks.h"
#import "Helpers/PlatformUtilities.h"
#import "Helpers/TestNotificationProvider.h"
#import "Helpers/Utilities.h"
#import "Helpers/cocoa/ContentRuleListTestUtilities.h"
#import "Helpers/cocoa/DragAndDropSimulator.h"
#import "Helpers/cocoa/FindInPageUtilities.h"
#import "Helpers/cocoa/HTTPServer.h"
#import "Helpers/cocoa/HTTPServer/TestCertificates.h"
#import "Helpers/cocoa/NSItemProviderAdditions.h"
#import "Helpers/cocoa/PDFTestHelpers.h"
#import "Helpers/cocoa/PrintingTestUtilities.h"
#import "Helpers/cocoa/ProcessTerminationTestUtilities.h"
#import "Helpers/cocoa/SiteIsolationTestUtilities.h"
#import "Helpers/cocoa/TestCocoa.h"
#import "Helpers/cocoa/TestDownloadDelegate.h"
#import "Helpers/cocoa/TestNavigationDelegate.h"
#import "Helpers/cocoa/TestPDFDocument.h"
#import "Helpers/cocoa/TestScriptMessageHandler.h"
#import "Helpers/cocoa/TestUIDelegate.h"
#import "Helpers/cocoa/TestWKWebView.h"
#import "Helpers/cocoa/UserMediaCaptureUIDelegate.h"
#import "Helpers/cocoa/WKWebViewConfigurationExtras.h"
#import "InstanceMethodSwizzler.h"
#import "TestInputDelegate.h"
#import "TestURLSchemeHandler.h"
#import "WKPrinting.h"
#import "WKWebViewFindStringFindDelegate.h"
#import <ImageIO/ImageIO.h>
#import <UniformTypeIdentifiers/UniformTypeIdentifiers.h>
#import <WebCore/IntRect.h>
#import <WebCore/SQLiteDatabase.h>
#import <WebCore/SQLiteStatement.h>
#import <WebKit/WKBackForwardListPrivate.h>
#import <WebKit/WKContentWorldPrivate.h>
#import <WebKit/WKFrameInfoPrivate.h>
#import <WebKit/WKMediaKeySystemPermissionCallback.h>
#import <WebKit/WKNavigationActionPrivate.h>
#import <WebKit/WKNavigationDelegatePrivate.h>
#import <WebKit/WKNavigationPrivate.h>
#import <WebKit/WKNavigationPrivateForTesting.h>
#import <WebKit/WKNavigationResponsePrivate.h>
#import <WebKit/WKPage.h>
#import <WebKit/WKPreferencesPrivate.h>
#import <WebKit/WKProcessPoolPrivate.h>
#import <WebKit/WKURLSchemeTaskPrivate.h>
#import <WebKit/WKUserContentControllerPrivate.h>
#import <WebKit/WKWebViewConfigurationPrivate.h>
#import <WebKit/WKWebViewPrivate.h>
#import <WebKit/WKWebViewPrivateForTesting.h>
#import <WebKit/WKWebpagePreferencesPrivate.h>
#import <WebKit/WKWebsiteDataRecordPrivate.h>
#import <WebKit/WKWebsiteDataStorePrivate.h>
#import <WebKit/_WKArchiveConfiguration.h>
#import <WebKit/_WKAutomationSession.h>
#import <WebKit/_WKAutomationSessionConfiguration.h>
#import <WebKit/_WKAutomationSessionDelegate.h>
#import <WebKit/_WKAutomationSessionPrivateForTesting.h>
#import <WebKit/_WKContentWorldConfiguration.h>
#import <WebKit/_WKDiagnosticLoggingDelegate.h>
#import <WebKit/_WKFeature.h>
#import <WebKit/_WKFrameTreeNode.h>
#import <WebKit/_WKJSHandle.h>
#import <WebKit/_WKProcessPoolConfiguration.h>
#import <WebKit/_WKSessionState.h>
#import <WebKit/_WKTextManipulationConfiguration.h>
#import <WebKit/_WKTextManipulationDelegate.h>
#import <WebKit/_WKTextManipulationItem.h>
#import <WebKit/_WKTextManipulationToken.h>
#import <WebKit/_WKUserInitiatedAction.h>
#import <WebKit/_WKUserStyleSheet.h>
#import <WebKit/_WKVisitedLinkStore.h>
#import <WebKit/_WKWebsiteDataStoreConfiguration.h>
#import <wtf/BlockPtr.h>
#import <wtf/HashSet.h>
#import <wtf/RetainPtr.h>
#import <wtf/RunLoop.h>
#import <wtf/StdLibExtras.h>
#import <wtf/cocoa/TypeCastsCocoa.h>
#import <wtf/text/MakeString.h>
#if PLATFORM(MAC)
#import "Helpers/mac/LocalEventMonitorSwizzler.h"
#endif
#if PLATFORM(IOS_FAMILY)
#import "UIKitSPIForTesting.h"
#import <CoreLocation/CLLocation.h>
#import <MobileCoreServices/MobileCoreServices.h>
#import <WebCore/DOMPasteAccess.h>
#import <WebCore/FrameIdentifier.h>
#import <WebKit/_WKActivatedElementInfo.h>
#import <WebKit/_WKGeolocationCoreLocationProvider.h>
#import <WebKit/_WKGeolocationPosition.h>
#endif
#if PLATFORM(MAC)
#import "Helpers/mac/AppKitSPI.h"
#import <pal/spi/mac/NSApplicationSPI.h>
#import <pal/spi/mac/NSSpellCheckerSPI.h>
#endif
#if ENABLE(IMAGE_ANALYSIS)
#import "Helpers/cocoa/ImageAnalysisTestingUtilities.h"
#endif

@interface TestObserver : NSObject

@property (nonatomic, copy) void (^observeValueForKeyPath)(NSString *, id);

@end

@implementation TestObserver

- (void)observeValueForKeyPath:(NSString *)keyPath ofObject:(id)object change:(NSDictionary *)change context:(void *)context
{
    _observeValueForKeyPath(keyPath, object);
}

@end

@interface TrackingURLSchemeHandler : NSObject <WKURLSchemeHandler>
@property (nonatomic, copy) void (^startURLSchemeTaskHandler)(TrackingURLSchemeHandler *, id<WKURLSchemeTask>);
- (BOOL)deliveredSameTaskTwice;
- (BOOL)raisedException;
- (NSUInteger)stopCountForURLPathPrefix:(NSString *)prefix;
- (void)park:(id<WKURLSchemeTask>)task;
- (NSUInteger)parkedCountForURLPathPrefix:(NSString *)prefix;
- (void)respond:(id<WKURLSchemeTask>)task text:(const char *)text mimeType:(NSString *)mimeType;
- (void)respondToParkedTasksWithURLPathPrefix:(NSString *)prefix text:(const char *)text;
@end

@implementation TrackingURLSchemeHandler {
    BlockPtr<void(TrackingURLSchemeHandler *, id<WKURLSchemeTask>)> _startURLSchemeTaskHandler;
    RetainPtr<NSMutableArray> _liveTasks;
    RetainPtr<NSMutableArray> _parkedTasks;
    RetainPtr<NSMutableArray<NSString *>> _stoppedURLStrings;
    BOOL _deliveredSameTaskTwice;
    BOOL _raisedException;
}

- (instancetype)init
{
    if (!(self = [super init]))
        return nil;
    _liveTasks = adoptNS([NSMutableArray new]);
    _parkedTasks = adoptNS([NSMutableArray new]);
    _stoppedURLStrings = adoptNS([NSMutableArray new]);
    return self;
}

- (void)setStartURLSchemeTaskHandler:(void (^)(TrackingURLSchemeHandler *, id<WKURLSchemeTask>))block
{
    _startURLSchemeTaskHandler = makeBlockPtr(block);
}

- (void (^)(TrackingURLSchemeHandler *, id<WKURLSchemeTask>))startURLSchemeTaskHandler
{
    return _startURLSchemeTaskHandler.get();
}

- (void)webView:(WKWebView *)webView startURLSchemeTask:(id<WKURLSchemeTask>)task
{
    if ([_liveTasks indexOfObjectIdenticalTo:task] != NSNotFound) {
        _deliveredSameTaskTwice = YES;
        return;
    }
    [_liveTasks addObject:task];

    if (_startURLSchemeTaskHandler)
        _startURLSchemeTaskHandler(self, task);
}

- (void)webView:(WKWebView *)webView stopURLSchemeTask:(id<WKURLSchemeTask>)task
{
    [_stoppedURLStrings addObject:task.request.URL.absoluteString];
    [_liveTasks removeObjectIdenticalTo:task];
    [_parkedTasks removeObjectIdenticalTo:task];
}

- (BOOL)deliveredSameTaskTwice
{
    return _deliveredSameTaskTwice;
}

- (BOOL)raisedException
{
    return _raisedException;
}

- (NSUInteger)stopCountForURLPathPrefix:(NSString *)prefix
{
    NSUInteger count = 0;
    for (NSString *urlString in _stoppedURLStrings.get()) {
        if ([[NSURL URLWithString:urlString].path hasPrefix:prefix])
            ++count;
    }
    return count;
}

- (void)park:(id<WKURLSchemeTask>)task
{
    [_parkedTasks addObject:task];
}

- (NSUInteger)parkedCountForURLPathPrefix:(NSString *)prefix
{
    NSUInteger count = 0;
    for (id<WKURLSchemeTask> task in _parkedTasks.get()) {
        if ([task.request.URL.path hasPrefix:prefix])
            ++count;
    }
    return count;
}

- (void)respond:(id<WKURLSchemeTask>)task text:(const char *)text mimeType:(NSString *)mimeType
{
    RetainPtr data = [NSData dataWithBytes:text length:strlen(text)];
    RetainPtr response = adoptNS([[NSURLResponse alloc] initWithURL:task.request.URL MIMEType:mimeType expectedContentLength:[data length] textEncodingName:nil]);
    @try {
        [task didReceiveResponse:response.get()];
        [task didReceiveData:data.get()];
        [task didFinish];
    } @catch (NSException *exception) {
        _raisedException = YES;
    }
    [_liveTasks removeObjectIdenticalTo:task];
    [_parkedTasks removeObjectIdenticalTo:task];
}

- (void)respondToParkedTasksWithURLPathPrefix:(NSString *)prefix text:(const char *)text
{
    RetainPtr<NSArray> tasks = [NSArray arrayWithArray:_parkedTasks.get()];
    for (id<WKURLSchemeTask> task in tasks.get()) {
        if ([task.request.URL.path hasPrefix:prefix])
            [self respond:task text:text mimeType:@"text/plain"];
    }
}

@end

// Unlike -_test_waitForAlert, this waits with a bound, so a wedged load fails the test instead of hanging it.
@interface BoundedAlertRecorder : NSObject <WKUIDelegate>
- (NSString *)waitForAlert;
@end

@implementation BoundedAlertRecorder {
    RetainPtr<NSString> _message;
}

- (void)webView:(WKWebView *)webView runJavaScriptAlertPanelWithMessage:(NSString *)message initiatedByFrame:(WKFrameInfo *)frame completionHandler:(void (^)(void))completionHandler
{
    _message = message;
    completionHandler();
}

- (NSString *)waitForAlert
{
    EXPECT_TRUE(TestWebKitAPI::Util::waitFor([&] {
        return !!_message;
    }));
    return _message.get();
}

@end

namespace TestWebKitAPI {

TEST(SiteIsolation, LoadingCallbacksAndPostMessage)
{
    auto exampleHTML = "<script>"
    "    window.addEventListener('message', (event) => {"
    "        alert('parent frame received ' + event.data)"
    "    }, false);"
    "    onload = () => {"
    "        document.getElementById('webkit_frame').contentWindow.postMessage('ping', '*');"
    "    }"
    "</script>"
    "<iframe id='webkit_frame' src='https://webkit.org/webkit'></iframe>"_s;

    auto webkitHTML = "<script>"
    "    window.addEventListener('message', (event) => {"
    "        parent.window.postMessage(event.data + 'pong', { 'targetOrigin' : '*' });"
    "    }, false)"
    "</script>"_s;

    bool finishedLoading { false };
    size_t framesCommitted { 0 };
    HTTPServer server(HTTPServer::UseCoroutines::Yes, [&](Connection connection) -> ConnectionTask {
        while (1) {
            auto request = co_await connection.awaitableReceiveHTTPRequest();
            auto path = HTTPServer::parsePath(request);
            if (path == "/example"_s) {
                co_await connection.awaitableSend(HTTPResponse(exampleHTML).serialize());
                continue;
            }
            if (path == "/webkit"_s) {
                size_t contentLength = 2000000 + webkitHTML.length();
                co_await connection.awaitableSend(makeString("HTTP/1.1 200 OK\r\nContent-Length: "_s, contentLength, "\r\n\r\n"_s));

                co_await connection.awaitableSend(webkitHTML);
                co_await connection.awaitableSend(Vector<uint8_t>(FillWith { }, 1000000, ' '));

                while (framesCommitted < 2)
                    Util::spinRunLoop();
                Util::runFor(Seconds(0.5));
                EXPECT_EQ(framesCommitted, 2u);

                EXPECT_FALSE(finishedLoading);
                co_await connection.awaitableSend(Vector<uint8_t>(FillWith { }, 1000000, ' '));
                continue;
            }
            EXPECT_FALSE(true);
        }
    }, HTTPServer::Protocol::HttpsProxy);
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server);

    navigationDelegate.get().didCommitLoadWithRequestInFrame = makeBlockPtr([&](WKWebView *, NSURLRequest *, WKFrameInfo *frameInfo) {
        NSString *url = frameInfo.request.URL.absoluteString;
        switch (++framesCommitted) {
        case 1:
            EXPECT_WK_STREQ(url, "https://example.com/example");
            EXPECT_TRUE(frameInfo.isMainFrame);
            break;
        case 2:
            EXPECT_WK_STREQ(url, "https://webkit.org/webkit");
            EXPECT_FALSE(frameInfo.isMainFrame);
            break;
        default:
            EXPECT_FALSE(true);
            break;
        }
    }).get();
    navigationDelegate.get().didFinishNavigation = makeBlockPtr([&](WKWebView *, WKNavigation *navigation) {
        if (navigation._request) {
            EXPECT_WK_STREQ(navigation._request.URL.absoluteString, "https://example.com/example");
            finishedLoading = true;
        }
    }).get();

    __block RetainPtr<NSString> alert;
    RetainPtr uiDelegate = adoptNS([TestUIDelegate new]);
    uiDelegate.get().runJavaScriptAlertPanelWithMessage = ^(WKWebView *, NSString *message, WKFrameInfo *, void (^completionHandler)(void)) {
        alert = message;
        completionHandler();
    };

    webView.get().UIDelegate = uiDelegate.get();
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    Util::run(&finishedLoading);

    while (!alert)
        Util::spinRunLoop();
    EXPECT_WK_STREQ(alert.get(), "parent frame received pingpong");

    checkFrameTreesInProcesses(webView.get(), {
        { "https://example.com"_s,
            { { RemoteFrame } }
        }, { RemoteFrame,
            { { "https://webkit.org"_s } }
        },
    });
}

TEST(SiteIsolation, SelfReferenceLimitAppliesToAncestorsInOtherProcesses)
{
    // Each page embeds the other site's page, so the frame tree alternates example.com > webkit.org > example.com > webkit.org.
    // Only one level of self-reference is allowed, so the webkit.org frame at depth 3 must not be able to load the example.com page a third time.
    auto pageHTML = [](ASCIILiteral otherPage) {
        return makeString("<!DOCTYPE html><body><script>"
            "const depth = parseInt(location.hash.substring(1)) || 0;"
            "if (window == top) {"
            "    window.messages = [];"
            "    addEventListener('message', (event) => window.messages.push(event.data));"
            "}"
            "top.postMessage('loaded depth ' + depth, '*');"
            "if (depth <= 3) {"
            "    const iframe = document.createElement('iframe');"
            "    iframe.src = '"_s, otherPage, "#' + (depth + 1);"
            "    document.body.appendChild(iframe);"
            "    if (depth == 3)"
            "        top.postMessage('created iframe at depth 3', '*');"
            "}"
            "</script></body>"_s);
    };

    HTTPServer server({
        { "/example"_s, { pageHTML("https://webkit.org/webkit"_s) } },
        { "/webkit"_s, { pageHTML("https://example.com/example"_s) } },
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server);
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    [navigationDelegate waitForDidFinishNavigation];

    auto messages = [&] {
        return [webView stringByEvaluatingJavaScript:@"window.messages.join(',')"];
    };
    EXPECT_TRUE(Util::waitFor([&] {
        return [messages() containsString:@"loaded depth 3"] && [messages() containsString:@"created iframe at depth 3"];
    }));
    EXPECT_FALSE(Util::waitFor([&] {
        return [messages() containsString:@"loaded depth 4"];
    }, 20));
}

TEST(SiteIsolation, CancelNavigationResponseCleansUpProvisionalFrame)
{
    HTTPServer server({
        { "/main"_s, { "hi"_s } },
        { "/iframe1"_s, { "<script>alert('loaded iframe1')</script>"_s } },
        { "/iframe2"_s, { "shouldn't actually load"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server);
    webView.get().navigationDelegate = navigationDelegate.get();
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/main"]]];
    [navigationDelegate waitForDidFinishNavigation];

    [webView evaluateJavaScript:
        @"var iframe1 = document.createElement('iframe');"
        "document.body.appendChild(iframe1);"
        "iframe1.src = 'https://apple.com/iframe1';"
    completionHandler:nil];
    EXPECT_WK_STREQ([webView _test_waitForAlert], "loaded iframe1");

    __block uint32_t failureCount = 0;
    navigationDelegate.get().didFailProvisionalLoadInSubframeWithError = ^(WKWebView* webView, WKFrameInfo* frame, NSError* error) {
        EXPECT_WK_STREQ(error.domain, WebKitErrorDomain);
        EXPECT_EQ(error.code, WebKitErrorFrameLoadInterruptedByPolicyChange);
        failureCount++;
    };

    navigationDelegate.get().decidePolicyForNavigationResponse = ^(WKNavigationResponse* navigationResponse, void (^completionHandler)(WKNavigationResponsePolicy)) {
        completionHandler(WKNavigationResponsePolicyCancel);
    };

    [webView evaluateJavaScript:
        @"var iframe2 = document.createElement('iframe');"
        "document.body.appendChild(iframe2);"
        "iframe2.src = 'https://apple.com/iframe2';"
    completionHandler:nil];

    EXPECT_TRUE(TestWebKitAPI::Util::waitFor(
        ^{ return failureCount == 1; }
    ));

    // Make sure second navigation doesn't assert in WebFrame::createProvisionalFrame()
    [webView evaluateJavaScript:@"iframe2.src = 'https://apple.com/iframe2';" completionHandler:nil];

    EXPECT_TRUE(TestWebKitAPI::Util::waitFor(
        ^{ return failureCount == 2; }
    ));
}

TEST(SiteIsolation, CancelNavigationActionCleansUpProvisionalFrame)
{
    HTTPServer server({
        { "/main"_s, { "hi"_s } },
        { "/iframe1"_s, { "<script>alert('loaded iframe1')</script>"_s } },
        { "/iframe2"_s, { 302, { { "Location"_s, "https://example.org/redirected"_s } }, "redirecting..."_s } },
        { "/redirected"_s, { "this should not be loaded"_s } },
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server);

    webView.get().navigationDelegate = navigationDelegate.get();
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/main"]]];
    [navigationDelegate waitForDidFinishNavigation];

    [webView evaluateJavaScript:
        @"var iframe1 = document.createElement('iframe');"
        "document.body.appendChild(iframe1);"
        "iframe1.src = 'https://apple.com/iframe1';"
    completionHandler:nil];
    EXPECT_WK_STREQ([webView _test_waitForAlert], "loaded iframe1");

    __block uint32_t failureCount = 0;
    navigationDelegate.get().didFailProvisionalLoadInSubframeWithError = ^(WKWebView* webView, WKFrameInfo* frame, NSError* error) {
        EXPECT_WK_STREQ(error.domain, WebKitErrorDomain);
        EXPECT_EQ(error.code, WebKitErrorFrameLoadInterruptedByPolicyChange);
        failureCount++;
    };

    navigationDelegate.get().decidePolicyForNavigationAction = ^(WKNavigationAction* action, void (^completionHandler)(WKNavigationActionPolicy)) {
        if ([action.request.URL.absoluteString containsString:@"/redirected"])
            completionHandler(WKNavigationActionPolicyCancel);
        else
            completionHandler(WKNavigationActionPolicyAllow);
    };

    [webView evaluateJavaScript:
        @"var iframe2 = document.createElement('iframe');"
        "document.body.appendChild(iframe2);"
        "iframe2.src = 'https://apple.com/iframe2';"
    completionHandler:nil];

    EXPECT_TRUE(TestWebKitAPI::Util::waitFor(
        ^{ return failureCount == 1; }
    ));

    // Make sure second navigation doesn't assert in WebFrame::createProvisionalFrame()
    [webView evaluateJavaScript:@"iframe2.src = 'https://apple.com/iframe2';" completionHandler:nil];

    EXPECT_TRUE(TestWebKitAPI::Util::waitFor(
        ^{ return failureCount == 2; }
    ));
}

TEST(SiteIsolation, BasicPostMessageWindowOpen)
{
    auto exampleHTML = "<script>"
    "    window.addEventListener('message', (event) => {"
    "        w.postMessage('pong', '*');"
    "    }, false);"
    "</script>"_s;

    auto webkitHTML = "<script>"
    "    window.addEventListener('message', (event) => {"
    "        alert('opened page received ' + event.data);"
    "    }, false);"
    "</script>"_s;

    __block bool openerFinishedLoading { false };
    __block bool openedFinishedLoading { false };
    HTTPServer server({
        { "/example"_s, { exampleHTML } },
        { "/webkit"_s, { webkitHTML } }
    }, HTTPServer::Protocol::HttpsProxy);

    __block RetainPtr<WKWebView> openerWebView;
    __block RetainPtr<WKWebView> openedWebView;

    RetainPtr openerNavigationDelegate = adoptNS([TestNavigationDelegate new]);
    [openerNavigationDelegate allowAnyTLSCertificate];
    openerNavigationDelegate.get().didFinishNavigation = ^(WKWebView *opener, WKNavigation *navigation) {
        EXPECT_WK_STREQ(navigation._request.URL.absoluteString, "https://example.com/example");
        checkFrameTreesInProcesses(opener, { { "https://example.com"_s } });
        openerFinishedLoading = true;
    };

    __block RetainPtr openedNavigationDelegate = adoptNS([TestNavigationDelegate new]);
    [openedNavigationDelegate allowAnyTLSCertificate];
    openedNavigationDelegate.get().didFinishNavigation = ^(WKWebView *, WKNavigation *navigation) {
        EXPECT_WK_STREQ(navigation._request.URL.absoluteString, "https://webkit.org/webkit");
        checkFrameTreesInProcesses(openerWebView.get(), { { "https://example.com"_s }, { RemoteFrame } });
        checkFrameTreesInProcesses(openedWebView.get(), { { "https://webkit.org"_s }, { RemoteFrame } });
        auto openerFrames = frameTrees(openerWebView.get());
        auto openedFrames = frameTrees(openedWebView.get());
        EXPECT_NE([openerWebView _webProcessIdentifier], [openedWebView _webProcessIdentifier]);
        EXPECT_EQ(findFramePID(openerFrames.get(), FrameType::Remote), [openedWebView _webProcessIdentifier]);
        EXPECT_EQ(findFramePID(openedFrames.get(), FrameType::Remote), [openerWebView _webProcessIdentifier]);
        openedFinishedLoading = true;
    };
    openedNavigationDelegate.get().decidePolicyForNavigationResponse = ^(WKNavigationResponse *, void (^completionHandler)(WKNavigationResponsePolicy)) {
        auto openerFrames = frameTrees(openerWebView.get());
        checkFrameTreesInProcesses(openerFrames.get(), { { "https://example.com"_s }, { RemoteFrame } });
        checkFrameTreesInProcesses(openedWebView.get(), { { "https://example.com"_s } });
        EXPECT_EQ([openerWebView _webProcessIdentifier], [openedWebView _webProcessIdentifier]);
        EXPECT_NE([openedWebView _webProcessIdentifier], [openedWebView _provisionalWebProcessIdentifier]);
        EXPECT_EQ(findFramePID(openerFrames.get(), FrameType::Remote), [openedWebView _provisionalWebProcessIdentifier]);
        EXPECT_EQ(findFramePID(openerFrames.get(), FrameType::Local), [openerWebView _webProcessIdentifier]);
        completionHandler(WKNavigationResponsePolicyAllow);
    };

    auto configuration = server.httpsProxyConfiguration();
    enableSiteIsolation(configuration);

    __block RetainPtr<NSString> alert;
    RetainPtr uiDelegate = adoptNS([TestUIDelegate new]);
    uiDelegate.get().runJavaScriptAlertPanelWithMessage = ^(WKWebView *, NSString *message, WKFrameInfo *, void (^completionHandler)(void)) {
        alert = message;
        completionHandler();
    };

    uiDelegate.get().createWebViewWithConfiguration = ^(WKWebViewConfiguration *configuration, WKNavigationAction *action, WKWindowFeatures *windowFeatures) {
        openedWebView = adoptNS([[WKWebView alloc] initWithFrame:CGRectZero configuration:configuration]);
        openedWebView.get().UIDelegate = uiDelegate.get();
        openedWebView.get().navigationDelegate = openedNavigationDelegate.get();
        return openedWebView.get();
    };

    openerWebView = adoptNS([[WKWebView alloc] initWithFrame:CGRectZero configuration:configuration]);
    openerWebView.get().navigationDelegate = openerNavigationDelegate.get();
    openerWebView.get().UIDelegate = uiDelegate.get();
    openerWebView.get().configuration.preferences.javaScriptCanOpenWindowsAutomatically = YES;
    [openerWebView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    Util::run(&openerFinishedLoading);

    [openerWebView evaluateJavaScript:@"w = window.open('https://webkit.org/webkit')" completionHandler:nil];

    Util::run(&openedFinishedLoading);

    [openedWebView evaluateJavaScript:@"try { window.opener.postMessage('ping', '*'); } catch(e) { alert('error ' + e) }" completionHandler:nil];

    while (!alert)
        Util::spinRunLoop();
    EXPECT_WK_STREQ(alert.get(), "opened page received pong");
}

TEST(SiteIsolation, NavigationAfterWindowOpen)
{
    HTTPServer server({
        { "/example"_s, { "<script>w = window.open('https://webkit.org/webkit')</script>"_s } },
        { "/webkit"_s, { "hi"_s } },
        { "/example_opened_after_navigation"_s, { "hi"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [opener, opened] = openerAndOpenedViews(server);
    checkFrameTreesInProcesses(opener.webView.get(), { { "https://example.com"_s }, { RemoteFrame } });
    checkFrameTreesInProcesses(opened.webView.get(), { { RemoteFrame }, { "https://webkit.org"_s } });
    pid_t webKitPid = findFramePID(frameTrees(opener.webView.get()).get(), FrameType::Remote);

    [opened.webView evaluateJavaScript:@"window.location = 'https://example.com/example_opened_after_navigation'" completionHandler:nil];
    [opened.navigationDelegate waitForDidFinishNavigation];

    checkFrameTreesInProcesses(opener.webView.get(), { { "https://example.com"_s } });
    checkFrameTreesInProcesses(opened.webView.get(), { { "https://example.com"_s } });

    while (processStillRunning(webKitPid))
        Util::spinRunLoop();
}

TEST(SiteIsolation, ReloadFromOriginRefetchesCachedSubresourcesOfCrossOriginIframe)
{
    size_t mainFrameScriptRequests = 0;
    size_t iframeScriptRequests = 0;
    HTTPServer server(HTTPServer::UseCoroutines::Yes, [&](Connection connection) -> ConnectionTask {
        while (true) {
            auto request = co_await connection.awaitableReceiveHTTPRequest();
            auto path = HTTPServer::parsePath(request);
            if (path == "/example"_s) {
                co_await connection.awaitableSend(HTTPResponse("<script src='/main-frame-script.js'></script><iframe src='https://webkit.org/iframe'></iframe><script>if (!window.opener && !window.openedWindow) window.openedWindow = window.open('https://webkit.org/opened')</script>"_s).serialize());
                continue;
            }
            if (path == "/iframe"_s) {
                co_await connection.awaitableSend(HTTPResponse("<script src='/iframe-script.js'></script>"_s).serialize());
                continue;
            }
            if (path == "/opened"_s) {
                co_await connection.awaitableSend(HTTPResponse("opened"_s).serialize());
                continue;
            }
            if (path == "/main-frame-script.js"_s)
                ++mainFrameScriptRequests;
            else if (path == "/iframe-script.js"_s)
                ++iframeScriptRequests;
            co_await connection.awaitableSend(HTTPResponse({ { "Content-Type"_s, "text/javascript"_s }, { "Cache-Control"_s, "max-age=3600"_s } }, "window.scriptRan = true"_s).serialize());
        }
    }, HTTPServer::Protocol::HttpsProxy);

    // The popup keeps the process for webkit.org, and with it the memory cache that has the iframe's script, alive
    // while the opener reloads, so the reloaded iframe goes back to that process.
    auto [opener, opened] = openerAndOpenedViews(server);
    EXPECT_TRUE(Util::waitFor([&] {
        return [[opener.webView objectByEvaluatingJavaScript:@"document.readyState"] isEqualToString:@"complete"];
    }));
    EXPECT_EQ(mainFrameScriptRequests, 1u);
    EXPECT_EQ(iframeScriptRequests, 1u);

    [opener.webView reloadFromOrigin];
    [opener.navigationDelegate waitForDidFinishNavigation];
    EXPECT_EQ([opener.webView firstChildFrame]._processIdentifier, [opened.webView _webProcessIdentifier]);

    // Reload from origin must not use cached subresources, in the iframe either.
    EXPECT_EQ(mainFrameScriptRequests, 2u);
    EXPECT_EQ(iframeScriptRequests, 2u);
}

TEST(SiteIsolation, CrossSiteNavigationOfPageWithPopupClearsWindowName)
{
    HTTPServer server({
        { "/example"_s, { "<script>w = window.open('https://webkit.org/webkit')</script>"_s } },
        { "/webkit"_s, { "hi"_s } },
        { "/apple"_s, { "hi"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [opener, opened] = openerAndOpenedViews(server);
    pid_t openerPid = [opener.webView _webProcessIdentifier];
    EXPECT_WK_STREQ([opener.webView objectByEvaluatingJavaScript:@"window.name = 'opener-name'; window.name"], "opener-name");
    EXPECT_WK_STREQ([opened.webView objectByEvaluatingJavaScript:@"window.name = 'opened-name'; window.name"], "opened-name");

    [opener.webView evaluateJavaScript:@"location.href = 'https://apple.com/apple'" completionHandler:nil];
    [opener.navigationDelegate waitForDidFinishNavigation];
    EXPECT_NE([opener.webView _webProcessIdentifier], openerPid);
    EXPECT_WK_STREQ([opener.webView objectByEvaluatingJavaScript:@"window.name"], "");

    [opened.webView evaluateJavaScript:@"location.href = 'https://apple.com/apple'" completionHandler:nil];
    [opened.navigationDelegate waitForDidFinishNavigation];
    EXPECT_WK_STREQ([opened.webView objectByEvaluatingJavaScript:@"window.name"], "opened-name");
}

TEST(SiteIsolation, CrossSiteNavigationOfPageWithPopupClearsWindowNameInOtherProcesses)
{
    HTTPServer server({
        { "/example"_s, { "<script>w = window.open('https://webkit.org/webkit')</script>"_s } },
        { "/webkit"_s, { "hi"_s } },
        { "/apple"_s, { "hi"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [opener, opened] = openerAndOpenedViews(server);
    [opener.webView objectByEvaluatingJavaScript:@"window.name = 'opener-name'"];
    [opened.webView objectByEvaluatingJavaScript:@"window.name = 'opened-name'"];
    EXPECT_TRUE([[opener.webView objectByEvaluatingJavaScript:@"window.open('', 'opened-name') === w"] boolValue]);

    [opener.webView evaluateJavaScript:@"location.href = 'https://apple.com/apple'" completionHandler:nil];
    [opener.navigationDelegate waitForDidFinishNavigation];
    EXPECT_WK_STREQ([opener.webView objectByEvaluatingJavaScript:@"window.name"], "");
    EXPECT_FALSE([[opened.webView objectByEvaluatingJavaScript:@"window.open('', 'opener-name') === window.opener"] boolValue]);
}

} // namespace TestWebKitAPI

#if PLATFORM(MAC)
namespace TestWebKitAPI {

TEST(SiteIsolation, ObscuredContentInsetsSurviveWindowOpenProcessSwap)
{
    HTTPServer server({
        { "/example"_s, { "<script>w = window.open('https://webkit.org/webkit')</script>"_s } },
        { "/webkit"_s, { "hi"_s } },
        { "/example_opened_after_navigation"_s, { "hi"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr configuration = [WKWebViewConfiguration _test_configurationWithTestPlugInClassName:@"WebProcessPlugInWithInternals" configureJSCForTesting:YES];
    RetainPtr storeConfiguration = adoptNS([[_WKWebsiteDataStoreConfiguration alloc] initNonPersistentConfiguration]);
    [storeConfiguration setHTTPSProxy:[NSURL URLWithString:[NSString stringWithFormat:@"https://127.0.0.1:%d/", server.port()]]];
    [configuration setWebsiteDataStore:adoptNS([[WKWebsiteDataStore alloc] _initWithConfiguration:storeConfiguration])];
    enableSiteIsolation(configuration);
    configuration.get().preferences.javaScriptCanOpenWindowsAutomatically = YES;

    RetainPtr openerNavigationDelegate = adoptNS([TestNavigationDelegate new]);
    [openerNavigationDelegate allowAnyTLSCertificate];
    RetainPtr opener = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configuration]);
    [opener setNavigationDelegate:openerNavigationDelegate];

    RetainPtr openedNavigationDelegate = adoptNS([TestNavigationDelegate new]);
    [openedNavigationDelegate allowAnyTLSCertificate];
    __block RetainPtr<TestWKWebView> opened;
    RetainPtr openerUIDelegate = adoptNS([TestUIDelegate new]);
    openerUIDelegate.get().createWebViewWithConfiguration = ^(WKWebViewConfiguration *configuration, WKNavigationAction *action, WKWindowFeatures *windowFeatures) {
        opened = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectZero configuration:configuration]);
        opened.get().navigationDelegate = openedNavigationDelegate;
        return opened.get();
    };
    [opener setUIDelegate:openerUIDelegate];

    [opener loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    while (!opened)
        Util::spinRunLoop();
    [openedNavigationDelegate waitForDidFinishNavigation];

    checkFrameTreesInProcesses(opened, { { RemoteFrame }, { "https://webkit.org"_s } });

    [opened setObscuredContentInsets:NSEdgeInsetsMake(100, 0, 0, 0)];
    [opened waitForNextPresentationUpdate];

    // Navigating the opened window's main frame to example.com causes it to swap into the
    // opener's already-running example.com process, reusing the WebPage that process already
    // held for this page (as a RemotePageProxy placeholder), rather than creating a new one.
    [opened evaluateJavaScript:@"window.location = 'https://example.com/example_opened_after_navigation'" completionHandler:nil];
    [openedNavigationDelegate waitForDidFinishNavigation];
    checkFrameTreesInProcesses(opened, { { "https://example.com"_s } });

    // If the reused process's WebCore::Page never learned about the inset, this reads back 0.
    RetainPtr insetTop = [opened objectByEvaluatingJavaScript:@"internals.obscuredContentInsetTop()"];
    EXPECT_EQ([insetTop doubleValue], 100);
}

TEST(SiteIsolation, WindowFeaturesOnlyAppliedInMainFrameProcess)
{
    HTTPServer server({
        { "/example"_s, { "<iframe src='https://webkit.org/iframe'></iframe>"_s } },
        { "/iframe"_s, { "<script>w = window.open('https://webkit.org/opened', '_blank', 'left=50,top=60,width=300,height=200')</script>"_s } },
        { "/opened"_s, { "hi"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto configuration = server.httpsProxyConfiguration();
    enableSiteIsolation(configuration);
    configuration.preferences.javaScriptCanOpenWindowsAutomatically = YES;

    RetainPtr openerNavigationDelegate = adoptNS([TestNavigationDelegate new]);
    [openerNavigationDelegate allowAnyTLSCertificate];
    RetainPtr opener = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configuration]);
    [opener setNavigationDelegate:openerNavigationDelegate.get()];

    __block Vector<CGRect> windowFrames;
    RetainPtr openedUIDelegate = adoptNS([TestUIDelegate new]);
    openedUIDelegate.get().getWindowFrameWithCompletionHandler = ^(WKWebView *, void (^completionHandler)(CGRect)) {
        completionHandler(CGRectMake(0, 0, 800, 600));
    };
    openedUIDelegate.get().setWindowFrame = ^(WKWebView *, CGRect frame) {
        windowFrames.append(frame);
    };

    RetainPtr openedNavigationDelegate = adoptNS([TestNavigationDelegate new]);
    [openedNavigationDelegate allowAnyTLSCertificate];
    __block RetainPtr<TestWKWebView> opened;
    RetainPtr openerUIDelegate = adoptNS([TestUIDelegate new]);
    openerUIDelegate.get().createWebViewWithConfiguration = ^(WKWebViewConfiguration *configuration, WKNavigationAction *action, WKWindowFeatures *windowFeatures) {
        opened = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectZero configuration:configuration]);
        opened.get().navigationDelegate = openedNavigationDelegate.get();
        opened.get().UIDelegate = openedUIDelegate.get();
        // Like Safari, size the web view after creating it, so pages for the opened window created in
        // other processes during initialization have an empty view size.
        [opened setFrame:NSMakeRect(0, 0, 800, 600)];
        return opened.get();
    };
    [opener setUIDelegate:openerUIDelegate.get()];

    [opener loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    while (!opened)
        Util::spinRunLoop();
    [openedNavigationDelegate waitForDidFinishNavigation];

    checkFrameTreesInProcesses(opened.get(), { { RemoteFrame }, { "https://webkit.org"_s } });

    // Make sure any window frame messages sent by either process have been received.
    EXPECT_EQ([[opener objectByEvaluatingJavaScript:@"1"] intValue], 1);
    EXPECT_EQ([[opener objectByEvaluatingJavaScript:@"1" inFrame:[opener firstChildFrame]] intValue], 1);

    // Only the process with the local main frame can compute the window frame from the features.
    // The example.com process, where the opened window's main frame is remote, would compute a frame
    // based on an empty viewport size.
    EXPECT_EQ(windowFrames.size(), 1u);
    for (auto& frame : windowFrames) {
        EXPECT_EQ(frame.size.width, 300);
        EXPECT_EQ(frame.size.height, 200);
    }
}

} // namespace TestWebKitAPI
#endif

namespace TestWebKitAPI {

TEST(SiteIsolation, CrossSiteIFrameWindowOpensMainFrameSite)
{
    HTTPServer server({
        { "/example"_s, { "<iframe src='https://webkit.org/iframe'></iframe>"_s } },
        { "/iframe"_s, { "<script>w = window.open('https://example.com/opened')</script>"_s } },
        { "/opened"_s, { "hi"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [opener, opened] = openerAndOpenedViews(server);

    checkFrameTreesInProcesses(opener.webView.get(), {
        { // example.com process
            "https://example.com"_s, // Main frame
            Vector<ExpectedFrameTree> { { RemoteFrame } } // Child frame
        }, { // webkit.org process
            RemoteFrame, // Main frame
            Vector<ExpectedFrameTree> { { "https://webkit.org"_s } } // Child frame
        }
    });

    checkFrameTreesInProcesses(opened.webView.get(), {
        { RemoteFrame },
        { "https://example.com"_s }
    });
}

TEST(SiteIsolation, OpenBeforeInitialLoad)
{
    HTTPServer server({
        { "/webkit"_s, { "<script>alert('loaded')</script>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server);
    RetainPtr uiDelegate = adoptNS([TestUIDelegate new]);
    RetainPtr<WKWebView> opened;
    uiDelegate.get().createWebViewWithConfiguration = [&](WKWebViewConfiguration *configuration, WKNavigationAction *action, WKWindowFeatures *windowFeatures) {
        opened = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectZero configuration:configuration]);
        opened.get().navigationDelegate = navigationDelegate.get();
        opened.get().UIDelegate = uiDelegate.get();
        return opened.get();
    };
    [webView setUIDelegate:uiDelegate.get()];
    [webView evaluateJavaScript:@"window.open('https://webkit.org/webkit')" completionHandler:nil];
    EXPECT_WK_STREQ([uiDelegate waitForAlert], "loaded");
}

TEST(SiteIsolation, OpenWithNoopener)
{
    HTTPServer server({
        { "/example"_s, { "<script>w = window.open('https://webkit.org/webkit', '_blank', 'noopener')</script>"_s } },
        { "/webkit"_s, { "hi"_s } },
    }, HTTPServer::Protocol::HttpsProxy);

    auto [opener, opened] = openerAndOpenedViews(server, @"https://example.com/example", false);
    __block RetainPtr openerView = opener.webView;
    __block RetainPtr openedView = opened.webView;
    opened.navigationDelegate.get().decidePolicyForNavigationAction = ^(WKNavigationAction *action, void (^completionHandler)(WKNavigationActionPolicy)) {
        checkFrameTreesInProcesses(openerView.get(), { { "https://example.com"_s } });
        checkFrameTreesInProcesses(openedView.get(), { { "://"_s } });
        EXPECT_NE([openerView _webProcessIdentifier], [openedView _webProcessIdentifier]);
        completionHandler(WKNavigationActionPolicyAllow);
    };
    opened.navigationDelegate.get().decidePolicyForNavigationResponse = ^(WKNavigationResponse *, void (^completionHandler)(WKNavigationResponsePolicy)) {
        checkFrameTreesInProcesses(openerView.get(), { { "https://example.com"_s } });
        checkFrameTreesInProcesses(openedView.get(), { { "://"_s } });
        EXPECT_NE([openerView _webProcessIdentifier], [openedView _webProcessIdentifier]);
        completionHandler(WKNavigationResponsePolicyAllow);
    };
    [opened.navigationDelegate waitForDidFinishNavigation];
    checkFrameTreesInProcesses(openerView.get(), { { "https://example.com"_s } });
    checkFrameTreesInProcesses(openedView.get(), { { "https://webkit.org"_s } });
    EXPECT_NE([openerView _webProcessIdentifier], [openedView _webProcessIdentifier]);
}

TEST(SiteIsolation, OpenWithNoopenerFromWindowOpenedWithNoopener)
{
    HTTPServer server({
        { "/example"_s, { "<script>window.open('https://example.com/example2', '_blank', 'noopener')</script>"_s } },
        { "/example2"_s, { "<script>window.open('https://webkit.org/webkit', '_blank', 'noopener')</script>"_s } },
        { "/webkit"_s, { "hi"_s } },
    }, HTTPServer::Protocol::HttpsProxy);

    auto [opener, sameSiteOpened] = openerAndOpenedViews(server, @"https://example.com/example", false);
    __block WebViewAndDelegates crossSiteOpened;
    __block pid_t crossSiteOpenedCreationPID { 0 };
    sameSiteOpened.uiDelegate.get().createWebViewWithConfiguration = ^(WKWebViewConfiguration *configuration, WKNavigationAction *action, WKWindowFeatures *windowFeatures) {
        enableSiteIsolation(configuration);
        crossSiteOpened.webView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectZero configuration:configuration]);
        crossSiteOpened.navigationDelegate = adoptNS([TestNavigationDelegate new]);
        [crossSiteOpened.navigationDelegate allowAnyTLSCertificate];
        crossSiteOpened.webView.get().navigationDelegate = crossSiteOpened.navigationDelegate.get();
        crossSiteOpenedCreationPID = [crossSiteOpened.webView _webProcessIdentifier];
        return crossSiteOpened.webView.get();
    };
    while (!crossSiteOpened.webView)
        Util::spinRunLoop();
    [crossSiteOpened.navigationDelegate waitForDidFinishNavigation];

    EXPECT_NE(crossSiteOpenedCreationPID, [opener.webView _webProcessIdentifier]);

    checkFrameTreesInProcesses(opener.webView.get(), { { "https://example.com"_s } });
    checkFrameTreesInProcesses(sameSiteOpened.webView.get(), { { "https://example.com"_s } });
    checkFrameTreesInProcesses(crossSiteOpened.webView.get(), { { "https://webkit.org"_s } });
    EXPECT_EQ([sameSiteOpened.webView _webProcessIdentifier], [opener.webView _webProcessIdentifier]);
    EXPECT_NE([crossSiteOpened.webView _webProcessIdentifier], [opener.webView _webProcessIdentifier]);
}

static void testOpenWithOpenerFromNoopenerWindow(bool siteIsolationEnabled)
{
    HTTPServer server({
        { "/example"_s, { "<script>window.open('https://example.com/example2', '_blank', 'noopener')</script>"_s } },
        { "/example2"_s, { "<script>location = 'https://webkit.org/webkit'</script>"_s } },
        { "/webkit"_s, { "<script>window.open('https://webkit.org/opened')</script>"_s } },
        { "/opened"_s, { "hi"_s } },
    }, HTTPServer::Protocol::HttpsProxy);

    __block WebViewAndDelegates noopenerOpened;
    __block WebViewAndDelegates withOpenerOpened;
    __block pid_t withOpenerOpenedCreationPID { 0 };

    auto rect = NSMakeRect(0, 0, 800, 600);
    auto [opener, openerNavigationDelegate] = siteIsolationEnabled ? siteIsolatedViewAndDelegate(server, rect) : viewAndDelegate(server, rect);

    noopenerOpened.uiDelegate = adoptNS([TestUIDelegate new]);
    noopenerOpened.uiDelegate.get().createWebViewWithConfiguration = ^(WKWebViewConfiguration *configuration, WKNavigationAction *action, WKWindowFeatures *windowFeatures) {
        if (siteIsolationEnabled)
            enableSiteIsolation(configuration);
        withOpenerOpened.webView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectZero configuration:configuration]);
        withOpenerOpened.navigationDelegate = adoptNS([TestNavigationDelegate new]);
        [withOpenerOpened.navigationDelegate allowAnyTLSCertificate];
        withOpenerOpened.webView.get().navigationDelegate = withOpenerOpened.navigationDelegate.get();
        withOpenerOpenedCreationPID = [withOpenerOpened.webView _webProcessIdentifier];
        return withOpenerOpened.webView.get();
    };

    RetainPtr openerUIDelegate = adoptNS([TestUIDelegate new]);
    openerUIDelegate.get().createWebViewWithConfiguration = ^(WKWebViewConfiguration *configuration, WKNavigationAction *action, WKWindowFeatures *windowFeatures) {
        if (siteIsolationEnabled)
            enableSiteIsolation(configuration);
        noopenerOpened.webView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectZero configuration:configuration]);
        noopenerOpened.navigationDelegate = adoptNS([TestNavigationDelegate new]);
        [noopenerOpened.navigationDelegate allowAnyTLSCertificate];
        noopenerOpened.webView.get().navigationDelegate = noopenerOpened.navigationDelegate.get();
        noopenerOpened.webView.get().UIDelegate = noopenerOpened.uiDelegate.get();
        return noopenerOpened.webView.get();
    };
    opener.get().UIDelegate = openerUIDelegate.get();
    opener.get().configuration.preferences.javaScriptCanOpenWindowsAutomatically = YES;
    [opener loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    while (!withOpenerOpened.webView)
        Util::spinRunLoop();

    EXPECT_EQ(withOpenerOpenedCreationPID, [noopenerOpened.webView _webProcessIdentifier]);
    EXPECT_NE(withOpenerOpenedCreationPID, [opener _webProcessIdentifier]);
}

TEST(SiteIsolation, OpenWithOpenerFromNoopenerWindow)
{
    testOpenWithOpenerFromNoopenerWindow(true);
}

TEST(SiteIsolation, OpenWithOpenerFromNoopenerWindowWithoutSiteIsolation)
{
    testOpenWithOpenerFromNoopenerWindow(false);
}

TEST(SiteIsolation, ParentOpener)
{
    HTTPServer server({
        { "/example"_s, { "<script>w = window.open('https://webkit.org/webkit')</script>"_s } },
        { "/webkit"_s, { "<iframe src='https://apple.com/apple'></iframe>"_s } },
        { "/apple"_s, { "hi"_s } }
    }, HTTPServer::Protocol::HttpsProxy);
    auto [opener, opened] = openerAndOpenedViews(server);

    [opened.webView evaluateJavaScript:@"try { opener.postMessage('test1', '*'); alert('posted message 1') } catch(e) { alert(e) }" completionHandler:nil];
    EXPECT_WK_STREQ([opened.uiDelegate waitForAlert], "posted message 1");

    [opened.webView evaluateJavaScript:@"try { top.opener.postMessage('test2', '*'); alert('posted message 2') } catch(e) { alert(e) }" inFrame:[opened.webView firstChildFrame] completionHandler:nil];
    EXPECT_WK_STREQ([opened.uiDelegate waitForAlert], "posted message 2");
}

TEST(SiteIsolation, LoadStringAfterOpen)
{
    NSString *alertOpener = @"<script>alert(!!window.opener)</script>";
    HTTPServer server({
        { "/example"_s, { "<script>w = window.open('https://webkit.org/webkit')</script>"_s } },
        { "/webkit"_s, { "hi"_s } },
        { "/apple"_s, { alertOpener } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [opener, opened] = openerAndOpenedViews(server);

    [opened.webView evaluateJavaScript:@"window.location = 'https://apple.com/apple'" completionHandler:nil];
    EXPECT_WK_STREQ([opened.uiDelegate waitForAlert], "true");

    [opener.webView evaluateJavaScript:@"w.location = 'https://other.com/apple'" completionHandler:nil];
    EXPECT_WK_STREQ([opened.uiDelegate waitForAlert], "true");

    [opened.webView loadHTMLString:alertOpener baseURL:[NSURL URLWithString:@"https://example.org/"]];
    EXPECT_WK_STREQ([opened.uiDelegate waitForAlert], "true");

    [opened.webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.net/apple"]]];
    EXPECT_WK_STREQ([opened.uiDelegate waitForAlert], "false");
}

TEST(SiteIsolation, LoadDuringOpen)
{
    HTTPServer server({
        { "/example"_s, { "window.open('https://webkit.org/webkit')"_s } },
        { "/webkit"_s, { "hi"_s } },
    }, HTTPServer::Protocol::HttpsProxy);
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server);
    RetainPtr uiDelegate = adoptNS([TestUIDelegate new]);
    uiDelegate.get().createWebViewWithConfiguration = [&](WKWebViewConfiguration *configuration, WKNavigationAction *action, WKWindowFeatures *windowFeatures) -> WKWebView * {
        RetainPtr auxiliary = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectZero configuration:[webView configuration]]);
        auxiliary.get().navigationDelegate = navigationDelegate.get();
        [auxiliary loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
        [navigationDelegate waitForDidFinishNavigation];
        return nil;
    };
    [webView setUIDelegate:uiDelegate.get()];
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    [navigationDelegate waitForDidFinishNavigation];
    [webView evaluateJavaScript:@"window.open('https://webkit.org/webkit');alert('done')" completionHandler:nil];
    EXPECT_WK_STREQ([uiDelegate waitForAlert], "done");
}

TEST(SiteIsolation, WindowOpenRedirect)
{
    HTTPServer server({
        { "/example1"_s, { "<script>w = window.open('https://webkit.org/webkit1')</script>"_s } },
        { "/webkit1"_s, { 302, { { "Location"_s, "/webkit2"_s } }, "redirecting..."_s } },
        { "/webkit2"_s, { "loaded!"_s } },
        { "/example2"_s, { "<script>w = window.open('https://webkit.org/webkit3')</script>"_s } },
        { "/webkit3"_s, { 302, { { "Location"_s, "https://example.com/example3"_s } }, "redirecting..."_s } },
        { "/example3"_s, { "loaded!"_s } },
        { "/example4"_s, { "<script>w = window.open('https://webkit.org/webkit4')</script>"_s } },
        { "/webkit4"_s, { 302, { { "Location"_s, "https://apple.com/apple"_s } }, "redirecting..."_s } },
        { "/apple"_s, { "loaded!"_s } },
    }, HTTPServer::Protocol::HttpsProxy);

    {
        auto [opener, opened] = openerAndOpenedViews(server, @"https://example.com/example1");
        EXPECT_WK_STREQ(opened.webView.get().URL.absoluteString, "https://webkit.org/webkit2");
    }
    {
        auto [opener, opened] = openerAndOpenedViews(server, @"https://example.com/example2");
        EXPECT_WK_STREQ(opened.webView.get().URL.absoluteString, "https://example.com/example3");
    }
    {
        auto [opener, opened] = openerAndOpenedViews(server, @"https://example.com/example4");
        EXPECT_WK_STREQ(opened.webView.get().URL.absoluteString, "https://apple.com/apple");
    }
}

TEST(SiteIsolation, InitialNavigationRedirect)
{
    HTTPServer server({
        { "/example"_s, { 302, { { "Location"_s, "https://webkit.org/webkit"_s } }, "redirecting..."_s } },
        { "/webkit"_s, { "hi"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server);
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    [navigationDelegate waitForDidFinishNavigation];
}

static void checkExplicitOpenDuringCrossSiteNavigation(TestWKWebView *webView, TestNavigationDelegate *navigationDelegate)
{
    // Call document.open() in the current process while the load is provisional in another one.
    navigationDelegate.decidePolicyForNavigationResponse = ^(WKNavigationResponse *, void (^completionHandler)(WKNavigationResponsePolicy)) {
        [webView evaluateJavaScript:@"document.open(); true" completionHandler:^(id, NSError *error) {
            EXPECT_NULL(error);
            completionHandler(WKNavigationResponsePolicyAllow);
        }];
    };
    // A script navigation keeps an opened page in its browsing context group, so it reuses its main frame.
    [webView evaluateJavaScript:@"location.href = 'https://apple.com/destination'" completionHandler:nil];
    [navigationDelegate waitForDidFinishNavigation];
    navigationDelegate.decidePolicyForNavigationResponse = nil;

    EXPECT_WK_STREQ(webView.URL.absoluteString, @"https://apple.com/destination");
    EXPECT_WK_STREQ([webView _mainFrameURL].absoluteString, @"https://apple.com/destination");
    auto pidAfterNavigation = [webView _webProcessIdentifier];

    [webView objectByEvaluatingJavaScript:@"history.replaceState(null, null, '/same_document')"];
    EXPECT_TRUE(TestWebKitAPI::Util::waitFor([&] {
        return [webView.URL.absoluteString isEqualToString:@"https://apple.com/same_document"];
    }));
    EXPECT_EQ(pidAfterNavigation, [webView _webProcessIdentifier]);
}

static HTTPServer::ResponseMap explicitOpenDuringCrossSiteNavigationResponses()
{
    HTTPServer::ResponseMap responses;
    responses.add("/example"_s, HTTPResponse("<script>w = window.open('https://webkit.org/webkit')</script>"_s));
    responses.add("/webkit"_s, HTTPResponse("webkit"_s));
    responses.add("/destination"_s, HTTPResponse("destination"_s));
    return responses;
}

TEST(SiteIsolation, ExplicitOpenDuringCrossSiteNavigation)
{
    HTTPServer server(explicitOpenDuringCrossSiteNavigationResponses(), HTTPServer::Protocol::HttpsProxy);
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server);
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://webkit.org/webkit"]]];
    [navigationDelegate waitForDidFinishNavigation];

    checkExplicitOpenDuringCrossSiteNavigation(webView.get(), navigationDelegate.get());
}

TEST(SiteIsolation, ExplicitOpenDuringCrossSiteNavigationWithoutSiteIsolation)
{
    HTTPServer server(explicitOpenDuringCrossSiteNavigationResponses(), HTTPServer::Protocol::HttpsProxy);
    auto [webView, navigationDelegate] = viewAndDelegate(server);
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://webkit.org/webkit"]]];
    [navigationDelegate waitForDidFinishNavigation];

    checkExplicitOpenDuringCrossSiteNavigation(webView.get(), navigationDelegate.get());
}

TEST(SiteIsolation, ExplicitOpenDuringCrossSiteNavigationOfReusedMainFrame)
{
    HTTPServer server(explicitOpenDuringCrossSiteNavigationResponses(), HTTPServer::Protocol::HttpsProxy);
    auto [opener, opened] = openerAndOpenedViews(server);
    EXPECT_WK_STREQ([opened.webView _mainFrameURL].absoluteString, @"https://webkit.org/webkit");

    checkExplicitOpenDuringCrossSiteNavigation(opened.webView.get(), opened.navigationDelegate.get());
}

void pollUntilOpenedWindowIsClosed(RetainPtr<WKWebView> webView, bool& finished)
{
    [webView evaluateJavaScript:@"openedWindow.closed" completionHandler:makeBlockPtr([webView, &finished](id result, NSError *error) {
        if ([result boolValue])
            finished = true;
        else
            pollUntilOpenedWindowIsClosed(webView, finished);
    }).get()];
}

TEST(SiteIsolation, ClosedStatePropagation)
{
    HTTPServer server({
        { "/example"_s, { "<script>let openedWindow = window.open('https://webkit.org/webkit')</script>"_s } },
        { "/webkit"_s, { "hi"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    {
        bool openerSawClosedState = false;
        auto [opener, opened] = openerAndOpenedViews(server);
        [opened.webView evaluateJavaScript:@"window.close()" completionHandler:nil];
        pollUntilOpenedWindowIsClosed(opener.webView, openerSawClosedState);
        Util::run(&openerSawClosedState);
    }

    {
        bool openerSawClosedState = false;
        auto [opener, opened] = openerAndOpenedViews(server);
        [opened.webView _close];
        pollUntilOpenedWindowIsClosed(opener.webView, openerSawClosedState);
        Util::run(&openerSawClosedState);
    }
}

TEST(SiteIsolation, CloseAfterWindowOpen)
{
    HTTPServer server({
        { "/example"_s, { "<script>w = window.open('https://webkit.org/webkit')</script>"_s } },
        { "/webkit"_s, { "hi"_s } }
    }, HTTPServer::Protocol::HttpsProxy);
    auto [opener, opened] = openerAndOpenedViews(server);
    pid_t webKitPid = findFramePID(frameTrees(opener.webView.get()).get(), FrameType::Remote);

    EXPECT_FALSE([[opener.webView objectByEvaluatingJavaScript:@"w.closed"] boolValue]);
    [opener.webView evaluateJavaScript:@"w.close()" completionHandler:nil];
    [opened.uiDelegate waitForDidClose];
    [opened.webView _close];
    while (processStillRunning(webKitPid))
        Util::spinRunLoop();
    checkFrameTreesInProcesses(opener.webView.get(), { { "https://example.com"_s } });
    EXPECT_TRUE([[opener.webView objectByEvaluatingJavaScript:@"w.closed"] boolValue]);
}

// FIXME: <rdar://117383420> Add a test that deallocates the opened WKWebView without being asked to by JS.
// Check state using native *and* JS APIs. Make sure processes are torn down as expected.
// Same with the opener WKWebView. We would probably need to set remotePageProxyInOpenerProcess
// to null manually to make the process terminate.
//
// Also test when the opener frame (if it's an iframe) is removed from the tree and garbage collected.
// That should probably do some teardown that should be visible from the API.

TEST(SiteIsolation, QueryFramesStateAfterNavigating)
{
    HTTPServer server({
        { "/page2.html"_s, { "<iframe src='subframe4.html'></iframe>"_s } },
        { "/subframe1.html"_s, { "SubFrame1"_s } },
        { "/subframe2.html"_s, { "SubFrame2"_s } },
        { "/subframe3.html"_s, { "SubFrame3"_s } },
        { "/subframe4.html"_s, { "SubFrame4"_s } }
    }, HTTPServer::Protocol::Http);
    server.addResponse("/page1.html"_s, { makeString("<iframe src='subframe1.html'></iframe><iframe src='subframe2.html'></iframe><iframe src='http://localhost:"_s, server.port(), "/subframe3.html'></iframe>"_s) });

    auto runTest = [&](bool withSiteIsolation) {
        RetainPtr configuration = adoptNS([WKWebViewConfiguration new]);
        if (withSiteIsolation)
            enableSiteIsolation(configuration.get());
        RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectZero configuration:configuration.get()]);
        [webView synchronouslyLoadRequest:server.request("/page1.html"_s)];
        EXPECT_EQ(3u, [webView mainFrame].childFrames.count);

        [webView synchronouslyLoadRequest:server.request("/page2.html"_s)];
        EXPECT_EQ(1u, [webView mainFrame].childFrames.count);

        [webView synchronouslyGoBack];
        EXPECT_EQ(3u, [webView mainFrame].childFrames.count);
    };
    runTest(true);
    runTest(false);
}

TEST(SiteIsolation, NavigatingCrossOriginIframeToSameOrigin)
{
    HTTPServer server({
        { "/example"_s, { "<iframe id='webkit_frame' src='https://webkit.org/webkit'></iframe>"_s } },
        { "/example_subframe"_s, { "<script>alert('done')</script>"_s } },
        { "/webkit"_s, { "<script>window.location='https://example.com/example_subframe'</script>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server);

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    EXPECT_WK_STREQ([webView _test_waitForAlert], "done");

    auto mainFrame = [webView mainFrame];
    auto childFrame = mainFrame.childFrames.firstObject;
    pid_t mainFramePid = mainFrame.info._processIdentifier;
    pid_t childFramePid = childFrame.info._processIdentifier;
    EXPECT_NE(mainFramePid, 0);
    EXPECT_NE(childFramePid, 0);
    EXPECT_EQ(mainFramePid, childFramePid);
    EXPECT_WK_STREQ(mainFrame.info.securityOrigin.host, "example.com");
    EXPECT_WK_STREQ(childFrame.info.securityOrigin.host, "example.com");
}

TEST(SiteIsolation, IframeNavigatesSelfWithoutChangingOrigin)
{
    HTTPServer server({
        { "/example"_s, { "<iframe id='webkit_frame' src='https://webkit.org/webkit'></iframe>"_s } },
        { "/webkit"_s, { "<script>window.location='/webkit_second'</script>"_s } },
        { "/webkit_second"_s, { "<script>alert('done')</script>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server);
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    EXPECT_WK_STREQ([webView _test_waitForAlert], "done");

    auto mainFrame = [webView mainFrame];
    auto childFrame = mainFrame.childFrames.firstObject;
    pid_t mainFramePid = mainFrame.info._processIdentifier;
    pid_t childFramePid = childFrame.info._processIdentifier;
    EXPECT_NE(mainFramePid, 0);
    EXPECT_NE(childFramePid, 0);
    EXPECT_NE(mainFramePid, childFramePid);
    EXPECT_WK_STREQ(mainFrame.info.securityOrigin.host, "example.com");
    EXPECT_WK_STREQ(childFrame.info.securityOrigin.host, "webkit.org");
}

TEST(SiteIsolation, GrandchildIframe)
{
    HTTPServer server({
        { "/example"_s, { "<iframe id='webkit_frame' src='https://webkit.org/webkit'></iframe>"_s } },
        { "/webkit"_s, { "<iframe onload='alert(\"grandchild loaded successfully\")' srcdoc=\"<script>window.location='https://apple.com/apple'</script>\">"_s } },
        { "/apple"_s, { ""_s } },
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server);

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    EXPECT_WK_STREQ([webView _test_waitForAlert], "grandchild loaded successfully");
}

TEST(SiteIsolation, ChildNavigatingToMainFrameDomain)
{
    HTTPServer server({
        { "/example"_s, { "<iframe id='webkit_frame' src='https://webkit.org/webkit'></iframe>"_s } },
        { "/example_subframe"_s, { "<script>alert('done')</script>"_s } },
        { "/webkit"_s, { "<script>window.location='https://example.com/example_subframe'</script>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server);
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    EXPECT_WK_STREQ([webView _test_waitForAlert], "done");

    auto mainFrame = [webView mainFrame];
    auto childFrame = mainFrame.childFrames.firstObject;
    pid_t mainFramePid = mainFrame.info._processIdentifier;
    pid_t childFramePid = childFrame.info._processIdentifier;
    EXPECT_NE(mainFramePid, 0);
    EXPECT_NE(childFramePid, 0);
    EXPECT_EQ(mainFramePid, childFramePid);
    EXPECT_WK_STREQ(mainFrame.info.securityOrigin.host, "example.com");
    EXPECT_WK_STREQ(childFrame.info.securityOrigin.host, "example.com");
}

TEST(SiteIsolation, ChildNavigatingToSameDomain)
{
    HTTPServer server({
        { "/example"_s, { "<iframe id='webkit_frame' src='https://webkit.org/webkit'></iframe>"_s } },
        { "/example_subframe"_s, { "<script>alert('done')</script>"_s } },
        { "/webkit"_s, { "<script>window.location='https://webkit.org/example_subframe'</script>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server);
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    EXPECT_WK_STREQ([webView _test_waitForAlert], "done");

    auto mainFrame = [webView mainFrame];
    auto childFrame = mainFrame.childFrames.firstObject;
    pid_t mainFramePid = mainFrame.info._processIdentifier;
    pid_t childFramePid = childFrame.info._processIdentifier;
    EXPECT_NE(mainFramePid, 0);
    EXPECT_NE(childFramePid, 0);
    EXPECT_NE(mainFramePid, childFramePid);
    EXPECT_WK_STREQ(mainFrame.info.securityOrigin.host, "example.com");
    EXPECT_WK_STREQ(childFrame.info.securityOrigin.host, "webkit.org");
}

TEST(SiteIsolation, ChildNavigatingToDomainLoadedOnADifferentPage)
{
    HTTPServer server({
        { "/example"_s, { "<iframe id='webkit_frame' src='https://webkit.org/webkit'></iframe>"_s } },
        { "/webkit"_s, { "<script>alert('done')</script>"_s } },
        { "/foo"_s, { "<iframe id='foo'><html><body><p>Hello world.</p></body></html></iframe>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [firstWebView, navigationDelegate] = siteIsolatedViewAndDelegate(server);

    [firstWebView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://webkit.org/foo"]]];

    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectZero configuration:firstWebView.get().configuration]);
    webView.get().navigationDelegate = navigationDelegate.get();
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];

    EXPECT_WK_STREQ([webView _test_waitForAlert], "done");

    auto firstWebViewMainFrame = [firstWebView mainFrame];
    EXPECT_NE(firstWebViewMainFrame.info._processIdentifier, 0);
    pid_t firstFramePID = firstWebViewMainFrame.info._processIdentifier;
    EXPECT_WK_STREQ(firstWebViewMainFrame.info.securityOrigin.host, "webkit.org");

    auto mainFrame = [webView mainFrame];
    auto childFrame = mainFrame.childFrames.firstObject;
    pid_t mainFramePid = mainFrame.info._processIdentifier;
    pid_t childFramePid = childFrame.info._processIdentifier;
    EXPECT_NE(mainFramePid, 0);
    EXPECT_NE(childFramePid, 0);
    EXPECT_NE(mainFramePid, childFramePid);
    EXPECT_NE(firstFramePID, childFramePid);
    EXPECT_WK_STREQ(mainFrame.info.securityOrigin.host, "example.com");
    EXPECT_WK_STREQ(childFrame.info.securityOrigin.host, "webkit.org");
}

TEST(SiteIsolation, ChildBeingNavigatedToMainFrameDomainByParent)
{
    HTTPServer server({
        { "/example"_s, { "<iframe id='webkit_frame' src='https://webkit.org/webkit'></iframe>"_s } },
        { "/example_subframe"_s, { "<script>alert('done')</script>"_s } },
        { "/webkit"_s, { "<html></html>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server);

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    [navigationDelegate waitForDidFinishNavigation];

    auto mainFrame = [webView mainFrame];
    auto childFrame = [webView firstChildFrame];
    EXPECT_NE(mainFrame.info._processIdentifier, childFrame._processIdentifier);

    [webView evaluateJavaScript:@"document.getElementById('webkit_frame').src = 'https://example.com/example_subframe'" completionHandler:nil];
    EXPECT_WK_STREQ([webView _test_waitForAlert], "done");

    checkFrameTreesInProcesses(webView.get(), {
        { "https://example.com"_s,
            { { "https://example.com"_s } }
        }
    });

    while (processStillRunning(childFrame._processIdentifier))
        Util::spinRunLoop();
}

TEST(SiteIsolation, ChildBeingNavigatedToSameDomainByParent)
{
    HTTPServer server({
        { "/example"_s, { "<iframe id='webkit_frame' src='https://webkit.org/webkit'></iframe><script>onload = () => { document.getElementById('webkit_frame').src = 'https://webkit.org/example_subframe' }</script>"_s } },
        { "/example_subframe"_s, { "<script>alert('done')</script>"_s } },
        { "/webkit"_s, { "<html></html>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server);

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    EXPECT_WK_STREQ([webView _test_waitForAlert], "done");

    auto mainFrame = [webView mainFrame];
    auto childFrame = [webView firstChildFrame];
    pid_t mainFramePid = mainFrame.info._processIdentifier;
    pid_t childFramePid = childFrame._processIdentifier;
    EXPECT_NE(mainFramePid, 0);
    EXPECT_NE(childFramePid, 0);
    EXPECT_NE(mainFramePid, childFramePid);
    EXPECT_WK_STREQ(mainFrame.info.securityOrigin.host, "example.com");
    EXPECT_WK_STREQ(childFrame.securityOrigin.host, "webkit.org");

    checkFrameTreesInProcesses(webView.get(), {
        { "https://example.com"_s,
            { { RemoteFrame } }
        }, { RemoteFrame,
            { { "https://webkit.org"_s } }
        }
    });
}

TEST(SiteIsolation, ChildBeingNavigatedToNewDomainByParent)
{
    auto appleHTML = "<script>"
        "window.addEventListener('message', (event) => {"
        "    parent.window.postMessage(event.data + 'pong', { 'targetOrigin' : '*' });"
        "}, false);"
        "alert('apple iframe loaded')"
        "</script>"_s;

    HTTPServer server({
        { "/example"_s, { "<iframe id='webkit_frame' src='https://webkit.org/webkit'></iframe><script>onload = () => { document.getElementById('webkit_frame').src = 'https://apple.com/apple' }</script>"_s } },
        { "/webkit"_s, { "<html></html>"_s } },
        { "/apple"_s, { appleHTML } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server);

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    EXPECT_WK_STREQ([webView _test_waitForAlert], "apple iframe loaded");

    checkFrameTreesInProcesses(webView.get(), {
        { "https://example.com"_s,
            { { RemoteFrame } }
        }, { RemoteFrame,
            { { "https://apple.com"_s } }
        }
    });

    NSString *jsCheckingPostMessageRoundTripAfterIframeProcessChange = @""
    "window.addEventListener('message', (event) => {"
    "    alert('parent frame received ' + event.data)"
    "}, false);"
    "document.getElementById('webkit_frame').contentWindow.postMessage('ping', '*');";
    [webView evaluateJavaScript:jsCheckingPostMessageRoundTripAfterIframeProcessChange completionHandler:nil];
    EXPECT_WK_STREQ([webView _test_waitForAlert], "parent frame received pingpong");
}

TEST(SiteIsolation, IframeRedirectSameSite)
{
    HTTPServer server({
        { "/example"_s, { "<iframe src='https://webkit.org/webkit'></iframe>"_s } },
        { "/webkit"_s, { 302, { { "Location"_s, "https://www.webkit.org/www_webkit"_s } }, "redirecting..."_s } },
        { "/www_webkit"_s, { "arrived!"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server);

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    [navigationDelegate waitForDidFinishNavigation];

    checkFrameTreesInProcesses(webView.get(), {
        { "https://example.com"_s,
            { { RemoteFrame } }
        }, { RemoteFrame,
            { { "https://www.webkit.org"_s } }
        }
    });
}

TEST(SiteIsolation, IframeRedirectCrossSite)
{
    HTTPServer server({
        { "/example1"_s, { "<iframe src='https://webkit.org/webkit1'></iframe>"_s } },
        { "/webkit1"_s, { 302, { { "Location"_s, "https://apple.com/apple1"_s } }, "redirecting..."_s } },
        { "/apple1"_s, { "arrived!"_s } },
        { "/example2"_s, { "<iframe src='https://webkit.org/webkit2'></iframe>"_s } },
        { "/webkit2"_s, { 302, { { "Location"_s, "https://webkit.org/webkit3"_s } }, "redirecting..."_s } },
        { "/webkit3"_s, { 302, { { "Location"_s, "https://example.com/example3"_s } }, "redirecting..."_s } },
        { "/example3"_s, { "arrived!"_s } },
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server);

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example1"]]];
    [navigationDelegate waitForDidFinishNavigation];
    checkFrameTreesInProcesses(webView.get(), {
        { "https://example.com"_s,
            { { RemoteFrame } }
        }, { RemoteFrame,
            { { "https://apple.com"_s } }
        }
    });

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example2"]]];
    [navigationDelegate waitForDidFinishNavigation];
    checkFrameTreesInProcesses(webView.get(), {
        { "https://example.com"_s,
            { { "https://example.com"_s } }
        },
        // example1 is BFCached on the same-site nav to example2; the apple.com
        // iframe process stays alive as a suspended cached iframe and surfaces
        // here as a remote tree (remote main with one remote child).
        { RemoteFrame, { { RemoteFrame } } }
    });
}

TEST(SiteIsolation, NavigationWithIFrames)
{
    HTTPServer server({
        { "/1"_s, { "<iframe src='https://domain2.com/2'></iframe>"_s } },
        { "/2"_s, { "hi!"_s } },
        { "/3"_s, { "<iframe src='https://domain4.com/4'></iframe>"_s } },
        { "/4"_s, { "<iframe src='https://domain5.com/5'></iframe>"_s } },
        { "/5"_s, { "hi!"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegateWithoutSharedProcess(server);

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://domain1.com/1"]]];
    [navigationDelegate waitForDidFinishNavigation];
    checkFrameTreesInProcesses(webView.get(), {
        { "https://domain1.com"_s, { { RemoteFrame } } },
        { RemoteFrame, { { "https://domain2.com"_s } } }
    });

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://domain3.com/3"]]];
    [navigationDelegate waitForDidFinishNavigation];
    checkFrameTreesInProcesses(webView.get(), {
        { "https://domain3.com"_s, { { RemoteFrame, { { RemoteFrame } } } } },
        { RemoteFrame, { { "https://domain4.com"_s, { { RemoteFrame } } } } },
        { RemoteFrame, { { RemoteFrame, { { "https://domain5.com"_s } } } } }
    });

    [webView goBack];
    [navigationDelegate waitForDidFinishNavigation];
    Vector<ExpectedFrameTree> expectedAfterGoBack = {
        { "https://domain1.com"_s, { { RemoteFrame } } },
        { RemoteFrame, { { "https://domain2.com"_s } } }
    };
    // BFCache restore does not fire didFinishLoad in the subframe, so spin
    // until the cross-process tree is fully reconstructed.
    while (!frameTreesMatch(frameTrees(webView.get()).get(), Vector<ExpectedFrameTree> { expectedAfterGoBack }))
        TestWebKitAPI::Util::spinRunLoop();
    checkFrameTreesInProcesses(webView.get(), WTF::move(expectedAfterGoBack));
}

TEST(SiteIsolation, RemoveFrames)
{
    HTTPServer server({
        { "/webkit_main"_s, { "<iframe src='https://webkit.org/webkit_iframe' id='wk'></iframe><iframe src='https://example.com/example_iframe' id='ex'></iframe>"_s } },
        { "/webkit_iframe"_s, { "hi!"_s } },
        { "/example_iframe"_s, { "<iframe src='example_grandchild_frame'></iframe>"_s } },
        { "/example_grandchild_frame"_s, { "hi!"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server);

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://webkit.org/webkit_main"]]];
    [navigationDelegate waitForDidFinishNavigation];

    checkFrameTreesInProcesses(webView.get(), {
        { "https://webkit.org"_s,
            { { "https://webkit.org"_s }, { RemoteFrame, { { RemoteFrame } } } }
        }, { RemoteFrame,
            { { RemoteFrame }, { "https://example.com"_s, { { "https://example.com"_s } } } }
        }
    });

    __block bool removedLocalFrame { false };
    [webView evaluateJavaScript:@"var frame = document.getElementById('wk');frame.parentNode.removeChild(frame);" completionHandler:^(id, NSError *error) {
        removedLocalFrame = true;
    }];
    Util::run(&removedLocalFrame);

    checkFrameTreesInProcesses(webView.get(), {
        { "https://webkit.org"_s,
            { { RemoteFrame, { { RemoteFrame } } } }
        }, { RemoteFrame,
            { { "https://example.com"_s, { { "https://example.com"_s } } } }
        }
    });

    __block bool removedRemoteFrame { false };
    [webView evaluateJavaScript:@"var frame = document.getElementById('ex');frame.parentNode.removeChild(frame);" completionHandler:^(id, NSError *error) {
        removedRemoteFrame = true;
    }];
    Util::run(&removedRemoteFrame);

    checkFrameTreesInProcesses(webView.get(), {
        { "https://webkit.org"_s }
    });
}

TEST(SiteIsolation, RemoveFrameFromRemoteFrame)
{
    HTTPServer server({
        { "/main"_s, { "<iframe src='https://webkit.org/child'></iframe>"_s } },
        { "/child"_s, { "<iframe src='https://example.com/grandchild' id=grandchildframe></iframe>"_s } },
        { "/grandchild"_s, { "hi"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server);

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/main"]]];
    [navigationDelegate waitForDidFinishNavigation];

    checkFrameTreesInProcesses(webView.get(), {
        { "https://example.com"_s,
            { { RemoteFrame, { { "https://example.com"_s } } } }
        }, { RemoteFrame,
            { { "https://webkit.org"_s, { { RemoteFrame } } } }
        }
    });

    [webView objectByEvaluatingJavaScript:@"grandchildframe.parentNode.removeChild(grandchildframe);1" inFrame:[webView firstChildFrame]];

    checkFrameTreesInProcesses(webView.get(), {
        { "https://example.com"_s,
            { { RemoteFrame } }
        }, { RemoteFrame,
            { { "https://webkit.org"_s } }
        }
    });
}

static void closeOpenedViewAndCheckOpenerProcess(WebViewAndDelegates& opener, WebViewAndDelegates& opened)
{
    pid_t sharedProcessPid = opener.webView.get()._webProcessIdentifier;
    EXPECT_EQ(opened.webView.get()._webProcessIdentifier, sharedProcessPid);

    __block bool openerProcessTerminated { false };
    opener.navigationDelegate.get().webContentProcessDidTerminate = ^(WKWebView *, _WKProcessTerminationReason) {
        openerProcessTerminated = true;
    };

    [opened.webView _close];
    while (!openerProcessTerminated && ![[opener.webView objectByEvaluatingJavaScript:@"w.closed"] boolValue])
        Util::spinRunLoop();

    EXPECT_FALSE(openerProcessTerminated);
    EXPECT_TRUE(processStillRunning(sharedProcessPid));
}

static HTTPServer serverWithSameSiteGrandchildOfCrossSiteIframe()
{
    return HTTPServer({
        { "/opener"_s, { "<script>w = window.open('https://example.com/main')</script>"_s } },
        { "/main"_s, { "<iframe src='https://webkit.org/child'></iframe>"_s } },
        { "/child"_s, { "<iframe src='https://example.com/grandchild'></iframe>"_s } },
        { "/grandchild"_s, { "hi"_s } },
        { "/newpage"_s, { "done"_s } }
    }, HTTPServer::Protocol::HttpsProxy);
}

static void checkSameSiteGrandchildOfCrossSiteIframe(WKWebView *webView)
{
    checkFrameTreesInProcesses(webView, {
        { "https://example.com"_s,
            { { RemoteFrame, { { "https://example.com"_s } } } }
        }, { RemoteFrame,
            { { "https://webkit.org"_s, { { RemoteFrame } } } }
        }
    });
}

TEST(SiteIsolation, RemoveCrossSiteIframeWithSameSiteGrandchildThenClosePage)
{
    auto server = serverWithSameSiteGrandchildOfCrossSiteIframe();
    auto [opener, opened] = openerAndOpenedViews(server, @"https://example.com/opener");
    checkSameSiteGrandchildOfCrossSiteIframe(opened.webView.get());

    NSDictionary *result = [opened.webView objectByEvaluatingJavaScript:@"(() => {"
        "    let grandchild = frames[0][0];"
        "    let unloadRan = false;"
        "    let historyLengthThrew = false;"
        "    grandchild.addEventListener('unload', () => {"
        "        unloadRan = true;"
        "        try { grandchild.history.length } catch (e) { historyLengthThrew = true }"
        "    });"
        "    document.querySelector('iframe').remove();"
        "    return { unloadRan, historyLengthThrew, closed: grandchild.closed };"
        "})()"];

    EXPECT_TRUE([result[@"unloadRan"] boolValue]);
    EXPECT_FALSE([result[@"historyLengthThrew"] boolValue]);
    EXPECT_TRUE([result[@"closed"] boolValue]);

    checkFrameTreesInProcesses(opened.webView.get(), {
        { "https://example.com"_s }
    });

    closeOpenedViewAndCheckOpenerProcess(opener, opened);
}

TEST(SiteIsolation, SameSiteMainFrameNavigationWithCrossSiteIframeThenClosePage)
{
    auto server = serverWithSameSiteGrandchildOfCrossSiteIframe();
    auto [opener, opened] = openerAndOpenedViews(server, @"https://example.com/opener", true, processPoolWithBackForwardCacheDisabled());
    checkSameSiteGrandchildOfCrossSiteIframe(opened.webView.get());

    [opener.webView objectByEvaluatingJavaScript:@"grandchild = w.frames[0][0];"
        "unloadRan = false;"
        "historyLengthThrew = false;"
        "grandchild.addEventListener('unload', () => {"
        "    unloadRan = true;"
        "    try { grandchild.history.length } catch (e) { historyLengthThrew = true }"
        "});"
        "w.location = 'https://example.com/newpage';"];
    [opened.navigationDelegate waitForDidFinishNavigation];

    EXPECT_TRUE([[opener.webView objectByEvaluatingJavaScript:@"unloadRan"] boolValue]);
    EXPECT_FALSE([[opener.webView objectByEvaluatingJavaScript:@"historyLengthThrew"] boolValue]);
    EXPECT_TRUE([[opener.webView objectByEvaluatingJavaScript:@"grandchild.closed"] boolValue]);

    checkFrameTreesInProcesses(opened.webView.get(), {
        { "https://example.com"_s }
    });

    closeOpenedViewAndCheckOpenerProcess(opener, opened);
}

TEST(SiteIsolation, ClosePageWithSameSiteGrandchildOfCrossSiteIframe)
{
    auto server = serverWithSameSiteGrandchildOfCrossSiteIframe();
    auto [opener, opened] = openerAndOpenedViews(server, @"https://example.com/opener");
    checkSameSiteGrandchildOfCrossSiteIframe(opened.webView.get());

    [opener.webView objectByEvaluatingJavaScript:@"unloadRan = false;"
        "w.frames[0][0].addEventListener('unload', () => { unloadRan = true });"];

    closeOpenedViewAndCheckOpenerProcess(opener, opened);
    EXPECT_TRUE([[opener.webView objectByEvaluatingJavaScript:@"unloadRan"] boolValue]);
}

TEST(SiteIsolation, RemoveCrossSiteIframeWithHiddenSameSiteGrandchild)
{
    HTTPServer server({
        { "/example"_s, { "<iframe src='https://webkit.org/child'></iframe><iframe src='https://webkit.org/other'></iframe>"_s } },
        { "/child"_s, { "<iframe style='display:none' src='https://example.com/grandchild'></iframe>"_s } },
        { "/other"_s, { "hi"_s } },
        { "/grandchild"_s, { "hi"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server);

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    [navigationDelegate waitForDidFinishNavigation];

    checkFrameTreesInProcesses(webView.get(), {
        { "https://example.com"_s,
            { { RemoteFrame, { { "https://example.com"_s } } }, { RemoteFrame } }
        }, { RemoteFrame,
            { { "https://webkit.org"_s, { { RemoteFrame } } }, { "https://webkit.org"_s } }
        }
    });

    [webView objectByEvaluatingJavaScript:@"document.querySelector('iframe').remove()"];

    checkFrameTreesInProcesses(webView.get(), {
        { "https://example.com"_s, { { RemoteFrame } } },
        { RemoteFrame, { { "https://webkit.org"_s } } }
    });
}

TEST(SiteIsolation, RemoveCrossSiteIframeWhoseChildIsNavigatingToTheMainFrameSite)
{
    HTTPServer server({
        { "/opener"_s, { "<script>w = window.open('https://example.com/main')</script>"_s } },
        { "/main"_s, { "<iframe src='https://webkit.org/child'></iframe>"_s } },
        { "/child"_s, { "<iframe src='https://apple.com/grandchild'></iframe>"_s } },
        { "/grandchild"_s, { "hi"_s } },
        { "/never_respond"_s, { HTTPResponse::Behavior::NeverSendResponse } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [opener, opened] = openerAndOpenedViews(server, @"https://example.com/opener");

    [opened.webView objectByEvaluatingJavaScript:@"frames[0][0].location = 'https://example.com/never_respond'"];
    while (server.totalRequests() < 5u)
        Util::spinRunLoop();

    [opened.webView objectByEvaluatingJavaScript:@"document.querySelector('iframe').remove()"];

    closeOpenedViewAndCheckOpenerProcess(opener, opened);
}

TEST(SiteIsolation, RemoveCrossSiteIframeWithSameSiteDescendantBelowAnotherSite)
{
    HTTPServer server({
        { "/opener"_s, { "<script>w = window.open('https://example.com/main')</script>"_s } },
        { "/main"_s, { "<iframe src='https://webkit.org/child'></iframe>"_s } },
        { "/child"_s, { "<iframe src='https://apple.com/grandchild'></iframe>"_s } },
        { "/grandchild"_s, { "<iframe src='https://example.com/greatgrandchild'></iframe>"_s } },
        { "/greatgrandchild"_s, { "hi"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [opener, opened] = openerAndOpenedViews(server, @"https://example.com/opener");
    while (![[opened.webView objectByEvaluatingJavaScript:@"frames[0][0].length === 1"] boolValue])
        Util::spinRunLoop();

    NSDictionary *result = [opened.webView objectByEvaluatingJavaScript:@"(() => {"
        "    let innermost = frames[0][0][0];"
        "    let unloadRan = false;"
        "    innermost.addEventListener('unload', () => { unloadRan = true });"
        "    document.querySelector('iframe').remove();"
        "    return { unloadRan, closed: innermost.closed };"
        "})()"];

    EXPECT_TRUE([result[@"unloadRan"] boolValue]);
    EXPECT_TRUE([result[@"closed"] boolValue]);

    closeOpenedViewAndCheckOpenerProcess(opener, opened);
}

TEST(SiteIsolation, RemoveCrossSiteIframeAgainFromSameSiteGrandchildUnloadHandler)
{
    auto server = serverWithSameSiteGrandchildOfCrossSiteIframe();
    auto [opener, opened] = openerAndOpenedViews(server, @"https://example.com/opener");

    [opened.webView objectByEvaluatingJavaScript:@"(() => {"
        "    let iframe = document.querySelector('iframe');"
        "    frames[0][0].addEventListener('unload', () => { iframe.remove() });"
        "    try { iframe.remove() } catch (e) { }"
        "})()"];

    closeOpenedViewAndCheckOpenerProcess(opener, opened);
}

TEST(SiteIsolation, UnloadOrderOfSameSiteChildAndGrandchildUnderCrossSiteParent)
{
    HTTPServer server({
        { "/top"_s, { "<iframe src='https://example.com/child'></iframe>"_s } },
        { "/child"_s, { "<script>addEventListener('unload', () => { window.webkit.messageHandlers.testHandler.postMessage('child') })</script><iframe src='https://example.com/grandchild'></iframe>"_s } },
        { "/grandchild"_s, { "<script>addEventListener('unload', () => { window.webkit.messageHandlers.testHandler.postMessage('grandchild') })</script>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr messageHandler = adoptNS([TestMessageHandler new]);
    RetainPtr configuration = server.httpsProxyConfiguration();
    [[configuration userContentController] addScriptMessageHandler:messageHandler.get() name:@"testHandler"];
    enableUnloadEvent(configuration.get());
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(configuration.get(), CGRectZero, true);
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://webkit.org/top"]]];
    [navigationDelegate waitForDidFinishNavigation];
    while (![[webView objectByEvaluatingJavaScript:@"frames[0].length === 1"] boolValue])
        Util::spinRunLoop();

    [webView objectByEvaluatingJavaScript:@"document.querySelector('iframe').remove()"];
    while ([[messageHandler receivedMessages] count] < 2u)
        Util::spinRunLoop();

    EXPECT_WK_STREQ([[messageHandler receivedMessages] componentsJoinedByString:@","], "child,grandchild");
}

TEST(SiteIsolation, ProvisionalLoadFailure)
{
    HTTPServer server({
        { "/example"_s, { "<iframe src='https://webkit.org/webkit'></iframe>"_s } },
        { "/webkit"_s, { HTTPResponse::Behavior::TerminateConnectionAfterReceivingRequest } },
        { "/apple"_s,  { "hello"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server);

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    [navigationDelegate waitForDidFinishNavigation];
    checkFrameTreesInProcesses(webView.get(), {
        { "https://example.com"_s, { { "https://example.com"_s } } }
    });

    [webView evaluateJavaScript:@"var iframe = document.createElement('iframe');document.body.appendChild(iframe);iframe.src = 'https://apple.com/apple'" completionHandler:nil];
    Vector<ExpectedFrameTree> expectedFrameTreesAfterAddingApple { {
        "https://example.com"_s, { { "https://example.com"_s }, { RemoteFrame } }
    }, {
        RemoteFrame, { { RemoteFrame }, { "https://apple.com"_s } }
    } };
    while (!frameTreesMatch(frameTrees(webView.get()).get(), Vector<ExpectedFrameTree> { expectedFrameTreesAfterAddingApple }))
        Util::spinRunLoop();

    [webView evaluateJavaScript:@"iframe.onload = alert('done');iframe.src = 'https://webkit.org/webkit'" completionHandler:nil];

    EXPECT_WK_STREQ([webView _test_waitForAlert], "done");
    checkFrameTreesInProcesses(webView.get(), WTF::move(expectedFrameTreesAfterAddingApple));
}

TEST(SiteIsolation, MultipleReloads)
{
    HTTPServer server({
        { "/example"_s, { "<iframe src='https://webkit.org/webkit'></iframe>"_s } },
        { "/webkit"_s,  { "hello"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server);

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    [navigationDelegate waitForDidFinishNavigation];
    checkFrameTreesInProcesses(webView.get(), {
        { "https://example.com"_s, { { RemoteFrame } } },
        { RemoteFrame, { { "https://webkit.org"_s } } }
    });

    [webView reload];
    Util::runFor(0.1_s);
    [webView reload];
    [navigationDelegate waitForDidFinishNavigation];
    checkFrameTreesInProcesses(webView.get(), {
        { "https://example.com"_s, { { RemoteFrame } } },
        { RemoteFrame, { { "https://webkit.org"_s } } }
    });
}

} // namespace TestWebKitAPI

#if PLATFORM(MAC)
namespace TestWebKitAPI {

TEST(SiteIsolation, GeneratesPageLoadTimingAfterOnUnloadFetch)
{
    // FIXME: this is a bit more convoluted than it needs to be due to didGeneratePageLoadTiming not working unless the page has at least one subresource load.
    HTTPServer server({
        { "/1"_s, { "<iframe src='https://example.com/iframe'></iframe><script src='/script'></script> 1"_s } },
        { "/2"_s, { "<iframe src='https://example.com/iframe'></iframe><script src='/script'></script> 2"_s } },
        { "/iframe"_s, { "<script>window.addEventListener('unload', () => fetch('/foobar', { keepalive: true }))</script> <script src='/script'></script>"_s } },
        { "/foobar"_s, { "foobar"_s } },
        { "/script"_s, { "console.log('hello from script')"_s } },
    }, HTTPServer::Protocol::HttpsProxy);

    __block bool didGeneratePageLoadTiming = false;

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server, CGRectMake(0, 0, 400, 400));
    navigationDelegate.get().didGeneratePageLoadTiming = ^(_WKPageLoadTiming *timing) {
        if (timing)
            didGeneratePageLoadTiming = true;
    };

    RetainPtr window = adoptNS([[NSWindow alloc] initWithContentRect:NSMakeRect(0, 0, 400, 400) styleMask:0 backing:NSBackingStoreBuffered defer:NO]);
    [window.get().contentView addSubview:webView.get()];

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://webkit.org/1"]]];
    [navigationDelegate waitForDidFinishNavigation];

    checkFrameTreesInProcesses(webView.get(), {
        { "https://webkit.org"_s, { { RemoteFrame } } },
        { RemoteFrame, { { "https://example.com"_s } } }
    });

    for (int i = 0; i < 20 && !didGeneratePageLoadTiming; i++)
        TestWebKitAPI::Util::runFor(0.1_s);

    EXPECT_TRUE(didGeneratePageLoadTiming);
    didGeneratePageLoadTiming = false;

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://webkit.org/2"]]];
    [navigationDelegate waitForDidFinishNavigation];

    checkFrameTreesInProcesses(webView.get(), {
        { "https://webkit.org"_s, { { RemoteFrame } } },
        { RemoteFrame, { { "https://example.com"_s } } }
    });

    for (int i = 0; i < 20 && !didGeneratePageLoadTiming; i++)
        TestWebKitAPI::Util::runFor(0.1_s);

    EXPECT_TRUE(didGeneratePageLoadTiming);
}

// AfterMainFrameCommitBeforeFirstPaint holds the new page's body after its first bytes, so the
// subframe commit reaches the main frame process while the new page still waits for its first
// meaningful paint.
enum class SubframeCommit : uint8_t { BeforeMainFrameCommit, AfterMainFrameCommit, AfterMainFrameCommitBeforeFirstPaint };

// SameSite moves the same-site iframe from the main frame process into the shared process.
// CrossSite moves the cross-site iframe from the shared process into the main frame process.
enum class SwappedSubframe : bool { SameSite, CrossSite };

static void runSubframeSwapDuringSameSiteMainFrameNavigation(SubframeCommit subframeCommit, SwappedSubframe swappedSubframe = SwappedSubframe::SameSite)
{
    bool swapsSameSiteSubframe = swappedSubframe == SwappedSubframe::SameSite;
    auto subframeTargetPath = swapsSameSiteSubframe ? "/c"_s : "/frame2"_s;
    NSString *subframeTargetURL = swapsSameSiteSubframe ? @"https://c.com/c" : @"https://a.com/frame2";

    auto responseBody = [](StringView path) -> String {
        if (path == "/1"_s)
            return "<iframe id='same-site' src='https://a.com/frame'></iframe><iframe id='cross-site' src='https://b.com/b'></iframe><script src='/script'></script><p>first page</p>"_s;
        if (path == "/2"_s)
            return "<script src='/script'></script><div style='width:300px;height:300px;background:blue'></div><p>second page</p>"_s;
        if (path == "/script"_s)
            return "console.log('script')"_s;
        return "subframe"_s;
    };

    HashSet<String> pathsToHold;
    if (subframeCommit != SubframeCommit::BeforeMainFrameCommit)
        pathsToHold.add(subframeTargetPath);
    if (subframeCommit == SubframeCommit::AfterMainFrameCommitBeforeFirstPaint)
        pathsToHold.add("/2"_s);
    struct HeldResponse {
        String path;
        Connection connection;
        Vector<uint8_t> bytesToSend;
    };
    Vector<HeldResponse> heldResponses;
    Function<void()> navigateSubframe;
    Function<void(Connection)> respond;
    respond = [&](Connection connection) {
        connection.receiveHTTPRequest([&, connection](Vector<char>&& request) {
            if (request.isEmpty())
                return;
            auto path = HTTPServer::parsePath(request);
            if (pathsToHold.remove(path)) {
                if (path != "/2"_s) {
                    heldResponses.append({ path, connection, HTTPResponse(responseBody(path)).serialize() });
                    return;
                }
                // Send a visually empty start of the page, so the main frame commits but can't paint yet.
                auto prefix = "<html><body>"_s;
                auto body = makeString(prefix, responseBody(path));
                connection.send(makeString("HTTP/1.1 200 OK\r\nContent-Type: text/html\r\nContent-Length: "_s, body.length(), "\r\n\r\n"_s, prefix));
                heldResponses.append({ path, connection, utf8Bytes(responseBody(path)) });
                return;
            }
            connection.send(HTTPResponse(responseBody(path)).serialize(), [&, connection] {
                respond(connection);
            });
        });
    };
    auto isHeld = [&](const String& path) {
        return heldResponses.containsIf([&](auto& held) {
            return held.path == path;
        });
    };
    auto releaseHeldResponse = [&](const String& path) {
        auto index = heldResponses.findIf([&](auto& held) {
            return held.path == path;
        });
        if (index == notFound)
            return;
        auto held = heldResponses[index];
        heldResponses.removeAt(index);
        held.connection.send(WTF::move(held.bytesToSend), [&, connection = held.connection] {
            respond(connection);
        });
    };
    HTTPServer server([&](Connection connection) {
        respond(connection);
    }, HTTPServer::Protocol::HttpsProxy);

    auto *configuration = server.httpsProxyConfiguration();
    setFeatureEnabled(configuration, @"SiteIsolationSharedProcessEnabled", true);
    setFeatureEnabled(configuration, @"MultiProcessBackForwardCacheEnabled", true);
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(configuration, CGRectMake(0, 0, 400, 400));

    RetainPtr window = adoptNS([[NSWindow alloc] initWithContentRect:NSMakeRect(0, 0, 400, 400) styleMask:0 backing:NSBackingStoreBuffered defer:NO]);
    [window.get().contentView addSubview:webView.get()];

    bool mainFrameCommitted { false };
    bool subframeCommitted { false };
    bool mainFrameFinished { false };
    bool didFirstVisuallyNonEmptyLayout { false };
    bool didFirstMeaningfulPaint { false };
    bool didGeneratePageLoadTiming { false };
    pid_t subframePID { 0 };
    RetainPtr<NSMutableArray<NSString *>> commitOrder = adoptNS([NSMutableArray new]);
    BlockPtr<void(WKNavigationResponsePolicy)> heldDecision;

    [webView _setObservedRenderingProgressEvents:_WKRenderingProgressEventFirstVisuallyNonEmptyLayout | _WKRenderingProgressEventFirstMeaningfulPaint];
    navigationDelegate.get().renderingProgressDidChange = makeBlockPtr([&](WKWebView *, _WKRenderingProgressEvents events) {
        if (!mainFrameCommitted)
            return;
        if (events & _WKRenderingProgressEventFirstVisuallyNonEmptyLayout)
            didFirstVisuallyNonEmptyLayout = true;
        if (events & _WKRenderingProgressEventFirstMeaningfulPaint)
            didFirstMeaningfulPaint = true;
    }).get();
    navigationDelegate.get().didGeneratePageLoadTiming = makeBlockPtr([&](_WKPageLoadTiming *timing) {
        if (timing)
            didGeneratePageLoadTiming = true;
    }).get();

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://a.com/1"]]];
    [navigationDelegate waitForDidFinishNavigation];

    Vector<ExpectedFrameTree> expectedBefore {
        { "https://a.com"_s, { { "https://a.com"_s }, { RemoteFrame } } },
        { RemoteFrame, { { RemoteFrame }, { "https://b.com"_s } } },
    };
    EXPECT_TRUE(Util::waitFor([&] {
        return frameTreesMatch(frameTrees(webView.get()).get(), Vector<ExpectedFrameTree> { expectedBefore });
    }));
    checkFrameTreesInProcesses(webView.get(), WTF::move(expectedBefore));
    pid_t mainFramePID = [webView _webProcessIdentifier];
    pid_t sharedPID = findFramePID(frameTrees(webView.get()).get(), FrameType::Remote);
    EXPECT_NE(mainFramePID, sharedPID);

    EXPECT_TRUE(Util::waitFor([&] {
        return didGeneratePageLoadTiming;
    }, 20));
    didGeneratePageLoadTiming = false;
    [webView stringByEvaluatingJavaScript:@"window.marker = 'first page'"];

    navigationDelegate.get().decidePolicyForNavigationResponse = makeBlockPtr([&](WKNavigationResponse *response, void (^decisionHandler)(WKNavigationResponsePolicy)) {
        NSURL *url = response.response.URL;
        if (subframeCommit == SubframeCommit::BeforeMainFrameCommit && response.forMainFrame && [url.absoluteString isEqualToString:@"https://a.com/2"]) {
            heldDecision = makeBlockPtr(decisionHandler);
            return;
        }
        decisionHandler(WKNavigationResponsePolicyAllow);
    }).get();
    navigationDelegate.get().didCommitLoadWithRequestInFrame = makeBlockPtr([&](WKWebView *, NSURLRequest *request, WKFrameInfo *frame) {
        if (frame.isMainFrame) {
            if ([request.URL.absoluteString isEqualToString:@"https://a.com/2"]) {
                mainFrameCommitted = true;
                [commitOrder addObject:@"main"];
            }
            return;
        }
        if ([request.URL.absoluteString isEqualToString:subframeTargetURL]) {
            subframeCommitted = true;
            subframePID = frame._processIdentifier;
            [commitOrder addObject:@"subframe"];
        }
    }).get();
    navigationDelegate.get().didFinishNavigation = makeBlockPtr([&](WKWebView *, WKNavigation *) {
        mainFrameFinished = true;
    }).get();

    navigateSubframe = [&] {
        NSString *script = [NSString stringWithFormat:@"document.getElementById('%@').src = '%@'", swapsSameSiteSubframe ? @"same-site" : @"cross-site", subframeTargetURL];
        [webView evaluateJavaScript:script completionHandler:nil];
    };
    if (subframeCommit == SubframeCommit::BeforeMainFrameCommit) {
        [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://a.com/2"]]];
        EXPECT_TRUE(Util::waitFor([&] {
            return !!heldDecision;
        }, 50));
        navigateSubframe();
        EXPECT_TRUE(Util::waitFor([&] {
            return subframeCommitted;
        }, 50));
        if (auto decision = std::exchange(heldDecision, nullptr))
            decision(WKNavigationResponsePolicyAllow);
    } else {
        navigateSubframe();
        EXPECT_TRUE(Util::waitFor([&] {
            return isHeld(subframeTargetPath);
        }, 50));
        [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://a.com/2"]]];
        EXPECT_TRUE(Util::waitFor([&] {
            return mainFrameCommitted;
        }, 50));
        releaseHeldResponse(subframeTargetPath);
        EXPECT_TRUE(Util::waitFor([&] {
            return subframeCommitted;
        }, 50));
        if (subframeCommit == SubframeCommit::AfterMainFrameCommitBeforeFirstPaint) {
            EXPECT_TRUE(isHeld("/2"_s));
            EXPECT_FALSE(didFirstMeaningfulPaint);
            releaseHeldResponse("/2"_s);
        }
    }

    EXPECT_TRUE(Util::waitFor([&] {
        return mainFrameFinished;
    }, 50));

    EXPECT_WK_STREQ(subframeCommit == SubframeCommit::BeforeMainFrameCommit ? @"subframe,main" : @"main,subframe", [commitOrder componentsJoinedByString:@","]);
    EXPECT_EQ(subframePID, swapsSameSiteSubframe ? sharedPID : mainFramePID);
    EXPECT_EQ([webView _webProcessIdentifier], mainFramePID);
    EXPECT_WK_STREQ(@"https://a.com/2", [webView URL].absoluteString);

    EXPECT_TRUE(Util::waitFor([&] {
        return didFirstMeaningfulPaint && didGeneratePageLoadTiming;
    }, 50));
    EXPECT_TRUE(didFirstVisuallyNonEmptyLayout);
    EXPECT_TRUE(didFirstMeaningfulPaint);
    EXPECT_TRUE(didGeneratePageLoadTiming);

    navigationDelegate.get().renderingProgressDidChange = nil;
    navigationDelegate.get().didGeneratePageLoadTiming = nil;
    navigationDelegate.get().decidePolicyForNavigationResponse = nil;
    navigationDelegate.get().didCommitLoadWithRequestInFrame = nil;
    navigationDelegate.get().didFinishNavigation = nil;

    if (subframeCommit == SubframeCommit::BeforeMainFrameCommit) {
        checkTopDocumentURLsInBackForwardCacheAtIndex(webView.get(), -1, 2, @"https://a.com/2");
        return;
    }

    // FIXME: The late subframe commit adds a back/forward list entry after a.com/2, so look up and
    // navigate to the first item in the back list instead of using index -1 or going back.
    EXPECT_TRUE(Util::waitFor([&] {
        __block bool done = false;
        __block NSUInteger count = 0;
        auto firstPageIndex = -static_cast<NSInteger>([webView backForwardList].backList.count);
        [webView _topDocumentURLsInBackForwardCacheAtIndexForTesting:firstPageIndex completionHandler:^(NSArray<NSURL *> *topDocumentURLs) {
            count = topDocumentURLs.count;
            done = true;
        }];
        Util::run(&done);
        return !count;
    }, 20));

    [webView goToBackForwardListItem:[webView backForwardList].backList.firstObject];
    [navigationDelegate waitForDidFinishNavigation];
    EXPECT_WK_STREQ(@"https://a.com/1", [webView URL].absoluteString);
    EXPECT_WK_STREQ(@"undefined", [webView stringByEvaluatingJavaScript:@"String(window.marker)"]);
    Vector<ExpectedFrameTree> expectedAfterBack {
        { "https://a.com"_s, { { "https://a.com"_s }, { RemoteFrame } } },
        { RemoteFrame, { { RemoteFrame }, { "https://b.com"_s } } },
    };
    EXPECT_TRUE(Util::waitFor([&] {
        return frameTreesMatch(frameTrees(webView.get()).get(), Vector<ExpectedFrameTree> { expectedAfterBack });
    }));
    checkFrameTreesInProcesses(webView.get(), WTF::move(expectedAfterBack));
}

TEST(SiteIsolation, SubframeCommitBeforeSameSiteMainFrameCommitStillPaints)
{
    runSubframeSwapDuringSameSiteMainFrameNavigation(SubframeCommit::BeforeMainFrameCommit);
}

TEST(SiteIsolation, SubframeCommitAfterSameSiteMainFrameCommitStillPaints)
{
    runSubframeSwapDuringSameSiteMainFrameNavigation(SubframeCommit::AfterMainFrameCommit);
}

TEST(SiteIsolation, SubframeCommitAfterSameSiteMainFrameCommitBeforeFirstPaintStillPaints)
{
    runSubframeSwapDuringSameSiteMainFrameNavigation(SubframeCommit::AfterMainFrameCommitBeforeFirstPaint);
}

TEST(SiteIsolation, CrossSiteSubframeCommitAfterSameSiteMainFrameCommitStillPaints)
{
    runSubframeSwapDuringSameSiteMainFrameNavigation(SubframeCommit::AfterMainFrameCommit, SwappedSubframe::CrossSite);
}

} // namespace TestWebKitAPI
#endif

namespace TestWebKitAPI {

TEST(SiteIsolation, EvaluateJavaScriptInFrame)
{
    HTTPServer server({
        { "/mainframe"_s, { "<iframe src='https://domain2.com/subframe'></iframe>"_s } },
        { "/subframe"_s, { "<script>test = 'abc';</script>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server);
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://domain1.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];
    EXPECT_WK_STREQ("abc", [webView objectByEvaluatingJavaScript:@"window.test" inFrame:[webView firstChildFrame]]);
}

TEST(SiteIsolation, MainFrameURLAfterFragmentNavigation)
{
    NSString *json = @"["
        "{\"action\":{\"type\":\"block\"},\"trigger\":{\"url-filter\":\"blocked_when_fragment_in_top_url\", \"if-top-url\":[\"fragment\"]}},"
        "{\"action\":{\"type\":\"block\"},\"trigger\":{\"url-filter\":\"always_blocked\", \"if-top-url\":[\"http\"]}}"
    "]";
    __block bool doneRemoving { false };
    [WKContentRuleListStore.defaultStore removeContentRuleListForIdentifier:@"Identifier" completionHandler:^(NSError *error) {
        doneRemoving = true;
    }];
    Util::run(&doneRemoving);
    __block RetainPtr<WKContentRuleList> list;
    [WKContentRuleListStore.defaultStore compileContentRuleListForIdentifier:@"Identifier" encodedContentRuleList:json completionHandler:^(WKContentRuleList *ruleList, NSError *error) {
        list = ruleList;
    }];
    while (!list)
        Util::spinRunLoop();

    HTTPServer server({
        { "/example"_s, { "<iframe src='https://webkit.org/webkit'></iframe>"_s } },
        { "/webkit"_s, { "hi"_s } },
        { "/blocked_when_fragment_in_top_url"_s, { "loaded successfully"_s } },
        { "/always_blocked"_s, { "loaded successfully"_s } },
    }, HTTPServer::Protocol::HttpsProxy);
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server);
    [webView.get().configuration.userContentController addContentRuleList:list.get()];

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    [navigationDelegate waitForDidFinishNavigation];

    auto canLoadURLInIFrame = [childFrame = RetainPtr { [webView firstChildFrame] }, webView = RetainPtr { webView }] (NSString *path) -> bool {
        __block std::optional<bool> loadedSuccessfully;
        [webView callAsyncJavaScript:[NSString stringWithFormat:@"try { let response = await fetch('%@'); return await response.text() } catch (e) { return 'load failed' }", path] arguments:nil inFrame:childFrame.get() inContentWorld:WKContentWorld.pageWorld completionHandler:^(id result, NSError *error) {
            if ([result isEqualToString:@"loaded successfully"])
                loadedSuccessfully = true;
            else if ([result isEqualToString:@"load failed"])
                loadedSuccessfully = false;
            else
                EXPECT_FALSE(true);
        }];
        while (!loadedSuccessfully)
            Util::spinRunLoop();
        return *loadedSuccessfully;
    };
    EXPECT_TRUE(canLoadURLInIFrame(@"/blocked_when_fragment_in_top_url"));
    EXPECT_FALSE(canLoadURLInIFrame(@"/always_blocked"));

    [webView evaluateJavaScript:@"window.location = '#fragment'" completionHandler:nil];
    while (![webView.get().URL.fragment isEqualToString:@"fragment"])
        Util::spinRunLoop();

    EXPECT_FALSE(canLoadURLInIFrame(@"/blocked_when_fragment_in_top_url"));
    EXPECT_FALSE(canLoadURLInIFrame(@"/always_blocked"));
}

TEST(SiteIsolation, LoadRequestOnOpenerWebView)
{
    HTTPServer server({
        { "/example"_s, { "<script>w = window.open('https://webkit.org/webkit')</script>"_s } },
        { "/webkit"_s, { ""_s } }
    }, HTTPServer::Protocol::HttpsProxy);
    auto [opener, opened] = openerAndOpenedViews(server);
    [opener.webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://apple.com/webkit"]]];
    [opener.navigationDelegate waitForDidFinishNavigation];
    checkFrameTreesInProcesses(opener.webView.get(), { { "https://apple.com"_s } });
    checkFrameTreesInProcesses(opened.webView.get(), { { "https://webkit.org"_s } });
}

TEST(SiteIsolation, LoadRequestOnOpenedWebView)
{
    HTTPServer server({
        { "/example"_s, { "<script>w = window.open('https://webkit.org/webkit')</script>"_s } },
        { "/webkit"_s, { ""_s } }
    }, HTTPServer::Protocol::HttpsProxy);
    auto [opener, opened] = openerAndOpenedViews(server);
    [opened.webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://apple.com/webkit"]]];
    [opened.navigationDelegate waitForDidFinishNavigation];
    checkFrameTreesInProcesses(opened.webView.get(), { { "https://apple.com"_s } });
    checkFrameTreesInProcesses(opener.webView.get(), { { "https://example.com"_s } });
}

TEST(SiteIsolation, CancelNavigationResponseForLoadRequestOnOpenerWebView)
{
    HTTPServer server({
        { "/example"_s, { "<script>w = window.open('https://webkit.org/webkit')</script>"_s } },
        { "/webkit"_s, { "hi"_s } },
        { "/apple"_s, { "hi"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr processPoolConfiguration = adoptNS([[_WKProcessPoolConfiguration alloc] init]);
    processPoolConfiguration.get().usesWebProcessCache = YES;
    processPoolConfiguration.get().pageCacheEnabled = NO;
    RetainPtr processPool = adoptNS([[WKProcessPool alloc] _initWithConfiguration:processPoolConfiguration.get()]);

    RetainPtr configuration = server.httpsProxyConfiguration();
    [configuration setProcessPool:processPool.get()];
    enableSiteIsolation(configuration.get());
    configuration.get().preferences.javaScriptCanOpenWindowsAutomatically = YES;

    RetainPtr openerNavigationDelegate = adoptNS([TestNavigationDelegate new]);
    [openerNavigationDelegate allowAnyTLSCertificate];
    RetainPtr openedNavigationDelegate = adoptNS([TestNavigationDelegate new]);
    [openedNavigationDelegate allowAnyTLSCertificate];

    __block RetainPtr<TestWKWebView> opened;
    RetainPtr uiDelegate = adoptNS([TestUIDelegate new]);
    uiDelegate.get().createWebViewWithConfiguration = ^(WKWebViewConfiguration *configuration, WKNavigationAction *, WKWindowFeatures *) {
        opened = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectZero configuration:configuration]);
        opened.get().navigationDelegate = openedNavigationDelegate.get();
        return opened.get();
    };

    RetainPtr opener = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectMake(0, 0, 800, 600) configuration:configuration.get()]);
    opener.get().navigationDelegate = openerNavigationDelegate.get();
    opener.get().UIDelegate = uiDelegate.get();
    [opener loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    while (!opened)
        Util::spinRunLoop();
    [openedNavigationDelegate waitForDidFinishNavigation];
    checkFrameTreesInProcesses(opener.get(), { { "https://example.com"_s }, { RemoteFrame } });
    checkFrameTreesInProcesses(opened.get(), { { RemoteFrame }, { "https://webkit.org"_s } });

    __block pid_t provisionalProcessIdentifier = 0;
    openerNavigationDelegate.get().decidePolicyForNavigationResponse = ^(WKNavigationResponse *, void (^completionHandler)(WKNavigationResponsePolicy)) {
        provisionalProcessIdentifier = [opener _provisionalWebProcessIdentifier];
        completionHandler(WKNavigationResponsePolicyCancel);
    };
    [opener loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://apple.com/apple"]]];
    [openerNavigationDelegate waitForDidFailProvisionalNavigation];
    EXPECT_NE(provisionalProcessIdentifier, 0);
    EXPECT_NE(provisionalProcessIdentifier, [opener _webProcessIdentifier]);

    EXPECT_TRUE(Util::waitFor(^{
        return [processPool _processCacheSize] == 1;
    }));
    checkFrameTreesInProcesses(opener.get(), { { "https://example.com"_s }, { RemoteFrame } });
    checkFrameTreesInProcesses(opened.get(), { { RemoteFrame }, { "https://webkit.org"_s } });

    openerNavigationDelegate.get().decidePolicyForNavigationResponse = nil;
    [opener loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://apple.com/apple"]]];
    [openerNavigationDelegate waitForDidFinishNavigation];
    EXPECT_EQ([opener _webProcessIdentifier], provisionalProcessIdentifier);
    checkFrameTreesInProcesses(opener.get(), { { "https://apple.com"_s } });
    checkFrameTreesInProcesses(opened.get(), { { "https://webkit.org"_s } });
}

} // namespace TestWebKitAPI

#if PLATFORM(MAC)
namespace TestWebKitAPI {

TEST(SiteIsolation, PopunderPreventedByConsumedAction)
{
    auto openerHTML = "<script>"
        "window.name = 'opener';"
        "addEventListener('mouseup', () => {"
        "    window.open('https://domain3.com/popup');"
        "    w.focus();"
        "});"
        "let w = window.open('https://domain2.com/opened');"
        "</script>"_s;
    HTTPServer server({
        { "/example"_s, { openerHTML } },
        { "/opened"_s, { ""_s } },
        { "/popup"_s, { ""_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    __block WebViewAndDelegates opener;
    __block WebViewAndDelegates opened;
    __block RetainPtr<TestWKWebView> popupWebView;
    __block RetainPtr<TestNavigationDelegate> popupNavigationDelegate;
    __block int windowOpenCount = 0;
    opener.navigationDelegate = adoptNS([TestNavigationDelegate new]);
    [opener.navigationDelegate allowAnyTLSCertificate];
    auto configuration = server.httpsProxyConfiguration();
    enableSiteIsolation(configuration);
    opener.webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configuration]);
    opener.webView.get().navigationDelegate = opener.navigationDelegate.get();
    opener.uiDelegate = adoptNS([TestUIDelegate new]);
    opener.uiDelegate.get().createWebViewWithConfiguration = ^(WKWebViewConfiguration *configuration, WKNavigationAction *navigationAction, WKWindowFeatures *) {
        enableSiteIsolation(configuration);
        if (!windowOpenCount++) {
            // First window.open: the pre-opened cross-origin window.
            opened.webView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectZero configuration:configuration]);
            opened.navigationDelegate = adoptNS([TestNavigationDelegate new]);
            [opened.navigationDelegate allowAnyTLSCertificate];
            opened.uiDelegate = adoptNS([TestUIDelegate new]);
            opened.webView.get().navigationDelegate = opened.navigationDelegate.get();
            opened.webView.get().UIDelegate = opened.uiDelegate.get();
            return opened.webView.get();
        }
        // Second window.open (the popup): consume the gesture.
        [navigationAction._userInitiatedAction consume];
        popupNavigationDelegate = adoptNS([TestNavigationDelegate new]);
        [popupNavigationDelegate allowAnyTLSCertificate];
        popupWebView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configuration]);
        [popupWebView setNavigationDelegate:popupNavigationDelegate.get()];
        return popupWebView.get();
    };
    [opener.webView setUIDelegate:opener.uiDelegate.get()];
    opener.webView.get().configuration.preferences.javaScriptCanOpenWindowsAutomatically = YES;
    [opener.webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    while (!opened.webView)
        Util::spinRunLoop();
    [opened.navigationDelegate waitForDidFinishNavigation];

    __block bool focusCalled = false;
    [opened.uiDelegate setFocusWebView:^(WKWebView *) {
        focusCalled = true;
    }];

    [opener.webView mouseDownAtPoint:CGPointMake(50, 50) simulatePressure:NO];
    [opener.webView mouseUpAtPoint:CGPointMake(50, 50)];
    [opener.webView waitForPendingMouseEvents];
    while (!popupWebView)
        Util::spinRunLoop();

    // The popup was created, but w.focus() on the cross-origin window should NOT
    // have called the focus delegate because the user gesture was already consumed
    // during popup creation. This exercises the FocusRemoteFrame IPC path.
    EXPECT_FALSE(focusCalled);
}

} // namespace TestWebKitAPI
#endif

namespace TestWebKitAPI {

TEST(SiteIsolation, NavigateOpener)
{
    HTTPServer server({
        { "/example"_s, { "<script>w = window.open('https://webkit.org/webkit')</script>"_s } },
        { "/webkit"_s, { "hi"_s } },
        { "/webkit2"_s, { "hi"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [opener, opened] = openerAndOpenedViews(server);
    [opened.webView evaluateJavaScript:@"const originalOpener = window.opener;" completionHandler:nil];
    [opened.webView evaluateJavaScript:@"opener.location = '/webkit2'" completionHandler:nil];
    [opener.navigationDelegate waitForDidFinishNavigation];
    EXPECT_EQ(opened.webView.get()._webProcessIdentifier, opener.webView.get()._webProcessIdentifier);
    checkFrameTreesInProcesses(opener.webView.get(), { { "https://webkit.org"_s } });
    checkFrameTreesInProcesses(opened.webView.get(), { { "https://webkit.org"_s } });

    __block bool done { false };
    [opened.webView evaluateJavaScript:@"originalOpener === window.opener" completionHandler:^(id result, NSError *) {
        EXPECT_TRUE([result boolValue]);
        done = true;
    }];
    Util::run(&done);

    [opened.webView evaluateJavaScript:@"opener.location = '/webkit'" completionHandler:nil];
    [opener.navigationDelegate waitForDidFinishNavigation];
    EXPECT_EQ(opened.webView.get()._webProcessIdentifier, opener.webView.get()._webProcessIdentifier);
    checkFrameTreesInProcesses(opener.webView.get(), { { "https://webkit.org"_s } });
    checkFrameTreesInProcesses(opened.webView.get(), { { "https://webkit.org"_s } });

    done = false;
    [opened.webView evaluateJavaScript:@"originalOpener === window.opener" completionHandler:^(id result, NSError *) {
        EXPECT_TRUE([result boolValue]);
        done = true;
    }];
    Util::run(&done);
}

TEST(SiteIsolation, NavigateOpenerWindowCrossSite)
{
    HTTPServer server({
        { "/example"_s, { "<script>w = window.open('https://example.com/text')</script>"_s } },
        { "/text"_s, { "hi"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [opener, opened] = openerAndOpenedViews(server, @"https://example.com/example");
    [opened.webView evaluateJavaScript:@"alert(!!window.opener)" completionHandler:nil];
    EXPECT_WK_STREQ([opened.uiDelegate waitForAlert], "true");

    [opener.webView evaluateJavaScript:@"window.location = 'https://webkit.org/text'" completionHandler:nil];
    [opener.navigationDelegate waitForDidFinishNavigation];

    [opened.webView evaluateJavaScript:@"alert(!!window.opener)" completionHandler:nil];
    EXPECT_WK_STREQ([opened.uiDelegate waitForAlert], "true");
}

TEST(SiteIsolation, NavigateOpenedWindowCrossSiteAfterDisowningOpener)
{
    HTTPServer server({
        { "/example"_s, { "<script>w = window.open('https://example.com/text')</script>"_s } },
        { "/text"_s, { "hi"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [opener, opened] = openerAndOpenedViews(server, @"https://example.com/example");
    [opened.webView evaluateJavaScript:@"alert(!!window.opener)" completionHandler:nil];
    EXPECT_WK_STREQ([opened.uiDelegate waitForAlert], "true");

    // Opened window disowns opener.
    [opened.webView evaluateJavaScript:@"window.opener = null; alert(!!window.opener)" completionHandler:nil];
    EXPECT_WK_STREQ([opened.uiDelegate waitForAlert], "false");

    [opener.webView evaluateJavaScript:@"alert(!!w.opener)" completionHandler:nil];
    EXPECT_WK_STREQ([opener.uiDelegate waitForAlert], "false");

    // Opened window performs cross-site navigation.
    [opened.webView evaluateJavaScript:@"window.location = 'https://webkit.org/text'" completionHandler:nil];
    [opened.navigationDelegate waitForDidFinishNavigation];

    [opened.webView evaluateJavaScript:@"alert(!!window.opener)" completionHandler:nil];
    EXPECT_WK_STREQ([opened.uiDelegate waitForAlert], "false");
}

TEST(SiteIsolation, NavigateOpenerToProvisionalNavigationFailure)
{
    HTTPServer server({
        { "/example"_s, { "<script>w = window.open('https://webkit.org/webkit')</script>"_s } },
        { "/webkit"_s, { "hi"_s } },
        { "/terminate"_s, { HTTPResponse::Behavior::TerminateConnectionAfterReceivingRequest } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [opener, opened] = openerAndOpenedViews(server);
    checkFrameTreesInProcesses(opener.webView.get(), { { "https://example.com"_s }, { RemoteFrame } });
    checkFrameTreesInProcesses(opened.webView.get(), { { RemoteFrame }, { "https://webkit.org"_s } });

    [opened.webView evaluateJavaScript:@"opener.location = 'https://webkit.org/terminate'" completionHandler:nil];
    [opener.navigationDelegate waitForDidFailProvisionalNavigation];
    EXPECT_NE(opened.webView.get()._webProcessIdentifier, opener.webView.get()._webProcessIdentifier);
    checkFrameTreesInProcesses(opener.webView.get(), { { "https://example.com"_s }, { RemoteFrame } });
    checkFrameTreesInProcesses(opened.webView.get(), { { RemoteFrame }, { "https://webkit.org"_s } });

    [opened.webView evaluateJavaScript:@"opener.location = 'https://example.com/terminate'" completionHandler:nil];
    [opener.navigationDelegate waitForDidFailProvisionalNavigation];
    EXPECT_NE(opened.webView.get()._webProcessIdentifier, opener.webView.get()._webProcessIdentifier);
    checkFrameTreesInProcesses(opener.webView.get(), { { "https://example.com"_s }, { RemoteFrame } });
    checkFrameTreesInProcesses(opened.webView.get(), { { RemoteFrame }, { "https://webkit.org"_s } });

    [opened.webView evaluateJavaScript:@"opener.location = 'https://apple.com/terminate'" completionHandler:nil];
    [opener.navigationDelegate waitForDidFailProvisionalNavigation];
    EXPECT_NE(opened.webView.get()._webProcessIdentifier, opener.webView.get()._webProcessIdentifier);
    checkFrameTreesInProcesses(opener.webView.get(), { { "https://example.com"_s }, { RemoteFrame } });
    checkFrameTreesInProcesses(opened.webView.get(), { { RemoteFrame }, { "https://webkit.org"_s } });
}

TEST(SiteIsolation, OpenProvisionalFailure)
{
    HTTPServer server({
        { "/example"_s, { "<script>w = window.open('https://webkit.org/webkit')</script>"_s } },
        { "/webkit"_s, { HTTPResponse::Behavior::TerminateConnectionAfterReceivingRequest } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [opener, opened] = openerAndOpenedViews(server, @"https://example.com/example", false);
    [opened.navigationDelegate waitForDidFailProvisionalNavigation];
    checkFrameTreesInProcesses(opener.webView.get(), { { "https://example.com"_s } });
    checkFrameTreesInProcesses(opened.webView.get(), { { "https://example.com"_s } });
}

TEST(SiteIsolation, NavigateIframeToProvisionalNavigationFailure)
{
    HTTPServer server({
        { "/webkit"_s, { "<iframe id='testiframe' src='https://example.com/example'></iframe>"_s } },
        { "/example"_s, { "hi"_s } },
        { "/redirect_to_example_terminate"_s, { 302, { { "Location"_s, "https://example.com/terminate"_s } }, "redirecting..."_s } },
        { "/redirect_to_webkit_terminate"_s, { 302, { { "Location"_s, "https://webkit.org/terminate"_s } }, "redirecting..."_s } },
        { "/redirect_to_apple_terminate"_s, { 302, { { "Location"_s, "https://apple.com/terminate"_s } }, "redirecting..."_s } },
        { "/terminate"_s, { HTTPResponse::Behavior::TerminateConnectionAfterReceivingRequest } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server);
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://webkit.org/webkit"]]];
    [navigationDelegate waitForDidFinishNavigation];
    checkFrameTreesInProcesses(webView.get(), {
        { "https://webkit.org"_s,
            { { RemoteFrame } }
        }, { RemoteFrame,
            { { "https://example.com"_s } }
        },
    });

    __block bool provisionalLoadFailed { false };
    navigationDelegate.get().didFailProvisionalLoadWithRequestInFrameWithError = ^(WKWebView *, NSURLRequest *, WKFrameInfo *frameInfo, NSError *error) {
        EXPECT_WK_STREQ(error.domain, NSURLErrorDomain);
        EXPECT_EQ(error.code, NSURLErrorNetworkConnectionLost);
        EXPECT_FALSE(frameInfo.isMainFrame);
        provisionalLoadFailed = true;
    };

    __block RetainPtr blockScopeWebView { webView };
    auto checkProvisionalLoadFailure = ^(NSString *url) {
        provisionalLoadFailed = false;
        [blockScopeWebView evaluateJavaScript:[NSString stringWithFormat:@"document.getElementById('testiframe').src = '%@'", url] completionHandler:nil];
        while (!provisionalLoadFailed)
            Util::spinRunLoop();
        checkFrameTreesInProcesses(blockScopeWebView.get(), {
            { "https://webkit.org"_s,
                { { RemoteFrame } }
            }, { RemoteFrame,
                { { "https://example.com"_s } }
            },
        });
    };
    checkProvisionalLoadFailure(@"https://example.com/terminate");
    checkProvisionalLoadFailure(@"https://webkit.org/terminate");
    checkProvisionalLoadFailure(@"https://apple.com/terminate");

    checkProvisionalLoadFailure(@"https://example.com/redirect_to_example_terminate");
    checkProvisionalLoadFailure(@"https://webkit.org/redirect_to_example_terminate");
    checkProvisionalLoadFailure(@"https://apple.com/redirect_to_example_terminate");

    checkProvisionalLoadFailure(@"https://example.com/redirect_to_webkit_terminate");
    checkProvisionalLoadFailure(@"https://webkit.org/redirect_to_webkit_terminate");
    checkProvisionalLoadFailure(@"https://apple.com/redirect_to_webkit_terminate");

    checkProvisionalLoadFailure(@"https://example.com/redirect_to_apple_terminate");
    checkProvisionalLoadFailure(@"https://webkit.org/redirect_to_apple_terminate");
    checkProvisionalLoadFailure(@"https://apple.com/redirect_to_apple_terminate");
}

TEST(SiteIsolation, DrawAfterNavigateToDomainAgain)
{
    HTTPServer server({
        { "/a"_s, { "<iframe src='https://b.com/b'></iframe>"_s } },
        { "/b"_s, { "hi"_s } },
        { "/c"_s, { "hi"_s } },
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server);
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://a.com/a"]]];
    [navigationDelegate waitForDidFinishNavigation];
    checkFrameTreesInProcesses(webView.get(), {
        { "https://a.com"_s,
            { { RemoteFrame } }
        }, { RemoteFrame,
            { { "https://b.com"_s } }
        }
    });

    [webView evaluateJavaScript:@"window.location = 'https://c.com/c'" completionHandler:nil];
    [navigationDelegate waitForDidFinishNavigation];
    // c.com is unrelated to the back/forward-cached a.com and gets a fresh group, so it is a lone tree here.
    checkFrameTreesInProcesses(webView.get(), {
        { "https://c.com"_s }
    });

    [webView evaluateJavaScript:@"window.location = 'https://a.com/a'" completionHandler:nil];
    [navigationDelegate waitForDidFinishNavigation];
    checkFrameTreesInProcesses(webView.get(), {
        { "https://a.com"_s,
            { { RemoteFrame } }
        }, { RemoteFrame,
            { { "https://b.com"_s } }
        }
    });

    [webView waitForNextPresentationUpdate];
}

TEST(SiteIsolation, CancelProvisionalLoad)
{
    HTTPServer server({
        { "/main"_s, {
            "<iframe id='testiframe' src='https://example.com/respond_quickly'></iframe>"
            "<iframe src='https://example.com/respond_quickly'></iframe>"_s
        } },
        { "/respond_quickly"_s, { "hi"_s } },
        { "/never_respond"_s, { HTTPResponse::Behavior::NeverSendResponse } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegateWithoutSharedProcess(server);
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://webkit.org/main"]]];
    [navigationDelegate waitForDidFinishNavigation];
    checkFrameTreesInProcesses(webView.get(), {
        { "https://webkit.org"_s,
            { { RemoteFrame }, { RemoteFrame } }
        }, { RemoteFrame,
            { { "https://example.com"_s }, { "https://example.com"_s } }
        },
    });

    auto checkStateAfterSequentialFrameLoads = [webView = RetainPtr { webView }, navigationDelegate = RetainPtr { navigationDelegate }](NSString *first, NSString *second, Vector<ExpectedFrameTree>&& expectedTrees) {
        [webView evaluateJavaScript:[NSString stringWithFormat:@"i = document.getElementById('testiframe'); i.addEventListener('load', () => { alert('iframe loaded') }); i.src = '%@'; setTimeout(()=>{ i.src = '%@' }, Math.random() * 100)", first, second] completionHandler:nil];
        EXPECT_WK_STREQ([webView _test_waitForAlert], "iframe loaded");
        checkFrameTreesInProcesses(webView.get(), WTF::move(expectedTrees));
    };

    checkStateAfterSequentialFrameLoads(@"https://webkit.org/never_respond", @"https://example.com/respond_quickly", {
        { "https://webkit.org"_s,
            { { RemoteFrame }, { RemoteFrame } }
        }, { RemoteFrame,
            { { "https://example.com"_s }, { "https://example.com"_s } }
        },
    });

    checkStateAfterSequentialFrameLoads(@"https://example.com/never_respond", @"https://webkit.org/respond_quickly", {
        { "https://webkit.org"_s,
            { { RemoteFrame }, { "https://webkit.org"_s } }
        }, { RemoteFrame,
            { { "https://example.com"_s }, { RemoteFrame } }
        },
    });

    checkStateAfterSequentialFrameLoads(@"https://apple.com/never_respond", @"https://webkit.org/respond_quickly", {
        { "https://webkit.org"_s,
            { { RemoteFrame }, { "https://webkit.org"_s } }
        }, { RemoteFrame,
            { { "https://example.com"_s }, { RemoteFrame } }
        },
    });

    checkStateAfterSequentialFrameLoads(@"https://apple.com/never_respond", @"https://example.com/respond_quickly", {
        { "https://webkit.org"_s,
            { { RemoteFrame }, { RemoteFrame } }
        }, { RemoteFrame,
            { { "https://example.com"_s }, { "https://example.com"_s } }
        },
    });

    checkStateAfterSequentialFrameLoads(@"https://apple.com/never_respond", @"https://apple.com/respond_quickly", {
        { "https://webkit.org"_s,
            { { RemoteFrame }, { RemoteFrame } }
        }, { RemoteFrame,
            { { "https://example.com"_s }, { RemoteFrame } }
        }, { RemoteFrame,
            { { RemoteFrame }, { "https://apple.com"_s } }
        }
    });
}

// FIXME: If a provisional load happens in a RemoteFrame with frame children, does anything clear out those
// child frames when the load commits? Probably not. Needs a test.

// FIXME: Add a test that verifies that provisional frames are not accessible via DOMWindow.frames.

// FIXME: Make a test that tries to access its parent that used to be remote during a provisional navigation of
// the parent to that domain to verify that even the main frame uses provisional frames.

TEST(SiteIsolation, OpenThenClose)
{
    HTTPServer server({
        { "/example"_s, { "<script>w = window.open('https://webkit.org/webkit')</script>"_s } },
        { "/webkit"_s, { "hi"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr<WKWebView> retainOpener;
    @autoreleasepool {
        auto [opener, opened] = openerAndOpenedViews(server, @"https://example.com/example", false);
        retainOpener = opener.webView;
    }
}

TEST(SiteIsolation, CustomUserAgent)
{
    HTTPServer server({
        { "/mainframe"_s, { "<iframe src='https://domain2.com/subframe'></iframe>"_s } },
        { "/subframe"_s, { ""_s } }
    }, HTTPServer::Protocol::HttpsProxy);
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server);
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://domain1.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];

    [webView setCustomUserAgent:@"Custom UserAgent"];
    EXPECT_WK_STREQ(@"Custom UserAgent", [webView objectByEvaluatingJavaScript:@"navigator.userAgent" inFrame:[webView firstChildFrame]]);
}

TEST(SiteIsolation, ApplicationNameForUserAgent)
{
    auto mainframeHTML = "<iframe src='https://domain2.com/subframe'></iframe>"_s;
    auto subframeHTML = "<script src='https://domain3.com/request_from_subframe'></script>"_s;
    bool receivedRequestFromSubframe = false;
    HTTPServer server(HTTPServer::UseCoroutines::Yes, [&](Connection connection) -> ConnectionTask {
        while (1) {
            auto request = co_await connection.awaitableReceiveHTTPRequest();
            auto path = HTTPServer::parsePath(request);
            if (path == "/mainframe"_s) {
                co_await connection.awaitableSend(HTTPResponse(mainframeHTML).serialize());
                continue;
            }
            if (path == "/subframe"_s) {
                co_await connection.awaitableSend(HTTPResponse(subframeHTML).serialize());
                continue;
            }
            if (path == "/request_from_subframe"_s) {
                auto headers = String::fromUTF8(request.span()).split("\r\n"_s);
                auto userAgentIndex = headers.findIf([](auto& header) {
                    return header.startsWith("User-Agent:"_s);
                });
                co_await connection.awaitableSend(HTTPResponse(""_s).serialize());
                EXPECT_TRUE(headers[userAgentIndex].endsWith(" Custom UserAgent"_s));
                receivedRequestFromSubframe = true;
                continue;
            }
            EXPECT_FALSE(true);
        }
    }, HTTPServer::Protocol::HttpsProxy);
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server);
    [webView _setApplicationNameForUserAgent:@"Custom UserAgent"];
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://domain1.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];

    EXPECT_TRUE([[webView objectByEvaluatingJavaScript:@"navigator.userAgent" inFrame:[webView firstChildFrame]] hasSuffix:@" Custom UserAgent"]);
    Util::run(&receivedRequestFromSubframe);
}

TEST(SiteIsolation, WebsitePoliciesCustomUserAgent)
{
    auto mainframeHTML = "<iframe src='https://domain2.com/subframe'></iframe>"_s;
    auto subframeHTML = "<script src='https://domain3.com/request_from_subframe'></script>"_s;
    bool receivedRequestFromSubframe = false;
    bool firstRequest = true;
    HTTPServer server(HTTPServer::UseCoroutines::Yes, [&](Connection connection) -> ConnectionTask {
        while (1) {
            auto request = co_await connection.awaitableReceiveHTTPRequest();
            auto path = HTTPServer::parsePath(request);
            if (path == "/mainframe"_s) {
                co_await connection.awaitableSend(HTTPResponse(mainframeHTML).serialize());
                continue;
            }
            if (path == "/subframe"_s) {
                co_await connection.awaitableSend(HTTPResponse(subframeHTML).serialize());
                continue;
            }
            if (path == "/request_from_subframe"_s) {
                auto headers = String::fromUTF8(request.span()).split("\r\n"_s);
                auto userAgentIndex = headers.findIf([](auto& header) {
                    return header.startsWith("User-Agent:"_s);
                });
                co_await connection.awaitableSend(HTTPResponse(""_s).serialize());
                if (firstRequest)
                    EXPECT_TRUE(headers[userAgentIndex] == "User-Agent: Custom UserAgent"_s);
                else
                    EXPECT_TRUE(headers[userAgentIndex] == "User-Agent: Custom UserAgent2"_s);
                receivedRequestFromSubframe = true;
                firstRequest = false;
                continue;
            }
            EXPECT_FALSE(true);
        }
    }, HTTPServer::Protocol::HttpsProxy);
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server);

    navigationDelegate.get().decidePolicyForNavigationActionWithPreferences = ^(WKNavigationAction *navigationAction, WKWebpagePreferences *preferences, void (^decisionHandler)(WKNavigationActionPolicy, WKWebpagePreferences *)) {
        if (navigationAction.targetFrame.mainFrame)
            [preferences _setCustomUserAgent:@"Custom UserAgent"];
        decisionHandler(WKNavigationActionPolicyAllow, preferences);
    };
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://domain1.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];

    Util::run(&receivedRequestFromSubframe);
    receivedRequestFromSubframe = false;

    EXPECT_WK_STREQ("Custom UserAgent", [webView objectByEvaluatingJavaScript:@"navigator.userAgent" inFrame:[webView firstChildFrame]]);

    navigationDelegate.get().decidePolicyForNavigationActionWithPreferences = ^(WKNavigationAction *navigationAction, WKWebpagePreferences *preferences, void (^decisionHandler)(WKNavigationActionPolicy, WKWebpagePreferences *)) {
        if (navigationAction.targetFrame.mainFrame)
            [preferences _setCustomUserAgent:@"Custom UserAgent2"];
        decisionHandler(WKNavigationActionPolicyAllow, preferences);
    };
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://domain3.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];

    Util::run(&receivedRequestFromSubframe);
    EXPECT_WK_STREQ("Custom UserAgent2", [webView objectByEvaluatingJavaScript:@"navigator.userAgent" inFrame:[webView firstChildFrame]]);
}

TEST(SiteIsolation, WebsitePoliciesCustomUserAgentDuringCrossSiteProvisionalNavigation)
{
    auto mainframeHTML = "<iframe id='frame' src='https://domain2.com/subframe'></iframe>"_s;
    auto subframeHTML = "<script src='https://domain2.com/request_from_subframe'></script>"_s;
    bool receivedRequestFromSubframe = false;
    HTTPServer server(HTTPServer::UseCoroutines::Yes, [&](Connection connection) -> ConnectionTask {
        while (1) {
            auto request = co_await connection.awaitableReceiveHTTPRequest();
            auto path = HTTPServer::parsePath(request);
            if (path == "/mainframe"_s) {
                co_await connection.awaitableSend(HTTPResponse(mainframeHTML).serialize());
                continue;
            }
            if (path == "/subframe"_s) {
                co_await connection.awaitableSend(HTTPResponse(subframeHTML).serialize());
                continue;
            }
            if (path == "/request_from_subframe"_s) {
                auto headers = String::fromUTF8(request.span()).split("\r\n"_s);
                auto userAgentIndex = headers.findIf([](auto& header) {
                    return header.startsWith("User-Agent:"_s);
                });
                co_await connection.awaitableSend(HTTPResponse(""_s).serialize());
                EXPECT_TRUE(headers[userAgentIndex] == "User-Agent: Custom UserAgent"_s);
                receivedRequestFromSubframe = true;
                continue;
            }
            if (path == "/missing"_s)
                continue;
            EXPECT_FALSE(true);
        }
    }, HTTPServer::Protocol::HttpsProxy);
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server);

    navigationDelegate.get().decidePolicyForNavigationActionWithPreferences = ^(WKNavigationAction *navigationAction, WKWebpagePreferences *preferences, void (^decisionHandler)(WKNavigationActionPolicy, WKWebpagePreferences *)) {
        if (navigationAction.targetFrame.mainFrame)
            [preferences _setCustomUserAgent:@"Custom UserAgent"];
        decisionHandler(WKNavigationActionPolicyAllow, preferences);
    };

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://domain1.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];
    Util::run(&receivedRequestFromSubframe);
    receivedRequestFromSubframe = false;

    navigationDelegate.get().decidePolicyForNavigationActionWithPreferences = ^(WKNavigationAction *navigationAction, WKWebpagePreferences *preferences, void (^decisionHandler)(WKNavigationActionPolicy, WKWebpagePreferences *)) {
        if (navigationAction.targetFrame.mainFrame)
            [preferences _setCustomUserAgent:@"Custom UserAgent2"];
        decisionHandler(WKNavigationActionPolicyAllow, preferences);
    };

    navigationDelegate.get().didStartProvisionalNavigation = ^(WKWebView *webView, WKNavigation *) {
        [webView evaluateJavaScript:@"document.getElementById('frame').src = 'https://domain4.com/subframe';" completionHandler:nil];
    };
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://domain3.com/missing"]]];
    Util::run(&receivedRequestFromSubframe);
}

TEST(SiteIsolation, WebsitePoliciesCustomNavigatorPlatform)
{
    HTTPServer server({
        { "/example"_s, { "<iframe src='https://frame.com/frame'></iframe>"_s } },
        { "/frame"_s, { ""_s } }
    }, HTTPServer::Protocol::HttpsProxy);
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server);
    navigationDelegate.get().decidePolicyForNavigationActionWithPreferences = ^(WKNavigationAction *navigationAction, WKWebpagePreferences *preferences, void (^decisionHandler)(WKNavigationActionPolicy, WKWebpagePreferences *)) {
        if (navigationAction.targetFrame.mainFrame)
            [preferences _setCustomNavigatorPlatform:@"Custom Navigator Platform"];
        decisionHandler(WKNavigationActionPolicyAllow, preferences);
    };
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    [navigationDelegate waitForDidFinishNavigation];

    EXPECT_WK_STREQ("Custom Navigator Platform", [webView objectByEvaluatingJavaScript:@"navigator.platform" inFrame:[webView firstChildFrame]]);
}

TEST(SiteIsolation, LoadHTMLString)
{
    HTTPServer server({
        { "/webkit"_s, { "hi"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    NSString *html = @"<iframe src='https://webkit.org/webkit'></iframe>";
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server);

    [webView loadHTMLString:html baseURL:[NSURL URLWithString:@"https://example.com"]];
    [navigationDelegate waitForDidFinishNavigation];
    checkFrameTreesInProcesses(webView.get(), {
        { "https://example.com"_s,
            { { RemoteFrame } }
        }, { RemoteFrame,
            { { "https://webkit.org"_s } }
        },
    });

    [webView loadHTMLString:html baseURL:[NSURL URLWithString:@"https://webkit.org"]];
    [navigationDelegate waitForDidFinishNavigation];
    checkFrameTreesInProcesses(webView.get(), {
        { "https://webkit.org"_s,
            { { "https://webkit.org"_s } }
        },
    });
}

TEST(SiteIsolation, LoadHTMLStringRecordsHistoricalAgentClusterKeying)
{
    HTTPServer server({
        { "/frame"_s, { { { "Content-Type"_s, "text/html"_s }, { "Origin-Agent-Cluster"_s, "?1"_s } }, "frame"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server);
    [webView loadHTMLString:@"<iframe src='https://example.com/frame'></iframe>" baseURL:[NSURL URLWithString:@"https://example.com/"]];
    [navigationDelegate waitForDidFinishNavigation];

    // The parent recorded example.com as site-keyed, so the frame joins its agent cluster despite its header.
    EXPECT_WK_STREQ([webView objectByEvaluatingJavaScript:@"frames[0].document.body.textContent"], "frame");
    EXPECT_FALSE([[webView objectByEvaluatingJavaScript:@"frames[0].originAgentCluster"] boolValue]);
}

TEST(SiteIsolation, FrameUnderTopLevelDataURLIgnoresOriginAgentCluster)
{
    HTTPServer server({
        { "/frame"_s, { { { "Content-Type"_s, "text/html"_s }, { "Origin-Agent-Cluster"_s, "?1"_s } }, "<script>alert(`${originAgentCluster} ${isSecureContext}`)</script>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    // A top-level data: document is not a secure context, so neither is its frame, which can't be origin-keyed.
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server);
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"data:text/html,%3Ciframe%20src=%27https://example.com/frame%27%3E%3C/iframe%3E"]]];
    EXPECT_WK_STREQ([webView _test_waitForAlert], "false false");
}

TEST(SiteIsolation, ReplacedLoadHTMLStringDoesNotRecordHistoricalAgentClusterKeying)
{
    HTTPServer server({
        { "/origin-keyed"_s, { { { "Content-Type"_s, "text/html"_s }, { "Origin-Agent-Cluster"_s, "?1"_s } }, "origin-keyed"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server);
    RetainPtr<TestWKWebView> view = webView;

    // The HTML string is assigned to a site-keyed agent cluster, but a load of the same origin replaces it before its document exists.
    __block bool replaced = false;
    navigationDelegate.get().decidePolicyForNavigationAction = ^(WKNavigationAction *, void (^decisionHandler)(WKNavigationActionPolicy)) {
        decisionHandler(WKNavigationActionPolicyAllow);
        if (std::exchange(replaced, true))
            return;
        [view loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/origin-keyed"]]];
    };
    [webView loadHTMLString:@"site-keyed" baseURL:[NSURL URLWithString:@"https://example.com/"]];
    [navigationDelegate waitForDidFinishNavigation];

    EXPECT_WK_STREQ([webView objectByEvaluatingJavaScript:@"document.body.textContent"], "origin-keyed");
    EXPECT_TRUE([[webView objectByEvaluatingJavaScript:@"originAgentCluster"] boolValue]);
}

TEST(SiteIsolation, AlternateHTMLStringIsInTheAgentClusterOfSameOriginFrames)
{
    HTTPServer server({
        { "/frame"_s, { { { "Content-Type"_s, "text/html"_s } }, "<script>const channel = new MessageChannel(); parent.postMessage('port', '*', [channel.port2]); channel.port1.postMessage(new WebAssembly.Module(new Uint8Array([0, 97, 115, 109, 1, 0, 0, 0])));</script>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    // An alternate HTML string gets no navigation policy decision, so the UI process never assigns it an agent cluster.
    // The module is posted through a MessageChannel, so it is serialized in the frame's realm rather than the parent's.
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server);
    [webView _loadAlternateHTMLString:@"<script>onmessage = event => { const port = event.ports[0]; port.onmessage = event => alert(Object.prototype.toString.call(event.data)); port.onmessageerror = () => alert('messageerror'); };</script><iframe src='https://example.com/frame'></iframe>" baseURL:[NSURL URLWithString:@"https://example.com/"] forUnreachableURL:[NSURL URLWithString:@"https://example.com/"]];
    EXPECT_WK_STREQ([webView _test_waitForAlert], "[object WebAssembly.Module]");
}

TEST(SiteIsolation, LoadAlternateHTMLStringAfterInitialLoad)
{
    HTTPServer server({
        { "/frame"_s, { { { "Content-Type"_s, "text/html"_s } }, "frame-body"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server);

    [webView loadHTMLString:@"initial" baseURL:nil];
    [navigationDelegate waitForDidFinishNavigation];
    pid_t initialProcess = [webView _webProcessIdentifier];

    __block bool clientGotNavigation = false;
    navigationDelegate.get().didStartProvisionalNavigation = ^(WKWebView *, WKNavigation *navigation) {
        if (navigation)
            clientGotNavigation = true;
    };
    navigationDelegate.get().didCommitNavigation = ^(WKWebView *, WKNavigation *navigation) {
        if (navigation)
            clientGotNavigation = true;
    };

    NSURL *exampleURL = [NSURL URLWithString:@"https://example.com/"];
    [webView _loadAlternateHTMLString:@"<iframe src='https://example.com/frame'></iframe>" baseURL:exampleURL forUnreachableURL:exampleURL];
    [navigationDelegate waitForDidFinishNavigation];
    pid_t exampleProcess = [webView _webProcessIdentifier];
    EXPECT_EQ(exampleProcess, initialProcess);
    EXPECT_WK_STREQ([webView objectByEvaluatingJavaScript:@"frames[0].document.body.textContent"], "frame-body");
    checkFrameTreesInProcesses(webView.get(), {
        { "https://example.com"_s,
            { { "https://example.com"_s } }
        },
    });

    NSURL *webkitURL = [NSURL URLWithString:@"https://webkit.org/"];
    [webView _loadAlternateHTMLString:@"webkit-body" baseURL:webkitURL forUnreachableURL:webkitURL];
    [navigationDelegate waitForDidFinishNavigation];
    EXPECT_NE([webView _webProcessIdentifier], exampleProcess);
    EXPECT_WK_STREQ([webView objectByEvaluatingJavaScript:@"`${origin} ${document.body.textContent}`"], "https://webkit.org webkit-body");
    checkFrameTreesInProcesses(webView.get(), {
        { "https://webkit.org"_s },
    });
    EXPECT_FALSE(clientGotNavigation);
}

TEST(SiteIsolation, LoadAlternateHTMLStringInDidFailProvisionalNavigationWithOpener)
{
    HTTPServer server({
        { "/example"_s, { "opener"_s } },
        { "/failing"_s, { HTTPResponse::Behavior::TerminateConnectionAfterReceivingRequest } },
    }, HTTPServer::Protocol::HttpsProxy);

    auto configuration = server.httpsProxyConfiguration();
    enableSiteIsolation(configuration);

    __block RetainPtr<TestWKWebView> openedView;
    __block RetainPtr<TestNavigationDelegate> openedDelegate;
    __block bool didFinishAlternateLoad = false;

    RetainPtr openerUIDelegate = adoptNS([TestUIDelegate new]);
    openerUIDelegate.get().createWebViewWithConfiguration = ^(WKWebViewConfiguration *popupConfiguration, WKNavigationAction *, WKWindowFeatures *) {
        enableSiteIsolation(popupConfiguration);
        openedDelegate = adoptNS([TestNavigationDelegate new]);
        [openedDelegate allowAnyTLSCertificate];
        openedDelegate.get().didFailProvisionalNavigation = ^(WKWebView *view, WKNavigation *, NSError *error) {
            NSURL *failingURL = error.userInfo[NSURLErrorFailingURLErrorKey];
            [view _loadAlternateHTMLString:@"recovered" baseURL:failingURL forUnreachableURL:failingURL];
        };
        openedDelegate.get().didFinishNavigation = ^(WKWebView *view, WKNavigation *navigation) {
            if ([view.URL.host isEqualToString:@"webkit.org"]) {
                EXPECT_NULL(navigation);
                didFinishAlternateLoad = true;
            }
        };
        openedView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectMake(0, 0, 800, 600) configuration:popupConfiguration]);
        openedView.get().navigationDelegate = openedDelegate.get();
        return openedView.get();
    };

    RetainPtr openerDelegate = adoptNS([TestNavigationDelegate new]);
    [openerDelegate allowAnyTLSCertificate];
    RetainPtr opener = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectMake(0, 0, 800, 600) configuration:configuration]);
    opener.get().navigationDelegate = openerDelegate.get();
    opener.get().UIDelegate = openerUIDelegate.get();
    opener.get().configuration.preferences.javaScriptCanOpenWindowsAutomatically = YES;
    [opener loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    [openerDelegate waitForDidFinishNavigation];

    [opener evaluateJavaScript:@"w = window.open('https://webkit.org/failing');" completionHandler:nil];
    Util::run(&didFinishAlternateLoad);

    EXPECT_NE([openedView _webProcessIdentifier], [opener _webProcessIdentifier]);
    EXPECT_WK_STREQ([openedView objectByEvaluatingJavaScript:@"`${origin} ${document.body.textContent}`"], "https://webkit.org recovered");
    checkFrameTreesInProcesses(openedView.get(), { { RemoteFrame }, { "https://webkit.org"_s } });
}

TEST(SiteIsolation, LoadRequestReplacesPendingAlternateHTMLString)
{
    HTTPServer server({
        { "/first"_s, { "first"_s } },
        { "/second"_s, { "second"_s } },
        { "/failing"_s, { HTTPResponse::Behavior::TerminateConnectionAfterReceivingRequest } },
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server, CGRectMake(0, 0, 800, 600));
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/first"]]];
    [navigationDelegate waitForDidFinishNavigation];

    // Choosing a process for a new site is asynchronous, so the alternate HTML load is still pending here.
    navigationDelegate.get().didFailProvisionalNavigation = ^(WKWebView *view, WKNavigation *, NSError *error) {
        NSURL *failingURL = error.userInfo[NSURLErrorFailingURLErrorKey];
        [view _loadAlternateHTMLString:@"error-page" baseURL:[NSURL URLWithString:@"https://apple.com/"] forUnreachableURL:failingURL];
        [view loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/second"]]];
    };
    __block bool didCommitAlternateHTMLString = false;
    navigationDelegate.get().didCommitNavigation = ^(WKWebView *, WKNavigation *navigation) {
        if (!navigation)
            didCommitAlternateHTMLString = true;
    };
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://webkit.org/failing"]]];
    [navigationDelegate waitForDidFinishNavigation];
    navigationDelegate.get().didFailProvisionalNavigation = nil;

    EXPECT_FALSE(didCommitAlternateHTMLString);
    EXPECT_WK_STREQ([webView URL].absoluteString, "https://example.com/second");
    EXPECT_WK_STREQ([webView objectByEvaluatingJavaScript:@"`${origin} ${document.body.textContent}`"], "https://example.com second");
}

TEST(SiteIsolation, StopLoadingCancelsPendingAlternateHTMLStringForFailedBackForwardNavigation)
{
    HTTPServer server({
        { "/example"_s, { "example"_s } },
        { "/webkit"_s, { { { "Content-Type"_s, "text/html"_s }, { "Cache-Control"_s, "no-store"_s } }, "webkit"_s } },
        { "/apple"_s, { "apple"_s } },
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr configuration = server.httpsProxyConfiguration();
    [configuration setProcessPool:processPoolWithBackForwardCacheDisabled().get()];
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(configuration, CGRectMake(0, 0, 800, 600));

    for (NSString *url in @[ @"https://example.com/example", @"https://webkit.org/webkit", @"https://apple.com/apple" ]) {
        [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:url]]];
        [navigationDelegate waitForDidFinishNavigation];
    }

    [webView goToBackForwardListItem:[webView backForwardList].backList.firstObject];
    [navigationDelegate waitForDidFinishNavigation];
    EXPECT_WK_STREQ([webView URL].absoluteString, "https://example.com/example");

    server.setResponse("/webkit"_s, { HTTPResponse::Behavior::TerminateConnectionAfterReceivingRequest });
    __block bool didFailAndStop = false;
    __block bool didCommitAlternateHTMLString = false;
    navigationDelegate.get().didCommitNavigation = ^(WKWebView *, WKNavigation *navigation) {
        if (!navigation)
            didCommitAlternateHTMLString = true;
    };
    navigationDelegate.get().didFailProvisionalNavigation = ^(WKWebView *view, WKNavigation *, NSError *error) {
        NSURL *failingURL = error.userInfo[NSURLErrorFailingURLErrorKey];
        [view _loadAlternateHTMLString:@"error-page" baseURL:[NSURL URLWithString:@"https://other.example/"] forUnreachableURL:failingURL];
        EXPECT_WK_STREQ(view.URL.absoluteString, "https://webkit.org/webkit");
        EXPECT_TRUE(view.isLoading);
        [view stopLoading];
        // Cancelling the pending alternate load restores URL, _unreachableURL, and the back/forward list immediately.
        EXPECT_FALSE(view.isLoading);
        EXPECT_WK_STREQ(view.URL.absoluteString, "https://example.com/example");
        EXPECT_NULL(view._unreachableURL);
        EXPECT_WK_STREQ(view.backForwardList.currentItem.URL.absoluteString, "https://example.com/example");
        EXPECT_EQ(view.backForwardList.forwardList.count, 2u);
        didFailAndStop = true;
    };

    [webView goForward];
    Util::run(&didFailAndStop);
    navigationDelegate.get().didFailProvisionalNavigation = nil;

    EXPECT_FALSE([webView isLoading]);
    EXPECT_WK_STREQ([webView URL].absoluteString, "https://example.com/example");
    EXPECT_NULL([webView _unreachableURL]);
    EXPECT_WK_STREQ([webView objectByEvaluatingJavaScript:@"`${origin} ${document.body.textContent}`"], "https://example.com example");
    RetainPtr backForwardList = [webView backForwardList];
    EXPECT_WK_STREQ([backForwardList currentItem].URL.absoluteString, "https://example.com/example");
    EXPECT_EQ([backForwardList backList].count, 0u);
    EXPECT_EQ([backForwardList forwardList].count, 2u);
    EXPECT_WK_STREQ([backForwardList forwardItem].URL.absoluteString, "https://webkit.org/webkit");
    EXPECT_FALSE([webView canGoBack]);
    EXPECT_TRUE([webView canGoForward]);

    server.setResponse("/webkit"_s, { { { "Content-Type"_s, "text/html"_s }, { "Cache-Control"_s, "no-store"_s } }, "webkit"_s });
    [webView goForward];
    [navigationDelegate waitForDidFinishNavigation];
    EXPECT_FALSE(didCommitAlternateHTMLString);
    EXPECT_WK_STREQ([webView URL].absoluteString, "https://webkit.org/webkit");
    EXPECT_WK_STREQ([webView objectByEvaluatingJavaScript:@"document.body.textContent"], "webkit");
    EXPECT_EQ([backForwardList backList].count, 1u);
    EXPECT_EQ([backForwardList forwardList].count, 1u);
}

TEST(SiteIsolation, GoBackCancelsPendingAlternateHTMLStringForFailedForwardNavigation)
{
    HTTPServer server({
        { "/example"_s, { "example"_s } },
        { "/webkit"_s, { { { "Content-Type"_s, "text/html"_s }, { "Cache-Control"_s, "no-store"_s } }, "webkit"_s } },
        { "/apple"_s, { "apple"_s } },
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr configuration = server.httpsProxyConfiguration();
    [configuration setProcessPool:processPoolWithBackForwardCacheDisabled().get()];
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(configuration, CGRectMake(0, 0, 800, 600));

    for (NSString *url in @[ @"https://example.com/example", @"https://webkit.org/webkit", @"https://apple.com/apple" ]) {
        [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:url]]];
        [navigationDelegate waitForDidFinishNavigation];
    }

    [webView goToBackForwardListItem:[webView backForwardList].backList.firstObject];
    [navigationDelegate waitForDidFinishNavigation];
    EXPECT_WK_STREQ([webView URL].absoluteString, "https://example.com/example");

    server.setResponse("/webkit"_s, { HTTPResponse::Behavior::TerminateConnectionAfterReceivingRequest });
    __block bool didCommitAlternateHTMLString = false;
    navigationDelegate.get().didCommitNavigation = ^(WKWebView *, WKNavigation *navigation) {
        if (!navigation)
            didCommitAlternateHTMLString = true;
    };

    for (bool useGoToItem : { false, true }) {
        __block bool didFailAndReturnToPreviousItem = false;
        navigationDelegate.get().didFailProvisionalNavigation = ^(WKWebView *view, WKNavigation *, NSError *error) {
            NSURL *failingURL = error.userInfo[NSURLErrorFailingURLErrorKey];
            [view _loadAlternateHTMLString:@"error-page" baseURL:[NSURL URLWithString:@"https://other.example/"] forUnreachableURL:failingURL];
            EXPECT_TRUE(view.isLoading);
            EXPECT_WK_STREQ(view.URL.absoluteString, "https://webkit.org/webkit");
            EXPECT_WK_STREQ(view.backForwardList.currentItem.URL.absoluteString, "https://webkit.org/webkit");
            EXPECT_TRUE(view.canGoBack);

            WKNavigation *navigation = useGoToItem ? [view goToBackForwardListItem:view.backForwardList.backItem] : [view goBack];
            EXPECT_NULL(navigation);
            EXPECT_FALSE(view.isLoading);
            EXPECT_WK_STREQ(view.URL.absoluteString, "https://example.com/example");
            EXPECT_NULL(view._unreachableURL);
            EXPECT_WK_STREQ(view.backForwardList.currentItem.URL.absoluteString, "https://example.com/example");
            EXPECT_EQ(view.backForwardList.backList.count, 0u);
            EXPECT_EQ(view.backForwardList.forwardList.count, 2u);
            EXPECT_FALSE(view.canGoBack);
            EXPECT_TRUE(view.canGoForward);
            didFailAndReturnToPreviousItem = true;
        };

        [webView goForward];
        Util::run(&didFailAndReturnToPreviousItem);
        navigationDelegate.get().didFailProvisionalNavigation = nil;

        EXPECT_FALSE([webView isLoading]);
        EXPECT_WK_STREQ([webView URL].absoluteString, "https://example.com/example");
        EXPECT_NULL([webView _unreachableURL]);
        EXPECT_WK_STREQ([webView objectByEvaluatingJavaScript:@"`${origin} ${document.body.textContent}`"], "https://example.com example");
    }

    server.setResponse("/webkit"_s, { { { "Content-Type"_s, "text/html"_s }, { "Cache-Control"_s, "no-store"_s } }, "webkit"_s });
    [webView goForward];
    [navigationDelegate waitForDidFinishNavigation];
    EXPECT_FALSE(didCommitAlternateHTMLString);
    EXPECT_FALSE([webView isLoading]);
    EXPECT_WK_STREQ([webView URL].absoluteString, "https://webkit.org/webkit");
    EXPECT_WK_STREQ([webView objectByEvaluatingJavaScript:@"document.body.textContent"], "webkit");
    RetainPtr backForwardList = [webView backForwardList];
    EXPECT_EQ([backForwardList backList].count, 1u);
    EXPECT_EQ([backForwardList forwardList].count, 1u);
}

TEST(SiteIsolation, SubframeFinishLoadDoesNotClearAlternateHTMLFlag)
{
    bool fastSubframeDidFinishLoad = false;
    bool readyForSecondAlternateLoad = false;
    std::optional<Connection> heldSlowSubframeConnection;
    HTTPServer server(HTTPServer::UseCoroutines::Yes, [&](Connection connection) -> ConnectionTask {
        auto request = co_await connection.awaitableReceiveHTTPRequest();
        auto path = HTTPServer::parsePath(request);
        if (path == "/failing"_s) {
            connection.terminate();
            co_return;
        }
        if (path == "/fast-subframe"_s) {
            co_await connection.awaitableSend(HTTPResponse { { { "Content-Type"_s, "text/html"_s }, { "Connection"_s, "close"_s } }, "fast"_s }.serialize());
            co_return;
        }
        if (path == "/slow-subframe"_s) {
            heldSlowSubframeConnection = connection;
            if (fastSubframeDidFinishLoad)
                readyForSecondAlternateLoad = true;
            co_return;
        }
        EXPECT_FALSE(true);
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server, CGRectMake(0, 0, 800, 600));

    navigationDelegate.get().didFinishLoadWithRequestInFrame = makeBlockPtr([&](WKWebView *, NSURLRequest *, WKFrameInfo *frameInfo) {
        if (!frameInfo.isMainFrame && [frameInfo.request.URL.path isEqualToString:@"/fast-subframe"]) {
            fastSubframeDidFinishLoad = true;
            if (heldSlowSubframeConnection)
                readyForSecondAlternateLoad = true;
        }
    }).get();
    navigationDelegate.get().didFailProvisionalNavigation = ^(WKWebView *view, WKNavigation *, NSError *error) {
        NSURL *failingURL = error.userInfo[NSURLErrorFailingURLErrorKey];
        [view _loadAlternateHTMLString:@"<iframe src='https://example.com/fast-subframe'></iframe><iframe src='https://example.com/slow-subframe'></iframe>first-error" baseURL:[NSURL URLWithString:@"https://example.com/"] forUnreachableURL:failingURL];
    };

    NSURL *failingURL = [NSURL URLWithString:@"https://webkit.org/failing"];
    [webView loadRequest:[NSURLRequest requestWithURL:failingURL]];
    Util::run(&readyForSecondAlternateLoad);
    navigationDelegate.get().didFinishLoadWithRequestInFrame = nil;
    navigationDelegate.get().didFailProvisionalNavigation = nil;

    // The fast subframe finished while the alternate HTML main frame is still loading, so a second alternate load must be ignored.
    [webView _loadAlternateHTMLString:@"second-error" baseURL:[NSURL URLWithString:@"https://example.com/"] forUnreachableURL:failingURL];
    heldSlowSubframeConnection->send(HTTPResponse { { { "Content-Type"_s, "text/html"_s }, { "Connection"_s, "close"_s } }, "slow"_s }.serialize());
    heldSlowSubframeConnection = std::nullopt;
    [navigationDelegate waitForDidFinishNavigation];

    EXPECT_WK_STREQ([webView objectByEvaluatingJavaScript:@"document.body.textContent"], "first-error");

    // Once the main frame finishes, the flag is cleared and subsequent alternate HTML loads succeed.
    [webView _loadAlternateHTMLString:@"after-finish" baseURL:[NSURL URLWithString:@"https://example.com/"] forUnreachableURL:failingURL];
    [navigationDelegate waitForDidFinishNavigation];
    EXPECT_WK_STREQ([webView objectByEvaluatingJavaScript:@"document.body.textContent"], "after-finish");
}

TEST(SiteIsolation, CancelledProvisionalAlternateHTMLStringAllowsSubsequentAlternateHTMLString)
{
    HTTPServer server({
        { "/example"_s, { "example"_s } },
        { "/failing"_s, { HTTPResponse::Behavior::TerminateConnectionAfterReceivingRequest } },
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server, CGRectMake(0, 0, 800, 600));
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    [navigationDelegate waitForDidFinishNavigation];

    __block bool didStartAlternateHTML = false;
    __block bool didCancelAlternateHTML = false;
    __block unsigned failingProvisionalCount = 0;
    navigationDelegate.get().didStartProvisionalNavigation = ^(WKWebView *view, WKNavigation *navigation) {
        if (!navigation && !didStartAlternateHTML) {
            didStartAlternateHTML = true;
            [view stopLoading];
        }
    };
    navigationDelegate.get().didFailProvisionalNavigation = ^(WKWebView *view, WKNavigation *navigation, NSError *error) {
        if (!navigation) {
            didCancelAlternateHTML = true;
            return;
        }
        NSURL *failingURL = error.userInfo[NSURLErrorFailingURLErrorKey];
        ++failingProvisionalCount;
        if (failingProvisionalCount == 1)
            [view _loadAlternateHTMLString:@"first-error" baseURL:[NSURL URLWithString:@"https://apple.com/"] forUnreachableURL:failingURL];
        else
            [view _loadAlternateHTMLString:@"recovered-error" baseURL:[NSURL URLWithString:@"https://apple.com/"] forUnreachableURL:failingURL];
    };

    NSURL *failingURL = [NSURL URLWithString:@"https://webkit.org/failing"];
    [webView loadRequest:[NSURLRequest requestWithURL:failingURL]];
    Util::run(&didCancelAlternateHTML);
    navigationDelegate.get().didStartProvisionalNavigation = nil;

    EXPECT_TRUE(didStartAlternateHTML);
    EXPECT_FALSE([webView isLoading]);

    [webView loadRequest:[NSURLRequest requestWithURL:failingURL]];
    [navigationDelegate waitForDidFinishNavigation];
    navigationDelegate.get().didFailProvisionalNavigation = nil;

    EXPECT_EQ(failingProvisionalCount, 2u);
    EXPECT_WK_STREQ([webView objectByEvaluatingJavaScript:@"`${origin} ${document.body.textContent}`"], "https://apple.com recovered-error");
}

TEST(SiteIsolation, NavigationStartedByNavigateEventFromAnotherProcessGetsPolicyDecision)
{
    HTTPServer server({
        { "/main"_s, { "<iframe name='child' src='https://webkit.org/frame'></iframe>"_s } },
        { "/frame"_s, { "<script>navigation.onnavigate = event => { if (!event.hashChange) return; const link = document.createElement('a'); link.href = 'https://apple.com/target'; document.body.append(link); link.click(); }</script>"_s } },
        { "/target"_s, { "<script>alert('target')</script>"_s } },
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegateWithoutSharedProcess(server);
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/main"]]];
    [navigationDelegate waitForDidFinishNavigation];
    pid_t frameProcess = [webView firstChildFrame]._processIdentifier;

    __block bool decidedPolicyForTarget = false;
    navigationDelegate.get().decidePolicyForNavigationAction = ^(WKNavigationAction *action, void (^decisionHandler)(WKNavigationActionPolicy)) {
        if ([action.request.URL.absoluteString isEqualToString:@"https://apple.com/target"])
            decidedPolicyForTarget = true;
        decisionHandler(WKNavigationActionPolicyAllow);
    };
    [webView evaluateJavaScript:@"const link = document.createElement('a'); link.target = 'child'; link.href = 'https://webkit.org/frame#fragment'; document.body.append(link); link.click()" completionHandler:nil];
    EXPECT_WK_STREQ([webView _test_waitForAlert], "target");
    EXPECT_TRUE(decidedPolicyForTarget);
    EXPECT_NE([webView firstChildFrame]._processIdentifier, frameProcess);
}

TEST(SiteIsolation, WebsitePoliciesCustomUserAgentDuringSameSiteProvisionalNavigation)
{
    auto mainframeHTML = "<iframe id='frame' src='https://domain2.com/subframe'></iframe>"_s;
    auto subframeHTML = "<script src='https://domain2.com/request_from_subframe'></script>"_s;
    bool receivedRequestFromSubframe = false;
    HTTPServer server(HTTPServer::UseCoroutines::Yes, [&](Connection connection) -> ConnectionTask {
        while (1) {
            auto request = co_await connection.awaitableReceiveHTTPRequest();
            auto path = HTTPServer::parsePath(request);
            if (path == "/mainframe"_s) {
                co_await connection.awaitableSend(HTTPResponse(mainframeHTML).serialize());
                continue;
            }
            if (path == "/subframe"_s) {
                co_await connection.awaitableSend(HTTPResponse(subframeHTML).serialize());
                continue;
            }
            if (path == "/request_from_subframe"_s) {
                auto headers = String::fromUTF8(request.span()).split("\r\n"_s);
                auto userAgentIndex = headers.findIf([](auto& header) {
                    return header.startsWith("User-Agent:"_s);
                });
                co_await connection.awaitableSend(HTTPResponse(""_s).serialize());
                EXPECT_TRUE(headers[userAgentIndex] == "User-Agent: Custom UserAgent"_s);
                receivedRequestFromSubframe = true;
                continue;
            }
            if (path == "/missing"_s)
                continue;
            EXPECT_FALSE(true);
        }
    }, HTTPServer::Protocol::HttpsProxy);
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server);

    navigationDelegate.get().decidePolicyForNavigationActionWithPreferences = ^(WKNavigationAction *navigationAction, WKWebpagePreferences *preferences, void (^decisionHandler)(WKNavigationActionPolicy, WKWebpagePreferences *)) {
        if (navigationAction.targetFrame.mainFrame)
            [preferences _setCustomUserAgent:@"Custom UserAgent"];
        decisionHandler(WKNavigationActionPolicyAllow, preferences);
    };

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://domain1.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];
    Util::run(&receivedRequestFromSubframe);
    receivedRequestFromSubframe = false;

    navigationDelegate.get().decidePolicyForNavigationActionWithPreferences = ^(WKNavigationAction *navigationAction, WKWebpagePreferences *preferences, void (^decisionHandler)(WKNavigationActionPolicy, WKWebpagePreferences *)) {
        if (navigationAction.targetFrame.mainFrame)
            [preferences _setCustomUserAgent:@"Custom UserAgent2"];
        decisionHandler(WKNavigationActionPolicyAllow, preferences);
    };

    navigationDelegate.get().didStartProvisionalNavigation = ^(WKWebView *webView, WKNavigation *) {
        [webView evaluateJavaScript:@"document.getElementById('frame').src = 'https://domain3.com/subframe';" completionHandler:nil];
    };
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://domain1.com/missing"]]];
    Util::run(&receivedRequestFromSubframe);
}

TEST(SiteIsolation, ProvisionalLoadFailureOnCrossSiteRedirect)
{
    HTTPServer server({
        { "/example"_s, { "<iframe id='webkit_frame' src='https://webkit.org/webkit'></iframe>"_s } },
        { "/webkit"_s, { ""_s } },
        { "/redirect"_s, { 302, { { "Location"_s, "https://example.com/terminate"_s } }, "redirecting..."_s } },
        { "/terminate"_s, { HTTPResponse::Behavior::TerminateConnectionAfterReceivingRequest } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server);

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    [navigationDelegate waitForDidFinishNavigation];

    __block bool done = false;
    navigationDelegate.get().didFailProvisionalLoadWithRequestInFrameWithError = ^(WKWebView *, NSURLRequest *request, WKFrameInfo *, NSError *) {
        EXPECT_WK_STREQ(request.URL.absoluteString, "https://example.com/terminate");
        done = true;
    };
    [webView evaluateJavaScript:@"location.href = 'https://webkit.org/redirect'" inFrame:[webView firstChildFrame] inContentWorld:WKContentWorld.pageWorld completionHandler:nil];
    Util::run(&done);
}

TEST(SiteIsolation, PresentationUpdateAfterCrossSiteNavigation)
{
    HTTPServer server({
        { "/source"_s, { "<script> location.href = 'https://webkit.org/destination'; </script>"_s } },
        { "/destination"_s, { ""_s } }
    }, HTTPServer::Protocol::HttpsProxy);
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server);
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/source"]]];
    [navigationDelegate waitForDidFinishNavigation];
    [navigationDelegate waitForDidFinishNavigation];
    [webView waitForNextPresentationUpdate];
}

TEST(SiteIsolation, AdvancedPrivacyProtectionsHideScreenMetricsFromBindings)
{
    auto frameHTML = [NSString stringWithContentsOfFile:[NSBundle.test_resourcesBundle pathForResource:@"simple" ofType:@"html"] encoding:NSUTF8StringEncoding error:NULL];
    HTTPServer server({
        { "/example"_s, { "<iframe src='https://frame.com/frame'></iframe>"_s } },
        { "/frame"_s, { frameHTML } }
    }, HTTPServer::Protocol::HttpsProxy);
    RetainPtr navigationDelegate = adoptNS([TestNavigationDelegate new]);
    [navigationDelegate allowAnyTLSCertificate];
    auto configuration = server.httpsProxyConfiguration();
    enableSiteIsolation(configuration);
    RetainPtr preferences = adoptNS([WKWebpagePreferences new]);
    [preferences _setNetworkConnectionIntegrityPolicy:_WKWebsiteNetworkConnectionIntegrityPolicyEnhancedTelemetry | _WKWebsiteNetworkConnectionIntegrityPolicyEnabled];
    [configuration setDefaultWebpagePreferences:preferences.get()];
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectZero configuration:configuration]);
    webView.get().navigationDelegate = navigationDelegate.get();
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    [navigationDelegate waitForDidFinishNavigation];

    RetainPtr childFrame = [webView firstChildFrame];
    EXPECT_EQ(0, [[webView objectByEvaluatingJavaScript:@"screenX" inFrame:childFrame.get()] intValue]);
    EXPECT_EQ(0, [[webView objectByEvaluatingJavaScript:@"screenY" inFrame:childFrame.get()] intValue]);
    EXPECT_EQ(0, [[webView objectByEvaluatingJavaScript:@"screen.availLeft" inFrame:childFrame.get()] intValue]);
    EXPECT_EQ(0, [[webView objectByEvaluatingJavaScript:@"screen.availTop" inFrame:childFrame.get()] intValue]);
}

TEST(SiteIsolation, UpdateWebpagePreferences)
{
    HTTPServer server({
        { "/example"_s, { "<iframe src='https://b.com/frame'></iframe>"_s } },
        { "/frame"_s, { ""_s } }
    }, HTTPServer::Protocol::HttpsProxy);
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server);
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://a.com/example"]]];
    [navigationDelegate waitForDidFinishNavigation];

    RetainPtr preferences = adoptNS([WKWebpagePreferences new]);
    [preferences _setCustomUserAgent:@"Custom UserAgent"];
    [webView _updateWebpagePreferences:preferences.get()];
    while (![[webView objectByEvaluatingJavaScript:@"navigator.userAgent" inFrame:[webView firstChildFrame]] isEqualToString:@"Custom UserAgent"])
        Util::spinRunLoop();
}

TEST(SiteIsolation, MainFrameRedirectBetweenExistingProcesses)
{
    HTTPServer server({
        { "/example"_s, { "<iframe src='https://webkit.org/webkit'></iframe>"_s } },
        { "/webkit"_s, { "hi"_s } },
        { "/webkit_redirect"_s, { 302, { { "Location"_s, "https://example.com/redirected"_s } }, "redirecting..."_s } },
        { "/redirected"_s, { "hi"_s } },
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server);
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    [navigationDelegate waitForDidFinishNavigation];
    EXPECT_EQ([[webView objectByEvaluatingJavaScript:@"window.length"] intValue], 1);
    auto pidBefore = [webView _webProcessIdentifier];

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://webkit.org/webkit_redirect"]]];
    [navigationDelegate waitForDidFinishNavigation];
    EXPECT_EQ([[webView objectByEvaluatingJavaScript:@"window.length"] intValue], 0);
    EXPECT_EQ([webView _webProcessIdentifier], pidBefore);
}

// A custom scheme main frame with an opaque origin (here via CSP sandbox) has a real URL but no site. The UI process
// used to tell the network process only about the opaque site for a cross-site subframe's process, while the subframe's
// WebContent process derives firstPartyForCookies from the main frame URL, so its loads were rejected as invalid IPC.
TEST(SiteIsolation, CrossSiteIframeOfOpaqueOriginCustomSchemeMainFrame)
{
    HTTPServer server({
        { "/iframe"_s, { "<script>fetch('/fetched');</script>"_s } },
        { "/fetched"_s, { "ok"_s } },
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr configuration = server.httpsProxyConfiguration();
    RetainPtr handler = adoptNS([TestURLSchemeHandler new]);
    handler.get().startURLSchemeTaskHandler = ^(WKWebView *, id<WKURLSchemeTask> task) {
        RetainPtr headers = @{
            @"Content-Type": @"text/html",
            @"Content-Security-Policy": @"sandbox allow-scripts"
        };
        RetainPtr response = adoptNS([[NSHTTPURLResponse alloc] initWithURL:task.request.URL statusCode:200 HTTPVersion:@"HTTP/1.1" headerFields:headers.get()]);
        [task didReceiveResponse:response.get()];
        [task didReceiveData:[@"<iframe src='https://webkit.org/iframe'></iframe>" dataUsingEncoding:NSUTF8StringEncoding]];
        [task didFinish];
    };
    [configuration setURLSchemeHandler:handler.get() forURLScheme:@"customscheme"];

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(configuration);
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"customscheme://example.com/main"]]];

    // If the iframe's WebContent process is terminated for an invalid ScheduleResourceLoad, the server never sees
    // the iframe's document request, let alone the subresource request that its script makes.
    // (Alerts are not usable as a signal because the CSP sandbox on the main frame does not allow modals.)
    EXPECT_TRUE(Util::waitFor([&] {
        return server.totalRequests() >= 2u;
    }));
}

TEST(SiteIsolation, URLSchemeTask)
{
    HTTPServer server({
        { "/example"_s, { ""_s } },
        { "/webkit"_s, { ""_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr configuration = adoptNS([WKWebViewConfiguration new]);
    RetainPtr handler = adoptNS([TestURLSchemeHandler new]);
    handler.get().startURLSchemeTaskHandler = ^(WKWebView *, id<WKURLSchemeTask> task) {
        if ([task.request.URL.path isEqualToString:@"/example"])
            respond(task, "<iframe src='customscheme://webkit.org/webkit'></iframe>");
        else if ([task.request.URL.path isEqualToString:@"/webkit"]) {
            respond(task, "<script>"
                "var xhr = new XMLHttpRequest();"
                "xhr.open('GET', '/fetched');"
                "xhr.onreadystatechange = function () {"
                    "if (xhr.readyState == xhr.DONE) { alert(xhr.responseURL + ' ' + xhr.responseText) }"
                "};"
                "xhr.send();"
            "</script>");
        } else if ([task.request.URL.path isEqualToString:@"/fetched"]) {
            RetainPtr newRequest = adoptNS([[NSURLRequest alloc] initWithURL:[NSURL URLWithString:@"customscheme://webkit.org/redirected"]]);
            [(id<WKURLSchemeTaskPrivate>)task _willPerformRedirection:adoptNS([NSURLResponse new]).get() newRequest:newRequest.get() completionHandler:^(NSURLRequest *request) {
                respond(task, "hi");
            }];
        } else
            EXPECT_TRUE(false);
    };
    [configuration setURLSchemeHandler:handler.get() forURLScheme:@"customscheme"];
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(configuration);
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"customscheme://example.com/example"]]];
    EXPECT_WK_STREQ([webView _test_waitForAlert], "customscheme://webkit.org/redirected hi");
    checkFrameTreesInProcesses(webView.get(), {
        { "customscheme://example.com"_s,
            { { RemoteFrame } }
        }, { RemoteFrame,
            { { "customscheme://webkit.org"_s } }
        },
    });
}

// Wide enough that two processes parking a block each are practically guaranteed overlapping identifier ranges.
constexpr NSUInteger parkedLoadsPerFrame = 20;

static NSString *loadParkingHTML(NSString *pathPrefix, NSUInteger count)
{
    return [NSString stringWithFormat:@"<body><script>"
        "window.results = { };"
        "for (let i = 0; i < %lu; ++i) {"
            "let path = '%@' + i;"
            "let xhr = new XMLHttpRequest();"
            "xhr.open('GET', path);"
            "xhr.onload = function () { window.results[path] = xhr.responseText; };"
            "xhr.send();"
        "}"
        "</script>", static_cast<unsigned long>(count), pathPrefix];
}

// A nil frame targets the main frame without -mainFrame, which needs a reply from every process in the tree.
static NSUInteger resultCount(TestWKWebView *webView, WKFrameInfo *frame)
{
    if (!frame)
        return [[webView objectByEvaluatingJavaScript:@"Object.keys(window.results).length"] unsignedLongValue];
    return [[webView objectByEvaluatingJavaScript:@"Object.keys(window.results).length" inFrame:frame] unsignedLongValue];
}

static bool waitForParkedLoads(TrackingURLSchemeHandler *handler, NSString *pathPrefix, NSUInteger count)
{
    return Util::waitFor([&] {
        return [handler parkedCountForURLPathPrefix:pathPrefix] >= count;
    });
}

static bool waitForParkedLoadsOrDuplicateTask(TrackingURLSchemeHandler *handler, NSString *pathPrefix, NSUInteger count)
{
    return Util::waitFor([&] {
        return [handler parkedCountForURLPathPrefix:pathPrefix] >= count || [handler deliveredSameTaskTwice];
    });
}

static bool waitForStoppedLoads(TrackingURLSchemeHandler *handler, NSString *pathPrefix, NSUInteger count)
{
    return Util::waitFor([&] {
        return [handler stopCountForURLPathPrefix:pathPrefix] >= count;
    });
}

static bool waitForResults(TestWKWebView *webView, WKFrameInfo *frame, NSUInteger count)
{
    return Util::waitFor([&] {
        return resultCount(webView, frame) >= count;
    });
}

static void addCrossSiteIframe(TestWKWebView *webView, NSString *url)
{
    [webView evaluateJavaScript:[NSString stringWithFormat:@"const f = document.createElement('iframe'); f.id = 'child'; f.src = '%@'; document.body.appendChild(f)", url] completionHandler:nil];
}

static RetainPtr<TrackingURLSchemeHandler> parkingSchemeHandler()
{
    RetainPtr handler = adoptNS([TrackingURLSchemeHandler new]);
    handler.get().startURLSchemeTaskHandler = ^(TrackingURLSchemeHandler *trackingHandler, id<WKURLSchemeTask> task) {
        NSString *path = task.request.URL.path;
        if ([path isEqualToString:@"/main"])
            [trackingHandler respond:task text:loadParkingHTML(@"/aparked", parkedLoadsPerFrame).UTF8String mimeType:@"text/html"];
        else if ([path isEqualToString:@"/iframe"])
            [trackingHandler respond:task text:loadParkingHTML(@"/bparked", parkedLoadsPerFrame).UTF8String mimeType:@"text/html"];
        else if ([path hasPrefix:@"/aparked"] || [path hasPrefix:@"/bparked"])
            [trackingHandler park:task];
        else
            EXPECT_TRUE(false);
    };
    return handler;
}

static std::pair<RetainPtr<TestWKWebView>, RetainPtr<TestNavigationDelegate>> viewAndDelegateWithSchemeHandler(TrackingURLSchemeHandler *handler, bool siteIsolationEnabled)
{
    RetainPtr configuration = adoptNS([WKWebViewConfiguration new]);
    [configuration setURLSchemeHandler:handler forURLScheme:@"customscheme"];
    return siteIsolatedViewAndDelegate(configuration, CGRectZero, siteIsolationEnabled);
}

TEST(SiteIsolation, URLSchemeTaskIdentifierCollisionAcrossProcesses)
{
    RetainPtr handler = parkingSchemeHandler();
    auto [webView, navigationDelegate] = viewAndDelegateWithSchemeHandler(handler.get(), true);

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"customscheme://example.com/main"]]];
    [navigationDelegate waitForDidFinishNavigation];

    EXPECT_TRUE(waitForParkedLoads(handler.get(), @"/aparked", parkedLoadsPerFrame));

    addCrossSiteIframe(webView.get(), @"customscheme://webkit.org/iframe");
    EXPECT_TRUE(waitForParkedLoadsOrDuplicateTask(handler.get(), @"/bparked", parkedLoadsPerFrame));

    EXPECT_FALSE([handler deliveredSameTaskTwice]);
    EXPECT_EQ([handler parkedCountForURLPathPrefix:@"/bparked"], parkedLoadsPerFrame);
    EXPECT_NE([webView mainFrame].info._processIdentifier, [webView firstChildFrame]._processIdentifier);

    [handler respondToParkedTasksWithURLPathPrefix:@"/aparked" text:"a-data"];
    [handler respondToParkedTasksWithURLPathPrefix:@"/bparked" text:"b-data"];
    EXPECT_FALSE([handler raisedException]);

    EXPECT_TRUE(waitForResults(webView.get(), nil, parkedLoadsPerFrame));
    EXPECT_TRUE(waitForResults(webView.get(), [webView firstChildFrame], parkedLoadsPerFrame));
    EXPECT_WK_STREQ([webView stringByEvaluatingJavaScript:@"window.results['/aparked0']"], "a-data");
    EXPECT_WK_STREQ([webView stringByEvaluatingJavaScript:@"window.results['/bparked0']" inFrame:[webView firstChildFrame]], "b-data");
}

TEST(SiteIsolation, URLSchemeTaskIdentifierCollisionWithoutSiteIsolation)
{
    RetainPtr handler = parkingSchemeHandler();
    auto [webView, navigationDelegate] = viewAndDelegateWithSchemeHandler(handler.get(), false);

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"customscheme://example.com/main"]]];
    [navigationDelegate waitForDidFinishNavigation];
    EXPECT_TRUE(waitForParkedLoads(handler.get(), @"/aparked", parkedLoadsPerFrame));

    addCrossSiteIframe(webView.get(), @"customscheme://webkit.org/iframe");
    EXPECT_TRUE(waitForParkedLoadsOrDuplicateTask(handler.get(), @"/bparked", parkedLoadsPerFrame));

    EXPECT_FALSE([handler deliveredSameTaskTwice]);
    EXPECT_EQ([handler parkedCountForURLPathPrefix:@"/bparked"], parkedLoadsPerFrame);

    [handler respondToParkedTasksWithURLPathPrefix:@"/aparked" text:"a-data"];
    [handler respondToParkedTasksWithURLPathPrefix:@"/bparked" text:"b-data"];
    EXPECT_FALSE([handler raisedException]);
    EXPECT_TRUE(waitForResults(webView.get(), nil, parkedLoadsPerFrame));
}

TEST(SiteIsolation, URLSchemeTaskCancellationDoesNotCrossProcesses)
{
    RetainPtr handler = parkingSchemeHandler();
    auto [webView, navigationDelegate] = viewAndDelegateWithSchemeHandler(handler.get(), true);

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"customscheme://example.com/main"]]];
    [navigationDelegate waitForDidFinishNavigation];
    EXPECT_TRUE(waitForParkedLoads(handler.get(), @"/aparked", parkedLoadsPerFrame));

    addCrossSiteIframe(webView.get(), @"customscheme://webkit.org/iframe");
    EXPECT_TRUE(waitForParkedLoadsOrDuplicateTask(handler.get(), @"/bparked", parkedLoadsPerFrame));
    EXPECT_FALSE([handler deliveredSameTaskTwice]);

    [webView objectByEvaluatingJavaScript:@"document.getElementById('child').remove()"];
    EXPECT_TRUE(waitForStoppedLoads(handler.get(), @"/bparked", parkedLoadsPerFrame));

    EXPECT_EQ([handler stopCountForURLPathPrefix:@"/aparked"], 0u);
    EXPECT_EQ([handler parkedCountForURLPathPrefix:@"/aparked"], parkedLoadsPerFrame);

    [handler respondToParkedTasksWithURLPathPrefix:@"/aparked" text:"a-data"];
    EXPECT_FALSE([handler raisedException]);
    EXPECT_TRUE(waitForResults(webView.get(), nil, parkedLoadsPerFrame));
    EXPECT_WK_STREQ([webView stringByEvaluatingJavaScript:@"window.results['/aparked0']"], "a-data");
}

TEST(SiteIsolation, SynchronousURLSchemeTaskFromCrossSiteIframe)
{
    RetainPtr handler = adoptNS([TrackingURLSchemeHandler new]);
    handler.get().startURLSchemeTaskHandler = ^(TrackingURLSchemeHandler *trackingHandler, id<WKURLSchemeTask> task) {
        NSString *path = task.request.URL.path;
        if ([path isEqualToString:@"/main"])
            [trackingHandler respond:task text:loadParkingHTML(@"/aparked", parkedLoadsPerFrame).UTF8String mimeType:@"text/html"];
        else if ([path isEqualToString:@"/iframe"]) {
            [trackingHandler respond:task text:"<script>"
                "let xhr = new XMLHttpRequest();"
                "xhr.open('GET', '/syncsubresource', false);"
                "try { xhr.send(null); alert('sync:' + xhr.responseText); }"
                "catch (e) { alert('sync-failed:' + e); }"
                "</script>" mimeType:@"text/html"];
        } else if ([path isEqualToString:@"/syncsubresource"])
            [trackingHandler respond:task text:"sync-data" mimeType:@"text/plain"];
        else if ([path hasPrefix:@"/aparked"])
            [trackingHandler park:task];
        else
            EXPECT_TRUE(false);
    };
    auto [webView, navigationDelegate] = viewAndDelegateWithSchemeHandler(handler.get(), true);
    RetainPtr alertRecorder = adoptNS([BoundedAlertRecorder new]);
    webView.get().UIDelegate = alertRecorder.get();

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"customscheme://example.com/main"]]];
    [navigationDelegate waitForDidFinishNavigation];
    EXPECT_TRUE(waitForParkedLoads(handler.get(), @"/aparked", parkedLoadsPerFrame));

    addCrossSiteIframe(webView.get(), @"customscheme://webkit.org/iframe");

    EXPECT_WK_STREQ([alertRecorder waitForAlert], "sync:sync-data");
    EXPECT_FALSE([handler deliveredSameTaskTwice]);
    EXPECT_FALSE([handler raisedException]);
    EXPECT_EQ([handler stopCountForURLPathPrefix:@"/aparked"], 0u);
    EXPECT_EQ([handler parkedCountForURLPathPrefix:@"/aparked"], parkedLoadsPerFrame);

    [handler respondToParkedTasksWithURLPathPrefix:@"/aparked" text:"a-data"];
    EXPECT_FALSE([handler raisedException]);
    EXPECT_TRUE(waitForResults(webView.get(), nil, parkedLoadsPerFrame));
    for (NSUInteger i = 0; i < parkedLoadsPerFrame; ++i) {
        NSString *script = [NSString stringWithFormat:@"window.results['/aparked%lu']", static_cast<unsigned long>(i)];
        EXPECT_WK_STREQ([webView stringByEvaluatingJavaScript:script], "a-data");
    }
}

TEST(SiteIsolation, URLSchemeTasksStoppedWhenIframeProcessTerminates)
{
    RetainPtr handler = adoptNS([TrackingURLSchemeHandler new]);
    handler.get().startURLSchemeTaskHandler = ^(TrackingURLSchemeHandler *trackingHandler, id<WKURLSchemeTask> task) {
        NSString *path = task.request.URL.path;
        if ([path isEqualToString:@"/main"])
            [trackingHandler respond:task text:loadParkingHTML(@"/aparked", 1).UTF8String mimeType:@"text/html"];
        else if ([path isEqualToString:@"/iframe"])
            [trackingHandler respond:task text:loadParkingHTML(@"/bparked", 1).UTF8String mimeType:@"text/html"];
        else if ([path hasPrefix:@"/aparked"] || [path hasPrefix:@"/bparked"])
            [trackingHandler park:task];
        else
            EXPECT_TRUE(false);
    };
    auto [webView, navigationDelegate] = viewAndDelegateWithSchemeHandler(handler.get(), true);

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"customscheme://example.com/main"]]];
    [navigationDelegate waitForDidFinishNavigation];
    EXPECT_TRUE(waitForParkedLoads(handler.get(), @"/aparked", 1));

    addCrossSiteIframe(webView.get(), @"customscheme://webkit.org/iframe");
    EXPECT_TRUE(waitForParkedLoads(handler.get(), @"/bparked", 1));

    // Query the frame tree before the kill; -mainFrame waits for a reply from every process with no timeout.
    pid_t mainFramePID = [webView mainFrame].info._processIdentifier;
    pid_t iframePID = [webView firstChildFrame]._processIdentifier;
    ASSERT_NE(iframePID, 0);
    ASSERT_NE(iframePID, mainFramePID);

    kill(iframePID, 9);

    EXPECT_TRUE(waitForStoppedLoads(handler.get(), @"/bparked", 1));

    EXPECT_EQ([handler stopCountForURLPathPrefix:@"/aparked"], 0u);
    EXPECT_EQ([handler parkedCountForURLPathPrefix:@"/aparked"], 1u);
    [handler respondToParkedTasksWithURLPathPrefix:@"/aparked" text:"a-data"];
    EXPECT_FALSE([handler raisedException]);
}

TEST(SiteIsolation, URLSchemeTaskRedirectFromCrossSiteIframeWithCollidingIdentifiers)
{
    RetainPtr handler = adoptNS([TrackingURLSchemeHandler new]);
    handler.get().startURLSchemeTaskHandler = ^(TrackingURLSchemeHandler *trackingHandler, id<WKURLSchemeTask> task) {
        NSString *path = task.request.URL.path;
        if ([path isEqualToString:@"/main"])
            [trackingHandler respond:task text:loadParkingHTML(@"/aparked", parkedLoadsPerFrame).UTF8String mimeType:@"text/html"];
        else if ([path isEqualToString:@"/iframe"]) {
            [trackingHandler respond:task text:"<script>"
                "let xhr = new XMLHttpRequest();"
                "xhr.open('GET', '/beforeredirect');"
                "xhr.onload = function () { alert(xhr.responseURL + ' ' + xhr.responseText); };"
                "xhr.send();"
                "</script>" mimeType:@"text/html"];
        } else if ([path isEqualToString:@"/beforeredirect"]) {
            RetainPtr newRequest = adoptNS([[NSURLRequest alloc] initWithURL:[NSURL URLWithString:@"customscheme://webkit.org/afterredirect"]]);
            [(id<WKURLSchemeTaskPrivate>)task _willPerformRedirection:adoptNS([NSURLResponse new]).get() newRequest:newRequest.get() completionHandler:^(NSURLRequest *) {
                [trackingHandler respond:task text:"redirected-data" mimeType:@"text/plain"];
            }];
        } else if ([path hasPrefix:@"/aparked"])
            [trackingHandler park:task];
        else
            EXPECT_TRUE(false);
    };
    auto [webView, navigationDelegate] = viewAndDelegateWithSchemeHandler(handler.get(), true);
    RetainPtr alertRecorder = adoptNS([BoundedAlertRecorder new]);
    webView.get().UIDelegate = alertRecorder.get();

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"customscheme://example.com/main"]]];
    [navigationDelegate waitForDidFinishNavigation];
    EXPECT_TRUE(waitForParkedLoads(handler.get(), @"/aparked", parkedLoadsPerFrame));

    addCrossSiteIframe(webView.get(), @"customscheme://webkit.org/iframe");

    EXPECT_WK_STREQ([alertRecorder waitForAlert], "customscheme://webkit.org/afterredirect redirected-data");
    EXPECT_FALSE([handler deliveredSameTaskTwice]);
    EXPECT_FALSE([handler raisedException]);
}

TEST(SiteIsolation, StorageSiteValidationCustomScheme)
{
    HTTPServer server({
        { "/main"_s, { ""_s } },
        { "/iframe"_s, { ""_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr configuration = adoptNS([WKWebViewConfiguration new]);
    RetainPtr handler = adoptNS([TestURLSchemeHandler new]);
    handler.get().startURLSchemeTaskHandler = ^(WKWebView *, id<WKURLSchemeTask> task) {
        if ([task.request.URL.path isEqualToString:@"/main"])
            respond(task, "<iframe src='customscheme://webkit.org/iframe'></iframe>");
        else if ([task.request.URL.path isEqualToString:@"/iframe"])
            respond(task, "<script>sessionStorage.setItem('key', 'value'); alert(sessionStorage.getItem('key'))</script>");
        else
            EXPECT_TRUE(false);
    };
    [configuration setURLSchemeHandler:handler.get() forURLScheme:@"customscheme"];
    [[configuration websiteDataStore] _setStorageSiteValidationEnabled:YES];
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(configuration);
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"customscheme://example.com/main"]]];
    EXPECT_WK_STREQ([webView _test_waitForAlert], "value");
}

TEST(SiteIsolation, ThemeColor)
{
    HTTPServer server({
        { "/example"_s, {
            "<style> html { background-color: blue } </style>"
            "<meta name='theme-color' content='red'><iframe src='https://webkit.org/webkit'></iframe>"_s
        } },
        { "/webkit"_s, {
            "<style> html { background-color: red } </style>"
            "<meta name='theme-color' content='blue'>"_s
        } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, delegate] = siteIsolatedViewAndDelegate(server);
    EXPECT_FALSE([webView themeColor]);
    EXPECT_TRUE([webView underPageBackgroundColor]);

    __block bool observedThemeColor { false };
    __block bool observedUnderPageBackgroundColor { false };
    RetainPtr observer = adoptNS([TestObserver new]);
    observer.get().observeValueForKeyPath = ^(NSString *path, id view) {
        RetainPtr sRGBColorSpace = adoptCF(CGColorSpaceCreateWithName(kCGColorSpaceSRGB));
        if ([path isEqualToString:@"themeColor"]) {
            RetainPtr redColor = adoptCF(CGColorCreate(sRGBColorSpace.get(), redColorComponents));
            EXPECT_TRUE(CGColorEqualToColor([[view themeColor] CGColor], redColor.get()));
            observedThemeColor = true;
        } else {
            EXPECT_WK_STREQ(path, "underPageBackgroundColor");
            RetainPtr blueColor = adoptCF(CGColorCreate(sRGBColorSpace.get(), blueColorComponents));
            EXPECT_TRUE(CGColorEqualToColor([[view underPageBackgroundColor] CGColor], blueColor.get()));
            observedUnderPageBackgroundColor = true;
        }
    };
    [webView.get() addObserver:observer.get() forKeyPath:@"themeColor" options:NSKeyValueObservingOptionNew context:nil];
    [webView.get() addObserver:observer.get() forKeyPath:@"underPageBackgroundColor" options:NSKeyValueObservingOptionNew context:nil];

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    [delegate waitForDidFinishNavigation];
    [webView waitForNextPresentationUpdate];
    Util::run(&observedThemeColor);
    Util::run(&observedUnderPageBackgroundColor);
    Util::runFor(0.1_s);

    [webView.get() removeObserver:observer.get() forKeyPath:@"themeColor"];
    [webView.get() removeObserver:observer.get() forKeyPath:@"underPageBackgroundColor"];
}

TEST(SiteIsolation, SandboxFlags)
{
    NSString *checkAlertJS = @"alert('alerted');window.open('https://example.com/opened');window.webkit.messageHandlers.testHandler.postMessage('testHandler')";

    HTTPServer server({
        { "/example"_s, { "<iframe sandbox='allow-scripts' id='testiframe' src='https://webkit.org/iframe'></iframe>"_s } },
        { "/iframe"_s, { "hi"_s } },
        { "/check-when-loaded"_s, { [NSString stringWithFormat:@"<script>onload = ()=>{ %@ }</script>", checkAlertJS] } },
        { "/csp-forbids-alert"_s, { { { "Content-Security-Policy"_s, "sandbox allow-scripts"_s } }, "<script>alert('alerted');window.webkit.messageHandlers.testHandler.postMessage('testHandler')</script>"_s } },
        { "/opened"_s, { "hi"_s } },
    }, HTTPServer::Protocol::HttpsProxy);

    bool receivedMessage { false };
    bool receivedAlert { false };
    bool receivedOpen { false };
    auto reset = [&] {
        receivedMessage = false;
        receivedAlert = false;
        receivedOpen = false;
    };

    WebViewAndDelegates openedWebViewAndDelegates;
    auto webViewAndDelegates = makeSiteIsolatedWebViewAndDelegates(server);
    RetainPtr webView = webViewAndDelegates.webView;
    webView.get().configuration.preferences.javaScriptCanOpenWindowsAutomatically = YES;
    [webViewAndDelegates.messageHandler addMessage:@"testHandler" withHandler:[&] {
        receivedMessage = true;
    }];
    RetainPtr uiDelegate = webViewAndDelegates.uiDelegate;
    uiDelegate.get().runJavaScriptAlertPanelWithMessage = [&](WKWebView *, NSString *alert, WKFrameInfo *, void (^completionHandler)()) {
        receivedAlert = true;
        completionHandler();
    };
    auto returnNilOpenedView = [&](WKWebViewConfiguration *, WKNavigationAction *, WKWindowFeatures *) -> WKWebView * {
        receivedOpen = true;
        return nil;
    };
    auto returnNonNilOpenedView = [&](WKWebViewConfiguration *configuration, WKNavigationAction *, WKWindowFeatures *) -> WKWebView * {
        EXPECT_FALSE(openedWebViewAndDelegates.webView);
        openedWebViewAndDelegates = WebViewAndDelegates {
            adoptNS([[TestWKWebView alloc] initWithFrame:CGRectZero configuration:configuration]),
            nil,
            adoptNS([TestNavigationDelegate new]),
            uiDelegate
        };
        openedWebViewAndDelegates.webView.get().UIDelegate = uiDelegate.get();
        openedWebViewAndDelegates.webView.get().navigationDelegate = openedWebViewAndDelegates.navigationDelegate.get();
        [openedWebViewAndDelegates.navigationDelegate allowAnyTLSCertificate];
        receivedOpen = true;
        return openedWebViewAndDelegates.webView.get();
    };
    uiDelegate.get().createWebViewWithConfiguration = returnNilOpenedView;

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    [webViewAndDelegates.navigationDelegate waitForDidFinishNavigation];
    [webView evaluateJavaScript:checkAlertJS inFrame:[webView firstChildFrame] completionHandler:nil];
    Util::run(&receivedMessage);
    EXPECT_FALSE(receivedAlert);
    EXPECT_FALSE(receivedOpen);

    reset();
    [webView evaluateJavaScript:@"let i = document.getElementById('testiframe'); i.sandbox = 'allow-scripts allow-modals'" completionHandler:^(id, NSError *) {
        [webView evaluateJavaScript:checkAlertJS inFrame:[webView firstChildFrame] completionHandler:nil];
    }];
    Util::run(&receivedMessage);
    // The second warning of https://html.spec.whatwg.org/multipage/iframe-embed-object.html#attr-iframe-sandbox
    // says we shouldn't change the effective sandbox until an iframe navigates.
    EXPECT_FALSE(receivedAlert);
    EXPECT_FALSE(receivedOpen);

    reset();
    [webView evaluateJavaScript:@"i.src = 'https://apple.com/check-when-loaded'" completionHandler:nil];
    Util::run(&receivedMessage);
    EXPECT_TRUE(receivedAlert);
    EXPECT_FALSE(receivedOpen);

    reset();
    [webView evaluateJavaScript:@"i.src = 'https://example.org/csp-forbids-alert'" completionHandler:nil];
    Util::run(&receivedMessage);
    EXPECT_FALSE(receivedAlert);
    EXPECT_FALSE(receivedOpen);

    reset();
    [webView evaluateJavaScript:@"i.src = 'https://example.org/check-when-loaded'" completionHandler:nil];
    Util::run(&receivedMessage);
    EXPECT_TRUE(receivedAlert);
    EXPECT_FALSE(receivedOpen);

    reset();
    [webView evaluateJavaScript:@"i.removeAttribute('sandbox'); i.src = 'https://apple.com/check-when-loaded'" completionHandler:nil];
    Util::run(&receivedMessage);
    EXPECT_TRUE(receivedAlert);
    EXPECT_TRUE(receivedOpen);

    reset();
    uiDelegate.get().createWebViewWithConfiguration = returnNonNilOpenedView;
    [webView evaluateJavaScript:@"i.sandbox = 'allow-scripts allow-popups'; i.src = 'https://apple.com/check-when-loaded'" completionHandler:nil];
    while (!openedWebViewAndDelegates.webView)
        Util::spinRunLoop();
    [openedWebViewAndDelegates.navigationDelegate waitForDidFinishNavigation];
    Util::run(&receivedMessage);
    EXPECT_FALSE(receivedAlert);
    EXPECT_TRUE(receivedOpen);

    reset();
    uiDelegate.get().createWebViewWithConfiguration = returnNilOpenedView;
    [openedWebViewAndDelegates.webView evaluateJavaScript:checkAlertJS completionHandler:nil];
    Util::run(&receivedMessage);
    EXPECT_FALSE(receivedAlert);
    EXPECT_TRUE(receivedOpen);

    reset();
    uiDelegate.get().createWebViewWithConfiguration = returnNonNilOpenedView;
    openedWebViewAndDelegates.webView = nil;
    [webView evaluateJavaScript:@"i.sandbox = 'allow-scripts allow-popups allow-popups-to-escape-sandbox'; i.src = 'https://apple.com/check-when-loaded'" completionHandler:nil];
    while (!openedWebViewAndDelegates.webView)
        Util::spinRunLoop();
    [openedWebViewAndDelegates.navigationDelegate waitForDidFinishNavigation];
    Util::run(&receivedMessage);
    EXPECT_FALSE(receivedAlert);
    EXPECT_TRUE(receivedOpen);

    reset();
    uiDelegate.get().createWebViewWithConfiguration = returnNilOpenedView;
    [openedWebViewAndDelegates.webView evaluateJavaScript:checkAlertJS completionHandler:nil];
    Util::run(&receivedMessage);
    EXPECT_TRUE(receivedAlert);
    EXPECT_TRUE(receivedOpen);
}

TEST(SiteIsolation, SandboxFlagsDuringNavigation)
{
    bool receivedIframe2Request { false };
    HTTPServer server { HTTPServer::UseCoroutines::Yes, [&](Connection connection) -> ConnectionTask {
        while (true) {
            auto path = HTTPServer::parsePath(co_await connection.awaitableReceiveHTTPRequest());
            if (path == "/example"_s) {
                co_await connection.awaitableSend(HTTPResponse("<iframe sandbox='allow-scripts' id='testiframe' src='https://webkit.org/iframe1'></iframe>"_s).serialize());
                continue;
            }
            if (path == "/iframe1"_s) {
                co_await connection.awaitableSend(HTTPResponse("hi"_s).serialize());
                continue;
            }
            if (path == "/iframe2"_s) {
                receivedIframe2Request = true;
                // Never respond.
                continue;
            }
            EXPECT_FALSE(true);
        }
    }, HTTPServer::Protocol::HttpsProxy };

    NSString *checkAlertJS = @"alert('alerted');window.webkit.messageHandlers.testHandler.postMessage('testHandler')";

    bool receivedMessage { false };
    bool receivedAlert { false };
    auto reset = [&] {
        receivedMessage = false;
        receivedAlert = false;
        receivedIframe2Request = false;
    };

    auto webViewAndDelegates = makeSiteIsolatedWebViewAndDelegates(server);
    RetainPtr webView = webViewAndDelegates.webView;
    webViewAndDelegates.uiDelegate.get().runJavaScriptAlertPanelWithMessage = [&](WKWebView *, NSString *alert, WKFrameInfo *, void (^completionHandler)()) {
        receivedAlert = true;
        completionHandler();
    };
    [webViewAndDelegates.messageHandler addMessage:@"testHandler" withHandler:[&] {
        receivedMessage = true;
    }];
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    [webViewAndDelegates.navigationDelegate waitForDidFinishNavigation];
    [webView evaluateJavaScript:checkAlertJS inFrame:[webView firstChildFrame] completionHandler:nil];
    Util::run(&receivedMessage);
    EXPECT_FALSE(receivedAlert);

    reset();
    [webView evaluateJavaScript:@"let i = document.getElementById('testiframe'); i.sandbox = 'allow-scripts allow-modals'; i.src='https://webkit.org/iframe2'" completionHandler:nil];
    Util::run(&receivedIframe2Request);
    [webView evaluateJavaScript:checkAlertJS inFrame:[webView firstChildFrame] completionHandler:nil];
    Util::run(&receivedMessage);
    EXPECT_FALSE(receivedAlert);
}

TEST(SiteIsolation, SandboxFlagsRemovedBeforeSameSiteNavigation)
{
    NSString *checkAlertJS = @"alert('alerted');window.open('https://example.com/opened');window.webkit.messageHandlers.testHandler.postMessage('testHandler')";

    HTTPServer server({
        { "/example"_s, { "<iframe sandbox='allow-scripts allow-modals' id='testiframe' src='https://webkit.org/iframe1'></iframe>"_s } },
        { "/iframe1"_s, { "hi"_s } },
        { "/iframe2"_s, { [NSString stringWithFormat:@"<script>onload = ()=>{ %@ }</script>", checkAlertJS] } },
        { "/opened"_s, { "hi"_s } },
    }, HTTPServer::Protocol::HttpsProxy);

    bool receivedMessage { false };
    bool receivedAlert { false };
    bool receivedOpen { false };
    auto reset = [&] {
        receivedMessage = false;
        receivedAlert = false;
        receivedOpen = false;
    };

    auto webViewAndDelegates = makeSiteIsolatedWebViewAndDelegates(server);
    RetainPtr webView = webViewAndDelegates.webView;
    webView.get().configuration.preferences.javaScriptCanOpenWindowsAutomatically = YES;
    [webViewAndDelegates.messageHandler addMessage:@"testHandler" withHandler:[&] {
        receivedMessage = true;
    }];
    RetainPtr uiDelegate = webViewAndDelegates.uiDelegate;
    uiDelegate.get().runJavaScriptAlertPanelWithMessage = [&](WKWebView *, NSString *, WKFrameInfo *, void (^completionHandler)()) {
        receivedAlert = true;
        completionHandler();
    };
    uiDelegate.get().createWebViewWithConfiguration = [&](WKWebViewConfiguration *, WKNavigationAction *, WKWindowFeatures *) -> WKWebView * {
        receivedOpen = true;
        return nil;
    };

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    [webViewAndDelegates.navigationDelegate waitForDidFinishNavigation];
    [webView evaluateJavaScript:checkAlertJS inFrame:[webView firstChildFrame] completionHandler:nil];
    Util::run(&receivedMessage);
    EXPECT_TRUE(receivedAlert);
    EXPECT_FALSE(receivedOpen);

    reset();
    // iframe2 is same-site with iframe1, so the frame stays in the process it is already in and the
    // now-empty sandbox flags have to be delivered by the load itself rather than by frame creation.
    [webView evaluateJavaScript:@"let i = document.getElementById('testiframe'); i.removeAttribute('sandbox'); i.src = 'https://webkit.org/iframe2'" completionHandler:nil];
    Util::run(&receivedMessage);
    EXPECT_TRUE(receivedAlert);
    EXPECT_TRUE(receivedOpen);
}

TEST(SiteIsolation, RedirectToCSP)
{
    HTTPServer server({
        { "/example"_s, { "<iframe src='https://webkit.org/initial'></iframe>"_s } },
        { "/initial"_s, { 302, { { "Location"_s, "https://example.org/redirected"_s } }, "redirecting..."_s } },
        { "/redirected"_s, { { { "Content-Type"_s, "text/html"_s }, { "Content-Security-Policy"_s, "frame-ancestors 'none'"_s } }, "hi"_s } },
    }, HTTPServer::Protocol::HttpsProxy);
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server);
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    [navigationDelegate waitForDidFinishNavigation];
}

TEST(SiteIsolation, IframeWithCSPHeaderForFrameAncestors)
{
    auto html = "<script>"
    "let origins = location.ancestorOrigins;"
    "let array = [];"
    "for (var i = 0; i < origins.length; i = i + 1) { array.push(origins.item(i)); };"
    "alert(array)"
    "</script>"_s;

    HTTPServer server({
        { "/"_s, { "<iframe src='https://webkit.org/iframe'></iframe>"_s } },
        { "/iframe"_s, { { { "Content-Type"_s, "text/html"_s }, { "Content-Security-Policy"_s, "frame-ancestors https://example.com"_s } }, html } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server);
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com"]]];
    EXPECT_WK_STREQ([webView _test_waitForAlert], "https://example.com");
}

TEST(SiteIsolation, CrossSiteIframeWithUpgradeInsecureRequestsHeader)
{
    HTTPServer server({
        { "/example"_s, { "<iframe src='https://webkit.org/webkit'></iframe>"_s } },
        { "/webkit"_s, { { { "Content-Type"_s, "text/html"_s }, { "Content-Security-Policy"_s, "upgrade-insecure-requests"_s } }, "hi"_s } },
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server);
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    [navigationDelegate waitForDidFinishNavigation];

    checkFrameTreesInProcesses(webView.get(), {
        { "https://example.com"_s,
            { { RemoteFrame } }
        }, { RemoteFrame,
            { { "https://webkit.org"_s } }
        },
    });
}

TEST(SiteIsolation, NavigationAfterWindowOpenWithUpgradeInsecureRequestsHeader)
{
    HTTPServer server({
        { "/example"_s, { "<script>w = window.open('https://webkit.org/webkit')</script>"_s } },
        { "/webkit"_s, { { { "Content-Type"_s, "text/html"_s }, { "Content-Security-Policy"_s, "upgrade-insecure-requests"_s } }, "hi"_s } },
        { "/example_opened_after_navigation"_s, { { { "Content-Type"_s, "text/html"_s }, { "Content-Security-Policy"_s, "upgrade-insecure-requests"_s } }, "hi"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [opener, opened] = openerAndOpenedViews(server);
    checkFrameTreesInProcesses(opener.webView.get(), { { "https://example.com"_s }, { RemoteFrame } });
    checkFrameTreesInProcesses(opened.webView.get(), { { RemoteFrame }, { "https://webkit.org"_s } });

    [opened.webView evaluateJavaScript:@"window.location = 'https://example.com/example_opened_after_navigation'" completionHandler:nil];
    [opened.navigationDelegate waitForDidFinishNavigation];

    checkFrameTreesInProcesses(opener.webView.get(), { { "https://example.com"_s } });
    checkFrameTreesInProcesses(opened.webView.get(), { { "https://example.com"_s } });
}

TEST(SiteIsolation, EmptyWindowOpenCommitsWithUpgradeInsecureRequests)
{
    HTTPServer server({
        { "/example"_s, { { { "Content-Type"_s, "text/html"_s }, { "Content-Security-Policy"_s, "upgrade-insecure-requests"_s } }, "<script>w = window.open()</script>"_s } },
    }, HTTPServer::Protocol::HttpsProxy);

    __block RetainPtr<TestWKWebView> openedWebView;
    __block RetainPtr<TestNavigationDelegate> openedNavigationDelegate;
    __block bool openedDidCommit = false;

    auto [openerWebView, openerNavigationDelegate] = siteIsolatedViewAndDelegate(server);
    RetainPtr uiDelegate = adoptNS([TestUIDelegate new]);
    uiDelegate.get().createWebViewWithConfiguration = ^(WKWebViewConfiguration *configuration, WKNavigationAction *, WKWindowFeatures *) {
        enableSiteIsolation(configuration);
        openedNavigationDelegate = adoptNS([TestNavigationDelegate new]);
        openedNavigationDelegate.get().didCommitNavigation = ^(WKWebView *, WKNavigation *) {
            openedDidCommit = true;
        };
        openedWebView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectMake(0, 0, 800, 600) configuration:configuration]);
        openedWebView.get().navigationDelegate = openedNavigationDelegate.get();
        return openedWebView.get();
    };
    openerWebView.get().UIDelegate = uiDelegate.get();
    openerWebView.get().configuration.preferences.javaScriptCanOpenWindowsAutomatically = YES;

    [openerWebView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    [openerNavigationDelegate waitForDidFinishNavigation];

    while (!openedDidCommit)
        Util::spinRunLoop();

    EXPECT_NOT_NULL(openedWebView.get().URL);
}

TEST(SiteIsolation, MultipleWebViewsWithSameOpenedConfiguration)
{
    HTTPServer server({
        { "/example"_s, { "<iframe src='/iframe'></iframe>"_s } },
        { "/iframe"_s, {
            "<script>onload = () => { document.getElementById('mylink').click() }</script>"
            "<a href='/popup' target='_blank' id='mylink'>link</a>"_s
        } },
        { "/popup"_s, { "hi"_s } },
    }, HTTPServer::Protocol::HttpsProxy);
    auto [opener, opened] = openerAndOpenedViews(server, @"https://example.com/example", false);
    RetainPtr webView2 = adoptNS([[WKWebView alloc] initWithFrame:CGRectZero configuration:opened.webView.get().configuration]);
    [opened.navigationDelegate waitForDidFinishNavigation];
    [webView2 loadURL:[NSURL URLWithString:@"https://example.com/popup"]];
    [webView2 _test_waitForDidFinishNavigation];
}

TEST(SiteIsolation, IframeOpener)
{
    auto mainFrameHTML = "<script>"
    "    window.addEventListener('message', (event) => {"
    "        alert('main frame received ' + event.data)"
    "    }, false);"
    "    onload = () => { window.open('https://example.com/iframe', 'myframename') }"
    "</script>"
    "<iframe name='myframename'></iframe>"_s;

    auto iframeHTML = "<script>"
    "    window.addEventListener('message', (event) => {"
    "        alert('child frame received ' + event.data)"
    "    }, false);"
    "    try { window.opener.postMessage('hello', '*') } catch (e) { alert('error ' + e) }"
    "</script>"_s;

    HTTPServer server({
        { "/example"_s, { mainFrameHTML } },
        { "/iframe"_s, { iframeHTML } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server);
    auto verifyThatOpenerIsParent = [webView = RetainPtr { webView }](bool openerShouldBeParent) {
        auto value = openerShouldBeParent ? "1" : "0";
        EXPECT_WK_STREQ([webView stringByEvaluatingJavaScript:@"window.frames[0].opener == self"], value);
        EXPECT_WK_STREQ([webView stringByEvaluatingJavaScript:@"window.opener == window.parent" inFrame:[webView firstChildFrame]], value);
    };

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    EXPECT_WK_STREQ([webView _test_waitForAlert], "main frame received hello");
    verifyThatOpenerIsParent(true);

    [webView evaluateJavaScript:@"window.open('https://webkit.org/iframe', 'myframename')" completionHandler:nil];
    EXPECT_WK_STREQ([webView _test_waitForAlert], "main frame received hello");
    verifyThatOpenerIsParent(true);

    [webView evaluateJavaScript:@"window.open('https://webkit.org/iframe', 'myframename')" inFrame:[webView firstChildFrame] completionHandler:nil];
    EXPECT_WK_STREQ([webView _test_waitForAlert], "child frame received hello");
    verifyThatOpenerIsParent(false);

    [webView evaluateJavaScript:@"window.open('https://webkit.org/iframe', 'myframename')" completionHandler:nil];
    EXPECT_WK_STREQ([webView _test_waitForAlert], "main frame received hello");
    verifyThatOpenerIsParent(true);
}

TEST(SiteIsolation, CrossProtocolNavigationWithAboutURL)
{
    HTTPServer secureServer({
        { "/example"_s, { "hi"_s } },
    }, HTTPServer::Protocol::HttpsProxy);

    HTTPServer plaintextServer({
        { "http://example.com/example"_s, { "hi"_s } },
    });

    RetainPtr navigationDelegate = adoptNS([TestNavigationDelegate new]);
    [navigationDelegate allowAnyTLSCertificate];
    RetainPtr storeConfiguration = adoptNS([[_WKWebsiteDataStoreConfiguration alloc] initNonPersistentConfiguration]);
    [storeConfiguration setHTTPSProxy:[NSURL URLWithString:[NSString stringWithFormat:@"https://127.0.0.1:%d/", secureServer.port()]]];
    [storeConfiguration setHTTPProxy:[NSURL URLWithString:[NSString stringWithFormat:@"https://127.0.0.1:%d/", plaintextServer.port()]]];
    RetainPtr viewConfiguration = adoptNS([WKWebViewConfiguration new]);
    [viewConfiguration setWebsiteDataStore:adoptNS([[WKWebsiteDataStore alloc] _initWithConfiguration:storeConfiguration.get()]).get()];
    enableSiteIsolation(viewConfiguration.get());
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectZero configuration:viewConfiguration.get()]);
    webView.get().navigationDelegate = navigationDelegate.get();

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    [navigationDelegate waitForDidFinishNavigation];
    auto processIdentifier1 = [webView _webProcessIdentifier];

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"about:blank"]]];
    [navigationDelegate waitForDidFinishNavigation];
    auto processIdentifier2 = [webView _webProcessIdentifier];
    EXPECT_EQ(processIdentifier1, processIdentifier2);

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"http://example.com/example"]]];
    [navigationDelegate waitForDidFinishNavigation];
    auto processIdentifier3 = [webView _webProcessIdentifier];
    // Process should not be reused as protocols are different.
    EXPECT_NE(processIdentifier2, processIdentifier3);
}

TEST(SiteIsolation, FormSubmit)
{
    auto mainHTML = "<script>onload=()=>{onlyform.submit()}</script>"
    "<iframe name='onlyiframe' src='https://webkit.org/iframe'></iframe>"
    "<form action='alert_when_loaded' method='get' target='onlyiframe' id='onlyform'><input type='hidden' name='textname' value='textvalue'>"_s;

    HTTPServer server({
        { "/example"_s, { mainHTML } },
        { "/iframe"_s, { "hi"_s } },
        { "/alert_when_loaded?textname=textvalue"_s, { "<script>alert(window.location.search)</script>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server);

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    EXPECT_WK_STREQ([webView _test_waitForAlert], "?textname=textvalue");
    checkFrameTreesInProcesses(webView.get(), {
        { "https://example.com"_s,
            { { "https://example.com"_s } }
        }
    });
}

TEST(SiteIsolation, ContentRuleListFrameURL)
{
    HTTPServer server({
        { "/example"_s, { "<iframe src='https://webkit.org/iframe'></iframe>"_s } },
        { "/iframe"_s, { "<script>fetch('/example')</script>"_s } },
        { "/alert_when_loaded"_s, { "<script>alert('loaded second iframe')</script>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server);
    __block WKWebViewConfiguration *configuration = [webView configuration];

    __block bool doneClearing { false };
    [[WKContentRuleListStore defaultStore] removeContentRuleListForIdentifier:@"Test" completionHandler:^(NSError *error) {
        doneClearing = true;
    }];
    TestWebKitAPI::Util::run(&doneClearing);

    __block bool doneCompiling = false;
    static NSString *filterSource = @"["
        "{\"action\":{\"type\":\"block\"},\"trigger\":{\"url-filter\":\"should_not_match\", \"if-frame-url\":[\"should_not_match\"]}}"
    "]";
    [[WKContentRuleListStore defaultStore] compileContentRuleListForIdentifier:@"Test" encodedContentRuleList:filterSource completionHandler:^(WKContentRuleList *ruleList, NSError *error) {
        [configuration.userContentController addContentRuleList:ruleList];
        doneCompiling = true;
    }];
    TestWebKitAPI::Util::run(&doneCompiling);

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    [navigationDelegate waitForDidFinishNavigation];

    [webView evaluateJavaScript:@"var iframe = document.createElement('iframe');document.body.appendChild(iframe);iframe.src = 'https://webkit.org/alert_when_loaded'" completionHandler:nil];
    EXPECT_WK_STREQ([webView _test_waitForAlert], "loaded second iframe");
}

TEST(SiteIsolation, FrameServerTrust)
{
    HTTPServer plaintextServer({
        { "/"_s, { "<iframe src='https://webkit.org/iframe'></iframe>"_s } },
    });
    HTTPServer secureServer({
        { "/iframe"_s, { "<script>alert('iframe loaded')</script>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    __block bool receivedAlert { false };
    RetainPtr uiDelegate = adoptNS([TestUIDelegate new]);
    uiDelegate.get().runJavaScriptAlertPanelWithMessage = ^(WKWebView *, NSString *message, WKFrameInfo *frameInfo, void (^completionHandler)(void)) {
        EXPECT_WK_STREQ(message, "iframe loaded");
        EXPECT_NOT_NULL(frameInfo._serverTrust);
        EXPECT_TRUE([TestCertificates verifyCertificateAndPublicKeyOfTrust:frameInfo._serverTrust]);
        completionHandler();
        receivedAlert = true;
    };

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(secureServer);
    webView.get().UIDelegate = uiDelegate.get();
    [webView loadRequest:plaintextServer.request()];
    Util::run(&receivedAlert);
    EXPECT_NULL([webView mainFrame].info._serverTrust);
    EXPECT_TRUE([TestCertificates verifyCertificateAndPublicKeyOfTrust:[webView firstChildFrame]._serverTrust]);
}

TEST(SiteIsolation, FramesDuringProvisionalNavigation)
{
    HTTPServer server({
        { "/example"_s, { "<iframe src='https://webkit.org/iframe'></iframe>"_s } },
        { "/iframe"_s, { "hi"_s } },
        { "/second_iframe"_s, { TestWebKitAPI::HTTPResponse::Behavior::NeverSendResponse } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server, CGRectMake(0, 0, 800, 600));
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    [navigationDelegate waitForDidFinishNavigation];
    EXPECT_EQ(server.totalRequests(), 2u);

    [webView evaluateJavaScript:@"var iframe = document.createElement('iframe');document.body.appendChild(iframe);iframe.src = 'https://webkit.org/second_iframe'" completionHandler:nil];
    while (server.totalRequests() < 3)
        Util::spinRunLoop();
    EXPECT_EQ([[webView objectByEvaluatingJavaScript:@"window.parent.length" inFrame:[webView firstChildFrame]] intValue], 2);

    checkFrameTreesInProcesses(webView.get(), {
        { "https://example.com"_s,
            { { RemoteFrame }, { "https://example.com"_s } }
        }, { RemoteFrame,
            { { "https://webkit.org"_s }, { RemoteFrame } }
        },
    });
}

TEST(SiteIsolation, DoAfterNextPresentationUpdate)
{
    HTTPServer server({
        { "/main"_s, { "<iframe src='https://webkit2.org/text'></iframe><iframe src='https://webkit3.org/text'></iframe>"_s } },
        { "/navigatefrom"_s, { "<script>window.location='https://webkit2.org/navigateto'</script>"_s } },
        { "/navigateto"_s, { "<iframe src='https://webkit1.org/alert'></iframe>"_s } },
        { "/alert"_s, { "<script>alert('loaded')</script>"_s } },
        { "/text"_s, { "hi"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto webViewAndDelegates = makeSiteIsolatedWebViewAndDelegates(server);
    RetainPtr webView = webViewAndDelegates.webView;
    RetainPtr navigationDelegate = webViewAndDelegates.navigationDelegate;
    RetainPtr uiDelegate = webViewAndDelegates.uiDelegate;
    RetainPtr<WKWebView> openedWebView;
    uiDelegate.get().createWebViewWithConfiguration = [&](WKWebViewConfiguration *configuration, WKNavigationAction *action, WKWindowFeatures *windowFeatures) {
        openedWebView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectZero configuration:configuration]);
        openedWebView.get().navigationDelegate = navigationDelegate.get();
        openedWebView.get().UIDelegate = uiDelegate.get();
        return openedWebView.get();
    };
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://webkit1.org/main"]]];
    [navigationDelegate waitForDidFinishNavigation];

    [webView evaluateJavaScript:@"window.open('https://webkit1.org/navigatefrom')" completionHandler:nil];
    EXPECT_WK_STREQ([uiDelegate waitForAlert], "loaded");

    __block bool done = false;
    [openedWebView _doAfterNextPresentationUpdate:^{
        done = true;
    }];
    Util::run(&done);
}

TEST(SiteIsolation, UserScript)
{
    HTTPServer server({
        { "/example"_s, { "<iframe src='https://webkit.org/iframe'></iframe>"_s } },
        { "/iframe"_s, { "hi"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server);
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    [navigationDelegate waitForDidFinishNavigation];

    NSString *js = @"if (window.parent != window.self) { alert('script ran in iframe') }";
    RetainPtr script = adoptNS([[WKUserScript alloc] initWithSource:js injectionTime:WKUserScriptInjectionTimeAtDocumentStart forMainFrameOnly:NO]);
    [[webView configuration].userContentController _addUserScriptImmediately:script.get()];
    EXPECT_WK_STREQ([webView _test_waitForAlert], "script ran in iframe");
}

TEST(SiteIsolation, MainFrameOnlyUserStyleSheetNotAppliedToCrossOriginIframe)
{
    HTTPServer server({
        { "/example"_s, { "<iframe src='https://webkit.org/iframe'></iframe>"_s } },
        { "/iframe"_s, { "hi"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server);
    RetainPtr styleSheet = adoptNS([[_WKUserStyleSheet alloc] initWithSource:@"body { background-color: rgb(0, 128, 0) }" forMainFrameOnly:YES]);
    [[webView configuration].userContentController _addUserStyleSheet:styleSheet.get()];
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    [navigationDelegate waitForDidFinishNavigation];

    NSString *backgroundColorScript = @"getComputedStyle(document.body).backgroundColor";
    EXPECT_WK_STREQ([webView stringByEvaluatingJavaScript:backgroundColorScript], "rgb(0, 128, 0)");
    EXPECT_WK_STREQ([webView stringByEvaluatingJavaScript:backgroundColorScript inFrame:[webView firstChildFrame]], "rgba(0, 0, 0, 0)");
}

} // namespace TestWebKitAPI

#if PLATFORM(MAC)
namespace TestWebKitAPI {

TEST(SiteIsolation, StorageAccessUnderOpenerWithRemoteFrameOpener)
{
    // This test verifies that when Site Isolation is enabled and a popup
    // triggers user interaction, a cross-origin iframe (in a different
    // WebProcess) can access its unpartitioned cookies.

    auto iframeHTML = "<script>"
        "window.addEventListener('message', function(e) {"
        "    e.source.postMessage(document.cookie, '*');"
        "});"
        "</script>"_s;

    auto popupHTML = "popup content"_s;

    auto mainHTML = "<iframe src='https://webkit.org/iframe'></iframe>"
        "<script>"
        "window.addEventListener('message', function(e) {"
        "    document.title = e.data;"
        "});"
        "</script>"_s;

    HTTPServer server({
        { "/main"_s, { mainHTML } },
        { "/iframe"_s, { iframeHTML } },
        { "/popup"_s, { { { "Set-Cookie"_s, "auth=loggedin; path=/; SameSite=None; Secure"_s } }, popupHTML } },
    }, HTTPServer::Protocol::HttpsProxy);

    NSURL *dataStoreRoot = [NSURL fileURLWithPath:[NSTemporaryDirectory() stringByAppendingPathComponent:@"StorageAccessUnderOpenerDataStore"] isDirectory:YES];
    NSURL *itpRoot = [NSURL fileURLWithPath:[NSTemporaryDirectory() stringByAppendingPathComponent:@"StorageAccessUnderOpenerITP"] isDirectory:YES];
    auto defaultFileManager = [NSFileManager defaultManager];
    [defaultFileManager removeItemAtPath:dataStoreRoot.path error:nil];
    [defaultFileManager removeItemAtPath:itpRoot.path error:nil];
    [defaultFileManager createDirectoryAtURL:dataStoreRoot withIntermediateDirectories:YES attributes:nil error:nil];
    [defaultFileManager createDirectoryAtURL:itpRoot withIntermediateDirectories:YES attributes:nil error:nil];

    NSURL *itpDatabaseFile = [itpRoot URLByAppendingPathComponent:@"observations.db"];
    NSURL *sourceFile = [NSBundle.test_resourcesBundle URLForResource:@"basicITPDatabase" withExtension:@"db"];
    EXPECT_TRUE([defaultFileManager fileExistsAtPath:sourceFile.path]);
    [defaultFileManager copyItemAtPath:sourceFile.path toPath:itpDatabaseFile.path error:nil];
    EXPECT_TRUE([defaultFileManager fileExistsAtPath:itpDatabaseFile.path]);

    // Mark webkit.org as prevalent so its third-party cookies are blocked by ITP.
    auto database = makeUniqueRef<WebCore::SQLiteDatabase>();
    EXPECT_TRUE(database->open(itpDatabaseFile.path));
    EXPECT_TRUE(database->executeCommand("UPDATE ObservedDomains SET isPrevalent = 1 WHERE registrableDomain = 'webkit.org'"_s));
    database->close();

    RetainPtr dataStoreConfiguration = adoptNS([[_WKWebsiteDataStoreConfiguration alloc] initWithDirectory:dataStoreRoot]);
    dataStoreConfiguration.get()._resourceLoadStatisticsDirectory = itpRoot;
    [dataStoreConfiguration setHTTPSProxy:[NSURL URLWithString:[NSString stringWithFormat:@"https://127.0.0.1:%d/", server.port()]]];

    RetainPtr dataStore = adoptNS([[WKWebsiteDataStore alloc] _initWithConfiguration:dataStoreConfiguration.get()]);
    [dataStore _setResourceLoadStatisticsEnabled:YES];
    [dataStore _setResourceLoadStatisticsDebugMode:YES];

    RetainPtr configuration = adoptNS([WKWebViewConfiguration new]);
    [configuration setWebsiteDataStore:dataStore.get()];
    enableSiteIsolation(configuration.get());

    __block RetainPtr<TestWKWebView> popupWebView;

    RetainPtr openerNavDelegate = adoptNS([TestNavigationDelegate new]);
    [openerNavDelegate allowAnyTLSCertificate];

    RetainPtr popupNavDelegate = adoptNS([TestNavigationDelegate new]);
    [popupNavDelegate allowAnyTLSCertificate];

    RetainPtr uiDelegate = adoptNS([TestUIDelegate new]);
    uiDelegate.get().createWebViewWithConfiguration = ^(WKWebViewConfiguration *config, WKNavigationAction *action, WKWindowFeatures *features) {
        enableSiteIsolation(config);
        popupWebView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 400, 400) configuration:config]);
        popupWebView.get().navigationDelegate = popupNavDelegate.get();
        return popupWebView.get();
    };

    RetainPtr openerWebView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configuration.get()]);
    openerWebView.get().navigationDelegate = openerNavDelegate.get();
    openerWebView.get().UIDelegate = uiDelegate.get();
    openerWebView.get().configuration.preferences.javaScriptCanOpenWindowsAutomatically = YES;

    [openerWebView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/main"]]];
    [openerNavDelegate waitForDidFinishNavigation];

    // Wait for the cross-origin iframe to load in its own process.
    while (![[openerWebView firstChildFrame].securityOrigin.host isEqualToString:@"webkit.org"])
        Util::spinRunLoop();

    // Verify that webkit.org cookies are blocked as third-party under example.com.
    NSString *cookieBefore = [openerWebView stringByEvaluatingJavaScript:@"document.cookie" inFrame:[openerWebView firstChildFrame]];
    EXPECT_WK_STREQ(cookieBefore, "");

    // Open a popup to webkit.org which sets a cookie in first-party context.
    [openerWebView evaluateJavaScript:@"window.open('https://webkit.org/popup')" completionHandler:nil];
    [popupNavDelegate waitForDidFinishNavigation];

    // The popup is in a different process from the opener (Site Isolation).
    // The opener is a RemoteFrame from the popup's perspective.
    EXPECT_NE([openerWebView _webProcessIdentifier], [popupWebView _webProcessIdentifier]);

    NSString *cookieInPopup = [popupWebView stringByEvaluatingJavaScript:@"document.cookie"];
    EXPECT_WK_STREQ(cookieInPopup, "auth=loggedin");

    // Simulate user interaction in the popup.
    [popupWebView sendClicksAtPoint:NSMakePoint(50, 50) numberOfClicks:1];
    [popupWebView waitForPendingMouseEvents];

    // Poll until the iframe can read its unpartitioned cookie.
    NSString *cookieAfter = @"";
    while (true) {
        cookieAfter = [openerWebView stringByEvaluatingJavaScript:@"document.cookie" inFrame:[openerWebView firstChildFrame]];
        if ([cookieAfter length] > 0)
            break;
        Util::runFor(0.1_s);
    }
    EXPECT_WK_STREQ(cookieAfter, "auth=loggedin");
}

} // namespace TestWebKitAPI
#endif

namespace TestWebKitAPI {

TEST(SiteIsolation, WKFrameInfo_isSameFrame)
{
    HTTPServer server({
        { "/example"_s, { "<!DOCTYPE html><iframe src='https://webkit.org/webkit'></iframe><iframe src='https://apple.com/apple'></iframe>"_s } },
        { "/webkit"_s, { "hello"_s } },
        { "/apple"_s, { "world"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewWithSharedProcess(server);
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    [navigationDelegate waitForDidFinishNavigation];

    __block RetainPtr<WKFrameInfo> mainFrameInfo;
    [webView _frames:^(_WKFrameTreeNode *result) {
        mainFrameInfo = result.info;
    }];
    while (!mainFrameInfo)
        Util::spinRunLoop();

    __block RetainPtr<_WKFrameTreeNode> frames;
    [webView _frames:^(_WKFrameTreeNode *result) {
        frames = result;
    }];
    while (!frames)
        Util::spinRunLoop();

    EXPECT_TRUE([mainFrameInfo _isSameFrame:[frames info]]);
    EXPECT_FALSE([mainFrameInfo _isSameFrame:[[[frames childFrames]objectAtIndex:0] info]]);
    EXPECT_FALSE([mainFrameInfo _isSameFrame:[[[frames childFrames]objectAtIndex:1] info]]);
}

TEST(SiteIsolation, AlternateRequest)
{
    auto alertLocation = "<script>alert(window.location)</script>"_s;
    HTTPServer server({
        { "/example1"_s, { "<script>window.location = 'https://example.com/example2'</script>"_s } },
        { "/example2"_s, { alertLocation } },
        { "/example3"_s, { alertLocation } },
        { "/webkit1"_s, { "<script>window.location = 'https://example.com/example4'</script>"_s } },
        { "/webkit2"_s, { alertLocation } },
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server);
    navigationDelegate.get().decidePolicyForNavigationActionWithPreferences = ^(WKNavigationAction *action, WKWebpagePreferences *preferences, void (^completionHandler)(WKNavigationActionPolicy, WKWebpagePreferences *)) {
        NSString *url = action.request.URL.absoluteString;
        if ([url isEqualToString:@"https://example.com/example2"])
            preferences._alternateRequest = [NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example3"]];
        if ([url isEqualToString:@"https://example.com/example3"])
            EXPECT_FALSE(true);
        if ([url isEqualToString:@"https://example.com/example4"])
            preferences._alternateRequest = [NSURLRequest requestWithURL:[NSURL URLWithString:@"https://webkit.org/webkit2"]];
        completionHandler(WKNavigationActionPolicyAllow, preferences);
    };
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example1"]]];
    EXPECT_WK_STREQ([webView _test_waitForAlert], "https://example.com/example3");
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://webkit.org/webkit1"]]];
    EXPECT_WK_STREQ([webView _test_waitForAlert], "https://webkit.org/webkit2");
}

TEST(SiteIsolation, StatusBarVisibility)
{
    HTTPServer server({
        { "/example"_s, { "<script>w = window.open('https://webkit.org/webkit', '_blank', 'popup=no,menubar=no,status=no,toolbar=no,resizable=no,location=no,scrollbars=no,fullscreen=no')</script>"_s } },
        { "/webkit"_s, { "<iframe src='https://apple.com/apple'></iframe>"_s } },
        { "/apple"_s, { "hi"_s } },
    }, HTTPServer::Protocol::HttpsProxy);

    auto [opener, opened] = openerAndOpenedViews(server);
    NSString *statusBarVisible = @"window.statusbar.visible";
    EXPECT_TRUE([[opener.webView objectByEvaluatingJavaScript:statusBarVisible] boolValue]);
    EXPECT_TRUE([[opened.webView objectByEvaluatingJavaScript:statusBarVisible] boolValue]);
    EXPECT_TRUE([[opened.webView objectByEvaluatingJavaScript:statusBarVisible inFrame:[opened.webView firstChildFrame]] boolValue]);
}

TEST(SiteIsolation, LocalIframeOpensBlobURLFromFileMainFrame)
{
    auto iframeHTML = "<script>"
    "const htmlContent = ` <!DOCTYPE html> <html> <h1>Blob URL Loaded</h1> <script>window.webkit.messageHandlers.testHandler.postMessage('blob url loaded');<\\/script> </html> `;"
    "const blob = new Blob([htmlContent], { type: 'text/html' });"
    "const blobUrl = URL.createObjectURL(blob);"
    "const newWindow = window.open(blobUrl, '_blank', 'width=800,height=600,scrollbars=yes,resizable=yes');"
    "window.parent.postMessage('ping', '*');"
    "</script>"
    "<h1>blob-popup-local-iframe</h1>"_s;

    HTTPServer server({
    { "/blob-popup-local-iframe.html"_s, { iframeHTML } },
    }, HTTPServer::Protocol::Http, nullptr, nullptr, 8001);

    auto configuration = server.httpsProxyConfiguration();
    enableSiteIsolation(configuration);

    RetainPtr messageHandler = adoptNS([TestMessageHandler new]);
    [[configuration userContentController] addScriptMessageHandler:messageHandler.get() name:@"testHandler"];

    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configuration]);

    __block RetainPtr<WKWebView> blobWindow;
    __block bool blobWindowOpened = false;
    __block bool blobContentChecked = false;

    RetainPtr uiDelegate = adoptNS([TestUIDelegate new]);
    uiDelegate.get().createWebViewWithConfiguration = ^(WKWebViewConfiguration *configuration, WKNavigationAction *action, WKWindowFeatures *windowFeatures) {
        EXPECT_WK_STREQ([action.request.URL scheme], @"blob");
        blobWindowOpened = true;
        blobWindow = adoptNS([[WKWebView alloc] initWithFrame:CGRectZero configuration:configuration]);
        return blobWindow.get();
    };

    [webView setUIDelegate:uiDelegate.get()];
    webView.get().configuration.preferences.javaScriptCanOpenWindowsAutomatically = YES;

    [messageHandler addMessage:@"blob url loaded" withHandler:^{
        blobContentChecked = true;
    }];

    NSURL *file = [NSBundle.test_resourcesBundle URLForResource:@"blob-popup-file-mainframe" withExtension:@"html"];
    [webView loadFileURL:file allowingReadAccessToURL:file.URLByDeletingLastPathComponent];

    TestWebKitAPI::Util::run(&blobContentChecked);

    EXPECT_TRUE(blobWindowOpened);
    EXPECT_NOT_NULL(blobWindow.get());
}

TEST(SiteIsolation, CrossSiteIframeOpenWindowWithBlobURL)
{
    auto iframeHTML = "<script>"
    "   const blob = new Blob(['<script>function alertOpener() { alert(!!window.opener); }<\\/script>'], { type: 'text/html' });"
    "   const blobURL = URL.createObjectURL(blob);"
    "   window.open(blobURL);"
    "</script>"_s;

    HTTPServer server({
        { "/main"_s, { "<iframe src='https://webkit.org/iframe'></iframe>"_s } },
        { "/iframe"_s, { iframeHTML } },
    }, HTTPServer::Protocol::HttpsProxy);

    auto [opener, opened] = openerAndOpenedViews(server, @"https://example.com/main");
    [opened.webView evaluateJavaScript:@"alertOpener()" completionHandler:nil];
    EXPECT_WK_STREQ([opened.uiDelegate waitForAlert], "false");

    // LocalDOMWindow applies the noopener window feature itself for a blob URL opened from a
    // document cross-origin with its top origin, so this window gets a browsing context group of
    // its own. The iframe is in the group's shared process, which only hosts subframes, so the
    // window loads in a process of its own too.
    pid_t openerMainFramePID = [opener.webView mainFrame].info._processIdentifier;
    pid_t openerIframePID = [opener.webView firstChildFrame]._processIdentifier;
    pid_t openedMainFramePID = [opened.webView mainFrame].info._processIdentifier;
    EXPECT_NE(openerMainFramePID, openerIframePID);
    EXPECT_NE(openerMainFramePID, openedMainFramePID);
    EXPECT_NE(openerIframePID, openedMainFramePID);
}

static IMP originalAddSublayer;

static unsigned redundantAddSublayerCount;

static void addSublayerCountingRedundantInsertions(CALayer *self, SEL selector, CALayer *layer)
{
    if (layer.superlayer == self)
        ++redundantAddSublayerCount;
    reinterpret_cast<void (*)(CALayer *, SEL, CALayer *)>(originalAddSublayer)(self, selector, layer);
}

TEST(SiteIsolation, CommitsFromCrossSiteIframeDoNotReparentItsLayers)
{
    HTTPServer server({
        { "/mainframe"_s, { "<body style='margin: 0'><iframe style='width: 300px; height: 200px; border: none' src='https://domain2.com/subframe'></iframe></body>"_s } },
        { "/subframe"_s, { "<body style='background-color: green'></body>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server, CGRectMake(0, 0, 800, 600));

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://domain1.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];
    [webView waitForNextPresentationUpdate];
    RetainPtr childFrame = [webView firstChildFrame];

    originalAddSublayer = class_getMethodImplementation(CALayer.class, @selector(addSublayer:));
    redundantAddSublayerCount = 0;
    InstanceMethodSwizzler swizzler { CALayer.class, @selector(addSublayer:), reinterpret_cast<IMP>(addSublayerCountingRedundantInsertions) };

    [webView objectByEvaluatingJavaScript:@"window.ticks = 0;"
        "(function tick() {"
        "    document.body.style.backgroundColor = window.ticks % 2 ? 'green' : 'blue';"
        "    if (++window.ticks < 10)"
        "        requestAnimationFrame(tick);"
        "})();" inFrame:childFrame.get()];
    EXPECT_TRUE(Util::waitFor([&] {
        return [[webView objectByEvaluatingJavaScript:@"window.ticks" inFrame:childFrame.get()] intValue] >= 10;
    }));
    [webView waitForNextPresentationUpdate];

    EXPECT_EQ(redundantAddSublayerCount, 0u);
}

} // namespace TestWebKitAPI

#if PLATFORM(MAC)
namespace TestWebKitAPI {

TEST(SiteIsolation, AccessibilityTokenAfterPageNavigation)
{
    HTTPServer server({
        { "/example"_s, { "<script>w = window.open('https://webkit.org/webkit')</script>"_s } },
        { "/webkit"_s, { ""_s } }
    }, HTTPServer::Protocol::HttpsProxy);
    auto [opener, opened] = openerAndOpenedViews(server);
    [opened.webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://apple.com/webkit"]]];
    [opened.navigationDelegate waitForDidFinishNavigation];

    EXPECT_TRUE(TestWebKitAPI::Util::waitFor([&] {
        return [opened.webView hasRemoteAccessibilityChild];
    }));
}

} // namespace TestWebKitAPI
#endif

namespace TestWebKitAPI {

TEST(SiteIsolation, MainPageNavigatesCrossOriginIframeToAboutBlank)
{
    HTTPServer server({
        { "/example"_s, { "<iframe id='iframe1' src='https://webkit.org/webkit'></iframe>"_s } },
        { "/webkit"_s, { "<script>alert('loaded iframe1');</script>"_s } }
    }, HTTPServer::Protocol::HttpsProxy);
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server);
    // Load main page
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];

    // Wait until cross-origin iframe is loaded
    EXPECT_WK_STREQ([webView _test_waitForAlert], "loaded iframe1");

    // Before the main page navigates the iframe, check that
    // the iframe is in a separate process.
    checkFrameTreesInProcesses(webView.get(), {
        { "https://example.com"_s,
            { { RemoteFrame } }
        },
        { RemoteFrame,
            { { "https://webkit.org"_s } }
        },
    });

    // Have the main frame navigate a cross-origin child iframe
    // to about:blank.
    // The about:blank iframe should inherit the origin of it's parent,
    // or it's opener if the parent doesn't exist.
    // https://dev.w3.org/html5/spec-LC/origin-0.html
    // https://dev.w3.org/html5/spec-LC/browsers.html#about-blank-origin
    //
    // iframe goes from "https://example.com/example" -> "about:blank"
    // and inherits the origin of the origin which initiated navigation.
    [webView evaluateJavaScript:
        @"let iframe1 = document.getElementById('iframe1');"
        "iframe1.onload = () => { alert('loaded about:blank'); };"
        "iframe1.src = 'about:blank';"
    completionHandler:nil];
    EXPECT_WK_STREQ([webView _test_waitForAlert], "loaded about:blank");

    auto mainFrame = [webView mainFrame];
    auto childFrame = mainFrame.childFrames.firstObject;
    pid_t mainFramePid = mainFrame.info._processIdentifier;
    pid_t childFramePid = childFrame.info._processIdentifier;
    EXPECT_NE(mainFramePid, 0);
    EXPECT_NE(childFramePid, 0);
    EXPECT_EQ(mainFramePid, childFramePid);
    EXPECT_WK_STREQ(mainFrame.info.securityOrigin.host, "example.com");
    EXPECT_WK_STREQ(childFrame.info.securityOrigin.host, "example.com");

    // After navigation, the cross-origin iframe has now become about:blank
    // and should have the same origin as the main page.
    checkFrameTreesInProcesses(webView.get(), {
        { "https://example.com"_s,
            { { "https://example.com"_s } }
        },
    });
}

TEST(SiteIsolation, ChildIframeNavigatesCrossOriginGrandchildIframeToAboutBlank)
{
    HTTPServer server({
        { "/main"_s, { "<iframe id='child' src='https://example.com/child_iframe'></iframe>"_s } },
        { "/child_iframe"_s, { "<iframe id='grandchild' src='https://webkit.org/grandchild_iframe'></iframe>"_s } },
        { "/grandchild_iframe"_s, { "<script>alert('loaded webkit.org');</script>"_s } },
    }, HTTPServer::Protocol::HttpsProxy);
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server);
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/main"]]];

    // wait for cross-origin grandchild iframe to be loaded
    EXPECT_WK_STREQ([webView _test_waitForAlert], "loaded webkit.org");

    // ensure that the cross-origin grandchild iframe is in a separate process
    checkFrameTreesInProcesses(webView.get(), {
        { "https://example.com"_s,
            { { "https://example.com"_s, { { RemoteFrame } } } }
        },
        { RemoteFrame,
            { { RemoteFrame, { { "https://webkit.org"_s } } } }
        },
    });

    // note that this JavaScript gets executed in the context of the
    // child iframe (which is at example.com).
    //
    // The example.com child iframe navigates the webkit.org grandchild iframe.
    // to about:blank
    [webView evaluateJavaScript:
        @"let grandchild = document.getElementById('grandchild');"
        "grandchild.onload = () => { alert('loaded about:blank'); };"
        "grandchild.src = 'about:blank';"
    inFrame:[webView firstChildFrame]
    completionHandler:nil];

    EXPECT_WK_STREQ([webView _test_waitForAlert], "loaded about:blank");

    auto mainFrame = [webView mainFrame];
    auto childFrame = mainFrame.childFrames.firstObject;
    auto grandChildFrame = childFrame.childFrames.firstObject;
    pid_t childFramePid = childFrame.info._processIdentifier;
    pid_t grandChildFramePid = grandChildFrame.info._processIdentifier;
    EXPECT_NE(childFramePid, 0);
    EXPECT_NE(grandChildFramePid, 0);
    EXPECT_EQ(childFramePid, grandChildFramePid);
    EXPECT_WK_STREQ(childFrame.info.securityOrigin.host, "example.com");
    EXPECT_WK_STREQ(grandChildFrame.info.securityOrigin.host, "example.com");

    // After navigation, the cross-origin iframe has now become about:blank
    // and should have the same origin as the main page.
    checkFrameTreesInProcesses(webView.get(), {
        { "https://example.com"_s,
            { { "https://example.com"_s,  { { "https://example.com"_s } } } }
        },
    });
}

TEST(SiteIsolation, OpenAboutBlankFromAboutBlank)
{
    HTTPServer server({
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server);
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"about:blank"]]];
    [navigationDelegate waitForDidFinishNavigation];
    RetainPtr uiDelegate = adoptNS([TestUIDelegate new]);
    RetainPtr<WKWebView> opened;
    __block bool openedFinishedLoading { false };
    RetainPtr openedNavigationDelegate = adoptNS([TestNavigationDelegate new]);
    openedNavigationDelegate.get().didFinishNavigation = ^(WKWebView *, WKNavigation *navigation) {
        openedFinishedLoading = true;
    };
    uiDelegate.get().createWebViewWithConfiguration = [&](WKWebViewConfiguration *configuration, WKNavigationAction *action, WKWindowFeatures *windowFeatures) {
        opened = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectZero configuration:configuration]);
        opened.get().navigationDelegate = openedNavigationDelegate.get();
        opened.get().UIDelegate = uiDelegate.get();
        return opened.get();
    };
    [webView setUIDelegate:uiDelegate.get()];

    [webView evaluateJavaScript:@"window.open()" completionHandler:nil];
    Util::run(&openedFinishedLoading);
}

TEST(SiteIsolation, OpenNonEmptySiteFromAboutBlank)
{
    HTTPServer server({
        { "/webkit"_s, { "hi"_s } },
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server);
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"about:blank"]]];
    [navigationDelegate waitForDidFinishNavigation];
    RetainPtr uiDelegate = adoptNS([TestUIDelegate new]);
    RetainPtr<WKWebView> opened;
    __block bool openedFinishedLoading { false };
    RetainPtr openedNavigationDelegate = adoptNS([TestNavigationDelegate new]);
    [openedNavigationDelegate allowAnyTLSCertificate];
    openedNavigationDelegate.get().didFinishNavigation = ^(WKWebView *, WKNavigation *navigation) {
        openedFinishedLoading = true;
    };
    uiDelegate.get().createWebViewWithConfiguration = [&](WKWebViewConfiguration *configuration, WKNavigationAction *action, WKWindowFeatures *windowFeatures) {
        opened = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectZero configuration:configuration]);
        opened.get().navigationDelegate = openedNavigationDelegate.get();
        opened.get().UIDelegate = uiDelegate.get();
        return opened.get();
    };
    [webView setUIDelegate:uiDelegate.get()];

    [webView evaluateJavaScript:@"window.open('https://webkit.org/webkit')" completionHandler:nil];
    Util::run(&openedFinishedLoading);
}

TEST(SiteIsolation, ScriptMessageHandlerDocumentIdentifierOnPageHide)
{
    HTTPServer server({
        { "/main"_s, { "<iframe id='child' src='https://webkit.org/iframe'></iframe><iframe id='keeper' src='https://webkit.org/keeper'></iframe>"_s } },
        { "/iframe"_s, { "<input type='text'>"_s } },
        { "/keeper"_s, { "keepalive"_s } },
        { "/next"_s, { "navigated"_s } },
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr handler = adoptNS([TestScriptMessageHandler new]);
    RetainPtr configuration = server.httpsProxyConfiguration();
    [[configuration userContentController] addScriptMessageHandler:handler.get() name:@"testHandler"];
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(configuration);
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/main"]]];
    [navigationDelegate waitForDidFinishNavigation];
    EXPECT_NE([webView mainFrame].info._processIdentifier, [webView firstChildFrame]._processIdentifier);

    [webView evaluateJavaScript:@"window.addEventListener('pagehide', () => { window.webkit.messageHandlers.testHandler.postMessage('pagehide'); })" inFrame:[webView firstChildFrame] completionHandler:nil];
    [webView evaluateJavaScript:@"document.getElementById('child').src = 'https://example.com/next'" completionHandler:nil];
    WKScriptMessage *message = [handler waitForMessage];
    EXPECT_WK_STREQ(@"pagehide", message.body);
    EXPECT_NOT_NULL(message.frameInfo._documentIdentifier);
}

TEST(SiteIsolation, CrossSiteTargetBlankDownloadDoesNotCrashNetworkProcess)
{
    HTTPServer server({
        { "/opener"_s, { "<a id='dl' href='https://s3.amazonaws.com/file.txt' target='_blank' rel='noreferrer' style='display:block;width:100%;height:100%'>Full logs</a>"_s } },
        { "/file.txt"_s, { { { "Content-Type"_s, "text/plain"_s } }, "download content"_s } },
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server, CGRectMake(0, 0, 400, 400));
    RetainPtr navDelegate = navigationDelegate;

    RetainPtr downloadDelegate = adoptNS([TestDownloadDelegate new]);
    __block bool done = false;
    __block bool downloadStarted = false;
    __block bool processCrashed = false;

    downloadDelegate.get().decideDestinationUsingResponse = ^(WKDownload *, NSURLResponse *, NSString *, void (^completionHandler)(NSURL *)) {
        downloadStarted = true;
        done = true;
        completionHandler(nil);
    };
    downloadDelegate.get().didFailWithError = ^(WKDownload *, NSError *, NSData *) {
        // A clean download failure is not a network process crash.
        downloadStarted = true;
        done = true;
    };

    navigationDelegate.get().decidePolicyForNavigationAction = ^(WKNavigationAction *action, void (^completionHandler)(WKNavigationActionPolicy)) {
        if ([action.request.URL.host isEqualToString:@"s3.amazonaws.com"])
            completionHandler(WKNavigationActionPolicyDownload);
        else
            completionHandler(WKNavigationActionPolicyAllow);
    };
    navigationDelegate.get().navigationActionDidBecomeDownload = ^(WKNavigationAction *, WKDownload *download) {
        download.delegate = downloadDelegate.get();
    };
    navigationDelegate.get().webContentProcessDidTerminate = ^(WKWebView *, _WKProcessTerminationReason) {
        processCrashed = true;
        done = true;
    };

    RetainPtr uiDelegate = adoptNS([TestUIDelegate new]);
    __block RetainPtr<TestWKWebView> openedWebView;
    uiDelegate.get().createWebViewWithConfiguration = ^WKWebView *(WKWebViewConfiguration *configuration, WKNavigationAction *, WKWindowFeatures *) {
        openedWebView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectZero configuration:configuration]);
        openedWebView.get().navigationDelegate = navDelegate.get();
        return openedWebView.get();
    };
    webView.get().UIDelegate = uiDelegate.get();

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://ews-build.webkit.org/opener"]]];
    [navigationDelegate waitForDidFinishNavigation];

    [webView clickOnElementID:@"dl"];

    Util::run(&done);
    EXPECT_TRUE(downloadStarted);
    EXPECT_FALSE(processCrashed);
}

// Per-navigation website policies must be applied to a cross-origin subframe's document loader under
// site isolation, matching non-site-isolation (where the subframe's own DocumentLoader receives them
// via the navigation policy decision). Here we use allowsJSHandleCreationInPageWorld: without applying
// it in the subframe's process, window.webkit.createJSHandle (and therefore testRunner.runUIScript from
// a subframe) is unavailable.
TEST(SiteIsolation, WebsitePoliciesAppliedToCrossOriginSubframeDocumentLoader)
{
    HTTPServer server({
        { "/mainframe"_s, { "<iframe src='https://b.com/subframe'></iframe>"_s } },
        { "/subframe"_s, { "<!DOCTYPE html>subframe"_s } }
    }, HTTPServer::Protocol::HttpsProxy);
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server, CGRectMake(0, 0, 800, 600));

    // Enable JSHandle creation in the page world for every navigation, main frame and subframe alike,
    // as WebKitTestRunner does for all navigations.
    navigationDelegate.get().decidePolicyForNavigationActionWithPreferences = ^(WKNavigationAction *, WKWebpagePreferences *preferences, void (^completionHandler)(WKNavigationActionPolicy, WKWebpagePreferences *)) {
        preferences._allowsJSHandleCreationInPageWorld = YES;
        completionHandler(WKNavigationActionPolicyAllow, preferences);
    };

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://a.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];

    NSString *check = @"window.webkit && typeof window.webkit.createJSHandle === 'function' ? 'available' : 'unavailable'";

    // The main frame's process receives the policy via ProvisionalPageProxy.
    EXPECT_WK_STREQ([webView stringByEvaluatingJavaScript:check], "available");

    // Wait for the cross-origin subframe (a separate process under site isolation) to commit.
    while (![[webView firstChildFrame].securityOrigin.host isEqualToString:@"b.com"])
        Util::spinRunLoop();

    // The subframe's process must also have the policy applied to its document loader.
    EXPECT_WK_STREQ([webView stringByEvaluatingJavaScript:check inFrame:[webView firstChildFrame]], "available");
}

static RetainPtr<WKFrameInfo> loadAndWaitForCrossSiteChildFrame(TestWKWebView *webView, TestNavigationDelegate *navigationDelegate, NSString *mainFrameURL, NSString *childFrameHost)
{
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:mainFrameURL]]];
    [navigationDelegate waitForDidFinishNavigation];
    while (![[webView firstChildFrame].securityOrigin.host isEqualToString:childFrameHost])
        Util::spinRunLoop();
    return [webView firstChildFrame];
}

static HTTPServer::ResponseMap mainAndSubframeResponses()
{
    HTTPServer::ResponseMap responses;
    responses.add("/mainframe"_s, HTTPResponse("<!DOCTYPE html><iframe src='https://b.com/subframe'></iframe>"_s));
    responses.add("/subframe"_s, HTTPResponse("<!DOCTYPE html>subframe"_s));
    return responses;
}

} // namespace TestWebKitAPI

#if !PLATFORM(IOS_FAMILY)
namespace TestWebKitAPI {

// The process variant SPI reads process paths and entitlements TestWebKitAPI cannot see on iOS.

TEST(SiteIsolation, LockdownModeInheritedByCrossSiteIframeProcess)
{
    HTTPServer server(mainAndSubframeResponses(), HTTPServer::Protocol::HttpsProxy);
    auto [webView, navigationDelegate] = mainFrameOnlyPolicyViewAndDelegate(server, ^(WKWebpagePreferences *preferences) {
        preferences.lockdownModeEnabled = YES;
    });

    RetainPtr childFrame = loadAndWaitForCrossSiteChildFrame(webView.get(), navigationDelegate.get(), @"https://a.com/mainframe", @"b.com");

    EXPECT_WK_STREQ([webView _webContentProcessVariantForFrame:nil], @"lockdown");
    EXPECT_WK_STREQ([webView _webContentProcessVariantForFrame:childFrame.get()._handle], @"lockdown");
}

TEST(SiteIsolation, EnhancedSecurityInheritedByCrossSiteIframeProcess)
{
    HTTPServer server(mainAndSubframeResponses(), HTTPServer::Protocol::HttpsProxy);
    auto [webView, navigationDelegate] = mainFrameOnlyPolicyViewAndDelegate(server, ^(WKWebpagePreferences *preferences) {
        preferences.securityRestrictionMode = WKSecurityRestrictionModeMaximizeCompatibility;
    });

    RetainPtr childFrame = loadAndWaitForCrossSiteChildFrame(webView.get(), navigationDelegate.get(), @"https://a.com/mainframe", @"b.com");

    EXPECT_WK_STREQ([webView _webContentProcessVariantForFrame:nil], @"security");
    EXPECT_WK_STREQ([webView _webContentProcessVariantForFrame:childFrame.get()._handle], @"security");
}

} // namespace TestWebKitAPI
#endif

namespace TestWebKitAPI {

TEST(SiteIsolation, LockdownModeSettingsInheritedByCrossSiteIframe)
{
    HTTPServer server(mainAndSubframeResponses(), HTTPServer::Protocol::HttpsProxy);
    auto [webView, navigationDelegate] = mainFrameOnlyPolicyViewAndDelegate(server, ^(WKWebpagePreferences *preferences) {
        preferences.lockdownModeEnabled = YES;
    });

    RetainPtr childFrame = loadAndWaitForCrossSiteChildFrame(webView.get(), navigationDelegate.get(), @"https://a.com/mainframe", @"b.com");

    NSString *check = @"(!!window.WebGL2RenderingContext) + ',' + (!!window.Gamepad)";
    EXPECT_WK_STREQ([webView stringByEvaluatingJavaScript:check], "false,false");
    EXPECT_WK_STREQ([webView stringByEvaluatingJavaScript:check inFrame:childFrame.get()], "false,false");
}

TEST(SiteIsolation, GlobalPrivacyControlInheritedByCrossSiteIframe)
{
    constexpr auto mainframeHTML = "<!DOCTYPE html><iframe src='https://b.com/subframe'></iframe><script>fetch('/mainframe-subresource')</script>"_s;
    constexpr auto subframeHTML = "<!DOCTYPE html><script>fetch('/subframe-subresource')</script>"_s;

    bool receivedMainFrameSubresource { false };
    bool receivedSubframeSubresource { false };
    bool mainFrameSubresourceHadGPCHeader { false };
    bool subframeSubresourceHadGPCHeader { false };

    HTTPServer server(HTTPServer::UseCoroutines::Yes, [&](Connection connection) -> ConnectionTask {
        while (1) {
            auto request = co_await connection.awaitableReceiveHTTPRequest();
            auto path = HTTPServer::parsePath(request);
            bool hasGPCHeader = contains(request.span(), "Sec-GPC"_span);
            if (path == "/mainframe"_s) {
                co_await connection.awaitableSend(HTTPResponse(mainframeHTML).serialize());
                continue;
            }
            if (path == "/subframe"_s) {
                co_await connection.awaitableSend(HTTPResponse(subframeHTML).serialize());
                continue;
            }
            if (path == "/mainframe-subresource"_s) {
                mainFrameSubresourceHadGPCHeader = hasGPCHeader;
                receivedMainFrameSubresource = true;
            } else if (path == "/subframe-subresource"_s) {
                subframeSubresourceHadGPCHeader = hasGPCHeader;
                receivedSubframeSubresource = true;
            }
            co_await connection.awaitableSend(HTTPResponse(""_s).serialize());
        }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = mainFrameOnlyPolicyViewAndDelegate(server, ^(WKWebpagePreferences *preferences) {
        preferences.globalPrivacyControlEnabled = YES;
    });

    RetainPtr childFrame = loadAndWaitForCrossSiteChildFrame(webView.get(), navigationDelegate.get(), @"https://a.com/mainframe", @"b.com");

    NSString *check = @"String(navigator.globalPrivacyControl)";
    EXPECT_WK_STREQ([webView stringByEvaluatingJavaScript:check], "true");
    EXPECT_WK_STREQ([webView stringByEvaluatingJavaScript:check inFrame:childFrame.get()], "true");

    Util::run(&receivedMainFrameSubresource);
    Util::run(&receivedSubframeSubresource);
    EXPECT_TRUE(mainFrameSubresourceHadGPCHeader);
    EXPECT_TRUE(subframeSubresourceHadGPCHeader);
}

#if PLATFORM(MAC)

TEST(SiteIsolation, AutoplayQuirksAppliedToCrossSiteIframeNavigatedByAnotherProcess)
{
    constexpr auto mainframeHTML = "<!DOCTYPE html><body><iframe id='frame' src='https://b.com/first'></iframe></body>"_s;
    constexpr auto firstFrameHTML = "<!DOCTYPE html><body>first</body>"_s;
    constexpr auto secondFrameHTML = "<!DOCTYPE html><body onload=\"window.webkit.messageHandlers.testHandler.postMessage('second-loaded')\">"
        "<video id='video'></video>"
        "<script>"
        "function tryToPlay() {"
        "    document.getElementById('video').play().then(() => window.webkit.messageHandlers.testHandler.postMessage('result:played'), error => window.webkit.messageHandlers.testHandler.postMessage('result:' + error.name));"
        "    setTimeout(() => window.webkit.messageHandlers.testHandler.postMessage('result:pending'), 1000);"
        "}"
        "</script>"
        "</body>"_s;

    HTTPServer server({
        { "/mainframe"_s, { mainframeHTML } },
        { "/first"_s, { firstFrameHTML } },
        { "/second"_s, { secondFrameHTML } },
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr configuration = server.httpsProxyConfiguration();
    [configuration setMediaTypesRequiringUserActionForPlayback:WKAudiovisualMediaTypeAll];

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(configuration, CGRectMake(0, 0, 800, 600), true);
    navigationDelegate.get().decidePolicyForNavigationActionWithPreferences = ^(WKNavigationAction *, WKWebpagePreferences *preferences, void (^completionHandler)(WKNavigationActionPolicy, WKWebpagePreferences *)) {
        [preferences _setAllowedAutoplayQuirks:_WKWebsiteAutoplayQuirkInheritedUserGestures];
        completionHandler(WKNavigationActionPolicyAllow, preferences);
    };

    loadAndWaitForCrossSiteChildFrame(webView.get(), navigationDelegate.get(), @"https://a.com/mainframe", @"b.com");

    const NSPoint clickPoint = NSMakePoint(700, 100);
    [webView mouseDownAtPoint:clickPoint simulatePressure:NO];
    [webView mouseUpAtPoint:clickPoint];

    __block bool secondFrameLoaded { false };
    [webView performAfterReceivingMessage:@"second-loaded" action:^{
        secondFrameLoaded = true;
    }];
    [webView objectByEvaluatingJavaScript:@"document.getElementById('frame').src = 'https://b.com/second'; true"];
    Util::run(&secondFrameLoaded);

    RetainPtr childFrame = [webView firstChildFrame];

    __block RetainPtr<NSString> result;
    __block bool receivedResult { false };
    [webView performAfterReceivingAnyMessage:^(NSString *message) {
        if ([message hasPrefix:@"result:"] && !receivedResult) {
            result = message;
            receivedResult = true;
        }
    }];
    [webView objectByEvaluatingJavaScript:@"tryToPlay()" inFrame:childFrame.get()];
    Util::run(&receivedResult);

    EXPECT_WK_STREQ(result, "result:pending");
}

#endif // PLATFORM(MAC)

// With noise injection active, two identical OfflineAudioContext renders produce different results.
TEST(SiteIsolation, AdvancedPrivacyProtectionsInheritedByCrossSiteIframeDocument)
{
    constexpr auto renderScript =
        "<script>"
        "async function renderOscillatorThroughCompressor() {"
        "    const context = new OfflineAudioContext(1, 5000, 44100);"
        "    const oscillator = context.createOscillator();"
        "    oscillator.type = 'triangle';"
        "    oscillator.frequency.value = 1000;"
        "    const compressor = context.createDynamicsCompressor();"
        "    compressor.threshold.value = -50;"
        "    compressor.knee.value = 40;"
        "    compressor.ratio.value = 12;"
        "    compressor.attack.value = 0;"
        "    compressor.release.value = 0.2;"
        "    oscillator.connect(compressor);"
        "    compressor.connect(context.destination);"
        "    oscillator.start();"
        "    const rendered = await context.startRendering();"
        "    let sum = 0;"
        "    for (const value of rendered.getChannelData(0)) {"
        "        if (isFinite(value))"
        "            sum += value;"
        "    }"
        "    return sum;"
        "}"
        "</script>"_s;

    HTTPServer::ResponseMap responses;
    responses.add("/mainframe"_s, HTTPResponse(makeString("<!DOCTYPE html>"_s, renderScript, "<iframe src='https://b.com/subframe'></iframe>"_s)));
    responses.add("/subframe"_s, HTTPResponse(makeString("<!DOCTYPE html>"_s, renderScript)));
    HTTPServer server(WTF::move(responses), HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = mainFrameOnlyPolicyViewAndDelegate(server, ^(WKWebpagePreferences *preferences) {
        preferences._networkConnectionIntegrityPolicy = _WKWebsiteNetworkConnectionIntegrityPolicyEnabled | _WKWebsiteNetworkConnectionIntegrityPolicyEnhancedTelemetry;
    });

    RetainPtr childFrame = loadAndWaitForCrossSiteChildFrame(webView.get(), navigationDelegate.get(), @"https://a.com/mainframe", @"b.com");

    auto renderedSum = [&](WKFrameInfo *frame) {
        return [[webView objectByCallingAsyncFunction:@"return await renderOscillatorThroughCompressor()" withArguments:@{ } inFrame:frame inContentWorld:WKContentWorld.pageWorld] doubleValue];
    };

    EXPECT_NE(renderedSum(nil), renderedSum(nil));
    EXPECT_NE(renderedSum(childFrame.get()), renderedSum(childFrame.get()));
}

TEST(SiteIsolation, PushAndNotificationAPIPolicyInheritedByCrossSiteIframe)
{
    HTTPServer server(mainAndSubframeResponses(), HTTPServer::Protocol::HttpsProxy);
    RetainPtr configuration = server.httpsProxyConfiguration();
    [[configuration preferences] _setPushAPIEnabled:YES];
    [[configuration preferences] _setNotificationsEnabled:YES];

    auto [webView, navigationDelegate] = mainFrameOnlyPolicyViewAndDelegate(server, ^(WKWebpagePreferences *preferences) {
        preferences._pushAndNotificationAPIEnabled = NO;
    }, configuration.get());

    RetainPtr childFrame = loadAndWaitForCrossSiteChildFrame(webView.get(), navigationDelegate.get(), @"https://a.com/mainframe", @"b.com");

    NSString *check = @"String('PushManager' in window || 'Notification' in window)";
    EXPECT_WK_STREQ([webView stringByEvaluatingJavaScript:check], "false");
    EXPECT_WK_STREQ([webView stringByEvaluatingJavaScript:check inFrame:childFrame.get()], "false");
}

TEST(SiteIsolation, NotificationFromCrossSiteIframeIsShown)
{
    HTTPServer server(mainAndSubframeResponses(), HTTPServer::Protocol::HttpsProxy);

    // Notification permission is never granted in an ephemeral session, so this needs a persistent data store.
    RetainPtr storeConfiguration = adoptNS([_WKWebsiteDataStoreConfiguration new]);
    [storeConfiguration setHTTPSProxy:[NSURL URLWithString:[NSString stringWithFormat:@"https://127.0.0.1:%d/", server.port()]]];
    RetainPtr configuration = adoptNS([WKWebViewConfiguration new]);
    [configuration setWebsiteDataStore:adoptNS([[WKWebsiteDataStore alloc] _initWithConfiguration:storeConfiguration.get()]).get()];
    [[configuration preferences] _setNotificationsEnabled:YES];
    setFeatureEnabled(configuration.get(), @"BuiltInNotificationsEnabled", false);

    TestNotificationProvider provider({ [[configuration processPool] _notificationManagerForTesting] });
    provider.setPermission("https://b.com"_s, true);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(configuration);
    RetainPtr childFrame = loadAndWaitForCrossSiteChildFrame(webView.get(), navigationDelegate.get(), @"https://a.com/mainframe", @"b.com");
    EXPECT_NE([webView mainFrame].info._processIdentifier, [childFrame _processIdentifier]);
    EXPECT_WK_STREQ([webView stringByEvaluatingJavaScript:@"Notification.permission" inFrame:childFrame.get()], "granted");
    EXPECT_FALSE(provider.hasReceivedShowNotification());

    [webView objectByEvaluatingJavaScript:@"window.notificationEvent = 'none';"
        "window.notification = new Notification('From iframe');"
        "notification.onshow = () => { notificationEvent = 'show' };"
        "notification.onerror = () => { notificationEvent = 'error' };"
        "true" inFrame:childFrame.get()];

    EXPECT_TRUE(Util::waitFor([&] {
        return provider.hasReceivedShowNotification();
    }));
    EXPECT_WK_STREQ("https://b.com", provider.lastNotificationOrigin());
    EXPECT_TRUE(Util::waitFor([&] {
        return [[webView stringByEvaluatingJavaScript:@"notificationEvent" inFrame:childFrame.get()] isEqualToString:@"show"];
    }));

    EXPECT_FALSE(provider.hasReceivedCloseNotification());
    [webView objectByEvaluatingJavaScript:@"notification.close(); true" inFrame:childFrame.get()];
    EXPECT_TRUE(Util::waitFor([&] {
        return provider.hasReceivedCloseNotification();
    }));
}

TEST(SiteIsolation, ColorSchemePreferenceInheritedByCrossSiteIframe)
{
    HTTPServer server(mainAndSubframeResponses(), HTTPServer::Protocol::HttpsProxy);
    auto [webView, navigationDelegate] = mainFrameOnlyPolicyViewAndDelegate(server, ^(WKWebpagePreferences *preferences) {
        preferences._colorSchemePreference = _WKWebsiteColorSchemePreferenceDark;
    });
    // Without this the subframe falls back to the system appearance, which reports dark for the
    // wrong reason on a machine running in Dark Mode.
    [webView forceLightMode];

    RetainPtr childFrame = loadAndWaitForCrossSiteChildFrame(webView.get(), navigationDelegate.get(), @"https://a.com/mainframe", @"b.com");

    NSString *check = @"String(matchMedia('(prefers-color-scheme: dark)').matches)";
    EXPECT_WK_STREQ([webView stringByEvaluatingJavaScript:check], "true");
    EXPECT_WK_STREQ([webView stringByEvaluatingJavaScript:check inFrame:childFrame.get()], "true");
}

static String pageshowAndLoadScriptMarkup()
{
    return makeString("<script>"
        "window.pageshowCount = 0;"
        "window.pageshowPersisted = null;"
        "window.pageshowScriptPath = null;"
        "window.pageshowScriptResult = null;"
        "window.addEventListener('pageshow', event => {"
        "    window.pageshowCount++;"
        "    window.pageshowPersisted = event.persisted;"
        "    if (event.persisted && window.pageshowScriptPath) {"
        "        window.pageshowScriptResult = null;"
        "        loadScript(window.pageshowScriptPath).then(result => {"
        "            window.pageshowScriptResult = result;"
        "        });"
        "    }"
        "});"_s, loadScriptFunction, "</script>"_s);
}

static HTTPServer::ResponseMap nestedCrossSiteIframeResponses()
{
    auto pageScript = pageshowAndLoadScriptMarkup();
    auto mainframeHTML = makeString("<!DOCTYPE html>"_s, pageScript, "<iframe src='https://b.com/subframe'></iframe>"_s);
    HTTPServer::ResponseMap responses;
    responses.add("/mainframe"_s, HTTPResponse(mainframeHTML));
    responses.add("/other-mainframe"_s, HTTPResponse(mainframeHTML));
    responses.add("/redirect-to-mainframe"_s, HTTPResponse(302, { { "Location"_s, "https://a.com/mainframe"_s } }, "redirecting..."_s));
    responses.add("/subframe"_s, HTTPResponse(makeString("<!DOCTYPE html>"_s, pageScript, "<iframe src='https://c.com/nested'></iframe>"_s)));
    responses.add("/nested"_s, HTTPResponse(makeString("<!DOCTYPE html>"_s, pageScript)));
    responses.add("/excepted-target.js"_s, HTTPResponse({ { "Content-Type"_s, "text/javascript"_s } }, ";"_s));
    responses.add("/enforced-target.js"_s, HTTPResponse({ { "Content-Type"_s, "text/javascript"_s } }, ";"_s));
    return responses;
}

struct NestedCrossSiteFrames {
    RetainPtr<WKFrameInfo> childFrame;
    RetainPtr<WKFrameInfo> grandchildFrame;
};

static NestedCrossSiteFrames waitForNestedCrossSiteFrames(TestWKWebView *webView)
{
    NestedCrossSiteFrames frames;
    EXPECT_TRUE(Util::waitFor([&] {
        _WKFrameTreeNode *childFrame = [webView mainFrame].childFrames.firstObject;
        _WKFrameTreeNode *grandchildFrame = childFrame.childFrames.firstObject;
        if (![childFrame.info.securityOrigin.host isEqualToString:@"b.com"] || ![grandchildFrame.info.securityOrigin.host isEqualToString:@"c.com"])
            return false;
        frames = { childFrame.info, grandchildFrame.info };
        return true;
    }));
    return frames;
}

static NSString *loadScriptInFrame(TestWKWebView *webView, WKFrameInfo *frame, NSString *path)
{
    return [webView objectByCallingAsyncFunction:@"return await loadScript(path)" withArguments:@{ @"path" : path } inFrame:frame inContentWorld:WKContentWorld.pageWorld];
}

static void expectScriptLoadResultInNestedCrossSiteFrames(TestWKWebView *webView, NSString *path, const char* expectedResult)
{
    auto frames = waitForNestedCrossSiteFrames(webView);
    EXPECT_WK_STREQ(loadScriptInFrame(webView, nil, path), expectedResult);
    EXPECT_WK_STREQ(loadScriptInFrame(webView, frames.childFrame.get(), path), expectedResult);
    EXPECT_WK_STREQ(loadScriptInFrame(webView, frames.grandchildFrame.get(), path), expectedResult);
}

static void markNestedCrossSiteFramesForBackForwardCache(TestWKWebView *webView, NSString *pageshowScriptPath = nil)
{
    auto frames = waitForNestedCrossSiteFrames(webView);
    auto markFrame = [&](WKFrameInfo *frame) {
        EXPECT_TRUE([[webView objectByEvaluatingJavaScript:@"window.bfcacheMarker = true; window.pageshowCount === 1" inFrame:frame] boolValue]);
        if (pageshowScriptPath)
            [webView objectByCallingAsyncFunction:@"window.pageshowScriptPath = path;" withArguments:@{ @"path" : pageshowScriptPath } inFrame:frame inContentWorld:WKContentWorld.pageWorld];
    };
    markFrame(nil);
    markFrame(frames.childFrame.get());
    markFrame(frames.grandchildFrame.get());
}

static void expectNestedCrossSiteFramesRestoredFromBackForwardCache(TestWKWebView *webView, const char* expectedPageshowScriptResult = nullptr)
{
    auto frames = waitForNestedCrossSiteFrames(webView);
    auto expectRestored = [&](WKFrameInfo *frame) {
        EXPECT_TRUE([[webView objectByEvaluatingJavaScript:@"window.bfcacheMarker === true" inFrame:frame] boolValue]);
        EXPECT_TRUE(Util::waitFor([&] {
            return [[webView objectByEvaluatingJavaScript:@"window.pageshowCount" inFrame:frame] intValue] == 2;
        }));
        EXPECT_TRUE([[webView objectByEvaluatingJavaScript:@"window.pageshowPersisted === true" inFrame:frame] boolValue]);
        if (expectedPageshowScriptResult) {
            RetainPtr<NSString> result;
            EXPECT_TRUE(Util::waitFor([&] {
                id value = [webView objectByEvaluatingJavaScript:@"window.pageshowScriptResult" inFrame:frame];
                if (![value isKindOfClass:NSString.class])
                    return false;
                result = value;
                return true;
            }));
            EXPECT_WK_STREQ(result.get(), expectedPageshowScriptResult);
        }
    };
    expectRestored(nil);
    expectRestored(frames.childFrame.get());
    expectRestored(frames.grandchildFrame.get());
}

static RetainPtr<WKFrameInfo> appendLoadedCrossSiteChildFrame(TestWKWebView *webView, NSString *urlString, NSString *expectedHost, NSUInteger expectedIndex)
{
    EXPECT_TRUE([[webView objectByCallingAsyncFunction:
        @"return await new Promise(resolve => {"
        "    const frame = document.createElement('iframe');"
        "    frame.onload = () => resolve(true);"
        "    frame.src = url;"
        "    document.body.appendChild(frame);"
        "});"
        withArguments:@{ @"url" : urlString } inFrame:nil inContentWorld:WKContentWorld.pageWorld] boolValue]);

    RetainPtr<WKFrameInfo> appendedFrame;
    EXPECT_TRUE(Util::waitFor([&] {
        NSArray<_WKFrameTreeNode *> *childFrames = [webView mainFrame].childFrames;
        if (childFrames.count <= expectedIndex || ![childFrames[expectedIndex].info.securityOrigin.host isEqualToString:expectedHost])
            return false;
        appendedFrame = childFrames[expectedIndex].info;
        return true;
    }));
    return appendedFrame;
}

TEST(SiteIsolation, ContentRuleListExceptionsInheritedByNestedCrossSiteIframe)
{
    HTTPServer server(nestedCrossSiteIframeResponses(), HTTPServer::Protocol::HttpsProxy);
    RetainPtr exceptedRuleList = compileBlockingContentRuleList(@"ExceptedRuleList", @"excepted-target");
    RetainPtr enforcedRuleList = compileBlockingContentRuleList(@"EnforcedRuleList", @"enforced-target");

    for (bool sharedProcessEnabled : { true, false }) {
        RetainPtr configuration = server.httpsProxyConfiguration();
        if (!sharedProcessEnabled)
            disableSharedProcess(configuration.get());
        [[configuration userContentController] addContentRuleList:exceptedRuleList.get()];
        [[configuration userContentController] addContentRuleList:enforcedRuleList.get()];
        auto [webView, navigationDelegate] = mainFrameOnlyPolicyViewAndDelegate(server, ^(WKWebpagePreferences *preferences) {
            [preferences _setContentRuleListsEnabled:YES exceptions:[NSSet setWithObject:@"ExceptedRuleList"]];
        }, configuration.get());

        [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://a.com/mainframe"]]];
        [navigationDelegate waitForDidFinishNavigation];

        expectScriptLoadResultInNestedCrossSiteFrames(webView.get(), @"/excepted-target.js", "loaded");
        expectScriptLoadResultInNestedCrossSiteFrames(webView.get(), @"/enforced-target.js", "blocked");
    }
}

TEST(SiteIsolation, ContentRuleListDisabledExceptionsInheritedByNestedCrossSiteIframe)
{
    HTTPServer server(nestedCrossSiteIframeResponses(), HTTPServer::Protocol::HttpsProxy);
    RetainPtr exceptedRuleList = compileBlockingContentRuleList(@"ExceptedRuleList", @"excepted-target");
    RetainPtr enforcedRuleList = compileBlockingContentRuleList(@"EnforcedRuleList", @"enforced-target");

    for (bool sharedProcessEnabled : { true, false }) {
        RetainPtr configuration = server.httpsProxyConfiguration();
        if (!sharedProcessEnabled)
            disableSharedProcess(configuration.get());
        [[configuration userContentController] addContentRuleList:exceptedRuleList.get()];
        [[configuration userContentController] addContentRuleList:enforcedRuleList.get()];
        __block NSString *exceptionIdentifier = @"EnforcedRuleList";
        auto [webView, navigationDelegate] = mainFrameOnlyPolicyViewAndDelegate(server, ^(WKWebpagePreferences *preferences) {
            [preferences _setContentRuleListsEnabled:NO exceptions:[NSSet setWithObject:exceptionIdentifier]];
        }, configuration.get());

        [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://a.com/mainframe"]]];
        [navigationDelegate waitForDidFinishNavigation];
        expectScriptLoadResultInNestedCrossSiteFrames(webView.get(), @"/excepted-target.js", "loaded");
        expectScriptLoadResultInNestedCrossSiteFrames(webView.get(), @"/enforced-target.js", "blocked");

        exceptionIdentifier = @"ExceptedRuleList";
        [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://a.com/other-mainframe"]]];
        [navigationDelegate waitForDidFinishNavigation];
        expectScriptLoadResultInNestedCrossSiteFrames(webView.get(), @"/excepted-target.js", "blocked");
        expectScriptLoadResultInNestedCrossSiteFrames(webView.get(), @"/enforced-target.js", "loaded");
    }
}

TEST(SiteIsolation, ReloadWithoutContentBlockersAppliesToNestedCrossSiteIframe)
{
    HTTPServer server(nestedCrossSiteIframeResponses(), HTTPServer::Protocol::HttpsProxy);
    RetainPtr ruleList = compileBlockingContentRuleList(@"EnforcedRuleList", @"enforced-target");
    RetainPtr configuration = server.httpsProxyConfiguration();
    disableSharedProcess(configuration.get());
    [[configuration userContentController] addContentRuleList:ruleList.get()];
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(configuration, CGRectMake(0, 0, 800, 600));

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://a.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];
    expectScriptLoadResultInNestedCrossSiteFrames(webView.get(), @"/enforced-target.js", "blocked");

    [webView _reloadWithoutContentBlockers];
    [navigationDelegate waitForDidFinishNavigation];
    expectScriptLoadResultInNestedCrossSiteFrames(webView.get(), @"/enforced-target.js", "loaded");

    RetainPtr preferences = adoptNS([WKWebpagePreferences new]);
    [preferences _setContentBlockersEnabled:YES];
    [webView _updateWebpagePreferences:preferences.get()];
    expectScriptLoadResultInNestedCrossSiteFrames(webView.get(), @"/enforced-target.js", "loaded");

    RetainPtr newFrame = appendLoadedCrossSiteChildFrame(webView.get(), @"https://d.com/nested", @"d.com", 1);
    EXPECT_WK_STREQ(loadScriptInFrame(webView.get(), newFrame.get(), @"/enforced-target.js"), "loaded");

    [webView reload];
    [navigationDelegate waitForDidFinishNavigation];
    expectScriptLoadResultInNestedCrossSiteFrames(webView.get(), @"/enforced-target.js", "blocked");
}

TEST(SiteIsolation, ContentBlockersEnablementUpdatedInReusedCrossSiteIframeProcess)
{
    HTTPServer server(nestedCrossSiteIframeResponses(), HTTPServer::Protocol::HttpsProxy);
    RetainPtr ruleList = compileBlockingContentRuleList(@"EnforcedRuleList", @"enforced-target");
    RetainPtr configuration = server.httpsProxyConfiguration();
    disableSharedProcess(configuration.get());
    setFeatureEnabled(configuration.get(), @"MultiProcessBackForwardCacheEnabled", true);
    [[configuration userContentController] addContentRuleList:ruleList.get()];
    __block bool contentBlockersEnabled = true;
    auto [webView, navigationDelegate] = mainFrameOnlyPolicyViewAndDelegate(server, ^(WKWebpagePreferences *preferences) {
        [preferences _setContentBlockersEnabled:contentBlockersEnabled];
    }, configuration.get());

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://a.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];
    pid_t grandchildFrameProcessIdentifier = [waitForNestedCrossSiteFrames(webView.get()).grandchildFrame.get() _processIdentifier];
    markNestedCrossSiteFramesForBackForwardCache(webView.get());
    expectScriptLoadResultInNestedCrossSiteFrames(webView.get(), @"/enforced-target.js", "blocked");

    contentBlockersEnabled = false;
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://a.com/other-mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];
    EXPECT_EQ([waitForNestedCrossSiteFrames(webView.get()).grandchildFrame.get() _processIdentifier], grandchildFrameProcessIdentifier);
    expectScriptLoadResultInNestedCrossSiteFrames(webView.get(), @"/enforced-target.js", "loaded");

    contentBlockersEnabled = true;
    [webView goBack];
    [navigationDelegate waitForDidFinishNavigation];
    EXPECT_WK_STREQ(@"https://a.com/mainframe", [webView URL].absoluteString);
    expectNestedCrossSiteFramesRestoredFromBackForwardCache(webView.get());
    expectScriptLoadResultInNestedCrossSiteFrames(webView.get(), @"/enforced-target.js", "blocked");
}

TEST(SiteIsolation, ContentBlockersEnablementSyncedOnBackForwardCacheRestore)
{
    HTTPServer server(nestedCrossSiteIframeResponses(), HTTPServer::Protocol::HttpsProxy);
    RetainPtr ruleList = compileBlockingContentRuleList(@"EnforcedRuleList", @"enforced-target");

    {
        RetainPtr configuration = server.httpsProxyConfiguration();
        setFeatureEnabled(configuration.get(), @"MultiProcessBackForwardCacheEnabled", true);
        [[configuration userContentController] addContentRuleList:ruleList.get()];
        __block bool contentBlockersEnabled = false;
        auto [webView, navigationDelegate] = mainFrameOnlyPolicyViewAndDelegate(server, ^(WKWebpagePreferences *preferences) {
            [preferences _setContentBlockersEnabled:contentBlockersEnabled];
        }, configuration.get());

        [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://a.com/mainframe"]]];
        [navigationDelegate waitForDidFinishNavigation];
        markNestedCrossSiteFramesForBackForwardCache(webView.get(), @"/enforced-target.js");
        expectScriptLoadResultInNestedCrossSiteFrames(webView.get(), @"/enforced-target.js", "loaded");

        contentBlockersEnabled = true;
        [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://a.com/other-mainframe"]]];
        [navigationDelegate waitForDidFinishNavigation];
        expectScriptLoadResultInNestedCrossSiteFrames(webView.get(), @"/enforced-target.js", "blocked");

        [webView goBack];
        [navigationDelegate waitForDidFinishNavigation];
        EXPECT_WK_STREQ(@"https://a.com/mainframe", [webView URL].absoluteString);
        expectNestedCrossSiteFramesRestoredFromBackForwardCache(webView.get(), "blocked");
        expectScriptLoadResultInNestedCrossSiteFrames(webView.get(), @"/enforced-target.js", "blocked");

        [webView _reloadWithoutContentBlockers];
        [navigationDelegate waitForDidFinishNavigation];
        markNestedCrossSiteFramesForBackForwardCache(webView.get(), @"/enforced-target.js");
        expectScriptLoadResultInNestedCrossSiteFrames(webView.get(), @"/enforced-target.js", "loaded");

        [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://a.com/other-mainframe"]]];
        [navigationDelegate waitForDidFinishNavigation];
        expectScriptLoadResultInNestedCrossSiteFrames(webView.get(), @"/enforced-target.js", "blocked");

        [webView goBack];
        [navigationDelegate waitForDidFinishNavigation];
        EXPECT_WK_STREQ(@"https://a.com/mainframe", [webView URL].absoluteString);
        expectNestedCrossSiteFramesRestoredFromBackForwardCache(webView.get(), "loaded");
        expectScriptLoadResultInNestedCrossSiteFrames(webView.get(), @"/enforced-target.js", "loaded");
    }

    {
        RetainPtr configuration = server.httpsProxyConfiguration();
        disableSharedProcess(configuration.get());
        setFeatureEnabled(configuration.get(), @"MultiProcessBackForwardCacheEnabled", true);
        [[configuration userContentController] addContentRuleList:ruleList.get()];
        __block bool contentBlockersEnabled = false;
        auto [webView, navigationDelegate] = mainFrameOnlyPolicyViewAndDelegate(server, ^(WKWebpagePreferences *preferences) {
            [preferences _setContentBlockersEnabled:contentBlockersEnabled];
        }, configuration.get());

        [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://a.com/mainframe"]]];
        [navigationDelegate waitForDidFinishNavigation];
        markNestedCrossSiteFramesForBackForwardCache(webView.get(), @"/enforced-target.js");
        expectScriptLoadResultInNestedCrossSiteFrames(webView.get(), @"/enforced-target.js", "loaded");

        contentBlockersEnabled = true;
        [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://d.com/other-mainframe"]]];
        [navigationDelegate waitForDidFinishNavigation];
        expectScriptLoadResultInNestedCrossSiteFrames(webView.get(), @"/enforced-target.js", "blocked");

        [webView goBack];
        [navigationDelegate waitForDidFinishNavigation];
        EXPECT_WK_STREQ(@"https://a.com/mainframe", [webView URL].absoluteString);
        expectNestedCrossSiteFramesRestoredFromBackForwardCache(webView.get(), "blocked");
        expectScriptLoadResultInNestedCrossSiteFrames(webView.get(), @"/enforced-target.js", "blocked");

        RetainPtr enabledNewFrame = appendLoadedCrossSiteChildFrame(webView.get(), @"https://e.com/nested", @"e.com", 1);
        EXPECT_WK_STREQ(loadScriptInFrame(webView.get(), enabledNewFrame.get(), @"/enforced-target.js"), "blocked");

        [webView _reloadWithoutContentBlockers];
        [navigationDelegate waitForDidFinishNavigation];
        markNestedCrossSiteFramesForBackForwardCache(webView.get(), @"/enforced-target.js");
        expectScriptLoadResultInNestedCrossSiteFrames(webView.get(), @"/enforced-target.js", "loaded");

        [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://d.com/other-mainframe"]]];
        [navigationDelegate waitForDidFinishNavigation];
        expectScriptLoadResultInNestedCrossSiteFrames(webView.get(), @"/enforced-target.js", "blocked");

        [webView goBack];
        [navigationDelegate waitForDidFinishNavigation];
        EXPECT_WK_STREQ(@"https://a.com/mainframe", [webView URL].absoluteString);
        expectNestedCrossSiteFramesRestoredFromBackForwardCache(webView.get(), "loaded");
        expectScriptLoadResultInNestedCrossSiteFrames(webView.get(), @"/enforced-target.js", "loaded");

        RetainPtr disabledNewFrame = appendLoadedCrossSiteChildFrame(webView.get(), @"https://f.com/nested", @"f.com", 1);
        EXPECT_WK_STREQ(loadScriptInFrame(webView.get(), disabledNewFrame.get(), @"/enforced-target.js"), "loaded");
    }
}

TEST(SiteIsolation, ContentBlockersEnablementUpdatedAfterSameProcessRedirect)
{
    HTTPServer server(nestedCrossSiteIframeResponses(), HTTPServer::Protocol::HttpsProxy);
    RetainPtr ruleList = compileBlockingContentRuleList(@"EnforcedRuleList", @"enforced-target");
    RetainPtr configuration = server.httpsProxyConfiguration();
    [[configuration userContentController] addContentRuleList:ruleList.get()];
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(configuration, CGRectMake(0, 0, 800, 600));
    navigationDelegate.get().decidePolicyForNavigationActionWithPreferences = ^(WKNavigationAction *action, WKWebpagePreferences *preferences, void (^completionHandler)(WKNavigationActionPolicy, WKWebpagePreferences *)) {
        if (action.targetFrame.mainFrame) {
            if ([action.request.URL.path isEqualToString:@"/redirect-to-mainframe"])
                [preferences _setContentBlockersEnabled:NO];
            else
                [preferences _setContentRuleListsEnabled:NO exceptions:[NSSet setWithObject:@"EnforcedRuleList"]];
        }
        completionHandler(WKNavigationActionPolicyAllow, preferences);
    };

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://a.com/redirect-to-mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];
    EXPECT_WK_STREQ(@"https://a.com/mainframe", [webView URL].absoluteString);
    expectScriptLoadResultInNestedCrossSiteFrames(webView.get(), @"/enforced-target.js", "blocked");
}

TEST(SiteIsolation, LoadAlternateHTMLContentBlockersEnablementInheritedByCrossSiteIframe)
{
    HTTPServer server(nestedCrossSiteIframeResponses(), HTTPServer::Protocol::HttpsProxy);
    RetainPtr ruleList = compileBlockingContentRuleList(@"EnforcedRuleList", @"enforced-target");
    RetainPtr configuration = server.httpsProxyConfiguration();
    [[configuration userContentController] addContentRuleList:ruleList.get()];
    struct NavigationState {
        bool sawDidStart { false };
        bool sawDidCommit { false };
        bool finished { false };
    };
    NavigationState state;
    auto* statePtr = &state;
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(configuration, CGRectMake(0, 0, 800, 600));

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://a.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];
    expectScriptLoadResultInNestedCrossSiteFrames(webView.get(), @"/enforced-target.js", "blocked");

    navigationDelegate.get().didStartProvisionalNavigation = ^(WKWebView *, WKNavigation *navigation) {
        EXPECT_NULL(navigation);
        statePtr->sawDidStart = true;
    };
    navigationDelegate.get().didCommitNavigation = ^(WKWebView *, WKNavigation *navigation) {
        EXPECT_NULL(navigation);
        statePtr->sawDidCommit = true;
    };
    navigationDelegate.get().didFinishNavigation = ^(WKWebView *, WKNavigation *navigation) {
        EXPECT_NULL(navigation);
        statePtr->finished = true;
    };
    navigationDelegate.get().didFailProvisionalNavigation = ^(WKWebView *, WKNavigation *navigation, NSError *) {
        EXPECT_NULL(navigation);
    };
    navigationDelegate.get().didFailNavigation = ^(WKWebView *, WKNavigation *navigation, NSError *) {
        EXPECT_NULL(navigation);
    };
    auto makeAlternateHTML = [](ASCIILiteral tag) {
        return makeString("<!DOCTYPE html><html data-load='"_s, tag, "'>"_s, pageshowAndLoadScriptMarkup(), "<iframe src='https://b.com/subframe'></iframe></html>"_s).createNSString();
    };
    auto waitForAlternateHTMLNavigation = [&](NSString *expectedTag) {
        EXPECT_TRUE(Util::waitFor([&] {
            if (!state.finished)
                return false;
            state.finished = false;
            id loadTag = [webView objectByEvaluatingJavaScript:@"document.readyState === 'complete' ? (document.documentElement.dataset.load || '') : ''"];
            return [loadTag isKindOfClass:NSString.class] && [loadTag isEqualToString:expectedTag];
        }));
        EXPECT_TRUE(state.sawDidStart);
        EXPECT_TRUE(state.sawDidCommit);
    };

    RetainPtr preferences = adoptNS([WKWebpagePreferences new]);
    [preferences _setContentBlockersEnabled:NO];
    NSURL *sameSiteBaseURL = [NSURL URLWithString:@"https://a.com/mainframe"];
    NSURL *sameSiteUnreachableURL = [NSURL URLWithString:@"https://a.com/unreachable"];
    state = { };
    [webView _loadAlternateHTMLString:makeAlternateHTML("first"_s).get() baseURL:sameSiteBaseURL forUnreachableURL:sameSiteUnreachableURL withWebpagePreferences:preferences.get()];
    waitForAlternateHTMLNavigation(@"first");
    expectScriptLoadResultInNestedCrossSiteFrames(webView.get(), @"/enforced-target.js", "loaded");

    state = { };
    [webView _loadAlternateHTMLString:makeAlternateHTML("cancelled"_s).get() baseURL:sameSiteBaseURL forUnreachableURL:sameSiteUnreachableURL withWebpagePreferences:preferences.get()];
    [webView stopLoading];
    [preferences _setContentBlockersEnabled:YES];
    [webView _loadAlternateHTMLString:makeAlternateHTML("second"_s).get() baseURL:sameSiteBaseURL forUnreachableURL:sameSiteUnreachableURL withWebpagePreferences:preferences.get()];
    waitForAlternateHTMLNavigation(@"second");
    expectScriptLoadResultInNestedCrossSiteFrames(webView.get(), @"/enforced-target.js", "blocked");

    state = { };
    [preferences _setContentBlockersEnabled:NO];
    [webView _loadAlternateHTMLString:makeAlternateHTML("cross-site"_s).get() baseURL:[NSURL URLWithString:@"https://d.com/mainframe"] forUnreachableURL:[NSURL URLWithString:@"https://d.com/unreachable"] withWebpagePreferences:preferences.get()];
    waitForAlternateHTMLNavigation(@"cross-site");
    expectScriptLoadResultInNestedCrossSiteFrames(webView.get(), @"/enforced-target.js", "loaded");
}

TEST(SiteIsolation, UpdatedContentBlockersEnablementInheritedByNewCrossSiteIframeProcess)
{
    HTTPServer server(nestedCrossSiteIframeResponses(), HTTPServer::Protocol::HttpsProxy);
    RetainPtr ruleList = compileBlockingContentRuleList(@"EnforcedRuleList", @"enforced-target");
    RetainPtr configuration = server.httpsProxyConfiguration();
    disableSharedProcess(configuration.get());
    [[configuration userContentController] addContentRuleList:ruleList.get()];
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(configuration, CGRectMake(0, 0, 800, 600));

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://a.com/mainframe"]]];
    [navigationDelegate waitForDidFinishNavigation];
    expectScriptLoadResultInNestedCrossSiteFrames(webView.get(), @"/enforced-target.js", "blocked");

    RetainPtr preferences = adoptNS([WKWebpagePreferences new]);
    [preferences _setContentBlockersEnabled:NO];
    [webView _updateWebpagePreferences:preferences.get()];
    expectScriptLoadResultInNestedCrossSiteFrames(webView.get(), @"/enforced-target.js", "loaded");

    RetainPtr secondChildFrame = appendLoadedCrossSiteChildFrame(webView.get(), @"https://d.com/nested", @"d.com", 1);
    EXPECT_WK_STREQ(loadScriptInFrame(webView.get(), secondChildFrame.get(), @"/enforced-target.js"), "loaded");

    [preferences _setContentRuleListsEnabled:NO exceptions:[NSSet setWithObject:@"EnforcedRuleList"]];
    [webView _updateWebpagePreferences:preferences.get()];
    expectScriptLoadResultInNestedCrossSiteFrames(webView.get(), @"/enforced-target.js", "blocked");
    EXPECT_WK_STREQ(loadScriptInFrame(webView.get(), secondChildFrame.get(), @"/enforced-target.js"), "blocked");

    [preferences _setContentBlockersEnabled:NO];
    [webView _updateWebpagePreferences:preferences.get()];
    expectScriptLoadResultInNestedCrossSiteFrames(webView.get(), @"/enforced-target.js", "loaded");
    EXPECT_WK_STREQ(loadScriptInFrame(webView.get(), secondChildFrame.get(), @"/enforced-target.js"), "loaded");

    [preferences _setContentBlockersEnabled:YES];
    [webView _updateWebpagePreferences:preferences.get()];
    expectScriptLoadResultInNestedCrossSiteFrames(webView.get(), @"/enforced-target.js", "blocked");
    EXPECT_WK_STREQ(loadScriptInFrame(webView.get(), secondChildFrame.get(), @"/enforced-target.js"), "blocked");

    RetainPtr thirdChildFrame = appendLoadedCrossSiteChildFrame(webView.get(), @"https://e.com/nested", @"e.com", 2);
    EXPECT_WK_STREQ(loadScriptInFrame(webView.get(), thirdChildFrame.get(), @"/enforced-target.js"), "blocked");
}

TEST(SiteIsolation, StopLoadingStopsCrossSiteIframe)
{
    // Each frame commits, starts a subresource load that never completes, then blocks its parser
    // on a script that never arrives. stopLoading must abort the outstanding load in both.
    auto pendingLoadScript = "<script>"
        "fetch('/hang').then(() => notify('fetch-completed'), () => notify('fetch-aborted'));"
        "notify('fetch-started');"
        "</script>"_s;

    HTTPServer::ResponseMap responses;
    responses.add("/mainframe"_s, HTTPResponse(makeString(notifyScriptForTag("main"_s), pendingLoadScript,
        "<iframe src='https://b.com/subframe'></iframe><script src='/hang'></script>"_s)));
    responses.add("/subframe"_s, HTTPResponse(makeString(notifyScriptForTag("iframe"_s), pendingLoadScript,
        "<script src='/hang'></script>"_s)));
    responses.add("/hang"_s, HTTPResponse(HTTPResponse::Behavior::NeverSendResponse));
    HTTPServer server(WTF::move(responses), HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server, CGRectMake(0, 0, 800, 600));

    RetainPtr<NSMutableSet<NSString *>> received = adoptNS([[NSMutableSet alloc] init]);
    [webView performAfterReceivingAnyMessage:^(NSString *message) {
        [received addObject:message];
    }];

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://a.com/mainframe"]]];

    EXPECT_TRUE(Util::waitFor([&] {
        return [received containsObject:@"main:fetch-started"] && [received containsObject:@"iframe:fetch-started"];
    }));
    while (![[webView firstChildFrame].securityOrigin.host isEqualToString:@"b.com"])
        Util::spinRunLoop();

    RetainPtr childFrame = [webView firstChildFrame];
    EXPECT_WK_STREQ([webView stringByEvaluatingJavaScript:@"document.readyState" inFrame:childFrame.get()], "loading");

    [webView stopLoading];

    EXPECT_TRUE(Util::waitFor([&] {
        return [received containsObject:@"main:fetch-aborted"];
    }));
    EXPECT_TRUE(Util::waitFor([&] {
        return [received containsObject:@"iframe:fetch-aborted"];
    }));
    EXPECT_FALSE([received containsObject:@"iframe:fetch-completed"]);
}

TEST(SiteIsolation, MainFrameFinishesLoadWithCrossOriginAndSameOriginIframes)
{
    HTTPServer server({
        { "/main"_s, {
            "<body>"
            "<h2>Cross Origin</h2>"
            "<iframe width='500' height='500' src='https://webkit.org/cross-origin-iframe'></iframe>"
            "<h2>Same Origin</h2>"
            "<iframe width='500' height='500' src='https://example.com/same-origin-iframe'></iframe>"
            "</body>"_s
        } },
        { "/cross-origin-iframe"_s, { "<body><p>Cross-origin content</p></body>"_s } },
        { "/same-origin-iframe"_s, { "<body><p>Same-origin content</p></body>"_s } },
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server);
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/main"]]];
    [navigationDelegate waitForDidFinishNavigation];

    checkFrameTreesInProcesses(webView.get(), {
        { "https://example.com"_s, { { RemoteFrame }, { "https://example.com"_s } } },
        { RemoteFrame, { { "https://webkit.org"_s }, { RemoteFrame } } }
    });

    EXPECT_WK_STREQ([webView mainFrame].info.securityOrigin.host, "example.com");
    EXPECT_EQ([webView mainFrame].childFrames.count, 2u);

    auto crossOriginFrame = [webView mainFrame].childFrames[0];
    auto sameOriginFrame = [webView mainFrame].childFrames[1];
    EXPECT_WK_STREQ(crossOriginFrame.info.securityOrigin.host, "webkit.org");
    EXPECT_WK_STREQ(sameOriginFrame.info.securityOrigin.host, "example.com");
    EXPECT_NE(crossOriginFrame.info._processIdentifier, [webView mainFrame].info._processIdentifier);
    EXPECT_EQ(sameOriginFrame.info._processIdentifier, [webView mainFrame].info._processIdentifier);
}

// A page with _shouldRelaxThirdPartyCookieBlocking must keep that relaxation for its cross-origin,
// out-of-process (site-isolated) subframes.
static void runRelaxThirdPartyCookieBlockingSubframeTest(bool shouldRelax)
{
    bool thirdPartySubframeRequestSawCookie = false;
    bool sawSubframeResourceRequest = false;
    HTTPServer server(HTTPServer::UseCoroutines::Yes, [&](Connection connection) -> ConnectionTask {
        while (1) {
            auto request = co_await connection.awaitableReceiveHTTPRequest();
            auto path = HTTPServer::parsePath(request);
            if (path == "/main"_s) {
                // Top document (example.com) embeds a cross-origin webkit.org subframe (separate process).
                co_await connection.awaitableSend(HTTPResponse("<iframe src='https://webkit.org/subframe'></iframe>"_s).serialize());
                continue;
            }
            if (path == "/subframe"_s) {
                // The subframe (webkit.org) issues a credentialed request back to webkit.org. Relative to the
                // example.com top document this is a third-party cookie context, blocked by ITP unless relaxed.
                co_await connection.awaitableSend(HTTPResponse("<script>fetch('https://webkit.org/resource', { credentials: 'include' }).then(() => { alert('fetched'); }).catch(() => { alert('error'); });</script>"_s).serialize());
                continue;
            }
            if (path == "/resource"_s) {
                sawSubframeResourceRequest = true;
                thirdPartySubframeRequestSawCookie = contains(request.span(), "Cookie: a=b"_span);
                co_await connection.awaitableSend(HTTPResponse({ { { "Access-Control-Allow-Origin"_s, "https://webkit.org"_s } }, "hi"_s }).serialize());
                continue;
            }
            EXPECT_FALSE(true);
        }
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr configuration = server.httpsProxyConfiguration();
    RetainPtr dataStore = [configuration websiteDataStore];
    [dataStore _setResourceLoadStatisticsEnabled:YES];
    if (shouldRelax)
        [configuration _setShouldRelaxThirdPartyCookieBlocking:YES];

    // Seed webkit.org's cross-origin cookie.
    __block bool setCookie = false;
    RetainPtr cookie = [NSHTTPCookie cookieWithProperties:@{
        NSHTTPCookieName: @"a",
        NSHTTPCookieValue: @"b",
        NSHTTPCookieDomain: @"webkit.org",
        NSHTTPCookiePath: @"/",
        NSHTTPCookieSecure: @YES,
    }];
    [dataStore.get().httpCookieStore setCookie:cookie.get() completionHandler:^{
        setCookie = true;
    }];
    Util::run(&setCookie);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(configuration);
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/main"]]];
    EXPECT_WK_STREQ([webView _test_waitForAlert], "fetched");

    // The webkit.org subframe must be in a different process than the example.com main frame.
    EXPECT_NE(findFramePID(frameTrees(webView.get()).get(), FrameType::Remote), [webView _webProcessIdentifier]);

    EXPECT_TRUE(sawSubframeResourceRequest);
    // With relaxation, the out-of-process subframe keeps third-party cookie access (no over-block). Without
    // it, the cookie is blocked as before.
    EXPECT_EQ(thirdPartySubframeRequestSawCookie, shouldRelax);
}

TEST(SiteIsolation, RelaxThirdPartyCookieBlockingSubframe)
{
    runRelaxThirdPartyCookieBlockingSubframeTest(true);
    runRelaxThirdPartyCookieBlockingSubframeTest(false);
}

TEST(SiteIsolation, BackForwardLoadInSameSiteGrandchildOfCrossSiteIframeOmitsSameSiteCookies)
{
    std::optional<bool> grandchildRequestHadCookie;
    bool secondGrandchildRequestHadCookie = false;
    HTTPServer server(HTTPServer::UseCoroutines::Yes, [&](Connection connection) -> ConnectionTask {
        while (1) {
            auto request = co_await connection.awaitableReceiveHTTPRequest();
            auto path = HTTPServer::parsePath(request);
            if (path == "/main"_s) {
                co_await connection.awaitableSend(HTTPResponse({ { { "Set-Cookie"_s, "strict=1; Secure; SameSite=Strict; Path=/"_s } }, "<iframe src='https://webkit.org/iframe'></iframe>"_s }).serialize());
                continue;
            }
            if (path == "/iframe"_s) {
                co_await connection.awaitableSend(HTTPResponse("<iframe src='https://example.com/grandchild'></iframe>"_s).serialize());
                continue;
            }
            if (path == "/grandchild"_s) {
                grandchildRequestHadCookie = contains(request.span(), "Cookie: strict=1"_span);
                co_await connection.awaitableSend(HTTPResponse({ { { "Cache-Control"_s, "no-store"_s } }, "<script>alert('grandchild')</script>"_s }).serialize());
                continue;
            }
            if (path == "/grandchild2"_s) {
                secondGrandchildRequestHadCookie = contains(request.span(), "Cookie: strict=1"_span);
                co_await connection.awaitableSend(HTTPResponse({ { { "Cache-Control"_s, "no-store"_s } }, "<script>alert('grandchild2')</script>"_s }).serialize());
                continue;
            }
            co_await connection.awaitableSend(HTTPResponse(404).serialize());
        }
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server);
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/main"]]];
    EXPECT_WK_STREQ([webView _test_waitForAlert], "grandchild");

    RetainPtr<WKFrameInfo> grandchild = [webView mainFrame].childFrames[0].childFrames[0].info;
    EXPECT_WK_STREQ(grandchild.get().securityOrigin.host, "example.com");

    // A navigation the grandchild starts itself is same-site, which shows the cookie was stored.
    [webView evaluateJavaScript:@"location.href = '/grandchild2'" inFrame:grandchild.get() completionHandler:nil];
    EXPECT_WK_STREQ([webView _test_waitForAlert], "grandchild2");
    EXPECT_TRUE(secondGrandchildRequestHadCookie);

    grandchildRequestHadCookie = std::nullopt;
    [webView goBack];
    EXPECT_WK_STREQ([webView _test_waitForAlert], "grandchild");
    ASSERT_TRUE(grandchildRequestHadCookie.has_value());
    EXPECT_FALSE(*grandchildRequestHadCookie);
}

// A compromised WebContent must not read another page's relaxed third-party cookies by spoofing that page's
// WebPageProxyIdentifier over IPC. Victim WKWebView has _setShouldRelaxThirdPartyCookieBlocking:YES; attacker
// WKWebView (separate WebContent, IPCTestingAPI enabled) uses CoreIPC to send GetRawCookies carrying the
// victim's WebPageProxyIdentifier. The NetworkProcess must reject via the per-process allow-list and return
// no cookies.
TEST(SiteIsolation, ThirdPartyCookieBlockingSpoofedWebPageProxyID)
{
    RetainPtr coreIPCURL = [NSBundle.test_resourcesBundle URLForResource:@"coreipc" withExtension:@"js"];
    RetainPtr coreIPCData = [NSData dataWithContentsOfURL:coreIPCURL.get()];
    RetainPtr coreIPCString = adoptNS([[NSString alloc] initWithData:coreIPCData.get() encoding:NSUTF8StringEncoding]);
    String coreIPC { coreIPCString.get() };

    HTTPServer server(HTTPServer::UseCoroutines::Yes, [&](Connection connection) -> ConnectionTask {
        while (1) {
            auto request = co_await connection.awaitableReceiveHTTPRequest();
            auto path = HTTPServer::parsePath(request);
            if (path == "/victim"_s) {
                co_await connection.awaitableSend(HTTPResponse("<iframe src='https://webkit.org/sub'></iframe>"_s).serialize());
                continue;
            }
            if (path == "/sub"_s) {
                co_await connection.awaitableSend(HTTPResponse("<script>fetch('https://webkit.org/ping', { credentials: 'include' }).then(() => alert('victim-fetched')).catch(() => alert('victim-error'));</script>"_s).serialize());
                continue;
            }
            if (path == "/ping"_s) {
                co_await connection.awaitableSend(HTTPResponse({ { { "Access-Control-Allow-Origin"_s, "https://webkit.org"_s } }, "hi"_s }).serialize());
                continue;
            }
            if (path == "/attacker"_s) {
                co_await connection.awaitableSend(HTTPResponse("<!DOCTYPE html><script src='/coreipc.js'></script><body></body>"_s).serialize());
                continue;
            }
            if (path == "/coreipc.js"_s) {
                co_await connection.awaitableSend(HTTPResponse({ { { "Content-Type"_s, "text/javascript"_s } }, coreIPC }).serialize());
                continue;
            }
            EXPECT_FALSE(true);
        }
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr victimConfiguration = server.httpsProxyConfiguration();
    RetainPtr dataStore = [victimConfiguration websiteDataStore];
    [dataStore _setResourceLoadStatisticsEnabled:YES];
    [victimConfiguration _setShouldRelaxThirdPartyCookieBlocking:YES];

    __block bool setCookie = false;
    RetainPtr cookie = [NSHTTPCookie cookieWithProperties:@{
        NSHTTPCookieName: @"a",
        NSHTTPCookieValue: @"b",
        NSHTTPCookieDomain: @"webkit.org",
        NSHTTPCookiePath: @"/",
        NSHTTPCookieSecure: @YES,
    }];
    [dataStore.get().httpCookieStore setCookie:cookie.get() completionHandler:^{
        setCookie = true;
    }];
    Util::run(&setCookie);

    auto [victimView, victimDelegate] = siteIsolatedViewAndDelegate(victimConfiguration);
    [victimView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/victim"]]];
    EXPECT_WK_STREQ([victimView _test_waitForAlert], "victim-fetched");
    uint64_t victimPageProxyID = [victimView _webPageProxyIdentifierForTesting];

    RetainPtr attackerConfiguration = adoptNS([victimConfiguration copy]);
    [attackerConfiguration _setShouldRelaxThirdPartyCookieBlocking:NO];
    for (_WKFeature *feature in [WKPreferences _features]) {
        if ([feature.key isEqualToString:@"IPCTestingAPIEnabled"]) {
            [[attackerConfiguration preferences] _setEnabled:YES forFeature:feature];
            break;
        }
    }
    auto [attackerView, attackerDelegate] = siteIsolatedViewAndDelegate(attackerConfiguration);
    [attackerView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://attacker.example/attacker"]]];
    [attackerDelegate waitForDidFinishNavigation];

    EXPECT_NE([attackerView _webProcessIdentifier], [victimView _webProcessIdentifier]);

    // firstParty must be in the attacker WebContent's allowed-first-parties set, or the earlier
    // `allowsFirstPartyForCookies` MESSAGE_CHECK terminates the process before our WebPageProxyID
    // check runs. Use attacker.example (the attacker's own origin) as firstParty and webkit.org as
    // the target URL - a third-party cookie context that is only unlocked by relaxation from the
    // spoofed victim WebPageProxyIdentifier.
    NSString *attackScript = [NSString stringWithFormat:
        @"const CoreIPC = new CoreIPCClass();"
        "const reply = await new Promise(resolve => CoreIPC.Networking.NetworkConnectionToWebProcess.GetRawCookies(0, {"
        "  firstParty: { stringCopy: 'https://attacker.example/' },"
        "  sameSiteInfo: { isSameSite: false, isTopSite: false, isSafeHTTPMethod: true },"
        "  url: { stringCopy: 'https://webkit.org/' },"
        "  frameID: { optionalValue: BigInt(IPC.frameID) },"
        "  pageID: { optionalValue: BigInt(IPC.pageID) },"
        "  webPageProxyID: { optionalValue: %llun },"
        "}, resolve));"
        "const cookies = reply && reply.cookies ? reply.cookies : [];"
        "return Array.isArray(cookies) ? cookies.length : Object.keys(cookies).length;", (unsigned long long)victimPageProxyID];
    __block bool completed = false;
    __block RetainPtr<NSNumber> cookieCount;
    [attackerView callAsyncJavaScript:attackScript arguments:nil inFrame:nil inContentWorld:WKContentWorld.pageWorld completionHandler:^(id result, NSError *) {
        cookieCount = [result isKindOfClass:NSNumber.class] ? result : nil;
        completed = true;
    }];
    Util::run(&completed);
    EXPECT_EQ([cookieCount unsignedIntegerValue], 0u);
}

TEST(SiteIsolation, CrossSiteIframeCookieAccessDuringPageDismissal)
{
    HTTPServer server({
        { "/main"_s, { "<!DOCTYPE html><iframe id='child' src='https://webkit.org/iframe'></iframe><iframe id='keeper' src='https://webkit.org/keeper'></iframe>"_s } },
        { "/iframe"_s, { "<!DOCTYPE html><script>"
            "window.addEventListener('pagehide', () => {"
            "    const cookie = document.cookie;"
            "    window.webkit.messageHandlers.testHandler.postMessage('pagehide:' + cookie);"
            "});"
            "document.addEventListener('visibilitychange', () => {"
            "    document.cookie = 'a=b';"
            "    const cookie = document.cookie;"
            "    window.webkit.messageHandlers.testHandler.postMessage('visibilitychange:' + cookie);"
            "});"
            "</script>"_s } },
        { "/keeper"_s, { "<!DOCTYPE html>keepalive"_s } },
        { "/next"_s, { "<!DOCTYPE html>navigated"_s } },
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr messageHandler = adoptNS([TestMessageHandler new]);
    RetainPtr configuration = server.httpsProxyConfiguration();
    [[configuration websiteDataStore] _setResourceLoadStatisticsEnabled:YES];
    [[configuration userContentController] addScriptMessageHandler:messageHandler.get() name:@"testHandler"];

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(configuration);
    __block bool didTerminate = false;
    navigationDelegate.get().webContentProcessDidTerminate = ^(WKWebView *, _WKProcessTerminationReason) {
        didTerminate = true;
    };

    __block bool sawPageHide = false;
    __block bool sawVisibilityChange = false;
    messageHandler.get().didReceiveScriptMessage = ^(NSString *message) {
        if ([message hasPrefix:@"pagehide:"])
            sawPageHide = true;
        else if ([message hasPrefix:@"visibilitychange:"])
            sawVisibilityChange = true;
    };

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/main"]]];
    [navigationDelegate waitForDidFinishNavigation];
    EXPECT_NE([webView mainFrame].info._processIdentifier, [webView firstChildFrame]._processIdentifier);

    [webView evaluateJavaScript:@"document.getElementById('child').src = 'https://example.com/next'" completionHandler:nil];
    EXPECT_TRUE(Util::waitFor(^{
        return (sawPageHide && sawVisibilityChange) || didTerminate;
    }));
    EXPECT_FALSE(didTerminate);
    EXPECT_TRUE(sawPageHide);
    EXPECT_TRUE(sawVisibilityChange);
}

} // namespace TestWebKitAPI

#if PLATFORM(MAC)
#if USE(RUNNINGBOARD)
namespace TestWebKitAPI {

TEST(SiteIsolation, InactiveSchedulingPolicyChangeAfterLoadApplies)
{
    HTTPServer server({
        { "/example"_s, { "<iframe src='https://webkit.org/iframe'></iframe>"_s } },
        { "/iframe"_s, { "hi"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr configuration = server.httpsProxyConfiguration();
    configuration.get().preferences.inactiveSchedulingPolicy = WKInactiveSchedulingPolicySuspend;
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(configuration, CGRectMake(0, 0, 800, 600));

    [webView setHidden:YES];
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    [navigationDelegate waitForDidFinishNavigation];
    pid_t iframeProcess = [webView firstChildFrame]._processIdentifier;
    EXPECT_NE(iframeProcess, [webView _webProcessIdentifier]);

    EXPECT_TRUE(Util::waitFor([&] {
        return ![webView _processAssertionTypeForTesting] && ![webView _processAssertionTypeForTestingInProcess:iframeProcess];
    }));

    [webView configuration].preferences.inactiveSchedulingPolicy = WKInactiveSchedulingPolicyThrottle;
    EXPECT_TRUE(Util::waitFor([&] {
        return [[webView _processAssertionTypeForTesting] isEqualToString:@"near-suspended"]
            && [[webView _processAssertionTypeForTestingInProcess:iframeProcess] isEqualToString:@"near-suspended"];
    }));
}

TEST(SiteIsolation, TopNavigationFromCrossSiteIframeKeepsOriginatorPrivacyProtections)
{
    HTTPServer server({
        { "/main"_s, { "<iframe src='https://webkit.org/iframe'></iframe>"_s } },
        { "/iframe"_s, { "iframe"_s } },
        { "/destination"_s, { "<script>window.result = document.referrer;</script>"_s } },
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr configuration = server.httpsProxyConfiguration();
    RetainPtr preferences = adoptNS([WKWebpagePreferences new]);
    [preferences _setNetworkConnectionIntegrityPolicy:_WKWebsiteNetworkConnectionIntegrityPolicyNone];
    [configuration setDefaultWebpagePreferences:preferences.get()];
    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(configuration);

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/main"]]];
    [navigationDelegate waitForDidFinishNavigationAndLoadInSubframe];

    [navigationDelegate setDecidePolicyForNavigationActionWithPreferences:^(WKNavigationAction *, WKWebpagePreferences *preferences, void (^decisionHandler)(WKNavigationActionPolicy, WKWebpagePreferences *)) {
        [preferences _setNetworkConnectionIntegrityPolicy:_WKWebsiteNetworkConnectionIntegrityPolicyEnabled | _WKWebsiteNetworkConnectionIntegrityPolicySanitizeLookalikeCharacters | _WKWebsiteNetworkConnectionIntegrityPolicyEnhancedTelemetry];
        decisionHandler(WKNavigationActionPolicyAllow, preferences);
    }];

    [webView evaluateJavaScript:@"top.location = 'https://domain3.com/destination'" inFrame:[webView firstChildFrame] completionHandler:nil];
    [navigationDelegate waitForDidFinishNavigation];
    EXPECT_WK_STREQ("https://domain3.com/destination", [webView URL].absoluteString);

    NSString *referrer = [webView objectByEvaluatingJavaScript:@"window.result"];
    EXPECT_TRUE([referrer hasPrefix:@"https://webkit.org/"]) << "document.referrer was '" << referrer.UTF8String << "'";
}

TEST(SiteIsolation, VisitedLinkTableIsNotSentBeforeRemotePageIsCreated)
{
    HTTPServer server({
        { "/example"_s, { "<iframe src='https://webkit.org/iframe'></iframe>"_s } },
        { "/iframe"_s, { "hi"_s } }
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr configuration = server.httpsProxyConfiguration();
    RetainPtr visitedLinkStore = adoptNS([[_WKVisitedLinkStore alloc] init]);
    [visitedLinkStore addVisitedLinkWithURL:[NSURL URLWithString:@"https://example.com/visited"]];
    [configuration _setVisitedLinkStore:visitedLinkStore.get()];

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(configuration, CGRectMake(0, 0, 800, 600));
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
    [navigationDelegate waitForDidFinishNavigation];

    pid_t iframeProcess = [webView firstChildFrame]._processIdentifier;
    ASSERT_NE(iframeProcess, [webView _webProcessIdentifier]);

    auto unhandledMessageNamesInWebProcess = [](WKProcessPool *processPool, pid_t pid, NSUInteger& count) {
        __block bool done { false };
        __block RetainPtr<NSArray<NSString *>> result;
        __block NSUInteger blockCount { 0 };
        [processPool _getUnhandledMessagesInWebProcessForTesting:pid completionHandler:^(NSNumber *messageCount, NSArray<NSString *> *names) {
            blockCount = messageCount.unsignedIntegerValue;
            result = names;
            done = true;
        }];
        Util::run(&done);
        count = blockCount;
        return result;
    };

    for (pid_t pid : { [webView _webProcessIdentifier], iframeProcess }) {
        NSUInteger count { 0 };
        auto names = unhandledMessageNamesInWebProcess([configuration processPool], pid, count);
        EXPECT_EQ(count, 0u) << "unhandled messages in process " << pid << ": " << [[names componentsJoinedByString:@", "] UTF8String];
    }
}

TEST(SiteIsolation, RemovingCrossSiteIframeStopsItsSameSiteLoad)
{
    bool receivedNextRequest = false;
    std::optional<Connection> nextConnection;
    HTTPServer server(HTTPServer::UseCoroutines::Yes, [&](Connection connection) -> ConnectionTask {
        auto request = co_await connection.awaitableReceiveHTTPRequest();
        auto path = HTTPServer::parsePath(request);
        if (path == "/main"_s) {
            co_await connection.awaitableSend(HTTPResponse { { { "Content-Type"_s, "text/html"_s }, { "Connection"_s, "close"_s } }, "<body><iframe id='frame' src='https://webkit.org/frame'></iframe><iframe src='https://webkit.org/frame'></iframe></body>"_s }.serialize());
            co_return;
        }
        if (path == "/frame"_s) {
            co_await connection.awaitableSend(HTTPResponse { { { "Content-Type"_s, "text/html"_s }, { "Connection"_s, "close"_s } }, "<body>frame</body>"_s }.serialize());
            co_return;
        }
        if (path == "/next"_s) {
            nextConnection = connection;
            receivedNextRequest = true;
            co_return;
        }
        EXPECT_FALSE(true);
    }, HTTPServer::Protocol::HttpsProxy);

    auto [webView, navigationDelegate] = siteIsolatedViewAndDelegate(server, CGRectMake(0, 0, 800, 600));
    __block bool webProcessTerminated = false;
    navigationDelegate.get().webContentProcessDidTerminate = ^(WKWebView *, _WKProcessTerminationReason) {
        webProcessTerminated = true;
    };

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/main"]]];
    [navigationDelegate waitForDidFinishNavigation];
    RetainPtr iframe = [webView firstChildFrame];
    pid_t iframeProcess = iframe.get()._processIdentifier;
    EXPECT_NE(iframeProcess, [webView _webProcessIdentifier]);

    [webView evaluateJavaScript:@"location.href = '/next'" inFrame:iframe.get() completionHandler:nil];
    Util::run(&receivedNextRequest);

    // The second iframe keeps the iframe process alive after the first one is removed.
    [webView objectByEvaluatingJavaScript:@"document.getElementById('frame').remove()"];
    RetainPtr remainingIframe = [webView firstChildFrame];
    EXPECT_EQ(remainingIframe.get()._processIdentifier, iframeProcess);
    EXPECT_EQ([[webView objectByEvaluatingJavaScript:@"1" inFrame:remainingIframe.get()] intValue], 1);

    nextConnection->send(HTTPResponse { { { "Content-Type"_s, "text/html"_s }, { "Connection"_s, "close"_s } }, "<body>next</body>"_s }.serialize());
    nextConnection = std::nullopt;
    EXPECT_FALSE(Util::runFor(&webProcessTerminated, 1_s));
}

} // namespace TestWebKitAPI
#endif
#endif
