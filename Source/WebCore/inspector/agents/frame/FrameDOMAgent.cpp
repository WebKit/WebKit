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
#include "FrameDOMAgent.h"

#include "AXObjectCacheInlines.h"
#include "AccessibilityNodeObject.h"
#include "AccessibilityObjectInlines.h"
#include "Attr.h"
#include "CharacterData.h"
#include "CommandLineAPIHost.h"
#include "ContainerNode.h"
#include "DOMEditor.h"
#include "DOMPatchSupport.h"
#include "Document.h"
#include "DocumentInlines.h"
#include "DocumentType.h"
#include "Editing.h"
#include "ElementInlines.h"
#include "Event.h"
#include "EventListener.h"
#include "EventNames.h"
#include "FrameCSSAgent.h"
#include "FrameDestructionObserverInlines.h"
#include "FrameInlines.h"
#include "HTMLFrameOwnerElement.h"
#include "HTMLMediaElement.h"
#include "HTMLNames.h"
#include "HTMLScriptElement.h"
#include "HTMLSlotElement.h"
#include "HTMLStyleElement.h"
#include "HTMLTemplateElement.h"
#include "HitTestResult.h"
#include "InspectorDOMAgent.h"
#include "InspectorHistory.h"
#include "InspectorIdentifierRegistry.h"
#include "InspectorNodeFinder.h"
#include "InspectorObjectIdentifier.h"
#include "InspectorOverlayConfigParser.h"
#include "InstrumentingAgents.h"
#include "JSDOMBindingSecurity.h"
#include "JSDOMWindowCustom.h"
#include "JSEventListener.h"
#include "JSNode.h"
#include "LocalDOMWindow.h"
#include "LocalFrame.h"
#include "LocalFrameInlines.h"
#include "NodeList.h"
#include "PseudoElement.h"
#include "RegisteredEventListener.h"
#include "RenderObject.h"
#include "ScriptController.h"
#include "ShadowRoot.h"
#include "StaticNodeList.h"
#include "Styleable.h"
#include "Text.h"
#include "TextNodeTraversal.h"
#include "WebInjectedScriptManager.h"
#include "markup.h"
#include <JavaScriptCore/InjectedScript.h>
#include <JavaScriptCore/InjectedScriptManager.h>
#include <JavaScriptCore/InspectorDebuggerAgent.h>
#include <JavaScriptCore/InspectorProtocolObjects.h>
#include <JavaScriptCore/JSCInlines.h>
#include <JavaScriptCore/TopExceptionScope.h>
#include <pal/crypto/CryptoDigest.h>
#include <pal/text/TextEncoding.h>
#include <wtf/Borrow.h>
#include <wtf/Stopwatch.h>
#include <wtf/TZoneMallocInlines.h>
#include <wtf/text/Base64.h>
#include <wtf/text/MakeString.h>
#include <wtf/text/StringToIntegerConversion.h>
#include <wtf/unicode/CharacterNames.h>

