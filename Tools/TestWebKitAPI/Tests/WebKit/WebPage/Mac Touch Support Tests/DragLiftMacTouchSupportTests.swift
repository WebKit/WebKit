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
            configuration.enableSiteIsolation()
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

    @Test(.enabled(if: appKitOffersTouchDragsOfSelections, "Needs AppKit to offer WebKit the touch drag of a selection"))
    func declinedSelectionDragPresentsLongPressMenu() async throws {
        try await loadHTMLWithCrazySelected()

        try await page.callJavaScript {
            "document.addEventListener('dragstart', event => event.preventDefault());"
        }

        let crazyBounds = try await screenBoundsOfText("crazy")

        // A declined drag reports nil to AppKit, which then shows its long-press menu.
        let drags = try await recordingGestureDrags {
            let presentedMenus = try await recordingMenuPresentations(expectingAtLeast: 1) {
                await recap.play { composer in
                    composer.humanTap(at: crazyBounds.center, for: .seconds(1.2))
                }
            }

            #expect(presentedMenus.count == 1)
            let menu = try #require(presentedMenus.menus.first)
            #expect(containsItem(withIdentifier: _WKMenuItemIdentifierCopy, in: menu))
        }

        await page.waitForPendingMouseEvents()

        #expect(drags.count == 0)
        #expect(try await selectedText() == "crazy")
    }

    @Test(.enabled(if: appKitOffersTouchDragsOfSelections, "Needs AppKit to offer WebKit the touch drag of a selection"))
    func movingAfterDeclinedSelectionDragDoesNotDriveThePress() async throws {
        try await loadHTMLWithCrazySelected()
        try await recordPressedMouseMoves()

        try await page.callJavaScript {
            "document.addEventListener('dragstart', event => event.preventDefault());"
        }

        let crazyBounds = try await screenBoundsOfText("crazy")
        let moveEnd = CGPoint(x: crazyBounds.center.x + 150, y: crazyBounds.center.y)

        _ = try await recordingMenuPresentations(expectingAtLeast: 1) {
            await recap.play { composer in
                composer.drag(withStart: crazyBounds.center, end: moveEnd, duration: .seconds(0.6), tapAndWait: .seconds(0.8))
            }
        }

        await page.waitForPendingMouseEvents()

        let leftButtonEvents = try await page.callJavaScript(returning: [String].self) { "return window.leftButtonEvents;" }

        // Only the move that starts the drag is sent with the button down; the drag's press ends when it's declined.
        #expect(leftButtonEvents == ["mousedown", "mouseup"])
        #expect(try await pressedMouseMoveCount() <= 1)
    }

    @Test(.disabled(if: appKitOffersTouchDragsOfSelections, "AppKit lifts the selection instead"))
    func holdingImageInsideSelectionShowsItsMenuWithoutDragging() async throws {
        try await loadHTMLWithImageInsideSelection()

        let imageBounds = try await screenBounds(ofElementWithID: "image")

        // Our drag press takes the press over the image, and only drags once the touch moves, so the image keeps its menu.
        let drags = try await recordingGestureDrags {
            let presentedMenus = try await recordingMenuPresentations(expectingAtLeast: 1) {
                await withMockedImageAnalyzer(response: .success(.init(lines: [])), after: .zero) {
                    await recap.play { composer in
                        composer.humanTap(at: imageBounds.center, for: .seconds(2))
                    }
                }
            }

            #expect(presentedMenus.count == 1)
        }

        await page.waitForPendingMouseEvents()

        #expect(drags.count == 0)
    }

    @Test(.enabled(if: appKitOffersTouchDragsOfSelections, "Needs AppKit to offer WebKit the touch drag of a selection"))
    func holdingImageInsideSelectionLiftsTheSelection() async throws {
        try await loadHTMLWithImageInsideSelection()
        try await recordDragAndContextMenuEvents()
        try await recordPressedMouseMoves()

        let imageBounds = try await screenBounds(ofElementWithID: "image")

        // A real session, so that AppKit presents the menu once the drag dwells.
        var presentedMenus: RecordedMenuPresentations?
        let drags = try await recordingGestureDrags(expectingAtLeast: 1, startingRealDrags: true) {
            presentedMenus = try await recordingMenuPresentations(expectingAtLeast: 1) {
                await withMockedImageAnalyzer(response: .success(.init(lines: [])), after: .zero) {
                    await recap.play { composer in
                        composer.humanTap(at: imageBounds.center, for: .seconds(1.2))
                    }
                }
                try await waitForDragEnd()
            }
        }

        #expect(drags.gestureNames == ["NSTextSelectionManager.DragPress"])
        #expect(presentedMenus?.count == 1)
        let events = try await dragAndContextMenuEvents()
        #expect(events == ["dragstart", "contextmenu", "dragend"])

        // Our drag press didn't also begin, which would have pressed the mouse a second time.
        let leftButtonEvents = try await page.callJavaScript(returning: [String].self) { "return window.leftButtonEvents;" }
        #expect(leftButtonEvents.filter { $0 == "mousedown" }.count == 1)
    }

    @Test(.enabled(if: appKitOffersTouchDragsOfSelections, "Needs AppKit to offer WebKit the touch drag of a selection"))
    func holdingStillOnSelectionInEditableTextLiftsIt() async throws {
        try await loadHTMLWithCrazySelected(contentEditable: true)

        let crazyBounds = try await screenBoundsOfText("crazy")

        // The text input context holds the events that start the drag, so the drag mustn't be taken as declined before then.
        let drags = try await recordingGestureDrags(expectingAtLeast: 1) {
            let presentedMenus = try await recordingMenuPresentations {
                await recap.play { composer in
                    composer.humanTap(at: crazyBounds.center, for: .seconds(1.2))
                }
            }

            #expect(presentedMenus.count == 0)
        }

        #expect(drags.gestureNames == ["NSTextSelectionManager.DragPress"])
    }

    @Test(.enabled(if: appKitOffersTouchDragsOfSelections, "Needs AppKit to offer WebKit the touch drag of a selection"))
    func movingAfterRefusedSelectionDragDoesNotDriveThePress() async throws {
        try await loadHTMLWithCrazySelected()
        try await recordPressedMouseMoves()

        let crazyBounds = try await screenBoundsOfText("crazy")
        let moveEnd = CGPoint(x: crazyBounds.center.x + 150, y: crazyBounds.center.y)

        // AppKit refuses the session, so the drag ends before it begins.
        let drags = try await recordingGestureDrags(expectingAtLeast: 1, refusingDrags: true) {
            _ = try await recordingMenuPresentations(expectingAtLeast: 1) {
                await recap.play { composer in
                    composer.drag(withStart: crazyBounds.center, end: moveEnd, duration: .seconds(0.6), tapAndWait: .seconds(0.8))
                }
            }
        }

        await page.waitForPendingMouseEvents()

        #expect(drags.count == 1)
        #expect(try await pressedMouseMoveCount() <= 1)
    }

    @Test(.enabled(if: appKitOffersTouchDragsOfSelections, "Needs AppKit to offer WebKit the touch drag of a selection"))
    func rangeInputTracksAfterSelectionDragOvertakesDragPressCleanup() async throws {
        let html = """
            <body style="margin: 0;">
            <div id="div" style="font-size: 30px;">\(Self.text)</div>
            <a id="link" href="https://webkit.org" style="font-size: 30px; display: block;">WebKit Link</a>
            <input id="slider" type="range" min="0" max="10" value="0" style="display: block; margin: 50px; width: 300px;">
            <script>
            window.sliderValue = 0;
            document.getElementById("slider").addEventListener("input", event => window.sliderValue = Number(event.target.value));
            document.addEventListener("dragstart", event => event.preventDefault());
            const link = document.getElementById("link");
            link.addEventListener("click", event => event.preventDefault());
            // Keeps our drag press's cleanup for the link waiting until the selection's press has begun.
            link.addEventListener("mouseup", () => {
                const end = performance.now() + 1000;
                while (performance.now() < end) { }
            });
            </script>
            </body>
            """
        try await page.load(html: html).wait()
        try await selectCrazy()

        let linkBounds = try await screenBounds(ofElementWithID: "link")
        let crazyBounds = try await screenBoundsOfText("crazy")

        _ = try await recordingMenuPresentations(expectingAtLeast: 1) {
            await recap.play { composer in
                composer.humanTap(at: linkBounds.center, for: .seconds(0.5))
                composer.humanTap(at: crazyBounds.center, for: .seconds(1.2))
            }
        }

        await page.waitForPendingMouseEvents()

        let sliderBounds = try await screenBounds(ofElementWithID: "slider")
        await recap.play { composer in
            composer.drag(
                withStart: CGPoint(x: sliderBounds.minX + 10, y: sliderBounds.center.y),
                end: CGPoint(x: sliderBounds.maxX, y: sliderBounds.center.y),
                duration: .seconds(0.5),
            )
        }

        await page.waitForPendingMouseEvents()

        let sliderValue = try await page.callJavaScript(returning: Int.self) { "return window.sliderValue;" }
        #expect(sliderValue > 0)
    }

    // This and the next test use real drag sessions, since AppKit gives a stand-in session no drag context menu controller.
    @Test(.enabled(if: appKitOffersTouchDragsOfSelections, "Needs AppKit to offer WebKit the touch drag of a selection"))
    func holdingStillOnSelectionPresentsItsMenuOnceTheDragDwells() async throws {
        try await loadHTMLWithCrazySelected()
        try await recordDragAndContextMenuEvents()

        let crazyBounds = try await screenBoundsOfText("crazy")

        var presentedMenus: RecordedMenuPresentations?
        let drags = try await recordingGestureDrags(expectingAtLeast: 1, startingRealDrags: true) {
            presentedMenus = try await recordingMenuPresentations(expectingAtLeast: 1) {
                await recap.play { composer in
                    composer.humanTap(at: crazyBounds.center, for: .seconds(1.2))
                }
                try await waitForDragEnd()
            }
        }

        #expect(drags.gestureNames == ["NSTextSelectionManager.DragPress"])
        let gestureState = try #require(drags.gestureStates.first)
        #expect(gestureState == .began || gestureState == .changed)
        #expect(presentedMenus?.count == 1)
        let menu = try #require(presentedMenus?.menus.first)
        #expect(containsItem(withIdentifier: _WKMenuItemIdentifierCopy, in: menu))
        let events = try await dragAndContextMenuEvents()
        #expect(events == ["dragstart", "contextmenu", "dragend"])
        #expect(try await selectedText() == "crazy")
    }

    @Test(.enabled(if: appKitOffersTouchDragsOfSelections, "Needs AppKit to offer WebKit the touch drag of a selection"))
    func draggingSelectionAwayBeforeTheDwellDoesNotAskForItsMenu() async throws {
        try await loadHTMLWithCrazySelected()
        try await recordDragAndContextMenuEvents()

        let crazyBounds = try await screenBoundsOfText("crazy")
        let moveEnd = CGPoint(x: crazyBounds.center.x + 200, y: crazyBounds.center.y + 150)

        var presentedMenus: RecordedMenuPresentations?
        let drags = try await recordingGestureDrags(expectingAtLeast: 1, startingRealDrags: true) {
            presentedMenus = try await recordingMenuPresentations {
                await recap.play { composer in
                    composer.drag(withStart: crazyBounds.center, end: moveEnd, duration: .seconds(0.5), tapAndWait: .seconds(0.45))
                }
                try await waitForDragEnd()
            }
        }

        #expect(drags.gestureNames == ["NSTextSelectionManager.DragPress"])
        #expect(presentedMenus?.count == 0)
        let events = try await dragAndContextMenuEvents()
        #expect(events == ["dragstart", "dragend"])
    }

    @Test(.enabled(if: appKitOffersTouchDragsOfSelections, "Needs AppKit to offer WebKit the touch drag of a selection"))
    func liftedSelectionIsDrawnOnAPlatterInThePageBackgroundColor() async throws {
        let html = """
            <body style="background-color: yellow;">
            <div id="div" style="font-size: 30px; color: blue;">\(Self.text)</div>
            </body>
            """
        try await page.load(html: html).wait()
        try await selectCrazy()

        let crazyBounds = try await screenBoundsOfText("crazy")
        let crazyViewBounds = try await viewBoundsOfText("crazy")

        let drags = try await recordingGestureDrags(expectingAtLeast: 1) {
            await recap.play { composer in
                composer.humanTap(at: crazyBounds.center, for: .seconds(0.5))
            }
        }

        #expect(drags.gestureNames == ["NSTextSelectionManager.DragPress"])
        let item = try #require(drags.first?.items.first)
        try expectPlatter(item, around: crazyViewBounds, color: Self.yellow, textColor: Self.blue)
    }

    @Test(.enabled(if: appKitOffersTouchDragsOfSelections, "Needs AppKit to offer WebKit the touch drag of a selection"))
    func liftedSelectionThatWouldBeIllegibleOnThePlatterKeepsItsBackground() async throws {
        // A gradient is a background image, so the platter's color comes from the page instead: white, like the text.
        let html = """
            <body style="background-color: white;">
            <div id="div" style="font-size: 30px; color: white; background-image: linear-gradient(black, black);">\(Self.text)</div>
            </body>
            """
        try await page.load(html: html).wait()
        try await selectCrazy()

        let crazyBounds = try await screenBoundsOfText("crazy")
        let crazyViewBounds = try await viewBoundsOfText("crazy")

        let drags = try await recordingGestureDrags(expectingAtLeast: 1) {
            await recap.play { composer in
                composer.humanTap(at: crazyBounds.center, for: .seconds(0.5))
            }
        }

        let item = try #require(drags.first?.items.first)
        try expectPlatter(item, around: crazyViewBounds, color: Self.white, textColor: Self.white)
        let image = try #require(item.image)
        #expect(middleRowColors(of: image).contains { compareColors($0, Self.black, tolerance: 0.1) })
    }

    @Test(.enabled(if: appKitOffersTouchDragsOfSelections, "Needs AppKit to offer WebKit the touch drag of a selection"))
    func liftedSelectionWithAnImageIncludesOnlyWhatIsSelected() async throws {
        let baseURL = try #require(Bundle.testResources.resourceURL)
        let html = """
            <body style="background-color: yellow;">
            <div style="font-size: 30px; color: blue;">
            <span id="before">Not selected</span> <span id="first">first</span> <img id="image" src="400x400-green.png" width="30" height="30"><br>
            <span id="last">last</span> not selected
            </div>
            </body>
            """
        try await page.load(html: html, baseURL: baseURL).wait()
        try await page.callJavaScript {
            """
            const first = document.getElementById("first").firstChild;
            const last = document.getElementById("last").firstChild;
            getSelection().setBaseAndExtent(first, 0, last, last.length);
            """
        }
        await page.waitForNextPresentationUpdate()

        let firstBounds = try await screenBounds(ofElementWithID: "first")
        let imageViewBounds = try await viewBounds(ofElementWithID: "image")
        let beforeViewBounds = try await viewBounds(ofElementWithID: "before")

        let drags = try await recordingGestureDrags(expectingAtLeast: 1) {
            await recap.play { composer in
                composer.humanTap(at: firstBounds.center, for: .seconds(0.5))
            }
        }

        #expect(drags.gestureNames == ["NSTextSelectionManager.DragPress"])
        let item = try #require(drags.first?.items.first)
        let image = try #require(item.image)
        let imageCenter = CGPoint(x: imageViewBounds.midX - item.frame.minX, y: imageViewBounds.midY - item.frame.minY)
        #expect(compareColors(pixelColor(of: image, at: imageCenter), Self.green, tolerance: 0.02))
        // The words before the selection share its first line, but aren't lifted with it.
        let beforeTheSelection = CGPoint(x: beforeViewBounds.midX - item.frame.minX, y: beforeViewBounds.minY + 6 - item.frame.minY)
        #expect(try #require(pixelColor(of: image, at: beforeTheSelection)).alphaComponent == 0)
    }

    @Test
    func touchDraggedLinkIsLiftedOnAPlatter() async throws {
        let html = """
            <body style="background-color: yellow;">
            <a id="link" href="https://webkit.org" style="font-size: 30px; color: blue;">WebKit Link</a>
            \(Self.recordLinkBoundsAtDragStart)
            </body>
            """
        try await page.load(html: html).wait()

        let linkBounds = try await screenBounds(ofElementWithID: "link")
        let drags = try await recordingTouchDrag(from: linkBounds.center)

        #expect(drags.gestureNames == ["WKDragPressGesture"])
        let linkViewBounds = try await linkViewBoundsAtDragStart()
        let item = try #require(drags.first?.items.first)
        try expectPlatter(item, around: linkViewBounds, color: Self.yellow, textColor: Self.blue)
    }

    @Test
    func touchDraggedLinkOnTwoLinesIsLiftedOnAPlatterShapedToItsLines() async throws {
        let html = """
            <body style="background-color: yellow;">
            <div style="font-size: 30px;">Some text <a id="link" href="https://webkit.org" style="color: blue;">a <b id="bold">bold</b> link<br>on <i>two</i> lines</a></div>
            \(Self.recordLinkBoundsAtDragStart)
            </body>
            """
        try await page.load(html: html).wait()

        let boldBounds = try await screenBounds(ofElementWithID: "bold")
        let drags = try await recordingTouchDrag(from: boldBounds.center)

        #expect(drags.gestureNames == ["WKDragPressGesture"])
        let linkViewBounds = try await linkViewBoundsAtDragStart()
        let item = try #require(drags.first?.items.first)
        #expect(item.frame.insetBy(dx: 8, dy: 4).contains(linkViewBounds))
        // The link's first line starts after "Some text", so the platter has nothing in its top left corner.
        let image = try #require(item.image)
        let beforeTheLink = try #require(pixelColor(of: image, at: CGPoint(x: 16, y: 12)))
        #expect(beforeTheLink.alphaComponent == 0)
    }

    @Test
    func touchDraggedImageIsFullyOpaque() async throws {
        try await loadHTMLWithImage()

        let imageBounds = try await screenBounds(ofElementWithID: "image")
        let drags = try await recordingTouchDrag(from: imageBounds.center)

        #expect(drags.gestureNames == ["WKDragPressGesture"])
        let image = try #require(drags.first?.items.first?.image)
        let center = try #require(pixelColor(of: image, at: CGPoint(x: image.size.width / 2, y: image.size.height / 2)))
        #expect(center.alphaComponent > 0.95)
    }

    @Test
    func mouseDraggedImageIsStillDimmed() async throws {
        try await loadHTMLWithImage()

        let imageViewBounds = try await viewBounds(ofElementWithID: "image")
        let items = try await withStandInMouseDrag(at: imageViewBounds.center) {}

        let image = try #require(items.first?.image)
        let center = try #require(pixelColor(of: image, at: CGPoint(x: image.size.width / 2, y: image.size.height / 2)))
        #expect(abs(center.alphaComponent - 0.75) < 0.05)
    }
}

