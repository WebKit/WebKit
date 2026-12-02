// Copyright (C) 2025 Apple Inc. All rights reserved.
// Copyright (C) 2026 Samuel Weinig <sam@webkit.org>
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

import AppKit
import WebKit
private import WebKit_Private.WKBackForwardListPrivate

@objc(HistoryButton)
final class HistoryButton: NSButton {
    private static let maximumItemCount = 15

    private var holdTask: Task<Void, Never>?
    private var mouseDownEvent: NSEvent?

    override func mouseDown(with event: NSEvent) {
        guard mouseDownEvent == nil else {
            return
        }

        highlight(true)
        mouseDownEvent = event
        holdTask = Task { [weak self] in
            try? await Task.sleep(for: .milliseconds(500))
            guard !Task.isCancelled else {
                return
            }
            self?.showMenu()
        }
    }

    override func mouseUp(with event: NSEvent) {
        guard mouseDownEvent != nil else {
            return
        }

        cleanUp()
        sendAction(action, to: target)
    }

    private func cleanUp() {
        holdTask?.cancel()
        holdTask = nil
        highlight(false)
        mouseDownEvent = nil
    }

    private var webView: WKWebView? {
        (target as? WK2BrowserWindowController)?.webView
    }

    @objc
    private func itemSelected(_ item: NSMenuItem) {
        guard let backForwardListItem = item.representedObject as? WKBackForwardListItem else {
            return
        }
        webView?.go(to: backForwardListItem)
    }

    private func showMenu() {
        guard let mouseDownEvent, let backForwardList = webView?.backForwardList else {
            cleanUp()
            return
        }

        let allItems: [WKBackForwardListItem]
        let menuTitle: String
        if action == #selector(BrowserWindowController.goBack(_:)) {
            allItems = backForwardList.backList.reversed()
            menuTitle = "Back list"
        } else {
            allItems = backForwardList.forwardList
            menuTitle = "Forward list"
        }

        let menu = NSMenu(title: menuTitle)
        for item in allItems.prefix(Self.maximumItemCount) {
            let title =
                if let title = item.title, !title.isEmpty {
                    "\(title) (\(item.url.absoluteString))"
                } else {
                    item.url.absoluteString
                }

            let menuItem = NSMenuItem(title: title, action: #selector(itemSelected(_:)), keyEquivalent: "")
            menuItem.target = self
            menuItem.representedObject = item
            menu.addItem(menuItem)
        }

        if allItems.count > Self.maximumItemCount {
            let menuItem = NSMenuItem(title: "<pruned>", action: nil, keyEquivalent: "")
            menuItem.isEnabled = false
            menu.addItem(menuItem)
        }

        if mouseDownEvent.modifierFlags.contains(.option) {
            NSLog("Showing back/forward menu:%@", backForwardList._loggingStringForTesting())
        }

        NSMenu.popUpContextMenu(menu, with: mouseDownEvent, for: self)
        cleanUp()
    }
}
