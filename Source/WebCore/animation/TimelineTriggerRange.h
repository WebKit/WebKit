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

#pragma once

#include <WebCore/AnimationTimeline.h>
#include <WebCore/ExceptionOr.h>
#include <WebCore/ResolvableTimelineRange.h>
#include <WebCore/TimelineTriggerRangeInit.h>
#include <wtf/Ref.h>
#include <wtf/RefCounted.h>

namespace WebCore {

class Document;

// https://github.com/w3c/csswg-drafts/pull/14459
class TimelineTriggerRange : public RefCounted<TimelineTriggerRange> {
public:
    static ExceptionOr<Ref<TimelineTriggerRange>> create(Document&, TimelineTriggerRangeInit&&);

    AnimationTimeline* timeline() const LIFETIME_BOUND { return m_timeline.ptr(); }
    const TimelineTriggerRangeValue& activationRangeStart() const LIFETIME_BOUND { return m_activationRangeStart; }
    const TimelineTriggerRangeValue& activationRangeEnd() const LIFETIME_BOUND { return m_activationRangeEnd; }
    const TimelineTriggerRangeValue& activeRangeStart() const LIFETIME_BOUND { return m_activeRangeStart; }
    const TimelineTriggerRangeValue& activeRangeEnd() const LIFETIME_BOUND { return m_activeRangeEnd; }

    const ResolvableTimelineRange& activationRange() const LIFETIME_BOUND { return m_activationRange; }
    const ResolvableTimelineRange& activeRange() const LIFETIME_BOUND { return m_activeRange; }

private:
    TimelineTriggerRange(Ref<AnimationTimeline>&&, TimelineTriggerRangeInit&&, ResolvableTimelineRange&& activationRange, ResolvableTimelineRange&& activeRange);

    const Ref<AnimationTimeline> m_timeline;
    const TimelineTriggerRangeValue m_activationRangeStart;
    const TimelineTriggerRangeValue m_activationRangeEnd;
    const TimelineTriggerRangeValue m_activeRangeStart;
    const TimelineTriggerRangeValue m_activeRangeEnd;
    const ResolvableTimelineRange m_activationRange;
    const ResolvableTimelineRange m_activeRange;
};

} // namespace WebCore
