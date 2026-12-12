/*
 * Copyright (C) 2019 Apple Inc. All rights reserved.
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
#include "WebBackForwardCache.h"

#include "Logging.h"
#include "SuspendedPageProxy.h"
#include "WebBackForwardCacheEntry.h"
#include "WebBackForwardListFrameItem.h"
#include "WebBackForwardListItem.h"
#include "WebFrameProxy.h"
#include "WebPageProxy.h"
#include "WebProcessMessages.h"
#include "WebProcessPool.h"
#include "WebProcessProxy.h"
#include "WebsiteDataStore.h"
#include <wtf/TZoneMallocInlines.h>

namespace WebKit {

WTF_MAKE_TZONE_ALLOCATED_IMPL(WebBackForwardCache);

WebBackForwardCache::WebBackForwardCache(WebProcessPool& processPool)
    : m_processPool(processPool)
{
}

WebBackForwardCache::~WebBackForwardCache()
{
    clear();
}

void WebBackForwardCache::ref() const
{
    m_processPool->ref();
}

void WebBackForwardCache::deref() const
{
    m_processPool->deref();
}

inline void WebBackForwardCache::removeOldestEntry()
{
    ASSERT(!m_itemsWithCachedPage.computeIsEmpty());
    if (RefPtr item = m_itemsWithCachedPage.tryTakeFirst())
        item->setBackForwardCacheEntry(nullptr);
}

void WebBackForwardCache::setCapacity(WebProcessPool& pool, unsigned capacity)
{
    if (m_capacity == capacity)
        return;

    m_capacity = capacity;
    while (size() > capacity)
        removeOldestEntry();

    pool.sendToAllProcesses(Messages::WebProcess::SetBackForwardCacheCapacity(m_capacity));
}

unsigned WebBackForwardCache::size() const
{
    return m_itemsWithCachedPage.computeSize();
}

void WebBackForwardCache::addEntry(WebBackForwardListItem& item, Ref<WebBackForwardCacheEntry>&& backForwardCacheEntry)
{
    ASSERT(capacity());

    if (item.backForwardCacheEntry()) {
        ASSERT(m_itemsWithCachedPage.contains(item));
        m_itemsWithCachedPage.remove(item);
    }

    item.setBackForwardCacheEntry(WTF::move(backForwardCacheEntry));
    m_itemsWithCachedPage.add(item);

    if (size() > capacity())
        removeOldestEntry();
    ASSERT(size() <= capacity());

    RELEASE_LOG(BackForwardCache, "WebBackForwardCache::addEntry: item=%s, hasSuspendedPage=%d, size=%u/%u", makeUTF8CString(item.identifier().toString()), !!item.suspendedPage(), size(), capacity());
}

void WebBackForwardCache::addEntry(WebBackForwardListItem& item, Ref<SuspendedPageProxy>&& suspendedPage)
{
    auto coreProcessIdentifier = suspendedPage->process().coreProcessIdentifier();

    // Share the SuspendedPageProxy with existing entries of the same page in the same process.
    // When a process is suspended, ALL items of that page cached in that process need access
    // to the SuspendedPageProxy to unsuspend it during back/forward navigation. Entries of other
    // pages are left alone: their suspended pages belong to those pages.
    for (RefPtr otherItem : m_itemsWithCachedPage) {
        if (otherItem->pageID() != item.pageID())
            continue;
        if (RefPtr entry = otherItem->backForwardCacheEntryForProcess(coreProcessIdentifier); entry && !entry->suspendedPage())
            entry->setSuspendedPage(suspendedPage.copyRef());
    }

    addEntry(item, WebBackForwardCacheEntry::create(*this, item.identifier(), item.mainFrameItem().identifier(), coreProcessIdentifier, WTF::move(suspendedPage)));
}

void WebBackForwardCache::addEntry(WebBackForwardListItem& item, WebCore::ProcessIdentifier processIdentifier)
{
    addEntry(item, WebBackForwardCacheEntry::create(*this, item.identifier(), item.mainFrameItem().identifier(), WTF::move(processIdentifier), nullptr));
}

void WebBackForwardCache::removeEntry(WebBackForwardListItem& item)
{
    ASSERT(m_itemsWithCachedPage.contains(item));
    m_itemsWithCachedPage.remove(item);
    RELEASE_LOG(BackForwardCache, "WebBackForwardCache::removeEntry: item=%s, size=%u/%u", makeUTF8CString(item.identifier().toString()), size(), capacity());
    item.setBackForwardCacheEntry(nullptr); // item may be dead after this call.
}

void WebBackForwardCache::removeEntry(SuspendedPageProxy& suspendedPage)
{
    removeEntriesMatching([&suspendedPage](auto& item) {
        return item.suspendedPage() == &suspendedPage;
    });
}

void WebBackForwardCache::removeEntriesForFrameItem(WebPageProxyIdentifier pageID, WebCore::BackForwardFrameItemIdentifier frameItemID)
{
    removeEntriesMatching([&](auto& item) {
        RefPtr entry = item.backForwardCacheEntry();
        return item.pageID() == pageID && entry && entry->backForwardFrameItemID() == frameItemID;
    });
}

Ref<SuspendedPageProxy> WebBackForwardCache::takeSuspendedPage(WebBackForwardListItem& item)
{
    RELEASE_LOG(BackForwardCache, "WebBackForwardCache::takeSuspendedPage: item=%s", makeUTF8CString(item.identifier().toString()));

    ASSERT(m_itemsWithCachedPage.contains(item));
    ASSERT(item.backForwardCacheEntry());

    auto processIdentifier = item.backForwardCacheEntry()->processIdentifier();
    Ref suspendedPage = protect(item.backForwardCacheEntry())->takeSuspendedPage();

    // If we are unsuspending this page for an earlier document in the same process,
    // detach the suspended document's child frames so they move onto its own cache entry
    // instead of remaining attached to the reused main frame.
    auto suspendedFrameItemID = suspendedPage->suspendedFrameItemID();
    Vector<Ref<WebFrameProxy>> childFramesOfSuspendedDocument;
    if (!suspendedPage->isClosed() && suspendedFrameItemID && *suspendedFrameItemID != item.mainFrameItem().identifier())
        childFramesOfSuspendedDocument = suspendedPage->takeChildFramesOfSuspendedDocument();

    // Clear SuspendedPageProxy from other entries of the same page in the same process.
    // The process is about to be unsuspended, so these entries become
    // regular in-process BFCache entries. Entries of other pages keep their
    // suspended pages: unsuspending this page does not restore those.
    for (RefPtr otherItem : m_itemsWithCachedPage) {
        if (otherItem.get() == &item || otherItem->pageID() != item.pageID())
            continue;
        if (RefPtr entry = otherItem->backForwardCacheEntryForProcess(processIdentifier); entry && entry->suspendedPage() == suspendedPage.ptr()) {
            entry->clearSuspendedPage();
            if (!childFramesOfSuspendedDocument.isEmpty() && entry->backForwardFrameItemID() == suspendedFrameItemID)
                entry->setCachedChildren(std::exchange(childFramesOfSuspendedDocument, { }));
        }
    }

    removeEntry(item);
    return suspendedPage;
}

void WebBackForwardCache::removeEntriesForProcess(WebProcessProxy& process)
{
    removeEntriesMatching([processIdentifier = process.coreProcessIdentifier()](auto& entry) {
        ASSERT(entry.backForwardCacheEntry());

        // Check main process (existing behavior).
        if (entry.backForwardCacheEntry()->processIdentifier() == processIdentifier)
            return true;

        // Check subframe processes (multi-process BFCache).
        if (RefPtr suspendedPage = entry.suspendedPage()) {
            if (suspendedPage->hasSubframeInProcess(processIdentifier)) {
                RELEASE_LOG(ProcessSwapping, "WebBackForwardCache::removeEntriesForProcess: subframe process terminated while in BFCache, invalidating cache entry");
                return true;
            }
        }

        // Check iframe processes referenced by cached WebFrameProxys (UI-driven
        // same-site BFCache with cross-site iframes).
        if (RefPtr cacheEntry = entry.backForwardCacheEntry()) {
            if (cacheEntry->referencesIframeProcess(processIdentifier)) {
                RELEASE_LOG(ProcessSwapping, "WebBackForwardCache::removeEntriesForProcess: iframe process terminated while in BFCache, invalidating cache entry");
                return true;
            }
        }
        return false;
    });
}

void WebBackForwardCache::removeEntriesForSession(PAL::SessionID sessionID)
{
    removeEntriesMatching([sessionID](auto& item) {
        RefPtr dataStore = protect(item.backForwardCacheEntry())->process()->websiteDataStore();
        return dataStore && dataStore->sessionID() == sessionID;
    });
}

void WebBackForwardCache::removeEntriesForPage(WebPageProxy& page)
{
    removeEntriesMatching([pageID = page.identifier()](auto& item) {
        return item.pageID() == pageID;
    });
}

void WebBackForwardCache::removeEntriesForPageAndProcess(WebPageProxy& page, WebProcessProxy& process)
{
    removeEntriesMatching([pageID = page.identifier(), processIdentifier = process.coreProcessIdentifier()](auto& item) {
        ASSERT(item.backForwardCacheEntry());
        return item.pageID() == pageID && item.backForwardCacheEntry()->processIdentifier() == processIdentifier;
    });
}

void WebBackForwardCache::removeEntriesForPageAndBrowsingContextGroup(WebPageProxy& page, BrowsingContextGroup& group)
{
    removeEntriesMatching([pageID = page.identifier(), &group](auto& item) {
        RefPtr suspendedPage = item.suspendedPage();
        return item.pageID() == pageID && suspendedPage && &suspendedPage->browsingContextGroup() == &group;
    });
}

void WebBackForwardCache::removeEntriesMatching(NOESCAPE const Function<bool(WebBackForwardListItem&)>& matches)
{
    Vector<Ref<WebBackForwardListItem>> itemsWithEntriesToClear;
    for (Ref item : m_itemsWithCachedPage) {
        if (matches(item))
            itemsWithEntriesToClear.append(WTF::move(item));
    }
    for (Ref item : itemsWithEntriesToClear) {
        // Clearing the BackForwardCache entry can destroy its SuspendedPageProxy, whose teardown
        // can re-enter WebBackForwardCache and mutate m_itemsWithCachedPage, so remove before clearing.
        m_itemsWithCachedPage.remove(item.get());
        item->setBackForwardCacheEntry(nullptr);
    }
}

void WebBackForwardCache::clear()
{
    RELEASE_LOG(BackForwardCache, "WebBackForwardCache::clear");
    auto itemsWithCachedPage = WTF::move(m_itemsWithCachedPage);
    for (Ref item : itemsWithCachedPage)
        item->setBackForwardCacheEntry(nullptr);
}

void WebBackForwardCache::pruneToSize(unsigned newSize)
{
    RELEASE_LOG(BackForwardCache, "WebBackForwardCache::pruneToSize(%u)", newSize);
    while (size() > newSize)
        removeOldestEntry();
}

} // namespace WebKit.
