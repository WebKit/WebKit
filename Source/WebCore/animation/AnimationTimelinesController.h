/*
 * Copyright (C) 2020 Apple Inc. All rights reserved.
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

#include <WebCore/ActiveDOMObject.h>
#include <WebCore/FrameRateAligner.h>
#include <WebCore/GCOwnedRef.h>
#include <WebCore/GCPersistent.h>
#include <WebCore/GCWeak.h>
#include <WebCore/GraphicsLayer.h>
#include <WebCore/Timer.h>
#include <WebCore/WebAnimationTypes.h>
#include <wtf/CancellableTask.h>
#include <wtf/CheckedRef.h>
#include <wtf/HashSet.h>
#include <wtf/Markable.h>
#include <wtf/ReducedResolutionSeconds.h>
#include <wtf/Seconds.h>
#include <wtf/WeakHashSet.h>

namespace WebCore {

class AnimationEventBase;
class AnimationTimeline;
class Document;
class ScrollTimeline;
class WeakPtrImplWithEventTargetData;
class WebAnimation;

struct Styleable;

#if ENABLE(THREADED_ANIMATIONS)
class AcceleratedEffectStackUpdater;
#endif

struct PendingAnimationEvent {
    GCPersistent<AnimationEventBase> event;
    RefPtr<ActiveDOMObject::PendingActivity<WebAnimation>> animationPendingActivity;
};

DECLARE_ALLOCATOR_WITH_HEAP_IDENTIFIER(AnimationTimelinesController);
class AnimationTimelinesController final : public CanMakeCheckedPtr<AnimationTimelinesController> {
    WTF_DEPRECATED_MAKE_FAST_ALLOCATED_WITH_HEAP_IDENTIFIER(AnimationTimelinesController, AnimationTimelinesController);
    WTF_OVERRIDE_DELETE_FOR_CHECKED_PTR(AnimationTimelinesController);
public:
    explicit AnimationTimelinesController(Document&);
    ~AnimationTimelinesController();

    void addTimeline(AnimationTimeline&);
    void removeTimeline(AnimationTimeline&);
    void detachFromDocument();
    void updateAnimationsAndSendEvents(ReducedResolutionSeconds);
    void updateStaleScrollTimelines();
    bool hasProgressBasedScrollDrivenAnimation() const;
    void addPendingAnimation(WebAnimation&);

    std::optional<ReducedResolutionSeconds> currentTime(UseCachedCurrentTime = UseCachedCurrentTime::Yes);
    std::optional<FramesPerSecond> maximumAnimationFrameRate() const { return m_frameRateAligner.maximumFrameRate(); }
    std::optional<Seconds> timeUntilNextTickForAnimationsWithFrameRate(FramesPerSecond) const;

    WEBCORE_EXPORT void suspendAnimations();
    WEBCORE_EXPORT void resumeAnimations();
    bool animationsAreSuspended() const { return m_isSuspended; }

    void scheduleAnimationResolution();
    void styleOriginatedAnimationsWereCreated();
    void scheduleUpdateForTriggeredAnimation();
    void animationAcceleratedRunningStateDidChange(WebAnimation&);
    void documentTimelineDidBecomeEmpty();

    void enqueueAnimationEvent(AnimationEventBase&);
    bool hasPendingAnimationEventForAnimation(const WebAnimation&) const;

    WEBCORE_EXPORT Seconds animationInterval() const;
    unsigned numberOfAnimationTimelineInvalidationsForTesting() const { return m_numberOfAnimationTimelineInvalidationsForTesting; }

#if ENABLE(THREADED_ANIMATIONS)
    AcceleratedEffectStackUpdater* existingAcceleratedEffectStackUpdater() const LIFETIME_BOUND { return m_acceleratedEffectStackUpdater.get(); }
    void scheduleAcceleratedEffectStackUpdateForTarget(const Styleable&);
    void runPostRenderingUpdateTasks();
#endif

    WEBCORE_EXPORT Vector<GraphicsLayer::AcceleratedAnimationForTesting> acceleratedAnimationsForElement(const Element&) const;

private:

    ReducedResolutionSeconds liveCurrentTime() const;
    void cacheCurrentTime(ReducedResolutionSeconds);
    NODELETE void clearCachedCurrentTime();
    void processPendingAnimations();
    bool isPendingTimelineAttachment(const WebAnimation&) const;

    bool shouldRunUpdateAnimationsAndSendEventsIgnoringSuspensionState() const;
    bool hasRelevantAnimationsInDocumentTimelines() const;
    void scheduleNextTick();
    void applyPendingAcceleratedAnimations();

    Document& document() const { return m_document; }

#if ENABLE(THREADED_ANIMATIONS)
    const std::unique_ptr<AcceleratedEffectStackUpdater> m_acceleratedEffectStackUpdater;
#endif

    Timer m_cachedCurrentTimeClearanceTimer;
    Timer m_tickScheduleTimer;
    HashSet<GCPersistent<WebAnimation>> m_acceleratedAnimationsPendingRunningStateChange;
    Vector<PendingAnimationEvent> m_pendingAnimationEvents;
    Vector<Ref<ScrollTimeline>> m_updatedScrollTimelines;
    WeakHashSet<AnimationTimeline> m_timelines;
    GCWeakHashSet<WebAnimation, WeakPtrImplWithEventTargetData> m_pendingAnimations;
    TaskCancellationGroup m_pendingAnimationsProcessingTaskCancellationGroup;
    SUPPRESS_UNTRACED_GC_MEMBER GCOwnedRef<Document> m_document;
    FrameRateAligner m_frameRateAligner;
    Markable<ReducedResolutionSeconds> m_cachedCurrentTime;
    unsigned m_numberOfAnimationTimelineInvalidationsForTesting { 0 };
    bool m_isSuspended { false };
    bool m_isDetachedFromDocument { false };
    bool m_animationResolutionScheduled { false };
    bool m_shouldScheduleAnimationResolutionForNewPendingEvents { true };
    bool m_hasPendingTriggeredAnimations { false };
};

} // namespace WebCore
