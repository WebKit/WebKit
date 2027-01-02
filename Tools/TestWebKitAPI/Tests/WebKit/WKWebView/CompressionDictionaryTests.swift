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
private import Network
private import TestWebKitAPILibrary
private import TestWebKitAPILibrary.Helpers.cocoa.TestNavigationDelegate
import Testing
import WebKit
private import WebKit_Private.WKPreferencesPrivate
private import WebKit_Private._WKFeature

import struct Foundation.URL
import struct Foundation.URLRequest
import struct Swift.String

// The dictionary and dictionary-compressed bodies from
// LayoutTests/imported/w3c/web-platform-tests/fetch/compression-dictionary/resources/compressed-data.py.
private let dictionary = "This is a test dictionary.\n"
private let decodedData = "This is compressed test data using a test dictionary"
private let availableDictionary = ":U5abz16WDg7b8KS93msLPpOB4Vbef1uRzoORYkJw9BY=:"
private let noDictionary = "no dictionary"

private let dcbData = Data([
    0xff, 0x44, 0x43, 0x42, 0x53, 0x96, 0x9b, 0xcf, 0x5e, 0x96, 0x0e, 0x0e, 0xdb, 0xf0, 0xa4, 0xbd, 0xde, 0x6b, 0x0b, 0x3e,
    0x93, 0x81, 0xe1, 0x56, 0xde, 0x7f, 0x5b, 0x91, 0xce, 0x83, 0x91, 0x62, 0x42, 0x70, 0xf4, 0x16, 0xa1, 0x98, 0x01, 0x80,
    0x62, 0xa4, 0x4c, 0x1d, 0xdf, 0x12, 0x84, 0x8c, 0xae, 0xc2, 0xca, 0x60, 0x22, 0x07, 0x6e, 0x81, 0x05, 0x14, 0xc9, 0xb7,
    0xc3, 0x44, 0x8e, 0xbc, 0x16, 0xe0, 0x15, 0x0e, 0xec, 0xc1, 0xee, 0x34, 0x33, 0x3e, 0x0d,
])

private let dczData = Data([
    0x5e, 0x2a, 0x4d, 0x18, 0x20, 0x00, 0x00, 0x00, 0x53, 0x96, 0x9b, 0xcf, 0x5e, 0x96, 0x0e, 0x0e, 0xdb, 0xf0, 0xa4, 0xbd,
    0xde, 0x6b, 0x0b, 0x3e, 0x93, 0x81, 0xe1, 0x56, 0xde, 0x7f, 0x5b, 0x91, 0xce, 0x83, 0x91, 0x62, 0x42, 0x70, 0xf4, 0x16,
    0x28, 0xb5, 0x2f, 0xfd, 0x24, 0x34, 0xf5, 0x00, 0x00, 0x98, 0x63, 0x6f, 0x6d, 0x70, 0x72, 0x65, 0x73, 0x73, 0x65, 0x64,
    0x61, 0x74, 0x61, 0x20, 0x75, 0x73, 0x69, 0x6e, 0x67, 0x03, 0x00, 0x59, 0xf9, 0x73, 0x54, 0x46, 0x27, 0x26, 0x10, 0x9e,
    0x99, 0xf2, 0xbc,
])

private func networkStackSupportsCompressionDictionaries() -> Bool {
    URLSession.responds(to: NSSelectorFromString("_supportsCompressionDictionary"))
}

/// Serves a dictionary for `/data/*` and responses compressed with it, and records the last request for each path.
@MainActor
private final class CompressionDictionaryServer {
    private(set) var requests: [String: HTTPServer.Connection.ReceivedRequest] = [:]
    var localhostOrigin: URL?

    func removeAllRequests() {
        requests.removeAll()
    }

    func respond(on connection: HTTPServer.Connection) async throws {
        do {
            while let request = try await connection.receiveRequest() {
                requests[request.path] = request
                try await respond(to: request, on: connection)
            }
        } catch is NWError {
            // The client can cancel a load and reset its connection once a response fails validation.
        }
    }

