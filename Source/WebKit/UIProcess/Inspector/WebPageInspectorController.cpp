/*
 * Copyright (C) 2018-2020 Apple Inc. All rights reserved.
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
 * THIS SOFTWARE IS PROVIDED BY APPLE INC. ``AS IS'' AND ANY
 * EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
 * IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR
 * PURPOSE ARE DISCLAIMED.  IN NO EVENT SHALL APPLE INC. OR
 * CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL,
 * EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO,
 * PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR
 * PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY
 * OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
 * OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

#include "config.h"
#include "WebPageInspectorController.h"

#include "APIUIClient.h"
#include "BrowsingContextGroup.h"
#include "DebuggerPauseCoordinator.h"
#include "FrameInspectorTarget.h"
#include "FrameInspectorTargetProxy.h"
#include "GPUProcessProxy.h"
#include "ImageOptions.h"
#include "InspectorBrowserAgent.h"
#include "InspectorStorageAgent.h"
#include "InstrumentedFrameRecord.h"
#include "PageInspectorTarget.h"
#include "PageInspectorTargetProxy.h"
#include "ProvisionalFrameProxy.h"
#include "ProvisionalPageProxy.h"
#include "ProxyingNetworkAgent.h"
#include "ProxyingPageAgent.h"
#include "WebFrameProxy.h"
#include "WebPageInspectorAgentBase.h"
#include "WebPageMessages.h"
#include "WebPageProxy.h"
#include "WebProcessProxy.h"
#include "WebsiteDataStore.h"
#include <JavaScriptCore/InspectorAgentBase.h>
#include <JavaScriptCore/InspectorBackendDispatcher.h>
#include <JavaScriptCore/InspectorBackendDispatchers.h>
#include <JavaScriptCore/InspectorFrontendRouter.h>
#include <JavaScriptCore/InspectorProtocolObjects.h>
#include <JavaScriptCore/InspectorTargetAgent.h>
#include <WebCore/ImageBuffer.h>
#include <WebCore/ImageUtilities.h>
#include <WebCore/ShareableBitmap.h>
#include <algorithm>
#include <wtf/Assertions.h>
#include <wtf/Borrow.h>
#include <wtf/CheckedPtr.h>
#include <wtf/HashMap.h>
#include <wtf/NeverDestroyed.h>
#include <wtf/RefPtr.h>
#include <wtf/RunLoop.h>
#include <wtf/TZoneMallocInlines.h>
#include <wtf/TypeCasts.h>
#include <wtf/Vector.h>
#include <wtf/WorkQueue.h>

#if PLATFORM(MAC)
#include "PageClient.h"
#include "RemoteScrollingCoordinatorProxy.h"
#include <WebCore/LocalFrameView.h>
#endif

namespace WebKit {

using namespace Inspector;

static String getTargetID(const ProvisionalPageProxy& provisionalPage)
{
    return PageInspectorTarget::toTargetID(provisionalPage.webPageID());
}

// For an uncommitted provisional page, which is delegated through its main frame target under SI.
static String getMainFrameTargetID(const ProvisionalPageProxy& provisionalPage)
{
    return FrameInspectorTarget::toTargetID(protect(provisionalPage.mainFrame())->frameID(), provisionalPage.process().coreProcessIdentifier());
}

static String getTargetID(const WebFrameProxy& frame)
{
    return FrameInspectorTarget::toTargetID(frame.frameID(), frame.process().coreProcessIdentifier());
}

static String getTargetID(const ProvisionalFrameProxy& provisionalFrame)
{
    return FrameInspectorTarget::toTargetID(provisionalFrame.frame().frameID(), provisionalFrame.process().coreProcessIdentifier());
}

WTF_MAKE_TZONE_ALLOCATED_IMPL(WebPageInspectorController);

WebPageInspectorController::WebPageInspectorController(WebPageProxy& inspectedPage)
    : m_frontendRouter(FrontendRouter::create())
    , m_backendDispatcher(BackendDispatcher::create(m_frontendRouter.copyRef()))
    , m_inspectedPage(inspectedPage)
{
    auto targetAgent = makeUniqueRef<InspectorTargetAgent>(m_frontendRouter, m_backendDispatcher);
    m_targetAgent = targetAgent.ptr();
    m_agents.append(WTF::move(targetAgent));
}

WebPageInspectorController::~WebPageInspectorController()
{
    finishTimelineScreenshot();
}

void WebPageInspectorController::init()
{
    String pageTargetId = PageInspectorTarget::toTargetID(m_inspectedPage->webPageIDInMainFrameProcess());
    addTarget(PageInspectorTargetProxy::create(protect(m_inspectedPage), pageTargetId, Inspector::InspectorTargetType::Page));
}

void WebPageInspectorController::pageClosed()
{
    m_debuggerPauseCoordinator = nullptr;
    finishTimelineScreenshot();
    disconnectAllFrontends();
#if PLATFORM(COCOA)
    m_consoleScreenshots.clear();
#endif

    m_agents.discardValues();
}

bool WebPageInspectorController::hasLocalFrontend() const
{
    return m_frontendRouter->hasLocalFrontend();
}

bool WebPageInspectorController::hasFrontends() const
{
    return m_frontendRouter->hasFrontends();
}

void WebPageInspectorController::connectFrontend(Inspector::FrontendChannel& frontendChannel, bool, bool)
{
    createLazyAgents();

    bool connectingFirstFrontend = !m_frontendRouter->hasFrontends();

    m_frontendRouter->connectFrontend(frontendChannel);

    if (connectingFirstFrontend) {
        m_agents.didCreateFrontendAndBackend();
        if (m_networkAgent)
            m_networkAgent->didCreateFrontendAndBackend();
        if (m_pageAgent)
            m_pageAgent->didCreateFrontendAndBackend();
#if PLATFORM(COCOA)
        // The frames' consoles replay their messages without the images.
        for (auto& screenshots : m_consoleScreenshots.values()) {
            for (auto& screenshot : borrow(screenshots))
                sendConsoleScreenshot(screenshot);
        }
#endif
    }

    // FIXME: A frontend that connects while a debugger pause session is open does not learn about it until the session changes.
    Ref inspectedPage = m_inspectedPage.get();
    inspectedPage->didChangeInspectorFrontendCount(m_frontendRouter->frontendCount());

#if ENABLE(REMOTE_INSPECTOR)
    if (hasLocalFrontend())
        inspectedPage->remoteInspectorInformationDidChange();
#endif
}

void WebPageInspectorController::disconnectFrontend(FrontendChannel& frontendChannel)
{
    m_frontendRouter->disconnectFrontend(frontendChannel);

    bool disconnectingLastFrontend = !m_frontendRouter->hasFrontends();
    if (disconnectingLastFrontend) {
        m_agents.willDestroyFrontendAndBackend(DisconnectReason::InspectorDestroyed);
        if (m_networkAgent)
            m_networkAgent->willDestroyFrontendAndBackend(DisconnectReason::InspectorDestroyed);
        if (m_pageAgent)
            m_pageAgent->willDestroyFrontendAndBackend(DisconnectReason::InspectorDestroyed);
#if PLATFORM(MAC)
        clearAllFrameHighlights();
#endif
    }

    Ref inspectedPage = m_inspectedPage.get();
    inspectedPage->didChangeInspectorFrontendCount(m_frontendRouter->frontendCount());
    if (disconnectingLastFrontend && m_debuggerPauseCoordinator)
        CheckedPtr { m_debuggerPauseCoordinator }->closeSession();

#if ENABLE(REMOTE_INSPECTOR)
    if (disconnectingLastFrontend)
        inspectedPage->remoteInspectorInformationDidChange();
#endif
}

void WebPageInspectorController::disconnectAllFrontends()
{
    // FIXME: Handle a local inspector client.

    if (!m_frontendRouter->hasFrontends())
        return;

    // Notify agents first, since they may need to use InspectorBackendClient.
    m_agents.willDestroyFrontendAndBackend(DisconnectReason::InspectedTargetDestroyed);
    if (m_networkAgent)
        m_networkAgent->willDestroyFrontendAndBackend(DisconnectReason::InspectedTargetDestroyed);
    if (m_pageAgent)
        m_pageAgent->willDestroyFrontendAndBackend(DisconnectReason::InspectedTargetDestroyed);

    // Disconnect any remaining remote frontends.
    m_frontendRouter->disconnectAllFrontends();

#if PLATFORM(MAC)
    clearAllFrameHighlights();
#endif

    Ref inspectedPage = m_inspectedPage.get();
    inspectedPage->didChangeInspectorFrontendCount(m_frontendRouter->frontendCount());
    if (m_debuggerPauseCoordinator)
        CheckedPtr { m_debuggerPauseCoordinator }->closeSession();

#if ENABLE(REMOTE_INSPECTOR)
    inspectedPage->remoteInspectorInformationDidChange();
#endif
}

void WebPageInspectorController::dispatchMessageFromFrontend(StringView message)
{
    m_backendDispatcher->dispatch(message);
}

#if ENABLE(REMOTE_INSPECTOR)
void WebPageInspectorController::setIndicating(bool indicating)
{
    Ref inspectedPage = m_inspectedPage.get();
#if !PLATFORM(IOS_FAMILY)
    inspectedPage->setIndicating(indicating);
#else
    if (indicating)
        inspectedPage->showInspectorIndication();
    else
        inspectedPage->hideInspectorIndication();
#endif
}
#endif

void WebPageInspectorController::debuggerPauseSessionDidChange(WebCore::DebuggerPauseSessionIdentifier sessionID, bool isPaused, const Vector<String>& stoppingTargetIDs)
{
    if (CheckedPtr targetAgent = m_targetAgent) {
        auto targetIDs = JSON::ArrayOf<RefPtr<StringImpl>>::create();
        for (auto& targetID : borrow(stoppingTargetIDs))
            targetIDs->addItem(targetID.impl());
        targetAgent->debuggerPauseSessionChanged(String::number(sessionID.toUInt64()).releaseImpl(), isPaused, WTF::move(targetIDs));
    }
}

void WebPageInspectorController::sendMessageToInspectorFrontend(const String& targetId, StringImpl* message)
{
    if (!decltype(m_targets)::isValidKey(targetId))
        return;

    if (!m_targets.contains(targetId)) {
        // FIXME <https://webkit.org/b/308182>: This assertion is currently relaxed under site isolation.
        // More fine-tuning is needed around reporting provisional frame targets' destruction.
        if (shouldManageFrameTargets())
            return;

        ASSERT_NOT_REACHED_WITH_MESSAGE("Sending a message from an untracked target to the frontend.");
    }

    protect(m_targetAgent)->sendMessageFromTargetToFrontend(targetId.impl(), message);
}

bool WebPageInspectorController::shouldPauseLoadingForPage(const ProvisionalPageProxy& provisionalPage) const
{
    if (!m_frontendRouter->hasFrontends())
        return false;

    if (!shouldManageFrameTargets()) {
        CheckedPtr target = m_targets.get(getTargetID(provisionalPage));
        ASSERT(target);
        return target->isPaused();
    }

    CheckedPtr target = m_targets.get(getMainFrameTargetID(provisionalPage));
    ASSERT(target);
    return target->isPaused();
}

void WebPageInspectorController::setContinueLoadingCallbackForPage(const ProvisionalPageProxy& provisionalPage, WTF::Function<void()>&& callback)
{
    if (!shouldManageFrameTargets()) {
        CheckedPtr target = m_targets.get(getTargetID(provisionalPage));
        ASSERT(target);
        target->setResumeCallback(WTF::move(callback));
        return;
    }

    CheckedPtr target = m_targets.get(getMainFrameTargetID(provisionalPage));
    ASSERT(target);
    target->setResumeCallback(WTF::move(callback));
}

bool WebPageInspectorController::shouldPauseLoadingForFrame(const ProvisionalFrameProxy& provisionalFrame) const
{
    if (!shouldManageFrameTargets())
        return false;

    if (!m_frontendRouter->hasFrontends())
        return false;

    // A provisional frame in a frame tree that is not attached to the page yet has no target. See didCreateProvisionalFrame.
    CheckedPtr target = m_targets.get(getTargetID(provisionalFrame));
    return target && target->isPaused();
}

void WebPageInspectorController::setContinueLoadingCallbackForFrame(const ProvisionalFrameProxy& provisionalFrame, WTF::Function<void()>&& callback)
{
    ASSERT(shouldManageFrameTargets());

    CheckedPtr target = m_targets.get(getTargetID(provisionalFrame));
    ASSERT(target);
    target->setResumeCallback(WTF::move(callback));
}

void WebPageInspectorController::didCreateProvisionalPage(ProvisionalPageProxy& provisionalPage, WebCore::FrameIdentifier mainFrameID, WebProcessProxy& mainFrameProcess)
{
    addTarget(PageInspectorTargetProxy::create(provisionalPage, getTargetID(provisionalPage), Inspector::InspectorTargetType::Page));

    if (!shouldManageFrameTargets())
        return;

    constexpr bool isProvisional = true;
    addTarget(makeUnique<FrameInspectorTargetProxy>(mainFrameID, mainFrameProcess, isProvisional));

    // The new process loads the main document before the provisional page commits, so register it now.
    if (m_networkAgent)
        m_networkAgent->registerProvisionalPage(provisionalPage);
    if (m_pageAgent)
        m_pageAgent->registerProvisionalPage(provisionalPage);
}

void WebPageInspectorController::willDestroyProvisionalPage(const ProvisionalPageProxy& provisionalPage, WebCore::FrameIdentifier mainFrameID, WebCore::ProcessIdentifier mainFrameProcessID)
{
    removeTarget(getTargetID(provisionalPage));

    if (!shouldManageFrameTargets())
        return;

    removeTarget(FrameInspectorTarget::toTargetID(mainFrameID, mainFrameProcessID));

    // Only a discarded provisional page gets here. On commit, didCommitProvisionalPage carries its registration over.
    if (m_networkAgent)
        m_networkAgent->unregisterProvisionalPage(provisionalPage);
    if (m_pageAgent)
        m_pageAgent->unregisterProvisionalPage(provisionalPage);
}

void WebPageInspectorController::didCommitProvisionalPage(std::optional<WebCore::FrameIdentifier> oldMainFrameID, WebCore::ProcessIdentifier oldProcessID, WebCore::PageIdentifier oldWebPageID, WebCore::PageIdentifier newWebPageID, ShouldNotifyWebProcess shouldNotifyWebProcess)
{
    String oldPageTargetID = PageInspectorTarget::toTargetID(oldWebPageID);
    String newPageTargetID = PageInspectorTarget::toTargetID(newWebPageID);
    CheckedPtr targetAgent = m_targetAgent;

    // Commit the provisional page target.
    CheckedPtr newPageTarget = m_targets.get(newPageTargetID);
    ASSERT(newPageTarget);
    newPageTarget->didCommitProvisionalTarget();
    targetAgent->didCommitProvisionalTarget(oldPageTargetID.impl(), newPageTargetID.impl());

    // Commit the provisional main frame target.
    bool shouldManageFrameTargets = this->shouldManageFrameTargets();
    String mainFrameTargetID;
    if (shouldManageFrameTargets) {
        RefPtr mainFrame = protect(m_inspectedPage)->mainFrame();
        mainFrameTargetID = FrameInspectorTarget::toTargetID(mainFrame->frameID(), protect(mainFrame->process())->coreProcessIdentifier());

        CheckedPtr mainFrameTarget = m_targets.get(mainFrameTargetID);
        ASSERT(mainFrameTarget && mainFrameTarget->isProvisional());
        mainFrameTarget->didCommitProvisionalTarget();

        ASSERT(oldMainFrameID);
        String oldMainFrameTargetID = FrameInspectorTarget::toTargetID(*oldMainFrameID, oldProcessID);
        targetAgent->didCommitProvisionalTarget(oldMainFrameTargetID.impl(), mainFrameTargetID.impl());
    }

    // A page restored from the back/forward cache commits with its subframes, which can already have provisional frames.
    Vector<Ref<WebFrameProxy>> committedFrames;
    HashSet<WebCore::FrameIdentifier> committedFrameIDs;
    HashSet<String> committedFrameTargetIDs;
    if (shouldManageFrameTargets) {
        for (RefPtr frame = protect(m_inspectedPage)->mainFrame(); frame; frame = frame->traverseNext().frame) {
            committedFrameIDs.add(frame->frameID());
            committedFrameTargetIDs.add(getTargetID(*frame));
            if (RefPtr provisionalFrame = frame->provisionalFrame())
                committedFrameTargetIDs.add(getTargetID(*provisionalFrame));
            committedFrames.append(*frame);
        }
    }

    // Update target list to only include targets belonging to the committed page.
    const Vector targetIDsToRemove = [&] {
        Vector<String> targetIDsToRemove;
        for (auto& [targetID, target] : borrow(m_targets)) {
            if (targetID == newPageTargetID)
                continue;
            if (committedFrameTargetIDs.contains(targetID))
                continue;
            targetIDsToRemove.append(targetID);
        }
        return targetIDsToRemove;
    }();

    RefPtr oldProcess = WebProcessProxy::processForIdentifier(oldProcessID);
    bool hasFrontends = m_frontendRouter->hasFrontends();

    for (auto& targetID : targetIDsToRemove) {
        CheckedPtr target = m_targets.get(targetID);
        if (!target)
            continue;

        if (hasFrontends) {
            // PageInspectorTargetProxy would route through the WebPageProxy, which already points at the new process.
            if (targetID == oldPageTargetID) {
                if (oldProcess && shouldNotifyWebProcess == ShouldNotifyWebProcess::Yes)
                    oldProcess->send(Messages::WebPage::DisconnectInspector(), oldWebPageID);
            } else
                target->disconnect();
        }

#if PLATFORM(COCOA)
        discardConsoleScreenshotsForTarget(targetID);
#endif
        targetAgent->targetDestroyed(*target);
    }

    for (auto& targetID : targetIDsToRemove)
        m_targets.remove(targetID);

    if (!shouldManageFrameTargets)
        return;

    // Release the registrations of frames that left the tree, including those suspended with the previous document.
    // The old main frame's registration is for the old process, even when the committed page reuses the frame.
    // Only the old process's WebPage can be closed; frames of the previous page in other processes are still told.
    std::optional<InstrumentedFrameRecord::Key> closedPage;
    if (shouldNotifyWebProcess == ShouldNotifyWebProcess::No)
        closedPage = InstrumentedFrameRecord::Key { oldProcessID, oldWebPageID };
    auto unregisterFramesNotInCommittedTree = [&](auto& agent) {
        if (oldMainFrameID)
            agent.unregisterFrame(*oldMainFrameID, IsProvisionalFrame::No, closedPage);
        for (auto frameID : agent.registeredFrameIDs()) {
            if (committedFrameIDs.contains(frameID))
                continue;
            agent.unregisterFrame(frameID, IsProvisionalFrame::No, closedPage);
            agent.unregisterFrame(frameID, IsProvisionalFrame::Yes, closedPage);
        }
    };
    if (m_pageAgent)
        unregisterFramesNotInCommittedTree(*m_pageAgent);
    if (m_networkAgent)
        unregisterFramesNotInCommittedTree(*m_networkAgent);

    // The registration made in didCreateProvisionalPage now belongs to the committed main frame.
    auto mainFrameID = committedFrames.first()->frameID();
    if (m_pageAgent)
        m_pageAgent->didCommitProvisionalFrame(mainFrameID);
    if (m_networkAgent)
        m_networkAgent->didCommitProvisionalFrame(mainFrameID);

    // Subframes of a restored page, including those created before this commit, get their targets and registrations here.
    for (auto& frame : borrow(committedFrames))
        attachFrame(frame);

    if (m_showRulers) {
        Ref inspectedPage { m_inspectedPage };
        protect(inspectedPage->legacyMainFrameProcess())->send(Messages::WebPage::SetInspectorShowRulers(true), newWebPageID);
    }

#if PLATFORM(MAC)
    // The new main frame's process draws its ruler bars until told otherwise.
    m_mainFrameRulerBarsSuppressed = false;
    updateMainFrameRulerBars();
#endif
}

void WebPageInspectorController::frameDidPauseForDebugger(WebProcessProxy& process, WebCore::FrameIdentifier frameID)
{
    if (!m_debuggerPauseCoordinator)
        m_debuggerPauseCoordinator = makeUnique<DebuggerPauseCoordinator>(protect(m_inspectedPage));
    CheckedPtr { m_debuggerPauseCoordinator }->frameDidPause(process, frameID);
}

void WebPageInspectorController::frameDidContinueForDebugger(WebProcessProxy& process, WebCore::FrameIdentifier frameID)
{
    if (m_debuggerPauseCoordinator)
        CheckedPtr { m_debuggerPauseCoordinator }->frameDidContinue(process, frameID);
}

// The session of any page in the browsing context group may hold the added page.
void WebPageInspectorController::pageWasAddedToProcess(BrowsingContextGroup& group, WebProcessProxy& process, WebCore::PageIdentifier pageID)
{
    group.forEachPage([&](WebPageProxy& page) {
        page.inspectorController().browsingContextGroupPageWasAddedToProcess(process, pageID);
    });
}

void WebPageInspectorController::browsingContextGroupPageWasAddedToProcess(WebProcessProxy& process, WebCore::PageIdentifier pageID)
{
    if (m_debuggerPauseCoordinator)
        CheckedPtr { m_debuggerPauseCoordinator }->pageWasAdded(process, pageID);
}

void WebPageInspectorController::frameDidChangeProcess(WebCore::FrameIdentifier frameID, WebCore::ProcessIdentifier newProcessID)
{
    if (m_debuggerPauseCoordinator)
        CheckedPtr { m_debuggerPauseCoordinator }->frameDidChangeProcess(frameID, newProcessID);

#if PLATFORM(MAC)
    clearFrameHighlightNotFromProcess(frameID, newProcessID);
#endif
}

void WebPageInspectorController::mainFrameDidStartProvisionalLoad()
{
    m_isMainFrameNavigating = true;
    if (m_debuggerPauseCoordinator)
        CheckedPtr { m_debuggerPauseCoordinator }->mainFrameDidStartProvisionalLoad();
}

void WebPageInspectorController::mainFrameDidCommitLoad()
{
    m_isMainFrameNavigating = false;
    if (m_debuggerPauseCoordinator)
        CheckedPtr { m_debuggerPauseCoordinator }->closeSession();
}

void WebPageInspectorController::mainFrameProvisionalLoadDidEnd(ProvisionalLoadIsReplaced isReplaced)
{
    if (isReplaced == ProvisionalLoadIsReplaced::Yes)
        return;

    m_isMainFrameNavigating = false;
    if (m_debuggerPauseCoordinator)
        CheckedPtr { m_debuggerPauseCoordinator }->openSessionIfFramesAreStopping();
}

void WebPageInspectorController::processDidTerminate(WebProcessProxy& process)
{
    if (m_debuggerPauseCoordinator)
        CheckedPtr { m_debuggerPauseCoordinator }->processDidTerminate(process);

#if PLATFORM(MAC)
    if (m_frameHighlights.removeIf([processID = process.coreProcessIdentifier()](auto& entry) { return entry.value.processID == processID; }))
        frameHighlightsDidChange();
#endif

    if (!shouldManageFrameTargets())
        return;

    if (m_networkAgent)
        m_networkAgent->processDidTerminate(process);
    if (m_pageAgent)
        m_pageAgent->processDidTerminate(process);

    // A frame can outlive its process, but its target in that process can never answer again. Compare process
    // identifiers, because the process of a stale target may already be destroyed.
    // When a remote process exits, its paused provisional frame targets are already gone: the provisional frame is
    // canceled before this runs, and willDestroyProvisionalFrame resumes its target before removing it.
    // FIXME <https://webkit.org/b/331366>: When the main frame's process exits, frames are detached from the page
    // before their provisional frames are destroyed, so willDestroyProvisionalFrame never resumes their paused targets.
    Vector<String> targetIDs;
    for (auto& [targetID, target] : borrow(m_targets)) {
        if (CheckedPtr frameTarget = dynamicDowncast<FrameInspectorTargetProxy>(*target); frameTarget && frameTarget->processID() == process.coreProcessIdentifier())
            targetIDs.append(targetID);
    }
    for (auto& targetID : borrow(targetIDs))
        removeTarget(targetID);
}

void WebPageInspectorController::didCreateFrame(WebFrameProxy& frame)
{
    if (!shouldManageFrameTargets())
        return;

    // A frame created in a frame tree that is being restored from the back/forward cache is attached with that tree.
    if (!isInAttachedFrameTree(frame))
        return;

    attachFrame(frame);
}

void WebPageInspectorController::willDestroyFrame(const WebFrameProxy& frame)
{
    if (m_debuggerPauseCoordinator)
        CheckedPtr { m_debuggerPauseCoordinator }->frameWillBeDestroyed(frame.frameID());

#if PLATFORM(MAC)
    clearFrameHighlight(frame.frameID());
#endif

    if (!shouldManageFrameTargets())
        return;

    // A WebFrameProxy persists across process swaps, so its destruction is when its removal is reported. A frame that
    // went into the back/forward cache has already left the attached tree and is not reported.
    if (m_networkAgent)
        m_networkAgent->unregisterFrame(frame.frameID(), IsProvisionalFrame::No);
    if (m_pageAgent)
        m_pageAgent->frameDestroyed(frame.frameID());

    removeTarget(getTargetID(frame));
}

void WebPageInspectorController::didCreateProvisionalFrame(ProvisionalFrameProxy& provisionalFrame)
{
    if (!shouldManageFrameTargets())
        return;

    // A frame in a tree that is being restored from the back/forward cache can start loading in another process before
    // the tree is attached. Its page ID in that process is not known until then, so it is attached with the tree.
    if (!isInAttachedFrameTree(protect(provisionalFrame.frame())))
        return;

    constexpr bool isProvisional = true;
    addTarget(makeUnique<FrameInspectorTargetProxy>(protect(provisionalFrame.frame())->frameID(), protect(provisionalFrame.process()), isProvisional));

    // Register instrumentation for the provisional frame's (possibly brand-new, cross-origin) process
    // *before* it commits, so the UIProcess agents have a message receiver ready when the child loads
    // its document and fires its initial frameNavigated. didCommitProvisionalFrame is too late: both
    // happen in the child's own process before then. See webkit.org/b/308896 and webkit.org/b/328708.
    if (m_networkAgent)
        m_networkAgent->registerProvisionalFrame(provisionalFrame);
    if (m_pageAgent) {
        m_pageAgent->registerProvisionalFrame(provisionalFrame);
        m_pageAgent->provisionalFrameCreated(protect(provisionalFrame.frame()), protect(provisionalFrame.process())->coreProcessIdentifier());
    }
}

void WebPageInspectorController::willDestroyProvisionalFrame(const ProvisionalFrameProxy& provisionalFrame)
{
    if (!shouldManageFrameTargets())
        return;

    String targetId = getTargetID(provisionalFrame);
    if (CheckedPtr target = m_targets.get(targetId)) {
        // The resume callback is required because it wraps a CompletionHandler from
        // prepareForProvisionalLoadInProcess. CompletionHandlers must be called before destruction.
        if (target->isPaused())
            target->resume();
    }
    removeTarget(targetId);

    // Only a discarded provisional frame gets here. On commit, didCommitProvisionalFrame carries its registration over.
    auto frameID = protect(provisionalFrame.frame())->frameID();
    if (m_networkAgent)
        m_networkAgent->unregisterFrame(frameID, IsProvisionalFrame::Yes);
    if (m_pageAgent)
        m_pageAgent->provisionalFrameDiscarded(frameID, protect(provisionalFrame.process())->coreProcessIdentifier());
}

void WebPageInspectorController::didCommitProvisionalFrame(WebFrameProxy& frame, WebCore::ProcessIdentifier oldProcessID, WebCore::ProcessIdentifier newProcessID)
{
#if PLATFORM(MAC)
    clearFrameHighlightNotFromProcess(frame.frameID(), newProcessID);
#endif

    if (!shouldManageFrameTargets())
        return;

    // A frame outside the attached tree has no target or registration.
    if (!isInAttachedFrameTree(frame))
        return;

    WebCore::FrameIdentifier frameID = frame.frameID();
    String oldTargetID = FrameInspectorTarget::toTargetID(frameID, oldProcessID);
    String newTargetID = FrameInspectorTarget::toTargetID(frameID, newProcessID);

    CheckedPtr targetAgent = m_targetAgent;

    // The target may be gone, for example when the frame's previous process terminated.
    if (CheckedPtr newTarget = m_targets.get(newTargetID)) {
        newTarget->didCommitProvisionalTarget();
        targetAgent->didCommitProvisionalTarget(oldTargetID.impl(), newTargetID.impl());
    }

    // A same-process commit has oldTargetID == newTargetID; taking it would destroy what we just committed.
    if (oldTargetID != newTargetID) {
        if (auto oldTarget = m_targets.take(oldTargetID))
            targetAgent->targetDestroyed(protect(*oldTarget));
    }

    // The registration made in didCreateProvisionalFrame now belongs to the committed frame.
    if (m_networkAgent)
        m_networkAgent->didCommitProvisionalFrame(frameID);

    if (m_pageAgent) {
        m_pageAgent->didCommitProvisionalFrame(frameID);
        if (oldProcessID != newProcessID)
            m_pageAgent->frameSwappedOutOfProcess(frameID, oldProcessID);
    }
}

// Detached frames keep their cached document info in the Page agent: WebContent does not send frameNavigated for
// subframes restored from the back/forward cache.
void WebPageInspectorController::framesWillDetachForBackForwardCache(const Vector<Ref<WebFrameProxy>>& subtrees)
{
    if (!shouldManageFrameTargets())
        return;

    for (auto& frame : framesInSubtrees(subtrees))
        detachFrame(frame);
}

void WebPageInspectorController::framesDidAttachFromBackForwardCache(const Vector<Ref<WebFrameProxy>>& subtrees)
{
    if (!shouldManageFrameTargets())
        return;

    for (auto& frame : framesInSubtrees(subtrees)) {
        if (isInAttachedFrameTree(frame))
            attachFrame(frame);
    }
}

Vector<Ref<WebFrameProxy>> WebPageInspectorController::framesInSubtrees(const Vector<Ref<WebFrameProxy>>& subtrees)
{
    Vector<Ref<WebFrameProxy>> frames;
    auto appendSubtree = [&](auto& appendSubtree, WebFrameProxy& frame) -> void {
        frames.append(frame);
        for (Ref child : frame.childFrames())
            appendSubtree(appendSubtree, child);
    };
    for (Ref frame : borrow(subtrees))
        appendSubtree(appendSubtree, frame);
    return frames;
}

// Parent links are intact when a frame is created or attached. Do not use this while a frame is being destroyed:
// disconnect(), removeChildFrames() and webProcessWillShutDown() clear the links first.
bool WebPageInspectorController::isInAttachedFrameTree(const WebFrameProxy& frame) const
{
    RefPtr root = &frame;
    while (RefPtr parent = root->parentFrame())
        root = WTF::move(parent);
    return root == protect(m_inspectedPage)->mainFrame();
}

// Gives a frame that joins the attached tree, and its provisional frame, what a new frame gets. Skips what it already has.
void WebPageInspectorController::attachFrame(WebFrameProxy& frame)
{
    // The target of a frame whose subframe process has terminated could never answer.
    bool needsTarget = frame.webPageIDInCurrentProcess() && !m_targets.contains(getTargetID(frame));
    RefPtr provisionalFrame = frame.provisionalFrame();
    bool needsProvisionalTarget = provisionalFrame && !m_targets.contains(getTargetID(*provisionalFrame));

    if (needsTarget) {
        constexpr bool isProvisional = false;
        addTarget(makeUnique<FrameInspectorTargetProxy>(frame.frameID(), protect(frame.process()), isProvisional));
    }
    if (needsProvisionalTarget) {
        constexpr bool isProvisional = true;
        addTarget(makeUnique<FrameInspectorTargetProxy>(frame.frameID(), protect(provisionalFrame->process()), isProvisional));
    }

    if (m_networkAgent)
        m_networkAgent->registerFrame(frame);

    if (m_pageAgent) {
        m_pageAgent->registerFrame(frame);
        if (needsTarget)
            m_pageAgent->frameCreated(frame);
        if (needsProvisionalTarget)
            m_pageAgent->provisionalFrameCreated(frame, protect(provisionalFrame->process())->coreProcessIdentifier());
    }
}

// Unlike destroying a frame, detaching does not report its removal: the frame can be attached again.
void WebPageInspectorController::detachFrame(WebFrameProxy& frame)
{
    auto removeFrameTarget = [&](const String& targetID) {
        {
            CheckedPtr target = m_targets.get(targetID);
            if (!target)
                return;

            // Disconnecting resumes a paused target, whose resume callback must be called.
            if (m_frontendRouter->hasFrontends())
                target->disconnect();
            else if (target->isPaused())
                target->resume();
        }
        removeTarget(targetID);
    };

    removeFrameTarget(getTargetID(frame));
    if (RefPtr provisionalFrame = frame.provisionalFrame())
        removeFrameTarget(getTargetID(*provisionalFrame));

    auto frameID = frame.frameID();
    auto unregisterFrame = [&](auto& agent) {
        agent.unregisterFrame(frameID, IsProvisionalFrame::No);
        agent.unregisterFrame(frameID, IsProvisionalFrame::Yes);
    };
    if (m_pageAgent)
        unregisterFrame(*m_pageAgent);
    if (m_networkAgent)
        unregisterFrame(*m_networkAgent);
}

InspectorBrowserAgent* WebPageInspectorController::enabledBrowserAgent() const
{
    return m_enabledBrowserAgent.get();
}

WebPageAgentContext WebPageInspectorController::webPageAgentContext()
{
    return {
        m_frontendRouter,
        m_backendDispatcher,
        m_inspectedPage,
    };
}

void WebPageInspectorController::createLazyAgents()
{
    if (m_didCreateLazyAgents)
        return;

    m_didCreateLazyAgents = true;

    auto webPageContext = webPageAgentContext();

    m_agents.append(makeUniqueRef<InspectorBrowserAgent>(webPageContext));
    m_agents.append(makeUniqueRef<InspectorStorageAgent>(webPageContext));

    if (protect(protect(m_inspectedPage)->preferences())->siteIsolationEnabled()) {
        // ProxyingNetworkAgent and ProxyingPageAgent are RefCounted (for IPC MessageReceiver)
        // so they can't be stored in AgentRegistry which expects UniqueRef ownership.
        // Their lifecycle (didCreateFrontendAndBackend / willDestroyFrontendAndBackend) is
        // managed explicitly in connectFrontend / disconnectFrontend / disconnectAllFrontends.
        lazyInitialize(m_networkAgent, adoptRef(*new Inspector::ProxyingNetworkAgent(webPageContext)));
        lazyInitialize(m_pageAgent, adoptRef(*new Inspector::ProxyingPageAgent(webPageContext)));
    }
}

void WebPageInspectorController::addTarget(std::unique_ptr<InspectorTargetProxy>&& target)
{
    protect(m_targetAgent)->targetCreated(*target);
    m_targets.set(target->identifier(), WTF::move(target));
}

void WebPageInspectorController::removeTarget(const String& targetId)
{
    auto target = m_targets.take(targetId);
    if (!target)
        return;
#if PLATFORM(COCOA)
    discardConsoleScreenshotsForTarget(targetId);
#endif
    protect(m_targetAgent)->targetDestroyed(CheckedRef { *target });
}

bool WebPageInspectorController::shouldManageFrameTargets() const
{
    return protect(protect(m_inspectedPage)->preferences())->siteIsolationEnabled();
}

bool WebPageInspectorController::isNetworkInstrumentationEnabled() const
{
    return m_networkAgent && m_networkAgent->isEnabled();
}

bool WebPageInspectorController::isPageInstrumentationEnabled() const
{
    return m_pageAgent && m_pageAgent->isEnabled();
}

Inspector::EmulationOverrides WebPageInspectorController::emulationOverrides() const
{
    return m_pageAgent ? m_pageAgent->emulationOverrides() : Inspector::EmulationOverrides { };
}

void WebPageInspectorController::setShowPaintRects(bool show)
{
    if (m_pageAgent)
        std::ignore = m_pageAgent->setShowPaintRects(show);
}

void WebPageInspectorController::setShowRulers(bool showRulers)
{
    if (m_showRulers == showRulers)
        return;

    m_showRulers = showRulers;
    Ref inspectedPage { m_inspectedPage };
    protect(inspectedPage->legacyMainFrameProcess())->send(Messages::WebPage::SetInspectorShowRulers(showRulers), inspectedPage->webPageIDInMainFrameProcess());

#if PLATFORM(MAC)
    if (!m_frameHighlights.isEmpty())
        frameHighlightsDidChange();
#endif
}

void WebPageInspectorController::timelineRecordingChanged(bool active)
{
    m_isTimelineRecording = active;

    // A screenshot that is still being taken belongs to a recording that has ended.
    finishTimelineScreenshot();
}

// The page target asks for this when it cannot paint every frame itself. WebPageProxy::takeSnapshot() draws the
// frames of every process (remote snapshotting), and only the UI process receives the image. So the record goes
// to the frontend from here, on behalf of the page target, with the time that the page target sent.
void WebPageInspectorController::takeTimelineScreenshot(const WebCore::IntRect& requestedRect, double timestamp, CompletionHandler<void()>&& completionHandler)
{
    // The page target asks only while it records, and waits for each screenshot before it asks for the next one.
    // Do not let a WebContent process start more.
    if (m_timelineScreenshotCompletionHandler || !m_isTimelineRecording || !hasFrontends()) {
        completionHandler();
        return;
    }

#if PLATFORM(COCOA)
    Ref inspectedPage = m_inspectedPage;

    // The rect is in the main frame's content coordinates. Do not let it be larger than what the view can show,
    // which is more than the view's size only when the page or the view is scaled down.
    double contentScale = inspectedPage->pageScaleFactor() * inspectedPage->viewScaleFactor();
    contentScale = contentScale > 0 ? std::clamp(contentScale, 0.1, 1.0) : 1;
    auto rect = requestedRect;
    rect.setSize(rect.size().shrunkTo(expandedIntSize(WebCore::FloatSize { inspectedPage->viewSize() }.scaled(1 / contentScale))));

    m_timelineScreenshotCompletionHandler = WTF::move(completionHandler);
    auto screenshotID = ++m_timelineScreenshotID;

    // A process that hosts a frame may never finish its part. Give up after a while, so that later screenshots still happen.
    RunLoop::mainSingleton().dispatchAfter(3_s, [weakPage = WeakPtr { inspectedPage }, screenshotID] {
        if (RefPtr page = weakPage; page && page->inspectorController().m_timelineScreenshotID == screenshotID)
            page->inspectorController().finishTimelineScreenshot();
    });

    inspectedPage->takeSnapshot(rect, { }, { }, [weakPage = WeakPtr { inspectedPage }, screenshotID, timestamp](CGImageRef image) {
        RefPtr page = weakPage;
        if (!page)
            return;

        // Ignore a screenshot that timed out, or whose recording has ended.
        auto& controller = page->inspectorController();
        if (controller.m_timelineScreenshotID != screenshotID || !controller.m_timelineScreenshotCompletionHandler)
            return;

        if (image)
            controller.sendTimelineScreenshotRecord(timestamp, WebCore::encodeDataURL(image, "image/png"_s));
        controller.finishTimelineScreenshot();
    });
#else
    // The page target asks for screenshots only on Cocoa platforms.
    ASSERT_NOT_REACHED();
    UNUSED_PARAM(requestedRect);
    UNUSED_PARAM(timestamp);
    completionHandler();
#endif
}

void WebPageInspectorController::finishTimelineScreenshot()
{
    if (auto completionHandler = std::exchange(m_timelineScreenshotCompletionHandler, { }))
        completionHandler();
}

void WebPageInspectorController::sendTimelineScreenshotRecord(double timestamp, const String& imageData)
{
    // pageClosed() discards the target agent.
    if (!m_targetAgent || !hasFrontends())
        return;

    // The same record as the page target sends for its own screenshots (see TimelineRecordFactory::createScreenshotData()).
    auto data = JSON::Object::create();
    data->setString("imageData"_s, imageData.impl());

    auto record = JSON::Object::create();
    record->setString("type"_s, Inspector::Protocol::Helpers::getEnumConstantValue(Inspector::Protocol::Timeline::EventType::Screenshot));
    record->setDouble("startTime"_s, timestamp);
    record->setObject("data"_s, WTF::move(data));

    auto params = JSON::Object::create();
    params->setObject("record"_s, WTF::move(record));

    auto message = JSON::Object::create();
    message->setString("method"_s, "Timeline.eventRecorded"_s);
    message->setObject("params"_s, WTF::move(params));

    // Resolve the page target now: the main frame may have moved to another process since the page target asked.
    // Under Site Isolation all page and frame targets share one clock, so the time still fits.
    sendMessageToInspectorFrontend(PageInspectorTarget::toTargetID(protect(m_inspectedPage)->webPageIDInMainFrameProcess()), message->toJSONString().impl());
}

#if PLATFORM(COCOA)
// The same limit as the console agent's on the messages it keeps.
static constexpr size_t maximumConsoleScreenshotsPerProcess = 100;

// Encoding a large image takes long enough to stall the UI process.
static WorkQueue& consoleScreenshotEncodingQueue()
{
    static NeverDestroyed<Ref<WorkQueue>> queue = WorkQueue::create("com.apple.WebKit.InspectorConsoleScreenshot"_s);
    return queue.get();
}

void WebPageInspectorController::addConsoleScreenshot(WebCore::FrameIdentifier frameID, WebCore::ProcessIdentifier processID, const String& identifier)
{
    auto& screenshots = m_consoleScreenshots.add(processID, Vector<ConsoleScreenshot> { }).iterator->value;
    if (screenshots.size() >= maximumConsoleScreenshotsPerProcess)
        screenshots.removeAt(0);
    screenshots.append({ FrameInspectorTarget::toTargetID(frameID, processID), identifier, std::nullopt });
}

// A frame's console asks for this when its process cannot paint every frame of the page. WebPageProxy::takeSnapshot() draws
// the frames of every process (remote snapshotting), and only the UI process receives the image. So the image goes to the
// frontend from here, on behalf of the frame target, and the frontend adds it to the message with the same identifier.
void WebPageInspectorController::takeConsoleScreenshot(WebCore::FrameIdentifier frameID, WebCore::ProcessIdentifier processID, String&& identifier, std::optional<WebCore::IntRect>&& rect)
{
    addConsoleScreenshot(frameID, processID, identifier);

    Ref inspectedPage = m_inspectedPage;

    // Without a rect, take the main frame's viewport.
    WebCore::IntRect snapshotRect;
    WebCore::IntSize bitmapSize; // Empty for the size of the rect at the device scale factor.
    SnapshotOptions options;
    if (rect) {
        if (rect->isEmpty()) {
            didTakeConsoleScreenshot(processID, identifier, { });
            return;
        }
        snapshotRect = *rect;

        // Scale a large rect down, so page script cannot make the GPU or UI process allocate an unbounded image.
        float deviceScaleFactor = inspectedPage->deviceScaleFactor();
        WebCore::FloatSize scale { deviceScaleFactor, deviceScaleFactor };
        if (WebCore::ImageBuffer::sizeNeedsClamping(WebCore::FloatSize { rect->size() }, scale))
            bitmapSize = WebCore::expandedIntSize(WebCore::FloatSize { rect->size() }.scaled(scale.width(), scale.height()));
    } else
        options.add(SnapshotOption::VisibleContentRect);

    inspectedPage->takeSnapshot(snapshotRect, bitmapSize, options, [weakPage = WeakPtr { inspectedPage }, processID, identifier = WTF::move(identifier)](CGImageRef image) {
        if (RefPtr page = weakPage)
            page->inspectorController().encodeConsoleScreenshot(processID, identifier, RetainPtr<CGImageRef> { image });
    });
}

#if ENABLE(GPU_PROCESS)
// The frame's process recorded the node, with placeholders for the frames of other processes. The GPU process draws
// those in, so only the UI process receives the image.
void WebPageInspectorController::takeConsoleScreenshotOfNode(WebCore::FrameIdentifier frameID, WebCore::ProcessIdentifier processID, String&& identifier, WebCore::FrameIdentifier rootFrameID, RemoteSnapshotIdentifier snapshotIdentifier)
{
    addConsoleScreenshot(frameID, processID, identifier);

    RefPtr gpuProcess = GPUProcessProxy::singletonIfCreated();
    if (!gpuProcess) {
        didTakeConsoleScreenshot(processID, identifier, { });
        return;
    }

    Ref inspectedPage = m_inspectedPage;
    gpuProcess->sinkCompletedSnapshotToBitmap(snapshotIdentifier, rootFrameID, [weakPage = WeakPtr { inspectedPage }, processID, identifier = WTF::move(identifier)](std::optional<WebCore::ShareableBitmap::Handle>&& handle) {
        RefPtr page = weakPage;
        if (!page)
            return;

        RetainPtr<CGImageRef> image;
        if (handle) {
            if (RefPtr bitmap = WebCore::ShareableBitmap::create(WTF::move(*handle), WebCore::SharedMemory::Protection::ReadOnly))
                image = bitmap->createPlatformImage(WebCore::DontCopyBackingStore);
        }
        page->inspectorController().encodeConsoleScreenshot(processID, identifier, WTF::move(image));
    });
}
#endif

void WebPageInspectorController::encodeConsoleScreenshot(WebCore::ProcessIdentifier processID, const String& identifier, RetainPtr<CGImageRef>&& image)
{
    if (!image) {
        didTakeConsoleScreenshot(processID, identifier, { });
        return;
    }

    Ref inspectedPage = m_inspectedPage;
    protect(consoleScreenshotEncodingQueue())->dispatch([weakPage = WeakPtr { inspectedPage }, processID, identifier = identifier, image = WTF::move(image)] mutable {
        auto imageData = WebCore::encodeDataURL(image.get(), "image/png"_s);
        RunLoop::mainSingleton().dispatch([weakPage = WTF::move(weakPage), processID, identifier = WTF::move(identifier), imageData = WTF::move(imageData)] {
            if (RefPtr page = weakPage)
                page->inspectorController().didTakeConsoleScreenshot(processID, identifier, imageData);
        });
    });
}

void WebPageInspectorController::didTakeConsoleScreenshot(WebCore::ProcessIdentifier processID, const String& identifier, const String& imageData)
{
    auto iterator = m_consoleScreenshots.find(processID);
    if (iterator == m_consoleScreenshots.end())
        return;

    // The screenshot is gone if its message or frame target was discarded meanwhile.
    Borrow screenshots = iterator->value;
    auto index = screenshots->findIf([&](auto& screenshot) {
        return screenshot.identifier == identifier;
    });
    if (index == notFound)
        return;

    auto& screenshot = screenshots[index];
    screenshot.imageData = imageData;
    sendConsoleScreenshot(screenshot);
}

void WebPageInspectorController::sendConsoleScreenshot(const ConsoleScreenshot& screenshot)
{
    if (!screenshot.imageData || !hasFrontends())
        return;

    auto params = JSON::Object::create();
    params->setString("screenshotId"_s, screenshot.identifier.impl());
    if (!screenshot.imageData->isNull())
        params->setString("imageData"_s, screenshot.imageData->impl());

    auto message = JSON::Object::create();
    message->setString("method"_s, "Console.screenshotCaptured"_s);
    message->setObject("params"_s, WTF::move(params));

    sendMessageToInspectorFrontend(screenshot.targetID, message->toJSONString().impl());
}

void WebPageInspectorController::discardConsoleScreenshot(WebCore::ProcessIdentifier processID, const String& identifier)
{
    auto iterator = m_consoleScreenshots.find(processID);
    if (iterator == m_consoleScreenshots.end())
        return;

    iterator->value.removeFirstMatching([&](auto& screenshot) {
        return screenshot.identifier == identifier;
    });
}

// The console that keeps the messages goes away with its frame target.
void WebPageInspectorController::discardConsoleScreenshotsForTarget(const String& targetId)
{
    m_consoleScreenshots.removeIf([&](auto& entry) {
        entry.value.removeAllMatching([&](auto& screenshot) {
            return screenshot.targetID == targetId;
        });
        return entry.value.isEmpty();
    });
}
#endif

void WebPageInspectorController::pageTargetEmulatedMediaChanged(const String& media, WebCore::ProcessIdentifier relayingProcess)
{
    if (!m_pageAgent)
        return;

    m_pageAgent->pageTargetEmulatedMediaChanged(media, relayingProcess);
}

void WebPageInspectorController::setEnabledBrowserAgent(InspectorBrowserAgent* agent)
{
    if (m_enabledBrowserAgent == agent)
        return;

    m_enabledBrowserAgent = agent;

    Ref inspectedPage = m_inspectedPage.get();
    if (m_enabledBrowserAgent)
        inspectedPage->uiClient().didEnableInspectorBrowserDomain(inspectedPage);
    else
        inspectedPage->uiClient().didDisableInspectorBrowserDomain(inspectedPage);
}

void WebPageInspectorController::browserExtensionsEnabled(HashMap<String, String>&& extensionIDToName)
{
    if (CheckedPtr enabledBrowserAgent = m_enabledBrowserAgent)
        enabledBrowserAgent->extensionsEnabled(WTF::move(extensionIDToName));
}

void WebPageInspectorController::browserExtensionsDisabled(HashSet<String>&& extensionIDs)
{
    if (CheckedPtr enabledBrowserAgent = m_enabledBrowserAgent)
        enabledBrowserAgent->extensionsDisabled(WTF::move(extensionIDs));
}

#if PLATFORM(MAC)

void WebPageInspectorController::setFrameHighlight(WebCore::FrameIdentifier frameID, WebCore::ProcessIdentifier processID, WebCore::InspectorOverlayHighlight&& highlight)
{
    m_frameHighlights.set(frameID, FrameHighlight { processID, makeUniqueRef<WebCore::InspectorOverlayHighlight>(WTF::move(highlight)) });
    frameHighlightsDidChange();
}

void WebPageInspectorController::clearFrameHighlight(WebCore::FrameIdentifier frameID)
{
    if (m_frameHighlights.remove(frameID))
        frameHighlightsDidChange();
}

void WebPageInspectorController::clearFrameHighlightNotFromProcess(WebCore::FrameIdentifier frameID, WebCore::ProcessIdentifier processID)
{
    auto iterator { m_frameHighlights.find(frameID) };
    if (iterator == m_frameHighlights.end() || iterator->value.processID == processID)
        return;

    m_frameHighlights.remove(iterator);
    frameHighlightsDidChange();
}

void WebPageInspectorController::clearAllFrameHighlights()
{
    if (m_frameHighlights.isEmpty())
        return;

    m_frameHighlights.clear();
    frameHighlightsDidChange();
}

void WebPageInspectorController::frameHighlightsDidChange()
{
    if (RefPtr pageClient { m_inspectedPage->pageClient() })
        pageClient->frameInspectorHighlightsDidChange();

    updateMainFrameRulerBars();
}

// While this process draws ruler bars for a frame highlight, the main frame's process leaves its own out, so one
// set shows. That process learns only this, not where the highlighted nodes are.
void WebPageInspectorController::updateMainFrameRulerBars()
{
    bool suppressed = std::ranges::any_of(m_frameHighlights.values(), [&](auto& frameHighlight) {
        return WebCore::InspectorOverlay::frameHighlightShowsRulers(frameHighlight.highlight.get(), m_showRulers);
    });
    if (m_mainFrameRulerBarsSuppressed == suppressed)
        return;

    m_mainFrameRulerBarsSuppressed = suppressed;
    Ref inspectedPage { m_inspectedPage };
    protect(inspectedPage->legacyMainFrameProcess())->send(Messages::WebPage::SetInspectorRulerBarsSuppressed(suppressed), inspectedPage->webPageIDInMainFrameProcess());
}

Vector<std::reference_wrapper<const WebCore::InspectorOverlayHighlight>> WebPageInspectorController::frameHighlightsForDrawing() const
{
    Vector<std::reference_wrapper<const WebCore::InspectorOverlayHighlight>> highlights;
    highlights.reserveInitialCapacity(m_frameHighlights.size());
    for (auto& frameHighlight : m_frameHighlights.values())
        highlights.append(std::cref(frameHighlight.highlight.get()));
    return highlights;
}

WebCore::InspectorOverlay::PageGeometry WebPageInspectorController::frameHighlightPageGeometry() const
{
    Ref inspectedPage { m_inspectedPage };
    RefPtr scrollingCoordinator { inspectedPage->scrollingCoordinatorProxy() };
    if (!scrollingCoordinator)
        return { };

    // The main frame's process reports this size, and the rulers draw ticks across it, so keep it within the view.
    auto viewportSize { scrollingCoordinator->sizeForVisibleContent().shrunkTo(inspectedPage->viewSize()) };
    auto obscuredContentInsets { scrollingCoordinator->obscuredContentInsets() };
    auto scrollPosition { scrollingCoordinator->currentMainFrameScrollPosition() };
    float pageScaleFactor { static_cast<float>(inspectedPage->pageScaleFactor()) };

    // Uses visibleDocumentRect() as ScrollingTreeFrameScrollingNode::layoutViewportForScrollPosition() does, but on the unobscured rect.
    WebCore::FloatRect unobscuredContentRect { scrollPosition, viewportSize };
    unobscuredContentRect.contract(obscuredContentInsets.left() + obscuredContentInsets.right(), obscuredContentInsets.top() + obscuredContentInsets.bottom());
    auto visualViewportRect { WebCore::LocalFrameView::visibleDocumentRect(unobscuredContentRect, scrollingCoordinator->headerHeight(), scrollingCoordinator->footerHeight(), scrollingCoordinator->totalContentsSize(), pageScaleFactor) };

    return {
        viewportSize,
        obscuredContentInsets,
        roundedIntPoint(scrollPosition),
        visualViewportRect.size(),
        pageScaleFactor,
        static_cast<float>(inspectedPage->pageZoomFactor()),
        protect(inspectedPage->preferences())->sansSerifFontFamily(),
    };
}

#endif // PLATFORM(MAC)

// Unlike closing the inspector, this leaves the page target and other frame targets connected.
void WebPageInspectorController::disconnectFrameTargetForTesting(WebCore::FrameIdentifier frameID)
{
    RefPtr frame = WebFrameProxy::webFrame(frameID);
    if (!frame)
        return;

    if (CheckedPtr target = m_targets.get(getTargetID(*frame)))
        target->disconnect();
}

} // namespace WebKit
