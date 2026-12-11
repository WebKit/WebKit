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

#if HAVE_APPKIT_GESTURES_SUPPORT && HAVE_APPKIT_TOUCH_TEXT_SELECTION_UI

import Foundation
import struct Foundation.URL
@_spi(Testing) import WebKit
import _WebKit_SwiftUI
import SwiftUI
import struct Swift.String
import Testing
@_spi(WebKitAdditions_Testing) private import TestWebKitAPILibrary
private import Recap

private func selectionManagerSupportsHandles() -> Bool {
    class_respondsToSelector(NSTextSelectionManager.self, NSSelectorFromString("_selectionGeometryDidChange"))
}

private func selectionManagerHitTestsHandles() -> Bool {
    class_respondsToSelector(NSTextSelectionManager.self, NSSelectorFromString("_selectionHandlesContainPoint:"))
}

private func selectionManagerAwaitsRangeSelectionEnd() -> Bool {
    selectionManagerHitTestsHandles()
}

extension MacTouchSupportTests {
    @MainActor
    @Suite(
        .serialized,
        .enabled(if: selectionManagerSupportsHandles(), "The text selection manager doesn't support selection handles for WebKit"),
        .timeLimit(.minutes(1))
    )
    final class SelectionHandles: MacTouchSupportTestSuite {
        static let text = "Here's to the crazy ones. The misfits. The rebels. The troublemakers."

        let recap = Recap.shared

        let page = WebPage()

        let windowHost: TestWindowHost

        init() async throws {
            let contentSize = NSSize(width: 800, height: 600)

            self.windowHost = TestWindowHost(size: contentSize) { [page] in
                WebView(page)
            }

            page.setWebFeature("AppKitTouchTextSelectionUIEnabled", enabled: true)

            await NSApp.waitForActivation()
        }
    }
}

extension MacTouchSupportTests.SelectionHandles {
    // On the bottom edge of "one" in find.pdf; a long press there selects it.
    private static let bottomOfOneInPDF = NSPoint(x: 124, y: 481)

    private static let pdfDocumentText = "one\nTwo tWo\ntHree THREE threE"

    private var webView: WKWebView? {
        func webView(in view: NSView) -> WKWebView? {
            if let webView = view as? WKWebView {
                return webView
            }
            return view.subviews.lazy.compactMap(webView(in:)).first
        }
        return window.contentView.flatMap(webView(in:))
    }

    private var handleContainer: NSView? {
        webView?.textSelectionManager?.value(forKey: "lollipopContainerView") as? NSView
    }

    private func handle(atEnd: Bool) -> NSView? {
        handleContainer?.value(forKey: atEnd ? "endLollipopView" : "startLollipopView") as? NSView
    }

    private var handlesAreVisible: Bool {
        guard let handleContainer, !handleContainer.isHidden else {
            return false
        }
        return handle(atEnd: true)?.isHidden == false
    }

    private func screenPointOfHandleDot(atEnd: Bool) throws -> CGPoint {
        let handle = try #require(handle(atEnd: atEnd))
        let dotFrame = try #require(handle.value(forKey: "dotFrame") as? NSValue).rectValue
        let dotCenterInWindow = handle.convert(NSPoint(x: dotFrame.midX, y: dotFrame.midY), to: nil)
        return screenBounds(ofPointInWindowCoordinates: dotCenterInWindow)
    }

    private var calloutBarIsVisible: Bool {
        let presenter = webView?.textSelectionManager?.value(forKey: "calloutBarPresenter") as? NSObject
        return presenter?.value(forKey: "visible") as? Bool == true
    }

    private var endHandleFrameInWindow: NSRect? {
        guard let handle = handle(atEnd: true), !handle.isHidden else {
            return nil
        }
        return handle.convert(handle.bounds, to: nil)
    }

    private func wait(until condition: () -> Bool) async throws -> Bool {
        for _ in 0..<50 {
            if condition() {
                return true
            }
            try await Task.sleep(for: .milliseconds(100))
        }
        return false
    }

    private func waitForHandles(visible: Bool) async throws -> Bool {
        try await wait { handlesAreVisible == visible }
    }

