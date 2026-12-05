/*
 * Copyright (C) 2023-2025 Apple Inc. All rights reserved.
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
#include "LayoutIntegrationBoxGeometryUpdater.h"

#include "BaselineAlignment.h"
#include "FontCascadeInlines.h"
#include "FormattingConstraints.h"
#include "InlineWalker.h"
#include "LayoutIntegrationLineLayout.h"
#include "LegacyRenderSVGRoot.h"
#if ENABLE(MULTI_REPRESENTATION_HEIC)
#include "MultiRepresentationHEICMetrics.h"
#endif
#include "RenderAttachment.h"
#include "RenderBlockFlowInlines.h"
#include "RenderBoxInlines.h"
#include "RenderButton.h"
#include "RenderDeprecatedFlexibleBox.h"
#include "RenderElementInlines.h"
#include "RenderElementStyleInlines.h"
#include "RenderEmbeddedObject.h"
#include "RenderFileUploadControl.h"
#include "RenderFlexibleBox.h"
#include "RenderFrameSet.h"
#include "RenderGrid.h"
#include "RenderHTMLCanvas.h"
#include "RenderIFrame.h"
#include "RenderImage.h"
#include "RenderLayer.h"
#include "RenderLayerScrollableArea.h"
#include "RenderLayoutState.h"
#include "RenderLineBreak.h"
#include "RenderMathMLBlock.h"
#include "RenderMenuList.h"
#include "RenderModel.h"
#include "RenderObjectInlines.h"
#include "RenderSVGRoot.h"
#include "RenderSlider.h"
#include "RenderTable.h"
#include "RenderTableCell.h"
#include "RenderTableInlines.h"
#include "RenderTextControlMultiLine.h"
#include "RenderTextControlSingleLine.h"
#include "RenderTheme.h"
#include "RenderViewTransitionCapture.h"
#include "StylePrimitiveNumericTypes+EvaluationMinimum.h"

namespace WebCore::LayoutIntegration {

static inline void adjustBorderForTable(const RenderBoxModelObject& renderer, RectEdges<LayoutUnit>& borderWidths)
{
    if (auto* table = dynamicDowncast<RenderTable>(renderer); table && table->collapseBorders()) {
        borderWidths = table->borderWidths();
        return;
    }

    if (auto* tableCell = dynamicDowncast<RenderTableCell>(renderer); tableCell && tableCell->table()->collapseBorders())
        borderWidths = tableCell->borderWidths();
}

NODELETE static inline LayoutUnit intrinsicBorder(const RenderBoxModelObject& renderer)
{
    if (auto* block = dynamicDowncast<RenderBlock>(renderer); block && renderer.isFieldset())
        return block->intrinsicBorderForFieldset();
    return { };
}

NODELETE static inline Layout::BoxGeometry::VerticalEdges intrinsicPaddingForTableCell(const RenderBox& renderer)
{
    if (auto* tableCell = dynamicDowncast<RenderTableCell>(renderer))
        return { tableCell->intrinsicPaddingBefore(), tableCell->intrinsicPaddingAfter() };
    return { };
}

BoxGeometryUpdater::BoxGeometryUpdater(Layout::LayoutState& layoutState, const Layout::ElementBox& rootLayoutBox)
    : m_layoutState(layoutState)
    , m_rootLayoutBox(rootLayoutBox)
{
}

void BoxGeometryUpdater::clear()
{
    m_rootLayoutBox = nullptr;
}

static inline LayoutUnit contentLogicalWidthForRenderer(const RenderBox& renderer, LayoutUnit logicalSpaceAroundContent)
{
    auto containerWritingMode = renderer.parent()->writingMode();
    auto contentBoxLogicalWidth = containerWritingMode.isHorizontal() ? renderer.contentBoxWidth() : renderer.contentBoxHeight();
    if (!renderer.isFieldset() || !renderer.writingMode().isOrthogonal(containerWritingMode))
        return contentBoxLogicalWidth;
    auto borderBoxLogicalWidth = containerWritingMode.isHorizontal() ? renderer.borderBoxWidth() : renderer.borderBoxHeight();
    return std::max(contentBoxLogicalWidth, borderBoxLogicalWidth - logicalSpaceAroundContent);
}

static inline LayoutUnit contentLogicalHeightForRenderer(const RenderBox& renderer, LayoutUnit logicalSpaceAroundContent)
{
    auto containerWritingMode = renderer.parent()->writingMode();
    auto contentBoxLogicalHeight = containerWritingMode.isHorizontal() ? renderer.contentBoxHeight() : renderer.contentBoxWidth();
    if (!renderer.isFieldset() || renderer.writingMode().isOrthogonal(containerWritingMode))
        return contentBoxLogicalHeight;
    auto borderBoxLogicalHeight = containerWritingMode.isHorizontal() ? renderer.borderBoxHeight() : renderer.borderBoxWidth();
    return std::max(contentBoxLogicalHeight, borderBoxLogicalHeight - logicalSpaceAroundContent);
}

Layout::BoxGeometry::HorizontalEdges BoxGeometryUpdater::horizontalLogicalMargin(const RenderBoxModelObject& renderer, std::optional<LayoutUnit> availableWidth, WritingMode writingMode)
{
    auto usedStyle = renderer.usedStyle();
    auto reference = availableWidth.value_or(0_lu);
    return { usedStyle.marginStart(writingMode, reference).valueOrZero(), usedStyle.marginEnd(writingMode, reference).valueOrZero() };
}

Layout::BoxGeometry::VerticalEdges BoxGeometryUpdater::verticalLogicalMargin(const RenderBoxModelObject& renderer, std::optional<LayoutUnit> availableWidth, WritingMode writingMode)
{
    // The block-axis pair is line-relative (line-over, line-under), matching logicalBorder/logicalPadding.
    auto usedStyle = renderer.usedStyle();
    auto reference = availableWidth.value_or(0_lu);
    if (writingMode.isHorizontal())
        return { usedStyle.marginTop(reference).valueOrZero(), usedStyle.marginBottom(reference).valueOrZero() };
    if (writingMode.isLineOverLeft())
        return { usedStyle.marginLeft(reference).valueOrZero(), usedStyle.marginRight(reference).valueOrZero() };
    return { usedStyle.marginRight(reference).valueOrZero(), usedStyle.marginLeft(reference).valueOrZero() };
}

// Floats are placed in the block flow direction, so their block-axis margins are flow-relative (block-start, block-end), unlike
// the line-relative ones of inline-level boxes.
static Layout::BoxGeometry::VerticalEdges blockAxisMarginForFloat(const RenderBox& floatBox, std::optional<LayoutUnit> availableWidth, WritingMode writingMode)
{
    auto usedStyle = floatBox.usedStyle();
    auto reference = availableWidth.value_or(0_lu);
    if (writingMode.isHorizontal()) {
        auto top = usedStyle.marginTop(reference).valueOrZero();
        auto bottom = usedStyle.marginBottom(reference).valueOrZero();
        return writingMode.isBlockTopToBottom() ? Layout::BoxGeometry::VerticalEdges { top, bottom } : Layout::BoxGeometry::VerticalEdges { bottom, top };
    }
    auto left = usedStyle.marginLeft(reference).valueOrZero();
    auto right = usedStyle.marginRight(reference).valueOrZero();
    return writingMode.isBlockLeftToRight() ? Layout::BoxGeometry::VerticalEdges { left, right } : Layout::BoxGeometry::VerticalEdges { right, left };
}

Layout::BoxGeometry::Edges BoxGeometryUpdater::logicalBorder(const RenderBoxModelObject& renderer, WritingMode writingMode, bool isIntrinsicWidthMode)
{
    auto borderWidths = renderer.usedStyle().borderWidths();

    if (!isIntrinsicWidthMode)
        adjustBorderForTable(renderer, borderWidths);

    if (writingMode.isHorizontal()) {
        auto borderInlineStart = writingMode.isInlineLeftToRight() ? borderWidths.left() : borderWidths.right();
        auto borderInlineEnd = writingMode.isInlineLeftToRight() ? borderWidths.right() : borderWidths.left();
        return { { borderInlineStart, borderInlineEnd }, { borderWidths.top(), borderWidths.bottom() } };
    }

    auto borderInlineStart = writingMode.isInlineTopToBottom() ? borderWidths.top() : borderWidths.bottom();
    auto borderInlineEnd = writingMode.isInlineTopToBottom() ? borderWidths.bottom() : borderWidths.top();
    auto borderLineOver = writingMode.isLineOverRight() ? borderWidths.right() : borderWidths.left();
    auto borderLineUnder = writingMode.isLineOverRight() ? borderWidths.left() : borderWidths.right();
    return { { borderInlineStart, borderInlineEnd }, { borderLineOver, borderLineUnder } };
}

Layout::BoxGeometry::Edges BoxGeometryUpdater::logicalPadding(const RenderBoxModelObject& renderer, std::optional<LayoutUnit> availableWidth, WritingMode writingMode)
{
    auto usedStyle = renderer.usedStyle();
    auto reference = availableWidth.value_or(0_lu);

    auto paddingLeft = usedStyle.paddingLeft(reference);
    auto paddingRight = usedStyle.paddingRight(reference);
    auto paddingTop = usedStyle.paddingTop(reference);
    auto paddingBottom = usedStyle.paddingBottom(reference);

    if (writingMode.isHorizontal()) {
        auto paddingInlineStart = writingMode.isInlineLeftToRight() ? paddingLeft : paddingRight;
        auto paddingInlineEnd = writingMode.isInlineLeftToRight() ? paddingRight : paddingLeft;
        return { { paddingInlineStart, paddingInlineEnd }, { paddingTop, paddingBottom } };
    }

    auto paddingInlineStart = writingMode.isInlineTopToBottom() ? paddingTop : paddingBottom;
    auto paddingInlineEnd = writingMode.isInlineTopToBottom() ? paddingBottom : paddingTop;
    auto paddingLineOver = writingMode.isLineOverRight() ? paddingRight : paddingLeft;
    auto paddingLineUnder = writingMode.isLineOverRight() ? paddingLeft : paddingRight;
    return { { paddingInlineStart, paddingInlineEnd }, { paddingLineOver, paddingLineUnder } };
}

static inline LayoutSize scrollbarLogicalSize(const RenderBox& renderer)
{
    // Scrollbars eat into the padding box area. They never stretch the border box but they may shrink the padding box.
    // In legacy render tree, RenderBox::contentWidth/contentHeight values are adjusted to accommodate the scrollbar width/height.
    // e.g. <div style="width: 10px; overflow: scroll;">content</div>, RenderBox::contentWidth() won't be returning the value of 10px but instead 0px (10px - 15px).
    auto horizontalSpaceReservedForScrollbar = std::max(0_lu, renderer.paddingBoxRectIncludingScrollbar().width() - renderer.paddingBoxWidth());
    auto verticalSpaceReservedForScrollbar = std::max(0_lu, renderer.paddingBoxRectIncludingScrollbar().height() - renderer.paddingBoxHeight());
    return { horizontalSpaceReservedForScrollbar, verticalSpaceReservedForScrollbar };
}

static LayoutUnit fontMetricsBasedBaseline(const RenderBox& renderBox)
{
    CheckedRef firstLineStyle = renderBox.firstLineStyle();
    auto& fontMetrics = firstLineStyle->metricsOfPrimaryFont();
    auto fontHeight = LayoutUnit { fontMetrics.ascent() } + LayoutUnit { fontMetrics.descent() };
    return LayoutUnit { fontMetrics.ascent() + (renderBox.lineHeight() - fontHeight) / 2 };
}

static bool usesLegacyScrollContainerBaseline(const RenderBlockFlow& blockFlow)
{
    // "However, for legacy reasons if its baseline-source is auto (the initial value) a block-level or inline-level block container
    // that is a block-axis scroll container always has a last baseline set, whose baselines all correspond to its block-end margin edge."
    // https://drafts.csswg.org/css-align-3/#baseline-export
    return blockFlow.style().baselineSource() == BaselineSource::Auto;
}

static bool shouldUseMarginBoxAsBaseline(const RenderBox& renderBox)
{
    if (is<RenderTable>(renderBox))
        return true;

    if (CheckedPtr blockFlow = dynamicDowncast<RenderBlockFlow>(renderBox)) {
        // The baseline of an 'inline-block' is the baseline of its last line box in the normal flow, unless it has either no in-flow line boxes or if its 'overflow'
        // property has a computed value other than 'visible'. see https://www.w3.org/TR/CSS22/visudet.html
        if (blockFlow->style().display() == Style::DisplayType::InlineFlowRoot && !blockFlow->style().isOverflowVisible() && usesLegacyScrollContainerBaseline(*blockFlow))
            return true;

        if (blockFlow->childrenInline() && !blockFlow->hasContentfulInlineOrBlockLine() && !blockFlow->hasLineIfEmpty())
            return true;

        // CSS2.1 states that the baseline of an inline block is the baseline of the last line box in
        // the normal flow. We make an exception for marquees, since their baselines are meaningless
        // (the content inside them moves). This matches WinIE as well, which just bottom-aligns them.
        // We also give up on finding a baseline if we have a vertical scrollbar, or if we are scrolled
        // vertically (e.g., an overflow:hidden block that has had scrollTop moved).
        CheckedPtr scrollableArea = blockFlow->layer() ? blockFlow->layer()->scrollableArea() : nullptr;
        if (scrollableArea) {
            if (scrollableArea->marquee())
                return true;

            if (!usesLegacyScrollContainerBaseline(*blockFlow))
                return false;

            if (blockFlow->containingBlock()->writingMode().isHorizontal())
                return scrollableArea->verticalScrollbar() || scrollableArea->scrollOffset().y();
            return scrollableArea->horizontalScrollbar() || scrollableArea->scrollOffset().x();
        }
    }
    return false;
}

// The geometry the baselines come from: that of the renderers, or, for the boxes the block formatting context laid out, the one it gave them,
// which their renderers get once all of its content is laid out.
class BaselineGeometry {
public:
    explicit BaselineGeometry(const BoxGeometryUpdater::LaidOutBoxGeometry* laidOutBoxGeometry = nullptr)
        : m_laidOutBoxGeometry(laidOutBoxGeometry)
    {
    }

    LayoutUnit logicalTop(const RenderBox& box) const
    {
        if (auto* geometry = laidOutGeometry(box))
            return Layout::BoxGeometry::borderBoxTop(*geometry);
        return box.logicalTop();
    }
    LayoutUnit logicalHeight(const RenderBox& box) const
    {
        if (auto* geometry = laidOutGeometry(box))
            return geometry->borderBoxHeight();
        return box.logicalHeight();
    }
    // On the line-over side, like the margins the inline formatting context places the box with (verticalLogicalMargin), which the block
    // formatting context gives it there too (BlockFormattingContext::layoutInlineBlock).
    LayoutUnit marginBefore(const RenderBox& box) const
    {
        if (auto* geometry = laidOutGeometry(box))
            return geometry->marginBefore();
        auto writingMode = box.writingMode();
        return writingMode.isHorizontal() ? box.marginTop() : writingMode.isLineOverLeft() ? box.marginLeft() : box.marginRight();
    }
    LayoutUnit marginBoxLogicalHeight(const RenderBox& box, WritingMode writingMode) const
    {
        if (auto* geometry = laidOutGeometry(box))
            return geometry->marginBoxHeight();
        return box.marginBoxLogicalHeight(writingMode);
    }
    // The border and padding on the line-over side, from where the font metrics put an empty line's baseline.
    LayoutUnit lineOverBorderAndPadding(const RenderBox& box, WritingMode writingMode) const
    {
        if (auto* geometry = laidOutGeometry(box))
            return geometry->borderBefore() + geometry->paddingBefore();
        return writingMode.isHorizontal() ? box.borderTop() + box.paddingTop() : box.borderRight() + box.paddingRight();
    }

    const Layout::BoxGeometry* laidOutGeometry(const RenderBox& box) const { return m_laidOutBoxGeometry ? (*m_laidOutBoxGeometry)(box) : nullptr; }

private:

    const BoxGeometryUpdater::LaidOutBoxGeometry* m_laidOutBoxGeometry { nullptr };
};

static std::optional<LayoutUnit> baselineForBox(const RenderBox&, const BaselineGeometry& = BaselineGeometry { });

static std::optional<LayoutUnit> lastInflowBoxBaseline(const RenderBlock& blockContainer, const BaselineGeometry& baselineGeometry = BaselineGeometry { })
{
    CheckedPtr lastInFlowChild = blockContainer.lastInFlowChildBox();
    for (CheckedPtr inflowBox = lastInFlowChild; inflowBox; inflowBox = inflowBox->previousInFlowSiblingBox()) {

        auto isBaselineCanididate = [&](auto& inflowChildBox) {
            if (inflowChildBox.isWritingModeRoot() || inflowChildBox.shouldApplyLayoutContainment() || is<RenderTable>(inflowChildBox))
                return false;

            if (CheckedPtr scrollableArea = inflowChildBox.layer() ? inflowChildBox.layer()->scrollableArea() : nullptr) {
                if (scrollableArea->marquee())
                    return false;

                auto isScrollable = blockContainer.writingMode().isHorizontal() ? (scrollableArea->verticalScrollbar() || scrollableArea->scrollOffset().y()) : (scrollableArea->horizontalScrollbar() || scrollableArea->scrollOffset().x());
                return !isScrollable;
            }
            if (CheckedPtr blockFlow = dynamicDowncast<RenderBlockFlow>(inflowChildBox)) {
                auto hasValidBaseline = !blockFlow->childrenInline() || blockFlow->hasContentfulInlineOrBlockLine() || blockFlow->hasLineIfEmpty();
                return hasValidBaseline;
            }
            return true;
        };

        if (!isBaselineCanididate(*inflowBox)) {
            // We need to find a better candidate for baseline.
            continue;
        }

        if (isAnyOf<RenderFlexibleBox, RenderGrid, RenderBlockFlow, RenderTextControlInnerContainer, RenderMenuList>(*inflowBox)) {
            if (auto baseline = baselineForBox(*inflowBox, baselineGeometry)) {
                auto baselineValue = baselineGeometry.logicalTop(*inflowBox) + *baseline;
                return baselineValue;
            }
            continue;
        }
    }

    if (!lastInFlowChild && blockContainer.hasLineIfEmpty()) {
        auto baselineValue = fontMetricsBasedBaseline(blockContainer) + baselineGeometry.lineOverBorderAndPadding(blockContainer, blockContainer.containingBlock()->writingMode());
        return baselineValue;
    }

    return { };
}

static std::optional<LayoutUnit> baselineForBox(const RenderBox& renderBox, const BaselineGeometry& baselineGeometry)
{
    auto writingMode = renderBox.containingBlock()->writingMode();
    if (renderBox.shouldApplyLayoutContainment())
        return { };

    if (writingMode.computedWritingMode() != renderBox.writingMode().computedWritingMode())
        return { };

    bool noBoxBaseline = isAnyOf<
        RenderIFrame,
        RenderEmbeddedObject,
        LegacyRenderSVGRoot,
        RenderHTMLCanvas,
        RenderViewTransitionCapture,
        RenderTextControlMultiLine,
#if ENABLE(MODEL_ELEMENT)
        RenderModel,
#endif
        RenderSVGRoot
    >(renderBox);

    if (noBoxBaseline)
        return { };

    auto borderBoxBottom = renderBox.borderBoxHeight();
    auto marginBoxBottom = baselineGeometry.marginBoxLogicalHeight(renderBox, writingMode) - baselineGeometry.marginBefore(renderBox);

    if (auto* renderImage = dynamicDowncast<RenderImage>(renderBox)) {
        UNUSED_VARIABLE(renderImage);
#if ENABLE(MULTI_REPRESENTATION_HEIC)
        if (renderImage->isMultiRepresentationHEIC())
            return marginBoxBottom - LayoutUnit::fromFloatRound(protect(renderImage->style().fontCascade().primaryFont())->metricsForMultiRepresentationHEIC().descent);
#endif
        return { };
    }

#if ENABLE(ATTACHMENT_ELEMENT)
    if (CheckedPtr rendererAttachment = dynamicDowncast<RenderAttachment>(renderBox)) {
        // Subtract margin top to preserve legacy behavior.
        auto marginBefore = renderBox.writingMode().isHorizontal() ? renderBox.marginTop() : renderBox.marginRight();
        if (auto* baselineElement = rendererAttachment->attachmentElement().wideLayoutImageElement()) {
            if (auto* baselineElementRenderBox = baselineElement->renderBox()) {
                // This is the bottom of the image assuming it is vertically centered.
                return (borderBoxBottom + baselineElementRenderBox->borderBoxHeight()) / 2 - marginBefore;
            }
            // Fallback to the bottom of the attachment if there is no image.
            return borderBoxBottom - marginBefore;
        }
        return rendererAttachment->theme().attachmentBaseline(*rendererAttachment) - marginBefore;
    }
#endif

    if (is<RenderButton>(renderBox)) {
        // We cannot rely on RenderFlexibleBox::baselinePosition() because of flexboxes have some special behavior
        // regarding baselines that shouldn't apply to buttons.
        return renderBox.lastLineBaseline();
    }

    if (CheckedPtr textControl = dynamicDowncast<RenderTextControlSingleLine>(renderBox)) {
        if (CheckedPtr innerTextRenderer = textControl->innerTextRenderer()) {
            auto baseline = LayoutUnit { };
            if (innerTextRenderer->inlineLayout()) {
                auto marginBoxLogicalHeight = baselineGeometry.marginBoxLogicalHeight(*innerTextRenderer, writingMode);
                auto lastLineBaseline = protect(innerTextRenderer->inlineLayout())->lastLineBaseline().value_or(0_lu);
                baseline = std::min(marginBoxLogicalHeight, lastLineBaseline);
            } else
                baseline = fontMetricsBasedBaseline(*innerTextRenderer);
            baseline = baselineGeometry.logicalTop(*innerTextRenderer) + baseline;
            for (CheckedPtr ancestor = innerTextRenderer->containingBlock(); ancestor && ancestor != textControl; ancestor = ancestor->containingBlock())
                baseline = baselineGeometry.logicalTop(*ancestor) + baseline;
            return baseline;
        }
        // input::-webkit-textfield-decoration-container { display: none }
        return { };
    }

    if (CheckedPtr fileUpload = dynamicDowncast<RenderFileUploadControl>(renderBox)) {
        if (CheckedPtr inlineLayout = fileUpload->inlineLayout())
            return std::min(marginBoxBottom, inlineLayout->lastLineBaseline().value_or(0_lu));
        return { };
    }

    if (is<RenderSlider>(renderBox))
        return borderBoxBottom;

#if ENABLE(MATHML)
    if (is<RenderMathMLBlock>(renderBox))
        return renderBox.firstLineBaseline();
#endif

    if (is<RenderTable>(renderBox))
        return renderBox.firstLineBaseline();

    if (isAnyOf<RenderMenuList, RenderTextControlInnerContainer>(renderBox)) {
        // Both menu list and inner container are types of flex box but they behave slightly differently so always check them before checking for flex.
        return lastInflowBoxBaseline(downcast<RenderBlock>(renderBox), baselineGeometry);
    }

    if (isAnyOf<RenderFlexibleBox, RenderGrid>(renderBox))
        return renderBox.firstLineBaseline();

    if (renderBox.isFieldset()) {
        // Note that <fieldset> may simply be a flex/grid box (a non-RenderBlockFlow RenderBlock) and already handled above.
        if (CheckedPtr blockFlow = dynamicDowncast<RenderBlockFlow>(renderBox)) {
            // <fieldset> with no legend.
            if (CheckedPtr inlineLayout = blockFlow->inlineLayout())
                return inlineLayout->lastLineBaseline().value_or(0_lu);
            return lastInflowBoxBaseline(*blockFlow, baselineGeometry);
        }
        return { };
    }

    if (renderBox.element() && renderBox.element()->isFormControlElement()) {
        // For "leaf" theme objects like checkbox, let the theme decide what the baseline position is.
        if (renderBox.style().hasUsedAppearance() && !renderBox.theme().isControlContainer(renderBox.style().usedAppearance()))
            return renderBox.theme().baselinePosition(renderBox, baselineGeometry.logicalHeight(renderBox));

        // Non-RenderTextControlSingleLine input type like input type color, where the block formatting context put the container.
        if (CheckedPtr container = dynamicDowncast<RenderBox>(renderBox.firstInFlowChild())) {
            if (auto baseline = container->firstLineBaseline())
                return baselineGeometry.logicalTop(*container) + *baseline;
        }
        // e.g. leaf theme objects with no appearance (none) and empty content (e.g. before pseudo and content: "").
        return { };
    }

    if (RefPtr element = renderBox.element(); element && element->shadowHost() && element->shadowHost()->isFormControlElement()) {
        // Inside RenderTextControl's shadow DOM (e.g. strong-password text)
        auto lastBaseline = std::optional<LayoutUnit> { };
        if (CheckedPtr blockFlow = dynamicDowncast<RenderBlockFlow>(renderBox)) {
            if (CheckedPtr inlineLayout = blockFlow->inlineLayout())
                lastBaseline = inlineLayout->lastLineBaseline().value_or(0_lu);
        }
        if (!lastBaseline)
            lastBaseline = fontMetricsBasedBaseline(renderBox) + (writingMode.isHorizontal() ? renderBox.borderTop() + renderBox.paddingTop() : renderBox.borderRight() + renderBox.paddingRight());
        return std::min(marginBoxBottom, *lastBaseline);
    }

    if (CheckedPtr deprecatedFlexBox = dynamicDowncast<RenderDeprecatedFlexibleBox>(renderBox)) {
        // Historically, we did this check for all baselines. But we can't
        // remove this code from deprecated flexbox, because it effectively
        // breaks -webkit-line-clamp, which is used in the wild -- we would
        // calculate the baseline as if -webkit-line-clamp wasn't used.
        // For simplicity, we use this for all uses of deprecated flexbox.
        auto bottomOfContent = deprecatedFlexBox->borderBefore() + deprecatedFlexBox->paddingBefore() + deprecatedFlexBox->contentBoxLogicalHeight();
        auto baseline = lastInflowBoxBaseline(*deprecatedFlexBox, baselineGeometry);
        if (baseline && *baseline <= bottomOfContent)
            return *baseline;
        return { };
    }

    if (CheckedPtr blockFlow = dynamicDowncast<RenderBlockFlow>(renderBox)) {
        if (shouldUseMarginBoxAsBaseline(*blockFlow) || (blockFlow->style().overflowY() != Overflow::Visible && usesLegacyScrollContainerBaseline(*blockFlow)))
            return marginBoxBottom;

        auto baseline = [&] -> std::optional<LayoutUnit> {
            // Note that here we only take the left and bottom into consideration. Our caller takes the right and top into consideration.
            if (!blockFlow->childrenInline())
                return lastInflowBoxBaseline(*blockFlow, baselineGeometry);

            if (!blockFlow->hasContentfulInlineOrBlockLine()) {
                ASSERT(blockFlow->hasLineIfEmpty());
                return fontMetricsBasedBaseline(*blockFlow) + baselineGeometry.lineOverBorderAndPadding(*blockFlow, writingMode);
            }

            if (CheckedPtr inlineLayout = blockFlow->inlineLayout()) {
                // A block-level box on the last line the block formatting context laid out is where it put it, which its renderer is not yet.
                return inlineLayout->lastLineBaseline([&](const RenderBox& blockLevelBox) -> std::optional<LayoutUnit> {
                    auto* geometry = baselineGeometry.laidOutGeometry(blockLevelBox);
                    if (!geometry)
                        return { };
                    // CSS Align §9.1: for legacy reasons a block container that is a block-axis scroll container has its last baseline at its block-end margin edge.
                    auto isBlockAxisScrollContainer = is<RenderBlockFlow>(blockLevelBox) && !blockLevelBox.isWritingModeRoot() && (blockLevelBox.isHorizontalWritingMode() ? blockLevelBox.isScrollContainerY() : blockLevelBox.isScrollContainerX());
                    if (isBlockAxisScrollContainer)
                        return Layout::BoxGeometry::borderBoxTop(*geometry) + geometry->borderBoxHeight() + geometry->marginAfter();
                    if (auto baseline = blockLevelBox.lastLineBaseline())
                        return Layout::BoxGeometry::borderBoxTop(*geometry) + *baseline;
                    return { };
                });
            }

            ASSERT_NOT_REACHED();
            return marginBoxBottom;
        }();
        // "Additionally, if the position of a scroll container’s first/last baseline is outside its border edge, that baseline’s position is clamped to the border edge."
        // https://drafts.csswg.org/css-align-3/#baseline-export
        if (baseline && (blockFlow->isScrollContainerX() || blockFlow->isScrollContainerY()))
            baseline = std::clamp(*baseline, LayoutUnit { }, baselineGeometry.logicalHeight(*blockFlow));
        return baseline;
    }

    ASSERT_NOT_REACHED();
    return { };
}

static inline void setIntegrationBaseline(const RenderBox& renderBox, Layout::BoxGeometry& boxGeometry, const BaselineGeometry& baselineGeometry = BaselineGeometry { })
{
    boxGeometry.setBaseline({ });
    if (renderBox.isFloatingOrOutOfFlowPositioned())
        return;

    auto hasNonSyntheticBaseline = [&] {
        if (is<RenderReplaced>(renderBox) && renderBox.style().display() == Style::DisplayType::InlineFlow)
            return true;

        // These are special RenderBlock renderers that override the default baseline position behavior of the inline block box.

        bool overrideDefaultBaselineBehavior = isAnyOf<
            RenderSlider,
            RenderTextControlMultiLine,
            RenderTable,
            RenderGrid,
            RenderFlexibleBox,
            RenderDeprecatedFlexibleBox,
#if ENABLE(ATTACHMENT_ELEMENT)
            RenderAttachment,
#endif
#if ENABLE(MATHML)
            RenderMathMLBlock,
#endif
            RenderButton
        >(renderBox);

        if (overrideDefaultBaselineBehavior)
            return true;

        auto* blockFlow = dynamicDowncast<RenderBlockFlow>(renderBox);
        if (!blockFlow)
            return false;
        auto hasAppearance = blockFlow->style().hasUsedAppearance() && !blockFlow->theme().isControlContainer(blockFlow->style().usedAppearance());
        return hasAppearance || !blockFlow->childrenInline() || blockFlow->hasContentfulInlineOrBlockLine() || blockFlow->hasLineIfEmpty();
    };

    if (!hasNonSyntheticBaseline())
        return;

    auto rootWritingMode = renderBox.containingBlock()->writingMode();
    auto marginBefore = baselineGeometry.marginBefore(renderBox);

    if (auto baseline = baselineForBox(renderBox, baselineGeometry)) {
        *baseline = rootWritingMode.isLineInverted() ? baselineGeometry.logicalHeight(renderBox) - *baseline : *baseline;
        boxGeometry.setBaseline(marginBefore + *baseline);
        return;
    }

    if (is<RenderButton>(renderBox)) {
        auto contentBoxBottom = rootWritingMode.isHorizontal() ? renderBox.borderTop() + renderBox.paddingTop() + renderBox.contentBoxHeight() : renderBox.borderRight() + renderBox.paddingRight() + renderBox.contentBoxWidth();
        boxGeometry.setBaseline(marginBefore + contentBoxBottom);
        return;
    }

    auto marginBoxLogicalHeight = baselineGeometry.marginBoxLogicalHeight(renderBox, rootWritingMode);
    if (renderBox.isFieldset()) {
        boxGeometry.setSynthesizedBaseline(marginBoxLogicalHeight);
        return;
    }

    auto isWritingModeRoot = rootWritingMode.computedWritingMode() != renderBox.writingMode().computedWritingMode();
    auto baseline = rootWritingMode.prefersCentralBaseline() && !isWritingModeRoot ? AlignmentBaseline::Central : AlignmentBaseline::Alphabetic;
    boxGeometry.setSynthesizedBaseline(BaselineAlignment::synthesizedBaselineOffsetFromLineOverEdge(baseline, marginBoxLogicalHeight));
}

void BoxGeometryUpdater::updateLayoutBoxDimensions(const RenderBox& renderBox, std::optional<LayoutUnit> availableWidth, std::optional<Layout::IntrinsicWidthMode> intrinsicWidthMode)
{
    CheckedRef layoutBox = const_cast<Layout::ElementBox&>(renderBox.layoutBox());
    CheckedRef layoutState = this->layoutState();
    auto& boxGeometry = layoutState->ensureGeometryForBox(layoutBox);
    auto writingMode = renderBox.parent()->writingMode();

    auto inlineMargin = horizontalLogicalMargin(renderBox, availableWidth, writingMode);
    auto border = logicalBorder(renderBox, writingMode, intrinsicWidthMode.has_value());
    auto padding = logicalPadding(renderBox, availableWidth, writingMode);
    if (!intrinsicWidthMode)
        padding.vertical += intrinsicPaddingForTableCell(renderBox);

    auto scrollbarSize = scrollbarLogicalSize(renderBox);

    if (intrinsicWidthMode) {
        boxGeometry.setHorizontalSpaceForScrollbar(scrollbarSize.width());
        auto contentBoxLogicalWidth = [&] {
            auto widthContribution = *intrinsicWidthMode == Layout::IntrinsicWidthMode::Minimum ? renderBox.minContentLogicalWidthContribution() : renderBox.maxContentLogicalWidthContribution();
            return widthContribution - (border.horizontal.start + border.horizontal.end + padding.horizontal.start + padding.horizontal.end + scrollbarSize.width());
        };
        if (!renderBox.isOutOfFlowPositioned())
            boxGeometry.setContentBoxWidth(contentBoxLogicalWidth());
        boxGeometry.setHorizontalMargin(inlineMargin);
        boxGeometry.setHorizontalBorder(border.horizontal);
        boxGeometry.setHorizontalPadding(padding.horizontal);
        return;
    }

    boxGeometry.setSpaceForScrollbar(scrollbarSize);
    if (!renderBox.isOutOfFlowPositioned()) {
        auto inlineSpaceAroundContent = border.horizontal.start + border.horizontal.end + padding.horizontal.start + padding.horizontal.end + scrollbarSize.width();
        auto blockSpaceAroundContent = border.vertical.before + border.vertical.after + padding.vertical.before + padding.vertical.after + scrollbarSize.height();
        boxGeometry.setContentBoxWidth(contentLogicalWidthForRenderer(renderBox, inlineSpaceAroundContent));
        boxGeometry.setContentBoxHeight(contentLogicalHeightForRenderer(renderBox, blockSpaceAroundContent));
    }
    boxGeometry.setVerticalMargin(renderBox.isFloating() ? blockAxisMarginForFloat(renderBox, availableWidth, writingMode) : verticalLogicalMargin(renderBox, availableWidth, writingMode));
    boxGeometry.setHorizontalMargin(inlineMargin);
    boxGeometry.setBorder(border);
    boxGeometry.setPadding(padding);
}

void BoxGeometryUpdater::updateLineBreakBoxDimensions(const RenderLineBreak& lineBreakBox)
{
    // This is just a box geometry reset (see InlineFormattingContext::layoutInFlowContent).
    protect(layoutState())->ensureGeometryForBox(protect(lineBreakBox.layoutBox())).reset();
}

void BoxGeometryUpdater::updateInlineBoxDimensions(const RenderBoxModelObject& inlineBox, std::optional<LayoutUnit> availableWidth, std::optional<Layout::IntrinsicWidthMode> intrinsicWidthMode)
{
    CheckedRef layoutState = this->layoutState();
    auto& boxGeometry = layoutState->ensureGeometryForBox(protect(inlineBox.layoutBox()));

    auto writingMode = inlineBox.writingMode();

    auto inlineMargin = horizontalLogicalMargin(inlineBox, availableWidth, writingMode);
    auto border = logicalBorder(inlineBox, writingMode, intrinsicWidthMode.has_value());
    auto padding = logicalPadding(inlineBox, availableWidth, writingMode);

    if (intrinsicWidthMode) {
        boxGeometry.setHorizontalMargin(inlineMargin);
        boxGeometry.setHorizontalBorder(border.horizontal);
        boxGeometry.setHorizontalPadding(padding.horizontal);
        return;
    }

    boxGeometry.setHorizontalMargin(inlineMargin);
    boxGeometry.setVerticalMargin(verticalLogicalMargin(inlineBox, availableWidth, writingMode));
    boxGeometry.setBorder(border);
    boxGeometry.setPadding(padding);
}

void BoxGeometryUpdater::setFormattingContextContentGeometry(std::optional<LayoutUnit> availableLogicalWidth, std::optional<Layout::IntrinsicWidthMode> intrinsicWidthMode)
{
    ASSERT(availableLogicalWidth || intrinsicWidthMode);

    if (rootLayoutBox().establishesInlineFormattingContext()) {
        for (auto walker = InlineWalker(downcast<RenderBlockFlow>(rootRenderer())); !walker.atEnd(); walker.advance()) {
            if (walker.current()->isOutsideListMarker() || is<RenderText>(walker.current()))
                continue;
            updateBoxGeometry(protect(downcast<RenderElement>(*walker.current())), availableLogicalWidth, intrinsicWidthMode);
        }
        return;
    }

    if (rootLayoutBox().establishesGridFormattingContext()) {
        for (CheckedPtr gridItemOrOutOfFlowPositionedChild = rootLayoutBox().firstChild(); gridItemOrOutOfFlowPositionedChild; gridItemOrOutOfFlowPositionedChild = gridItemOrOutOfFlowPositionedChild->nextSibling())
            updateBoxGeometry(protect(downcast<RenderElement>(*gridItemOrOutOfFlowPositionedChild->rendererForIntegration())), availableLogicalWidth, intrinsicWidthMode);
        return;
    }

    ASSERT_NOT_IMPLEMENTED_YET();
}

void BoxGeometryUpdater::setFormattingContextRootGeometry(LayoutUnit availableWidth)
{
    // FIXME: BFC should be responsible for creating the box geometry for this block box (IFC root) as part of the block layout.
    // This is really only required by float layout as IFC does not consult the root geometry directly.
    CheckedRef rootRenderer = this->rootRenderer();
    auto writingMode = this->writingMode();

    auto padding = logicalPadding(rootRenderer, availableWidth, writingMode);
    auto border = logicalBorder(rootRenderer, writingMode);
    border.vertical.before += intrinsicBorder(rootRenderer);
    if (writingMode.isVertical() && !rootLayoutBox().writingMode().isBlockFlipped()) {
        padding.vertical = { padding.vertical.after, padding.vertical.before };
        border.vertical = { border.vertical.after, border.vertical.before };
    }

    CheckedRef layoutState = this->layoutState();

    auto& rootGeometry = layoutState->ensureGeometryForBox(protect(rootLayoutBox()));
    rootGeometry.setContentBoxWidth(writingMode.isHorizontal() ? rootRenderer->contentBoxWidth() : rootRenderer->contentBoxHeight());
    rootGeometry.setPadding(padding);
    rootGeometry.setBorder(border);
    rootGeometry.setSpaceForScrollbar(scrollbarLogicalSize(rootRenderer));
    rootGeometry.setHorizontalMargin(horizontalLogicalMargin(rootRenderer, availableWidth, writingMode));
    rootGeometry.setVerticalMargin(verticalLogicalMargin(rootRenderer, availableWidth, writingMode));
}

Layout::ConstraintsForInlineContent BoxGeometryUpdater::formattingContextConstraints(LayoutUnit availableWidth)
{
    CheckedRef rootRenderer = this->rootRenderer();
    auto writingMode = this->writingMode();

    if (rootRenderer->isRenderSVGText()) {
        auto horizontalConstraints = Layout::HorizontalConstraints { 0_lu, LayoutUnit::max() };
        return { { horizontalConstraints, 0_lu }, 0_lu, rootRenderer->borderBoxSize() };
    }

    auto padding = logicalPadding(rootRenderer, availableWidth, writingMode);
    auto border = logicalBorder(rootRenderer, writingMode);
    border.vertical.before += intrinsicBorder(rootRenderer);
    // The content starts past the border and padding on the block-start side, which is the line-under one in vertical-lr and horizontal-bt.
    if (writingMode.isLineInverted()) {
        padding.vertical = { padding.vertical.after, padding.vertical.before };
        border.vertical = { border.vertical.after, border.vertical.before };
    }
    padding.vertical += intrinsicPaddingForTableCell(rootRenderer);

    auto scrollbarSize = scrollbarLogicalSize(rootRenderer);
    auto shouldPlaceVerticalScrollbarOnLeft = rootRenderer->shouldPlaceVerticalScrollbarOnLeft();

    auto contentBoxWidth = writingMode.isHorizontal() ? rootRenderer->contentBoxWidth() : rootRenderer->contentBoxHeight();
    auto contentBoxLeft = border.horizontal.start + padding.horizontal.start;
    auto contentBoxTop = border.vertical.before + padding.vertical.before;
    if (writingMode.isInlineLeftToRight())
        contentBoxLeft += shouldPlaceVerticalScrollbarOnLeft ? scrollbarSize.width() : 0_lu;
    else if (writingMode.isBlockLeftToRight())
        contentBoxTop += shouldPlaceVerticalScrollbarOnLeft ? scrollbarSize.width() : 0_lu;

    auto horizontalConstraints = Layout::HorizontalConstraints { contentBoxLeft, contentBoxWidth };
    auto contentBoxLineLeftEdge = writingMode.isBidiRTL() || shouldPlaceVerticalScrollbarOnLeft
        ? border.horizontal.end + scrollbarSize.width() + padding.horizontal.end
        : contentBoxLeft;

    return { { horizontalConstraints, contentBoxTop }, contentBoxLineLeftEdge, rootRenderer->borderBoxSize() };
}

void BoxGeometryUpdater::setInlineBlockBaseline(const RenderBlockFlow& inlineBlock, Layout::BoxGeometry& boxGeometry, const LaidOutBoxGeometry& laidOutBoxGeometry)
{
    setIntegrationBaseline(inlineBlock, boxGeometry, BaselineGeometry { &laidOutBoxGeometry });
}

void BoxGeometryUpdater::updateBoxGeometryAfterIntegrationLayout(const Layout::ElementBox& layoutBox, LayoutUnit availableWidth)
{
    CheckedPtr renderBox = dynamicDowncast<RenderBox>(layoutBox.rendererForIntegration());
    if (!renderBox) {
        ASSERT_NOT_REACHED();
        return;
    }

    CheckedRef layoutState = this->layoutState();

    auto& boxGeometry = layoutState->ensureGeometryForBox(layoutBox);
    boxGeometry.setContentBoxSize(renderBox->contentBoxLogicalSize());
    boxGeometry.setSpaceForScrollbar(scrollbarLogicalSize(*renderBox));

    auto integrationAdjustments = [&] {
        // FIXME: These should eventually be all absorbed by LFC layout.
        setIntegrationBaseline(*renderBox, boxGeometry);

        if (is<RenderTable>(*renderBox)) {
            // Tables have their special collapsed border values (updated at layout).
            CheckedRef style = layoutBox.parent().style();
            boxGeometry.setBorder(logicalBorder(*renderBox, style->writingMode()));
        }

        auto needsFullGeometryUpdate = [&] {
            if (renderBox->isFieldset()) {
                // Fieldsets with legends have intrinsic padding values.
                return true;
            }
            if (renderBox->isWritingModeRoot()) {
                // Currently we've got one BoxGeometry for a layout box, but it represents geometry when
                // it is a root but also when it is an inline level box (e.g. floats, inline-blocks).
                return true;
            }
            if (!layoutBox.isInitialContainingBlock() && layoutBox.establishesFormattingContext()
                && layoutBox.writingMode().isInlineOpposing(layoutBox.parent().writingMode()))
                return true;
            return false;
        };
        if (needsFullGeometryUpdate())
            updateLayoutBoxDimensions(*renderBox, availableWidth);
        else if (renderBox->isFloating()) {
            // Laying out the float's own content may have set its geometry as a formatting context root, with line-relative margins.
            boxGeometry.setVerticalMargin(blockAxisMarginForFloat(*renderBox, availableWidth, renderBox->parent()->writingMode()));
        }

        if (auto* shapeOutsideInfo = renderBox->shapeOutsideInfo())
            const_cast<Layout::ElementBox&>(layoutBox).setShape(&shapeOutsideInfo->computedShape());
    };
    integrationAdjustments();
}

void BoxGeometryUpdater::updateGridItemBoxGeometryAfterIntegrationLayout(const Layout::ElementBox& gridItem, LayoutUnit gridAreaInlineSize)
{
    ASSERT(gridItem.isGridItem());
    updateBoxGeometryAfterIntegrationLayout(gridItem, gridAreaInlineSize);

    CheckedRef layoutState = this->layoutState();
    CheckedRef renderBox = downcast<RenderBox>(*gridItem.rendererForIntegration());
    // https://drafts.csswg.org/css-grid-1/#item-margins
    // "Percentage margins and paddings on grid items, like those on block boxes, are resolved against the inline size of their containing block, e.g. left/right/top/bottom percentages all resolve against their containing block’s width in horizontal writing modes."
    layoutState->ensureGeometryForBox(gridItem).setPadding(logicalPadding(renderBox, gridAreaInlineSize, renderBox->parent()->writingMode()));
}

void BoxGeometryUpdater::updateBoxGeometry(const RenderElement& renderer, std::optional<LayoutUnit> availableWidth, std::optional<Layout::IntrinsicWidthMode> intrinsicWidthMode)
{
    ASSERT(availableWidth || intrinsicWidthMode);

    if (auto* renderBox = dynamicDowncast<RenderBox>(renderer)) {
        updateLayoutBoxDimensions(*renderBox, availableWidth, intrinsicWidthMode);
        return;
    }

    if (auto* renderLineBreak = dynamicDowncast<RenderLineBreak>(renderer))
        return updateLineBreakBoxDimensions(*renderLineBreak);

    if (renderer.isInlineBox())
        return updateInlineBoxDimensions(downcast<RenderBoxModelObject>(renderer), availableWidth, intrinsicWidthMode);
}

const Layout::ElementBox& BoxGeometryUpdater::rootLayoutBox() const
{
    return *m_rootLayoutBox;
}

const RenderBlock& BoxGeometryUpdater::rootRenderer() const
{
    return downcast<RenderBlock>(*rootLayoutBox().rendererForIntegration());
}

inline WritingMode BoxGeometryUpdater::writingMode() const
{
    return rootRenderer().writingMode();
}

}
