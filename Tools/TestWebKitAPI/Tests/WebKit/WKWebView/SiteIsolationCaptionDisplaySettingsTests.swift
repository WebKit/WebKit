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
import Foundation
private import TestWebKitAPILibrary
private import TestWebKitAPILibrary.Helpers.cocoa.TestWKWebView
import Testing
import WebKit

import struct Foundation.URL
import struct Swift.String

#if ENABLE_MEDIA_CONTROLS_CONTEXT_MENUS
private import CoreGraphics
private import QuartzCore
private import TestWebKitAPILibrary.Helpers.cocoa.WKWebViewConfigurationExtras

// WebAVPlayerLayer is declared in WebCore's C++ headers, so message it through Objective-C instead of importing WebCore.
@MainActor
@objc
private protocol WebAVPlayerLayerCaptionPreviewing {
    @objc(setCaptionPreviewProfileID:position:text:)
    func setCaptionPreviewProfileID(_ profileID: String, position: CGPoint, text: String?)

    @objc(stopShowingCaptionPreview)
    func stopShowingCaptionPreview()
}

extension CALayer {
    fileprivate func firstDescendantOrSelf(of kind: AnyClass) -> CALayer? {
        if isKind(of: kind) {
            return self
        }
        for sublayer in sublayers ?? [] {
            if let match = sublayer.firstDescendantOrSelf(of: kind) {
                return match
            }
        }
        return nil
    }
}
#endif // ENABLE_MEDIA_CONTROLS_CONTEXT_MENUS

// Records the locations at which WebKit pops up caption display settings menus, without presenting them on screen.
@MainActor
private final class MenuPopupRecorder {
    private var poppedUpLocations: [NSPoint] = []

    func recordPopup(at location: NSPoint) {
        poppedUpLocations.append(location)
    }

    func reset() {
        poppedUpLocations.removeAll()
    }

    func nextLocation() async throws -> NSPoint {
        try await waitForCondition("the caption display settings menu to pop up") {
            !poppedUpLocations.isEmpty
        }
        return poppedUpLocations.removeFirst()
    }
}

// The menu-location tests swizzle -[NSMenu popUpMenuPositioningItem:atLocation:inView:], so they must not run
// concurrently with each other in the same process.
@MainActor
@Suite(.serialized, .timeLimit(.minutes(1)))
struct SiteIsolationCaptionDisplaySettingsTests {
    private static let webViewFrame = CGRect(x: 0, y: 0, width: 800, height: 600)

    private static let mainFrameHTML =
        "<body style='margin: 0'><iframe style='margin: 100px; width: 500px; height: 300px; border: none;' src='https://domain2.com/subframe'></iframe></body>"

    private static let subframeHTML =
        "<body style='margin: 0'><div id='target' style='position: absolute; left: 10px; top: 20px; width: 30px; height: 40px;'></div><video id='video'></video></body>"

    // "bottom right" places the menu at the bottom-right corner of the anchor bounds regardless of the menu's size.
    private static let showCaptionDisplaySettingsScript = "video.showCaptionDisplaySettings({ positionArea: 'bottom right' })"

    // The bottom-right corner of #target: the iframe's offset (100, 100) plus the target's (10, 20) and size (30, 40).
    private static let targetBottomRightInWebView = NSPoint(x: 140, y: 160)

    // A point inside the iframe, in window coordinates, and the same point in the (flipped) web view's coordinates.
    private static let mousePointInWindow = NSPoint(x: 300, y: 350)
    private static let mousePointInWebView = NSPoint(x: 300, y: 250)

