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

import Foundation
import struct Foundation.URL
@_spi(Testing) @_spi(CrossImportOverlay) import WebKit
import _WebKit_SwiftUI
private import WebKit_Private.WKPreferencesPrivate
import SwiftUI
import struct Swift.String
private import struct TestWebKitAPILibrary.DOMRect
import Testing
@_spi(WebKitAdditions_Testing) private import TestWebKitAPILibrary
private import Recap
private import Synchronization
private import AppKit_Private.NSScrollView_Private
private import AppKit_Private.NSMenu_Private
private import WebKit_Private.WKFrameInfoPrivate

extension MacTouchSupportTests {
    @MainActor
    @Suite(.serialized, .timeLimit(.minutes(1)))
    final class Basic: MacTouchSupportTestSuite {
        static var text = "Here's to the crazy ones."

        let recap = Recap.shared

        let page: WebPage = {
            var configuration = WebPage.Configuration()
            configuration.requiresUserActionForEditingControlsManager = true
            return WebPage(configuration: configuration)
        }()

        let windowHost: TestWindowHost

        init() async throws {
            let contentSize = NSSize(width: 800, height: 600)

            self.windowHost = TestWindowHost(size: contentSize) { [page] in
                WebView(page)
                    .webViewBackForwardNavigationGestures(.enabled)
            }

            await NSApp.waitForActivation()
        }
    }
}

extension MacTouchSupportTests.Basic {
    @Test(
        .bug("https://webkit.org/b/314880", "Only mouse tracking mode produces pointer events"),
        arguments: [true, false]
    )
    func singleTapFiresPointerMouseAndClickEvents(contentEditable: Bool) async throws {
        try await loadHTML(contentEditable: contentEditable)

        let expectedEvents: [DOMEventType] = [.pointerdown, .pointerup, .mousedown, .mouseup, .click]

        try await page.callJavaScript(JavaScriptMessages.InstallEventLog(in: "div", for: expectedEvents))

        if contentEditable {
            // FIXME: <rdar://177201499> This workaround establishes a selection first so that the synthetic tap does not change the
            // insertion point.
            try await page.callJavaScript(JavaScriptMessages.SetSelection(in: "div", offset: 0))
            await page.waitForNextPresentationUpdate()
        }

        let toBounds = try await screenBoundsOfText("to")

        await recap.play { composer in
            composer.humanTap(at: toBounds.center, for: .seconds(0.05))
        }

        await page.waitForPendingMouseEvents()
        await page.waitForNextPresentationUpdate()

        let actual = try await page.callJavaScript(JavaScriptMessages.EventLog())
        #expect(actual.map(\.type) == expectedEvents)
    }

