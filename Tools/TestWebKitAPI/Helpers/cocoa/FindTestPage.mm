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
#import "Helpers/cocoa/FindTestPage.h"

#import "Helpers/Test.h"
#import "Helpers/Utilities.h"
#import "Helpers/cocoa/SiteIsolationTestUtilities.h"
#import "Helpers/cocoa/TestNavigationDelegate.h"
#import "Helpers/cocoa/TestWKWebView.h"
#import <WebKit/WKWebViewPrivate.h>
#import <signal.h>
#import <wtf/text/MakeString.h>
#import <wtf/text/StringBuilder.h>

namespace TestWebKitAPI {

static String childPath(const String& parentPath, size_t index)
{
    if (parentPath == "/"_s)
        return makeString("/frame"_s, index);
    return makeString(parentPath, '_', index);
}

static void addFrameSpecRoutes(const FrameSpec& frame, const String& path, HTTPServer::ResponseMap& routes)
{
    StringBuilder html;
    html.append("<!DOCTYPE html>"_s, frame.body);
    for (size_t i = 0; i < frame.children.size(); ++i) {
        auto& child = frame.children[i];
        auto pathForChild = childPath(path, i);
        if (!child.iframeContainerStyle.isEmpty())
            html.append("<div style='"_s, child.iframeContainerStyle, "'>"_s);
        html.append("<iframe src='https://"_s, child.host, pathForChild, "' "_s, child.iframeAttributes, "></iframe>"_s);
        if (!child.iframeContainerStyle.isEmpty())
            html.append("</div>"_s);
        addFrameSpecRoutes(child, pathForChild, routes);
    }
    routes.add(path, HTTPResponse { { { "Content-Type"_s, "text/html"_s } }, html.toString() });
}

static HTTPServer::ResponseMap routesForFrameTree(const FrameSpec& root, HTTPServer::ResponseMap&& resources)
{
    HTTPServer::ResponseMap routes = WTF::move(resources);
    addFrameSpecRoutes(root, "/"_s, routes);
    return routes;
}

FindTestPage::FindTestPage(const FrameSpec& root, SiteIsolation siteIsolation, RetainPtr<WKWebViewConfiguration> configuration, HTTPServer::ResponseMap&& resources)
    : m_server(routesForFrameTree(root, WTF::move(resources)), HTTPServer::Protocol::HttpsProxy)
{
    load(makeString("https://"_s, root.host, '/'), siteIsolation, WTF::move(configuration));
}

FindTestPage::FindTestPage(const String& path, SiteIsolation siteIsolation, RetainPtr<WKWebViewConfiguration> configuration, HTTPServer::ResponseMap&& resources)
    : m_server(WTF::move(resources), HTTPServer::Protocol::HttpsProxy)
{
    load(makeString("https://a.com"_s, path), siteIsolation, WTF::move(configuration));
}

void FindTestPage::load(const String& url, SiteIsolation siteIsolation, RetainPtr<WKWebViewConfiguration> configuration)
{
    if (configuration)
        [configuration setWebsiteDataStore:m_server.httpsProxyConfiguration().websiteDataStore];
    else
        configuration = m_server.httpsProxyConfiguration();

    setFeatureEnabled(configuration.get(), @"SiteIsolationEnabled", siteIsolation == SiteIsolation::On);
    std::tie(m_webView, m_navigationDelegate) = siteIsolatedViewAndDelegate(configuration, CGRectMake(0, 0, 800, 600), siteIsolation == SiteIsolation::On);

    [m_webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:url.createNSString().get()]]];
    [m_navigationDelegate waitForDidFinishNavigation];
    [m_webView waitForNextPresentationUpdate];
}

FindTestPage::~FindTestPage() = default;

StoppedProcess::StoppedProcess(pid_t processIdentifier)
    : m_processIdentifier(processIdentifier)
{
    // kill() with 0 or -1 would stop the test runner's process group or every process of the user.
    RELEASE_ASSERT(m_processIdentifier > 0);
    kill(m_processIdentifier, SIGSTOP);
}

