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

#include "StyleDifference.h"
#include <wtf/CheckedPtr.h>
#include <wtf/CheckedRef.h>

namespace WebCore {

class RenderElement;
class RenderText;

namespace Style {
class ComputedStyle;
class Image;
struct ShapeOutside;
}

class StyleChangeInvalidation {
public:
    StyleChangeInvalidation(RenderElement&, Style::Difference);

    void invalidateBeforeChange(const Style::ComputedStyle& newStyle);
    void invalidateAfterChange(const Style::ComputedStyle* oldStyle);

    static void invalidateTextAfterChange(RenderText&, Style::Difference, const Style::ComputedStyle* oldStyle);

private:
    void invalidateCanvasBackground(const Style::ComputedStyle& newStyle);
    void invalidateLineLayout(const Style::ComputedStyle& newStyle);
    void invalidateContainingBlockForPositionChange(const Style::ComputedStyle& oldStyle, const Style::ComputedStyle& newStyle);
    void invalidateOutOfFlowDescendants(const Style::ComputedStyle& oldStyle, const Style::ComputedStyle& newStyle);
    void clearClipRects(const Style::ComputedStyle& oldStyle, const Style::ComputedStyle& newStyle);
    void dirtyVisibleContentStatus(const Style::ComputedStyle& oldStyle, const Style::ComputedStyle& newStyle);
    void invalidateEventRegion(const Style::ComputedStyle& oldStyle, const Style::ComputedStyle& newStyle);
    void invalidateEnclosingFragmentedFlowInfo(const Style::ComputedStyle& oldStyle, const Style::ComputedStyle& newStyle);

    void updateRenderer(const Style::ComputedStyle* oldStyle);
    void updateChildren(const Style::ComputedStyle* oldStyle);
    void invalidateDependents(const Style::ComputedStyle* oldStyle);

    void initializeLoadedImage(const Style::ComputedStyle* oldStyle);
    void invalidateLayoutForStyleDifference(const Style::ComputedStyle* oldStyle);
    void updateLayer(const Style::ComputedStyle* oldStyle);
    void updateOutlineAuto(const Style::ComputedStyle* oldStyle);
    void removePercentHeightDescendantAndMarkStaticPosition(const Style::ComputedStyle* oldStyle);
    void invalidateSVGCachedGeometry(const Style::ComputedStyle* oldStyle);
    void updateControlPart();
#if ENABLE(SMART_IMAGE_RESIZER)
    void invalidateSmartImageResizer(const Style::ComputedStyle* oldStyle);
#endif
    void updateShapeOutside(const Style::ComputedStyle* oldStyle);
#if ENABLE(SPATIAL_PORTAL)
    void updateSpatialPortal(const Style::ComputedStyle* oldStyle);
#endif
    void updateImageAltTextSize();
    void updateTableLayout(const Style::ComputedStyle* oldStyle);
    void updateMenuListOptionsWidth(const Style::ComputedStyle* oldStyle);
    void updateListBoxOptionsWidth(const Style::ComputedStyle* oldStyle);
    void updateViewForWritingModeChange(const Style::ComputedStyle* oldStyle);
#if ENABLE(MATHML)
    void invalidateMathMLGlyphs(const Style::ComputedStyle* oldStyle);
#endif

    void invalidateTextControlInnerRenderers();
    void restyleAnonymousChildren(const Style::ComputedStyle* oldStyle);

    void invalidateLayout(const Style::ComputedStyle* oldStyle);
    void updateRegistrations(const Style::ComputedStyle* oldStyle);
    void invalidateSVGResources(const Style::ComputedStyle* oldStyle);
    void updateScrollbars(const Style::ComputedStyle* oldStyle);
    void notifyViewOfRootOrBodyStyleChange(const Style::ComputedStyle* oldStyle);
    void updateWidget(const Style::ComputedStyle* oldStyle);
    void notifyElement(const Style::ComputedStyle* oldStyle);
    void invalidateQuotesAndCounters(const Style::ComputedStyle* oldStyle);
    void invalidateScrollAnchoring(const Style::ComputedStyle* oldStyle);
    void invalidateAncestorBackgroundObscuration();
    void notifyAccessibilityOfInertOrVisibilityChange(const Style::ComputedStyle* oldStyle);
    void notifyTextManipulationController();
    void invalidateRenderingDependentRegions(const Style::ComputedStyle* oldStyle);
#if !PLATFORM(IOS_FAMILY)
    void scheduleCursorUpdate(const Style::ComputedStyle* oldStyle);
#endif
    void updateImageClients(const Style::ComputedStyle* oldStyle);

    template<typename FillLayers> void updateFillImages(const FillLayers* oldLayers, const FillLayers* newLayers);
    void updateImage(Style::Image* oldImage, Style::Image* newImage);
    void updateShapeImage(const Style::ShapeOutside* oldShapeValue, const Style::ShapeOutside* newShapeValue);

    const CheckedRef<RenderElement> m_renderer;
    const Style::Difference m_diff;
};

} // namespace WebCore
