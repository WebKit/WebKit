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

#include <WebCore/AnimationTrigger.h>
#include <WebCore/ResolvableTimelineRange.h>
#include <WebCore/ScopedName.h>
#include <WebCore/StyleSingleAnimationTimeline.h>
#include <WebCore/Styleable.h>
#include <WebCore/TimelineTriggerRange.h>
#include <wtf/Ref.h>
#include <wtf/TypeCasts.h>
#include <wtf/WeakPtr.h>

namespace WebCore {

class AnimationTimeline;
class Document;
class Element;

// https://github.com/w3c/csswg-drafts/pull/14459
class TimelineTrigger final : public AnimationTrigger {
public:
    // A trigger declared with `timeline-trigger` on the provided element.
    static Ref<TimelineTrigger> create(const Style::ScopedName&, const Styleable&);
    static ExceptionOr<Ref<TimelineTrigger>> create(Document&, Vector<TimelineTriggerRangeInit>&&);

    const Vector<Ref<TimelineTriggerRange>>& ranges() const LIFETIME_BOUND { return m_ranges; }

    AnimationTimeline* timeline() const LIFETIME_BOUND { return m_timeline.get(); }

    void setActivationRange(ResolvableTimelineRange&& activationRange) { m_activationRange = WTF::move(activationRange); }
    const ResolvableTimelineRange& activationRange() const LIFETIME_BOUND { return m_activationRange; }

    void setActiveRange(ResolvableTimelineRange&& activeRange) { m_activeRange = WTF::move(activeRange); }
    const ResolvableTimelineRange& activeRange() const LIFETIME_BOUND { return m_activeRange; }

    void setSource(const Style::SingleAnimationTimeline&);
    void resolveNamedSource();

    void update();

    // The name, declaring element and `trigger-scope` element of a trigger declared with `timeline-trigger`.
    const Style::ScopedName& name() const LIFETIME_BOUND { return m_name; }
    void setName(const Style::ScopedName& name) { m_name = name; }
    const WeakStyleable& declaringStyleable() const LIFETIME_BOUND { return m_declaringStyleable; }
    NODELETE Element* scopeElement() const { return m_scopeElement.get(); }
    NODELETE void setScopeElement(const Element&);
    void clearScopeElement() { m_scopeElement = nullptr; }

private:
    TimelineTrigger(const Style::ScopedName&, const Styleable&);
    explicit TimelineTrigger(Vector<Ref<TimelineTriggerRange>>&&);

    bool isTimelineTrigger() const final { return true; }

    void scheduleUpdate() const;

    RefPtr<AnimationTimeline> m_timeline;
    Style::ScopedName m_name;
    WeakStyleable m_declaringStyleable;
    WeakPtr<Element, WeakPtrImplWithEventTargetData> m_scopeElement;
    Style::SingleAnimationTimeline m_source { CSS::Keyword::None { } };
    ResolvableTimelineRange m_activationRange;
    ResolvableTimelineRange m_activeRange;
    Vector<Ref<TimelineTriggerRange>> m_ranges;
};

} // namespace WebCore

SPECIALIZE_TYPE_TRAITS_BEGIN(WebCore::TimelineTrigger)
    static bool isType(const WebCore::AnimationTrigger& trigger) { return trigger.isTimelineTrigger(); }
SPECIALIZE_TYPE_TRAITS_END()
