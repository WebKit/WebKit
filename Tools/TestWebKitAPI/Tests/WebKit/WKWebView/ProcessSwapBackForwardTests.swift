// Copyright (C) 2026 Apple Inc. All rights reserved.
//
// Redistribution and use in source and binary forms, with or without
// modification, are permitted provided that the following conditions
// are met:
// 1. Redistributions of source code must retain the above copyright
//    notice, this list of conditions and the following disclaimer.
// 2. Redistributions in binary form must reproduce the above copyright
//    notice, this list of conditions and the following disclaimer in the
//    documentation and/or other materials provided with the distribution.
//
// THIS SOFTWARE IS PROVIDED BY APPLE INC. AND ITS CONTRIBUTORS ``AS IS''
// AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO,
// THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR
// PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL APPLE INC. OR ITS CONTRIBUTORS
// BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR
// CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF
// SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
// INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN
// CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE)
// ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF
// THE POSSIBILITY OF SUCH DAMAGE.

import Darwin
import Foundation
private import TestWebKitAPILibrary
import Testing
import WebKit
private import WebKit_Private.WKNavigationDelegatePrivate
private import WebKit_Private.WKProcessPoolPrivate
private import WebKit_Private.WKWebViewPrivate
private import WebKit_Private.WKWebViewPrivateForTesting
private import WebKit_Private.WKWebpagePreferencesPrivate

import struct Foundation.URL
import struct Swift.String

// The back/forward cache keeps the page a web view navigates away from, and a cross-site navigation leaves the page in
// its process as a suspended page. Going back has to restore it from there, unless the process can't host the
// navigation, such as when it isn't in the browsing context group or the Lockdown Mode state the navigation needs.
// These tests check which process hosts a page after a history navigation.

