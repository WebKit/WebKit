/*
 * Copyright (C) 2025 Apple Inc. All rights reserved.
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
#import "Helpers/PlatformUtilities.h"
#import "Helpers/cocoa/TestNavigationDelegate.h"
#import "Helpers/cocoa/TestUIDelegate.h"
#import "Helpers/cocoa/TestWKWebView.h"
#import <wtf/darwin/DispatchExtras.h>
#import <wtf/text/MakeString.h>

@interface LoadingMessageHandler : NSObject <WKScriptMessageHandler>
- (void)setMessageHandler:(Function<void(WKScriptMessage*)>&&)messageHandler;
@end

@implementation LoadingMessageHandler  {
Function<void(WKScriptMessage*)> _messageHandler;
}
- (void)setMessageHandler:(Function<void(WKScriptMessage*)>&&)messageHandler {
    _messageHandler = WTF::move(messageHandler);
}
- (void)userContentController:(WKUserContentController *)userContentController didReceiveScriptMessage:(WKScriptMessage *)message
{
    if (_messageHandler)
        _messageHandler(message);
}
@end

namespace TestWebKitAPI {

static bool isReady = false;

TEST(WebKit, LoadRequestWithSecPurposePrefetch)
{
    __block bool removedAnyExistingData = false;
    [[WKWebsiteDataStore defaultDataStore] removeDataOfTypes:[WKWebsiteDataStore allWebsiteDataTypes] modifiedSince:[NSDate distantPast] completionHandler:^() {
        removedAnyExistingData = true;
    }];
    TestWebKitAPI::Util::run(&removedAnyExistingData);

    static constexpr auto main =
    "<script>"
    "    window.webkit.messageHandlers.loading.postMessage('PASS');"
    "</script>"_s;

    HTTPServer server({
        { "/"_s, { main } },
    }, HTTPServer::Protocol::Http);

    RetainPtr configuration = adoptNS([[WKWebViewConfiguration alloc] init]);
    RetainPtr messageHandler = adoptNS([[LoadingMessageHandler alloc] init]);
    [[configuration userContentController] addScriptMessageHandler:messageHandler.get() name:@"loading"];

    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectMake(0, 0, 320, 500) configuration:configuration.get()]);

    [messageHandler setMessageHandler:[](WKScriptMessage *message) {
        EXPECT_WK_STREQ(@"PASS", [message body]);
        isReady = true;
    }];
    isReady = false;

    NSMutableURLRequest *request = [server.request() mutableCopy];
    [request addValue:@"prefetch" forHTTPHeaderField:@"Sec-Purpose"];

    [webView loadRequest:request];
    TestWebKitAPI::Util::run(&isReady);
}

TEST(WebKit, NavigateToInFlightPrefetchWithCrossOriginRedirect)
{
    static constexpr auto main =
    "<script type='speculationrules'>{\"prefetch\":[{\"source\":\"list\",\"urls\":[\"/redirect\"]}]}</script>"
    "<a id='link' href='/redirect'>link</a>"_s;

    // Same site but a different origin, so DocumentPrefetcher rejects the redirect without causing a process swap.
    HTTPServer destinationServer({
        { "/destination"_s, { "destination"_s } },
    }, HTTPServer::Protocol::Https);

    std::optional<Connection> prefetchConnection;
    auto redirectResponse = [&] {
        return makeString("HTTP/1.1 302 Found\r\nLocation: https://127.0.0.1:"_s, destinationServer.port(), "/destination\r\nContent-Length: 0\r\n\r\n"_s);
    };
    HTTPServer server(HTTPServer::UseCoroutines::Yes, [&](Connection connection) -> ConnectionTask {
        while (true) {
            auto request = co_await connection.awaitableReceiveHTTPRequest();
            auto path = HTTPServer::parsePath(request);
            if (path == "/redirect"_s) {
                if (contains(request.span(), "Sec-Purpose: prefetch"_span)) {
                    // Hold the prefetch response so the navigation has a chance to join the in-flight prefetch.
                    prefetchConnection = connection;
                    co_return;
                }
                // The navigation loads this itself if it did not join the prefetch before the prefetch was redirected.
                co_await connection.awaitableSend(redirectResponse());
                continue;
            }
            co_await connection.awaitableSend(HTTPResponse(main).serialize());
        }
    }, HTTPServer::Protocol::Https);

    // Whether the navigation joins the prefetch before the redirect arrives, and the order in which the
    // CachedResource's clients receive the redirect, both vary between runs, so try a few times.
    for (unsigned i = 0; i < 3; ++i) {
        prefetchConnection = std::nullopt;

        RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:CGRectMake(0, 0, 320, 500)]);
        RetainPtr delegate = adoptNS([TestNavigationDelegate new]);
        [delegate allowAnyTLSCertificate];
        [webView setNavigationDelegate:delegate.get()];

        [webView loadRequest:server.request()];
        [delegate waitForDidFinishNavigation];
        while (!prefetchConnection)
            TestWebKitAPI::Util::spinRunLoop();

        [webView evaluateJavaScript:@"document.getElementById('link').click()" completionHandler:nil];
        [delegate waitForDidStartProvisionalNavigation];

        __block bool webProcessCrashed = false;
        __block bool navigationFinished = false;
        delegate.get().webContentProcessDidTerminate = ^(WKWebView *, _WKProcessTerminationReason) {
            webProcessCrashed = true;
            navigationFinished = true;
        };
        delegate.get().didFailProvisionalNavigation = ^(WKWebView *, WKNavigation *, NSError *) {
            navigationFinished = true;
        };
        delegate.get().didFinishNavigation = ^(WKWebView *, WKNavigation *) {
            navigationFinished = true;
        };

        // The server no longer reads from this connection, so make sure it isn't reused for later requests.
        prefetchConnection->send(makeString("HTTP/1.1 302 Found\r\nLocation: https://127.0.0.1:"_s, destinationServer.port(), "/destination\r\nContent-Length: 0\r\nConnection: close\r\n\r\n"_s));
        TestWebKitAPI::Util::run(&navigationFinished);
        EXPECT_FALSE(webProcessCrashed);
        if (webProcessCrashed)
            break;
        EXPECT_WK_STREQ(@"/destination", [webView URL].path);
    }
}

TEST(WebKit, NavigateToInFlightPrefetchWithErrorResponse)
{
    static constexpr auto main =
    "<script type='speculationrules'>{\"prefetch\":[{\"source\":\"list\",\"urls\":[\"/product\"]}]}</script>"
    "<a id='link' href='/product'>link</a>"_s;

    std::optional<Connection> prefetchConnection;
    HTTPServer server(HTTPServer::UseCoroutines::Yes, [&](Connection connection) -> ConnectionTask {
        while (true) {
            auto request = co_await connection.awaitableReceiveHTTPRequest();
            auto path = HTTPServer::parsePath(request);
            if (path == "/product"_s) {
                if (contains(request.span(), "Sec-Purpose: prefetch"_span)) {
                    // Hold the prefetch response so the navigation has a chance to join the in-flight prefetch.
                    prefetchConnection = connection;
                    co_return;
                }
                co_await connection.awaitableSend(HTTPResponse({ { "Content-Type"_s, "text/html"_s } }, "product"_s).serialize());
                continue;
            }
            co_await connection.awaitableSend(HTTPResponse(main).serialize());
        }
    }, HTTPServer::Protocol::Https);

    RetainPtr webView = adoptNS([[WKWebView alloc] initWithFrame:CGRectMake(0, 0, 320, 500)]);
    RetainPtr delegate = adoptNS([TestNavigationDelegate new]);
    [delegate allowAnyTLSCertificate];
    [webView setNavigationDelegate:delegate];

    [webView loadRequest:server.request()];
    [delegate waitForDidFinishNavigation];
    while (!prefetchConnection)
        TestWebKitAPI::Util::spinRunLoop();

    __block RetainPtr<NSMutableArray<NSURLResponse *>> productResponses = adoptNS([NSMutableArray new]);
    delegate.get().decidePolicyForNavigationResponse = ^(WKNavigationResponse *navigationResponse, void (^completionHandler)(WKNavigationResponsePolicy)) {
        if ([navigationResponse.response.URL.path isEqualToString:@"/product"])
            [productResponses addObject:navigationResponse.response];
        completionHandler(WKNavigationResponsePolicyAllow);
    };

    [webView evaluateJavaScript:@"document.getElementById('link').click()" completionHandler:nil];
    [delegate waitForDidStartProvisionalNavigation];

    prefetchConnection->send("HTTP/1.1 503 Service Unavailable\r\nContent-Type: application/octet-stream\r\nContent-Length: 0\r\nConnection: close\r\n\r\n"_s);
    [delegate waitForDidFinishNavigation];

    EXPECT_WK_STREQ(@"/product", [webView URL].path);

    EXPECT_EQ([productResponses count], 1u);
    for (NSURLResponse *response in productResponses.get()) {
        EXPECT_EQ(static_cast<NSHTTPURLResponse *>(response).statusCode, 200);
        EXPECT_WK_STREQ(@"text/html", response.MIMEType);
    }
}

TEST(WebKit, TwoMainFramesJoinInFlightPrefetchWithStaggeredResponsePolicy)
{
    static constexpr auto main =
        "<script type='speculationrules'>{\"prefetch\":[{\"source\":\"list\",\"urls\":[\"/shared\"]}]}</script>"
        "<a id='link' href='/shared'>link</a>"_s;

    std::optional<Connection> prefetchConnection;
    size_t prefetchRequests = 0;
    size_t fallbackRequests = 0;
    HTTPServer server(HTTPServer::UseCoroutines::Yes, [&](Connection connection) -> ConnectionTask {
        while (true) {
            auto request = co_await connection.awaitableReceiveHTTPRequest();
            auto path = HTTPServer::parsePath(request);
            if (path == "/shared"_s) {
                if (contains(request.span(), "Sec-Purpose: prefetch"_span)) {
                    ++prefetchRequests;
                    prefetchConnection = connection;
                    co_return;
                }
                ++fallbackRequests;
                co_await connection.awaitableSend(HTTPResponse({ { "Content-Type"_s, "text/html"_s } }, "<html><body>FALLBACK</body></html>"_s).serialize());
                continue;
            }
            co_await connection.awaitableSend(HTTPResponse(main).serialize());
        }
    }, HTTPServer::Protocol::Https);

    RetainPtr configuration = adoptNS([WKWebViewConfiguration new]);
    [configuration preferences].javaScriptCanOpenWindowsAutomatically = YES;
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectMake(0, 0, 320, 500) configuration:configuration.get()]);
    RetainPtr delegate = adoptNS([TestNavigationDelegate new]);
    [delegate allowAnyTLSCertificate];
    [webView setNavigationDelegate:delegate.get()];

    __block RetainPtr<TestWKWebView> popupWebView;
    RetainPtr uiDelegate = adoptNS([TestUIDelegate new]);
    uiDelegate.get().createWebViewWithConfiguration = ^WKWebView *(WKWebViewConfiguration *popupConfig, WKNavigationAction *, WKWindowFeatures *) {
        popupWebView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectMake(0, 0, 320, 500) configuration:popupConfig]);
        [popupWebView setNavigationDelegate:delegate.get()];
        return popupWebView.get();
    };
    [webView setUIDelegate:uiDelegate.get()];

    [webView loadRequest:server.request()];
    [delegate waitForDidFinishNavigation];
    while (!prefetchConnection)
        TestWebKitAPI::Util::spinRunLoop();

    __block unsigned sharedPolicyCount = 0;
    __block unsigned finishedCount = 0;
    delegate.get().decidePolicyForNavigationResponse = ^(WKNavigationResponse *navigationResponse, void (^completionHandler)(WKNavigationResponsePolicy)) {
        if ([navigationResponse.response.URL.path isEqualToString:@"/shared"]) {
            unsigned index = ++sharedPolicyCount;
            if (index == 1) {
                completionHandler(WKNavigationResponsePolicyAllow);
                return;
            }
            void (^copiedHandler)(WKNavigationResponsePolicy) = Block_copy(completionHandler);
            dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(100 * NSEC_PER_MSEC)), mainDispatchQueueSingleton(), ^{
                copiedHandler(WKNavigationResponsePolicyAllow);
                Block_release(copiedHandler);
            });
            return;
        }
        completionHandler(WKNavigationResponsePolicyAllow);
    };
    delegate.get().didFinishNavigation = ^(WKWebView *navigatingWebView, WKNavigation *) {
        if ([navigatingWebView.URL.path isEqualToString:@"/shared"])
            ++finishedCount;
    };

    [webView evaluateJavaScript:@"window.open('/shared'); document.getElementById('link').click();" completionHandler:nil];
    while (!popupWebView)
        TestWebKitAPI::Util::spinRunLoop();
    TestWebKitAPI::Util::runFor(0.1_s);

    prefetchConnection->send(
        "HTTP/1.1 200 OK\r\n"
        "Content-Type: text/html; charset=utf-8\r\n"
        "Cache-Control: max-age=60\r\n"
        "Content-Length: 37\r\n"
        "Connection: close\r\n\r\n"
        "<html><body>SHARED_BODY</body></html>"_s);

    while (finishedCount < 2)
        TestWebKitAPI::Util::spinRunLoop();

    EXPECT_EQ(prefetchRequests, 1u);
    EXPECT_EQ(fallbackRequests, 0u);
    EXPECT_EQ(sharedPolicyCount, 2u);
    EXPECT_WK_STREQ(@"SHARED_BODY", [webView stringByEvaluatingJavaScript:@"document.body.innerText"]);
    EXPECT_WK_STREQ(@"SHARED_BODY", [popupWebView stringByEvaluatingJavaScript:@"document.body.innerText"]);
}

TEST(WebKit, CompetingNavigationDuringViewTransitionOnInFlightPrefetch)
{
    static constexpr auto main =
        "<style>@view-transition { navigation: auto; }</style>"
        "<script type='speculationrules'>{\"prefetch\":[{\"source\":\"list\",\"urls\":[\"/target\"]}]}</script>"
        "<a id='link' href='/target'>link</a>"_s;

    std::optional<Connection> prefetchConnection;
    bool prefetchHeadersSent = false;
    HTTPServer server(HTTPServer::UseCoroutines::Yes, [&](Connection connection) -> ConnectionTask {
        while (true) {
            auto request = co_await connection.awaitableReceiveHTTPRequest();
            auto path = HTTPServer::parsePath(request);
            if (path == "/target"_s) {
                if (contains(request.span(), "Sec-Purpose: prefetch"_span)) {
                    co_await connection.awaitableSend(
                        "HTTP/1.1 200 OK\r\n"
                        "Content-Type: text/html; charset=utf-8\r\n"
                        "Cache-Control: max-age=60\r\n"
                        "Transfer-Encoding: chunked\r\n"
                        "Connection: close\r\n\r\n"
                        "13\r\n<html><body>TARGET_\r\n"_s);
                    prefetchConnection = connection;
                    prefetchHeadersSent = true;
                    co_return;
                }
                co_await connection.awaitableSend(HTTPResponse({ { "Content-Type"_s, "text/html"_s } }, "<html><body>FALLBACK</body></html>"_s).serialize());
                continue;
            }
            co_await connection.awaitableSend(HTTPResponse(main).serialize());
        }
    }, HTTPServer::Protocol::Https);

    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectMake(0, 0, 320, 500)]);
    RetainPtr delegate = adoptNS([TestNavigationDelegate new]);
    [delegate allowAnyTLSCertificate];
    [webView setNavigationDelegate:delegate.get()];

    [webView loadRequest:server.request()];
    [delegate waitForDidFinishNavigation];
    while (!prefetchHeadersSent)
        TestWebKitAPI::Util::spinRunLoop();
    TestWebKitAPI::Util::runFor(0.1_s);

    __block unsigned targetPolicyCount = 0;
    __block bool finished = false;
    __block bool sentChunk2 = false;
    auto finishPrefetchIfNeeded = ^{
        if (sentChunk2)
            return;
        sentChunk2 = true;
        prefetchConnection->send("12\r\nDONE</body></html>\r\n0\r\n\r\n"_s);
    };
    delegate.get().decidePolicyForNavigationResponse = ^(WKNavigationResponse *navigationResponse, void (^completionHandler)(WKNavigationResponsePolicy)) {
        if ([navigationResponse.response.URL.path isEqualToString:@"/target"]) {
            unsigned count = ++targetPolicyCount;
            if (count == 1) {
                completionHandler(WKNavigationResponsePolicyAllow);
                // Immediately start a competing navigation to the same in-flight prefetch while view transition capture is pending.
                [webView evaluateJavaScript:@"document.getElementById('link').click()" completionHandler:nil];
                dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(200 * NSEC_PER_MSEC)), mainDispatchQueueSingleton(), finishPrefetchIfNeeded);
                return;
            }
            void (^copiedHandler)(WKNavigationResponsePolicy) = Block_copy(completionHandler);
            dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(50 * NSEC_PER_MSEC)), mainDispatchQueueSingleton(), ^{
                copiedHandler(WKNavigationResponsePolicyAllow);
                Block_release(copiedHandler);
                finishPrefetchIfNeeded();
            });
            return;
        }
        completionHandler(WKNavigationResponsePolicyAllow);
    };
    delegate.get().didFinishNavigation = ^(WKWebView *, WKNavigation *) {
        finished = true;
    };

    [webView evaluateJavaScript:@"document.getElementById('link').click()" completionHandler:nil];
    EXPECT_TRUE(TestWebKitAPI::Util::runFor(&finished, 3_s));
    EXPECT_FALSE([webView isLoading]);
    EXPECT_WK_STREQ(@"/target", [webView URL].path);
    EXPECT_WK_STREQ(@"TARGET_DONE", [webView stringByEvaluatingJavaScript:@"document.body.innerText"]);
}

} // namespace TestWebKitAPI
