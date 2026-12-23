/*
 * Copyright (C) 2017-2018 Apple Inc. All rights reserved.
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
#include <WebCore/AnimationFrameRate.h>
#include <WebCore/AnimationFrameRatePreset.h>
#include <WebCore/AnimationTimeline.h>
#include <WebCore/AnimationTriggerAction.h>
#include <WebCore/CSSNumericValue.h>
#include <WebCore/CSSOMKeywordValue.h>
#include <WebCore/EventTarget.h>
#include <WebCore/EventTargetInterfaces.h>
#include <WebCore/ExceptionOr.h>
#include <WebCore/GCAllocation.h>
#include <WebCore/GCMember.h>
#include <WebCore/GCObject.h>
#include <WebCore/GCWeak.h>
#include <WebCore/IDLTypes.h>
#include <WebCore/ResolvableTimelineRange.h>
#include <WebCore/Styleable.h>
#include <WebCore/TimelineRangeValue.h>
#include <WebCore/WebAnimationTypes.h>
#include <wtf/Forward.h>
#include <wtf/Markable.h>
#include <wtf/Seconds.h>
#include <wtf/UniqueRef.h>
#include <wtf/WeakHashSet.h>
#include <wtf/WeakPtr.h>

namespace WebCore {

class AnimationEffect;
class AnimationEventBase;
class AnimationTrigger;
enum class AnimationTriggerTransition : bool;
class Document;
class KeyframeEffect;

template<typename IDLType> class DOMPromiseProxyWithResolveCallback;

namespace Style {
class ComputedStyle;
struct ResolutionContext;
}

class WebAnimation : public EventTarget, public GCObject, public ActiveDOMObject {
    WEBCORE_MAKE_GC_ALLOCATED(WebAnimation);
public:
    using GCRootType = WebAnimation;
    using GCPrimaryWeakPtrBase = EventTarget;
    using GCWeakPtrBases = GCWeakPtrBaseList<ContextDestructionObserver>;

    static WebAnimation& create(Document&, AnimationEffect*);
    static WebAnimation& create(Document&, AnimationEffect*, AnimationTimeline*);
    ~WebAnimation();

    // ContextDestructionObserver.
    void ref() const final { }
    void deref() const final { }
    JSC::JSCell* gcCellForActiveDOMObject() const final { return std::bit_cast<JSC::JSCell*>(std::bit_cast<uintptr_t>(static_cast<const EventTarget*>(this)) - 16); }
    USING_CAN_MAKE_WEAKPTR(EventTarget);

    NODELETE WEBCORE_EXPORT static GCWeakHashSet<WebAnimation, WeakPtrImplWithEventTargetData>& instances();

    template<typename Visitor> void visitGCMembers(Visitor&) const;

    virtual bool isStyleOriginatedAnimation() const { return false; }
    virtual bool isCSSAnimation() const { return false; }
    virtual bool isCSSTransition() const { return false; }

    bool isSkippedContentAnimation() const;

    const String& id() const LIFETIME_BOUND { return m_id; }
    void setId(String&&);

    AnimationEffect* bindingsEffect() const { return effect(); }
    virtual void setBindingsEffect(AnimationEffect*);
    WEBCORE_EXPORT AnimationEffect* effect() const LIFETIME_BOUND;
    void setEffect(AnimationEffect*);
    NODELETE KeyframeEffect* keyframeEffect() const;

    virtual AnimationTimeline* bindingsTimeline() const;
    virtual void setBindingsTimeline(RefPtr<AnimationTimeline>&&);
    AnimationTimeline* timeline() const LIFETIME_BOUND { return m_timeline.get(); }
    virtual void setTimeline(RefPtr<AnimationTimeline>&&);

    std::optional<WebAnimationTime> currentTime(UseCachedCurrentTime = UseCachedCurrentTime::Yes) const;
    ExceptionOr<void> setCurrentTime(std::optional<WebAnimationTime>);

    double playbackRate() const { return m_playbackRate + 0; }
    void setPlaybackRate(double);

    enum class PlayState : uint8_t { Idle, Running, Paused, Finished };
    PlayState playState() const;

    enum class ReplaceState : uint8_t { Active, Removed, Persisted };
    ReplaceState replaceState() const { return m_replaceState; }
    void setReplaceState(ReplaceState);

    bool pending() const { return hasPendingPauseTask() || hasPendingPlayTask(); }

    using ReadyPromise = DOMPromiseProxyWithResolveCallback<IDLGCInterface<WebAnimation>>;
    ReadyPromise& ready() LIFETIME_BOUND { return m_readyPromise.get(); }

    using FinishedPromise = DOMPromiseProxyWithResolveCallback<IDLGCInterface<WebAnimation>>;
    FinishedPromise& finished() LIFETIME_BOUND { return m_finishedPromise.get(); }

    enum class Silently : bool { No, Yes };
    virtual void cancel(Silently = Silently::No);
    ExceptionOr<void> finish();
    ExceptionOr<void> play();
    void updatePlaybackRate(double);
    ExceptionOr<void> pause();
    virtual ExceptionOr<void> bindingsReverse();
    ExceptionOr<void> reverse();
    void persist();
    ExceptionOr<void> commitStyles();

    virtual std::optional<WebAnimationTime> bindingsStartTime() const { return startTime(); }
    virtual ExceptionOr<void> setBindingsStartTime(const std::optional<WebAnimationTime>&);
    std::optional<WebAnimationTime> startTime() const { return m_startTime; }
    void setStartTime(std::optional<WebAnimationTime>);
    virtual std::optional<WebAnimationTime> bindingsCurrentTime() const { return currentTime(); };
    virtual ExceptionOr<void> setBindingsCurrentTime(const std::optional<WebAnimationTime>&);
    std::optional<double> overallProgress() const;
    virtual PlayState bindingsPlayState() const { return playState(); }
    virtual ReplaceState bindingsReplaceState() const { return replaceState(); }
    virtual bool bindingsPending() const { return pending(); }
    virtual ReadyPromise& bindingsReady() LIFETIME_BOUND { return ready(); }
    virtual FinishedPromise& bindingsFinished() LIFETIME_BOUND { return finished(); }
    virtual ExceptionOr<void> bindingsPlay() { return play(); }
    virtual ExceptionOr<void> bindingsPause() { return pause(); }
    std::optional<WebAnimationTime> holdTime() const { return m_holdTime; }

    void setPendingStartTime(WebAnimationTime);

    virtual Variant<FramesPerSecond, AnimationFrameRatePreset> bindingsFrameRate() const { return m_bindingsFrameRate; }
    virtual void setBindingsFrameRate(Variant<FramesPerSecond, AnimationFrameRatePreset>&&);
    std::optional<FramesPerSecond> frameRate() const { return m_effectiveFrameRate; }

    TimelineRangeValue bindingsRangeStart() const { return m_timelineRange.start.toTimelineRangeValue(m_timelineRange.startZoom); }
    TimelineRangeValue bindingsRangeEnd() const { return m_timelineRange.end.toTimelineRangeValue(m_timelineRange.endZoom); }
    virtual ExceptionOr<void> setBindingsRangeStart(Document&, TimelineRangeValue&&);
    virtual ExceptionOr<void> setBindingsRangeEnd(Document&, TimelineRangeValue&&);
    void setRangeStart(Style::SingleAnimationRangeStart&&, Style::ZoomFactor);
    void setRangeEnd(Style::SingleAnimationRangeEnd&&, Style::ZoomFactor);
    const ResolvableTimelineRange& range() LIFETIME_BOUND { return m_timelineRange; }

    AnimationTrigger* trigger() const { return m_trigger.get(); }
    void setTrigger(RefPtr<AnimationTrigger>&&);
    virtual std::pair<AnimationTriggerAction, AnimationTriggerAction> triggerActions() const { return m_triggerActions; }
    void setTriggerActions(AnimationTriggerAction activateAction, AnimationTriggerAction deactivateAction) { m_triggerActions = { activateAction, deactivateAction }; }

    virtual bool isAwaitingTrigger() const { return m_trigger && !m_hasBeenTriggered; }
    bool hasBeenTriggered() const { return m_hasBeenTriggered; }
    bool isHeldAtStartByTrigger() const { return m_isHeldAtStartByTrigger; }
    bool isTriggerDisarmed() const { return m_isTriggerDisarmed; }
    void triggerDidTransition(AnimationTriggerTransition);

    bool needsTick() const;
    enum class ShouldDispatchProgressEvent : bool { No, Yes };
    virtual void tick(ShouldDispatchProgressEvent);
    WEBCORE_EXPORT Seconds timeToNextTick() const;
    OptionSet<AnimationImpact> resolve(Style::ComputedStyle& targetStyle, const Style::ResolutionContext&, EndpointInclusiveActiveInterval = EndpointInclusiveActiveInterval::No);
    void effectTargetDidChange(const std::optional<const Styleable>& previousTarget, const std::optional<const Styleable>& newTarget);
    void acceleratedStateDidChange();
    void willChangeRenderer();

    bool isRelevant() const { return m_isRelevant; }
    bool hasPendingFinishNotification() const { return m_finishNotificationStepsMicrotaskPending; }
    void updateRelevance();
    void effectTimingDidChange();
    NODELETE void suspendEffectInvalidation();
    NODELETE void unsuspendEffectInvalidation();
    bool isEffectInvalidationSuspended() const { return m_suspendCount; }
    void setSuspended(bool);
    bool isSuspended() const { return m_isSuspended; }
    bool isReplaceable() const;
    void remove();
    void enqueueAnimationPlaybackEvent(const AtomString&, std::optional<WebAnimationTime> currentTime, std::optional<WebAnimationTime> scheduledTime);

    uint64_t globalPosition() const { return m_globalPosition; }
    void setGlobalPosition(uint64_t globalPosition) { m_globalPosition = globalPosition; }

    virtual bool canHaveGlobalPosition() { return true; }

    NODELETE std::optional<Seconds> convertAnimationTimeToTimelineTime(Seconds) const;

    void progressBasedTimelineSourceDidChangeMetrics();

    // ContextDestructionObserver.
    ScriptExecutionContext* scriptExecutionContext() const final;

protected:
    explicit WebAnimation(Document&);

    void initialize();
    void enqueueAnimationEvent(AnimationEventBase&);
    virtual void animationDidFinish();
    NODELETE WebAnimationTime zeroTime() const;

    enum class AutoRewind : bool { No, Yes };
    ExceptionOr<void> play(AutoRewind);

    void holdAtStartForTrigger();

private:
    enum class DidSeek : bool { No, Yes };
    enum class SynchronouslyNotify : bool { No, Yes };
    enum class RespectHoldTime : bool { No, Yes };
    enum class TimeToRunPendingTask : uint8_t { NotScheduled, ASAP, WhenReady };

    void timingDidChange(DidSeek, SynchronouslyNotify, Silently = Silently::No);
    void updateFinishedState(DidSeek, SynchronouslyNotify);
    WebAnimationTime effectEndTime() const;
    NODELETE WebAnimation& readyPromiseResolve();
    NODELETE WebAnimation& finishedPromiseResolve();
    std::optional<WebAnimationTime> currentTime(RespectHoldTime, UseCachedCurrentTime = UseCachedCurrentTime::Yes) const;
    ExceptionOr<void> silentlySetCurrentTime(std::optional<WebAnimationTime>);
    void finishNotificationSteps();
    bool hasPendingPauseTask() const { return m_timeToRunPendingPauseTask != TimeToRunPendingTask::NotScheduled; }
    bool hasPendingPlayTask() const { return m_timeToRunPendingPlayTask != TimeToRunPendingTask::NotScheduled; }
    void runPendingPauseTask();
    void runPendingPlayTask();
    void resetPendingTasks();
    void setEffectInternal(AnimationEffect*, bool = false);
    void setTimelineInternal(RefPtr<AnimationTimeline>&&);
    bool computeRelevance();
    void invalidateEffect();
    NODELETE double effectivePlaybackRate() const;
    void applyPendingPlaybackRate();
    void setEffectiveFrameRate(std::optional<FramesPerSecond>);
    void autoAlignStartTime();
    void runTriggerAction(AnimationTriggerAction);
    void maybeMarkAsReady();
    NODELETE bool isTimeValid(const std::optional<WebAnimationTime>&) const;

    // ActiveDOMObject.
    void suspend(ReasonForSuspension) final;
    void resume() final;
    void stop() final;
    bool virtualHasPendingActivity() const final;

    // EventTarget
    enum EventTargetInterfaceType eventTargetInterface() const final { return EventTargetInterfaceType::WebAnimation; }
    void refEventTarget() final { }
    void derefEventTarget() final { }
    void gcAllocatedEventTargetDidCreateWeakPtrImpl() const final { GCObject::weakPtrFactoryDidCreateImpl(); }

    GCMember<AnimationEffect> m_effect;
    GCMember<AnimationTimeline> m_timeline;
    UniqueRef<ReadyPromise> m_readyPromise;
    UniqueRef<FinishedPromise> m_finishedPromise;
    std::optional<WebAnimationTime> m_previousCurrentTime;
    std::optional<WebAnimationTime> m_startTime;
    std::optional<WebAnimationTime> m_pendingStartTime;
    std::optional<WebAnimationTime> m_holdTime;
    Markable<double> m_pendingPlaybackRate;
    double m_playbackRate { 1 };
    Variant<FramesPerSecond, AnimationFrameRatePreset> m_bindingsFrameRate { AnimationFrameRatePreset::Auto };
    std::optional<FramesPerSecond> m_effectiveFrameRate;
    String m_id;

    int m_suspendCount { 0 };

    bool m_isSuspended { false };
    bool m_finishNotificationStepsMicrotaskPending { false };
    bool m_isRelevant { false };
    bool m_shouldSkipUpdatingFinishedStateWhenResolving { false };
    bool m_hasScheduledEventsDuringTick { false };
    bool m_autoAlignStartTime { false };
    bool m_hasBeenTriggered { false };
    bool m_isTriggerDisarmed { false };
    bool m_isHeldAtStartByTrigger { false };
    TimeToRunPendingTask m_timeToRunPendingPlayTask { TimeToRunPendingTask::NotScheduled };
    TimeToRunPendingTask m_timeToRunPendingPauseTask { TimeToRunPendingTask::NotScheduled };
    ReplaceState m_replaceState { ReplaceState::Active };
    uint64_t m_globalPosition { 0 };

    ResolvableTimelineRange m_timelineRange;
    RefPtr<AnimationTrigger> m_trigger;
    std::pair<AnimationTriggerAction, AnimationTriggerAction> m_triggerActions { AnimationTriggerAction::None, AnimationTriggerAction::None };
};

template<typename Visitor>
void WebAnimation::visitGCMembers(Visitor& visitor) const
{
    m_effect.visit(visitor, *this);
}

} // namespace WebCore

SPECIALIZE_TYPE_TRAITS_EVENTTARGET(WebAnimation)

#define SPECIALIZE_TYPE_TRAITS_WEB_ANIMATION(ToValueTypeName, predicate) \
SPECIALIZE_TYPE_TRAITS_BEGIN(WebCore::ToValueTypeName) \
static bool isType(const WebCore::WebAnimation& value) { return value.predicate; } \
SPECIALIZE_TYPE_TRAITS_END()
