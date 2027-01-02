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
#import "Helpers/cocoa/TestWKWebView.h"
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

TEST(WebKit, PreloadedMultipartImageDoesNotHangLoadEvent)
{
    static constexpr auto main =
        "<head><link rel='preload' as='image' href='/stream'></head>"
        "<body onload='window.__loaded = true'><img src='/stream'></body>"_s;

    // Minimal 1x1 transparent PNG.
    static constexpr uint8_t pngBytes[] = {
        0x89, 0x50, 0x4E, 0x47, 0x0D, 0x0A, 0x1A, 0x0A, 0x00, 0x00, 0x00, 0x0D,
        0x49, 0x48, 0x44, 0x52, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x01,
        0x08, 0x06, 0x00, 0x00, 0x00, 0x1F, 0x15, 0xC4, 0x89, 0x00, 0x00, 0x00,
        0x0A, 0x49, 0x44, 0x41, 0x54, 0x78, 0x9C, 0x63, 0x00, 0x01, 0x00, 0x00,
        0x05, 0x00, 0x01, 0x0D, 0x0A, 0x2D, 0xB4, 0x00, 0x00, 0x00, 0x00, 0x49,
        0x45, 0x4E, 0x44, 0xAE, 0x42, 0x60, 0x82
    };

    std::optional<Connection> streamConnection;
    HTTPServer server(HTTPServer::UseCoroutines::Yes, [&](Connection connection) -> ConnectionTask {
        while (true) {
            auto request = co_await connection.awaitableReceiveHTTPRequest();
            auto path = HTTPServer::parsePath(request);
            if (path == "/stream"_s) {
                Vector<uint8_t> response;
                auto appendStr = [&](ASCIILiteral s) {
                    response.append(s.span8());
                };
                appendStr(
                    "HTTP/1.1 200 OK\r\n"
                    "Content-Type: multipart/x-mixed-replace; boundary=frame\r\n"
                    "Connection: close\r\n\r\n"
                    "--frame\r\n"
                    "Content-Type: image/png\r\n\r\n"_s);
                response.append(std::span<const uint8_t>(pngBytes, sizeof(pngBytes)));
                appendStr("\r\n--frame\r\nContent-Type: image/png\r\n\r\n"_s);
                co_await connection.awaitableSend(WTF::move(response));
                streamConnection = connection;
                co_return;
            }
            co_await connection.awaitableSend(HTTPResponse(main).serialize());
        }
    });

    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectMake(0, 0, 320, 500)]);
    RetainPtr delegate = adoptNS([TestNavigationDelegate new]);
    [webView setNavigationDelegate:delegate.get()];

    __block bool finished = false;
    delegate.get().didFinishNavigation = ^(WKWebView *, WKNavigation *) {
        finished = true;
    };

    [webView loadRequest:server.request()];
    EXPECT_TRUE(TestWebKitAPI::Util::runFor(&finished, 3_s));
    EXPECT_FALSE([webView isLoading]);
    EXPECT_WK_STREQ(@"complete", [webView stringByEvaluatingJavaScript:@"document.readyState"]);
    EXPECT_WK_STREQ(@"true", [webView stringByEvaluatingJavaScript:@"String(Boolean(window.__loaded))"]);
}

TEST(WebKit, ReusedInFlightXHRDoesNotBlockLoadEvent)
{
    static constexpr auto main =
        "<script>"
        "var x1 = new XMLHttpRequest();"
        "x1.open('GET', '/slow');"
        "x1.onreadystatechange = function() {"
        "  if (x1.readyState === 2) {"
        "    var x2 = new XMLHttpRequest();"
        "    x2.open('GET', '/slow');"
        "    x2.send();"
        "    window.__reused = true;"
        "  }"
        "};"
        "x1.send();"
        "</script>"
        "<img src='/gate.png'><body>OK</body>"_s;

    static constexpr uint8_t pngBytes[] = {
        0x89, 0x50, 0x4E, 0x47, 0x0D, 0x0A, 0x1A, 0x0A, 0x00, 0x00, 0x00, 0x0D,
        0x49, 0x48, 0x44, 0x52, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x01,
        0x08, 0x06, 0x00, 0x00, 0x00, 0x1F, 0x15, 0xC4, 0x89, 0x00, 0x00, 0x00,
        0x0A, 0x49, 0x44, 0x41, 0x54, 0x78, 0x9C, 0x63, 0x00, 0x01, 0x00, 0x00,
        0x05, 0x00, 0x01, 0x0D, 0x0A, 0x2D, 0xB4, 0x00, 0x00, 0x00, 0x00, 0x49,
        0x45, 0x4E, 0x44, 0xAE, 0x42, 0x60, 0x82
    };

    std::optional<Connection> slowConnection;
    std::optional<Connection> gateConnection;
    size_t slowRequests = 0;
    HTTPServer server(HTTPServer::UseCoroutines::Yes, [&](Connection connection) -> ConnectionTask {
        while (true) {
            auto request = co_await connection.awaitableReceiveHTTPRequest();
            auto path = HTTPServer::parsePath(request);
            if (path == "/slow"_s) {
                ++slowRequests;
                co_await connection.awaitableSend(
                    "HTTP/1.1 200 OK\r\n"
                    "Content-Type: text/plain\r\n"
                    "Cache-Control: max-age=60\r\n"
                    "Transfer-Encoding: chunked\r\n"
                    "Connection: close\r\n\r\n"
                    "5\r\nhello\r\n"_s);
                slowConnection = connection;
                co_return;
            }
            if (path == "/gate.png"_s) {
                gateConnection = connection;
                co_return;
            }
            co_await connection.awaitableSend(HTTPResponse(main).serialize());
        }
    });

    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectMake(0, 0, 320, 500)]);
    RetainPtr delegate = adoptNS([TestNavigationDelegate new]);
    [webView setNavigationDelegate:delegate.get()];

    __block bool finished = false;
    delegate.get().didFinishNavigation = ^(WKWebView *, WKNavigation *) {
        finished = true;
    };

    [webView loadRequest:server.request()];
    while (!gateConnection || ![[webView stringByEvaluatingJavaScript:@"String(Boolean(window.__reused))"] isEqualToString:@"true"])
        TestWebKitAPI::Util::spinRunLoop();

    // Now release the only load-blocking resource (/gate.png) while /slow is still streaming.
    Vector<uint8_t> pngResp;
    auto header = "HTTP/1.1 200 OK\r\nContent-Type: image/png\r\nContent-Length: 67\r\nConnection: close\r\n\r\n"_s;
    pngResp.append(header.span8());
    pngResp.append(std::span<const uint8_t>(pngBytes, sizeof(pngBytes)));
    gateConnection->send(WTF::move(pngResp));

    EXPECT_TRUE(TestWebKitAPI::Util::runFor(&finished, 3_s));
    EXPECT_EQ(slowRequests, 1u);
    EXPECT_WK_STREQ(@"complete", [webView stringByEvaluatingJavaScript:@"document.readyState"]);
}

} // namespace TestWebKitAPI
