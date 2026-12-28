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

#import "Helpers/PlatformUtilities.h"
#import "Helpers/Test.h"
#import "Helpers/cocoa/HTTPServer.h"
#import "Helpers/cocoa/TestNavigationDelegate.h"
#import "Helpers/cocoa/TestWKWebView.h"
#import <WebKit/WKPreferencesPrivate.h>
#import <WebKit/WKUserContentControllerPrivate.h>
#import <WebKit/_WKUserStyleSheet.h>
#import <wtf/RetainPtr.h>
#import <wtf/darwin/DispatchExtras.h>
#import <wtf/text/WTFString.h>

namespace TestWebKitAPI {

TEST(MemoryCache, FontFromUserStyleSheetKeepsCachePartition)
{
    HTTPServer server({
        { "/first.html"_s, { "<!DOCTYPE html><body>hello</body>"_s } },
        { "/second.html"_s, { "<!DOCTYPE html><body>hello</body>"_s } },
        { "/font.ttf"_s, { 404, { }, "no font here"_s } },
    });

    RetainPtr configuration = adoptNS([WKWebViewConfiguration new]);

    [[configuration preferences] _setStorageBlockingPolicy:_WKStorageBlockingPolicyBlockThirdParty];

    RetainPtr styleSheetSource = [NSString stringWithFormat:@"@font-face { font-family: TestFont; src: url(\"%@/font.ttf\"); } body { font-family: TestFont; }", server.origin().createNSString().get()];
    RetainPtr styleSheet = adoptNS([[_WKUserStyleSheet alloc] initWithSource:styleSheetSource.get() forMainFrameOnly:YES]);
    [[configuration userContentController] _addUserStyleSheet:styleSheet.get()];

    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectMake(0, 0, 800, 600) configuration:configuration.get() addToWindow:YES]);

    __block bool navigationFinished = false;
    RetainPtr delegate = adoptNS([TestNavigationDelegate new]);
    delegate.get().didFinishNavigation = ^(WKWebView *, WKNavigation *) {
        navigationFinished = true;
    };
    [webView setNavigationDelegate:delegate.get()];

    auto loadAndWait = ^(NSURLRequest *request) {
        navigationFinished = false;
        [webView loadRequest:request];
        Util::run(&navigationFinished);
    };

    loadAndWait(server.request("/first.html"_s));
    EXPECT_TRUE(Util::waitFor([&] {
        return server.totalRequests() == 2;
    }));

    loadAndWait(server.request("/second.html"_s));
    Util::waitFor([&] {
        return server.totalRequests() == 4;
    });
}

TEST(MemoryCache, LazyImageUsesPartitionedCachedImage)
{
    RetainPtr imageData = [NSData dataWithContentsOfURL:[NSBundle.test_resourcesBundle URLForResource:@"icon" withExtension:@"png"]];
    HTTPServer server({
        { "/index.html"_s, { "<!DOCTYPE html><body><img id='eager' src='image.png' onload='window.eagerLoaded = true'><div style='height: 5000px'></div></body>"_s } },
        { "/image.png"_s, { { { "Content-Type"_s, "image/png"_s }, { "Cache-Control"_s, "no-store"_s } }, imageData.get() } },
    });

    RetainPtr configuration = adoptNS([WKWebViewConfiguration new]);
    [[configuration preferences] _setStorageBlockingPolicy:_WKStorageBlockingPolicyBlockThirdParty];
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectMake(0, 0, 800, 600) configuration:configuration.get() addToWindow:YES]);

    [webView synchronouslyLoadRequest:server.request("/index.html"_s)];
    EXPECT_TRUE(Util::waitFor([&] {
        return [[webView objectByEvaluatingJavaScript:@"!!window.eagerLoaded"] boolValue];
    }));
    EXPECT_EQ(server.totalRequests(), 2u);

    [webView objectByEvaluatingJavaScript:@"let lazy = document.createElement('img'); lazy.id = 'lazy'; lazy.loading = 'lazy'; lazy.onload = () => window.lazyLoaded = true; lazy.src = 'image.png'; document.body.appendChild(lazy); true"];
    EXPECT_TRUE(Util::waitFor([&] {
        return [[webView objectByEvaluatingJavaScript:@"!!window.lazyLoaded"] boolValue];
    }));
    EXPECT_EQ([[webView objectByEvaluatingJavaScript:@"document.getElementById('lazy').naturalWidth"] intValue], [[webView objectByEvaluatingJavaScript:@"document.getElementById('eager').naturalWidth"] intValue]);

    [webView objectByEvaluatingJavaScript:@"let secondEager = document.createElement('img'); secondEager.onload = () => window.secondEagerLoaded = true; secondEager.src = 'image.png'; document.body.prepend(secondEager); true"];
    EXPECT_TRUE(Util::waitFor([&] {
        return [[webView objectByEvaluatingJavaScript:@"!!window.secondEagerLoaded"] boolValue];
    }));
    EXPECT_EQ(server.totalRequests(), 2u);
}

