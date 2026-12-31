// Copyright (C) 2024 Apple Inc. All rights reserved.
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

#if ENABLE_SWIFTUI

import SwiftUI
import Observation
import Security
import Testing
import struct Swift.String
@_spi(CrossImportOverlay) @_spi(Private) @_spi(Testing) import WebKit
import WebKit_Private.WKWebViewPrivate
@_spi(Private) import _WebKit_SwiftUI
private import TestWebKitAPILibrary
private import WebKit_Private.WKPreferencesPrivate
private import WebKit_Private._WKWebsiteDataStoreConfiguration
private import WebKit_Private.WKWebsiteDataStorePrivate

import struct Swift.String

// MARK: Supporting test types

@MainActor
private class TestNavigationDecider: WebPage.NavigationDeciding {
    init() {
        (self.navigationActionStream, self.navigationActionContinuation) = AsyncStream.makeStream(of: WebPage.NavigationAction.self)
        (self.navigationResponseStream, self.navigationResponseContinuation) = AsyncStream.makeStream(of: WebPage.NavigationResponse.self)
    }

    let navigationActionStream: AsyncStream<WebPage.NavigationAction>
    private let navigationActionContinuation: AsyncStream<WebPage.NavigationAction>.Continuation

    let navigationResponseStream: AsyncStream<WebPage.NavigationResponse>
    private let navigationResponseContinuation: AsyncStream<WebPage.NavigationResponse>.Continuation

    var preferencesMutation: (inout WebPage.NavigationPreferences) -> Void = { _ in }

    func decidePolicy(
        for action: WebPage.NavigationAction,
        preferences: inout WebPage.NavigationPreferences
    ) async -> WKNavigationActionPolicy {
        preferencesMutation(&preferences)

        navigationActionContinuation.yield(action)
        return .allow
    }

    func decidePolicy(for response: WebPage.NavigationResponse) async -> WKNavigationResponsePolicy {
        navigationResponseContinuation.yield(response)
        return .allow
    }
}

extension WebPage.Configuration {
    fileprivate init(_ serverConfiguration: HTTPServer.Configuration, qualifiedServerTrustDebugEnabled: Bool = false) {
        self.init()

        let storeConfiguration = _WKWebsiteDataStoreConfiguration(nonPersistentConfiguration: ())
        storeConfiguration.httpsProxy = serverConfiguration.httpsProxy
        storeConfiguration.qualifiedServerTrustDebugEnabledForTesting = qualifiedServerTrustDebugEnabled
        self.websiteDataStore = WKWebsiteDataStore._store(with: storeConfiguration)
    }
}

@MainActor
private final class BeforeUnloadPromptPresenter: WebPage.DialogPresenting {
    let result: WebPage.BeforeUnloadPromptResult
    private(set) var messages: [String] = []

    init(result: WebPage.BeforeUnloadPromptResult) {
        self.result = result
    }

    func handleBeforeUnloadPrompt(message: String, initiatedBy frame: WebPage.FrameInfo) async -> WebPage.BeforeUnloadPromptResult {
        messages.append(message)
        return result
    }
}

private struct TestDialogPresenter: WebPage.DialogPresenting {
}

private let openPanelSelector = #selector(
    (any WKUIDelegate).webView(
        _:
        runOpenPanelWith:
        initiatedByFrame:
        completionHandler:
    )
)

// MARK: Tests

@MainActor
struct WebPageTests {
    @Test
    func observableProperties() async throws {
        let page = WebPage()

        #expect(page.url == nil)
        #expect(page.title == "")
        #expect(!page.isLoading)
        #expect(page.estimatedProgress == 0.0)
        #expect(page.serverTrust == nil)
        #expect(page.qualifiedServerTrust == nil)
        #expect(!page.hasOnlySecureContent)
        #if WTF_PLATFORM_MAC || WTF_PLATFORM_IOS
        #expect(page.themeColor == nil)
        #endif

        // FIXME: (283456) Make this test more comprehensive once Observation supports observing a stream of changes to properties.
    }

