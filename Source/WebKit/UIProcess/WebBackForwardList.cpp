/*
 * Copyright (C) 2010 Apple Inc. All rights reserved.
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

#include "config.h"
#include "WebBackForwardList.h"

#include "APIArray.h"
#include "BrowsingContextGroup.h"
#include "LoadedWebArchive.h"
#include "Logging.h"
#include "SecurityFlags.h"
#include "SessionState.h"
#include "WebBackForwardCache.h"
#include "WebBackForwardListCounts.h"
#include "WebBackForwardListFrameItem.h"
#include "WebBackForwardListSwiftUtilities.h"
#include "WebFrameMessages.h"
#include "WebFrameProxy.h"
#include "WebInspectorUtilities.h"
#include "WebPageProxy.h"
#include <WebCore/DiagnosticLoggingClient.h>
#include <WebCore/DiagnosticLoggingKeys.h>
#include <WebCore/Page.h>
#include <wtf/Borrow.h>
#include <wtf/DebugUtilities.h>
#include <wtf/HexNumber.h>
#include <wtf/SetForScope.h>
#include <wtf/text/StringBuilder.h>
#include <wtf/text/TextStream.h>

#if PLATFORM(COCOA)
#include <wtf/cocoa/RuntimeApplicationChecksCocoa.h>
#endif

// FIXME: https://bugs.webkit.org/show_bug.cgi?id=306415
#include "WebKit-Swift.h"

namespace WebKit {
using namespace WebCore;

static inline void setBackForwardItemIdentifiers(FrameState& frameState, BackForwardItemIdentifier itemID)
{
    frameState.itemID = itemID;
    frameState.frameItemID = BackForwardFrameItemIdentifier::generate();
    for (Ref child : borrow(frameState.children))
        setBackForwardItemIdentifiers(child, itemID);
}

static void collectFrameItemIDs(const FrameState& frameState, HashSet<BackForwardFrameItemIdentifier>& frameItemIDs)
{
    if (auto& frameItemID = frameState.frameItemID)
        frameItemIDs.add(*frameItemID);
    for (Ref child : borrow(frameState.children))
        collectFrameItemIDs(child, frameItemIDs);
}

NODELETE static FrameState* findFrameStateByFrameID(FrameState& frameState, FrameIdentifier frameID)
{
    if (frameState.frameID == frameID)
        return &frameState;
    for (auto& child : borrow(frameState.children)) {
        if (auto* found = findFrameStateByFrameID(child, frameID))
            return found;
    }
    return nullptr;
}

static size_t insertionIndexForChildFrameState(const FrameState& parentState, WebFrameProxy& frame)
{
    RefPtr parentFrame = frame.parentFrame();
    if (!parentFrame)
        return parentState.children.size();

    auto& siblingFrames = parentFrame->childFrames();
    auto iterator = siblingFrames.find(&frame);
    if (iterator == siblingFrames.end())
        return parentState.children.size();

    HashSet<FrameIdentifier> laterSiblingFrameIDs;
    for (++iterator; iterator != siblingFrames.end(); ++iterator)
        laterSiblingFrameIDs.add((*iterator)->frameID());
    if (laterSiblingFrameIDs.isEmpty())
        return parentState.children.size();

    for (size_t i = 0; i < parentState.children.size(); ++i) {
        if (auto childFrameID = parentState.children[i]->frameID; childFrameID && laterSiblingFrameIDs.contains(*childFrameID))
            return i;
    }
    return parentState.children.size();
}

static bool mergeFrameStateIntoTree(FrameState& targetSubtree, Ref<FrameState>&& updatedState, WebProcessProxy& process, WebPageProxy& page, HashSet<BackForwardFrameItemIdentifier>& usedFrameItemIDs, bool isRoot)
{
    auto updatedChildren = std::exchange(updatedState->children, { });
    RefPtr<FrameState> mergedTarget;

    if (auto updatedFrameID = updatedState->frameID; updatedFrameID
        && updatedState->frameItemID
        && updatedState->frameItemID->processIdentifier() == process.coreProcessIdentifier()) {
        if (RefPtr frame = WebFrameProxy::webFrame(*updatedFrameID); frame
            && frame->page() == &page
            && &frame->process() == &process
            && (frame->isMainFrame() || frame->isConnected())) {
            auto newFrameItemID = *updatedState->frameItemID;
            if (RefPtr target = findFrameStateByFrameID(targetSubtree, *updatedFrameID)) {
                if (target->frameItemID == newFrameItemID || usedFrameItemIDs.add(newFrameItemID).isNewEntry) {
                    target->frameItemID = newFrameItemID;
                    target->replacePayloadFrom(WTF::move(updatedState));
                    mergedTarget = target;
                }
            } else if (!isRoot) {
                if (RefPtr parentFrame = frame->parentFrame()) {
                    if (RefPtr parentTarget = findFrameStateByFrameID(targetSubtree, parentFrame->frameID())) {
                        if (usedFrameItemIDs.add(newFrameItemID).isNewEntry) {
                            updatedState->itemID = targetSubtree.itemID;
                            auto insertionIndex = insertionIndexForChildFrameState(*parentTarget, *frame);
                            mergedTarget = updatedState.ptr();
                            parentTarget->children.insert(insertionIndex, WTF::move(updatedState));
                        }
                    }
                }
            }
        }
    }

    if (isRoot && !mergedTarget)
        return false;

    Ref nextSearchRoot = mergedTarget ? *mergedTarget : targetSubtree;
    for (auto& updatedChild : borrow(updatedChildren))
        mergeFrameStateIntoTree(nextSearchRoot, WTF::move(updatedChild), process, page, usedFrameItemIDs, false);
    return true;
}

static void pruneRemovedChildFrameStates(FrameState& frameState, WebPageProxy& page)
{
    auto children = std::exchange(frameState.children, { });
    frameState.children.reserveInitialCapacity(children.size());
    for (auto& child : borrow(children)) {
        if (auto childFrameID = child->frameID) {
            RefPtr frame = WebFrameProxy::webFrame(*childFrameID);
            if (!frame || frame->page() != &page || !frame->isConnected())
                continue;
        }
        pruneRemovedChildFrameStates(child, page);
        frameState.children.append(WTF::move(child));
    }
}

static bool mergeFrameStateForSameDocumentNavigationImpl(FrameState& targetTree, Ref<FrameState>&& updatedState, WebProcessProxy& process, WebPageProxy& page)
{
    pruneRemovedChildFrameStates(targetTree, page);
    HashSet<BackForwardFrameItemIdentifier> usedFrameItemIDs;
    collectFrameItemIDs(targetTree, usedFrameItemIDs);
    return mergeFrameStateIntoTree(targetTree, WTF::move(updatedState), process, page, usedFrameItemIDs, true);
}

#if !ENABLE(BACK_FORWARD_LIST_SWIFT)

static bool shouldSkipItemsWithoutUserGestureForWebKitAPI()
{
#if PLATFORM(COCOA)
    return linkedOnOrAfterSDKWithBehavior(SDKAlignedBehavior::AllBackForwardItemsWithoutUserGestureInvisibleToUI);
#endif
    return false;
}

static const unsigned DefaultCapacity = 100;

WebBackForwardList::WebBackForwardList(WebPageProxy& page)
    : m_page(&page)
{
    LOG(BackForward, "(Back/Forward) Created WebBackForwardList %p", this);
}

WebBackForwardList::~WebBackForwardList()
{
    LOG(BackForward, "(Back/Forward) Destroying WebBackForwardList %p", this);

    // A WebBackForwardList should never be destroyed unless it's associated page has been closed or is invalid.
    ASSERT((!m_page && !m_currentIndex) || !m_page->hasRunningProcess());
}

RefPtr<WebBackForwardListItem> WebBackForwardList::itemForID(BackForwardItemIdentifier identifier)
{
    if (!m_page)
        return nullptr;

    auto* item = WebBackForwardListItem::itemForID(identifier);
    if (!item)
        return nullptr;

    // The disable switch falls back to resolving against the process-global map without regard for which page owns the item.
    if (SecurityFlags::radar183491061() && item->pageID() != m_page->identifier())
        return nullptr;

    return item;
}

void WebBackForwardList::pageClosed()
{
    LOG(BackForward, "(Back/Forward) WebBackForwardList %p had its page closed with current size %zu", this, m_entries.size());

    // We should have always started out with an m_page and we should never close the page twice.
    ASSERT(m_page);

    if (m_page) {
        size_t size = m_entries.size();
        for (size_t i = 0; i < size; ++i)
            didRemoveItem(m_entries[i]);
    }

    m_page.clear();
    m_entries.clear();
    m_currentIndex = std::nullopt;
}

void WebBackForwardList::addItem(Ref<WebBackForwardListItem>&& newItem)
{
    ASSERT(!m_currentIndex || *m_currentIndex < m_entries.size());

    RefPtr page = m_page.get();
    if (!page)
        return;

    Vector<Ref<WebBackForwardListItem>> removedItems;
    
    RefPtr<WebBackForwardListItem> itemBeingLeft;
    if (m_currentIndex) {
        itemBeingLeft = m_entries[*m_currentIndex].ptr();

        // Toss everything in the forward list.
        unsigned targetSize = *m_currentIndex + 1;
        removedItems.reserveInitialCapacity(m_entries.size() - targetSize);
        while (m_entries.size() > targetSize) {
            didRemoveItem(m_entries.last());
            removedItems.append(WTF::move(m_entries.last()));
            m_entries.removeLast();
        }

        // Toss the first item if the list is getting too big, as long as we're not using it
        // (or even if we are, if we only want 1 entry).
        if (m_entries.size() >= DefaultCapacity && (*m_currentIndex)) {
            didRemoveItem(m_entries[0]);
            removedItems.append(WTF::move(m_entries[0]));
            m_entries.removeAt(0);

            if (m_entries.isEmpty())
                m_currentIndex = std::nullopt;
            else
                --*m_currentIndex;
        }
    } else {
        // If we have no current item index we should also not have any entries.
        ASSERT(m_entries.isEmpty());

        // But just in case it does happen in practice we'll get back in to a consistent state now before adding the new item.
        size_t size = m_entries.size();
        for (size_t i = 0; i < size; ++i) {
            didRemoveItem(m_entries[i]);
            removedItems.append(WTF::move(m_entries[i]));
        }
        m_entries.clear();
    }

    bool shouldKeepCurrentItem = true;

    if (!m_currentIndex) {
        ASSERT(m_entries.isEmpty());
        m_currentIndex = 0;
    } else {
        shouldKeepCurrentItem = page->shouldKeepCurrentBackForwardListItemInList(m_entries[*m_currentIndex]);
        if (shouldKeepCurrentItem)
            ++*m_currentIndex;
    }

    auto* newItemPtr = newItem.ptr();
    if (!shouldKeepCurrentItem) {
        // m_current should never be pointing past the end of the entries Vector.
        // If it is, something has gone wrong and we should not try to swap in the new item.
        ASSERT(*m_currentIndex < m_entries.size());

        removedItems.append(m_entries[*m_currentIndex].copyRef());
        m_entries[*m_currentIndex] = WTF::move(newItem);
    } else {
        // m_current should never be pointing more than 1 past the end of the entries Vector.
        // If it is, something has gone wrong and we should not try to insert the new item.
        ASSERT(*m_currentIndex <= m_entries.size());

        if (*m_currentIndex <= m_entries.size())
            m_entries.insert(*m_currentIndex, WTF::move(newItem));
    }

    // Snapshot the item we are leaving only if back/forward navigation can return to it, now that the new item follows it.
    if (itemBeingLeft && shouldKeepCurrentItem) {
        ASSERT(*m_currentIndex && m_entries[*m_currentIndex - 1].ptr() == itemBeingLeft);
        if (canGoToItemAtIndexSkippingItemsWithoutUserGesture(*m_currentIndex - 1))
            page->recordAutomaticNavigationSnapshotOfItem(*itemBeingLeft);
    }

    LOG(BackForward, "(Back/Forward) WebBackForwardList %p added an item. Current size %zu, current index %zu, threw away %zu items", this, m_entries.size(), *m_currentIndex, removedItems.size());
    page->didChangeBackForwardList(newItemPtr, WTF::move(removedItems));
}

std::optional<BackForwardItemIdentifier> WebBackForwardList::addChildItem(FrameIdentifier parentFrameID, Ref<FrameState>&& frameState)
{
    RefPtr currentItem = this->currentItem();
    if (!currentItem)
        return std::nullopt;

    RefPtr parentItem = currentItem->mainFrameItem().childItemForFrameID(parentFrameID);
    if (!parentItem)
        return std::nullopt;

    parentItem->setChild(WTF::move(frameState));
    return currentItem->identifier();
}

void WebBackForwardList::goToItem(WebBackForwardListItem& item)
{
    ASSERT(!m_currentIndex || *m_currentIndex < m_entries.size());

    RefPtr page = m_page.get();
    if (!m_entries.size() || !page || !m_currentIndex)
        return;

    size_t targetIndex = notFound;
    for (size_t i = 0; i < m_entries.size(); ++i) {
        if (m_entries[i].ptr() == &item) {
            targetIndex = i;
            break;
        }
    }

    // If the target item wasn't even in the list, there's nothing else to do.
    if (targetIndex == notFound) {
        LOG_WITH_STREAM(BackForward, stream << "(Back/Forward) WebBackForwardList "_s << this << " could not go to item "_s << item.identifier().toString() << " ("_s << item.url() << ") because it was not found"_s);
        return;
    }

    if (targetIndex < *m_currentIndex) {
        unsigned delta = m_entries.size() - targetIndex - 1;
        String deltaValue = delta > 10 ? "over10"_s : String::number(delta);
        page->logDiagnosticMessage(WebCore::DiagnosticLoggingKeys::backNavigationDeltaKey(), deltaValue, ShouldSample::No);
    }

    // If we're going to an item different from the current item, ask the client if the current
    // item should remain in the list.
    auto& currentItem = m_entries[*m_currentIndex];
    bool shouldKeepCurrentItem = true;
    if (currentItem.ptr() != &item) {
        page->recordAutomaticNavigationSnapshot();
        shouldKeepCurrentItem = page->shouldKeepCurrentBackForwardListItemInList(m_entries[*m_currentIndex]);
    }

    // If the client said to remove the current item, remove it and then update the target index.
    Vector<Ref<WebBackForwardListItem>> removedItems;
    if (!shouldKeepCurrentItem) {
        removedItems.append(currentItem.copyRef());
        m_entries.removeAt(*m_currentIndex);
        targetIndex = notFound;
        for (size_t i = 0; i < m_entries.size(); ++i) {
            if (m_entries[i].ptr() == &item) {
                targetIndex = i;
                break;
            }
        }
        ASSERT(targetIndex != notFound);
    }

    m_currentIndex = targetIndex;

    LOG_WITH_STREAM(BackForward, stream << "(Back/Forward) WebBackForwardList "_s << this << " going to item "_s << item.identifier().toString() << ", is now at index "_s << targetIndex);
    page->didChangeBackForwardList(nullptr, WTF::move(removedItems));
}

RefPtr<WebBackForwardListItem> WebBackForwardList::currentItem() const
{
    ASSERT(!m_currentIndex || *m_currentIndex < m_entries.size());

    return m_page && m_currentIndex ? m_entries[*m_currentIndex].ptr() : nullptr;
}

RefPtr<WebBackForwardListItem> WebBackForwardList::backItem() const
{
    ASSERT(!m_currentIndex || *m_currentIndex < m_entries.size());
    if (!m_page || !m_currentIndex)
        return nullptr;

    if (shouldSkipItemsWithoutUserGestureForWebKitAPI())
        return itemStartingAtIndexSkippingItemsAddedByJSWithoutUserGesture(NavigationDirection::Backward, *m_currentIndex).first;

    return *m_currentIndex ? m_entries[*m_currentIndex - 1].ptr() : nullptr;
}

RefPtr<WebBackForwardListItem> WebBackForwardList::forwardItem() const
{
    ASSERT(!m_currentIndex || *m_currentIndex < m_entries.size());
    if (!m_page || !m_currentIndex)
        return nullptr;

    if (shouldSkipItemsWithoutUserGestureForWebKitAPI())
        return itemStartingAtIndexSkippingItemsAddedByJSWithoutUserGesture(NavigationDirection::Forward, *m_currentIndex).first;

    return m_entries.size() && *m_currentIndex < m_entries.size() - 1 ? m_entries[*m_currentIndex + 1].ptr() : nullptr;
}

RefPtr<WebBackForwardListItem> WebBackForwardList::itemAtDeltaFromCurrentIndex(int delta, AllowSkippingBackForwardItems allowSkippingBackForwardItems) const
{
    if (!m_currentIndex)
        return nullptr;

    // Do range checks without doing math on delta to avoid overflow.
    if (delta < 0 && -static_cast<unsigned>(delta) > *m_currentIndex)
        return nullptr;

    // API requests to get the current item will always get the current item without any skipping logic.
    if (!delta)
        return itemAtIndexWithoutSkipping(*m_currentIndex).first;

    if (allowSkippingBackForwardItems == AllowSkippingBackForwardItems::No || !shouldSkipItemsWithoutUserGestureForWebKitAPI())
        return itemAtIndexWithoutSkipping(*m_currentIndex + delta).first;

    auto direction = delta < 0 ? NavigationDirection::Backward : NavigationDirection::Forward;
    size_t stepsLeft = abs(delta);
    size_t nextIndex = *m_currentIndex;
    while (stepsLeft) {
        auto item = itemStartingAtIndexSkippingItemsAddedByJSWithoutUserGesture(direction, nextIndex);
        if (!item.first || !--stepsLeft)
            return item.first;
        nextIndex = item.second;
    }

    return nullptr;
}

std::pair<RefPtr<WebBackForwardListItem>, size_t> WebBackForwardList::itemAtIndexWithoutSkipping(size_t index) const
{
    if (!m_page)
        return { nullptr, index };

    if (index >= m_entries.size())
        return { nullptr, index };

    return { { m_entries[index] }, index };
}

unsigned WebBackForwardList::rawBackListEntryCount() const
{
    ASSERT(!m_currentIndex || *m_currentIndex < m_entries.size());

    return m_page && m_currentIndex ? *m_currentIndex : 0;
}

unsigned WebBackForwardList::rawForwardListEntryCount() const
{
    ASSERT(!m_currentIndex || *m_currentIndex < m_entries.size());

    return m_page && m_currentIndex ? m_entries.size() - (*m_currentIndex + 1) : 0;
}

unsigned WebBackForwardList::backListCountForAPI() const
{
    auto listInfo = backListWithLimitInternal(rawBackListEntryCount(), MakeAPIArray::No);
    return listInfo.first;
}

unsigned WebBackForwardList::forwardListCountForAPI() const
{
    auto listInfo = forwardListWithLimitInternal(rawForwardListEntryCount(), MakeAPIArray::No);
    return listInfo.first;
}

WebBackForwardListCounts WebBackForwardList::rawCounts() const
{
    return WebBackForwardListCounts { rawBackListEntryCount(), rawForwardListEntryCount() };
}

Ref<API::Array> WebBackForwardList::backList() const
{
    return backListAsAPIArrayWithLimit(rawBackListEntryCount());
}

Ref<API::Array> WebBackForwardList::forwardList() const
{
    return forwardListAsAPIArrayWithLimit(rawForwardListEntryCount());
}

Ref<API::Array> WebBackForwardList::backListAsAPIArrayWithLimit(unsigned limit) const
{
    auto listInfo = backListWithLimitInternal(limit, MakeAPIArray::Yes);
    RELEASE_ASSERT(listInfo.second);
    return listInfo.second.releaseNonNull();
}

Ref<API::Array> WebBackForwardList::forwardListAsAPIArrayWithLimit(unsigned limit) const
{
    auto listInfo = forwardListWithLimitInternal(limit, MakeAPIArray::Yes);
    RELEASE_ASSERT(listInfo.second);
    return listInfo.second.releaseNonNull();
}

static std::pair<unsigned, RefPtr<API::Array>> makeListPairResult(Vector<RefPtr<API::Object>>&& vector, WebBackForwardList::MakeAPIArray makeAPIArray)
{
    std::pair<unsigned, RefPtr<API::Array>> result;
    result.first = vector.size();
    if (makeAPIArray == WebBackForwardList::MakeAPIArray::Yes)
        result.second = vector.size() ? API::Array::create(WTF::move(vector)) : API::Array::create();

    return result;
}

std::pair<unsigned, RefPtr<API::Array>> WebBackForwardList::backListWithLimitInternal(unsigned limit, MakeAPIArray makeAPIArray) const
{
    ASSERT(!m_currentIndex || *m_currentIndex < m_entries.size());

    if (!m_page || !m_currentIndex)
        return makeListPairResult({ }, makeAPIArray);

    unsigned backListSize = rawBackListEntryCount();
    unsigned size = std::min(backListSize, limit);
    if (!size)
        return makeListPairResult({ }, makeAPIArray);

    ASSERT(backListSize >= size);

    if (shouldSkipItemsWithoutUserGestureForWebKitAPI()) {
        Vector<RefPtr<API::Object>> vector;

        size_t nextStartingIndex = *m_currentIndex;
        while (size) {
            auto item = itemStartingAtIndexSkippingItemsAddedByJSWithoutUserGesture(NavigationDirection::Backward, nextStartingIndex);
            if (item.first)
                vector.append(item.first);

            if (!item.first || !--size || !item.second)
                break;
            nextStartingIndex = item.second;
        }
        vector.reverse();

        return makeListPairResult(WTF::move(vector), makeAPIArray);
    }

    size_t startIndex = backListSize - size;
    Vector<RefPtr<API::Object>> vector(size, [&](size_t i) -> RefPtr<API::Object> {
        // FIXME: Remove SUPPRESS_UNCOUNTED_LAMBDA_CAPTURE when the false positive
        // in the static analyzer is fixed.
        SUPPRESS_UNCOUNTED_LAMBDA_CAPTURE return m_entries[startIndex + i].ptr();
    });

    return makeListPairResult(WTF::move(vector), makeAPIArray);
}

std::pair<unsigned, RefPtr<API::Array>> WebBackForwardList::forwardListWithLimitInternal(unsigned limit, MakeAPIArray makeAPIArray) const
{
    ASSERT(!m_currentIndex || *m_currentIndex < m_entries.size());

    if (!m_page || !m_currentIndex)
        return makeListPairResult({ }, makeAPIArray);

    unsigned size = std::min(rawForwardListEntryCount(), limit);
    if (!size)
        return makeListPairResult({ }, makeAPIArray);

    if (shouldSkipItemsWithoutUserGestureForWebKitAPI()) {
        Vector<RefPtr<API::Object>> vector;

        size_t nextStartingIndex = *m_currentIndex;
        while (size) {
            auto item = itemStartingAtIndexSkippingItemsAddedByJSWithoutUserGesture(NavigationDirection::Forward, nextStartingIndex);
            if (item.first)
                vector.append(item.first);

            if (!item.first || !--size || !item.second)
                break;
            nextStartingIndex = item.second;
        }

        return makeListPairResult(WTF::move(vector), makeAPIArray);
    }

    size_t startIndex = *m_currentIndex + 1;
    Vector<RefPtr<API::Object>> vector(size, [&](size_t i) -> RefPtr<API::Object> {
        return m_entries[startIndex + i].ptr();
    });

    return makeListPairResult(WTF::move(vector), makeAPIArray);
}

void WebBackForwardList::removeAllItems()
{
    ASSERT(!m_currentIndex || *m_currentIndex < m_entries.size());

    LOG(BackForward, "(Back/Forward) WebBackForwardList %p removeAllItems (has %zu of them)", this, m_entries.size());

    RefPtr page = m_page.get();
    if (!page)
        return;

    for (auto& entry : m_entries)
        didRemoveItem(entry);

    m_currentIndex = std::nullopt;
    page->didChangeBackForwardList(nullptr, std::exchange(m_entries, { }));
}

void WebBackForwardList::clear()
{
    ASSERT(!m_currentIndex || *m_currentIndex < m_entries.size());

    LOG(BackForward, "(Back/Forward) WebBackForwardList %p clear (has %zu of them)", this, m_entries.size());

    RefPtr page = m_page.get();
    size_t size = m_entries.size();
    if (!page || size <= 1)
        return;

    RefPtr<WebBackForwardListItem> currentItem = this->currentItem();

    if (!currentItem) {
        // We should only ever have no current item if we also have no current item index.
        ASSERT(!m_currentIndex);

        // But just in case it does happen in practice we should get back into a consistent state now.
        for (auto& entry : m_entries)
            didRemoveItem(entry);

        m_currentIndex = std::nullopt;
        page->didChangeBackForwardList(nullptr, std::exchange(m_entries, { }));

        return;
    }

    for (size_t i = 0; i < size; ++i) {
        if (m_entries[i].ptr() != currentItem)
            didRemoveItem(m_entries[i]);
    }

    Vector<Ref<WebBackForwardListItem>> removedItems(ReserveCapacityTag { }, size - 1);
    for (size_t i = 0; i < size; ++i) {
        if (m_currentIndex && i != *m_currentIndex)
            removedItems.append(WTF::move(m_entries[i]));
    }

    m_currentIndex = 0;

    m_entries.clear();
    if (currentItem)
        m_entries.append(currentItem.releaseNonNull());
    else
        m_currentIndex = std::nullopt;
    page->didChangeBackForwardList(nullptr, WTF::move(removedItems));
}

BackForwardListState WebBackForwardList::backForwardListState(NOESCAPE const WTF::Function<bool(WebBackForwardListItem&)>& filter) const
{
    ASSERT(!m_currentIndex || *m_currentIndex < m_entries.size());

    BackForwardListState backForwardListState;
    if (m_currentIndex)
        backForwardListState.currentIndex = *m_currentIndex;

    Borrow entries = m_entries;
    for (size_t i = 0; i < entries->size(); ++i) {
        auto& entry = entries.get()[i];

        if (filter && !filter(entry)) {
            auto& currentIndex = backForwardListState.currentIndex;
            if (currentIndex && i <= currentIndex.value() && currentIndex.value())
                --currentIndex.value();

            continue;
        }

        backForwardListState.items.append({ entry->copyMainFrameStateWithChildren(), entry->navigatedFrameID() });
    }

    if (backForwardListState.items.isEmpty())
        backForwardListState.currentIndex = std::nullopt;
    else if (backForwardListState.items.size() <= backForwardListState.currentIndex.value())
        backForwardListState.currentIndex = backForwardListState.items.size() - 1;

    return backForwardListState;
}

void WebBackForwardList::restoreFromState(BackForwardListState backForwardListState)
{
    if (!m_page)
        return;

    // FIXME: Enable restoring resourceDirectoryURL.
    m_entries = WTF::map(WTF::move(backForwardListState.items), [this](auto&& itemState) {
        Ref stateCopy = itemState.frameState->copy();
        setBackForwardItemIdentifiers(stateCopy, BackForwardItemIdentifier::generate());
        m_currentIndex = m_entries.isEmpty() ? std::nullopt : std::optional(m_entries.size() - 1);
        return WebBackForwardListItem::create(WTF::move(stateCopy), m_page->identifier(), itemState.navigatedFrameID);
    });
    m_currentIndex = backForwardListState.currentIndex ? std::optional<size_t>(*backForwardListState.currentIndex) : std::nullopt;

    // A missing or out-of-range current index would leave the list inconsistent, so restore an empty list instead.
    if (!m_currentIndex || *m_currentIndex >= m_entries.size()) {
        m_entries.clear();
        m_currentIndex = std::nullopt;
    }

    LOG(BackForward, "(Back/Forward) WebBackForwardList %p restored from state (has %zu entries)", this, m_entries.size());
}

void WebBackForwardList::setItemsAsRestoredFromSession()
{
    setItemsAsRestoredFromSessionIf([](WebBackForwardListItem&) {
        return true;
    });
}

void WebBackForwardList::setItemsAsRestoredFromSessionIf(NOESCAPE const Function<bool(WebBackForwardListItem&)>& functor)
{
    for (auto& entry : m_entries) {
        if (functor(entry))
            entry->setWasRestoredFromSession();
    }
}

void WebBackForwardList::didRemoveItem(WebBackForwardListItem& backForwardListItem)
{
    backForwardListItem.wasRemovedFromBackForwardList();

    protect(m_page)->backForwardRemovedItem(backForwardListItem.mainFrameItem().identifier());

#if PLATFORM(COCOA) || PLATFORM(GTK)
    backForwardListItem.setSnapshot(nullptr);
#endif
}

std::pair<RefPtr<WebBackForwardListItem>, size_t> WebBackForwardList::itemStartingAtIndexSkippingItemsAddedByJSWithoutUserGesture(NavigationDirection direction, size_t startingIndex, LogSkippedItems logSkippedItems) const
{
    if (direction == NavigationDirection::Backward && !startingIndex)
        return { nullptr, 0 };

    auto delta = direction == NavigationDirection::Backward ? -1 : 1;
    size_t itemIndex = startingIndex + delta;

    if (itemIndex >= m_entries.size())
        return { nullptr, 0 };

    auto startingItem = itemAtIndexWithoutSkipping(startingIndex);
    RELEASE_ASSERT(startingItem.first);

    auto item = itemAtIndexWithoutSkipping(itemIndex);

#if PLATFORM(COCOA)
    if (!linkedOnOrAfterSDKWithBehavior(SDKAlignedBehavior::UIBackForwardSkipsHistoryItemsWithoutUserGesture))
        return item;
#endif

    if (!item.first)
        return item;

    // For example:
    // A -> A#a (no userInteraction) -> B -> B#a (no user interaction) -> B#b (no user interaction)
    // If we're on B and navigate back, we don't want to skip anything and load A#a.
    // However, if we're on A and navigate forward, we do want to skip items and end up on B#b.
    // The forward logic comes later.
    if (direction == NavigationDirection::Backward && !startingItem.first->wasCreatedByJSWithoutUserInteraction())
        return item;

    // If every item from this point back to the start of the list was created by JS without user interaction,
    // we ignore them all.
    if (direction == NavigationDirection::Backward && startingItem.first->wasCreatedByJSWithoutUserInteraction()) {
        auto innerItem = item;
        while (innerItem.first->wasCreatedByJSWithoutUserInteraction()) {
            if (innerItem.second)
                innerItem = itemAtIndexWithoutSkipping(innerItem.second - 1);
            else
                return { };
            ASSERT(innerItem.first);
        }
    }

    // For example:
    // Yahoo -> Yahoo#a (no userInteraction) -> Google -> Google#a (no user interaction) -> Google#b (no user interaction)
    // If we are on Google#b and navigate backwards, we want to skip over Google#a and Google, to end up on Yahoo#a.
    // If we are on Yahoo#a and navigate forwards, we want to skip over Google and Google#a, to end up on Google#b.
    auto originalitem = item;
    while (item.first->wasCreatedByJSWithoutUserInteraction()) {
        itemIndex += delta;
        item = itemAtIndexWithoutSkipping(itemIndex);
        if (!item.first) {
            // If there are no more back items that ever had a user gesture, then we should not enable going back.
            // This happens when e.g. a new window is created by JavaScript then client redirects occur that create
            // a sequence of history items, each without user interaction.
            if (logSkippedItems == LogSkippedItems::Yes)
                RELEASE_LOG(Loading, "UI Navigation is disabling going back because no more WebBackForwardListItem items in the back list had user interaction");
            return { };
        }

        if (logSkippedItems == LogSkippedItems::Yes)
            RELEASE_LOG(Loading, "UI Navigation is skipping a WebBackForwardListItem because it was added by JavaScript without user interaction");
    }

    // We are now on the next item that has user interaction.
    ASSERT(!item.first->wasCreatedByJSWithoutUserInteraction());

    if (direction == NavigationDirection::Backward) {
        // If going backwards, skip over next item with user iteraction since this is the one the user
        // thinks they're on. But if the user-gesture item is at the start of history, there is nothing
        // to skip to — the item itself must be the destination.
        if (!itemIndex)
            return item;
        --itemIndex;
        item = itemAtIndexWithoutSkipping(itemIndex);
        if (!item.first)
            return originalitem;
        if (logSkippedItems == LogSkippedItems::Yes)
            RELEASE_LOG(Loading, "UI Navigation is skipping a WebBackForwardListItem that has user interaction because we started on an item that didn't have interaction");
    } else {
        // If going forward and there are items that we created by JS without user interaction, move forward to the last
        // one in the series.
        auto nextItem = itemAtIndexWithoutSkipping(itemIndex + 1);
        while (nextItem.first && nextItem.first->wasCreatedByJSWithoutUserInteraction())
            item = std::exchange(nextItem, itemAtIndexWithoutSkipping(++itemIndex));
    }
    return item;
}

RefPtr<WebBackForwardListItem> WebBackForwardList::goBackItemSkippingItemsWithoutUserGesture() const
{
    if (!m_currentIndex || !*m_currentIndex)
        return nullptr;
    return itemStartingAtIndexSkippingItemsAddedByJSWithoutUserGesture(NavigationDirection::Backward, *m_currentIndex).first;
}

RefPtr<WebBackForwardListItem> WebBackForwardList::goForwardItemSkippingItemsWithoutUserGesture() const
{
    if (!m_currentIndex || *m_currentIndex >= m_entries.size())
        return nullptr;
    return itemStartingAtIndexSkippingItemsAddedByJSWithoutUserGesture(NavigationDirection::Forward, *m_currentIndex).first;
}

bool WebBackForwardList::canGoToItemAtIndexSkippingItemsWithoutUserGesture(size_t index) const
{
    // Ask the skipping logic whether going back from the next item or forward from the previous item stops on this one.
    // Navigations from items farther away go to it only if one of these does.
    RefPtr item = m_entries[index].ptr();
    if (index + 1 < m_entries.size() && itemStartingAtIndexSkippingItemsAddedByJSWithoutUserGesture(NavigationDirection::Backward, index + 1, LogSkippedItems::No).first == item)
        return true;
    return index && itemStartingAtIndexSkippingItemsAddedByJSWithoutUserGesture(NavigationDirection::Forward, index - 1, LogSkippedItems::No).first == item;
}

NODELETE static inline void setBackForwardItemIdentifier(FrameState& frameState, BackForwardItemIdentifier itemID)
{
    frameState.itemID = itemID;
    for (auto& child : frameState.children)
        setBackForwardItemIdentifier(child, itemID);
}

RefPtr<FrameState> WebBackForwardList::completeFrameStateForNavigation(WebProcessProxy& process, WebPageProxy& page, Ref<FrameState>&& navigatedFrameState)
{
    RefPtr currentItem = this->currentItem();
    if (!currentItem)
        return navigatedFrameState;

    auto navigatedFrameID = navigatedFrameState->frameID;
    if (!navigatedFrameID || !navigatedFrameState->itemID)
        return navigatedFrameState;

    Ref mainFrameItem = currentItem->mainFrameItem();
    RefPtr existingFrameItem = mainFrameItem->childItemForFrameID(*navigatedFrameID);
    if (!existingFrameItem)
        return navigatedFrameState;

    bool isSameDocumentNavigation = navigatedFrameState->documentSequenceNumber
        && existingFrameItem->frameState().documentSequenceNumber == navigatedFrameState->documentSequenceNumber;
    if (!isSameDocumentNavigation && mainFrameItem->frameID() == navigatedFrameID)
        return navigatedFrameState;

    Ref frameState = currentItem->copyMainFrameStateWithChildren();
    setBackForwardItemIdentifier(frameState, *navigatedFrameState->itemID);
    if (isSameDocumentNavigation) {
        if (!mergeFrameStateForSameDocumentNavigationImpl(frameState, WTF::move(navigatedFrameState), process, page))
            return nullptr;
    } else
        frameState->replaceChildFrameState(WTF::move(navigatedFrameState));
    return frameState;
}

#define MESSAGE_CHECK(process, assertion) MESSAGE_CHECK_BASE(assertion, process->connection())
#define MESSAGE_CHECK_COMPLETION(process, assertion, completion) MESSAGE_CHECK_COMPLETION_BASE(assertion, process->connection(), completion)
#define MESSAGE_CHECK_WITH_RETURN_VALUE(process, assertion, returnValue) MESSAGE_CHECK_WITH_RETURN_VALUE_BASE(assertion, process->connection(), returnValue)

void WebBackForwardList::backForwardAddItem(IPC::Connection& connection, Ref<FrameState>&& navigatedFrameState)
{
    if (RefPtr webPageProxy = m_page.get())
        backForwardAddItemShared(connection, WTF::move(navigatedFrameState), protect(webPageProxy->browsingContextGroup()));
}

static constexpr unsigned maxFrameStateDepthForMessageCheck = WebCore::Page::maxFrameDepth;

static bool messageCheckItemURLs(Ref<FrameState>& frameState, Ref<WebProcessProxy>& process, unsigned depth = 0)
{
    MESSAGE_CHECK_WITH_RETURN_VALUE(process, depth < maxFrameStateDepthForMessageCheck, false);

    URL itemURL { frameState->urlString.impl() };
    URL itemOriginalURL { frameState->originalURLString.impl() };
#if PLATFORM(COCOA)
    if (linkedOnOrAfterSDKWithBehavior(SDKAlignedBehavior::PushStateFilePathRestriction)
#if PLATFORM(MAC)
        && !WTF::MacApplication::isMimeoPhotoProject() // rdar://112445672.
#endif // PLATFORM(MAC)
    ) {
#endif // PLATFORM(COCOA)
        MESSAGE_CHECK_WITH_RETURN_VALUE(process, !itemURL.protocolIsFile() || process->wasPreviouslyApprovedFileURL(itemURL), false);
        MESSAGE_CHECK_WITH_RETURN_VALUE(process, !itemOriginalURL.protocolIsFile() || process->wasPreviouslyApprovedFileURL(itemOriginalURL), false);
#if PLATFORM(COCOA)
    }
#endif

    for (auto& child : frameState->children) {
        if (!messageCheckItemURLs(child, process, depth + 1))
            return false;
    }
    return true;
}

void WebBackForwardList::backForwardAddItemShared(IPC::Connection& connection, Ref<FrameState>&& navigatedFrameState, BrowsingContextGroup& browsingContextGroup)
{
    Ref process = WebProcessProxy::fromConnection(connection);

    MESSAGE_CHECK(process, !navigatedFrameState->itemID || navigatedFrameState->itemID->processIdentifier() == process->coreProcessIdentifier());
    MESSAGE_CHECK(process, !navigatedFrameState->frameItemID || navigatedFrameState->frameItemID->processIdentifier() == process->coreProcessIdentifier());

    if (!messageCheckItemURLs(navigatedFrameState, process))
        return;

    WebBackForwardListFrameItem::setHostingSite(navigatedFrameState, process, browsingContextGroup);

    RefPtr targetFrame = WebFrameProxy::webFrame(navigatedFrameState->frameID);
    if (targetFrame) {
        MESSAGE_CHECK(process, targetFrame->page() == m_page.get());
        if (targetFrame->isPendingInitialHistoryItem()) {
            targetFrame->setIsPendingInitialHistoryItem(false);
            if (RefPtr parent = targetFrame->parentFrame()) {
                // The child now has the identifier of the item it was added to. Updates from the frame's process have to
                // carry it to find the child.
                auto frameItemID = navigatedFrameState->frameItemID;
                if (auto itemID = addChildItem(parent->frameID(), WTF::move(navigatedFrameState)); itemID && frameItemID)
                    process->send(Messages::WebFrame::DidAddHistoryItemToBackForwardItem(*frameItemID, *itemID), targetFrame->frameID());
            }
            return;
        }
    } else
        return;

    if (RefPtr webPageProxy = m_page.get()) {
        auto navigatedFrameID = navigatedFrameState->frameID;
        RefPtr frameState = completeFrameStateForNavigation(process, *webPageProxy, WTF::move(navigatedFrameState));
        if (!frameState)
            return;
        Ref item = WebBackForwardListItem::create(frameState.releaseNonNull(), webPageProxy->identifier(), navigatedFrameID, &browsingContextGroup);
        item->setResourceDirectoryURL(webPageProxy->currentResourceDirectoryURL());
        auto enhancedSecurity = process->enhancedSecurity();
        if (!targetFrame->isMainFrame() && webPageProxy->preferences().siteIsolationSharedProcessEnhancedSecurityEnabled()) {
            if (RefPtr mainFrame = webPageProxy->mainFrame())
                enhancedSecurity = mainFrame->process().enhancedSecurity();
        }
        item->setEnhancedSecurity(enhancedSecurity);
        addItem(WTF::move(item));
    }
}

void WebBackForwardList::backForwardSetChildItem(IPC::Connection& connection, BackForwardFrameItemIdentifier frameItemID, Ref<FrameState>&& frameState)
{
    Ref process = WebProcessProxy::fromConnection(connection);
    if (!messageCheckItemURLs(frameState, process))
        return;

    RefPtr item = currentItem();
    if (!item)
        return;

    if (RefPtr page = m_page)
        WebBackForwardListFrameItem::setHostingSite(frameState, process, protect(page->browsingContextGroup()));

    if (RefPtr frameItem = WebBackForwardListFrameItem::itemForID(item->identifier(), frameItemID))
        frameItem->setChild(WTF::move(frameState));
}

void WebBackForwardList::backForwardClearChildren(BackForwardItemIdentifier itemID, BackForwardFrameItemIdentifier frameItemID)
{
    if (RefPtr frameItem = WebBackForwardListFrameItem::itemForID(itemID, frameItemID))
        frameItem->clearChildren();
}

void WebBackForwardList::backForwardUpdateItem(IPC::Connection& connection, Ref<FrameState>&& frameState)
{
    Ref process = WebProcessProxy::fromConnection(connection);

    // In the case of a process swap, the `backForwardUpdateItem` message can be received from the old process,
    // and therefore present an unexpected file: URL.
    // We can safely skip the message check in these cases.
    if (!m_handlingProvisionalMessage && !messageCheckItemURLs(frameState, process))
        return;

    RefPtr frameItem = frameState->itemID && frameState->frameItemID ? WebBackForwardListFrameItem::itemForID(*frameState->itemID, *frameState->frameItemID) : nullptr;
    if (!frameItem)
        return;

    RefPtr item = frameItem->backForwardListItem();
    if (!item)
        return;

    if (RefPtr webPageProxy = m_page.get()) {
        MESSAGE_CHECK(process, webPageProxy->identifier() == item->pageID() && frameState->itemID == item->identifier());

        auto oldFrameID = frameItem->frameID();
        WebBackForwardListFrameItem::setHostingSite(frameState, process, protect(webPageProxy->browsingContextGroup()));
        frameItem->updateFrameStatePayload(WTF::move(frameState));
        auto newFrameID = frameItem->frameID();

        if (oldFrameID && newFrameID && oldFrameID != newFrameID)
            updateFrameIdentifier(*oldFrameID, *newFrameID);

        webPageProxy->updateCanGoBackAndForward();
    }
}

void WebBackForwardList::updateFrameIdentifier(FrameIdentifier oldFrameID, FrameIdentifier newFrameID)
{
    for (auto& entry : m_entries)
        entry->updateFrameID(oldFrameID, newFrameID);
}

void WebBackForwardList::replaceFrameStateForChild(WebBackForwardListItem& item, WebCore::FrameIdentifier frameID, Ref<FrameState>&& newFrameState)
{
    RefPtr targetFrameItem = item.mainFrameItem().childItemForFrameID(frameID);
    if (!targetFrameItem)
        return;

    targetFrameItem->updateFrameStatePayload(WTF::move(newFrameState));
}

void WebBackForwardList::backForwardGoToItem(IPC::Connection& connection, BackForwardItemIdentifier itemID)
{
    // On process swap, we tell the previous process to ignore the load, which causes it to restore its current back forward item to its previous
    // value. Since the load is really going on in a new provisional process, we want to ignore such requests from the committed process.
    // The first message naming the target of a main frame traversal the UI process dispatched to the sender is that
    // traversal's answer, not such a restore, so accept it even with a provisional page.
    if (RefPtr webPageProxy = m_page.get()) {
        bool answersDispatchedTraversal = webPageProxy->takeCursorMoveForDispatchedTraversal(connection, itemID);
        if (webPageProxy->hasProvisionalPage() && !answersDispatchedTraversal)
            return;
    }

    backForwardGoToItemShared(connection, itemID);
}

void WebBackForwardList::backForwardListContainsItem(WebCore::BackForwardItemIdentifier itemID, CompletionHandler<void(bool)>&& completionHandler)
{
    completionHandler(itemForID(itemID));
}

void WebBackForwardList::backForwardGoToItemShared(IPC::Connection& connection, BackForwardItemIdentifier itemID)
{
    if (RefPtr webPageProxy = m_page.get())
        MESSAGE_CHECK_BASE(!WebKit::isInspectorPage(*webPageProxy), connection);

    RefPtr item = itemForID(itemID);
    if (!item)
        return;

    // A stale/duplicate BackForwardGoToItem from an earlier split-traversal leg can arrive after the
    // index already advanced to a later leg's destination; ignore an index move opposite to the
    // in-flight traversal direction so it cannot clobber the current item back (webkit.org/b/318728).
    if (RefPtr page = m_page.get(); page && m_currentIndex) {
        if (int32_t direction = page->inFlightTraversalDirection()) {
            size_t targetIndex = m_entries.findIf([&](auto& entry) {
                return entry.ptr() == item.get();
            });
            if (targetIndex != notFound) {
                bool movesForward = targetIndex > *m_currentIndex;
                bool movesBackward = targetIndex < *m_currentIndex;
                if ((direction < 0 && movesForward) || (direction > 0 && movesBackward))
                    return;
            }
        }
    }

    goToItem(*item);
}

// Not a message check: a subframe process may name the main frame, which it does not host, and a
// frame can be destroyed while a synchronous request naming it is in flight.
static RefPtr<WebFrameProxy> frameOnPage(FrameIdentifier frameID, WebPageProxy& page)
{
    RefPtr frame = WebFrameProxy::webFrame(frameID);
    if (!frame || frame->page() != &page)
        return nullptr;
    return frame;
}

void WebBackForwardList::backForwardAllItems(IPC::Connection& connection, FrameIdentifier frameID, CompletionHandler<void(Vector<Ref<FrameState>>&&)>&& completionHandler)
{
    RefPtr page = m_page.get();
    if (!page || !frameOnPage(frameID, *page))
        return completionHandler({ });

    auto frameItems = WTF::compactMap(entries(), [frameID](const auto& item) -> RefPtr<WebBackForwardListFrameItem> {
        return item->mainFrameItem().childItemForFrameID(frameID);
    });

    Ref process = WebProcessProxy::fromConnection(connection);
    completionHandler(WTF::map(WTF::move(frameItems), [&](const auto& frameItem) {
        return frameItem->copyFrameStateWithChildrenForProcess(*page, process);
    }));
}

void WebBackForwardList::backForwardItemAtIndexForWebContent(IPC::Connection& connection, int32_t delta, FrameIdentifier frameID, CompletionHandler<void(RefPtr<FrameState>&&)>&& completionHandler)
{
    MESSAGE_CHECK_COMPLETION_BASE(delta != std::numeric_limits<int32_t>::min(), connection, completionHandler(nullptr));

    RefPtr page = m_page.get();
    if (!page)
        return completionHandler(nullptr);

    RefPtr frame = frameOnPage(frameID, *page);
    if (!frame)
        return completionHandler(nullptr);

    RefPtr item = itemAtDeltaFromCurrentIndex(delta, AllowSkippingBackForwardItems::No);
    if (!item)
        return completionHandler(nullptr);

    Ref process = WebProcessProxy::fromConnection(connection);
    if (RefPtr frameItem = item->mainFrameItem().childItemForFrameID(frameID))
        return completionHandler(frameItem->copyFrameStateWithChildrenForProcess(*page, process));

    // Entries can lack the main frame's current ID (after session restore or a process swap).
    if (!frame->isMainFrame())
        return completionHandler(nullptr);

    completionHandler(protect(item->mainFrameItem())->copyFrameStateWithChildrenForProcess(*page, process));
}

void WebBackForwardList::backForwardListCounts(CompletionHandler<void(WebBackForwardListCounts&&)>&& completionHandler)
{
    completionHandler(rawCounts());
}

RefPtr<FrameState> WebBackForwardList::findFrameStateInItem(WebCore::BackForwardItemIdentifier itemID, WebCore::FrameIdentifier parentFrameID, WebCore::FrameIdentifier childFrameID, uint64_t childFrameIndex, const String& childFrameName)
{
    RefPtr targetItem = itemForID(itemID);
    if (!targetItem)
        return nullptr;

    RefPtr parentFrameItem = targetItem->mainFrameItem().childItemForFrameID(parentFrameID);
    if (!parentFrameItem) {
        // FIXME: After session restore, the back/forward list's frame identifiers don't match
        // the current WebView's frames because the original identifiers are unavailable.
        // Fall back to the mainFrameItem if the parentFrameID isn't found.
        // This only works correctly for direct children of the main frame; nested frames
        // (e.g., subframe > nestedframe) will get the wrong FrameState.
        parentFrameItem = &targetItem->mainFrameItem();
    }

    RefPtr childFrameItem = parentFrameItem->childItemForFrameID(childFrameID);
    if (!childFrameItem) {
        // The identifier is absent after session restore or cross-site child-frame recreation
        if (childFrameName.isEmpty())
            childFrameItem = parentFrameItem->childItemAtIndex(childFrameIndex);
        else
            childFrameItem = parentFrameItem->childItemForFrameName(childFrameName);
        if (!childFrameItem)
            return nullptr;
    }

    return &childFrameItem->frameState();
}

String WebBackForwardList::loggingString() const
{
    StringBuilder builder;

    String currentIndexString = m_currentIndex ? String::number(*m_currentIndex) : String::number(-1);
    builder.append("\nWebBackForwardList 0x"_s, hex(reinterpret_cast<uintptr_t>(this)), " - "_s, m_entries.size(), " entries, currentIndex is "_s, currentIndexString, "\n"_s);

    for (size_t i = 0; i < m_entries.size(); ++i) {
        Ref entry = m_entries[i];
        String itemIdentifier = entry->identifier().loggingString();
        auto entryString = entry->loggingString();
        builder.append(String::number(i), " - ItemID:"_s, itemIdentifier, ", "_s, entryString);
    }

    return builder.toString();
}

void WebBackForwardList::didReceiveProvisionalMessage(IPC::Connection& connection, IPC::Decoder& decoder)
{
    SetForScope scope(m_handlingProvisionalMessage, true);
    didReceiveMessage(connection, decoder);
}

#else // ENABLE(BACK_FORWARD_LIST_SWIFT)

WebBackForwardListWrapper::WebBackForwardListWrapper(WebPageProxy& webPageProxy)
    : m_impl(WTF::makeUniqueWithoutFastMallocCheck<WebBackForwardList>(WebBackForwardList::init(webPageProxy)))
    , m_messageForwarder(m_impl->getMessageReceiver())
{
}

WebBackForwardListWrapper::~WebBackForwardListWrapper() = default;

WebBackForwardListMessageForwarder& WebBackForwardListWrapper::messageReceiver() const
{
    return m_messageForwarder.get();
}

RefPtr<WebBackForwardListItem> WebBackForwardListWrapper::currentItem() const
{
    return m_impl->currentItem();
}

RefPtr<WebBackForwardListItem> WebBackForwardListWrapper::backItem() const
{
    return m_impl->backItem();
}

RefPtr<WebBackForwardListItem> WebBackForwardListWrapper::forwardItem() const
{
    return m_impl->forwardItem();
}

RefPtr<WebBackForwardListItem> WebBackForwardListWrapper::itemAtDeltaFromCurrentIndex(int index, AllowSkippingBackForwardItems allowSkipping) const
{
    return m_impl->itemAtDeltaFromCurrentIndex(index, allowSkipping == AllowSkippingBackForwardItems::Yes ? true : false);
}

unsigned WebBackForwardListWrapper::backListCountForAPI() const
{
    return m_impl->backListCountForAPI();
}

unsigned WebBackForwardListWrapper::forwardListCountForAPI() const
{
    return m_impl->forwardListCountForAPI();
}

Ref<API::Array> WebBackForwardListWrapper::backList() const
{
    return backListAsAPIArrayWithLimit(backListCountForAPI());
}

Ref<API::Array> WebBackForwardListWrapper::forwardList() const
{
    return forwardListAsAPIArrayWithLimit(forwardListCountForAPI());
}

Ref<API::Array> WebBackForwardListWrapper::backListAsAPIArrayWithLimit(unsigned limit) const
{
    return m_impl->backListAsAPIArrayWithLimit(limit);
}

Ref<API::Array> WebBackForwardListWrapper::forwardListAsAPIArrayWithLimit(unsigned limit) const
{
    return m_impl->forwardListAsAPIArrayWithLimit(limit);
}

void WebBackForwardListWrapper::removeAllItems()
{
    m_impl->removeAllItems();
}

void WebBackForwardListWrapper::clear()
{
    m_impl->clear();
}

String WebBackForwardListWrapper::loggingString()
{
    return String::fromUTF8WithLatin1Fallback(std::string(m_impl->loggingString()));
}

#endif // ENABLE(BACK_FORWARD_LIST_SWIFT)

} // namespace WebKit

#if ENABLE(BACK_FORWARD_LIST_SWIFT)

WebCore::BackForwardFrameItemIdentifier generateBackForwardFrameItemIdentifier()
{
    return WebCore::BackForwardFrameItemIdentifier::generate();
}

// Workarounds for rdar://171011011
void appendToBackForwardStateItems(Vector<WebKit::BackForwardListItemState>& items, const WebKit::WebBackForwardListItem& entry)
{
    items.append({ entry.copyMainFrameStateWithChildren(), entry.navigatedFrameID() });
}

void setFrameStateBackForwardItemIdentifier(WebKit::FrameState& frameState, const WebCore::BackForwardItemIdentifier& itemID)
{
    frameState.itemID = itemID;
    for (auto& child : frameState.children)
        setFrameStateBackForwardItemIdentifier(child, itemID);
}

bool mergeFrameStateForSameDocumentNavigation(WebKit::FrameState& targetTree, WebKit::FrameState& updatedState, WebKit::WebProcessProxy& process, WebKit::WebPageProxy& page)
{
    return WebKit::mergeFrameStateForSameDocumentNavigationImpl(targetTree, Ref { updatedState }, process, page);
}

Ref<WebKit::WebBackForwardListItem> createItemFromState(const WebKit::BackForwardListItemState& itemState, WebKit::WebPageProxyIdentifier pageIdentifier)
{
    Ref stateCopy = protect(itemState.frameState)->copy();
    setBackForwardItemIdentifiers(stateCopy, WebCore::BackForwardItemIdentifier::generate());
    return WebKit::WebBackForwardListItem::create(WTF::move(stateCopy), pageIdentifier, itemState.navigatedFrameID);
}

Vector<Ref<WebKit::WebBackForwardListItem>> createItemsFromState(const WebKit::BackForwardListState& state, WebKit::WebPageProxyIdentifier pageIdentifier)
{
    Vector<Ref<WebKit::WebBackForwardListItem>> items(ReserveCapacityTag { }, state.items.size());
    for (auto& itemState : borrow(state.items))
        items.append(createItemFromState(itemState, pageIdentifier));
    return items;
}

WebKit::WebBackForwardListItem* itemAtIndexInBackForwardListItemVector(const Vector<Ref<WebKit::WebBackForwardListItem>>& items, size_t index)
{
    return items[index].ptr();
}

size_t frameStateChildCount(const WebKit::FrameState& frameState)
{
    return frameState.children.size();
}

WebKit::FrameState* frameStateChildAtIndex(const WebKit::FrameState& frameState, size_t index)
{
    return frameState.children[index].ptr();
}

unsigned maxFrameStateDepthForMessageCheck()
{
    return WebCore::Page::maxFrameDepth;
}

void sendDidAddHistoryItemToBackForwardItem(WebKit::WebProcessProxy& process, WebCore::FrameIdentifier frameID, const WebKit::FrameState& frameState, const WebCore::BackForwardItemIdentifier& itemID)
{
    if (auto& frameItemID = frameState.frameItemID)
        process.send(Messages::WebFrame::DidAddHistoryItemToBackForwardItem(*frameItemID, itemID), frameID);
}

#endif // ENABLE(BACK_FORWARD_LIST_SWIFT)