StoppedProcess::~StoppedProcess()
{
    kill(m_processIdentifier, SIGCONT);
}

RetainPtr<TestNavigationDelegate> navigationDelegateAllowingAnyCertificate(TestWKWebView *webView)
{
    RetainPtr navigationDelegate { adoptNS([TestNavigationDelegate new]) };
    [navigationDelegate allowAnyTLSCertificate];
    [webView setNavigationDelegate:navigationDelegate];
    return navigationDelegate;
}

HeldNavigationResponse::HeldNavigationResponse(TestWKWebView *webView, NSString *url)
    : m_navigationDelegate(navigationDelegateAllowingAnyCertificate(webView))
    , m_processIdentifierBeforeNavigation([webView _webProcessIdentifier])
{
    [m_navigationDelegate setDecidePolicyForNavigationResponse:makeBlockPtr([this](WKNavigationResponse *response, void (^decisionHandler)(WKNavigationResponsePolicy)) {
        if (!response.isForMainFrame) {
            decisionHandler(WKNavigationResponsePolicyAllow);
            return;
        }
        m_decideResponsePolicy = makeBlockPtr(decisionHandler);
    }).get()];
    [m_navigationDelegate setDidFailProvisionalNavigation:makeBlockPtr([this](WKWebView *, WKNavigation *, NSError *) {
        m_didFailProvisionalNavigation = true;
    }).get()];
    [webView evaluateJavaScript:[NSString stringWithFormat:@"location.href = '%@'", url] completionHandler:nil];
    EXPECT_TRUE(Util::waitFor([this] {
        return !!m_decideResponsePolicy;
    }));
}

void HeldNavigationResponse::allow()
{
    if (auto decideResponsePolicy = std::exchange(m_decideResponsePolicy, nullptr))
        decideResponsePolicy(WKNavigationResponsePolicyAllow);
    [m_navigationDelegate waitForDidFinishNavigation];
}

void HeldNavigationResponse::allowAndStopNewProcessAtCommit()
{
    [m_navigationDelegate setDidCommitNavigation:makeBlockPtr([this](WKWebView *webView, WKNavigation *) {
        pid_t newProcessIdentifier { [webView _webProcessIdentifier] };
        if (newProcessIdentifier > 0 && newProcessIdentifier != m_processIdentifierBeforeNavigation)
            m_stoppedNewProcess.emplace(newProcessIdentifier);
    }).get()];
    if (auto decideResponsePolicy = std::exchange(m_decideResponsePolicy, nullptr))
        decideResponsePolicy(WKNavigationResponsePolicyAllow);
    EXPECT_TRUE(Util::waitFor([this] {
        return m_stoppedNewProcess.has_value();
    })) << "the navigation did not commit in a new main frame process";
}

void HeldNavigationResponse::resumeNewProcess()
{
    m_stoppedNewProcess.reset();
    [m_navigationDelegate waitForDidFinishNavigation];
}

void HeldNavigationResponse::cancel()
{
    if (auto decideResponsePolicy = std::exchange(m_decideResponsePolicy, nullptr))
        decideResponsePolicy(WKNavigationResponsePolicyCancel);
    Util::run(&m_didFailProvisionalNavigation);
}

#if PLATFORM(MAC)
void clickWhileMainFrameIsStopped(TestWKWebView *webView, CGPoint pointInView, NOESCAPE const Function<void()>& request)
{
    StoppedProcess stoppedMainFrame { [webView _webProcessIdentifier] };
    CGPoint pointInWindow { [webView convertPoint:pointInView toView:nil] };
    [webView mouseDownAtPoint:pointInWindow simulatePressure:NO];
    [webView mouseUpAtPoint:pointInWindow];
    request();
}
#endif

} // namespace TestWebKitAPI
