// Copyright (C) 2021-2026 Apple Inc. All rights reserved.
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

#if HAVE_CFNETWORK_NSURLSESSION_HSTS_WITH_UNTRUSTED_ROOT

import CoreGraphics
import Foundation
private import TestWebKitAPILibrary
private import TestWebKitAPILibrary.Helpers.cocoa.TestNavigationDelegate
import Testing
import WebKit
private import WebKit_Private.WKWebViewPrivate
private import WebKit_Private.WKWebsiteDataStorePrivate
private import WebKit_Private._WKWebsiteDataStoreConfiguration

import struct Foundation.URL
import struct Foundation.URLRequest
import struct Swift.String

@MainActor
struct HSTSTests {
    private func withHSTSWebView(
        httpServer: inout HTTPServer,
        sourceLocation: SourceLocation = #_sourceLocation,
        body: (WKWebView, TestNavigationDelegate, AlertRecorder) async throws -> Void
    ) async throws {
        var httpsServer = try HTTPServer(protocol: .httpsProxy) {
            Route("/", headerFields: ["Strict-Transport-Security": "max-age=31536000"])
        }

        try await httpsServer.run { httpsConfiguration in
            try await httpServer.run { httpConfiguration in
                let storeConfiguration = _WKWebsiteDataStoreConfiguration(nonPersistentConfiguration: ())
                storeConfiguration.httpsProxy = httpsConfiguration.httpsProxy
                storeConfiguration.httpProxy = httpConfiguration.address
                storeConfiguration.allowsServerPreconnect = false
                storeConfiguration.allowsHSTSWithUntrustedRootCertificate = true

                let dataStore = WKWebsiteDataStore._store(with: storeConfiguration)
                dataStore._resourceLoadStatisticsEnabled = true

                let viewConfiguration = WKWebViewConfiguration()
                viewConfiguration.websiteDataStore = dataStore

                let webView = WKWebView(frame: CGRect(x: 0, y: 0, width: 100, height: 100), configuration: viewConfiguration)
                let navigationDelegate = TestNavigationDelegate()
                let alerts = AlertRecorder()
                defer { extendLifetime((webView, navigationDelegate, alerts)) }

                var authenticationMethods: [String] = []
                navigationDelegate.didReceiveAuthenticationChallenge = { _, challenge, completionHandler in
                    authenticationMethods.append(challenge.protectionSpace.authenticationMethod)
                    completionHandler(.useCredential, challenge.protectionSpace.serverTrust.map(URLCredential.init(trust:)))
                }
                webView.navigationDelegate = navigationDelegate
                webView.uiDelegate = alerts

                try await body(webView, navigationDelegate, alerts)

                #expect(!authenticationMethods.isEmpty, sourceLocation: sourceLocation)
                #expect(
                    authenticationMethods.allSatisfy { $0 == NSURLAuthenticationMethodServerTrust },
                    sourceLocation: sourceLocation
                )
            }
        }
    }

    @Test
    func basic() async throws {
        var httpServer = try HTTPServer(protocol: .http) {
            Route("http://example.com/", headerFields: ["Strict-Transport-Security": "max-age=31536000"]) {
                "hi"
            }
        }

        let httpRequest = URLRequest(url: try #require(URL(string: "http://example.com/")))
        let httpsRequest = URLRequest(url: try #require(URL(string: "https://example.com/")))

        try await withHSTSWebView(httpServer: &httpServer) { webView, navigationDelegate, _ in
            webView.load(httpRequest)
            try await navigationDelegate.waitForDidFinishNavigation()
            #expect(webView.url?.absoluteString == "http://example.com/")

            webView.reload()
            try await navigationDelegate.waitForDidFinishNavigation()
            #expect(webView.url?.absoluteString == "http://example.com/")

            webView.load(httpsRequest)
            try await navigationDelegate.waitForDidFinishNavigation()
            #expect(webView.url?.absoluteString == "https://example.com/")

            webView.load(httpRequest)
            try await navigationDelegate.waitForDidFinishNavigation()
            #expect(webView.url?.absoluteString == "https://example.com/")
        }
    }

    @Test
    func thirdPartyFetch() async throws {
        let html = """
            <script>
            async function doTest() {
              const response = await fetch('http://example.com/');
              alert(await response.text() + (response.redirected ? ', redirected' : ', not redirected'));
            }
            doTest();
            </script>
            """

        var httpServer = try HTTPServer(protocol: .http) {
            Route("http://example.com/", headerFields: ["Access-Control-Allow-Origin": "http://example.org"]) {
                "hi"
            }
            Route("http://example.org/") {
                html
            }
        }

        let httpsURL = try #require(URL(string: "https://example.com/"))
        let exampleOrgURL = try #require(URL(string: "http://example.org/"))

        try await withHSTSWebView(httpServer: &httpServer) { webView, navigationDelegate, alerts in
            webView.load(URLRequest(url: httpsURL))
            try await navigationDelegate.waitForDidFinishNavigation()
            #expect(webView.url?.absoluteString == "https://example.com/")

            webView.load(URLRequest(url: exampleOrgURL))
            try await navigationDelegate.waitForDidFinishNavigation()
            let alert = try await alerts.nextAlert()
            #expect(alert == "hi, not redirected")
        }

        #expect(httpServer.totalRequests == 2)
    }

    @Test
    func thirdParty() async throws {
        let html = """
            <script>
            var xhr = new XMLHttpRequest();
            xhr.open('GET', 'http://example.com/');
            xhr.onreadystatechange = function () { if (xhr.readyState == 4) { alert(xhr.responseURL + ' ' + xhr.responseText) } };
            xhr.send();
            </script>
            """

        var httpServer = try HTTPServer(protocol: .http) {
            Route("http://example.com/", headerFields: ["Access-Control-Allow-Origin": "http://example.org"]) {
                "hi"
            }
            Route("http://example.org/") {
                html
            }
        }

        let httpsURL = try #require(URL(string: "https://example.com/"))
        let exampleOrgURL = try #require(URL(string: "http://example.org/"))

        try await withHSTSWebView(httpServer: &httpServer) { webView, navigationDelegate, alerts in
            webView.load(URLRequest(url: httpsURL))
            try await navigationDelegate.waitForDidFinishNavigation()
            #expect(webView.url?.absoluteString == "https://example.com/")

            webView.load(URLRequest(url: exampleOrgURL))
            try await navigationDelegate.waitForDidFinishNavigation()
            let alert = try await alerts.nextAlert()
            #expect(alert == "http://example.com/ hi")
        }

        #expect(httpServer.totalRequests == 2)
    }

    @Test
    func crossOriginRedirect() async throws {
        var httpServer = try HTTPServer(protocol: .http) {
            Route("http://example.com/") {
                "hi"
            }
            Route("http://example.org/", statusCode: 301, headerFields: ["Location": "http://example.com/"])
        }

        let httpsURL = try #require(URL(string: "https://example.com/"))
        let exampleOrgURL = try #require(URL(string: "http://example.org/"))

        try await withHSTSWebView(httpServer: &httpServer) { webView, navigationDelegate, _ in
            webView.load(URLRequest(url: httpsURL))
            try await navigationDelegate.waitForDidFinishNavigation()
            #expect(webView.url?.absoluteString == "https://example.com/")

            webView.load(URLRequest(url: exampleOrgURL))
            try await navigationDelegate.waitForDidFinishNavigation()
            #expect(webView.url?.absoluteString == "https://example.com/")
        }

        #expect(httpServer.totalRequests == 1)
    }

    // FIXME: Resolve rdar://108167361 and re-enable on macOS Release.
    #if WTF_PLATFORM_MAC && !ASSERT_ENABLED
    @Test(.disabled("rdar://108167361"))
    #else
    @Test
    #endif
    func preconnect() async throws {
        var waitingForPreconnect = false
        var didPreconnect = false
        var plaintextConnections = 0
        var plaintextServer = try HTTPServer(protocol: .http) { _ in
            plaintextConnections += 1
        }
        var server = try HTTPServer(protocol: .httpsProxy) { connection in
            if waitingForPreconnect {
                didPreconnect = true
                return
            }

            guard try await connection.receiveRequestPath() != nil else {
                return
            }

            let response = """
                HTTP/1.1 200 OK\r\n\
                Content-Length: 3\r\n\
                Connection: close\r\n\
                Strict-Transport-Security: max-age=31536000\r\n\
                \r\n\
                hi!
                """
            try await connection.send(response)
        }

        let httpsURL = try #require(URL(string: "https://example.com/"))
        let httpURL = try #require(URL(string: "http://example.com/"))

        try await server.run { configuration in
            try await plaintextServer.run { plaintextConfiguration in
                let storeConfiguration = _WKWebsiteDataStoreConfiguration(nonPersistentConfiguration: ())
                storeConfiguration.httpsProxy = configuration.httpsProxy
                storeConfiguration.httpProxy = plaintextConfiguration.address
                storeConfiguration.allowsHSTSWithUntrustedRootCertificate = true

                let viewConfiguration = WKWebViewConfiguration()
                viewConfiguration.websiteDataStore = WKWebsiteDataStore._store(with: storeConfiguration)

                let webView = WKWebView(frame: .zero, configuration: viewConfiguration)
                let navigationDelegate = TestNavigationDelegate()
                defer { extendLifetime((webView, navigationDelegate)) }

                var authenticationMethods: [String] = []
                navigationDelegate.didReceiveAuthenticationChallenge = { _, challenge, completionHandler in
                    authenticationMethods.append(challenge.protectionSpace.authenticationMethod)
                    completionHandler(.useCredential, challenge.protectionSpace.serverTrust.map(URLCredential.init(trust:)))
                }
                webView.navigationDelegate = navigationDelegate

                webView.load(URLRequest(url: httpsURL))
                try await navigationDelegate.waitForDidFinishNavigation()

                await configuration.terminateAllConnections()
                waitingForPreconnect = true

                webView._preconnect(toServer: httpURL)
                try await waitForCondition("HSTS preconnect to HTTPS proxy", timeout: .seconds(10)) {
                    didPreconnect
                }

                #expect(plaintextConnections == 0)
                #expect(!authenticationMethods.isEmpty)
                #expect(authenticationMethods.allSatisfy { $0 == NSURLAuthenticationMethodServerTrust })
            }
        }
    }
}

#endif // HAVE_CFNETWORK_NSURLSESSION_HSTS_WITH_UNTRUSTED_ROOT
