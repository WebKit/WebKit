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

private import Darwin
import Foundation
private import TestWebKitAPILibrary
import Testing
import WebKit
private import WebKit_Private.WKFrameInfoPrivate
private import WebKit_Private.WKNavigationDelegatePrivate
private import WebKit_Private.WKWebViewPrivate
private import WebKit_Private._WKFrameTreeNode

import struct Foundation.URL
import struct Swift.String

// A page only keeps one file open panel listener in the UI process. With site isolation, cross-site frames in separate
// processes can each ask to open a file panel: an active process's pending panel blocks requests from other frames,
// while a panel whose opening process has exited is replaced by the next request, and a panel whose opening frame is
// removed or navigates to another site is cancelled.

@MainActor
private final class OpenPanel {
    let frame: WKFrameInfo
    private var completionHandler: (@MainActor ([URL]?) -> Void)?

    init(frame: WKFrameInfo, completionHandler: @escaping @MainActor ([URL]?) -> Void) {
        self.frame = frame
        self.completionHandler = completionHandler
    }

    func complete(with urls: [URL]?) {
        guard let completionHandler = self.completionHandler.take() else {
            return
        }
        completionHandler(urls)
    }
}

@MainActor
private final class OpenPanelRecorder: NSObject, WKUIDelegate {
    private var allPanels: [OpenPanel] = []
    private var unawaitedPanels: [OpenPanel] = []

    var openedPanelCount: Int {
        allPanels.count
    }

    func nextPanel(timeout: Duration = .seconds(10)) async throws -> OpenPanel {
        try await waitForCondition("a file open panel to be requested", timeout: timeout) {
            !unawaitedPanels.isEmpty
        }
        return unawaitedPanels.removeFirst()
    }

    func cancelUncompletedPanels() {
        for panel in allPanels {
            panel.complete(with: nil)
        }
    }

    func webView(
        _ webView: WKWebView,
        runOpenPanelWith parameters: WKOpenPanelParameters,
        initiatedByFrame frame: WKFrameInfo,
        completionHandler: @escaping @MainActor ([URL]?) -> Void
    ) {
        let panel = OpenPanel(frame: frame, completionHandler: completionHandler)
        allPanels.append(panel)
        unawaitedPanels.append(panel)
    }
}

@MainActor
@Suite(.timeLimit(.minutes(1)))
struct SiteIsolationFileOpenPanelTests {
    private static let expectedFrameTrees: FrameTreesInProcesses = [
        .local("https://example.com", children: [.remote, .remote]),
        .remote(children: [.local("https://domain2.com"), .remote]),
        .remote(children: [.remote, .local("https://domain3.com")]),
    ]

    // The first and third subframes are from the same site, so they share a process.
    private static let expectedFrameTreesWithSameSiteSubframes: FrameTreesInProcesses = [
        .local("https://example.com", children: [.remote, .remote, .remote]),
        .remote(children: [.local("https://domain2.com"), .remote, .local("https://domain2.com")]),
        .remote(children: [.remote, .local("https://domain3.com"), .remote]),
    ]

