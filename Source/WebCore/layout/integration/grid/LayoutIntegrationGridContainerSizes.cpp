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
#include "LayoutIntegrationGridContainerSizes.h"

#include "GridSizeTypes.h"
#include "LocalFrameViewInlines.h"
#include "PositionedLayoutConstraints.h"
#include "RenderGrid.h"
#include "RenderView.h"
#include <wtf/CheckedPtr.h>
#include <wtf/CheckedRef.h>

namespace WebCore {
namespace LayoutIntegration {

static std::optional<LayoutUnit> minimumSizeConstraint(const Style::MinimumSize& computedMinimumSize, std::optional<LayoutUnit> percentageResolutionSize, BoxSizing boxSizing, LayoutUnit borderAndPadding, const Style::ZoomFactor& gridContainerZoom)
{
    auto minimumSize = WTF::switchOn(computedMinimumSize,
        [&gridContainerZoom](const Style::MinimumSize::Fixed& fixedValue) -> std::optional<LayoutUnit> {
            return Style::evaluate<LayoutUnit>(fixedValue, gridContainerZoom);
        },
        [&percentageResolutionSize](const Style::MinimumSize::Percentage& percentageValue) -> std::optional<LayoutUnit> {
            if (!percentageResolutionSize)
                return { };
            return Style::evaluate<LayoutUnit>(percentageValue, *percentageResolutionSize);
        },
        [&percentageResolutionSize, &gridContainerZoom](const Style::MinimumSize::Calc& calcValue) -> std::optional<LayoutUnit> {
            if (!percentageResolutionSize)
                return { };
            return Style::evaluate<LayoutUnit>(calcValue, *percentageResolutionSize, gridContainerZoom);
        },
        [](const CSS::Keyword::Auto&) -> std::optional<LayoutUnit> {
            return { };
        },
        [&percentageResolutionSize, &gridContainerZoom](const Style::MinimumSize::CalcSize& calcSizeValue) -> std::optional<LayoutUnit> {
            if (calcSizeValue.hasPercentage()) {
                if (!percentageResolutionSize)
                    return { };
                return Style::evaluate<LayoutUnit>(calcSizeValue, *percentageResolutionSize, gridContainerZoom);
            }
            return Style::evaluate<LayoutUnit>(calcSizeValue, 0_lu, gridContainerZoom);
        },
        // https://drafts.csswg.org/css-grid-1/#auto-repeat
        // The intrinsic keywords are not definite sizes, so they give no constraint to the number of auto-repeat tracks.
        // RenderBox applies them to the used size once the content size is known. stretch and -webkit-fill-available
        // are resolved by inlineAxisDefiniteMinMaxSizes and blockAxisDefiniteMinMaxSizes.
        [](const CSS::Keyword::MinContent&) -> std::optional<LayoutUnit> { return { }; },
        [](const CSS::Keyword::MaxContent&) -> std::optional<LayoutUnit> { return { }; },
        [](const CSS::Keyword::FitContent&) -> std::optional<LayoutUnit> { return { }; },
        [](const CSS::Keyword::Intrinsic&) -> std::optional<LayoutUnit> { return { }; },
        [](const CSS::Keyword::MinIntrinsic&) -> std::optional<LayoutUnit> { return { }; },
        [](const CSS::Keyword::Stretch&) -> std::optional<LayoutUnit> { return { }; },
        [](const CSS::Keyword::WebkitFillAvailable&) -> std::optional<LayoutUnit> { return { }; }
    );
    return minimumSize.transform([&](LayoutUnit size) {
        if (boxSizing == BoxSizing::BorderBox)
            size -= borderAndPadding;
        return std::max({ }, size);
    });
}

static std::optional<LayoutUnit> maximumSizeConstraint(const Style::MaximumSize& computedMaximumSize, std::optional<LayoutUnit> percentageResolutionSize, BoxSizing boxSizing, LayoutUnit borderAndPadding, const Style::ZoomFactor& gridContainerZoom)
{
    auto maximumSize = WTF::switchOn(computedMaximumSize,
        [&gridContainerZoom](const Style::MaximumSize::Fixed& fixedValue) -> std::optional<LayoutUnit> {
            return Style::evaluate<LayoutUnit>(fixedValue, gridContainerZoom);
        },
        [&percentageResolutionSize](const Style::MaximumSize::Percentage& percentageValue) -> std::optional<LayoutUnit> {
            if (!percentageResolutionSize)
                return { };
            return Style::evaluate<LayoutUnit>(percentageValue, *percentageResolutionSize);
        },
        [&percentageResolutionSize, &gridContainerZoom](const Style::MaximumSize::Calc& calcValue) -> std::optional<LayoutUnit> {
            if (!percentageResolutionSize)
                return { };
            return Style::evaluate<LayoutUnit>(calcValue, *percentageResolutionSize, gridContainerZoom);
        },
        [](const CSS::Keyword::None&) -> std::optional<LayoutUnit> {
            return { };
        },
        [&percentageResolutionSize, &gridContainerZoom](const Style::MaximumSize::CalcSize& calcSizeValue) -> std::optional<LayoutUnit> {
            if (calcSizeValue.hasPercentage()) {
                if (!percentageResolutionSize)
                    return { };
                return Style::evaluate<LayoutUnit>(calcSizeValue, *percentageResolutionSize, gridContainerZoom);
            }
            return Style::evaluate<LayoutUnit>(calcSizeValue, 0_lu, gridContainerZoom);
        },
        // https://drafts.csswg.org/css-grid-1/#auto-repeat
        // The intrinsic keywords are not definite sizes, so they give no constraint to the number of auto-repeat tracks.
        // RenderBox applies them to the used size once the content size is known. stretch and -webkit-fill-available
        // are resolved by inlineAxisDefiniteMinMaxSizes and blockAxisDefiniteMinMaxSizes.
        [](const CSS::Keyword::MinContent&) -> std::optional<LayoutUnit> { return { }; },
        [](const CSS::Keyword::MaxContent&) -> std::optional<LayoutUnit> { return { }; },
        [](const CSS::Keyword::FitContent&) -> std::optional<LayoutUnit> { return { }; },
        [](const CSS::Keyword::Intrinsic&) -> std::optional<LayoutUnit> { return { }; },
        [](const CSS::Keyword::MinIntrinsic&) -> std::optional<LayoutUnit> { return { }; },
        [](const CSS::Keyword::Stretch&) -> std::optional<LayoutUnit> { return { }; },
        [](const CSS::Keyword::WebkitFillAvailable&) -> std::optional<LayoutUnit> { return { }; }
    );
    return maximumSize.transform([&](LayoutUnit size) {
        if (boxSizing == BoxSizing::BorderBox)
            size -= borderAndPadding;
        return std::max({ }, size);
    });
}

// https://drafts.csswg.org/css-sizing-3/#cyclic-percentage-contribution
static bool containingBlockInlineSizeDependsOnContent(const RenderGrid& gridContainerRenderer)
{
    CheckedRef layoutContext = gridContainerRenderer.view().frameView().layoutContext();
    for (CheckedPtr ancestor = gridContainerRenderer.containingBlock(); ancestor; ancestor = ancestor->containingBlock()) {
        // The walk measures physical widths, so it ends at an ancestor with a different writing mode: an
        // orthogonal grid resolves against the containing block's block size (inlineAxisContainingBlockSize),
        // which layout computes from content, so no cycle goes through it.
        if (ancestor->isHorizontalWritingMode() != gridContainerRenderer.isHorizontalWritingMode())
            return false;
        auto& ancestorWidth = ancestor->style().logicalWidth();
        if (ancestorWidth.isFixed())
            return false;
        if (!ancestorWidth.isSpecified() && layoutContext->isComputingIntrinsicLogicalWidthFor(*ancestor))
            return true;
    }
    return false;
}

static std::optional<LayoutUnit> inlineAxisContainingBlockSize(const RenderGrid& gridContainerRenderer)
{
    if (gridContainerRenderer.isHorizontalWritingMode() != protect(gridContainerRenderer.containingBlock())->isHorizontalWritingMode()) {
        // The inline axis is the containing block's block axis.
        return gridContainerRenderer.perpendicularContainingBlockLogicalHeight();
    }
    if (gridContainerRenderer.isGridItem()) {
        // containingBlockLogicalWidthForContent() returns 0 for a grid area that is not resolved yet.
        if (auto gridAreaWidth = gridContainerRenderer.gridAreaContentLogicalWidth(); gridAreaWidth && !*gridAreaWidth)
            return { };
    }
    return gridContainerRenderer.containingBlockLogicalWidthForContent();
}

static bool resolvesAgainstContainingBlock(const auto& size)
{
    return size.isStretch() || size.isPercentOrCalculated() || size.isCalcSize();
}

struct DefiniteMinMaxSizes {
    std::optional<LayoutUnit> minimum;
    std::optional<LayoutUnit> maximum;
};

static DefiniteMinMaxSizes outOfFlowInlineAxisDefiniteMinMaxSizesForIntrinsicSizing(const RenderGrid& gridContainerRenderer)
{
    ASSERT(gridContainerRenderer.isOutOfFlowPositioned());
    CheckedRef gridContainerStyle = gridContainerRenderer.style();
    auto& minWidthStyle = gridContainerStyle->logicalMinWidth();
    auto& maxWidthStyle = gridContainerStyle->logicalMaxWidth();

    // https://drafts.csswg.org/css-position-3/#abspos-layout
    // "Because an absolutely positioned box does not affect the size of its containing block, its
    // available space is always definite."
    // "Percentages, however, are resolved against the absolute-position containing block size."
    std::optional<PositionedLayoutConstraints> inlineConstraints;
    std::optional<LayoutUnit> containingSize;
    if (resolvesAgainstContainingBlock(minWidthStyle) || resolvesAgainstContainingBlock(maxWidthStyle)) {
        inlineConstraints.emplace(gridContainerRenderer, LogicalBoxAxis::Inline);
        containingSize = inlineConstraints->containingSize();
        if (minWidthStyle.isStretch() || maxWidthStyle.isStretch())
            inlineConstraints->computeInsets();
    }

    auto boxSizing = gridContainerStyle->boxSizing();
    auto borderAndPaddingWidth = gridContainerRenderer.borderAndPaddingLogicalWidth();
    auto gridContainerZoom = gridContainerStyle->usedZoomForLength();
    auto resolvedConstraintForComputedSize = [&](auto& size) -> std::optional<LayoutUnit> {
        if (size.isStretch()) {
            ASSERT(!size.isCalcSize());
            return inlineConstraints->availableContentSpace();
        }
        if constexpr (std::same_as<std::remove_cvref_t<decltype(size)>, Style::MinimumSize>)
            return minimumSizeConstraint(size, containingSize.value_or(0_lu), boxSizing, borderAndPaddingWidth, gridContainerZoom);
        else
            return maximumSizeConstraint(size, containingSize, boxSizing, borderAndPaddingWidth, gridContainerZoom);
    };
    return { resolvedConstraintForComputedSize(minWidthStyle), resolvedConstraintForComputedSize(maxWidthStyle) };
}

static DefiniteMinMaxSizes inlineAxisDefiniteMinMaxSizes(const RenderGrid& gridContainerRenderer, IsComputingIntrinsicSize isComputingIntrinsicSize)
{
    if (isComputingIntrinsicSize == IsComputingIntrinsicSize::Yes && gridContainerRenderer.isOutOfFlowPositioned())
        return outOfFlowInlineAxisDefiniteMinMaxSizesForIntrinsicSizing(gridContainerRenderer);

    CheckedRef gridContainerStyle = gridContainerRenderer.style();
    auto gridContainerZoom = gridContainerStyle->usedZoomForLength();
    auto boxSizing = gridContainerStyle->boxSizing();

    auto& minWidthStyle = gridContainerStyle->logicalMinWidth();
    auto& maxWidthStyle = gridContainerStyle->logicalMaxWidth();

    // Only a percentage, calc(), stretch or calc-size() resolves against the containing block, so only those can be cyclic.
    auto containingBlockSize = [&] -> std::optional<LayoutUnit> {
        if (isComputingIntrinsicSize == IsComputingIntrinsicSize::Yes && (resolvesAgainstContainingBlock(minWidthStyle) || resolvesAgainstContainingBlock(maxWidthStyle)) && containingBlockInlineSizeDependsOnContent(gridContainerRenderer))
            return { };
        return inlineAxisContainingBlockSize(gridContainerRenderer);
    }();
    auto borderAndPaddingWidth = gridContainerRenderer.borderAndPaddingLogicalWidth();

    auto stretchedContentBoxWidth = [&](auto& size) -> LayoutUnit {
        return std::max(0_lu, gridContainerRenderer.computeSizingKeywordLogicalWidthUsing(size, *containingBlockSize, borderAndPaddingWidth) - borderAndPaddingWidth);
    };
    // https://drafts.csswg.org/css-sizing-4/#funcdef-width-stretch
    auto stretchFunctionContentBoxWidth = [&](auto& size, LayoutUnit argumentResolutionSize) -> LayoutUnit {
        auto argument = Style::evaluate<LayoutUnit>(size, argumentResolutionSize, gridContainerZoom);
        auto marginResolutionSize = containingBlockSize ? gridContainerRenderer.containingBlockLogicalWidthForBoxSizing(size) : 0_lu;
        return gridContainerRenderer.adjustContentBoxLogicalWidthForBoxSizing(size, argument, marginResolutionSize);
    };
    // Without a known size a percentage in a minimum size resolves against zero, and one in a maximum size is no constraint.
    auto constraint = [&](auto& size, std::optional<LayoutUnit> percentageResolutionSize) -> std::optional<LayoutUnit> {
        if (size.isStretch()) {
            if (!containingBlockSize)
                return { };
            return stretchedContentBoxWidth(size);
        }
        if (size.isStretchFunction()) {
            if constexpr (std::same_as<std::remove_cvref_t<decltype(size)>, Style::MaximumSize>) {
                if (!percentageResolutionSize && size.isPercentOrCalculated())
                    return { };
            }
            // Resolved against 0 when the containing block's size is not known.
            return stretchFunctionContentBoxWidth(size, percentageResolutionSize.value_or(0_lu));
        }
        if constexpr (std::same_as<std::remove_cvref_t<decltype(size)>, Style::MinimumSize>)
            return minimumSizeConstraint(size, percentageResolutionSize.value_or(0_lu), boxSizing, borderAndPaddingWidth, gridContainerZoom);
        else
            return maximumSizeConstraint(size, percentageResolutionSize, boxSizing, borderAndPaddingWidth, gridContainerZoom);
    };
    return { constraint(minWidthStyle, containingBlockSize), constraint(maxWidthStyle, containingBlockSize) };
}

static DefiniteMinMaxSizes blockAxisDefiniteMinMaxSizes(const RenderGrid& gridContainerRenderer)
{
    CheckedRef gridContainerStyle = gridContainerRenderer.style();
    auto& minHeightStyle = gridContainerStyle->logicalMinHeight();
    // An automatic minimum is indefinite, which RenderBox::computeContentLogicalHeight() would resolve to 0.
    auto minimum = minHeightStyle.isAuto() ? std::optional<LayoutUnit> { } : gridContainerRenderer.computeContentLogicalHeight(minHeightStyle, { });
    return { minimum, gridContainerRenderer.computeContentLogicalHeight(gridContainerStyle->logicalMaxHeight(), { }) };
}

static Layout::GridContainerAxisSizes outOfFlowBlockAxisContainerSizes(const RenderGrid& gridContainerRenderer, IsComputingIntrinsicSize isComputingIntrinsicSize)
{
    ASSERT(gridContainerRenderer.isOutOfFlowPositioned());
    CheckedRef gridContainerStyle = gridContainerRenderer.style();

    PositionedLayoutConstraints blockConstraints(gridContainerRenderer, LogicalBoxAxis::Block);
    blockConstraints.computeInsets();

    // https://drafts.csswg.org/css-position-3/#abspos-layout
    // "Percentages, however, are resolved against the absolute-position containing block size."
    auto containingSize = blockConstraints.containingSize();

    auto boxSizing = gridContainerStyle->boxSizing();
    auto borderAndPaddingHeight = gridContainerRenderer.borderAndPaddingLogicalHeight();
    auto fillAvailableContentBoxSize = [&] -> LayoutUnit {
        auto gridContainerAvailableLogicalHeight = protect(gridContainerRenderer.containingBlock())->availableLogicalHeight(AvailableLogicalHeightType::ExcludeMarginBorderPadding) - borderAndPaddingHeight;
        if (boxSizing == BoxSizing::BorderBox)
            gridContainerAvailableLogicalHeight -= borderAndPaddingHeight;
        return std::max(0_lu, gridContainerAvailableLogicalHeight);
    };

    auto isStretchKeyword = [](auto& size) {
        return size.isStretch() && !size.isFillAvailable();
    };
    auto gridContainerZoom = gridContainerStyle->usedZoomForLength();
    auto resolvedConstraintForComputedSize = [&](auto& size) -> std::optional<LayoutUnit> {
        if (isStretchKeyword(size))
            return std::optional<LayoutUnit> { blockConstraints.availableContentSpace() };
        if (size.isFillAvailable())
            return std::optional<LayoutUnit> { fillAvailableContentBoxSize() };
        if constexpr (std::same_as<std::remove_cvref_t<decltype(size)>, Style::MinimumSize>)
            return minimumSizeConstraint(size, containingSize, boxSizing, borderAndPaddingHeight, gridContainerZoom);
        else
            return maximumSizeConstraint(size, containingSize, boxSizing, borderAndPaddingHeight, gridContainerZoom);
    };
    auto minimum = resolvedConstraintForComputedSize(gridContainerStyle->logicalMinHeight());
    auto maximum = resolvedConstraintForComputedSize(gridContainerStyle->logicalMaxHeight());

    // https://drafts.csswg.org/css-position-3/#abspos-layout
    // "its width and height are resolved against this definite available space, as its preferred
    // size capped by its maximum size (if any), floored by its minimum size."
    auto clamped = [&](LayoutUnit preferredSize) {
        auto usedSize = maximum ? std::min(preferredSize, *maximum) : preferredSize;
        return minimum ? std::max(usedSize, *minimum) : usedSize;
    };

    auto& height = gridContainerStyle->logicalHeight();
    auto availableBlockSpace = [&] -> std::optional<LayoutUnit> {
        if (height.isFillAvailable())
            return clamped(fillAvailableContentBoxSize());
        if (isStretchKeyword(height))
            return clamped(blockConstraints.availableContentSpace());
        if (gridContainerRenderer.shouldComputeLogicalHeightFromAspectRatio()) {
            // The block size from the ratio depends on the inline size, which intrinsic sizing is computing.
            if (isComputingIntrinsicSize == IsComputingIntrinsicSize::Yes)
                return { };
            // https://drafts.csswg.org/css-position-3/#abspos-auto-size
            // "if the box has an aspect-ratio, then an automatic size in the ratio-dependent axis
            // is instead resolved as a max-content size".
            auto inlineSize = gridContainerRenderer.logicalWidth();
            auto aspectRatioValue = gridContainerStyle->logicalAspectRatio();
            LayoutUnit borderBoxBlockSize;
            if (gridContainerStyle->boxSizingForAspectRatio() == BoxSizing::BorderBox && gridContainerStyle->aspectRatio().isRatio() && !gridContainerRenderer.isRenderReplaced())
                borderBoxBlockSize = std::max(gridContainerRenderer.verticalBorderAndPaddingExtent(), LayoutUnit { inlineSize / aspectRatioValue });
            else
                borderBoxBlockSize = LayoutUnit { (inlineSize - gridContainerRenderer.horizontalBorderAndPaddingExtent()) / aspectRatioValue } + gridContainerRenderer.verticalBorderAndPaddingExtent();
            return clamped(std::max(0_lu, borderBoxBlockSize - borderAndPaddingHeight));
        }
        if (height.isAuto()) {
            // https://drafts.csswg.org/css-position-3/#abspos-auto-size
            // "If its self-alignment property in the relevant axis is stretch and neither of its
            // inset properties in that axis are auto, or if it is normal and the box is
            // non-replaced, […] and has no auto inset in the relevant axis, its automatic size is
            // its stretch-fit size. Otherwise its automatic size is its fit-content size."
            // The stretch-fit size is resolved solely against definite sizes and so is definite
            // for the grid's content, while the fit-content size is indefinite. This is the same
            // predicate RenderBox uses to choose between the two, so the size GFC sizes the content
            // against cannot disagree with the container's used block size. GFC does not read
            // logicalHeight(), which is reset to zero before grid layout.
            if (blockConstraints.insetFitsContent() || !blockConstraints.alignmentAppliesStretch(ItemPosition::Stretch))
                return { };
            return clamped(blockConstraints.availableContentSpace());
        }
        // The intrinsic sizing keywords are not definite sizes.
        if (height.isIntrinsic())
            return { };
        if (auto size = minimumSizeConstraint(height.asMinimumSize(), containingSize, boxSizing, borderAndPaddingHeight, gridContainerZoom))
            return clamped(*size);
        return { };
    }();

    return { availableBlockSpace, minimum, maximum };
}

// https://drafts.csswg.org/css-sizing-4/#valdef-aspect-ratio-ratio
// "If the <ratio> is degenerate, the property instead behaves as auto." hasRatio() excludes a plain <ratio> with a
// zero component; the finite, non-zero check catches every other degenerate ratio.
static bool hasPreferredAspectRatio(const RenderGrid& gridContainerRenderer)
{
    CheckedRef gridContainerStyle = gridContainerRenderer.style();
    if (!gridContainerStyle->aspectRatio().hasRatio())
        return false;
    auto aspectRatio = gridContainerStyle->logicalAspectRatio();
    return aspectRatio && std::isfinite(aspectRatio);
}

// https://drafts.csswg.org/css-sizing-4/#aspect-ratio
class AspectRatioConverter {
public:
    static AspectRatioConverter create(const RenderGrid& gridContainerRenderer)
    {
        ASSERT(hasPreferredAspectRatio(gridContainerRenderer));
        CheckedRef gridContainerStyle = gridContainerRenderer.style();
        return { gridContainerStyle->logicalAspectRatio(), gridContainerStyle->boxSizingForAspectRatio(), gridContainerRenderer.borderAndPaddingLogicalWidth(), gridContainerRenderer.borderAndPaddingLogicalHeight() };
    }

