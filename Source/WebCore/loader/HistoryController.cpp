/*
 * Copyright (C) 2006-2025 Apple Inc. All rights reserved.
 * Copyright (C) 2008 Nokia Corporation and/or its subsidiary(-ies)
 * Copyright (C) 2008, 2009 Torch Mobile Inc. All rights reserved. (http://www.torchmobile.com/)
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions
 * are met:
 *
 * 1.  Redistributions of source code must retain the above copyright
 *     notice, this list of conditions and the following disclaimer. 
 * 2.  Redistributions in binary form must reproduce the above copyright
 *     notice, this list of conditions and the following disclaimer in the
 *     documentation and/or other materials provided with the distribution. 
 * 3.  Neither the name of Apple Inc. ("Apple") nor the names of
 *     its contributors may be used to endorse or promote products derived
 *     from this software without specific prior written permission. 
 *
 * THIS SOFTWARE IS PROVIDED BY APPLE AND ITS CONTRIBUTORS "AS IS" AND ANY
 * EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED
 * WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
 * DISCLAIMED. IN NO EVENT SHALL APPLE OR ITS CONTRIBUTORS BE LIABLE FOR ANY
 * DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES
 * (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES;
 * LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND
 * ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF
 * THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

#include "config.h"
#include "HistoryController.h"
#include "LocalFrameInlines.h"

#include "BackForwardCache.h"
#include "BackForwardController.h"
#include "CachedPage.h"
#include "DocumentInlines.h"
#include "DocumentLoader.h"
#include "DocumentPage.h"
#include "DocumentView.h"
#include "DocumentWindow.h"
#include "FrameLoader.h"
#include "FrameLoaderStateMachine.h"
#include "FrameTree.h"
#include "HTMLObjectElement.h"
#include "HistoryItem.h"
#include "LocalFrame.h"
#include "LocalFrameLoaderClient.h"
#include "LocalFrameView.h"
#include "Logging.h"
#include "Navigation.h"
#include "NavigationScheduler.h"
#include "Page.h"
#include "ScrollingCoordinator.h"
#include "SerializedScriptValue.h"
#include "Settings.h"
#include "SharedStringHash.h"
#include "ShouldTreatAsContinuingLoad.h"
#include "VisitedLinkStore.h"
#include <WebCore/HTTPStatusCodes.h>
#include <wtf/Borrow.h>
#include <wtf/text/CString.h>
#include <wtf/text/TextStream.h>

#if PLATFORM(COCOA)
#import <wtf/cocoa/RuntimeApplicationChecksCocoa.h>
#endif

namespace WebCore {

static inline void addVisitedLink(Page& page, const URL& url)
{
    protect(page.visitedLinkStore())->addVisitedLink(page, computeSharedStringHash(url.string()));
}

NODELETE static inline bool canRecordHistoryForFrame(const LocalFrame& frame)
{
    auto* page = frame.page();
    if (!page)
        return false;

    if (!page->usesEphemeralSession())
        return true;

    if (auto* document = frame.document())
        return document->settings().allowPrivacySensitiveOperationsInNonPersistentDataStores();

    return false;
}

HistoryController::HistoryController(LocalFrame& frame)
    : m_frame(frame)
    , m_frameLoadComplete(true)
    , m_defersLoading(false)
{
}

HistoryController::~HistoryController() = default;

void HistoryController::ref() const
{
    m_frame->ref();
}

void HistoryController::deref() const
{
    m_frame->deref();
}

void HistoryController::saveScrollPositionAndViewStateToItem(HistoryItem* item)
{
    Ref frame = m_frame.get();
    RefPtr frameView = frame->view();
    if (!item || !frameView)
        return;

    if (frame->document()->backForwardCacheState() != Document::NotInBackForwardCache) {
        item->setScrollPosition(frameView->cachedScrollPosition());
#if PLATFORM(IOS_FAMILY)
        item->setUnobscuredContentRect(frameView->cachedUnobscuredContentRect());
        item->setExposedContentRect(frameView->cachedExposedContentRect());
#endif
    } else {
        item->setScrollPosition(frameView->scrollPosition());
#if PLATFORM(IOS_FAMILY)
        item->setUnobscuredContentRect(frameView->unobscuredContentRect());
        item->setExposedContentRect(frameView->exposedContentRect().raw());
#endif
    }

    RefPtr page = frame->page();
    if (page && frame->isMainFrame()) {
        item->setPageScaleFactor(page->pageScaleFactor() / page->viewScaleFactor());
#if PLATFORM(IOS_FAMILY)
        item->setObscuredInsets(page->obscuredInsets());
#endif
    }

    // FIXME: It would be great to work out a way to put this code in WebCore instead of calling through to the client.
    protect(frame->loader().client())->saveViewStateToItem(*item);

    // Notify clients that the HistoryItem has changed.
    item->notifyChanged();
}

/*
 There is a race condition between the layout and load completion that affects restoring the scroll position.
 We try to restore the scroll position at both the first layout and upon load completion.

 1) If first layout happens before the load completes, we want to restore the scroll position then so that the
 first time we draw the page is already scrolled to the right place, instead of starting at the top and later
 jumping down.  It is possible that the old scroll position is past the part of the doc laid out so far, in
 which case the restore silent fails and we will fix it in when we try to restore on doc completion.
 2) If the layout happens after the load completes, the attempt to restore at load completion time silently
 fails.  We then successfully restore it when the layout happens.
*/
void HistoryController::restoreScrollPositionAndViewState()
{
    Ref frame = m_frame.get();
    RefPtr currentItem = m_currentItem;
    if (!currentItem || !frame->loader().stateMachine().committedFirstRealDocumentLoad())
        return;

    RefPtr view = frame->view();

    // FIXME: There is some scrolling related work that needs to happen whenever a page goes into the
    // back/forward cache and similar work that needs to occur when it comes out. This is where we do the work
    // that needs to happen when we exit, and the work that needs to happen when we enter is in
    // Document::setIsInBackForwardCache(bool). It would be nice if there was more symmetry in these spots.
    // https://bugs.webkit.org/show_bug.cgi?id=98698
    if (view) {
        RefPtr page = frame->page();
        if (page && frame->isMainFrame()) {
            if (RefPtr scrollingCoordinator = page->scrollingCoordinator())
                scrollingCoordinator->frameViewRootLayerDidChange(*view);
        }
    }

    // FIXME: It would be great to work out a way to put this code in WebCore instead of calling
    // through to the client.
    protect(frame->loader().client())->restoreViewState();

#if !PLATFORM(IOS_FAMILY)
    // Don't restore scroll point on iOS as LocalFrameLoaderClient::restoreViewState() does that.
    if (view && !view->wasScrolledByUser()) {
        view->scrollToFocusedElementImmediatelyIfNeeded();

        RefPtr page = frame->page();
        auto desiredScrollPosition = currentItem->shouldRestoreScrollPosition() ? currentItem->scrollPosition() : view->scrollPosition();
        LOG(Scrolling, "HistoryController::restoreScrollPositionAndViewState scrolling to %d,%d", desiredScrollPosition.x(), desiredScrollPosition.y());
        // FIXME: Page scale should be set in the UI process using WebPageProxy.
        if (page && frame->isMainFrame() && currentItem->pageScaleFactor())
            page->setPageScaleFactor(currentItem->pageScaleFactor() * page->viewScaleFactor(), desiredScrollPosition);
        else
            view->setScrollPosition(desiredScrollPosition);

        // If the scroll position doesn't have to be clamped, consider it successfully restored.
        if (frame->isMainFrame()) {
            auto adjustedDesiredScrollPosition = view->adjustScrollPositionWithinRange(desiredScrollPosition);
            if (desiredScrollPosition == adjustedDesiredScrollPosition)
                protect(frame->loader().client())->didRestoreScrollPosition();
        }

    }
#endif
}

