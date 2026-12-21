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

#if ENABLE_WK_WEB_EXTENSIONS_IN_WEBDRIVER

import Foundation
private import TestWebKitAPILibrary
private import TestWebKitAPILibrary.Helpers.cocoa.TestWKWebView
private import TestWebKitAPILibrary.Helpers.cocoa.TestWebExtensionsDelegate
private import TestWebKitAPILibrary.Helpers.cocoa.WebExtensionUtilities
import Testing
import WebKit
private import WebKit_Private.WKProcessPoolPrivate
private import WebKit_Private.WKWebExtensionContextPrivate
private import WebKit_Private.WKWebExtensionPrivate
private import WebKit_Private.WKWebViewConfigurationPrivate
private import WebKit_Private._WKAutomationSession
private import WebKit_Private._WKAutomationSessionConfiguration
private import WebKit_Private._WKAutomationSessionDelegate
private import WebKit_Private._WKAutomationSessionPrivateForTesting

import struct Swift.String

private let testExtensionIdentifier = "org.webkit.automation-test-extension"

private let commandIdentifier = 1
private let bidiCommandIdentifier = 2

private let bidiBrowsingContextModule = ["browsingContext"]

private struct BidiMessage: Decodable {
    let id: Int?
    let method: String?
    let error: String?
}

private struct FrontendMessage: Decodable {
    struct Parameters: Decodable {
        let browsingContextHandle: String?
        let message: String?
    }

    let id: Int?
    let method: String?
    let params: Parameters?

    static func decode(_ data: Data) -> FrontendMessage? {
        try? JSONDecoder().decode(FrontendMessage.self, from: data)
    }

    var bidiMessage: BidiMessage? {
        guard method == "Automation.bidiMessageSent", let message = params?.message else {
            return nil
        }
        return try? JSONDecoder().decode(BidiMessage.self, from: Data(message.utf8))
    }

    func clears(_ handle: String) -> Bool {
        method == "Automation.browsingContextCleared" && params?.browsingContextHandle == handle
    }
}

private struct Reply<Result: Decodable>: Decodable {
    struct Failure: Decodable {
        let message: String
    }

    let result: Result?
    let error: Failure?
}

private struct WebExtensionPages: Decodable {
    enum PageType: String, Decodable {
        case background = "Background"
        case popup = "Popup"
        case offscreen = "Offscreen"
        case sidebar = "Sidebar"
        case tab = "Tab"
    }

    struct Page: Decodable {
        let handle: String
        let type: PageType
        let url: String
    }

    let baseURL: String
    let pages: [Page]

    func pages(ofType type: PageType) -> [Page] {
        pages.filter { $0.type == type }
    }
}

private struct EvaluationResult: Decodable {
    let result: String
}

private struct EmptyResult: Decodable {}

private struct BrowsingContexts: Decodable {
    struct Context: Decodable {
        let handle: String
    }

    let contexts: [Context]
}

@MainActor
private final class TestWebExtensionPagesAutomationDelegate: NSObject, @preconcurrency _WKAutomationSessionDelegate {
    private let extensionContext: WKWebExtensionContext

    init(extensionContext: WKWebExtensionContext) {
        self.extensionContext = extensionContext
    }

    // swift-format-ignore: NoLeadingUnderscores
    func _automationSession(
        _ automationSession: _WKAutomationSession,
        webExtensionContextForIdentifier identifier: String
    ) -> WKWebExtensionContext? {
        identifier == testExtensionIdentifier ? extensionContext : nil
    }
}

@MainActor
private final class SessionFixture {
    let session = _WKAutomationSession(configuration: _WKAutomationSessionConfiguration())
    private let delegate: TestWebExtensionPagesAutomationDelegate

    init(extensionContext: WKWebExtensionContext) {
        delegate = TestWebExtensionPagesAutomationDelegate(extensionContext: extensionContext)
        session.delegate = delegate
    }

    func webExtensionPages(identifier: String = testExtensionIdentifier) async throws -> Reply<WebExtensionPages> {
        try await send("Automation.getWebExtensionPages", parameters: ["identifier": identifier])
    }

