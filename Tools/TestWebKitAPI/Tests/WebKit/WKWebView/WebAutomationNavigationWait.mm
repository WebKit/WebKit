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

#if ENABLE(REMOTE_INSPECTOR)

#import "Helpers/PlatformUtilities.h"
#import "Helpers/Test.h"
#import "Helpers/cocoa/SiteIsolationTestUtilities.h"
#import "Helpers/cocoa/TestNavigationDelegate.h"
#import "Helpers/cocoa/TestWKWebView.h"
#import "TestURLSchemeHandler.h"
#import <WebKit/WKProcessPoolPrivate.h>
#import <WebKit/WKWebViewConfigurationPrivate.h>
#import <WebKit/WKWebViewPrivate.h>
#import <WebKit/_WKAutomationSession.h>
#import <WebKit/_WKAutomationSessionConfiguration.h>
#import <WebKit/_WKAutomationSessionPrivateForTesting.h>
#import <wtf/BlockPtr.h>
#import <wtf/RetainPtr.h>

namespace TestWebKitAPI {

// Automation.waitForNavigationToComplete for navigations that the page started, before the page counts as loading.
class WebAutomationNavigationWait : public testing::Test {
public:
    void SetUp() override
    {
        RetainPtr sessionConfiguration = adoptNS([_WKAutomationSessionConfiguration new]);
        m_session = adoptNS([[_WKAutomationSession alloc] initWithConfiguration:sessionConfiguration.get()]);
        [m_session setSessionIdentifier:@"NavigationWaitTest"];

        m_processPool = adoptNS([WKProcessPool new]);
        [m_processPool _setAutomationSession:m_session.get()];

        RetainPtr schemeHandler = adoptNS([TestURLSchemeHandler new]);
        [schemeHandler setStartURLSchemeTaskHandler:^(WKWebView *, id<WKURLSchemeTask> task) {
            NSString *html = @"<a href='/second'>second</a> <a href='#fragment'>fragment</a>";
            if ([task.request.URL.path isEqualToString:@"/second"])
                html = @"<p>second</p>";
            else if ([task.request.URL.path isEqualToString:@"/with-frame"])
                html = @"<iframe src='/frame'></iframe>";
            else if ([task.request.URL.path isEqualToString:@"/frame"])
                html = @"<a href='/second'>second</a>";
            [task didReceiveResponse:adoptNS([[NSURLResponse alloc] initWithURL:task.request.URL MIMEType:@"text/html" expectedContentLength:html.length textEncodingName:nil]).get()];
            [task didReceiveData:[html dataUsingEncoding:NSUTF8StringEncoding]];
            [task didFinish];
        }];

        RetainPtr configuration = adoptNS([WKWebViewConfiguration new]);
        [configuration setProcessPool:m_processPool.get()];
        [configuration _setControlledByAutomation:YES];
        [configuration setURLSchemeHandler:schemeHandler.get() forURLScheme:@"testing"];
        if (usesSiteIsolation())
            enableSiteIsolation(configuration.get());

        m_webView = adoptNS([[TestWKWebView alloc] initWithFrame:CGRectMake(0, 0, 800, 600) configuration:configuration.get()]);
        m_navigationDelegate = adoptNS([TestNavigationDelegate new]);
        [m_webView setNavigationDelegate:m_navigationDelegate.get()];
        [m_webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"testing://webkit.org/first"]]];
        [m_navigationDelegate waitForDidFinishNavigation];

        m_handle = [m_session _registerWebViewForTesting:m_webView.get()];
        ASSERT_NOT_NULL(m_handle.get());