void HistoryController::updateBackForwardListForFragmentScroll(WasCreatedByJSWithoutUserInteraction wasCreatedByJSWithoutUserInteraction)
{
    protect(protect(m_frame)->navigationScheduler())->adjustPendingHistoryNavigationForNewBackForwardEntry();
    updateBackForwardListClippedAtTarget(false, wasCreatedByJSWithoutUserInteraction);
}

void HistoryController::saveDocumentState()
{
    // FIXME: Reading this bit of FrameLoader state here is unfortunate.  I need to study
    // this more to see if we can remove this dependency.
    if (m_frame->loader().stateMachine().creatingInitialEmptyDocument())
        return;

    // For a standard page load, we will have a previous item set, which will be used to
    // store the form state.  However, in some cases we will have no previous item, and
    // the current item is the right place to save the state.  One example is when we
    // detach a bunch of frames because we are navigating from a site with frames to
    // another site.  Another is when saving the frame state of a frame that is not the
    // target of the current navigation (if we even decide to save with that granularity).

    // Because of previousItem's "masking" of currentItem for this purpose, it's important
    // that we keep track of the end of a page transition with m_frameLoadComplete.  We
    // leverage the checkLoadComplete recursion to achieve this goal.

    RefPtr item = m_frameLoadComplete ? m_currentItem.get() : m_previousItem.get();
    if (!item)
        return;

    ASSERT(m_frame->document());
    Ref document = *m_frame->document();
    if (item->isCurrentDocument(document) && document->canEverRender()) {
        if (RefPtr documentLoader = document->loader())
            item->setShouldOpenExternalURLsPolicy(documentLoader->shouldOpenExternalURLsPolicyToPropagate());

        LOG(Loading, "WebCoreLoading frame %" PRIu64 ": saving form state to %p", m_frame->frameID().toUInt64(), item.get());
        item->setDocumentState(document->formElementsState());
    }
}

// Walk the frame tree, telling all frames to save their form state into their current
// history item.
void HistoryController::saveDocumentAndScrollState()
{
    Ref frame = m_frame.get();
    for (Ref localFrame : inclusiveDescendantFrames<LocalFrame>(frame)) {
        Ref history = localFrame->loader().history();
        history->saveDocumentState();
        history->saveScrollPositionAndViewStateToItem(protect(history->currentItem()).get());
    }
}

void HistoryController::restoreDocumentState()
{
    switch (m_frame->loader().loadType()) {
    case FrameLoadType::Reload:
    case FrameLoadType::ReloadFromOrigin:
    case FrameLoadType::ReloadExpiredOnly:
    case FrameLoadType::Same:
    case FrameLoadType::MultipartReplace:
        // Not restoring the document state.
        return;
    case FrameLoadType::Back:
    case FrameLoadType::Forward:
    case FrameLoadType::IndexedBackForward:
    case FrameLoadType::RedirectWithLockedBackForwardList:
    case FrameLoadType::Standard:
    case FrameLoadType::NavigationAPIReplace:
        break;
    }

    RefPtr currentItem = m_currentItem;
    if (!currentItem)
        return;
    if (!m_frame->loader().requestedHistoryItem() || (m_frame->loader().requestedHistoryItem()->itemID() != currentItem->itemID()))
        return;
    RefPtr documentLoader = m_frame->loader().documentLoader();
    if (documentLoader->isClientRedirect())
        return;

    documentLoader->setShouldOpenExternalURLsPolicy(currentItem->shouldOpenExternalURLsPolicy());

    LOG(Loading, "WebCoreLoading frame %" PRIu64 ": restoring form state from %p", m_frame->frameID().toUInt64(), currentItem.get());
    protect(m_frame->document())->setStateForNewFormElements(currentItem->documentState());
}

void HistoryController::invalidateCurrentItemCachedPage()
{
    RefPtr currentItem = m_currentItem;
    if (!currentItem)
        return;

    // When we are pre-commit, the currentItem is where any back/forward cache data resides.
    auto cachedPage = BackForwardCache::singleton().take(*currentItem, protect(m_frame->page()).get());
    if (!cachedPage)
        return;

    // FIXME: This is a grotesque hack to fix <rdar://problem/4059059> Crash in RenderFlow::detach
    // Somehow the PageState object is not properly updated, and is holding onto a stale document.
    // Both Xcode and FileMaker see this crash, Safari does not.

    RefPtr cachedPageDocument = cachedPage->document();
    ASSERT(cachedPageDocument == m_frame->document());
    if (cachedPageDocument == m_frame->document()) {
        cachedPageDocument->setBackForwardCacheState(Document::NotInBackForwardCache);
        cachedPage->clear();
    }
}

bool HistoryController::shouldStopLoadingForHistoryItem(HistoryItem& targetItem) const
{
    auto* currentItem = m_currentItem.get();
    if (!currentItem)
        return false;

    // Don't abort the current load unless it's associated with a different document.
    if (currentItem->documentSequenceNumber() == targetItem.documentSequenceNumber())
        return false;

    return true;
}

