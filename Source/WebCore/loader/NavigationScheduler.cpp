/*
 * Copyright (C) 2006-2025 Apple Inc. All rights reserved.
 * Copyright (C) 2008 Nokia Corporation and/or its subsidiary(-ies)
 * Copyright (C) 2008, 2009 Torch Mobile Inc. All rights reserved. (http://www.torchmobile.com/)
 * Copyright (C) 2009 Adam Barth. All rights reserved.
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
#include "NavigationScheduler.h"

#include "BackForwardController.h"
#include "CommonAtomStrings.h"
#include "CommonVM.h"
#include "DocumentLoader.h"
#include "DocumentPage.h"
#include "DocumentSecurityOrigin.h"
#include "Event.h"
#include "FormState.h"
#include "FormSubmission.h"
#include "FrameDestructionObserverInlines.h"
#include "FrameInlines.h"
#include "FrameLoadRequest.h"
#include "FrameLoader.h"
#include "FrameLoaderStateMachine.h"
#include "HTMLFormElement.h"
#include "HTMLFrameOwnerElement.h"
#include "HistoryController.h"
#include "HistoryItem.h"
#include "LocalDOMWindow.h"
#include "LocalFrameInlines.h"
#include "LocalFrameLoaderClient.h"
#include "Logging.h"
#include "Navigation.h"
#include "NavigationDisabler.h"
#include "NodeDocument.h"
#include "PolicyChecker.h"
#include "ScriptController.h"
#include "Settings.h"
#include "URLKeepingBlobAlive.h"
#include "UserGestureIndicator.h"
#include <wtf/Ref.h>

namespace WebCore {

unsigned NavigationDisabler::s_globalNavigationDisableCount = 0;

class ScheduledNavigation {
    WTF_MAKE_NONCOPYABLE(ScheduledNavigation); WTF_DEPRECATED_MAKE_FAST_ALLOCATED_WITH_HEAP_IDENTIFIER(ScheduledNavigation, Loader);
public:
    ScheduledNavigation(double delay, LockHistory lockHistory, LockBackForwardList lockBackForwardList, bool wasDuringLoad, bool isLocationChange)
        : m_delay(delay)
        , m_lockHistory(lockHistory)
        , m_lockBackForwardList(lockBackForwardList)
        , m_wasDuringLoad(wasDuringLoad)
        , m_isLocationChange(isLocationChange)
        , m_userGestureToForward(UserGestureIndicator::currentUserGesture())
    {
    }
    ScheduledNavigation(double delay, LockHistory lockHistory, LockBackForwardList lockBackForwardList, bool wasDuringLoad, bool isLocationChange, ShouldOpenExternalURLsPolicy externalURLPolicy)
        : m_delay(delay)
        , m_lockHistory(lockHistory)
        , m_lockBackForwardList(lockBackForwardList)
        , m_wasDuringLoad(wasDuringLoad)
        , m_isLocationChange(isLocationChange)
        , m_userGestureToForward(UserGestureIndicator::currentUserGesture())
        , m_shouldOpenExternalURLsPolicy(externalURLPolicy)
    {
        if (RefPtr frame = lexicalFrameFromCommonVM()) {
            if (frame->isMainFrame())
                m_initiatedByMainFrame = InitiatedByMainFrame::Yes;
        }
    }
    virtual ~ScheduledNavigation() = default;

    virtual void fire(Frame&) = 0;

    virtual bool shouldStartTimer(Frame&) { return true; }
    virtual void didStartTimer(Frame&, Timer&) { }
    virtual void didStopTimer(Frame&, NewLoadInProgress) { }
    virtual bool targetIsCurrentFrame() const { return true; }
    virtual bool isSameDocumentNavigation(Frame&) const { return false; }

    enum class ShouldCancel : uint8_t { No, Yes };
    virtual ShouldCancel adjustForNewBackForwardEntry() { return ShouldCancel::No; }

    enum class AccumulateResult : uint8_t { NotHandled, Accumulated, CancelPending };
    virtual AccumulateResult accumulateHistorySteps(Frame& /*frame*/, int /*additionalSteps*/) { return AccumulateResult::NotHandled; }

    NODELETE double delay() const { return m_delay; }
    NODELETE LockHistory lockHistory() const { return m_lockHistory; }
    NODELETE LockBackForwardList lockBackForwardList() const { return m_lockBackForwardList; }
    NODELETE bool wasDuringLoad() const { return m_wasDuringLoad; }
    NODELETE bool isLocationChange() const { return m_isLocationChange; }
    NODELETE UserGestureToken* userGestureToForward() const { return m_userGestureToForward.get(); }

protected:
    void clearUserGesture() { m_userGestureToForward = nullptr; }
    NODELETE ShouldOpenExternalURLsPolicy shouldOpenExternalURLs() const { return m_shouldOpenExternalURLsPolicy; }
    NODELETE InitiatedByMainFrame initiatedByMainFrame() const { return m_initiatedByMainFrame; };

private:
    double m_delay;
    LockHistory m_lockHistory;
    LockBackForwardList m_lockBackForwardList;
    bool m_wasDuringLoad;
    bool m_isLocationChange;
    RefPtr<UserGestureToken> m_userGestureToForward;
    ShouldOpenExternalURLsPolicy m_shouldOpenExternalURLsPolicy { ShouldOpenExternalURLsPolicy::ShouldNotAllow };
    InitiatedByMainFrame m_initiatedByMainFrame { InitiatedByMainFrame::Unknown };
};

class ScheduledURLNavigation : public ScheduledNavigation {
protected:
    ScheduledURLNavigation(Document& initiatingDocument, double delay, SecurityOrigin* securityOrigin, const URL& url, const String& referrer, LockHistory lockHistory, LockBackForwardList lockBackForwardList, bool duringLoad, bool isLocationChange)
        : ScheduledNavigation(delay, lockHistory, lockBackForwardList, duringLoad, isLocationChange, initiatingDocument.shouldOpenExternalURLsPolicyToPropagate())
        , m_initiatingDocument { initiatingDocument }
        , m_securityOrigin { securityOrigin }
        , m_url { url, initiatingDocument.topOrigin().data() }
        , m_referrer { referrer }
    {
    }