    private func respond(to request: HTTPServer.Connection.ReceivedRequest, on connection: HTTPServer.Connection) async throws {
        switch request.path {
        case "/":
            try await connection.send(headerFields: ["Content-Type": "text/html"], body: "<body></body>")

        case "/dictionary":
            try await connection.send(
                headerFields: [
                    "Content-Type": "text/plain",
                    "Cache-Control": "max-age=3600",
                    "Use-As-Dictionary": #"match="/data/*", id="dictionary \"one\"""#,
                ],
                body: dictionary
            )

        case "/data/dcb", "/data/dcz":
            guard request.headerField("Available-Dictionary") == availableDictionary else {
                try await sendText(noDictionary, on: connection)
                return
            }

            try await sendCompressedData(encoding: request.path == "/data/dcz" ? "dcz" : "dcb", on: connection)

        case "/unadvertised":
            // Compressed whether or not the request names the dictionary.
            try await sendCompressedData(encoding: "dcb", on: connection)

        case "/data/redirect-to-data":
            try await redirect(to: "/data/dcb", on: connection)

        case "/data/redirect-to-other":
            try await redirect(to: "/other", on: connection)

        case "/data/redirect-to-unadvertised":
            try await redirect(to: "/unadvertised", on: connection)

        case "/data/redirect-cross-origin":
            // The page is on 127.0.0.1, so localhost on the same port is another origin.
            let target = try requireNonNil(localhostOrigin).appending(path: "data/dcb").absoluteString
            try await redirect(to: target, on: connection)

        case "/other":
            try await sendText("other", on: connection)

        default:
            try await connection.send(statusCode: 404)
        }
    }

    private func sendText(_ text: String, on connection: HTTPServer.Connection) async throws {
        try await connection.send(headerFields: ["Content-Type": "text/plain", "Cache-Control": "no-store"], body: text)
    }

    private func sendCompressedData(encoding: String, on connection: HTTPServer.Connection) async throws {
        try await connection.send(
            headerFields: [
                "Content-Type": "text/plain",
                "Content-Encoding": encoding,
                "Cache-Control": "no-store",
                "Vary": "available-dictionary, accept-encoding",
            ],
            body: encoding == "dcz" ? dczData : dcbData
        )
    }

    private func redirect(to location: String, on connection: HTTPServer.Connection) async throws {
        try await connection.send(statusCode: 302, headerFields: ["Location": location, "Cache-Control": "no-store"])
    }
}

/// Loads the main page of a compression dictionary server, and runs a body with the web view showing it.
///
/// - Parameters:
///   - protocol: The protocol of the server.
///   - server: The server that responds to the web view's requests.
///   - body: The code to run while the page is loaded.
/// - Throws: Any error thrown while starting the server, while loading the page, or by `body`.
@MainActor
private func withCompressionDictionaryPage(
    protocol: HTTPServer.`Protocol` = .https,
    server: CompressionDictionaryServer,
    _ body: (WKWebView, TestNavigationDelegate, HTTPServer.Configuration) async throws -> Void
) async throws {
    // Dictionaries are kept in the HTTP disk cache, which an ephemeral session doesn't have, so each test gets its own
    // persistent data store instead of sharing the default one.
    try await withTemporaryWebsiteDataStore { dataStore, _ in
        var httpServer = try HTTPServer(protocol: `protocol`, connectionHandler: server.respond(on:))
        try await httpServer.run { serverConfiguration in
            server.localhostOrigin = serverConfiguration.localhostAddress
            let configuration = WKWebViewConfiguration()
            configuration.websiteDataStore = dataStore
            for feature in WKPreferences._features() where feature.key == "CompressionDictionaryEnabled" {
                configuration.preferences._setEnabled(true, for: feature)
            }

            let webView = WKWebView(frame: .zero, configuration: configuration)
            let navigationDelegate = TestNavigationDelegate()
            navigationDelegate.allowAnyTLSCertificate()
            webView.navigationDelegate = navigationDelegate

            // The web view holds its navigation delegate weakly, and every load needs it to accept the server's certificate.
            defer { extendLifetime((webView, navigationDelegate)) }

            webView.load(URLRequest(url: serverConfiguration.address))
            try await navigationDelegate.waitForDidFinishNavigation()

            try await body(webView, navigationDelegate, serverConfiguration)
        }
    }
}