    // Drags a handle from its dot to the point `destination` returns for the dot. A hold keeps the finger down
    // at the destination for that long before lifting.
    private func dragHandle(atEnd: Bool, holdingFor hold: Double = 0, to destination: (CGPoint) -> CGPoint) async throws {
        let start = try screenPointOfHandleDot(atEnd: atEnd)
        let end = destination(start)

        await recap.play { composer in
            composer.drag(withStart: start, end: end, duration: 0.6, tapAndWait: 0.1, lift: hold == 0)
            if hold > 0 {
                composer.advanceTime(hold)
                composer.liftUpAtAllActivePoints()
            }
        }

        await page.waitForPendingMouseEvents()
        await page.waitForNextPresentationUpdate()
    }

    @Test
    func draggingEndHandleExtendsPDFSelection() async throws {
        let pdfURL = try #require(Bundle.testResources.url(forResource: "find", withExtension: "pdf"))
        try await page.load(pdfURL).wait()
        await page.waitForNextPresentationUpdate()

        let touchPoint = screenBounds(ofPointInWindowCoordinates: Self.bottomOfOneInPDF)

        await recap.play { composer in
            composer.humanTap(at: touchPoint, for: .seconds(1))
        }

        await page.waitForPendingMouseEvents()
        await page.waitForNextPresentationUpdate()

        #expect(await page.copySelection() == "one")
        try #require(await waitForHandles(visible: true))

        // Down a line and to its end.
        try await dragHandle(atEnd: true) { CGPoint(x: $0.x + 60, y: $0.y + 40) }

        let extended = try #require(await page.copySelection())
        #expect(extended.hasPrefix("one\nTwo"))
        #expect(Self.pdfDocumentText.hasPrefix(extended))
    }

    @Test
    func draggingStartHandlePastTheEndFlipsPDFSelection() async throws {
        let pdfURL = try #require(Bundle.testResources.url(forResource: "find", withExtension: "pdf"))
        try await page.load(pdfURL).wait()
        await page.waitForNextPresentationUpdate()

        let touchPoint = screenBounds(ofPointInWindowCoordinates: Self.bottomOfOneInPDF)

        await recap.play { composer in
            composer.humanTap(at: touchPoint, for: .seconds(1))
        }

        await page.waitForPendingMouseEvents()
        await page.waitForNextPresentationUpdate()

        #expect(await page.copySelection() == "one")
        try #require(await waitForHandles(visible: true))

        try await dragHandle(atEnd: false) { CGPoint(x: $0.x + 80, y: $0.y + 40) }

        let flipped = try #require(await page.copySelection())
        #expect(!flipped.contains("one"), "\(flipped)")
        #expect(flipped.contains("Two"), "\(flipped)")
        #expect(Self.pdfDocumentText.contains(flipped), "\(flipped)")
    }

    @Test(.enabled(if: selectionManagerHitTestsHandles(), "The text selection manager can't hit-test selection handles"))
    func draggingEndHandleExtendsTextSelection() async throws {
        try await loadHTML()

        let crazyBounds = try await screenBoundsOfText("crazy")

        await recap.play { composer in
            composer.humanTap(at: CGPoint(x: crazyBounds.midX, y: crazyBounds.midY), for: .seconds(1))
        }

        await page.waitForPendingMouseEvents()
        await page.waitForNextPresentationUpdate()

        #expect(try await page.callJavaScript("return getSelection().toString()") as? String == "crazy")
        try #require(await waitForHandles(visible: true))

        let misfitsBounds = try await screenBoundsOfText("misfits")
        try await dragHandle(atEnd: true) { CGPoint(x: misfitsBounds.maxX, y: $0.y) }

        let extended = try #require(try await page.callJavaScript("return getSelection().toString()") as? String)
        #expect(extended.hasPrefix("crazy ones."))
        #expect(extended.contains("misfits"))

        #expect(try await wait { calloutBarIsVisible })
    }

    private func longPressToSelectCrazy() async throws {
        try await loadHTML()
        try await longPressToSelectLoadedCrazy()
    }

    private func longPressToSelectLoadedCrazy() async throws {
        let crazyBounds = try await screenBoundsOfText("crazy")

        await recap.play { composer in
            composer.humanTap(at: CGPoint(x: crazyBounds.midX, y: crazyBounds.midY), for: .seconds(1))
        }

        await page.waitForPendingMouseEvents()
        await page.waitForNextPresentationUpdate()

        try #require(try await page.callJavaScript("return getSelection().toString()") as? String == "crazy")
        try #require(await waitForHandles(visible: true))
    }