    void didStartTimer(Frame& frame, Timer& timer) override
    {
        if (m_haveToldClient)
            return;
        m_haveToldClient = true;

        UserGestureIndicator gestureIndicator(userGestureToForward());
        Ref protectedFrame { frame };

        RefPtr localFrame = dynamicDowncast<LocalFrame>(frame);
        if (!localFrame)
            return;
        localFrame->loader().clientRedirected(URL(m_url), delay(), WallTime::now() + timer.nextFireInterval(), lockBackForwardList());
    }

    void didStopTimer(Frame& frame, NewLoadInProgress newLoadInProgress) override
    {
        if (!m_haveToldClient)
            return;

        // Do not set a UserGestureIndicator because
        // clientRedirectCancelledOrFinished() is also called from many places
        // inside FrameLoader, where the gesture state is not set and is in
        // fact unavailable. We need to be consistent with them, otherwise the
        // gesture state will sometimes be set and sometimes not within
        // dispatchDidCancelClientRedirect().
        if (RefPtr localFrame = dynamicDowncast<LocalFrame>(frame))
            localFrame->loader().clientRedirectCancelledOrFinished(newLoadInProgress);
    }

    NODELETE Document& initiatingDocument() const { return m_initiatingDocument.get(); }
    NODELETE SecurityOrigin* securityOrigin() const LIFETIME_BOUND { return m_securityOrigin.get(); }
    NODELETE const URL& url() const { return m_url; }
    NODELETE const String& referrer() const { return m_referrer; }

    bool isSameDocumentNavigation(Frame&) const final { return equalIgnoringFragmentIdentifier(initiatingDocument().url(), url()); }

private:
    const Ref<Document> m_initiatingDocument;
    const RefPtr<SecurityOrigin> m_securityOrigin;
    URLKeepingBlobAlive m_url;
    const String m_referrer;
    bool m_haveToldClient { false };
};

class ScheduledRedirect : public ScheduledURLNavigation {
public:
    ScheduledRedirect(Document& initiatingDocument, double delay, SecurityOrigin* securityOrigin, const URL& url, LockHistory lockHistory, LockBackForwardList lockBackForwardList, IsMetaRefresh isMetaRefresh)
        : ScheduledURLNavigation(initiatingDocument, delay, securityOrigin, url, String(), lockHistory, lockBackForwardList, false, false)
        , m_isMetaRefresh(isMetaRefresh)
    {
        clearUserGesture();
    }

    bool shouldStartTimer(Frame& frame) override
    {
        RefPtr localFrame = dynamicDowncast<LocalFrame>(frame);
        return localFrame && localFrame->loader().allAncestorsAreComplete();
    }

    void fire(Frame& frame) override
    {
        RefPtr localFrame = dynamicDowncast<LocalFrame>(frame);
        if (!localFrame)
            return;

        if (m_isMetaRefresh == IsMetaRefresh::Yes) {
            if (RefPtr document = localFrame->document(); document && document->isSandboxed(SandboxFlag::AutomaticFeatures)) {
                document->addConsoleMessage(MessageSource::Security, MessageLevel::Error, "Unable to do meta refresh due to sandboxing"_s);
                return;
            }
        }

        UserGestureIndicator gestureIndicator { userGestureToForward() };

        // A refresh whose target only adds or changes the fragment identifier is a same-document
        // navigation, not a reload: forcing ReloadIgnoringCacheData would turn it into a full network
        // load that resets the referrer. This only applies when the target URL itself carries a
        // fragment that differs from the current one. A target without a fragment (e.g. a bare
        // <meta http-equiv="refresh"> with no url=) is always a reload, even if the user has since
        // navigated the document to a fragment.
        // https://html.spec.whatwg.org/multipage/browsing-the-web.html#navigate-fragid-step
        URL currentURL = protect(localFrame->document())->url();
        bool isSameDocumentFragmentChange = equalIgnoringFragmentIdentifier(currentURL, url())
            && url().hasFragmentIdentifier()
            && currentURL.fragmentIdentifier() != url().fragmentIdentifier();
        bool refresh = equalIgnoringFragmentIdentifier(currentURL, url()) && !isSameDocumentFragmentChange;
        ResourceRequest resourceRequest { URL { url() }, String { referrer() }, refresh ? ResourceRequestCachePolicy::ReloadIgnoringCacheData : ResourceRequestCachePolicy::UseProtocolCachePolicy };
        if (initiatedByMainFrame() == InitiatedByMainFrame::Yes)
            resourceRequest.setRequester(ResourceRequestRequester::Main);
        FrameLoadRequest frameLoadRequest { initiatingDocument(), *securityOrigin(), WTF::move(resourceRequest), selfTargetFrameName(), initiatedByMainFrame() };
        frameLoadRequest.setLockHistory(lockHistory());
        frameLoadRequest.setLockBackForwardList(lockBackForwardList());
        frameLoadRequest.disableNavigationToInvalidURL();
        frameLoadRequest.setShouldOpenExternalURLsPolicy(shouldOpenExternalURLs());

        localFrame->loader().changeLocation(WTF::move(frameLoadRequest));
    }

private:
    IsMetaRefresh m_isMetaRefresh;
};

class ScheduledLocationChange : public ScheduledURLNavigation {
public:
    ScheduledLocationChange(Document& initiatingDocument, SecurityOrigin* securityOrigin, const URL& url, const String& referrer, LockHistory lockHistory, LockBackForwardList lockBackForwardList, bool duringLoad, NavigationHistoryBehavior navigationHandling, ReplaceIfNotCompletelyLoaded replaceIfNotCompletelyLoaded, bool hasDispatchedNavigateEvent, DelayOwnerDocumentLoadEvent delayOwnerDocumentLoadEvent, CompletionHandler<void(bool)>&& completionHandler)
        : ScheduledURLNavigation(initiatingDocument, 0.0, securityOrigin, url, referrer, lockHistory, lockBackForwardList, duringLoad, true)
        , m_completionHandler(WTF::move(completionHandler))
        , m_navigationHistoryBehavior(navigationHandling)
        , m_replaceIfNotCompletelyLoaded(replaceIfNotCompletelyLoaded)
        , m_delayOwnerDocumentLoadEvent(delayOwnerDocumentLoadEvent)
        , m_hasDispatchedNavigateEvent(hasDispatchedNavigateEvent)
    {
    }

    ~ScheduledLocationChange()
    {
        if (m_completionHandler)
            m_completionHandler(false);
    }

