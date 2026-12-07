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
#include "StyleChangeInvalidation.h"

#include "AXObjectCache.h"
#include "Document.h"
#include "EventHandler.h"
#include "LocalFrame.h"
#include "RenderElement.h"
#include "RenderElementInlines.h"
#include "RenderListItem.h"
#include "RenderObjectDocument.h"
#include "StyleComputedStyle+GettersInlines.h"
#include "StyleFillLayers.h"
#include "StyleImage.h"
#include "StyleShapeOutside.h"
#include "TextManipulationController.h"
#include <wtf/ZippedRange.h>

namespace WebCore {

StyleChangeInvalidation::StyleChangeInvalidation(RenderElement& renderer, const Style::ComputedStyle* oldStyle)
    : m_renderer(renderer)
    , m_oldStyle(oldStyle)
{
}

void StyleChangeInvalidation::update()
{
    notifyAccessibilityOfInertOrVisibilityChange();
    notifyTextManipulationController();
    invalidateRenderingDependentRegions();
#if !PLATFORM(IOS_FAMILY)
    scheduleCursorUpdate();
#endif
    updateImageClients();
}

void StyleChangeInvalidation::notifyAccessibilityOfInertOrVisibilityChange()
{
    CheckedPtr oldStyle = m_oldStyle;
    if (!oldStyle)
        return;
    CheckedRef renderer = m_renderer;
    CheckedRef newStyle = renderer->style();
    bool visibilityChanged = Style::effectiveVisibility(*oldStyle) != Style::effectiveVisibility(newStyle) || oldStyle->usedZIndex() != newStyle->usedZIndex();
    bool inertChanged = oldStyle->effectiveInert() != newStyle->effectiveInert();
    if (!visibilityChanged && !inertChanged)
        return;
    if (CheckedPtr cache = renderer->document().existingAXObjectCache())
        cache->onInertOrVisibilityChange(renderer);
}

void StyleChangeInvalidation::notifyTextManipulationController()
{
    CheckedRef renderer = m_renderer;
    RefPtr element = renderer->element();
    if (!element || !element->shouldNotifyTextManipulationControllerIfDisplayed() || renderer->isSkippedContent())
        return;
    element->clearShouldNotifyTextManipulationControllerIfDisplayed();
    if (CheckedPtr textManipulationController = renderer->document().textManipulationControllerIfExists())
        textManipulationController->didAddOrCreateRendererForNode(*element);
}

void StyleChangeInvalidation::invalidateRenderingDependentRegions()
{
    CheckedPtr oldStyle = m_oldStyle;
    if (!oldStyle)
        return;
    CheckedRef renderer = m_renderer;
    CheckedRef newStyle = renderer->style();
    if (Style::effectiveVisibility(*oldStyle) == Style::effectiveVisibility(newStyle) && oldStyle->usedZIndex() == newStyle->usedZIndex())
        return;
    protect(renderer->document())->invalidateRenderingDependentRegions();
}

#if !PLATFORM(IOS_FAMILY)
void StyleChangeInvalidation::scheduleCursorUpdate()
{
    CheckedPtr oldStyle = m_oldStyle;
    CheckedRef renderer = m_renderer;
    if (!oldStyle || !renderer->parent() || oldStyle->cursor() == protect(renderer->style())->cursor())
        return;
    protect(renderer->frame().eventHandler())->scheduleCursorUpdate();
}
#endif

void StyleChangeInvalidation::updateImageClients()
{
    auto updateImagesInStyle = [&](const Style::ComputedStyle* style, const Style::ComputedStyle* oldStyle) {
        if (!style && !oldStyle)
            return;
        if ((style && Style::hasImageInAnyLayer(style->backgroundLayers())) || (oldStyle && Style::hasImageInAnyLayer(oldStyle->backgroundLayers())))
            updateFillImages(oldStyle ? &oldStyle->backgroundLayers() : nullptr, style ? &style->backgroundLayers() : nullptr);
        if ((style && Style::hasImageInAnyLayer(style->maskLayers())) || (oldStyle && Style::hasImageInAnyLayer(oldStyle->maskLayers())))
            updateFillImages(oldStyle ? &oldStyle->maskLayers() : nullptr, style ? &style->maskLayers() : nullptr);
        updateImage(oldStyle ? oldStyle->borderImageSource().tryStyleImage().get() : nullptr, style ? style->borderImageSource().tryStyleImage().get() : nullptr);
        updateImage(oldStyle ? oldStyle->maskBorderSource().tryStyleImage().get() : nullptr, style ? style->maskBorderSource().tryStyleImage().get() : nullptr);
        updateShapeImage(oldStyle ? &oldStyle->shapeOutside() : nullptr, style ? &style->shapeOutside() : nullptr);
    };

    CheckedRef newStyle = m_renderer->style();
    updateImagesInStyle(newStyle.ptr(), m_oldStyle.get());

    // Are there other pseudo-elements that need the resources to be registered?
    updateImagesInStyle(protect(newStyle->pseudoElementStyle({ PseudoElementType::FirstLine })), m_oldStyle ? protect(m_oldStyle->pseudoElementStyle({ PseudoElementType::FirstLine })) : nullptr);

    if (is<RenderListItem>(m_renderer))
        updateImage(m_oldStyle ? RenderListItem::outsideMarkerImage(*m_oldStyle).get() : nullptr, RenderListItem::outsideMarkerImage(newStyle).get());
}

template<typename FillLayers> void StyleChangeInvalidation::updateFillImages(const FillLayers* oldLayers, const FillLayers* newLayers)
{
    auto fillImagesAreIdentical = [](const FillLayers* layers1, const FillLayers* layers2) -> bool {
        if (layers1 == layers2)
            return true;
        if (!layers1 || !layers2)
            return false;
        if (layers1->usedLength() != layers2->usedLength())
            return false;

        for (auto [layer1, layer2] : zippedRange(layers1->usedValues(), layers2->usedValues())) {
            if (layer1.image() != layer2.image())
                return false;
            if (RefPtr image = layer1.image().tryStyleImage(); image && (image->errorOccurred() || !image->hasImage() || image->usesDataProtocol()))
                return false;
        }
        return true;
    };

    auto isRegisteredWithNewFillImages = [&] -> bool {
        if (!newLayers)
            return true;
        for (auto& layer : newLayers->usedValues()) {
            if (RefPtr image = layer.image().tryStyleImage(); image && !image->hasClient(m_renderer->styleImageClient()))
                return false;
        }
        return true;
    };

    // If images have the same characteristics and this element is already registered as a
    // client to the new images, there is nothing to do.
    if (fillImagesAreIdentical(oldLayers, newLayers) && isRegisteredWithNewFillImages())
        return;

    // A rebuilt style holds new images equal to the old ones.
    auto oldLayersHaveEqualImage = [&](const Style::Image& image) {
        return oldLayers && std::ranges::any_of(oldLayers->usedValues(), [&](auto& layer) {
            RefPtr oldImage = layer.image().tryStyleImage();
            return oldImage && *oldImage == image;
        });
    };

    // Add before removing, to avoid removing all clients of an image that is in both sets.
    if (newLayers) {
        for (auto& layer : newLayers->usedValues()) {
            if (RefPtr image = layer.image().tryStyleImage()) {
                image->addClient(protect(m_renderer->styleImageClient()));
                if (!oldLayersHaveEqualImage(*image))
                    m_renderer->didStartShowingImage(*image);
            }
        }
    }
    if (oldLayers) {
        for (auto& layer : oldLayers->usedValues()) {
            if (RefPtr image = layer.image().tryStyleImage())
                image->removeClient(protect(m_renderer->styleImageClient()));
        }
    }
}

void StyleChangeInvalidation::updateImage(Style::Image* oldImage, Style::Image* newImage)
{
    if (oldImage == newImage)
        return;
    if (oldImage)
        oldImage->removeClient(protect(m_renderer->styleImageClient()));
    if (newImage) {
        newImage->addClient(protect(m_renderer->styleImageClient()));
        if (!oldImage || *oldImage != *newImage)
            m_renderer->didStartShowingImage(*newImage);
    }
}

void StyleChangeInvalidation::updateShapeImage(const Style::ShapeOutside* oldShapeValue, const Style::ShapeOutside* newShapeValue)
{
    if (oldShapeValue || newShapeValue)
        updateImage(oldShapeValue ? oldShapeValue->tryStyleImage().get() : nullptr, newShapeValue ? newShapeValue->tryStyleImage().get() : nullptr);
}

} // namespace WebCore
