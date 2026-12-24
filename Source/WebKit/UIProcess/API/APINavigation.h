/*
 * Copyright (C) 2015-2021 Apple Inc. All rights reserved.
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

#include "APIJSHandle.h"
#include "APIObject.h"
#include "APIWebsitePolicies.h"
#include "FrameInfoData.h"
#include "NavigationActionData.h"
#include "ProcessActivityGroup.h"
#include "ProcessThrottler.h"
#include "WebBackForwardListItem.h"
#include "WebContentMode.h"
#include <WebCore/AdvancedPrivacyProtections.h>
#include <WebCore/AgentClusterAssignment.h>
#include <WebCore/FrameLoaderTypes.h>
#include <WebCore/NavigationIdentifier.h>
#include <WebCore/PrivateClickMeasurement.h>
#include <WebCore/ProcessIdentifier.h>
#include <WebCore/RegistrableDomain.h>
#include <WebCore/ResourceRequest.h>
#include <WebCore/SandboxFlags.h>
#include <WebCore/SecurityOriginData.h>
#include <WebCore/SubstituteData.h>
#include <wtf/HashMap.h>
#include <wtf/ListHashSet.h>
#include <wtf/MonotonicTime.h>
#include <wtf/Ref.h>
#include <wtf/Variant.h>

namespace WebCore {
enum class FrameLoadType : uint8_t;
class ResourceResponse;
}

namespace WebKit {
class AgentClusterKeyingReservation;
class BrowsingWarning;
class FrameProcess;
class WebBackForwardListFrameItem;
}

namespace API {

class FrameInfo;

struct SubstituteData {
    WTF_DEPRECATED_MAKE_STRUCT_FAST_ALLOCATED(SubstituteData);

    SubstituteData(Vector<uint8_t>&& content, const WTF::String& MIMEType, const WTF::String& encoding, const WTF::String& baseURL, API::Object* userData, WebCore::SubstituteData::SessionHistoryVisibility sessionHistoryVisibility = WebCore::SubstituteData::SessionHistoryVisibility::Hidden)
        : content(WTF::move(content))
        , MIMEType(MIMEType)
        , encoding(encoding)
        , baseURL(baseURL)
        , userData(userData)
        , sessionHistoryVisibility(sessionHistoryVisibility)
    { }

    SubstituteData(Vector<uint8_t>&& content, const WebCore::ResourceResponse&, WebCore::SubstituteData::SessionHistoryVisibility);

    Vector<uint8_t> content;
    WTF::String MIMEType;
    WTF::String encoding;
    WTF::String baseURL;
    RefPtr<API::Object> userData;
    WebCore::SubstituteData::SessionHistoryVisibility sessionHistoryVisibility { WebCore::SubstituteData::SessionHistoryVisibility::Hidden };
};

class Navigation : public ObjectImpl<Object::Type::Navigation> {
    WTF_MAKE_NONCOPYABLE(Navigation);
public:
    static Ref<Navigation> create(WebCore::ProcessIdentifier processID, RefPtr<WebKit::WebBackForwardListItem>&& currentAndTargetItem)
    {
        return adoptRef(*new Navigation(processID, WTF::move(currentAndTargetItem)));
    }

    static Ref<Navigation> create(WebCore::ProcessIdentifier processID, Ref<WebKit::WebBackForwardListFrameItem>&& targetFrameItem, RefPtr<WebKit::WebBackForwardListItem>&& fromItem, WebCore::FrameLoadType backForwardFrameLoadType, std::optional<WebCore::NavigationIdentifier> navigationID = std::nullopt)
    {
        return adoptRef(*new Navigation(processID, WTF::move(targetFrameItem), WTF::move(fromItem), backForwardFrameLoadType, navigationID));
    }

    static Ref<Navigation> create(WebCore::ProcessIdentifier processID, WebCore::ResourceRequest&& request, RefPtr<WebKit::WebBackForwardListItem>&& fromItem, std::optional<WebCore::NavigationIdentifier> navigationID = std::nullopt)
    {
        return adoptRef(*new Navigation(processID, WTF::move(request), WTF::move(fromItem), navigationID));
    }

    static Ref<Navigation> create(WebCore::ProcessIdentifier processID, std::unique_ptr<SubstituteData>&& substituteData)
    {
        return adoptRef(*new Navigation(processID, WTF::move(substituteData)));
    }

    static Ref<Navigation> create(WebCore::ProcessIdentifier processID, WebCore::ResourceRequest&& simulatedRequest, std::unique_ptr<SubstituteData>&& substituteData, RefPtr<WebKit::WebBackForwardListItem>&& fromItem)
    {
        return adoptRef(*new Navigation(processID, WTF::move(simulatedRequest), WTF::move(substituteData), WTF::move(fromItem)));
    }

    virtual ~Navigation();

    WebCore::NavigationIdentifier navigationID() const { return m_navigationID; }

    // Orders the navigations by when the UI process learned of them. Their identifiers cannot be compared
    // for that: a web process mints the identifiers of the navigations it starts.
    uint64_t sequenceNumber() const { return m_sequenceNumber; }

    const WebCore::ResourceRequest& originalRequest() const LIFETIME_BOUND { return m_originalRequest; }
    void setCurrentRequest(WebCore::ResourceRequest&&);
    void upgradeCurrentInsecureRequest();
    const WebCore::ResourceRequest& currentRequest() const LIFETIME_BOUND { return m_currentRequest; }

    bool currentRequestIsRedirect() const { return m_lastNavigationAction && !m_lastNavigationAction->redirectResponse.isNull(); }

    bool hasCrossOriginRedirect() const { return m_hasCrossOriginRedirect; }
    void setHasCrossOriginRedirect() { m_hasCrossOriginRedirect = true; }

    WebKit::WebBackForwardListItem* targetItem() const;
    WebKit::WebBackForwardListFrameItem* targetFrameItem() const LIFETIME_BOUND { return m_targetFrameItem.get(); }
    WebKit::WebBackForwardListItem* fromItem() const LIFETIME_BOUND { return m_fromItem.get(); }
    std::optional<WebCore::FrameLoadType> backForwardFrameLoadType() const { return m_backForwardFrameLoadType; }
    WebKit::WebBackForwardListItem* reloadItem() const LIFETIME_BOUND { return m_reloadItem.get(); }

    void appendRedirectionURL(const WTF::URL&);
    const Vector<WTF::URL>& redirectChain() const LIFETIME_BOUND { return m_redirectChain; }
    Vector<WTF::URL> takeRedirectChain() { return WTF::move(m_redirectChain); }
    size_t redirectChainIndex(const WTF::URL&);

    bool wasUserInitiated() const { return m_lastNavigationAction && !!m_lastNavigationAction->userGestureTokenIdentifier; }
    NODELETE bool isRequestFromClientOrUserInput() const;
    NODELETE void markRequestAsFromClientInput();
    void markAsFromLoadData() { m_isFromLoadData = true; }
    bool isFromLoadData() const { return m_isFromLoadData; }

    // Clients never see an alternate HTML load's navigation.
    void markAsAlternateHTMLLoad(const WTF::URL& unreachableURL, const WTF::String& provisionalLoadErrorURL)
    {
        m_isAlternateHTMLLoad = true;
        m_unreachableURL = unreachableURL;
        m_provisionalLoadErrorURL = provisionalLoadErrorURL;
    }
    bool isAlternateHTMLLoad() const { return m_isAlternateHTMLLoad; }
    const WTF::URL& unreachableURL() const LIFETIME_BOUND { return m_unreachableURL; }
    const WTF::String& provisionalLoadErrorURL() const LIFETIME_BOUND { return m_provisionalLoadErrorURL; }

    void setFailedBackForwardNavigation(Navigation& navigation) { m_failedBackForwardNavigation = &navigation; }
    Navigation* failedBackForwardNavigation() const LIFETIME_BOUND { return m_failedBackForwardNavigation.get(); }
    WebKit::WebBackForwardListItem* failedBackForwardItem() const LIFETIME_BOUND
    {
        RefPtr navigation = m_failedBackForwardNavigation;
        return navigation ? navigation->targetItem() : nullptr;
    }
    std::optional<WebCore::FrameLoadType> failedBackForwardLoadType() const { return m_failedBackForwardNavigation ? m_failedBackForwardNavigation->backForwardFrameLoadType() : std::nullopt; }

    bool shouldPerformDownload() const { return m_lastNavigationAction && !m_lastNavigationAction->downloadAttribute.isNull(); }

    bool hasOpenedFrames() const { return m_lastNavigationAction && m_lastNavigationAction->hasOpenedFrames; }
    bool openedByDOMWithOpener() const { return m_lastNavigationAction && m_lastNavigationAction->openedByDOMWithOpener; }
    bool isInitialFrameSrcLoad() const { return m_lastNavigationAction && m_lastNavigationAction->isInitialFrameSrcLoad; }
    WebCore::SecurityOriginData requesterOrigin() const;
    WebCore::SecurityOriginData originatingFrameSecurityOrigin() const;
    WebCore::ShouldOpenExternalURLsPolicy shouldOpenExternalURLsPolicy() const { return m_lastNavigationAction ? m_lastNavigationAction->shouldOpenExternalURLsPolicy : WebCore::ShouldOpenExternalURLsPolicy::ShouldNotAllow; }

    void setUserContentExtensionsEnabled(bool enabled) { m_userContentExtensionsEnabled = enabled; }
    bool userContentExtensionsEnabled() const { return m_userContentExtensionsEnabled; }

    WebCore::LockHistory lockHistory() const { return m_lastNavigationAction ? m_lastNavigationAction->lockHistory : WebCore::LockHistory::No; }
    WebCore::LockBackForwardList lockBackForwardList() const { return m_lastNavigationAction ? m_lastNavigationAction->lockBackForwardList : WebCore::LockBackForwardList::No; }
    WebCore::NavigationHistoryBehavior navigationHistoryBehavior() const { return m_lastNavigationAction ? m_lastNavigationAction->navigationHistoryBehavior : WebCore::NavigationHistoryBehavior::Auto; }

    WTF::String clientRedirectSourceForHistory() const { return m_lastNavigationAction ? m_lastNavigationAction->clientRedirectSourceForHistory : WTF::String(); }
    std::optional<WebCore::OwnerPermissionsPolicyData> ownerPermissionsPolicy() const { return m_lastNavigationAction ? m_lastNavigationAction->ownerPermissionsPolicy : std::nullopt; }

    void setLastNavigationAction(const WebKit::NavigationActionData& navigationAction, RefPtr<JSHandle>&& hitTestJSHandle = nullptr)
    {
        m_lastNavigationAction = navigationAction;
        m_lastNavigationActionHitTestJSHandle = WTF::move(hitTestJSHandle);
    }
    const std::optional<WebKit::NavigationActionData>& lastNavigationAction() const LIFETIME_BOUND { return m_lastNavigationAction; }
    JSHandle* lastNavigationActionHitTestJSHandle() const LIFETIME_BOUND { return m_lastNavigationActionHitTestJSHandle.get(); }

    void setOriginatingFrameInfo(Ref<FrameInfo>&&);
    FrameInfo* originatingFrameInfo() const LIFETIME_BOUND { return m_originatingFrameInfo.get(); }


    void setEffectiveContentMode(WebKit::WebContentMode mode) { m_effectiveContentMode = mode; }
    WebKit::WebContentMode effectiveContentMode() const { return m_effectiveContentMode; }

#if !LOG_DISABLED
    WTF::String loggingString() const;
#endif

    const std::unique_ptr<SubstituteData>& substituteData() const LIFETIME_BOUND { return m_substituteData; }

    const WebCore::PrivateClickMeasurement* privateClickMeasurement() const LIFETIME_BOUND { return m_lastNavigationAction && m_lastNavigationAction->privateClickMeasurement ? &*m_lastNavigationAction->privateClickMeasurement : nullptr; }
    void setClientNavigationActivity(Variant<std::monostate, Ref<WebKit::ProcessThrottler::TimedActivity>, Ref<WebKit::ProcessActivityGroup>>&& activity) { m_clientNavigationActivity = WTF::move(activity); }
    void setIsLoadedWithNavigationShared(bool value) { m_isLoadedWithNavigationShared = value; }

    void setAllowsFragmentNavigationToCurrentURL(bool value) { m_allowsFragmentNavigationToCurrentURL = value; }
    bool allowsFragmentNavigationToCurrentURL() const { return m_allowsFragmentNavigationToCurrentURL; }
    bool isLoadedWithNavigationShared() const { return m_isLoadedWithNavigationShared; }

    // True when goToBackForwardItem actually sent a traversal message to a web process; a per-frame
    // walk can resolve an item yet send nothing, and the traversal queue gates on this.
    void setBackForwardTraversalWasDispatched(bool value) { m_backForwardTraversalWasDispatched = value; }
    bool backForwardTraversalWasDispatched() const { return m_backForwardTraversalWasDispatched; }

    // True once the process a main frame traversal was dispatched to has moved the back/forward cursor to its
    // target item, which it does once, as the traversal starts.
    void setBackForwardCursorMoveDidArrive() { m_backForwardCursorMoveDidArrive = true; }
    bool backForwardCursorMoveDidArrive() const { return m_backForwardCursorMoveDidArrive; }

    void setBackForwardTraversalDidCommitInAnyFrame() { m_backForwardTraversalDidCommitInAnyFrame = true; }
    bool backForwardTraversalDidCommitInAnyFrame() const { return m_backForwardTraversalDidCommitInAnyFrame; }

    void setWebsitePolicies(RefPtr<API::WebsitePolicies>&& policies) { m_websitePolicies = WTF::move(policies); }
    API::WebsitePolicies* websitePolicies() LIFETIME_BOUND { return m_websitePolicies.get(); }

    void setOriginatorAdvancedPrivacyProtections(OptionSet<WebCore::AdvancedPrivacyProtections> advancedPrivacyProtections) { m_originatorAdvancedPrivacyProtections = advancedPrivacyProtections; }
    std::optional<OptionSet<WebCore::AdvancedPrivacyProtections>> originatorAdvancedPrivacyProtections() const { return m_originatorAdvancedPrivacyProtections; }

    void setUnpartitionedStorageSite(std::optional<WebCore::RegistrableDomain>&& site) { m_unpartitionedStorageSite = WTF::move(site); }
    const std::optional<WebCore::RegistrableDomain>& unpartitionedStorageSite() const LIFETIME_BOUND { return m_unpartitionedStorageSite; }

    void setBrowsingContextGroupSwitchDecisionForEmptyDocument(WebCore::BrowsingContextGroupSwitchDecision decision) { m_browsingContextGroupSwitchDecisionForEmptyDocument = decision; }
    WebCore::BrowsingContextGroupSwitchDecision browsingContextGroupSwitchDecisionForEmptyDocument() const { return m_browsingContextGroupSwitchDecisionForEmptyDocument; }

    // The most recent assignment handed out for this navigation, and the origin it was computed for.
    void setAgentClusterAssignment(const WebCore::SecurityOriginData&, const WebCore::AgentClusterAssignment&, RefPtr<WebKit::AgentClusterKeyingReservation>&& = nullptr);
    void clearAgentClusterKeyingReservation();
    const WebCore::SecurityOriginData& agentClusterOrigin() const LIFETIME_BOUND { return m_agentClusterOrigin; }
    const std::optional<WebCore::AgentClusterAssignment>& agentClusterAssignment() const LIFETIME_BOUND { return m_agentClusterAssignment; }

    void setResponseSandboxFlags(WebCore::FrameIdentifier frameID, WebCore::SandboxFlags sandboxFlags) { m_responseSandboxFlags.set(frameID, sandboxFlags); }
    WebCore::SandboxFlags responseSandboxFlags(WebCore::FrameIdentifier frameID) const { return m_responseSandboxFlags.getOptional(frameID).value_or(WebCore::SandboxFlags { }); }

    void setSafeBrowsingCheckOngoing(size_t, bool);
    NODELETE bool safeBrowsingCheckOngoing(size_t);
    NODELETE bool safeBrowsingCheckOngoing();
    void setSafeBrowsingWarning(RefPtr<WebKit::BrowsingWarning>&&);
    NODELETE RefPtr<WebKit::BrowsingWarning> safeBrowsingWarning();
    void whenSafeBrowsingCheckCompletes(Function<void()>&&);
    void fireSafeBrowsingCheckCompletionCallbacks();
    bool hadSafeBrowsingWarning() const { return m_hadSafeBrowsingWarning; }
    MonotonicTime requestStart() const { return m_requestStart; }
    void resetRequestStart();

    WebCore::ProcessIdentifier processID() const { return m_processID; }
    void setProcessID(WebCore::ProcessIdentifier processID) { m_processID = processID; }

    // The process that asked for the policy decision of the last redirect, whose load Web Inspector can continue.
    std::optional<WebCore::ProcessIdentifier> redirectingProcessID() const { return m_redirectingProcessID; }
    void setRedirectingProcessID(WebCore::ProcessIdentifier processID) { m_redirectingProcessID = processID; }

    NODELETE void setHasStorageForCurrentSite(bool);
    bool hasStorageForCurrentSite() const { return m_hasStorageForCurrentSite; }

    void setIsEnhancedSecurityLinkForCurrentSite(bool isEnhancedSecurityLink) { m_isEnhancedSecurityLinkForCurrentSite = isEnhancedSecurityLink; }
    bool isEnhancedSecurityLinkForCurrentSite() const { return m_isEnhancedSecurityLinkForCurrentSite; }

    WebKit::FrameState* backForwardFrameState(WebCore::FrameIdentifier frameID) const LIFETIME_BOUND { return m_backForwardFrameStates.get(frameID); }
    void setBackForwardFrameState(WebCore::FrameIdentifier frameID, Ref<WebKit::FrameState>&& frameState) { m_backForwardFrameStates.set(frameID, WTF::move(frameState)); }

    std::optional<WebCore::ProcessIdentifier> backForwardCacheMainFrameProcessIdentifier() const { return m_backForwardCacheMainFrameProcessIdentifier; }
    void setBackForwardCacheMainFrameProcessIdentifier(WebCore::ProcessIdentifier identifier) { m_backForwardCacheMainFrameProcessIdentifier = identifier; }

    void setCachedWebsitePolicies(RefPtr<API::WebsitePolicies>&& policies) { m_cachedWebsitePolicies = WTF::move(policies); }
    API::WebsitePolicies* cachedWebsitePolicies() const LIFETIME_BOUND { return m_cachedWebsitePolicies.get(); }

    void setCachedContentExtensionsDisabledByReload(bool disabled) { m_cachedContentExtensionsDisabledByReload = disabled; }
    bool cachedContentExtensionsDisabledByReload() const { return m_cachedContentExtensionsDisabledByReload; }

    void setBackForwardCacheMainFrameProcess(RefPtr<WebKit::FrameProcess>&&);
    RefPtr<WebKit::FrameProcess> takeBackForwardCacheMainFrameProcess();

    static constexpr Seconds navigationActivityTimeout { 30_s };

    unsigned processActivityGroupSizeForTesting() const;

private:
    Navigation(WebCore::ProcessIdentifier);
    Navigation(WebCore::ProcessIdentifier, RefPtr<WebKit::WebBackForwardListItem>&&);
    Navigation(WebCore::ProcessIdentifier, WebCore::ResourceRequest&&, RefPtr<WebKit::WebBackForwardListItem>&& fromItem, std::optional<WebCore::NavigationIdentifier>);
    Navigation(WebCore::ProcessIdentifier, Ref<WebKit::WebBackForwardListFrameItem>&& targetItem, RefPtr<WebKit::WebBackForwardListItem>&& fromItem, WebCore::FrameLoadType, std::optional<WebCore::NavigationIdentifier>);
    Navigation(WebCore::ProcessIdentifier, std::unique_ptr<SubstituteData>&&);
    Navigation(WebCore::ProcessIdentifier, WebCore::ResourceRequest&&, std::unique_ptr<SubstituteData>&&, RefPtr<WebKit::WebBackForwardListItem>&& fromItem);

    static uint64_t generateSequenceNumber();

    WebCore::NavigationIdentifier m_navigationID;
    const uint64_t m_sequenceNumber { generateSequenceNumber() };
    WebCore::ProcessIdentifier m_processID;
    std::optional<WebCore::ProcessIdentifier> m_redirectingProcessID;
    WebCore::ResourceRequest m_originalRequest;
    WebCore::ResourceRequest m_currentRequest;
    Vector<WTF::URL> m_redirectChain;

    const RefPtr<WebKit::WebBackForwardListFrameItem> m_targetFrameItem;
    const RefPtr<WebKit::WebBackForwardListItem> m_fromItem;
    const RefPtr<WebKit::WebBackForwardListItem> m_reloadItem;
    std::optional<WebCore::FrameLoadType> m_backForwardFrameLoadType;
    const std::unique_ptr<SubstituteData> m_substituteData;
    std::optional<WebKit::NavigationActionData> m_lastNavigationAction;
    RefPtr<JSHandle> m_lastNavigationActionHitTestJSHandle;
    RefPtr<FrameInfo> m_originatingFrameInfo;
    WebKit::WebContentMode m_effectiveContentMode { WebKit::WebContentMode::Recommended };
    Variant<std::monostate, Ref<WebKit::ProcessThrottler::TimedActivity>, Ref<WebKit::ProcessActivityGroup>> m_clientNavigationActivity;
    bool m_userContentExtensionsEnabled : 1 { true };
    bool m_isLoadedWithNavigationShared : 1 { false };
    bool m_allowsFragmentNavigationToCurrentURL : 1 { false };
    bool m_backForwardTraversalWasDispatched : 1 { false };
    bool m_backForwardCursorMoveDidArrive : 1 { false };
    bool m_backForwardTraversalDidCommitInAnyFrame : 1 { false };
    bool m_requestIsFromClientInput : 1 { false };
    bool m_isFromLoadData : 1 { false };
    bool m_isAlternateHTMLLoad : 1 { false };
    bool m_hadSafeBrowsingWarning : 1 { false };
    bool m_hasStorageForCurrentSite : 1 { false };
    bool m_isEnhancedSecurityLinkForCurrentSite : 1 { false };
    bool m_hasCrossOriginRedirect : 1 { false };
    bool m_cachedContentExtensionsDisabledByReload : 1 { false };
    WTF::URL m_unreachableURL;
    WTF::String m_provisionalLoadErrorURL;
    RefPtr<Navigation> m_failedBackForwardNavigation;
    RefPtr<API::WebsitePolicies> m_websitePolicies;
    RefPtr<API::WebsitePolicies> m_cachedWebsitePolicies;
    std::optional<OptionSet<WebCore::AdvancedPrivacyProtections>> m_originatorAdvancedPrivacyProtections;
    std::optional<WebCore::RegistrableDomain> m_unpartitionedStorageSite;
    WebCore::BrowsingContextGroupSwitchDecision m_browsingContextGroupSwitchDecisionForEmptyDocument { WebCore::BrowsingContextGroupSwitchDecision::StayInGroup };
    WebCore::SecurityOriginData m_agentClusterOrigin;
    std::optional<WebCore::AgentClusterAssignment> m_agentClusterAssignment;
    RefPtr<WebKit::AgentClusterKeyingReservation> m_agentClusterKeyingReservation;
    bool m_canHoldAgentClusterKeyingReservation { true };
    HashMap<WebCore::FrameIdentifier, WebCore::SandboxFlags> m_responseSandboxFlags;
    MonotonicTime m_requestStart { MonotonicTime::now() };
    RefPtr<WebKit::BrowsingWarning> m_safeBrowsingWarning;
    ListHashSet<size_t> m_ongoingSafeBrowsingChecks;
    Vector<Function<void()>> m_safeBrowsingCheckCompletionCallbacks;
    HashMap<WebCore::FrameIdentifier, Ref<WebKit::FrameState>> m_backForwardFrameStates;
    std::optional<WebCore::ProcessIdentifier> m_backForwardCacheMainFrameProcessIdentifier;
    RefPtr<WebKit::FrameProcess> m_backForwardCacheMainFrameProcess;
};

} // namespace API

SPECIALIZE_TYPE_TRAITS_API_OBJECT(Navigation);