    @Test(
        .bug("https://webkit.org/b/324987")
    )
    func singleTapReportsHeldButtonAndPressure() async throws {
        try await loadHTML()

        try await page.callJavaScript {
            """
            window.fieldLog = [];
            for (const type of ["pointerdown", "mousedown", "pointerup", "mouseup", "click"]) {
                document.addEventListener(type, event => {
                    window.fieldLog.push(`${event.type}:${event.buttons}:${event.pressure ?? "-"}:${event.webkitForce}`);
                });
            }
            """
        }

        let toBounds = try await screenBoundsOfText("to")

        await recap.play { composer in
            composer.humanTap(at: toBounds.center, for: .seconds(0.05))
        }

        await page.waitForPendingMouseEvents()
        await page.waitForNextPresentationUpdate()

        let fieldLog = try await page.callJavaScript(returning: [String].self) {
            """
            return window.fieldLog;
            """
        }

        #expect(
            fieldLog == [
                "pointerdown:1:0.5:0",
                "pointerup:0:0:0",
                "mousedown:1:-:1",
                "mouseup:0:-:0",
                "click:0:0:0",
            ]
        )
    }

    @Test
    func singleTapFiresEventsForListenersOnTheDocument() async throws {
        try await loadHTML()

        let expectedEvents: [DOMEventType] = [.pointerdown, .pointerup, .mousedown, .mouseup, .click]

        try await page.callJavaScript(JavaScriptMessages.InstallEventLog(in: .document, for: expectedEvents))

        let toBounds = try await screenBoundsOfText("to")

        await recap.play { composer in
            composer.humanTap(at: toBounds.center, for: .seconds(0.05))
        }

        await page.waitForPendingMouseEvents()
        await page.waitForNextPresentationUpdate()

        let actual = try await page.callJavaScript(JavaScriptMessages.EventLog())
        #expect(actual.map(\.type) == expectedEvents)
    }

    @Test
    func singleTapReportsMovementFromLastKnownMousePosition() async throws {
        let html = """
            <!DOCTYPE html>
            <div id="start" style="position: absolute; left: 50px; top: 50px; width: 100px; height: 100px;"></div>
            <div id="target" onclick="void(0)" style="position: absolute; left: 350px; top: 250px; width: 100px; height: 100px;"></div>
            """
        try await page.load(html: html).wait()
        await page.waitForNextPresentationUpdate()

        try await establishElementUnderMouse(byRestingCursorOnElementWithID: "start")

        try await page.callJavaScript {
            """
            window.movementLog = [];
            document.addEventListener("mousemove", event => {
                window.movementLog.push([event.movementX, event.movementY]);
            });
            """
        }

        let targetBounds = try await screenBounds(ofElementWithID: "target")

        await recap.play { composer in
            composer.humanTap(at: targetBounds.center, for: .seconds(0.05))
        }

        await page.waitForPendingMouseEvents()
        await page.waitForNextPresentationUpdate()

        let movementLog = try await page.callJavaScript(returning: [[Double]].self) {
            """
            return window.movementLog;
            """
        }

        // The centers of #start and #target are 300px apart horizontally and 200px apart vertically.
        let movement = try #require(movementLog.first, "tapping #target did not dispatch a mousemove")
        #expect(abs(movement[0] - 300) <= 1)
        #expect(abs(movement[1] - 200) <= 1)
    }

    @Test(arguments: [Recap.KeyboardModifiers(), .shift, .option, .command, .all])
    func singleTapReportsHeldModifierKeys(modifiers: Recap.KeyboardModifiers) async throws {
        let expectedEvents: [DOMEventType] = [.pointerdown, .pointerup, .mousedown, .mouseup, .click]

        try await loadHTML()

        try await page.callJavaScript(
            """
            window.eventLog = [];

            const target = document.getElementById("div");
            target.style.webkitUserSelect = "none";

            for (const type of eventTypes) {
                target.addEventListener(type, event => {
                    const active = [
                        event.shiftKey ? "shift" : null,
                        event.altKey ? "alt" : null,
                        event.ctrlKey ? "ctrl" : null,
                        event.metaKey ? "meta" : null,
                    ].filter(name => name !== null).sort().join(",");

                    window.eventLog.push(`${event.type}(${active})`);
                });
            }
            """,
            arguments: ["eventTypes": expectedEvents.map(\.rawValue)]
        )

        let toBounds = try await screenBoundsOfText("to")

        await recap.play { composer in
            composer.holdingModifiers(modifiers) {
                composer.humanTap(at: toBounds.center, for: .seconds(0.05))
            }
        }

        await page.waitForPendingMouseEvents()
        await page.waitForNextPresentationUpdate()

        let observed = try await page.callJavaScript(returning: [String].self) {
            "return window.eventLog;"
        }

        let active = modifiers.domNames.sorted().joined(separator: ",")
        #expect(observed == expectedEvents.map { "\($0.rawValue)(\(active))" })
    }

    @Test(
        arguments: [Duration.seconds(0.5), .seconds(1.0)]
    )
    func touchAndHoldReportsPointerEventsSpanningTheHold(holdDuration: Duration) async throws {
        try await loadHTML()

        try await page.callJavaScript(
            """
            window.eventLog = [];

            const target = document.getElementById("div");
            // As every touch-and-hold widget does, so that the hold isn't claimed by text selection.
            target.style.webkitUserSelect = "none";

            for (const type of ["pointerdown", "pointerup"])
                target.addEventListener(type, event => window.eventLog.push(event));
            """
        )

        let toBounds = try await screenBoundsOfText("to")

        await recap.play { composer in
            composer.humanTap(at: toBounds.center, for: holdDuration)
        }

        await page.waitForPendingMouseEvents()
        await page.waitForNextPresentationUpdate()

        let types = try await page.callJavaScript(returning: [String].self) {
            "return window.eventLog.map(event => event.type);"
        }
        #expect(types == ["pointerdown", "pointerup"])

        let elapsed = try await page.callJavaScript(returning: Double.self) {
            "return window.eventLog[1].timeStamp - window.eventLog[0].timeStamp;"
        }
        #expect(Duration.milliseconds(elapsed) > holdDuration / 2)

        let pressures = try await page.callJavaScript(returning: [Double].self) {
            "return window.eventLog.map(event => event.pressure);"
        }
        #expect(pressures == [0.5, 0])

        let buttons = try await page.callJavaScript(returning: [Double].self) {
            "return window.eventLog.map(event => event.buttons);"
        }
        #expect(buttons == [1, 0])
    }

    @Test
    func touchAndHoldInSubframeReportsPointerEventsSpanningTheHold() async throws {
        try await page.load(html: subframeHostMarkup).wait()

        try await page.callJavaScript {
            """
            const frame = document.getElementById("frame");
            const subframeDocument = frame.contentDocument;
            subframeDocument.body.style.margin = "0";
            subframeDocument.body.innerHTML = `\(subframeTargetMarkup)`;

            window.eventLog = [];
            for (const type of ["pointerdown", "pointerup"]) {
                subframeDocument.getElementById("target").addEventListener(type, event => {
                    window.eventLog.push({ type: event.type, timeStamp: event.timeStamp, x: event.clientX, y: event.clientY, inSubframe: event.view === frame.contentWindow });
                });
            }
            """
        }
        await page.waitForNextPresentationUpdate()

        let frameBounds = try await screenBounds(ofElementWithID: "frame")

        await recap.play { composer in
            composer.humanTap(at: frameBounds.center, for: .seconds(0.5))
        }

        await page.waitForPendingMouseEvents()
        await page.waitForNextPresentationUpdate()

        try await expectTouchAndHoldInSubframe(heldFor: .seconds(0.5)) {
            "return window.eventLog;"
        }
    }

    @Test
    func touchAndHoldInCrossSiteSubframeReportsPointerEventsSpanningTheHold() async throws {
        page.setWebFeature("SiteIsolationEnabled", enabled: true)

        var server = try HTTPServer(protocol: .http) {
            Route("/") {
                """
                \(subframeHostMarkup)
                <script>
                window.subframeIsReady = false;
                window.eventLog = [];
                window.addEventListener("message", event => {
                    if (event.data === "ready")
                        window.subframeIsReady = true;
                    else
                        window.eventLog.push(event.data);
                });
                document.getElementById("frame").src = `http://localhost:${location.port}/subframe.html`;
                </script>
                """
            }
            Route("/subframe.html") {
                """
                <body style="margin: 0">
                \(subframeTargetMarkup)
                <script>
                for (const type of ["pointerdown", "pointerup"]) {
                    document.getElementById("target").addEventListener(type, event => {
                        parent.postMessage({ type: event.type, timeStamp: event.timeStamp, x: event.clientX, y: event.clientY, inSubframe: true }, "*");
                    });
                }
                parent.postMessage("ready", "*");
                </script>
                </body>
                """
            }
        }

        try await server.run { configuration in
            try await page.load(configuration.address).wait()
            try #require(try await waitUntil("return window.subframeIsReady;"))
            await page.waitForNextPresentationUpdate()

            let mainFrame = try #require(await page.mainFrame)
            let subframe = try #require(mainFrame.childFrames.first)
            try #require(subframe.info._processIdentifier != mainFrame.info._processIdentifier)

            let frameBounds = try await screenBounds(ofElementWithID: "frame")

            await recap.play { composer in
                composer.humanTap(at: frameBounds.center, for: .seconds(0.5))
            }

            await page.waitForPendingMouseEvents()
            try #require(try await waitUntil("return window.eventLog.length >= 2;"))

            try await expectTouchAndHoldInSubframe(heldFor: .seconds(0.5)) {
                "return window.eventLog;"
            }
        }
    }

    private var subframeHostMarkup: String {
        """
        <style>
        body { margin: 0; }
        iframe { display: block; border: 0; margin: 100px 0 0 100px; width: 300px; height: 200px; }
        </style>
        <iframe id="frame"></iframe>
        """
    }

    private var subframeTargetMarkup: String {
        #"<div id="target" style="height: 200px; user-select: none; -webkit-user-select: none;"></div>"#
    }

    private func expectTouchAndHoldInSubframe(heldFor holdDuration: Duration, eventLogScript: () -> String) async throws {
        let log = try await page.callJavaScript(returning: [[String: Any]].self, script: eventLogScript)
        let types = log.compactMap { $0["type"] as? String }
        #expect(types == ["pointerdown", "pointerup"])
        try #require(log.count == 2)

        let elapsed = (log[1]["timeStamp"] as? Double ?? 0) - (log[0]["timeStamp"] as? Double ?? 0)
        #expect(Duration.milliseconds(elapsed) > holdDuration / 2)

        // The touch lands at the center of the 300x200 subframe, in the subframe's own coordinates.
        for event in log {
            #expect(event["inSubframe"] as? Bool == true)
            #expect(abs((event["x"] as? Double ?? 0) - 150) <= 2)
            #expect(abs((event["y"] as? Double ?? 0) - 100) <= 2)
        }
    }

    private func waitUntil(_ script: String) async throws -> Bool {
        for _ in 0..<50 {
            if try await page.callJavaScript(returning: Bool.self, script: { script }) {
                return true
            }
            try await Task.sleep(for: .milliseconds(100))
        }
        return false
    }

    private func loadLongPressSurface(baseURL: URL? = nil) async throws {
        let html = """
            <style>
            body { margin: 0; }
            #surface { width: 400px; height: 300px; user-select: none; -webkit-user-select: none; }
            </style>
            <div id="surface"></div>
            <script>
            window.longPressState = "idle";
            window.moveCount = 0;
            window.positions = {};

            const surface = document.getElementById("surface");
            let timer = null;
            let start = null;

            surface.addEventListener("pointerdown", event => {
                window.positions.down = { x: event.clientX, y: event.clientY };
                start = window.positions.down;
                window.longPressState = "touched";
                timer = setTimeout(() => window.longPressState = "recognized", 500);
            });

            surface.addEventListener("pointermove", event => {
                window.moveCount++;
                if (!start || Math.hypot(event.clientX - start.x, event.clientY - start.y) <= 10)
                    return;
                clearTimeout(timer);
                start = null;
                if (window.longPressState !== "recognized")
                    window.longPressState = "moved";
            });

            for (const type of ["pointerup", "pointercancel"]) {
                surface.addEventListener(type, event => {
                    window.positions[type] = { x: event.clientX, y: event.clientY };
                    clearTimeout(timer);
                    start = null;
                    if (window.longPressState === "touched")
                        window.longPressState = "lifted";
                });
            }
            </script>
            """

        if let baseURL {
            try await page.load(html: html, baseURL: baseURL).wait()
        } else {
            try await page.load(html: html).wait()
        }

        try await page.callJavaScript(arguments: ["elementID": "surface", "styleValue": "none"]) {
            """
            document.getElementById(elementID).style.touchAction = styleValue;
            """
        }

        await page.waitForNextPresentationUpdate()
    }

    private func longPressState() async throws -> String {
        try await page.callJavaScript(returning: String.self) { "return window.longPressState;" }
    }

    @Test
    func touchAndHoldOnManipulationSurfaceIsRecognizedAsLongPress() async throws {
        try await loadLongPressSurface()

        let surfaceBounds = try await screenBounds(ofElementWithID: "surface")

        await recap.play { composer in
            composer.humanTap(at: surfaceBounds.center, for: .seconds(1))
        }

        await page.waitForPendingMouseEvents()
        await page.waitForNextPresentationUpdate()

        #expect(try await longPressState() == "recognized")
    }

    @Test
    func tapOnManipulationSurfaceIsNotRecognizedAsLongPress() async throws {
        try await loadLongPressSurface()

        let surfaceBounds = try await screenBounds(ofElementWithID: "surface")

        await recap.play { composer in
            composer.humanTap(at: surfaceBounds.center, for: .milliseconds(100))
        }

        await page.waitForPendingMouseEvents()
        await page.waitForNextPresentationUpdate()

        #expect(try await longPressState() == "lifted")
    }

    @Test(arguments: [(travel: CGFloat(3), reportsMovement: false), (travel: CGFloat(60), reportsMovement: true)])
    func touchMovementIsReportedOnlyPastTapAllowableMovement(travel: CGFloat, reportsMovement: Bool) async throws {
        try await loadLongPressSurface()

        let surfaceBounds = try await screenBounds(ofElementWithID: "surface")
        let start = CGPoint(x: surfaceBounds.midX - 30, y: surfaceBounds.midY)
        let end = CGPoint(x: start.x + travel, y: start.y)

        await recap.play { composer in
            composer.drag(withStart: start, end: end, duration: .seconds(0.5))
        }

        await page.waitForPendingMouseEvents()
        await page.waitForNextPresentationUpdate()

        let moveCount = try await page.callJavaScript(returning: Int.self) { "return window.moveCount;" }
        let travelled = try await page.callJavaScript(returning: Double.self) {
            "return window.positions.pointerup.x - window.positions.down.x;"
        }

        if reportsMovement {
            #expect(moveCount > 0)
            #expect(abs(travelled - travel) <= 2)
        } else {
            #expect(moveCount == 0)
            #expect(travelled == 0)
        }
    }

    @Test
    func untrackedTwoFingerDragOnManipulationSurfaceStillReportsPointerMovement() async throws {
        try await loadLongPressSurface()

        let surfaceBounds = try await screenBounds(ofElementWithID: "surface")
        let start = CGPoint(x: surfaceBounds.midX - 80, y: surfaceBounds.midY)
        let end = CGPoint(x: surfaceBounds.midX + 80, y: surfaceBounds.midY)

        await recap.play { composer in
            composer.flick(withStart: start, end: end, duration: .seconds(0.5), multiFinger: true)
        }

        await page.waitForPendingMouseEvents()
        await page.waitForNextPresentationUpdate()

        let moveCount = try await page.callJavaScript(returning: Int.self) { "return window.moveCount;" }
        #expect(moveCount > 0)
    }

    @Test
    func trackedDragOnManipulationSurfaceReportsPointerUpOnce() async throws {
        try await loadLongPressSurface()

        try await page.callJavaScript {
            """
            window.eventLog = [];
            const surface = document.getElementById("surface");
            for (const type of ["pointerdown", "pointerup", "pointercancel", "mousedown", "mouseup"])
                surface.addEventListener(type, event => window.eventLog.push(event.type));
            """
        }

        let surfaceBounds = try await screenBounds(ofElementWithID: "surface")
        let start = CGPoint(x: surfaceBounds.midX - 60, y: surfaceBounds.midY)
        let end = CGPoint(x: surfaceBounds.midX + 60, y: surfaceBounds.midY)

        await recap.play { composer in
            composer.drag(withStart: start, end: end, duration: .seconds(0.5))
        }

        await page.waitForPendingMouseEvents()
        await page.waitForNextPresentationUpdate()

        let log = try await page.callJavaScript(returning: [String].self) { "return window.eventLog;" }

        // Unless mouse tracking took the drag over, there would be no mouse up to report the pointer again.
        try #require(log.contains("mousedown"), "mouse tracking did not take over the drag: \(log)")

        #expect(log == ["pointerdown", "mousedown", "pointerup", "mouseup"])
    }

    @Test
    func trackedPointerMovesReportThemselvesAsCoalescedEvents() async throws {
        // `getCoalescedEvents()` is only exposed in a secure context, which a page loaded from a string is not by default.
        let baseURL = try #require(URL(string: "https://example.com"))
        try await loadLongPressSurface(baseURL: baseURL)
        try #require(try await page.callJavaScript(returning: Bool.self) { "return window.isSecureContext;" })

        try await page.callJavaScript {
            """
            window.coalescedEventLog = [];
            const surface = document.getElementById("surface");
            for (const type of ["pointerdown", "pointermove", "pointerup"]) {
                surface.addEventListener(type, event => {
                    const coalescedEvents = event.getCoalescedEvents();
                    const last = coalescedEvents[coalescedEvents.length - 1];
                    const matchesEvent = !!last && last.clientX === event.clientX && last.clientY === event.clientY;
                    window.coalescedEventLog.push({ type: event.type, count: coalescedEvents.length, matchesEvent });
                });
            }
            """
        }

        let surfaceBounds = try await screenBounds(ofElementWithID: "surface")
        let start = CGPoint(x: surfaceBounds.midX - 60, y: surfaceBounds.midY)
        let end = CGPoint(x: surfaceBounds.midX + 60, y: surfaceBounds.midY)

        await recap.play { composer in
            composer.drag(withStart: start, end: end, duration: .seconds(0.5))
        }

        await page.waitForPendingMouseEvents()
        await page.waitForNextPresentationUpdate()

        let log = try await page.callJavaScript(returning: [[String: Any]].self) { "return window.coalescedEventLog;" }
        let moves = log.filter { $0["type"] as? String == "pointermove" }
        try #require(!moves.isEmpty, "the drag reported no pointermove: \(log)")

        for move in moves {
            #expect((move["count"] as? Int ?? 0) >= 1, "\(move)")
            #expect(move["matchesEvent"] as? Bool == true, "\(move)")
        }

        for event in log where event["type"] as? String != "pointermove" {
            #expect(event["count"] as? Int == 0, "\(event)")
        }
    }

    @Test
    func touchAndHoldThatOpensContextMenuCancelsPointer() async throws {
        // A press that became a drag would get the drag's menu, not the long press's.
        let html = """
            <a id="link" href="https://webkit.org" style="font-size: 30px; display: block;">WebKit Link</a>
            <script>
            document.addEventListener("dragstart", event => event.preventDefault());
            window.eventLog = [];
            for (const type of ["pointerdown", "pointerup", "pointercancel"])
                document.getElementById("link").addEventListener(type, event => window.eventLog.push(`${event.type}:${event.button}`));
            </script>
            """
        try await page.load(html: html).wait()

        let linkBounds = try await screenBounds(ofElementWithID: "link")

        await withSwizzledContextMenu {
            await recap.play { composer in
                composer.drag(withStart: linkBounds.center, end: linkBounds.center, duration: .seconds(1.5), lift: false)
            }
        }

        await recap.play { composer in
            composer.liftUpAtAllActivePoints()
        }

        await page.waitForPendingMouseEvents()
        await page.waitForNextPresentationUpdate()

        let log = try await page.callJavaScript(returning: [String].self) { "return window.eventLog;" }
        #expect(log.first == "pointerdown:0")
        #expect(log.contains { $0.hasPrefix("pointercancel") })
        #expect(log.contains("pointerup:0") == false)
    }

    @Test
    func pointerStaysOverTappedElementUntilNextTapElsewhere() async throws {
        let html = """
            <style>
            body { margin: 0; }
            .box { width: 200px; height: 200px; margin: 50px; user-select: none; -webkit-user-select: none; }
            </style>
            <div id="first" class="box"></div>
            <div id="second" class="box"></div>
            <script>
            window.eventLog = [];
            for (const id of ["first", "second"]) {
                for (const type of ["pointerover", "pointerenter", "pointerdown", "pointerup", "pointerout", "pointerleave"])
                    document.getElementById(id).addEventListener(type, event => window.eventLog.push(`${event.type}:${id}`));
            }
            </script>
            """
        try await page.load(html: html).wait()
        await page.waitForNextPresentationUpdate()

        let firstBounds = try await screenBounds(ofElementWithID: "first")
        let secondBounds = try await screenBounds(ofElementWithID: "second")

        await recap.play { composer in
            composer.humanTap(at: firstBounds.center, for: .milliseconds(100))
        }

        await page.waitForPendingMouseEvents()
        await page.waitForNextPresentationUpdate()

        let firstTapLog = try await page.callJavaScript(returning: [String].self) { "return window.eventLog;" }
        #expect(firstTapLog == ["pointerover:first", "pointerenter:first", "pointerdown:first", "pointerup:first"])

        await recap.play { composer in
            composer.humanTap(at: secondBounds.center, for: .milliseconds(100))
        }

        await page.waitForPendingMouseEvents()
        await page.waitForNextPresentationUpdate()

        let log = try await page.callJavaScript(returning: [String].self) { "return window.eventLog;" }
        #expect(
            log == [
                "pointerover:first", "pointerenter:first", "pointerdown:first", "pointerup:first",
                "pointerout:first", "pointerleave:first", "pointerover:second", "pointerenter:second", "pointerdown:second",
                "pointerup:second",
            ]
        )
    }

    @Test
    func tapLeavesPopupOfHoverActivatedControlOpen() async throws {
        let html = """
            <style>
            body { margin: 0; }
            #control { display: block; width: 200px; height: 100px; margin: 100px; }
            </style>
            <button id="control">Options</button>
            <script>
            window.popupIsOpen = false;

            const control = document.getElementById("control");
            let openTimer = null;
            let closeTimer = null;

            control.addEventListener("pointerenter", () => {
                clearTimeout(closeTimer);
                openTimer = setTimeout(() => window.popupIsOpen = true, 250);
            });

            control.addEventListener("pointerleave", () => {
                clearTimeout(openTimer);
                clearTimeout(closeTimer);
                closeTimer = setTimeout(() => window.popupIsOpen = false, 150);
            });

            control.addEventListener("click", () => window.popupIsOpen = true);
            </script>
            """
        try await page.load(html: html).wait()
        await page.waitForNextPresentationUpdate()

        let controlBounds = try await screenBounds(ofElementWithID: "control")

        await recap.play { composer in
            composer.humanTap(at: controlBounds.center, for: .milliseconds(100))
        }

        await page.waitForPendingMouseEvents()
        await page.waitForNextPresentationUpdate()

        // Outlast both timers.
        try await Task.sleep(for: .milliseconds(500))

        #expect(try await page.callJavaScript(returning: Bool.self) { "return window.popupIsOpen;" })
    }

    @Test(arguments: [false, true])
    func touchHeldAcrossNavigationDoesNotAffectMouseEventsOnNextPage(cancelsPointerDown: Bool) async throws {
        let cancelPointerDownStatement = cancelsPointerDown ? "event.preventDefault();" : ""

        var server = try HTTPServer(protocol: .http) {
            Route("/") {
                """
                <body style="margin: 0">
                <div id="target" style="width: 300px; height: 200px; user-select: none; -webkit-user-select: none;"></div>
                <script>
                document.getElementById("target").addEventListener("pointerdown", event => {
                    \(cancelPointerDownStatement)
                    location.href = "/next";
                });
                </script>
                </body>
                """
            }
            Route("/next") {
                """
                <body style="margin: 0">
                <div id="target" style="width: 300px; height: 200px; user-select: none; -webkit-user-select: none;"></div>
                <script>
                window.loadTime = Date.now();
                window.eventLog = [];
                for (const type of ["pointerdown", "mousedown", "pointerup", "mouseup", "click"])
                    document.getElementById("target").addEventListener(type, event => window.eventLog.push(event.type));
                </script>
                </body>
                """
            }
        }

        try await server.run { configuration in
            try await page.load(configuration.address).wait()
            await page.waitForNextPresentationUpdate()

            let targetBounds = try await screenBounds(ofElementWithID: "target")

            await recap.play { composer in
                composer.humanTap(at: targetBounds.center, for: .seconds(1.5))
            }

            await page.waitForPendingMouseEvents()
            try #require(try await waitUntil("return location.pathname === '/next';"))
            await page.waitForNextPresentationUpdate()

            // Unless the next page was loaded well before the touch was lifted, this would not be testing anything.
            let millisecondsSinceLoad = try await page.callJavaScript(returning: Double.self) { "return Date.now() - window.loadTime;" }
            try #require(millisecondsSinceLoad > 500)

            try await page.callJavaScript { "window.eventLog = [];" }

            let targetPoint = try await windowPoint(ofElementWithID: "target")
            page.mouseMove(to: targetPoint)
            page.click(at: targetPoint)

            await page.waitForPendingMouseEvents()
            await page.waitForNextPresentationUpdate()

            let log = try await page.callJavaScript(returning: [String].self) { "return window.eventLog;" }
            #expect(log == ["pointerdown", "mousedown", "pointerup", "mouseup", "click"])
        }
    }

    private enum PointerEventFamily {
        case pointer
        case mouse
    }

    private func loadHoldCaptcha(
        requiredHoldMilliseconds: Int,
        family: PointerEventFamily,
        textIsSelectable: Bool = false,
        cancelsDownEvent: Bool = false
    ) async throws {
        let downEvent = family == .pointer ? "pointerdown" : "mousedown"
        let upEvents = family == .pointer ? ["pointerup", "pointercancel"] : ["mouseup", "mouseleave"]
        let upEventsLiteral = upEvents.map { "\"\($0)\"" }.joined(separator: ", ")

        let userSelectDeclarations = textIsSelectable ? "" : "user-select: none; -webkit-user-select: none;"
        let cancelDownEventStatement = cancelsDownEvent ? "event.preventDefault();" : ""

        let html = """
            <style>
            body { margin: 0; }
            #captcha {
                width: 300px; height: 200px; background: #ddd;
                \(userSelectDeclarations)
            }
            #filler { height: 4000px; }
            </style>
            <div id="captcha"><span id="holdText">HOLD ME</span></div>
            <div id="filler"></div>
            <script>
            window.captchaState = "idle";
            window.observedEvents = [];

            const target = document.getElementById("captcha");
            let holdTimer = null;

            target.addEventListener("\(downEvent)", event => {
                \(cancelDownEventStatement)
                window.observedEvents.push(event.type);
                window.captchaState = "holding";
                holdTimer = setTimeout(() => { window.captchaState = "verified"; }, \(requiredHoldMilliseconds));
            });

            for (const type of [\(upEventsLiteral)]) {
                target.addEventListener(type, event => {
                    window.observedEvents.push(event.type);
                    if (window.captchaState === "verified")
                        return;
                    clearTimeout(holdTimer);
                    window.captchaState = "cancelled";
                });
            }
            </script>
            """

        try await page.load(html: html).wait()
        await page.waitForNextPresentationUpdate()
    }

    private func captchaState() async throws -> String {
        try await page.callJavaScript(returning: String.self) { "return window.captchaState;" }
    }

    private func selectedText() async throws -> String {
        try await page.callJavaScript(returning: String.self) { "return window.getSelection().toString();" }
    }

    @Test
    func touchAndHoldCompletesPointerDrivenCaptcha() async throws {
        try await loadHoldCaptcha(requiredHoldMilliseconds: 400, family: .pointer)

        let captchaBounds = try await screenBounds(ofElementWithID: "captcha")

        await recap.play { composer in
            composer.humanTap(at: captchaBounds.center, for: .seconds(1))
        }

        await page.waitForPendingMouseEvents()
        await page.waitForNextPresentationUpdate()

        #expect(try await captchaState() == "verified")
    }

    @Test
    func quickTapDoesNotCompletePointerDrivenCaptcha() async throws {
        try await loadHoldCaptcha(requiredHoldMilliseconds: 400, family: .pointer)

        let captchaBounds = try await screenBounds(ofElementWithID: "captcha")

        await recap.play { composer in
            composer.humanTap(at: captchaBounds.center, for: .milliseconds(50))
        }

        await page.waitForPendingMouseEvents()
        await page.waitForNextPresentationUpdate()

        #expect(try await captchaState() == "cancelled")
    }

    @Test
    func dragThatScrollsCancelsPointerDrivenCaptcha() async throws {
        try await loadHoldCaptcha(requiredHoldMilliseconds: 5000, family: .pointer)

        let captchaBounds = try await screenBounds(ofElementWithID: "captcha")

        // The touch travels up the screen, which scrolls the page down.
        let scrollEnd = CGPoint(x: captchaBounds.center.x, y: captchaBounds.center.y - 200)

        await recap.play { composer in
            composer.drag(withStart: captchaBounds.center, end: scrollEnd, duration: .seconds(0.5))
        }

        await page.waitForPendingMouseEvents()
        await page.waitForNextPresentationUpdate()

        let observed = try await page.callJavaScript(returning: [String].self) {
            "return window.observedEvents;"
        }

        #expect(observed == ["pointerdown", "pointercancel"])
        #expect(try await captchaState() == "cancelled")
    }

    @Test
    func cancelingPointerDownKeepsTheHoldOnSelectableText() async throws {
        try await loadHoldCaptcha(
            requiredHoldMilliseconds: 400,
            family: .pointer,
            textIsSelectable: true,
            cancelsDownEvent: true
        )

        let textBounds = try await screenBounds(ofElementWithID: "holdText")

        await recap.play { composer in
            composer.humanTap(at: textBounds.center, for: .seconds(1))
        }

        await page.waitForPendingMouseEvents()
        await page.waitForNextPresentationUpdate()

        #expect(try await captchaState() == "verified")
        #expect(try await selectedText() == "")
    }

    @Test
    func touchAndHoldOnSelectableTextWithoutCancelingSelectsAWord() async throws {
        try await loadHoldCaptcha(
            requiredHoldMilliseconds: 400,
            family: .pointer,
            textIsSelectable: true,
            cancelsDownEvent: false
        )

        let textBounds = try await screenBounds(ofElementWithID: "holdText")

        await recap.play { composer in
            composer.humanTap(at: textBounds.center, for: .seconds(1))
        }

        await page.waitForPendingMouseEvents()
        await page.waitForNextPresentationUpdate()

        #expect(try await selectedText() != "")
    }

    @Test(arguments: [true, false])
    func updatingTextRangeSelectionByUserInteractionUpdatesEditorState(contentEditable: Bool) async throws {
        try await loadHTML(contentEditable: contentEditable)

        let toBounds = try await screenBoundsOfText("to")
        let crazyBounds = try await screenBoundsOfText("crazy")

        let editorStateSnapshots = page.editorStateSnapshots()

        await recap.play { composer in
            composer.humanTap(at: toBounds.center, for: .seconds(0.1))

            composer.advanceTime(0.1)

            composer.drag(withStart: toBounds.center, end: crazyBounds.center, duration: 1)

            composer.advanceTime(0.1)

            composer.liftUpAtAllActivePoints()
        }

        let firstRangeEditorState = try await #require(
            editorStateSnapshots.first { @Sendable state in
                state.selectionType == .range
            }
        )

        #expect(firstRangeEditorState.postLayoutData != nil)
    }

    @Test
    func tapAndDragTextSelectionReleasesTheMouseButton() async throws {
        try await loadHTML()

        try await page.callJavaScript {
            """
            window.mouseButtonEvents = [];
            for (const type of ["mousedown", "mouseup"])
                document.addEventListener(type, event => window.mouseButtonEvents.push(type), true);
            """
        }

        let toBounds = try await screenBoundsOfText("to")
        let crazyBounds = try await screenBoundsOfText("crazy")

        await recap.play { composer in
            composer.humanTap(at: toBounds.center, for: .seconds(0.1))
            composer.advanceTime(0.1)
            composer.drag(withStart: toBounds.center, end: crazyBounds.center, duration: .seconds(1))
            composer.advanceTime(0.5)
        }

        await page.waitForPendingMouseEvents()
        await page.waitForNextPresentationUpdate()

        let events = try await page.callJavaScript(returning: [String].self) { "return window.mouseButtonEvents;" }

        #expect(try await selectedText() == "to the crazy")
        #expect(events.filter { $0 == "mousedown" }.count == events.filter { $0 == "mouseup" }.count, "\(events)")
        #expect(events.last == "mouseup", "\(events)")

        try await page.callJavaScript { "window.mouseButtonEvents = [];" }

        let onesBounds = try await screenBoundsOfText("ones")

        await recap.play { composer in
            composer.humanTap(at: onesBounds.center, for: .seconds(0.1))
            composer.advanceTime(0.5)
        }

        await page.waitForPendingMouseEvents()
        await page.waitForNextPresentationUpdate()

        let eventsForNextTap = try await page.callJavaScript(returning: [String].self) { "return window.mouseButtonEvents;" }
        #expect(eventsForNextTap == ["mousedown", "mouseup"])
    }

    @Test(
        arguments: [true, false]
    )
    func draggingSelectionToWindowEdgeAutoscrolls(dragPastEdge: Bool) async throws {
        try await loadScrollableText()
        await page.waitForNextPresentationUpdate()

        let startViewportCoordinates = try await page.callJavaScript(JavaScriptMessages.BoundingClientRect(elementID: "line97"))
        let startBounds = screenBounds(ofRectInViewportCoordinates: startViewportCoordinates)

        let initialScrollPosition = try await page.callJavaScript(JavaScriptMessages.ScrollPosition())
        #expect(CGPoint(initialScrollPosition) == .zero)

        // Arbitrarily chosen to be close to the edge of the window.
        let dragEndYInWindow: CGFloat = dragPastEdge ? -20 : 20
        let dragEnd = screenBounds(ofPointInWindowCoordinates: CGPoint(x: window.frame.width / 2, y: dragEndYInWindow))

        await recap.play { composer in
            // Touch and hold to begin a range selection, then lift, touch the same spot again, and drag to the bottom
            // edge and hold.
            composer.humanTap(at: startBounds.center, for: .seconds(0.5))
            composer.advanceTime(0.1)
            composer.drag(withStart: startBounds.center, end: dragEnd, duration: .seconds(1), lift: false)

            // Hold at the edge so the autoscroll timer fires repeatedly.
            // The longer the duration the further down the scroll goes.
            composer.advanceTime(0.5)
            composer.liftUpAtAllActivePoints()
        }

        await page.waitForNextPresentationUpdate()

        let finalScrollPosition = try await page.callJavaScript(JavaScriptMessages.ScrollPosition())
        #expect(finalScrollPosition.x == 0)
        #expect(finalScrollPosition.y > 0)

        let expectedEndPosition: JavaScriptSelection.Position = dragPastEdge ? .init(in: "line90", at: 18) : .init(in: "line91", at: 2)

        let selection = try await page.callJavaScript(JavaScriptMessages.GetSelection())
        #expect(selection == .range(base: .init(in: "line97", at: 14), extent: expectedEndPosition))
    }

    @Test
    func holdingSelectionDragNearEdgeKeepsScrolling() async throws {
        try await loadScrollableText()
        await page.waitForNextPresentationUpdate()

        let startBounds = try await screenBounds(ofElementWithID: "line97")

        // Record (timestamp, scrollY) on every scroll event so we can observe that scrolling continues
        // throughout the hold, rather than scrolling in one burst and stopping early (the pre-fix bug).
        try await page.callJavaScript {
            """
            window.__wkScrollLog = [];
            window.addEventListener("scroll", () => window.__wkScrollLog.push(performance.now(), window.scrollY));
            """
        }

        // Just inside the bottom edge of the window (window coordinates have a bottom-left origin).
        let dragEnd = screenBounds(ofPointInWindowCoordinates: CGPoint(x: window.frame.width / 2, y: 20))

        await recap.play { composer in
            composer.humanTap(at: startBounds.center, for: .seconds(0.5))
            composer.advanceTime(0.1)
            composer.drag(withStart: startBounds.center, end: dragEnd, duration: .seconds(1), lift: false)

            // Hold near the edge for a couple of seconds so the autoscroll timer fires many times.
            composer.advanceTime(2.0)
            composer.liftUpAtAllActivePoints()
        }

        await page.waitForNextPresentationUpdate()

        let log = try await page.callJavaScript(returning: [Double].self) { "return window.__wkScrollLog;" }
        let timestamps = stride(from: 0, to: log.count, by: 2).map { log[$0] }
        let offsets = stride(from: 1, to: log.count, by: 2).map { log[$0] }

        let firstTimestamp = try #require(timestamps.first)
        let lastTimestamp = try #require(timestamps.last)
        let lastOffset = try #require(offsets.last)

        // The page actually scrolled...
        #expect(lastOffset > 0)
        // ...and kept scrolling across most of the ~2s hold instead of bursting then stopping early.
        // `performance.now()` is in milliseconds.
        #expect(lastTimestamp - firstTimestamp > 1000)
    }

    @Test
    func holdingSelectionDragMidContentDoesNotAutoscroll() async throws {
        try await loadScrollableText()
        await page.waitForNextPresentationUpdate()

        let startBounds = try await screenBounds(ofElementWithID: "line97")

        let initialScrollPosition = try await page.callJavaScript(JavaScriptMessages.ScrollPosition())
        #expect(CGPoint(initialScrollPosition) == .zero)

        let contentHeight = try #require(window.contentViewController?.view.frame.height)
        let midContent = screenBounds(ofPointInWindowCoordinates: NSPoint(x: window.frame.width / 2, y: contentHeight / 2))

        await recap.play { composer in
            composer.humanTap(at: startBounds.center, for: .seconds(0.5))
            composer.advanceTime(0.1)
            composer.drag(withStart: startBounds.center, end: midContent, duration: .seconds(1), lift: false)
            composer.advanceTime(1.0)
            composer.liftUpAtAllActivePoints()
        }

        await page.waitForNextPresentationUpdate()

        let finalScrollPosition = try await page.callJavaScript(JavaScriptMessages.ScrollPosition())
        #expect(CGPoint(finalScrollPosition) == .zero)
    }

    @Test
    func selectionAutoscrollStopsAfterGestureEnds() async throws {
        try await loadScrollableText()
        await page.waitForNextPresentationUpdate()

        let startBounds = try await screenBounds(ofElementWithID: "line97")

        let dragEnd = screenBounds(ofPointInWindowCoordinates: NSPoint(x: window.frame.width / 2, y: 20))

        await recap.play { composer in
            composer.humanTap(at: startBounds.center, for: .seconds(0.5))
            composer.advanceTime(0.1)
            composer.drag(withStart: startBounds.center, end: dragEnd, duration: .seconds(1), lift: false)
            composer.advanceTime(0.5)
            composer.liftUpAtAllActivePoints()
        }

        await page.waitForNextPresentationUpdate()

        let scrollAfterLift = try await page.callJavaScript(JavaScriptMessages.ScrollPosition())
        #expect(scrollAfterLift.y > 0)

        // Ending the gesture cancels autoscroll, so the page must not keep scrolling afterwards.
        try await Task.sleep(for: .seconds(0.5))

        let scrollLater = try await page.callJavaScript(JavaScriptMessages.ScrollPosition())
        #expect(scrollLater.y == scrollAfterLift.y)
    }

    @Test
    func draggingSelectionToTopEdgeScrollsUp() async throws {
        try await loadScrollableText()
        await page.waitForNextPresentationUpdate()

        // Start partway down the page so there is room to scroll back up.
        try await page.callJavaScript { "window.scrollTo(0, 3000);" }
        await page.waitForNextPresentationUpdate()

        let initialScrollPosition = try await page.callJavaScript(JavaScriptMessages.ScrollPosition())
        #expect(initialScrollPosition.y > 0)

        // Begin a selection on the visible text at the window's center, then drag up to the top edge.
        let contentHeight = try #require(window.contentViewController?.view.frame.height)
        let start = screenBounds(ofPointInWindowCoordinates: NSPoint(x: window.frame.width / 2, y: contentHeight / 2))
        let dragEnd = screenBounds(ofPointInWindowCoordinates: NSPoint(x: window.frame.width / 2, y: contentHeight - 20))

        await recap.play { composer in
            composer.humanTap(at: start, for: .seconds(0.5))
            composer.advanceTime(0.1)
            composer.drag(withStart: start, end: dragEnd, duration: .seconds(1), lift: false)
            composer.advanceTime(0.5)
            composer.liftUpAtAllActivePoints()
        }

        await page.waitForNextPresentationUpdate()

        let finalScrollPosition = try await page.callJavaScript(JavaScriptMessages.ScrollPosition())
        #expect(finalScrollPosition.y < initialScrollPosition.y)
    }

    @Test
    func selectionOriginatingNearEdgeWithShortDragDoesNotAutoscroll() async throws {
        try await loadScrollableText()
        await page.waitForNextPresentationUpdate()

        // Begin the selection inside the bottom edge band (~70pt from the bottom; the band is 100pt) and
        // drag only a short distance toward the edge - less than the ~50pt threshold. The selection
        // originates near the edge but the drag is too small to be a deliberate "scroll past the edge"
        // gesture, so the page must not autoscroll. (Pre-fix, being in the band alone started autoscroll.)
        let start = screenBounds(ofPointInWindowCoordinates: NSPoint(x: window.frame.width / 2, y: 70))
        let dragEnd = screenBounds(ofPointInWindowCoordinates: NSPoint(x: window.frame.width / 2, y: 45))

        await recap.play { composer in
            composer.humanTap(at: start, for: .seconds(0.5))
            composer.advanceTime(0.1)
            composer.drag(withStart: start, end: dragEnd, duration: .seconds(1), lift: false)

            // Hold so the autoscroll timer would fire repeatedly if it were going to.
            composer.advanceTime(1.0)
            composer.liftUpAtAllActivePoints()
        }

        await page.waitForNextPresentationUpdate()

        let finalScrollPosition = try await page.callJavaScript(JavaScriptMessages.ScrollPosition())
        #expect(CGPoint(finalScrollPosition) == .zero)
    }

    @Test
    func selectionOriginatingNearEdgeAutoscrollsAfterDraggingPastThreshold() async throws {
        try await loadScrollableText()
        await page.waitForNextPresentationUpdate()

        // Same near-edge origin as the short-drag test, but now drag well past the threshold (and past the
        // window edge) and hold, so the deliberate gesture engages autoscroll.
        let start = screenBounds(ofPointInWindowCoordinates: NSPoint(x: window.frame.width / 2, y: 70))
        let dragEnd = screenBounds(ofPointInWindowCoordinates: NSPoint(x: window.frame.width / 2, y: -40))

        await recap.play { composer in
            composer.humanTap(at: start, for: .seconds(0.5))
            composer.advanceTime(0.1)
            composer.drag(withStart: start, end: dragEnd, duration: .seconds(1), lift: false)
            composer.advanceTime(0.5)
            composer.liftUpAtAllActivePoints()
        }

        await page.waitForNextPresentationUpdate()

        let finalScrollPosition = try await page.callJavaScript(JavaScriptMessages.ScrollPosition())
        #expect(finalScrollPosition.y > 0)
    }

    @Test(
        .bug("rdar://176117750"),
        arguments: [true, false]
    )
    func tappingSelectedWordKeepsTextSelected(contentEditable: Bool) async throws {
        try await loadHTML(contentEditable: contentEditable)

        let crazyRange = try #require(Self.text.utf16Range(of: "crazy"))
        let crazySelection = JavaScriptSelection.range(
            base: .init(in: "div", at: crazyRange.lowerBound),
            extent: .init(in: "div", at: crazyRange.upperBound)
        )
        try await page.callJavaScript(JavaScriptMessages.SetSelection(crazySelection))

        let crazyBoundsInScreenCoordinates = try await screenBoundsOfText("crazy")

        await page.waitForNextPresentationUpdate()

        await recap.play { composer in
            composer.humanTap(at: crazyBoundsInScreenCoordinates.center, for: .seconds(0.1))
        }

        await page.waitForNextPresentationUpdate()

        let newSelection = try await page.callJavaScript(JavaScriptMessages.GetSelection())

        #expect(newSelection == crazySelection)
    }

    // MARK: - Shift-Tap Selection Extension

    @Test(arguments: [true, false])
    func shiftTapAfterSelectionExtendsSelectionForward(contentEditable: Bool) async throws {
        try await loadHTML(contentEditable: contentEditable)

        let heresRange = try #require(Self.text.utf16Range(of: "Here's"))
        let onesRange = try #require(Self.text.utf16Range(of: "ones"))

        try await page.callJavaScript(JavaScriptMessages.SetSelection(in: "div", range: heresRange))
        await page.waitForNextPresentationUpdate()

        let onesBounds = try await screenBoundsOfText("ones")

        // Tapping just inside the right edge of the word resolves to the boundary at its end.
        await recap.play { composer in
            composer.holdingModifiers(.shift) {
                composer.humanTap(at: CGPoint(x: onesBounds.maxX - 1, y: onesBounds.midY), for: .seconds(0.1))
            }
        }

        await page.waitForPendingMouseEvents()
        await page.waitForNextPresentationUpdate()

        let newSelection = try await page.callJavaScript(JavaScriptMessages.GetSelection())
        let expected = JavaScriptSelection.range(
            base: .init(in: "div", at: heresRange.lowerBound),
            extent: .init(in: "div", at: onesRange.upperBound)
        )

        #expect(newSelection == expected)
    }

    @Test(arguments: [true, false])
    func shiftTapBeforeSelectionExtendsSelectionBackward(contentEditable: Bool) async throws {
        try await loadHTML(contentEditable: contentEditable)

        let heresRange = try #require(Self.text.utf16Range(of: "Here's"))
        let crazyRange = try #require(Self.text.utf16Range(of: "crazy"))

        try await page.callJavaScript(JavaScriptMessages.SetSelection(in: "div", range: crazyRange))
        await page.waitForNextPresentationUpdate()

        let heresBounds = try await screenBoundsOfText("Here's")

        // Tapping just inside the left edge of the word resolves to the boundary at its start.
        await recap.play { composer in
            composer.holdingModifiers(.shift) {
                composer.humanTap(at: CGPoint(x: heresBounds.minX + 1, y: heresBounds.midY), for: .seconds(0.1))
            }
        }

        await page.waitForPendingMouseEvents()
        await page.waitForNextPresentationUpdate()

        let newSelection = try await page.callJavaScript(JavaScriptMessages.GetSelection())

        let expected = JavaScriptSelection.range(
            base: .init(in: "div", at: crazyRange.upperBound),
            extent: .init(in: "div", at: heresRange.lowerBound)
        )

        #expect(newSelection == expected)
    }

    @Test(arguments: [true, false])
    func shiftTapInsideSelectionShrinksSelection(contentEditable: Bool) async throws {
        try await loadHTML(contentEditable: contentEditable)

        let heresRange = try #require(Self.text.utf16Range(of: "Here's"))
        let theRange = try #require(Self.text.utf16Range(of: "the"))
        let crazyRange = try #require(Self.text.utf16Range(of: "crazy"))

        try await page.callJavaScript(
            JavaScriptMessages.SetSelection(in: "div", range: heresRange.lowerBound..<crazyRange.upperBound)
        )
        await page.waitForNextPresentationUpdate()

        let theBounds = try await screenBoundsOfText("the")

        await recap.play { composer in
            composer.holdingModifiers(.shift) {
                composer.humanTap(at: CGPoint(x: theBounds.maxX - 1, y: theBounds.midY), for: .seconds(0.1))
            }
        }

        await page.waitForPendingMouseEvents()
        await page.waitForNextPresentationUpdate()

        let newSelection = try await page.callJavaScript(JavaScriptMessages.GetSelection())
        let expected = JavaScriptSelection.range(
            base: .init(in: "div", at: heresRange.lowerBound),
            extent: .init(in: "div", at: theRange.upperBound)
        )

        #expect(newSelection == expected)
    }

    @Test
    func shiftTapAfterCaretCreatesSelectionFromCaret() async throws {
        try await loadHTML(contentEditable: true)

        let theRange = try #require(Self.text.utf16Range(of: "the"))

        try await page.callJavaScript(JavaScriptMessages.SetSelection(in: "div", offset: 0))
        await page.waitForNextPresentationUpdate()

        let theBounds = try await screenBoundsOfText("the")

        await recap.play { composer in
            composer.holdingModifiers(.shift) {
                composer.humanTap(at: CGPoint(x: theBounds.maxX - 1, y: theBounds.midY), for: .seconds(0.1))
            }
        }

        await page.waitForPendingMouseEvents()
        await page.waitForNextPresentationUpdate()

        let newSelection = try await page.callJavaScript(JavaScriptMessages.GetSelection())
        let expected = JavaScriptSelection.range(
            base: .init(in: "div", at: 0),
            extent: .init(in: "div", at: theRange.upperBound)
        )

        #expect(newSelection == expected)
    }

    @Test
    func tapWithoutShiftAfterSelectionReplacesSelection() async throws {
        try await loadHTML(contentEditable: true)

        let heresRange = try #require(Self.text.utf16Range(of: "Here's"))
        let onesRange = try #require(Self.text.utf16Range(of: "ones"))

        try await page.callJavaScript(JavaScriptMessages.SetSelection(in: "div", range: heresRange))
        await page.waitForNextPresentationUpdate()

        let onesBounds = try await screenBoundsOfText("ones")

        await recap.play { composer in
            composer.humanTap(at: CGPoint(x: onesBounds.maxX - 1, y: onesBounds.midY), for: .seconds(0.1))
        }

        await page.waitForPendingMouseEvents()
        await page.waitForNextPresentationUpdate()

        let newSelection = try await page.callJavaScript(JavaScriptMessages.GetSelection())

        #expect(newSelection == .collapsed(.init(in: "div", at: onesRange.upperBound)))
    }

    @Test
    func shiftTapOnLinkDoesNotExtendSelection() async throws {
        let html = """
            <div id="div" style="font-size: 30px;">\(Self.text)</div>
            <a id="link" href="#" style="font-size: 30px; display: block;">WebKit Link</a>
            """
        try await page.load(html: html).wait()

        let heresRange = try #require(Self.text.utf16Range(of: "Here's"))

        try await page.callJavaScript(JavaScriptMessages.SetSelection(in: "div", range: heresRange))
        await page.waitForNextPresentationUpdate()

        let linkBounds = try await screenBounds(ofElementWithID: "link")

        await recap.play { composer in
            composer.holdingModifiers(.shift) {
                composer.humanTap(at: linkBounds.center, for: .seconds(0.1))
            }
        }

        await page.waitForPendingMouseEvents()
        await page.waitForNextPresentationUpdate()

        let newSelection = try await page.callJavaScript(JavaScriptMessages.GetSelection())

        let unchanged = JavaScriptSelection.range(
            base: .init(in: "div", at: heresRange.lowerBound),
            extent: .init(in: "div", at: heresRange.upperBound)
        )

        #expect(newSelection == unchanged)
    }

    private static let middleOfTHREEInPDF = NSPoint(x: 176, y: 444)
    private static let middleOfOneInPDF = NSPoint(x: 124, y: 481)

    private static let pdfDocumentText = "one\nTwo tWo\ntHree THREE threE"

    private func loadPDFAndSelectAll() async throws {
        let pdfURL = try #require(Bundle.testResources.url(forResource: "find", withExtension: "pdf"))
        try await page.load(pdfURL).wait()
        await page.waitForNextPresentationUpdate()

        let focusPoint = screenBounds(ofPointInWindowCoordinates: Self.middleOfTHREEInPDF)

        await recap.play { composer in
            composer.humanTap(at: focusPoint, for: .seconds(0.1))
        }

        await page.waitForPendingMouseEvents()
        await page.waitForNextPresentationUpdate()

        await page.selectAll()

        #expect(try #require(await page.copySelection()) == Self.pdfDocumentText)
    }

    @Test
    func shiftTapAfterMidpointOfPDFSelectionAnchorsOnItsStart() async throws {
        try await loadPDFAndSelectAll()

        let tapPoint = screenBounds(ofPointInWindowCoordinates: Self.middleOfTHREEInPDF)

        await recap.play { composer in
            composer.holdingModifiers(.shift) {
                composer.humanTap(at: tapPoint, for: .seconds(0.1))
            }
        }

        await page.waitForPendingMouseEvents()
        await page.waitForNextPresentationUpdate()

        let extended = try #require(await page.copySelection())

        #expect(Self.pdfDocumentText.hasPrefix(extended))
        #expect(extended.hasPrefix("one\nTwo tWo\ntHree "))
        #expect(extended.contains("threE") == false)
    }

    @Test
    func shiftTapBeforeMidpointOfPDFSelectionAnchorsOnItsEnd() async throws {
        try await loadPDFAndSelectAll()

        let tapPoint = screenBounds(ofPointInWindowCoordinates: Self.middleOfOneInPDF)

        await recap.play { composer in
            composer.holdingModifiers(.shift) {
                composer.humanTap(at: tapPoint, for: .seconds(0.1))
            }
        }

        await page.waitForPendingMouseEvents()
        await page.waitForNextPresentationUpdate()

        let extended = try #require(await page.copySelection())

        #expect(Self.pdfDocumentText.hasSuffix(extended))
        #expect(extended.hasSuffix("tHree THREE threE"))
        #expect(extended.hasPrefix("one") == false)
    }

    @Test
    func shiftDragInPDFShrinksSelectionBackTowardAnchor() async throws {
        try await loadPDFAndSelectAll()

        let dragStart = screenBounds(ofPointInWindowCoordinates: Self.middleOfTHREEInPDF)
        let dragEnd = screenBounds(ofPointInWindowCoordinates: Self.middleOfOneInPDF)

        await recap.play { composer in
            composer.holdingModifiers(.shift) {
                composer.drag(withStart: dragStart, end: dragEnd, duration: .seconds(0.5))
            }
        }

        await page.waitForPendingMouseEvents()
        await page.waitForNextPresentationUpdate()

        let extended = try #require(await page.copySelection())

        #expect(Self.pdfDocumentText.hasPrefix(extended))
        #expect(extended.hasPrefix("one"))
        #expect(extended.contains("Two") == false)
    }

    @Test(arguments: [true, false])
    func touchAndHoldOnEmptyContentOpensContextMenu(contentEditable: Bool) async throws {
        try await loadHTML(contentEditable: contentEditable)

        let middleOfWindow = screenBounds(ofPointInWindowCoordinates: window.frame.center)

        await withSwizzledContextMenu {
            await recap.play { composer in
                composer.humanTap(at: middleOfWindow, for: .seconds(1))
            }
        }

        await page.waitForNextPresentationUpdate()

        let newSelection = try await page.callJavaScript(JavaScriptMessages.GetSelection())

        if contentEditable {
            #expect(newSelection == .none)
        } else {
            #expect(newSelection == .collapsed(.init(in: "div", at: Self.text.count)))
        }
    }

    @Test
    func touchAndHoldOnLinkOpensContextMenuBeforeLifting() async throws {
        // A press that became a drag would get the drag's menu, not the long press's.
        let html = """
            <a id="link" href="https://webkit.org" style="font-size: 30px; display: block;">WebKit Link</a>
            <script>
            document.addEventListener("dragstart", event => event.preventDefault());
            </script>
            """
        try await page.load(html: html).wait()

        let linkViewportBounds = try await page.callJavaScript(JavaScriptMessages.BoundingClientRect(elementID: "link"))
        let linkBounds = screenBounds(ofRectInViewportCoordinates: linkViewportBounds)

        await withSwizzledContextMenu {
            await recap.play { composer in
                composer.drag(
                    withStart: linkBounds.center,
                    end: linkBounds.center,
                    duration: .seconds(1.5),
                    lift: false
                )
            }
        }

        await recap.play { composer in
            composer.liftUpAtAllActivePoints()
        }
    }

    @Test(
        .bug(
            "rdar://179184036",
            "REGRESSION(313984@main): Long-press over non-editable text shows a context menu instead of selecting a word"
        )
    )
    func touchAndHoldOverTextSelectsWordAndDoesNotOpenContextMenu() async throws {
        try await loadHTML(contentEditable: false)

        let crazyRange = try #require(Self.text.utf16Range(of: "crazy"))
        let crazySelection = JavaScriptSelection.range(
            base: .init(in: "div", at: crazyRange.lowerBound),
            extent: .init(in: "div", at: crazyRange.upperBound)
        )

        let crazyBoundsInScreenCoordinates = try await screenBoundsOfText("crazy")
        await page.waitForNextPresentationUpdate()

        await recap.play { composer in
            composer.humanTap(at: crazyBoundsInScreenCoordinates.center, for: .seconds(1))
        }

        await page.waitForNextPresentationUpdate()

        let newSelection = try await page.callJavaScript(JavaScriptMessages.GetSelection())

        #expect(newSelection == crazySelection)
    }

    @Test(
        .bug("https://webkit.org/b/330303", "Long press on PDF document does not produce word selection"),
        arguments: PDFPresentation.allCases
    )
    func touchAndHoldOverPDFTextSelectsWordAndDoesNotOpenContextMenu(presentation: PDFPresentation) async throws {
        try await loadFindPDF(presentation)

        let touchPoint = screenBounds(ofPointInWindowCoordinates: Self.middleOfOneInPDF)

        let presentedMenuItems = await withSwizzledContextMenu(waitingForMenu: false) {
            await recap.play { composer in
                composer.humanTap(at: touchPoint, for: .seconds(1))
            }

            await page.waitForPendingMouseEvents()
            await page.waitForNextPresentationUpdate()
        }

        #expect(presentedMenuItems.isEmpty)

        let selectedText = await page.copySelection()
        #expect(selectedText == "one")
    }

    private func loadFindPDF(_ presentation: PDFPresentation) async throws {
        let pdfURL = try #require(Bundle.testResources.url(forResource: "find", withExtension: "pdf"))

        guard presentation != .document else {
            try await page.load(pdfURL).wait()
            await page.waitForNextPresentationUpdate()
            return
        }

        let spacer = presentation == .embedInScrolledPage ? #"<div style="height: 100vh"></div>"# : ""
        let html = """
            <style>
            html { overflow: hidden; }
            body { margin: 0; }
            embed { display: block; width: 100vw; height: 100vh; }
            </style>
            \(spacer)
            <embed src="find.pdf">
            """
        try await page.load(html: html, baseURL: try #require(Bundle.testResources.resourceURL)).wait()

        try await page.callJavaScript {
            #"window.scrollTo(0, document.querySelector("embed").offsetTop);"#
        }

        // An embedded PDF loads after its document does, and shows its HUD once it has laid out.
        try #require(await waitForPDFHUD())
        await page.waitForNextPresentationUpdate()
    }

    private func waitForPDFHUD() async throws -> Bool {
        for _ in 0..<50 {
            if !page.pdfHUDs.isEmpty {
                return true
            }
            try await Task.sleep(for: .milliseconds(100))
        }
        return false
    }

    @Test(arguments: [false, true])
    func controlTapOnWordSelectsWordAndOpensContextMenu(contentEditable: Bool) async throws {
        try await loadHTML(contentEditable: contentEditable)

        let crazyRange = try #require(Self.text.utf16Range(of: "crazy"))
        let crazySelection = JavaScriptSelection.range(
            base: .init(in: "div", at: crazyRange.lowerBound),
            extent: .init(in: "div", at: crazyRange.upperBound)
        )

        let crazyBounds = try await screenBoundsOfText("crazy")

        await withSwizzledContextMenu {
            await recap.play { composer in
                composer.holdingModifiers(.control) {
                    composer.humanTap(at: crazyBounds.center, for: .seconds(0.05))
                }
            }
        }

        await page.waitForPendingMouseEvents()
        await page.waitForNextPresentationUpdate()

        let newSelection = try await page.callJavaScript(JavaScriptMessages.GetSelection())

        #expect(newSelection == crazySelection)
    }

    @Test(arguments: [true, false])
    func touchAndHoldOnVideoOpensContextMenu(controls: Bool) async throws {
        let baseURL = try #require(Bundle.testResources.resourceURL)
        let controlsMarkup = controls ? "controls" : ""

        let html = """
            <video id="video" \(controlsMarkup) src="video-with-audio.mp4" style="display: block; width: 100vw; height: 100vh; margin: 0"></video>
            """
        try await page.load(html: html, baseURL: baseURL).wait()

        try await waitForVideoToLoadData(elementID: "video")

        await page.waitForNextPresentationUpdate()

        let videoBounds = try await screenBounds(ofElementWithID: "video")

        await withSwizzledContextMenu {
            await recap.play { composer in
                composer.humanTap(at: videoBounds.center, for: .seconds(2))
            }
        }
    }

    @Test(arguments: [true, false])
    func touchAndHoldOnUnselectableVideoPlayerOpensContextMenu(overlay: Bool) async throws {
        let baseURL = try #require(Bundle.testResources.resourceURL)
        let overlayMarkup = overlay ? "<div style='position: absolute; inset: 0'></div>" : ""

        let html = """
            <div id="player" style="position: relative; width: 100vw; height: 100vh; -webkit-user-select: none; user-select: none">
                <video id="video" src="video-with-audio.mp4" style="display: block; width: 100%; height: 100%"></video>
                \(overlayMarkup)
            </div>
            """
        try await page.load(html: html, baseURL: baseURL).wait()

        try await waitForVideoToLoadData(elementID: "video")

        await page.waitForNextPresentationUpdate()

        let playerBounds = try await screenBounds(ofElementWithID: "player")

        await withSwizzledContextMenu {
            await recap.play { composer in
                composer.humanTap(at: playerBounds.center, for: .seconds(2))
            }
        }
    }

    @Test
    func touchAndHoldOnStandaloneImageOpensContextMenu() async throws {
        let imageURL = try #require(Bundle.testResources.url(forResource: "400x400-green", withExtension: "png"))
        try await page.load(imageURL).wait()

        // A press that became a drag would get the drag's menu, not the long press's.
        try await page.callJavaScript {
            """
            document.images[0].id = "image";
            document.addEventListener("dragstart", event => event.preventDefault());
            """
        }

        await page.waitForNextPresentationUpdate()

        let imageBounds = try await screenBounds(ofElementWithID: "image")

        await withMockedImageAnalyzer(response: .success(.init(lines: [])), after: .zero) {
            await withSwizzledContextMenu {
                await recap.play { composer in
                    composer.humanTap(at: imageBounds.center, for: .seconds(2))
                }
            }
        }
    }

    @Test(arguments: [true, false])
    func touchAndHoldOnUnselectableImageOpensContextMenu(insideLink: Bool) async throws {
        let baseURL = try #require(Bundle.testResources.resourceURL)
        let image = #"<img id="image" src="400x400-green.png" style="display: block">"#
        let content = insideLink ? #"<a href="https://webkit.org">\#(image)</a>"# : image

        // A press that became a drag would get the drag's menu, not the long press's.
        let html = """
            <div style="-webkit-user-select: none; user-select: none">\(content)</div>
            <script>
            document.addEventListener("dragstart", event => event.preventDefault());
            </script>
            """
        try await page.load(html: html, baseURL: baseURL).wait()

        await page.waitForNextPresentationUpdate()

        let imageBounds = try await screenBounds(ofElementWithID: "image")

        await withMockedImageAnalyzer(response: .success(.init(lines: [])), after: .zero) {
            await withSwizzledContextMenu {
                await recap.play { composer in
                    composer.humanTap(at: imageBounds.center, for: .seconds(2))
                }
            }
        }
    }

    @Test(arguments: [false, true])
    func touchAndHoldOnUnselectableContentDoesNotOpenContextMenu(insideLink: Bool) async throws {
        let target =
            #"<div id="target" style="width: 100vw; height: 100vh; font-size: 30px; -webkit-user-select: none; user-select: none">Hello world</div>"#
        let content = insideLink ? #"<a href="https://webkit.org">\#(target)</a>"# : target

        let html = """
            \(content)
            <script>
                window.contextMenuEventCount = 0;
                document.addEventListener("contextmenu", event => {
                    window.contextMenuEventCount++;
                    event.preventDefault();
                });
                document.addEventListener("click", event => event.preventDefault());
            </script>
            """
        try await page.load(html: html).wait()
        await page.waitForNextPresentationUpdate()

        let targetBounds = try await screenBounds(ofElementWithID: "target")

        await recap.play { composer in
            composer.humanTap(at: targetBounds.center, for: .seconds(2))
        }

        await page.waitForNextPresentationUpdate()

        let contextMenuEventCount = try await page.callJavaScript(returning: Int.self) {
            "return window.contextMenuEventCount;"
        }
        #expect(contextMenuEventCount == 0)
    }

    @Test
    func tappingTwiceAtCaretInEditableContentOpensContextMenu() async throws {
        try await loadHTML(contentEditable: true)

        let textBounds = try await screenBoundsOfText(Self.text)
        let pastEndOfText = CGPoint(x: textBounds.maxX + 10, y: textBounds.midY)

        let contextMenuEventCount = try await contextMenuEventCountAfterTappingTwice(at: pastEndOfText)
        #expect(contextMenuEventCount == 1)
    }

    @Test(arguments: [true, false])
    func tappingTwiceAtCaretInNonEditableContentDoesNotOpenContextMenu(onButton: Bool) async throws {
        let html = """
            <div id="div" style="font-size: 30px;">\(Self.text)</div>
            <button id="button" style="font-size: 30px;">Reset</button>
            """
        try await page.load(html: html).wait()
        await page.waitForNextPresentationUpdate()

        let crazyRange = try #require(Self.text.utf16Range(of: "crazy"))
        let crazyBounds = try await screenBoundsOfText("crazy")

        await recap.play { composer in
            composer.humanTap(at: crazyBounds.center, for: .seconds(1))
        }

        await page.waitForNextPresentationUpdate()

        let wordSelection = try await page.callJavaScript(JavaScriptMessages.GetSelection())
        let expectedWordSelection = JavaScriptSelection.range(
            base: .init(in: "div", at: crazyRange.lowerBound),
            extent: .init(in: "div", at: crazyRange.upperBound)
        )
        try #require(wordSelection == expectedWordSelection)

        let tapLocation: CGPoint
        let expectedSelection: JavaScriptSelection
        if onButton {
            tapLocation = try await screenBounds(ofElementWithID: "button").center
            expectedSelection = .collapsed(.init(in: "button", at: "Reset".count))
        } else {
            let textBounds = try await screenBoundsOfText(Self.text)
            tapLocation = CGPoint(x: textBounds.maxX + 10, y: textBounds.midY)
            expectedSelection = .collapsed(.init(in: "div", at: Self.text.count))
        }

        let contextMenuEventCount = try await contextMenuEventCountAfterTappingTwice(at: tapLocation)

        let newSelection = try await page.callJavaScript(JavaScriptMessages.GetSelection())
        #expect(newSelection == expectedSelection)
        #expect(contextMenuEventCount == 0)
    }

    @Test
    func tappingTwiceAtCaretInMisspelledWordOpensContextMenuWithSpellingItems() async throws {
        try await loadHTML(contentEditable: true)

        let endOfCrazy = try await pointJustInsideEndOfText("crazy")
        let spellChecker = SpellCheckerStub(misspelledWord: "crazy", guesses: [])

        let (caretSelection, menuItems) = try await contextMenuAfterTappingTwiceInMisspelledWord(
            at: endOfCrazy,
            spellChecker: spellChecker
        )

        let spellingItemTitles: Set = ["No Guesses Found", "Ignore Spelling", "Learn Spelling"]
        #expect(
            menuItems.filter { spellingItemTitles.contains($0.title) } == [
                PresentedMenuItem(title: "No Guesses Found", isEnabled: false),
                PresentedMenuItem(title: "Ignore Spelling", isEnabled: true),
                PresentedMenuItem(title: "Learn Spelling", isEnabled: true),
            ]
        )

        let selection = try await page.callJavaScript(JavaScriptMessages.GetSelection())
        #expect(selection == caretSelection)
    }

    @Test
    func choosingLearnSpellingAtCaretLearnsMisspelledWord() async throws {
        try await loadHTML(contentEditable: true)

        let endOfCrazy = try await pointJustInsideEndOfText("crazy")
        let spellChecker = SpellCheckerStub(misspelledWord: "crazy", guesses: [])

        let (caretSelection, _) = try await contextMenuAfterTappingTwiceInMisspelledWord(
            at: endOfCrazy,
            spellChecker: spellChecker,
            choosingItemTitled: "Learn Spelling"
        )

        #expect(spellChecker.learnedWords == ["crazy"])

        let selection = try await page.callJavaScript(JavaScriptMessages.GetSelection())
        #expect(selection == caretSelection)
    }

    @Test
    func choosingLearnSpellingAtCaretAfterMisspelledWordChangesLearnsNothing() async throws {
        try await loadHTML(contentEditable: true)

        let endOfCrazy = try await pointJustInsideEndOfText("crazy")
        let spellChecker = SpellCheckerStub(misspelledWord: "crazy", guesses: [])

        let (caretSelection, _) = try await contextMenuAfterTappingTwiceInMisspelledWord(
            at: endOfCrazy,
            spellChecker: spellChecker,
            choosingItemTitled: "Learn Spelling",
            whileMenuIsOpen: {
                do {
                    try await page.callJavaScript {
                        """
                        const text = document.getElementById("div").firstChild;
                        text.replaceData(text.data.indexOf("crazy") + 1, 1, "l");
                        """
                    }
                } catch {
                    Issue.record(error)
                }
            }
        )

        #expect(spellChecker.learnedWords.isEmpty)

        let text = try await page.callJavaScript(returning: String.self) {
            "return document.getElementById('div').textContent;"
        }
        #expect(text == "Here's to the clazy ones.")

        let selection = try await page.callJavaScript(JavaScriptMessages.GetSelection())
        #expect(selection == caretSelection)
    }

    @Test
    func choosingSpellingGuessAtCaretReplacesMisspelledWord() async throws {
        try await loadHTML(contentEditable: true)

        let crazyRange = try #require(Self.text.utf16Range(of: "crazy"))
        let endOfCrazy = try await pointJustInsideEndOfText("crazy")
        let spellChecker = SpellCheckerStub(misspelledWord: "crazy", guesses: ["crazier"])

        _ = try await contextMenuAfterTappingTwiceInMisspelledWord(
            at: endOfCrazy,
            spellChecker: spellChecker,
            choosingItemTitled: "crazier"
        )

        let textAndCaret = try await page.callJavaScript(returning: String.self) {
            """
            const div = document.getElementById("div");
            const selection = getSelection();
            const range = document.createRange();
            range.setStart(div, 0);
            range.setEnd(selection.focusNode, selection.focusOffset);
            return `${div.textContent}|${selection.isCollapsed}|${range.toString().length}`;
            """
        }

        #expect(textAndCaret == "Here's to the crazier ones.|true|\(crazyRange.lowerBound + "crazier".utf16.count)")
    }

    @Test
    func scrollingDoesNotRemoveTextSelection() async throws {
        try await loadHTML()

        let crazyRange = try #require(Self.text.utf16Range(of: "crazy"))
        let crazySelection = JavaScriptSelection.range(
            base: .init(in: "div", at: crazyRange.lowerBound),
            extent: .init(in: "div", at: crazyRange.upperBound)
        )

        let crazyBoundsInScreenCoordinates = try await screenBoundsOfText("crazy")

        await page.waitForNextPresentationUpdate()

        await recap.play { composer in
            composer.humanTap(at: crazyBoundsInScreenCoordinates.center, for: .seconds(0.1))
            composer.advanceTime(0.1)
            composer.humanTap(at: crazyBoundsInScreenCoordinates.center, for: .seconds(0.1))
        }

        await page.waitForNextPresentationUpdate()

        let start = screenBounds(ofPointInWindowCoordinates: window.frame.center)
        let end = CGPoint(x: start.x, y: start.y + 200)

        await recap.play { composer in
            composer.flick(withStart: start, end: end, duration: .seconds(1))
        }

        let newSelection = try await page.callJavaScript(JavaScriptMessages.GetSelection())

        #expect(newSelection == crazySelection)
    }

    @Test(arguments: [true, false], [true, false])
    func doubleTappingInWordSelectsWord(contentEditable: Bool, clickHandler: Bool) async throws {
        try await loadHTML(contentEditable: contentEditable, clickHandler: clickHandler)

        let crazyRange = try #require(Self.text.utf16Range(of: "crazy"))
        let crazySelection = JavaScriptSelection.range(
            base: .init(in: "div", at: crazyRange.lowerBound),
            extent: .init(in: "div", at: crazyRange.upperBound)
        )

        let crazyBoundsInScreenCoordinates = try await screenBoundsOfText("crazy")

        try await page.callJavaScript(JavaScriptMessages.SetSelection(in: "div", offset: 0))

        await page.waitForNextPresentationUpdate()

        await recap.play { composer in
            composer.humanTap(at: crazyBoundsInScreenCoordinates.center, for: .seconds(0.1))
            composer.advanceTime(0.1)
            composer.humanTap(at: crazyBoundsInScreenCoordinates.center, for: .seconds(0.1))
        }

        await page.waitForNextPresentationUpdate()

        let newSelection = try await page.callJavaScript(JavaScriptMessages.GetSelection())

        #expect(newSelection == crazySelection)
    }

    @Test(arguments: [false, true], [Duration.seconds(0.05), .seconds(0.15)])
    func doubleTappingInWordInTextFieldSelectsWord(readOnly: Bool, secondTapDuration: Duration) async throws {
        let crazyRange = try #require(Self.text.utf16Range(of: "crazy"))

        for attempt in 0..<3 {
            try await loadTextField(readOnly: readOnly)

            let crazyBoundsInScreenCoordinates = try await screenBoundsOfTextFieldText("crazy")

            await page.waitForNextPresentationUpdate()

            await recap.play { composer in
                composer.humanTap(at: crazyBoundsInScreenCoordinates.center, for: .seconds(0.1))
                composer.advanceTime(0.1)
                composer.humanTap(at: crazyBoundsInScreenCoordinates.center, for: secondTapDuration)
            }

            await page.waitForPendingMouseEvents()
            await page.waitForNextPresentationUpdate()

            // `getSelection()` cannot see into the field's shadow tree, so read the selection off the field.
            let (start, end) = try await page.callJavaScript(returning: (Int, Int).self) {
                """
                const input = document.getElementById("input");
                return [input.selectionStart, input.selectionEnd];
                """
            }

            #expect(start == crazyRange.lowerBound, "attempt \(attempt)")
            #expect(end == crazyRange.upperBound, "attempt \(attempt)")

            // Keeps the next attempt's first tap from continuing this attempt's tap sequence.
            try await Task.sleep(for: .seconds(1))
        }
    }

    @Test()
    func tappingEmptySpaceInTextAreaDismissesSelection() async throws {
        try await loadTextArea()

        let crazyRange = try #require(Self.text.utf16Range(of: "crazy"))

        try await page.callJavaScript(arguments: ["start": crazyRange.lowerBound, "end": crazyRange.upperBound]) {
            """
            const textArea = document.getElementById("textarea");
            textArea.focus();
            textArea.setSelectionRange(start, end);
            """
        }

        await page.waitForNextPresentationUpdate()

        let fieldBounds = try await screenBounds(ofElementWithID: "textarea")
        let emptySpace = CGPoint(x: fieldBounds.midX, y: fieldBounds.maxY - 20)

        await recap.play { composer in
            composer.humanTap(at: emptySpace, for: .seconds(0.1))
        }

        await page.waitForPendingMouseEvents()
        await page.waitForNextPresentationUpdate()

        let (start, end) = try await page.callJavaScript(returning: (Int, Int).self) {
            """
            const textArea = document.getElementById("textarea");
            return [textArea.selectionStart, textArea.selectionEnd];
            """
        }

        #expect(start == end)
        #expect(start == Self.text.utf16.count)
    }

    @Test(
        .disabled("This test is flaky"),
        .bug("https://webkit.org/b/314804", "Triple click does not generate a line selection on PDF"),
    )
    func tripleTappingInPDFSelectsLine() async throws {
        let pdfURL = try #require(Bundle.testResources.url(forResource: "test", withExtension: "pdf"))
        try await page.load(pdfURL).wait()
        await page.waitForNextPresentationUpdate()

        let tapPoint = screenBounds(ofPointInWindowCoordinates: .init(x: 100, y: 350))

        await recap.play { composer in
            composer.humanTap(at: tapPoint, for: .seconds(0.1))
            composer.advanceTime(0.1)
            composer.humanTap(at: tapPoint, for: .seconds(0.1))
            composer.advanceTime(0.1)
            composer.humanTap(at: tapPoint, for: .seconds(0.1))
        }

        await page.waitForPendingMouseEvents()
        await page.waitForNextPresentationUpdate()

        let selectedText = await page.copySelection()
        #expect(selectedText == "Test PDF Content")
    }

    @Test
    func tappingPDFHUDButtonPerformsAction() async throws {
        let pdfURL = try #require(Bundle.testResources.url(forResource: "test", withExtension: "pdf"))
        try await page.load(pdfURL).wait()
        await page.waitForNextPresentationUpdate()

        let hud = try #require(page.pdfHUDs.first?.subviews.first)
        let hudCenterInWindow = hud.convert(CGPoint(x: hud.bounds.midX, y: hud.bounds.midY), to: nil)
        let hudCenterInScreen = screenBounds(ofPointInWindowCoordinates: hudCenterInWindow)
        let zoomInButton = NSPoint(x: hudCenterInScreen.x - 20, y: hudCenterInScreen.y)

        let scaleBeforeZooming = page.pageZoom

        await recap.play { composer in
            composer.humanTap(at: zoomInButton, for: .seconds(0.1))
            composer.advanceTime(0.1)
        }

        let scaleAfterZooming = page.pageZoom

        #expect(scaleAfterZooming > scaleBeforeZooming)
    }

    @Test
    func tappingPDFShowsHUD() async throws {
        let pdfURL = try #require(Bundle.testResources.url(forResource: "test", withExtension: "pdf"))
        try await page.load(pdfURL).wait()
        await page.waitForNextPresentationUpdate()

        let tapPoint = screenBounds(ofPointInWindowCoordinates: .init(x: 100, y: 350))

        let hud = try #require(page.pdfHUDs.first)

        unsafe hud.perform(Selector(("_hideForTesting")))

        // Reach in to the view hierarchy and get the view whose opacity actually changes,
        // which is dependent on the implementation.
        // FIXME: Depending on implementation-specific details like this is very not great.

        let visibleView = try #require(hud.subviews.first?.subviews.first)

        try await Task.sleep(for: .seconds(1))
        #expect(visibleView.alphaValue == 0)

        await recap.play { composer in
            composer.humanTap(at: tapPoint, for: .seconds(0.1))
            composer.advanceTime(0.1)
        }

        try await Task.sleep(for: .seconds(1))
        #expect(visibleView.alphaValue == 1)
    }

    @Test(arguments: [0.1, 0.5, 0.9])
    func tappingInWordChangesSelection(fractionOfWordToTap: Double) async throws {
        try await loadHTML(contentEditable: true)

        let crazyRange = try #require(Self.text.utf16Range(of: "crazy"))

        let crazyBoundsInScreenCoordinates = try await screenBoundsOfText("crazy")

        let point = CGPoint(
            x: crazyBoundsInScreenCoordinates.origin.x + (crazyBoundsInScreenCoordinates.size.width * fractionOfWordToTap),
            y: crazyBoundsInScreenCoordinates.midY
        )

        try await page.callJavaScript(JavaScriptMessages.SetSelection(in: "div", offset: 0))

        await page.waitForNextPresentationUpdate()

        await recap.play { composer in
            composer.humanTap(at: point, for: .seconds(0.1))
        }

        await page.waitForNextPresentationUpdate()

        // This is a rough approximation of the heuristic the implementation uses.
        let offset = fractionOfWordToTap < 0.2 ? crazyRange.lowerBound : crazyRange.upperBound

        let newSelection = try await page.callJavaScript(JavaScriptMessages.GetSelection())
        #expect(newSelection == .collapsed(.init(in: "div", at: offset)))
    }

    @Test
    func mouseClickChangesSelection() async throws {
        try await loadHTML(contentEditable: true)

        let crazyRange = try #require(Self.text.utf16Range(of: "crazy"))
        try await page.callJavaScript(JavaScriptMessages.SetSelection(in: "div", range: crazyRange))

        let crazyBoundsInViewportCoordinates = try await CGRect(
            page.callJavaScript(JavaScriptMessages.BoundingClientRect(in: "div", range: crazyRange))
        )

        let contentHeight = try #require(window.contentViewController?.view.frame.height)

        let crazyBoundsInAppKitCoordinates = CGRect(
            x: crazyBoundsInViewportCoordinates.minX,
            y: contentHeight - crazyBoundsInViewportCoordinates.maxY,
            width: crazyBoundsInViewportCoordinates.width,
            height: crazyBoundsInViewportCoordinates.height,
        )

        try await page.callJavaScript(JavaScriptMessages.SetSelection(in: "div", offset: 0))

        let waitForSelectionChange = """
            return await new Promise(resolve => {
                document.addEventListener("selectionchange", () => {
                    const offset = window.getSelection().focusOffset;
                    resolve(offset);
                });
            });
            """

        async let newSelection = page.callJavaScript(waitForSelectionChange) as? Int

        // Ensure the JS `selectionchange` event listener is installed before performing the click.
        await Task.yield()

        page.click(at: crazyBoundsInAppKitCoordinates.center)

        let selection = try await newSelection
        let expected = "Here's to the cra".count
        #expect(selection == expected)
    }

    @Test(arguments: [Duration.seconds(0.1), .seconds(0.5), .seconds(1.0)])
    func scrollingOnScrollBarChangesScrollPosition(holdDuration: Duration) async throws {
        let html = """
            <body style="width: 100%; height: 2000px; margin: 0; background: repeating-linear-gradient(to bottom, blue 0 50px, white 50px 100px);">
            </body>
            """

        try await page.load(html: html).wait()

        let topOfScrollBarInWindowCoordinates = NSPoint(x: window.frame.maxX - 8, y: window.frame.maxY - 160)
        let start = screenBounds(ofPointInWindowCoordinates: topOfScrollBarInWindowCoordinates)
        let end = CGPoint(x: start.x, y: start.y + 200)

        await recap.play { composer in
            composer.drag(withStart: start, end: end, duration: .seconds(0.5), tapAndWait: holdDuration)
        }

        try await Task.sleep(for: .seconds(1))

        let finalScrollPosition = try await page.callJavaScript(JavaScriptMessages.ScrollPosition())
        #expect(finalScrollPosition.x == 0)
        #expect(finalScrollPosition.y > 0)
    }

    @Test
    func scrollbarCanBeDraggedDuringScrollDeceleration() async throws {
        let html = """
            <body style="margin: 0; width: 100%; height: 1200px; background: repeating-linear-gradient(to bottom, blue 0 50px, white 50px 100px);">
            </body>
            """

        try await page.load(html: html).wait()

        let contentCenter = screenBounds(ofPointInWindowCoordinates: window.frame.center)
        let scrollEnd = CGPoint(x: contentCenter.x, y: contentCenter.y - 150)

        await recap.play { composer in
            composer.flick(withStart: contentCenter, end: scrollEnd, duration: .seconds(0.1))
        }

        let thumb = screenBounds(ofPointInWindowCoordinates: CGPoint(x: window.frame.maxX - 8, y: window.frame.midY))
        let thumbDragEnd = CGPoint(x: thumb.x, y: thumb.y - window.frame.height)

        await recap.play { composer in
            composer.drag(
                withStart: thumb,
                end: thumbDragEnd,
                duration: .seconds(0.5),
                tapAndWait: .seconds(0.1)
            )
        }

        await page.waitForNextPresentationUpdate()

        let finalScrollPosition = try await page.callJavaScript(JavaScriptMessages.ScrollPosition())
        #expect(finalScrollPosition.y == 0)
    }

    private func loadPageWithSubscroller() async throws {
        let html = """
            <body style="margin: 0; height: 2000px;">
                <div id="scroller" style="position: absolute; left: 100px; top: 100px; width: 400px; height: 300px; overflow-y: scroll;">
                    <div style="height: 400px; background: repeating-linear-gradient(to bottom, blue 0 50px, white 50px 100px);"></div>
                </div>
            </body>
            """

        try await page.load(html: html).wait()
        await page.waitForNextPresentationUpdate()
    }

    private func subscrollerScrollTop() async throws -> Double {
        try #require(try await page.callJavaScript("return document.getElementById('scroller').scrollTop") as? Double)
    }

    @Test(
        .bug("https://webkit.org/b/325063", "Cannot drag subscroller scrollbars"),
        arguments: [Duration.seconds(0.1), .seconds(0.5), .seconds(1.0)]
    )
    func scrollingOnSubscrollerScrollBarChangesScrollPosition(holdDuration: Duration) async throws {
        try await loadPageWithSubscroller()

        let scrollerBounds = try await screenBounds(ofElementWithID: "scroller")
        let start = CGPoint(x: scrollerBounds.maxX - 8, y: scrollerBounds.minY + 40)
        let end = CGPoint(x: start.x, y: start.y + 100)

        await recap.play { composer in
            composer.drag(withStart: start, end: end, duration: .seconds(0.5), tapAndWait: holdDuration)
        }

        try await Task.sleep(for: .seconds(1))

        let scrollTop = try await subscrollerScrollTop()
        #expect(scrollTop > 0)

        let pageScrollPosition = try await page.callJavaScript(JavaScriptMessages.ScrollPosition())
        #expect(pageScrollPosition.y == 0)
    }

    @Test(
        .bug("https://webkit.org/b/325063", "Cannot drag subscroller scrollbars")
    )
    func subscrollerScrollbarCanBeDraggedDuringScrollDeceleration() async throws {
        try await loadPageWithSubscroller()

        let scrollerBounds = try await screenBounds(ofElementWithID: "scroller")
        let scrollerCenter = CGPoint(x: scrollerBounds.midX, y: scrollerBounds.midY)
        let scrollEnd = CGPoint(x: scrollerCenter.x, y: scrollerCenter.y - 50)

        await recap.play { composer in
            composer.flick(withStart: scrollerCenter, end: scrollEnd, duration: .seconds(0.1))
        }

        let thumb = CGPoint(x: scrollerBounds.maxX - 8, y: scrollerBounds.midY)
        let thumbDragEnd = CGPoint(x: thumb.x, y: scrollerBounds.minY + 10)

        await recap.play { composer in
            composer.drag(
                withStart: thumb,
                end: thumbDragEnd,
                duration: .seconds(0.5),
                tapAndWait: .seconds(0.1)
            )
        }

        await page.waitForNextPresentationUpdate()

        let scrollTop = try await subscrollerScrollTop()
        #expect(scrollTop == 0)
    }

    @Test(arguments: [true, false])
    func scrollingChangesScrollPosition(scrollOnImage: Bool) async throws {
        let image = scrollOnImage ? #"<img id="img" src="400x400-green.png" style="display: block; margin: 50px;">"# : ""

        let html = """
            <body style="width: 100%; height: 2000px; background: repeating-linear-gradient(to bottom, blue 0 50px, white 50px 100px);">
                \(image)
            </body>
            """

        let baseURL = try #require(Bundle.testResources.resourceURL)
        try await page.load(html: html, baseURL: baseURL).wait()

        await page.waitForNextPresentationUpdate()

        let initialScrollPosition = try await page.callJavaScript(JavaScriptMessages.ScrollPosition())
        #expect(CGPoint(initialScrollPosition) == .zero)

        let start = screenBounds(ofPointInWindowCoordinates: window.frame.center)
        let end = CGPoint(x: start.x, y: start.y - 200)

        await page.withWheelEventMonitoring {
            await recap.play { composer in
                composer.flick(withStart: start, end: end, duration: .seconds(0.5))
            }
        }

        let finalScrollPosition = try await page.callJavaScript(JavaScriptMessages.ScrollPosition())
        #expect(finalScrollPosition.x == 0)
        #expect(finalScrollPosition.y > 0)
    }

    @Test
    func scrollInputSourceUpdatesRubberbandHyperbolicCoefficient() async throws {
        let html = """
            <body style="margin: 0; width: 100%; height: 20000px;
                         background: repeating-linear-gradient(to bottom, blue 0 50px, white 50px 100px);">
            </body>
            """
        try await page.load(html: html).wait()
        await page.waitForNextPresentationUpdate()

        // No gesture has run yet.
        #expect(page.rubberbandHyperbolicCoefficient() == 0)
        try await page.callJavaScript { "window.scrollTo(0, 0);" }
        #expect(page.rubberbandHyperbolicCoefficient() == 0)

        await page.waitForNextPresentationUpdate()

        let touchLocation = screenBounds(ofPointInWindowCoordinates: window.frame.center)
        let trackpadLocation = window.frame.center

        func expectCoefficient(_ expected: CGFloat, _ message: Comment) {
            let actual = page.rubberbandHyperbolicCoefficient()
            #expect(abs(actual - Double(expected)) < 0.0001, message)
        }

        // 1. Trackpad scroll.
        page.scrollWheel(at: trackpadLocation, delta: CGSize(width: 0, height: 600))
        await page.waitForNextPresentationUpdate()
        // End the scroll by programatically scrolling back to 0,0.
        try await page.callJavaScript { "window.scrollTo(0, 0);" }

        expectCoefficient(NSScrollingBehaviorHyperbolicCoefficientTrackpad, "after initial trackpad scroll")

        // 2. Touch scroll.
        await recap.play { composer in
            composer.flick(
                withStart: touchLocation,
                end: CGPoint(x: touchLocation.x, y: touchLocation.y + 200),
                duration: .seconds(0.5)
            )
        }
        await page.waitForNextPresentationUpdate()
        // End the scroll by programatically scrolling back to 0,0.
        try await page.callJavaScript { "window.scrollTo(0, 0);" }

        expectCoefficient(NSScrollingBehaviorHyperbolicCoefficientTouch, "after touch scroll")

        // 3. Trackpad scroll again.
        page.scrollWheel(at: trackpadLocation, delta: CGSize(width: 0, height: 600))
        await page.waitForNextPresentationUpdate()
        // End the scroll by programatically scrolling back to 0,0.
        try await page.callJavaScript { "window.scrollTo(0, 0);" }

        expectCoefficient(NSScrollingBehaviorHyperbolicCoefficientTrackpad, "after returning to trackpad scroll")
    }

    @Test(
        .bug("https://webkit.org/b/317265", "Scrolling, then interrupting, sometimes follows the link below the mouse")
    )
    func interruptingDeceleratingScrollDoesNotFollowLink() async throws {
        let html = """
            <a id="link" href="about:blank"
               style="display: block; width: 100%; height: 5000px;
                      background: repeating-linear-gradient(to bottom, blue 0 50px, white 50px 100px);">
            </a>
            """
        let initialURL = try #require(URL(string: "http://webkit.org/"))
        try await page.load(html: html, baseURL: initialURL).wait()
        await page.waitForNextPresentationUpdate()

        let flickStart = screenBounds(ofPointInWindowCoordinates: window.frame.center)
        let flickEnd = CGPoint(x: flickStart.x, y: flickStart.y - 200)

        let tapLocation = screenBounds(
            ofPointInWindowCoordinates: CGPoint(x: window.frame.width / 4, y: window.frame.height / 4)
        )

        // Begin a momentum scroll, then catch it before it settles.
        // The interruption should not follow the link beneath it.
        await recap.play { composer in
            composer.flick(withStart: flickStart, end: flickEnd, duration: .seconds(0.1))
            composer.advanceTime(0.05)
            composer.humanTap(at: tapLocation, for: .seconds(0.05))
        }

        await page.waitForPendingMouseEvents()
        await page.waitForNextPresentationUpdate()

        try await Task.sleep(for: .seconds(1))
        #expect(page.url == initialURL)
    }

    @Test(
        .bug("https://webkit.org/b/324117", "Scrolling, then interrupting, sometimes follows the link below the mouse")
    )
    func tappingAfterDeceleratingScrollSettlesFollowsLink() async throws {
        let html = """
            <a id="link" href="about:blank"
               style="display: block; width: 100%; height: 5000px;
                      background: repeating-linear-gradient(to bottom, blue 0 50px, white 50px 100px);">
            </a>
            """
        let initialURL = try #require(URL(string: "http://webkit.org/"))
        try await page.load(html: html, baseURL: initialURL).wait()
        await page.waitForNextPresentationUpdate()

        let center = screenBounds(ofPointInWindowCoordinates: window.frame.center)
        let scrollEnd = CGPoint(x: center.x, y: center.y - 200)

        await page.withWheelEventMonitoring(expectingMomentumEnd: true) {
            await recap.play { composer in
                composer.flick(withStart: center, end: scrollEnd, duration: .seconds(0.1))
            }
        }

        await recap.play { composer in
            composer.humanTap(at: center, for: .seconds(0.05))
        }

        await page.waitForPendingMouseEvents()
        await page.waitForNextPresentationUpdate()

        try await Task.sleep(for: .seconds(1))

        #expect(page.url != initialURL)
    }

    @Test
    func scrollAfterMomentumScrollTargetsElementUnderNewGesture() async throws {
        let html = """
            <style>
              body { margin: 0; height: 5000px; }
              .box { position: fixed; top: 0; bottom: 0; width: 50%; }
            </style>
            <div id="left" class="box" style="left: 0; background: silver;"></div>
            <div id="right" class="box" style="right: 0; background: gold;"></div>
            <script>
              window.wheelTargets = [];
              document.addEventListener("wheel", event => wheelTargets.push(event.target.id), { passive: true });
              window.scrollEnded = false;
              document.addEventListener("scrollend", () => scrollEnded = true);
            </script>
            """
        try await page.load(html: html).wait()
        await page.waitForNextPresentationUpdate()

        let left = try await screenBounds(ofElementWithID: "left").center
        let right = try await screenBounds(ofElementWithID: "right").center

        // Flick over the left box so that the gesture ends in momentum, and let the momentum settle.
        await page.withWheelEventMonitoring(expectingMomentumEnd: true) {
            await recap.play { composer in
                composer.flick(withStart: left, end: CGPoint(x: left.x, y: left.y - 200), duration: .seconds(0.1))
            }
        }
        await page.waitForNextPresentationUpdate()

        let flickTargets = try await page.callJavaScript(returning: [String].self) {
            "const targets = wheelTargets; wheelTargets = []; scrollEnded = false; return targets;"
        }
        try #require(flickTargets.contains("left"), "the flick over #left did not dispatch wheel events to it")

        // A new gesture over the right box must not stay latched to the element under the previous gesture.
        // This deliberately avoids withWheelEventMonitoring(), since starting to monitor clears latching state.
        await recap.play { composer in
            composer.flick(withStart: right, end: CGPoint(x: right.x, y: right.y + 100), duration: .seconds(0.3))
        }
        try #require(try await waitUntil("return scrollEnded;"), "the scroll over #right never ended")

        let scrollTargets = try await page.callJavaScript(returning: [String].self) {
            "return wheelTargets;"
        }
        try #require(!scrollTargets.isEmpty, "the scroll over #right did not dispatch any wheel events")
        #expect(Set(scrollTargets) == ["right"])
    }

    @Test(arguments: [true, false])
    func holdAndDragSelectsTextUnlessItInterruptsDeceleratingScroll(interruptsScroll: Bool) async throws {
        let text = String(repeating: "\(Self.text) ", count: 2000)
        let html = """
            <div id="div" style="font-size: 30px; line-height: 1;">\(text)</div>
            """
        try await page.load(html: html).wait()
        await page.waitForNextPresentationUpdate()

        let center = screenBounds(ofPointInWindowCoordinates: window.frame.center)
        let flickEnd = CGPoint(x: center.x, y: center.y - 200)

        if !interruptsScroll {
            await page.withWheelEventMonitoring(expectingMomentumEnd: true) {
                await recap.play { composer in
                    composer.flick(withStart: center, end: flickEnd, duration: .seconds(0.1))
                }
            }
        }

        await recap.play { composer in
            if interruptsScroll {
                composer.flick(withStart: center, end: flickEnd, duration: .seconds(0.1))
                composer.advanceTime(0.05)
            }
            composer.drag(withStart: center, end: flickEnd, duration: .seconds(1.5), tapAndWait: .seconds(1))
        }

        await page.waitForNextPresentationUpdate()

        let selection = try await page.callJavaScript(JavaScriptMessages.GetSelection())

        if interruptsScroll {
            if case .range = selection {
                Issue.record("expected a hold-and-drag interrupting a decelerating scroll to not select text, got \(selection)")
            }
        } else {
            guard case .range = selection else {
                Issue.record("expected a hold-and-drag to select text, got \(selection)")
                return
            }
        }
    }

    @Test
    func tapAfterScrollStillProducesClick() async throws {
        let html = """
            <body style="margin: 0;">
                <div id="content"
                     onclick="window.clicks = (window.clicks || 0) + 1;"
                     style="height: 4000px; font-size: 30px;
                            background: repeating-linear-gradient(to bottom, #eee 0 40px, #fff 40px 80px);">
                    scroll, then tap
                </div>
            </body>
            """
        try await page.load(html: html).wait()
        await page.waitForNextPresentationUpdate()

        let center = screenBounds(ofPointInWindowCoordinates: window.frame.center)

        await recap.play { composer in
            composer.drag(
                withStart: center,
                end: CGPoint(x: center.x, y: center.y - 200),
                duration: .seconds(0.5),
                lift: false
            )
            composer.advanceTime(0.5)
            composer.liftUpAtAllActivePoints()
        }
        await page.waitForNextPresentationUpdate()

        let scrollPosition = try await page.callJavaScript(JavaScriptMessages.ScrollPosition())
        #expect(scrollPosition.y > 0)

        try await Task.sleep(for: .seconds(1.5))

        await recap.play { composer in
            composer.humanTap(at: center, for: .seconds(0.1))
        }
        await page.waitForPendingMouseEvents()
        await page.waitForNextPresentationUpdate()

        let clicks = try await page.callJavaScript(returning: Int.self) {
            "return window.clicks || 0;"
        }
        #expect(clicks >= 1)
    }

    @Test
    func tappingSelectControlsKeepsMenuOpen() async throws {
        let html = """
            <select name="pets" id="select">
                <option value="">--Please choose an option--</option>
                <option value="dog">Dog</option>
                <option value="cat">Cat</option>
                <option value="goose">Goose</option>
            </select>
            """

        try await page.load(html: html).wait()

        // This is a proxy for "keeping the menu open" since if there are two mousedown events,
        // then it toggles the menu back to being closed.

        try await page.callJavaScript {
            """
            window.mousedownCount = 0;
            window.clickCount = 0;

            document.addEventListener("mousedown", event => {
                window.mousedownCount++;
                event.preventDefault();
            }, { capture: true });

            document.addEventListener("click", () => {
                window.clickCount++;
            }, { capture: true });
            """
        }

        let bounds = try await page.callJavaScript(JavaScriptMessages.BoundingClientRect(elementID: "select"))
        let convertedBounds = screenBounds(ofRectInViewportCoordinates: bounds)

        await page.waitForNextPresentationUpdate()

        await recap.play { composer in
            composer.humanTap(at: convertedBounds.center, for: .seconds(0.1))
        }

        // Hard-coded delay to give the test a chance for multiple events to happen, in the failure case.
        try await Task.sleep(for: .seconds(0.5))

        let (mouseDownCount, clickCount) = try await page.callJavaScript(returning: (Int, Int).self) {
            """
            return [window.mousedownCount, window.clickCount];
            """
        }
        #expect(mouseDownCount == 1)
        #expect(clickCount == 1)
    }

    @Test
    func tappingOtherContentDismissesDataListDropdown() async throws {
        let html = """
            <div id="other" style="height: 200px; font-size: 30px;">other content</div>
            <input id="input" list="pets" style="font-size: 30px;">
            <datalist id="pets">
                <option value="Dog">
                <option value="Cat">
                <option value="Goose">
            </datalist>
            """

        try await page.load(html: html).wait()
        await page.waitForNextPresentationUpdate()

        try await page.callJavaScript {
            """
            window.blurCount = 0;
            document.getElementById("input").addEventListener("blur", () => window.blurCount++);
            """
        }

        let inputBounds = try await screenBounds(ofElementWithID: "input")
        let otherBounds = try await screenBounds(ofElementWithID: "other")

        await recap.play { composer in
            composer.humanTap(at: inputBounds.center, for: .seconds(0.1))
        }

        func isDataListDropdownShowing() -> Bool {
            guard let childWindows = window.childWindows else {
                return false
            }

            return childWindows.contains { NSStringFromClass(type(of: $0)) == "WKDataListSuggestionWindow" }
        }

        await page.waitForNextPresentationUpdate()
        #expect(isDataListDropdownShowing())

        await recap.play { composer in
            composer.humanTap(at: otherBounds.center, for: .seconds(0.1))
        }

        await page.waitForNextPresentationUpdate()
        #expect(isDataListDropdownShowing() == false)

        let (activeElementID, blurCount) = try await page.callJavaScript(returning: (String, Int).self) {
            """
            return [document.activeElement?.id ?? "", window.blurCount];
            """
        }

        #expect(activeElementID != "input")
        #expect(blurCount == 1)
    }

    // MARK: - Drag Disambiguation Tests

    @Test(arguments: [true, false])
    func holdAndDragOverRangeInputChangesInputValue(useNativeWidget: Bool) async throws {
        let maximumValue = 10
        let initialValue = maximumValue / 2

        let elementID = try await dragAcrossSlider(useNativeWidget: useNativeWidget)

        let finalSliderValue = try await sliderValue(elementID: elementID, useNativeWidget: useNativeWidget)
        #expect(finalSliderValue == Double(maximumValue))

        let eventLog = try await page.callJavaScript(returning: [Double].self, arguments: ["elementID": elementID]) {
            """
            return [...window.eventLog[elementID]];
            """
        }

        #expect(eventLog == (initialValue...maximumValue).map(Double.init))
    }

    @Test(
        .bug("https://webkit.org/b/325084", "Press-dragging some range inputs only changes their value when the press ends"),
        arguments: [false, true],
        ["pan-y", "pan-y pinch-zoom"]
    )
    func holdAndDragOverStyledRangeInputChangesInputValue(useNativeWidget: Bool, styleValue: String) async throws {
        let maximumValue = 10
        let initialValue = maximumValue / 2
        let elementID = useNativeWidget ? "native-slider" : "custom-slider"

        let url = try #require(Bundle.testResources.url(forResource: "custom-slider", withExtension: "html"))
        try await page.load(url).wait()
        await page.waitForNextPresentationUpdate()

        try await page.callJavaScript(arguments: ["elementID": elementID, "styleValue": styleValue]) {
            """
            document.getElementById(elementID).style.touchAction = styleValue;
            """
        }

        await page.waitForNextPresentationUpdate()

        let sliderBounds = try await screenBounds(ofElementWithID: elementID)
        await recap.play { composer in
            composer.drag(
                withStart: sliderBounds.center,
                end: CGPoint(x: sliderBounds.maxX, y: sliderBounds.center.y),
                duration: .seconds(1.5),
                tapAndWait: .seconds(0.5)
            )
        }
        await page.waitForNextPresentationUpdate()

        let finalSliderValue = try await sliderValue(elementID: elementID, useNativeWidget: useNativeWidget)
        #expect(finalSliderValue == Double(maximumValue))

        let eventLog = try await page.callJavaScript(returning: [Double].self, arguments: ["elementID": elementID]) {
            """
            return [...window.eventLog[elementID]];
            """
        }

        // A drag whose updates are held back until the touch lifts would jump straight from the initial value to the last one.
        #expect(eventLog == (initialValue...maximumValue).map(Double.init))
    }

    @Test(arguments: [true, false])
    func touchAndHoldBeforeDraggingOverSliderDoesNotOpenContextMenu(useNativeWidget: Bool) async throws {
        let elementID = try await dragAcrossSlider(useNativeWidget: useNativeWidget, holdDuration: .seconds(1))

        let contextMenuEventCount = try await page.callJavaScript(returning: Int.self) {
            "return window.contextMenuEventCount;"
        }
        #expect(contextMenuEventCount == 0)

        let selection = try await page.callJavaScript(JavaScriptMessages.GetSelection())
        #expect(selection == .none)

        let finalSliderValue = try await sliderValue(elementID: elementID, useNativeWidget: useNativeWidget)
        #expect(finalSliderValue == 10)
    }

    @Test(
        .bug("https://webkit.org/b/323157", "wikimedia.org: Cannot press-and-drag over media player controls"),
        arguments: [true, false]
    )
    func holdAndDragOverRangeInputReportsHeldButton(useNativeWidget: Bool) async throws {
        try await dragAcrossSlider(useNativeWidget: useNativeWidget)
        let buttonsLog = try await page.callJavaScript(returning: [String].self) {
            """
            return window.buttonsLog;
            """
        }
        #expect(buttonsLog.first == "pointerdown:1")
        #expect(buttonsLog.last == "pointerup:0")
        #expect(Set(buttonsLog) == ["pointerdown:1", "pointermove:1", "pointerup:0"])
    }

    @Test(
        .bug("https://webkit.org/b/324696", "Synthesized mouse events always report zero movementX|Y"),
        arguments: [true, false]
    )
    func holdAndDragOverRangeInputReportsMovement(useNativeWidget: Bool) async throws {
        try await dragAcrossSlider(useNativeWidget: useNativeWidget, verticalTravelFraction: 0.4)

        let (travelX, travelY) = try await page.callJavaScript(
            returning: (Double, Double).self
        ) {
            """
            const moves = window.movementLog.filter(entry => entry.type === "pointermove");
            const down = window.movementLog.find(entry => entry.type === "pointerdown");
            const last = moves[moves.length - 1];
            return [
                last.clientX - down.clientX,
                last.clientY - down.clientY,
            ];
            """
        }

        try #require(abs(travelX) > 10)
        try #require(abs(travelY) > 10)
    }

    @Test(
        .bug("https://webkit.org/b/324040", "Cannot press and drag over some custom sliders"),
        arguments: SVGSliderVariant.dragCases
    )
    func dragOverSVGSliderChangesValue(
        variant: SVGSliderVariant,
        isStyleAdjusted: Bool,
        dragStart: SVGSliderDragStart
    ) async throws {
        try await loadSVGDragSlider(variant)

        if isStyleAdjusted {
            try await page.callJavaScript(
                arguments: ["elementID": "slider-group", "interactive": false],
            ) {
                """
                const touchActionValue = interactive ? "manipulation" : "none";
                const element = document.getElementById(elementID);
                element.style.touchAction = touchActionValue;
                """
            }

            await page.waitForNextPresentationUpdate()
        }

        try await expectDragReachesContent(startingFrom: dragStart)
    }

    @Test(
        .bug("https://webkit.org/b/325570", "Dragging over a zoomed product image scrolls the page instead of panning the image"),
        arguments: HoverZoomStyle.allCases,
        HoverZoomPanDirection.allCases
    )
    func dragOverHoverZoomInCarouselPansZoom(style: HoverZoomStyle, direction: HoverZoomPanDirection) async throws {
        let html = """
            <body style="margin: 0; height: 4000px;">
                <div id="carousel" style="position: absolute; left: 100px; top: 100px; width: 300px; height: 300px; overflow: hidden;">
                    <div id="track" style="display: flex; width: 900px; height: 300px;">
                        <div id="slide" style="position: relative; flex: none; width: 300px; height: 300px;">
                            <div id="source" style="width: 300px; height: 300px; background: linear-gradient(red, blue);"></div>
                        </div>
                        <div style="flex: none; width: 300px; height: 300px; background: green;"></div>
                        <div style="flex: none; width: 300px; height: 300px; background: yellow;"></div>
                    </div>
                </div>
                <script>
                    const style = "\(style.rawValue)";
                    const carousel = document.getElementById("carousel");
                    const track = document.getElementById("track");
                    const slide = document.getElementById("slide");
                    const source = document.getElementById("source");

                    window.pageEvents = [];
                    for (const type of ["mousedown", "mouseup", "click"])
                        document.addEventListener(type, event => window.pageEvents.push(event.type), true);
                    for (const type of ["mousemove", "pointerdown", "pointermove", "pointerup", "pointercancel"])
                        document.addEventListener(type, event => window.pageEvents.push(event.buttons ? `${event.type}-with-buttons` : event.type), true);
                    document.addEventListener("wheel", event => window.pageEvents.push(event.type), { capture: true, passive: true });

                    let dragStartX = null;
                    window.trackOffset = 0;
                    track.addEventListener("mousedown", event => { dragStartX = event.clientX; });
                    document.addEventListener("mousemove", event => {
                        if (dragStartX === null || !event.buttons)
                            return;
                        window.trackOffset = event.clientX - dragStartX;
                        track.style.transform = `translateX(${window.trackOffset}px)`;
                    });
                    document.addEventListener("mouseup", () => { dragStartX = null; });

                    const zoomImage = document.createElement("div");
                    zoomImage.id = "zoomImage";
                    zoomImage.style.cssText = "position: absolute; width: 900px; height: 900px; background: linear-gradient(to right, orange, purple);";
                    const preview = document.createElement("div");
                    preview.id = "preview";
                    preview.style.cssText = "display: none; position: absolute; overflow: hidden; width: 300px; height: 300px;";
                    preview.appendChild(zoomImage);
                    preview.addEventListener("click", () => { });
                    const lens = document.createElement("div");
                    lens.id = "lens";
                    lens.style.cssText = "display: none; position: absolute; width: 100px; height: 100px; pointer-events: none; background: rgba(255, 255, 255, 0.5);";
                    if (style === "overlay") {
                        preview.style.left = "0";
                        preview.style.top = "0";
                        preview.addEventListener("mousemove", pan);
                        preview.addEventListener("mouseleave", closeZoom);
                        slide.appendChild(preview);
                    } else {
                        preview.style.left = "500px";
                        preview.style.top = "100px";
                        document.body.appendChild(preview);
                        slide.appendChild(lens);
                    }

                    const isZoomOpen = () => preview.style.display !== "none";

                    function openZoom() {
                        preview.style.display = "block";
                        if (style === "lens")
                            lens.style.display = "block";
                    }

                    function closeZoom() {
                        preview.style.display = "none";
                        lens.style.display = "none";
                    }

                    function pan(event) {
                        const bounds = source.getBoundingClientRect();
                        const x = Math.min(Math.max(event.clientX - bounds.left, 0), bounds.width);
                        const y = Math.min(Math.max(event.clientY - bounds.top, 0), bounds.height);
                        zoomImage.style.transform = `translate(${-2 * x}px, ${-2 * y}px)`;
                        if (style === "lens") {
                            lens.style.left = `${x - 50}px`;
                            lens.style.top = `${y - 50}px`;
                        }
                    }

                    source.addEventListener("mouseenter", event => { openZoom(); pan(event); });
                    source.addEventListener("mousemove", event => { openZoom(); pan(event); });
                    if (style === "lens")
                        source.addEventListener("mouseleave", closeZoom);

                    window.zoomImageTransform = () => isZoomOpen() ? zoomImage.style.transform : "";
                </script>
            </body>
            """

        page.backingWebView.configuration.preferences._contentChangeObserverEnabled = true

        try await page.load(html: html).wait()
        await page.waitForNextPresentationUpdate()

        let bounds = try await screenBounds(ofElementWithID: "source")

        await recap.play { composer in
            composer.humanTap(at: bounds.center, for: .seconds(0.05))
        }
        await page.waitForPendingMouseEvents()
        await page.waitForNextPresentationUpdate()

        let transformAfterTap = try await page.callJavaScript(returning: String.self) { "return window.zoomImageTransform();" }
        try #require(!transformAfterTap.isEmpty)

        let tapEvents = try await page.callJavaScript(returning: [String].self) { "return window.pageEvents;" }
        #expect(!tapEvents.contains("click"))

        try await Task.sleep(for: .seconds(1))
        try await page.callJavaScript { "window.pageEvents = [];" }

        await recap.play { composer in
            composer.flick(
                withStart: bounds.center,
                end: direction.end(from: bounds.center),
                duration: .seconds(0.3)
            )
        }
        await page.waitForPendingMouseEvents()
        await page.waitForNextPresentationUpdate()

        let events = try await page.callJavaScript(returning: [String].self) { "return window.pageEvents;" }
        let transformAfterDrag = try await page.callJavaScript(returning: String.self) { "return window.zoomImageTransform();" }
        let trackOffset = try await page.callJavaScript(returning: Double.self) { "return window.trackOffset;" }
        let scroll = try await settledScrollPosition()

        #expect(Set(events) == ["mousemove", "pointermove"])
        #expect(!transformAfterDrag.isEmpty)
        #expect(transformAfterDrag != transformAfterTap)
        #expect(trackOffset == 0)
        #expect(scroll == .zero)

        try await page.callJavaScript { "window.pageEvents = [];" }

        let secondStart = CGPoint(x: bounds.minX + bounds.width * 0.75, y: bounds.minY + bounds.height * 0.75)

        try await Task.sleep(for: .seconds(1))
        await recap.play { composer in
            composer.humanTap(at: secondStart, for: .seconds(0.05))
        }
        await page.waitForPendingMouseEvents()
        await page.waitForNextPresentationUpdate()

        let secondTapEvents = try await page.callJavaScript(returning: [String].self) { "return window.pageEvents;" }
        let transformAfterSecondTap = try await page.callJavaScript(returning: String.self) { "return window.zoomImageTransform();" }

        #expect(secondTapEvents.contains("click"))
        #expect(secondTapEvents.contains("pointerdown-with-buttons"))
        #expect(!transformAfterSecondTap.isEmpty)

        try await Task.sleep(for: .seconds(1))
        try await page.callJavaScript { "window.pageEvents = [];" }

        await recap.play { composer in
            composer.flick(
                withStart: secondStart,
                end: direction.end(from: secondStart),
                duration: .seconds(0.3)
            )
        }
        await page.waitForPendingMouseEvents()
        await page.waitForNextPresentationUpdate()

        let secondEvents = try await page.callJavaScript(returning: [String].self) { "return window.pageEvents;" }
        let transformAfterSecondDrag = try await page.callJavaScript(returning: String.self) { "return window.zoomImageTransform();" }

        #expect(Set(secondEvents) == ["mousemove", "pointermove"])
        #expect(transformAfterSecondDrag != transformAfterSecondTap)
        #expect(try await settledScrollPosition() == .zero)
    }

    @Test(arguments: [true, false])
    func scrollAfterTapThatZoomsImageInPlacePansZoom(tapZoomsImage: Bool) async throws {
        let baseURL = try #require(Bundle.testResources.resourceURL)
        let html = """
            <style>
                #wrapper { position: absolute; left: 100px; top: 100px; width: 300px; height: 300px; background-image: linear-gradient(to right, orange, purple); background-size: 900px 900px; }
                #photo { display: block; width: 300px; height: 300px; }
                #wrapper.zoomed #photo { opacity: 0; }
            </style>
            <body style="margin: 0; height: 4000px;">
                <div id="wrapper"><img id="photo" src="400x400-green.png"></div>
                <script>
                    const zoomsImage = \(tapZoomsImage);
                    const wrapper = document.getElementById("wrapper");
                    const photo = document.getElementById("photo");
                    window.pageEvents = [];
                    for (const type of ["mousedown", "mouseup", "click"])
                        document.addEventListener(type, event => window.pageEvents.push(event.type), true);
                    for (const type of ["mousemove", "pointerdown", "pointermove", "pointerup", "pointercancel"])
                        document.addEventListener(type, event => window.pageEvents.push(event.buttons ? `${event.type}-with-buttons` : event.type), true);
                    document.addEventListener("wheel", event => window.pageEvents.push(event.type), { capture: true, passive: true });
                    photo.addEventListener("click", () => {
                        if (zoomsImage)
                            wrapper.classList.add("zoomed");
                    });
                    photo.addEventListener("mousemove", event => {
                        if (wrapper.classList.contains("zoomed"))
                            wrapper.style.backgroundPosition = `${event.offsetX / 3}% ${event.offsetY / 3}%`;
                    });
                    photo.addEventListener("mouseleave", () => wrapper.classList.remove("zoomed"));
                    window.zoomState = () => wrapper.classList.contains("zoomed") ? wrapper.style.backgroundPosition : "closed";
                </script>
            </body>
            """

        page.backingWebView.configuration.preferences._contentChangeObserverEnabled = true

        try await page.load(html: html, baseURL: baseURL).wait()
        await page.waitForNextPresentationUpdate()

        let bounds = try await screenBounds(ofElementWithID: "photo")

        await recap.play { composer in
            composer.humanTap(at: bounds.center, for: .seconds(0.05))
        }
        await page.waitForPendingMouseEvents()
        await page.waitForNextPresentationUpdate()

        let tapEvents = try await page.callJavaScript(returning: [String].self) { "return window.pageEvents;" }
        try #require(tapEvents.contains("click"))

        try await Task.sleep(for: .seconds(1))
        try await page.callJavaScript { "window.pageEvents = [];" }
        let zoomStateBeforeDrag = try await page.callJavaScript(returning: String.self) { "return window.zoomState();" }

        await recap.play { composer in
            composer.flick(
                withStart: bounds.center,
                end: CGPoint(x: bounds.center.x, y: bounds.center.y - 120),
                duration: .seconds(0.3)
            )
        }
        await page.waitForPendingMouseEvents()
        await page.waitForNextPresentationUpdate()

        let events = try await page.callJavaScript(returning: [String].self) { "return window.pageEvents;" }
        let zoomStateAfterDrag = try await page.callJavaScript(returning: String.self) { "return window.zoomState();" }
        let scroll = try await settledScrollPosition()

        if tapZoomsImage {
            #expect(Set(events) == ["mousemove", "pointermove"])
            #expect(zoomStateAfterDrag != "closed")
            #expect(zoomStateAfterDrag != zoomStateBeforeDrag)
            #expect(scroll == .zero)
        } else {
            #expect(events.contains("wheel"))
            #expect(scroll.y > 20)
        }
    }

    @Test(
        .bug("https://webkit.org/b/325570", "Dragging over a zoomed product image scrolls the page instead of panning the image"),
        arguments: [true, false]
    )
    func scrollAwayFromHoverZoomOpenedByTapScrollsPage(tapElsewhereFirst: Bool) async throws {
        let html = """
            <body style="margin: 0; height: 4000px;">
                <div id="source" style="position: absolute; left: 100px; top: 100px; width: 300px; height: 300px; background: linear-gradient(red, blue);"></div>
                <div id="preview" style="display: none; position: absolute; left: 500px; top: 100px; width: 300px; height: 300px; overflow: hidden;">
                    <div id="zoomImage" style="width: 900px; height: 900px; background: linear-gradient(to right, orange, purple);"></div>
                </div>
                <div id="other" style="position: absolute; left: 100px; top: 420px; width: 300px; height: 100px; background: green;"></div>
                <script>
                    const source = document.getElementById("source");
                    const preview = document.getElementById("preview");
                    const zoomImage = document.getElementById("zoomImage");
                    window.pageEvents = [];
                    for (const type of ["mousedown", "mouseup", "click"])
                        document.addEventListener(type, event => window.pageEvents.push(event.type), true);
                    document.addEventListener("mousemove", event => window.pageEvents.push(event.buttons ? "mousemove-with-buttons" : "mousemove"), true);
                    document.addEventListener("wheel", event => window.pageEvents.push(event.type), { capture: true, passive: true });
                    document.getElementById("other").addEventListener("click", () => { });
                    preview.addEventListener("click", () => { });
                    function pan(event) {
                        preview.style.display = "block";
                        const bounds = source.getBoundingClientRect();
                        zoomImage.style.transform = `translate(${-2 * (event.clientX - bounds.left)}px, ${-2 * (event.clientY - bounds.top)}px)`;
                    }
                    source.addEventListener("mouseenter", pan);
                    source.addEventListener("mousemove", pan);
                </script>
            </body>
            """

        page.backingWebView.configuration.preferences._contentChangeObserverEnabled = true

        try await page.load(html: html).wait()
        await page.waitForNextPresentationUpdate()

        let source = try await screenBounds(ofElementWithID: "source")
        let other = try await screenBounds(ofElementWithID: "other")

        await recap.play { composer in
            composer.humanTap(at: source.center, for: .seconds(0.05))
        }
        await page.waitForPendingMouseEvents()
        await page.waitForNextPresentationUpdate()

        let tapEvents = try await page.callJavaScript(returning: [String].self) { "return window.pageEvents;" }
        try #require(!tapEvents.contains("click"))

        let start: CGPoint
        if tapElsewhereFirst {
            try await Task.sleep(for: .seconds(1))
            await recap.play { composer in
                composer.humanTap(at: other.center, for: .seconds(0.05))
            }
            await page.waitForPendingMouseEvents()
            await page.waitForNextPresentationUpdate()

            let otherTapEvents = try await page.callJavaScript(returning: [String].self) { "return window.pageEvents;" }
            try #require(otherTapEvents.contains("click"))
            start = source.center
        } else {
            start = other.center
        }

        try await Task.sleep(for: .seconds(1))
        try await page.callJavaScript { "window.pageEvents = [];" }

        await recap.play { composer in
            composer.flick(
                withStart: start,
                end: CGPoint(x: start.x, y: start.y - 120),
                duration: .seconds(0.3)
            )
        }
        await page.waitForPendingMouseEvents()
        await page.waitForNextPresentationUpdate()

        let events = try await page.callJavaScript(returning: [String].self) { "return window.pageEvents;" }
        #expect(events.contains("wheel"))
        #expect(try await settledScrollPosition().y > 20)
    }

    @Test(
        .bug("https://webkit.org/b/325570", "Dragging over a zoomed product image scrolls the page instead of panning the image")
    )
    func dragInsideHoverZoomOpenedByTapPansZoom() async throws {
        let html = """
            <body style="margin: 0; height: 4000px;">
                <div id="source" style="position: absolute; left: 100px; top: 100px; width: 300px; height: 300px; background: linear-gradient(red, blue);"></div>
                <div id="preview" style="display: none; position: absolute; left: 500px; top: 100px; width: 300px; height: 300px; overflow: hidden;">
                    <div id="zoomImage" style="width: 900px; height: 900px; background: linear-gradient(to right, orange, purple);"></div>
                </div>
                <script>
                    const source = document.getElementById("source");
                    const preview = document.getElementById("preview");
                    const zoomImage = document.getElementById("zoomImage");
                    window.pageEvents = [];
                    for (const type of ["mousedown", "mouseup", "click"])
                        document.addEventListener(type, event => window.pageEvents.push(event.type), true);
                    for (const type of ["mousemove", "pointerdown", "pointermove", "pointerup", "pointercancel"])
                        document.addEventListener(type, event => window.pageEvents.push(event.buttons ? `${event.type}-with-buttons` : event.type), true);
                    document.addEventListener("wheel", event => window.pageEvents.push(event.type), { capture: true, passive: true });
                    function pan(event) {
                        preview.style.display = "block";
                        const bounds = source.getBoundingClientRect();
                        zoomImage.style.transform = `translate(${-2 * (event.clientX - bounds.left)}px, ${-2 * (event.clientY - bounds.top)}px)`;
                    }
                    preview.addEventListener("click", () => { });
                    source.addEventListener("mouseenter", pan);
                    source.addEventListener("mousemove", pan);
                    window.zoomImageTransform = () => zoomImage.style.transform;
                </script>
            </body>
            """

        page.backingWebView.configuration.preferences._contentChangeObserverEnabled = true

        try await page.load(html: html).wait()
        await page.waitForNextPresentationUpdate()

        let bounds = try await screenBounds(ofElementWithID: "source")

        await recap.play { composer in
            composer.humanTap(at: bounds.center, for: .seconds(0.05))
        }
        await page.waitForPendingMouseEvents()
        await page.waitForNextPresentationUpdate()

        let firstTapEvents = try await page.callJavaScript(returning: [String].self) { "return window.pageEvents;" }
        try #require(!firstTapEvents.contains("click"))

        func dragInsideSource(from start: CGPoint) async throws -> [String] {
            try await Task.sleep(for: .seconds(1))
            try await page.callJavaScript { "window.pageEvents = [];" }

            await recap.play { composer in
                composer.flick(
                    withStart: start,
                    end: CGPoint(x: start.x, y: start.y - 120),
                    duration: .seconds(0.3)
                )
            }
            await page.waitForPendingMouseEvents()
            await page.waitForNextPresentationUpdate()

            return try await page.callJavaScript(returning: [String].self) { "return window.pageEvents;" }
        }

        let transformBeforeDrag = try await page.callJavaScript(returning: String.self) { "return window.zoomImageTransform();" }
        let firstDragEvents = try await dragInsideSource(from: bounds.center)

        let transformAfterDrag = try await page.callJavaScript(returning: String.self) { "return window.zoomImageTransform();" }

        #expect(Set(firstDragEvents) == ["mousemove", "pointermove"])
        #expect(transformAfterDrag != transformBeforeDrag)
        #expect(try await settledScrollPosition() == .zero)

        let secondTapLocation = CGPoint(x: bounds.minX + bounds.width * 0.75, y: bounds.minY + bounds.height * 0.75)

        try await Task.sleep(for: .seconds(1))
        try await page.callJavaScript { "window.pageEvents = [];" }

        await recap.play { composer in
            composer.humanTap(at: secondTapLocation, for: .seconds(0.05))
        }
        await page.waitForPendingMouseEvents()
        await page.waitForNextPresentationUpdate()

        let secondTapEvents = try await page.callJavaScript(returning: [String].self) { "return window.pageEvents;" }
        #expect(secondTapEvents.contains("click"))
        #expect(secondTapEvents.contains("pointerdown-with-buttons"))
        #expect(secondTapEvents.contains("pointerup"))
        #expect(!secondTapEvents.contains("pointercancel"))

        let secondDragEvents = try await dragInsideSource(from: secondTapLocation)

        #expect(Set(secondDragEvents) == ["mousemove", "pointermove"])
        #expect(try await settledScrollPosition() == .zero)
    }

    @Test(
        .bug("https://webkit.org/b/325570", "Dragging over a zoomed product image scrolls the page instead of panning the image"),
        arguments: HoverOpenedByTapScrollTarget.allCases
    )
    func scrollOverHoverOpenedByTapScrollsWhenItIsNotAZoom(target: HoverOpenedByTapScrollTarget) async throws {
        let html: String
        switch target {
        case .scrollerInMenu:
            html = """
                <body style="margin: 0; height: 4000px;">
                    <div id="trigger" style="position: absolute; left: 100px; top: 100px; width: 300px; height: 40px; background: gray;">
                        <div id="menu" style="display: none; position: absolute; left: 0; top: 40px; width: 300px; height: 300px; overflow: auto;">
                            <div style="height: 2000px; background: linear-gradient(red, blue);"></div>
                        </div>
                    </div>
                    <script>
                        const trigger = document.getElementById("trigger");
                        window.pageEvents = [];
                        document.addEventListener("wheel", event => window.pageEvents.push(event.type), { capture: true, passive: true });
                        trigger.addEventListener("mouseenter", () => { document.getElementById("menu").style.display = "block"; });
                        trigger.addEventListener("click", () => { });
                        window.scrolledDistance = () => document.getElementById("menu").scrollTop;
                    </script>
                </body>
                """
        case .elementCoveringViewport:
            html = """
                <body style="margin: 0; height: 4000px;">
                    <div id="trigger" style="position: absolute; left: 0; top: 0; width: 100%; height: 2000px; background: linear-gradient(red, blue);">
                        <div id="menu" style="display: none; position: absolute; left: 100px; top: 300px; width: 300px; height: 300px; background: green;"></div>
                    </div>
                    <script>
                        const trigger = document.getElementById("trigger");
                        window.pageEvents = [];
                        document.addEventListener("wheel", event => window.pageEvents.push(event.type), { capture: true, passive: true });
                        trigger.addEventListener("mouseenter", () => { document.getElementById("menu").style.display = "block"; });
                        trigger.addEventListener("mousemove", () => { });
                        window.scrolledDistance = () => window.scrollY;
                    </script>
                </body>
                """
        }

        page.backingWebView.configuration.preferences._contentChangeObserverEnabled = true

        try await page.load(html: html).wait()
        await page.waitForNextPresentationUpdate()

        let triggerBounds = try await screenBounds(ofElementWithID: "trigger")
        let tapLocation = CGPoint(x: triggerBounds.minX + 50, y: triggerBounds.minY + 20)

        await recap.play { composer in
            composer.humanTap(at: tapLocation, for: .seconds(0.05))
        }
        await page.waitForPendingMouseEvents()
        await page.waitForNextPresentationUpdate()

        let menuBounds = try await screenBounds(ofElementWithID: "menu")
        try #require(!menuBounds.isEmpty)

        try await Task.sleep(for: .seconds(1))
        try await page.callJavaScript { "window.pageEvents = [];" }

        await recap.play { composer in
            composer.flick(
                withStart: menuBounds.center,
                end: CGPoint(x: menuBounds.center.x, y: menuBounds.center.y - 120),
                duration: .seconds(0.3)
            )
        }
        await page.waitForPendingMouseEvents()
        await page.waitForNextPresentationUpdate()
        _ = try await settledScrollPosition()

        let events = try await page.callJavaScript(returning: [String].self) { "return window.pageEvents;" }
        let scrolledDistance = try await page.callJavaScript(returning: Double.self) { "return window.scrolledDistance();" }

        #expect(events.contains("wheel"))
        #expect(scrolledDistance > 20)
    }

    @Test(
        .bug("https://webkit.org/b/324408", "A mouse drag starting just off a thin range input slider track does not move it"),
        arguments: ThinSliderDragStart.allCases
    )
    func dragOverThinRangeInputChangesValue(dragStart: ThinSliderDragStart) async throws {
        let html = """
            <style>
                input[type=range] {
                    -webkit-appearance: none;
                    border: none;
                    background-color: transparent;
                    display: block;
                    margin: 0;
                    width: 232px;
                }
                input[type=range]::-webkit-slider-runnable-track {
                    background: #888;
                    border: none;
                    height: .12rem;
                }
                input[type=range]::-webkit-slider-thumb {
                    -webkit-appearance: none;
                    border: 1px solid #333;
                    border-radius: 50%;
                    background: #fff;
                    width: 12px;
                    height: 12px;
                    margin-top: -.38rem;
                }
            </style>
            <body style="margin: 0; width: 4000px; height: 4000px;">
                <div id="slider-box" style="margin: 100px 10px 0; padding: 28px 0; width: 252px;">
                    <input id="slider" type="range" min="-4" max="4" step="0.1" value="0">
                </div>
                <script>
                    const slider = document.getElementById("slider");
                    window.sliderValue = Number(slider.value);
                    window.sliderEvents = [];
                    slider.addEventListener("input", () => { window.sliderValue = Number(slider.value); });
                    for (const type of ["mousedown", "mousemove", "mouseup"])
                        slider.addEventListener(type, event => window.sliderEvents.push(event.type));
                </script>
            </body>
            """

        try await page.load(html: html).wait()
        await page.waitForNextPresentationUpdate()

        let track = try await screenBounds(ofElementWithID: "slider")

        try await dragAcrossThinRangeInput(startingFrom: dragStart, track: track)

        #expect(try await sliderValue() > 0)
        #expect(try await sliderEvents().first == "mousedown")
        #expect(try await settledScrollPosition() == .zero)
    }

    @Test(arguments: CustomScrubberSliderPlacement.allCases)
    func dragOverCustomVideoScrubberDoesNotScroll(sliderPlacement: CustomScrubberSliderPlacement) async throws {
        let baseURL = try #require(Bundle.testResources.resourceURL)

        // Mirrors players which draw the scrubber with plain elements, handle it with mouse events
        // (listening for moves on the window once the drag starts), and provide a visually hidden
        // range input alongside it for accessibility.
        let sliderMarkup =
            "<div style='position: absolute; left: -10000px; width: 1px; height: 1px; overflow: hidden'><input type='range' min='0' max='100' value='0'></div>"
        let visibleSliderMarkup = "<input type='range' min='0' max='100' value='0' style='position: absolute; top: 20px; left: 20px;'>"

        let html = """
            <body style="margin: 0; width: 4000px; height: 4000px;">
                <div style="position: relative; width: 600px; height: 340px;">
                    <video src="video-with-audio.mp4" style="display: block; width: 100%; height: 100%"></video>
                    <div id="scrubber" style="position: absolute; left: 20px; right: 20px; bottom: 20px; height: 24px; cursor: pointer; background-color: red;"></div>
                    \(sliderPlacement == .insidePlayer ? sliderMarkup : "")
                    \(sliderPlacement == .visibleInsidePlayer ? visibleSliderMarkup : "")
                </div>
                \(sliderPlacement == .outsidePlayer ? sliderMarkup : "")
                <script>
                    window.sliderEvents = [];
                    document.getElementById("scrubber").addEventListener("mousedown", event => {
                        window.sliderEvents.push(event.type);
                        event.preventDefault();
                        window.addEventListener("mousemove", event => window.sliderEvents.push(event.type), true);
                        window.addEventListener("mouseup", event => window.sliderEvents.push(event.type), true);
                    });
                </script>
            </body>
            """
        try await page.load(html: html, baseURL: baseURL).wait()
        await page.waitForNextPresentationUpdate()

        let scrubber = try await screenBounds(ofElementWithID: "scrubber")
        // Drag leftward, so that if the gesture scrolls instead, it moves away from the pinned left edge.
        let startPoint = CGPoint(x: scrubber.minX + scrubber.width * 0.75, y: scrubber.midY)
        let endPoint = CGPoint(x: scrubber.minX + scrubber.width * 0.25, y: scrubber.midY)

        await recap.play { composer in
            composer.drag(withStart: startPoint, end: endPoint, duration: .seconds(0.2))
        }

        await page.waitForPendingMouseEvents()
        await page.waitForNextPresentationUpdate()

        if sliderPlacement == .insidePlayer {
            let events = try await sliderEvents()
            #expect(events.first == "mousedown")
            #expect(events.contains("mousemove"))
            #expect(try await settledScrollPosition() == .zero)
        } else {
            #expect(try await sliderEvents().isEmpty)
            #expect(try await settledScrollPosition() != .zero)
        }
    }

    @Test(
        .bug("rdar://193360800", "three.js canvas that steers with pointer drags does not respond to touch drags"),
        arguments: [true, false],
        [true, false]
    )
    func dragOverPointerDrivenCanvasInSubframe(vertical: Bool, canvasHandlesPointer: Bool) async throws {
        // Mirrors a WebGL demo in a same-origin iframe: a canvas filling the frame with the default
        // touch-action, pointerdown on the canvas, and pointermove/pointerup on the frame's window.
        let listeners = """
            const canvas = document.getElementById('canvas');
            canvas.addEventListener('pointerdown', e => { log.push('pointerdown'); });
            addEventListener('pointermove', e => { log.push('pointermove'); });
            addEventListener('pointerup', e => { log.push('pointerup'); });
            """
        let frameMarkup = """
            <style>html, body { margin: 0; height: 100%; overflow: hidden; } canvas { display: block; width: 100%; height: 100%; }</style>
            <canvas id='canvas'></canvas>
            <script>
                window.log = [];
                addEventListener('pointercancel', e => { log.push('pointercancel'); });
                \(canvasHandlesPointer ? listeners : "")
            </script>
            """
        let html = """
            <body style="margin: 0; width: 4000px; height: 4000px;">
                <iframe id="frame" style="display: block; border: 0; margin: 100px 0 0 100px; width: 600px; height: 340px;"></iframe>
            </body>
            """
        try await page.load(html: html).wait()
        try await page.callJavaScript(arguments: ["markup": frameMarkup]) {
            """
            const frame = document.getElementById("frame");
            const loaded = new Promise(resolve => frame.addEventListener("load", resolve, { once: true }));
            frame.srcdoc = markup;
            await loaded;
            """
        }
        await page.waitForNextPresentationUpdate()

        let frame = try await screenBounds(ofElementWithID: "frame")
        // Drag up or left, so that if the gesture scrolls instead, the page moves away from its origin.
        let start = vertical ? CGPoint(x: frame.midX, y: frame.maxY - 60) : CGPoint(x: frame.maxX - 60, y: frame.midY)
        let end = vertical ? CGPoint(x: frame.midX, y: frame.minY + 60) : CGPoint(x: frame.minX + 60, y: frame.midY)

        await recap.play { composer in
            composer.drag(withStart: start, end: end, duration: .seconds(0.5))
        }

        await page.waitForPendingMouseEvents()
        await page.waitForNextPresentationUpdate()

        let events = try await page.callJavaScript(returning: [String].self) {
            "return document.getElementById('frame').contentWindow.log;"
        }

        if canvasHandlesPointer {
            #expect(events.first == "pointerdown")
            #expect(events.filter { $0 == "pointermove" }.count >= 10)
            #expect(events.last == "pointerup")
            #expect(!events.contains("pointercancel"))
            #expect(try await settledScrollPosition() == .zero)
        } else {
            #expect(try await settledScrollPosition() != .zero)
        }
    }

    @Test(
        .bug("https://webkit.org/b/323383", "<model> element in orbit stage mode does not rotate on press drag"),
        arguments: [false, true]
    )
    func dragOverOrbitModelCausesRotation(adjustStyle: Bool) async throws {
        let modelHTML = try #require(Bundle.testResources.url(forResource: "orbit-model-page", withExtension: "html"))
        try await page.load(modelHTML).wait()
        try await waitForModelReady()

        if adjustStyle {
            try await page.callJavaScript(
                arguments: ["elementID": "model", "interactive": false],
            ) {
                """
                const touchActionValue = interactive ? "manipulation" : "none";
                const element = document.getElementById(elementID);
                element.style.touchAction = touchActionValue;
                """
            }

            await page.waitForNextPresentationUpdate()
        }

        let modelBounds = try await screenBounds(ofElementWithID: "model")
        let initialEntityTransform = try await entityTransform()
        await recap.play { composer in
            composer.drag(
                withStart: modelBounds.center,
                end: CGPoint(x: modelBounds.maxX, y: modelBounds.center.y),
                duration: .seconds(0.05),
                tapAndWait: .seconds(0.05)
            )
        }

        await page.waitForNextPresentationUpdate()
        #expect(try await entityTransformDidChange(from: initialEntityTransform))
    }

    @Test(
        .bug("rdar://176317069", "REGRESSION(312023@main): Text cannot be selected with press + drag gesture"),
        arguments: [true, false]
    )
    func holdAndDragOverTextCreatesSelection(contentEditable: Bool) async throws {
        try await loadHTML(contentEditable: contentEditable)

        let toBounds = try await screenBoundsOfText("to")
        let crazyBounds = try await screenBoundsOfText("crazy")

        try await page.callJavaScript(JavaScriptMessages.SetSelection(in: "div", offset: 0))
        await page.waitForNextPresentationUpdate()

        await recap.play { composer in
            composer.drag(
                withStart: toBounds.center,
                end: crazyBounds.center,
                duration: .seconds(1.5),
                tapAndWait: .seconds(1.0)
            )
        }

        await page.waitForNextPresentationUpdate()

        let selection = try await page.callJavaScript(JavaScriptMessages.GetSelection())

        if contentEditable {
            // In editable text the gesture moves the insertion point rather
            // than creating a range selection. Verify the caret moved away
            // from the offset 0 we set above.
            guard case .collapsed(let position) = selection else {
                Issue.record("expected a hold-and-drag to leave a collapsed selection (caret) in editable text, got \(selection)")
                return
            }
            #expect(position.container == "div")
            #expect(position.offset > 0)
        } else {
            guard case .range = selection else {
                Issue.record("expected a hold-and-drag to create a range selection in non-editable text, got \(selection)")
                return
            }
        }
    }

    @Test(
        .bug("rdar://176317069", "REGRESSION(312023@main): Text cannot be selected with press + drag gesture")
    )
    func holdAndDragOnLinkInitiatesDragAndDrop() async throws {
        let html = """
            <a id="link" href="https://webkit.org" style="font-size: 30px; display: block;">WebKit Link</a>
            """
        try await page.load(html: html).wait()

        let linkRange = try #require("WebKit Link".utf16Range(of: "WebKit Link"))
        let linkBounds = try await {
            let viewportCoordinates = try await page.callJavaScript(
                JavaScriptMessages.BoundingClientRect(in: "link", range: linkRange)
            )
            return screenBounds(ofRectInViewportCoordinates: viewportCoordinates)
        }()

        let dragEnd = CGPoint(x: linkBounds.center.x, y: linkBounds.midY + 200)

        await withSwizzledDraggingSession {
            await recap.play { composer in
                composer.drag(
                    withStart: linkBounds.center,
                    end: dragEnd,
                    duration: .seconds(1.5),
                    tapAndWait: .seconds(1.0)
                )
            }
        }

        await page.waitForNextPresentationUpdate()

        let selection = try await page.callJavaScript(JavaScriptMessages.GetSelection())
        #expect(selection == .none)
    }

    @Test
    func holdAndDragOnLinkInitiatesDragAndDropWhenContextMenuIsPrevented() async throws {
        let html = """
            <a id="link" href="https://webkit.org" style="font-size: 30px; display: block;">WebKit Link</a>
            <script>
            document.addEventListener("contextmenu", event => event.preventDefault());
            </script>
            """
        try await page.load(html: html).wait()

        let linkViewportBounds = try await page.callJavaScript(JavaScriptMessages.BoundingClientRect(elementID: "link"))
        let linkBounds = screenBounds(ofRectInViewportCoordinates: linkViewportBounds)

        let dragEnd = CGPoint(x: linkBounds.center.x, y: linkBounds.midY + 200)

        await withSwizzledDraggingSession {
            await recap.play { composer in
                composer.drag(
                    withStart: linkBounds.center,
                    end: dragEnd,
                    duration: .seconds(1.5),
                    tapAndWait: .seconds(1.0)
                )
            }
        }
    }

    @Test(
        .bug("https://webkit.org/b/324696", "Synthesized mouse events always report zero movementX|Y")
    )
    func holdAndDragOnImageReportsMovement() async throws {
        let baseURL = try #require(Bundle.testResources.resourceURL)
        let html = """
            <img id="img" src="400x400-green.png" style="display: block; margin: 50px;">
            <script>
            window.movementY = [];
            window.clientY = [];
            document.addEventListener("dragstart", event => event.preventDefault());
            document.addEventListener("mousemove", event => {
                window.movementY.push(event.movementY);
                window.clientY.push(event.clientY);
            });
            </script>
            """
        try await page.load(html: html, baseURL: baseURL).wait()

        let imgViewportBounds = try await page.callJavaScript(JavaScriptMessages.BoundingClientRect(elementID: "img"))
        let imgBounds = screenBounds(ofRectInViewportCoordinates: imgViewportBounds)

        await recap.play { composer in
            composer.drag(
                withStart: imgBounds.center,
                end: CGPoint(x: imgBounds.center.x, y: imgBounds.midY + 200),
                duration: .seconds(1.5),
                tapAndWait: .seconds(1.0)
            )
        }

        await page.waitForNextPresentationUpdate()

        let (movementY, clientY) = try await page.callJavaScript(returning: ([Double], [Double]).self) {
            """
            return [window.movementY, window.clientY];
            """
        }

        let reported = movementY.dropFirst().reduce(0, +)
        let firstClientY = try #require(clientY.first)
        let lastClientY = try #require(clientY.last)
        #expect(abs(reported - (lastClientY - firstClientY)) <= 2)
    }

    @Test
    func dragOverRangeInputChangesValueAfterPageCancelsDragStart() async throws {
        let baseURL = try #require(Bundle.testResources.resourceURL)
        let html = """
            <body style="margin: 0;">
                <img id="img" src="400x400-green.png" style="display: block; margin: 50px; width: 200px; height: 200px;">
                <input id="slider" type="range" min="0" max="10" value="0" style="display: block; margin: 50px; width: 300px;">
                <script>
                    const slider = document.getElementById("slider");
                    window.sliderValue = Number(slider.value);
                    window.sliderEvents = [];
                    slider.addEventListener("input", () => { window.sliderValue = Number(slider.value); });
                    slider.addEventListener("mousedown", event => window.sliderEvents.push(event.type));
                    document.addEventListener("dragstart", event => event.preventDefault());
                </script>
            </body>
            """
        try await page.load(html: html, baseURL: baseURL).wait()
        await page.waitForNextPresentationUpdate()

        // Dragging the image attempts to start a drag, but the page cancels dragstart.
        let imgBounds = try await screenBounds(ofElementWithID: "img")
        await recap.play { composer in
            composer.drag(
                withStart: imgBounds.center,
                end: CGPoint(x: imgBounds.center.x + 300, y: imgBounds.center.y),
                duration: .seconds(1.5),
                tapAndWait: .seconds(1.0)
            )
        }
        await page.waitForPendingMouseEvents()
        await page.waitForNextPresentationUpdate()

        // A subsequent drag should allow mouse tracking.
        let sliderBounds = try await screenBounds(ofElementWithID: "slider")
        await recap.play { composer in
            composer.drag(
                withStart: CGPoint(x: sliderBounds.minX + 10, y: sliderBounds.center.y),
                end: CGPoint(x: sliderBounds.maxX, y: sliderBounds.center.y),
                duration: .seconds(0.5),
            )
        }
        await page.waitForPendingMouseEvents()
        await page.waitForNextPresentationUpdate()

        #expect(try await sliderEvents() == ["mousedown"])
        #expect(try await sliderValue() > 0)
    }

    @Test(
        .bug("https://webkit.org/b/315155", "Gesture-driven drag-and-drop does not recognize <img> elements")
    )
    func holdAndDragOnImageInitiatesDragAndDrop() async throws {
        let baseURL = try #require(Bundle.testResources.resourceURL)
        let html = """
            <img id="img" src="400x400-green.png" style="display: block; margin: 50px;">
            """
        try await page.load(html: html, baseURL: baseURL).wait()

        let imgViewportBounds = try await page.callJavaScript(JavaScriptMessages.BoundingClientRect(elementID: "img"))
        let imgBounds = screenBounds(ofRectInViewportCoordinates: imgViewportBounds)

        let dragEnd = CGPoint(x: imgBounds.center.x, y: imgBounds.midY + 200)

        await withSwizzledDraggingSession {
            await recap.play { composer in
                composer.drag(
                    withStart: imgBounds.center,
                    end: dragEnd,
                    duration: .seconds(1.5),
                    tapAndWait: .seconds(1.0)
                )
            }
        }

        // The test succeeds if it does not timeout.
    }

    @Test(
        .bug("rdar://176317069", "REGRESSION(312023@main): Text cannot be selected with press + drag gesture")
    )
    func holdAndDragOnExistingSelectionDoesNotExtendSelection() async throws {
        let originalText = exchange(&Self.text, with: "This is an extra long sentence; here's to the crazy ones.")
        defer { Self.text = originalText }

        try await loadHTML(contentEditable: false)

        let thisRange = try #require(Self.text.utf16Range(of: "This"))
        let onesRange = try #require(Self.text.utf16Range(of: "ones"))
        let thisSelection = JavaScriptSelection.range(
            base: .init(in: "div", at: thisRange.lowerBound),
            extent: .init(in: "div", at: thisRange.upperBound)
        )
        try await page.callJavaScript(JavaScriptMessages.SetSelection(thisSelection))
        await page.waitForNextPresentationUpdate()

        let thisBounds = try await screenBoundsOfText("This")
        let onesBounds = try await screenBoundsOfText("ones")

        let dragInitiated = Future()

        let implementation: @convention(block) (NSView, NSArray, NSGestureRecognizer, AnyObject) -> NSDraggingSession? = { _, _, _, _ in
            dragInitiated.signal()
            return NSDraggingSession()
        }

        await withSwizzledObjectiveCInstanceMethod(
            replacing: NSView.self,
            name: #selector(NSView.beginDraggingSession(items:gesture:source:)),
            with: implementation
        ) {
            await recap.play { composer in
                composer.drag(
                    withStart: thisBounds.center,
                    end: onesBounds.center,
                    duration: .seconds(1.5),
                    tapAndWait: .seconds(1.5)
                )
            }

            await dragInitiated.wait()
        }

        await page.waitForNextPresentationUpdate()

        let selection = try await page.callJavaScript(JavaScriptMessages.GetSelection())

        #expect(
            selection
                != .range(
                    base: .init(in: "div", at: thisRange.lowerBound),
                    extent: .init(in: "div", at: onesRange.upperBound)
                )
        )
    }

    @Test
    func scrubbingVideoTimelineDoesNotTriggerBackNavigation() async throws {
        // Establish a back-forward history entry so that a "swipe back" gesture would have somewhere to navigate to.
        try await page.load(URL(string: "about:blank?1")).wait()

        let videoPlayerURL = try #require(Bundle.testResources.url(forResource: "playback-scrubber", withExtension: "html"))
        try await page.load(videoPlayerURL).wait()
        await page.waitForNextPresentationUpdate()

        let urlBeforeScrub = page.url
        #expect(page.backForwardList.backList.count == 1)

        let scrubberBounds = try await screenBounds(ofElementWithID: "scrubber")
        let thumbBounds = try await screenBounds(ofElementWithID: "playhead")
        let start = thumbBounds.center
        let end = CGPoint(x: scrubberBounds.maxX - 10, y: start.y)

        await recap.play { composer in
            composer.flick(withStart: start, end: end, duration: .seconds(0.5))
        }

        await page.waitForNextPresentationUpdate()

        // Allow any (incorrectly) triggered back navigation to occur before asserting it did not.
        try await Task.sleep(for: .seconds(1))

        #expect(page.url == urlBeforeScrub)
        #expect(page.backForwardList.backList.count == 1)

        let scrubbedValues = try await page.callJavaScript(returning: [Double].self) {
            "return window.scrubbedValues ?? [];"
        }
        let lastScrubbedValue = try #require(scrubbedValues.last)
        #expect(lastScrubbedValue > 0)
    }

    @Test(
        .bug("https://webkit.org/b/319256", "Trackpad swiping between spaces should not trigger back navigation")
    )
    func twoFingerHorizontalSwipeDoesNotTriggerBackNavigation() async throws {
        // Establish a back-forward history entry so that a "swipe back" gesture would have somewhere to navigate to.
        try await page.load(URL(string: "about:blank?1")).wait()

        let testURL = try #require(Bundle.testResources.url(forResource: "red", withExtension: "html"))
        try await page.load(testURL).wait()
        await page.waitForNextPresentationUpdate()
        let urlBeforeGesture = page.url

        #expect(page.backForwardList.backList.count == 1)

        let start = screenBounds(ofPointInWindowCoordinates: CGPoint(x: window.frame.width / 4, y: window.frame.height / 2))
        let end = screenBounds(ofPointInWindowCoordinates: CGPoint(x: 3 * window.frame.width / 4, y: window.frame.height / 2))

        await recap.play { composer in
            composer.flick(withStart: start, end: end, duration: .seconds(0.5), multiFinger: true)
        }

        // Allow any (incorrectly) triggered back navigation to occur before asserting it did not.
        // FIXME: Switch over to `webViewDidBeginNavigationGesture` when we adopt it for positive swipe navigation tests.
        try await Task.sleep(for: .seconds(1))

        #expect(page.url == urlBeforeGesture)
        #expect(page.backForwardList.backList.count == 1)
    }

    @Test(
        .bug("https://webkit.org/b/322776", "Swiping at pinned state should trigger page navigation")
    )
    func swipingAtPinnedStateShouldTriggerPageNavigation() async throws {
        // Establish a back-forward history entry so that a swiping would have somewhere to navigate to.
        try await page.load(URL(string: "about:blank?1")).wait()
        let firstPageURL = page.url

        let testURL = try #require(Bundle.testResources.url(forResource: "red", withExtension: "html"))
        try await page.load(testURL).wait()
        await page.waitForNextPresentationUpdate()
        let secondPageURL = page.url

        #expect(page.backForwardList.backList.count == 1)

        let start = screenBounds(ofPointInWindowCoordinates: CGPoint(x: window.frame.width / 4, y: window.frame.height / 2))
        let end = screenBounds(ofPointInWindowCoordinates: CGPoint(x: 3 * window.frame.width / 4, y: window.frame.height / 2))

        // Swipe right, back navigation.
        await recap.play { composer in
            composer.flick(withStart: start, end: end, duration: .seconds(0.5))
        }

        try await Task.sleep(for: .seconds(1))

        #expect(page.url == firstPageURL)
        #expect(page.backForwardList.backList.count == 0)
        #expect(page.backForwardList.forwardList.count == 1)

        // Swipe left, forward navigation.
        await recap.play { composer in
            composer.flick(withStart: end, end: start, duration: .seconds(0.5))
        }

        try await Task.sleep(for: .seconds(1))

        #expect(page.url == secondPageURL)
        #expect(page.backForwardList.backList.count == 1)
        #expect(page.backForwardList.forwardList.count == 0)
    }

    @Test(arguments: [Duration.zero, .seconds(1)])
    func holdAndDragOnImageSelectsEntireText(delay: Duration) async throws {
        let baseURL = try #require(Bundle.testResources.resourceURL)
        let html = """
            <img id="img" src="love-and-coffee.jpeg" style="display: block; height: 100vh; margin: 0">
            """
        try await page.load(html: html, baseURL: baseURL).wait()

        let imageViewportBounds = try await page.callJavaScript(JavaScriptMessages.BoundingClientRect(elementID: "img"))
        let imageScreenBounds = screenBounds(ofRectInViewportCoordinates: imageViewportBounds)

        await page.waitForNextPresentationUpdate()

        let responseURL = try #require(Bundle.testResources.url(forResource: "love-and-coffee-analysis", withExtension: "json"))
        let analysis = try ImageAnalysisResult(parsing: responseURL)

        let firstWord = try #require(analysis.lines.first?.children.first?.quad)
        let lastWord = try #require(analysis.lines.last?.children.last?.quad)

        let start = firstWord.center.normalized(in: imageScreenBounds)
        let end = lastWord.center.normalized(in: imageScreenBounds)

        await withMockedImageAnalyzer(response: .success(analysis), after: delay) {
            await recap.play { composer in
                composer.drag(withStart: start, end: end, duration: .seconds(1.5), tapAndWait: .seconds(1.0))
            }
        }

        let selection = try await page.callJavaScript(returning: String.self) {
            """
            return window.getSelection().toString();
            """
        }

        #expect(selection == "EVERYONE\nDESERVES\nLOVE AND\nCOFFEE")
    }

    @Test
    func holdAndDragOnImageWithoutTextInitiatesDragAndDrop() async throws {
        let baseURL = try #require(Bundle.testResources.resourceURL)
        let html = """
            <img id="img" src="400x400-green.png" style="display: block; height: 100vh; margin: 0">
            """
        try await page.load(html: html, baseURL: baseURL).wait()

        let imageViewportBounds = try await page.callJavaScript(JavaScriptMessages.BoundingClientRect(elementID: "img"))
        let imageScreenBounds = screenBounds(ofRectInViewportCoordinates: imageViewportBounds)

        await page.waitForNextPresentationUpdate()

        let dragEnd = CGPoint(x: imageScreenBounds.center.x, y: imageScreenBounds.midY + 200)

        await withMockedImageAnalyzer(response: .success(.init(lines: [])), after: .zero) {
            await withSwizzledDraggingSession {
                await recap.play { composer in
                    composer.drag(
                        withStart: imageScreenBounds.center,
                        end: dragEnd,
                        duration: .seconds(1.5),
                        tapAndWait: .seconds(1.0)
                    )
                }
            }
        }

        // The test succeeds if it does not timeout.
    }

    @Test
    func touchThatMovesBeforeImageAnalysisBeginsInitiatesDragAndDropWhileHeld() async throws {
        let baseURL = try #require(Bundle.testResources.resourceURL)
        let html = """
            <img id="img" src="400x400-green.png" style="display: block; height: 100vh; margin: 0; touch-action: none;">
            """
        try await page.load(html: html, baseURL: baseURL).wait()

        let imageViewportBounds = try await page.callJavaScript(JavaScriptMessages.BoundingClientRect(elementID: "img"))
        let imageScreenBounds = screenBounds(ofRectInViewportCoordinates: imageViewportBounds)

        await page.waitForNextPresentationUpdate()

        let start = imageScreenBounds.center
        // Any movement before the touch settles for 0.1s fails the image analysis gesture, so no analysis runs.
        let nudged = CGPoint(x: start.x, y: start.y + 3)
        let dragEnd = CGPoint(x: start.x, y: imageScreenBounds.midY + 200)

        var gestureStateAtDragStart: NSGestureRecognizer.State?

        await withMockedImageAnalyzer(response: .success(.init(lines: [])), after: .zero) {
            gestureStateAtDragStart = await withSwizzledDraggingSession {
                await recap.play { composer in
                    // Touch and hold past the drag gesture's minimum duration, then drag.
                    composer.drag(
                        withStart: start,
                        end: dragEnd,
                        duration: .seconds(1),
                        tapAndWait: .seconds(0.5),
                        movingFirstTo: nudged
                    )
                }
            }
        }

        let state = try #require(gestureStateAtDragStart)
        #expect(state == .began || state == .changed, "the drag began from a gesture in state \(state.rawValue)")
    }

    @Test
    func tappingAfterImageInEditableContentPlacesCaretAfterImage() async throws {
        let html = """
            <body style="margin: 0">
            <div id="editor" contenteditable style="font-size: 30px; padding: 20px;"><img id="img" src="400x400-green.png" style="width: 150px; height: 100px;"></div>
            </body>
            """

        let baseURL = try #require(Bundle.testResources.resourceURL)
        try await page.load(html: html, baseURL: baseURL).wait()

        try await page.callJavaScript(JavaScriptMessages.SetSelection(in: "editor", offset: 0))

        await page.waitForNextPresentationUpdate()

        let imageBounds = try await screenBounds(ofElementWithID: "img")
        let pointAfterImage = CGPoint(x: imageBounds.maxX + 50, y: imageBounds.midY)

        await recap.play { composer in
            composer.humanTap(at: pointAfterImage, for: .seconds(0.1))
        }

        await page.waitForPendingMouseEvents()
        await page.waitForNextPresentationUpdate()

        let selection = try await page.callJavaScript(JavaScriptMessages.GetSelection())
        #expect(selection == .collapsed(.init(in: "editor", at: 1)))
    }

    @Test(
        .bug("https://webkit.org/b/322453", "Clicking over <attachment> does not select the element in Mail compose"),
        arguments: [false, true],
        [false, true]
    )
    func singleTapOverAttachmentSelectsTheWholeAttachment(contentEditable: Bool, wideLayout: Bool) async throws {
        page.setWebFeature("AttachmentElementEnabled", enabled: true)
        page.setWebFeature("AttachmentWideLayoutEnabled", enabled: wideLayout)

        let html = """
            <body style="margin: 0">
            <div id="root" \(contentEditable ? "contenteditable" : "") style="font-size: 20px; padding: 20px;">\
            <div id="content">\
            <span id="before">before</span>\
            <attachment id="attachment" onclick="void(0)" title="document.ips" type="public.data" subtitle="83 KB"></attachment>\
            <span id="after">after</span>\
            </div>\
            </div>
            </body>
            """

        try await page.load(html: html).wait()

        await page.waitForNextPresentationUpdate()

        let attachmentBounds = try await screenBounds(ofElementWithID: "attachment")

        await recap.play { composer in
            composer.humanTap(at: attachmentBounds.center, for: .seconds(0.1))
        }

        await page.waitForPendingMouseEvents()
        await page.waitForNextPresentationUpdate()

        let selection = try await page.callJavaScript(JavaScriptMessages.GetSelection())
        #expect(selection == .range(base: .init(in: "before", at: 6), extent: .init(in: "after", at: 0)))
    }

    @Test(
        .bug("https://webkit.org/b/323472", "Fast flicks whose event deliveries coalesce should start momentum scrolling")
    )
    func quickFlickWithCoalescedEventDeliveriesStillFlings() async throws {
        try await loadTallDocument()
        await page.waitForNextPresentationUpdate()

        let dragDistance = 250.0
        let center = screenBounds(ofPointInWindowCoordinates: window.frame.center)
        let end = CGPoint(x: center.x, y: center.y - dragDistance)

        await recap.play { composer in
            composer.touchFrequency = coalescedFlickEventFrequency
            composer.drag(withStart: center, end: end, duration: coalescedFlickDuration, lift: false)
            composer.liftUpAtAllActivePoints()
        }

        let settled = try await settledScrollPosition()

        // The gesture itself only accounts for `dragDistance`; anything well beyond it came from momentum.
        #expect(settled.y > dragDistance * 2)
    }

    @Test(
        .bug("https://webkit.org/b/323472", "A flick that comes to rest before liftoff should not start momentum scrolling")
    )
    func quickFlickThatRestsBeforeLiftoffDoesNotFling() async throws {
        try await loadTallDocument()
        await page.waitForNextPresentationUpdate()

        let dragDistance = 250.0
        let center = screenBounds(ofPointInWindowCoordinates: window.frame.center)
        let end = CGPoint(x: center.x, y: center.y - dragDistance)

        await recap.play { composer in
            composer.touchFrequency = coalescedFlickEventFrequency
            composer.drag(withStart: center, end: end, duration: coalescedFlickDuration, lift: false)
            composer.advanceTime(0.5)
            composer.liftUpAtAllActivePoints()
        }

        let settled = try await settledScrollPosition()

        #expect(settled.y < dragDistance * 1.5)
    }

    @Test
    func flickThatRestsBeforeLiftoffDoesNotFling() async throws {
        try await loadTallDocument()
        await page.waitForNextPresentationUpdate()

        let dragDistance = 250.0
        let center = screenBounds(ofPointInWindowCoordinates: window.frame.center)
        let end = CGPoint(x: center.x, y: center.y - dragDistance)

        // Unlike the coalesced case above, this sees "changed" events, so it relies on the velocity going stale.
        await recap.play { composer in
            composer.drag(withStart: center, end: end, duration: coalescedFlickDuration, lift: false)
            composer.advanceTime(0.5)
            composer.liftUpAtAllActivePoints()
        }

        let settled = try await settledScrollPosition()

        #expect(settled.y < dragDistance * 1.5)
    }

    @Test
    func momentumScrollingDispatchesWheelEvents() async throws {
        let html = """
            <body style="margin: 0; width: 100%; height: 200000px;
                         background: repeating-linear-gradient(to bottom, blue 0 50px, white 50px 100px);">
            <script>
              window.totalWheelDeltaY = 0;
              document.addEventListener("wheel", event => totalWheelDeltaY += event.deltaY, { passive: true });
            </script>
            </body>
            """
        try await page.load(html: html).wait()
        await page.waitForNextPresentationUpdate()

        // Start low enough that the flick stays within the web view.
        let dragDistance = 200.0
        let start = screenBounds(ofPointInWindowCoordinates: CGPoint(x: window.frame.width / 2, y: window.frame.height / 4))
        let end = CGPoint(x: start.x, y: start.y - dragDistance)

        await page.withWheelEventMonitoring(expectingMomentumEnd: true) {
            await recap.play { composer in
                composer.flick(withStart: start, end: end, duration: .seconds(0.1))
            }
        }

        let settled = try await settledScrollPosition()

        // The gesture itself only accounts for `dragDistance`; anything well beyond it came from momentum.
        try #require(settled.y > dragDistance * 2, "the flick did not start momentum scrolling")

        // Momentum scrolling should be reported to the page as wheel events, just like the gesture before it.
        // Without them, the wheel events would only account for the gesture, less than half of the scroll.
        let totalWheelDeltaY = try await page.callJavaScript(returning: Double.self) {
            "return totalWheelDeltaY;"
        }
        #expect(
            abs(totalWheelDeltaY - settled.y) < settled.y * 0.1,
            "wheel events accounted for \(totalWheelDeltaY)px of a \(settled.y)px scroll"
        )
    }

    @Test
    func momentumScrollingDispatchesWheelEventsToPageHandlingScrolling() async throws {
        let html = """
            <body style="margin: 0; width: 100%; height: 200000px;
                         background: repeating-linear-gradient(to bottom, blue 0 50px, white 50px 100px);">
            <script>
              window.totalWheelDeltaY = 0;
              window.allWheelEventsWereCancelable = true;
              document.addEventListener("wheel", event => {
                  allWheelEventsWereCancelable &&= event.cancelable;
                  totalWheelDeltaY += event.deltaY;
                  event.preventDefault();
              }, { passive: false });
            </script>
            </body>
            """
        try await page.load(html: html).wait()
        await page.waitForNextPresentationUpdate()

        // Start low enough that the flick stays within the web view.
        let dragDistance = 200.0
        let start = screenBounds(ofPointInWindowCoordinates: CGPoint(x: window.frame.width / 2, y: window.frame.height / 4))
        let end = CGPoint(x: start.x, y: start.y - dragDistance)

        await page.withWheelEventMonitoring(expectingMomentumEnd: true) {
            await recap.play { composer in
                composer.flick(withStart: start, end: end, duration: .seconds(0.1))
            }
        }

        let settled = try await settledScrollPosition()
        #expect(settled.y == 0)

        // A page that handles scrolling itself should be told about momentum.
        // The gesture itself only accounts for `dragDistance`; anything well beyond it came from momentum.
        let totalWheelDeltaY = try await page.callJavaScript(returning: Double.self) {
            "return totalWheelDeltaY;"
        }
        #expect(totalWheelDeltaY > dragDistance * 2, "wheel events only accounted for \(totalWheelDeltaY)px")

        let allWheelEventsWereCancelable = try await page.callJavaScript(returning: Bool.self) {
            "return allWheelEventsWereCancelable;"
        }
        #expect(allWheelEventsWereCancelable)
    }

    @Test(.disabled("This test takes an unavoidable ~10 seconds to run"))
    func consecutiveQuickFlicksAccelerateScrolling() async throws {
        let center = screenBounds(ofPointInWindowCoordinates: window.frame.center)
        let down = CGPoint(x: center.x, y: center.y - 250)
        let up = CGPoint(x: center.x, y: center.y + 250)

        func finalFlingDistance(flicks count: Int, reverseLast: Bool = false) async throws -> Double {
            try await loadTallDocument()
            await page.waitForNextPresentationUpdate()

            await recap.play { composer in
                for i in 0..<count {
                    let isLast = i == count - 1
                    composer.flick(withStart: center, end: (isLast && reverseLast) ? up : down, duration: .seconds(0.08))
                    if !isLast {
                        composer.advanceTime(0.05)
                    }
                }
            }

            let flingStart = try await page.callJavaScript(JavaScriptMessages.ScrollPosition()).y
            let settled = try await settledScrollPosition()
            return abs(settled.y - flingStart)
        }

        let single = try await finalFlingDistance(flicks: 1) // count 1 -> multiplier 1
        let accelerated = try await finalFlingDistance(flicks: 6) // final count 5 -> ~5x
        let reversed = try await finalFlingDistance(flicks: 6, reverseLast: true) // reversal resets -> ~1x

        // Accelerated final fling travels far beyond an unaccelerated one (actual ratio ~5x).
        #expect(accelerated > single * 2)
        // Reversing the final swipe resets the chain, so that fling is not accelerated.
        #expect(accelerated > reversed * 2)
    }

    @Test
    func diagonalScrollMovesBothAxes() async throws {
        try await loadScrollableGrid()
        await page.waitForNextPresentationUpdate()

        try await page.callJavaScript { "window.scrollTo(2000, 8000);" }
        await page.waitForNextPresentationUpdate()
        let start = try await page.callJavaScript(JavaScriptMessages.ScrollPosition())

        let center = screenBounds(ofPointInWindowCoordinates: window.frame.center)
        await recap.play { composer in
            // ~45°: neither axis is locked out.
            composer.flick(
                withStart: center,
                end: CGPoint(x: center.x - 250, y: center.y - 250),
                duration: .seconds(0.3)
            )
        }
        await page.waitForNextPresentationUpdate()

        let end = try await settledScrollPosition()

        #expect(end.x - start.x > 20)
        #expect(end.y - start.y > 20)
    }

    @Test(
        .bug("https://webkit.org/b/324361", "Diagonal rubber-banding doesn't work, snaps to a single axis")
    )
    func diagonalPullAtCornerRubberBandsBothAxesWhenMagnified() async throws {
        try await loadScrollableGrid()
        page.magnification = 2
        try await page.callJavaScript { "window.scrollTo(0, 0);" }
        await page.waitForNextPresentationUpdate()

        try await startRecordingMinimumSeenScrollOffset()
        await diagonallyPullPastTopLeftCorner()

        let minimumOffset = try await minimumSeenScrollOffset()

        #expect(minimumOffset.x < -10)
        #expect(minimumOffset.y < -10)
    }

    @Test
    func diagonalPullAtCornerDoesNotRubberBandHorizontallyWhenUnmagnified() async throws {
        try await loadScrollableGrid()
        await page.waitForNextPresentationUpdate()

        try await startRecordingMinimumSeenScrollOffset()
        await diagonallyPullPastTopLeftCorner()

        // Unmagnified, the horizontal axis controls history swipe, so only the vertical axis stretches.
        let minimumOffset = try await minimumSeenScrollOffset()

        #expect(minimumOffset.x == 0)
        #expect(minimumOffset.y < -10)
    }

    @Test
    func shallowScrollLocksToHorizontalAxis() async throws {
        try await loadScrollableGrid()
        await page.waitForNextPresentationUpdate()

        try await page.callJavaScript { "window.scrollTo(2000, 8000);" }
        await page.waitForNextPresentationUpdate()
        let start = try await page.callJavaScript(JavaScriptMessages.ScrollPosition())

        let center = screenBounds(ofPointInWindowCoordinates: window.frame.center)
        await recap.play { composer in
            // ~7°: the vertical component is suppressed.
            composer.flick(
                withStart: center,
                end: CGPoint(x: center.x - 250, y: center.y - 30),
                duration: .seconds(0.3)
            )
        }
        await page.waitForNextPresentationUpdate()

        let end = try await settledScrollPosition()

        #expect(end.x - start.x > 20)
        #expect(abs(end.y - start.y) < 1)
    }

    @Test(
        .bug("https://webkit.org/b/321650", "Certain diagonal scrolls should be able to bypass directional locking")
    )
    func diagonalTwoFingerSwipeScrollsBothAxes() async throws {
        try await loadScrollableGrid()
        await page.waitForNextPresentationUpdate()

        try await page.callJavaScript { "window.scrollTo(2000, 8000);" }
        await page.waitForNextPresentationUpdate()
        let start = try await page.callJavaScript(JavaScriptMessages.ScrollPosition())

        let center = screenBounds(ofPointInWindowCoordinates: window.frame.center)
        await recap.play { composer in
            composer.flick(
                withStart: center,
                end: CGPoint(x: center.x - 250, y: center.y - 80),
                duration: .seconds(0.3),
                multiFinger: true
            )
        }
        await page.waitForNextPresentationUpdate()

        let end = try await settledScrollPosition()

        #expect(end.x - start.x > 20)
        #expect(end.y - start.y > 20)
    }

    @Test
    func steepScrollLocksToVerticalAxis() async throws {
        try await loadScrollableGrid()
        await page.waitForNextPresentationUpdate()

        try await page.callJavaScript { "window.scrollTo(2000, 8000);" }
        await page.waitForNextPresentationUpdate()
        let start = try await page.callJavaScript(JavaScriptMessages.ScrollPosition())

        let center = screenBounds(ofPointInWindowCoordinates: window.frame.center)
        await recap.play { composer in
            // ~7° from vertical: the horizontal component is suppressed.
            composer.flick(
                withStart: center,
                end: CGPoint(x: center.x - 30, y: center.y - 250),
                duration: .seconds(0.3)
            )
        }
        await page.waitForNextPresentationUpdate()

        let end = try await settledScrollPosition()

        #expect(end.y - start.y > 20)
        #expect(abs(end.x - start.x) < 1)
    }

    @Test
    func scrollCatchingMomentumCanChangeAxis() async throws {
        try await loadScrollableGrid()
        await page.waitForNextPresentationUpdate()

        try await page.callJavaScript { "window.scrollTo(2000, 8000);" }
        await page.waitForNextPresentationUpdate()

        let center = screenBounds(ofPointInWindowCoordinates: window.frame.center)

        await recap.play { composer in
            composer.flick(withStart: center, end: CGPoint(x: center.x - 250, y: center.y), duration: .seconds(0.08))
        }
        await page.waitForNextPresentationUpdate()

        let after = try await page.callJavaScript(JavaScriptMessages.ScrollPosition())

        await recap.play { composer in
            composer.flick(withStart: center, end: CGPoint(x: center.x, y: center.y - 250), duration: .seconds(0.3))
        }
        await page.waitForNextPresentationUpdate()

        let end = try await settledScrollPosition()
        #expect(end.y - after.y > 20)
    }

    @Test
    func shallowScrollOnVerticalOnlyPageStillScrollsVertically() async throws {
        try await loadScrollableText()
        await page.waitForNextPresentationUpdate()

        try await page.callJavaScript { "window.scrollTo(0, 1000);" }
        await page.waitForNextPresentationUpdate()
        let start = try await page.callJavaScript(JavaScriptMessages.ScrollPosition())

        let center = screenBounds(ofPointInWindowCoordinates: window.frame.center)
        await recap.play { composer in
            // ~18°: shallow enough to be inside the horizontal lock band, but the page can't scroll
            // horizontally, so that branch is skipped. The drag is not steep enough for the vertical
            // branch either, so no lock is taken at all and both components flow — which is what lets
            // the vertical one scroll here.
            composer.flick(
                withStart: center,
                end: CGPoint(x: center.x - 250, y: center.y - 80),
                duration: .seconds(0.3)
            )
        }
        await page.waitForNextPresentationUpdate()

        let end = try await settledScrollPosition()
        #expect(end.y - start.y > 20)
    }

    @Test
    func scrollEndingOnHoverTargetDoesNotActivateIt() async throws {
        try await loadFixedHoverBar(installWheelListener: true)
        try await establishElementUnderMouse(byTappingElementWithID: "anchor")

        let barBounds = try await screenBounds(ofElementWithID: "bar")
        let start = screenBounds(ofPointInWindowCoordinates: CGPoint(x: window.frame.midX, y: 40))
        let end = barBounds.center

        try await observeBoundaryEvents(onElementWithID: "bar")
        try await performScroll(from: start, to: end)

        let actual = try await page.callJavaScript(JavaScriptMessages.EventLog())
        #expect(actual.isEmpty)
    }

    @Test
    func scrollBeginningOnHoverTargetDoesNotActivateIt() async throws {
        try await loadFixedHoverBar(installWheelListener: false)
        try await establishElementUnderMouse(byTappingElementWithID: "anchor")

        let barBounds = try await screenBounds(ofElementWithID: "bar")
        let end = screenBounds(ofPointInWindowCoordinates: CGPoint(x: window.frame.midX, y: 560))

        try await observeBoundaryEvents(onElementWithID: "bar")
        try await performScroll(from: barBounds.center, to: end)

        // The touch that begins the scroll is reported to the bar, and canceled once it scrolls, so the bar sees the
        // pointer come and go. The mouse's hover state must not follow it there.
        let actual = try await page.callJavaScript(JavaScriptMessages.EventLog())
        #expect(actual.map(\.type) == [.pointerover, .pointerout])
    }

    @Test
    func scrollDoesNotMoveHoverWhileCursorRests() async throws {
        try await loadFixedHoverBar(installWheelListener: true)
        try await establishElementUnderMouse(byRestingCursorOnElementWithID: "anchor")

        let barBounds = try await screenBounds(ofElementWithID: "bar")
        let start = screenBounds(ofPointInWindowCoordinates: CGPoint(x: window.frame.midX, y: 40))
        let end = barBounds.center

        try await observeBoundaryEvents(onElementWithID: "bar")
        try await performScroll(from: start, to: end)

        let actual = try await page.callJavaScript(JavaScriptMessages.EventLog())
        #expect(actual.isEmpty)
    }

    @Test(arguments: [false, true])
    func draggingTextAreaRespectsResizeProperty(canResize: Bool) async throws {
        try await loadTextArea(canResize: canResize)

        let textAreaBoundsBefore = try await screenBoundsOfTextArea()
        let dragStart = CGPoint(x: textAreaBoundsBefore.maxX - 2, y: textAreaBoundsBefore.maxY - 2)
        let dragEnd = CGPoint(x: dragStart.x + 50, y: dragStart.y + 50)

        await recap.play { composer in
            composer.drag(
                withStart: dragStart,
                end: dragEnd,
                duration: .seconds(0.1),
                tapAndWait: .seconds(0.1)
            )
        }

        await page.waitForNextPresentationUpdate()

        let textAreaSizeBefore = textAreaBoundsBefore.size
        let textAreaSizeAfter = try await screenBoundsOfTextArea().size

        if canResize {
            #expect(textAreaSizeBefore != textAreaSizeAfter)
        } else {
            #expect(textAreaSizeBefore == textAreaSizeAfter)
        }
    }

    @Test(
        .bug("https://webkit.org/b/334676", "Magnification gesture origin jumps when one of its two fingers lifts before the other")
    )
    func liftingOneFingerBeforeTheOtherDoesNotMoveTheMagnifiedPage() async throws {
        let liftedTogether = try await magnificationAnchorAfterPinchOut(staggeredLift: false)
        let liftedOneAfterTheOther = try await magnificationAnchorAfterPinchOut(staggeredLift: true)

        #expect(abs(liftedOneAfterTheOther.x - liftedTogether.x) < 5)
        #expect(abs(liftedOneAfterTheOther.y - liftedTogether.y) < 5)
    }
}

