/*
 * Copyright (C) 2014-2026 Apple Inc. All rights reserved.
 * Copyright (C) 2020 Igalia S.L.
 * Copyright (C) 2026 Samuel Weinig <sam@webkit.org>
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
#include "ScrollSnapOffsetsInfo.h"

#include "ElementChildIteratorInlines.h"
#include "FloatQuad.h"
#include "LayoutRect.h"
#include "Logging.h"
#include "Node.h"
#include "RenderBox.h"
#include "RenderElementInlines.h"
#include "RenderObjectInlines.h"
#include "RenderView.h"
#include "ScrollAlignment.h"
#include "ScrollableArea.h"
#include "StyleComputedStyle+GettersInlines.h"
#include <ranges>
#include <wtf/Borrow.h>

namespace WebCore {

template <typename UnitType, typename RectType>
NODELETE static std::pair<UnitType, UnitType> rangeForAxis(RectType rect, ScrollEventAxis axis)
{
    return axis == ScrollEventAxis::Horizontal ? std::make_pair(rect.x(), rect.maxX()) : std::make_pair(rect.y(), rect.maxY());
}

template <typename UnitType, typename RectType>
bool ScrollSnapOffsetsInfo<UnitType, RectType>::snapOffsetCoversSnapport(const SnapOffset<UnitType>& snapOffset, ScrollEventAxis axis, UnitType axisOffset, UnitType viewportLength) const
{
    if (!snapOffset.hasSnapAreaLargerThanViewport)
        return false;

    // Tolerance is required because scroll offsets are integral, but snap offsets can be fractional.
    UnitType tolerance { 0.5f };
    for (auto areaIndex : snapOffset.snapAreaIndices) {
        auto [areaMin, areaMax] = rangeForAxis<UnitType>(snapAreas[areaIndex], axis);
        if (areaMin - tolerance <= axisOffset && areaMax + tolerance >= axisOffset + viewportLength)
            return true;
    }

    return false;
}

template bool LayoutScrollSnapOffsetsInfo::snapOffsetCoversSnapport(const SnapOffset<LayoutUnit>&, ScrollEventAxis, LayoutUnit, LayoutUnit) const;
template bool FloatScrollSnapOffsetsInfo::snapOffsetCoversSnapport(const SnapOffset<float>&, ScrollEventAxis, float, float) const;

template <typename UnitType>
struct PotentialSnapPointSearchResult {
    std::optional<std::pair<UnitType, unsigned>> previous;
    std::optional<std::pair<UnitType, unsigned>> next;
    std::optional<std::pair<UnitType, unsigned>> snapStop;
    bool landedInsideSnapAreaThatConsumesViewport;
};

template <typename InfoType, typename UnitType>
static PotentialSnapPointSearchResult<UnitType> searchForPotentialSnapPoints(const InfoType& info, ScrollEventAxis axis, UnitType viewportLength, UnitType destinationOffset, std::optional<UnitType> originalOffset)
{
    const auto& snapOffsets = info.offsetsForAxis(axis);
    std::optional<std::pair<UnitType, unsigned>> previous, next, exact, snapStop;
    bool landedInsideSnapAreaThatConsumesViewport = false;

    // A particular snap stop is better if it's between the original offset and destination offset and closer original
    // offset than the previously selected snap stop. We always want to stop at the snap stop closest to the original offset.
    auto isBetterSnapStop = [&](UnitType candidate) {
        if (!originalOffset)
            return false;
        auto original = *originalOffset;
        if (candidate <= std::min(destinationOffset, original) || candidate >= std::max(destinationOffset, original))
            return false;
        return !snapStop || std::abs(float { candidate - original }) < std::abs(float { (*snapStop).first - original });
    };

    for (unsigned i = 0; i < snapOffsets.size(); i++) {
        if (!landedInsideSnapAreaThatConsumesViewport && info.snapOffsetCoversSnapport(snapOffsets[i], axis, destinationOffset, viewportLength))
            landedInsideSnapAreaThatConsumesViewport = true;

        UnitType potentialSnapOffset = snapOffsets[i].offset;
        if (potentialSnapOffset == destinationOffset)
            exact = std::make_pair(potentialSnapOffset, i);
        else if (potentialSnapOffset < destinationOffset)
            previous = std::make_pair(potentialSnapOffset, i);
        else if (!next && potentialSnapOffset > destinationOffset)
            next = std::make_pair(potentialSnapOffset, i);

        if (snapOffsets[i].stop == ScrollSnapStop::Always && isBetterSnapStop(potentialSnapOffset))
            snapStop = std::make_pair(potentialSnapOffset, i);
    }

    if (exact)
        return { exact, exact, snapStop, landedInsideSnapAreaThatConsumesViewport };
    return { previous, next, snapStop, landedInsideSnapAreaThatConsumesViewport };
}

template <typename UnitType, typename PointType>
NODELETE static UnitType componentForAxis(PointType point, ScrollEventAxis axis)
{
    return axis == ScrollEventAxis::Horizontal ? point.x() : point.y();
}

template <typename InfoType, typename UnitType, typename SizeType>
NODELETE static bool offsetHasVisibleSnapArea(const InfoType& info, const SnapOffset<UnitType>& snapOffset, const SnapOffset<UnitType>& snapOffsetOther, ScrollEventAxis axis, const SizeType& viewportSize)
{
    auto otherAxis = axis == ScrollEventAxis::Horizontal ? ScrollEventAxis::Vertical : ScrollEventAxis::Horizontal;
    auto viewportLengthInOtherAxis = axis == ScrollEventAxis::Horizontal ? viewportSize.height() : viewportSize.width();
    
    for (auto index : snapOffset.snapAreaIndices) {
        const auto& snapArea = info.snapAreas[index];
        auto [otherAxisMin, otherAxisMax] = rangeForAxis<UnitType>(snapArea, otherAxis);
        if ((snapOffsetOther.offset + viewportLengthInOtherAxis) > otherAxisMin && snapOffsetOther.offset <= otherAxisMax)
            return true;
    }
    return false;
}

template <typename InfoType, typename UnitType, typename PointType, typename SizeType>
static size_t findCompatibleSnapArea(const InfoType& info, const SnapOffset<UnitType>& snapOffset, ScrollEventAxis axis, const SizeType& viewportSize, PointType destinationOffsetPoint)
{
    auto otherAxis = axis == ScrollEventAxis::Horizontal ? ScrollEventAxis::Vertical : ScrollEventAxis::Horizontal;
    auto viewportLength = axis == ScrollEventAxis::Horizontal ? viewportSize.width() : viewportSize.height();
    auto viewportLengthInOtherAxis = otherAxis == ScrollEventAxis::Horizontal ? viewportSize.width() : viewportSize.height();
    auto scrollDestinationInOtherAxis = componentForAxis<UnitType, PointType>(destinationOffsetPoint, otherAxis);
    return snapOffset.snapAreaIndices.findIf([&] (auto index) {
        Borrow snapAreas = info.snapAreas;
        const auto& snapArea = snapAreas[index];
        auto [axisMin, axisMax] = rangeForAxis<UnitType>(snapArea, axis);
        auto [otherAxisMin, otherAxisMax] = rangeForAxis<UnitType>(snapArea, otherAxis);
        if (info.offsetsForAxis(otherAxis).isEmpty() && ((scrollDestinationInOtherAxis + viewportLengthInOtherAxis) < otherAxisMin || scrollDestinationInOtherAxis > otherAxisMax))
            return false;
        return (snapOffset.offset + viewportLength) > axisMin && snapOffset.offset <= axisMax;
    });
}

template <typename InfoType, typename UnitType, typename PointType, typename SizeType>
static void adjustPreviousAndNextForOnScreenSnapAreas(const InfoType& info, ScrollEventAxis axis, const SizeType& viewportSize, PointType destinationOffsetPoint, PotentialSnapPointSearchResult<UnitType>& searchResult)
{
    // findCompatibleSnapArea needs to look at all compatible snap areas, which might be a large
    // number for snap areas arranged in a grid. Since this might be expensive, this code tries
    // to look at the mostly closest compatible snap areas first.
    const auto& snapOffsets = info.offsetsForAxis(axis);
    Borrow borrowedSnapOffsets = snapOffsets;
    if (searchResult.previous) {
        unsigned oldIndex = (*searchResult.previous).second;
        searchResult.previous.reset();
        for (unsigned offset = 0; offset <= oldIndex; offset++) {
            unsigned index = oldIndex - offset;
            const auto& snapOffset = borrowedSnapOffsets[index];
            if (findCompatibleSnapArea(info, snapOffset, axis, viewportSize, destinationOffsetPoint) != notFound) {
                searchResult.previous = { snapOffset.offset, index };
                break;
            }
        }
    }

    if (searchResult.next) {
        unsigned oldIndex = (*searchResult.next).second;
        searchResult.next.reset();
        for (unsigned index = oldIndex; index < snapOffsets.size(); index++) {
            const auto& snapOffset = borrowedSnapOffsets[index];
            if (findCompatibleSnapArea(info, snapOffset, axis, viewportSize, destinationOffsetPoint) != notFound) {
                searchResult.next = { snapOffset.offset, index };
                break;
            }
        }
    }
}

template <typename InfoType, typename SizeType, typename LayoutType, typename PointType>
static std::pair<LayoutType, std::optional<unsigned>> closestSnapOffsetWithInfoAndAxis(const InfoType& info, ScrollEventAxis axis, const SizeType& viewportSize, PointType scrollDestinationOffsetPoint, float velocity, std::optional<LayoutType> originalOffsetForDirectionalSnapping, ScrollSnapPointSelectionMethod selectionMethod)
{
    auto scrollDestinationOffset = axis == ScrollEventAxis::Horizontal ? scrollDestinationOffsetPoint.x() : scrollDestinationOffsetPoint.y();
    const auto& snapOffsets = info.offsetsForAxis(axis);
    auto pairForNoSnapping = std::make_pair(scrollDestinationOffset, std::nullopt);
    if (snapOffsets.isEmpty())
        return pairForNoSnapping;

    auto viewportLength = axis == ScrollEventAxis::Horizontal ? viewportSize.width() : viewportSize.height();
    auto searchResult = searchForPotentialSnapPoints(info, axis, viewportLength, scrollDestinationOffset, originalOffsetForDirectionalSnapping);
    if (searchResult.snapStop)
        return *(searchResult.snapStop);

    adjustPreviousAndNextForOnScreenSnapAreas<InfoType, LayoutType, PointType, SizeType>(info, axis, viewportSize, scrollDestinationOffsetPoint, searchResult);
    auto& previous = searchResult.previous;
    auto& next = searchResult.next;

    // From https://www.w3.org/TR/css-scroll-snap-1/#snap-overflow
    // "If the snap area is larger than the snapport in a particular axis, then any scroll position
    // in which the snap area covers the snapport, and the distance between the geometrically
    // previous and subsequent snap positions in that axis is larger than size of the snapport in
    // that axis, is a valid snap position in that axis. The UA may use the specified alignment as a
    // more precise target for certain scroll operations (e.g. explicit paging)."
    if (searchResult.landedInsideSnapAreaThatConsumesViewport && (!previous || !next || ((*next).first - (*previous).first) >= viewportLength))
        return pairForNoSnapping;

    auto isNearEnoughToOffsetForProximity = [&](LayoutType candidateSnapOffset) {
        if (!info.strictness || *info.strictness != ScrollSnapStrictness::Proximity)
            return true;

        // This is an arbitrary choice for what it means to be "in proximity" of a snap offset. We should play around with
        // this and see what feels best.
        static const float ratioOfScrollPortAxisLengthToBeConsideredForProximity = 0.3;
        return std::abs(float {candidateSnapOffset - scrollDestinationOffset}) <= (viewportLength * ratioOfScrollPortAxisLengthToBeConsideredForProximity);
    };

    if (scrollDestinationOffset <= snapOffsets.first().offset)
        return isNearEnoughToOffsetForProximity(snapOffsets.first().offset) ? std::make_pair(snapOffsets.first().offset, std::make_optional(0u)) : pairForNoSnapping;

    if (scrollDestinationOffset >= snapOffsets.last().offset) {
        unsigned lastIndex = static_cast<unsigned>(snapOffsets.size() - 1);
        return isNearEnoughToOffsetForProximity(snapOffsets.last().offset) ? std::make_pair(snapOffsets.last().offset, std::make_optional(lastIndex)) : pairForNoSnapping;
    }

    if (previous && !isNearEnoughToOffsetForProximity((*previous).first))
        previous.reset();
    if (next && !isNearEnoughToOffsetForProximity((*next).first))
        next.reset();

    if (originalOffsetForDirectionalSnapping) {
        // From https://www.w3.org/TR/css-scroll-snap-1/#choosing
        // "User agents must ensure that a user can “escape” a snap position, regardless of the scroll
        // method. For example, if the snap type is mandatory and the next snap position is more than
        // two screen-widths away, a naïve “always snap to nearest” selection algorithm might “trap” the
        //
        // For a directional scroll, we never snap back to the original scroll position or before it,
        // always preferring the snap offset in the scroll direction. Prefer the actual scroll
        // direction (velocity) to decide which side to discard, since the predicted destination can
        // collapse onto the original offset (e.g. when momentum prediction is disabled); only fall
        // back to the destination for non-directional scrolls where velocity is 0.
        auto& originalOffset = *originalOffsetForDirectionalSnapping;
        bool scrollingForward = velocity ? velocity > 0 : scrollDestinationOffset > originalOffset;
        bool scrollingBackward = velocity ? velocity < 0 : scrollDestinationOffset < originalOffset;
        if (scrollingForward && previous && (*previous).first <= originalOffset)
            previous.reset();
        if (scrollingBackward && next && (*next).first >= originalOffset)
            next.reset();
    }

    if (!previous && !next)
        return pairForNoSnapping;
    if (!previous)
        return *next;
    if (!next)
        return *previous;

    // Paging (Page Down / Space) must not skip over snap points.
    // https://drafts.csswg.org/css-scroll-snap-1/#snap-overflow : the UA may use the specified
    // alignment as a more precise target for explicit paging. The directional filtering above
    // discarded any snap offset at or behind the original offset, so `previous` is the farthest snap
    // point within one page in the scroll direction and `next` is the nearest one beyond the page.
    // Land on the within-page candidate so paging advances at most a page without skipping content;
    // when there is none the fallbacks above already picked the nearest snap point beyond the page.
    if (selectionMethod == ScrollSnapPointSelectionMethod::Paging && originalOffsetForDirectionalSnapping) {
        bool scrollingForward = velocity ? velocity > 0 : scrollDestinationOffset > *originalOffsetForDirectionalSnapping;
        return scrollingForward ? *previous : *next;
    }

    // The directional filtering above has already discarded any snap offset that would trap the
    // scroll (i.e. one at or behind the original offset), so both remaining candidates are valid
    // targets in the scroll direction. Among them, prefer whichever is closest to the scroll
    // destination, so a snap point between the origin and the destination is preferred over one that
    // overshoots it. Break an exact tie using the scroll direction, preferring the previous offset when
    // there is none.
    auto distanceToPrevious = scrollDestinationOffset - (*previous).first;
    auto distanceToNext = (*next).first - scrollDestinationOffset;
    if (distanceToPrevious == distanceToNext)
        return velocity <= 0 ? *previous : *next;
    return distanceToPrevious < distanceToNext ? *previous : *next;
}

static LayoutRect computeScrollSnapPortRect(const Style::ComputedStyle& style, const LayoutRect& rect)
{
    auto result = rect;
    result.contract(Style::extentForRect(style.scrollPaddingBox(), rect, style.usedZoomForLength()));
    return result;
}

NODELETE static LayoutRect computeScrollSnapAreaRect(const Style::ComputedStyle& style, const LayoutRect& rect)
{
    auto result = rect;
    result.expand(Style::extentForRect(style.scrollMarginBox(), rect, style.usedZoomForLength()));
    return result;
}

NODELETE static LayoutUnit computeScrollSnapAlignOffset(LayoutUnit minLocation, LayoutUnit maxLocation, ScrollSnapAxisAlignType alignment, bool axisIsFlipped)
{
    switch (alignment) {
    case ScrollSnapAxisAlignType::Start:
        return axisIsFlipped ? maxLocation : minLocation;
    case ScrollSnapAxisAlignType::Center:
        return (minLocation + maxLocation) / 2;
    case ScrollSnapAxisAlignType::End:
        return axisIsFlipped ? minLocation : maxLocation;
    default:
        ASSERT_NOT_REACHED();
        return 0;
    }
}

// https://drafts.csswg.org/css-scroll-snap-1/#scroll-snap-align
void adjustScrollAlignmentForScrollSnapAlign(const RenderElement& renderer, ScrollAlignment* alignX, ScrollAlignment* alignY)
{
    if (!alignX && !alignY)
        return;

    auto snapAlign = renderer.style().scrollSnapAlign();
    if (snapAlign.isNone())
        return;

    auto writingMode = renderer.writingMode();
    bool hasVerticalWritingMode = writingMode.isVertical();

    auto alignmentForAxis = [](ScrollSnapAxisAlignType type, bool axisIsFlipped, const ScrollAlignment& startAlignment, const ScrollAlignment& endAlignment, const ScrollAlignment& fallback) -> ScrollAlignment {
        switch (type) {
        case ScrollSnapAxisAlignType::Start:
            return axisIsFlipped ? endAlignment : startAlignment;
        case ScrollSnapAxisAlignType::Center:
            return ScrollAlignment::alignCenterAlways;
        case ScrollSnapAxisAlignType::End:
            return axisIsFlipped ? startAlignment : endAlignment;
        case ScrollSnapAxisAlignType::None:
            break;
        }
        return fallback;
    };

    // scroll-snap-align is specified as block / inline; resolve to physical axes and directions.
    auto xAlignType = hasVerticalWritingMode ? snapAlign.blockAlign : snapAlign.inlineAlign;
    auto yAlignType = hasVerticalWritingMode ? snapAlign.inlineAlign : snapAlign.blockAlign;

    if (alignX)
        *alignX = alignmentForAxis(xAlignType, !writingMode.isAnyLeftToRight(), ScrollAlignment::alignLeftAlways, ScrollAlignment::alignRightAlways, *alignX);
    if (alignY)
        *alignY = alignmentForAxis(yAlignType, !writingMode.isAnyTopToBottom(), ScrollAlignment::alignTopAlways, ScrollAlignment::alignBottomAlways, *alignY);
}

bool mayHaveScrollSnappedBoxes(const RenderBox& scrollingElementBox)
{
    if (scrollingElementBox.style().scrollSnapType().isNone())
        return false;

    auto& boxesWithScrollSnapPositions = scrollingElementBox.view().boxesWithScrollSnapPositions();
    if (boxesWithScrollSnapPositions.computeIsEmpty())
        return false;

    return true;
}

void updateSnapOffsetsForScrollableArea(ScrollableArea& scrollableArea, const RenderBox& scrollingElementBox, const Style::ComputedStyle& scrollingElementStyle, LayoutRect viewportRectInBorderBoxCoordinates, WritingMode writingMode, Element* focusedElement, Element* targetElement)
{
    auto scrollSnapTypeContainer = scrollingElementStyle.scrollSnapType().tryContainer();
    const auto& boxesWithScrollSnapPositions = scrollingElementBox.view().boxesWithScrollSnapPositions();
    if (!scrollSnapTypeContainer || boxesWithScrollSnapPositions.computeIsEmpty()) {
        scrollableArea.clearSnapOffsets();
        return;
    }

    // When several snap areas resolve to the same snap offset (an aligned "tie"), the snap offset's
    // snapTargetID records the box that should be re-snapped to per the priority order in
    // https://drafts.csswg.org/css-scroll-snap-1/#re-snap: a focused element, then a fragment-targeted
    // element, then the first box in tree order. isFocused/isTarget accumulate across all areas
    // sharing the offset (not just the first one added).
    //
    // boxesWithScrollSnapPositions is a hash set with arbitrary iteration order, so snapAreaIndices
    // isn't naturally in tree order like it would be if boxes were visited in tree order. Rather than
    // sorting every snap box up front, insert each new index in tree order relative only to the other
    // indices already tied at this exact offset (almost always zero or one of them).
    auto addOrUpdateStopForSnapOffset = [](HashMap<LayoutUnit, SnapOffset<LayoutUnit>>& offsets, LayoutUnit newOffset, ScrollSnapStop stop, bool hasSnapAreaLargerThanViewport, bool isFocused, bool isTarget, NodeIdentifier snapTargetID, size_t snapAreaIndex, const Vector<CheckedRef<const RenderBox>>& snapBoxesByAreaIndex)
    {
        auto& offset = offsets.ensure(newOffset, [&] {
            return SnapOffset<LayoutUnit> { newOffset, stop, hasSnapAreaLargerThanViewport, isFocused, isTarget, snapTargetID, { } };
        }).iterator->value;

        // If the offset already exists, we ensure that it has ScrollSnapStop::Always, when appropriate.
        if (stop == ScrollSnapStop::Always)
            offset.stop = ScrollSnapStop::Always;

        // A focused box takes precedence over a fragment-targeted one, which takes precedence over the
        // box that first established this offset. Update snapTargetID to reflect the highest-priority
        // box seen so far so that re-snapping follows it.
        if (isFocused && !offset.isFocused)
            offset.snapTargetID = snapTargetID;
        else if (isTarget && !offset.isFocused && !offset.isTarget)
            offset.snapTargetID = snapTargetID;
        offset.isFocused |= isFocused;
        offset.isTarget |= isTarget;

        offset.hasSnapAreaLargerThanViewport |= hasSnapAreaLargerThanViewport;

        Ref newElement = *snapBoxesByAreaIndex[snapAreaIndex]->element();
        auto insertionPoint = std::ranges::find_if(offset.snapAreaIndices, [&](size_t existingIndex) {
            Ref existingElement = *snapBoxesByAreaIndex[existingIndex]->element();
            return is_lt(treeOrder<ComposedTree>(newElement, existingElement));
        });
        offset.snapAreaIndices.insert(insertionPoint - offset.snapAreaIndices.begin(), snapAreaIndex);
    };

    HashMap<LayoutUnit, SnapOffset<LayoutUnit>> verticalSnapOffsetsMap;
    HashMap<LayoutUnit, SnapOffset<LayoutUnit>> horizontalSnapOffsetsMap;
    Vector<LayoutRect> snapAreas;
    Vector<NodeIdentifier> snapAreasIDs;

    // Parallel to snapAreas/snapAreasIDs, used only to compare tree order between areas that tie at
    // the same snap offset (see addOrUpdateStopForSnapOffset above).
    Vector<CheckedRef<const RenderBox>> snapBoxesByAreaIndex;

    auto maxScrollOffset = scrollableArea.maximumScrollOffset();
    maxScrollOffset.clampNegativeToZero();
    auto scrollPosition = LayoutPoint { scrollableArea.scrollPosition() };

    bool scrollerXAxisFlipped = !writingMode.isAnyLeftToRight();
    bool scrollerYAxisFlipped = !writingMode.isAnyTopToBottom();
    bool scrollerHasVerticalWritingMode = writingMode.isVertical();

    bool hasHorizontalSnapOffsets = scrollSnapTypeContainer->axis == ScrollSnapAxis::Both || scrollSnapTypeContainer->axis == ScrollSnapAxis::XAxis;
    bool hasVerticalSnapOffsets = scrollSnapTypeContainer->axis == ScrollSnapAxis::Both || scrollSnapTypeContainer->axis == ScrollSnapAxis::YAxis;

    if (scrollSnapTypeContainer->axis == ScrollSnapAxis::Block) {
        hasHorizontalSnapOffsets = scrollerHasVerticalWritingMode;
        hasVerticalSnapOffsets = !scrollerHasVerticalWritingMode;
    }
    if (scrollSnapTypeContainer->axis == ScrollSnapAxis::Inline) {
        hasHorizontalSnapOffsets = !scrollerHasVerticalWritingMode;
        hasVerticalSnapOffsets = scrollerHasVerticalWritingMode;
    }

    // The bounds of the scrolling container's snap port, where the top left of the scrolling container's border box is the origin.
    auto scrollSnapPort = computeScrollSnapPortRect(scrollingElementStyle, viewportRectInBorderBoxCoordinates);
    LOG_WITH_STREAM(ScrollSnap, stream << "Computing scroll snap offsets for " << scrollableArea << " in snap port " << scrollSnapPort);

    for (CheckedRef child : boxesWithScrollSnapPositions) {
        if (!child->element())
            continue;
        // A snap area snaps the nearest scroll container in each axis, which differ when a single-axis scroll container
        // is in between.
        bool isSnapContainerInHorizontalAxis = hasHorizontalSnapOffsets && child->enclosingScrollableContainer(BoxAxis::Horizontal) == &scrollingElementBox;
        bool isSnapContainerInVerticalAxis = hasVerticalSnapOffsets && child->enclosingScrollableContainer(BoxAxis::Vertical) == &scrollingElementBox;
        if (!isSnapContainerInHorizontalAxis && !isSnapContainerInVerticalAxis)
            continue;
        // The bounds of the child element's snap area, where the top left of the scrolling container's border box is the origin.
        // The snap area is the bounding box of the child element's border box, after applying transformations.
        OptionSet<MapCoordinatesMode> options = { MapCoordinatesMode::UseTransforms, MapCoordinatesMode::IgnoreStickyOffsets };
        auto scrollSnapArea = LayoutRect(child->localToContainerQuad(FloatQuad(child->borderBoundingBox()), &scrollingElementBox, options).boundingBox());

        // localToContainerQuad will transform the scroll snap area by the scroll position, except in the case that this position is
        // coming from a ScrollView. We want the transformed area, but without scroll position taken into account.
        if (!scrollableArea.isScrollView())
            scrollSnapArea.moveBy(scrollPosition);

        scrollSnapArea = computeScrollSnapAreaRect(child->style(), scrollSnapArea);
        LOG_WITH_STREAM(ScrollSnap, stream << "    Considering scroll snap target area " << scrollSnapArea << " scroll snap id: " << child->element()->nodeIdentifier() << " element: " << *child->element());

        auto alignment = child->style().scrollSnapAlign();
        auto stop = child->style().scrollSnapStop();

        // From https://drafts.csswg.org/css-scroll-snap-1/#scroll-snap-align:
        // "Start and end alignments are resolved with respect to the writing mode of the snap container unless the
        // scroll snap area is larger than the snapport, in which case they are resolved with respect to the writing
        // mode of the box itself."
        bool areaXAxisFlipped = scrollerXAxisFlipped;
        bool areaYAxisFlipped = scrollerYAxisFlipped;
        bool areaHasVerticalWritingMode = child->writingMode().isVertical();
        if ((areaHasVerticalWritingMode && scrollSnapArea.height() > scrollSnapPort.height())
            || (!areaHasVerticalWritingMode && scrollSnapArea.width() > scrollSnapPort.width())) {
            areaXAxisFlipped = !child->writingMode().isAnyLeftToRight();
            areaYAxisFlipped = !child->writingMode().isAnyTopToBottom();
        }

        // When a single-axis scroll container in between snaps the area in the other axis, the block and inline alignments
        // map to physical axes using the writing mode of that single-axis scroll container.
        bool alignmentHasVerticalWritingMode = scrollerHasVerticalWritingMode;
        if (!isSnapContainerInHorizontalAxis || !isSnapContainerInVerticalAxis) {
            if (CheckedPtr nearestScrollContainer = child->enclosingScrollableContainer(); nearestScrollContainer && nearestScrollContainer != &scrollingElementBox)
                alignmentHasVerticalWritingMode = nearestScrollContainer->writingMode().isVertical();
        }
        auto xAlign = alignmentHasVerticalWritingMode ? alignment.blockAlign : alignment.inlineAlign;
        auto yAlign = alignmentHasVerticalWritingMode ? alignment.inlineAlign : alignment.blockAlign;
        bool snapsHorizontally = isSnapContainerInHorizontalAxis && xAlign != ScrollSnapAxisAlignType::None;
        bool snapsVertically = isSnapContainerInVerticalAxis && yAlign != ScrollSnapAxisAlignType::None;

        if (!snapsHorizontally && !snapsVertically)
            continue;

        // The scroll snap area is defined via its scroll position, so convert the snap area rectangle to be relative to scroll offsets.
        auto snapAreaOriginRelativeToBorderEdge = scrollSnapArea.location() - scrollSnapPort.location();
        auto scrollSnapAreaAsOffsets = LayoutRect(scrollableArea.scrollOffsetFromPosition(roundedIntPoint(snapAreaOriginRelativeToBorderEdge)), scrollSnapArea.size());
        snapAreas.append(scrollSnapAreaAsOffsets);
        
        // Per https://drafts.csswg.org/css-scroll-snap-1/#multiple-aligned, a snap area is treated as
        // focused/targeted if it is the focused/fragment-targeted element or has it as a descendant.
        auto isFocused = child->element() ? child->element()->contains(focusedElement) : false;
        auto isTarget = child->element() ? child->element()->contains(targetElement) : false;
        auto identifier = protect(child->element())->nodeIdentifier();
        snapAreasIDs.append(identifier);
        snapBoxesByAreaIndex.append(child);

        if (snapsHorizontally) {
            auto absoluteScrollXPosition = computeScrollSnapAlignOffset(scrollSnapArea.x(), scrollSnapArea.maxX(), xAlign, areaXAxisFlipped) - computeScrollSnapAlignOffset(scrollSnapPort.x(), scrollSnapPort.maxX(), xAlign, areaXAxisFlipped);
            auto absoluteScrollOffset = clampTo<int>(scrollableArea.scrollOffsetFromPosition({ roundToInt(absoluteScrollXPosition), 0 }).x(), 0, maxScrollOffset.x());
            addOrUpdateStopForSnapOffset(horizontalSnapOffsetsMap, absoluteScrollOffset, stop, scrollSnapAreaAsOffsets.width() > scrollSnapPort.width(), isFocused, isTarget, identifier, snapAreas.size() - 1, snapBoxesByAreaIndex);
        }
        if (snapsVertically) {
            auto absoluteScrollYPosition = computeScrollSnapAlignOffset(scrollSnapArea.y(), scrollSnapArea.maxY(), yAlign, areaYAxisFlipped) - computeScrollSnapAlignOffset(scrollSnapPort.y(), scrollSnapPort.maxY(), yAlign, areaYAxisFlipped);
            auto absoluteScrollOffset = clampTo<int>(scrollableArea.scrollOffsetFromPosition({ 0, roundToInt(absoluteScrollYPosition) }).y(), 0, maxScrollOffset.y());
            addOrUpdateStopForSnapOffset(verticalSnapOffsetsMap, absoluteScrollOffset, stop, scrollSnapAreaAsOffsets.height() > scrollSnapPort.height(), isFocused, isTarget, identifier, snapAreas.size() - 1, snapBoxesByAreaIndex);
        }

        if (!snapAreas.isEmpty())
            LOG_WITH_STREAM(ScrollSnap, stream << " => Computed snap areas: " << snapAreas);
    }

    auto compareSnapOffsets = [](const SnapOffset<LayoutUnit>& a, const SnapOffset<LayoutUnit>& b)
    {
        return a.offset < b.offset;
    };

    auto horizontalSnapOffsets = copyToVector(horizontalSnapOffsetsMap.values());
    if (!horizontalSnapOffsets.isEmpty()) {
        std::ranges::sort(horizontalSnapOffsets, compareSnapOffsets);
        LOG_WITH_STREAM(ScrollSnap, stream << " => Computed horizontal scroll snap offsets: " << horizontalSnapOffsets);
    }

    auto verticalSnapOffsets = copyToVector(verticalSnapOffsetsMap.values());
    if (!verticalSnapOffsets.isEmpty()) {
        std::ranges::sort(verticalSnapOffsets, compareSnapOffsets);
        LOG_WITH_STREAM(ScrollSnap, stream << " => Computed vertical scroll snap offsets: " << verticalSnapOffsets);
    }

    scrollableArea.setScrollSnapOffsetInfo({
        scrollSnapTypeContainer->strictness,
        horizontalSnapOffsets,
        verticalSnapOffsets,
        snapAreas,
        snapAreasIDs,
        scrollerHasVerticalWritingMode
    });
}

static float convertOffsetUnit(LayoutUnit input, float deviceScaleFactor)
{
    return roundToDevicePixel(input, deviceScaleFactor, false);
}

NODELETE static LayoutUnit convertOffsetUnit(float input, float /* scaleFactor */)
{
    return LayoutUnit(input);
}

