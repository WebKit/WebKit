/*
 * Copyright (C) 2024-2025 Apple Inc. All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions
 * are met:
 * 1.  Redistributions of source code must retain the above copyright
 *     notice, this list of conditions and the following disclaimer.
 * 2.  Redistributions in binary form must reproduce the above copyright
 *     notice, this list of conditions and the following disclaimer in the
 *     documentation and/or other materials provided with the distribution.
 *
 * THIS SOFTWARE IS PROVIDED BY APPLE INC. AND ITS CONTRIBUTORS ``AS IS'' AND ANY
 * EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED
 * WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
 * DISCLAIMED. IN NO EVENT SHALL APPLE INC. OR ITS CONTRIBUTORS BE LIABLE FOR ANY
 * DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES
 * (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES;
 * LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON
 * ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS
 * SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

#include "config.h"
#include "AnchorPositionEvaluator.h"

#include "CSSPropertyNames.h"
#include "CSSValue.h"
#include "CSSValueKeywords.h"
#include "ContainerNodeInlines.h"
#include "Document.h"
#include "Element.h"
#include "LayoutIntegrationLineLayout.h"
#include "Node.h"
#include "NodeRenderStyle.h"
#include "PopoverData.h"
#include "PositionedLayoutConstraints.h"
#include "RenderBoxInlines.h"
#include "RenderBlock.h"
#include "RenderBoxModelObjectInlines.h"
#include "RenderElementInlines.h"
#include "RenderFragmentedFlow.h"
#include "RenderLayer.h"
#include "RenderLayerCompositor.h"
#include "RenderLayerScrollableArea.h"
#include "RenderObjectInlines.h"
#include "RenderView.h"
#include "Settings.h"
#include "StyleBuilderState.h"
#include "StyleComputedStyle+GettersInlines.h"
#include "StyleComputedStyle+SettersInlines.h"
#include "StyleDocumentScope.h"
#include "StyleableInlines.h"
#include "WritingMode.h"
#include <ranges>

namespace WebCore {

AnchorScrollSnapshot::AnchorScrollSnapshot(const RenderBox& scroller, LayoutPoint snapshot)
    : m_scroller(scroller)
    , m_scrollSnapshot(snapshot)
{ }

AnchorScrollSnapshot::AnchorScrollSnapshot(LayoutPoint snapshot)
    : m_scroller(nullptr)
    , m_scrollSnapshot(snapshot)
{ }

inline LayoutSize AnchorScrollSnapshot::adjustmentForCurrentScrollPosition() const
{
    if (m_scroller)
        return m_scrollSnapshot - protect(m_scroller)->scrollPosition();
    return { };
}

AnchorStickySnapshot::AnchorStickySnapshot(const RenderBoxModelObject& sticky, LayoutSize snapshot)
    : m_sticky(sticky)
    , m_stickySnapshot(snapshot)
{ }

inline LayoutSize AnchorStickySnapshot::adjustmentForCurrentScrollPosition() const
{
    if (m_sticky && m_sticky->isStickilyPositioned())
        return protect(m_sticky)->stickyPositionOffset() - m_stickySnapshot;
    // If the box is no longer sticky positioned, just compensate for the snapshotted value against zero.
    return -m_stickySnapshot;
}

inline bool AnchorScrollAdjuster::isEmpty() const
{
    return !m_scrollSnapshots.size() && !m_hasChainedAnchor && !m_stickySnapshots.size();
}

AnchorScrollAdjuster::AnchorScrollAdjuster(RenderBox& anchored, const RenderBoxModelObject& defaultAnchor)
    : m_anchored(anchored)
{
    CheckedRef style = anchored.style();

    auto compensatedAxes = style->anchorFunctionScrollCompensatedAxes();
    m_needsXAdjustment = compensatedAxes.contains(BoxAxis::Horizontal);
    m_needsYAdjustment = compensatedAxes.contains(BoxAxis::Vertical);

    auto containingWritingMode = anchored.container()->style().writingMode();
    if (auto positionAreaValue = style->positionArea().tryValue()) {
        if (positionAreaValue->coordMatchedTrackForAxis(BoxAxis::Horizontal, containingWritingMode, style->writingMode()) != Style::PositionAreaTrack::SpanAll)
            m_needsXAdjustment |= true;
        else {
            if (containingWritingMode.isHorizontal()) {
                auto alignment = style->justifySelf();
                m_needsXAdjustment |= alignment.isAuto() || alignment.isNormal() || alignment.isAnchorCenter();
            } else {
                auto alignment = style->alignSelf();
                m_needsXAdjustment |= alignment.isAuto() || alignment.isNormal() || alignment.isAnchorCenter();
            }
        }
        if (positionAreaValue->coordMatchedTrackForAxis(BoxAxis::Vertical, containingWritingMode, style->writingMode()) != Style::PositionAreaTrack::SpanAll)
            m_needsYAdjustment |= true;
        else {
            if (containingWritingMode.isHorizontal()) {
                auto alignment = style->alignSelf();
                m_needsYAdjustment |= alignment.isAuto() || alignment.isNormal() || alignment.isAnchorCenter();
            } else {
                auto alignment = style->justifySelf();
                m_needsYAdjustment |= alignment.isAuto() || alignment.isNormal() || alignment.isAnchorCenter();
            }
        }
    }

    if (!m_needsXAdjustment) {
        m_needsXAdjustment = containingWritingMode.isHorizontal()
            ? style->justifySelf().isAnchorCenter()
            : style->alignSelf().isAnchorCenter();
    }
    if (!m_needsYAdjustment) {
        m_needsYAdjustment = containingWritingMode.isHorizontal()
            ? style->alignSelf().isAnchorCenter()
            : style->justifySelf().isAnchorCenter();
    }

    m_isHidden = style->isForceHiddenByPositionVisibility();

    if (auto anchorBox = dynamicDowncast<RenderBox>(defaultAnchor)) {
        if (CheckedPtr chainedAnchor = Style::AnchorPositionEvaluator::defaultAnchorForBox(*anchorBox))
            m_hasChainedAnchor = true;
    }
}

RenderBox* AnchorScrollAdjuster::anchored() const
{
    return m_anchored.ptr();
}

bool AnchorScrollAdjuster::recaptureDiffers(const AnchorScrollAdjuster& other) const
{
    bool same = m_anchored.ptr() == other.m_anchored.ptr()
        && m_scrollSnapshots == other.m_scrollSnapshots
        && m_stickySnapshots == other.m_stickySnapshots;
    return !same;
}

void AnchorScrollAdjuster::addScrollSnapshot(const RenderBox& scroller)
{
    ASSERT(scroller.hasPotentiallyScrollableOverflow() && !is<RenderView>(scroller));
    m_scrollSnapshots.constructAndAppend(scroller, scroller.constrainedScrollPosition());
}

void AnchorScrollAdjuster::addViewportSnapshot(const RenderView& renderView, AnchorScrollAdjuster::Direction direction)
{
    CheckedRef view = renderView.frameView();
    auto position = view->constrainedScrollPosition(ScrollPosition(view->scrollPositionRespectingCustomFixedPosition()));
    m_scrollSnapshots.insert(0, AnchorScrollSnapshot { position });
    m_adjustmentForViewport = direction;
}

LayoutSize AnchorScrollAdjuster::adjustmentForViewport(const RenderView& renderView) const
{
    if (m_adjustmentForViewport) {
        // Viewport snapshot is stored in the first slot.
        ASSERT(m_scrollSnapshots.size() && !m_scrollSnapshots.first().m_scroller);
        CheckedRef view = renderView.frameView();
        auto adjustment = m_scrollSnapshots.first().m_scrollSnapshot
            - view->constrainedScrollPosition(IntPoint(view->scrollPositionRespectingCustomFixedPosition()));
        adjustment.scale(m_adjustmentForViewport);
        return adjustment;
    }
    return { };
}

void AnchorScrollAdjuster::addStickySnapshot(const RenderBoxModelObject& sticky)
{
    ASSERT(sticky.isStickilyPositioned());
    m_stickySnapshots.constructAndAppend(sticky, sticky.stickyPositionOffset());
}

LayoutSize AnchorScrollAdjuster::accumulateAdjustments(const RenderView& renderView, const RenderBox& anchored) const
{
    ASSERT(m_anchored.ptr() == &anchored);
    LayoutSize scrollAdjustment;

    if (m_hasChainedAnchor) {
        if (CheckedPtr defaultAnchor = Style::AnchorPositionEvaluator::defaultAnchorForBox(anchored)) {
            auto defaultAnchorBox = dynamicDowncast<RenderBox>(defaultAnchor.get());
            ASSERT(defaultAnchorBox); // We shouldn't exist if there's no default anchor.
            if (defaultAnchorBox) {
                // The anchor may itself be scroll-compensated. Recurse if needed.
                CheckedRef layoutContext = renderView.layoutContext();
                if (auto chainedAdjuster = layoutContext->anchorScrollAdjusterFor(*defaultAnchorBox))
                    scrollAdjustment += chainedAdjuster->accumulateAdjustments(renderView, *defaultAnchorBox);
            }
        }
    }

    for (auto snapshot : m_scrollSnapshots)
        scrollAdjustment += snapshot.adjustmentForCurrentScrollPosition();
    scrollAdjustment += adjustmentForViewport(renderView);

    for (auto snapshot : m_stickySnapshots)
        scrollAdjustment += snapshot.adjustmentForCurrentScrollPosition();

    if (!m_needsXAdjustment)
        scrollAdjustment.setWidth(0);
    if (!m_needsYAdjustment)
        scrollAdjustment.setHeight(0);
    return scrollAdjustment;
}

void AnchorScrollAdjuster::setFallbackLimits(const RenderBox& anchored)
{
    auto xConstraints = PositionedLayoutConstraints { anchored, anchored.writingMode().isHorizontal() ? LogicalBoxAxis::Inline : LogicalBoxAxis::Block };
    auto yConstraints = PositionedLayoutConstraints { anchored, anchored.writingMode().isHorizontal() ? LogicalBoxAxis::Block : LogicalBoxAxis::Inline };
    auto xLimits = xConstraints.originalContainingRange();
    auto yLimits = yConstraints.originalContainingRange();

    auto marginRect = anchored.marginBoxRect();
    marginRect.moveBy(anchored.location());
    m_fallbackLimits.m_min.setWidth(xLimits.min() - marginRect.x());
    m_fallbackLimits.m_min.setHeight(yLimits.min() - marginRect.y());
    m_fallbackLimits.m_max.setWidth(xLimits.max() - marginRect.maxX());
    m_fallbackLimits.m_max.setHeight(yLimits.max() - marginRect.maxY());

    m_hasFallback = true;
}

bool AnchorScrollAdjuster::invalidateForScroller(const RenderBox& scroller)
{
    bool anchoredNeedsInvalidation = false;
    for (auto snapshot : m_scrollSnapshots) {
        if (snapshot.m_scroller.get() == &scroller) {
            anchoredNeedsInvalidation = true;
            break;
        }
    }
    if (anchoredNeedsInvalidation) {
        protect(m_anchored)->setNeedsLayout();
        ASSERT(m_anchored->element());
        if (CheckedPtr element = m_anchored->element())
            element->invalidateForAnchorRectChange();
    }
    return anchoredNeedsInvalidation;
}

void AnchorScrollAdjuster::removeMatchingSnapshots(const AnchorScrollAdjuster& containerAdjuster)
{
    if (m_adjustmentForViewport != containerAdjuster.m_adjustmentForViewport)
        return;
    if (containerAdjuster.m_adjustmentForViewport) {
        ASSERT(!containerAdjuster.m_scrollSnapshots.first().m_scroller && !m_scrollSnapshots.first().m_scroller);
        m_adjustmentForViewport = 0;
    }
    for (auto containerSnapshot : containerAdjuster.m_scrollSnapshots) {
        m_scrollSnapshots.removeFirstMatching([containerSnapshot](const auto& selfSnapshot) {
            return selfSnapshot.m_scroller.get() == containerSnapshot.m_scroller.get();
        });
    }
}

namespace Style {

WTF_MAKE_TZONE_ALLOCATED_IMPL(AnchorPositionedState);

static inline void clearAnchorScrollSnapshots(RenderBox& anchored, bool clearAnchorScrollAdjustment = true)
{
    if (!anchored.layer()->anchorScrollAdjustment())
        return;
    protect(anchored.layoutContext())->unregisterAnchorScrollAdjusterFor(anchored, clearAnchorScrollAdjustment);
}

static inline bool isFixed(const RenderBoxModelObject& box)
{
    CheckedPtr layer = box.layer() ? : box.enclosingLayer();
    return layer && layer->behavesAsFixed();
}

void AnchorPositionEvaluator::captureScrollSnapshots(RenderBox& anchored, bool invalidateStyleForScrollPositionChanges)
{
    if (!anchored.layer())
        return;

    CheckedPtr defaultAnchor = AnchorPositionEvaluator::defaultAnchorForBox(anchored);
    if (!defaultAnchor)
        return clearAnchorScrollSnapshots(anchored);

    AnchorScrollAdjuster adjuster(anchored, *defaultAnchor);
    if (!adjuster.mayNeedAdjustment()) // Note: We sometimes hit this path during interleaved layout because style bits aren't set yet.
        return clearAnchorScrollSnapshots(anchored);

    CheckedPtr containingBlock = anchored.containingBlock();
    ASSERT(defaultAnchor->isDescendantOf(containingBlock.get()));

    bool isFixedAnchor = isFixed(*defaultAnchor);
    if (defaultAnchor->isStickilyPositioned())
        adjuster.addStickySnapshot(*defaultAnchor);
    for (CheckedPtr ancestor = defaultAnchor->container(); ancestor && ancestor != containingBlock; ancestor = ancestor->container()) {
        if (auto* box = dynamicDowncast<RenderBox>(ancestor.get())) {
            if (box->hasPotentiallyScrollableOverflow())
                adjuster.addScrollSnapshot(*box);
            if (box->isStickilyPositioned())
                adjuster.addStickySnapshot(*box);
        }
    }

    bool clearAdjustmentIfEmpty = true;
    bool isFixedAnchored = isFixed(anchored);
    if (isFixedAnchored != isFixedAnchor && !isFixed(*containingBlock)) {
        auto direction = isFixedAnchored ? AnchorScrollAdjuster::Direction::Normal : AnchorScrollAdjuster::Direction::Reverse;
        adjuster.addViewportSnapshot(protect(anchored.view()), direction);
        // Check if we're already nested in a scroll-adjusted container, and if so unwind any shared scroll adjustments.
        for (CheckedPtr ancestor = anchored.parent(); ancestor && ancestor != containingBlock; ancestor = ancestor->parent()) {
            auto* box = dynamicDowncast<RenderBox>(ancestor.get());
            if (!box || !box->layer() || !box->layer()->anchorScrollAdjustment())
                continue;
            CheckedRef layoutContext = box->layoutContext();
            if (auto* ancestorAdjuster = layoutContext->anchorScrollAdjusterFor(*box)) {
                adjuster.removeMatchingSnapshots(*ancestorAdjuster);
                // We use the presence of the adjustment on fixedpos as a compositing signal.
                protect(anchored.layer())->setAnchorScrollAdjustment({ });
                clearAdjustmentIfEmpty = false;
            }
        }
    }

    if (adjuster.isEmpty())
        return clearAnchorScrollSnapshots(anchored, clearAdjustmentIfEmpty);

    if (!anchored.style().positionTryFallbacks().isNone()
        || anchored.style().positionVisibility().contains(PositionVisibilityValue::NoOverflow))
        adjuster.setFallbackLimits(anchored);

    auto captureDiff = protect(anchored.layoutContext())->registerAnchorScrollAdjuster(WTF::move(adjuster));
    if (invalidateStyleForScrollPositionChanges && AnchorScrollAdjuster::SnapshotsDiffer == captureDiff && anchored.style().usesAnchorFunctions()) {
        // Scroll positions changed since the last capture, which means anchor() resolution needs updating.
        if (CheckedPtr element = anchored.element())
            element->invalidateForAnchorRectChange();
    }
    protect(anchored.layer())->setAnchorScrollAdjustment({ });
}

void AnchorPositionEvaluator::updateScrollAdjustments(RenderView& renderView)
{
    // https://drafts.csswg.org/css-anchor-position-1/#scroll
    CheckedRef layoutContext = renderView.layoutContext();
    bool needsRecompositing = false;

    for (auto adjuster : layoutContext->anchorScrollAdjusters()) {
        CheckedPtr anchored = adjuster.anchored();
        if (!anchored || !anchored->layer()) {
            ASSERT_NOT_REACHED(); // RenderBox failed to clean up.
            continue;
        }

        LayoutSize scrollOffset = adjuster.accumulateAdjustments(renderView, *anchored);
        if (!protect(anchored->layer())->setAnchorScrollAdjustment(scrollOffset))
            continue;

        bool shouldBeHidden = false;
        bool needsInvalidation = false;
        if (adjuster.hasFallbackLimits()) {
            if (adjuster.exceedsFallbackLimits(scrollOffset)) {
                if (!anchored->style().positionTryFallbacks().isNone()) {
                    anchored->setNeedsLayout();
                    needsInvalidation = true;
                } else
                    shouldBeHidden = anchored->style().positionVisibility().contains(PositionVisibilityValue::NoOverflow);
            }
        }
        if (!shouldBeHidden && (anchored->style().positionVisibility().contains(PositionVisibilityValue::AnchorsVisible) || anchored->style().positionVisibility().contains(PositionVisibilityValue::AnchorVisible)))
            shouldBeHidden = AnchorPositionEvaluator::isDefaultAnchorInvisibleOrClippedByInterveningBoxes(*anchored);

        if (needsInvalidation || shouldBeHidden != adjuster.isHidden()) {
            ASSERT(anchored->element());
            if (CheckedPtr element = anchored->element())
                element->invalidateForAnchorRectChange(); // FIXME: Optimize this.
        } else
            needsRecompositing = true;
    };

    if (needsRecompositing && !layoutContext->isInLayout())
        protect(renderView.compositor())->scheduleCompositingLayerUpdate();
}


static const ScopedName& implicitAnchorElementName()
{
    // User specified anchor names start with "--".
    static NeverDestroyed<ScopedName> name { ScopedName { "implicit-anchor-element"_s } };
    return name;
}

NODELETE static BoxAxis mapInsetPropertyToPhysicalAxis(CSSPropertyID id, const WritingMode writingMode)
{
    switch (id) {
    case CSSPropertyID::Left:
    case CSSPropertyID::Right:
        return BoxAxis::Horizontal;
    case CSSPropertyID::Top:
    case CSSPropertyID::Bottom:
        return BoxAxis::Vertical;
    case CSSPropertyID::InsetInlineStart:
    case CSSPropertyID::InsetInlineEnd:
        return mapAxisLogicalToPhysical(writingMode, LogicalBoxAxis::Inline);
    case CSSPropertyID::InsetBlockStart:
    case CSSPropertyID::InsetBlockEnd:
        return mapAxisLogicalToPhysical(writingMode, LogicalBoxAxis::Block);
    default:
        ASSERT_NOT_REACHED();
        return BoxAxis::Horizontal;
    }
}

NODELETE static LogicalBoxAxis mapInsetPropertyToLogicalAxis(CSSPropertyID id, const WritingMode writingMode)
{
    switch (id) {
    case CSSPropertyID::Left:
    case CSSPropertyID::Right:
        return writingMode.isHorizontal() ? LogicalBoxAxis::Inline : LogicalBoxAxis::Block;
    case CSSPropertyID::Top:
    case CSSPropertyID::Bottom:
        return writingMode.isHorizontal() ? LogicalBoxAxis::Block : LogicalBoxAxis::Inline;
    case CSSPropertyID::InsetInlineStart:
    case CSSPropertyID::InsetInlineEnd:
        return LogicalBoxAxis::Inline;
    case CSSPropertyID::InsetBlockStart:
    case CSSPropertyID::InsetBlockEnd:
        return LogicalBoxAxis::Block;
    default:
        ASSERT_NOT_REACHED();
        return LogicalBoxAxis::Inline;
    }
}

// Physical sides (left/right/top/bottom) can only be used in certain inset properties. "For example,
// left is usable in left, right, or the logical inset properties that refer to the horizontal axis."
// See: https://drafts.csswg.org/css-anchor-position-1/#typedef-anchor-side
NODELETE static bool anchorSideMatchesInsetProperty(CSSValueID anchorSideID, BoxAxis physicalAxis)
{
    switch (anchorSideID) {
    case CSSValueID::Inside:
    case CSSValueID::Outside:
    case CSSValueID::Start:
    case CSSValueID::End:
    case CSSValueID::SelfStart:
    case CSSValueID::SelfEnd:
    case CSSValueID::Center:
    case CSSValueID::Invalid: // percentage
        return true;
    case CSSValueID::Top:
    case CSSValueID::Bottom:
        return BoxAxis::Vertical == physicalAxis;
    case CSSValueID::Left:
    case CSSValueID::Right:
        return BoxAxis::Horizontal == physicalAxis;
    default:
        ASSERT_NOT_REACHED();
        return false;
    }
}

static LayoutRect boxBoundingBoxInContainer(const RenderBoxModelObject& box, const RenderLayerModelObject& container)
{
    bool wasFixed = false;
    auto localRect = [&]() -> LayoutRect {
        if (box.isInlineBox())
            return box.borderBoxRectInContainer();
        return box.borderBoundingBox();
    }();
    // FIXME: figure out if OverscrollClamp is still needed.
    auto boxQuadInContainer = box.localToContainerQuad(FloatQuad { FloatRect { localRect } }, &container, { MapCoordinatesMode::UseTransforms, MapCoordinatesMode::ClampOverscroll }, &wasFixed);
    LayoutRect boundingBox { boxQuadInContainer.boundingBox() };

    if (wasFixed) {
        // Undo the scrolling transform applied by RenderView when the box is fixed positioned.
        boundingBox.moveBy(-protect(box.frame().view())->scrollPositionRespectingCustomFixedPosition());
    }

    if (container.isInlineBox()) {
        // Mapping into an inline box ends up in the coordinate space of its containing block, so shift back down into the inline box.
        boundingBox.moveBy(-downcast<RenderBoxModelObject>(container).firstFragmentBorderBoxRect().location()); // FIXME: Handle RTL.
    }

    if (auto ancestorBox = dynamicDowncast<RenderBox>(container)) // Zero out containing block scroll position.
        boundingBox.moveBy(ancestorBox->constrainedScrollPosition());

    return boundingBox;
}

void AnchorPositionEvaluator::addAnchorFunctionScrollCompensatedAxis(Style::ComputedStyle& style, const RenderBox& anchored, const RenderBoxModelObject& anchor, BoxAxis axis)
{
    // https://drafts.csswg.org/css-anchor-position-1/#scroll
    // An absolutely positioned box abspos compensates for scroll in the horizontal or vertical axis if both of the following conditions are true:
    // - abspos has a default anchor box.
    auto defaultAnchor = defaultAnchorForBox(anchored);
    if (!defaultAnchor)
        return;

    // - at least one anchor() function on abspos’s used inset properties in the axis refers to a target anchor element
    //   with the same nearest scroll container ancestor as abspos’s default anchor box.
    if (defaultAnchor != &anchor && defaultAnchor->enclosingScrollableContainer() != anchor.enclosingScrollableContainer())
        return;

    auto axes = style.anchorFunctionScrollCompensatedAxes();
    axes.add(axis);
    style.setAnchorFunctionScrollCompensatedAxes(axes);
}

static LayoutRect fragmentsBoundingBoxInFragmentedFlowCoordinates(const RenderBoxModelObject& anchorBox, const RenderFragmentedFlow& fragmentedFlow)
{
    if (CheckedPtr anchorRenderBox = dynamicDowncast<RenderBox>(&anchorBox)) {
        LayoutPoint offsetRelativeToFragmentedFlow = fragmentedFlow.mapFromLocalToFragmentedFlow(anchorRenderBox.get(), { }).location();
        auto unfragmentedBorderBox = anchorBox.borderBoundingBox();
        unfragmentedBorderBox.moveBy(offsetRelativeToFragmentedFlow);
        fragmentedFlow.blockStartRelativeToPhysical(unfragmentedBorderBox); // Convert to RenderLayer coords.

        auto fragmentsBoundingBox = fragmentedFlow.fragmentsBoundingBox(unfragmentedBorderBox);
        fragmentedFlow.physicalToBlockStartRelative(fragmentsBoundingBox);

        return fragmentsBoundingBox;
    }

    ASSERT(anchorBox.isInlineBox());

    CheckedPtr blockContainer = LayoutIntegration::LineLayout::blockContainer(anchorBox);
    LayoutPoint offsetRelativeToFragmentedFlow = fragmentedFlow.mapFromLocalToFragmentedFlow(blockContainer.get(), { }).location();

    // anchorBox could consist of multiple inline boxes, so anchorBox's fragments bounding box
    // contains the fragments bounding boxes of each inline box.
    LayoutRect allFragmentsBoundingBox;
    for (auto box : InlineIterator::inlineBoxesFor(anchorBox)) {
        // Compute box location before fragmentation.
        auto unfragmentedBoxRect = box.blockStartRelativePhysicalRect();
        unfragmentedBoxRect.moveBy(offsetRelativeToFragmentedFlow);
        fragmentedFlow.blockStartRelativeToPhysical(unfragmentedBoxRect);

        auto fragmentsBoundingBox = fragmentedFlow.fragmentsBoundingBox(LayoutRect { unfragmentedBoxRect });
        allFragmentsBoundingBox.unite(fragmentsBoundingBox);
    }

    fragmentedFlow.physicalToBlockStartRelative(allFragmentsBoundingBox);
    return allFragmentsBoundingBox;
}

static LayoutRect boundingRectForFragmentedAnchor(const RenderBoxModelObject& anchorBox, const RenderLayerModelObject& containingBlock, const RenderFragmentedFlow& fragmentedFlow)
{
    auto fragmentsBoundingBox = fragmentsBoundingBoxInFragmentedFlowCoordinates(anchorBox, fragmentedFlow);

    // Now convert to physical coordinates (top/left origin) and walk up.
    // RenderFragmentedFlow doesn't have a usable frame rect, so use its container's content rect.
    CheckedPtr fragmentedFlowContainer = fragmentedFlow.containingBlock();
    if (!fragmentedFlowContainer) {
        ASSERT_NOT_REACHED();
        return fragmentsBoundingBox;
    }
    auto fragmentedFlowRect = fragmentedFlowContainer->contentBoxRect();
    if (fragmentedFlow.writingMode().isBlockFlipped()) {
        if (fragmentedFlow.writingMode().isHorizontal())
            fragmentsBoundingBox.setY(fragmentedFlowRect.height() - fragmentsBoundingBox.maxY());
        else
            fragmentsBoundingBox.setX(fragmentedFlowRect.width() - fragmentsBoundingBox.maxX());
    }
    fragmentsBoundingBox.moveBy(fragmentedFlowRect.location());

    // Change the location to be relative to the anchor's containing block.
    if (fragmentedFlowContainer.get() != &containingBlock) {
        auto fragmentedFlowContainerInContainingBlock = boxBoundingBoxInContainer(*fragmentedFlowContainer, containingBlock);
        fragmentsBoundingBox.moveBy(fragmentedFlowContainerInContainingBlock.location());
    }

    return fragmentsBoundingBox;
}

// https://drafts.csswg.org/css-anchor-position-1/#scroll
// Anchor references are calculated as if all scroll containers were at their initial scroll position. In an axis where
// the anchored box compensates for scroll for this anchor, the anchor rect uses the current scroll position instead,
// and the box is then shifted by the change from the scroll position captured at layout (see captureScrollSnapshots()).
// In other axes, return the scroll offset to add back to the anchor rect, so that it doesn't depend on the scroll
// position at the time of layout.
static LayoutSize scrollOffsetIgnoredForAnchor(const RenderBoxModelObject& anchor, const RenderLayerModelObject& containingBlock, const RenderBox& anchoredBox)
{
    CheckedPtr defaultAnchor = AnchorPositionEvaluator::defaultAnchorForBox(anchoredBox);
    auto ignoresScrollInAxis = [&](BoxAxis axis) {
        if (!defaultAnchor)
            return true;
        return defaultAnchor.get() != &anchor && defaultAnchor->enclosingScrollableContainer(axis) != anchor.enclosingScrollableContainer(axis);
    };
    bool ignoresHorizontalScroll = ignoresScrollInAxis(BoxAxis::Horizontal);
    bool ignoresVerticalScroll = ignoresScrollInAxis(BoxAxis::Vertical);
    if (!ignoresHorizontalScroll && !ignoresVerticalScroll)
        return { };

    LayoutSize scrollOffset;
    for (CheckedPtr ancestor = anchor.container(); ancestor && ancestor != &containingBlock; ancestor = ancestor->container()) {
        CheckedPtr box = dynamicDowncast<RenderBox>(ancestor);
        if (!box || !box->hasPotentiallyScrollableOverflow() || !box->layer())
            continue;
        CheckedPtr scrollableArea = box->layer()->scrollableArea();
        if (!scrollableArea)
            continue;
        // localToContainerQuad() subtracts the scroll position, so add back its distance from the initial scroll position.
        auto offset = scrollableArea->scrollOffset();
        if (ignoresHorizontalScroll)
            scrollOffset.expand(offset.x(), 0);
        if (ignoresVerticalScroll)
            scrollOffset.expand(0, offset.y());
    }
    return scrollOffset;
}

// This computes the top left location, physical width, and physical height of the specified
// anchor element. The location is computed relative to the specified containing block.
LayoutRect AnchorPositionEvaluator::computeAnchorRectRelativeToContainingBlock(CheckedRef<const RenderBoxModelObject> anchor, const RenderLayerModelObject& containingBlock, const RenderBox& anchoredBox)
{
    // Fragmented flows are a little tricky to deal with. One example of a fragmented
    // flow is a block anchor element that is "fragmented" or split across multiple columns
    // as a result of multi-column layout. In this case, the anchor rect is the "axis-aligned
    // bounding rectangle of the fragments' border boxes".
    if (CheckedPtr fragmentedFlow = anchor->enclosingFragmentedFlow(); fragmentedFlow && fragmentedFlow->isDescendantOf(&containingBlock))
        return boundingRectForFragmentedAnchor(anchor, containingBlock, *fragmentedFlow);

    auto anchorBox = boxBoundingBoxInContainer(anchor, containingBlock);
    anchorBox.move(scrollOffsetIgnoredForAnchor(anchor, containingBlock, anchoredBox));

    // Handle fixed positioning x scrolling anchor or vice versa.
    if (&containingBlock == &containingBlock.view()) {
        bool anchoredFixed = isFixed(anchoredBox);
        bool anchorFixed = isFixed(anchor);
        if (anchoredFixed != anchorFixed) {
            CheckedRef view = anchor->view().frameView();
            auto offset = view->constrainedScrollPosition(ScrollPosition(view->scrollPositionRespectingCustomFixedPosition()));
            if (anchoredFixed)
                anchorBox.moveBy(-offset);
            else
                anchorBox.moveBy(offset);
        }
    }

    if (CheckedPtr containingBox = dynamicDowncast<RenderBox>(containingBlock)) {
        if (containingBox->shouldPlaceVerticalScrollbarOnLeft())
            anchorBox.move(-containingBox->verticalScrollbarWidth(), 0);
    }

    return anchorBox;
}

NODELETE static bool inline isInsetPropertyContainerStartSide(CSSPropertyID insetPropertyID, PositionedLayoutConstraints& constraints)
{
    switch (insetPropertyID) {
    case CSSPropertyID::Left:
        return constraints.containingWritingMode().isAnyLeftToRight();
    case CSSPropertyID::Right:
        return !constraints.containingWritingMode().isAnyLeftToRight();
    case CSSPropertyID::Top:
        return constraints.containingWritingMode().isAnyTopToBottom();
    case CSSPropertyID::Bottom:
        return !constraints.containingWritingMode().isAnyTopToBottom();
    case CSSPropertyID::InsetInlineStart:
        return !constraints.selfWritingMode().isInlineOpposing(constraints.containingWritingMode());
    case CSSPropertyID::InsetInlineEnd:
        return constraints.selfWritingMode().isInlineOpposing(constraints.containingWritingMode());
    case CSSPropertyID::InsetBlockStart:
        return !constraints.selfWritingMode().isBlockOpposing(constraints.containingWritingMode());
    case CSSPropertyID::InsetBlockEnd:
        return constraints.selfWritingMode().isBlockOpposing(constraints.containingWritingMode());
    default:
        ASSERT_NOT_REACHED();
        return true;
    }
}

NODELETE static CSSPropertyID getOppositeInset(CSSPropertyID propertyID)
{
    switch (propertyID) {
    case CSSPropertyID::Left:
        return CSSPropertyID::Right;
    case CSSPropertyID::Right:
        return CSSPropertyID::Left;
    case CSSPropertyID::Top:
        return CSSPropertyID::Bottom;
    case CSSPropertyID::Bottom:
        return CSSPropertyID::Top;

    case CSSPropertyID::InsetInlineStart:
        return CSSPropertyID::InsetInlineEnd;
    case CSSPropertyID::InsetInlineEnd:
        return CSSPropertyID::InsetInlineStart;
    case CSSPropertyID::InsetBlockStart:
        return CSSPropertyID::InsetBlockEnd;
    case CSSPropertyID::InsetBlockEnd:
        return CSSPropertyID::InsetBlockStart;

    default:
        ASSERT_NOT_REACHED();
        return CSSPropertyID::InsetBlockStart;
    }
}

static std::pair<CSSPropertyID, bool> applyTryTacticsToInset(CSSPropertyID propertyID, WritingMode writingMode, const BuilderPositionTryFallback& fallback)
{
    bool isFlipped = false;
    for (auto tactic : fallback.tactics) {
        switch (tactic) {
        case PositionTryFallback::Tactic::FlipInline:
            if (LogicalBoxAxis::Inline == mapInsetPropertyToLogicalAxis(propertyID, writingMode)) {
                propertyID = getOppositeInset(propertyID);
                isFlipped = true;
            }
            break;
        case PositionTryFallback::Tactic::FlipBlock:
            if (LogicalBoxAxis::Block == mapInsetPropertyToLogicalAxis(propertyID, writingMode)) {
                propertyID = getOppositeInset(propertyID);
                isFlipped = true;
            }
            break;
        case PositionTryFallback::Tactic::FlipX:
            if (BoxAxis::Horizontal == mapInsetPropertyToPhysicalAxis(propertyID, writingMode)) {
                propertyID = getOppositeInset(propertyID);
                isFlipped = true;
            }
            break;
        case PositionTryFallback::Tactic::FlipY:
            if (BoxAxis::Vertical == mapInsetPropertyToPhysicalAxis(propertyID, writingMode)) {
                propertyID = getOppositeInset(propertyID);
                isFlipped = true;
            }
            break;
        case PositionTryFallback::Tactic::FlipStart:
            propertyID = [&] {
                switch (propertyID) {
                case CSSPropertyID::InsetInlineStart:
                    return CSSPropertyID::InsetBlockStart;
                case CSSPropertyID::InsetInlineEnd:
                    return CSSPropertyID::InsetBlockEnd;
                case CSSPropertyID::InsetBlockStart:
                    return CSSPropertyID::InsetInlineStart;
                case CSSPropertyID::InsetBlockEnd:
                    return CSSPropertyID::InsetInlineEnd;

                case CSSPropertyID::Left:
                    return writingMode.isAnyLeftToRight() == writingMode.isAnyTopToBottom()
                        ? CSSPropertyID::Top : CSSPropertyID::Bottom;
                case CSSPropertyID::Right:
                    return writingMode.isAnyLeftToRight() == writingMode.isAnyTopToBottom()
                        ? CSSPropertyID::Bottom : CSSPropertyID::Top;
                case CSSPropertyID::Top:
                    return writingMode.isAnyLeftToRight() == writingMode.isAnyTopToBottom()
                        ? CSSPropertyID::Left : CSSPropertyID::Right;
                case CSSPropertyID::Bottom:
                    return writingMode.isAnyLeftToRight() == writingMode.isAnyTopToBottom()
                        ? CSSPropertyID::Right : CSSPropertyID::Left;

                default:
                    ASSERT_NOT_REACHED();
                    return CSSPropertyID::InsetBlockStart;
                }
            }();
            break;
        }
    }
    return { propertyID, isFlipped };
}

// "An anchor() function representing a valid anchor function resolves...to the <length> that would
// align the edge of the positioned elements' inset-modified containing block corresponding to the
// property the function appears in with the specified border edge of the target anchor element..."
// See: https://drafts.csswg.org/css-anchor-position-1/#anchor-pos
static LayoutUnit computeInsetValue(CSSPropertyID insetPropertyID, CheckedRef<const RenderBoxModelObject> anchorBox, CheckedRef<const RenderBox> anchorPositionedRenderer, AnchorPositionEvaluator::Side anchorSide, const std::optional<BuilderPositionTryFallback>& positionTryFallback)
{
    auto writingMode = anchorPositionedRenderer->writingMode();
    bool isFlipped = false;
    if (positionTryFallback)
        std::tie(insetPropertyID, isFlipped) = applyTryTacticsToInset(insetPropertyID, writingMode, *positionTryFallback);

    auto selfLogicalAxis = mapInsetPropertyToLogicalAxis(insetPropertyID, writingMode);
    PositionedLayoutConstraints constraints(anchorPositionedRenderer, selfLogicalAxis);

    auto anchorPercentage = [&]() -> double {
        if (std::holds_alternative<CSSValueID>(anchorSide)) {
            auto anchorSideID = std::get<CSSValueID>(anchorSide);
            switch (anchorSideID) {
            case CSSValueID::Center:
                return 0.5;
            case CSSValueID::Start:
                return 0;
            case CSSValueID::End:
                return 1;
            case CSSValueID::SelfStart:
                return constraints.isOpposing() ? 1 : 0;
            case CSSValueID::SelfEnd:
                return constraints.isOpposing() ? 0 : 1;

            case CSSValueID::Top:
                return constraints.containingWritingMode().isAnyTopToBottom() ? 0 : 1;
            case CSSValueID::Bottom:
                return constraints.containingWritingMode().isAnyTopToBottom() ? 1 : 0;
            case CSSValueID::Left:
                return constraints.containingWritingMode().isAnyLeftToRight() ? 0 : 1;
            case CSSValueID::Right:
                return constraints.containingWritingMode().isAnyLeftToRight() ? 1 : 0;

            case CSSValueID::Inside:
                return isInsetPropertyContainerStartSide(insetPropertyID, constraints) != isFlipped ? 0 : 1;
            case CSSValueID::Outside:
                return isInsetPropertyContainerStartSide(insetPropertyID, constraints) != isFlipped ? 1 : 0;

            default:
                ASSERT_NOT_REACHED();
                return 0;
            }
        } else
            return std::get<double>(anchorSide);
    }();
    if (constraints.startIsBefore() == isFlipped)
        anchorPercentage = 1 - anchorPercentage;

    CheckedPtr containingBlock = dynamicDowncast<RenderLayerModelObject>(anchorPositionedRenderer->container());
    ASSERT(containingBlock);
    auto anchorRect = AnchorPositionEvaluator::computeAnchorRectRelativeToContainingBlock(anchorBox, *containingBlock, anchorPositionedRenderer.get());
    auto anchorRange = constraints.extractRange(anchorRect);

    auto anchorPosition = anchorRange.min() + LayoutUnit(anchorRange.size() * anchorPercentage);
    auto insetValue = isInsetPropertyContainerStartSide(insetPropertyID, constraints) == constraints.startIsBefore()
        ? anchorPosition - constraints.containingRange().min()
        : constraints.containingRange().max() - anchorPosition;
    return insetValue;
}

CheckedPtr<RenderBoxModelObject> AnchorPositionEvaluator::findAnchorForAnchorFunctionAndAttemptResolution(BuilderState& builderState, std::optional<ScopedName> anchorNameArgument)
{
    auto& style = builderState.style();
    style.setUsesAnchorFunctions();

    if (!builderState.anchorPositionedStates())
        return { };

    auto isValid = [&] {
        if (!builderState.element())
            return false;

        // FIXME: Support remaining box generating pseudo-elements (like ::marker).
        auto pseudoElement = style.pseudoElementType();
        if (pseudoElement && pseudoElement != PseudoElementType::Before && pseudoElement != PseudoElementType::After)
            return false;

        return true;
    };

    if (!isValid())
        return { };

    Styleable styleable { *const_cast<Element*>(builderState.element()), style.pseudoElementIdentifier() };

    // PseudoElement nodes are created on-demand by render tree builder so don't work as keys here.
    auto& anchorPositionedStates = *builderState.anchorPositionedStates();
    auto& anchorPositionedState = anchorPositionedStates.ensure(styleable, [&] {
        return makeUniqueRef<AnchorPositionedState>();
    }).iterator->value.get();

    auto scopedAnchorName = [&] {
        if (!anchorNameArgument)
            return defaultAnchorName(style);
        return anchorNameArgument;
    }();
    if (!scopedAnchorName)
        return { };

    auto resolvedAnchorName = ResolvedScopedName::createFromScopedName(styleable.element, *scopedAnchorName);

    // Collect anchor names that this element refers to in anchor() or anchor-size()
    bool isNewAnchorName = anchorPositionedState.anchorNames.add(resolvedAnchorName, scopedAnchorName->scopeOrdinal).isNewEntry;

    // If anchor resolution has progressed past FindAnchors, and we pick up a new anchor name, set the
    // stage back to FindAnchors. This restarts the resolution process to resolve newly added names.
    if (isNewAnchorName)
        anchorPositionedState.stage = AnchorPositionResolutionStage::FindAnchors;

    // An anchor() instance will be ready to be resolved when all referenced anchor-names
    // have been mapped to an actual anchor element in the DOM tree. At that point, we
    // should also have layout information for the anchor-positioned element alongside
    // the anchors referenced by the anchor-positioned element. Until then, we cannot
    // resolve this anchor() instance.
    if (anchorPositionedState.stage < AnchorPositionResolutionStage::Resolved)
        return { };

    auto anchorPositionedElement = anchorPositionedElementOrPseudoElement(builderState);

    CheckedPtr anchorPositionedRenderer = anchorPositionedElement ? anchorPositionedElement->renderer() : nullptr;
    if (!anchorPositionedRenderer) {
        // If no render tree information is present, the procedure is finished.
        return { };
    }

    // Anchor value may now be resolved using layout information

    RefPtr anchorElement = anchorPositionedState.anchorElements.get(resolvedAnchorName);
    if (!anchorElement) {
        // See: https://drafts.csswg.org/css-anchor-position-1/#valid-anchor-function
        return { };
    }

    return dynamicDowncast<RenderBoxModelObject>(anchorElement->renderer());
}

bool AnchorPositionEvaluator::propertyAllowsAnchorFunction(CSSPropertyID propertyID)
{
    return CSSProperty::isInsetProperty(propertyID);
}

std::optional<double> AnchorPositionEvaluator::evaluate(BuilderState& builderState, std::optional<ScopedName> elementName, Side side)
{
    auto& style = builderState.style();

    auto propertyID = builderState.cssPropertyID();
    auto physicalAxis = mapInsetPropertyToPhysicalAxis(propertyID, style.writingMode());

    // https://drafts.csswg.org/css-anchor-position-1/#anchor-valid
    auto isValidAnchor = [&] {
        // It’s being used in an inset property...
        if (!propertyAllowsAnchorFunction(propertyID))
            return false;

        // ...on an absolutely-positioned element.
        if (!style.hasOutOfFlowPosition())
            return false;

        // If its <anchor-side> specifies a physical keyword, it’s being used in an inset property in that axis.
        // (For example, left can only be used in left, right, or a logical inset property in the horizontal axis.)
        if (auto* sideID = std::get_if<CSSValueID>(&side); sideID && !anchorSideMatchesInsetProperty(*sideID, physicalAxis))
            return false;

        return true;
    };

    if (!isValidAnchor())
        return { };

    auto anchorRenderer = findAnchorForAnchorFunctionAndAttemptResolution(builderState, elementName);
    if (!anchorRenderer)
        return { };

    RefPtr anchorPositionedElement = anchorPositionedElementOrPseudoElement(builderState);
    if (!anchorPositionedElement)
        return { };

    CheckedPtr anchorPositionedRenderer = dynamicDowncast<RenderBox>(anchorPositionedElement->renderer());
    if (!anchorPositionedRenderer)
        return { };

    addAnchorFunctionScrollCompensatedAxis(style, *anchorPositionedRenderer, *anchorRenderer, physicalAxis);

    // Proceed with computing the inset value for the specified inset property.
    double insetValue = computeInsetValue(propertyID, *anchorRenderer, *anchorPositionedRenderer, side, builderState.positionTryFallback());

    // Adjust for CSS `zoom` property and page zoom.
    return insetValue / style.usedZoom();
}

// Returns the default anchor size dimension to use when it is not specified in
// anchor-size(). This matches the axis of the property that anchor-size() is used in.
NODELETE static AnchorSizeDimension defaultDimensionForPropertyID(CSSPropertyID propertyID)
{
    switch (propertyID) {
    case CSSPropertyID::Width:
    case CSSPropertyID::MinWidth:
    case CSSPropertyID::MaxWidth:
    case CSSPropertyID::Left:
    case CSSPropertyID::Right:
    case CSSPropertyID::MarginLeft:
    case CSSPropertyID::MarginRight:
        return AnchorSizeDimension::Width;

    case CSSPropertyID::Height:
    case CSSPropertyID::MinHeight:
    case CSSPropertyID::MaxHeight:
    case CSSPropertyID::Top:
    case CSSPropertyID::Bottom:
    case CSSPropertyID::MarginTop:
    case CSSPropertyID::MarginBottom:
        return AnchorSizeDimension::Height;

    case CSSPropertyID::BlockSize:
    case CSSPropertyID::MinBlockSize:
    case CSSPropertyID::MaxBlockSize:
    case CSSPropertyID::InsetBlockStart:
    case CSSPropertyID::InsetBlockEnd:
    case CSSPropertyID::MarginBlockStart:
    case CSSPropertyID::MarginBlockEnd:
        return AnchorSizeDimension::Block;

    case CSSPropertyID::InlineSize:
    case CSSPropertyID::MinInlineSize:
    case CSSPropertyID::MaxInlineSize:
    case CSSPropertyID::InsetInlineStart:
    case CSSPropertyID::InsetInlineEnd:
    case CSSPropertyID::MarginInlineStart:
    case CSSPropertyID::MarginInlineEnd:
        return AnchorSizeDimension::Inline;

    default:
        ASSERT_NOT_REACHED("anchor-size() being used in disallowed CSS property, which should not happen");
        return AnchorSizeDimension::Width;
    }
}

// Convert anchor size dimension to the physical dimension (width or height).
NODELETE static BoxAxis anchorSizeDimensionToPhysicalDimension(AnchorSizeDimension dimension, const Style::ComputedStyle& style, const Style::ComputedStyle& containerStyle)
{
    switch (dimension) {
    case AnchorSizeDimension::Width:
        return BoxAxis::Horizontal;
    case AnchorSizeDimension::Height:
        return BoxAxis::Vertical;
    case AnchorSizeDimension::Block:
        return mapAxisLogicalToPhysical(containerStyle.writingMode(), LogicalBoxAxis::Block);
    case AnchorSizeDimension::Inline:
        return mapAxisLogicalToPhysical(containerStyle.writingMode(), LogicalBoxAxis::Inline);
    case AnchorSizeDimension::SelfBlock:
        return mapAxisLogicalToPhysical(style.writingMode(), LogicalBoxAxis::Block);
    case AnchorSizeDimension::SelfInline:
        return mapAxisLogicalToPhysical(style.writingMode(), LogicalBoxAxis::Inline);
    }

    ASSERT_NOT_REACHED();
    return BoxAxis::Horizontal;
}

bool AnchorPositionEvaluator::propertyAllowsAnchorSizeFunction(CSSPropertyID propertyID)
{
    return CSSProperty::isSizingProperty(propertyID) || CSSProperty::isInsetProperty(propertyID) || CSSProperty::isMarginProperty(propertyID);
}

std::optional<double> AnchorPositionEvaluator::evaluateSize(BuilderState& builderState, std::optional<ScopedName> elementName, std::optional<AnchorSizeDimension> dimension)
{
    auto propertyID = builderState.cssPropertyID();
    const auto& style = builderState.style();

    auto isValidAnchorSize = [&] {
        // It’s being used in a sizing property, an inset property, or a margin property...
        if (!propertyAllowsAnchorSizeFunction(propertyID))
            return false;

        // ...on an absolutely-positioned element.
        if (!style.hasOutOfFlowPosition())
            return false;

        return true;
    };

    if (!isValidAnchorSize())
        return { };

    auto anchorRenderer = findAnchorForAnchorFunctionAndAttemptResolution(builderState, elementName);
    if (!anchorRenderer)
        return { };

    // Resolve the dimension (width or height) to return from the anchor positioned element.
    RefPtr anchorPositionedElement = anchorPositionedElementOrPseudoElement(builderState);
    if (!anchorPositionedElement)
        return { };

    CheckedPtr anchorPositionedRenderer = dynamicDowncast<RenderBox>(anchorPositionedElement->renderer());
    ASSERT(anchorPositionedRenderer);

    CheckedPtr anchorPositionedContainerRenderer = anchorPositionedRenderer->container();
    ASSERT(anchorPositionedContainerRenderer);

    auto resolvedDimension = dimension.value_or(defaultDimensionForPropertyID(propertyID));
    auto physicalDimension = anchorSizeDimensionToPhysicalDimension(resolvedDimension, anchorPositionedRenderer->style(), anchorPositionedContainerRenderer->style());

    if (builderState.positionTryFallback()) {
        // "For sizing properties, change the specified axis in anchor-size() functions to maintain the same relative relationship to the new direction that they had to the old."
        if (CSSProperty::isSizingProperty(propertyID)) {
            auto swapDimensions = builderState.positionTryFallback()->tactics.contains(PositionTryFallback::Tactic::FlipStart);
            if (swapDimensions)
                physicalDimension = oppositeAxis(physicalDimension);
        }
    }

    auto anchorBorderBoundingBox = [&]() {
        CheckedPtr container = dynamicDowncast<RenderLayerModelObject>(anchorPositionedRenderer->container());
        ASSERT(container);

        return AnchorPositionEvaluator::computeAnchorRectRelativeToContainingBlock(*anchorRenderer, *container, *anchorPositionedRenderer);
    }();

    // Adjust for CSS `zoom` property and page zoom.

    switch (physicalDimension) {
    case BoxAxis::Horizontal:
        return anchorBorderBoundingBox.width() / style.usedZoom();
    case BoxAxis::Vertical:
        return anchorBorderBoundingBox.height() / style.usedZoom();
    }

    ASSERT_NOT_REACHED();
    return { };
}

static const RenderElement* penultimateContainingBlockChainElement(const RenderElement& descendant, const RenderElement& ancestor)
{
    auto* currentElement = &descendant;
    for (CheckedPtr nextElement = currentElement->container(); nextElement; nextElement = nextElement->container()) {
        if (nextElement == &ancestor)
            return currentElement;
        currentElement = nextElement;
    }
    return nullptr;
}

// Given an element and its anchor name, locate the closest ancestor (*) element
// that establishes an anchor scope affecting this anchor name, and return the pointer
// to such element. If no ancestor establishes an anchor scope affecting this name,
// returns nullptr.
// (*): an anchor element can also establish an anchor scope containing itself. In this
// case, the return value is itself.
static CheckedPtr<const Element> anchorScopeForAnchorName(const RenderElement& renderer, const ResolvedScopedName anchorName)
{
    // Traverse up the composed tree through itself and each ancestor.
    CheckedPtr<const Element> anchorElement = renderer.element();
    ASSERT(anchorElement);
    for (CheckedPtr<const Element> currentAncestor = anchorElement; currentAncestor; currentAncestor = currentAncestor->parentElementInComposedTree()) {
        CheckedPtr currentAncestorStyle = currentAncestor->renderOrDisplayContentsStyle();
        if (!currentAncestorStyle)
            continue;
        const auto& currentAncestorAnchorScope = currentAncestorStyle->anchorScope();

        if (Style::NameScope::Type::None == currentAncestorAnchorScope.type)
            continue;

        CheckedPtr styleScope = Scope::forOrdinal(*currentAncestor, currentAncestorAnchorScope.scopeOrdinal);
        ASSERT(styleScope);
        if (anchorName.scopeIdentifier() != styleScope->identifier())
            continue;

        if (Style::NameScope::Type::All == currentAncestorAnchorScope.type
            || currentAncestorAnchorScope.names.contains(CustomIdent { anchorName.name() }))
            return currentAncestor;
    }

    return nullptr;
}

enum class TopLayerStatus : uint8_t { Same, Lower, Higher };
static TopLayerStatus computeTopLayerStatus(const RenderElement& anchored, const RenderElement& anchor)
{
    // Two elements are in the same top layer if they have the same top layer root (including if both are none).
    // An element A is in a higher top layer than an element B if A has a top layer root, and either B has a top
    // layer root earlier in the top layer than A’s, or B doesn’t have a top layer root at all.
    // https://drafts.csswg.org/css-position-4/#top-layer

    if (!anchored.document().hasTopLayerElement())
        return TopLayerStatus::Same;

    auto topLayerRoot = [&](auto& renderer) -> const RenderLayerModelObject* {
        for (auto* layer = renderer.enclosingLayer(); layer; layer = layer->parent()) {
            if (layer->establishesTopLayer())
                return &layer->renderer();
        }
        return nullptr;
    };

    CheckedPtr anchoredRoot = topLayerRoot(anchored);
    CheckedPtr anchorRoot = topLayerRoot(anchor);
    if (anchoredRoot == anchorRoot)
        return TopLayerStatus::Same;
    if (!anchoredRoot)
        return TopLayerStatus::Lower;
    if (!anchorRoot)
        return TopLayerStatus::Higher;

    auto& topLayerElements = anchored.document().topLayerElements();
    for (auto& topLayerElement : topLayerElements) {
        if (topLayerElement.ptr() == anchoredRoot->element())
            return TopLayerStatus::Lower;
        if (topLayerElement.ptr() == anchorRoot->element())
            return TopLayerStatus::Higher;
    }
    return TopLayerStatus::Lower;
}

// See: https://drafts.csswg.org/css-anchor-position-1/#acceptable-anchor-element
static bool isAcceptableAnchorElement(const RenderBoxModelObject& anchorRenderer, const Styleable& anchorPositioned, const std::optional<ResolvedScopedName> anchorName = { })
{
    // "Possible anchor is either an element or a fully styleable tree-abiding pseudo-element."
    // This always have an associated Element (for ::before/::after it is PseudoElement).
    if (!anchorRenderer.element())
        return false;

    CheckedPtr anchorPositionedRenderer = anchorPositioned.renderer();
    ASSERT(anchorPositionedRenderer);

    if (anchorName) {
        // Check that anchorRenderer has the specified name.
        ASSERT(anchorRenderer.style().anchorNames().containsIf(
            [anchorName](auto& scopedName) { return scopedName.name == anchorName->name(); }
        ));

        // The anchor and anchor-positioned element must be in the same scope.
        auto anchorScopeElement = anchorScopeForAnchorName(anchorRenderer, *anchorName);
        auto anchorPositionedScopeElement = anchorScopeForAnchorName(*anchorPositionedRenderer, *anchorName);
        if (anchorScopeElement != anchorPositionedScopeElement)
            return false;
    }

    // "possible anchor is laid out strictly before positioned el, aka one of the following is true:"
    auto topLayerStatus = computeTopLayerStatus(*anchorPositionedRenderer, anchorRenderer);
    switch (topLayerStatus) {
    case TopLayerStatus::Higher:
        // "- positioned el is in a higher top layer than possible anchor"
        return true;
    case TopLayerStatus::Same: {
        // "- Both elements are in the same top layer..."
        CheckedPtr containingBlock = anchorPositionedRenderer->container();
        ASSERT(containingBlock);

        CheckedPtr penultimateElement = penultimateContainingBlockChainElement(anchorRenderer, *containingBlock);
        if (!penultimateElement)
            return false;

        if (!penultimateElement->isOutOfFlowPositioned())
            return true;

        return is_lt(renderTreeOrder(*penultimateElement, *anchorPositionedRenderer));
    }
    case TopLayerStatus::Lower:
        return false;
    }
    ASSERT_NOT_REACHED();
    return false;
}

static RefPtr<Element> findImplicitAnchor(const Styleable& anchorPositioned)
{
    auto find = [&]() -> RefPtr<Element> {
        // "The implicit anchor element of a pseudo-element is its originating element, unless otherwise specified."
        // https://drafts.csswg.org/css-anchor-position-1/#implicit
        if (anchorPositioned.pseudoElementIdentifier)
            return anchorPositioned.element.ptr();

        // https://html.spec.whatwg.org/multipage/popover.html#the-popover-attribute
        // 24. Set element's implicit anchor element to invoker.
        if (auto popoverData = anchorPositioned.element->popoverData())
            return popoverData->invoker();

        return nullptr;
    };

    if (auto implicitAnchorElement = find()) {
        // "If [a spec] defines is an implicit anchor element for query el which is an acceptable anchor element for query el, return that element."
        // https://drafts.csswg.org/css-anchor-position-1/#target
        CheckedPtr anchor = dynamicDowncast<RenderBoxModelObject>(implicitAnchorElement->renderer());
        if (anchor && isAcceptableAnchorElement(*anchor, anchorPositioned))
            return implicitAnchorElement;
    }

    return nullptr;
}

static RefPtr<Element> findLastAcceptableAnchorWithName(ResolvedScopedName anchorName, ScopeOrdinal scopeOrdinal, const Styleable& anchorPositioned, const AnchorsForAnchorName& anchorsForAnchorName)
{
    if (anchorName.name() == implicitAnchorElementName().name)
        return findImplicitAnchor(anchorPositioned);

    auto findInScope = [&](ResolvedScopedName scopedName) -> RefPtr<Element> {
        const auto& anchors = anchorsForAnchorName.get(scopedName);

        for (auto& anchor : anchors | std::views::reverse) {
            if (isAcceptableAnchorElement(protect(anchor.get()), anchorPositioned, scopedName))
                return anchor->element();
        }

        return { };
    };

    if (!anchorPositioned.element->document().settings().cssAnchorNameHigherTreeEnabled())
        return findInScope(anchorName);

    // An anchor name is a loosely matched tree-scoped name, so a reference may match a name
    // declared in the same tree or an ancestor tree. https://drafts.csswg.org/css-shadow-1/#tree-scoped-name
    return resolveTreeScopedReference(anchorPositioned.element, { anchorName.name(), scopeOrdinal }, [&](const Scope& scope, const ScopedName&) {
        return findInScope({ anchorName.name(), scope.identifier() });
    });
}

static AnchorsForAnchorName collectAnchorsForAnchorName(const Document& document)
{
    if (!document.renderView())
        return { };

    AnchorsForAnchorName anchorsForAnchorName;

    auto& anchors = document.renderView()->anchors();
    for (CheckedRef anchorRenderer : anchors) {
        CheckedPtr anchorElement = anchorRenderer->element();
        ASSERT(anchorElement);

        for (auto& scopedName : anchorRenderer->style().anchorNames()) {
            auto resolvedScopedName = ResolvedScopedName::createFromScopedName(*anchorElement, scopedName);

            anchorsForAnchorName.ensure(resolvedScopedName, [&] {
                return AnchorsForAnchorName::MappedType { };
            }).iterator->value.append(anchorRenderer.get());
        }
    }

    // Sort them in tree order.
    for (auto& anchors : anchorsForAnchorName.values()) {
        std::ranges::sort(anchors, [](auto& a, auto& b) {
            RefPtr aElement = a->element();
            RefPtr bElement = b->element();

            if (!aElement || !bElement)
                return false;

            return is_lt(treeOrder<ComposedTreeIncludingPseudoElements>(*aElement, *bElement));
        });
    }

    return anchorsForAnchorName;
}

static AnchorElements findAnchorsForAnchorPositionedElement(const Styleable& anchorPositioned, const HashMap<ResolvedScopedName, ScopeOrdinal>& anchorNames, const AnchorsForAnchorName& anchorsForAnchorName)
{
    AnchorElements anchorElements;

    for (auto& [anchorName, scopeOrdinal] : anchorNames) {
        auto anchor = findLastAcceptableAnchorWithName(anchorName, scopeOrdinal, anchorPositioned, anchorsForAnchorName);
        anchorElements.add(anchorName, anchor);
    }

    return anchorElements;
}

void AnchorPositionEvaluator::updateAnchorPositioningStatesAfterInterleavedLayout(Document& document, AnchorPositionedStates& anchorPositionedStates)
{
    if (anchorPositionedStates.isEmpty())
        return;

    // FIXME: Make the code below oeprate on renderers (boxes) rather than elements.
    auto anchorsForAnchorName = collectAnchorsForAnchorName(document);

    auto& anchorPositionedToAnchorMap = document.styleScope().anchorPositionedToAnchorMap();

    for (auto& [weakAnchorPositioned, state] : anchorPositionedStates) {
        auto anchorPositioned = weakAnchorPositioned.styleable();
        if (!anchorPositioned)
            continue;

        CheckedPtr renderer = anchorPositioned->renderer();

        switch (state->stage) {
        case AnchorPositionResolutionStage::FindAnchors: {
            if (renderer) {
                // FIXME: Remove the redundant anchorElements member. The mappings are available in anchorPositionedToAnchorMap.
                state->anchorElements = findAnchorsForAnchorPositionedElement(*anchorPositioned, state->anchorNames, anchorsForAnchorName);
                if (isLayoutTimeAnchorPositioned(renderer->style()))
                    renderer->setNeedsLayout();

                Vector<ResolvedAnchor> anchors;
                for (auto& anchorNameAndElement : state->anchorElements) {
                    CheckedPtr anchorElement = anchorNameAndElement.value.get();
                    anchors.append(ResolvedAnchor {
                        .renderer = anchorElement ? dynamicDowncast<RenderBoxModelObject>(anchorElement->renderer()) : nullptr,
                        .name = anchorNameAndElement.key
                    });
                }

                anchorPositionedToAnchorMap.set(renderer, AnchorPositionedToAnchorEntry {
                    .anchors = WTF::move(anchors)
                });
            }

            // Temporary stage, the loop below could adjust it to WaitingForAnchorToBePositioned.
            state->stage = AnchorPositionResolutionStage::Resolved;
            break;
        }

        case AnchorPositionResolutionStage::WaitingForAnchorToBePositioned:
            break;

        case AnchorPositionResolutionStage::Resolved:
            if (auto anchoredBox = dynamicDowncast<RenderBox>(renderer))
                AnchorPositionEvaluator::captureScrollSnapshots(*anchoredBox, false);

            state->stage = AnchorPositionResolutionStage::Positioned;
            break;

        case AnchorPositionResolutionStage::Positioned:
            break;
        }
    }

    // This loop checks whether an anchor-positioned element anchors on another
    // anchor-positioned element. If so, and the anchor isn't positioned yet,
    // the anchor-positioned element has to wait until its anchor is positioned.
    // This loop is done _after_ the above loop to give anchors the change to
    // transition to Positioned.
    for (auto& [weakAnchorPositioned, state] : anchorPositionedStates) {
        auto anchorPositioned = weakAnchorPositioned.styleable();
        if (!anchorPositioned)
            continue;

        // This loop should run all the time, even when an anchor-positioned is already
        // Resolved/Positioned. It's possible an anchor it anchored to has regressed
        // back to FindAnchors (e.g because it adds a new anchor reference after
        // being Resolved/Positioned)

        CheckedPtr anchorPositionedRenderer = anchorPositioned->renderer();
        if (!anchorPositionedRenderer)
            continue;

        auto it = anchorPositionedToAnchorMap.find(*anchorPositionedRenderer);
        if (it == anchorPositionedToAnchorMap.end())
            continue;
        auto& anchorPositionedToAnchorEntry = it->value;

        bool allAnchorsPositioned = [&] () {
            for (auto& anchor : anchorPositionedToAnchorEntry.anchors) {
                CheckedPtr anchorRenderer = anchor.renderer;
                if (!anchorRenderer)
                    continue;

                auto anchorElement = Styleable::fromRenderer(*anchorRenderer);
                if (!anchorElement)
                    continue;

                if (auto anchorState = anchorPositionedStates.get(*anchorElement)) {
                    if (anchorState->stage < AnchorPositionResolutionStage::Positioned)
                        return false;
                }
            }

            return true;
        }();

        if (allAnchorsPositioned) {
            state->stage = std::max(state->stage, AnchorPositionResolutionStage::Resolved);
            if (isLayoutTimeAnchorPositioned(anchorPositionedRenderer->style()))
                anchorPositionedRenderer->setNeedsLayout();
        } else
            state->stage = AnchorPositionResolutionStage::WaitingForAnchorToBePositioned;

        anchorPositionedToAnchorEntry.allAnchorsPositioned = allAnchorsPositioned;
    }
}

void AnchorPositionEvaluator::updateAnchorPositionedStateForDefaultAnchorAndPositionVisibility(Element& element, const Style::ComputedStyle& style, AnchorPositionedStates& states)
{
    auto shouldResolveDefaultAnchor = isAnchorPositioned(style);

    // `position-visibility: no-overflow` should also work for non-anchor positioned out-of-flow boxes.
    // Create an empty anchor positioning state for it so we perform the required layout interleaving.
    auto hasPositionVisibilityNoOverflow = style.display().doesGenerateBox()
        && style.hasOutOfFlowPosition()
        && style.positionVisibility().contains(PositionVisibilityValue::NoOverflow);

    if (!shouldResolveDefaultAnchor && !hasPositionVisibilityNoOverflow)
        return;

    Styleable styleable { element, style.pseudoElementIdentifier() };

    auto& state = states.ensure(styleable, [&] {
        return makeUniqueRef<AnchorPositionedState>();
    }).iterator->value.get();

    if (shouldResolveDefaultAnchor) {
        if (auto anchorName = defaultAnchorName(style)) {
            // Always resolve the default anchor. Even if nothing is anchored to it we need it to compute the scroll compensation.
            auto resolvedDefaultAnchor = ResolvedScopedName::createFromScopedName(element, *anchorName);
            if (state.anchorNames.add(resolvedDefaultAnchor, anchorName->scopeOrdinal).isNewEntry) {
                // If anchor resolution has progressed past FindAnchors, and we pick up a new anchor name, set the
                // stage back to FindAnchors. This restarts the resolution process to resolve newly added names.
                state.stage = AnchorPositionResolutionStage::FindAnchors;
            }
        }
    }
}

auto AnchorPositionEvaluator::makeAnchorPositionedForAnchorMap(AnchorPositionedToAnchorMap& toAnchorMap) -> AnchorToAnchorPositionedMap
{
    AnchorToAnchorPositionedMap map;

    for (auto [anchorPositionedRenderer, anchors] : toAnchorMap) {
        auto styleable = Styleable::fromRenderer(protect(anchorPositionedRenderer));
        if (!styleable)
            continue;

        for (auto& anchor : anchors.anchors) {
            if (!anchor.renderer)
                continue;

            // FIXME: change AnchorToAnchorPositionedMap to use Styleable instead.
            RefPtr element = styleable->element.ptr();
            if (styleable->pseudoElementIdentifier)
                element = element->pseudoElementIfExists(*styleable->pseudoElementIdentifier);
            if (!element)
                continue;

            map.ensure(*protect(anchor.renderer), [&] {
                return Vector<Ref<Element>> { };
            }).iterator->value.append(*element);
        }
    }
    return map;
}

bool AnchorPositionEvaluator::isAnchorPositioned(const Style::ComputedStyle& style)
{
    return isStyleTimeAnchorPositioned(style) || isLayoutTimeAnchorPositioned(style);
}

bool AnchorPositionEvaluator::isStyleTimeAnchorPositioned(const Style::ComputedStyle& style)
{
    if (!style.display().doesGenerateBox() || !style.hasOutOfFlowPosition())
        return false;

    return style.usesAnchorFunctions();
}

bool AnchorPositionEvaluator::isLayoutTimeAnchorPositioned(const Style::ComputedStyle& style)
{
    if (!style.display().doesGenerateBox() || !style.hasOutOfFlowPosition())
        return false;

    if (!style.positionArea().isNone())
        return true;

    return style.justifySelf().isAnchorCenter() || style.alignSelf().isAnchorCenter();
}

NODELETE static CSSPropertyID flipHorizontal(CSSPropertyID propertyID)
{
    switch (propertyID) {
    case CSSPropertyID::Left:
        return CSSPropertyID::Right;
    case CSSPropertyID::Right:
        return CSSPropertyID::Left;
    case CSSPropertyID::MarginLeft:
        return CSSPropertyID::MarginRight;
    case CSSPropertyID::MarginRight:
        return CSSPropertyID::MarginLeft;
    default:
        return propertyID;
    }
}

NODELETE static CSSPropertyID flipVertical(CSSPropertyID propertyID)
{
    switch (propertyID) {
    case CSSPropertyID::Top:
        return CSSPropertyID::Bottom;
    case CSSPropertyID::Bottom:
        return CSSPropertyID::Top;
    case CSSPropertyID::MarginTop:
        return CSSPropertyID::MarginBottom;
    case CSSPropertyID::MarginBottom:
        return CSSPropertyID::MarginTop;
    default:
        return propertyID;
    }
}

static CSSPropertyID flipStart(CSSPropertyID propertyID, WritingMode writingMode)
{
    auto logicalProperty = CSSProperty::unresolvePhysicalProperty(propertyID, writingMode);

    auto flippedLogical = [&] {
        switch (logicalProperty) {
        case CSSPropertyID::InsetBlockStart:
            return CSSPropertyID::InsetInlineStart;
        case CSSPropertyID::InsetBlockEnd:
            return CSSPropertyID::InsetInlineEnd;
        case CSSPropertyID::BlockSize:
            return CSSPropertyID::InlineSize;
        case CSSPropertyID::MinBlockSize:
            return CSSPropertyID::MinInlineSize;
        case CSSPropertyID::MaxBlockSize:
            return CSSPropertyID::MaxInlineSize;
        case CSSPropertyID::InsetInlineStart:
            return CSSPropertyID::InsetBlockStart;
        case CSSPropertyID::InsetInlineEnd:
            return CSSPropertyID::InsetBlockEnd;
        case CSSPropertyID::InlineSize:
            return CSSPropertyID::BlockSize;
        case CSSPropertyID::MinInlineSize:
            return CSSPropertyID::MinBlockSize;
        case CSSPropertyID::MaxInlineSize:
            return CSSPropertyID::MaxBlockSize;
        case CSSPropertyID::MarginBlockStart:
            return CSSPropertyID::MarginInlineStart;
        case CSSPropertyID::MarginBlockEnd:
            return CSSPropertyID::MarginInlineEnd;
        case CSSPropertyID::MarginInlineStart:
            return CSSPropertyID::MarginBlockStart;
        case CSSPropertyID::MarginInlineEnd:
            return CSSPropertyID::MarginBlockEnd;
        case CSSPropertyID::AlignSelf:
            return CSSPropertyID::JustifySelf;
        case CSSPropertyID::JustifySelf:
            return CSSPropertyID::AlignSelf;
        default:
            return propertyID;
        }
    };
    return CSSProperty::resolveDirectionAwareProperty(flippedLogical(), writingMode);
}

CSSPropertyID AnchorPositionEvaluator::resolvePositionTryFallbackProperty(CSSPropertyID propertyID, WritingMode writingMode, const BuilderPositionTryFallback& fallback)
{
    ASSERT(!CSSProperty::isDirectionAwareProperty(propertyID));

    for (auto tactic : fallback.tactics) {
        switch (tactic) {
        case PositionTryFallback::Tactic::FlipInline:
            propertyID = writingMode.isHorizontal() ? flipHorizontal(propertyID) : flipVertical(propertyID);
            break;
        case PositionTryFallback::Tactic::FlipBlock:
            propertyID = writingMode.isHorizontal() ? flipVertical(propertyID) : flipHorizontal(propertyID);
            break;
        case PositionTryFallback::Tactic::FlipX:
            propertyID = flipHorizontal(propertyID);
            break;
        case PositionTryFallback::Tactic::FlipY:
            propertyID = flipVertical(propertyID);
            break;
        case PositionTryFallback::Tactic::FlipStart:
            propertyID = flipStart(propertyID, writingMode);
            break;
        }
    }
    return propertyID;
}

CSSValueID AnchorPositionEvaluator::resolvePositionTryFallbackValueForSelfPosition(CSSPropertyID propertyID, CSSValueID position, WritingMode writingMode, const BuilderPositionTryFallback& fallback)
{
    // Implements the bullet starting "For the self-alignment properties" from step 4 of https://drafts.csswg.org/css-anchor-position-1/#swap-due-to-a-try-tactic.

    ASSERT(propertyID == CSSPropertyID::AlignSelf || propertyID == CSSPropertyID::JustifySelf);

    auto flipSidedPosition = [](auto position) -> CSSValueID {
        // Swap to the "opposite" position if the current position is "sided".
        // If there is no opposite value, nothing is changed.
        switch (position) {
        case CSSValueID::Start:
            return CSSValueID::End;
        case CSSValueID::End:
            return CSSValueID::Start;
        case CSSValueID::SelfStart:
            return CSSValueID::SelfEnd;
        case CSSValueID::SelfEnd:
            return CSSValueID::SelfStart;
        case CSSValueID::FlexStart:
            return CSSValueID::FlexEnd;
        case CSSValueID::FlexEnd:
            return CSSValueID::FlexStart;
        case CSSValueID::Left:
            return CSSValueID::Right;
        case CSSValueID::Right:
            return CSSValueID::Left;
        default:
            return position;
        }
    };

    auto flipStart = [](auto writingMode, auto position) -> CSSValueID {
        // `justify-self` additionally takes `left`/`right`, `align-self` doesn't. When
        // applying `flip-start`, `justify-self` gets swapped with `align-self` (see
        // call to `flipStart` in `AnchorPositionEvaluator::resolvePositionTryFallbackProperty`).
        // So if we're resolving `justify-self` (which later gets swapped with `align-self`),
        // and the position is `left`/`right`, resolve it to `self-start`/`self-end`.
        switch (position) {
        case CSSValueID::Left:
            return writingMode.bidiDirection() == TextDirection::LTR ? CSSValueID::SelfStart : CSSValueID::SelfEnd;
        case CSSValueID::Right:
            return writingMode.bidiDirection() == TextDirection::LTR ? CSSValueID::SelfEnd : CSSValueID::SelfStart;
        default:
            return position;
        }
    };

    for (auto tactic : fallback.tactics) {
        switch (tactic) {
        case PositionTryFallback::Tactic::FlipBlock:
            if (propertyID == CSSPropertyID::AlignSelf)
                position = flipSidedPosition(position);
            break;
        case PositionTryFallback::Tactic::FlipInline:
            if (propertyID == CSSPropertyID::JustifySelf)
                position = flipSidedPosition(position);
            break;
        case PositionTryFallback::Tactic::FlipX:
            if (propertyID == (writingMode.isHorizontal() ? CSSPropertyID::JustifySelf : CSSPropertyID::AlignSelf))
                position = flipSidedPosition(position);
            break;
        case PositionTryFallback::Tactic::FlipY:
            if (propertyID == (writingMode.isHorizontal() ? CSSPropertyID::AlignSelf : CSSPropertyID::JustifySelf))
                position = flipSidedPosition(position);
            break;
        case PositionTryFallback::Tactic::FlipStart:
            if (propertyID == CSSPropertyID::JustifySelf)
                position = flipStart(writingMode, position);
            break;
        }
    }

    return position;
}

bool AnchorPositionEvaluator::overflowsInsetModifiedContainingBlock(const RenderBox& anchoredBox)
{
    if (!anchoredBox.isOutOfFlowPositioned())
        return false;

    auto inlineConstraints = PositionedLayoutConstraints { anchoredBox, LogicalBoxAxis::Inline };
    auto blockConstraints = PositionedLayoutConstraints { anchoredBox, LogicalBoxAxis::Block };
    inlineConstraints.computeInsets();
    blockConstraints.computeInsets();

    // https://drafts.csswg.org/css-anchor-position-1/#determine-position-fallback-styles
    // "If cb rect was negative-size in either axis and corrected into zero-size, continue."
    if (inlineConstraints.insetModifiedContainingRangeWasNegative() || blockConstraints.insetModifiedContainingRangeWasNegative())
        return true;

    auto anchorInlineSize = anchoredBox.logicalWidth() + anchoredBox.marginStart(anchoredBox.writingMode()) + anchoredBox.marginEnd(anchoredBox.writingMode());
    auto anchorBlockSize = anchoredBox.logicalHeight() + anchoredBox.marginBefore(anchoredBox.writingMode()) + anchoredBox.marginAfter(anchoredBox.writingMode());

    return inlineConstraints.insetModifiedContainingSize() < anchorInlineSize
        || blockConstraints.insetModifiedContainingSize() < anchorBlockSize;
}

bool AnchorPositionEvaluator::isDefaultAnchorInvisibleOrClippedByInterveningBoxes(const RenderBox& anchoredBox)
{
    CheckedPtr defaultAnchor = defaultAnchorForBox(anchoredBox);
    if (!defaultAnchor)
        return false;

    if (defaultAnchor->usedStyle().scriptObservableVisibility() == UsedVisibility::Hidden)
        return true;

    CheckedPtr anchorBox = dynamicDowncast<RenderBox>(*defaultAnchor);

    // https://drafts.csswg.org/css-anchor-position-1/#position-visibility
    // "An anchor box anchor is clipped by intervening boxes relative to a positioned box abspos relying on it if anchor’s ink overflow
    // rectangle is fully clipped by a box which is an ancestor of anchor but a descendant of abspos’s containing block."

    auto localAnchorRect = defaultAnchor->visualOverflowRect();
    CheckedPtr anchoredContainingBlock = anchoredBox.container();

    auto anchorRect = defaultAnchor->localToAbsoluteQuad(FloatQuad { localAnchorRect }).boundingBox();

    for (CheckedPtr anchorAncestor = defaultAnchor->container(); anchorAncestor && anchorAncestor != anchoredContainingBlock; anchorAncestor = anchorAncestor->container()) {
        if (!anchorAncestor->hasNonVisibleOverflow())
            continue;
        CheckedPtr clipAncestor = dynamicDowncast<RenderBox>(*anchorAncestor);
        if (!clipAncestor)
            continue;
        auto localClipRect = clipAncestor->overflowClipRect({ });
        auto clipRect = clipAncestor->localToAbsoluteQuad(FloatQuad { localClipRect }).boundingBox();
        if (!clipRect.intersects(anchorRect))
            return true;
    }

    if (anchorBox) {
        // Test for chained anchors.
        if (isDefaultAnchorInvisibleOrClippedByInterveningBoxes(*anchorBox))
            return true;
    }

    return false;
}

// FIXME: The code should operate fully on host/pseudoElementIdentifier pairs and not use PseudoElements to
// support pseudo-elements other than ::before/::after.
RefPtr<const Element> AnchorPositionEvaluator::anchorPositionedElementOrPseudoElement(BuilderState& builderState)
{
    RefPtr element = builderState.element();
    if (auto identifier = builderState.style().pseudoElementIdentifier())
        return element->pseudoElementIfExists(*identifier);
    return element;
}

bool AnchorPositionEvaluator::isAnchor(const Style::ComputedStyle& style)
{
    if (!style.anchorNames().isNone())
        return true;

    return isImplicitAnchor(style);
}

bool AnchorPositionEvaluator::isImplicitAnchor(const Style::ComputedStyle& style)
{
    // The invoker is an implicit anchor for the popover.
    // https://drafts.csswg.org/css-anchor-position-1/#implicit
    if (style.isPopoverInvoker())
        return true;

    // "The implicit anchor element of a pseudo-element is its originating element, unless otherwise specified."
    // https://drafts.csswg.org/css-anchor-position-1/#implicit
    auto isImplicitAnchorForPseudoElement = [&](PseudoElementType pseudoElementType) {
        const Style::ComputedStyle* pseudoElementStyle = style.pseudoElementStyle({ pseudoElementType });
        if (!pseudoElementStyle)
            return false;
        // If we have an explicit anchor name then there is no need for an implicit anchor.
        if (pseudoElementStyle->positionAnchor().isName())
            return false;

        return pseudoElementStyle->usesAnchorFunctions() || isLayoutTimeAnchorPositioned(*pseudoElementStyle);
    };
    return isImplicitAnchorForPseudoElement(PseudoElementType::Before) || isImplicitAnchorForPseudoElement(PseudoElementType::After);
}

std::optional<ScopedName> AnchorPositionEvaluator::defaultAnchorName(const Style::ComputedStyle& style)
{
    const auto& positionAnchor = style.positionAnchor();

    bool doesNotHaveDefaultAnchor = positionAnchor.isNone() || (positionAnchor.isNormal() && style.positionArea().isNone());
    if (doesNotHaveDefaultAnchor)
        return std::nullopt;

    if (auto name = positionAnchor.tryName())
        return *name;

    ASSERT(positionAnchor.isAuto() || (positionAnchor.isNormal() && !style.positionArea().isNone()));
    return implicitAnchorElementName();
}

CheckedPtr<RenderBoxModelObject> AnchorPositionEvaluator::defaultAnchorForBox(const RenderBox& box)
{
    if (!box.element())
        return nullptr;

    auto styleable = Styleable::fromRenderer(box);
    if (!styleable)
        return nullptr;

    auto& anchorPositionedMap = box.document().styleScope().anchorPositionedToAnchorMap();
    auto it = anchorPositionedMap.find(box);
    if (it == anchorPositionedMap.end())
        return nullptr;
    auto& anchors = it->value;

    if (!anchors.allAnchorsPositioned)
        return nullptr;

    auto anchorName = defaultAnchorName(protect(box.style()));
    if (!anchorName)
        return nullptr;

    auto resolvedAnchorName = ResolvedScopedName::createFromScopedName(styleable->element, *anchorName);

    for (auto& anchor : anchors.anchors) {
        if (resolvedAnchorName == anchor.name)
            return anchor.renderer.get();
    }
    return nullptr;
}

HashMap<WeakStyleable, size_t> AnchorPositionEvaluator::recordLastSuccessfulPositionOptions(const SingleThreadWeakHashSet<const RenderBox>& positionTryBoxes)
{
    HashMap<WeakStyleable, size_t> lastSuccessfulPositionOptionMap;

    for (CheckedRef positionTryBox : positionTryBoxes) {
        auto styleable = Styleable::fromRenderer(positionTryBox);
        if (!styleable)
            continue;

        if (auto usedPositionOptionIndex = positionTryBox->style().usedPositionOptionIndex())
            lastSuccessfulPositionOptionMap.add(*styleable, *usedPositionOptionIndex);
    }

    return lastSuccessfulPositionOptionMap;
}

} // namespace Style

} // namespace WebCore
