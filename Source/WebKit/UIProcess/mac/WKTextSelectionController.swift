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

#if HAVE_APPKIT_GESTURES_SUPPORT

import Foundation
import WebKit_Internal
import AppKit
import Carbon.HIToolbox
import WebCore_Private
private import CxxStdlib

@objc
@implementation
extension WKTextSelectionController {
    private weak var view: WKWebView?

    @nonobjc
    private var currentRangeSelectionGranularity: NSTextSelection.Granularity? = nil

    // The most recent extent point of an ongoing range-selection drag, in view coordinates. Used to
    // re-extend the selection as the page autoscrolls while the gesture holds near the window edge.
    @nonobjc
    private var lastRangeSelectionExtentPoint: NSPoint? = nil

    @nonobjc
    private var rangeSelectionWasPreventedByPage = false

    @nonobjc
    private var rangeSelectionCount = 0

    @nonobjc
    private weak var textSelectionManager: NSTextSelectionManager? = nil

    #if HAVE_APPKIT_TOUCH_TEXT_SELECTION_UI
    @nonobjc
    private var handleGeometry: SelectionHandleGeometry? = nil

    @nonobjc
    private var lastSelectionChangeIdentifier: UInt64? = nil

    @nonobjc
    private var didReportHandleGeometryForCurrentSelection = false

    @nonobjc
    private var isViewportChanging = false

    @nonobjc
    private var isAwaitingFreshEditorState = false

    @nonobjc
    private var adjustmentBaseIsStart: Bool? = nil

    @nonobjc
    private var isSendingSelectionAdjustment = false

    @nonobjc
    private var pendingSelectionAdjustmentPoint: NSPoint? = nil

    @nonobjc
    private var selectionAdjustmentsFinishedHandlers: [() -> Void] = []

    @nonobjc
    private var selectionChangeIdentifierAtRangeSelectionStart: UInt64? = nil

    @nonobjc
    private var wantsSelectionGeometryUpdates = false
    #endif

    init(view: WKWebView) {
        self.view = view
        super.init()
    }

    func addTextSelectionManager() {
        guard let view else {
            return
        }

        Logger.viewGestures.log("Creating a text selection manager for view \(view)")

        let manager = NSTextSelectionManager()
        manager._webkitDelegate = self
        view.textSelectionManager = manager
        textSelectionManager = manager

        for case let gestureRecognizer as NSPressGestureRecognizer in manager.gesturesForFailureRequirements {
            gestureRecognizer.buttonMask = 0
        }
    }

    func selectionDidChange() {
        guard let view, let page = view._protectedPage().get() else {
            return
        }

        let editorState = page.editorState
        view.textSelectionManager?.textSelectionMode =
            editorState.isContentEditable || editorState.isContentRichlyEditable ? .editable : .selectable

        #if HAVE_APPKIT_TOUCH_TEXT_SELECTION_UI
        guard isAppKitTouchTextSelectionUIEnabled else {
            return
        }

        let previousHandleGeometry = handleGeometry
        handleGeometry = SelectionHandleGeometry(editorState: editorState)

        updateWantsSelectionGeometryUpdates()

        let selectionChanged = lastSelectionChangeIdentifier != editorState.selectionChangeIdentifier
        lastSelectionChangeIdentifier = editorState.selectionChangeIdentifier

        var handleGeometryChanged = previousHandleGeometry != handleGeometry
        if isAwaitingFreshEditorState && editorState.hasVisualData() {
            isAwaitingFreshEditorState = false
            handleGeometryChanged = true
        }

        guard textSelectionManager != nil else {
            return
        }

        if selectionChanged || (handleGeometry != nil && !didReportHandleGeometryForCurrentSelection) {
            didReportHandleGeometryForCurrentSelection = handleGeometry != nil
            Logger.viewGestures.log(
                "[pageProxyID=\(page.logIdentifier())] Selection changed; has handle geometry: \(self.handleGeometry != nil)"
            )
            notifySelectionDidChange()
        } else if handleGeometryChanged {
            Logger.viewGestures.log(
                "[pageProxyID=\(page.logIdentifier())] Selection geometry changed; has handle geometry: \(self.handleGeometry != nil)"
            )
            notifySelectionGeometryDidChange()
        }
        #endif
    }

    func invalidate() {
        textSelectionManager?._webkitDelegate = nil
        textSelectionManager = nil
    }

