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
#include "TimelineTrigger.h"

#include "AnimationTimelinesController.h"
#include "AnimationTriggersController.h"
#include "Document.h"
#include "DocumentTimeline.h"
#include "NodeDocument.h"
#include "ScrollTimeline.h"
#include "StyleOriginatedTimelinesController.h"
#include "StyleSingleAnimationRange.h"
#include "ViewTimeline.h"
#include "WebAnimation.h"
#include <wtf/Borrow.h>

namespace WebCore {

static ResolvableTimelineRange defaultRange()
{
    return {
        .start = Style::SingleAnimationRangeStart { CSS::Keyword::Normal { } },
        .end = Style::SingleAnimationRangeEnd { CSS::Keyword::Normal { } },
        .startZoom = Style::ZoomFactor::none(),
        .endZoom = Style::ZoomFactor::none(),
    };
}

Ref<TimelineTrigger> TimelineTrigger::create(const Style::ScopedName& name, const Styleable& declaringStyleable)
{
    return adoptRef(*new TimelineTrigger(name, declaringStyleable));
}

ExceptionOr<Ref<TimelineTrigger>> TimelineTrigger::create(Document& document, Vector<TimelineTriggerRangeInit>&& rangeInits)
{
    // FIXME: support multiple ranges.
    if (rangeInits.size() > 1)
        return Exception { ExceptionCode::TypeError, "Multiple ranges are not supported."_s };

    Vector<Ref<TimelineTriggerRange>> ranges;
    for (auto& rangeInit : borrow(rangeInits)) {
        auto range = TimelineTriggerRange::create(document, WTF::move(rangeInit));
        if (range.hasException())
            return range.releaseException();
        ranges.append(range.releaseReturnValue());
    }

    Ref trigger = adoptRef(*new TimelineTrigger(WTF::move(ranges)));
    protect(document.ensureAnimationTriggersController())->addScriptOriginatedTrigger(trigger);
    return trigger;
}

TimelineTrigger::TimelineTrigger(const Style::ScopedName& name, const Styleable& declaringStyleable)
    : m_name(name)
    , m_declaringStyleable(declaringStyleable)
    , m_activationRange(defaultRange())
    , m_activeRange(defaultRange())
{
}

TimelineTrigger::TimelineTrigger(Vector<Ref<TimelineTriggerRange>>&& ranges)
    : m_activationRange(defaultRange())
    , m_activeRange(defaultRange())
    , m_ranges(WTF::move(ranges))
{
    if (m_ranges.isEmpty())
        return;

    Ref range = m_ranges.first();
    m_timeline = range->timeline();
    m_activationRange = range->activationRange();
    m_activeRange = range->activeRange();
}

void TimelineTrigger::setScopeElement(const Element& element)
{
    m_scopeElement = WeakPtr { &element };
}

void TimelineTrigger::setSource(const Style::SingleAnimationTimeline& source)
{
    auto declaringStyleable = m_declaringStyleable.styleable();

    m_timeline = WTF::switchOn(source,
        [](const CSS::Keyword::None&) -> RefPtr<AnimationTimeline> {
            return nullptr;
        },
        [&](const CSS::Keyword::Auto&) -> RefPtr<AnimationTimeline> {
            if (!declaringStyleable)
                return nullptr;
            return &protect(declaringStyleable->element->document())->timeline();
        },
        [&](const Style::ScopedName&) -> RefPtr<AnimationTimeline> {
            return m_source.isScopedName() ? m_timeline : nullptr;
        },
        [&](const Style::ScrollFunction& scrollFunction) -> RefPtr<AnimationTimeline> {
            if (!declaringStyleable)
                return nullptr;
            if (RefPtr existingScrollTimeline = m_source.isScrollFunction() ? dynamicDowncast<ScrollTimeline>(m_timeline) : nullptr) {
                if (existingScrollTimeline->matchesAnonymousScrollFunctionForSource(scrollFunction, *declaringStyleable))
                    return existingScrollTimeline;
            }
            Ref scrollTimeline = ScrollTimeline::create(scrollFunction->scroller, scrollFunction->axis);
            scrollTimeline->setSource(*declaringStyleable);
            return scrollTimeline;
        },
        [&](const Style::ViewFunction& viewFunction) -> RefPtr<AnimationTimeline> {
            if (!declaringStyleable)
                return nullptr;
            if (RefPtr existingViewTimeline = m_source.isViewFunction() ? dynamicDowncast<ViewTimeline>(m_timeline) : nullptr) {
                if (existingViewTimeline->matchesAnonymousViewFunctionForSubject(viewFunction, Style::ZoomFactor::none(), *declaringStyleable))
                    return existingViewTimeline;
            }
            Ref viewTimeline = ViewTimeline::create({ nullAtom() }, viewFunction->axis, viewFunction->insets, Style::ZoomFactor::none());
            viewTimeline->setSubject(*declaringStyleable);
            return viewTimeline;
        }
    );

    if (m_source == source)
        return;

    m_source = source;
    scheduleUpdate();
}

void TimelineTrigger::resolveNamedSource()
{
    auto name = m_source.tryScopedName();
    if (!name)
        return;

    RefPtr<ScrollTimeline> namedSourceTimeline;
    if (auto declaringStyleable = m_declaringStyleable.styleable()) {
        if (CheckedPtr styleOriginatedTimelinesController = protect(declaringStyleable->element->document())->styleOriginatedTimelinesController())
            namedSourceTimeline = styleOriginatedTimelinesController->activeNamedTimelineForElement(*name, *declaringStyleable);
    }

    if (m_timeline == namedSourceTimeline)
        return;

    m_timeline = WTF::move(namedSourceTimeline);
    scheduleUpdate();
}

void TimelineTrigger::scheduleUpdate() const
{
    // FIXME: Is it likely that a trigger will be associated with animations attached
    // to different document timelines?
    for (Ref animation : animations()) {
        if (RefPtr documentTimeline = dynamicDowncast<DocumentTimeline>(animation->timeline())) {
            if (CheckedPtr timelinesController = documentTimeline->controller())
                timelinesController->scheduleUpdateForTriggeredAnimation();
        }
    }
}

void TimelineTrigger::update()
{
    if (m_animations.isEmptyIgnoringNullReferences())
        return;

    RefPtr timeline = m_timeline;
    if (!timeline)
        return;

    auto currentTime = timeline->currentTime();
    if (!currentTime)
        return;

    // Ranges only apply to progress-based timelines.
    auto contains = [&](const ResolvableTimelineRange& range) {
        if (RefPtr scrollTimeline = dynamicDowncast<ScrollTimeline>(timeline)) {
            auto interval = scrollTimeline->intervalForAttachmentRange(range);
            return *currentTime >= interval.first && *currentTime <= interval.second;
        }
        return true;
    };

    // The trigger activates upon entering its activation range and deactivates upon exiting its active
    // range, which is always a superset of the activation range.
    auto isWithinActivationRange = contains(m_activationRange);
    auto isWithinActiveRange = isWithinActivationRange || contains(m_activeRange);

    for (Ref animation : animations()) {
        // Running an action for a previous animation may have detached this one.
        auto it = m_animations.find(animation);
        if (it == m_animations.end())
            continue;

        auto& state = it->value;
        if (state != State::Active) {
            if (!isWithinActivationRange)
                continue;
            state = State::Active;
            animation->triggerDidTransition(AnimationTriggerTransition::Activation);
        } else if (!isWithinActiveRange) {
            state = State::Inactive;
            animation->triggerDidTransition(AnimationTriggerTransition::Deactivation);
        }
    }
}

} // namespace WebCore
