/*
 * Copyright (C) 2026 Apple Inc. All rights reserved.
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
#include "ProxyingPageAgent.h"

#include "APIData.h"
#include "FrameInspectorTarget.h"
#include "GPUProcessProxy.h"
#include "HandleMessage.h"
#include "ImageOptions.h"
#include "ProvisionalFrameProxy.h"
#include "ProvisionalPageProxy.h"
#include "ProxyingPageAgentMessages.h"
#include "RemoteSnapshotIdentifier.h"
#include "ValidationProcedures.h"
#include "WebFrameProxy.h"
#include "WebInspectorBackendMessages.h"
#include "WebPageInspectorController.h"
#include "WebPageProxy.h"
#include "WebProcessProxy.h"
#include <JavaScriptCore/InspectorProtocolObjects.h>
#include <WebCore/FloatSize.h>
#include <WebCore/ImageUtilities.h>
#include <WebCore/InspectorIdentifierRegistry.h>
#include <WebCore/InspectorPageAgent.h>
#include <WebCore/SecurityOriginData.h>
#include <WebCore/ShareableBitmap.h>
#include <wtf/Borrow.h>
#include <wtf/Box.h>
#include <wtf/CallbackAggregator.h>
#include <wtf/Function.h>
#include <wtf/JSONValues.h>
#include <wtf/TZoneMallocInlines.h>
#include <wtf/text/Base64.h>

namespace Inspector {

using namespace WebKit;
using namespace WebCore;

WTF_MAKE_TZONE_ALLOCATED_IMPL(ProxyingPageAgent);

ProxyingPageAgent::ProxyingPageAgent(WebPageAgentContext& context)
    : InspectorAgentBase("Page"_s, context)
    , m_frontendDispatcher(makeUniqueRef<PageFrontendDispatcher>(context.frontendRouter))
    , m_backendDispatcher(PageBackendDispatcher::create(protect(context.backendDispatcher), this))
    , m_inspectedPage(context.inspectedPage)
{
}

ProxyingPageAgent::~ProxyingPageAgent()
{
    // Backstop in case Inspector teardown bypasses willDestroyFrontendAndBackend().
    removeAllRegisteredReceivers();
}

void ProxyingPageAgent::removeAllRegisteredReceivers()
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
        webProcess->removeMessageReceiver(Messages::ProxyingPageAgent::messageReceiverName(), pageID);
    }
    m_pinnedInstrumentedProcesses.clear();
    m_frameRecord.clear();
}

// MARK: - IPC event handlers

// Resolve a frame's protocol ID from the authoritative UIProcess frame tree so the
// hosting process matches buildFrameTree() and the WebContent agents. The events
// carry only a FrameIdentifier; the hosting process can differ from the identifier's
// creating process after a process swap. Falls back to the identifier-derived process
// when the frame is no longer in the tree (e.g. already detached). See webkit.org/b/310164.
static String protocolFrameIdForFrameID(FrameIdentifier frameID)
{
    if (RefPtr frame = WebFrameProxy::webFrame(frameID))
        return IdentifierRegistry::protocolFrameId(frameID, frame->process().coreProcessIdentifier());
    return IdentifierRegistry::protocolFrameId(frameID);
}

void ProxyingPageAgent::frameNavigated(IPC::Connection& connection, FrameIdentifier frameID, IPC::Untrusted<URL>&& untrustedURL, const String& mimeType, IPC::Untrusted<WebCore::SecurityOriginData>&& untrustedSecurityOrigin, std::optional<FrameIdentifier> parentFrameID, const String& name, const String& loaderId)
{
    auto url = WTF::move(untrustedURL).unsafeExtractWithoutValidation(IPC::UnvalidatedReason::NeedsReview);
    // ProcessSpeaksForDomain assumes a process only commits documents of sites it hosts, but a document loaded from data
    // takes its origin from its base URL and commits in the frame's current process, whatever its site. Accept the origin
    // the UI process recorded when the sender committed the frame's document, and drop the message otherwise (checked below).
    // FIXME: Use ProcessSpeaksForDomain alone once WebFrameProxy::loadData uses a process for the base URL's site (rdar://194122957).
    auto securityOrigin = WTF::move(untrustedSecurityOrigin).unsafeExtractWithoutValidation(IPC::UnvalidatedReason::ValidatedElsewhere);
    if (ProcessSpeaksForDomain { connection }.checkUntrusted(securityOrigin)) {
        RefPtr frame = WebFrameProxy::webFrame(frameID);
        if (!frame || !frame->process().hasConnection(connection) || frame->documentSecurityOriginData() != securityOrigin)
            return;
    }

    RefPtr process = WebProcessProxy::fromConnection(connection);
    if (!process)
        return;

    // Cache the committing frame's real document info so getResourceTree()/buildFrameTree()
    // can report it for cross-origin children alongside its hosting process. See webkit.org/b/308896.
    m_cachedFrameDocumentInfo.set(frameID, CachedFrameDocumentInfo { process->coreProcessIdentifier(), url, mimeType, securityOrigin, loaderId });

    auto frameObject = Protocol::Page::Frame::create()
        .setId(protocolFrameIdForFrameID(frameID))
        .setLoaderId(loaderId)
        .setUrl(url.string())
        .setMimeType(mimeType)
        .setSecurityOrigin(securityOrigin.toString())
        .release();

    if (parentFrameID)
        frameObject->setParentId(protocolFrameIdForFrameID(*parentFrameID));

    // The event's name is empty for a cross-origin child: it fires in the child's own
    // process where the owning <iframe> element is remote (frame.ownerElement() is null).
    // Resolve it from the authoritative UIProcess WebFrameProxy tree, matching buildFrameTree().
    String effectiveName = name;
    if (effectiveName.isEmpty()) {
        if (RefPtr webFrame = WebFrameProxy::webFrame(frameID))
            effectiveName = webFrame->frameName();
    }
    if (!effectiveName.isEmpty())
        frameObject->setName(effectiveName);

    m_frontendDispatcher->frameNavigated(WTF::move(frameObject));
}

void ProxyingPageAgent::domContentEventFired(double timestamp, FrameIdentifier frameID)
{
    m_frontendDispatcher->domContentEventFired(timestamp, protocolFrameIdForFrameID(frameID));
}

void ProxyingPageAgent::loadEventFired(double timestamp, FrameIdentifier frameID)
{
    m_frontendDispatcher->loadEventFired(timestamp, protocolFrameIdForFrameID(frameID));
}

void ProxyingPageAgent::frameDetached(FrameIdentifier)
{
    // Intentionally ignored under Site Isolation. This IPC fires in a WebContent process whenever
    // a frame's LocalFrame is torn down -- which also happens on a cross-origin process swap, where
    // the frame persists (now hosted by another process). The two cases are indistinguishable here:
    // the frame is still in the WebFrameProxy registry in both. The authoritative "frame is
    // genuinely gone" signal is the destruction of its UIProcess WebFrameProxy, reported via
    // frameDestroyed(). Reporting here would remove live frames on every swap. See webkit.org/b/308896.
}

void ProxyingPageAgent::frameCreated(WebFrameProxy& frame)
{
    if (!m_enabled)
        return;

    String parentFrameId;
    if (RefPtr parentFrame = frame.parentFrame())
        parentFrameId = protocolFrameIdForFrameID(parentFrame->frameID());

    m_frontendDispatcher->frameAttached(protocolFrameIdForFrameID(frame.frameID()), parentFrameId);
}

void ProxyingPageAgent::provisionalFrameCreated(WebFrameProxy& frame, ProcessIdentifier processID)
{
    if (!m_enabled)
        return;

    RefPtr parentFrame = frame.parentFrame();
    if (!parentFrame)
        return;

    m_frontendDispatcher->frameAttached(IdentifierRegistry::protocolFrameId(frame.frameID(), processID), protocolFrameIdForFrameID(parentFrame->frameID()));
}

void ProxyingPageAgent::navigatedWithinDocument(IPC::Connection& connection, FrameIdentifier frameID, IPC::Untrusted<URL>&& untrustedURL, IPC::Untrusted<URL>&& untrustedBaseURL)
{
    RefPtr frame = WebFrameProxy::webFrame(frameID);
    if (!frame)
        return;

    Ref process = frame->process();
    if (!process->hasConnection(connection))
        return;

    auto url = WTF::move(untrustedURL).unsafeExtractWithoutValidation(IPC::UnvalidatedReason::NeedsReview);
    auto baseURL = WTF::move(untrustedBaseURL).unsafeExtractWithoutValidation(IPC::UnvalidatedReason::NeedsReview);

    auto processID = process->coreProcessIdentifier();
    {
        Borrow cachedFrameDocumentInfo { m_cachedFrameDocumentInfo };
        if (auto it = cachedFrameDocumentInfo->find(frameID); it != cachedFrameDocumentInfo->end() && it->value.processID == processID)
            it->value.url = url;
    }

    m_frontendDispatcher->navigatedWithinDocument(protocolFrameIdForFrameID(frameID), url.string(), baseURL.string());
}

void ProxyingPageAgent::frameDestroyed(FrameIdentifier frameID)
{
    m_cachedFrameDocumentInfo.remove(frameID);

    // The frontend does not know a frame that was not registered: it was outside the attached frame tree, or the
    // agent was disabled.
    if (!unregisterFrame(frameID, IsProvisionalFrame::No))
        return;

    // The protocol ID is computed while the frame is still in the registry, matching the ID used by frameNavigated.
    m_frontendDispatcher->frameDetached(protocolFrameIdForFrameID(frameID));
}

void ProxyingPageAgent::frameSwappedOutOfProcess(FrameIdentifier frameID, ProcessIdentifier oldProcessID)
{
    bool isStale = false;
    {
        Borrow cachedFrameDocumentInfo { m_cachedFrameDocumentInfo };
        auto it = cachedFrameDocumentInfo->find(frameID);
        isStale = it != cachedFrameDocumentInfo->end() && it->value.processID == oldProcessID;
    }
    if (isStale)
        m_cachedFrameDocumentInfo.remove(frameID);

    if (!m_enabled)
        return;

    m_frontendDispatcher->frameDetached(IdentifierRegistry::protocolFrameId(frameID, oldProcessID));
}

void ProxyingPageAgent::provisionalFrameDiscarded(FrameIdentifier frameID, ProcessIdentifier processID)
{
    if (!unregisterFrame(frameID, IsProvisionalFrame::Yes))
        return;

    m_frontendDispatcher->frameDetached(IdentifierRegistry::protocolFrameId(frameID, processID));
}

// MARK: - Frontend lifecycle

void ProxyingPageAgent::didCreateFrontendAndBackend()
{
    std::ignore = enable();
}

void ProxyingPageAgent::willDestroyFrontendAndBackend(DisconnectReason)
{
    std::ignore = disable();
}

// MARK: - Enable / disable IPC flow

void ProxyingPageAgent::enableInstrumentationForProcess(WebProcessProxy& webProcess, PageIdentifier pageID)
{
    auto key = std::make_pair(webProcess.coreProcessIdentifier(), pageID);
    if (++m_instrumentedProcessPageCounts.add(key, 0).iterator->value > 1)
        return;

    m_pinnedInstrumentedProcesses.ensure(webProcess.coreProcessIdentifier(), [&] {
        return Ref { webProcess };
    });
    webProcess.addMessageReceiver(Messages::ProxyingPageAgent::messageReceiverName(), pageID, *this);
    webProcess.send(Messages::WebInspectorBackend::EnablePageInstrumentation { }, pageID);

    // Replay the current toggle to this newly-registered process (a cross-origin navigation can
    // spawn a new WebContent process after setShowPaintRects(true)). This choke point is passed
    // exactly once per (process, page) registration, guarded above.
    if (m_showPaintRects)
        webProcess.send(Messages::WebInspectorBackend::SetShowPaintRects { true }, pageID);

    for (auto& [setting, value] : borrow(m_settingOverrides))
        webProcess.send(Messages::WebInspectorBackend::SetSettingOverride { setting, value }, pageID);

    // Sent before the provisional frame's load is allowed to start (see WebFrameProxy::prepareForProvisionalLoadInProcess),
    // so the first document committed in a new process already sees the script.
    if (!m_bootstrapScript.isEmpty())
        webProcess.send(Messages::WebInspectorBackend::SetBootstrapScript { m_bootstrapScript }, pageID);

    // A process created after the override was set already received it in WebPageCreationParameters.
    // This send is the catch-up for an override set between CreateWebPage and this registration, and
    // the path for processes that existed before enable().
    m_syncState.sendTo(webProcess, pageID);
}

void ProxyingPageAgent::disableInstrumentationForProcess(WebProcessProxy& webProcess, PageIdentifier pageID, ShouldNotifyWebProcess shouldNotifyWebProcess)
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
        webProcess.send(Messages::WebInspectorBackend::DisablePageInstrumentation { }, pageID);
    webProcess.removeMessageReceiver(Messages::ProxyingPageAgent::messageReceiverName(), pageID);

    // Drop the pin once this process has no remaining page registrations.
    bool processStillHasRegistrations = false;
    for (auto& entry : m_instrumentedProcessPageCounts) {
        if (entry.key.first == processID) {
            processStillHasRegistrations = true;
            break;
        }
    }
    if (!processStillHasRegistrations)
        m_pinnedInstrumentedProcesses.remove(processID);
}

void ProxyingPageAgent::registerFrame(WebFrameProxy& frame)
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

void ProxyingPageAgent::registerProvisionalFrame(const ProvisionalFrameProxy& provisionalFrame)
{
    if (!m_enabled)
        return;

    Ref process = provisionalFrame.process();
    auto pageID = protect(m_inspectedPage)->webPageIDInProcess(process);
    if (m_frameRecord.add(protect(provisionalFrame.frame())->frameID(), { process->coreProcessIdentifier(), pageID }, IsProvisionalFrame::Yes))
        enableInstrumentationForProcess(process, pageID);
}

void ProxyingPageAgent::registerProvisionalPage(const ProvisionalPageProxy& provisionalPage)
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

void ProxyingPageAgent::unregisterProvisionalPage(const ProvisionalPageProxy& provisionalPage)
{
    // Does nothing if a newer provisional page took the registration over.
    auto key = m_frameRecord.takeIfForPage(protect(provisionalPage.mainFrame())->frameID(), provisionalPage.webPageID(), IsProvisionalFrame::Yes);
    if (!key)
        return;

    // processDidTerminate() already dropped the key and the pin of a terminated process.
    if (RefPtr process = m_pinnedInstrumentedProcesses.get(key->first))
        disableInstrumentationForProcess(*process, key->second, WebKit::ShouldNotifyWebProcess::Yes);
}

bool ProxyingPageAgent::unregisterFrame(FrameIdentifier frameID, IsProvisionalFrame isProvisional, std::optional<InstrumentedFrameRecord::Key> closedPage)
{
    auto key = m_frameRecord.take(frameID, isProvisional);
    if (!key)
        return false;

    // processDidTerminate() already dropped the key and the pin of a terminated process.
    if (RefPtr process = m_pinnedInstrumentedProcesses.get(key->first))
        disableInstrumentationForProcess(*process, key->second, closedPage && *key == *closedPage ? WebKit::ShouldNotifyWebProcess::No : WebKit::ShouldNotifyWebProcess::Yes);
    return true;
}

void ProxyingPageAgent::didCommitProvisionalFrame(FrameIdentifier frameID)
{
    auto provisionalKey = m_frameRecord.take(frameID, IsProvisionalFrame::Yes);
    unregisterFrame(frameID, IsProvisionalFrame::No);
    if (provisionalKey)
        m_frameRecord.add(frameID, *provisionalKey, IsProvisionalFrame::No);
}

void ProxyingPageAgent::processDidTerminate(WebKit::WebProcessProxy& webProcess)
{
    // The frames of a terminated subframe process have no page ID to release their registrations. Keep their records,
    // which frameDestroyed() uses to know that the frame was in the attached frame tree.
    auto processID = webProcess.coreProcessIdentifier();
    m_instrumentedProcessPageCounts.removeIf([&](auto& entry) {
        if (entry.key.first != processID)
            return false;
        webProcess.removeMessageReceiver(Messages::ProxyingPageAgent::messageReceiverName(), entry.key.second);
        return true;
    });
    m_pinnedInstrumentedProcesses.remove(processID);
}

void ProxyingPageAgent::forEachInstrumentedProcess(NOESCAPE const Function<void(WebProcessProxy&, PageIdentifier)>& function)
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

CommandResult<void> ProxyingPageAgent::enable()
{
    Ref<WebPageProxy> inspectedPage = m_inspectedPage.get();
    Ref preferences = inspectedPage->preferences();
    if (!preferences->siteIsolationEnabled())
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

// Send the main-frame process the current overrides, so the main frame follows this replica.
static void sendEmulationOverridesToMainFrameProcess(const InspectorBackendSyncState& syncState, WebPageProxy& inspectedPage)
{
    RefPtr mainFrame = inspectedPage.mainFrame();
    if (!mainFrame)
        return;

    auto pageID = mainFrame->webPageIDInCurrentProcess();
    if (!pageID)
        return;

    Ref process = mainFrame->process();
    syncState.sendTo(process, *pageID);
}

static std::optional<ProcessIdentifier> mainFrameProcessIdentifier(WebPageProxy& inspectedPage)
{
    RefPtr mainFrame = inspectedPage.mainFrame();
    if (!mainFrame)
        return std::nullopt;

    return protect(mainFrame->process())->coreProcessIdentifier();
}

static bool isMainFrameProcess(std::optional<ProcessIdentifier> process, WebPageProxy& inspectedPage)
{
    return process && process == mainFrameProcessIdentifier(inspectedPage);
}

CommandResult<void> ProxyingPageAgent::disable()
{
    m_settingOverrides.clear();

    // Clear even while disabled: a page-target override recorded while the Page domain was disabled
    // must not be replayed to a later frontend, matching InspectorPageAgent::disable().
    m_syncState.clear();
    m_mainFrameProcessWithEmulatedMedia = std::nullopt;

    if (!m_enabled)
        return { };

    m_enabled = false;
    m_cachedFrameDocumentInfo.clear();

    // Reset so a later frontend reconnect doesn't replay a stale toggle or script via
    // enableInstrumentationForProcess. The processes are torn down below, so no "off" send is needed.
    m_showPaintRects = false;
    m_bootstrapScript = { };

    Ref inspectedPage = m_inspectedPage;
    inspectedPage->inspectorController().setShowRulers(false);

    // Force-teardown: disable all processes unconditionally, bypassing the
    // refcount discipline in disableInstrumentationForProcess(). This is
    // correct because disable() is called when the Page domain is torn
    // down entirely -- no per-frame refcount preservation is needed.
    // The pinned process refs (see m_pinnedInstrumentedProcesses) keep the
    // WebProcessProxy alive long enough for the send + remove below.
    forEachInstrumentedProcess([](auto& webProcess, auto pageID) {
        webProcess.send(Messages::WebInspectorBackend::DisablePageInstrumentation { }, pageID);
    });
    removeAllRegisteredReceivers();

    return { };
}

// MARK: - Stubbed command handlers

Ref<Protocol::Page::FrameResourceTree> ProxyingPageAgent::buildFrameTree(const WebFrameProxy& frame, const String* parentProtocolId, const HashMap<FrameIdentifier, FrameResourceData>& resourcesByFrame) const
{
    auto processID = protect(frame.process())->coreProcessIdentifier();
    auto protocolId = IdentifierRegistry::protocolFrameId(frame.frameID(), processID);

    // The UIProcess WebFrameProxy tree is the authoritative cross-process frame
    // tree under Site Isolation: childFrames() spans every WebContent process, so
    // walking it yields the full structure (frame ids, parent linkage, name)
    // regardless of which process hosts each frame.
    //
    // For url/origin/mimeType/loaderId, prefer the cached document info populated from
    // the live cross-process frameNavigated events for the frame's current process.
    // Fall back to the WebFrameProxy state when no event has arrived yet (for a new
    // frame whose first load has not committed, url() is empty).
    URL url = frame.url();
    SecurityOriginData securityOrigin = frame.documentSecurityOriginData();
    String mimeType = frame.mimeType();
    String loaderId;
    {
        Borrow cachedFrameDocumentInfo { m_cachedFrameDocumentInfo };
        if (auto it = cachedFrameDocumentInfo->find(frame.frameID()); it != cachedFrameDocumentInfo->end() && it->value.processID == processID) {
            url = it->value.url;
            securityOrigin = it->value.securityOrigin;
            if (!it->value.mimeType.isEmpty())
                mimeType = it->value.mimeType;
            loaderId = it->value.loaderId;
        }
    }
    String name = frame.frameName();

    // Build this frame's subresources from the typed data gathered from its hosting WebContent
    // process (Page.FrameResource protocol objects are constructed here in the UIProcess, not
    // shipped across the wire). The gathered loaderId is a fallback for frames that committed
    // before the inspector connected (e.g. the main frame), whose live frameNavigated wasn't cached.
    auto resources = JSON::ArrayOf<Protocol::Page::FrameResource>::create();
    {
        Borrow borrowedResourcesByFrame { resourcesByFrame };
        if (auto it = borrowedResourcesByFrame->find(frame.frameID()); it != borrowedResourcesByFrame->end()) {
            if (loaderId.isEmpty())
                loaderId = it->value.loaderId;
            for (auto& resource : borrow(it->value.resources))
                resources->addItem(ResourceUtilities::buildResourceObject(resource));
        }
    }

    auto frameObject = Protocol::Page::Frame::create()
        .setId(protocolId)
        .setLoaderId(loaderId)
        .setUrl(url.string())
        .setMimeType(mimeType.isEmpty() ? "text/html"_s : mimeType)
        .setSecurityOrigin(securityOrigin.toString())
        .release();

    if (parentProtocolId)
        frameObject->setParentId(*parentProtocolId);
    if (!name.isEmpty())
        frameObject->setName(name);

    auto result = Protocol::Page::FrameResourceTree::create()
        .setFrame(WTF::move(frameObject))
        .setResources(WTF::move(resources))
        .release();

    if (!frame.childFrames().isEmpty()) {
        auto childrenArray = JSON::ArrayOf<Protocol::Page::FrameResourceTree>::create();
        for (auto& child : frame.childFrames())
            childrenArray->addItem(buildFrameTree(child, &protocolId, resourcesByFrame));
        result->setChildFrames(WTF::move(childrenArray));
    }

    return result;
}

void ProxyingPageAgent::getResourceTree(Ref<GetResourceTreeCallback>&& callbackMoveIn)
{
    const Ref callback = WTF::move(callbackMoveIn);
    if (!m_enabled) {
        callback->sendFailure("Not supported without Site Isolation"_s);
        return;
    }

    Ref inspectedPage = m_inspectedPage.get();
    RefPtr mainFrame = inspectedPage->mainFrame();
    if (!mainFrame) {
        callback->sendFailure("Missing main frame"_s);
        return;
    }

    // Group every frame in the authoritative WebFrameProxy tree by its hosting WebContent process,
    // then ask each process only for the frames it hosts. Walking the frame tree (rather than
    // WebPageProxy::forEachWebContentProcess()) guarantees we cover exactly the processes that host
    // frames: forEachWebContentProcess() enumerates the browsing context group's remote pages plus
    // the main-frame process, which isn't guaranteed to match the frame tree under Site Isolation.
    // Scoping each request to a process's own frames also avoids fetching every frame's resources
    // from every process. See webkit.org/b/308896.
    // Each hosting WebContent process and the frames it hosts. RefPtr (not Ref) keeps the
    // value default-constructible for use as a HashMap value; entries are only created with a
    // non-null process.
    struct ProcessFrames {
        RefPtr<WebProcessProxy> process;
        Vector<FrameIdentifier> frameIDs;
    };
    HashMap<WebCore::ProcessIdentifier, ProcessFrames> framesByProcess;

    Function<void(const WebFrameProxy&)> collectFrame = [&](const WebFrameProxy& frame) {
        Ref process = frame.process();
        // Only frames with a page identifier in their hosting process can be queried.
        if (frame.webPageIDInCurrentProcess()) {
            auto& entry = framesByProcess.ensure(process->coreProcessIdentifier(), [&] {
                return ProcessFrames { process.ptr(), { } };
            }).iterator->value;
            entry.frameIDs.append(frame.frameID());
        }
        for (auto& child : frame.childFrames())
            collectFrame(child.get());
    };
    collectFrame(*mainFrame);

    // Build the aggregated tree once every process has replied. Structure comes from the
    // authoritative WebFrameProxy tree; url/origin/mimeType/loaderId from the per-frame cache
    // (frameNavigated); resources from this gather. See webkit.org/b/308896.
    auto resourcesByFrame = Box<HashMap<FrameIdentifier, FrameResourceData>>::create();
    Ref aggregator = CallbackAggregator::create([protectedThis = Ref { *this }, callback, resourcesByFrame]() mutable {
        Ref inspectedPage = protectedThis->m_inspectedPage.get();
        RefPtr mainFrame = inspectedPage->mainFrame();
        if (!mainFrame) {
            callback->sendFailure("Missing main frame"_s);
            return;
        }
        callback->sendSuccess(protectedThis->buildFrameTree(*mainFrame, nullptr, *resourcesByFrame));
    });

    for (auto& entry : borrow(framesByProcess).values()) {
        Ref process = *entry.process;
        process->sendWithAsyncReply(Messages::WebInspectorBackend::GetFrameResourceData { WTF::move(entry.frameIDs) }, [resourcesByFrame, aggregator](Vector<std::pair<FrameIdentifier, FrameResourceData>>&& items) {
            for (auto& item : borrow(items))
                resourcesByFrame->set(item.first, WTF::move(item.second));
        }, inspectedPage->webPageIDInProcess(process));
    }
}

CommandResult<void> ProxyingPageAgent::reload(std::optional<bool>&&, std::optional<bool>&&)
{
    return { };
}

// Only the frontend may set this, like overrideSetting: nothing relays it from a WebContent process.
void ProxyingPageAgent::overrideUserAgent(const String& value, Ref<OverrideUserAgentCallback>&& callback)
{
    // A same-value set changes nothing, so it is not sent. While the Page domain is disabled the value is
    // only stored; enable() sends the stored overrides to every process.
    if (!m_syncState.setUserAgent(value) || !m_enabled) {
        callback->sendSuccess();
        return;
    }

    // Reply only once every process has applied the overrides, so that a frontend request sent after the
    // reply (for example a style refresh) sees them.
    Ref aggregator = CallbackAggregator::create([callback = WTF::move(callback)] {
        callback->sendSuccess();
    });
    forEachInstrumentedProcess([&](WebProcessProxy& process, PageIdentifier pageID) {
        m_syncState.sendTo(process, pageID, [aggregator] { });
    });
}

// Only the frontend may set this: relaying settings from a WebContent process would let one site change another site's process.
CommandResult<void> ProxyingPageAgent::overrideSetting(Protocol::Page::Setting setting, std::optional<bool>&& value)
{
    auto settingName = Protocol::Helpers::getEnumConstantValue(setting);
    if (value)
        m_settingOverrides.set(settingName, *value);
    else
        m_settingOverrides.remove(settingName);

    if (!m_enabled)
        return { };

    forEachInstrumentedProcess([&](auto& webProcess, auto pageID) {
        webProcess.send(Messages::WebInspectorBackend::SetSettingOverride { settingName, value }, pageID);
    });

    return { };
}

// Only the frontend may set this, like overrideSetting: nothing relays it from a WebContent process.
void ProxyingPageAgent::overrideUserPreference(Protocol::Page::UserPreferenceName preference, std::optional<Protocol::Page::UserPreferenceValue>&& value, Ref<OverrideUserPreferenceCallback>&& callback)
{
    // A same-value set changes nothing, so it is not sent. While the Page domain is disabled the value is
    // only stored; enable() sends the stored overrides to every process.
    if (!m_syncState.setUserPreference(preference, WTF::move(value)) || !m_enabled) {
        callback->sendSuccess();
        return;
    }

    // Reply only once every process has applied the overrides, so that a frontend request sent after the
    // reply (for example a style refresh) sees them.
    Ref aggregator = CallbackAggregator::create([callback = WTF::move(callback)] {
        callback->sendSuccess();
    });
    forEachInstrumentedProcess([&](WebProcessProxy& process, PageIdentifier pageID) {
        m_syncState.sendTo(process, pageID, [aggregator] { });
    });
}

// Required by PageBackendDispatcherHandler. These commands are targetTypes ["page"], so the frontend
// sends them to the WebContent page target; under Site Isolation it uses the Storage domain instead.
CommandResult<Ref<JSON::ArrayOf<Protocol::Page::Cookie>>> ProxyingPageAgent::getCookies()
{
    return makeUnexpected("Page.getCookies is not supported for this target; use Storage.getCookies"_s);
}

CommandResult<void> ProxyingPageAgent::setCookie(Ref<JSON::Object>&&, std::optional<bool>&&)
{
    return makeUnexpected("Page.setCookie is not supported for this target; use Storage.setCookie"_s);
}

CommandResult<void> ProxyingPageAgent::deleteCookie(const String&, const String&)
{
    return makeUnexpected("Page.deleteCookie is not supported for this target; use Storage.deleteCookies"_s);
}

void ProxyingPageAgent::getResourceContent(const Protocol::Network::FrameId& frameId, const String& url, Ref<GetResourceContentCallback>&& callbackMoveIn)
{
    Ref callback = WTF::move(callbackMoveIn);
    if (!m_enabled) {
        callback->sendFailure("Not supported without Site Isolation"_s);
        return;
    }

    // The frameId is hosting-process-qualified by IdentifierRegistry::protocolFrameId(frameID,
    // processID), so parseProtocolFrameId yields the hosting process directly -- same routing as
    // searchInResource()'s frame branch. The parser validates the raw value before constructing
    // FrameIdentifier, so a malformed/hostile id is a clean failure rather than a UIProcess crash.
    auto parsed = IdentifierRegistry::parseProtocolFrameId(frameId);
    if (!parsed) {
        callback->sendFailure("Invalid frameId format"_s);
        return;
    }
    auto [frameProcessIdentifier, frameID] = *parsed;

    Ref inspectedPage = m_inspectedPage.get();

    RefPtr<WebKit::WebProcessProxy> targetProcess;
    std::optional<PageIdentifier> targetPageID;
    inspectedPage->forEachWebContentProcess([&](auto& webProcess, auto pageID) {
        if (webProcess.coreProcessIdentifier() == frameProcessIdentifier) {
            targetProcess = &webProcess;
            targetPageID = pageID;
        }
    });

    if (!targetProcess || !targetPageID) {
        callback->sendFailure("WebProcess not found for frameId"_s);
        return;
    }

    targetProcess->sendWithAsyncReply(
        Messages::WebInspectorBackend::GetFrameResourceContent { frameID, url },
        [callback = WTF::move(callback)](const String& content, bool base64Encoded, const String& errorString) mutable {
            if (!errorString.isEmpty())
                callback->sendFailure(errorString);
            else
                callback->sendSuccess(content, base64Encoded);
        },
        *targetPageID);
}

// Only the frontend may set this: relaying the script from a WebContent process would let one site inject script into another site's process.
CommandResult<void> ProxyingPageAgent::setBootstrapScript(const String& source)
{
    if (!m_enabled)
        return { };

    m_bootstrapScript = source;

    forEachInstrumentedProcess([&](auto& webProcess, auto pageID) {
        webProcess.send(Messages::WebInspectorBackend::SetBootstrapScript { source }, pageID);
    });

    return { };
}

// MARK: - Page.searchInResource / Page.searchInResources fan-out
//
// Under Site Isolation each WebContent process has its own frames and its own
// BackendResourceDataStore, so both commands fan out to the hosting processes over IPC and
// aggregate here. searchInResources gathers from every process; searchInResource routes to the
// single process that owns the target requestId or frame.
void ProxyingPageAgent::searchInResource(const Protocol::Network::FrameId& frameId, const String& url, const String& query, std::optional<bool>&& caseSensitive, std::optional<bool>&& isRegex, const Protocol::Network::RequestId& requestId, Ref<SearchInResourceCallback>&& callbackMoveIn)
{
    const Ref callback = WTF::move(callbackMoveIn);
    if (!m_enabled) {
        callback->sendFailure("Not supported without Site Isolation"_s);
        return;
    }

    bool sensitive = caseSensitive && *caseSensitive;
    bool regex = isRegex && *isRegex;

    // The frontend may send an empty string when there is no requestId; treat that as the
    // frame+URL branch, matching the legacy InspectorPageAgent::searchInResource shape.
    auto convertMatchesAndForward = [callback = callback.copyRef()](Vector<Inspector::SearchMatch>&& matchesMoveIn, const String& errorString) mutable {
        const auto matches = WTF::move(matchesMoveIn);
        if (!errorString.isEmpty()) {
            callback->sendFailure(errorString);
            return;
        }
        auto array = JSON::ArrayOf<Protocol::GenericTypes::SearchMatch>::create();
        for (auto& match : matches) {
            array->addItem(Protocol::GenericTypes::SearchMatch::create()
                .setLineNumber(match.lineNumber)
                .setLineContent(match.lineContent)
                .release());
        }
        callback->sendSuccess(WTF::move(array));
    };

    Ref inspectedPage = m_inspectedPage.get();

    if (!requestId.isEmpty()) {
        // Branch A: route to the WebProcess that owns the requestId, same shape as
        // ProxyingNetworkAgent::getResponseBody. The protocol requestId is process-qualified
        // (see IdentifierRegistry::protocolRequestId), so parseProtocolRequestId yields the
        // hosting WebProcess identifier directly.
        auto parsed = IdentifierRegistry::parseProtocolRequestId(requestId);
        if (!parsed) {
            callback->sendFailure("Invalid requestId format"_s);
            return;
        }
        auto [processIdentifier, resourceID] = *parsed;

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
            Messages::WebInspectorBackend::SearchInRequest { resourceID, query, sensitive, regex },
            WTF::move(convertMatchesAndForward),
            *targetPageID);
        return;
    }

    // Branch B: route to the frame's hosting process. The frameId is hosting-process-qualified by
    // IdentifierRegistry::protocolFrameId(frameID, processID), so parseProtocolFrameId yields the
    // hosting process directly without walking the frame tree.
    auto parsedFrame = IdentifierRegistry::parseProtocolFrameId(frameId);
    if (!parsedFrame) {
        callback->sendFailure("Invalid frameId format"_s);
        return;
    }
    auto [frameProcessIdentifier, frameID] = *parsedFrame;

    RefPtr<WebKit::WebProcessProxy> targetProcess;
    std::optional<PageIdentifier> targetPageID;
    inspectedPage->forEachWebContentProcess([&](auto& webProcess, auto pageID) {
        if (webProcess.coreProcessIdentifier() == frameProcessIdentifier) {
            targetProcess = &webProcess;
            targetPageID = pageID;
        }
    });

    if (!targetProcess || !targetPageID) {
        callback->sendFailure("WebProcess not found for frameId"_s);
        return;
    }

    targetProcess->sendWithAsyncReply(
        Messages::WebInspectorBackend::SearchInFrameResource { frameID, url, query, sensitive, regex },
        WTF::move(convertMatchesAndForward),
        *targetPageID);
}

void ProxyingPageAgent::searchInResources(const String& text, std::optional<bool>&& caseSensitive, std::optional<bool>&& isRegex, Ref<SearchInResourcesCallback>&& callbackMoveIn)
{
    const Ref callback = WTF::move(callbackMoveIn);
    if (!m_enabled) {
        callback->sendFailure("Not supported without Site Isolation"_s);
        return;
    }

    Ref inspectedPage = m_inspectedPage.get();
    RefPtr mainFrame = inspectedPage->mainFrame();
    if (!mainFrame) {
        callback->sendFailure("Missing main frame"_s);
        return;
    }

    bool sensitive = caseSensitive && *caseSensitive;
    bool regex = isRegex && *isRegex;

    // Mirrors getResourceTree's fan-out: group every frame in the authoritative WebFrameProxy
    // tree by its hosting WebContent process, then ask each process to scan its own frames'
    // cached resources AND its BackendResourceDataStore (XHR/Fetch).
    struct ProcessFrames {
        RefPtr<WebKit::WebProcessProxy> process;
        Vector<FrameIdentifier> frameIDs;
    };
    HashMap<WebCore::ProcessIdentifier, ProcessFrames> framesByProcess;

    Function<void(const WebKit::WebFrameProxy&)> collectFrame = [&](const WebKit::WebFrameProxy& frame) {
        Ref process = frame.process();
        if (frame.webPageIDInCurrentProcess()) {
            auto& entry = framesByProcess.ensure(process->coreProcessIdentifier(), [&] {
                return ProcessFrames { process.ptr(), { } };
            }).iterator->value;
            entry.frameIDs.append(frame.frameID());
        }
        for (auto& child : frame.childFrames())
            collectFrame(child.get());
    };
    collectFrame(*mainFrame);

    // Aggregate per-process results once every process has replied. Mirrors getResourceTree's
    // CallbackAggregator + Box<...> pattern. Hosting process is captured per-entry so the
    // protocol frame/request IDs can be qualified correctly when building the final array.
    auto resultsByProcess = Box<HashMap<WebCore::ProcessIdentifier, Vector<Inspector::SearchResult>>>::create();
    Ref aggregator = CallbackAggregator::create([callback, resultsByProcess]() mutable {
        auto array = JSON::ArrayOf<Protocol::Page::SearchResult>::create();
        for (auto& [processID, results] : *resultsByProcess) {
            for (auto& r : borrow(results)) {
                // Page.SearchResult.frameId is required, so skip any result lacking a frameID
                // (WebInspectorBackend always sets it; see SearchResult in InspectorResourceUtilities.h).
                if (!r.frameID)
                    continue;
                auto item = Protocol::Page::SearchResult::create()
                    .setUrl(r.url)
                    .setFrameId(IdentifierRegistry::protocolFrameId(*r.frameID, processID))
                    .setMatchesCount(r.matchesCount)
                    .release();
                if (r.resourceID)
                    item->setRequestId(IdentifierRegistry::protocolRequestId(processID, *r.resourceID));
                array->addItem(WTF::move(item));
            }
        }
        callback->sendSuccess(WTF::move(array));
    });

    for (auto& entry : borrow(framesByProcess).values()) {
        Ref process = *entry.process;
        auto processID = process->coreProcessIdentifier();
        process->sendWithAsyncReply(
            Messages::WebInspectorBackend::SearchInFramesAndRequests { WTF::move(entry.frameIDs), text, sensitive, regex },
            [resultsByProcess, aggregator, processID](Vector<Inspector::SearchResult>&& results) {
                resultsByProcess->set(processID, WTF::move(results));
            },
            inspectedPage->webPageIDInProcess(process));
    }
}

// FIXME: <https://webkit.org/b/333384> Frame highlights on other ports are drawn in the frame's process, without page-wide rulers.
CommandResult<void> ProxyingPageAgent::setShowRulers(bool showRulers)
{
    if (!m_enabled)
        return { };

    Ref inspectedPage = m_inspectedPage;
    inspectedPage->inspectorController().setShowRulers(showRulers);
    return { };
}

// Fan the paint-rects toggle out to every WebContent process and remember it so a process that
// registers later (enableInstrumentationForProcess) gets it replayed. Each process draws in its own
// frame's coordinate space; the compositor already positions each process's layer tree.
CommandResult<void> ProxyingPageAgent::setShowPaintRects(bool show)
{
    m_showPaintRects = show;

    forEachInstrumentedProcess([&](auto& webProcess, auto pageID) {
        webProcess.send(Messages::WebInspectorBackend::SetShowPaintRects { show }, pageID);
    });

    return { };
}

CommandResult<void> ProxyingPageAgent::setEmulatedMedia(const String& media)
{
    if (!m_enabled)
        return makeUnexpected("Page domain must be enabled"_s);

    applyEmulatedMedia(media, std::nullopt);

    // A main-frame process that relayed a page-target override can hold a media type this replica stored as a clear,
    // which a same-value set here would leave in place. Send it the stored overrides too; a process ignores a value it
    // already holds.
    Ref inspectedPage = m_inspectedPage;
    if (isMainFrameProcess(m_mainFrameProcessWithEmulatedMedia, inspectedPage))
        sendEmulationOverridesToMainFrameProcess(m_syncState, inspectedPage);
    return { };
}

void ProxyingPageAgent::pageTargetEmulatedMediaChanged(const String& media, ProcessIdentifier relayingProcess)
{
    // Only a connected frontend sets this. Without one, a value relayed from the main-frame process would be
    // stored here and sent to every process when the next frontend enables the Page domain.
    Ref inspectedPage = m_inspectedPage;
    if (!inspectedPage->inspectorController().hasFrontends())
        return;

    // The relaying process holds the value it applied, which may differ from the one relayed here.
    m_mainFrameProcessWithEmulatedMedia = relayingProcess;

    // The relaying process already applied the value. Sent back, it could arrive after that process moved on to a
    // newer value, and apply the old one again. The cost: a web-page target write that reaches that process while this
    // relay is in flight leaves it on the newer value and every other process on this one, until the next write. A
    // per-write generation number that each WebContent process compares before applying would close both windows.
    applyEmulatedMedia(media, relayingProcess);
}

void ProxyingPageAgent::applyEmulatedMedia(const String& media, std::optional<ProcessIdentifier> skippedProcess)
{
    // A same-value set changes nothing, so it is neither stored nor sent.
    const auto& current = m_syncState.overrides().emulatedMedia;
    if (media.isEmpty() ? !current : current == media)
        return;

    // Store the override so a late-joining process inherits it at the shared join seam, then
    // broadcast it to every process already hosting a frame of the inspected page via the same
    // SetEmulationOverrides message the join path sends. The WebContent WebInspectorBackend applies
    // it to its local frames' media queries.
    m_syncState.setEmulatedMedia(media);

    // While the Page domain is disabled nothing is instrumented; enable() replays the stored value.
    forEachInstrumentedProcess([&](WebProcessProxy& process, PageIdentifier pageID) {
        if (process.coreProcessIdentifier() == skippedProcess)
            return;
        m_syncState.sendTo(process, pageID);
    });
}

#if PLATFORM(COCOA)
// The committed frame of this page that a frame target's identifier names.
static RefPtr<WebFrameProxy> frameForFrameTarget(WebFrameProxy& mainFrame, const String& targetId)
{
    for (RefPtr frame = &mainFrame; frame; frame = frame->traverseNext(&mainFrame)) {
        if (FrameInspectorTarget::toTargetID(frame->frameID(), frame->process().coreProcessIdentifier()) == targetId)
            return frame;
    }
    return nullptr;
}
#endif

// The process that hosts the DOM agent of the node's target paints the node. If frames of other processes are below
// that target's frame, it records into a remote snapshot, which the GPU process completes and only the UI process
// receives. See WebPageProxy::takeSnapshotForTargetedElement().
void ProxyingPageAgent::snapshotNode(Protocol::DOM::NodeId nodeId, const String& targetId, Ref<SnapshotNodeCallback>&& callbackMoveIn)
{
    Ref callback = WTF::move(callbackMoveIn);
#if PLATFORM(COCOA)
    Ref inspectedPage = m_inspectedPage;
    RefPtr mainFrame = inspectedPage->mainFrame();
    if (!mainFrame) {
        callback->sendFailure("Missing main frame"_s);
        return;
    }

    // The page target's nodes come from the main frame's process, and a frame target's from its frame's.
    std::optional<FrameIdentifier> targetFrameID;
    RefPtr rootFrame = mainFrame;
    if (!targetId.isEmpty()) {
        rootFrame = frameForFrameTarget(*mainFrame, targetId);
        if (!rootFrame) {
            callback->sendFailure("Missing frame target for given targetId"_s);
            return;
        }
        targetFrameID = rootFrame->frameID();
    }

    Ref process = rootFrame->process();
    auto pageID = inspectedPage->webPageIDInProcess(process);

#if ENABLE(GPU_PROCESS)
    if (inspectedPage->shouldUseRemoteSnapshotting(rootFrame.get())) {
        // Answer once both the GPU process and the root have replied, so that a failure can say why the root did not paint.
        struct RemoteSnapshotResult {
            String dataURL;
            String errorString;
        };
        auto result = Box<RemoteSnapshotResult>::create();
        Ref aggregator = CallbackAggregator::create([callback = WTF::move(callback), result] {
            if (!result->dataURL.isEmpty()) {
                callback->sendSuccess(result->dataURL);
                return;
            }
            callback->sendFailure(result->errorString.isEmpty() ? "Could not capture snapshot"_s : result->errorString);
        });

        auto snapshotIdentifier = generateRemoteSnapshotIdentifier();
        Ref gpuProcess = GPUProcessProxy::getOrCreate();
        gpuProcess->sinkCompletedSnapshotToBitmap(snapshotIdentifier, rootFrame->frameID(), [result, aggregator](std::optional<ShareableBitmap::Handle>&& handle) {
            if (!handle)
                return;
            if (RefPtr bitmap = ShareableBitmap::create(WTF::move(*handle), SharedMemory::Protection::ReadOnly)) {
                if (RetainPtr image = bitmap->createPlatformImage(DontCopyBackingStore))
                    result->dataURL = encodeDataURL(image.get(), "image/png"_s);
            }
        });
        process->sendWithAsyncReply(Messages::WebInspectorBackend::SnapshotNodeToRemoteSnapshot { targetFrameID, nodeId, snapshotIdentifier }, [result, aggregator, releaseSnapshotIfRootFails = gpuProcess->releaseSnapshotIfRootFails(snapshotIdentifier)](std::expected<void, String>&& rootResult) mutable {
            if (!rootResult)
                result->errorString = rootResult.error();
            releaseSnapshotIfRootFails(rootResult.has_value());
        }, pageID);
        return;
    }
#endif

    process->sendWithAsyncReply(Messages::WebInspectorBackend::SnapshotNode { targetFrameID, nodeId }, [callback = WTF::move(callback)](std::expected<String, String>&& result) {
        if (!result) {
            callback->sendFailure(result.error().isEmpty() ? "Could not capture snapshot"_s : result.error());
            return;
        }
        callback->sendSuccess(WTF::move(*result));
    }, pageID);
#else
    UNUSED_PARAM(nodeId);
    UNUSED_PARAM(targetId);
    callback->sendFailure("Not yet implemented under Site Isolation"_s);
#endif
}

// WebPageProxy::takeSnapshot() draws the frames of every process (remote snapshotting), so cross-origin
// iframes are included. Only the UI process receives the image, not a WebContent process.
void ProxyingPageAgent::snapshotRect(int x, int y, int width, int height, Protocol::Page::CoordinateSystem coordinateSystem, std::optional<double>&& scale, std::optional<Protocol::GenericTypes::ImageFormat>&& format, std::optional<int>&& quality, Ref<SnapshotRectCallback>&& callback)
{
#if PLATFORM(COCOA)
    auto parameters = WebCore::InspectorPageAgent::snapshotParameters(WTF::move(scale), WTF::move(format), WTF::move(quality));
    if (!parameters) {
        callback->sendFailure(parameters.error());
        return;
    }

    SnapshotOptions options;
    if (coordinateSystem == Protocol::Page::CoordinateSystem::Viewport)
        options.add(SnapshotOption::InViewCoordinates);

    // With an empty bitmap size the snapshot has the device scale factor. Otherwise the bitmap size gives the scale.
    IntSize bitmapSize;
    if (parameters->scale) {
        FloatSize scaledSize { static_cast<float>(width), static_cast<float>(height) };
        scaledSize.scale(*parameters->scale);
        bitmapSize = expandedIntSize(scaledSize);
    }

    protect(m_inspectedPage.get())->takeSnapshot({ x, y, width, height }, bitmapSize, options, [callback = WTF::move(callback), parameters = WTF::move(*parameters)](CGImageRef image) {
        if (!image) {
            callback->sendFailure("Could not capture snapshot"_s);
            return;
        }
        callback->sendSuccess(encodeDataURL(image, parameters.mimeType, parameters.quality));
    });
#else
    UNUSED_PARAM(x);
    UNUSED_PARAM(y);
    UNUSED_PARAM(width);
    UNUSED_PARAM(height);
    UNUSED_PARAM(coordinateSystem);
    UNUSED_PARAM(scale);
    UNUSED_PARAM(format);
    UNUSED_PARAM(quality);
    callback->sendFailure("Not yet implemented under Site Isolation"_s);
#endif
}

#if ENABLE(WEB_ARCHIVE) && USE(CF)
void ProxyingPageAgent::archive(Ref<ArchiveCallback>&& callback)
{
    protect(m_inspectedPage.get())->getWebArchiveData([callback = WTF::move(callback)](API::Data* data) {
        if (!data) {
            callback->sendFailure("Could not create web archive"_s);
            return;
        }
        callback->sendSuccess(base64EncodeToString(data->span()));
    });
}
#endif

#if !PLATFORM(COCOA)
CommandResult<void> ProxyingPageAgent::setScreenSizeOverride(std::optional<int>&&, std::optional<int>&&)
{
    return { };
}
#endif

} // namespace Inspector
