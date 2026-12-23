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
#import "Helpers/Test.h"
#import "Helpers/cocoa/TestNavigationDelegate.h"
#import "Helpers/cocoa/TestWKWebView.h"
#import <WebKit/WKContentWorldPrivate.h>
#import <WebKit/WKJSHandle.h>
#import <WebKit/WKPreferencesPrivate.h>
#import <WebKit/WKProcessPoolPrivate.h>
#import <WebKit/WKWebViewPrivateForTesting.h>
#import <WebKit/WKWebpagePreferencesPrivate.h>
#import <WebKit/_WKContentWorldConfiguration.h>
#import <WebKit/_WKFeature.h>

namespace TestWebKitAPI {

TEST(JSHandle, Equality)
{
    RetainPtr worldConfiguration = adoptNS([_WKContentWorldConfiguration new]);
    worldConfiguration.get().jsHandleCreationEnabled = YES;
    RetainPtr world = [WKContentWorld _worldWithConfiguration:worldConfiguration.get()];

    RetainPtr webView = adoptNS([TestWKWebView new]);
    EXPECT_FALSE([[webView objectByEvaluatingJavaScript:@"let a = {'key':'value'}; let b = window.webkit.createJSHandle(a); let c = window.webkit.createJSHandle(a); b === c" inFrame:nil inContentWorld:world.get()] boolValue]);

    WKJSHandle *b = [webView objectByEvaluatingJavaScript:@"b" inFrame:nil inContentWorld:world.get()];
    WKJSHandle *c = [webView objectByEvaluatingJavaScript:@"c" inFrame:nil inContentWorld:world.get()];
    WKJSHandle *d = [webView objectByEvaluatingJavaScript:@"let d = {}; window.webkit.createJSHandle(d)" inFrame:nil inContentWorld:world.get()];
    EXPECT_TRUE([b isKindOfClass:WKJSHandle.class]);
    EXPECT_TRUE([c isKindOfClass:WKJSHandle.class]);
    EXPECT_TRUE([d isKindOfClass:WKJSHandle.class]);
    EXPECT_NE(b, c);
    EXPECT_NE(b, d);
    EXPECT_NE(c, d);
    EXPECT_TRUE([b isEqual:c]);
    EXPECT_FALSE([b isEqual:d]);

    NSMutableArray<WKJSHandle *> *array = [NSMutableArray arrayWithCapacity:2];
    [array addObject:b];
    [array addObject:d];
    [array addObject:c];
    EXPECT_EQ(array.count, 3u);
    [array removeObject:b];
    EXPECT_EQ(array.count, 1u);

    NSSet<WKJSHandle *> *set = [NSSet setWithObjects:b, c, d, nil];
    EXPECT_EQ(set.count, 2u);

    NSDictionary<NSString *, WKJSHandle *> *dictionary = @{
        @"b" : b,
        @"c" : c,
        @"d" : d
    };
    EXPECT_EQ(dictionary[@"b"], b);
    EXPECT_EQ(dictionary[@"c"], c);
    EXPECT_EQ(dictionary[@"d"], d);
    EXPECT_EQ(dictionary.count, 3u);

    EXPECT_WK_STREQ([webView objectByCallingAsyncFunction:@"return b.key" withArguments:@{ @"b" : b } inFrame:nil inContentWorld:world.get()], "value");

    worldConfiguration.get().name = @"otherworldly";
    RetainPtr otherWorld = [WKContentWorld _worldWithConfiguration:worldConfiguration.get()];
    EXPECT_NE(world.get(), otherWorld.get());
    EXPECT_TRUE([[webView objectByCallingAsyncFunction:@"return b === undefined" withArguments:@{ @"b" : b } inFrame:nil inContentWorld:otherWorld.get()] boolValue]);
}

TEST(JSHandle, WebpagePreferences)
{
    HTTPServer server({
        { "/example"_s, { "<iframe src='https://webkit.org/webkit'></iframe>"_s } },
        { "/webkit"_s, { "hi"_s } },
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectZero configuration:server.httpsProxyConfiguration()]);
    RetainPtr navigationDelegate = adoptNS([TestNavigationDelegate new]);
    [navigationDelegate allowAnyTLSCertificate];
    webView.get().navigationDelegate = navigationDelegate.get();

    __block bool allow = false;
    navigationDelegate.get().decidePolicyForNavigationActionWithPreferences = ^(WKNavigationAction *, WKWebpagePreferences *preferences, void (^completionHandler)(WKNavigationActionPolicy, WKWebpagePreferences *)) {
        preferences._allowsJSHandleCreationInPageWorld = allow;
        completionHandler(WKNavigationActionPolicyAllow, preferences);
    };

    NSURLRequest *request = [NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]];
    NSString *checkClass = @"window.WebKitJSHandle === undefined";
    NSString *checkWindowWebKit = @"window.webkit === undefined || window.webkit.createJSHandle === undefined";