TEST(MemoryCache, PreloadStylesheetWithIntegrityDownloadsOnce)
{
    constexpr auto cssBody = "body { color: rgb(1, 2, 3); }"_s;
    constexpr auto htmlBody = "<!DOCTYPE html><head><script src='/slow.js'></script><link rel='stylesheet' href='/style.css' integrity='sha256-ejiE9OnAFff74Dn7oq2G3hxQfAnn/ZhxieW+ZoBogbo='></head><body>ok</body>"_s;

    size_t styleRequestCount = 0;
    std::optional<Connection> pendingSlowScriptConnection;
    std::optional<Connection> pendingFirstStyleConnection;

    auto sendCSS = [&](Connection connection) {
        connection.send(HTTPResponse({ { "Content-Type"_s, "text/css"_s }, { "Cache-Control"_s, "no-store"_s }, { "Connection"_s, "close"_s } }, cssBody).serialize());
    };
    auto sendSlowJS = [&](Connection connection) {
        connection.send(HTTPResponse({ { "Content-Type"_s, "text/javascript"_s }, { "Cache-Control"_s, "no-store"_s }, { "Connection"_s, "close"_s } }, "window.slowLoaded = true;"_s).serialize());
    };

    HTTPServer server([&](Connection connection) {
        connection.receiveHTTPRequest([&, connection](Vector<char>&& request) mutable {
            auto path = HTTPServer::parsePath(request);
            if (path == "/index.html"_s) {
                connection.send(HTTPResponse({ { "Content-Type"_s, "text/html"_s }, { "Cache-Control"_s, "no-store"_s }, { "Connection"_s, "close"_s } }, htmlBody).serialize());
                return;
            }
            if (path == "/slow.js"_s) {
                if (styleRequestCount > 0)
                    sendSlowJS(connection);
                else
                    pendingSlowScriptConnection = connection;
                return;
            }
            if (path == "/style.css"_s) {
                ++styleRequestCount;
                if (styleRequestCount == 1) {
                    // Keep the preload request in-flight while unblocking the parser-blocking script
                    // so HTMLLinkElement hits CachedResourceLoader::determineRevalidationPolicy while
                    // the preloaded resource is still loading.
                    pendingFirstStyleConnection = connection;
                    if (auto slowConnection = std::exchange(pendingSlowScriptConnection, std::nullopt))
                        sendSlowJS(*slowConnection);
                    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 150 * NSEC_PER_MSEC), mainDispatchQueueSingleton(), ^{
                        if (auto firstStyle = std::exchange(pendingFirstStyleConnection, std::nullopt))
                            sendCSS(*firstStyle);
                    });
                } else {
                    if (auto firstStyle = std::exchange(pendingFirstStyleConnection, std::nullopt))
                        sendCSS(*firstStyle);
                    sendCSS(connection);
                }
                return;
            }
            connection.send(HTTPResponse(404, { { "Connection"_s, "close"_s } }).serialize());
        });
    });

    RetainPtr configuration = adoptNS([WKWebViewConfiguration new]);
    [configuration setWebsiteDataStore:[WKWebsiteDataStore nonPersistentDataStore]];
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectMake(0, 0, 800, 600) configuration:configuration.get()]);

    [webView synchronouslyLoadRequest:server.request("/index.html"_s)];
    EXPECT_TRUE([[webView objectByEvaluatingJavaScript:@"!!window.slowLoaded"] boolValue]);
    EXPECT_WK_STREQ([webView objectByEvaluatingJavaScript:@"getComputedStyle(document.body).color"], "rgb(1, 2, 3)");
    EXPECT_EQ(styleRequestCount, 1u);
}

} // namespace TestWebKitAPI
