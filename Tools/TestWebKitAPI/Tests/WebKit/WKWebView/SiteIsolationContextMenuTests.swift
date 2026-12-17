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

#if WTF_PLATFORM_MAC

private import AppKit
private import TestWebKitAPILibrary
#if ENABLE_IPC_TESTING_API
private import TestWebKitAPILibrary.Helpers.cocoa.TestUIDelegate
#endif
private import TestWebKitAPILibrary.Helpers.cocoa.TestWKWebView
import Testing
import WebKit
private import WebKit_Private.WKFrameInfoPrivate
#if ENABLE_APP_HIGHLIGHTS
private import WebKit_Private.WKWebViewConfigurationPrivate
#endif
private import WebKit_Private.WKWebViewPrivate
private import WebKit_Private.WKWebViewPrivateForTestingMac
#if ENABLE_APP_HIGHLIGHTS
private import WebKit_Private._WKAppHighlight
private import WebKit_Private._WKAppHighlightDelegate
#endif

import struct Foundation.URL
import struct Swift.String

#if ENABLE_APP_HIGHLIGHTS
// Records the app highlights that WebKit asks its delegate to store.
@MainActor
private final class AppHighlightRecorder: NSObject, @preconcurrency _WKAppHighlightDelegate {
    private(set) var storedHighlights: [_WKAppHighlight] = []

    // swift-format-ignore: NoLeadingUnderscores
    func _webView(
        _ webView: WKWebView?,
        store highlight: _WKAppHighlight?,
        inNewGroup: Bool,
        requestOriginatedInApp: Bool
    ) {
        if let highlight {
            storedHighlights.append(highlight)
        }
    }
}
#endif // ENABLE_APP_HIGHLIGHTS

// Records the context menus that WebKit pops up and the strings it speaks, instead of showing or speaking them.
@MainActor
private final class ContextMenuRecorder {
    private(set) var poppedUpMenuCount = 0

    private(set) var spokenStrings: [String] = []

    func recordPoppedUpMenu() {
        poppedUpMenuCount += 1
    }

    func recordSpokenString(_ string: String) {
        spokenStrings.append(string)
    }
}

// The tests swizzle NSMenu and NSApplication methods, use the worker's general pasteboard, and toggle process-wide
// TextChecker/NSUserDefaults state, so they must not run concurrently with each other within this suite.
@MainActor
@Suite(.serialized, .timeLimit(.minutes(1)))
struct SiteIsolationContextMenuTests {
    private static let webViewFrame = CGRect(x: 0, y: 0, width: 400, height: 400)

    // An iframe from another site at the top left of the main frame.
    private static let iframeElement =
        "<iframe id='frame' src='https://webkit.org/iframe' style='display: block; width: 300px; height: 150px; border: none'></iframe>"

    // A point in the iframe, in window coordinates, which start at the bottom left of the web view.
    private static let pointInIframe = NSPoint(x: 50, y: 350)

