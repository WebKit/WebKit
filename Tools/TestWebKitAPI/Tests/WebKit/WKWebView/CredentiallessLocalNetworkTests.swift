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

import Foundation
private import TestWebKitAPILibrary
private import TestWebKitAPILibrary.Helpers.cocoa.TestNavigationDelegate
private import TestWebKitAPILibrary.Helpers.cocoa.WKWebViewConfigurationExtras
import Testing
import WebKit
private import WebKit_Private.WKWebViewPrivate
private import WebKit_Private.WKWebsiteDataStorePrivate
private import WebKit_Private._WKWebsiteDataStoreConfiguration

import struct Foundation.URL
import struct Foundation.URLRequest
import struct Swift.String

// Omitting credentials doesn't protect a resource that relies on its network position, so until Local Network Access
// is enabled, a credentialless document needs CORP for a response from a less public address space than its own.
//
// Every server listens on a loopback address, so the page server's port is overridden to be public.
@MainActor
struct CredentiallessLocalNetworkTests {
    enum Policy: CaseIterable, Sendable, CustomTestStringConvertible {
        case crossOriginEmbedderPolicy
        case documentIsolationPolicy

        var headerFields: [String: String] {
            switch self {
            case .crossOriginEmbedderPolicy:
                ["Content-Type": "text/html", "Cross-Origin-Embedder-Policy": "credentialless"]
            case .documentIsolationPolicy:
                ["Content-Type": "text/html", "Document-Isolation-Policy": "isolate-and-credentialless"]
            }
        }

        // Document-Isolation-Policy requires site isolation.
        var siteIsolationEnabled: Bool {
            self == .documentIsolationPolicy
        }

        var testDescription: String {
            switch self {
            case .crossOriginEmbedderPolicy: "Cross-Origin-Embedder-Policy"
            case .documentIsolationPolicy: "Document-Isolation-Policy"
            }
        }
    }

    @Test(arguments: Policy.allCases)
    func lessPublicResponseWithoutCORPIsBlocked(policy: Policy) async throws {
        #expect(try await Self.fetchResult(policy: policy) == "blocked")
    }

    @Test(arguments: Policy.allCases)
    func lessPublicResponseWithCORPLoads(policy: Policy) async throws {
        let result = try await Self.fetchResult(
            policy: policy,
            targetHeaderFields: ["Cross-Origin-Resource-Policy": "cross-origin"]
        )
        #expect(result == "loaded")
    }

    @Test(arguments: Policy.allCases)
    func equallyPublicResponseWithoutCORPLoads(policy: Policy) async throws {
        #expect(try await Self.fetchResult(policy: policy, targetIsPublic: true) == "loaded")
    }

    // The service worker omits credentials, so only the address space of the response it passes through requires CORP.
    @Test(arguments: [false, true])
    func responseFromServiceWorker(targetIsPublic: Bool) async throws {
        var targetServer = try HTTPServer(protocol: .http) {
            Route("/target") { "target" }
        }
        var pageServer = try HTTPServer(protocol: .http) {
            Route("/page", headerFields: Policy.crossOriginEmbedderPolicy.headerFields)
            Route("/sw.js", headerFields: ["Content-Type": "text/javascript"]) {
                """
                self.onactivate = (event) => event.waitUntil(self.clients.claim());
                self.onfetch = (event) => event.respondWith(fetch(event.request.url, { mode: 'no-cors', credentials: 'omit' }));
                """
            }
        }

        try await targetServer.run { target in
            try await pageServer.run { page in
                let publicPorts = targetIsPublic ? [page.port, target.port] : [page.port]
                let (webView, navigationDelegate) = try await Self.loadPage(
                    page.address.appending(path: "page"),
                    policy: .crossOriginEmbedderPolicy,
                    publicPorts: publicPorts
                )
                defer { extendLifetime(navigationDelegate) }

                try await webView.callJavaScript {
                    """
                    await navigator.serviceWorker.register('/sw.js');
                    if (!navigator.serviceWorker.controller)
                        await new Promise((resolve) => navigator.serviceWorker.oncontrollerchange = resolve);
                    """
                }

                let result = try await Self.fetchNoCORS(target.address.appending(path: "target"), in: webView)
                #expect(result == (targetIsPublic ? "loaded" : "blocked"))
            }
        }
    }

