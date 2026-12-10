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

#if ENABLE_WK_WEB_EXTENSIONS

import Foundation
private import TestWebKitAPILibrary
import Testing
import WebKit
private import WebKit_Private.WKFrameInfoPrivate
private import WebKit_Private.WKWebExtensionPrivate
private import WebKit_Private.WKWebViewPrivate
private import WebKit_Private._WKFrameTreeNode

import struct Foundation.URL
import struct Swift.String

@MainActor
struct SiteIsolationWebExtensionTests {
    @Test
    func webAccessibleResourceLoadsInCrossSiteIframeWhenExtensionLoadsAfterPage() async throws {
        var server = try HTTPServer(protocol: .httpsProxy) {
            Route("/mainframe") {
                "<iframe src='https://webkit.org/iframe'></iframe>"
            }

            Route("/iframe") {
                "<body>subframe text</body>"
            }
        }

        let manifest: [String: Any] = [
            "manifest_version": 3,
            "web_accessible_resources": [
                [
                    "resources": ["resource.txt"],
                    "matches": ["<all_urls>"],
                ]
            ],
        ]

        try await server.run { serverConfiguration in
            let controller = WKWebExtensionController(configuration: .nonPersistent())
            let configuration = WKWebViewConfiguration(httpsProxyFor: serverConfiguration)
            configuration.webExtensionController = controller

            let (webView, navigationDelegate) = siteIsolatedWebViewAndDelegate(configuration: configuration)
            webView.load(URLRequest(url: try #require(URL(string: "https://example.com/mainframe"))))
            try await navigationDelegate.waitForDidFinishNavigation()

            let webExtension = try #require(WKWebExtension(manifestDictionary: manifest, resources: ["resource.txt": "extension resource"]))
            let context = WKWebExtensionContext(for: webExtension)
            try controller.load(context)

            let childFrame = try #require(await webView.firstChildFrame)
            let resourceText = try await webView.callJavaScript(
                returning: String.self,
                in: childFrame,
                arguments: ["url": context.baseURL.appending(path: "resource.txt").absoluteString]
            ) {
                "return await (await fetch(url)).text()"
            }
            #expect(resourceText == "extension resource")
        }
    }

    @Test
    func contentScriptMatchesAboutBlankFrameWhoseParentIsInAnotherProcess() async throws {
        let result = try await loadAboutBlankFrameWhoseParentIsInAnotherProcess(matchPattern: "*://webkit.org/*", matchAboutBlank: true)
        #expect(result.injected == "true")
        #expect(result.backgroundColor == "rgb(0, 128, 0)")
    }

    @Test
    func contentScriptSkipsAboutBlankFrameWhoseParentOriginDoesNotMatch() async throws {
        let result = try await loadAboutBlankFrameWhoseParentIsInAnotherProcess(matchPattern: "*://example.org/*", matchAboutBlank: true)
        #expect(result.injected == "not injected")
        #expect(result.backgroundColor == "rgba(0, 0, 0, 0)")
    }

    @Test
    func contentScriptSkipsAboutBlankWithoutMatchAboutBlank() async throws {
        let result = try await loadAboutBlankFrameWhoseParentIsInAnotherProcess(matchPattern: "*://webkit.org/*", matchAboutBlank: false)
        #expect(result.injected == "not injected")
        #expect(result.backgroundColor == "rgba(0, 0, 0, 0)")
    }

    private func loadAboutBlankFrameWhoseParentIsInAnotherProcess(
        matchPattern: String,
        matchAboutBlank: Bool
    ) async throws -> (injected: String, backgroundColor: String) {
        var server = try HTTPServer(protocol: .httpsProxy) {
            Route("/mainframe") {
                "<iframe src='https://webkit.org/iframe'></iframe>"
            }

            Route("/iframe") {
                "<iframe src='https://webkit.org/nested'></iframe>"
            }

            Route("/nested") {
                "<body>nested text</body>"
            }
        }

        let manifest: [String: Any] = [
            "manifest_version": 3,
            "content_scripts": [
                [
                    "matches": [matchPattern],
                    "match_about_blank": matchAboutBlank,
                    "all_frames": true,
                    "js": ["content.js"],
                    "css": ["content.css"],
                ]
            ],
        ]

        let resources: [String: Any] = [
            "content.js": "document.documentElement.dataset.injected = 'true'",
            "content.css": "body { background-color: rgb(0, 128, 0) !important; }",
        ]

        var result = (injected: "", backgroundColor: "")

        try await server.run { serverConfiguration in
            let controller = WKWebExtensionController(configuration: .nonPersistent())
            let webExtension = try #require(WKWebExtension(manifestDictionary: manifest, resources: resources))
            let context = WKWebExtensionContext(for: webExtension)
            context.hasAccessToPrivateData = true
            try controller.load(context)
            context.setPermissionStatus(.grantedExplicitly, for: try #require(URL(string: "https://webkit.org/")))

            let configuration = WKWebViewConfiguration(httpsProxyFor: serverConfiguration)
            configuration.webExtensionController = controller

            let (webView, navigationDelegate) = siteIsolatedWebViewAndDelegate(configuration: configuration)
            webView.load(URLRequest(url: try #require(URL(string: "https://example.com/mainframe"))))
            try await navigationDelegate.waitForDidFinishNavigation()
            try await waitForCondition("the nested iframe to be in the frame tree") {
                let mainFrame: _WKFrameTreeNode? = await webView._frames()
                return mainFrame?.childFrames.first?.childFrames.first != nil
            }

            // The main frame starts the navigation, so the about:blank document loads in the main frame's process
            // while its parent, the webkit.org iframe, stays in its own process.
            try await webView.callJavaScript { "frames[0].frames[0].location = 'about:blank'" }

            var aboutBlankFrame: WKFrameInfo?
            try await waitForCondition("the nested iframe to load about:blank") {
                let mainFrame: _WKFrameTreeNode? = await webView._frames()
                guard let frame = mainFrame?.childFrames.first?.childFrames.first?.info else {
                    return false
                }
                aboutBlankFrame = frame
                let isLoaded = try? await webView.callJavaScript(returning: Bool.self, in: frame) {
                    "return location.href == 'about:blank' && document.readyState == 'complete'"
                }
                return isLoaded ?? false
            }

            let mainFrame = try #require(await webView._frames())
            let nestedFrame = try #require(aboutBlankFrame)
            #expect(nestedFrame._processIdentifier == mainFrame.info._processIdentifier)

            let injected = try await webView.callJavaScript(returning: String.self, in: nestedFrame) {
                "return document.documentElement.dataset.injected ?? 'not injected'"
            }

            let backgroundColor = try await webView.callJavaScript(returning: String.self, in: nestedFrame) {
                "return getComputedStyle(document.body).backgroundColor"
            }

            result = (injected, backgroundColor)
        }

        return result
    }
}

#endif // ENABLE_WK_WEB_EXTENSIONS