    #if HAVE_APPKIT_TOUCH_TEXT_SELECTION_UI
    func viewportChangeDidBegin() {
        guard isAppKitTouchTextSelectionUIEnabled else {
            return
        }

        Logger.viewGestures.log(
            "Viewport change began; hiding selection handles: \(self.handleGeometry != nil && !self.isSelectionGestureInProgress)"
        )

        isViewportChanging = true
        isAwaitingFreshEditorState = false

        guard handleGeometry != nil, !isSelectionGestureInProgress else {
            return
        }

        notifySelectionGeometryDidChange()
    }

    func viewportChangeDidEnd() {
        guard isViewportChanging else {
            return
        }

        Logger.viewGestures.log("Viewport change ended")

        isViewportChanging = false
        requestFreshHandleGeometry()
    }

    func mainFrameDidCommitLoad() {
        guard isAppKitTouchTextSelectionUIEnabled else {
            return
        }

        Logger.viewGestures.log("Main frame committed a load; hiding selection handles until a fresh editor state arrives")

        handleGeometry = nil
        lastSelectionChangeIdentifier = nil
        didReportHandleGeometryForCurrentSelection = false
        setWantsSelectionGeometryUpdates(false)
        notifySelectionDidChange()
        requestFreshHandleGeometry()
    }
    #endif

    // Re-extends the selection toward the last drag point as the page autoscrolls. Invoked when the
    // page scrolls so the selection keeps growing into the newly revealed content, mirroring the iOS
    // `-updateSelection` re-extension. The web process decides when to start/stop autoscrolling (see
    // `updateSelectionWithExtentPointAndBoundary` in WebPageCocoa.mm); here we only need to know a
    // range-selection drag is in flight, which `lastRangeSelectionExtentPoint` tracks.
    func reextendSelectionForAutoscrollIfNeeded() {
        guard let currentRangeSelectionGranularity, let point = lastRangeSelectionExtentPoint else {
            return
        }

        #if HAVE_APPKIT_TOUCH_TEXT_SELECTION_UI
        if adjustmentBaseIsStart != nil {
            adjustSelection(to: point)
            return
        }
        #endif

        Task.immediate {
            await self.updateSelection(extendingTo: point, with: currentRangeSelectionGranularity)
        }
    }
}

@objc(NSTextSelectionManagerDelegate)
@implementation
extension WKTextSelectionController {
    var insertionCursorRect: NSRect {
        guard let view, let page = view._protectedPage().get() else {
            return .zero
        }

        guard let visualData = Optional(fromCxx: page.editorState.visualData) else {
            return .zero
        }

        return CGRect(visualData.caretRectAtStart)
    }

    var selectionIsInsertionPoint: Bool {
        guard let view, let page = view._protectedPage().get() else {
            return false
        }

        let editorState = page.editorState
        return editorState.selectionType == .Caret && editorState.isContentEditable
    }

    #if HAVE_APPKIT_TOUCH_TEXT_SELECTION_UI
    var selectionStartCaretRect: NSRect {
        visibleHandleGeometry?.startCaretRect ?? .zero
    }

    var selectionEndCaretRect: NSRect {
        visibleHandleGeometry?.endCaretRect ?? .zero
    }

    var selectionLineOrientation: Int {
        // NSTextSelectionLineOrientationRight or NSTextSelectionLineOrientationNormal.
        visibleHandleGeometry?.isVertical == true ? 1 : 0
    }

    var selectionHandlesVisibleRect: NSRect {
        handleVisibleRect ?? .zero
    }

    var selectionFirstLineRect: NSRect {
        guard isHandleGeometryCurrent, let handleGeometry, let visibleRect = handleVisibleRect else {
            return .zero
        }

        let visibleFirstLineRect = handleGeometry.firstLineRect.intersection(visibleRect)
        if !visibleFirstLineRect.isEmpty {
            return visibleFirstLineRect
        }

        return handleGeometry.selectionRects.lazy.map { $0.intersection(visibleRect) }.first { !$0.isEmpty } ?? .zero
    }
    #endif