// Main funnel for navigating to a previous location (back/forward, non-search snap-back)
// This includes recursion to handle loading into framesets properly
void HistoryController::goToItem(HistoryItem& targetItem, FrameLoadType frameLoadType, ShouldTreatAsContinuingLoad shouldTreatAsContinuingLoad, ShouldRestoreFromBackForwardCache shouldRestoreFromBackForwardCache, CompletionHandler<void()>&& completionHandler)
{
    RELEASE_LOG(History, "%p - HistoryController::goToItem: item %p, type=%d", this, &targetItem, static_cast<int>(frameLoadType));

    RefPtr page = m_frame->page();
    if (!page) {
        completionHandler();
        return;
    }

    auto finishGoToItem = [weakThis = WeakPtr { this }, frameLoadType, shouldTreatAsContinuingLoad, shouldRestoreFromBackForwardCache, page, isInSwipeAnimation = page->isInSwipeAnimation(), targetItem = Ref { targetItem }] (ShouldGoToHistoryItem result) {
        RefPtr protectedThis = weakThis.get();
        if (!protectedThis)
            return;

        if (protectedThis->m_policyItem != targetItem.ptr())
            return;

        protectedThis->m_policyItem = nullptr;

        if (result != ShouldGoToHistoryItem::Yes)
            return;

        if (protectedThis->m_defersLoading) {
            protectedThis->m_deferredItem = targetItem.ptr();
            protectedThis->m_deferredFrameLoadType = frameLoadType;
            return;
        }

        page->setIsInSwipeAnimation(isInSwipeAnimation);

        // Set the BF cursor before commit, which lets the user quickly click back/forward again.
        // - plus, it only makes sense for the top level of the operation through the frame tree,
        // as opposed to happening for some/one of the page commits that might happen soon.
        CheckedRef backForward = page->backForward();
        RefPtr currentItem = backForward->currentItem(protectedThis->m_frame->frameID());
        backForward->setCurrentItem(targetItem);

        // First set the provisional item of any frames that are not actually navigating.
        // This must be done before trying to navigate the desired frame, because some
        // navigations can commit immediately (such as about:blank). We must be sure that
        // all frames have provisional items set before the commit.
        protectedThis->recursiveSetProvisionalItem(targetItem, currentItem.get(), ForNavigationAPI::No);

        // Now that all other frames have provisional items, do the actual navigation.
        protectedThis->recursiveGoToItem(targetItem, currentItem.get(), frameLoadType, shouldTreatAsContinuingLoad, shouldRestoreFromBackForwardCache);
    };

    goToItemShared(targetItem, [finishGoToItem = WTF::move(finishGoToItem), completionHandler = WTF::move(completionHandler)](ShouldGoToHistoryItem result) mutable {
        finishGoToItem(result);
        completionHandler();
    }, shouldTreatAsContinuingLoad);
}

struct HistoryController::FrameToNavigate {
    const Ref<LocalFrame> frame;
    const RefPtr<HistoryItem> fromItem;
    const Ref<HistoryItem> toItem;
};

void HistoryController::goToItemForNavigationAPI(HistoryItem& targetItem, FrameLoadType frameLoadType, LocalFrame& triggeringFrame, NavigationAPIMethodTracker* tracker)
{
    RELEASE_LOG(History, "%p - HistoryController::goToItemForNavigationAPI: item %p type=%d", this, &targetItem, static_cast<int>(frameLoadType));

    Ref frame = m_frame.get();
    RefPtr page = frame->page();
    if (!page)
        return;

    auto finishGoToItem = [weakThis = WeakPtr { this }, frame, frameLoadType, page, isInSwipeAnimation = page->isInSwipeAnimation(), triggeringFrame = Ref { triggeringFrame }, targetItem = Ref { targetItem }, tracker = RefPtr { tracker }] (ShouldGoToHistoryItem result) {
        RefPtr protectedThis = weakThis.get();
        if (!protectedThis)
            return;

        if (protectedThis->m_policyItem != targetItem.ptr())
            return;

        protectedThis->m_policyItem = nullptr;

        // For Navigation API navigations covered by HistoryController:goToItemForNavigationAPI, WebContent processes sometimes
        // know about an item the UI process doesn't know about. In those cases, policy checks will happen elsewhere, and the
        // traversal should occur
        if (result == ShouldGoToHistoryItem::No)
            return;

        Vector<FrameToNavigate> framesToNavigate;
        if (RefPtr fromItem = page->backForward().currentItem()) {
            if (RefPtr localMainFrame = page->localMainFrame())
                recursiveGatherFramesToNavigate(*localMainFrame, framesToNavigate, targetItem, fromItem.get());
        }

        page->setIsInSwipeAnimation(isInSwipeAnimation);

        // Set the BF cursor before commit, which lets the user quickly click back/forward again.
        // - plus, it only makes sense for the top level of the operation through the frame tree,
        // as opposed to happening for some/one of the page commits that might happen soon
        CheckedRef backForward = page->backForward();
        RefPtr currentItem = backForward->currentItem(frame->frameID());
        backForward->setCurrentItem(targetItem);

        // First set the provisional item of any frames that are not actually navigating.
        // This must be done before trying to navigate the desired frame, because some
        // navigations can commit immediately (such as about:blank). We must be sure that
        // all frames have provisional items set before the commit.
        protectedThis->recursiveSetProvisionalItem(targetItem, currentItem.get(), ForNavigationAPI::Yes);

        for (auto& frameToNavigate : borrow(framesToNavigate)) {
            Ref abortHandler = protect(protect(frameToNavigate.frame->window())->navigation())->registerAbortHandler();
            frameToNavigate.frame->loader().loadItem(frameToNavigate.toItem, frameToNavigate.fromItem.get(), frameLoadType, ShouldTreatAsContinuingLoad::No);
            // If the navigation was aborted (by the JS called preventDefault() on the navigate event), then
            // do not do any further navigations.
            if (abortHandler->wasAborted()) {
                protect(protect(triggeringFrame->window())->navigation())->rejectFinishedPromise(tracker.get());
                break;
            }
        }
    };

    goToItemShared(targetItem, WTF::move(finishGoToItem));
}

void HistoryController::goToItemShared(HistoryItem& targetItem, CompletionHandler<void(ShouldGoToHistoryItem)>&& completionHandler, ShouldTreatAsContinuingLoad shouldTreatAsContinuingLoad)
{
    m_policyItem = targetItem;

    // Same document navigations must continue synchronously from here,
    // therefore their policy checks must go down the synchronous path.
    RefPtr current = currentItem();
    bool sameDocumentNavigation = current && targetItem.shouldDoSameDocumentNavigationTo(*current);

    Ref frame = m_frame.get();
    // There is no need to check policy for a continuing load.
    if (shouldTreatAsContinuingLoad != ShouldTreatAsContinuingLoad::No) {
        completionHandler(ShouldGoToHistoryItem::Yes);
        return;
    }

    if (sameDocumentNavigation || !protect(frame->loader().client())->supportsAsyncShouldGoToHistoryItem()) {
        auto isSameDocumentNavigation = sameDocumentNavigation ? IsSameDocumentNavigation::Yes : IsSameDocumentNavigation::No;
        auto result = protect(frame->loader().client())->shouldGoToHistoryItem(targetItem, isSameDocumentNavigation);
        completionHandler(result);
        return;
    }

    protect(frame->loader().client())->shouldGoToHistoryItemAsync(targetItem, WTF::move(completionHandler));
}

