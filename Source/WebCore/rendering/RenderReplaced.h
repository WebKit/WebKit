/*
 * Copyright (C) 1999 Lars Knoll (knoll@kde.org)
 * Copyright (C) 2004, 2005, 2006, 2007, 2009 Apple Inc. All rights reserved.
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
 *
 */

#pragma once

#include <WebCore/RenderBox.h>

namespace WebCore {

struct NaturalDimensions;

namespace Paint {
class ReplacedPainter;
}

class RenderReplaced : public RenderBox {
    WTF_MAKE_TZONE_ALLOCATED(RenderReplaced);
    WTF_OVERRIDE_DELETE_FOR_CHECKED_PTR(RenderReplaced);
    friend class Paint::ReplacedPainter;
public:
    virtual ~RenderReplaced();

    bool shouldRespectZeroIntrinsicWidth() const;
    bool shouldRespectZeroIntrinsicHeight() const;

    void computeReplacedOutOfFlowPositionedLogicalHeight(LogicalExtentComputedValues&) const;
    void computeReplacedOutOfFlowPositionedLogicalWidth(LogicalExtentComputedValues&) const;

    LayoutRect replacedContentRect(NaturalDimensions zoomedNaturalDimensions) const;
    WEBCORE_EXPORT LayoutRect replacedContentRect() const;
    LayoutRect replacedContentPaintRect() const;
    LayoutRect replacedContentPaintRect(const LayoutRect& replacedContentRect, NaturalDimensions zoomedNaturalDimensions) const;

    std::optional<FloatRect> resolvedObjectViewBox(const FloatSize& physicalIntrinsicSize) const;

    // Out-of-line so callers outside style/rendering/layout code don't need to pull in
    // the (compile-time-expensive) computed style getter headers just to check this.
    NODELETE WEBCORE_EXPORT bool hasObjectViewBoxSet() const;

    // Returns the full content rect scaled so the view-box sub-region maps onto destRect,
    // or destRect itself when object-view-box is not set.
    LayoutRect computePaintRectForObjectViewBox(const LayoutRect& destRect) const;
    LayoutRect computePaintRectForObjectViewBox(const LayoutRect& destRect, const LayoutSize& intrinsicSize) const;

    // False only when object-view-box has a negative inset, making the view box a superset
    // of the natural size; in that case the painted content doesn't fully cover destRect.
    bool objectViewBoxIsContainedWithinNaturalSize() const;

    bool setNeedsLayoutIfNeededAfterIntrinsicSizeChange();

    LayoutSize intrinsicSize() const final;

    bool isContentLikelyVisibleInViewport();
    bool shouldInvalidateContentWidths() const override;

    virtual bool paintsContent() const { return true; }

    LayoutUnit computeReplacedLogicalHeightUsing(const Style::PreferredSize& logicalHeight, IsComputingIntrinsicSize = IsComputingIntrinsicSize::No) const;
    LayoutUnit computeReplacedLogicalHeightUsing(const Style::MinimumSize& logicalHeight) const;
    LayoutUnit computeReplacedLogicalHeightUsing(const Style::MaximumSize& logicalHeight) const;

    virtual LayoutUnit computeReplacedLogicalWidth(IsComputingIntrinsicSize  = IsComputingIntrinsicSize::No) const;
    virtual LayoutUnit computeReplacedLogicalHeight(std::optional<LayoutUnit> estimatedUsedWidth = std::nullopt) const;

    bool replacedMinLogicalHeightComputesAsNone() const;
    bool replacedMaxLogicalHeightComputesAsNone() const;

    virtual RenderReplaced* embeddedSVGRoot() const { return nullptr; }

    std::optional<double> preferredAspectRatio() const override;
    FloatSize preferredAspectRatioAsSize() const override;
    // The natural size and the preferred aspect ratio in the logical axes of the box, which its size comes from (CSS 2.2 §10.3.2, css-sizing-4
    // §5.1): the content's, or what size containment or object-view-box gives, and the default object size for an image whose content has no
    // natural width or height, the size of the containing block unless given.
    std::pair<FloatSize, FloatSize> naturalSizeAndPreferredAspectRatio(std::optional<LayoutSize> defaultObjectSize = { }) const;

    // The content box max-content width of an element with a preferred aspect ratio but no natural size, measured into the
    // available space. Used for flex base sizes.
    std::optional<LayoutUnit> stretchFitLogicalWidthWithoutNaturalSize() const;

protected:
    RenderReplaced(Type, Element&, UniqueRef<Style::ComputedStyle>&&, OptionSet<ReplacedFlag> = { });
    RenderReplaced(Type, Element&, UniqueRef<Style::ComputedStyle>&&, const LayoutSize& intrinsicSize, OptionSet<ReplacedFlag> = { });
    RenderReplaced(Type, Document&, UniqueRef<Style::ComputedStyle>&&, const LayoutSize& intrinsicSize, OptionSet<ReplacedFlag> = { });