    @objc(isTextSelectedAtPoint:)
    func isTextSelected(at point: NSPoint) -> Bool {
        // The `point` location is relative to the view.

        guard let view, let page = view._protectedPage().get() else {
            return false
        }

        Logger.viewGestures.log("[pageProxyID=\(page.logIdentifier())] \(#function) point: \(String(reflecting: point))")

        let editorState = page.editorState

        guard editorState.selectionType == .Range else {
            Logger.viewGestures.log("[pageProxyID=\(page.logIdentifier())] Selection is not a range")
            return false
        }

        guard let visualData = Optional(fromCxx: editorState.visualData), Optional(fromCxx: editorState.postLayoutData) != nil else {
            Logger.viewGestures.log("[pageProxyID=\(page.logIdentifier())] Editor state has no post layout data or visual data")
            return false
        }

        let selectionGeometries = Array(visualData.selectionGeometries)

        let result = selectionGeometries.contains {
            let selectionRect = WKTextSelectionRect(selectionGeometry: $0, delegate: nil)
            return selectionRect.rect.contains(point)
        }

        Logger.viewGestures.log("[pageProxyID=\(page.logIdentifier())] Text is selected => \(result)")

        return result
    }

    @objc(moveInsertionCursorToPoint:placeAtWordBoundary:completionHandler:)
    func moveInsertionCursor(to point: NSPoint, placeAtWordBoundary: Bool) async -> Bool {
        // A return value of `true` indicates the selection has changed.

        guard let view, let page = view._protectedPage().get() else {
            return false
        }

        Logger.viewGestures.log(
            "[pageProxyID=\(page.logIdentifier())] \(#function) point: \(String(reflecting: point)) placeAtWordBoundary: \(placeAtWordBoundary)"
        )

        let previousState = page.editorState
        let previousVisualData = Optional(fromCxx: previousState.visualData)

        // FIXME: Properly handle the case where this isn't actually true.
        let isInteractingWithFocusedElement = true

        if placeAtWordBoundary {
            _ = await withCheckedContinuation { continuation in
                page.selectWithGesture(
                    nil,
                    WebCore.IntPoint(point),
                    .OneFingerTap,
                    .Ended,
                    isInteractingWithFocusedElement,
                    consuming: .init(continuation)
                )
            }
        } else {
            await withCheckedContinuation { continuation in
                page.selectPositionAtPoint(
                    nil,
                    WebCore.IntPoint(point),
                    isInteractingWithFocusedElement,
                    consuming: .init(continuation)
                )
            }
        }

        let newState = page.editorState
        let newVisualData = Optional(fromCxx: newState.visualData)

        return switch (previousVisualData, newVisualData) {
        case (let previousVisualData?, let newVisualData?):
            // FIXME: (rdar://170847912) Use the `!=` operator instead when possible.
            !(previousVisualData.caretRectAtStart == newVisualData.caretRectAtStart)
        case (nil, nil):
            false
        default:
            true
        }
    }

    @objc(showContextMenuAtPoint:)
    func showContextMenu(at point: NSPoint) {
        // The `point` location is relative to the window.

        guard let view, let page = view._protectedPage().get(), let impl = view._impl() else {
            return
        }

        Logger.viewGestures.log("[pageProxyID=\(page.logIdentifier())] \(#function) point: \(String(reflecting: point))")

        let windowNumber = impl.windowNumber()

        let modifierFlags = NSEvent.modifierFlags

        let mouseDown = NSEvent.syntheticMouseEvent(
            .rightMouseDown,
            location: point,
            modifierFlags: modifierFlags,
            windowNumber: windowNumber,
            pressure: 1
        )
        let mouseUp = NSEvent.syntheticMouseEvent(
            .rightMouseUp,
            location: point,
            modifierFlags: modifierFlags,
            windowNumber: windowNumber,
            pressure: 0
        )

        guard let mouseDown, let mouseUp else {
            assertionFailure("NSEvent.mouseEvent(with:...) returned nil for context-menu synthesis")
            return
        }

        impl.mouseDown(mouseDown, .Touch)
        impl.mouseUp(mouseUp, .Touch)
    }

