// Copyright (C) 2019-2026 Apple Inc. All rights reserved.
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

import Foundation
private import TestWebKitAPILibrary
private import TestWebKitAPILibrary.Helpers.cocoa.TestNavigationDelegate
private import TestWebKitAPILibrary.Helpers.cocoa.TestWKWebView
import Testing
import WebKit
private import WebKit_Private.WKUIDelegatePrivate
private import WebKit_Private._WKWebsiteDataStoreConfiguration

import struct Foundation.URL
import struct Swift.String

#if WTF_PLATFORM_MAC
private import AppKit
private import WebKit_Private.WKWebViewPrivateForTesting
#endif

// When a page needs more storage space than its origin's quota, WebKit asks the UI delegate of the page for more, but
// only if the page is visible or focused. These tests check when the delegate is asked, and what its decision does.

// Holds each request for more storage space that WebKit asks the UI delegate about, until the test decides it.
//
// WebKit asks about one request at a time across the whole UI process, and only asks about the next one once the
// current one is decided, so a request left undecided would hold up the requests of later tests. The decision handler
// also raises an exception if it's released without being called. Call `denyAllRequests()` in a `defer`, so that every
// request is decided even when the test fails part way through.
@MainActor
private final class QuotaUIDelegate: NSObject, WKUIDelegatePrivate {
    private struct Request {
        let currentQuota: UInt64
        let expectedUsage: UInt64
        let decisionHandler: (UInt64) -> Void
    }

    private(set) var requestCount = 0
    private var pendingRequests: [Request] = []
    private var holdsRequests = true

    func waitForRequest() async throws {
        try await waitForCondition("the UI delegate to be asked for more storage space", timeout: .seconds(10)) {
            !pendingRequests.isEmpty
        }
    }

    // Gives the oldest pending request the space it asked for.
    func grantRequest() throws {
        let request = try takeOldestRequest()
        request.decisionHandler(request.expectedUsage)
    }

    // Keeps the current quota for the oldest pending request.
    func denyRequest() throws {
        let request = try takeOldestRequest()
        request.decisionHandler(request.currentQuota)
    }

    // Also denies later requests as soon as they're made, because deciding a request lets WebKit ask about the next one.
    func denyAllRequests() {
        holdsRequests = false
        let requests = pendingRequests
        pendingRequests.removeAll()
        for request in requests {
            request.decisionHandler(request.currentQuota)
        }
    }

    // A decision handler can ask this delegate about the next request before it returns, so the request is removed first.
    private func takeOldestRequest() throws -> Request {
        let request = try requireNonNil(pendingRequests.first, "a pending request for more storage space")
        pendingRequests.removeFirst()
        return request
    }

    // swift-format-ignore: NoLeadingUnderscores
    func _webView(
        _ webView: WKWebView,
        decideDatabaseQuotaFor securityOrigin: WKSecurityOrigin,
        currentQuota: UInt64,
        currentOriginUsage: UInt64,
        currentDatabaseUsage: UInt64,
        expectedUsage: UInt64,
        decisionHandler: @escaping (UInt64) -> Void
    ) {
        requestCount += 1
        guard holdsRequests else {
            decisionHandler(currentQuota)
            return
        }

        pendingRequests.append(Request(currentQuota: currentQuota, expectedUsage: expectedUsage, decisionHandler: decisionHandler))
    }
}

// Puts 500 KB in Cache Storage once the page is visible, posting "start" when the put begins and then "pass" or "fail".
private let cacheStoragePutPage = """
    <script>
    async function doTest()
    {
        try {
            const cache = await window.caches.open("mycache");
            const promise = cache.put("http://example.org/test", new Response(new ArrayBuffer(1024 * 500)));
            window.webkit.messageHandlers.qt.postMessage("start");
            promise.then(() => {
                window.webkit.messageHandlers.qt.postMessage("pass");
            }, () => {
                window.webkit.messageHandlers.qt.postMessage("fail");
            });
        } catch (e) {
            window.webkit.messageHandlers.qt.postMessage("fail with exception " + e);
        }
    }

    window.onload = () => {
        if (document.visibilityState === 'visible')
            doTest();
        else {
            document.addEventListener("visibilitychange", function() {
                if (document.visibilityState === 'visible')
                    doTest();
            });
        }
    }
    </script>
    """

// Clears the ratios, so that the quota is this fixed size rather than a share of the volume's capacity.
private func useQuotaSmallerThanPut(_ configuration: _WKWebsiteDataStoreConfiguration) {
    configuration.perOriginStorageQuota = 400 * 1024
    configuration.totalQuotaRatio = nil
    configuration.originQuotaRatio = nil
}

