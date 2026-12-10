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

#if HAVE_APPKIT_GESTURES_SUPPORT && canImport(Recap)

import AppKit
import Foundation
import struct Foundation.URL
@_spi(Testing) @_spi(CrossImportOverlay) import WebKit
import _WebKit_SwiftUI
private import WebKit_Private.WKMenuItemIdentifiersPrivate
private import WebKit_Private.WKWebViewPrivate
private import WebKit_Private.WKWebViewPrivateForTestingMac
private import WebKit_Private._WKFrameTreeNode
import SwiftUI
import struct Swift.String
import Testing
@_spi(WebKitAdditions_Testing) private import TestWebKitAPILibrary
private import Recap
private import AppKit_Private.NSMenu_Private

extension MacTouchSupportTests {
    @MainActor
    @Suite(.serialized)
    final class DragLift: MacTouchSupportTestSuite {
        static let text = "Here's to the crazy ones."

        let recap = Recap.shared

        let page = WebPage()

        let windowHost: TestWindowHost

        init() async throws {
            let contentSize = NSSize(width: 800, height: 600)

            self.windowHost = TestWindowHost(size: contentSize) { [page] in
                WebView(page)
            }

            await NSApp.waitForActivation()
        }
    }

    @MainActor
    @Suite(.serialized)
    final class DragLiftWithSiteIsolation: MacTouchSupportTestSuite {
        static let text = "Here's to the crazy ones."

        let recap = Recap.shared

        let page: WebPage = {
            var configuration = WebPage.Configuration()
            configuration.siteIsolationEnabled = true
            return WebPage(configuration: configuration)
        }()

        let windowHost: TestWindowHost

        init() async throws {
            let contentSize = NSSize(width: 800, height: 600)

            self.windowHost = TestWindowHost(size: contentSize) { [page] in
                WebView(page)
            }

            await NSApp.waitForActivation()
        }
    }
}

extension MacTouchSupportTests.DragLift {
    @Test
    func contextMenuForTouchDragComesFromThePage() async throws {
        try await page.load(html: Self.linkHTML).wait()

        let linkBounds = try await viewBounds(ofElementWithID: "link")

        let requestedMenu = await page.backingWebView._requestContextMenuForTouchDragAtPoint(forTesting: linkBounds.center)
        let menu = try #require(requestedMenu)

        #expect(containsItem(withIdentifier: _WKMenuItemIdentifierOpenLink, in: menu))
        #expect(try await contextMenuEventCount() == 1)
    }

    @Test
    func contextMenuForTouchDragIsNilWhenThePagePreventsIt() async throws {
        let html = """
            \(Self.linkHTML)
            <script>
            document.addEventListener("contextmenu", event => event.preventDefault());
            </script>
            """
        try await page.load(html: html).wait()

        let linkBounds = try await viewBounds(ofElementWithID: "link")

        let menu = await page.backingWebView._requestContextMenuForTouchDragAtPoint(forTesting: linkBounds.center)

        #expect(menu == nil)
        #expect(try await contextMenuEventCount() == 1)
    }