template <typename InputType, typename InputRectType, typename OutputType, typename OutputRectType>
static ScrollSnapOffsetsInfo<OutputType, OutputRectType> convertOffsetInfo(const ScrollSnapOffsetsInfo<InputType, InputRectType>& input, float scaleFactor = 0.0)
{
    auto convertOffsets = [scaleFactor](const Vector<SnapOffset<InputType>>& input)
    {
        return input.map([scaleFactor](auto& offset) -> SnapOffset<OutputType> {
            return { convertOffsetUnit(offset.offset, scaleFactor), offset.stop, offset.hasSnapAreaLargerThanViewport, offset.isFocused, offset.isTarget, offset.snapTargetID, offset.snapAreaIndices };
        });
    };

    auto convertRects = [scaleFactor](const Vector<InputRectType>& input)
    {
        return input.map([scaleFactor](auto& rect) -> OutputRectType {
            return {
                convertOffsetUnit(rect.x(), scaleFactor), convertOffsetUnit(rect.y(), scaleFactor),
                convertOffsetUnit(rect.width(), scaleFactor), convertOffsetUnit(rect.height(), scaleFactor)
            };
        });
    };

    return {
        input.strictness,
        convertOffsets(input.horizontalSnapOffsets),
        convertOffsets(input.verticalSnapOffsets),
        convertRects(input.snapAreas),
        input.snapAreasIDs,
        input.scrollerHasVerticalWritingMode
    };
}

