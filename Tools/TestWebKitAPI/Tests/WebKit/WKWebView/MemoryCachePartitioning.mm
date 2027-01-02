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
#import <WebKit/WKWebsiteDataStorePrivate.h>
#import <WebKit/_WKUserStyleSheet.h>
#import <WebKit/_WKWebsiteDataStoreConfiguration.h>
#import <wtf/RetainPtr.h>
#import <wtf/text/MakeString.h>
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

TEST(MemoryCache, VaryLowercaseCookieInvalidatesCache)
{
    size_t fetchRequestCount = 0;
    size_t scriptRequestCount = 0;

    HTTPServer server(HTTPServer::UseCoroutines::Yes, [&](Connection connection) -> ConnectionTask {
        while (true) {
            auto request = co_await connection.awaitableReceiveHTTPRequest();
            auto path = HTTPServer::parsePath(request);
            if (path == "/index.html"_s) {
                co_await connection.awaitableSend(HTTPResponse({ { "Content-Type"_s, "text/html"_s }, { "Cache-Control"_s, "no-store"_s } }, "<!DOCTYPE html><body>vary test</body>"_s).serialize());
                continue;
            }
            if (path == "/data"_s) {
                ++fetchRequestCount;
                auto cookies = HTTPServer::parseCookies(request);
                co_await connection.awaitableSend(HTTPResponse({ { "Content-Type"_s, "text/plain"_s }, { "Cache-Control"_s, "max-age=3600"_s }, { "Vary"_s, "cookie"_s } }, cookies).serialize());
                continue;
            }
            if (path == "/script.js"_s) {
                ++scriptRequestCount;
                auto cookies = HTTPServer::parseCookies(request);
                co_await connection.awaitableSend(HTTPResponse({ { "Content-Type"_s, "text/javascript"_s }, { "Cache-Control"_s, "max-age=3600"_s }, { "Vary"_s, "cookie"_s } }, makeString("window.scriptCookie = '"_s, cookies, "';"_s)).serialize());
                continue;
            }
            co_await connection.awaitableSend(HTTPResponse(404).serialize());
        }
    });

    // Use a temporary persistent data store so NetworkCache (disk cache) is enabled.
    RetainPtr tempDir = [NSURL fileURLWithPath:[NSTemporaryDirectory() stringByAppendingPathComponent:NSUUID.UUID.UUIDString] isDirectory:YES];
    RetainPtr storeConfig = adoptNS([[_WKWebsiteDataStoreConfiguration alloc] initWithDirectory:tempDir.get()]);
    RetainPtr dataStore = adoptNS([[WKWebsiteDataStore alloc] _initWithConfiguration:storeConfig.get()]);
    RetainPtr configuration = adoptNS([WKWebViewConfiguration new]);
    [configuration setWebsiteDataStore:dataStore.get()];
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectMake(0, 0, 800, 600) configuration:configuration.get()]);

    [webView synchronouslyLoadRequest:server.request("/index.html"_s)];

    auto evalAsync = [&](NSString *script) -> RetainPtr<NSString> {
        __block bool done = false;
        __block RetainPtr<NSString> resultString;
        [webView callAsyncJavaScript:script arguments:nil inFrame:nil inContentWorld:WKContentWorld.pageWorld completionHandler:^(id result, NSError *error) {
            EXPECT_FALSE(error);
            if ([result isKindOfClass:NSString.class])
                resultString = result;
            done = true;
        }];
        Util::run(&done);
        return resultString;
    };

    // Exercise NetworkCache (disk cache) via fetch() with lowercase "Vary: cookie".
    [webView objectByEvaluatingJavaScript:@"document.cookie = 'v=1; path=/'; true"];
    EXPECT_WK_STREQ(evalAsync(@"return await (await fetch('/data')).text()").get(), "v=1");
    EXPECT_EQ(fetchRequestCount, 1u);

    // Same cookie should hit disk cache.
    EXPECT_WK_STREQ(evalAsync(@"return await (await fetch('/data')).text()").get(), "v=1");
    EXPECT_EQ(fetchRequestCount, 1u);

    // Changed cookie must bypass disk cache even though Vary header value is lowercase "cookie".
    [webView objectByEvaluatingJavaScript:@"document.cookie = 'v=2; path=/'; true"];
    EXPECT_WK_STREQ(evalAsync(@"return await (await fetch('/data')).text()").get(), "v=2");
    EXPECT_EQ(fetchRequestCount, 2u);

    // Exercise WebCore MemoryCache via CachedScript subresource loads.
    evalAsync(@"await new Promise(r => { const s = document.createElement('script'); s.src = '/script.js'; s.onload = r; s.onerror = r; document.head.appendChild(s); }); return 'ok';");
    EXPECT_WK_STREQ([webView objectByEvaluatingJavaScript:@"window.scriptCookie"], "v=2");
    EXPECT_EQ(scriptRequestCount, 1u);

    [webView objectByEvaluatingJavaScript:@"document.cookie = 'v=3; path=/'; true"];
    evalAsync(@"await new Promise(r => { const s = document.createElement('script'); s.src = '/script.js'; s.onload = r; s.onerror = r; document.head.appendChild(s); }); return 'ok';");
    EXPECT_WK_STREQ([webView objectByEvaluatingJavaScript:@"window.scriptCookie"], "v=3");
    EXPECT_EQ(scriptRequestCount, 2u);

    [[NSFileManager defaultManager] removeItemAtURL:tempDir.get() error:nil];
}

} // namespace TestWebKitAPI