    #if ENABLE_MEDIA_CONTROLS_CONTEXT_MENUS
    @Test
    func captionDisplaySettingsPreviewInCrossSiteIframe() async throws {
        let videoURL = try #require(Bundle.testResources.url(forResource: "video-with-audio", withExtension: "mp4"))
        let videoData = try Data(contentsOf: videoURL)

        var server = try HTTPServer(protocol: .httpsProxy) {
            Route("/mainframe") {
                "<iframe src='https://webkit.org/iframe'></iframe>"
            }

            Route("/iframe", headerFields: ["Content-Type": "text/html"]) {
                "<video id='video' controls muted autoplay src='/video-with-audio.mp4'></video>"
            }

            Route("/video-with-audio.mp4") {
                videoData
            }
        }

        try await server.run { serverConfiguration in
            let configuration = WKWebViewConfiguration._test_configurationWithTestPlugInClassName(
                "WebProcessPlugInWithInternals",
                configureJSCForTesting: true
            )
            configuration.websiteDataStore = WKWebViewConfiguration(httpsProxyFor: serverConfiguration).websiteDataStore

            let (webView, navigationDelegate) = siteIsolatedWebViewAndDelegate(
                configuration: configuration,
                frame: Self.webViewFrame
            )
            defer {
                webView.hostWindow()?.close()
                extendLifetime((webView, navigationDelegate))
            }

            webView.load(URLRequest(url: try #require(URL(string: "https://example.com/mainframe"))))
            try await navigationDelegate.waitForDidFinishNavigation()
            #expect(
                await webView.frameTreesInProcesses() == [
                    .local("https://example.com", children: [.remote]),
                    .remote(children: [.local("https://webkit.org")]),
                ]
            )

            // The UI process hosts the iframe's video in a WebAVPlayerLayer, which AVKit asks to preview caption styles.
            let playerLayerClass: AnyClass = try #require(NSClassFromString("WebAVPlayerLayer"))
            var foundPlayerLayer: CALayer?
            try await waitForCondition("the iframe video's WebAVPlayerLayer to appear in the layer tree", timeout: .seconds(10)) {
                foundPlayerLayer = webView.layer?.firstDescendantOrSelf(of: playerLayerClass)
                return foundPlayerLayer != nil
            }
            let playerLayer = try #require(foundPlayerLayer)
            let childFrame = try #require(await webView.firstChildFrame)

            let previewCueCount = {
                try await webView.callJavaScript(returning: Int.self, in: childFrame) {
                    #"return internals.shadowRoot(document.getElementById('video')).querySelectorAll('[useragentpart="-internal-cue-background"]').length"#
                }
            }
            #expect(try await previewCueCount() == 0)

            let startedPreview: Void? = (playerLayer as AnyObject).setCaptionPreviewProfileID?("TestProfile", position: .zero, text: nil)
            try #require(startedPreview != nil)
            try await waitForCondition("the caption preview cue to appear in the cross-site iframe", timeout: .seconds(10)) {
                try await previewCueCount() == 1
            }

            let stoppedPreview: Void? = (playerLayer as AnyObject).stopShowingCaptionPreview?()
            try #require(stoppedPreview != nil)
            try await waitForCondition("the caption preview cue to disappear from the cross-site iframe", timeout: .seconds(10)) {
                try await previewCueCount() == 0
            }
        }
    }
    #endif // ENABLE_MEDIA_CONTROLS_CONTEXT_MENUS

    @Test
    func captionDisplaySettingsAnchorNodeInCrossOriginIframe() async throws {
        try await checkCaptionDisplaySettingsMenuLocationInCrossOriginIframe(expectedLocation: Self.targetBottomRightInWebView) {
            webView,
            childFrame in
            try await webView.callJavaScript(in: childFrame) {
                "await video.showCaptionDisplaySettings({ anchorNode: target, positionArea: 'bottom right' })"
            }
        }
    }

    @Test
    func captionDisplaySettingsAnchorNodeInScrolledCrossOriginIframeWithScrolledMainFrame() async throws {
        let scrolledMainFrameHTML =
            "<body style='margin: 0; height: 2000px'><iframe style='display: block; margin-left: 100px; margin-top: 500px; width: 500px; height: 300px; border: none;' src='https://domain2.com/subframe'></iframe></body>"
        let scrolledSubframeHTML =
            "<body style='margin: 0; height: 2000px'><div id='target' style='position: absolute; left: 10px; top: 520px; width: 30px; height: 40px;'></div><video id='video'></video></body>"

        try await checkCaptionDisplaySettingsMenuLocationInCrossOriginIframe(
            mainFrameHTML: scrolledMainFrameHTML,
            subframeHTML: scrolledSubframeHTML,
            expectedLocation: Self.targetBottomRightInWebView,
            prepare: { webView, childFrame in
                try await webView.callJavaScript { "window.scrollTo(0, 400)" }
                try await waitForCondition("the main frame to scroll to y = 400") {
                    try await webView.callJavaScript(returning: Double.self) { "return window.scrollY" } == 400
                }
                try await webView.callJavaScript(in: childFrame) { "window.scrollTo(0, 500)" }
                try await waitForCondition("the iframe to scroll to y = 500") {
                    try await webView.callJavaScript(returning: Double.self, in: childFrame) { "return window.scrollY" } == 500
                }
                await webView.nextPresentationUpdate()
            },
            showCaptionDisplaySettings: { webView, childFrame in
                try await webView.callJavaScript(in: childFrame) {
                    "await video.showCaptionDisplaySettings({ anchorNode: target, positionArea: 'bottom right' })"
                }
            }
        )
    }

    @Test
    func captionDisplaySettingsEventTargetInCrossOriginIframe() async throws {
        // Without an anchor node, the target of the current non-mouse event is used as the anchor.
        try await checkCaptionDisplaySettingsMenuLocationInCrossOriginIframe(expectedLocation: Self.targetBottomRightInWebView) {
            webView,
            childFrame in
            try await webView.callJavaScript(in: childFrame) {
                """
                let promise;
                target.addEventListener('custom', () => { promise = \(Self.showCaptionDisplaySettingsScript); });
                target.dispatchEvent(new Event('custom'));
                await promise;
                """
            }
        }
    }

    @Test
    func captionDisplaySettingsMouseEventLocationInCrossOriginIframe() async throws {
        // Without an anchor node, the location of the current mouse event is used as the anchor.
        try await checkCaptionDisplaySettingsMenuLocationInCrossOriginIframe(expectedLocation: Self.mousePointInWebView) {
            webView,
            childFrame in
            try await webView.callJavaScript(in: childFrame) {
                "addEventListener('mousedown', () => { \(Self.showCaptionDisplaySettingsScript); })"
            }
            webView.mouseDown(at: Self.mousePointInWindow, simulatePressure: false)
            webView.mouseUp(at: Self.mousePointInWindow)
        }
    }

    @Test
    func captionDisplaySettingsLastKnownMousePositionInCrossOriginIframe() async throws {
        // Without an anchor node or a current event, the last known mouse position is used as the anchor.
        try await checkCaptionDisplaySettingsMenuLocationInCrossOriginIframe(expectedLocation: Self.mousePointInWebView) {
            webView,
            childFrame in
            try await webView.callJavaScript(in: childFrame) {
                "window.didReceiveMouseMove = false; addEventListener('mousemove', () => { window.didReceiveMouseMove = true; })"
            }
            webView.mouseMove(to: NSPoint(x: 10, y: 10), with: [])
            webView.mouseMove(to: Self.mousePointInWindow, with: [])
            try await waitForCondition("the iframe to receive the mousemove event") {
                try await webView.callJavaScript(returning: Bool.self, in: childFrame) { "return window.didReceiveMouseMove" }
            }
            try await webView.callJavaScript(in: childFrame) {
                "await \(Self.showCaptionDisplaySettingsScript)"
            }
        }
    }

    private func checkCaptionDisplaySettingsMenuLocationInCrossOriginIframe(
        mainFrameHTML: String = Self.mainFrameHTML,
        subframeHTML: String = Self.subframeHTML,
        expectedLocation: NSPoint,
        prepare: ((TestWKWebView, WKFrameInfo) async throws -> Void)? = nil,
        showCaptionDisplaySettings: (TestWKWebView, WKFrameInfo) async throws -> Void,
        sourceLocation: SourceLocation = #_sourceLocation
    ) async throws {
        var server = try HTTPServer(protocol: .httpsProxy) {
            Route("/control") {
                mainFrameHTML.replacing("domain2.com", with: "domain1.com")
            }

            Route("/mainframe") {
                mainFrameHTML
            }

            Route("/subframe") {
                subframeHTML
            }
        }

        try await server.run { serverConfiguration in
            let configuration = WKWebViewConfiguration(httpsProxyFor: serverConfiguration)
            configuration.setFeature("CaptionDisplaySettingsEnabled", enabled: true)
            let (webView, navigationDelegate) = siteIsolatedWebViewAndDelegate(
                configuration: configuration,
                frame: Self.webViewFrame
            )
            defer {
                webView.hostWindow()?.close()
                extendLifetime((webView, navigationDelegate))
            }

            let recorder = MenuPopupRecorder()
            let popUpMenu: @MainActor @convention(block) (NSMenu, NSMenuItem?, NSPoint, NSView?) -> Bool = { _, _, location, _ in
                recorder.recordPopup(at: location)
                return false
            }

            try await withSwizzledObjectiveCInstanceMethod(
                replacing: NSMenu.self,
                name: #selector(NSMenu.popUp(positioning:at:in:)),
                with: popUpMenu
            ) {
                // The control page uses a same-origin iframe, which is in the main frame's process.
                let controlLocation = try await loadAndCaptureCaptionDisplaySettingsMenuLocation(
                    in: webView,
                    navigationDelegate: navigationDelegate,
                    recorder: recorder,
                    urlString: "https://domain1.com/control",
                    expectedFrameTrees: [.local("https://domain1.com", children: [.local("https://domain1.com")])],
                    prepare: prepare,
                    showCaptionDisplaySettings: showCaptionDisplaySettings,
                    sourceLocation: sourceLocation
                )
                #expect(abs(controlLocation.x - expectedLocation.x) <= 1, sourceLocation: sourceLocation)
                #expect(abs(controlLocation.y - expectedLocation.y) <= 1, sourceLocation: sourceLocation)

                let crossOriginLocation = try await loadAndCaptureCaptionDisplaySettingsMenuLocation(
                    in: webView,
                    navigationDelegate: navigationDelegate,
                    recorder: recorder,
                    urlString: "https://domain1.com/mainframe",
                    expectedFrameTrees: [
                        .local("https://domain1.com", children: [.remote]),
                        .remote(children: [.local("https://domain2.com")]),
                    ],
                    prepare: prepare,
                    showCaptionDisplaySettings: showCaptionDisplaySettings,
                    sourceLocation: sourceLocation
                )

                // If the anchor bounds were left in the iframe's local root-view coordinates instead of being
                // converted to main-frame view coordinates, the menu would be offset by the iframe's position.
                #expect(abs(crossOriginLocation.x - expectedLocation.x) <= 1, sourceLocation: sourceLocation)
                #expect(abs(crossOriginLocation.y - expectedLocation.y) <= 1, sourceLocation: sourceLocation)
            }
        }
    }

    private func loadAndCaptureCaptionDisplaySettingsMenuLocation(
        in webView: TestWKWebView,
        navigationDelegate: TestNavigationDelegate,
        recorder: MenuPopupRecorder,
        urlString: String,
        expectedFrameTrees: FrameTreesInProcesses,
        prepare: ((TestWKWebView, WKFrameInfo) async throws -> Void)?,
        showCaptionDisplaySettings: (TestWKWebView, WKFrameInfo) async throws -> Void,
        sourceLocation: SourceLocation
    ) async throws -> NSPoint {
        let url = try #require(URL(string: urlString), sourceLocation: sourceLocation)
        webView.load(URLRequest(url: url))
        try await navigationDelegate.waitForDidFinishNavigation()
        await webView.nextPresentationUpdate()

        #expect(await webView.frameTreesInProcesses() == expectedFrameTrees, sourceLocation: sourceLocation)
        let childFrame = try #require(await webView.firstChildFrame, sourceLocation: sourceLocation)

        if let prepare {
            try await prepare(webView, childFrame)
        }

        recorder.reset()
        try await showCaptionDisplaySettings(webView, childFrame)
        return try await recorder.nextLocation()
    }
}

#endif // WTF_PLATFORM_MAC
