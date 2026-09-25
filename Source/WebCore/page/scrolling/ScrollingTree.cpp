/*
 * Copyright (C) 2012-2015 Apple Inc. All rights reserved.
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
#include "ScrollingTree.h"

#if ENABLE(ASYNC_SCROLLING)

#include "AnimationFrameRate.h"
#include "EventNames.h"
#include "Logging.h"
#include "PlatformWheelEvent.h"
#include "RubberbandingState.h"
#include "ScrollingEffectsController.h"
#include "ScrollingStateFrameScrollingNode.h"
#include "ScrollingStateTree.h"
#include "ScrollingTreeFrameHostingNode.h"
#include "ScrollingTreeFrameScrollingNode.h"
#include "ScrollingTreeNode.h"
#include "ScrollingTreeOverflowScrollProxyNode.h"
#include "ScrollingTreeOverflowScrollingNode.h"
#include "ScrollingTreePositionedNode.h"
#include "ScrollingTreeScrollingNode.h"
#include <wtf/Borrow.h>
#include <wtf/Scope.h>
#include <wtf/SetForScope.h>
#include <wtf/TZoneMallocInlines.h>
#include <wtf/text/TextStream.h>

namespace WebCore {

WTF_MAKE_TZONE_ALLOCATED_IMPL(ScrollingTree);

using OrphanScrollingNodeMap = HashMap<ScrollingNodeID, Ref<ScrollingTreeNode>>;

struct CommitTreeState {
    // unvisitedNodes starts with all nodes in the map; we remove nodes as we visit them. At the end, it's the unvisited nodes.
    // We can't use orphanNodes for this, because orphanNodes won't contain descendants of removed nodes.
    HashSet<ScrollingNodeID> unvisitedNodes { };
    // Nodes with non-empty synchronousScrollingReasons.
    HashSet<ScrollingNodeID> synchronousScrollingNodes { };
    // orphanNodes keeps child nodes alive while we rebuild child lists.
    OrphanScrollingNodeMap orphanNodes { };
    // Hosted subtrees needing attaching to scrolling tree after main commit has finished
    Vector<std::pair<LayerHostingContextIdentifier, Vector<std::unique_ptr<ScrollingStateTree>>>> pendingSubtreesNeedingCommit { };
    // Nodes that are descendants of a frame hosting node.
    HashSet<ScrollingNodeID> hostedScrollingNodes { };
    // This has a value when doing a commit for a hosted subtree.
    RefPtr<ScrollingTreeFrameHostingNode> frameHostingNode { };
    // Identifier for the frame associated with this commit.
    FrameIdentifier frameId;
};

ScrollingTree::ScrollingTree()
    : m_gestureState(*this)
{
}

ScrollingTree::~ScrollingTree() = default;

bool ScrollingTree::isUserScrollInProgressAtEventLocation(const PlatformWheelEvent& wheelEvent)
{
    RefPtr rootNode = m_rootNode;
    if (!rootNode)
        return false;

    // This method is invoked by the event handling thread
    Locker locker { m_treeStateLock };

    if (m_treeState.nodesWithActiveUserScrolls.isEmpty())
        return false;

    auto position = rootNode->viewToContentsPoint(wheelEvent.position(), m_treeState.mainFrameScrollPosition);
    if (auto node = scrollingNodeForPoint(position))
        return m_treeState.nodesWithActiveUserScrolls.contains(node->scrollingNodeID());

    return false;
}

OptionSet<WheelEventProcessingSteps> ScrollingTree::computeWheelProcessingSteps(const PlatformWheelEvent& wheelEvent)
{
    RefPtr rootNode = m_rootNode;
    if (!rootNode)
        return { WheelEventProcessingSteps::AsyncScrolling };

    auto position = rootNode->viewToContentsPoint(wheelEvent.position(), m_treeState.mainFrameScrollPosition);

    if (!m_treeState.eventTrackingRegions.isEmpty()) {
        IntPoint roundedPosition = roundedIntPoint(position);

        // Event regions are affected by page scale, so no need to map through scale.
        bool isSynchronousDispatchRegion = m_treeState.eventTrackingRegions.trackingTypeForPoint(EventTrackingRegions::EventType::Wheel, roundedPosition) == TrackingType::Synchronous
            || m_treeState.eventTrackingRegions.trackingTypeForPoint(EventTrackingRegions::EventType::Mousewheel, roundedPosition) == TrackingType::Synchronous;
        LOG_WITH_STREAM(Scrolling, stream << "\nScrollingTree::computeWheelProcessingSteps: wheelEvent " << wheelEvent << " mapped to content point " << position << ", in non-fast region " << isSynchronousDispatchRegion);

        if (isSynchronousDispatchRegion)
            return { WheelEventProcessingSteps::SynchronousScrolling, WheelEventProcessingSteps::BlockingDOMEventDispatch };
    }

#if ENABLE(WHEEL_EVENT_REGIONS)
    auto eventListenerTypes = eventListenerRegionTypesForPoint(position);
    if (eventListenerTypes.contains(EventListenerRegionType::NonPassiveWheel)) {
        if (m_treeState.gestureState.value_or(WheelScrollGestureState::Blocking) == WheelScrollGestureState::NonBlocking) {
            LOG_WITH_STREAM(Scrolling, stream << "ScrollingTree::computeWheelProcessingSteps: wheelEvent - gesture state made event non-blocking");
            return { WheelEventProcessingSteps::AsyncScrolling, WheelEventProcessingSteps::NonBlockingDOMEventDispatch };
        }

        return { WheelEventProcessingSteps::SynchronousScrolling, WheelEventProcessingSteps::BlockingDOMEventDispatch };
    }

    if (eventListenerTypes.contains(EventListenerRegionType::Wheel))
        return { WheelEventProcessingSteps::AsyncScrolling, WheelEventProcessingSteps::NonBlockingDOMEventDispatch };
#endif
    return { WheelEventProcessingSteps::AsyncScrolling };
}

OptionSet<WheelEventProcessingSteps> ScrollingTree::determineWheelEventProcessing(const PlatformWheelEvent& wheelEvent)
{
    // This method is invoked by the event handling thread
    Locker locker { m_treeStateLock };

    auto latchedNodeAndSteps = m_latchingController.latchingDataForEvent(wheelEvent, m_allowLatching);
    if (latchedNodeAndSteps) {
        LOG_WITH_STREAM(ScrollLatching, stream << "\nScrollingTree::determineWheelEventProcessing " << wheelEvent << " have latched node " << latchedNodeAndSteps->scrollingNodeID << " steps " << latchedNodeAndSteps->processingSteps << " gesture state " << m_treeState.gestureState);
        return latchedNodeAndSteps->processingSteps;
    }
    if (wheelEvent.isGestureStart() || wheelEvent.isNonGestureEvent())
        m_treeState.gestureState = std::nullopt;

    auto processingSteps = computeWheelProcessingSteps(wheelEvent);

    m_latchingController.receivedWheelEvent(wheelEvent, processingSteps, m_allowLatching);

    LOG_WITH_STREAM(Scrolling, stream << "\nScrollingTree::determineWheelEventProcessing: " << wheelEvent << " processingSteps " << processingSteps);

    return processingSteps;
}

WheelEventHandlingResult ScrollingTree::handleWheelEvent(const PlatformWheelEvent& wheelEvent, const PlatformWheelEvent& filteredWheelEvent, OptionSet<WheelEventProcessingSteps> processingSteps)
{
    LOG_WITH_STREAM(Scrolling, stream << "ScrollingTree " << this << " handleWheelEvent " << wheelEvent << filteredWheelEvent);

    Locker locker { m_treeLock };

    if (isMonitoringWheelEvents())
        receivedWheelEventWithPhases(wheelEvent.phase(), wheelEvent.momentumPhase());

    m_latchingController.receivedWheelEvent(wheelEvent, processingSteps, m_allowLatching);

    // Scroll updates sent to the main thread carry only a position, so mark wheel scrolls as
    // delta scrolls here.
    m_isApplyingDeltaScroll = true;
    auto clearApplyingDeltaScroll = WTF::makeScopeExit([&] {
        m_isApplyingDeltaScroll = false;
    });

    auto result = [&] {
        RefPtr rootNode = m_rootNode;
        if (!rootNode)
            return WheelEventHandlingResult::unhandled();

        if (!asyncFrameOrOverflowScrollingEnabled()) {
            const PlatformWheelEvent& actualWheelEvent = rootNode->scrollAxisLock() == ScrollAxisLock::Auto ? filteredWheelEvent : wheelEvent;
            auto result = rootNode->handleWheelEvent(actualWheelEvent);
            if (result.wasHandled)
                m_gestureState.nodeDidHandleEvent(rootNode->scrollingNodeID(), actualWheelEvent);
            return result;
        }

        if (m_gestureState.handleGestureCancel(wheelEvent)) {
            clearNodesWithUserScrollInProgress();
            return WheelEventHandlingResult::handled();
        }

        m_gestureState.receivedWheelEvent(wheelEvent);

        if (auto latchedNodeAndSteps = m_latchingController.latchingDataForEvent(wheelEvent, m_allowLatching)) {
            LOG_WITH_STREAM(ScrollLatching, stream << "ScrollingTree::handleWheelEvent: has latched node " << latchedNodeAndSteps->scrollingNodeID);
            if (RefPtr node = dynamicDowncast<ScrollingTreeScrollingNode>(nodeForID(latchedNodeAndSteps->scrollingNodeID))) {
                const PlatformWheelEvent& actualWheelEvent = node->scrollAxisLock() == ScrollAxisLock::Auto ? filteredWheelEvent : wheelEvent;
                auto result = node->handleWheelEvent(actualWheelEvent);
                if (result.wasHandled) {
                    m_latchingController.nodeDidHandleEvent(latchedNodeAndSteps->scrollingNodeID, processingSteps, actualWheelEvent, m_allowLatching);
                    m_gestureState.nodeDidHandleEvent(latchedNodeAndSteps->scrollingNodeID, actualWheelEvent);
                } else if (latchedNodeAndSteps->latchedToUnscrollableRoot == LatchedToUnscrollableRoot::Yes) {
                    // Nothing scrolls, but the wheel event test monitor still needs to see that the gesture is being processed.
                    auto deferrer = ScrollingTreeWheelEventTestMonitorCompletionDeferrer { *this, node->scrollingNodeID(), WheelEventTestMonitor::DeferReason::None };
                }
                return result;
            }
        }

        FloatPoint position;
        {
            Locker locker { m_treeStateLock };
            position = rootNode->viewToContentsPoint(wheelEvent.position(), m_treeState.mainFrameScrollPosition);
        }
        auto node = scrollingNodeForPoint(position);

        LOG_WITH_STREAM(Scrolling, stream << "ScrollingTree::handleWheelEvent found node " << (node ? node->scrollingNodeID() : std::optional<ScrollingNodeID> { }) << " for point " << position);

        auto result = handleWheelEventWithNode(wheelEvent, filteredWheelEvent, processingSteps, node.get());
#if PLATFORM(MAC)
        auto canLatchToUnscrollableRoot = [&] {
            const PlatformWheelEvent& actualWheelEvent = rootNode->scrollAxisLock() == ScrollAxisLock::Auto ? filteredWheelEvent : wheelEvent;
            return actualWheelEvent.isGestureStart() && !actualWheelEvent.delta().isZero() && !result.needsMainThreadProcessing() && node == rootNode;
        };
        if (!result.wasHandled && isUnscrollableRoot(*rootNode) && canLatchToUnscrollableRoot())
            m_latchingController.latchToUnscrollableRoot(rootNode->scrollingNodeID(), processingSteps, m_allowLatching);
#endif
        return result;
    }();

    static constexpr OptionSet<WheelEventProcessingSteps> mainThreadSteps = { WheelEventProcessingSteps::NonBlockingDOMEventDispatch, WheelEventProcessingSteps::BlockingDOMEventDispatch };
    result.steps.add(processingSteps & mainThreadSteps);
    return result;
}

WheelEventHandlingResult ScrollingTree::handleWheelEventWithNode(const PlatformWheelEvent& wheelEvent, const PlatformWheelEvent& filteredWheelEvent, OptionSet<WheelEventProcessingSteps> processingSteps, ScrollingTreeNode* startingNode, EventTargeting eventTargeting)
{
    auto adjustedWheelEvent = wheelEvent;
    RefPtr node = startingNode;
    while (node) {
        if (RefPtr scrollingNode = dynamicDowncast<ScrollingTreeScrollingNode>(*node)) {
            if (scrollingNode->scrollAxisLock() == ScrollAxisLock::Auto) {
                auto biaisedDelta = adjustedWheelEvent.delta();
                if (!filteredWheelEvent.delta().width())
                    biaisedDelta.setWidth(0);
                if (!filteredWheelEvent.delta().height())
                    biaisedDelta.setHeight(0);
                auto biaisedVelocity = adjustedWheelEvent.scrollingVelocity();
                if (!filteredWheelEvent.scrollingVelocity().width())
                    biaisedVelocity.setWidth(0);
                if (!filteredWheelEvent.scrollingVelocity().height())
                    biaisedVelocity.setHeight(0);
                adjustedWheelEvent = adjustedWheelEvent.copyWithDeltaAndVelocity(biaisedDelta, biaisedVelocity);
            }
            auto result = scrollingNode->handleWheelEvent(adjustedWheelEvent, eventTargeting);

            if (result.wasHandled) {
                m_latchingController.nodeDidHandleEvent(scrollingNode->scrollingNodeID(), processingSteps, adjustedWheelEvent, m_allowLatching);
                m_gestureState.nodeDidHandleEvent(scrollingNode->scrollingNodeID(), adjustedWheelEvent);
                return result;
            }

            if (result.needsMainThreadProcessing() || eventTargeting != EventTargeting::Propagate)
                return result;
            
            auto scrollPropagationInfo = scrollingNode->computeScrollPropagation(adjustedWheelEvent.delta());
            if (scrollPropagationInfo.shouldBlockScrollPropagation) {
                if (!scrollPropagationInfo.isHandled) {
                    auto deferrer = ScrollingTreeWheelEventTestMonitorCompletionDeferrer { *this, scrollingNode->scrollingNodeID(), WheelEventTestMonitor::DeferReason::None };
                    return WheelEventHandlingResult::unhandled();
                }
                m_latchingController.nodeDidHandleEvent(scrollingNode->scrollingNodeID(), processingSteps, adjustedWheelEvent, m_allowLatching);
                m_gestureState.nodeDidHandleEvent(scrollingNode->scrollingNodeID(), adjustedWheelEvent);
                return WheelEventHandlingResult::handled();
            }
            adjustedWheelEvent = scrollingNode->eventForPropagation(adjustedWheelEvent);
        }

        if (RefPtr scrollProxyNode = dynamicDowncast<ScrollingTreeOverflowScrollProxyNode>(*node)) {
            if (RefPtr relatedNode = nodeForID(scrollProxyNode->overflowScrollingNodeID())) {
                node = WTF::move(relatedNode);
                continue;
            }
        }

        node = node->parent();
    }
    return WheelEventHandlingResult::unhandled();
}

bool ScrollingTree::isUnscrollableRoot(const ScrollingTreeScrollingNode& rootNode)
{
    if (rootNode.allowsHorizontalScrolling() || rootNode.allowsVerticalScrolling())
        return false;

    return !rootNode.horizontalOverscrollBehaviorPreventsPropagation() && !rootNode.verticalOverscrollBehaviorPreventsPropagation();
}

#if PLATFORM(MAC)
void ScrollingTree::stopSpringAnimationsForWheelEvent(const PlatformWheelEvent& wheelEvent)
{
    // Spring animations last long enough that the user may want to take over before they finish, by touching the trackpad
    // or by scrolling. A nested scroller may handle the event, so stop the springs of all the scrollers that enclose it too.
    if (!wheelEvent.isGestureStart() && !wheelEvent.isNonGestureEvent())
        return;

    // Avoid hit testing when nothing is animating.
    if (!hasNodeWithActiveScrollAnimations())
        return;

    Locker locker { m_treeLock };

    RefPtr rootNode = m_rootNode;
    if (!rootNode)
        return;

    FloatPoint position;
    {
        Locker locker { m_treeStateLock };
        position = rootNode->viewToContentsPoint(wheelEvent.position(), m_treeState.mainFrameScrollPosition);
    }

    RefPtr node = scrollingNodeForPoint(position);
    while (node) {
        if (RefPtr scrollingNode = dynamicDowncast<ScrollingTreeScrollingNode>(*node))
            scrollingNode->stopSpringAnimation();

        if (RefPtr scrollProxyNode = dynamicDowncast<ScrollingTreeOverflowScrollProxyNode>(*node)) {
            if (RefPtr relatedNode = nodeForID(scrollProxyNode->overflowScrollingNodeID())) {
                node = WTF::move(relatedNode);
                continue;
            }
        }

        node = node->parent();
    }
}
#endif

RefPtr<ScrollingTreeNode> ScrollingTree::scrollingNodeForPoint(FloatPoint)
{
    ASSERT(asyncFrameOrOverflowScrollingEnabled());
    return m_rootNode;
}

#if ENABLE(WHEEL_EVENT_REGIONS)
OptionSet<EventListenerRegionType> ScrollingTree::eventListenerRegionTypesForPoint(FloatPoint) const
{
    return { };
}
#endif

void ScrollingTree::traverseScrollingTree(NOESCAPE const VisitorFunction& visitorFunction)
{
    Locker locker { m_treeLock };
    RefPtr rootNode = m_rootNode;
    if (!rootNode)
        return;
    traverseScrollingTreeRecursive(*rootNode, visitorFunction);
}

void ScrollingTree::traverseScrollingTreeRecursive(ScrollingTreeNode& node, NOESCAPE const VisitorFunction& visitorFunction)
{
    bool scrolledSinceLastCommit = false;
    std::optional<FloatPoint> scrollPosition;
    if (auto* scrollingNode = dynamicDowncast<ScrollingTreeScrollingNode>(node)) {
        scrollPosition = scrollingNode->currentScrollPosition();
        scrolledSinceLastCommit = scrollingNode->scrolledSinceLastCommit();
    }

    std::optional<FloatPoint> layoutViewportOrigin;
    if (auto* frameScrollingNode = dynamicDowncast<ScrollingTreeFrameScrollingNode>(node))
        layoutViewportOrigin = frameScrollingNode->layoutViewport().location();

    visitorFunction(node.scrollingNodeID(), node.nodeType(), scrollPosition, layoutViewportOrigin, scrolledSinceLastCommit);

    for (Ref child : node.children())
        traverseScrollingTreeRecursive(child.get(), visitorFunction);
}

void ScrollingTree::scrollingTreeNodeDidScroll(ScrollingTreeScrollingNode& node, ScrollingLayerPositionAction)
{
    setNeedsApplyLayerPositions();
    if (node.isRootNode())
        setMainFrameScrollPosition(node.currentScrollPosition());
}

void ScrollingTree::mainFrameViewportChangedViaDelegatedScrolling(const FloatPoint& scrollPosition, const FloatRect& layoutViewport, double scale, DeferViewportConstrainedLayerRepositioning deferViewportConstrainedLayerRepositioning)
{
    LOG_WITH_STREAM(Scrolling, stream << "ScrollingTree::mainFrameViewportChangedViaDelegatedScrolling - layoutViewport " << layoutViewport << " scale " << scale);

    // repositionScrollingLayers() requires the tree lock, and the scrolling thread may be reading the tree.
    Locker locker { m_treeLock };

    bool wasDeferring = std::exchange(m_deferMainFrameViewportConstrainedLayerRepositioning, deferViewportConstrainedLayerRepositioning == DeferViewportConstrainedLayerRepositioning::Yes);

    if (RefPtr rootNode = m_rootNode) {
        // Whenever we hold m_treeLock we expect to be holding the m_rootNode->scrollingTree()->treeLock() as well,
        // but the inverse is not necessarily true
        assertIsHeld(rootNode->scrollingTree()->treeLock());

        // wasScrolledByDelegatedScrolling() bails out when the position is unchanged, but the scrolled contents
        // layer's position, the inset clip, and the content root's offset all depend on this, so a scale change on
        // its own still needs a reposition.
        bool scaleChanged = rootNode->delegatedPageScaleFactor() != static_cast<float>(scale);
        rootNode->setDelegatedPageScaleFactor(scale);
        rootNode->wasScrolledByDelegatedScrolling(scrollPosition, layoutViewport);
        if (scaleChanged)
            rootNode->repositionLayersForDelegatedScaleChange();
        if (wasDeferring && !m_deferMainFrameViewportConstrainedLayerRepositioning)
            notifyRelatedNodesAfterScrollPositionChange(*rootNode);
    }
}

void ScrollingTree::setOverlayScrollbarsEnabled(bool enabled)
{
    if (enabled == m_overlayScrollbarsEnabled)
        return;
    m_overlayScrollbarsEnabled = enabled;
}

void ScrollingTree::removeNode(ScrollingNodeID nodeID, ScrollingTreeFrameHostingNode* hostingNode)
{
    m_latchingController.nodeWasRemoved(nodeID);
    if (auto node = m_nodeMap.take(nodeID)) {
        {
            Locker locker { m_frameIDMapLock };
            Borrow nodeMapPerFrame { m_nodeMapPerFrame };
            auto nodeList = nodeMapPerFrame->find(node->frameIdentifier());
            if (nodeList != nodeMapPerFrame->end())
                nodeList->value.remove(nodeID);
        }
        removeFromActiveNodes(*node);
        if (hostingNode)
            hostingNode->removeHostedChild(*node);
        node->willBeDestroyed();
    }
}

void ScrollingTree::removeFromActiveNodes(ScrollingTreeNode& node)
{
    // The active node sets hold refs, so a node removed from m_nodeMap would otherwise stay in
    // them and remain unresolvable via nodeForID() for the rest of the tree's lifetime.
    if (RefPtr positionedNode = dynamicDowncast<ScrollingTreePositionedNode>(node))
        m_activePositionedNodes.remove(*positionedNode);
    else if (RefPtr scrollProxyNode = dynamicDowncast<ScrollingTreeOverflowScrollProxyNode>(node)) {
        m_activeOverflowScrollProxyNodes.remove(*scrollProxyNode);
        // A re-committed proxy node appends its ID to its overflow node's related nodes again, so remove the
        // ID now to avoid a duplicate.
        if (auto overflowNodeID = scrollProxyNode->overflowScrollingNodeID()) {
            auto it = m_overflowRelatedNodesMap.find(*overflowNodeID);
            if (it != m_overflowRelatedNodesMap.end()) {
                it->value.removeAll(scrollProxyNode->scrollingNodeID());
                if (it->value.isEmpty())
                    m_overflowRelatedNodesMap.remove(it);
            }
        }
    }

    // Active nodes can also reference the node going away, and those references resolve
    // by ID, so drop the referrers rather than leave them pointing at nothing.
    if (!node.isOverflowScrollingNode())
        return;

    auto removedNodeID = node.scrollingNodeID();
    m_overflowRelatedNodesMap.remove(removedNodeID);

    m_activeOverflowScrollProxyNodes.removeIf([removedNodeID](auto& scrollProxyNode) {
        return scrollProxyNode->overflowScrollingNodeID() == removedNodeID;
    });

    m_activePositionedNodes.removeIf([removedNodeID](auto& positionedNode) {
        return positionedNode->relatedOverflowScrollingNodes().contains(removedNodeID);
    });
}

void ScrollingTree::removeFrameHostingNode(const ScrollingTreeFrameHostingNode& node)
{
    auto hostingIdentifier = node.layerHostingContextIdentifier();
    if (!hostingIdentifier)
        return;

    // A replacement hosting node for the same frame may have registered already.
    auto it = m_hostedSubtrees.find(*hostingIdentifier);
    if (it != m_hostedSubtrees.end() && it->value.ptr() == &node)
        m_hostedSubtrees.remove(it);
}

void ScrollingTree::removeHostedSubtreesFromProcess(ProcessIdentifier processIdentifier)
{
    // Scrolling tree nodes reference the layers of the process that sent them. When that process's layers
    // are removed, any hosted subtree containing its nodes goes stale, so remove those nodes. Removing a
    // subtree also requests a full scrolling tree commit for its frame, so the process re-sends the subtree
    // along with its new layers.
    Locker locker { m_treeLock };
    for (Ref frameHostingNode : copyToVector(m_hostedSubtrees.values())) {
        if (frameHostingNode->hostsNodesFromProcess(processIdentifier))
            frameHostingNode->removeHostedChildren();
    }

    // Subtrees waiting for their hosting node have had their layers connected already, so they go stale too.
    HashSet<FrameIdentifier> unpairedFramesNeedingFullCommit;
    m_hostedSubtreesNeedingPairing.removeIf([&](auto& entry) {
        entry.value.removeAllMatching([&](auto& stateTree) {
            bool hasNodesFromProcess = std::ranges::any_of(stateTree->nodeMap().keys(), [&](auto nodeID) {
                return nodeID.processIdentifier() == processIdentifier;
            });
            if (hasNodesFromProcess)
                unpairedFramesNeedingFullCommit.add(stateTree->rootFrameIdentifier());
            return hasNodesFromProcess;
        });
        return entry.value.isEmpty();
    });

    for (auto frameID : unpairedFramesNeedingFullCommit)
        hostedSubtreeNeedsFullCommit(frameID);
}

bool ScrollingTree::commitTreeStateInternal(std::unique_ptr<ScrollingStateTree>&& scrollingStateTree, std::optional<LayerHostingContextIdentifier> hostingContextIdentifier)
{
    bool rootStateNodeChanged = scrollingStateTree->hasNewRootStateNode();

#if HAVE(RUBBER_BANDING)
    if (RefPtr rootNode = m_rootNode; rootNode && rootStateNodeChanged) {
        if (auto state = rootNode->captureRubberbandingState()) {
            LOG_WITH_STREAM(ScrollAnimations, stream << "ScrollingTree::commitTreeStateInternal - captured rubberbanding state: initialOverscroll");
            setPendingMainFrameRubberbandingState(WTF::move(state));
        } else
            setPendingMainFrameRubberbandingState(std::nullopt);
    }
#endif

    LOG(ScrollingTree, "\nScrollingTree %p commitTreeState", this);

    auto rootNode = scrollingStateTree->rootStateNode();
    CommitTreeState commitState {
        .frameId = scrollingStateTree->rootFrameIdentifier()
    };

    if (hostingContextIdentifier) {
        LOG_WITH_STREAM(Scrolling, stream << "ScrollingTree::commitTreeState - starting hosted tree commit for hosting context ID:  " << *hostingContextIdentifier);
        if (RefPtr scrollingNode = m_hostedSubtrees.get(*hostingContextIdentifier))
            commitState.frameHostingNode = WTF::move(scrollingNode);
        else {
            LOG_WITH_STREAM(Scrolling, stream << "ScrollingTree::commitTreeState - parent not present for hosted tree commit");
            // Add to hosted subtrees needing pairing since the hosting node is not in the scrolling tree yet
            m_hostedSubtreesNeedingPairing.ensure(*hostingContextIdentifier, [] {
                return Vector<std::unique_ptr<ScrollingStateTree>> { };
            }).iterator->value.append(WTF::move(scrollingStateTree));
            return true;
        }
        if (!rootNode) {
            if (RefPtr frameHostingNode = commitState.frameHostingNode)
                frameHostingNode->removeHostedChildren();
            return true;
        }
    }
    if (rootNode && !hostingContextIdentifier
        && (rootStateNodeChanged
            || rootNode->hasChangedProperty(ScrollingStateNode::Property::EventTrackingRegion)
            || rootNode->hasChangedProperty(ScrollingStateNode::Property::ScrolledContentsLayer)
            || rootNode->hasChangedProperty(ScrollingStateNode::Property::AsyncFrameOrOverflowScrollingEnabled)
            || rootNode->hasChangedProperty(ScrollingStateNode::Property::WheelEventGesturesBecomeNonBlocking)
            || rootNode->hasChangedProperty(ScrollingStateNode::Property::ScrollingPerformanceTestingEnabled)
            || rootNode->hasChangedProperty(ScrollingStateNode::Property::IsMonitoringWheelEvents)
            || rootNode->hasChangedProperty(ScrollingStateNode::Property::OverlayScrollbarsEnabled))) {
        Locker locker { m_treeStateLock };

        if (rootStateNodeChanged || rootNode->hasChangedProperty(ScrollingStateNode::Property::ScrolledContentsLayer))
            m_treeState.mainFrameScrollPosition = { };

        if (rootStateNodeChanged || rootNode->hasChangedProperty(ScrollingStateNode::Property::EventTrackingRegion))
            m_treeState.eventTrackingRegions = scrollingStateTree->rootStateNode()->eventTrackingRegions();

        if (rootStateNodeChanged || rootNode->hasChangedProperty(ScrollingStateNode::Property::AsyncFrameOrOverflowScrollingEnabled))
            m_asyncFrameOrOverflowScrollingEnabled = scrollingStateTree->rootStateNode()->asyncFrameOrOverflowScrollingEnabled();

        if (rootStateNodeChanged || rootNode->hasChangedProperty(ScrollingStateNode::Property::WheelEventGesturesBecomeNonBlocking))
            m_wheelEventGesturesBecomeNonBlocking = scrollingStateTree->rootStateNode()->wheelEventGesturesBecomeNonBlocking();

        if (rootStateNodeChanged || rootNode->hasChangedProperty(ScrollingStateNode::Property::ScrollingPerformanceTestingEnabled))
            m_scrollingPerformanceTestingEnabled = scrollingStateTree->rootStateNode()->scrollingPerformanceTestingEnabled();

        if (rootStateNodeChanged || rootNode->hasChangedProperty(ScrollingStateNode::Property::IsMonitoringWheelEvents))
            m_isMonitoringWheelEvents = scrollingStateTree->rootStateNode()->isMonitoringWheelEvents();
        
        if (rootStateNodeChanged || rootNode->hasChangedProperty(ScrollingStateNode::Property::OverlayScrollbarsEnabled))
            setOverlayScrollbarsEnabled(scrollingStateTree->rootStateNode()->overlayScrollbarsEnabled());
    }

    m_overflowRelatedNodesMap.removeIf([this, &commitState](auto& keyAndValue) {
        if (auto* scrollingNode = m_nodeMap.get(keyAndValue.key))
            return scrollingNode->frameIdentifier() == commitState.frameId;
        return false;
    });

    m_activeOverflowScrollProxyNodes.removeIf([&commitState](auto& scrollingNode) {
        return scrollingNode->frameIdentifier() == commitState.frameId;
    });

    m_activePositionedNodes.removeIf([&commitState](auto& scrollingNode) {
        return scrollingNode->frameIdentifier() == commitState.frameId;
    });

    {
        Locker locker { m_frameIDMapLock };
        auto nodesForFrame = m_nodeMapPerFrame.get(commitState.frameId);
        for (auto& nodeID : nodesForFrame)
            commitState.unvisitedNodes.add(nodeID);
    }

    bool succeeded = updateTreeFromStateNodeRecursive(rootNode.get(), commitState);
    if (!succeeded)
        return false;

    propagateSynchronousScrollingReasons(commitState.synchronousScrollingNodes);

    for (auto nodeID : commitState.unvisitedNodes) {
        LOG_WITH_STREAM(Scrolling, stream << "ScrollingTree::commitTreeState - removing unvisited node " << nodeID);
        removeNode(nodeID, commitState.frameHostingNode.get());
    }

    LOG_WITH_STREAM(ScrollingTree, stream << "committed ScrollingTree" << scrollingTreeAsText(debugScrollingStateTreeAsTextBehaviors));

    // Recursively commit subtrees that can now be attatched
    auto subtrees = WTF::move(commitState.pendingSubtreesNeedingCommit);
    for (auto& pair : borrow(subtrees)) {
        auto hostingID = pair.first;
        LOG_WITH_STREAM(Scrolling, stream << "ScrollingTree::commitTreeState - committing unparented subtrees for hosting context ID: " << hostingID);
        for (auto& subtree : borrow(pair.second))
            succeeded &= commitTreeStateInternal(WTF::move(subtree), hostingID);
    }

    didCommitTree();
    setNeedsApplyLayerPositions();

    return succeeded;
}

bool ScrollingTree::commitTreeState(std::unique_ptr<ScrollingStateTree>&& scrollingStateTree, std::optional<LayerHostingContextIdentifier> hostingContextIdentifier)
{
    SetForScope inCommitTreeState(m_inCommitTreeState, true);
    Locker locker { m_treeLock };
    return commitTreeStateInternal(WTF::move(scrollingStateTree), hostingContextIdentifier);
}

RefPtr<ScrollingTreeFrameScrollingNode> ScrollingTree::hostedRootNodeForFrame(FrameIdentifier frameID) const
{
    for (auto& frameHostingNode : borrow(m_hostedSubtrees).values()) {
        for (auto& child : frameHostingNode->children()) {
            RefPtr hostedRootNode { dynamicDowncast<ScrollingTreeFrameScrollingNode>(child) };
            if (hostedRootNode && hostedRootNode->frameIdentifier() == frameID)
                return hostedRootNode;
        }
    }
    return nullptr;
}

bool ScrollingTree::updateTreeFromStateNodeRecursive(const ScrollingStateNode* stateNode, CommitTreeState& state)
{
    if (!stateNode) {
        removeAllNodes();
        m_rootNode = nullptr;
        return true;
    }

    auto nodeID = stateNode->scrollingNodeID();
    auto parentNodeID = stateNode->parentNodeID();
    if (!parentNodeID && state.frameHostingNode && is<ScrollingStateFrameScrollingNode>(stateNode))
        parentNodeID = state.frameHostingNode->scrollingNodeID();

    RefPtr node = m_nodeMap.get(nodeID);
    if (node) {
        state.unvisitedNodes.remove(nodeID);
    } else {
        node = createScrollingTreeNode(stateNode->nodeType(), nodeID);
        if (!parentNodeID) {
            // This is the root node. Clear the node map.
            auto* frameScrollingNode = dynamicDowncast<ScrollingTreeFrameScrollingNode>(node.get());
            if (!frameScrollingNode)
                return false;
            m_rootNode = frameScrollingNode;
            removeAllNodes();
        }

        m_nodeMap.set(nodeID, *node);
        {
            Locker locker { m_frameIDMapLock };
            m_nodeMapPerFrame.ensure(state.frameId, [] { return HashSet<ScrollingNodeID> { }; }).iterator->value.add(node->scrollingNodeID());
        }
        node->setFrameIdentifier(state.frameId);
    }

    if (parentNodeID) {
        RefPtr parentNode = m_nodeMap.get(*parentNodeID);
        ASSERT_WITH_SECURITY_IMPLICATION(parentNode);
        if (parentNode) {
            Ref parent = parentNode.releaseNonNull();

            RefPtr oldParent = node->parent();
            if (oldParent)
                oldParent->removeChild(*node);

            if (oldParent != parent.ptr())
                node->setParent(parent.copyRef());

            parent->appendChild(*node);
        } else {
            removeNode(nodeID, protect(state.frameHostingNode).get());
            return true;
        }
    }

    if (!node->commitStateBeforeChildren(*stateNode))
        return false;

    // We don't want to update the children of a hosted subtree as they won't be in the state tree
    if (!node->isRootOfHostedSubtree()) {
        // Move all children into the orphanNodes map. Live ones will get added back as we recurse over children.
        for (auto& childScrollingNode : node->children()) {
            childScrollingNode->setParent(nullptr);
            state.orphanNodes.add(childScrollingNode->scrollingNodeID(), childScrollingNode.copyRef());
        }
        node->removeAllChildren();

        // Now update the children if we have any.
        for (Ref child : stateNode->children()) {
            ASSERT(child->parent().get() == stateNode);
            if (!updateTreeFromStateNodeRecursive(child.ptr(), state))
                return false;
        }
    }

    if (!node->commitStateAfterChildren(*stateNode))
        return false;

    node->didCompleteCommitForNode();

#if ENABLE(SCROLLING_THREAD)
    if (RefPtr scrollingNode = dynamicDowncast<ScrollingTreeScrollingNode>(*node); scrollingNode && !scrollingNode->synchronousScrollingReasons().isEmpty())
        state.synchronousScrollingNodes.add(nodeID);
#endif

    if (RefPtr frameHostingNode = dynamicDowncast<ScrollingTreeFrameHostingNode>(node)) {
        if (auto identifier = frameHostingNode->layerHostingContextIdentifier()) {
            if (m_hostedSubtreesNeedingPairing.contains(*identifier))
                state.pendingSubtreesNeedingCommit.append({ *identifier, m_hostedSubtreesNeedingPairing.take(*identifier) });
        }
    }

    if (RefPtr hostingNodeForCommit = state.frameHostingNode)
        hostingNodeForCommit->addHostedChild(node.releaseNonNull());

    return true;
}

void ScrollingTree::removeAllNodes()
{
    m_deferMainFrameViewportConstrainedLayerRepositioning = false;
    auto nodes = std::exchange(m_nodeMap, { });

    // Every node is going away, so no entry in the active sets can still be resolved via nodeForID().
    m_activePositionedNodes.clear();
    m_activeOverflowScrollProxyNodes.clear();

    for (auto iter : nodes)
        Ref { iter.value }->willBeDestroyed();

    m_nodeMap.clear();
    {
        Locker locker { m_frameIDMapLock };
        m_nodeMapPerFrame.clear();
    }
}

void ScrollingTree::applyLayerPositions()
{
    Locker locker { m_treeLock };

    if (!m_needsApplyLayerPositions.exchange(false))
        return;

    applyLayerPositionsInternal();
}

void ScrollingTree::applyLayerPositionsInternal()
{
    RELEASE_ASSERT(m_treeLock.isLocked());
    if (RefPtr rootNode = m_rootNode)
        applyLayerPositionsRecursive(*rootNode);
}

bool ScrollingTree::shouldDeferLayerPositionForNode(const ScrollingTreeNode& node) const
{
    if (!m_deferMainFrameViewportConstrainedLayerRepositioning)
        return false;

    bool isSticky = node.isStickyNode();
    if (!node.isFixedNode() && !isSticky)
        return false;

    for (RefPtr ancestor = node.parent(); ancestor; ancestor = ancestor->parent()) {
        if (isSticky && (ancestor->isOverflowScrollingNode() || ancestor->isOverflowScrollProxyNode()))
            return false;
        if (ancestor->isFrameScrollingNode())
            return ancestor == m_rootNode;
    }
    return false;
}

void ScrollingTree::applyLayerPositionsRecursive(ScrollingTreeNode& node)
{
    if (!shouldDeferLayerPositionForNode(node))
        node.applyLayerPositions();

    for (Ref child : node.children())
        applyLayerPositionsRecursive(child.get());
}

ScrollingTreeNode* ScrollingTree::nodeForID(std::optional<ScrollingNodeID> nodeID) const
{
    if (!nodeID)
        return nullptr;

    return m_nodeMap.get(*nodeID);
}

void ScrollingTree::notifyRelatedNodesAfterScrollPositionChange(ScrollingTreeScrollingNode& changedNode)
{
    Vector<ScrollingNodeID> additionalUpdateRoots;

    if (is<ScrollingTreeOverflowScrollingNode>(changedNode))
        additionalUpdateRoots = overflowRelatedNodes().get(changedNode.scrollingNodeID());

    notifyRelatedNodesRecursive(changedNode);

    for (auto positionedNodeID : additionalUpdateRoots) {
        if (RefPtr positionedNode = nodeForID(positionedNodeID))
            notifyRelatedNodesRecursive(*positionedNode);
    }
}

void ScrollingTree::notifyRelatedNodesRecursive(ScrollingTreeNode& node)
{
    if (!shouldDeferLayerPositionForNode(node))
        node.applyLayerPositions();

    for (Ref child : node.children()) {
        // Never need to cross frame boundaries, since scroll layer adjustments are isolated to each document.
        if (is<ScrollingTreeFrameScrollingNode>(child))
            continue;

        notifyRelatedNodesRecursive(child.get());
    }
}

std::optional<ScrollingNodeID> ScrollingTree::latchedNodeID() const
{
    return m_latchingController.latchedNodeID();
}

bool ScrollingTree::isLatchedToUnscrollableRoot() const
{
    return m_latchingController.isLatchedToUnscrollableRoot();
}

void ScrollingTree::clearLatchedNode()
{
    m_latchingController.clearLatchedNode();
}

FloatBoxExtent ScrollingTree::mainFrameObscuredContentInsets() const
{
    Locker locker { m_treeStateLock };
    if (auto* rootNode = m_rootNode.get())
        return rootNode->obscuredContentInsets();
    return { };
}

FloatPoint ScrollingTree::mainFrameScrollPosition() const
{
    Locker locker { m_treeStateLock };
    return m_rootNode ? m_rootNode->currentScrollPosition() : FloatPoint { };
}

void ScrollingTree::setMainFrameScrollPosition(FloatPoint position)
{
    Locker locker { m_treeStateLock };
    m_treeState.mainFrameScrollPosition = position;
}

OverscrollBehavior ScrollingTree::mainFrameHorizontalOverscrollBehavior() const
{
    Locker locker { m_treeLock };
    return m_rootNode ? m_rootNode->horizontalOverscrollBehavior() : OverscrollBehavior::Auto;
}


ScrollbarWidth ScrollingTree::mainFrameScrollbarWidth() const
{
    Locker locker { m_treeLock };
    return m_rootNode ? m_rootNode->scrollbarWidthStyle() : ScrollbarWidth::Auto;
}

std::optional<ScrollbarColor> ScrollingTree::mainFrameScrollbarColor() const
{
    Locker locker { m_treeLock };
    return m_rootNode ? m_rootNode->scrollbarColorStyle() : std::nullopt;
}

OverscrollBehavior ScrollingTree::mainFrameVerticalOverscrollBehavior() const
{
    Locker locker { m_treeLock };
    return m_rootNode ? m_rootNode->verticalOverscrollBehavior() : OverscrollBehavior::Auto;
}

ScrollAxisLock ScrollingTree::mainFrameScrollAxisLock() const
{
    Locker locker { m_treeLock };
    return m_rootNode ? m_rootNode->scrollAxisLock() : ScrollAxisLock::Auto;
}

IntPoint ScrollingTree::mainFrameScrollOrigin() const
{
    Locker locker { m_treeLock };
    return m_rootNode ? m_rootNode->scrollOrigin() : IntPoint();
}

int ScrollingTree::mainFrameHeaderHeight() const
{
    Locker locker { m_treeLock };
    return m_rootNode ? m_rootNode->headerHeight() : 0;
}

int ScrollingTree::mainFrameFooterHeight() const
{
    Locker locker { m_treeLock };
    return m_rootNode ? m_rootNode->footerHeight() : 0;
}

float ScrollingTree::mainFrameScaleFactor() const
{
    Locker locker { m_treeLock };
    return m_rootNode ? m_rootNode->frameScaleFactor() : 1;
}

void ScrollingTree::setMainFrameDelegatedPageScaleFactor(float scale)
{
    Locker locker { m_treeLock };
    RefPtr rootNode = m_rootNode;
    if (!rootNode || rootNode->delegatedPageScaleFactor() == scale)
        return;

    // As in mainFrameViewportChangedViaDelegatedScrolling().
    assertIsHeld(rootNode->scrollingTree()->treeLock());

    rootNode->setDelegatedPageScaleFactor(scale);
    rootNode->repositionLayersForDelegatedScaleChange();
}

FloatSize ScrollingTree::totalContentsSize() const
{
    Locker locker { m_treeLock };
    return m_rootNode ? m_rootNode->totalContentsSize() : FloatSize();
}

FloatRect ScrollingTree::layoutViewport() const
{
    Locker locker { m_treeLock };
    return m_rootNode ? m_rootNode->layoutViewport() : FloatRect();
}

FloatSize ScrollingTree::mainFrameSizeForVisibleContent() const
{
    Locker locker { m_treeLock };
    RefPtr rootNode = m_rootNode;
    return rootNode ? rootNode->sizeForVisibleContent() : FloatSize();
}

void ScrollingTree::viewWillStartLiveResize()
{
    Locker locker { m_treeLock };
    if (RefPtr rootNode = m_rootNode)
        rootNode->viewWillStartLiveResize();
}

void ScrollingTree::viewWillEndLiveResize()
{
    Locker locker { m_treeLock };
    if (RefPtr rootNode = m_rootNode)
        rootNode->viewWillEndLiveResize();
}

void ScrollingTree::viewSizeDidChange()
{
    Locker locker { m_treeLock };
    if (RefPtr rootNode = m_rootNode)
        rootNode->viewSizeDidChange();
}

void ScrollingTree::setGestureState(std::optional<WheelScrollGestureState> gestureState)
{
    Locker locker { m_treeStateLock };
    m_treeState.gestureState = gestureState;
}

std::optional<WheelScrollGestureState> ScrollingTree::gestureState()
{
    Locker locker { m_treeStateLock };
    return m_treeState.gestureState;
}

TrackingType ScrollingTree::eventTrackingTypeForPoint(EventTrackingRegions::EventType eventType, IntPoint p)
{
    Locker locker { m_treeStateLock };
    return m_treeState.eventTrackingRegions.trackingTypeForPoint(eventType, p);
}

#if ENABLE(COORDINATED_TOUCH_EVENTS)
std::optional<FloatSize> ScrollingTree::mainFrameScrollOffset() const
{
    RefPtr rootNode = m_rootNode;
    if (!rootNode)
        return { };
    Locker locker { m_treeStateLock };
    return rootNode->viewToContentsOffset(m_treeState.mainFrameScrollPosition);
}
#endif

WebCore::RectEdges<bool> ScrollingTree::pinnedStateIncludingAncestorsAtPoint(FloatPoint viewPoint)
{
    RefPtr rootNode = m_rootNode;
    if (!rootNode)
        return false;

    FloatPoint position;
    {
        Locker locker { m_treeStateLock };
        position = rootNode->viewToContentsPoint(viewPoint, m_treeState.mainFrameScrollPosition);
    }

    HitTestLocker hitTestLocker { *this };

    WebCore::RectEdges<bool> pinnedState = { true, true, true, true };

    RefPtr node = scrollingNodeForPoint(position);
    while (node) {
        if (RefPtr scrollingNode = dynamicDowncast<ScrollingTreeScrollingNode>(*node))
            pinnedState &= scrollingNode->edgePinnedState();

        if (RefPtr scrollProxyNode = dynamicDowncast<ScrollingTreeOverflowScrollProxyNode>(*node)) {
            if (RefPtr relatedNode = nodeForID(scrollProxyNode->overflowScrollingNodeID())) {
                node = WTF::move(relatedNode);
                continue;
            }
        }

        node = node->parent();
    }

    return pinnedState;
}

// Can be called from the main thread.
bool ScrollingTree::isRubberBandInProgressForNode(std::optional<ScrollingNodeID> nodeID)
{
    if (!nodeID)
        return false;

    Locker locker { m_treeStateLock };
    return m_treeState.nodesWithActiveRubberBanding.contains(*nodeID);
}

void ScrollingTree::setRubberBandingInProgressForNode(ScrollingNodeID nodeID, bool isRubberBanding)
{
    Locker locker { m_treeStateLock };
    if (isRubberBanding)
        m_treeState.nodesWithActiveRubberBanding.add(nodeID);
    else
        m_treeState.nodesWithActiveRubberBanding.remove(nodeID);
}

#if HAVE(RUBBER_BANDING)
void ScrollingTree::setPendingMainFrameRubberbandingState(std::optional<RubberbandingState>&& state)
{
    m_pendingMainFrameRubberbandingState = WTF::move(state);
}

std::optional<RubberbandingState> ScrollingTree::takePendingMainFrameRubberbandingState()
{
    return std::exchange(m_pendingMainFrameRubberbandingState, std::nullopt);
}
#endif

// Can be called from the main thread.
bool ScrollingTree::isUserScrollInProgressForNode(std::optional<ScrollingNodeID> nodeID)
{
    if (!nodeID)
        return false;

    Locker locker { m_treeStateLock };
    return m_treeState.nodesWithActiveUserScrolls.contains(*nodeID);
}
    
void ScrollingTree::setUserScrollInProgressForNode(ScrollingNodeID nodeID, bool isScrolling)
{
    Locker locker { m_treeStateLock };
    if (isScrolling) {
        m_treeState.nodesWithActiveUserScrolls.add(nodeID);
        scrollingTreeNodeWillStartScroll(nodeID);
    } else {
        m_treeState.nodesWithActiveUserScrolls.remove(nodeID);
        scrollingTreeNodeDidEndScroll(nodeID);
    }
}

void ScrollingTree::clearNodesWithUserScrollInProgress()
{
    Locker locker { m_treeStateLock };
    m_treeState.nodesWithActiveUserScrolls.clear();
}

// Can be called from the main thread.
bool ScrollingTree::isScrollSnapInProgressForNode(std::optional<ScrollingNodeID> nodeID)
{
    if (!nodeID)
        return false;

    Locker locker { m_treeStateLock };
    return m_treeState.nodesWithActiveScrollSnap.contains(*nodeID);
}

void ScrollingTree::setNodeScrollSnapInProgress(ScrollingNodeID nodeID, bool isScrollSnapping)
{
    Locker locker { m_treeStateLock };

    if (isScrollSnapping) {
        if (m_treeState.nodesWithActiveScrollSnap.add(nodeID).isNewEntry)
            scrollingTreeNodeDidBeginScrollSnapping(nodeID);
    } else {
        if (m_treeState.nodesWithActiveScrollSnap.remove(nodeID))
            scrollingTreeNodeDidEndScrollSnapping(nodeID);
    }
}

bool ScrollingTree::isScrollAnimationInProgressForNode(std::optional<ScrollingNodeID> nodeID)
{
    if (!nodeID)
        return false;

    Locker locker { m_treeStateLock };
    return m_treeState.nodesWithActiveScrollAnimations.contains(*nodeID);
}

void ScrollingTree::setScrollAnimationInProgressForNode(std::optional<ScrollingNodeID> nodeID, bool isScrollAnimationInProgress)
{
    if (!nodeID)
        return;

    Locker locker { m_treeStateLock };
    
    bool hadAnyAnimatedScrollingNodes = !m_treeState.nodesWithActiveScrollAnimations.isEmpty();
    
    if (isScrollAnimationInProgress)
        m_treeState.nodesWithActiveScrollAnimations.add(*nodeID);
    else
        m_treeState.nodesWithActiveScrollAnimations.remove(*nodeID);

    bool hasAnyAnimatedScrollingNodes = !m_treeState.nodesWithActiveScrollAnimations.isEmpty();
    if (hasAnyAnimatedScrollingNodes != hadAnyAnimatedScrollingNodes)
        hasNodeWithAnimatedScrollChanged(hasAnyAnimatedScrollingNodes);
}

bool ScrollingTree::hasNodeWithActiveScrollAnimations()
{
    Locker locker { m_treeStateLock };
    return !m_treeState.nodesWithActiveScrollAnimations.isEmpty();
}

HashSet<ScrollingNodeID> ScrollingTree::nodesWithActiveScrollAnimations()
{
    Locker locker { m_treeStateLock };
    return m_treeState.nodesWithActiveScrollAnimations;
}

void ScrollingTree::serviceScrollAnimations(MonotonicTime currentTime)
{
    for (auto nodeID : nodesWithActiveScrollAnimations()) {
        RefPtr targetNode = dynamicDowncast<ScrollingTreeScrollingNode>(nodeForID(nodeID));
        if (!targetNode)
            continue;
        targetNode->serviceScrollAnimation(currentTime);
    }
}

void ScrollingTree::setMainFramePinnedState(RectEdges<bool> edgePinningState)
{
    Locker locker { m_swipeStateLock };

    m_swipeState.mainFramePinnedState = edgePinningState;
}

void ScrollingTree::setClientAllowedMainFrameRubberBandableEdges(RectEdges<RubberBandingBehavior> clientAllowedRubberBandableEdges)
{
    Locker locker { m_swipeStateLock };

    m_swipeState.clientAllowedRubberBandableEdges = clientAllowedRubberBandableEdges;
}

RubberBandingBehavior ScrollingTree::clientAllowsMainFrameRubberBandingOnSide(BoxSide side)
{
    Locker locker { m_swipeStateLock };
    return m_swipeState.clientAllowedRubberBandableEdges.at(side);
}

void ScrollingTree::addPendingScrollUpdateInternal(ScrollUpdate&& update)
{
    Locker locker { m_pendingScrollUpdatesLock };
    for (auto& existingUpdate : borrow(m_pendingScrollUpdates)) {
        if (existingUpdate.canMerge(update)) {
            existingUpdate.merge(WTF::move(update));
            return;
        }
    }

    m_pendingScrollUpdates.append(WTF::move(update));
}

void ScrollingTree::addPendingScrollUpdate(ScrollUpdate&& update)
{
    addPendingScrollUpdateInternal(WTF::move(update));
    didAddPendingScrollUpdate();
}

Vector<ScrollUpdate> ScrollingTree::takePendingScrollUpdates()
{
    Locker locker { m_pendingScrollUpdatesLock };
    return std::exchange(m_pendingScrollUpdates, { });
}

bool ScrollingTree::hasPendingScrollUpdates()
{
    Locker locker { m_pendingScrollUpdatesLock };
    return m_pendingScrollUpdates.size();
}

// Can be called from the main thread.
void ScrollingTree::setScrollPinningBehavior(ScrollPinningBehavior pinning)
{
    Locker locker { m_swipeStateLock };
    
    m_swipeState.scrollPinningBehavior = pinning;
}

ScrollPinningBehavior ScrollingTree::scrollPinningBehavior()
{
    Locker locker { m_swipeStateLock };
    
    return m_swipeState.scrollPinningBehavior;
}

bool ScrollingTree::willWheelEventStartSwipeGesture(const PlatformWheelEvent& wheelEvent)
{
    if (wheelEvent.phase() != PlatformWheelEventPhase::Began)
        return false;

    Locker locker { m_swipeStateLock };

    if (wheelEvent.deltaX() > 0 && m_swipeState.mainFramePinnedState.left() && m_swipeState.clientAllowedRubberBandableEdges.left() == RubberBandingBehavior::Never)
        return true;
    if (wheelEvent.deltaX() < 0 && m_swipeState.mainFramePinnedState.right() && m_swipeState.clientAllowedRubberBandableEdges.right() == RubberBandingBehavior::Never)
        return true;
    if (wheelEvent.deltaY() > 0 && m_swipeState.mainFramePinnedState.top() && m_swipeState.clientAllowedRubberBandableEdges.top() == RubberBandingBehavior::Never)
        return true;
    if (wheelEvent.deltaY() < 0 && m_swipeState.mainFramePinnedState.bottom() && m_swipeState.clientAllowedRubberBandableEdges.bottom() == RubberBandingBehavior::Never)
        return true;

    return false;
}

void ScrollingTree::scrollBySimulatingWheelEventForTesting(ScrollingNodeID nodeID, FloatSize delta)
{
    Locker locker { m_treeLock };

    if (RefPtr node = dynamicDowncast<ScrollingTreeScrollingNode>(nodeForID(nodeID)))
        node->scrollBy(delta);
}

void ScrollingTree::windowScreenDidChange(PlatformDisplayID displayID, std::optional<FramesPerSecond> nominalFramesPerSecond)
{
    Locker locker { m_treeStateLock };
    m_treeState.displayID = displayID;
    m_treeState.nominalFramesPerSecond = nominalFramesPerSecond;
}

PlatformDisplayID ScrollingTree::displayID()
{
    Locker locker { m_treeStateLock };
    return m_treeState.displayID;
}

bool ScrollingTree::hasRecentActivity()
{
    return hasProcessedWheelEventsRecently() || hasNodeWithActiveScrollAnimations();
}

bool ScrollingTree::hasProcessedWheelEventsRecently()
{
    Locker locker { m_lastWheelEventTimeLock };
    constexpr auto activityInterval = 50_ms; // Duration of a few frames so that we stay active for sequence of wheel events.
    
    return (MonotonicTime::now() - m_lastWheelEventTime) < activityInterval;
}

void ScrollingTree::willProcessWheelEvent()
{
    Locker locker { m_lastWheelEventTimeLock };
    m_lastWheelEventTime = MonotonicTime::now();
}

std::optional<FramesPerSecond> ScrollingTree::nominalFramesPerSecond()
{
    Locker locker { m_treeStateLock };
    return m_treeState.nominalFramesPerSecond;
}

bool ScrollingTree::overlayScrollbarsEnabled()
{
    Locker locker { m_treeStateLock };
    return m_overlayScrollbarsEnabled;
}

Seconds ScrollingTree::frameDuration()
{
    auto displayFPS = nominalFramesPerSecond().value_or(FullSpeedFramesPerSecond);
    return 1_s / (double)displayFPS;
}

Seconds ScrollingTree::maxAllowableRenderingUpdateDurationForSynchronization()
{
    constexpr double allowableFrameFraction = 0.5;
    return allowableFrameFraction * frameDuration();
}

void ScrollingTree::addScrollingNodeToHostedSubtreeMap(LayerHostingContextIdentifier identifier, Ref<ScrollingTreeFrameHostingNode> node)
{
    m_hostedSubtrees.set(identifier, node);
}

std::optional<FrameIdentifier> ScrollingTree::frameIDForScrollingNodeID(ScrollingNodeID scrollingNodeID)
{
    Locker locker { m_frameIDMapLock };

    for (auto& pair : m_nodeMapPerFrame) {
        if (pair.value.contains(scrollingNodeID))
            return pair.key;
    }
    return std::nullopt;
}

String ScrollingTree::scrollingTreeAsText(OptionSet<ScrollingStateTreeAsTextBehavior> behavior)
{
    TextStream ts(TextStream::LineMode::MultipleLine);

    {
        TextStream::GroupScope scope(ts);
        ts << "scrolling tree"_s;

        Locker locker { m_treeStateLock };

        if (auto latchedNodeID = m_latchingController.latchedNodeID())
            ts.dumpProperty("latched node"_s, latchedNodeID.value());

        if (!m_treeState.mainFrameScrollPosition.isZero())
            ts.dumpProperty("main frame scroll position"_s, m_treeState.mainFrameScrollPosition);
        
        if (RefPtr rootNode = m_rootNode) {
            TextStream::GroupScope scope(ts);
            rootNode->dump(ts, behavior | ScrollingStateTreeAsTextBehavior::IncludeLayerPositions);
        }
        
        if (behavior & ScrollingStateTreeAsTextBehavior::IncludeNodeIDs) {
            if (!m_overflowRelatedNodesMap.isEmpty()) {
                TextStream::GroupScope scope(ts);
                ts << "overflow related nodes"_s;
                {
                    TextStream::IndentScope indentScope(ts);
                    for (auto& it : borrow(m_overflowRelatedNodesMap))
                        ts << '\n' << indent << it.key << " -> "_s << it.value;
                }
            }

            if (!m_activeOverflowScrollProxyNodes.isEmpty()) {
                TextStream::GroupScope scope(ts);
                ts << "overflow scroll proxy nodes"_s;
                {
                    TextStream::IndentScope indentScope(ts);
                    for (auto& node : m_activeOverflowScrollProxyNodes)
                        ts << '\n' << indent << node->scrollingNodeID();
                }
            }

            if (!m_activePositionedNodes.isEmpty()) {
                TextStream::GroupScope scope(ts);
                ts << "active positioned nodes"_s;
                {
                    TextStream::IndentScope indentScope(ts);
                    for (const auto& node : m_activePositionedNodes)
                        ts << '\n' << indent << node->scrollingNodeID();
                }
            }
        }
    }
    return ts.release();
}

float ScrollingTree::rubberbandHyperbolicCoefficientForTesting()
{
    RefPtr rootNode = m_rootNode;
    return rootNode ? rootNode->rubberbandHyperbolicCoefficientForTesting() : 0;
}

bool ScrollingTree::hasFixedOrSticky() const
{
    return !m_fixedOrStickyNodes.computeIsEmpty();
}

void ScrollingTree::fixedOrStickyNodeAdded(ScrollingTreeNode& node)
{
    m_fixedOrStickyNodes.add(node);
}

} // namespace WebCore

#endif // ENABLE(ASYNC_SCROLLING)
