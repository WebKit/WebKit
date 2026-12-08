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

#pragma once

#include <WebCore/LayoutRoundedRect.h>
#include <WebCore/RenderObjectDocument.h>
#include <WebCore/RenderObjectStyle.h>
#include <WebCore/StyleComputedStyle+GettersInlines.h>
#include <WebCore/StylePrimitiveNumericTypes+Evaluation.h>
#include <WebCore/UsedStyleProperties.h>

namespace WebCore {

// A lightweight, non-owning view of a renderer's used values, as defined by CSS Cascade &
// Inheritance: the computed value with any remaining layout-time calculations completed. It wraps
// a renderer and a style the renderer has or would have, available via computedStyle().
//
// Getters mirror the Style::ComputedStyle getter names but return used values. Properties opt in
// via the `used` codegen property in CSSProperties.json (see UsedStyleProperties). Used
// values needing bespoke logic (float/clear) are hand-written here.
class UsedStyle final : public UsedStyleProperties {
public:
    explicit UsedStyle(const RenderObject& renderer LIFETIME_BOUND)
        : UsedStyleProperties(renderer, renderer.style())
    {
    }

    // The style must be one the renderer has or would have: its own, one of its non-box pseudo-element
    // styles, or a candidate style being evaluated for it, such as a position-try option.
    UsedStyle(const RenderObject& renderer LIFETIME_BOUND, const Style::ComputedStyle& computedStyle LIFETIME_BOUND)
        : UsedStyleProperties(renderer, computedStyle)
    {
    }

    // Used values that need bespoke logic, defined out-of-line in UsedStyle.cpp.
    // float/clear map logical and writing-mode-relative values to physical
    // left/right using the containing block's writing mode.
    UsedFloat floating() const;
    UsedClear clear() const;

    // Evaluates a length, or a length-percentage against the reference, with the box's zoom.
    template<typename T = LayoutUnit, typename Value> T evaluateLength(const Value& value) const { return Style::evaluate<T>(value, computedStyle().usedZoomForLength()); }
    template<typename T = LayoutUnit, typename Value, typename Reference> T evaluateLength(const Value& value, const Reference& reference) const { return Style::evaluate<T>(value, reference, computedStyle().usedZoomForLength()); }

    inline UsedVisibility visibility() const;
    // The visibility seen by script. The user's visibility adjustment is not observable to the page.
    inline UsedVisibility scriptObservableVisibility() const;

    // The box's own border widths, zoomed and snapped to device pixels. Formatting-context
    // adjustments, like collapsed table borders, are applied by RenderBoxModelObject::borderTop()
    // and friends.
    template<typename T = LayoutUnit> RectEdges<T> borderWidths() const;
    LayoutUnit borderTopWidth() const { return computedStyle().hasZeroEffectiveBorderWidths() ? 0_lu : evaluateZoomed<LayoutUnit>(Style::effectiveBorderWidths(computedStyle()).top()); }
    LayoutUnit borderRightWidth() const { return computedStyle().hasZeroEffectiveBorderWidths() ? 0_lu : evaluateZoomed<LayoutUnit>(Style::effectiveBorderWidths(computedStyle()).right()); }
    LayoutUnit borderBottomWidth() const { return computedStyle().hasZeroEffectiveBorderWidths() ? 0_lu : evaluateZoomed<LayoutUnit>(Style::effectiveBorderWidths(computedStyle()).bottom()); }
    LayoutUnit borderLeftWidth() const { return computedStyle().hasZeroEffectiveBorderWidths() ? 0_lu : evaluateZoomed<LayoutUnit>(Style::effectiveBorderWidths(computedStyle()).left()); }
    LayoutUnit borderWidthStart() const { return computedStyle().hasZeroEffectiveBorderWidths() ? 0_lu : evaluateZoomed<LayoutUnit>(Style::effectiveBorderWidths(computedStyle()).start(computedStyle().writingMode())); }
    LayoutUnit borderWidthEnd() const { return computedStyle().hasZeroEffectiveBorderWidths() ? 0_lu : evaluateZoomed<LayoutUnit>(Style::effectiveBorderWidths(computedStyle()).end(computedStyle().writingMode())); }
    LayoutUnit borderWidthBefore() const { return computedStyle().hasZeroEffectiveBorderWidths() ? 0_lu : evaluateZoomed<LayoutUnit>(Style::effectiveBorderWidths(computedStyle()).before(computedStyle().writingMode())); }
    LayoutUnit borderWidthAfter() const { return computedStyle().hasZeroEffectiveBorderWidths() ? 0_lu : evaluateZoomed<LayoutUnit>(Style::effectiveBorderWidths(computedStyle()).after(computedStyle().writingMode())); }