    // A proxy is the only address a response through it has, so a credentialless document behind one doesn't need
    // CORP for every response.
    @Test
    func proxiedResponseWithoutCORPLoads() async throws {
        var server = try HTTPServer(protocol: .httpsProxy) {
            Route("/page", headerFields: Policy.crossOriginEmbedderPolicy.headerFields)
            Route("/target") { "target" }
        }

        try await server.run { serverConfiguration in
            let configuration = WKWebViewConfiguration(httpsProxyFor: serverConfiguration)
            configuration.setFeature("CrossOriginEmbedderPolicyCredentiallessEnabled", enabled: true)
            let (webView, navigationDelegate) = webViewAndDelegate(configuration: configuration, siteIsolationEnabled: false)
            defer { extendLifetime(navigationDelegate) }

            webView.load(URLRequest(url: try #require(URL(string: "https://example.com/page"))))
            try await navigationDelegate.waitForDidFinishNavigation()

            let result = try await Self.fetchNoCORS(try #require(URL(string: "https://webkit.org/target")), in: webView)
            #expect(result == "loaded")
        }
    }

    // Like its certificate, the address space of a service worker comes from the connection rather than the script,
    // so an update installs a new worker when it changes.
    @Test
    func serviceWorkerIsUpdatedWhenItsAddressSpaceChanges() async throws {
        var server = try HTTPServer(protocol: .http) {
            Route("/page", headerFields: ["Content-Type": "text/html"])
            Route("/sw.js", headerFields: ["Content-Type": "text/javascript"]) { "self.oninstall = null;" }
        }

        try await server.run { page in
            try await withTemporaryDirectory(prefix: "WebsiteData") { directory in
                let pageURL = page.address.appending(path: "page")

                let publicConfiguration = WKWebViewConfiguration._test_configuration(
                    withWebsiteDataStore: _WKWebsiteDataStoreConfiguration(directory: directory),
                    ipAddressSpaceOverrides: "127.0.0.1:\(page.port)=public"
                )
                try await Self.withLoadedPage(pageURL, configuration: publicConfiguration) { webView in
                    try await webView.callJavaScript {
                        "await navigator.serviceWorker.register('/sw.js'); await navigator.serviceWorker.ready;"
                    }
                }

                let loopbackConfiguration = WKWebViewConfiguration()
                loopbackConfiguration.websiteDataStore = WKWebsiteDataStore._store(
                    with: _WKWebsiteDataStoreConfiguration(directory: directory)
                )
                try await Self.withLoadedPage(pageURL, configuration: loopbackConfiguration) { webView in
                    let updated = try await webView.callJavaScript(returning: Bool.self) {
                        """
                        const registration = await navigator.serviceWorker.ready;
                        const active = registration.active;
                        await registration.update();
                        return !!(registration.installing || registration.waiting) || registration.active !== active;
                        """
                    }
                    #expect(updated)
                }
            }
        }
    }

    // Stores the service worker registrations and terminates the Networking process afterward, so that another data
    // store can use the same directory.
    private static func withLoadedPage(
        _ url: URL,
        configuration: WKWebViewConfiguration,
        _ body: (TestWKWebView) async throws -> Void
    ) async throws {
        let dataStore = configuration.websiteDataStore
        dataStore._resourceLoadStatisticsEnabled = false
        let (webView, navigationDelegate) = webViewAndDelegate(configuration: configuration, siteIsolationEnabled: false)
        defer {
            webView._close()
            dataStore._terminateNetworkProcess()
            extendLifetime(navigationDelegate)
        }

        webView.load(URLRequest(url: url))
        try await navigationDelegate.waitForDidFinishNavigation()
        try await body(webView)
        await dataStore._storeServiceWorkerRegistrations()
    }

    private static func fetchResult(
        policy: Policy,
        targetHeaderFields: [String: String] = [:],
        targetIsPublic: Bool = false
    ) async throws -> String {
        var targetServer = try HTTPServer(protocol: .http) {
            Route("/target", headerFields: targetHeaderFields) { "target" }
        }
        var pageServer = try HTTPServer(protocol: .http) {
            Route("/page", headerFields: policy.headerFields)
        }

        return try await targetServer.run { target in
            try await pageServer.run { page in
                let (webView, navigationDelegate) = try await loadPage(
                    page.address.appending(path: "page"),
                    policy: policy,
                    publicPorts: targetIsPublic ? [page.port, target.port] : [page.port]
                )
                defer { extendLifetime(navigationDelegate) }

                return try await fetchNoCORS(target.address.appending(path: "target"), in: webView)
            }
        }
    }

    private static func loadPage(
        _ url: URL,
        policy: Policy,
        publicPorts: [Int]
    ) async throws -> (webView: TestWKWebView, navigationDelegate: TestNavigationDelegate) {
        let overrides = publicPorts.map { "127.0.0.1:\($0)=public" }.joined(separator: ",")
        let configuration = WKWebViewConfiguration._test_configuration(
            withWebsiteDataStore: _WKWebsiteDataStoreConfiguration(nonPersistentConfiguration: ()),
            ipAddressSpaceOverrides: overrides
        )
        configuration.setFeature("CrossOriginEmbedderPolicyCredentiallessEnabled", enabled: true)
        let (webView, navigationDelegate) = webViewAndDelegate(
            configuration: configuration,
            siteIsolationEnabled: policy.siteIsolationEnabled
        )

        webView.load(URLRequest(url: url))
        try await navigationDelegate.waitForDidFinishNavigation()
        return (webView, navigationDelegate)
    }

    private static func fetchNoCORS(_ url: URL, in webView: WKWebView) async throws -> String {
        try await webView.callJavaScript(returning: String.self, arguments: ["url": url.absoluteString]) {
            """
            try {
                await fetch(url, { mode: 'no-cors' });
                return 'loaded';
            } catch {
                return 'blocked';
            }
            """
        }
    }
}
