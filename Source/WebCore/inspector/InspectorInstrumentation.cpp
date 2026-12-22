/*
* Copyright (C) 2011 Google Inc. All rights reserved.
* Copyright (C) 2014-2017 Apple Inc. All rights reserved.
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
#include "InspectorInstrumentation.h"

#include "CSSStyleSheet.h"
#include "CachedResource.h"
#include "ComputedEffectTiming.h"
#include "ContextDestructionObserverInlines.h"
#include "DOMWrapperWorld.h"
#include "Document.h"
#include "DocumentLoader.h"
#include "Event.h"
#include "EventTargetInlines.h"
#include "FrameCSSAgent.h"
#include "FrameCanvasAgent.h"
#include "FrameDOMAgent.h"
#include "FrameDOMDebuggerAgent.h"
#include "FrameDOMStorageAgent.h"
#include "FrameDebuggerAgent.h"
#include "FrameInspectorController.h"
#include "FrameLayerTreeAgent.h"
#include "FrameRuntimeAgent.h"
#include "FrameTimelineAgent.h"
#include "GPUCanvasContext.h"
#include "HTMLFrameOwnerElement.h"
#include "HitTestResult.h"
#include "InspectorAnimationAgent.h"
#include "InspectorCSSAgent.h"
#include "InspectorCanvasAgent.h"
#include "InspectorDOMAgent.h"
#include "InspectorDOMDebuggerAgent.h"
#include "InspectorDOMStorageAgent.h"
#include "InspectorLayerTreeAgent.h"
#include "InspectorMemoryAgent.h"
#include "InspectorNetworkAgent.h"
#include "InspectorPageAgent.h"
#include "InspectorTimelineAgent.h"
#include "InspectorWorkerAgent.h"
#include "InstrumentingAgents.h"
#include "KeyframeEffect.h"
#include "LargestContentfulPaint.h"
#include "LoaderStrategy.h"
#include "LocalDOMWindow.h"
#include "LocalFrame.h"
#include "NetworkAgentInstrumentation.h"
#include "Page.h"
#include "PageAgentInstrumentation.h"
#include "PageCanvasAgent.h"
#include "PageDOMDebuggerAgent.h"
#include "PageDebuggerAgent.h"
#include "PageHeapAgent.h"
#include "PageInspectorController.h"
#include "PageRuntimeAgent.h"
#include "PageTimelineAgent.h"
#include "PlatformStrategies.h"
#include "RemoteFrameClient.h"
#include "RenderObjectInlines.h"
#include "RenderObjectNode.h"
#include "RenderView.h"
#include "ScriptController.h"
#include "ScriptExecutionContext.h"
#include "SecurityOrigin.h"
#include "ServiceWorkerGlobalScope.h"
#include "Settings.h"
#include "WebAnimation.h"
#include "WebConsoleAgent.h"
#include "WebDebuggerAgent.h"
#include "WebGLRenderingContextBase.h"
#include "WebInjectedScriptManager.h"
#include "WebSocketFrame.h"
#include "WorkerInspectorController.h"
#include "WorkerOrWorkletGlobalScope.h"
#include <JavaScriptCore/ConsoleMessage.h>
#include <JavaScriptCore/ConsoleTypes.h>
#include <JavaScriptCore/IdentifiersFactory.h>
#include <JavaScriptCore/InspectorDebuggerAgent.h>
#include <JavaScriptCore/ScriptArguments.h>
#include <JavaScriptCore/ScriptCallStack.h>
#include <wtf/NeverDestroyed.h>
#include <wtf/StdLibExtras.h>

namespace WebCore {

using namespace Inspector;

NODELETE static HashSet<InstrumentingAgents*>& instrumentingAgentsSet()
{
    static NeverDestroyed<HashSet<InstrumentingAgents*>> set;
    return set;
}

void InspectorInstrumentation::firstFrontendCreated()
{
    platformStrategies()->loaderStrategy()->setCaptureExtraNetworkLoadMetricsEnabled(true);
}

void InspectorInstrumentation::lastFrontendDeleted()
{
    platformStrategies()->loaderStrategy()->setCaptureExtraNetworkLoadMetricsEnabled(false);
}

static void evaluatePageProxyBootstrapScript(InstrumentingAgents& instrumentingAgents, LocalFrame& frame, DOMWrapperWorld& world)
{
    String bootstrapScript;
    if (CheckedPtr pageProxy = instrumentingAgents.enabledPageProxy())
        bootstrapScript = pageProxy->bootstrapScriptToEvaluate(world);

    // Evaluate only after the CheckedPtr is gone: the script can detach the frame (e.g. `frameElement.remove()`), which destroys its per-frame page proxy.
    if (!bootstrapScript.isEmpty())
        InspectorPageAgent::evaluateBootstrapScript(frame, bootstrapScript);
}

void InspectorInstrumentation::didClearWindowObjectInWorldImpl(InstrumentingAgents& instrumentingAgents, LocalFrame& frame, DOMWrapperWorld& world)
{
    // NOTE: Under site isolation, PageDebuggerAgent and FrameDebuggerAgent cannot both be enabled for
    // the same frame. Cross-origin frames run in a separate process where PageInspectorController never
    // connects, so enabledPageDebuggerAgent() returns null. Same-site frames stay in the main frame's
    // process and use PageDebuggerAgent — FrameDebuggerAgent is only created when site isolation is
    // enabled, which guarantees cross-origin frames are in their own process.
    if (CheckedPtr pageDebuggerAgent = instrumentingAgents.enabledPageDebuggerAgent())
        pageDebuggerAgent->didClearWindowObjectInWorld(frame, world);

    if (CheckedPtr frameRuntimeAgent = frame.inspectorController().instrumentingAgents().enabledFrameRuntimeAgent()) {
        if (CheckedPtr frameDebuggerAgent = frame.inspectorController().instrumentingAgents().enabledFrameDebuggerAgent())
            frameDebuggerAgent->didClearWindowObjectInWorld(world);
        frameRuntimeAgent->didClearWindowObjectInWorld(world);
        if (CheckedPtr pageAgent = instrumentingAgents.enabledPageAgent())
            pageAgent->didClearWindowObjectInWorld(frame, world);
        evaluatePageProxyBootstrapScript(instrumentingAgents, frame, world);
        return;
    }

    if (CheckedPtr pageRuntimeAgent = instrumentingAgents.enabledPageRuntimeAgent())
        pageRuntimeAgent->didClearWindowObjectInWorld(frame, world);

    if (CheckedPtr pageAgent = instrumentingAgents.enabledPageAgent())
        pageAgent->didClearWindowObjectInWorld(frame, world);

    evaluatePageProxyBootstrapScript(instrumentingAgents, frame, world);
}

void InspectorInstrumentation::willDestroyJSWindowProxyImpl(InstrumentingAgents& instrumentingAgents, LocalFrame& frame, JSC::JSGlobalObject& globalObject)
{
    if (CheckedPtr frameRuntimeAgent = frame.inspectorController().instrumentingAgents().enabledFrameRuntimeAgent())
        frameRuntimeAgent->willDestroyJSWindowProxy(globalObject);
    else
        Ref { frame.inspectorController().injectedScriptManager() }->discardInjectedScriptFor(globalObject);

    if (CheckedPtr pageRuntimeAgent = instrumentingAgents.enabledPageRuntimeAgent())
        pageRuntimeAgent->willDestroyJSWindowProxy(globalObject);
    else if (RefPtr page = frame.page())
        Ref { page->inspectorController().injectedScriptManager() }->discardInjectedScriptFor(globalObject);
}

bool InspectorInstrumentation::isDebuggerPausedImpl(InstrumentingAgents& instrumentingAgents)
{
    if (auto* webDebuggerAgent = instrumentingAgents.enabledWebDebuggerAgent())
        return webDebuggerAgent->isPaused();
    return false;
}

int InspectorInstrumentation::identifierForNodeImpl(InstrumentingAgents& instrumentingAgents, Node& node)
{
    if (CheckedPtr domAgent = instrumentingAgents.persistentDOMAgent())
        return domAgent->identifierForNode(node);
    return 0;
}

void InspectorInstrumentation::addEventListenersToNodeImpl(InstrumentingAgents& instrumentingAgents, Node& node)
{
    if (CheckedPtr domAgent = instrumentingAgents.persistentDOMAgent())
        domAgent->addEventListenersToNode(node);
    if (RefPtr frame = node.document().frame()) {
        if (CheckedPtr frameDOMAgent = frame->inspectorController().instrumentingAgents().persistentFrameDOMAgent())
            frameDOMAgent->addEventListenersToNode(node);
    }
}

void InspectorInstrumentation::willInsertDOMNodeImpl(InstrumentingAgents& instrumentingAgents, Node& parent)
{
    if (CheckedPtr pageDOMDebuggerAgent = instrumentingAgents.enabledPageDOMDebuggerAgent())
        pageDOMDebuggerAgent->willInsertDOMNode(parent);
    if (RefPtr frame = parent.document().frame()) {
        if (CheckedPtr frameDOMDebuggerAgent = frame->inspectorController().instrumentingAgents().enabledFrameDOMDebuggerAgent())
            frameDOMDebuggerAgent->willInsertDOMNode(parent);
    }
}

void InspectorInstrumentation::didInsertDOMNodeImpl(InstrumentingAgents& instrumentingAgents, Node& node)
{
    if (RefPtr frame = node.document().frame()) {
        if (CheckedPtr frameDOMAgent = frame->inspectorController().instrumentingAgents().persistentFrameDOMAgent())
            frameDOMAgent->didInsertDOMNode(node);
        if (CheckedPtr frameCSSAgent = frame->inspectorController().instrumentingAgents().enabledFrameCSSAgent())
            frameCSSAgent->didInsertDOMNode(node);
    }
    if (CheckedPtr domAgent = instrumentingAgents.persistentDOMAgent())
        domAgent->didInsertDOMNode(node);
    if (CheckedPtr cssAgent = instrumentingAgents.enabledCSSAgent())
        cssAgent->didInsertDOMNode(node);
}

void InspectorInstrumentation::willRemoveDOMNodeImpl(InstrumentingAgents& instrumentingAgents, Node& node)
{
    if (CheckedPtr pageDOMDebuggerAgent = instrumentingAgents.enabledPageDOMDebuggerAgent())
        pageDOMDebuggerAgent->willRemoveDOMNode(node);
    if (RefPtr frame = node.document().frame()) {
        if (CheckedPtr frameDOMDebuggerAgent = frame->inspectorController().instrumentingAgents().enabledFrameDOMDebuggerAgent())
            frameDOMDebuggerAgent->willRemoveDOMNode(node);
    }
}

void InspectorInstrumentation::didRemoveDOMNodeImpl(InstrumentingAgents& instrumentingAgents, Node& node)
{
    if (RefPtr frame = node.document().frame()) {
        if (CheckedPtr frameDOMDebuggerAgent = frame->inspectorController().instrumentingAgents().enabledFrameDOMDebuggerAgent())
            frameDOMDebuggerAgent->didRemoveDOMNode(node);
        if (CheckedPtr frameDOMAgent = frame->inspectorController().instrumentingAgents().persistentFrameDOMAgent())
            frameDOMAgent->didRemoveDOMNode(node);
        if (CheckedPtr frameCSSAgent = frame->inspectorController().instrumentingAgents().enabledFrameCSSAgent())
            frameCSSAgent->didRemoveDOMNode(node);
    }
    if (CheckedPtr pageDOMDebuggerAgent = instrumentingAgents.enabledPageDOMDebuggerAgent())
        pageDOMDebuggerAgent->didRemoveDOMNode(node);
    if (CheckedPtr domAgent = instrumentingAgents.persistentDOMAgent())
        domAgent->didRemoveDOMNode(node);
    if (CheckedPtr cssAgent = instrumentingAgents.enabledCSSAgent())
        cssAgent->didRemoveDOMNode(node);
}

void InspectorInstrumentation::willDestroyDOMNodeImpl(InstrumentingAgents& instrumentingAgents, Node& node)
{
    if (RefPtr frame = node.document().frame()) {
        if (CheckedPtr frameDOMAgent = frame->inspectorController().instrumentingAgents().persistentFrameDOMAgent())
            frameDOMAgent->willDestroyDOMNode(node);
        if (CheckedPtr frameCSSAgent = frame->inspectorController().instrumentingAgents().enabledFrameCSSAgent())
            frameCSSAgent->willDestroyDOMNode(node);
    }
    if (CheckedPtr pageDOMDebuggerAgent = instrumentingAgents.enabledPageDOMDebuggerAgent())
        pageDOMDebuggerAgent->willDestroyDOMNode(node);
    if (CheckedPtr domAgent = instrumentingAgents.persistentDOMAgent())
        domAgent->willDestroyDOMNode(node);
    if (CheckedPtr cssAgent = instrumentingAgents.enabledCSSAgent())
        cssAgent->willDestroyDOMNode(node);
}

void InspectorInstrumentation::didChangeRendererForDOMNodeImpl(InstrumentingAgents& instrumentingAgents, Node& node)
{
    if (CheckedPtr cssAgent = instrumentingAgents.enabledCSSAgent())
        cssAgent->didChangeRendererForDOMNode(node);

    if (RefPtr frame = node.document().frame()) {
        if (CheckedPtr frameCSSAgent = frame->inspectorController().instrumentingAgents().enabledFrameCSSAgent())
            frameCSSAgent->didChangeRendererForDOMNode(node);
    }
}

void InspectorInstrumentation::didAddOrRemoveScrollbarsImpl(InstrumentingAgents& instrumentingAgents, LocalFrameView& frameView)
{
    CheckedPtr cssAgent = instrumentingAgents.enabledCSSAgent();
    CheckedPtr frameCSSAgent = instrumentingAgents.enabledFrameCSSAgent();
    if (!cssAgent && !frameCSSAgent)
        return;
    RefPtr document = frameView.frame().document();
    if (!document)
        return;
    RefPtr documentElement = document->documentElement();
    if (!documentElement)
        return;
    if (cssAgent)
        cssAgent->didChangeRendererForDOMNode(*documentElement);
    if (frameCSSAgent)
        frameCSSAgent->didChangeRendererForDOMNode(*documentElement);
}

void InspectorInstrumentation::didAddOrRemoveScrollbarsImpl(InstrumentingAgents& instrumentingAgents, RenderObject& renderer)
{
    RefPtr node = renderer.node();
    if (!node)
        return;
    if (CheckedPtr cssAgent = instrumentingAgents.enabledCSSAgent())
        cssAgent->didChangeRendererForDOMNode(*node);
    if (CheckedPtr frameCSSAgent = instrumentingAgents.enabledFrameCSSAgent())
        frameCSSAgent->didChangeRendererForDOMNode(*node);
}

void InspectorInstrumentation::willModifyDOMAttrImpl(InstrumentingAgents& instrumentingAgents, Element& element, const AtomString& oldValue, const AtomString& newValue)
{
    if (CheckedPtr pageDOMDebuggerAgent = instrumentingAgents.enabledPageDOMDebuggerAgent())
        pageDOMDebuggerAgent->willModifyDOMAttr(element);
    if (RefPtr frame = element.document().frame()) {
        if (CheckedPtr frameDOMDebuggerAgent = frame->inspectorController().instrumentingAgents().enabledFrameDOMDebuggerAgent())
            frameDOMDebuggerAgent->willModifyDOMAttr(element);
        if (CheckedPtr frameDOMAgent = frame->inspectorController().instrumentingAgents().persistentFrameDOMAgent())
            frameDOMAgent->willModifyDOMAttr(element, oldValue, newValue);
    }
    if (CheckedPtr domAgent = instrumentingAgents.persistentDOMAgent())
        domAgent->willModifyDOMAttr(element, oldValue, newValue);
}

void InspectorInstrumentation::didModifyDOMAttrImpl(InstrumentingAgents& instrumentingAgents, Element& element, const AtomString& name, const AtomString& value)
{
    if (RefPtr frame = element.document().frame()) {
        if (CheckedPtr frameDOMAgent = frame->inspectorController().instrumentingAgents().persistentFrameDOMAgent())
            frameDOMAgent->didModifyDOMAttr(element, name, value);
        if (CheckedPtr frameCSSAgent = frame->inspectorController().instrumentingAgents().enabledFrameCSSAgent())
            frameCSSAgent->didModifyDOMAttr(element);
    }
    if (CheckedPtr domAgent = instrumentingAgents.persistentDOMAgent())
        domAgent->didModifyDOMAttr(element, name, value);
    if (CheckedPtr cssAgent = instrumentingAgents.enabledCSSAgent())
        cssAgent->didModifyDOMAttr(element);
}

void InspectorInstrumentation::didRemoveDOMAttrImpl(InstrumentingAgents& instrumentingAgents, Element& element, const AtomString& name)
{
    if (RefPtr frame = element.document().frame()) {
        if (CheckedPtr frameDOMAgent = frame->inspectorController().instrumentingAgents().persistentFrameDOMAgent())
            frameDOMAgent->didRemoveDOMAttr(element, name);
        if (CheckedPtr frameCSSAgent = frame->inspectorController().instrumentingAgents().enabledFrameCSSAgent())
            frameCSSAgent->didRemoveDOMAttr(element);
    }
    if (CheckedPtr domAgent = instrumentingAgents.persistentDOMAgent())
        domAgent->didRemoveDOMAttr(element, name);
    if (CheckedPtr cssAgent = instrumentingAgents.enabledCSSAgent())
        cssAgent->didRemoveDOMAttr(element);
}

void InspectorInstrumentation::willInvalidateStyleAttrImpl(InstrumentingAgents& instrumentingAgents, Element& element)
{
    if (CheckedPtr pageDOMDebuggerAgent = instrumentingAgents.enabledPageDOMDebuggerAgent())
        pageDOMDebuggerAgent->willModifyDOMAttr(element);
    if (RefPtr frame = element.document().frame()) {
        if (CheckedPtr frameDOMDebuggerAgent = frame->inspectorController().instrumentingAgents().enabledFrameDOMDebuggerAgent())
            frameDOMDebuggerAgent->willModifyDOMAttr(element);
    }
}

void InspectorInstrumentation::didInvalidateStyleAttrImpl(InstrumentingAgents& instrumentingAgents, Element& element)
{
    if (RefPtr frame = element.document().frame()) {
        if (CheckedPtr frameDOMAgent = frame->inspectorController().instrumentingAgents().persistentFrameDOMAgent())
            frameDOMAgent->didInvalidateStyleAttr(element);
        if (CheckedPtr frameCSSAgent = frame->inspectorController().instrumentingAgents().enabledFrameCSSAgent())
            frameCSSAgent->didInvalidateStyleAttr(element);
    }
    if (CheckedPtr domAgent = instrumentingAgents.persistentDOMAgent())
        domAgent->didInvalidateStyleAttr(element);
    if (CheckedPtr cssAgent = instrumentingAgents.enabledCSSAgent())
        cssAgent->didInvalidateStyleAttr(element);
}

void InspectorInstrumentation::documentDetachedImpl(InstrumentingAgents& instrumentingAgents, Document& document)
{
    if (CheckedPtr cssAgent = instrumentingAgents.enabledCSSAgent())
        cssAgent->documentDetached(document);

    if (RefPtr frame = document.frame()) {
        if (CheckedPtr frameCSSAgent = frame->inspectorController().instrumentingAgents().enabledFrameCSSAgent())
            frameCSSAgent->documentDetached(document);
    }
}

void InspectorInstrumentation::frameWindowDiscardedImpl(InstrumentingAgents& instrumentingAgents, LocalFrame& frame, LocalDOMWindow* window)
{
    if (!instrumentingAgents.developerExtrasEnabled()) [[likely]]
        return;

    if (!window)
        return;

    CheckedPtr consoleAgent = instrumentingAgents.webConsoleAgent();
    if (consoleAgent)
        consoleAgent->frameWindowDiscarded(*window);

    // The page's injected script manager may also hold scripts for this window.
    RefPtr page = frame.page();
    if (!page)
        return;
    Ref pageInstrumentingAgents = InspectorInstrumentation::instrumentingAgents(*page);
    if (CheckedPtr pageConsoleAgent = pageInstrumentingAgents->webConsoleAgent(); pageConsoleAgent && pageConsoleAgent != consoleAgent)
        pageConsoleAgent->frameWindowDiscarded(*window);
}

void InspectorInstrumentation::fontDataChangedImpl(InstrumentingAgents& instrumentingAgents, Document& document)
{
    if (CheckedPtr cssAgent = instrumentingAgents.enabledCSSAgent())
        cssAgent->fontDataChanged();

    if (RefPtr frame = document.frame()) {
        if (CheckedPtr frameCSSAgent = frame->inspectorController().instrumentingAgents().enabledFrameCSSAgent())
            frameCSSAgent->fontDataChanged();
    }
}

void InspectorInstrumentation::mediaQueryResultChangedImpl(InstrumentingAgents& instrumentingAgents, Document& document)
{
    if (CheckedPtr cssAgent = instrumentingAgents.enabledCSSAgent())
        cssAgent->mediaQueryResultChanged();

    if (RefPtr frame = document.frame()) {
        if (CheckedPtr frameCSSAgent = frame->inspectorController().instrumentingAgents().enabledFrameCSSAgent())
            frameCSSAgent->mediaQueryResultChanged();
    }
}

void InspectorInstrumentation::activeStyleSheetsUpdatedImpl(InstrumentingAgents& instrumentingAgents, Document& document)
{
    if (CheckedPtr cssAgent = instrumentingAgents.enabledCSSAgent())
        cssAgent->activeStyleSheetsUpdated(document);

    if (RefPtr frame = document.frame()) {
        if (CheckedPtr frameCSSAgent = frame->inspectorController().instrumentingAgents().enabledFrameCSSAgent())
            frameCSSAgent->activeStyleSheetsUpdated(document);
    }
}

void InspectorInstrumentation::didMutateStyleSheetImpl(CSSStyleSheet& styleSheet, StyleSheetMutation mutation)
{
    RefPtr document = styleSheet.ownerDocument();
    if (!document)
        document = styleSheet.constructorDocument();
    if (!document)
        return;

    if (RefPtr agents = instrumentingAgents(*document)) {
        if (CheckedPtr cssAgent = agents->enabledCSSAgent())
            cssAgent->didMutateStyleSheet(styleSheet, mutation);
    }

    if (RefPtr frame = document->frame()) {
        if (CheckedPtr frameCSSAgent = frame->inspectorController().instrumentingAgents().enabledFrameCSSAgent())
            frameCSSAgent->didMutateStyleSheet(styleSheet, mutation);
    }
}

void InspectorInstrumentation::didPushShadowRootImpl(InstrumentingAgents& instrumentingAgents, Element& host, ShadowRoot& root)
{
    if (RefPtr frame = host.document().frame()) {
        if (CheckedPtr frameDOMAgent = frame->inspectorController().instrumentingAgents().persistentFrameDOMAgent())
            frameDOMAgent->didPushShadowRoot(host, root);
    }
    if (CheckedPtr domAgent = instrumentingAgents.persistentDOMAgent())
        domAgent->didPushShadowRoot(host, root);
}

void InspectorInstrumentation::willPopShadowRootImpl(InstrumentingAgents& instrumentingAgents, Element& host, ShadowRoot& root)
{
    if (RefPtr frame = host.document().frame()) {
        if (CheckedPtr frameDOMAgent = frame->inspectorController().instrumentingAgents().persistentFrameDOMAgent())
            frameDOMAgent->willPopShadowRoot(host, root);
    }
    if (CheckedPtr domAgent = instrumentingAgents.persistentDOMAgent())
        domAgent->willPopShadowRoot(host, root);
}

void InspectorInstrumentation::didChangeAssignedSlotImpl(InstrumentingAgents& instrumentingAgents, Node& slotable)
{
    if (CheckedPtr cssAgent = instrumentingAgents.enabledCSSAgent())
        cssAgent->didChangeAssignedSlot(slotable);

    if (RefPtr frame = slotable.document().frame()) {
        if (CheckedPtr frameCSSAgent = frame->inspectorController().instrumentingAgents().enabledFrameCSSAgent())
            frameCSSAgent->didChangeAssignedSlot(slotable);
    }
}

void InspectorInstrumentation::didChangeAssignedNodesImpl(InstrumentingAgents& instrumentingAgents, Element& slotElement)
{
    if (CheckedPtr cssAgent = instrumentingAgents.enabledCSSAgent())
        cssAgent->didChangeAssignedNodes(slotElement);

    if (RefPtr frame = slotElement.document().frame()) {
        if (CheckedPtr frameCSSAgent = frame->inspectorController().instrumentingAgents().enabledFrameCSSAgent())
            frameCSSAgent->didChangeAssignedNodes(slotElement);
    }
}

void InspectorInstrumentation::didChangeCustomElementStateImpl(InstrumentingAgents& instrumentingAgents, Element& element)
{
    if (RefPtr frame = element.document().frame()) {
        if (CheckedPtr frameDOMAgent = frame->inspectorController().instrumentingAgents().persistentFrameDOMAgent())
            frameDOMAgent->didChangeCustomElementState(element);
    }
    if (CheckedPtr domAgent = instrumentingAgents.persistentDOMAgent())
        domAgent->didChangeCustomElementState(element);
}

void InspectorInstrumentation::pseudoElementCreatedImpl(InstrumentingAgents& instrumentingAgents, PseudoElement& pseudoElement)
{
    if (RefPtr frame = pseudoElement.document().frame()) {
        if (CheckedPtr frameDOMAgent = frame->inspectorController().instrumentingAgents().persistentFrameDOMAgent())
            frameDOMAgent->pseudoElementCreated(pseudoElement);
    }
    if (CheckedPtr domAgent = instrumentingAgents.persistentDOMAgent())
        domAgent->pseudoElementCreated(pseudoElement);
}

void InspectorInstrumentation::pseudoElementDestroyedImpl(InstrumentingAgents& instrumentingAgents, PseudoElement& pseudoElement)
{
    if (RefPtr frame = pseudoElement.document().frame()) {
        Ref frameAgents = frame->inspectorController().instrumentingAgents();
        if (CheckedPtr frameDOMAgent = frameAgents->persistentFrameDOMAgent())
            frameDOMAgent->pseudoElementDestroyed(pseudoElement);
        if (CheckedPtr frameLayerTreeAgent = frameAgents->enabledFrameLayerTreeAgent())
            frameLayerTreeAgent->pseudoElementDestroyed(pseudoElement);
    }
    if (CheckedPtr domAgent = instrumentingAgents.persistentDOMAgent())
        domAgent->pseudoElementDestroyed(pseudoElement);
    if (CheckedPtr layerTreeAgent = instrumentingAgents.enabledLayerTreeAgent())
        layerTreeAgent->pseudoElementDestroyed(pseudoElement);
}

static void clearMousedOverNodes(LocalFrame& localRoot, const LocalFrame* hoveredFrame = nullptr)
{
    for (RefPtr<Frame> frame = &localRoot; frame; frame = frame->tree().traverseNext(&localRoot)) {
        RefPtr localFrame = dynamicDowncast<LocalFrame>(frame);
        if (!localFrame || localFrame == hoveredFrame || &localFrame->rootFrame() != &localRoot)
            continue;
        if (CheckedPtr frameDOMAgent = localFrame->inspectorController().instrumentingAgents().persistentFrameDOMAgent())
            frameDOMAgent->mouseDidLeaveFrame();
    }
}

void InspectorInstrumentation::mouseDidMoveOverElementImpl(InstrumentingAgents& instrumentingAgents, const HitTestResult& result, OptionSet<PlatformEventModifier> modifiers)
{
    // This hook arrives with the page's agents, so resolve the frame agent from the hit-tested frame.
    if (RefPtr frame = result.innerNodeFrame()) {
        clearMousedOverNodes(protect(frame->rootFrame()), frame.get());
        if (CheckedPtr frameDOMAgent = frame->inspectorController().instrumentingAgents().persistentFrameDOMAgent())
            frameDOMAgent->mouseDidMoveOverElement(result, modifiers);
    }
    if (CheckedPtr domAgent = instrumentingAgents.persistentDOMAgent())
        domAgent->mouseDidMoveOverElement(result, modifiers);
}

void InspectorInstrumentation::mouseDidMoveOverRemoteFrameImpl(InstrumentingAgents& instrumentingAgents, LocalFrame& frame)
{
    clearMousedOverNodes(protect(frame.rootFrame()));
    if (CheckedPtr domAgent = instrumentingAgents.persistentDOMAgent())
        domAgent->mouseDidMoveOverRemoteFrame();
}

void InspectorInstrumentation::mouseDidLeaveLocalRootImpl(LocalFrame& localRoot)
{
    clearMousedOverNodes(localRoot);
}

void InspectorInstrumentation::didScrollImpl(InstrumentingAgents& instrumentingAgents)
{
    if (CheckedPtr pageAgent = instrumentingAgents.enabledPageAgent())
        pageAgent->didScroll();
    if (CheckedPtr pageProxy { instrumentingAgents.enabledPageProxy() })
        pageProxy->didScroll();
}

bool InspectorInstrumentation::handleTouchEventImpl(Node& node)
{
    // The tap's hit test descends into subframes, so use the agents of the frame the node is in.
    RefPtr frame = node.document().frame();
    if (!frame)
        return false;
    Ref instrumentingAgents = InspectorInstrumentation::instrumentingAgents(*frame);

    // A frame target owns element selection for its own frame, so give it the tap first. Only one
    // agent may consume the tap: both would call inspect() and the frontend would select twice.
    if (CheckedPtr frameDOMAgent = instrumentingAgents->persistentFrameDOMAgent()) {
        if (frameDOMAgent->handleTouchEvent(node))
            return true;
    }
    if (CheckedPtr domAgent = instrumentingAgents->persistentDOMAgent())
        return domAgent->handleTouchEvent(node);
    return false;
}

bool InspectorInstrumentation::handleMousePressImpl(InstrumentingAgents& instrumentingAgents)
{
    if (CheckedPtr frameDOMAgent = instrumentingAgents.persistentFrameDOMAgent()) {
        if (frameDOMAgent->handleMousePress())
            return true;
    }
    if (CheckedPtr domAgent = instrumentingAgents.persistentDOMAgent())
        return domAgent->handleMousePress();
    return false;
}

bool InspectorInstrumentation::forcePseudoStateImpl(InstrumentingAgents& instrumentingAgents, const Element& element, CSSSelector::PseudoClass pseudoState)
{
    if (CheckedPtr cssAgent = instrumentingAgents.enabledCSSAgent())
        return cssAgent->forcePseudoState(element, pseudoState);

    if (RefPtr frame = element.document().frame()) {
        if (CheckedPtr frameCSSAgent = frame->inspectorController().instrumentingAgents().enabledFrameCSSAgent())
            return frameCSSAgent->forcePseudoState(element, pseudoState);
    }
    return false;
}

void InspectorInstrumentation::characterDataModifiedImpl(InstrumentingAgents& instrumentingAgents, CharacterData& characterData)
{
    if (RefPtr frame = characterData.document().frame()) {
        if (CheckedPtr frameDOMAgent = frame->inspectorController().instrumentingAgents().persistentFrameDOMAgent())
            frameDOMAgent->characterDataModified(characterData);
        if (CheckedPtr frameCSSAgent = frame->inspectorController().instrumentingAgents().enabledFrameCSSAgent())
            frameCSSAgent->characterDataModified(characterData);
    }
    if (CheckedPtr domAgent = instrumentingAgents.persistentDOMAgent())
        domAgent->characterDataModified(characterData);
    if (CheckedPtr cssAgent = instrumentingAgents.enabledCSSAgent())
        cssAgent->characterDataModified(characterData);
}

void InspectorInstrumentation::willSendXMLHttpRequestImpl(InstrumentingAgents& instrumentingAgents, const String& url)
{
    if (CheckedPtr domDebuggerAgent = instrumentingAgents.enabledDOMDebuggerAgent())
        domDebuggerAgent->willSendXMLHttpRequest(protect(instrumentingAgents.enabledWebDebuggerAgent()), url);
}

void InspectorInstrumentation::willFetchImpl(InstrumentingAgents& instrumentingAgents, const String& url)
{
    if (CheckedPtr domDebuggerAgent = instrumentingAgents.enabledDOMDebuggerAgent())
        domDebuggerAgent->willFetch(protect(instrumentingAgents.enabledWebDebuggerAgent()), url);
}

void InspectorInstrumentation::didInstallTimerImpl(InstrumentingAgents& instrumentingAgents, int timerId, Seconds timeout, bool singleShot, ScriptExecutionContext& context)
{
    if (CheckedPtr webDebuggerAgent = instrumentingAgents.enabledWebDebuggerAgent())
        webDebuggerAgent->didScheduleAsyncCall(context.globalObject(), InspectorDebuggerAgent::AsyncCallType::DOMTimer, timerId, singleShot);

    if (CheckedPtr timelineAgent = instrumentingAgents.trackingTimelineAgent())
        timelineAgent->didInstallTimer(timerId, timeout, singleShot);
}

void InspectorInstrumentation::didRemoveTimerImpl(InstrumentingAgents& instrumentingAgents, int timerId)
{
    if (CheckedPtr webDebuggerAgent = instrumentingAgents.enabledWebDebuggerAgent())
        webDebuggerAgent->didCancelAsyncCall(InspectorDebuggerAgent::AsyncCallType::DOMTimer, timerId);
    if (CheckedPtr timelineAgent = instrumentingAgents.trackingTimelineAgent())
        timelineAgent->didRemoveTimer(timerId);
}

void InspectorInstrumentation::didAddEventListenerImpl(InstrumentingAgents& instrumentingAgents, EventTarget& target, const AtomString& eventType, EventListener& listener, bool capture)
{
    if (CheckedPtr webDebuggerAgent = instrumentingAgents.enabledWebDebuggerAgent())
        webDebuggerAgent->didAddEventListener(target, eventType, listener, capture);
    if (CheckedPtr frameDOMAgent = instrumentingAgents.persistentFrameDOMAgent())
        frameDOMAgent->didAddEventListener(target, eventType, listener, capture);
    if (CheckedPtr domAgent = instrumentingAgents.persistentDOMAgent())
        domAgent->didAddEventListener(target);
    if (CheckedPtr cssAgent = instrumentingAgents.enabledCSSAgent())
        cssAgent->didAddEventListener(target);
    if (CheckedPtr frameCSSAgent = instrumentingAgents.enabledFrameCSSAgent())
        frameCSSAgent->didAddEventListener(target);
}

void InspectorInstrumentation::willRemoveEventListenerImpl(InstrumentingAgents& instrumentingAgents, EventTarget& target, const AtomString& eventType, EventListener& listener, bool capture)
{
    if (CheckedPtr webDebuggerAgent = instrumentingAgents.enabledWebDebuggerAgent())
        webDebuggerAgent->willRemoveEventListener(target, eventType, listener, capture);
    if (CheckedPtr domAgent = instrumentingAgents.persistentDOMAgent())
        domAgent->willRemoveEventListener(target, eventType, listener, capture);
    if (CheckedPtr cssAgent = instrumentingAgents.enabledCSSAgent())
        cssAgent->willRemoveEventListener(target);
    if (CheckedPtr frameCSSAgent = instrumentingAgents.enabledFrameCSSAgent())
        frameCSSAgent->willRemoveEventListener(target);
}

bool InspectorInstrumentation::isEventListenerDisabledImpl(InstrumentingAgents& instrumentingAgents, EventTarget& target, const AtomString& eventType, EventListener& listener, bool capture)
{
    if (CheckedPtr frameDOMAgent = instrumentingAgents.persistentFrameDOMAgent()) {
        if (frameDOMAgent->isEventListenerDisabled(target, eventType, listener, capture))
            return true;
    }
    if (CheckedPtr domAgent = instrumentingAgents.persistentDOMAgent())
        return domAgent->isEventListenerDisabled(target, eventType, listener, capture);
    return false;
}

int InspectorInstrumentation::willPostMessageImpl(InstrumentingAgents& instrumentingAgents)
{
    if (CheckedPtr webDebuggerAgent = instrumentingAgents.enabledWebDebuggerAgent())
        return webDebuggerAgent->willPostMessage();
    return 0;
}

void InspectorInstrumentation::didPostMessageImpl(InstrumentingAgents& instrumentingAgents, int postMessageIdentifier, JSC::JSGlobalObject& state)
{
    if (CheckedPtr webDebuggerAgent = instrumentingAgents.enabledWebDebuggerAgent())
        webDebuggerAgent->didPostMessage(postMessageIdentifier, state);
}

void InspectorInstrumentation::didPostMessageFromRemoteFrameImpl(InstrumentingAgents& instrumentingAgents, int postMessageIdentifier, const Vector<Vector<RemoteMessageCallFrame>>& senderStackTrace)
{
    if (CheckedPtr webDebuggerAgent = instrumentingAgents.enabledWebDebuggerAgent())
        webDebuggerAgent->didPostMessageFromRemoteFrame(postMessageIdentifier, senderStackTrace);
}

void InspectorInstrumentation::captureRemotePostMessageStackTraceImpl(InstrumentingAgents& instrumentingAgents, JSC::JSGlobalObject& state, Vector<Vector<RemoteMessageCallFrame>>& senderStackTrace)
{
    if (CheckedPtr webDebuggerAgent = instrumentingAgents.enabledWebDebuggerAgent())
        webDebuggerAgent->captureRemotePostMessageStackTrace(state, senderStackTrace);
}

void InspectorInstrumentation::didFailPostMessageImpl(InstrumentingAgents& instrumentingAgents, int postMessageIdentifier)
{
    if (CheckedPtr webDebuggerAgent = instrumentingAgents.enabledWebDebuggerAgent())
        webDebuggerAgent->didFailPostMessage(postMessageIdentifier);
}

void InspectorInstrumentation::willDispatchPostMessageImpl(InstrumentingAgents& instrumentingAgents, int postMessageIdentifier)
{
    if (CheckedPtr webDebuggerAgent = instrumentingAgents.enabledWebDebuggerAgent())
        webDebuggerAgent->willDispatchPostMessage(postMessageIdentifier);
}

void InspectorInstrumentation::didDispatchPostMessageImpl(InstrumentingAgents& instrumentingAgents, int postMessageIdentifier)
{
    if (CheckedPtr webDebuggerAgent = instrumentingAgents.enabledWebDebuggerAgent())
        webDebuggerAgent->didDispatchPostMessage(postMessageIdentifier);
}

void InspectorInstrumentation::willCallFunctionImpl(InstrumentingAgents& instrumentingAgents, const String& scriptName, int scriptLine, int scriptColumn)
{
    if (CheckedPtr timelineAgent = instrumentingAgents.trackingTimelineAgent())
        timelineAgent->willCallFunction(scriptName, scriptLine, scriptColumn);
}

void InspectorInstrumentation::didCallFunctionImpl(InstrumentingAgents& instrumentingAgents)
{
    if (CheckedPtr timelineAgent = instrumentingAgents.trackingTimelineAgent())
        timelineAgent->didCallFunction();
}

void InspectorInstrumentation::willDispatchEventImpl(InstrumentingAgents& instrumentingAgents, const Event& event)
{
    if (CheckedPtr timelineAgent = instrumentingAgents.trackingTimelineAgent())
        timelineAgent->willDispatchEvent(event);
}

void InspectorInstrumentation::willHandleEventImpl(InstrumentingAgents& instrumentingAgents, ScriptExecutionContext& context, Event& event, const RegisteredEventListener& listener)
{
    if (CheckedPtr webDebuggerAgent = instrumentingAgents.enabledWebDebuggerAgent())
        webDebuggerAgent->willHandleEvent(listener);

    if (CheckedPtr domDebuggerAgent = instrumentingAgents.enabledDOMDebuggerAgent())
        domDebuggerAgent->willHandleEvent(context, event, listener);
}

void InspectorInstrumentation::didHandleEventImpl(InstrumentingAgents& instrumentingAgents, ScriptExecutionContext& context, Event& event, const RegisteredEventListener& listener)
{
    if (CheckedPtr webDebuggerAgent = instrumentingAgents.enabledWebDebuggerAgent())
        webDebuggerAgent->didHandleEvent(listener);

    if (CheckedPtr domDebuggerAgent = instrumentingAgents.enabledDOMDebuggerAgent())
        domDebuggerAgent->didHandleEvent(context, event, listener);
}

void InspectorInstrumentation::didDispatchEventImpl(InstrumentingAgents& instrumentingAgents, const Event& event)
{
    if (CheckedPtr timelineAgent = instrumentingAgents.trackingTimelineAgent())
        timelineAgent->didDispatchEvent(event.defaultPrevented());
}

void InspectorInstrumentation::willDispatchEventOnWindowImpl(InstrumentingAgents& instrumentingAgents, const Event& event)
{
    if (CheckedPtr timelineAgent = instrumentingAgents.trackingTimelineAgent())
        timelineAgent->willDispatchEvent(event);
}

void InspectorInstrumentation::didDispatchEventOnWindowImpl(InstrumentingAgents& instrumentingAgents, const Event& event)
{
    if (CheckedPtr timelineAgent = instrumentingAgents.trackingTimelineAgent())
        timelineAgent->didDispatchEvent(event.defaultPrevented());
}

void InspectorInstrumentation::eventDidResetAfterDispatchImpl(InstrumentingAgents& instrumentingAgents, const Event& event)
{
    if (CheckedPtr domAgent = instrumentingAgents.persistentDOMAgent())
        domAgent->eventDidResetAfterDispatch(event);
    if (CheckedPtr frameDOMAgent = instrumentingAgents.persistentFrameDOMAgent())
        frameDOMAgent->eventDidResetAfterDispatch(event);
}

void InspectorInstrumentation::willEvaluateScriptImpl(InstrumentingAgents& instrumentingAgents, const String& url, int lineNumber, int columnNumber)
{
    if (CheckedPtr timelineAgent = instrumentingAgents.trackingTimelineAgent())
        timelineAgent->willEvaluateScript(url, lineNumber, columnNumber);
}

void InspectorInstrumentation::didEvaluateScriptImpl(InstrumentingAgents& instrumentingAgents)
{
    if (CheckedPtr timelineAgent = instrumentingAgents.trackingTimelineAgent())
        timelineAgent->didEvaluateScript();
}

void InspectorInstrumentation::willFireTimerImpl(InstrumentingAgents& instrumentingAgents, int timerId, bool oneShot)
{
    CheckedPtr webDebuggerAgent = instrumentingAgents.enabledWebDebuggerAgent();
    if (webDebuggerAgent)
        webDebuggerAgent->willDispatchAsyncCall(InspectorDebuggerAgent::AsyncCallType::DOMTimer, timerId);
    if (CheckedPtr domDebuggerAgent = instrumentingAgents.enabledDOMDebuggerAgent())
        domDebuggerAgent->willFireTimer(webDebuggerAgent.get(), oneShot);
    if (CheckedPtr timelineAgent = instrumentingAgents.trackingTimelineAgent())
        timelineAgent->willFireTimer(timerId);
}

void InspectorInstrumentation::didFireTimerImpl(InstrumentingAgents& instrumentingAgents, int timerId, bool oneShot)
{
    CheckedPtr webDebuggerAgent = instrumentingAgents.enabledWebDebuggerAgent();
    if (webDebuggerAgent)
        webDebuggerAgent->didDispatchAsyncCall(InspectorDebuggerAgent::AsyncCallType::DOMTimer, timerId);
    if (CheckedPtr domDebuggerAgent = instrumentingAgents.enabledDOMDebuggerAgent())
        domDebuggerAgent->didFireTimer(webDebuggerAgent.get(), oneShot);
    if (CheckedPtr timelineAgent = instrumentingAgents.trackingTimelineAgent())
        timelineAgent->didFireTimer();
}

// Sends each layout, style, paint and paint timing record to one agent only, since the frontend shows the records
// of every target and does not remove duplicates.
template<typename Functor>
static void withTrackingPageOrFrameTimelineAgent(InstrumentingAgents& instrumentingAgents, NOESCAPE const Functor& functor)
{
    // Under Site Isolation this slot does not fall back to the page's agents, unlike Timeline_Page, so a frame whose
    // own agent is not recording reports nothing.
    if (!instrumentingAgents.trackingTimelineAgent())
        return;

    if (CheckedPtr frameTimelineAgent = instrumentingAgents.trackingFrameTimelineAgent()) {
        functor(*frameTimelineAgent);
        return;
    }

    if (CheckedPtr pageTimelineAgent = instrumentingAgents.trackingPageTimelineAgent())
        functor(*pageTimelineAgent);
}

void InspectorInstrumentation::willInvalidateLayoutImpl(InstrumentingAgents& instrumentingAgents, const RenderObject& renderer)
{
    withTrackingPageOrFrameTimelineAgent(instrumentingAgents, [&](auto& timelineAgent) {
        timelineAgent.willInvalidateLayout(renderer);
    });
}

void InspectorInstrumentation::didScheduleLayoutImpl(InstrumentingAgents& instrumentingAgents, const RenderElement& layoutRoot)
{
    withTrackingPageOrFrameTimelineAgent(instrumentingAgents, [&](auto& timelineAgent) {
        timelineAgent.didScheduleLayout(layoutRoot);
    });
}

void InspectorInstrumentation::willLayoutImpl(InstrumentingAgents& instrumentingAgents)
{
    withTrackingPageOrFrameTimelineAgent(instrumentingAgents, [](auto& timelineAgent) {
        timelineAgent.willLayout();
    });
}

void InspectorInstrumentation::didLayoutImpl(InstrumentingAgents& instrumentingAgents, const RenderElement& layoutRoot, const Vector<FloatQuad>& layoutAreas)
{
    withTrackingPageOrFrameTimelineAgent(instrumentingAgents, [&](auto& timelineAgent) {
        timelineAgent.didLayout(layoutRoot, layoutAreas);
    });
    if (CheckedPtr pageAgent = instrumentingAgents.enabledPageAgent())
        pageAgent->didLayout();
    if (CheckedPtr pageProxy { instrumentingAgents.enabledPageProxy() })
        pageProxy->didLayout();
}

// The Composite record and the end of a rendering frame go to the agent that owns the Page's open rendering frame,
// which under Site Isolation is a frame target's agent in every process.
static CheckedPtr<InspectorTimelineAgent> timelineAgentForComposite(Page& page, InstrumentingAgents& pageInstrumentingAgents)
{
#if PLATFORM(COCOA) || USE(GLIB_EVENT_LOOP)
    UNUSED_PARAM(pageInstrumentingAgents);
    return InspectorTimelineAgent::renderingFrameOwner(page);
#else
    // Other ports don't observe the run loop, so there are no rendering frames, and the page's agent records
    // Composite outside of any frame.
    UNUSED_PARAM(page);
    return pageInstrumentingAgents.trackingPageTimelineAgent();
#endif
}

void InspectorInstrumentation::willCompositeImpl(Page& page)
{
    Ref pageInstrumentingAgents = instrumentingAgents(page);
    if (CheckedPtr agent = timelineAgentForComposite(page, pageInstrumentingAgents))
        agent->willCompositeForRenderingFrame();
}

void InspectorInstrumentation::didCompositeImpl(Page& page)
{
    Ref pageInstrumentingAgents = instrumentingAgents(page);
    if (CheckedPtr agent = timelineAgentForComposite(page, pageInstrumentingAgents))
        agent->didCompositeForRenderingFrame();

    // Only the process of the main frame takes screenshots.
    if (!page.localMainFrame())
        return;
    if (CheckedPtr pageTimelineAgent = pageInstrumentingAgents->trackingPageTimelineAgent())
        pageTimelineAgent->didCompositeForScreenshot();
}

// Taking a screenshot paints the main frame. Under Site Isolation those paints reach the main frame's agent,
// not the page's agent that takes the screenshot.
// FIXME: <https://webkit.org/b/300646> This finds the page's agent through the frame's fallback to the page's
// agents, so it needs another path to the page's agent if that fallback is removed.
static bool isCapturingTimelineScreenshot(InstrumentingAgents& instrumentingAgents)
{
    CheckedPtr pageTimelineAgent = instrumentingAgents.trackingPageTimelineAgent();
    return pageTimelineAgent && pageTimelineAgent->isCapturingScreenshot();
}

void InspectorInstrumentation::willPaintImpl(InstrumentingAgents& instrumentingAgents)
{
    if (isCapturingTimelineScreenshot(instrumentingAgents))
        return;

    withTrackingPageOrFrameTimelineAgent(instrumentingAgents, [](auto& timelineAgent) {
        timelineAgent.willPaint();
    });
}

void InspectorInstrumentation::didPaintImpl(InstrumentingAgents& instrumentingAgents, RenderObject& renderer, const LayoutRect& rect)
{
    if (!isCapturingTimelineScreenshot(instrumentingAgents)) {
        withTrackingPageOrFrameTimelineAgent(instrumentingAgents, [&](auto& timelineAgent) {
            timelineAgent.didPaint(renderer, rect);
        });
    }

    if (CheckedPtr pageAgent = instrumentingAgents.enabledPageAgent())
        pageAgent->didPaint(renderer, rect);

    // Under Site Isolation a cross-origin subframe process has no enabled InspectorPageAgent; its
    // per-frame PageAgentProxy draws paint rects instead.
    if (CheckedPtr pageProxy = instrumentingAgents.enabledPageProxy())
        pageProxy->didPaint(renderer, rect);
}

void InspectorInstrumentation::willRecalculateStyleImpl(InstrumentingAgents& instrumentingAgents)
{
    withTrackingPageOrFrameTimelineAgent(instrumentingAgents, [](auto& timelineAgent) {
        timelineAgent.willRecalculateStyle();
    });
    if (CheckedPtr networkAgent = instrumentingAgents.enabledNetworkAgent())
        networkAgent->willRecalculateStyle();
}

void InspectorInstrumentation::didRecalculateStyleImpl(InstrumentingAgents& instrumentingAgents, Document& document)
{
    withTrackingPageOrFrameTimelineAgent(instrumentingAgents, [&](auto& timelineAgent) {
        timelineAgent.didRecalculateStyle(document);
    });
    if (CheckedPtr networkAgent = instrumentingAgents.enabledNetworkAgent())
        networkAgent->didRecalculateStyle();
    if (CheckedPtr pageAgent = instrumentingAgents.enabledPageAgent())
        pageAgent->didRecalculateStyle();
    if (CheckedPtr pageProxy { instrumentingAgents.enabledPageProxy() })
        pageProxy->didRecalculateStyle();
}

void InspectorInstrumentation::didScheduleStyleRecalculationImpl(InstrumentingAgents& instrumentingAgents, Document& document)
{
    withTrackingPageOrFrameTimelineAgent(instrumentingAgents, [&](auto& timelineAgent) {
        timelineAgent.didScheduleStyleRecalculation(document);
    });
    if (CheckedPtr networkAgent = instrumentingAgents.enabledNetworkAgent())
        networkAgent->didScheduleStyleRecalculation(document);
}

void InspectorInstrumentation::applyUserAgentOverrideImpl(InstrumentingAgents& instrumentingAgents, String& userAgent)
{
    if (CheckedPtr pageAgent = instrumentingAgents.enabledPageAgent())
        pageAgent->applyUserAgentOverride(userAgent);
}

void InspectorInstrumentation::applyEmulatedMediaImpl(InstrumentingAgents& instrumentingAgents, AtomString& media)
{
    // Under Site Isolation a frame's PageAgentProxy and the page's InspectorPageAgent both read the
    // override from the one per-process owner, so either gives the same answer. Only the proxy exists
    // in a cross-origin subframe's process, which has no enabled InspectorPageAgent.
    if (CheckedPtr pageProxy = instrumentingAgents.enabledPageProxy()) {
        pageProxy->applyEmulatedMedia(media);
        return;
    }

    if (CheckedPtr pageAgent = instrumentingAgents.enabledPageAgent())
        pageAgent->applyEmulatedMedia(media);
}

// These resolve through renderer.frame(), so `instrumentingAgents` is the *frame's*. Both agents are
// notified, because either may own the overlay that later reads the cache: a frame overlay reads its own
// FrameDOMAgent, while a node highlighted from the page target draws through the page overlay and reads
// InspectorDOMAgent. Under Site Isolation even the main frame has a FrameDOMAgent, so notifying only the
// first match would starve the page agent's cache and silently drop main-frame flex line separators.
// Both getters walk the frame->page fallback chain, but only the agent that owns a slot ever populates
// it, so each call resolves to the agent that will be asked for this renderer. The caches are weak and
// keyed by renderer, so notifying both is harmless.
void InspectorInstrumentation::flexibleBoxRendererBeganLayoutImpl(InstrumentingAgents& instrumentingAgents, const RenderObject& renderer)
{
    if (CheckedPtr frameDOMAgent = instrumentingAgents.persistentFrameDOMAgent())
        frameDOMAgent->flexibleBoxRendererBeganLayout(renderer);
    if (CheckedPtr domAgent = instrumentingAgents.persistentDOMAgent())
        domAgent->flexibleBoxRendererBeganLayout(renderer);
}

void InspectorInstrumentation::flexibleBoxRendererWrappedToNextLineImpl(InstrumentingAgents& instrumentingAgents, const RenderObject& renderer, size_t lineStartItemIndex)
{
    if (CheckedPtr frameDOMAgent = instrumentingAgents.persistentFrameDOMAgent())
        frameDOMAgent->flexibleBoxRendererWrappedToNextLine(renderer, lineStartItemIndex);
    if (CheckedPtr domAgent = instrumentingAgents.persistentDOMAgent())
        domAgent->flexibleBoxRendererWrappedToNextLine(renderer, lineStartItemIndex);
}

void InspectorInstrumentation::willSendRequestImpl(InstrumentingAgents& instrumentingAgents, ResourceLoaderIdentifier identifier, DocumentLoader* loader, ResourceRequest& request, const ResourceResponse& redirectResponse, const CachedResource* cachedResource, ResourceLoader* resourceLoader)
{
    if (CheckedPtr networkAgent = instrumentingAgents.enabledNetworkAgent())
        networkAgent->willSendRequest(identifier, loader, request, redirectResponse, cachedResource, resourceLoader);
    if (CheckedPtr networkProxy = instrumentingAgents.enabledNetworkProxy())
        networkProxy->willSendRequest(identifier, loader, request, redirectResponse, cachedResource, resourceLoader);
    if (CheckedPtr domDebuggerAgent = instrumentingAgents.enabledDOMDebuggerAgent())
        domDebuggerAgent->willSendRequest(protect(instrumentingAgents.enabledWebDebuggerAgent()), request);
}

void InspectorInstrumentation::willSendRequestOfTypeImpl(InstrumentingAgents& instrumentingAgents, ResourceLoaderIdentifier identifier, DocumentLoader* loader, ResourceRequest& request, Inspector::UncachedLoadType loadType)
{
    if (CheckedPtr networkAgent = instrumentingAgents.enabledNetworkAgent())
        networkAgent->willSendRequestOfType(identifier, loader, request, loadType);
    if (CheckedPtr networkProxy = instrumentingAgents.enabledNetworkProxy())
        networkProxy->willSendRequestOfType(identifier, loader, request, loadType);
    if (CheckedPtr domDebuggerAgent = instrumentingAgents.enabledDOMDebuggerAgent())
        domDebuggerAgent->willSendRequestOfType(protect(instrumentingAgents.enabledWebDebuggerAgent()), request);
}

void InspectorInstrumentation::didLoadResourceFromMemoryCacheImpl(InstrumentingAgents& instrumentingAgents, DocumentLoader* loader, CachedResource* cachedResource, const URL& url)
{
    if (!loader || !cachedResource)
        return;

    if (CheckedPtr networkAgent = instrumentingAgents.enabledNetworkAgent())
        networkAgent->didLoadResourceFromMemoryCache(loader, *cachedResource, url);
    if (CheckedPtr networkProxy = instrumentingAgents.enabledNetworkProxy())
        networkProxy->didLoadResourceFromMemoryCache(loader, *cachedResource, url);
}

static String networkRequestId(InstrumentingAgents& instrumentingAgents, ResourceLoaderIdentifier identifier)
{
    if (CheckedPtr networkAgent = instrumentingAgents.enabledNetworkAgent())
        return networkAgent->requestIdentifier(identifier);
    if (CheckedPtr networkProxy = instrumentingAgents.enabledNetworkProxy())
        return networkProxy->requestIdentifier(identifier);
    return IdentifiersFactory::requestId(identifier.toUInt64());
}

void InspectorInstrumentation::didReceiveResourceResponseImpl(InstrumentingAgents& instrumentingAgents, ResourceLoaderIdentifier identifier, DocumentLoader* loader, const ResourceResponse& response, ResourceLoader* resourceLoader)
{
    if (!instrumentingAgents.developerExtrasEnabled()) [[likely]]
        return;

    if (CheckedPtr networkAgent = instrumentingAgents.enabledNetworkAgent())
        networkAgent->didReceiveResponse(identifier, loader, response, resourceLoader);
    if (CheckedPtr networkProxy = instrumentingAgents.enabledNetworkProxy())
        networkProxy->didReceiveResponse(identifier, loader, response, resourceLoader);
    if (CheckedPtr consoleAgent = instrumentingAgents.webConsoleAgent())
        consoleAgent->didReceiveResponse(networkRequestId(instrumentingAgents, identifier), response); // This should come AFTER resource notification, front-end relies on this.
}

void InspectorInstrumentation::didReceiveThreadableLoaderResponseImpl(InstrumentingAgents& instrumentingAgents, DocumentThreadableLoader& documentThreadableLoader, ResourceLoaderIdentifier identifier)
{
    if (CheckedPtr networkAgent = instrumentingAgents.enabledNetworkAgent())
        networkAgent->didReceiveThreadableLoaderResponse(identifier, documentThreadableLoader);
}

void InspectorInstrumentation::didReceiveDataImpl(InstrumentingAgents& instrumentingAgents, ResourceLoaderIdentifier identifier, const SharedBuffer* buffer, int encodedDataLength)
{
    if (CheckedPtr networkAgent = instrumentingAgents.enabledNetworkAgent())
        networkAgent->didReceiveData(identifier, buffer, buffer ? buffer->size() : 0, encodedDataLength);
    if (CheckedPtr networkProxy = instrumentingAgents.enabledNetworkProxy())
        networkProxy->didReceiveData(identifier, buffer, buffer ? buffer->size() : 0, encodedDataLength);
}

void InspectorInstrumentation::didFinishLoadingImpl(InstrumentingAgents& instrumentingAgents, ResourceLoaderIdentifier identifier, DocumentLoader* loader, const NetworkLoadMetrics& networkLoadMetrics, ResourceLoader* resourceLoader)
{
    if (CheckedPtr networkAgent = instrumentingAgents.enabledNetworkAgent())
        networkAgent->didFinishLoading(identifier, loader, networkLoadMetrics, resourceLoader);
    if (CheckedPtr networkProxy = instrumentingAgents.enabledNetworkProxy())
        networkProxy->didFinishLoading(identifier, loader, networkLoadMetrics, resourceLoader);
}

void InspectorInstrumentation::didFailLoadingImpl(InstrumentingAgents& instrumentingAgents, ResourceLoaderIdentifier identifier, DocumentLoader* loader, const ResourceError& error, LoadWillContinueInAnotherProcess loadWillContinueInAnotherProcess)
{
    if (!instrumentingAgents.developerExtrasEnabled()) [[likely]]
        return;

    // The network agent forgets the request when it fails.
    auto requestId = networkRequestId(instrumentingAgents, identifier);
    if (CheckedPtr networkAgent = instrumentingAgents.enabledNetworkAgent())
        networkAgent->didFailLoading(identifier, loader, error, loadWillContinueInAnotherProcess);
    if (CheckedPtr networkProxy = instrumentingAgents.enabledNetworkProxy())
        networkProxy->didFailLoading(identifier, loader, error, loadWillContinueInAnotherProcess);
    if (CheckedPtr consoleAgent = instrumentingAgents.webConsoleAgent())
        consoleAgent->didFailLoading(requestId, error); // This should come AFTER resource notification, front-end relies on this.
}

void InspectorInstrumentation::didReceiveMainResourceErrorImpl(InstrumentingAgents& instrumentingAgents, LocalFrame& frame)
{
    if (CheckedPtr pageRuntimeAgent = instrumentingAgents.enabledPageRuntimeAgent())
        pageRuntimeAgent->didReceiveMainResourceError(frame);
}

void InspectorInstrumentation::willLoadXHRSynchronouslyImpl(InstrumentingAgents& instrumentingAgents)
{
    if (CheckedPtr networkAgent = instrumentingAgents.enabledNetworkAgent())
        networkAgent->willLoadXHRSynchronously();
}

void InspectorInstrumentation::didLoadXHRSynchronouslyImpl(InstrumentingAgents& instrumentingAgents)
{
    if (CheckedPtr networkAgent = instrumentingAgents.enabledNetworkAgent())
        networkAgent->didLoadXHRSynchronously();
}

void InspectorInstrumentation::scriptImportedImpl(InstrumentingAgents& instrumentingAgents, ResourceLoaderIdentifier identifier, const String& sourceString)
{
    if (CheckedPtr networkAgent = instrumentingAgents.enabledNetworkAgent())
        networkAgent->setInitialScriptContent(identifier, sourceString);
    if (CheckedPtr networkProxy = instrumentingAgents.enabledNetworkProxy())
        networkProxy->setInitialScriptContent(identifier, sourceString);
}

void InspectorInstrumentation::scriptExecutionBlockedByCSPImpl(InstrumentingAgents& instrumentingAgents, const String& directiveText)
{
    if (CheckedPtr webDebuggerAgent = instrumentingAgents.enabledWebDebuggerAgent())
        webDebuggerAgent->scriptExecutionBlockedByCSP(directiveText);
}

void InspectorInstrumentation::didReceiveScriptResponseImpl(InstrumentingAgents& instrumentingAgents, ResourceLoaderIdentifier identifier)
{
    if (CheckedPtr networkAgent = instrumentingAgents.enabledNetworkAgent())
        networkAgent->didReceiveScriptResponse(identifier);
    if (CheckedPtr networkProxy = instrumentingAgents.enabledNetworkProxy())
        networkProxy->didReceiveScriptResponse(identifier);
}

void InspectorInstrumentation::domContentLoadedEventFiredImpl(InstrumentingAgents& instrumentingAgents, LocalFrame& frame)
{
    // Only one provider may report the event, as for didCommitLoad. The proxy supersedes the
    // in-process agent because it also covers frames hosted in other processes.
    if (CheckedPtr pageProxy = instrumentingAgents.enabledPageProxy())
        pageProxy->domContentEventFired(frame);
    else if (CheckedPtr pageAgent = instrumentingAgents.enabledPageAgent())
        pageAgent->domContentEventFired(frame);
}

void InspectorInstrumentation::loadEventFiredImpl(InstrumentingAgents& instrumentingAgents, LocalFrame* frame)
{
    if (!frame)
        return;

    if (CheckedPtr pageProxy = instrumentingAgents.enabledPageProxy())
        pageProxy->loadEventFired(*frame);
    else if (CheckedPtr pageAgent = instrumentingAgents.enabledPageAgent())
        pageAgent->loadEventFired(*frame);
}

void InspectorInstrumentation::frameAttachedImpl(InstrumentingAgents& instrumentingAgents, LocalFrame& frame)
{
    if (CheckedPtr pageAgent = instrumentingAgents.enabledPageAgent())
        pageAgent->frameAttached(frame);
}

void InspectorInstrumentation::frameDetachedFromParentImpl(InstrumentingAgents& instrumentingAgents, LocalFrame& frame)
{
    if (CheckedPtr pageAgent = instrumentingAgents.enabledPageAgent())
        pageAgent->frameDetached(frame);

    // Under Site Isolation the cross-process proxy (PageAgentProxy) forwards this to the
    // UIProcess ProxyingPageAgent, so frames hosted in non-main processes are reported too.
    if (CheckedPtr pageProxy = instrumentingAgents.enabledPageProxy())
        pageProxy->frameDetached(frame);

    if (CheckedPtr frameTimelineAgent = instrumentingAgents.trackingFrameTimelineAgent())
        frameTimelineAgent->frameWillLeaveFrameTree();
}

void InspectorInstrumentation::didNavigateWithinPageImpl(InstrumentingAgents& instrumentingAgents, LocalFrame& frame)
{
    if (CheckedPtr pageProxy = instrumentingAgents.enabledPageProxy())
        pageProxy->navigatedWithinDocument(frame);
    else if (CheckedPtr pageAgent = instrumentingAgents.enabledPageAgent())
        pageAgent->navigatedWithinDocument(frame);
}

void InspectorInstrumentation::didCommitLoadImpl(InstrumentingAgents& instrumentingAgents, LocalFrame& frame, DocumentLoader* loader)
{
    if (!instrumentingAgents.developerExtrasEnabled()) [[likely]]
        return;

    RefPtr page = frame.page();
    if (!page)
        return;

    if (!loader)
        return;

    ASSERT(loader->frame() == &frame);

    if (frame.isMainFrame()) {
        if (CheckedPtr networkAgent = instrumentingAgents.enabledNetworkAgent())
            networkAgent->mainFrameNavigated(*loader);
        // FIXME: <https://webkit.org/b/336804> Preserve Log loses a cross-origin frame's resource data when its process leaves the page.
        if (CheckedPtr networkProxy = instrumentingAgents.enabledNetworkProxy())
            networkProxy->mainFrameNavigated(*loader);

        if (CheckedPtr consoleAgent = instrumentingAgents.webConsoleAgent())
            consoleAgent->mainFrameNavigated();

        if (CheckedPtr cssAgent = instrumentingAgents.enabledCSSAgent())
            cssAgent->reset();

        if (CheckedPtr domAgent = instrumentingAgents.persistentDOMAgent())
            domAgent->setDocument(protect(frame.document()));

        if (CheckedPtr layerTreeAgent = instrumentingAgents.enabledLayerTreeAgent())
            layerTreeAgent->reset();

        if (CheckedPtr pageDebuggerAgent = instrumentingAgents.enabledPageDebuggerAgent())
            pageDebuggerAgent->mainFrameNavigated();

        if (CheckedPtr domDebuggerAgent = instrumentingAgents.enabledDOMDebuggerAgent())
            domDebuggerAgent->mainFrameNavigated();

        // Under Site Isolation, the main frame's own agent may also use the snapshots, and it stays across a
        // navigation within its process. Without Site Isolation, this slot would return the page's agent.
        if (page->settings().siteIsolationEnabled()) {
            if (CheckedPtr frameHeapAgent = instrumentingAgents.persistentWebHeapAgent())
                frameHeapAgent->mainFrameNavigated();
        }

        if (CheckedPtr enabledPageHeapAgent = instrumentingAgents.enabledPageHeapAgent())
            enabledPageHeapAgent->mainFrameNavigated();

        page->inspectorController().endPauseSuppressionForNavigation();
    }

    // Only one provider may report a commit: a second report makes the frontend re-initialize the
    // frame, discarding the child frames and resources it learned about after the first. The proxy
    // supersedes the in-process agent because it also covers frames hosted in other processes.
    //
    // Both getters resolve here because didCommitLoad passes the frame's InstrumentingAgents, where
    // the proxy is registered, and its getters fall back to the page's instance, where the agent is.
    if (CheckedPtr pageProxy = instrumentingAgents.enabledPageProxy())
        pageProxy->frameNavigated(frame);
    else if (CheckedPtr pageAgent = instrumentingAgents.enabledPageAgent())
        pageAgent->frameNavigated(frame);

    if (CheckedPtr pageRuntimeAgent = instrumentingAgents.enabledPageRuntimeAgent())
        pageRuntimeAgent->frameNavigated(frame);

    if (CheckedPtr pageCanvasAgent = instrumentingAgents.enabledPageCanvasAgent())
        pageCanvasAgent->frameNavigated(frame);

    if (CheckedPtr frameCanvasAgent = frame.inspectorController().instrumentingAgents().enabledFrameCanvasAgent())
        frameCanvasAgent->frameNavigated(frame);

    if (CheckedPtr animationAgent = instrumentingAgents.enabledAnimationAgent())
        animationAgent->frameNavigated(frame);

    if (CheckedPtr domAgent = instrumentingAgents.persistentDOMAgent())
        domAgent->didCommitLoad(protect(frame.document()));

    if (RefPtr document = frame.document()) {
        if (RefPtr frameOwner = document->ownerElement()) {
            if (RefPtr parentFrame = frameOwner->document().frame()) {
                if (CheckedPtr frameDOMAgent = parentFrame->inspectorController().instrumentingAgents().persistentFrameDOMAgent())
                    frameDOMAgent->frameOwnerContentFrameChanged(*frameOwner);
            }
        }
    }

    if (frame.isMainFrame()) {
        if (CheckedPtr pageTimelineAgent = instrumentingAgents.trackingPageTimelineAgent())
            pageTimelineAgent->mainFrameNavigated();
        if (CheckedPtr frameTimelineAgent = instrumentingAgents.trackingFrameTimelineAgent())
            frameTimelineAgent->mainFrameNavigated();
    }
}

void InspectorInstrumentation::frameOwnerContentFrameChangedImpl(InstrumentingAgents& instrumentingAgents, HTMLFrameOwnerElement& frameOwner)
{
    if (!instrumentingAgents.developerExtrasEnabled()) [[likely]]
        return;

    if (RefPtr frame = frameOwner.document().frame()) {
        if (CheckedPtr frameDOMAgent = frame->inspectorController().instrumentingAgents().persistentFrameDOMAgent())
            frameDOMAgent->frameOwnerContentFrameChanged(frameOwner);
    }
    if (CheckedPtr domAgent = instrumentingAgents.persistentDOMAgent())
        domAgent->frameOwnerContentFrameChanged(frameOwner);
}

void InspectorInstrumentation::frameDocumentUpdatedImpl(InstrumentingAgents& instrumentingAgents, LocalFrame& frame)
{
    // Query the frame's own InstrumentingAgents (not the passed-in parameter) because
    // frameDocumentUpdated needs to reach the specific frame's agent. This matches the
    // Runtime pattern used by didClearWindowObjectInWorld.
    if (CheckedPtr frameDOMAgent = frame.inspectorController().instrumentingAgents().persistentFrameDOMAgent())
        frameDOMAgent->frameDocumentUpdated(frame);

    if (CheckedPtr frameLayerTreeAgent = frame.inspectorController().instrumentingAgents().enabledFrameLayerTreeAgent())
        frameLayerTreeAgent->frameDocumentUpdated(frame);

    if (CheckedPtr domAgent = instrumentingAgents.persistentDOMAgent())
        domAgent->frameDocumentUpdated(frame);

    if (CheckedPtr pageDOMDebuggerAgent = instrumentingAgents.enabledPageDOMDebuggerAgent())
        pageDOMDebuggerAgent->frameDocumentUpdated(frame);

    if (CheckedPtr frameDOMDebuggerAgent = instrumentingAgents.enabledFrameDOMDebuggerAgent())
        frameDOMDebuggerAgent->frameDocumentUpdated();
}

void InspectorInstrumentation::loaderDetachedFromFrameImpl(InstrumentingAgents& instrumentingAgents, DocumentLoader& loader)
{
    if (CheckedPtr inspectorPageAgent = instrumentingAgents.enabledPageAgent())
        inspectorPageAgent->loaderDetachedFromFrame(loader);
}

void InspectorInstrumentation::frameStartedLoadingImpl(InstrumentingAgents& instrumentingAgents, LocalFrame& frame)
{
    if (frame.isMainFrame()) {
        if (CheckedPtr pageDebuggerAgent = instrumentingAgents.enabledPageDebuggerAgent())
            pageDebuggerAgent->mainFrameStartedLoading();
        if (CheckedPtr pageTimelineAgent = instrumentingAgents.enabledPageTimelineAgent()) {
            if (pageTimelineAgent->mainFrameStartedLoading()) {
                if (CheckedPtr frameTimelineAgent = instrumentingAgents.enabledFrameTimelineAgent())
                    frameTimelineAgent->pageStartedAutoCapture();
            }
        }
        if (RefPtr page = frame.page())
            page->inspectorController().mainFrameStartedLoading();
    }
}

void InspectorInstrumentation::didCompleteRenderingFrameImpl(Page& page)
{
    if (CheckedPtr owner = InspectorTimelineAgent::renderingFrameOwner(page))
        owner->didCompleteRenderingFrame();
}

void InspectorInstrumentation::frameStoppedLoadingImpl(InstrumentingAgents& instrumentingAgents, LocalFrame& frame)
{
    if (frame.isMainFrame()) {
        if (CheckedPtr pageDebuggerAgent = instrumentingAgents.enabledPageDebuggerAgent())
            pageDebuggerAgent->mainFrameStoppedLoading();
    }

    // The progress of the page can end on a subframe, for example when the navigation of the main frame does not commit.
    if (RefPtr page = frame.page())
        page->inspectorController().endPauseSuppressionForNavigation();
}

void InspectorInstrumentation::accessibilitySettingsDidChangeImpl(InstrumentingAgents& instrumentingAgents)
{
    if (CheckedPtr inspectorPageAgent = instrumentingAgents.enabledPageAgent())
        inspectorPageAgent->accessibilitySettingsDidChange();
}

#if ENABLE(DARK_MODE_CSS)
void InspectorInstrumentation::defaultAppearanceDidChangeImpl(InstrumentingAgents& instrumentingAgents)
{
    if (CheckedPtr inspectorPageAgent = instrumentingAgents.enabledPageAgent())
        inspectorPageAgent->defaultAppearanceDidChange();
}
#endif

void InspectorInstrumentation::willDestroyCachedResourceImpl(CachedResource& cachedResource)
{
    for (RefPtr instrumentingAgent : instrumentingAgentsSet()) {
        if (CheckedPtr inspectorNetworkAgent = instrumentingAgent->enabledNetworkAgent())
            inspectorNetworkAgent->willDestroyCachedResource(cachedResource);
    }
}

bool InspectorInstrumentation::willInterceptImpl(InstrumentingAgents& instrumentingAgents, const ResourceRequest& request)
{
    if (CheckedPtr networkAgent = instrumentingAgents.enabledNetworkAgent())
        return networkAgent->willIntercept(request);
    if (CheckedPtr networkProxy = instrumentingAgents.enabledNetworkProxy())
        return networkProxy->willIntercept(request);
    return false;
}

bool InspectorInstrumentation::shouldInterceptRequestImpl(InstrumentingAgents& instrumentingAgents, const ResourceLoader& loader)
{
    if (CheckedPtr networkAgent = instrumentingAgents.enabledNetworkAgent())
        return networkAgent->shouldInterceptRequest(loader);
    if (CheckedPtr networkProxy = instrumentingAgents.enabledNetworkProxy())
        return networkProxy->shouldInterceptRequest(loader);
    return false;
}

bool InspectorInstrumentation::shouldInterceptResponseImpl(InstrumentingAgents& instrumentingAgents, const ResourceResponse& response)
{
    if (CheckedPtr networkAgent = instrumentingAgents.enabledNetworkAgent())
        return networkAgent->shouldInterceptResponse(response);
    if (CheckedPtr networkProxy = instrumentingAgents.enabledNetworkProxy())
        return networkProxy->shouldInterceptResponse(response);
    return false;
}

void InspectorInstrumentation::interceptRequestImpl(InstrumentingAgents& instrumentingAgents, ResourceLoader& loader, Function<void(const ResourceRequest&)>&& handler)
{
    if (CheckedPtr networkAgent = instrumentingAgents.enabledNetworkAgent())
        networkAgent->interceptRequest(loader, WTF::move(handler));
    else if (CheckedPtr networkProxy = instrumentingAgents.enabledNetworkProxy())
        networkProxy->interceptRequest(loader, WTF::move(handler));
}

void InspectorInstrumentation::interceptResponseImpl(InstrumentingAgents& instrumentingAgents, const ResourceResponse& response, ResourceLoaderIdentifier identifier, CompletionHandler<void(const ResourceResponse&, RefPtr<FragmentedSharedBuffer>)>&& handler)
{
    if (CheckedPtr networkAgent = instrumentingAgents.enabledNetworkAgent())
        networkAgent->interceptResponse(response, identifier, WTF::move(handler));
    else if (CheckedPtr networkProxy = instrumentingAgents.enabledNetworkProxy())
        networkProxy->interceptResponse(response, identifier, WTF::move(handler));
}

// JavaScriptCore InspectorDebuggerAgent should know Console MessageTypes.
NODELETE static bool isConsoleAssertMessage(MessageSource source, MessageType type)
{
    return source == MessageSource::ConsoleAPI && type == MessageType::Assert;
}

void InspectorInstrumentation::addMessageToConsoleImpl(InstrumentingAgents& instrumentingAgents, std::unique_ptr<ConsoleMessage> message)
{
    if (!instrumentingAgents.developerExtrasEnabled()) [[likely]]
        return;

    MessageSource source = message->source();
    MessageType type = message->type();
    String messageText = message->message();

    if (CheckedPtr consoleAgent = instrumentingAgents.webConsoleAgent())
        consoleAgent->addMessageToConsole(WTF::move(message));
    // FIXME: This should just pass the message on to the debugger agent. JavaScriptCore InspectorDebuggerAgent should know Console MessageTypes.
    if (CheckedPtr webDebuggerAgent = instrumentingAgents.enabledWebDebuggerAgent()) {
        if (isConsoleAssertMessage(source, type))
            webDebuggerAgent->handleConsoleAssert(messageText);
    }
}

void InspectorInstrumentation::consoleCountImpl(InstrumentingAgents& instrumentingAgents, JSC::JSGlobalObject* state, const String& label)
{
    if (!instrumentingAgents.developerExtrasEnabled()) [[likely]]
        return;

    if (CheckedPtr consoleAgent = instrumentingAgents.webConsoleAgent())
        consoleAgent->count(state, label);
}

void InspectorInstrumentation::consoleCountResetImpl(InstrumentingAgents& instrumentingAgents, JSC::JSGlobalObject* state, const String& label)
{
    if (!instrumentingAgents.developerExtrasEnabled()) [[likely]]
        return;

    if (CheckedPtr consoleAgent = instrumentingAgents.webConsoleAgent())
        consoleAgent->countReset(state, label);
}

void InspectorInstrumentation::takeHeapSnapshotImpl(InstrumentingAgents& instrumentingAgents, const String& title)
{
    if (CheckedPtr heapAgent = instrumentingAgents.persistentWebHeapAgent()) {
        auto result = heapAgent->snapshot();
        if (!result)
            return;

        auto [timestamp, snapshotData] = WTF::move(result.value());
        if (CheckedPtr consoleAgent = instrumentingAgents.webConsoleAgent())
            consoleAgent->reportHeapSnapshot(timestamp, snapshotData, title);
    }
}

void InspectorInstrumentation::startConsoleTimingImpl(InstrumentingAgents& instrumentingAgents, JSC::JSGlobalObject* exec, const String& label)
{
    if (!instrumentingAgents.developerExtrasEnabled()) [[likely]]
        return;

    if (CheckedPtr timelineAgent = instrumentingAgents.trackingTimelineAgent())
        timelineAgent->time(label);
    if (CheckedPtr consoleAgent = instrumentingAgents.webConsoleAgent())
        consoleAgent->startTiming(exec, label);
}

void InspectorInstrumentation::logConsoleTimingImpl(InstrumentingAgents& instrumentingAgents, JSC::JSGlobalObject* exec, const String& label, Ref<Inspector::ScriptArguments>&& arguments)
{
    if (!instrumentingAgents.developerExtrasEnabled()) [[likely]]
        return;

    if (CheckedPtr consoleAgent = instrumentingAgents.webConsoleAgent())
        consoleAgent->logTiming(exec, label, WTF::move(arguments));
}

void InspectorInstrumentation::stopConsoleTimingImpl(InstrumentingAgents& instrumentingAgents, JSC::JSGlobalObject* exec, const String& label)
{
    if (!instrumentingAgents.developerExtrasEnabled()) [[likely]]
        return;

    if (CheckedPtr consoleAgent = instrumentingAgents.webConsoleAgent())
        consoleAgent->stopTiming(exec, label);
    if (CheckedPtr timelineAgent = instrumentingAgents.trackingTimelineAgent())
        timelineAgent->timeEnd(label);
}

void InspectorInstrumentation::consoleTimeStampImpl(InstrumentingAgents& instrumentingAgents, Ref<ScriptArguments>&& arguments)
{
    if (CheckedPtr timelineAgent = instrumentingAgents.trackingTimelineAgent()) {
        String message;
        Ref { WTF::move(arguments) }->getFirstArgumentAsString(message);
        timelineAgent->didTimeStamp(message);
     }
}

void InspectorInstrumentation::startProfilingImpl(InstrumentingAgents& instrumentingAgents, const String& title)
{
    if (CheckedPtr timelineAgent = instrumentingAgents.enabledTimelineAgent())
        timelineAgent->startFromConsole(title);
}

void InspectorInstrumentation::stopProfilingImpl(InstrumentingAgents& instrumentingAgents, const String& title)
{
    if (CheckedPtr timelineAgent = instrumentingAgents.enabledTimelineAgent())
        timelineAgent->stopFromConsole(title);
}

void InspectorInstrumentation::performanceMarkImpl(InstrumentingAgents& instrumentingAgents, const String& label, std::optional<MonotonicTime> timestamp)
{
    if (CheckedPtr timelineAgent = instrumentingAgents.trackingTimelineAgent())
        timelineAgent->didPerformanceMark(label, timestamp);
}

void InspectorInstrumentation::performanceMeasureImpl(InstrumentingAgents& instrumentingAgents, PerformanceMeasure& entry, MonotonicTime startTime, MonotonicTime endTime, JSC::JSGlobalObject& globalObject)
{
    if (CheckedPtr timelineAgent = instrumentingAgents.trackingTimelineAgent())
        timelineAgent->performanceMeasure(entry, startTime, endTime, globalObject);
}

void InspectorInstrumentation::didEnqueueFirstContentfulPaintImpl(InstrumentingAgents& instrumentingAgents)
{
    withTrackingPageOrFrameTimelineAgent(instrumentingAgents, [](auto& timelineAgent) {
        timelineAgent.didEnqueueFirstContentfulPaint();
    });
}

void InspectorInstrumentation::didEnqueueLargestContentfulPaintImpl(InstrumentingAgents& instrumentingAgents, const LargestContentfulPaint& entry)
{
    withTrackingPageOrFrameTimelineAgent(instrumentingAgents, [&](auto& timelineAgent) {
        timelineAgent.didEnqueueLargestContentfulPaint(protect(entry.element()), entry.size());
    });
}

void InspectorInstrumentation::consoleStartRecordingCanvasImpl(InstrumentingAgents& instrumentingAgents, CanvasRenderingContext& context, JSC::JSGlobalObject& exec, JSC::JSObject* options)
{
    if (CheckedPtr canvasAgent = instrumentingAgents.enabledCanvasAgent())
        canvasAgent->consoleStartRecordingCanvas(context, exec, options);
}

#if ENABLE(WEBGPU)
void InspectorInstrumentation::consoleStartRecordingCanvasImpl(InstrumentingAgents& instrumentingAgents, GPUDevice& device, JSC::JSGlobalObject& exec, JSC::JSObject* options)
{
    if (CheckedPtr canvasAgent = instrumentingAgents.enabledCanvasAgent())
        canvasAgent->consoleStartRecordingCanvas(device, exec, options);
}
#endif

void InspectorInstrumentation::consoleStopRecordingCanvasImpl(InstrumentingAgents& instrumentingAgents, CanvasRenderingContext& context)
{
    if (CheckedPtr canvasAgent = instrumentingAgents.enabledCanvasAgent())
        canvasAgent->consoleStopRecordingCanvas(context);
}

#if ENABLE(WEBGPU)
void InspectorInstrumentation::consoleStopRecordingCanvasImpl(InstrumentingAgents& instrumentingAgents, GPUDevice& device)
{
    if (CheckedPtr canvasAgent = instrumentingAgents.enabledCanvasAgent())
        canvasAgent->consoleStopRecordingCanvas(device);
}
#endif

void InspectorInstrumentation::didDispatchDOMStorageEventImpl(InstrumentingAgents& instrumentingAgents, Page& page, const String& key, const String& oldValue, const String& newValue, StorageType storageType, const SecurityOrigin& securityOrigin)
{
    // Notify at most one agent: same-origin frames share a StorageArea, and the frontend keys
    // DOMStorageObject on the StorageId alone.
    CheckedPtr<FrameDOMStorageAgent> frameDOMStorageAgent;
    page.forEachLocalFrame([&](LocalFrame& frame) {
        if (frameDOMStorageAgent)
            return;

        RefPtr document = frame.document();
        if (!document || !document->securityOrigin().equal(securityOrigin))
            return;

        frameDOMStorageAgent = frame.inspectorController().instrumentingAgents().enabledFrameDOMStorageAgent();
    });

    if (frameDOMStorageAgent) {
        frameDOMStorageAgent->didDispatchDOMStorageEvent(key, oldValue, newValue, storageType, securityOrigin);
        return;
    }

    if (CheckedPtr domStorageAgent = instrumentingAgents.enabledDOMStorageAgent())
        domStorageAgent->didDispatchDOMStorageEvent(key, oldValue, newValue, storageType, securityOrigin);
}

String InspectorInstrumentation::workerBootstrapScriptImpl(InstrumentingAgents& instrumentingAgents)
{
    if (CheckedPtr workerAgent = instrumentingAgents.persistentWorkerAgent())
        return workerAgent->bootstrapScript();
    return { };
}

bool InspectorInstrumentation::shouldWaitForDebuggerOnStartImpl(InstrumentingAgents& instrumentingAgents)
{
    if (CheckedPtr workerAgent = instrumentingAgents.persistentWorkerAgent())
        return workerAgent->shouldWaitForDebuggerOnStart();
    return false;
}

void InspectorInstrumentation::workerStartedImpl(InstrumentingAgents& instrumentingAgents, WorkerInspectorProxy& proxy)
{
    if (CheckedPtr workerAgent = instrumentingAgents.persistentWorkerAgent())
        workerAgent->workerStarted(proxy);
}

void InspectorInstrumentation::workerTerminatedImpl(InstrumentingAgents& instrumentingAgents, WorkerInspectorProxy& proxy)
{
    if (CheckedPtr workerAgent = instrumentingAgents.persistentWorkerAgent())
        workerAgent->workerTerminated(proxy);
}

void InspectorInstrumentation::didCreateWebSocketImpl(InstrumentingAgents& instrumentingAgents, WebSocketChannelIdentifier identifier, const URL& requestURL)
{
    if (CheckedPtr networkAgent = instrumentingAgents.enabledNetworkAgent())
        networkAgent->didCreateWebSocket(identifier, requestURL);
    if (CheckedPtr networkProxy = instrumentingAgents.enabledNetworkProxy())
        networkProxy->didCreateWebSocket(identifier, requestURL);
}

void InspectorInstrumentation::willSendWebSocketHandshakeRequestImpl(InstrumentingAgents& instrumentingAgents, WebSocketChannelIdentifier identifier, ResourceRequest& request)
{
    if (CheckedPtr networkAgent = instrumentingAgents.enabledNetworkAgent())
        networkAgent->willSendWebSocketHandshakeRequest(identifier, request);
    if (CheckedPtr networkProxy = instrumentingAgents.enabledNetworkProxy())
        networkProxy->willSendWebSocketHandshakeRequest(identifier, request);
}

void InspectorInstrumentation::didSendWebSocketHandshakeRequestImpl(InstrumentingAgents& instrumentingAgents, WebSocketChannelIdentifier identifier, const ResourceRequest& request)
{
    if (CheckedPtr networkAgent = instrumentingAgents.enabledNetworkAgent())
        networkAgent->didSendWebSocketHandshakeRequest(identifier, request);
    if (CheckedPtr networkProxy = instrumentingAgents.enabledNetworkProxy())
        networkProxy->didSendWebSocketHandshakeRequest(identifier, request);
}

void InspectorInstrumentation::didReceiveWebSocketHandshakeResponseImpl(InstrumentingAgents& instrumentingAgents, WebSocketChannelIdentifier identifier, const ResourceResponse& response)
{
    if (CheckedPtr networkAgent = instrumentingAgents.enabledNetworkAgent())
        networkAgent->didReceiveWebSocketHandshakeResponse(identifier, response);
    if (CheckedPtr networkProxy = instrumentingAgents.enabledNetworkProxy())
        networkProxy->didReceiveWebSocketHandshakeResponse(identifier, response);
}

void InspectorInstrumentation::didCloseWebSocketImpl(InstrumentingAgents& instrumentingAgents, WebSocketChannelIdentifier identifier)
{
    if (CheckedPtr networkAgent = instrumentingAgents.enabledNetworkAgent())
        networkAgent->didCloseWebSocket(identifier);
    if (CheckedPtr networkProxy = instrumentingAgents.enabledNetworkProxy())
        networkProxy->didCloseWebSocket(identifier);
}

void InspectorInstrumentation::didReceiveWebSocketFrameImpl(InstrumentingAgents& instrumentingAgents, WebSocketChannelIdentifier identifier, const WebSocketFrame& frame)
{
    if (CheckedPtr networkAgent = instrumentingAgents.enabledNetworkAgent())
        networkAgent->didReceiveWebSocketFrame(identifier, frame);
    if (CheckedPtr networkProxy = instrumentingAgents.enabledNetworkProxy())
        networkProxy->didReceiveWebSocketFrame(identifier, frame);
}

void InspectorInstrumentation::didReceiveWebSocketFrameErrorImpl(InstrumentingAgents& instrumentingAgents, WebSocketChannelIdentifier identifier, const String& errorMessage)
{
    if (CheckedPtr networkAgent = instrumentingAgents.enabledNetworkAgent())
        networkAgent->didReceiveWebSocketFrameError(identifier, errorMessage);
    if (CheckedPtr networkProxy = instrumentingAgents.enabledNetworkProxy())
        networkProxy->didReceiveWebSocketFrameError(identifier, errorMessage);
}

void InspectorInstrumentation::didSendWebSocketFrameImpl(InstrumentingAgents& instrumentingAgents, WebSocketChannelIdentifier identifier, const WebSocketFrame& frame)
{
    if (CheckedPtr networkAgent = instrumentingAgents.enabledNetworkAgent())
        networkAgent->didSendWebSocketFrame(identifier, frame);
    if (CheckedPtr networkProxy = instrumentingAgents.enabledNetworkProxy())
        networkProxy->didSendWebSocketFrame(identifier, frame);
}

void InspectorInstrumentation::didChangeCSSCanvasClientNodesImpl(InstrumentingAgents& instrumentingAgents, CanvasBase& canvasBase)
{
    RefPtr<InstrumentingAgents> agents = &instrumentingAgents;

#if ENABLE(WEBGPU)
    if (RefPtr gpuCanvasContext = dynamicDowncast<GPUCanvasContext>(canvasBase.renderingContext())) {
        RefPtr device = gpuCanvasContext->device();
        if (!device)
            return;

        agents = InspectorInstrumentation::instrumentingAgents(protect(device->scriptExecutionContext()));
        if (!agents)
            return;
    }
#endif

    if (CheckedPtr frameCanvasAgent = agents->enabledFrameCanvasAgent())
        frameCanvasAgent->didChangeCSSCanvasClientNodes(canvasBase);
    else if (CheckedPtr pageCanvasAgent = agents->enabledPageCanvasAgent())
        pageCanvasAgent->didChangeCSSCanvasClientNodes(canvasBase);
}

void InspectorInstrumentation::didCreateCanvasRenderingContextImpl(InstrumentingAgents& instrumentingAgents, CanvasRenderingContext& context)
{
    if (CheckedPtr canvasAgent = instrumentingAgents.enabledCanvasAgent())
        canvasAgent->didCreateCanvasRenderingContext(context);
}

void InspectorInstrumentation::didChangeCanvasSizeImpl(InstrumentingAgents& instrumentingAgents, CanvasRenderingContext& context)
{
    CheckedPtr<InspectorCanvasAgent> canvasAgent;

#if ENABLE(WEBGPU)
    if (RefPtr gpuCanvasContext = dynamicDowncast<GPUCanvasContext>(context)) {
        RefPtr device = gpuCanvasContext->device();
        if (!device)
            return;

        RefPtr agents = InspectorInstrumentation::instrumentingAgents(protect(device->scriptExecutionContext()));
        if (!agents)
            return;

        canvasAgent = agents->enabledCanvasAgent();
    } else
#endif
        canvasAgent = instrumentingAgents.enabledCanvasAgent();

    if (canvasAgent)
        canvasAgent->didChangeCanvasSize(context);
}

void InspectorInstrumentation::didChangeCanvasMemoryImpl(InstrumentingAgents& instrumentingAgents, const CanvasRenderingContext& context)
{
    if (CheckedPtr canvasAgent = instrumentingAgents.enabledCanvasAgent())
        canvasAgent->didChangeCanvasMemory(context);
}

void InspectorInstrumentation::didFinishRecordingCanvasFrameImpl(InstrumentingAgents& instrumentingAgents, CanvasRenderingContext& context, bool forceDispatch)
{
    if (CheckedPtr canvasAgent = instrumentingAgents.enabledCanvasAgent())
        canvasAgent->didFinishRecordingCanvasFrame(context, forceDispatch);
}

#if ENABLE(WEBGL)
void InspectorInstrumentation::didEnableExtensionImpl(InstrumentingAgents& instrumentingAgents, WebGLRenderingContextBase& contextWebGLBase, const String& extension)
{
    if (CheckedPtr canvasAgent = instrumentingAgents.enabledCanvasAgent())
        canvasAgent->didEnableExtension(contextWebGLBase, extension);
}

void InspectorInstrumentation::willDestroyWebGLProgram(WebGLProgram& program)
{
    FAST_RETURN_IF_NO_FRONTENDS(void());
    if (RefPtr agents = instrumentingAgents(protect(program.scriptExecutionContext()).get()))
        willDestroyWebGLProgramImpl(*agents, program);
}

void InspectorInstrumentation::didCreateWebGLProgramImpl(InstrumentingAgents& instrumentingAgents, WebGLRenderingContextBase& contextWebGLBase, WebGLProgram& program)
{
    if (CheckedPtr canvasAgent = instrumentingAgents.enabledCanvasAgent())
        canvasAgent->didCreateWebGLProgram(contextWebGLBase, program);
}

void InspectorInstrumentation::willDestroyWebGLProgramImpl(InstrumentingAgents& instrumentingAgents, WebGLProgram& program)
{
    if (CheckedPtr canvasAgent = instrumentingAgents.enabledCanvasAgent())
        canvasAgent->willDestroyWebGLProgram(program);
}

bool InspectorInstrumentation::isWebGLProgramDisabledImpl(InstrumentingAgents& instrumentingAgents, WebGLProgram& program)
{
    if (CheckedPtr canvasAgent = instrumentingAgents.enabledCanvasAgent())
        return canvasAgent->isWebGLProgramDisabled(program);
    return false;
}

bool InspectorInstrumentation::isWebGLProgramHighlightedImpl(InstrumentingAgents& instrumentingAgents, WebGLProgram& program)
{
    if (CheckedPtr canvasAgent = instrumentingAgents.enabledCanvasAgent())
        return canvasAgent->isWebGLProgramHighlighted(program);
    return false;
}
#endif

#if ENABLE(WEBGPU)
void InspectorInstrumentation::didCreateWebGPUDeviceImpl(InstrumentingAgents& instrumentingAgents, GPUDevice& device)
{
    if (CheckedPtr canvasAgent = instrumentingAgents.enabledCanvasAgent())
        canvasAgent->didCreateWebGPUDevice(device);
}

void InspectorInstrumentation::willDestroyWebGPUDeviceImpl(InstrumentingAgents& instrumentingAgents, GPUDevice& device)
{
    if (CheckedPtr canvasAgent = instrumentingAgents.enabledCanvasAgent())
        canvasAgent->willDestroyWebGPUDevice(device);
}

void InspectorInstrumentation::didChangeWebGPUDeviceLabelImpl(InstrumentingAgents& instrumentingAgents, GPUDevice& device)
{
    if (CheckedPtr canvasAgent = instrumentingAgents.enabledCanvasAgent())
        canvasAgent->didChangeWebGPUDeviceLabel(device);
}

void InspectorInstrumentation::didChangeGPUDeviceClientNodesImpl(InstrumentingAgents& instrumentingAgents, GPUDevice& device)
{
    if (CheckedPtr canvasAgent = instrumentingAgents.enabledCanvasAgent())
        canvasAgent->didChangeGPUDeviceClientNodes(device);
}

void InspectorInstrumentation::didChangeWebGPUMemoryImpl(InstrumentingAgents& instrumentingAgents, GPUDevice& device)
{
    if (CheckedPtr canvasAgent = instrumentingAgents.enabledCanvasAgent())
        canvasAgent->didChangeWebGPUMemory(device);
}

void InspectorInstrumentation::didCreateWebGPUComputePipelineImpl(InstrumentingAgents& instrumentingAgents, GPUDevice& device, GPUComputePipeline& pipeline)
{
    if (CheckedPtr canvasAgent = instrumentingAgents.enabledCanvasAgent())
        canvasAgent->didCreateWebGPUComputePipeline(device, pipeline);
}

void InspectorInstrumentation::willDestroyWebGPUComputePipelineImpl(InstrumentingAgents& instrumentingAgents, GPUComputePipeline& pipeline)
{
    if (CheckedPtr canvasAgent = instrumentingAgents.enabledCanvasAgent())
        canvasAgent->willDestroyWebGPUComputePipeline(pipeline);
}

void InspectorInstrumentation::didChangeWebGPUComputePipelineLabelImpl(InstrumentingAgents& instrumentingAgents, GPUComputePipeline& pipeline)
{
    if (CheckedPtr canvasAgent = instrumentingAgents.enabledCanvasAgent())
        canvasAgent->didChangeWebGPUComputePipelineLabel(pipeline);
}

void InspectorInstrumentation::didCreateWebGPURenderPipelineImpl(InstrumentingAgents& instrumentingAgents, GPUDevice& device, GPURenderPipeline& pipeline)
{
    if (CheckedPtr canvasAgent = instrumentingAgents.enabledCanvasAgent())
        canvasAgent->didCreateWebGPURenderPipeline(device, pipeline);
}

void InspectorInstrumentation::willDestroyWebGPURenderPipelineImpl(InstrumentingAgents& instrumentingAgents, GPURenderPipeline& pipeline)
{
    if (CheckedPtr canvasAgent = instrumentingAgents.enabledCanvasAgent())
        canvasAgent->willDestroyWebGPURenderPipeline(pipeline);
}

void InspectorInstrumentation::didChangeWebGPURenderPipelineLabelImpl(InstrumentingAgents& instrumentingAgents, GPURenderPipeline& pipeline)
{
    if (CheckedPtr canvasAgent = instrumentingAgents.enabledCanvasAgent())
        canvasAgent->didChangeWebGPURenderPipelineLabel(pipeline);
}

bool InspectorInstrumentation::isWebGPURenderPipelineDisabledImpl(InstrumentingAgents& instrumentingAgents, GPURenderPipeline& pipeline)
{
    if (CheckedPtr canvasAgent = instrumentingAgents.enabledCanvasAgent())
        return canvasAgent->isWebGPURenderPipelineDisabled(pipeline);
    return false;
}

RefPtr<WebGPU::RenderPipeline> InspectorInstrumentation::renderPipelineForWebGPUHighlightingImpl(InstrumentingAgents& instrumentingAgents, GPURenderPipeline& pipeline, unsigned canvasColorAttachmentMask)
{
    if (CheckedPtr canvasAgent = instrumentingAgents.enabledCanvasAgent())
        return canvasAgent->renderPipelineForWebGPUHighlighting(pipeline, canvasColorAttachmentMask);
    return nullptr;
}
#endif // ENABLE(WEBGPU)

void InspectorInstrumentation::willApplyKeyframeEffectImpl(InstrumentingAgents& instrumentingAgents, const Styleable& target, KeyframeEffect& effect, const ComputedEffectTiming& computedTiming)
{
    if (CheckedPtr animationAgent = instrumentingAgents.trackingAnimationAgent())
        animationAgent->willApplyKeyframeEffect(target, effect, computedTiming);
}

void InspectorInstrumentation::didChangeStyleOriginatedAnimationPhaseImpl(InstrumentingAgents& instrumentingAgents, StyleOriginatedAnimation& animation, AnimationEffectPhase previousPhase, AnimationEffectPhase phase)
{
    if (CheckedPtr animationAgent = instrumentingAgents.trackingAnimationAgent())
        animationAgent->didChangeStyleOriginatedAnimationPhase(animation, previousPhase, phase);
}

void InspectorInstrumentation::willDestroyStyleOriginatedAnimationImpl(InstrumentingAgents& instrumentingAgents, StyleOriginatedAnimation& animation)
{
    if (CheckedPtr animationAgent = instrumentingAgents.trackingAnimationAgent())
        animationAgent->willDestroyStyleOriginatedAnimation(animation);
}

void InspectorInstrumentation::didChangeWebAnimationNameImpl(InstrumentingAgents& instrumentingAgents, WebAnimation& animation)
{
    if (CheckedPtr animationAgent = instrumentingAgents.enabledAnimationAgent())
        animationAgent->didChangeWebAnimationName(animation);
}

void InspectorInstrumentation::didSetWebAnimationEffectImpl(InstrumentingAgents& instrumentingAgents, WebAnimation& animation)
{
    CheckedPtr enabledAgent = instrumentingAgents.enabledAnimationAgent();
    if (enabledAgent)
        enabledAgent->didSetWebAnimationEffect(animation);
    if (CheckedPtr trackingAgent = instrumentingAgents.trackingAnimationAgent(); trackingAgent && trackingAgent != enabledAgent)
        trackingAgent->didSetWebAnimationEffect(animation);
}

void InspectorInstrumentation::didChangeWebAnimationEffectTimingImpl(InstrumentingAgents& instrumentingAgents, WebAnimation& animation)
{
    if (CheckedPtr animationAgent = instrumentingAgents.enabledAnimationAgent())
        animationAgent->didChangeWebAnimationEffectTiming(animation);
}

void InspectorInstrumentation::didChangeWebAnimationEffectTargetImpl(InstrumentingAgents& instrumentingAgents, WebAnimation& animation)
{
    if (CheckedPtr animationAgent = instrumentingAgents.enabledAnimationAgent())
        animationAgent->didChangeWebAnimationEffectTarget(animation);
}

void InspectorInstrumentation::didCreateWebAnimationImpl(InstrumentingAgents& instrumentingAgents, WebAnimation& animation)
{
    if (CheckedPtr animationAgent = instrumentingAgents.enabledAnimationAgent())
        animationAgent->didCreateWebAnimation(animation);
}

void InspectorInstrumentation::willDestroyWebAnimationImpl(InstrumentingAgents& instrumentingAgents, WebAnimation& animation)
{
    CheckedPtr enabledAgent = instrumentingAgents.enabledAnimationAgent();
    if (enabledAgent)
        enabledAgent->willDestroyWebAnimation(animation);
    if (CheckedPtr trackingAgent = instrumentingAgents.trackingAnimationAgent(); trackingAgent && trackingAgent != enabledAgent)
        trackingAgent->willDestroyWebAnimation(animation);
}

#if ENABLE(RESOURCE_USAGE)
void InspectorInstrumentation::didHandleMemoryPressureImpl(InstrumentingAgents& instrumentingAgents, Page& page, Critical critical)
{
    if (CheckedPtr memoryAgent = instrumentingAgents.enabledMemoryAgent())
        memoryAgent->didHandleMemoryPressure(critical);

    // Under Site Isolation, frames have their own Memory agents, also in processes without the page target. A
    // frame's slot does not fall back to the page's agent, so each enabled agent reports once.
    if (!page.settings().siteIsolationEnabled())
        return;

    page.forEachLocalFrame([&](LocalFrame& frame) {
        if (CheckedPtr memoryAgent = frame.inspectorController().instrumentingAgents().enabledMemoryAgent())
            memoryAgent->didHandleMemoryPressure(critical);
    });
}
#endif

bool InspectorInstrumentation::consoleAgentEnabled(ScriptExecutionContext* scriptExecutionContext)
{
    FAST_RETURN_IF_NO_FRONTENDS(false);
    if (RefPtr agents = instrumentingAgents(scriptExecutionContext)) {
        if (auto* webConsoleAgent = agents->webConsoleAgent())
            return webConsoleAgent->enabled();
    }
    return false;
}

bool InspectorInstrumentation::timelineAgentTracking(ScriptExecutionContext* scriptExecutionContext)
{
    FAST_RETURN_IF_NO_FRONTENDS(false);
    if (RefPtr agents = instrumentingAgents(scriptExecutionContext))
        return agents->trackingTimelineAgent();
    return false;
}

void InspectorInstrumentation::didRequestAnimationFrameImpl(InstrumentingAgents& instrumentingAgents, int callbackId, ScriptExecutionContext& scriptExecutionContext)
{
    if (CheckedPtr webDebuggerAgent = instrumentingAgents.enabledWebDebuggerAgent()) {
        if (auto* globalObject = scriptExecutionContext.globalObject())
            webDebuggerAgent->didRequestAnimationFrame(callbackId, *globalObject);
    }
    if (CheckedPtr timelineAgent = instrumentingAgents.trackingTimelineAgent())
        timelineAgent->didRequestAnimationFrame(callbackId);
}

void InspectorInstrumentation::didCancelAnimationFrameImpl(InstrumentingAgents& instrumentingAgents, int callbackId)
{
    if (CheckedPtr webDebuggerAgent = instrumentingAgents.enabledWebDebuggerAgent())
        webDebuggerAgent->didCancelAnimationFrame(callbackId);
    if (CheckedPtr timelineAgent = instrumentingAgents.trackingTimelineAgent())
        timelineAgent->didCancelAnimationFrame(callbackId);
}

void InspectorInstrumentation::willFireAnimationFrameImpl(InstrumentingAgents& instrumentingAgents, int callbackId)
{
    CheckedPtr webDebuggerAgent = instrumentingAgents.enabledWebDebuggerAgent();
    if (webDebuggerAgent)
        webDebuggerAgent->willFireAnimationFrame(callbackId);
    if (CheckedPtr domDebuggerAgent = instrumentingAgents.enabledDOMDebuggerAgent())
        domDebuggerAgent->willFireAnimationFrame(webDebuggerAgent.get());
    if (CheckedPtr timelineAgent = instrumentingAgents.trackingTimelineAgent())
        timelineAgent->willFireAnimationFrame(callbackId);
}

void InspectorInstrumentation::didFireAnimationFrameImpl(InstrumentingAgents& instrumentingAgents, int callbackId)
{
    CheckedPtr webDebuggerAgent = instrumentingAgents.enabledWebDebuggerAgent();
    if (webDebuggerAgent)
        webDebuggerAgent->didFireAnimationFrame(callbackId);
    if (CheckedPtr domDebuggerAgent = instrumentingAgents.enabledDOMDebuggerAgent())
        domDebuggerAgent->didFireAnimationFrame(webDebuggerAgent.get());
    if (CheckedPtr timelineAgent = instrumentingAgents.trackingTimelineAgent())
        timelineAgent->didFireAnimationFrame();
}

void InspectorInstrumentation::willFireObserverCallbackImpl(InstrumentingAgents& instrumentingAgents, const String& callbackType)
{
    if (CheckedPtr timelineAgent = instrumentingAgents.trackingTimelineAgent())
        timelineAgent->willFireObserverCallback(callbackType);
}

void InspectorInstrumentation::didFireObserverCallbackImpl(InstrumentingAgents& instrumentingAgents)
{
    if (CheckedPtr timelineAgent = instrumentingAgents.trackingTimelineAgent())
        timelineAgent->didFireObserverCallback();
}

void InspectorInstrumentation::registerInstrumentingAgents(InstrumentingAgents& instrumentingAgents)
{
    instrumentingAgentsSet().add(&instrumentingAgents);
}

void InspectorInstrumentation::unregisterInstrumentingAgents(InstrumentingAgents& instrumentingAgents)
{
    instrumentingAgentsSet().remove(&instrumentingAgents);
}

InstrumentingAgents& InspectorInstrumentation::instrumentingAgents(const RenderObject& renderer)
{
    return instrumentingAgents(renderer.frame());
}

void InspectorInstrumentation::layerTreeDidChangeImpl(InstrumentingAgents& instrumentingAgents)
{
    if (CheckedPtr frameLayerTreeAgent = instrumentingAgents.enabledFrameLayerTreeAgent())
        frameLayerTreeAgent->layerTreeDidChange();
    if (CheckedPtr layerTreeAgent = instrumentingAgents.enabledLayerTreeAgent())
        layerTreeAgent->layerTreeDidChange();
}

void InspectorInstrumentation::renderLayerDestroyedImpl(InstrumentingAgents& instrumentingAgents, const RenderLayer& renderLayer)
{
    if (CheckedPtr frameLayerTreeAgent = instrumentingAgents.enabledFrameLayerTreeAgent())
        frameLayerTreeAgent->renderLayerDestroyed(renderLayer);
    if (CheckedPtr layerTreeAgent = instrumentingAgents.enabledLayerTreeAgent())
        layerTreeAgent->renderLayerDestroyed(renderLayer);
}

InstrumentingAgents& InspectorInstrumentation::instrumentingAgents(WorkerOrWorkletGlobalScope& globalScope)
{
    return globalScope.inspectorController().m_instrumentingAgents;
}

InstrumentingAgents& InspectorInstrumentation::instrumentingAgents(ServiceWorkerGlobalScope& globalScope)
{
    return globalScope.inspectorController().m_instrumentingAgents;
}

InstrumentingAgents& InspectorInstrumentation::instrumentingAgents(const LocalFrameView& frameView)
{
    return instrumentingAgents(frameView.frame());
}

InstrumentingAgents& InspectorInstrumentation::instrumentingAgents(const LocalFrame& frame)
{
    return frame.inspectorController().m_instrumentingAgents.get();
}

InstrumentingAgents* InspectorInstrumentation::instrumentingAgents(Document& document)
{
    if (document.isInDestructor())
        return nullptr;

    Page* page = document.page();
    if (!page && document.templateDocumentHost())
        page = document.templateDocumentHost()->page();
    return instrumentingAgents(page);
}

// Unlike instrumentingAgents(Document&), prefers the document's frame, whose own agents report its records
// under Site Isolation. A document without a frame has no page, except a template document, which uses its
// host's page.
InstrumentingAgents* InspectorInstrumentation::instrumentingAgentsForFrameOrPage(Document& document)
{
    if (RefPtr frame = document.frame())
        return &instrumentingAgents(*frame);
    return instrumentingAgents(document);
}

// A WebSocket's hooks resolve through its document's frame: under Site Isolation the FrameNetworkAgentProxy
// that reports the socket is registered on the frame's InstrumentingAgents.
InstrumentingAgents* InspectorInstrumentation::instrumentingAgentsForWebSocket(Document* document)
{
    return document ? instrumentingAgentsForFrameOrPage(*document) : nullptr;
}

// Resolves through the animation's context, like the other animation hooks, rather than through the target
// element's document, so that every tracking hook for an animation reaches the same agent even after the
// element moves to another document.
InstrumentingAgents* InspectorInstrumentation::instrumentingAgentsForAnimationOf(KeyframeEffect& effect)
{
    RefPtr animation = effect.animation();
    if (!animation)
        return nullptr;
    return instrumentingAgents(protect(animation->scriptExecutionContext()));
}

InstrumentingAgents& InspectorInstrumentation::instrumentingAgents(Page& page)
{
    ASSERT_WITH_SECURITY_IMPLICATION(isMainThread());
    return page.inspectorController().m_instrumentingAgents.get();
}

InstrumentingAgents* InspectorInstrumentation::instrumentingAgents(ScriptExecutionContext& context)
{
    if (context.isInDestructor())
        return nullptr;

    // Using RefPtr makes us hit the m_inRemovedLastRefFunction assert.
    if (WeakPtr document = dynamicDowncast<Document>(context)) {
        if (auto* frame = document->frame())
            return &instrumentingAgents(*frame);
        return instrumentingAgents(document->page());
    }
    if (auto* workerOrWorkletGlobal = dynamicDowncast<WorkerOrWorkletGlobalScope>(context))
        return &instrumentingAgents(*workerOrWorkletGlobal);
    return nullptr;
}

} // namespace WebCore