void HistoryController::clearPolicyItem()
{
    m_policyItem = nullptr;
}

void HistoryController::recursiveGatherFramesToNavigate(LocalFrame& frame, Vector<FrameToNavigate>& framesToNavigate, HistoryItem& targetItem, HistoryItem* fromItem)
{
    if (!itemsAreClones(targetItem, fromItem)) {
        auto frameID = targetItem.frameID();
        if (!frameID)
            return;
        framesToNavigate.append(FrameToNavigate { frame, fromItem, targetItem });
        if (!fromItem || !fromItem->shouldDoSameDocumentNavigationTo(targetItem))
            return;
    }
    ASSERT(fromItem);
    for (Ref childItem : targetItem.children()) {
        auto frameID = childItem->frameID();
        if (!frameID)
            continue;

        RefPtr fromChildItem = fromItem->childItemWithFrameID(*frameID);
        if (!fromChildItem)
            continue;

        RefPtr subframe = dynamicDowncast<LocalFrame>(frame.tree().descendantByFrameID(*frameID));
        if (!subframe)
            continue;

        recursiveGatherFramesToNavigate(*subframe, framesToNavigate, childItem, fromChildItem.get());
    }
}

void HistoryController::setDefersLoading(bool defer)
{
    m_defersLoading = defer;
    if (defer)
        return;

    if (RefPtr deferredItem = m_deferredItem) {
        goToItem(*deferredItem, m_deferredFrameLoadType, ShouldTreatAsContinuingLoad::No);
        m_deferredItem = nullptr;
    }
}

static void recordDocumentStateOnLoader(DocumentLoader* documentLoader, const HistoryItem& item)
{
    if (documentLoader)
        documentLoader->setHistoryEntryDocumentState({ item.initiatorOrigin(), item.wasEverPopulatedViaCrossOriginRedirects() });
}

void HistoryController::updateForBackForwardNavigation()
{
    LOG_WITH_STREAM(History, stream << "HistoryController "_s << this << " updateForBackForwardNavigation: Updating History for back/forward navigation in frame "_s << m_frame.ptr() << " (main frame "_s << m_frame->isMainFrame() << ") "_s << (m_frame->loader().documentLoader() ? m_frame->loader().documentLoader()->url().string() : emptyString()));

    // Must grab the current scroll position before disturbing it
    if (!m_frameLoadComplete)
        saveScrollPositionAndViewStateToItem(protect(previousItem()).get());

    // When traversing history, we may end up redirecting to a different URL
    // this time (e.g., due to cookies).  See http://webkit.org/b/49654.
    updateCurrentItem();
}

void HistoryController::updateForReloadOrReplace()
{
    LOG_WITH_STREAM(History, stream << "HistoryController "_s << this << " updateForReloadOrReplace: Updating History for reload or replace in frame "_s << m_frame.ptr() << " (main frame "_s << m_frame->isMainFrame() << ") "_s << (m_frame->loader().documentLoader() ? m_frame->loader().documentLoader()->url().string() : emptyString()));

    if (RefPtr currentItem = m_currentItem) {
        BackForwardCache::singleton().remove(*currentItem);

        if (m_frame->loader().loadType() == FrameLoadType::Reload || m_frame->loader().loadType() == FrameLoadType::ReloadFromOrigin)
            saveScrollPositionAndViewStateToItem(currentItem.get());

        // Rebuild the history item tree when reloading as trying to re-associate everything is too error-prone.
        currentItem->clearChildren();
    }

    // When reloading the page, we may end up redirecting to a different URL
    // this time (e.g., due to cookies).  See http://webkit.org/b/4072.
    updateCurrentItem();
}

// There are 3 things you might think of as "history", all of which are handled by these functions.
//
//     1) Back/forward: The m_currentItem is part of this mechanism.
//     2) Global history: Handled by the client.
//     3) Visited links: Handled by the PageGroup.

void HistoryController::updateForStandardLoad(HistoryUpdateType updateType)
{
    LOG(History, "HistoryController %p updateForStandardLoad: Updating History for standard load in frame %p (main frame %d) %s", this, m_frame.ptr(), m_frame->isMainFrame(), makeUTF8CString(m_frame->loader().documentLoader()->url().string()));

    Ref frameLoader = m_frame->loader();

    bool canRecordHistory = canRecordHistoryForFrame(m_frame);
    const URL& historyURL = protect(frameLoader->documentLoader())->urlForHistory();

    RefPtr documentLoader = frameLoader->documentLoader();
    if (!frameLoader->documentLoader()->isClientRedirect()) {
        if (!historyURL.isEmpty()) {
            auto wasCreatedByJSWithoutUserInteraction = WasCreatedByJSWithoutUserInteraction::No;
#if PLATFORM(COCOA)
            if (linkedOnOrAfterSDKWithBehavior(SDKAlignedBehavior::AllBackForwardItemsWithoutUserGestureInvisibleToUI)
                && m_frame->isMainFrame()
                && !documentLoader->triggeringAction().processingUserGesture()
                && !documentLoader->isRequestFromClientOrUserInput()) {
                RefPtr document = m_frame->document();
                RefPtr window = document ? document->window() : nullptr;
                if (document && !document->hasRecentUserInteractionForNavigationFromJS() && !(window && window->hasStickyActivation()))
                    wasCreatedByJSWithoutUserInteraction = WasCreatedByJSWithoutUserInteraction::Yes;
            }
#endif
            if (updateType != UpdateAllExceptBackForwardList)
                updateBackForwardListClippedAtTarget(true, wasCreatedByJSWithoutUserInteraction);

            if (canRecordHistory) {
                protect(frameLoader->client())->updateGlobalHistory();
                documentLoader->setDidCreateGlobalHistoryEntry(true);
                if (documentLoader->unreachableURL().isEmpty())
                    protect(frameLoader->client())->updateGlobalHistoryRedirectLinks();
            }
        }
    } else {
        // The client redirect replaces the current history item.
        updateCurrentItem();
    }

    if (!historyURL.isEmpty() && canRecordHistory) {
        if (RefPtr page = m_frame->page())
            addVisitedLink(*page, historyURL);

        if (!documentLoader->didCreateGlobalHistoryEntry() && documentLoader->unreachableURL().isEmpty() && !protect(m_frame->document())->url().isEmpty())
            protect(frameLoader->client())->updateGlobalHistoryRedirectLinks();
    }
}

