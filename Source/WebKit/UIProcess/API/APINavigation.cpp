/*
 * Copyright (C) 2015-2025 Apple Inc. All rights reserved.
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
#include "APINavigation.h"

#include "APIFrameInfo.h"
#include "BrowsingContextGroup.h"
#include "BrowsingWarning.h"
#include "FrameProcess.h"
#include "WebBackForwardListFrameItem.h"
#include "WebBackForwardListItem.h"
#include "WebFrameProxy.h"
#include <WebCore/ResourceRequest.h>
#include <WebCore/ResourceResponse.h>
#include <wtf/DebugUtilities.h>
#include <wtf/HexNumber.h>
#include <wtf/URL.h>
#include <wtf/text/MakeString.h>

namespace API {
using namespace WebCore;
using namespace WebKit;

SubstituteData::SubstituteData(Vector<uint8_t>&& content, const ResourceResponse& response, WebCore::SubstituteData::SessionHistoryVisibility sessionHistoryVisibility)
    : SubstituteData(WTF::move(content), response.mimeType(), response.textEncodingName(), response.url().string(), nullptr, sessionHistoryVisibility)
{
}


uint64_t Navigation::generateSequenceNumber()
{
    static uint64_t lastSequenceNumber;
    return ++lastSequenceNumber;
}

Navigation::Navigation(WebCore::ProcessIdentifier processID)
    : m_navigationID(WebCore::NavigationIdentifier::generate())
    , m_processID(processID)
{
}

Navigation::Navigation(WebCore::ProcessIdentifier processID, RefPtr<WebBackForwardListItem>&& currentAndTargetItem)
    : m_navigationID(WebCore::NavigationIdentifier::generate())
    , m_processID(processID)
    , m_reloadItem(WTF::move(currentAndTargetItem))
{
}

Navigation::Navigation(WebCore::ProcessIdentifier processID, WebCore::ResourceRequest&& request, RefPtr<WebBackForwardListItem>&& fromItem, std::optional<WebCore::NavigationIdentifier> navigationID)
    : m_navigationID(navigationID ? *navigationID : WebCore::NavigationIdentifier::generate())
    , m_processID(processID)
    , m_originalRequest(WTF::move(request))
    , m_currentRequest(m_originalRequest)
    , m_redirectChain { m_originalRequest.url() }
    , m_fromItem(WTF::move(fromItem))
{
}

Navigation::Navigation(WebCore::ProcessIdentifier processID, Ref<WebBackForwardListFrameItem>&& targetFrameItem, RefPtr<WebBackForwardListItem>&& fromItem, FrameLoadType backForwardFrameLoadType, std::optional<WebCore::NavigationIdentifier> navigationID)
    : m_navigationID(navigationID ? *navigationID : WebCore::NavigationIdentifier::generate())
    , m_processID(processID)
    , m_originalRequest(WTF::URL { targetFrameItem->mainFrame()->url().impl() })
    , m_currentRequest(m_originalRequest)
    , m_targetFrameItem(WTF::move(targetFrameItem))
    , m_fromItem(WTF::move(fromItem))
    , m_backForwardFrameLoadType(backForwardFrameLoadType)
{
}

Navigation::Navigation(WebCore::ProcessIdentifier processID, std::unique_ptr<SubstituteData>&& substituteData)
    : Navigation(processID)
{
    ASSERT(substituteData);
    lazyInitialize(m_substituteData, WTF::move(substituteData));
}

Navigation::Navigation(WebCore::ProcessIdentifier processID, WebCore::ResourceRequest&& simulatedRequest, std::unique_ptr<SubstituteData>&& substituteData, RefPtr<WebKit::WebBackForwardListItem>&& fromItem)
    : Navigation(processID, WTF::move(simulatedRequest), WTF::move(fromItem), std::nullopt)
{
    ASSERT(substituteData);
    lazyInitialize(m_substituteData, WTF::move(substituteData));
}

Navigation::~Navigation() = default;

void Navigation::setOriginatingFrameInfo(Ref<FrameInfo>&& frameInfo)
{
    m_originatingFrameInfo = WTF::move(frameInfo);
}

void Navigation::setBackForwardCacheMainFrameProcess(RefPtr<WebKit::FrameProcess>&& frameProcess)
{
    m_backForwardCacheMainFrameProcess = WTF::move(frameProcess);
}

RefPtr<WebKit::FrameProcess> Navigation::takeBackForwardCacheMainFrameProcess()
{
    return std::exchange(m_backForwardCacheMainFrameProcess, nullptr);
}

void Navigation::setAgentClusterAssignment(const WebCore::SecurityOriginData& origin, const WebCore::AgentClusterAssignment& assignment, RefPtr<WebKit::AgentClusterKeyingReservation>&& reservation)
{
    m_agentClusterOrigin = origin;
    m_agentClusterAssignment = assignment;
    // Once its page no longer tracks it, a navigation can't commit, so it must not keep the keying reserved.
    if (m_canHoldAgentClusterKeyingReservation)
        m_agentClusterKeyingReservation = WTF::move(reservation);
}

void Navigation::clearAgentClusterKeyingReservation()
{
    m_agentClusterKeyingReservation = nullptr;
    m_canHoldAgentClusterKeyingReservation = false;
}

void Navigation::resetRequestStart()
{
    m_requestStart = MonotonicTime::now();
}

void Navigation::setCurrentRequest(ResourceRequest&& request)
{
    m_currentRequest = WTF::move(request);
    m_hasStorageForCurrentSite = false;
    m_isEnhancedSecurityLinkForCurrentSite = false;
    m_unpartitionedStorageSite = std::nullopt;
    m_agentClusterOrigin = { };
    m_agentClusterAssignment = std::nullopt;
}

void Navigation::upgradeCurrentInsecureRequest()
{
    auto url = m_currentRequest.url();
    ResourceRequestBase::upgradeInsecureRequest(url);
    m_currentRequest.setURL(WTF::move(url));
}

void Navigation::appendRedirectionURL(const WTF::URL& url)
{
    if (m_redirectChain.isEmpty() || m_redirectChain.last() != url)
        m_redirectChain.append(url);
}

WebKit::WebBackForwardListItem* Navigation::targetItem() const
{
    return m_targetFrameItem ? m_targetFrameItem->backForwardListItem() : nullptr;
}

bool Navigation::changesMainFrameDocument() const
{
    RefPtr targetItem = this->targetItem();
    RefPtr fromItem = m_fromItem;
    // Going to the current item loads its document again, like HistoryController::itemsAreClones() expects.
    return !targetItem || !fromItem || targetItem == fromItem || targetItem->mainFrameState().documentSequenceNumber != fromItem->mainFrameState().documentSequenceNumber;
}

bool Navigation::isRequestFromClientOrUserInput() const
{
    if (m_requestIsFromClientInput)
        return true;
    return m_lastNavigationAction && m_lastNavigationAction->isRequestFromClientOrUserInput;
}

void Navigation::markRequestAsFromClientInput()
{
    m_requestIsFromClientInput = true;
    if (m_lastNavigationAction)
        m_lastNavigationAction->isRequestFromClientOrUserInput = true;
}

WebCore::SecurityOriginData Navigation::requesterOrigin() const
{
    if (m_lastNavigationAction && m_lastNavigationAction->requester)
        return m_lastNavigationAction->requester->securityOrigin->data();
    return { };
}

WebCore::SecurityOriginData Navigation::originatingFrameSecurityOrigin() const
{
    if (RefPtr originatingFrameInfo = m_originatingFrameInfo) {
        if (RefPtr originatingFrame = WebKit::WebFrameProxy::webFrame(originatingFrameInfo->frameInfoData().frameID))
            return originatingFrame->documentSecurityOriginData();
    }
    return WebCore::SecurityOriginData::createOpaque();
}

void Navigation::setSafeBrowsingCheckOngoing(size_t index, bool ongoing)
{
    if (ongoing)
        m_ongoingSafeBrowsingChecks.add(index);
    else
        m_ongoingSafeBrowsingChecks.remove(index);
}

bool Navigation::safeBrowsingCheckOngoing(size_t index)
{
    return m_ongoingSafeBrowsingChecks.contains(index);
}

bool Navigation::safeBrowsingCheckOngoing()
{
    return !m_ongoingSafeBrowsingChecks.isEmpty();
}

RefPtr<WebKit::BrowsingWarning> Navigation::safeBrowsingWarning()
{
    return m_safeBrowsingWarning;
}

void Navigation::setSafeBrowsingWarning(RefPtr<WebKit::BrowsingWarning>&& safeBrowsingWarning)
{
    if (safeBrowsingWarning)
        m_hadSafeBrowsingWarning = true;
    m_safeBrowsingWarning = WTF::move(safeBrowsingWarning);
}

void Navigation::whenSafeBrowsingCheckCompletes(Function<void()>&& callback)
{
    if (!safeBrowsingCheckOngoing()) {
        callback();
        return;
    }
    m_safeBrowsingCheckCompletionCallbacks.append(WTF::move(callback));
}

void Navigation::fireSafeBrowsingCheckCompletionCallbacks()
{
    for (auto& callback : std::exchange(m_safeBrowsingCheckCompletionCallbacks, { }))
        callback();
}

size_t Navigation::redirectChainIndex(const WTF::URL& url)
{
    size_t index = m_redirectChain.find(url);
    if (index == WTF::notFound)
        index = m_redirectChain.size();
    return index;
}

#if !LOG_DISABLED

WTF::String Navigation::loggingString() const
{
    RefPtr targetItem = this->targetItem();
    return makeString("Most recent URL: "_s, m_currentRequest.url().string(), " Back/forward list item URL: '"_s, targetItem ? targetItem->url() : WTF::String { }, "' (0x"_s, hex(reinterpret_cast<uintptr_t>(targetItem.get())), ')');
}

#endif


void Navigation::setHasStorageForCurrentSite(bool hasStorageForCurrentSite)
{
    m_hasStorageForCurrentSite = hasStorageForCurrentSite;
}

unsigned Navigation::processActivityGroupSizeForTesting() const
{
    if (!std::holds_alternative<Ref<WebKit::ProcessActivityGroup>>(m_clientNavigationActivity))
        return 0;

    return std::get<Ref<WebKit::ProcessActivityGroup>>(m_clientNavigationActivity)->processActivityGroupSizeForTesting();
}

} // namespace API