    #if ENABLE_IPC_TESTING_API
    // A web process can only ask for a context menu for a frame that it hosts. The UI process ignores a request that
    // names a frame in another process, rather than treating it as an invalid message.
    @Test
    func contextMenuRequestForFrameInAnotherProcessIsIgnored() async throws {
        var server = try HTTPServer(protocol: .httpsProxy) {
            Route("/mainframe") {
                "<body style='margin: 0; font-size: 40px'><div>main frame text</div><iframe src='https://webkit.org/iframe'></iframe></body>"
            }

            Route("/iframe") {
                "<body>iframe</body>"
            }
        }

        try await server.run { serverConfiguration in
            let configuration = WKWebViewConfiguration(httpsProxyFor: serverConfiguration)
            configuration.setFeature("IPCTestingAPIEnabled", enabled: true)
            // Record invalid messages, instead of terminating the web process that sends one.
            configuration.setFeature("IgnoreInvalidMessageWhenIPCTestingAPIEnabled", enabled: true)
            let (webView, navigationDelegate) = siteIsolatedWebViewAndDelegate(
                configuration: configuration,
                frame: CGRect(x: 0, y: 0, width: 800, height: 600)
            )
            defer { extendLifetime(navigationDelegate) }

            var requestedMenuCount = 0
            let uiDelegate = TestUIDelegate()
            defer { extendLifetime(uiDelegate) }
            uiDelegate.getContextMenuFromProposedMenu = { _, _, _, completionHandler in
                requestedMenuCount += 1
                // Without a menu, nothing pops up.
                completionHandler?(nil)
            }
            webView.uiDelegate = uiDelegate

            webView.load(URLRequest(url: try requireNonNil(URL(string: "https://example.com/mainframe"))))
            try await navigationDelegate.waitForDidFinishNavigation()
            expectEqual(
                await webView.frameTreesInProcesses(),
                [
                    .local("https://example.com", children: [.remote]),
                    .remote(children: [.local("https://webkit.org")]),
                ]
            )
            let childFrame = try requireNonNil(await webView.firstChildFrame)

            // Keep the main frame's request without its header, which IPC.sendMessage adds back.
            try await webView.callJavaScript {
                """
                window.capturedRequest = null;
                IPC.addOutgoingMessageListener('UI', message => {
                    if (!window.capturedRequest && message.name === IPC.messages.WebPageProxy_ShowContextMenuFromFrame.name)
                        window.capturedRequest = Array.from(new Uint8Array(message.buffer).slice(16));
                });
                """
            }

            // Right-click the main frame's text.
            webView.rightClick(at: NSPoint(x: 20, y: 580))
            try await waitForCondition("the main frame to ask for a context menu") {
                guard requestedMenuCount == 1 else {
                    return false
                }
                return try await webView.callJavaScript(returning: Bool.self) { "return !!window.capturedRequest" }
            }
            let request = try await webView.callJavaScript(returning: [Int].self) { "return window.capturedRequest" }

            // Sends the main frame's request again from the process of a frame, and returns the invalid message that the
            // UI process recorded, if any.
            func replayRequest(from frame: WKFrameInfo?) async throws -> String {
                try await webView.callJavaScript(returning: String.self, in: frame, arguments: ["request": request]) {
                    """
                    IPC.sendMessage('UI', IPC.pageID, IPC.messages.WebPageProxy_ShowContextMenuFromFrame.name, new Uint8Array(request));
                    const reply = IPC.sendSyncMessage('UI', 0, IPC.messages.WebProcessProxy_TakeInvalidMessageStringForTesting.name, 1000, []);
                    return reply?.arguments?.[0]?.value ?? '';
                    """
                }
            }

            expectEqual(try await replayRequest(from: childFrame), "")
            expectEqual(requestedMenuCount, 1)

            expectEqual(try await replayRequest(from: nil), "")
            try await waitForCondition("the main frame's process to ask for a context menu again") {
                requestedMenuCount >= 2
            }
            await webView.nextPresentationUpdate()
            // A menu for the request from the iframe's process would have been asked for by now.
            expectEqual(requestedMenuCount, 2)
        }
    }
    #endif // ENABLE_IPC_TESTING_API

    // An item that acts on the frame of a context menu is dropped if the frame moves to another process while the menu
    // is open, as it would reach a process that didn't ask for the menu.
    @Test
    func contextMenuItemIsDroppedAfterFrameMovesToAnotherProcess() async throws {
        // The main frame's input keeps the focus, as the iframe's pages cancel mouse downs. So speaking the iframe's text
        // shows that Start Speaking acts on the frame of the menu, rather than on the focused frame.
        var server = try HTTPServer(protocol: .httpsProxy) {
            Route("/example") {
                "<body style='margin: 0'>\(Self.iframeElement)<input id='input'></body>"
            }

            Route("/iframe") {
                "<body style='margin: 0; font-size: 60px' onmousedown='event.preventDefault()'>subframe</body>"
            }

            Route("/navigated") {
                """
                <body style='margin: 0; font-size: 60px' onmousedown='event.preventDefault()'>navigated</body>
                <script>onload = () => alert('navigated')</script>
                """
            }
        }

        try await server.run { serverConfiguration in
            try await withContextMenusAndSpeechRecorded { recorder in
                let (webView, navigationDelegate) = siteIsolatedWebViewAndDelegate(
                    configuration: .init(httpsProxyFor: serverConfiguration),
                    frame: Self.webViewFrame
                )
                defer { extendLifetime(navigationDelegate) }
                let alertRecorder = AlertRecorder()
                defer { extendLifetime(alertRecorder) }
                webView.uiDelegate = alertRecorder

                try await loadPageWithCrossSiteIframe(in: webView, navigationDelegate: navigationDelegate)
                try await webView.callJavaScript { "document.getElementById('input').focus()" }

                try await rightClickIframe(in: webView, recorder: recorder)
                let movedFrame = try await moveIframeToMainFrameProcess(in: webView, alertRecorder: alertRecorder)

                try chooseContextMenuItem(titled: "Start Speaking", in: webView)
                // Had the item reached the iframe's new process, its request for the text to speak would be answered
                // before this script runs.
                try await webView.callJavaScript(in: movedFrame) { "" }
                await webView.nextPresentationUpdate()
                expectEqual(recorder.spokenStrings, [])

                // A menu that the iframe's new process asks for works.
                try await rightClickIframe(in: webView, recorder: recorder)
                try chooseContextMenuItem(titled: "Start Speaking", in: webView)
                try await waitForCondition("the iframe's text to be spoken") {
                    !recorder.spokenStrings.isEmpty
                }
                expectEqual(recorder.spokenStrings, ["navigated"])
            }
        }
    }