void HistoryController::updateForRedirectWithLockedBackForwardList()
{
    LOG_WITH_STREAM(History, stream << "HistoryController "_s << this << " updateForRedirectWithLockedBackForwardList: Updating History for redirect load in frame "_s << m_frame.ptr() << " (main frame "_s << m_frame->isMainFrame() << ") "_s << (m_frame->loader().documentLoader() ? m_frame->loader().documentLoader()->url().string() : emptyString()));

    RefPtr documentLoader = m_frame->loader().documentLoader();
    bool canRecordHistory = canRecordHistoryForFrame(m_frame);
    auto historyURL = documentLoader ? documentLoader->urlForHistory() : URL { };

    auto createChildItemInParent = [&] {
        RefPtr page = m_frame->page();
        RefPtr parentFrame = dynamicDowncast<LocalFrame>(m_frame->tree().parent());
        if (!page || !parentFrame)
            return;
        RefPtr parentCurrentItem = parentFrame->loader().history().currentItem();
        if (!parentCurrentItem)
            return;
        Ref item = createItem(page->historyItemClient(), parentCurrentItem->itemID());
        recordDocumentStateOnLoader(documentLoader.get(), item);
        parentCurrentItem->setChildItem(item.copyRef());
        protect(page->backForward())->setChildItem(parentCurrentItem->frameItemID(), WTF::move(item));
    };

    if (documentLoader && documentLoader->isClientRedirect()) {
        if (!m_currentItem) {
            if (m_frame->isMainFrame()) {
                if (!historyURL.isEmpty()) {
                    updateBackForwardListClippedAtTarget(true);
                    if (canRecordHistory) {
                        Ref frameLoader = m_frame->loader();
                        protect(frameLoader->client())->updateGlobalHistory();
                        documentLoader->setDidCreateGlobalHistoryEntry(true);
                        if (documentLoader->unreachableURL().isEmpty())
                            protect(frameLoader->client())->updateGlobalHistoryRedirectLinks();
                    }
                }
            } else
                createChildItemInParent();
        }
        // The client redirect replaces the current history item.
        if (RefPtr page = m_frame->page()) {
            auto scope = protect(page->historyItemClient())->ignoreChangesForScopeDuringRedirect(protect(m_frame));
            updateCurrentItem();
        }
    } else
        createChildItemInParent();

    if (!historyURL.isEmpty() && canRecordHistory) {
        Ref frame = m_frame.get();
        if (RefPtr page = frame->page())
            addVisitedLink(*page, historyURL);

        if (!documentLoader->didCreateGlobalHistoryEntry() && documentLoader->unreachableURL().isEmpty())
            protect(frame->loader().client())->updateGlobalHistoryRedirectLinks();
    }
}

void HistoryController::updateForClientRedirect()
{
    LOG_WITH_STREAM(History, stream << "HistoryController "_s << this << " updateForClientRedirect: Updating History for client redirect in frame "_s << m_frame.ptr() << " (main frame "_s << m_frame->isMainFrame() << ") "_s << (m_frame->loader().documentLoader() ? m_frame->loader().documentLoader()->url().string() : emptyString()));

    // Clear out form data so we don't try to restore it into the incoming page.  Must happen after
    // webcore has closed the URL and saved away the form state.
    if (RefPtr currentItem = m_currentItem) {
        currentItem->clearDocumentState();
        currentItem->clearScrollPosition();
    }

    bool canRecordHistory = canRecordHistoryForFrame(m_frame);
    const URL& historyURL = protect(m_frame->loader().documentLoader())->urlForHistory();

    if (!historyURL.isEmpty() && canRecordHistory) {
        if (RefPtr page = m_frame->page())
            addVisitedLink(*page, historyURL);
    }
}

void HistoryController::updateForCommit()
{
    Ref frameLoader = m_frame->loader();
    LOG_WITH_STREAM(History, stream << "HistoryController "_s << this << " updateForCommit: Updating History for commit in frame "_s << m_frame.ptr() << " (main frame "_s << m_frame->isMainFrame() << ") "_s << (m_frame->loader().documentLoader() ? m_frame->loader().documentLoader()->url().string() : emptyString()));

    FrameLoadType type = frameLoader->loadType();
    if (isBackForwardLoadType(type)
        || isMultipartReplaceLoadTypeWithProvisionalItem(type)
        || (isReloadTypeWithProvisionalItem(type) && !frameLoader->provisionalDocumentLoader()->unreachableURL().isEmpty())) {
        // Once committed, we want to use current item for saving DocState, and
        // the provisional item for restoring state.
        // Note previousItem must be set before we close the URL, which will
        // happen when the data source is made non-provisional below

        // FIXME: https://bugs.webkit.org/show_bug.cgi?id=146842
        // We should always have a provisional item when committing, but we sometimes don't.
        // Not having one leads to us not having a m_currentItem later, which is also a terrible known issue.
        // We should get to the bottom of this.
        ASSERT(m_provisionalItem);
        if (RefPtr provisionalItem = m_provisionalItem) {
            setCurrentItem(provisionalItem.releaseNonNull());
            m_provisionalItem = nullptr;
        }

        // Tell all other frames in the tree to commit their provisional items and
        // restore their scroll position.  We'll avoid this frame (which has already
        // committed) and its children (which will be replaced).
        if (RefPtr localFrame = dynamicDowncast<LocalFrame>(m_frame->mainFrame())) {
            if (localFrame->loader().history().isFrameLoadComplete())
                localFrame->loader().history().recursiveUpdateForCommit();
        }
    }
}

bool HistoryController::isMultipartReplaceLoadTypeWithProvisionalItem(FrameLoadType type)
{
    // Going back to an error page in a subframe can trigger a FrameLoadType::MultipartReplace
    // while m_provisionalItem is set, so we need to commit it.
    return type == FrameLoadType::MultipartReplace && m_provisionalItem;
}

bool HistoryController::isReloadTypeWithProvisionalItem(FrameLoadType type)
{
    return (type == FrameLoadType::Reload || type == FrameLoadType::ReloadFromOrigin) && m_provisionalItem;
}

