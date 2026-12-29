/*
 * Copyright (C) 2006-2016 Apple Inc. All rights reserved.
 * Copyright (C) 2008, 2009 Torch Mobile Inc. All rights reserved. (http://www.torchmobile.com/)
 * Copyright (C) Research In Motion Limited 2009. All rights reserved.
 * Copyright (C) 2011 Google Inc. All rights reserved.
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

#pragma once

#include <WebCore/AgentClusterAssignment.h>
#include <WebCore/BackForwardCacheCommitData.h>
#include <WebCore/CachePolicy.h>
#include <WebCore/FrameIdentifier.h>
#include <WebCore/FrameLoaderStateMachine.h>
#include <WebCore/FrameLoaderTypes.h>
#include <WebCore/LayoutMilestone.h>
#include <WebCore/LoaderMalloc.h>
#include <WebCore/NavigateEventDispatchResult.h>
#include <WebCore/NavigationAction.h>
#include <WebCore/NavigationHistoryBehavior.h>
#include <WebCore/NavigationIdentifier.h>
#include <WebCore/NavigationRequester.h>
#include <WebCore/PageIdentifier.h>
#include <WebCore/PendingNavigateEventIdentifier.h>
#include <WebCore/PrivateClickMeasurement.h>
#include <WebCore/ReferrerPolicy.h>
#include <WebCore/RegistrableDomain.h>
#include <WebCore/ResourceLoadNotifier.h>
#include <WebCore/ResourceLoaderOptions.h>
#include <WebCore/ResourceRequestBase.h>
#include <WebCore/ScriptExecutionContextIdentifier.h>
#include <WebCore/SecurityContext.h>
#include <WebCore/StoredCredentialsPolicy.h>
#include <WebCore/Timer.h>
#include <wtf/CheckedRef.h>
#include <wtf/CompletionHandler.h>
#include <wtf/Forward.h>
#include <wtf/HashSet.h>
#include <wtf/OptionSet.h>
#include <wtf/Platform.h>
#include <wtf/UniqueRef.h>
#include <wtf/WallTime.h>
#include <wtf/WeakHashSet.h>
#include <wtf/WeakRef.h>

namespace WebCore {

class Archive;
class CachedFrameBase;
class CachedPage;
class CachedResource;
class Chrome;
class SharedBuffer;
class DOMWrapperWorld;
class Document;
class DocumentLoader;
class Element;
class Event;
class Frame;
class FormState;
class FormSubmission;
class FrameLoadRequest;
class FrameNetworkingContext;
class HistoryController;
class HistoryItem;
class LocalDOMWindow;
class LocalFrameLoaderClient;
class NetworkingContext;
class Node;
class Page;
class PolicyChecker;
class RemoteFrame;
class ResourceError;
class ResourceRequest;
class ResourceResponse;
class SerializedScriptValue;
class SubstituteData;
class DocumentPrefetcher;

enum class IsSameDocumentNavigation : bool;
enum class NewLoadInProgress : bool;
enum class NavigationPolicyDecision : uint8_t;
enum class ShouldTreatAsContinuingLoad : uint8_t;
enum class IsMainResource : bool { No, Yes };
enum class ShouldUpdateAppInitiatedValue : bool { No, Yes };
enum class ClearWindowProperties : bool { No, Yes };
enum class ClearScriptObjects : bool { No, Yes };
enum class ClearFrameView : bool { No, Yes };

struct WindowFeatures;

struct DelegatedBackForwardLoadDecision {
    std::optional<NavigationIdentifier> navigationID;
    AgentClusterAssignment agentClusterAssignment;
    std::optional<RegistrableDomain> unpartitionedStorageSite;
};

NODELETE WEBCORE_EXPORT bool isBackForwardLoadType(FrameLoadType);
NODELETE WEBCORE_EXPORT bool isReload(FrameLoadType);
bool isReloadNavigation(FrameLoadType, const DocumentLoader&);

using ContentPolicyDecisionFunction = CompletionHandler<void(PolicyAction)>;

class FrameLoader final : public CanMakeWeakPtr<FrameLoader> {
    WTF_MAKE_NONCOPYABLE(FrameLoader);
    WTF_DEPRECATED_MAKE_FAST_ALLOCATED_WITH_HEAP_IDENTIFIER(FrameLoader, Loader);
    friend class PolicyChecker;
public:
    FrameLoader(LocalFrame&, CompletionHandler<UniqueRef<LocalFrameLoaderClient>(LocalFrame&, FrameLoader&)>&& clientCreator);
    ~FrameLoader();

    NODELETE WEBCORE_EXPORT void ref() const;
    WEBCORE_EXPORT void deref() const;

    WEBCORE_EXPORT void init();
    void initForSynthesizedDocument(const URL&);

    NODELETE WEBCORE_EXPORT LocalFrame& frame() const;

    PolicyChecker& policyChecker() const LIFETIME_BOUND { return m_policyChecker; }

    HistoryController& history() const LIFETIME_BOUND { return m_history; }

    ResourceLoadNotifier& notifier() const LIFETIME_BOUND { return m_notifier; }

    class SubframeLoader;
    SubframeLoader& subframeLoader() LIFETIME_BOUND { return m_subframeLoader; }
    const SubframeLoader& subframeLoader() const LIFETIME_BOUND { return m_subframeLoader; }

    void setupForMultipartReplace();

    // FIXME: These are all functions which start loads. We have too many.
    WEBCORE_EXPORT void loadFrameRequest(FrameLoadRequest&&, Event*, RefPtr<const FormSubmission>&&, std::optional<PrivateClickMeasurement>&& = std::nullopt); // Called by submitForm, calls loadPostRequest and loadURL.

    WEBCORE_EXPORT void load(FrameLoadRequest&&, std::optional<NavigationRequester>&& crossSiteRequester = std::nullopt);

    WEBCORE_EXPORT bool dispatchPendingNavigateEventAfterNavigationPolicy(PendingNavigateEventIdentifier);

#if ENABLE(WEB_ARCHIVE) || ENABLE(MHTML)
    WEBCORE_EXPORT void loadArchive(Ref<Archive>&&);
#endif
    ResourceLoaderIdentifier loadResourceSynchronously(const ResourceRequest&, ClientCredentialPolicy, const FetchOptions&, const HTTPHeaderMap&, ResourceError&, ResourceResponse&, RefPtr<SharedBuffer>& data, const String& initiatorType = { });

    WEBCORE_EXPORT void changeLocation(const URL&, const AtomString& target, Event*, const ReferrerPolicy&, ShouldOpenExternalURLsPolicy, std::optional<NewFrameOpenerPolicy> = std::nullopt, const AtomString& downloadAttribute = nullAtom(), std::optional<PrivateClickMeasurement>&& = std::nullopt, NavigationHistoryBehavior = NavigationHistoryBehavior::Push, Element* sourceElement = nullptr);
    void changeLocation(FrameLoadRequest&&, Event* = nullptr, std::optional<PrivateClickMeasurement>&& = std::nullopt);
    void submitForm(Ref<FormSubmission>&&);

    WEBCORE_EXPORT void reload(OptionSet<ReloadOption> = { }, bool isRequestFromClientOrUserInput = false);
    WEBCORE_EXPORT void reloadWithOverrideEncoding(const String& overrideEncoding);

    void open(CachedFrameBase&);

    void retryAfterFailedCacheOnlyMainResourceLoad();

    static void reportLocalLoadFailed(LocalFrame*, const String& url);
    static void reportBlockedLoadFailed(LocalFrame&, const URL&);
    static void reportBlockedCredentialedLocalLoadFailed(LocalFrame&, const URL&);

    // FIXME: These are all functions which stop loads. We have too many.
    void stopAllLoadersAndCheckCompleteness();
    WEBCORE_EXPORT void stopAllLoaders(ClearProvisionalItem = ClearProvisionalItem::Yes, StopLoadingPolicy = StopLoadingPolicy::PreventDuringUnloadEvents, NotifyRemoteChildren = NotifyRemoteChildren::Yes);
    WEBCORE_EXPORT void stopForUserCancel(DeferCheckLoadComplete = DeferCheckLoadComplete::No, AbortOngoingNavigation = AbortOngoingNavigation::Yes, NotifyRemoteChildren = NotifyRemoteChildren::Yes);
    void stopForBackForwardCache();
    void stop();
    void stopLoading(UnloadEventPolicy);
    WEBCORE_EXPORT void closeURL();
    // FIXME: detachCurrentDocument() is trying to do too many things. We should break it down into smaller functions.
    void detachCurrentDocument(RefPtr<Document>&& newDocument, ClearWindowProperties = ClearWindowProperties::Yes, ClearScriptObjects = ClearScriptObjects::Yes, ClearFrameView = ClearFrameView::Yes, NOESCAPE const Function<void()>& handleDOMWindowCreation = nullptr);

    NODELETE bool isLoading() const;
    NODELETE WEBCORE_EXPORT bool frameHasLoaded() const;

    WEBCORE_EXPORT int numPendingOrLoadingRequests(bool recurse) const;

    String referrer() const;
    WEBCORE_EXPORT String outgoingReferrer() const;
    WEBCORE_EXPORT URL outgoingReferrerURL();
    String outgoingOrigin() const;

    NODELETE WEBCORE_EXPORT DocumentLoader* activeDocumentLoader() const;
    DocumentLoader* documentLoader() const LIFETIME_BOUND { return m_documentLoader.get(); }
    DocumentLoader* policyDocumentLoader() const LIFETIME_BOUND { return m_policyDocumentLoader.get(); }
    DocumentLoader* provisionalDocumentLoader() const LIFETIME_BOUND { return m_provisionalDocumentLoader.get(); }
    FrameState state() const { return m_state; }

    enum class CanIncludeCurrentDocumentLoader : bool { No, Yes };
    NODELETE WEBCORE_EXPORT RefPtr<DocumentLoader> loaderForWebsitePolicies(CanIncludeCurrentDocumentLoader = CanIncludeCurrentDocumentLoader::Yes) const;

    void setShouldReportResourceTimingToParentFrame(bool value) { m_shouldReportResourceTimingToParentFrame = value; }
    RefPtr<Frame> parentFrameForResourceTiming() const;
    
#if PLATFORM(IOS_FAMILY)
    RetainPtr<CFDictionaryRef> connectionProperties(ResourceLoader*);
#endif
    void receivedMainResourceError(const ResourceError&, LoadWillContinueInAnotherProcess);

    bool willLoadMediaElementURL(URL&, Node&);

    WEBCORE_EXPORT static ResourceError cancelledError(const ResourceRequest&);
    WEBCORE_EXPORT static ResourceError blockedByContentBlockerError(const ResourceRequest&);
    static ResourceError blockedError(const ResourceRequest&);
#if ENABLE(CONTENT_FILTERING)
    static ResourceError blockedByContentFilterError(const ResourceRequest&);
#endif

    NODELETE bool isMultipartReplacing() const;
    NODELETE void setMultipartReplacing();
    bool subframeIsLoading() const;
    void willChangeTitle(DocumentLoader*);
    void didChangeTitle(DocumentLoader*);

    bool shouldTreatURLAsSrcdocDocument(const URL&) const;

    NODELETE WEBCORE_EXPORT FrameLoadType loadType() const;

    CachePolicy subresourceCachePolicy(const URL&) const;

    void didReachLayoutMilestone(OptionSet<LayoutMilestone>);
    void didFirstLayout();
    void restoreScrollPositionAndViewStateSoon();
    void restoreScrollPositionAndViewStateNowIfNeeded();
    void didReachVisuallyNonEmptyState();

    void loadedResourceFromMemoryCache(CachedResource&, ResourceRequest& newRequest, ResourceError&);
    void tellClientAboutPastMemoryCacheLoads();

    void checkLoadComplete(LoadWillContinueInAnotherProcess = LoadWillContinueInAnotherProcess::No);
    WEBCORE_EXPORT void detachFromParent();
    void detachViewsAndDocumentLoader();

    static void addHTTPOriginIfNeeded(ResourceRequest&, const String& origin);
    static void addSameSiteInfoToRequestIfNeeded(ResourceRequest&, const Document* initiator = nullptr);
    static void addSameSiteInfoToRequestIfNeeded(ResourceRequest&, const RemoteFrame& initiator, const URL& firstPartyForCookies);
    static URL partitionedFirstPartyForCookiesForSubframeNavigation(const Document&);

    const LocalFrameLoaderClient& client() const LIFETIME_BOUND { return m_client.get(); }
    LocalFrameLoaderClient& client() LIFETIME_BOUND { return m_client.get(); }

    NODELETE WEBCORE_EXPORT FrameIdentifier frameID() const;

    void setDefersLoading(bool);

    void checkContentPolicy(const ResourceResponse&, ContentPolicyDecisionFunction&&);

    void didExplicitOpen();

    // Callbacks from DocumentWriter
    void didBeginDocument(bool dispatchWindowObjectAvailable, LocalDOMWindow* previousWindow);

    void receivedFirstData();

    void dispatchOnloadEvents(DocumentWasOpenedByScript);
    String userAgent(const URL&) const;
    String navigatorPlatform() const;

    void dispatchDidClearWindowObjectInWorld(DOMWrapperWorld&);
    void dispatchDidClearWindowObjectsInAllWorlds();

    bool checkIfFormActionAllowedByCSP(const URL&, bool didReceiveRedirectResponse, const URL& preRedirectURL) const;

    void resetMultipleFormSubmissionProtection();

    void checkCallImplicitClose();

    void frameDetached();

    WEBCORE_EXPORT void setOutgoingReferrer(const URL&);

    void loadDone(LoadCompletionType);
    void subresourceLoadDone(LoadCompletionType);
    void finishedParsing();
    void checkCompleted();

    bool isComplete() const { return m_isComplete; }
    NODELETE bool isDocumentCompletelyLoaded() const;
    bool loadingFromCachedPage() const { return m_loadingFromCachedPage; }

    void commitProvisionalLoad();
    // https://html.spec.whatwg.org/multipage/browsing-the-web.html#deactivate-a-document-for-a-cross-document-navigation
    // Before a provisional load commits, gives the current document the chance to capture a
    // cross-document view transition into it. Calls proceedWithNavigation once that is done.
    void waitForOutboundViewTransitionCapture(DocumentLoader&, bool fromBackForwardCache, CompletionHandler<void()>&& proceedWithNavigation);
    void provisionalLoadFailedInAnotherProcess();

    void setLoadsSynchronously(bool loadsSynchronously) { m_loadsSynchronously = loadsSynchronously; }
    bool loadsSynchronously() const { return m_loadsSynchronously; }

    FrameLoaderStateMachine& stateMachine() LIFETIME_BOUND { return m_stateMachine; }
    const FrameLoaderStateMachine& stateMachine() const LIFETIME_BOUND { return m_stateMachine; }

    NODELETE void advanceStatePastInitialEmptyDocument();

    WEBCORE_EXPORT RefPtr<Frame> findFrameForNavigation(const AtomString& name, Document* activeDocument = nullptr);

    void applyUserAgentIfNeeded(ResourceRequest&);

    bool shouldInterruptLoadForXFrameOptions(const String&, const URL&, ResourceLoaderIdentifier);

    void completed();
    bool allAncestorsAreComplete() const; // including this
    void clientRedirected(const URL&, double delay, WallTime fireDate, LockBackForwardList);
    void clientRedirectCancelledOrFinished(NewLoadInProgress);

    WEBCORE_EXPORT void setOriginalURLForDownloadRequest(ResourceRequest&);

    bool quickRedirectComing() const { return m_quickRedirectComing; }

    NODELETE WEBCORE_EXPORT bool shouldReplaceHistoryItemInChildFrame() const;

    WEBCORE_EXPORT bool shouldClose();

    enum class PageDismissalType { None, BeforeUnload, PageHide, Unload };
    PageDismissalType pageDismissalEventBeingDispatched() const { return m_pageDismissalEventBeingDispatched; }

    NODELETE WEBCORE_EXPORT NetworkingContext* networkingContext() const;

    void loadProgressingStatusChanged();

    const URL& previousURL() const LIFETIME_BOUND { return m_previousURL; }

    bool isHTTPFallbackInProgress() const { return m_navigationUpgradeToHTTPSBehavior == NavigationUpgradeToHTTPSBehavior::HTTPFallback; }
    NODELETE bool shouldNavigateWithHTTP(bool isSameSiteNavigation) const;
    bool isNavigationUpgradeToHTTPSDisabled() const { return m_navigationUpgradeToHTTPSBehavior == NavigationUpgradeToHTTPSBehavior::Disabled; }
    bool isHTTPFallbackInProgressOrUpgradeDisabled() const { return isHTTPFallbackInProgress() || isNavigationUpgradeToHTTPSDisabled(); }
    void resetHTTPFallbackInProgress() { m_navigationUpgradeToHTTPSBehavior = NavigationUpgradeToHTTPSBehavior::BasedOnPolicy; }
    NavigationUpgradeToHTTPSBehavior navigationUpgradeToHTTPSBehavior() const { return m_navigationUpgradeToHTTPSBehavior; }
    void setNavigationUpgradeToHTTPSBehavior(NavigationUpgradeToHTTPSBehavior behavior) { m_navigationUpgradeToHTTPSBehavior = behavior; }

    WEBCORE_EXPORT void setRedirectedRequestForContinuingHistoryLoad(std::optional<ResourceRequest>&&);

    bool shouldSkipHTTPSUpgradeForSameSiteNavigation() const { return m_shouldSkipHTTPSUpgradeForSameSiteNavigation; }

    WEBCORE_EXPORT void completePageTransitionIfNeeded();
    WEBCORE_EXPORT void setDocumentVisualUpdatesAllowed(bool);

    void setOverrideCachePolicyForTesting(ResourceRequestCachePolicy policy) { m_overrideCachePolicyForTesting = policy; }
    void setOverrideResourceLoadPriorityForTesting(ResourceLoadPriority priority) { m_overrideResourceLoadPriorityForTesting = priority; }
    void setStrictRawResourceValidationPolicyDisabledForTesting(bool disabled) { m_isStrictRawResourceValidationPolicyDisabledForTesting = disabled; }
    bool isStrictRawResourceValidationPolicyDisabledForTesting() { return m_isStrictRawResourceValidationPolicyDisabledForTesting; }

    NODELETE WEBCORE_EXPORT void clearTestingOverrides();

    const URL& provisionalLoadErrorBeingHandledURL() const LIFETIME_BOUND { return m_provisionalLoadErrorBeingHandledURL; }
    void setProvisionalLoadErrorBeingHandledURL(const URL& url) { m_provisionalLoadErrorBeingHandledURL = url; }
    WEBCORE_EXPORT void setProvisionalLoadErrorBeingHandledHistoryItem(Ref<HistoryItem>&&, FrameLoadType);

    NODELETE bool shouldSuppressTextInputFromEditing() const;
    bool isReloadingFromOrigin() const { return m_loadType == FrameLoadType::ReloadFromOrigin; }

    // Used in webarchive loading tests.
    // FIXME: Clean up uses of setAlwaysAllowLocalWebarchive. The AlwaysAllowLocalWebarchive preference replaces it.
    void setAlwaysAllowLocalWebarchive(bool alwaysAllowLocalWebarchive) { m_alwaysAllowLocalWebarchive = alwaysAllowLocalWebarchive; }
    bool alwaysAllowLocalWebarchive() const { return m_alwaysAllowLocalWebarchive; }

    enum class IsServiceWorkerNavigationLoad : bool { No, Yes };
    enum class WillOpenInNewWindow : bool { No, Yes };
    // For subresource requests the FrameLoadType parameter has no effect and can be skipped.
    void updateRequestAndAddExtraFields(ResourceRequest&, IsMainResource, FrameLoadType = FrameLoadType::Standard, ShouldUpdateAppInitiatedValue = ShouldUpdateAppInitiatedValue::Yes, IsServiceWorkerNavigationLoad = IsServiceWorkerNavigationLoad::No, WillOpenInNewWindow = WillOpenInNewWindow::No, Document* = nullptr);

    void scheduleRefreshIfNeeded(Document&, const String& content, IsMetaRefresh);

    void switchBrowsingContextsGroup();

    bool errorOccurredInLoading() const { return m_errorOccurredInLoading; }

    // HistoryController specific.
    void loadItem(HistoryItem&, HistoryItem* fromItem, FrameLoadType, ShouldTreatAsContinuingLoad, ShouldRestoreFromBackForwardCache = ShouldRestoreFromBackForwardCache::Unspecified);
    HistoryItem* requestedHistoryItem() const LIFETIME_BOUND { return m_requestedHistoryItem.get(); }
    WEBCORE_EXPORT void setRequestedHistoryItem(HistoryItem&);
    WEBCORE_EXPORT void loadRequestedHistoryItem(FrameLoadType, PolicyAlreadyDecided = PolicyAlreadyDecided::No);

    void updateURLAndHistory(const URL&, RefPtr<SerializedScriptValue>&& stateObject, NavigationHistoryBehavior = NavigationHistoryBehavior::Replace);

    void clearDeferredTraversal();
    void resumeDeferredTraversal();
    bool hasDeferredTraversal() const { return !!m_deferredTraversalItem; }

    void setWaitingForDelegatedBackForwardLoad() { m_isWaitingForDelegatedBackForwardLoad = true; }
    WEBCORE_EXPORT void clearWaitingForDelegatedBackForwardLoad();
    bool isWaitingForDelegatedBackForwardLoad() const { return m_isWaitingForDelegatedBackForwardLoad; }
    bool hasInFlightLoadDelayingOwnerDocumentLoadEvent() const;
    void setDelegatedBackForwardLoadDecision(DelegatedBackForwardLoadDecision&& decision) { m_delegatedBackForwardLoadDecision = WTF::move(decision); }

    void setRequiredCookiesVersion(uint64_t version) { m_requiredCookiesVersion = version; }
    uint64_t requiredCookiesVersion() const { return m_requiredCookiesVersion; }

    WEBCORE_EXPORT void prefetchDNSIfNeeded(const URL&);

    void prefetch(const URL&, const Vector<String>&, std::optional<ReferrerPolicy>, bool lowPriority = false);
    DocumentPrefetcher& documentPrefetcher() LIFETIME_BOUND { return m_documentPrefetcher.get(); }

    bool loadChildHistoryItemIntoFrame(LocalFrame&);
    WEBCORE_EXPORT void continueLoadURLIntoChildFrame(const URL&, const String& referer, LocalFrame&);
    WEBCORE_EXPORT FrameLoadRequest createFrameLoadRequest(URL&&, const String& referrer);

    bool isDispatchingPageSwapEvent() const  { return m_isDispatchingPageSwapEvent; }

    void updateFirstPartyForCookies();

private:
    enum FormSubmissionCacheLoadPolicy {
        MayAttemptCacheOnlyLoadForFormSubmissionItem,
        MayNotAttemptCacheOnlyLoadForFormSubmissionItem
    };

    NODELETE RefPtr<LocalFrame> nonSrcdocFrame() const;

    NODELETE std::optional<PageIdentifier> pageID() const;
    void executeJavaScriptURL(const URL&, const NavigationAction&);

    bool allChildrenAreComplete() const; // immediate children, not all descendants

    void checkTimerFired();
    void checkCompletenessNow();

    void startCrossOriginParentSyntheticSameDocLoadEventTimer();
    void crossOriginParentSyntheticSameDocLoadEventTimerFired();

    void loadSameDocumentItem(HistoryItem&);
    void loadDifferentDocumentItem(HistoryItem&, HistoryItem* fromItem, FrameLoadType, FormSubmissionCacheLoadPolicy, ShouldTreatAsContinuingLoad, ShouldRestoreFromBackForwardCache = ShouldRestoreFromBackForwardCache::Unspecified, PolicyAlreadyDecided = PolicyAlreadyDecided::No, std::optional<NavigationIdentifier> navigationIDForCacheOnlyLoadRetry = std::nullopt);

    void loadProvisionalItemFromCachedPage();
    void dispatchPageswapEvent(DocumentLoader*, bool fromBackForwardCache, CompletionHandler<void()>&& proceedWithNavigation);

    void setFirstPartyForCookies(const URL&);

    ResourceRequestCachePolicy defaultRequestCachingPolicy(const ResourceRequest&, FrameLoadType, bool isMainResource);

    void clearProvisionalLoad();
    void transitionToCommitted(CachedPage*);
    void frameLoadCompleted();

    SubstituteData defaultSubstituteDataForURL(const URL&);

    bool dispatchBeforeUnloadEvent(Chrome&, FrameLoader* frameLoaderBeingNavigated);
    void dispatchUnloadEvents(UnloadEventPolicy);

    void continueLoadAfterNavigationPolicy(const ResourceRequest&, const FormSubmission*, NavigationPolicyDecision, AllowNavigationToInvalidURL, ShouldRestoreFromBackForwardCache = ShouldRestoreFromBackForwardCache::Unspecified);
    void continueLoadAfterNewWindowPolicy(ResourceRequest&&, RefPtr<const FormSubmission>&&, const AtomString& frameName, const NavigationAction&, ShouldContinuePolicyCheck, AllowNavigationToInvalidURL, NewFrameOpenerPolicy);
    void continueFragmentScrollAfterNavigationPolicy(const ResourceRequest&, const SecurityOrigin* requesterOrigin, bool shouldContinue, NavigationHistoryBehavior);

    bool shouldPerformFragmentNavigation(bool isFormSubmission, const String& httpMethod, FrameLoadType, const URL&);
    void scrollToFragmentWithParentBoundary(const URL&, bool isNewNavigation = true);

    void dispatchDidFailProvisionalLoad(DocumentLoader& provisionalDocumentLoader, const ResourceError&, WillInternallyHandleFailure);
    void checkLoadCompleteForThisFrame(LoadWillContinueInAnotherProcess);
    void handleLoadFailureRecovery(DocumentLoader&, const ResourceError&, bool);

    void setDocumentLoader(RefPtr<DocumentLoader>&&);
    void setPolicyDocumentLoader(RefPtr<DocumentLoader>&&, LoadWillContinueInAnotherProcess = LoadWillContinueInAnotherProcess::No);
    void setProvisionalDocumentLoader(RefPtr<DocumentLoader>&&);
    void scheduleParentCheckCompletedIfNeeded();

    void setState(FrameState);

    void closeOldDataSources();
    void willRestoreFromCachedPage();

    bool shouldReloadToHandleUnreachableURL(DocumentLoader&);

    void dispatchDidCommitLoad(const std::optional<BackForwardCacheCommitData>&);

    void loadWithDocumentLoader(DocumentLoader*, FrameLoadType, RefPtr<const FormSubmission>&&, AllowNavigationToInvalidURL, ShouldRestoreFromBackForwardCache = ShouldRestoreFromBackForwardCache::Unspecified, CompletionHandler<void()>&& = [] { }); // Calls continueLoadAfterNavigationPolicy
    void updateShouldReportResourceTimingToParentFrame(DocumentLoader&, FrameLoadType);
    bool shouldCheckNavigationPolicyAfterDispatchingEvents(DocumentLoader&);
    void load(DocumentLoader&, const SecurityOrigin* requesterOrigin); // Calls loadWithDocumentLoader

    void loadWithNavigationAction(ResourceRequest&&, NavigationAction&&, FrameLoadType, RefPtr<const FormSubmission>&&, AllowNavigationToInvalidURL, ShouldTreatAsContinuingLoad, ShouldRestoreFromBackForwardCache = ShouldRestoreFromBackForwardCache::Unspecified, std::optional<NavigationIdentifier> navigationIDForCacheOnlyLoadRetry = std::nullopt, CompletionHandler<void()>&& = [] { }, ResourceRequest&& originalRequest = { }); // Calls loadWithDocumentLoader

    void loadPostRequest(FrameLoadRequest&&, const String& referrer, FrameLoadType, Event*, RefPtr<const FormSubmission>&&, CompletionHandler<void()>&&);
    void loadURL(FrameLoadRequest&&, const String& referrer, FrameLoadType, Event*, RefPtr<const FormSubmission>&&, std::optional<PrivateClickMeasurement>&&, CompletionHandler<void()>&&);

    NODELETE bool shouldReload(const URL& currentURL, const URL& destinationURL);

    ResourceLoaderIdentifier requestFromDelegate(ResourceRequest&, ResourceError&, const std::optional<NetworkRequestDetails>& = std::nullopt);

    WEBCORE_EXPORT void detachChildren();
    void closeAndRemoveChild(LocalFrame&);

    enum class IsHistoryTraversal : bool { No, Yes };
    void loadInSameDocument(URL&&, RefPtr<SerializedScriptValue> stateObject, const SecurityOrigin* requesterOrigin, bool isNewNavigation, IsHistoryTraversal, NavigationHistoryBehavior historyHandling = NavigationHistoryBehavior::Auto);

    void prepareForLoadStart();
    void provisionalLoadStarted();

    bool didOpenURL();

    void scheduleCheckCompleted();
    void scheduleCheckLoadComplete();
    void startCheckCompleteTimer();

    bool shouldTreatURLAsSameAsCurrent(const SecurityOrigin* requesterOrigin, const URL&) const;

    void dispatchGlobalObjectAvailableInAllWorlds();

    NODELETE bool isNavigationAllowed() const;
    bool didAlreadyDispatchBeforeUnloadEventForCurrentDocument(const DocumentLoader&) const;
    NODELETE bool isStopLoadingAllowed() const;

    enum class LoadContinuingState : uint8_t { NotContinuing, ContinuingWithRequest, ContinuingWithHistoryItem };
    bool shouldTreatCurrentLoadAsContinuingLoad() const { return m_currentLoadContinuingState != LoadContinuingState::NotContinuing; }

    // SubframeLoader specific.
    void loadURLIntoChildFrame(const URL&, const String& referer, LocalFrame&);
    void started();
    void broadcastSubresourceCachePolicyIfChanged();

    // PolicyChecker specific.
    void clearProvisionalLoadForPolicyCheck();
    NODELETE bool hasOpenedFrames() const;

    void updateRequestAndAddExtraFields(Frame&, ResourceRequest&, IsMainResource, FrameLoadType, ShouldUpdateAppInitiatedValue, IsServiceWorkerNavigationLoad, WillOpenInNewWindow, Document*);

    NavigateEventDispatchResult dispatchNavigateEvent(FrameLoadType, const FrameLoadRequest&, bool isSameDocument, FormState* = nullptr, Event* = nullptr, SerializedScriptValue* classicHistoryAPIState = nullptr);
    NavigateEventDispatchResult dispatchNavigateEventForFragmentNavigationFromAnotherProcess(const DocumentLoader&, FrameLoadType, NavigationHistoryBehavior);
    bool shouldDispatchNavigateEventForHistoryTraversal(const HistoryItem&, const HistoryItem* fromItem);

    WeakRef<LocalFrame> m_frame;
    const UniqueRef<LocalFrameLoaderClient> m_client;

    const UniqueRef<PolicyChecker> m_policyChecker;
    const UniqueRef<HistoryController> m_history;
    mutable ResourceLoadNotifier m_notifier;
    const UniqueRef<SubframeLoader> m_subframeLoader;
    mutable FrameLoaderStateMachine m_stateMachine;

    class FrameProgressTracker;
    std::unique_ptr<FrameProgressTracker> m_progressTracker;

    FrameState m_state;
    FrameLoadType m_loadType;

    // Document loaders for the three phases of frame loading. Note that while 
    // a new request is being loaded, the old document loader may still be referenced.
    // E.g. while a new request is in the "policy" state, the old document loader may
    // be consulted in particular as it makes sense to imply certain settings on the new loader.
    RefPtr<DocumentLoader> m_documentLoader;
    RefPtr<DocumentLoader> m_provisionalDocumentLoader;
    RefPtr<DocumentLoader> m_policyDocumentLoader;

    URL m_provisionalLoadErrorBeingHandledURL;

    bool m_quickRedirectComing { false };
    bool m_sentRedirectNotification { false };
    bool m_inStopAllLoaders { false };
    bool m_inClearProvisionalLoadForPolicyCheck { false };
    bool m_isStoppingPolicyCheckForNewLoad { false };
    bool m_shouldReportResourceTimingToParentFrame { true };
    bool m_provisionalLoadHappeningInAnotherProcess { false };
    bool m_provisionalLoadInAnotherProcessDelaysOwnerDocumentLoadEvent { false };

    String m_outgoingReferrer;
    URL m_outgoingReferrerURL;

    bool m_isExecutingJavaScriptFormAction { false };

    bool m_didCallImplicitClose { true };
    bool m_wasUnloadEventEmitted { false };

    PageDismissalType m_pageDismissalEventBeingDispatched { PageDismissalType::None };
    bool m_isComplete { false };
    CachePolicy m_broadcastSubresourceCachePolicy { CachePolicy::Verify };
    bool m_needsToDetachDocument { false };

    URL m_submittedFormURL;

    Timer m_checkTimer;
    Timer m_crossOriginParentSyntheticSameDocLoadEventTimer;
    bool m_shouldCallCheckCompleted { false };
    bool m_shouldCallCheckLoadComplete { false };

    bool m_loadingFromCachedPage { false };

    bool m_currentNavigationHasShownBeforeUnloadConfirmPanel { false };

    bool m_loadsSynchronously { false };

    RefPtr<FrameNetworkingContext> m_networkingContext;

    std::optional<ResourceRequestCachePolicy> m_overrideCachePolicyForTesting;
    std::optional<ResourceLoadPriority> m_overrideResourceLoadPriorityForTesting;
    bool m_isStrictRawResourceValidationPolicyDisabledForTesting { false };

    LoadContinuingState m_currentLoadContinuingState { LoadContinuingState::NotContinuing };

    struct NavigationThatDispatchedBeforeUnloadEvent {
        NavigationIdentifier navigationID;
        ScriptExecutionContextIdentifier documentID;
    };
    std::optional<NavigationThatDispatchedBeforeUnloadEvent> m_lastNavigationThatDispatchedBeforeUnloadEvent;

    bool m_checkingLoadCompleteForDetachment { false };

    URL m_previousURL;
    RefPtr<HistoryItem> m_requestedHistoryItem;

    // A child frame whose back/forward load is delegated to the UIProcess still reports isComplete()
    // on its initial empty document, so this is what keeps its parent from completing.
    bool m_isWaitingForDelegatedBackForwardLoad { false };
    std::optional<DelegatedBackForwardLoadDecision> m_delegatedBackForwardLoadDecision;

    bool m_alwaysAllowLocalWebarchive { false };

    bool m_inStopForBackForwardCache { false };
    NavigationUpgradeToHTTPSBehavior m_navigationUpgradeToHTTPSBehavior { NavigationUpgradeToHTTPSBehavior::BasedOnPolicy };
    std::unique_ptr<ResourceRequest> m_redirectedRequestForContinuingHistoryLoad;
    bool m_shouldSkipHTTPSUpgradeForSameSiteNavigation { false };
    bool m_shouldRestoreScrollPositionAndViewState { false };

    bool m_errorOccurredInLoading { false };
    bool m_doNotAbortNavigationAPI { false };
    bool m_isDispatchingPageSwapEvent { false };
    RefPtr<HistoryItem> m_pendingNavigationAPIItem;
    RefPtr<HistoryItem> m_deferredTraversalItem;
    FrameLoadType m_deferredTraversalLoadType { FrameLoadType::IndexedBackForward };
    uint64_t m_requiredCookiesVersion { 0 };

    const Ref<DocumentPrefetcher> m_documentPrefetcher;

    Function<bool()> m_pendingDispatchNavigateEvent;

    bool m_needsCancellationForContentRuleListCrossOriginRedirect { false };
    bool m_isStoppingForCacheOnlyLoadRetry { false };
};

// This function is called by createWindow() in JSDOMWindowBase.cpp, for example, for
// modal dialog creation.  The lookupFrame is for looking up the frame name in case
// the frame name references a frame different from the openerFrame, e.g. when it is
// "_self" or "_parent".
//
// FIXME: Consider making this function part of an appropriate class (not FrameLoader)
// and moving it to a more appropriate location.
enum class CreatedNewPage : bool { No, Yes };
std::pair<RefPtr<Frame>, CreatedNewPage> createWindow(LocalFrame& openerFrame, FrameLoadRequest&&, WindowFeatures&&);

} // namespace WebCore
