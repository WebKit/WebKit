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
#include "BlockPaintOrderIterator.h"

#include "RenderBlockFlow.h"
#include "RenderBoxInlines.h"

namespace WebCore {
namespace Paint {

static bool isIterableBlockType(const RenderObject& renderer)
{
    // Blocks that the generic RenderBlock code paints and hit tests.
    switch (renderer.type()) {
    case RenderObject::Type::BlockFlow:
    case RenderObject::Type::FlexibleBox:
    case RenderObject::Type::Grid:
    case RenderObject::Type::ListItem:
    case RenderObject::Type::MultiColumnFlow:
    case RenderObject::Type::TableCaption:
    case RenderObject::Type::TableCell:
        return true;
    default:
        return false;
    }
}

bool BlockPaintOrderIterator::canIterate(const RenderBlock& block)
{
    return isIterableBlockType(block);
}

BlockPaintOrderIterator::BlockPaintOrderIterator(const DisplayIterator::BlockBox& root, const LayoutPoint& origin, Direction direction, FloatOrder floatOrder)
    : m_direction(direction)
    , m_floatOrder(floatOrder)
{
    CheckedRef block = root.renderer();
    ASSERT(canIterate(block));
    m_parentStack.append({ root, block, origin });
}

LayoutPoint BlockPaintOrderIterator::scrolledOffset() const
{
    CheckedRef block = parent().block;
    auto offset = parent().paintOffset;
    offset.moveBy(-block->scrollPosition());
    return offset;
}

const RenderBlock* BlockPaintOrderIterator::enclosingBlock() const
{
    if (m_parentStack.size() < 2)
        return nullptr;
    return m_parentStack[m_parentStack.size() - 2].block.ptr();
}

const DisplayIterator::UnfragmentedBox& BlockPaintOrderIterator::childBox() const
{
    ASSERT(event() == Event::Child);
    return *parent().child;
}

LayoutPoint BlockPaintOrderIterator::childOrigin() const
{
    ASSERT(event() == Event::Child);
    return scrolledOffset() + parent().child->offsetInParent();
}

void BlockPaintOrderIterator::skipBlock()
{
    ASSERT(event() == Event::EnterBlock);
    parent().skip = Skip::Block;
}

void BlockPaintOrderIterator::skipContents()
{
    ASSERT(event() == firstSelfEvent());
    parent().skip = Skip::Contents;
}

void BlockPaintOrderIterator::skipToLeave()
{
    ASSERT(event() == firstSelfEvent());
    parent().skip = Skip::ToLeave;
}

void BlockPaintOrderIterator::reenterBlock()
{
    ASSERT(event() == Event::LeaveBlock && isStackingContainer());
    parent().skip = Skip::Reenter;
}

void BlockPaintOrderIterator::beginContents()
{
    CheckedRef block = parent().block;
    if (block->childrenInline()) {
        parent().event = Event::InlineContent;
        return;
    }
    // Forward, the floats come in the second pass, in reverse in the first.
    parent().isFloatsPass = m_floatOrder == FloatOrder::AfterOtherChildren && m_direction == Direction::Reverse;
    parent().child = firstChild(parent().box);
    advanceToChild();
}

DisplayIterator::UnfragmentedBoxIterator BlockPaintOrderIterator::firstChild(const DisplayIterator::UnfragmentedBox& box) const
{
    return m_direction == Direction::Forward ? DisplayIterator::firstChildFor(box) : DisplayIterator::lastChildFor(box);
}

void BlockPaintOrderIterator::traverseToNextChild(DisplayIterator::UnfragmentedBoxIterator& child) const
{
    if (m_direction == Direction::Forward)
        child.traverseNextSibling();
    else
        child.traversePreviousSibling();
}

bool BlockPaintOrderIterator::isInCurrentPass(const RenderBox& child) const
{
    // Grid and flex items don't float.
    if (m_floatOrder == FloatOrder::TreeOrder || !is<RenderBlockFlow>(parent().block))
        return true;
    return child.isFloating() == parent().isFloatsPass;
}

void BlockPaintOrderIterator::advanceToChild()
{
    for (auto& child = parent().child; child; traverseToNextChild(child)) {
        CheckedRef renderer = child->renderer();
        if (renderer->hasSelfPaintingLayer())
            continue;
        if (!isInCurrentPass(renderer)) {
            parent().hasChildForOtherPass = true;
            continue;
        }

        visitChild();
        return;
    }
    if (m_floatOrder == FloatOrder::AfterOtherChildren) {
        bool firstPassWasFloats = m_direction == Direction::Reverse;
        // Most blocks have no floats, so there is often nothing for the second pass.
        if (parent().isFloatsPass == firstPassWasFloats && parent().hasChildForOtherPass) {
            parent().isFloatsPass = !firstPassWasFloats;
            CheckedRef block = parent().block;
            parent().child = firstChild(parent().box);
            advanceToChild();
            return;
        }
    }
    parent().child = { };
    parent().event = lastSelfEvent();
}

void BlockPaintOrderIterator::visitChild()
{
    auto& child = parent().child;
    CheckedRef renderer = child->renderer();
    CheckedPtr childBlock = dynamicDowncast<RenderBlock>(renderer);
    if (!childBlock || !isIterableBlockType(*childBlock)) {
        parent().event = Event::Child;
        return;
    }

    auto childPaintOffset = scrolledOffset() + child->offsetInParent();
    // Floats and grid and flex items paint all their phases at once.
    bool isStackingContainer = renderer->isFloating() || !is<RenderBlockFlow>(parent().block);
    // May reallocate the parent stack.
    m_parentStack.append({ uncheckedDowncast<DisplayIterator::BlockBox>(*child), *childBlock, childPaintOffset });
    parent().isStackingContainer = isStackingContainer;
}

void BlockPaintOrderIterator::continueAfterChild()
{
    // The current child was either entered as a parent or reported as an opaque item.
    traverseToNextChild(parent().child);
    advanceToChild();
}

void BlockPaintOrderIterator::popParent()
{
    m_parentStack.removeLast();
    if (!m_parentStack.isEmpty())
        continueAfterChild();
}

BlockPaintOrderIterator& BlockPaintOrderIterator::traverseNext()
{
    // Forward: EnterBlock, BeforeContents, contents, AfterContents, LeaveBlock.
    // Reverse: EnterBlock, AfterContents, contents in reverse, BeforeContents, LeaveBlock.
    auto event = parent().event;
    if (event == Event::EnterBlock) {
        if (parent().skip == Skip::Block)
            popParent();
        else
            parent().event = firstSelfEvent();
        return *this;
    }
    if (event == firstSelfEvent()) {
        switch (std::exchange(parent().skip, Skip::None)) {
        case Skip::None:
            beginContents();
            break;
        case Skip::Contents:
            parent().event = lastSelfEvent();
            break;
        case Skip::ToLeave:
            parent().event = Event::LeaveBlock;
            break;
        case Skip::Block:
        case Skip::Reenter:
            ASSERT_NOT_REACHED();
            break;
        }
        return *this;
    }
    if (event == lastSelfEvent()) {
        parent().event = Event::LeaveBlock;
        return *this;
    }
    switch (event) {
    case Event::InlineContent:
        parent().event = lastSelfEvent();
        break;
    case Event::Child:
        continueAfterChild();
        break;
    case Event::LeaveBlock:
        if (parent().skip == Skip::Reenter) {
            auto& reentered = parent();
            reentered = { reentered.box, reentered.block, reentered.paintOffset };
            reentered.isStackingContainer = true;
            break;
        }
        popParent();
        break;
    case Event::EnterBlock:
    case Event::BeforeContents:
    case Event::AfterContents:
        ASSERT_NOT_REACHED();
        break;
    }
    return *this;
}

} // namespace Paint
} // namespace WebCore