// Waits for a same-document navigation that `body` starts, such as a load of a fragment of the current page.
@MainActor
private func waitForSameDocumentNavigation(in webView: WKWebView, startedBy body: () -> Void) async {
    let previousNavigationDelegate = webView.navigationDelegate
    let navigationDelegate = TestNavigationDelegate()
    webView.navigationDelegate = navigationDelegate
    defer {
        webView.navigationDelegate = previousNavigationDelegate
        extendLifetime(navigationDelegate)
    }

    await withCheckedContinuation { continuation in
        var resumed = false
        navigationDelegate.didSameDocumentNavigation = { _, _ in
            guard !resumed else {
                return
            }

            resumed = true
            continuation.resume()
        }

        body()
    }
}

// Detaches a TestWKWebView from its host window so HostWindowManager doesn't retain the view and its data store after a
// Swift Testing test ends.
@MainActor
private func closeTestWindow(_ webView: TestWKWebView) {
    #if WTF_PLATFORM_MAC
    webView.hostWindow()?.close()
    #endif
    webView.removeFromTestWindow()
}

// Each test uses its own data store, but the queue of requests that WebKit asks UI delegates about is shared by every
// web view in the process, so tests that hold requests run one at a time.
@MainActor
@Suite(.serialized, .timeLimit(.minutes(1)))
struct StorageQuotaDelegateTests {
    private static let webViewFrame = CGRect(x: 0, y: 0, width: 800, height: 600)

    #if WTF_PLATFORM_MAC
    // Hiding the view makes the page hidden without miniaturizing its window, which would animate the window into the
    // Dock, and bring the test app to the front when the window comes back.
    @Test
    func hiddenPageIsDeniedWithoutAsking() async throws {
        var server = try HTTPServer(protocol: .http) {
            Route("/") {
                """
                <script>
                async function test()
                {
                    try {
                        const cache = await window.caches.open("mycache");
                        const promise = cache.put("http://example.org/test", new Response(new ArrayBuffer(1024 * 1024)));
                        promise.then(() => {
                            window.webkit.messageHandlers.qt.postMessage("put succeeded");
                        }, () => {
                            window.webkit.messageHandlers.qt.postMessage("put failed");
                        });
                    } catch (e) {
                        window.webkit.messageHandlers.qt.postMessage("fail with exception " + e);
                    }
                }

                test();
                </script>
                """
            }
        }

        try await server.run { serverConfiguration in
            try await withTemporaryWebsiteDataStore(configure: useQuotaSmallerThanPut) { dataStore, _ in
                let configuration = WKWebViewConfiguration()
                configuration.websiteDataStore = dataStore
                let messages = ScriptMessageRecorder(addingTo: configuration, name: "qt")

                let webView = TestWKWebView(frame: Self.webViewFrame, configuration: configuration, addToWindow: true)
                let quotaDelegate = QuotaUIDelegate()
                defer {
                    quotaDelegate.denyAllRequests()
                    closeTestWindow(webView)
                    extendLifetime(webView)
                }
                webView.uiDelegate = quotaDelegate

                // The page's activity state is computed when its web content process launches, so there's no update
                // to wait for before the first load.
                webView.isHidden = true
                webView.load(URLRequest(url: serverConfiguration.address))
                expectEqual(try await messages.nextStringMessage(), "put failed")
                expectEqual(quotaDelegate.requestCount, 0)

                // Unlike adding the view to a window, unhiding it doesn't update the page's activity state right away.
                webView.isHidden = false
                await webView._doAfterActivityStateUpdate()

                webView.reload()
                try await quotaDelegate.waitForRequest()
                try quotaDelegate.grantRequest()
                expectEqual(try await messages.nextStringMessage(), "put succeeded")
            }
        }
    }
    #endif