    [webView loadRequest:request];
    [navigationDelegate waitForDidFinishNavigation];
    EXPECT_TRUE([[webView objectByEvaluatingJavaScript:checkClass] boolValue]);
    EXPECT_TRUE([[webView objectByEvaluatingJavaScript:checkWindowWebKit] boolValue]);

    allow = true;
    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.org/example"]]];
    [navigationDelegate waitForDidFinishNavigation];
    EXPECT_FALSE([[webView objectByEvaluatingJavaScript:checkClass] boolValue]);
    EXPECT_FALSE([[webView objectByEvaluatingJavaScript:checkWindowWebKit] boolValue]);
    EXPECT_EQ([[webView objectByEvaluatingJavaScript:@"window.webkit.createJSHandle(()=>{})"] world], WKContentWorld.pageWorld);

    allow = false;
    [webView loadRequest:request];
    [navigationDelegate waitForDidFinishNavigation];
    EXPECT_TRUE([[webView objectByEvaluatingJavaScript:checkClass] boolValue]);
    EXPECT_TRUE([[webView objectByEvaluatingJavaScript:checkWindowWebKit] boolValue]);

    allow = true;
    [webView loadRequest:request];
    [navigationDelegate waitForDidFinishNavigation];
    EXPECT_FALSE([[webView objectByEvaluatingJavaScript:checkClass] boolValue]);
    EXPECT_FALSE([[webView objectByEvaluatingJavaScript:checkWindowWebKit] boolValue]);
}

TEST(JSHandle, Reuse)
{
    RetainPtr worldConfiguration = adoptNS([_WKContentWorldConfiguration new]);
    worldConfiguration.get().jsHandleCreationEnabled = YES;
    RetainPtr world = [WKContentWorld _worldWithConfiguration:worldConfiguration.get()];

    RetainPtr webView = adoptNS([TestWKWebView new]);
    @autoreleasepool {
        [webView objectByEvaluatingJavaScript:@"let f = window.webkit.createJSHandle(()=>{ return 42; }); f" inFrame:nil inContentWorld:world.get()];
    }
    WKJSHandle *fun = [webView objectByEvaluatingJavaScript:@"f" inFrame:nil inContentWorld:world.get()];
    EXPECT_TRUE([[webView objectByCallingAsyncFunction:@"return fun()" withArguments:@{ @"fun":fun } inFrame:nil inContentWorld:world.get()] isEqual:@42]);
}

