/*
 * Copyright (C) 2006-2023 Apple Inc. All rights reserved.
 * Copyright (C) 2019 Adobe. All rights reserved.
 * Copyright (C) 2014 Google. All rights reserved.
 * Copyright (C) 2020 Igalia S.L.
 *
 * Portions are Copyright (C) 1998 Netscape Communications Corporation.
 *
 * Other contributors:
 *   Robert O'Callahan <roc+@cs.cmu.edu>
 *   David Baron <dbaron@fas.harvard.edu>
 *   Christian Biesinger <cbiesinger@web.de>
 *   Randall Jesup <rjesup@wgate.com>
 *   Roland Mainz <roland.mainz@informatik.med.uni-giessen.de>
 *   Josh Soref <timeless@mac.com>
 *   Boris Zbarsky <bzbarsky@mit.edu>
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation; either
 * version 2.1 of the License, or (at your option) any later version.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Lesser General Public License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public
 * License along with this library; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA  02110-1301  USA
 *
 * Alternatively, the contents of this file may be used under the terms
 * of either the Mozilla Public License Version 1.1, found at
 * http://www.mozilla.org/MPL/ (the "MPL") or the GNU General Public
 * License Version 2.0, found at http://www.fsf.org/copyleft/gpl.html
 * (the "GPL"), in which case the provisions of the MPL or the GPL are
 * applicable instead of those above.  If you wish to allow use of your
 * version of this file only under the terms of one of those two
 * licenses (the MPL or the GPL) and not to allow others to use your
 * version of this file under the LGPL, indicate your decision by
 * deletingthe provisions above and replace them with the notice and
 * other provisions required by the MPL or the GPL, as the case may be.
 * If you do not delete the provisions above, a recipient may use your
 * version of this file under any of the LGPL, the MPL or the GPL.
 */

#include "config.h"
#include "RenderLayerScrollableArea.h"

#include "AnchorPositionEvaluator.h"
#include "AnimationTriggersController.h"
#include "Chrome.h"
#include "ContainerNodeInlines.h"
#include "DebugPageOverlays.h"
#include "DocumentInlines.h"
#include "DocumentView.h"
#include "Editor.h"
#include "ElementInlines.h"
#include "ElementInlinesLight.h"
#include "ElementRuleCollector.h"
#include "EventHandler.h"
#include "FocusController.h"
#include "FrameInlines.h"
#include "FrameSelection.h"
#include "GraphicsLayer.h"
#include "HTMLBodyElement.h"
#include "HTMLHtmlElement.h"
#include "HitTestResult.h"
#include "InspectorInstrumentation.h"
#include "LayoutScope.h"
#include "Logging.h"
#include "RenderBoxInlines.h"
#include "RenderBoxModelObjectInlines.h"
#include "RenderElementInlines.h"
#include "RenderFlexibleBox.h"
#include "RenderGeometryMap.h"
#include "RenderLayerBacking.h"
#include "RenderLayerCompositor.h"
#include "RenderLayerInlines.h"
#include "RenderMarquee.h"
#include "RenderObjectInlines.h"
#include "RenderScrollbar.h"
#include "RenderScrollbarPart.h"
#include "RenderTheme.h"
#include "RenderView.h"
#include "ScrollAnchoringController.h"
#include "ScrollAnimator.h"
#include "ScrollbarTheme.h"
#include "ScrollbarUpdateScope.h"
#include "ScrollbarsController.h"
#include "ScrollingCoordinator.h"
#include "ShadowRoot.h"
#include "StyleComputedStyle+GettersInlines.h"
#include <wtf/SetForScope.h>
#include <wtf/TZoneMallocInlines.h>
#include <wtf/text/MakeString.h>

