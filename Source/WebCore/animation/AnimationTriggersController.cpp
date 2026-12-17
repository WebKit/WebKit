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
#include "AnimationTriggersController.h"

#include "CSSAnimation.h"
#include "Document.h"
#include "DocumentTimeline.h"
#include "ElementInlines.h"
#include "Logging.h"
#include "StyleOriginatedTimelinesController.h"
#include "StyleableInlines.h"
#include "TimelineTrigger.h"
#include "ViewTimeline.h"
#include "WebAnimation.h"
#include "WebAnimationTypes.h"
#include <wtf/Borrow.h>
#include <wtf/HashSet.h>
#include <wtf/text/TextStream.h>

namespace WebCore {
DEFINE_ALLOCATOR_WITH_HEAP_IDENTIFIER(AnimationTriggersController);

AnimationTriggersController::AnimationTriggersController(Document& document)
    : m_document(document)
{
}

void AnimationTriggersController::registerNamedTimeline(const Style::ScopedName& scopedName, const Styleable& subject, const Style::SingleAnimationTimeline& source, ResolvableTimelineRange&& activationRange, ResolvableTimelineRange&& activeRange)
{
    LOG_WITH_STREAM(Animations, stream << "AnimationTriggersController::registerNamedTimeline: " << scopedName.name << " subject: " << subject);

    auto& timelines = this->timelines(scopedName.name);

    RefPtr trigger = [&] -> RefPtr<TimelineTrigger> {
        for (auto& timeline : borrow(timelines)) {
            if (RefPtr viewTimeline = dynamicDowncast<ViewTimeline>(timeline); viewTimeline && viewTimeline->subjectStyleable() == subject) {
                if (RefPtr existingTrigger = triggerForTimeline(*viewTimeline)) {
                    updateTimelineName(*viewTimeline, scopedName);
                    return existingTrigger;
                }
            }
        }
        return nullptr;
    }();

    if (!trigger) {
        trigger = TimelineTrigger::create(subject);
        Ref timeline = ViewTimeline::create(scopedName, ScrollAxis::Block, CSS::Keyword::Auto { }, Style::ZoomFactor::none());
        timeline->setSubject(subject);
        m_triggers.add(timeline, Ref { *trigger });
        registerTimeline(timelines, WTF::move(timeline));
    }

    trigger->setSource(source);
    trigger->setActivationRange(WTF::move(activationRange));
    trigger->setActiveRange(WTF::move(activeRange));

    // A named source is resolved once style has been resolved since the timeline it refers to may
    // not have been registered yet, and the declaring element may have moved since it was last resolved.
    if (source.isScopedName())
        m_triggersPendingNamedSourceResolution.add(*trigger);
}

void AnimationTriggersController::addScriptOriginatedTrigger(TimelineTrigger& trigger)
{
    m_scriptOriginatedTriggers.add(trigger);
}

RefPtr<TimelineTrigger> AnimationTriggersController::triggerForTimeline(ScrollTimeline& timeline) const
{
    auto it = m_triggers.find(timeline);
    if (it == m_triggers.end())
        return nullptr;
    return it->value.ptr();
}

void AnimationTriggersController::forEachTrigger(NOESCAPE const Function<bool(TimelineTrigger&)>& function) const
{
    auto didStop = false;
    forEachTimeline([&](ScrollTimeline& timeline) {
        if (RefPtr trigger = triggerForTimeline(timeline))
            didStop = function(*trigger);
        return didStop;
    });

    if (didStop)
        return;

    for (Ref trigger : copyToVectorOf<Ref<TimelineTrigger>>(m_scriptOriginatedTriggers)) {
        if (function(trigger))
            return;
    }
}

std::optional<Style::ScopedName> AnimationTriggersController::resolutionScopedNameForAnimation(const CSSAnimation& animation) const
{
    Ref protectedAnimation = animation;
    if (!protectedAnimation->hasStyleOriginatedTrigger())
        return std::nullopt;
    auto& trigger = protectedAnimation->backingStyleAnimation().trigger();
    ASSERT(trigger.size());
    return trigger[0].name;
}

void AnimationTriggersController::scrollableAreaDidScroll(const ScrollableArea& scrollableArea)
{
    // FIXME: it ought to be more efficient to maintain a list of triggers with pending animations.
    forEachTrigger([&](TimelineTrigger& trigger) {
        RefPtr sourceTimeline = dynamicDowncast<ScrollTimeline>(trigger.timeline());
        if (!sourceTimeline || sourceTimeline->sourceScrollableArea() != &scrollableArea)
            return false;
        for (Ref animation : trigger.animations()) {
            if (RefPtr documentTimeline = dynamicDowncast<DocumentTimeline>(animation->timeline())) {
                documentTimeline->scheduleUpdateForTriggeredAnimation();
                return true;
            }
        }
        return false;
    });
}

void AnimationTriggersController::documentDidResolveStyle()
{
    ScopedTimelines::documentDidResolveStyle();
    resolveNamedSources();
    m_triggers.removeNullReferences();
}

void AnimationTriggersController::resolveNamedSources()
{
    auto triggersPendingNamedSourceResolution = std::exchange(m_triggersPendingNamedSourceResolution, { });

    auto namedTimelinesVersion = [&] -> uint64_t {
        CheckedPtr styleOriginatedTimelinesController = protect(m_document.get())->styleOriginatedTimelinesController();
        return styleOriginatedTimelinesController ? styleOriginatedTimelinesController->namedTimelinesVersion() : 0;
    }();

    // If named timelines changed since named sources were last resolved, any named source may now resolve to
    // a different timeline. Otherwise, only the triggers whose source was set since need to be resolved.
    if (namedTimelinesVersion != m_namedTimelinesVersionForNamedSources) {
        m_namedTimelinesVersionForNamedSources = namedTimelinesVersion;
        forEachTrigger([](TimelineTrigger& trigger) {
            trigger.resolveNamedSource();
            return false;
        });
        return;
    }

    for (Ref trigger : copyToVectorOf<Ref<TimelineTrigger>>(triggersPendingNamedSourceResolution))
        trigger->resolveNamedSource();
}

void AnimationTriggersController::updateNamedTimelineMapForTriggerScope(const Style::NameScope& scope, const Styleable& styleable)
{
    updateNamedTimelineMapForTimelineScope(scope, styleable);

    // Updating the scope only updates the triggers declared within the scope element, but animations within
    // the scope element may no longer see the triggers they used to, so their triggers are resolved again.
    Vector<Ref<CSSAnimation>> triggeredCSSAnimations;
    forEachTrigger([&](TimelineTrigger& trigger) {
        for (Ref animation : trigger.animations()) {
            if (RefPtr cssAnimation = dynamicDowncast<CSSAnimation>(animation); cssAnimation && cssAnimation->owningElement())
                triggeredCSSAnimations.append(cssAnimation.releaseNonNull());
        }
        return false;
    });
    for (Ref cssAnimation : triggeredCSSAnimations)
        syncAnimationWithScopedTimelines(cssAnimation);
}

void AnimationTriggersController::updateTriggers()
{
    forEachTrigger([](TimelineTrigger& trigger) {
        protect(trigger)->update();
        return false;
    });
}

void AnimationTriggersController::syncAnimationWithScopedTimelines(CSSAnimation& animation) const
{
    protect(animation)->syncTrigger();
}

void AnimationTriggersController::scopedTimelineWasResolvedForAnimation(CSSAnimation& animation, RefPtr<ScrollTimeline>&& timeline) const
{
    protect(animation)->scopedTriggerWasResolved(timeline ? triggerForTimeline(*timeline) : nullptr);
}

Vector<Ref<WebAnimation>> AnimationTriggersController::animationsAssociatedWithTimeline(ScrollTimeline& timeline) const
{
    if (RefPtr trigger = triggerForTimeline(timeline))
        return trigger->animations();
    return ScopedTimelines::animationsAssociatedWithTimeline(timeline);
}

bool AnimationTriggersController::isAwaitingScopedTimelineResolution(const CSSAnimation& animation) const
{
    return !animation.trigger() && !animation.isTriggerDisarmed() && animation.hasStyleOriginatedTrigger();
}

} // namespace WebCore
