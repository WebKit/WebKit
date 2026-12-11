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
#include "PaintDispatcher.h"

#include "BlockHitTester.h"
#include "BlockPainter.h"
#include "BoxHitTester.h"
#include "DisplayIteratorBox.h"
#include "FormControlHitTester.h"
#include "FrameSetPainter.h"
#include "LegacyRenderSVGForeignObject.h"
#include "LegacyRenderSVGModelObject.h"
#include "LegacyRenderSVGRoot.h"
#include "MathMLPainter.h"
#include "PaintInfo.h"
#include "RenderFrameSet.h"
#include "RenderListBox.h"
#include "RenderMathMLFraction.h"
#include "RenderMathMLMenclose.h"
#include "RenderMathMLOperator.h"
#include "RenderMathMLRoot.h"
#include "RenderReplaced.h"
#include "RenderReplica.h"
#include "RenderSVGForeignObject.h"
#include "RenderSVGModelObject.h"
#include "RenderSVGRoot.h"
#include "RenderSVGText.h"
#include "RenderTable.h"
#include "RenderTableRow.h"
#include "RenderTableSection.h"
#include "RenderTextControlMultiLine.h"
#include "RenderTextControlSingleLine.h"
#include "ReplacedHitTester.h"
#include "ReplacedPainter.h"
#include "ReplicaPainter.h"
#include "TableHitTester.h"
#include "TablePainter.h"