    func send<Result: Decodable>(_ method: String, parameters: [String: Any]) async throws -> Reply<Result> {
        let received = try await messages(
            until: { FrontendMessage.decode($0)?.id == commandIdentifier },
            after: { try dispatch(method, parameters: parameters) }
        )
        let reply = try #require(received.last { FrontendMessage.decode($0)?.id == commandIdentifier })
        return try JSONDecoder().decode(Reply<Result>.self, from: reply)
    }

    func dispatch(_ method: String, parameters: [String: Any]) throws {
        let command: [String: Any] = ["id": commandIdentifier, "method": method, "params": parameters]
        let data = try JSONSerialization.data(withJSONObject: command)
        session._dispatchMessageFromRemote(forTesting: String(decoding: data, as: UTF8.self))
    }

    func messages(
        until isLast: (Data) -> Bool,
        timeout: Duration = .seconds(10),
        after trigger: () throws -> Void
    ) async throws -> [Data] {
        let (stream, continuation) = AsyncStream.makeStream(of: Data.self)
        session._setMessageToFrontendHandler(forTesting: { message in
            continuation.yield(Data(message.utf8))
        })
        defer { session._setMessageToFrontendHandler(forTesting: nil) }

        let timeoutTask = Task {
            try? await Task.sleep(for: timeout)
            continuation.finish()
        }
        defer { timeoutTask.cancel() }

        try trigger()

        var received: [Data] = []
        for await message in stream {
            received.append(message)
            if isLast(message) {
                return received
            }
        }
        return received
    }

    func subscribeToBidiEvents(_ events: [String]) async throws {
        let subscribe: [String: Any] = [
            "id": bidiCommandIdentifier,
            "method": "session.subscribe",
            "params": ["events": events],
        ]
        let subscribeData = try JSONSerialization.data(withJSONObject: subscribe)
        let received = try await messages(
            until: { FrontendMessage.decode($0)?.bidiMessage?.id == bidiCommandIdentifier },
            after: {
                try dispatch("Automation.processBidiMessage", parameters: ["message": String(decoding: subscribeData, as: UTF8.self)])
            }
        )
        let reply = try #require(received.compactMap { FrontendMessage.decode($0)?.bidiMessage }.first { $0.id == bidiCommandIdentifier })
        #expect(reply.error == nil)
    }
}

@MainActor
struct WebAutomationWebExtensionPagesTests {
    private let backgroundPageManifest: [String: Any] = [
        "manifest_version": 3,

        "name": "Automation Test",
        "description": "Automation Test",
        "version": "1",

        "background": [
            "scripts": ["background.js"],
            "persistent": false,
        ],

        "action": ["default_popup": "popup.html"],
    ]

    @Test
    func listsBackgroundPage() async throws {
        let manager = try loadWebExtension(
            manifest: backgroundPageManifest,
            resources: ["background.js": "browser.test.sendMessage('Background Ready')"]
        )
        try await manager.waitForTestMessage("Background Ready")

        let context = try #require(manager.context)
        let fixture = SessionFixture(extensionContext: context)

        let reply = try await fixture.webExtensionPages()
        let result = try #require(reply.result)
        let baseURL = context.baseURL.absoluteString
        #expect(result.baseURL == baseURL)

        let backgroundPages = result.pages(ofType: .background)
        #expect(backgroundPages.count == 1)
        #expect(backgroundPages.first?.url.hasPrefix(baseURL) == true)
    }

    @Test
    func wakesUnloadedBackgroundPage() async throws {
        let manager = try loadWebExtension(
            manifest: backgroundPageManifest,
            resources: ["background.js": "browser.test.sendMessage('Background Ready')"]
        )
        try await manager.waitForTestMessage("Background Ready")

        let context = try #require(manager.context)
        context._unloadBackgroundContentForTesting()
        #expect(context._backgroundWebView == nil)

        let fixture = SessionFixture(extensionContext: context)

        let reply = try await fixture.webExtensionPages()
        let result = try #require(reply.result)
        #expect(result.pages(ofType: .background).count == 1)
        #expect(context._backgroundWebView != nil)
    }