    @Test
    func fileOpenPanelRequestWhileAnotherFramesPanelIsOpen() async throws {
        var server = try HTTPServer(protocol: .httpsProxy) {
            Route("/mainframe") {
                """
                <iframe src='https://domain2.com/subframe'></iframe>
                <iframe src='https://domain3.com/subframe'></iframe>
                """
            }

            Route("/subframe") {
                """
                <!DOCTYPE html>
                <input type='file'>
                <script>
                window.cancelCount = 0;
                document.querySelector('input').addEventListener('cancel', () => { window.cancelCount++; });
                </script>
                """
            }
        }

        try await withTemporaryDirectory { temporaryDirectory in
            try await server.run { serverConfiguration in
                let (webView, navigationDelegate, uiDelegate) = Self.makeWebView(httpsProxyFor: serverConfiguration)
                defer {
                    uiDelegate.cancelUncompletedPanels()
                    extendLifetime((webView, navigationDelegate, uiDelegate))
                }

                let (firstFrame, secondFrame) = try await Self.loadMainFrameAndSubframes(
                    in: webView,
                    navigationDelegate: navigationDelegate
                )

                try await Self.showPicker(in: firstFrame, of: webView)
                let firstPanel = try await uiDelegate.nextPanel()
                expectEqual(firstPanel.frame.securityOrigin.host, "domain2.com")

                // The second frame's request is refused, and the open panel is left alone.
                // A cancel event means that frame's process is no longer waiting on a panel.
                try await Self.showPicker(in: secondFrame, of: webView)
                try await waitForCondition("the second frame's file input to fire cancel") {
                    try await webView.callJavaScript(returning: Int.self, in: secondFrame) { "return window.cancelCount" } >= 1
                }
                expectEqual(try await webView.callJavaScript(returning: Int.self, in: firstFrame) { "return window.cancelCount" }, 0)
                expectEqual(uiDelegate.openedPanelCount, 1)

                // On iOS, chosen files are copied and a file that does not exist is dropped.
                let fileURL = temporaryDirectory.appending(path: "test", directoryHint: .notDirectory)
                try Data().write(to: fileURL)
                firstPanel.complete(with: [fileURL])
                try await waitForCondition("the first frame's file input to receive the chosen file") {
                    try await Self.fileCount(in: firstFrame, of: webView) == 1
                }

                // Both processes can still open a panel.
                try await Self.showPicker(in: secondFrame, of: webView)
                let secondPanel = try await uiDelegate.nextPanel()
                expectEqual(secondPanel.frame.securityOrigin.host, "domain3.com")
                expectEqual(uiDelegate.openedPanelCount, 2)
                secondPanel.complete(with: nil)

                try await Self.showPicker(in: firstFrame, of: webView)
                let thirdPanel = try await uiDelegate.nextPanel()
                expectEqual(thirdPanel.frame.securityOrigin.host, "domain2.com")
                expectEqual(uiDelegate.openedPanelCount, 3)
                thirdPanel.complete(with: nil)
            }
        }
    }

    @Test
    func fileOpenPanelRequestAfterTheOpeningFramesProcessExits() async throws {
        var server = try HTTPServer(protocol: .httpsProxy) {
            Route("/mainframe") {
                """
                <iframe src='https://domain2.com/subframe'></iframe>
                <iframe src='https://domain3.com/subframe'></iframe>
                """
            }

            Route("/subframe") {
                """
                <!DOCTYPE html>
                <input type='file'>
                """
            }
        }

        try await withTemporaryDirectory { temporaryDirectory in
            try await server.run { serverConfiguration in
                let (webView, navigationDelegate, uiDelegate) = Self.makeWebView(httpsProxyFor: serverConfiguration)
                defer {
                    uiDelegate.cancelUncompletedPanels()
                    extendLifetime((webView, navigationDelegate, uiDelegate))
                }

                let (firstFrame, secondFrame) = try await Self.loadMainFrameAndSubframes(
                    in: webView,
                    navigationDelegate: navigationDelegate
                )

                try await Self.showPicker(in: firstFrame, of: webView)
                let stalePanel = try await uiDelegate.nextPanel()
                expectEqual(stalePanel.frame.securityOrigin.host, "domain2.com")

                let firstFramePID = firstFrame._processIdentifier
                try requireEqual(firstFramePID > 0, true)
                try requireEqual(kill(firstFramePID, SIGKILL), 0)
                // Subframe process terminations also fire webContentProcessDidTerminate, after shutDown() clears m_connection.
                let terminationReason = await navigationDelegate.waitForWebContentProcessDidTerminate()
                expectEqual(terminationReason, .crash)
                try await waitForCondition("the first frame's process to exit") {
                    !isProcessRunning(firstFramePID)
                }

                // Nothing is waiting on the first panel anymore, so the second frame's request replaces it.
                try await Self.showPicker(in: secondFrame, of: webView)
                let replacementPanel = try await uiDelegate.nextPanel()
                expectEqual(replacementPanel.frame.securityOrigin.host, "domain3.com")
                expectEqual(uiDelegate.openedPanelCount, 2)

                // Closing the stale panel does not disturb the one that replaced it.
                stalePanel.complete(with: nil)

                // On iOS, chosen files are copied and a file that does not exist is dropped.
                let fileURL = temporaryDirectory.appending(path: "test", directoryHint: .notDirectory)
                try Data().write(to: fileURL)
                replacementPanel.complete(with: [fileURL])
                try await waitForCondition("the second frame's file input to receive the chosen file") {
                    try await Self.fileCount(in: secondFrame, of: webView) == 1
                }
            }
        }
    }