private let coalescedFlickEventFrequency = 20
private let coalescedFlickDuration = Duration.seconds(0.1)

private struct PresentedMenuItem: Sendable, Equatable {
    let title: String
    let isEnabled: Bool
}

/// Captures the items of the context menu that `body` presents instead of showing it.
///
/// Then runs `whileMenuIsOpen`, and chooses the item titled `itemTitle`, if any, as if it were picked from the menu.
/// When `waitingForMenu` is false, only a menu that `body` has presented by the time it returns is captured, and no
/// items are returned if there is none.
@discardableResult
nonisolated(nonsending) private func withSwizzledContextMenu(
    waitingForMenu: Bool = true,
    choosingItemTitled itemTitle: String? = nil,
    whileMenuIsOpen: () async -> Void = {},
    perform body: () async -> Void
) async -> [PresentedMenuItem] {
    typealias CompletionHandler = @convention(block) () -> Void
    typealias ObjCImplementation =
        @MainActor @convention(block) (
            NSMenu.Type, NSMenu, _NSViewMenuContext, NSView, CompletionHandler?
        ) -> Void

    let future = Future()
    let presentedMenu = PresentedContextMenu()

    let implementation: ObjCImplementation = { _, menu, _, _, completion in
        presentedMenu.open(menu, completion: completion)

        future.signal()
    }

    await withSwizzledObjectiveCClassMethod(
        class: NSMenu.self,
        replacing: #selector(NSMenu._popUpContextMenu(_:with:for:) as (NSMenu, _NSViewMenuContext, NSView) async -> Void),
        with: implementation
    ) {
        await body()

        if waitingForMenu {
            await future.wait()
        }

        await whileMenuIsOpen()

        await presentedMenu.close(choosingItemTitled: itemTitle)
    }

    return await presentedMenu.items
}

