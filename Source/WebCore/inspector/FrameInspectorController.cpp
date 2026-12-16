/*
 * Copyright (C) 2025 Apple Inc. All rights reserved.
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
#include "FrameInspectorController.h"

#include "CommonVM.h"
#include "DOMWindow.h"
#include "DocumentPage.h"
#include "FrameAnimationAgent.h"
#include "FrameCSSAgent.h"
#include "FrameCanvasAgent.h"
#include "FrameConsoleAgent.h"
#include "FrameDOMAgent.h"
#include "FrameDOMDebuggerAgent.h"
#include "FrameDOMStorageAgent.h"
#include "FrameDebugger.h"
#include "FrameDebuggerAgent.h"
#include "FrameHeapAgent.h"
#include "FrameIndexedDBAgent.h"
#include "FrameInlines.h"
#include "FrameLayerTreeAgent.h"
#include "FrameRuntimeAgent.h"
#include "FrameTimelineAgent.h"
#include "FrameWorkerAgent.h"
#include "InspectorBackendClient.h"
#include "InspectorCPUProfilerAgent.h"
#include "InspectorInstrumentation.h"
#include "InspectorMemoryAgent.h"
#include "InspectorWebAgentBase.h"
#include "InstrumentingAgents.h"
#include "JSDOMBindingSecurity.h"
#include "JSDOMWindow.h"
#include "JSDOMWindowBase.h"
#include "JSExecState.h"
#include "JSWindowProxy.h"
#include "LocalFrame.h"
#include "LocalFrameInlines.h"
#include "Node.h"
#include "NodeDocument.h"
#include "PageInspectorController.h"
#include "Settings.h"
#include "WebInjectedScriptHost.h"
#include "WebInjectedScriptManager.h"
#include <JavaScriptCore/Debugger.h>
#include <JavaScriptCore/InspectorAgent.h>
#include <JavaScriptCore/InspectorAgentBase.h>
#include <JavaScriptCore/InspectorBackendDispatcher.h>
#include <JavaScriptCore/InspectorFrontendRouter.h>
#include <JavaScriptCore/InspectorScriptProfilerAgent.h>
#include <JavaScriptCore/JSLock.h>
#include <JavaScriptCore/Strong.h>
#include <wtf/CheckedPtr.h>
#include <wtf/Stopwatch.h>
#include <wtf/TZoneMallocInlines.h>

namespace WebCore {

using namespace JSC;
using namespace Inspector;

WTF_MAKE_TZONE_ALLOCATED_IMPL(FrameInspectorController);

FrameInspectorController::FrameInspectorController(LocalFrame& frame, PageInspectorController& parentPageController)
    : m_frame(frame)
    , m_instrumentingAgents(InstrumentingAgents::create(*this, parentPageController.instrumentingAgents()))
    , m_injectedScriptManager(WebInjectedScriptManager::create(*this, WebInjectedScriptHost::create(), m_instrumentingAgents.get(), &parentPageController.injectedScriptManager().inspectedObjectSlot()))
    , m_frontendRouter(FrontendRouter::create())
    , m_backendDispatcher(BackendDispatcher::create(m_frontendRouter.copyRef(), &parentPageController.backendDispatcher()))
    , m_overlay(makeUniqueRefWithoutRefCountedCheck<InspectorOverlay>(*this))
    , m_executionStopwatch(Stopwatch::create())
{
    if (frame.settings().siteIsolationEnabled())
        siteIsolationFirstEnabled();
}

FrameInspectorController::~FrameInspectorController()
{
    m_instrumentingAgents->reset();
}

void FrameInspectorController::ref() const
{
    m_frame->ref();
}

void FrameInspectorController::deref() const
{
    m_frame->deref();
}

Page* FrameInspectorController::overlayOwnerPage() const
{
    return m_frame->page();
}

LocalFrame* FrameInspectorController::overlayOwnerFrame() const
{
    return m_frame.ptr();
}

InspectorBackendClient* FrameInspectorController::overlayOwnerBackendClient() const
{
    // Not cached: inspectedPageDestroyed() destroys the client before frames detach.
    Page* page = m_frame->page();
    return page ? page->inspectorController().inspectorBackendClient() : nullptr;
}

Vector<size_t> FrameInspectorController::overlayOwnerFlexLineStarts(const RenderObject& renderer) const
{
    // Deliberately does not create the DOM agent: with no agent there is nothing cached to report.
    CheckedPtr domAgent = m_domAgent;
    if (!domAgent)
        return { };
    return domAgent->flexibleBoxRendererCachedItemsAtStartOfLine(renderer);
}

void FrameInspectorController::drawHighlight(GraphicsContext& context) const
{
    m_overlay->paint(context);
}

void FrameInspectorController::getHighlight(InspectorOverlay::Highlight& highlight, InspectorOverlay::CoordinateSystem coordinateSystem) const
{
    m_overlay->getHighlight(highlight, coordinateSystem);
}

bool FrameInspectorController::hasOverlayContentToDraw() const
{
    return m_overlay->shouldShowOverlay();
}

FrameAgentContext FrameInspectorController::frameAgentContext()
{
    AgentContext baseContext = {
        *this,
        m_injectedScriptManager.get(),
        m_frontendRouter.get(),
        m_backendDispatcher
    };
    WebAgentContext webContext = {
        baseContext,
        m_instrumentingAgents.get()
    };
    return {
        webContext,
        m_frame
    };
}

// For the main frame, the siteIsolationEnabled setting is loaded separately after the creation of the LocalFrame
// and thus this controller.
void FrameInspectorController::siteIsolationFirstEnabled()
{
    m_instrumentingAgents->siteIsolationFirstEnabled();
    createConsoleAgent();
    m_executionStopwatch->startAtMonotonicEpoch();
    m_executionStopwatchIsShared = true;
}

void FrameInspectorController::createConsoleAgent()
{
    if (m_didCreateConsoleAgent)
        return;

    auto context = frameAgentContext();
    UniqueRef consoleAgent = makeUniqueRef<FrameConsoleAgent>(context);
    m_instrumentingAgents->setWebConsoleAgent(protect(consoleAgent).ptr());
    m_agents.append(WTF::move(consoleAgent));
    m_didCreateConsoleAgent = true;
}

void FrameInspectorController::createLazyAgents()
{
    if (m_didCreateLazyAgents)
        return;

    m_didCreateLazyAgents = true;

    Ref frame = m_frame;
    if (!frame->settings().siteIsolationEnabled())
        return;

    // Create debugger before agents that depend on it.
    lazyInitialize(m_debugger, makeUnique<FrameDebugger>(frame.get()));

    auto context = frameAgentContext();

    auto inspectorAgent = makeUniqueRef<InspectorAgent>(context);
    m_instrumentingAgents->setPersistentInspectorAgent(protect(inspectorAgent).ptr());
    m_agents.append(WTF::move(inspectorAgent));

    auto debuggerAgent = makeUniqueRef<FrameDebuggerAgent>(context);
    CheckedPtr debuggerAgentPtr = debuggerAgent.ptr();
    m_agents.append(WTF::move(debuggerAgent));

    auto domAgent = makeUniqueRef<FrameDOMAgent>(context, m_overlay.get());
    m_domAgent = domAgent.ptr();
    m_agents.append(WTF::move(domAgent));

    m_agents.append(makeUniqueRef<FrameDOMDebuggerAgent>(context, debuggerAgentPtr));
    m_agents.append(makeUniqueRef<FrameDOMStorageAgent>(context));
    m_agents.append(makeUniqueRef<FrameIndexedDBAgent>(context));
    m_agents.append(makeUniqueRef<FrameRuntimeAgent>(context));
    m_agents.append(makeUniqueRef<FrameCSSAgent>(context));
    m_agents.append(makeUniqueRef<FrameCanvasAgent>(context));
    m_agents.append(makeUniqueRef<FrameHeapAgent>(context));
    m_agents.append(makeUniqueRef<FrameLayerTreeAgent>(context));

    auto scriptProfilerAgent = makeUniqueRef<InspectorScriptProfilerAgent>(context);
    m_instrumentingAgents->setPersistentScriptProfilerAgent(protect(scriptProfilerAgent).ptr());
    m_agents.append(WTF::move(scriptProfilerAgent));

    m_agents.append(makeUniqueRef<FrameTimelineAgent>(context));
    m_agents.append(makeUniqueRef<FrameAnimationAgent>(context));
    m_agents.append(makeUniqueRef<FrameWorkerAgent>(context));

#if ENABLE(RESOURCE_USAGE)
    m_agents.append(makeUniqueRef<InspectorCPUProfilerAgent>(context));
    m_agents.append(makeUniqueRef<InspectorMemoryAgent>(context));
#endif
}

void FrameInspectorController::connectFrontend(Inspector::FrontendChannel& frontendChannel, bool isAutomaticInspection, bool immediatelyPause)
{
    UNUSED_PARAM(isAutomaticInspection);
    UNUSED_PARAM(immediatelyPause);

    if (auto* page = m_frame->page())
        page->settings().setDeveloperExtrasEnabled(true);

    bool connectedFirstFrontend = !m_frontendRouter->hasFrontends();

    createLazyAgents();
    m_frontendRouter->connectFrontend(frontendChannel);
    InspectorInstrumentation::frontendCreated();

    if (connectedFirstFrontend) {
        InspectorInstrumentation::registerInstrumentingAgents(m_instrumentingAgents.get());
        m_injectedScriptManager->addClient();
        m_agents.didCreateFrontendAndBackend();
    }

    // The node may belong to a document the frame has since navigated away from.
    if (RefPtr node = std::exchange(m_pendingNodeToInspect, nullptr); node && m_domAgent && &node->document() == m_frame->document())
        CheckedRef { *m_domAgent }->inspect(*node);
}

bool FrameInspectorController::hasRemoteFrontend() const
{
    return m_frontendRouter->hasRemoteFrontend();
}

void FrameInspectorController::inspect(Node& node)
{
    if (m_frontendRouter->hasFrontends() && m_domAgent) {
        CheckedRef { *m_domAgent }->inspect(node);
        return;
    }

    m_pendingNodeToInspect = WeakPtr<Node, WeakPtrImplWithEventTargetData> { node };
}

RefPtr<Node> FrameInspectorController::nodeForId(int nodeId) const
{
    CheckedPtr domAgent = m_domAgent;
    return domAgent ? domAgent->nodeForId(nodeId) : nullptr;
}

void FrameInspectorController::disconnectFrontend(Inspector::FrontendChannel& frontendChannel)
{
    m_frontendRouter->disconnectFrontend(frontendChannel);
    InspectorInstrumentation::frontendDeleted();

    bool disconnectedLastFrontend = !m_frontendRouter->hasFrontends();
    if (disconnectedLastFrontend) {
        m_pendingNodeToInspect = nullptr;
        m_agents.willDestroyFrontendAndBackend(DisconnectReason::InspectorDestroyed);

        // As InspectorDOMAgent does for the page; FrameDOMAgent cannot, see its willDestroyFrontendAndBackend().
        m_overlay->hideHighlight();
        m_overlay->clearAllGridOverlays();
        m_overlay->clearAllFlexOverlays();

        m_injectedScriptManager->removeClient();
        InspectorInstrumentation::unregisterInstrumentingAgents(m_instrumentingAgents.get());
    }
}

void FrameInspectorController::inspectedFrameDestroyed(LocalFrame& frame)
{
    m_pendingNodeToInspect = nullptr;

    // Runs even without frontends: the page-level backend can have proxies registered on our InstrumentingAgents.
    if (auto* client = overlayOwnerBackendClient())
        client->inspectedFrameDestroyed(frame);

    if (!m_frontendRouter->hasFrontends())
        return;

    for (unsigned i = 0; i < m_frontendRouter->frontendCount(); ++i)
        InspectorInstrumentation::frontendDeleted();

    InspectorInstrumentation::unregisterInstrumentingAgents(m_instrumentingAgents.get());
    m_agents.willDestroyFrontendAndBackend(DisconnectReason::InspectedTargetDestroyed);

    m_injectedScriptManager->removeClient();
    m_frontendRouter->disconnectAllFrontends();

    m_agents.discardValues();
}

void FrameInspectorController::dispatchMessageFromFrontend(const String& message)
{
    m_backendDispatcher->dispatch(message);
}

bool FrameInspectorController::hasFrontends() const
{
    return m_frontendRouter->hasFrontends();
}

bool FrameInspectorController::developerExtrasEnabled() const
{
    auto* page = m_frame->page();
    return page && page->settings().developerExtrasEnabled();
}

bool FrameInspectorController::canAccessInspectedScriptState(JSC::JSGlobalObject* lexicalGlobalObject) const
{
    JSLockHolder lock(lexicalGlobalObject);

    auto* inspectedWindow = dynamicDowncast<JSDOMWindow>(lexicalGlobalObject);
    if (!inspectedWindow)
        return false;

    Ref protectedWindow { inspectedWindow->wrapped() };
    return BindingSecurity::shouldAllowAccessToDOMWindow(lexicalGlobalObject, protectedWindow.get(), DoNotReportSecurityError);
}

InspectorFunctionCallHandler FrameInspectorController::functionCallHandler() const
{
    return WebCore::functionCallHandlerFromAnyThread;
}

InspectorEvaluateHandler FrameInspectorController::evaluateHandler() const
{
    return WebCore::evaluateHandlerFromAnyThread;
}

void FrameInspectorController::frontendInitialized()
{
}

Stopwatch& FrameInspectorController::executionStopwatch() const
{
    return m_executionStopwatch;
}

JSC::Debugger* FrameInspectorController::debugger()
{
    return m_debugger.get();
}

bool FrameInspectorController::coversGlobalObject(JSC::JSGlobalObject& globalObject) const
{
    // A DOMWindow loses its frame when its document is detached, but its window proxy stays with the frame, so this
    // also covers documents that the frame navigated away from, in every world. It is based on ownership rather than
    // on the frame's debugger, which is detached while nothing observes it.
    auto* window = dynamicDowncast<JSDOMWindowBase>(globalObject);
    return window && protect(window->proxy().wrapped())->frame() == m_frame.ptr();
}

JSC::Debugger* FrameInspectorController::attachedDebugger() const
{
    if (m_debugger && m_debugger->isAttachedToFrame())
        return m_debugger.get();
    return nullptr;
}

JSC::VM& FrameInspectorController::vm()
{
    return commonVM();
}

} // namespace WebCore
