/*
 * Copyright (C) 2024 Apple Inc. All rights reserved.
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

#include <WebCore/BackForwardFrameItemIdentifier.h>
#include <WebCore/BackForwardItemIdentifier.h>
#include <WebCore/FrameIdentifier.h>
#include <wtf/RefCountedAndCanMakeWeakPtr.h>
#include <wtf/SwiftBridging.h>

namespace WebKit {

class BrowsingContextGroup;
class FrameState;
class WebBackForwardListItem;
class WebPageProxy;
class WebProcessProxy;

class WebBackForwardListFrameItem : public RefCountedAndCanMakeWeakPtr<WebBackForwardListFrameItem> {
public:
    static Ref<WebBackForwardListFrameItem> create(WebBackForwardListItem&, WebBackForwardListFrameItem* parentItem, Ref<FrameState>&&);
    ~WebBackForwardListFrameItem();

    NODELETE static WebBackForwardListFrameItem* itemForID(WebCore::BackForwardItemIdentifier, WebCore::BackForwardFrameItemIdentifier);

    // Records in a FrameState tree the site of the process that hosted the frame when sending it, so that only a process hosting that site gets it back.
    static void setHostingSite(FrameState&, WebProcessProxy&, BrowsingContextGroup&);

    FrameState& frameState() const LIFETIME_BOUND { return m_frameState; }
    void updateFrameStatePayload(Ref<FrameState>&&);

    Ref<FrameState> copyFrameState();
    Ref<FrameState> copyFrameStateWithChildren();
    Ref<FrameState> copyFrameStateForReplacingDocument(const URL&);
    Ref<FrameState> copyFrameStateWithChildrenForProcess(WebPageProxy&, WebProcessProxy&);
    bool canSendFrameStateToProcess(WebPageProxy&, WebProcessProxy&) const;

    NODELETE std::optional<WebCore::FrameIdentifier> frameID() const;
    WebCore::BackForwardFrameItemIdentifier identifier() const { return m_identifier; }
    NODELETE const String& url() const LIFETIME_BOUND;

    WebBackForwardListFrameItem* parent() const { return m_parent; }
    void setParent(WebBackForwardListFrameItem* parent) { m_parent = parent; }
    bool sharesAncestor(WebBackForwardListFrameItem&) const;

    Ref<WebBackForwardListFrameItem> rootFrame();
    Ref<WebBackForwardListFrameItem> mainFrame();
    NODELETE WebBackForwardListFrameItem* childItemForFrameID(WebCore::FrameIdentifier);
    NODELETE WebBackForwardListFrameItem* childItemForFrameItemID(WebCore::BackForwardFrameItemIdentifier);
    NODELETE WebBackForwardListFrameItem* childItemForFrameName(const String& frameName);
    NODELETE WebBackForwardListFrameItem* childItemAtIndex(uint64_t);
    const Vector<Ref<WebBackForwardListFrameItem>>& children() const LIFETIME_BOUND { return m_children; }
    NODELETE bool containsItemSequenceNumber(int64_t) const;

    NODELETE WebBackForwardListItem* backForwardListItem() const;

    void setChild(Ref<FrameState>&&);
    void clearChildren() { m_children.clear(); }

    NODELETE void updateFrameID(WebCore::FrameIdentifier);

    NODELETE void setWasRestoredFromSession();

    String loggingString();

private:
    WebBackForwardListFrameItem(WebBackForwardListItem&, WebBackForwardListFrameItem* parentItem, Ref<FrameState>&&);

    String loggingStringAtIndent(size_t);
    size_t insertionIndexForChild(std::optional<WebCore::FrameIdentifier>) const;

    NODELETE static HashMap<std::pair<WebCore::BackForwardFrameItemIdentifier, WebCore::BackForwardItemIdentifier>, WeakRef<WebBackForwardListFrameItem>>& allItems();

    WeakPtr<WebBackForwardListItem> m_backForwardListItem;
    const WebCore::BackForwardFrameItemIdentifier m_identifier;
    const Ref<FrameState> m_frameState;
    WeakPtr<WebBackForwardListFrameItem> m_parent;
    Vector<Ref<WebBackForwardListFrameItem>> m_children;

} DERIVED_CLASS_SWIFT_SHARED_REFERENCE(refWebBackForwardListFrameItem, derefWebBackForwardListFrameItem);

} // namespace WebKit

#if !ENABLE(SWIFT_BASE_CLASS_ANNOTATIONS)
inline void refWebBackForwardListFrameItem(WebKit::WebBackForwardListFrameItem* obj)
{
    obj->ref();
}

inline void derefWebBackForwardListFrameItem(WebKit::WebBackForwardListFrameItem* obj)
{
    obj->deref();
}
#endif