    @Test
    func qualifiedServerTrust() async throws {
        var server = try HTTPServer(protocol: .httpsProxy) {
            Route("/binding-link", headerFields: ["Link": "<https://webkit.org/2qwac>; rel=\"tls-certificate-binding\""]) {
                "hi"
            }

            Route("/2qwac") {
                "This is where the 2QWAC bytes will go."
            }

            Route("/no-link") {
                "hi"
            }
        }

        try await server.run { serverConfiguration in
            let configuration = WebPage.Configuration(serverConfiguration, qualifiedServerTrustDebugEnabled: true)
            let page = WebPage(configuration: configuration, navigationDecider: NavigationDeciderAllowingAnyTLSCertificate())

            #expect(page.qualifiedServerTrust == nil)

            let changes = Observations { page.qualifiedServerTrust != nil }

            let bindingLinkURL = try #require(URL(string: "https://webkit.org/binding-link"))
            try await page.load(bindingLinkURL).wait()

            // The 2-QWAC is fetched after the navigation commits, so waiting for the navigation to finish
            // is not enough; this waits for the property to be observed changing.
            for try await change in changes where change {
                break
            }

            let qualifiedServerTrust = try #require(page.qualifiedServerTrust)
            let serverTrust = try #require(page.serverTrust)

            // With debugging enabled the 2-QWAC is the TLS trust of the 2-QWAC fetch, which was served by
            // the same identity as the page itself.
            let qualifiedServerTrustKey = try #require(SecTrustCopyKey(qualifiedServerTrust))
            let serverKey = try #require(SecTrustCopyKey(serverTrust))
            #if compiler(>=6.4)
            // Called outside of `#require`, whose expansion turns the `nil` error argument into an unsafe closure parameter.
            let qualifiedServerTrustKeyRepresentation = SecKeyCopyExternalRepresentation(qualifiedServerTrustKey, nil)
            let serverKeyRepresentation = SecKeyCopyExternalRepresentation(serverKey, nil)
            #else
            let qualifiedServerTrustKeyRepresentation = unsafe SecKeyCopyExternalRepresentation(qualifiedServerTrustKey, nil)
            let serverKeyRepresentation = unsafe SecKeyCopyExternalRepresentation(serverKey, nil)
            #endif
            let qualifiedServerTrustKeyData = try #require(qualifiedServerTrustKeyRepresentation)
            let serverKeyData = try #require(serverKeyRepresentation)
            #expect(CFEqual(qualifiedServerTrustKeyData, serverKeyData))

            // Committing a response without a tls-certificate-binding link clears the 2-QWAC.
            let noLinkURL = try #require(URL(string: "https://webkit.org/no-link"))
            try await page.load(noLinkURL).wait()

            #expect(page.qualifiedServerTrust == nil)
        }
    }

    @Test
    func decidePolicyForNavigationActionFragment() async throws {
        let decider = TestNavigationDecider()
        let page = WebPage(navigationDecider: decider)

        let html = "<script>window.location.href='#fragment';</script>"

        let baseURL = URL(string: "http://webkit.org")!
        page.load(html: html, baseURL: baseURL)

        let actions = await Array(decider.navigationActionStream.prefix(2))

        #expect(actions[0].request.url!.absoluteString == "http://webkit.org/")
        #expect(actions[1].request.url!.absoluteString == "http://webkit.org/#fragment")
    }

    @Test(arguments: [true, false])
    func globalPrivacyControlEnabledForNavigation(enabled: Bool) async throws {
        let decider = TestNavigationDecider()
        decider.preferencesMutation = { preferences in
            preferences.isGlobalPrivacyControlEnabled = enabled
        }

        let page = WebPage(navigationDecider: decider)
        try await page.load(html: "<body></body>").wait()

        let result = try await page.callJavaScript(returning: Bool.self) {
            """
            return navigator.globalPrivacyControl;
            """
        }
        #expect(result == enabled)
    }

    @Test(arguments: [true, false])
    func allowsJSHandleCreationInPageWorld(enabled: Bool) async throws {
        let decider = TestNavigationDecider()
        decider.preferencesMutation = { preferences in
            preferences.allowsJSHandleCreationInPageWorld = enabled
        }
        let page = WebPage(navigationDecider: decider)
        try await page.load(html: "hi", baseURL: URL(string: "http://webkit.org")!).wait()

        let result = try await page.callJavaScript(returning: Bool.self) {
            """
            return !!window.webkit && !!window.webkit.createJSHandle;
            """
        }
        #expect(result == enabled)
    }

    @Test(arguments: [WebPage.BeforeUnloadPromptResult.leave, .stay])
    func beforeUnloadPrompt(result: WebPage.BeforeUnloadPromptResult) async throws {
        let presenter = BeforeUnloadPromptPresenter(result: result)
        let page = WebPage(dialogPresenter: presenter)
        let originalURL = try #require(URL(string: "https://webkit.org/beforeunload"))
        try await page.load(html: "<script>onbeforeunload = () => 'foo';</script>", baseURL: originalURL).wait()

        // Script the app evaluates runs as a user gesture, which the page needs before it can ask for confirmation.
        try await page.callJavaScript("location.href = 'about:blank';")

        try await waitForCondition("the beforeunload prompt") {
            !presenter.messages.isEmpty
        }
        #expect(presenter.messages == ["foo"])

        switch result {
        case .leave:
            try await waitForCondition("the navigation away from the page") {
                page.url?.absoluteString == "about:blank"
            }
        case .stay:
            try await Task.sleep(for: .milliseconds(100))
            #expect(page.url == originalURL)
        @unknown default:
            Issue.record("Unexpected result \(result)")
        }
        #expect(presenter.messages.count == 1)
    }

    @Test
    func javaScriptEvaluation() async throws {
        let page = WebPage()

        let arguments = [
            "a": 1,
            "b": 2,
        ]

        let result = try await page.callJavaScript("return a + b;", arguments: arguments) as! Int
        #expect(result == 3)

        let nilResult = try await page.callJavaScript("console.log('hi')")
        #expect(nilResult == nil)
    }