template <> template <>
LayoutScrollSnapOffsetsInfo FloatScrollSnapOffsetsInfo::convertUnits(float /* unusedScaleFactor */) const
{
    return convertOffsetInfo<float, FloatRect, LayoutUnit, LayoutRect>(*this);

}

template <> template <>
FloatScrollSnapOffsetsInfo LayoutScrollSnapOffsetsInfo::convertUnits(float deviceScaleFactor) const
{
    return convertOffsetInfo<LayoutUnit, LayoutRect, float, FloatRect>(*this, deviceScaleFactor);

}

template <typename InfoType, typename UnitType, typename SizeType>
NODELETE static bool snapOffsetsAreMutuallyVisible(const InfoType& info, const SnapOffset<UnitType>& horizontal, const SnapOffset<UnitType>& vertical, const SizeType& viewportSize)
{
    return offsetHasVisibleSnapArea(info, horizontal, vertical, ScrollEventAxis::Horizontal, viewportSize)
        && offsetHasVisibleSnapArea(info, vertical, horizontal, ScrollEventAxis::Vertical, viewportSize);
}

template <typename InfoType, typename UnitType, typename SizeType, typename PointType>
static std::optional<std::pair<UnitType, std::optional<unsigned>>> closestSnapOffsetVisibleWithOtherAxis(const InfoType& info, ScrollEventAxis axis, const SnapOffset<UnitType>& otherAxisSnapOffset, const SizeType& viewportSize, PointType scrollDestinationOffset)
{
    const auto& snapOffsets = info.offsetsForAxis(axis);
    Borrow borrowedSnapOffsets = snapOffsets;
    auto destination = componentForAxis<UnitType, PointType>(scrollDestinationOffset, axis);
    std::optional<std::pair<UnitType, std::optional<unsigned>>> closest;
    float closestDistance = 0;
    for (unsigned i = 0; i < snapOffsets.size(); i++) {
        const auto& snapOffset = borrowedSnapOffsets[i];
        bool isVisible = axis == ScrollEventAxis::Horizontal
            ? snapOffsetsAreMutuallyVisible(info, snapOffset, otherAxisSnapOffset, viewportSize)
            : snapOffsetsAreMutuallyVisible(info, otherAxisSnapOffset, snapOffset, viewportSize);
        if (!isVisible)
            continue;
        float distance = std::abs(float { snapOffset.offset - destination });
        if (!closest || distance < closestDistance) {
            closest = std::make_pair(snapOffset.offset, std::make_optional(i));
            closestDistance = distance;
        }
    }
    return closest;
}