    @Test
    func contextMenuForSupersededTouchDragIsNil() async throws {
        let html = """
            \(Self.linkHTML)
            <img id="image" src="400x400-green.png" width="100" height="100">
            """
        try await page.load(html: html, baseURL: try #require(Bundle.testResources.resourceURL)).wait()

        let linkBounds = try await viewBounds(ofElementWithID: "link")
        let imageBounds = try await viewBounds(ofElementWithID: "image")

        // Requests are handled in order, so the one at the image replaces the one at the link.
        let firstRequestFlag = RequestSentFlag()
        let superseded = Task.immediate {
            firstRequestFlag.sent = true
            return await page.backingWebView._requestContextMenuForTouchDragAtPoint(forTesting: linkBounds.center) != nil
        }
        try #require(firstRequestFlag.sent)

        let latestMenu = await page.backingWebView._requestContextMenuForTouchDragAtPoint(forTesting: imageBounds.center)

        #expect(await superseded.value == false)

        let menu = try #require(latestMenu)
        #expect(containsItem(withIdentifier: _WKMenuItemIdentifierCopyImage, in: menu))
        #expect(!containsItem(withIdentifier: _WKMenuItemIdentifierOpenLink, in: menu))

        // Both requests reach the page.
        #expect(try await contextMenuEventCount() == 2)
    }

    @Test
    func contextMenuForTouchDragIsNotPresented() async throws {
        try await page.load(html: Self.linkHTML).wait()

        let linkBounds = try await viewBounds(ofElementWithID: "link")

        let presentedMenus = try await recordingMenuPresentations {
            let menu = await page.backingWebView._requestContextMenuForTouchDragAtPoint(forTesting: linkBounds.center)
            #expect(menu != nil)
        }

        #expect(presentedMenus.count == 0)
    }

    @Test
    func contextMenuEventForTouchDragHasTheScreenPositionOfThePoint() async throws {
        let html = """
            <div id="target" style="width: 100px; height: 100px; background: black;"></div>
            <script>
            document.addEventListener("contextmenu", event => window.contextMenuScreenPosition = [event.screenX, event.screenY]);
            </script>
            """
        try await page.load(html: html).wait()

        let targetBounds = try await viewBounds(ofElementWithID: "target")
        let targetScreenBounds = try await screenBounds(ofElementWithID: "target")

        _ = await page.backingWebView._requestContextMenuForTouchDragAtPoint(forTesting: targetBounds.center)

        let screenPosition = try await page.callJavaScript(returning: [Double].self) { "return window.contextMenuScreenPosition;" }
        try #require(screenPosition.count == 2)
        #expect(abs(screenPosition[0] - Double(targetScreenBounds.center.x)) <= 1)
        #expect(abs(screenPosition[1] - Double(targetScreenBounds.center.y)) <= 1)
    }

    @Test
    func mouseEventsReachThePageWhileTheMenuForTouchDragIsBuilt() async throws {
        let html = """
            \(Self.linkHTML)
            <div id="target" style="width: 100px; height: 100px; background: black;"></div>
            <script>
            window.clickCount = 0;
            document.getElementById("target").addEventListener("click", () => window.clickCount++);
            </script>
            """
        try await page.load(html: html).wait()

        let linkBounds = try await viewBounds(ofElementWithID: "link")
        let targetBounds = try await viewBounds(ofElementWithID: "target")

        let uiDelegate = MenuHoldingUIDelegate()
        page.backingWebView.uiDelegate = uiDelegate

        let request = Task.immediate {
            await page.backingWebView._requestContextMenuForTouchDragAtPoint(forTesting: linkBounds.center) != nil
        }
        try await waitForCondition("The client was asked for the menu") {
            uiDelegate.heldMenuCount == 1
        }

        try sendMouseEvent(.leftMouseDown, at: targetBounds.center)
        try sendMouseEvent(.leftMouseUp, at: targetBounds.center)
        await page.waitForPendingMouseEvents()

        let clickCount = try await page.callJavaScript(returning: Int.self) { "return window.clickCount;" }
        #expect(clickCount == 1)

        uiDelegate.releaseMenu()
        #expect(await request.value)
    }

    @Test
    func menuForTouchDragDoesNotEndTheWaitForAnOrdinaryMenu() async throws {
        let html = """
            \(Self.linkHTML)
            <div id="target" style="width: 100px; height: 100px; background: black;"></div>
            <script>
            window.clickCount = 0;
            document.getElementById("target").addEventListener("click", () => window.clickCount++);
            </script>
            """
        try await page.load(html: html).wait()

        let linkBounds = try await viewBounds(ofElementWithID: "link")
        let targetBounds = try await viewBounds(ofElementWithID: "target")

        let uiDelegate = MenuHoldingUIDelegate()
        page.backingWebView.uiDelegate = uiDelegate

        _ = try await recordingMenuPresentations {
            try sendMouseEvent(.rightMouseDown, at: targetBounds.center)
            try sendMouseEvent(.rightMouseUp, at: targetBounds.center)
            try await waitForCondition("The client was asked for the ordinary menu") {
                uiDelegate.heldMenuCount == 1
            }

            let request = Task.immediate {
                await page.backingWebView._requestContextMenuForTouchDragAtPoint(forTesting: linkBounds.center) != nil
            }
            try await waitForCondition("The client was asked for the drag's menu") {
                uiDelegate.heldMenuCount == 2
            }
            uiDelegate.releaseMenu(at: 1)
            #expect(await request.value)
            #expect(page.backingWebView._activeMenu == nil)

            // The ordinary menu still holds back mouse events until it's shown.
            try sendMouseEvent(.leftMouseDown, at: targetBounds.center)
            try sendMouseEvent(.leftMouseUp, at: targetBounds.center)
            await page.waitForPendingMouseEvents()
            #expect(try await page.callJavaScript(returning: Int.self) { "return window.clickCount;" } == 0)

            uiDelegate.releaseMenu(at: 0)
        }

        try sendMouseEvent(.leftMouseDown, at: targetBounds.center)
        try sendMouseEvent(.leftMouseUp, at: targetBounds.center)
        await page.waitForPendingMouseEvents()
        #expect(try await page.callJavaScript(returning: Int.self) { "return window.clickCount;" } == 1)
    }

    @Test
    func contextMenuForTouchDragInSubframeThatRemovesItselfDoesNotCrash() async throws {
        let html = """
            <body style="margin: 0;">
            <iframe id="iframe" style="width: 300px; height: 300px; border: none;"></iframe>
            <script>
            window.loaded = true;
            const iframe = document.getElementById("iframe");
            const iframeDocument = iframe.contentDocument;
            iframeDocument.body.style.margin = "0";
            iframeDocument.body.innerHTML = '<div draggable="true" style="width: 100px; height: 100px; background: black;"></div>';
            iframeDocument.addEventListener("dragstart", event => event.dataTransfer.setData("text/plain", "dragged"));
            iframeDocument.addEventListener("contextmenu", event => {
                event.preventDefault();
                iframe.remove();
            });
            </script>
            </body>
            """
        try await page.load(html: html).wait()

        let dragPoint = CGPoint(x: 50, y: 50)
        let webProcessIdentifier = page.backingWebView._webProcessIdentifier
        try await withStandInMouseDrag(at: dragPoint) {
            let menu = await page.backingWebView._requestContextMenuForTouchDragAtPoint(forTesting: dragPoint)
            #expect(menu == nil)
        }

        #expect(page.backingWebView._webProcessIdentifier == webProcessIdentifier)
        let iframeWasRemoved = try await page.callJavaScript(returning: Bool.self) {
            "return window.loaded && !document.getElementById('iframe');"
        }
        #expect(iframeWasRemoved)
    }
}

extension MacTouchSupportTests.DragLiftWithSiteIsolation {
    @Test
    func contextMenuForTouchDragInCrossSiteIframeComesOnlyFromTheProcessThatStartedTheDrag() async throws {
        let iframeHTML = """
            <body style="margin: 0;">
            <div draggable="true" style="width: 100px; height: 100px; background: black;"></div>
            <script>
            window.contextMenuEventCount = 0;
            document.addEventListener("dragstart", event => event.dataTransfer.setData("text/plain", "dragged"));
            document.addEventListener("contextmenu", () => window.contextMenuEventCount++);
            </script>
            </body>
            """
        let sameSiteHTML = """
            <script>
            parent.sameSiteContextMenuEventCount = 0;
            document.addEventListener("contextmenu", () => parent.sameSiteContextMenuEventCount++);
            parent.sameSiteDocumentLoaded = true;
            </script>
            """

        var server = try HTTPServer(protocol: .http) {
            Route("/iframe") {
                iframeHTML
            }
            Route("/same-site") {
                sameSiteHTML
            }
        }

        try await server.run { serverConfiguration in
            // `127.0.0.1` and `localhost` are different sites, so the iframe begins in another process.
            let iframeURL = serverConfiguration.localhostAddress.appending(path: "iframe")
            let html = """
                <body style="margin: 0;">
                <iframe id="iframe" src="\(iframeURL.absoluteString)" style="width: 300px; height: 300px; border: none;"></iframe>
                </body>
                """
            try await page.load(html: html, baseURL: serverConfiguration.address).wait()
            await page.waitForNextPresentationUpdate()

            let iframe = WebPage.FrameInfo(try await #require(page.mainFrame?.childFrames.first?.info))
            try await waitForCondition("The iframe loaded") {
                try await page.callJavaScript(returning: Bool.self, in: iframe) { "return document.readyState === 'complete';" }
            }

            let dragPoint = CGPoint(x: 50, y: 50)
            try await withStandInMouseDrag(at: dragPoint) {
                _ = await page.backingWebView._requestContextMenuForTouchDragAtPoint(forTesting: dragPoint)
                let iframeContextMenuEventCount = try await page.callJavaScript(returning: Int.self, in: iframe) {
                    "return window.contextMenuEventCount;"
                }
                #expect(iframeContextMenuEventCount == 1)

                // Navigating to the main frame's site moves the frame into the main frame's process, which didn't start the drag.
                let sameSiteURL = serverConfiguration.address.appending(path: "same-site")
                try await page.callJavaScript { "document.getElementById('iframe').src = '\(sameSiteURL.absoluteString)';" }
                try await waitForCondition("The iframe loaded the main frame's site") {
                    try await page.callJavaScript(returning: Bool.self) { "return !!window.sameSiteDocumentLoaded;" }
                }

                let menu = await page.backingWebView._requestContextMenuForTouchDragAtPoint(forTesting: dragPoint)
                #expect(menu == nil)
                let sameSiteContextMenuEventCount = try await page.callJavaScript(returning: Int.self) {
                    "return window.sameSiteContextMenuEventCount;"
                }
                #expect(sameSiteContextMenuEventCount == 0)
            }
        }
    }
}

extension MacTouchSupportTests.DragLift {
    private static let linkHTML = """
        <a id="link" href="https://webkit.org" style="font-size: 30px; display: block;">WebKit Link</a>
        <script>
        window.contextMenuEventCount = 0;
        document.addEventListener("contextmenu", () => window.contextMenuEventCount++);
        </script>
        """