    // https://drafts.csswg.org/css-borders-4/#border-shape-radius-interaction
    // The border radii are ignored, as if they were 0, when border-shape is not none.
    bool hasBorderRadius() const { return computedStyle().border().hasBorderRadius() && !computedStyle().hasBorderShape(); }
    bool hasBorderRadiusOrBorderShape() const { return computedStyle().border().hasBorderRadius() || computedStyle().hasBorderShape(); }
    LayoutRoundedRectRadii borderRadii(const LayoutSize& borderBoxSize) const { return !computedStyle().hasBorderShape() ? Style::evaluate<LayoutRoundedRectRadii>(computedStyle().borderRadii(), borderRadiusReferenceSize(borderBoxSize), computedStyle().usedZoomForLength()) : LayoutRoundedRectRadii { }; }
    LayoutSize borderTopLeftRadius(const LayoutSize& borderBoxSize) const { return !computedStyle().hasBorderShape() ? Style::evaluate<LayoutSize>(computedStyle().borderTopLeftRadius(), borderRadiusReferenceSize(borderBoxSize), computedStyle().usedZoomForLength()) : LayoutSize { }; }
    LayoutSize borderTopRightRadius(const LayoutSize& borderBoxSize) const { return !computedStyle().hasBorderShape() ? Style::evaluate<LayoutSize>(computedStyle().borderTopRightRadius(), borderRadiusReferenceSize(borderBoxSize), computedStyle().usedZoomForLength()) : LayoutSize { }; }
    LayoutSize borderBottomLeftRadius(const LayoutSize& borderBoxSize) const { return !computedStyle().hasBorderShape() ? Style::evaluate<LayoutSize>(computedStyle().borderBottomLeftRadius(), borderRadiusReferenceSize(borderBoxSize), computedStyle().usedZoomForLength()) : LayoutSize { }; }
    LayoutSize borderBottomRightRadius(const LayoutSize& borderBoxSize) const { return !computedStyle().hasBorderShape() ? Style::evaluate<LayoutSize>(computedStyle().borderBottomRightRadius(), borderRadiusReferenceSize(borderBoxSize), computedStyle().usedZoomForLength()) : LayoutSize { }; }

    // Zoomed and snapped to device pixels, like the border widths.
    template<typename T = LayoutUnit> T outlineWidth() const { return evaluateZoomed<T>(Style::effectiveOutlineWidth(computedStyle())); }
    template<typename T = LayoutUnit> T outlineOffset() const { return evaluateZoomed<T>(Style::effectiveOutlineOffset(computedStyle())); }
    // How far the outline reaches outside the border box.
    float outlineSize() const { return Style::effectiveOutlineSize(computedStyle(), computedStyle().usedZoomForLength(), deviceScaleFactor()); }
    template<typename T = LayoutUnit> T columnRuleWidth() const { return evaluateZoomed<T>(Style::effectiveColumnRuleWidth(computedStyle())); }

private:
    NODELETE float deviceScaleFactor() const { return m_renderer->document().deviceScaleFactor(); }
    template<typename T, typename Value> T evaluateZoomed(const Value& value) const
    {
        // Zero snaps to zero, so skip fetching the device scale factor.
        if (value.isZero())
            return { };
        return Style::evaluate<T>(value, computedStyle().usedZoomForLength(), deviceScaleFactor());
    }

    LayoutSize borderRadiusReferenceSize(const LayoutSize& borderBoxSize) const
    {
        if (computedStyle().borderRadiusPercentageBasis() == BorderRadiusPercentageBasis::Normal)
            return borderBoxSize;
        auto blockSize = computedStyle().writingMode().isHorizontal() ? borderBoxSize.height() : borderBoxSize.width();
        return { blockSize, blockSize };
    }
};

template<typename T> RectEdges<T> UsedStyle::borderWidths() const
{
    if (computedStyle().hasZeroEffectiveBorderWidths())
        return { };
    return RectEdges<T>::map(Style::effectiveBorderWidths(computedStyle()), [&](const auto& width) {
        return evaluateZoomed<T>(width);
    });
}

inline UsedVisibility UsedStyle::visibility() const
{
    if (computedStyle().isHiddenByVisibilityAdjustment()) [[unlikely]]
        return UsedVisibility::Hidden;
    return scriptObservableVisibility();
}

inline UsedVisibility UsedStyle::scriptObservableVisibility() const
{
    // Text is hidden with its parent.
    const RenderObject& renderer = m_renderer;
    auto& element = renderer.isRenderElement() ? uncheckedDowncast<RenderElement>(renderer) : *renderer.parent();
    if (element.isForceHiddenByLineClamp() || computedStyle().isForceHiddenByPositionVisibility()) [[unlikely]]
        return UsedVisibility::Hidden;
    return computedStyle().visibility() == Visibility::Visible ? UsedVisibility::Visible : UsedVisibility::Hidden;
}

} // namespace WebCore
