/*
 * Copyright (C) 1999 Lars Knoll (knoll@kde.org)
 *           (C) 1999 Antti Koivisto (koivisto@kde.org)
 *           (C) 2001 Dirk Mueller (mueller@kde.org)
 * Copyright (C) 2004-2026 Apple Inc. All rights reserved.
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Library General Public
 * License as published by the Free Software Foundation; either
 * version 2 of the License, or (at your option) any later version.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Library General Public License for more details.
 *
 * You should have received a copy of the GNU Library General Public License
 * along with this library; see the file COPYING.LIB.  If not, write to
 * the Free Software Foundation, Inc., 51 Franklin Street, Fifth Floor,
 * Boston, MA 02110-1301, USA.
 */

#include "config.h"
#include "ContainerNode.h"

#include "AXObjectCache.h"
#include "AllDescendantsCollection.h"
#include "ChildChangeInvalidation.h"
#include "ChildListMutationScope.h"
#include "ClassCollection.h"
#include "CommonAtomStrings.h"
#include "CommonVM.h"
#include "ContainerNodeAlgorithms.h"
#include "ContainerNodeInlines.h"
#include "CustomElementReactionQueue.h"
#include "DocumentInlines.h"
#include "DocumentQuirks.h"
#include "Editor.h"
#include "ElementChildIteratorInlines.h"
#include "ElementRareData.h"
#include "ElementTraversal.h"
#include "EventNames.h"
#include "FloatRect.h"
#include "GenericCachedHTMLCollection.h"
#include "HTMLFormControlsCollection.h"
#include "HTMLOptionsCollection.h"
#include "HTMLSlotElement.h"
#include "HTMLTableRowsCollection.h"
#include "HTMLTemplateElement.h"
#include "InspectorInstrumentation.h"
#include "JSNodeCustom.h"
#include "LabelsNodeList.h"
#include "LocalFrameView.h"
#include "MutationEvent.h"
#include "Node.h"
#include "NodeRareData.h"
#include "NodeRenderStyle.h"
#include "RadioNodeList.h"
#include "RenderBox.h"
#include "RenderTheme.h"
#include "RenderTreeUpdater.h"
#include "RenderWidget.h"
#include "SVGDocumentExtensions.h"
#include "SVGElementTypeHelpers.h"
#include "SVGNames.h"
#include "SVGUseElement.h"
#include "ScriptController.h"
#include "ScriptDisallowedScope.h"
#include "SelectorQuery.h"
#include "SerializedNode.h"
#include "SlotAssignment.h"
#include "StaticNodeList.h"
#include "StyleDocumentScope.h"
#include "TemplateContentDocumentFragment.h"
#include "TypedElementDescendantIteratorInlines.h"
#include <algorithm>
#include <wtf/TZoneMallocInlines.h>
#include "AsyncNodeDeletionQueueInlines.h"

