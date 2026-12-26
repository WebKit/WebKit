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

// Shared by the SiteIsolation*.mm API tests.

#ifdef __cplusplus

#import "Helpers/cocoa/TestUIDelegate.h"
#import <WebKit/WKWebViewPrivate.h>
#import <array>
#import <string>
#import <utility>
#import <wtf/RetainPtr.h>
#import <wtf/text/ASCIILiteral.h>
#import <wtf/text/MakeString.h>

@class TestMessageHandler;
@class TestNavigationDelegate;
@class TestWKWebView;
@class WKFrameInfo;
@class WKProcessPool;
@class WKWebViewConfiguration;
@class WKWebpagePreferences;

// WebCore only dispatches beforeunload when the UI delegate can run its confirmation panel.
@interface BeforeUnloadUIDelegate : TestUIDelegate
@end

#if PLATFORM(MAC)
// AppKit responder and Services methods that WKWebView implements but doesn't declare in its headers.
@interface WKWebView (SiteIsolationTestUtilities) <NSServicesMenuRequestor>
- (void)changeAttributes:(id)sender;
- (void)changeSpelling:(id)sender;
- (void)checkSpelling:(id)sender;
@end
#endif

namespace TestWebKitAPI {

class HTTPServer;
struct HTTPResponse;

void setFeatureEnabled(WKWebViewConfiguration *, NSString *featureName, bool enabled);
bool hasFeature(NSString *featureName);
void enableSiteIsolation(WKWebViewConfiguration *);
void enableUnloadEvent(WKWebViewConfiguration *);

std::pair<RetainPtr<TestWKWebView>, RetainPtr<TestNavigationDelegate>> siteIsolatedViewAndDelegate(RetainPtr<WKWebViewConfiguration>, CGRect, bool enable);
std::pair<RetainPtr<TestWKWebView>, RetainPtr<TestNavigationDelegate>> siteIsolatedViewAndDelegate(RetainPtr<WKWebViewConfiguration>, CGRect = CGRectZero);
std::pair<RetainPtr<TestWKWebView>, RetainPtr<TestNavigationDelegate>> siteIsolatedViewAndDelegate(const HTTPServer&, CGRect = CGRectZero);

HTTPResponse documentIsolationPolicyResponse(const String& body);
std::pair<RetainPtr<TestWKWebView>, RetainPtr<TestNavigationDelegate>> siteIsolatedViewAndDelegateWithDocumentIsolationPolicy(const HTTPServer&);

struct WebViewAndDelegates {
    RetainPtr<TestWKWebView> webView;
    RetainPtr<TestMessageHandler> messageHandler;
    RetainPtr<TestNavigationDelegate> navigationDelegate;
    RetainPtr<TestUIDelegate> uiDelegate;
};

struct SiteIsolationParams {
    bool crossOrigin { false };
    bool siteIsolationEnabled { false };
    bool sharedProcessEnabled { false };
    bool unifiedMacZoomEnabled { true };

    bool isCrossOriginWithSiteIsolation() const { return crossOrigin && siteIsolationEnabled; }

    String subframeURL(ASCIILiteral path) const { return makeString(crossOrigin ? "https://webkit.org"_s : "https://example.com"_s, path); }

    void applyTo(WKWebViewConfiguration *configuration) const
    {
        setFeatureEnabled(configuration, @"SiteIsolationEnabled", siteIsolationEnabled);
        setFeatureEnabled(configuration, @"SiteIsolationSharedProcessEnabled", sharedProcessEnabled);
        if (!unifiedMacZoomEnabled)
            setFeatureEnabled(configuration, @"UnifiedMacZoomEnabled", false);
    }

