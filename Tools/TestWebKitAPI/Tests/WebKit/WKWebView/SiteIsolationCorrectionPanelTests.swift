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
private import Synchronization
private import TestWebKitAPILibrary
private import TestWebKitAPILibrary.Helpers.cocoa.TestWKWebView
import Testing
import WebKit
private import WebKit_Private.WKFrameInfoPrivate
private import WebKit_Private.WKWebViewPrivateForTesting

import struct Foundation.URL
import struct Swift.String

private final class CorrectionPanelRecorder: Sendable {
    private struct State {
        var didReturnGrammarMarker = false
        var capturedAnchorRect: NSRect?
    }

    private let state = Mutex(State())

    var didReturnGrammarMarker: Bool {
        state.withLock { $0.didReturnGrammarMarker }
    }

    var capturedAnchorRect: NSRect? {
        state.withLock { $0.capturedAnchorRect }
    }

    func reset() {
        state.withLock {
            $0.didReturnGrammarMarker = false
            $0.capturedAnchorRect = nil
        }
    }

    func recordGrammarMarker() {
        state.withLock { $0.didReturnGrammarMarker = true }
    }

    func recordAnchorRect(_ rect: NSRect) {
        state.withLock { $0.capturedAnchorRect = rect }
    }
}

// The tests swizzle NSSpellChecker and UserDefaults methods and toggle process-wide TextChecker state, so they must not
// run concurrently with each other within this suite.
@MainActor
@Suite(.serialized, .timeLimit(.minutes(1)))
struct SiteIsolationCorrectionPanelTests {
    enum ScrollConfiguration: CaseIterable, Sendable, CustomTestStringConvertible {
        case unscrolled
        case scrolledMainFrame
        case scrolledIframe
        case scrolledMainFrameAndIframe

        var mainFrameScrollY: Double? {
            switch self {
            case .unscrolled, .scrolledIframe:
                nil
            case .scrolledMainFrame, .scrolledMainFrameAndIframe:
                400
            }
        }

        var iframeScrollY: Double? {
            switch self {
            case .unscrolled, .scrolledMainFrame:
                nil
            case .scrolledIframe, .scrolledMainFrameAndIframe:
                500
            }
        }

        var mainFrameHTML: String {
            switch self {
            case .unscrolled, .scrolledIframe:
                """
                <body style='margin: 0'><iframe id='iframe' \
                style='margin: 100px; width: 500px; height: 300px; border: none;' \
                src='https://webkit.org/subframe'></iframe></body>
                """
            case .scrolledMainFrame, .scrolledMainFrameAndIframe:
                """
                <body style='margin: 0; height: 2000px'><iframe id='iframe' \
                style='display: block; margin-left: 100px; margin-top: 500px; width: 500px; height: 300px; border: none;' \
                src='https://webkit.org/subframe'></iframe></body>
                """
            }
        }

        var subframeHTML: String {
            switch self {
            case .unscrolled, .scrolledMainFrame:
                "<body contenteditable style='margin: 0; font-family: monospace; font-size: 24px;'></body>"
            case .scrolledIframe, .scrolledMainFrameAndIframe:
                """
                <body contenteditable \
                style='margin: 0; padding-top: 500px; min-height: 1000px; font-family: monospace; font-size: 24px;'></body>
                """
            }
        }

        var testDescription: String {
            switch self {
            case .unscrolled:
                "unscrolled"
            case .scrolledMainFrame:
                "scrolled main frame"
            case .scrolledIframe:
                "scrolled iframe"
            case .scrolledMainFrameAndIframe:
                "scrolled main frame and iframe"
            }
        }
    }