    /// How the frame that opened a file panel loses the document that is waiting for the panel.
    enum OpeningFrameChange: String, CaseIterable, Sendable, CustomTestStringConvertible {
        /// The main frame removes the iframe.
        case iframeRemoved

        /// The iframe navigates to another site, which commits in another process.
        case iframeNavigatedToAnotherSite

        /// A main frame script that changes the first iframe.
        var script: String {
            switch self {
            case .iframeRemoved: "document.querySelector('iframe').remove()"
            case .iframeNavigatedToAnotherSite: "document.querySelector('iframe').src = 'https://domain4.com/subframe'"
            }
        }

        /// The frame trees after the change.
        fileprivate var expectedFrameTrees: FrameTreesInProcesses {
            switch self {
            case .iframeRemoved:
                [
                    .local("https://example.com", children: [.remote, .remote]),
                    .remote(children: [.remote, .local("https://domain2.com")]),
                    .remote(children: [.local("https://domain3.com"), .remote]),
                ]
            case .iframeNavigatedToAnotherSite:
                [
                    .local("https://example.com", children: [.remote, .remote, .remote]),
                    .remote(children: [.remote, .remote, .local("https://domain2.com")]),
                    .remote(children: [.remote, .local("https://domain3.com"), .remote]),
                    .remote(children: [.local("https://domain4.com"), .remote, .remote]),
                ]
            }
        }

        var testDescription: String { rawValue }
    }

    @Test(arguments: OpeningFrameChange.allCases)
    func fileOpenPanelRequestAfterTheOpeningFrameIsRemovedOrNavigatesAway(change: OpeningFrameChange) async throws {
        var server = try HTTPServer(protocol: .httpsProxy) {
            Route("/mainframe") {
                """
                <iframe src='https://domain2.com/subframe'></iframe>
                <iframe src='https://domain3.com/subframe'></iframe>
                <iframe src='https://domain2.com/subframe'></iframe>
                """
            }

            Route("/subframe") {
                """
                <!DOCTYPE html>
                <input type='file'>
                """
            }
        }

        try await withTemporaryDirectory { temporaryDirectory in
            try await server.run { serverConfiguration in
                let (webView, navigationDelegate, uiDelegate) = Self.makeWebView(httpsProxyFor: serverConfiguration)
                defer {
                    uiDelegate.cancelUncompletedPanels()
                    extendLifetime((webView, navigationDelegate, uiDelegate))
                }

                let subframes = try await Self.loadMainFrame(
                    in: webView,
                    navigationDelegate: navigationDelegate,
                    subframeHosts: ["domain2.com", "domain3.com", "domain2.com"],
                    expectedFrameTrees: Self.expectedFrameTreesWithSameSiteSubframes
                )
                let (openingFrame, otherSiteFrame, sameSiteFrame) = (subframes[0], subframes[1], subframes[2])
                let openingFramePID = openingFrame._processIdentifier
                try requireEqual(sameSiteFrame._processIdentifier, openingFramePID)

                try await Self.showPicker(in: openingFrame, of: webView)
                let stalePanel = try await uiDelegate.nextPanel()
                expectEqual(stalePanel.frame.securityOrigin.host, "domain2.com")

                try await webView.callJavaScript { change.script }
                try await waitForCondition("the first iframe to change", timeout: .seconds(10)) {
                    await webView.frameTreesInProcesses() == change.expectedFrameTrees
                }

                // Unlike when the opening frame's process exits, the same-site frame keeps that process running.
                try requireEqual(isProcessRunning(openingFramePID), true)

                // The first panel's request was cancelled, so the other site's frame can open a panel.
                try await Self.showPicker(in: otherSiteFrame, of: webView)
                let replacementPanel = try await uiDelegate.nextPanel()
                expectEqual(replacementPanel.frame.securityOrigin.host, "domain3.com")
                expectEqual(uiDelegate.openedPanelCount, 2)

                // Closing the stale panel does not disturb the one that replaced it.
                stalePanel.complete(with: nil)

                // On iOS, chosen files are copied and a file that does not exist is dropped.
                let fileURL = temporaryDirectory.appending(path: "test", directoryHint: .notDirectory)
                try Data().write(to: fileURL)
                replacementPanel.complete(with: [fileURL])
                try await waitForCondition("the other site's frame's file input to receive the chosen file") {
                    try await Self.fileCount(in: otherSiteFrame, of: webView) == 1
                }

                // The opening frame's process heard that its request is over, so its other frame can open a panel.
                try await Self.showPicker(in: sameSiteFrame, of: webView)
                let sameSitePanel = try await uiDelegate.nextPanel()
                expectEqual(sameSitePanel.frame.securityOrigin.host, "domain2.com")
                expectEqual(uiDelegate.openedPanelCount, 3)
                sameSitePanel.complete(with: nil)
            }
        }
    }

