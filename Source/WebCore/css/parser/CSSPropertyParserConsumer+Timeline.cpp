/*
 * Copyright (C) 2024 Apple Inc. All rights reserved.
 * Copyright (C) 2024-2026 Samuel Weinig <sam@webkit.org>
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
#include "CSSPropertyParserConsumer+Timeline.h"

#include "CSSKeywordValue.h"
#include "CSSParserContext.h"
#include "CSSParserTokenRange.h"
#include "CSSPropertyParserConsumer+CSSPrimitiveValueResolver.h"
#include "CSSPropertyParserConsumer+Ident.h"
#include "CSSPropertyParserConsumer+LengthPercentageDefinitions.h"
#include "CSSPropertyParserConsumer+List.h"
#include "CSSPropertyParserState.h"
#include "CSSPropertyParsing.h"
#include "CSSScrollValue.h"
#include "CSSValuePair.h"
#include "CSSViewValue.h"
#include "StyleBuilderState.h"
#include "StyleSingleAnimationRange.h"
#include "StyleTimelineTrigger.h"
#include "StyleValueTypes+CSSValueConversion.h"
#include "StyleViewTimelineInsetItem.h"

namespace WebCore::CSSPropertyParserHelpers {

bool isTimelineRangeName(CSSValueID id)
{
    // <timeline-range-name> = cover | contain | entry | exit | entry-crossing | exit-crossing | scroll
    // https://drafts.csswg.org/scroll-animations-1/#typedef-timeline-range-name
    // https://drafts.csswg.org/scroll-animations-1/#view-timelines-ranges

    return identMatches<
        CSSValueID::Cover,
        CSSValueID::Contain,
        CSSValueID::Entry,
        CSSValueID::Exit,
        CSSValueID::EntryCrossing,
        CSSValueID::ExitCrossing,
        CSSValueID::Scroll
    >(id);
}

static RefPtr<CSSValue> consumeTimelineRangeName(CSSParserTokenRange& range)
{
    if (isTimelineRangeName(range.peek().id()))
        return CSSKeywordValue::create(CSS::Keyword { range.consumeIncludingWhitespace().id() });
    return nullptr;
}

std::optional<Style::SingleAnimationRangeName> parseTimelineRangeNameRaw(StringView rangeString)
{
    if (rangeString == "cover"_s)
        return Style::SingleAnimationRangeName::Cover;
    if (rangeString == "contain"_s)
        return Style::SingleAnimationRangeName::Contain;
    if (rangeString == "entry"_s)
        return Style::SingleAnimationRangeName::Entry;
    if (rangeString == "exit"_s)
        return Style::SingleAnimationRangeName::Exit;
    if (rangeString == "entry-crossing"_s)
        return Style::SingleAnimationRangeName::EntryCrossing;
    if (rangeString == "exit-crossing"_s)
        return Style::SingleAnimationRangeName::ExitCrossing;
    if (rangeString == "scroll"_s)
        return Style::SingleAnimationRangeName::Scroll;
    return std::nullopt;
}

std::optional<Style::SingleAnimationRangeName> parseTimelineRangeNameOrNormalRaw(StringView rangeString)
{
    if (rangeString == "normal"_s)
        return Style::SingleAnimationRangeName::Normal;
    return parseTimelineRangeNameRaw(rangeString);
}

RefPtr<CSSValue> consumeAnimationTimelineScroll(CSSParserTokenRange& range, CSS::PropertyParserState&)
{
    // <scroll()> = scroll( [ <scroller> || <axis> ]? )
    // <scroller> = root | nearest | self
    // <axis> = block | inline | x | y
    // https://drafts.csswg.org/scroll-animations-1/#scroll-notation

    if (range.peek().type() != FunctionToken || range.peek().functionId() != CSSValueID::Scroll)
        return nullptr;

    auto args = consumeFunction(range);

    if (!args.size())
        return CSSScrollValue::create(nullptr, nullptr);

    auto scroller = CSSPropertyParsing::consumeScroller(args);
    auto axis = CSSPropertyParsing::consumeAxis(args);

    // Try <scroller> again since the order of <scroller> and <axis> is not guaranteed.
    if (!scroller)
        scroller = CSSPropertyParsing::consumeScroller(args);

    // If there are values left to consume, these are not valid <scroller> or <axis> and the function is invalid.
    if (args.size())
        return nullptr;

    return CSSScrollValue::create(WTF::move(scroller), WTF::move(axis));
}

RefPtr<CSSValue> consumeAnimationTimelineView(CSSParserTokenRange& range, CSS::PropertyParserState& state)
{
    // <view()> = view( [ <axis> || <'view-timeline-inset'> ]? )
    // <axis> = block | inline | x | y
    // <'view-timeline-inset'> = [ [ auto | <length-percentage> ]{1,2} ]#
    // https://drafts.csswg.org/scroll-animations-1/#view-notation

    if (range.peek().type() != FunctionToken || range.peek().functionId() != CSSValueID::View)
        return nullptr;

    auto args = consumeFunction(range);

    if (!args.size())
        return CSSViewValue::create();

    auto axis = CSSPropertyParsing::consumeAxis(args);
    auto startInset = CSSPropertyParsing::consumeSingleViewTimelineInset(args, state);
    auto endInset = CSSPropertyParsing::consumeSingleViewTimelineInset(args, state);

    // Try <axis> again since the order of <axis> and <'view-timeline-inset'> is not guaranteed.
    if (!axis)
        axis = CSSPropertyParsing::consumeAxis(args);

    // If there are values left to consume, these are not valid <axis> or <'view-timeline-inset'> and the function is invalid.
    if (args.size())
        return nullptr;

    return CSSViewValue::create(WTF::move(axis), WTF::move(startInset), WTF::move(endInset));
}

RefPtr<CSSValue> consumeSingleViewTimelineInsetItem(CSSParserTokenRange& range, CSS::PropertyParserState& state)
{
    // <single-view-timeline-inset-item-item> = <single-view-timeline-inset>{1,2}
    // https://drafts.csswg.org/scroll-animations-1/#propdef-view-timeline-inset

    auto startInset = CSSPropertyParsing::consumeSingleViewTimelineInset(range, state);
    if (!startInset)
        return nullptr;

    if (auto endInset = CSSPropertyParsing::consumeSingleViewTimelineInset(range, state)) {
        if (!endInset->equals(*startInset))
            return CSSValuePair::createNoncoalescing(startInset.releaseNonNull(), endInset.releaseNonNull());
    }

    return startInset;
}

std::optional<Style::ViewTimelineInsetItem> parseAbsoluteSingleViewTimelineInsetItemRaw(StringView string, const CSSParserContext& context, const Document& document)
{
    auto tokenizer = CSSTokenizer(string);
    auto range = tokenizer.tokenRange();

    // Handle leading whitespace.
    range.consumeWhitespace();

    auto state = CSS::PropertyParserState { .context = context, .absoluteLengthUnitsOnly = true };
    auto parsedValue = consumeSingleViewTimelineInsetItem(range, state);
    if (!parsedValue)
        return { };

    // Handle trailing whitespace.
    range.consumeWhitespace();

    if (!range.atEnd())
        return { };

    auto dummyStyle = Style::ComputedStyle::create();
    auto dummyState = Style::BuilderState::create(dummyStyle, Style::BuilderContext { document });

    ASSERT(parsedValue->computedStyleDependencies().isAbsolute());

    return Style::toStyleFromCSSValue<Style::ViewTimelineInsetItem>(*CheckedPtr { dummyState.ptr() }, *parsedValue);
}

RefPtr<CSSValue> consumeSingleAnimationRange(CSSParserTokenRange& range, CSS::PropertyParserState& state, Style::SingleAnimationRangeType type)
{
    // <'animation-range-{start|end}'> = normal | <length-percentage> | <timeline-range-name> <length-percentage>?
    // https://drafts.csswg.org/scroll-animations-1/#propdef-animation-range-start

    auto isDefault = [](const auto& primitiveValue, auto type) {
        return WTF::switchOn(primitiveValue,
            [](const CSSPrimitiveValue::Calc&) {
                return false;
            },
            [type](const CSSPrimitiveValue::Raw& raw) {
                if (raw.unit != CSSUnitType::Percentage)
                    return false;
                if (type == Style::SingleAnimationRangeType::Start)
                    return raw.value == 0;
                return raw.value == 100;
            }
        );
    };

    if (auto normal = consumeIdent<CSSValueID::Normal>(range))
        return normal;

    if (auto name = consumeTimelineRangeName(range)) {
        if (auto offset = CSSPrimitiveValueResolver<CSS::LengthPercentage<>>::consumeAndResolve(range, state)) {
            if (isDefault(*offset, type))
                return name;
            return CSSValuePair::createNoncoalescing(name.releaseNonNull(), offset.releaseNonNull());
        }
        return name;
    }
    return CSSPrimitiveValueResolver<CSS::LengthPercentage<>>::consumeAndResolve(range, state);
}

RefPtr<CSSValue> consumeSingleAnimationRangeStart(CSSParserTokenRange& range, CSS::PropertyParserState& state)
{
    return consumeSingleAnimationRange(range, state, Style::SingleAnimationRangeType::Start);
}

RefPtr<CSSValue> consumeSingleAnimationRangeEnd(CSSParserTokenRange& range, CSS::PropertyParserState& state)
{
    return consumeSingleAnimationRange(range, state, Style::SingleAnimationRangeType::End);
}

using RangeEdgeConsumer = RefPtr<CSSValue> (*)(CSSParserTokenRange&, CSS::PropertyParserState&);

static std::optional<std::pair<Ref<CSSValue>, Ref<CSSValue>>> consumeRangeStartAndEnd(CSSParserTokenRange& range, CSS::PropertyParserState& state, RangeEdgeConsumer consumeStart, RangeEdgeConsumer consumeEnd, CSSValueID initialEnd)
{
    RefPtr start = consumeStart(range, state);
    if (!start)
        return std::nullopt;

    range.consumeWhitespace();
    RefPtr end = consumeEnd(range, state);
    if (!end) {
        // From the spec: If <'animation-range-end'> is omitted and <'animation-range-start'> includes a <timeline-range-name> component, then
        // animation-range-end is set to that same <timeline-range-name> and 100%. Otherwise, any omitted longhand is set to its initial value.
        RefPtr startPair = dynamicDowncast<CSSValuePair>(*start);
        auto startNameID = valueID(startPair ? startPair->first() : *start);
        end = CSSKeywordValue::create(isTimelineRangeName(startNameID) ? startNameID : initialEnd);
    }
    range.consumeWhitespace();

    return { { start.releaseNonNull(), end.releaseNonNull() } };
}

std::optional<std::pair<Ref<CSSValue>, Ref<CSSValue>>> consumeSingleAnimationRangeStartAndEnd(CSSParserTokenRange& range, CSS::PropertyParserState& state)
{
    return consumeRangeStartAndEnd(range, state, consumeSingleAnimationRangeStart, consumeSingleAnimationRangeEnd, CSSValueID::Normal);
}

std::optional<std::pair<Ref<CSSValue>, Ref<CSSValue>>> consumeSingleTimelineTriggerActiveRangeStartAndEnd(CSSParserTokenRange& range, CSS::PropertyParserState& state)
{
    return consumeRangeStartAndEnd(range, state, CSSPropertyParsing::consumeSingleTimelineTriggerActiveRangeStart, CSSPropertyParsing::consumeSingleTimelineTriggerActiveRangeEnd, CSSValueID::Auto);
}

template<typename T, typename Consumer>
static std::optional<T> parseAbsoluteRangeEdgeRaw(StringView string, const CSSParserContext& context, const Document& document, Consumer&& consumer)
{
    auto tokenizer = CSSTokenizer(string);
    auto range = tokenizer.tokenRange();

    // Handle leading whitespace.
    range.consumeWhitespace();

    auto state = CSS::PropertyParserState { .context = context, .absoluteLengthUnitsOnly = true };
    auto parsedValue = consumer(range, state);
    if (!parsedValue)
        return { };

    // Handle trailing whitespace.
    range.consumeWhitespace();

    if (!range.atEnd())
        return { };

    auto dummyStyle = Style::ComputedStyle::create();
    auto dummyState = Style::BuilderState::create(dummyStyle, Style::BuilderContext { document });

    ASSERT(parsedValue->computedStyleDependencies().isAbsolute());

    return Style::toStyleFromCSSValue<T>(*CheckedPtr { dummyState.ptr() }, *parsedValue);
}

std::optional<Style::SingleAnimationRangeStart> parseAbsoluteSingleAnimationRangeStartRaw(StringView string, const CSSParserContext& context, const Document& document)
{
    return parseAbsoluteRangeEdgeRaw<Style::SingleAnimationRangeStart>(string, context, document, consumeSingleAnimationRangeStart);
}

std::optional<Style::SingleAnimationRangeEnd> parseAbsoluteSingleAnimationRangeEndRaw(StringView string, const CSSParserContext& context, const Document& document)
{
    return parseAbsoluteRangeEdgeRaw<Style::SingleAnimationRangeEnd>(string, context, document, consumeSingleAnimationRangeEnd);
}

std::optional<Style::TimelineTriggerActiveRangeStart> parseAbsoluteSingleTimelineTriggerActiveRangeStartRaw(StringView string, const CSSParserContext& context, const Document& document)
{
    return parseAbsoluteRangeEdgeRaw<Style::TimelineTriggerActiveRangeStart>(string, context, document, CSSPropertyParsing::consumeSingleTimelineTriggerActiveRangeStart);
}

std::optional<Style::TimelineTriggerActiveRangeEnd> parseAbsoluteSingleTimelineTriggerActiveRangeEndRaw(StringView string, const CSSParserContext& context, const Document& document)
{
    return parseAbsoluteRangeEdgeRaw<Style::TimelineTriggerActiveRangeEnd>(string, context, document, CSSPropertyParsing::consumeSingleTimelineTriggerActiveRangeEnd);
}

} // namespace WebCore::CSSPropertyParserHelpers
