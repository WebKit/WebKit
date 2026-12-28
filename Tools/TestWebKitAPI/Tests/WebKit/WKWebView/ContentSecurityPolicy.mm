/*
 * Copyright (C) 2017-2021 Apple Inc. All rights reserved.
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
#import "Helpers/cocoa/TestNSBundleExtras.h"
#import "Helpers/cocoa/TestNavigationDelegate.h"
#import "Helpers/cocoa/TestWKWebView.h"
#import <WebKit/WKWebViewConfigurationPrivate.h>
#import <WebKit/WKWebViewPrivate.h>
#import <wtf/RetainPtr.h>
#import <wtf/text/MakeString.h>

TEST(WKWebView, SetOverrideContentSecurityPolicyWithEmptyStringForPageWithCSP)
{
    @autoreleasepool {
        RetainPtr<WKWebViewConfiguration> configuration = adoptNS([[WKWebViewConfiguration alloc] init]);
        [configuration _setOverrideContentSecurityPolicy:@""];

        RetainPtr<TestWKWebView> webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configuration.get()]);
        NSURLRequest *request = [NSURLRequest requestWithURL:[NSBundle.test_resourcesBundle URLForResource:@"page-with-csp" withExtension:@"html"]];
        [webView loadRequest:request];

        [webView waitForMessages:@[@"MainFrame: A", @"MainFrame: B", @"Subframe: A", @"Subframe: B"]];
    }
}

TEST(WKWebView, SetOverrideContentSecurityPolicyForPageWithCSP)
{
    @autoreleasepool {
        RetainPtr<WKWebViewConfiguration> configuration = adoptNS([[WKWebViewConfiguration alloc] init]);
        [configuration _setOverrideContentSecurityPolicy:@"script-src 'nonce-b'"];

        RetainPtr<TestWKWebView> webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configuration.get()]);
        NSURLRequest *request = [NSURLRequest requestWithURL:[NSBundle.test_resourcesBundle URLForResource:@"page-with-csp" withExtension:@"html"]];
        [webView loadRequest:request];

        [webView waitForMessages:@[@"MainFrame: B", @"Subframe: B"]];
    }
}

TEST(WKWebView, SetOverrideContentSecurityPolicyForPageWithoutCSP)
{
    @autoreleasepool {
        RetainPtr<WKWebViewConfiguration> configuration = adoptNS([[WKWebViewConfiguration alloc] init]);
        [configuration _setOverrideContentSecurityPolicy:@"script-src 'nonce-b'"];

        RetainPtr<TestWKWebView> webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configuration.get()]);
        NSURLRequest *request = [NSURLRequest requestWithURL:[NSBundle.test_resourcesBundle URLForResource:@"page-without-csp" withExtension:@"html"]];
        [webView loadRequest:request];

        [webView waitForMessages:@[@"MainFrame: B", @"Subframe: B"]];
    }
}

TEST(WKWebView, CheckViolationReportDocumentURIForFileProtocol)
{
    @autoreleasepool {
        RetainPtr configuration = adoptNS([[WKWebViewConfiguration alloc] init]);
        RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configuration.get()]);
        NSURLRequest *request = [NSURLRequest requestWithURL:[NSBundle.test_resourcesBundle URLForResource:@"csp-document-uri-report" withExtension:@"html"]];
        [webView loadRequest:request];

        [webView waitForMessage:@"document-uri: file"];
    }
}

TEST(WKWebView, CheckViolationReportDocumentURIForDataProtocol)
{
    @autoreleasepool {
        RetainPtr configuration = adoptNS([[WKWebViewConfiguration alloc] init]);
        RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configuration.get()]);
        NSString *path = [NSBundle.test_resourcesBundle pathForResource:@"csp-document-uri-report" ofType:@"html"];
        NSString* content = [NSString stringWithContentsOfFile:path encoding:NSUTF8StringEncoding error:NULL];

        NSURLRequest *loadRequest = [NSURLRequest requestWithURL:[NSURL URLWithString:@"data:text/html"]];
        NSData *data = [content dataUsingEncoding:NSUTF8StringEncoding];
        RetainPtr response = adoptNS([[NSURLResponse alloc] initWithURL:[NSURL URLWithString:@"data:text/html"] MIMEType:@"text/HTML" expectedContentLength:[data length] textEncodingName:@"UTF-8"]);

        [webView loadSimulatedRequest:loadRequest response:response.get() responseData:data];
        [webView waitForMessage:@"document-uri: data"];
    }
}

TEST(WKWebView, CheckViolationReportDocumentURIForAboutProtocol)
{
    @autoreleasepool {
        RetainPtr configuration = adoptNS([[WKWebViewConfiguration alloc] init]);
        RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configuration.get()]);
        NSString *path = [NSBundle.test_resourcesBundle pathForResource:@"csp-document-uri-report" ofType:@"html"];
        NSString* content = [NSString stringWithContentsOfFile:path encoding:NSUTF8StringEncoding error:NULL];

        [webView loadHTMLString:content baseURL:nil];
        [webView waitForMessage:@"document-uri: about"];
    }
}

TEST(ContentSecurityPolicy, InvalidRequireTrustedTypesFor)
{
    using namespace TestWebKitAPI;
    TestWebKitAPI::HTTPServer server({
        { "/"_s, { { { "content-security-policy"_s, "require-trusted-types-for 'script html'"_s } }, "hi"_s } }
    });
    RetainPtr webView = adoptNS([WKWebView new]);
    [webView loadRequest:server.request()];
    [webView _test_waitForDidFinishNavigation];
}

TEST(ContentSecurityPolicy, NetworkProcessCSPChecksStillEnforced)
{
    using namespace TestWebKitAPI;

    HTTPServer otherServer({
        { "/blocked"_s, { { { "Access-Control-Allow-Origin"_s, "*"_s } }, "secret"_s } },
        { "/blocked-import.js"_s, { { { "Content-Type"_s, "text/javascript"_s } }, "self.imported = true;"_s } },
    });

    auto blockedURL = makeString(otherServer.origin(), "/blocked"_s);
    auto blockedImportURL = makeString(otherServer.origin(), "/blocked-import.js"_s);
    auto workerBody = makeString("try { importScripts('"_s, blockedImportURL, "'); postMessage('allowed'); } catch (e) { postMessage('blocked'); }"_s);

    HTTPServer server({
        { "/"_s, { {
            { "Content-Type"_s, "text/html"_s },
            { "Content-Security-Policy"_s, "default-src 'self'; connect-src 'self'; script-src 'self'; worker-src 'self'"_s },
        }, "<!DOCTYPE html><body>csp</body>"_s } },
        { "/redirect-to-blocked"_s, { 302, { { "Location"_s, blockedURL } } } },
        { "/worker.js"_s, { {
            { "Content-Type"_s, "text/javascript"_s },
            { "Content-Security-Policy"_s, "script-src 'self'"_s },
        }, workerBody } },
    });

    RetainPtr configuration = adoptNS([WKWebViewConfiguration new]);
    [configuration setWebsiteDataStore:[WKWebsiteDataStore nonPersistentDataStore]];
    RetainPtr webView = adoptNS([[TestWKWebView alloc] initWithFrame:NSMakeRect(0, 0, 800, 600) configuration:configuration.get()]);
    [webView synchronouslyLoadRequest:server.request("/"_s)];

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

    // Redirected fetch to cross-origin URL must still be blocked by connect-src in NetworkProcess.
    EXPECT_WK_STREQ(evalAsync(@"return await fetch('/redirect-to-blocked').then(() => 'allowed').catch(() => 'blocked')").get(), "blocked");

    // importScripts() inside a worker must still be blocked by script-src in NetworkProcess.
    EXPECT_WK_STREQ(evalAsync(@"return await new Promise(resolve => { const w = new Worker('/worker.js'); w.onmessage = e => resolve(e.data); w.onerror = () => resolve('error'); })").get(), "blocked");
}