@MainActor
private final class PresentedContextMenu {
    private(set) var items: [PresentedMenuItem] = []
    private var menu: NSMenu?
    private var completion: (() -> Void)?

    nonisolated init() {
    }

    func open(_ menu: NSMenu, completion: (() -> Void)?) {
        self.menu = menu
        self.completion = completion
        items = menu.items.filter { !$0.isSeparatorItem }.map { PresentedMenuItem(title: $0.title, isEnabled: $0.isEnabled) }
    }

    func close(choosingItemTitled itemTitle: String?) {
        if let itemTitle, let menu, let index = menu.items.firstIndex(where: { $0.title == itemTitle }) {
            menu.performActionForItem(at: index)
        }

        completion?()

        menu = nil
        completion = nil
    }
}

@discardableResult
nonisolated(nonsending) private func withSwizzledDraggingSession(perform body: () async -> Void) async -> NSGestureRecognizer.State? {
    typealias ObjCImplementation = @convention(block) (NSView, NSArray, NSGestureRecognizer, AnyObject) -> NSDraggingSession?

    let dragInitiated = Future()
    let gestureState = Mutex<NSGestureRecognizer.State?>(nil)

    let implementation: ObjCImplementation = { _, _, gesture, _ in
        let state = MainActor.assumeIsolated { gesture.state }
        gestureState.withLock { $0 = state }
        dragInitiated.signal()
        return NSDraggingSession()
    }

    await withSwizzledObjectiveCInstanceMethod(
        replacing: NSView.self,
        name: #selector(NSView.beginDraggingSession(items:gesture:source:)),
        with: implementation
    ) {
        await body()

        await dragInitiated.wait()
    }

    return gestureState.withLock { $0 }
}

