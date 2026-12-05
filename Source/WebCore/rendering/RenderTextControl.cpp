/**
 * Copyright (C) 2006-2025 Apple Inc. All rights reserved.
 *           (C) 2008 Torch Mobile Inc. All rights reserved. (http://www.torchmobile.com/)  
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

#include "config.h"
#include "RenderTextControl.h"

#include "ContainerNodeInlines.h"
#include "HTMLInputElement.h"
#include "HTMLTextFormControlElement.h"
#include "HitTestResult.h"
#include "Page.h"
#include "PlatformRenderTheme.h"
#include "RenderBoxInlines.h"
#include "RenderBoxModelObjectInlines.h"
#include "RenderElementStyleInlines.h"
#include "RenderElementInlines.h"
#include "RenderFlexibleBox.h"
#include "RenderObjectInlines.h"
#include "RenderText.h"
#include "RenderTextControlSingleLine.h"
#include "RenderTheme.h"
#include "ScrollbarTheme.h"
#include "StylePrimitiveNumericTypes+Evaluation.h"
#include "TextControlInnerElements.h"
#include "VisiblePosition.h"
#include <wtf/TZoneMallocInlines.h>
#include <wtf/unicode/CharacterNames.h>

namespace WebCore {

WTF_MAKE_TZONE_ALLOCATED_IMPL(RenderTextControl);
WTF_MAKE_TZONE_ALLOCATED_IMPL(RenderTextControlInnerContainer);

RenderTextControl::RenderTextControl(Type type, HTMLTextFormControlElement& element, UniqueRef<Style::ComputedStyle>&& style)
    : RenderBlockFlow(type, element, WTF::move(style), BlockFlowFlag::IsTextControl)
{
    ASSERT(isRenderTextControl());
}

RenderTextControl::~RenderTextControl() = default;

NODELETE HTMLTextFormControlElement& RenderTextControl::textFormControlElement() const
{
    return downcast<HTMLTextFormControlElement>(nodeForNonAnonymous());
}

RefPtr<TextControlInnerTextElement> RenderTextControl::innerTextElement() const
{
    return protect(textFormControlElement())->innerTextElement();
}

void RenderTextControl::styleDidChange(Style::Difference diff, const Style::ComputedStyle* oldStyle)
{
    RenderBlockFlow::styleDidChange(diff, oldStyle);
    auto innerText = innerTextElement();
    if (!innerText)
        return;
    Ref formControlElement = textFormControlElement();
    CheckedPtr innerTextRenderer = innerText->renderer();
    if (innerTextRenderer && oldStyle) {
        // FIXME: The height property of the inner text block style may be mutated by RenderTextControlSingleLine::layout.
        // See if the original has changed before setting it and triggering a layout.
        auto newInnerTextStyle = formControlElement->createInnerTextStyle(protect(style()));
        auto oldInnerTextStyle = formControlElement->createInnerTextStyle(*oldStyle);
        if (newInnerTextStyle.get() != oldInnerTextStyle.get())
            innerTextRenderer->setStyle(WTF::move(newInnerTextStyle));
        else if (diff == Style::DifferenceResult::RepaintIfText || diff == Style::DifferenceResult::Repaint) {
            // Repaint is expected to be propagated down to the shadow tree when non-inherited style property changes
            // (e.g. text-decoration-color) since that's where the value actually takes effect.
            innerTextRenderer->repaint();
        }
    }
    formControlElement->updatePlaceholderVisibility();
}

int RenderTextControl::scrollbarThickness() const
{
    // FIXME: We should get the size of the scrollbar from the RenderTheme instead.
    return ScrollbarTheme::theme().scrollbarThickness(protect(page())->scrollbarStyle(), Style::toPlatform(this->style().scrollbarWidth()), OverlayScrollbarSizeRelevancy::IgnoreOverlayScrollbarSize);
}

RenderBox::LogicalExtentComputedValues RenderTextControl::computeLogicalHeight(LayoutUnit logicalHeight, LayoutUnit logicalTop) const
{
    auto innerText = innerTextElement();
    if (!innerText)
        return RenderBox::computeLogicalHeight(LayoutUnit(), LayoutUnit());

    if (style().fieldSizing() == FieldSizing::Content) {
        auto logicalHeightExtent = RenderBox::computeLogicalHeight(logicalHeight, logicalTop);
        if (style().logicalHeight().isSpecified())
            return logicalHeightExtent;

        auto placeholderLogicalHeight = [&] -> LayoutUnit {
            CheckedPtr placeholder = protect(textFormControlElement())->placeholderElement();
            if (!placeholder)
                return { };
            CheckedPtr placeholderBox = placeholder->renderBox();
            if (!placeholderBox)
                return { };
            return placeholderBox->computeLogicalHeight(placeholderBox->logicalHeight(), placeholderBox->logicalTop()).extent;
        };
        logicalHeightExtent.extent = std::max(logicalHeightExtent.extent, placeholderLogicalHeight());
        return logicalHeightExtent;
    }

    if (auto contentLogicalHeight = intrinsicContentLogicalHeight()) {
        logicalHeight = *contentLogicalHeight;
        // FIXME: The logical height of the inner text box should have been added
        // before calling computeLogicalHeight to avoid this hack.
        if (CheckedPtr flexContainer = dynamicDowncast<RenderFlexibleBox>(parent()))
            flexContainer->setFlexItemContentLogicalHeightFromLayout(*this, logicalHeight);

        logicalHeight += borderAndPaddingLogicalHeight();
    }

    return RenderBox::computeLogicalHeight(logicalHeight, logicalTop);
}

std::optional<LayoutUnit> RenderTextControl::intrinsicContentLogicalHeight() const
{
    auto innerText = innerTextElement();
    CheckedPtr innerTextBox = innerText ? innerText->renderBox() : nullptr;
    if (!innerTextBox || style().fieldSizing() == FieldSizing::Content)
        return { };
    LayoutUnit nonContentHeight = innerTextBox->borderAndPaddingLogicalHeight() + innerTextBox->marginLogicalHeight();
    auto logicalHeight = computeControlLogicalHeight(innerTextBox->lineHeight(), nonContentHeight);

    // We are able to have a horizontal scrollbar if the overflow style is scroll, or if its auto and there's no word wrap.
    auto shouldIncludeScrollbarHeight = [&] {
        auto& style = this->style();
        auto isHorizontalWritingMode = this->isHorizontalWritingMode();
        return (isHorizontalWritingMode && style.overflowX() == Overflow::Scroll) || (!isHorizontalWritingMode && style.overflowY() == Overflow::Scroll);
    };
    if (shouldIncludeScrollbarHeight())
        logicalHeight += scrollbarThickness();
    return logicalHeight;
}

void RenderTextControl::hitInnerTextElement(HitTestResult& result, const LayoutPoint& pointInContainer, const LayoutPoint& accumulatedOffset)
{
    auto innerText = innerTextElement();
    if (!innerText->renderer())
        return;

    LayoutPoint adjustedLocation = accumulatedOffset + location();
    LayoutPoint localPoint = pointInContainer - toLayoutSize(adjustedLocation + innerText->renderBox()->location()) + toLayoutSize(scrollPosition());
    result.setInnerNode(innerText.get());
    result.setInnerNonSharedNode(innerText.get());
    result.setLocalPoint(localPoint);
}

float RenderTextControl::getAverageCharWidth()
{
    CheckedRef style = this->style();
    auto& font = style->fontCascade();
    float width;
    if (font.fastAverageCharWidthIfAvailable(width))
        return width;

    const char16_t ch = '0';
    const String str = span(ch);
    TextRun textRun = constructTextRun(str, style, ExpansionBehavior::allowRightOnly());
    return font.width(textRun);
}

float RenderTextControl::scaleEmToUnits(int x) const
{
    // This matches the unitsPerEm value for MS Shell Dlg and Courier New from the "head" font table.
    float unitsPerEm = 2048.0f;
    return roundf(style().fontCascade().size() * x / unitsPerEm);
}

std::pair<LayoutUnit, LayoutUnit> RenderTextControl::computeIntrinsicLogicalWidths() const
{
    if (style().fieldSizing() == FieldSizing::Content) {
        auto [minLogicalWidth, maxLogicalWidth] = RenderBlockFlow::computeIntrinsicLogicalWidths();
        Ref formControlElement = textFormControlElement();
        RefPtr placeholder = formControlElement->placeholderElement();
        CheckedPtr placeholderBox = placeholder ? placeholder->renderBox() : nullptr;
        if (RefPtr input = placeholderBox ? dynamicDowncast<HTMLInputElement>(formControlElement) : nullptr) {
            auto decoration = LayoutUnit::fromFloatCeil(input->decorationWidth(maxLogicalWidth));
            minLogicalWidth = std::max(minLogicalWidth, placeholderBox->minContentLogicalWidthContribution() + decoration);
            maxLogicalWidth = std::max(maxLogicalWidth, placeholderBox->maxContentLogicalWidthContribution() + decoration);
        }
        return { minLogicalWidth, maxLogicalWidth };
    }

    if (shouldApplySizeOrInlineSizeContainment()) {
        if (auto width = explicitIntrinsicInnerLogicalWidth())
            return { width.value(), width.value() };
        return { };
    }
    // Use average character width. Matches IE.
    auto minLogicalWidth = LayoutUnit { };
    auto maxLogicalWidth = preferredContentLogicalWidth(const_cast<RenderTextControl*>(this)->getAverageCharWidth());
    maxLogicalWidth = RenderTheme::singleton().adjustedMaximumLogicalWidthForControl(protect(style()), protect(textFormControlElement()), maxLogicalWidth);

    auto& logicalWidth = style().logicalWidth();
    if (logicalWidth.isCalculated())
        minLogicalWidth = std::max(0_lu, Style::evaluate<LayoutUnit>(logicalWidth, 0_lu, style().usedZoomForLength()));
    else if (!logicalWidth.isPercent())
        minLogicalWidth = maxLogicalWidth;

    return { minLogicalWidth, maxLogicalWidth };
}

std::pair<LayoutUnit, LayoutUnit> RenderTextControl::computeIntrinsicLogicalWidthContributions()
{
    ASSERT(hasInvalidContentLogicalWidths());
    if (style().fieldSizing() == FieldSizing::Content)
        return RenderBlockFlow::computeIntrinsicLogicalWidthContributions();

    if (auto fixedLogicalWidth = style().logicalWidth().tryFixed(); fixedLogicalWidth && fixedLogicalWidth->isPositiveOrZero()) {
        auto logicalWidth = adjustContentBoxLogicalWidthForBoxSizing(style().logicalWidth(), LayoutUnit { fixedLogicalWidth->resolveZoom(style().usedZoomForLength()) }, 0_lu);
        return { logicalWidth, logicalWidth };
    }
    return computeIntrinsicLogicalWidths();
}

void RenderTextControl::layoutExcludedChildren(RelayoutChildren relayoutChildren)
{
    RenderBlockFlow::layoutExcludedChildren(relayoutChildren);

    RefPtr placeholder = protect(textFormControlElement())->placeholderElement();
    if (!placeholder)
        return;

    CheckedPtr placeholderRenderer = placeholder->renderer();
    if (!placeholderRenderer)
        return;

    placeholderRenderer->setIsExcludedFromNormalLayout(true);

    if (style().fieldSizing() == FieldSizing::Content) {
        // In order to take placeholder height into account while computing the size of the input box, we need to
        // layout the placeholder too (which is how excluded content normally works).
        placeholderRenderer->setChildNeedsLayout(MarkingBehavior::OnlyThis);
        placeholderRenderer->layoutIfNeeded();
    }

    if (relayoutChildren == RelayoutChildren::Yes) {
        // The markParents arguments should be false because this function is
        // called from layout() of the parent and the placeholder layout doesn't
        // affect the parent layout.
        placeholderRenderer->setChildNeedsLayout(MarkingBehavior::OnlyThis);
    }
}

#if PLATFORM(IOS_FAMILY)
bool RenderTextControl::canScroll() const
{
    auto innerText = innerTextElement();
    return innerText && innerText->renderer() && innerText->renderer()->hasNonVisibleOverflow();
}

int RenderTextControl::innerLineHeight() const
{
    if (auto innerTextElement = this->innerTextElement(); innerTextElement && innerTextElement->renderer())
        return protect(innerTextElement->renderer()->style())->usedLineHeight();
    return protect(style())->usedLineHeight();
}
#endif

RenderTextControlInnerContainer::RenderTextControlInnerContainer(Element& element, UniqueRef<Style::ComputedStyle>&& style)
    : RenderFlexibleBox(Type::TextControlInnerContainer, element, WTF::move(style))
{

}

RenderTextControlInnerContainer::~RenderTextControlInnerContainer() = default;

} // namespace WebCore
