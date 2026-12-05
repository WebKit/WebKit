/*
 * Copyright (C) 2022 Apple Inc. All rights reserved.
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
#include "LayoutIntegrationInlineContentPainter.h"

#include "BlockPainter.h"
#include "EllipsisBoxPainter.h"
#include "InlineBoxPainter.h"
#include "InlineDisplayBoxInlines.h"
#include "InlineIteratorBoxInlines.h"
#include "InlineIteratorLineBoxInlines.h"
#include "LineSelection.h"
#include "OutlinePainter.h"
#include "PaintDispatcher.h"
#include "PaintInfo.h"
#include "PaintInfoInlines.h"
#include "RenderBox.h"
#include "RenderElementInlines.h"
#include "RenderLineBreak.h"
#include "StyleComputedStyle+GettersInlines.h"
#include "TextBoxPainter.h"
#include <wtf/Assertions.h>

namespace WebCore::LayoutIntegration {

InlineContentPainter::InlineContentPainter(PaintInfo& paintInfo, const LayoutPoint& paintOffset, const RenderBoxModelObject* inlineBoxWithLayer, const InlineContent& inlineContent, const RenderBlockFlow& root)
    : m_paintInfo(paintInfo)
    , m_paintOffset(paintOffset)
    , m_inlineBoxWithLayer(inlineBoxWithLayer)
    , m_inlineContent(inlineContent)
    , m_root(root)
{
    m_damageRect = m_paintInfo.rect;
    m_damageRect.moveBy(-m_paintOffset);
}

void InlineContentPainter::paintEllipsis(size_t lineIndex)
{
    if ((m_paintInfo.phase != PaintPhase::Foreground && m_paintInfo.phase != PaintPhase::TextClip) || root().usedStyle().visibility() != UsedVisibility::Visible)
        return;

    if (!m_paintInfo.shouldPaintWithinRoot(root()))
        return;

    auto lineBox = InlineIterator::LineBox { m_inlineContent, lineIndex };
    if (!lineBox.hasEllipsis())
        return;
    Paint::EllipsisBoxPainter { lineBox, m_paintInfo, m_paintOffset, root().selectionForegroundColor(), root().selectionBackgroundColor() }.paint();
}

void InlineContentPainter::paintDisplayBox(const InlineDisplay::Box& box)
{
    auto hasDamage = [&](auto& box) {
        auto rect = enclosingLayoutRect(box.inkOverflow());
        root().blockStartRelativeToPhysical(rect);
        // FIXME: This should test for intersection but horizontal ink overflow is miscomputed in a few cases (like with negative letter-spacing).
        return m_damageRect.maxY() > rect.y() && m_damageRect.y() < rect.maxY();
    };

    if (box.isFullyTruncated()) {
        // Fully truncated boxes are visually empty and they don't show their descendants either (unlike visibility property). 
        return;
    }

    if (box.isLineBreak()) {
        if (m_paintInfo.phase == PaintPhase::Accessibility) {
            CheckedPtr renderLineBreak = dynamicDowncast<RenderLineBreak>(box.layoutBox().rendererForIntegration());
            protect(m_paintInfo.accessibilityRegionContext())->takeBounds(renderLineBreak.get(), m_paintOffset);
        }
        return;
    }

    if (box.isInlineBox()) {
        if (!box.isVisible() || !hasDamage(box))
            return;
        // Don't paint inline boxes wrapping block-in-inline.
        if (m_inlineContent.isInlineBoxWrapperForBlockLevelBox(box))
            return;

        auto canSkipInlineBoxPainting = [&]() {
            if (m_paintInfo.phase != PaintPhase::Foreground)
                return false;

            // The root inline box only has to paint a background for ::first-line style.
            bool isFirstLineBox = !box.lineIndex();
            if (box.isRootInlineBox() && (!isFirstLineBox || &box.style() == &box.layoutBox().style()))
                return true;

            return false;
        }();

        if (canSkipInlineBoxPainting)
            return;

        auto inlineBoxPaintInfo = PaintInfo { m_paintInfo };
        inlineBoxPaintInfo.phase = m_paintInfo.phase == PaintPhase::ChildOutlines ? PaintPhase::Outline : m_paintInfo.phase;
        inlineBoxPaintInfo.outlineObjects = &m_outlineObjects;

        Paint::InlineBoxPainter { m_inlineContent, box, inlineBoxPaintInfo, m_paintOffset }.paint();
        return;
    }

    if (box.isText()) {
        // A selected box paints its selection over the line's selection extent, which can reach past its glyphs.
        auto hasSelectionDamage = [&] {
            CheckedPtr renderer = box.layoutBox().rendererForIntegration();
            if (renderer->selectionState() == RenderObject::HighlightState::None)
                return false;
            auto selectionRect = enclosingLayoutRect(LineSelection::physicalRect(InlineIterator::LineBox { m_inlineContent, box.lineIndex() }));
            return m_damageRect.maxY() > selectionRect.y() && m_damageRect.y() < selectionRect.maxY();
        };
        auto hasVisibleDamage = box.text().length() && box.isVisible() && (hasDamage(box) || hasSelectionDamage());
        if (!hasVisibleDamage)
            return;

        if (CheckedPtr subtreePaintRoot = m_paintInfo.subtreePaintRoot) {
            CheckedPtr renderer = box.layoutBox().rendererForIntegration();
            if (renderer != subtreePaintRoot && !renderer->isDescendantOf(subtreePaintRoot))
                return;
        }

        Paint::TextBoxPainter { m_inlineContent, box, protect(box.style()), m_paintInfo, m_paintOffset }.paint();
        return;
    }

    if (CheckedPtr renderer = dynamicDowncast<RenderBox>(box.layoutBox().rendererForIntegration()); renderer) {
        if (m_paintInfo.shouldPaintWithinRoot(*renderer)) {
            // FIXME: Painting should not require a non-const renderer.
            CheckedRef paintRenderer = const_cast<RenderBox&>(*renderer);
            auto childPaintOffset = paintOffsetForChild(*renderer);
            if (box.isBlockLevelBox()) {
                // Blocks-in-inline, which paint all of their fragments from their first line.
                if (!box.isFirstForLayoutBox())
                    return;
                auto paintInfoForChild = Paint::BlockPainter::paintInfoForBlockChildren(m_root, m_paintInfo);
                GraphicsContextStateSaver fragmentainerStateSaver(paintInfoForChild.context(), false);
                auto paintInfoForFragmentainer = std::optional<PaintInfo> { };
                if (paintInfoForChild.fragmentainer) {
                    paintInfoForFragmentainer = paintRenderer->paintInfoForFragmentainer(paintInfoForChild, childPaintOffset, fragmentainerStateSaver);
                    if (!paintInfoForFragmentainer)
                        return;
                }
                Paint::paint(paintRenderer.get(), paintInfoForFragmentainer ? *paintInfoForFragmentainer : paintInfoForChild, childPaintOffset);
            } else if (m_paintInfo.fragmentainer) {
                // Its line box decided the column it paints in, clipped at its inline-axis edges.
                auto paintInfo = PaintInfo { m_paintInfo };
                paintInfo.fragmentainer = std::nullopt;
                GraphicsContextStateSaver stateSaver(paintInfo.context());
                paintInfo.context().clip(m_paintInfo.fragmentainer->inlineAxisClipRect());
                Paint::paintAsStackingContainer(paintRenderer.get(), paintInfo, childPaintOffset);
            } else
                Paint::paintAsStackingContainer(paintRenderer.get(), m_paintInfo, childPaintOffset);
        }
    }
}

void InlineContentPainter::paint()
{
    auto layerPaintScope = LayerPaintScope { m_inlineBoxWithLayer };
    auto lastBoxLineIndex = std::optional<size_t> { };

    auto paintLineEndingEllipsisIfApplicable = [&](std::optional<size_t> currentLineIndex) {
        // Since line ending ellipsis belongs to the line structure but we don't have the concept of painting the line itself
        // let's paint it when we are either at the end of the content or finished painting a line with ellipsis.
        // While normally ellipsis is on the last line, -webkit-line-clamp can make us put ellipsis on any line.
        if (m_inlineBoxWithLayer) {
            // Line ending ellipsis is never on the inline box (with layer).
            return;
        }
        if (lastBoxLineIndex && (!currentLineIndex || *lastBoxLineIndex != currentLineIndex)) {
            GraphicsContextStateSaver stateSaver(m_paintInfo.context(), false);
            if (m_paintInfo.fragmentainer) {
                stateSaver.save();
                m_paintInfo.context().clip(m_paintInfo.fragmentainer->clipRect);
            }
            paintEllipsis(*lastBoxLineIndex);
        }
    };

    // A column that paints the fragments in it of the boxes that clone their decorations across columns (PaintInfo::fragmentainer) paints the
    // inline content like the strip of columns paints it: what of it is in the column, clipped at the column's edges it crosses.
    auto& fragmentainer = m_paintInfo.fragmentainer;
    auto paintDisplayBoxInFragmentainer = [&](auto& box) {
        auto rect = enclosingLayoutRect(box.inkOverflow());
        root().blockStartRelativeToPhysical(rect);
        rect.moveBy(m_paintOffset);
        auto& clipRect = fragmentainer->clipRect;
        auto [start, end] = fragmentainer->isHorizontal ? std::pair { rect.y(), rect.maxY() } : std::pair { rect.x(), rect.maxX() };
        auto [clipStart, clipEnd] = fragmentainer->isHorizontal ? std::pair { clipRect.y(), clipRect.maxY() } : std::pair { clipRect.x(), clipRect.maxX() };
        if (end <= clipStart || start >= clipEnd)
            return;
        GraphicsContextStateSaver stateSaver(m_paintInfo.context());
        m_paintInfo.context().clip(start < clipStart || end > clipEnd ? clipRect : fragmentainer->inlineAxisClipRect());
        paintDisplayBox(box);
    };

    for (auto& box : m_inlineContent.boxesForRect(m_damageRect)) {
        if (!box.layoutBox().rendererForIntegration()) {
            // No renderer means damaged content, and we should have bailed out earlier at LineLayout::paint.
            ASSERT_NOT_REACHED();
            return;
        }

        auto shouldPaintBoxForPhase = [&] {
            switch (m_paintInfo.phase) {
            case PaintPhase::ChildOutlines:
                return box.isNonRootInlineBox() || box.isBlockLevelBox();
            case PaintPhase::SelfOutline:
                return box.isRootInlineBox();
            case PaintPhase::Outline:
                return box.isInlineBox() || box.isBlockLevelBox();
            case PaintPhase::Mask:
                return box.isInlineBox();
            case PaintPhase::Float:
            case PaintPhase::ChildBlockBackground:
            case PaintPhase::ChildBlockBackgrounds:
                return box.isBlockLevelBox();
            case PaintPhase::EventRegion:
                // InlineBoxPainter is a no-op here; text and atomic inlines inherit its style.
                return !box.isInlineBox();
            default:
                return true;
            }
        };

        bool includedInPaintScope = layerPaintScope.testIsIncludesAndUpdate(box);

        if (includedInPaintScope && shouldPaintBoxForPhase()) {
            paintLineEndingEllipsisIfApplicable(box.lineIndex());
            if (fragmentainer && !box.isBlockLevelBox())
                paintDisplayBoxInFragmentainer(box);
            else
                paintDisplayBox(box);
        }
        lastBoxLineIndex = box.lineIndex();
    }
    paintLineEndingEllipsisIfApplicable({ });

    GraphicsContextStateSaver fragmentainerStateSaver(m_paintInfo.context(), false);
    if (fragmentainer && !m_outlineObjects.computeIsEmpty()) {
        fragmentainerStateSaver.save();
        m_paintInfo.context().clip(fragmentainer->clipRect);
    }
    Paint::OutlinePainter outlinePainter { m_paintInfo };
    for (CheckedRef inlineBox : m_outlineObjects)
        outlinePainter.paintOutline(inlineBox, m_paintOffset);
}

LayoutPoint InlineContentPainter::paintOffsetForChild(const RenderBox& childRenderer) const
{
    if (root().writingMode().isBlockFlipped())
        return root().blockStartRelativeToPhysicalForChild(childRenderer, m_paintOffset);
    return m_paintOffset;
}

const RenderBlock& InlineContentPainter::root() const
{
    return m_root;
}

LayerPaintScope::LayerPaintScope(const RenderBoxModelObject* inlineBoxWithLayer)
    : m_inlineBoxWithLayer(inlineBoxWithLayer ? &inlineBoxWithLayer->layoutBox() : nullptr)
{
}

bool LayerPaintScope::testIsIncludesAndUpdate(const InlineDisplay::Box& box)
{
    auto isInside = [](auto& displayBox, auto& inlineBox)
    {
        ASSERT(inlineBox.isInlineBox());

        if (displayBox.isRootInlineBox())
            return false;

        for (auto* box = &displayBox.layoutBox().parent(); box->isInlineBox(); box = &box->parent()) {
            if (box == &inlineBox)
                return true;
        }
        return false;
    };

    if (m_inlineBoxWithLayer == &box.layoutBox())
        return true;
    if (m_inlineBoxWithLayer && !isInside(box, *m_inlineBoxWithLayer))
        return false;
    if (m_currentExcludedInlineBox && isInside(box, *m_currentExcludedInlineBox))
        return false;

    if (box.isRootInlineBox())
        return true;

    m_currentExcludedInlineBox = nullptr;

    if (box.isText() || box.isLineBreak())
        return true;

    CheckedPtr renderer = dynamicDowncast<RenderLayerModelObject>(box.layoutBox().rendererForIntegration());
    bool hasSelfPaintingLayer = renderer && renderer->hasSelfPaintingLayer();

    if (hasSelfPaintingLayer && box.isNonRootInlineBox())
        m_currentExcludedInlineBox = &downcast<Layout::ElementBox>(box.layoutBox());

    return !hasSelfPaintingLayer;
}

}