    @Test
    func listsOpenPopup() async throws {
        let manager = try loadWebExtension(
            manifest: backgroundPageManifest,
            resources: [
                "background.js": "browser.action.openPopup()",
                "popup.html": "<script src='popup.js'></script>",
                "popup.js": "browser.test.sendMessage('Popup Ready')",
            ]
        )

        manager.internalDelegate.presentPopupForAction = { _ in }

        try await manager.waitForTestMessage("Popup Ready")

        let context = try #require(manager.context)
        let fixture = SessionFixture(extensionContext: context)

        let reply = try await fixture.webExtensionPages()
        let result = try #require(reply.result)
        let popupPages = result.pages(ofType: .popup)
        #expect(popupPages.count == 1)
        #expect(popupPages.first?.url.hasSuffix("/popup.html") == true)
    }

    @Test
    func listsExtensionTab() async throws {
        let manager = try loadWebExtension(
            manifest: backgroundPageManifest,
            resources: [
                "background.js": "browser.tabs.create({ url: 'page.html' })",
                "page.html": "<script src='page.js'></script>",
                "page.js": "browser.test.sendMessage('Tab Ready')",
            ]
        )

        try await manager.waitForTestMessage("Tab Ready")

        let context = try #require(manager.context)
        let fixture = SessionFixture(extensionContext: context)

        let reply = try await fixture.webExtensionPages()
        let result = try #require(reply.result)
        let tabPages = result.pages(ofType: .tab)
        #expect(tabPages.count == 1)
        #expect(tabPages.first?.url.hasSuffix("/page.html") == true)
    }

    #if hasAttribute(diagnose)
    @diagnose(DeprecatedDeclaration, as: ignored, reason: "Intentionally uses process pool SPI")
    #endif
    @Test
    func handleRunsScriptInBackgroundPage() async throws {
        let manager = try loadWebExtension(
            manifest: backgroundPageManifest,
            resources: ["background.js": "browser.test.sendMessage('Background Ready')"]
        )
        try await manager.waitForTestMessage("Background Ready")

        let context = try #require(manager.context)
        let fixture = SessionFixture(extensionContext: context)

        let backgroundProcessPool = context._backgroundWebView?.configuration.processPool
        let processPool = try #require(backgroundProcessPool)
        processPool._setAutomationSession(fixture.session)
        defer { processPool._setAutomationSession(nil) }

        let pagesReply = try await fixture.webExtensionPages()
        let handle = try #require(pagesReply.result?.pages(ofType: .background).first?.handle)

        let reply: Reply<EvaluationResult> = try await fixture.send(
            "Automation.evaluateJavaScriptFunction",
            parameters: [
                "browsingContextHandle": handle,
                "function": "function() { return typeof browser.runtime.id }",
                "arguments": [] as [String],
            ]
        )
        #expect(reply.result?.result == "\"string\"")
    }

    #if hasAttribute(diagnose)
    @diagnose(DeprecatedDeclaration, as: ignored, reason: "Intentionally uses process pool SPI")
    #endif
    @Test
    func closingBackgroundPageClearsItsHandle() async throws {
        let manager = try loadWebExtension(
            manifest: backgroundPageManifest,
            resources: ["background.js": "browser.test.sendMessage('Background Ready')"]
        )
        try await manager.waitForTestMessage("Background Ready")

        let context = try #require(manager.context)
        let fixture = SessionFixture(extensionContext: context)

        let backgroundProcessPool = context._backgroundWebView?.configuration.processPool
        let processPool = try #require(backgroundProcessPool)
        processPool._setAutomationSession(fixture.session)
        defer { processPool._setAutomationSession(nil) }

        let pagesReply = try await fixture.webExtensionPages()
        let handle = try #require(pagesReply.result?.pages(ofType: .background).first?.handle)

        let messages = try await fixture.messages(
            until: { FrontendMessage.decode($0)?.clears(handle) == true },
            after: { context._unloadBackgroundContentForTesting() }
        )
        #expect(messages.contains { FrontendMessage.decode($0)?.clears(handle) == true })
    }

