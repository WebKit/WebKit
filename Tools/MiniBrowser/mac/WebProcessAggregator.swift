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

private import AppKit
private import WebKit
private import WebKit_Private
private import WebKit_Private.WKFrameInfoPrivate
private import WebKit_Private._WKFrameTreeNode

@MainActor
final class WebProcessAggregator {
    private var refreshTasks: [ObjectIdentifier: Task<Void, Never>] = [:]
    private var latestProcessesByControllerID: [ObjectIdentifier: [ProcessGroupNode]] = [:]

    init() {
        let center = NotificationCenter.default
        center.addObserver(
            self,
            selector: #selector(needsWebProcessesRefresh(_:)),
            name: .WK2BrowserWindowControllerNeedsWebProcessesRefresh,
            object: nil
        )
        center.addObserver(
            self,
            selector: #selector(windowWillClose(_:)),
            name: NSWindow.willCloseNotification,
            object: nil
        )
    }

    func processGroups(for controller: WK2BrowserWindowController) -> [ProcessGroupNode]? {
        latestProcessesByControllerID[ObjectIdentifier(controller)]
    }

    @objc
    private func windowWillClose(_ notification: Notification) {
        guard let window = notification.object as? NSWindow,
            let controller = window.windowController as? WK2BrowserWindowController
        else {
            return
        }

        let key = ObjectIdentifier(controller)
        refreshTasks.removeValue(forKey: key)?.cancel()
        latestProcessesByControllerID.removeValue(forKey: key)
    }

    @objc
    private func needsWebProcessesRefresh(_ notification: Notification) {
        guard let controller = notification.object as? WK2BrowserWindowController,
            WebProcessListWindowController.isSharedWindowVisible
        else {
            return
        }

        refresh(controller)
    }

    func refresh(_ controller: WK2BrowserWindowController) {
        let key = ObjectIdentifier(controller)
        refreshTasks[key]?.cancel()

        refreshTasks[key] = Task { @MainActor [weak self, weak controller] in
            guard !Task.isCancelled,
                let self,
                let controller,
                let webView = controller.webView
            else {
                return
            }

            let rootNode = await webView._frames()
            guard !Task.isCancelled else {
                return
            }

            self.refreshTasks.removeValue(forKey: key)

            let frames = FrameNode.flatten(rootNode)
            let groups = ProcessGroupNode.groups(from: frames)
            self.latestProcessesByControllerID[key] = groups

            WebProcessListWindowController.didRefreshFrames(groups, controller)
        }
    }

    struct FrameNode: Identifiable {
        let processIdentifier: Int32
        let order: UInt
        let isMainFrame: Bool
        let site: String
        let urlString: String?

        private init(processIdentifier: Int32, order: UInt, isMainFrame: Bool, site: String, urlString: String?) {
            self.processIdentifier = processIdentifier
            self.order = order
            self.isMainFrame = isMainFrame
            self.site = site
            self.urlString = urlString
        }

        var id: String {
            "\(processIdentifier)-\(order)-\(urlString ?? "")"
        }

        @MainActor
        fileprivate static func flatten(_ root: _WKFrameTreeNode?) -> [Self] {
            var result: [Self] = []
            var count: UInt = 0

            func append(_ node: _WKFrameTreeNode) {
                let info = node.info
                let processIdentifier = info?._processIdentifier as Int32?

                result.append(
                    Self(
                        processIdentifier: processIdentifier ?? -1,
                        order: count,
                        isMainFrame: info?.isMainFrame ?? false,
                        site: siteString(for: info),
                        urlString: info?.request.url?.absoluteString,
                    )
                )

                count += 1

                guard let childFrames: [_WKFrameTreeNode] = node.childFrames else {
                    return
                }

                for child in childFrames {
                    append(child)
                }
            }

            if let root {
                append(root)
            }
            return result
        }

        @MainActor
        private static func siteString(for info: WKFrameInfo?) -> String {
            guard let info else {
                return "(opaque)"
            }

            let origin = info.securityOrigin
            if !origin.protocol.isEmpty && !origin.host.isEmpty {
                return "\(origin.protocol)://\(origin.host)"
            }

            if let url = info.request.url {
                if let scheme = url.scheme, !scheme.isEmpty, let host = url.host, !host.isEmpty {
                    return "\(scheme)://\(host)"
                }
                if url.scheme == "about", !url.absoluteString.isEmpty {
                    return url.absoluteString
                }
                if let scheme = url.scheme, !scheme.isEmpty {
                    return "\(scheme):"
                }
            }

            return "(unknown)"
        }
    }

    struct ProcessGroupNode: Identifiable {
        let processIdentifier: Int32
        let hasMain: Bool
        let sites: [String]
        let frames: [FrameNode]

        private init(processIdentifier: Int32, hasMain: Bool, sites: [String], frames: [FrameNode]) {
            self.processIdentifier = processIdentifier
            self.hasMain = hasMain
            self.sites = sites
            self.frames = frames
        }

        var id: Int32 {
            processIdentifier
        }

        static func groups(from frames: [FrameNode]) -> [Self] {
            let groupedProducts: [Int32: [FrameNode]] = Dictionary(
                grouping: frames,
                by: { $0.processIdentifier }
            )

            var result: [Self] = []
            for (pid, frames) in groupedProducts.sorted(by: { $0.key < $1.key }) {
                if pid <= 0 {
                    continue
                }

                var uniqueSites: [String] = []
                var seenSites: Set<String> = []
                for frame in frames where !frame.site.isEmpty && seenSites.insert(frame.site).inserted {
                    uniqueSites.append(frame.site)
                }
                let hasMain = frames.contains { $0.isMainFrame == true }
                let element = Self(
                    processIdentifier: pid,
                    hasMain: hasMain,
                    sites: uniqueSites,
                    frames: frames
                )
                result.append(element)
            }

            return result
        }
    }
}