namespace WebCore {

using namespace Inspector;

WTF_MAKE_TZONE_ALLOCATED_IMPL(FrameDOMAgent);

// FIXME: <https://webkit.org/b/298980> Extract shared tree-building and node-binding logic into a base class shared with InspectorDOMAgent.
// The highlight and layout-overlay commands below (highlightSelector, innerHighlightNode,
// innerHighlightNodeList, innerHighlightQuad, highlightRect, highlightQuad, showGridOverlay,
// hideGridOverlay, showFlexOverlay, hideFlexOverlay) are also near-verbatim clones of the page
// agent's, and belong in that same base class. The config parsing they share already moved to
// InspectorOverlayConfigParser.

static const size_t frameMaxTextSize = 10000;
static const char16_t frameHorizontalEllipsisUTF16[] = { horizontalEllipsis, 0 };

NODELETE static bool frameContainsOnlyASCIIWhitespace(Node* node)
{
    auto* text = dynamicDowncast<Text>(node);
    return text && text->containsOnlyASCIIWhitespace();
}

NODELETE static Inspector::Protocol::DOM::ShadowRootType frameShadowRootType(ShadowRootMode mode)
{
    switch (mode) {
    case ShadowRootMode::UserAgent:
        return Inspector::Protocol::DOM::ShadowRootType::UserAgent;
    case ShadowRootMode::Closed:
        return Inspector::Protocol::DOM::ShadowRootType::Closed;
    case ShadowRootMode::Open:
        return Inspector::Protocol::DOM::ShadowRootType::Open;
    }
    ASSERT_NOT_REACHED();
    return Inspector::Protocol::DOM::ShadowRootType::UserAgent;
}

NODELETE static Inspector::Protocol::DOM::CustomElementState frameCustomElementState(const Element& element)
{
    if (element.isDefinedCustomElement())
        return Inspector::Protocol::DOM::CustomElementState::Custom;
    if (element.isFailedOrPrecustomizedCustomElement())
        return Inspector::Protocol::DOM::CustomElementState::Failed;
    if (element.isCustomElementUpgradeCandidate())
        return Inspector::Protocol::DOM::CustomElementState::Waiting;
    return Inspector::Protocol::DOM::CustomElementState::Builtin;
}

NODELETE static bool framePseudoElementType(PseudoElementType pseudoElementType, Inspector::Protocol::DOM::PseudoType* type)
{
    switch (pseudoElementType) {
    case PseudoElementType::Before:
        *type = Inspector::Protocol::DOM::PseudoType::Before;
        return true;
    case PseudoElementType::After:
        *type = Inspector::Protocol::DOM::PseudoType::After;
        return true;
    default:
        return false;
    }
}

static String frameComputeContentSecurityPolicySHA256Hash(const Element& element)
{
    Ref document = element.document();
    PAL::TextEncoding documentEncoding = document->textEncoding();
    const PAL::TextEncoding& encodingToUse = documentEncoding.isValid() ? documentEncoding : PAL::UTF8Encoding();
    auto content = encodingToUse.encode(TextNodeTraversal::contentsAsString(element), PAL::UnencodableHandling::Entities);
    auto cryptoDigest = PAL::Crypto::CryptoDigest::create(PAL::Crypto::CryptoDigest::Algorithm::SHA_256);
    cryptoDigest->addBytes(borrow(content)->span());
    auto digest = cryptoDigest->computeHash();
    return makeString("sha256-"_s, base64Encoded(digest));
}

// MARK: - FrameDOMAgent

FrameDOMAgent::FrameDOMAgent(FrameAgentContext& context, InspectorOverlay& overlay)
    : InspectorAgentBase("DOM"_s, context)
    , m_frontendDispatcher(makeUniqueRef<Inspector::DOMFrontendDispatcher>(context.frontendRouter))
    , m_backendDispatcher(Inspector::DOMBackendDispatcher::create(Ref { context.backendDispatcher }, this))
    , m_instrumentingAgents(context.instrumentingAgents)
    , m_inspectedFrame(context.inspectedFrame)
    , m_overlay(overlay)
    , m_injectedScriptManager(context.injectedScriptManager)
    , m_destroyedNodesTimer(*this, &FrameDOMAgent::destroyedNodesTimerFired)
    , m_focusNodeTimer(*this, &FrameDOMAgent::focusNode)
#if ENABLE(VIDEO)
    , m_mediaEventTracker(makeUniqueRef<InspectorMediaEventTracker>(*this))
#endif
{
}

FrameDOMAgent::~FrameDOMAgent() = default;

void FrameDOMAgent::didCreateFrontendAndBackend()
{
    m_history = makeUnique<InspectorHistory>();
    m_domEditor = makeUnique<DOMEditor>(*m_history);

    Ref { m_instrumentingAgents.get() }->setPersistentFrameDOMAgent(this);

    m_document = protect(m_inspectedFrame)->document();

#if ENABLE(VIDEO)
    if (RefPtr document = m_document)
        addEventListenersToNode(*document);

    for (auto& weakMediaElement : HTMLMediaElement::allMediaElements()) {
        Ref mediaElement = weakMediaElement;
        if (mediaElement->document().frame() == m_inspectedFrame.ptr())
            addEventListenersToNode(mediaElement.get());
    }
#endif // ENABLE(VIDEO)

    // Force a layout so that we can collect additional information from the layout process, as
    // InspectorDOMAgent does. The flex line-start cache is only populated by layouts that run while a
    // frontend is attached (FAST_RETURN_IF_NO_FRONTENDS), so without this a frame laid out before
    // inspection reports no line starts and showFlexOverlay draws no line separators on first show.
    relayoutDocument();
}

void FrameDOMAgent::relayoutDocument()
{
    RefPtr document = m_document;
    if (!document)
        return;

    m_flexibleBoxRendererCachedItemsAtStartOfLine.clear();

    document->updateLayout();
}

// Deliberately does not touch the overlay. InspectorDOMAgent does `Ref overlay = m_overlay.get()` here,
// which on the frame path would ref a LocalFrame whose refcount has already reached zero -- the frame
// destructor is what calls into this controller.
void FrameDOMAgent::willDestroyFrontendAndBackend(Inspector::DisconnectReason reason)
{
#if ENABLE(VIDEO)
    m_mediaEventTracker->reset(reason == Inspector::DisconnectReason::InspectedTargetDestroyed ? InspectorMediaEventTracker::RemoveEventListeners::No : InspectorMediaEventTracker::RemoveEventListeners::Yes);
#else
    UNUSED_PARAM(reason);
#endif

    m_domEditor.reset();
    m_history.reset();

    m_inspectedNode = nullptr;
    m_nodeToFocus = nullptr;
    m_focusNodeTimer.stop();
    m_mousedOverNode = nullptr;

    m_searchingForNode = false;
    m_inspectModeHighlightConfig = nullptr;
    m_inspectModeGridOverlayConfig = std::nullopt;
    m_inspectModeFlexOverlayConfig = std::nullopt;
    m_inspectModeShowRulers = false;

    Ref { m_instrumentingAgents.get() }->setPersistentFrameDOMAgent(nullptr);
    m_documentRequested = false;
    reset();
}

// MARK: - Node Binding

Inspector::Protocol::DOM::NodeId FrameDOMAgent::bind(Node& node)
{
    return m_nodeToId.ensure(node, [&] {
        auto id = m_lastNodeId++;
        m_idToNode.set(id, node);
        return id;
    }).iterator->value;
}

void FrameDOMAgent::unbind(Node& node)
{
    auto id = m_nodeToId.take(node);
    if (!id)
        return;

    m_idToNode.remove(id);

    if (auto* frameOwner = dynamicDowncast<HTMLFrameOwnerElement>(node)) {
        // FIXME: <https://webkit.org/b/298980> Skip if child frame has its own FrameDOMAgent.
        if (RefPtr contentDocument = frameOwner->contentDocument())
            unbind(*contentDocument);
    }

    if (RefPtr element = dynamicDowncast<Element>(node)) {
        if (RefPtr root = element->shadowRoot())
            unbind(*root);
        if (RefPtr before = element->beforePseudoElement())
            unbind(*before);
        if (RefPtr after = element->afterPseudoElement())
            unbind(*after);
        if (RefPtr templateElement = dynamicDowncast<HTMLTemplateElement>(*element)) {
            if (RefPtr content = templateElement->contentIfAvailable())
                unbind(*content);
        }
    }

    if (m_childrenRequested.remove(id)) {
        for (RefPtr child = InspectorDOMAgent::innerFirstChild(&node); child; child = InspectorDOMAgent::innerNextSibling(child.get()))
            unbind(*child);
    }
}

Inspector::Protocol::DOM::NodeId FrameDOMAgent::boundNodeId(const Node* node)
{
    if (!node)
        return 0;
    return m_nodeToId.get(*node);
}

Vector<Ref<Node>> FrameDOMAgent::boundNodes() const
{
    return WTF::compactMap(m_idToNode.values(), [](auto& node) {
        return RefPtr { node.get() };
    });
}

Node* FrameDOMAgent::nodeForId(Inspector::Protocol::DOM::NodeId id)
{
    return m_idToNode.get(id);
}

void FrameDOMAgent::discardBindings()
{
    m_nodeToId.clear();
    m_idToNode.clear();
    m_childrenRequested.clear();
}

RefPtr<Node> FrameDOMAgent::assertNode(Inspector::Protocol::ErrorString& errorString, Inspector::Protocol::DOM::NodeId nodeId)
{
    RefPtr node = nodeForId(nodeId);
    if (!node)
        errorString = "Missing node for given nodeId"_s;
    return node;
}

RefPtr<Element> FrameDOMAgent::assertElement(Inspector::Protocol::ErrorString& errorString, Inspector::Protocol::DOM::NodeId nodeId)
{
    RefPtr node = assertNode(errorString, nodeId);
    if (!node)
        return nullptr;
    RefPtr element = dynamicDowncast<Element>(*node);
    if (!element)
        errorString = "Node for given nodeId is not an element"_s;
    return element;
}

RefPtr<HTMLFrameOwnerElement> FrameDOMAgent::assertChildFrameOwner(Inspector::Protocol::ErrorString& errorString, StringView frameId)
{
    auto parsedFrameId = IdentifierRegistry::parseProtocolFrameId(frameId);
    if (!parsedFrameId) {
        errorString = "Invalid frameId format"_s;
        return nullptr;
    }

    // Only direct children: their owner elements are in this agent's document, and every other frame has
    // its own FrameDOMAgent. Walk the frame tree instead of using the identifier registry: assertFrame() only
    // returns LocalFrames, so it misses a cross-site child, and the registry is keyed by the full frame ID,
    // whose hosting process can be stale for a RemoteFrame. Compare the FrameIdentifier only.
    // FIXME: Add an identifier registry lookup keyed by FrameIdentifier so this walk and the one in
    // InspectorDOMAgent::assertFrame() are not needed, and other frameId commands do not miss RemoteFrames.
    Ref frame = m_inspectedFrame;
    for (RefPtr child = frame->tree().firstChild(); child; child = child->tree().nextSibling()) {
        if (child->frameID() != parsedFrameId->second)
            continue;

        RefPtr ownerElement = child->ownerElement();
        if (!ownerElement)
            errorString = "Missing owner element for given frameId"_s;
        return ownerElement;
    }

    errorString = "Missing child frame for given frameId"_s;
    return nullptr;
}

RefPtr<Node> FrameDOMAgent::assertEditableNode(Inspector::Protocol::ErrorString& errorString, Inspector::Protocol::DOM::NodeId nodeId)
{
    RefPtr node = assertNode(errorString, nodeId);
    if (!node)
        return nullptr;
    if (node->isInUserAgentShadowTree() && !m_allowEditingUserAgentShadowTrees) {
        errorString = "Node for given nodeId is in a shadow tree"_s;
        return nullptr;
    }
    if (node->isPseudoElement()) {
        errorString = "Node for given nodeId is a pseudo-element"_s;
        return nullptr;
    }
    return node;
}

RefPtr<Element> FrameDOMAgent::assertEditableElement(Inspector::Protocol::ErrorString& errorString, Inspector::Protocol::DOM::NodeId nodeId)
{
    RefPtr node = assertEditableNode(errorString, nodeId);
    if (!node)
        return nullptr;
    RefPtr element = dynamicDowncast<Element>(*node);
    if (!element)
        errorString = "Node for given nodeId is not an element"_s;
    return element;
}

// MARK: - Tree Building

Ref<Inspector::Protocol::DOM::Node> FrameDOMAgent::buildObjectForNode(Node* node, int depth)
{
    auto id = bind(*node);
    String nodeName;
    String localName;
    String nodeValue;

    switch (node->nodeType()) {
    case NodeType::ProcessingInstruction:
        nodeName = node->nodeName();
        localName = node->localName();
        [[fallthrough]];
    case NodeType::Text:
    case NodeType::Comment:
    case NodeType::CDATASection:
        nodeValue = node->nodeValue();
        if (nodeValue.length() > frameMaxTextSize)
            nodeValue = makeString(StringView(nodeValue).left(frameMaxTextSize), frameHorizontalEllipsisUTF16);
        break;
    case NodeType::Attribute:
        localName = node->localName();
        break;
    case NodeType::DocumentFragment:
    case NodeType::Document:
    case NodeType::Element:
    default:
        nodeName = node->nodeName();
        localName = node->localName();
        break;
    }

    auto value = Inspector::Protocol::DOM::Node::create()
        .setNodeId(id)
        .setNodeType(std::to_underlying(node->nodeType()))
        .setNodeName(nodeName.impl())
        .setLocalName(localName.impl())
        .setNodeValue(nodeValue.impl())
        .release();

    if (node->isContainerNode()) {
        int nodeCount = InspectorDOMAgent::innerChildNodeCount(node);
        value->setChildNodeCount(nodeCount);
        auto children = buildArrayForContainerChildren(node, depth);
        if (children->length() > 0)
            value->setChildren(WTF::move(children));
    }

    if (CheckedPtr cssAgent = Ref { m_instrumentingAgents.get() }->enabledFrameCSSAgent()) {
        if (auto layoutFlags = cssAgent->protocolLayoutFlagsForNode(*node))
            value->setLayoutFlags(layoutFlags.releaseNonNull());
    }

    if (RefPtr element = dynamicDowncast<Element>(*node)) {
        value->setAttributes(buildArrayForElementAttributes(element.get()));

        // FIXME: <https://webkit.org/b/298980> Skip if child frame has its own FrameDOMAgent.
        if (RefPtr frameOwner = dynamicDowncast<HTMLFrameOwnerElement>(*element)) {
            if (RefPtr contentFrame = frameOwner->contentFrame())
                value->setContentFrameId(IdentifierRegistry::protocolFrameId(*contentFrame).releaseImpl());
            if (RefPtr document = frameOwner->contentDocument())
                value->setContentDocument(buildObjectForNode(document.get(), 0));
        }

        if (RefPtr root = element->shadowRoot()) {
            auto shadowRoots = JSON::ArrayOf<Inspector::Protocol::DOM::Node>::create();
            shadowRoots->addItem(buildObjectForNode(root.get(), 0));
            value->setShadowRoots(WTF::move(shadowRoots));
        }

        if (RefPtr templateElement = dynamicDowncast<HTMLTemplateElement>(*element))
            value->setTemplateContent(buildObjectForNode(protect(templateElement->content()).ptr(), 0));

        if (is<HTMLStyleElement>(element) || (is<HTMLScriptElement>(element) && !element->hasAttributeWithoutSynchronization(HTMLNames::srcAttr)))
            value->setContentSecurityPolicyHash(frameComputeContentSecurityPolicySHA256Hash(*element).releaseImpl());

        auto state = frameCustomElementState(*element);
        if (state != Inspector::Protocol::DOM::CustomElementState::Builtin)
            value->setCustomElementState(state);

        if (element->pseudoElementIdentifier()) {
            Inspector::Protocol::DOM::PseudoType pseudoType;
            if (framePseudoElementType(element->pseudoElementIdentifier()->type, &pseudoType))
                value->setPseudoType(pseudoType);
        } else {
            if (auto pseudoElements = buildArrayForPseudoElements(*element))
                value->setPseudoElements(pseudoElements.releaseNonNull());
        }
    } else if (RefPtr document = dynamicDowncast<Document>(*node)) {
        value->setDocumentURL(InspectorDOMAgent::documentURLString(document.get()).releaseImpl());
        value->setBaseURL(InspectorDOMAgent::documentBaseURLString(document.get()).releaseImpl());
        value->setXmlVersion(document->xmlVersion().releaseImpl());
        if (RefPtr frame = document->frame())
            value->setFrameId(IdentifierRegistry::protocolFrameId(*frame).releaseImpl());
    } else if (RefPtr doctype = dynamicDowncast<DocumentType>(*node)) {
        value->setPublicId(doctype->publicId().impl());
        value->setSystemId(doctype->systemId().impl());
    } else if (RefPtr attribute = dynamicDowncast<Attr>(*node)) {
        value->setName(attribute->name().releaseImpl());
        value->setValue(attribute->value().impl());
    } else if (RefPtr shadowRoot = dynamicDowncast<ShadowRoot>(*node))
        value->setShadowRootType(frameShadowRootType(shadowRoot->mode()));

    return value;
}

Ref<JSON::ArrayOf<RefPtr<StringImpl>>> FrameDOMAgent::buildArrayForElementAttributes(Element* element)
{
    auto attributesValue = JSON::ArrayOf<RefPtr<StringImpl>>::create();
    if (!element->hasAttributes())
        return attributesValue;
    for (auto& attribute : element->attributes()) {
        attributesValue->addItem(attribute.name().toString().releaseImpl());
        attributesValue->addItem(attribute.value().impl());
    }
    return attributesValue;
}

Ref<JSON::ArrayOf<Inspector::Protocol::DOM::Node>> FrameDOMAgent::buildArrayForContainerChildren(Node* container, int depth)
{
    auto children = JSON::ArrayOf<Inspector::Protocol::DOM::Node>::create();
    if (!depth) {
        RefPtr firstChild = container->firstChild();
        if (firstChild && firstChild->nodeType() == NodeType::Text && !firstChild->nextSibling()) {
            children->addItem(buildObjectForNode(firstChild.get(), 0));
            m_childrenRequested.add(bind(*container));
        }
        return children;
    }

    RefPtr child = InspectorDOMAgent::innerFirstChild(container);
    depth--;
    m_childrenRequested.add(bind(*container));

    while (child) {
        children->addItem(buildObjectForNode(child.get(), depth));
        child = InspectorDOMAgent::innerNextSibling(child.get());
    }
    return children;
}

RefPtr<JSON::ArrayOf<Inspector::Protocol::DOM::Node>> FrameDOMAgent::buildArrayForPseudoElements(const Element& element)
{
    RefPtr beforeElement = element.beforePseudoElement();
    RefPtr afterElement = element.afterPseudoElement();
    if (!beforeElement && !afterElement)
        return nullptr;

    auto pseudoElements = JSON::ArrayOf<Inspector::Protocol::DOM::Node>::create();
    if (beforeElement)
        pseudoElements->addItem(buildObjectForNode(beforeElement.get(), 0));
    if (afterElement)
        pseudoElements->addItem(buildObjectForNode(afterElement.get(), 0));
    return pseudoElements;
}

void FrameDOMAgent::pushChildNodesToFrontend(Inspector::Protocol::DOM::NodeId nodeId, int depth)
{
    RefPtr node = nodeForId(nodeId);
    if (!node || (node->nodeType() != NodeType::Element && node->nodeType() != NodeType::Document && node->nodeType() != NodeType::DocumentFragment))
        return;

    if (m_childrenRequested.contains(nodeId)) {
        if (depth <= 1)
            return;

        depth--;
        for (node = InspectorDOMAgent::innerFirstChild(node.get()); node; node = InspectorDOMAgent::innerNextSibling(node.get())) {
            auto childNodeId = boundNodeId(node.get());
            ASSERT(childNodeId);
            pushChildNodesToFrontend(childNodeId, depth);
        }
        return;
    }

    auto children = buildArrayForContainerChildren(node.get(), depth);
    m_frontendDispatcher->setChildNodes(nodeId, WTF::move(children));
}

Inspector::Protocol::DOM::NodeId FrameDOMAgent::pushNodePathToFrontend(Node* nodeToPush)
{
    Inspector::Protocol::ErrorString ignored;
    return pushNodePathToFrontend(ignored, nodeToPush);
}

Inspector::Protocol::DOM::NodeId FrameDOMAgent::pushNodePathToFrontend(Inspector::Protocol::ErrorString& errorString, Node* nodeToPush)
{
    ASSERT(nodeToPush);

    if (!m_document) {
        errorString = "Missing document"_s;
        return 0;
    }

    if (!m_nodeToId.contains(*m_document)) {
        errorString = "Document must have been requested"_s;
        return 0;
    }

    if (auto result = boundNodeId(nodeToPush))
        return result;

    RefPtr node = nodeToPush;
    Vector<Node*> path;

    while (true) {
        RefPtr parent = InspectorDOMAgent::innerParentNode(node.get());
        if (!parent) {
            auto children = JSON::ArrayOf<Inspector::Protocol::DOM::Node>::create();
            children->addItem(buildObjectForNode(node.get(), 0));
            m_frontendDispatcher->setChildNodes(0, WTF::move(children));
            break;
        }

        path.append(parent.get());
        if (boundNodeId(parent.get()))
            break;
        node = parent;
    }

    for (int i = path.size() - 1; i >= 0; --i) {
        RefPtr pathNode = path.at(i);
        auto nodeId = boundNodeId(pathNode.get());
        ASSERT(nodeId);
        pushChildNodesToFrontend(nodeId);
    }
    auto nodeId = boundNodeId(nodeToPush);
    if (!nodeId && isEmpty(errorString))
        errorString = "Unable to push node to frontend"_s;
    return nodeId;
}

Inspector::Protocol::ErrorStringOr<Ref<Inspector::Protocol::DOM::Styleable>> FrameDOMAgent::pushStyleablePathToFrontend(const Styleable& styleable)
{
    Inspector::Protocol::ErrorString errorString;
    auto nodeId = pushStyleableNodePathToFrontend(errorString, styleable);
    if (!nodeId)
        return makeUnexpected(errorString);

    return InspectorDOMAgent::buildObjectForStyleable(nodeId, styleable);
}

Inspector::Protocol::DOM::NodeId FrameDOMAgent::pushStyleableElementToFrontend(const Styleable& styleable)
{
    Inspector::Protocol::ErrorString ignored;
    return pushStyleableNodePathToFrontend(ignored, styleable);
}

Inspector::Protocol::DOM::NodeId FrameDOMAgent::pushStyleableNodePathToFrontend(Inspector::Protocol::ErrorString& errorString, const Styleable& styleable)
{
    if (!boundNodeId(protect(styleable.element->document()).ptr())) {
        errorString = "Document must have been requested"_s;
        return 0;
    }

    RefPtr element = InspectorDOMAgent::elementToPushForStyleable(styleable);
    auto nodeId = pushNodePathToFrontend(errorString, protect(element ? element.get() : styleable.element.ptr()));

    return nodeId;
}

void FrameDOMAgent::setDocument(Document* document)
{
    if (document == m_document.get())
        return;

    // Mirror InspectorDOMAgent::didCommitLoad: drop the inspected node if it
    // belonged to the document being navigated away from, so $0 and the
    // Properties sidebar don't point at a stale node across a frame load.
    if (m_inspectedNode && &m_inspectedNode->document() == m_document.get())
        m_inspectedNode = nullptr;

    // Likewise for the element-selection state, which holds strong references to nodes in the
    // outgoing document.
    if (m_nodeToFocus && &m_nodeToFocus->document() == m_document.get())
        m_nodeToFocus = nullptr;

    if (m_mousedOverNode && &m_mousedOverNode->document() == m_document.get())
        m_mousedOverNode = nullptr;

    reset();
    m_document = document;

    // Clears the flex line-start cache and re-seeds it for the new document, as the page agent does.
    relayoutDocument();

    // FrameLoader::detachCurrentDocument() sets a null document just before the new one. Only report the new one.
    if (!document || !m_documentRequested)
        return;

    if (!document->parsing())
        m_frontendDispatcher->documentUpdated();
}

void FrameDOMAgent::reset()
{
    if (m_history)
        m_history->reset();
    discardBindings();
    m_document = nullptr;
    m_searchResults.clear();
    m_eventListenerEntries.clear();
    m_lastEventListenerId = 1;

    m_destroyedDetachedNodeIdentifiers.clear();
    m_destroyedAttachedNodeIdentifiers.clear();
    if (m_destroyedNodesTimer.isActive())
        m_destroyedNodesTimer.stop();
}

// MARK: - Protocol Commands

Inspector::CommandResult<Ref<Inspector::Protocol::DOM::Node>> FrameDOMAgent::getDocument()
{
    m_documentRequested = true;

    if (!m_document)
        return makeUnexpected("Internal error: missing document"_s);

    RefPtr<Document> document = m_document;
    reset();
    m_document = document;

    auto root = buildObjectForNode(protect(m_document).get(), 2);

    if (CheckedPtr cssAgent = Ref { m_instrumentingAgents.get() }->enabledFrameCSSAgent())
        cssAgent->didBindDocument();

    // The frontend builds this frame's document tree from this reply, so a node chosen before the document
    // was requested can only be pushed once the reply has been sent. A timer runs after the reply; pushing
    // from inside this command would send setChildNodes and DOM.inspect before the frontend has a tree.
    if (m_nodeToFocus)
        m_focusNodeTimer.startOneShot(0_s);

    return root;
}

Inspector::CommandResult<void> FrameDOMAgent::requestChildNodes(int nodeId, std::optional<int>&& depth)
{
    int sanitizedDepth;
    if (!depth)
        sanitizedDepth = 1;
    else if (*depth == -1)
        sanitizedDepth = INT_MAX;
    else if (*depth > 0)
        sanitizedDepth = *depth;
    else
        return makeUnexpected("Unexpected value below -1 for given depth"_s);

    pushChildNodesToFrontend(nodeId, sanitizedDepth);
    return { };
}

Inspector::CommandResult<Ref<JSON::ArrayOf<RefPtr<StringImpl>>>> FrameDOMAgent::getAttributes(int nodeId)
{
    Inspector::Protocol::ErrorString errorString;
    RefPtr element = assertElement(errorString, nodeId);
    if (!element)
        return makeUnexpected(errorString);

    return buildArrayForElementAttributes(element.get());
}

Inspector::CommandResult<std::optional<int>> FrameDOMAgent::requestAssignedSlot(int nodeId)
{
    Inspector::Protocol::ErrorString errorString;

    RefPtr node = assertNode(errorString, nodeId);
    if (!node)
        return makeUnexpected(errorString);

    RefPtr slotElement = node->assignedSlot();
    if (!slotElement)
        return { std::optional<int>() };

    auto slotElementId = pushNodePathToFrontend(errorString, slotElement.get());
    if (!slotElementId)
        return makeUnexpected(errorString);

    return { std::optional<int>(slotElementId) };
}

Inspector::CommandResult<Ref<JSON::ArrayOf<int>>> FrameDOMAgent::requestAssignedNodes(int slotElementId)
{
    Inspector::Protocol::ErrorString errorString;

    RefPtr node = assertNode(errorString, slotElementId);
    if (!node)
        return makeUnexpected(errorString);

    RefPtr slotElement = dynamicDowncast<HTMLSlotElement>(node);
    if (!slotElement)
        return makeUnexpected("Node for given nodeId is not a slot element"_s);

    auto assignedNodeIds = JSON::ArrayOf<int>::create();
    if (const auto* weakAssignedNodes = slotElement->assignedNodes()) {
        for (const auto& weakAssignedNode : borrow(*weakAssignedNodes)) {
            if (RefPtr assignedNode = weakAssignedNode.get()) {
                auto assignedNodeId = pushNodePathToFrontend(errorString, assignedNode.get());
                if (!assignedNodeId)
                    return makeUnexpected(errorString);
                assignedNodeIds->addItem(assignedNodeId);
            }
        }
    }
    return assignedNodeIds;
}

// MARK: - InspectorInstrumentation Hooks

void FrameDOMAgent::addEventListenersToNode(Node& node)
{
#if ENABLE(VIDEO)
    if (pageDOMAgentReportsMediaEvents(node))
        return;
    m_mediaEventTracker->addEventListenersToNode(node);
#else
    UNUSED_PARAM(node);
#endif
}

void FrameDOMAgent::eventDidResetAfterDispatch(const Event& event)
{
#if ENABLE(VIDEO)
    m_mediaEventTracker->eventDidResetAfterDispatch(event);
#else
    UNUSED_PARAM(event);
#endif
}

#if ENABLE(VIDEO)
// FIXME: <https://webkit.org/b/323034> Revisit once the main frame's tree comes from its frame target.
bool FrameDOMAgent::pageDOMAgentReportsMediaEvents(Node& node) const
{
    return Ref { m_instrumentingAgents }->persistentDOMAgent() && InspectorMediaEventTracker::isInLocalFrameTree(node);
}

Inspector::Protocol::DOM::NodeId FrameDOMAgent::pushNodePathForMediaEvent(Node& node)
{
    // The node may have been adopted into another frame's document after its listeners were added.
    if (node.document().frame() != m_inspectedFrame.ptr() || pageDOMAgentReportsMediaEvents(node))
        return 0;
    return pushNodePathToFrontend(&node);
}

void FrameDOMAgent::mediaEventDidFire(Inspector::Protocol::DOM::NodeId nodeId, const String& eventName, RefPtr<JSON::Object>&& data)
{
    auto timestamp = protect(protect(environment())->executionStopwatch())->elapsedTime().seconds();
    m_frontendDispatcher->didFireEvent(nodeId, eventName.impl(), timestamp, WTF::move(data));
}

void FrameDOMAgent::powerEfficientPlaybackStateDidChange(Inspector::Protocol::DOM::NodeId nodeId, bool isPowerEfficient)
{
    auto timestamp = protect(protect(environment())->executionStopwatch())->elapsedTime().seconds();
    m_frontendDispatcher->powerEfficientPlaybackStateChanged(nodeId, timestamp, isPowerEfficient);
}
#endif // ENABLE(VIDEO)

void FrameDOMAgent::didInsertDOMNode(Node& node)
{
    if (frameContainsOnlyASCIIWhitespace(&node))
        return;

    unbind(node);

    RefPtr parent = node.parentNode();
    auto parentId = boundNodeId(parent.get());
    if (!parentId)
        return;

    if (!m_childrenRequested.contains(parentId)) {
        // No children are mapped yet -> only notify on changes of hasChildren.
        m_frontendDispatcher->childNodeCountUpdated(parentId, InspectorDOMAgent::innerChildNodeCount(parent.get()));
    } else {
        RefPtr prevSibling = InspectorDOMAgent::innerPreviousSibling(&node);
        auto prevId = boundNodeId(prevSibling.get());
        auto value = buildObjectForNode(&node, 0);
        m_frontendDispatcher->childNodeInserted(parentId, prevId, WTF::move(value));
    }
}

void FrameDOMAgent::frameOwnerContentFrameChanged(HTMLFrameOwnerElement& frameOwner)
{
    auto frameOwnerId = boundNodeId(&frameOwner);
    if (!frameOwnerId)
        return;

    auto parentId = boundNodeId(protect(InspectorDOMAgent::innerParentNode(&frameOwner)));
    m_frontendDispatcher->childNodeRemoved(parentId, frameOwnerId);
    unbind(frameOwner);

    auto value = buildObjectForNode(&frameOwner, 0);
    RefPtr previousSibling = InspectorDOMAgent::innerPreviousSibling(&frameOwner);
    auto prevId = boundNodeId(previousSibling.get());
    m_frontendDispatcher->childNodeInserted(parentId, prevId, WTF::move(value));
}

void FrameDOMAgent::didRemoveDOMNode(Node& node)
{
    if (frameContainsOnlyASCIIWhitespace(&node))
        return;

    RefPtr parent = node.parentNode();
    auto parentId = boundNodeId(parent.get());
    if (!parentId)
        return;

    if (!m_childrenRequested.contains(parentId)) {
        if (InspectorDOMAgent::innerChildNodeCount(parent.get()) == 1)
            m_frontendDispatcher->childNodeCountUpdated(parentId, 0);
    } else
        m_frontendDispatcher->childNodeRemoved(parentId, boundNodeId(&node));
    unbind(node);
}

void FrameDOMAgent::willDestroyDOMNode(Node& node)
{
    if (frameContainsOnlyASCIIWhitespace(&node))
        return;

    auto nodeId = m_nodeToId.take(node);
    if (!nodeId)
        return;

    m_idToNode.remove(nodeId);
    m_childrenRequested.remove(nodeId);

    RefPtr parentNode = node.parentNode();
    if (auto parentId = boundNodeId(parentNode.get()))
        m_destroyedAttachedNodeIdentifiers.append({ parentId, nodeId });
    else
        m_destroyedDetachedNodeIdentifiers.append(nodeId);

    if (!m_destroyedNodesTimer.isActive())
        m_destroyedNodesTimer.startOneShot(0_s);
}

void FrameDOMAgent::destroyedNodesTimerFired()
{
    for (auto& [parentId, nodeId] : std::exchange(m_destroyedAttachedNodeIdentifiers, { })) {
        if (!m_childrenRequested.contains(parentId)) {
            RefPtr parent = nodeForId(parentId);
            if (parent && InspectorDOMAgent::innerChildNodeCount(parent.get()) == 1)
                m_frontendDispatcher->childNodeCountUpdated(parentId, 0);
        } else
            m_frontendDispatcher->childNodeRemoved(parentId, nodeId);
    }

    for (auto nodeId : std::exchange(m_destroyedDetachedNodeIdentifiers, { }))
        m_frontendDispatcher->willDestroyDOMNode(nodeId);
}

void FrameDOMAgent::willModifyDOMAttr(Element&, const AtomString& oldValue, const AtomString& newValue)
{
    m_suppressAttributeModifiedEvent = (oldValue == newValue);
}

void FrameDOMAgent::didModifyDOMAttr(Element& element, const AtomString& name, const AtomString& value)
{
    bool shouldSuppressEvent = m_suppressAttributeModifiedEvent;
    m_suppressAttributeModifiedEvent = false;
    if (shouldSuppressEvent)
        return;

    auto id = boundNodeId(&element);
    if (!id)
        return;

    m_frontendDispatcher->attributeModified(id, name.impl(), value.impl());
}

void FrameDOMAgent::didRemoveDOMAttr(Element& element, const AtomString& name)
{
    auto id = boundNodeId(&element);
    if (!id)
        return;

    m_frontendDispatcher->attributeRemoved(id, name.impl());
}

void FrameDOMAgent::characterDataModified(CharacterData& characterData)
{
    auto id = boundNodeId(&characterData);
    if (!id) {
        didInsertDOMNode(characterData);
        return;
    }
    m_frontendDispatcher->characterDataModified(id, characterData.data().impl());
}

void FrameDOMAgent::didInvalidateStyleAttr(Element& element)
{
    auto id = boundNodeId(&element);
    if (!id)
        return;

    auto nodeIds = JSON::ArrayOf<Inspector::Protocol::DOM::NodeId>::create();
    nodeIds->addItem(id);
    m_frontendDispatcher->inlineStyleInvalidated(WTF::move(nodeIds));
}

void FrameDOMAgent::didPushShadowRoot(Element& host, ShadowRoot& root)
{
    auto hostId = boundNodeId(&host);
    if (hostId)
        m_frontendDispatcher->shadowRootPushed(hostId, buildObjectForNode(&root, 0));
}

void FrameDOMAgent::willPopShadowRoot(Element& host, ShadowRoot& root)
{
    auto hostId = boundNodeId(&host);
    auto rootId = boundNodeId(&root);
    if (hostId && rootId)
        m_frontendDispatcher->shadowRootPopped(hostId, rootId);
}

void FrameDOMAgent::didChangeCustomElementState(Element& element)
{
    auto elementId = boundNodeId(&element);
    if (!elementId)
        return;

    m_frontendDispatcher->customElementStateChanged(elementId, frameCustomElementState(element));
}

void FrameDOMAgent::pseudoElementCreated(PseudoElement& pseudoElement)
{
    RefPtr parent = pseudoElement.hostElement();
    if (!parent)
        return;

    auto parentId = boundNodeId(parent.get());
    if (!parentId)
        return;

    pushChildNodesToFrontend(parentId, 1);
    m_frontendDispatcher->pseudoElementAdded(parentId, buildObjectForNode(&pseudoElement, 0));
}

void FrameDOMAgent::pseudoElementDestroyed(PseudoElement& pseudoElement)
{
    auto pseudoElementId = boundNodeId(&pseudoElement);
    if (!pseudoElementId)
        return;

    RefPtr parent = pseudoElement.hostElement();
    ASSERT(parent);
    auto parentId = boundNodeId(parent.get());
    ASSERT(parentId);

    unbind(pseudoElement);
    m_frontendDispatcher->pseudoElementRemoved(parentId, pseudoElementId);
}

void FrameDOMAgent::frameDocumentUpdated(LocalFrame& frame)
{
    if (&frame != m_inspectedFrame.ptr())
        return;

    RefPtr document = frame.document();
    setDocument(document.get());
}

Inspector::CommandResult<std::optional<int>> FrameDOMAgent::querySelector(int nodeId, StringImpl* selector)
{
    Inspector::Protocol::ErrorString errorString;

    RefPtr node = assertNode(errorString, nodeId);
    if (!node)
        return makeUnexpected(errorString);
    RefPtr containerNode = dynamicDowncast<ContainerNode>(*node);
    if (!containerNode)
        return makeUnexpected("Node for given nodeId is not a container node"_s);

    auto queryResult = containerNode->querySelector(selector);
    if (queryResult.hasException())
        return makeUnexpected(InspectorDOMAgent::toErrorString(queryResult.releaseException()).releaseImpl());

    RefPtr queryResultNode = queryResult.releaseReturnValue();
    if (!queryResultNode)
        return { };

    auto resultNodeId = pushNodePathToFrontend(errorString, queryResultNode.get());
    if (!resultNodeId)
        return makeUnexpected(errorString);

    return { resultNodeId };
}

Inspector::CommandResult<Ref<JSON::ArrayOf<int>>> FrameDOMAgent::querySelectorAll(int nodeId, StringImpl* selector)
{
    Inspector::Protocol::ErrorString errorString;

    RefPtr node = assertNode(errorString, nodeId);
    if (!node)
        return makeUnexpected(errorString);
    RefPtr containerNode = dynamicDowncast<ContainerNode>(*node);
    if (!containerNode)
        return makeUnexpected("Node for given nodeId is not a container node"_s);

    auto queryResult = containerNode->querySelectorAll(selector);
    if (queryResult.hasException())
        return makeUnexpected(InspectorDOMAgent::toErrorString(queryResult.releaseException()).releaseImpl());

    auto nodes = queryResult.releaseReturnValue();

    auto nodeIds = JSON::ArrayOf<Inspector::Protocol::DOM::NodeId>::create();
    for (unsigned i = 0; i < nodes->length(); ++i) {
        RefPtr node = nodes->item(i);
        nodeIds->addItem(pushNodePathToFrontend(node.get()));
    }
    return nodeIds;
}

Inspector::CommandResult<RefPtr<StringImpl>> FrameDOMAgent::getOuterHTML(int nodeId)
{
    Inspector::Protocol::ErrorString errorString;

    RefPtr node = assertNode(errorString, nodeId);
    if (!node)
        return makeUnexpected(errorString);

    return serializeFragment(*node, SerializedNodes::SubtreeIncludingNode).releaseImpl();
}

Inspector::CommandResult<Ref<JSON::ArrayOf<RefPtr<StringImpl>>>> FrameDOMAgent::getSupportedEventNames()
{
    auto list = JSON::ArrayOf<RefPtr<StringImpl>>::create();

    for (auto& event : eventNames().allEventNames())
        list->addItem(event.impl());

    return list;
}

Inspector::CommandResultOf<RefPtr<StringImpl>, int> FrameDOMAgent::performSearch(StringImpl* query, RefPtr<JSON::Array>&& nodeIdsMoveIn, std::optional<bool>&& caseSensitive)
{
    const RefPtr nodeIds = WTF::move(nodeIdsMoveIn);
    Inspector::Protocol::ErrorString errorString;

    // FIXME: <https://webkit.org/b/316549> Search works with node granularity - number of matches within node is not calculated.
    InspectorNodeFinder finder(query, caseSensitive && *caseSensitive);

    if (nodeIds) {
        for (auto& nodeValue : *nodeIds) {
            auto nodeId = nodeValue->asInteger();
            if (!nodeId)
                return makeUnexpected("Unexpected non-integer item in given nodeIds"_s);

            RefPtr node = assertNode(errorString, *nodeId);
            if (!node)
                return makeUnexpected(errorString);

            finder.performSearch(node.get());
        }
    } else
        finder.performSearch(protect(m_document).get());

    auto searchId = generateInspectorObjectIdentifierString();

    auto& resultsVector = m_searchResults.add(searchId, Vector<RefPtr<Node>>()).iterator->value;
    for (auto& result : finder.results())
        resultsVector.append(result);

    return { { searchId.releaseImpl(), resultsVector.size() } };
}

Inspector::CommandResult<Ref<JSON::ArrayOf<int>>> FrameDOMAgent::getSearchResults(StringImpl* searchId, int fromIndex, int toIndex)
{
    auto it = m_searchResults.find(searchId);
    if (it == m_searchResults.end())
        return makeUnexpected("Missing search result for given searchId"_s);

    int size = it->value.size();
    if (fromIndex < 0 || toIndex > size || fromIndex >= toIndex)
        return makeUnexpected("Invalid search result range for given fromIndex and toIndex"_s);

    auto nodeIds = JSON::ArrayOf<Inspector::Protocol::DOM::NodeId>::create();
    for (int i = fromIndex; i < toIndex; ++i)
        nodeIds->addItem(pushNodePathToFrontend(protect((it->value)[i]).get()));
    return nodeIds;
}

Inspector::CommandResult<void> FrameDOMAgent::discardSearchResults(StringImpl* searchId)
{
    m_searchResults.remove(searchId);
    return { };
}

RefPtr<Node> FrameDOMAgent::nodeForPath(StringView path)
{
    // The path is of form "1,HTML,2,BODY,1,DIV"
    if (!m_document)
        return nullptr;

    RefPtr<Node> node = m_document;
    auto pathTokens = path.split(',');
    auto it = pathTokens.begin();
    if (it == pathTokens.end())
        return nullptr;

    for (; it != pathTokens.end(); ++it) {
        auto childNumberView = *it;
        if (++it == pathTokens.end())
            break;
        auto childNumber = parseIntegerAllowingTrailingJunk<unsigned>(childNumberView);
        if (!childNumber)
            return nullptr;

        RefPtr<Node> child;
        if (RefPtr frameOwner = dynamicDowncast<HTMLFrameOwnerElement>(*node)) {
            ASSERT(!*childNumber);
            child = frameOwner->contentDocument();
        } else {
            if (*childNumber >= InspectorDOMAgent::innerChildNodeCount(node.get()))
                return nullptr;
            child = InspectorDOMAgent::innerFirstChild(node.get());
            for (size_t j = 0; child && j < *childNumber; ++j)
                child = InspectorDOMAgent::innerNextSibling(child.get());
        }

        auto childName = *it;
        if (!child || child->nodeName() != childName)
            return nullptr;
        node = child;
    }

    return node;
}

Inspector::CommandResult<int> FrameDOMAgent::pushNodeByPathToFrontend(StringImpl* path)
{
    Inspector::Protocol::ErrorString errorString;

    if (RefPtr node = nodeForPath(path)) {
        if (auto nodeId = pushNodePathToFrontend(errorString, node.get()))
            return nodeId;
        return makeUnexpected(errorString);
    }

    return makeUnexpected("Missing node for given path"_s);
}

Inspector::CommandResult<void> FrameDOMAgent::setAllowEditingUserAgentShadowTrees(bool allow)
{
    m_allowEditingUserAgentShadowTrees = allow;
    return { };
}

Inspector::CommandResult<Ref<Inspector::Protocol::DOM::MediaStats>> FrameDOMAgent::getMediaStats(int nodeId)
{
#if ENABLE(VIDEO)
    Inspector::Protocol::ErrorString errorString;
    RefPtr element = assertElement(errorString, nodeId);
    if (!element)
        return makeUnexpected(errorString);

    RefPtr mediaElement = dynamicDowncast<HTMLMediaElement>(element);
    if (!mediaElement)
        return makeUnexpected("Node for given nodeId is not a media element"_s);

    return InspectorDOMAgent::buildMediaStats(*mediaElement);
#else
    UNUSED_PARAM(nodeId);
    return makeUnexpected("no media support"_s);
#endif
}

Inspector::CommandResult<Ref<JSON::ArrayOf<Inspector::Protocol::DOM::EventListener>>> FrameDOMAgent::getEventListenersForNode(int nodeId, std::optional<bool>&& includeAncestors)
{
    Inspector::Protocol::ErrorString errorString;

    RefPtr node = assertNode(errorString, nodeId);
    if (!node)
        return makeUnexpected(errorString);

    Vector<RefPtr<EventTarget>> ancestors;
    ancestors.append(node.get());
    if (includeAncestors.value_or(true)) {
        for (RefPtr ancestor = node->parentOrShadowHostNode(); ancestor; ancestor = ancestor->parentOrShadowHostNode())
            ancestors.append(ancestor.get());
        if (RefPtr window = node->document().window())
            ancestors.append(window.get());
    }

    struct EventListenerInfo {
        RefPtr<EventTarget> eventTarget;
        const AtomString eventType;
        const EventListenerVector eventListeners;
    };

    Vector<EventListenerInfo> eventInformation;
    Borrow borrowedAncestors { ancestors };
    for (size_t i = ancestors.size(); i; --i) {
        auto& ancestor = borrowedAncestors[i - 1];
        for (auto& eventType : ancestor->eventTypes()) {
            EventListenerVector filteredListeners;
            for (auto& listener : borrow(ancestor->eventListeners(eventType))) {
                if (listener->callback().type() == EventListener::JSEventListenerType)
                    filteredListeners.append(listener);
            }
            if (!filteredListeners.isEmpty())
                eventInformation.append({ ancestor, eventType, WTF::move(filteredListeners) });
        }
    }

    auto listeners = JSON::ArrayOf<Inspector::Protocol::DOM::EventListener>::create();

    auto addListener = [&](const Ref<RegisteredEventListener>& listener, const EventListenerInfo& info) {
        Inspector::Protocol::DOM::EventListenerId identifier = 0;
        bool disabled = false;
        RefPtr<JSC::Breakpoint> breakpoint;

        Ref eventTarget = *info.eventTarget;

        for (auto& inspectorEventListener : m_eventListenerEntries.values()) {
            if (inspectorEventListener.matches(eventTarget, info.eventType, listener->callback(), listener->useCapture())) {
                identifier = inspectorEventListener.identifier;
                disabled = inspectorEventListener.disabled;
                breakpoint = inspectorEventListener.breakpoint;
                break;
            }
        }

        if (!identifier) {
            InspectorEventListener inspectorEventListener(m_lastEventListenerId++, eventTarget, info.eventType, listener->callback(), listener->useCapture());

            identifier = inspectorEventListener.identifier;
            disabled = inspectorEventListener.disabled;

            m_eventListenerEntries.add(identifier, inspectorEventListener);
        }

        listeners->addItem(buildObjectForEventListener(listener, identifier, eventTarget, info.eventType, disabled, breakpoint));
    };

    // Get Capturing Listeners (in this order)
    size_t eventInformationLength = eventInformation.size();
    for (auto& info : borrow(eventInformation)) {
        for (auto& listener : info.eventListeners) {
            if (listener->useCapture())
                addListener(listener, info);
        }
    }

    // Get Bubbling Listeners (reverse order)
    Borrow borrowedEventInformation { eventInformation };
    for (size_t i = eventInformationLength; i; --i) {
        const EventListenerInfo& info = borrowedEventInformation[i - 1];
        for (auto& listener : info.eventListeners) {
            if (!listener->useCapture())
                addListener(listener, info);
        }
    }

    return listeners;
}

Inspector::CommandResult<void> FrameDOMAgent::setEventListenerDisabled(int eventListenerId, bool disabled)
{
    auto it = m_eventListenerEntries.find(eventListenerId);
    if (it == m_eventListenerEntries.end())
        return makeUnexpected("Missing event listener for given eventListenerId"_s);

    it->value.disabled = disabled;

    return { };
}

Inspector::CommandResult<void> FrameDOMAgent::setBreakpointForEventListener(int eventListenerId, RefPtr<JSON::Object>&& options)
{
    Inspector::Protocol::ErrorString errorString;

    auto it = m_eventListenerEntries.find(eventListenerId);
    if (it == m_eventListenerEntries.end())
        return makeUnexpected("Missing event listener for given eventListenerId"_s);

    // Events of nested frames only reach their own frame's agents.
    Ref eventTarget = *it->value.eventTarget;
    RefPtr<LocalFrame> frame;
    if (RefPtr node = dynamicDowncast<Node>(eventTarget))
        frame = node->document().frame();
    else if (RefPtr window = dynamicDowncast<LocalDOMWindow>(eventTarget))
        frame = window->frame();
    if (frame != m_inspectedFrame.ptr())
        return makeUnexpected("Not supported for event listeners outside the frame's document"_s);

    if (it->value.breakpoint)
        return makeUnexpected("Breakpoint for given eventListenerId already exists"_s);

    it->value.breakpoint = InspectorDebuggerAgent::debuggerBreakpointFromPayload(errorString, WTF::move(options));
    if (!it->value.breakpoint)
        return makeUnexpected(errorString);

    return { };
}

Inspector::CommandResult<void> FrameDOMAgent::removeBreakpointForEventListener(int eventListenerId)
{
    auto it = m_eventListenerEntries.find(eventListenerId);
    if (it == m_eventListenerEntries.end())
        return makeUnexpected("Missing event listener for given eventListenerId"_s);

    if (!it->value.breakpoint)
        return makeUnexpected("Breakpoint for given eventListenerId missing"_s);

    it->value.breakpoint = nullptr;

    return { };
}

// Stale entries are dropped here rather than on removal, since a `once` listener is removed just before it runs.
void FrameDOMAgent::didAddEventListener(EventTarget& target, const AtomString& eventType, EventListener& listener, bool capture)
{
    // Adding the same callback again creates a new EventListener, so compare by value instead of by pointer.
    m_eventListenerEntries.removeIf([&](auto& entry) {
        auto& inspectorEventListener = entry.value;
        return inspectorEventListener.eventTarget.get() == &target
            && inspectorEventListener.eventType == eventType
            && inspectorEventListener.useCapture == capture
            && *inspectorEventListener.eventListener == listener;
    });
}

bool FrameDOMAgent::isEventListenerDisabled(EventTarget& target, const AtomString& eventType, EventListener& listener, bool capture)
{
    for (auto& inspectorEventListener : m_eventListenerEntries.values()) {
        if (inspectorEventListener.matches(target, eventType, listener, capture))
            return inspectorEventListener.disabled;
    }
    return false;
}

RefPtr<JSC::Breakpoint> FrameDOMAgent::breakpointForEventListener(EventTarget& target, const AtomString& eventType, EventListener& listener, bool capture)
{
    for (auto& inspectorEventListener : m_eventListenerEntries.values()) {
        if (inspectorEventListener.matches(target, eventType, listener, capture))
            return inspectorEventListener.breakpoint;
    }
    return nullptr;
}

Inspector::Protocol::DOM::EventListenerId FrameDOMAgent::idForEventListener(EventTarget& target, const AtomString& eventType, EventListener& listener, bool capture)
{
    for (auto& inspectorEventListener : m_eventListenerEntries.values()) {
        if (inspectorEventListener.matches(target, eventType, listener, capture))
            return inspectorEventListener.identifier;
    }
    return 0;
}

// Cleared per-renderer at the start of every flex layout, so no explicit invalidation is needed.
void FrameDOMAgent::flexibleBoxRendererBeganLayout(const RenderObject& renderer)
{
    m_flexibleBoxRendererCachedItemsAtStartOfLine.remove(renderer);
}

void FrameDOMAgent::flexibleBoxRendererWrappedToNextLine(const RenderObject& renderer, size_t lineStartItemIndex)
{
    m_flexibleBoxRendererCachedItemsAtStartOfLine.ensure(renderer, [] {
        return Vector<size_t>();
    }).iterator->value.append(lineStartItemIndex);
}

Vector<size_t> FrameDOMAgent::flexibleBoxRendererCachedItemsAtStartOfLine(const RenderObject& renderer) const
{
    return m_flexibleBoxRendererCachedItemsAtStartOfLine.get(renderer);
}

Ref<Inspector::Protocol::DOM::EventListener> FrameDOMAgent::buildObjectForEventListener(const Ref<RegisteredEventListener>& registeredEventListener, Inspector::Protocol::DOM::EventListenerId identifier, EventTarget& eventTarget, const AtomString& eventType, bool disabled, const RefPtr<JSC::Breakpoint>& breakpoint)
{
    Ref<EventListener> eventListener = registeredEventListener->callback();

    String handlerName;
    int lineNumber = 0;
    int columnNumber = 0;
    String scriptID;
    if (RefPtr scriptListener = dynamicDowncast<JSEventListener>(eventListener); scriptListener && scriptListener->isolatedWorld()) {
        RefPtr<Document> document;
        if (RefPtr scriptExecutionContext = eventTarget.scriptExecutionContext())
            document = dynamicDowncast<Document>(*scriptExecutionContext);
        else if (RefPtr node = dynamicDowncast<Node>(eventTarget))
            document = node->document();

        JSC::JSObject* handlerObject = nullptr;
        JSC::JSGlobalObject* globalObject = nullptr;

        RefPtr isolatedWorld = scriptListener->isolatedWorld();
        JSC::JSLockHolder lock(isolatedWorld->vm());

        if (document) {
            handlerObject = scriptListener->ensureJSFunction(*document);
            if (RefPtr frame = document->frame()) {
                CheckedRef script = frame->script();
                // FIXME: Why do we need the canExecuteScripts check here?
                if (script->canExecuteScripts(ReasonForCallingCanExecuteScripts::NotAboutToExecuteScript))
                    globalObject = script->globalObject(*isolatedWorld);
            }
        }

        if (handlerObject && globalObject) {
            JSC::VM& vm = globalObject->vm();
            JSC::JSFunction* handlerFunction = dynamicDowncast<JSC::JSFunction>(handlerObject);

            if (!handlerFunction) {
                auto scope = DECLARE_TOP_EXCEPTION_SCOPE(vm);

                // If the handler is not actually a function, see if it implements the EventListener interface and use that.
                auto handleEventValue = handlerObject->get(globalObject, JSC::Identifiers::handleEventAtom());

                if (scope.exception()) [[unlikely]]
                    scope.clearException();

                if (handleEventValue)
                    handlerFunction = dynamicDowncast<JSC::JSFunction>(handleEventValue);
            }

            if (handlerFunction && !handlerFunction->isHostOrBuiltinFunction()) {
                // If the listener implements the EventListener interface, use the class name instead of
                // "handleEvent", unless it is a plain object.
                if (handlerFunction != handlerObject)
                    handlerName = JSC::JSObject::calculatedClassName(handlerObject);
                if (handlerName.isEmpty() || handlerName == "Object"_s)
                    handlerName = handlerFunction->calculatedDisplayName(vm);

                if (auto executable = handlerFunction->jsExecutable()) {
                    lineNumber = executable->firstLine() - 1;
                    columnNumber = executable->startColumn() - 1;
                    scriptID = executable->sourceID() == JSC::SourceProvider::nullID ? emptyString() : String::number(executable->sourceID());
                }
            }
        }
    }

    auto value = Inspector::Protocol::DOM::EventListener::create()
        .setEventListenerId(identifier)
        .setType(eventType.impl())
        .setUseCapture(registeredEventListener->useCapture())
        .setIsAttribute(eventListener->isAttribute())
        .release();
    if (RefPtr node = dynamicDowncast<Node>(eventTarget))
        value->setNodeId(pushNodePathToFrontend(node.get()));
    else if (is<LocalDOMWindow>(eventTarget))
        value->setOnWindow(true);
    if (!scriptID.isNull()) {
        auto location = Inspector::Protocol::Debugger::Location::create()
            .setScriptId(scriptID.impl())
            .setLineNumber(lineNumber)
            .release();
        location->setColumnNumber(columnNumber);
        value->setLocation(WTF::move(location));
    }
    if (!handlerName.isEmpty())
        value->setHandlerName(handlerName.impl());
    if (registeredEventListener->isPassive())
        value->setPassive(true);
    if (registeredEventListener->isOnce())
        value->setOnce(true);
    if (disabled)
        value->setDisabled(disabled);
    if (breakpoint)
        value->setHasBreakpoint(true);
    return value;
}

Inspector::CommandResult<void> FrameDOMAgent::setAttributeValue(int nodeId, StringImpl* name, StringImpl* value)
{
    Inspector::Protocol::ErrorString errorString;

    RefPtr element = assertEditableElement(errorString, nodeId);
    if (!element)
        return makeUnexpected(errorString);

    if (!m_domEditor->setAttribute(*element, AtomString { name }, AtomString { value }, errorString))
        return makeUnexpected(errorString);

    return { };
}

Inspector::CommandResult<void> FrameDOMAgent::setAttributesAsText(int nodeId, StringImpl* text, StringImpl* name)
{
    Inspector::Protocol::ErrorString errorString;

    RefPtr element = assertEditableElement(errorString, nodeId);
    if (!element)
        return makeUnexpected(errorString);

    Ref parsedElement = createHTMLElement(protect(element->document()), HTMLNames::spanTag);
    auto result = parsedElement.get().setInnerHTML(makeString("<span "_s, text, "></span>"_s));
    if (result.hasException())
        return makeUnexpected(InspectorDOMAgent::toErrorString(result.releaseException()).releaseImpl());

    RefPtr child = parsedElement->firstChild();
    if (!child)
        return makeUnexpected("Could not parse given text"_s);

    RefPtr childElement = dynamicDowncast<Element>(*child);
    if (!childElement)
        return makeUnexpected("Could not parse given text"_s);

    if (!childElement->hasAttributes() && !!name) {
        if (!m_domEditor->removeAttribute(*element, AtomString { name }, errorString))
            return makeUnexpected(errorString);
        return { };
    }

    bool foundOriginalAttribute = false;
    for (auto& attribute : childElement->attributes()) {
        auto attributeName = attribute.name().toAtomString();
        foundOriginalAttribute = foundOriginalAttribute || equal(attributeName.impl(), name);
        if (!m_domEditor->setAttribute(*element, attributeName, attribute.value(), errorString))
            return makeUnexpected(errorString);
    }

    if (!foundOriginalAttribute && StringView(name).find(deprecatedIsNotSpaceOrNewline) != notFound) {
        if (!m_domEditor->removeAttribute(*element, AtomString { name }, errorString))
            return makeUnexpected(errorString);
    }

    return { };
}

Inspector::CommandResult<void> FrameDOMAgent::removeAttribute(int nodeId, StringImpl* name)
{
    Inspector::Protocol::ErrorString errorString;

    RefPtr element = assertEditableElement(errorString, nodeId);
    if (!element)
        return makeUnexpected(errorString);

    if (!m_domEditor->removeAttribute(*element, AtomString { name }, errorString))
        return makeUnexpected(errorString);

    return { };
}

Inspector::CommandResult<void> FrameDOMAgent::removeNode(int nodeId)
{
    Inspector::Protocol::ErrorString errorString;

    RefPtr node = assertEditableNode(errorString, nodeId);
    if (!node)
        return makeUnexpected(errorString);

    RefPtr parentNode = node->parentNode();
    if (!parentNode)
        return makeUnexpected("Cannot remove detached node"_s);

    if (!m_domEditor->removeChild(*parentNode, *node, errorString))
        return makeUnexpected(errorString);

    return { };
}

Inspector::CommandResult<int> FrameDOMAgent::setNodeName(int nodeId, StringImpl* tagName)
{
    Inspector::Protocol::ErrorString errorString;

    RefPtr oldNode = assertElement(errorString, nodeId);
    if (!oldNode)
        return makeUnexpected(errorString);

    auto createElementResult = protect(oldNode->document())->createElementForBindings(AtomString { tagName });
    if (createElementResult.hasException())
        return makeUnexpected(InspectorDOMAgent::toErrorString(createElementResult.releaseException()).releaseImpl());

    auto newElement = createElementResult.releaseReturnValue();

    newElement->cloneAttributesFromElement(*oldNode);

    RefPtr<Node> child;
    while ((child = oldNode->firstChild())) {
        if (!m_domEditor->insertBefore(newElement, *child, 0, errorString))
            return makeUnexpected(errorString);
    }

    RefPtr<ContainerNode> parent = oldNode->parentNode();
    if (!m_domEditor->insertBefore(*parent, newElement.copyRef(), protect(oldNode->nextSibling()).get(), errorString))
        return makeUnexpected(errorString);
    if (!m_domEditor->removeChild(*parent, *oldNode, errorString))
        return makeUnexpected(errorString);

    auto resultNodeId = pushNodePathToFrontend(errorString, newElement.ptr());
    if (m_childrenRequested.contains(nodeId))
        pushChildNodesToFrontend(resultNodeId);

    return resultNodeId;
}

Inspector::CommandResult<void> FrameDOMAgent::setOuterHTML(int nodeId, StringImpl* outerHTML)
{
    Inspector::Protocol::ErrorString errorString;

    if (!nodeId) {
        if (!m_document)
            return makeUnexpected("Internal error: missing document"_s);
        DOMPatchSupport { *m_domEditor, protect(*m_document) }.patchDocument(outerHTML);
        return { };
    }

    RefPtr node = assertEditableNode(errorString, nodeId);
    if (!node)
        return makeUnexpected(errorString);

    Ref document = node->document();
    if (!document->isHTMLDocument() && !document->isXMLDocument())
        return makeUnexpected("Document of node for given nodeId is not HTML/XML"_s);

    Node* newNode = nullptr;
    if (!m_domEditor->setOuterHTML(*node, outerHTML, newNode, errorString))
        return makeUnexpected(errorString);

    if (!newNode)
        return { };

    auto newId = pushNodePathToFrontend(errorString, newNode);

    if (m_childrenRequested.contains(nodeId))
        pushChildNodesToFrontend(newId);

    return { };
}

Inspector::CommandResult<void> FrameDOMAgent::insertAdjacentHTML(int nodeId, StringImpl* position, StringImpl* html)
{
    Inspector::Protocol::ErrorString errorString;

    RefPtr node = assertEditableNode(errorString, nodeId);
    if (!node)
        return makeUnexpected(errorString);

    RefPtr element = dynamicDowncast<Element>(*node);
    if (!element)
        return makeUnexpected("Node for given nodeId is not an element"_s);

    if (!m_domEditor->insertAdjacentHTML(*element, position, html, errorString))
        return makeUnexpected(errorString);

    return { };
}

Inspector::CommandResult<void> FrameDOMAgent::setNodeValue(int nodeId, StringImpl* value)
{
    Inspector::Protocol::ErrorString errorString;

    RefPtr node = assertEditableNode(errorString, nodeId);
    if (!node)
        return makeUnexpected(errorString);

    RefPtr text = dynamicDowncast<Text>(*node);
    if (!text)
        return makeUnexpected("Node for given nodeId is not text"_s);

    if (!m_domEditor->replaceWholeText(*text, value, errorString))
        return makeUnexpected(errorString);

    return { };
}

Inspector::CommandResult<int> FrameDOMAgent::moveTo(int nodeId, int targetNodeId, std::optional<int>&& insertBeforeNodeId)
{
    Inspector::Protocol::ErrorString errorString;

    RefPtr node = assertEditableNode(errorString, nodeId);
    if (!node)
        return makeUnexpected(errorString);

    RefPtr targetElement = assertEditableElement(errorString, targetNodeId);
    if (!targetElement)
        return makeUnexpected(errorString);

    RefPtr<Node> anchorNode;
    if (insertBeforeNodeId && *insertBeforeNodeId) {
        anchorNode = assertEditableNode(errorString, *insertBeforeNodeId);
        if (!anchorNode)
            return makeUnexpected(errorString);
        if (anchorNode->parentNode() != targetElement)
            return makeUnexpected("Given insertBeforeNodeId must be a child of given targetNodeId"_s);
    }

    if (!m_domEditor->insertBefore(*targetElement, *node, anchorNode.get(), errorString))
        return makeUnexpected(errorString);

    return pushNodePathToFrontend(errorString, node.get());
}

Inspector::CommandResult<void> FrameDOMAgent::undo()
{
    auto result = m_history->undo();
    if (result.hasException())
        return makeUnexpected(InspectorDOMAgent::toErrorString(result.releaseException()).releaseImpl());

    return { };
}

Inspector::CommandResult<void> FrameDOMAgent::redo()
{
    auto result = m_history->redo();
    if (result.hasException())
        return makeUnexpected(InspectorDOMAgent::toErrorString(result.releaseException()).releaseImpl());

    return { };
}

Inspector::CommandResult<void> FrameDOMAgent::markUndoableState()
{
    m_history->markUndoableState();

    return { };
}

// MARK: - JS Bridge

namespace {

class InspectableFrameNode final : public CommandLineAPIHost::InspectableObject {
public:
    explicit InspectableFrameNode(Node* node)
        : m_node(node)
    {
    }