#if HAVE_APPKIT_DRAG_CONTEXT_MENU_PROVIDER
extension MacTouchSupportTests.DragLift {
    @Test
    func holdingStillOnLinkLiftsItAtTheMediumPress() async throws {
        try await page.load(html: Self.linkHTML).wait()
        let linkBounds = try await screenBounds(ofElementWithID: "link")

        // Perfectly still, so that only the drag press itself can start the drag.
        let drags = try await recordingGestureDrags(expectingAtLeast: 1) {
            await recap.play { composer in
                composer.drag(withStart: linkBounds.center, end: linkBounds.center, duration: .seconds(0.6))
            }
        }

        #expect(drags.gestureNames == ["WKDragPressGesture"])
        let gestureState = try #require(drags.gestureStates.first)
        #expect(gestureState == .began || gestureState == .changed)
    }

    @Test
    func holdingStillOnImageLiftsItAtTheMediumPress() async throws {
        try await loadHTMLWithImage()
        let imageBounds = try await screenBounds(ofElementWithID: "image")

        let drags = try await recordingGestureDrags(expectingAtLeast: 1) {
            await withMockedImageAnalyzer(response: .success(.init(lines: [])), after: .zero) {
                await recap.play { composer in
                    composer.drag(withStart: imageBounds.center, end: imageBounds.center, duration: .seconds(0.6))
                }
            }
        }

        #expect(drags.gestureNames == ["WKDragPressGesture"])
        let gestureState = try #require(drags.gestureStates.first)
        #expect(gestureState == .began || gestureState == .changed)
    }