    private var selectedText: String? {
        get async throws {
            try await page.callJavaScript("return getSelection().toString()") as? String
        }
    }

    @Test(.enabled(if: selectionManagerHitTestsHandles(), "The text selection manager can't hit-test selection handles"))
    func draggingStartHandleExtendsTextSelection() async throws {
        try await longPressToSelectCrazy()

        let toBounds = try await screenBoundsOfText("to")
        try await dragHandle(atEnd: false) { CGPoint(x: toBounds.minX, y: $0.y) }

        #expect(try await selectedText == "to the crazy")
    }

    @Test(.enabled(if: selectionManagerHitTestsHandles(), "The text selection manager can't hit-test selection handles"))
    func draggingEndHandlePastTheStartFlipsTheSelection() async throws {
        try await longPressToSelectCrazy()

        let heresBounds = try await screenBoundsOfText("Here's")
        try await dragHandle(atEnd: true) { CGPoint(x: heresBounds.minX, y: $0.y) }

        let flipped = try #require(try await selectedText)
        #expect(flipped.hasPrefix("Here's to the"), "\(flipped)")
        #expect(!flipped.contains("crazy"), "\(flipped)")

        try #require(await waitForHandles(visible: true))
        let misfitsBounds = try await screenBoundsOfText("misfits")
        try await dragHandle(atEnd: true) { CGPoint(x: misfitsBounds.maxX, y: $0.y) }

        let extended = try #require(try await selectedText)
        #expect(extended.hasPrefix("Here's to the crazy ones."), "\(extended)")
        #expect(extended.contains("misfits"), "\(extended)")
    }

    @Test(.enabled(if: selectionManagerHitTestsHandles(), "The text selection manager can't hit-test selection handles"))
    func draggingEndHandleToTheWindowEdgeAutoscrolls() async throws {
        let lines = (0..<60).map { "<p id='line\($0)' style='margin: 0;'>Line \($0) of the text</p>" }.joined()
        try await page.load(html: "<div style='font-size: 40px;'>\(lines)</div>").wait()
        await page.waitForNextPresentationUpdate()

        let lineBounds = try await screenBounds(ofElementWithID: "line2")
        await recap.play { composer in
            composer.humanTap(at: CGPoint(x: lineBounds.minX + 20, y: lineBounds.midY), for: .seconds(1))
        }

        await page.waitForPendingMouseEvents()
        await page.waitForNextPresentationUpdate()

        try #require(try await selectedText == "Line")
        try #require(await waitForHandles(visible: true))

        let windowBottom = screenBounds(ofPointInWindowCoordinates: CGPoint(x: window.frame.width / 2, y: 20))
        try await dragHandle(atEnd: true, holdingFor: 1) { CGPoint(x: $0.x, y: windowBottom.y) }

        let scrollY = try #require(try await page.callJavaScript("return window.scrollY") as? Double)
        #expect(scrollY > 0)

        let firstHiddenLine = try #require(try await page.callJavaScript("return Math.ceil(window.innerHeight / 40)") as? Int)
        let selected = try #require(try await selectedText)
        #expect(selected.contains("Line \(firstHiddenLine) "), "scrollY \(scrollY); \(selected)")
    }

