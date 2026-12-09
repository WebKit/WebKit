/*
 * Copyright (C) 2007-2025 Apple Inc. All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions
 * are met:
 * 1. Redistributions of source code must retain the above copyright
 *    notice, this list of conditions and the following disclaimer.
 * 2. Redistributions in binary form must reproduce the above copyright
 *    notice, this list of conditions and the following disclaimer in the
 *    documentation and/or other materials provided with the distribution.
 *
 * THIS SOFTWARE IS PROVIDED BY APPLE INC. ``AS IS'' AND ANY
 * EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
 * IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR
 * PURPOSE ARE DISCLAIMED.  IN NO EVENT SHALL APPLE INC. OR
 * CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL,
 * EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO,
 * PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR
 * PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY
 * OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
 * OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE. 
 */

#include "config.h"
#include "DragController.h"

#include "FrameSnapshotting.h"
#include "HTMLAnchorElement.h"
#include "ImageBuffer.h"
#include "LocalFrameInlines.h"
#include "LocalFrameView.h"
#include "NativeImage.h"
#include "Position.h"
#include "RenderElement.h"
#include "RenderSelection.h"
#include "RenderView.h"
#include "SVGAElement.h"
#include "SVGElementTypeHelpers.h"
#include "TextIndicator.h"
#include <wtf/Borrow.h>

#if ENABLE(DRAG_SUPPORT)
#include "BoundaryPointInlines.h"
#include "CachedImage.h"
#include "Chrome.h"
#include "ColorSerialization.h"
#include "ConcreteObjectSize.h"
#include "ContainerNodeInlines.h"
#include "DataTransfer.h"
#include "DocumentEventLoop.h"
#include "DocumentFragment.h"
#include "DocumentPage.h"
#include "DocumentQuirks.h"
#include "DocumentResourceLoader.h"
#include "DocumentSecurityOrigin.h"
#include "DocumentView.h"
#include "DragActions.h"
#include "DragClient.h"
#include "DragData.h"
#include "DragEventTargetData.h"
#include "DragImage.h"
#include "DragState.h"
#include "Editing.h"
#include "Editor.h"
#include "EditorClient.h"
#include "ElementAncestorIteratorInlines.h"
#include "EventHandler.h"
#include "File.h"
#include "FloatRect.h"
#include "FocusController.h"
#include "FrameDestructionObserverInlines.h"
#include "FrameInlines.h"
#include "FrameLoadRequest.h"
#include "FrameLoader.h"
#include "FrameSelection.h"
#include "GCPersistent.h"
#include "GCRootedMalloc.h"
#include "HTMLAttachmentElement.h"
#include "HTMLImageElement.h"
#include "HTMLInputElement.h"
#include "HTMLModelElement.h"
#include "HTMLPlugInElement.h"
#include "HitTestRequest.h"
#include "HitTestResult.h"
#include "HostWindow.h"
#include "Image.h"
#include "ImageOrientation.h"
#include "ImageOverlay.h"
#include "Model.h"
#include "MoveSelectionCommand.h"
#include "MutableStyleProperties.h"
#include "OriginAccessPatterns.h"
#include "Pasteboard.h"
#include "PlatformKeyboardEvent.h"
#include "PlatformMouseEvent.h"
#include "PluginDocument.h"
#include "PluginViewBase.h"
#include "PositionInlines.h"
#include "PromisedAttachmentInfo.h"
#include "Range.h"
#include "RemoteFrame.h"
#include "RemoteUserInputEventData.h"
#include "RenderAttachment.h"
#include "RenderFileUploadControl.h"
#include "RenderImage.h"
#include "ReplaceSelectionCommand.h"
#include "ResourceRequest.h"
#include "SecurityOrigin.h"
#include "Settings.h"
#include "ShadowRoot.h"
#include "SimpleRange.h"
#include "StyleComputedStyle+GettersInlines.h"
#include "TaskSource.h"
#include "Text.h"
#include "TextEvent.h"
#include "TypedElementDescendantIteratorInlines.h"
#include "VisiblePosition.h"
#include "WebContentReader.h"
#include "markup.h"
#include <JavaScriptCore/ConsoleTypes.h>
#include <wtf/Scope.h>
#include <wtf/SetForScope.h>
#include <wtf/TZoneMallocInlines.h>
#include <wtf/text/MakeString.h>
#endif

#if ENABLE(DATA_DETECTION)
#include "DataDetection.h"
#endif

#if PLATFORM(IOS_FAMILY)
#include "SelectionGeometry.h"
#endif

