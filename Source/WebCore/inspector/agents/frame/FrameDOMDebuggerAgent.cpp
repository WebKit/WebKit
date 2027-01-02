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
#include "FrameDOMDebuggerAgent.h"

#include "CommonVM.h"
#include "Document.h"
#include "Element.h"
#include "FrameDOMAgent.h"
#include "FrameDebuggerAgent.h"
#include "FrameDestructionObserverInlines.h"
#include "FrameInlines.h"
#include "FrameInspectorController.h"
#include "HTMLFrameOwnerElement.h"
#include "InspectorDOMAgent.h"
#include "InspectorIdentifierRegistry.h"
#include "InstrumentingAgents.h"
#include "JSDOMWindowBase.h"
#include "JSWindowProxy.h"
#include "LocalFrame.h"
#include "LocalFrameInlines.h"
#include "NodeDocument.h"
#include "WindowProxy.h"
#include <JavaScriptCore/CallFrameInlines.h>
#include <JavaScriptCore/CodeBlock.h>
#include <JavaScriptCore/Debugger.h>
#include <JavaScriptCore/InspectorFrontendDispatchers.h>
#include <JavaScriptCore/InspectorProtocolObjects.h>
#include <JavaScriptCore/StackVisitor.h>
#include <JavaScriptCore/VM.h>
#include <wtf/TZoneMallocInlines.h>

