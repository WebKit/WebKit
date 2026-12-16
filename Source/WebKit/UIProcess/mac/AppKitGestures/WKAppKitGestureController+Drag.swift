// Copyright (C) 2025-2026 Apple Inc. All rights reserved.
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

#if HAVE_APPKIT_GESTURES_SUPPORT

import AppKit
import Carbon.HIToolbox
import WebKit_Internal
import os
private import WebCore_Private

extension WKAppKitGestureController {
    // A class, because `@implementation` can't store a `CheckedContinuation` inline.
    @MainActor
    final class TextSelectionDrag {
        typealias Continuation = CheckedContinuation<Isolated<MainActor, NSDraggingSession?>, Never>

        let gesture: NSGestureRecognizer
        var continuation: Continuation?
        let endPress: @MainActor () -> Void

        init(gesture: NSGestureRecognizer, continuation: Continuation, endPress: @escaping @MainActor () -> Void) {
            self.gesture = gesture
            self.continuation = continuation
            self.endPress = endPress
        }
    }

    // MARK: Gesture Recognizers

    // Matching _UIDragInteractionDefaultLiftDelay.
    private static let dragPressMinimumDuration: TimeInterval = 0.325

    func makeDragPressGestureRecognizer() -> WKPressGestureRecognizer {
        makeGestureRecognizer(
            WKPressGestureRecognizer(target: self, action: #selector(dragPressGestureRecognized)),
            name: "WKDragPressGesture"
        ) {
            $0.minimumPressDuration = Self.dragPressMinimumDuration
            $0.cancelPastAllowableMovement = false
            $0.buttonMask = 0
            $0.numberOfTouchesRequired = 1
        }
    }

    // MARK: Drag Handling

    @objc
    private func dragPressGestureRecognized(_ gesture: WKPressGestureRecognizer) {
        guard let webView = view else {
            return
        }

        logGestureAction(gesture)

        guard let dragPressGestureRecognizer, dragPressGestureRecognizer === gesture else {
            return
        }

        guard let impl = webView._impl() else {
            return
        }

        if impl.ignoresAllEvents() {
            Logger.viewGestures.debug("[pageProxyID=\(self.pageLogIdentifier)] \(#function): Ignored gesture")
            return
        }

        let locationInWindow = gesture.location(in: nil)
        let timestamp = GetCurrentEventTime()
        func sendMouseEvent(
            _ type: NSEvent.EventType,
            pressure: Float,
            reportingMovement: Bool,
            canInitiateDrag: WebCore.PlatformMouseEvent.CanInitiateDrag = .Yes
        ) {
            sendSyntheticMouseEvent(
                type,
                at: locationInWindow,
                to: impl,
                modifierFlags: gesture.modifierFlags,
                pressure: pressure,
                canInitiateDrag: canInitiateDrag,
                timestamp: timestamp,
                reportingMovementFor: reportingMovement ? dragPressGestureRecognizer : nil
            )
        }

        switch gesture.state {
        case .began:
            handleTapCancelled()
            abandonPendingTextSelectionDrag()
            dragGestureDidReceiveDragStart = false
            dragIdentifier &+= 1

            sendMouseEvent(.leftMouseDown, pressure: 1, reportingMovement: false)
            dragGestureHasSentMouseDown = true

            dragPressGestureRecognizer.beginReportingMovement(fromWindowLocation: locationInWindow)

            #if HAVE_APPKIT_DRAG_CONTEXT_MENU_PROVIDER
            // Holding still already told a link or image drag apart from a tap. Lifting it cancels the long press, so the
            // drag presents the long press's menu instead, where the long press would have shown one.
            dragPressContextMenuLocationInView = nil
            let information = positionInformation.currentInformation
            if information.isLink || information.isImage {
                if information.representsSecondaryClickableElement {
                    dragPressContextMenuLocationInView = webView.convert(locationInWindow, from: nil)
                }
                sendMouseEvent(.leftMouseDragged, pressure: 1, reportingMovement: true, canInitiateDrag: .WithoutHysteresis)
            }
            #endif

        case .changed:
            // Drive WebCore's drag-initiation hysteresis. Once the session exists, AppKit tracks the
            // gesture itself and WebCore is driven by the platform drag callbacks, so we stop feeding it.
            guard dragGestureHasSentMouseDown, !currentDragHasSession else {
                break
            }

            sendMouseEvent(.leftMouseDragged, pressure: 1, reportingMovement: true)

        case .ended, .cancelled, .failed:
            guard dragGestureHasSentMouseDown else {
                break
            }

            sendMouseEvent(.leftMouseUp, pressure: 0, reportingMovement: true)

            // Normally, drag state is cleared in draggingSessionEnded() (normal completion) or in startDrag() when
            // beginDraggingSession(with:gesture:source:) returns nil (gesture ended before session started).
            // But, if the page prevents dragstart, we won't get startDrag(), so clear the state ourselves.
            support.doAfterProcessingAllPendingMouseEvents { [weak self, expectedDragIdentifier = dragIdentifier] in
                guard let self, dragIdentifier == expectedDragIdentifier, dragGestureHasSentMouseDown, !dragGestureDidReceiveDragStart,
                    !currentDragHasSession
                else {
                    return
                }
                dragGestureHasSentMouseDown = false
            }

        case .possible:
            break

        @unknown default:
            break
        }
    }

    func dragPressShouldBegin(at locationInView: NSPoint) -> Bool {
        guard view != nil else {
            return false
        }

        let radius = positionInformationToleranceRadius(for: dragPressGestureRecognizer)

        let information = positionInformation.currentInformation

        // FIXME: Migrate to requestDragStart: IPC for an authoritative decision.
        // The heuristic below approximates DragController::draggableElement() by consulting the same element-type and style signals.
        let isDraggable = information.representsDraggableElement
        let requestIsValid = isPositionInformationValid(at: locationInView, radius: radius)
        let shouldDrag = requestIsValid && isDraggable && !information.isHoverActivatedByClick

        Logger.viewGestures.log(
            """
            [pageProxyID=\(self.pageLogIdentifier)] \(#function): \
            Drag-press shouldBegin → \(shouldDrag) \
            (hasInfo=\(self.positionInformation.hasValidCurrentInformation) \
            link=\(information.isLink) image=\(information.isImage) \
            attachment=\(information.isAttachment) \
            dhtml=\(information.isDHTMLDraggable) color=\(information.isColorInput) \
            prefersDrag=\(information.prefersDraggingOverTextSelection) \
            hoverActivatedByClick=\(information.isHoverActivatedByClick) radius=\(radius))
            """
        )

        if !requestIsValid {
            positionInformation.invalidate()
        }

        return shouldDrag
    }

    #if HAVE_APPKIT_DRAG_CONTEXT_MENU_PROVIDER
    // AppKit asks only once the drag dwells in place, so a drag that moves on never fires contextmenu on the page.
    private func attachContextMenuController(to session: NSDraggingSession, at point: NSPoint) {
        guard let webView = view else {
            return
        }

        let controller = NSDragContextMenuController(view: webView)

        // FIXME: Remove this selector check once rdar://188886125 is in all builds.
        guard controller.responds(to: #selector(setter: NSDragContextMenuController.contextMenuProvider)) else {
            return
        }

        controller.contextMenuProvider = { [weak self, weak webView] completionHandler in
            guard let self, let page = webView?._protectedPage().get() else {
                completionHandler(nil)
                return
            }

            Logger.viewGestures.log(
                "[pageProxyID=\(self.pageLogIdentifier)] Drag dwelled; requesting the page's menu at \(String(reflecting: point))"
            )
            page.requestContextMenuForDrag(
                WebCore.IntPoint(point),
                consuming: .init { menu in
                    completionHandler(menu.get())
                }
            )
        }
        session.contextMenuController = controller
    }
    #endif

    // MARK: Text-Selection Drags

    // `sendMouseEvents` runs before this suspends, once the drag is registered. `endPress` ends the press of a drag that
    // doesn't begin.
    func beginTextSelectionDrag(
        with gesture: NSGestureRecognizer,
        sendingMouseEvents sendMouseEvents: () -> Void,
        endingPress endPress: @escaping @MainActor () -> Void
    ) async -> NSDraggingSession? {
        let session = await withCheckedContinuation { (continuation: TextSelectionDrag.Continuation) in
            if let textSelectionDrag {
                Logger.viewGestures.log(
                    """
                    [pageProxyID=\(self.pageLogIdentifier)] \(#function): \
                    Replacing prior text-selection drag gesture \
                    \(textSelectionDrag.gesture.loggingDescription) (still waiting to begin: \
                    \(textSelectionDrag.continuation != nil))
                    """
                )
                // The gesture's press is the newer one's now, and only a drag that's still waiting has anything to end.
                endPendingTextSelectionDrag(endingPress: false)
            }

            textSelectionDrag = TextSelectionDrag(gesture: gesture, continuation: continuation, endPress: endPress)
            // Our own drag press has ended, so its cleanup is done here in case it's still waiting on the page.
            dragGestureHasSentMouseDown = false
            dragGestureDidReceiveDragStart = false
            dragIdentifier &+= 1

            sendMouseEvents()
            didSendMouseEventsToBeginTextSelectionDrag()
        }

        return session.value()
    }

    private func didSendMouseEventsToBeginTextSelectionDrag() {
        guard textSelectionDrag != nil else {
            return
        }

        // A page that prevents dragstart never starts the drag, so answer nil once its events are handled.
        Task.immediate { @MainActor [weak self, support, expectedDrag = textSelectionDrag] in
            await support.doAfterProcessingAllPendingMouseEvents()

            guard let self, let expectedDrag, textSelectionDrag === expectedDrag, !dragGestureDidReceiveDragStart,
                !currentDragHasSession
            else {
                return
            }

            Logger.viewGestures.log("[pageProxyID=\(self.pageLogIdentifier)] \(#function): Text-selection drag was declined by the page")
            endPendingTextSelectionDrag(endingPress: true)
        }
    }

    // Our drag press is a newer press, so a text-selection drag, even one whose session is still ending, is no longer current.
    private func abandonPendingTextSelectionDrag() {
        endPendingTextSelectionDrag(endingPress: false)
        textSelectionDrag = nil
    }

    private func endPendingTextSelectionDrag(endingPress: Bool) {
        guard let textSelectionDrag, let continuation = textSelectionDrag.continuation.take() else {
            return
        }

        Logger.viewGestures.log("[pageProxyID=\(self.pageLogIdentifier)] \(#function): Text-selection drag never began")
        self.textSelectionDrag = nil

        // Ended before resuming the caller, while the gesture's press is still this drag's.
        let gestureState = textSelectionDrag.gesture.state
        if endingPress, gestureState == .began || gestureState == .changed {
            textSelectionDrag.endPress()
        }

        continuation.resume(returning: Isolated(nil))
    }

    // Whether the drag in progress has a session, rather than an earlier drag whose session hasn't ended yet.
    private var currentDragHasSession: Bool {
        gestureDraggingSession != nil && gestureDraggingSessionDragIdentifier == dragIdentifier
    }
}

@objc(Drag)
@implementation
extension WKAppKitGestureController {
    var activeDragGestureRecognizer: NSGestureRecognizer? {
        if let textSelectionDrag {
            return textSelectionDrag.gesture
        }
        if dragGestureHasSentMouseDown {
            return dragPressGestureRecognizer
        }
        return nil
    }