    // Settings such as Smart Quotes belong to the UI process, so choosing one applies it even after the frame of the
    // menu moves to another process.
    @Test
    func contextMenuSettingAppliesAfterFrameMovesToAnotherProcess() async throws {
        var server = try HTTPServer(protocol: .httpsProxy) {
            Route("/example") {
                "<body style='margin: 0'>\(Self.iframeElement)</body>"
            }

            Route("/iframe") {
                "<body contenteditable style='margin: 0; font-size: 60px'>subframe</body>"
            }

            Route("/navigated") {
                """
                <body contenteditable style='margin: 0; font-size: 60px'>navigated</body>
                <script>onload = () => alert('navigated')</script>
                """
            }
        }

        try await server.run { serverConfiguration in
            try await withContextMenusAndSpeechRecorded { recorder in
                let (webView, navigationDelegate) = siteIsolatedWebViewAndDelegate(
                    configuration: .init(httpsProxyFor: serverConfiguration),
                    frame: Self.webViewFrame
                )
                defer { extendLifetime(navigationDelegate) }
                let alertRecorder = AlertRecorder()
                defer { extendLifetime(alertRecorder) }
                webView.uiDelegate = alertRecorder

                try await loadPageWithCrossSiteIframe(in: webView, navigationDelegate: navigationDelegate)

                // The setting applies to every web view in the process, and is saved in the user defaults.
                let wasEnabled = webView.isAutomaticQuoteSubstitutionEnabled
                defer { webView.isAutomaticQuoteSubstitutionEnabled = wasEnabled }

                try await rightClickIframe(in: webView, recorder: recorder)
                try await moveIframeToMainFrameProcess(in: webView, alertRecorder: alertRecorder)

                try chooseContextMenuItem(titled: "Smart Quotes", in: webView)
                expectNotEqual(webView.isAutomaticQuoteSubstitutionEnabled, wasEnabled)
            }
        }
    }

    // Choosing Copy from the context menu of an unfocused cross-site iframe copies the iframe's text without moving
    // focus away from the main frame.
    @Test
    func contextMenuCopyInUnfocusedCrossOriginFrame() async throws {
        var server = try HTTPServer(protocol: .httpsProxy) {
            Route("/example") {
                "<iframe src='https://webkit.org/iframe'></iframe><input id='input'>"
            }

            Route("/iframe") {
                """
                <body style='margin: 0; font-size: 100px'>hello
                <script>addEventListener('mousedown', event => event.preventDefault())</script>
                </body>
                """
            }
        }

        try await server.run { serverConfiguration in
            try await withContextMenusRecorded { recorder in
                let (webView, navigationDelegate) = siteIsolatedWebViewAndDelegate(
                    configuration: .init(httpsProxyFor: serverConfiguration),
                    frame: Self.webViewFrame
                )
                defer { extendLifetime(navigationDelegate) }

                try await loadPageWithCrossSiteIframe(in: webView, navigationDelegate: navigationDelegate)
                try await webView.callJavaScript { "document.getElementById('input').focus()" }

                NSPasteboard.general.clearContents()
                defer { NSPasteboard.general.clearContents() }

                try await rightClickIframe(in: webView, recorder: recorder)
                try chooseContextMenuItem(titled: "Copy", in: webView)

                try await waitForCondition("the iframe's text to be copied to the pasteboard") {
                    NSPasteboard.general.string(forType: .string) == "hello"
                }
                expectEqual(try await webView.callJavaScript(returning: String.self) { "return document.activeElement.id" }, "input")
            }
        }
    }