private final class SpellCheckerStub: Sendable {
    let misspelledWord: String
    let guesses: [String]
    private let learnedWordsStorage = Mutex<[String]>([])

    init(misspelledWord: String, guesses: [String]) {
        self.misspelledWord = misspelledWord
        self.guesses = guesses
    }

    var learnedWords: [String] {
        learnedWordsStorage.withLock { $0 }
    }

    fileprivate func recordLearnedWord(_ word: String) {
        learnedWordsStorage.withLock { $0.append(word) }
    }
}

nonisolated(nonsending) private func withSpellChecker(_ stub: SpellCheckerStub, perform body: () async -> Void) async {
    typealias CheckString =
        @convention(block) (AnyObject, NSString, NSRange, NSTextCheckingTypes, NSDictionary?, Int, Int, Int) -> NSArray
    typealias GuessesForWordRange = @convention(block) (AnyObject, NSRange, NSString, NSString?, Int) -> NSArray
    typealias LearnWord = @convention(block) (AnyObject, NSString) -> Void

    let checkString: CheckString = { _, string, _, types, _, _, _, _ in
        let misspelledRange = string.range(of: stub.misspelledWord)
        guard misspelledRange.location != NSNotFound, types & NSTextCheckingResult.CheckingType.spelling.rawValue != 0 else {
            return [] as NSArray
        }
        return [NSTextCheckingResult.spellCheckingResult(range: misspelledRange)] as NSArray
    }

    let guessesForWordRange: GuessesForWordRange = { _, _, _, _, _ in
        stub.guesses as NSArray
    }

    let learnWord: LearnWord = { _, word in
        stub.recordLearnedWord(word as String)
    }

    await withSwizzledObjectiveCInstanceMethod(
        replacing: NSSpellChecker.self,
        name: NSSelectorFromString("checkString:range:types:options:inSpellDocumentWithTag:orthography:wordCount:"),
        with: checkString
    ) {
        await withSwizzledObjectiveCInstanceMethod(
            replacing: NSSpellChecker.self,
            name: NSSelectorFromString("guessesForWordRange:inString:language:inSpellDocumentWithTag:"),
            with: guessesForWordRange
        ) {
            await withSwizzledObjectiveCInstanceMethod(
                replacing: NSSpellChecker.self,
                name: NSSelectorFromString("learnWord:"),
                with: learnWord
            ) {
                await body()
            }
        }
    }
}