    void fire(Frame& frame) override
    {
        UserGestureIndicator gestureIndicator { userGestureToForward() };

        ResourceRequest resourceRequest { URL { url() }, String { referrer() }, ResourceRequestCachePolicy::UseProtocolCachePolicy };
        FrameLoadRequest frameLoadRequest { initiatingDocument(), *securityOrigin(), WTF::move(resourceRequest), selfTargetFrameName(), initiatedByMainFrame() };
        frameLoadRequest.setLockHistory(lockHistory());
        frameLoadRequest.setLockBackForwardList(lockBackForwardList());
        frameLoadRequest.disableNavigationToInvalidURL();
        frameLoadRequest.setShouldOpenExternalURLsPolicy(shouldOpenExternalURLs());
        frameLoadRequest.setNavigationHistoryBehavior(m_navigationHistoryBehavior);
        frameLoadRequest.setReplaceIfNotCompletelyLoaded(m_replaceIfNotCompletelyLoaded);
        frameLoadRequest.setSkipNavigateEvent(m_hasDispatchedNavigateEvent);
        frameLoadRequest.setShouldDelayOwnerDocumentLoadEvent(m_delayOwnerDocumentLoadEvent == DelayOwnerDocumentLoadEvent::Yes);

        auto completionHandler = std::exchange(m_completionHandler, nullptr);
        frame.changeLocation(WTF::move(frameLoadRequest));
        completionHandler(true);
    }

private:
    CompletionHandler<void(bool)> m_completionHandler;
    NavigationHistoryBehavior m_navigationHistoryBehavior;
    ReplaceIfNotCompletelyLoaded m_replaceIfNotCompletelyLoaded;
    DelayOwnerDocumentLoadEvent m_delayOwnerDocumentLoadEvent;
    bool m_hasDispatchedNavigateEvent { false };
};

class ScheduledRefresh : public ScheduledURLNavigation {
public:
    ScheduledRefresh(Document& initiatingDocument, SecurityOrigin* securityOrigin, const URL& url, const String& referrer)
        : ScheduledURLNavigation(initiatingDocument, 0.0, securityOrigin, url, referrer, LockHistory::Yes, LockBackForwardList::Yes, false, true)
    {
    }

    void fire(Frame& frame) override
    {
        UserGestureIndicator gestureIndicator { userGestureToForward() };

        ResourceRequest resourceRequest { URL { url() }, String { referrer() }, ResourceRequestCachePolicy::ReloadIgnoringCacheData };
        FrameLoadRequest frameLoadRequest { initiatingDocument(), *securityOrigin(), WTF::move(resourceRequest), selfTargetFrameName(), initiatedByMainFrame() };
        frameLoadRequest.setLockHistory(lockHistory());
        frameLoadRequest.setLockBackForwardList(lockBackForwardList());
        frameLoadRequest.setShouldOpenExternalURLsPolicy(shouldOpenExternalURLs());

        frame.changeLocation(WTF::move(frameLoadRequest));
    }
};

class ScheduledHistoryNavigation : public ScheduledNavigation {
public:
    explicit ScheduledHistoryNavigation(int steps)
        : ScheduledNavigation(0, LockHistory::No, LockBackForwardList::No, false, true)
        , m_steps(steps)
    {
    }

    void fire(Frame& frame) final
    {
        RefPtr localFrame = dynamicDowncast<LocalFrame>(frame);
        if (!localFrame)
            return;

        RefPtr page { localFrame->page() };
        if (!page)
            return;

        UserGestureIndicator gestureIndicator(userGestureToForward());

        // history.go(0) is a reload, not a back-forward navigation.
        if (!m_steps) {
            localFrame->loader().changeLocation(protect(localFrame->document())->url(), selfTargetFrameName(), 0, ReferrerPolicy::EmptyString, shouldOpenExternalURLs(), std::nullopt, nullAtom(), std::nullopt, NavigationHistoryBehavior::Reload);
            return;
        }

        if (page->settings().useUIProcessForBackForwardItemLoading()) {
            localFrame->loader().client().dispatchGoToBackForwardItemAtIndex(m_steps);
            return;
        }

        RefPtr historyItem = targetHistoryItem(*localFrame);
        if (!historyItem)
            return;

        if (!protect(page->backForward())->containsItem(*historyItem))
            return;

        Ref rootFrame = localFrame->rootFrame();
        page->goToItem(rootFrame, *historyItem, FrameLoadType::IndexedBackForward, ShouldTreatAsContinuingLoad::No);
    }

    bool isSameDocumentNavigation(Frame& frame) const final
    {
        RefPtr localFrame = dynamicDowncast<LocalFrame>(frame);
        if (!localFrame)
            return false;

        RefPtr historyItem = targetHistoryItem(*localFrame);
        if (!historyItem)
            return false;

        RefPtr currentItem = localFrame->loader().history().currentItem();
        return currentItem && historyItem->shouldDoSameDocumentNavigationTo(*currentItem);
    }

    ShouldCancel adjustForNewBackForwardEntry() final
    {
        if (m_steps > 0)
            return ShouldCancel::Yes;
        if (m_steps < 0)
            m_steps--;
        return ShouldCancel::No;
    }

    AccumulateResult accumulateHistorySteps(Frame& frame, int additionalSteps) final
    {
        // history.go(0) is reload per spec, not a delta-traversal — fall through to normal scheduling.
        if (!additionalSteps)
            return AccumulateResult::NotHandled;
        if (isSameDocumentNavigation(frame))
            return AccumulateResult::NotHandled;
        m_steps += additionalSteps;
        if (!m_steps)
            return AccumulateResult::CancelPending;
        m_historyItem = nullptr;
        return AccumulateResult::Accumulated;
    }

private:
    HistoryItem* targetHistoryItem(LocalFrame& localFrame) const
    {
        if (!m_historyItem) {
            RefPtr page = localFrame.page();
            if (!page)
                return nullptr;
            m_historyItem = protect(page->backForward())->itemAtIndex(m_steps, localFrame.rootFrame().frameID());
        }
        return m_historyItem.get();
    }

    mutable RefPtr<HistoryItem> m_historyItem;
    int m_steps;
};

