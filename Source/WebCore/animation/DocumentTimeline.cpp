/*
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
#include "DocumentTimeline.h"

#include "AnimationTimelinesController.h"
#include "CSSProperty.h"
#include "CSSTransition.h"
#include "CustomAnimationOptions.h"
#include "CustomEffect.h"
#include "CustomEffectCallback.h"
#include "Document.h"
#include "ElementAnimationRareData.h"
#include "EventNames.h"
#include "KeyframeEffect.h"
#include "KeyframeEffectStack.h"
#include "Node.h"
#include "Page.h"
#include "RenderElement.h"
#include "RenderObjectInlines.h"
#include "Settings.h"
#include "StyleOriginatedAnimation.h"
#include "WebAnimationTypes.h"
#include <ranges>
#include <wtf/Borrow.h>

#if ENABLE(THREADED_ANIMATIONS)
#include "LocalDOMWindow.h"
#include "Performance.h"
#endif

namespace WebCore {

Ref<DocumentTimeline> DocumentTimeline::create(Document& document)
{
    return adoptRef(*new DocumentTimeline(document, 0_s));
}

Ref<DocumentTimeline> DocumentTimeline::create(Document& document, DocumentTimelineOptions&& options)
{
    return adoptRef(*new DocumentTimeline(document, Seconds::fromMilliseconds(options.originTime)));
}

DocumentTimeline::DocumentTimeline(Document& document, Seconds originTime)
    : m_document(document)
    , m_originTime(originTime)
{
    protect(document.ensureTimelinesController())->addTimeline(*this);
}

DocumentTimeline::~DocumentTimeline() = default;

Document* DocumentTimeline::document() const { return m_document.get(); }

AnimationTimelinesController* DocumentTimeline::controller() const
{
    if (auto* document = m_document.get())
        return &document->ensureTimelinesController();
    return nullptr;
}

void DocumentTimeline::detachFromDocument()
{
    AnimationTimeline::detachFromDocument();

    m_document = nullptr;
}

unsigned DocumentTimeline::numberOfActiveAnimationsForTesting() const
{
    unsigned count = 0;
    for (auto& weakAnimation : m_animations) {
        if (auto* animation = weakAnimation.get(); animation && !animation->isSuspended())
            ++count;
    }
    return count;
}

std::optional<WebAnimationTime> DocumentTimeline::currentTime(UseCachedCurrentTime useCachedCurrentTime)
{
    if (CheckedPtr controller = this->controller()) {
        if (auto currentTime = controller->currentTime(useCachedCurrentTime))
            return *currentTime - m_originTime;
        return std::nullopt;
    }
    return AnimationTimeline::currentTime();
}

void DocumentTimeline::animationTimingDidChange(WebAnimation& animation)
{
    AnimationTimeline::animationTimingDidChange(animation);
    if (animation.isEffectInvalidationSuspended())
        return;

    if (CheckedPtr controller = this->controller())
        controller->scheduleAnimationResolution();
}

void DocumentTimeline::removeAnimation(WebAnimation& animation)
{
    AnimationTimeline::removeAnimation(animation);

    if (hasRelevantAnimations())
        return;

    if (CheckedPtr controller = this->controller())
        controller->documentTimelineDidBecomeEmpty();
}

bool DocumentTimeline::animationCanBeRemoved(WebAnimation& animation)
{
    // https://drafts.csswg.org/web-animations/#removing-replaced-animations

    auto* document = m_document.get();
    ASSERT(document);
    if (!document)
        return false;

    // - is replaceable, and
    if (!animation.isReplaceable())
        return false;

    // - has a replace state of active, and
    if (animation.replaceState() != WebAnimation::ReplaceState::Active)
        return false;

    // - has an associated animation effect whose target element is a descendant of doc, and
    auto* keyframeEffect = animation.keyframeEffect();
    if (!keyframeEffect)
        return false;

    auto target = keyframeEffect->targetStyleable();
    if (!target || !target->element->isDescendantOf(*document))
        return false;

IGNORE_GCC_WARNINGS_BEGIN("dangling-reference")
    CheckedRef style = [&]() -> const Style::ComputedStyle& {
        if (auto* renderer = target->renderer())
            return renderer->style();
        return Style::ComputedStyle::defaultStyleSingleton();
    }();
IGNORE_GCC_WARNINGS_END

    auto resolvedProperty = [&] (AnimatableCSSProperty property) -> AnimatableCSSProperty {
        if (std::holds_alternative<CSSPropertyID>(property))
            return CSSProperty::resolveDirectionAwareProperty(std::get<CSSPropertyID>(property), style->writingMode());
        return property;
    };

    HashSet<AnimatableCSSProperty> propertiesToMatch;
    for (auto property : keyframeEffect->animatedProperties())
        propertiesToMatch.add(resolvedProperty(property));

    GCRootedVector<WebAnimation*> protectedAnimations;
    if (auto* effectStack = target->keyframeEffectStack()) {
        for (auto& weakEffect : effectStack->sortedEffects()) {
            auto* effect = weakEffect.get();
            protectedAnimations.append(effect ? effect->animation() : nullptr);
        }
    }

    for (auto* animationWithHigherCompositeOrder : protectedAnimations | std::views::reverse) {
        if (&animation == animationWithHigherCompositeOrder)
            break;

        if (animationWithHigherCompositeOrder && animationWithHigherCompositeOrder->isReplaceable()) {
            if (auto* keyframeEffectWithHigherCompositeOrder = animationWithHigherCompositeOrder->keyframeEffect()) {
                for (auto property : keyframeEffectWithHigherCompositeOrder->animatedProperties()) {
                    if (propertiesToMatch.remove(resolvedProperty(property)) && propertiesToMatch.isEmpty())
                        break;
                }
            }
        }
    }

    return propertiesToMatch.isEmpty();
}

void DocumentTimeline::removeReplacedAnimations()
{
    // https://drafts.csswg.org/web-animations/#removing-replaced-animations
    auto& eventNames = WebCore::eventNames();
    GCRootedVector<WebAnimation*> animationsToRemove;

    // When asked to remove replaced animations for a Document, doc, then for every animation, animation
    for (auto* animation : copyOfRelevantAnimations()) {
        if (!animationCanBeRemoved(*animation))
            continue;

        // perform the following steps:
        // 1. Set animation's replace state to removed.
        animation->setReplaceState(WebAnimation::ReplaceState::Removed);
        // 2. Create an AnimationPlaybackEvent, removeEvent.
        // 3. Set removeEvent's type attribute to remove.
        // 4. Set removeEvent's currentTime attribute to the current time of animation.
        // 5. Set removeEvent's timelineTime attribute to the current time of the timeline with which animation is associated.
        // 6. If animation has a document for timing, then append removeEvent to its document for timing's pending animation
        //    event queue along with its target, animation. For the scheduled event time, use the result of applying the procedure
        //    to convert timeline time to origin-relative time to the current time of the timeline with which animation is associated.
        //    Otherwise, queue a task to dispatch removeEvent at animation. The task source for this task is the DOM manipulation task source.
        auto scheduledTime = [&]() -> std::optional<Seconds> {
            if (RefPtr documentTimeline = dynamicDowncast<DocumentTimeline>(animation->timeline())) {
                auto currentTime = MonotonicTime::now().secondsSinceEpoch();
                return documentTimeline->convertTimelineTimeToOriginRelativeTime(currentTime);
            }
            return std::nullopt;
        }();
        auto animationCurrentTime = [&]() -> std::optional<Seconds> {
            if (auto animationTime = animation->currentTime())
                return animationTime->time();
            return std::nullopt;
        }();
        animation->enqueueAnimationPlaybackEvent(eventNames.removeEvent, animationCurrentTime, scheduledTime);

        animationsToRemove.append(animation);
    }

    for (auto* animation : animationsToRemove) {
        if (RefPtr timeline = animation->timeline())
            timeline->removeAnimation(*animation);
    }
}

void DocumentTimeline::transitionDidComplete(CSSTransition& transition)
{
    removeAnimation(transition);
    if (auto* keyframeEffect = transition.keyframeEffect()) {
        if (auto styleable = keyframeEffect->targetStyleable()) {
            auto property = transition.property();
            if (styleable->hasRunningTransitionForProperty(property))
                styleable->ensureCompletedTransitionsByProperty().set(property, transition);
        }
    }
}

ExceptionOr<WebAnimation&> DocumentTimeline::animate(Ref<CustomEffectCallback>&& callback, Variant<double, CustomAnimationOptions>&& options)
{
    auto* document = m_document.get();
    if (!document)
        return Exception { ExceptionCode::InvalidStateError };

    String id = emptyString();
    Variant<FramesPerSecond, AnimationFrameRatePreset> frameRate = AnimationFrameRatePreset::Auto;

    auto customEffectOptions = WTF::switchOn(options,
        [](double value) -> Variant<double, EffectTiming> {
            return value;
        },
        [&](const CustomAnimationOptions& options) -> Variant<double, EffectTiming> {
            id = options.id;
            frameRate = options.frameRate;
            return options;
        }
    );

    auto customEffectResult = CustomEffect::create(*document, WTF::move(callback), WTF::move(customEffectOptions));
    if (customEffectResult.hasException())
        return customEffectResult.releaseException();

    auto& animation = WebAnimation::create(*document, &customEffectResult.releaseReturnValue());
    animation.setId(WTF::move(id));
    animation.setBindingsFrameRate(WTF::move(frameRate));

    auto animationPlayResult = animation.play();
    if (animationPlayResult.hasException())
        return animationPlayResult.releaseException();

    return animation;
}

std::optional<FramesPerSecond> DocumentTimeline::maximumFrameRate() const
{
    auto* document = m_document.get();
    if (!document || !document->page())
        return std::nullopt;
    return document->page()->displayNominalFramesPerSecond();
}

Seconds DocumentTimeline::convertTimelineTimeToOriginRelativeTime(Seconds timelineTime) const
{
    // https://drafts.csswg.org/web-animations-1/#ref-for-timeline-time-to-origin-relative-time
    return timelineTime + m_originTime;
}

#if ENABLE(THREADED_ANIMATIONS)
bool DocumentTimeline::canBeAccelerated() const
{
    auto* document = m_document.get();
    return document && document->window();
}

Ref<AcceleratedTimeline> DocumentTimeline::createAcceleratedRepresentation() const
{
    // The origin time of a document timeline is relative to the time origin
    // of the document's associated performance object. We must convert this
    // origin time back to the time scale used in the remote layer tree.
    auto* document = m_document.get();
    ASSERT(document);
    ASSERT(document->window());
    ASSERT(document->settings().threadedTimeBasedAnimationsEnabled());
    Ref window = *document->window();
    auto convertedOriginTime = protect(window->performance())->monotonicTimeFromOriginRelative(m_originTime).secondsSinceEpoch();
    return AcceleratedTimeline::create(m_acceleratedTimelineIdentifier, convertedOriginTime);
}
#endif

} // namespace WebCore
