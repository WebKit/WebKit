/*
 * Copyright (C) 2025 Apple Inc. All rights reserved.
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

#include <WebCore/ElementInlines.h>
#include <WebCore/RenderElementInlines.h>
#include <WebCore/RenderHTMLCanvas.h>
#include <WebCore/StyleComputedStyle+GettersInlines.h>
#include <WebCore/StyleContainmentCheckerInlines.h>

namespace WebCore {

inline bool RenderElement::hasBackdropFilter() const { return !style().backdropFilter().isNone(); }
// style() returns a member of this renderer, so it lives as long as the renderer.
inline bool RenderElement::hasBackground() const { SUPPRESS_UNCHECKED_ARG return style().hasBackground(); }
inline bool RenderElement::hasBlendMode() const { return style().usedBlendMode() != BlendMode::Normal; }
inline bool RenderElement::hasClip() const { return isOutOfFlowPositioned() && !style().clip().isAuto(); }
inline bool RenderElement::hasClipOrNonVisibleOverflow() const { return hasClip() || hasNonVisibleOverflow(); }
inline bool RenderElement::hasClipPath() const { return !style().clipPath().isNone(); }
inline bool RenderElement::hasFilter() const { return !style().filter().isNone(); }
inline bool RenderElement::hasHiddenBackface() const { return style().backfaceVisibility() == BackfaceVisibility::Hidden; }
inline bool RenderElement::hasMask() const { return Style::hasImageInAnyLayer(style().maskLayers()) || !style().maskBorderSource().isNone(); }
inline bool RenderElement::maskHasNoClipLayer() const { return Style::hasImageWithClip(style().maskLayers(), FillBox::NoClip); }
// style() returns a member of this renderer, so it lives as long as the renderer.
inline bool RenderElement::hasOutline() const { SUPPRESS_UNCHECKED_ARG return style().hasOutline() || hasOutlineAnnotation(); }
inline bool RenderElement::hasShapeOutside() const { return !style().shapeOutside().isNone(); }
inline bool RenderElement::isTransparent() const { return !style().opacity().isOpaque(); }
inline float RenderElement::opacity() const { return style().opacity().value.value.value; }
// style() returns a member of this renderer, so it lives as long as the renderer.
inline FloatRect RenderElement::transformReferenceBoxRect() const { SUPPRESS_UNCHECKED_ARG return transformReferenceBoxRect(style()); }
inline FloatRect RenderElement::transformReferenceBoxRect(const Style::ComputedStyle& style) const { return referenceBoxRect(transformBoxToCSSBoxType(style.transformBox())); }

#if HAVE(CORE_MATERIAL)
inline bool RenderElement::hasAppleVisualEffect() const { return style().appleVisualEffect() != AppleVisualEffect::None; }
inline bool RenderElement::hasAppleVisualEffectRequiringBackdropFilter() const { return appleVisualEffectNeedsBackdrop(style().appleVisualEffect()); }
#endif

inline bool RenderElement::mayContainOutOfFlowPositionedObjects(const Style::ComputedStyle* styleToUse) const
{
    auto shouldApplyLayoutOrPaintContainment = [this](const auto& style) {
        RefPtr element = this->element();
        if (!element)
            return false;

        Style::ContainmentChecker checker { style, *element };

        return checker.shouldApplyLayoutContainment()
            || checker.shouldApplyPaintContainment();
    };

    // styleToUse is a parameter and style() returns a member of this renderer, so both outlive this function.
    SUPPRESS_UNCHECKED_LOCAL auto& style = styleToUse ? *styleToUse : this->style();
    return isRenderView()
        || (canEstablishContainingBlockWithTransform() && (styleToUse ? styleToUse->hasTransformRelatedProperty() : hasTransformRelatedProperty()))
        || (!style.backdropFilter().isNone() && !isDocumentElementRenderer())
        || (!style.filter().isNone() && !isDocumentElementRenderer())
#if HAVE(CORE_MATERIAL)
        || (appleVisualEffectNeedsBackdrop(style.appleVisualEffect()) && !isDocumentElementRenderer())
#endif
        || isRenderOrLegacyRenderSVGForeignObject()
        || (isRenderHTMLCanvas() && downcast<RenderHTMLCanvas>(*this).hasDrawableContent())
        || shouldApplyLayoutOrPaintContainment(style)
        || isViewTransitionContainingBlock();
}

inline bool RenderElement::canContainAbsolutelyPositionedObjects(const Style::ComputedStyle* styleToUse) const
{
    if (mayContainOutOfFlowPositionedObjects(styleToUse))
        return true;
    // styleToUse is a parameter and style() returns a member of this renderer, so both outlive this function.
    SUPPRESS_UNCHECKED_LOCAL auto& style = styleToUse ? *styleToUse : this->style();
    if (style.position() != Style::PositionType::Static)
        return true;
    if (!isRenderBlock())
        return false;
    return style.willChange().createsContainingBlockForAbsolutelyPositioned(isDocumentElementRenderer())
        || style.willChangeEffectsFromAnimations().createsContainingBlockForAbsolutelyPositioned(isDocumentElementRenderer());
}

inline bool RenderElement::canContainFixedPositionObjects(const Style::ComputedStyle* styleToUse) const
{
    if (mayContainOutOfFlowPositionedObjects(styleToUse))
        return true;
    if (!isRenderBlock())
        return false;
    // styleToUse is a parameter and style() returns a member of this renderer, so both outlive this function.
    SUPPRESS_UNCHECKED_LOCAL auto& style = styleToUse ? *styleToUse : this->style();
    return style.willChange().createsContainingBlockForOutOfFlowPositioned(isDocumentElementRenderer())
        || style.willChangeEffectsFromAnimations().createsContainingBlockForOutOfFlowPositioned(isDocumentElementRenderer());
}

inline bool RenderElement::createsGroupForStyleExcludingClipPathAndMask(const Style::ComputedStyle& style)
{
    return !style.opacity().isOpaque()
        || !style.filter().isNone()
        || !style.backdropFilter().isNone()
#if HAVE(CORE_MATERIAL)
        || style.appleVisualEffect() != AppleVisualEffect::None
#endif
        || style.usedBlendMode() != BlendMode::Normal;
}

inline bool RenderElement::createsGroupForStyle(const Style::ComputedStyle& style)
{
    return createsGroupForStyleExcludingClipPathAndMask(style)
        || style.hasMask()
        || !style.clipPath().isNone();
}

inline bool RenderElement::createsGroup() const
{
    // style() returns a member of this renderer, so it lives as long as the renderer.
    SUPPRESS_UNCHECKED_ARG return createsGroupForStyle(style());
}

inline bool RenderElement::shouldApplyAnyContainment() const
{
    RefPtr element = this->element();
    if (!element)
        return false;

    Style::ContainmentChecker checker { style(), *element };

    return checker.shouldApplyLayoutContainment()
        || checker.shouldApplySizeContainment()
        || checker.shouldApplyInlineSizeContainment()
        || checker.shouldApplyStyleContainment()
        || checker.shouldApplyPaintContainment();
}

inline bool RenderElement::shouldApplySizeOrInlineSizeContainment() const
{
    RefPtr element = this->element();
    if (!element)
        return false;

    Style::ContainmentChecker checker { style(), *element };

    return checker.shouldApplySizeContainment()
        || checker.shouldApplyInlineSizeContainment();
}

inline bool RenderElement::shouldApplyLayoutContainment() const
{
    return element() && Style::ContainmentChecker { style(), *element() }.shouldApplyLayoutContainment();
}

inline bool RenderElement::shouldApplySizeContainment() const
{
    return element() && Style::ContainmentChecker { style(), *element() }.shouldApplySizeContainment();
}

inline bool RenderElement::shouldApplyInlineSizeContainment() const
{
    return element() && Style::ContainmentChecker { style(), *element() }.shouldApplyInlineSizeContainment();
}

inline bool RenderElement::shouldApplyStyleContainment() const
{
    return element() && Style::ContainmentChecker { style(), *element() }.shouldApplyStyleContainment();
}

inline bool RenderElement::shouldApplyPaintContainment() const
{
    return element() && Style::ContainmentChecker { style(), *element() }.shouldApplyPaintContainment();
}

// When changing which style properties are checked here, update isStyleVisibleToHitTesting() in RenderWidget.cpp.
inline bool RenderElement::visibleToHitTesting(const std::optional<HitTestRequest>& request) const
{
    auto isVisible = (request && !request->userTriggered() ? usedStyle().scriptObservableVisibility() : usedStyle().visibility()) == UsedVisibility::Visible;
    return isVisible
        && !isSkippedContent()
        && ((request && request->ignoreCSSPointerEventsProperty()) || usedPointerEvents() != PointerEvents::None);
}

inline bool RenderElement::isViewTransitionContainer() const
{
    return style().pseudoElementType() == PseudoElementType::ViewTransition
        || style().pseudoElementType() == PseudoElementType::ViewTransitionGroup
        || style().pseudoElementType() == PseudoElementType::ViewTransitionImagePair;
}

inline bool RenderElement::isViewTransitionPseudo() const
{
    return isRenderViewTransitionCapture()
        || isViewTransitionContainer();
}

inline bool RenderElement::shouldSkipForPercentageResolution() const
{
    return isAnonymous()
        && !isViewTransitionPseudo()
        && !isRenderView();
}

} // namespace WebCore