    Layout::ContentBoxSize inlineSizeForBlockSize(Layout::ContentBoxSize blockSize) const
    {
        // https://drafts.csswg.org/css-sizing-4/#propdef-aspect-ratio
        // For a plain <ratio>, "size calculations involving the aspect ratio work with the dimensions of the
        // box specified by box-sizing"; for auto && <ratio>, they "work with the content box dimensions
        // always".
        if (m_boxSizingForAspectRatio == BoxSizing::ContentBox)
            return { LayoutUnit { blockSize.value * m_aspectRatio } };
        auto borderBoxBlockSize = blockSize.value + m_borderAndPaddingBlockSize;
        return { std::max(0_lu, LayoutUnit { borderBoxBlockSize * m_aspectRatio } - m_borderAndPaddingInlineSize) };
    }

private:
    AspectRatioConverter(double aspectRatio, BoxSizing boxSizingForAspectRatio, LayoutUnit borderAndPaddingInlineSize, LayoutUnit borderAndPaddingBlockSize)
        : m_aspectRatio(aspectRatio)
        , m_boxSizingForAspectRatio(boxSizingForAspectRatio)
        , m_borderAndPaddingInlineSize(borderAndPaddingInlineSize)
        , m_borderAndPaddingBlockSize(borderAndPaddingBlockSize)
    {
    }

