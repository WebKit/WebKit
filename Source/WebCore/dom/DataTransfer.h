/*
 * Copyright (C) 2001 Peter Kelly (pmk@post.com)
 * Copyright (C) 2001 Tobias Anton (anton@stud.fbi.fh-darmstadt.de)
 * Copyright (C) 2006 Samuel Weinig (sam.weinig@gmail.com)
 * Copyright (C) 2003-2020 Apple Inc. All rights reserved.
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Library General Public
 * License as published by the Free Software Foundation; either
 * version 2 of the License, or (at your option) any later version.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Library General Public License for more details.
 *
 * You should have received a copy of the GNU Library General Public License
 * along with this library; see the file COPYING.LIB.  If not, write to
 * the Free Software Foundation, Inc., 51 Franklin Street, Fifth Floor,
 * Boston, MA 02110-1301, USA.
 *
 */

#pragma once

#include <WebCore/CachedResourceHandle.h>
#include <WebCore/DragActions.h>
#include <WebCore/DragImage.h>
#include <WebCore/GCAllocation.h>
#include <WebCore/GCMember.h>
#include <WebCore/GCObject.h>
#include <WebCore/ImageRenditionOptions.h>
#include <wtf/CheckedRef.h>
#include <wtf/text/WTFString.h>

namespace WebCore {

class CachedImage;
class DataTransferItemList;
class Document;
class DragData;
class DragImageLoader;
class Element;
class FileList;
class File;
class Pasteboard;
class ScriptExecutionContext;
enum class WebContentReadingPolicy : bool;

class DataTransfer final : public GCObjectAndCanMakeWeakPtr<DataTransfer> {
    WEBCORE_MAKE_GC_ALLOCATED(DataTransfer);
public:
    using GCRootType = DataTransfer;

    // https://html.spec.whatwg.org/multipage/dnd.html#drag-data-store-mode
    enum class StoreMode { Invalid, ReadWrite, Readonly, Protected };

    static DataTransfer& create();
    static DataTransfer& createForCopyAndPaste(const Document&, StoreMode, std::unique_ptr<Pasteboard>&&);
    static DataTransfer& createForInputEvent(const String& plainText, const String& htmlText);

    WEBCORE_EXPORT ~DataTransfer();

    template<typename Visitor> void visitGCMembers(Visitor&) const;
    void gcClearWeakPointersOfOwnedObjects() const;

    String dropEffect() const;
    void setDropEffect(const String&);

    NODELETE String effectAllowed() const;
    void setEffectAllowed(const String&);

    DataTransferItemList& items(Document&);
    Vector<String> types(Document&) const;
    Vector<String> typesForItemList(Document&) const;

    FileList& files(Document*) const;
    FileList& files(Document&) const;

    void clearData(const String& type = String());

    String getData(Document&, const String& type) const;
    String getDataForItem(Document&, const String& type) const;

    void setData(Document&, const String& type, const String& data);
    void setDataFromItemList(Document&, const String& type, const String& data);

    void setDragImage(Element&, int x, int y);

    void makeInvalidForSecurity() { m_storeMode = StoreMode::Invalid; }

    NODELETE bool canReadTypes() const;
    NODELETE bool canReadData() const;
    NODELETE bool canWriteData() const;

    bool hasFileOfType(const String&);
    bool hasStringOfType(Document&, const String&);

    Pasteboard& pasteboard() LIFETIME_BOUND { return *m_pasteboard; }
    void commitToPasteboard(Pasteboard&);

#if ENABLE(DRAG_SUPPORT)
    static DataTransfer& createForDrag(const Document&);
    static DataTransfer& createForDragStartEvent(const Document&);
    static DataTransfer& createForDrop(const Document&, std::unique_ptr<Pasteboard>&&, OptionSet<DragOperation>, bool draggingFiles);
    static DataTransfer& createForUpdatingDropTarget(const Document&, std::unique_ptr<Pasteboard>&&, OptionSet<DragOperation>, bool draggingFiles);

    bool dropEffectIsUninitialized() const { return m_dropEffect == "uninitialized"_s; }

    OptionSet<DragOperation> sourceOperationMask() const;
    OptionSet<DragOperation> destinationOperationMask() const;
    void setSourceOperationMask(OptionSet<DragOperation>);
    void setDestinationOperationMask(OptionSet<DragOperation>);

    void setDragHasStarted() { m_shouldUpdateDragImage = true; }
    std::pair<DragImage, IntPoint> createDragImage(const Document*) const;
    void updateDragImage(const Document*);
    NODELETE Element* dragImageElement() const;

    void moveDragState(DataTransfer&);
    NODELETE bool hasDragImage() const;

    IntPoint dragLocation() const { return m_dragLocation; }
#endif

    void didAddFileToItemList();
    void updateFileList(ScriptExecutionContext*);

private:
    enum class Type { CopyAndPaste, DragAndDropData, DragAndDropFiles, InputEvent };
    DataTransfer(StoreMode, std::unique_ptr<Pasteboard>, Type = Type::CopyAndPaste, String&& effectAllowed = "uninitialized"_s);

    NODELETE bool allowsFileAccess() const;

#if ENABLE(DRAG_SUPPORT)
    bool forDrag() const { return m_type == Type::DragAndDropData || m_type == Type::DragAndDropFiles; }
    bool forFileDrag() const { return m_type == Type::DragAndDropFiles; }
#else
    bool forDrag() const { return false; }
    bool forFileDrag() const { return false; }
#endif

    String readStringFromPasteboard(Document&, const String& lowercaseType, WebContentReadingPolicy) const;
    bool shouldSuppressGetAndSetDataToAvoidExposingFilePaths() const;

    enum class AddFilesType : bool { No, Yes };
    Vector<String> types(Document&, AddFilesType) const;
    Vector<Ref<File>> filesFromPasteboardAndItemList(ScriptExecutionContext*) const;

    StoreMode m_storeMode;
    String m_originIdentifier;
    const std::unique_ptr<Pasteboard> m_pasteboard;
    const std::unique_ptr<DataTransferItemList> m_itemList;

    mutable RefPtr<FileList> m_fileList;

#if ENABLE(DRAG_SUPPORT)
    String m_dropEffect;
    String m_effectAllowed;
    CachedResourceHandle<CachedImage> m_dragImage;
    float m_dragImageDensity { 1 };
    ImageRenditionOptions m_dragImageRendition;
    GCMember<Element> m_dragImageElement;
    RefPtr<DragImageLoader> m_dragImageLoader;
    IntPoint m_dragLocation;
    Type m_type;
    bool m_shouldUpdateDragImage;
#endif
};

template<typename Visitor>
void DataTransfer::visitGCMembers(Visitor& visitor) const
{
#if ENABLE(DRAG_SUPPORT)
    m_dragImageElement.visit(visitor, *this);
#else
    UNUSED_PARAM(visitor);
#endif
}

} // namespace WebCore