TEST(JSHandle, SourceFrameAfterWebViewClosed)
{
    HTTPServer server({
        { "/example"_s, { "<iframe src='https://webkit.org/webkit'></iframe>"_s } },
        { "/webkit"_s, { "hi"_s } },
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr worldConfiguration = adoptNS([_WKContentWorldConfiguration new]);
    worldConfiguration.get().jsHandleCreationEnabled = YES;
    RetainPtr world = [WKContentWorld _worldWithConfiguration:worldConfiguration.get()];

    RetainPtr<WKJSHandle> mainFrameHandle;
    RetainPtr<WKJSHandle> childFrameHandle;
    @autoreleasepool {
        RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectZero configuration:server.httpsProxyConfiguration()]);
        RetainPtr navigationDelegate = adoptNS([TestNavigationDelegate new]);
        [navigationDelegate allowAnyTLSCertificate];
        webView.get().navigationDelegate = navigationDelegate.get();
        [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/example"]]];
        [navigationDelegate waitForDidFinishNavigation];

        RetainPtr childFrame = [webView firstChildFrame];
        mainFrameHandle = [webView objectByEvaluatingJavaScript:@"window.webkit.createJSHandle({})" inFrame:nil inContentWorld:world.get()];
        childFrameHandle = [webView objectByEvaluatingJavaScript:@"window.webkit.createJSHandle({})" inFrame:childFrame.get() inContentWorld:world.get()];
        EXPECT_TRUE([mainFrameHandle isKindOfClass:WKJSHandle.class]);
        EXPECT_TRUE([childFrameHandle isKindOfClass:WKJSHandle.class]);

        [webView _close];
    }

    EXPECT_TRUE(mainFrameHandle.get().sourceFrame.isMainFrame);
    EXPECT_WK_STREQ(mainFrameHandle.get().sourceFrame.request.URL.host, "example.com");
    EXPECT_FALSE(childFrameHandle.get().sourceFrame.isMainFrame);
    EXPECT_WK_STREQ(childFrameHandle.get().sourceFrame.request.URL.host, "webkit.org");
}

TEST(JSHandle, HandleDoesNotKeepDocumentAliveAfterNavigation)
{
    HTTPServer server({
        { "/page1"_s, { "<div id=mydiv></div>"_s } },
        { "/page2"_s, { "<p>after navigation</p>"_s } },
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr configuration = server.httpsProxyConfiguration();
    [configuration.get().preferences _setUsesPageCache:NO];

    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectZero configuration:configuration.get()]);
    RetainPtr navigationDelegate = adoptNS([TestNavigationDelegate new]);
    [navigationDelegate allowAnyTLSCertificate];
    webView.get().navigationDelegate = navigationDelegate.get();

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/page1"]]];
    [navigationDelegate waitForDidFinishNavigation];

    auto liveDocumentsCount = [&] {
        __block NSUInteger count = 0;
        __block bool done = false;
        [webView _numberOfLiveDocumentsForTesting:^(NSUInteger value) {
            count = value;
            done = true;
        }];
        Util::run(&done);
        return count;
    };

    // Collect documents that are already unreachable (e.g. the initial empty document) so that the baseline only counts live ones.
    [webView.get().configuration.processPool _garbageCollectJavaScriptObjectsForTesting];
    auto baselineDocuments = liveDocumentsCount();

    RetainPtr worldConfiguration = adoptNS([_WKContentWorldConfiguration new]);
    worldConfiguration.get().jsHandleCreationEnabled = YES;
    RetainPtr world = [WKContentWorld _worldWithConfiguration:worldConfiguration.get()];

    RetainPtr<WKJSHandle> divHandle = [webView objectByEvaluatingJavaScript:@"window.webkit.createJSHandle(mydiv)" inFrame:nil inContentWorld:world.get()];
    EXPECT_TRUE([divHandle isKindOfClass:WKJSHandle.class]);

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/page2"]]];
    [navigationDelegate waitForDidFinishNavigation];
    [webView.get().configuration.processPool _garbageCollectJavaScriptObjectsForTesting];

    EXPECT_EQ(baselineDocuments, liveDocumentsCount());
}

TEST(JSHandle, StaleHandleDoesNotAliasNewObject)
{
    HTTPServer server({
        { "/page1"_s, { "<p>before navigation</p>"_s } },
        { "/page2"_s, { "<p>after navigation</p>"_s } },
    }, HTTPServer::Protocol::HttpsProxy);

    RetainPtr configuration = server.httpsProxyConfiguration();
    [configuration.get().preferences _setUsesPageCache:NO];

    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectZero configuration:configuration.get()]);
    RetainPtr navigationDelegate = adoptNS([TestNavigationDelegate new]);
    [navigationDelegate allowAnyTLSCertificate];
    webView.get().navigationDelegate = navigationDelegate.get();

    RetainPtr worldConfiguration = adoptNS([_WKContentWorldConfiguration new]);
    worldConfiguration.get().jsHandleCreationEnabled = YES;
    RetainPtr world = [WKContentWorld _worldWithConfiguration:worldConfiguration.get()];

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/page1"]]];
    [navigationDelegate waitForDidFinishNavigation];

    RetainPtr<WKJSHandle> staleHandle = [webView objectByEvaluatingJavaScript:@"window.webkit.createJSHandle({})" inFrame:nil inContentWorld:world.get()];
    EXPECT_TRUE([staleHandle isKindOfClass:WKJSHandle.class]);

    [webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://example.com/page2"]]];
    [navigationDelegate waitForDidFinishNavigation];
    [webView.get().configuration.processPool _garbageCollectJavaScriptObjectsForTesting];

    RetainPtr<NSArray> newHandles = [webView objectByEvaluatingJavaScript:@"Array.from({ length: 256 }, (_, i) => window.webkit.createJSHandle({ i }))" inFrame:nil inContentWorld:world.get()];
    EXPECT_EQ([newHandles count], 256u);

    for (WKJSHandle *newHandle in newHandles.get())
        EXPECT_FALSE([staleHandle isEqual:newHandle]);

    EXPECT_TRUE([[webView objectByCallingAsyncFunction:@"return stale === undefined" withArguments:@{ @"stale" : staleHandle.get() } inFrame:nil inContentWorld:world.get()] boolValue]);

    staleHandle = nil;
    [webView.get().configuration.processPool _garbageCollectJavaScriptObjectsForTesting];
    [webView objectByEvaluatingJavaScript:@"1" inFrame:nil inContentWorld:world.get()];

    NSUInteger index = 0;
    for (WKJSHandle *newHandle in newHandles.get()) {
        EXPECT_TRUE([[webView objectByCallingAsyncFunction:@"return h.i" withArguments:@{ @"h" : newHandle } inFrame:nil inContentWorld:world.get()] isEqual:@(index)]);
        ++index;
    }
}

}
