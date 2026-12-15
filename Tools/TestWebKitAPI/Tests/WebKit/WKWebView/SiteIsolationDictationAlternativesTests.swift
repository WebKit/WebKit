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
private import Foundation
private import TestWebKitAPILibrary
private import TestWebKitAPILibrary.Helpers.cocoa.TestWKWebView
import Testing
private import WebKit
private import WebKit_Private.WKFrameInfoPrivate

import struct Foundation.URL
import struct Swift.String

@MainActor
private final class CorrectionIndicatorRecorder {
    struct Indicator {
        let type: NSSpellChecker.CorrectionIndicatorType
        let primaryString: String?
        let alternativeStrings: [String]?
        let anchorRect: NSRect
    }

    private(set) var lastIndicator: Indicator?

    func reset() {
        lastIndicator = nil
    }

    func record(
        type: NSSpellChecker.CorrectionIndicatorType,
        primaryString: String?,
        alternativeStrings: [String]?,
        anchorRect: NSRect
    ) {
        lastIndicator = Indicator(
            type: type,
            primaryString: primaryString,
            alternativeStrings: alternativeStrings,
            anchorRect: anchorRect
        )
    }
}

// The tests swizzle an NSSpellChecker instance method, so they must not run concurrently with each other within this
// suite.
@MainActor
@Suite(.serialized, .timeLimit(.minutes(1)))
struct SiteIsolationDictationAlternativesTests {
    enum ScrolledFrames: String, CaseIterable, Sendable, CustomTestStringConvertible {
        case none
        case mainFrame
        case iframe
        case mainFrameAndIframe

        var scrollsMainFrame: Bool {
            switch self {
            case .mainFrame, .mainFrameAndIframe: true
            case .none, .iframe: false
            }
        }

        var scrollsIframe: Bool {
            switch self {
            case .iframe, .mainFrameAndIframe: true
            case .none, .mainFrame: false
            }
        }

        var mainFrameHTML: String {
            if scrollsMainFrame {
                """
                <body style='margin: 0; height: 2000px'>\
                <iframe id='iframe' style='display: block; margin-left: 100px; margin-top: 500px; width: 500px; height: 300px; border: none;' \
                src='https://webkit.org/subframe'></iframe></body>
                """
            } else {
                """
                <body style='margin: 0'>\
                <iframe id='iframe' style='margin: 100px; width: 500px; height: 300px; border: none;' \
                src='https://webkit.org/subframe'></iframe></body>
                """
            }
        }

        var subframeHTML: String {
            if scrollsIframe {
                "<body contenteditable style='margin: 0; padding-top: 500px; min-height: 1000px; font-family: monospace; font-size: 24px;'></body>"
            } else {
                "<body contenteditable style='margin: 0; font-family: monospace; font-size: 24px;'></body>"
            }
        }

        var testDescription: String { rawValue }
    }

