/*
 * Copyright (C) 2010, 2011 Apple Inc. All rights reserved.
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

#include "APIObject.h"
#include "LoadedWebArchive.h"
#include "MessageReceiver.h"
#include "WebBackForwardListItem.h"
#include <WebCore/BackForwardItemIdentifier.h>
#include <WebCore/LocalFrameLoaderClient.h>
#include <wtf/Ref.h>
#include <wtf/ThreadGroup.h>
#include <wtf/Vector.h>
#include <wtf/WeakPtr.h>

namespace API {
class Array;
}

namespace WebKit {

class BrowsingContextGroup;
class FrameState;
class WebPageProxy;
class WebProcessProxy;

struct BackForwardListState;
struct WebBackForwardListCounts;

enum class AllowSkippingBackForwardItems : bool { No, Yes };

#if !ENABLE(BACK_FORWARD_LIST_SWIFT)

class WebBackForwardList : public API::ObjectImpl<API::Object::Type::BackForwardList>, public IPC::MessageReceiver {
public:
    static Ref<WebBackForwardList> create(WebPageProxy& page)
    {
        return adoptRef(*new WebBackForwardList(page));
    }

    void ref() const final { API::ObjectImpl<API::Object::Type::BackForwardList>::ref(); }
    void deref() const final { API::ObjectImpl<API::Object::Type::BackForwardList>::deref(); }

    void pageClosed();

    virtual ~WebBackForwardList();

    RefPtr<WebBackForwardListItem> itemForID(WebCore::BackForwardItemIdentifier);

    void goToItem(WebBackForwardListItem&);
    void removeAllItems();
    void clear();

    RefPtr<WebBackForwardListItem> currentItem() const;
    RefPtr<WebBackForwardListItem> backItem() const;
    RefPtr<WebBackForwardListItem> forwardItem() const;

    RefPtr<WebBackForwardListItem> itemAtDeltaFromCurrentIndex(int, AllowSkippingBackForwardItems = AllowSkippingBackForwardItems::Yes) const;

    RefPtr<WebBackForwardListItem> goBackItemSkippingItemsWithoutUserGesture() const;
    RefPtr<WebBackForwardListItem> goForwardItemSkippingItemsWithoutUserGesture() const;
    unsigned backListCountForAPI() const;
    unsigned forwardListCountForAPI() const;

    Ref<API::Array> backList() const;
    Ref<API::Array> forwardList() const;

    Ref<API::Array> backListAsAPIArrayWithLimit(unsigned limit) const;
    Ref<API::Array> forwardListAsAPIArrayWithLimit(unsigned limit) const;

    BackForwardListState backForwardListState(NOESCAPE const WTF::Function<bool(WebBackForwardListItem&)>&) const;
    void restoreFromState(BackForwardListState);

    void setItemsAsRestoredFromSession();
    void setItemsAsRestoredFromSessionIf(NOESCAPE const Function<bool(WebBackForwardListItem&)>&);

    void didReceiveMessage(IPC::Connection&, IPC::Decoder&);
    void didReceiveProvisionalMessage(IPC::Connection&, IPC::Decoder&);
    void didReceiveSyncMessage(IPC::Connection&, IPC::Decoder&, UniqueRef<IPC::Encoder>&);

    void backForwardAddItemShared(IPC::Connection&, Ref<FrameState>&&, BrowsingContextGroup&);
    void backForwardGoToItemShared(IPC::Connection&, WebCore::BackForwardItemIdentifier);

    RefPtr<FrameState> findFrameStateInItem(WebCore::BackForwardItemIdentifier, WebCore::FrameIdentifier parentFrameID, WebCore::FrameIdentifier childFrameID, uint64_t childFrameIndex, const String& childFrameName);
    void updateFrameIdentifier(WebCore::FrameIdentifier oldFrameID, WebCore::FrameIdentifier newFrameID);

    void replaceFrameStateForChild(WebBackForwardListItem&, WebCore::FrameIdentifier, Ref<FrameState>&& newFrameState);

    String loggingString() const;

    enum class MakeAPIArray : bool { No, Yes };

private:
    explicit WebBackForwardList(WebPageProxy&);

    enum class NavigationDirection { Backward, Forward };
    enum class LogSkippedItems : bool { No, Yes };
    std::pair<RefPtr<WebBackForwardListItem>, size_t> itemStartingAtIndexSkippingItemsAddedByJSWithoutUserGesture(NavigationDirection, size_t startingIndex, LogSkippedItems = LogSkippedItems::Yes) const;
    bool canGoToItemAtIndexSkippingItemsWithoutUserGesture(size_t index) const;
    std::pair<RefPtr<WebBackForwardListItem>, size_t> itemAtIndexWithoutSkipping(size_t) const;

    std::pair<unsigned, RefPtr<API::Array>> backListWithLimitInternal(unsigned limit, MakeAPIArray) const;
    std::pair<unsigned, RefPtr<API::Array>> forwardListWithLimitInternal(unsigned limit, MakeAPIArray) const;

    NODELETE unsigned rawBackListEntryCount() const;
    NODELETE unsigned rawForwardListEntryCount() const;

    void addItem(Ref<WebBackForwardListItem>&&);
    std::optional<WebCore::BackForwardItemIdentifier> addChildItem(WebCore::FrameIdentifier, Ref<FrameState>&&);
    void didRemoveItem(WebBackForwardListItem&);
    const BackForwardListItemVector& entries() const LIFETIME_BOUND { return m_entries; }
    NODELETE WebBackForwardListCounts rawCounts() const;
    RefPtr<FrameState> completeFrameStateForNavigation(WebProcessProxy&, WebPageProxy&, Ref<FrameState>&&);

    // IPC messages
    void backForwardAddItem(IPC::Connection&, Ref<FrameState>&&);
    void backForwardSetChildItem(IPC::Connection&, WebCore::BackForwardFrameItemIdentifier, Ref<FrameState>&&);
    void backForwardClearChildren(WebCore::BackForwardItemIdentifier, WebCore::BackForwardFrameItemIdentifier);
    void backForwardUpdateItem(IPC::Connection&, Ref<FrameState>&&);
    void backForwardGoToItem(IPC::Connection&, WebCore::BackForwardItemIdentifier);
    void backForwardAllItems(IPC::Connection&, WebCore::FrameIdentifier, CompletionHandler<void(Vector<Ref<FrameState>>&&)>&&);
    void backForwardItemAtIndexForWebContent(IPC::Connection&, int32_t delta, WebCore::FrameIdentifier, CompletionHandler<void(RefPtr<FrameState>&&)>&&);
    void backForwardListContainsItem(WebCore::BackForwardItemIdentifier, CompletionHandler<void(bool)>&&);
    void backForwardListCounts(CompletionHandler<void(WebBackForwardListCounts&&)>&&);

    WeakPtr<WebPageProxy> m_page;
    BackForwardListItemVector m_entries;
    std::optional<size_t> m_currentIndex;
    bool m_handlingProvisionalMessage { false };
};

using WebBackForwardListWrapper = WebBackForwardList;

#else // ENABLE(BACK_FORWARD_LIST_SWIFT)

// Avoid including WebKit-Swift.h in header files to avoid dependency loops.
class WebBackForwardList;
class WebBackForwardListMessageForwarder;

// This C++ stub object exists to forward API calls through to the Swift implementation.
// Although the BackForwardList is in Swift, we retain a C++
// API::Object subclass because Swift can't yet inherit from C++ -
// rdar://163102366
class WebBackForwardListWrapper : public API::ObjectImpl<API::Object::Type::BackForwardList> {
public:
    static Ref<WebBackForwardListWrapper> create(WebPageProxy& webPageProxy)
    {
        return adoptRef(*new WebBackForwardListWrapper(webPageProxy));
    }

    virtual ~WebBackForwardListWrapper();

    void removeAllItems();
    void clear();

    RefPtr<WebBackForwardListItem> currentItem() const;

    RefPtr<WebBackForwardListItem> itemAtDeltaFromCurrentIndex(int, AllowSkippingBackForwardItems = AllowSkippingBackForwardItems::Yes) const;
    RefPtr<WebBackForwardListItem> backItem() const;
    RefPtr<WebBackForwardListItem> forwardItem() const;

    Ref<API::Array> backList() const;
    Ref<API::Array> forwardList() const;

    unsigned backListCountForAPI() const;
    unsigned forwardListCountForAPI() const;

    Ref<API::Array> backListAsAPIArrayWithLimit(unsigned limit) const;
    Ref<API::Array> forwardListAsAPIArrayWithLimit(unsigned limit) const;

    String loggingString();

    WebBackForwardList& getImpl() LIFETIME_BOUND { return *m_impl; }
    WebBackForwardListMessageForwarder& messageReceiver() const;

private:
    explicit WebBackForwardListWrapper(WebPageProxy&);

    const std::unique_ptr<WebBackForwardList> m_impl;
    const Ref<WebBackForwardListMessageForwarder> m_messageForwarder;
};

#endif // ENABLE(BACK_FORWARD_LIST_SWIFT)

} // namespace WebKit

SPECIALIZE_TYPE_TRAITS_BEGIN(WebKit::WebBackForwardListWrapper)
static bool isType(const API::Object& object) { return object.type() == API::Object::Type::BackForwardList; }
SPECIALIZE_TYPE_TRAITS_END()
