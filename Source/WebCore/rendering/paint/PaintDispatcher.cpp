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
static void paintAtOrigin(const RenderBox& renderer, PaintInfo& paintInfo, const LayoutPoint& origin)
{
    auto paintOffset = origin - toLayoutSize(renderer.location());
    switchOnType(renderer,
        [&](const RenderTableCell& cell) {
            ASSERT(paintInfo.phase != PaintPhase::CollapsedTableBorders);
            BlockPainter::paintAtOrigin(cell, paintInfo, origin);
        },
        [&](const RenderTable& table) {
            TablePainter::paint(table, paintInfo, origin);
        },
        [&](const RenderTableSection& section) {
            TablePainter::paint(section, paintInfo, origin);
        },
        [&](const RenderTableRow& row) {
            TablePainter::paint(row, paintInfo, paintOffset);
        },
        [](const RenderMultiColumnSet&) { },
#if ENABLE(MATHML)
        [&](const RenderMathMLOperator& mathOperator) {
            MathMLPainter::paintOperator(mathOperator, paintInfo, origin);
        },
        [&](const RenderMathMLToken& token) {
            MathMLPainter::paintToken(token, paintInfo, origin);
        },
        [&](const RenderMathMLFraction& fraction) {
            MathMLPainter::paintFraction(fraction, paintInfo, origin);
        },
        [&](const RenderMathMLMenclose& menclose) {
            MathMLPainter::paintMenclose(menclose, paintInfo, origin);
        },
        [&](const RenderMathMLRoot& root) {
            MathMLPainter::paintRoot(root, paintInfo, origin);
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
        [&](const RenderBlock& block) {
            BlockPainter::paintAtOrigin(block, paintInfo, origin);
        },
        [&](const RenderSVGRoot& root) {
            protect(mutableSVGRenderer(root))->paint(paintInfo, paintOffset);
        },
        [&](const RenderReplaced& replaced) {
            ReplacedPainter::paint(replaced, paintInfo, paintOffset);
        },
        [&](const RenderFrameSet& frameSet) {
            FrameSetPainter::paint(frameSet, paintInfo, paintOffset);
        },
        [&](const RenderReplica& replica) {
            ReplicaPainter::paint(replica, paintInfo, paintOffset);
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
    return switchOnType(renderer,
        [&](const RenderTable& table) {
            return TableHitTester::hitTest(table, request, result, locationInContainer, origin, action);
        },
        [&](const RenderTableSection& section) {
            return TableHitTester::hitTest(section, request, result, locationInContainer, origin, action);
        },
        [&](const RenderTableRow& row) {
            return TableHitTester::hitTest(row, request, result, locationInContainer, accumulatedOffset, action);
        },
        [&](const RenderListBox& listBox) {
            return FormControlHitTester::hitTestListBox(listBox, request, result, locationInContainer, origin, action);
        },
        [&](const RenderTextControlMultiLine& textControl) {
            return FormControlHitTester::hitTestTextControlMultiLine(textControl, request, result, locationInContainer, origin, action);
        },
        [&](const RenderTextControlSingleLine& textControl) {
            return FormControlHitTester::hitTestTextControlSingleLine(textControl, request, result, locationInContainer, origin, action);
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
        [&](const RenderBlock& block) {
            return BlockHitTester::hitTestAtOrigin(block, request, result, locationInContainer, origin, action);
        },
        [&](const RenderSVGRoot& root) {
            return protect(mutableSVGRenderer(root))->nodeAtPoint(request, result, locationInContainer, accumulatedOffset, action);
        },
        [&](const LegacyRenderSVGRoot& root) {
            return protect(mutableSVGRenderer(root))->nodeAtPoint(request, result, locationInContainer, accumulatedOffset, action);
        },
        [&](const RenderReplaced& replaced) {
            return ReplacedHitTester::hitTest(replaced, request, result, locationInContainer, accumulatedOffset, action);
        },
        [&](const RenderFrameSet& frameSet) {
            return BoxHitTester::hitTest(frameSet, request, result, locationInContainer, accumulatedOffset, action);
        },
        [&](const RenderMultiColumnSpannerPlaceholder& placeholder) {
            return BoxHitTester::hitTest(placeholder, request, result, locationInContainer, accumulatedOffset, action);
        },
        [&](const RenderReplica& replica) {
            return BoxHitTester::hitTest(replica, request, result, locationInContainer, accumulatedOffset, action);
        },
        [&](const RenderTableCol& column) {
            return BoxHitTester::hitTest(column, request, result, locationInContainer, accumulatedOffset, action);
        }
    );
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