extension ImageAnalysisResult.Quad {
    fileprivate var center: CGPoint {
        let x = (topLeft.x + topRight.x + bottomLeft.x + bottomRight.x) / 4.0
        let y = (topLeft.y + topRight.y + bottomLeft.y + bottomRight.y) / 4.0
        return CGPoint(x: x, y: y)
    }
}

extension CGPoint {
    fileprivate func normalized(in rect: CGRect) -> CGPoint {
        CGPoint(x: rect.minX + x * rect.width, y: rect.minY + y * rect.height)
    }
}

extension MacTouchSupportTests.Basic {
    @discardableResult
    private func dragAcrossSlider(
        useNativeWidget: Bool,
        verticalTravelFraction: Double = 0,
        holdDuration: Duration = .seconds(0.5)
    ) async throws -> String {
        let elementID = useNativeWidget ? "native-slider" : "custom-slider"

        let customHTML = try #require(Bundle.testResources.url(forResource: "custom-slider", withExtension: "html"))
        try await page.load(customHTML).wait()

        await page.waitForNextPresentationUpdate()

        try await page.callJavaScript(
            arguments: ["elementID": "custom-slider", "interactive": false],
        ) {
            """
            const touchActionValue = interactive ? "manipulation" : "none";
            const element = document.getElementById(elementID);
            element.style.touchAction = touchActionValue;
            """
        }

        await page.waitForNextPresentationUpdate()

        let sliderBounds = try await page.callJavaScript(JavaScriptMessages.BoundingClientRect(elementID: elementID))
        let convertedSliderBounds = screenBounds(ofRectInViewportCoordinates: sliderBounds)

        let start = convertedSliderBounds.center
        let end = CGPoint(
            x: convertedSliderBounds.maxX,
            y: convertedSliderBounds.center.y + convertedSliderBounds.height * verticalTravelFraction
        )

        await recap.play { composer in
            composer.drag(withStart: start, end: end, duration: .seconds(1.5), tapAndWait: holdDuration)
        }

        await page.waitForNextPresentationUpdate()

        return elementID
    }