    // Choosing Paste from the context menu of a cross-site iframe grants pasteboard access to the iframe's process and
    // inserts the pasted text there.
    @Test
    func contextMenuPasteInCrossOriginFrame() async throws {
        var server = try HTTPServer(protocol: .httpsProxy) {
            Route("/example") {
                "<iframe src='https://webkit.org/iframe'></iframe>"
            }

            Route("/iframe") {
                "<div id='editor' contenteditable style='width: 200px; height: 100px'></div>"
            }
        }

        try await server.run { serverConfiguration in
            try await withContextMenusRecorded { recorder in
                NSPasteboard.general.clearContents()
                NSPasteboard.general.setString("hello", forType: .string)
                defer { NSPasteboard.general.clearContents() }

                let (webView, navigationDelegate) = siteIsolatedWebViewAndDelegate(
                    configuration: .init(httpsProxyFor: serverConfiguration),
                    frame: Self.webViewFrame
                )
                defer { extendLifetime(navigationDelegate) }

                try await loadPageWithCrossSiteIframe(in: webView, navigationDelegate: navigationDelegate)
                await webView.nextPresentationUpdate()
                let childFrame = try requireNonNil(await webView.firstChildFrame)

                webView.sendClick(at: Self.pointInIframe)
                try await rightClickIframe(in: webView, recorder: recorder)
                try chooseContextMenuItem(titled: "Paste", in: webView)

                try await waitForCondition("the pasted text to appear in the iframe's editor") {
                    try await webView.callJavaScript(returning: String.self, in: childFrame, userGesture: false) {
                        "return document.getElementById('editor').textContent"
                    } == "hello"
                }
            }
        }
    }

    #if ENABLE_APP_HIGHLIGHTS
    // Choosing New Quick Note from the context menu of an unfocused cross-site iframe highlights the selected text in
    // the iframe's process rather than in the focused main frame.
    @Test
    func contextMenuQuickNoteInCrossOriginIframe() async throws {
        var server = try HTTPServer(protocol: .httpsProxy) {
            Route("/example") {
                "<body style='margin: 0'>\(Self.iframeElement)main frame text <input id='input'></body>"
            }

            Route("/iframe") {
                "<body style='margin: 0; font-size: 60px' onmousedown='event.preventDefault()'>subframe</body>"
            }
        }

        try await server.run { serverConfiguration in
            try await withContextMenusRecorded { recorder in
                let configuration = WKWebViewConfiguration(httpsProxyFor: serverConfiguration)
                configuration._appHighlightsEnabled = true
                let (webView, navigationDelegate) = siteIsolatedWebViewAndDelegate(
                    configuration: configuration,
                    frame: Self.webViewFrame
                )
                defer { extendLifetime(navigationDelegate) }
                let appHighlightRecorder = AppHighlightRecorder()
                defer { extendLifetime(appHighlightRecorder) }
                webView._appHighlightDelegate = appHighlightRecorder

                try await loadPageWithCrossSiteIframe(in: webView, navigationDelegate: navigationDelegate)
                try await webView.callJavaScript { "document.getElementById('input').focus()" }

                try await rightClickIframe(in: webView, recorder: recorder)
                try chooseContextMenuItem(titled: "New Quick Note", in: webView)

                try await waitForCondition("the iframe's text to be stored as an app highlight") {
                    !appHighlightRecorder.storedHighlights.isEmpty
                }
                expectEqual(appHighlightRecorder.storedHighlights.count, 1)
                let highlight = try requireNonNil(appHighlightRecorder.storedHighlights.first)
                expectEqual(highlight.text, "subframe")
            }
        }
    }
    #endif // ENABLE_APP_HIGHLIGHTS

    // Runs `body` with the context menus that WebKit pops up recorded, instead of shown.
    private func withContextMenusRecorded(_ body: @MainActor (ContextMenuRecorder) async throws -> Void) async throws {
        let recorder = ContextMenuRecorder()

        let popUpContextMenu: @MainActor @convention(block) (AnyObject, NSMenu?, NSEvent?, NSView?) -> Void = { _, _, _, _ in
            recorder.recordPoppedUpMenu()
        }

        try await withSwizzledObjectiveCInstanceMethod(
            replacing: NSMenu.self,
            name: NSSelectorFromString("_popUpContextMenu:withEvent:forView:"),
            with: popUpContextMenu
        ) {
            try await body(recorder)
        }
    }