@MainActor
private func fetchText(_ path: String, options: [String: Any] = [:], in webView: WKWebView) async throws -> String {
    try await webView.callJavaScript(returning: String.self, arguments: ["path": path, "options": options]) {
        """
        try {
            return await (await fetch(path, options)).text();
        } catch {
            return 'error';
        }
        """
    }
}

/// Fetches a path, and describes the response as its `Content-Encoding` and body size, or as `"error"` if the fetch fails.
@MainActor
private func fetchContentEncodingAndSize(_ path: String, in webView: WKWebView) async throws -> String {
    try await webView.callJavaScript(returning: String.self, arguments: ["path": path]) {
        """
        try {
            const response = await fetch(path);
            const body = await response.arrayBuffer();
            return `${response.headers.get('Content-Encoding')} ${body.byteLength}`;
        } catch {
            return 'error';
        }
        """
    }
}

@MainActor
private func registerDictionary(in webView: WKWebView) async throws {
    let fetchedDictionary = try await fetchText("/dictionary", in: webView)
    expectEqual(fetchedDictionary, dictionary)

    // The dictionary is stored once its load finishes, which can be after the page has the response.
    try await waitForCondition("the dictionary to be used for /data/dcb") {
        try await fetchText("/data/dcb", in: webView) != noDictionary
    }
}

