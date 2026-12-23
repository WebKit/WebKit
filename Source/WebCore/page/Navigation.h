/*
 * Copyright (C) 2023 Igalia S.L. All rights reserved.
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

#include "BackForwardItemIdentifier.h"
#include "EventTarget.h"
#include "EventTargetInterfaces.h"
#include "FrameIdentifier.h"
#include "GCPersistent.h"
#include "JSDOMPromiseDeferredForward.h"
#include "LocalDOMWindowProperty.h"
#include "NavigateEvent.h"
#include "NavigateEventDispatchResult.h"
#include "NavigationHistoryEntry.h"
#include "NavigationNavigateOptions.h"
#include "NavigationNavigationType.h"
#include "NavigationOptions.h"
#include "NavigationReloadOptions.h"
#include "NavigationTransition.h"
#include <JavaScriptCore/JSCJSValue.h>
#include <wtf/MonotonicTime.h>
#include <wtf/RefCountedAndCanMakeWeakPtr.h>
#include <wtf/Seconds.h>
#include <wtf/text/StringHash.h>

namespace WebCore {

class Document;
class DocumentLoader;
class FormState;
class HistoryItem;
class SerializedScriptValue;
class NavigationActivation;
class NavigationDestination;

// https://html.spec.whatwg.org/multipage/nav-history-apis.html#navigation-api-method-tracker
class NavigationAPIMethodTracker : public RefCounted<NavigationAPIMethodTracker> {
    WTF_MAKE_TZONE_ALLOCATED(NavigationAPIMethodTracker);
public:
    NODELETE static Ref<NavigationAPIMethodTracker> create(JSC::JSGlobalObject&, Ref<DeferredPromise>&& committed, Ref<DeferredPromise>&& finished, JSC::JSValue&& info, RefPtr<SerializedScriptValue>&& serializedState);
    ~NavigationAPIMethodTracker();

    bool operator==(const NavigationAPIMethodTracker& other) const
    {
        // key is optional so we manually identify each tracker.
        return m_identifier == other.m_identifier;
    }

    const String& key() const LIFETIME_BOUND { return m_key; }
    void setKey(const String& key) { m_key = key; }
    JSValueInWrappedObject& info() LIFETIME_BOUND { return m_info; }
    SerializedScriptValue* serializedState() const LIFETIME_BOUND { return m_serializedState.get(); }
    void setSerializedState(RefPtr<SerializedScriptValue>&& serializedState) { m_serializedState = WTF::move(serializedState); }
    DeferredPromise& committedPromise() LIFETIME_BOUND { return m_committedPromise; }
    const DeferredPromise& committedPromise() const LIFETIME_BOUND { return m_committedPromise; }
    DeferredPromise& finishedPromise() LIFETIME_BOUND { return m_finishedPromise; }
    const DeferredPromise& finishedPromise() const LIFETIME_BOUND { return m_finishedPromise; }

    bool hasCommitted() const { return !!m_committedToEntry; }
    bool isSettled() const { return m_state == State::Settled; }

    // https://html.spec.whatwg.org/multipage/nav-history-apis.html#notify-about-the-committed-to-entry
    void commitTo(NavigationHistoryEntry&, NavigationNavigationType);
    // https://html.spec.whatwg.org/multipage/nav-history-apis.html#resolve-the-finished-promise
    void resolveFinished();
    // https://html.spec.whatwg.org/multipage/nav-history-apis.html#reject-the-finished-promise
    void rejectFinished(const Exception&, JSC::JSValue exceptionObject);
    void rejectFinished(JSC::JSValue error);

private:
    NavigationAPIMethodTracker(JSC::JSGlobalObject&, Ref<DeferredPromise>&& committed, Ref<DeferredPromise>&& finished, JSC::JSValue&& info, RefPtr<SerializedScriptValue>&& serializedState);

    enum class IdentifierType { };
    using Identifier = ObjectIdentifier<IdentifierType>;

    // The commit and finish signals can arrive in either order; each promise settles exactly once.
    enum class State : uint8_t {
        Pending,
        FinishedBeforeCommit,
        Committed,
        Settled,
    };

    State m_state { State::Pending };
    String m_key;
    JSValueInWrappedObject m_info;
    RefPtr<SerializedScriptValue> m_serializedState;
    RefPtr<NavigationHistoryEntry> m_committedToEntry;
    const Ref<DeferredPromise> m_committedPromise;
    const Ref<DeferredPromise> m_finishedPromise;
    Identifier m_identifier;
};

enum class ShouldCopyStateObjectFromCurrentEntry : bool { No, Yes };

// Controls whether updateForNavigation should fulfill the committed promise immediately.
// For intercepted traversals, timing depends on handler presence (see spec).
// https://html.spec.whatwg.org/multipage/nav-history-apis.html#notify-about-the-committed-to-entry
enum class ShouldNotifyCommitted : bool { No, Yes };
enum class URLRewritingRestriction : uint8_t { SchemeUsernamePasswordHostOrPort, Path, PathOrQuery };

class Navigation final : public RefCounted<Navigation>, public ScriptWrappableEventTarget, public LocalDOMWindowProperty {
    WTF_MAKE_TZONE_ALLOCATED(Navigation);
public:
    ~Navigation();

    static Ref<Navigation> create(LocalDOMWindow& window) { return adoptRef(*new Navigation(window)); }

    using RefCounted::ref;
    using RefCounted::deref;

    struct UpdateCurrentEntryOptions {
        JSC::JSValue state;
    };

    struct Result {
        RefPtr<DOMPromise> committed;
        RefPtr<DOMPromise> finished;
    };

    const Vector<Ref<NavigationHistoryEntry>>& entries() const LIFETIME_BOUND;
    NavigationHistoryEntry* currentEntry() const;
    NavigationTransition* transition() LIFETIME_BOUND { return m_transition.get(); };
    NavigationActivation* activation() LIFETIME_BOUND { return m_activation.get(); };

    bool canGoBack() const;
    bool canGoForward() const;

    void initializeForNewWindow(std::optional<NavigationNavigationType>, LocalDOMWindow* previousWindow, Document* previousDocument = nullptr);

    Result navigate(JSC::JSGlobalObject&, const String& url, NavigationNavigateOptions&&, Ref<DeferredPromise>&&, Ref<DeferredPromise>&&);

    Result reload(JSC::JSGlobalObject&, NavigationReloadOptions&&, Ref<DeferredPromise>&&, Ref<DeferredPromise>&&);

    Result traverseTo(JSC::JSGlobalObject&, const String& key, NavigationOptions&&, Ref<DeferredPromise>&&, Ref<DeferredPromise>&&);
    Result back(JSC::JSGlobalObject&, NavigationOptions&&, Ref<DeferredPromise>&&, Ref<DeferredPromise>&&);
    Result forward(JSC::JSGlobalObject&, NavigationOptions&&, Ref<DeferredPromise>&&, Ref<DeferredPromise>&&);

    ExceptionOr<void> updateCurrentEntry(UpdateCurrentEntryOptions&&);

    NavigateEventDispatchResult dispatchTraversalNavigateEvent(HistoryItem&);
    NavigateEventDispatchResult dispatchPushReplaceReloadNavigateEvent(const URL&, NavigationNavigationType, bool isSameDocument, FormState*, SerializedScriptValue* classicHistoryAPIState = nullptr, Element* sourceElement = nullptr);
    bool dispatchDownloadNavigateEvent(const URL&, const String& downloadFilename, Element* sourceElement = nullptr);

    void updateForNavigation(Ref<HistoryItem>&&, NavigationNavigationType, ShouldCopyStateObjectFromCurrentEntry = ShouldCopyStateObjectFromCurrentEntry::No, ShouldNotifyCommitted = ShouldNotifyCommitted::Yes);
    void updateForReactivation(Vector<Ref<HistoryItem>>&& newHistoryItems, HistoryItem& reactivatedItem, HistoryItem* previousItem);

    void recursivelyDisposeOfForwardEntriesInParents(BackForwardItemIdentifier, FrameIdentifier navigatedFrameID);

    RefPtr<NavigationActivation> createForPageswapEvent(HistoryItem* newItem, DocumentLoader*, bool fromBackForwardCache);

    void informAboutChildNavigableDestruction();

    void abortOngoingNavigationIfNeeded();
    void abortOngoingNavigationIfStartedBy(NavigateEventIdentifier);
    void discardOngoingNavigationForBackForwardCache();

    NavigationHistoryEntry* findEntryByKey(const String&) const;
    bool suppressNormalScrollRestoration() const { return m_suppressNormalScrollRestorationDuringOngoingNavigation; }

    static std::optional<URLRewritingRestriction> urlRewritingRestriction(const Document&, const URL&);
    static bool documentCanHaveURLRewritten(const Document& document, const URL& targetURL) { return !urlRewritingRestriction(document, targetURL); }

    ExceptionOr<RefPtr<SerializedScriptValue>> serializeState(JSC::JSValue state);

    void setFocusChanged(FocusDidChange changed) { m_focusChangedDuringOngoingNavigation = changed; }

    // EventTarget.
    ScriptExecutionContext* scriptExecutionContext() const final;

    void rejectFinishedPromise(NavigationAPIMethodTracker*);

    NavigationAPIMethodTracker* upcomingTraverseMethodTracker(const String& key) const;
    NavigationAPIMethodTracker* ongoingAPIMethodTracker() const { return m_methodTrackers.ongoing(); }

    void visitAdditionalChildrenInGCThread(JSC::AbstractSlotVisitor&);

    class AbortHandler : public RefCountedAndCanMakeWeakPtr<AbortHandler> {
    public:
        bool wasAborted() const { return m_wasAborted; }

    private:
        friend class Navigation;

        static Ref<AbortHandler> create() { return adoptRef(*new AbortHandler); }
        void markAsAborted() { m_wasAborted = true; }

        bool m_wasAborted { false };
    };
    Ref<AbortHandler> registerAbortHandler();

    // Rate limiter to prevent excessive navigation requests.
    class RateLimiter {
        WTF_MAKE_TZONE_NON_HEAP_ALLOCATABLE(RateLimiter);
        WTF_MAKE_NONCOPYABLE(RateLimiter);
        WTF_MAKE_NONMOVABLE(RateLimiter);
    public:
        RateLimiter() = default;

        bool navigationAllowed();
        bool wasReported() const { return m_limitMessageSent; }
        void markReported() { m_limitMessageSent = true; }

        // Testing support
        void setParametersForTesting(unsigned maxNavigations, Seconds duration)
        {
            m_maxNavigationsPerWindow = maxNavigations;
            m_windowDuration = duration;
            resetForTesting();
        }

        void resetForTesting()
        {
            m_windowStartTime = MonotonicTime::now();
            m_navigationCount = 0;
            m_limitMessageSent = false;
        }

    private:
        friend class Navigation;

        // Sliding window rate limiter: allows 200 navigations per 10 second window (~20/sec sustained).
        // Chromium uses 200 navigations per 10 seconds (same ~20/sec rate):
        // https://source.chromium.org/chromium/chromium/src/+/main:third_party/blink/renderer/core/frame/navigation_rate_limiter.cc
        // Both prevent IPC flooding and stack overflow from recursive navigation patterns.
        unsigned m_maxNavigationsPerWindow { 200 };
        Seconds m_windowDuration { 10_s };

        MonotonicTime m_windowStartTime { MonotonicTime::now() };
        unsigned m_navigationCount { 0 };
        bool m_limitMessageSent { false };
    };

    // Testing support
    RateLimiter& rateLimiterForTesting() LIFETIME_BOUND { return m_rateLimiter; }

    NavigateEvent* ongoingNavigateEvent() LIFETIME_BOUND { return m_ongoingNavigateEvent.get(); } // This may get called on a GC thread.
    bool hasInterceptedOngoingNavigateEvent() const { return m_ongoingNavigateEvent && m_ongoingNavigateEvent->wasIntercepted(); }

    void updateNavigationEntry(Ref<HistoryItem>&&, ShouldCopyStateObjectFromCurrentEntry);

    static Vector<Ref<HistoryItem>> filterHistoryItemsForNavigationAPI(Vector<Ref<HistoryItem>>&&, HistoryItem&);

private:
    explicit Navigation(LocalDOMWindow&);

    // EventTarget.
    enum EventTargetInterfaceType eventTargetInterface() const final;
    void refEventTarget() final { ref(); }
    void derefEventTarget() final { deref(); }

    bool hasEntriesAndEventsDisabled() const;
    Result performTraversal(JSC::JSGlobalObject&, const String& key, NavigationOptions, Ref<DeferredPromise>&& committed, Ref<DeferredPromise>&& finished);
    NavigateEventDispatchResult innerDispatchNavigateEvent(NavigationNavigationType, Ref<NavigationDestination>&&, const String& downloadRequestFilename, FormState* = nullptr, SerializedScriptValue* classicHistoryAPIState = nullptr, Element* sourceElement = nullptr);
    void setupInterceptionState(NavigateEvent&, NavigationNavigationType, NavigationDestination&, Document&, SerializedScriptValue* classicHistoryAPIState);
    bool createTransitionForInterception(NavigateEvent&, NavigationNavigationType, Document&);
    std::optional<NavigateEventDispatchResult> handleSameDocumentNavigation(NavigateEvent&, NavigationNavigationType, NavigationAPIMethodTracker*, AbortController&, Document&);
    void runNavigatePrecommitHandlers(NavigateEvent&, NavigationAPIMethodTracker*, AbortController&, Document&, RefPtr<SerializedScriptValue>&& classicHistoryAPIState);

    void setActivation(HistoryItem* previousItem, std::optional<NavigationNavigationType>);

    RefPtr<NavigationAPIMethodTracker> maybeSetUpcomingNonTraversalTracker(JSC::JSGlobalObject&, Ref<DeferredPromise>&& committed, Ref<DeferredPromise>&& finished, JSC::JSValue info, RefPtr<SerializedScriptValue>&&);
    RefPtr<NavigationAPIMethodTracker> addUpcomingTraverseAPIMethodTracker(JSC::JSGlobalObject&, Ref<DeferredPromise>&& committed, Ref<DeferredPromise>&& finished, const String& key, JSC::JSValue info);
    void resolveFinishedPromise(NavigationAPIMethodTracker*);
    void rejectFinishedPromise(NavigationAPIMethodTracker*, const Exception&, JSC::JSValue exceptionObject);
    void abortOngoingNavigation(NavigateEvent&);
    void notifyCommittedToEntry(NavigationAPIMethodTracker*, NavigationHistoryEntry*, NavigationNavigationType);
    Result apiMethodTrackerDerivedResult(const NavigationAPIMethodTracker&);

    size_t entryIndexOfKey(const String&) const;
    bool hasEntryWithKey(const String&) const;

    void disposeOfForwardEntriesInParents(BackForwardItemIdentifier, FrameIdentifier navigatedFrameID);

    void clearDeferredTraversalIfNeeded();
    void resumeDeferredTraversalIfNeeded();

    // https://html.spec.whatwg.org/multipage/nav-history-apis.html#navigation-api-method-tracker
    class MethodTrackerRegistry {
    public:
        void setUpcomingNonTraverse(Ref<NavigationAPIMethodTracker>&&) WTF_EXCLUDES_LOCK(m_lock);
        void addUpcomingTraverse(const String& key, Ref<NavigationAPIMethodTracker>&&) WTF_EXCLUDES_LOCK(m_lock);
        NavigationAPIMethodTracker* upcomingTraverse(const String& key) const WTF_EXCLUDES_LOCK(m_lock);
        Vector<Ref<NavigationAPIMethodTracker>> upcomingTraverseTrackers() const WTF_EXCLUDES_LOCK(m_lock);
        NODELETE NavigationAPIMethodTracker* ongoing() const WTF_EXCLUDES_LOCK(m_lock);

        RefPtr<NavigationAPIMethodTracker> takeUpcomingNonTraverseIfEquals(NavigationAPIMethodTracker&) WTF_EXCLUDES_LOCK(m_lock);

        // https://html.spec.whatwg.org/multipage/nav-history-apis.html#promote-an-upcoming-api-method-tracker-to-ongoing
        NavigationAPIMethodTracker* promoteUpcomingNonTraverseToOngoing() WTF_EXCLUDES_LOCK(m_lock);
        NavigationAPIMethodTracker* promoteUpcomingTraverseToOngoing(const String& destinationKey) WTF_EXCLUDES_LOCK(m_lock);

        // https://html.spec.whatwg.org/multipage/nav-history-apis.html#navigation-api-method-tracker-clean-up
        void unregister(NavigationAPIMethodTracker&) WTF_EXCLUDES_LOCK(m_lock);

        NODELETE bool isEmpty() const WTF_EXCLUDES_LOCK(m_lock);
        void visitInGCThread(JSC::AbstractSlotVisitor&) const WTF_EXCLUDES_LOCK(m_lock);

    private:
        mutable Lock m_lock;
        RefPtr<NavigationAPIMethodTracker> m_ongoing WTF_GUARDED_BY_LOCK(m_lock);
        RefPtr<NavigationAPIMethodTracker> m_upcomingNonTraverse WTF_GUARDED_BY_LOCK(m_lock);
        HashMap<String, Ref<NavigationAPIMethodTracker>> m_upcomingTraverse WTF_GUARDED_BY_LOCK(m_lock);
    };

    std::optional<size_t> m_currentEntryIndex;
    RefPtr<NavigationTransition> m_transition;
    RefPtr<NavigationActivation> m_activation;
    Vector<Ref<NavigationHistoryEntry>> m_entries;

    GCPersistent<NavigateEvent> m_ongoingNavigateEvent;
    FocusDidChange m_focusChangedDuringOngoingNavigation { FocusDidChange::No };
    bool m_suppressNormalScrollRestorationDuringOngoingNavigation { false };
    MethodTrackerRegistry m_methodTrackers;
    WeakHashSet<AbortHandler> m_abortHandlers;
    bool m_isAbortingSupersededNavigation { false };
    RateLimiter m_rateLimiter;
};

} // namespace WebCore

SPECIALIZE_TYPE_TRAITS_EVENTTARGET(Navigation)
