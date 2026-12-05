/**
 * Copyright (C) 2006-2023 Apple Inc. All rights reserved.
 *           (C) 2008 Torch Mobile Inc. All rights reserved. (http://www.torchmobile.com/) 
 * Copyright (C) 2010-2014 Google Inc. All rights reserved.
 * Copyright (C) 2010 Nokia Corporation and/or its subsidiary(-ies).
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
#include "RenderTextControlSingleLine.h"
#include "RenderAncestorIterator.h"

#include "BlockHitTester.h"
#include "CSSFontSelector.h"
#include "CSSValueKeywords.h"
#include "ContainerNodeInlines.h"
#include "Font.h"
#include "FontCascadeInlines.h"
#include "FrameSelection.h"
#include "HTMLNames.h"
#include "HitTestResult.h"
#include "LayoutScope.h"
#include "LocalFrame.h"
#include "LocalFrameView.h"
#include "LocalizedStrings.h"
#include "PlatformRenderTheme.h"
#include "RenderBlockFlowInlines.h"
#include "RenderBoxInlines.h"
#include "RenderBoxModelObjectInlines.h"
#include "RenderElementInlines.h"
#include "RenderLayer.h"
#include "RenderLayerScrollableArea.h"
#include "RenderObjectInlines.h"
#include "RenderScrollbar.h"
#include "RenderTheme.h"
#include "RenderView.h"
#include "StyleComputedStyle+SettersInlines.h"
#include "StyleResolver.h"
#include "TextControlInnerElements.h"
#include <wtf/StackStats.h>
#include <wtf/TZoneMallocInlines.h>

namespace WebCore {

using namespace HTMLNames;

WTF_MAKE_TZONE_ALLOCATED_IMPL(RenderTextControlSingleLine);
WTF_MAKE_TZONE_ALLOCATED_IMPL(RenderTextControlInnerBlock);

RenderTextControlSingleLine::RenderTextControlSingleLine(Type type, HTMLInputElement& element, UniqueRef<Style::ComputedStyle>&& style)
    : RenderTextControl(type, element, WTF::move(style))
{
    ASSERT(isRenderTextControlSingleLine());
}

RenderTextControlSingleLine::~RenderTextControlSingleLine() = default;

inline HTMLElement* RenderTextControlSingleLine::innerSpinButtonElement() const
{
    return protect(inputElement())->innerSpinButtonElement();
}

static void resetOverriddenHeight(RenderBox* box, const RenderObject* ancestor)
{
    ASSERT(box != ancestor);
    if (!box || box->style().logicalHeight().isAuto())
        return; // Null box or its height was not overridden.
    protect(box->mutableStyle())->setLogicalHeight(CSS::Keyword::Auto { });
    for (CheckedPtr<RenderObject> renderer = box; renderer != ancestor; renderer = renderer->parent()) {
        ASSERT(renderer);
        renderer->setNeedsLayout(MarkingBehavior::OnlyThis);
    }
}

void RenderTextControlSingleLine::resetInnerTextBlockSize()
{
    resetOverriddenHeight(innerTextRenderer(), this);
    resetOverriddenHeight(innerBlockElement() ? innerBlockElement()->renderBox() : nullptr, this);
}

bool RenderTextControlSingleLine::shrinkInnerTextToContentBox(LayoutUnit contentBoxLogicalHeight, LayoutUnit borderBoxLogicalHeight)
{
    CheckedPtr innerTextRenderer = this->innerTextRenderer();
    if (!innerTextRenderer || innerTextRenderer->logicalHeight() <= borderBoxLogicalHeight || !containerElement())
        return false;
    protect(innerTextRenderer->mutableStyle())->setLogicalHeight(Style::PreferredSize::Fixed { contentBoxLogicalHeight });
    innerTextRenderer->setNeedsLayout(MarkingBehavior::OnlyThis);
    if (CheckedPtr innerBlockRenderer = innerBlockElement() ? innerBlockElement()->renderBox() : nullptr) {
        protect(innerBlockRenderer->mutableStyle())->setLogicalHeight(Style::PreferredSize::Fixed { contentBoxLogicalHeight });
        innerBlockRenderer->setNeedsLayout(MarkingBehavior::OnlyThis);
    }
    if (CheckedPtr containerRenderer = containerElement()->renderBox())
        containerRenderer->setChildNeedsLayout(MarkingBehavior::OnlyThis);
    return true;
}

void RenderTextControlSingleLine::layout()
{
    StackStats::LayoutCheckPoint layoutCheckPoint;

    CheckedPtr innerTextRenderer = this->innerTextRenderer();
    auto oldInnerTextSize = innerTextRenderer ? innerTextRenderer->borderBoxSize() : LayoutSize { };
    {
        // The block formatting context lays out the content, centers the inner text and places the placeholder (BlockFormattingContext::layoutTextControlContent).
        auto scope = LayoutScope { *this };
        RenderBlockFlow::layoutBlock(RelayoutChildren::No);
    }

    if (innerTextRenderer && innerTextRenderer->borderBoxSize() != oldInnerTextSize && frame().selection().isFocusedAndActive() && document().focusedElement() == &inputElement()) {
        // The caps lock indicator was hidden or shown. If it is now visible then it may be occluding
        // the current selection (say, the caret was after the last character in the text field).
        // Schedule an update and reveal of the current selection.
        protect(frame().selection())->setNeedsSelectionUpdate(FrameSelection::RevealSelectionAfterUpdate::Forced);
    }
}

void RenderTextControlSingleLine::styleDidChange(Style::Difference diff, const Style::ComputedStyle* oldStyle)
{
    RenderTextControl::styleDidChange(diff, oldStyle);

    // We may have set the width and the height in the old style in layout().
    // Reset them now to avoid getting a spurious layout hint.
    RefPtr innerBlock = innerBlockElement();
    if (CheckedPtr innerBlockRenderer = innerBlock ? innerBlock->renderer() : nullptr) {
        CheckedRef innerBlockStyle = innerBlockRenderer->mutableStyle();
        innerBlockStyle->setHeight(CSS::Keyword::Auto { });
        innerBlockStyle->setWidth(CSS::Keyword::Auto { });
    }
    RefPtr container = containerElement();
    if (CheckedPtr containerRenderer = container ? container->renderer() : nullptr) {
        CheckedRef containerStyle = containerRenderer->mutableStyle();
        containerStyle->setHeight(CSS::Keyword::Auto { });
        containerStyle->setWidth(CSS::Keyword::Auto { });
    }
    if (diff == Style::DifferenceResult::Layout) {
        if (CheckedPtr innerTextRenderer = this->innerTextRenderer())
            innerTextRenderer->setNeedsLayout(MarkingBehavior::ContainingBlockChain);
        if (RefPtr placeholder = protect(inputElement())->placeholderElement()) {
            if (CheckedPtr placeholderRenderer = placeholder->renderer())
                placeholderRenderer->setNeedsLayout(MarkingBehavior::ContainingBlockChain);
        }
    }
    setHasNonVisibleOverflow(false);
}

bool RenderTextControlSingleLine::hasControlClip() const
{
    auto shouldClipInnerContent = [&] {
        // Apply control clip for text fields with decorations.
        CheckedPtr<RenderBox> innerRenderBox;
        if (auto* containerElement = protect(inputElement())->containerElement())
            innerRenderBox = containerElement->renderBox();

        if (!innerRenderBox && protect(inputElement())->placeholderElement())
            innerRenderBox = protect(inputElement())->placeholderElement()->renderBox();

        if (!innerRenderBox && protect(inputElement())->innerTextElement())
            innerRenderBox = protect(inputElement())->innerTextElement()->renderBox();

        return !!innerRenderBox;
    };
    return shouldClipInnerContent();
}

LayoutRect RenderTextControlSingleLine::controlClipRect(const LayoutPoint& additionalOffset) const
{
    ASSERT(hasControlClip());
    auto clipRect = paddingBoxRect();
    if (CheckedPtr containerElementRenderer = containerElement() ? containerElement()->renderBox() : nullptr)
        clipRect = unionRect(clipRect, containerElementRenderer->borderBoxRectInContainer());
    clipRect.moveBy(additionalOffset);
    return clipRect;
}

bool RenderTextControlSingleLine::innerTextElementHasNonVisibleOverflow() const
{
    if (CheckedPtr innerTextRenderer = this->innerTextRenderer())
        return innerTextRenderer->hasNonVisibleOverflow();
    return false;
}

float RenderTextControlSingleLine::getAverageCharWidth()
{
#if !PLATFORM(IOS_FAMILY)
    // Since Lucida Grande is the default font, we want this to match the width
    // of MS Shell Dlg, the default font for textareas in Firefox, Safari Win and
    // IE for some encodings (in IE, the default font is encoding specific).
    // 901 is the avgCharWidth value in the OS/2 table for MS Shell Dlg.
    if (style().fontCascade().firstFamily().name == "Lucida Grande"_s)
        return scaleEmToUnits(901);
#endif

    return RenderTextControl::getAverageCharWidth();
}

LayoutUnit RenderTextControlSingleLine::preferredContentLogicalWidth(float charWidth) const
{
    int factor = 0;
    bool includesDecoration = protect(inputElement())->sizeShouldIncludeDecoration(factor);
    if (factor <= 0)
        factor = 20;

    LayoutUnit result = LayoutUnit::fromFloatCeil(charWidth * factor);

    float maxCharWidth = 0.f;

#if !PLATFORM(IOS_FAMILY)
    auto& fontCascade = style().fontCascade();
    const auto& family = fontCascade.firstFamily().name;
    // Since Lucida Grande is the default font, we want this to match the width
    // of MS Shell Dlg, the default font for textareas in Firefox, Safari Win and
    // IE for some encodings (in IE, the default font is encoding specific).
    // 4027 is the (xMax - xMin) value in the "head" font table for MS Shell Dlg.
    if (family == "Lucida Grande"_s)
        maxCharWidth = scaleEmToUnits(4027);
    else if (fontCascade.hasValidAverageCharWidth())
        maxCharWidth = roundf(fontCascade.primaryFont().maxCharWidth());
#endif

    // For text inputs, IE adds some extra width.
    if (maxCharWidth > 0.f)
        result += maxCharWidth - charWidth;

    if (includesDecoration)
        result += protect(inputElement())->decorationWidth(result);

    if (CheckedPtr innerTextRenderer = this->innerTextRenderer())
        result += innerTextRenderer->endPaddingWidthForCaret();

    return result;
}

LayoutUnit RenderTextControlSingleLine::computeControlLogicalHeight(LayoutUnit lineHeight, LayoutUnit nonContentHeight) const
{
    return lineHeight + nonContentHeight;
}

void RenderTextControlSingleLine::autoscroll(const IntPoint& position)
{
    CheckedPtr innerTextRenderer = this->innerTextRenderer();
    if (!innerTextRenderer)
        return;
    if (CheckedPtr layer = innerTextRenderer->layer())
        layer->autoscroll(position);
}

int RenderTextControlSingleLine::scrollWidth() const
{
    if (CheckedPtr innerTextRenderer = this->innerTextRenderer()) {
        // Adjust scrollWidth to inculde input element horizontal paddings and decoration width.
        auto adjustment = paddingBoxWidth() - innerTextRenderer->paddingBoxWidth();
        return innerTextRenderer->scrollWidth() + adjustment;
    }
    return RenderBlockFlow::scrollWidth();
}

int RenderTextControlSingleLine::scrollHeight() const
{
    if (CheckedPtr innerTextRenderer = this->innerTextRenderer()) {
        // Adjust scrollHeight to inculde input element vertical paddings and decoration height.
        auto adjustment = paddingBoxHeight() - innerTextRenderer->paddingBoxHeight();
        return innerTextRenderer->scrollHeight() + adjustment;
    }
    return RenderBlockFlow::scrollHeight();
}

int RenderTextControlSingleLine::scrollLeft() const
{
    if (CheckedPtr innerTextRenderer = this->innerTextRenderer())
        return innerTextRenderer->scrollLeft();
    return RenderBlockFlow::scrollLeft();
}

int RenderTextControlSingleLine::scrollTop() const
{
    if (CheckedPtr innerTextRenderer = this->innerTextRenderer())
        return innerTextRenderer->scrollTop();
    return RenderBlockFlow::scrollTop();
}

void RenderTextControlSingleLine::setScrollLeft(int newLeft, const ScrollPositionChangeOptions&)
{
    if (innerTextElement())
        innerTextElement()->setScrollLeft(newLeft);
}

void RenderTextControlSingleLine::setScrollTop(int newTop, const ScrollPositionChangeOptions&)
{
    if (innerTextElement())
        innerTextElement()->setScrollTop(newTop);
}

void RenderTextControlSingleLine::setScrollPosition(const ScrollPosition& position, const ScrollPositionChangeOptions& options)
{
    if (CheckedPtr innerTextRenderer = this->innerTextRenderer())
        innerTextRenderer->setScrollPosition(position, options);
}

bool RenderTextControlSingleLine::scroll(ScrollDirection direction, ScrollGranularity granularity, unsigned stepCount, Element** stopElement, RenderBox* startBox, const IntPoint& wheelEventAbsolutePoint)
{
    CheckedPtr innerTextRenderer = this->innerTextRenderer();
    if (!innerTextRenderer)
        return false;
    CheckedPtr scrollableArea = innerTextRenderer->layer() ? innerTextRenderer->layer()->scrollableArea() : nullptr;
    if (scrollableArea && scrollableArea->scroll(direction, granularity, stepCount))
        return true;
    return RenderBlockFlow::scroll(direction, granularity, stepCount, stopElement, startBox, wheelEventAbsolutePoint);
}

bool RenderTextControlSingleLine::logicalScroll(ScrollLogicalDirection direction, ScrollGranularity granularity, unsigned stepCount, Element** stopElement)
{
    CheckedPtr innerTextRenderer = this->innerTextRenderer();
    if (!innerTextRenderer)
        return false;
    CheckedPtr layer = innerTextRenderer->layer();
    CheckedPtr scrollableArea = layer ? layer->scrollableArea() : nullptr;
    if (scrollableArea && scrollableArea->scroll(logicalToPhysical(direction, writingMode().isHorizontal(), writingMode().isBlockFlipped()), granularity, stepCount))
        return true;
    return RenderBlockFlow::logicalScroll(direction, granularity, stepCount, stopElement);
}

HTMLInputElement& RenderTextControlSingleLine::inputElement() const
{
    return downcast<HTMLInputElement>(RenderTextControl::textFormControlElement());
}

RenderTextControlInnerBlock* RenderTextControlSingleLine::innerTextRenderer() const
{
    return innerTextElement() ? innerTextElement()->renderer() : nullptr;
}

RenderTextControlInnerBlock::RenderTextControlInnerBlock(Element& element, UniqueRef<Style::ComputedStyle>&& style)
    : RenderBlockFlow(Type::TextControlInnerBlock, element, WTF::move(style))
{
    ASSERT(isRenderTextControlInnerBlock());
}

RenderTextControlInnerBlock::~RenderTextControlInnerBlock() = default;

bool RenderTextControlInnerBlock::requiresLayerForScreenCaptureProtection() const
{
    RefPtr input = dynamicDowncast<HTMLInputElement>(element()->shadowHost());
    return input && input->requiresLayerForScreenCaptureProtection();
}

bool RenderTextControlInnerBlock::shouldHideFromScreenCapture() const
{
    RefPtr input = dynamicDowncast<HTMLInputElement>(element()->shadowHost());
    return input && input->shouldHideFromScreenCapture();
}

// The text control makes room for the caret of editable inner text (endPaddingWidthForCaret), which the content of the text control does not
// give its intrinsic widths, and which the style diff of the inner text only repaints for.
static void invalidateTextControlIntrinsicWidths(RenderTextControlInnerBlock& innerText)
{
    if (CheckedPtr textControl = ancestorsOfType<RenderTextControl>(innerText).first())
        textControl->setNeedsLayoutAndInvalidateContentLogicalWidths();
}

void RenderTextControlInnerBlock::styleDidChange(Style::Difference diff, const Style::ComputedStyle* oldStyle)
{
    RenderBlockFlow::styleDidChange(diff, oldStyle);
    if (oldStyle && oldStyle->userModify() != style().userModify())
        invalidateTextControlIntrinsicWidths(*this);
}

void RenderTextControlInnerBlock::insertedIntoTree()
{
    RenderBlockFlow::insertedIntoTree();
    invalidateTextControlIntrinsicWidths(*this);
}

bool RenderTextControlInnerBlock::canBeProgramaticallyScrolled() const
{
    if (auto* shadowHost = dynamicDowncast<HTMLInputElement>(element()->shadowHost()))
        return !shadowHost->hasAutofillStrongPasswordButton();
    return true;
}

}
