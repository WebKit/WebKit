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
#include "UsedStyle.h"

#include "RenderBlock.h"
#include "RenderBoxInlines.h"
#include "RenderBoxModelObject.h"
#include "StyleComputedStyle+GettersInlines.h"
#include "UsedStyleReferenceSize.h"

namespace WebCore {

LayoutUnit UsedStyleProperties::resolveReferenceSize(ReferenceSize referenceSize) const
{
    switch (referenceSize) {
    case ReferenceSize::ContainingBlockLogicalWidth: {
        // The inline size of the containing block, as used to resolve percentage margins/padding.
        // containingBlockLogicalWidthForContent() handles out-of-flow, grid items and table cells
        // correctly (not just containingBlock()->contentBoxLogicalWidth()).
        // SVG renderers that aren't box model objects have no CSS box to resolve against.
        CheckedPtr renderBoxModelObject = dynamicDowncast<RenderBoxModelObject>(m_renderer.get());
        if (!renderBoxModelObject)
            return 0_lu;
        return renderBoxModelObject->containingBlockLogicalWidthForContent();
    }
    }

    ASSERT_NOT_REACHED();
    return 0_lu;
}

static constexpr ContentPosition contentPosition(CSS::Keyword::Center) { return ContentPosition::Center; }
static constexpr ContentPosition contentPosition(CSS::Keyword::Start) { return ContentPosition::Start; }
static constexpr ContentPosition contentPosition(CSS::Keyword::End) { return ContentPosition::End; }
static constexpr ContentPosition contentPosition(CSS::Keyword::FlexStart) { return ContentPosition::FlexStart; }
static constexpr ContentPosition contentPosition(CSS::Keyword::FlexEnd) { return ContentPosition::FlexEnd; }
static constexpr ContentPosition contentPosition(CSS::Keyword::Left) { return ContentPosition::Left; }
static constexpr ContentPosition contentPosition(CSS::Keyword::Right) { return ContentPosition::Right; }

// https://drafts.csswg.org/css-align-3/#distribution-values
template<typename ContentAlignment>
static StyleContentAlignmentData resolveContentAlignment(const ContentAlignment& value, const RenderObject& renderer)
{
    return value.switchOn(
        [&](CSS::Keyword::Normal) -> StyleContentAlignmentData {
            // normal behaves as stretch in flex and grid containers, and as start in block containers.
            if (renderer.isRenderFlexibleBox() || renderer.isRenderGrid())
                return { ContentPosition::Normal, ContentDistribution::Stretch };
            return { ContentPosition::Normal, ContentDistribution::Default };
        },
        [](CSS::Keyword::Baseline) -> StyleContentAlignmentData {
            return { ContentPosition::Baseline, ContentDistribution::Default };
        },
        [](const SpaceSeparatedTuple<CSS::Keyword::Last, CSS::Keyword::Baseline>&) -> StyleContentAlignmentData {
            return { ContentPosition::LastBaseline, ContentDistribution::Default };
        },
        [](CSS::Keyword::SpaceBetween) -> StyleContentAlignmentData {
            return { ContentPosition::Normal, ContentDistribution::SpaceBetween };
        },
        [](CSS::Keyword::SpaceAround) -> StyleContentAlignmentData {
            return { ContentPosition::Normal, ContentDistribution::SpaceAround };
        },
        [](CSS::Keyword::SpaceEvenly) -> StyleContentAlignmentData {
            return { ContentPosition::Normal, ContentDistribution::SpaceEvenly };
        },
        [](CSS::Keyword::Stretch) -> StyleContentAlignmentData {
            return { ContentPosition::Normal, ContentDistribution::Stretch };
        },
        []<typename Keyword>(const SpaceSeparatedTuple<CSS::Keyword::Unsafe, Keyword>&) -> StyleContentAlignmentData {
            return { contentPosition(Keyword { }), ContentDistribution::Default, OverflowAlignment::Unsafe };
        },
        []<typename Keyword>(const SpaceSeparatedTuple<CSS::Keyword::Safe, Keyword>&) -> StyleContentAlignmentData {
            return { contentPosition(Keyword { }), ContentDistribution::Default, OverflowAlignment::Safe };
        },
        [](const auto& keyword) -> StyleContentAlignmentData {
            return { contentPosition(keyword), ContentDistribution::Default };
        }
    );
}

StyleContentAlignmentData UsedStyle::alignContent() const
{
    // align-content: normal centers the contents of a button or menu list.
    if (computedStyle().alignContent().isNormal() && (m_renderer->isRenderButton() || m_renderer->isRenderMenuList()))
        return { ContentPosition::Center, ContentDistribution::Default, OverflowAlignment::Safe };
    return resolveContentAlignment(computedStyle().alignContent(), m_renderer.get());
}

StyleContentAlignmentData UsedStyle::justifyContent() const
{
    return resolveContentAlignment(computedStyle().justifyContent(), m_renderer.get());
}

UsedFloat UsedStyle::floating() const
{
    auto writingMode = m_renderer->containingBlock()->writingMode();
    switch (computedStyle().floating()) {
    case Float::None:
        return UsedFloat::None;
    case Float::Left:
        return writingMode.isLogicalLeftLineLeft() ? UsedFloat::Left : UsedFloat::Right;
    case Float::Right:
        return writingMode.isLogicalLeftLineLeft() ? UsedFloat::Right : UsedFloat::Left;
    case Float::InlineStart:
        return writingMode.isLogicalLeftInlineStart() ? UsedFloat::Left : UsedFloat::Right;
    case Float::InlineEnd:
        return writingMode.isLogicalLeftInlineStart() ? UsedFloat::Right : UsedFloat::Left;
    }

    RELEASE_ASSERT_NOT_REACHED();
}

UsedClear UsedStyle::clear() const
{
    auto writingMode = m_renderer->containingBlock()->writingMode();
    switch (computedStyle().clear()) {
    case Clear::None:
        return UsedClear::None;
    case Clear::Both:
        return UsedClear::Both;
    case Clear::Left:
        return writingMode.isLogicalLeftLineLeft() ? UsedClear::Left : UsedClear::Right;
    case Clear::Right:
        return writingMode.isLogicalLeftLineLeft() ? UsedClear::Right : UsedClear::Left;
    case Clear::InlineStart:
        return writingMode.isLogicalLeftInlineStart() ? UsedClear::Left : UsedClear::Right;
    case Clear::InlineEnd:
        return writingMode.isLogicalLeftInlineStart() ? UsedClear::Right : UsedClear::Left;
    }

    RELEASE_ASSERT_NOT_REACHED();
}

} // namespace WebCore