        __block auto* test = this;
        m_navigationDelegate.get().didFinishNavigation = ^(WKWebView *, WKNavigation *) {
            test->m_didFinishNavigation = true;
        };
        m_navigationDelegate.get().didSameDocumentNavigation = ^(WKWebView *, WKNavigation *) {
            test->m_didSameDocumentNavigation = true;
        };
    }

    virtual bool usesSiteIsolation() const { return false; }

    void TearDown() override
    {
        [m_session _setMessageToFrontendHandlerForTesting:nil];
        [m_processPool _setAutomationSession:nil];
    }

    void sendWaitForNavigation(NSString *frameHandle = nil)
    {
        m_waitReply = nil;
        __block auto* test = this;
        [m_session _setMessageToFrontendHandlerForTesting:^(NSString *message) {
            if ([message containsString:@"\"id\":1"])
                test->m_waitReply = message;
        }];
        NSString *frameParameter = frameHandle ? [NSString stringWithFormat:@",\"frameHandle\":\"%@\"", frameHandle] : @"";
        [m_session _dispatchMessageFromRemoteForTesting:[NSString stringWithFormat:
            @"{\"id\":1,\"method\":\"Automation.waitForNavigationToComplete\",\"params\":{\"browsingContextHandle\":\"%@\",\"pageLoadStrategy\":\"Normal\"%@}}", m_handle.get(), frameParameter]];
    }

    RetainPtr<NSString> firstChildFrameHandle()
    {
        m_resolveReply = nil;
        __block auto* test = this;
        [m_session _setMessageToFrontendHandlerForTesting:^(NSString *message) {
            if ([message containsString:@"\"id\":2"])
                test->m_resolveReply = message;
        }];
        [m_session _dispatchMessageFromRemoteForTesting:[NSString stringWithFormat:
            @"{\"id\":2,\"method\":\"Automation.resolveChildFrameHandle\",\"params\":{\"browsingContextHandle\":\"%@\",\"ordinal\":0}}", m_handle.get()]];
        EXPECT_TRUE(Util::waitFor([&] {
            return !!m_resolveReply;
        }));
        NSDictionary *json = [NSJSONSerialization JSONObjectWithData:[m_resolveReply dataUsingEncoding:NSUTF8StringEncoding] options:0 error:nil];
        return json[@"result"][@"result"];
    }

    void loadPage(NSString *path)
    {
        m_didFinishNavigation = false;
        [m_webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:[@"testing://webkit.org" stringByAppendingString:path]]]];
        EXPECT_TRUE(Util::waitFor([&] {
            return m_didFinishNavigation;
        }));
        m_didFinishNavigation = false;
    }

    // Gives the first iframe a history entry to go back from.
    void navigateFrameToSecond()
    {
        [m_webView evaluateJavaScript:@"document.querySelector('iframe').contentWindow.location.href = '/second'" completionHandler:nil];
        EXPECT_TRUE(Util::waitFor([&] {
            return [[m_webView stringByEvaluatingJavaScript:@"(frameDocument => `${frameDocument.location.pathname} ${frameDocument.readyState}`)(document.querySelector('iframe').contentDocument)"] isEqualToString:@"/second complete"];
        }));
    }

    void holdNextDecision()
    {
        __block auto* test = this;
        m_navigationDelegate.get().decidePolicyForNavigationAction = ^(WKNavigationAction *, void (^decisionHandler)(WKNavigationActionPolicy)) {
            test->m_heldDecision = makeBlockPtr(decisionHandler);
        };
    }

    void clickLink(NSString *selector)
    {
        [m_webView evaluateJavaScript:[NSString stringWithFormat:@"document.querySelector(\"%@\").click()", selector] completionHandler:nil];
    }

    // The busy task keeps the navigation that `script` requests queued until after the wait arrives.
    void runScriptAndWaitForNavigation(NSString *script, NSString *frameHandle = nil)
    {
        __block auto* test = this;
        m_didStartPolicyCheck = false;
        m_navigationDelegate.get().decidePolicyForNavigationAction = ^(WKNavigationAction *, void (^decisionHandler)(WKNavigationActionPolicy)) {
            test->m_didStartPolicyCheck = true;
            decisionHandler(WKNavigationActionPolicyAllow);
        };
        RetainPtr retainedFrameHandle = frameHandle;
        NSString *busyTask = @"setTimeout(() => { const end = performance.now() + 500; while (performance.now() < end) { } }, 0);";
        [m_webView evaluateJavaScript:[busyTask stringByAppendingString:script] completionHandler:^(id, NSError *) {
            EXPECT_FALSE(test->m_didStartPolicyCheck);
            test->sendWaitForNavigation(retainedFrameHandle.get());
        }];
        ASSERT_TRUE(Util::waitFor([&] {
            return !!m_waitReply;
        }));
        EXPECT_FALSE([m_waitReply containsString:@"\"error\""]) << [m_waitReply UTF8String];
    }

    RetainPtr<_WKAutomationSession> m_session;
    RetainPtr<WKProcessPool> m_processPool;
    RetainPtr<TestWKWebView> m_webView;
    RetainPtr<TestNavigationDelegate> m_navigationDelegate;
    RetainPtr<NSString> m_handle;
    RetainPtr<NSString> m_waitReply;
    RetainPtr<NSString> m_resolveReply;
    BlockPtr<void(WKNavigationActionPolicy)> m_heldDecision;
    bool m_didFinishNavigation { false };
    bool m_didSameDocumentNavigation { false };
    bool m_didStartPolicyCheck { false };
};