// This matches ScheduledHistoryNavigation, but instead of having a HistoryItem provided, it finds
// the HistoryItem corresponding to the provided Navigation API key:
// https://html.spec.whatwg.org/multipage/browsing-the-web.html#she-navigation-api-key
class ScheduledHistoryNavigationByKey : public ScheduledNavigation {
public:
    explicit ScheduledHistoryNavigationByKey(const String& key, CompletionHandler<void(ScheduleHistoryNavigationResult)>&& completionHandler)
        : ScheduledNavigation(0, LockHistory::No, LockBackForwardList::No, false, true)
        , m_key(key)
        , m_completionHandler(WTF::move(completionHandler))
    {
    }

    ~ScheduledHistoryNavigationByKey()
    {
        if (m_completionHandler)
            m_completionHandler(ScheduleHistoryNavigationResult::Aborted);
    }

    RefPtr<NavigationHistoryEntry> findEntry(const LocalFrame& localFrame) const
    {
        return protect(protect(localFrame.window())->navigation())->findEntryByKey(m_key);
    }

    std::optional<Ref<HistoryItem>> findBackForwardItemByKey(const LocalFrame& localFrame) const
    {
        RefPtr entry = findEntry(localFrame);
        if (!entry)
            return std::nullopt;

        Ref historyItem = entry->associatedHistoryItem();

        bool backwards = entry->index() < protect(protect(protect(localFrame.window())->navigation())->currentEntry())->index();

        RefPtr page { localFrame.page() };
        auto items = protect(page->backForward())->allItems();
        for (size_t i = 0 ; i < items.size(); i++) {
            Ref item = items[backwards ? items.size() - 1 - i: i];
            bool matches = localFrame.isMainFrame()
                ? item->itemSequenceNumber() == historyItem->itemSequenceNumber()
                : item->children().findIf([&historyItem](const auto& child) {
                    return child->itemSequenceNumber() == historyItem->itemSequenceNumber();
                }) != notFound;
            if (matches) {
                historyItem = item;
                break;
            }
        }
        return historyItem;
    }

    void fire(Frame& frame) override
    {
        RefPtr localFrame = dynamicDowncast<LocalFrame>(frame);
        RefPtr page { frame.page() };
        if (!page || !localFrame) {
            m_completionHandler(ScheduleHistoryNavigationResult::Aborted);
            return;
        }

        if (page->settings().useUIProcessForBackForwardItemLoading()) {
            RefPtr entry = findEntry(*localFrame);
            if (!entry) {
                m_completionHandler(ScheduleHistoryNavigationResult::Aborted);
                return;
            }
            Ref historyItem = entry->associatedHistoryItem();
            localFrame->loader().client().dispatchEnqueueHistoryTraversalToItem(historyItem->frameItemID(), [completionHandler = std::exchange(m_completionHandler, nullptr)](bool didTakeTraversal) mutable {
                completionHandler(didTakeTraversal ? ScheduleHistoryNavigationResult::Completed : ScheduleHistoryNavigationResult::Aborted);
            });
            return;
        }

        auto historyItem = findBackForwardItemByKey(*localFrame);
        if (!historyItem) {
            m_completionHandler(ScheduleHistoryNavigationResult::Aborted);
            return;
        }

        UserGestureIndicator gestureIndicator(userGestureToForward());

        if (RefPtr currentItem = protect(page->backForward())->currentItem(); currentItem && currentItem->itemID() == (*historyItem)->itemID()) {
            if (RefPtr localFrame = dynamicDowncast<LocalFrame>(frame))
                localFrame->loader().changeLocation(protect(localFrame->document())->url(), selfTargetFrameName(), 0, ReferrerPolicy::EmptyString, shouldOpenExternalURLs(), std::nullopt, nullAtom(), std::nullopt, NavigationHistoryBehavior::Reload);
            return;
        }

        auto completionHandler = std::exchange(m_completionHandler, nullptr);

        Ref rootFrame = localFrame->rootFrame();
        RefPtr upcomingTraverseMethodTracker = protect(protect(localFrame->window())->navigation())->upcomingTraverseMethodTracker(m_key);
        page->goToItemForNavigationAPI(rootFrame, *historyItem, FrameLoadType::IndexedBackForward, *localFrame, upcomingTraverseMethodTracker.get());

        completionHandler(ScheduleHistoryNavigationResult::Completed);
    }

    bool isSameDocumentNavigation(Frame& frame) const final
    {
        RefPtr localFrame = dynamicDowncast<LocalFrame>(frame);
        if (!localFrame)
            return false;

        // Only the URL matters here, so the entry's own item is enough. Avoid findBackForwardItemByKey(),
        // which needs a synchronous allItems() IPC and is reached on every token via locationChangePending().
        RefPtr entry = findEntry(*localFrame);
        if (!entry)
            return false;
        Ref historyItem = entry->associatedHistoryItem();
        return equalIgnoringFragmentIdentifier(protect(localFrame->document())->url(), historyItem->url());
    }

private:
    String m_key;
    CompletionHandler<void(ScheduleHistoryNavigationResult)> m_completionHandler;
};

class ScheduledFormSubmission final : public ScheduledNavigation {
public:
    ScheduledFormSubmission(Ref<FormSubmission>&& submission, LockBackForwardList lockBackForwardList, bool duringLoad)
        : ScheduledNavigation(0, submission->lockHistory(), lockBackForwardList, duringLoad, true, submission->state()->sourceDocument().shouldOpenExternalURLsPolicyToPropagate())
        , m_submission(WTF::move(submission))
    {
        Ref requestingDocument = m_submission->state()->sourceDocument();
        if (!requestingDocument->loadEventFinished() && !UserGestureIndicator::processingUserGesture())
            m_navigationHistoryBehavior = NavigationHistoryBehavior::Replace;
    }