void HistoryController::recursiveUpdateForCommit()
{
    // The frame that navigated will now have a null provisional item.
    // Ignore it and its children.
    if (!m_provisionalItem)
        return;

    // For each frame that already had the content the item requested (based on
    // (a matching URL and frame tree snapshot), just restore the scroll position.
    // Save form state (works from currentItem, since m_frameLoadComplete is true)
    if (m_currentItem && itemsAreClones(*currentItem(), provisionalItem())) {
        ASSERT(m_frameLoadComplete);
        saveDocumentState();
        saveScrollPositionAndViewStateToItem(protect(currentItem()).get());

        if (RefPtr view = m_frame->view())
            view->setLastUserScrollType(std::nullopt);

        // Now commit the provisional item
        if (RefPtr provisionalItem = m_provisionalItem) {
            setCurrentItem(provisionalItem.releaseNonNull());
            m_provisionalItem = nullptr;
        }

        // Restore form state (works from currentItem)
        restoreDocumentState();

        // Restore the scroll position (we choose to do this rather than going back to the anchor point)
        restoreScrollPositionAndViewState();
    }

    // Iterate over the rest of the tree
    for (RefPtr child = m_frame->tree().firstChild(); child; child = child->tree().nextSibling()) {
        if (auto* localChild = dynamicDowncast<LocalFrame>(child.get()))
            localChild->loader().history().recursiveUpdateForCommit();
    }
}

void HistoryController::updateForSameDocumentNavigation()
{
    Ref frame = m_frame.get();
    if (protect(frame->document())->url().isEmpty())
        return;

    RefPtr page = frame->page();
    if (!page)
        return;

    m_policyItem = nullptr;

    bool canRecordHistory = canRecordHistoryForFrame(frame);
    if (canRecordHistory)
        addVisitedLink(*page, protect(frame->document())->url());

    if (RefPtr localFrame = dynamicDowncast<LocalFrame>(frame->mainFrame()))
        localFrame->loader().history().recursiveUpdateForSameDocumentNavigation();

    if (RefPtr currentItem = m_currentItem) {
        currentItem->setURL(frame->document()->url());
        if (canRecordHistory)
            protect(frame->loader().client())->updateGlobalHistory();
    }
}

void HistoryController::recursiveUpdateForSameDocumentNavigation()
{
    // The frame that navigated will now have a null provisional item.
    // Ignore it and its children.
    if (!m_provisionalItem)
        return;

    // Commit the provisional item.
    if (RefPtr provisionalItem = m_provisionalItem) {
        setCurrentItem(provisionalItem.releaseNonNull());
        m_provisionalItem = nullptr;
    }

    // Iterate over the rest of the tree.
    for (RefPtr child = m_frame->tree().firstChild(); child; child = child->tree().nextSibling()) {
        if (auto* localChild = dynamicDowncast<LocalFrame>(child.get()))
            localChild->loader().history().recursiveUpdateForSameDocumentNavigation();
    }
}

void HistoryController::updateForFrameLoadCompleted()
{
    // Even if already complete, we might have set a previous item on a frame that
    // didn't do any data loading on the past transaction. Make sure to track that
    // the load is complete so that we use the current item instead.
    m_frameLoadComplete = true;
}

void HistoryController::setCurrentItem(Ref<HistoryItem>&& item)
{
    m_frameLoadComplete = false;
    m_previousItem = std::exchange(m_currentItem, WTF::move(item));
}

void HistoryController::setCurrentItemTitle(const StringWithDirection& title)
{
    // FIXME: This ignores the title's direction.
    if (RefPtr currentItem = m_currentItem)
        currentItem->setTitle(String { title.string });
}

bool HistoryController::currentItemShouldBeReplaced() const
{
    // From the HTML5 spec for location.assign():
    //  "If the browsing context's session history contains only one Document,
    //   and that was the about:blank Document created when the browsing context
    //   was created, then the navigation must be done with replacement enabled."
    if (auto* documentLoader = m_frame->loader().documentLoader(); !documentLoader || documentLoader->isInitialAboutBlank() != IsInitialAboutBlank::Yes)
        return false;

    RefPtr currentItem = m_currentItem;
    return currentItem && !m_previousItem && equalIgnoringASCIICase(currentItem->urlString(), aboutBlankURL().string());
}

void HistoryController::clearPreviousItem()
{
    m_previousItem = nullptr;
    for (RefPtr child = m_frame->tree().firstChild(); child; child = child->tree().nextSibling()) {
        if (auto* localChild = dynamicDowncast<LocalFrame>(child.get()))
            localChild->loader().history().clearPreviousItem();
    }
}

void HistoryController::setProvisionalItem(RefPtr<HistoryItem>&& item)
{
    m_provisionalItem = WTF::move(item);
}

// The parts of an entry's document state that sticky activation carry-over
// https://html.spec.whatwg.org/multipage/browsing-the-web.html#document-state-2
static void initializeDocumentState(HistoryItem& item, DocumentLoader& documentLoader)
{
    std::optional<SecurityOriginData> initiatorOrigin;
    if (auto& requester = documentLoader.triggeringAction().requester())
        initiatorOrigin = requester->securityOrigin->data();
    item.setInitiatorOrigin(initiatorOrigin);
    item.setWasEverPopulatedViaCrossOriginRedirects(documentLoader.hasCrossOriginRedirect());
}

void HistoryController::initializeItem(HistoryItem& item, RefPtr<DocumentLoader> documentLoader, DocumentStateHandling documentStateHandling)
{
    ASSERT(documentLoader);

    URL unreachableURL = documentLoader->unreachableURL();

    URL url;
    URL originalURL;

    if (!unreachableURL.isEmpty()) {
        url = unreachableURL;
        originalURL = unreachableURL;
    } else {
        url = documentLoader->url();
        originalURL = documentLoader->originalURL();
    }

    // Frames that have never successfully loaded any content
    // may have no URL at all. Currently our history code can't
    // deal with such things, so we nip that in the bud here.
    // Later we may want to learn to live with nil for URL.
    // See bug 3368236 and related bugs for more information.
    if (url.isEmpty())
        url = aboutBlankURL();
    if (originalURL.isEmpty())
        originalURL = aboutBlankURL();

    StringWithDirection title = documentLoader->title();

    item.setURL(url);
    item.setTarget(m_frame->tree().uniqueName());
    item.setFrameID(m_frame->frameID());
    // FIXME: Should store the title direction as well.
    item.setTitle(WTF::move(title.string));
    item.setOriginalURLString(originalURL.string());

    if (!unreachableURL.isEmpty() || documentLoader->response().httpStatusCode() >= httpStatus400BadRequest)
        item.setLastVisitWasFailure(true);

    item.setShouldOpenExternalURLsPolicy(documentLoader->shouldOpenExternalURLsPolicyToPropagate());

    item.setIsInitialAboutBlank(documentLoader->isInitialAboutBlank());

    if (documentStateHandling == DocumentStateHandling::CreateNew)
        initializeDocumentState(item, *documentLoader);

    // Save form state if this is a POST
    item.setFormInfoFromRequest(documentLoader->request());
}