    @Test
    func handlesHideWhileThePageScrollsAndReturnWithTheSelection() async throws {
        try await loadHTML()
        try await page.callJavaScript("document.body.style.paddingTop = '200px'; document.body.style.height = '3000px'")
        await page.waitForNextPresentationUpdate()

        let crazyBounds = try await screenBoundsOfText("crazy")

        await recap.play { composer in
            composer.humanTap(at: CGPoint(x: crazyBounds.midX, y: crazyBounds.midY), for: .seconds(1))
        }

        await page.waitForPendingMouseEvents()
        await page.waitForNextPresentationUpdate()

        try #require(await waitForHandles(visible: true))
        let frameBeforeScrolling = try #require(endHandleFrameInWindow)

        try await page.callJavaScript("window.scrollBy(0, 50)")

        #expect(try await waitForHandles(visible: false))

        #expect(
            try await wait {
                guard let frame = endHandleFrameInWindow else {
                    return false
                }
                return abs(frame.minY - (frameBeforeScrolling.minY + 50)) < 1 && abs(frame.minX - frameBeforeScrolling.minX) < 1
            }
        )
    }

    private func loadHTMLInOverflowScroller() async throws {
        let filler = String(repeating: "<p style='margin: 0;'>Filler line of text.</p>", count: 3)
        let html = """
            <div id="box" style="position: absolute; top: 100px; left: 40px; width: 560px; height: 200px; overflow-y: scroll; font-size: 30px; line-height: 40px;">\(filler)<div id="div">\(Self.text)</div>\(String(repeating: filler, count: 5))</div>
            """
        try await page.load(html: html).wait()
        await page.waitForNextPresentationUpdate()
    }

    private func selectCrazyInOverflowScroller() async throws {
        try await loadHTMLInOverflowScroller()

        let crazyBounds = try await screenBoundsOfText("crazy")

        await recap.play { composer in
            composer.humanTap(at: CGPoint(x: crazyBounds.midX, y: crazyBounds.midY), for: .seconds(1))
        }

        await page.waitForPendingMouseEvents()
        await page.waitForNextPresentationUpdate()

        try #require(try await page.callJavaScript("return getSelection().toString()") as? String == "crazy")
        try #require(await waitForHandles(visible: true))
    }

    private var calloutBarScreenFrames: [CGRect] {
        let primaryScreenHeight = NSScreen.screens.first?.frame.height ?? 0
        return (window.childWindows ?? []).filter(\.isVisible)
            .map {
                CGRect(x: $0.frame.minX, y: primaryScreenHeight - $0.frame.maxY, width: $0.frame.width, height: $0.frame.height)
            }
    }

    private func scrollOverflowScrollerWithTouch(by distance: CGFloat) async throws {
        _ = try await wait { calloutBarIsVisible }
        let calloutBarFrames = calloutBarScreenFrames.map { $0.insetBy(dx: -10, dy: -10) }

        let boxBounds = try await screenBounds(ofElementWithID: "box")
        let candidates = [boxBounds.minX + 20, boxBounds.midX, boxBounds.maxX - 40].map { CGPoint(x: $0, y: boxBounds.maxY - 40) }
        let start = try #require(
            candidates.first { point in !calloutBarFrames.contains { $0.contains(point) } },
            "Every pan start in the box is under the callout bar: \(calloutBarFrames)"
        )
        let end = CGPoint(x: start.x, y: start.y - distance)

        try await page.callJavaScript(
            "window.boxScrollEnded = false; document.getElementById('box').addEventListener('scrollend', () => boxScrollEnded = true, { once: true })"
        )

        await recap.play { composer in
            composer.drag(withStart: start, end: end, duration: .seconds(1))
        }

        var scrollEnded = false
        for _ in 0..<50 {
            scrollEnded = try await page.callJavaScript("return boxScrollEnded") as? Bool ?? false
            if scrollEnded {
                break
            }
            try await Task.sleep(for: .milliseconds(100))
        }
        try #require(scrollEnded, "The overflow scroller never finished scrolling")
        await page.waitForNextPresentationUpdate()
    }

    private func overflowScrollerScrollTop() async throws -> CGFloat {
        CGFloat(try #require(try await page.callJavaScript("return document.getElementById('box').scrollTop") as? Double))
    }

    private func expectEndHandleFollowsScroll(from frameBeforeScrolling: NSRect) async throws {
        let scrollTop = try await overflowScrollerScrollTop()
        try #require(scrollTop > 0)
        let followed = try await wait {
            guard let frame = endHandleFrameInWindow else {
                return false
            }
            return abs(frame.minY - (frameBeforeScrolling.minY + scrollTop)) < 1 && abs(frame.minX - frameBeforeScrolling.minX) < 1
        }
        #expect(
            followed,
            "scrollTop \(scrollTop); end handle before \(frameBeforeScrolling), after \(String(describing: endHandleFrameInWindow))"
        )
    }

    @Test
    func handlesFollowTheSelectionWhenOverflowScrollerScrollsWithTouch() async throws {
        try await selectCrazyInOverflowScroller()
        let frameBeforeScrolling = try #require(endHandleFrameInWindow)

        try await scrollOverflowScrollerWithTouch(by: 60)

        try #require(try await page.callJavaScript("return getSelection().toString()") as? String == "crazy")
        try await expectEndHandleFollowsScroll(from: frameBeforeScrolling)
    }

    @Test
    func handlesFollowTheSelectionWhenOverflowScrollerScrollsProgrammatically() async throws {
        try await selectCrazyInOverflowScroller()
        let frameBeforeScrolling = try #require(endHandleFrameInWindow)

        try await page.callJavaScript("document.getElementById('box').scrollTop = 40")
        await page.waitForNextPresentationUpdate()

        try await expectEndHandleFollowsScroll(from: frameBeforeScrolling)
    }

    @Test
    func handlesHideWhenSelectionScrollsOutOfOverflowScrollerWithTouch() async throws {
        try await selectCrazyInOverflowScroller()

        try await scrollOverflowScrollerWithTouch(by: 300)

        try #require(try await page.callJavaScript("return getSelection().toString()") as? String == "crazy")
        let scrollTop = try await overflowScrollerScrollTop()
        try #require(scrollTop > 200)
        let hidden = try await waitForHandles(visible: false)
        #expect(hidden, "scrollTop \(scrollTop); end handle \(String(describing: endHandleFrameInWindow))")
    }

    private func selectionDelegateRect(forKey key: String) -> NSRect? {
        let delegate = webView?.textSelectionManager?.value(forKey: "_webkitDelegate") as? NSObject
        return (delegate?.value(forKey: key) as? NSValue)?.rectValue
    }

    @Test
    func firstLineRectCoversTheFirstLineOfTheSelection() async throws {
        try await loadHTML()

        try await page.callJavaScript(
            """
            const text = document.getElementById('div').firstChild;
            getSelection().setBaseAndExtent(text, text.data.indexOf('crazy'), text, text.data.length);
            """
        )
        await page.waitForNextPresentationUpdate()

        let lineTops = try #require(
            try await page.callJavaScript(
                "return [...new Set([...getSelection().getRangeAt(0).getClientRects()].map(rect => Math.round(rect.top)))].length"
            ) as? Int
        )
        try #require(lineTops > 1)

        try #require(try await wait { selectionDelegateRect(forKey: "selectionFirstLineRect")?.isEmpty == false })
        let firstLineRect = try #require(selectionDelegateRect(forKey: "selectionFirstLineRect"))
        let startCaretRect = try #require(selectionDelegateRect(forKey: "selectionStartCaretRect"))
        let endCaretRect = try #require(selectionDelegateRect(forKey: "selectionEndCaretRect"))

        #expect(abs(firstLineRect.minX - startCaretRect.minX) < 1, "first line \(firstLineRect), start caret \(startCaretRect)")
        #expect(abs(firstLineRect.minY - startCaretRect.minY) < 1, "first line \(firstLineRect), start caret \(startCaretRect)")
        #expect(firstLineRect.maxX > startCaretRect.maxX, "first line \(firstLineRect), start caret \(startCaretRect)")
        #expect(firstLineRect.maxY <= endCaretRect.minY + 1, "first line \(firstLineRect), end caret \(endCaretRect)")
    }

    @Test(
        .enabled(
            if: selectionManagerAwaitsRangeSelectionEnd(),
            "The text selection manager doesn't bring up the callout bar after a range selection for WebKit"
        )
    )
    func longPressShowsCalloutBar() async throws {
        try await loadHTML()

        let crazyBounds = try await screenBoundsOfText("crazy")

        await recap.play { composer in
            composer.humanTap(at: CGPoint(x: crazyBounds.midX, y: crazyBounds.midY), for: .seconds(1))
        }

        await page.waitForPendingMouseEvents()
        await page.waitForNextPresentationUpdate()

        #expect(try await page.callJavaScript("return getSelection().toString()") as? String == "crazy")
        #expect(try await wait { calloutBarIsVisible })
    }

    @Test
    func handlesHideWhenSelectionScrollsOutOfOverflowScrollerProgrammatically() async throws {
        try await selectCrazyInOverflowScroller()

        try await page.callJavaScript("document.getElementById('box').scrollTop = 300")
        await page.waitForNextPresentationUpdate()

        let hidden = try await waitForHandles(visible: false)
        #expect(hidden, "end handle \(String(describing: endHandleFrameInWindow))")
    }

    @Test
    func handlesFollowTheSelectionWhenLayoutMovesIt() async throws {
        try await loadHTML()
        try await page.callJavaScript("document.body.style.paddingTop = '100px'")
        await page.waitForNextPresentationUpdate()

        let crazyBounds = try await screenBoundsOfText("crazy")

        await recap.play { composer in
            composer.humanTap(at: CGPoint(x: crazyBounds.midX, y: crazyBounds.midY), for: .seconds(1))
        }

        await page.waitForPendingMouseEvents()
        await page.waitForNextPresentationUpdate()

        try #require(try await page.callJavaScript("return getSelection().toString()") as? String == "crazy")
        try #require(await waitForHandles(visible: true))
        let frameBeforeLayout = try #require(endHandleFrameInWindow)

        try await page.callJavaScript(
            "document.body.insertBefore(Object.assign(document.createElement('div'), { style: 'height: 60px' }), document.body.firstChild)"
        )
        await page.waitForNextPresentationUpdate()

        try #require(try await page.callJavaScript("return getSelection().toString()") as? String == "crazy")
        let followed = try await wait {
            guard let frame = endHandleFrameInWindow else {
                return false
            }
            return abs(frame.minY - (frameBeforeLayout.minY - 60)) < 1 && abs(frame.minX - frameBeforeLayout.minX) < 1
        }
        #expect(followed, "end handle before \(frameBeforeLayout), after \(String(describing: endHandleFrameInWindow))")
    }

    @Test
    func handlesFollowTheSelectionWhenATransitionMovesIt() async throws {
        try await loadHTML()
        // Composited from the start, so the transition runs and ends without a layout.
        try await page.callJavaScript("document.getElementById('div').style.willChange = 'transform'")
        await page.waitForNextPresentationUpdate()
        try await longPressToSelectLoadedCrazy()
        let frameBeforeTransition = try #require(endHandleFrameInWindow)

        try await page.callJavaScript(
            """
            const div = document.getElementById('div');
            div.style.transition = 'transform 0.2s';
            div.style.transform = 'translate3d(100px, 0, 0)';
            """
        )

        let followed = try await wait {
            guard let frame = endHandleFrameInWindow else {
                return false
            }
            return abs(frame.minX - (frameBeforeTransition.minX + 100)) < 2
        }
        #expect(followed, "end handle before \(frameBeforeTransition), after \(String(describing: endHandleFrameInWindow))")
    }

    @Test
    func handlesReappearAfterSwipingBackToPageWithSelection() async throws {
        let markup = "<div id='div' style='font-size: 30px;'>\(Self.text)</div>"
        let encodedMarkup = try #require(markup.addingPercentEncoding(withAllowedCharacters: .alphanumerics))
        let firstPageURL = try #require(URL(string: "data:text/html,\(encodedMarkup)"))
        try await page.load(firstPageURL).wait()

        let crazyBounds = try await screenBoundsOfText("crazy")

        await recap.play { composer in
            composer.humanTap(at: CGPoint(x: crazyBounds.midX, y: crazyBounds.midY), for: .seconds(1))
        }

        await page.waitForPendingMouseEvents()
        await page.waitForNextPresentationUpdate()

        try #require(await waitForHandles(visible: true))

        let secondPageURL = try #require(Bundle.testResources.url(forResource: "red", withExtension: "html"))
        try await page.load(secondPageURL).wait()
        await page.waitForNextPresentationUpdate()

        try #require(page.backForwardList.backList.count == 1)
        try #require(await waitForHandles(visible: false))

        let start = screenBounds(ofPointInWindowCoordinates: CGPoint(x: window.frame.width / 4, y: window.frame.height / 2))
        let end = screenBounds(ofPointInWindowCoordinates: CGPoint(x: 3 * window.frame.width / 4, y: window.frame.height / 2))

        await recap.play { composer in
            composer.flick(withStart: start, end: end, duration: .seconds(0.5))
        }

        try await Task.sleep(for: .seconds(1))

        try #require(page.url == firstPageURL)

        try #require(try await page.callJavaScript("return getSelection().toString()") as? String == "crazy")

        #expect(try await waitForHandles(visible: true))
    }
}

#endif // HAVE_APPKIT_GESTURES_SUPPORT && HAVE_APPKIT_TOUCH_TEXT_SELECTION_UI