    void fire(Frame& frame) final
    {
        RefPtr localFrame = dynamicDowncast<LocalFrame>(frame);
        if (m_submission->wasCancelled())
            return;

        UserGestureIndicator gestureIndicator(userGestureToForward());

        // The submitForm function will find a target frame before using the redirection timer.
        // Now that the timer has fired, we need to repeat the security check which normally is done when
        // selecting a target, in case conditions have changed. Other code paths avoid this by targeting
        // without leaving a time window. If we fail the check just silently drop the form submission.
        Ref requestingDocument = m_submission->state()->sourceDocument();
        if (requestingDocument->canNavigate(&frame) != CanNavigateState::Able)
            return;
        FrameLoadRequest frameLoadRequest { requestingDocument.copyRef(), protect(requestingDocument->securityOrigin()), { }, { }, initiatedByMainFrame() };
        frameLoadRequest.setLockHistory(lockHistory());
        frameLoadRequest.setLockBackForwardList(lockBackForwardList());
        frameLoadRequest.setReferrerPolicy(m_submission->referrerPolicy());
        frameLoadRequest.setNewFrameOpenerPolicy(m_submission->newFrameOpenerPolicy());
        frameLoadRequest.setShouldOpenExternalURLsPolicy(shouldOpenExternalURLs());
        frameLoadRequest.disableShouldReplaceDocumentIfJavaScriptURL();
        m_submission->populateFrameLoadRequest(frameLoadRequest);
        auto navigationHistoryBehavior = m_navigationHistoryBehavior;
        if (!localFrame)
            navigationHistoryBehavior = NavigationHistoryBehavior::Auto;
        else if (localFrame->document() != requestingDocument.ptr())
            navigationHistoryBehavior = NavigationHistoryBehavior::Push;
        frameLoadRequest.setNavigationHistoryBehavior(navigationHistoryBehavior);
        if (localFrame)
            localFrame->loader().loadFrameRequest(WTF::move(frameLoadRequest), m_submission->event(), m_submission.copyRef());
        else
            frame.changeLocation(WTF::move(frameLoadRequest));
    }

    void didStartTimer(Frame& frame, Timer& timer) final
    {
        RefPtr localFrame = dynamicDowncast<LocalFrame>(frame);
        if (!localFrame)
            return;
        if (m_haveToldClient)
            return;
        m_haveToldClient = true;

        UserGestureIndicator gestureIndicator(userGestureToForward());
        localFrame->loader().clientRedirected(m_submission->requestURL(), delay(), WallTime::now() + timer.nextFireInterval(), lockBackForwardList());
    }

    void didStopTimer(Frame& frame, NewLoadInProgress newLoadInProgress) final
    {
        RefPtr localFrame = dynamicDowncast<LocalFrame>(frame);
        if (!localFrame)
            return;
        if (!m_haveToldClient)
            return;

        // Do not set a UserGestureIndicator because
        // clientRedirectCancelledOrFinished() is also called from many places
        // inside FrameLoader, where the gesture state is not set and is in
        // fact unavailable. We need to be consistent with them, otherwise the
        // gesture state will sometimes be set and sometimes not within
        // dispatchDidCancelClientRedirect().
        localFrame->loader().clientRedirectCancelledOrFinished(newLoadInProgress);
    }

    bool targetIsCurrentFrame() const final
    {
        // For form submissions, we normally resolve the target frame before scheduling the submission on the
        // NavigationScheduler. However, if the target is _blank, we schedule the submission on the submitter's
        // frame and only create the new frame when actually starting the navigation.
        return !isBlankTargetFrameName(m_submission->target());
    }

private:
    const Ref<FormSubmission> m_submission;
    bool m_haveToldClient { false };
    NavigationHistoryBehavior m_navigationHistoryBehavior { NavigationHistoryBehavior::Push };
};

class ScheduledPageBlock final : public ScheduledNavigation {
public:
    ScheduledPageBlock(Document& originDocument)
        : ScheduledNavigation(0, LockHistory::Yes, LockBackForwardList::Yes, false, false)
        , m_originDocument(originDocument)
    {
    }

    void fire(Frame& frame) override
    {
        RefPtr localFrame = dynamicDowncast<LocalFrame>(frame);
        if (!localFrame)
            return;
        UserGestureIndicator gestureIndicator { userGestureToForward() };

        Ref originDocument = m_originDocument.get();
        ResourceResponse replacementResponse { URL { originDocument->url() }, String { textPlainContentTypeAtom() }, 0, "UTF-8"_s };
        SubstituteData replacementData { SharedBuffer::create(), URL { originDocument->url() }, WTF::move(replacementResponse), SubstituteData::SessionHistoryVisibility::Hidden };

        ResourceRequest resourceRequest { URL { originDocument->url() }, emptyString(), ResourceRequestCachePolicy::ReloadIgnoringCacheData };
        if (RefPtr documentLoader = originDocument->loader())
            resourceRequest.setIsAppInitiated(documentLoader->lastNavigationWasAppInitiated());
        FrameLoadRequest frameLoadRequest { originDocument.copyRef(), protect(originDocument->securityOrigin()), WTF::move(resourceRequest), { }, initiatedByMainFrame() };
        frameLoadRequest.setLockHistory(lockHistory());
        frameLoadRequest.setLockBackForwardList(lockBackForwardList());
        frameLoadRequest.setSubstituteData(WTF::move(replacementData));
        frameLoadRequest.setShouldOpenExternalURLsPolicy(shouldOpenExternalURLs());
        localFrame->loader().load(WTF::move(frameLoadRequest));
    }

private:
    WeakRef<Document, WeakPtrImplWithEventTargetData> m_originDocument;
};

// Only the outermost change reports to the client, so that a queued navigation that gets replaced, or that fires and
// queues another one, doesn't look like one that went away.
class NavigationScheduler::NavigationBeforePolicyCheckChange {
public:
    explicit NavigationBeforePolicyCheckChange(NavigationScheduler& scheduler)
        : m_scheduler(scheduler)
        , m_hadNavigationBeforePolicyCheck(scheduler.hasNavigationBeforePolicyCheck())
    {
        ++scheduler.m_navigationBeforePolicyCheckChangeDepth;
    }

    ~NavigationBeforePolicyCheckChange()
    {
        if (--m_scheduler->m_navigationBeforePolicyCheckChangeDepth)
            return;
        bool hasNavigationBeforePolicyCheck = m_scheduler->hasNavigationBeforePolicyCheck();
        if (hasNavigationBeforePolicyCheck == m_hadNavigationBeforePolicyCheck)
            return;
        // A frame without a page can be in ~Frame(), where it can't reach its client.
        if (!m_scheduler->m_frame->page())
            return;
        protect(m_scheduler->m_frame)->loaderClient().didChangeNavigationBeforePolicyCheck(hasNavigationBeforePolicyCheck);
    }

private:
    const Ref<NavigationScheduler> m_scheduler;
    bool m_hadNavigationBeforePolicyCheck;
};

NavigationScheduler::NavigationScheduler(Frame& frame)
    : m_frame(frame)
    , m_timer(*this, &NavigationScheduler::timerFired)
{
}