template <typename InfoType, typename UnitType, typename SizeType, typename PointType>
std::pair<UnitType, std::optional<unsigned>> static ensureVisibleTarget(const InfoType& info, std::pair<UnitType, std::optional<unsigned>>& horizontal, std::pair<UnitType, std::optional<unsigned>>& vertical, ScrollEventAxis axis, const SizeType& viewportSize, PointType scrollDestinationOffset)
{
    auto result = [&] {
        return axis == ScrollEventAxis::Horizontal ? horizontal : vertical;
    };

    if (!horizontal.second || !vertical.second)
        return result();

    const auto& snapOffsetsHorizontal = info.offsetsForAxis(ScrollEventAxis::Horizontal);
    const auto& snapOffsetsVertical = info.offsetsForAxis(ScrollEventAxis::Vertical);
    Borrow borrowedSnapOffsetsHorizontal = snapOffsetsHorizontal;
    Borrow borrowedSnapOffsetsVertical = snapOffsetsVertical;
    const auto& horizontalSnapOffset = borrowedSnapOffsetsHorizontal[*horizontal.second];
    const auto& verticalSnapOffset = borrowedSnapOffsetsVertical[*vertical.second];
    if (snapOffsetsAreMutuallyVisible(info, horizontalSnapOffset, verticalSnapOffset, viewportSize))
        return result();

    auto distanceToDestination = [&](UnitType x, UnitType y) {
        float deltaX = x - scrollDestinationOffset.x();
        float deltaY = y - scrollDestinationOffset.y();
        return deltaX * deltaX + deltaY * deltaY;
    };

    auto verticalForHorizontal = closestSnapOffsetVisibleWithOtherAxis(info, ScrollEventAxis::Vertical, horizontalSnapOffset, viewportSize, scrollDestinationOffset);
    auto horizontalForVertical = closestSnapOffsetVisibleWithOtherAxis(info, ScrollEventAxis::Horizontal, verticalSnapOffset, viewportSize, scrollDestinationOffset);

    bool keepVertical = horizontalForVertical && (!verticalForHorizontal || distanceToDestination(horizontalForVertical->first, vertical.first) <= distanceToDestination(horizontal.first, verticalForHorizontal->first));
    if (keepVertical)
        horizontal = *horizontalForVertical;
    else if (verticalForHorizontal)
        vertical = *verticalForHorizontal;

    return result();
}

