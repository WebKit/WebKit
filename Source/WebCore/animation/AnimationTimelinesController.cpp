/*
 * Copyright (C) 2020-2025 Apple Inc. All rights reserved.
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
#include "AnimationTimelinesController.h"

#include "AnimationEventBase.h"
#include "AnimationPlaybackEvent.h"
#include "AnimationTriggersController.h"
#include "CSSAnimation.h"
#include "CSSTransition.h"
#include "ContainerNodeInlines.h"
#include "CustomEffect.h"
#include "DocumentPage.h"
#include "DocumentTimeline.h"
#include "DocumentWindow.h"
#include "ElementInlines.h"
#include "GraphicsLayer.h"
#include "KeyframeEffect.h"
#include "KeyframeEffectStack.h"
#include "LocalDOMWindow.h"
#include "Logging.h"
#include "RenderBoxModelObject.h"
#include "RenderLayer.h"
#include "RenderLayerBacking.h"
#include "RenderObject.h"
#include "ScrollTimeline.h"
#include "Settings.h"
#include "StyleOriginatedTimelinesController.h"
#include "TaskSource.h"
#include "ViewTimeline.h"
#include "WebAnimation.h"
#include <ranges>
#include <wtf/Borrow.h>
#include <wtf/HashSet.h>
#include <wtf/Ref.h>
#include <wtf/text/TextStream.h>

#if ENABLE(THREADED_ANIMATIONS)
#include "AcceleratedEffectStackUpdater.h"
#endif

namespace WebCore {
DEFINE_ALLOCATOR_WITH_HEAP_IDENTIFIER(AnimationTimelinesController);

AnimationTimelinesController::AnimationTimelinesController(Document& document)
    : m_cachedCurrentTimeClearanceTimer(*this, &AnimationTimelinesController::clearCachedCurrentTime)
    , m_tickScheduleTimer(*this, &AnimationTimelinesController::scheduleAnimationResolution)
    , m_document(document)
{
    if (RefPtr page = document.page()) {
        if (page->settings().hiddenPageCSSAnimationSuspensionEnabled() && !page->isVisible())
            suspendAnimations();
    }
}

AnimationTimelinesController::~AnimationTimelinesController() = default;

void AnimationTimelinesController::addTimeline(AnimationTimeline& timeline)
{
    m_timelines.add(timeline);

    if (m_isSuspended)
        timeline.suspendAnimations();
    else
        timeline.resumeAnimations();
}

void AnimationTimelinesController::removeTimeline(AnimationTimeline& timeline)
{
    m_timelines.remove(timeline);
}

void AnimationTimelinesController::detachFromDocument()
{
    m_pendingAnimationsProcessingTaskCancellationGroup.cancel();

    while (RefPtr timeline = m_timelines.takeAny())
        timeline->detachFromDocument();

    m_tickScheduleTimer.stop();
    m_pendingAnimationEvents.clear();
    m_acceleratedAnimationsPendingRunningStateChange.clear();
    m_isDetachedFromDocument = true;
}

void AnimationTimelinesController::addPendingAnimation(WebAnimation& animation)
{
    m_pendingAnimations.add(animation);
}

void AnimationTimelinesController::updateAnimationsAndSendEvents(ReducedResolutionSeconds timestamp)
{
    auto previousMaximumAnimationFrameRate = maximumAnimationFrameRate();
    // This will hold the frame rate at which we would schedule updates not
    // accounting for the frame rate of animations.
    std::optional<FramesPerSecond> defaultTimelineFrameRate;
    // This will hold the frame rate used for this timeline until now.
    std::optional<FramesPerSecond> previousTimelineFrameRate;
    if (RefPtr page = m_document->page()) {
        defaultTimelineFrameRate = page->preferredRenderingUpdateFramesPerSecond({ Page::PreferredRenderingUpdateOption::IncludeThrottlingReasons });
        previousTimelineFrameRate = page->preferredRenderingUpdateFramesPerSecond({
            Page::PreferredRenderingUpdateOption::IncludeThrottlingReasons,
            Page::PreferredRenderingUpdateOption::IncludeAnimationsFrameRate
        });
    }

    LOG_WITH_STREAM(Animations, stream << "AnimationTimelinesController::updateAnimationsAndSendEvents for time " << timestamp);

    // We need to copy m_timelines before iterating over its members since the steps in this procedure may mutate m_timelines.
    const auto protectedTimelines = copyToVectorOf<Ref<AnimationTimeline>>(m_timelines);

    // We need to freeze the current time even if no animation is running.
    // document.timeline.currentTime may be called from a rAF callback and
    // it has to match the rAF timestamp.
    if (!m_isSuspended)
        cacheCurrentTime(timestamp);

    m_frameRateAligner.beginUpdate(timestamp, previousTimelineFrameRate);

    auto& document = this->document();
    auto shouldDispatchProgressEvents = protect(document.settings())->webAnimationsCustomEffectsEnabled() ? WebAnimation::ShouldDispatchProgressEvent::Yes : WebAnimation::ShouldDispatchProgressEvent::No;

    // Updating animations and sending events may invalidate the timing of some animations, so we must set the m_animationResolutionScheduled
    // flag to false prior to running that procedure to allow animation with timing model updates to schedule updates.
    bool wasAnimationResolutionScheduled = std::exchange(m_animationResolutionScheduled, false);
    bool shouldUpdateDocumentTimelines = wasAnimationResolutionScheduled && !m_isSuspended && shouldRunUpdateAnimationsAndSendEventsIgnoringSuspensionState();
    if (shouldUpdateDocumentTimelines) {
        m_numberOfAnimationTimelineInvalidationsForTesting++;

        // enqueueAnimationEvent() calls scheduleAnimationResolution() to ensure that the "update animations and send events"
        // procedure is run and enqueued events are dispatched in the next frame. However, events that are enqueued while
        // this procedure is running should not schedule animation resolution until the event queue has been cleared.
        m_shouldScheduleAnimationResolutionForNewPendingEvents = false;

        m_hasPendingTriggeredAnimations = false;
    }

    // 1. Update the current time of all timelines associated with document passing now as the timestamp.
    ASSERT(m_updatedScrollTimelines.isEmpty());
    Vector<Ref<AnimationTimeline>> timelinesToUpdate;
    GCRootedVector<WebAnimation*> animationsToRemove;
    GCRootedVector<CSSTransition*> completedTransitions;
    GCRootedVector<CustomEffect*> customEffects;
    for (auto& timeline : protectedTimelines) {
        // Document timelines are only updated as part of a scheduled animation resolution.
        if (is<DocumentTimeline>(timeline)) {
            if (!shouldUpdateDocumentTimelines)
                continue;
        } else if (timeline->documentWillUpdateAnimationsAndSendEvents() == AnimationTimeline::ShouldUpdateAnimationsAndSendEvents::No)
            continue;

        timelinesToUpdate.append(timeline.copyRef());

        // https://drafts.csswg.org/scroll-animations-1/#event-loop
        if (RefPtr scrollTimeline = dynamicDowncast<ScrollTimeline>(timeline))
            m_updatedScrollTimelines.append(*scrollTimeline);
    }

    // Progress-based timelines have now been updated so we can update animation triggers
    // which may depend on those.
    if (CheckedPtr animationTriggersController = document.animationTriggersController())
        animationTriggersController->updateTriggers();

    // Finally, we can update animations.
    for (auto& timeline : borrow(timelinesToUpdate)) {
        for (auto* animation : timeline->copyOfRelevantAnimations()) {
            if (animation->isSkippedContentAnimation())
                continue;

            if (animation->timeline() != timeline.ptr()) {
                ASSERT(!animation->timeline());
                continue;
            }

            // Even though this animation is relevant, its frame rate may be such that it should
            // be disregarded during this update. If it does not specify an explicit frame rate,
            // this means this animation uses the default frame rate at which we typically schedule
            // updates not accounting for the frame rate of animations.
            auto animationFrameRate = animation->frameRate();
            if (!animationFrameRate)
                animationFrameRate = defaultTimelineFrameRate;

            if (animationFrameRate) {
                ASSERT(*animationFrameRate > 0);
                auto shouldUpdate = m_frameRateAligner.updateFrameRate(*animationFrameRate);
                // Even if we're told not to update, any newly-added animation should fire right away,
                // it will align with other animations of that frame rate at the next opportunity.
                if (shouldUpdate == FrameRateAligner::ShouldUpdate::No && !animation->pending())
                    continue;
            }

            // This will notify the animation that timing has changed and will call automatically
            // schedule invalidation if required for this animation.
            animation->tick(shouldDispatchProgressEvents);

            if (auto* customEffect = dynamicDowncast<CustomEffect>(animation->effect()))
                customEffects.append(customEffect);

            if (!animation->isRelevant() && !animation->needsTick() && !isPendingTimelineAttachment(*animation))
                animationsToRemove.append(animation);

            if (auto* transition = dynamicDowncast<CSSTransition>(animation)) {
                if (!transition->needsTick() && transition->playState() == WebAnimation::PlayState::Finished && transition->owningElement())
                    completedTransitions.append(transition);
            }
        }
    }

    m_frameRateAligner.finishUpdate();

    // If the maximum frame rate we've encountered is the same as the default frame rate,
    // let's reset it to not have an explicit value which will indicate that there is no
    // need to override the default animation frame rate to service animations.
    auto maximumAnimationFrameRate = m_frameRateAligner.maximumFrameRate();
    if (maximumAnimationFrameRate == defaultTimelineFrameRate)
        maximumAnimationFrameRate = std::nullopt;

    // Ensure the timeline updates at the maximum frame rate we've encountered for our animations.
    if (previousMaximumAnimationFrameRate != maximumAnimationFrameRate) {
        if (RefPtr page = m_document->page()) {
            if (previousTimelineFrameRate != maximumAnimationFrameRate)
                page->timelineControllerMaximumAnimationFrameRateDidChange(*this);
        }
    }

    if (timelinesToUpdate.isEmpty() && !shouldUpdateDocumentTimelines)
        return;

    // 2. Remove replaced animations for document.
    for (auto& timeline : protectedTimelines) {
        if (RefPtr documentTimeline = dynamicDowncast<DocumentTimeline>(timeline))
            documentTimeline->removeReplacedAnimations();
    }

    // Unnumbered. Trigger all callbacks for custom effects associated to an animation
    // updated as timelines were updated in step 1.
    for (auto* customEffect : customEffects)
        customEffect->triggerCallback();

    // 3. Perform a microtask checkpoint.
    document.performMicrotaskCheckpoint();

    // 4. Let events to dispatch be a copy of doc's pending animation event queue.
    // 5. Clear doc's pending animation event queue.
    m_shouldScheduleAnimationResolutionForNewPendingEvents = true;
    auto events = std::exchange(m_pendingAnimationEvents, { });

    // 6. Perform a stable sort of the animation events in events to dispatch as follows.
    std::ranges::stable_sort(events, compareAnimationEventsByCompositeOrder, [](auto& pendingEvent) -> const AnimationEventBase& {
        return *pendingEvent.event;
    });

    // 7. Dispatch each of the events in events to dispatch at their corresponding target using the order established in the previous step.
    for (auto& pendingEvent : borrow(events))
        protect(pendingEvent.event->target())->dispatchEvent(*pendingEvent.event);

    // This will cancel any scheduled invalidation if we end up removing all animations.
    for (auto* animation : animationsToRemove) {
        // An animation that was initially marked as irrelevant may have changed while
        // we were sending events, so redo the the check for whether it should be removed.
        if (RefPtr timeline = animation->timeline()) {
            if (!animation->isRelevant() && !animation->needsTick())
                timeline->removeAnimation(*animation);
        }
    }

    // Now that animations that needed removal have been removed, update the list of completed transitions.
    // This needs to happen after dealing with the list of animations to remove as the animation may have been
    // removed from the list of completed transitions otherwise.
    for (auto* completedTransition : completedTransitions) {
        if (RefPtr documentTimeline = dynamicDowncast<DocumentTimeline>(completedTransition->timeline()))
            documentTimeline->transitionDidComplete(*completedTransition);
    }

    if (shouldUpdateDocumentTimelines) {
        applyPendingAcceleratedAnimations();

        if (!m_animationResolutionScheduled)
            scheduleNextTick();
    }
}

void AnimationTimelinesController::updateStaleScrollTimelines()
{
    // https://drafts.csswg.org/scroll-animations-1/#event-loop
    auto scrollTimelines = std::exchange(m_updatedScrollTimelines, { });
    for (auto scrollTimeline : scrollTimelines)
        scrollTimeline->updateCurrentTimeIfStale();
}

bool AnimationTimelinesController::hasProgressBasedScrollDrivenAnimation() const
{
    for (Ref timeline : m_timelines) {
        if (!timeline->isProgressBased())
            continue;
        for (auto& weakAnimation : timeline->relevantAnimations()) {
            auto* animation = weakAnimation.get();
            if (!animation)
                continue;
            auto* effect = animation->keyframeEffect();
            if (effect && !effect->isCompletelyAccelerated())
                return true;
        }
    }
    return false;
}

#if ENABLE(THREADED_ANIMATIONS)
void AnimationTimelinesController::runPostRenderingUpdateTasks()
{
    Ref settings = m_document->settings();
    if (!settings->threadedScrollDrivenAnimationsEnabled() && !settings->threadedTimeBasedAnimationsEnabled())
        return;
    for (Ref timeline : m_timelines)
        timeline->runPostRenderingUpdateTasks();
    if (m_acceleratedEffectStackUpdater)
        m_acceleratedEffectStackUpdater->update();
}
#endif

std::optional<Seconds> AnimationTimelinesController::timeUntilNextTickForAnimationsWithFrameRate(FramesPerSecond frameRate) const
{
    if (!m_cachedCurrentTime)
        return std::nullopt;
    return m_frameRateAligner.timeUntilNextUpdateForFrameRate(frameRate, *m_cachedCurrentTime);
};

void AnimationTimelinesController::suspendAnimations()
{
    if (m_isSuspended)
        return;

    if (!m_cachedCurrentTime)
        m_cachedCurrentTime = liveCurrentTime();

    m_cachedCurrentTimeClearanceTimer.stop();

    for (auto& timeline : copyToVectorOf<Ref<AnimationTimeline>>(m_timelines))
        timeline->suspendAnimations();

    applyPendingAcceleratedAnimations();

    m_tickScheduleTimer.stop();

    m_isSuspended = true;
}

void AnimationTimelinesController::resumeAnimations()
{
    if (!m_isSuspended)
        return;

    m_isSuspended = false;

    clearCachedCurrentTime();

    for (Ref timeline : m_timelines)
        timeline->resumeAnimations();

    scheduleAnimationResolution();
}

Seconds AnimationTimelinesController::animationInterval() const
{
    RefPtr page = m_document->page();
    return page ? page->preferredRenderingUpdateInterval() : Seconds::infinity();
}

bool AnimationTimelinesController::hasRelevantAnimationsInDocumentTimelines() const
{
    for (Ref timeline : m_timelines) {
        if (is<DocumentTimeline>(timeline) && timeline->hasRelevantAnimations())
            return true;
    }
    return false;
}

bool AnimationTimelinesController::shouldRunUpdateAnimationsAndSendEventsIgnoringSuspensionState() const
{
    if (!m_pendingAnimationEvents.isEmpty() || !m_acceleratedAnimationsPendingRunningStateChange.isEmpty() || m_hasPendingTriggeredAnimations)
        return true;
#if ENABLE(THREADED_ANIMATIONS)
    if (m_acceleratedEffectStackUpdater && m_acceleratedEffectStackUpdater->hasTargetsPendingUpdate())
        return true;
#endif
    return hasRelevantAnimationsInDocumentTimelines();
}

void AnimationTimelinesController::scheduleAnimationResolution()
{
    if (m_isSuspended || m_animationResolutionScheduled)
        return;

    RefPtr page = m_document->page();
    if (!page)
        return;

    bool havePendingActivity = shouldRunUpdateAnimationsAndSendEventsIgnoringSuspensionState();
    LOG_WITH_STREAM(Animations, stream << "AnimationTimelinesController " << this << " scheduleAnimationResolution - havePendingActivity " << havePendingActivity);

    // We need some relevant animations or pending events to proceed.
    if (!havePendingActivity)
        return;

    page->scheduleRenderingUpdate(RenderingUpdateStep::Animations);
    m_animationResolutionScheduled = true;
}

void AnimationTimelinesController::scheduleNextTick()
{
    // If we have pending animation events, we need to schedule an update right away.
    if (!m_pendingAnimationEvents.isEmpty())
        scheduleAnimationResolution();

    Seconds scheduleDelay = Seconds::infinity();

    const auto nextTickTimeEpsilon = 1_ms;

    auto animationInterval = this->animationInterval();

    // There is no tick to schedule if we don't have any relevant animations.
    for (Ref timeline : m_timelines) {
        if (!is<DocumentTimeline>(timeline))
            continue;

        for (auto& weakAnimation : timeline->relevantAnimations()) {
            auto* animation = weakAnimation.get();
            if (!animation || !animation->isRelevant())
                continue;

            // Get the time until the next tick for this animation. This does not
            // account for the animation frame rate, only accounting for the timing
            // model and the playback rate.
            auto animationTimeToNextRequiredTick = animation->timeToNextTick();

            if (auto animationFrameRate = animation->frameRate()) {
                // Now let's get the time until any animation with this animation's frame rate would tick.
                // If that time is longer than what we previously computed without accounting for the frame
                // rate, we use this time instead since our animation wouldn't tick anyway since we would
                // ignore it in updateAnimationsAndSendEvents(). Doing this ensures that we don't schedule
                // updates that wouldn't actually yield any work and guarantees that in a page with only
                // animations as the source for scheduling updates, updates are only scheduled at the minimal
                // frame rate.
                auto timeToNextPossibleTickAccountingForFrameRate = timeUntilNextTickForAnimationsWithFrameRate(*animationFrameRate);
                if (timeToNextPossibleTickAccountingForFrameRate && animationTimeToNextRequiredTick < *timeToNextPossibleTickAccountingForFrameRate)
                    animationTimeToNextRequiredTick = *timeToNextPossibleTickAccountingForFrameRate - nextTickTimeEpsilon;
            }

            if (animationTimeToNextRequiredTick < animationInterval) {
                LOG_WITH_STREAM(Animations, stream << "AnimationTimelinesController " << this << " scheduleNextTick - scheduleAnimationResolution now");
                scheduleAnimationResolution();
                return;
            }
            scheduleDelay = std::min(scheduleDelay, animationTimeToNextRequiredTick);
        }
    }

    if (scheduleDelay < Seconds::infinity()) {
        scheduleDelay = std::max(scheduleDelay - animationInterval, 0_s);
        LOG_WITH_STREAM(Animations, stream << "AnimationTimelinesController " << this << " scheduleNextTick - scheduleDelay " << scheduleDelay);
        m_tickScheduleTimer.startOneShot(scheduleDelay);
    }
}

void AnimationTimelinesController::documentTimelineDidBecomeEmpty()
{
    // There is no tick to schedule if no document timeline has relevant animations.
    if (!hasRelevantAnimationsInDocumentTimelines())
        m_tickScheduleTimer.stop();
}

void AnimationTimelinesController::styleOriginatedAnimationsWereCreated()
{
    scheduleAnimationResolution();
}

void AnimationTimelinesController::scheduleUpdateForTriggeredAnimation()
{
    if (m_hasPendingTriggeredAnimations)
        return;

    m_hasPendingTriggeredAnimations = true;
    scheduleAnimationResolution();
}

void AnimationTimelinesController::animationAcceleratedRunningStateDidChange(WebAnimation& animation)
{
    if (m_isDetachedFromDocument)
        return;

    m_acceleratedAnimationsPendingRunningStateChange.add(animation);
    scheduleAnimationResolution();
}

void AnimationTimelinesController::applyPendingAcceleratedAnimations()
{
    auto acceleratedAnimationsPendingRunningStateChange = std::exchange(m_acceleratedAnimationsPendingRunningStateChange, { });

    HashSet<KeyframeEffectStack*> keyframeEffectStacksToUpdate;

    bool hasForcedLayout = false;
    for (auto& animation : acceleratedAnimationsPendingRunningStateChange) {
        if (auto* keyframeEffect = animation->keyframeEffect()) {
            if (!hasForcedLayout)
                hasForcedLayout |= keyframeEffect->forceLayoutIfNeeded();

            // If the animation is no longer relevant, apply the pending accelerations in isolation.
            if (!animation->isRelevant()) {
                keyframeEffect->applyPendingAcceleratedActions();
                continue;
            }

            // Otherwise, this accelerated animation exists in the context of an effect stack and we must
            // update all effects in that stack to ensure their sort order is respected.
            if (auto target = keyframeEffect->targetStyleable()) {
                auto* keyframeEffectStack = target ? target->keyframeEffectStack() : nullptr;
                if (keyframeEffectStack)
                    keyframeEffectStacksToUpdate.add(keyframeEffectStack);
            }
        }
    }

    for (auto* keyframeEffectStack : keyframeEffectStacksToUpdate)
        keyframeEffectStack->applyPendingAcceleratedActions();
}

void AnimationTimelinesController::enqueueAnimationEvent(AnimationEventBase& event)
{
    // Once detached from its document, this controller will never dispatch events
    // again, so we must not hold onto them and their targets.
    if (m_isDetachedFromDocument)
        return;

    // Keep the JS wrapper of the animation, and thus its event listeners, alive until an event targeting it is dispatched.
    // We hold onto pending events until they are all dispatched, so this also covers garbage collection triggered by a
    // listener for an earlier event.
    RefPtr<ActiveDOMObject::PendingActivity<WebAnimation>> animationPendingActivity;
    if (auto* animation = event.animation(); animation && is<AnimationPlaybackEvent>(event))
        animationPendingActivity = animation->makePendingActivity(*animation);
    m_pendingAnimationEvents.append({ event, WTF::move(animationPendingActivity) });
    if (m_shouldScheduleAnimationResolutionForNewPendingEvents)
        scheduleAnimationResolution();
}

bool AnimationTimelinesController::hasPendingAnimationEventForAnimation(const WebAnimation& animation) const
{
    return m_pendingAnimationEvents.containsIf([&](auto& pendingEvent) {
        return pendingEvent.event->animation() == &animation;
    });
}

ReducedResolutionSeconds AnimationTimelinesController::liveCurrentTime() const
{
    return protect(document().window())->nowTimestamp();
}

std::optional<ReducedResolutionSeconds> AnimationTimelinesController::currentTime(UseCachedCurrentTime useCachedCurrentTime)
{
    if (!m_document->window())
        return std::nullopt;

    if (useCachedCurrentTime == UseCachedCurrentTime::No && !m_isSuspended)
        return liveCurrentTime();

    if (!m_cachedCurrentTime)
        cacheCurrentTime(liveCurrentTime());

    return *m_cachedCurrentTime;
}

void AnimationTimelinesController::cacheCurrentTime(ReducedResolutionSeconds newCurrentTime)
{
    if (m_cachedCurrentTime == newCurrentTime)
        return;

    m_cachedCurrentTimeClearanceTimer.stop();

    // We can get in a situation where the event loop will not run a task that had been enqueued.
    // If that is the case, we must clear the task group and run the callback prior to adding a
    // new task.
    if (m_pendingAnimationsProcessingTaskCancellationGroup.hasPendingTask() && m_cachedCurrentTime) {
        m_pendingAnimationsProcessingTaskCancellationGroup.cancel();
        processPendingAnimations();
    }

    m_cachedCurrentTime = newCurrentTime;

    // As we've advanced to a new current time, we want all animations created during this run
    // loop to have this newly-cached current time as their start time. To that end, we schedule
    // a task to set that current time on all animations created until then as their pending
    // start time.
    if (!m_pendingAnimationsProcessingTaskCancellationGroup.hasPendingTask()) {
        CancellableTask task(m_pendingAnimationsProcessingTaskCancellationGroup, std::bind(&AnimationTimelinesController::processPendingAnimations, this));
        document().queueTask(TaskSource::InternalAsyncTask, WTF::move(task));
    }

    if (!m_isSuspended) {
        // In order to not have a stale cached current time, we schedule a timer to reset it
        // in the time it would take an animation frame to run under normal circumstances.
        RefPtr page = m_document->page();
        auto renderingUpdateInterval = page ? page->preferredRenderingUpdateInterval() : FullSpeedAnimationInterval;
        m_cachedCurrentTimeClearanceTimer.startOneShot(renderingUpdateInterval);
    }
}

void AnimationTimelinesController::clearCachedCurrentTime()
{
    ASSERT(!m_isSuspended);
    m_cachedCurrentTime = std::nullopt;
}

void AnimationTimelinesController::processPendingAnimations()
{
    if (m_isSuspended || !m_cachedCurrentTime)
        return;

    ASSERT(!m_pendingAnimationsProcessingTaskCancellationGroup.hasPendingTask());

    bool didSetPendingStartTime = false;
    auto pendingAnimations = std::exchange(m_pendingAnimations, { });
    for (auto& weakPendingAnimation : pendingAnimations) {
        if (auto* pendingAnimation = weakPendingAnimation.get()) {
            if (pendingAnimation->timeline() && pendingAnimation->timeline()->isMonotonic()) {
                pendingAnimation->setPendingStartTime(*m_cachedCurrentTime);
                didSetPendingStartTime = true;
            }
        }
    }

    if (didSetPendingStartTime)
        scheduleAnimationResolution();
}

bool AnimationTimelinesController::isPendingTimelineAttachment(const WebAnimation& animation) const
{
    CheckedPtr styleOriginatedTimelinesController = document().styleOriginatedTimelinesController();
    return styleOriginatedTimelinesController && styleOriginatedTimelinesController->isPendingTimelineAttachment(animation);
}

#if ENABLE(THREADED_ANIMATIONS)
void AnimationTimelinesController::scheduleAcceleratedEffectStackUpdateForTarget(const Styleable& target)
{
    if (!m_acceleratedEffectStackUpdater)
        lazyInitialize(m_acceleratedEffectStackUpdater, makeUnique<AcceleratedEffectStackUpdater>());
    m_acceleratedEffectStackUpdater->scheduleUpdateForTarget(target);

    scheduleAnimationResolution();
}
#endif

Vector<GraphicsLayer::AcceleratedAnimationForTesting> AnimationTimelinesController::acceleratedAnimationsForElement(const Element& element) const
{
    CheckedPtr renderer = element.renderer();
    if (renderer && renderer->isComposited()) {
        CheckedPtr compositedRenderer = downcast<RenderBoxModelObject>(renderer);
        if (RefPtr graphicsLayer = compositedRenderer->layer()->backing()->graphicsLayer())
            return graphicsLayer->acceleratedAnimationsForTesting();
    }
    return { };
}

} // namespace WebCore