    @Test
    func decidePolicyForNavigationResponse() async throws {
        let decider = TestNavigationDecider()
        let page = WebPage(navigationDecider: decider)

        let simpleURL = Bundle.testResources.url(forResource: "simple", withExtension: "html")!
        let request = URLRequest(url: simpleURL)

        page.load(request)

        let responses = await Array(decider.navigationResponseStream.prefix(1))

        #expect(responses[0].response.url!.absoluteString == simpleURL.absoluteString)
    }

    @Test
    func clearContentWorld() async throws {
        let worldConfiguration = WKContentWorld.Configuration()
        worldConfiguration.nodeSnapshotCreationEnabled = true
        let world = WKContentWorld(configuration: worldConfiguration)

        let page = WebPage()
        try await page.load(html: "<body></body>").wait()

        try await page.callJavaScript("document.body.foo = Number(42)", contentWorld: world)

        let beforeClear = try await page.callJavaScript("return document.body.foo", contentWorld: world) as? Int
        #expect(beforeClear == 42)

        await page.backingWebView._clearContentWorld(world)

        let afterClear = try await page.callJavaScript("return document.body.foo", contentWorld: world)
        #expect(afterClear == nil)
    }

    @Test
    func siteIsolationDefault() {
        let configuration = WebPage.Configuration()
        #expect(configuration.isSiteIsolationEnabled == WKWebViewConfiguration().isSiteIsolationEnabled)

        let page = WebPage(configuration: configuration)
        #expect(page.backingWebView.configuration.isSiteIsolationEnabled == configuration.isSiteIsolationEnabled)
    }

    @Test
    func enableSiteIsolation() throws {
        let siteIsolationFeature = try #require(WKPreferences._features().first { $0.key == "SiteIsolationEnabled" })

        // Site isolation might be enabled by default, so check whether a page's configuration remembers that it was
        // enabled: if so, it carries over to new preferences that have it disabled.
        func carriesOverToNewPreferences(_ configuration: WebPage.Configuration) -> Bool {
            let webViewConfiguration = WebPage(configuration: configuration).backingWebView.configuration
            let preferences = WKPreferences()
            preferences._setEnabled(false, for: siteIsolationFeature)
            webViewConfiguration.preferences = preferences
            return webViewConfiguration.isSiteIsolationEnabled
        }

        var configuration = WebPage.Configuration()
        #expect(!carriesOverToNewPreferences(configuration))

        configuration.enableSiteIsolation()
        #expect(configuration.isSiteIsolationEnabled)

        let page = WebPage(configuration: configuration)
        let preferences = page.backingWebView.configuration.preferences
        #expect(page.backingWebView.configuration.isSiteIsolationEnabled)
        #expect(preferences._isEnabled(for: siteIsolationFeature))

        #expect(carriesOverToNewPreferences(configuration))
    }

    #if ENABLE_DATA_DETECTION
    @Test
    func dataDetectorTypes() async throws {
        var configuration = WebPage.Configuration()
        configuration.dataDetectorTypes = [.phoneNumber, .link]
        #expect(configuration.dataDetectorTypes == [.phoneNumber, .link])

        let page = WebPage(configuration: configuration)
        try await page.load(html: "<body><p>Call (555) 867-5309</p><p>Visit webkit.org</p></body>").wait()

        let linkURLsScript = "return [...document.querySelectorAll('a[x-apple-data-detectors=true]')].map(a => a.href)"
        try await waitForCondition("data detectors to add links") {
            (try await page.callJavaScript(linkURLsScript) as? [String])?.count == 2
        }
        let urls = try await page.callJavaScript(linkURLsScript) as? [String] ?? []
        #expect(urls.contains("tel:(555)%20867-5309"))
        // Whether a bare domain becomes an http: or https: link is up to the system data detectors.
        #expect(urls.contains("https://webkit.org/") || urls.contains("http://webkit.org/"))
    }
    #endif // ENABLE_DATA_DETECTION

    @Test
    func uiDelegateFallsBackToDefaultOpenPanelHandlingWithoutDialogPresenter() throws {
        let page = WebPage()

        let uiDelegate = try #require(page.backingWebView.uiDelegate)

        // When no custom DialogPresenting is provided, the UI delegate must report
        // runOpenPanelWith: as unimplemented so that WebKit presents its default
        // file upload UI instead of silently cancelling the file input prompt.
        #expect(!uiDelegate.responds(to: openPanelSelector))
    }

    @Test
    func uiDelegateHandlesOpenPanelWithCustomDialogPresenter() throws {
        let page = WebPage(dialogPresenter: TestDialogPresenter())

        let uiDelegate = try #require(page.backingWebView.uiDelegate)

        #expect(uiDelegate.responds(to: openPanelSelector))
    }

    @Test
    func javaScriptDialogsAreCancelledWithoutDialogPresenter() async throws {
        let page = WebPage()
        try await page.load(html: "<body></body>").wait()

        let confirmResult = try await page.callJavaScript("return window.confirm('message');") as? Bool
        #expect(confirmResult == false)

        let promptResult = try await page.callJavaScript("return window.prompt('message') === null;") as? Bool
        #expect(promptResult == true)
    }
}

#endif // ENABLE_SWIFTUI