    double m_aspectRatio;
    BoxSizing m_boxSizingForAspectRatio;
    LayoutUnit m_borderAndPaddingInlineSize;
    LayoutUnit m_borderAndPaddingBlockSize;
};

// https://drafts.csswg.org/css-sizing-4/#aspect-ratio-size-transfers
// Only the block axis's minimum transfers, and only to the inline axis.
static std::optional<LayoutUnit> transferredInlineAxisMinimumSize(const AspectRatioConverter& aspectRatioConverter, const Layout::GridContainerAxisSizes& inlineAxisContainerSizes, const Layout::GridContainerAxisSizes& blockAxisContainerSizes)
{
    // "Sizing constraints in either axis (the origin axis) are transferred through the preferred aspect ratio and
    // applied to any indefinite minimum, maximum, or preferred size in the other axis (the destination axis) as
    // follows: First, any definite minimum size is converted and transferred from the origin to destination axis."
    if (inlineAxisContainerSizes.definiteMinimumSize || !blockAxisContainerSizes.definiteMinimumSize)
        return { };
    auto transferredMinimumSize = aspectRatioConverter.inlineSizeForBlockSize({ *blockAxisContainerSizes.definiteMinimumSize }).value;
    // "This transferred minimum is capped by any definite preferred or maximum size in the destination axis."
    if (auto definiteInlineMaximumSize = inlineAxisContainerSizes.definiteMaximumSize)
        transferredMinimumSize = std::min(transferredMinimumSize, *definiteInlineMaximumSize);
    return transferredMinimumSize;
}

// https://drafts.csswg.org/css-sizing-4/#aspect-ratio-size-transfers
// Only the block axis's maximum transfers, and only to the inline axis.
static std::optional<LayoutUnit> transferredInlineAxisMaximumSize(const AspectRatioConverter& aspectRatioConverter, const Layout::GridContainerAxisSizes& inlineAxisContainerSizes, const Layout::GridContainerAxisSizes& blockAxisContainerSizes)
{
    // "Then, any definite maximum size is converted and transferred from the origin to destination."
    if (inlineAxisContainerSizes.definiteMaximumSize || !blockAxisContainerSizes.definiteMaximumSize)
        return { };
    auto transferredMaximumSize = aspectRatioConverter.inlineSizeForBlockSize({ *blockAxisContainerSizes.definiteMaximumSize }).value;
    // "This transferred maximum is floored by any definite preferred or minimum size in the destination axis as
    // well as by the transferred minimum, if any."
    if (auto definiteInlineMinimumSize = inlineAxisContainerSizes.definiteMinimumSize)
        transferredMaximumSize = std::max(transferredMaximumSize, *definiteInlineMinimumSize);
    return transferredMaximumSize;
}

std::pair<Layout::GridContainerAxisSizes, Layout::GridContainerAxisSizes> gridContainerSizes(const RenderGrid& gridContainerRenderer, IsComputingIntrinsicSize isComputingIntrinsicSize)
{
    auto inlineAxisMinMaxSizes = inlineAxisDefiniteMinMaxSizes(gridContainerRenderer, isComputingIntrinsicSize);

    // The grid's used content-box inline size is definite outside of intrinsic sizing.
    std::optional<LayoutUnit> definiteInlineSize;
    if (isComputingIntrinsicSize == IsComputingIntrinsicSize::No) {
        if (auto overridingWidth = gridContainerRenderer.overridingBorderBoxLogicalWidth())
            definiteInlineSize = gridContainerRenderer.contentBoxLogicalWidth(*overridingWidth);
        else
            definiteInlineSize = gridContainerRenderer.contentBoxLogicalWidth();
    }
    Layout::GridContainerAxisSizes inlineAxisContainerSizes { definiteInlineSize, inlineAxisMinMaxSizes.minimum, inlineAxisMinMaxSizes.maximum };

    auto blockAxisContainerSizes = [&] {
        if (gridContainerRenderer.isOutOfFlowPositioned())
            return outOfFlowBlockAxisContainerSizes(gridContainerRenderer, isComputingIntrinsicSize);
        auto blockAxisMinMaxSizes = blockAxisDefiniteMinMaxSizes(gridContainerRenderer);
        return Layout::GridContainerAxisSizes { gridContainerRenderer.availableLogicalHeightForContentBox(), blockAxisMinMaxSizes.minimum, blockAxisMinMaxSizes.maximum };
    }();

    if (hasPreferredAspectRatio(gridContainerRenderer)) {
        auto aspectRatioConverter = AspectRatioConverter::create(gridContainerRenderer);
        if (auto transferredMinimumSize = transferredInlineAxisMinimumSize(aspectRatioConverter, inlineAxisContainerSizes, blockAxisContainerSizes))
            inlineAxisContainerSizes.definiteMinimumSize = transferredMinimumSize;
        if (auto transferredMaximumSize = transferredInlineAxisMaximumSize(aspectRatioConverter, inlineAxisContainerSizes, blockAxisContainerSizes))
            inlineAxisContainerSizes.definiteMaximumSize = transferredMaximumSize;
    }
    return { inlineAxisContainerSizes, blockAxisContainerSizes };
}

} // namespace LayoutIntegration
} // namespace WebCore