    @Test
    func holdingStillOnDraggableElementDoesNotLiftIt() async throws {
        let html = #"<div id="draggable" draggable="true" style="width: 200px; height: 100px; background: blue;"></div>"#
        try await page.load(html: html).wait()
        let draggableBounds = try await screenBounds(ofElementWithID: "draggable")

        // Only links and images lift at the medium press; other draggable content still waits for the touch to move.
        let drags = try await recordingGestureDrags {
            await recap.play { composer in
                composer.drag(withStart: draggableBounds.center, end: draggableBounds.center, duration: .seconds(0.6))
            }
        }
        await page.waitForPendingMouseEvents()

        #expect(drags.count == 0)
    }

    @Test
    func holdingStillOnLinkPresentsItsMenuOnceTheDragDwells() async throws {
        try await page.load(html: Self.linkHTML).wait()
        try await recordDragAndContextMenuEvents()
        let linkBounds = try await screenBounds(ofElementWithID: "link")

        var presentedMenus: RecordedMenuPresentations?
        let drags = try await recordingGestureDrags(expectingAtLeast: 1, startingRealDrags: true) {
            presentedMenus = try await recordingMenuPresentations(expectingAtLeast: 1) {
                await recap.play { composer in
                    composer.humanTap(at: linkBounds.center, for: .seconds(2))
                }
                try await waitForDragEnd()
            }
        }

        #expect(drags.gestureNames == ["WKDragPressGesture"])
        // The drag's menu, and not the long press's as well.
        #expect(presentedMenus?.count == 1)
        #expect(presentedMenus?.menusPresentedByDrags.count == 1)
        let menu = try #require(presentedMenus?.menus.first)
        #expect(containsItem(withIdentifier: _WKMenuItemIdentifierOpenLink, in: menu))
        let events = try await dragAndContextMenuEvents()
        #expect(events == ["dragstart", "contextmenu", "dragend"])
    }