namespace WebCore {

using namespace Inspector;

WTF_MAKE_TZONE_ALLOCATED_IMPL(FrameDOMDebuggerAgent);

NODELETE static Document* hostDocumentForNode(Node& node)
{
    auto& document = node.document();
    if (auto* templateHost = document.templateDocumentHost())
        return templateHost->isInDestructor() ? nullptr : templateHost;
    return document.isInDestructor() ? nullptr : &document;
}

NODELETE static LocalFrame* hostFrameForNode(Node& node)
{
    if (auto* document = hostDocumentForNode(node))
        return document->frame();
    return nullptr;
}

NODELETE static bool isInInnerSubtree(Node& root, Node& candidate)
{
    for (CheckedPtr current = &candidate; current; current = InspectorDOMAgent::innerParentNode(current.get())) {
        if (current == &root)
            return true;
    }
    return false;
}

static bool isInLocalFrameSubtree(LocalFrame& frame, LocalFrame& root)
{
    for (RefPtr current = &frame; current; current = dynamicDowncast<LocalFrame>(current->tree().parent())) {
        if (current == &root)
            return true;
    }
    return false;
}

template<typename Callback>
static void forEachLocalAncestorFrame(LocalFrame& startFrame, NOESCAPE const Callback& callback)
{
    for (RefPtr frame = &startFrame; frame; frame = dynamicDowncast<LocalFrame>(frame->tree().parent())) {
        if (callback(*frame) == IterationStatus::Done)
            return;
    }
}

template<typename Callback>
static void forEachLocalDescendantFrame(LocalFrame& rootFrame, NOESCAPE const Callback& callback)
{
    Vector<Ref<LocalFrame>> stack;
    for (RefPtr child = rootFrame.tree().firstChild(); child; child = child->tree().nextSibling()) {
        if (RefPtr localChild = dynamicDowncast<LocalFrame>(child))
            stack.append(localChild.releaseNonNull());
    }

    while (!stack.isEmpty()) {
        Ref frame = stack.takeLast();
        callback(frame.get());
        for (RefPtr child = frame->tree().firstChild(); child; child = child->tree().nextSibling()) {
            if (RefPtr localChild = dynamicDowncast<LocalFrame>(child))
                stack.append(localChild.releaseNonNull());
        }
    }
}

template<typename Callback>
static void forEachLocalAncestorAndDescendantFrame(LocalFrame& frame, NOESCAPE const Callback& callback)
{
    forEachLocalAncestorFrame(frame, [&](LocalFrame& currentFrame) {
        callback(currentFrame);
        return IterationStatus::Continue;
    });
    forEachLocalDescendantFrame(frame, callback);
}

// The debugger pauses on the top call frame and shows the first frame with script.
// Script of another same-process frame can mutate this frame's nodes directly (leaving its own frame
// on top) or via a DOM method in the node's realm (leaving its script below the native frame).
// Pause on the FrameDebuggerAgent attached to the top call frame so debugger assertions and
// InjectedScript ownership hold, provided the running script also has an attached debugger.
static CheckedPtr<FrameDebuggerAgent> pausingDebuggerAgentForRunningScript(JSC::VM& vm)
{
    auto* topCallFrame = vm.topCallFrame;
    if (!topCallFrame)
        return nullptr;

    auto* topGlobalObject = topCallFrame->lexicalGlobalObject(vm);
    auto* window = dynamicDowncast<JSDOMWindowBase>(topGlobalObject);
    RefPtr topFrame = window ? dynamicDowncast<LocalFrame>(protect(window->proxy().wrapped())->frame()) : nullptr;
    if (!topFrame)
        return nullptr;

    auto* topDebugger = topFrame->inspectorController().debugger();
    if (!topDebugger || !topDebugger->isAttached(topGlobalObject))
        return nullptr;

    bool scriptHasAttachedDebugger = false;
    JSC::StackVisitor::visit(topCallFrame, vm, [&](auto& visitor) {
        if (!visitor->codeBlock())
            return IterationStatus::Continue;
        auto* scriptGlobalObject = visitor->codeBlock()->globalObject();
        scriptHasAttachedDebugger = scriptGlobalObject && scriptGlobalObject->debugger();
        return IterationStatus::Done;
    });
    if (!scriptHasAttachedDebugger)
        return nullptr;

    return topFrame->inspectorController().instrumentingAgents().enabledFrameDebuggerAgent();
}

FrameDOMDebuggerAgent::FrameDOMDebuggerAgent(FrameAgentContext& context, InspectorDebuggerAgent* debuggerAgent)
    : InspectorDOMDebuggerAgent(context, debuggerAgent)
    , m_inspectedFrame(context.inspectedFrame)
{
}

FrameDOMDebuggerAgent::~FrameDOMDebuggerAgent() = default;

void FrameDOMDebuggerAgent::enable()
{
    protect(m_instrumentingAgents)->setEnabledFrameDOMDebuggerAgent(this);

    InspectorDOMDebuggerAgent::enable();
}

void FrameDOMDebuggerAgent::disable()
{
    protect(m_instrumentingAgents)->setEnabledFrameDOMDebuggerAgent(nullptr);

    clearDOMBreakpoints();

    InspectorDOMDebuggerAgent::disable();
}

FrameDOMDebuggerAgent::DOMBreakpointMap& FrameDOMDebuggerAgent::domBreakpoints(Inspector::Protocol::DOMDebugger::DOMBreakpointType type)
{
    switch (type) {
    case Inspector::Protocol::DOMDebugger::DOMBreakpointType::SubtreeModified:
        return m_subtreeModifiedBreakpoints;
    case Inspector::Protocol::DOMDebugger::DOMBreakpointType::AttributeModified:
        return m_attributeModifiedBreakpoints;
    case Inspector::Protocol::DOMDebugger::DOMBreakpointType::NodeRemoved:
        return m_nodeRemovedBreakpoints;
    }

    RELEASE_ASSERT_NOT_REACHED();
}

void FrameDOMDebuggerAgent::clearDOMBreakpoints()
{
    m_subtreeModifiedBreakpoints.clear();
    m_attributeModifiedBreakpoints.clear();
    m_nodeRemovedBreakpoints.clear();
}

bool FrameDOMDebuggerAgent::isNodeInInspectedFrameTree(Node& node) const
{
    RefPtr document = hostDocumentForNode(node);
    if (!document)
        return false;

    RefPtr frame = document->frame();
    if (!frame || frame->document() != document)
        return false;

    return isInLocalFrameSubtree(*frame, Ref { m_inspectedFrame });
}

Inspector::Protocol::ErrorStringOr<void> FrameDOMDebuggerAgent::setDOMBreakpoint(Inspector::Protocol::DOM::NodeId nodeId, Inspector::Protocol::DOMDebugger::DOMBreakpointType type, RefPtr<JSON::Object>&& options)
{
    CheckedPtr domAgent = protect(m_instrumentingAgents)->persistentFrameDOMAgent();
    if (!domAgent)
        return makeUnexpected("DOM domain must be enabled"_s);

    Inspector::Protocol::ErrorString errorString;
    RefPtr node = domAgent->assertNode(errorString, nodeId);
    if (!node)
        return makeUnexpected(errorString);

    if (!isNodeInInspectedFrameTree(*node))
        return makeUnexpected("Not supported for nodes outside the frame's tree"_s);

    auto breakpoint = InspectorDebuggerAgent::debuggerBreakpointFromPayload(errorString, WTF::move(options));
    if (!breakpoint)
        return makeUnexpected(errorString);

    if (!domBreakpoints(type).add(*node, breakpoint.releaseNonNull()))
        return makeUnexpected("Breakpoint for given node and given type already exists"_s);
    return { };
}

Inspector::Protocol::ErrorStringOr<void> FrameDOMDebuggerAgent::removeDOMBreakpoint(Inspector::Protocol::DOM::NodeId nodeId, Inspector::Protocol::DOMDebugger::DOMBreakpointType type)
{
    CheckedPtr domAgent = protect(m_instrumentingAgents)->persistentFrameDOMAgent();
    if (!domAgent)
        return makeUnexpected("DOM domain must be enabled"_s);

    Inspector::Protocol::ErrorString errorString;
    RefPtr node = domAgent->assertNode(errorString, nodeId);
    if (!node)
        return makeUnexpected(errorString);

    if (!domBreakpoints(type).remove(*node))
        return makeUnexpected("Breakpoint for given node and given type missing"_s);
    return { };
}

void FrameDOMDebuggerAgent::frameDocumentUpdated(LocalFrame& frame)
{
    forEachLocalAncestorFrame(frame, [&](LocalFrame& currentFrame) {
        if (CheckedPtr agent = currentFrame.inspectorController().instrumentingAgents().enabledFrameDOMDebuggerAgent()) {
            if (&currentFrame == &frame)
                agent->clearDOMBreakpoints();
            else
                agent->removeStaleDOMBreakpoints();
        }
        return IterationStatus::Continue;
    });
}

void FrameDOMDebuggerAgent::frameDetached(LocalFrame& frame)
{
    forEachLocalAncestorFrame(frame, [&](LocalFrame& currentFrame) {
        if (CheckedPtr agent = currentFrame.inspectorController().instrumentingAgents().enabledFrameDOMDebuggerAgent()) {
            if (&currentFrame == &frame)
                agent->clearDOMBreakpoints();
            else
                agent->removeDOMBreakpointsInFrameSubtree(frame);
        }
        return IterationStatus::Continue;
    });
}

void FrameDOMDebuggerAgent::frameOwnerContentFrameChanged(LocalFrame& parentFrame, HTMLFrameOwnerElement& frameOwner)
{
    // FIXME: <https://webkit.org/b/328681> This also drops the breakpoints on frameOwner itself. FrameDOMAgent rebinds
    // frameOwner to a new node id, so the frontend deletes its breakpoint without removing it here, and a kept
    // breakpoint would pause with nothing to show. Once frame target DOM breakpoints are restored, skip frameOwner so
    // its attribute-modified and node-removed breakpoints survive navigation.
    forEachLocalAncestorFrame(parentFrame, [&](LocalFrame& currentFrame) {
        if (CheckedPtr agent = currentFrame.inspectorController().instrumentingAgents().enabledFrameDOMDebuggerAgent())
            agent->removeDOMBreakpointsInSubtree(frameOwner);
        return IterationStatus::Continue;
    });
}

// Matching follows PageDOMDebuggerAgent: the breakpoint owner closest to the mutated node wins.

auto FrameDOMDebuggerAgent::findSubtreeModifiedBreakpoint(Node& startNode) const -> std::optional<DOMBreakpointMatch>
{
    if (m_subtreeModifiedBreakpoints.isEmptyIgnoringNullReferences())
        return std::nullopt;

    size_t distance = 0;
    for (RefPtr owner = &startNode; owner; owner = InspectorDOMAgent::innerParentNode(owner.get()), ++distance) {
        if (RefPtr breakpoint = m_subtreeModifiedBreakpoints.get(*owner))
            return DOMBreakpointMatch { owner.releaseNonNull(), breakpoint.releaseNonNull(), distance };
    }

    return std::nullopt;
}

auto FrameDOMDebuggerAgent::findNodeRemovedBreakpoint(Node& removedNode) const -> std::optional<DOMBreakpointMatch>
{
    if (m_nodeRemovedBreakpoints.isEmptyIgnoringNullReferences())
        return std::nullopt;

    std::optional<DOMBreakpointMatch> closestMatch;
    for (auto entry : m_nodeRemovedBreakpoints) {
        size_t distance = 0;
        RefPtr current = &entry.key;
        while (current && current != &removedNode) {
            ++distance;
            current = InspectorDOMAgent::innerParentNode(current.get());
        }
        if (!current)
            continue;

        if (!closestMatch || distance < closestMatch->distance)
            closestMatch = DOMBreakpointMatch { Ref { entry.key }, entry.value.copyRef(), distance };
    }
    return closestMatch;
}

void FrameDOMDebuggerAgent::willInsertDOMNode(LocalFrame& frame, Node& parent)
{
    CheckedPtr<FrameDOMDebuggerAgent> closestAgent;
    std::optional<DOMBreakpointMatch> closestMatch;

    forEachLocalAncestorFrame(frame, [&](LocalFrame& currentFrame) {
        CheckedPtr agent = currentFrame.inspectorController().instrumentingAgents().enabledFrameDOMDebuggerAgent();
        if (!agent)
            return IterationStatus::Continue;

        if (auto match = agent->findSubtreeModifiedBreakpoint(parent)) {
            if (!closestMatch || match->distance < closestMatch->distance) {
                closestAgent = agent;
                closestMatch = WTF::move(match);
            }
        }
        return IterationStatus::Continue;
    });

    if (closestAgent && closestMatch)
        closestAgent->breakOnDOMBreakpoint(Inspector::Protocol::DOMDebugger::DOMBreakpointType::SubtreeModified, closestMatch->owner, WTF::move(closestMatch->breakpoint), nullptr, true);
}

void FrameDOMDebuggerAgent::willRemoveDOMNode(LocalFrame& frame, Node& node)
{
    CheckedPtr<FrameDOMDebuggerAgent> closestAgent;
    std::optional<DOMBreakpointMatch> closestMatch;

    forEachLocalAncestorAndDescendantFrame(frame, [&](LocalFrame& currentFrame) {
        CheckedPtr agent = currentFrame.inspectorController().instrumentingAgents().enabledFrameDOMDebuggerAgent();
        if (!agent)
            return;

        if (auto match = agent->findNodeRemovedBreakpoint(node)) {
            if (!closestMatch || match->distance < closestMatch->distance) {
                closestAgent = agent;
                closestMatch = WTF::move(match);
            }
        }
    });

    if (closestAgent && closestMatch) {
        closestAgent->breakOnDOMBreakpoint(Inspector::Protocol::DOMDebugger::DOMBreakpointType::NodeRemoved, closestMatch->owner, WTF::move(closestMatch->breakpoint), &node);
        return;
    }

    forEachLocalAncestorFrame(frame, [&](LocalFrame& currentFrame) {
        CheckedPtr agent = currentFrame.inspectorController().instrumentingAgents().enabledFrameDOMDebuggerAgent();
        if (!agent)
            return IterationStatus::Continue;

        if (auto match = agent->findSubtreeModifiedBreakpoint(node)) {
            if (!closestMatch || match->distance < closestMatch->distance) {
                closestAgent = agent;
                closestMatch = WTF::move(match);
            }
        }
        return IterationStatus::Continue;
    });

    if (closestAgent && closestMatch)
        closestAgent->breakOnDOMBreakpoint(Inspector::Protocol::DOMDebugger::DOMBreakpointType::SubtreeModified, closestMatch->owner, WTF::move(closestMatch->breakpoint), &node);
}

void FrameDOMDebuggerAgent::didRemoveDOMNode(LocalFrame& frame, Node& node)
{
    forEachLocalAncestorAndDescendantFrame(frame, [&](LocalFrame& currentFrame) {
        if (CheckedPtr agent = currentFrame.inspectorController().instrumentingAgents().enabledFrameDOMDebuggerAgent())
            agent->removeDOMBreakpointsInSubtree(node);
    });
}

void FrameDOMDebuggerAgent::removeDOMBreakpointsInSubtree(Node& node)
{
    auto isInRemovedSubtree = [node = Ref { node }](auto& entry) {
        return isInInnerSubtree(node.get(), entry.key);
    };
    m_subtreeModifiedBreakpoints.removeIf(isInRemovedSubtree);
    m_attributeModifiedBreakpoints.removeIf(isInRemovedSubtree);
    m_nodeRemovedBreakpoints.removeIf(isInRemovedSubtree);
}

void FrameDOMDebuggerAgent::removeStaleDOMBreakpoints()
{
    auto isStale = [checkedThis = CheckedRef { *this }](auto& entry) {
        return !checkedThis->isNodeInInspectedFrameTree(Ref { entry.key });
    };
    m_subtreeModifiedBreakpoints.removeIf(isStale);
    m_attributeModifiedBreakpoints.removeIf(isStale);
    m_nodeRemovedBreakpoints.removeIf(isStale);
}

void FrameDOMDebuggerAgent::removeDOMBreakpointsInFrameSubtree(LocalFrame& detachedFrame)
{
    auto isInDetachedSubtree = [detachedFrame = Ref { detachedFrame }](auto& entry) {
        RefPtr nodeFrame = hostFrameForNode(entry.key);
        return !nodeFrame || isInLocalFrameSubtree(*nodeFrame, detachedFrame.get());
    };
    m_subtreeModifiedBreakpoints.removeIf(isInDetachedSubtree);
    m_attributeModifiedBreakpoints.removeIf(isInDetachedSubtree);
    m_nodeRemovedBreakpoints.removeIf(isInDetachedSubtree);
}

void FrameDOMDebuggerAgent::willModifyDOMAttr(LocalFrame& frame, Element& element)
{
    forEachLocalAncestorFrame(frame, [&](LocalFrame& currentFrame) {
        CheckedPtr agent = currentFrame.inspectorController().instrumentingAgents().enabledFrameDOMDebuggerAgent();
        if (!agent)
            return IterationStatus::Continue;

        if (RefPtr breakpoint = agent->m_attributeModifiedBreakpoints.get(element)) {
            agent->breakOnDOMBreakpoint(Inspector::Protocol::DOMDebugger::DOMBreakpointType::AttributeModified, element, breakpoint.releaseNonNull());
            return IterationStatus::Done;
        }
        return IterationStatus::Continue;
    });
}

void FrameDOMDebuggerAgent::breakOnDOMBreakpoint(Inspector::Protocol::DOMDebugger::DOMBreakpointType type, Node& breakpointOwner, Ref<JSC::Breakpoint>&& breakpoint, Node* targetNode, bool insertion)
{
    CheckedPtr ownerDebuggerAgent = m_debuggerAgent;
    if (!ownerDebuggerAgent || !ownerDebuggerAgent->breakpointsActive())
        return;

    CheckedPtr pausingDebuggerAgent = pausingDebuggerAgentForRunningScript(commonVM());
    if (!pausingDebuggerAgent || !pausingDebuggerAgent->breakpointsActive())
        return;

    auto pauseData = JSON::Object::create();
    pauseData->setString("type"_s, Inspector::Protocol::Helpers::getEnumConstantValue(type));
    pauseData->setBoolean("frameTarget"_s, true);
    Ref inspectedFrame = m_inspectedFrame;
    pauseData->setString("frameId"_s, IdentifierRegistry::protocolFrameId(inspectedFrame).releaseImpl());

    if (CheckedPtr domAgent = protect(m_instrumentingAgents)->persistentFrameDOMAgent()) {
        if (auto nodeId = domAgent->pushNodePathToFrontend(&breakpointOwner))
            pauseData->setInteger("nodeId"_s, nodeId);
        if (targetNode && targetNode != &breakpointOwner) {
            Inspector::Protocol::DOM::NodeId targetNodeId = 0;
            RefPtr targetFrame = hostFrameForNode(*targetNode);
            if (targetFrame && targetFrame != inspectedFrame.ptr() && targetFrame != hostFrameForNode(breakpointOwner)) {
                if (CheckedPtr targetDOMAgent = targetFrame->inspectorController().instrumentingAgents().persistentFrameDOMAgent()) {
                    targetNodeId = targetDOMAgent->pushNodePathToFrontend(targetNode);
                    if (targetNodeId)
                        pauseData->setString("targetFrameId"_s, IdentifierRegistry::protocolFrameId(*targetFrame).releaseImpl());
                }
            }
            if (!targetNodeId)
                targetNodeId = domAgent->pushNodePathToFrontend(targetNode);
            if (targetNodeId)
                pauseData->setInteger("targetNodeId"_s, targetNodeId);
        }
    }
    if (insertion)
        pauseData->setBoolean("insertion"_s, true);

    pausingDebuggerAgent->breakProgram(Inspector::DebuggerFrontendDispatcher::Reason::DOM, WTF::move(pauseData), WTF::move(breakpoint));
}

} // namespace WebCore
