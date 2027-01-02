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
#include <wtf/CheckedRef.h>

namespace WebCore {

class RenderElement;
class RenderText;

namespace Style {
class ComputedStyle;
class Image;
}

class StyleChangeInvalidation {
public:
    StyleChangeInvalidation(RenderElement&, Style::Difference);

    void updateForInitialStyle();

    void invalidateBeforeChange(const Style::ComputedStyle& newStyle);
    void invalidateAfterChange(const Style::ComputedStyle& oldStyle);

    static void updateTextForInitialStyle(RenderText&);
    static void invalidateTextAfterChange(RenderText&, Style::Difference, const Style::ComputedStyle& oldStyle);

private:
    void invalidateAsOutOfFlowOrFloatingBoxBeforeChange(const Style::ComputedStyle& oldStyle, const Style::ComputedStyle& newStyle);
    void invalidateAsFlexItemBeforeChange(const Style::ComputedStyle& oldStyle, const Style::ComputedStyle& newStyle);
    void invalidateAsInlineLevelBoxBeforeChange(const Style::ComputedStyle& newStyle);
    void invalidateAsBlockLevelBoxBeforeChange(const Style::ComputedStyle& newStyle);
    void notifyLineLayout(const Style::ComputedStyle& newStyle);
    void invalidateAsInlineFormattingContextRootBeforeChange(const Style::ComputedStyle& newStyle);
    void invalidateContainingBlockForPositionChange(const Style::ComputedStyle& oldStyle, const Style::ComputedStyle& newStyle);
    void invalidateAsContainingBlockBeforeChange(const Style::ComputedStyle& oldStyle, const Style::ComputedStyle& newStyle);
    void invalidateLayersBeforeChange(const Style::ComputedStyle& oldStyle, const Style::ComputedStyle& newStyle);
    void invalidateEnclosingFragmentedFlowInfo(const Style::ComputedStyle& oldStyle, const Style::ComputedStyle& newStyle);

    void invalidateEnclosingScrollContainerAfterChange(const Style::ComputedStyle& oldStyle);
    void invalidateCountersAndQuotesAfterChange(const Style::ComputedStyle& oldStyle);
    void invalidateViewAfterChange(const Style::ComputedStyle& oldStyle);
    void updateReferencedResourcesAfterChange(const Style::ComputedStyle& oldStyle);
    void notifyObserversAfterChange(const Style::ComputedStyle& oldStyle);
    void invalidateNaturalSize(const Style::ComputedStyle& oldStyle, bool objectViewBoxChanged);

    void updateLayerForInitialStyle();
    void invalidateLayersAfterChange(const Style::ComputedStyle& oldStyle);
    void updateOutlineAutoAfterChange(const Style::ComputedStyle& oldStyle);
    void removePercentHeightDescendantAndMarkStaticPositionAfterChange(const Style::ComputedStyle& oldStyle);
    void invalidateAsSVGRendererAfterChange(const Style::ComputedStyle& oldStyle);
    void invalidateCachedSVGTransformOrigin(const Style::ComputedStyle& oldStyle);
    void markLegacySVGGeometryForLayout(const Style::ComputedStyle& oldStyle);
    void updateLegacySVGRootBoxDecorations();
    void markSVGShapeForUpdate();
    void repaintForSVGVisualOverflowChange(const Style::ComputedStyle& oldStyle);
    void invalidateNativeAppearance();
#if ENABLE(ADAPTIVE_DARK_MODE)
    void invalidateSmartImageResizer(const Style::ComputedStyle* oldStyle);
#endif
    void updateShapeOutside(const Style::ComputedStyle* oldStyle);
#if ENABLE(SPATIAL_PORTAL)
    void scheduleSpatialPortalAnchorUpdate(const Style::ComputedStyle& oldStyle);
    void notifySpatialPortal(const Style::ComputedStyle& oldStyle);
#endif
    void updateTableLayout(const Style::ComputedStyle* oldStyle);
    void updateMenuListOptionsWidth(const Style::ComputedStyle* oldStyle);
    void updateListBoxOptionsWidth(const Style::ComputedStyle* oldStyle);
    void invalidateAsInitialContainingBlockAfterChange(const Style::ComputedStyle& oldStyle);