    // Runs `body` with the context menus that WebKit pops up and the strings it speaks recorded, instead of shown or
    // spoken.
    private func withContextMenusAndSpeechRecorded(_ body: @MainActor (ContextMenuRecorder) async throws -> Void) async throws {
        try await withContextMenusRecorded { recorder in
            let speakString: @MainActor @convention(block) (AnyObject, NSString?) -> Void = { _, string in
                recorder.recordSpokenString((string as String?) ?? "")
            }

            try await withSwizzledObjectiveCInstanceMethod(
                replacing: NSApplication.self,
                name: NSSelectorFromString("speakString:"),
                with: speakString
            ) {
                try await body(recorder)
            }
        }
    }

    // Loads https://example.com/example, and checks that its iframe is in another process.
    private func loadPageWithCrossSiteIframe(
        in webView: TestWKWebView,
        navigationDelegate: TestNavigationDelegate,
        fileID: String = #fileID,
        filePath: String = #filePath,
        line: Int = #line,
        column: Int = #column
    ) async throws {
        let url = try requireNonNil(
            URL(string: "https://example.com/example"),
            fileID: fileID,
            filePath: filePath,
            line: line,
            column: column
        )
        webView.load(URLRequest(url: url))
        try await navigationDelegate.waitForDidFinishNavigation()
        expectEqual(
            await webView.frameTreesInProcesses(),
            [
                .local("https://example.com", children: [.remote]),
                .remote(children: [.local("https://webkit.org")]),
            ],
            fileID: fileID,
            filePath: filePath,
            line: line,
            column: column
        )
    }

    // Right-clicks the iframe, and waits for its context menu to pop up. The menu stays open, as nothing tracks it.
    private func rightClickIframe(in webView: TestWKWebView, recorder: ContextMenuRecorder) async throws {
        let poppedUpMenuCount = recorder.poppedUpMenuCount
        webView.rightClick(at: Self.pointInIframe)
        try await waitForCondition("the iframe's context menu to pop up") {
            recorder.poppedUpMenuCount > poppedUpMenuCount
        }
    }

    // Navigates the iframe to a page from the main frame's site, which moves it into the main frame's process, and waits
    // for the page to load.
    @discardableResult
    private func moveIframeToMainFrameProcess(
        in webView: TestWKWebView,
        alertRecorder: AlertRecorder,
        fileID: String = #fileID,
        filePath: String = #filePath,
        line: Int = #line,
        column: Int = #column
    ) async throws -> WKFrameInfo {
        try await webView.callJavaScript { "document.getElementById('frame').src = 'https://example.com/navigated'" }
        expectEqual(
            try await alertRecorder.nextAlert(),
            "navigated",
            fileID: fileID,
            filePath: filePath,
            line: line,
            column: column
        )

        let movedFrame = try requireNonNil(
            await webView.firstChildFrame,
            fileID: fileID,
            filePath: filePath,
            line: line,
            column: column
        )
        expectEqual(
            movedFrame._processIdentifier,
            webView._webProcessIdentifier,
            fileID: fileID,
            filePath: filePath,
            line: line,
            column: column
        )
        return movedFrame
    }

    // Chooses an item of the open context menu, or of one of its submenus, as if the user picked it.
    private func chooseContextMenuItem(
        titled title: String,
        in webView: WKWebView,
        fileID: String = #fileID,
        filePath: String = #filePath,
        line: Int = #line,
        column: Int = #column
    ) throws {
        let contextMenu = try requireNonNil(
            webView._activeMenu,
            "No context menu is open",
            fileID: fileID,
            filePath: filePath,
            line: line,
            column: column
        )
        let (menu, index) = try requireNonNil(
            contextMenu.descendantItem(titled: title),
            "The context menu has no item titled \(title)",
            fileID: fileID,
            filePath: filePath,
            line: line,
            column: column
        )
        menu.performActionForItem(at: index)
    }
}

extension NSMenu {
    // The first item with a title in the menu or in its submenus, as the menu that contains it and its index there.
    // This avoids NSMenuItem.menu, which is unowned(unsafe).
    fileprivate func descendantItem(titled title: String) -> (menu: NSMenu, index: Int)? {
        for (index, item) in items.enumerated() {
            if item.title == title {
                return (self, index)
            }
            if let descendant = item.submenu?.descendantItem(titled: title) {
                return descendant
            }
        }
        return nil
    }
}

#endif // WTF_PLATFORM_MAC