    private func sliderValue(elementID: String, useNativeWidget: Bool) async throws -> Double {
        try await page.callJavaScript(
            returning: Double.self,
            arguments: ["elementID": elementID, "useNativeWidget": useNativeWidget]
        ) {
            """
            if (useNativeWidget) {
                return Number(document.getElementById(elementID).value);
            } else {
                return Number(document.getElementById(elementID).getAttribute("aria-valuenow"));
            }
            """
        }
    }

    private func contextMenuEventCountAfterTappingTwice(at point: CGPoint) async throws -> Int {
        try await page.callJavaScript {
            """
            window.contextMenuEventCount = 0;
            document.addEventListener("contextmenu", event => {
                window.contextMenuEventCount++;
                event.preventDefault();
            });
            """
        }

        await recap.play { composer in
            composer.humanTap(at: point, for: .seconds(0.05))
            composer.advanceTime(1)
            composer.humanTap(at: point, for: .seconds(0.05))
        }

        // A tap at the caret presents the context menu only once a double tap is no longer possible.
        try await Task.sleep(for: .seconds(1))

        await page.waitForPendingMouseEvents()
        await page.waitForNextPresentationUpdate()

        return try await page.callJavaScript(returning: Int.self) {
            "return window.contextMenuEventCount;"
        }
    }

    private func pointJustInsideEndOfText(_ text: String) async throws -> CGPoint {
        let bounds = try await screenBoundsOfText(text)
        return CGPoint(x: bounds.maxX - 2, y: bounds.midY)
    }

    private func contextMenuAfterTappingTwiceInMisspelledWord(
        at point: CGPoint,
        spellChecker: SpellCheckerStub,
        choosingItemTitled itemTitle: String? = nil,
        whileMenuIsOpen: () async -> Void = {}
    ) async throws -> (caretSelection: JavaScriptSelection, menuItems: [PresentedMenuItem]) {
        await recap.play { composer in
            composer.humanTap(at: point, for: .seconds(0.05))
        }

        await page.waitForPendingMouseEvents()
        await page.waitForNextPresentationUpdate()

        let caretSelection = try await page.callJavaScript(JavaScriptMessages.GetSelection())
        guard case .collapsed = caretSelection else {
            Issue.record("expected the tap to place the caret, got \(caretSelection)")
            return (caretSelection, [])
        }

        // Wait until the next tap can no longer complete a double tap.
        try await Task.sleep(for: .seconds(1))

        var menuItems: [PresentedMenuItem] = []
        await withSpellChecker(spellChecker) {
            menuItems = await withSwizzledContextMenu(choosingItemTitled: itemTitle, whileMenuIsOpen: whileMenuIsOpen) {
                await recap.play { composer in
                    composer.humanTap(at: point, for: .seconds(0.05))
                }
            }

            await page.waitForNextPresentationUpdate()
        }

        return (caretSelection, menuItems)
    }

    private func waitForVideoToLoadData(elementID: String) async throws {
        try await page.callJavaScript(arguments: ["elementID": elementID]) {
            """
            const video = document.getElementById(elementID);
            if (video.readyState >= HTMLMediaElement.HAVE_CURRENT_DATA)
                return;

            await new Promise((resolve, reject) => {
                video.addEventListener("loadeddata", resolve, { once: true });
                video.addEventListener("error", () => reject(new Error(`Failed to load video: ${video.error?.message}`)), { once: true });
            });
            """
        }
    }