    @Test
    func requestsFromTwoPagesAreDecidedOneAtATime() async throws {
        var server = try HTTPServer(protocol: .http) {
            Route("/") {
                cacheStoragePutPage
            }
        }

        try await server.run { serverConfiguration in
            try await withTemporaryWebsiteDataStore(configure: useQuotaSmallerThanPut) { dataStore, _ in
                let configuration = WKWebViewConfiguration()
                configuration.websiteDataStore = dataStore
                let messages = ScriptMessageRecorder(addingTo: configuration, name: "qt")

                let firstWebView = TestWKWebView(frame: Self.webViewFrame, configuration: configuration, addToWindow: true)
                let secondWebView = TestWKWebView(frame: Self.webViewFrame, configuration: configuration, addToWindow: true)
                let firstQuotaDelegate = QuotaUIDelegate()
                let secondQuotaDelegate = QuotaUIDelegate()
                defer {
                    firstQuotaDelegate.denyAllRequests()
                    secondQuotaDelegate.denyAllRequests()
                    closeTestWindow(firstWebView)
                    closeTestWindow(secondWebView)
                    extendLifetime(firstWebView)
                    extendLifetime(secondWebView)
                }
                firstWebView.uiDelegate = firstQuotaDelegate
                secondWebView.uiDelegate = secondQuotaDelegate

                firstWebView.load(URLRequest(url: serverConfiguration.address))
                try await firstQuotaDelegate.waitForRequest()

                // Both pages post to the same handler, so each page's "start" is read before the next step can make
                // another message. The second page has its own origin, and so its own quota.
                expectEqual(try await messages.nextStringMessage(), "start")
                secondWebView.load(URLRequest(url: serverConfiguration.localhostAddress))
                expectEqual(try await messages.nextStringMessage(), "start")
                expectEqual(secondQuotaDelegate.requestCount, 0)

                try firstQuotaDelegate.grantRequest()
                expectEqual(try await messages.nextStringMessage(), "pass")

                try await secondQuotaDelegate.waitForRequest()
                try secondQuotaDelegate.denyRequest()
                expectEqual(try await messages.nextStringMessage(), "fail")
            }
        }
    }

    // A denial applies until the page loads a new document, which a reload does.
    @Test
    func reloadAsksAgainAfterDenial() async throws {
        var server = try HTTPServer(protocol: .http) {
            Route("/") {
                cacheStoragePutPage
            }
        }

        try await server.run { serverConfiguration in
            try await withTemporaryWebsiteDataStore(configure: useQuotaSmallerThanPut) { dataStore, _ in
                let configuration = WKWebViewConfiguration()
                configuration.websiteDataStore = dataStore
                let messages = ScriptMessageRecorder(addingTo: configuration, name: "qt")

                let webView = TestWKWebView(frame: Self.webViewFrame, configuration: configuration, addToWindow: true)
                let quotaDelegate = QuotaUIDelegate()
                defer {
                    quotaDelegate.denyAllRequests()
                    closeTestWindow(webView)
                    extendLifetime(webView)
                }
                webView.uiDelegate = quotaDelegate

                webView.load(URLRequest(url: serverConfiguration.address))
                try await quotaDelegate.waitForRequest()
                try quotaDelegate.denyRequest()
                expectEqual(try await messages.nextStringMessage(), "start")
                expectEqual(try await messages.nextStringMessage(), "fail")

                webView.reload()
                try await quotaDelegate.waitForRequest()
                try quotaDelegate.grantRequest()
                expectEqual(try await messages.nextStringMessage(), "start")
                expectEqual(try await messages.nextStringMessage(), "pass")
                expectEqual(quotaDelegate.requestCount, 2)
            }
        }
    }

    // A same-document navigation keeps the document, so the denial still applies, and WebKit doesn't ask again.
    @Test
    func fragmentNavigationKeepsDenial() async throws {
        var server = try HTTPServer(protocol: .http) {
            Route("/main.html") {
                cacheStoragePutPage
            }
        }

        try await server.run { serverConfiguration in
            try await withTemporaryWebsiteDataStore(configure: useQuotaSmallerThanPut) { dataStore, _ in
                let configuration = WKWebViewConfiguration()
                configuration.websiteDataStore = dataStore
                let messages = ScriptMessageRecorder(addingTo: configuration, name: "qt")

                let webView = TestWKWebView(frame: Self.webViewFrame, configuration: configuration, addToWindow: true)
                let quotaDelegate = QuotaUIDelegate()
                defer {
                    quotaDelegate.denyAllRequests()
                    closeTestWindow(webView)
                    extendLifetime(webView)
                }
                webView.uiDelegate = quotaDelegate

                let pageURL = serverConfiguration.address.appending(path: "main.html")
                webView.load(URLRequest(url: pageURL))
                try await quotaDelegate.waitForRequest()
                try quotaDelegate.denyRequest()
                expectEqual(try await messages.nextStringMessage(), "start")
                expectEqual(try await messages.nextStringMessage(), "fail")

                let fragmentURL = try requireNonNil(URL(string: "#fragment", relativeTo: pageURL)?.absoluteURL)
                await waitForSameDocumentNavigation(in: webView) {
                    webView.load(URLRequest(url: fragmentURL))
                }

                try await webView.callJavaScript { "doTest()" }
                expectEqual(try await messages.nextStringMessage(), "start")
                expectEqual(try await messages.nextStringMessage(), "fail")
                expectEqual(quotaDelegate.requestCount, 1)
            }
        }
    }
}
