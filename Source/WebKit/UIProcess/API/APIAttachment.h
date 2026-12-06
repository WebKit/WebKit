/*
 * Copyright (C) 2017 Apple Inc. All rights reserved.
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
 * THIS SOFTWARE IS PROVIDED BY APPLE INC. AND ITS CONTRIBUTORS ``AS IS''
 * AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO,
 * THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR
 * PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL APPLE INC. OR ITS CONTRIBUTORS
 * BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR
 * CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF
 * SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
 * INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN
 * CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE)
 * ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF
 * THE POSSIBILITY OF SUCH DAMAGE.
 */

#pragma once

#include <wtf/Platform.h>

#if ENABLE(ATTACHMENT_ELEMENT)

#include "APIObject.h"
#include "WKBase.h"
#include <WebCore/AttachmentAssociatedElement.h>
#include <wtf/Function.h>
#include <wtf/Lock.h>
#include <wtf/RefPtr.h>
#include <wtf/WeakPtr.h>
#include <wtf/text/WTFString.h>

OBJC_CLASS NSData;
OBJC_CLASS NSFileWrapper;
OBJC_CLASS NSString;

namespace WebCore {
enum class AttachmentAssociatedElementType : uint8_t;

class SharedBuffer;
class FragmentedSharedBuffer;
}

namespace WebKit {
class WebPageProxy;
class WebProcessProxy;
}

namespace API {

class Attachment final : public ObjectImpl<Object::Type::Attachment> {
public:
    static Ref<Attachment> create(StringImpl* identifier, WebKit::WebPageProxy&);
    virtual ~Attachment();

    enum class InsertionState : uint8_t { NotInserted, Inserted };

    const RefPtr<StringImpl>& identifier() const LIFETIME_BOUND { return m_identifier; }
    void updateAttributes(CompletionHandler<void()>&&);

    void invalidate();
    bool isValid() const { return !!m_webPage; }

#if PLATFORM(COCOA)
    void cloneFileWrapperTo(Attachment&);
    bool shouldUseFileWrapperIconForDirectory() const;
    void doWithFileWrapper(NOESCAPE const Function<void(NSFileWrapper *)>&) const;
    void setFileWrapper(NSFileWrapper *);
    void setFileWrapperAndUpdateContentType(NSFileWrapper *, NSString *contentType);
    RefPtr<StringImpl> utiType() const;
#endif
    RefPtr<StringImpl> mimeType() const;

    const RefPtr<StringImpl>& filePath() const LIFETIME_BOUND { return m_filePath; }
    void setFilePath(StringImpl* filePath) { m_filePath = filePath; }
    RefPtr<StringImpl> fileName() const;

    const RefPtr<StringImpl>& contentType() const LIFETIME_BOUND { return m_contentType; }
    void setContentType(StringImpl* contentType) { m_contentType = contentType; }

    InsertionState insertionState() const { return m_insertionState; }
    void setInsertionState(InsertionState state) { m_insertionState = state; }

    bool isEmpty() const;

    RefPtr<WebCore::FragmentedSharedBuffer> associatedElementData() const;
#if PLATFORM(COCOA)
    RetainPtr<NSData> associatedElementNSData() const;
#endif
    std::optional<uint64_t> fileSizeForDisplay() const;

    void setAssociatedElementType(WebCore::AttachmentAssociatedElementType associatedElementType) { m_associatedElementType = associatedElementType; }
    WebCore::AttachmentAssociatedElementType associatedElementType() const { return m_associatedElementType; }

    RefPtr<WebCore::SharedBuffer> createSerializedRepresentation() const;
    void updateFromSerializedRepresentation(Ref<WebCore::SharedBuffer>&&, StringImpl* contentType);

    // The web process whose document contains the attachment's element. With site isolation, this can be
    // a process other than the main frame's.
    RefPtr<WebKit::WebProcessProxy> owningProcess() const;
    void setOwningProcess(WebKit::WebProcessProxy&);

private:
    explicit Attachment(StringImpl* identifier, WebKit::WebPageProxy&);

#if PLATFORM(COCOA)
    mutable Lock m_fileWrapperLock;
    RetainPtr<NSFileWrapper> m_fileWrapper WTF_GUARDED_BY_LOCK(m_fileWrapperLock);
#endif
    RefPtr<StringImpl> m_identifier;
    RefPtr<StringImpl> m_filePath;
    RefPtr<StringImpl> m_contentType;
    WeakPtr<WebKit::WebPageProxy> m_webPage;
    WeakPtr<WebKit::WebProcessProxy> m_owningProcess;
    InsertionState m_insertionState { InsertionState::NotInserted };
    WebCore::AttachmentAssociatedElementType m_associatedElementType { WebCore::AttachmentAssociatedElementType::None };
#if PLATFORM(COCOA)
    bool m_isCreatedFromSerializedRepresentation { false };
#endif
} DERIVED_CLASS_SWIFT_SHARED_REFERENCE(refAttachment, derefAttachment);

} // namespace API

#if !ENABLE(SWIFT_BASE_CLASS_ANNOTATIONS)
inline void refAttachment(API::Attachment* WTF_NONNULL obj)
{
    obj->ref();
}

inline void derefAttachment(API::Attachment* WTF_NONNULL obj)
{
    obj->deref();
}
#endif

SPECIALIZE_TYPE_TRAITS_API_OBJECT(Attachment);

#endif // ENABLE(ATTACHMENT_ELEMENT)
