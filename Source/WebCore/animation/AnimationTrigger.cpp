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
#include "AnimationTrigger.h"

#include "CSSAnimation.h"
#include "WebAnimation.h"
#include "WebAnimationUtilities.h"

namespace WebCore {

AnimationTrigger::~AnimationTrigger() = default;

ExceptionOr<void> AnimationTrigger::addAnimation(WebAnimation& animation, AnimationTriggerAction activateAction, AnimationTriggerAction deactivateAction)
{
    // https://github.com/w3c/csswg-drafts/pull/14044 (attach an animation to a trigger)
    RefPtr currentTrigger = animation.trigger();
    if (currentTrigger && currentTrigger != this)
        return Exception { ExceptionCode::NotSupportedError, "An animation cannot be attached to multiple triggers."_s };

    if (animation.playState() == WebAnimation::PlayState::Idle) {
        auto pauseResult = animation.pause();
        if (pauseResult.hasException())
            return pauseResult.releaseException();
    }

    auto currentActivationAction = currentTrigger ? animation.triggerActions().first : AnimationTriggerAction::None;

    if (auto* cssAnimation = dynamicDowncast<CSSAnimation>(animation))
        cssAnimation->triggerWasSetUsingBindings();

    animation.setTriggerActions(activateAction, deactivateAction);
    animation.setTrigger(this);

    // Newly attached animations are activated by the trigger's next update if it is active.
    auto it = m_animations.find(animation);
    if (it != m_animations.end() && it->value == State::Active && currentActivationAction != activateAction)
        animation.triggerDidTransition(AnimationTriggerTransition::Activation);

    return { };
}

void AnimationTrigger::removeAnimation(WebAnimation& animation)
{
    if (animation.trigger() != this)
        return;

    if (auto* cssAnimation = dynamicDowncast<CSSAnimation>(animation))
        cssAnimation->triggerWasSetUsingBindings();

    animation.setTrigger(nullptr);
}

Vector<GCPersistent<WebAnimation>> AnimationTrigger::getAnimations() const
{
    auto rawAnimations = this->animations();
    std::ranges::sort(rawAnimations, compareAnimationsByCompositeOrder, [](auto* animation) -> WebAnimation& {
        return *animation;
    });
    return WTF::map(rawAnimations.storage(), [](auto* animation) {
        return GCPersistent<WebAnimation> { animation };
    });
}

void AnimationTrigger::animationWasAttached(WebAnimation& animation)
{
    m_animations.add(animation, State::Pending);
}

void AnimationTrigger::animationWasDetached(WebAnimation& animation)
{
    m_animations.remove(animation);
}

GCRootedVector<WebAnimation*> AnimationTrigger::animations() const
{
    GCRootedVector<WebAnimation*> animations;
    for (auto [weakAnimation, state] : m_animations) {
        if (auto* animation = weakAnimation.get())
            animations.append(animation);
    }
    return animations;
}

} // namespace WebCore