    private func waitForModelReady() async throws {
        try await page.callJavaScript(
            """
            await document.getElementById("model").ready;
            """
        )
    }

    private func loadSVGDragSlider(_ variant: SVGSliderVariant) async throws {
        let base = try #require(Bundle.testResources.url(forResource: "svg-drag-slider", withExtension: "html"))
        let url = base.appending(queryItems: [URLQueryItem(name: "variant", value: variant.queryValue)])
        try await page.load(url).wait()
        await page.waitForNextPresentationUpdate()
    }

    struct SVGSliderVariant: Sendable, Equatable, CustomTestStringConvertible {
        let queryValue: String

        let testDescription: String

        static let plain = Self(queryValue: "plain", testDescription: "plain")

        /// `cursor: ew-resize`.
        static let directionalCursor = Self(queryValue: "cursor", testDescription: "directional cursor")

        /// `role="slider"`.
        static let ariaRoleOnShape = Self(queryValue: "role-on-shape", testDescription: "ARIA role on shape")

        /// The only invalid combination we want to filter out: .plain + !isStyleAdjusted
        static let dragCases: [(Self, Bool, SVGSliderDragStart)] = {
            var cases: [(Self, Bool, SVGSliderDragStart)] = []

            for variant in [Self.directionalCursor, .ariaRoleOnShape, .plain] {
                for isStyleAdjusted in [false, true] where variant != .plain || isStyleAdjusted {
                    for dragStart in SVGSliderDragStart.allCases {
                        cases.append((variant, isStyleAdjusted, dragStart))
                    }
                }
            }

            return cases
        }()
    }

    enum SVGSliderDragStart: Sendable, CaseIterable, CustomTestStringConvertible {
        case onHandle

        case onTrack

        var fractionAcrossSlider: Double {
            switch self {
            case .onHandle: 0.5
            case .onTrack: 0.25
            }
        }

        var testDescription: String {
            switch self {
            case .onHandle: "from handle"
            case .onTrack: "from track"
            }
        }
    }

    private func expectDragReachesContent(startingFrom start: SVGSliderDragStart) async throws {
        try await dragAcrossSVGSlider(from: start)

        let value = try await sliderValue()
        let events = try await sliderEvents()
        let scroll = try await settledScrollPosition()

        #expect(value == 0)
        #expect(scroll == .zero)

        #expect(events.first == "mousedown")
        #expect(events.last == "mouseup")
        #expect(Set(events) == ["mousedown", "mousemove", "mouseup"])
    }

    private func dragAcrossSVGSlider(from start: SVGSliderDragStart) async throws {
        let bounds = try await screenBounds(ofElementWithID: "slider")

        await recap.play { composer in
            composer.drag(
                withStart: CGPoint(x: bounds.minX + bounds.width * start.fractionAcrossSlider, y: bounds.center.y),
                end: CGPoint(x: bounds.minX, y: bounds.center.y),
                duration: .seconds(0.2),
                tapAndWait: .seconds(0.2)
            )
        }

        await page.waitForPendingMouseEvents()
        await page.waitForNextPresentationUpdate()
    }

    enum CustomScrubberSliderPlacement: Sendable, CaseIterable {
        case absent
        case insidePlayer
        case visibleInsidePlayer
        case outsidePlayer
    }

    enum PDFPresentation: Sendable, CaseIterable {
        case document
        case embed
        case embedInScrolledPage
    }

    enum HoverOpenedByTapScrollTarget: Sendable, CaseIterable {
        case scrollerInMenu

        case elementCoveringViewport
    }

    enum HoverZoomStyle: String, Sendable, CaseIterable {
        case overlay

        case lens
    }

    enum HoverZoomPanDirection: Sendable, CaseIterable {
        case vertical

        case horizontal

        static let distance: CGFloat = 120

        func end(from start: CGPoint) -> CGPoint {
            switch self {
            case .vertical: CGPoint(x: start.x, y: start.y - Self.distance)
            case .horizontal: CGPoint(x: start.x - Self.distance, y: start.y)
            }
        }
    }

    enum ThinSliderDragStart: Sendable, CaseIterable {
        case onTrack

        case justAbove

        case justBelow

        static let nearMiss: CGFloat = 6

        static let fractionAcrossTrack: CGFloat = 0.8

        func startY(forTrack track: CGRect) -> CGFloat {
            switch self {
            case .onTrack: track.midY
            case .justAbove: track.minY - Self.nearMiss
            case .justBelow: track.maxY + Self.nearMiss
            }
        }
    }

    private func dragAcrossThinRangeInput(
        startingFrom start: ThinSliderDragStart,
        track: CGRect
    ) async throws {
        let startPoint = CGPoint(
            x: track.minX + track.width * ThinSliderDragStart.fractionAcrossTrack,
            y: start.startY(forTrack: track)
        )
        let endPoint = CGPoint(x: track.maxX, y: startPoint.y)

        await recap.play { composer in
            composer.drag(withStart: startPoint, end: endPoint, duration: .seconds(0.2))
        }

        await page.waitForPendingMouseEvents()
        await page.waitForNextPresentationUpdate()
    }

    private func sliderValue() async throws -> Double {
        try await page.callJavaScript(returning: Double.self) {
            """
            return window.sliderValue;
            """
        }
    }

    private func sliderEvents() async throws -> [String] {
        try await page.callJavaScript(returning: [String].self) {
            """
            return window.sliderEvents;
            """
        }
    }

    private func entityTransform() async throws -> [Double] {
        try await page.callJavaScript(returning: [Double].self) {
            """
            return [...document.getElementById("model").entityTransform.toFloat64Array()];
            """
        }
    }

    private func entityTransformDidChange(from initialEntityTransform: [Double]) async throws -> Bool {
        try await page.callJavaScript(
            returning: Bool.self,
            arguments: ["initialEntityTransform": initialEntityTransform]
        ) {
            """
            const model = document.getElementById("model");
            const changed = () => [...model.entityTransform.toFloat64Array()]
                .some((value, index) => value !== initialEntityTransform[index]);

            const deadline = performance.now() + 5000;
            while (!changed()) {
                if (performance.now() > deadline)
                    return false;
                await new Promise(requestAnimationFrame);
            }

            return true;
            """
        }
    }

    private func loadScrollableText() async throws {
        let lines = (0..<100)
            .reversed()
            .map { "<p id='line\($0)'>\($0) bottles of beer on the wall</p>" }
            .joined(separator: "\n")

        let html = """
            <div id="text" style="font-size: 60px; margin: 0;">\(lines)</div>
            """
        try await page.load(html: html).wait()
    }

    // The field renders its value in a shadow tree that JavaScript cannot reach, so `#ruler` lays out
    // the same text identically and stands in for it when measuring where a word sits on screen.
    private func loadTextField(clickHandler: Bool = false, readOnly: Bool = false) async throws {
        let clickHandlerMarkup = clickHandler ? "onclick='void(0)'" : ""
        let readOnlyMarkup = readOnly ? "readonly" : ""
        let sharedStyle =
            "appearance: none; display: block; font: 30px monospace; margin: 0; border: none; padding: 0; width: 700px; white-space: pre;"

        let html = """
            <body style="margin: 0">
            <input id="input" type="text" value="\(Self.text)" \(clickHandlerMarkup) \(readOnlyMarkup) style="\(sharedStyle)">
            <div id="ruler" style="\(sharedStyle)">\(Self.text)</div>
            </body>
            """

        try await page.load(html: html).wait()
    }

    private func loadTextArea(canResize: Bool = true) async throws {
        let style =
            "appearance: none; display: block; font: 30px monospace; margin: 0; border: none; padding: 0; width: 700px; height: 300px;\(canResize ? "" : " resize: none;")"

        let html = """
            <body style="margin: 0">
            <textarea id="textarea" style="\(style)">\(Self.text)</textarea>
            </body>
            """

        try await page.load(html: html).wait()
    }

    private func screenBoundsOfTextArea() async throws -> CGRect {
        let viewportBounds = try await page.callJavaScript(
            JavaScriptMessages.BoundingClientRect(elementID: "textarea")
        )
        return screenBounds(ofRectInViewportCoordinates: viewportBounds)
    }

    private func screenBoundsOfTextFieldText(_ text: String) async throws -> CGRect {
        let range = try #require(Self.text.utf16Range(of: text))

        let rulerCoordinates = try await page.callJavaScript(JavaScriptMessages.BoundingClientRect(in: "ruler", range: range))
        let rulerBounds = screenBounds(ofRectInViewportCoordinates: rulerCoordinates)
        let fieldBounds = try await screenBounds(ofElementWithID: "input")

        return CGRect(x: rulerBounds.minX, y: fieldBounds.minY, width: rulerBounds.width, height: fieldBounds.height)
    }

    private func magnificationAnchorAfterPinchOut(staggeredLift: Bool) async throws -> CGPoint {
        try await loadScrollableGrid()
        page.magnification = 1
        try await page.callJavaScript { "window.scrollTo(0, 0);" }
        await page.waitForNextPresentationUpdate()

        let center = screenBounds(ofPointInWindowCoordinates: window.frame.center)
        await recap.play { composer in
            composer.pinchOpen(
                withStart: CGPoint(x: center.x - 50, y: center.y),
                end: CGPoint(x: center.x + 50, y: center.y),
                spreadBy: 60,
                duration: .seconds(0.5)
            )
            if staggeredLift {
                composer.advanceTime(0.05)
                composer.liftUpActivePoints(byIndex: [1])
                composer.advanceTime(0.1)
            }
            composer.liftUpAtAllActivePoints()
        }
        try await waitForCondition("the magnification to be committed") {
            try await page.callJavaScript(returning: Bool.self) { "return visualViewport.scale > 1;" }
        }

        let anchor = try await page.callJavaScript(returning: [Double].self) {
            """
            const scale = visualViewport.scale;
            return [scale, visualViewport.pageLeft * scale / (scale - 1), visualViewport.pageTop * scale / (scale - 1)];
            """
        }
        try #require(anchor.count == 3)
        try #require(anchor[0] > 1.2)
        return CGPoint(x: anchor[1], y: anchor[2])
    }

    private func loadScrollableGrid() async throws {
        let html = """
            <body style="margin: 0; width: 5000px; height: 20000px;
                         background: repeating-linear-gradient(45deg, blue 0 50px, white 50px 100px);">
            </body>
            """
        try await page.load(html: html).wait()
    }

    private func startRecordingMinimumSeenScrollOffset() async throws {
        try await page.callJavaScript {
            """
            window._minimumSeenScrollOffset = { x: 0, y: 0 };
            window.addEventListener("scroll", () => {
                const minimum = window._minimumSeenScrollOffset;
                minimum.x = Math.min(minimum.x, window.pageXOffset);
                minimum.y = Math.min(minimum.y, window.pageYOffset);
            }, { passive: true });
            """
        }
    }

    private func minimumSeenScrollOffset() async throws -> CGPoint {
        let offset = try await page.callJavaScript(returning: [Double].self) {
            "return [window._minimumSeenScrollOffset.x, window._minimumSeenScrollOffset.y];"
        }

        try #require(offset.count == 2)

        return CGPoint(x: offset[0], y: offset[1])
    }

    private func diagonallyPullPastTopLeftCorner() async {
        let start = screenBounds(ofPointInWindowCoordinates: window.frame.center)
        let end = CGPoint(x: start.x + 250, y: start.y + 250)

        await recap.play { composer in
            composer.drag(withStart: start, end: end, duration: .seconds(0.4), lift: false)
            composer.advanceTime(0.4)
            composer.liftUpAtAllActivePoints()
        }

        await page.waitForNextPresentationUpdate()
    }

    private func loadTallDocument() async throws {
        let html = """
            <body style="margin: 0; width: 100%; height: 200000px;
                         background: repeating-linear-gradient(to bottom, blue 0 50px, white 50px 100px);">
            </body>
            """
        try await page.load(html: html).wait()
    }

    private func settledScrollPosition() async throws -> CGPoint {
        func read() async throws -> CGPoint {
            try await CGPoint(page.callJavaScript(JavaScriptMessages.ScrollPosition()))
        }

        var previous = try await read()
        var stableSamples = 0

        for _ in 0..<60 {
            try await Task.sleep(for: .milliseconds(100))
            let current = try await read()

            if abs(current.x - previous.x) < 1, abs(current.y - previous.y) < 1 {
                stableSamples += 1
                if stableSamples >= 2 {
                    return current
                }
            } else {
                stableSamples = 0
            }

            previous = current
        }

        Issue.record("scroll position never settled; last sample was \(previous)")
        return previous
    }

    private func loadFixedHoverBar(installWheelListener: Bool) async throws {
        let wheelListener =
            installWheelListener
            ? #"document.addEventListener("wheel", () => {}, { passive: false });"#
            : ""

        let filler = (0..<80)
            .map { "<p>Filler paragraph \($0)</p>" }
            .joined(separator: "\n")

        let html = """
            <!DOCTYPE html>
            <style>
              body { margin: 0; font-size: 40px; }
              #spacer, #anchor { height: 120px; }
              #anchor { background: silver; }
              #bar { position: fixed; top: 260px; left: 0; right: 0; height: 80px; background: gold; }
            </style>
            <div id="spacer"></div>
            <div id="anchor">anchor</div>
            <div id="bar">bar</div>
            <div id="filler">\(filler)</div>
            <script>
              \(wheelListener)

              let ticks = 0;
              document.addEventListener("scroll", () => {
                  ticks++;
                  document.getElementById("filler").style.paddingBottom = (ticks % 2) + "px";
              }, { passive: true });
            </script>
            """

        try await page.load(html: html).wait()
        await page.waitForNextPresentationUpdate()
    }

    private func establishElementUnderMouse(byTappingElementWithID id: String) async throws {
        let bounds = try await screenBounds(ofElementWithID: id)
        try await page.callJavaScript(JavaScriptMessages.InstallEventLog(in: id, for: [.mouseover]))
        await recap.play { composer in
            composer.humanTap(at: bounds.center, for: .seconds(0.05))
        }
        try await requireElementUnderMouse(isElementWithID: id)
    }

    private func establishElementUnderMouse(byRestingCursorOnElementWithID id: String) async throws {
        // Need window coordinates here since we will call mouseMove(to:),
        // and not the Recap composer, which expects screen coordinates.
        let point = try await windowPoint(ofElementWithID: id)
        page.mouseMove(to: NSPoint(x: point.x - 20, y: point.y))
        page.mouseMove(to: point)
        await page.waitForPendingMouseEvents()
        await page.waitForNextPresentationUpdate()
        let hovered = try await innermostHoveredElementID()
        try #require(hovered == id, "the cursor left hover on \(hovered.isEmpty ? "nothing" : hovered), not #\(id)")
    }

    private func requireElementUnderMouse(isElementWithID id: String) async throws {
        await page.waitForPendingMouseEvents()
        await page.waitForNextPresentationUpdate()
        let received = try await page.callJavaScript(JavaScriptMessages.EventLog())
        try #require(
            received.contains { $0.type == .mouseover },
            "#\(id) did not become the element under the mouse"
        )
    }

    private func performScroll(from start: CGPoint, to end: CGPoint) async throws {
        await recap.play { composer in
            composer.flick(withStart: start, end: end, duration: .seconds(0.2))
        }
        let scrolled = try await settledScrollPosition()
        try #require(scrolled.y > 0, "the gesture did not scroll the page")
    }

    private func observeBoundaryEvents(onElementWithID id: String) async throws {
        try await page.callJavaScript(
            JavaScriptMessages.InstallEventLog(in: id, for: [.mouseover, .mouseout, .pointerover, .pointerout])
        )
    }

    private func innermostHoveredElementID() async throws -> String {
        try await page.callJavaScript(returning: String.self) {
            """
            const hovered = document.querySelectorAll(":hover");
            return hovered.length ? hovered[hovered.length - 1].id : "";
            """
        }
    }

    private func windowPoint(ofElementWithID id: String) async throws -> NSPoint {
        let viewportRect = try await page.callJavaScript(JavaScriptMessages.BoundingClientRect(elementID: id))
        guard let contentView = window.contentViewController?.view else {
            preconditionFailure("the test window has no content view")
        }
        var rect = CGRect(viewportRect)
        rect.origin.y += Self.topInset
        return NSPoint(x: rect.midX, y: contentView.frame.height - rect.midY)
    }
}

extension MacTouchSupportTests.Basic {
    @Test(arguments: [0, 300])
    func singleTapOnLinkShowsTapHighlight(scrollOffset: Int) async throws {
        try await loadTapHighlightTarget(
            "<a id='target' href='#' style='display: block; position: absolute; left: 100px; top: \(200 + scrollOffset)px; width: 200px; height: 50px;'>Link</a>",
            scrollOffset: scrollOffset
        )

        try await tapTarget()

        let expectedRect = try await viewRect(ofElementWithID: "target").insetBy(dx: -4, dy: -4)
        #expect(page.tapHighlightRect == expectedRect)
        #expect((page.tapHighlightColor?.alphaComponent ?? 0) > 0)
    }

    @Test
    func tapHighlightFadesOutAfterTap() async throws {
        try await loadTapHighlightTarget("<a id='target' href='#' style='display: block; width: 200px; height: 50px;'>Link</a>")

        try await tapTarget()

        #expect(page.tapHighlightRect != .zero)
        try await waitForCondition("the tap highlight to fade out") {
            !page.isShowingTapHighlight
        }
    }

    @Test
    func singleTapOnLargeClickableElementDoesNotShowTapHighlight() async throws {
        try await loadTapHighlightTarget("<div id='target' style='width: 600px; height: 400px;'></div>")

        try await tapTarget()

        #expect(page.tapHighlightRect == .zero)
    }

    @Test
    func singleTapOnLargeButtonShowsTapHighlight() async throws {
        try await loadTapHighlightTarget("<button id='target' style='width: 600px; height: 400px;'>Button</button>")

        try await tapTarget()

        let expectedRect = try await viewRect(ofElementWithID: "target").insetBy(dx: -4, dy: -4)
        #expect(page.tapHighlightRect == expectedRect)
    }

    @Test
    func tapHighlightHonorsTransparentStyle() async throws {
        try await loadTapHighlightTarget(
            "<a id='target' href='#' style='display: block; width: 200px; height: 50px; -webkit-tap-highlight-color: transparent;'>Link</a>"
        )

        try await tapTarget()

        #expect(page.tapHighlightRect != .zero)
        #expect(page.tapHighlightColor?.alphaComponent == 0)
    }

    @Test(arguments: [false, true])
    func singleTapOnTextFieldShowsTapHighlightUnlessFocused(focused: Bool) async throws {
        try await loadTapHighlightTarget(
            "<input id='target' style='position: absolute; left: 100px; top: 100px; width: 300px; height: 40px; font-size: 20px;'>"
        )

        if focused {
            try await page.callJavaScript {
                "document.getElementById('target').focus();"
            }
            await page.waitForNextPresentationUpdate()
        }

        try await tapTarget()

        if focused {
            #expect(page.tapHighlightRect == .zero)
        } else {
            let expectedRect = try await viewRect(ofElementWithID: "target").insetBy(dx: -4, dy: -4)
            #expect(page.tapHighlightRect == expectedRect)
        }
    }

    private func loadTapHighlightTarget(_ markup: String, scrollOffset: Int = 0) async throws {
        let html = """
            <body style="margin: 0; height: 3000px;">
            \(markup)
            <script>
            document.getElementById("target").addEventListener("click", event => {
                event.preventDefault();
                window.didClickTarget = true;
            });
            window.scrollTo(0, \(scrollOffset));
            </script>
            </body>
            """

        try await page.load(html: html).wait()
        await page.waitForNextPresentationUpdate()
    }

    private func tapTarget() async throws {
        let targetBounds = try await screenBounds(ofElementWithID: "target")

        await recap.play { composer in
            composer.humanTap(at: targetBounds.center, for: .seconds(0.05))
        }

        await page.waitForPendingMouseEvents()
        try await waitForCondition("the target to receive a click") {
            try await page.callJavaScript(returning: Bool.self) {
                "return !!window.didClickTarget;"
            }
        }
        await page.waitForNextPresentationUpdate()
    }

    private func viewRect(ofElementWithID id: String) async throws -> CGRect {
        let viewportRect = try await page.callJavaScript(JavaScriptMessages.BoundingClientRect(elementID: id))
        return CGRect(viewportRect).offsetBy(dx: 0, dy: Self.topInset)
    }
}

extension MacTouchSupportTests.Basic {
    @Test(
        .bug("https://webkit.org/b/334766", "strava.com: Single finger swipe on map zooms instead of pan"),
        arguments: GrabSurfaceLayout.dragCases
    )
    func dragOverGrabbableContent(layout: GrabSurfaceLayout, cursor: String, reachesContent: Bool) async throws {
        try await page.load(html: layout.html(cursor: cursor)).wait()
        await page.waitForNextPresentationUpdate()

        let bounds = try await screenBounds(ofElementWithID: "surface")
        let start = CGPoint(x: bounds.midX, y: bounds.maxY - 60)
        let end = CGPoint(x: bounds.midX, y: bounds.minY + 60)

        await recap.play { composer in
            composer.drag(withStart: start, end: end, duration: .seconds(1))
        }

        await page.waitForPendingMouseEvents()
        await page.waitForNextPresentationUpdate()

        let values = try await page.callJavaScript(returning: [Double].self) {
            """
            const events = window.surfaceEvents;
            const scroller = document.getElementById("scroller");
            return [events.down, events.move, events.up, events.wheel, events.dy, window.scrollY + (scroller ? scroller.scrollTop : 0)];
            """
        }
        let (down, move, up, wheel, dy, scrolled) = (values[0], values[1], values[2], values[3], values[4], values[5])

        if reachesContent {
            #expect(down == 1)
            #expect(move > 0)
            #expect(up == 1)
            #expect(dy < -100)
            #expect(wheel == 0)
            #expect(scrolled == 0)
        } else {
            #expect(down == 0)
            #expect(wheel > 0)
            if layout.canScroll {
                #expect(scrolled > 0)
            }
        }
    }

    @Test(
        .bug("https://webkit.org/b/334766", "strava.com: Single finger swipe on map zooms instead of pan")
    )
    func dragsFromTheSamePointAccumulateForContentThatPressesAtTheLastMouseMove() async throws {
        // Certain web content (such as web apps built with SDL and Emscripten) report a press at the
        // last position it saw in a mousemove. In this case, if a touch press arrives without a mousemove
        // at that location, new drags will always start from where the earlier drag ended.

        let html = """
            <body style="margin: 0; height: 100vh;">
                <div id="surface" style="width: 100%; height: 100%; touch-action: none;"></div>
                <script>
                    const surface = document.getElementById("surface");
                    window.offset = 0;
                    window.moveBeforeEachPress = [];
                    let lastMove = null;
                    let dragStart = null;
                    let offsetAtDragStart = 0;
                    document.addEventListener("mousemove", event => {
                        lastMove = { x: event.clientX, y: event.clientY, buttons: event.buttons };
                        if (dragStart)
                            window.offset = offsetAtDragStart + event.clientY - dragStart.y;
                    });
                    surface.addEventListener("mousedown", event => {
                        window.moveBeforeEachPress.push(!!lastMove && !lastMove.buttons && lastMove.x === event.clientX && lastMove.y === event.clientY);
                        dragStart = lastMove ?? { x: event.clientX, y: event.clientY };
                        offsetAtDragStart = window.offset;
                    });
                    document.addEventListener("mouseup", () => { dragStart = null; });
                </script>
            </body>
            """

        try await page.load(html: html).wait()
        await page.waitForNextPresentationUpdate()

        let bounds = try await screenBounds(ofElementWithID: "surface")
        let start = CGPoint(x: bounds.midX, y: bounds.midY + 150)
        let end = CGPoint(x: bounds.midX, y: bounds.midY - 50)

        for _ in 0..<2 {
            await recap.play { composer in
                composer.drag(withStart: start, end: end, duration: .seconds(0.5))
            }
            await page.waitForPendingMouseEvents()
            await page.waitForNextPresentationUpdate()
        }

        let moveBeforeEachPress = try await page.callJavaScript(returning: [Bool].self) { "return window.moveBeforeEachPress;" }
        let offset = try await page.callJavaScript(returning: Double.self) { "return window.offset;" }

        #expect(moveBeforeEachPress == [true, true])
        #expect(offset < -300)
    }

    enum GrabSurfaceLayout: Sendable, CustomTestStringConvertible {
        /// The surface covers a page that cannot scroll.
        case fillsViewport

        /// The surface sits next to a scroller in a page that cannot scroll, so no scroller contains it.
        case besideScroller

        /// The surface is part of a page that can scroll.
        case inScrollingPage

        /// The surface is inside a scroller that can scroll, in a page that cannot.
        case inScroller

        /// The layout, the surface's `cursor`, and whether a drag over the surface reaches it.
        static let dragCases: [(Self, String, Bool)] = [
            (.fillsViewport, "grab", true),
            (.fillsViewport, "grabbing", true),
            (.fillsViewport, "move", true),
            (.fillsViewport, "all-scroll", true),
            (.fillsViewport, "auto", false),
            (.besideScroller, "grab", true),
            (.inScrollingPage, "grab", false),
            (.inScroller, "grab", false),
        ]

        var canScroll: Bool {
            switch self {
            case .fillsViewport, .besideScroller: false
            case .inScrollingPage, .inScroller: true
            }
        }

        var testDescription: String {
            switch self {
            case .fillsViewport: "fills viewport"
            case .besideScroller: "beside scroller"
            case .inScrollingPage: "in scrolling page"
            case .inScroller: "in scroller"
            }
        }

        func html(cursor: String) -> String {
            let surface = #"<div id="surface" style="cursor: \#(cursor); background: linear-gradient(red, blue);"#
            let tallContent = #"<div style="height: 3000px; background: repeating-linear-gradient(white 0 50px, gray 50px 100px);"></div>"#

            let body =
                switch self {
                case .fillsViewport:
                    #"<body style="margin: 0; height: 100vh;">\#(surface) width: 100%; height: 100%;"></div></body>"#
                case .besideScroller:
                    #"""
                    <body style="margin: 0; height: 100vh; display: flex;">
                        \#(surface) width: 500px; height: 100%;"></div>
                        <div id="sidebar" style="flex: 1; overflow: auto;">\#(tallContent)</div>
                    </body>
                    """#
                case .inScrollingPage:
                    #"<body style="margin: 0;">\#(surface) margin: 100px; width: 400px; height: 300px;"></div>\#(tallContent)</body>"#
                case .inScroller:
                    #"""
                    <body style="margin: 0; height: 100vh;">
                        <div id="scroller" style="width: 600px; height: 500px; overflow: auto;">
                            \#(surface) width: 400px; height: 300px;"></div>
                            \#(tallContent)
                        </div>
                    </body>
                    """#
                }

            return body + """
                <script>
                    const surface = document.getElementById("surface");
                    window.surfaceEvents = { down: 0, move: 0, up: 0, wheel: 0, dy: 0 };
                    let startY = null;
                    surface.addEventListener("mousedown", event => {
                        window.surfaceEvents.down++;
                        startY = event.clientY;
                    });
                    document.addEventListener("mousemove", event => {
                        if (startY === null || !event.buttons)
                            return;
                        window.surfaceEvents.move++;
                        window.surfaceEvents.dy = event.clientY - startY;
                    });
                    document.addEventListener("mouseup", () => {
                        if (startY !== null)
                            window.surfaceEvents.up++;
                        startY = null;
                    });
                    surface.addEventListener("wheel", () => window.surfaceEvents.wheel++, { passive: false });
                </script>
                """
        }
    }
}

#endif
