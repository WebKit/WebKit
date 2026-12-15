/*
 * Copyright (C) 1999 Lars Knoll (knoll@kde.org)
 *           (C) 1999 Antti Koivisto (koivisto@kde.org)
 *           (C) 2007 David Smith (catfish.man@gmail.com)
 * Copyright (C) 2003-2026 Apple Inc. All rights reserved.
 * Copyright (C) 2014-2016 Google Inc. All rights reserved.
 * Copyright (C) Research In Motion Limited 2010. All rights reserved.
 * Copyright (C) 2026 Samuel Weinig <sam@webkit.org>
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Library General Public
 * License as published by the Free Software Foundation; either
 * version 2 of the License, or (at your option) any later version.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Library General Public License for more details.
 *
 * You should have received a copy of the GNU Library General Public License
 * along with this library; see the file COPYING.LIB.  If not, write to
 * the Free Software Foundation, Inc., 51 Franklin Street, Fifth Floor,
 * Boston, MA 02110-1301, USA.
 */

#pragma once

#include "DisplayIteratorBox.h"
#include "LayoutPoint.h"
#include "PaintPhase.h"
#include "RenderBlock.h"
#include <wtf/CheckedPtr.h>
#include <wtf/CheckedRef.h>
#include <wtf/OptionSet.h>
#include <wtf/Vector.h>

namespace WebCore {

class RenderBox;
class RenderView;
struct PaintInfo;

namespace LayoutIntegration {
class LineLayout;
}

namespace Paint {

// The static functions paint one block. paint() walks the block's subtree with PaintOrderIterator
// when the subtree can be iterated, using a BlockPainter instance for the walk.
class BlockPainter {
public:
    static void paintAtOrigin(const DisplayIterator::Box&, PaintInfo&, const LayoutPoint& origin);
    static void paint(const RenderBlock&, PaintInfo&, const LayoutPoint& paintOffset);

    enum class ContentsAction : uint8_t { Paint, Skip, Stop };
    // The block's parts of a phase before and after its contents.
    static ContentsAction paintBeforeContents(const DisplayIterator::Box&, const RenderBlock&, PaintInfo&, const LayoutPoint& paintOffset);
    static void paintAfterContents(const DisplayIterator::Box&, const RenderBlock&, PaintInfo&, const LayoutPoint& paintOffset);

    static void paintInlineChildren(const RenderBlock&, PaintInfo&, const LayoutPoint& scrolledOffset);
    static void paintChildren(const RenderBlock&, PaintInfo&, const LayoutPoint& scrolledOffset, PaintInfo& paintInfoForChildren);

    enum class PaintBlockType : bool { Block, StackingContainer };
    static void paintChild(const RenderBlock&, PaintInfo&, const DisplayIterator::Box& child, const LayoutPoint& origin, PaintInfo& paintInfoForChild, PaintBlockType = PaintBlockType::Block);
    static void paintFloat(PaintInfo&, const DisplayIterator::Box& floatBox, const LayoutPoint& origin);

    static void paintBlockLevelContentInInline(const RenderBlock&, PaintInfo&, const LayoutPoint& paintOffset);

    static PaintInfo paintInfoForBlockChildren(const RenderBlock&, const PaintInfo&);
    static void adjustPaintInfoForBlockChildren(const RenderBlock&, PaintInfo&);

    // Whether the containing block skips the child when painting its children in normal flow, because it is painted elsewhere or not at all.
    static bool isExcludedFromNormalFlowPainting(const RenderBox&);

    static bool isNonPaintingTraversalPhase(PaintPhase);
    static bool isVisualContentClippedOut(const DisplayIterator::Box&, const RenderBlock&, const PaintInfo&, const LayoutPoint& adjustedPaintOffset);
    static void paintOverflowControls(const RenderBlock&, const PaintInfo&, PaintPhase, const LayoutPoint& adjustedPaintOffset);

private:
    BlockPainter(const DisplayIterator::Box& root, PaintInfo&, const LayoutPoint& origin);

    void paintSubtree();

    // Paints the block's part of the current phase: before contents, contents, after contents.
    static void paintContentsAndDecorations(const DisplayIterator::Box&, const RenderBlock&, PaintInfo&, const LayoutPoint& paintOffset);

    static void paintView(const DisplayIterator::Box&, const RenderView&, PaintInfo&, const LayoutPoint& paintOffset);

    static LayoutPoint scrolledPaintOffset(const RenderBlock&, const LayoutPoint& paintOffset);
    static void paintContents(const RenderBlock&, PaintInfo&, const LayoutPoint& scrolledOffset);
    static void paintFloatsAndBlockLevelContentInInline(const RenderBlock&, PaintInfo&, const LayoutPoint& scrolledOffset, const LayoutIntegration::LineLayout&);
    static void paintColumnRules(const RenderBlock&, PaintInfo&, const LayoutPoint& scrolledOffset);
    static void paintExcludedChildrenInBorder(const RenderBlock&, PaintInfo&, const LayoutPoint& paintOffset);
    static void paintCarets(const RenderBlock&, PaintInfo&, const LayoutPoint& paintOffset);
    static void paintCaret(const RenderBlock&, PaintInfo&, const LayoutPoint& paintOffset, CaretType);

    // The parts of the paint info that adjustPaintInfoForBlockChildren() changes.
    struct PaintInfoState {
        PaintPhase phase;
        CheckedPtr<const RenderObject> subtreePaintRoot;
        OptionSet<PaintBehavior> paintBehavior;
    };
    struct Parent {
        // The paint info state before adjusting it for the enclosing block's children, restored by
        // popParent(). Unset for the root and for stacking containers, which save it themselves.
        std::optional<PaintInfoState> savedPaintInfoState;
        // The phase the block started with. The contents clip can split it, see contentsClipPhases().
        PaintPhase phase;
        bool pushedClip { false };
    };

    // Adjusts the paint info for the children of the enclosing block, if there is one.
    void pushParent(const RenderBlock* enclosingBlock);
    void popParent();
    Parent& parent() LIFETIME_BOUND { return m_parentStack.last(); }

    // A stacking container being painted, one walk per phase.
    struct StackingContainer {
        size_t depth;
        PaintInfoState savedPaintInfoState;
        // Unset when the walk keeps the phase it started with.
        std::optional<uint8_t> phaseIndex;
        bool savedContext { false };
    };
    bool beginStackingContainer(const RenderBlock&, const RenderBlock& enclosingBlock, const LayoutPoint& paintOffset, size_t depth);
    void endStackingContainer();

    const DisplayIterator::Box m_rootBox;
    const CheckedRef<const RenderBlock> m_root;
    PaintInfo& m_paintInfo;
    const LayoutPoint m_origin;
    Vector<Parent, 16> m_parentStack;
    Vector<StackingContainer, 4> m_stackingContainerStack;
};

} // namespace Paint
} // namespace WebCore
