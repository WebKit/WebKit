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
 * THIS SOFTWARE IS PROVIDED BY APPLE INC. ``AS IS'' AND ANY
 * EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
 * IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR
 * PURPOSE ARE DISCLAIMED.  IN NO EVENT SHALL APPLE INC. OR
 * CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL,
 * EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO,
 * PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR
 * PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY
 * OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
 * OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

#include "config.h"
#include "TimelineTriggerRange.h"

#include "CSSPropertyParserConsumer+Timeline.h"
#include "Document.h"
#include "DocumentTimeline.h"
#include "StyleSingleAnimationRange.h"
#include "StyleTimelineTrigger.h"
#include "TimelineRangeValue.h"

namespace WebCore {

static TimelineRangeValue toTimelineRangeValue(const TimelineTriggerRangeValue& value)
{
    return WTF::switchOn(value, [](const auto& value) -> TimelineRangeValue {
        return value;
    });
}

static std::optional<Style::SingleAnimationRangeStart> validateActiveRangeStart(const TimelineTriggerRangeValue& value, const Style::SingleAnimationRangeStart& activationRangeStart, const Document& document)
{
    return WTF::switchOn(value,
        [&](const String& string) -> std::optional<Style::SingleAnimationRangeStart> {
            auto activeRangeStart = CSSPropertyParserHelpers::parseAbsoluteSingleTimelineTriggerActiveRangeStartRaw(string, document.cssParserContext(), document);
            if (!activeRangeStart)
                return std::nullopt;
            return activeRangeStart->resolve(activationRangeStart);
        },
        [&](const TimelineRangeOffset& rangeOffset) {
            return validateTimelineRangeStart(TimelineRangeValue { rangeOffset }, document);
        }
    );
}

static std::optional<Style::SingleAnimationRangeEnd> validateActiveRangeEnd(const TimelineTriggerRangeValue& value, const Style::SingleAnimationRangeEnd& activationRangeEnd, const Document& document)
{
    return WTF::switchOn(value,
        [&](const String& string) -> std::optional<Style::SingleAnimationRangeEnd> {
            auto activeRangeEnd = CSSPropertyParserHelpers::parseAbsoluteSingleTimelineTriggerActiveRangeEndRaw(string, document.cssParserContext(), document);
            if (!activeRangeEnd)
                return std::nullopt;
            return activeRangeEnd->resolve(activationRangeEnd);
        },
        [&](const TimelineRangeOffset& rangeOffset) {
            return validateTimelineRangeEnd(TimelineRangeValue { rangeOffset }, document);
        }
    );
}

ExceptionOr<Ref<TimelineTriggerRange>> TimelineTriggerRange::create(Document& document, TimelineTriggerRangeInit&& init)
{
    auto activationRangeStart = validateTimelineRangeStart(toTimelineRangeValue(init.activationRangeStart), document);
    auto activationRangeEnd = validateTimelineRangeEnd(toTimelineRangeValue(init.activationRangeEnd), document);
    if (!activationRangeStart || !activationRangeEnd)
        return Exception { ExceptionCode::TypeError };

    auto activeRangeStart = validateActiveRangeStart(init.activeRangeStart, *activationRangeStart, document);
    auto activeRangeEnd = validateActiveRangeEnd(init.activeRangeEnd, *activationRangeEnd, document);
    if (!activeRangeStart || !activeRangeEnd)
        return Exception { ExceptionCode::TypeError };

    auto timeline = [&] -> Ref<AnimationTimeline> {
        if (init.timeline && *init.timeline)
            return init.timeline->releaseNonNull();
        return document.timeline();
    }();

    ResolvableTimelineRange activationRange {
        .start = WTF::move(*activationRangeStart),
        .end = WTF::move(*activationRangeEnd),
        .startZoom = Style::ZoomFactor::none(),
        .endZoom = Style::ZoomFactor::none(),
    };

    ResolvableTimelineRange activeRange {
        .start = WTF::move(*activeRangeStart),
        .end = WTF::move(*activeRangeEnd),
        .startZoom = Style::ZoomFactor::none(),
        .endZoom = Style::ZoomFactor::none(),
    };

    return adoptRef(*new TimelineTriggerRange(WTF::move(timeline), WTF::move(init), WTF::move(activationRange), WTF::move(activeRange)));
}

TimelineTriggerRange::TimelineTriggerRange(Ref<AnimationTimeline>&& timeline, TimelineTriggerRangeInit&& init, ResolvableTimelineRange&& activationRange, ResolvableTimelineRange&& activeRange)
    : m_timeline(WTF::move(timeline))
    , m_activationRangeStart(WTF::move(init.activationRangeStart))
    , m_activationRangeEnd(WTF::move(init.activationRangeEnd))
    , m_activeRangeStart(WTF::move(init.activeRangeStart))
    , m_activeRangeEnd(WTF::move(init.activeRangeEnd))
    , m_activationRange(WTF::move(activationRange))
    , m_activeRange(WTF::move(activeRange))
{
}

} // namespace WebCore