    #if hasAttribute(diagnose)
    @diagnose(DeprecatedDeclaration, as: ignored, reason: "Intentionally uses process pool SPI")
    #endif
    @Test
    func reloadingExtensionTabWaitsForItsLoad() async throws {
        let manager = try loadWebExtension(
            manifest: backgroundPageManifest,
            resources: [
                "background.js": "browser.tabs.create({ url: 'page.html' })",
                "page.html": "<script src='page.js'></script>",
                "page.js": "browser.test.sendMessage('Tab Ready')",
            ]
        )
        try await manager.waitForTestMessage("Tab Ready")

        let context = try #require(manager.context)
        let fixture = SessionFixture(extensionContext: context)

        let tabProcessPool = context.webViewConfiguration?.processPool
        let processPool = try #require(tabProcessPool)
        processPool._setAutomationSession(fixture.session)
        defer { processPool._setAutomationSession(nil) }

        let pagesReply = try await fixture.webExtensionPages()
        let handle = try #require(pagesReply.result?.pages(ofType: .tab).first?.handle)

        let reply: Reply<EmptyResult> = try await fixture.send(
            "Automation.reloadBrowsingContext",
            parameters: ["handle": handle, "pageLoadTimeout": 5000]
        )
        #expect(reply.error == nil)
    }

    #if hasAttribute(diagnose)
    @diagnose(DeprecatedDeclaration, as: ignored, reason: "Intentionally uses process pool SPI")
    #endif
    @Test
    func closingBackgroundPageSendsNoBidiEvents() async throws {
        let manager = try loadWebExtension(
            manifest: backgroundPageManifest,
            resources: ["background.js": "browser.test.sendMessage('Background Ready')"]
        )
        try await manager.waitForTestMessage("Background Ready")

        let context = try #require(manager.context)
        let fixture = SessionFixture(extensionContext: context)

        let backgroundProcessPool = context._backgroundWebView?.configuration.processPool
        let processPool = try #require(backgroundProcessPool)
        processPool._setAutomationSession(fixture.session)
        defer { processPool._setAutomationSession(nil) }

        try await fixture.subscribeToBidiEvents(bidiBrowsingContextModule)

        let pagesReply = try await fixture.webExtensionPages()
        let handle = try #require(pagesReply.result?.pages(ofType: .background).first?.handle)

        let messages = try await fixture.messages(
            until: { FrontendMessage.decode($0)?.id == commandIdentifier },
            after: {
                context._unloadBackgroundContentForTesting()
                try fixture.dispatch("Automation.getBrowsingContexts", parameters: [:])
            }
        )
        let decoded = messages.compactMap(FrontendMessage.decode)
        #expect(decoded.contains { $0.clears(handle) })
        #expect(decoded.compactMap { $0.bidiMessage?.method } == [])
        #expect(decoded.last?.id == commandIdentifier)
    }

    #if hasAttribute(diagnose)
    @diagnose(DeprecatedDeclaration, as: ignored, reason: "Intentionally uses process pool SPI")
    #endif
    @Test
    func closingBackgroundPageFailsItsPendingCommands() async throws {
        let manager = try loadWebExtension(
            manifest: backgroundPageManifest,
            resources: ["background.js": "browser.test.sendMessage('Background Ready')"]
        )
        try await manager.waitForTestMessage("Background Ready")

        let context = try #require(manager.context)
        let fixture = SessionFixture(extensionContext: context)

        let backgroundProcessPool = context._backgroundWebView?.configuration.processPool
        let processPool = try #require(backgroundProcessPool)
        processPool._setAutomationSession(fixture.session)
        defer { processPool._setAutomationSession(nil) }

        let pagesReply = try await fixture.webExtensionPages()
        let handle = try #require(pagesReply.result?.pages(ofType: .background).first?.handle)

        let messages = try await fixture.messages(
            until: { FrontendMessage.decode($0)?.id == commandIdentifier },
            after: {
                try fixture.dispatch("Automation.reloadBrowsingContext", parameters: ["handle": handle, "pageLoadTimeout": 5000])
                context._unloadBackgroundContentForTesting()
            }
        )
        #expect(messages.contains { FrontendMessage.decode($0)?.clears(handle) == true })
        let replyData = try #require(messages.last { FrontendMessage.decode($0)?.id == commandIdentifier })
        let reply = try JSONDecoder().decode(Reply<EmptyResult>.self, from: replyData)
        #expect(reply.error?.message.contains("WindowNotFound") == true)
    }