    @Test
    func draggingLinkAwayBeforeTheDwellDoesNotAskForItsMenu() async throws {
        try await page.load(html: Self.linkHTML).wait()
        try await recordDragAndContextMenuEvents()
        let linkBounds = try await screenBounds(ofElementWithID: "link")
        let moveEnd = CGPoint(x: linkBounds.center.x + 200, y: linkBounds.center.y + 150)

        // Still moving once the dwell would have elapsed, so a dwell that movement didn't cancel would show its menu.
        var presentedMenus: RecordedMenuPresentations?
        let drags = try await recordingGestureDrags(expectingAtLeast: 1, startingRealDrags: true) {
            presentedMenus = try await recordingMenuPresentations {
                await recap.play { composer in
                    composer.drag(withStart: linkBounds.center, end: moveEnd, duration: .seconds(1), tapAndWait: .seconds(0.45))
                }
                try await waitForDragEnd()
            }
        }

        #expect(drags.gestureNames == ["WKDragPressGesture"])
        #expect(presentedMenus?.count == 0)
        let events = try await dragAndContextMenuEvents()
        #expect(events == ["dragstart", "dragend"])
    }

    @Test
    func declinedLinkDragPresentsLongPressMenu() async throws {
        let html = """
            \(Self.linkHTML)
            <script>
            document.addEventListener("dragstart", event => event.preventDefault());
            </script>
            """
        try await page.load(html: html).wait()
        let linkBounds = try await screenBounds(ofElementWithID: "link")

        var presentedMenus: RecordedMenuPresentations?
        let drags = try await recordingGestureDrags {
            presentedMenus = try await recordingMenuPresentations(expectingAtLeast: 1) {
                await recap.play { composer in
                    composer.humanTap(at: linkBounds.center, for: .seconds(2))
                }
            }
        }
        await page.waitForPendingMouseEvents()

        #expect(drags.count == 0)
        #expect(presentedMenus?.count == 1)
        #expect(presentedMenus?.menusPresentedByDrags.isEmpty == true)
        let menu = try #require(presentedMenus?.menus.first)
        #expect(containsItem(withIdentifier: _WKMenuItemIdentifierOpenLink, in: menu))
        #expect(try await contextMenuEventCount() == 1)
    }
}
#endif // HAVE_APPKIT_DRAG_CONTEXT_MENU_PROVIDER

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
    private static let yellow = NSColor(srgbRed: 1, green: 1, blue: 0, alpha: 1)
    private static let blue = NSColor(srgbRed: 0, green: 0, blue: 1, alpha: 1)
    private static let green = NSColor(srgbRed: 0, green: 128.0 / 255, blue: 0, alpha: 1)
    private static let white = NSColor(srgbRed: 1, green: 1, blue: 1, alpha: 1)
    private static let black = NSColor(srgbRed: 0, green: 0, blue: 0, alpha: 1)

    // The touch pans the page until the drag starts, so a test measures the link then.
    private static let recordLinkBoundsAtDragStart = """
        <script>
        document.addEventListener("dragstart", () => {
            const bounds = document.getElementById("link").getBoundingClientRect();
            window.linkBoundsAtDragStart = [bounds.x, bounds.y, bounds.width, bounds.height];
        });
        </script>
        """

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

    private func recordDragAndContextMenuEvents() async throws {
        try await page.callJavaScript {
            """
            window.dragAndContextMenuEvents = [];
            for (const type of ['dragstart', 'dragend', 'contextmenu'])
                document.addEventListener(type, event => window.dragAndContextMenuEvents.push(event.type));
            """
        }
    }

    private func dragAndContextMenuEvents() async throws -> [String] {
        try await page.callJavaScript(returning: [String].self) { "return window.dragAndContextMenuEvents;" }
    }

    private func waitForDragEnd() async throws {
        try await waitForCondition("The drag ended") {
            try await dragAndContextMenuEvents().contains("dragend")
        }
    }

    // The page isn't scrolled or inset, and the view is flipped, so viewport coordinates are view coordinates.
    private func viewBounds(ofElementWithID id: String) async throws -> CGRect {
        CGRect(try await page.callJavaScript(JavaScriptMessages.BoundingClientRect(elementID: id)))
    }

    private func viewBoundsOfText(_ text: String) async throws -> CGRect {
        let range = try #require(Self.text.utf16Range(of: text))
        return CGRect(try await page.callJavaScript(JavaScriptMessages.BoundingClientRect(in: "div", range: range)))
    }

    private func linkViewBoundsAtDragStart() async throws -> CGRect {
        let bounds = try await page.callJavaScript(returning: [Double].self) { "return window.linkBoundsAtDragStart ?? [];" }
        try #require(bounds.count == 4, "The page saw the link's dragstart")
        return CGRect(x: bounds[0], y: bounds[1], width: bounds[2], height: bounds[3])
    }

    private func loadHTMLWithImage() async throws {
        let baseURL = try #require(Bundle.testResources.resourceURL)
        let html = #"<img id="image" src="400x400-green.png" style="display: block; margin: 50px;">"#
        try await page.load(html: html, baseURL: baseURL).wait()
    }

    // Moves before the long press would present a menu; the mock spares an image's drag press the wait for Live Text.
    private func recordingTouchDrag(from point: CGPoint) async throws -> RecordedGestureDrags {
        let end = CGPoint(x: point.x + 100, y: point.y + 100)
        return try await recordingGestureDrags(expectingAtLeast: 1) {
            await withMockedImageAnalyzer(response: .success(.init(lines: [])), after: .zero) {
                await recap.play { composer in
                    composer.drag(withStart: point, end: end, duration: .seconds(0.5), tapAndWait: .seconds(0.5))
                }
            }
        }
    }

    // AppKit pads the platter by 12 points beside the content, 7 above it and 8 below, and rounds its corners by 12.
    private func expectPlatter(
        _ item: RecordedGestureDrags.Item,
        around contentBounds: CGRect,
        color: NSColor,
        textColor: NSColor,
        sourceLocation: SourceLocation = #_sourceLocation
    ) throws {
        #expect(item.frame.insetBy(dx: 8, dy: 4).contains(contentBounds), sourceLocation: sourceLocation)
        #expect(item.frame.width < contentBounds.width + 40, sourceLocation: sourceLocation)
        #expect(item.frame.height < contentBounds.height + 30, sourceLocation: sourceLocation)

        let image = try #require(item.image, sourceLocation: sourceLocation)
        let padding = try #require(pixelColor(of: image, at: CGPoint(x: 4, y: image.size.height / 2)), sourceLocation: sourceLocation)
        #expect(compareColors(padding, color, tolerance: 0.02), sourceLocation: sourceLocation)
        let corner = try #require(pixelColor(of: image, at: .zero), sourceLocation: sourceLocation)
        #expect(corner.alphaComponent == 0, sourceLocation: sourceLocation)

        #expect(middleRowColors(of: image).contains { compareColors($0, textColor, tolerance: 0.1) }, sourceLocation: sourceLocation)
    }

    private func middleRowColors(of image: NSImage) -> [NSColor] {
        stride(from: 12.0, to: image.size.width - 12, by: 1)
            .compactMap {
                pixelColor(of: image, at: CGPoint(x: $0, y: image.size.height / 2))
            }
    }

    private func containsItem(withIdentifier identifier: String, in menu: NSMenu) -> Bool {
        menu.items.contains { $0.identifier?.rawValue == identifier }
    }

    private func loadHTMLWithCrazySelected(contentEditable: Bool = false) async throws {
        try await loadHTML(contentEditable: contentEditable)
        try await selectCrazy()
    }

    private func selectCrazy() async throws {
        let crazyRange = try #require(Self.text.utf16Range(of: "crazy"))
        let crazySelection = JavaScriptSelection.range(
            base: .init(in: "div", at: crazyRange.lowerBound),
            extent: .init(in: "div", at: crazyRange.upperBound)
        )
        try await page.callJavaScript(JavaScriptMessages.SetSelection(crazySelection))
        await page.waitForNextPresentationUpdate()
    }

    private func loadHTMLWithImageInsideSelection() async throws {
        let baseURL = try #require(Bundle.testResources.resourceURL)
        let html = #"<div style="font-size: 30px;">Before <img id="image" src="400x400-green.png" width="200" height="200"> after</div>"#
        try await page.load(html: html, baseURL: baseURL).wait()

        await page.selectAll()
        await page.waitForNextPresentationUpdate()
    }

    private func selectedText() async throws -> String {
        try await page.callJavaScript(returning: String.self) { "return getSelection().toString();" }
    }

    private func recordPressedMouseMoves() async throws {
        try await page.callJavaScript {
            """
            window.leftButtonEvents = [];
            window.pressedMouseMoveCount = 0;
            for (const type of ['mousedown', 'mouseup']) {
                document.addEventListener(type, event => {
                    if (!event.button)
                        window.leftButtonEvents.push(event.type);
                });
            }
            document.addEventListener('mousemove', event => {
                if (event.buttons & 1)
                    window.pressedMouseMoveCount++;
            });
            """
        }
    }

    private func pressedMouseMoveCount() async throws -> Int {
        try await page.callJavaScript(returning: Int.self) { "return window.pressedMouseMoveCount;" }
    }

    // A drag can start after `body` returns, so the stand-in stays until `expectedCount` drags have begun, or for 2 seconds.
    // With `startingRealDrags`, each drag is only observed, and goes on to start for real; with `refusingDrags`, AppKit refuses it.
    private func recordingGestureDrags(
        expectingAtLeast expectedCount: Int = 0,
        startingRealDrags: Bool = false,
        refusingDrags: Bool = false,
        during body: @MainActor () async throws -> Void
    ) async throws -> RecordedGestureDrags {
        typealias BeginDraggingSession =
            @MainActor @convention(block) (NSView, NSArray, NSGestureRecognizer, AnyObject) -> NSDraggingSession?
        typealias OriginalBeginDraggingSession =
            @convention(c) (NSView, Selector, NSArray, NSGestureRecognizer, AnyObject) -> NSDraggingSession?

        let selector = #selector(NSView.beginDraggingSession(items:gesture:source:))
        let recorded = RecordedGestureDrags()

        // Safety: `OriginalBeginDraggingSession` matches the C signature of the method's implementation.
        unsafe try await withSwizzledObjectiveCInstanceMethod(
            replacing: NSView.self,
            name: selector,
            wrapping: { originalImplementation in
                let original = unsafe unsafeBitCast(originalImplementation, to: OriginalBeginDraggingSession.self)
                let beginDraggingSession: BeginDraggingSession = { view, items, gesture, source in
                    recorded.record(gesture, items: items.compactMap { $0 as? NSDraggingItem })
                    if refusingDrags {
                        return nil
                    }
                    return startingRealDrags ? original(view, selector, items, gesture, source) : NSDraggingSession()
                }
                return beginDraggingSession
            },
            perform: {
                try await body()
                try await waitUntil { recorded.count >= expectedCount }
            }
        )

        return recorded
    }

    // Stands in for the NSMenu pop-up methods until `expectedCount` menus have been presented, or for 2 seconds.
    private func recordingMenuPresentations(
        expectingAtLeast expectedCount: Int = 0,
        during body: @MainActor () async throws -> Void
    ) async throws -> RecordedMenuPresentations {
        typealias CompletionBlock = @convention(block) () -> Void
        typealias PopUpContextMenu =
            @MainActor @convention(block) (NSMenu.Type, NSMenu, _NSViewMenuContext, NSView, CompletionBlock?) -> Void
        typealias PopUpMenu = @MainActor @convention(block) (NSMenu, AnyObject, NSView) -> Void
        typealias PopUpContextMenuWithEvent = @MainActor @convention(block) (NSMenu.Type, NSMenu, NSEvent, NSView) -> Void

        let recorded = RecordedMenuPresentations()
        let popUpContextMenu: PopUpContextMenu = { _, menu, _, _, completion in
            recorded.record(menu)
            completion?()
        }
        let popUpMenu: PopUpMenu = { menu, _, _ in
            recorded.record(menu, presentedByDrag: true)
        }
        let popUpContextMenuWithEvent: PopUpContextMenuWithEvent = { _, menu, _, _ in
            recorded.record(menu)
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
                    try await waitUntil { recorded.count >= expectedCount }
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
    @discardableResult
    fileprivate func withStandInMouseDrag(
        at point: CGPoint,
        during body: @MainActor () async throws -> Void
    ) async throws -> [RecordedGestureDrags.Item] {
        typealias BeginDraggingSession = @MainActor @convention(block) (NSView, NSArray, NSEvent, AnyObject) -> NSDraggingSession

        let standInSession = StandInDraggingSession()
        let beginDraggingSession: BeginDraggingSession = { _, items, _, _ in
            standInSession.began = true
            standInSession.items = items.compactMap { ($0 as? NSDraggingItem).map(RecordedGestureDrags.Item.init) }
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
        return standInSession.items
    }
}

// The touch drag of a selection needs AppKit to offer it to WebKit (rdar://188886125).
private let appKitOffersTouchDragsOfSelections: Bool = {
    guard let controllerClass = NSClassFromString("NSDragContextMenuController") as? NSObject.Type else {
        return false
    }
    return controllerClass.instancesRespond(to: NSSelectorFromString("setContextMenuProvider:"))
}()

/// Waits up to 2 seconds for `condition`.
@MainActor
private func waitUntil(_ condition: @MainActor () -> Bool) async throws {
    for _ in 0..<100 {
        if condition() {
            return
        }
        try await Task.sleep(for: .milliseconds(20))
    }
}

/// Set when a request's `Task.immediate` starts, by which point its request is queued ahead of any made later.
@MainActor
private final class RequestSentFlag {
    var sent = false
}

/// A drag session that stands in for AppKit's, whether it has begun, and the items it began with.
@MainActor
private final class StandInDraggingSession {
    let session = NSDraggingSession()
    var began = false
    var items: [RecordedGestureDrags.Item] = []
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

/// The gesture-driven drags begun while recording.
@MainActor
private final class RecordedGestureDrags {
    struct Item {
        let frame: CGRect
        let image: NSImage?

        @MainActor
        init(_ draggingItem: NSDraggingItem) {
            frame = draggingItem.draggingFrame
            image = draggingItem.imageComponents?.first { $0.key == .icon }?.contents as? NSImage
        }
    }

    struct Drag {
        let gestureState: NSGestureRecognizer.State
        let gestureName: String?
        let items: [Item]
    }

    private(set) var drags: [Drag] = []

    var count: Int {
        drags.count
    }

    var first: Drag? {
        drags.first
    }

    var gestureStates: [NSGestureRecognizer.State] {
        drags.map(\.gestureState)
    }

    var gestureNames: [String?] {
        drags.map(\.gestureName)
    }

    func record(_ gesture: NSGestureRecognizer, items: [NSDraggingItem]) {
        drags.append(Drag(gestureState: gesture.state, gestureName: gesture.name, items: items.map(Item.init)))
    }
}

/// The menus presented while recording.
@MainActor
private final class RecordedMenuPresentations {
    private(set) var menus: [NSMenu] = []
    // An NSDragContextMenuController presents its menu through a different NSMenu method than a long press does.
    private(set) var menusPresentedByDrags: [NSMenu] = []

    var count: Int {
        menus.count
    }

    func record(_ menu: NSMenu, presentedByDrag: Bool = false) {
        menus.append(menu)
        if presentedByDrag {
            menusPresentedByDrags.append(menu)
        }
    }
}

#endif // HAVE_APPKIT_GESTURES_SUPPORT && canImport(Recap)