NavigationScheduler::~NavigationScheduler() = default;

bool NavigationScheduler::redirectScheduledDuringLoad()
{
    return m_redirect && m_redirect->wasDuringLoad();
}

bool NavigationScheduler::locationChangePending()
{
    return m_redirect && m_redirect->isLocationChange() && m_redirect->targetIsCurrentFrame() && !m_redirect->isSameDocumentNavigation(protect(m_frame));
}

void NavigationScheduler::clear()
{
    NavigationBeforePolicyCheckChange navigationBeforePolicyCheckChange { *this };
    m_timer.stop();
    m_redirect = nullptr;
}

inline bool NavigationScheduler::shouldScheduleNavigation() const
{
    return m_frame->page();
}

inline bool NavigationScheduler::shouldScheduleNavigation(const URL& url) const
{
    if (!shouldScheduleNavigation())
        return false;
    if (url.protocolIsJavaScript())
        return true;
    return NavigationDisabler::isNavigationAllowed(m_frame.get());
}

void NavigationScheduler::scheduleRedirect(Document& initiatingDocument, double delay, const URL& url, IsMetaRefresh isMetaRefresh)
{
    if (!shouldScheduleNavigation(url))
        return;
    if (delay < 0 || delay > INT_MAX / 1000)
        return;
    if (url.isEmpty())
        return;

    // We want a new back/forward list item if the refresh timeout is > 1 second.
    if (!m_redirect || delay <= m_redirect->delay()) {
        auto lockBackForwardList = delay <= 1 ? LockBackForwardList::Yes : LockBackForwardList::No;
        schedule(makeUnique<ScheduledRedirect>(initiatingDocument, delay, protect(protect(downcast<LocalFrame>(m_frame.get()).document())->securityOrigin()).ptr(), url, LockHistory::Yes, lockBackForwardList, isMetaRefresh));
    }
}

LockBackForwardList NavigationScheduler::mustLockBackForwardList(Frame& targetFrame)
{
    RefPtr localTargetFrame = dynamicDowncast<LocalFrame>(targetFrame);
    if (!localTargetFrame)
        return LockBackForwardList::No;

    RefPtr documentLoader = localTargetFrame->loader().documentLoader();
    if (localTargetFrame->tree().parent() && documentLoader && documentLoader->isInitialAboutBlank() == IsInitialAboutBlank::Yes)
        return LockBackForwardList::Yes;

    // Non-user navigation before the page has finished firing onload should not create a new back/forward item.
    // See https://webkit.org/b/42861 for the original motivation for this.
    if (!UserGestureIndicator::processingUserGesture()
        && documentLoader
        && !documentLoader->wasOnloadDispatched())
        return LockBackForwardList::Yes;

    return LockBackForwardList::No;
}

void NavigationScheduler::scheduleLocationChange(Document& initiatingDocument, SecurityOrigin& securityOrigin, const URL& url, const String& referrer, LockHistory lockHistory, LockBackForwardList lockBackForwardList, NavigationHistoryBehavior historyHandling, ReplaceIfNotCompletelyLoaded replaceIfNotCompletelyLoaded, DelayOwnerDocumentLoadEvent delayOwnerDocumentLoadEvent, CompletionHandler<void(ScheduleLocationChangeResult)>&& completionHandler)
{
    if (!shouldScheduleNavigation(url))
        return completionHandler(ScheduleLocationChangeResult::Stopped);

    if (lockBackForwardList == LockBackForwardList::No)
        lockBackForwardList = mustLockBackForwardList(protect(m_frame));

    RefPtr localFrame = dynamicDowncast<LocalFrame>(m_frame.get());
    RefPtr loader = localFrame ? &localFrame->loader() : nullptr;

    // https://html.spec.whatwg.org/multipage/nav-history-apis.html#location-object-navigate
    if (historyHandling == NavigationHistoryBehavior::Auto && replaceIfNotCompletelyLoaded == ReplaceIfNotCompletelyLoaded::Yes && loader && !loader->isDocumentCompletelyLoaded()) {
        historyHandling = NavigationHistoryBehavior::Replace;
        lockBackForwardList = LockBackForwardList::Yes;
    }

    // If the URL we're going to navigate to is the same as the current one, except for the
    // fragment part, we don't need to schedule the location change.
    if (url.hasFragmentIdentifier()
        && localFrame
        && equalIgnoringFragmentIdentifier(protect(localFrame->document())->url(), url)) {
        ResourceRequest resourceRequest { protect(localFrame->document())->encodingParseURL(url.string()), referrer, ResourceRequestCachePolicy::UseProtocolCachePolicy };
        RefPtr frame = lexicalFrameFromCommonVM();
        auto initiatedByMainFrame = frame && frame->isMainFrame() ? InitiatedByMainFrame::Yes : InitiatedByMainFrame::Unknown;
        
        FrameLoadRequest frameLoadRequest { initiatingDocument, securityOrigin, WTF::move(resourceRequest), selfTargetFrameName(), initiatedByMainFrame };
        frameLoadRequest.setLockHistory(lockHistory);
        frameLoadRequest.setLockBackForwardList(lockBackForwardList);
        frameLoadRequest.disableNavigationToInvalidURL();
        frameLoadRequest.setShouldOpenExternalURLsPolicy(initiatingDocument.shouldOpenExternalURLsPolicyToPropagate());
        frameLoadRequest.setNavigationHistoryBehavior(historyHandling);
        if (loader)
            loader->changeLocation(WTF::move(frameLoadRequest));
        return completionHandler(ScheduleLocationChangeResult::Completed);
    }

    // Fire Navigation API navigate event synchronously before scheduling navigation.
    // This ensures proper event ordering where navigate event fires before microtasks.
    // Only fire for same-origin navigations to avoid cross-origin issues.
    bool hasDispatchedNavigateEvent = false;
    if (localFrame && !url.protocolIsJavaScript()) {
        RefPtr document = localFrame->document();
        if (document && document->settings().navigationAPIEnabled() && protect(document->securityOrigin())->isSameOriginAs(securityOrigin)) {
            if (RefPtr window = document->window()) {
                if (RefPtr navigation = window->navigation()) {
                    auto navigationType = (historyHandling == NavigationHistoryBehavior::Replace) ? NavigationNavigationType::Replace : NavigationNavigationType::Push;
                    bool isSameDocument = false;
                    FormState* formState = nullptr;

                    if (navigation->dispatchPushReplaceReloadNavigateEvent(url, navigationType, isSameDocument, formState).isNotCompleted())
                        return completionHandler(ScheduleLocationChangeResult::Stopped);

                    hasDispatchedNavigateEvent = true;
                }
            }
        }
    }

    // The frame's page may have been nulled if the navigate event handler
    // detached the frame (e.g., iframe.remove() inside intercept handler).
    if (!m_frame->page())
        return completionHandler(ScheduleLocationChangeResult::Stopped);

    // Handle a location change of a page with no document as a special case.
    // This may happen when a frame changes the location of another frame.
    bool duringLoad = loader && !loader->stateMachine().committedFirstRealDocumentLoad();

    auto effectiveDelayOwnerDocumentLoadEvent = DelayOwnerDocumentLoadEvent::No;
    RefPtr<Document> ownerDocumentDelayingLoad;
    if (delayOwnerDocumentLoadEvent == DelayOwnerDocumentLoadEvent::Yes) {
        if (RefPtr ownerElement = m_frame->ownerElement(); ownerElement && ownerElement->shouldDelayOwnerDocumentLoadEvent()) {
            Ref ownerDocument = ownerElement->document();
            RefPtr ownerFrame = ownerDocument->frame();
            bool ownerFrameIsIncomplete = ownerFrame && !ownerFrame->loader().isComplete();
            if (ownerFrameIsIncomplete || url.protocolIsJavaScript()) {
                if (ownerFrameIsIncomplete)
                    effectiveDelayOwnerDocumentLoadEvent = DelayOwnerDocumentLoadEvent::Yes;
                ownerDocumentDelayingLoad = WTF::move(ownerDocument);
                ownerDocumentDelayingLoad->incrementLoadEventDelayCount();
            }
        }
    }

    schedule(makeUnique<ScheduledLocationChange>(initiatingDocument, &securityOrigin, url, referrer, lockHistory, lockBackForwardList, duringLoad, historyHandling, replaceIfNotCompletelyLoaded, hasDispatchedNavigateEvent, effectiveDelayOwnerDocumentLoadEvent, [completionHandler = WTF::move(completionHandler), ownerDocumentDelayingLoad = WTF::move(ownerDocumentDelayingLoad)](bool hasStarted) mutable {
        if (ownerDocumentDelayingLoad)
            ownerDocumentDelayingLoad->decrementLoadEventDelayCount();
        completionHandler(hasStarted ? ScheduleLocationChangeResult::Started : ScheduleLocationChangeResult::Stopped);
    }));
}

