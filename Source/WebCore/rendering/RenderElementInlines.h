/**
 * Copyright (C) 2003-2023 Apple Inc. All rights reserved.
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

#include <WebCore/PseudoElement.h>
#include <WebCore/RenderBox.h>
#include <WebCore/RenderObjectDocument.h>
#include <WebCore/RenderObjectNode.h>
#include <WebCore/StyleComputedStyle+GettersInlines.h>
#include <WebCore/StyleOpacity.h>
#include <WebCore/StyleShapeOutside.h>
#include <WebCore/UsedStyle.h>

namespace WebCore {

inline UsedStyle RenderObject::usedStyle() const { return UsedStyle { *this }; }
inline UsedStyle RenderObject::firstLineUsedStyle() const
{
    return UsedStyle { *this, layoutBox().firstLineStyle() };
}
inline UsedStyle Layout::Box::usedStyle() const { return rendererForIntegration()->usedStyle(); }
inline UsedStyle Layout::Box::firstLineUsedStyle() const { return rendererForIntegration()->firstLineUsedStyle(); }
inline Overflow RenderElement::effectiveOverflowBlockDirection() const { return writingMode().isHorizontal() ? effectiveOverflowY() : effectiveOverflowX(); }
inline Overflow RenderElement::effectiveOverflowInlineDirection() const { return writingMode().isHorizontal() ? effectiveOverflowX() : effectiveOverflowY(); }
inline Element* RenderElement::element() const { return downcast<Element>(RenderObject::node()); }
inline Element* RenderElement::nonPseudoElement() const { return downcast<Element>(RenderObject::nonPseudoNode()); }

inline std::optional<FloatSize> RenderElement::usedZoomedImageSize() const
{
    auto size = usedImageSize();
    if (!size)
        return std::nullopt;
    size->scale(style().usedZoom());
    return size;
}

inline bool RenderElement::isFixedPositioned() const
{
    return isOutOfFlowPositioned() && style().position() == Style::PositionType::Fixed;
}

inline bool RenderElement::isAbsolutelyPositioned() const
{
    return isOutOfFlowPositioned() && isAbsoluteOrSpatialAbsolute(style().position());
}

inline bool RenderElement::isBlockLevelBox() const
{
    // block-level boxes are boxes that participate in a block formatting context.
    if (!is<RenderBox>(*this) || !style().display().isBlockType())
        return false;
    // The render tree parent of a block-level box inside an inline box is the inline box, but the block-level box participates in the block formatting context of the inline box's block container:
    // "When an inline box contains an in-flow block-level box, the inline box (and its inline ancestors within the same line box) are broken around the block-level box"
    // https://www.w3.org/TR/CSS2/visuren.html#anonymous-block-level
    CheckedPtr parent = this->parent();
    return parent && (parent->isRenderBlockFlow() || parent->isInlineBox());
}

inline bool RenderElement::isAnonymousBlock() const
{
    return isAnonymous()
        && (style().display() == Style::DisplayType::BlockFlow || style().display() == Style::DisplayType::BlockDeprecatedFlex)
        && !style().pseudoElementType()
        && isRenderBlock()
#if ENABLE(MATHML)
        && !isRenderMathMLBlock()
#endif
        && !isRenderFragmentedFlow()
        && !isRenderMultiColumnSet()
        && !isRenderView()
        && !isViewTransitionContainingBlock();
}

inline bool RenderElement::isBlockContainer() const
{
    return style().display().doesGenerateBlockContainer() && !isRenderReplaced();
}

inline bool RenderElement::isBlockBox() const
{
    // A block-level box that is also a block container.
    return isBlockLevelBox() && isBlockContainer();
}

inline bool RenderElement::hasPotentiallyScrollableOverflow() const
{
    // 'visible' is only ever paired with 'visible' or 'clip' (see Style::Adjuster::adjust), but 'clip'
    // may be paired with a scrollable value in the other axis (a single-axis scroll container).
    if (!hasNonVisibleOverflow() || (isRenderSVGRoot() && !isDocumentElementRenderer()) || isRenderSVGModelObject())
        return false;
    return isScrollableOverflow(style().overflowX()) || isScrollableOverflow(style().overflowY());
}

inline bool RenderElement::isBeforeContent() const
{
    // Text nodes don't have their own styles, so ignore the style on a text node.
    // if (isRenderText())
    //     return false;
    if (style().pseudoElementType() != PseudoElementType::Before)
        return false;
    return true;
}

inline bool RenderElement::isAfterContent() const
{
    // Text nodes don't have their own styles, so ignore the style on a text node.
    // if (isRenderText())
    //     return false;
    if (style().pseudoElementType() != PseudoElementType::After)
        return false;
    return true;
}

inline bool RenderElement::isBeforeOrAfterContent() const
{
    return isBeforeContent() || isAfterContent();
}

inline Element* RenderElement::generatingElement() const
{
    return isPseudoElement() ? downcast<PseudoElement>(*element()).hostElement() : element();
}

} // namespace WebCore
