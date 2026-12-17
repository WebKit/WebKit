/*
 * Copyright (C) 2023 Apple Inc. All rights reserved.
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

#include "AgentClusterKeyingReservation.h"
#include "AgentClusterRequest.h"
#include "EnhancedSecurity.h"
#include "LoadedWebArchive.h"
#include "WebProcessProxy.h"
#include <WebCore/AgentClusterAssignment.h>
#include <WebCore/BrowsingContextGroupIdentifier.h>
#include <WebCore/OriginKeyed.h>
#include <WebCore/SecurityOriginData.h>
#include <WebCore/Site.h>
#include <wtf/CompletionHandler.h>
#include <wtf/RefCountedAndCanMakeWeakPtr.h>
#include <wtf/SwiftBridging.h>
#include <wtf/URL.h>
#include <wtf/WeakHashMap.h>
#include <wtf/WeakListHashSet.h>

namespace API {
class PageConfiguration;
class WebsitePolicies;
}

namespace IPC {
class Connection;
}

namespace WebKit {

enum class ShouldSendCloseMessage : bool { No, Yes };

class FrameProcess;
class ProvisionalPageProxy;
class RemotePageProxy;
class WebPageProxy;
class WebPreferences;
class WebProcessPool;

enum class IsMainFrame : bool;

enum class BrowsingContextGroupUpdate : uint8_t { None, AddProcess, AddProcessAndInjectBrowsingContext };

class BrowsingContextGroup : public RefCountedAndCanMakeWeakPtr<BrowsingContextGroup> {
public:
    static Ref<BrowsingContextGroup> create(WebCore::CrossOriginMode crossOriginMode, WebsiteDataStore& websiteDataStore, WebProcessProxy::LockdownMode lockdownMode, EnhancedSecurity enhancedSecurity) { return adoptRef(*new BrowsingContextGroup(crossOriginMode, websiteDataStore, lockdownMode, enhancedSecurity, nullptr)); }
    static Ref<BrowsingContextGroup> createForWebArchive(WebsiteDataStore& websiteDataStore, WebsiteDataStore& replacedDataStore, WebProcessProxy::LockdownMode lockdownMode, EnhancedSecurity enhancedSecurity) { return adoptRef(*new BrowsingContextGroup(WebCore::CrossOriginMode::Shared, websiteDataStore, lockdownMode, enhancedSecurity, &replacedDataStore)); }
    Ref<BrowsingContextGroup> createWithSameWebsiteDataStore(WebCore::CrossOriginMode crossOriginMode, WebProcessProxy::LockdownMode lockdownMode, EnhancedSecurity enhancedSecurity) const { return adoptRef(*new BrowsingContextGroup(crossOriginMode, m_websiteDataStore, lockdownMode, enhancedSecurity, m_replacedDataStoreForWebArchiveLoad.get())); }
    ~BrowsingContextGroup();

    WebCore::BrowsingContextGroupIdentifier identifier() const { return m_identifier; }

    WebCore::CrossOriginMode crossOriginMode() const { return m_crossOriginMode; }
    WebsiteDataStore& websiteDataStore() const LIFETIME_BOUND { return m_websiteDataStore; }
    WebsiteDataStore* replacedDataStoreForWebArchiveLoad() const LIFETIME_BOUND { return m_replacedDataStoreForWebArchiveLoad.get(); }
    bool isForWebArchive() const { return !!m_replacedDataStoreForWebArchiveLoad; }
    WebProcessProxy::LockdownMode lockdownMode() const { return m_lockdownMode; }
    EnhancedSecurity enhancedSecurity() const { return m_enhancedSecurity; }
    NODELETE bool canUseProcessForCrossOriginIsolation(const WebProcessProxy&) const;
    NODELETE bool canUseProcessForEnhancedSecurity(const WebProcessProxy&, const WebPreferences&) const;
    NODELETE bool canUseProcess(const WebProcessProxy&, const WebPreferences&) const;
    NODELETE bool canUseProcessForNavigation(const WebProcessProxy&, const WebsiteDataStore&, WebProcessProxy::LockdownMode, EnhancedSecurity) const;
    NODELETE bool hasSameModesAs(const BrowsingContextGroup&) const;

    NODELETE static bool shouldUseEnhancedSecurityForSharedProcess(const WebPreferences&, WebProcessProxy::LockdownMode);
    void sharedProcessForSite(WebsiteDataStore&, API::WebsitePolicies*, const WebPreferences&, const WebCore::Site&, const WebCore::Site& mainFrameSite, WebProcessProxy::LockdownMode, EnhancedSecurity, API::PageConfiguration&, IsMainFrame, CompletionHandler<void(FrameProcess*)>&&);
    Ref<FrameProcess> ensureProcessForSite(const WebCore::Site&, const WebCore::Site& mainFrameSite, WebProcessProxy&, const WebPreferences&, LoadedWebArchive = LoadedWebArchive::No, BrowsingContextGroupUpdate = BrowsingContextGroupUpdate::AddProcessAndInjectBrowsingContext);
    RefPtr<FrameProcess> processForSite(const WebCore::Site&);
    RefPtr<FrameProcess> processForSite(const WebCore::Site&, ProcessCrossOriginIsolation);
    RefPtr<WebProcessProxy> processForNavigationToSite(const WebCore::Site&, ProcessCrossOriginIsolation, const WebsiteDataStore&, WebProcessProxy::LockdownMode, EnhancedSecurity);
    void addFrameProcess(FrameProcess&);
    void addFrameProcessAndInjectPageContextIf(FrameProcess&, Function<bool(WebPageProxy&)>);
    bool addFrameProcessWithoutInjectingPageContext(FrameProcess&);
    void removeFrameProcess(FrameProcess&);
    void processDidTerminate(WebPageProxy&, WebProcessProxy&);

    void addPage(WebPageProxy&);
    void addRemotePage(WebPageProxy&, Ref<RemotePageProxy>&&);
    void removePage(WebPageProxy&, ShouldSendCloseMessage = ShouldSendCloseMessage::Yes);
    void closeRemotePagesForPage(WebPageProxy&, ShouldSendCloseMessage = ShouldSendCloseMessage::Yes);
    bool hasMultiplePages() const;
    bool hasPageOtherThan(const WebPageProxy&) const;
    void forEachPage(NOESCAPE const Function<void(WebPageProxy&)>&);
    bool hasVisiblePage() const;
    void forEachRemotePage(const WebPageProxy&, NOESCAPE const Function<void(RemotePageProxy&)>&);

    RefPtr<RemotePageProxy> remotePageInProcess(const WebPageProxy&, const WebProcessProxy&);

    RefPtr<RemotePageProxy> takeRemotePageInProcessForProvisionalPage(const WebPageProxy&, const WebProcessProxy&);
    void transitionPageToRemotePage(WebPageProxy&, const WebCore::Site& openerSite);
    void transitionProvisionalPageToRemotePage(ProvisionalPageProxy&, const WebCore::Site& provisionalNavigationFailureSite);

    NODELETE bool hasRemotePages(const WebPageProxy&);

    WebCore::OriginKeyed resolveAgentClusterKeying(const WebCore::SecurityOriginData&, WebCore::OriginKeyed requested);
    std::pair<WebCore::AgentClusterAssignment, RefPtr<AgentClusterKeyingReservation>> assignAgentCluster(const AgentClusterRequest&, AgentClusterKeyingRecording);

    void clearBrowsingContextGroupForTesting();

private:
    friend class AgentClusterKeyingReservation;

    WebCore::OriginKeyed knownAgentClusterKeying(const WebCore::SecurityOriginData&) const;
    RefPtr<AgentClusterKeyingReservation> reserveAgentClusterKeying(const WebCore::SecurityOriginData&, WebCore::OriginKeyed requested);
    void removeAgentClusterKeyingReservation(const AgentClusterKeyingReservation&);
    WebCore::AgentClusterIdentifier agentClusterIdentifier(const WebCore::SecurityOriginData&, WebCore::OriginKeyed, const std::optional<WebCore::SecurityOriginData>& crossOriginIsolationKey);

    BrowsingContextGroup(WebCore::CrossOriginMode, WebsiteDataStore&, WebProcessProxy::LockdownMode, EnhancedSecurity, WebsiteDataStore* replacedDataStoreForWebArchiveLoad);

    RefPtr<FrameProcess> liveSharedProcess();
    void clearSharedProcess();

    WebCore::BrowsingContextGroupIdentifier m_identifier { WebCore::BrowsingContextGroupIdentifier::generate() };
    const WebCore::CrossOriginMode m_crossOriginMode;
    const Ref<WebsiteDataStore> m_websiteDataStore;
    const RefPtr<WebsiteDataStore> m_replacedDataStoreForWebArchiveLoad;
    const WebProcessProxy::LockdownMode m_lockdownMode;
    const EnhancedSecurity m_enhancedSecurity;

    WeakPtr<FrameProcess> m_sharedProcess;
    HashSet<WebCore::Site> m_sharedProcessSites;
    WeakHashSet<WebPageProxy> m_pagesInSharedProcess;

    // A site can have a process for documents with a Document-Isolation-Policy next to its other one, so the
    // key says which of the two it is.
    enum class IsDocumentIsolationPolicyProcess : bool { No, Yes };
    using ProcessMapKey = std::pair<WebCore::Site, IsDocumentIsolationPolicyProcess>;
    ProcessMapKey processMapKey(const FrameProcess&) const;
    bool hasProcessForSite(const WebCore::Site&) const;

    HashMap<ProcessMapKey, WeakPtr<FrameProcess>> m_processMap;
    WeakListHashSet<WebPageProxy> m_pages;
    WeakHashMap<WebPageProxy, HashSet<Ref<RemotePageProxy>>> m_remotePages;

    HashMap<WebCore::SecurityOriginData, WebCore::OriginKeyed> m_historicalAgentClusterKeyMap;
    HashMap<WebCore::SecurityOriginData, WeakPtr<AgentClusterKeyingReservation>> m_agentClusterKeyingReservations;
    HashMap<std::tuple<WebCore::Site, WebCore::SecurityOriginData, WebCore::SecurityOriginData>, WebCore::AgentClusterIdentifier> m_agentClusterIdentifiers;
} DERIVED_CLASS_SWIFT_SHARED_REFERENCE(refBrowsingContextGroup, derefBrowsingContextGroup);

}

#if !ENABLE(SWIFT_BASE_CLASS_ANNOTATIONS)
inline void refBrowsingContextGroup(WebKit::BrowsingContextGroup* WTF_NONNULL obj)
{
    obj->ref();
}

inline void derefBrowsingContextGroup(WebKit::BrowsingContextGroup* WTF_NONNULL obj)
{
    obj->deref();
}
#endif