void NavigationScheduler::scheduleFormSubmission(Ref<FormSubmission>&& submissionMoveIn)
{
    Ref submission = WTF::move(submissionMoveIn);
    ASSERT(m_frame->page());

    // FIXME: Do we need special handling for form submissions where the URL is the same
    // as the current one except for the fragment part? See scheduleLocationChange above.

    // If the current document hasn't finished loading, or if we're still on the
    // initial empty document (before any real document has been committed), mark
    // this navigation as during load so that schedule() will synchronously abort
    // the current load. This prevents the current document's load event from
    // racing with the scheduled navigation, and also ensures that
    // redirectScheduledDuringLoad() returns true in didOpenURL() so a concurrent
    // navigation (e.g., from window.open) doesn't cancel this form submission.
    RefPtr localFrame = dynamicDowncast<LocalFrame>(m_frame.get());
    bool duringLoad = localFrame && (!localFrame->loader().isComplete() || !localFrame->loader().stateMachine().committedFirstRealDocumentLoad());

    // If this is a child frame and the form submission was triggered by a script, lock the back/forward list
    // to match IE and Opera.
    // See https://bugs.webkit.org/show_bug.cgi?id=32383 for the original motivation for this.
    LockBackForwardList lockBackForwardList = mustLockBackForwardList(protect(m_frame));
    if (lockBackForwardList == LockBackForwardList::No
        && (submission->state()->formSubmissionTrigger() == SubmittedByJavaScript && m_frame->tree().parent() && !UserGestureIndicator::processingUserGesture())) {
        lockBackForwardList = LockBackForwardList::Yes;
    }

    bool isJavaScriptURL = submission->requestURL().protocolIsJavaScript();

    auto scheduledFormSubmission = makeUnique<ScheduledFormSubmission>(WTF::move(submission), lockBackForwardList, duringLoad);

    // FIXME: We currently run JavaScript URLs synchronously even though this doesn't appear to match the specification.
    if (isJavaScriptURL) {
        scheduledFormSubmission->fire(protect(m_frame));
        return;
    }
    
    schedule(WTF::move(scheduledFormSubmission));
}

void NavigationScheduler::scheduleRefresh(Document& initiatingDocument)
{
    if (!shouldScheduleNavigation())
        return;
    Ref frame = downcast<LocalFrame>(m_frame.get());
    RefPtr document = frame->document();
    const URL& url = document->url();
    if (url.isEmpty())
        return;

    schedule(makeUnique<ScheduledRefresh>(initiatingDocument, protect(protect(frame->document())->securityOrigin()).ptr(), url, frame->loader().outgoingReferrer()));
}

void NavigationScheduler::scheduleHistoryNavigation(int steps)
{
    LOG(History, "NavigationScheduler %p scheduleHistoryNavigation(%d) - shouldSchedule %d", this, steps, shouldScheduleNavigation());
    if (!shouldScheduleNavigation())
        return;

    scheduleHistoryNavigation(protect(m_frame), steps);
}

