// Copyright (C) 2020-2026 Apple Inc. All rights reserved.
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

import CoreGraphics
import Foundation
private import TestWebKitAPILibrary
private import TestWebKitAPILibrary.Helpers.cocoa.TestWKWebView
import Testing
import WebKit

import struct Foundation.URL
import struct Swift.String

#if WTF_PLATFORM_MAC
private import AppKit
#endif

// Creates a child WKWebView when a page opens a new window, and records alerts from both the opener and the popup on
// separate AlertRecorders.
@MainActor
private final class WindowOpeningUIDelegate: NSObject, WKUIDelegate {
    private(set) var openedWebView: TestWKWebView?
    let openerAlerts = AlertRecorder()
    let popupAlerts = AlertRecorder()

    func webView(
        _ webView: WKWebView,
        createWebViewWith configuration: WKWebViewConfiguration,
        for navigationAction: WKNavigationAction,
        windowFeatures: WKWindowFeatures
    ) -> WKWebView? {
        let opened = TestWKWebView(frame: CGRect(x: 0, y: 0, width: 800, height: 600), configuration: configuration)
        opened.uiDelegate = popupAlerts
        openedWebView = opened
        return opened
    }

    func webView(
        _ webView: WKWebView,
        runJavaScriptAlertPanelWithMessage message: String,
        initiatedByFrame frame: WKFrameInfo
    ) async {
        await openerAlerts.webView(webView, runJavaScriptAlertPanelWithMessage: message, initiatedByFrame: frame)
    }
}

@MainActor
@Suite(.timeLimit(.minutes(1)))
struct SessionStorageTests {
    enum NewWindowTrigger: String, CaseIterable, Sendable, CustomTestStringConvertible {
        case windowOpen
        case windowOpenNoOpener
        case windowOpenNoReferrer
        // target=_blank implies rel=noopener.
        case blankLinkTarget
        case blankLinkTargetRelOpener
        case nonBlankLinkTarget
        case nonBlankLinkTargetRelNoOpener
        case nonBlankLinkTargetRelNoReferrer

        static var enabledCases: [Self] {
            allCases.filter { $0 != .windowOpenNoReferrer }
        }

        var testDescription: String {
            "\(rawValue) (clones: \(clonesSessionStorage))"
        }

        var script: String {
            switch self {
            case .windowOpen:
                "window.open(document.URL)"
            case .windowOpenNoOpener:
                "window.open(document.URL, 'newWindow', 'noopener')"
            case .windowOpenNoReferrer:
                "window.open(document.URL, 'newWindow', 'noreferrer')"
            case .blankLinkTarget:
                "const a = document.createElement('a'); a.href = document.URL; a.target = '_blank'; a.click()"
            case .blankLinkTargetRelOpener:
                "const a = document.createElement('a'); a.href = document.URL; a.target = '_blank'; a.rel = 'opener'; a.click()"
            case .nonBlankLinkTarget:
                "const a = document.createElement('a'); a.href = document.URL; a.target = 'newWindow'; a.click()"
            case .nonBlankLinkTargetRelNoOpener:
                "const a = document.createElement('a'); a.href = document.URL; a.target = 'newWindow'; a.rel = 'noopener'; a.click()"
            case .nonBlankLinkTargetRelNoReferrer:
                "const a = document.createElement('a'); a.href = document.URL; a.target = 'newWindow'; a.rel = 'noreferrer'; a.click()"
            }
        }

        var clonesSessionStorage: Bool {
            switch self {
            case .windowOpen, .blankLinkTargetRelOpener, .nonBlankLinkTarget:
                true
            case .windowOpenNoOpener, .windowOpenNoReferrer, .blankLinkTarget, .nonBlankLinkTargetRelNoOpener,
                .nonBlankLinkTargetRelNoReferrer:
                false
            }
        }
    }