namespace WebCore {

WTF_MAKE_TZONE_ALLOCATED_IMPL(ContainerNode);

struct SameSizeAsContainerNode : public Node {
    void* firstChild;
    void* lastChild;
};

static_assert(sizeof(ContainerNode) == sizeof(SameSizeAsContainerNode), "ContainerNode should stay small");

static void dispatchChildInsertionEvents(Node&);
static void dispatchChildRemovalEvents(Ref<Node>&);

ALWAYS_INLINE auto ContainerNode::removeAllChildrenWithScriptAssertionMaybeAsync(ChildChange::Source source, NodeVector& children, DeferChildrenChanged deferChildrenChanged) -> RemoveAllChildrenResult
{
    // FIXME: remove this when other platforms support Opportunistic Task Scheduler
#if HAVE(OPPORTUNISTIC_TASK_SCHEDULER)
    // Keep node deletion synchronous if removing all children will delay destroying the document
    if (isDocumentNode() || isDocumentFragment())
        return removeAllChildrenWithScriptAssertion(source, children, deferChildrenChanged);
    auto removeAllChildrenResult = removeAllChildrenWithScriptAssertion(source, children, deferChildrenChanged);
    if (removeAllChildrenResult.canBeDelayed == CanDelayNodeDeletion::Yes)
        document().asyncNodeDeletionQueue().addIfSubtreeSizeIsUnderLimit(WTF::move(children), removeAllChildrenResult.subTreeSize);
    return removeAllChildrenResult;
#else
        return removeAllChildrenWithScriptAssertion(source, children, deferChildrenChanged);
#endif
}

ALWAYS_INLINE auto ContainerNode::removeAllChildrenWithScriptAssertion(ChildChange::Source source, NodeVector& children, DeferChildrenChanged deferChildrenChanged) -> RemoveAllChildrenResult
{
    ASSERT(children.isEmpty());
    collectChildNodes(*this, children);

    if (isDocumentFragmentForInnerOuterHTML()) [[unlikely]] {
        ScriptDisallowedScope::InMainThread scriptDisallowedScope;
        RELEASE_ASSERT(!connectedSubframeCount() && !hasRareData() && !wrapper());
        bool hadElementChild = false;
        while (RefPtr child = m_firstChild.get()) {
            hadElementChild |= is<Element>(*child);
            removeBetween(nullptr, protect(child->nextSibling()).get(), *child);
        }
        document().incDOMTreeVersion();
        return { 0, hadElementChild ? DidRemoveElements::Yes : DidRemoveElements::No, CanDelayNodeDeletion::Unknown };
    }

    auto previousTreeVersion = document().domTreeVersion();

    ASSERT_WITH_SECURITY_IMPLICATION(ScriptDisallowedScope::InMainThread::isEventDispatchAllowedInSubtree(*this));
    if (source == ChildChange::Source::API) {
        ChildListMutationScope mutation(*this);
        for (Ref child : children) {
            mutation.willRemoveChild(child.get());
            child->notifyMutationObserversNodeWillDetach();
            dispatchChildRemovalEvents(child);
        }
    } else {
        ASSERT(source == ChildChange::Source::Parser);
        ScriptDisallowedScope::InMainThread scriptDisallowedScope;
        if (document().hasMutationObserversOfType(MutationObserverOptionType::ChildList)) [[unlikely]] {
            ChildListMutationScope mutation(*this);
            for (Ref child : children)
                mutation.willRemoveChild(child.get());
        }
        ASSERT(previousTreeVersion == document().domTreeVersion());
    }

    disconnectSubframesIfNeeded(*this, SubframeDisconnectPolicy::DescendantsOnly);

    if (previousTreeVersion != document().domTreeVersion()) [[unlikely]] {
        // DOM tree has mutated. Re-collect children as they may have changed.
        children.clear();
        collectChildNodes(*this, children);
    }

    ContainerNode::ChildChange childChange { ChildChange::Type::AllChildrenRemoved, nullptr, nullptr, nullptr, nullptr, source, ContainerNode::ChildChange::AffectsElements::Unknown };

    bool hadElementChild = false;

    WidgetHierarchyUpdatesSuspensionScope suspendWidgetHierarchyUpdates;
    ScriptDisallowedScope::InMainThread scriptDisallowedScope;
    auto canDelayNodeDeletion = CanDelayNodeDeletion::Yes;
    unsigned treeSize = 0;
    {
        Style::ChildChangeInvalidation styleInvalidation(*this, childChange);

        if (isShadowRoot() || isInShadowTree()) [[unlikely]]
            containingShadowRoot()->willRemoveAllChildren(*this);

        Ref<Document> { document() }->nodeChildrenWillBeRemoved(*this);

        while (RefPtr child = m_firstChild.get()) {
            if (is<Element>(*child))
                hadElementChild = true;

            removeBetween(nullptr, protect(child->nextSibling()).get(), *child);
            auto [subTreeSize, subtreeObservability, subtreeCanDelayNodeDeletion] = notifyChildNodeRemoved(*this, *child);
            treeSize += subTreeSize;
            ASSERT(subtreeCanDelayNodeDeletion != CanDelayNodeDeletion::Unknown);
            updateCanDelayNodeDeletion(canDelayNodeDeletion, subtreeCanDelayNodeDeletion);
            if (source == ChildChange::Source::API && subtreeObservability == RemovedSubtreeObservability::MaybeObservableByRefPtr)
                willCreatePossiblyOrphanedTreeByRemoval(*child);
        }

        childChange.affectsElements = hadElementChild ? ContainerNode::ChildChange::AffectsElements::Yes : ContainerNode::ChildChange::AffectsElements::No;
    }

    ASSERT_WITH_SECURITY_IMPLICATION(!document().selection().selection().isOrphan());

    if (deferChildrenChanged == DeferChildrenChanged::No) {
#if ASSERT_ENABLED || ENABLE(SECURITY_ASSERTIONS)
        auto treeVersion = document().domTreeVersion();
#endif
        childrenChanged(childChange);
        ASSERT_WITH_SECURITY_IMPLICATION(document().domTreeVersion() > treeVersion);
    }

    return { treeSize, hadElementChild ? DidRemoveElements::Yes : DidRemoveElements::No, canDelayNodeDeletion };
}

static ContainerNode::ChildChange makeChildChangeForRemoval(Node& childToRemove, ContainerNode::ChildChange::Source source)
{
    auto changeType = [&] {
        if (is<Element>(childToRemove))
            return ContainerNode::ChildChange::Type::ElementRemoved;
        if (is<Text>(childToRemove))
            return ContainerNode::ChildChange::Type::TextRemoved;
        return ContainerNode::ChildChange::Type::NonContentsChildRemoved;
    }();

    return {
        changeType,
        nullptr,
        dynamicDowncast<Element>(childToRemove),
        ElementTraversal::previousSibling(childToRemove),
        ElementTraversal::nextSibling(childToRemove),
        source,
        changeType == ContainerNode::ChildChange::Type::ElementRemoved ? ContainerNode::ChildChange::AffectsElements::Yes : ContainerNode::ChildChange::AffectsElements::No
    };
}

ALWAYS_INLINE bool ContainerNode::removeNodeWithScriptAssertion(Node& childToRemove, ChildChange::Source source)
{
    Ref protectedChildToRemove { childToRemove };
    ASSERT_WITH_SECURITY_IMPLICATION(childToRemove.parentNode() == this);
    {
        ScriptDisallowedScope::InMainThread scriptDisallowedScope;
        ChildListMutationScope(*this).willRemoveChild(childToRemove);
    }

    ASSERT_WITH_SECURITY_IMPLICATION(ScriptDisallowedScope::InMainThread::isEventDispatchAllowedInSubtree(childToRemove));
    if (source == ChildChange::Source::API) {
        childToRemove.notifyMutationObserversNodeWillDetach();
        dispatchChildRemovalEvents(protectedChildToRemove);
        if (childToRemove.parentNode() != this)
            return false;
    }

    if (source == ChildChange::Source::Parser) {
        // FIXME: Merge these two code paths. It's a bug in the parser not to update connectedSubframeCount in time.
        disconnectSubframesIfNeeded(*this, SubframeDisconnectPolicy::DescendantsOnly);
    } else {
        ASSERT(source == ChildChange::Source::API);
        if (auto containerChild = dynamicDowncast<ContainerNode>(childToRemove))
            disconnectSubframesIfNeeded(*containerChild, SubframeDisconnectPolicy::RootAndDescendants);
    }

    if (childToRemove.parentNode() != this)
        return false;

    auto childChange = makeChildChangeForRemoval(childToRemove, source);

    RemovedSubtreeObservability subtreeObservability;
    {
        WidgetHierarchyUpdatesSuspensionScope suspendWidgetHierarchyUpdates;
        ScriptDisallowedScope::InMainThread scriptDisallowedScope;
        Style::ChildChangeInvalidation styleInvalidation(*this, childChange);

        if (isShadowRoot() || isInShadowTree()) [[unlikely]]
            containingShadowRoot()->resolveSlotsBeforeNodeInsertionOrRemoval();

        Ref<Document> { document() }->nodeWillBeRemoved(childToRemove);

        ASSERT_WITH_SECURITY_IMPLICATION(childToRemove.parentNode() == this);
        ASSERT(!childToRemove.isDocumentFragment());

        RefPtr previousSibling = childToRemove.previousSibling();
        RefPtr nextSibling = childToRemove.nextSibling();

        removeBetween(previousSibling.get(), nextSibling.get(), childToRemove);
        subtreeObservability = notifyChildNodeRemoved(*this, childToRemove).removedSubtreeObservability;
    }

    if (source == ChildChange::Source::API && subtreeObservability == RemovedSubtreeObservability::MaybeObservableByRefPtr)
        willCreatePossiblyOrphanedTreeByRemoval(childToRemove);

    ASSERT_WITH_SECURITY_IMPLICATION(!document().selection().selection().isOrphan());

    // FIXME: Move childrenChanged into ScriptDisallowedScope block.
    childrenChanged(childChange);

    return true;
}

enum class ReplacedAllChildren { No, YesIncludingElements, YesNotIncludingElements };

static ContainerNode::ChildChange makeChildChangeForInsertion(ContainerNode& containerNode, Node& child, Node* beforeChild, ContainerNode::ChildChange::Source source, ReplacedAllChildren replacedAllChildren)
{
    if (replacedAllChildren != ReplacedAllChildren::No)
        return { ContainerNode::ChildChange::Type::AllChildrenReplaced, nullptr, nullptr, nullptr, nullptr, source, replacedAllChildren == ReplacedAllChildren::YesIncludingElements ? ContainerNode::ChildChange::AffectsElements::Yes : ContainerNode::ChildChange::AffectsElements::No };

    auto changeType = [&] {
        if (is<Element>(child))
            return ContainerNode::ChildChange::Type::ElementInserted;
        if (is<Text>(child))
            return ContainerNode::ChildChange::Type::TextInserted;
        return ContainerNode::ChildChange::Type::NonContentsChildInserted;
    }();

    auto* beforeChildElement = dynamicDowncast<Element>(beforeChild);
    return {
        changeType,
        nullptr,
        dynamicDowncast<Element>(child),
        beforeChild ? ElementTraversal::previousSibling(*beforeChild) : ElementTraversal::lastChild(containerNode),
        !beforeChild || beforeChildElement ? beforeChildElement : ElementTraversal::nextSibling(*beforeChild),
        source,
        changeType == ContainerNode::ChildChange::Type::ElementInserted ? ContainerNode::ChildChange::AffectsElements::Yes : ContainerNode::ChildChange::AffectsElements::No
    };
}

static ContainerNode::ChildChange makeChildChangeForMoveRemoval(Node& child)
{
    auto changeType = [&] {
        if (is<Element>(child))
            return ContainerNode::ChildChange::Type::ElementMovedFrom;
        if (is<Text>(child))
            return ContainerNode::ChildChange::Type::TextMovedFrom;
        return ContainerNode::ChildChange::Type::NonContentsChildMovedFrom;
    }();

    return {
        changeType,
        nullptr,
        dynamicDowncast<Element>(child),
        ElementTraversal::previousSibling(child),
        ElementTraversal::nextSibling(child),
        ContainerNode::ChildChange::Source::API,
        changeType == ContainerNode::ChildChange::Type::ElementMovedFrom ? ContainerNode::ChildChange::AffectsElements::Yes : ContainerNode::ChildChange::AffectsElements::No
    };
}

static ContainerNode::ChildChange makeChildChangeForMoveInsertion(ContainerNode& containerNode, Node& child, Node* beforeChild)
{
    auto changeType = [&] {
        if (is<Element>(child))
            return ContainerNode::ChildChange::Type::ElementMovedInto;
        if (is<Text>(child))
            return ContainerNode::ChildChange::Type::TextMovedInto;
        return ContainerNode::ChildChange::Type::NonContentsChildMovedInto;
    }();

    auto* beforeChildElement = dynamicDowncast<Element>(beforeChild);
    return {
        changeType,
        nullptr,
        dynamicDowncast<Element>(child),
        beforeChild ? ElementTraversal::previousSibling(*beforeChild) : ElementTraversal::lastChild(containerNode),
        !beforeChild || beforeChildElement ? beforeChildElement : ElementTraversal::nextSibling(*beforeChild),
        ContainerNode::ChildChange::Source::API,
        changeType == ContainerNode::ChildChange::Type::ElementMovedInto ? ContainerNode::ChildChange::AffectsElements::Yes : ContainerNode::ChildChange::AffectsElements::No
    };
}

NODELETE static ContainerNode::ChildChange makeChildChangeForInsertion(ContainerNode& containerNode, NodeVector& children, Node* beforeChild, ContainerNode::ChildChange::Source source, ReplacedAllChildren replacedAllChildren)
{
    using Type = ContainerNode::ChildChange::Type;
    using AffectsElements = ContainerNode::ChildChange::AffectsElements;

    if (replacedAllChildren != ReplacedAllChildren::No)
        return { Type::AllChildrenReplaced, &children, nullptr, nullptr, nullptr, source, replacedAllChildren == ReplacedAllChildren::YesIncludingElements ? AffectsElements::Yes : AffectsElements::No };

    ASSERT(children.size());
    auto changeType = Type::NonContentsChildInserted;
    for (auto& child : children) {
        if (is<Element>(child)) {
            if (changeType == Type::TextInserted)
                changeType = Type::ElementAndTextInserted;
            else if (changeType != Type::ElementAndTextInserted)
                changeType = Type::ElementInserted;
            continue;
        }
        if (is<Text>(child)) {
            if (changeType == Type::ElementInserted)
                changeType = Type::ElementAndTextInserted;
            else if (changeType != Type::ElementAndTextInserted)
                changeType = Type::TextInserted;
            continue;
        }
    }

    auto* beforeChildElement = dynamicDowncast<Element>(beforeChild);
    return {
        changeType,
        &children,
        nullptr,
        beforeChild ? ElementTraversal::previousSibling(*beforeChild) : ElementTraversal::lastChild(containerNode),
        !beforeChild || beforeChildElement ? beforeChildElement : ElementTraversal::nextSibling(*beforeChild),
        source,
        changeType == Type::ElementInserted || changeType == Type::ElementAndTextInserted ? AffectsElements::Yes : AffectsElements::No
    };
}

enum class ClonedChildIncludesElements { No, Yes };
NODELETE static ContainerNode::ChildChange makeChildChangeForCloneInsertion(ClonedChildIncludesElements clonedChildIncludesElements)
{
    return { ContainerNode::ChildChange::Type::AllChildrenReplaced, nullptr, nullptr, nullptr, nullptr, ContainerNode::ChildChange::Source::Clone,
        clonedChildIncludesElements == ClonedChildIncludesElements::Yes ? ContainerNode::ChildChange::AffectsElements::Yes : ContainerNode::ChildChange::AffectsElements::No };
}

template<typename DOMInsertionWork>
static ALWAYS_INLINE void executeNodeInsertionWithScriptAssertion(ContainerNode& containerNode, Node& child, Node* beforeChild,
    ContainerNode::ChildChange::Source source, ReplacedAllChildren replacedAllChildren, NOESCAPE const DOMInsertionWork& doNodeInsertion)
{
    auto childChange = makeChildChangeForInsertion(containerNode, child, beforeChild, source, replacedAllChildren);

    NodeVector postInsertionNotificationTargets;
    {
        WidgetHierarchyUpdatesSuspensionScope suspendWidgetHierarchyUpdates;
        ScriptDisallowedScope::InMainThread scriptDisallowedScope;
        Style::ChildChangeInvalidation styleInvalidation(containerNode, childChange);

        if (containerNode.isShadowRoot() || containerNode.isInShadowTree()) [[unlikely]]
            containerNode.containingShadowRoot()->resolveSlotsBeforeNodeInsertionOrRemoval();

        doNodeInsertion();
        ChildListMutationScope(containerNode).childAdded(child);
        notifyChildNodeInserted(containerNode, child, postInsertionNotificationTargets);
    }
    ASSERT(postInsertionNotificationTargets.isEmpty() || child.isConnected());

    // FIXME: Move childrenChanged into ScriptDisallowedScope block.
    containerNode.childrenChanged(childChange);

    ASSERT(ScriptDisallowedScope::InMainThread::isEventDispatchAllowedInSubtree(child));
    for (auto& target : postInsertionNotificationTargets)
        target->postConnectionSteps();

    if (source == ContainerNode::ChildChange::Source::API)
        dispatchChildInsertionEvents(child);
}

template<typename DOMInsertionWork>
static ALWAYS_INLINE void executeNodeInsertionWithScriptAssertion(ContainerNode& containerNode, NodeVector& children, Node* beforeChild,
    ContainerNode::ChildChange::Source source, ReplacedAllChildren replacedAllChildren, NOESCAPE const DOMInsertionWork& doNodeInsertion)
{
    if (children.isEmpty())
        return;

    // FIXME: Make it work with multiple children. Add TextAndElementInserted.
    auto childChange = makeChildChangeForInsertion(containerNode, children, beforeChild, source, replacedAllChildren);

    NodeVector postInsertionNotificationTargets;
    {
        ChildListMutationScope mutation(containerNode);
        {
            WidgetHierarchyUpdatesSuspensionScope suspendWidgetHierarchyUpdates;
            ScriptDisallowedScope::InMainThread scriptDisallowedScope;
            Style::ChildChangeInvalidation styleInvalidation(containerNode, childChange);

            if (containerNode.isShadowRoot() || containerNode.isInShadowTree()) [[unlikely]]
                containerNode.containingShadowRoot()->resolveSlotsBeforeNodeInsertionOrRemoval();

            for (Ref child : children) {
                doNodeInsertion(child);
                mutation.childAdded(child);
                notifyChildNodeInserted(containerNode, child, postInsertionNotificationTargets);
            }
        }
        ASSERT(postInsertionNotificationTargets.isEmpty() || children[0]->isConnected());

        // FIXME: Move childrenChanged into ScriptDisallowedScope block.
        containerNode.childrenChanged(childChange);
    }

    ASSERT(ScriptDisallowedScope::InMainThread::isEventDispatchAllowedInSubtree(containerNode));
    for (auto& target : postInsertionNotificationTargets)
        target->postConnectionSteps();

    if (source == ContainerNode::ChildChange::Source::API) {
        for (Ref child : children)
            dispatchChildInsertionEvents(child);
    }
}

template<typename DOMInsertionWork>
static ALWAYS_INLINE void executeParserNodeInsertionIntoIsolatedTreeWithoutNotifyingParent(ContainerNode& containerNode, Node& child, NOESCAPE const DOMInsertionWork& doNodeInsertion)
{
    {
        WidgetHierarchyUpdatesSuspensionScope suspendWidgetHierarchyUpdates;
        ScriptDisallowedScope::InMainThread scriptDisallowedScope;
        ASSERT(!containerNode.inRenderedDocument());

        if (containerNode.isShadowRoot() || containerNode.isInShadowTree()) [[unlikely]]
            containerNode.containingShadowRoot()->resolveSlotsBeforeNodeInsertionOrRemoval();

        doNodeInsertion();
        ChildListMutationScope(containerNode).childAdded(child);
    }
    containerNode.setHasHeldBackChildrenChanged();
}

ExceptionOr<void> ContainerNode::removeSelfOrChildNodesForInsertion(Node& child, NodeVector& nodesForInsertion)
{
    if (auto fragment = dynamicDowncast<DocumentFragment>(child)) {
        if (!fragment->hasChildNodes())
            return { };

        ASSERT(nodesForInsertion.isEmpty());
        fragment->removeAllChildrenWithScriptAssertion(ContainerNode::ChildChange::Source::API, nodesForInsertion);

        fragment->rebuildSVGExtensionsElementsIfNecessary();
        fragment->dispatchSubtreeModifiedEvent();

        return { };
    }

    nodesForInsertion.append(child);
    RefPtr oldParent = child.parentNode();
    if (!oldParent)
        return { };
    return oldParent->removeChild(child);
}

// FIXME: This function must get a new name.
// It removes all children, not just a category called "detached children".
// So this name is terribly confusing.
void ContainerNode::removeDetachedChildren()
{
    if (connectedSubframeCount()) {
        for (auto* child = firstChild(); child; child = child->nextSibling())
            child->updateAncestorConnectedSubframeCountForRemoval();
    }
    // FIXME: We should be able to ASSERT(!attached()) here: https://bugs.webkit.org/show_bug.cgi?id=107801
    ScriptDisallowedScope::InMainThread scriptDisallowedScope;
    removeDetachedChildrenInContainer(*this);
}

NODELETE static inline bool hasDisplayContents(Element *element)
{
    return element && element->hasDisplayContents();
}

// The parent or shadow host of an element with a stored style has one too or a renderer, so the stored styles
// below an element without a renderer can be found by descending through elements with stored styles.
static void clearStoredStylesReachableFrom(Element& root)
{
    if (!root.renderOrDisplayContentsOrNoneStyle())
        return;
    auto clearStoredStyle = [](Element& element) {
        element.clearDisplayContentsOrNoneStyle();
        if (RefPtr shadowRoot = element.shadowRoot()) {
            for (Ref child : childrenOfType<Element>(*shadowRoot))
                clearStoredStylesReachableFrom(child);
        }
    };
    clearStoredStyle(root);
    for (auto it = descendantsOfType<Element>(root).begin(); it;) {
        Ref element = *it;
        if (!element->renderOrDisplayContentsOrNoneStyle()) {
            it.traverseNextSkippingChildren();
            continue;
        }
        clearStoredStyle(element);
        it.traverseNext();
    }
}

static void clearStoredStylesWithoutRenderers(Element& root)
{
    clearStoredStylesReachableFrom(root);
    // A root requiring style without renderer stores its style even when its parent has none.
    for (Ref styleRoot : root.document().styleScope().rootsRequiringStyleWithoutRenderer()) {
        if (root.isShadowIncludingInclusiveAncestorOf(styleRoot.get()))
            clearStoredStylesReachableFrom(styleRoot);
    }
}

static inline void destroyRenderTreeIfNeeded(Node& child)
{
    auto childAsElement = dynamicDowncast<Element>(child);
    if (!child.renderer() && !hasDisplayContents(childAsElement)) {
        // There are no renderers to tear down but there may be stored styles.
        if (childAsElement)
            clearStoredStylesWithoutRenderers(*childAsElement);
        return;
    }
    if (childAsElement)
        RenderTreeUpdater::tearDownRenderers(*childAsElement);
    else if (auto text = dynamicDowncast<Text>(child))
        RenderTreeUpdater::tearDownRenderer(*text);
}

void ContainerNode::takeAllChildrenFrom(ContainerNode* oldParent)
{
    ASSERT(oldParent);

    NodeVector children;
    oldParent->removeAllChildrenWithScriptAssertion(ChildChange::Source::Parser, children);

    for (auto& child : children) {
        if (child->parentNode()) // Previous parserAppendChild may have mutated DOM.
            continue;
        ASSERT(!ensurePreInsertionValidity(child, nullptr).hasException());
        child->setTreeScopeRecursivelyToMatch(*this);
        parserAppendChild(child);
    }
}

ContainerNode::~ContainerNode()
{
    if (!isDocumentNode())
        willBeDeletedFrom(Ref<Document> { document() });
    removeDetachedChildren();
}

ContainerNode::ContainerNode(ClangVTableWorkaroundTag, Document& document)
    : ContainerNode(document, NodeType::Element, { })
{
}

NODELETE static inline bool isChildTypeAllowed(ContainerNode& newParent, Node& child)
{
    if (!child.isDocumentFragment())
        return newParent.childTypeAllowed(child.nodeType());

    for (auto* node = child.firstChild(); node; node = node->nextSibling()) {
        if (!newParent.childTypeAllowed(node->nodeType()))
            return false;
    }
    return true;
}

NODELETE static inline const ContainerNode* hostIncludingParent(const Node& node)
{
    if (auto* parent = node.parentNode())
        return parent;
    if (auto* shadowRoot = dynamicDowncast<ShadowRoot>(node))
        return shadowRoot->host();
    if (auto* fragment = dynamicDowncast<TemplateContentDocumentFragment>(node))
        return fragment->host();
    return nullptr;
}

// https://dom.spec.whatwg.org/#concept-tree-host-including-inclusive-ancestor
bool containsIncludingHostElements(const Node& possibleAncestor, const Node& node)
{
    if (&possibleAncestor == &node)
        return true;

    if (!possibleAncestor.hasChildNodes() && !possibleAncestor.shadowRoot() && !possibleAncestor.hasTagName(HTMLNames::templateTag))
        return false;

    auto* possibleAncestorRoot = &possibleAncestor.shadowIncludingRoot();
    for (auto* currentNode = &node; currentNode; currentNode = hostIncludingParent(*currentNode)) {
        if (currentNode == &possibleAncestor)
            return true;
        if (auto* currentRoot = &currentNode->shadowIncludingRoot(); currentRoot != possibleAncestorRoot)
            currentNode = currentRoot;
    }

    return false;
}

enum class ShouldValidateChildParent : bool { No, Yes };
static inline ExceptionOr<void> checkAcceptChild(ContainerNode& newParent, Node& newChild, const Node* refChild, AcceptChildOperation operation, ShouldValidateChildParent shouldValidateChildParent)
{
    if (containsIncludingHostElements(newChild, newParent))
        return Exception { ExceptionCode::HierarchyRequestError };

    // Use common case fast path if possible.
    if ((newChild.isElementNode() || newChild.isTextNode()) && newParent.isElementNode()) {
        ASSERT(!newParent.isDocumentTypeNode());
        ASSERT(isChildTypeAllowed(newParent, newChild));
        if (shouldValidateChildParent == ShouldValidateChildParent::Yes && refChild && refChild->parentNode() != &newParent)
            return Exception { ExceptionCode::NotFoundError };
        return { };
    }

    // This should never happen, but also protect release builds from tree corruption.
    ASSERT(!newChild.isPseudoElement());
    if (newChild.isPseudoElement())
        return Exception { ExceptionCode::HierarchyRequestError };

    if (shouldValidateChildParent == ShouldValidateChildParent::Yes && refChild && refChild->parentNode() != &newParent)
        return Exception { ExceptionCode::NotFoundError };

    if (auto newParentDocument = dynamicDowncast<Document>(newParent)) {
        if (!newParentDocument->canAcceptChild(newChild, refChild, operation))
            return Exception { ExceptionCode::HierarchyRequestError };
    } else if (!isChildTypeAllowed(newParent, newChild))
        return Exception { ExceptionCode::HierarchyRequestError };

    return { };
}

static inline ExceptionOr<void> checkAcceptChildGuaranteedNodeTypes(ContainerNode& newParent, Node& newChild, const Node* refChild)
{
    ASSERT(!newParent.isDocumentTypeNode());
    if (containsIncludingHostElements(newChild, newParent))
        return Exception { ExceptionCode::HierarchyRequestError };

    // Script may have added a child to a document, so the per-document limits on element and doctype children need checking again.
    if (RefPtr newParentDocument = dynamicDowncast<Document>(newParent)) [[unlikely]] {
        RefPtr refChildInDocument = refChild && refChild->parentNode() == newParentDocument.get() ? refChild : nullptr;
        if (!newParentDocument->canAcceptChild(newChild, refChildInDocument.get(), AcceptChildOperation::InsertOrAdd))
            return Exception { ExceptionCode::HierarchyRequestError };
        return { };
    }

    ASSERT(isChildTypeAllowed(newParent, newChild));
    return { };
}

// https://dom.spec.whatwg.org/#concept-node-ensure-pre-insertion-validity
ExceptionOr<void> ContainerNode::ensurePreInsertionValidity(Node& newChild, Node* refChild)
{
    return checkAcceptChild(*this, newChild, refChild, AcceptChildOperation::InsertOrAdd, ShouldValidateChildParent::Yes);
}

// https://dom.spec.whatwg.org/#concept-node-ensure-pre-insertion-validity when node is a new DocumentFragment created in "converting nodes into a node"
ExceptionOr<void> ContainerNode::ensurePreInsertionValidityForPhantomDocumentFragment(NodeVector& newChildren, Node* refChild, AcceptChildOperation operation)
{
    if (is<Document>(*this)) [[unlikely]] {
        bool hasSeenElement = false;
        for (auto& child : newChildren) {
            if (!is<Element>(child))
                continue;
            if (hasSeenElement)
                return Exception { ExceptionCode::HierarchyRequestError };
            hasSeenElement = true;
        }
    }
    for (auto& child : newChildren) {
        if (auto result = checkAcceptChild(*this, child, refChild, operation, ShouldValidateChildParent::Yes); result.hasException())
            return result;
    }
    return { };
}

// https://dom.spec.whatwg.org/#concept-node-replace
static inline ExceptionOr<void> checkPreReplacementValidity(ContainerNode& newParent, Node& newChild, Node& oldChild, ShouldValidateChildParent shouldValidateChildParent)
{
    return checkAcceptChild(newParent, newChild, &oldChild, AcceptChildOperation::Replace, shouldValidateChildParent);
}

ExceptionOr<void> ContainerNode::insertBefore(Node& newChild, RefPtr<Node>&& refChildMoveIn)
{
    RefPtr refChild = WTF::move(refChildMoveIn);
    // Check that this node is not "floating".
    // If it is, it can be deleted as a side effect of sending mutation events.
    ASSERT_WITH_SECURITY_IMPLICATION(refCount() || parentOrShadowHostNode());

    // Make sure adding the new child is OK.
    auto validityCheckResult = ensurePreInsertionValidity(newChild, refChild.get());
    if (validityCheckResult.hasException())
        return validityCheckResult.releaseException();

    if (refChild == &newChild)
        refChild = newChild.nextSibling();

    // insertBefore(node, null) is equivalent to appendChild(node)
    if (!refChild)
        return appendChildWithoutPreInsertionValidityCheck(newChild);

    Ref<ContainerNode> protectedThis(*this);
    Ref next = refChild.releaseNonNull();

    uint64_t beforeScriptExecutionCount = ScriptController::scriptExecutionCount();

    NodeVector targets;
    auto removeResult = removeSelfOrChildNodesForInsertion(newChild, targets);
    if (removeResult.hasException())
        return removeResult.releaseException();
    if (targets.isEmpty())
        return { };

    if (ScriptController::scriptExecutionCount() != beforeScriptExecutionCount) {
        // Check conditions again when events in removeSelfOrChildNodesForInsertion executed js.
        for (auto& child : targets) {
            auto checkAcceptResult = checkAcceptChildGuaranteedNodeTypes(*this, child, next.ptr());
            if (checkAcceptResult.hasException())
                return checkAcceptResult.releaseException();
        }
        if (next->parentNode() != this)
            return { };
        for (auto& child : targets) {
            if (child->parentNode())
                return { };
        }
    }

    InspectorInstrumentation::willInsertDOMNode(protect(document()), *this);

    executeNodeInsertionWithScriptAssertion(*this, targets, next.ptr(), ChildChange::Source::API, ReplacedAllChildren::No, [&](Node& child) {
        child.setTreeScopeRecursivelyToMatch(*this);
        insertBeforeCommon(next, child);
    });

    dispatchSubtreeModifiedEvent();
    return { };
}

void ContainerNode::insertBeforeCommon(Node& nextChild, Node& newChild)
{
    ScriptDisallowedScope::InMainThread scriptDisallowedScope;

    ASSERT_WITH_SECURITY_IMPLICATION(nextChild.parentNode() == this);
    ASSERT(&nextChild != &newChild);
    ASSERT_WITH_SECURITY_IMPLICATION(!newChild.parentNode()); // Use insertBefore if you need to handle reparenting (and want DOM mutation events).
    ASSERT(!newChild.nextSibling());
    ASSERT(!newChild.previousSibling());
    ASSERT(!newChild.isShadowRoot());

    auto* previousSibling = nextChild.previousSibling();
    ASSERT(m_lastChild != previousSibling);
    nextChild.setPreviousSibling(&newChild);
    if (previousSibling) {
        ASSERT(m_firstChild != &nextChild);
        ASSERT(previousSibling->nextSibling() == &nextChild);
        previousSibling->setNextSibling(&newChild);
    } else {
        ASSERT(m_firstChild == &nextChild);
        m_firstChild = &newChild;
    }
    newChild.setParentNode(this);
    newChild.setPreviousSibling(previousSibling);
    newChild.setNextSibling(&nextChild);
}

void ContainerNode::appendChildCommon(Node& child)
{
    ScriptDisallowedScope::InMainThread scriptDisallowedScope;

    ASSERT_WITH_SECURITY_IMPLICATION(!child.parentNode());
    child.setParentNode(this);

    if (auto* lastChild = this->lastChild()) {
        child.setPreviousSibling(lastChild);
        lastChild->setNextSibling(&child);
    } else
        m_firstChild = &child;

    m_lastChild = &child;
}

void ContainerNode::parserInsertBefore(Node& newChild, Node& nextChild)
{
    ASSERT(nextChild.parentNode() == this);
    ASSERT(!newChild.isDocumentFragment());
    ASSERT(!hasTagName(HTMLNames::templateTag));

    if (nextChild.previousSibling() == &newChild || &nextChild == &newChild) // nothing to do
        return;

    executeNodeInsertionWithScriptAssertion(*this, newChild, &nextChild, ChildChange::Source::Parser, ReplacedAllChildren::No, [&] {
        if (&document() != &newChild.document())
            protect(document())->adoptNode(newChild);

        insertBeforeCommon(nextChild, newChild);
        newChild.setTreeScopeRecursivelyToMatch(*this);
        newChild.updateAncestorConnectedSubframeCountForInsertion();
    });
}

ExceptionOr<void> ContainerNode::replaceChild(Node& newChild, Node& oldChild)
{
    // Check that this node is not "floating".
    // If it is, it can be deleted as a side effect of sending mutation events.
    ASSERT_WITH_SECURITY_IMPLICATION(refCount() || parentOrShadowHostNode());

    Ref protectedThis { *this };

    // Make sure replacing the old child with the new is ok
    auto validityResult = checkPreReplacementValidity(*this, newChild, oldChild, ShouldValidateChildParent::Yes);
    if (validityResult.hasException())
        return validityResult.releaseException();

    uint64_t beforeScriptExecutionCount = ScriptController::scriptExecutionCount();

    RefPtr refChild = oldChild.nextSibling();
    if (refChild.get() == &newChild)
        refChild = refChild->nextSibling();

    NodeVector targets;
    {
        ChildListMutationScope mutation(*this);
        auto collectResult = removeSelfOrChildNodesForInsertion(newChild, targets);
        if (collectResult.hasException())
            return collectResult.releaseException();
    }

    if (ScriptController::scriptExecutionCount() != beforeScriptExecutionCount) {
        // Check conditions again when events in removeSelfOrChildNodesForInsertion executed js.
        for (auto& child : targets) {
            validityResult = checkPreReplacementValidity(*this, child, oldChild, ShouldValidateChildParent::No);
            if (validityResult.hasException())
                return validityResult.releaseException();
        }
        if (refChild && refChild->parentNode() != this)
            return { };
        for (auto& child : targets) {
            if (child->parentNode())
                return { };
        }
        beforeScriptExecutionCount = ScriptController::scriptExecutionCount();
    }

    // Remove the node we're replacing.
    Ref protectOldChild { oldChild };

    ChildListMutationScope mutation(*this);

    // If oldChild == newChild then oldChild no longer has a parent at this point.
    if (oldChild.parentNode()) {
        auto removeResult = removeChild(oldChild);
        if (removeResult.hasException())
            return removeResult.releaseException();

        if (ScriptController::scriptExecutionCount() != beforeScriptExecutionCount) {
            // Check conditions again because events in removeChildWithMutationStatus executed js.
            for (auto& child : targets) {
                validityResult = checkPreReplacementValidity(*this, child, oldChild, ShouldValidateChildParent::No);
                if (validityResult.hasException())
                    return validityResult.releaseException();
            }
            if (refChild && refChild->parentNode() != this)
                return { };
            for (auto& child : targets) {
                if (child->parentNode())
                    return { };
            }
        }
    }

    InspectorInstrumentation::willInsertDOMNode(protect(document()), *this);

    executeNodeInsertionWithScriptAssertion(*this, targets, refChild.get(), ChildChange::Source::API, ReplacedAllChildren::No, [&](Node& child) {
        child.setTreeScopeRecursivelyToMatch(*this);
        if (refChild)
            insertBeforeCommon(*refChild, child);
        else
            appendChildCommon(child);
    });

    dispatchSubtreeModifiedEvent();
    return { };
}

void ContainerNode::disconnectDescendantFrames()
{
    disconnectSubframesIfNeeded(*this, SubframeDisconnectPolicy::RootAndDescendants);
}

LayoutRect ContainerNode::absoluteEventHandlerBounds(bool& /* includesFixedPositionElements */)
{
    return LayoutRect();
}

ExceptionOr<void> ContainerNode::removeChild(Node& oldChild)
{
    // Check that this node is not "floating".
    // If it is, it can be deleted as a side effect of sending mutation events.
    ASSERT_WITH_SECURITY_IMPLICATION(refCount() || parentOrShadowHostNode());

    Ref protectedThis { *this };
    Ref protectedOldChild { oldChild };

    // NotFoundError: Raised if oldChild is not a child of this node.
    if (oldChild.parentNode() != this)
        return Exception { ExceptionCode::NotFoundError };

    if (!removeNodeWithScriptAssertion(oldChild, ChildChange::Source::API))
        return Exception { ExceptionCode::NotFoundError };

    rebuildSVGExtensionsElementsIfNecessary();
    dispatchSubtreeModifiedEvent();

    return { };
}

void ContainerNode::removeBetween(Node* previousChild, Node* nextChild, Node& oldChild)
{
    InspectorInstrumentation::didRemoveDOMNode(Ref<Document> { oldChild.document() }, oldChild);

    ScriptDisallowedScope::InMainThread scriptDisallowedScope;

    ASSERT_WITH_SECURITY_IMPLICATION(oldChild.parentNode() == this);

    destroyRenderTreeIfNeeded(oldChild);

    if (hasShadowRootContainingSlots()) [[unlikely]]
        protect(shadowRoot())->willRemoveAssignedNode(oldChild);

    if (nextChild) {
        nextChild->setPreviousSibling(previousChild);
        oldChild.setNextSibling(nullptr);
    } else {
        ASSERT(m_lastChild == &oldChild);
        m_lastChild = previousChild;
    }
    if (previousChild) {
        previousChild->setNextSibling(nextChild);
        oldChild.setPreviousSibling(nullptr);
    } else {
        ASSERT(m_firstChild == &oldChild);
        m_firstChild = nextChild;
    }

    ASSERT(m_firstChild != &oldChild);
    ASSERT(m_lastChild != &oldChild);
    ASSERT(!oldChild.previousSibling());
    ASSERT(!oldChild.nextSibling());
    oldChild.setParentNode(nullptr);

    oldChild.setTreeScopeRecursivelyToDocument();
}

void ContainerNode::parserRemoveChild(Node& oldChild)
{
    removeNodeWithScriptAssertion(oldChild, ChildChange::Source::Parser);
}

// https://dom.spec.whatwg.org/#concept-node-replace-all
void ContainerNode::replaceAll(Node* node)
{
    if (!node) {
        ChildListMutationScope mutation(*this);
        removeChildren();
        return;
    }

    // FIXME: The code below is roughly correct for a new text node with no parent, but needs enhancement to work properly for more complex cases.

    if (!hasChildNodes()) {
        appendChildWithoutPreInsertionValidityCheck(*node);
        return;
    }

    InspectorInstrumentation::willInsertDOMNode(protect(document()), *this);

    Ref protectedThis { *this };
    ChildListMutationScope mutation(*this);
    NodeVector removedChildren;
    auto removeResult = removeAllChildrenWithScriptAssertionMaybeAsync(ChildChange::Source::API, removedChildren, DeferChildrenChanged::No);
    auto replacedAllChildren = is<Element>(*node) || removeResult.didRemoveElements == DidRemoveElements::Yes
        ? ReplacedAllChildren::YesIncludingElements : ReplacedAllChildren::YesNotIncludingElements;

    executeNodeInsertionWithScriptAssertion(*this, *node, nullptr, ChildChange::Source::API, replacedAllChildren, [&] {
        node->setTreeScopeRecursivelyToMatch(*this);
        appendChildCommon(*node);
    });

    rebuildSVGExtensionsElementsIfNecessary();
    dispatchSubtreeModifiedEvent();
}

// https://dom.spec.whatwg.org/#string-replace-all
void ContainerNode::stringReplaceAll(String&& string)
{
    replaceAll(string.isEmpty() ? nullptr : protect(document())->createTextNode(WTF::move(string)).ptr());
}

inline void ContainerNode::rebuildSVGExtensionsElementsIfNecessary()
{
    Ref<Document> document = this->document();
    if (document->svgExtensionsIfExists() && !is<SVGUseElement>(shadowHost()))
        protect(document->svgExtensions())->rebuildElements();
}

// this differs from other remove functions because it forcibly removes all the children,
// regardless of read-only status or event exceptions, e.g.
void ContainerNode::removeChildren()
{
    if (!m_firstChild)
        return;

    Ref protectedThis { *this };
    NodeVector removedChildren;
    removeAllChildrenWithScriptAssertionMaybeAsync(ChildChange::Source::API, removedChildren, DeferChildrenChanged::No);

    rebuildSVGExtensionsElementsIfNecessary();
    dispatchSubtreeModifiedEvent();
}

ExceptionOr<void> ContainerNode::appendChild(Node& newChild)
{
    // Check that this node is not "floating".
    // If it is, it can be deleted as a side effect of sending mutation events.
    ASSERT_WITH_SECURITY_IMPLICATION(refCount() || parentOrShadowHostNode());

    // Make sure adding the new child is ok
    auto validityCheckResult = ensurePreInsertionValidity(newChild, nullptr);
    if (validityCheckResult.hasException())
        return validityCheckResult.releaseException();

    return appendChildWithoutPreInsertionValidityCheck(newChild);
}

ExceptionOr<void> ContainerNode::appendChildWithoutPreInsertionValidityCheck(Node& newChild)
{
    Ref protectedThis { *this };

    uint64_t beforeScriptExecutionCount = ScriptController::scriptExecutionCount();

    NodeVector targets;
    auto removeResult = removeSelfOrChildNodesForInsertion(newChild, targets);
    if (removeResult.hasException())
        return removeResult.releaseException();

    if (targets.isEmpty())
        return { };

    if (ScriptController::scriptExecutionCount() != beforeScriptExecutionCount) {
        // Check conditions when events in removeSelfOrChildNodesForInsertion executed js.
        for (auto& child : targets) {
            auto nodeTypeResult = checkAcceptChildGuaranteedNodeTypes(*this, child, nullptr);
            if (nodeTypeResult.hasException())
                return nodeTypeResult.releaseException();
        }
        for (auto& child : targets) {
            if (child->parentNode())
                return { };
        }
    }

    InspectorInstrumentation::willInsertDOMNode(protect(document()), *this);

    executeNodeInsertionWithScriptAssertion(*this, targets, nullptr, ChildChange::Source::API, ReplacedAllChildren::No, [&](Node& child) {
        child.setTreeScopeRecursivelyToMatch(*this);
        appendChildCommon(child);
    });

    dispatchSubtreeModifiedEvent();
    return { };
}

ExceptionOr<void> ContainerNode::insertChildrenBeforeWithoutPreInsertionValidityCheck(NodeVector&& newChildren, Node* nextChild)
{
    uint64_t beforeScriptExecutionCount = ScriptController::scriptExecutionCount();

    RefPtr refChild = nextChild;
    for (Ref child : newChildren) {
        if (RefPtr oldParent = child->parentNode()) {
            if (refChild.get() == child.ptr())
                refChild = child->nextSibling();
            if (auto result = oldParent->removeChild(child); result.hasException())
                return result.releaseException();
        }
    }

    if (ScriptController::scriptExecutionCount() != beforeScriptExecutionCount) {
        // Check conditions when events in removeChild executed js.
        for (Ref child : newChildren) {
            auto nodeTypeResult = checkAcceptChildGuaranteedNodeTypes(*this, child, refChild.get());
            if (nodeTypeResult.hasException())
                return nodeTypeResult.releaseException();
        }
        for (auto& child : newChildren) {
            if (child->parentNode())
                return { };
        }
    }

    if (refChild && refChild->parentNode() != this)
        return { };

    InspectorInstrumentation::willInsertDOMNode(protect(document()), *this);

    executeNodeInsertionWithScriptAssertion(*this, newChildren, refChild.get(), ChildChange::Source::API, ReplacedAllChildren::No, [&](auto& child) {
        child->setTreeScopeRecursively(protect(treeScope()));
        if (refChild)
            insertBeforeCommon(*refChild, child);
        else
            appendChildCommon(child);
    });

    dispatchSubtreeModifiedEvent();
    return { };
}

void ContainerNode::parserAppendChild(Node& newChild)
{
    ASSERT_WITH_SECURITY_IMPLICATION(!newChild.parentNode()); // Use appendChild if you need to handle reparenting (and want DOM mutation events).
    ASSERT(!newChild.isDocumentFragment());
    ASSERT(!hasTagName(HTMLNames::templateTag));

    executeNodeInsertionWithScriptAssertion(*this, newChild, nullptr, ChildChange::Source::Parser, ReplacedAllChildren::No, [&] {
        if (&document() != &newChild.document())
            protect(document())->adoptNode(newChild);

        appendChildCommon(newChild);
        newChild.setTreeScopeRecursivelyToMatch(*this);
        newChild.updateAncestorConnectedSubframeCountForInsertion();
    });
}

void ContainerNode::parserAppendChildIntoIsolatedTree(Node& newChild)
{
    ASSERT(!inRenderedDocument());
    ASSERT(!newChild.traverseToRootNode().wrapper());
    ASSERT_WITH_SECURITY_IMPLICATION(!newChild.parentNode()); // Use appendChild if you need to handle reparenting (and want DOM mutation events).
    ASSERT(is<Element>(*this) || is<DocumentFragment>(*this)); // Only Element calls parserNotifyChildrenChanged
    ASSERT(is<DocumentFragment>(*this) || !isParsingChildrenFinished());
    ASSERT(!newChild.isDocumentFragment());
    ASSERT(!hasTagName(HTMLNames::templateTag));
    RELEASE_ASSERT(&newChild.document() == &document());

    executeParserNodeInsertionIntoIsolatedTreeWithoutNotifyingParent(*this, newChild, [&] {
        appendChildCommon(newChild);
        newChild.setTreeScopeRecursivelyToMatch(*this);
        newChild.updateAncestorConnectedSubframeCountForInsertion();
    });
}

void ContainerNode::parserNotifyChildrenChanged()
{
    ASSERT(!inRenderedDocument());
    ASSERT(!traverseToRootNode().wrapper());
    ASSERT(is<Element>(*this));
    ASSERT(hasHeldBackChildrenChanged());
    clearHasHeldBackChildrenChanged();
    childrenChanged(ChildChange { ContainerNode::ChildChange::Type::AllChildrenReplaced, nullptr, nullptr, nullptr, nullptr, ChildChange::Source::Parser,
        firstElementChild() ? ChildChange::AffectsElements::Yes : ChildChange::AffectsElements::No, IsMutationBySetInnerHTML::Yes });
}

ExceptionOr<void> ContainerNode::appendChild(ChildChange::Source source, Node& newChild)
{
    if (source == ChildChange::Source::Parser) {
        parserAppendChild(newChild);
        return { };
    }
    return appendChild(newChild);
}

void ContainerNode::childrenChanged(const ChildChange& change)
{
    Ref<Document> document = this->document();
    document->incDOMTreeVersion();

    if (change.affectsElements == ChildChange::AffectsElements::Yes)
        document->invalidateAccessKeyCache();

    // FIXME: Unclear why it's always safe to skip this when parser is adding children.
    // FIXME: Seems like it's equally safe to skip for TextInserted and TextRemoved as for TextChanged.
    // FIXME: Should use switch for change type so we remember to update when adding new types.
    if (change.source == ChildChange::Source::API && change.type != ChildChange::Type::TextChanged)
        document->updateRangesAfterChildrenChanged(*this);

    if (change.isMutationBySetInnerHTML == IsMutationBySetInnerHTML::No)
        setDidMutateSubtreeAfterSetInnerHTMLOnAncestors();
    if (change.affectsElements == ChildChange::AffectsElements::Yes)
        invalidateNodeListAndCollectionCachesInAncestors();
    else if (change.type != ChildChange::Type::TextChanged) {
        if (hasRareData()) {
            if (auto* lists = rareData()->nodeLists())
                lists->clearChildNodeListCache();
        }
    }

    if (CheckedPtr cache = document->existingAXObjectCache())
        cache->childrenChanged(*this);

    if (isInSelectOrDataListSubtree() && change.source != ChildChange::Source::Clone) [[unlikely]]
        downcast<Element>(*this).notifyDescendantsChanged();
}

static constexpr size_t cloneMaxDepth = 1024;

void ContainerNode::cloneSubtreeForFastParser(Document& document, ContainerNode& clone, size_t currentDepth) const
{
    if (!hasChildNodes() || currentDepth >= cloneMaxDepth)
        return;

    for (RefPtr child = firstChild(); child; child = child->nextSibling()) {
        Ref clonedChild = child->cloneNodeInternal(document, CloningOperation::SelfWithShadowTree, nullptr);
        executeParserNodeInsertionIntoIsolatedTreeWithoutNotifyingParent(clone, clonedChild.get(), [&] {
            clone.appendChildCommon(clonedChild);
            clonedChild->setTreeScopeRecursivelyToMatch(clone);
            clonedChild->updateAncestorConnectedSubframeCountForInsertion();
        });

        if (RefPtr childAsContainerNode = dynamicDowncast<ContainerNode>(*child))
            childAsContainerNode->cloneSubtreeForFastParser(document, downcast<ContainerNode>(clonedChild), currentDepth + 1);
    }
    clone.parserNotifyChildrenChanged();
}

template<typename ShouldCloneChildFunction>
void ContainerNode::cloneChildNodesImpl(Document& document, CustomElementRegistry* fallbackRegistry, ContainerNode& clone, ShouldCloneChildFunction shouldCloneChild, size_t currentDepth) const
{
    constexpr bool hasFilter = !std::is_same_v<ShouldCloneChildFunction, std::nullptr_t>;
    static_assert(!hasFilter || std::is_same_v<ShouldCloneChildFunction, ShouldCloneChild>);

    if (currentDepth >= cloneMaxDepth)
        return;

    if (auto* element = dynamicDowncast<Element>(*this); element && element->keepsCustomElementRegistryNull()) [[unlikely]]
        fallbackRegistry = nullptr;

    NodeVector postInsertionNotificationTargets;
    bool hadElement = false;
    for (RefPtr child = firstChild(); child; child = child->nextSibling()) {
        if constexpr (hasFilter) {
            if (!shouldCloneChild(*child))
                continue;
        }
        bool childIsElement = is<Element>(*child);
        Ref clonedChild = child->cloneNodeInternal(document, CloningOperation::SelfWithTemplateContent, fallbackRegistry);
        if (childIsElement) {
            ScriptDisallowedScope::EventAllowedScope eventAllowedScope { uncheckedDowncast<Element>(clonedChild) };
            if constexpr (hasFilter)
                uncheckedDowncast<Element>(*child).cloneShadowTreeIfPossible(uncheckedDowncast<Element>(clonedChild), shouldCloneChild);
            else
                uncheckedDowncast<Element>(*child).cloneShadowTreeIfPossible(uncheckedDowncast<Element>(clonedChild));
        }
        {
            WidgetHierarchyUpdatesSuspensionScope suspendWidgetHierarchyUpdates;
            ScriptDisallowedScope::InMainThread scriptDisallowedScope;

            clonedChild->setTreeScopeRecursivelyToMatch(clone);

            clone.appendChildCommon(clonedChild);
            notifyChildNodeInserted(clone, clonedChild, postInsertionNotificationTargets);

            hadElement = hadElement || childIsElement;
        }
        if (RefPtr childAsContainerNode = dynamicDowncast<ContainerNode>(*child))
            childAsContainerNode->cloneChildNodesImpl(document, fallbackRegistry, downcast<ContainerNode>(clonedChild), shouldCloneChild, currentDepth + 1);
    }
    clone.childrenChanged(makeChildChangeForCloneInsertion(hadElement ? ClonedChildIncludesElements::Yes : ClonedChildIncludesElements::No));

    for (auto& target : postInsertionNotificationTargets)
        target->postConnectionSteps();
}

void ContainerNode::cloneChildNodes(Document& document, CustomElementRegistry* fallbackRegistry, ContainerNode& clone) const
{
    cloneChildNodesImpl(document, fallbackRegistry, clone, nullptr, 0);
}

void ContainerNode::cloneChildNodes(Document& document, ContainerNode& clone, ShouldCloneChild shouldCloneChild) const
{
    ASSERT(shouldCloneChild);
    cloneChildNodesImpl(document, nullptr, clone, shouldCloneChild, 0);
}

Vector<SerializedNode> ContainerNode::serializeChildNodes(size_t currentDepth) const
{
    if (currentDepth >= cloneMaxDepth)
        return { };

    Vector<SerializedNode> result;
    for (RefPtr child = firstChild(); child; child = child->nextSibling()) {
        result.append(child->serializeNode(CloningOperation::SelfWithTemplateContent));
        RefPtr childAsContainerNode = dynamicDowncast<ContainerNode>(*child);
        if (!childAsContainerNode)
            continue;
        WTF::switchOn(result.last().data, [&](SerializedNode::Element& element) {
            element.shadowRoot = downcast<Element>(*child).serializeShadowRoot<SerializedNode::ShadowRoot>();
            element.children = childAsContainerNode->serializeChildNodes(currentDepth + 1);
        }, [&](SerializedNode::ContainerNode& node) {
            node.children = childAsContainerNode->serializeChildNodes(currentDepth + 1);
        }, []<typename T>(const T&) requires (!std::derived_from<T, SerializedNode::ContainerNode>) {
            RELEASE_ASSERT_NOT_REACHED();
        });
    }
    return result;
}

unsigned ContainerNode::countChildNodes() const
{
    unsigned count = 0;
    for (Node* child = firstChild(); child; child = child->nextSibling())
        ++count;
    return count;
}

Node* ContainerNode::traverseToChildAt(unsigned index) const
{
    Node* child = firstChild();
    for (; child && index > 0; --index)
        child = child->nextSibling();
    return child;
}

static void dispatchChildInsertionEvents(Node& child)
{
    Ref document = child.document();
    if (child.isInShadowTree() || document->shouldNotFireMutationEvents())
        return;

    ASSERT_WITH_SECURITY_IMPLICATION(ScriptDisallowedScope::InMainThread::isEventDispatchAllowedInSubtree(child));

    RefPtr c = child;
    if (c->parentNode() && document->hasListenerType(Document::ListenerType::DOMNodeInserted))
        c->dispatchScopedEvent(MutationEvent::create(eventNames().DOMNodeInsertedEvent, Event::CanBubble::Yes, protect(c->parentNode()).get()));

    // dispatch the DOMNodeInsertedIntoDocument event to all descendants
    if (c->isConnected() && document->hasListenerType(Document::ListenerType::DOMNodeInsertedIntoDocument)) {
        for (; c; c = NodeTraversal::next(*c, &child))
            c->dispatchScopedEvent(MutationEvent::create(eventNames().DOMNodeInsertedIntoDocumentEvent, Event::CanBubble::No));
    }
}

static void dispatchChildRemovalEvents(Ref<Node>& child)
{
    ASSERT_WITH_SECURITY_IMPLICATION(ScriptDisallowedScope::InMainThread::isEventDispatchAllowedInSubtree(child));
    Ref<Document> document = child->document();
    InspectorInstrumentation::willRemoveDOMNode(document, child.get());

    if (child->isInShadowTree() || document->shouldNotFireMutationEvents())
        return;

    // dispatch pre-removal mutation events
    if (child->parentNode() && document->hasListenerType(Document::ListenerType::DOMNodeRemoved))
        child->dispatchScopedEvent(MutationEvent::create(eventNames().DOMNodeRemovedEvent, Event::CanBubble::Yes, protect(child->parentNode()).get()));

    // dispatch the DOMNodeRemovedFromDocument event to all descendants
    if (child->isConnected() && document->hasListenerType(Document::ListenerType::DOMNodeRemovedFromDocument)) {
        for (RefPtr currentNode = child.copyRef(); currentNode; currentNode = NodeTraversal::next(*currentNode, child.ptr()))
            currentNode->dispatchScopedEvent(MutationEvent::create(eventNames().DOMNodeRemovedFromDocumentEvent, Event::CanBubble::No));
    }
}

ExceptionOr<Element*> ContainerNode::querySelector(const String& selectors)
{
    Ref document = this->document();
    if (auto result = document->resultForSelector(*this, selectors))
        return *result;
    auto query = document->selectorQueryForString(selectors);
    if (query.hasException())
        return query.releaseException();
    auto& selectorQuery = query.releaseReturnValue();
    RefPtr result = selectorQuery.queryFirst(*this);
    if (selectorQuery.shouldStoreInDocument())
        document->addResultForSelector(*this, selectors, result.get(), selectorQuery.classNameToMatch());
    return result.get();
}

ExceptionOr<Ref<NodeList>> ContainerNode::querySelectorAll(const String& selectors)
{
    Ref document = this->document();
    if (auto results = document->resultForSelectorAll(*this, selectors))
        return Ref<NodeList> { StaticWrapperNodeList::create(results.releaseNonNull()) };
    auto query = document->selectorQueryForString(selectors);
    if (query.hasException())
        return query.releaseException();
    auto isCacheable = query.returnValue().shouldStoreInDocument();
    auto classNameToMatch = query.returnValue().classNameToMatch();
    auto nodeList = query.releaseReturnValue().queryAll(*this);
    if (isCacheable)
        document->addResultForSelectorAll(*this, selectors, nodeList, classNameToMatch);

#if ENABLE(MEDIA_STREAM)
    if (document->quirks().shouldEnableFacebookFlagQuirk() && nodeList->length() && selectors == "script[data-sjs]:not([data-processed])"_s)
        nodeList = document->quirks().applyFacebookFlagQuirk(document, nodeList);
#endif

    return nodeList;
}

Ref<HTMLCollection> ContainerNode::getElementsByTagName(const AtomString& qualifiedName)
{
    ASSERT(!qualifiedName.isNull());

    if (qualifiedName == starAtom())
        return ensureRareData().ensureNodeLists().addCachedCollection<AllDescendantsCollection>(*this);

    if (document().isHTMLDocument())
        return ensureRareData().ensureNodeLists().addCachedCollection<HTMLTagCollection>(*this, qualifiedName);
    return ensureRareData().ensureNodeLists().addCachedCollection<TagCollection>(*this, qualifiedName);
}

Ref<HTMLCollection> ContainerNode::getElementsByTagNameNS(const AtomString& namespaceURI, const AtomString& localName)
{
    ASSERT(!localName.isNull());
    return ensureRareData().ensureNodeLists().addCachedTagCollectionNS(*this, namespaceURI.isEmpty() ? nullAtom() : namespaceURI, localName);
}

Ref<HTMLCollection> ContainerNode::getElementsByClassName(const AtomString& classNames)
{
    return ensureRareData().ensureNodeLists().addCachedCollection<ClassCollection>(*this, classNames);
}

Ref<RadioNodeList> ContainerNode::radioNodeList(const AtomString& name)
{
    ASSERT(hasTagName(HTMLNames::formTag) || hasTagName(HTMLNames::fieldsetTag));
    return ensureRareData().ensureNodeLists().addCacheWithAtomName<RadioNodeList>(*this, name);
}

Ref<HTMLCollection> ContainerNode::children()
{
    return ensureRareData().ensureNodeLists().addCachedCollection<HTMLNodeChildrenCollection>(*this);
}

Element* ContainerNode::firstElementChild() const
{
    return ElementTraversal::firstChild(*this);
}

Element* ContainerNode::lastElementChild() const
{
    return ElementTraversal::lastChild(*this);
}

unsigned ContainerNode::childElementCount() const
{
    auto children = childrenOfType<Element>(*this);
    return std::distance(children.begin(), { });
}

ExceptionOr<void> ContainerNode::append(FixedVector<NodeOrString>&& vector)
{
    auto result = convertNodesOrStringsIntoNodeVector(WTF::move(vector));
    if (result.hasException())
        return result.releaseException();

    auto newChildren = result.releaseReturnValue();
    if (auto checkResult = ensurePreInsertionValidityForPhantomDocumentFragment(newChildren); checkResult.hasException())
        return checkResult;

    Ref protectedThis { *this };
    if (auto appendResult = insertChildrenBeforeWithoutPreInsertionValidityCheck(WTF::move(newChildren)); appendResult.hasException())
        return appendResult;

    rebuildSVGExtensionsElementsIfNecessary();
    dispatchSubtreeModifiedEvent();

    return { };
}

ExceptionOr<void> ContainerNode::prepend(FixedVector<NodeOrString>&& vector)
{
    auto result = convertNodesOrStringsIntoNodeVector(WTF::move(vector));
    if (result.hasException())
        return result.releaseException();

    RefPtr nextChild = firstChild();
    auto newChildren = result.releaseReturnValue();
    if (auto checkResult = ensurePreInsertionValidityForPhantomDocumentFragment(newChildren, nextChild.get()); checkResult.hasException())
        return checkResult;

    Ref protectedThis { *this };
    if (auto appendResult = insertChildrenBeforeWithoutPreInsertionValidityCheck(WTF::move(newChildren), nextChild.get()); appendResult.hasException())
        return appendResult;

    rebuildSVGExtensionsElementsIfNecessary();
    dispatchSubtreeModifiedEvent();

    return { };
}

// https://dom.spec.whatwg.org/#dom-parentnode-replacechildren
ExceptionOr<void> ContainerNode::replaceChildren(FixedVector<NodeOrString>&& vector)
{
    auto result = convertNodesOrStringsIntoNodeVector(WTF::move(vector));
    if (result.hasException())
        return result.releaseException();
    auto newChildren = result.releaseReturnValue();

    if (auto checkResult = ensurePreInsertionValidityForPhantomDocumentFragment(newChildren, nullptr, AcceptChildOperation::ReplaceAll); checkResult.hasException())
        return checkResult;

    Ref protectedThis { *this };
    ChildListMutationScope mutation(*this);
    NodeVector removedChildren;
    auto beforeScriptExecutionCount = ScriptController::scriptExecutionCount();
    removeAllChildrenWithScriptAssertionMaybeAsync(ChildChange::Source::API, removedChildren, DeferChildrenChanged::No);

    if (ScriptController::scriptExecutionCount() != beforeScriptExecutionCount) [[unlikely]] {
        if (auto checkResult = ensurePreInsertionValidityForPhantomDocumentFragment(newChildren, nullptr, AcceptChildOperation::ReplaceAll); checkResult.hasException())
            return checkResult;
    }

    if (auto appendResult = insertChildrenBeforeWithoutPreInsertionValidityCheck(WTF::move(newChildren)); appendResult.hasException())
        return appendResult;

    rebuildSVGExtensionsElementsIfNecessary();
    dispatchSubtreeModifiedEvent();

    return { };
}

void ContainerNode::replaceChildrenWithoutValidityCheck(NodeVector&& newChildren)
{
    ChildListMutationScope mutation(*this);
    NodeVector removedChildren;
    removeAllChildrenWithScriptAssertionMaybeAsync(ChildChange::Source::API, removedChildren, DeferChildrenChanged::No);
    auto appendResult = insertChildrenBeforeWithoutPreInsertionValidityCheck(WTF::move(newChildren));
    RELEASE_ASSERT(!appendResult.hasException());
    rebuildSVGExtensionsElementsIfNecessary();
    dispatchSubtreeModifiedEvent();
}

static void runMovingStepsForShadowIncludingInclusiveDescendants(Node& root, ContainerNode& oldParent, Node& subtreeRoot, bool newParentIsConnected, Node::MovingType movingType)
{
    for (RefPtr inclusiveDescendant = &root; inclusiveDescendant; inclusiveDescendant = NodeTraversal::next(*inclusiveDescendant, &root)) {
        movingType.isSubtreeRoot = inclusiveDescendant == &subtreeRoot;

        if (newParentIsConnected) {
            if (RefPtr element = dynamicDowncast<Element>(*inclusiveDescendant); element && element->isDefinedCustomElement())
                CustomElementReactionQueue::enqueueConnectedMoveCallbackIfNeeded(*element);
        }
        inclusiveDescendant->movingSteps(movingType, oldParent, subtreeRoot);

        if (RefPtr shadowRoot = inclusiveDescendant->shadowRoot())
            runMovingStepsForShadowIncludingInclusiveDescendants(*shadowRoot, oldParent, subtreeRoot, newParentIsConnected, { });
    }
}

static bool renderTreeUpdateCanReachMovedNode(const Node& node)
{
    for (auto* ancestor = node.parentElementInComposedTree(); ancestor; ancestor = ancestor->parentElementInComposedTree()) {
        if (ancestor->renderer())
            return true;
        if (!ancestor->hasDisplayContents())
            return false;
    }
    return false;
}

// https://dom.spec.whatwg.org/#dom-parentnode-movebefore
ExceptionOr<void> ContainerNode::moveBefore(Node& node, RefPtr<Node>&& refChild)
{
    if (refChild == &node)
        refChild = node.nextSibling();

    // From https://dom.spec.whatwg.org/#move
    if (&shadowIncludingRoot() != &node.shadowIncludingRoot())
        return Exception { ExceptionCode::HierarchyRequestError };

    if (containsIncludingHostElements(node, *this))
        return Exception { ExceptionCode::HierarchyRequestError };

    if (refChild && refChild->parentNode() != this)
        return Exception { ExceptionCode::NotFoundError };

    if (!node.isElementNode() && !node.isCharacterDataNode())
        return Exception { ExceptionCode::HierarchyRequestError };

    if (is<Text>(node) && is<Document>(*this))
        return Exception { ExceptionCode::HierarchyRequestError };

    if (is<Document>(*this) && is<Element>(node)) {
        bool hasElementChild = childElementCount() > 0;
        bool childIsDoctype = refChild && refChild->isDocumentTypeNode();

        if (hasElementChild || childIsDoctype)
            return Exception { ExceptionCode::HierarchyRequestError };

        if (refChild) {
            for (RefPtr followingSibling = refChild; followingSibling; followingSibling = followingSibling->nextSibling()) {
                if (followingSibling->isDocumentTypeNode())
                    return Exception { ExceptionCode::HierarchyRequestError };
            }
        }
    }

    RefPtr oldParent = node.parentNode();
    ASSERT(oldParent);

    RefPtr oldPreviousSibling = node.previousSibling();
    RefPtr oldNextSibling = node.nextSibling();

    auto removalChildChange = makeChildChangeForMoveRemoval(node);
    std::optional<ChildChange> insertionChildChange;

    {
        Ref nodeDocument = node.document();
        WidgetHierarchyUpdatesSuspensionScope suspendWidgetHierarchyUpdates;
        ScriptDisallowedScope::InMainThread scriptDisallowedScope;
        ChildListMutationScope(*oldParent).willRemoveChild(node);
        node.notifyMutationObserversNodeWillDetach();
        nodeDocument->nodeWillBeMoved(node);

        {
            Style::ChildChangeInvalidation styleInvalidation(*oldParent, removalChildChange);

            if (oldNextSibling) {
                oldNextSibling->setPreviousSibling(oldPreviousSibling.get());
                node.setNextSibling(nullptr);
            } else {
                ASSERT(oldParent->lastChild() == &node);
                oldParent->setLastChild(oldPreviousSibling.get());
            }

            if (oldPreviousSibling) {
                oldPreviousSibling->setNextSibling(oldNextSibling.get());
                node.setPreviousSibling(nullptr);
            } else {
                ASSERT(oldParent->firstChild() == &node);
                oldParent->setFirstChild(oldNextSibling.get());
            }

            node.updateAncestorConnectedSubframeCountForRemoval();
            // FIXME(319588): Handle inspector DOM breakpoints (e.g. InspectorInstrumentation::willRemoveDOMNode)
            InspectorInstrumentation::didRemoveDOMNode(nodeDocument, node);
            node.setParentNode(nullptr);
        }

        // FIXME(281223): Handle slot assignments and live ranges.

        insertionChildChange.emplace(makeChildChangeForMoveInsertion(*this, node, refChild.get()));
        {
            Style::ChildChangeInvalidation styleInvalidation(*this, *insertionChildChange);

            if (refChild)
                insertBeforeCommon(*refChild, node);
            else
                appendChildCommon(node);
            // FIXME(319588): Handle inspector DOM breakpoints (e.g. InspectorInstrumentation::willInsertDOMNode)
            InspectorInstrumentation::didInsertDOMNode(protect(document()), node);

            node.setTreeScopeRecursivelyToMatch(*this);
        }
        node.updateAncestorConnectedSubframeCountForInsertion();
        ChildListMutationScope(*this).childAdded(node);
    }

    auto newParentIsConnected = isConnected();

    runMovingStepsForShadowIncludingInclusiveDescendants(node, *oldParent, node, newParentIsConnected, { .didRemoveFromOldTreeScope = oldParent->isInTreeScope(), .didInsertIntoNewTreeScope = isInTreeScope() });

    if (!renderTreeUpdateCanReachMovedNode(node))
        destroyRenderTreeIfNeeded(node);

    oldParent->childrenChanged(removalChildChange);
    childrenChanged(*insertionChildChange);

    return { };
}

HTMLCollection* ContainerNode::cachedHTMLCollection(CollectionType type)
{
    return hasRareData() && rareData()->nodeLists() ? rareData()->nodeLists()->cachedCollection<HTMLCollection>(type) : nullptr;
}

ContainerNode& ContainerNode::traverseToRootNode() const
{
    return traverseToRootNodeInternal(*this);
}

void ContainerNode::resetChildStyleRelations()
{
    clearStyleFlags({
        NodeStyleFlag::ChildrenAffectedByFirstChildRules,
        NodeStyleFlag::ChildrenAffectedByLastChildRules,
        NodeStyleFlag::ChildrenAffectedByForwardPositionalRules,
        NodeStyleFlag::ChildrenAffectedByBackwardPositionalRules
    });
}

void ContainerNode::resetAllDescendantStyleRelations()
{
    resetChildStyleRelations();

    clearStyleFlags({
        NodeStyleFlag::DescendantsAffectedByForwardPositionalRules,
        NodeStyleFlag::DescendantsAffectedByBackwardPositionalRules
    });
}

void ContainerNode::resetHasSiblingFlags()
{
    clearStyleFlags({
        NodeStyleFlag::AffectedByHasWithBackwardSiblingRelationship,
        NodeStyleFlag::AffectedByHasWithForwardSiblingRelationship,
        NodeStyleFlag::AffectedByHasWithAdjacentSiblingRelationship,
    });
}

} // namespace WebCore