    JSC::JSValue get(JSC::JSGlobalObject& state) final
    {
        return InspectorDOMAgent::nodeAsScriptValue(state, m_node.get());
    }

private:
    const RefPtr<Node> m_node;
};

} // namespace

RefPtr<Inspector::Protocol::Runtime::RemoteObject> FrameDOMAgent::resolveNodeInternal(Node* node, StringImpl* objectGroup)
{
    if (!node)
        return nullptr;

    RefPtr document = &node->document();
    if (RefPtr templateHost = document->templateDocumentHost())
        document = WTF::move(templateHost);
    RefPtr frame = document->frame();
    if (!frame)
        return nullptr;

    auto& globalObject = mainWorldGlobalObject(*frame);
    auto injectedScript = m_injectedScriptManager->injectedScriptFor(&globalObject);
    if (injectedScript.hasNoValue())
        return nullptr;

    return injectedScript.wrapObject(InspectorDOMAgent::nodeAsScriptValue(globalObject, node), objectGroup);
}

RefPtr<Node> FrameDOMAgent::nodeForObjectId(StringImpl* objectId)
{
    auto injectedScript = m_injectedScriptManager->injectedScriptForObjectId(objectId);
    if (injectedScript.hasNoValue())
        return nullptr;

    return InspectorDOMAgent::scriptValueAsNode(injectedScript.findObjectById(objectId));
}

Inspector::CommandResult<Ref<Inspector::Protocol::Runtime::RemoteObject>> FrameDOMAgent::resolveNode(int nodeId, StringImpl* objectGroup)
{
    Inspector::Protocol::ErrorString errorString;

    RefPtr node = assertNode(errorString, nodeId);
    if (!node)
        return makeUnexpected(errorString);

    auto object = resolveNodeInternal(node.get(), objectGroup);
    if (!object)
        return makeUnexpected("Missing injected script for given nodeId"_s);

    return object.releaseNonNull();
}

Inspector::CommandResult<int> FrameDOMAgent::requestNode(StringImpl* objectId)
{
    RefPtr node = nodeForObjectId(objectId);
    if (!node)
        return makeUnexpected("Missing node for given objectId"_s);

    Inspector::Protocol::ErrorString errorString;
    auto nodeId = pushNodePathToFrontend(errorString, node.get());
    if (!nodeId)
        return makeUnexpected(errorString);

    return nodeId;
}

Inspector::CommandResult<int> FrameDOMAgent::requestFrameOwner(StringImpl* frameId)
{
    Inspector::Protocol::ErrorString errorString;

    RefPtr ownerElement = assertChildFrameOwner(errorString, frameId);
    if (!ownerElement)
        return makeUnexpected(errorString);

    auto nodeId = pushNodePathToFrontend(errorString, ownerElement.get());
    if (!nodeId)
        return makeUnexpected(errorString);

    return nodeId;
}

Inspector::CommandResult<void> FrameDOMAgent::focus(int nodeId)
{
    Inspector::Protocol::ErrorString errorString;

    RefPtr element = assertElement(errorString, nodeId);
    if (!element)
        return makeUnexpected(errorString);
    if (!element->isFocusable())
        return makeUnexpected("Element for given nodeId is not focusable"_s);

    element->focus();

    return { };
}

Inspector::CommandResult<void> FrameDOMAgent::setInspectedNode(int nodeId)
{
    Inspector::Protocol::ErrorString errorString;

    RefPtr node = assertNode(errorString, nodeId);
    if (!node)
        return makeUnexpected(errorString);

    if (node->isInUserAgentShadowTree() && !m_allowEditingUserAgentShadowTrees)
        return makeUnexpected("Node for given nodeId is in a shadow tree"_s);

    m_inspectedNode = node;

    if (RefPtr commandLineAPIHost = downcast<WebInjectedScriptManager>(m_injectedScriptManager.get()).commandLineAPIHost())
        commandLineAPIHost->addInspectedObject(makeUnique<InspectableFrameNode>(node.get()));

    return { };
}

Inspector::CommandResult<void> FrameDOMAgent::clearInspectedNode()
{
    m_inspectedNode = nullptr;

    if (RefPtr commandLineAPIHost = downcast<WebInjectedScriptManager>(m_injectedScriptManager).commandLineAPIHost())
        commandLineAPIHost->clearInspectedObject();

    return { };
}

// MARK: - Highlighting

void FrameDOMAgent::innerHighlightQuad(std::unique_ptr<FloatQuad> quad, RefPtr<JSON::Object>&& color, RefPtr<JSON::Object>&& outlineColor, std::optional<bool>&& usePageCoordinates)
{
    auto highlightConfig = makeUnique<InspectorOverlay::Highlight::Config>();
    highlightConfig->content = parseInspectorColor(WTF::move(color)).value_or(Color::transparentBlack);
    highlightConfig->contentOutline = parseInspectorColor(WTF::move(outlineColor)).value_or(Color::transparentBlack);
    highlightConfig->usePageCoordinates = usePageCoordinates ? *usePageCoordinates : false;
    protect(overlay())->highlightQuad(WTF::move(quad), *highlightConfig);
}

Inspector::CommandResult<void> FrameDOMAgent::highlightRect(int x, int y, int width, int height, RefPtr<JSON::Object>&& color, RefPtr<JSON::Object>&& outlineColor, std::optional<bool>&& usePageCoordinates)
{
    auto quad = makeUnique<FloatQuad>(FloatRect(x, y, width, height));
    innerHighlightQuad(WTF::move(quad), WTF::move(color), WTF::move(outlineColor), WTF::move(usePageCoordinates));

    return { };
}

Inspector::CommandResult<void> FrameDOMAgent::highlightQuad(Ref<JSON::Array>&& quadObject, RefPtr<JSON::Object>&& color, RefPtr<JSON::Object>&& outlineColor, std::optional<bool>&& usePageCoordinates)
{
    auto quad = makeUnique<FloatQuad>();
    if (!parseInspectorQuad(WTF::move(quadObject), quad.get()))
        return makeUnexpected("Unexpected invalid quad"_s);

    innerHighlightQuad(WTF::move(quad), WTF::move(color), WTF::move(outlineColor), WTF::move(usePageCoordinates));

    return { };
}

Inspector::CommandResult<void> FrameDOMAgent::highlightSelector(StringImpl* selectorString, StringImpl* frameId, Ref<JSON::Object>&& highlightInspectorObject, RefPtr<JSON::Object>&& gridOverlayInspectorObject, RefPtr<JSON::Object>&& flexOverlayInspectorObject, std::optional<bool>&& showRulers)
{
    Inspector::Protocol::ErrorString errorString;

    auto highlightConfig { highlightConfigFromInspectorObject(errorString, WTF::move(highlightInspectorObject)) };
    if (!highlightConfig)
        return makeUnexpected(errorString);

    bool providedGridOverlayConfig { !!gridOverlayInspectorObject };
    auto gridOverlayConfig { gridOverlayConfigFromInspectorObject(errorString, WTF::move(gridOverlayInspectorObject)) };
    if (providedGridOverlayConfig && !gridOverlayConfig)
        return makeUnexpected(errorString);

    bool providedFlexOverlayConfig { !!flexOverlayInspectorObject };
    auto flexOverlayConfig { flexOverlayConfigFromInspectorObject(errorString, WTF::move(flexOverlayInspectorObject)) };
    if (providedFlexOverlayConfig && !flexOverlayConfig)
        return makeUnexpected(errorString);

    // Compare the FrameIdentifier only: the hosting process in a frame ID can be stale.
    if (!isEmpty(frameId)) {
        auto parsedFrameId { IdentifierRegistry::parseProtocolFrameId(frameId) };
        if (!parsedFrameId || parsedFrameId->second != m_inspectedFrame->frameID())
            return makeUnexpected("Missing frame for given frameId"_s);
    }

    RefPtr document { m_document };
    if (!document)
        return makeUnexpected("Missing document of frame for given frameId"_s);

    auto nodes { InspectorDOMAgent::nodesMatchingSelectorForHighlight(*document, selectorString) };
    if (!nodes)
        return { };

    protect(overlay())->highlightNodeList(StaticNodeList::create(WTF::move(*nodes)), *highlightConfig, WTF::move(gridOverlayConfig), WTF::move(flexOverlayConfig), showRulers && *showRulers);

    return { };
}

Inspector::CommandResult<void> FrameDOMAgent::highlightNode(std::optional<int>&& nodeId, StringImpl* objectId, Ref<JSON::Object>&& highlightInspectorObject, RefPtr<JSON::Object>&& gridOverlayInspectorObject, RefPtr<JSON::Object>&& flexOverlayInspectorObject, std::optional<bool>&& showRulers)
{
    return innerHighlightNode(WTF::move(nodeId), objectId, WTF::move(highlightInspectorObject), WTF::move(gridOverlayInspectorObject), WTF::move(flexOverlayInspectorObject), WTF::move(showRulers));
}

Inspector::CommandResult<void> FrameDOMAgent::innerHighlightNode(std::optional<int>&& nodeId, StringImpl* objectId, Ref<JSON::Object>&& highlightInspectorObject, RefPtr<JSON::Object>&& gridOverlayInspectorObject, RefPtr<JSON::Object>&& flexOverlayInspectorObject, std::optional<bool>&& showRulers)
{
    Inspector::Protocol::ErrorString errorString;

    RefPtr<Node> node;
    if (nodeId)
        node = assertNode(errorString, *nodeId);
    else if (!isEmpty(objectId)) {
        node = nodeForObjectId(objectId);
        if (!node)
            errorString = "Missing node for given objectId"_s;
    } else
        errorString = "Either nodeId or objectId must be specified"_s;

    if (!node)
        return makeUnexpected(errorString);

    auto highlightConfig = highlightConfigFromInspectorObject(errorString, WTF::move(highlightInspectorObject));
    if (!highlightConfig)
        return makeUnexpected(errorString);

    bool providedGridOverlayConfig = gridOverlayInspectorObject;
    auto gridOverlayConfig = gridOverlayConfigFromInspectorObject(errorString, WTF::move(gridOverlayInspectorObject));
    if (providedGridOverlayConfig && !gridOverlayConfig)
        return makeUnexpected(errorString);

    bool providedFlexOverlayConfig = flexOverlayInspectorObject;
    auto flexOverlayConfig = flexOverlayConfigFromInspectorObject(errorString, WTF::move(flexOverlayInspectorObject));
    if (providedFlexOverlayConfig && !flexOverlayConfig)
        return makeUnexpected(errorString);

    protect(overlay())->highlightNode(node.get(), *highlightConfig, WTF::move(gridOverlayConfig), WTF::move(flexOverlayConfig), showRulers && *showRulers);

    return { };
}

Inspector::CommandResult<void> FrameDOMAgent::highlightNodeList(Ref<JSON::Array>&& nodeIds, Ref<JSON::Object>&& highlightInspectorObject, RefPtr<JSON::Object>&& gridOverlayInspectorObject, RefPtr<JSON::Object>&& flexOverlayInspectorObject, std::optional<bool>&& showRulers)
{
    return innerHighlightNodeList(WTF::move(nodeIds), WTF::move(highlightInspectorObject), WTF::move(gridOverlayInspectorObject), WTF::move(flexOverlayInspectorObject), WTF::move(showRulers));
}

Inspector::CommandResult<void> FrameDOMAgent::innerHighlightNodeList(Ref<JSON::Array>&& nodeIdsMoveIn, Ref<JSON::Object>&& highlightInspectorObject, RefPtr<JSON::Object>&& gridOverlayInspectorObject, RefPtr<JSON::Object>&& flexOverlayInspectorObject, std::optional<bool>&& showRulers)
{
    const Ref nodeIds = WTF::move(nodeIdsMoveIn);
    Inspector::Protocol::ErrorString errorString;

    Vector<Ref<Node>> nodes;
    for (auto& nodeIdValue : nodeIds.get()) {
        auto nodeId = nodeIdValue->asInteger();
        if (!nodeId)
            return makeUnexpected("Unexpected non-integer item in given nodeIds"_s);

        // A node may have been removed between the frontend sending this and the backend running it.
        // Highlight as many as still resolve rather than failing the whole command.
        Inspector::Protocol::ErrorString ignored;
        RefPtr node = assertNode(ignored, *nodeId);
        if (!node)
            continue;

        nodes.append(*node);
    }

    auto highlightConfig = highlightConfigFromInspectorObject(errorString, WTF::move(highlightInspectorObject));
    if (!highlightConfig)
        return makeUnexpected(errorString);

    bool providedGridOverlayConfig = gridOverlayInspectorObject;
    auto gridOverlayConfig = gridOverlayConfigFromInspectorObject(errorString, WTF::move(gridOverlayInspectorObject));
    if (providedGridOverlayConfig && !gridOverlayConfig)
        return makeUnexpected(errorString);

    bool providedFlexOverlayConfig = flexOverlayInspectorObject;
    auto flexOverlayConfig = flexOverlayConfigFromInspectorObject(errorString, WTF::move(flexOverlayInspectorObject));
    if (providedFlexOverlayConfig && !flexOverlayConfig)
        return makeUnexpected(errorString);

    protect(overlay())->highlightNodeList(StaticNodeList::create(WTF::move(nodes)), *highlightConfig, WTF::move(gridOverlayConfig), WTF::move(flexOverlayConfig), showRulers && *showRulers);

    return { };
}

Inspector::CommandResult<void> FrameDOMAgent::hideHighlight()
{
    protect(overlay())->hideHighlight();

    return { };
}

Inspector::CommandResult<void> FrameDOMAgent::highlightFrame(StringImpl* frameId, RefPtr<JSON::Object>&& color, RefPtr<JSON::Object>&& outlineColor)
{
    Inspector::Protocol::ErrorString errorString;

    RefPtr ownerElement = assertChildFrameOwner(errorString, frameId);
    if (!ownerElement)
        return makeUnexpected(errorString);

    auto highlightConfig = makeUnique<InspectorOverlay::Highlight::Config>();
    highlightConfig->showInfo = true; // Always show tooltips for frames.
    highlightConfig->content = parseInspectorColor(WTF::move(color)).value_or(Color::transparentBlack);
    highlightConfig->contentOutline = parseInspectorColor(WTF::move(outlineColor)).value_or(Color::transparentBlack);
    protect(overlay())->highlightNode(ownerElement.get(), *highlightConfig);

    return { };
}

// MARK: - Element Selection

Inspector::CommandResult<void> FrameDOMAgent::setInspectModeEnabled(bool enabled, RefPtr<JSON::Object>&& highlightConfig, RefPtr<JSON::Object>&& gridOverlayConfig, RefPtr<JSON::Object>&& flexOverlayConfig, std::optional<bool>&& showRulers)
{
    Inspector::Protocol::ErrorString errorString;

    setSearchingForNode(errorString, enabled, WTF::move(highlightConfig), WTF::move(gridOverlayConfig), WTF::move(flexOverlayConfig), showRulers.value_or(false));

    if (!!errorString)
        return makeUnexpected(errorString);

    return { };
}

void FrameDOMAgent::setSearchingForNode(Inspector::Protocol::ErrorString& errorString, bool enabled, RefPtr<JSON::Object>&& highlightInspectorObject, RefPtr<JSON::Object>&& gridOverlayInspectorObject, RefPtr<JSON::Object>&& flexOverlayInspectorObject, bool showRulers)
{
    if (m_searchingForNode == enabled)
        return;

    if (enabled) {
        auto highlightConfig = highlightConfigFromInspectorObject(errorString, WTF::move(highlightInspectorObject));
        if (!highlightConfig)
            return;

        bool providedGridOverlayConfig = gridOverlayInspectorObject;
        auto gridOverlayConfig = gridOverlayConfigFromInspectorObject(errorString, WTF::move(gridOverlayInspectorObject));
        if (providedGridOverlayConfig && !gridOverlayConfig)
            return;

        bool providedFlexOverlayConfig = flexOverlayInspectorObject;
        auto flexOverlayConfig = flexOverlayConfigFromInspectorObject(errorString, WTF::move(flexOverlayInspectorObject));
        if (providedFlexOverlayConfig && !flexOverlayConfig)
            return;

        m_inspectModeHighlightConfig = WTF::move(highlightConfig);
        m_inspectModeGridOverlayConfig = WTF::move(gridOverlayConfig);
        m_inspectModeFlexOverlayConfig = WTF::move(flexOverlayConfig);
        m_inspectModeShowRulers = showRulers;
    }

    m_searchingForNode = enabled;

    if (m_searchingForNode)
        highlightMousedOverNode();
    else
        std::ignore = hideHighlight();

    // Unlike the page agent, the backend client is not notified here (neither didSetSearchingForNode()
    // nor elementSelectionChanged()). Both are page-wide UI state, and every frame target sharing this
    // page would otherwise fight over them as the frontend enables or disables the picker on each target.
}

bool FrameDOMAgent::ownsElementSelection() const
{
    // Frames whose local root is the main frame belong to the page target. The page agent exists only in
    // the main frame's process, so every frame under another local root selects its own elements.
    Ref frame = m_inspectedFrame;
    return m_searchingForNode && !frame->rootFrame().isMainFrame();
}

void FrameDOMAgent::highlightMousedOverNode()
{
    RefPtr node = m_mousedOverNode;
    if (node && node->isTextNode())
        node = node->parentNode();
    if (!node)
        return;

    if (!m_inspectModeHighlightConfig)
        return;

    if (!ownsElementSelection())
        return;

    protect(overlay())->highlightNode(node.get(), *m_inspectModeHighlightConfig, m_inspectModeGridOverlayConfig, m_inspectModeFlexOverlayConfig, m_inspectModeShowRulers);
}

void FrameDOMAgent::mouseDidMoveOverElement(const HitTestResult& result, OptionSet<PlatformEventModifier>)
{
    m_mousedOverNode = result.innerNode();

    if (!m_searchingForNode)
        return;

    highlightMousedOverNode();
}

void FrameDOMAgent::mouseDidLeaveFrame()
{
    if (!std::exchange(m_mousedOverNode, nullptr))
        return;

    if (!m_searchingForNode)
        return;

    std::ignore = hideHighlight();
}

bool FrameDOMAgent::handleTouchEvent(Node& node)
{
    if (!ownsElementSelection())
        return false;

    if (m_inspectModeHighlightConfig) {
        protect(overlay())->highlightNode(&node, *m_inspectModeHighlightConfig, m_inspectModeGridOverlayConfig, m_inspectModeFlexOverlayConfig, m_inspectModeShowRulers);
        inspect(node);
        return true;
    }

    return false;
}

bool FrameDOMAgent::handleMousePress()
{
    if (!ownsElementSelection())
        return false;

    if (RefPtr node = protect(overlay())->highlightedNode()) {
        inspect(*node);
        return true;
    }

    return false;
}

void FrameDOMAgent::inspect(Node& inspectedNode)
{
    Inspector::Protocol::ErrorString ignored;
    RefPtr node = &inspectedNode;
    setSearchingForNode(ignored, false, nullptr, nullptr, nullptr, false);

    if (!node->isElementNode() && !node->isDocumentNode())
        node = node->parentNode();
    m_nodeToFocus = node;

    if (!m_nodeToFocus)
        return;

    focusNode();
}

void FrameDOMAgent::focusNode()
{
    // FIXME: <https://webkit.org/b/213499> Web Inspector: allow DOM nodes to be instrumented at any point, regardless of whether the main document has also been instrumented
    if (!m_documentRequested)
        return;

    if (!m_document || !m_nodeToId.contains(*m_document))
        return;

    auto node = std::exchange(m_nodeToFocus, nullptr);
    if (!node)
        return;

    // DOM.inspect is routed by the frontend to this frame target's tree without minting a RemoteObject.
    Inspector::Protocol::ErrorString ignored;
    if (auto nodeId = pushNodePathToFrontend(ignored, node.get()))
        m_frontendDispatcher->inspect(nodeId);
}

// MARK: - Layout Overlays

Inspector::CommandResult<void> FrameDOMAgent::showGridOverlay(int nodeId, Ref<JSON::Object>&& gridOverlayInspectorObject)
{
    Inspector::Protocol::ErrorString errorString;
    RefPtr node = assertNode(errorString, nodeId);
    if (!node)
        return makeUnexpected(errorString);

    auto config = gridOverlayConfigFromInspectorObject(errorString, WTF::move(gridOverlayInspectorObject));
    if (!config)
        return makeUnexpected(errorString);

    std::ignore = protect(overlay())->setGridOverlayForNode(*node, *config);

    return { };
}

Inspector::CommandResult<void> FrameDOMAgent::hideGridOverlay(std::optional<int>&& nodeId)
{
    if (nodeId) {
        Inspector::Protocol::ErrorString errorString;
        RefPtr node = assertNode(errorString, *nodeId);
        if (!node)
            return makeUnexpected(errorString);

        return protect(overlay())->clearGridOverlayForNode(*node);
    }

    protect(overlay())->clearAllGridOverlays();

    return { };
}

Inspector::CommandResult<void> FrameDOMAgent::showFlexOverlay(int nodeId, Ref<JSON::Object>&& flexOverlayInspectorObject)
{
    Inspector::Protocol::ErrorString errorString;
    RefPtr node = assertNode(errorString, nodeId);
    if (!node)
        return makeUnexpected(errorString);

    auto config = flexOverlayConfigFromInspectorObject(errorString, WTF::move(flexOverlayInspectorObject));
    if (!config)
        return makeUnexpected(errorString);

    std::ignore = protect(overlay())->setFlexOverlayForNode(*node, *config);

    return { };
}

Inspector::CommandResult<void> FrameDOMAgent::hideFlexOverlay(std::optional<int>&& nodeId)
{
    if (nodeId) {
        Inspector::Protocol::ErrorString errorString;
        RefPtr node = assertNode(errorString, *nodeId);
        if (!node)
            return makeUnexpected(errorString);

        return protect(overlay())->clearFlexOverlayForNode(*node);
    }

    protect(overlay())->clearAllFlexOverlays();

    return { };
}

// MARK: - Accessibility

void FrameDOMAgent::processAccessibilityChildren(AXCoreObject& axObject, JSON::ArrayOf<Inspector::Protocol::DOM::NodeId>& childNodeIds)
{
    const auto& children = axObject.unignoredChildren();
    if (!children.size())
        return;

    for (const auto& childObject : borrow(children)) {
        if (RefPtr childNode = childObject->node())
            childNodeIds.addItem(pushNodePathToFrontend(childNode.get()));
        else
            processAccessibilityChildren(childObject.get(), childNodeIds);
    }
}

Ref<Inspector::Protocol::DOM::AccessibilityProperties> FrameDOMAgent::buildObjectForAccessibilityProperties(Node& node)
{
    AXObjectCache::enableAccessibility();

    RefPtr<Node> activeDescendantNode;
    bool busy = false;
    auto checked = Inspector::Protocol::DOM::AccessibilityProperties::Checked::False;
    auto switchState = Inspector::Protocol::DOM::AccessibilityProperties::SwitchState::Off;
    RefPtr<JSON::ArrayOf<Inspector::Protocol::DOM::NodeId>> childNodeIds;
    RefPtr<JSON::ArrayOf<Inspector::Protocol::DOM::NodeId>> controlledNodeIds;
    auto currentState = Inspector::Protocol::DOM::AccessibilityProperties::Current::False;
    bool exists = false;
    bool expanded = false;
    bool disabled = false;
    RefPtr<JSON::ArrayOf<Inspector::Protocol::DOM::NodeId>> flowedNodeIds;
    bool focused = false;
    bool ignored = true;
    bool ignoredByDefault = false;
    auto invalid = Inspector::Protocol::DOM::AccessibilityProperties::Invalid::False;
    bool hidden = false;
    String label;
    bool liveRegionAtomic = false;
    RefPtr<JSON::ArrayOf<RefPtr<StringImpl>>> liveRegionRelevant;
    auto liveRegionStatus = Inspector::Protocol::DOM::AccessibilityProperties::LiveRegionStatus::Off;
    RefPtr<Node> mouseEventNode;
    RefPtr<JSON::ArrayOf<Inspector::Protocol::DOM::NodeId>> ownedNodeIds;
    RefPtr<Node> parentNode;
    bool pressed = false;
    bool readonly = false;
    bool required = false;
    String role;
    bool selected = false;
    RefPtr<JSON::ArrayOf<Inspector::Protocol::DOM::NodeId>> selectedChildNodeIds;
    bool isSwitch = false;
    bool supportsChecked = false;
    bool supportsExpanded = false;
    bool supportsLiveRegion = false;
    bool supportsPressed = false;
    bool supportsRequired = false;
    bool supportsFocused = false;
    bool isPopupButton = false;
    int headingLevel = 0;
    unsigned hierarchicalLevel = 0;
    unsigned level = 0;

    if (CheckedPtr axObjectCache = protect(node.document())->axObjectCache()) {
        if (RefPtr axObject = axObjectCache->getOrCreate(node)) {

            if (RefPtr activeDescendant = axObject->activeDescendant())
                activeDescendantNode = activeDescendant->node();

            RefPtr current = axObject;
            while (!busy && current) {
                busy = current->isBusy();
                current = current->parentObject();
            }

            isSwitch = axObject->isSwitch();
            supportsChecked = axObject->supportsChecked();
            if (supportsChecked) {
                AccessibilityButtonState checkValue = axObject->checkboxOrRadioValue();
                if (checkValue == AccessibilityButtonState::On) {
                    if (isSwitch)
                        switchState = Inspector::Protocol::DOM::AccessibilityProperties::SwitchState::On;
                    else
                        checked = Inspector::Protocol::DOM::AccessibilityProperties::Checked::True;
                } else if (checkValue == AccessibilityButtonState::Mixed && !isSwitch)
                    checked = Inspector::Protocol::DOM::AccessibilityProperties::Checked::Mixed;
                else if (axObject->isChecked()) {
                    if (isSwitch)
                        switchState = Inspector::Protocol::DOM::AccessibilityProperties::SwitchState::On;
                    else
                        checked = Inspector::Protocol::DOM::AccessibilityProperties::Checked::True;
                }
            }

            if (!axObject->children().isEmpty()) {
                childNodeIds = JSON::ArrayOf<Inspector::Protocol::DOM::NodeId>::create();
                processAccessibilityChildren(*axObject, *childNodeIds);
            }

            auto controlledElements = axObject->elementsFromAttribute(HTMLNames::aria_controlsAttr);
            if (controlledElements.size()) {
                controlledNodeIds = JSON::ArrayOf<Inspector::Protocol::DOM::NodeId>::create();
                for (auto& controlledElement : borrow(controlledElements)) {
                    if (auto controlledElementId = pushNodePathToFrontend(controlledElement.ptr()))
                        controlledNodeIds->addItem(controlledElementId);
                }
            }

            switch (axObject->currentState()) {
            case AccessibilityCurrentState::False:
                currentState = Inspector::Protocol::DOM::AccessibilityProperties::Current::False;
                break;
            case AccessibilityCurrentState::Page:
                currentState = Inspector::Protocol::DOM::AccessibilityProperties::Current::Page;
                break;
            case AccessibilityCurrentState::Step:
                currentState = Inspector::Protocol::DOM::AccessibilityProperties::Current::Step;
                break;
            case AccessibilityCurrentState::Location:
                currentState = Inspector::Protocol::DOM::AccessibilityProperties::Current::Location;
                break;
            case AccessibilityCurrentState::Date:
                currentState = Inspector::Protocol::DOM::AccessibilityProperties::Current::Date;
                break;
            case AccessibilityCurrentState::Time:
                currentState = Inspector::Protocol::DOM::AccessibilityProperties::Current::Time;
                break;
            case AccessibilityCurrentState::True:
                currentState = Inspector::Protocol::DOM::AccessibilityProperties::Current::True;
                break;
            }

            disabled = !axObject->isEnabled();
            exists = true;

            supportsExpanded = axObject->supportsExpanded();
            if (supportsExpanded)
                expanded = axObject->isExpanded();

            auto flowedElements = axObject->elementsFromAttribute(HTMLNames::aria_flowtoAttr);
            if (flowedElements.size()) {
                flowedNodeIds = JSON::ArrayOf<Inspector::Protocol::DOM::NodeId>::create();
                for (auto& flowedElement : borrow(flowedElements)) {
                    if (auto flowedElementId = pushNodePathToFrontend(flowedElement.ptr()))
                        flowedNodeIds->addItem(flowedElementId);
                }
            }

            if (is<Element>(node)) {
                supportsFocused = axObject->canSetFocusAttribute();
                if (supportsFocused)
                    focused = axObject->isFocused();
            }

            ignored = axObject->isIgnored();
            ignoredByDefault = axObject->isIgnoredByDefault();

            String invalidValue = axObject->invalidStatusIncludingInferred();
            if (invalidValue == "false"_s)
                invalid = Inspector::Protocol::DOM::AccessibilityProperties::Invalid::False;
            else if (invalidValue == "grammar"_s)
                invalid = Inspector::Protocol::DOM::AccessibilityProperties::Invalid::Grammar;
            else if (invalidValue == "spelling"_s)
                invalid = Inspector::Protocol::DOM::AccessibilityProperties::Invalid::Spelling;
            else
                invalid = Inspector::Protocol::DOM::AccessibilityProperties::Invalid::True;

            if (axObject->isHidden())
                hidden = true;

            label = axObject->computedLabel();

            if (axObject->supportsLiveRegion()) {
                supportsLiveRegion = true;
                liveRegionAtomic = axObject->liveRegionAtomic();

                auto ariaRelevantAttrValue = axObject->liveRegionRelevant();
                if (!ariaRelevantAttrValue.isEmpty()) {
                    String ariaRelevantAdditions = Inspector::Protocol::Helpers::getEnumConstantValue(Inspector::Protocol::DOM::LiveRegionRelevant::Additions);
                    String ariaRelevantRemovals = Inspector::Protocol::Helpers::getEnumConstantValue(Inspector::Protocol::DOM::LiveRegionRelevant::Removals);
                    String ariaRelevantText = Inspector::Protocol::Helpers::getEnumConstantValue(Inspector::Protocol::DOM::LiveRegionRelevant::Text);
                    liveRegionRelevant = JSON::ArrayOf<RefPtr<StringImpl>>::create();
                    SpaceSplitString values(AtomString { ariaRelevantAttrValue }, SpaceSplitString::ShouldFoldCase::Yes);
                    if (values.contains("all"_s)) {
                        liveRegionRelevant->addItem(ariaRelevantAdditions.impl());
                        liveRegionRelevant->addItem(ariaRelevantRemovals.impl());
                        liveRegionRelevant->addItem(ariaRelevantText.impl());
                    } else {
                        if (values.contains(AtomString { ariaRelevantAdditions }))
                            liveRegionRelevant->addItem(ariaRelevantAdditions.impl());
                        if (values.contains(AtomString { ariaRelevantRemovals }))
                            liveRegionRelevant->addItem(ariaRelevantRemovals.impl());
                        if (values.contains(AtomString { ariaRelevantText }))
                            liveRegionRelevant->addItem(ariaRelevantText.impl());
                    }
                }

                String ariaLive = axObject->liveRegionStatus();
                if (ariaLive == "assertive"_s)
                    liveRegionStatus = Inspector::Protocol::DOM::AccessibilityProperties::LiveRegionStatus::Assertive;
                else if (ariaLive == "polite"_s)
                    liveRegionStatus = Inspector::Protocol::DOM::AccessibilityProperties::LiveRegionStatus::Polite;
            }

            if (RefPtr clickableObject = axObject->clickableSelfOrAncestor(ClickHandlerFilter::IncludeBody))
                mouseEventNode = clickableObject->node();

            if (axObject->supportsARIAOwns()) {
                auto ownedElements = axObject->elementsFromAttribute(HTMLNames::aria_ownsAttr);
                if (ownedElements.size()) {
                    ownedNodeIds = JSON::ArrayOf<Inspector::Protocol::DOM::NodeId>::create();
                    for (auto& ownedElement : borrow(ownedElements)) {
                        if (auto ownedElementId = pushNodePathToFrontend(ownedElement.ptr()))
                            ownedNodeIds->addItem(ownedElementId);
                    }
                }
            }

            if (RefPtr parentObject = axObject->parentObjectUnignored())
                parentNode = parentObject->node();

            supportsPressed = axObject->pressedIsPresent();
            if (supportsPressed)
                pressed = axObject->isPressed();

            if (axObject->isTextControl())
                readonly = !axObject->canSetValueAttribute();

            supportsRequired = axObject->supportsRequiredAttribute();
            if (supportsRequired)
                required = axObject->isRequired();

            role = axObject->computedRoleString();
            selected = axObject->isSelected();

            auto selectedChildren = axObject->selectedChildren();
            if (selectedChildren.size()) {
                selectedChildNodeIds = JSON::ArrayOf<Inspector::Protocol::DOM::NodeId>::create();
                for (auto& selectedChildObject : borrow(selectedChildren)) {
                    if (RefPtr selectedChildNode = selectedChildObject->node()) {
                        if (auto selectedChildNodeId = pushNodePathToFrontend(selectedChildNode.get()))
                            selectedChildNodeIds->addItem(selectedChildNodeId);
                    }
                }
            }

            headingLevel = axObject->headingLevel();
            hierarchicalLevel = axObject->hierarchicalLevel();

            level = hierarchicalLevel ? hierarchicalLevel : headingLevel;
            isPopupButton = axObject->isPopUpButton() || axObject->selfOrAncestorLinkHasPopup();
        }
    }

    auto value = Inspector::Protocol::DOM::AccessibilityProperties::create()
        .setExists(exists)
        .setLabel(label.impl())
        .setRole(role.impl())
        .setNodeId(pushNodePathToFrontend(&node))
        .release();

    if (exists) {
        if (activeDescendantNode) {
            if (auto activeDescendantNodeId = pushNodePathToFrontend(activeDescendantNode.get()))
                value->setActiveDescendantNodeId(activeDescendantNodeId);
        }
        if (busy)
            value->setBusy(busy);

        if (isSwitch)
            value->setSwitchState(switchState);
        else if (supportsChecked)
            value->setChecked(checked);

        if (childNodeIds)
            value->setChildNodeIds(childNodeIds.releaseNonNull());
        if (controlledNodeIds)
            value->setControlledNodeIds(controlledNodeIds.releaseNonNull());
        if (currentState != Inspector::Protocol::DOM::AccessibilityProperties::Current::False)
            value->setCurrent(currentState);
        if (disabled)
            value->setDisabled(disabled);
        if (supportsExpanded)
            value->setExpanded(expanded);
        if (flowedNodeIds)
            value->setFlowedNodeIds(flowedNodeIds.releaseNonNull());
        if (supportsFocused)
            value->setFocused(focused);
        if (ignored)
            value->setIgnored(ignored);
        if (ignoredByDefault)
            value->setIgnoredByDefault(ignoredByDefault);
        if (invalid != Inspector::Protocol::DOM::AccessibilityProperties::Invalid::False)
            value->setInvalid(invalid);
        if (hidden)
            value->setHidden(hidden);
        if (supportsLiveRegion) {
            value->setLiveRegionAtomic(liveRegionAtomic);
            if (liveRegionRelevant && liveRegionRelevant->length())
                value->setLiveRegionRelevant(liveRegionRelevant.releaseNonNull());
            value->setLiveRegionStatus(liveRegionStatus);
        }
        if (mouseEventNode) {
            if (auto mouseEventNodeId = pushNodePathToFrontend(mouseEventNode))
                value->setMouseEventNodeId(mouseEventNodeId);
        }
        if (ownedNodeIds)
            value->setOwnedNodeIds(ownedNodeIds.releaseNonNull());
        if (parentNode) {
            if (auto parentNodeId = pushNodePathToFrontend(parentNode.get()))
                value->setParentNodeId(parentNodeId);
        }
        if (supportsPressed)
            value->setPressed(pressed);
        if (readonly)
            value->setReadonly(readonly);
        if (supportsRequired)
            value->setRequired(required);
        if (selected)
            value->setSelected(selected);
        if (selectedChildNodeIds)
            value->setSelectedChildNodeIds(selectedChildNodeIds.releaseNonNull());

        if (headingLevel)
            value->setHeadingLevel(level);
        else if (level)
            value->setHierarchyLevel(level);
        if (isPopupButton)
            value->setIsPopUpButton(isPopupButton);
    }

    return value;
}

Inspector::CommandResult<Ref<Inspector::Protocol::DOM::AccessibilityProperties>> FrameDOMAgent::getAccessibilityPropertiesForNode(int nodeId)
{
    Inspector::Protocol::ErrorString errorString;

    RefPtr node = assertNode(errorString, nodeId);
    if (!node)
        return makeUnexpected(errorString);

    return buildObjectForAccessibilityProperties(*node);
}

} // namespace WebCore
