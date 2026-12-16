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

#include "config.h"
#include "RenderTreeUpdaterObservers.h"

#include "AXObjectCache.h"
#include "ContainerNodeInlines.h"
#include "ContentVisibilityDocumentState.h"
#include "Document.h"
#include "Element.h"
#include "HTMLMediaElement.h"
#include "HTMLModelElement.h"
#include "HTMLTextFormControlElement.h"
#include "LegacyRenderSVGPath.h"
#include "RenderBox.h"
#include "RenderMedia.h"
#include "RenderMediaInlines.h"
#include "RenderModel.h"
#include "RenderObjectInlines.h"
#include "RenderSVGGradientStop.h"
#include "RenderSVGPath.h"
#include "RenderTextControl.h"
#include "SVGElementTypeHelpers.h"
#include "SVGPathElement.h"
#include "StyleComputedStyle+GettersInlines.h"
#include "TextControlInnerElements.h"
#include "TextManipulationController.h"

#if ENABLE(SPATIAL_PORTAL)
#include "SpatialPortalController.h"
#endif

namespace WebCore {

// For a new renderer, the style change work that only needs the element: StyleChangeInvalidation::notifyObserversAfterChange(),
// the text control placeholder and the gradient of a stop.
static void notifyObserversOfInitialStyle(Element& element, RenderElement& renderer)
{
    CheckedRef style = renderer.style();

#if ENABLE(SPATIAL_PORTAL)
    if (is<RenderBox>(renderer) && style->spatial() != SpatialType::None)
        SpatialPortalController::spatialStyleDidChange(element);
#endif

    if (style->contentVisibility() == ContentVisibility::Auto)
        ContentVisibilityDocumentState::observe(element);

#if ENABLE(VIDEO)
    if (CheckedPtr media = dynamicDowncast<RenderMedia>(renderer)) {
        Ref mediaElement = media->mediaElement();
        mediaElement->visibilityDidChange();
        mediaElement->dynamicRangeLimitDidChange(style->dynamicRangeLimit().toPlatformDynamicRangeLimit());
    }
#endif

#if ENABLE(MODEL_ELEMENT)
    if (CheckedPtr model = dynamicDowncast<RenderModel>(renderer)) {
#if HAVE(SUPPORT_HDR_DISPLAY) && ENABLE(PIXEL_FORMAT_RGBA16F)
        protect(model->modelElement())->dynamicRangeLimitDidChange(style->dynamicRangeLimit().toPlatformDynamicRangeLimit());
#endif
#if ENABLE(SPATIAL_PORTAL) && ENABLE(MODEL_ELEMENT_ENVIRONMENT_MAP)
        protect(model->modelElement())->environmentMapStyleDidChange();
#endif
    }
#endif

    if (is<RenderSVGPath>(renderer) || is<LegacyRenderSVGPath>(renderer)) {
        if (RefPtr pathElement = dynamicDowncast<SVGPathElement>(element))
            pathElement->pathDidChange();
    }

    if (CheckedPtr textControl = dynamicDowncast<RenderTextControl>(renderer)) {
        Ref textFormControl = textControl->textFormControlElement();
        if (textFormControl->innerTextElement())
            textFormControl->updatePlaceholderVisibility();
    }

    if (CheckedPtr stop = dynamicDowncast<RenderSVGGradientStop>(renderer))
        stop->invalidateGradient();
}

void RenderTreeUpdater::Observers::didCreateRenderer(Element& element)
{
    if (CheckedPtr renderer = element.renderer())
        notifyObserversOfInitialStyle(element, *renderer);

    // Telling the controller about the new renderer also covers an earlier hidden attribute change, unless the renderer is
    // skipped: the controller doesn't see skipped content, so the style change that stops skipping it tells the controller, see
    // StyleChangeInvalidation::notifyTextManipulationController().
    if (CheckedPtr renderer = element.renderer(); !renderer || !renderer->isSkippedContent())
        element.clearShouldNotifyTextManipulationControllerIfDisplayed();
    Ref document = element.document();
    CheckedPtr textManipulationController = document->textManipulationControllerIfExists();
    if (textManipulationController) [[unlikely]]
        textManipulationController->didAddOrCreateRendererForNode(element);

    if (CheckedPtr cache = document->axObjectCache())
        cache->onRendererCreated(element);
}

} // namespace WebCore
