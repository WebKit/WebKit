/*
 * Copyright (C) 2011 Google Inc. All rights reserved.
 * Copyright (C) 2015-2026 Apple Inc. All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions are
 * met:
 *
 *     * Redistributions of source code must retain the above copyright
 * notice, this list of conditions and the following disclaimer.
 *     * Redistributions in binary form must reproduce the above
 * copyright notice, this list of conditions and the following disclaimer
 * in the documentation and/or other materials provided with the
 * distribution.
 *     * Neither the name of Google Inc. nor the names of its
 * contributors may be used to endorse or promote products derived from
 * this software without specific prior written permission.
 *
 * THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS
 * "AS IS" AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT
 * LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR
 * A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT
 * OWNER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL,
 * SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT
 * LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE,
 * DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY
 * THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
 * OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

#include "config.h"
#include "ProxyingNetworkAgent.h"

#include "HandleMessage.h"
#include "ProvisionalFrameProxy.h"
#include "ProvisionalPageProxy.h"
#include "ProxyingNetworkAgentMessages.h"
#include "WebFrameProxy.h"
#include "WebInspectorBackendMessages.h"
#include "WebPageProxy.h"
#include "WebProcessProxy.h"
#include "WebsiteDataStore.h"
#include <JavaScriptCore/InspectorProtocolObjects.h>
#include <WebCore/HTTPHeaderMap.h>
#include <WebCore/InspectorIdentifierRegistry.h>
#include <WebCore/InspectorResourceUtilities.h>
#include <WebCore/NetworkInterception.h>
#include <WebCore/NetworkLoadMetrics.h>
#include <WebCore/ProcessQualified.h>
#include <optional>
#include <tuple>
#include <utility>
#include <wtf/Borrow.h>
#include <wtf/Function.h>
#include <wtf/MonotonicTime.h>
#include <wtf/StdLibExtras.h>
#include <wtf/URL.h>
#include <wtf/text/Base64.h>

namespace Inspector {

using namespace WebCore;
using WebKit::ShouldNotifyWebProcess;

WTF_MAKE_TZONE_ALLOCATED_IMPL(ProxyingNetworkAgent);

static Protocol::Page::ResourceType toProtocolResourceType(ResourceType type)
{
    switch (type) {
    case ResourceType::Document:
        return Protocol::Page::ResourceType::Document;
    case ResourceType::StyleSheet:
        return Protocol::Page::ResourceType::StyleSheet;
    case ResourceType::Image:
        return Protocol::Page::ResourceType::Image;
    case ResourceType::Font:
        return Protocol::Page::ResourceType::Font;
    case ResourceType::Script:
        return Protocol::Page::ResourceType::Script;
    case ResourceType::XHR:
        return Protocol::Page::ResourceType::XHR;
    case ResourceType::Fetch:
        return Protocol::Page::ResourceType::Fetch;
    case ResourceType::Ping:
        return Protocol::Page::ResourceType::Ping;
    case ResourceType::Beacon:
        return Protocol::Page::ResourceType::Beacon;
    case ResourceType::WebSocket:
        return Protocol::Page::ResourceType::WebSocket;
#if ENABLE(APPLICATION_MANIFEST)
    case ResourceType::ApplicationManifest:
        return Protocol::Page::ResourceType::Other;
#endif
    case ResourceType::EventSource:
        return Protocol::Page::ResourceType::EventSource;
    case ResourceType::Other:
        return Protocol::Page::ResourceType::Other;
    }
    ASSERT_NOT_REACHED();
    return Protocol::Page::ResourceType::Other;
}

static Protocol::Network::Response::Source toProtocolResponseSource(ResourceResponse::Source source)
{
    switch (source) {
    case ResourceResponse::Source::DOMCache:
    case ResourceResponse::Source::LegacyApplicationCachePlaceholder:
    case ResourceResponse::Source::Unknown:
        return Protocol::Network::Response::Source::Unknown;
    case ResourceResponse::Source::Network:
        return Protocol::Network::Response::Source::Network;
    case ResourceResponse::Source::MemoryCache:
    case ResourceResponse::Source::MemoryCacheAfterValidation:
        return Protocol::Network::Response::Source::MemoryCache;
    case ResourceResponse::Source::DiskCache:
    case ResourceResponse::Source::DiskCacheAfterValidation:
        return Protocol::Network::Response::Source::DiskCache;
    case ResourceResponse::Source::ServiceWorker:
        return Protocol::Network::Response::Source::ServiceWorker;
    case ResourceResponse::Source::InspectorOverride:
        return Protocol::Network::Response::Source::InspectorOverride;
    }
    ASSERT_NOT_REACHED();
    return Protocol::Network::Response::Source::Unknown;
}

// Raw monotonic seconds, not seconds elapsed on an InspectorEnvironment stopwatch: timestamps here
// come from several WebContent processes and have to share an epoch to land on one waterfall. See
// ResourceUtilities::buildObjectForTiming.
static double monotonicTimeToProtocolSeconds(MonotonicTime time)
{
    return time.secondsSinceEpoch().value();
}

static RefPtr<Protocol::Network::Response> buildObjectForResourceResponse(const ResourceResponse& response, std::optional<MonotonicTime> resourceLoadStartTime)
{
    if (response.isNull())
        return nullptr;

    auto responseObject = Protocol::Network::Response::create()
        .setUrl(response.url().string())
        .setStatus(response.httpStatusCode())
        .setStatusText(response.httpStatusText().impl())
        .setHeaders(ResourceUtilities::buildObjectForHeaders(response.httpHeaderFields()))
        .setMimeType(response.mimeType().impl())
        .setSource(toProtocolResponseSource(response.source()))
        .release();

    // Redirects and memory-cache hits have no start time, because they have no ResourceLoader and
    // that is what keeps the timings, so there is no phase breakdown to report for them.
    if (resourceLoadStartTime) {
        auto* metrics = response.deprecatedNetworkLoadMetricsOrNull();
        responseObject->setTiming(ResourceUtilities::buildObjectForTiming(metrics ? *metrics : NetworkLoadMetrics::emptyMetrics(), *resourceLoadStartTime, monotonicTimeToProtocolSeconds));
    }

    if (auto& certificateInfo = response.certificateInfo())
        responseObject->setSecurity(ResourceUtilities::buildObjectForSecurity(*certificateInfo));

    return responseObject;
}

ProxyingNetworkAgent::ProxyingNetworkAgent(WebKit::WebPageAgentContext& context)
    : InspectorAgentBase("Network"_s, context)
    , m_frontendDispatcher(makeUniqueRef<NetworkFrontendDispatcher>(context.frontendRouter))
    , m_backendDispatcher(NetworkBackendDispatcher::create(protect(context.backendDispatcher), this))
    , m_inspectedPage(context.inspectedPage)
{
}

ProxyingNetworkAgent::~ProxyingNetworkAgent()
{
    // Backstop in case Inspector teardown bypasses willDestroyFrontendAndBackend().
    removeAllRegisteredReceivers();
}

void ProxyingNetworkAgent::removeAllRegisteredReceivers()
{
    // Use the pinned WebProcessProxy refs rather than WebProcessProxy::processForIdentifier(),
    // which can return null when the process has been destructed but its receiver map entry
    // has not yet been torn down. The pin guarantees the process (and its receiver map) is
    // still alive here so removeMessageReceiver() can decrement m_messageReceiverMapCount.
    for (auto& [key, _] : std::exchange(m_instrumentedProcessPageCounts, { })) {
        auto [processID, pageID] = key;
        RefPtr webProcess = m_pinnedInstrumentedProcesses.get(processID);
        ASSERT(webProcess);
        if (!webProcess)
            continue;
        webProcess->removeMessageReceiver(Messages::ProxyingNetworkAgent::messageReceiverName(), pageID);
    }
    m_pinnedInstrumentedProcesses.clear();
    m_frameRecord.clear();
}

void ProxyingNetworkAgent::didCreateFrontendAndBackend()
{
    std::ignore = enable();
}

void ProxyingNetworkAgent::willDestroyFrontendAndBackend(DisconnectReason)
{
    std::ignore = disable();
}

void ProxyingNetworkAgent::enableInstrumentationForProcess(WebKit::WebProcessProxy& webProcess, WebCore::PageIdentifier pageID)
{
    auto key = std::make_pair(webProcess.coreProcessIdentifier(), pageID);
    if (++m_instrumentedProcessPageCounts.add(key, 0).iterator->value > 1)
        return;

    m_pinnedInstrumentedProcesses.ensure(webProcess.coreProcessIdentifier(), [&] {
        return Ref { webProcess };
    });
    webProcess.addMessageReceiver(Messages::ProxyingNetworkAgent::messageReceiverName(), pageID, *this);
    webProcess.send(Messages::WebInspectorBackend::EnableNetworkInstrumentation { }, pageID);

    // Catch a newly-instrumented process up to the latched network overrides.
    if (!m_extraRequestHeaders.isEmpty())
        webProcess.send(Messages::WebInspectorBackend::SetExtraHTTPHeaders { m_extraRequestHeaders }, pageID);
    if (m_resourceCachingDisabled)
        webProcess.send(Messages::WebInspectorBackend::SetResourceCachingDisabled { m_resourceCachingDisabled }, pageID);
    if (!m_clearResourceDataOnNavigate)
        webProcess.send(Messages::WebInspectorBackend::SetClearResourceDataOnNavigate { m_clearResourceDataOnNavigate }, pageID);
}

void ProxyingNetworkAgent::disableInstrumentationForProcess(WebKit::WebProcessProxy& webProcess, WebCore::PageIdentifier pageID, WebKit::ShouldNotifyWebProcess shouldNotifyWebProcess)
{
    auto processID = webProcess.coreProcessIdentifier();
    auto key = std::make_pair(processID, pageID);
    auto it = m_instrumentedProcessPageCounts.find(key);
    if (it == m_instrumentedProcessPageCounts.end())
        return;

    if (--it->value > 0)
        return;

    m_instrumentedProcessPageCounts.remove(it);
    if (shouldNotifyWebProcess == ShouldNotifyWebProcess::Yes)
        webProcess.send(Messages::WebInspectorBackend::DisableNetworkInstrumentation { }, pageID);
    webProcess.removeMessageReceiver(Messages::ProxyingNetworkAgent::messageReceiverName(), pageID);

    // Drop the pin once this process has no remaining page registrations.
    bool processStillHasRegistrations = false;
    for (auto& entry : m_instrumentedProcessPageCounts) {
        if (entry.key.first == processID) {
            processStillHasRegistrations = true;
            break;
        }
    }
    if (!processStillHasRegistrations)
        didRemoveLastRegistrationForProcess(processID);
}

void ProxyingNetworkAgent::didRemoveLastRegistrationForProcess(WebCore::ProcessIdentifier processID)
{
    m_pinnedInstrumentedProcesses.remove(processID);

    // Loads in this process no longer report to us, so a paused one can't be resolved through this agent.
    auto isInProcess = [processID](auto& entry) {
        return entry.value.processIdentifier() == processID;
    };
    m_pendingInterceptRequests.removeIf(isInProcess);
    m_pendingInterceptResponses.removeIf(isInProcess);
    m_resourcesForContinuedDocumentRequestIds.removeIf(isInProcess);

    closeWebSocketsForProcess(processID);
}

void ProxyingNetworkAgent::registerFrame(WebKit::WebFrameProxy& frame)
{
    if (!m_enabled)
        return;

    // A terminated subframe process has no page for the frame.
    if (auto pageID = frame.webPageIDInCurrentProcess()) {
        Ref process = frame.process();
        if (m_frameRecord.add(frame.frameID(), { process->coreProcessIdentifier(), *pageID }, IsProvisionalFrame::No))
            enableInstrumentationForProcess(process, *pageID);
    }

    if (RefPtr provisionalFrame = frame.provisionalFrame())
        registerProvisionalFrame(*provisionalFrame);
}

void ProxyingNetworkAgent::registerProvisionalFrame(const WebKit::ProvisionalFrameProxy& provisionalFrame)
{
    if (!m_enabled)
        return;

    Ref process = provisionalFrame.process();
    auto pageID = protect(m_inspectedPage)->webPageIDInProcess(process);
    if (m_frameRecord.add(protect(provisionalFrame.frame())->frameID(), { process->coreProcessIdentifier(), pageID }, IsProvisionalFrame::Yes))
        enableInstrumentationForProcess(process, pageID);
}

void ProxyingNetworkAgent::registerProvisionalPage(const WebKit::ProvisionalPageProxy& provisionalPage)
{
    if (!m_enabled)
        return;

    // Provisional pages that reuse the main frame share this registration, and an older one can outlive the creation
    // of the next, so the newer page takes it over.
    auto frameID = protect(provisionalPage.mainFrame())->frameID();
    unregisterFrame(frameID, IsProvisionalFrame::Yes);

    Ref process = provisionalPage.process();
    auto pageID = provisionalPage.webPageID();
    m_frameRecord.add(frameID, { process->coreProcessIdentifier(), pageID }, IsProvisionalFrame::Yes);
    enableInstrumentationForProcess(process, pageID);
}

void ProxyingNetworkAgent::unregisterProvisionalPage(const WebKit::ProvisionalPageProxy& provisionalPage)
{
    // Does nothing if a newer provisional page took the registration over.
    auto key = m_frameRecord.takeIfForPage(protect(provisionalPage.mainFrame())->frameID(), provisionalPage.webPageID(), IsProvisionalFrame::Yes);
    if (!key)
        return;

    // processDidTerminate() already dropped the key and the pin of a terminated process.
    if (RefPtr process = m_pinnedInstrumentedProcesses.get(key->first))
        disableInstrumentationForProcess(*process, key->second, WebKit::ShouldNotifyWebProcess::Yes);
}

bool ProxyingNetworkAgent::unregisterFrame(WebCore::FrameIdentifier frameID, IsProvisionalFrame isProvisional, std::optional<InstrumentedFrameRecord::Key> closedPage)
{
    auto key = m_frameRecord.take(frameID, isProvisional);
    if (!key)
        return false;

    auto otherKind = isProvisional == IsProvisionalFrame::Yes ? IsProvisionalFrame::No : IsProvisionalFrame::Yes;
    if (auto otherKey = m_frameRecord.get(frameID, otherKind); !otherKey || otherKey->first != key->first)
        closeWebSocketsForFrame(key->first, frameID);

    // processDidTerminate() already dropped the key and the pin of a terminated process.
    if (RefPtr process = m_pinnedInstrumentedProcesses.get(key->first))
        disableInstrumentationForProcess(*process, key->second, closedPage && *key == *closedPage ? WebKit::ShouldNotifyWebProcess::No : WebKit::ShouldNotifyWebProcess::Yes);
    return true;
}

void ProxyingNetworkAgent::didCommitProvisionalFrame(WebCore::FrameIdentifier frameID)
{
    unregisterFrame(frameID, IsProvisionalFrame::No);
    if (auto provisionalKey = m_frameRecord.take(frameID, IsProvisionalFrame::Yes))
        m_frameRecord.add(frameID, *provisionalKey, IsProvisionalFrame::No);
}

void ProxyingNetworkAgent::forEachInstrumentedProcess(NOESCAPE const Function<void(WebKit::WebProcessProxy&, PageIdentifier)>& function)
{
    for (auto& [key, _] : borrow(m_instrumentedProcessPageCounts)) {
        auto [processID, pageID] = key;
        RefPtr webProcess = m_pinnedInstrumentedProcesses.get(processID);
        ASSERT(webProcess);
        if (!webProcess)
            continue;
        function(*webProcess, pageID);
    }
}

String ProxyingNetworkAgent::prepareRequestIdHandoffForRedirect(WebCore::NavigationIdentifier navigationID, std::optional<WebCore::ProcessIdentifier> redirectingProcessID, WebCore::ProcessIdentifier targetProcessID)
{
    if (!m_enabled || !redirectingProcessID)
        return { };

    // Only a load of the process that asked for the redirect policy can be picked, whatever other processes report.
    auto loaderId = IdentifierRegistry::protocolLoaderId(navigationID);
    for (auto& entry : borrow(m_activeDocumentLoads)) {
        if (entry.key.processIdentifier() != *redirectingProcessID || entry.value.loaderId != loaderId)
            continue;
        m_pendingRequestIdHandoffs.set(loaderId, RequestIdHandoff { entry.value.requestId, targetProcessID, entry.value.frameID });
        return entry.value.requestId;
    }
    return { };
}

void ProxyingNetworkAgent::didDiscardProvisionalLoad(WebCore::NavigationIdentifier navigationID, WebCore::ProcessIdentifier processID)
{
    failRequestIdHandoffsMatching([discardedLoaderId = IdentifierRegistry::protocolLoaderId(navigationID), processID](auto& loaderId, auto& handoff) {
        return loaderId == discardedLoaderId && handoff.processID == processID;
    });
}

void ProxyingNetworkAgent::willDestroyFrame(WebCore::FrameIdentifier frameID)
{
    failRequestIdHandoffsMatching([frameID](auto&, auto& handoff) {
        return handoff.frameID == frameID;
    });
}

void ProxyingNetworkAgent::failRequestIdHandoffsMatching(NOESCAPE const Function<bool(const String&, const RequestIdHandoff&)>& predicate)
{
    Vector<String> failedRequestIds;
    m_pendingRequestIdHandoffs.removeIf([&](auto& entry) {
        if (!predicate(entry.key, entry.value))
            return false;
        failedRequestIds.append(entry.value.requestId);
        return true;
    });

    Ref protectedThis { *this };
    auto timestamp = monotonicTimeToProtocolSeconds(MonotonicTime::now());
    for (auto& requestId : borrow(failedRequestIds)) {
        m_activeDocumentLoads.removeIf([&](auto& entry) {
            return entry.value.requestId == requestId;
        });
        if (m_enabled)
            m_frontendDispatcher->loadingFailed(requestId.impl(), timestamp, "Load cancelled"_si, true);
    }
}

void ProxyingNetworkAgent::processDidTerminate(WebKit::WebProcessProxy& webProcess)
{
    // The frames of a terminated subframe process have no page ID to release their registrations. Keep their records,
    // which say that the frames are in the attached frame tree.
    auto processID = webProcess.coreProcessIdentifier();
    m_instrumentedProcessPageCounts.removeIf([&](auto& entry) {
        if (entry.key.first != processID)
            return false;
        webProcess.removeMessageReceiver(Messages::ProxyingNetworkAgent::messageReceiverName(), entry.key.second);
        return true;
    });
    didRemoveLastRegistrationForProcess(processID);

    // Unlike the state above, the document loads of a process that is only no longer instrumented stay: the process
    // can have given a load up to another process, which takes its requestId when it reports the load.
    failRequestIdHandoffsMatching([processID](auto&, auto& handoff) {
        return handoff.processID == processID;
    });
    m_activeDocumentLoads.removeIf([processID](auto& entry) {
        return entry.key.processIdentifier() == processID;
    });
}

CommandResult<void> ProxyingNetworkAgent::enable()
{
    // FIXME: <https://webkit.org/b/308890> Only needed under Site Isolation; without it,
    // InspectorNetworkAgent in the single WebContent process handles network events.
    Ref inspectedPage = m_inspectedPage;
    Ref prefs = inspectedPage->preferences();
    if (!prefs->siteIsolationEnabled())
        return { };

    if (m_enabled)
        return { };

    m_enabled = true;

    for (RefPtr frame = inspectedPage->mainFrame(); frame; frame = frame->traverseNext().frame)
        registerFrame(*frame);

    // Released by willDestroyProvisionalPage, or carried to the committed main frame by didCommitProvisionalPage.
    if (RefPtr provisionalPage = inspectedPage->provisionalPageProxy())
        registerProvisionalPage(*provisionalPage);

    // Processes that host this page's WebPage but no frame (e.g. the process of a popup in the same browsing context group,
    // which holds only a remote page). They were instrumented when enable() registered every process once, so keep doing that.
    // Nothing releases these per frame, so they are held on purpose until disable(): a process that later hosts a frame and
    // loses it goes 1->2->1 and stays registered.
    inspectedPage->forEachWebContentProcess([&](auto& webProcess, auto pageID) {
        if (m_instrumentedProcessPageCounts.contains(std::make_pair(webProcess.coreProcessIdentifier(), pageID)))
            return;
        Ref protectedWebProcess { webProcess };
        enableInstrumentationForProcess(protectedWebProcess, pageID);
    });

    return { };
}

CommandResult<void> ProxyingNetworkAgent::disable()
{
    // Web Inspector's interception patterns go away with the domain, and the loads it paused go on
    // unchanged. Other consumers keep theirs. Mirrors InspectorNetworkAgent::disable(). This comes
    // before the early return because the interception commands do not require Network.enable, so
    // patterns can be in place while the domain is not enabled.
    continuePendingInterceptions();
    m_interceptionEnabled = false;
    m_interceptPatterns.clear();
    updateInterceptPatterns();

    if (!m_enabled)
        return { };

    m_enabled = false;
    m_openWebSockets.clear();

    // Force-teardown: disable all processes unconditionally, bypassing the
    // refcount discipline in disableInstrumentationForProcess(). This is
    // correct because disable() is called when the Network domain is torn
    // down entirely -- no per-frame refcount preservation is needed.
    //
    // Iterate the registration map, not forEachWebContentProcess(): under
    // Site Isolation a process may have swapped out while still holding our
    // message receiver, in which case forEachWebContentProcess() would no
    // longer enumerate it. The pinned process refs (see m_pinnedInstrumentedProcesses)
    // keep the WebProcessProxy alive long enough for the send + remove below.
    forEachInstrumentedProcess([](auto& webProcess, auto pageID) {
        webProcess.send(Messages::WebInspectorBackend::DisableNetworkInstrumentation { }, pageID);
    });
    removeAllRegisteredReceivers();

    // Reset latched Network overrides. This agent outlives frontend disconnect/reconnect, so a
    // future frontend must not inherit stale state; the WebProcess side is undone by the
    // DisableNetworkInstrumentation messages above. Mirrors InspectorNetworkAgent::disable().
    m_extraRequestHeaders = { };
    m_resourceCachingDisabled = false;
    m_clearResourceDataOnNavigate = true;
#if ENABLE(INSPECTOR_NETWORK_THROTTLING)
    protect(protect(m_inspectedPage)->websiteDataStore())->setEmulatedConditions(std::nullopt, 0_s);
#endif

    m_activeDocumentLoads.clear();
    m_pendingRequestIdHandoffs.clear();
    m_resourcesForContinuedDocumentRequestIds.clear();

    return { };
}

CommandResult<void> ProxyingNetworkAgent::setExtraHTTPHeaders(Ref<JSON::Object>&& headersMoveIn)
{
    const Ref headers = WTF::move(headersMoveIn);
    HTTPHeaderMap headerMap;
    for (auto& entry : headers.get()) {
        Ref value = entry.value;
        if (String stringValue = value->asString(); !!stringValue)
            headerMap.set(entry.key.get(), stringValue);
    }
    m_extraRequestHeaders = WTF::move(headerMap);

    forEachInstrumentedProcess([&](auto& webProcess, auto pageID) {
        webProcess.send(Messages::WebInspectorBackend::SetExtraHTTPHeaders { m_extraRequestHeaders }, pageID);
    });

    return { };
}

// An empty error string on a reply is the AsyncReplyError synthesized on connection loss (the
// target WebProcess is gone); report that explicitly instead of surfacing it to the frontend as a
// spurious success. A non-empty error is a genuine backend failure and is forwarded verbatim.
static String replyFailureString(const String& replyError)
{
    if (!replyError.isEmpty())
        return replyError;
    return "Target WebProcess for requestId is no longer available"_s;
}

// Resolve a requestId-routed command to the WebContent process that performed the load. The
// requestId encodes the owning process identifier (see IdentifierRegistry::protocolRequestId); on
// failure the returned string is the frontend-facing error. Shared by the requestId-routed
// commands (getResponseBody, getSerializedCertificate), which then issue their own async IPC to the
// resolved process.
static CommandResultOf<Ref<WebKit::WebProcessProxy>, PageIdentifier, ResourceLoaderIdentifier> resolveRequestProcess(WebKit::WebPageProxy& inspectedPage, std::optional<ResourceID> resource)
{
    if (!resource)
        return makeUnexpected("Invalid requestId format"_s);

    auto processIdentifier = resource->processIdentifier();
    auto resourceID = resource->object();

    RefPtr<WebKit::WebProcessProxy> targetProcess;
    std::optional<PageIdentifier> targetPageID;
    inspectedPage.forEachWebContentProcessIncludingProvisionalPage([&](auto& webProcess, auto pageID) {
        if (webProcess.coreProcessIdentifier() == processIdentifier) {
            targetProcess = &webProcess;
            targetPageID = pageID;
        }
    });

    if (!targetProcess || !targetPageID)
        return makeUnexpected("WebProcess not found for requestId"_s);

    return { { targetProcess.releaseNonNull(), *targetPageID, resourceID } };
}

void ProxyingNetworkAgent::getResponseBody(StringImpl* requestId, Ref<GetResponseBodyCallback>&& callbackMoveIn)
{
    Ref callback = WTF::move(callbackMoveIn);
    auto resolved = resolveRequestProcess(protect(m_inspectedPage), resourceForRequestId(requestId));
    if (!resolved) {
        callback->sendFailure(WTF::move(resolved.error()));
        return;
    }

    auto [targetProcess, targetPageID, resourceID] = WTF::move(resolved.value());
    targetProcess->sendWithAsyncReply(
        Messages::WebInspectorBackend::GetResponseBody { resourceID },
        [callback = WTF::move(callback)](std::expected<std::pair<String, bool>, String>&& result) mutable {
            if (result) {
                auto& [content, base64Encoded] = result.value();
                callback->sendSuccess(content.impl(), base64Encoded);
            } else
                callback->sendFailure(replyFailureString(result.error()).releaseImpl());
        },
        targetPageID);
}

void ProxyingNetworkAgent::getSerializedCertificate(StringImpl* requestId, Ref<GetSerializedCertificateCallback>&& callbackMoveIn)
{
    Ref callback = WTF::move(callbackMoveIn);
    auto resolved = resolveRequestProcess(protect(m_inspectedPage), resourceForRequestId(requestId));
    if (!resolved) {
        callback->sendFailure(WTF::move(resolved.error()));
        return;
    }

    auto [targetProcess, targetPageID, resourceID] = WTF::move(resolved.value());
    targetProcess->sendWithAsyncReply(
        Messages::WebInspectorBackend::GetSerializedCertificate { resourceID },
        [callback = WTF::move(callback)](std::expected<String, String>&& result) mutable {
            if (result)
                callback->sendSuccess(result.value().impl());
            else
                callback->sendFailure(replyFailureString(result.error()).releaseImpl());
        },
        targetPageID);
}

CommandResult<void> ProxyingNetworkAgent::setResourceCachingDisabled(bool disabled)
{
    m_resourceCachingDisabled = disabled;

    forEachInstrumentedProcess([&](auto& webProcess, auto pageID) {
        webProcess.send(Messages::WebInspectorBackend::SetResourceCachingDisabled { disabled }, pageID);
    });

    return { };
}

CommandResult<void> ProxyingNetworkAgent::setClearResourceDataOnNavigate(bool clearResourceDataOnNavigate)
{
    m_clearResourceDataOnNavigate = clearResourceDataOnNavigate;

    protect(m_inspectedPage)->forEachWebContentProcess([&](auto& webProcess, auto pageID) {
        webProcess.send(Messages::WebInspectorBackend::SetClearResourceDataOnNavigate { clearResourceDataOnNavigate }, pageID);
    });

    return { };
}

void ProxyingNetworkAgent::loadResource(StringImpl* frameId, StringImpl* url, Ref<LoadResourceCallback>&& callbackMoveIn)
{
    Ref callback = WTF::move(callbackMoveIn);
    // Routed by frame (frameId + URL), unlike getResponseBody which is routed by requestId: decode the
    // frame's hosting process from the frameId and forward the load to that process's WebInspectorBackend.
    auto parsed = IdentifierRegistry::parseProtocolFrameId(frameId);
    if (!parsed) {
        callback->sendFailure("Invalid frameId format"_s);
        return;
    }

    auto [processIdentifier, frameID] = *parsed;

    RefPtr<WebKit::WebProcessProxy> targetProcess;
    std::optional<PageIdentifier> targetPageID;

    protect(m_inspectedPage)->forEachWebContentProcess([&](auto& webProcess, auto pageID) {
        if (webProcess.coreProcessIdentifier() == processIdentifier) {
            targetProcess = &webProcess;
            targetPageID = pageID;
        }
    });

    if (!targetProcess || !targetPageID) {
        callback->sendFailure("WebProcess not found for frameId"_s);
        return;
    }

    targetProcess->sendWithAsyncReply(
        Messages::WebInspectorBackend::LoadResource { frameID, url },
        [callback = WTF::move(callback)](std::expected<std::tuple<String, String, int>, String>&& result) mutable {
            if (result) {
                auto& [content, mimeType, status] = result.value();
                callback->sendSuccess(content.impl(), mimeType.impl(), status);
            } else if (!result.error().isEmpty())
                callback->sendFailure(result.error().impl());
            else {
                // Empty error string == AsyncReplyError synthesized on connection loss (target
                // WebProcess is gone), matching getResponseBody.
                callback->sendFailure("Target WebProcess for frameId is no longer available"_s);
            }
        },
        *targetPageID);
}

void ProxyingNetworkAgent::resolveWebSocket(StringImpl* requestId, StringImpl* objectGroup, Ref<ResolveWebSocketCallback>&& callbackMoveIn)
{
    Ref callback = WTF::move(callbackMoveIn);
    // Routed by the process encoded in the requestId. The owning process wraps the socket with its frame's
    // injected script, so the returned object id is only meaningful on that frame's target; the frontend
    // pairs it with the frame target, as it does for DOM node ids.
    auto parsed = IdentifierRegistry::parseProtocolWebSocketRequestId(requestId);
    if (!parsed) {
        callback->sendFailure("Missing web socket for given requestId"_s);
        return;
    }

    auto [processIdentifier, channelID] = *parsed;

    Ref inspectedPage = m_inspectedPage;

    RefPtr<WebKit::WebProcessProxy> targetProcess;
    std::optional<PageIdentifier> targetPageID;
    inspectedPage->forEachWebContentProcess([&](auto& webProcess, auto pageID) {
        if (webProcess.coreProcessIdentifier() == processIdentifier) {
            targetProcess = &webProcess;
            targetPageID = pageID;
        }
    });

    if (!targetProcess || !targetPageID) {
        callback->sendFailure("WebProcess not found for requestId"_s);
        return;
    }

    targetProcess->sendWithAsyncReply(
        Messages::WebInspectorBackend::ResolveWebSocket { channelID, objectGroup },
        [callback = WTF::move(callback)](std::expected<String, String>&& result) mutable {
            if (!result) {
                callback->sendFailure(replyFailureString(result.error()).releaseImpl());
                return;
            }

            RefPtr value = JSON::Value::parseJSON(result.value());
            if (!value || !value->asObject()) {
                callback->sendFailure("Internal error: unable to cast WebSocket"_s);
                return;
            }

            callback->sendSuccess(Protocol::BindingTraits<Protocol::Runtime::RemoteObject>::runtimeCast(value.releaseNonNull()));
        },
        *targetPageID);
}

// Network interception under Site Isolation. Web Inspector is one consumer of the page's
// interception authority (WebPageProxy::setNetworkInterceptPatterns, owner Inspector); WebDriver
// BiDi is the other. A matching load pauses in the NetworkInterceptionSink of the WebContent
// process that started it, FrameNetworkAgentProxy reports the pause here, and the Network.intercept*
// commands resolve it in that process through WebPageProxy::resolveNetworkInterception. The
// requestId of a paused load names the process (see IdentifierRegistry::protocolRequestId), so
// the commands work for loads of every frame of the page, whichever process hosts it.

static NetworkInterceptionPhase toInterceptionPhase(Protocol::Network::NetworkStage stage)
{
    switch (stage) {
    case Protocol::Network::NetworkStage::Request:
        return NetworkInterceptionPhase::BeforeRequestSent;
    case Protocol::Network::NetworkStage::Response:
        return NetworkInterceptionPhase::ResponseStarted;
    }
    ASSERT_NOT_REACHED();
    return NetworkInterceptionPhase::ResponseStarted;
}

static InterceptPattern toInterceptPattern(StringImpl* url, Protocol::Network::NetworkStage stage, const std::optional<bool>& caseSensitive, const std::optional<bool>& isRegex)
{
    return InterceptPattern {
        NetworkInterceptOwner::Inspector,
        toInterceptionPhase(stage),
        InspectorURLPattern { url, caseSensitive.value_or(true), isRegex.value_or(false) },
    };
}

static bool isSiteIsolationEnabled(WebKit::WebPageProxy& page)
{
    return protect(page.preferences())->siteIsolationEnabled();
}

void ProxyingNetworkAgent::updateInterceptPatterns(CompletionHandler<void()>&& completionHandler)
{
    Ref inspectedPage = m_inspectedPage;

    // Without Site Isolation the WebContent process's own Network agent intercepts; the authority
    // must not hold Web Inspector's patterns twice.
    Vector<InterceptPattern> patterns;
    if (m_interceptionEnabled && isSiteIsolationEnabled(inspectedPage))
        patterns = m_interceptPatterns;
    // The authority calls back once every process hosting a frame of the page has the patterns.
    inspectedPage->setNetworkInterceptPatterns(NetworkInterceptOwner::Inspector, WTF::move(patterns), WTF::move(completionHandler));
}

void ProxyingNetworkAgent::continuePendingInterceptions()
{
    Ref inspectedPage = m_inspectedPage;
    auto pendingRequests = std::exchange(m_pendingInterceptRequests, { });
    auto pendingResponses = std::exchange(m_pendingInterceptResponses, { });

    for (auto& resourceID : borrow(pendingRequests).values())
        inspectedPage->resolveNetworkInterception(resourceID, NetworkInterceptOwner::Inspector, NetworkInterceptionPhase::BeforeRequestSent, { });
    for (auto& resourceID : borrow(pendingResponses).values())
        inspectedPage->resolveNetworkInterception(resourceID, NetworkInterceptOwner::Inspector, NetworkInterceptionPhase::ResponseStarted, { });
}

// The configuration commands fail with InspectorNetworkAgent's errors, so the frontend and the
// tests see one behavior, with one intended difference: setting the interception state it already
// has succeeds (see setInterceptionEnabled). They reply only once every WebContent process hosting
// a frame of the page has the new patterns, so a load that starts after the reply sees them.

void ProxyingNetworkAgent::setInterceptionEnabled(bool enabled, Ref<SetInterceptionEnabledCallback>&& callbackMoveIn)
{
    Ref callback = WTF::move(callbackMoveIn);
    // Unlike InspectorNetworkAgent, setting the current state again is not an error: under Site
    // Isolation the frontend enables interception on this target only once the first frame target
    // appears (NetworkManager.initializeTarget), possibly after a client already enabled it.
    if (m_interceptionEnabled == enabled) {
        callback->sendSuccess();
        return;
    }

    m_interceptionEnabled = enabled;
    updateInterceptPatterns([callback = WTF::move(callback)] {
        callback->sendSuccess();
    });

    if (!m_interceptionEnabled)
        continuePendingInterceptions();
}

void ProxyingNetworkAgent::addInterception(StringImpl* url, Protocol::Network::NetworkStage stage, std::optional<bool>&& caseSensitive, std::optional<bool>&& isRegex, Ref<AddInterceptionCallback>&& callbackMoveIn)
{
    Ref callback = WTF::move(callbackMoveIn);
    if (!m_interceptPatterns.appendIfNotContains(toInterceptPattern(url, stage, caseSensitive, isRegex))) {
        callback->sendFailure("Intercept for given url, given isRegex, and given stage already exists"_s);
        return;
    }

    updateInterceptPatterns([callback = WTF::move(callback)] {
        callback->sendSuccess();
    });
}

void ProxyingNetworkAgent::removeInterception(StringImpl* url, Protocol::Network::NetworkStage stage, std::optional<bool>&& caseSensitive, std::optional<bool>&& isRegex, Ref<RemoveInterceptionCallback>&& callbackMoveIn)
{
    Ref callback = WTF::move(callbackMoveIn);
    if (!m_interceptPatterns.removeAll(toInterceptPattern(url, stage, caseSensitive, isRegex))) {
        callback->sendFailure("Missing intercept for given url, given isRegex, and given stage"_s);
        return;
    }

    updateInterceptPatterns([callback = WTF::move(callback)] {
        callback->sendSuccess();
    });
}

static ASCIILiteral missingPendingInterceptError(NetworkInterceptionPhase phase)
{
    return phase == NetworkInterceptionPhase::BeforeRequestSent ? "Missing pending intercept request for given requestId"_s : "Missing pending intercept response for given requestId"_s;
}

CommandResult<void> ProxyingNetworkAgent::resolveInterception(StringImpl* requestId, NetworkInterceptionPhase phase, NetworkInterceptionResolution&& resolution)
{
    // Like InspectorNetworkAgent, a paused response can only go on or be replaced, never failed.
    if (phase == NetworkInterceptionPhase::ResponseStarted && resolution.action == NetworkInterceptionAction::Fail)
        return makeUnexpected("Unable to fail an intercepted response"_s);

    auto& pendingInterceptions = phase == NetworkInterceptionPhase::BeforeRequestSent ? m_pendingInterceptRequests : m_pendingInterceptResponses;
    auto it = pendingInterceptions.find(requestId);
    if (it == pendingInterceptions.end())
        return makeUnexpected(missingPendingInterceptError(phase));
    auto resourceID = it->value;
    pendingInterceptions.remove(it);

    // The process that paused the load applies the resolution. A load that went away in the
    // meantime ignores it, like the single-process agent ignores a load in a terminal state.
    protect(m_inspectedPage)->resolveNetworkInterception(resourceID, NetworkInterceptOwner::Inspector, phase, WTF::move(resolution));
    return { };
}

static Vector<std::pair<String, String>> headerPairs(const JSON::Object& headers)
{
    Vector<std::pair<String, String>> pairs;
    for (auto& [name, value] : headers) {
        String headerValue = protect(value)->asString();
        if (!!headerValue)
            pairs.append({ name.get(), headerValue });
    }
    return pairs;
}

static std::optional<Vector<uint8_t>> decodeContent(StringView content, bool base64Encoded)
{
    if (base64Encoded)
        return base64Decode(content);
    auto utf8 = makeUTF8CString(content);
    return Vector<uint8_t> { byteCast<uint8_t>(utf8.span()) };
}

CommandResult<void> ProxyingNetworkAgent::interceptContinue(StringImpl* requestId, Protocol::Network::NetworkStage networkStage)
{
    return resolveInterception(requestId, toInterceptionPhase(networkStage), { });
}

CommandResult<void> ProxyingNetworkAgent::interceptWithRequest(StringImpl* requestId, StringImpl* url, StringImpl* method, RefPtr<JSON::Object>&& headersMoveIn, StringImpl* postData)
{
    const RefPtr headers = WTF::move(headersMoveIn);
    if (!m_pendingInterceptRequests.contains(requestId))
        return makeUnexpected(missingPendingInterceptError(NetworkInterceptionPhase::BeforeRequestSent));

    NetworkInterceptionResolution resolution;
    if (!!url)
        resolution.url = URL({ }, url);
    if (!!method)
        resolution.method = method;
    if (headers)
        resolution.headers = headerPairs(*headers);
    if (!!postData) {
        auto body = base64Decode(postData);
        if (!body)
            return makeUnexpected("Unable to decode given postData"_s);
        resolution.body = SharedBuffer::create(WTF::move(*body));
    }

    return resolveInterception(requestId, NetworkInterceptionPhase::BeforeRequestSent, WTF::move(resolution));
}

CommandResult<void> ProxyingNetworkAgent::interceptWithResponse(StringImpl* requestId, StringImpl* content, bool base64Encoded, StringImpl* mimeType, std::optional<int>&& status, StringImpl* statusText, RefPtr<JSON::Object>&& headersMoveIn)
{
    const RefPtr headers = WTF::move(headersMoveIn);
    if (!m_pendingInterceptResponses.contains(requestId))
        return makeUnexpected(missingPendingInterceptError(NetworkInterceptionPhase::ResponseStarted));

    auto body = decodeContent(content, base64Encoded);
    if (!body)
        return makeUnexpected("Unable to decode given content"_s);

    NetworkInterceptionResolution resolution;
    resolution.action = NetworkInterceptionAction::Fulfill;
    resolution.body = SharedBuffer::create(WTF::move(*body));
    resolution.statusCode = status;
    if (!!statusText)
        resolution.reasonPhrase = statusText;
    if (!!mimeType)
        resolution.mimeType = mimeType;
    if (headers)
        resolution.headers = headerPairs(*headers);

    return resolveInterception(requestId, NetworkInterceptionPhase::ResponseStarted, WTF::move(resolution));
}

CommandResult<void> ProxyingNetworkAgent::interceptRequestWithResponse(StringImpl* requestId, StringImpl* content, bool base64Encoded, StringImpl* mimeType, int status, StringImpl* statusText, Ref<JSON::Object>&& headersMoveIn)
{
    const Ref headers = WTF::move(headersMoveIn);
    if (!m_pendingInterceptRequests.contains(requestId))
        return makeUnexpected(missingPendingInterceptError(NetworkInterceptionPhase::BeforeRequestSent));

    auto body = decodeContent(content, base64Encoded);
    if (!body)
        return makeUnexpected("Unable to decode given content"_s);

    NetworkInterceptionResolution resolution;
    resolution.action = NetworkInterceptionAction::Fulfill;
    resolution.body = SharedBuffer::create(WTF::move(*body));
    resolution.statusCode = status;
    resolution.reasonPhrase = statusText;
    resolution.mimeType = mimeType;
    resolution.headers = headerPairs(headers);

    return resolveInterception(requestId, NetworkInterceptionPhase::BeforeRequestSent, WTF::move(resolution));
}

static NetworkInterceptionErrorType toInterceptionErrorType(Protocol::Network::ResourceErrorType errorType)
{
    switch (errorType) {
    case Protocol::Network::ResourceErrorType::General:
        return NetworkInterceptionErrorType::General;
    case Protocol::Network::ResourceErrorType::AccessControl:
        return NetworkInterceptionErrorType::AccessControl;
    case Protocol::Network::ResourceErrorType::Cancellation:
        return NetworkInterceptionErrorType::Cancellation;
    case Protocol::Network::ResourceErrorType::Timeout:
        return NetworkInterceptionErrorType::Timeout;
    }
    ASSERT_NOT_REACHED();
    return NetworkInterceptionErrorType::General;
}

CommandResult<void> ProxyingNetworkAgent::interceptRequestWithError(StringImpl* requestId, Protocol::Network::ResourceErrorType errorType)
{
    NetworkInterceptionResolution resolution;
    resolution.action = NetworkInterceptionAction::Fail;
    resolution.errorType = toInterceptionErrorType(errorType);
    return resolveInterception(requestId, NetworkInterceptionPhase::BeforeRequestSent, WTF::move(resolution));
}

#if ENABLE(INSPECTOR_NETWORK_THROTTLING)

CommandResult<void> ProxyingNetworkAgent::setEmulatedConditions(std::optional<int>&& bandwidth, std::optional<int>&& latency)
{
    if (bandwidth && *bandwidth < 0)
        return makeUnexpected("bandwidth cannot be negative"_s);

    if (latency && *latency < 0)
        return makeUnexpected("latency cannot be negative"_s);

    std::optional<uint64_t> bandwidthBytesPerSecond;
    if (bandwidth)
        bandwidthBytesPerSecond = *bandwidth;

    protect(protect(m_inspectedPage)->websiteDataStore())->setEmulatedConditions(bandwidthBytesPerSecond, Seconds::fromMilliseconds(latency.value_or(0)));
    return { };
}

#endif // ENABLE(INSPECTOR_NETWORK_THROTTLING)

String ProxyingNetworkAgent::requestIdForResource(ResourceID resourceID) const
{
    if (auto documentLoad = m_activeDocumentLoads.getOptional(resourceID))
        return documentLoad->requestId;
    return IdentifierRegistry::protocolRequestId(resourceID.processIdentifier(), resourceID.object());
}

std::optional<ResourceID> ProxyingNetworkAgent::resourceForRequestId(StringImpl* requestId) const
{
    if (auto resource = m_resourcesForContinuedDocumentRequestIds.getOptional(requestId))
        return resource;
    auto parsed = IdentifierRegistry::parseProtocolRequestId(requestId);
    if (!parsed)
        return std::nullopt;
    return ResourceID { parsed->second, parsed->first };
}

// IPC message handlers from WebProcess FrameNetworkAgentProxy.

void ProxyingNetworkAgent::requestWillBeSent(IPC::Connection& connection, ResourceID resourceID, FrameID frameID, const String& loaderId, const String& targetID, const String& documentURL, const ResourceRequest& request, const RequestExtras& requestExtras, std::optional<ResourceResponse>&& redirectResponse, ResourceType resourceType, double timestamp, double walltime, InitiatorData&& initiator)
{
    // A load can take the requestId of a load in another process, so only the process that performs the load may name it.
    MESSAGE_CHECK_BASE(resourceID.processIdentifier() == WebKit::WebProcessProxy::fromConnection(connection)->coreProcessIdentifier(), connection);

    if (!m_enabled)
        return;

    if (resourceType == ResourceType::Document && !m_activeDocumentLoads.contains(resourceID) && !loaderId.isEmpty()) {
        // Only a process that the UIProcess handed a redirected navigation to continues under the previous process's
        // requestId. A process that takes over a load after its response has no handoff (and no redirectResponse) and
        // reports a new request, like InspectorNetworkAgent.
        auto requestId = IdentifierRegistry::protocolRequestId(resourceID.processIdentifier(), resourceID.object());
        if (auto handoff = m_pendingRequestIdHandoffs.find(loaderId); handoff != m_pendingRequestIdHandoffs.end() && handoff->value.processID == resourceID.processIdentifier() && redirectResponse) {
            requestId = handoff->value.requestId;
            m_pendingRequestIdHandoffs.remove(handoff);
            m_activeDocumentLoads.removeIf([&](auto& entry) {
                return entry.value.requestId == requestId;
            });
            m_resourcesForContinuedDocumentRequestIds.set(requestId.impl(), resourceID);
        }
        m_activeDocumentLoads.add(resourceID, DocumentLoad { loaderId, WTF::move(requestId), frameID });
    }

    auto requestId = requestIdForResource(resourceID);
    auto frameIdString = IdentifierRegistry::protocolFrameId(frameID, resourceID.processIdentifier());
    auto requestObject = ResourceUtilities::buildObjectForResourceRequest(request, requestExtras);
    auto initiatorObject = ResourceUtilities::buildInitiatorObject(initiator);

    RefPtr<Protocol::Network::Response> redirectResponseObject;
    if (redirectResponse)
        redirectResponseObject = buildObjectForResourceResponse(*redirectResponse, std::nullopt);

    m_frontendDispatcher->requestWillBeSent(requestId.impl(), frameIdString.impl(), loaderId.impl(), documentURL.impl(), WTF::move(requestObject), timestamp, walltime, WTF::move(initiatorObject), WTF::move(redirectResponseObject), toProtocolResourceType(resourceType), targetID.impl());
}

void ProxyingNetworkAgent::responseReceived(IPC::Connection& connection, ResourceID resourceID, FrameID frameID, const String& loaderId, const ResourceResponse& response, ResourceType resourceType, double timestamp, std::optional<MonotonicTime> resourceLoadStartTime)
{
    MESSAGE_CHECK_BASE(resourceID.processIdentifier() == WebKit::WebProcessProxy::fromConnection(connection)->coreProcessIdentifier(), connection);

    if (!m_enabled)
        return;

    auto requestId = requestIdForResource(resourceID);
    auto frameIdString = IdentifierRegistry::protocolFrameId(frameID, resourceID.processIdentifier());
    auto responseObject = buildObjectForResourceResponse(response, resourceLoadStartTime);

    if (responseObject)
        m_frontendDispatcher->responseReceived(requestId.impl(), frameIdString.impl(), loaderId.impl(), timestamp, toProtocolResourceType(resourceType), responseObject.releaseNonNull());
}

void ProxyingNetworkAgent::dataReceived(IPC::Connection& connection, ResourceID resourceID, int dataLength, int encodedDataLength, double timestamp)
{
    MESSAGE_CHECK_BASE(resourceID.processIdentifier() == WebKit::WebProcessProxy::fromConnection(connection)->coreProcessIdentifier(), connection);

    if (!m_enabled)
        return;

    auto requestId = requestIdForResource(resourceID);
    m_frontendDispatcher->dataReceived(requestId.impl(), timestamp, dataLength, encodedDataLength);
}

void ProxyingNetworkAgent::loadingFinished(IPC::Connection& connection, ResourceID resourceID, double timestamp, const String& sourceMapURL, NetworkLoadMetrics&& metrics)
{
    MESSAGE_CHECK_BASE(resourceID.processIdentifier() == WebKit::WebProcessProxy::fromConnection(connection)->coreProcessIdentifier(), connection);

    if (!m_enabled)
        return;

    auto requestId = requestIdForResource(resourceID);
    if (auto documentLoad = m_activeDocumentLoads.takeOptional(resourceID))
        m_pendingRequestIdHandoffs.remove(documentLoad->loaderId);
    m_frontendDispatcher->loadingFinished(requestId.impl(), timestamp, sourceMapURL.impl(), ResourceUtilities::buildObjectForMetrics(metrics));
}

void ProxyingNetworkAgent::loadingFailed(IPC::Connection& connection, ResourceID resourceID, double timestamp, const String& errorText, bool canceled)
{
    // A failed load forgets the pause named by the resource id, so only the process that paused the load may name it.
    MESSAGE_CHECK_BASE(resourceID.processIdentifier() == WebKit::WebProcessProxy::fromConnection(connection)->coreProcessIdentifier(), connection);

    if (!m_enabled)
        return;

    auto requestId = requestIdForResource(resourceID);
    if (auto documentLoad = m_activeDocumentLoads.takeOptional(resourceID))
        m_pendingRequestIdHandoffs.remove(documentLoad->loaderId);
    // A paused load that fails (for example, its frame went away) has nothing left to resolve.
    m_pendingInterceptRequests.remove(requestId.impl());
    m_pendingInterceptResponses.remove(requestId.impl());
    m_frontendDispatcher->loadingFailed(requestId.impl(), timestamp, errorText.impl(), canceled);
}

void ProxyingNetworkAgent::requestServedFromMemoryCache(IPC::Connection& connection, ResourceID resourceID, FrameID frameID, const String& loaderId, const String& documentURL, IPC::Untrusted<URL>&& untrustedURL, const ResourceResponse& response, ResourceType resourceType, const String& sourceMapURL, uint64_t bodySize, double timestamp, InitiatorData&& initiator)
{
    MESSAGE_CHECK_BASE(resourceID.processIdentifier() == WebKit::WebProcessProxy::fromConnection(connection)->coreProcessIdentifier(), connection);

    auto url = WTF::move(untrustedURL).unsafeExtractWithoutValidation(IPC::UnvalidatedReason::NeedsReview);

    if (!m_enabled)
        return;

    auto requestId = requestIdForResource(resourceID);
    auto frameIdString = IdentifierRegistry::protocolFrameId(frameID, resourceID.processIdentifier());
    auto cachedResourceObject = Protocol::Network::CachedResource::create()
        .setUrl(url.string())
        .setType(toProtocolResourceType(resourceType))
        .setBodySize(bodySize)
        .release();

    // A memory-cached resource never went to the network, so there is no load timing to report.
    if (auto responseObject = buildObjectForResourceResponse(response, std::nullopt))
        cachedResourceObject->setResponse(responseObject.releaseNonNull());

    if (!sourceMapURL.isEmpty())
        cachedResourceObject->setSourceMapURL(sourceMapURL.impl());

    m_frontendDispatcher->requestServedFromMemoryCache(requestId.impl(), frameIdString.impl(), loaderId.impl(), documentURL.impl(), timestamp, ResourceUtilities::buildInitiatorObject(initiator), WTF::move(cachedResourceObject));
}

// WebSocket events. Only FrameNetworkAgentProxy sends these, so each socket is reported once, by the process
// whose document opened it; the frame and loader on webSocketCreated attribute it to that frame.

static bool isFrameHostedByProcess(const WebKit::WebPageProxy& inspectedPage, FrameID frameID, WebCore::ProcessIdentifier processID)
{
    RefPtr frame = WebKit::WebFrameProxy::webFrame(frameID);
    if (!frame || frame->page() != &inspectedPage)
        return false;
    if (protect(frame->process())->coreProcessIdentifier() == processID)
        return true;
    if (RefPtr provisionalFrame = frame->provisionalFrame(); provisionalFrame && protect(provisionalFrame->process())->coreProcessIdentifier() == processID)
        return true;
    return false;
}

static Ref<Protocol::Network::WebSocketFrame> buildObjectForWebSocketFrame(int opcode, bool mask, const String& payloadData, uint64_t payloadLength)
{
    return Protocol::Network::WebSocketFrame::create()
        .setOpcode(opcode)
        .setMask(mask)
        .setPayloadData(payloadData.impl())
        .setPayloadLength(payloadLength)
        .release();
}

void ProxyingNetworkAgent::closeWebSocketsMatching(NOESCAPE const Function<bool(const WebSocketKey&, const OpenWebSocket&)>& predicate)
{
    Vector<String> closedRequestIds;
    m_openWebSockets.removeIf([&](auto& entry) {
        if (!predicate(entry.key, entry.value))
            return false;
        // NetworkManager registers the WebSocketResource at handshake, so emitting webSocketClosed earlier asserts.
        if (m_enabled && entry.value.didSendHandshakeRequest)
            closedRequestIds.append(IdentifierRegistry::protocolWebSocketRequestId(entry.key.first, entry.key.second));
        return true;
    });

    if (closedRequestIds.isEmpty())
        return;

    Ref protectedThis { *this };
    auto timestamp = monotonicTimeToProtocolSeconds(MonotonicTime::now());
    for (auto& requestId : borrow(closedRequestIds)) {
        if (!m_enabled)
            break;
        m_frontendDispatcher->webSocketClosed(requestId.impl(), timestamp);
    }
}

void ProxyingNetworkAgent::closeWebSocketsForFrame(WebCore::ProcessIdentifier processID, FrameID frameID)
{
    closeWebSocketsMatching([processID, frameID](const WebSocketKey& key, const OpenWebSocket& webSocket) {
        return key.first == processID && webSocket.frameID == frameID;
    });
}

void ProxyingNetworkAgent::closeWebSocketsForProcess(WebCore::ProcessIdentifier processID)
{
    closeWebSocketsMatching([processID](const WebSocketKey& key, const OpenWebSocket&) {
        return key.first == processID;
    });
}

void ProxyingNetworkAgent::webSocketCreated(IPC::Connection& connection, WebCore::ProcessIdentifier processID, uint64_t channelID, FrameID frameID, const String& loaderId, const String& requestURL)
{
    // The requestId names the reporting process, so only that process may report the socket.
    MESSAGE_CHECK_BASE(processID == WebKit::WebProcessProxy::fromConnection(connection)->coreProcessIdentifier(), connection);

    if (!m_enabled)
        return;

    if (!isFrameHostedByProcess(protect(m_inspectedPage), frameID, processID))
        return;

    if (!m_openWebSockets.add(WebSocketKey { processID, channelID }, OpenWebSocket { frameID, false }).isNewEntry)
        return;

    auto requestId = IdentifierRegistry::protocolWebSocketRequestId(processID, channelID);
    auto frameIdString = IdentifierRegistry::protocolFrameId(frameID, processID);
    m_frontendDispatcher->webSocketCreated(requestId.impl(), requestURL.impl(), frameIdString.impl(), loaderId.impl());
}

void ProxyingNetworkAgent::webSocketWillSendHandshakeRequest(IPC::Connection& connection, WebCore::ProcessIdentifier processID, uint64_t channelID, double timestamp, double walltime, const HTTPHeaderMap& headers)
{
    MESSAGE_CHECK_BASE(processID == WebKit::WebProcessProxy::fromConnection(connection)->coreProcessIdentifier(), connection);

    if (!m_enabled)
        return;

    auto it = m_openWebSockets.find(WebSocketKey { processID, channelID });
    if (it == m_openWebSockets.end() || it->value.didSendHandshakeRequest)
        return;

    it->value.didSendHandshakeRequest = true;

    auto requestObject = Protocol::Network::WebSocketRequest::create()
        .setHeaders(ResourceUtilities::buildObjectForHeaders(headers))
        .release();
    m_frontendDispatcher->webSocketWillSendHandshakeRequest(IdentifierRegistry::protocolWebSocketRequestId(processID, channelID).releaseImpl(), timestamp, walltime, WTF::move(requestObject));
}

void ProxyingNetworkAgent::webSocketHandshakeResponseReceived(IPC::Connection& connection, WebCore::ProcessIdentifier processID, uint64_t channelID, double timestamp, int statusCode, const String& statusText, const HTTPHeaderMap& headers)
{
    MESSAGE_CHECK_BASE(processID == WebKit::WebProcessProxy::fromConnection(connection)->coreProcessIdentifier(), connection);

    if (!m_enabled)
        return;

    auto it = m_openWebSockets.find(WebSocketKey { processID, channelID });
    if (it == m_openWebSockets.end() || !it->value.didSendHandshakeRequest)
        return;

    auto responseObject = Protocol::Network::WebSocketResponse::create()
        .setStatus(statusCode)
        .setStatusText(statusText.impl())
        .setHeaders(ResourceUtilities::buildObjectForHeaders(headers))
        .release();
    m_frontendDispatcher->webSocketHandshakeResponseReceived(IdentifierRegistry::protocolWebSocketRequestId(processID, channelID).releaseImpl(), timestamp, WTF::move(responseObject));
}

void ProxyingNetworkAgent::webSocketFrameReceived(IPC::Connection& connection, WebCore::ProcessIdentifier processID, uint64_t channelID, double timestamp, int opcode, bool mask, const String& payloadData, uint64_t payloadLength)
{
    MESSAGE_CHECK_BASE(processID == WebKit::WebProcessProxy::fromConnection(connection)->coreProcessIdentifier(), connection);

    if (!m_enabled)
        return;

    auto it = m_openWebSockets.find(WebSocketKey { processID, channelID });
    if (it == m_openWebSockets.end() || !it->value.didSendHandshakeRequest)
        return;

    m_frontendDispatcher->webSocketFrameReceived(IdentifierRegistry::protocolWebSocketRequestId(processID, channelID).releaseImpl(), timestamp, buildObjectForWebSocketFrame(opcode, mask, payloadData, payloadLength));
}

void ProxyingNetworkAgent::webSocketFrameSent(IPC::Connection& connection, WebCore::ProcessIdentifier processID, uint64_t channelID, double timestamp, int opcode, bool mask, const String& payloadData, uint64_t payloadLength)
{
    MESSAGE_CHECK_BASE(processID == WebKit::WebProcessProxy::fromConnection(connection)->coreProcessIdentifier(), connection);

    if (!m_enabled)
        return;

    auto it = m_openWebSockets.find(WebSocketKey { processID, channelID });
    if (it == m_openWebSockets.end() || !it->value.didSendHandshakeRequest)
        return;

    m_frontendDispatcher->webSocketFrameSent(IdentifierRegistry::protocolWebSocketRequestId(processID, channelID).releaseImpl(), timestamp, buildObjectForWebSocketFrame(opcode, mask, payloadData, payloadLength));
}

void ProxyingNetworkAgent::webSocketFrameError(IPC::Connection& connection, WebCore::ProcessIdentifier processID, uint64_t channelID, double timestamp, const String& errorMessage)
{
    MESSAGE_CHECK_BASE(processID == WebKit::WebProcessProxy::fromConnection(connection)->coreProcessIdentifier(), connection);

    if (!m_enabled)
        return;

    auto it = m_openWebSockets.find(WebSocketKey { processID, channelID });
    if (it == m_openWebSockets.end() || !it->value.didSendHandshakeRequest)
        return;

    m_frontendDispatcher->webSocketFrameError(IdentifierRegistry::protocolWebSocketRequestId(processID, channelID).releaseImpl(), timestamp, errorMessage.impl());
}

void ProxyingNetworkAgent::webSocketClosed(IPC::Connection& connection, WebCore::ProcessIdentifier processID, uint64_t channelID, double timestamp)
{
    MESSAGE_CHECK_BASE(processID == WebKit::WebProcessProxy::fromConnection(connection)->coreProcessIdentifier(), connection);

    if (!m_enabled)
        return;

    auto openWebSocket = m_openWebSockets.takeOptional(WebSocketKey { processID, channelID });
    if (!openWebSocket || !openWebSocket->didSendHandshakeRequest)
        return;

    m_frontendDispatcher->webSocketClosed(IdentifierRegistry::protocolWebSocketRequestId(processID, channelID).releaseImpl(), timestamp);
}

void ProxyingNetworkAgent::requestIntercepted(IPC::Connection& connection, ResourceID resourceID, const ResourceRequest& request)
{
    // The resolution is routed to the process named by the resource id, so only the process that paused the load may name it.
    MESSAGE_CHECK_BASE(resourceID.processIdentifier() == WebKit::WebProcessProxy::fromConnection(connection)->coreProcessIdentifier(), connection);

    RefPtr requestId = requestIdForResource(resourceID).releaseImpl();

    // Nobody can resolve the pause once Web Inspector stopped intercepting; let the load go on.
    if (!m_enabled || !m_interceptionEnabled) {
        protect(m_inspectedPage)->resolveNetworkInterception(resourceID, NetworkInterceptOwner::Inspector, NetworkInterceptionPhase::BeforeRequestSent, { });
        return;
    }

    m_pendingInterceptRequests.set(requestId, resourceID);
    m_frontendDispatcher->requestIntercepted(WTF::move(requestId), ResourceUtilities::buildObjectForResourceRequest(request, { }));
}

void ProxyingNetworkAgent::responseIntercepted(IPC::Connection& connection, ResourceID resourceID, const ResourceResponse& response)
{
    MESSAGE_CHECK_BASE(resourceID.processIdentifier() == WebKit::WebProcessProxy::fromConnection(connection)->coreProcessIdentifier(), connection);

    RefPtr requestId = requestIdForResource(resourceID).releaseImpl();

    auto responseObject = buildObjectForResourceResponse(response, std::nullopt);
    if (!m_enabled || !m_interceptionEnabled || !responseObject) {
        protect(m_inspectedPage)->resolveNetworkInterception(resourceID, NetworkInterceptOwner::Inspector, NetworkInterceptionPhase::ResponseStarted, { });
        return;
    }

    m_pendingInterceptResponses.set(requestId, resourceID);
    m_frontendDispatcher->responseIntercepted(WTF::move(requestId), responseObject.releaseNonNull());
}

} // namespace Inspector