    @Test(arguments: ScrollConfiguration.allCases)
    func correctionPanelAnchorInCrossOriginIframe(scrollConfiguration: ScrollConfiguration) async throws {
        var server = try HTTPServer(protocol: .httpsProxy) {
            Route("/control") {
                "<body contenteditable style='margin: 100px 0 0 100px; font-family: monospace; font-size: 24px; width: 500px;'></body>"
            }

            Route("/mainframe") {
                scrollConfiguration.mainFrameHTML
            }

            Route("/subframe") {
                scrollConfiguration.subframeHTML
            }
        }

        try await server.run { serverConfiguration in
            try await withSwizzledSpellCheckerAndIsolatedDefaults { recorder in
                let (webView, navigationDelegate) = siteIsolatedWebViewAndDelegate(
                    configuration: .init(httpsProxyFor: serverConfiguration),
                    frame: CGRect(x: 0, y: 0, width: 800, height: 600)
                )
                let wasContinuousSpellCheckingEnabled = isMenuActionChecked("toggleContinuousSpellChecking:", in: webView)
                let wasGrammarCheckingEnabled = isMenuActionChecked("toggleGrammarChecking:", in: webView)
                defer {
                    webView._setContinuousSpellCheckingEnabled(forTesting: wasContinuousSpellCheckingEnabled)
                    webView._setGrammarCheckingEnabled(forTesting: wasGrammarCheckingEnabled)
                    webView.hostWindow()?.close()
                    webView.removeFromTestWindow()
                    extendLifetime(navigationDelegate)
                }

                webView.load(URLRequest(url: try #require(URL(string: "https://example.com/control"))))
                try await navigationDelegate.waitForDidFinishNavigation()
                webView._setContinuousSpellCheckingEnabled(forTesting: true)
                webView._setGrammarCheckingEnabled(forTesting: true)
                let controlRect = try await triggerCorrectionPanelAndCaptureAnchorRect(in: nil, of: webView, recorder: recorder)

                webView.load(URLRequest(url: try #require(URL(string: "https://example.com/mainframe"))))
                try await navigationDelegate.waitForDidFinishNavigation()
                #expect(
                    await webView.frameTreesInProcesses() == [
                        .local("https://example.com", children: [.remote]),
                        .remote(children: [.local("https://webkit.org")]),
                    ]
                )
                webView._setContinuousSpellCheckingEnabled(forTesting: true)
                webView._setGrammarCheckingEnabled(forTesting: true)

                try await webView.callJavaScript { "document.getElementById('iframe').focus()" }
                var focusedChildFrame: WKFrameInfo?
                try await waitForCondition("the cross-origin iframe to have focus") {
                    focusedChildFrame = await webView.firstChildFrame
                    return focusedChildFrame?._isFocused ?? false
                }
                let childFrame = try #require(focusedChildFrame)

                if let mainFrameScrollY = scrollConfiguration.mainFrameScrollY {
                    try await scrollVertically(to: mainFrameScrollY, in: nil, of: webView)
                }
                if let iframeScrollY = scrollConfiguration.iframeScrollY {
                    try await scrollVertically(to: iframeScrollY, in: childFrame, of: webView)
                }

                let rect = try await triggerCorrectionPanelAndCaptureAnchorRect(in: childFrame, of: webView, recorder: recorder)

                // If the anchor rect were left in the iframe's local root-view coordinates instead of being converted to
                // main-frame view coordinates, this would not match the control's on-screen position.
                #expect(abs(rect.origin.x - controlRect.origin.x) <= 2, "anchor rect \(rect), control rect \(controlRect)")
                #expect(abs(rect.origin.y - controlRect.origin.y) <= 2, "anchor rect \(rect), control rect \(controlRect)")
            }
        }
    }

    private func withSwizzledSpellCheckerAndIsolatedDefaults(
        _ body: @MainActor (CorrectionPanelRecorder) async throws -> Void
    ) async throws {
        typealias CheckString =
            @Sendable @convention(block) (AnyObject, NSString, NSRange, NSTextCheckingTypes, NSDictionary?, Int, Int, Int) -> NSArray
        typealias CorrectionCompletionHandler = @convention(block) (NSString?) -> Void
        typealias ShowCorrectionIndicator =
            @Sendable @convention(block) (
                AnyObject,
                NSSpellChecker.CorrectionIndicatorType,
                NSString?,
                NSArray?,
                NSRect,
                NSView?,
                CorrectionCompletionHandler?
            ) -> Void
        typealias SetBoolForKey = @Sendable @convention(block) (UserDefaults, ObjCBool, NSString) -> Void

        // Ensure the shared spell checker singleton is initialized before swizzling its class.
        _ = NSSpellChecker.shared
        let recorder = CorrectionPanelRecorder()

        let checkString: CheckString = { _, stringToCheck, _, types, _, _, _, _ in
            let phraseRange = stringToCheck.range(of: "go in then")
            guard phraseRange.location != NSNotFound else {
                return [] as NSArray
            }

            var results: [NSTextCheckingResult] = []
            if types & NSTextCheckingResult.CheckingType.spelling.rawValue != 0 {
                results.append(NSTextCheckingResult.spellCheckingResult(range: phraseRange))
            }
            if types & NSTextCheckingResult.CheckingType.grammar.rawValue != 0 {
                let grammarRange = NSRange(location: phraseRange.location + 3, length: phraseRange.length - 3)
                let detail: [String: Any] = [
                    NSGrammarRange: NSValue(range: NSRange(location: 0, length: grammarRange.length)),
                    NSGrammarCorrections: ["in the"],
                ]
                results.append(NSTextCheckingResult.grammarCheckingResult(range: grammarRange, details: [detail]))
                recorder.recordGrammarMarker()
            }
            return results as NSArray
        }

        let showCorrectionIndicator: ShowCorrectionIndicator = { _, _, _, _, anchorRect, _, completionHandler in
            recorder.recordAnchorRect(anchorRect)
            completionHandler?(nil)
        }

        // TextCheckerMac persists spell- and grammar-checking toggles to NSUserDefaults.standard even from the
        // *ForTesting setters; drop writes for those two keys so parallel test processes do not observe them.
        let setBoolSelector = #selector(UserDefaults.set(_:forKey:) as (UserDefaults) -> (Bool, String) -> Void)
        let setBool: SetBoolForKey = { defaults, value, key in
            if key == "WebContinuousSpellCheckingEnabled" || key == "WebGrammarCheckingEnabled" {
                return
            }
            // Route non-filtered writes through setObject:forKey: to avoid recursing into setBool:forKey:.
            defaults.set(NSNumber(value: value.boolValue), forKey: key as String)
        }

        try await withSwizzledObjectiveCInstanceMethod(
            replacing: UserDefaults.self,
            name: setBoolSelector,
            with: setBool
        ) {
            try await withSwizzledObjectiveCInstanceMethod(
                replacing: NSSpellChecker.self,
                name: NSSelectorFromString("checkString:range:types:options:inSpellDocumentWithTag:orthography:wordCount:"),
                with: checkString
            ) {
                try await withSwizzledObjectiveCInstanceMethod(
                    replacing: NSSpellChecker.self,
                    name: NSSelectorFromString(
                        "showCorrectionIndicatorOfType:primaryString:alternativeStrings:forStringInRect:view:completionHandler:"
                    ),
                    with: showCorrectionIndicator
                ) {
                    try await body(recorder)
                }
            }
        }
    }

    private func isMenuActionChecked(_ selectorName: String, in webView: WKWebView) -> Bool {
        let item = NSMenuItem(title: "", action: NSSelectorFromString(selectorName), keyEquivalent: "")
        _ = webView.validateUserInterfaceItem(item)
        return item.state == .on
    }

    private func scrollVertically(to scrollY: Double, in frame: WKFrameInfo?, of webView: WKWebView) async throws {
        try await webView.callJavaScript(in: frame, arguments: ["scrollY": scrollY]) {
            "window.scrollTo(0, scrollY)"
        }
        try await waitForCondition("the frame to scroll to y=\(scrollY)") {
            try await webView.callJavaScript(returning: Double.self, in: frame) { "return window.scrollY" } == scrollY
        }
        await webView.nextPresentationUpdate()
    }

    private func triggerCorrectionPanelAndCaptureAnchorRect(
        in frame: WKFrameInfo?,
        of webView: TestWKWebView,
        recorder: CorrectionPanelRecorder
    ) async throws -> NSRect {
        recorder.reset()

        let textInputClient = try #require(webView as? any NSTextInputClient)

        try await webView.callJavaScript(in: frame) {
            "getSelection().setPosition(document.body)"
        }
        textInputClient.insertText("Let's go in then store\n", replacementRange: NSRange(location: 0, length: 0))
        await webView.nextPresentationUpdate()

        try await waitForCondition("the spell checker to return a grammar marker") {
            recorder.didReturnGrammarMarker
        }

        // Establish an old selection in a different word so respondToChangedSelection fires below.
        try await webView.callJavaScript(in: frame) {
            """
            const range = document.createRange();
            range.setStart(document.body.firstChild, 19);
            range.collapse(true);
            const selection = getSelection();
            selection.removeAllRanges();
            selection.addRange(range);
            """
        }
        await webView.nextPresentationUpdate()

        // End-of-word for the caret in "then" is offset 16, matching both markers' endOffsets.
        try await webView.callJavaScript(in: frame) {
            """
            const range = document.createRange();
            range.setStart(document.body.firstChild, 14);
            range.collapse(true);
            const selection = getSelection();
            selection.removeAllRanges();
            selection.addRange(range);
            """
        }

        try await waitForCondition("the correction panel indicator to be shown") {
            recorder.capturedAnchorRect != nil
        }
        return try #require(recorder.capturedAnchorRect)
    }
}

#endif // WTF_PLATFORM_MAC