namespace WebCore {

WTF_MAKE_TZONE_ALLOCATED_IMPL(RenderLayerScrollableArea);

RenderLayerScrollableArea::RenderLayerScrollableArea(RenderLayer& layer)
    : m_layer(layer)
{
    auto& renderer = m_layer->renderer();
    if (renderer.pageSettings().cssScrollAnchoringEnabled && renderer.elementName() != ElementName::HTML_html && renderer.elementName() != ElementName::HTML_body)
        lazyInitialize(m_scrollAnchoringController, WTF::makeUnique<ScrollAnchoringController>(*this));
}

RenderLayerScrollableArea::~RenderLayerScrollableArea() = default;

void RenderLayerScrollableArea::clear()
{
    auto& renderer = m_layer->renderer();
    if (m_registeredScrollableArea)
        protect(renderer.view().frameView())->removeScrollableArea(this);
    
    if (m_isRegisteredForAnimatedScroll) {
        protect(renderer.view().frameView())->removeScrollableAreaForAnimatedScroll(this);
        m_isRegisteredForAnimatedScroll = false;
    }

#if ENABLE(IOS_TOUCH_EVENTS)
    unregisterAsTouchEventListenerForScrolling();
#endif
    if (RefPtr element = renderer.element())
        element->setSavedLayerScrollPosition(m_scrollPosition);

    destroyScrollbar(ScrollbarOrientation::Horizontal);
    destroyScrollbar(ScrollbarOrientation::Vertical);

    clearScrollCorner();
    clearResizer();
}

void RenderLayerScrollableArea::restoreScrollPosition()
{
    RefPtr element = m_layer->renderer().element();
    if (!element)
        return;

    if (m_layer->renderBox()) {
        // We save and restore only the scrollOffset as the other scroll values are recalculated.
        m_scrollPosition = element->savedLayerScrollPosition();
        if (!m_scrollPosition.isZero())
            scrollAnimator().setCurrentPosition(m_scrollPosition);
    }

    element->setSavedLayerScrollPosition({ });
}

bool RenderLayerScrollableArea::shouldPlaceVerticalScrollbarOnLeft() const
{
    return m_layer->renderer().shouldPlaceVerticalScrollbarOnLeft();
}

#if ENABLE(IOS_TOUCH_EVENTS)
bool RenderLayerScrollableArea::handleTouchEvent(const PlatformTouchEvent& touchEvent)
{
    // If we have accelerated scrolling, let the scrolling be handled outside of WebKit.
    if (hasCompositedScrollableOverflow())
        return false;

    return ScrollableArea::handleTouchEvent(touchEvent);
}

void RenderLayerScrollableArea::registerAsTouchEventListenerForScrolling()
{
    auto& renderer = m_layer->renderer();
    if (!renderer.element() || m_registeredAsTouchEventListenerForScrolling)
        return;

    renderer.document().addTouchEventHandler(*renderer.element());
    m_registeredAsTouchEventListenerForScrolling = true;
}

void RenderLayerScrollableArea::unregisterAsTouchEventListenerForScrolling()
{
    auto& renderer = m_layer->renderer();
    if (!renderer.element() || !m_registeredAsTouchEventListenerForScrolling)
        return;

    renderer.document().removeTouchEventHandler(*renderer.element());
    m_registeredAsTouchEventListenerForScrolling = false;
}
#endif // ENABLE(IOS_TOUCH_EVENTS)

IntRect RenderLayerScrollableArea::scrollableAreaBoundingBox(bool* isInsideFixed) const
{
    return protect(m_layer->renderer())->absoluteBoundingBoxRect(/* useTransforms */ true, isInsideFixed);
}

bool RenderLayerScrollableArea::isUserScrollInProgress() const
{
    if (!scrollsOverflow())
        return false;

    if (RefPtr scrollingCoordinator = protect(m_layer->page())->scrollingCoordinator()) {
        if (scrollingCoordinator->isUserScrollInProgress(scrollingNodeID()))
            return true;
    }

    if (auto scrollAnimator = existingScrollAnimator())
        return scrollAnimator->isUserScrollInProgress();

    return false;
}

bool RenderLayerScrollableArea::isRubberBandInProgress() const
{
#if HAVE(RUBBER_BANDING)
    if (!scrollsOverflow())
        return false;

    if (RefPtr scrollingCoordinator = protect(m_layer->page())->scrollingCoordinator()) {
        if (scrollingCoordinator->isRubberBandInProgress(scrollingNodeID()))
            return true;
    }

    if (auto scrollAnimator = existingScrollAnimator())
        return scrollAnimator->isRubberBandInProgress();
#endif

    return false;
}

bool RenderLayerScrollableArea::forceUpdateScrollbarsOnMainThreadForPerformanceTesting() const
{
    return m_layer->renderer().settings().scrollingPerformanceTestingEnabled();
}

// FIXME: this is only valid after we've made layers.
bool RenderLayerScrollableArea::usesAsyncScrolling() const
{
    CheckedRef layer = *m_layer;
    return protect(layer->compositor())->useCoordinatedScrollingForLayer(layer);
}

void RenderLayerScrollableArea::setPostLayoutScrollPosition(std::optional<ScrollPosition> position)
{
    m_postLayoutScrollPosition = position;
}

void RenderLayerScrollableArea::applyPostLayoutScrollPositionIfNeeded()
{
    if (!m_postLayoutScrollPosition)
        return;

    auto position = std::exchange(m_postLayoutScrollPosition, std::nullopt);
    scrollToOffset(scrollOffsetFromPosition(*position));
}

void RenderLayerScrollableArea::scrollToXPosition(int x, const ScrollPositionChangeOptions& options)
{
    ScrollPosition position(x, m_scrollPosition.y());
    setScrollPosition(position, options);
}

void RenderLayerScrollableArea::scrollToYPosition(int y, const ScrollPositionChangeOptions& options)
{
    ScrollPosition position(m_scrollPosition.x(), y);
    setScrollPosition(position, options);
}

void RenderLayerScrollableArea::setScrollPosition(const ScrollPosition& position, const ScrollPositionChangeOptions& options)
{
    scrollToOffset(scrollOffsetFromPosition(position), options);
}

ScrollOffset RenderLayerScrollableArea::clampScrollOffset(const ScrollOffset& scrollOffset) const
{
    return scrollOffset.constrainedBetween(minimumScrollOffset(), maximumScrollOffset());
}

bool RenderLayerScrollableArea::requestScrollToPosition(const ScrollPosition& position, const ScrollPositionChangeOptions& options)
{
#if ENABLE(ASYNC_SCROLLING)
    LOG_WITH_STREAM(Scrolling, stream << "RenderLayerScrollableArea::requestScrollToPosition " << position << " options  " << options);

    if (RefPtr scrollingCoordinator = protect(m_layer->page())->scrollingCoordinator())
        return scrollingCoordinator->requestScrollToPosition(*this, position, options);
#else
    UNUSED_PARAM(position);
    UNUSED_PARAM(options);
#endif
    return false;
}

bool RenderLayerScrollableArea::requestStartKeyboardScrollAnimation(const KeyboardScroll& scrollData)
{
    if (RefPtr scrollingCoordinator = protect(m_layer->page())->scrollingCoordinator())
        return scrollingCoordinator->requestStartKeyboardScrollAnimation(*this, scrollData);

    return false;
}

bool RenderLayerScrollableArea::requestStopKeyboardScrollAnimation(bool immediate)
{
    if (RefPtr scrollingCoordinator = protect(m_layer->page())->scrollingCoordinator())
        return scrollingCoordinator->requestStopKeyboardScrollAnimation(*this, immediate);

    return false;
}

void RenderLayerScrollableArea::stopAsyncAnimatedScroll()
{
#if ENABLE(ASYNC_SCROLLING)
    LOG_WITH_STREAM(Scrolling, stream << *m_layer << " stopAsyncAnimatedScroll");

    if (RefPtr scrollingCoordinator = protect(m_layer->page())->scrollingCoordinator())
        return scrollingCoordinator->stopAnimatedScroll(*this);
#endif
}

ScrollOffset RenderLayerScrollableArea::scrollToOffset(const ScrollOffset& scrollOffset, const ScrollPositionChangeOptions& options)
{
    ScrollOffset clampedScrollOffset = options.clamping == ScrollClamping::Clamped ? clampScrollOffset(scrollOffset) : scrollOffset;
    ScrollOffset snappedOffset = ceiledIntPoint(scrollAnimator().scrollOffsetAdjustedForSnapping(clampedScrollOffset, options.snapPointSelectionMethod));
    auto snappedPosition = scrollPositionFromOffset(snappedOffset);

    // The scrolling tree applies originalScrollDelta without snapping, so send the snapped position instead.
    auto adjustedOptions = options;
    if (snappedOffset != clampedScrollOffset)
        adjustedOptions.originalScrollDelta = std::nullopt;

    if (scrollAnimationStatus() == ScrollAnimationStatus::Animating) {
        // If a smooth scroll animation is already running and the new request is also
        // animated, retarget the running animation to the new destination instead of
        // cancelling it. Cancelling tears the animation down, which prematurely fires a
        // scrollend event at the current intermediate position rather than running to
        // the new destination.
        if (options.animated == ScrollIsAnimated::Yes && scrollAnimator().retargetRunningAnimation(snappedPosition, options.animationCurve))
            return snappedOffset;
        scrollAnimator().cancelAnimations();
        // The scrolling tree retargets an animation running there when the new animated scroll reaches it.
        if (options.animated == ScrollIsAnimated::No || clampedScrollOffset == this->scrollOffset())
            stopAsyncAnimatedScroll();
    }

    if (clampedScrollOffset == this->scrollOffset())
        return clampedScrollOffset;

    auto scrollTypeScope = ScrollTypeScope(*this, options.type);
    setCurrentScrollRelativity(scrollRelativityFor(options.snapPointSelectionMethod));

    if (options.animated == ScrollIsAnimated::Yes) {
        registerScrollableAreaForAnimatedScroll();
        ScrollableArea::scrollToPositionWithAnimation(snappedPosition, adjustedOptions);
    } else if (!requestScrollToPosition(snappedPosition, adjustedOptions))
        scrollToPositionWithoutAnimation(snappedPosition, options.clamping);

    return snappedOffset;
}

void RenderLayerScrollableArea::scrollTo(const ScrollPosition& position)
{
    CheckedPtr box = m_layer->renderBox();
    if (!box)
        return;

    LOG_WITH_STREAM(Scrolling, stream << "RenderLayerScrollableArea [" << (scrollingNodeID() ? scrollingNodeID()->toString() : ""_str) << "] scrollTo " << position << " from " << m_scrollPosition << " (is user scroll " << (currentScrollType() == ScrollType::User) << ")");

    ScrollPosition newPosition = position;
    if (!box->isHTMLMarquee()) {
        // Ensure that the dimensions will be computed if they need to be (for overflow:hidden blocks).
        if (m_scrollDimensionsDirty)
            computeScrollDimensions();
    }

    if (m_scrollPosition == newPosition && scrollAnimationStatus() == ScrollAnimationStatus::NotAnimating) {
        // FIXME: Nothing guarantees we get a scrollTo() with an unchanged position at the end of a user gesture.
        // The ScrollingCoordinator probably needs to message the main thread when a gesture ends.
        if (requiresScrollPositionReconciliation()) {
            m_layer->setNeedsCompositingGeometryUpdate();
            updateCompositingLayersAfterScroll();
        }
        return;
    }

    m_scrollPosition = newPosition;
    m_layer->setSelfAndDescendantsNeedPositionUpdate();

    auto& renderer = m_layer->renderer();
    if (RefPtr element = renderer.element())
        element->setSavedLayerScrollPosition(m_scrollPosition);

    CheckedRef owningLayer = *m_layer;
    CheckedRef view = renderer.view();

    // Update the positions of our child layers (if needed as only fixed layers should be impacted by a scroll).
    // We don't update compositing layers, because we need to do a deep update from the compositing ancestor.
    if (!view->frameView().layoutContext().isInRenderTreeLayout()) {
        // If we're in the middle of layout, we'll just update layers once layout has finished.
        view->frameView().updateLayerPositionsAfterOverflowScroll(owningLayer);

        if (!m_updatingMarqueePosition) {
            // Avoid updating compositing layers if, higher on the stack, we're already updating layer
            // positions. Updating layer positions requires a full walk of up-to-date RenderLayers, and
            // in this case we're still updating their positions; we'll update compositing layers later
            // when that completes.
            if (usesCompositedScrolling()) {
                m_layer->setNeedsCompositingGeometryUpdate();

                // Scroll position can affect the location of a composited descendant (which may be a sibling in z-order),
                // so trigger a descendant walk from the stacking context.
                if (auto* paintParent = m_layer->stackingContext())
                    paintParent->setDescendantsNeedUpdateBackingAndHierarchyTraversal();
            }

            updateCompositingLayersAfterScroll();
        }

        // Update regions, scrolling may change the clip of a particular region.
        protect(renderer.document())->invalidateRenderingDependentRegions();
        DebugPageOverlays::didLayout(protect(renderer.frame()));
    }

    Ref frame = renderer.frame();
    CheckedPtr repaintContainer = renderer.containerForContentRepaint().renderer;
    // The caret rect needs to be invalidated after scrolling
    frame->selection().setCaretRectNeedsUpdate();

    auto rectForRepaint = valueOrCompute(layer().cachedClippedOverflowRect(), [&] { return renderer.clippedOverflowRectForRepaint(repaintContainer.get()); });

    FloatQuad quadForFakeMouseMoveEvent = FloatQuad(rectForRepaint);
    if (repaintContainer)
        quadForFakeMouseMoveEvent = repaintContainer->localToAbsoluteQuad(quadForFakeMouseMoveEvent);
    frame->eventHandler().dispatchFakeMouseMoveEventSoonInQuad(quadForFakeMouseMoveEvent);

    bool requiresRepaint = true;
    if (usesCompositedScrolling()) {
        m_layer->setNeedsCompositingGeometryUpdate();
        m_layer->setDescendantsNeedUpdateBackingAndHierarchyTraversal();
        requiresRepaint = m_layer->backing()->needsRepaintOnCompositedScroll();
    }

    // Just schedule a full repaint of our object.
    if (requiresRepaint) {
        renderer.repaintUsingContainer(repaintContainer.get(), rectForRepaint);

        auto isScrolledBy = [](RenderElement& renderer, RenderLayer& scrollableLayer) {
            CheckedPtr enclosingLayer = renderer.enclosingLayer();
            return enclosingLayer && enclosingLayer->ancestorLayerIsInContainingBlockChain(scrollableLayer);
        };

        // We also have to repaint any descendant composited layers that have fixed backgrounds.
        if (auto slowRepaintObjects = view->frameView().slowRepaintObjects()) {
            for (CheckedRef renderer : *slowRepaintObjects | dereferenceView) {
                if (isScrolledBy(renderer, owningLayer))
                    renderer->repaint();
            }
        }
    }

    // Schedule the scroll and scroll-related DOM events.
    if (RefPtr element = renderer.element()) {
        setIsAwaitingScrollend(true);
        protect(element->document())->addPendingScrollEventTarget(*element, ScrollEventType::Scroll);
    }

    if (scrollsOverflow())
        view->frameView().didChangeScrollOffset();

    if (!view->frameView().layoutContext().isInRenderTreeLayout())
        view->frameView().viewportContentsChanged();

    protect(frame->editor())->renderLayerDidScroll(owningLayer);
}

void RenderLayerScrollableArea::scrollDidEnd()
{
    if (!isAwaitingScrollend())
        return;
    setIsAwaitingScrollend(false);
    if (RefPtr element = m_layer->renderer().element())
        protect(element->document())->addPendingScrollEventTarget(*element, ScrollEventType::Scrollend);
}

void RenderLayerScrollableArea::updateCompositingLayersAfterScroll()
{
    CheckedRef compositor = protect(*m_layer)->compositor();
    if (compositor->hasContentCompositingLayers()) {
        // Our stacking container is guaranteed to contain all of our descendants that may need
        // repositioning, so update compositing layers from there.
        if (CheckedPtr compositingAncestor = m_layer->stackingContext()->enclosingCompositingLayer()) {
            if (usesCompositedScrolling())
                compositor->updateCompositingLayers(CompositingUpdateType::OnCompositedScroll, compositingAncestor);
            else {
                // FIXME: would be nice to only dirty layers whose positions were affected by scrolling.
                compositingAncestor->setDescendantsNeedUpdateBackingAndHierarchyTraversal();
                compositor->updateCompositingLayers(CompositingUpdateType::OnScroll, compositingAncestor);
            }
        }
    }
}

int RenderLayerScrollableArea::scrollWidth() const
{
    ASSERT(m_layer->renderBox());
    if (m_scrollDimensionsDirty) {
        const_cast<RenderLayerScrollableArea*>(this)->computeScrollDimensions();
    }
    // FIXME: This should use snappedIntSize() instead with absolute coordinates.
    return m_scrollWidth;
}

int RenderLayerScrollableArea::scrollHeight() const
{
    ASSERT(m_layer->renderBox());
    if (m_scrollDimensionsDirty) {
        const_cast<RenderLayerScrollableArea*>(this)->computeScrollDimensions();
    }
    // FIXME: This should use snappedIntSize() instead with absolute coordinates.
    return m_scrollHeight;
}

void RenderLayerScrollableArea::updateMarqueePosition()
{
    if (!m_marquee)
        return;

    SetForScope updatingMarqueePosition(m_updatingMarqueePosition, true);
    protect(*m_marquee)->updateMarqueePosition();
}

void RenderLayerScrollableArea::createOrDestroyMarquee()
{
    auto& renderer = m_layer->renderer();
    if (renderer.isHTMLMarquee() && renderer.style().marqueeBehavior() != MarqueeBehavior::None && renderer.isRenderBox()) {
        if (!m_marquee)
            m_marquee = makeUnique<RenderMarquee>(m_layer.get());
        protect(*m_marquee)->updateMarqueeStyle();
    } else if (m_marquee)
        m_marquee = nullptr;
}

bool RenderLayerScrollableArea::scrollsOverflow() const
{
    auto* renderer = dynamicDowncast<RenderBox>(m_layer->renderer());
    return renderer && renderer->scrollsOverflow();
}

bool RenderLayerScrollableArea::canUseCompositedScrolling() const
{
    auto& renderer = m_layer->renderer();
    bool isVisible = renderer.usedStyle().visibility() == UsedVisibility::Visible;
    if (renderer.settings().asyncOverflowScrollingEnabled())
        return isVisible && scrollsOverflow() && !m_layer->isInsideSVGForeignObject();

#if PLATFORM(IOS_FAMILY) && ENABLE(WEBKIT_OVERFLOW_SCROLLING_CSS_PROPERTY)
    return isVisible && scrollsOverflow() && renderer.style().overflowScrolling() == Style::WebkitOverflowScrolling::Touch;
#else
    return false;
#endif
}

void RenderLayerScrollableArea::setScrollOffset(const ScrollOffset& offset)
{
    scrollTo(scrollPositionFromOffset(offset));
}

std::optional<ScrollingNodeID> RenderLayerScrollableArea::scrollingNodeID() const
{
    if (!m_layer->isComposited())
        return std::nullopt;

    return m_layer->backing()->scrollingNodeIDForRole(ScrollCoordinationRole::Scrolling);
}

bool RenderLayerScrollableArea::handleWheelEventForScrolling(const PlatformWheelEvent& wheelEvent, std::optional<WheelScrollGestureState> gestureState)
{
    if (!isScrollableOrRubberbandable())
        return false;

#if ENABLE(ASYNC_SCROLLING)
    if (usesAsyncScrolling() && scrollingNodeID()) {
        if (RefPtr scrollingCoordinator = protect(m_layer->page())->scrollingCoordinator()) {
            auto result = scrollingCoordinator->handleWheelEventForScrolling(wheelEvent, *scrollingNodeID(), gestureState);
            if (!result.needsMainThreadProcessing())
                return result.wasHandled;
        }
    }
#endif

    return ScrollableArea::handleWheelEventForScrolling(wheelEvent, gestureState);
}

IntRect RenderLayerScrollableArea::visibleContentRectInternal(VisibleContentRectIncludesScrollbars scrollbarInclusion, VisibleContentRectBehavior) const
{
    IntSize scrollbarSpace;
    if (showsOverflowControls() && scrollbarInclusion == VisibleContentRectIncludesScrollbars::Yes)
        scrollbarSpace = scrollbarIntrusion();

    auto visibleSize = this->visibleSize();
    return { scrollPosition(), { std::max(0, visibleSize.width() - scrollbarSpace.width()), std::max(0, visibleSize.height() - scrollbarSpace.height()) } };
}

IntSize RenderLayerScrollableArea::overhangAmount() const
{
#if HAVE(RUBBER_BANDING)
    auto& renderer = m_layer->renderer();
    if (!renderer.settings().rubberBandingForSubScrollableRegionsEnabled())
        return IntSize();

    IntSize stretch;

    // FIXME: use maximumScrollOffset(), or just move this to ScrollableArea.
    ScrollOffset scrollOffset = scrollOffsetFromPosition(scrollPosition());
    auto reachableSize = reachableTotalContentsSize();
    if (scrollOffset.y() < 0)
        stretch.setHeight(scrollOffset.y());
    else if (reachableSize.height() && scrollOffset.y() > reachableSize.height() - visibleHeight())
        stretch.setHeight(scrollOffset.y() - (reachableSize.height() - visibleHeight()));

    if (scrollOffset.x() < 0)
        stretch.setWidth(scrollOffset.x());
    else if (reachableSize.width() && scrollOffset.x() > reachableSize.width() - visibleWidth())
        stretch.setWidth(scrollOffset.x() - (reachableSize.width() - visibleWidth()));

    return stretch;
#else
    return IntSize();
#endif
}

IntRect RenderLayerScrollableArea::scrollCornerRect() const
{
    return overflowControlsRects().scrollCorner;
}

bool RenderLayerScrollableArea::isScrollCornerVisible() const
{
    ASSERT(m_layer->renderer().isRenderBox());
    return !scrollCornerRect().isEmpty();
}

IntRect RenderLayerScrollableArea::convertFromScrollbarToContainingView(const Scrollbar& scrollbar, const IntRect& scrollbarRect) const
{
    auto& renderer = m_layer->renderer();
    IntRect rect = scrollbarRect;
    rect.move(scrollbarOffset(scrollbar));
    return protect(renderer.view().frameView())->convertFromRendererToContainingView(&renderer, rect);
}

IntRect RenderLayerScrollableArea::convertFromContainingViewToScrollbar(const Scrollbar& scrollbar, const IntRect& parentRect) const
{
    auto& renderer = m_layer->renderer();
    IntRect rect = protect(renderer.view().frameView())->convertFromContainingViewToRenderer(&renderer, parentRect);
    rect.move(-scrollbarOffset(scrollbar));
    return rect;
}

IntPoint RenderLayerScrollableArea::convertFromScrollbarToContainingView(const Scrollbar& scrollbar, const IntPoint& scrollbarPoint) const
{
    auto& renderer = m_layer->renderer();
    IntPoint point = scrollbarPoint;
    point.move(scrollbarOffset(scrollbar));
    return protect(renderer.view().frameView())->convertFromRendererToContainingView(&renderer, point);
}

IntPoint RenderLayerScrollableArea::convertFromContainingViewToScrollbar(const Scrollbar& scrollbar, const IntPoint& parentPoint) const
{
    auto& renderer = m_layer->renderer();
    IntPoint point = protect(renderer.view().frameView())->convertFromContainingViewToRenderer(&renderer, parentPoint);
    point.move(-scrollbarOffset(scrollbar));
    return point;
}

IntSize RenderLayerScrollableArea::visibleSize() const
{
    return protect(*m_layer)->visibleSize();
}

IntSize RenderLayerScrollableArea::contentsSize() const
{
    // contentsSize() defines the scroll range, which normally covers all the overflow that
    // scrollWidth()/scrollHeight() report. A clip axis of a single-axis scroll container has
    // overflow but no scroll range, so it uses the visible size instead.
    IntSize contentsSize { scrollWidth(), scrollHeight() };
    if (isLockedToScrollOrigin(ScrollEventAxis::Horizontal))
        contentsSize.setWidth(visibleSize().width());
    if (isLockedToScrollOrigin(ScrollEventAxis::Vertical))
        contentsSize.setHeight(visibleSize().height());
    return contentsSize;
}

// overflow: clip "forbids scrolling entirely, through any mechanism". When the other axis is scrollable,
// the box is a single-axis scroll container that stays at the scroll origin in the clip axis.
// https://drafts.csswg.org/css-overflow-3/#valdef-overflow-clip
bool RenderLayerScrollableArea::isLockedToScrollOrigin(ScrollEventAxis axis) const
{
    CheckedPtr box = m_layer->renderBox();
    if (!box || !box->hasPotentiallyScrollableOverflow())
        return false;
    auto overflow = axis == ScrollEventAxis::Horizontal ? box->style().overflowX() : box->style().overflowY();
    return overflow == Overflow::Clip;
}

IntSize RenderLayerScrollableArea::reachableTotalContentsSize() const
{
    IntSize contentsSize = this->contentsSize();

    if (!hasScrollableHorizontalOverflow())
        contentsSize.setWidth(std::min(contentsSize.width(), visibleSize().width()));

    if (!hasScrollableVerticalOverflow())
        contentsSize.setHeight(std::min(contentsSize.height(), visibleSize().height()));

    return contentsSize;
}

void RenderLayerScrollableArea::availableContentSizeChanged(AvailableSizeChangeReason reason)
{
    ScrollableArea::availableContentSizeChanged(reason);

    if (reason == AvailableSizeChangeReason::ScrollbarsChanged)
        setNeedsLayoutForScrollbarsChange();
}

void RenderLayerScrollableArea::setNeedsLayoutForScrollbarsChange()
{
    auto& renderer = m_layer->renderer();
    if (auto* renderBlock = dynamicDowncast<RenderBlock>(renderer))
        renderBlock->setShouldForceRelayoutChildren(true);
    renderer.setNeedsLayout();
}

void RenderLayerScrollableArea::scrollbarStyleChanged(ScrollbarStyle newStyle, bool forceUpdate)
{
    // With overlay scroll bars, overflow: scroll behaves like overflow: auto, and layout only adds the scroll bars
    // that are always present after laying out the content.
    updateScrollbarsAfterStyleChange(nullptr);

    // The base class would create a scroll animator and a scrollbars controller, which areas without scroll bars
    // don't need, and would then keep.
    if (!existingScrollbarsController()) {
        setNeedsLayoutForScrollbarsChange();
        return;
    }

    ScrollableArea::scrollbarStyleChanged(newStyle, forceUpdate);
}

bool RenderLayerScrollableArea::shouldSuspendScrollAnimations() const
{
    auto& renderer = m_layer->renderer();
    return renderer.view().frameView().shouldSuspendScrollAnimations();
}

#if PLATFORM(IOS_FAMILY)
void RenderLayerScrollableArea::didStartScroll()
{
    m_layer->page().chrome().client().didStartOverflowScroll();
}

void RenderLayerScrollableArea::didEndScroll()
{
    m_layer->page().chrome().client().didEndOverflowScroll();
}

void RenderLayerScrollableArea::didUpdateScroll()
{
    // Send this notification when we scroll, since this is how we keep selection updated.
    m_layer->page().chrome().client().didLayout(ChromeClient::Scroll);
}
#endif

RenderLayer::OverflowControlRects RenderLayerScrollableArea::overflowControlsRects() const
{
    auto& renderBox = downcast<RenderBox>(m_layer->renderer());
    // Scrollbars sit inside the border box.
    auto overflowControlsPositioningRect = snappedIntRect(renderBox.paddingBoxRectIncludingScrollbar());

    RefPtr hBar = m_hBar;
    RefPtr vBar = m_vBar;
    auto horizontalScrollbarHeight = hBar ? hBar->height() : 0;
    auto verticalScrollbarWidth = vBar ? vBar->width() : 0;

    auto isNonOverlayScrollbar = [](const Scrollbar* scrollbar) {
        return scrollbar && !scrollbar->isOverlayScrollbar();
    };

    bool haveNonOverlayHorizontalScrollbar = isNonOverlayScrollbar(hBar.get());
    bool haveNonOverlayVerticalScrollbar = isNonOverlayScrollbar(vBar.get());
    bool placeVerticalScrollbarOnTheLeft = shouldPlaceVerticalScrollbarOnLeft();
    bool haveResizer = renderBox.style().resize() != Style::Resize::None && !renderBox.style().pseudoElementType();
    bool scrollbarsAvoidCorner = ((haveNonOverlayHorizontalScrollbar && haveNonOverlayVerticalScrollbar) || (haveResizer && (haveNonOverlayHorizontalScrollbar || haveNonOverlayVerticalScrollbar))) && renderBox.style().scrollbarWidth() != Style::ScrollbarWidth::None;

    IntSize cornerSize;
    if (scrollbarsAvoidCorner) {
        // If only one scrollbar is present, the corner is square.
        cornerSize = IntSize {
            verticalScrollbarWidth ? verticalScrollbarWidth : horizontalScrollbarHeight,
            horizontalScrollbarHeight ? horizontalScrollbarHeight : verticalScrollbarWidth
        };
    }

    RenderLayer::OverflowControlRects result;

    if (hBar) {
        auto barRect = overflowControlsPositioningRect;
        barRect.shiftYEdgeTo(barRect.maxY() - horizontalScrollbarHeight);
        if (scrollbarsAvoidCorner) {
            if (placeVerticalScrollbarOnTheLeft)
                barRect.shiftXEdgeTo(barRect.x() + cornerSize.width());
            else
                barRect.contract(cornerSize.width(), 0);
        }

        result.horizontalScrollbar = barRect;
    }

    if (vBar) {
        auto barRect = overflowControlsPositioningRect;
        if (placeVerticalScrollbarOnTheLeft)
            barRect.setWidth(verticalScrollbarWidth);
        else
            barRect.shiftXEdgeTo(barRect.maxX() - verticalScrollbarWidth);

        if (scrollbarsAvoidCorner)
            barRect.contract(0, cornerSize.height());

        result.verticalScrollbar = barRect;
    }

    auto cornerRect = [&](IntSize cornerSize) {
        if (placeVerticalScrollbarOnTheLeft) {
            auto bottomLeftCorner = overflowControlsPositioningRect.minXMaxYCorner();
            return IntRect { { bottomLeftCorner.x(), bottomLeftCorner.y() - cornerSize.height(), }, cornerSize };
        }
        return IntRect { overflowControlsPositioningRect.maxXMaxYCorner() - cornerSize, cornerSize };
    };

    if (scrollbarsAvoidCorner)
        result.scrollCorner = cornerRect(cornerSize);

    if (haveResizer) {
        if (scrollbarsAvoidCorner)
            result.resizer = result.scrollCorner;
        else {
            auto scrollbarThickness = ScrollbarTheme::theme().scrollbarThickness(scrollbarStyle());
            result.resizer = cornerRect({ scrollbarThickness, scrollbarThickness });
        }
    }

    return result;
}

IntSize RenderLayerScrollableArea::scrollbarOffset(const Scrollbar& scrollbar) const
{
    auto rects = overflowControlsRects();

    if (&scrollbar == m_vBar.get())
        return toIntSize(rects.verticalScrollbar.location());

    if (&scrollbar == m_hBar.get())
        return toIntSize(rects.horizontalScrollbar.location());

    ASSERT_NOT_REACHED();
    return { };
}

void RenderLayerScrollableArea::invalidateScrollbarRect(Scrollbar& scrollbar, const IntRect& rect)
{
    if (!showsOverflowControls())
        return;

    if (&scrollbar == m_vBar.get()) {
        if (RefPtr layer = layerForVerticalScrollbar()) {
            layer->setNeedsDisplayInRect(rect);
            return;
        }
    } else {
        if (RefPtr layer = layerForHorizontalScrollbar()) {
            layer->setNeedsDisplayInRect(rect);
            return;
        }
    }

    auto scrollRect = rect;
    CheckedPtr box = m_layer->renderBox();
    ASSERT(box);
    // If we are not yet inserted into the tree, there is no need to repaint.
    if (!box->parent())
        return;

    auto rects = overflowControlsRects();

    if (&scrollbar == m_vBar.get())
        scrollRect.moveBy(rects.verticalScrollbar.location());
    else
        scrollRect.moveBy(rects.horizontalScrollbar.location());

    LayoutRect repaintRect = scrollRect;
    box->physicalToBlockStartRelative(repaintRect);
    box->repaintRectangle(repaintRect);
}

void RenderLayerScrollableArea::invalidateScrollCornerRect(const IntRect& rect)
{
    if (!showsOverflowControls())
        return;

    if (layerForScrollCorner())
        return ScrollableArea::invalidateScrollCorner(rect);

    if (m_scrollCorner)
        protect(*m_scrollCorner)->repaintRectangle(rect);
    if (m_resizer)
        protect(*m_resizer)->repaintRectangle(rect);
}

NativeScrollbarVisibility RenderLayerScrollableArea::horizontalNativeScrollbarVisibility() const
{
    RefPtr scrollbar = horizontalScrollbar();
    return Scrollbar::nativeScrollbarVisibility(scrollbar.get());
}

NativeScrollbarVisibility RenderLayerScrollableArea::verticalNativeScrollbarVisibility() const
{
    RefPtr scrollbar = verticalScrollbar();
    return Scrollbar::nativeScrollbarVisibility(scrollbar.get());
}

bool RenderLayerScrollableArea::canShowNonOverlayScrollbars() const
{
    return canHaveScrollbars() && !(m_layer->renderBox() && protect(m_layer->renderBox())->canUseOverlayScrollbars());
}

void RenderLayerScrollableArea::createScrollbarsController()
{
    m_layer->page().chrome().client().ensureScrollbarsController(protect(m_layer->page()), *this);
}

NODELETE static inline RenderElement* rendererForScrollbar(RenderLayerModelObject& renderer)
{
    if (auto* element = renderer.element()) {
        if (auto* shadowRoot = element->containingShadowRoot()) {
            if (shadowRoot->mode() == ShadowRootMode::UserAgent) {
                if (auto* hostRenderer = shadowRoot->host()->renderer())
                    return hostRenderer;
            }
        }
    }

    return &renderer;
}

Ref<Scrollbar> RenderLayerScrollableArea::createScrollbar(ScrollbarOrientation orientation)
{
    auto& renderer = m_layer->renderer();
    RefPtr<Scrollbar> widget;
    ASSERT(rendererForScrollbar(renderer));
    CheckedRef actualRenderer = *rendererForScrollbar(renderer);
    CheckedPtr actualRenderBox = dynamicDowncast<RenderBox>(actualRenderer);
    bool usesLegacyScrollbarStyle = actualRenderBox && actualRenderBox->style().usesLegacyScrollbarStyle();
    RefPtr element = actualRenderBox ? actualRenderBox->element() : nullptr;
    if (usesLegacyScrollbarStyle && element)
        widget = RenderScrollbar::createCustomScrollbar(*this, orientation, element.get());
    else {
        widget = Scrollbar::createNativeScrollbar(*this, orientation, scrollbarWidthStyle());
        
        didAddScrollbar(widget.get(), orientation);
        if (Ref page = m_layer->page(); page->isMonitoringWheelEvents())
            scrollAnimator().setWheelEventTestMonitor(page->wheelEventTestMonitor());
    }
    protect(renderer.view().frameView())->addChild(*widget);
    return widget.releaseNonNull();
}

void RenderLayerScrollableArea::destroyScrollbar(ScrollbarOrientation orientation)
{
    RefPtr<Scrollbar>& scrollbar = orientation == ScrollbarOrientation::Horizontal ? m_hBar : m_vBar;
    if (!scrollbar)
        return;

    if (!scrollbar->isCustomScrollbar())
        willRemoveScrollbar(*protect(scrollbar), orientation);

    protect(scrollbar)->removeFromParent();
    scrollbar = nullptr;
}

void RenderLayerScrollableArea::setHasHorizontalScrollbar(bool hasScrollbar)
{
    if (hasScrollbar == hasHorizontalScrollbar())
        return;

    if (hasScrollbar) {
        m_hBar = createScrollbar(ScrollbarOrientation::Horizontal);
#if HAVE(RUBBER_BANDING)
        auto& renderer = m_layer->renderer();
        ScrollElasticity elasticity = scrollsOverflow() && renderer.settings().rubberBandingForSubScrollableRegionsEnabled() ? ScrollElasticity::Automatic : ScrollElasticity::None;
        ScrollableArea::setHorizontalScrollElasticity(elasticity);
#endif
    } else {
        destroyScrollbar(ScrollbarOrientation::Horizontal);
#if HAVE(RUBBER_BANDING)
        ScrollableArea::setHorizontalScrollElasticity(ScrollElasticity::None);
#endif
    }

    // Destroying or creating one bar can cause our scrollbar corner to come and go. We need to update the opposite scrollbar's style.
    if (RefPtr hBar = m_hBar)
        hBar->styleChanged();
    if (RefPtr vBar = m_vBar)
        vBar->styleChanged();
}

void RenderLayerScrollableArea::setHasVerticalScrollbar(bool hasScrollbar)
{
    if (hasScrollbar == hasVerticalScrollbar())
        return;

    if (hasScrollbar) {
        m_vBar = createScrollbar(ScrollbarOrientation::Vertical);
#if HAVE(RUBBER_BANDING)
        auto& renderer = m_layer->renderer();
        ScrollElasticity elasticity = scrollsOverflow() && renderer.settings().rubberBandingForSubScrollableRegionsEnabled() ? ScrollElasticity::Automatic : ScrollElasticity::None;
        ScrollableArea::setVerticalScrollElasticity(elasticity);
#endif
    } else {
        destroyScrollbar(ScrollbarOrientation::Vertical);
#if HAVE(RUBBER_BANDING)
        ScrollableArea::setVerticalScrollElasticity(ScrollElasticity::None);
#endif
    }

    // Destroying or creating one bar can cause our scrollbar corner to come and go. We need to update the opposite scrollbar's style.
    if (RefPtr hBar = m_hBar)
        hBar->styleChanged();
    if (RefPtr vBar = m_vBar)
        vBar->styleChanged();
}

ScrollableArea* RenderLayerScrollableArea::enclosingScrollableArea() const
{
    if (auto* scrollableLayer = protect(*m_layer)->enclosingScrollableLayer(IncludeSelfOrNot::ExcludeSelf, CrossFrameBoundaries::No))
        return scrollableLayer->scrollableArea();

    auto& renderer = m_layer->renderer();
    return &renderer.view().frameView();
}

bool RenderLayerScrollableArea::isScrollableOrRubberbandable()
{
    auto& renderer = m_layer->renderer();
    return renderer.isScrollableOrRubberbandableBox();
}

bool RenderLayerScrollableArea::hasScrollableOrRubberbandableAncestor()
{
    for (CheckedPtr nextLayer = protect(*m_layer)->enclosingContainingBlockLayer(CrossFrameBoundaries::Yes); nextLayer; nextLayer = nextLayer->enclosingContainingBlockLayer(CrossFrameBoundaries::Yes)) {
        if (nextLayer->renderer().isScrollableOrRubberbandableBox())
            return true;
    }

    return false;
}

int RenderLayerScrollableArea::verticalScrollbarWidth(OverlayScrollbarSizeRelevancy relevancy, bool isHorizontalWritingMode) const
{
    RefPtr vBar = m_vBar;
    if (vBar && vBar->isOverlayScrollbar() && (relevancy == OverlayScrollbarSizeRelevancy::IgnoreOverlayScrollbarSize || !vBar->shouldParticipateInHitTesting()))
        return 0;

    if (!vBar && isHorizontalWritingMode && !(scrollbarGutterStyle().isAuto() || usesOverlayScrollbars()))
        return ScrollbarTheme::theme().scrollbarThickness(scrollbarStyle(), scrollbarWidthStyle());

    if (!vBar || !showsOverflowControls())
        return 0;

    return vBar->width();
}

int RenderLayerScrollableArea::horizontalScrollbarHeight(OverlayScrollbarSizeRelevancy relevancy, bool isHorizontalWritingMode) const
{
    RefPtr hBar = m_hBar;
    if (hBar && hBar->isOverlayScrollbar() && (relevancy == OverlayScrollbarSizeRelevancy::IgnoreOverlayScrollbarSize || !hBar->shouldParticipateInHitTesting()))
        return 0;

    if (!hBar && !isHorizontalWritingMode && !(scrollbarGutterStyle().isAuto() || usesOverlayScrollbars()))
        return ScrollbarTheme::theme().scrollbarThickness(scrollbarStyle(), scrollbarWidthStyle());

    if (!hBar || !showsOverflowControls())
        return 0;

    return hBar->height();
}

// overscroll-behavior only applies in an axis the box can scroll in, so a single-axis scroll container doesn't stop
// scroll chaining in its overflow: clip axis (https://github.com/w3c/csswg-drafts/issues/12289).
OverscrollBehavior RenderLayerScrollableArea::horizontalOverscrollBehavior() const
{
    if (!m_layer->renderBox())
        return OverscrollBehavior::Auto;
    CheckedRef style = m_layer->renderer().style();
    return isScrollableOverflow(style->overflowX()) ? style->overscrollBehaviorX() : OverscrollBehavior::Auto;
}

OverscrollBehavior RenderLayerScrollableArea::verticalOverscrollBehavior() const
{
    if (!m_layer->renderBox())
        return OverscrollBehavior::Auto;
    CheckedRef style = m_layer->renderer().style();
    return isScrollableOverflow(style->overflowY()) ? style->overscrollBehaviorY() : OverscrollBehavior::Auto;
}

ScrollAxisLock RenderLayerScrollableArea::scrollAxisLock() const
{
    if (CheckedPtr renderer = m_layer->renderBox())
        return protect(renderer->style())->scrollAxisLock();
    return ScrollAxisLock::Auto;
}

Color RenderLayerScrollableArea::scrollbarThumbColorStyle() const
{
    if (CheckedPtr renderer = m_layer->renderBox())
        return protect(renderer->style())->usedScrollbarThumbColor();
    return { };
}

Color RenderLayerScrollableArea::scrollbarTrackColorStyle() const
{
    if (CheckedPtr renderer = m_layer->renderBox())
        return protect(renderer->style())->usedScrollbarTrackColor();
    return { };
}

Style::ScrollbarGutter RenderLayerScrollableArea::scrollbarGutterStyle()  const
{
    if (auto* renderer = m_layer->renderBox())
        return renderer->style().scrollbarGutter();
    return CSS::Keyword::Auto { };
}

std::optional<ScrollbarStyle> RenderLayerScrollableArea::scrollbarStyleOverride() const
{
    return m_layer->page().scrollbarStyleOverride();
}

ScrollbarWidth RenderLayerScrollableArea::scrollbarWidthStyle()  const
{
    if (m_layer->renderBox())
        return Style::toPlatform(m_layer->renderer().style().scrollbarWidth());
    return ScrollbarWidth::Auto;
}

std::optional<ScrollbarColor> RenderLayerScrollableArea::scrollbarColorStyle() const
{
    if (m_layer->renderBox()) {
        if (auto value = m_layer->renderer().style().scrollbarColor().tryValue()) {
            Style::ColorResolver colorResolver { m_layer->renderer().style() };
            return ScrollbarColor {
                .thumbColor = colorResolver.colorResolvingCurrentColorApplyingColorFilter(value->thumb),
                .trackColor = colorResolver.colorResolvingCurrentColorApplyingColorFilter(value->track)
            };
        }
    }

    return { };
}

bool RenderLayerScrollableArea::hasOverflowControls() const
{
    return m_hBar || m_vBar || m_scrollCorner || m_layer->renderer().style().resize() != Style::Resize::None;
}

bool RenderLayerScrollableArea::positionOverflowControls(const IntSize& offsetFromRoot)
{
    if (!m_hBar && !m_vBar && !m_layer->canResize())
        return false;

    if (!m_layer->renderBox())
        return false;

    auto rects = overflowControlsRects();
    bool changed = false;

    if (RefPtr vBar = m_vBar) {
        rects.verticalScrollbar.move(offsetFromRoot);
        if (vBar->frameRect() != rects.verticalScrollbar) {
            vBar->setFrameRect(rects.verticalScrollbar);
            changed = true;
        }
    }

    if (RefPtr hBar = m_hBar) {
        rects.horizontalScrollbar.move(offsetFromRoot);
        if (hBar->frameRect() != rects.horizontalScrollbar) {
            hBar->setFrameRect(rects.horizontalScrollbar);
            changed = true;
        }
    }

    if (m_scrollCorner && protect(*m_scrollCorner)->borderBoxRectInContainer() != rects.scrollCorner) {
        m_scrollCorner->setBorderBoxInContainer(rects.scrollCorner);
        changed = true;
    }

    if (m_resizer && protect(*m_resizer)->borderBoxRectInContainer() != rects.resizer) {
        m_resizer->setBorderBoxInContainer(rects.resizer);
        changed = true;
    }
    return changed;
}

void RenderLayerScrollableArea::computeScrollDimensions()
{
    m_scrollDimensionsDirty = false;

    CheckedPtr box = m_layer->renderBox();

    auto overflowRect = box->layoutOverflowRect();

    m_scrollWidth = roundToInt(overflowRect.width());
    m_scrollHeight = roundToInt(overflowRect.height());

    computeScrollOrigin();
    computeHasCompositedScrollableOverflow(LayoutUpToDate::Yes);
}

void RenderLayerScrollableArea::computeScrollOrigin()
{
    CheckedPtr box = m_layer->renderBox();

    auto overflowRect = box->layoutOverflowRect();
    box->blockStartRelativeToPhysical(overflowRect);

    // Overflow in a clip axis is unreachable. Together with contentsSize(), ignoring it here makes the
    // scroll origin the only scroll position in that axis.
    int scrollableLeftOverflow = isLockedToScrollOrigin(ScrollEventAxis::Horizontal) ? 0 : roundToInt(overflowRect.x() - box->borderLeft());
    if (shouldPlaceVerticalScrollbarOnLeft())
        scrollableLeftOverflow -= verticalScrollbarWidth(OverlayScrollbarSizeRelevancy::IgnoreOverlayScrollbarSize, box->writingMode().isHorizontal());

    int scrollableTopOverflow = isLockedToScrollOrigin(ScrollEventAxis::Vertical) ? 0 : roundToInt(overflowRect.y() - box->borderTop());
    setScrollOrigin(IntPoint(-scrollableLeftOverflow, -scrollableTopOverflow));

    // Horizontal scrollbar offsets depend on the scroll origin when vertical
    // scrollbars are on the left.
    if (RefPtr hBar = m_hBar)
        hBar->offsetDidChange();
}

void RenderLayerScrollableArea::computeHasCompositedScrollableOverflow(LayoutUpToDate layoutUpToDate)
{
    bool hasCompositedScrollableOverflow = m_hasCompositedScrollableOverflow;

    switch (layoutUpToDate) {
    case LayoutUpToDate::No:
        // If layout is not up to date, the only thing we can reliably know is that style prevents overflow scrolling.
        if (!canUseCompositedScrolling())
            hasCompositedScrollableOverflow = false;
        break;
    case LayoutUpToDate::Yes:
        hasCompositedScrollableOverflow = canUseCompositedScrolling() && (hasScrollableHorizontalOverflow() || hasScrollableVerticalOverflow());
        break;
    }

    if (hasCompositedScrollableOverflow == m_hasCompositedScrollableOverflow)
        return;

    m_layer->setSelfAndDescendantsNeedPositionUpdate();

    // Whether this layer does composited scrolling affects the configuration of descendant sticky layers. We have to
    // dirty from the enclosing stacking context because overflow scroll doesn't create stacking context so those
    // containing block descendants may not be paint-order descendants, and the compositing dirty bits on RenderLayer act in paint order.
    if (auto* paintParent = m_layer->stackingContext())
        paintParent->setDescendantsNeedUpdateBackingAndHierarchyTraversal();

    m_hasCompositedScrollableOverflow = hasCompositedScrollableOverflow;
    if (m_hasCompositedScrollableOverflow) {
        CheckedRef layer = *m_layer;
        protect(layer->compositor())->layerGainedCompositedScrollableOverflow(layer);
    }
}

bool RenderLayerScrollableArea::hasScrollableHorizontalOverflow() const
{
    return hasHorizontalOverflow() && m_layer->renderBox()->scrollsOverflowX();
}

bool RenderLayerScrollableArea::hasScrollableVerticalOverflow() const
{
    return hasVerticalOverflow() && m_layer->renderBox()->scrollsOverflowY();
}

bool RenderLayerScrollableArea::hasHorizontalOverflow() const
{
    ASSERT(!m_scrollDimensionsDirty);

    return scrollWidth() > roundToInt(protect(m_layer->renderBox())->paddingBoxWidth());
}

bool RenderLayerScrollableArea::hasVerticalOverflow() const
{
    ASSERT(!m_scrollDimensionsDirty);

    return scrollHeight() > roundToInt(protect(m_layer->renderBox())->paddingBoxHeight());
}

void RenderLayerScrollableArea::updateScrollbarPresenceAndState(std::optional<bool> hasHorizontalOverflow, std::optional<bool> hasVerticalOverflow)
{
    CheckedPtr box = m_layer->renderBox();
    ASSERT(box);

    enum class ScrollbarState {
        NoScrollbar,
        Enabled,
        Disabled
    };

    auto scrollbarForAxis = [&](ScrollbarOrientation orientation) -> RefPtr<Scrollbar>& {
        return orientation == ScrollbarOrientation::Horizontal ? m_hBar : m_vBar;
    };

    auto stateForScrollbar = [&](ScrollbarOrientation orientation, std::optional<bool> hasOverflow, ScrollbarState nonScrollableState) {
        if (hasOverflow)
            return *hasOverflow ? ScrollbarState::Enabled : nonScrollableState;
        
        // If we don't have information about overflow (because we haven't done layout yet), just return the current state of the scrollbar.
        auto* existingScrollbar = scrollbarForAxis(orientation).get();
        return (existingScrollbar && existingScrollbar->enabled()) ? ScrollbarState::Enabled : nonScrollableState;
    };

    auto stateForScrollbarOnAxis = [&](ScrollbarOrientation orientation, std::optional<bool> hasOverflow) {
        if (box->hasAlwaysPresentScrollbar(orientation))
            return stateForScrollbar(orientation, hasOverflow, ScrollbarState::Disabled);

        if (box->hasAutoScrollbar(orientation))
            return stateForScrollbar(orientation, hasOverflow, ScrollbarState::NoScrollbar);

        return ScrollbarState::NoScrollbar;
    };

    auto horizontalBarState = stateForScrollbarOnAxis(ScrollbarOrientation::Horizontal, hasHorizontalOverflow);
    setHasHorizontalScrollbar(horizontalBarState != ScrollbarState::NoScrollbar);
    if (horizontalBarState != ScrollbarState::NoScrollbar)
        Ref { *m_hBar }->setEnabled(horizontalBarState == ScrollbarState::Enabled);

    auto verticalBarState = stateForScrollbarOnAxis(ScrollbarOrientation::Vertical, hasVerticalOverflow);
    setHasVerticalScrollbar(verticalBarState != ScrollbarState::NoScrollbar);
    if (verticalBarState != ScrollbarState::NoScrollbar)
        Ref { *m_vBar }->setEnabled(verticalBarState == ScrollbarState::Enabled);
}

void RenderLayerScrollableArea::updateScrollbarsAfterStyleChange(const Style::ComputedStyle* oldStyle)
{
    // Overflow is a box concept.
    CheckedPtr box = m_layer->renderBox();
    if (!box)
        return;

    // List box parts handle the scrollbars by themselves so we have nothing to do.
    if (box->style().usedAppearance() == StyleAppearance::Listbox)
        return;

    bool hadVerticalScrollbar = hasVerticalScrollbar();
    updateScrollbarPresenceAndState();
    bool hasVerticalScrollbar = this->hasVerticalScrollbar();

    if (hadVerticalScrollbar != hasVerticalScrollbar || (hasVerticalScrollbar && oldStyle && oldStyle->shouldPlaceVerticalScrollbarOnLeft() != box->style().shouldPlaceVerticalScrollbarOnLeft()))
        computeScrollOrigin();

    if (!m_scrollDimensionsDirty)
        updateScrollableAreaSet(hasScrollableHorizontalOverflow() || hasScrollableVerticalOverflow());

    const auto scrollbarsHaveDarkAppearance = useDarkAppearanceForScrollbars();
    if (scrollbarsHaveDarkAppearance != m_useDarkAppearanceForScrollbars) {
        m_useDarkAppearanceForScrollbars = scrollbarsHaveDarkAppearance;
        m_layer->setNeedsCompositingGeometryUpdate();
        // The scroll corner must be repainted to match the new scrollbar appearance.
        invalidateScrollCorner(scrollCornerRect());
    }
}

// This is called from layout code (before updateLayerPositions).
std::optional<ScrollbarUpdateScope> RenderLayerScrollableArea::updateScrollInfoAfterLayout()
{
    CheckedPtr box = m_layer->renderBox();
    if (!box)
        return { };

    m_scrollDimensionsDirty = true;
    auto originalScrollPosition = scrollPosition();

    computeScrollDimensions();
    protect(*m_layer)->updateSelfPaintingLayer();

    // FIXME: Ensure that offsets are also updated in case of programmatic style changes.
    // https://bugs.webkit.org/show_bug.cgi?id=135964
    updateSnapOffsets();

    if (!box->isHTMLMarquee() && !isRubberBandInProgress() && !isUserScrollInProgress()) {
        // Layout may cause us to be at an invalid scroll position. In this case we need
        // to pull our scroll offsets back to the max (or push them up to the min).
        auto scrollOffset = this->scrollOffset();
        if (scrollOffset != minimumScrollOffset()) {
            auto clampedScrollOffset = clampScrollOffset(scrollOffset);
            if (clampedScrollOffset != scrollOffset)
                scrollToOffset(clampedScrollOffset);
        }
    }

    // List box parts handle the scrollbars by themselves so we have nothing to do.
    if (box->style().usedAppearance() == StyleAppearance::Listbox)
        return { };

    bool hadHorizontalScrollbar = hasHorizontalScrollbar();
    bool hadVerticalScrollbar = hasVerticalScrollbar();

    bool hasHorizontalOverflow = this->hasHorizontalOverflow();
    bool hasVerticalOverflow = this->hasVerticalOverflow();

    updateScrollbarPresenceAndState(hasHorizontalOverflow, hasVerticalOverflow);

    // Scrollbars with auto behavior may need to lay out again if scrollbars got added or removed.
    EnumSet<ScrollbarOrientation> autoScrollbarChanges;
    if (box->hasAutoScrollbar(ScrollbarOrientation::Horizontal) && (hadHorizontalScrollbar != hasHorizontalScrollbar()))
        autoScrollbarChanges.add(ScrollbarOrientation::Horizontal);

    if (box->hasAutoScrollbar(ScrollbarOrientation::Vertical) && (hadVerticalScrollbar != hasVerticalScrollbar()))
        autoScrollbarChanges.add(ScrollbarOrientation::Vertical);

    if (!autoScrollbarChanges.isEmpty()) {
        if (autoScrollbarChanges.contains(ScrollbarOrientation::Vertical) && shouldPlaceVerticalScrollbarOnLeft())
            computeScrollOrigin();
        protect(*m_layer)->updateSelfPaintingLayer();
    }

    return std::optional<ScrollbarUpdateScope> { std::in_place, *this, originalScrollPosition, autoScrollbarChanges, hasHorizontalOverflow ? HasHorizontalOverflow::Yes : HasHorizontalOverflow::No, hasVerticalOverflow ? HasVerticalOverflow::Yes : HasVerticalOverflow::No };
}

void RenderLayerScrollableArea::updateScrollbarSteps()
{
    if (!m_hBar && !m_vBar)
        return;

    CheckedPtr box = m_layer->renderBox();
    ASSERT(box);

    LayoutRect paddedLayerBounds(0_lu, 0_lu, box->paddingBoxWidth(), box->paddingBoxHeight());
    paddedLayerBounds.contract(box->scrollPaddingForViewportRect(paddedLayerBounds));

    // Set up the  page step/line step.
    if (RefPtr hBar = m_hBar) {
        int width = roundToInt(paddedLayerBounds.width());
        hBar->setSteps(Scrollbar::pixelsPerLineStep(width), Scrollbar::pageStep(width));
    }
    if (RefPtr vBar = m_vBar) {
        int height = roundToInt(paddedLayerBounds.height());
        vBar->setSteps(Scrollbar::pixelsPerLineStep(height), Scrollbar::pageStep(height));
    }
}

bool RenderLayerScrollableArea::overflowControlsIntersectRect(const IntRect& localRect) const
{
    auto rects = overflowControlsRects();

    if (rects.horizontalScrollbar.intersects(localRect))
        return true;

    if (rects.verticalScrollbar.intersects(localRect))
        return true;

    if (rects.scrollCorner.intersects(localRect))
        return true;

    if (rects.resizer.intersects(localRect))
        return true;

    return false;
}

bool RenderLayerScrollableArea::showsOverflowControls() const
{
#if PLATFORM(IOS_FAMILY)
    // On iOS, the scrollbars are made in the UI process.
    return !canUseCompositedScrolling();
#endif

    return true;
}

void RenderLayerScrollableArea::paintOverflowControls(GraphicsContext& context, OptionSet<PaintBehavior> paintBehavior, const IntPoint& paintOffset, const IntRect& damageRect, bool paintingOverlayControls)
{
    // Don't do anything if we have no overflow.
    auto& renderer = m_layer->renderer();
    if (!renderer.hasNonVisibleOverflow())
        return;

    if (!showsOverflowControls())
        return;

    // Overlay scrollbars paint in a second pass through the layer tree so that they will paint
    // on top of everything else. If this is the normal painting pass, paintingOverlayControls
    // will be false, and we should just tell the root layer that there are overlay scrollbars
    // that need to be painted. That will cause the second pass through the layer tree to run,
    // and we'll paint the scrollbars then. In the meantime, cache tx and ty so that the
    // second pass doesn't need to re-enter the RenderTree to get it right.
    if (hasOverlayScrollbars() && !paintingOverlayControls) {
        m_cachedOverlayScrollbarOffset = paintOffset;

        // It's not necessary to do the second pass if the scrollbars paint into layers.
        if ((m_hBar && layerForHorizontalScrollbar()) || (m_vBar && layerForVerticalScrollbar()))
            return;
        IntRect localDamageRect = damageRect;
        localDamageRect.moveBy(-paintOffset);
        if (!overflowControlsIntersectRect(localDamageRect))
            return;

        CheckedPtr paintingRoot = m_layer->enclosingCompositingLayer();
        if (!paintingRoot)
            paintingRoot = renderer.view().layer();

        if (auto* scrollableArea = paintingRoot->scrollableArea())
            scrollableArea->setContainsDirtyOverlayScrollbars(true);
        return;
    }

    // This check is required to avoid painting custom CSS scrollbars twice.
    if (paintingOverlayControls && !hasOverlayScrollbars())
        return;

    IntPoint adjustedPaintOffset = paintOffset;
    if (paintingOverlayControls)
        adjustedPaintOffset = m_cachedOverlayScrollbarOffset;

    std::optional<RenderLayer::OverflowControlRects> controlRects;

    auto layerForScrollbar = [&](ScrollbarOrientation orientation) -> GraphicsLayer* {
        switch (orientation) {
        case ScrollbarOrientation::Horizontal:
            return layerForHorizontalScrollbar();
        case ScrollbarOrientation::Vertical:
            return layerForVerticalScrollbar();
        }
        return nullptr;
    };

    auto paintScrollBarIfNecessary = [&](RefPtr<Scrollbar> scrollbar, IntRect damageRect) {
        if (!scrollbar)
            return;

        if (layerForScrollbar(scrollbar->orientation()) && !paintBehavior.contains(PaintBehavior::FlattenCompositingLayers))
            return;

        if (!controlRects)
            controlRects = overflowControlsRects();

        auto contentPaintOffset = adjustedPaintOffset + controlRects->scrollbarRect(scrollbar->orientation()).location();
        auto widgetLocation = scrollbar->location();
        auto widgetPaintOffset = contentPaintOffset - widgetLocation;

        auto stateSaver = GraphicsContextStateSaver { context, false };

        if (!widgetPaintOffset.isZero()) {
            stateSaver.save();
            context.translate(widgetPaintOffset);
            damageRect.move(-widgetPaintOffset.width(), -widgetPaintOffset.height());
        }

        OptionSet<ScrollbarPaintBehavior> scrollbarPaintBehavior;
        if (paintBehavior.contains(PaintBehavior::Snapshotting))
            scrollbarPaintBehavior.add(ScrollbarPaintBehavior::Snapshot);
        scrollbar->paint(context, damageRect, scrollbarPaintBehavior);
    };

    paintScrollBarIfNecessary(m_hBar, damageRect);
    paintScrollBarIfNecessary(m_vBar, damageRect);

    if (layerForScrollCorner() && !paintBehavior.contains(PaintBehavior::FlattenCompositingLayers))
        return;

    if (!controlRects)
        controlRects = overflowControlsRects();

    // We fill our scroll corner with white if we have a scrollbar that doesn't run all the way up to the
    // edge of the box.
    paintScrollCorner(context, adjustedPaintOffset, controlRects->scrollCorner, damageRect);

    // Paint our resizer last, since it sits on top of the scroll corner.
    paintResizer(context, adjustedPaintOffset, controlRects->resizer, damageRect);
}

void RenderLayerScrollableArea::paintScrollCorner(GraphicsContext& context, const IntPoint& paintOffset, const IntRect& scrollCornerRect, const IntRect& damageRect)
{
    IntRect absRect = scrollCornerRect;
    absRect.moveBy(paintOffset);
    if (!absRect.intersects(damageRect))
        return;

    if (context.invalidatingControlTints()) {
        updateScrollCornerStyle();
        return;
    }

    if (m_scrollCorner) {
        protect(*m_scrollCorner)->paintIntoRect(context, paintOffset, absRect);
        return;
    }

    // We don't want to paint a corner if we have overlay scrollbars, since we need
    // to see what is behind it.
    if (!hasOverlayScrollbars())
        ScrollbarTheme::theme().paintScrollCorner(*this, context, absRect);
}

void RenderLayerScrollableArea::paintResizer(GraphicsContext& context, const LayoutPoint& paintOffset, const IntRect& resizerRect, const LayoutRect& damageRect)
{
    auto& renderer = m_layer->renderer();
    if (renderer.style().resize() == Style::Resize::None)
        return;

    LayoutRect resizerAbsRect = resizerRect;
    resizerAbsRect.moveBy(paintOffset);
    if (!resizerAbsRect.intersects(damageRect))
        return;

    if (context.invalidatingControlTints()) {
        updateResizerStyle();
        return;
    }

    if (m_resizer) {
        protect(*m_resizer)->paintIntoRect(context, paintOffset, resizerAbsRect);
        return;
    }

    renderer.theme().paintPlatformResizer(renderer, context, resizerAbsRect);

    // Draw a frame around the resizer if there are any scrollbars present.
    if (!hasOverlayScrollbars() && (m_vBar || m_hBar) && renderer.style().scrollbarWidth() != Style::ScrollbarWidth::None)
        renderer.theme().paintPlatformResizerFrame(renderer, context, resizerAbsRect);
}

bool RenderLayerScrollableArea::hitTestOverflowControls(HitTestResult& result, const IntPoint& localPoint)
{
    if (!m_hBar && !m_vBar && !m_layer->canResize())
        return false;

    auto rects = overflowControlsRects();

    auto& renderer = m_layer->renderer();
    if (renderer.style().resize() != Style::Resize::None) {
        if (rects.resizer.contains(localPoint))
            return true;
    }

    // FIXME: We should hit test the m_scrollCorner and pass it back through the result.
    if (RefPtr vBar = m_vBar; vBar && vBar->shouldParticipateInHitTesting()) {
        if (rects.verticalScrollbar.contains(localPoint)) {
            result.setScrollbar(vBar.get());
            return true;
        }
    }

    if (RefPtr hBar = m_hBar; hBar && hBar->shouldParticipateInHitTesting()) {
        if (rects.horizontalScrollbar.contains(localPoint)) {
            result.setScrollbar(hBar.get());
            return true;
        }
    }

    return false;
}

bool RenderLayerScrollableArea::scroll(ScrollDirection direction, ScrollGranularity granularity, unsigned stepCount)
{
    return ScrollableArea::scroll(direction, granularity, stepCount);
}

bool RenderLayerScrollableArea::isActive() const
{
    return m_layer->page().focusController().isActive();
}

IntPoint RenderLayerScrollableArea::lastKnownMousePositionInView() const
{
    return protect(m_layer->renderer().view().frameView())->lastKnownMousePositionInView();
}

bool RenderLayerScrollableArea::isHandlingWheelEvent() const
{
    return m_layer->renderer().frame().eventHandler().isHandlingWheelEvent();
}

bool RenderLayerScrollableArea::useDarkAppearance() const
{
    return protect(m_layer->renderer())->useDarkAppearance();
}

void RenderLayerScrollableArea::updateSnapOffsets()
{
    // FIXME: Extend support beyond HTMLElements.
    RefPtr enclosingElement = m_layer->enclosingElement();
    if (!is<HTMLElement>(enclosingElement))
        return;

    CheckedPtr box = enclosingElement->renderBox();
    if (!box)
        return;

    if (!mayHaveScrollSnappedBoxes(*box)) {
        clearSnapOffsets();
        return;
    }
    updateSnapOffsetsForScrollableArea(*this, *box, protect(box->style()), box->paddingBoxRect(), box->style().writingMode(), protect(m_layer->renderer().document().focusedElement()), protect(m_layer->renderer().document().cssTarget()));
}

bool RenderLayerScrollableArea::prefersSmoothScrolling() const
{
    CheckedPtr box = m_layer->renderBox();
    return box && useSmoothScrolling(ScrollBehavior::Auto, protect(box->element()));
}

bool RenderLayerScrollableArea::isScrollSnapInProgress() const
{
    if (!scrollsOverflow())
        return false;

    if (RefPtr scrollingCoordinator = protect(m_layer->page())->scrollingCoordinator()) {
        if (scrollingCoordinator->isScrollSnapInProgress(scrollingNodeID()))
            return true;
    }

    if (auto* scrollAnimator = existingScrollAnimator())
        return scrollAnimator->isScrollSnapInProgress();

    return false;
}

bool RenderLayerScrollableArea::scrollAnimatorEnabled() const
{
    return m_layer->page().settings().scrollAnimatorEnabled();
}

void RenderLayerScrollableArea::paintOverlayScrollbars(GraphicsContext& context, const LayoutRect& damageRect, OptionSet<PaintBehavior> paintBehavior, RenderObject* subtreePaintRoot)
{
    if (!m_containsDirtyOverlayScrollbars)
        return;

    RenderLayer::LayerPaintingInfo paintingInfo(m_layer.get(), enclosingIntRect(damageRect), paintBehavior, LayoutSize(), subtreePaintRoot);
    protect(*m_layer)->paintLayer(context, paintingInfo, RenderLayer::PaintLayerFlag::PaintingOverlayScrollbars);

    m_containsDirtyOverlayScrollbars = false;
}

bool RenderLayerScrollableArea::hitTestResizerInFragments(const LayerFragments& layerFragments, const HitTestLocation& hitTestLocation, LayoutPoint& pointInFragment) const
{
    if (layerFragments.isEmpty())
        return false;

    auto& renderer = m_layer->renderer();
    if (!renderer.visibleToHitTesting())
        return false;

    auto borderBoxRect = snappedIntRect(downcast<RenderBox>(renderer).borderBoxRect());
    auto rects = overflowControlsRects();

    auto cornerRectInFragment = [&](const IntRect& fragmentBounds, const IntRect& resizerRect) {
        if (shouldPlaceVerticalScrollbarOnLeft()) {
            IntSize offsetFromBottomLeft = borderBoxRect.minXMaxYCorner() - resizerRect.minXMaxYCorner();
            return IntRect { fragmentBounds.minXMaxYCorner() - offsetFromBottomLeft - IntSize { 0, resizerRect.height() }, resizerRect.size() };
        }
        IntSize offsetFromBottomRight = borderBoxRect.maxXMaxYCorner() - resizerRect.maxXMaxYCorner();
        return IntRect { fragmentBounds.maxXMaxYCorner() - offsetFromBottomRight - resizerRect.size(), resizerRect.size() };
    };

    for (int i = layerFragments.size() - 1; i >= 0; --i) {
        const LayerFragment& fragment = layerFragments.at(i);
        auto resizerRectInFragment = cornerRectInFragment(snappedIntRect(fragment.layerBounds()), rects.resizer);
        if (fragment.dirtyBackgroundRect().intersects(hitTestLocation) && resizerRectInFragment.contains(hitTestLocation.roundedPoint())) {
            pointInFragment = toLayoutPoint(hitTestLocation.point() - fragment.layerBounds().location());
            return true;
        }
    }

    return false;
}

GraphicsLayer* RenderLayerScrollableArea::layerForHorizontalScrollbar() const
{
    return m_layer->backing() ? m_layer->backing()->layerForHorizontalScrollbar() : nullptr;
}

GraphicsLayer* RenderLayerScrollableArea::layerForVerticalScrollbar() const
{
    return m_layer->backing() ? m_layer->backing()->layerForVerticalScrollbar() : nullptr;
}

GraphicsLayer* RenderLayerScrollableArea::layerForScrollCorner() const
{
    return m_layer->backing() ? m_layer->backing()->layerForScrollCorner() : nullptr;
}

bool RenderLayerScrollableArea::scrollingMayRevealBackground() const
{
    return scrollsOverflow() || usesCompositedScrolling();
}
bool RenderLayerScrollableArea::isVisibleToHitTesting() const
{
    auto& renderer = m_layer->renderer();
    Ref frameView = renderer.view().frameView();
    return renderer.visibleToHitTesting() && frameView->isVisibleToHitTesting();
}

void RenderLayerScrollableArea::updateScrollableAreaSet(bool hasOverflow)
{
    auto& renderer = m_layer->renderer();
    Ref frameView = renderer.view().frameView();

    bool isVisibleToHitTest = renderer.visibleToHitTesting();
    if (RefPtr owner = frameView->frame().ownerElement())
        isVisibleToHitTest &= owner->renderer() && protect(owner->renderer())->visibleToHitTesting();

    bool needsToBeRegistered = (hasOverflow && isVisibleToHitTest) || scrollAnimationStatus() == ScrollAnimationStatus::Animating;
    bool addedOrRemoved = false;

    if (needsToBeRegistered) {
        if (!m_registeredScrollableArea) {
            addedOrRemoved = frameView->addScrollableArea(this);
            m_registeredScrollableArea = true;
        }
    } else if (m_registeredScrollableArea) {
        addedOrRemoved = frameView->removeScrollableArea(this);
        m_registeredScrollableArea = false;
    }

#if ENABLE(IOS_TOUCH_EVENTS)
    if (addedOrRemoved) {
        if (needsToBeRegistered && !canUseCompositedScrolling())
            registerAsTouchEventListenerForScrolling();
        else {
            // We only need the touch listener for unaccelerated overflow scrolling, so if we became
            // accelerated, remove ourselves as a touch event listener.
            unregisterAsTouchEventListenerForScrolling();
        }
    }
#else
    UNUSED_VARIABLE(addedOrRemoved);
#endif
}

void RenderLayerScrollableArea::registerScrollableAreaForAnimatedScroll()
{
    auto& renderer = m_layer->renderer();
    Ref frameView = renderer.view().frameView();
    if (!m_registeredScrollableArea) {
        frameView->addScrollableAreaForAnimatedScroll(this);
        m_isRegisteredForAnimatedScroll = true;
    }
}

void RenderLayerScrollableArea::updateScrollCornerStyle()
{
    auto& renderer = m_layer->renderer();
    CheckedPtr actualRenderer = rendererForScrollbar(renderer);
    auto corner = (renderer.hasNonVisibleOverflow() && !renderer.style().usesStandardScrollbarStyle()) ? actualRenderer->resolvePseudoElementStyle({ PseudoElementType::WebKitScrollbarCorner }, protect(&actualRenderer->style()).get()) : nullptr;

    if (!corner) {
        clearScrollCorner();
        return;
    }

    if (!m_scrollCorner) {
        m_scrollCorner = createRenderer<RenderScrollbarPart>(protect(renderer.document()), makeUniqueRefFromNonNullUniquePtr(WTF::move(corner)));
        // FIXME: A renderer should be a child of its parent!
        m_scrollCorner->setParent(&renderer);
        protect(*m_scrollCorner)->initializeStyle();
    } else
        protect(*m_scrollCorner)->setStyle(makeUniqueRefFromNonNullUniquePtr(WTF::move(corner)));
}

void RenderLayerScrollableArea::clearScrollCorner()
{
    if (!m_scrollCorner)
        return;
    m_scrollCorner->setParent(nullptr);
    m_scrollCorner = nullptr;
}

void RenderLayerScrollableArea::updateResizerStyle()
{
    if (!m_resizer && !m_layer->canResize())
        return;

    auto& renderer = m_layer->renderer();
    CheckedPtr actualRenderer = rendererForScrollbar(renderer);
    auto resizer = renderer.hasNonVisibleOverflow() ? actualRenderer->resolvePseudoElementStyle({ PseudoElementType::WebKitResizer }, protect(&actualRenderer->style()).get()) : nullptr;

    if (!resizer) {
        clearResizer();
        return;
    }

    if (!m_resizer) {
        m_resizer = createRenderer<RenderScrollbarPart>(protect(renderer.document()), makeUniqueRefFromNonNullUniquePtr(WTF::move(resizer)));
        // FIXME: A renderer should be a child of its parent!
        m_resizer->setParent(&renderer);
        protect(*m_resizer)->initializeStyle();
    } else
        protect(*m_resizer)->setStyle(makeUniqueRefFromNonNullUniquePtr(WTF::move(resizer)));
}

void RenderLayerScrollableArea::clearResizer()
{
    if (!m_resizer)
        return;
    m_resizer->setParent(nullptr);
    m_resizer = nullptr;
}

void RenderLayerScrollableArea::updateAllScrollbarRelatedStyle()
{
    if (RefPtr hBar = m_hBar)
        hBar->styleChanged();
    if (RefPtr vBar = m_vBar)
        vBar->styleChanged();
    updateScrollCornerStyle();
    updateResizerStyle();
}

// FIXME: this is only valid after we've made layers.
bool RenderLayerScrollableArea::usesCompositedScrolling() const
{
    return hasCompositedScrollableOverflow() && m_layer->isComposited();
}

static inline int adjustedScrollDelta(int beginningDelta)
{
    // This implemention matches Firefox's.
    // http://mxr.mozilla.org/firefox/source/toolkit/content/widgets/browser.xml#856.
    const int speedReducer = 12;

    int adjustedDelta = beginningDelta / speedReducer;
    if (adjustedDelta > 1)
        adjustedDelta = static_cast<int>(adjustedDelta * sqrt(static_cast<double>(adjustedDelta))) - 1;
    else if (adjustedDelta < -1)
        adjustedDelta = static_cast<int>(adjustedDelta * sqrt(static_cast<double>(-adjustedDelta))) + 1;

    return adjustedDelta;
}

static inline IntSize adjustedScrollDelta(const IntSize& delta)
{
    return IntSize(adjustedScrollDelta(delta.width()), adjustedScrollDelta(delta.height()));
}

void RenderLayerScrollableArea::panScrollFromPoint(const IntPoint& sourcePoint)
{
    IntPoint lastKnownMousePosition = flooredIntPoint(m_layer->renderer().frame().eventHandler().lastKnownMousePosition());

    // We need to check if the last known mouse position is out of the window. When the mouse is out of the window, the position is incoherent
    static IntPoint previousMousePosition;
    if (lastKnownMousePosition.x() < 0 || lastKnownMousePosition.y() < 0)
        lastKnownMousePosition = previousMousePosition;
    else
        previousMousePosition = lastKnownMousePosition;

    IntSize delta = lastKnownMousePosition - sourcePoint;

    if (std::abs(delta.width()) <= ScrollView::noPanScrollRadius) // at the center we let the space for the icon
        delta.setWidth(0);
    if (std::abs(delta.height()) <= ScrollView::noPanScrollRadius)
        delta.setHeight(0);

    scrollByRecursively(adjustedScrollDelta(delta));
}

static LayoutRect computeLocalExposeRect(const LayoutRect& absoluteRect, RenderBox* box)
{
    return LayoutRect { box->absoluteToLocalQuad(FloatQuad(FloatRect(absoluteRect))).boundingBox() };
}

LayoutRect RenderLayerScrollableArea::scrollRectToVisible(const LayoutRect& absoluteRect, const ScrollRectToVisibleOptions& options)
{
    CheckedPtr box = layer().renderBox();
    ASSERT(box);

    auto scrollingViewport = box->paddingBoxRect();

    auto scrollPadding = box->scrollPaddingForViewportRect(scrollingViewport);
    if ((scrollPadding.left() + scrollPadding.right()) > scrollingViewport.width()) {
        auto shrinkFactor = static_cast<float>(scrollingViewport.width()) / (scrollPadding.left() + scrollPadding.right());
        scrollPadding.left() *= shrinkFactor;
        scrollPadding.right() *= shrinkFactor;
    }

    if ((scrollPadding.top() + scrollPadding.bottom()) > scrollingViewport.height()) {
        auto shrinkFactor = static_cast<float>(scrollingViewport.height()) / (scrollPadding.top() + scrollPadding.bottom());
        scrollPadding.top() *= shrinkFactor;
        scrollPadding.bottom() *= shrinkFactor;
    }

    auto scrollingViewportWithPadding = scrollingViewport;
    scrollingViewportWithPadding.contract(scrollPadding);

    auto localExposeRect = computeLocalExposeRect(absoluteRect, box);
    std::optional<LayoutRect> localVisiblityRect;
    if (options.visibilityCheckRect)
        localVisiblityRect = computeLocalExposeRect(*options.visibilityCheckRect, box);

    auto revealRect = getRectToExposeForScrollIntoView(scrollingViewportWithPadding, localExposeRect, options.alignX, options.alignY, localVisiblityRect);
    revealRect.move(-scrollingViewportWithPadding.x(), -scrollingViewportWithPadding.y());

    auto scrollPositionOptions = ScrollPositionChangeOptions::createProgrammatic();
    if (!box->frame().eventHandler().autoscrollInProgress() && box->element() && useSmoothScrolling(options.behavior, protect(box->element()).get()))
        scrollPositionOptions.animated = ScrollIsAnimated::Yes;

    if (auto result = updateScrollPositionForScrollIntoView(scrollPositionOptions, toLayoutSize(revealRect.location()), localExposeRect))
        return result.value();

    return absoluteRect;
}

std::optional<LayoutRect> RenderLayerScrollableArea::updateScrollPositionForScrollIntoView(const ScrollPositionChangeOptions& options, const LayoutSize& revealOffset, const LayoutRect& localExposeRect)
{
    CheckedPtr box = m_layer->renderBox();
    ASSERT(box);

    ScrollOffset clampedScrollOffset = clampScrollOffset(scrollOffset() + roundedIntSize(revealOffset));
    if (clampedScrollOffset == scrollOffset() && scrollAnimationStatus() == ScrollAnimationStatus::NotAnimating)
        return std::nullopt;

    ScrollOffset oldScrollOffset = scrollOffset();
    ScrollOffset realScrollOffset = scrollToOffset(clampedScrollOffset, options);

    IntSize scrollOffsetDifference = realScrollOffset - oldScrollOffset;
    auto localExposeRectScrolled = localExposeRect;
    localExposeRectScrolled.move(-scrollOffsetDifference);
    return LayoutRect(box->localToAbsoluteQuad(FloatQuad(FloatRect(localExposeRectScrolled)), MapCoordinatesMode::UseTransforms).boundingBox());
}

void RenderLayerScrollableArea::scrollByRecursively(const IntSize& delta, ScrollableArea** scrolledArea)
{
    if (delta.isZero())
        return;

    auto& renderer = m_layer->renderer();
    bool restrictedByLineClamp = false;
    if (renderer.parent())
        restrictedByLineClamp = renderer.parent()->style().hasLegacyLineClamp();

    if (renderer.hasNonVisibleOverflow() && !restrictedByLineClamp) {
        ScrollOffset newScrollOffset = scrollOffset() + delta;
        scrollToOffset(newScrollOffset);
        if (scrolledArea)
            *scrolledArea = this;

        // If this layer can't do the scroll we ask the next layer up that can scroll to try
        IntSize remainingScrollOffset = newScrollOffset - scrollOffset();
        if (!remainingScrollOffset.isZero() && renderer.parent()) {
            // FIXME: This skips scrollable frames.
            if (CheckedPtr enclosingScrollableLayer = protect(*m_layer)->enclosingScrollableLayer(IncludeSelfOrNot::ExcludeSelf, CrossFrameBoundaries::Yes)) {
                if (CheckedPtr scrollableArea = enclosingScrollableLayer->scrollableArea())
                    scrollableArea->scrollByRecursively(remainingScrollOffset, scrolledArea);
            }

            protect(renderer.frame().eventHandler())->updateAutoscrollRenderer();
        }
    } else {
        // If we are here, we were called on a renderer that can be programmatically scrolled, but doesn't
        // have an overflow clip. Which means that it is a document node that can be scrolled.
        protect(renderer.view().frameView())->scrollBy(delta);
        if (scrolledArea)
            *scrolledArea = &renderer.view().frameView();

        // FIXME: If we didn't scroll the whole way, do we want to try looking at the frames ownerElement?
        // https://bugs.webkit.org/show_bug.cgi?id=28237
    }
}

bool RenderLayerScrollableArea::mockScrollbarsControllerEnabled() const
{
    return m_layer->renderer().settings().mockScrollbarsControllerEnabled();
}

void RenderLayerScrollableArea::logMockScrollbarsControllerMessage(const String& message) const
{
    protect(m_layer->renderer().document())->addConsoleMessage(MessageSource::Other, MessageLevel::Debug, makeString("RenderLayer: "_s, message));
}

String RenderLayerScrollableArea::debugDescription() const
{
    return protect(*m_layer)->debugDescription();
}

void RenderLayerScrollableArea::didStartScrollAnimation()
{
    protect(m_layer->page())->scheduleRenderingUpdate({ RenderingUpdateStep::Scroll });
}

void RenderLayerScrollableArea::animatedScrollDidEnd()
{
    if (m_isRegisteredForAnimatedScroll) {
        auto& renderer = m_layer->renderer();
        Ref frameView = renderer.view().frameView();
        m_isRegisteredForAnimatedScroll = false;
        frameView->removeScrollableAreaForAnimatedScroll(this);
    }
}

float RenderLayerScrollableArea::deviceScaleFactor() const
{
    return m_layer->renderer().documentState().deviceScaleFactor;
}

void RenderLayerScrollableArea::updateAnchorPositionedAfterScroll()
{
    Style::AnchorPositionEvaluator::updateScrollAdjustments(protect(m_layer->renderer().view()));
}

void RenderLayerScrollableArea::updateAnimationTriggersAfterScroll()
{
    if (CheckedPtr animationTriggersController = protect(m_layer->renderer().document())->animationTriggersController())
        animationTriggersController->scrollableAreaDidScroll(*this);
}

std::optional<FrameIdentifier> RenderLayerScrollableArea::rootFrameID() const
{
    return m_layer->renderer().frame().rootFrame().frameID();
}

void RenderLayerScrollableArea::scrollbarWidthChanged(ScrollbarWidth width)
{
    scrollbarsController().scrollbarWidthChanged(width);
    availableContentSizeChanged(AvailableSizeChangeReason::ScrollbarsChanged);
}

#if ENABLE(FORM_CONTROL_REFRESH)
bool RenderLayerScrollableArea::formControlRefreshEnabled() const
{
    return m_layer->renderer().pageSettings().formControlRefreshEnabled;
}
#endif


} // namespace WebCore