    func didReceiveDragStart() {
        dragGestureDidReceiveDragStart = true
    }

    func setGestureDraggingSession(_ session: NSDraggingSession?) {
        gestureDraggingSession = session
        guard let session else {
            return
        }

        gestureDraggingSessionDragIdentifier = dragIdentifier

        cancelPointerTrackingIfNeeded()

        Logger.viewGestures.log("[pageProxyID=\(self.pageLogIdentifier)] \(#function): Drag session began")

        if let continuation = textSelectionDrag?.continuation.take() {
            continuation.resume(returning: Isolated(session))
            return
        }

        #if HAVE_APPKIT_DRAG_CONTEXT_MENU_PROVIDER
        // Only our drag press's drags; a selection's gets its menu from the selection manager.
        if dragGestureHasSentMouseDown, let point = dragPressContextMenuLocationInView, session.isTouchDragging {
            attachContextMenuController(to: session, at: point)
        }
        #endif
    }

    func draggingSessionEnded(_ session: NSDraggingSession) {
        guard session === gestureDraggingSession else {
            return
        }

        // A newer drag can be under way by the time an earlier one's session ends.
        guard gestureDraggingSessionDragIdentifier == dragIdentifier else {
            gestureDraggingSession = nil
            return
        }

        clearGestureDragState()
    }

    func clearGestureDragState() {
        // A text-selection drag that ends here never began, and nil makes the selection manager show its menu instead.
        endPendingTextSelectionDrag(endingPress: true)

        gestureDraggingSession = nil
        textSelectionDrag = nil
        dragGestureHasSentMouseDown = false
        dragGestureDidReceiveDragStart = false
    }
}

#endif // HAVE_APPKIT_GESTURES_SUPPORT
