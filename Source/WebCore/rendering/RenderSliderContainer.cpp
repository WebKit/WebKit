/*
 * Copyright (C) 2006-2026 Apple Inc. All rights reserved.
 * Copyright (C) 2010 Google Inc. All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions are
 * met:
 *
 *     * Redistributions of source code must retain the above copyright
 * notice, this list of conditions and the following disclaimer.
 *     * Redistributions in binary form must reproduce the above
 * copyright notice, this list of conditions and the following disclaimer
 * in the documentation and/or other materials provided with the
 * distribution.
 *     * Neither the name of Google Inc. nor the names of its
 * contributors may be used to endorse or promote products derived from
 * this software without specific prior written permission.
 *
 * THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS
 * "AS IS" AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT
 * LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR
 * A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT
 * OWNER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL,
 * SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT
 * LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE,
 * DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY
 * THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
 * OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

#include "config.h"
#include "RenderSliderContainer.h"

#include "ContainerNodeInlines.h"
#include "Decimal.h"
#include "HTMLInputElement.h"
#include "HTMLParserIdioms.h"
#include "RenderBoxInlines.h"
#include "RenderObjectInlines.h"
#include "RenderSlider.h"
#include "RenderTheme.h"
#include "ShadowRoot.h"
#include "SliderThumbElement.h"
#include "StepRange.h"
#include "StyleComputedStyle+GettersInlines.h"
#include <wtf/TZoneMallocInlines.h>

namespace WebCore {

WTF_MAKE_TZONE_ALLOCATED_IMPL(RenderSliderContainer);

inline static Decimal sliderPosition(HTMLInputElement& element)
{
    const StepRange stepRange(element.createStepRange(AnyStepHandling::Reject));
    const Decimal oldValue = parseToDecimalForNumberType(element.value().get(), stepRange.defaultValue());
    return stepRange.proportionFromValue(stepRange.clampValue(oldValue));
}

RenderSliderContainer::RenderSliderContainer(SliderContainerElement& element, UniqueRef<Style::ComputedStyle>&& style)
    : RenderFlexibleBox(Type::SliderContainer, element, WTF::move(style))
{
}

RenderSliderContainer::~RenderSliderContainer() = default;

NODELETE bool RenderSliderContainer::hasVerticalAppearance(const Style::ComputedStyle& inputStyle)
{
    return !inputStyle.writingMode().isHorizontal() || inputStyle.usedAppearance() == StyleAppearance::SliderVertical;
}

RenderBox::LogicalExtentComputedValues RenderSliderContainer::computeLogicalHeight(LayoutUnit logicalHeight, LayoutUnit logicalTop) const
{
    ASSERT(element()->shadowHost());
    Ref input = downcast<HTMLInputElement>(*element()->shadowHost());
    CheckedRef inputRenderer = *input->renderer();
    bool isVertical = hasVerticalAppearance(inputRenderer->style());

    if (inputRenderer->isRenderSlider() && !isVertical && input->hasDataList()) {
        int offsetFromCenter = theme().sliderTickOffsetFromTrackCenter();
        LayoutUnit trackHeight;
        if (offsetFromCenter < 0)
            trackHeight = -2 * offsetFromCenter;
        else {
            int tickLength = theme().sliderTickSize().height();
            trackHeight = 2 * (offsetFromCenter + tickLength);
        }
        float zoomFactor = style().usedZoom();
        if (zoomFactor != 1.0)
            trackHeight *= zoomFactor;

        return RenderBox::computeLogicalHeight(trackHeight, logicalTop);
    }
    if (isVertical && writingMode().isHorizontal())
        logicalHeight = RenderSlider::defaultTrackLength;
    return RenderBox::computeLogicalHeight(logicalHeight, logicalTop);
}

void RenderSliderContainer::layout()
{
    ASSERT(element()->shadowHost());
    Ref input = downcast<HTMLInputElement>(*element()->shadowHost());
    bool isVertical = hasVerticalAppearance(input->renderer()->style());

    CheckedPtr thumb = input->sliderThumbElement() ? input->sliderThumbElement()->renderBox() : nullptr;
    CheckedPtr track = input->sliderTrackElement() ? input->sliderTrackElement()->renderBox() : nullptr;
    // Force a layout to reset the position of the thumb so the code below doesn't move the thumb to the wrong place.
    // FIXME: Make a custom Render class for the track and move the thumb positioning code there.
    if (track)
        track->setChildNeedsLayout(MarkingBehavior::OnlyThis);

    RenderFlexibleBox::layout();

    // These should always exist, unless someone mutates the shadow DOM (e.g., in the inspector).
    if (!thumb || !track)
        return;

    double percentageOffset = sliderPosition(input).toDouble();
    LayoutUnit availableExtent = isVertical ? track->contentBoxHeight() : track->contentBoxWidth();
    availableExtent -= isVertical ? thumb->borderBoxHeight() : thumb->borderBoxWidth();
    LayoutUnit offset { percentageOffset * availableExtent };
    LayoutPoint thumbLocation = thumb->location();
    if (isVertical) {
        // appearance: slider-vertical in horizontal writing mode.
        if (writingMode().isHorizontal())
            thumbLocation.setY(thumbLocation.y() + track->contentBoxHeight() - thumb->borderBoxHeight() - offset);
        else {
            if (writingMode().isInlineTopToBottom())
                thumbLocation.setY(thumbLocation.y() + offset);
            else
                thumbLocation.setY(thumbLocation.y() - offset);
        }
    } else {
        if (writingMode().isInlineLeftToRight())
            thumbLocation.setX(thumbLocation.x() + offset);
        else
            thumbLocation.setX(thumbLocation.x() - offset);
    }
    thumb->setLocation(thumbLocation);
    track->repaint();
    thumb->repaint();
}

} // namespace WebCore