template <> template <>
std::pair<LayoutUnit, std::optional<unsigned>> LayoutScrollSnapOffsetsInfo::closestSnapOffset(ScrollEventAxis axis, const LayoutSize& viewportSize, LayoutPoint scrollDestinationOffset, float velocity, std::optional<LayoutUnit> originalPositionForDirectionalSnapping, ScrollSnapPointSelectionMethod selectionMethod) const
{
    auto horizontal = closestSnapOffsetWithInfoAndAxis(*this, ScrollEventAxis::Horizontal, viewportSize, scrollDestinationOffset, velocity, originalPositionForDirectionalSnapping, selectionMethod);
    auto vertical = closestSnapOffsetWithInfoAndAxis(*this, ScrollEventAxis::Vertical, viewportSize, scrollDestinationOffset, velocity, originalPositionForDirectionalSnapping, selectionMethod);
    return ensureVisibleTarget(*this, horizontal, vertical, axis, viewportSize, scrollDestinationOffset);
}

template <> template<>
std::pair<float, std::optional<unsigned>> FloatScrollSnapOffsetsInfo::closestSnapOffset(ScrollEventAxis axis, const FloatSize& viewportSize, FloatPoint scrollDestinationOffset, float velocity, std::optional<float> originalPositionForDirectionalSnapping, ScrollSnapPointSelectionMethod selectionMethod) const
{
    auto horizontal = closestSnapOffsetWithInfoAndAxis(*this, ScrollEventAxis::Horizontal, viewportSize, scrollDestinationOffset, velocity, originalPositionForDirectionalSnapping, selectionMethod);
    auto vertical = closestSnapOffsetWithInfoAndAxis(*this, ScrollEventAxis::Vertical, viewportSize, scrollDestinationOffset, velocity, originalPositionForDirectionalSnapping, selectionMethod);
    return ensureVisibleTarget(*this, horizontal, vertical, axis, viewportSize, scrollDestinationOffset);
}

}
