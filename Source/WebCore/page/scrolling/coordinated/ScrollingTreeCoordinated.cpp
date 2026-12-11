/*
 * Copyright (C) 2018, 2024 Igalia S.L.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions
 * are met:
 *
 * 1. Redistributions of source code must retain the above copyright
 *    notice, this list of conditions and the following disclaimer.
 * 2. Redistributions in binary form must reproduce the above
 *    copyright notice, this list of conditions and the following
 *    disclaimer in the documentation and/or other materials provided
 *    with the distribution.
 *
 * THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS
 * "AS IS" AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT
 * LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR
 * A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT
 * HOLDER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL,
 * SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT
 * LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE,
 * DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY
 * THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
 * OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

#include "config.h"
#include "ScrollingTreeCoordinated.h"

#if ENABLE(ASYNC_SCROLLING) && USE(COORDINATED_GRAPHICS)
#include "AsyncScrollingCoordinator.h"
#include "CoordinatedPlatformLayer.h"
#include "PlatformTouchEvent.h"
#include "ScrollingThread.h"
#include "ScrollingTreeFixedNodeCoordinated.h"
#include "ScrollingTreeFrameHostingNode.h"
#include "ScrollingTreeFrameScrollingNodeCoordinated.h"
#include "ScrollingTreeOverflowScrollProxyNodeCoordinated.h"
#include "ScrollingTreeOverflowScrollingNodeCoordinated.h"
#include "ScrollingTreePositionedNodeCoordinated.h"
#include "ScrollingTreeStickyNodeCoordinated.h"
#include <ranges>

namespace WebCore {

Ref<ScrollingTreeCoordinated> ScrollingTreeCoordinated::create(AsyncScrollingCoordinator& scrollingCoordinator)
{
    return adoptRef(*new ScrollingTreeCoordinated(scrollingCoordinator));
}

ScrollingTreeCoordinated::ScrollingTreeCoordinated(AsyncScrollingCoordinator& scrollingCoordinator)
    : ThreadedScrollingTree(scrollingCoordinator)
{
}

Ref<ScrollingTreeNode> ScrollingTreeCoordinated::createScrollingTreeNode(ScrollingNodeType nodeType, ScrollingNodeID nodeID)
{
    switch (nodeType) {
    case ScrollingNodeType::MainFrame:
    case ScrollingNodeType::Subframe:
        return ScrollingTreeFrameScrollingNodeCoordinated::create(*this, nodeType, nodeID);
    case ScrollingNodeType::FrameHosting:
        return ScrollingTreeFrameHostingNode::create(*this, nodeID);
    case ScrollingNodeType::Overflow:
        return ScrollingTreeOverflowScrollingNodeCoordinated::create(*this, nodeID);
    case ScrollingNodeType::OverflowProxy:
        return ScrollingTreeOverflowScrollProxyNodeCoordinated::create(*this, nodeID);
    case ScrollingNodeType::Fixed:
        return ScrollingTreeFixedNodeCoordinated::create(*this, nodeID);
    case ScrollingNodeType::Sticky:
        return ScrollingTreeStickyNodeCoordinated::create(*this, nodeID);
    case ScrollingNodeType::Positioned:
        return ScrollingTreePositionedNodeCoordinated::create(*this, nodeID);
    case ScrollingNodeType::PluginScrolling:
    case ScrollingNodeType::PluginHosting:
        RELEASE_ASSERT_NOT_REACHED();
    }

    RELEASE_ASSERT_NOT_REACHED();
}

void ScrollingTreeCoordinated::disallowLayerPositionUpdates()
{
    ASSERT(isMainThread());

    // The scrolling thread only updates the layers in applyLayerPositionsInternal(), with m_treeLock held, so once
    // the flag is cleared, the layers are no longer used by tasks or timers that run on the scrolling thread after this.
    Locker locker { m_treeLock };
    m_canApplyLayerPositions = false;
}

void ScrollingTreeCoordinated::applyLayerPositionsInternal()
{
    assertIsHeld(m_treeLock);
    if (!m_canApplyLayerPositions)
        return;

    auto* rootScrollingNode = rootNode();
    if (!rootScrollingNode)
        return;

    ThreadedScrollingTree::applyLayerPositionsInternal();

    if (RefPtr rootContentsLayer = static_cast<ScrollingTreeFrameScrollingNodeCoordinated*>(rootScrollingNode)->rootContentsLayer())
        rootContentsLayer->didApplyLayerScrollingPositions();
}

void ScrollingTreeCoordinated::didCompleteRenderingUpdate()
{
    // If there's a composition requested or ongoing, wait for didCompletePlatformRenderingUpdate() that will be
    // called once the composiiton finishes.
    if (auto* rootScrollingNode = rootNode()) {
        RefPtr rootContentsLayer = static_cast<ScrollingTreeFrameScrollingNodeCoordinated*>(rootScrollingNode)->rootContentsLayer();
        if (rootContentsLayer && rootContentsLayer->isCompositionRequiredOrOngoing())
            return;
    }

    renderingUpdateComplete();
}

void ScrollingTreeCoordinated::didCompletePlatformRenderingUpdate()
{
    renderingUpdateComplete();
}

using LayerAndPoint = std::pair<Ref<CoordinatedPlatformLayer>, FloatPoint>;

static void collectDescendantLayersAtPoint(Vector<LayerAndPoint, 16>& layersAtPoint, const Ref<CoordinatedPlatformLayer>& parent, const FloatPoint& point, NOESCAPE const std::function<bool(const Ref<CoordinatedPlatformLayer>&, const FloatPoint&)>& transformedPointFunction)
{
    Vector<Ref<CoordinatedPlatformLayer>> children;
    FloatPoint parentBoundsOrigin;
    {
        Locker parentLocker { parent->lock() };

        if (parent->masksToBounds() && !parent->bounds().contains(point))
            return;

        if (RefPtr mask = parent->mask()) {
            Locker maskLocker { mask->lock() };
            if (!mask->bounds().contains(point))
                return;
        }

        children = parent->children();
        parentBoundsOrigin = parent->effectiveBoundsOriginForScrolling();
    }

    for (auto& layer : children) {
        FloatPoint transformedPoint;
        bool handlesEvent;
        bool hasChildren;
        {
            Locker layerLocker { layer->lock() };

            if (!layer->transform().isInvertible())
                continue;

            float originX = layer->anchorPoint().x() * layer->size().width();
            float originY = layer->anchorPoint().y() * layer->size().height();
            auto position = layer->effectivePositionForScrolling();

            auto transform = TransformationMatrix()
                .translate3d(originX + position.x() - parentBoundsOrigin.x(), originY + position.y() - parentBoundsOrigin.y(), layer->anchorPoint().z())
                .multiply(layer->transform())
                .translate3d(-originX, -originY, -layer->anchorPoint().z())
                .inverse()
                .value();

            transformedPoint = transform.projectPoint(point);

            handlesEvent = [&] {
                assertIsHeld(layer->lock());
                if (layer->bounds().isEmpty())
                    return false;
                if (!layer->bounds().contains(transformedPoint))
                    return false;
                if (transformedPointFunction)
                    return transformedPointFunction(layer, transformedPoint);
                return true;
            }();

            hasChildren = !layer->children().isEmpty();
        }

        if (handlesEvent)
            layersAtPoint.append({ layer, transformedPoint });

        if (hasChildren)
            collectDescendantLayersAtPoint(layersAtPoint, layer, transformedPoint, transformedPointFunction);
    }
}

static bool layerEventRegionContainsPoint(const Ref<CoordinatedPlatformLayer>& layer, const FloatPoint& localPoint)
{
    assertIsHeld(layer->lock());
    // Scrolling changes boundsOrigin on the scroll container layer, but we computed its event region ignoring scroll position, so factor out bounds origin.
    auto originRelativePoint = localPoint - toFloatSize(layer->effectiveBoundsOriginForScrolling());
    return layer->eventRegion().contains(roundedIntPoint(originRelativePoint));
}

static Vector<LayerAndPoint, 16> layersAtPointToCheckForScrolling(const Ref<CoordinatedPlatformLayer>& parent, const FloatPoint& point, bool& hasAnyNonInteractiveScrollingLayers)
{
    Vector<LayerAndPoint, 16> layersAtPoint;
    collectDescendantLayersAtPoint(layersAtPoint, parent, point, [&] (auto layer, auto transformedPoint) {
        assertIsHeld(layer->lock());
        if (layerEventRegionContainsPoint(layer, transformedPoint))
            return true;
        if (layer->scrollingNodeID()) {
            hasAnyNonInteractiveScrollingLayers = true;
            return true;
        }
        return false;
    });
    // Hit-test front to back.
    layersAtPoint.reverse();
    return layersAtPoint;
}

static bool isScrolledBy(const ScrollingTree& tree, ScrollingNodeID scrollingNodeID, const RefPtr<CoordinatedPlatformLayer>& hitLayer)
{
    for (auto layer = hitLayer; layer;) {
        Locker layerLocker { layer->lock() };

        auto nodeID = layer->scrollingNodeID();
        if (nodeID == scrollingNodeID)
            return true;

        RefPtr scrollingNode = tree.nodeForID(nodeID);
        if (RefPtr proxyNode = dynamicDowncast<ScrollingTreeOverflowScrollProxyNode>(scrollingNode)) {
            auto actingOverflowScrollingNodeID = proxyNode->overflowScrollingNodeID();
            if (actingOverflowScrollingNodeID == scrollingNodeID)
                return true;
        }

        if (RefPtr positionedNode = dynamicDowncast<ScrollingTreePositionedNode>(scrollingNode)) {
            if (positionedNode->relatedOverflowScrollingNodes().contains(scrollingNodeID))
                return false;
        }

        layer = layer->parent();
    }

    return false;
}

RefPtr<ScrollingTreeNode> ScrollingTreeCoordinated::scrollingNodeForPoint(FloatPoint point)
{
    RefPtr rootScrollingNode = rootNode();
    if (!rootScrollingNode)
        return nullptr;

    Locker locker { m_layerHitTestMutex };

    RefPtr rootContentsLayer = static_cast<ScrollingTreeFrameScrollingNodeCoordinated*>(rootScrollingNode.get())->rootContentsLayer();
    if (!rootContentsLayer)
        return nullptr;

    FloatPoint scrollOrigin = rootScrollingNode->scrollOrigin();
    auto pointInContentsLayer = point;
    pointInContentsLayer.moveBy(scrollOrigin);

    bool hasAnyNonInteractiveScrollingLayers = false;
    auto layersAtPoint = layersAtPointToCheckForScrolling(*rootContentsLayer, pointInContentsLayer, hasAnyNonInteractiveScrollingLayers);

    RefPtr<CoordinatedPlatformLayer> frontmostInteractiveLayer;
    for (size_t i = 0; i < layersAtPoint.size(); ++i) {
        auto [layer, transformedPoint] = layersAtPoint[i];

        {
            Locker layerLocker { layer->lock() };
            if (!layerEventRegionContainsPoint(layer, transformedPoint))
                continue;
        }

        if (!frontmostInteractiveLayer)
            frontmostInteractiveLayer = layer.get();

        auto scrollingNodeForLayer = [&] (auto layer, auto point) -> RefPtr<ScrollingTreeNode> {
            UNUSED_PARAM(point);
            std::optional<ScrollingNodeID> nodeID;
            {
                Locker layerLocker { layer->lock() };
                nodeID = layer->scrollingNodeID();
            }
            RefPtr scrollingNode = nodeForID(nodeID);
            if (!is<ScrollingTreeScrollingNode>(scrollingNode))
                return nullptr;
            ASSERT(frontmostInteractiveLayer);
            if (isScrolledBy(*this, *nodeID, frontmostInteractiveLayer.get()))
                return scrollingNode;
            return nullptr;
        };

        if (RefPtr scrollingNode = scrollingNodeForLayer(layer, transformedPoint))
            return scrollingNode;

        // This layer may be scrolled by some other layer further back which may itself be non-interactive.
        if (hasAnyNonInteractiveScrollingLayers) {
            for (size_t j = i + 1; j < layersAtPoint.size(); ++j) {
                auto [behindLayer, behindPoint] = layersAtPoint[j];
                if (RefPtr scrollingNode = scrollingNodeForLayer(behindLayer, behindPoint))
                    return scrollingNode;
            }
        }
        // FIXME: Hit-test scroll indicator layers.
    }

    return rootScrollingNode;
}

#if HAVE(DISPLAY_LINK)
void ScrollingTreeCoordinated::hasNodeWithAnimatedScrollChanged(bool hasNodeWithAnimatedScroll)
{
    ASSERT(ScrollingThread::isCurrentThread());

    if (hasNodeWithAnimatedScroll)
        didScheduleRenderingUpdate();

    RefPtr scrollingCoordinator = m_scrollingCoordinator;
    if (!scrollingCoordinator)
        return;
    scrollingCoordinator->hasNodeWithAnimatedScrollChanged(hasNodeWithAnimatedScroll);
}
#endif

#if ENABLE(WHEEL_EVENT_REGIONS)
OptionSet<EventListenerRegionType> ScrollingTreeCoordinated::eventListenerRegionTypesForPoint(FloatPoint point) const
{
    RefPtr rootScrollingNode = rootNode();
    if (!rootScrollingNode)
        return { };

    Locker locker { m_layerHitTestMutex };

    RefPtr rootContentsLayer = static_cast<ScrollingTreeFrameScrollingNodeCoordinated*>(rootScrollingNode.get())->rootContentsLayer();
    if (!rootContentsLayer)
        return { };

    Vector<LayerAndPoint, 16> layersAtPoint;
    collectDescendantLayersAtPoint(layersAtPoint, *rootContentsLayer, point, [&] (auto layer, auto transformedPoint) {
        assertIsHeld(layer->lock());
        return layerEventRegionContainsPoint(layer, transformedPoint);
    });

    if (layersAtPoint.isEmpty())
        return { };

    auto [hitLayer, transformedPoint] = layersAtPoint.last();

    Locker hitLayerLocker { hitLayer->lock() };
    return hitLayer->eventRegion().eventListenerRegionTypesForPoint(roundedIntPoint(transformedPoint));
}
#endif

#if ENABLE(COORDINATED_TOUCH_EVENTS)
static std::optional<LayerAndPoint> findLayerOfEventRegionAtPoint(const ScrollingTreeCoordinated& scrollingTree, FloatPoint point)
{
    RefPtr rootScrollingNode = scrollingTree.rootNode();
    if (!rootScrollingNode)
        return { };

    ScrollingTree::HitTestLocker hitTestLocker(const_cast<ScrollingTreeCoordinated&>(scrollingTree));

    RefPtr rootContentsLayer = static_cast<ScrollingTreeFrameScrollingNodeCoordinated*>(rootScrollingNode.get())->rootContentsLayer();
    if (!rootContentsLayer)
        return { };

    Vector<LayerAndPoint, 16> layersAtPoint;
    collectDescendantLayersAtPoint(layersAtPoint, *rootContentsLayer, point, [&](auto layer, auto transformedPoint) {
        assertIsHeld(layer->lock());
        return layerEventRegionContainsPoint(layer, transformedPoint);
    });

    if (layersAtPoint.isEmpty())
        return { };

    return layersAtPoint.last();
}

static TrackingType mergeTrackingTypes(TrackingType a, TrackingType b)
{
    if (static_cast<uintptr_t>(b) > static_cast<uintptr_t>(a))
        return b;
    return a;
}

#if ENABLE(TOUCH_ACTION_REGIONS)
// Returns the touch actions that both sets allow. Like Chromium, a touch sequence only allows
// what the touch actions at the points of all of its touches allow.
static OptionSet<TouchAction> intersectTouchActions(OptionSet<TouchAction> a, OptionSet<TouchAction> b)
{
    if (a.contains(TouchAction::Auto))
        return b;
    if (b.contains(TouchAction::Auto))
        return a;
    if (a.contains(TouchAction::Manipulation) && b.contains(TouchAction::Manipulation))
        return { TouchAction::Manipulation };

    auto expand = [](OptionSet<TouchAction> touchActions) {
        if (touchActions.contains(TouchAction::Manipulation))
            return OptionSet<TouchAction> { TouchAction::PanX, TouchAction::PanY, TouchAction::PinchZoom };
        return touchActions - TouchAction::None;
    };
    auto result = expand(a) & expand(b);
    if (result.isEmpty())
        return { TouchAction::None };
    return result;
}
#endif

auto ScrollingTreeCoordinated::trackTouchEvent(const PlatformTouchEvent& event) -> TouchEventTrackingResult
{
    auto offset = mainFrameScrollOffset();
    if (!offset)
        return { };

    for (auto& touchPoint : event.touchPoints()) {
        if (touchPoint.state() != PlatformTouchPoint::State::TouchPressed)
            continue;

        FloatPoint location { touchPoint.pos() };
        location.move(*offset);

        auto layerAndPoint = findLayerOfEventRegionAtPoint(*this, location);
        if (!layerAndPoint)
            continue;

        Locker layerLocker { layerAndPoint->first->lock() };
        auto& eventRegion = layerAndPoint->first->eventRegion();

#if ENABLE(TOUCH_ACTION_REGIONS)
        m_touchEventTracking.touchActions = intersectTouchActions(m_touchEventTracking.touchActions, eventRegion.touchActionsForPoint(roundedIntPoint(layerAndPoint->second)));
#endif

        auto update = [&](TrackingType& trackingType, EventTrackingRegions::EventType eventType) {
            if (trackingType == TrackingType::Synchronous)
                return;

            auto trackingTypeForLocation = eventRegion.eventTrackingTypeForPoint(eventType, roundedIntPoint(layerAndPoint->second));
            trackingType = mergeTrackingTypes(trackingType, trackingTypeForLocation);
        };

        // Pointer and mouse listeners need the touch events, but they never make the UI process wait for the
        // page: canceling their events doesn't cancel the touch event, so the UI process does the same pan or
        // tap either way. Only touch listeners and touch-action can stop a pan.
        auto updateWithoutWaiting = [&](TrackingType& trackingType, EventTrackingRegions::EventType eventType) {
            if (eventRegion.eventTrackingTypeForPoint(eventType, roundedIntPoint(layerAndPoint->second)) != TrackingType::NotTracking)
                trackingType = mergeTrackingTypes(trackingType, TrackingType::Asynchronous);
        };

        auto& tracking = m_touchEventTracking;
        using Type = EventTrackingRegions::EventType;

        update(tracking.touchForceChangedTracking, Type::Touchforcechange);
        update(tracking.touchStartTracking, Type::Touchstart);
        update(tracking.touchMoveTracking, Type::Touchmove);
        update(tracking.touchEndTracking, Type::Touchend);
        updateWithoutWaiting(tracking.touchStartTracking, Type::Pointerover);
        updateWithoutWaiting(tracking.touchStartTracking, Type::Pointerenter);
        updateWithoutWaiting(tracking.touchStartTracking, Type::Pointerdown);
        updateWithoutWaiting(tracking.touchMoveTracking, Type::Pointermove);
        updateWithoutWaiting(tracking.touchEndTracking, Type::Pointerup);
        updateWithoutWaiting(tracking.touchEndTracking, Type::Pointerout);
        updateWithoutWaiting(tracking.touchEndTracking, Type::Pointerleave);
        updateWithoutWaiting(tracking.touchStartTracking, Type::Mousedown);
        updateWithoutWaiting(tracking.touchMoveTracking, Type::Mousemove);
        updateWithoutWaiting(tracking.touchEndTracking, Type::Mouseup);
        update(tracking.touchEndTracking, Type::Gestureend);
        update(tracking.touchMoveTracking, Type::Gesturechange);
        update(tracking.touchStartTracking, Type::Gesturestart);
    }

    bool allTouchPointsAreReleased = true;
    auto globalTrackingType = m_touchEventTracking.isTrackingAnything() ? TrackingType::Asynchronous : TrackingType::NotTracking;
    globalTrackingType = mergeTrackingTypes(globalTrackingType, m_touchEventTracking.touchForceChangedTracking);
    for (auto& touchPoint : event.touchPoints()) {
        switch (touchPoint.state()) {
        case PlatformTouchPoint::State::TouchReleased:
            globalTrackingType = mergeTrackingTypes(globalTrackingType, m_touchEventTracking.touchEndTracking);
            break;
        case PlatformTouchPoint::State::TouchPressed:
            allTouchPointsAreReleased = false;
            globalTrackingType = mergeTrackingTypes(globalTrackingType, m_touchEventTracking.touchStartTracking);
            break;
        case PlatformTouchPoint::State::TouchMoved:
        case PlatformTouchPoint::State::TouchStationary:
            allTouchPointsAreReleased = false;
            globalTrackingType = mergeTrackingTypes(globalTrackingType, m_touchEventTracking.touchMoveTracking);
            break;
        case PlatformTouchPoint::State::TouchCancelled:
            globalTrackingType = mergeTrackingTypes(globalTrackingType, TrackingType::Asynchronous);
            break;
        case PlatformTouchPoint::State::TouchStateEnd:
            ASSERT_NOT_REACHED();
            break;
        }
    }

    TouchEventTrackingResult result { globalTrackingType, m_touchEventTracking.touchActions };

    if (allTouchPointsAreReleased)
        m_touchEventTracking.reset();

    return result;
}
#endif

} // namespace WebCore

#endif // ENABLE(ASYNC_SCROLLING) && USE(COORDINATED_GRAPHICS)
