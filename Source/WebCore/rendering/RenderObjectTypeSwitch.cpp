/*
 * Copyright (C) 2026 Sam Weinig. All rights reserved.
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
#include "RenderObjectTypeSwitch.h"

#include "LegacyRenderSVGContainer.h"
#include "LegacyRenderSVGEllipse.h"
#include "LegacyRenderSVGForeignObject.h"
#include "LegacyRenderSVGHiddenContainer.h"
#include "LegacyRenderSVGImage.h"
#include "LegacyRenderSVGModelObject.h"
#include "LegacyRenderSVGPath.h"
#include "LegacyRenderSVGRect.h"
#include "LegacyRenderSVGResourceClipper.h"
#include "LegacyRenderSVGResourceContainer.h"
#include "LegacyRenderSVGResourceFEImage.h"
#include "LegacyRenderSVGResourceFilter.h"
#include "LegacyRenderSVGResourceFilterPrimitive.h"
#include "LegacyRenderSVGResourceGradient.h"
#include "LegacyRenderSVGResourceLinearGradient.h"
#include "LegacyRenderSVGResourceMarker.h"
#include "LegacyRenderSVGResourceMasker.h"
#include "LegacyRenderSVGResourcePattern.h"
#include "LegacyRenderSVGResourceRadialGradient.h"
#include "LegacyRenderSVGRoot.h"
#include "LegacyRenderSVGShape.h"
#include "LegacyRenderSVGTransformableContainer.h"
#include "LegacyRenderSVGViewportContainer.h"
#if ENABLE(ATTACHMENT_ELEMENT)
#include "RenderAttachment.h"
#endif
#include "RenderBlock.h"
#include "RenderBlockFlow.h"
#include "RenderBox.h"
#include "RenderBoxModelObject.h"
#include "RenderButton.h"
#include "RenderCounter.h"
#include "RenderDeprecatedFlexibleBox.h"
#include "RenderElement.h"
#include "RenderEmbeddedObject.h"
#include "RenderFileUploadControl.h"
#include "RenderFlexibleBox.h"
#include "RenderFragmentContainer.h"
#include "RenderFragmentedFlow.h"
#include "RenderFrame.h"
#include "RenderFrameBase.h"
#include "RenderFrameSet.h"
#include "RenderGrid.h"
#include "RenderHTMLCanvas.h"
#include "RenderIFrame.h"
#include "RenderImage.h"
#include "RenderLayerModelObject.h"
#include "RenderLineBreak.h"
#include "RenderListBox.h"
#include "RenderListItem.h"
#if ENABLE(MATHML)
#include "RenderMathMLBlock.h"
#endif
#if ENABLE(MATHML)
#include "RenderMathMLFenced.h"
#endif
#if ENABLE(MATHML)
#include "RenderMathMLFencedOperator.h"
#endif
#if ENABLE(MATHML)
#include "RenderMathMLFraction.h"
#endif
#if ENABLE(MATHML)
#include "RenderMathMLMath.h"
#endif
#if ENABLE(MATHML)
#include "RenderMathMLMenclose.h"
#endif
#if ENABLE(MATHML)
#include "RenderMathMLOperator.h"
#endif
#if ENABLE(MATHML)
#include "RenderMathMLPadded.h"
#endif
#if ENABLE(MATHML)
#include "RenderMathMLRoot.h"
#endif
#if ENABLE(MATHML)
#include "RenderMathMLRow.h"
#endif
#if ENABLE(MATHML)
#include "RenderMathMLScripts.h"
#endif
#if ENABLE(MATHML)
#include "RenderMathMLSpace.h"
#endif
#if ENABLE(MATHML)
#include "RenderMathMLToken.h"
#endif
#if ENABLE(MATHML)
#include "RenderMathMLUnderOver.h"
#endif
#include "RenderMedia.h"
#include "RenderMenuList.h"
#include "RenderMeter.h"
#if ENABLE(MODEL_ELEMENT)
#include "RenderModel.h"
#endif
#include "RenderMultiColumnFlow.h"
#include "RenderMultiColumnSet.h"
#include "RenderMultiColumnSpannerPlaceholder.h"
#include "RenderProgress.h"
#include "RenderReplaced.h"
#include "RenderReplica.h"
#include "RenderSVGBlock.h"
#include "RenderSVGContainer.h"
#include "RenderSVGEllipse.h"
#include "RenderSVGForeignObject.h"
#include "RenderSVGGradientStop.h"
#include "RenderSVGHiddenContainer.h"
#include "RenderSVGImage.h"
#include "RenderSVGInline.h"
#include "RenderSVGInlineText.h"
#include "RenderSVGModelObject.h"
#include "RenderSVGPath.h"
#include "RenderSVGRect.h"
#include "RenderSVGResourceClipper.h"
#include "RenderSVGResourceContainer.h"
#include "RenderSVGResourceFEImage.h"
#include "RenderSVGResourceFilter.h"
#include "RenderSVGResourceFilterPrimitive.h"
#include "RenderSVGResourceGradient.h"
#include "RenderSVGResourceLinearGradient.h"
#include "RenderSVGResourceMarker.h"
#include "RenderSVGResourceMasker.h"
#include "RenderSVGResourcePaintServer.h"
#include "RenderSVGResourcePattern.h"
#include "RenderSVGResourceRadialGradient.h"
#include "RenderSVGRoot.h"
#include "RenderSVGShape.h"
#include "RenderSVGText.h"
#include "RenderSVGTextPath.h"
#include "RenderSVGTransformableContainer.h"
#include "RenderSVGViewportContainer.h"
#include "RenderScrollbarPart.h"
#include "RenderSearchField.h"
#include "RenderSlider.h"
#include "RenderTable.h"
#include "RenderTableCaption.h"
#include "RenderTableCell.h"
#include "RenderTableCol.h"
#include "RenderTableRow.h"
#include "RenderTableSection.h"
#include "RenderText.h"
#include "RenderTextControl.h"
#include "RenderTextControlMultiLine.h"
#include "RenderTextControlSingleLine.h"
#include "RenderTextFragment.h"
#include "RenderVTTCue.h"
#include "RenderVideo.h"
#include "RenderView.h"
#include "RenderViewTransitionCapture.h"
#include "RenderWidget.h"

namespace WebCore {
namespace RenderObjectTypeSwitch {

template<typename Class, typename Base>
consteval bool hasBaseClass()
{
    // FIXME: Check RenderSliderContainer too, once it is declared in a header. It is defined in SliderThumbElement.cpp.
    if constexpr (std::same_as<Class, RenderSliderContainer>)
        return true;
    else
        return std::derived_from<Class, Base> && !std::same_as<Class, Base>;
}

#define WEBCORE_CHECK_RENDER_OBJECT_BASE_CLASS(Class, BaseClass, ...) \
    static_assert(hasBaseClass<Class, BaseClass>(), #Class " does not derive from " #BaseClass);
WEBCORE_FOR_EACH_RENDER_OBJECT_CLASS(WEBCORE_CHECK_RENDER_OBJECT_BASE_CLASS)
#undef WEBCORE_CHECK_RENDER_OBJECT_BASE_CLASS

} // namespace RenderObjectTypeSwitch
} // namespace WebCore