namespace WebCore {

WTF_MAKE_TZONE_ALLOCATED_IMPL(DragController);

bool isDraggableLink(const Element& element)
{
    if (auto* anchorElement = dynamicDowncast<HTMLAnchorElement>(element)) {
        if (!anchorElement->isLiveLink())
            return false;
#if ENABLE(DATA_DETECTION)
        return !DataDetection::isDataDetectorURL(anchorElement->href());
#else
        return true;
#endif
    }
    if (is<SVGAElement>(element))
        return element.isLink();
    return false;
}

#if ENABLE(DRAG_SUPPORT)
static PlatformMouseEvent createMouseEvent(const DragData& dragData)
{
    auto modifiers = PlatformKeyboardEvent::currentStateOfModifierKeys();
    return PlatformMouseEvent(dragData.clientPosition(), dragData.globalPosition(), MouseButton::Left, PlatformEvent::Type::MouseMoved, 0, modifiers, MonotonicTime::now(), ForceAtClick, SyntheticClickType::NoTap, MouseEventInputSource::Default);
}

DragController::DragController(Page& page, std::unique_ptr<DragClient>&& client)
    : m_page(page)
    , m_client(WTF::move(client))
{
}

DragController::~DragController() = default;

static DocumentFragment* documentFragmentFromDragData(const DragData& dragData, LocalFrame& frame, const SimpleRange& context, bool allowPlainText, bool& chosePlainText)
{
    chosePlainText = false;

    if (dragData.containsCompatibleContent()) {
        if (auto* fragment = WTF::getPtr(protect(frame.editor())->webContentFromPasteboard(*Pasteboard::create(dragData), context, allowPlainText, chosePlainText)))
            return fragment;

        if (dragData.containsURL(DragData::DoNotConvertFilenames)) {
            String title;
            String url = dragData.asURL(DragData::DoNotConvertFilenames, &title);
            if (!url.isEmpty()) {
                auto& document = context.start.document();
                auto& anchor = HTMLAnchorElement::create(document);
                anchor.setAttributeWithoutSynchronization(HTMLNames::hrefAttr, AtomString { url });
                if (title.isEmpty()) {
                    // Try the plain text first because the URL might be normalized or escaped.
                    if (dragData.containsPlainText())
                        title = dragData.asPlainText();
                    if (title.isEmpty())
                        title = url;
                }
                anchor.appendChild(document.createTextNode(WTF::move(title)));
                auto& fragment = document.createDocumentFragment();
                fragment.appendChild(anchor);
                return &fragment;
            }
        }
    }
    if (allowPlainText && dragData.containsPlainText()) {
        chosePlainText = true;
        return WTF::getPtr(createFragmentFromText(context, dragData.asPlainText()));
    }

    return nullptr;
}

#if !PLATFORM(IOS_FAMILY)

DragOperation DragController::platformGenericDragOperation()
{
    return DragOperation::Move;
}

#endif

bool DragController::dragIsMove(FrameSelection& selection, const DragData& dragData)
{
    const VisibleSelection& visibleSelection = selection.selection();
    return m_documentUnderMouse == m_dragInitiator && visibleSelection.isContentEditable() && visibleSelection.isRange() && !isCopyKeyDown(dragData);
}

void DragController::clearDragCaret()
{
    m_page->dragCaretController().clear();
}

void DragController::dragEnded(MayExtendDragSession mayExtendDragSession)
{
    if (mayExtendDragSession == MayExtendDragSession::No)
        m_dragInitiator = nullptr;
    m_didInitiateDrag = false;
    m_documentUnderMouse = nullptr;
    clearDragCaret();
    removeAllDroppedImagePlaceholders();
    
    client().dragEnded();
}

void DragController::dragExited(LocalFrame& frame, DragData&& dragData)
{
    disallowFileAccessIfNeeded(dragData);
    if (frame.view())
        frame.eventHandler().cancelDragAndDrop(createMouseEvent(dragData), Pasteboard::create(dragData), dragData.draggingSourceOperationMask(), dragData.containsFiles());
    mouseMovedIntoDocument(nullptr);
    if (auto* fileInput = std::exchange(m_fileInputElementUnderMouse, nullptr).get())
        fileInput->setCanReceiveDroppedFiles(false);
}

NODELETE inline static bool dragIsHandledByDocument(DragHandlingMethod dragHandlingMethod)
{
    return dragHandlingMethod != DragHandlingMethod::None && dragHandlingMethod != DragHandlingMethod::PageLoad;
}

DragEventTargetData DragController::performDragOperation(DragData&& dragData, LocalFrame& frame)
{
    if (!m_droppedImagePlaceholders.isEmpty() && m_droppedImagePlaceholderRange && tryToUpdateDroppedImagePlaceholders(dragData)) {
        m_droppedImagePlaceholders.clear();
        m_droppedImagePlaceholderRange = std::nullopt;
        m_documentUnderMouse = nullptr;
        clearDragCaret();
        return { DragEventHandled::Yes };
    }

    removeAllDroppedImagePlaceholders();

    SetForScope isPerformingDrop(m_isPerformingDrop, true);

    OptionSet<HitTestRequest::Type> hitType;
    if (frame.contentRenderer())
        hitType = { HitTestRequest::Type::ReadOnly, HitTestRequest::Type::Active, HitTestRequest::Type::AllowChildFrameContent };

    auto hitTestResult = frame.hitTestResultAtPoint(dragData.clientPosition(), hitType);

    m_documentUnderMouse = hitTestResult.innerNode() ? &hitTestResult.innerNode()->document() : nullptr;

    disallowFileAccessIfNeeded(dragData);

    ShouldOpenExternalURLsPolicy shouldOpenExternalURLsPolicy = ShouldOpenExternalURLsPolicy::ShouldNotAllow;
    if (auto* document = m_documentUnderMouse.get())
        shouldOpenExternalURLsPolicy = document->shouldOpenExternalURLsPolicyToPropagate();

    if (RefPtr remoteFrame = dynamicDowncast<RemoteFrame>(EventHandler::subframeForTargetNode(hitTestResult.targetNode()))) {
        auto pointInFrame = protect(frame.view())->windowToContents(dragData.clientPosition());
        if (auto remoteEventData = frame.eventHandler().userInputEventDataForRemoteFrame(remoteFrame.get(), pointInFrame))
            return *remoteEventData;
        return { DragEventHandled::No };
    }

    if (m_dragDestinationActionMask.contains(DragDestinationAction::DHTML) && dragIsHandledByDocument(m_dragHandlingMethod) && frame.view()) {
        client().willPerformDragDestinationAction(DragDestinationAction::DHTML, dragData);

        auto mouseEvent = createMouseEvent(dragData);
        auto pasteboard = Pasteboard::create(dragData);
        auto mask = dragData.draggingSourceOperationMask();
        auto containsFiles = dragData.containsFiles();

        DragEventTargetData performDragAndDropResult = frame.eventHandler().performDragAndDrop(mouseEvent, WTF::move(pasteboard), mask, containsFiles, hitTestResult, WTF::move(dragData));

        if (auto handled = std::get_if<DragEventHandled>(&performDragAndDropResult); handled && *handled == DragEventHandled::Yes) {
            clearDragCaret();
            m_documentUnderMouse = nullptr;
            return { DragEventHandled::Yes };
        }
    }

    if (m_dragDestinationActionMask.contains(DragDestinationAction::Edit) && concludeEditDrag(dragData)) {
        client().didConcludeEditDrag();
        m_documentUnderMouse = nullptr;
        clearDragCaret();
        return { DragEventHandled::Yes };
    }

    m_documentUnderMouse = nullptr;
    clearDragCaret();

    if (!operationForLoad(dragData))
        return { DragEventHandled::No };

    auto urlString = dragData.asURL();
    if (urlString.isEmpty() || URL { urlString.impl() }.protocolIsJavaScript())
        return { DragEventHandled::No };

    client().willPerformDragDestinationAction(DragDestinationAction::Load, dragData);
    ResourceRequest resourceRequest { WTF::move(urlString) };
    resourceRequest.setIsAppInitiated(false);
    FrameLoadRequest frameLoadRequest { frame, WTF::move(resourceRequest) };
    frameLoadRequest.setShouldOpenExternalURLsPolicy(shouldOpenExternalURLsPolicy);
    frameLoadRequest.setIsRequestFromClientOrUserInput();
    frame.loader().load(WTF::move(frameLoadRequest));
    return { DragEventHandled::Yes };
}

void DragController::mouseMovedIntoDocument(Document* newDocument)
{
    if (m_documentUnderMouse == newDocument)
        return;

    // If we were over another document clear the selection
    if (m_documentUnderMouse)
        clearDragCaret();
    m_documentUnderMouse = newDocument;
}

Variant<std::optional<DragOperation>, RemoteUserInputEventData> DragController::dragEnteredOrUpdated(LocalFrame& frame, DragData&& dragData)
{
    auto point = protect(frame.view())->windowToContents(dragData.clientPosition());
    auto hitTestResult = HitTestResult(point);
    if (frame.contentRenderer()) {
        constexpr OptionSet<HitTestRequest::Type> hitType { HitTestRequest::Type::ReadOnly, HitTestRequest::Type::Active, HitTestRequest::Type::DisallowUserAgentShadowContent, HitTestRequest::Type::AllowChildFrameContent };
        hitTestResult = frame.eventHandler().hitTestResultAtPoint(point, hitType);
    }

    if (RefPtr remoteSubframe = dynamicDowncast<RemoteFrame>(frame.eventHandler().subframeForTargetNode(hitTestResult.targetNode()))) {
        if (auto remoteEventData = frame.eventHandler().userInputEventDataForRemoteFrame(remoteSubframe.get(), point))
            return *remoteEventData;
        return std::nullopt;
    }

    mouseMovedIntoDocument(hitTestResult.innerNode() ? &hitTestResult.innerNode()->document() : nullptr);

    m_dragDestinationActionMask = dragData.dragDestinationActionMask();
    if (m_dragDestinationActionMask.isEmpty()) {
        clearDragCaret(); // FIXME: Why not call mouseMovedIntoDocument(nullptr)?
        return std::nullopt;
    }

    disallowFileAccessIfNeeded(dragData);

    std::optional<DragOperation> dragOperation;
    m_dragHandlingMethod = tryDocumentDrag(frame, dragData, m_dragDestinationActionMask, dragOperation);
    if (m_dragHandlingMethod == DragHandlingMethod::None && (m_dragDestinationActionMask.contains(DragDestinationAction::Load))) {
        dragOperation = operationForLoad(dragData);
        if (dragOperation)
            m_dragHandlingMethod = DragHandlingMethod::PageLoad;
    } else if (m_dragHandlingMethod == DragHandlingMethod::SetColor)
        dragOperation = DragOperation::Copy;

    updateSupportedTypeIdentifiersForDragHandlingMethod(m_dragHandlingMethod, dragData);
    return dragOperation;
}

void DragController::disallowFileAccessIfNeeded(DragData& dragData)
{
    auto* documentUnderMouse = m_documentUnderMouse.get();
    RefPtr frame = documentUnderMouse ? documentUnderMouse->frame() : nullptr;
    if (frame && !frame->eventHandler().canDropCurrentlyDraggedImageAsFile())
        dragData.disallowFileAccess();
}

static HTMLInputElement* asFileInput(Node& node)
{
    auto* inputElement = dynamicDowncast<HTMLInputElement>(node);
    if (!inputElement)
        return nullptr;

    // If this is a button inside of the a file input, move up to the file input.
    if (inputElement->isTextButton())
        inputElement = dynamicDowncast<HTMLInputElement>(inputElement->shadowHost());

    return inputElement && inputElement->isFileUpload() ? inputElement : nullptr;
}

NODELETE static bool isEnabledColorInput(Node& node)
{
    auto* input = dynamicDowncast<HTMLInputElement>(node);
    return input && input->isColorControl() && !input->isDisabledFormControl();
}

NODELETE static bool isInShadowTreeOfEnabledColorInput(Node& node)
{
    auto* host = node.shadowHost();
    return host && isEnabledColorInput(*host);
}

// This can return null if an empty document is loaded.
static Element* elementUnderMouse(Document& documentUnderMouse, const IntPoint& p)
{
    RefPtr frame = documentUnderMouse.frame();
    float zoomFactor = frame ? frame->pageZoomFactor() : 1;
    LayoutPoint point(p.x() * zoomFactor, p.y() * zoomFactor);

    HitTestResult result(point);
    documentUnderMouse.hitTest(HitTestRequest(), result);

    auto* node = result.innerNode();
    if (!node)
        return nullptr;

    // FIXME: Use parentElementInComposedTree here.
    auto* element = dynamicDowncast<Element>(*node);
    if (!element)
        element = node->parentElement();
    auto* host = element->shadowHost();
    return host ? host : element;
}

#if !PLATFORM(IOS_FAMILY)

void DragController::updateSupportedTypeIdentifiersForDragHandlingMethod(DragHandlingMethod, const DragData&) const
{
}

#endif

DragHandlingMethod DragController::tryDocumentDrag(LocalFrame& frame, const DragData& dragData, OptionSet<DragDestinationAction> destinationActionMask, std::optional<DragOperation>& dragOperation)
{
    if (!m_documentUnderMouse)
        return DragHandlingMethod::None;

    if (m_dragInitiator) {
        if (!protect(m_documentUnderMouse.get()->securityOrigin())->canReceiveDragData(protect(m_dragInitiator.get()->securityOrigin())))
            return DragHandlingMethod::None;
    } else if (dragData.flags().contains(DragApplicationFlags::IsSource)) {
        // The drag was initiated by this page, but from a frame in another process.
        // We can't check its origin but we know it is not a same-origin drag.
        return DragHandlingMethod::None;
    }

    bool isHandlingDrag = false;
    if (destinationActionMask.contains(DragDestinationAction::DHTML)) {
        isHandlingDrag = tryDHTMLDrag(frame, dragData, dragOperation);
        // Do not continue if m_documentUnderMouse has been reset by tryDHTMLDrag.
        // tryDHTMLDrag fires dragenter event. The event listener that listens
        // to this event may create a nested message loop (open a modal dialog),
        // which could process dragleave event and reset m_documentUnderMouse in
        // dragExited.
        if (!m_documentUnderMouse)
            return DragHandlingMethod::None;
    }

    // It's unclear why this check is after tryDHTMLDrag.
    // We send drag events in tryDHTMLDrag and that may be the reason.
    RefPtr frameView = m_documentUnderMouse.get()->view();
    if (!frameView)
        return DragHandlingMethod::None;

    if (isHandlingDrag) {
        clearDragCaret();
        m_numberOfItemsToBeAccepted = dragData.numberOfFiles();
        return DragHandlingMethod::NonDefault;
    }

    if (destinationActionMask.contains(DragDestinationAction::Edit) && canProcessDrag(frame, dragData)) {
        if (dragData.containsColor()) {
            dragOperation = DragOperation::Generic;
            return DragHandlingMethod::SetColor;
        }

        IntPoint point = frameView->windowToContents(dragData.clientPosition());
        auto* element = elementUnderMouse(*m_documentUnderMouse.get(), point);
        if (!element)
            return DragHandlingMethod::None;

        auto* elementAsFileInput = asFileInput(*element);
        if (m_fileInputElementUnderMouse != elementAsFileInput) {
            if (auto* previousFileInput = m_fileInputElementUnderMouse.get())
                previousFileInput->setCanReceiveDroppedFiles(false);
            m_fileInputElementUnderMouse = elementAsFileInput;
        }
        
        if (!m_fileInputElementUnderMouse)
            m_page->dragCaretController().setCaretPosition(protect(m_documentUnderMouse.get()->frame())->visiblePositionForPoint(point));
        else
            clearDragCaret();

        RefPtr innerFrame = element->document().frame();
        dragOperation = dragIsMove(protect(innerFrame->selection()), dragData) ? DragOperation::Move : DragOperation::Copy;

        unsigned numberOfFiles = dragData.numberOfFiles();
        if (auto* fileInput = m_fileInputElementUnderMouse.get()) {
            if (fileInput->isDisabledFormControl())
                m_numberOfItemsToBeAccepted = 0;
            else if (fileInput->multiple())
                m_numberOfItemsToBeAccepted = numberOfFiles;
            else if (numberOfFiles > 1)
                m_numberOfItemsToBeAccepted = 0;
            else
                m_numberOfItemsToBeAccepted = 1;
            
            if (!m_numberOfItemsToBeAccepted)
                dragOperation = std::nullopt;
            fileInput->setCanReceiveDroppedFiles(m_numberOfItemsToBeAccepted);
        } else {
            // We are not over a file input element. The dragged item(s) will loaded into the view,
            // dropped as text paths on other input elements, or handled by script on the page.
            m_numberOfItemsToBeAccepted = numberOfFiles;
        }

        if (m_fileInputElementUnderMouse)
            return DragHandlingMethod::UploadFile;

        if (m_page->dragCaretController().isContentRichlyEditable())
            return DragHandlingMethod::EditRichText;

        return DragHandlingMethod::EditPlainText;
    }
    
    // We are not over an editable region. Make sure we're clearing any prior drag cursor.
    clearDragCaret();
    if (auto* fileInput = std::exchange(m_fileInputElementUnderMouse, nullptr).get())
        fileInput->setCanReceiveDroppedFiles(false);
    return DragHandlingMethod::None;
}

OptionSet<DragSourceAction> DragController::delegateDragSourceAction(const IntPoint& rootViewPoint)
{
    m_dragSourceAction = client().dragSourceActionMaskForPoint(rootViewPoint);
    return m_dragSourceAction;
}

std::optional<DragOperation> DragController::operationForLoad(const DragData& dragData)
{
    RefPtr localMainFrame = m_page->localMainFrame();
    if (!localMainFrame)
        return std::nullopt;
    auto* document = localMainFrame->documentAtPoint(dragData.clientPosition());

    bool pluginDocumentAcceptsDrags = false;
    if (auto* pluginDocument = dynamicDowncast<PluginDocument>(document)) {
        if (RefPtr pluginView = pluginDocument->pluginWidget())
            pluginDocumentAcceptsDrags = pluginView->shouldAllowNavigationFromDrags();
    }

    if (document && (m_didInitiateDrag || (is<PluginDocument>(*document) && !pluginDocumentAcceptsDrags) || document->hasEditableStyle()))
        return std::nullopt;
    return dragOperation(dragData);
}

static bool setSelectionToDragCaret(LocalFrame* frame, VisibleSelection& dragCaret, const IntPoint& point)
{
    Ref protectedFrame { *frame };
    protect(frame->selection())->setSelection(dragCaret);
    if (frame->selection().selection().isNone()) {
        dragCaret = frame->visiblePositionForPoint(point);
        protect(frame->selection())->setSelection(dragCaret);
    }
    return !frame->selection().isNone() && frame->selection().selection().isContentEditable();
}

bool DragController::dispatchTextInputEventFor(LocalFrame* innerFrame, const DragData& dragData)
{
    ASSERT(m_page->dragCaretController().hasCaret());
    String text = m_page->dragCaretController().isContentRichlyEditable() ? emptyString() : dragData.asPlainText();
    auto* target = WTF::getPtr(protect(innerFrame->editor())->findEventTargetFrom(m_page->dragCaretController().caretPosition()));
    // FIXME: What guarantees target is not null?
    auto& event = TextEvent::createForDrop(protect(protect(innerFrame)->windowProxy()).ptr(), WTF::move(text));
    target->dispatchEvent(event);
    return !event.defaultPrevented();
}

bool DragController::concludeEditDrag(const DragData& dragData)
{
    auto* fileInput = std::exchange(m_fileInputElementUnderMouse, nullptr).get();
    if (fileInput)
        fileInput->setCanReceiveDroppedFiles(false);

    auto* documentUnderMouse = m_documentUnderMouse.get();
    if (!documentUnderMouse)
        return false;

    IntPoint point = protect(documentUnderMouse->view())->windowToContents(dragData.clientPosition());
    auto* element = elementUnderMouse(*documentUnderMouse, point);
    if (!element)
        return false;
    RefPtr innerFrame = element->document().frame();
    ASSERT(innerFrame);

    if (m_page->dragCaretController().hasCaret() && !dispatchTextInputEventFor(innerFrame.get(), dragData))
        return true;

    if (dragData.containsColor()) {
        Color color = dragData.asColor();
        if (!color.isValid())
            return false;
        if (isEnabledColorInput(*element)) {
            auto& input = downcast<HTMLInputElement>(*element);
            input.setValue(serializationForHTML(color), DispatchInputAndChangeEvent);
            return true;
        }
        auto innerRange = innerFrame->selection().selection().toNormalizedRange();
        if (!innerRange)
            return false;
        Ref style = MutableStyleProperties::create();
        style->setProperty(CSSPropertyID::Color, serializationForHTML(color));
        if (!protect(innerFrame->editor())->shouldApplyStyle(style, *innerRange))
            return false;
        client().willPerformDragDestinationAction(DragDestinationAction::Edit, dragData);
        protect(innerFrame->editor())->applyStyle(style.ptr(), EditAction::SetColor);
        return true;
    }

    if (dragData.containsFiles() && fileInput) {
        // fileInput should be the element we hit tested for, unless it was made
        // display:none in a drop event handler.
        ASSERT(fileInput == element || !fileInput->renderer());
        if (fileInput->isDisabledFormControl())
            return false;

        return fileInput->receiveDroppedFiles(dragData);
    }

    if (!canProcessDrag(*innerFrame, dragData))
        return false;

    VisibleSelection dragCaret = m_page->dragCaretController().caretPosition();
    auto range = dragCaret.toNormalizedRange();
    auto* rootEditableElement = innerFrame->selection().selection().rootEditableElement();

    // For range to be null a WebKit client must have done something bad while
    // manually controlling drag behaviour
    if (!range)
        return false;

    ResourceCacheValidationSuppressor validationSuppressor(range->start.document().cachedResourceLoader());
    Ref editor = innerFrame->editor();
    bool isMove = dragIsMove(protect(innerFrame->selection()), dragData);
    if (isMove || dragCaret.isContentRichlyEditable()) {
        bool chosePlainText = false;
        auto* fragment = documentFragmentFromDragData(dragData, *innerFrame, *range, true, chosePlainText);
        if (!fragment || !editor->shouldInsertFragment(*fragment, range, EditorInsertAction::Dropped))
            return false;

        client().willPerformDragDestinationAction(DragDestinationAction::Edit, dragData);

        if (CheckedPtr client = editor->client(); client && client->performTwoStepDrop(*fragment, *range, isMove))
            return true;

        if (isMove) {
            // NSTextView behavior is to always smart delete on moving a selection,
            // but only to smart insert if the selection granularity is word granularity.
            bool smartDelete = editor->smartInsertDeleteEnabled();
            bool smartInsert = smartDelete && innerFrame->selection().granularity() == TextGranularity::WordGranularity && dragData.canSmartReplace();
            MoveSelectionCommand::create(*fragment, dragCaret.base(), smartInsert, smartDelete)->apply();
        } else {
            if (setSelectionToDragCaret(innerFrame.get(), dragCaret, point)) {
                OptionSet<ReplaceSelectionCommand::CommandOption> options { ReplaceSelectionCommand::SelectReplacement, ReplaceSelectionCommand::PreventNesting };
                if (dragData.canSmartReplace())
                    options.add(ReplaceSelectionCommand::SmartReplace);
                if (chosePlainText || dragData.shouldMatchStyleOnDrop())
                    options.add(ReplaceSelectionCommand::MatchStyle);
                ReplaceSelectionCommand::create(*m_documentUnderMouse.get(), fragment, options, EditAction::InsertFromDrop)->apply();
            }
        }
    } else {
        String text = dragData.asPlainText();
        if (text.isEmpty() || !editor->shouldInsertText(text, *range, EditorInsertAction::Dropped))
            return false;

        client().willPerformDragDestinationAction(DragDestinationAction::Edit, dragData);
        auto* fragment = WTF::getPtr(createFragmentFromText(*range, text));
        if (CheckedPtr client = editor->client(); client && client->performTwoStepDrop(*fragment, *range, isMove))
            return true;

        if (setSelectionToDragCaret(innerFrame.get(), dragCaret, point))
            ReplaceSelectionCommand::create(*m_documentUnderMouse.get(), fragment, { ReplaceSelectionCommand::SelectReplacement, ReplaceSelectionCommand::MatchStyle, ReplaceSelectionCommand::PreventNesting }, EditAction::InsertFromDrop)->apply();
    }

    if (rootEditableElement) {
        if (RefPtr frame = rootEditableElement->document().frame())
            frame->eventHandler().updateDragStateAfterEditDragIfNeeded(*rootEditableElement);
    }

    return true;
}

bool DragController::canProcessDrag(LocalFrame& frame, const DragData& dragData)
{
    Ref rootFrame = frame.rootFrame();
    IntPoint point = protect(rootFrame->view())->windowToContents(dragData.clientPosition());
    HitTestResult result = HitTestResult(point);
    if (!rootFrame->contentRenderer())
        return false;

    constexpr OptionSet<HitTestRequest::Type> hitType { HitTestRequest::Type::ReadOnly, HitTestRequest::Type::Active, HitTestRequest::Type::AllowChildFrameContent };
    result = rootFrame->eventHandler().hitTestResultAtPoint(point, hitType);

    auto* dragNode = result.innerNonSharedNode();
    if (!dragNode)
        return false;

    DragData::DraggingPurpose dragPurpose = DragData::DraggingPurpose::ForEditing;
    if (asFileInput(*dragNode))
        dragPurpose = DragData::DraggingPurpose::ForFileUpload;
    else if (isEnabledColorInput(*dragNode) || isInShadowTreeOfEnabledColorInput(*dragNode))
        dragPurpose = DragData::DraggingPurpose::ForColorControl;

    if (!dragData.containsCompatibleContent(dragPurpose))
        return false;

    if (dragPurpose == DragData::DraggingPurpose::ForFileUpload)
        return true;

    if (dragPurpose == DragData::DraggingPurpose::ForColorControl)
        return true;

    if (!dragNode->hasEditableStyle())
        return false;

    if (m_didInitiateDrag && m_documentUnderMouse == m_dragInitiator && result.isSelected())
        return false;

    return true;
}

static std::optional<DragOperation> defaultOperationForDrag(OptionSet<DragOperation> sourceOperationMask)
{
    // This is designed to match IE's operation fallback for the case where
    // the page calls preventDefault() in a drag event but doesn't set dropEffect.
    if (sourceOperationMask.containsAll({ DragOperation::Copy, DragOperation::Link, DragOperation::Generic, DragOperation::Private, DragOperation::Move, DragOperation::Delete }))
        return DragOperation::Copy;
    if (sourceOperationMask.isEmpty())
        return std::nullopt;
    if (sourceOperationMask.contains(DragOperation::Move))
        return DragOperation::Move;
    if (sourceOperationMask.contains(DragOperation::Generic))
        return DragController::platformGenericDragOperation();
    if (sourceOperationMask.contains(DragOperation::Copy))
        return DragOperation::Copy;
    if (sourceOperationMask.contains(DragOperation::Link))
        return DragOperation::Link;
    
    // FIXME: Does IE really return "generic" even if no operations were allowed by the source?
    return DragOperation::Generic;
}

bool DragController::tryDHTMLDrag(LocalFrame& frame, const DragData& dragData, std::optional<DragOperation>& operation)
{
    ASSERT(m_documentUnderMouse);
    Ref protectedFrame(frame);
    RefPtr view = protectedFrame->view();
    if (!view)
        return false;

    auto sourceOperationMask = dragData.draggingSourceOperationMask();
    auto targetResponse = protectedFrame->eventHandler().updateDragAndDrop(createMouseEvent(dragData), [&dragData]() {
        return Pasteboard::create(dragData);
    }, sourceOperationMask, dragData.containsFiles());
    if (!targetResponse.accept)
        return false;

    if (!targetResponse.operationMask)
        operation = defaultOperationForDrag(sourceOperationMask);
    else if (!sourceOperationMask.containsAny(targetResponse.operationMask.value())) // The element picked an operation which is not supported by the source.
        operation = std::nullopt;
    else
        operation = defaultOperationForDrag(targetResponse.operationMask.value());

    return true;
}

static bool imageElementIsDraggable(const HTMLImageElement& image, const LocalFrame& sourceFrame)
{
#if ENABLE(MULTI_REPRESENTATION_HEIC)
    if (image.isMultiRepresentationHEIC())
        return false;
#endif

    if (sourceFrame.settings().loadsImagesAutomatically())
        return true;

    CheckedPtr renderImage = dynamicDowncast<RenderImage>(image.renderer());
    if (!renderImage)
        return false;

    RefPtr cachedImage = renderImage->cachedImage();
    return cachedImage && !cachedImage->errorOccurred() && cachedImage->image();
}

#if ENABLE(MODEL_ELEMENT)

static bool modelElementIsDraggable(const HTMLModelElement& modelElement)
{
    return modelElement.supportsDragging() && !!modelElement.model();
}

#endif

#if ENABLE(ATTACHMENT_ELEMENT)

static HTMLAttachmentElement* enclosingAttachmentElement(Element& element)
{
    if (auto* attachment = dynamicDowncast<HTMLAttachmentElement>(element))
        return attachment;

    return dynamicDowncast<HTMLAttachmentElement>(element.parentOrShadowHostElement());
}

#endif

Element* DragController::draggableElement(const LocalFrame* sourceFrame, Element* startElement, const IntPoint& dragOrigin, DragState& state) const
{
    state.type = protect(sourceFrame->selection())->contains(dragOrigin) ? DragSourceAction::Selection : OptionSet<DragSourceAction>({ });
    if (!startElement)
        return nullptr;

#if ENABLE(ATTACHMENT_ELEMENT)
    if (auto* attachment = enclosingAttachmentElement(*startElement)) {
        auto& selection = sourceFrame->selection().selection();
        bool isSingleAttachmentSelection = selection.start() == Position(attachment, Position::PositionIsBeforeAnchor) && selection.end() == Position(attachment, Position::PositionIsAfterAnchor);
        CheckedPtr renderer = attachment->renderer();
        if (!renderer || renderer->style().userDrag() == UserDrag::None)
            return nullptr;

        auto selectedRange = selection.firstRange();
        if (isSingleAttachmentSelection || !selectedRange || !contains<ComposedTree>(*selectedRange, *attachment)) {
            state.type = DragSourceAction::Attachment;
            return attachment;
        }
    }
#endif // ENABLE(ATTACHMENT_ELEMENT)

    auto* selectionDragElement = state.type.contains(DragSourceAction::Selection) && m_dragSourceAction.contains(DragSourceAction::Selection) ? startElement : nullptr;
    if (ImageOverlay::isOverlayText(startElement))
        return selectionDragElement;

    for (auto* element = startElement; element; element = element->parentOrShadowHostElement()) {
        CheckedPtr renderer = element->renderer();
        if (!renderer)
            continue;

        UserDrag dragMode = renderer->style().userDrag();
        if (m_dragSourceAction.contains(DragSourceAction::DHTML) && dragMode == UserDrag::Element) {
            state.type = DragSourceAction::DHTML;
            return element;
        }
        if (dragMode == UserDrag::Auto) {
            if (auto* image = dynamicDowncast<HTMLImageElement>(*element); image
                && m_dragSourceAction.contains(DragSourceAction::Image)
                && imageElementIsDraggable(*image, *sourceFrame)) {
                state.type.add(DragSourceAction::Image);
                return element;
            }
            if (m_dragSourceAction.contains(DragSourceAction::Link) && isDraggableLink(*element)) {
                state.type.add(DragSourceAction::Link);
                return element;
            }
#if ENABLE(ATTACHMENT_ELEMENT)
            if (auto* attachment = dynamicDowncast<HTMLAttachmentElement>(*element); attachment
                && m_dragSourceAction.contains(DragSourceAction::Attachment)
                && attachment->file()) {
                state.type.add(DragSourceAction::Attachment);
                return element;
            }
#endif
            if (m_dragSourceAction.contains(DragSourceAction::Color) && isEnabledColorInput(*element)) {
                state.type.add(DragSourceAction::Color);
                return element;
            }
#if ENABLE(MODEL_ELEMENT)
            if (auto* model = dynamicDowncast<HTMLModelElement>(*element); model
                && m_dragSourceAction.contains(DragSourceAction::Model)
                && modelElementIsDraggable(*model)) {
                state.type.add(DragSourceAction::Model);
                return element;
            }
#endif
        }
    }

    // We either have nothing to drag or we have a selection and we're not over a draggable element.
    return selectionDragElement;
}

static void selectElement(Element& element)
{
    if (RefPtr frame = element.document().frame()) {
        if (auto range = makeRangeSelectingNode(element))
            protect(frame->selection())->setSelection(*range);
    }
}

NODELETE static IntPoint dragLocForDHTMLDrag(const IntPoint& mouseDraggedPoint, const IntPoint& dragOrigin, const IntPoint& dragImageOffset, bool isLinkImage)
{
    // dragImageOffset is the cursor position relative to the lower-left corner of the image.
#if PLATFORM(MAC)
    // We add in the Y dimension because we are a flipped view, so adding moves the image down.
    const int yOffset = dragImageOffset.y();
#else
    const int yOffset = -dragImageOffset.y();
#endif

    if (isLinkImage)
        return IntPoint(mouseDraggedPoint.x() - dragImageOffset.x(), mouseDraggedPoint.y() + yOffset);

    return IntPoint(dragOrigin.x() - dragImageOffset.x(), dragOrigin.y() + yOffset);
}

static FloatPoint dragImageAnchorPointForSelectionDrag(LocalFrame& frame, const IntPoint& mouseDraggedPoint)
{
    IntRect draggingRect = enclosingIntRect(protect(frame.selection())->selectionBounds());

    float x = (mouseDraggedPoint.x() - draggingRect.x()) / (float)draggingRect.width();
    float y = (mouseDraggedPoint.y() - draggingRect.y()) / (float)draggingRect.height();

    return FloatPoint { x, y };
}

static IntPoint dragLocForSelectionDrag(LocalFrame& src)
{
    IntRect draggingRect = enclosingIntRect(protect(src.selection())->selectionBounds());
    int xpos = draggingRect.maxX();
    xpos = draggingRect.x() < xpos ? draggingRect.x() : xpos;
    int ypos = draggingRect.maxY();
#if PLATFORM(COCOA)
    // Deal with flipped coordinates on Mac
    ypos = draggingRect.y() > ypos ? draggingRect.y() : ypos;
#else
    ypos = draggingRect.y() < ypos ? draggingRect.y() : ypos;
#endif
    return IntPoint(xpos, ypos);
}

void DragController::prepareForDragStart(LocalFrame& source, OptionSet<DragSourceAction> actionMask, Element& element, DataTransfer& dataTransfer, const IntPoint& dragOrigin) const
{
#if !PLATFORM(WIN)
    Ref protectedSource { source };
    auto hitTestResult = hitTestResultForDragStart(source, element, dragOrigin);
    if (!hitTestResult)
        return;

    auto& pasteboard = dataTransfer.pasteboard();
    Ref editor = source.editor();
    if (actionMask == DragSourceAction::Selection) {
        if (enclosingTextFormControl(source.selection().selection().start()))
            pasteboard.writePlainText(editor->selectedTextForDataTransfer(), Pasteboard::CannotSmartReplace);
        else
            editor->writeSelectionToPasteboard(pasteboard);
        return;
    }

    CheckedPtr renderImage = dynamicDowncast<RenderImage>(element.renderer());
    RefPtr cachedImage = renderImage ? renderImage->cachedImage() : nullptr;
    auto imageURL = hitTestResult->absoluteImageURL();
    if (actionMask.contains(DragSourceAction::Image) && !imageURL.isEmpty() && cachedImage && cachedImage->canRender()) {
        editor->writeImageToPasteboard(pasteboard, element, imageURL, { });
        return;
    }

    auto linkURL = hitTestResult->absoluteLinkURL();
    if (actionMask.contains(DragSourceAction::Link) && !linkURL.isEmpty() && protect(source.document()->securityOrigin())->canDisplay(linkURL, OriginAccessPatternsForWebProcess::singleton()))
        editor->copyURL(linkURL, hitTestResult->textContent().simplifyWhiteSpace(deprecatedIsSpaceOrNewline), pasteboard);
#else
    // FIXME: Make this work on Windows by implementing Editor::writeSelectionToPasteboard and Editor::writeImageToPasteboard.
    UNUSED_PARAM(source);
    UNUSED_PARAM(actionMask);
    UNUSED_PARAM(element);
    UNUSED_PARAM(dataTransfer);
    UNUSED_PARAM(dragOrigin);
#endif
}

std::optional<HitTestResult> DragController::hitTestResultForDragStart(LocalFrame& source, Element& element, const IntPoint& location) const
{
    if (!source.view() || !source.contentRenderer())
        return std::nullopt;

    constexpr OptionSet<HitTestRequest::Type> hitType { HitTestRequest::Type::ReadOnly, HitTestRequest::Type::Active, HitTestRequest::Type::AllowChildFrameContent };
    auto hitTestResult = source.eventHandler().hitTestResultAtPoint(location, hitType);

    bool sourceContainsHitNode = element.isShadowIncludingInclusiveAncestorOf(hitTestResult.innerNode());
    if (!sourceContainsHitNode) {
        // The original node being dragged isn't under the drag origin anymore... maybe it was
        // hidden or moved out from under the cursor. Regardless, we don't want to start a drag on
        // something that's not actually under the drag origin.
        return std::nullopt;
    }

    return { hitTestResult };
}

bool DragController::startDrag(LocalFrame& src, const DragState& state, OptionSet<DragOperation> sourceOperationMask, const PlatformMouseEvent& dragEvent, const IntPoint& dragOrigin, HasNonDefaultPasteboardData hasData, const std::optional<FrameIdentifier>& rootFrameID)
{
    if (!state.source)
        return false;

#if PLATFORM(GTK)
    if (dragEvent.isTouchEvent())
        return false;
#endif

    Ref protectedSrc { src };
    auto hitTestResult = hitTestResultForDragStart(src, *state.source, dragOrigin);
    if (!hitTestResult)
        return false;

    auto linkURL = hitTestResult->absoluteLinkURL();
    auto imageURL = hitTestResult->absoluteImageURL();

    IntPoint mouseDraggedPoint = protect(src.view())->windowToContents(flooredIntPoint(dragEvent.position()));

    m_draggingImageURL = URL();
    m_sourceDragOperationMask = sourceOperationMask;

#if HAVE(APPKIT_GESTURES_SUPPORT)
    // The client lifts touch drags, so text and links get a text indicator and images aren't dimmed.
    bool isTouchDrag = dragEvent.inputSource() == MouseEventInputSource::Touch;
#else
    bool isTouchDrag = false;
#endif

    DragImage dragImage;
    RefPtr<TextIndicator> dragImageTextIndicator;
    std::optional<Path> dragImageVisiblePath;
    IntPoint dragLoc(0, 0);
    IntPoint dragImageOffset(0, 0);

    ASSERT(state.dataTransfer);

    auto& dataTransfer = *state.dataTransfer;
    if (state.type == DragSourceAction::DHTML) {
        std::tie(dragImage, dragImageOffset) = dataTransfer.createDragImage(src.document());
        // We allow DHTML/JS to set the drag image, even if its a link, image or text we're dragging.
        // This is in the spirit of the IE API, which allows overriding of pasteboard data and DragOp.
        if (dragImage) {
            dragLoc = dragLocForDHTMLDrag(mouseDraggedPoint, dragOrigin, dragImageOffset, !linkURL.isEmpty());
            m_dragOffset = dragImageOffset;
        }
    }

    if ((state.type == DragSourceAction::Selection || !imageURL.isEmpty() || !linkURL.isEmpty()) && !state.shouldDispatchEvents) {
        // When no dragstart event is dispatched, selection, image, and link drags receive a default
        // set of allowed drag operations that follows from:
        // http://trac.webkit.org/browser/trunk/WebKit/mac/WebView/WebHTMLView.mm?rev=48526#L3430
        // Otherwise the mask already is what the page allowed.
        m_sourceDragOperationMask.add({ DragOperation::Generic, DragOperation::Copy });
    }

    ASSERT(state.source);
    auto& element = *state.source;

    bool mustUseLegacyDragClient = hasData == HasNonDefaultPasteboardData::Yes || client().useLegacyDragClient();

    if (state.type == DragSourceAction::Selection) {
        PasteboardWriterData pasteboardWriterData;

        if (hasData == HasNonDefaultPasteboardData::No) {
            if (src.selection().selection().isNone()) {
                // The page may have cleared out the selection in the dragstart handler, in which case we should bail
                // out of the drag, since there is no content to write to the pasteboard.
                return false;
            }

            // FIXME: This entire block is almost identical to the code in Editor::copy, and the code should be shared.
            auto selectionRange = src.selection().selection().toNormalizedRange();
            ASSERT(selectionRange);

            protect(src.editor())->willWriteSelectionToPasteboard(*selectionRange);
            auto selection = src.selection().selection();
            bool shouldDragAsPlainText = enclosingTextFormControl(selection.start());
            if (auto range = selection.range(); range && ImageOverlay::isInsideOverlay(*range))
                shouldDragAsPlainText = true;

            if (shouldDragAsPlainText) {
                if (mustUseLegacyDragClient)
                    dataTransfer.pasteboard().writePlainText(protect(src.editor())->selectedTextForDataTransfer(), Pasteboard::CannotSmartReplace);
                else {
                    PasteboardWriterData::PlainText plainText;
                    plainText.canSmartCopyOrDelete = false;
                    plainText.text = protect(src.editor())->selectedTextForDataTransfer();
                    pasteboardWriterData.setPlainText(WTF::move(plainText));
                }
            } else {
                if (mustUseLegacyDragClient) {
#if !PLATFORM(WIN)
                    protect(src.editor())->writeSelectionToPasteboard(dataTransfer.pasteboard());
#else
                    // FIXME: Convert Windows to match the other platforms and delete this.
                    dataTransfer.pasteboard().writeSelection(*selectionRange, src.editor().canSmartCopyOrDelete(), src, IncludeImageAltTextForDataTransfer);
#endif
                } else {
#if PLATFORM(COCOA)
                    protect(src.editor())->writeSelection(pasteboardWriterData);
#endif
                }
            }

            protect(src.editor())->didWriteSelectionToPasteboard();
        }
        client().willPerformDragSourceAction(DragSourceAction::Selection, dragOrigin, dataTransfer);
        if (!dragImage) {
            auto [selectionDragImage, textIndicator] = dragImageAndTextIndicatorForSelection(src);
            dragImage = WTF::move(selectionDragImage);
            dragImage.dissolveToFraction(DragImageAlpha);
            if (textIndicator && textIndicator->contentImage())
                dragImageTextIndicator = textIndicator;
#if HAVE(APPKIT_DRAG_LIFT_PLATTER)
            if (isTouchDrag)
                dragImageTextIndicator = textIndicatorForLiftedSelection(src);
#endif
            dragLoc = dragLocForSelectionDrag(src);
            m_dragOffset = IntPoint(dragOrigin.x() - dragLoc.x(), dragOrigin.y() - dragLoc.y());
        }

        if (!dragImage)
            return false;

        if (mustUseLegacyDragClient) {
            doSystemDrag(WTF::move(dragImage), WTF::move(dragImageTextIndicator), WTF::move(dragImageVisiblePath), dragLoc, dragOrigin, src, state, { }, rootFrameID);
            return true;
        }

        DragItem dragItem;
        dragItem.imageAnchorPoint = dragImageAnchorPointForSelectionDrag(src, mouseDraggedPoint);
        dragItem.image = WTF::move(dragImage);
        dragItem.textIndicator = WTF::move(dragImageTextIndicator);
        dragItem.data = WTF::move(pasteboardWriterData);
        dragItem.containsSelection = true;

        beginDrag(WTF::move(dragItem), src, dragOrigin, mouseDraggedPoint, dataTransfer, DragSourceAction::Selection);

        return true;
    }

    if (!protect(src.document()->securityOrigin())->canDisplay(linkURL, OriginAccessPatternsForWebProcess::singleton())) {
        src.document()->addConsoleMessage(MessageSource::Security, MessageLevel::Error, makeString("Not allowed to drag local resource: "_s, linkURL.stringCenterEllipsizedToLength()));
        return false;
    }

    CheckedPtr renderImage = dynamicDowncast<RenderImage>(element.renderer());
    RefPtr cachedImage = renderImage ? renderImage->cachedImage() : nullptr;
    if (!imageURL.isEmpty() && cachedImage && cachedImage->canRender() && m_dragSourceAction.contains(DragSourceAction::Image)) {
        // We shouldn't be starting a drag for an image that can't provide an extension.
        // This is an early detection for problems encountered later upon drop.
        ASSERT(!cachedImage->filenameExtension().isEmpty());

#if ENABLE(ATTACHMENT_ELEMENT)
        auto attachmentInfo = protect(src.editor())->promisedAttachmentInfo(element);
#else
        PromisedAttachmentInfo attachmentInfo;
#endif

        if (hasData == HasNonDefaultPasteboardData::No) {
            m_draggingImageURL = imageURL;
            if (element.isContentRichlyEditable())
                selectElement(element);
            if (!attachmentInfo)
                declareAndWriteDragImage(dataTransfer, element, !linkURL.isEmpty() ? linkURL : imageURL, hitTestResult->altDisplayString());
        }

        client().willPerformDragSourceAction(DragSourceAction::Image, dragOrigin, dataTransfer);

        if (!dragImage)
            doImageDrag(*renderImage, *cachedImage, dragOrigin, hitTestResult->imageRect(), src, m_dragOffset, state, WTF::move(attachmentInfo), isTouchDrag);
        else {
            // DHTML defined drag image
            doSystemDrag(WTF::move(dragImage), WTF::move(dragImageTextIndicator), WTF::move(dragImageVisiblePath), dragLoc, dragOrigin, src, state, WTF::move(attachmentInfo), rootFrameID);
        }

        return true;
    }

#if ENABLE(MODEL_ELEMENT)
    // If the user is dragging a <model> that happens to be wrapped in an <a rel="ar" href=...>,
    // let the Model drag path below package the USDZ as a rich model pasteboard item instead of
    // dropping the anchor's href URL (which reduces AR Quick Look to a download-then-preview).
    if (!linkURL.isEmpty() && m_dragSourceAction.contains(DragSourceAction::Link) && !(state.type.contains(DragSourceAction::Model) && is<HTMLModelElement>(state.source.get()))) {
#else
    if (!linkURL.isEmpty() && m_dragSourceAction.contains(DragSourceAction::Link)) {
#endif
        PasteboardWriterData pasteboardWriterData;

        String textContentWithSimplifiedWhiteSpace = hitTestResult->textContent().simplifyWhiteSpace(deprecatedIsSpaceOrNewline);

        if (hasData == HasNonDefaultPasteboardData::No) {
            // Simplify whitespace so the title put on the dataTransfer resembles what the user sees
            // on the web page. This includes replacing newlines with spaces.
            if (mustUseLegacyDragClient)
                protect(src.editor())->copyURL(linkURL, textContentWithSimplifiedWhiteSpace, dataTransfer.pasteboard());
            else
                pasteboardWriterData.setURLData(protect(src.editor())->pasteboardWriterURL(linkURL, textContentWithSimplifiedWhiteSpace));
        } else if (dataTransfer.pasteboard().canWriteTrustworthyWebURLsPboardType()) {
            // Make sure the pasteboard also contains trustworthy link data
            // but don't overwrite more general pasteboard types.
            PasteboardURL pasteboardURL;
            pasteboardURL.url = linkURL;
            pasteboardURL.title = hitTestResult->textContent();
            dataTransfer.pasteboard().writeTrustworthyWebURLsPboardType(pasteboardURL);
        }

        const VisibleSelection& sourceSelection = src.selection().selection();
        if (sourceSelection.isCaret() && sourceSelection.isContentEditable()) {
            // a user can initiate a drag on a link without having any text
            // selected.  In this case, we should expand the selection to
            // the enclosing anchor element
            Position pos = sourceSelection.base();
            if (auto* node = WTF::getPtr(enclosingAnchorElement(pos)))
                protect(src.selection())->setSelection(VisibleSelection::selectionFromContentsOfNode(node));
        }

        client().willPerformDragSourceAction(DragSourceAction::Link, dragOrigin, dataTransfer);
        if (!dragImage) {
            auto [linkDragImage, textIndicator] = dragImageAndTextIndicatorForLink(element, linkURL, textContentWithSimplifiedWhiteSpace, m_page->deviceScaleFactor());
            dragImage = WTF::move(linkDragImage);
            if (dragImage) {
                m_dragOffset = dragImage.dragOffsetForLink();
                dragLoc = IntPoint(dragOrigin.x() + m_dragOffset.x(), dragOrigin.y() + m_dragOffset.y());
                dragImage.adjustForDeviceScaleFactor(m_page->deviceScaleFactor());
                if (textIndicator && textIndicator->contentImage())
                    dragImageTextIndicator = textIndicator;
#if HAVE(APPKIT_DRAG_LIFT_PLATTER)
                if (isTouchDrag)
                    dragImageTextIndicator = textIndicatorForLink(element);
#endif
            }
        }

        if (mustUseLegacyDragClient) {
            doSystemDrag(WTF::move(dragImage), WTF::move(dragImageTextIndicator), WTF::move(dragImageVisiblePath), dragLoc, dragOrigin, src, state, { }, rootFrameID);
            return true;
        }

        DragItem dragItem;
        dragItem.imageAnchorPoint = dragImage ? dragImage.anchorPointForLink() : FloatPoint();
        dragItem.image = WTF::move(dragImage);
        dragItem.textIndicator = WTF::move(dragImageTextIndicator);
        dragItem.data = WTF::move(pasteboardWriterData);
        dragItem.containsSelection = true;

        beginDrag(WTF::move(dragItem), src, dragOrigin, mouseDraggedPoint, dataTransfer, DragSourceAction::Selection);

        return true;
    }

#if ENABLE(ATTACHMENT_ELEMENT)
    if (auto* attachment = dynamicDowncast<HTMLAttachmentElement>(element); attachment && m_dragSourceAction.contains(DragSourceAction::Attachment)) {
        protect(src.editor())->setIgnoreSelectionChanges(true);
        auto previousSelection = src.selection().selection();
        selectElement(element);

        auto restoreSelectionChanges = WTF::makeScopeExit([editor = protect(src.editor()), selection = protect(src.selection()), &element, &previousSelection] {
            if (!element.isContentRichlyEditable())
                selection->setSelection(previousSelection);
            editor->setIgnoreSelectionChanges(false);
        });

        // We create the drag image first, because clients can run script that mutates the DOM (and changes the selection).
        if (!dragImage) {
            CheckedPtr attachmentRenderer = dynamicDowncast<RenderAttachment>(attachment->renderer());
            if (attachmentRenderer)
                attachmentRenderer->setShouldDrawBorder(false);
            auto [selectionDragImage, textIndicator] = dragImageAndTextIndicatorForSelection(src);
            dragImage = WTF::move(selectionDragImage);
            dragImage.dissolveToFraction(DragImageAlpha);
            if (attachmentRenderer)
                attachmentRenderer->setShouldDrawBorder(true);
            if (textIndicator && textIndicator->contentImage())
                dragImageTextIndicator = textIndicator;
            dragLoc = dragLocForSelectionDrag(src);
            m_dragOffset = IntPoint { dragOrigin - dragLoc };
        }

        if (!dragImage)
            return false;

        PromisedAttachmentInfo promisedAttachment;
        if (hasData == HasNonDefaultPasteboardData::No) {
            Ref editor = src.editor();
            promisedAttachment = editor->promisedAttachmentInfo(*attachment);
#if PLATFORM(COCOA)
            if (!promisedAttachment && editor->client()) {
                // Otherwise, if no file URL is specified, call out to the injected bundle to populate the pasteboard with data.
                editor->willWriteSelectionToPasteboard(src.selection().selection().toNormalizedRange());
                editor->writeSelectionToPasteboard(dataTransfer.pasteboard());
                editor->didWriteSelectionToPasteboard();
            }
#endif
        }
        
        client().willPerformDragSourceAction(DragSourceAction::Attachment, dragOrigin, dataTransfer);
        
        doSystemDrag(WTF::move(dragImage), WTF::move(dragImageTextIndicator), WTF::move(dragImageVisiblePath), dragLoc, dragOrigin, src, state, WTF::move(promisedAttachment), rootFrameID);
        return true;
    }
#endif

    if (auto* input = dynamicDowncast<HTMLInputElement>(state.source); input
        && m_dragSourceAction.contains(DragSourceAction::Color)
        && input->isColorControl()) {
        auto color = input->valueAsColor();

        Path visiblePath;
        dragImage = DragImage::createForColor(color, input->boundsInRootViewSpace(), input->document().page()->pageScaleFactor(), visiblePath);
        dragImageVisiblePath = visiblePath;
        dataTransfer.pasteboard().write(color);
        dragImageOffset = IntPoint { dragImage.size() };
        dragLoc = dragLocForDHTMLDrag(mouseDraggedPoint, dragOrigin, dragImageOffset, false);

        client().willPerformDragSourceAction(DragSourceAction::Color, dragOrigin, dataTransfer);
        doSystemDrag(WTF::move(dragImage), WTF::move(dragImageTextIndicator), WTF::move(dragImageVisiblePath), dragLoc, dragOrigin, src, state, { }, rootFrameID);
        return true;
    }

#if ENABLE(MODEL_ELEMENT) && !ENABLE(GPU_PROCESS_MODEL)
    if (auto* modelElement = dynamicDowncast<HTMLModelElement>(state.source); modelElement && m_dragSourceAction.contains(DragSourceAction::Model)) {
        dragImage = dragImageForNode(src, *modelElement);

        PasteboardImage pasteboardImage;
#if PLATFORM(IOS_FAMILY)
        pasteboardImage.suggestedName = modelElement->model()->filename();
#endif
        pasteboardImage.resourceMIMEType = modelElement->model()->mimeType();
        pasteboardImage.resourceData = modelElement->model()->data();
        dataTransfer.pasteboard().write(WTF::move(pasteboardImage));

        dragImageOffset = IntPoint { dragImage.size() };
        dragLoc = dragLocForDHTMLDrag(mouseDraggedPoint, dragOrigin, dragImageOffset, false);

        client().willPerformDragSourceAction(DragSourceAction::Model, dragOrigin, dataTransfer);
        doSystemDrag(WTF::move(dragImage), WTF::move(dragImageTextIndicator), WTF::move(dragImageVisiblePath), dragLoc, dragOrigin, src, state, { }, rootFrameID);
        return true;
    }
#endif

    if (state.type == DragSourceAction::DHTML && dragImage) {
        ASSERT(m_dragSourceAction.contains(DragSourceAction::DHTML));
        client().willPerformDragSourceAction(DragSourceAction::DHTML, dragOrigin, dataTransfer);
        doSystemDrag(WTF::move(dragImage), WTF::move(dragImageTextIndicator), WTF::move(dragImageVisiblePath), dragLoc, dragOrigin, src, state, { }, rootFrameID);
        return true;
    }

    return false;
}

DragImage DragController::createDragImageForElementImage(RenderImage& renderImage, const IntRect& layoutRect, Page& page, float deviceScaleFactor)
{
    if (layoutRect.isEmpty() || shouldUseFileIconForDragImage(renderImage))
        return { };

    RefPtr nativeImage = renderImage.createNativeImageAsPainted(deviceScaleFactor, maxDragImageSize());
    if (!nativeImage)
        return { };

    return DragImage::create(*nativeImage, &page.chrome(), 1);
}

void DragController::doImageDrag(RenderImage& renderImage, CachedImage& cachedImage, const IntPoint& dragOrigin, const IntRect& layoutRect, LocalFrame& frame, IntPoint& dragImageOffset, const DragState& state, PromisedAttachmentInfo&& attachmentInfo, bool isTouchDrag)
{
    IntPoint mouseDownPoint = dragOrigin;
    IntPoint scaledOrigin;
    DragImage dragImage;

    auto deviceScaleFactor = m_page->deviceScaleFactor();

    if ((dragImage = createDragImageForElementImage(renderImage, layoutRect, protect(m_page), deviceScaleFactor))) {
        dragImage.fitToMaxSize(layoutRect.size(), maxDragImageSize());
        auto fittedSize = dragImage.size();

        dragImage.adjustForDeviceScaleFactor(deviceScaleFactor);
        if (!isTouchDrag)
            dragImage.dissolveToFraction(DragImageAlpha);

        // Properly orient the drag image and orient it differently if it's smaller than the original.
        float scale = fittedSize.width() / (float)layoutRect.width();
        float dx = scale * (layoutRect.x() - mouseDownPoint.x());
        float originY = layoutRect.y();
#if PLATFORM(COCOA)
        // Compensate for accursed flipped coordinates in Cocoa.
        originY += layoutRect.height();
#endif
        float dy = scale * (originY - mouseDownPoint.y());
        scaledOrigin = IntPoint((int)(dx + 0.5), (int)(dy + 0.5));
    } else if ((dragImage = DragImage::createIconForCachedImageFilename(cachedImage.response().suggestedFilename()))) {
        dragImage.adjustForDeviceScaleFactor(deviceScaleFactor);
        scaledOrigin = IntPoint(DragIconRightInset - dragImage.size().width(), DragIconBottomInset);
    }

    if (!dragImage)
        return;

    dragImageOffset = mouseDownPoint + scaledOrigin;
    doSystemDrag(WTF::move(dragImage), nullptr, std::nullopt, dragImageOffset, dragOrigin, frame, state, WTF::move(attachmentInfo), frame.rootFrame().frameID());
}

void DragController::beginDrag(DragItem dragItem, LocalFrame& frame, const IntPoint& mouseDownPoint, const IntPoint& mouseDraggedPoint, DataTransfer& dataTransfer, DragSourceAction dragSourceAction)
{
    ASSERT(!client().useLegacyDragClient());

    m_didInitiateDrag = true;
    m_dragInitiator = frame.document();

    // Protect this frame and view, as a load may occur mid drag and attempt to unload this frame
    Ref protectedLocalMainFrame(m_page->mainFrame());
    RefPtr frameView = frame.view();
    RefPtr mainFrameView = protectedLocalMainFrame->virtualView();

    auto mouseDownPointInRootViewCoordinates = mainFrameView->rootViewToContents(frameView->contentsToRootView(mouseDownPoint));
    auto mouseDraggedPointInRootViewCoordinates = mainFrameView->rootViewToContents(frameView->contentsToRootView(mouseDraggedPoint));

    client().beginDrag(WTF::move(dragItem), frame, mouseDownPointInRootViewCoordinates, mouseDraggedPointInRootViewCoordinates, dataTransfer, dragSourceAction);
}

NODELETE static Element* containingLinkElement(Element& element)
{
    for (auto& currentElement : lineageOfType<Element>(element)) {
        if (currentElement.isLink())
            return &currentElement;
    }
    return nullptr;
}

void DragController::doSystemDrag(DragImage image, RefPtr<TextIndicator>&& textIndicator, std::optional<Path>&& visiblePath, const IntPoint& dragLoc, const IntPoint& eventPos, LocalFrame& frame, const DragState& state, PromisedAttachmentInfo&& promisedAttachmentInfo, const std::optional<FrameIdentifier>& rootFrameID)
{
    m_didInitiateDrag = true;
    m_dragInitiator = frame.document();
    // Protect this frame and view, as a load may occur mid drag and attempt to unload this frame
    Ref mainFrame = m_page->mainFrame();
    RefPtr frameView = frame.view();
    RefPtr mainFrameView = mainFrame->virtualView();

    DragItem item;
    item.image = WTF::move(image);
    item.textIndicator = WTF::move(textIndicator);
    item.visiblePath = WTF::move(visiblePath);
    ASSERT(state.type.hasExactlyOneBitSet());
    item.sourceAction = state.type.toSingleValue();
    item.promisedAttachmentInfo = WTF::move(promisedAttachmentInfo);
    item.containsSelection = protect(frame.selection())->contains(eventPos);
    item.rootFrameID = rootFrameID;

    auto eventPositionInMainFrameViewCoordinates = roundedIntPoint(frameView->contentsToMainFrameView(FloatPoint { eventPos }));
    auto dragLocationInMainFrameViewCoordinates = roundedIntPoint(frameView->contentsToMainFrameView(FloatPoint { dragLoc }));
    item.eventPositionInContentCoordinates = mainFrameView->rootViewToContents(eventPositionInMainFrameViewCoordinates);
    item.eventPositionInMainFrameViewCoordinates = eventPositionInMainFrameViewCoordinates;
    item.dragLocationInContentCoordinates = mainFrameView->rootViewToContents(dragLocationInMainFrameViewCoordinates);
    item.dragLocationInWindowCoordinates = mainFrameView->contentsToWindow(item.dragLocationInContentCoordinates);

    std::optional<NodeIdentifier> nodeID;
    if (auto* element = state.source.get()) {
        auto* dataTransferImageElement = WTF::getPtr(state.dataTransfer->dragImageElement());
        if (state.type == DragSourceAction::DHTML) {
            // If the drag image has been customized, fall back to positioning the preview relative to the drag event location.
            IntSize dragPreviewSize;
            if (dataTransferImageElement)
                dragPreviewSize = dataTransferImageElement->boundsInRootViewSpace().size();
            else {
                dragPreviewSize = item.image.size();
                if (auto* page = frame.page())
                    dragPreviewSize.scale(1 / page->deviceScaleFactor());
            }
            item.dragPreviewFrameInMainFrameViewCoordinates = { dragLocationInMainFrameViewCoordinates, WTF::move(dragPreviewSize) };
        } else {
            // We can position the preview using the bounds of the drag source element.
            item.dragPreviewFrameInMainFrameViewCoordinates = element->boundsInMainFrameViewSpace();
        }

        if (auto* link = containingLinkElement(*element)) {
            auto titleAttribute = link->attributeWithoutSynchronization(HTMLNames::titleAttr);
            item.title = titleAttribute.isEmpty() ? link->innerText() : titleAttribute.string();
            item.url = frame.document()->encodingParseURL(link->getAttribute(HTMLNames::hrefAttr));
        }

#if ENABLE(MODEL_ELEMENT_STAGE_MODE_INTERACTION)
        if (auto* modelElement = dynamicDowncast<HTMLModelElement>(state.source); modelElement && m_dragSourceAction.contains(DragSourceAction::Model))
            item.modelLayerID = modelElement->layerID();
#endif
        nodeID = element->nodeIdentifier();
    }
    client().startDrag(WTF::move(item), *state.dataTransfer, frame, nodeID);

    // DragClient::startDrag can cause our Page to dispear, deallocating |this|.
    if (!mainFrame->page())
        return;

    cleanupAfterSystemDrag();
}

void DragController::removeAllDroppedImagePlaceholders()
{
    m_droppedImagePlaceholderRange = std::nullopt;
    for (auto& weakPlaceholder : std::exchange(m_droppedImagePlaceholders, { })) {
        if (auto* placeholder = weakPlaceholder.get(); placeholder && placeholder->isConnected())
            placeholder->remove();
    }
}

Vector<GCPersistent<HTMLImageElement>> DragController::droppedImagePlaceholders() const
{
    Vector<GCPersistent<HTMLImageElement>> placeholders;
    for (auto& weakPlaceholder : m_droppedImagePlaceholders) {
        if (auto* placeholder = weakPlaceholder.get())
            placeholders.append(placeholder);
    }
    return placeholders;
}

bool DragController::tryToUpdateDroppedImagePlaceholders(const DragData& dragData)
{
    ASSERT(!m_droppedImagePlaceholders.isEmpty());
    ASSERT(m_droppedImagePlaceholderRange);

    GCRootedVector<HTMLImageElement*> placeholders;
    for (auto& weakPlaceholder : m_droppedImagePlaceholders) {
        if (auto* placeholder = weakPlaceholder.get())
            placeholders.append(placeholder);
    }
    if (placeholders.size() != m_droppedImagePlaceholders.size())
        return false;

    auto& document = placeholders[0]->document();
    RefPtr frame = document.frame();
    if (!frame)
        return false;

    WebContentReader reader(*frame, *m_droppedImagePlaceholderRange, true);
    auto pasteboard = Pasteboard::create(dragData);
    pasteboard->read(reader);

    auto* fragment = reader.fragment();
    if (!fragment)
        return false;

    GCRootedVector<HTMLImageElement*> imageElements;
    for (auto& imageElement : descendantsOfType<HTMLImageElement>(*fragment))
        imageElements.append(&imageElement);

    if (imageElements.size() != m_droppedImagePlaceholders.size()) {
        ASSERT_NOT_REACHED();
        return false;
    }

    for (size_t i = 0; i < imageElements.size(); ++i) {
        auto* imageElement = imageElements[i];
        auto& placeholder = *placeholders[i];
        placeholder.setAttributeWithoutSynchronization(HTMLNames::srcAttr, imageElement->attributeWithoutSynchronization(HTMLNames::srcAttr));
#if ENABLE(ATTACHMENT_ELEMENT)
        if (auto* attachment = imageElement->attachmentElement())
            placeholder.setAttachmentElement(*attachment);
#endif
    }
    return true;
}

void DragController::insertDroppedImagePlaceholdersAtCaret(const Vector<IntSize>& imageSizes)
{
    auto& caretController = m_page->dragCaretController();
    if (!caretController.isContentRichlyEditable())
        return;

    auto dropCaret = caretController.caretPosition();
    if (dropCaret.isNull())
        return;

    auto* document = dropCaret.deepEquivalent().document();
    if (!document)
        return;

    RefPtr frame = document->frame();
    if (!frame)
        return;

    IgnoreSelectionChangeForScope selectionChange { *frame };

    auto& fragment = DocumentFragment::create(*document);
    for (auto& size : borrow(imageSizes)) {
        ASSERT(!size.isEmpty());
        auto& image = HTMLImageElement::create(*document);
        image.setAttributeWithoutSynchronization(HTMLNames::widthAttr, AtomString::number(size.width()));
        image.setAttributeWithoutSynchronization(HTMLNames::heightAttr, AtomString::number(size.height()));
        image.setInlineStyleProperty(CSSPropertyID::MaxWidth, 100, CSSUnitType::Percentage);
        image.setInlineStyleProperty(CSSPropertyID::BackgroundColor, serializationForCSS(Color { Color::black.colorWithAlphaByte(13) }));
        image.setIsDroppedImagePlaceholder();
        fragment.appendChild(image);
    }

    protect(frame->selection())->setSelection(dropCaret);

    Ref command = ReplaceSelectionCommand::create(*document, &fragment, { ReplaceSelectionCommand::PreventNesting, ReplaceSelectionCommand::SmartReplace }, EditAction::InsertFromDrop);
    command->apply();

    auto insertedContentRange = command->insertedContentRange();
    if (!insertedContentRange) {
        ASSERT_NOT_REACHED();
        return;
    }

    auto* container = dynamicDowncast<ContainerNode>(commonInclusiveAncestor<ComposedTree>(*insertedContentRange));
    if (!container) {
        ASSERT_NOT_REACHED();
        return;
    }

    GCRootedVector<HTMLImageElement*> placeholders;
    for (auto& placeholder : descendantsOfType<HTMLImageElement>(*container)) {
        if (intersects<ComposedTree>(*insertedContentRange, placeholder))
            placeholders.append(&placeholder);
    }

    if (placeholders.size() != imageSizes.size()) {
        ASSERT_NOT_REACHED();
        return;
    }

    for (size_t i = 0; i < placeholders.size(); ++i) {
        auto* placeholder = placeholders[i];
        auto imageSize = imageSizes[i];
        double clientWidth = placeholder->clientWidth();
        double heightRespectingAspectRatio = (imageSize.height() * clientWidth) / imageSize.width();
        placeholder->setAttributeWithoutSynchronization(HTMLNames::heightAttr, AtomString::number(heightRespectingAspectRatio));
    }

    document->updateLayout();

    m_droppedImagePlaceholders = WTF::map(placeholders, [](auto* placeholder) {
        return GCWeak<HTMLImageElement, WeakPtrImplWithEventTargetData> { *placeholder };
    });
    m_droppedImagePlaceholderRange = WTF::move(insertedContentRange);

    protect(frame->selection())->clear();
    caretController.setCaretPosition(makeDeprecatedLegacyPosition(m_droppedImagePlaceholderRange->start));
}

void DragController::finalizeDroppedImagePlaceholder(HTMLImageElement& placeholder, CompletionHandler<void()>&& completion)
{
    placeholder.document().queueTask(TaskSource::InternalAsyncTask, [completion = WTF::move(completion), placeholder = GCPersistent { placeholder }] mutable {
        if (placeholder->isDroppedImagePlaceholder()) {
            placeholder->removeAttribute(HTMLNames::heightAttr);
            placeholder->removeInlineStyleProperty(CSSPropertyID::BackgroundColor);
        }
        completion();
    });
}

// Manual drag caret manipulation
void DragController::placeDragCaret(const IntPoint& windowPoint)
{
    RefPtr localMainFrame = m_page->localMainFrame();
    if (!localMainFrame)
        return;
    mouseMovedIntoDocument(localMainFrame->documentAtPoint(windowPoint));
    auto* documentUnderMouse = m_documentUnderMouse.get();
    if (!documentUnderMouse)
        return;
    RefPtr frame = documentUnderMouse->frame();
    RefPtr frameView = frame->view();
    if (!frameView)
        return;
    IntPoint framePoint = frameView->windowToContents(windowPoint);

    m_page->dragCaretController().setCaretPosition(frame->visiblePositionForPoint(framePoint));
}

bool DragController::shouldUseFileIconForDragImage(const RenderImage& renderImage)
{
#if PLATFORM(IOS_FAMILY)
    UNUSED_PARAM(renderImage);
    return false;
#else
    return renderImage.concreteObjectSizeForDragImageOriginalSizeComparison().size().area() > MaxOriginalImageArea;
#endif
}

#endif // ENABLE(DRAG_SUPPORT)

struct ScopedNodeDragEnabler {
    WTF_FORBID_HEAP_ALLOCATION;
public:
    ScopedNodeDragEnabler(LocalFrame& frame, Node& node)
        : element(dynamicDowncast<Element>(node))
    {
        if (element)
            element->setBeingDragged(true);
        frame.document()->updateLayout();
    }

    ~ScopedNodeDragEnabler()
    {
        if (element)
            element->setBeingDragged(false);
    }

    Element* element;
};

struct ScopedFrameSelectionState {
    ScopedFrameSelectionState(LocalFrame& frame)
        : frame(frame)
    {
        if (CheckedPtr renderView = frame.contentRenderer())
            selection = renderView->selection().get();
    }

    ~ScopedFrameSelectionState()
    {
        if (CheckedPtr renderView = frame->contentRenderer()) {
            ASSERT(selection);
            renderView->selection().set(selection.value(), RenderSelection::RepaintMode::Nothing);
        }
    }

    const WeakRef<LocalFrame> frame;
    std::optional<RenderRange> selection;
};

static DragImage createDragImageFromSnapshot(RefPtr<ImageBuffer> snapshot, Node* node)
{
    if (!snapshot)
        return { };

    if (node && !is<RenderElement>(node->renderer()))
        return { };

    RefPtr image = ImageBuffer::sinkIntoNativeImage(WTF::move(snapshot));
    if (!image)
        return { };
    return DragImage::create(*image);
}

DragImage DragController::dragImageForImage(LocalFrame& frame, Node& node, IntRect& imageRect, IntRect& elementRect)
{
    ScopedNodeDragEnabler enableDrag(frame, node);

    if (!node.renderer())
        return { };

    SnapshotOptions options { { SnapshotFlags::DraggableElement }, PixelFormat::BGRA8, ColorSpace::SRGB() };

    RefPtr snapshot = snapshotNode(frame, node, WTF::move(options), &imageRect, &elementRect);
    if (imageRect.isEmpty())
        return { };

    return createDragImageFromSnapshot(WTF::move(snapshot), &node);
}

DragImage DragController::dragImageForNode(LocalFrame& frame, Node& node)
{
    ScopedNodeDragEnabler enableDrag(frame, node);

    SnapshotOptions options { { SnapshotFlags::DraggableElement }, PixelFormat::BGRA8, ColorSpace::SRGB() };

    return createDragImageFromSnapshot(snapshotNode(frame, node, WTF::move(options)), &node);
}

#if !PLATFORM(IOS_FAMILY)

DragImage DragController::dragImageForRange(LocalFrame& frame, const SimpleRange& range, bool forceBlackText)
{
    frame.document()->updateLayout();
    CheckedPtr view = frame.contentRenderer();
    if (!view)
        return { };

    // To snapshot the range, temporarily select it and take selection snapshot.
    Position start = makeDeprecatedLegacyPosition(range.start);
    Position candidate = start.downstream();
    if (candidate.deprecatedNode() && candidate.deprecatedNode()->renderer())
        start = candidate;

    Position end = makeDeprecatedLegacyPosition(range.end);
    candidate = end.upstream();
    if (candidate.deprecatedNode() && candidate.deprecatedNode()->renderer())
        end = candidate;

    if (start.isNull() || end.isNull() || start == end)
        return { };

    const ScopedFrameSelectionState selectionState(frame);

    CheckedPtr startRenderer = start.deprecatedNode()->renderer();
    CheckedPtr endRenderer = end.deprecatedNode()->renderer();
    if (!startRenderer || !endRenderer)
        return { };

    SnapshotOptions options { { SnapshotFlags::PaintSelectionOnly }, PixelFormat::BGRA8, ColorSpace::SRGB() };
    if (forceBlackText)
        options.flags.add(SnapshotFlags::ForceBlackText);

    int startOffset = start.deprecatedEditingOffset();
    int endOffset = end.deprecatedEditingOffset();
    ASSERT(startOffset >= 0 && endOffset >= 0);
    view->selection().set({ startRenderer, endRenderer, static_cast<unsigned>(startOffset), static_cast<unsigned>(endOffset) }, RenderSelection::RepaintMode::Nothing);
    // We capture using snapshotFrameRect() because we fake up the selection using
    // FrameView but snapshotSelection() uses the selection from the Frame itself.
    return createDragImageFromSnapshot(snapshotFrameRect(frame, view->selection().boundsClippedToVisibleContent(), WTF::move(options)), nullptr);
}

#endif

#if PLATFORM(IOS_FAMILY) && !ENABLE(DRAG_SUPPORT)

DragImage DragController::dragImageForRange(LocalFrame&, const SimpleRange&, bool)
{
    return { };
}

#endif

#if !PLATFORM(IOS_FAMILY) || !ENABLE(DRAG_SUPPORT)

std::pair<DragImage, RefPtr<TextIndicator>> DragController::dragImageAndTextIndicatorForSelection(LocalFrame& frame, bool forceBlackText)
{
    SnapshotOptions options { { }, PixelFormat::BGRA8, ColorSpace::SRGB() };
    if (forceBlackText)
        options.flags.add(SnapshotFlags::ForceBlackText);
    return { createDragImageFromSnapshot(snapshotSelection(frame, WTF::move(options)), nullptr), nullptr };
}

#endif

#if !PLATFORM(COCOA) && !(PLATFORM(WIN) && USE(CAIRO))

std::pair<DragImage, RefPtr<TextIndicator>> DragController::dragImageAndTextIndicatorForLink(Element&, URL&, const String&, float)
{
    return { };
}

#endif

} // namespace WebCore
