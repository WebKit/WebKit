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
#include "RenderMultiColumnSet.h"
#include "RenderMultiColumnSpannerPlaceholder.h"
#include "RenderObjectTypeSwitch.h"
#include "RenderReplaced.h"
#include "RenderReplica.h"
#include "RenderSVGForeignObject.h"
#include "RenderSVGModelObject.h"
#include "RenderSVGRoot.h"
#include "RenderSVGText.h"
#include "RenderTable.h"
#include "RenderTableCell.h"
#include "RenderTableCol.h"
#include "RenderTableRow.h"
#include "RenderTableSection.h"
#include "RenderTextControlMultiLine.h"
#include "RenderTextControlSingleLine.h"
#include "ReplacedHitTester.h"
#include "ReplacedPainter.h"
#include "ReplicaPainter.h"
#include "StyleComputedStyle+GettersInlines.h"
#include "TableHitTester.h"
#include "TablePainter.h"

namespace WebCore {
namespace Paint {

// The core dispatch takes the box's border box origin. The painters that still add the box's location themselves get
// the parent's offset.
static void paintAtOrigin(const DisplayIterator::UnfragmentedBox& box, PaintInfo& paintInfo, const LayoutPoint& origin)
{
    CheckedRef renderer = box.renderer();
    auto paintOffset = origin - toLayoutSize(renderer->location());
    switchOnType(renderer.get(),
        [&](const RenderTableCell&) {
            ASSERT(paintInfo.phase != PaintPhase::CollapsedTableBorders);
            BlockPainter::paintAtOrigin(downcast<DisplayIterator::BlockBox>(box), paintInfo, origin);
        },
        [&](const RenderTable&) {
            TablePainter::paintTable(downcast<DisplayIterator::TableBox>(box), paintInfo, origin);
        },
        [&](const RenderTableSection&) {
            TablePainter::paintSection(downcast<DisplayIterator::TableSectionBox>(box), paintInfo, origin);
        },
        [&](const RenderTableRow&) {
            TablePainter::paintRow(downcast<DisplayIterator::TableRowBox>(box), paintInfo, origin);
        },
        [](const RenderMultiColumnSet&) { },
#if ENABLE(MATHML)
        [&](const RenderMathMLOperator&) {
            MathMLPainter::paintOperator(box, paintInfo, origin);
        },
        [&](const RenderMathMLToken&) {
            MathMLPainter::paintToken(box, paintInfo, origin);
        },
        [&](const RenderMathMLFraction&) {
            MathMLPainter::paintFraction(box, paintInfo, origin);
        },
        [&](const RenderMathMLMenclose&) {
            MathMLPainter::paintMenclose(box, paintInfo, origin);
        },
        [&](const RenderMathMLRoot&) {
            MathMLPainter::paintRoot(box, paintInfo, origin);
        },
#endif
        [&](const RenderSVGText& text) {
            // SVG text is normally below an SVG root but an SVG text document element gets a renderer.
            paintSVG(protect(mutableSVGRenderer(text)), paintInfo, paintOffset);
        },
        [](const RenderSVGForeignObject&) {
            // Painted by paintSVG() from its SVG root.
            ASSERT_NOT_REACHED();
            return;
        },
        [](const LegacyRenderSVGForeignObject&) {
            // Painted by paintSVG() from its SVG root.
            ASSERT_NOT_REACHED();
            return;
        },
        [&](const RenderBlock&) {
            BlockPainter::paintAtOrigin(downcast<DisplayIterator::BlockBox>(box), paintInfo, origin);
        },
        [&](const RenderSVGRoot& root) {
            protect(mutableSVGRenderer(root))->paint(paintInfo, paintOffset);
        },
        [&](const RenderReplaced&) {
            ReplacedPainter::paint(downcast<DisplayIterator::ReplacedBox>(box), paintInfo, origin);
        },
        [&](const RenderFrameSet&) {
            FrameSetPainter::paint(box, paintInfo, origin);
        },
        [&](const RenderReplica&) {
            ReplicaPainter::paint(box, paintInfo, origin);
        },
        [](const RenderMultiColumnSpannerPlaceholder&) { },
        [](const RenderTableCol&) { }
    );
}

bool isBoxTreeBox(const RenderObject& renderer)
{
    return is<RenderBox>(renderer) && !renderer.isRenderSVGBlock();
}

void paint(RenderLayerModelObject& renderer, PaintInfo& paintInfo, const LayoutPoint& paintOffset)
{
    if (isBoxTreeBox(renderer)) {
        CheckedRef box = downcast<RenderBox>(renderer);
        paintAtOrigin(*DisplayIterator::rootBoxFor(box), paintInfo, paintOffset + toLayoutSize(box->location()));
        return;
    }
    paintSVG(renderer, paintInfo, paintOffset);
}

void paintSVG(RenderElement& renderer, PaintInfo& paintInfo, const LayoutPoint& paintOffset)
{
    ASSERT(renderer.isSVGRenderer() || renderer.isRenderSVGGradientStop());
    ASSERT(!renderer.isRenderOrLegacyRenderSVGRoot());

    switchOnType(renderer,
        [&](RenderSVGModelObject& modelObject) {
            modelObject.paint(paintInfo, paintOffset);
        },
        [&](LegacyRenderSVGModelObject& modelObject) {
            modelObject.paint(paintInfo, paintOffset);
        },
        [&](RenderSVGText& text) {
            text.paint(paintInfo, paintOffset);
        },
        [&](RenderSVGForeignObject& foreignObject) {
            foreignObject.paint(paintInfo, paintOffset);
        },
        [&](LegacyRenderSVGForeignObject& foreignObject) {
            foreignObject.paint(paintInfo, paintOffset);
        },
        [](RenderElement&) {
            // Gradient stops, SVG inlines and text paths paint nothing here.
        }
    );
}

static inline void paintPhase(const DisplayIterator::UnfragmentedBox& box, PaintPhase phase, PaintInfo& paintInfo, const LayoutPoint& origin)
{
    paintInfo.phase = phase;
    paintAtOrigin(box, paintInfo, origin);
}

static void paintAsStackingContainerAtOrigin(const DisplayIterator::UnfragmentedBox& box, PaintInfo& paintInfo, const LayoutPoint& origin)
{
    // Paint all phases atomically, as though the element established its own stacking context.
    // (See Appendix E.2, section 6.4 on inline block/table/replaced elements in the CSS2.1 specification.)
    // This is also used by other elements (e.g. flex items and grid items).
    PaintPhase paintPhaseToUse = box.renderer().isExcludedAndPlacedInBorder() ? paintInfo.phase : PaintPhase::Foreground;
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

static bool hitTestAtOrigin(const DisplayIterator::UnfragmentedBox& box, const HitTestRequest& request, HitTestResult& result, const HitTestLocation& locationInContainer, const LayoutPoint& origin, HitTestAction action)
{
    CheckedRef renderer = box.renderer();
    auto accumulatedOffset = origin - toLayoutSize(renderer->location());
    return switchOnType(renderer.get(),
        [&](const RenderTable&) {
            return TableHitTester::hitTestTable(downcast<DisplayIterator::TableBox>(box), request, result, locationInContainer, origin, action);
        },
        [&](const RenderTableSection&) {
            return TableHitTester::hitTestSection(downcast<DisplayIterator::TableSectionBox>(box), request, result, locationInContainer, origin, action);
        },
        [&](const RenderTableRow&) {
            return TableHitTester::hitTestRow(downcast<DisplayIterator::TableRowBox>(box), request, result, locationInContainer, origin, action);
        },
        [&](const RenderListBox&) {
            return FormControlHitTester::hitTestListBox(box, request, result, locationInContainer, origin, action);
        },
        [&](const RenderTextControlMultiLine&) {
            return FormControlHitTester::hitTestTextControlMultiLine(box, request, result, locationInContainer, origin, action);
        },
        [&](const RenderTextControlSingleLine&) {
            return FormControlHitTester::hitTestTextControlSingleLine(box, request, result, locationInContainer, origin, action);
        },
        [&](const RenderSVGText& text) {
            // SVG text is normally below an SVG root but an SVG text document element gets a renderer.
            return hitTestSVG(protect(mutableSVGRenderer(text)), request, result, locationInContainer, accumulatedOffset, action);
        },
        [](const RenderSVGForeignObject&) {
            // Hit tested by hitTestSVG() from its SVG root.
            ASSERT_NOT_REACHED();
            return false;
        },
        [](const LegacyRenderSVGForeignObject&) {
            // Hit tested by hitTestSVG() from its SVG root.
            ASSERT_NOT_REACHED();
            return false;
        },
        [&](const RenderBlock&) {
            return BlockHitTester::hitTestAtOrigin(downcast<DisplayIterator::BlockBox>(box), request, result, locationInContainer, origin, action);
        },
        [&](const RenderSVGRoot& root) {
            return protect(mutableSVGRenderer(root))->nodeAtPoint(request, result, locationInContainer, accumulatedOffset, action);
        },
        [&](const LegacyRenderSVGRoot& root) {
            return protect(mutableSVGRenderer(root))->nodeAtPoint(request, result, locationInContainer, accumulatedOffset, action);
        },
        [&](const RenderReplaced&) {
            return ReplacedHitTester::hitTest(downcast<DisplayIterator::ReplacedBox>(box), request, result, locationInContainer, origin, action);
        },
        [&](const RenderFrameSet&) {
            return BoxHitTester::hitTest(box, request, result, locationInContainer, origin, action);
        },
        [&](const RenderMultiColumnSpannerPlaceholder&) {
            return BoxHitTester::hitTest(box, request, result, locationInContainer, origin, action);
        },
        [&](const RenderReplica&) {
            return BoxHitTester::hitTest(box, request, result, locationInContainer, origin, action);
        },
        [&](const RenderTableCol&) {
            return BoxHitTester::hitTest(box, request, result, locationInContainer, origin, action);
        }
    );
}


bool hitTestSVG(RenderElement& renderer, const HitTestRequest& request, HitTestResult& result, const HitTestLocation& locationInContainer, const LayoutPoint& accumulatedOffset, HitTestAction action)
{
    ASSERT(renderer.isSVGRenderer() || renderer.isRenderSVGGradientStop());
    ASSERT(!renderer.isRenderOrLegacyRenderSVGRoot());

    return switchOnType(renderer,
        [&](RenderSVGModelObject& modelObject) {
            return modelObject.nodeAtPoint(request, result, locationInContainer, accumulatedOffset, action);
        },
        [&](RenderSVGText& text) {
            return text.nodeAtPoint(request, result, locationInContainer, accumulatedOffset, action);
        },
        [&](RenderBlock& block) {
            // Both engines' foreignObject.
            return BlockHitTester::hitTest(block, request, result, locationInContainer, accumulatedOffset, action);
        },
        [](LegacyRenderSVGModelObject&) {
            // Legacy SVG hit tests its content through nodeAtFloatPoint().
            ASSERT_NOT_REACHED();
            return false;
        },
        [](RenderElement&) {
            // Gradient stops, SVG inlines and text paths aren't hit here.
            return false;
        }
    );
}

static bool hitTestAllActionsAtOrigin(const DisplayIterator::UnfragmentedBox& box, const HitTestRequest& request, HitTestResult& result, const HitTestLocation& locationInContainer, const LayoutPoint& origin, HitTestFilter hitTestFilter)
{
    return hitTestInActionOrder(hitTestFilter, [&](HitTestAction action) {
        return hitTestAtOrigin(box, request, result, locationInContainer, origin, action);
    });
}

void paint(const DisplayIterator::UnfragmentedBox& box, PaintInfo& paintInfo, const LayoutPoint& origin)
{
    paintAtOrigin(box, paintInfo, origin);
}

void paintAsStackingContainer(const DisplayIterator::UnfragmentedBox& box, PaintInfo& paintInfo, const LayoutPoint& origin)
{
    paintAsStackingContainerAtOrigin(box, paintInfo, origin);
}

bool hitTest(const DisplayIterator::UnfragmentedBox& box, const HitTestRequest& request, HitTestResult& result, const HitTestLocation& locationInContainer, const LayoutPoint& origin, HitTestAction action)
{
    return hitTestAtOrigin(box, request, result, locationInContainer, origin, action);
}

bool hitTestAllActions(const DisplayIterator::UnfragmentedBox& box, const HitTestRequest& request, HitTestResult& result, const HitTestLocation& locationInContainer, const LayoutPoint& origin, HitTestFilter hitTestFilter)
{
    return hitTestAllActionsAtOrigin(box, request, result, locationInContainer, origin, hitTestFilter);
}

} // namespace Paint
} // namespace WebCore
