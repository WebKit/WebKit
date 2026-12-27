/*
 * This file is part of the select element renderer in WebCore.
 *
 * Copyright (C) 2010 Nokia Corporation and/or its subsidiary(-ies).
 * Copyright (C) 2006-2026 Apple Inc. All rights reserved.
 *               2009 Torch Mobile Inc. All rights reserved. (http://www.torchmobile.com/)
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
#include "RenderMenuList.h"

#include "CSSFontSelector.h"
#include "DocumentInlines.h"
#include "DocumentPage.h"
#include "ElementInlines.h"
#include "HTMLSelectElement.h"
#include "LayoutIntegrationLineLayout.h"
#include "NodeRenderStyle.h"
#include "PlatformRenderTheme.h"
#include "RenderBoxInlines.h"
#include "RenderBoxModelObjectInlines.h"
#include "RenderElementStyleInlines.h"
#include "RenderElementInlines.h"
#include "RenderObjectInlines.h"
#include "RenderText.h"
#include "RenderTheme.h"
#include "RenderTreeUpdaterElementState.h"
#include "StyleComputedStyle+SettersInlines.h"
#include "TextRun.h"
#include "TextUtil.h"
#include <math.h>
#include <wtf/TZoneMallocInlines.h>

namespace WebCore {

WTF_MAKE_TZONE_ALLOCATED_IMPL(RenderMenuList);

RenderMenuList::RenderMenuList(HTMLSelectElement& element, UniqueRef<Style::ComputedStyle>&& style)
    : RenderBlockFlow(Type::MenuList, element, WTF::move(style))
    , m_optionsWidth(0)
{
    ASSERT(isRenderMenuList());
}

RenderMenuList::~RenderMenuList() = default;

NODELETE HTMLSelectElement& RenderMenuList::selectElement() const
{
    return downcast<HTMLSelectElement>(nodeForNonAnonymous());
}

void RenderMenuList::setSelectState(SelectState&& state)
{
    if (m_selectState == state)
        return;
    m_selectState = WTF::move(state);
    updateOptionsWidth();
}

#if ASSERT_ENABLED
bool RenderMenuList::selectStateIsCurrent() const
{
    return RenderTreeUpdater::ElementState::menuListSelectStateIsCurrent(*this);
}
#endif

void RenderMenuList::updateOptionsWidth()
{
    CheckedRef style = this->style();
    auto labelWidth = [&](const String& label) -> float {
        auto transformed = applyTextTransform(style, label);
        if (transformed.isEmpty())
            return 0;
        auto run = Layout::TextUtil::textRunForMeasuring(transformed, style);
        return style->fontCascade().width(run);
    };

    float widthWithoutOptions = m_selectState.labelWithoutOptions.isNull() ? 0 : labelWidth(m_selectState.labelWithoutOptions);
    float maxOptionWidth = widthWithoutOptions;
    for (auto& label : borrow(m_selectState.labels))
        maxOptionWidth = std::max(maxOptionWidth, labelWidth(label));

    int width = static_cast<int>(ceilf(maxOptionWidth));
    int roundedWidthWithoutOptions = static_cast<int>(ceilf(widthWithoutOptions));
    if (m_optionsWidth == width && m_widthWithoutOptions == roundedWidthWithoutOptions)
        return;

    m_optionsWidth = width;
    m_widthWithoutOptions = roundedWidthWithoutOptions;
    if (parent())
        setNeedsLayoutAndInvalidateContentLogicalWidths();
}


LayoutRect RenderMenuList::controlClipRect(const LayoutPoint& additionalOffset) const
{
    auto internalPadding = theme().popupInternalPaddingBox(protect(style()), documentState().deviceScaleFactor);
    auto zoom = style().usedZoomForLength();

    float paddingBoxTop = 0;
    float paddingBoxBottom = 0;
    float paddingBoxLeft = 0;
    float paddingBoxRight = 0;

    if (auto top = internalPadding.top().tryFixed())
        paddingBoxTop = top->resolveZoom(zoom);
    if (auto bottom = internalPadding.bottom().tryFixed())
        paddingBoxBottom = bottom->resolveZoom(zoom);
    if (auto left = internalPadding.left().tryFixed())
        paddingBoxLeft = left->resolveZoom(zoom);
    if (auto right = internalPadding.right().tryFixed())
        paddingBoxRight = right->resolveZoom(zoom);

    LayoutRect clipRect(additionalOffset.x() + borderLeft() + paddingLeft() + paddingBoxLeft,
        additionalOffset.y() + borderTop() + paddingTop() + paddingBoxTop,
        contentBoxWidth() - paddingBoxLeft - paddingBoxRight,
        contentBoxHeight() - paddingBoxTop - paddingBoxBottom);
    return clipRect;
}

LayoutUnit RenderMenuList::lineLogicalHeightWithInternalPadding() const
{
    CheckedRef style = this->style();
    auto height = lineHeight();
    auto internalPadding = theme().popupInternalPaddingBox(style, documentState().deviceScaleFactor);
    if (auto before = internalPadding.before(writingMode()).tryFixed())
        height += LayoutUnit(before->resolveZoom(style->usedZoomForLength()));
    if (auto after = internalPadding.after(writingMode()).tryFixed())
        height += LayoutUnit(after->resolveZoom(style->usedZoomForLength()));
    return height;
}

std::pair<LayoutUnit, LayoutUnit> RenderMenuList::computeIntrinsicLogicalWidths() const
{
    ASSERT(selectStateIsCurrent());

    if (style().fieldSizing() == FieldSizing::Content)
        return RenderBlockFlow::computeIntrinsicLogicalWidths();

    CheckedRef style = this->style();
    auto minimumSize = LayoutUnit { theme().minimumMenuListSize(style) };
    auto maxLogicalWidth = std::max(LayoutUnit { shouldApplySizeContainment() ? m_widthWithoutOptions : m_optionsWidth }, minimumSize);

    auto internalPadding = theme().popupInternalPaddingBox(style, documentState().deviceScaleFactor);
    if (auto start = internalPadding.start(writingMode()).tryFixed())
        maxLogicalWidth += LayoutUnit(start->resolveZoom(style->usedZoomForLength()));
    if (auto end = internalPadding.end(writingMode()).tryFixed())
        maxLogicalWidth += LayoutUnit(end->resolveZoom(style->usedZoomForLength()));

    if (shouldApplySizeOrInlineSizeContainment()) {
        if (auto logicalWidth = explicitIntrinsicInnerLogicalWidth())
            maxLogicalWidth = logicalWidth.value();
    }

    auto& logicalWidth = style->logicalWidth();
    auto minLogicalWidth = LayoutUnit { };
    if (logicalWidth.isCalculated())
        minLogicalWidth = std::max(0_lu, Style::evaluate<LayoutUnit>(logicalWidth, 0_lu, style->usedZoomForLength()));
    else if (!logicalWidth.isPercent())
        minLogicalWidth = maxLogicalWidth;

    return { minLogicalWidth, maxLogicalWidth };
}

std::pair<LayoutUnit, LayoutUnit> RenderMenuList::computeIntrinsicLogicalWidthContributions()
{
    if (style().fieldSizing() == FieldSizing::Content)
        return RenderBlockFlow::computeIntrinsicLogicalWidthContributions();

    if (auto fixedLogicalWidth = style().logicalWidth().tryFixed(); fixedLogicalWidth && fixedLogicalWidth->isPositive()) {
        auto logicalWidth = adjustContentBoxLogicalWidthForBoxSizing(style().logicalWidth(), LayoutUnit { fixedLogicalWidth->resolveZoom(style().usedZoomForLength()) }, 0_lu);
        return { logicalWidth, logicalWidth };
    }

    auto [minContentLogicalWidth, maxContentLogicalWidth] = computeIntrinsicLogicalWidths();
    auto& logicalWidth = style().logicalWidth();
    if (logicalWidth.isCalcSize() && (logicalWidth.isMinContent() || logicalWidth.isMaxContent())) {
        // A calc-size() contributes the result of its calculation, not the size of its basis.
        auto keywordLogicalWidth = logicalWidth.isMaxContent() ? maxContentLogicalWidth : minContentLogicalWidth;
        auto calcSizeLogicalWidth = resolveCalcSizeLogicalWidth(logicalWidth.calcSize(), keywordLogicalWidth, 0_lu);
        return { calcSizeLogicalWidth, calcSizeLogicalWidth };
    }
    return { minContentLogicalWidth, maxContentLogicalWidth };
}


#if PLATFORM(WIN)
const int endOfLinePadding = 2;

LayoutUnit RenderMenuList::clientPaddingLeft() const
{
    if ((style().usedAppearance() == StyleAppearance::Menulist || style().usedAppearance() == StyleAppearance::MenulistButton) && writingMode().isBidiRTL()) {
        // For these appearance values, the theme applies padding to leave room for the
        // drop-down button. But leaving room for the button inside the popup menu itself
        // looks strange, so we return a small default padding to avoid having a large empty
        // space appear on the side of the popup menu.
        return endOfLinePadding;
    }
    // If the appearance isn't MenulistPart, then the select is styled (non-native), so
    // we want to return the user specified padding.
    return paddingLeft();
}

LayoutUnit RenderMenuList::clientPaddingRight() const
{
    if ((style().usedAppearance() == StyleAppearance::Menulist || style().usedAppearance() == StyleAppearance::MenulistButton) && style().writingMode().isBidiLTR())
        return endOfLinePadding;

    return paddingRight();
}
#endif

}