    private static func makeWebView(
        httpsProxyFor serverConfiguration: HTTPServer.Configuration
    ) -> (webView: TestWKWebView, navigationDelegate: TestNavigationDelegate, uiDelegate: OpenPanelRecorder) {
        let configuration = WKWebViewConfiguration(httpsProxyFor: serverConfiguration)
        configuration.setFeature("SiteIsolationSharedProcessEnabled", enabled: false)
        let (webView, navigationDelegate) = siteIsolatedWebViewAndDelegate(configuration: configuration)
        let uiDelegate = OpenPanelRecorder()
        webView.uiDelegate = uiDelegate
        return (webView, navigationDelegate, uiDelegate)
    }

    private static func loadMainFrameAndSubframes(
        in webView: TestWKWebView,
        navigationDelegate: TestNavigationDelegate
    ) async throws -> (firstFrame: WKFrameInfo, secondFrame: WKFrameInfo) {
        let subframes = try await loadMainFrame(
            in: webView,
            navigationDelegate: navigationDelegate,
            subframeHosts: ["domain2.com", "domain3.com"],
            expectedFrameTrees: expectedFrameTrees
        )
        try requireEqual(subframes[0]._processIdentifier != subframes[1]._processIdentifier, true)
        return (subframes[0], subframes[1])
    }

    private static func loadMainFrame(
        in webView: TestWKWebView,
        navigationDelegate: TestNavigationDelegate,
        subframeHosts: [String],
        expectedFrameTrees: FrameTreesInProcesses
    ) async throws -> [WKFrameInfo] {
        let mainURL = try requireNonNil(URL(string: "https://example.com/mainframe"))
        webView.load(URLRequest(url: mainURL))
        try await navigationDelegate.waitForDidFinishNavigation()

        var childFrames: [_WKFrameTreeNode] = []
        try await waitForCondition("the cross-site subframes to load") {
            let mainFrame: _WKFrameTreeNode? = await webView._frames()
            childFrames = mainFrame?.childFrames ?? []
            return childFrames.count == subframeHosts.count
        }

        let subframes = childFrames.map { node -> WKFrameInfo in node.info }
        expectEqual(subframes.map { $0.securityOrigin.host }, subframeHosts)
        expectEqual(await webView.frameTreesInProcesses(), expectedFrameTrees)
        return subframes
    }

    private static func showPicker(in frame: WKFrameInfo, of webView: WKWebView) async throws {
        try await webView.callJavaScript(in: frame) { "document.querySelector('input').showPicker()" }
    }

    private static func fileCount(in frame: WKFrameInfo, of webView: WKWebView) async throws -> Int {
        try await webView.callJavaScript(returning: Int.self, in: frame) {
            "return document.querySelector('input').files.length"
        }
    }
}