    @Test(arguments: ScrolledFrames.allCases)
    func dictationAlternativesAnchorInCrossOriginIframe(scrolledFrames: ScrolledFrames) async throws {
        var server = try HTTPServer(protocol: .httpsProxy) {
            Route("/control") {
                "<body contenteditable style='margin: 100px 0 0 100px; font-family: monospace; font-size: 24px; width: 500px;'></body>"
            }

            Route("/mainframe") {
                scrolledFrames.mainFrameHTML
            }

            Route("/subframe") {
                scrolledFrames.subframeHTML
            }
        }

        try await server.run { serverConfiguration in
            try await withRecordedCorrectionIndicators { recorder in
                let (webView, navigationDelegate) = siteIsolatedWebViewAndDelegate(
                    configuration: .init(httpsProxyFor: serverConfiguration),
                    frame: CGRect(x: 0, y: 0, width: 800, height: 600)
                )
                defer { extendLifetime(navigationDelegate) }

                webView.load(URLRequest(url: try #require(URL(string: "https://example.com/control"))))
                try await navigationDelegate.waitForDidFinishNavigation()
                await webView.nextPresentationUpdate()

                let controlRect = try await triggerDictationAlternativesAndCaptureAnchorRect(
                    frame: nil,
                    in: webView,
                    recorder: recorder
                )
                #expect(!controlRect.isEmpty)

                webView.load(URLRequest(url: try #require(URL(string: "https://example.com/mainframe"))))
                try await navigationDelegate.waitForDidFinishNavigation()
                await webView.nextPresentationUpdate()
                #expect(
                    await webView.frameTreesInProcesses() == [
                        .local("https://example.com", children: [.remote]),
                        .remote(children: [.local("https://webkit.org")]),
                    ]
                )

                try await webView.callJavaScript { "document.getElementById('iframe').focus()" }
                var focusedFrame: WKFrameInfo?
                try await waitForCondition("the cross-origin iframe to have focus") {
                    focusedFrame = await webView.firstChildFrame
                    return focusedFrame?._isFocused ?? false
                }
                let childFrame = try #require(focusedFrame)

                if scrolledFrames.scrollsMainFrame {
                    try await scroll(frame: nil, toY: 400, in: webView)
                }
                if scrolledFrames.scrollsIframe {
                    try await scroll(frame: childFrame, toY: 500, in: webView)
                }

                let rect = try await triggerDictationAlternativesAndCaptureAnchorRect(
                    frame: childFrame,
                    in: webView,
                    recorder: recorder
                )

                // If the anchor rect were left in the iframe's local root-view coordinates instead of being converted
                // to main-frame view coordinates, this would not match the control's on-screen position.
                #expect(abs(rect.origin.x - controlRect.origin.x) <= 2)
                #expect(abs(rect.origin.y - controlRect.origin.y) <= 2)
            }
        }
    }

    private func withRecordedCorrectionIndicators(
        _ body: @MainActor (CorrectionIndicatorRecorder) async throws -> Void
    ) async throws {
        let recorder = CorrectionIndicatorRecorder()
        let showCorrectionIndicator:
            @MainActor @convention(block) (
                NSSpellChecker,
                NSSpellChecker.CorrectionIndicatorType,
                NSString?,
                NSArray?,
                NSRect,
                NSView?,
                (@convention(block) (NSString?) -> Void)?
            ) -> Void = { _, type, primaryString, alternativeStrings, anchorRect, _, completionHandler in
                recorder.record(
                    type: type,
                    primaryString: primaryString as String?,
                    alternativeStrings: alternativeStrings as? [String],
                    anchorRect: anchorRect
                )
                completionHandler?(nil)
            }

        try await withSwizzledObjectiveCInstanceMethod(
            replacing: NSSpellChecker.self,
            name: #selector(
                NSSpellChecker.showCorrectionIndicator(
                    of:
                    primaryString:
                    alternativeStrings:
                    forStringIn:
                    view:
                    completionHandler:
                )
            ),
            with: showCorrectionIndicator
        ) {
            try await body(recorder)
        }
    }

    private func scroll(frame: WKFrameInfo?, toY y: Int, in webView: TestWKWebView) async throws {
        try await webView.callJavaScript(in: frame, arguments: ["y": y]) {
            "window.scrollTo(0, y)"
        }
        try await waitForCondition("scrollY to reach \(y)") {
            try await webView.callJavaScript(returning: Int.self, in: frame) {
                "return Math.trunc(window.scrollY)"
            } == y
        }
        await webView.nextPresentationUpdate()
    }

    private func triggerDictationAlternativesAndCaptureAnchorRect(
        frame: WKFrameInfo?,
        in webView: TestWKWebView,
        recorder: CorrectionIndicatorRecorder
    ) async throws -> NSRect {
        recorder.reset()

        try await webView.callJavaScript(in: frame) {
            "getSelection().setPosition(document.body)"
        }

        let alternatives = NSTextAlternatives(primaryString: "hello", alternativeStrings: ["yellow"])
        let attributedString = NSMutableAttributedString(string: "hello world")
        attributedString.addAttribute(.textAlternatives, value: alternatives, range: NSRange(location: 0, length: 5))

        let textInputClient = try #require(webView as? any NSTextInputClient)
        textInputClient.insertText(attributedString, replacementRange: NSRange(location: NSNotFound, length: 0))

        try await waitForCondition("the dictated text to be inserted") {
            try await webView.callJavaScript(returning: String.self, in: frame) {
                "return document.body.textContent"
            } == "hello world"
        }
        // Let the zero-delay editor UI update timer from dictation finish before changing selection.
        try await webView.callJavaScript(in: frame) {
            "await new Promise(resolve => setTimeout(resolve, 0))"
        }
        await webView.nextPresentationUpdate()

        // Establish an old selection in a different word so respondToChangedSelection fires below.
        try await webView.callJavaScript(in: frame) {
            """
            getSelection().setPosition(document.body.firstChild, 8);
            await new Promise(resolve => setTimeout(resolve, 0));
            """
        }
        await webView.nextPresentationUpdate()

        // End-of-word for the caret in "hello" is offset 5, matching the dictation alternatives marker's endOffset.
        try await webView.callJavaScript(in: frame) {
            "getSelection().setPosition(document.body.firstChild, 2)"
        }

        try await waitForCondition("the dictation alternatives indicator to be shown") {
            recorder.lastIndicator != nil
        }

        let indicator = try #require(recorder.lastIndicator)
        #expect(indicator.type == .guesses)
        #expect(indicator.primaryString == "hello")
        #expect(indicator.alternativeStrings == ["yellow"])
        return indicator.anchorRect
    }
}

#endif // WTF_PLATFORM_MAC
