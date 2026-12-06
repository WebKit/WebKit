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

#import "Helpers/cocoa/SiteIsolationTestUtilities.h"
#import "Helpers/cocoa/TestNavigationDelegate.h"
#import "Helpers/cocoa/TestWKWebView.h"
#import <signal.h>
#import <wtf/text/MakeString.h>
#import <wtf/text/StringBuilder.h>

namespace TestWebKitAPI {

static RefPtr<StringImpl> childPath(StringImpl* parentPath, size_t index)
{
    if (equal(parentPath, "/"_s))
        return makeString("/frame"_s, index);
    return makeString(parentPath, '_', index);
}

static void addFrameSpecRoutes(const FrameSpec& frame, StringImpl* path, HTTPServer::ResponseMap& routes)
{
    StringBuilder html;
    html.append("<!DOCTYPE html>"_s, frame.body);
    for (size_t i = 0; i < frame.children.size(); ++i) {
        auto& child = frame.children[i];
        auto pathForChild = childPath(path, i);
        if (!isEmpty(child.iframeContainerStyle))
            html.append("<div style='"_s, child.iframeContainerStyle, "'>"_s);
        html.append("<iframe src='https://"_s, child.host, pathForChild, "' "_s, child.iframeAttributes, "></iframe>"_s);
        if (!isEmpty(child.iframeContainerStyle))
            html.append("</div>"_s);
        addFrameSpecRoutes(child, pathForChild, routes);
    }
    routes.add(path, HTTPResponse { { { "Content-Type"_s, "text/html"_s } }, html.toString() });
}

static HTTPServer::ResponseMap routesForFrameTree(const FrameSpec& root, HTTPServer::ResponseMap&& resources)
{
    HTTPServer::ResponseMap routes = WTF::move(resources);
    addFrameSpecRoutes(root, "/"_si, routes);
    return routes;
}

FindTestPage::FindTestPage(const FrameSpec& root, SiteIsolation siteIsolation, RetainPtr<WKWebViewConfiguration> configuration, HTTPServer::ResponseMap&& resources)
    : m_server(routesForFrameTree(root, WTF::move(resources)), HTTPServer::Protocol::HttpsProxy)
{
    load(makeString("https://"_s, root.host, '/'), siteIsolation, WTF::move(configuration));
}

FindTestPage::FindTestPage(StringImpl* path, SiteIsolation siteIsolation, RetainPtr<WKWebViewConfiguration> configuration, HTTPServer::ResponseMap&& resources)
    : m_server(WTF::move(resources), HTTPServer::Protocol::HttpsProxy)
{
    load(makeString("https://a.com"_s, path), siteIsolation, WTF::move(configuration));
}

void FindTestPage::load(StringImpl* url, SiteIsolation siteIsolation, RetainPtr<WKWebViewConfiguration> configuration)
{
    if (configuration)
        [configuration setWebsiteDataStore:m_server.httpsProxyConfiguration().websiteDataStore];
    else
        configuration = m_server.httpsProxyConfiguration();

    setFeatureEnabled(configuration.get(), @"SiteIsolationEnabled", siteIsolation == SiteIsolation::On);
    std::tie(m_webView, m_navigationDelegate) = siteIsolatedViewAndDelegate(configuration, CGRectMake(0, 0, 800, 600), siteIsolation == SiteIsolation::On);

    [m_webView loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:createNSString(url).get()]]];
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

} // namespace TestWebKitAPI
