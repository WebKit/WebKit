/*
 * Copyright (C) 2019-2025 Apple Inc. All rights reserved.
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

#if ENABLE(ACCESSIBILITY_ISOLATED_TREE)
#include "AXIsolatedTree.h"

#include "AXAttributeCacheScope.h"
#include "AXGeometryManager.h"
#include "AXIsolatedObject.h"
#include "AXLocalFrame.h"
#include "AXLogger.h"
#include "AXNotifications.h"
#include "AXObjectCacheInlines.h"
#include "AXTreeStore.h"
#include "AXTreeStoreInlines.h"
#include "AXUtilities.h"
#include "AccessibilityNodeObject.h"
#include "AccessibilityNodeObjectInlines.h"
#include "AccessibilityObjectInlines.h"
#include "AccessibilityScrollView.h"
#include "Chrome.h"
#include "ChromeClient.h"
#include "DocumentPage.h"
#include "DocumentView.h"
#include "FrameSelection.h"
#include "HTMLNames.h"
#include "LocalFrameView.h"
#include "Logging.h"
#include "Settings.h"
#include <wtf/Borrow.h>
#include <wtf/MonotonicTime.h>
#include <wtf/NeverDestroyed.h>
#include <wtf/SetForScope.h>
#include <wtf/SystemTracing.h>
#include <wtf/TZoneMallocInlines.h>
#include <wtf/text/MakeString.h>

namespace WebCore {

using namespace HTMLNames;

DEFINE_ALLOCATOR_WITH_HEAP_IDENTIFIER(AXIsolatedTree);
WTF_MAKE_TZONE_ALLOCATED_IMPL(AXIsolatedTree);
WTF_MAKE_TZONE_ALLOCATED_IMPL(AXIDAndCharacterRange);

static const Seconds CreationFeedbackInterval { 3_s };

std::atomic<bool> AXIsolatedTree::s_anyTreeNeedsTearDown { false };

HashMap<FrameIdentifier, Ref<AXIsolatedTree>>& AXIsolatedTree::treeFrameCache()
{
    static NeverDestroyed<HashMap<FrameIdentifier, Ref<AXIsolatedTree>>> map;
    return map;
}

AXIsolatedTree::AXIsolatedTree(AXObjectCache& axObjectCache)
    : AXTreeStore(axObjectCache.treeID())
    , m_axObjectCache(&axObjectCache)
    , m_geometryManager(axObjectCache.m_geometryManager.ptr())
    , m_pageActivityState(axObjectCache.pageActivityState())
{
    AXTRACE("AXIsolatedTree::AXIsolatedTree"_s);
    AX_ASSERT(isMainThread());

    // If any of these are null at construction, the cached m_isMainFrame and
    // m_siteIsolationEnabled values below will be wrong for the tree's entire
    // lifetime. We _should_ always have a valid document, frame, and page, hence
    // the asserts. If this assumption proves to be wrong, we can investigate further.
    RefPtr document = axObjectCache.document();
    AX_ASSERT(document);
    RefPtr frame = document ? document->frame() : nullptr;
    AX_ASSERT(frame);
    RefPtr page = frame ? frame->page() : nullptr;
    AX_ASSERT(page);
    m_isMainFrame = frame && frame->isMainFrame();
    m_siteIsolationEnabled = page && page->settings().siteIsolationEnabled();
}

AXIsolatedTree::~AXIsolatedTree()
{
    AXTRACE("AXIsolatedTree::~AXIsolatedTree"_s);
}

void AXIsolatedTree::queueForDestruction()
{
    AXTRACE("AXIsolatedTree::queueForDestruction"_s);
    AX_ASSERT(isMainThread());

    Locker locker { m_changeLogLock };
    // Publish anything still in the working buffer before the AX thread tears this tree down.
    // Teardown (clearTreeContentsLocked) only clears m_committedChanges, and every NodeChange
    // left behind holds a Ref to this tree (IsolatedObjectData::tree), so stranding them would
    // be a self-reference cycle that keeps the tree alive forever.
    commitWorkingChangesLocked();
    // Note that setting m_hasPendingChanges here is deliberately redundant (since commitWorkingChages
    // also sets it). It's repeated here because teardown depends on it, and would fail silently without
    // it, since applyPendingChangesOrTearDown early-exits if not set. Setting it here makes queueForDestruction()
    // correct no matter what commitWorkingChanges() does, now or in the future.
    m_hasPendingChanges.store(true);

    m_queuedForDestruction = true;
    s_anyTreeNeedsTearDown.store(true, std::memory_order_relaxed);
}

Ref<AXIsolatedTree> AXIsolatedTree::createEmpty(AXObjectCache& axObjectCache)
{
    AXTRACE("AXIsolatedTree::createEmpty"_s);
    AX_ASSERT(isMainThread());

    auto tree = adoptRef(*new AXIsolatedTree(axObjectCache));
    axObjectCache.initializeIsolatedTreeGeometry();

    if (RefPtr axRoot = axObjectCache.document() ? axObjectCache.getOrCreate(protect(protect(axObjectCache.document())->view())) : nullptr) {
        tree->updatingSubtree(axRoot.get());
        tree->createEmptyContent(*axRoot);
    }

    tree->updateLoadingProgress(axObjectCache.loadingProgress());
    tree->m_processingProgress = 0;

#if ENABLE(ACCESSIBILITY_LOCAL_FRAME)
    tree->updateFrameGeometryAndScrollPositionIfNeeded(axObjectCache);
#endif

    // Now that the tree is ready to take client requests, add it to the tree maps so that it can be found.
    storeTree(axObjectCache, tree);

    return tree;
}

void AXIsolatedTree::createEmptyContent(AccessibilityObject& axRoot)
{
    assertIsMainThread();
    AX_ASSERT(!axRoot.isDetached());
    AX_ASSERT(axRoot.isScrollArea() && !axRoot.parentObject());

    // An empty content tree consists only of the ScrollView and WebArea objects.
    m_isEmptyContentTree = true;

    // Create the IsolatedObjects for the root/ScrollView and WebArea.
    auto rootData = createIsolatedObjectData(axRoot, *this);
#if !ENABLE(ACCESSIBILITY_LOCAL_FRAME)
    // When ACCESSIBILITY_LOCAL_FRAME is enabled, the root's screen-relative position is
    // derived dynamically from the tree's frame geometry, so we don't need to cache it.
    rootData.setProperty(AXProperty::ScreenRelativePosition, axRoot.screenRelativePosition());
#endif
    SUPPRESS_FORWARD_DECL_ARG NodeChange rootAppend { WTF::move(rootData), axRoot.wrapper(), nextChangeSequence() };

    RefPtr axWebArea = Accessibility::findUnignoredChild(axRoot, [] (auto& object) {
        return object->isWebArea();
    });
    if (!axWebArea) {
        // FIXME: Can hit this almost 100% of the time on google.com with ENABLE(ACCESSIBILITY_LOCAL_FRAME).
        AX_BROKEN_ASSERT_NOT_REACHED();
        return;
    }
    auto webAreaData = createIsolatedObjectData(*axWebArea, *this);
    webAreaData.setProperty(AXProperty::ScreenRelativePosition, axWebArea->screenRelativePosition());
    SUPPRESS_FORWARD_DECL_ARG NodeChange webAreaAppend { WTF::move(webAreaData), axWebArea->wrapper(), nextChangeSequence() };

    m_nodeMap.set(axRoot.objectID(), ParentChildrenIDs { std::nullopt, { axWebArea->objectID() } });
    m_nodeMap.set(axWebArea->objectID(), ParentChildrenIDs { axRoot.objectID(), { } });

    setPendingRootNodeID(axRoot.objectID());
    markDirtyAndGetWorkingChanges().focusedNodeID = Markable<AXID> { axWebArea->objectID() };
    Vector<NodeChange> appends(ReserveCapacityTag { }, 2);
    appends.append(WTF::move(rootAppend));
    appends.append(WTF::move(webAreaAppend));
    queueAppendsAndRemovals(WTF::move(appends), { });
}

RefPtr<AXIsolatedTree> AXIsolatedTree::create(AXObjectCache& axObjectCache)
{
    AXTRACE("AXIsolatedTree::create"_s);
    AX_ASSERT(isMainThread());

    auto tree = adoptRef(*new AXIsolatedTree(axObjectCache));
    if (RefPtr existingTree = isolatedTreeForID(tree->treeID()))
        tree->m_replacingTree = existingTree;
    axObjectCache.initializeIsolatedTreeGeometry();

    RefPtr document = axObjectCache.document();
    if (!document)
        return nullptr;

    if (AXObjectCache::isAppleInternalInstall()) [[unlikely]]
        WTFBeginSignpostAlways(tree.ptr(), InitialAccessibilityIsolatedTreeBuild, "building isolated tree for AXObjectCache: %" PRIVATE_LOG_STRING ", is the top-document: %d", makeUTF8CString(axObjectCache.debugDescription()), document->isTopDocument());

    if (!Accessibility::inRenderTreeOrStyleUpdate(*document))
        document->updateLayoutIgnorePendingStylesheets();

    // Generate the nodes of the tree and set its root and focused objects.
    // For this, we need the root and focused objects of the AXObject tree.
    RefPtr axRoot = axObjectCache.getOrCreate(protect(document->view()));
    if (axRoot)
        tree->generateSubtree(*axRoot);

    if (RefPtr axFocus = axObjectCache.focusedObjectForPage(protect(document->page())))
        tree->setFocusedNodeID(axFocus->objectID());
    tree->setSelectedTextMarkerRange(document->selection().selection());
    tree->setInitialSortedLiveRegions(axIDs(axObjectCache.sortedLiveRegions()));
    tree->setInitialSortedNonRootWebAreas(axIDs(axObjectCache.sortedNonRootWebAreas()));
    tree->updateLoadingProgress(axObjectCache.loadingProgress());

    auto relations = axObjectCache.relations();
    // Add unconnected nodes for relation origins and targets that are either
    // ignored or have no renderer (e.g., inside display:none containers).
    auto addUnconnectedNodeIfNeeded = [&tree, &axObjectCache] (AXID objectID) {
        RefPtr axObject = axObjectCache.objectForID(objectID);
        if (axObject && (axObject->isIgnored() || !axObject->renderer()))
            tree->addUnconnectedNode(axObject.releaseNonNull());
    };

    // relations.keys() gives us all objects that are the origin of a relation.
    for (auto& relatedObjectID : borrow(relations).keys())
        addUnconnectedNodeIfNeeded(relatedObjectID);

    // relationTargetIDs() gives us all objects that are the target of a relation.
    for (auto& targetID : axObjectCache.relationTargetIDs())
        addUnconnectedNodeIfNeeded(targetID);
    tree->updateRelations(WTF::move(relations));

#if ENABLE(ACCESSIBILITY_LOCAL_FRAME)
    tree->updateFrameGeometryAndScrollPositionIfNeeded(axObjectCache);
#endif

    // Now that the tree is ready to take client requests, add it to the tree maps so that it can be found.
    storeTree(axObjectCache, tree);

    if (AXObjectCache::isAppleInternalInstall()) [[unlikely]]
        WTFEndSignpostAlways(tree.ptr(), InitialAccessibilityIsolatedTreeBuild);
    return tree;
}

void AXIsolatedTree::storeTree(AXObjectCache& cache, const Ref<AXIsolatedTree>& tree)
{
    assertIsMainThread();

    // Atomically publish any working-buffer writes into m_committedChanges before the tree
    // becomes externally visible.
    auto shouldEagerlyApply = tree->commitWorkingChanges();

    // Once we've added this new tree to the AXTreeStore, clients will be able to use
    // it off the main-thread. Make any final state mutations while we are the only thread
    // that can touch this tree.
    cache.setIsolatedTree(tree);
    AXTreeStore::set(tree->treeID(), tree.ptr());
    tree->m_replacingTree = nullptr;

    {
        Locker locker { s_storeLock };
        treeFrameCache().set(cache.frameID(), tree.copyRef());
    }
    AX_ASSERT(!tree->m_workingChangesDirty);

    // Now that the tree is reachable off the main thread, hand the initial contents over.
    tree->dispatchEagerApplyIfNeeded(shouldEagerlyApply);
}

double AXIsolatedTree::loadingProgress()
{
    return .50 * m_loadingProgress + .50 * m_processingProgress;
}

void AXIsolatedTree::reportLoadingProgress(double processingProgress)
{
    AXTRACE("AXIsolatedTree::reportLoadingProgress"_s);
    AX_ASSERT(isMainThread());

    if (!isEmptyContentTree()) {
        AX_ASSERT_NOT_REACHED();
        return;
    }

    m_processingProgress = processingProgress;
    String title = AXProcessingPage(loadingProgress());
    AXLOG(title);

    CheckedPtr cache = axObjectCache();
    if (RefPtr axWebArea = cache ? cache->rootWebArea() : nullptr) {
        AXPropertyVector properties;
        properties.append({ AXProperty::WebAreaTitle, WTF::move(title) });
        overrideNodeProperties(axWebArea->objectID(), WTF::move(properties));
        if (cache)
            cache->postPlatformNotification(*axWebArea, AXNotification::LayoutComplete);
    }
}

void AXIsolatedTree::removeTreeForFrameID(FrameIdentifier frameID)
{
    AXTRACE("AXIsolatedTree::removeTreeForFrameID"_s);
    AX_ASSERT(isMainThread());

    Locker locker { s_storeLock };
    if (RefPtr tree = treeFrameCache().take(frameID)) {
        tree->m_geometryManager = nullptr;
        tree->queueForDestruction();
    }
}

RefPtr<AXIsolatedTree> AXIsolatedTree::treeForFrameID(FrameIdentifier frameID)
{
    Locker locker { s_storeLock };
    return treeFrameCache().get(frameID);
}

void AXIsolatedTree::generateSubtree(AccessibilityObject& axObject)
{
    AXTRACE("AXIsolatedTree::generateSubtree"_s);
    AX_ASSERT(isMainThread());

    if (axObject.isDetached())
        return;

    // We're about to a lot of read-only work, so start the attribute cache.
    AXAttributeCacheScope enableCache(protect(axObject.axObjectCache()));
    collectNodeChangesForSubtree(axObject);
    queueRemovalsAndUnresolvedChanges();
}

bool AXIsolatedTree::shouldCreateNodeChange(AccessibilityObject& axObject)
{
    assertIsMainThread();
    // We should never create an isolated object from a detached or ignored object, unless we aren't
    // enforcing ignored in the core accessibility tree.
    return !axObject.isDetached()
        && (axObject.includeIgnoredInCoreTree()
            || !axObject.isIgnored()
            || m_unconnectedNodes.contains(axObject.objectID()));
}

std::optional<AXIsolatedTree::NodeChange> AXIsolatedTree::nodeChangeForObject(Ref<AccessibilityObject> axObject, std::optional<uint64_t> sequence)
{
    assertIsMainThread();
    AX_ASSERT(!axObject->isDetached());

    if (!shouldCreateNodeChange(axObject.get()))
        return std::nullopt;

    AX_ASSERT(axObject->wrapper());
    auto data = createIsolatedObjectData(axObject, *this);
    Markable parentID = data.parentID;
    // We don't want to update the childrenIDs for an existing object, as |updateChildren| relies on
    // knowing what children have changed (which are new, which are old) to decide what objects to create
    // and destroy. If we were to update childrenIDs here, |updateChildren| would either fail to create
    // objects for new children, and / or leak old ones. |collectNodeChangesForSubtree| has the same behavior.
    m_nodeMap.ensure(axObject->objectID(), [&] {
        return ParentChildrenIDs { parentID, data.childrenIDs };
    }).iterator->value.parentID = parentID;

    SUPPRESS_FORWARD_DECL_ARG NodeChange nodeChange { WTF::move(data), axObject->wrapper(), sequence.value_or(nextChangeSequence()) };

    if (axObject->isRoot())
        setPendingRootNodeID(axObject->objectID());
    return nodeChange;
}

void AXIsolatedTree::queueChange(NodeChange&& nodeChange)
{
    assertIsMainThread();

    AXID objectID = nodeChange.data.axID;
    Markable parentID = nodeChange.data.parentID;
    bool isTextControl = AXCoreObject::isTextControl(nodeChange.data.role);
    auto& pending = markDirtyAndGetWorkingChanges();
    pending.appends.append(WTF::move(nodeChange));

    // An append carries a full, fresh copy of the node's properties, so it supersedes a SelectedTextRange or
    // IsIgnored update already queued for this object in an earlier cycle. Drop those stale updates; without this
    // they would apply after the append on the reader thread (appends are applied before property changes) and
    // clobber the fresh selection or ignored state. Updates queued after this append are preserved (last-writer-wins).
    // SelectedTextRange only exists on text controls, which keeps this scan off the common append.
    //
    // FIXME: An append supersedes *any* earlier-queued property change for the same object (as the
    // same-cycle dedup in processQueuedNodeUpdates() already assumes), but we limit this to these properties
    // for now since other properties may intentionally be pushed as targeted updates. Consider generalizing.
    if (!pending.propertyChanges.isEmpty()) {
        for (auto& change : borrow(pending.propertyChanges)) {
            if (change.axID == objectID) {
                change.properties.removeAllMatching([isTextControl](const auto& property) {
                    return property.first == AXProperty::IsIgnored || (isTextControl && property.first == AXProperty::SelectedTextRange);
                });
            }
        }
        pending.propertyChanges.removeAllMatching([] (const auto& change) {
            return change.properties.isEmpty();
        });
    }

    if (parentID) {
        auto siblingsIDs = m_nodeMap.get(*parentID).childrenIDs;
        pending.childrenUpdates.append({ *parentID, WTF::move(siblingsIDs) });
    }

    ASSERT_WITH_MESSAGE(objectID != parentID, "object ID was the same as its parent ID (%s) when queueing a node change", objectID.loggingString());
    ASSERT_WITH_MESSAGE(m_nodeMap.contains(objectID), "node map should've contained objectID: %s", objectID.loggingString());
    auto childrenIDs = m_nodeMap.get(objectID).childrenIDs;
    pending.childrenUpdates.append({ objectID, WTF::move(childrenIDs) });
}

void AXIsolatedTree::addUnconnectedNode(Ref<AccessibilityObject> axObject)
{
    AXTRACE("AXIsolatedTree::addUnconnectedNode"_s);
    assertIsMainThread();

    auto objectID = axObject->objectID();
    if (m_unconnectedNodes.contains(objectID)) {
        AXLOG(makeString("AXIsolatedTree::addUnconnectedNode exiting because an isolated object for "_s, objectID.loggingString(), " already exists."_s));
        return;
    }

    if (axObject->isDetached() || !axObject->wrapper()) {
        AXLOG(makeString("AXIsolatedTree::addUnconnectedNode bailing because associated live object ID "_s, objectID.loggingString(), " had no wrapper or is detached. Object is:"_s));
        AXLOG(axObject.ptr());
        return;
    }
    AXLOG(makeString("AXIsolatedTree::addUnconnectedNode creating isolated object from live object ID "_s, objectID.loggingString()));

    // Mark this as an unconnected node before creating its isolated data below, as
    // createIsolatedObjectData() gates caching of the full property set on isUnconnectedNode().
    m_unconnectedNodes.add(objectID);

    // Because we are queuing a change for an object not intended to be connected to the rest of the tree,
    // we don't need to update m_nodeMap or m_workingChanges.childrenUpdates for this object or its parent as is
    // done in AXIsolatedTree::nodeChangeForObject and AXIsolatedTree::queueChange.
    //
    // Instead, just directly create and queue the node change so m_readerThreadNodeMap can hold a reference
    // to it. It will be removed from m_readerThreadNodeMap when the corresponding DOM element, renderer, or
    // other entity is removed from the page.
    SUPPRESS_FORWARD_DECL_ARG NodeChange nodeChange { createIsolatedObjectData(axObject, *this), axObject->wrapper(), nextChangeSequence() };
    auto& workingChanges = markDirtyAndGetWorkingChanges();
    workingChanges.appends.append(WTF::move(nodeChange));
#if ASSERT_ENABLED
    workingChanges.unconnectedNodeIDs.append(objectID);
#endif
}

void AXIsolatedTree::queueRemovals(Vector<NodeAndParentID>&& subtreeRemovals)
{
    assertIsMainThread();

    // Bail before touching the working buffer when there's nothing to queue.
    if (subtreeRemovals.isEmpty() && m_protectedFromDeletionIDs.isEmpty())
        return;

    auto& pending = markDirtyAndGetWorkingChanges();
    pending.subtreeRemovals.appendVector(WTF::move(subtreeRemovals));
    pending.protectedFromDeletionIDs.addAll(std::exchange(m_protectedFromDeletionIDs, { }));
}

void AXIsolatedTree::queueRemovalsAndUnresolvedChanges()
{
    assertIsMainThread();

    queueAppendsAndRemovals(resolveAppends(), std::exchange(m_subtreesToRemove, { }));
}

Vector<AXIsolatedTree::NodeChange> AXIsolatedTree::resolveAppends()
{
    assertIsMainThread();

    if (m_unresolvedPendingAppends.isEmpty())
        return { };

    CheckedPtr cache = axObjectCache();
    if (!cache)
        return { };

    auto lastFeedbackTime = MonotonicTime::now();
    double counter = 0;
    Vector<NodeChange> resolvedAppends(ReserveCapacityTag { }, m_unresolvedPendingAppends.size());
    // The process of resolving appends can add more IDs to m_unresolvedPendingAppends as we iterate over it, so
    // iterate over an exchanged map instead. Any late-appended IDs will get picked up in the next cycle.
    auto unresolvedPendingAppends = std::exchange(m_unresolvedPendingAppends, { });
    RefPtr replacingTree = m_replacingTree;
    for (const auto& [axID, sequence] : borrow(unresolvedPendingAppends)) {
        if (replacingTree) {
            ++counter;
            if (MonotonicTime::now() - lastFeedbackTime > CreationFeedbackInterval) {
                replacingTree->reportLoadingProgress(counter / unresolvedPendingAppends.size());
                lastFeedbackTime = MonotonicTime::now();
            }
        }

        if (RefPtr axObject = cache->objectForID(axID)) {
            // Pass along the sequence that was recorded when the decision to make this append
            // was decided. The sequence captures when the *decision* to make the append was
            // made, not the timing of when that append is actually resolved (now). Creating
            // a fresh sequence ID here would be logically incorrect and potentially cause bugs.
            if (std::optional nodeChange = nodeChangeForObject(*axObject, sequence))
                resolvedAppends.append(WTF::move(*nodeChange));
        }
    }
    resolvedAppends.shrinkToFit();

    if (replacingTree)
        replacingTree->reportLoadingProgress(1);
    return resolvedAppends;
}

void AXIsolatedTree::queueAppendsAndRemovals(Vector<NodeChange>&& appends, Vector<NodeAndParentID>&& subtreeRemovals)
{
    assertIsMainThread();

    auto parentUpdateIDs = std::exchange(m_needsParentUpdate, { });
    for (auto&& append : borrow(appends))
        queueChange(WTF::move(append));

    for (const auto& axID : parentUpdateIDs) {
        ASSERT_WITH_MESSAGE(m_nodeMap.contains(axID), "An object marked as needing a parent update should've had an entry in the node map by now. ID was %s", axID.loggingString());
        markDirtyAndGetWorkingChanges().parentUpdates.set(axID, *m_nodeMap.get(axID).parentID);
    }

    queueRemovals(WTF::move(subtreeRemovals));
}

void AXIsolatedTree::collectNodeChangesForSubtree(AccessibilityObject& axObject)
{
    AXTRACE("AXIsolatedTree::collectNodeChangesForSubtree"_s);
    AXLOG(axObject);
    assertIsMainThread();

    if (axObject.isDetached()) {
        AXLOG("Can't build an isolated tree branch rooted at a detached object.");
        return;
    }

    SetForScope isCollectingNodeChanges(m_isCollectingNodeChanges, true);

    RefPtr axParent = axObject.parentInCoreTree();
    auto parentID = axParent ? std::optional { axParent->objectID() } : std::nullopt;
    auto axChildrenCopy = axObject.children();

    bool isNewNode;
    {
        Borrow nodeMap { m_nodeMap };
        auto iterator = nodeMap->find(axObject.objectID());
        isNewNode = iterator == nodeMap->end();
        if (!isNewNode) {
            // This object is already in the isolated tree, so there's no need to create full node change for it (doing so is expensive).
            // Protect this object from being deleted. This is important when |axObject| was a child of some other object,
            // but no longer is, and thus the other object will try to queue it for removal. But the fact that we're here
            // indicates this object isn't ready to be removed, just a child of a different parent, so prevent this removal.
            m_protectedFromDeletionIDs.add(axObject.objectID());
            // Update the object's parent if it has changed (but only if we aren't going to create a node change for it,
            // as the act of creating a new node change will correct this as part of creating the new AXIsolatedObject).
            if (parentID && iterator->value.parentID != *parentID && !m_unresolvedPendingAppends.contains(axObject.objectID()))
                m_needsParentUpdate.add(axObject.objectID());

            // Only update the parentID so that we have the right one set for when we process m_needsParentUpdate. We explicitly
            // don't want to update the children IDs in this case, as we need to keep the "old" children around in order for
            // `AXIsolatedTree::updateChildren` to behave correctly.
            iterator->value.parentID = parentID;
        }
    }

    if (isNewNode) {
        m_unresolvedPendingAppends.set(axObject.objectID(), nextChangeSequence());

        Vector<AXID> axChildrenIDs(ReserveCapacityTag { }, axChildrenCopy.size());
        for (const auto& axChild : borrow(axChildrenCopy)) {
            if (axChild.ptr() == &axObject) {
                AX_ASSERT_NOT_REACHED();
                continue;
            }

            axChildrenIDs.append(axChild->objectID());
            collectNodeChangesForSubtree(downcast<AccessibilityObject>(axChild.get()));
        }
        axChildrenIDs.shrinkToFit();

        m_nodeMap.set(axObject.objectID(), ParentChildrenIDs { parentID, WTF::move(axChildrenIDs) });
    } else {
        for (const auto& axChild : borrow(axChildrenCopy)) {
            if (axChild.ptr() == &axObject) {
                AX_ASSERT_NOT_REACHED();
                continue;
            }
            collectNodeChangesForSubtree(downcast<AccessibilityObject>(axChild.get()));
        }
    }
}

void AXIsolatedTree::updateNode(AccessibilityObject& axObject)
{
    AXTRACE("AXIsolatedTree::updateNode"_s);
    AXLOG(&axObject);
    assertIsMainThread();

    if (isUpdatingSubtree())
        return;

    // If we update a node as the result of some side effect while collecting node changes (e.g. a role change from
    // AccessibilityRenderObject::updateRoleAfterChildrenCreation), queue the append up to be resolved with the rest
    // of the collected changes. This prevents us from creating two node changes for the same object.
    if (isCollectingNodeChanges() || !m_unresolvedPendingAppends.isEmpty()) {
        m_unresolvedPendingAppends.set(axObject.objectID(), nextChangeSequence());
        return;
    }

    // Otherwise, resolve the change immediately and queue it up.
    // In both cases, we can't attach the wrapper immediately on the main thread, since the wrapper could be in use
    // on the AX thread (because this function updates an existing node).
    if (auto change = nodeChangeForObject(axObject)) {
        queueChange(WTF::move(*change));
        return;
    }

    // Not able to update axObject. This may be because it is a descendant of a barren object such as a button. In that case, try to update its parent.
    if (!axObject.isDescendantOfBarrenParent())
        return;

    RefPtr axParent = axObject.parentInCoreTree();
    if (!axParent)
        return;

    if (auto change = nodeChangeForObject(downcast<AccessibilityObject>(*axParent)))
        queueChange(WTF::move(*change));
}

void AXIsolatedTree::objectChangedIgnoredState(const AccessibilityObject& object)
{
    AX_ASSERT(isMainThread());

    if (RefPtr parentTable = object.parentTableIfTableCell()) {
        // FIXME: This should be as simple as:
        //     queueNodeUpdate(*parentTable->objectID(), { { AXProperty::Cells, AXProperty::CellSlots, AXProperty::Columns } });
        // As these are the table properties that depend on cells. But we can't do that, because we compute "new" column accessibility objects
        // every time we clearChildren() and addChildren(), so just re-computing AXProperty::Columns means that we won't have AXIsolatedObjects
        // for the columns. Instead we have to do a significantly more wasteful children update.
        queueNodeUpdate(parentTable->objectID(), NodeUpdateOptions::childrenUpdate());
        queueNodeUpdate(parentTable->objectID(), { { AXProperty::Cells, AXProperty::CellSlots } });
    }

    if (object.isLink()) {
        CheckedPtr axObjectCache = m_axObjectCache;
        if (RefPtr webArea = axObjectCache ? axObjectCache->rootWebArea() : nullptr)
            queueNodeUpdate(webArea->objectID(), { AXProperty::DocumentLinks });
    }
}

void AXIsolatedTree::updatePropertiesForSelfAndDescendants(AccessibilityObject& axObject, const AXPropertySet& propertySet)
{
    AXTRACE("AXIsolatedTree::updatePropertiesForSelfAndDescendants"_s);
    AX_ASSERT(isMainThread());

    if (isUpdatingSubtree())
        return;

    Accessibility::enumerateDescendantsIncludingIgnored<AXCoreObject>(axObject, true, [&propertySet, this, protectedThis = Ref { *this }] (auto& descendant) {
        queueNodeUpdate(descendant.objectID(), { propertySet });
    });
}

void AXIsolatedTree::updateNodeProperties(AccessibilityObject& axObject, const AXPropertySet& propertySet)
{
    AXTRACE("AXIsolatedTree::updateNodeProperties"_s);
    AXLOG(makeString("Updating properties for objectID "_s, axObject.objectID().loggingString(), ": "_s));
    assertIsMainThread();

    if (isUpdatingSubtree())
        return;

    AXPropertyVector properties(ReserveCapacityTag { }, propertySet.size());
    for (const auto& property : propertySet) {
        AXLOG(makeString("Property: "_s, property));
        switch (property) {
        case AXProperty::Abbreviation:
            properties.append({ AXProperty::Abbreviation, axObject.abbreviation() });
            break;
        case AXProperty::AccessKey:
            properties.append({ AXProperty::AccessKey, axObject.accessKey() });
            break;
        case AXProperty::AccessibilityText: {
            Vector<AccessibilityText> texts;
            axObject.accessibilityText(texts);
            auto axTextValue = texts.map([] (const auto& text) -> AccessibilityText {
                return { text.text, text.textSource };
            });
            properties.append({ AXProperty::AccessibilityText, WTF::move(axTextValue) });
            break;
        }
        case AXProperty::ARIARoleDescription:
            properties.append({ AXProperty::ARIARoleDescription, axObject.ariaRoleDescription() });
            break;
        case AXProperty::ARIALevel:
            properties.append({ AXProperty::ARIALevel, axObject.ariaLevel() });
            break;
        case AXProperty::HeadingLevel:
            properties.append({ AXProperty::HeadingLevel, axObject.computedHeadingLevel() });
            break;
        case AXProperty::ValueAutofillButtonType:
            properties.append({ AXProperty::ValueAutofillButtonType, static_cast<int>(axObject.valueAutofillButtonType()) });
            properties.append({ AXProperty::IsValueAutofillAvailable, axObject.isValueAutofillAvailable() });
            break;
        case AXProperty::AXColumnCount:
            properties.append({ AXProperty::AXColumnCount, axObject.axColumnCount() });
            break;
        case AXProperty::BrailleLabel:
            properties.append({ AXProperty::BrailleLabel, axObject.brailleLabel() });
            break;
        case AXProperty::BrailleRoleDescription:
            properties.append({ AXProperty::BrailleRoleDescription, axObject.brailleRoleDescription() });
            break;
        case AXProperty::AXColumnIndex: {
            if (std::optional<unsigned> columnIndex = axObject.axColumnIndex())
                properties.append({ AXProperty::AXColumnIndex, *columnIndex });
            break;
        }
        case AXProperty::AXColumnIndexText:
            properties.append({ AXProperty::AXColumnIndexText, axObject.axColumnIndexText() });
            break;
        case AXProperty::CanSetFocusAttribute:
            properties.append({ AXProperty::CanSetFocusAttribute, axObject.canSetFocusAttribute() });
            break;
        case AXProperty::CanSetSelectedAttribute:
            properties.append({ AXProperty::CanSetSelectedAttribute, axObject.canSetSelectedAttribute() });
            break;
        case AXProperty::CanSetValueAttribute:
            properties.append({ AXProperty::CanSetValueAttribute, axObject.canSetValueAttribute() });
            break;
        case AXProperty::Cells:
            properties.append({ AXProperty::Cells, axIDs(axObject.cells()) });
            break;
        case AXProperty::CellSlots:
            properties.append({ AXProperty::CellSlots, axObject.cellSlots() });
            break;
        case AXProperty::ColumnIndex:
            properties.append({ AXProperty::ColumnIndex, axObject.columnIndex() });
            break;
        case AXProperty::ColumnIndexRange:
            properties.append({ AXProperty::ColumnIndexRange, axObject.columnIndexRange() });
            break;
        case AXProperty::IsFocusedWebArea:
            AX_ASSERT(axObject.isWebArea());
            properties.append({ AXProperty::IsFocusedWebArea, axObject.isFocused() });
            break;
#if ENABLE_ACCESSIBILITY_LOCAL_FRAME
        case AXProperty::CrossFrameParentAXID: {
            // The parent's frame ID is only meaningful alongside its AXID, so update both.
            RefPtr crossFrameParent = axObject.isScrollArea() && !axObject.parentObject() ? axObject.crossFrameParentObject() : nullptr;
            WeakPtr parentCache = crossFrameParent ? crossFrameParent->axObjectCache() : nullptr;
            if (parentCache) {
                properties.append({ AXProperty::CrossFrameParentFrameID, parentCache->frameID() });
                properties.append({ AXProperty::CrossFrameParentAXID, Markable { crossFrameParent->objectID() } });
            } else {
                properties.append({ AXProperty::CrossFrameParentFrameID, nullptr });
                properties.append({ AXProperty::CrossFrameParentAXID, nullptr });
            }
            break;
        }
#endif // ENABLE_ACCESSIBILITY_LOCAL_FRAME
        case AXProperty::CurrentState:
            properties.append({ AXProperty::CurrentState, static_cast<int>(axObject.currentState()) });
            break;
        case AXProperty::DatetimeAttributeValue:
            properties.append({ AXProperty::DatetimeAttributeValue, axObject.datetimeAttributeValue() });
            break;
        case AXProperty::DisclosedRows:
            properties.append({ AXProperty::DisclosedRows, axIDs(axObject.disclosedRows()) });
            break;
        case AXProperty::DocumentLinks:
            properties.append({ AXProperty::DocumentLinks, axIDs(axObject.documentLinks()) });
            break;
        case AXProperty::ExplicitOrientation: {
            if (std::optional<AccessibilityOrientation> orientation = axObject.explicitOrientation())
                properties.append({ AXProperty::ExplicitOrientation, *orientation });
            break;
        }
        case AXProperty::Description:
            properties.append({ AXProperty::Description, axObject.description() });
            break;
        case AXProperty::ExtendedDescription:
            properties.append({ AXProperty::ExtendedDescription, axObject.extendedDescription() });
            break;
        case AXProperty::HasClickHandler:
            properties.append({ AXProperty::HasClickHandler, axObject.hasClickHandler() });
            break;
        case AXProperty::IdentifierAttribute:
            properties.append({ AXProperty::IdentifierAttribute, axObject.identifierAttribute() });
            break;
        case AXProperty::InputType:
            if (std::optional inputType = axObject.inputType())
                properties.append({ AXProperty::InputType, *inputType });
            break;
        case AXProperty::InternalLinkElement: {
            auto* linkElement = axObject.internalLinkElement();
            properties.append({ AXProperty::InternalLinkElement, linkElement ? std::optional { linkElement->objectID() } : std::nullopt });
            break;
        }
        case AXProperty::IsChecked:
            AX_ASSERT(axObject.supportsCheckedState());
            properties.append({ AXProperty::IsChecked, axObject.isChecked() });
            properties.append({ AXProperty::ButtonState, axObject.checkboxOrRadioValue() });
            break;
        case AXProperty::IsColumnHeader:
            properties.append({ AXProperty::IsColumnHeader, axObject.isColumnHeader() });
            break;
        case AXProperty::IsEditableWebArea:
            properties.append({ AXProperty::IsEditableWebArea, axObject.isEditableWebArea() });
            break;
        case AXProperty::IsEnabled:
            properties.append({ AXProperty::IsEnabled, axObject.isEnabled() });
            break;
        case AXProperty::IsExpanded:
            properties.append({ AXProperty::IsExpanded, axObject.isExpanded() });
            break;
        case AXProperty::IsHiddenUntilFoundContainer:
            properties.append({ AXProperty::IsHiddenUntilFoundContainer, axObject.isHiddenUntilFoundContainer() });
            break;
        case AXProperty::IsARIAHidden:
            properties.append({ AXProperty::IsARIAHidden, axObject.isARIAHidden() });
            break;
        case AXProperty::IsIgnored:
            properties.append({ AXProperty::IsIgnored, axObject.isIgnored() });
            break;
        case AXProperty::IsRequired:
            properties.append({ AXProperty::IsRequired, axObject.isRequired() });
            break;
        case AXProperty::IsSelected:
            properties.append({ AXProperty::IsSelected, axObject.isSelected() });
            break;
        case AXProperty::IsRowHeader:
            properties.append({ AXProperty::IsRowHeader, axObject.isRowHeader() });
            break;
        case AXProperty::IsVisible:
            properties.append({ AXProperty::IsVisible, axObject.isVisible() });
            break;
        case AXProperty::IsVisited:
            properties.append({ AXProperty::IsVisited, axObject.isVisited() });
            break;
        case AXProperty::MaxValueForRange:
            properties.append({ AXProperty::MaxValueForRange, axObject.maxValueForRange() });
            break;
        case AXProperty::MinValueForRange:
            properties.append({ AXProperty::MinValueForRange, axObject.minValueForRange() });
            break;
        case AXProperty::NameAttribute:
            properties.append({ AXProperty::NameAttribute, axObject.nameAttribute() });
            break;
        case AXProperty::PosInSet:
            properties.append({ AXProperty::PosInSet, axObject.hasAttribute(aria_posinsetAttr) ? axObject.posInSet() : 0 });
            break;
        case AXProperty::RemoteFramePlatformElement:
            properties.append({ AXProperty::RemoteFramePlatformElement, axObject.remoteFramePlatformElement() });
            break;
        case AXProperty::StitchGroups:
            properties.append({ AXProperty::StitchGroups, axObject.stitchGroups() });
            break;
        case AXProperty::StringValue:
            properties.append({ AXProperty::StringValue, axObject.stringValue() });
            break;
        case AXProperty::HasRemoteFrameChild:
            properties.append({ AXProperty::HasRemoteFrameChild, axObject.hasRemoteFrameChild() });
            break;
        case AXProperty::RowIndex:
            properties.append({ AXProperty::RowIndex, axObject.rowIndex() });
            break;
        case AXProperty::RowIndexRange:
            properties.append({ AXProperty::RowIndexRange, axObject.rowIndexRange() });
            break;
        case AXProperty::AXRowIndex: {
            if (std::optional<unsigned> rowIndex = axObject.axRowIndex())
                properties.append({ AXProperty::AXRowIndex, *rowIndex });
            break;
        }
        case AXProperty::AXRowIndexText:
            properties.append({ AXProperty::AXRowIndexText, axObject.axRowIndexText() });
            break;
        case AXProperty::CellScope:
            properties.append({ AXProperty::CellScope, axObject.cellScope() });
            break;
        case AXProperty::HasCursorPointer:
            properties.append({ AXProperty::HasCursorPointer, axObject.hasCursorPointer() });
            break;
        case AXProperty::InvalidStatus:
            properties.append({ AXProperty::InvalidStatus, axObject.invalidStatusIncludingInferred() });
            break;
        case AXProperty::RadioButtonGroupMembers:
            properties.append({ AXProperty::RadioButtonGroupMembers, axIDs(axObject.radioButtonGroup()) });
            break;
        case AXProperty::ScreenRelativePosition:
            properties.append({ AXProperty::ScreenRelativePosition, axObject.screenRelativePosition() });
            break;
        case AXProperty::SelectedOptionCheckmark:
            properties.append({ AXProperty::SelectedOptionCheckmark, axObject.selectedOptionCheckmark() });
            break;
        case AXProperty::SelectedTextRange:
            properties.append({ AXProperty::SelectedTextRange, axObject.selectedTextRange() });
            break;
        case AXProperty::SetSize:
            properties.append({ AXProperty::SetSize, axObject.hasAttribute(aria_setsizeAttr) ? axObject.setSize() : 0 });
            break;
        case AXProperty::SortDirection:
            properties.append({ AXProperty::SortDirection, static_cast<int>(axObject.sortDirection()) });
            break;
        case AXProperty::SpeakAs:
            properties.append({ AXProperty::SpeakAs, axObject.speakAs() });
            break;
        case AXProperty::KeyShortcuts:
            properties.append({ AXProperty::SupportsKeyShortcuts, axObject.supportsKeyShortcuts() });
            properties.append({ AXProperty::KeyShortcuts, axObject.keyShortcuts() });
            break;
        case AXProperty::ShowsCursorOnHover:
            properties.append({ AXProperty::ShowsCursorOnHover, axObject.showsCursorOnHover() });
            break;
        case AXProperty::SupportsARIAOwns:
            properties.append({ AXProperty::SupportsARIAOwns, axObject.supportsARIAOwns() });
            break;
        case AXProperty::SupportsExpanded:
            properties.append({ AXProperty::SupportsExpanded, axObject.supportsExpanded() });
            break;
        case AXProperty::SupportsDragging:
            properties.append({ AXProperty::SupportsDragging, axObject.supportsDragging() });
            break;
        case AXProperty::SupportsPosInSet:
            properties.append({ AXProperty::SupportsPosInSet, axObject.supportsPosInSet() });
            break;
        case AXProperty::SupportsSetSize:
            properties.append({ AXProperty::SupportsSetSize, axObject.supportsSetSize() });
            break;
        case AXProperty::TextInputMarkedTextMarkerRange: {
            AXIDAndCharacterRange value;
            auto range = axObject.textInputMarkedTextMarkerRange();
            if (auto characterRange = range.characterRange(); range && characterRange)
                value = { range.start().objectID(), *characterRange };
            properties.append({ AXProperty::TextInputMarkedTextMarkerRange, WTF::makeUnique<AXIDAndCharacterRange>(value) });
            break;
        }
        case AXProperty::BackgroundColor:
            properties.append({ AXProperty::BackgroundColor, axObject.backgroundColor() });
            break;
        case AXProperty::Font: {
            if (RefPtr parent = axObject.parentObject()) {
                RetainPtr font = axObject.font();
                if (font != parent->font()) {
                    properties.append({ AXProperty::Font, WTF::move(font) });
                    break;
                }
            }
            properties.append({ AXProperty::Font, nullptr });
            break;
        }
        case AXProperty::HasLinethrough:
            properties.append({ AXProperty::HasLinethrough, axObject.lineDecorationStyle().hasLinethrough });
            break;
        case AXProperty::HasTextShadow:
            properties.append({ AXProperty::HasTextShadow, axObject.hasTextShadow() });
            break;
        case AXProperty::IsSubscript:
            properties.append({ AXProperty::IsSubscript, axObject.isSubscript() });
            break;
        case AXProperty::IsSuperscript:
            properties.append({ AXProperty::IsSuperscript, axObject.isSuperscript() });
            break;
        case AXProperty::LinethroughColor:
            properties.append({ AXProperty::LinethroughColor, axObject.lineDecorationStyle().linethroughColor });
            break;
        case AXProperty::RevealableText: {
            if (String text = axObject.revealableText(); !text.isEmpty())
                properties.append({ AXProperty::RevealableText, WTF::move(text) });
            break;
        }
        case AXProperty::TextColor: {
            if (RefPtr parent = axObject.parentObject()) {
                auto color = axObject.textColor();
                if (color != parent->textColor()) {
                    properties.append({ AXProperty::TextColor, color });
                    break;
                }
            }
            // Setting text color to nullptr will remove it from the property map, and allow it to be inherited from an ancestor.
            properties.append({ AXProperty::TextColor, nullptr });
            break;
        }
        case AXProperty::TextRuns:
            properties.append({ AXProperty::TextRuns, WTF::makeUnique<AXTextRuns>(axObject.textRuns()) });
            break;
        case AXProperty::UnderlineColor: {
            if (axObject.hasUnderline())
                properties.append({ AXProperty::UnderlineColor, axObject.lineDecorationStyle().underlineColor });
            else {
                // Queue the default color to remove it from the property map.
                properties.append({ AXProperty::UnderlineColor, Accessibility::defaultColor() });
            }
            break;
        }
        case AXProperty::URL:
            properties.append({ AXProperty::URL, WTF::makeUnique<URL>(axObject.url()) });
            break;
        case AXProperty::ValueForRange:
            properties.append({ AXProperty::ValueForRange, axObject.valueForRange() });
            break;
        default:
            break;
        }
    }

    if (properties.isEmpty())
        return;

    markDirtyAndGetWorkingChanges().propertyChanges.append({ axObject.objectID(), WTF::move(properties) });
}

void AXIsolatedTree::overrideNodeProperties(AXID axID, AXPropertyVector&& properties)
{
    assertIsMainThread();

    if (properties.isEmpty())
        return;

    markDirtyAndGetWorkingChanges().propertyChanges.append({ axID, WTF::move(properties) });
}

void AXIsolatedTree::updateDependentProperties(AccessibilityObject& axObject)
{
    AX_ASSERT(isMainThread());

    auto updateRelatedObjects = [this] (const AccessibilityObject& object) {
        for (const auto& labeledObject : object.labelForObjects())
            queueNodeUpdate(labeledObject->objectID(), NodeUpdateOptions::nodeUpdate());

        for (const auto& describedByObject : object.descriptionForObjects())
            queueNodeUpdate(describedByObject->objectID(), { { AXProperty::AccessibilityText, AXProperty::ExtendedDescription } });
    };
    updateRelatedObjects(axObject);

    // An <img> with neither alt nor title takes its accessible name from an ancestor <figure>'s <figcaption>.
    // If this is a <figure>, update image text underneath.
    auto updateFigureCaptionedImages = [this] (AccessibilityObject& object) {
        if (!object.isFigureElement())
            return;

        Accessibility::enumerateDescendantsIncludingIgnored<AXCoreObject>(object, false, [this, protectedThis = Ref { *this }] (auto& descendant) {
            if (descendant.isImage())
                queueNodeUpdate(descendant.objectID(), { { AXProperty::AccessibilityText, AXProperty::Description } });
        });
    };
    updateFigureCaptionedImages(axObject);

    // When a row gains or loses cells, or a table changes rows in a row group, the column count of the table can change.
    bool updateTableAncestorColumns = axObject.isExposedTableRow() || isRowGroup(axObject.node());
    for (RefPtr ancestor = axObject.parentObject(); ancestor; ancestor = ancestor->parentObject()) {
        if (updateTableAncestorColumns && ancestor->isTable()) {
            // Only `updateChildren` if the table is unignored, because otherwise `updateChildren` will ascend and update the next highest unignored ancestor, which doesn't accomplish our goal of updating table columns.
            if (ancestor->isIgnored())
                break;
            // Use `NodeUpdateOptions::childrenUpdate()` rather than `updateNodeProperty` because `childrenUpdate()` will ensure the columns (which are children) will have associated isolated objects created.
            queueNodeUpdate(ancestor->objectID(), NodeUpdateOptions::childrenUpdate());
            break;
        }

        updateRelatedObjects(*ancestor);
        updateFigureCaptionedImages(*ancestor);
    }
}

void AXIsolatedTree::updateChildren(AccessibilityObject& axObject, ResolveNodeChanges resolveNodeChanges)
{
    AXTRACE("AXIsolatedTree::updateChildren"_s);
    AXLOG("For AXObject:");
    AXLOG(&axObject);
    assertIsMainThread();

    if (isUpdatingSubtree())
        return;

    if (m_nodeMap.isEmpty()) {
        AX_ASSERT_NOT_REACHED();
        return;
    }

    if (!axObject.document() || axObject.document()->renderTreeState() != Document::RenderTreeState::Built)
        return;

    // We're about to do a lot of work, so start the attribute cache.
    AXAttributeCacheScope enableCache(protect(axObject.axObjectCache()));

    // updateChildren may be called as the result of a children changed
    // notification for an axObject that has no associated isolated object.
    // An example of this is when an empty element such as a <canvas> or <div>
    // has added a new child. So find the closest ancestor of axObject that has
    // an associated isolated object and update its children.
    //
    // This behavior is important despite the isolated tree including ignored
    // objects (and thus every object being "in-tree"). Without it, if we build
    // the isolated tree from a main-thread tree that has only a scroll area and
    // web area, the incremental tree updates that follow may not actually ever
    // update the webarea's empty children, leaving the whole tree empty forever.
    RefPtr axAncestor = &axObject;
    while (axAncestor && !m_nodeMap.contains(axAncestor->objectID()))
        axAncestor = downcast<AccessibilityObject>(axAncestor->parentInCoreTree());

    if (!axAncestor || axAncestor->isDetached()) {
        // This update was triggered before the isolated tree has been repopulated.
        // Return here since there is nothing to update.
        AXLOG("Bailing because no ancestor could be found, or ancestor is detached");
        return;
    }

    // This must be a copy, not a reference via HashMap::find, because collectNodeChangesForSubtree
    // (called below) can insert into m_nodeMap, potentially triggering a rehash that would
    // invalidate any iterator or reference into the map.
    auto oldIDs = m_nodeMap.get(axAncestor->objectID());
    auto& oldChildrenIDs = oldIDs.childrenIDs;

    const auto& newChildren = axAncestor->children();
    auto newChildrenIDs = axIDs(newChildren);

    bool childrenChanged = oldChildrenIDs.size() != newChildrenIDs.size();
    for (size_t i = 0; i < newChildren.size(); ++i) {
        AX_ASSERT(newChildren[i]->objectID() == newChildrenIDs[i]);
        size_t index = oldChildrenIDs.find(newChildrenIDs[i]);
        if (index != notFound) {
            // Prevent deletion of this object below by removing it from oldChildrenIDs.
            oldChildrenIDs.removeAt(index);

            // Propagate any subtree updates downwards for this already-existing child.
            if (RefPtr liveChild = dynamicDowncast<AccessibilityObject>(newChildren[i].get()); liveChild && liveChild->hasDirtySubtree())
                queueNodeUpdate(liveChild->objectID(), NodeUpdateOptions::childrenUpdate());
        } else {
            // This is a new child, add it to the tree.
            childrenChanged = true;
            AXLOG(makeString("AXID "_s, axAncestor->objectID().loggingString(), " gaining new subtree, starting at ID "_s, newChildren[i]->objectID().loggingString(), ':'));
            AXLOG(newChildren[i]);
            collectNodeChangesForSubtree(protect(downcast<AccessibilityObject>(newChildren[i])));
        }
    }
    m_nodeMap.set(axAncestor->objectID(), ParentChildrenIDs { oldIDs.parentID, WTF::move(newChildrenIDs) });
    // Since axAncestor is definitively part of the AX tree by way of getting here, protect it from being
    // deleted in case it has been re-parented.
    m_protectedFromDeletionIDs.add(axAncestor->objectID());

    // What is left in oldChildrenIDs are the IDs that are no longer children of axAncestor.
    // Thus, remove them from m_nodeMap and queue them to be removed from the tree.
    for (auto& axID : borrow(oldChildrenIDs))
        removeSubtreeFromNodeMap(axID, axAncestor->objectID());

    auto unconditionallyUpdate = [] (AccessibilityRole role) {
        // These are the roles that should be updated even if AX children don't change. This is necessary because
        // these roles are not allowed to have children according to accessibility semantics, but can have render
        // tree or DOM children, changes of which affect many properties (e.g. anything downstream of textUnderElement).
        // Note this is a subset of the roles in AccessibilityObject::canHaveChildren, deliberately only those that
        // could reasonably have meaningful-to-accessibility DOM / render tree children.
        switch (role) {
        case AccessibilityRole::Button:
        case AccessibilityRole::PopUpButton:
        case AccessibilityRole::Tab:
        case AccessibilityRole::ToggleButton:
        case AccessibilityRole::ListBoxOption:
        case AccessibilityRole::ProgressIndicator:
        case AccessibilityRole::Switch:
        case AccessibilityRole::MenuItemCheckbox:
        case AccessibilityRole::MenuItemRadio:
        case AccessibilityRole::Meter:
            return true;
        default:
            return false;
        }
    };

    // Also queue updates to the target node itself and any properties that depend on children().
    if (childrenChanged || unconditionallyUpdate(axAncestor->role())) {
        queueNodeUpdate(axAncestor->objectID(), NodeUpdateOptions::nodeUpdate());
        updateDependentProperties(*axAncestor);
    }

    AXID parentID = axAncestor->objectID();
    for (AXID childID : oldChildrenIDs)
        m_subtreesToRemove.append({ childID, parentID, nextChangeSequence() });
    if (resolveNodeChanges == ResolveNodeChanges::Yes)
        queueRemovalsAndUnresolvedChanges();
}

void AXIsolatedTree::updateChildrenForObjects(const OrderedHashSet<Ref<AccessibilityObject>>& axObjects)
{
    AXTRACE("AXIsolatedTree::updateChildrenForObjects"_s);

    if (isUpdatingSubtree())
        return;

    AXAttributeCacheScope enableCache(protect(axObjectCache()));
    for (auto& axObject : axObjects)
        queueNodeUpdate(axObject->objectID(), NodeUpdateOptions::childrenUpdate());

    queueRemovalsAndUnresolvedChanges();
}

void AXIsolatedTree::setPageActivityState(OptionSet<ActivityState> state)
{
    AX_ASSERT(isMainThread());

    Locker locker { s_storeLock };
    m_pageActivityState = state;
}

OptionSet<ActivityState> AXIsolatedTree::pageActivityState() const
{
    Locker locker { s_storeLock };
    return m_pageActivityState;
}

template<typename U>
static Vector<Ref<AXCoreObject>> objectsForIDsImpl(const AXIsolatedTree& tree, const U& axIDs)
{
    AX_ASSERT(!isMainThread());

    Vector<Ref<AXCoreObject>> result(ReserveCapacityTag { }, axIDs.size());
    for (AXID axID : axIDs) {
        if (RefPtr object = tree.objectForID(axID))
            result.append(object.releaseNonNull());
    }
    result.shrinkToFit();
    return result;
}

Vector<Ref<AXCoreObject>> AXIsolatedTree::objectsForIDs(const Vector<AXID>& axIDs)
{
    return objectsForIDsImpl(*this, axIDs);
}

Vector<Ref<AXCoreObject>> AXIsolatedTree::objectsForIDs(const OrderedHashSet<AXID>& axIDs)
{
    return objectsForIDsImpl(*this, axIDs);
}

AXCoreObject::AccessibilityChildrenVector AXIsolatedTree::sortedLiveRegions()
{
    AX_ASSERT(!isMainThread());
    return objectsForIDs(m_sortedLiveRegionIDs);
}

AXCoreObject::AccessibilityChildrenVector AXIsolatedTree::sortedNonRootWebAreas()
{
    AX_ASSERT(!isMainThread());
    return objectsForIDs(m_sortedNonRootWebAreaIDs);
}

void AXIsolatedTree::setInitialSortedLiveRegions(Vector<AXID> liveRegionIDs)
{
    AX_ASSERT(isMainThread());

    m_sortedLiveRegionIDs = WTF::move(liveRegionIDs);
}

void AXIsolatedTree::setInitialSortedNonRootWebAreas(Vector<AXID> webAreaIDs)
{
    AX_ASSERT(isMainThread());

    m_sortedNonRootWebAreaIDs = WTF::move(webAreaIDs);
}

std::optional<AXID> AXIsolatedTree::focusedNodeID()
{
    AX_ASSERT(!isMainThread());
    // Apply pending changes in case focus has changed and hasn't been updated.
    // Use applyPendingChangesUnlessQueuedForDestruction() because this method may be called
    // while s_storeLock is held (e.g., from findAXTree() callback). If we used applyPendingChanges()
    // on a tree queued for destruction, it would try to call AXTreeStore::remove() which requires
    // s_storeLock, causing a deadlock.
    applyPendingChangesUnlessQueuedForDestruction();
    return m_focusedNodeID;
}

RefPtr<AXIsolatedObject> AXIsolatedTree::focusedNode()
{
    AXTRACE("AXIsolatedTree::focusedNode"_s);
    AX_ASSERT(!isMainThread());
    AXLOG("focused node:");
    AXLOG(objectForID(focusedNodeID()));
    return objectForID(focusedNodeID());
}

bool AXIsolatedTree::unsafeHasObjectForID(AXID axID) const
{
    // "Unsafe" because we don't assert you're on the right thread (the accessibility thread).
    // This intended for debugging purposes only, and will crash on non-Apple internal builds.
    // Some tree-dump style methods operate on the main-thread, thus this method existing.
    //
    // If you have a local build of WebKit on a non-Apple internal build wish to debug using
    // this method, change the assert at your own risk.
    //
    // This should never be called from a non-debugging context, without exception.
    RELEASE_ASSERT(!isMainThread() || AXObjectCache::isAppleInternalInstall());

    return m_readerThreadNodeMap.contains(axID);
}

std::optional<AXID> AXIsolatedTree::pendingRootNodeID()
{
    // The root the main thread has published or is about to publish, regardless of which buffer
    // currently holds it. This should only be used on the main-thread.
    assertIsMainThread();

    if (m_workingChanges.rootNodeID)
        return m_workingChanges.rootNodeID;
    Locker locker { m_changeLogLock };
    return m_committedChanges.rootNodeID;
}

RefPtr<AXIsolatedObject> AXIsolatedTree::rootWebArea()
{
    AXTRACE("AXIsolatedTree::rootWebArea"_s);
    AX_ASSERT(!isMainThread());

    RefPtr root = rootNode();
    return root ? Accessibility::findUnignoredChild(*root, [] (auto& object) {
        return object->isWebArea();
    }) : nullptr;
}

void AXIsolatedTree::setPendingRootNodeID(AXID axID)
{
    AXTRACE("AXIsolatedTree::setPendingRootNodeID"_s);
    assertIsMainThread();

    markDirtyAndGetWorkingChanges().rootNodeID = axID;
}

void AXIsolatedTree::setFocusedNodeID(std::optional<AXID> axID)
{
    AXTRACE("AXIsolatedTree::setFocusedNodeID"_s);
    AXLOG(makeString("axID "_s, axID ? axID->loggingString() : ""_str));
    assertIsMainThread();

    markDirtyAndGetWorkingChanges().focusedNodeID = Markable<AXID> { axID };
}

void AXIsolatedTree::updateRelations(HashMap<AXID, AXRelations>&& relations)
{
    AXTRACE("AXIsolatedTree::updateRelations"_s);
    assertIsMainThread();

    m_relationsNeedUpdate = false;
    markDirtyAndGetWorkingChanges().relations = WTF::move(relations);
}

AXTextMarkerRange AXIsolatedTree::selectedTextMarkerRange()
{
    if (m_selectionInGeneratedContent && m_selectionInGeneratedContent->second == m_selectedTextMarkerRange)
        return m_selectionInGeneratedContent->first;
    return m_selectedTextMarkerRange;
}

void AXIsolatedTree::setSelectedTextMarkerRange(AXTextMarkerRange&& range)
{
    AXTRACE("AXIsolatedTree::setSelectedTextMarkerRange"_s);
    assertIsMainThread();

    markDirtyAndGetWorkingChanges().selectedTextMarkerRange = WTF::move(range);
}

void AXIsolatedTree::setSelectedTextMarkerRangeInGeneratedContent(AXTextMarkerRange&& requestedRange, AXTextMarkerRange&& domSelection)
{
    assertIsMainThread();

    markDirtyAndGetWorkingChanges().selectionInGeneratedContent = { { WTF::move(requestedRange), WTF::move(domSelection) } };
}

#if ENABLE(ACCESSIBILITY_LOCAL_FRAME)
void AXIsolatedTree::setFrameGeometry(AXFrameGeometry&& geometry, IntPoint viewOriginScrollPosition)
{
    assertIsMainThread();
    auto& pending = markDirtyAndGetWorkingChanges();
    pending.frameGeometry = WTF::move(geometry);
    pending.frameViewOriginScrollPosition = viewOriginScrollPosition;
}

void AXIsolatedTree::updateFrameGeometryAndScrollPositionIfNeeded(AXObjectCache& cache)
{
    if (std::optional geometry = cache.getAndUpdateFrameGeometry()) {
        IntPoint viewOriginScrollPosition;
        if (CheckedPtr view = protect(cache.document())->view())
            viewOriginScrollPosition = IntPoint(view->documentScrollPositionRelativeToViewOrigin());
        setFrameGeometry(AXFrameGeometry { *geometry }, viewOriginScrollPosition);
    }
}
#endif

void AXIsolatedTree::updateLoadingProgress(double newProgressValue)
{
    AXTRACE("AXIsolatedTree::updateLoadingProgress"_s);
    AXLOG(makeString("Updating loading progress to "_s, newProgressValue, " for treeID "_s, treeID().loggingString()));
    AX_ASSERT(isMainThread());

    m_loadingProgress = newProgressValue;
}

#if ENABLE(WRITING_TOOLS)
void AXIsolatedTree::setWritingToolsAvailable(bool isAvailable)
{
    AXTRACE("AXIsolatedTree::setWritingToolsAvailable"_s);
    AX_ASSERT(isMainThread());

    m_writingToolsAvailable = isAvailable;
}
#endif // ENABLE(WRITING_TOOLS)

void AXIsolatedTree::updateFrame(AXID axID, IntRect&& newFrame)
{
    AXTRACE("AXIsolatedTree::updateFrame"_s);
    assertIsMainThread();

    if (isUpdatingSubtree())
        return;

    AXPropertyVector properties;
    properties.append({ AXProperty::RelativeFrame, WTF::move(newFrame) });
    // We can clear the initially-cached rough frame, since the object's frame has been cached.
    properties.append({ AXProperty::InitialRelativeFrame, FloatRect() });
    markDirtyAndGetWorkingChanges().propertyChanges.append({ axID, WTF::move(properties) });
}

void AXIsolatedTree::updateRootScreenRelativePosition()
{
    AXTRACE("AXIsolatedTree::updateRootScreenRelativePosition"_s);
    AX_ASSERT(isMainThread());

    CheckedPtr cache = m_axObjectCache;
    if (RefPtr axRoot = cache && cache->document() ? dynamicDowncast<AccessibilityScrollView>(cache->getOrCreate(protect(protect(cache->document())->view()))) : nullptr) {
        queueNodeUpdate(axRoot->objectID(), { AXProperty::ScreenRelativePosition });

#if ENABLE(ACCESSIBILITY_LOCAL_FRAME)
        // Sync current cache value to isolated tree and fire async request to keep it up-to-date.
        updateFrameGeometryAndScrollPositionIfNeeded(*cache);
#endif
    }
}

void AXIsolatedTree::removeNode(AXID axID, std::optional<AXID> parentID)
{
    AXTRACE("AXIsolatedTree::removeNode"_s);
    AXLOG(makeString("objectID "_s, axID.loggingString()));
    assertIsMainThread();

    m_unresolvedPendingAppends.remove(axID);
    removeSubtreeFromNodeMap(axID, parentID);
    queueRemovals({ { axID, parentID, nextChangeSequence() } });
}

void AXIsolatedTree::removeSubtreeFromNodeMap(std::optional<AXID> objectID, std::optional<AXID> axParentID)
{
    AXTRACE("AXIsolatedTree::removeSubtreeFromNodeMap"_s);
    AXLOG(makeString("Removing subtree for objectID "_s,  objectID ? objectID->loggingString() : ""_str));
    assertIsMainThread();

    if (!objectID)
        return;

    if (m_unconnectedNodes.remove(*objectID))
        return;

    if (!m_nodeMap.contains(*objectID)) {
        AXLOG(makeString("Tried to remove AXID "_s, objectID->loggingString(), " that is no longer in m_nodeMap."_s));
        return;
    }

    Markable<AXID> actualParentID = m_nodeMap.get(*objectID).parentID;
    // If the axParentID and actualParentID differ in whether they are null, or if the values differ, break early.
    // If both are null, we are likely at the parent.
    if (static_cast<bool>(axParentID) != static_cast<bool>(actualParentID) || axParentID != actualParentID) {
        AXLOG(makeString("Tried to remove object ID "_s, objectID->loggingString(), " from a different parent "_s, axParentID ? axParentID->loggingString() : ""_str, ", actual parent "_s, actualParentID ? actualParentID->loggingString() : ""_str, ", bailing out."_s));
        return;
    }

    Vector<std::optional<AXID>> removals = { *objectID };
    while (removals.size()) {
        auto axID = removals.takeLast();
        if (!axID || m_unresolvedPendingAppends.contains(*axID) || m_protectedFromDeletionIDs.contains(*axID))
            continue;

        if (auto parentChildrenIDs = m_nodeMap.takeOptional(*axID))
            removals.appendVector(parentChildrenIDs->childrenIDs);
    }
}

std::optional<OrderedHashSet<AXID>> AXIsolatedTree::relatedObjectIDsFor(const AXIsolatedObject& object, AXRelation relation)
{
    AX_ASSERT(!isMainThread());

    Borrow relations { m_relations };
    auto relationsIterator = relations->find(object.objectID());
    if (relationsIterator == relations->end())
        return std::nullopt;

    return relationsIterator->value.getOptional(static_cast<uint8_t>(relation));
}

void AXIsolatedTree::applyPendingChanges()
{
    AX_ASSERT(!isMainThread());

    if (!hasPendingChanges())
        return;

    PendingChanges committedChanges;
    {
        Locker locker { m_changeLogLock };
        // Release the lock before applying committedChanges locally, since
        // doing so can take time, and we don't want to block the main-thread
        // unnecessarily.
        committedChanges = takeCommittedChangesLocked();
    }
    applyCommittedChanges(WTF::move(committedChanges));
}

void AXIsolatedTree::applyPendingChangesUnlessQueuedForDestruction()
{
    AX_ASSERT(!isMainThread());

    if (!hasPendingChanges())
        return;

    PendingChanges committedChanges;
    {
        Locker locker { m_changeLogLock };
        if (m_queuedForDestruction) [[unlikely]]
            return;
        committedChanges = takeCommittedChangesLocked();
    }
    applyCommittedChanges(WTF::move(committedChanges));
}

DidTearDown AXIsolatedTree::applyPendingChangesOrTearDown()
{
    AX_ASSERT(!isMainThread());

    PendingChanges committedChanges;
    {
        Locker locker { m_changeLogLock };

        // Check for destruction before consulting m_hasPendingChanges. Any other thread can consume
        // that flag via applyPendingChanges() between queueForDestruction() and this sweep, and if it
        // does, the tree would never be torn down: the sweep clears s_anyTreeNeedsTearDown afterwards,
        // so the teardown signal is lost for good and the stale tree keeps serving clients forever.
        if (m_queuedForDestruction) [[unlikely]] {
            clearTreeContentsLocked();
            return DidTearDown::Yes;
        }

        if (!hasPendingChanges())
            return DidTearDown::No;

        committedChanges = takeCommittedChangesLocked();
    }
    applyCommittedChanges(WTF::move(committedChanges));
    return DidTearDown::No;
}

void AXIsolatedTree::clearTreeContentsLocked()
{
    AXTRACE("AXIsolatedTree::clearTreeContentsLocked"_s);
    AX_ASSERT(!isMainThread());
    AX_ASSERT(m_changeLogLock.isLocked());

    for (Ref object : borrow(m_readerThreadNodeMap).values())
        object->detach(AccessibilityDetachmentType::CacheDestroyed);

    // Because each AXIsolatedObject holds a RefPtr to this tree, clear out any member variable
    // that holds an AXIsolatedObject so the ref-cycle is broken and this tree can be destroyed.
    //
    // m_workingChanges.appends holds tree-referencing NodeChanges too, but deliberately isn't
    // cleared here, since that can only used on the main-thread.
    m_readerThreadNodeMap.clear();
    m_committedChanges.appends.clear();
    // We don't need to bother clearing out any other non-cycle-causing member variables as they
    // will be cleaned up automatically when the tree is destroyed.
}

// When a node is queued for both subtree removal and appending in the same batch (e.g. when an
// in-process FrameHost is replaced with an out-of-process one due to site isolation), the old
// subtree snapshot and the new one can both end up in m_committedChanges.appends. The removal root
// may not yet be in the node map, so deleteSubtree won't encounter it, and removeStaleAppends is what
// keeps the stale snapshot from being applied.
//
// More generally, a committed batch carries appends and subtree removals in two separate vectors,
// and the same AXID can legitimately appear in both. Two independent guards keep that from
// corrupting the tree, and it's worth being precise about which does what, because they serve
// different purposes.
//
//   m_protectedFromDeletionIDs  "don't destroy a live object"
//   removeStaleAppends          "don't resurrect a dead one"
//
// They also run at different times. applyCommittedChanges applies removals first, destroying
// objects as it goes, and only then calls removeStaleAppends to filter the appends. So by the
// time we get here, destruction has already happened (unless m_protectedFromDeletionIDs saved the object).
//
// These variables are relevant in several scenarios.
//
// Scenario 1: A reparent that queues no append at all. #child is moved under a new parent by
// aria-owns, which changes its accessibility parent without touching the render tree:
//
//     <div id="oldParent"><span id="child"></span></div>
//     <div id="newParent"></div>
//     newParent.setAttribute("aria-owns", "child");
//
// #child's isolated object already exists, so collectNodeChangesForSubtree takes its
// "already in the isolated tree" branch and deliberately does not build a NodeChange (because it's
// expensive). It protects the ID and queues a parent update instead. Meanwhile updateChildren
// for #oldParent queues a removal of #child. The batch therefore holds a removal for #child and
// no append for it. Without m_protectedFromDeletionIDs, deleteSubtree destroys a live object
// that #newParent's childrenUpdates still points at.
//
// Scenario 2: A genuine deletion with a leftover append. A new child is added and its whole
// subtree is then torn down in the same tree-update cycle:
//
//     oldParent.appendChild(newSpan);   // queues an append of newSpan under oldParent
//     oldParent.remove();               // queues the removal
//
// newSpan has never been applied, so it isn't in m_readerThreadNodeMap and deleteSubtree never
// encounters it. There is nothing to protect and nothing to destroy. Only removeStaleAppends
// helps, as without it we materialize an object whose parent no longer exists, and which holds a
// Ref to this tree. The FrameHost replacement described at the top of this comment is an instance
// of this shape -- a removal root that was never applied, and so is absent from the node map.
//
// Scenario 3: The same parent, removed and then re-added. Committed changes accumulate until the
// AX thread applies them, so decisions from two main-thread cycles can share one batch.
//
//     owner.setAttribute("aria-owns", "child");  // cycle 1: remove child from parent,
//                                                //          append child under owner
//     owner.remove();                            // cycle 2: append child under parent again
//
// The last append and the removal both name the original parent, so comparing parents alone
// calls the newer append stale and drops it, and the object disappears while its parent's
// childrenUpdates still lists it as a child. The sequence IDs ensure correctness in this case,
// leaning on the append having been decided after the removal and thus having a larger ID.
//
// Finally, it's worth explaining why we still compare parents even though we have sequence IDs.
// A reparent inside a single cycle queues the removal from updateChildren(oldParent) and the
// append from updateChildren(newParent). Which of those happens first (and thus has a smaller
// sequence ID) depends solely on the order m_needsUpdateChildren is iterated, so if the new
// parent is visited first, the append is older than the removal and would be discarded.
//
// Comparing parents says these two decisions concern different parents and cannot invalidate each
// other, making the outcome iteration-order independent.
//
// For each unique appended ID, this function walks up its parent chain looking for a removal
// that invalidates it. Results are memoized so each node is visited at most once across all
// walks, giving O(n) total work.
void AXIsolatedTree::removeStaleAppends(const Vector<NodeAndParentID>& removals, Vector<NodeChange>& pendingAppends)
{
    // Build maps from removed AXID to the parent it was removed from and when, for
    // O(1) lookups during the ancestor walk. Kept as two maps rather than one keyed on
    // NodeAndParentID because AXID isn't default-constructible, so it can't be a HashMap value.
    HashMap<AXID, Markable<AXID>> removedNodeToParentMap;
    HashMap<AXID, uint64_t> removedSequences;
    for (const auto& removal : borrow(removals)) {
        removedNodeToParentMap.set(removal.nodeID, removal.parentID);
        removedSequences.set(removal.nodeID, removal.sequence);
    }

    // Build maps from appended AXID to its final parentID and sequence (last entry wins,
    // since later appends override earlier ones in the append loop).
    HashMap<AXID, Markable<AXID>> appendedParentIDs;
    HashMap<AXID, uint64_t> appendedSequences;
    for (const auto& item : borrow(pendingAppends)) {
        appendedParentIDs.set(item.data.axID, item.data.parentID);
        appendedSequences.set(item.data.axID, item.sequence);
    }

    // For each unique appended ID, walk up the parent chain looking for a removal that
    // invalidates it. The memoized value is the sequence of the nearest such removal, or
    // nullopt when there is none, so it doesn't depend on which descendant started the walk.
    HashMap<AXID, std::optional<uint64_t>> invalidatingRemovalSequence;
    HashSet<AXID> idsToRemove;

    for (const auto& appendedID : borrow(appendedParentIDs).keys()) {
        Vector<AXID> unresolvedAncestors;
        AXID currentID = appendedID;
        bool resolved = false;
        std::optional<uint64_t> invalidatingSequence;

        while (!resolved) {
            if (auto cachedSequence = invalidatingRemovalSequence.getOptional(currentID)) {
                invalidatingSequence = *cachedSequence;
                break;
            }

            unresolvedAncestors.append(currentID);

            // Check if this node was removed. A removal doesn't invalidate the append when the
            // parents are known and differ, since that's a reparent rather than a deletion.
            // Otherwise it invalidates any append decided before it.
            if (auto removedEntry = removedNodeToParentMap.getOptional(currentID)) {
                Markable<AXID> appendedParentID = appendedParentIDs.get(currentID);
                Markable<AXID> removedParentID = *removedEntry;
                bool isReparent = appendedParentID && removedParentID && *appendedParentID != *removedParentID;
                if (!isReparent)
                    invalidatingSequence = removedSequences.get(currentID);
                resolved = true;
                break;
            }

            // Find this node's parent, first in pending appends, then in
            // the existing tree.
            if (auto appendedParentID = appendedParentIDs.get(currentID)) {
                currentID = *appendedParentID;
                continue;
            }

            if (auto* existingObject = objectForID(currentID)) {
                if (auto existingParentID = existingObject->parent()) {
                    currentID = *existingParentID;
                    continue;
                }
            }

            // Reached a root or dead end — no removed ancestor.
            resolved = true;
        }

        for (const auto& axID : borrow(unresolvedAncestors))
            invalidatingRemovalSequence.set(axID, invalidatingSequence);

        // The append only survives if it was decided after the removal that would invalidate it.
        // A same-parent remove-then-re-add lands here with a newer append and must be kept, or the
        // object is deleted while its parent's childrenUpdates still lists it as a child.
        if (invalidatingSequence && appendedSequences.get(appendedID) < *invalidatingSequence)
            idsToRemove.add(appendedID);
    }

    if (!idsToRemove.isEmpty()) {
        pendingAppends.removeAllMatching([&](const NodeChange& change) {
            return idsToRemove.contains(change.data.axID);
        });
    }
}

void AXIsolatedTree::deleteSubtree(Ref<AXCoreObject>&& coreObjectToDeleteMoveIn, const HashSet<AXID>& protectedFromDeletionIDs)
{
    const Ref objectToDelete = downcast<AXIsolatedObject>(WTF::move(coreObjectToDeleteMoveIn));
    while (objectToDelete->m_children.size()) {
        Ref child = objectToDelete->m_children.takeLast();
        if (!protectedFromDeletionIDs.contains(child->objectID()))
            deleteSubtree(WTF::move(child), protectedFromDeletionIDs);
    }

    // There's no need to call the more comprehensive AXCoreObject::detach here since
    // we're deleting the entire subtree of this object and thus don't need to `detachRemoteParts`.
    objectToDelete->detachWrapper(AccessibilityDetachmentType::ElementDestroyed);

    AXID deleteAXID = objectToDelete->objectID();
    m_readerThreadNodeMap.remove(deleteAXID);

    for (const AXID& childID : objectToDelete->m_unresolvedChildrenIDs) {
        // Ideally, assuming m_children has been initialized, there would be no unresolved children IDs.
        // But sometimes when initializing m_children, AXIsolatedTree::objectForID fails for an unknown
        // reason, and thus we are left with an entry in m_unresolvedChildrenIDs. See the ASSERT in
        // AXIsolatedObject::children. In case any of our unresolved IDs got populated with an object
        // later somehow, try to clean them up.
        if (!protectedFromDeletionIDs.contains(childID)) {
            if (RefPtr child = m_readerThreadNodeMap.take(childID))
                deleteSubtree(child.releaseNonNull(), protectedFromDeletionIDs);
        }
    }
}

void AXIsolatedTree::PendingChanges::merge(PendingChanges&& source)
{
    // Vector concatenation: order matters for removeStaleAppends, and for the
    // last-write-wins semantics that propertyChanges and childrenUpdates rely on
    // when applyCommittedChanges replays them. When the destination is empty (the
    // common case immediately after the AX thread takes a snapshot), move the
    // source vector into place instead of allocating + copying.
    auto mergeVector = [](auto& destinationVector, auto&& sourceVector) {
        if (destinationVector.isEmpty())
            destinationVector = WTF::move(sourceVector);
        else
            destinationVector.appendVector(WTF::move(sourceVector));
    };

    // An append in the source carries a fresh IsIgnored, so an earlier IsIgnored update that has not been applied yet would clobber it,
    // as appends are applied before property changes.
    if (!propertyChanges.isEmpty() && !source.appends.isEmpty()) {
        HashSet<AXID> appendedIDs;
        for (const auto& append : borrow(source.appends))
            appendedIDs.add(append.data.axID);
        for (auto& change : borrow(propertyChanges)) {
            if (appendedIDs.contains(change.axID)) {
                change.properties.removeAllMatching([](const auto& property) {
                    return property.first == AXProperty::IsIgnored;
                });
            }
        }
        propertyChanges.removeAllMatching([](const auto& change) {
            return change.properties.isEmpty();
        });
    }

    mergeVector(appends, WTF::move(source.appends));
    mergeVector(subtreeRemovals, WTF::move(source.subtreeRemovals));
    mergeVector(propertyChanges, WTF::move(source.propertyChanges));
    mergeVector(childrenUpdates, WTF::move(source.childrenUpdates));
#if ASSERT_ENABLED
    mergeVector(unconnectedNodeIDs, WTF::move(source.unconnectedNodeIDs));
#endif

    // Set/map union: idempotent for protectedFromDeletionIDs; overwrite-by-key for parentUpdates.
    // As an optimization, when the destination is empty, move-assign instead of element-by-element merge.
    if (protectedFromDeletionIDs.isEmpty())
        protectedFromDeletionIDs = WTF::move(source.protectedFromDeletionIDs);
    else
        protectedFromDeletionIDs.addAll(source.protectedFromDeletionIDs);

    if (parentUpdates.isEmpty())
        parentUpdates = WTF::move(source.parentUpdates);
    else {
        for (auto& parentUpdate : borrow(source.parentUpdates))
            parentUpdates.set(parentUpdate.key, parentUpdate.value);
    }

    // Last-write-wins: only overwrite if source wrote a value this cycle. Otherwise the
    // destination's existing value (which may be persistent state preserved across cycles,
    // e.g. focusedNodeID and rootNodeID) is left untouched. Works for Markable and
    // std::optional alike, since both are falsy when unset.
    auto mergeIfSet = [](auto& destination, auto&& sourceValue) {
        if (sourceValue)
            destination = WTF::move(sourceValue);
    };
    mergeIfSet(focusedNodeID, WTF::move(source.focusedNodeID));
    mergeIfSet(rootNodeID, WTF::move(source.rootNodeID));
    mergeIfSet(selectedTextMarkerRange, WTF::move(source.selectedTextMarkerRange));
    mergeIfSet(selectionInGeneratedContent, WTF::move(source.selectionInGeneratedContent));
    mergeIfSet(sortedLiveRegionIDs, WTF::move(source.sortedLiveRegionIDs));
    mergeIfSet(sortedNonRootWebAreaIDs, WTF::move(source.sortedNonRootWebAreaIDs));
    mergeIfSet(mostRecentlyPaintedText, WTF::move(source.mostRecentlyPaintedText));
    mergeIfSet(relations, WTF::move(source.relations));
#if ENABLE(ACCESSIBILITY_LOCAL_FRAME)
    mergeIfSet(frameGeometry, WTF::move(source.frameGeometry));
    mergeIfSet(frameViewOriginScrollPosition, WTF::move(source.frameViewOriginScrollPosition));
#endif
}

void AXIsolatedTree::scheduleQueuedNodeUpdateProcessing()
{
    assertIsMainThread();

    m_hasQueuedNodeUpdates = true;
    if (CheckedPtr cache = axObjectCache())
        cache->startUpdateTreeSnapshotTimer();
}

void AXIsolatedTree::commitWorkingChangesLocked()
{
    assertIsMainThread();
    AX_ASSERT(m_changeLogLock.isLocked());

    m_committedChanges.merge(std::exchange(m_workingChanges, { }));
    m_workingChangesDirty = false;
    // m_hasPendingChanges is only ever written under the lock, from either thread, so that its
    // state is exactly paired with the merge into / take from m_committedChanges. This isn't
    // about memory ordering (the atomic covers that), it's mutual exclusion against
    // takeCommittedChangesLocked. Writing it outside the lock would let the AX thread observe
    // hasPendingChanges() == false while m_committedChanges actually holds committed changes,
    // leaving them unapplied until the next commit.
    m_hasPendingChanges.store(true);
}

AXIsolatedTree::ShouldEagerlyApply AXIsolatedTree::commitWorkingChanges()
{
    assertIsMainThread();

    // Check before taking the lock, so a clean buffer costs nothing.
    if (!m_workingChangesDirty)
        return ShouldEagerlyApply::No;

    Locker locker { m_changeLogLock };
    commitWorkingChangesLocked();
#if ENABLE(ACCESSIBILITY_THREAD_DISPATCHING)
    // Claim the eager-apply dispatch if the AX thread isn't already applying, or queued to
    // apply, the committed changes. Claimed here rather than in commitWorkingChangesLocked()
    // because only callers that go on to dispatch should take the claim.
    if (std::exchange(m_appliedOrApplyingCommittedChanges, false))
        return ShouldEagerlyApply::Yes;
#endif
    return ShouldEagerlyApply::No;
}

void AXIsolatedTree::dispatchEagerApplyIfNeeded(ShouldEagerlyApply shouldEagerlyApply)
{
    AX_ASSERT(isMainThread());

#if ENABLE(ACCESSIBILITY_THREAD_DISPATCHING)
    if (shouldEagerlyApply == ShouldEagerlyApply::No)
        return;

    std::ignore = callOnAXThread([protectedThis = Ref { *this }] {
        protectedThis->applyPendingChanges();
    });
#else
    UNUSED_PARAM(shouldEagerlyApply);
#endif
}

AXIsolatedTree::PendingChanges AXIsolatedTree::takeCommittedChangesLocked()
{
    AX_ASSERT(m_changeLogLock.isLocked());

    auto committedChanges = std::exchange(m_committedChanges, { });

    // focusedNodeID and rootNodeID represent persistent state (not a queue), so preserve them
    // across cycles. Otherwise they get reset to empty and incorrectly clear the focused / root
    // node on the next apply cycle. Re-sending the root every cycle also lets the accessibility
    // thread re-affirm (and, if it ever drifted, repair) the root on every apply.
    m_committedChanges.focusedNodeID = committedChanges.focusedNodeID;
    m_committedChanges.rootNodeID = committedChanges.rootNodeID;

    m_hasPendingChanges.store(false);
#if ENABLE(ACCESSIBILITY_THREAD_DISPATCHING)
    m_appliedOrApplyingCommittedChanges = true;
#endif
    return committedChanges;
}

void AXIsolatedTree::applyCommittedChanges(PendingChanges&& committedChanges)
{
    AXTRACE("AXIsolatedTree::applyCommittedChanges"_s);
    AX_ASSERT(!isMainThread());

    if (AXObjectCache::isAppleInternalInstall()) [[unlikely]]
        WTFBeginSignpostAlways(this, AccessibilityIsolatedTreeApplyCommittedChanges, "tree ID: %" PRIVATE_LOG_STRING "", makeUTF8CString(treeID().loggingString()));

    // Any structural change can affect some ancestor's stitchedUnignoredChildren result.
    // Property changes that could affect the unignored-children result (IsIgnored, StitchGroups, etc.)
    // are detected and cleared later, fused into the property-apply loop.
    const bool hasTreeStructureChange = !committedChanges.appends.isEmpty()
        || !committedChanges.subtreeRemovals.isEmpty()
        || !committedChanges.childrenUpdates.isEmpty()
        || !committedChanges.parentUpdates.isEmpty();
    if (hasTreeStructureChange)
        m_cachedUnignoredChildren.clear();

#if ASSERT_ENABLED
    m_readerThreadUnconnectedNodes.addAll(committedChanges.unconnectedNodeIDs);
#endif

    if (committedChanges.focusedNodeID && *committedChanges.focusedNodeID != m_focusedNodeID) {
        AXLOG(makeString("focusedNodeID "_s, m_focusedNodeID ? m_focusedNodeID->loggingString() : ""_str, " pendingFocusedNodeID "_s, *committedChanges.focusedNodeID ? (*committedChanges.focusedNodeID)->loggingString() : ""_str));
        m_focusedNodeID = *committedChanges.focusedNodeID;
    }

    // Capture the IDs pending subtree removal before processing, so we can
    // use them to filter stale nodes from committedChanges.appends afterwards.
    // This is necessary because a pending removal root may not yet be in the
    // node map (e.g. when an in-process FrameHost is replaced with an
    // out-of-process one during site isolation), so deleteSubtree won't
    // encounter it.
    for (const auto& removal : borrow(committedChanges.subtreeRemovals)) {
        if (committedChanges.protectedFromDeletionIDs.contains(removal.nodeID))
            continue;

        if (RefPtr object = m_readerThreadNodeMap.take(removal.nodeID))
            deleteSubtree(object.releaseNonNull(), committedChanges.protectedFromDeletionIDs);
    }

    if (!committedChanges.subtreeRemovals.isEmpty())
        removeStaleAppends(committedChanges.subtreeRemovals, committedChanges.appends);

    for (auto& item : borrow(committedChanges.appends)) {
        auto axID = item.data.axID;
        AXLOG(makeString("appending axID "_s, axID.loggingString()));

        auto& wrapper = item.wrapper;
        if (!wrapper)
            continue;

        bool isNewEntry = false;
        Ref object = m_readerThreadNodeMap.ensure(axID, [&] {
            isNewEntry = true;
            return AXIsolatedObject::create(WTF::move(item.data));
        }).iterator->value;

        if (!isNewEntry)
            object->updateFromData(WTF::move(item.data));

        // If the new object hasn't been attached to a wrapper yet, or if it was detached from
        // the wrapper when processing removals above, we must attach / re-attach it.
        if (object->isDetached())
            object->attachPlatformWrapper(wrapper.get());

        // The object must have a wrapper by this point.
        // Can hit this on many tests with ITM + ENABLE_ACCESSIBILITY_LOCAL_FRAME (e.g. accessibility/deleting-iframe-destroys-axcache.html).
        AX_BROKEN_ASSERT(object->wrapper());
        // The reference count of the just added IsolatedObject must be 2
        // because it is referenced by m_readerThreadNodeMap and committedChanges.appends.
        // When committedChanges goes out of scope, the object will be held only by m_readerThreadNodeMap. The exception is the root node whose reference count is 3.
    }

    for (const auto& parentUpdate : committedChanges.parentUpdates) {
        if (auto* object = objectForID(parentUpdate.key))
            object->setParent(parentUpdate.value);
    }

    for (auto& update : borrow(committedChanges.childrenUpdates)) {
        AXLOG(makeString("updating children for axID "_s, update.first.loggingString()));
        if (RefPtr object = objectForID(update.first))
            object->setChildrenIDs(WTF::move(update.second));
    }

    bool hasUnignoredChildrenAffectingPropertyChange = false;
    for (auto& change : borrow(committedChanges.propertyChanges)) {
        if (RefPtr object = objectForID(change.axID)) {
            for (auto& property : borrow(change.properties)) {
                if (!hasTreeStructureChange && !hasUnignoredChildrenAffectingPropertyChange) {
                    switch (property.first) {
                    case AXProperty::IsIgnored:
                    case AXProperty::IsExposableTable:
                    case AXProperty::StitchGroups:
                        hasUnignoredChildrenAffectingPropertyChange = true;
                        break;
                    default:
                        break;
                    }
                }
                object->setProperty(property.first, WTF::move(property.second));
            }
            object->shrinkPropertiesAfterUpdates();
        }
    }

    if (hasUnignoredChildrenAffectingPropertyChange && !hasTreeStructureChange) {
        // Something has changed that could affect any object's computed unignored children,
        // so clear the cache.
        m_cachedUnignoredChildren.clear();
    }

    if (committedChanges.sortedLiveRegionIDs)
        m_sortedLiveRegionIDs = WTF::move(*committedChanges.sortedLiveRegionIDs);

    if (committedChanges.sortedNonRootWebAreaIDs)
        m_sortedNonRootWebAreaIDs = WTF::move(*committedChanges.sortedNonRootWebAreaIDs);

    if (committedChanges.mostRecentlyPaintedText)
        m_mostRecentlyPaintedText = WTF::move(*committedChanges.mostRecentlyPaintedText);

    if (committedChanges.relations)
        m_relations = WTF::move(*committedChanges.relations);

    if (committedChanges.selectedTextMarkerRange) {
        m_selectedTextMarkerRange = WTF::move(*committedChanges.selectedTextMarkerRange);
        // The DOM selection moved away from where a selection in generated content put it.
        if (m_selectionInGeneratedContent && m_selectionInGeneratedContent->second != m_selectedTextMarkerRange)
            m_selectionInGeneratedContent = std::nullopt;
    }

    if (committedChanges.selectionInGeneratedContent) {
        auto& [requestedRange, domSelection] = *committedChanges.selectionInGeneratedContent;
        if (requestedRange)
            m_selectionInGeneratedContent = { { WTF::move(requestedRange), WTF::move(domSelection) } };
        else
            m_selectionInGeneratedContent = std::nullopt;
    }

#if ENABLE(ACCESSIBILITY_LOCAL_FRAME)
    if (committedChanges.frameGeometry) {
        m_frameGeometry = WTF::move(*committedChanges.frameGeometry);
        m_hasReceivedFrameGeometry = true;
    }
    if (committedChanges.frameViewOriginScrollPosition)
        m_frameViewOriginScrollPosition = *committedChanges.frameViewOriginScrollPosition;
#endif

    // Do this at the end because it requires looking up the root node by ID (in the assert below),
    // so doing it at the end ensures all additions to m_readerThreadNodeMap have been made by now.
    if (committedChanges.rootNodeID != m_rootNodeID) {
        m_rootNodeID = committedChanges.rootNodeID;

#if ASSERT_ENABLED
        // Check that the applied tree is fully reachable from the root. For performance, only do this
        // when the root changes. Do this last so all additions to m_readerThreadNodeMap have been made by now.
        if (RefPtr root = objectForID(m_rootNodeID)) {
            auto markReachableNodes = [](AXCoreObject* object, HashSet<AXID>& reachableNodes, auto& self) -> void {
                reachableNodes.add(object->objectID());
                for (auto& child : object->children())
                    self(&child.get(), reachableNodes, self);
            };
            HashSet<AXID> reachableNodes;
            markReachableNodes(root.get(), reachableNodes, markReachableNodes);
            // Unconnected nodes, such as relation targets without a renderer, aren't reachable from the root.
            m_readerThreadUnconnectedNodes.removeIf([&](auto axID) {
                RefPtr object = objectForID(axID);
                if (!object)
                    return true;
                markReachableNodes(object.get(), reachableNodes, markReachableNodes);
                return false;
            });
            ASSERT_WITH_MESSAGE(reachableNodes.size() == m_readerThreadNodeMap.size(), "AX: After applying pending root node, %u reachable nodes but %u are in the node map", reachableNodes.size(), m_readerThreadNodeMap.size());
        }
#endif // ASSERT_ENABLED
    }

    if (AXObjectCache::isAppleInternalInstall()) [[unlikely]]
        WTFEndSignpostAlways(this, AccessibilityIsolatedTreeApplyCommittedChanges, "tree ID: %" PRIVATE_LOG_STRING "", makeUTF8CString(treeID().loggingString()));
}

void AXIsolatedTree::sortedLiveRegionsDidChange(Vector<AXID> liveRegionIDs)
{
    assertIsMainThread();

    markDirtyAndGetWorkingChanges().sortedLiveRegionIDs = WTF::move(liveRegionIDs);
}

void AXIsolatedTree::sortedNonRootWebAreasDidChange(Vector<AXID> webAreaIDs)
{
    assertIsMainThread();

    // FIXME: PendingChanges::sortedLiveRegionIDs and PendingChanges::sortedNonRootWebAreaIDs
    // should be synced in AXIsolatedTree::processQueuedNodeUpdates(), not ad-hoc whenever the
    // main-thread changes them. Otherwise we could sync IDs to the accessibility thread that don't
    // have isolated objects until the next actual tree-update cycle.
    markDirtyAndGetWorkingChanges().sortedNonRootWebAreaIDs = WTF::move(webAreaIDs);
}

AXTreePtr findAXTree(NOESCAPE const Function<bool(AXTreePtr)>& match)
{
    if (isMainThread()) {
        for (WeakPtr tree : AXTreeStore<AXObjectCache>::liveTreeMap().values()) {
            if (!tree)
                continue;

            if (match(tree))
                return tree;
        }
        return nullptr;
    }

#if ENABLE(ACCESSIBILITY_ISOLATED_TREE)
    // Snapshot all live trees while holding the lock, then release it before
    // calling the match callback. The callback can trigger applyPendingChanges
    // (e.g. via focusedNodeID), which can call treeForFrameID via
    // crossFrameChildObject, which needs to acquire s_storeLock.
    Vector<RefPtr<AXIsolatedTree>> trees;
    {
        Locker locker { AXTreeStore<AXIsolatedTree>::s_storeLock };
        for (auto& entry : borrow(AXTreeStore<AXIsolatedTree>::isolatedTreeMap())) {
            if (RefPtr tree = entry.value.get())
                trees.append(WTF::move(tree));
        }
    }
    for (auto& tree : borrow(trees)) {
        if (match(tree))
            return tree;
    }
    return nullptr;
#endif
}

void AXIsolatedTree::queueNodeUpdate(AXID objectID, const NodeUpdateOptions& options)
{
    AX_ASSERT(isMainThread());

    if (!options.shouldUpdateNode && options.properties.size()) {
        // If we're going to recompute all properties for the node (i.e., the node is in m_needsUpdateNode),
        // don't bother queueing any individual property updates.
        if (m_needsUpdateNode.contains(objectID))
            return;

        auto addResult = m_needsPropertyUpdates.add(objectID, options.properties);
        if (!addResult.isNewEntry)
            addResult.iterator->value.addAll(options.properties);
    }

    if (options.shouldUpdateChildren)
        m_needsUpdateChildren.add(objectID);

    if (options.shouldUpdateNode)
        m_needsUpdateNode.add(objectID);

    scheduleQueuedNodeUpdateProcessing();
}

void AXIsolatedTree::queueNodeRemoval(const AccessibilityObject& axObject)
{
    AX_ASSERT(isMainThread());

    CheckedPtr axObjectCache = this->axObjectCache();
    std::optional labeledObjectIDs = axObjectCache ? axObjectCache->relatedObjectIDsFor(axObject, AXRelation::LabelFor, AXObjectCache::UpdateRelations::No) : std::nullopt;
    if (labeledObjectIDs) {
        // Update the labeled objects since axObject is one of their labels and it is being removed.
        for (AXID labeledObjectID : *labeledObjectIDs) {
            // The label/title of an isolated object is computed based on its AccessibilityText property, thus update it.
            queueNodeUpdate(labeledObjectID, { AXProperty::AccessibilityText });
        }
    }

    RefPtr parent = axObject.parentInCoreTree();
    std::optional<AXID> parentID = parent ? std::optional { parent->objectID() } : std::nullopt;

    m_needsNodeRemoval.add(axObject.objectID(), parentID);
    scheduleQueuedNodeUpdateProcessing();
}

void AXIsolatedTree::processQueuedNodeUpdates()
{
    assertIsMainThread();

    // Early-out so a scheduled tick does no work in the common case where nothing has been queued.
    if (!m_hasQueuedNodeUpdates)
        return;

    WeakPtr cache = axObjectCache();
    if (!cache) {
        // Leave m_hasQueuedNodeUpdates set so a later tick (with a non-null
        // cache) processes the queued work instead of stranding it.
        return;
    }
    m_hasQueuedNodeUpdates = false;

    SetForScope processingScope(m_isProcessingQueuedNodeUpdates, true);

    if (AXObjectCache::isAppleInternalInstall()) [[unlikely]]
        WTFBeginSignpostAlways(this, UpdateAccessibilityIsolatedTree, "updating isolated tree for AXObjectCache: %" PRIVATE_LOG_STRING "", cache ? makeUTF8CString(CheckedPtr { cache }->debugDescription()) : "null"_s);

    for (const auto& nodeIDs : borrow(m_needsNodeRemoval))
        removeNode(nodeIDs.key, nodeIDs.value);
    m_needsNodeRemoval.clear();

    for (AXID nodeID : m_needsUpdateChildren) {
        if (!cache)
            break;

        if (RefPtr axObject = protect(cache)->objectForID(nodeID))
            updateChildren(*axObject, ResolveNodeChanges::No);
    }
    m_needsUpdateChildren.clear();

    for (AXID objectID : m_needsUpdateNode)
        m_unresolvedPendingAppends.set(objectID, nextChangeSequence());
    m_needsUpdateNode.clear();

    // Updating properties can trigger side-effects (e.g. isIgnored() detecting an
    // ignored-state change) that call queueNodeUpdate, adding more entries to
    // m_needsPropertyUpdates. Exchange the map so we iterate a snapshot; any
    // newly-queued updates are picked up in the next timer cycle.
    auto propertyUpdates = std::exchange(m_needsPropertyUpdates, { });
    for (const auto& propertyUpdate : borrow(propertyUpdates)) {
        if (m_unresolvedPendingAppends.contains(propertyUpdate.key))
            continue;

        if (!cache)
            break;

        if (RefPtr axObject = protect(cache)->objectForID(propertyUpdate.key))
            updateNodeProperties(*axObject, propertyUpdate.value);
    }

    if (m_relationsNeedUpdate && cache)
        updateRelations(protect(cache)->relations());

    if (m_mostRecentlyPaintedTextIsDirty) {
        m_mostRecentlyPaintedTextIsDirty = false;
        markDirtyAndGetWorkingChanges().mostRecentlyPaintedText = cache ? protect(cache)->mostRecentlyPaintedText() : HashMap<AXID, LineRange> { };
    }

    queueRemovalsAndUnresolvedChanges();

    dispatchEagerApplyIfNeeded(commitWorkingChanges());

    if (AXObjectCache::isAppleInternalInstall()) [[unlikely]]
        WTFEndSignpostAlways(this, UpdateAccessibilityIsolatedTree);
}

AXTextMarker AXIsolatedTree::firstMarker()
{
    AX_ASSERT(!isMainThread());
    // The first marker should be constructed from the root WebArea, not the true root of the tree
    // which is the ScrollView, so that when we convert the marker to a CharacterPosition, there
    // is an associated node. Otherwise, the CharacterPosition will be null.
    RefPtr webArea = rootWebArea();
    return webArea ? AXTextMarker { *webArea, 0 } : AXTextMarker();
}

AXTextMarker AXIsolatedTree::lastMarker()
{
    RefPtr root = rootNode();
    if (!root)
        return { };

    const auto& children = root->unignoredChildren();
    // Start the `findLast` traversal from the last child of the root to reduce the amount of traversal done.
    RefPtr endObject = children.isEmpty() ? root.get() : dynamicDowncast<AXIsolatedObject>(children[children.size() - 1]);
    return endObject ? AXTextMarker { *endObject, 0 }.findLast() : AXTextMarker();
}

std::optional<AXPropertyFlag> convertToPropertyFlag(AXProperty property)
{
    switch (property) {
    case AXProperty::CanSetFocusAttribute:
        return AXPropertyFlag::CanSetFocusAttribute;
    case AXProperty::CanSetSelectedAttribute:
        return AXPropertyFlag::CanSetSelectedAttribute;
    case AXProperty::CanSetValueAttribute:
        return AXPropertyFlag::CanSetValueAttribute;
    case AXProperty::HasBoldFont:
        return AXPropertyFlag::HasBoldFont;
    case AXProperty::HasClickHandler:
        return AXPropertyFlag::HasClickHandler;
    case AXProperty::HasCursorPointer:
        return AXPropertyFlag::HasCursorPointer;
    case AXProperty::HasItalicFont:
        return AXPropertyFlag::HasItalicFont;
    case AXProperty::HasPlainText:
        return AXPropertyFlag::HasPlainText;
    case AXProperty::HasPointerEventsNone:
        return AXPropertyFlag::HasPointerEventsNone;
    case AXProperty::IsARIAHidden:
        return AXPropertyFlag::IsARIAHidden;
    case AXProperty::IsBlockFlow:
        return AXPropertyFlag::IsBlockFlow;
    case AXProperty::IsEnabled:
        return AXPropertyFlag::IsEnabled;
    case AXProperty::IsExposedTableCell:
        return AXPropertyFlag::IsExposedTableCell;
    case AXProperty::IsGrabbed:
        return AXPropertyFlag::IsGrabbed;
    case AXProperty::IsHiddenUntilFoundContainer:
        return AXPropertyFlag::IsHiddenUntilFoundContainer;
    case AXProperty::IsIgnored:
        return AXPropertyFlag::IsIgnored;
    case AXProperty::IsInlineText:
        return AXPropertyFlag::IsInlineText;
    case AXProperty::IsKeyboardFocusable:
        return AXPropertyFlag::IsKeyboardFocusable;
    case AXProperty::IsNonLayerSVGObject:
        return AXPropertyFlag::IsNonLayerSVGObject;
    case AXProperty::IsExposedTableRow:
        return AXPropertyFlag::IsExposedTableRow;
    case AXProperty::IsVisited:
        return AXPropertyFlag::IsVisited;
    case AXProperty::ShowsCursorOnHover:
        return AXPropertyFlag::ShowsCursorOnHover;
    case AXProperty::SupportsCheckedState:
        return AXPropertyFlag::SupportsCheckedState;
    case AXProperty::SupportsDragging:
        return AXPropertyFlag::SupportsDragging;
    case AXProperty::SupportsExpanded:
        return AXPropertyFlag::SupportsExpanded;
    case AXProperty::SupportsPath:
        return AXPropertyFlag::SupportsPath;
    case AXProperty::SupportsPosInSet:
        return AXPropertyFlag::SupportsPosInSet;
    case AXProperty::SupportsSetSize:
        return AXPropertyFlag::SupportsSetSize;
    default:
        return std::nullopt;
    }
}

void setPropertyIn(AXProperty property, AXPropertyValueVariant&& value, AXPropertyVector& properties, OptionSet<AXPropertyFlag>& propertyFlags)
{
    if (const bool* boolValue = std::get_if<bool>(&value)) {
        if (!*boolValue) {
            // Because this function is only for building the initial set of properties,
            // we don't need to handle a false value, as there never should be an attempt
            // to un-set (with false) a bool property that has already been set.
            // These asserts verify this.
            AX_ASSERT(!properties.containsIf([&property] (const auto& propertyPair) {
                return propertyPair.first == property;
            }));
            AX_ASSERT(!convertToPropertyFlag(property) || !propertyFlags.contains(*convertToPropertyFlag(property)));
            return;
        }

        if (std::optional propertyFlag = convertToPropertyFlag(property))
            propertyFlags.add(*propertyFlag);
        else
            properties.append(std::pair(property, WTF::move(value)));

        return;
    }

    if (!isDefaultValue(property, value))
        properties.append(std::pair(property, WTF::move(value)));
}

NODELETE static bool shouldCacheElementName(ElementName name)
{
    switch (name) {
    case ElementName::HTML_area:
    case ElementName::HTML_abbr:
    case ElementName::HTML_acronym:
    case ElementName::HTML_body:
    case ElementName::HTML_br:
    case ElementName::HTML_del:
    case ElementName::HTML_fieldset:
    case ElementName::HTML_h1:
    case ElementName::HTML_h2:
    case ElementName::HTML_h3:
    case ElementName::HTML_h4:
    case ElementName::HTML_h5:
    case ElementName::HTML_h6:
    case ElementName::HTML_img:
    case ElementName::HTML_ins:
    case ElementName::HTML_th:
    case ElementName::HTML_time:
    case ElementName::HTML_mark:
    case ElementName::HTML_attachment:
    case ElementName::HTML_thead:
    case ElementName::HTML_tbody:
    case ElementName::HTML_tfoot:
    case ElementName::HTML_output:
    case ElementName::HTML_option:
        return true;
    default:
        return false;
    }
}

static bool canBeMultilineTextField(AccessibilityObject& object)
{
    if (object.isNonNativeTextControl())
        return !object.hasAttribute(aria_multilineAttr) || object.ariaIsMultiline();

    auto* renderer = object.renderer();
    if (renderer && renderer->isRenderTextControl())
        return renderer->isRenderTextControlMultiLine();

    // If we're not sure, return true, it means we can't use this as an optimization to avoid computing the line index.
    return true;
}

// Allocate a capacity based on the most common property count objects have (based on measurements from a real webpage).
// Based on said measurements, 59.6% objects have 2 or less properties. We'll shrink the vector at the end for objects
// that have less than 2.
static constexpr unsigned unignoredSizeToReserve = 2;
IsolatedObjectData createIsolatedObjectData(const Ref<AccessibilityObject>& axObject, Ref<AXIsolatedTree> tree)
{
    // axObject is a Ref which keeps the object alive throughout this function. We avoid converting this local to Ref
    // since it's used as AccessibilityObject& in hundreds of places in this function.
    SUPPRESS_UNCOUNTED_LOCAL auto& object = axObject.get();

    bool getsGeometryFromChildren = false;
    AXPropertyVector properties;
    OptionSet<AXPropertyFlag> propertyFlags;
    auto setProperty = [&] (AXProperty property, AXPropertyValueVariant&& value) {
        setPropertyIn(property, WTF::move(value), properties, propertyFlags);
    };
    auto setObjectProperty = [&] (AXProperty property, AXCoreObject* object) {
        setProperty(property, object ? Markable { object->objectID() } : std::nullopt);
    };
    auto setObjectVectorProperty = [&] (AXProperty property, const AXCoreObject::AccessibilityChildrenVector& objects) {
        setProperty(property, axIDs(objects));
    };
    auto setMathscripts = [&] (AXProperty property, AccessibilityObject& object) {
        AXCoreObject::AccessibilityMathMultiscriptPairs pairs;
        if (property == AXProperty::MathPrescripts)
            object.mathPrescripts(pairs);
        else if (property == AXProperty::MathPostscripts)
            object.mathPostscripts(pairs);

        if (pairs.isEmpty())
            return;

        auto idPairs = pairs.map([](auto& mathPair) {
            return std::pair { mathPair.first ? Markable { mathPair.first->objectID() } : std::nullopt, mathPair.second ? Markable { mathPair.second->objectID() } : std::nullopt };
        });
        setProperty(property, WTF::move(idPairs));
    };

    auto reserveCapacityAndCacheBaseProperties = [&] (unsigned sizeToReserve) {
        if (sizeToReserve)
            properties.reserveInitialCapacity(sizeToReserve);

        // These properties are cached for all objects, ignored and unignored.
        setProperty(AXProperty::HasClickHandler, object.hasClickHandler());
        setProperty(AXProperty::HasCursorPointer, object.hasCursorPointer());
        setProperty(AXProperty::ShowsCursorOnHover, object.showsCursorOnHover());
        setProperty(AXProperty::HasPointerEventsNone, object.hasPointerEventsNone());
        auto elementName = object.elementName();
        if (shouldCacheElementName(elementName))
            setProperty(AXProperty::ElementName, elementName);
        setProperty(AXProperty::TitleAttribute, object.titleAttribute());

        setProperty(AXProperty::TextRuns, WTF::makeUnique<AXTextRuns>(object.textRuns()));
        setProperty(AXProperty::IsReplacedElementForTextEmission, object.isReplacedElementForTextEmission());
        setProperty(AXProperty::IsInUserAgentShadowTree, object.isInUserAgentShadowTree());
        setProperty(AXProperty::IsInsideNativeTextControl, object.isInsideNativeTextControl());
        switch (object.textEmissionBehavior()) {
        case TextEmissionBehavior::DoubleNewline:
            propertyFlags.add(AXPropertyFlag::IsTextEmissionBehaviorDoubleNewline);
            break;
        case TextEmissionBehavior::Newline:
            propertyFlags.add(AXPropertyFlag::IsTextEmissionBehaviorNewline);
            break;
        case TextEmissionBehavior::Tab:
            propertyFlags.add(AXPropertyFlag::IsTextEmissionBehaviorTab);
            break;
        case TextEmissionBehavior::None:
            break;
        }
        if (object.role() == AccessibilityRole::ListMarker)
            setProperty(AXProperty::ListMarkerText, object.listMarkerText());

        String language = object.language();
        if (!language.isEmpty())
            setProperty(AXProperty::Language, WTF::move(language));
        setProperty(AXProperty::IsEnabled, object.isEnabled());
        setProperty(AXProperty::IsHiddenUntilFoundContainer, object.isHiddenUntilFoundContainer());
        // AXCoreObject::hierarchicalLevel() walks the ancestor chain of a tree item looking for
        // authored role="group" containers, and those containers are often ignored, so this has to
        // be cached for ignored objects too.
        setProperty(AXProperty::HasExplicitGroupRole, object.hasExplicitGroupRole());
        setProperty(AXProperty::IsFieldset, object.isFieldset());
        if (object.isBlockFlow()) {
            setProperty(AXProperty::IsBlockFlow, true);
            setProperty(AXProperty::StitchGroups, object.stitchGroups());
        }

        if (AXIsolatedTree::shouldCacheIdentifierAttribute())
            setProperty(AXProperty::IdentifierAttribute, object.identifierAttribute());

        appendBasePlatformProperties(properties, propertyFlags, axObject);

#if ENABLE_ACCESSIBILITY_LOCAL_FRAME
        if (object.isLocalFrame()) {
            RefPtr localFrame = dynamicDowncast<AXLocalFrame>(object);
            if (auto frameID = localFrame ? localFrame->frameID() : std::nullopt)
                setProperty(AXProperty::CrossFrameChildFrameID, *frameID);
        }

        if (object.isScrollArea() && !object.parentObject()) {
            if (RefPtr crossFrameParent = object.crossFrameParentObject()) {
                if (WeakPtr parentCache = crossFrameParent->axObjectCache()) {
                    setProperty(AXProperty::CrossFrameParentFrameID, parentCache->frameID());
                    setProperty(AXProperty::CrossFrameParentAXID, Markable { crossFrameParent->objectID() });
                }
            }
        }
#endif
    };

    bool isIgnored = object.isIgnored();
    setProperty(AXProperty::IsIgnored, isIgnored);
    setProperty(AXProperty::IsARIAHidden, object.isARIAHidden());

    // Do not set any properties in this block, as this is before we reserve capacity for the property vector.

    // Maintain full properties for objects meeting this criteria:
    //   - Unconnected objects, which are involved in relations or outgoing notifications
    //   - Static text. We sometimes ignore static text (e.g. because it descends from a text field),
    //     but need full properties for proper text marker behavior.
    // FIXME: We shouldn't cache all properties for empty / non-rendered text?
    bool needsAllProperties = !isIgnored || tree->isUnconnectedNode(object.objectID()) || is<RenderText>(object.renderer());

    if (!needsAllProperties)
        reserveCapacityAndCacheBaseProperties(0);
    else {
        reserveCapacityAndCacheBaseProperties(unignoredSizeToReserve);

        setProperty(AXProperty::IsAttachment, object.isAttachment());
        setProperty(AXProperty::IsBusy, object.isBusy());
        setProperty(AXProperty::IsExpanded, object.isExpanded());

        // FIXME: Caching isSecureField would require caching an additional property (on top of input type), so for now, let's still cache this.
        setProperty(AXProperty::IsSecureField, object.isSecureField());

        setProperty(AXProperty::IsIndeterminate, object.isIndeterminate());
        setProperty(AXProperty::IsInlineText, object.isInlineText());
        setProperty(AXProperty::IsMultiSelectable, object.isMultiSelectable());
        setProperty(AXProperty::IsRequired, object.isRequired());
        setProperty(AXProperty::IsSelected, object.isSelected());
        setProperty(AXProperty::IsVisited, object.isVisited());
        setProperty(AXProperty::IsValueAutofillAvailable, object.isValueAutofillAvailable());
        setProperty(AXProperty::ARIARoleDescription, object.ariaRoleDescription());
        setProperty(AXProperty::SubrolePlatformString, object.subrolePlatformString());
        setProperty(AXProperty::CanSetFocusAttribute, object.canSetFocusAttribute());
        setProperty(AXProperty::CanSetValueAttribute, object.canSetValueAttribute());
        setProperty(AXProperty::CanSetSelectedAttribute, object.canSetSelectedAttribute());
        setProperty(AXProperty::ValueDescription, object.valueDescription());
        setProperty(AXProperty::ValueForRange, object.valueForRange());
        setProperty(AXProperty::MaxValueForRange, object.maxValueForRange());
        setProperty(AXProperty::MinValueForRange, object.minValueForRange());
        setProperty(AXProperty::SupportsARIAOwns, object.supportsARIAOwns());
        setProperty(AXProperty::PopupValue, static_cast<int>(object.popupValue()));
        setProperty(AXProperty::InvalidStatus, object.invalidStatusIncludingInferred());
        setProperty(AXProperty::SupportsExpanded, object.supportsExpanded());
        setProperty(AXProperty::SortDirection, static_cast<int>(object.sortDirection()));
        // FIXME: We never update AXProperty::SupportsDropping.
        setProperty(AXProperty::SupportsDropping, object.supportsDropping());
        setProperty(AXProperty::SupportsDragging, object.supportsDragging());
        setProperty(AXProperty::IsGrabbed, object.isGrabbed());
        setProperty(AXProperty::PlaceholderValue, object.placeholderValue());
        setProperty(AXProperty::ValueAutofillButtonType, static_cast<int>(object.valueAutofillButtonType()));
        setProperty(AXProperty::URL, WTF::makeUnique<URL>(object.url()));
        setProperty(AXProperty::AccessKey, object.accessKey());
        setProperty(AXProperty::ExplicitAutoCompleteValue, object.explicitAutoCompleteValue());
        setProperty(AXProperty::ColorValue, object.colorValue());
        if (std::optional orientation = object.explicitOrientation())
            setProperty(AXProperty::ExplicitOrientation, *orientation);
        setProperty(AXProperty::ExplicitLiveRegionStatus, object.explicitLiveRegionStatus());
        setProperty(AXProperty::ExplicitLiveRegionRelevant, object.explicitLiveRegionRelevant());
        setProperty(AXProperty::LiveRegionAtomic, object.liveRegionAtomic());
        setProperty(AXProperty::HasBoldFont, object.hasBoldFont());
        setProperty(AXProperty::HasItalicFont, object.hasItalicFont());
        setProperty(AXProperty::HasPlainText, object.hasPlainText());
        setProperty(AXProperty::IsKeyboardFocusable, object.isKeyboardFocusable());
        setProperty(AXProperty::BrailleRoleDescription, object.brailleRoleDescription());
        setProperty(AXProperty::BrailleLabel, object.brailleLabel());
        setProperty(AXProperty::IsNonLayerSVGObject, object.isNonLayerSVGObject());

        // Only cache input types on things that are an input.
        if (std::optional inputType = axObject->inputType())
            setProperty(AXProperty::InputType, *inputType);

        bool isWebArea = axObject->isWebArea();
        bool isScrollArea = axObject->isScrollArea();
        if (isScrollArea && !axObject->parentObject()) {
            // Eagerly cache the screen relative position for the root. AXIsolatedObject::screenRelativePosition()
            // of non-root objects depend on the root object's screen relative position, so make sure it's there
            // from the start. We keep this up-to-date via AXIsolatedTree::updateRootScreenRelativePosition().
#if ENABLE(ACCESSIBILITY_LOCAL_FRAME)
            // When ACCESSIBILITY_LOCAL_FRAME is enabled, the root's screen-relative position is
            // derived dynamically from the tree's frame geometry via convertFrameToSpace().
#else
            setProperty(AXProperty::ScreenRelativePosition, axObject->screenRelativePosition());
#endif
#if !ENABLE(ACCESSIBILITY_LOCAL_FRAME)
            setProperty(AXProperty::RemoteFrameOffset, object.remoteFrameOffset());
#endif //
        }

        RefPtr geometryManager = tree->geometryManager();
        std::optional frame = geometryManager ? geometryManager->cachedRectForID(object.objectID()) : std::nullopt;
        if (frame)
            setProperty(AXProperty::RelativeFrame, WTF::move(*frame));
        else if (isScrollArea || isWebArea || object.isScrollbar() || object.role() == AccessibilityRole::FrameHost) {
            // The GeometryManager does not have a relative frame for ScrollViews, WebAreas, or scrollbars yet. We need to get it from the
            // live object so that we don't need to hit the main thread in the case a request comes in while the whole isolated tree is being built.
            //
            // FrameHosts (the AccessibilityScrollView standing in for a cross-process iframe) are included
            // because the remote frame is never painted in this process, so GeometryManager will never receive a rect for one.
            setProperty(AXProperty::RelativeFrame, enclosingIntRect(object.relativeFrame()));
        } else if (!object.renderer() && object.node() && is<AccessibilityNodeObject>(object) && !object.isImageMapLink()) {
            // The frame of node-only AX objects is made up of their children.
            // This excludes image-map links (a.k.a. <area> elements), which will never have rendered children.
            getsGeometryFromChildren = true;
        } else if (object.isMenuListPopup()) {
            // AccessibilityMenuListPopup's elementRect is hardcoded to return an empty rect, so preserve that behavior.
            setProperty(AXProperty::RelativeFrame, IntRect());
        } else
            setProperty(AXProperty::InitialRelativeFrame, object.initialRelativeFrame());

        if (isWebArea) {
            setProperty(AXProperty::IsEditableWebArea, object.isEditableWebArea());
            setProperty(AXProperty::IsFocusedWebArea, object.isFocused());
        }

        if (object.supportsPath())
            setProperty(AXProperty::SupportsPath, true);

        if (object.supportsKeyShortcuts()) {
            setProperty(AXProperty::SupportsKeyShortcuts, true);
            setProperty(AXProperty::KeyShortcuts, object.keyShortcuts());
        }

        if (object.supportsCurrent()) {
            setProperty(AXProperty::SupportsCurrent, true);
            setProperty(AXProperty::CurrentState, static_cast<int>(object.currentState()));
        }

        if (object.supportsSetSize()) {
            setProperty(AXProperty::SupportsSetSize, true);
            if (object.hasAttribute(aria_setsizeAttr))
                setProperty(AXProperty::SetSize, object.setSize());
        }

        if (object.supportsPosInSet()) {
            setProperty(AXProperty::SupportsPosInSet, true);
            if (object.hasAttribute(aria_posinsetAttr))
                setProperty(AXProperty::PosInSet, object.posInSet());
        }

        if (object.supportsDatetimeAttribute())
            setProperty(AXProperty::DatetimeAttributeValue, object.datetimeAttributeValue());

        if (object.supportsCheckedState()) {
            setProperty(AXProperty::SupportsCheckedState, true);
            setProperty(AXProperty::IsChecked, object.isChecked());
            setProperty(AXProperty::ButtonState, object.checkboxOrRadioValue());
        }

        if (object.isTable()) {
            setProperty(AXProperty::IsTable, true);
            setProperty(AXProperty::IsExposableTable, object.isExposableTable());
            setObjectVectorProperty(AXProperty::Columns, object.columns());
            setObjectVectorProperty(AXProperty::Rows, object.rows());
            setObjectVectorProperty(AXProperty::Cells, object.cells());
            setObjectVectorProperty(AXProperty::VisibleRows, object.visibleRows());
            setProperty(AXProperty::AXColumnCount, object.axColumnCount());
            setProperty(AXProperty::AXRowCount, object.axRowCount());
            setProperty(AXProperty::CellSlots, object.cellSlots());
        }

        if (object.isExposedTableCell()) {
            setProperty(AXProperty::IsExposedTableCell, true);
            setProperty(AXProperty::ColumnIndexRange, object.columnIndexRange());
            setProperty(AXProperty::RowIndexRange, object.rowIndexRange());
            if (std::optional columnIndex = object.axColumnIndex())
                setProperty(AXProperty::AXColumnIndex, *columnIndex);
            if (std::optional rowIndex = object.axRowIndex())
                setProperty(AXProperty::AXRowIndex, *rowIndex);
            setProperty(AXProperty::AXColumnIndexText, object.axColumnIndexText());
            setProperty(AXProperty::AXRowIndexText, object.axRowIndexText());
            setProperty(AXProperty::IsColumnHeader, object.isColumnHeader());
            setProperty(AXProperty::IsRowHeader, object.isRowHeader());
            setProperty(AXProperty::CellScope, object.cellScope());
            setProperty(AXProperty::Abbreviation, object.abbreviation());
        }

        bool isExposedTableRow = object.isExposedTableRow();
        if (isExposedTableRow) {
            setProperty(AXProperty::IsExposedTableRow, true);
            setProperty(AXProperty::RowIndex, object.rowIndex());
        } else if (object.isTableColumn())
            setProperty(AXProperty::ColumnIndex, object.columnIndex());

        if (object.isARIATreeGridRow()) {
            setProperty(AXProperty::IsARIATreeGridRow, true);
            setObjectVectorProperty(AXProperty::DisclosedRows, object.disclosedRows());
            setObjectProperty(AXProperty::DisclosedByRow, object.disclosedByRow().get());
        } else if (object.isARIAGridRow())
            setProperty(AXProperty::IsARIAGridRow, true);

        bool isTreeItem = object.isTreeItem();
        if (isTreeItem) {
            setProperty(AXProperty::IsTreeItem, true);
            setObjectVectorProperty(AXProperty::DisclosedRows, object.disclosedRows());
        }

        setProperty(AXProperty::IsTree, object.isTree());
        if (object.isRadioButton()) {
            setProperty(AXProperty::NameAttribute, object.nameAttribute());
            setObjectVectorProperty(AXProperty::RadioButtonGroupMembers, object.radioButtonGroup());
        }

        if (object.isImage())
            setProperty(AXProperty::EmbeddedImageDescription, object.embeddedImageDescription());

        if (object.isDateTime()) {
            setProperty(AXProperty::DateTimeValue, object.dateTimeValue());
            setProperty(AXProperty::DateTimeComponentsType, object.dateTimeComponentsType());
        }

        if (object.isSpinButton()) {
            setObjectProperty(AXProperty::DecrementButton, object.decrementButton());
            setObjectProperty(AXProperty::IncrementButton, object.incrementButton());
        }

        if (object.isMathElement()) {
            setProperty(AXProperty::IsMathElement, true);
            setProperty(AXProperty::IsMathFraction, object.isMathFraction());
            setProperty(AXProperty::IsMathFenced, object.isMathFenced());
            setProperty(AXProperty::IsMathSubscriptSuperscript, object.isMathSubscriptSuperscript());
            setProperty(AXProperty::IsMathRow, object.isMathRow());
            setProperty(AXProperty::IsMathUnderOver, object.isMathUnderOver());
            setProperty(AXProperty::IsMathTable, object.isMathTable());
            setProperty(AXProperty::IsMathTableRow, object.isMathTableRow());
            setProperty(AXProperty::IsMathTableCell, object.isMathTableCell());
            setProperty(AXProperty::IsMathMultiscript, object.isMathMultiscript());
            setProperty(AXProperty::IsMathToken, object.isMathToken());
            setProperty(AXProperty::MathFencedOpenString, object.mathFencedOpenString());
            setProperty(AXProperty::MathFencedCloseString, object.mathFencedCloseString());
            setProperty(AXProperty::MathEncloseNotation, object.mathEncloseNotation());
            setProperty(AXProperty::MathLineThickness, object.mathLineThickness());
            setProperty(AXProperty::IsAnonymousMathOperator, object.isAnonymousMathOperator());

            bool isMathRoot = object.isMathRoot();
            setProperty(AXProperty::IsMathRoot, isMathRoot);
            setProperty(AXProperty::IsMathSquareRoot, object.isMathSquareRoot());
            if (isMathRoot) {
                if (auto radicand = object.mathRadicand())
                    setObjectVectorProperty(AXProperty::MathRadicand, *radicand);

                setObjectProperty(AXProperty::MathRootIndexObject, object.mathRootIndexObject().get());
            }

            setObjectProperty(AXProperty::MathUnderObject, object.mathUnderObject().get());
            setObjectProperty(AXProperty::MathOverObject, object.mathOverObject().get());
            setObjectProperty(AXProperty::MathNumeratorObject, object.mathNumeratorObject().get());
            setObjectProperty(AXProperty::MathDenominatorObject, object.mathDenominatorObject().get());
            setObjectProperty(AXProperty::MathBaseObject, object.mathBaseObject().get());
            setObjectProperty(AXProperty::MathSubscriptObject, object.mathSubscriptObject().get());
            setObjectProperty(AXProperty::MathSuperscriptObject, object.mathSuperscriptObject().get());
            setMathscripts(AXProperty::MathPrescripts, object);
            setMathscripts(AXProperty::MathPostscripts, object);
        }

        Vector<AccessibilityText> texts;
        object.accessibilityText(texts);
        auto axTextValue = texts.map([] (const auto& text) -> AccessibilityText {
            return { text.text, text.textSource };
        });
        setProperty(AXProperty::AccessibilityText, axTextValue);

        if (isScrollArea) {
            setObjectProperty(AXProperty::VerticalScrollBar, object.scrollBar(AccessibilityOrientation::Vertical));
            setObjectProperty(AXProperty::HorizontalScrollBar, object.scrollBar(AccessibilityOrientation::Horizontal));
            setProperty(AXProperty::HasRemoteFrameChild, object.hasRemoteFrameChild());
        } else if (object.role() == AccessibilityRole::FrameHost) {
            setProperty(AXProperty::HasRemoteFrameChild, object.hasRemoteFrameChild());
        } else if (isWebArea && !tree->isEmptyContentTree()) {
            // We expose DocumentLinks only for the web area objects when the tree is not an empty content tree. This property is expensive and makes no sense in an empty content tree.
            // FIXME: compute DocumentLinks on the AX thread instead of caching it.
            setObjectVectorProperty(AXProperty::DocumentLinks, object.documentLinks());
        }

        if (object.isWidget()) {
            if (object.isPlugin()) {
                // Plugins are a subclass of widget, so we only need to cache IsPlugin, and we implicitly know
                // this is also a widget (see AXIsolatedObject::isWidget).
                setProperty(AXProperty::IsPlugin, true);
            } else
                setProperty(AXProperty::IsWidget, true);

            setProperty(AXProperty::IsVisible, object.isVisible());
        }

        if (String description = object.description(); description.length())
            setProperty(AXProperty::Description, WTF::move(description));

        if (String extendedDescription = object.extendedDescription(); extendedDescription.length())
            setProperty(AXProperty::ExtendedDescription, WTF::move(extendedDescription));

        if (object.isTextControl()) {
            // FIXME: We don't keep this property up-to-date, and we can probably just compute it using
            // AXIsolatedObject::selectedTextMarkerRange() (which does stay up-to-date).
            setProperty(AXProperty::SelectedTextRange, object.selectedTextRange());

            auto range = object.textInputMarkedTextMarkerRange();
            if (auto characterRange = range.characterRange(); range && characterRange)
                setProperty(AXProperty::TextInputMarkedTextMarkerRange, WTF::makeUnique<AXIDAndCharacterRange>(AXIDAndCharacterRange(range.start().objectID(), *characterRange)));

            setProperty(AXProperty::CanBeMultilineTextField, canBeMultilineTextField(object));
        }

        if (object.isHeading() || isExposedTableRow || isTreeItem)
            setProperty(AXProperty::ARIALevel, object.ariaLevel());

        if (object.isHeading())
            setProperty(AXProperty::HeadingLevel, object.computedHeadingLevel());

        // These properties are only needed on the AXCoreObject interface due to their use in ATSPI,
        // so only cache them for ATSPI.
#if USE(ATSPI)
        // We cache IsVisible on all platforms just for Widgets above. In ATSPI, this should be cached on all objects.
        if (!object.isWidget())
            setProperty(AXProperty::IsVisible, object.isVisible());

        setProperty(AXProperty::ActionVerb, object.actionVerb());
        setProperty(AXProperty::IsPressed, object.isPressed());
        setProperty(AXProperty::IsSelectedOptionActive, object.isSelectedOptionActive());
        setProperty(AXProperty::LocalizedActionVerb, object.localizedActionVerb());
#endif // USE(ATSPI)
        setObjectProperty(AXProperty::InternalLinkElement, object.internalLinkElement());
    }

    appendPlatformProperties(properties, propertyFlags, axObject);

    RefPtr axParent = object.parentInCoreTree();
    Markable<AXID> parentID = axParent ? std::optional(axParent->objectID()) : std::nullopt;

    if (isIgnored) {
        if (String text = axObject->revealableText(); !text.isEmpty()) {
            // We only need to cache this for ignored objects, as unignored objects
            // have no need to be revealed.
            setProperty(AXProperty::RevealableText, WTF::move(text));
        }
    }

    properties.shrinkToFit();
    return {
        object.childrenIDs(),
        WTF::move(properties),
        WTF::move(tree),
        parentID,
        object.objectID(),
        object.role(),
        propertyFlags,
        getsGeometryFromChildren
    };
}

#if ENABLE(ACCESSIBILITY_THREAD_DISPATCHING)
AXIsolatedTree::AXThreadDispatchResult AXIsolatedTree::callOnAXThread(Function<void()>&& function)
{
    AX_ASSERT(isMainThread());
    return platformCallOnAXThread(WTF::move(function));
}

#if !PLATFORM(MAC)
AXIsolatedTree::AXThreadDispatchResult AXIsolatedTree::platformCallOnAXThread(Function<void()>&&)
{
    AX_ASSERT_NOT_REACHED();
    return AXThreadDispatchResult::Failed;
}
#endif
#endif // ENABLE(ACCESSIBILITY_THREAD_DISPATCHING)

} // namespace WebCore
#endif // ENABLE(ACCESSIBILITY_ISOLATED_TREE)