    std::string testName() const
    {
        return std::string { crossOrigin ? "CrossOrigin" : "SameOrigin" }
            + "_SiteIsolation" + (siteIsolationEnabled ? "Enabled" : "Disabled")
            + "_SiteIsolationSharedProcess" + (sharedProcessEnabled ? "Enabled" : "Disabled")
            + (unifiedMacZoomEnabled ? "" : "_UnifiedMacZoomDisabled");
    }
};

// Site isolation ignores the shared process preference when disabled, so skip that combination.
inline constexpr std::array siteIsolationParams {
    SiteIsolationParams { .crossOrigin = false, .siteIsolationEnabled = false, .sharedProcessEnabled = false },
    SiteIsolationParams { .crossOrigin = false, .siteIsolationEnabled = true, .sharedProcessEnabled = false },
    SiteIsolationParams { .crossOrigin = false, .siteIsolationEnabled = true, .sharedProcessEnabled = true },
    SiteIsolationParams { .crossOrigin = true, .siteIsolationEnabled = false, .sharedProcessEnabled = false },
    SiteIsolationParams { .crossOrigin = true, .siteIsolationEnabled = true, .sharedProcessEnabled = false },
    SiteIsolationParams { .crossOrigin = true, .siteIsolationEnabled = true, .sharedProcessEnabled = true },
};

inline constexpr std::array crossOriginWithSiteIsolationParams {
    SiteIsolationParams { .crossOrigin = true, .siteIsolationEnabled = true, .sharedProcessEnabled = false },
    SiteIsolationParams { .crossOrigin = true, .siteIsolationEnabled = true, .sharedProcessEnabled = true },
};

// Some main frame text and a 400x300 cross-origin iframe with id 'iframe', loaded from https://webkit.org/iframe.
static constexpr auto mainFrameTextWithCrossOriginIframe = "<body style='margin: 0'>main frame text<iframe id='iframe' style='width: 400px; height: 300px; border: none;' src='https://webkit.org/iframe'></iframe></body>"_s;

struct WebViewWithFocusedCrossOriginIframe {
    RetainPtr<TestWKWebView> webView;
    RetainPtr<TestNavigationDelegate> navigationDelegate;
    RetainPtr<WKFrameInfo> childFrame;
};

// Loads https://example.com/mainframe in a site-isolated web view, then focuses its first child frame,
// which must be an iframe with id 'iframe' (see mainFrameTextWithCrossOriginIframe). A configuration, if
// given, must come from the server's httpsProxyConfiguration().
WebViewWithFocusedCrossOriginIframe webViewWithFocusedCrossOriginIframe(const HTTPServer&, WKWebViewConfiguration * = nil);

// Runs a selection script in the frame, then waits for the UI process's editor state to reflect the new
// selection, since some commands check it before sending anything to a web process.
void setSelectionInFrame(TestWKWebView *, WKFrameInfo *, NSString *script, _WKSelectionAttributes expectedSelection);

void disableSharedProcess(WKWebViewConfiguration *);

// WKPreferences._usesPageCache is macOS-only, so this disables BFCache through the process pool instead.
RetainPtr<WKProcessPool> processPoolWithBackForwardCacheDisabled();

// A web view and navigation delegate with site isolation disabled.
std::pair<RetainPtr<TestWKWebView>, RetainPtr<TestNavigationDelegate>> viewAndDelegate(RetainPtr<WKWebViewConfiguration>, CGRect = CGRectZero);
std::pair<RetainPtr<TestWKWebView>, RetainPtr<TestNavigationDelegate>> viewAndDelegate(const HTTPServer&, CGRect = CGRectZero);

enum class EnableProcessCache : bool { No, Yes };
enum class EnableBackForwardCache : bool { No, Yes };
std::pair<RetainPtr<TestWKWebView>, RetainPtr<TestNavigationDelegate>> siteIsolatedViewWithSharedProcess(const HTTPServer&,
    EnableProcessCache = EnableProcessCache::No, NSURL *dataStoreDirectory = nil, NSURL *itpRoot = nil, NSString *domainsWithUserInteraction = nil,
    EnableBackForwardCache = EnableBackForwardCache::No);
std::pair<RetainPtr<TestWKWebView>, RetainPtr<TestNavigationDelegate>> siteIsolatedViewAndDelegateWithoutSharedProcess(const HTTPServer&, CGRect = CGRectZero);

// Loads the URL in a site-isolated web view whose page opens a window, and returns the opener and the opened views.
std::pair<WebViewAndDelegates, WebViewAndDelegates> openerAndOpenedViews(const HTTPServer&, NSString *url = @"https://example.com/example", bool waitForOpenedNavigation = true, RetainPtr<WKProcessPool> = nil);
WebViewAndDelegates makeSiteIsolatedWebViewAndDelegates(HTTPServer&, bool enable = true);
std::pair<RetainPtr<TestWKWebView>, RetainPtr<TestNavigationDelegate>> mainFrameOnlyPolicyViewAndDelegate(const HTTPServer&, void (^applyToMainFramePolicy)(WKWebpagePreferences *), WKWebViewConfiguration * = nil);

void checkTopDocumentURLsInBackForwardCacheAtIndex(WKWebView *, NSInteger relativeIndex, NSUInteger expectedProcessCount, NSString *expectedTopDocumentURL);
unsigned countWebPages(const RetainPtr<WKWebView>&);

void startCountingAnimationFrames(TestWKWebView *, WKFrameInfo *);
long long animationFrameCount(TestWKWebView *, WKFrameInfo *);
void expectAnimationFrameCountToIncrease(TestWKWebView *, WKFrameInfo *);

// A script that defines notify(suffix), which posts "<tag>:<suffix>" to the testHandler message handler.
String notifyScriptForTag(ASCIILiteral);

#if PLATFORM(MAC)
void scrollFrameAndWait(TestWKWebView *, WKFrameInfo *, int scrollX, int scrollY);
void scrollFrameAndWait(TestWKWebView *, WKFrameInfo *, int scrollY);
#endif

} // namespace TestWebKitAPI

#endif // __cplusplus