Ref<HistoryItem> HistoryController::createItem(HistoryItemClient& client, BackForwardItemIdentifier itemID)
{
    Ref item = HistoryItem::create(client, { }, { }, { }, itemID);
    initializeItem(item, protect(m_frame->loader().documentLoader()));

    // Set the item for which we will save document state
    setCurrentItem(item.copyRef());

    return item;
}

Ref<HistoryItem> HistoryController::createItemWithLoader(HistoryItemClient& client, DocumentLoader* documentLoader)
{
    Ref item = HistoryItem::create(client);
    initializeItem(item, documentLoader);

    return item;
}

RefPtr<HistoryItem> HistoryController::createItemTree(LocalFrame& targetFrame, bool clipAtTarget, BackForwardItemIdentifier itemID)
{
    RefPtr page = m_frame->page();
    if (!page)
        return nullptr;
    return createItemTree(page->historyItemClient(), targetFrame, clipAtTarget, itemID);
}

Ref<HistoryItem> HistoryController::createItemTree(HistoryItemClient& client, LocalFrame& targetFrame, bool clipAtTarget, BackForwardItemIdentifier itemID)
{
    Ref item = createItem(client, itemID);
    if (!m_frameLoadComplete)
        saveScrollPositionAndViewStateToItem(protect(previousItem()).get());

    if (!clipAtTarget || m_frame.ptr() != &targetFrame) {
        // save frame state for items that aren't loading (khtml doesn't save those)
        saveDocumentState();

        // clipAtTarget is false for navigations within the same document, so
        // we should copy the documentSequenceNumber over to the newly create
        // item.  Non-target items are just clones, and they should therefore
        // preserve the same itemSequenceNumber.
        if (RefPtr previousItem = m_previousItem) {
            if (m_frame.ptr() != &targetFrame) {
                item->setItemSequenceNumber(previousItem->itemSequenceNumber());
                item->setStateObject(RefPtr { previousItem->stateObject() });
            }
            item->setDocumentSequenceNumber(previousItem->documentSequenceNumber());
            item->setInitiatorOrigin(previousItem->initiatorOrigin());
            item->setWasEverPopulatedViaCrossOriginRedirects(previousItem->wasEverPopulatedViaCrossOriginRedirects());
        }

        for (RefPtr child = m_frame->tree().firstLocalDescendant(); child; child = child->tree().nextLocalSibling())
            item->addChildItem(child->loader().history().createItemTree(client, targetFrame, clipAtTarget, itemID));
    }

    // FIXME: Eliminate the isTargetItem flag in favor of itemSequenceNumber.
    if (m_frame.ptr() == &targetFrame) {
        item->setIsTargetItem(true);
        recordDocumentStateOnLoader(protect(m_frame->loader().documentLoader()).get(), item);
    }
    return item;
}

// The general idea here is to traverse the frame tree and the item tree in parallel,
// tracking whether each frame already has the content the item requests.  If there is
// a match, we set the provisional item and recurse.  Otherwise we will reload that
// frame and all its kids in recursiveGoToItem.
void HistoryController::recursiveSetProvisionalItem(HistoryItem& item, HistoryItem* fromItem, ForNavigationAPI forNavigationAPI)
{
    if (!itemsAreClones(item, fromItem)) {
        if (forNavigationAPI == ForNavigationAPI::No || !fromItem || !fromItem->shouldDoSameDocumentNavigationTo(item))
            return;
    } else {
        // Set provisional item, which will be committed in recursiveUpdateForCommit.
        m_provisionalItem = item;
    }

    for (Ref childItem : copyToVector(item.children())) {
        auto frameID = childItem->frameID();
        if (!frameID)
            continue;

        RefPtr fromChildItem = fromItem->childItemWithFrameID(*frameID);
        if (!fromChildItem)
            continue;

        if (RefPtr childFrame = dynamicDowncast<LocalFrame>(m_frame->tree().descendantByFrameID(*frameID)))
            childFrame->loader().history().recursiveSetProvisionalItem(childItem, fromChildItem.get());
    }
}

// We now traverse the frame tree and item tree a second time, loading frames that
// do have the content the item requests.
void HistoryController::recursiveGoToItem(HistoryItem& item, HistoryItem* fromItem, FrameLoadType type, ShouldTreatAsContinuingLoad shouldTreatAsContinuingLoad, ShouldRestoreFromBackForwardCache shouldRestoreFromBackForwardCache)
{
    if (!itemsAreClones(item, fromItem))
        return protect(m_frame->loader())->loadItem(item, fromItem, type, shouldTreatAsContinuingLoad, shouldRestoreFromBackForwardCache);

    // Just iterate over the rest, looking for frames to navigate.
    for (Ref childItem : copyToVector(item.children())) {
        auto frameID = childItem->frameID();
        if (!frameID)
            continue;

        RefPtr fromChildItem = fromItem->childItemWithFrameID(*frameID);
        if (!fromChildItem)
            continue;

        if (RefPtr childFrame = dynamicDowncast<LocalFrame>(m_frame->tree().descendantByFrameID(*frameID)))
            childFrame->loader().history().recursiveGoToItem(childItem, fromChildItem.get(), type, shouldTreatAsContinuingLoad, shouldRestoreFromBackForwardCache);
    }
}

// The following logic must be kept in sync with WebKit::WebBackForwardListItem::itemIsClone().
bool HistoryController::itemsAreClones(HistoryItem& item1, HistoryItem* item2)
{
    // If the item we're going to is a clone of the item we're at, then we do
    // not need to load it again.  The current frame tree and the frame tree
    // snapshot in the item have to match.
    // Note: Some clients treat a navigation to the current history item as
    // a reload.  Thus, if item1 and item2 are the same, we need to create a
    // new document and should not consider them clones.
    // (See http://webkit.org/b/35532 for details.)
    return item2
        && item1.itemID() != item2->itemID()
        && item1.itemSequenceNumber() == item2->itemSequenceNumber();
}

