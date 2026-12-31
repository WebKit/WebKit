// Copyright (C) 2024 Apple Inc. All rights reserved.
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

#if ENABLE_SWIFTUI

import Foundation
import WebKit_Private
import WebKit_Internal

#if WTF_PLATFORM_MAC
@_spiOnly import WebKit_Private._WKContextMenuElementInfo
@_spiOnly import WebKit_Private._WKHitTestResult
#endif

@MainActor
final class WKUIDelegateAdapter: NSObject, WKUIDelegatePrivate {
    init(dialogPresenter: (any WebPage.DialogPresenting)?) {
        self.dialogPresenter = dialogPresenter
        self.hasDialogPresenter = dialogPresenter != nil
    }

    weak var owner: WebPage? = nil

    #if WTF_PLATFORM_MAC
    var menuBuilder: ((WKContextMenuElementInfoAdapter) -> NSMenu)? = nil
    #endif

    private let dialogPresenter: (any WebPage.DialogPresenting)?

    // responds(to:) overrides a nonisolated method, so it cannot read the main
    // actor-isolated dialogPresenter; record whether one was provided instead.
    private nonisolated let hasDialogPresenter: Bool

    // When no dialog presenter was provided, hide runOpenPanelWith: from
    // respondsToSelector: so that UIDelegate.mm falls back to
    // WKFileUploadPanel (the Safari-default file picker).
    nonisolated override func responds(to aSelector: Selector!) -> Bool {
        if aSelector == #selector(
            (any WKUIDelegate).webView(
                _:
                runOpenPanelWith:
                initiatedByFrame:
                completionHandler:
            )
        ) {
            return hasDialogPresenter
        }
        return super.responds(to: aSelector)
    }

    // MARK: Dialog presentation

    func webView(_ webView: WKWebView, runJavaScriptAlertPanelWithMessage message: String, initiatedByFrame frame: WKFrameInfo) async {
        guard let dialogPresenter else { return }
        await dialogPresenter.handleJavaScriptAlert(message: message, initiatedBy: .init(frame))
    }

    func webView(
        _ webView: WKWebView,
        runJavaScriptConfirmPanelWithMessage message: String,
        initiatedByFrame frame: WKFrameInfo
    ) async -> Bool {
        guard let dialogPresenter else { return false }
        let result = await dialogPresenter.handleJavaScriptConfirm(message: message, initiatedBy: .init(frame))

        return switch result {
        case .ok: true
        case .cancel: false
        }
    }

    func webView(
        _ webView: WKWebView,
        runJavaScriptTextInputPanelWithPrompt prompt: String,
        defaultText: String?,
        initiatedByFrame frame: WKFrameInfo
    ) async -> String? {
        guard let dialogPresenter else { return nil }
        let result = await dialogPresenter.handleJavaScriptPrompt(message: prompt, defaultText: defaultText, initiatedBy: .init(frame))

        return switch result {
        case .ok(let value): value
        case .cancel: nil
        }
    }

    func webView(
        _ webView: WKWebView,
        runOpenPanelWith parameters: WKOpenPanelParameters,
        initiatedByFrame frame: WKFrameInfo
    ) async -> [URL]? {
        guard let dialogPresenter else { return nil }
        let result = await dialogPresenter.handleFileInputPrompt(parameters: parameters, initiatedBy: .init(frame))

        return switch result {
        case .selected(let value): value
        case .cancel: nil
        }
    }

    @available(TBA, *)
    func webView(
        _ webView: WKWebView,
        runBeforeUnloadConfirmPanelWithMessage message: String,
        initiatedByFrame frame: WKFrameInfo
    ) async -> WKBeforeUnloadConfirmResult {
        guard let dialogPresenter else { return .leave }
        let result = await dialogPresenter.handleBeforeUnloadPrompt(message: message, initiatedBy: .init(frame))

        return switch result {
        case .leave: .leave
        case .stay: .stay
        }
    }

    // MARK: Permissions

    func webView(
        _ webView: WKWebView,
        requestDeviceOrientationAndMotionPermissionFor origin: WKSecurityOrigin,
        initiatedByFrame frame: WKFrameInfo
    ) async -> WKPermissionDecision {
        guard let owner else {
            return .prompt
        }

        return await owner.configuration.deviceSensorAuthorization.decisionHandler(.deviceOrientationAndMotion, .init(frame), origin)
    }

    func webView(
        _ webView: WKWebView,
        decideMediaCapturePermissionsFor origin: WKSecurityOrigin,
        initiatedBy frame: WKFrameInfo,
        type: WKMediaCaptureType
    ) async -> WKPermissionDecision {
        guard let owner else {
            return .prompt
        }

        return await owner.configuration.deviceSensorAuthorization.decisionHandler(.mediaCapture(type), .init(frame), origin)
    }

    // MARK: Context menu support

    #if WTF_PLATFORM_MAC
    // swift-format-ignore: NoLeadingUnderscores
    @objc(_webView:getContextMenuFromProposedMenu:forElement:userInfo:completionHandler:)
    func _webView(
        _ webView: WKWebView!,
        getContextMenuFromProposedMenu menu: NSMenu!,
        forElement element: _WKContextMenuElementInfo!,
        userInfo: (any NSSecureCoding)!
    ) async -> NSMenu? {
        guard let menuBuilder else {
            return menu
        }

        let info = WKContextMenuElementInfoAdapter(linkURL: element.hitTestResult.absoluteLinkURL)
        return menuBuilder(info)
    }
    #endif

    // swift-format-ignore: NoLeadingUnderscores
    @objc(_webView:geometryDidChange:)
    func _webView(_ webView: WKWebView!, geometryDidChange geometry: WKScrollGeometry) {
        owner?.backingWebView.geometryDidChange(WKScrollGeometryAdapter(geometry))
    }

    // swift-format-ignore: NoLeadingUnderscores
    @objc(_webView:editorStateDidChange:)
    func _webView(_ webView: WKWebView, editorStateDidChange editorState: [AnyHashable: Any]) {
        owner?.addEditorStateUpdate(editorState)
    }

    // swift-format-ignore: NoLeadingUnderscores
    @objc(_webView:didRemoveAttachment:)
    func _webView(_ webView: WKWebView, didRemove attachment: _WKAttachment) {
        owner?.attachmentLifecycleListeners.didRemoveAttachment?(attachment)
    }

    // swift-format-ignore: NoLeadingUnderscores
    @objc(_webView:didInsertAttachment:withSource:)
    func _webView(_ webView: WKWebView, didInsert attachment: _WKAttachment, withSource source: String) {
        owner?.attachmentLifecycleListeners.didInsertAttachment?(attachment, source)
    }

    // swift-format-ignore: NoLeadingUnderscores
    @objc(_webView:didInvalidateDataForAttachment:)
    func _webView(_ webView: WKWebView, didInvalidateDataFor attachment: _WKAttachment) {
        owner?.attachmentLifecycleListeners.didInvalidateDataForAttachment?(attachment)
    }
}

#endif