TEST_F(WebAutomationNavigationWait, WaitsForNavigationDuringPolicyCheck)
{
    holdNextDecision();
    clickLink(@"a[href='/second']");
    ASSERT_TRUE(Util::waitFor([&] {
        return !!m_heldDecision;
    }));

    sendWaitForNavigation();
    Util::runFor(0.2_s);
    EXPECT_NULL(m_waitReply.get());

    m_heldDecision(WKNavigationActionPolicyAllow);
    ASSERT_TRUE(Util::waitFor([&] {
        return !!m_waitReply;
    }));
    EXPECT_FALSE([m_waitReply containsString:@"\"error\""]) << [m_waitReply UTF8String];
    EXPECT_TRUE(m_didFinishNavigation);
    EXPECT_WK_STREQ("/second", [m_webView URL].path);
}

TEST_F(WebAutomationNavigationWait, WaitsForChildFrameNavigationDuringPolicyCheck)
{
    loadPage(@"/with-frame");
    RetainPtr frameHandle = firstChildFrameHandle();
    ASSERT_NOT_NULL(frameHandle.get());

    holdNextDecision();
    [m_webView evaluateJavaScript:@"document.querySelector('iframe').contentDocument.querySelector('a').click()" completionHandler:nil];
    ASSERT_TRUE(Util::waitFor([&] {
        return !!m_heldDecision;
    }));

    sendWaitForNavigation(frameHandle.get());
    Util::runFor(0.2_s);
    EXPECT_NULL(m_waitReply.get());

    m_heldDecision(WKNavigationActionPolicyAllow);
    ASSERT_TRUE(Util::waitFor([&] {
        return !!m_waitReply;
    }));
    EXPECT_FALSE([m_waitReply containsString:@"\"error\""]) << [m_waitReply UTF8String];
    EXPECT_WK_STREQ("/second complete", [m_webView stringByEvaluatingJavaScript:@"(frameDocument => `${frameDocument.location.pathname} ${frameDocument.readyState}`)(document.querySelector('iframe').contentDocument)"]);
}

// HTML queues a form submission and a history traversal before they start, so whether WebDriver waits for one that
// is still queued is up to the implementation, and WPT doesn't test it.
TEST_F(WebAutomationNavigationWait, WaitsForQueuedFormSubmission)
{
    runScriptAndWaitForNavigation(@"const form = document.createElement('form'); form.action = '/second'; document.body.append(form); form.submit()");
    EXPECT_TRUE(m_didFinishNavigation);
    EXPECT_WK_STREQ("/second", [m_webView URL].path);
}

TEST_F(WebAutomationNavigationWait, WaitsForHistoryTraversalFromScript)
{
    loadPage(@"/second");
    runScriptAndWaitForNavigation(@"history.back()");
    EXPECT_TRUE(m_didFinishNavigation);
    EXPECT_WK_STREQ("/first", [m_webView URL].path);
}

// With Site Isolation, the UI process's traversal queue takes the traversal from the web process, and dispatches it later.
class WebAutomationNavigationWaitWithSiteIsolation : public WebAutomationNavigationWait {
    bool usesSiteIsolation() const final { return true; }
};

TEST_F(WebAutomationNavigationWaitWithSiteIsolation, WaitsForHistoryTraversalFromScript)
{
    loadPage(@"/second");
    runScriptAndWaitForNavigation(@"history.back()");
    EXPECT_TRUE(m_didFinishNavigation);
    EXPECT_WK_STREQ("/first", [m_webView URL].path);
}