@MainActor
struct ProcessSwapBackForwardTests {
    #if hasAttribute(diagnose)
    @diagnose(DeprecatedDeclaration, as: ignored, reason: "Intentionally uses a custom process pool")
    #endif
    @Test
    func navigateBackAndForwardAcrossCrossOriginIsolationUsesBackForwardCache() async throws {
        let pageshowScript = "<script>addEventListener('pageshow', event => { window.persisted = event.persisted })</script>"
        var server = try HTTPServer(protocol: .httpsProxy) {
            Route("/shared") {
                pageshowScript + "shared"
            }

            Route("/isolated", headerFields: Self.crossOriginIsolation) {
                pageshowScript + "isolated"
            }
        }

        try await server.run { serverConfiguration in
            let processPool = WKProcessPool.processSwapping()
            let (webView, navigationDelegate) = Self.crossOriginIsolationWebViewAndDelegate(
                server: serverConfiguration,
                processPool: processPool
            )

            webView.load(URLRequest(url: try #require(URL(string: "https://example.com/shared"))))
            try await navigationDelegate.waitForDidFinishNavigation()
            let sharedProcessIdentifier = webView._webProcessIdentifier
            try await webView.callJavaScript { "window.marker = 'shared'" }

            webView.load(URLRequest(url: try #require(URL(string: "https://example.com/isolated"))))
            try await navigationDelegate.waitForDidFinishNavigation()
            let isolatedProcessIdentifier = webView._webProcessIdentifier
            #expect(isolatedProcessIdentifier != sharedProcessIdentifier)
            #expect(processPool.crossOriginIsolatedProcessIdentifiers.contains(isolatedProcessIdentifier))
            try await webView.callJavaScript { "window.marker = 'isolated'" }

            webView.goBack()
            try await navigationDelegate.waitForDidFinishNavigation()
            #expect(webView._webProcessIdentifier == sharedProcessIdentifier)
            #expect(try await webView.callJavaScript(returning: String.self) { "return String(window.marker)" } == "shared")
            #expect(try await webView.callJavaScript(returning: String.self) { "return String(window.persisted)" } == "true")
            #expect(!processPool.crossOriginIsolatedProcessIdentifiers.contains(webView._webProcessIdentifier))
            #expect(try await !webView.callJavaScript(returning: Bool.self) { "return self.crossOriginIsolated" })
            #expect(try await webView.callJavaScript(returning: String.self) { "return typeof SharedArrayBuffer" } == "undefined")

            webView.goForward()
            try await navigationDelegate.waitForDidFinishNavigation()
            #expect(webView._webProcessIdentifier == isolatedProcessIdentifier)
            #expect(try await webView.callJavaScript(returning: String.self) { "return String(window.marker)" } == "isolated")
            #expect(try await webView.callJavaScript(returning: String.self) { "return String(window.persisted)" } == "true")
            #expect(try await webView.callJavaScript(returning: Bool.self) { "return self.crossOriginIsolated" })
        }
    }

    // A control: going back across cross-origin isolation still uses a new process when it turns on Lockdown Mode.
    #if hasAttribute(diagnose)
    @diagnose(DeprecatedDeclaration, as: ignored, reason: "Intentionally uses a custom process pool")
    #endif
    @Test
    func navigateBackAcrossCrossOriginIsolationIntoLockdownModeUsesNewProcess() async throws {
        var server = try HTTPServer(protocol: .httpsProxy) {
            Route("/shared") {
                "shared"
            }

            Route("/isolated", headerFields: Self.crossOriginIsolation) {
                "isolated"
            }
        }

        try await server.run { serverConfiguration in
            let (webView, navigationDelegate) = Self.crossOriginIsolationWebViewAndDelegate(
                server: serverConfiguration,
                processPool: .processSwapping()
            )

            webView.load(URLRequest(url: try #require(URL(string: "https://example.com/shared"))))
            try await navigationDelegate.waitForDidFinishNavigation()
            let sharedProcessIdentifier = webView._webProcessIdentifier
            try await webView.callJavaScript { "window.marker = 'shared'" }

            webView.load(URLRequest(url: try #require(URL(string: "https://example.com/isolated"))))
            try await navigationDelegate.waitForDidFinishNavigation()
            let isolatedProcessIdentifier = webView._webProcessIdentifier
            #expect(isolatedProcessIdentifier != sharedProcessIdentifier)

            navigationDelegate.decidePolicyForNavigationActionWithPreferences = { _, preferences, decisionHandler in
                preferences.isLockdownModeEnabled = true
                decisionHandler(.allow, preferences)
            }
            webView.goBack()
            try await navigationDelegate.waitForDidFinishNavigation()

            #expect(webView._webProcessIdentifier != sharedProcessIdentifier)
            #expect(webView._webProcessIdentifier != isolatedProcessIdentifier)
            #expect(webView._webProcessIdentifier != 0)
            #expect(await !webView._isJITEnabled())
            #expect(try await webView.callJavaScript(returning: String.self) { "return typeof window.marker" } == "undefined")
            #expect(try await webView.callJavaScript(returning: String.self) { "return document.body.textContent" } == "shared")
        }
    }

    // Going back in Lockdown Mode doesn't restore a page into its process without Lockdown Mode, even when the process
    // it leaves has Lockdown Mode.
    #if hasAttribute(diagnose)
    @diagnose(DeprecatedDeclaration, as: ignored, reason: "Intentionally uses a custom process pool")
    #endif
    @Test(arguments: [false, true])
    func navigateBackInLockdownModeAvoidsProcessWithoutLockdownMode(acrossCrossOriginIsolation: Bool) async throws {
        var server = try HTTPServer(protocol: .httpsProxy) {
            Route("/shared") {
                "shared"
            }

            Route("/other") {
                "other"
            }

            Route("/isolated", headerFields: Self.crossOriginIsolation) {
                "isolated"
            }
        }

        try await server.run { serverConfiguration in
            let (webView, navigationDelegate) = Self.crossOriginIsolationWebViewAndDelegate(
                server: serverConfiguration,
                processPool: .processSwapping()
            )

            webView.load(URLRequest(url: try #require(URL(string: "https://example.com/shared"))))
            try await navigationDelegate.waitForDidFinishNavigation()
            let sharedProcessIdentifier = webView._webProcessIdentifier
            #expect(await webView._isJITEnabled())
            try await webView.callJavaScript { "window.marker = 'shared'" }

            navigationDelegate.decidePolicyForNavigationActionWithPreferences = { _, preferences, decisionHandler in
                preferences.isLockdownModeEnabled = true
                decisionHandler(.allow, preferences)
            }
            let path = acrossCrossOriginIsolation ? "isolated" : "other"
            webView.load(URLRequest(url: try #require(URL(string: "https://example.com/\(path)"))))
            try await navigationDelegate.waitForDidFinishNavigation()
            #expect(webView._webProcessIdentifier != sharedProcessIdentifier)
            #expect(await !webView._isJITEnabled())

            webView.goBack()
            try await navigationDelegate.waitForDidFinishNavigation()

            #expect(webView._webProcessIdentifier != sharedProcessIdentifier)
            #expect(webView._webProcessIdentifier != 0)
            #expect(await !webView._isJITEnabled())
            #expect(try await webView.callJavaScript(returning: String.self) { "return typeof window.marker" } == "undefined")
            #expect(try await webView.callJavaScript(returning: String.self) { "return document.body.textContent" } == "shared")
        }
    }

    // A client redirect evicts the page in the in-process back/forward cache without telling the UI process, and the
    // process can then enter the process cache. Going back to that item must not use the cached process.
    #if hasAttribute(diagnose)
    @diagnose(DeprecatedDeclaration, as: ignored, reason: "Intentionally uses a custom process pool")
    #endif
    @Test
    func inProcessBackForwardCacheProcessInWebProcessCache() async throws {
        var server = try HTTPServer(protocol: .https) {
            Route("/1.html") {
                "one"
            }

            Route("/2.html") {
                "two"
            }

            Route("/other.html") {
                "three"
            }
        }

        try await server.run { serverConfiguration in
            let processPool = WKProcessPool.processSwapping()
            let configuration = WKWebViewConfiguration()
            configuration.processPool = processPool
            let (webView, navigationDelegate) = siteIsolatedWebViewAndDelegate(
                configuration: configuration,
                frame: CGRect(x: 0, y: 0, width: 800, height: 600)
            )
            let firstURL = serverConfiguration.address.appending(path: "1.html")

            webView.load(URLRequest(url: firstURL))
            try await navigationDelegate.waitForDidFinishNavigation()
            let firstProcessIdentifier = webView._webProcessIdentifier

            // A same-process navigation, which puts /1.html in the in-process back/forward cache.
            webView.load(URLRequest(url: serverConfiguration.address.appending(path: "2.html")))
            try await navigationDelegate.waitForDidFinishNavigation()
            #expect(webView._webProcessIdentifier == firstProcessIdentifier)

            // A cross-site client redirect, which doesn't suspend /2.html, so its page in the first process closes.
            let otherURL = serverConfiguration.localhostAddress.appending(path: "other.html")
            webView.startEvaluatingJavaScript("location.replace('\(otherURL.absoluteString)')", withUserGesture: false)
            try await navigationDelegate.waitForDidFinishNavigation()
            #expect(webView._webProcessIdentifier != firstProcessIdentifier)

            // The first process no longer hosts a page, so it should enter the process cache.
            try? await waitForCondition("the first process to enter the process cache", timeout: .seconds(10)) {
                processPool._processCacheSize() > 0
            }
            #expect(processPool._processCacheSize() == 1)

            webView.goBack()
            try await navigationDelegate.waitForDidFinishNavigation()
            #expect(webView._committedURL?.absoluteString == firstURL.absoluteString)
        }
    }

    // Two tabs share a process pool and end up with suspended pages in the same process. Restoring one tab's suspended
    // page must not drop the other tab's.
    #if hasAttribute(diagnose)
    @diagnose(DeprecatedDeclaration, as: ignored, reason: "Intentionally uses a custom process pool")
    #endif
    @Test
    func crossTabSuspendedPagesInSameProcess() async throws {
        var server = try HTTPServer(protocol: .httpsProxy) {
            Route("/1.html") {
                "<script>addEventListener('pageshow', event => { if (event.persisted) window.wasPersisted = true })</script>"
            }

            Route("/x.html") {
                "plain"
            }

            Route("/b.html") {
                "plain"
            }

            // The back/forward cache holds only two pages. A client redirect doesn't suspend c.com, so only the two
            // suspended pages below take entries, and neither is evicted.
            Route("/c.html") {
                "<script>location.replace('https://www.a.com/x.html')</script>"
            }

            Route("/d.html") {
                "plain"
            }
        }

        try await server.run { serverConfiguration in
            let configuration = WKWebViewConfiguration(httpsProxyFor: serverConfiguration)
            configuration.processPool = .processSwapping(webProcessCacheEnabled: false)
            let frame = CGRect(x: 0, y: 0, width: 800, height: 600)
            let (webViewA, navigationDelegateA) = webViewAndDelegate(
                configuration: configuration,
                frame: frame,
                siteIsolationEnabled: false
            )
            let (webViewB, navigationDelegateB) = webViewAndDelegate(
                configuration: configuration,
                frame: frame,
                siteIsolationEnabled: false
            )

            // Tab A: a.com/1 -> b.com. a.com/1 is suspended in its process.
            webViewA.load(URLRequest(url: try #require(URL(string: "https://www.a.com/1.html"))))
            try await navigationDelegateA.waitForDidFinishNavigation()
            let suspendedProcessIdentifier = webViewA._webProcessIdentifier

            webViewA.load(URLRequest(url: try #require(URL(string: "https://www.b.com/b.html"))))
            try await navigationDelegateA.waitForDidFinishNavigation()
            #expect(webViewA._webProcessIdentifier != suspendedProcessIdentifier)

            // Tab B: c.com redirects to a.com/x, which reuses the suspended page's process.
            webViewB.load(URLRequest(url: try #require(URL(string: "https://www.c.com/c.html"))))
            try await navigationDelegateB.waitForDidFinishNavigation()
            try await navigationDelegateB.waitForDidFinishNavigation()
            #expect(webViewB.url?.absoluteString == "https://www.a.com/x.html")
            #expect(webViewB._webProcessIdentifier == suspendedProcessIdentifier)

            // Tab B: -> d.com suspends a.com/x in the same process.
            webViewB.load(URLRequest(url: try #require(URL(string: "https://www.d.com/d.html"))))
            try await navigationDelegateB.waitForDidFinishNavigation()
            #expect(webViewB._webProcessIdentifier != suspendedProcessIdentifier)

            // Tab B: going back restores a.com/x from its suspended page.
            webViewB.goBack()
            try await navigationDelegateB.waitForDidFinishNavigation()
            #expect(webViewB._webProcessIdentifier == suspendedProcessIdentifier)
            #expect(webViewB.url?.absoluteString == "https://www.a.com/x.html")

            // Tab A: going back must still restore a.com/1 from its own suspended page.
            webViewA.goBack()
            try await navigationDelegateA.waitForDidFinishNavigation()
            #expect(webViewA.url?.absoluteString == "https://www.a.com/1.html")
            #expect(try await webViewA.callJavaScript(returning: Bool.self) { "return !!window.wasPersisted" })
        }
    }

    #if hasAttribute(diagnose)
    @diagnose(DeprecatedDeclaration, as: ignored, reason: "Intentionally uses a custom process pool")
    #endif
    @Test(arguments: [false, true])
    func goingBackToCOOPPageAfterItsProcessExited(siteIsolationEnabled: Bool) async throws {
        try await Self.goingBackToCOOPPageAfterItsProcessExited(siteIsolationEnabled: siteIsolationEnabled, clearBackForwardCache: false)
    }

    #if hasAttribute(diagnose)
    @diagnose(DeprecatedDeclaration, as: ignored, reason: "Intentionally uses a custom process pool")
    #endif
    @Test(arguments: [false, true])
    func goingBackToCOOPPageAfterBackForwardCacheDroppedItsProcess(siteIsolationEnabled: Bool) async throws {
        try await Self.goingBackToCOOPPageAfterItsProcessExited(siteIsolationEnabled: siteIsolationEnabled, clearBackForwardCache: true)
    }

    #if hasAttribute(diagnose)
    @diagnose(DeprecatedDeclaration, as: ignored, reason: "Intentionally uses a custom process pool")
    #endif
    private static func goingBackToCOOPPageAfterItsProcessExited(siteIsolationEnabled: Bool, clearBackForwardCache: Bool) async throws {
        var server = try HTTPServer(protocol: .httpsProxy) { Self.coopRoutes }

        try await server.run { serverConfiguration in
            let processPool = Self.processSwappingProcessPool(backForwardCacheEnabled: true)
            let configuration = WKWebViewConfiguration(httpsProxyFor: serverConfiguration)
            configuration.processPool = processPool
            let (webView, navigationDelegate) = webViewAndDelegate(
                configuration: configuration,
                siteIsolationEnabled: siteIsolationEnabled
            )

            webView.load(URLRequest(url: try #require(URL(string: "https://example.com/coop"))))
            try await navigationDelegate.waitForDidFinishNavigation()
            let coopProcessIdentifier = webView._webProcessIdentifier

            webView.load(URLRequest(url: try #require(URL(string: "https://webkit.org/other"))))
            try await navigationDelegate.waitForDidFinishNavigation()
            #expect(webView._webProcessIdentifier != coopProcessIdentifier)

            if clearBackForwardCache {
                webView._clearBackForwardCache()
            }
            try await Self.terminate(coopProcessIdentifier, in: processPool)

            try await Self.expectGoingBackLoadsCOOPPageInProvisionalProcess(webView: webView, navigationDelegate: navigationDelegate)
            #expect(webView._webProcessIdentifier != coopProcessIdentifier)
        }
    }

    #if hasAttribute(diagnose)
    @diagnose(DeprecatedDeclaration, as: ignored, reason: "Intentionally uses a custom process pool")
    #endif
    @Test(arguments: [false, true])
    func goingBackToCOOPPageWithoutBackForwardCache(siteIsolationEnabled: Bool) async throws {
        var server = try HTTPServer(protocol: .httpsProxy) { Self.coopRoutes }

        try await server.run { serverConfiguration in
            let configuration = WKWebViewConfiguration(httpsProxyFor: serverConfiguration)
            configuration.processPool = Self.processSwappingProcessPool(backForwardCacheEnabled: false)
            let (webView, navigationDelegate) = webViewAndDelegate(
                configuration: configuration,
                siteIsolationEnabled: siteIsolationEnabled
            )

            webView.load(URLRequest(url: try #require(URL(string: "https://example.com/coop"))))
            try await navigationDelegate.waitForDidFinishNavigation()
            let coopProcessIdentifier = webView._webProcessIdentifier

            webView.load(URLRequest(url: try #require(URL(string: "https://webkit.org/other"))))
            try await navigationDelegate.waitForDidFinishNavigation()
            #expect(webView._webProcessIdentifier != coopProcessIdentifier)

            try await Self.waitForExit(coopProcessIdentifier)

            try await Self.expectGoingBackLoadsCOOPPageInProvisionalProcess(webView: webView, navigationDelegate: navigationDelegate)
        }
    }

    #if hasAttribute(diagnose)
    @diagnose(DeprecatedDeclaration, as: ignored, reason: "Intentionally uses a custom process pool")
    #endif
    @Test(arguments: [false, true])
    func goingBackToCOOPPageFromCOOPPageOfAnotherSite(siteIsolationEnabled: Bool) async throws {
        var server = try HTTPServer(protocol: .httpsProxy) { Self.coopRoutes }

        try await server.run { serverConfiguration in
            let processPool = Self.processSwappingProcessPool(backForwardCacheEnabled: true)
            let configuration = WKWebViewConfiguration(httpsProxyFor: serverConfiguration)
            configuration.processPool = processPool
            let (webView, navigationDelegate) = webViewAndDelegate(
                configuration: configuration,
                siteIsolationEnabled: siteIsolationEnabled
            )

            webView.load(URLRequest(url: try #require(URL(string: "https://example.com/coop"))))
            try await navigationDelegate.waitForDidFinishNavigation()
            let coopProcessIdentifier = webView._webProcessIdentifier

            webView.load(URLRequest(url: try #require(URL(string: "https://webkit.org/other_coop"))))
            try await navigationDelegate.waitForDidFinishNavigation()
            #expect(webView._webProcessIdentifier != coopProcessIdentifier)

            try await Self.terminate(coopProcessIdentifier, in: processPool)

            try await Self.expectGoingBackLoadsCOOPPageInProvisionalProcess(webView: webView, navigationDelegate: navigationDelegate)
        }
    }

    @Test(arguments: [WKSecurityRestrictionMode.lockdown, .maximizeCompatibility], [false, true])
    func navigateBackIntoSecurityRestrictionModeAvoidsCachedPageProcess(
        mode: WKSecurityRestrictionMode,
        crossSite: Bool
    ) async throws {
        var server = try Self.cachedPageServer()
        try await server.run { serverConfiguration in
            let (webView, navigationDelegate) = Self.cachedPageWebViewAndDelegate(server: serverConfiguration)
            let cachedPageProcessIdentifier = try await Self.loadPageAndNavigateAway(
                webView: webView,
                navigationDelegate: navigationDelegate,
                crossSite: crossSite
            )

            navigationDelegate.decidePolicyForNavigationActionWithPreferences = { _, preferences, decisionHandler in
                preferences.securityRestrictionMode = mode
                decisionHandler(.allow, preferences)
            }
            webView.goBack()
            try await navigationDelegate.waitForDidFinishNavigation()

            #expect(webView._webProcessIdentifier != cachedPageProcessIdentifier)
            #expect(await !webView._isJITEnabled())
            try await Self.expectCachedPageLoadedAgain(in: webView)
        }
    }

    @Test(arguments: [false, true])
    func navigateBackWithOtherWebsiteDataStoreAvoidsCachedPageProcess(crossSite: Bool) async throws {
        var server = try Self.cachedPageServer()
        try await server.run { serverConfiguration in
            let (webView, navigationDelegate) = Self.cachedPageWebViewAndDelegate(server: serverConfiguration)
            let otherDataStore = WKWebViewConfiguration(httpsProxyFor: serverConfiguration).websiteDataStore
            let cachedPageProcessIdentifier = try await Self.loadPageAndNavigateAway(
                webView: webView,
                navigationDelegate: navigationDelegate,
                crossSite: crossSite
            )

            navigationDelegate.decidePolicyForNavigationActionWithPreferences = { _, preferences, decisionHandler in
                preferences._websiteDataStore = otherDataStore
                decisionHandler(.allow, preferences)
            }
            webView.goBack()
            try await navigationDelegate.waitForDidFinishNavigation()

            #expect(webView._webProcessIdentifier != cachedPageProcessIdentifier)
            #expect(try await webView.callJavaScript(returning: String.self) { "return document.cookie" } == "")
            try await Self.expectCachedPageLoadedAgain(in: webView)
        }
    }

    #if hasAttribute(diagnose)
    @diagnose(DeprecatedDeclaration, as: ignored, reason: "Intentionally uses a custom process pool")
    #endif
    @Test(arguments: [false, true], [false, true])
    func navigateBackToItemReplacedThroughCOOPSwap(siteIsolationEnabled: Bool, includingCOEP: Bool) async throws {
        var isolatedHeaderFields = ["Content-Type": "text/html", "Cross-Origin-Opener-Policy": "same-origin"]
        if includingCOEP {
            isolatedHeaderFields["Cross-Origin-Embedder-Policy"] = "require-corp"
        }
        var server = try HTTPServer(protocol: .https) {
            Route("/source.html") {
                "foo"
            }

            Route("/isolated.html", headerFields: isolatedHeaderFields) {
                "<script>addEventListener('pageshow', event => { if (event.persisted) window.wasPersisted = true })</script>"
            }

            Route("/other.html") {
                "bar"
            }
        }

        try await server.run { serverConfiguration in
            let processPool = WKProcessPool.processSwapping()
            let configuration = WKWebViewConfiguration()
            configuration.processPool = processPool
            configuration.enableCrossOriginOpenerAndEmbedderPolicies()
            let (webView, navigationDelegate) = webViewAndDelegate(
                configuration: configuration,
                frame: CGRect(x: 0, y: 0, width: 800, height: 600),
                siteIsolationEnabled: siteIsolationEnabled
            )
            let isolatedURL = serverConfiguration.address.appending(path: "isolated.html")

            webView.load(URLRequest(url: serverConfiguration.address.appending(path: "source.html")))
            try await navigationDelegate.waitForDidFinishNavigation()
            let sourceProcessIdentifier = webView._webProcessIdentifier

            webView.startEvaluatingJavaScript("location.replace('/isolated.html')", withUserGesture: false)
            try await navigationDelegate.waitForDidFinishNavigation()

            let isolatedProcessIdentifier = webView._webProcessIdentifier
            #expect(isolatedProcessIdentifier != sourceProcessIdentifier)
            if includingCOEP {
                #expect(processPool.crossOriginIsolatedProcessIdentifiers.contains(isolatedProcessIdentifier))
            }
            #expect(webView._committedURL?.absoluteString == isolatedURL.absoluteString)
            #expect(webView.backForwardList.backList.isEmpty)

            webView.load(URLRequest(url: serverConfiguration.address.appending(path: "other.html")))
            try await navigationDelegate.waitForDidFinishNavigation()
            #expect(webView._webProcessIdentifier != isolatedProcessIdentifier)

            webView.goBack()
            try await navigationDelegate.waitForDidFinishNavigation()
            #expect(webView._webProcessIdentifier == isolatedProcessIdentifier)
            #expect(webView._committedURL?.absoluteString == isolatedURL.absoluteString)
            #expect(try await webView.callJavaScript(returning: Bool.self) { "return !!window.wasPersisted" })
        }
    }

    #if hasAttribute(diagnose)
    @diagnose(DeprecatedDeclaration, as: ignored, reason: "Intentionally uses a custom process pool")
    #endif
    @Test(arguments: [false, true])
    func loadHTMLStringAfterCrossOriginIsolatedPagePreservesHistoryItemGroup(siteIsolationEnabled: Bool) async throws {
        var server = try HTTPServer(protocol: .https) {
            Route("/isolated.html", headerFields: Self.crossOriginIsolation) {
                "isolated"
            }

            Route("/other.html") {
                "other"
            }
        }

        try await server.run { serverConfiguration in
            let processPool = WKProcessPool.processSwapping()
            let configuration = WKWebViewConfiguration()
            configuration.processPool = processPool
            configuration.enableCrossOriginOpenerAndEmbedderPolicies()
            let (webView, navigationDelegate) = webViewAndDelegate(
                configuration: configuration,
                frame: CGRect(x: 0, y: 0, width: 800, height: 600),
                siteIsolationEnabled: siteIsolationEnabled
            )
            let isolatedURL = serverConfiguration.address.appending(path: "isolated.html")

            webView.load(URLRequest(url: isolatedURL))
            try await navigationDelegate.waitForDidFinishNavigation()
            let isolatedProcessIdentifier = webView._webProcessIdentifier
            #expect(processPool.crossOriginIsolatedProcessIdentifiers.contains(isolatedProcessIdentifier))

            webView.loadHTMLString("<body>inline</body>", baseURL: nil)
            try await navigationDelegate.waitForDidFinishNavigation()
            let inlineProcessIdentifier = webView._webProcessIdentifier
            #expect(inlineProcessIdentifier != isolatedProcessIdentifier)
            #expect(!processPool.crossOriginIsolatedProcessIdentifiers.contains(inlineProcessIdentifier))
            #expect(webView.backForwardList.currentItem?.url.absoluteString == isolatedURL.absoluteString)

            webView.load(URLRequest(url: serverConfiguration.address.appending(path: "other.html")))
            try await navigationDelegate.waitForDidFinishNavigation()
            #expect(webView.backForwardList.backList.count == 1)

            try await Self.expectGoingBackStartsInCrossOriginIsolatedProcess(
                webView: webView,
                navigationDelegate: navigationDelegate,
                processPool: processPool
            )
            #expect(webView._committedURL?.absoluteString == isolatedURL.absoluteString)
        }
    }

    #if hasAttribute(diagnose)
    @diagnose(DeprecatedDeclaration, as: ignored, reason: "Intentionally uses a custom process pool")
    #endif
    @Test
    func loadAlternateHTMLForFailedBackNavigationPreservesHistoryItemGroup() async throws {
        var server = try HTTPServer(protocol: .httpsProxy) {
            Route("/isolated", headerFields: Self.crossOriginIsolation) {
                "isolated"
            }

            Route("/other") {
                "other"
            }
        }

        try await server.run { serverConfiguration in
            let processPool = WKProcessPool.processSwapping()
            let configuration = WKWebViewConfiguration(httpsProxyFor: serverConfiguration)
            configuration.processPool = processPool
            configuration.enableCrossOriginOpenerAndEmbedderPolicies()
            let (webView, navigationDelegate) = webViewAndDelegate(
                configuration: configuration,
                frame: CGRect(x: 0, y: 0, width: 800, height: 600),
                siteIsolationEnabled: true
            )
            let isolatedURL = try #require(URL(string: "https://example.com/isolated"))
            let otherURL = try #require(URL(string: "https://example.com/other"))
            let errorBaseURL = try #require(URL(string: "https://webkit.org/error"))

            webView.load(URLRequest(url: isolatedURL))
            try await navigationDelegate.waitForDidFinishNavigation()
            #expect(processPool.crossOriginIsolatedProcessIdentifiers.contains(webView._webProcessIdentifier))

            webView.load(URLRequest(url: otherURL))
            try await navigationDelegate.waitForDidFinishNavigation()
            webView._clearBackForwardCache()

            serverConfiguration.replaceResponses {
                Route("/isolated")
                    .responseBehavior(.terminateConnectionAfterReceivingRequest)
            }

            do {
                defer {
                    navigationDelegate.didFailProvisionalNavigation = nil
                    navigationDelegate.didFinishNavigation = nil
                }

                await withCheckedContinuation { continuation in
                    var resumed = false
                    navigationDelegate.didFailProvisionalNavigation = { webView, _, _ in
                        // Cleared first so that a failure of the error page itself doesn't load another one.
                        navigationDelegate.didFailProvisionalNavigation = nil
                        webView._loadAlternateHTMLString("<body>error</body>", baseURL: errorBaseURL, forUnreachableURL: isolatedURL)
                    }
                    navigationDelegate.didFinishNavigation = { _, _ in
                        guard !resumed else {
                            return
                        }
                        resumed = true
                        continuation.resume()
                    }
                    webView.goBack()
                }
            }

            #expect(!processPool.crossOriginIsolatedProcessIdentifiers.contains(webView._webProcessIdentifier))
            #expect(webView.backForwardList.currentItem?.url == isolatedURL)
            #expect(webView.backForwardList.forwardList.count == 1)
            #expect(try await webView.callJavaScript(returning: String.self) { "return document.body.textContent" } == "error")

            serverConfiguration.replaceResponses {
                Route("/isolated", headerFields: Self.crossOriginIsolation) {
                    "isolated"
                }
            }

            webView.goForward()
            try await navigationDelegate.waitForDidFinishNavigation()
            #expect(webView._committedURL == otherURL)

            try await Self.expectGoingBackStartsInCrossOriginIsolatedProcess(
                webView: webView,
                navigationDelegate: navigationDelegate,
                processPool: processPool
            )
            #expect(webView._committedURL == isolatedURL)
        }
    }

    enum ReturnToFirstPage: CaseIterable {
        case goBack
        case loadSameSite
    }

    #if hasAttribute(diagnose)
    @diagnose(DeprecatedDeclaration, as: ignored, reason: "Intentionally uses a custom process pool")
    #endif
    @Test(arguments: ReturnToFirstPage.allCases)
    func evictingCachedPageDoesNotStopLoadsOfCurrentPage(returnToFirstPage: ReturnToFirstPage) async throws {
        var server = try HTTPServer(protocol: .httpsProxy) {
            Route("/first") {
                "first"
            }

            Route("/next") {
                "<iframe src='https://example.com/iframe'></iframe>"
            }

            Route("/iframe") {
                "iframe"
            }

            Route("/same-site") {
                "same site"
            }
        }

        try await server.run { serverConfiguration in
            let processPool = WKProcessPool.processSwapping()
            processPool._registerURLScheme(asSecure: "held")
            let schemeHandler = HoldingURLSchemeHandler()
            let configuration = WKWebViewConfiguration(httpsProxyFor: serverConfiguration)
            configuration.processPool = processPool
            configuration.setURLSchemeHandler(schemeHandler, forURLScheme: "held")
            configuration.setFeature("MultiProcessBackForwardCacheEnabled", enabled: true)
            configuration.setFeature("SiteIsolationSharedProcessEnabled", enabled: false)
            let (webView, navigationDelegate) = siteIsolatedWebViewAndDelegate(configuration: configuration)

            webView.load(URLRequest(url: try #require(URL(string: "https://example.com/first"))))
            try await navigationDelegate.waitForDidFinishNavigation()
            let firstProcessIdentifier = webView._webProcessIdentifier

            webView.load(URLRequest(url: try #require(URL(string: "https://webkit.org/next"))))
            try await navigationDelegate.waitForDidFinishNavigation()
            let iframeProcessIdentifier = await webView.frameTreesInProcesses().processIdentifier(hosting: "https://example.com")
            try #require(iframeProcessIdentifier == firstProcessIdentifier)

            switch returnToFirstPage {
            case .goBack:
                webView.goBack()
            case .loadSameSite:
                webView.load(URLRequest(url: try #require(URL(string: "https://example.com/same-site"))))
            }
            try await navigationDelegate.waitForDidFinishNavigation()
            try #require(webView._webProcessIdentifier == firstProcessIdentifier)
            let cachedIndex = returnToFirstPage == .goBack ? 1 : -1
            try #require(await !webView._topDocumentURLsInBackForwardCacheAtIndex(forTesting: cachedIndex).isEmpty)

            try await Self.expectClearingBackForwardCacheDoesNotStopURLSchemeLoad(in: webView, schemeHandler: schemeHandler)
        }
    }

    #if hasAttribute(diagnose)
    @diagnose(DeprecatedDeclaration, as: ignored, reason: "Intentionally uses a custom process pool")
    #endif
    @Test
    func evictingCachedPageInSecondWebViewDoesNotStopLoadsOfCurrentPage() async throws {
        var server = try HTTPServer(protocol: .httpsProxy) {
            Route("/first") {
                "first"
            }

            Route("/other") {
                "other"
            }

            Route("/next") {
                "<iframe src='https://example.com/iframe'></iframe>"
            }

            Route("/iframe") {
                "iframe"
            }

            Route("/same-site") {
                "same site"
            }
        }

        try await server.run { serverConfiguration in
            let processPool = WKProcessPool.processSwapping()
            processPool._registerURLScheme(asSecure: "held")
            let schemeHandler = HoldingURLSchemeHandler()
            let configuration = WKWebViewConfiguration(httpsProxyFor: serverConfiguration)
            configuration.processPool = processPool
            configuration.setURLSchemeHandler(schemeHandler, forURLScheme: "held")
            configuration.setFeature("MultiProcessBackForwardCacheEnabled", enabled: true)
            configuration.setFeature("SiteIsolationSharedProcessEnabled", enabled: false)

            let (firstWebView, firstNavigationDelegate) = siteIsolatedWebViewAndDelegate(configuration: configuration)
            defer { extendLifetime((firstWebView, firstNavigationDelegate)) }

            firstWebView.load(URLRequest(url: try #require(URL(string: "https://example.com/first"))))
            try await firstNavigationDelegate.waitForDidFinishNavigation()
            let firstProcessIdentifier = firstWebView._webProcessIdentifier

            firstWebView.load(URLRequest(url: try #require(URL(string: "https://www.b.com/other"))))
            try await firstNavigationDelegate.waitForDidFinishNavigation()
            try #require(await !firstWebView._topDocumentURLsInBackForwardCacheAtIndex(forTesting: -1).isEmpty)

            let (secondWebView, secondNavigationDelegate) = siteIsolatedWebViewAndDelegate(configuration: configuration)
            secondWebView.load(URLRequest(url: try #require(URL(string: "https://webkit.org/next"))))
            try await secondNavigationDelegate.waitForDidFinishNavigation()
            let iframeProcessIdentifier = await secondWebView.frameTreesInProcesses().processIdentifier(hosting: "https://example.com")
            try #require(iframeProcessIdentifier == firstProcessIdentifier)

            secondWebView.load(URLRequest(url: try #require(URL(string: "https://example.com/same-site"))))
            try await secondNavigationDelegate.waitForDidFinishNavigation()
            try #require(secondWebView._webProcessIdentifier == firstProcessIdentifier)
            try #require(await !secondWebView._topDocumentURLsInBackForwardCacheAtIndex(forTesting: -1).isEmpty)

            try await Self.expectClearingBackForwardCacheDoesNotStopURLSchemeLoad(in: secondWebView, schemeHandler: schemeHandler)
        }
    }

    private static func expectClearingBackForwardCacheDoesNotStopURLSchemeLoad(
        in webView: TestWKWebView,
        schemeHandler: HoldingURLSchemeHandler
    ) async throws {
        try await webView.callJavaScript {
            """
            const image = new Image;
            window.imageLoaded = new Promise(resolve => { image.onload = image.onerror = resolve });
            image.src = 'held://example.com/image';
            """
        }
        try await waitForCondition("the image load to start") {
            schemeHandler.task != nil
        }
        let task = try #require(schemeHandler.task)

        webView._clearBackForwardCache()
        try #require(!schemeHandler.taskWasStopped)

        let url = try #require(task.request.url)
        task.didReceive(URLResponse(url: url, mimeType: "image/png", expectedContentLength: 0, textEncodingName: nil))
        task.didFinish()
        try await webView.callJavaScript { "await window.imageLoaded" }
    }

    #if hasAttribute(diagnose)
    @diagnose(DeprecatedDeclaration, as: ignored, reason: "Intentionally uses a custom process pool")
    #endif
    @Test(arguments: [false, true], [false, true])
    func navigateBackAndForwardAskingForNewProcessDoesNotUseBackForwardCache(siteIsolationEnabled: Bool, crossSite: Bool) async throws {
        var server = try Self.serverWithPagesAAndB()

        try await server.run { serverConfiguration in
            let (webView, navigationDelegate) = Self.processSwappingWebViewAndDelegate(
                server: serverConfiguration,
                processPool: .processSwapping(),
                siteIsolationEnabled: siteIsolationEnabled
            )

            webView.load(URLRequest(url: try #require(URL(string: "https://example.com/a"))))
            try await navigationDelegate.waitForDidFinishNavigation()
            let firstProcessIdentifier = webView._webProcessIdentifier
            try await webView.callJavaScript { "window.marker = 'a'" }

            let secondHost = crossSite ? "apple.com" : "example.com"
            webView.load(URLRequest(url: try #require(URL(string: "https://\(secondHost)/b"))))
            try await navigationDelegate.waitForDidFinishNavigation()
            let secondProcessIdentifier = webView._webProcessIdentifier
            #expect((secondProcessIdentifier != firstProcessIdentifier) == crossSite)
            try await webView.callJavaScript { "window.marker = 'b'" }
            try #require(await !webView._topDocumentURLsInBackForwardCacheAtIndex(forTesting: -1).isEmpty)

            let backForwardNavigationCount = Self.askForNewProcess(for: navigationDelegate)
            webView.goBack()
            try await navigationDelegate.waitForDidFinishNavigation()
            #expect(backForwardNavigationCount() == 1)
            let processIdentifierAfterGoingBack = webView._webProcessIdentifier
            #expect(processIdentifierAfterGoingBack != secondProcessIdentifier)
            #expect(processIdentifierAfterGoingBack != 0)
            #expect(webView._committedURL?.absoluteString == "https://example.com/a")
            let documentAfterGoingBack = try await Self.markerAndPersisted(in: webView)
            #expect(documentAfterGoingBack == "undefined false")
            #expect(await webView._topDocumentURLsInBackForwardCacheAtIndex(forTesting: 0).isEmpty)
            try #require(await !webView._topDocumentURLsInBackForwardCacheAtIndex(forTesting: 1).isEmpty)

            webView.goForward()
            try await navigationDelegate.waitForDidFinishNavigation()
            #expect(backForwardNavigationCount() == 2)
            #expect(webView._webProcessIdentifier != processIdentifierAfterGoingBack)
            #expect(webView._webProcessIdentifier != 0)
            #expect(webView._committedURL?.absoluteString == "https://\(secondHost)/b")
            let documentAfterGoingForward = try await Self.markerAndPersisted(in: webView)
            #expect(documentAfterGoingForward == "undefined false")
        }
    }

    #if hasAttribute(diagnose)
    @diagnose(DeprecatedDeclaration, as: ignored, reason: "Intentionally uses a custom process pool")
    #endif
    @Test
    func navigateBackWithCrossSiteIframeAskingForNewProcessDoesNotUseBackForwardCache() async throws {
        let pageshowScript = "<script>addEventListener('pageshow', event => { window.persisted = event.persisted })</script>"
        var server = try HTTPServer(protocol: .httpsProxy) {
            Route("/a") {
                pageshowScript + "<iframe src='https://apple.com/frame'></iframe>a"
            }

            Route("/b") {
                pageshowScript + "b"
            }

            Route("/frame") {
                "frame"
            }
        }

        try await server.run { serverConfiguration in
            let (webView, navigationDelegate) = Self.processSwappingWebViewAndDelegate(
                server: serverConfiguration,
                processPool: .processSwapping(),
                siteIsolationEnabled: true
            )

            webView.load(URLRequest(url: try #require(URL(string: "https://example.com/a"))))
            try await navigationDelegate.waitForDidFinishNavigation()
            let firstProcessIdentifier = webView._webProcessIdentifier
            let firstIframeProcessIdentifier = await webView.frameTreesInProcesses().processIdentifier(hosting: "https://apple.com")
            try #require(firstIframeProcessIdentifier != nil)
            try #require(firstIframeProcessIdentifier != firstProcessIdentifier)
            try await webView.callJavaScript { "window.marker = 'a'" }

            webView.load(URLRequest(url: try #require(URL(string: "https://example.com/b"))))
            try await navigationDelegate.waitForDidFinishNavigation()
            #expect(webView._webProcessIdentifier == firstProcessIdentifier)
            try #require(await !webView._topDocumentURLsInBackForwardCacheAtIndex(forTesting: -1).isEmpty)

            let backForwardNavigationCount = Self.askForNewProcess(for: navigationDelegate)
            webView.goBack()
            try await navigationDelegate.waitForDidFinishNavigation()
            #expect(backForwardNavigationCount() == 1)
            #expect(webView._committedURL?.absoluteString == "https://example.com/a")
            #expect(webView._webProcessIdentifier != firstProcessIdentifier)
            #expect(webView._webProcessIdentifier != 0)
            let documentAfterGoingBack = try await Self.markerAndPersisted(in: webView)
            #expect(documentAfterGoingBack == "undefined false")
            #expect(await webView._topDocumentURLsInBackForwardCacheAtIndex(forTesting: 0).isEmpty)
            let iframeProcessIdentifier = await webView.frameTreesInProcesses()
                .processIdentifier(hosting: "https://apple.com")
            #expect(iframeProcessIdentifier != nil)
            #expect(iframeProcessIdentifier != webView._webProcessIdentifier)
        }
    }

    #if hasAttribute(diagnose)
    @diagnose(DeprecatedDeclaration, as: ignored, reason: "Intentionally uses a custom process pool")
    #endif
    @Test(arguments: [false, true])
    func navigateBackTwoEntriesAcrossSitesToSameProcessCachedPage(askForNewProcess: Bool) async throws {
        let pageshowScript = "<script>addEventListener('pageshow', event => { window.persisted = event.persisted })</script>"
        var server = try HTTPServer(protocol: .httpsProxy) {
            Route("/a") {
                pageshowScript + "a"
            }

            Route("/b") {
                pageshowScript + "b"
            }

            Route("/c") {
                pageshowScript + "c"
            }
        }

        try await server.run { serverConfiguration in
            let (webView, navigationDelegate) = Self.processSwappingWebViewAndDelegate(
                server: serverConfiguration,
                processPool: .processSwapping(),
                siteIsolationEnabled: true
            )

            webView.load(URLRequest(url: try #require(URL(string: "https://example.com/a"))))
            try await navigationDelegate.waitForDidFinishNavigation()
            let firstProcessIdentifier = webView._webProcessIdentifier
            try await webView.callJavaScript { "window.marker = 'a'" }

            webView.load(URLRequest(url: try #require(URL(string: "https://example.com/b"))))
            try await navigationDelegate.waitForDidFinishNavigation()
            #expect(webView._webProcessIdentifier == firstProcessIdentifier)
            try await webView.callJavaScript { "window.marker = 'b'" }
            try #require(await !webView._topDocumentURLsInBackForwardCacheAtIndex(forTesting: -1).isEmpty)

            webView.load(URLRequest(url: try #require(URL(string: "https://apple.com/c"))))
            try await navigationDelegate.waitForDidFinishNavigation()
            let crossSiteProcessIdentifier = webView._webProcessIdentifier
            #expect(crossSiteProcessIdentifier != firstProcessIdentifier)
            try #require(await !webView._topDocumentURLsInBackForwardCacheAtIndex(forTesting: -1).isEmpty)
            try #require(await !webView._topDocumentURLsInBackForwardCacheAtIndex(forTesting: -2).isEmpty)

            if askForNewProcess {
                let backForwardNavigationCount = Self.askForNewProcess(for: navigationDelegate)
                webView.startEvaluatingJavaScript("history.go(-2)", withUserGesture: false)
                try await navigationDelegate.waitForDidFinishNavigation()
                #expect(backForwardNavigationCount() == 1)
                #expect(webView._committedURL?.absoluteString == "https://example.com/a")
                #expect(webView._webProcessIdentifier != crossSiteProcessIdentifier)
                #expect(webView._webProcessIdentifier != 0)
                let documentAfterGoingBack = try await Self.markerAndPersisted(in: webView)
                #expect(documentAfterGoingBack == "undefined false")
                #expect(await webView._topDocumentURLsInBackForwardCacheAtIndex(forTesting: 0).isEmpty)
            } else {
                webView.startEvaluatingJavaScript("history.go(-2)", withUserGesture: false)
                try await navigationDelegate.waitForDidFinishNavigation()
                #expect(webView._committedURL?.absoluteString == "https://example.com/a")
                #expect(webView._webProcessIdentifier == firstProcessIdentifier)
                let documentAfterGoingBack = try await Self.markerAndPersisted(in: webView)
                #expect(documentAfterGoingBack == "a true")
                #expect(await webView._topDocumentURLsInBackForwardCacheAtIndex(forTesting: 0).isEmpty)
                try #require(await !webView._topDocumentURLsInBackForwardCacheAtIndex(forTesting: 1).isEmpty)

                webView.goForward()
                try await navigationDelegate.waitForDidFinishNavigation()
                #expect(webView._committedURL?.absoluteString == "https://example.com/b")
                #expect(webView._webProcessIdentifier == firstProcessIdentifier)
                let documentAfterGoingForward = try await Self.markerAndPersisted(in: webView)
                #expect(documentAfterGoingForward == "b true")
            }
        }
    }

    // A cross-site client redirect closes the previous process's WebPage without suspending it, leaving a stale
    // in-process back/forward cache entry with cached cross-site iframes while the process enters the process cache.
    // Going back swaps to that process and must discard the stale entry instead of preparing those iframes in the
    // outgoing page's browsing context group (which would fail and trigger a reload).
    #if hasAttribute(diagnose)
    @diagnose(DeprecatedDeclaration, as: ignored, reason: "Intentionally uses a custom process pool")
    #endif
    @Test
    func navigateBackWithCrossSiteIframeAfterCrossSiteClientRedirectDoesNotReload() async throws {
        let pageshowScript = "<script>addEventListener('pageshow', event => { window.persisted = event.persisted })</script>"
        var server = try HTTPServer(protocol: .httpsProxy) {
            Route("/a") {
                pageshowScript + "<iframe src='https://webkit.org/frame'></iframe>a"
            }

            Route("/b") {
                pageshowScript + "b"
            }

            Route("/other") {
                pageshowScript + "other"
            }

            Route("/frame") {
                "frame"
            }
        }

        try await server.run { serverConfiguration in
            let processPool = WKProcessPool.processSwapping()
            let (webView, navigationDelegate) = Self.processSwappingWebViewAndDelegate(
                server: serverConfiguration,
                processPool: processPool,
                siteIsolationEnabled: true
            )

            webView.load(URLRequest(url: try #require(URL(string: "https://example.com/a"))))
            try await navigationDelegate.waitForDidFinishNavigation()
            let firstProcessIdentifier = webView._webProcessIdentifier
            let firstIframeProcessIdentifier = await webView.frameTreesInProcesses().processIdentifier(hosting: "https://webkit.org")
            try #require(firstIframeProcessIdentifier != nil)
            try #require(firstIframeProcessIdentifier != firstProcessIdentifier)
            try await webView.callJavaScript { "window.marker = 'a'" }

            webView.load(URLRequest(url: try #require(URL(string: "https://example.com/b"))))
            try await navigationDelegate.waitForDidFinishNavigation()
            #expect(webView._webProcessIdentifier == firstProcessIdentifier)
            try #require(await !webView._topDocumentURLsInBackForwardCacheAtIndex(forTesting: -1).isEmpty)

            webView.startEvaluatingJavaScript("location.replace('https://apple.com/other')", withUserGesture: false)
            try await navigationDelegate.waitForDidFinishNavigation()
            #expect(webView._webProcessIdentifier != firstProcessIdentifier)

            try? await waitForCondition("the first process to enter the process cache", timeout: .seconds(10)) {
                processPool._processCacheSize() > 0
            }
            #expect(processPool._processCacheSize() == 1)

            var reloadNavigationCount = 0
            navigationDelegate.decidePolicyForNavigationAction = { navigationAction, decisionHandler in
                if navigationAction.navigationType == .reload {
                    reloadNavigationCount += 1
                }
                decisionHandler(.allow)
            }

            webView.goBack()
            try await navigationDelegate.waitForDidFinishNavigation()
            #expect(reloadNavigationCount == 0)
            #expect(webView._committedURL?.absoluteString == "https://example.com/a")
            #expect(webView._webProcessIdentifier == firstProcessIdentifier)
            let documentAfterGoingBack = try await Self.markerAndPersisted(in: webView)
            #expect(documentAfterGoingBack == "undefined false")
            #expect(await webView._topDocumentURLsInBackForwardCacheAtIndex(forTesting: 0).isEmpty)
            let iframeProcessIdentifier = await webView.frameTreesInProcesses()
                .processIdentifier(hosting: "https://webkit.org")
            #expect(iframeProcessIdentifier != nil)
            #expect(iframeProcessIdentifier != webView._webProcessIdentifier)
        }
    }

    #if hasAttribute(diagnose)
    @diagnose(DeprecatedDeclaration, as: ignored, reason: "Intentionally uses a custom process pool")
    #endif
    @Test(arguments: [false, true])
    func navigateBackAskingForNewProcessWithoutBackForwardCacheUsesNewProcess(siteIsolationEnabled: Bool) async throws {
        var server = try Self.serverWithPagesAAndB()

        try await server.run { serverConfiguration in
            let (webView, navigationDelegate) = Self.processSwappingWebViewAndDelegate(
                server: serverConfiguration,
                processPool: .processSwapping(backForwardCacheEnabled: false),
                siteIsolationEnabled: siteIsolationEnabled
            )

            webView.load(URLRequest(url: try #require(URL(string: "https://example.com/a"))))
            try await navigationDelegate.waitForDidFinishNavigation()
            let processIdentifier = webView._webProcessIdentifier
            try await webView.callJavaScript { "window.marker = 'a'" }

            webView.load(URLRequest(url: try #require(URL(string: "https://example.com/b"))))
            try await navigationDelegate.waitForDidFinishNavigation()
            #expect(webView._webProcessIdentifier == processIdentifier)

            let backForwardNavigationCount = Self.askForNewProcess(for: navigationDelegate)
            webView.goBack()
            try await navigationDelegate.waitForDidFinishNavigation()
            #expect(backForwardNavigationCount() == 1)
            #expect(webView._committedURL?.absoluteString == "https://example.com/a")
            #expect(webView._webProcessIdentifier != processIdentifier)
            #expect(webView._webProcessIdentifier != 0)
            #expect(try await webView.callJavaScript(returning: String.self) { "return typeof window.marker" } == "undefined")
        }
    }

    #if hasAttribute(diagnose)
    @diagnose(DeprecatedDeclaration, as: ignored, reason: "Intentionally uses a custom process pool")
    #endif
    @Test(arguments: [false, true])
    func navigateBackAcrossSitesAskingForNewProcessWithoutBackForwardCacheUsesNewProcess(siteIsolationEnabled: Bool) async throws {
        var server = try Self.serverWithPagesAAndB()

        try await server.run { serverConfiguration in
            let (webView, navigationDelegate) = Self.processSwappingWebViewAndDelegate(
                server: serverConfiguration,
                processPool: .processSwapping(backForwardCacheEnabled: false, webProcessCacheEnabled: false),
                siteIsolationEnabled: siteIsolationEnabled
            )
            let openedWebViews = OpenedWebViewRecorder(siteIsolationEnabled: siteIsolationEnabled)
            webView.uiDelegate = openedWebViews

            webView.load(URLRequest(url: try #require(URL(string: "https://example.com/a"))))
            try await navigationDelegate.waitForDidFinishNavigation()
            let processIdentifier = webView._webProcessIdentifier
            try await webView.callJavaScript { "window.open('https://example.com/b'); return undefined" }
            let popup = try await openedWebViews.nextOpenedWebView()
            defer { extendLifetime(popup) }
            #expect(popup.webView._webProcessIdentifier == processIdentifier)

            webView.load(URLRequest(url: try #require(URL(string: "https://apple.com/b"))))
            try await navigationDelegate.waitForDidFinishNavigation()
            let crossSiteProcessIdentifier = webView._webProcessIdentifier
            #expect(crossSiteProcessIdentifier != processIdentifier)

            let backForwardNavigationCount = Self.askForNewProcess(for: navigationDelegate)
            webView.goBack()
            try await navigationDelegate.waitForDidFinishNavigation()
            #expect(backForwardNavigationCount() == 1)
            #expect(webView._committedURL?.absoluteString == "https://example.com/a")
            #expect(webView._webProcessIdentifier != processIdentifier)
            #expect(webView._webProcessIdentifier != crossSiteProcessIdentifier)
            #expect(webView._webProcessIdentifier != 0)
            #expect(popup.webView._webProcessIdentifier == processIdentifier)

            if siteIsolationEnabled {
                navigationDelegate.decidePolicyForNavigationAction = nil
                webView.goForward()
                try await navigationDelegate.waitForDidFinishNavigation()
                webView.goBack()
                try await navigationDelegate.waitForDidFinishNavigation()
                #expect(webView._committedURL?.absoluteString == "https://example.com/a")
                #expect(webView._webProcessIdentifier != processIdentifier)
            }
        }
    }

    #if hasAttribute(diagnose)
    @diagnose(DeprecatedDeclaration, as: ignored, reason: "Intentionally uses a custom process pool")
    #endif
    @Test(arguments: [false, true])
    func navigateBackToOtherWebsiteDataStoreAskingForNewProcessUsesNewProcess(siteIsolationEnabled: Bool) async throws {
        var server = try Self.serverWithPagesAAndB()

        try await server.run { serverConfiguration in
            let (webView, navigationDelegate) = Self.processSwappingWebViewAndDelegate(
                server: serverConfiguration,
                processPool: .processSwapping(),
                siteIsolationEnabled: siteIsolationEnabled
            )

            webView.load(URLRequest(url: try #require(URL(string: "https://example.com/a"))))
            try await navigationDelegate.waitForDidFinishNavigation()
            let processIdentifier = webView._webProcessIdentifier
            try await webView.callJavaScript { "window.marker = 'a'" }

            webView.load(URLRequest(url: try #require(URL(string: "https://example.com/b"))))
            try await navigationDelegate.waitForDidFinishNavigation()
            #expect(webView._webProcessIdentifier == processIdentifier)

            let otherWebsiteDataStore = WKWebViewConfiguration(httpsProxyFor: serverConfiguration).websiteDataStore
            var backForwardNavigationCount = 0
            navigationDelegate.decidePolicyForNavigationActionWithPreferences = { navigationAction, preferences, decisionHandler in
                if navigationAction.navigationType == .backForward {
                    backForwardNavigationCount += 1
                    preferences._websiteDataStore = otherWebsiteDataStore
                }
                decisionHandler(_WKNavigationActionPolicyAllowInNewProcess, preferences)
            }
            webView.goBack()
            try await navigationDelegate.waitForDidFinishNavigation()
            #expect(backForwardNavigationCount == 1)
            #expect(webView._committedURL?.absoluteString == "https://example.com/a")
            #expect(webView._webProcessIdentifier != processIdentifier)
            #expect(webView._webProcessIdentifier != 0)
            #expect(try await webView.callJavaScript(returning: String.self) { "return typeof window.marker" } == "undefined")
            #expect(try await webView.callJavaScript(returning: String.self) { "return document.body.textContent" } == "a")
        }
    }

    #if hasAttribute(diagnose)
    @diagnose(DeprecatedDeclaration, as: ignored, reason: "Intentionally uses a custom process pool")
    #endif
    @Test(arguments: [false, true])
    func sameSiteNavigationAskingForNewProcessUsesNewProcess(siteIsolationEnabled: Bool) async throws {
        var server = try Self.serverWithPagesAAndB()

        try await server.run { serverConfiguration in
            let (webView, navigationDelegate) = Self.processSwappingWebViewAndDelegate(
                server: serverConfiguration,
                processPool: .processSwapping(),
                siteIsolationEnabled: siteIsolationEnabled
            )

            webView.load(URLRequest(url: try #require(URL(string: "https://example.com/a"))))
            try await navigationDelegate.waitForDidFinishNavigation()
            let firstProcessIdentifier = webView._webProcessIdentifier

            let backForwardNavigationCount = Self.askForNewProcess(for: navigationDelegate)
            webView.load(URLRequest(url: try #require(URL(string: "https://example.com/b"))))
            try await navigationDelegate.waitForDidFinishNavigation()
            #expect(backForwardNavigationCount() == 0)
            #expect(webView._webProcessIdentifier != firstProcessIdentifier)
            #expect(webView._webProcessIdentifier != 0)
        }
    }

    private static func serverWithPagesAAndB() throws -> HTTPServer {
        let pageshowScript = "<script>addEventListener('pageshow', event => { window.persisted = event.persisted })</script>"
        return try HTTPServer(protocol: .httpsProxy) {
            Route("/a") {
                pageshowScript + "a"
            }

            Route("/b") {
                pageshowScript + "b"
            }
        }
    }

    #if hasAttribute(diagnose)
    @diagnose(DeprecatedDeclaration, as: ignored, reason: "Intentionally uses a custom process pool")
    #endif
    private static func processSwappingWebViewAndDelegate(
        server: HTTPServer.Configuration,
        processPool: WKProcessPool,
        siteIsolationEnabled: Bool
    ) -> (webView: TestWKWebView, navigationDelegate: TestNavigationDelegate) {
        let configuration = WKWebViewConfiguration(httpsProxyFor: server)
        configuration.processPool = processPool
        return webViewAndDelegate(
            configuration: configuration,
            frame: CGRect(x: 0, y: 0, width: 800, height: 600),
            siteIsolationEnabled: siteIsolationEnabled
        )
    }

    private static func askForNewProcess(for navigationDelegate: TestNavigationDelegate) -> () -> Int {
        var backForwardNavigationCount = 0
        navigationDelegate.decidePolicyForNavigationAction = { navigationAction, decisionHandler in
            if navigationAction.navigationType == .backForward && navigationAction.targetFrame?.isMainFrame == true {
                backForwardNavigationCount += 1
            }
            decisionHandler(_WKNavigationActionPolicyAllowInNewProcess)
        }
        return { backForwardNavigationCount }
    }

    private static func markerAndPersisted(in webView: WKWebView) async throws -> String {
        try await webView.callJavaScript(returning: String.self) { "return `${window.marker} ${window.persisted}`" }
    }

    private static let crossOriginIsolation = [
        "Content-Type": "text/html",
        "Cross-Origin-Opener-Policy": "same-origin",
        "Cross-Origin-Embedder-Policy": "require-corp",
    ]

    #if hasAttribute(diagnose)
    @diagnose(DeprecatedDeclaration, as: ignored, reason: "Intentionally uses a custom process pool")
    #endif
    private static func crossOriginIsolationWebViewAndDelegate(
        server: HTTPServer.Configuration,
        processPool: WKProcessPool
    ) -> (webView: TestWKWebView, navigationDelegate: TestNavigationDelegate) {
        let configuration = WKWebViewConfiguration(httpsProxyFor: server)
        configuration.processPool = processPool
        configuration.enableCrossOriginOpenerAndEmbedderPolicies()
        configuration.setFeature("EnhancedSecurityEnabledByDefault", enabled: false)
        return webViewAndDelegate(
            configuration: configuration,
            frame: CGRect(x: 0, y: 0, width: 800, height: 600),
            siteIsolationEnabled: false
        )
    }

    private static let coopHeaderFields = ["Cross-Origin-Opener-Policy": "same-origin"]

    @RouteBuilder
    private static var coopRoutes: Route {
        Route("/coop", headerFields: coopHeaderFields) {
            "coop"
        }

        Route("/other") {
            "other"
        }

        Route("/other_coop", headerFields: coopHeaderFields) {
            "other coop"
        }
    }

    #if hasAttribute(diagnose)
    @diagnose(DeprecatedDeclaration, as: ignored, reason: "Intentionally uses a custom process pool")
    #endif
    private static func processSwappingProcessPool(backForwardCacheEnabled: Bool) -> WKProcessPool {
        .processSwapping(backForwardCacheEnabled: backForwardCacheEnabled, webProcessCacheEnabled: false)
    }

    #if hasAttribute(diagnose)
    @diagnose(DeprecatedDeclaration, as: ignored, reason: "Intentionally uses a custom process pool")
    #endif
    private static func terminate(_ processIdentifier: pid_t, in processPool: WKProcessPool) async throws {
        kill(processIdentifier, SIGKILL)
        try await waitForExit(processIdentifier)
        processPool._detectAndHandleTermination(forTesting: processIdentifier)
    }

    private static func waitForExit(_ processIdentifier: pid_t) async throws {
        try await waitForCondition("the process to exit") {
            !isProcessRunning(processIdentifier)
        }
    }

    private static func expectGoingBackLoadsCOOPPageInProvisionalProcess(
        webView: TestWKWebView,
        navigationDelegate: TestNavigationDelegate
    ) async throws {
        var provisionalProcessIdentifier: pid_t = 0
        navigationDelegate.didStartProvisionalNavigation = { webView, _ in
            provisionalProcessIdentifier = webView._provisionalWebProcessIdentifier
        }
        defer { navigationDelegate.didStartProvisionalNavigation = nil }

        webView.goBack()
        try await navigationDelegate.waitForDidFinishNavigation()

        #expect(webView.url == URL(string: "https://example.com/coop"))
        #expect(try await webView.callJavaScript(returning: String.self) { "return document.body.textContent" } == "coop")
        #expect(provisionalProcessIdentifier != 0)
        #expect(webView._webProcessIdentifier == provisionalProcessIdentifier)
    }

    // Going back to an item of a cross-origin isolated group without a cached page starts the load in an isolated process.
    // The response's Cross-Origin-Opener-Policy then moves the load to a new group in another process, so this checks the
    // process when the load starts rather than once it finishes.
    #if hasAttribute(diagnose)
    @diagnose(DeprecatedDeclaration, as: ignored, reason: "Intentionally uses a custom process pool")
    #endif
    private static func expectGoingBackStartsInCrossOriginIsolatedProcess(
        webView: TestWKWebView,
        navigationDelegate: TestNavigationDelegate,
        processPool: WKProcessPool,
        sourceLocation: SourceLocation = #_sourceLocation
    ) async throws {
        var startedInCrossOriginIsolatedProcess = false
        navigationDelegate.didStartProvisionalNavigation = { webView, _ in
            startedInCrossOriginIsolatedProcess = processPool.isCrossOriginIsolatedProcess(webView._provisionalWebProcessIdentifier)
        }
        defer { navigationDelegate.didStartProvisionalNavigation = nil }

        webView.goBack()
        try await navigationDelegate.waitForDidFinishNavigation()
        #expect(startedInCrossOriginIsolatedProcess, sourceLocation: sourceLocation)
    }

    private static func cachedPageWebViewAndDelegate(
        server: HTTPServer.Configuration
    ) -> (webView: TestWKWebView, navigationDelegate: TestNavigationDelegate) {
        let configuration = WKWebViewConfiguration(httpsProxyFor: server)
        configuration.setFeature("EnhancedSecurityEnabledByDefault", enabled: false)
        configuration.setFeature("EnhancedSecurityBaselineJITEnabled", enabled: false)
        return siteIsolatedWebViewAndDelegate(configuration: configuration)
    }

    private static func cachedPageServer() throws -> HTTPServer {
        try HTTPServer(protocol: .httpsProxy) {
            Route("/cached") {
                "cached"
            }

            Route("/next") {
                "next"
            }
        }
    }

    private static func loadPageAndNavigateAway(
        webView: TestWKWebView,
        navigationDelegate: TestNavigationDelegate,
        crossSite: Bool
    ) async throws -> pid_t {
        webView.load(URLRequest(url: try #require(URL(string: "https://example.com/cached"))))
        try await navigationDelegate.waitForDidFinishNavigation()
        let cachedPageProcessIdentifier = webView._webProcessIdentifier
        try await webView.callJavaScript { "window.marker = 'cached'; document.cookie = 'store=first'" }
        try #require(try await webView.callJavaScript(returning: String.self) { "return document.cookie" } == "store=first")

        let nextHost = crossSite ? "webkit.org" : "example.com"
        webView.load(URLRequest(url: try #require(URL(string: "https://\(nextHost)/next"))))
        try await navigationDelegate.waitForDidFinishNavigation()
        try #require(await !webView._topDocumentURLsInBackForwardCacheAtIndex(forTesting: -1).isEmpty)
        return cachedPageProcessIdentifier
    }

    private static func expectCachedPageLoadedAgain(in webView: TestWKWebView) async throws {
        #expect(try await webView.callJavaScript(returning: String.self) { "return typeof window.marker" } == "undefined")
        #expect(try await webView.callJavaScript(returning: String.self) { "return document.body.textContent" } == "cached")
    }
}

@MainActor
private final class HoldingURLSchemeHandler: NSObject, WKURLSchemeHandler {
    private(set) var task: (any WKURLSchemeTask)?
    private(set) var taskWasStopped = false

    func webView(_ webView: WKWebView, start urlSchemeTask: any WKURLSchemeTask) {
        task = urlSchemeTask
    }

    func webView(_ webView: WKWebView, stop urlSchemeTask: any WKURLSchemeTask) {
        if urlSchemeTask === task {
            taskWasStopped = true
        }
    }
}