    #if hasAttribute(diagnose)
    @diagnose(DeprecatedDeclaration, as: ignored, reason: "Intentionally uses process pool SPI")
    #endif
    @Test
    func reloadingExtensionTabSendsNoBidiEvents() async throws {
        let manager = try loadWebExtension(
            manifest: backgroundPageManifest,
            resources: [
                "background.js": "browser.tabs.create({ url: 'page.html' })",
                "page.html": "<script src='page.js'></script>",
                "page.js": "browser.test.sendMessage('Tab Ready')",
            ]
        )
        try await manager.waitForTestMessage("Tab Ready")

        let context = try #require(manager.context)
        let fixture = SessionFixture(extensionContext: context)

        let tabProcessPool = context.webViewConfiguration?.processPool
        let processPool = try #require(tabProcessPool)
        processPool._setAutomationSession(fixture.session)
        defer { processPool._setAutomationSession(nil) }

        try await fixture.subscribeToBidiEvents(bidiBrowsingContextModule)

        let pagesReply = try await fixture.webExtensionPages()
        let handle = try #require(pagesReply.result?.pages(ofType: .tab).first?.handle)

        let messages = try await fixture.messages(
            until: { FrontendMessage.decode($0)?.id == commandIdentifier },
            after: { try fixture.dispatch("Automation.reloadBrowsingContext", parameters: ["handle": handle, "pageLoadTimeout": 5000]) }
        )
        let decoded = messages.compactMap(FrontendMessage.decode)
        #expect(decoded.compactMap { $0.bidiMessage?.method } == [])
        let replyData = try #require(messages.last { FrontendMessage.decode($0)?.id == commandIdentifier })
        let reply = try JSONDecoder().decode(Reply<EmptyResult>.self, from: replyData)
        #expect(reply.error == nil)
    }

    #if WTF_PLATFORM_MAC
    #if hasAttribute(diagnose)
    @diagnose(DeprecatedDeclaration, as: ignored, reason: "Intentionally uses process pool SPI")
    #endif
    @Test
    func loadingExtensionPageKeepsMousePosition() async throws {
        let manager = try loadWebExtension(
            manifest: backgroundPageManifest,
            resources: [
                "background.js": "browser.tabs.create({ url: 'page.html' })",
                "page.html": "<script src='page.js'></script>",
                "page.js": "browser.test.sendMessage('Tab Ready')",
            ]
        )
        try await manager.waitForTestMessage("Tab Ready")

        let context = try #require(manager.context)
        let fixture = SessionFixture(extensionContext: context)

        let tabProcessPool = context.webViewConfiguration?.processPool
        let processPool = try #require(tabProcessPool)
        processPool._setAutomationSession(fixture.session)
        defer { processPool._setAutomationSession(nil) }

        let configuration = WKWebViewConfiguration()
        configuration.processPool = processPool
        configuration._isControlledByAutomation = true
        let webView = TestWKWebView(frame: CGRect(x: 0, y: 0, width: 400, height: 300), configuration: configuration)

        let markup = """
            <body style='margin: 0'>
            <div style='width: 400px; height: 300px'></div>
            <script>
                window.movements = [];
                addEventListener('mousemove', event => movements.push(event.movementX));
            </script>
            """
        webView.loadHTMLString(markup, baseURL: nil)
        try await webView.waitForMovementCount(0)

        let contextsReply: Reply<BrowsingContexts> = try await fixture.send("Automation.getBrowsingContexts", parameters: [:])
        let controlledHandle = try #require(contextsReply.result?.contexts.first?.handle)

        func moveParameters(toX x: Int) -> [String: Any] {
            [
                "handle": controlledHandle,
                "position": ["x": x, "y": 50],
                "button": "None",
                "interaction": "Move",
                "modifiers": [String](),
            ]
        }

        let firstMove: Reply<EmptyResult> = try await fixture.send(
            "Automation.performMouseInteraction",
            parameters: moveParameters(toX: 50)
        )
        #expect(firstMove.error == nil)
        try await webView.waitForMovementCount(1)

        let pagesReply = try await fixture.webExtensionPages()
        let tabHandle = try #require(pagesReply.result?.pages(ofType: .tab).first?.handle)
        let reload: Reply<EmptyResult> = try await fixture.send(
            "Automation.reloadBrowsingContext",
            parameters: ["handle": tabHandle, "pageLoadTimeout": 5000]
        )
        #expect(reload.error == nil)

        let secondMove: Reply<EmptyResult> = try await fixture.send(
            "Automation.performMouseInteraction",
            parameters: moveParameters(toX: 80)
        )
        #expect(secondMove.error == nil)
        try await webView.waitForMovementCount(2)

        let movements = try await webView.callAsyncJavaScript("return window.movements", contentWorld: .page) as? [Int]
        #expect(movements?.last == 30)
    }
    #endif