    private func checkCloningInNewWindow(trigger: NewWindowTrigger) async throws {
        var server = try HTTPServer(protocol: .http) {
            Route("/alert") {
                "<script>alert('foo')</script>"
            }
        }

        try await server.run { serverConfiguration in
            let dataStore = WKWebsiteDataStore.nonPersistent()
            let configuration = WKWebViewConfiguration()
            configuration.websiteDataStore = dataStore
            configuration.preferences.javaScriptCanOpenWindowsAutomatically = true

            let uiDelegate = WindowOpeningUIDelegate()
            let webView = TestWKWebView(frame: CGRect(x: 0, y: 0, width: 800, height: 600), configuration: configuration)
            defer {
                #if WTF_PLATFORM_MAC
                uiDelegate.openedWebView?.hostWindow()?.close()
                webView.hostWindow()?.close()
                #endif
                uiDelegate.openedWebView?.removeFromTestWindow()
                webView.removeFromTestWindow()
                extendLifetime((webView, uiDelegate))
            }
            webView.uiDelegate = uiDelegate

            webView.load(URLRequest(url: serverConfiguration.address.appending(path: "alert")))
            expectEqual(try await uiDelegate.openerAlerts.nextAlert(), "foo")

            try await webView.callJavaScript { "sessionStorage.setItem('foo', 'bar')" }
            try await waitForCondition("session storage item to reach the network process") {
                await !dataStore.dataRecords(ofTypes: [WKWebsiteDataTypeSessionStorage]).isEmpty
            }

            try await webView.callJavaScript { trigger.script }
            expectEqual(try await uiDelegate.popupAlerts.nextAlert(), "foo")
            let openedWebView = try requireNonNil(uiDelegate.openedWebView)

            let sessionValue = try await openedWebView.callJavaScript(returning: String.self) {
                "return sessionStorage.getItem('foo') ?? ''"
            }
            expectEqual(sessionValue, trigger.clonesSessionStorage ? "bar" : "")

            if !trigger.clonesSessionStorage {
                let probeValue = try await openedWebView.callJavaScript(returning: String.self) {
                    "sessionStorage.setItem('probe', 'ok'); return sessionStorage.getItem('probe') ?? ''"
                }
                expectEqual(probeValue, "ok")
            }
        }
    }

    @Test(arguments: NewWindowTrigger.enabledCases)
    func cloningInNewWindow(trigger: NewWindowTrigger) async throws {
        try await checkCloningInNewWindow(trigger: trigger)
    }

    // FIXME: Re-enable once https://bugs.webkit.org/show_bug.cgi?id=333482 is fixed (WebPageProxy::createNewPage checks
    // windowFeatures.wantsNoOpener() without serializing noreferrer across IPC, cloning sessionStorage into the popup).
    @Test(.disabled("https://bugs.webkit.org/show_bug.cgi?id=333482"))
    func windowOpenNoReferrerDoesNotCloneSessionStorage() async throws {
        try await checkCloningInNewWindow(trigger: .windowOpenNoReferrer)
    }

    @Test
    func clearByModificationTime() async throws {
        let dataStore = WKWebsiteDataStore.nonPersistent()
        let configuration = WKWebViewConfiguration()
        configuration.websiteDataStore = dataStore

        let webView = TestWKWebView(frame: CGRect(x: 0, y: 0, width: 800, height: 600), configuration: configuration)
        defer {
            #if WTF_PLATFORM_MAC
            webView.hostWindow()?.close()
            #endif
            webView.removeFromTestWindow()
            extendLifetime(webView)
        }

        let baseURL = try requireNonNil(URL(string: "http://webkit.org"))
        try await webView.load(html: "<script>sessionStorage.setItem('key', 'value')</script>", baseURL: baseURL)

        let dataTypes: Set = [WKWebsiteDataTypeSessionStorage]
        var dataRecords: [WKWebsiteDataRecord] = []
        try await waitForCondition("session storage data record to appear") {
            dataRecords = await dataStore.dataRecords(ofTypes: dataTypes)
            return !dataRecords.isEmpty
        }
        expectEqual(dataRecords.map(\.displayName), ["webkit.org"])

        await dataStore.removeData(ofTypes: dataTypes, modifiedSince: .distantPast)

        dataRecords = await dataStore.dataRecords(ofTypes: dataTypes)
        expectTrue(dataRecords.isEmpty)
    }
}