void NavigationScheduler::scheduleHistoryNavigation(Frame& originatingFrame, int steps)
{
    if (!shouldScheduleNavigation())
        return;

    if (steps) {
        if (Ref top = m_frame->tree().top(); top.ptr() != m_frame.ptr()) {
            RefPtr localTop = dynamicDowncast<LocalFrame>(top.get());
            RefPtr localOriginating = dynamicDowncast<LocalFrame>(originatingFrame);
            if (localOriginating && !localOriginating->loader().isComplete())
                localOriginating->loader().completed();
            if (m_redirect)
                cancel();

            if (localTop) {
                protect(localTop->navigationScheduler())->scheduleHistoryNavigation(originatingFrame, steps);
                return;
            }
            ASSERT(localOriginating);
            if (!localOriginating)
                return;
            localOriginating->loader().client().dispatchEnqueueHistoryTraversalDelta(steps);
            return;
        }
    }

    if (m_redirect) {
        switch (m_redirect->accumulateHistorySteps(originatingFrame, steps)) {
        case ScheduledNavigation::AccumulateResult::Accumulated:
            return;
        case ScheduledNavigation::AccumulateResult::CancelPending:
            cancel();
            return;
        case ScheduledNavigation::AccumulateResult::NotHandled:
            break;
        }
    }

    // Invalid history navigations (such as history.forward() during a new load) have the side effect of cancelling any scheduled
    // redirects. We also avoid the possibility of cancelling the current load by avoiding the scheduled redirection altogether.
    RefPtr page = m_frame->page();
    CheckedRef backForward = page->backForward();
    if ((steps > 0 && static_cast<unsigned>(steps) > backForward->forwardCount())
        || (steps < 0 && static_cast<unsigned>(-steps) > backForward->backCount())) {
        cancel();
        return;
    }

    RefPtr localFrame = dynamicDowncast<LocalFrame>(m_frame.get());
    if (!localFrame) {
        cancel();
        return;
    }

    schedule(makeUnique<ScheduledHistoryNavigation>(steps));
}

void NavigationScheduler::scheduleHistoryNavigationByKey(const String& key, CompletionHandler<void(ScheduleHistoryNavigationResult)>&& completionHandler)
{
    if (!shouldScheduleNavigation()) {
        completionHandler(ScheduleHistoryNavigationResult::Aborted);
        return;
    }

    schedule(makeUnique<ScheduledHistoryNavigationByKey>(key, WTF::move(completionHandler)));
}

void NavigationScheduler::schedulePageBlock(Document& originDocument)
{
    if (shouldScheduleNavigation())
        schedule(makeUnique<ScheduledPageBlock>(originDocument));
}


void NavigationScheduler::ref() const
{
    m_frame->ref();
}

void NavigationScheduler::deref() const
{
    m_frame->deref();
}

void NavigationScheduler::timerFired()
{
    Ref frame = m_frame.get();
    if (!frame->page())
        return;
    if (frame->page()->defersLoading())
        return;

    NavigationBeforePolicyCheckChange navigationBeforePolicyCheckChange { *this };
    std::unique_ptr<ScheduledNavigation> redirect = std::exchange(m_redirect, nullptr);
    LOG(History, "NavigationScheduler %p timerFired - firing redirect %p", this, redirect.get());

    redirect->fire(frame);
}

void NavigationScheduler::schedule(std::unique_ptr<ScheduledNavigation> redirect)
{
    ASSERT(m_frame->page());

    Ref frame = m_frame.get();
    NavigationBeforePolicyCheckChange navigationBeforePolicyCheckChange { *this };
    RefPtr localFrame = dynamicDowncast<LocalFrame>(frame.get());

    // If a redirect was scheduled during a load, then stop the current load.
    // Otherwise when the current load transitions from a provisional to a
    // committed state, pending redirects may be cancelled.
    // Only do this when the navigation targets the current frame — navigations
    // to new windows (e.g., target=_blank) should not abort the current load.
    if (redirect->wasDuringLoad() && redirect->targetIsCurrentFrame()) {
        if (localFrame) {
            if (RefPtr provisionalDocumentLoader = localFrame->loader().provisionalDocumentLoader())
                provisionalDocumentLoader->stopLoading();
            localFrame->loader().stopLoading(UnloadEventPolicy::UnloadAndPageHide);
        }
    }

    cancel();
    m_redirect = WTF::move(redirect);

    if (localFrame && !localFrame->loader().isComplete() && m_redirect->isLocationChange())
        localFrame->loader().completed();

    if (!m_frame->page())
        return;

    startTimer();
}

void NavigationScheduler::startTimer()
{
    if (!m_redirect)
        return;

    ASSERT(m_frame->page());
    if (m_timer.isActive())
        return;

    Ref frame = m_frame.get();
    if (!m_redirect->shouldStartTimer(frame))
        return;

    Seconds delay = 1_s * m_redirect->delay();
    m_timer.startOneShot(delay);
    m_redirect->didStartTimer(frame, m_timer); // m_redirect may be null on return (e.g. the client canceled the load)
}

void NavigationScheduler::adjustPendingHistoryNavigationForNewBackForwardEntry()
{
    if (Ref top = m_frame->tree().top(); top.ptr() != m_frame.ptr()) {
        if (RefPtr localTop = dynamicDowncast<LocalFrame>(top.get())) {
            // After forwarding, this frame's m_redirect (if any) is some
            // other ScheduledNavigation, not the queued traversal.
            protect(localTop->navigationScheduler())->adjustPendingHistoryNavigationForNewBackForwardEntry();
            return;
        }
    }
    if (!m_redirect)
        return;
    if (m_redirect->adjustForNewBackForwardEntry() == ScheduledNavigation::ShouldCancel::Yes)
        cancel();
}

void NavigationScheduler::cancel(NewLoadInProgress newLoadInProgress)
{
    LOG(History, "NavigationScheduler %p cancel(newLoadInProgress=%d)", this, newLoadInProgress == NewLoadInProgress::Yes);

    NavigationBeforePolicyCheckChange navigationBeforePolicyCheckChange { *this };
    m_timer.stop();

    if (auto redirect = std::exchange(m_redirect, nullptr))
        redirect->didStopTimer(protect(m_frame), newLoadInProgress);
}

bool NavigationScheduler::hasQueuedNavigation() const
{
    return m_redirect && !m_redirect->delay();
}

bool NavigationScheduler::hasNavigationBeforePolicyCheck() const
{
    return hasQueuedNavigation() || m_historyTraversalsAwaitingDecision;
}

void NavigationScheduler::historyTraversalWillAwaitDecision()
{
    NavigationBeforePolicyCheckChange navigationBeforePolicyCheckChange { *this };
    ++m_historyTraversalsAwaitingDecision;
}

void NavigationScheduler::historyTraversalDidReceiveDecision()
{
    NavigationBeforePolicyCheckChange navigationBeforePolicyCheckChange { *this };
    ASSERT(m_historyTraversalsAwaitingDecision);
    --m_historyTraversalsAwaitingDecision;
}

} // namespace WebCore