    private func contextMenuEventCount() async throws -> Int {
        try await page.callJavaScript(returning: Int.self) { "return window.contextMenuEventCount;" }
    }

    // The page isn't scrolled or inset, and the view is flipped, so viewport coordinates are view coordinates.
    private func viewBounds(ofElementWithID id: String) async throws -> CGRect {
        CGRect(try await page.callJavaScript(JavaScriptMessages.BoundingClientRect(elementID: id)))
    }

    private func containsItem(withIdentifier identifier: String, in menu: NSMenu) -> Bool {
        menu.items.contains { $0.identifier?.rawValue == identifier }
    }

    // Stands in for the NSMenu pop-up methods while `body` runs.
    private func recordingMenuPresentations(
        during body: @MainActor () async throws -> Void
    ) async throws -> RecordedMenuPresentations {
        typealias CompletionBlock = @convention(block) () -> Void
        typealias PopUpContextMenu =
            @MainActor @convention(block) (NSMenu.Type, NSMenu, _NSViewMenuContext, NSView, CompletionBlock?) -> Void
        typealias PopUpMenu = @MainActor @convention(block) (NSMenu, AnyObject, NSView) -> Void
        typealias PopUpContextMenuWithEvent = @MainActor @convention(block) (NSMenu.Type, NSMenu, NSEvent, NSView) -> Void

        let recorded = RecordedMenuPresentations()
        let popUpContextMenu: PopUpContextMenu = { _, _, _, _, completion in
            recorded.record()
            completion?()
        }
        let popUpMenu: PopUpMenu = { _, _, _ in
            recorded.record()
        }
        let popUpContextMenuWithEvent: PopUpContextMenuWithEvent = { _, _, _, _ in
            recorded.record()
        }

        try await withSwizzledObjectiveCClassMethod(
            class: NSMenu.self,
            replacing: #selector(NSMenu._popUpContextMenu(_:with:for:) as (NSMenu, _NSViewMenuContext, NSView) async -> Void),
            with: popUpContextMenu
        ) {
            try await withSwizzledObjectiveCInstanceMethod(
                replacing: NSMenu.self,
                name: NSSelectorFromString("_popUpMenuWithContext:forView:"),
                with: popUpMenu
            ) {
                try await withSwizzledObjectiveCClassMethod(
                    class: NSMenu.self,
                    replacing: #selector(NSMenu.popUpContextMenu(_:with:for:) as (NSMenu, NSEvent, NSView) -> Void),
                    with: popUpContextMenuWithEvent
                ) {
                    try await body()
                }
            }
        }

        return recorded
    }
}

extension MacTouchSupportTestSuite {
    // Sends a mouse event straight to the web view, at a point in view coordinates.
    fileprivate func sendMouseEvent(_ type: NSEvent.EventType, at point: CGPoint) throws {
        let webView = page.backingWebView
        let isUp = type == .leftMouseUp || type == .rightMouseUp
        let event = try #require(
            NSEvent.mouseEvent(
                with: type,
                location: webView.convert(point, to: nil),
                modifierFlags: [],
                timestamp: ProcessInfo.processInfo.systemUptime,
                windowNumber: window.windowNumber,
                context: nil,
                eventNumber: 0,
                clickCount: 1,
                pressure: isUp ? 0 : 1
            )
        )