namespace WebCore {
namespace Paint {

// The core dispatch takes the box's border box origin. The painters that still add the box's location themselves get
// the parent's offset.
static void paintAtOrigin(const RenderBox& renderer, PaintInfo& paintInfo, const LayoutPoint& origin)
{
    auto paintOffset = origin - toLayoutSize(renderer.location());
    switch (renderer.type()) {
    case RenderObject::Type::BlockFlow:
    case RenderObject::Type::Button:
    case RenderObject::Type::DeprecatedFlexibleBox:
    case RenderObject::Type::FileUploadControl:
    case RenderObject::Type::FlexibleBox:
    case RenderObject::Type::Grid:
    case RenderObject::Type::ListBox:
    case RenderObject::Type::ListItem:
    case RenderObject::Type::MenuList:
    case RenderObject::Type::Meter:
    case RenderObject::Type::MultiColumnFlow:
    case RenderObject::Type::Progress:
    case RenderObject::Type::ScrollbarPart:
    case RenderObject::Type::SearchField:
    case RenderObject::Type::Slider:
    case RenderObject::Type::SliderContainer:
    case RenderObject::Type::TableCaption:
    case RenderObject::Type::TextControlInnerBlock:
    case RenderObject::Type::TextControlInnerContainer:
    case RenderObject::Type::TextControlMultiLine:
    case RenderObject::Type::TextControlSingleLine:
    case RenderObject::Type::VTTCue:
    case RenderObject::Type::View:
#if ENABLE(MATHML)
    case RenderObject::Type::MathMLBlock:
    case RenderObject::Type::MathMLFenced:
    case RenderObject::Type::MathMLMath:
    case RenderObject::Type::MathMLPadded:
    case RenderObject::Type::MathMLRow:
    case RenderObject::Type::MathMLScripts:
    case RenderObject::Type::MathMLSpace:
    case RenderObject::Type::MathMLUnderOver:
#endif
        BlockPainter::paint(downcast<RenderBlock>(renderer), paintInfo, paintOffset);
        return;
    case RenderObject::Type::TableCell:
        ASSERT(paintInfo.phase != PaintPhase::CollapsedTableBorders);
        BlockPainter::paint(downcast<RenderBlock>(renderer), paintInfo, paintOffset);
        return;
    case RenderObject::Type::Table:
#if ENABLE(MATHML)
    case RenderObject::Type::MathMLTable:
#endif
        TablePainter::paint(downcast<RenderTable>(renderer), paintInfo, origin);
        return;
    case RenderObject::Type::TableSection:
        TablePainter::paint(downcast<RenderTableSection>(renderer), paintInfo, origin);
        return;
    case RenderObject::Type::TableRow:
        TablePainter::paint(downcast<RenderTableRow>(renderer), paintInfo, paintOffset);
        return;
#if ENABLE(ATTACHMENT_ELEMENT)
    case RenderObject::Type::Attachment:
#endif
#if ENABLE(MODEL_ELEMENT)
    case RenderObject::Type::Model:
#endif
    case RenderObject::Type::EmbeddedObject:
    case RenderObject::Type::Frame:
    case RenderObject::Type::HTMLCanvas:
    case RenderObject::Type::IFrame:
    case RenderObject::Type::Image:
    case RenderObject::Type::Media:
    case RenderObject::Type::Video:
    case RenderObject::Type::ViewTransitionCapture:
    case RenderObject::Type::LegacySVGRoot:
        ReplacedPainter::paint(downcast<RenderReplaced>(renderer), paintInfo, paintOffset);
        return;
    case RenderObject::Type::FrameSet:
        FrameSetPainter::paint(downcast<RenderFrameSet>(renderer), paintInfo, paintOffset);
        return;
    case RenderObject::Type::MultiColumnSet:
    case RenderObject::Type::MultiColumnSpannerPlaceholder:
    case RenderObject::Type::TableCol:
        return;
#if ENABLE(MATHML)
    case RenderObject::Type::MathMLFencedOperator:
    case RenderObject::Type::MathMLOperator:
        MathMLPainter::paintOperator(downcast<RenderMathMLOperator>(renderer), paintInfo, paintOffset);
        return;
    case RenderObject::Type::MathMLFraction:
        MathMLPainter::paintFraction(downcast<RenderMathMLFraction>(renderer), paintInfo, paintOffset);
        return;
    case RenderObject::Type::MathMLMenclose:
        MathMLPainter::paintMenclose(downcast<RenderMathMLMenclose>(renderer), paintInfo, paintOffset);
        return;
    case RenderObject::Type::MathMLRoot:
        MathMLPainter::paintRoot(downcast<RenderMathMLRoot>(renderer), paintInfo, paintOffset);
        return;
    case RenderObject::Type::MathMLToken:
        MathMLPainter::paintToken(downcast<RenderMathMLToken>(renderer), paintInfo, paintOffset);
        return;
#endif
    case RenderObject::Type::Replica:
        ReplicaPainter::paint(downcast<RenderReplica>(renderer), paintInfo, paintOffset);
        return;
    case RenderObject::Type::SVGRoot:
        protect(mutableSVGRenderer(downcast<RenderSVGRoot>(renderer)))->paint(paintInfo, paintOffset);
        return;
    case RenderObject::Type::SVGText:
        // SVG text is normally below an SVG root but an SVG text document element gets a renderer.
        paintSVG(protect(mutableSVGRenderer(renderer)), paintInfo, paintOffset);
        return;
    // Not boxes, or below an SVG root, see paintSVG().
    case RenderObject::Type::Counter:
    case RenderObject::Type::Inline:
    case RenderObject::Type::LineBreak:
    case RenderObject::Type::Text:
    case RenderObject::Type::TextFragment:
    case RenderObject::Type::SVGEllipse:
    case RenderObject::Type::SVGForeignObject:
    case RenderObject::Type::SVGGradientStop:
    case RenderObject::Type::SVGHiddenContainer:
    case RenderObject::Type::SVGImage:
    case RenderObject::Type::SVGInline:
    case RenderObject::Type::SVGInlineText:
    case RenderObject::Type::SVGPath:
    case RenderObject::Type::SVGRect:
    case RenderObject::Type::SVGResourceClipper:
    case RenderObject::Type::SVGResourceFEImage:
    case RenderObject::Type::SVGResourceFilter:
    case RenderObject::Type::SVGResourceFilterPrimitive:
    case RenderObject::Type::SVGResourceLinearGradient:
    case RenderObject::Type::SVGResourceMarker:
    case RenderObject::Type::SVGResourceMasker:
    case RenderObject::Type::SVGResourcePattern:
    case RenderObject::Type::SVGResourceRadialGradient:
    case RenderObject::Type::SVGTextPath:
    case RenderObject::Type::SVGTransformableContainer:
    case RenderObject::Type::SVGViewportContainer:
    case RenderObject::Type::LegacySVGEllipse:
    case RenderObject::Type::LegacySVGForeignObject:
    case RenderObject::Type::LegacySVGHiddenContainer:
    case RenderObject::Type::LegacySVGImage:
    case RenderObject::Type::LegacySVGPath:
    case RenderObject::Type::LegacySVGRect:
    case RenderObject::Type::LegacySVGResourceClipper:
    case RenderObject::Type::LegacySVGResourceFEImage:
    case RenderObject::Type::LegacySVGResourceFilter:
    case RenderObject::Type::LegacySVGResourceFilterPrimitive:
    case RenderObject::Type::LegacySVGResourceLinearGradient:
    case RenderObject::Type::LegacySVGResourceMarker:
    case RenderObject::Type::LegacySVGResourceMasker:
    case RenderObject::Type::LegacySVGResourcePattern:
    case RenderObject::Type::LegacySVGResourceRadialGradient:
    case RenderObject::Type::LegacySVGTransformableContainer:
    case RenderObject::Type::LegacySVGViewportContainer:
        ASSERT_NOT_REACHED();
        return;
    }
    ASSERT_NOT_REACHED();
}

bool isBoxTreeBox(const RenderObject& renderer)
{
    return is<RenderBox>(renderer) && !renderer.isRenderSVGBlock();
}

void paint(RenderLayerModelObject& renderer, PaintInfo& paintInfo, const LayoutPoint& paintOffset)
{
    if (isBoxTreeBox(renderer)) {
        paint(downcast<RenderBox>(renderer), paintInfo, paintOffset);
        return;
    }
    paintSVG(renderer, paintInfo, paintOffset);
}

void paintSVG(RenderElement& renderer, PaintInfo& paintInfo, const LayoutPoint& paintOffset)
{
    ASSERT(renderer.isSVGRenderer() || renderer.isRenderSVGGradientStop());
    ASSERT(!renderer.isRenderOrLegacyRenderSVGRoot());

    if (CheckedPtr modelObject = dynamicDowncast<RenderSVGModelObject>(renderer)) {
        modelObject->paint(paintInfo, paintOffset);
        return;
    }
    if (CheckedPtr modelObject = dynamicDowncast<LegacyRenderSVGModelObject>(renderer)) {
        modelObject->paint(paintInfo, paintOffset);
        return;
    }
    if (CheckedPtr text = dynamicDowncast<RenderSVGText>(renderer)) {
        text->paint(paintInfo, paintOffset);
        return;
    }
    if (CheckedPtr foreignObject = dynamicDowncast<RenderSVGForeignObject>(renderer)) {
        foreignObject->paint(paintInfo, paintOffset);
        return;
    }
    if (CheckedPtr foreignObject = dynamicDowncast<LegacyRenderSVGForeignObject>(renderer)) {
        foreignObject->paint(paintInfo, paintOffset);
        return;
    }
    // Gradient stops, SVG inlines and text paths paint nothing here.
}

static inline void paintPhase(const RenderBox& box, PaintPhase phase, PaintInfo& paintInfo, const LayoutPoint& origin)
{
    paintInfo.phase = phase;
    paintAtOrigin(box, paintInfo, origin);
}

static void paintAsStackingContainerAtOrigin(const RenderBox& box, PaintInfo& paintInfo, const LayoutPoint& origin)
{
    // Paint all phases atomically, as though the element established its own stacking context.
    // (See Appendix E.2, section 6.4 on inline block/table/replaced elements in the CSS2.1 specification.)
    // This is also used by other elements (e.g. flex items and grid items).
    PaintPhase paintPhaseToUse = box.isExcludedAndPlacedInBorder() ? paintInfo.phase : PaintPhase::Foreground;
    bool paintsAllPhasesAtomically = paintInfo.phase == PaintPhase::Selection
        || paintInfo.phase == PaintPhase::TextClip
        || paintInfo.phase == PaintPhase::EventRegion
        || paintInfo.phase == PaintPhase::Accessibility;
#if ENABLE(ADAPTIVE_DARK_MODE)
    paintsAllPhasesAtomically = paintsAllPhasesAtomically
        || paintInfo.phase == PaintPhase::AXCustomColorComputeBackdrops
        || paintInfo.phase == PaintPhase::AXCustomColorCollectBackgrounds;
#endif
    if (paintsAllPhasesAtomically)
        paintAtOrigin(box, paintInfo, origin);
    else if (paintInfo.phase == paintPhaseToUse) {
        paintPhase(box, PaintPhase::BlockBackground, paintInfo, origin);
        paintPhase(box, PaintPhase::ChildBlockBackgrounds, paintInfo, origin);
        paintPhase(box, PaintPhase::Float, paintInfo, origin);
        paintPhase(box, PaintPhase::Foreground, paintInfo, origin);
        paintPhase(box, PaintPhase::Outline, paintInfo, origin);

        // Reset |paintInfo| to the original phase.
        paintInfo.phase = paintPhaseToUse;
    }
}

static bool hitTestAtOrigin(const RenderBox& renderer, const HitTestRequest& request, HitTestResult& result, const HitTestLocation& locationInContainer, const LayoutPoint& origin, HitTestAction action)
{
    auto accumulatedOffset = origin - toLayoutSize(renderer.location());
    switch (renderer.type()) {
    case RenderObject::Type::BlockFlow:
    case RenderObject::Type::Button:
    case RenderObject::Type::DeprecatedFlexibleBox:
    case RenderObject::Type::FileUploadControl:
    case RenderObject::Type::FlexibleBox:
    case RenderObject::Type::Grid:
    case RenderObject::Type::ListItem:
    case RenderObject::Type::MenuList:
    case RenderObject::Type::Meter:
    case RenderObject::Type::MultiColumnFlow:
    case RenderObject::Type::MultiColumnSet:
    case RenderObject::Type::Progress:
    case RenderObject::Type::ScrollbarPart:
    case RenderObject::Type::Slider:
    case RenderObject::Type::SliderContainer:
    case RenderObject::Type::TableCaption:
    case RenderObject::Type::TextControlInnerBlock:
    case RenderObject::Type::TextControlInnerContainer:
    case RenderObject::Type::VTTCue:
    case RenderObject::Type::View:
    case RenderObject::Type::TableCell:
#if ENABLE(MATHML)
    case RenderObject::Type::MathMLBlock:
    case RenderObject::Type::MathMLFenced:
    case RenderObject::Type::MathMLMath:
    case RenderObject::Type::MathMLPadded:
    case RenderObject::Type::MathMLRow:
    case RenderObject::Type::MathMLScripts:
    case RenderObject::Type::MathMLSpace:
    case RenderObject::Type::MathMLUnderOver:
    case RenderObject::Type::MathMLFencedOperator:
    case RenderObject::Type::MathMLFraction:
    case RenderObject::Type::MathMLMenclose:
    case RenderObject::Type::MathMLOperator:
    case RenderObject::Type::MathMLRoot:
    case RenderObject::Type::MathMLToken:
#endif
        return BlockHitTester::hitTest(downcast<RenderBlock>(renderer), request, result, locationInContainer, accumulatedOffset, action);
    case RenderObject::Type::Table:
#if ENABLE(MATHML)
    case RenderObject::Type::MathMLTable:
#endif
        return TableHitTester::hitTest(downcast<RenderTable>(renderer), request, result, locationInContainer, origin, action);
    case RenderObject::Type::TableSection:
        return TableHitTester::hitTest(downcast<RenderTableSection>(renderer), request, result, locationInContainer, origin, action);
    case RenderObject::Type::TableRow:
        return TableHitTester::hitTest(downcast<RenderTableRow>(renderer), request, result, locationInContainer, accumulatedOffset, action);
#if ENABLE(ATTACHMENT_ELEMENT)
    case RenderObject::Type::Attachment:
#endif
#if ENABLE(MODEL_ELEMENT)
    case RenderObject::Type::Model:
#endif
    case RenderObject::Type::EmbeddedObject:
    case RenderObject::Type::Frame:
    case RenderObject::Type::HTMLCanvas:
    case RenderObject::Type::IFrame:
    case RenderObject::Type::Image:
    case RenderObject::Type::Media:
    case RenderObject::Type::Video:
    case RenderObject::Type::ViewTransitionCapture:
        return ReplacedHitTester::hitTest(downcast<RenderReplaced>(renderer), request, result, locationInContainer, accumulatedOffset, action);
    case RenderObject::Type::ListBox:
        return FormControlHitTester::hitTestListBox(downcast<RenderListBox>(renderer), request, result, locationInContainer, accumulatedOffset, action);
    case RenderObject::Type::TextControlMultiLine:
        return FormControlHitTester::hitTestTextControlMultiLine(downcast<RenderTextControlMultiLine>(renderer), request, result, locationInContainer, accumulatedOffset, action);
    case RenderObject::Type::SearchField:
    case RenderObject::Type::TextControlSingleLine:
        return FormControlHitTester::hitTestTextControlSingleLine(downcast<RenderTextControlSingleLine>(renderer), request, result, locationInContainer, accumulatedOffset, action);
    case RenderObject::Type::FrameSet:
    case RenderObject::Type::MultiColumnSpannerPlaceholder:
    case RenderObject::Type::Replica:
    case RenderObject::Type::TableCol:
        return BoxHitTester::hitTest(renderer, request, result, locationInContainer, accumulatedOffset, action);
    case RenderObject::Type::SVGRoot:
        return protect(mutableSVGRenderer(downcast<RenderSVGRoot>(renderer)))->nodeAtPoint(request, result, locationInContainer, accumulatedOffset, action);
    case RenderObject::Type::LegacySVGRoot:
        return protect(mutableSVGRenderer(downcast<LegacyRenderSVGRoot>(renderer)))->nodeAtPoint(request, result, locationInContainer, accumulatedOffset, action);
    case RenderObject::Type::SVGText:
        // SVG text is normally below an SVG root but an SVG text document element gets a renderer.
        return hitTestSVG(protect(mutableSVGRenderer(renderer)), request, result, locationInContainer, accumulatedOffset, action);
    // Not boxes, or below an SVG root, see hitTestSVG().
    case RenderObject::Type::Counter:
    case RenderObject::Type::Inline:
    case RenderObject::Type::LineBreak:
    case RenderObject::Type::Text:
    case RenderObject::Type::TextFragment:
    case RenderObject::Type::SVGEllipse:
    case RenderObject::Type::SVGForeignObject:
    case RenderObject::Type::SVGGradientStop:
    case RenderObject::Type::SVGHiddenContainer:
    case RenderObject::Type::SVGImage:
    case RenderObject::Type::SVGInline:
    case RenderObject::Type::SVGInlineText:
    case RenderObject::Type::SVGPath:
    case RenderObject::Type::SVGRect:
    case RenderObject::Type::SVGResourceClipper:
    case RenderObject::Type::SVGResourceFEImage:
    case RenderObject::Type::SVGResourceFilter:
    case RenderObject::Type::SVGResourceFilterPrimitive:
    case RenderObject::Type::SVGResourceLinearGradient:
    case RenderObject::Type::SVGResourceMarker:
    case RenderObject::Type::SVGResourceMasker:
    case RenderObject::Type::SVGResourcePattern:
    case RenderObject::Type::SVGResourceRadialGradient:
    case RenderObject::Type::SVGTextPath:
    case RenderObject::Type::SVGTransformableContainer:
    case RenderObject::Type::SVGViewportContainer:
    case RenderObject::Type::LegacySVGEllipse:
    case RenderObject::Type::LegacySVGForeignObject:
    case RenderObject::Type::LegacySVGHiddenContainer:
    case RenderObject::Type::LegacySVGImage:
    case RenderObject::Type::LegacySVGPath:
    case RenderObject::Type::LegacySVGRect:
    case RenderObject::Type::LegacySVGResourceClipper:
    case RenderObject::Type::LegacySVGResourceFEImage:
    case RenderObject::Type::LegacySVGResourceFilter:
    case RenderObject::Type::LegacySVGResourceFilterPrimitive:
    case RenderObject::Type::LegacySVGResourceLinearGradient:
    case RenderObject::Type::LegacySVGResourceMarker:
    case RenderObject::Type::LegacySVGResourceMasker:
    case RenderObject::Type::LegacySVGResourcePattern:
    case RenderObject::Type::LegacySVGResourceRadialGradient:
    case RenderObject::Type::LegacySVGTransformableContainer:
    case RenderObject::Type::LegacySVGViewportContainer:
        ASSERT_NOT_REACHED();
        return false;
    }
    ASSERT_NOT_REACHED();
    return false;
}


bool hitTestSVG(RenderElement& renderer, const HitTestRequest& request, HitTestResult& result, const HitTestLocation& locationInContainer, const LayoutPoint& accumulatedOffset, HitTestAction action)
{
    ASSERT(renderer.isSVGRenderer() || renderer.isRenderSVGGradientStop());
    ASSERT(!renderer.isRenderOrLegacyRenderSVGRoot());

    if (CheckedPtr modelObject = dynamicDowncast<RenderSVGModelObject>(renderer))
        return modelObject->nodeAtPoint(request, result, locationInContainer, accumulatedOffset, action);
    if (CheckedPtr text = dynamicDowncast<RenderSVGText>(renderer))
        return text->nodeAtPoint(request, result, locationInContainer, accumulatedOffset, action);
    // Both engines' foreignObject.
    if (CheckedPtr block = dynamicDowncast<RenderBlock>(renderer))
        return BlockHitTester::hitTest(*block, request, result, locationInContainer, accumulatedOffset, action);
    // Legacy SVG hit tests its content through nodeAtFloatPoint(). Gradient stops, SVG inlines and text paths
    // aren't hit here.
    ASSERT(!is<LegacyRenderSVGModelObject>(renderer));
    return false;
}

static bool hitTestAllActionsAtOrigin(const RenderBox& box, const HitTestRequest& request, HitTestResult& result, const HitTestLocation& locationInContainer, const LayoutPoint& origin, HitTestFilter hitTestFilter)
{
    return hitTestInActionOrder(hitTestFilter, [&](HitTestAction action) {
        return hitTestAtOrigin(box, request, result, locationInContainer, origin, action);
    });
}

void paintAsStackingContainer(const RenderBox& box, PaintInfo& paintInfo, const LayoutPoint& paintOffset)
{
    paintAsStackingContainerAtOrigin(box, paintInfo, paintOffset + toLayoutSize(box.location()));
}

bool hitTestAllActions(const RenderBox& box, const HitTestRequest& request, HitTestResult& result, const HitTestLocation& locationInContainer, const LayoutPoint& accumulatedOffset, HitTestFilter hitTestFilter)
{
    return hitTestAllActionsAtOrigin(box, request, result, locationInContainer, accumulatedOffset + toLayoutSize(box.location()), hitTestFilter);
}

void paint(const RenderBox& renderer, PaintInfo& paintInfo, const LayoutPoint& paintOffset)
{
    paintAtOrigin(renderer, paintInfo, paintOffset + toLayoutSize(renderer.location()));
}

bool hitTest(const RenderBox& renderer, const HitTestRequest& request, HitTestResult& result, const HitTestLocation& locationInContainer, const LayoutPoint& accumulatedOffset, HitTestAction action)
{
    return hitTestAtOrigin(renderer, request, result, locationInContainer, accumulatedOffset + toLayoutSize(renderer.location()), action);
}

void paint(const DisplayIterator::Box& box, PaintInfo& paintInfo, const LayoutPoint& origin)
{
    paintAtOrigin(protect(box.renderer()), paintInfo, origin);
}

void paintAsStackingContainer(const DisplayIterator::Box& box, PaintInfo& paintInfo, const LayoutPoint& origin)
{
    paintAsStackingContainerAtOrigin(protect(box.renderer()), paintInfo, origin);
}

bool hitTest(const DisplayIterator::Box& box, const HitTestRequest& request, HitTestResult& result, const HitTestLocation& locationInContainer, const LayoutPoint& origin, HitTestAction action)
{
    return hitTestAtOrigin(protect(box.renderer()), request, result, locationInContainer, origin, action);
}

bool hitTestAllActions(const DisplayIterator::Box& box, const HitTestRequest& request, HitTestResult& result, const HitTestLocation& locationInContainer, const LayoutPoint& origin, HitTestFilter hitTestFilter)
{
    return hitTestAllActionsAtOrigin(protect(box.renderer()), request, result, locationInContainer, origin, hitTestFilter);
}

} // namespace Paint
} // namespace WebCore