void HistoryController::updateBackForwardListClippedAtTarget(bool doClip, WasCreatedByJSWithoutUserInteraction wasCreatedByJSWithoutUserInteraction)
{
    // In the case of saving state about a page with frames, we store a tree of items that mirrors the frame tree.
    // The item that was the target of the user's navigation is designated as the "targetItem".
    // When this function is called with doClip=true we're able to create the whole tree except for the target's children,
    // which will be loaded in the future. That part of the tree will be filled out as the child loads are committed.
    Ref frame = m_frame.get();
    RefPtr page = frame->page();
    if (!page)
        return;

    if (protect(frame->loader().documentLoader())->urlForHistory().isEmpty())
        return;

    RefPtr item = protect(frame->loader().client())->createHistoryItemTree(doClip, BackForwardItemIdentifier::generate());
    if (!item)
        return;

    if (wasCreatedByJSWithoutUserInteraction)
        item->setWasCreatedByJSWithoutUserInteraction(true);
    LOG_WITH_STREAM(History, stream << "HistoryController "_s << this << " updateBackForwardListClippedAtTarget: Adding backforward item "_s << item.get() << " in frame "_s << m_frame.ptr() << " (main frame "_s << m_frame->isMainFrame() << ") "_s << m_frame->loader().documentLoader()->url().string());
    protect(page->backForward())->addItem(item.releaseNonNull());
}

void HistoryController::updateCurrentItem()
{
    RefPtr currentItem = m_currentItem;
    if (!currentItem)
        return;

    RefPtr documentLoader = m_frame->loader().documentLoader();
    if (!documentLoader || !documentLoader->unreachableURL().isEmpty())
        return;

    // A reload or a traversal populates the entry's existing document state
    // again, which keeps its initiator origin and never resets its "was
    // created via cross-origin redirects".
    auto loadType = m_frame->loader().loadType();
    bool keepsDocumentState = isReloadNavigation(loadType, *documentLoader) || isBackForwardLoadType(loadType);

    if (currentItem->url() != documentLoader->url()) {
        // We ended up on a completely different URL this time, so the HistoryItem
        // needs to be re-initialized. Preserve the isTargetItem flag as it is a
        // property of how this HistoryItem was originally created and is not
        // dependent on the document.
        bool isTargetItem = currentItem->isTargetItem();
        auto navigationAPIKey = currentItem->navigationAPIKey();
        bool sameOrigin = SecurityOrigin::create(currentItem->url())->isSameOriginAs(SecurityOrigin::create(documentLoader->url()));
        currentItem->reset();
        initializeItem(*currentItem, documentLoader, keepsDocumentState ? DocumentStateHandling::Keep : DocumentStateHandling::CreateNew);
        if (sameOrigin)
            currentItem->setNavigationAPIKey(navigationAPIKey);
        currentItem->setIsTargetItem(isTargetItem);
    } else {
        // Even if the final URL didn't change, the form data may have changed.
        currentItem->setFormInfoFromRequest(documentLoader->request());
        if (!keepsDocumentState)
            initializeDocumentState(*currentItem, *documentLoader);
    }

    if (keepsDocumentState && documentLoader->hasCrossOriginRedirect())
        currentItem->setWasEverPopulatedViaCrossOriginRedirects(true);

    recordDocumentStateOnLoader(documentLoader.get(), *currentItem);
}

void HistoryController::pushState(RefPtr<SerializedScriptValue>&& stateObject, const String& urlString)
{
    RefPtr currentItem = m_currentItem;
    if (!currentItem)
        return;

    Ref frame = m_frame.get();
    RefPtr page = frame->page();
    if (!page) {
        ASSERT_NOT_REACHED();
        return;
    }

    bool shouldRestoreScrollPosition = currentItem->shouldRestoreScrollPosition();

    Ref topItem = frame->loader().history().createItemTree(page->historyItemClient(), frame, false, BackForwardItemIdentifier::generate());

    RefPtr document = frame->document();
    if (document && !document->hasRecentUserInteractionForNavigationFromJS())
        topItem->setWasCreatedByJSWithoutUserInteraction(true);

    // Override data in the current item (created by createItemTree) to reflect
    // the pushState() arguments.
    currentItem = m_currentItem;
    currentItem->setStateObject(WTF::move(stateObject));
    currentItem->setURLString(urlString);
    currentItem->setShouldRestoreScrollPosition(shouldRestoreScrollPosition);

    LOG(History, "HistoryController %p pushState: Adding top item %p, setting url of current item %p to %s, scrollRestoration is %s", this, topItem.ptr(), m_currentItem.get(), makeUTF8CString(urlString), topItem->shouldRestoreScrollPosition() ? "auto" : "manual");

    protect(protect(m_frame)->navigationScheduler())->adjustPendingHistoryNavigationForNewBackForwardEntry();
    protect(page->backForward())->addItem(WTF::move(topItem));

    if (document && document->settings().navigationAPIEnabled())
        protect(protect(document->window())->navigation())->updateForNavigation(*currentItem, NavigationNavigationType::Push);

    if (!canRecordHistoryForFrame(frame))
        return;

    addVisitedLink(*page, URL({ }, urlString));
    protect(frame->loader().client())->updateGlobalHistory();
}

void HistoryController::updateBackForwardListForReplaceState(RefPtr<SerializedScriptValue>&& stateObject, const String& urlString, WasCreatedByJSWithoutUserInteraction wasCreatedByJSWithoutUserInteraction)
{
    RefPtr currentItem = m_currentItem;
    if (!currentItem)
        return;

    LOG(History, "HistoryController %p updateBackForwardListForReplaceState: Setting url of current item %p to %s scrollRestoration %s", this, currentItem.get(), makeUTF8CString(urlString), currentItem->shouldRestoreScrollPosition() ? "auto" : "manual");

    if (!urlString.isEmpty())
        currentItem->setURLString(urlString);
    currentItem->setStateObject(WTF::move(stateObject));
    currentItem->setFormData(nullptr);
    currentItem->setFormContentType(String());
    if (wasCreatedByJSWithoutUserInteraction)
        currentItem->setWasCreatedByJSWithoutUserInteraction(true);
    currentItem->notifyChanged();
}

void HistoryController::replaceState(RefPtr<SerializedScriptValue>&& stateObject, const String& urlString)
{
    RefPtr currentItem = m_currentItem;
    if (!currentItem)
        return;

    updateBackForwardListForReplaceState(WTF::move(stateObject), urlString);

    Ref frame = m_frame.get();
    RefPtr page = frame->page();
    ASSERT(page);

    if (RefPtr document = frame->document(); document && document->settings().navigationAPIEnabled()) {
        currentItem->setNavigationAPIStateObject(nullptr);
        protect(protect(document->window())->navigation())->updateForNavigation(*currentItem, NavigationNavigationType::Replace);
    }

    if (!canRecordHistoryForFrame(frame))
        return;

    addVisitedLink(*page, URL({ }, urlString));
    protect(frame->loader().client())->updateGlobalHistory();
}

void HistoryController::replaceCurrentItem(RefPtr<HistoryItem>&& item)
{
    if (!item)
        return;

    m_previousItem = nullptr;
    if (m_provisionalItem)
        m_provisionalItem = WTF::move(item);
    else
        m_currentItem = WTF::move(item);
}

} // namespace WebCore