        switch type {
        case .leftMouseDown:
            webView.mouseDown(with: event)
        case .leftMouseDragged:
            webView.mouseDragged(with: event)
        case .rightMouseDown:
            webView.rightMouseDown(with: event)
        case .rightMouseUp:
            webView.rightMouseUp(with: event)
        default:
            webView.mouseUp(with: event)
        }
    }

    // A stand-in session doesn't end by itself, so the drag stays the page's current one until `body` returns.
    fileprivate func withStandInMouseDrag(at point: CGPoint, during body: @MainActor () async throws -> Void) async throws {
        typealias BeginDraggingSession = @MainActor @convention(block) (NSView, NSArray, NSEvent, AnyObject) -> NSDraggingSession

        let standInSession = StandInDraggingSession()
        let beginDraggingSession: BeginDraggingSession = { _, _, _, _ in
            standInSession.began = true
            return standInSession.session
        }

        let drag: @MainActor () async throws -> Void = {
            try self.sendMouseEvent(.leftMouseDown, at: point)
            for offset in [10.0, 20.0, 30.0] {
                try self.sendMouseEvent(.leftMouseDragged, at: CGPoint(x: point.x + offset, y: point.y))
            }
            try await waitForCondition("The drag began") {
                standInSession.began
            }
        }

        try await withSwizzledObjectiveCInstanceMethod(
            replacing: NSView.self,
            name: #selector(NSView.beginDraggingSession(with:event:source:)),
            with: beginDraggingSession
        ) {
            try await drag()
        }

        let draggingSource = try #require(page.backingWebView as? any NSDraggingSource)
        defer {
            draggingSource.draggingSession?(standInSession.session, endedAt: .zero, operation: [])
        }
        try await body()
    }
}

/// Set when a request's `Task.immediate` starts, by which point its request is queued ahead of any made later.
@MainActor
private final class RequestSentFlag {
    var sent = false
}

/// A drag session that stands in for AppKit's, and whether it has begun.
@MainActor
private final class StandInDraggingSession {
    let session = NSDraggingSession()
    var began = false
}

/// Holds the context menus the page proposes until each one is released.
@MainActor
private final class MenuHoldingUIDelegate: NSObject, WKUIDelegate {
    private var heldMenus: [(menu: NSMenu, completionHandler: (NSMenu?) -> Void)] = []

    var heldMenuCount: Int {
        heldMenus.count
    }

    @objc(_webView:getContextMenuFromProposedMenu:forElement:userInfo:completionHandler:)
    func webView(
        _ webView: WKWebView,
        getContextMenuFromProposedMenu menu: NSMenu,
        forElement element: AnyObject,
        userInfo: AnyObject?,
        completionHandler: @escaping (NSMenu?) -> Void
    ) {
        heldMenus.append((menu, completionHandler))
    }

    // Answers with the menu the page proposed.
    func releaseMenu(at index: Int = 0) {
        let heldMenu = heldMenus.remove(at: index)
        heldMenu.completionHandler(heldMenu.menu)
    }
}

/// The number of menus presented while recording.
@MainActor
private final class RecordedMenuPresentations {
    private(set) var count = 0

    func record() {
        count += 1
    }
}

#endif // HAVE_APPKIT_GESTURES_SUPPORT && canImport(Recap)