    void layout() override;

    std::pair<LayoutUnit, LayoutUnit> computeIntrinsicLogicalWidths() const final;
    std::pair<LayoutUnit, LayoutUnit> computeIntrinsicKeywordLogicalWidths() const final;
    std::pair<LayoutUnit, LayoutUnit> computeAspectRatioAdjustedIntrinsicLogicalWidths() const;

    virtual LayoutUnit minimumReplacedHeight() const { return 0_lu; }

    NODELETE bool isSelected() const;

    void styleDidChange(Style::Difference, const Style::ComputedStyle* oldStyle) override;

    void setIntrinsicSize(const LayoutSize& intrinsicSize) { m_intrinsicSize = intrinsicSize; }
    virtual void intrinsicSizeChanged();
    virtual bool hasRelativeIntrinsicLogicalWidth() const { return false; }

    NODELETE LayoutRect localSelectionRect(bool checkWhetherSelected = true) const; // This is in local coordinates, but it's a physical rect (so the top left corner is physical top left).

    virtual void layoutShadowContent(const LayoutSize&);

    LayoutUnit computeReplacedLogicalWidthRespectingMinMaxWidth(LayoutUnit logicalWidth, IsComputingIntrinsicSize = IsComputingIntrinsicSize::No) const;
    template<typename T> LayoutUnit computeReplacedLogicalWidthRespectingMinMaxWidth(T logicalWidth, IsComputingIntrinsicSize isComputingIntrinsicSize = IsComputingIntrinsicSize::No) const { return computeReplacedLogicalWidthRespectingMinMaxWidth(LayoutUnit(logicalWidth), isComputingIntrinsicSize); }

    LayoutUnit computeReplacedLogicalHeightRespectingMinMaxHeight(LayoutUnit logicalHeight) const;
    template<typename T> LayoutUnit computeReplacedLogicalHeightRespectingMinMaxHeight(T logicalHeight) const { return computeReplacedLogicalHeightRespectingMinMaxHeight(LayoutUnit(logicalHeight)); }

    virtual NaturalDimensions zoomedNaturalDimensions() const = 0;

private:
    std::optional<LayoutSize> zoomedNaturalSize() const;

    LayoutUnit computeConstrainedLogicalWidth() const;

    template<typename SizeType> LayoutUnit computeReplacedLogicalWidthUsing(const SizeType& logicalWidth, IsComputingIntrinsicSize = IsComputingIntrinsicSize::No) const;
    template<typename SizeType> LayoutUnit computeReplacedLogicalHeightUsingGeneric(const SizeType& logicalHeight, IsComputingIntrinsicSize = IsComputingIntrinsicSize::No) const;
    bool replacedMinMaxLogicalHeightComputesAsNone(const auto& logicalHeight, const auto& initialLogicalHeight) const;


    ASCIILiteral renderName() const override { return "RenderReplaced"_s; }

    bool canHaveChildren() const override { return false; }

    std::pair<LayoutUnit, LayoutUnit> computeIntrinsicLogicalWidthContributions() final;
    void constrainIntrinsicLogicalWidthContributionsByMinMax(LayoutUnit& minContentLogicalWidthContribution, LayoutUnit& maxContentLogicalWidthContribution) const final;
    virtual void paintReplaced(PaintInfo&, const LayoutPoint&) { }

    RepaintRects localRectsForRepaint(RepaintOutlineBounds) const override;

    PositionWithAffinity positionForPoint(const LayoutPoint&, HitTestSource, const RenderFragmentContainer*) final;

    bool canBeSelectionLeaf() const override { return true; }

    LayoutRect selectionRectForRepaint(const RenderLayerModelObject* repaintContainer, bool clipToVisibleContent = true) final;
    void computeIntrinsicSizesConstrainedByTransferredMinMaxSizes(FloatSize& constrainedSize, FloatSize& intrinsicRatio) const;

    virtual bool shouldDrawSelectionTint() const;
    
    Color calculateHighlightColor() const;
    NODELETE bool isHighlighted(HighlightState, const RenderHighlight&) const;

    bool hasReplacedLogicalHeight() const;

    mutable LayoutSize m_intrinsicSize;
};

} // namespace WebCore

SPECIALIZE_TYPE_TRAITS_RENDER_OBJECT(RenderReplaced, isRenderReplaced())