    void invalidateFormControlInnerContentAfterChange(const Style::ComputedStyle& oldStyle);
    void updateTextControlInnerElements();
    void restyleAnonymousChildrenAfterChange(const Style::ComputedStyle& oldStyle);

    void invalidateEnclosingScrollSnapContainer(const Style::ComputedStyle& oldStyle);
    void invalidateReplacedContentAfterChange(const Style::ComputedStyle& oldStyle);
    void invalidateNaturalSizeForZoomChange(const Style::ComputedStyle* oldStyle);
#if ENABLE(MATHML)
    void invalidateMathMLContent(const Style::ComputedStyle* oldStyle);
#endif
    void invalidateAsOutOfFlowOrFloatingBoxAfterChange(const Style::ComputedStyle& oldStyle);
    void invalidateAsFlexItemAfterChange(const Style::ComputedStyle& oldStyle);
    void invalidateAsGridItemAfterChange(const Style::ComputedStyle& oldStyle);
    void invalidateAsTablePartAfterChange(const Style::ComputedStyle& oldStyle);
    void invalidateAsBlockLevelBoxAfterChange(const Style::ComputedStyle& oldStyle);
    void invalidateAsContainingBlockAfterChange(const Style::ComputedStyle& oldStyle);
    void invalidateAsInlineFormattingContextRootAfterChange(const Style::ComputedStyle& oldStyle);
    void invalidateAsFlexFormattingContextRootAfterChange(const Style::ComputedStyle& oldStyle);
    void invalidateAsTableFormattingContextRootAfterChange(const Style::ComputedStyle& oldStyle);
    void invalidateFloatsIfFloatPropagationWasLost(const Style::ComputedStyle& oldStyle);
    void invalidateAsGridFormattingContextRootAfterChange(const Style::ComputedStyle& oldStyle);
    void markTableCellsForCollapsedBorderChange(const Style::ComputedStyle& oldStyle);
    void invalidateAsListItemAfterChange(const Style::ComputedStyle& oldStyle);
    void updateContentVisibilityDocumentState(const Style::ComputedStyle& oldStyle);
    void updateViewRegistrations(const Style::ComputedStyle* oldStyle);
    void invalidateSVGResourceDependentsAfterChange(const Style::ComputedStyle& oldStyle);
    void invalidateReferencingTextPathsAfterChange();
    void invalidateAsScrollContainerAfterChange(const Style::ComputedStyle& oldStyle);
    void invalidateAsScrollbarPartAfterChange();
    void updateWidget(const Style::ComputedStyle& oldStyle);
    void notifyElement(const Style::ComputedStyle& oldStyle);
    void notifyFilterPrimitiveElement(const Style::ComputedStyle& oldStyle);
    void invalidateScrollAnchoring(const Style::ComputedStyle& oldStyle);
    void invalidateAncestorBackgroundObscurationAfterChange();
    void notifyAccessibilityOfInertOrVisibilityChange(const Style::ComputedStyle& oldStyle);
    void notifyTextManipulationController();
#if ENABLE(IOS_TOUCH_EVENTS) || PLATFORM(IOS_FAMILY)
    void invalidateRenderingDependentRegions(const Style::ComputedStyle& oldStyle);
#endif
#if !PLATFORM(IOS_FAMILY)
    void scheduleCursorUpdate(const Style::ComputedStyle& oldStyle);
#endif
    void updateImageClients(const Style::ComputedStyle* oldStyle);

    template<typename FillLayers> void updateFillImages(const FillLayers* oldLayers, const FillLayers* newLayers);
    void updateImage(Style::Image* oldImage, Style::Image* newImage);

    const CheckedRef<RenderElement> m_renderer;
    const Style::Difference m_diff;
};

} // namespace WebCore
