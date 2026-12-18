/*
 * Copyright (C) 2016-2023 Apple Inc. All rights reserved.
 * Copyright (C) 2024 Samuel Weinig <sam@webkit.org>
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
 * THIS SOFTWARE IS PROVIDED BY APPLE INC. ``AS IS'' AND ANY
 * EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
 * IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR
 * PURPOSE ARE DISCLAIMED.  IN NO EVENT SHALL APPLE INC. OR
 * CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL,
 * EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO,
 * PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY
 * OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
 * OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

#include "config.h"
#include "CSSPropertyParserConsumer+Align.h"

#include "CSSParserIdioms.h"
#include "CSSParserTokenRange.h"
#include "CSSPropertyParserConsumer+Ident.h"
#include "CSSPropertyParserState.h"
#include "CSSValueKeywords.h"
#include "CSSValuePair.h"
#include "CSSValuePool.h"
#include <optional>

namespace WebCore::CSSPropertyParserHelpers {

NODELETE static RefPtr<CSSValue> consumeAlignmentBaseline(CSSParserTokenRange& range, CSS::PropertyParserState&)
{
    ASSERT(range.peek().id() == CSSValueID::Baseline);

    // FIXME: The spec states that <baseline-position> is defined as `<baseline-position> = [ first | last ]? && baseline`, allowing any ordering, but tests expect `[ first | last ]` to always be precede `baseline`.

    range.consumeIncludingWhitespace();
    return CSSKeywordValue::create(CSSValueID::Baseline);
}

static RefPtr<CSSValue> consumeAlignmentFirstBaseline(CSSParserTokenRange& range, CSS::PropertyParserState&)
{
    ASSERT(range.peek().id() == CSSValueID::First);

    auto copy = range;
    copy.consumeIncludingWhitespace();
    if (copy.peek().id() != CSSValueID::Baseline)
        return nullptr;

    range = copy;
    range.consumeIncludingWhitespace();
    return CSSKeywordValue::create(CSSValueID::Baseline);
}

static RefPtr<CSSValue> consumeAlignmentLastBaseline(CSSParserTokenRange& range, CSS::PropertyParserState&)
{
    ASSERT(range.peek().id() == CSSValueID::Last);

    auto copy = range;
    copy.consumeIncludingWhitespace();
    if (copy.peek().id() != CSSValueID::Baseline)
        return nullptr;

    range = copy;
    range.consumeIncludingWhitespace();
    return CSSValuePair::create(
        CSSKeywordValue::create(CSSValueID::Last),
        CSSKeywordValue::create(CSSValueID::Baseline)
    );
}

template<typename F> static RefPtr<CSSValue> consumeAlignmentOverflowPosition(CSSParserTokenRange& range, CSS::PropertyParserState&, CSSValueID overflowSafety, NOESCAPE const F& predicate)
{
    ASSERT(range.peek().id() == CSSValueID::Safe || range.peek().id() == CSSValueID::Unsafe);

    auto copy = range;
    copy.consumeIncludingWhitespace();
    if (auto position = copy.peek().id(); predicate(position)) {
        range = copy;
        range.consumeIncludingWhitespace();
        return CSSValuePair::create(
            CSSKeywordValue::create(overflowSafety),
            CSSKeywordValue::create(position)
        );
    }
    return nullptr;
}

RefPtr<CSSValue> consumeAlignContent(CSSParserTokenRange& range, CSS::PropertyParserState& state)
{
    // <'align-content'> = normal | <baseline-position> | <content-distribution> | <overflow-position>? <content-position>
    // https://drafts.csswg.org/css-align/#propdef-align-content

    switch (auto initial = range.peek().id(); initial) {
    // normal
    case CSSValueID::Normal:
    // <content-distribution>
    case CSSValueID::SpaceBetween:
    case CSSValueID::SpaceAround:
    case CSSValueID::SpaceEvenly:
    case CSSValueID::Stretch:
    // <content-position>
    case CSSValueID::Start:
    case CSSValueID::End:
    case CSSValueID::Center:
    case CSSValueID::FlexStart:
    case CSSValueID::FlexEnd:
    case CSSValueID::FlowStart:
    case CSSValueID::FlowEnd:
        range.consumeIncludingWhitespace();
        return CSSKeywordValue::create(initial);

    // <baseline-position>
    case CSSValueID::First:
        return consumeAlignmentFirstBaseline(range, state);
    case CSSValueID::Last:
        return consumeAlignmentLastBaseline(range, state);
    case CSSValueID::Baseline:
        return consumeAlignmentBaseline(range, state);

    // <overflow-position>? <content-position>
    case CSSValueID::Unsafe:
    case CSSValueID::Safe:
        return consumeAlignmentOverflowPosition(range, state, initial, [](auto second) {
            switch (second) {
            case CSSValueID::Start:
            case CSSValueID::End:
            case CSSValueID::Center:
            case CSSValueID::FlexStart:
            case CSSValueID::FlexEnd:
            case CSSValueID::FlowStart:
            case CSSValueID::FlowEnd:
                return true;
            default:
                return false;
            }
        });

    default:
        return nullptr;
    }
}

RefPtr<CSSValue> consumeJustifyContent(CSSParserTokenRange& range, CSS::PropertyParserState& state)
{
    // <'justify-content'> = normal | <content-distribution> | <overflow-position>? [ <content-position> | left | right ]
    // https://drafts.csswg.org/css-align/#propdef-justify-content

    switch (auto initial = range.peek().id(); initial) {
    // normal
    case CSSValueID::Normal:
    // <content-distribution>
    case CSSValueID::SpaceBetween:
    case CSSValueID::SpaceAround:
    case CSSValueID::SpaceEvenly:
    case CSSValueID::Stretch:
    // [ <content-position> | left | right ]
    case CSSValueID::Start:
    case CSSValueID::End:
    case CSSValueID::Center:
    case CSSValueID::FlexStart:
    case CSSValueID::FlexEnd:
    case CSSValueID::FlowStart:
    case CSSValueID::FlowEnd:
    case CSSValueID::Left:
    case CSSValueID::Right:
        range.consumeIncludingWhitespace();
        return CSSKeywordValue::create(initial);

    // <overflow-position>? [ <content-position> | left | right ]
    case CSSValueID::Unsafe:
    case CSSValueID::Safe:
        return consumeAlignmentOverflowPosition(range, state, initial, [](auto second) {
            switch (second) {
            case CSSValueID::Start:
            case CSSValueID::End:
            case CSSValueID::Center:
            case CSSValueID::FlexStart:
            case CSSValueID::FlexEnd:
            case CSSValueID::FlowStart:
            case CSSValueID::FlowEnd:
            case CSSValueID::Left:
            case CSSValueID::Right:
                return true;
            default:
                return false;
            }
        });

    default:
        return nullptr;
    }
}

RefPtr<CSSValue> consumeAlignSelf(CSSParserTokenRange& range, CSS::PropertyParserState& state)
{
    // <'align-self'> = auto | <overflow-position>? normal | stretch | <baseline-position> | <overflow-position>? <self-position>
    // https://drafts.csswg.org/css-align/#propdef-align-self

    switch (auto initial = range.peek().id(); initial) {
    // auto
    case CSSValueID::Auto:
    // normal
    case CSSValueID::Normal:
    // stretch
    case CSSValueID::Stretch:
        range.consumeIncludingWhitespace();
        return CSSKeywordValue::create(initial);

    // <self-position>
    case CSSValueID::AnchorCenter:
    case CSSValueID::Start:
    case CSSValueID::End:
    case CSSValueID::Center:
    case CSSValueID::SelfStart:
    case CSSValueID::SelfEnd:
    case CSSValueID::FlexStart:
    case CSSValueID::FlexEnd:
    case CSSValueID::FlowStart:
    case CSSValueID::FlowEnd:
        range.consumeIncludingWhitespace();
        return CSSKeywordValue::create(initial);

    // <baseline-position>
    case CSSValueID::First:
        return consumeAlignmentFirstBaseline(range, state);
    case CSSValueID::Last:
        return consumeAlignmentLastBaseline(range, state);
    case CSSValueID::Baseline:
        return consumeAlignmentBaseline(range, state);

    // <overflow-position>? <self-position>
    case CSSValueID::Unsafe:
    case CSSValueID::Safe:
        return consumeAlignmentOverflowPosition(range, state, initial, [&](auto second) {
            switch (second) {
            case CSSValueID::Normal:
            case CSSValueID::AnchorCenter:
            case CSSValueID::Start:
            case CSSValueID::End:
            case CSSValueID::Center:
            case CSSValueID::SelfStart:
            case CSSValueID::SelfEnd:
            case CSSValueID::FlexStart:
            case CSSValueID::FlexEnd:
            case CSSValueID::FlowStart:
            case CSSValueID::FlowEnd:
                return true;
            default:
                return false;
            }
        });

    default:
        return nullptr;
    }
}

RefPtr<CSSValue> consumeJustifySelf(CSSParserTokenRange& range, CSS::PropertyParserState& state)
{
    // <'justify-self'> = auto | <overflow-position>? normal | stretch | <baseline-position> | <overflow-position>? [ <self-position> | left | right ]
    // https://drafts.csswg.org/css-align/#propdef-justify-self

    switch (auto initial = range.peek().id(); initial) {
    // auto
    case CSSValueID::Auto:
    // normal
    case CSSValueID::Normal:
    // stretch
    case CSSValueID::Stretch:
        range.consumeIncludingWhitespace();
        return CSSKeywordValue::create(initial);

    // [ <self-position> | left | right ]
    case CSSValueID::AnchorCenter:
    case CSSValueID::Start:
    case CSSValueID::End:
    case CSSValueID::Center:
    case CSSValueID::SelfStart:
    case CSSValueID::SelfEnd:
    case CSSValueID::FlexStart:
    case CSSValueID::FlexEnd:
    case CSSValueID::FlowStart:
    case CSSValueID::FlowEnd:
    case CSSValueID::Left:
    case CSSValueID::Right:
        range.consumeIncludingWhitespace();
        return CSSKeywordValue::create(initial);

    // <baseline-position>
    case CSSValueID::First:
        return consumeAlignmentFirstBaseline(range, state);
    case CSSValueID::Last:
        return consumeAlignmentLastBaseline(range, state);
    case CSSValueID::Baseline:
        return consumeAlignmentBaseline(range, state);

    // <overflow-position>? [ <self-position> | left | right ]
    case CSSValueID::Unsafe:
    case CSSValueID::Safe:
        return consumeAlignmentOverflowPosition(range, state, initial, [&](auto second) {
            switch (second) {
            case CSSValueID::Normal:
            case CSSValueID::AnchorCenter:
            case CSSValueID::Start:
            case CSSValueID::End:
            case CSSValueID::Center:
            case CSSValueID::SelfStart:
            case CSSValueID::SelfEnd:
            case CSSValueID::FlexStart:
            case CSSValueID::FlexEnd:
            case CSSValueID::FlowStart:
            case CSSValueID::FlowEnd:
            case CSSValueID::Left:
            case CSSValueID::Right:
                return true;
            default:
                return false;
            }
        });

    default:
        return nullptr;
    }
}

RefPtr<CSSValue> consumeAlignItems(CSSParserTokenRange& range, CSS::PropertyParserState& state)
{
    // <'align-items'> = <overflow-position>? normal | stretch | <baseline-position> | <overflow-position>? <self-position>
    // https://drafts.csswg.org/css-align/#propdef-align-items

    switch (auto initial = range.peek().id(); initial) {
    // normal
    case CSSValueID::Normal:
    // stretch
    case CSSValueID::Stretch:
        range.consumeIncludingWhitespace();
        return CSSKeywordValue::create(initial);

    // <self-position>
    case CSSValueID::AnchorCenter:
    case CSSValueID::Start:
    case CSSValueID::End:
    case CSSValueID::Center:
    case CSSValueID::SelfStart:
    case CSSValueID::SelfEnd:
    case CSSValueID::FlexStart:
    case CSSValueID::FlexEnd:
    case CSSValueID::FlowStart:
    case CSSValueID::FlowEnd:
        range.consumeIncludingWhitespace();
        return CSSKeywordValue::create(initial);

    // <baseline-position>
    case CSSValueID::First:
        return consumeAlignmentFirstBaseline(range, state);
    case CSSValueID::Last:
        return consumeAlignmentLastBaseline(range, state);
    case CSSValueID::Baseline:
        return consumeAlignmentBaseline(range, state);

    // <overflow-position>? <self-position>
    case CSSValueID::Unsafe:
    case CSSValueID::Safe:
        return consumeAlignmentOverflowPosition(range, state, initial, [&](auto second) {
            switch (second) {
            case CSSValueID::Normal:
            case CSSValueID::AnchorCenter:
            case CSSValueID::Start:
            case CSSValueID::End:
            case CSSValueID::Center:
            case CSSValueID::SelfStart:
            case CSSValueID::SelfEnd:
            case CSSValueID::FlexStart:
            case CSSValueID::FlexEnd:
            case CSSValueID::FlowStart:
            case CSSValueID::FlowEnd:
                return true;
            default:
                return false;
            }
        });

    default:
        return nullptr;
    }
}

RefPtr<CSSValue> consumeJustifyItems(CSSParserTokenRange& range, CSS::PropertyParserState& state)
{
    // <'justify-items'> = <overflow-position>? normal | stretch | <baseline-position> | <overflow-position>? [ <self-position> | left | right ] | legacy | legacy && [ left | right | center ]
    // https://drafts.csswg.org/css-align/#propdef-justify-items

    switch (auto initial = range.peek().id(); initial) {
    // normal
    case CSSValueID::Normal:
    // stretch
    case CSSValueID::Stretch:
        range.consumeIncludingWhitespace();
        return CSSKeywordValue::create(initial);

    // [ <self-position> | left | right ] - NOTE: `left`, `right`, and `center` handled further below to account for additional `legacy` keyword.
    case CSSValueID::AnchorCenter:
    case CSSValueID::Start:
    case CSSValueID::End:
    case CSSValueID::SelfStart:
    case CSSValueID::SelfEnd:
    case CSSValueID::FlexStart:
    case CSSValueID::FlexEnd:
    case CSSValueID::FlowStart:
    case CSSValueID::FlowEnd:
        range.consumeIncludingWhitespace();
        return CSSKeywordValue::create(initial);

    // <baseline-position>
    case CSSValueID::First:
        return consumeAlignmentFirstBaseline(range, state);
    case CSSValueID::Last:
        return consumeAlignmentLastBaseline(range, state);
    case CSSValueID::Baseline:
        return consumeAlignmentBaseline(range, state);

    // <overflow-position>? [ <self-position> | left | right ]
    case CSSValueID::Unsafe:
    case CSSValueID::Safe:
        return consumeAlignmentOverflowPosition(range, state, initial, [&](auto second) {
            switch (second) {
            case CSSValueID::Normal:
            case CSSValueID::AnchorCenter:
            case CSSValueID::Start:
            case CSSValueID::End:
            case CSSValueID::Center:
            case CSSValueID::SelfStart:
            case CSSValueID::SelfEnd:
            case CSSValueID::FlexStart:
            case CSSValueID::FlexEnd:
            case CSSValueID::FlowStart:
            case CSSValueID::FlowEnd:
            case CSSValueID::Left:
            case CSSValueID::Right:
                return true;
            default:
                return false;
            }
        });

    // legacy | legacy && [ left | right | center ]
    case CSSValueID::Legacy: {
        range.consumeIncludingWhitespace();

        switch (auto second = range.peek().id(); second) {
        case CSSValueID::Left:
        case CSSValueID::Right:
        case CSSValueID::Center:
            range.consumeIncludingWhitespace();
            return CSSValuePair::create(
                CSSKeywordValue::create(initial),
                CSSKeywordValue::create(second)
            );
        default:
            return CSSKeywordValue::create(initial);
        }
    }
    case CSSValueID::Center:
    case CSSValueID::Left:
    case CSSValueID::Right: {
        range.consumeIncludingWhitespace();

        switch (auto second = range.peek().id(); second) {
        case CSSValueID::Legacy:
            range.consumeIncludingWhitespace();
            // NOTE: Order is flipped to canonicalize to 'legacy *foo*' for serialization.
            return CSSValuePair::create(
                CSSKeywordValue::create(second),
                CSSKeywordValue::create(initial)
            );
        default:
            return CSSKeywordValue::create(initial);
        }
    }
    default:
        return nullptr;
    }
}

} // namespace WebCore::CSSPropertyParserHelpers
