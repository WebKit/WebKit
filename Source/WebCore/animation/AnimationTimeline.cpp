/*
 * Copyright (C) Canon Inc. 2016
 * Copyright (C) 2017-2025 Apple Inc. All rights reserved.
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
#include "AnimationTimeline.h"

#include "AnimationTimelinesController.h"
#include "KeyframeEffect.h"
#include "KeyframeEffectStack.h"
#include "StyleResolver.h"
#include "StyleSingleAnimationRange.h"
#include "Styleable.h"
#include "WebAnimationUtilities.h"

namespace WebCore {

AnimationTimeline::AnimationTimeline(std::optional<WebAnimationTime> duration)
#if ENABLE(THREADED_ANIMATIONS)
    : m_acceleratedTimelineIdentifier(TimelineIdentifier::generate())
#endif
{
    m_duration = duration;
#if ENABLE(THREADED_ANIMATIONS)
    m_couldBeAcceleratedDuringLastRenderingUpdate = canBeAccelerated();
#endif
}

AnimationTimeline::~AnimationTimeline() = default;

GCRootedVector<WebAnimation*> AnimationTimeline::copyOfRelevantAnimations() const
{
    GCRootedVector<WebAnimation*> result;
    for (auto& weakAnimation : m_animations) {
        if (auto* animation = weakAnimation.get())
            result.append(animation);
    }
    return result;
}

bool AnimationTimeline::hasRelevantAnimations() const
{
    return !m_animations.computeIsEmpty();
}

void AnimationTimeline::animationTimingDidChange(WebAnimation& animation)
{
    updateGlobalPosition(animation);

    if (animation.pending()) {
        if (CheckedPtr controller = this->controller())
            controller->addPendingAnimation(animation);
    }

    if (m_animations.add(animation).isNewEntry) {
        RefPtr timeline = animation.timeline();
        if (timeline && timeline.get() != this)
            timeline->removeAnimation(animation);
        else if (timeline.get() == this) {
            if (auto* keyframeEffect = animation.keyframeEffect()) {
                if (auto styleable = keyframeEffect->targetStyleable())
                    styleable->animationWasAdded(animation);
            }
        }
    }
}

void AnimationTimeline::updateGlobalPosition(WebAnimation& animation)
{
    static uint64_t s_globalPosition = 0;
    if (!animation.globalPosition() && animation.canHaveGlobalPosition())
        animation.setGlobalPosition(++s_globalPosition);
}

void AnimationTimeline::removeAnimation(WebAnimation& animation)
{
    ASSERT(!animation.timeline() || animation.timeline() == this);
    m_animations.remove(animation);
    if (auto* keyframeEffect = animation.keyframeEffect()) {
        if (auto styleable = keyframeEffect->targetStyleable()) {
            styleable->animationWasRemoved(animation);
            if (auto* effectStack = styleable->keyframeEffectStack())
                effectStack->removeEffect(*keyframeEffect);
        }
    }
}

void AnimationTimeline::detachFromDocument()
{
    if (CheckedPtr controller = this->controller())
        controller->removeTimeline(*this);

    auto animationsToRemove = std::exchange(m_animations, { });
    GCRootedVector<WebAnimation*> protectedAnimations;
    for (auto& weakAnimation : animationsToRemove) {
        if (auto* animation = weakAnimation.get())
            protectedAnimations.append(animation);
    }
    for (auto* animation : protectedAnimations)
        animation->remove();
    ASSERT(!hasRelevantAnimations());
}

void AnimationTimeline::suspendAnimations()
{
    for (auto* animation : copyOfRelevantAnimations())
        animation->setSuspended(true);
}

void AnimationTimeline::resumeAnimations()
{
    for (auto* animation : copyOfRelevantAnimations())
        animation->setSuspended(false);
}

bool AnimationTimeline::animationsAreSuspended() const
{
    return controller() && controller()->animationsAreSuspended();
}

Style::SingleAnimationRange AnimationTimeline::defaultRange() const
{
    return {
        .start = { CSS::Keyword::Normal { } },
        .end = { CSS::Keyword::Normal { } },
    };
}


#if ENABLE(THREADED_ANIMATIONS)
Ref<AcceleratedTimeline> AnimationTimeline::acceleratedRepresentation()
{
    ASSERT(canBeAccelerated());
    if (m_acceleratedRepresentation)
        return *m_acceleratedRepresentation;

    auto acceleratedRepresentation = createAcceleratedRepresentation();
    m_acceleratedRepresentation = acceleratedRepresentation.ptr();
    return acceleratedRepresentation;
}

Ref<AcceleratedTimeline> AnimationTimeline::createAcceleratedRepresentation() const
{
    ASSERT_NOT_REACHED();
    return AcceleratedTimeline::create(m_acceleratedTimelineIdentifier, 0_s);
}

void AnimationTimeline::runPostRenderingUpdateTasks()
{
    bool previousCanBeAccelerated = std::exchange(m_couldBeAcceleratedDuringLastRenderingUpdate, canBeAccelerated());
    if (m_couldBeAcceleratedDuringLastRenderingUpdate == previousCanBeAccelerated)
        return;

    for (auto& weakAnimation : m_animations) {
        auto* animation = weakAnimation.get();
        if (!animation)
            continue;
        if (auto* keyframeEffect = animation->keyframeEffect())
            keyframeEffect->timelineAccelerationAbilityDidChange();
    }
}
#endif

} // namespace WebCore
