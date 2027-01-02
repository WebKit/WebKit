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
#include "LayoutIntegrationBlockCoverage.h"

#include "BlockFormattingUtils.h"
#include "HTMLButtonElement.h"
#include "HTMLInputElement.h"
#include "HTMLLegendElement.h"
#include "HTMLSelectElement.h"
#include "HTMLTextAreaElement.h"
#include "LocalFrameViewInlines.h"
#include "LocalFrameViewLayoutContext.h"
#include "RenderBlockFlow.h"
#include "RenderElementStyleInlines.h"
#include "RenderLayoutState.h"
#include "RenderObjectDocument.h"
#include "RenderObjectInlines.h"
#include "RenderView.h"
#include "StyleComputedStyle+GettersInlines.h"

namespace WebCore {
namespace LayoutIntegration {

enum class BlockAvoidanceReason : uint8_t {
    BlockFormattingContextIntegrationDisabled,
    NotABlockFormattingContextRoot,
    RootHasUnsupportedRenderer,
    RootIsFlexOrGridItem,
    RootHasInlineContent,
    RootHasUnsupportedWritingMode,
    RootIsPaginated,
    RootIsInLineClampContext,
    RootIsInTextBoxTrimContext,
    RootHasUnsupportedStyle,
    ContentHasFloat,
    ContentHasOutOfFlowBox,
    ContentHasUnsupportedRenderer,
    ContentHasFormattingContextRoot,
    ContentHasLayer,
    ContentHasInlineContent,
    ContentHasUnsupportedSize,
    ContentHasUnsupportedStyle
};

static std::optional<BlockAvoidanceReason> rootAvoidanceReason(const RenderBlockFlow& root)
{
    if (!root.pageSettings().blockFormattingContextIntegrationEnabled)
        return BlockAvoidanceReason::BlockFormattingContextIntegrationDisabled;
    if (!root.createsNewFormattingContext())
        return BlockAvoidanceReason::NotABlockFormattingContextRoot;
    // Not the view, list items, table cells and captions, multi-column flows, fieldsets or form controls, which lay out their content their own
    // way, nor marquees, whose children fit their content (RenderBox::sizesLogicalWidthToFitContent).
    if (root.type() != RenderObject::Type::BlockFlow || root.isFieldset() || root.isHTMLMarquee())
        return BlockAvoidanceReason::RootHasUnsupportedRenderer;
    if (root.isFlexItemIncludingDeprecated() || root.isGridItem())
        return BlockAvoidanceReason::RootIsFlexOrGridItem;
    if (root.childrenInline())
        return BlockAvoidanceReason::RootHasInlineContent;
    if (!root.writingMode().isHorizontal())
        return BlockAvoidanceReason::RootHasUnsupportedWritingMode;
    CheckedRef layoutContext = root.view().frameView().layoutContext();
    if (auto* layoutState = layoutContext->layoutState()) {
        if (layoutState->isPaginated())
            return BlockAvoidanceReason::RootIsPaginated;
        if (layoutState->lineClamp() || layoutState->legacyLineClamp())
            return BlockAvoidanceReason::RootIsInLineClampContext;
    }
    if (root.enclosingFragmentedFlow())
        return BlockAvoidanceReason::RootIsPaginated;
    CheckedRef style = root.style();
    if (layoutContext->textBoxTrim() || style->textBoxTrim() != TextBoxTrim::None)
        return BlockAvoidanceReason::RootIsInTextBoxTrimContext;
    if (style->specifiesColumns() || root.multiColumnFlow() || !style->alignContent().isNormal() || !style->marginTrim().isNone())
        return BlockAvoidanceReason::RootHasUnsupportedStyle;
    return { };
}

// "If either number in the <ratio> is 0 or infinite, it represents a degenerate ratio" (css-values-4 §5.7), which makes the logical aspect ratio zero, infinite or NaN.
static bool isDegenerateRatio(double ratio)
{
    return !std::isfinite(ratio) || ratio <= 0;
}

// A preferred aspect ratio that may give the auto inline size from the block size makes the automatic minimum inline size the min-content size (css-sizing-4 §4.3).
static bool mayHaveAspectRatioAutomaticMinimumInlineSize(const RenderBox& box)
{
    CheckedRef style = box.style();
    auto& blockSize = style->logicalHeight();
    return style->aspectRatio().hasRatio() && style->logicalWidth().isAuto() && style->logicalMinWidth().isAuto() && !blockSize.isAuto() && !blockSize.isIntrinsic();
}

// The box's intrinsic inline sizes are needed when it, or a box around it in the content of the root, uses intrinsic sizing for its inline size or may need them for its automatic minimum inline size.
static bool needsIntrinsicInlineSizes(const RenderBlockFlow& root, const RenderElement& box)
{
    for (CheckedPtr<const RenderElement> ancestor = &box; ancestor && ancestor != &root; ancestor = ancestor->parent()) {
        CheckedPtr ancestorBox = dynamicDowncast<RenderBox>(*ancestor);
        if (!ancestorBox)
            continue;
        CheckedRef containingBlockStyle = ancestorBox->parent()->style();
        if (Layout::BlockFormattingUtils::inlineSizeUsesIntrinsicSizing(*ancestorBox, containingBlockStyle.get()) || mayHaveAspectRatioAutomaticMinimumInlineSize(*ancestorBox))
            return true;
    }
    return false;
}

static std::optional<BlockAvoidanceReason> contentAvoidanceReason(const RenderBlockFlow& root, const RenderElement& renderer)
{
    if (renderer.isFloating())
        return BlockAvoidanceReason::ContentHasFloat;
    if (renderer.isOutOfFlowPositioned())
        return BlockAvoidanceReason::ContentHasOutOfFlowBox;
    CheckedPtr blockContainer = dynamicDowncast<RenderBlockFlow>(renderer);
    if (!blockContainer || blockContainer->type() != RenderObject::Type::BlockFlow)
        return BlockAvoidanceReason::ContentHasUnsupportedRenderer;
    // Form controls and legends treat an auto inline size as fit-content (RenderBox::sizesLogicalWidthToFitContent).
    if (isAnyOf<HTMLButtonElement, HTMLInputElement, HTMLLegendElement, HTMLSelectElement, HTMLTextAreaElement>(blockContainer->element()))
        return BlockAvoidanceReason::ContentHasUnsupportedRenderer;
    if (blockContainer->createsNewFormattingContext())
        return BlockAvoidanceReason::ContentHasFormattingContextRoot;
    if (blockContainer->hasLayer())
        return BlockAvoidanceReason::ContentHasLayer;
    if (blockContainer->childrenInline() && blockContainer->firstChild())
        return BlockAvoidanceReason::ContentHasInlineContent;

    CheckedRef style = blockContainer->style();
    auto isLegacyIntrinsicKeyword = [](const auto& size) {
        return size.isIntrinsicKeyword() || size.isMinIntrinsic();
    };
    auto isLegacySizingKeyword = [&](const auto& size) {
        return size.isFillAvailable() || isLegacyIntrinsicKeyword(size);
    };
    // Lengths, percentages, calc(), min-content, max-content, fit-content, stretch, calc-size(), stretch(), fit-content() and the legacy -webkit-fill-available, intrinsic and min-intrinsic keywords, but none of the legacy keywords as the basis of a calc-size().
    auto isSupportedSize = [&](const auto& size) {
        return (size.isSpecified() || size.isIntrinsic() || size.isStretch() || size.isCalcSize() || isLegacyIntrinsicKeyword(size)) && !(size.isCalcSize() && isLegacySizingKeyword(size));
    };
    auto isAuto = [](const auto& size) {
        return size.isAuto() && !size.isCalcSize();
    };
    // With a preferred aspect ratio, calc-size(), stretch() and fit-content() min and max sizes, the legacy -webkit-fill-available, intrinsic and min-intrinsic keywords, and a calc-size() block size with a percentage basis, stay with render tree layout.
    auto hasSupportedAspectRatio = [&] {
        if (!style->aspectRatio().hasRatio())
            return true;
        auto ratio = style->logicalAspectRatio();
        auto& blockSize = style->logicalHeight();
        auto& minimumBlockSize = style->logicalMinHeight();
        auto& maximumBlockSize = style->logicalMaxHeight();
        auto isFunctionalNotation = [](const auto& size) {
            return size.isCalcSize() || size.isStretchFunction() || size.isFitContentFunction();
        };
        if (isDegenerateRatio(ratio) || isFunctionalNotation(style->logicalMinWidth()) || isFunctionalNotation(style->logicalMaxWidth()) || isFunctionalNotation(minimumBlockSize) || isFunctionalNotation(maximumBlockSize))
            return false;
        if (isLegacySizingKeyword(style->logicalWidth()) || isLegacySizingKeyword(style->logicalMinWidth()) || isLegacySizingKeyword(style->logicalMaxWidth()) || isLegacySizingKeyword(blockSize) || isLegacySizingKeyword(minimumBlockSize) || isLegacySizingKeyword(maximumBlockSize))
            return false;
        if (blockSize.isCalcSize() && blockSize.calcSize().basisHasPercentage())
            return false;
        // The min-content, max-content and fit-content min and max block sizes are the size the ratio gives, where it gives the block size, which it does for auto, sizing keywords and a calc-size() of them.
        auto blockSizeMayBeDefinite = !(blockSize.isAuto() || blockSize.isIntrinsic());
        if (blockSizeMayBeDefinite && (minimumBlockSize.isIntrinsic() || maximumBlockSize.isIntrinsic()))
            return false;
        // The contributions only take the ratio through fixed block sizes, min and max ones included, not through a stretch(), which sizes the margin box.
        CheckedRef parent = *blockContainer->parent();
        if (!needsIntrinsicInlineSizes(root, parent.get()))
            return true;
        auto dependsOnContainingBlock = [](const auto& size) {
            return size.isPercentOrCalculated() || size.isStretch();
        };
        if (blockSizeMayBeDefinite && (!blockSize.isFixed() || blockSize.isStretchFunction()))
            return false;
        // Nor a calc-size() inline size, which takes the min and max block sizes transferred through the ratio after its calculation.
        if (style->logicalWidth().isCalcSize() && !(minimumBlockSize.isAuto() && maximumBlockSize.isNone()))
            return false;
        return !dependsOnContainingBlock(minimumBlockSize) && !dependsOnContainingBlock(maximumBlockSize);
    };
    // The render tree applies min-content, max-content, fit-content and the legacy intrinsic and min-intrinsic min and max block sizes to the percentage basis a stretch block size gives, with the block size laid out so far as the content block size (RenderBlock::availableLogicalHeightForPercentageComputation).
    auto hasSupportedStretchBlockSize = [&] {
        auto isSizingKeyword = [&](const auto& size) {
            return size.isIntrinsic() || isLegacyIntrinsicKeyword(size);
        };
        return !style->logicalHeight().isStretch() || !(isSizingKeyword(style->logicalMinHeight()) || isSizingKeyword(style->logicalMaxHeight()));
    };
    // A -webkit-fill-available block size resolves against the block sizes of the boxes around it, where an auto block size passes on the one available to it. Render tree layout takes it past a calc-size() without applying it, and clamps it by the percentage min and max block sizes of a percentage block size as if that resolved to it (RenderBox::constrainContentBoxLogicalHeightByMinMax).
    auto hasSupportedFillAvailableBlockSize = [&] {
        auto hasUnsupportedBlockSize = [](const Style::ComputedStyle& style) {
            auto& blockSize = style.logicalHeight();
            auto& minimumBlockSize = style.logicalMinHeight();
            auto& maximumBlockSize = style.logicalMaxHeight();
            if (blockSize.isCalcSize() || minimumBlockSize.isCalcSize() || maximumBlockSize.isCalcSize())
                return true;
            return blockSize.isPercentOrCalculated() && (minimumBlockSize.isPercentOrCalculated() || maximumBlockSize.isPercentOrCalculated());
        };
        if (!style->logicalHeight().isFillAvailable() && !style->logicalMinHeight().isFillAvailable() && !style->logicalMaxHeight().isFillAvailable())
            return true;
        for (CheckedPtr<const RenderElement> ancestor = blockContainer->parent(); ancestor && ancestor != &root; ancestor = ancestor->parent()) {
            CheckedRef ancestorStyle = ancestor->style();
            if (hasUnsupportedBlockSize(ancestorStyle.get()))
                return false;
        }
        return true;
    };
    if ((!isAuto(style->logicalWidth()) && !isSupportedSize(style->logicalWidth()))
        || (!isAuto(style->logicalMinWidth()) && !isSupportedSize(style->logicalMinWidth()))
        || (!style->logicalMaxWidth().isNone() && !isSupportedSize(style->logicalMaxWidth()))
        || (!isAuto(style->logicalHeight()) && !isSupportedSize(style->logicalHeight()))
        || (!isAuto(style->logicalMinHeight()) && !isSupportedSize(style->logicalMinHeight()))
        || (!style->logicalMaxHeight().isNone() && !isSupportedSize(style->logicalMaxHeight()))
        || !hasSupportedAspectRatio() || !hasSupportedStretchBlockSize() || !hasSupportedFillAvailableBlockSize())
        return BlockAvoidanceReason::ContentHasUnsupportedSize;
    if (style->clear() != Clear::None || !style->marginTrim().isNone())
        return BlockAvoidanceReason::ContentHasUnsupportedStyle;
    return { };
}

static std::optional<BlockAvoidanceReason> blockLayoutAvoidanceReason(const RenderBlockFlow& root)
{
    if (auto reason = rootAvoidanceReason(root))
        return reason;
    for (CheckedPtr descendant = root.firstChild(); descendant; descendant = descendant->nextInPreOrder(&root)) {
        CheckedPtr renderer = dynamicDowncast<RenderElement>(*descendant);
        if (!renderer)
            continue;
        if (auto reason = contentAvoidanceReason(root, *renderer))
            return reason;
    }
    return { };
}

bool canUseForBlockLayout(const RenderBlockFlow& root)
{
    return !blockLayoutAvoidanceReason(root);
}

} // namespace LayoutIntegration
} // namespace WebCore
