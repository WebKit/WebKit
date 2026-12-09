/*
 * Copyright (C) 2011 Google Inc. All rights reserved.
 * Copyright (C) 2017 Apple Inc. All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions are
 * met:
 *
 *     * Redistributions of source code must retain the above copyright
 * notice, this list of conditions and the following disclaimer.
 *     * Redistributions in binary form must reproduce the above
 * copyright notice, this list of conditions and the following disclaimer
 * in the documentation and/or other materials provided with the
 * distribution.
 *     * Neither the name of Google Inc. nor the names of its
 * contributors may be used to endorse or promote products derived from
 * this software without specific prior written permission.
 *
 * THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS
 * "AS IS" AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT
 * LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR
 * A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT
 * OWNER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL,
 * SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT
 * LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE,
 * DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY
 * THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
 * OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

#pragma once

#include "DataTransfer.h"
#include "ScriptWrappable.h"
#include <wtf/CheckedRef.h>
#include <wtf/Forward.h>
#include <wtf/Ref.h>
#include <wtf/RefCounted.h>
#include <wtf/WeakPtr.h>

namespace WebCore {

class DataTransferItem;
class Document;
class File;
template<typename> class ExceptionOr;

class DataTransferItemList final : public ScriptWrappable, public CanMakeWeakPtr<DataTransferItemList> {
    WTF_MAKE_NONCOPYABLE(DataTransferItemList);
    WTF_MAKE_TZONE_ALLOCATED(DataTransferItemList);
public:
    DataTransferItemList(Document&, DataTransfer&);
    ~DataTransferItemList();

    // DataTransfer owns DataTransferItemList, and a Ref<DataTransferItemList> keeps (pins) its DataTransfer.
    // The JS wrapper ([GCPartOf=dataTransfer]) does not use these: it traces the DataTransfer instead.
    void ref() const { m_dataTransfer->ref(); }
    void deref() const { m_dataTransfer->deref(); }
    DataTransfer& dataTransfer() { return m_dataTransfer; }
    // DataTransfer::gcClearWeakPointersOfOwnedObjects(): GC end, world stopped.
    void gcClearWeakPointersBecauseDataTransferDied() const { gcClearWeakPtrFactories<CanMakeWeakPtr<DataTransferItemList>>(*this); }
    // DataTransfer is GC allocated, and this list is destroyed when its DataTransfer is swept.
    // Between the GC finding the DataTransfer dead (which clears m_dataTransfer) and the sweep,
    // the list still exists: items reach it through their WeakPtr and must treat it as gone.
    DataTransfer* dataTransferIfAlive() const { return m_dataTransfer.ptrAllowingHashTableEmptyValue(); }

    // DOM API
    unsigned length() const;
    RefPtr<DataTransferItem> item(unsigned index);
    bool isSupportedPropertyIndex(unsigned index);
    ExceptionOr<RefPtr<DataTransferItem>> add(Document&, const String& data, const String& type);
    RefPtr<DataTransferItem> add(Ref<File>&&);
    ExceptionOr<void> remove(unsigned index);
    void clear();

    void didClearStringData(const String& type);
    void didSetStringData(const String& type);
    bool hasItems() const { return m_items.has_value(); }
    const Vector<Ref<DataTransferItem>>& items() const LIFETIME_BOUND
    {
        ASSERT(m_items);
        return *m_items;
    }

private:
    Vector<Ref<DataTransferItem>>& ensureItems() const;
    NODELETE Document* document() const;

    WeakRef<DataTransfer> m_dataTransfer;
    // Not a ContextDestructionObserver: the document's observer set would reach this list (and
    // ref() it) after its DataTransfer died, before the sweep destroys the list.
    WeakPtr<Document, WeakPtrImplWithEventTargetData> m_document;
    mutable std::optional<Vector<Ref<DataTransferItem>>> m_items;
};

} // namespace WebCore