static void testChildFrameHistoryTraversal(WebAutomationNavigationWait& test)
{
    test.loadPage(@"/with-frame");
    test.navigateFrameToSecond();
    RetainPtr frameHandle = test.firstChildFrameHandle();
    ASSERT_NOT_NULL(frameHandle.get());

    test.runScriptAndWaitForNavigation(@"document.querySelector('iframe').contentWindow.history.back()", frameHandle.get());
    EXPECT_WK_STREQ("/frame complete", [test.m_webView stringByEvaluatingJavaScript:@"(frameDocument => `${frameDocument.location.pathname} ${frameDocument.readyState}`)(document.querySelector('iframe').contentDocument)"]);
}

TEST_F(WebAutomationNavigationWait, WaitsForChildFrameHistoryTraversalFromScript)
{
    testChildFrameHistoryTraversal(*this);
}

TEST_F(WebAutomationNavigationWaitWithSiteIsolation, WaitsForChildFrameHistoryTraversalFromScript)
{
    testChildFrameHistoryTraversal(*this);
}

TEST_F(WebAutomationNavigationWait, WaitEndsWhenNavigationIsCancelled)
{
    holdNextDecision();
    clickLink(@"a[href='/second']");
    ASSERT_TRUE(Util::waitFor([&] {
        return !!m_heldDecision;
    }));

    sendWaitForNavigation();
    Util::runFor(0.2_s);
    EXPECT_NULL(m_waitReply.get());

    m_heldDecision(WKNavigationActionPolicyCancel);

    ASSERT_TRUE(Util::waitFor([&] {
        return !!m_waitReply;
    }));
    EXPECT_FALSE([m_waitReply containsString:@"\"error\""]) << [m_waitReply UTF8String];
    EXPECT_WK_STREQ("/first", [m_webView URL].path);
}

// The pending API request is the only reason that the page counts as loading, and cancelling the load ends it.
TEST_F(WebAutomationNavigationWait, WaitEndsWhenRequestedLoadIsCancelled)
{
    holdNextDecision();
    [m_webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"testing://webkit.org/second"]]];
    ASSERT_TRUE(Util::waitFor([&] {
        return !!m_heldDecision;
    }));

    sendWaitForNavigation();
    Util::runFor(0.2_s);
    EXPECT_NULL(m_waitReply.get());

    m_heldDecision(WKNavigationActionPolicyCancel);
    ASSERT_TRUE(Util::waitFor([&] {
        return !!m_waitReply;
    }));
    EXPECT_FALSE([m_waitReply containsString:@"\"error\""]) << [m_waitReply UTF8String];
    EXPECT_FALSE(m_didFinishNavigation);
}

// The policy check of a fragment navigation carries the current document's navigation, which isn't destroyed when the
// check cancels the fragment navigation.
TEST_F(WebAutomationNavigationWait, DoesNotWaitAfterCancelledFragmentNavigation)
{
    m_navigationDelegate.get().decidePolicyForNavigationAction = ^(WKNavigationAction *, void (^decisionHandler)(WKNavigationActionPolicy)) {
        decisionHandler(WKNavigationActionPolicyCancel);
    };
    [m_webView objectByEvaluatingJavaScript:@"void navigation.navigate('#fragment')"];

    sendWaitForNavigation();
    ASSERT_TRUE(Util::waitFor([&] {
        return !!m_waitReply;
    }));
    EXPECT_FALSE([m_waitReply containsString:@"\"error\""]) << [m_waitReply UTF8String];
    EXPECT_FALSE(m_didSameDocumentNavigation);
}

TEST_F(WebAutomationNavigationWait, WaitEndsWithSameDocumentNavigation)
{
    __block auto* test = this;
    m_navigationDelegate.get().decidePolicyForNavigationAction = ^(WKNavigationAction *, void (^decisionHandler)(WKNavigationActionPolicy)) {
        decisionHandler(WKNavigationActionPolicyAllow);
        test->sendWaitForNavigation();
    };
    clickLink(@"a[href='#fragment']");

    ASSERT_TRUE(Util::waitFor([&] {
        return !!m_waitReply;
    }));
    EXPECT_FALSE([m_waitReply containsString:@"\"error\""]) << [m_waitReply UTF8String];
    EXPECT_TRUE(m_didSameDocumentNavigation);
    EXPECT_FALSE(m_didFinishNavigation);
}

} // namespace TestWebKitAPI

#endif // ENABLE(REMOTE_INSPECTOR)
