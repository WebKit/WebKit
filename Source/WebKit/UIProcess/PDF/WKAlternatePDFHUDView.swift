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

#if ENABLE_PDF_HUD

import AppKit
public import Foundation
import WebKit_Internal
#if USE_APPLE_INTERNAL_SDK
@_weakLinked @_spi(Private) import SwiftUI
#else
@_weakLinked import SwiftUI
#endif
private import Observation
private import wtf.Core.cocoa.RuntimeApplicationChecksCocoa

@Observable
@MainActor
final class PDFHUDControlsModel {
    var isAutoHidden = false
    var isHovered = false
    private(set) var resetSeed: UInt32 = 0

    var accessibilityDisplayModeState: WKPDFHUDViewAccessibilityDisplayModeState = .unavailable

    var isVisible: Bool {
        !isAutoHidden || isHovered
    }

    func show() {
        isAutoHidden = false
        resetSeed &+= 1
    }
}

struct PDFHUDControls: View {
    static let hoverMargin: CGFloat = 24
    private static let autoHideDelay: Duration = .seconds(3)

    let showSystemActions: Bool
    let action: (WKPDFHUDViewControlAction) -> Void

    @Environment(PDFHUDControlsModel.self)
    private var model

    var body: some View {
        ControlGroup {
            Button("Zoom Out", systemImage: "minus.magnifyingglass") {
                action(.zoomOut)
            }

            Button("Zoom In", systemImage: "plus.magnifyingglass") {
                action(.zoomIn)
            }

            #if ENABLE_AX_PDF_SUPPORT
            if model.accessibilityDisplayModeState != .unavailable {
                Button {
                    action(.toggleAccessibilityDisplayMode)
                } label: {
                    Label {
                        Text(
                            WKPDFHUDViewAccessibilityDisplayModeLabel(
                                model.accessibilityDisplayModeState == .active
                            )
                        )
                    } icon: {
                        Image(
                            _internalSystemName: WKPDFHUDViewAccessibilityDisplayModeSymbolName(
                                model.accessibilityDisplayModeState == .active
                            )
                        )
                    }
                }
            }
            #endif

            if showSystemActions {
                Button {
                    action(.openInPreview)
                } label: {
                    Label {
                        Text("Open in Preview")
                    } icon: {
                        Image(_internalSystemName: "preview")
                    }
                }

                Button("Save PDF", systemImage: "arrow.down.circle") {
                    action(.savePDF)
                }
            }
        }
        .labelStyle(.iconOnly)
        .opacity(model.isVisible ? 1 : 0)
        .animation(.easeInOut, value: model.isVisible)
        #if USE_APPLE_INTERNAL_SDK && HAVE_NSGLASSEFFECTVIEW_EFFECT_IS_INTERACTIVE
        .controlGroupStyle(.toolbar)
        #endif
        .controlSize(.extraLarge)
        .padding(Self.hoverMargin)
        .contentShape(.rect)
        .onHover {
            model.isHovered = $0
        }
        .task(id: model.resetSeed) {
            try? await Task.sleep(for: Self.autoHideDelay)
            guard !Task.isCancelled else { return }
            model.isAutoHidden = true
        }
    }
}

@objc
@implementation
extension WKAlternatePDFHUDView {
    private static let barVerticalOffset: CGFloat = 40

    let frameIdentifier: UInt64

    @nonobjc
    final let actionHandlerForTesting: @MainActor @Sendable (WKPDFHUDViewControlAction) -> Void

    @nonobjc
    final let model = PDFHUDControlsModel()

    init(
        frame: NSRect,
        frameIdentifier: UInt64,
        compositingBordersVisible: Bool,
        actionHandler: @MainActor @Sendable @escaping (WKPDFHUDViewControlAction) -> Void
    ) {
        self.frameIdentifier = frameIdentifier
        self.actionHandlerForTesting = actionHandler

        super.init(frame: frame)

        let controls = PDFHUDControls(showSystemActions: !WTF.isInBaseSystem(), action: actionHandler)
            .environment(model)

        let hostingView = NSHostingView(rootView: controls)
        hostingView.translatesAutoresizingMaskIntoConstraints = false

        addSubview(hostingView)
        hostingView.centerXAnchor.constraint(equalTo: centerXAnchor).isActive = true
        hostingView.bottomAnchor
            .constraint(
                equalTo: bottomAnchor,
                constant: -Self.barVerticalOffset + PDFHUDControls.hoverMargin
            )
            .isActive = true
    }

    // swift-format-ignore: AllPublicDeclarationsHaveDocumentation
    @objc
    public required dynamic init?(coder: NSCoder) {
        fatalError("init(coder:) has not been implemented")
    }

    // The HUD spans the whole plugin, so only the controls' hover region should claim the mouse.
    final override func hitTest(_ point: NSPoint) -> NSView? {
        let hitView = super.hitTest(point)
        return hitView === self ? nil : hitView
    }

    func show() {
        model.show()
    }

    func setAccessibilityDisplayModeState(_ state: WKPDFHUDViewAccessibilityDisplayModeState) {
        model.accessibilityDisplayModeState = state
    }
}

#endif // ENABLE_PDF_HUD
