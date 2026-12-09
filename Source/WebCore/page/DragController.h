/*
 * Copyright (C) 2007-2020 Apple Inc. All rights reserved.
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

#pragma once

#include <WebCore/Document.h>
#include <WebCore/DragActions.h>
#include <WebCore/DragImage.h>
#include <WebCore/GCWeak.h>
#include <WebCore/IntPoint.h>
#include <WebCore/IntRect.h>
#include <WebCore/SimpleRange.h>
#include <wtf/CompletionHandler.h>
#include <wtf/Platform.h>
#include <wtf/TZoneMalloc.h>
#include <wtf/URL.h>
#include <wtf/WeakRef.h>

namespace WebCore {

class CachedImage;
class DataTransfer;
class Document;
class DragClient;
class DragData;
class Element;
class FrameSelection;
class HTMLImageElement;
class HTMLInputElement;
class HitTestResult;
class IntRect;
class LocalFrame;
class Page;
class PlatformMouseEvent;
class RenderImage;
class TextIndicator;

struct DragItem;
struct DragState;
struct PromisedAttachmentInfo;
struct RemoteUserInputEventData;

enum class DragEventHandled : bool;
using DragEventTargetData = Variant<DragEventHandled, RemoteUserInputEventData>;

class DragController : public CanMakeSingleThreadWeakPtr<DragController> {
    WTF_MAKE_TZONE_ALLOCATED(DragController);
    WTF_MAKE_NONCOPYABLE(DragController);
public:
    DragController(Page&, std::unique_ptr<DragClient>&&);
    ~DragController();

    NODELETE static DragOperation platformGenericDragOperation();

    WEBCORE_EXPORT Variant<std::optional<DragOperation>, RemoteUserInputEventData> dragEnteredOrUpdated(LocalFrame&, DragData&&);
    WEBCORE_EXPORT void dragExited(LocalFrame&, DragData&&);
    WEBCORE_EXPORT DragEventTargetData performDragOperation(DragData&&, LocalFrame&);
    WEBCORE_EXPORT void dragCancelled();

    bool mouseIsOverFileInput() const { return !!m_fileInputElementUnderMouse; }
    unsigned numberOfItemsToBeAccepted() const { return m_numberOfItemsToBeAccepted; }

    // FIXME: It should be possible to remove a number of these accessors once all
    // drag logic is in WebCore.
    void setDidInitiateDrag(bool initiated) { m_didInitiateDrag = initiated; }
    bool didInitiateDrag() const { return m_didInitiateDrag; }
    OptionSet<DragOperation> sourceDragOperationMask() const { return m_sourceDragOperationMask; }
    const URL& draggingImageURL() const LIFETIME_BOUND { return m_draggingImageURL; }
    void setDragOffset(const IntPoint& offset) { m_dragOffset = offset; }
    const IntPoint& dragOffset() const LIFETIME_BOUND { return m_dragOffset; }
    OptionSet<DragSourceAction> dragSourceAction() const { return m_dragSourceAction; }
    DragHandlingMethod dragHandlingMethod() const { return m_dragHandlingMethod; }

    Document* documentUnderMouse() const LIFETIME_BOUND { return m_documentUnderMouse.get(); }
    OptionSet<DragDestinationAction> dragDestinationActionMask() const { return m_dragDestinationActionMask; }
    OptionSet<DragSourceAction> delegateDragSourceAction(const IntPoint& rootViewPoint);

    Element* draggableElement(const LocalFrame*, Element* start, const IntPoint&, DragState&) const;
    WEBCORE_EXPORT void dragEnded(MayExtendDragSession = MayExtendDragSession::No);

    WEBCORE_EXPORT void placeDragCaret(const IntPoint&);

    WEBCORE_EXPORT Vector<GCPersistent<HTMLImageElement>> droppedImagePlaceholders() const;
    const std::optional<SimpleRange>& droppedImagePlaceholderRange() const LIFETIME_BOUND { return m_droppedImagePlaceholderRange; }

    WEBCORE_EXPORT void finalizeDroppedImagePlaceholder(HTMLImageElement&, CompletionHandler<void()>&&);
    WEBCORE_EXPORT void insertDroppedImagePlaceholdersAtCaret(const Vector<IntSize>& imageSizes);

    void prepareForDragStart(LocalFrame& sourceFrame, OptionSet<DragSourceAction>, Element& sourceElement, DataTransfer&, const IntPoint& dragOrigin) const;
    bool startDrag(LocalFrame& src, const DragState&, OptionSet<DragOperation>, const PlatformMouseEvent& dragEvent, const IntPoint& dragOrigin, HasNonDefaultPasteboardData, const std::optional<FrameIdentifier>& rootFrameID);

    static DragImage dragImageForImage(LocalFrame&, Node&, IntRect& imageRect, IntRect& elementRect);
    WEBCORE_EXPORT static DragImage dragImageForNode(LocalFrame&, Node&);
    WEBCORE_EXPORT static DragImage dragImageForRange(LocalFrame&, const SimpleRange&, bool forceBlackText = false);
    WEBCORE_EXPORT static std::pair<DragImage, RefPtr<TextIndicator>> dragImageAndTextIndicatorForSelection(LocalFrame&, bool forceBlackText = false);
    static std::pair<DragImage, RefPtr<TextIndicator>> dragImageAndTextIndicatorForLink(Element&, URL&, const String& label, float deviceScaleFactor);

    NODELETE static const IntSize& maxDragImageSize();
    static const int MaxOriginalImageArea;
    static const int DragIconRightInset;
    static const int DragIconBottomInset;
    static const float DragImageAlpha;

private:
    void updateSupportedTypeIdentifiersForDragHandlingMethod(DragHandlingMethod, const DragData&) const;
    bool dispatchTextInputEventFor(LocalFrame*, const DragData&);
    bool canProcessDrag(LocalFrame&, const DragData&);
    bool concludeEditDrag(const DragData&);
    std::optional<DragOperation> operationForLoad(const DragData&);
    DragHandlingMethod tryDocumentDrag(LocalFrame&, const DragData&, OptionSet<DragDestinationAction>, std::optional<DragOperation>&);
    bool tryDHTMLDrag(LocalFrame&, const DragData&, std::optional<DragOperation>&);
    std::optional<DragOperation> dragOperation(const DragData&);
    void clearDragCaret();
    bool dragIsMove(FrameSelection&, const DragData&);
    NODELETE bool isCopyKeyDown(const DragData&);

    void mouseMovedIntoDocument(Document*);
    void disallowFileAccessIfNeeded(DragData&);

    std::optional<HitTestResult> hitTestResultForDragStart(LocalFrame&, Element&, const IntPoint&) const;

    static bool shouldUseFileIconForDragImage(const RenderImage&);
    static DragImage createDragImageForElementImage(RenderImage&, const IntRect& layoutRect, Page&, float deviceScaleFactor);
#if PLATFORM(COCOA)
    static RefPtr<TextIndicator> textIndicatorForLink(Element&);
#endif
#if HAVE(APPKIT_DRAG_LIFT_PLATTER)
    static RefPtr<TextIndicator> textIndicatorForLiftedSelection(LocalFrame&);
#endif
    void doImageDrag(RenderImage&, CachedImage&, const IntPoint&, const IntRect&, LocalFrame&, IntPoint&, const DragState&, PromisedAttachmentInfo&&, bool isTouchDrag);
    void doSystemDrag(DragImage, RefPtr<TextIndicator>&&, std::optional<Path>&& visiblePath, const IntPoint&, const IntPoint&, LocalFrame&, const DragState&, PromisedAttachmentInfo&&, const std::optional<FrameIdentifier>&);
    void beginDrag(DragItem, LocalFrame&, const IntPoint& mouseDownPoint, const IntPoint& mouseDraggedPoint, DataTransfer&, DragSourceAction);

    bool canLoadDataFromDraggingPasteboard() const
    {
#if PLATFORM(IOS_FAMILY)
        return m_isPerformingDrop;
#else
        return true;
#endif
    }

    DragClient& client() const LIFETIME_BOUND { return *m_client; }

    bool tryToUpdateDroppedImagePlaceholders(const DragData&);
    void removeAllDroppedImagePlaceholders();

    void cleanupAfterSystemDrag();
    void declareAndWriteDragImage(DataTransfer&, Element&, const URL&, const String& label);

    WeakRef<Page> m_page;
    const std::unique_ptr<DragClient> m_client;

    GCWeak<Document, WeakPtrImplWithEventTargetData> m_documentUnderMouse; // The document the mouse was last dragged over.
    GCWeak<Document, WeakPtrImplWithEventTargetData> m_dragInitiator; // The Document (if any) that initiated the drag.
    GCWeak<HTMLInputElement, WeakPtrImplWithEventTargetData> m_fileInputElementUnderMouse;
    unsigned m_numberOfItemsToBeAccepted { 0 };
    DragHandlingMethod m_dragHandlingMethod { DragHandlingMethod::None };

    OptionSet<DragDestinationAction> m_dragDestinationActionMask;
    OptionSet<DragSourceAction> m_dragSourceAction;
    bool m_didInitiateDrag { false };
    OptionSet<DragOperation> m_sourceDragOperationMask; // Set in startDrag when a drag starts from a mouse down within WebKit.
    IntPoint m_dragOffset;
    URL m_draggingImageURL;
    bool m_isPerformingDrop { false };
    Vector<GCWeak<HTMLImageElement, WeakPtrImplWithEventTargetData>> m_droppedImagePlaceholders;
    std::optional<SimpleRange> m_droppedImagePlaceholderRange;
};

WEBCORE_EXPORT bool isDraggableLink(const Element&);

} // namespace WebCore
