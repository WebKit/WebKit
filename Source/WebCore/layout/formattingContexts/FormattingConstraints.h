/*
 * Copyright (C) 2021 Apple Inc. All rights reserved.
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

#include <WebCore/LayoutUnit.h>
#include <wtf/EnumSet.h>

namespace WebCore::Layout {

struct HorizontalConstraints {
    LayoutUnit logicalRight() const { return logicalLeft + logicalWidth; }

    LayoutUnit logicalLeft;
    LayoutUnit logicalWidth;
};

struct VerticalConstraints {
    LayoutUnit logicalTop;
    LayoutUnit logicalHeight;
};

struct ConstraintsForInFlowContent {
    ConstraintsForInFlowContent(HorizontalConstraints, LayoutUnit logicalTop);

    HorizontalConstraints horizontal() const { return m_horizontal; }
    LayoutUnit logicalTop() const { return m_logicalTop; }

    enum BaseTypeFlag : uint8_t {
        GenericContent,
        InlineContent,
        BlockContent
    };
    bool isConstraintsForInlineContent() const { return baseTypeFlags().contains(InlineContent); }
    bool isConstraintsForBlockContent() const { return baseTypeFlags().contains(BlockContent); }

protected:
    ConstraintsForInFlowContent(HorizontalConstraints, LayoutUnit logicalTop, EnumSet<BaseTypeFlag>);

private:
    EnumSet<BaseTypeFlag> baseTypeFlags() const { return EnumSet<BaseTypeFlag>::fromRaw(m_baseTypeFlags); }

    unsigned m_baseTypeFlags : 4; // EnumSet<BaseTypeFlag>
    HorizontalConstraints m_horizontal;
    LayoutUnit m_logicalTop;
};

// What a parent formatting context decides for an independent formatting context root it lays out, in the root's writing mode.
struct ConstraintsForIndependentFormattingContext {
    // The containing block (CSS 2.2 §10.1): percentages resolve against it, and no block size means an indefinite one (§10.5).
    LayoutUnit containingBlockInlineSize;
    std::optional<LayoutUnit> containingBlockBlockSize;
    // The containing block lays its children out again, the root included.
    bool relayoutChildren { false };
    // The border box inline size the parent formatting context decides (stretch-fit in a block formatting context, §10.3.3). Without it the
    // root's own formatting context sizes it.
    std::optional<LayoutUnit> borderBoxInlineSize;
    // The border box block size the parent formatting context decides, a replaced element's (ReplacedGeometry).
    std::optional<LayoutUnit> borderBoxBlockSize;
    // The border box inline size the stretch inline sizes of a block-level replaced element resolve to, which floats narrow (CSS 2.2 §9.5).
    std::optional<LayoutUnit> stretchFitBorderBoxInlineSize;
    // The block-start and block-end margins the parent formatting context decides, which the root's own formatting context reads: a quirks mode
    // body stretches to the viewport less them (RenderBox::computeLogicalHeight).
    LayoutUnit marginBefore;
    LayoutUnit marginAfter;
    // Those of its containing block, which a quirks mode body stretches to the viewport less too, from the root element.
    LayoutUnit containingBlockMarginBefore;
    LayoutUnit containingBlockMarginAfter;
    // What the content of the root reads where it looks past the root: the block size percentage block sizes resolve against through an auto
    // block size in quirks mode, and the available block sizes of the containing block, without and with its margins, borders and padding
    // (RenderBox::availableLogicalHeight).
    std::optional<LayoutUnit> contentPercentageBasis;
    LayoutUnit containingBlockAvailableBlockSize;
    LayoutUnit containingBlockAvailableBlockSizeIncludingMarginBorderPadding;
    // Where the border box starts in the strip of fragmentainers of the root whose content breaks into them (FragmentainerConstraints::stripLogicalTop),
    // when the root's own formatting context breaks its content across them too.
    std::optional<LayoutUnit> borderBoxStripLogicalTop;
};

struct ConstraintsForOutOfFlowContent {
    HorizontalConstraints horizontal;
    VerticalConstraints vertical;
    // Borders and padding are resolved against the containing block's content box as if the box was an in-flow box.
    LayoutUnit borderAndPaddingConstraints;
};

inline ConstraintsForInFlowContent::ConstraintsForInFlowContent(HorizontalConstraints horizontal, LayoutUnit logicalTop, EnumSet<BaseTypeFlag> baseTypeFlags)
    : m_baseTypeFlags(baseTypeFlags.toRaw())
    , m_horizontal(horizontal)
    , m_logicalTop(logicalTop)
{
}

inline ConstraintsForInFlowContent::ConstraintsForInFlowContent(HorizontalConstraints horizontal, LayoutUnit logicalTop)
    : ConstraintsForInFlowContent(horizontal, logicalTop, GenericContent)
{
}

enum class IntrinsicWidthMode {
    Minimum,
    Maximum
};

struct IntrinsicWidthConstraints {
    void expand(LayoutUnit horizontalValue);
    IntrinsicWidthConstraints& operator+=(const IntrinsicWidthConstraints&);
    IntrinsicWidthConstraints& operator+=(LayoutUnit);
    IntrinsicWidthConstraints& operator-=(const IntrinsicWidthConstraints&);
    IntrinsicWidthConstraints& operator-=(LayoutUnit);

    LayoutUnit minimum;
    LayoutUnit maximum;
};

inline void IntrinsicWidthConstraints::expand(LayoutUnit horizontalValue)
{
    minimum += horizontalValue;
    maximum += horizontalValue;
}

inline IntrinsicWidthConstraints& IntrinsicWidthConstraints::operator+=(const IntrinsicWidthConstraints& other)
{
    minimum += other.minimum;
    maximum += other.maximum;
    return *this;
}

inline IntrinsicWidthConstraints& IntrinsicWidthConstraints::operator+=(LayoutUnit value)
{
    expand(value);
    return *this;
}

inline IntrinsicWidthConstraints& IntrinsicWidthConstraints::operator-=(const IntrinsicWidthConstraints& other)
{
    minimum -= other.minimum;
    maximum -= other.maximum;
    return *this;
}

inline IntrinsicWidthConstraints& IntrinsicWidthConstraints::operator-=(LayoutUnit value)
{
    expand(-value);
    return *this;
}

}

#define SPECIALIZE_TYPE_TRAITS_LAYOUT_FORMATTING_CONSTRAINTS(ToValueTypeName, predicate) \
SPECIALIZE_TYPE_TRAITS_BEGIN(WebCore::Layout::ToValueTypeName) \
    static bool isType(const WebCore::Layout::ConstraintsForInFlowContent& constraints) { return constraints.predicate; } \
SPECIALIZE_TYPE_TRAITS_END()

