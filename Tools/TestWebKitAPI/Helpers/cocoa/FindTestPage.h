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

#pragma once

#ifdef __cplusplus

#import "HTTPServer.h"
#import <CoreGraphics/CoreGraphics.h>
#import <WebKit/WKNavigationDelegate.h>
#import <optional>
#import <sys/types.h>
#import <wtf/BlockPtr.h>
#import <wtf/Function.h>
#import <wtf/Noncopyable.h>
#import <wtf/RetainPtr.h>
#import <wtf/Vector.h>
#import <wtf/text/WTFString.h>

@class TestNavigationDelegate;
@class TestWKWebView;
@class WKWebViewConfiguration;

namespace TestWebKitAPI {

struct FrameSpec {
    String host { "a.com"_s };
    String body { };
    String iframeAttributes { };
    Vector<FrameSpec> children { };
    String iframeContainerStyle { };
};

enum class SiteIsolation : bool { Off, On };

class FindTestPage {
public:
    FindTestPage(const FrameSpec& root, SiteIsolation, RetainPtr<WKWebViewConfiguration> = nil, HTTPServer::ResponseMap&& resources = { });
    FindTestPage(const String& path, SiteIsolation, RetainPtr<WKWebViewConfiguration>, HTTPServer::ResponseMap&& resources);
    ~FindTestPage();

    TestWKWebView *webView() const { return m_webView.get(); }

private:
    void load(const String& url, SiteIsolation, RetainPtr<WKWebViewConfiguration>);

    HTTPServer m_server;
    RetainPtr<TestWKWebView> m_webView;
    RetainPtr<TestNavigationDelegate> m_navigationDelegate;
};

class StoppedProcess {
    WTF_MAKE_NONCOPYABLE(StoppedProcess);
public:
    explicit StoppedProcess(pid_t);
    ~StoppedProcess();

private:
    pid_t m_processIdentifier;
};

RetainPtr<TestNavigationDelegate> navigationDelegateAllowingAnyCertificate(TestWKWebView *);

class HeldNavigationResponse {
    WTF_MAKE_NONCOPYABLE(HeldNavigationResponse);
public:
    HeldNavigationResponse(TestWKWebView *, NSString *url);
    void allow();
    void cancel();

    void allowAndStopNewProcessAtCommit();
    void resumeNewProcess();

private:
    RetainPtr<TestNavigationDelegate> m_navigationDelegate;
    BlockPtr<void(WKNavigationResponsePolicy)> m_decideResponsePolicy;
    pid_t m_processIdentifierBeforeNavigation { 0 };
    std::optional<StoppedProcess> m_stoppedNewProcess;
    bool m_didFailProvisionalNavigation { false };
};

#if PLATFORM(MAC)
// The main frame's process handles the press before the request.
void clickWhileMainFrameIsStopped(TestWKWebView *, CGPoint pointInView, NOESCAPE const Function<void()>& request);
#endif

} // namespace TestWebKitAPI

#endif // __cplusplus