    // Not async, so that the press is read when AppKit asks, before it replays later touches into it.
    @objc(dragSelectionWithGesture:completionHandler:)
    func dragSelection(withGesture gesture: NSGestureRecognizer, completionHandler: @escaping (NSDraggingSession?) -> Void) {
        // Nil tells the selection manager that no drag is coming, so it shows the long-press menu instead.
        guard let view, let page = view._protectedPage().get(), page.hasRunningProcess(), let impl = view._impl(),
            // Safety: Swift retains the returned controller.
            let gestureController = unsafe impl.appKitGestureController()
        else {
            completionHandler(nil)
            return
        }

        Logger.viewGestures.log("[pageProxyID=\(page.logIdentifier())] \(#function) gesture: \(String(reflecting: gesture))")

        // The touch may have lifted since the selection manager asked.
        guard gesture.state == .began || gesture.state == .changed else {
            completionHandler(nil)
            return
        }

        let locationInWindow = gesture.location(in: nil)
        let windowNumber = impl.windowNumber()
        let modifierFlags = gesture.modifierFlags

        let mouseDown = NSEvent.syntheticMouseEvent(
            .leftMouseDown,
            location: locationInWindow,
            modifierFlags: modifierFlags,
            windowNumber: windowNumber,
            pressure: 1
        )
        let mouseDragged = NSEvent.syntheticMouseEvent(
            .leftMouseDragged,
            location: locationInWindow,
            modifierFlags: modifierFlags,
            windowNumber: windowNumber,
            pressure: 1
        )

        guard let mouseDown, let mouseDragged else {
            assertionFailure("NSEvent.mouseEvent(with:...) returned nil for drag-selection synthesis")
            completionHandler(nil)
            return
        }

        gesture.addTarget(self, action: #selector(textSelectionDragGestureUpdated(_:)))

        Task.immediate { [self] in
            let session = await gestureController.beginTextSelectionDrag(
                with: gesture,
                sendingMouseEvents: {
                    impl.mouseDown(mouseDown, .Touch, .WithoutHysteresis)
                    impl.mouseDragged(mouseDragged, .Touch, .WithoutHysteresis)
                },
                endingPress: { [weak self] in
                    // Otherwise, moving the touch would go on sending pressed mouse moves to the page.
                    self?.endTextSelectionDragPress(gesture)
                }
            )
            completionHandler(session)
        }
    }

    // AppKit takes this as opting into its touch drag of the selection, so -dragSelectionWithGesture:completionHandler: must answer every drag.
    @objc(contextMenuForDragAtPoint:completionHandler:)
    func contextMenuForDrag(at point: NSPoint) async -> NSMenu? {
        // The selection manager presents the menu itself, once the drag dwells in place.
        guard let view, let page = view._protectedPage().get() else {
            return nil
        }

        Logger.viewGestures.log("[pageProxyID=\(page.logIdentifier())] \(#function) point: \(String(reflecting: point))")

        let isolatedMenu = await withCheckedContinuation { (continuation: CheckedContinuation<Isolated<MainActor, NSMenu?>, Never>) in
            page.requestContextMenuForDrag(
                WebCore.IntPoint(point),
                consuming: .init { pageMenu in
                    continuation.resume(returning: Isolated(pageMenu.get()))
                }
            )
        }

        return isolatedMenu.value()
    }

    @objc
    private func textSelectionDragGestureUpdated(_ gesture: NSGestureRecognizer) {
        guard let view, let impl = view._impl() else {
            gesture.removeTarget(self, action: #selector(textSelectionDragGestureUpdated(_:)))
            return
        }

        let locationInWindow = gesture.location(in: nil)
        let windowNumber = impl.windowNumber()
        let modifierFlags = gesture.modifierFlags

        switch gesture.state {
        case .changed:
            guard
                let mouseDragged = NSEvent.syntheticMouseEvent(
                    .leftMouseDragged,
                    location: locationInWindow,
                    modifierFlags: modifierFlags,
                    windowNumber: windowNumber,
                    pressure: 1
                )
            else {
                assertionFailure("NSEvent.mouseEvent(with:...) returned nil for drag-update synthesis")
                return
            }

            impl.mouseDragged(mouseDragged, .Touch, .WithoutHysteresis)

        case .ended, .cancelled, .failed:
            endTextSelectionDragPress(gesture)

        default:
            break
        }
    }

    private func endTextSelectionDragPress(_ gesture: NSGestureRecognizer) {
        gesture.removeTarget(self, action: #selector(textSelectionDragGestureUpdated(_:)))

        guard let view, let impl = view._impl() else {
            return
        }

        guard
            let mouseUp = NSEvent.syntheticMouseEvent(
                .leftMouseUp,
                location: gesture.location(in: nil),
                modifierFlags: gesture.modifierFlags,
                windowNumber: impl.windowNumber(),
                pressure: 0
            )
        else {
            assertionFailure("NSEvent.mouseEvent(with:...) returned nil for drag-end synthesis")
            return
        }

        impl.mouseUp(mouseUp, .Touch, .Yes)
    }

    @objc(beginRangeSelectionAtPoint:withGranularity:modifiers:)
    func beginRangeSelection(at point: NSPoint, with granularity: NSTextSelection.Granularity, modifiers: NSEvent.ModifierFlags) {
        guard let view, let page = view._protectedPage().get(), let impl = view._impl() else {
            return
        }

        Logger.viewGestures.log(
            "[pageProxyID=\(page.logIdentifier())] \(#function) point: \(String(reflecting: point)) granularity: \(String(reflecting: granularity)) modifiers: \(String(reflecting: modifiers))"
        )

        let shouldExtendExistingSelection = modifiers.contains(.shift) && page.editorState.selectionType != .None

        currentRangeSelectionGranularity = granularity
        #if HAVE_APPKIT_TOUCH_TEXT_SELECTION_UI
        adjustmentBaseIsStart = nil
        selectionChangeIdentifierAtRangeSelectionStart = page.editorState.selectionChangeIdentifier
        #endif

        let rangeSelection = resetRangeSelectionState()

        // A page can prevent a word or paragraph selection the way it prevents a mouse double click from selecting, which
        // the web process decides. Suppress the single click only once the selection is made, so the page gets it otherwise.
        let pageMayPreventSelection = granularity != .character && !shouldExtendExistingSelection
        if !pageMayPreventSelection {
            impl.beginSuppressingSingleClickGestureForTextSelection()
        }

        Task.immediate {
            if shouldExtendExistingSelection {
                await self.updateSelection(extendingTo: point, with: granularity, anchoredOn: .CurrentSelection)
                return
            }

            let preventedByPage = await withCheckedContinuation { continuation in
                page.selectTextWithGranularityAtPoint(
                    nil,
                    WebCore.IntPoint(point),
                    .init(granularity),
                    true, // FIXME: Properly handle the case where this isn't actually true.
                    consuming: .init(continuation)
                )
            }

            // A quick double click ends its range selection before the web process replies.
            guard
                pageMayPreventSelection,
                rangeSelection == self.rangeSelectionCount,
                self.currentRangeSelectionGranularity != nil,
                let impl = self.view?._impl()
            else {
                return
            }

            if preventedByPage {
                Logger.viewGestures.log("[pageProxyID=\(page.logIdentifier())] Not selecting because the page prevented the mouse press")
                self.rangeSelectionWasPreventedByPage = true
            } else {
                impl.beginSuppressingSingleClickGestureForTextSelection()
            }
        }
    }

    #if HAVE_APPKIT_TOUCH_TEXT_SELECTION_UI
    @objc(beginRangeSelectionAdjustmentWithBaseIsStart:)
    func beginRangeSelectionAdjustment(withBaseIsStart baseIsStart: Bool) {
        guard let view, let page = view._protectedPage().get(), let impl = view._impl() else {
            return
        }

        Logger.viewGestures.log("[pageProxyID=\(page.logIdentifier())] \(#function) baseIsStart: \(baseIsStart)")

        resetRangeSelectionState()

        currentRangeSelectionGranularity = .character
        adjustmentBaseIsStart = baseIsStart
        selectionChangeIdentifierAtRangeSelectionStart = page.editorState.selectionChangeIdentifier
        updateWantsSelectionGeometryUpdates()
        impl.beginSuppressingSingleClickGestureForTextSelection()

        guard !page.editorState.isInPlugin, let handleGeometry else {
            return
        }
        let draggedCaretRect = baseIsStart ? handleGeometry.endCaretRect : handleGeometry.startCaretRect
        let draggedCaretCenter = NSPoint(x: draggedCaretRect.midX, y: draggedCaretRect.midY)
        Task.immediate {
            _ = await self.updateSelectionBoundary(to: draggedCaretCenter, touch: .Started, baseIsStart: baseIsStart)
        }
    }
    #endif

    @objc(beginRangeSelectionAtPoint:withGranularity:)
    func beginRangeSelection(at point: NSPoint, with granularity: NSTextSelection.Granularity) {
        beginRangeSelection(at: point, with: granularity, modifiers: [])
    }

    @objc(continueRangeSelectionAtPoint:)
    func continueRangeSelection(at point: NSPoint) {
        guard let page = view?._protectedPage().get() else {
            return
        }

        Logger.viewGestures.log("[pageProxyID=\(page.logIdentifier())] \(#function) point: \(String(reflecting: point))")

        guard let currentRangeSelectionGranularity else {
            assertionFailure("continueRangeSelection was called with a nil currentRangeSelectionGranularity")
            return
        }

        #if HAVE_APPKIT_TOUCH_TEXT_SELECTION_UI
        if adjustmentBaseIsStart != nil {
            adjustSelection(to: point)
            return
        }
        #endif

        guard !rangeSelectionWasPreventedByPage else {
            return
        }

        lastRangeSelectionExtentPoint = point

        Task.immediate {
            await self.updateSelection(extendingTo: point, with: currentRangeSelectionGranularity)
        }
    }

    @objc(endRangeSelectionAtPoint:)
    func endRangeSelection(at point: NSPoint) {
        guard let view, let page = view._protectedPage().get(), let impl = view._impl() else {
            return
        }

        Logger.viewGestures.log("[pageProxyID=\(page.logIdentifier())] \(#function) point: \(String(reflecting: point))")

        impl.endSuppressingSingleClickGestureForTextSelection()

        #if HAVE_APPKIT_TOUCH_TEXT_SELECTION_UI
        if adjustmentBaseIsStart != nil {
            if point != lastRangeSelectionExtentPoint {
                adjustSelection(to: point)
            }
            adjustmentBaseIsStart = nil
        }
        #endif

        page.cancelAutoscroll()
        lastRangeSelectionExtentPoint = nil
        rangeSelectionWasPreventedByPage = false

        guard currentRangeSelectionGranularity != nil else {
            assertionFailure("endRangeSelection was called with a nil currentRangeSelectionGranularity")
            return
        }

        currentRangeSelectionGranularity = nil
    }

    #if HAVE_APPKIT_TOUCH_TEXT_SELECTION_UI
    @objc(endRangeSelectionAtPoint:completionHandler:)
    func endRangeSelection(at point: NSPoint, completionHandler: @escaping @Sendable (Bool) -> Void) {
        let selectionChangeIdentifierAtStart = selectionChangeIdentifierAtRangeSelectionStart
        selectionChangeIdentifierAtRangeSelectionStart = nil

        endRangeSelection(at: point)

        guard isAppKitTouchTextSelectionUIEnabled, let page = view?._protectedPage().get(), let selectionChangeIdentifierAtStart else {
            completionHandler(false)
            return
        }

        Task.immediate {
            // A handle drag can end with its last move still queued.
            await self.waitForSelectionAdjustments()

            await withCheckedContinuation { continuation in
                page.callAfterNextPresentationUpdate(consuming: .init(continuation))
            }

            let selectionChanged = page.editorState.selectionChangeIdentifier != selectionChangeIdentifierAtStart
            Logger.viewGestures.log("[pageProxyID=\(page.logIdentifier())] Range selection ended; selection changed: \(selectionChanged)")
            completionHandler(selectionChanged)
        }
    }
    #endif
}

extension WKTextSelectionController {
    @discardableResult
    private func resetRangeSelectionState() -> Int {
        lastRangeSelectionExtentPoint = nil
        view?._protectedPage().get()?.cancelAutoscroll()
        rangeSelectionWasPreventedByPage = false
        #if HAVE_APPKIT_TOUCH_TEXT_SELECTION_UI
        isSendingSelectionAdjustment = false
        pendingSelectionAdjustmentPoint = nil
        selectionAdjustmentsDidFinish()
        #endif
        rangeSelectionCount += 1
        return rangeSelectionCount
    }

    #if HAVE_APPKIT_TOUCH_TEXT_SELECTION_UI
    private var isAppKitTouchTextSelectionUIEnabled: Bool {
        view?._protectedPage().get()?.preferences().appKitTouchTextSelectionUIEnabled() ?? false
    }

    private var isSelectionGestureInProgress: Bool {
        currentRangeSelectionGranularity != nil
    }

    private var handleVisibleRect: NSRect? {
        guard let view else {
            return nil
        }

        let insets = view._obscuredContentInsets
        let bounds = view.bounds
        var visibleRect = NSRect(
            x: bounds.minX + insets.left,
            y: bounds.minY + insets.top,
            width: max(0, bounds.width - insets.left - insets.right),
            height: max(0, bounds.height - insets.top - insets.bottom)
        )

        if let clipRect = handleGeometry?.clipRect, !clipRect.isEmpty {
            visibleRect = visibleRect.intersection(clipRect)
        }

        return visibleRect.isEmpty ? nil : visibleRect
    }

    private var isHandleGeometryCurrent: Bool {
        isSelectionGestureInProgress || (!isViewportChanging && !isAwaitingFreshEditorState)
    }

    private var visibleHandleGeometry: SelectionHandleGeometry? {
        if !isHandleGeometryCurrent {
            return nil
        }

        guard handleVisibleRect != nil else {
            return nil
        }

        return handleGeometry
    }

    private func updateWantsSelectionGeometryUpdates() {
        let isRangeSelection = view?._protectedPage().get()?.editorState.selectionType == .Range
        setWantsSelectionGeometryUpdates(isAppKitTouchTextSelectionUIEnabled && isRangeSelection && NSEvent._lastInteractionWasDirectTouch)
    }

    private func setWantsSelectionGeometryUpdates(_ wantsUpdates: Bool) {
        guard wantsSelectionGeometryUpdates != wantsUpdates, let page = view?._protectedPage().get() else {
            return
        }
        wantsSelectionGeometryUpdates = wantsUpdates
        page.setWantsSelectionGeometryUpdates(wantsUpdates)
    }

    // FIXME: Call this directly once every supported AppKit has it.
    private func notifySelectionDidChange() {
        guard let textSelectionManager, textSelectionManager.responds(to: #selector(NSTextSelectionManager._selectionDidChange)) else {
            return
        }
        textSelectionManager._selectionDidChange()
    }

    // FIXME: Call this directly once every supported AppKit has it.
    private func notifySelectionGeometryDidChange() {
        guard let textSelectionManager, textSelectionManager.responds(to: #selector(NSTextSelectionManager._selectionGeometryDidChange))
        else {
            return
        }
        textSelectionManager._selectionGeometryDidChange()
    }

    private func requestFreshHandleGeometry() {
        guard let page = view?._protectedPage().get() else {
            return
        }

        isAwaitingFreshEditorState = true
        page.scheduleFullEditorStateUpdate()
    }

    private func adjustSelection(to point: NSPoint) {
        guard let baseIsStart = adjustmentBaseIsStart else {
            return
        }

        lastRangeSelectionExtentPoint = point
        sendSelectionAdjustment(to: point, baseIsStart: baseIsStart)
    }

    private func sendSelectionAdjustment(to point: NSPoint, baseIsStart: Bool) {
        guard !isSendingSelectionAdjustment else {
            pendingSelectionAdjustmentPoint = point
            return
        }

        isSendingSelectionAdjustment = true
        let adjustment = rangeSelectionCount
        Task.immediate {
            let selectionFlipped = await self.updateSelectionBoundary(to: point, touch: .Moved, baseIsStart: baseIsStart)
            guard adjustment == self.rangeSelectionCount else {
                return
            }

            self.isSendingSelectionAdjustment = false
            let nextBaseIsStart = selectionFlipped ? !baseIsStart : baseIsStart
            if self.adjustmentBaseIsStart != nil {
                self.adjustmentBaseIsStart = nextBaseIsStart
            }

            if let pendingPoint = self.pendingSelectionAdjustmentPoint {
                self.pendingSelectionAdjustmentPoint = nil
                self.sendSelectionAdjustment(to: pendingPoint, baseIsStart: nextBaseIsStart)
            } else {
                self.selectionAdjustmentsDidFinish()
            }
        }
    }

    private func waitForSelectionAdjustments() async {
        guard isSendingSelectionAdjustment else {
            return
        }
        await withCheckedContinuation { continuation in
            selectionAdjustmentsFinishedHandlers.append { continuation.resume() }
        }
    }

    private func selectionAdjustmentsDidFinish() {
        let handlers = selectionAdjustmentsFinishedHandlers
        selectionAdjustmentsFinishedHandlers = []
        for handler in handlers {
            handler()
        }
    }

    // Returns whether the selection flipped.
    private func updateSelectionBoundary(to point: NSPoint, touch: WebKit.SelectionTouch, baseIsStart: Bool) async -> Bool {
        guard let page = view?._protectedPage().get() else {
            return false
        }

        return await withCheckedContinuation { continuation in
            page.updateSelectionWithTouch(WebCore.IntPoint(point), touch, baseIsStart, consuming: .init(continuation))
        }
    }
    #endif

    private func updateSelection(
        extendingTo point: NSPoint,
        with granularity: NSTextSelection.Granularity,
        anchoredOn anchor: WebKit.SelectionExtentAnchor = .GestureStart
    ) async {
        guard let page = view?._protectedPage().get() else {
            return
        }

        _ = await withCheckedContinuation { continuation in
            page.updateSelectionWithExtentPointAndBoundary(
                WebCore.IntPoint(point),
                .init(granularity),
                true, // FIXME: Properly handle the case where this isn't actually true.
                .Mouse,
                anchor,
                consuming: .init(continuation)
            )
        }
    }
}

#if HAVE_APPKIT_TOUCH_TEXT_SELECTION_UI
private struct SelectionHandleGeometry: Equatable {
    var startCaretRect: NSRect
    var endCaretRect: NSRect
    var isVertical: Bool
    var clipRect: NSRect
    var firstLineRect: NSRect
    var selectionRects: [NSRect]

    init?(editorState: WebKit.EditorState) {
        guard editorState.selectionType == .Range, let visualData = Optional(fromCxx: editorState.visualData) else {
            return nil
        }

        let selectionRects = Array(visualData.selectionGeometries)
            .map {
                WKTextSelectionRect(selectionGeometry: $0, delegate: nil)
            }

        let startRect = selectionRects.first { $0.containsStart }
        let endRect = selectionRects.last { $0.containsEnd }

        // The pieces that follow the start and share its line. Not by line number, which merged pieces lose.
        firstLineRect = .zero
        if let startIndex = selectionRects.firstIndex(where: { $0.containsStart }) {
            let startPiece = selectionRects[startIndex].rect
            let isVerticalLine = selectionRects[startIndex].isVertical
            firstLineRect = startPiece
            for selectionRect in selectionRects[(startIndex + 1)...] {
                let piece = selectionRect.rect
                let sharesStartLine =
                    isVerticalLine
                    ? piece.minX < startPiece.maxX && piece.maxX > startPiece.minX
                    : piece.minY < startPiece.maxY && piece.maxY > startPiece.minY
                guard sharesStartLine else {
                    break
                }
                firstLineRect = firstLineRect.union(piece)
            }
        }
        self.selectionRects = selectionRects.map(\.rect)

        startCaretRect = startRect.map { Self.caretRect(in: $0, atStart: true) } ?? CGRect(visualData.caretRectAtStart)
        endCaretRect = endRect.map { Self.caretRect(in: $0, atStart: false) } ?? CGRect(visualData.caretRectAtEnd)
        isVertical = startRect?.isVertical ?? false
        clipRect = CGRect(visualData.selectionClipRect)
    }

    private static func caretRect(in selectionRect: WKTextSelectionRect, atStart: Bool) -> NSRect {
        let rect = selectionRect.rect
        let atMinimumEdge = atStart == (selectionRect.writingDirection != .rightToLeft)
        if selectionRect.isVertical {
            return NSRect(x: rect.minX, y: atMinimumEdge ? rect.minY : rect.maxY, width: rect.width, height: 0)
        }
        return NSRect(x: atMinimumEdge ? rect.minX : rect.maxX, y: rect.minY, width: 0, height: rect.height)
    }
}
#endif

extension WebCore.TextGranularity {
    fileprivate init(_ value: NSTextSelection.Granularity) {
        self =
            switch value {
            case .character: .CharacterGranularity
            case .word: .WordGranularity
            case .line: .LineGranularity
            case .sentence: .SentenceGranularity
            case .paragraph: .ParagraphGranularity
            @unknown default: .CharacterGranularity
            }
    }
}

extension NSEvent {
    fileprivate static func syntheticMouseEvent(
        _ type: NSEvent.EventType,
        location: NSPoint,
        modifierFlags: NSEvent.ModifierFlags = [],
        windowNumber: Int,
        pressure: Float
    ) -> NSEvent? {
        NSEvent.mouseEvent(
            with: type,
            location: location,
            modifierFlags: modifierFlags,
            timestamp: GetCurrentEventTime(),
            windowNumber: windowNumber,
            context: nil,
            eventNumber: 0,
            clickCount: 1,
            pressure: pressure
        )
    }
}

#endif // HAVE_APPKIT_GESTURES_SUPPORT