@MainActor
@Suite(
    .serialized,
    .enabled(if: networkStackSupportsCompressionDictionaries(), "The network stack doesn't support compression dictionaries"),
    .timeLimit(.minutes(1))
)
struct CompressionDictionaryTests {
    @Test
    func decodeDCBAndDCZ() async throws {
        let server = CompressionDictionaryServer()
        try await withCompressionDictionaryPage(server: server) { webView, _, _ in
            try await registerDictionary(in: webView)

            for path in ["/data/dcb", "/data/dcz"] {
                let text = try await fetchText(path, in: webView)
                expectEqual(text, decodedData, "\(path)")

                let request = try requireNonNil(server.requests[path])
                expectEqual(request.headerField("Available-Dictionary"), availableDictionary, "\(path)")
                expectEqual(request.headerField("Dictionary-ID"), #""dictionary \"one\"""#, "\(path)")

                let acceptEncoding = request.headerField("Accept-Encoding") ?? ""
                expectTrue(acceptEncoding.contains("dcb"), "\(path): \(acceptEncoding)")
                expectTrue(acceptEncoding.contains("dcz"), "\(path): \(acceptEncoding)")
            }
        }
    }

    @Test
    func sameOriginRedirectToMatchingURL() async throws {
        let server = CompressionDictionaryServer()
        try await withCompressionDictionaryPage(server: server) { webView, _, _ in
            try await registerDictionary(in: webView)
            server.removeAllRequests()

            let text = try await fetchText("/data/redirect-to-data", in: webView)
            expectEqual(text, decodedData)
            expectEqual(server.requests["/data/redirect-to-data"]?.headerField("Available-Dictionary"), availableDictionary)
            expectEqual(server.requests["/data/dcb"]?.headerField("Available-Dictionary"), availableDictionary)
        }
    }

    @Test
    func sameOriginRedirectToNonMatchingURL() async throws {
        let server = CompressionDictionaryServer()
        try await withCompressionDictionaryPage(server: server) { webView, _, _ in
            try await registerDictionary(in: webView)
            server.removeAllRequests()

            // CFNetwork keeps the headers on a same-origin redirect, but /other does not match the dictionary.
            let text = try await fetchText("/data/redirect-to-other", in: webView)
            expectEqual(text, "other")
            expectEqual(server.requests["/data/redirect-to-other"]?.headerField("Available-Dictionary"), availableDictionary)

            let other = try requireNonNil(server.requests["/other"])
            expectNil(other.headerField("Available-Dictionary"))
            expectNil(other.headerField("Dictionary-ID"))
        }
    }

    @Test
    func crossOriginRedirect() async throws {
        let server = CompressionDictionaryServer()
        try await withCompressionDictionaryPage(server: server) { webView, _, _ in
            try await registerDictionary(in: webView)
            server.removeAllRequests()

            // The dictionary was registered for https://127.0.0.1, so nothing matches after the redirect to https://localhost.
            let text = try await fetchText("/data/redirect-cross-origin", options: ["mode": "no-cors"], in: webView)
            expectEqual(text, "")
            expectEqual(server.requests["/data/redirect-cross-origin"]?.headerField("Available-Dictionary"), availableDictionary)

            let redirected = try requireNonNil(server.requests["/data/dcb"])
            expectNil(redirected.headerField("Available-Dictionary"))
            expectNil(redirected.headerField("Dictionary-ID"))
        }
    }

    @Test
    func dictionaryNotAdvertisedByWebKit() async throws {
        let server = CompressionDictionaryServer()
        try await withCompressionDictionaryPage(server: server) { webView, navigationDelegate, serverConfiguration in
            try await registerDictionary(in: webView)

            // Available-Dictionary is a forbidden Fetch header, so send it on a native navigation request for a URL that
            // WebKit has no dictionary for. CFNetwork asks for the dictionary when the dcb response arrives, and the load
            // must fail rather than deliver the still-compressed body.
            var request = URLRequest(url: serverConfiguration.address.appending(path: "unadvertised"))
            request.setValue(availableDictionary, forHTTPHeaderField: "Available-Dictionary")
            webView.load(request)
            _ = await navigationDelegate.waitForDidFailProvisionalNavigation()
            expectEqual(server.requests["/unadvertised"]?.headerField("Available-Dictionary"), availableDictionary)
        }
    }

    @Test
    func unsolicitedDCBKeepsContentEncoding() async throws {
        let server = CompressionDictionaryServer()
        try await withCompressionDictionaryPage(server: server) { webView, _, _ in
            try await registerDictionary(in: webView)

            // /unadvertised does not match the dictionary, so its request names no dictionary, whether it is loaded
            // directly or after a redirect from a URL that matches. Nothing decodes the dcb body, so the response must
            // keep its Content-Encoding rather than hand the page the encoded body as if it were decoded.
            for path in ["/unadvertised", "/data/redirect-to-unadvertised"] {
                server.removeAllRequests()

                let response = try await fetchContentEncodingAndSize(path, in: webView)
                expectEqual(response, "dcb \(dcbData.count)", "\(path)")

                if path == "/data/redirect-to-unadvertised" {
                    expectEqual(server.requests[path]?.headerField("Available-Dictionary"), availableDictionary)
                }

                let unadvertised = try requireNonNil(server.requests["/unadvertised"], "\(path)")
                expectNil(unadvertised.headerField("Available-Dictionary"), "\(path)")
                expectNil(unadvertised.headerField("Dictionary-ID"), "\(path)")
            }
        }
    }

    @Test
    func dictionaryNotAdvertisedOverLoopbackHTTP() async throws {
        let server = CompressionDictionaryServer()
        try await withCompressionDictionaryPage(protocol: .http, server: server) { webView, _, _ in
            // 127.0.0.1 is potentially trustworthy, but CFNetwork rejects Available-Dictionary on a request that is not https, so
            // WebKit must not send it. The page gets the uncompressed fallback, not a failed load.
            let fetchedDictionary = try await fetchText("/dictionary", in: webView)
            expectEqual(fetchedDictionary, dictionary)

            // Wait as long as WebKit would take to store a dictionary, had it accepted one over http.
            try await Task.sleep(for: .milliseconds(500))

            let text = try await fetchText("/data/dcb", in: webView)
            expectEqual(text, noDictionary)

            let request = try requireNonNil(server.requests["/data/dcb"])
            expectNil(request.headerField("Available-Dictionary"))
            expectNil(request.headerField("Dictionary-ID"))
        }
    }
}