    #if hasAttribute(diagnose)
    @diagnose(DeprecatedDeclaration, as: ignored, reason: "Intentionally uses process pool SPI")
    #endif
    @Test
    func extensionPagesAreNotBrowsingContexts() async throws {
        let manager = try loadWebExtension(
            manifest: backgroundPageManifest,
            resources: ["background.js": "browser.test.sendMessage('Background Ready')"]
        )
        try await manager.waitForTestMessage("Background Ready")

        let context = try #require(manager.context)
        let fixture = SessionFixture(extensionContext: context)

        let backgroundProcessPool = context._backgroundWebView?.configuration.processPool
        let processPool = try #require(backgroundProcessPool)
        processPool._setAutomationSession(fixture.session)
        defer { processPool._setAutomationSession(nil) }

        let pagesReply = try await fixture.webExtensionPages()
        let handle = try #require(pagesReply.result?.pages(ofType: .background).first?.handle)

        let reply: Reply<BrowsingContexts> = try await fixture.send("Automation.getBrowsingContexts", parameters: [:])
        let contexts = try #require(reply.result?.contexts)
        #expect(!contexts.contains { $0.handle == handle })
    }

    @Test
    func excludesServiceWorkerBackground() async throws {
        let manifest: [String: Any] = [
            "manifest_version": 3,

            "name": "Automation Test",
            "description": "Automation Test",
            "version": "1",

            "background": ["service_worker": "background.js"],
        ]

        let manager = try loadWebExtension(manifest: manifest, resources: ["background.js": "browser.test.sendMessage('Background Ready')"])
        try await manager.waitForTestMessage("Background Ready")

        let context = try #require(manager.context)
        let fixture = SessionFixture(extensionContext: context)

        let reply = try await fixture.webExtensionPages()
        let result = try #require(reply.result)
        #expect(result.pages(ofType: .background).isEmpty)
    }

    @Test
    func rejectsUnknownExtension() async throws {
        let manager = try loadWebExtension(
            manifest: backgroundPageManifest,
            resources: ["background.js": "browser.test.sendMessage('Background Ready')"]
        )
        try await manager.waitForTestMessage("Background Ready")

        let context = try #require(manager.context)
        let fixture = SessionFixture(extensionContext: context)

        let reply = try await fixture.webExtensionPages(identifier: "org.webkit.not-loaded")
        #expect(reply.error?.message.contains("NoSuchExtension") == true)
    }

    @Test
    func rejectsUnloadedExtension() async throws {
        let webExtension = try #require(
            WKWebExtension(
                manifestDictionary: backgroundPageManifest,
                resources: ["background.js": "browser.test.sendMessage('Background Ready')"]
            )
        )
        let context = WKWebExtensionContext(for: webExtension)
        let fixture = SessionFixture(extensionContext: context)

        let reply = try await fixture.webExtensionPages()
        #expect(reply.error?.message.contains("NoSuchExtension") == true)
    }
}

#if WTF_PLATFORM_MAC
extension WKWebView {
    fileprivate func waitForMovementCount(_ count: Int) async throws {
        while true {
            let current = try await callAsyncJavaScript("return window.movements?.length", contentWorld: .page) as? Int
            if current == count {
                return
            }
            try await Task.sleep(for: .milliseconds(50))
        }
    }
}
#endif

#endif // ENABLE_WK_WEB_EXTENSIONS_IN_WEBDRIVER
