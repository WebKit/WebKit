/*
 * Copyright (C) 2006-2024 Apple Inc. All rights reserved.
 * Copyright (C) 2014 Google Inc. All rights reserved.
 *               2009 Torch Mobile Inc. All rights reserved. (http://www.torchmobile.com/)
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions
 * are met:
 *
 * 1.  Redistributions of source code must retain the above copyright
 *     notice, this list of conditions and the following disclaimer. 
 * 2.  Redistributions in binary form must reproduce the above copyright
 *     notice, this list of conditions and the following disclaimer in the
 *     documentation and/or other materials provided with the distribution. 
 * 3.  Neither the name of Apple Inc. ("Apple") nor the names of
 *     its contributors may be used to endorse or promote products derived
 *     from this software without specific prior written permission. 
 *
 * THIS SOFTWARE IS PROVIDED BY APPLE AND ITS CONTRIBUTORS "AS IS" AND ANY
 * EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED
 * WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
 * DISCLAIMED. IN NO EVENT SHALL APPLE OR ITS CONTRIBUTORS BE LIABLE FOR ANY
 * DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES
 * (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES;
 * LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND
 * ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF
 * THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

#include "config.h"
#include "RenderListBox.h"

#include "HTMLSelectElement.h"
#include "RenderBoxInlines.h"
#include "RenderElementStyleInlines.h"
#include "RenderFlexibleBox.h"
#include "RenderObjectInlines.h"
#include "RenderTreeUpdaterElementState.h"
#include "StylePrimitiveNumericTypes+Evaluation.h"
#include <wtf/TZoneMallocInlines.h>

namespace WebCore {

WTF_MAKE_TZONE_ALLOCATED_IMPL(RenderListBox);

// Default size when the multiple attribute is present but size attribute is absent.
static constexpr unsigned defaultSize = 4;

RenderListBox::RenderListBox(HTMLSelectElement& element, UniqueRef<Style::ComputedStyle>&& style)
    : RenderBlockFlow(Type::ListBox, element, WTF::move(style))
{
}

RenderListBox::~RenderListBox() = default;

NODELETE HTMLSelectElement& RenderListBox::selectElement() const
{
    return downcast<HTMLSelectElement>(nodeForNonAnonymous());
}

void RenderListBox::setSelectState(SelectState&& state)
{
    if (m_selectState == state)
        return;
    m_selectState = WTF::move(state);
    if (parent())
        setNeedsLayout();
}

#if ASSERT_ENABLED
bool RenderListBox::selectStateIsCurrent() const
{
    return RenderTreeUpdater::ElementState::listBoxSelectStateIsCurrent(*this);
}
#endif

std::pair<LayoutUnit, LayoutUnit> RenderListBox::computeIntrinsicLogicalWidths() const
{
    auto [minLogicalWidth, maxLogicalWidth] = RenderBlockFlow::computeIntrinsicLogicalWidths();

    // Like other form controls, a list box does not wrap its options, and can shrink to nothing when its width is a percentage.
    auto& logicalWidth = style().logicalWidth();
    if (logicalWidth.isCalculated())
        minLogicalWidth = std::max(0_lu, Style::evaluate<LayoutUnit>(logicalWidth, 0_lu, style().usedZoomForLength())) + intrinsicScrollbarLogicalWidthIncludingGutter();
    else if (logicalWidth.isPercent())
        minLogicalWidth = intrinsicScrollbarLogicalWidthIncludingGutter();
    else
        minLogicalWidth = maxLogicalWidth;
    return { minLogicalWidth, maxLogicalWidth };
}

std::optional<LayoutUnit> RenderListBox::rowsLogicalHeight() const
{
    // With field-sizing: content, the list box is as tall as its options.
    if (style().fieldSizing() == FieldSizing::Content)
        return { };

    ASSERT(selectStateIsCurrent());
    unsigned rows = m_selectState.size >= 1 ? m_selectState.size : defaultSize;
    // This has to match the size of a row in the user agent style sheet: a line of the normal height in whole pixels, and a pixel of spacing.
    auto rowLogicalHeight = LayoutUnit { std::round(style().metricsOfPrimaryFont().lineSpacing()) } + 1;
    return rowLogicalHeight * rows;
}

RenderBox::LogicalExtentComputedValues RenderListBox::computeLogicalHeight(LayoutUnit logicalHeight, LayoutUnit logicalTop) const
{
    // The rows do not depend on the options, so size containment only replaces them with an explicit height.
    auto rowsHeight = rowsLogicalHeight();
    if (!rowsHeight || (shouldApplySizeContainment() && explicitIntrinsicInnerLogicalHeight()))
        return RenderBlockFlow::computeLogicalHeight(logicalHeight, logicalTop);

    if (CheckedPtr flexContainer = dynamicDowncast<RenderFlexibleBox>(parent()))
        flexContainer->setFlexItemContentLogicalHeightFromLayout(*this, *rowsHeight);
    return RenderBlockFlow::computeLogicalHeight(*rowsHeight + borderAndPaddingLogicalHeight() + scrollbarLogicalHeight(), logicalTop);
}

} // namespace WebCore
