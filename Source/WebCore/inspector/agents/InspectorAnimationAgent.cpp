/*
 * Copyright (C) 2016 Apple Inc. All rights reserved.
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
 * THIS SOFTWARE IS PROVIDED BY APPLE INC. AND ITS CONTRIBUTORS ``AS IS''
 * AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO,
 * THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR
 * PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL APPLE INC. OR ITS CONTRIBUTORS
 * BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR
 * CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF
 * SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
 * INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN
 * CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE)
 * ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF
 * THE POSSIBILITY OF SUCH DAMAGE.
 */

#include "config.h"
#include "InspectorAnimationAgent.h"

#include "AnimationEffect.h"
#include "AnimationEffectPhase.h"
#include "BlendingKeyframes.h"
#include "CSSAnimation.h"
#include "CSSPropertyNames.h"
#include "CSSSerializationContext.h"
#include "CSSTransition.h"
#include "CSSValue.h"
#include "CSSValuePool.h"
#include "ContextDestructionObserverInlines.h"
#include "Document.h"
#include "Element.h"
#include "Event.h"
#include "FillMode.h"
#include "FrameDestructionObserverInlines.h"
#include "GCAllocation.h"
#include "GCFinalization.h"
#include "InspectorCSSAgent.h"
#include "InspectorObjectIdentifier.h"
#include "InstrumentingAgents.h"
#include "JSDOMWrapperCache.h"
#include "JSExecState.h"
#include "JSWebAnimation.h"
#include "KeyframeEffect.h"
#include "LocalFrame.h"
#include "MutableStyleProperties.h"
#include "NodeInlines.h"
#include "PlaybackDirection.h"
#include "RenderElement.h"
#include "StyleExtractor.h"
#include "StyleOriginatedAnimation.h"
#include "Styleable.h"
#include "TimingFunction.h"
#include "WebAnimation.h"
#include "WebAnimationTypes.h"
#include "WebAnimationUtilities.h"
#include <JavaScriptCore/InjectedScriptManager.h>
#include <JavaScriptCore/InspectorEnvironment.h>
#include <JavaScriptCore/ScriptCallStackFactory.h>
#include <ranges>
#include <wtf/Borrow.h>
#include <wtf/HashMap.h>
#include <wtf/Seconds.h>
#include <wtf/Stopwatch.h>
#include <wtf/TZoneMallocInlines.h>
#include <wtf/Vector.h>
#include <wtf/text/MakeString.h>
#include <wtf/text/StringBuilder.h>
#include <wtf/text/WTFString.h>

namespace WebCore {

using namespace Inspector;

WTF_MAKE_TZONE_ALLOCATED_IMPL(InspectorAnimationAgent);

NODELETE static std::optional<double> protocolValueForSeconds(const Seconds& seconds)
{
    if (seconds == Seconds::infinity() || seconds == Seconds::nan())
        return std::nullopt;
    return seconds.milliseconds();
}

NODELETE static std::optional<Inspector::Protocol::Animation::PlaybackDirection> protocolValueForPlaybackDirection(PlaybackDirection playbackDirection)
{
    switch (playbackDirection) {
    case PlaybackDirection::Normal:
        return Inspector::Protocol::Animation::PlaybackDirection::Normal;
    case PlaybackDirection::Reverse:
        return Inspector::Protocol::Animation::PlaybackDirection::Reverse;
    case PlaybackDirection::Alternate:
        return Inspector::Protocol::Animation::PlaybackDirection::Alternate;
    case PlaybackDirection::AlternateReverse:
        return Inspector::Protocol::Animation::PlaybackDirection::AlternateReverse;
    }

    ASSERT_NOT_REACHED();
    return std::nullopt;
}

NODELETE static std::optional<Inspector::Protocol::Animation::FillMode> protocolValueForFillMode(FillMode fillMode)
{
    switch (fillMode) {
    case FillMode::None:
        return Inspector::Protocol::Animation::FillMode::None;
    case FillMode::Forwards:
        return Inspector::Protocol::Animation::FillMode::Forwards;
    case FillMode::Backwards:
        return Inspector::Protocol::Animation::FillMode::Backwards;
    case FillMode::Both:
        return Inspector::Protocol::Animation::FillMode::Both;
    case FillMode::Auto:
        return Inspector::Protocol::Animation::FillMode::Auto;
    }

    ASSERT_NOT_REACHED();
    return std::nullopt;
}

static Ref<JSON::ArrayOf<Inspector::Protocol::Animation::Keyframe>> buildObjectForKeyframes(KeyframeEffect& keyframeEffect)
{
    auto keyframesPayload = JSON::ArrayOf<Inspector::Protocol::Animation::Keyframe>::create();

    const auto& blendingKeyframes = keyframeEffect.blendingKeyframes();
    const auto& parsedKeyframes = keyframeEffect.parsedKeyframes();

    if (auto* styleOriginatedAnimation = dynamicDowncast<StyleOriginatedAnimation>(keyframeEffect.animation())) {
        auto* target = keyframeEffect.target();
        CheckedPtr renderer = keyframeEffect.renderer();

        // Synthesize CSS style declarations for each keyframe so the frontend can display them.

        auto pseudoElementIdentifier = target->pseudoElementIdentifier();
        Style::Extractor computedStyleExtractor(target, false, pseudoElementIdentifier);

        for (size_t i = 0; i < blendingKeyframes.size(); ++i) {
            auto& blendingKeyframe = blendingKeyframes[i];

            ASSERT(blendingKeyframe.style());
            CheckedRef style = *blendingKeyframe.style();

            auto keyframePayload = Inspector::Protocol::Animation::Keyframe::create()
                .setOffset(blendingKeyframe.offset())
                .release();

            RefPtr<const TimingFunction> timingFunction;
            if (i < parsedKeyframes.size())
                timingFunction = parsedKeyframes[i].timingFunction;
            if (!timingFunction)
                timingFunction = blendingKeyframe.timingFunction();
            if (!timingFunction)
                timingFunction = styleOriginatedAnimation->backingAnimationTimingFunction();
            if (timingFunction)
                keyframePayload->setEasing(timingFunction->cssText());

            StringBuilder stylePayloadBuilder;
            auto properties = copyToVector(blendingKeyframe.properties());
            std::ranges::sort(properties, codePointCompareLessThan, animatablePropertyAsString);
            size_t count = properties.size();
            for (auto property : properties) {
                --count;
                WTF::switchOn(property,
                    [&](CSSPropertyID cssPropertyId) {
                        stylePayloadBuilder.append(
                            nameString(cssPropertyId),
                            ": "_s,
                            computedStyleExtractor.propertyValueSerializationInStyle(style, cssPropertyId, CSS::defaultSerializationContext(), CSSValuePool::singleton(), renderer)
                        );
                    },
                    [&](const AtomString& customProperty) {
                        stylePayloadBuilder.append(
                            customProperty,
                            ": "_s,
                            computedStyleExtractor.customPropertyValueSerializationInStyle(style, customProperty, CSS::defaultSerializationContext())
                        );
                    }
                );
                stylePayloadBuilder.append(';');
                if (count > 0)
                    stylePayloadBuilder.append(' ');
            }
            if (!stylePayloadBuilder.isEmpty())
                keyframePayload->setStyle(stylePayloadBuilder.toString());

            keyframesPayload->addItem(WTF::move(keyframePayload));
        }
    } else {
        for (const auto& parsedKeyframe : borrow(parsedKeyframes)) {
            auto keyframePayload = Inspector::Protocol::Animation::Keyframe::create()
                .setOffset(parsedKeyframe.computedOffset)
                .release();

            if (!parsedKeyframe.easing.isEmpty())
                keyframePayload->setEasing(parsedKeyframe.easing);
            else if (const auto& timingFunction = parsedKeyframe.timingFunction)
                keyframePayload->setEasing(protect(timingFunction)->cssText());

            if (!parsedKeyframe.style->isEmpty())
                keyframePayload->setStyle(protect(parsedKeyframe.style)->asText(CSS::defaultSerializationContext()));

            keyframesPayload->addItem(WTF::move(keyframePayload));
        }
    }

    return keyframesPayload;
}

static Ref<Inspector::Protocol::Animation::Effect> buildObjectForEffect(AnimationEffect& effect)
{
    auto effectPayload = Inspector::Protocol::Animation::Effect::create()
        .release();

    // FIXME: convert this to WebAnimationTime.
    if (auto delayTime = effect.delay().time()) {
        if (auto delay = protocolValueForSeconds(*delayTime))
            effectPayload->setStartDelay(*delay);
    }

    // FIXME: convert this to WebAnimationTime.
    if (auto endDelayTime = effect.endDelay().time()) {
        if (auto endDelay = protocolValueForSeconds(*endDelayTime))
            effectPayload->setEndDelay(*endDelay);
    }

    effectPayload->setIterationCount(effect.iterations() == std::numeric_limits<double>::infinity() ? -1 : effect.iterations());
    effectPayload->setIterationStart(effect.iterationStart());

    // FIXME: convert this to WebAnimationTime.
    if (auto durationTime = effect.iterationDuration().time()) {
        if (auto iterationDuration = protocolValueForSeconds(*durationTime))
            effectPayload->setIterationDuration(iterationDuration.value());
    }

    if (RefPtr timingFunction = effect.timingFunction())
        effectPayload->setTimingFunction(timingFunction->cssText());

    if (auto playbackDirection = protocolValueForPlaybackDirection(effect.direction()))
        effectPayload->setPlaybackDirection(playbackDirection.value());

    if (auto fillMode = protocolValueForFillMode(effect.fill()))
        effectPayload->setFillMode(fillMode.value());

    if (auto* keyframeEffect = dynamicDowncast<KeyframeEffect>(effect))
        effectPayload->setKeyframes(buildObjectForKeyframes(*keyframeEffect));

    return effectPayload;
}

InspectorAnimationAgent::InspectorAnimationAgent(WebAgentContext& context)
    : InspectorAgentBase("Animation"_s, context)
    , m_frontendDispatcher(makeUniqueRef<Inspector::AnimationFrontendDispatcher>(context.frontendRouter))
    , m_backendDispatcher(Inspector::AnimationBackendDispatcher::create(protect(context.backendDispatcher), this))
    , m_injectedScriptManager(context.injectedScriptManager)
    , m_animationBindingTimer(*this, &InspectorAnimationAgent::animationBindingTimerFired)
    , m_animationDestroyedTimer(*this, &InspectorAnimationAgent::animationDestroyedTimerFired)
{
}

InspectorAnimationAgent::~InspectorAnimationAgent() = default;

void InspectorAnimationAgent::didCreateFrontendAndBackend()
{
    Ref agents = m_instrumentingAgents.get();
    ASSERT(agents->persistentAnimationAgent() != this);
    agents->setPersistentAnimationAgent(this);
}

void InspectorAnimationAgent::willDestroyFrontendAndBackend(DisconnectReason)
{
    std::ignore = stopTracking();
    std::ignore = disable();

    Ref agents = m_instrumentingAgents.get();
    ASSERT(agents->persistentAnimationAgent() == this);
    agents->setPersistentAnimationAgent(nullptr);
}

Inspector::Protocol::ErrorStringOr<void> InspectorAnimationAgent::enable()
{
    ASSERT(!isInGCDestructor());
    Ref agents = m_instrumentingAgents.get();
    if (agents->enabledAnimationAgent() == this)
        return makeUnexpected("Animation domain already enabled"_s);

    agents->setEnabledAnimationAgent(this);

    for (auto& weakAnimation : WebAnimation::instances()) {
        auto* animation = weakAnimation.get();
        if (!animation)
            continue;
        if (matchesCurrentContext(protect(animation->scriptExecutionContext())))
            bindAnimation(*animation, nullptr);
    }

    return { };
}

Inspector::Protocol::ErrorStringOr<void> InspectorAnimationAgent::disable()
{
    ASSERT(!isInGCDestructor());
    Ref { m_instrumentingAgents.get() }->setEnabledAnimationAgent(nullptr);

    reset();

    return { };
}

Inspector::Protocol::ErrorStringOr<RefPtr<Inspector::Protocol::Animation::Effect>> InspectorAnimationAgent::requestEffect(const Inspector::Protocol::Animation::AnimationId& animationId)
{
    Inspector::Protocol::ErrorString errorString;

    auto* animation = assertAnimation(errorString, animationId);
    if (!animation)
        return makeUnexpected(errorString);

    m_animationsIgnoringEffectChanges.remove(*animation);

    auto* effect = animation->effect();
    if (!effect)
        return { nullptr };

    return { buildObjectForEffect(*effect) };
}

Inspector::Protocol::ErrorStringOr<Ref<Inspector::Protocol::DOM::Styleable>> InspectorAnimationAgent::requestEffectTarget(const Inspector::Protocol::Animation::AnimationId& animationId)
{
    Inspector::Protocol::ErrorString errorString;

    auto* animation = assertAnimation(errorString, animationId);
    if (!animation)
        return makeUnexpected(errorString);

    m_animationsIgnoringTargetChanges.remove(*animation);

    auto* keyframeEffect = animation->keyframeEffect();
    if (!keyframeEffect)
        return makeUnexpected("Animation for given animationId does not have an effect"_s);

    auto target = keyframeEffect->targetStyleable();
    if (!target)
        return makeUnexpected("Animation for given animationId does not have a target"_s);

    return pushStyleablePathToFrontend(*target);
}

Inspector::Protocol::ErrorStringOr<Ref<Inspector::Protocol::Runtime::RemoteObject>> InspectorAnimationAgent::resolveAnimation(const Inspector::Protocol::Animation::AnimationId& animationId, const String& objectGroup)
{
    Inspector::Protocol::ErrorString errorString;

    auto* animation = assertAnimation(errorString, animationId);
    if (!animation)
        return makeUnexpected(errorString);

    RefPtr scriptExecutionContext = animation->scriptExecutionContext();
    if (!scriptExecutionContext)
        return makeUnexpected("Animation is detached from context"_s);

    auto* state = scriptExecutionContext->globalObject();
    auto injectedScript = m_injectedScriptManager->injectedScriptFor(state);
    ASSERT(!injectedScript.hasNoValue());

    JSC::JSValue value;
    {
        JSC::JSLockHolder lock(state);

        auto* globalObject = deprecatedGlobalObjectForPrototype(state);
        value = toJS(state, globalObject, *animation);
    }

    if (!value) {
        ASSERT_NOT_REACHED();
        return makeUnexpected("Internal error: unknown Animation for given animationId"_s);
    }

    auto object = injectedScript.wrapObject(value, objectGroup.impl());
    if (!object)
        return makeUnexpected("Internal error: unable to cast Animation"_s);

    return object.releaseNonNull();
}

Inspector::Protocol::ErrorStringOr<void> InspectorAnimationAgent::startTracking()
{
    ASSERT(!isInGCDestructor());
    Ref agents = m_instrumentingAgents.get();
    if (agents->trackingAnimationAgent() == this)
        return { };

    agents->setTrackingAnimationAgent(this);

    ASSERT(m_trackedStyleOriginatedAnimationData.computeIsEmpty());

    m_frontendDispatcher->trackingStart(protect(protect(environment())->executionStopwatch())->elapsedTime().seconds());

    return { };
}

Inspector::Protocol::ErrorStringOr<void> InspectorAnimationAgent::stopTracking()
{
    ASSERT(!isInGCDestructor());
    Ref agents = m_instrumentingAgents.get();
    if (agents->trackingAnimationAgent() != this)
        return { };

    agents->setTrackingAnimationAgent(nullptr);

    m_trackedStyleOriginatedAnimationData.clear();

    m_frontendDispatcher->trackingComplete(protect(protect(environment())->executionStopwatch())->elapsedTime().seconds());

    return { };
}

NODELETE static bool isDelayed(const ComputedEffectTiming& computedTiming)
{
    if (!computedTiming.localTime)
        return false;
    return computedTiming.localTime.value() < (computedTiming.endTime - computedTiming.activeDuration);
}

static Inspector::Protocol::Animation::AnimationId generateTrackingAnimationId()
{
    return makeString("animation:"_s, generateInspectorObjectIdentifierString());
}

void InspectorAnimationAgent::willApplyKeyframeEffect(const Styleable& target, KeyframeEffect& keyframeEffect, const ComputedEffectTiming& computedTiming)
{
    ASSERT(!isInGCDestructor());
    auto* animation = keyframeEffect.animation();
    auto* styleOriginatedAnimation = dynamicDowncast<StyleOriginatedAnimation>(animation);
    if (!styleOriginatedAnimation)
        return;

    auto ensureResult = m_trackedStyleOriginatedAnimationData.ensure(styleOriginatedAnimation, [&] -> UniqueRef<TrackedStyleOriginatedAnimationData> {
        return makeUniqueRef<TrackedStyleOriginatedAnimationData>(TrackedStyleOriginatedAnimationData { generateTrackingAnimationId(), computedTiming });
    });
    if (ensureResult.isNewEntry) {
        runAfterDeath(*styleOriginatedAnimation, [weakThis = WeakPtr { *this }] {
            if (CheckedPtr agent = weakThis)
                agent->trackedStyleOriginatedAnimationDied();
        });
    }
    auto& trackingData = ensureResult.iterator->value.get();

    std::optional<Inspector::Protocol::Animation::AnimationState> animationAnimationState;

    if ((ensureResult.isNewEntry || !isDelayed(trackingData.lastComputedTiming)) && isDelayed(computedTiming))
        animationAnimationState = Inspector::Protocol::Animation::AnimationState::Delayed;
    else if (ensureResult.isNewEntry || trackingData.lastComputedTiming.phase != computedTiming.phase) {
        switch (computedTiming.phase) {
        case AnimationEffectPhase::Before:
            animationAnimationState = Inspector::Protocol::Animation::AnimationState::Ready;
            break;

        case AnimationEffectPhase::Active:
            animationAnimationState = Inspector::Protocol::Animation::AnimationState::Active;
            break;

        case AnimationEffectPhase::After:
            animationAnimationState = Inspector::Protocol::Animation::AnimationState::Done;
            break;

        case AnimationEffectPhase::Idle:
            animationAnimationState = Inspector::Protocol::Animation::AnimationState::Canceled;
            break;
        }
    } else if (computedTiming.phase == AnimationEffectPhase::Active && trackingData.lastComputedTiming.currentIteration != computedTiming.currentIteration) {
        // Iterations are represented by sequential "active" state events.
        animationAnimationState = Inspector::Protocol::Animation::AnimationState::Active;
    }

    trackingData.lastComputedTiming = computedTiming;

    if (!animationAnimationState)
        return;

    auto event = Inspector::Protocol::Animation::TrackingUpdate::create()
        .setTrackingAnimationId(trackingData.trackingAnimationId)
        .setAnimationState(animationAnimationState.value())
        .release();

    if (ensureResult.isNewEntry)
        setTrackingUpdateDetails(event.get(), target, *styleOriginatedAnimation);

    m_frontendDispatcher->trackingUpdate(protect(protect(environment())->executionStopwatch())->elapsedTime().seconds(), WTF::move(event));
}

void InspectorAnimationAgent::didChangeStyleOriginatedAnimationPhase(StyleOriginatedAnimation& animation, AnimationEffectPhase previousPhase, AnimationEffectPhase phase)
{
    ASSERT(!isInGCDestructor());
    if (phase == AnimationEffectPhase::Idle) {
        if (m_trackedStyleOriginatedAnimationData.contains(&animation)) {
            stopTrackingStyleOriginatedAnimation(animation);
            return;
        }

        // The animation was canceled before willApplyKeyframeEffect() created its record.
        if (previousPhase != AnimationEffectPhase::Before && previousPhase != AnimationEffectPhase::Active)
            return;

        auto target = animation.owningElement();
        if (!target)
            return;

        auto event = Inspector::Protocol::Animation::TrackingUpdate::create()
            .setTrackingAnimationId(generateTrackingAnimationId())
            .setAnimationState(Inspector::Protocol::Animation::AnimationState::Canceled)
            .release();
        setTrackingUpdateDetails(event.get(), *target, animation);
        m_frontendDispatcher->trackingUpdate(protect(protect(environment())->executionStopwatch())->elapsedTime().seconds(), WTF::move(event));
        return;
    }

    // willApplyKeyframeEffect() reports the other phases. An animation that ended without a fill is not applied.
    if (phase != AnimationEffectPhase::After)
        return;

    auto iterator = m_trackedStyleOriginatedAnimationData.find(&animation);
    if (iterator == m_trackedStyleOriginatedAnimationData.end())
        return;

    auto& trackingData = iterator->value.get();
    if (std::exchange(trackingData.lastComputedTiming.phase, AnimationEffectPhase::After) == AnimationEffectPhase::After)
        return;

    auto event = Inspector::Protocol::Animation::TrackingUpdate::create()
        .setTrackingAnimationId(trackingData.trackingAnimationId)
        .setAnimationState(Inspector::Protocol::Animation::AnimationState::Done)
        .release();
    m_frontendDispatcher->trackingUpdate(protect(protect(environment())->executionStopwatch())->elapsedTime().seconds(), WTF::move(event));
}

void InspectorAnimationAgent::didChangeWebAnimationName(WebAnimation& animation)
{
    ASSERT(!isInGCDestructor());
    // The `animationId` may be empty if Animation is tracking but not enabled.
    auto animationId = findAnimationId(animation);
    if (animationId.isEmpty())
        return;

    m_frontendDispatcher->nameChanged(animationId, animation.id());
}

void InspectorAnimationAgent::didSetWebAnimationEffect(WebAnimation& animation)
{
    ASSERT(!isInGCDestructor());
    if (auto* styleOriginatedAnimation = dynamicDowncast<StyleOriginatedAnimation>(animation))
        stopTrackingStyleOriginatedAnimation(*styleOriginatedAnimation);

    didChangeWebAnimationEffectTiming(animation);
    didChangeWebAnimationEffectTarget(animation);
}

void InspectorAnimationAgent::didChangeWebAnimationEffectTiming(WebAnimation& animation)
{
    ASSERT(!isInGCDestructor());
    if (m_animationsIgnoringEffectChanges.contains(animation))
        return;

    // The `animationId` may be empty if Animation is tracking but not enabled.
    auto animationId = findAnimationId(animation);
    if (animationId.isEmpty())
        return;

    m_animationsIgnoringEffectChanges.add(animation);

    m_frontendDispatcher->effectChanged(animationId);
}

void InspectorAnimationAgent::didChangeWebAnimationEffectTarget(WebAnimation& animation)
{
    ASSERT(!isInGCDestructor());
    if (m_animationsIgnoringTargetChanges.contains(animation))
        return;

    // The `animationId` may be empty if Animation is tracking but not enabled.
    auto animationId = findAnimationId(animation);
    if (animationId.isEmpty())
        return;

    m_animationsIgnoringTargetChanges.add(animation);

    m_frontendDispatcher->targetChanged(animationId);
}

void InspectorAnimationAgent::didCreateWebAnimation(WebAnimation& animation)
{
    ASSERT(!isInGCDestructor());
    if (!findAnimationId(animation).isEmpty()) {
        ASSERT_NOT_REACHED();
        return;
    }

    // It is not safe in all cases to resolve animation properties while still resolving styles, so binding animations
    // must be defered to prevent reentrancy into `WebCore::Document::updateStyleIfNeeded`.
    m_animationsPendingBinding.set(animation, Inspector::createScriptCallStack(JSExecState::currentState())->buildInspectorObject());
    if (!m_animationBindingTimer.isActive())
        m_animationBindingTimer.startOneShot(0_s);
}

void InspectorAnimationAgent::animationBindingTimerFired()
{
    ASSERT(!isInGCDestructor());
    for (auto&& [weakAnimation, backtrace] : std::exchange(m_animationsPendingBinding, { })) {
        if (auto* animation = weakAnimation.get())
            bindAnimation(*animation, WTF::move(backtrace));
    }
}

void InspectorAnimationAgent::willDestroyWebAnimation(WebAnimation& animation)
{
    ASSERT(!isInGCDestructor());
    if (auto* styleOriginatedAnimation = dynamicDowncast<StyleOriginatedAnimation>(animation))
        stopTrackingStyleOriginatedAnimation(*styleOriginatedAnimation);

    // The `animationId` may be empty if Animation is tracking but not enabled.
    auto animationId = findAnimationId(animation);
    if (!animationId.isEmpty())
        unbindAnimation(animationId);
}

void InspectorAnimationAgent::frameNavigated(LocalFrame& frame)
{
    ASSERT(!isInGCDestructor());
    if (frame.isMainFrame()) {
        reset();
        return;
    }

    Vector<String> animationIdsToRemove;
    for (auto& [animationId, weakAnimation] : m_animationIdMap) {
        auto* animation = weakAnimation.get();
        if (!animation) {
            // FIXME <https://webkit.org/b/303593>: Animation should not be destroyed before notifying this agent to unbind it.
            continue;
        }
        if (auto* document = dynamicDowncast<Document>(animation->scriptExecutionContext()); document && document->frame() == &frame)
            animationIdsToRemove.append(animationId);
    }
    for (const auto& animationId : borrow(animationIdsToRemove))
        unbindAnimation(animationId);
}

String InspectorAnimationAgent::findAnimationId(WebAnimation& animation)
{
    for (auto& [animationId, existingAnimation] : m_animationIdMap) {
        if (!existingAnimation) {
            // FIXME <https://webkit.org/b/303593>: Animation should not be destroyed before notifying this agent to unbind it.
            continue;
        }
        if (existingAnimation.get() == &animation)
            return animationId;
    }
    return nullString();
}

WebAnimation* InspectorAnimationAgent::assertAnimation(Inspector::Protocol::ErrorString& errorString, const String& animationId)
{
    auto* animation = m_animationIdMap.get(animationId);
    if (!animation)
        errorString = "Missing animation for given animationId"_s;
    return animation;
}

void InspectorAnimationAgent::bindAnimation(WebAnimation& animation, RefPtr<Inspector::Protocol::Console::StackTrace> backtrace)
{
    ASSERT(!isInGCDestructor());
    auto animationId = makeString("animation:"_s, generateInspectorObjectIdentifierString());
    m_animationIdMap.set(animationId, &animation);
    runAfterDeath(animation, [weakThis = WeakPtr { *this }, animationId] {
        if (CheckedPtr agent = weakThis)
            agent->boundAnimationDied(animationId);
    });

    auto animationPayload = Inspector::Protocol::Animation::Animation::create()
        .setAnimationId(animationId)
        .release();

    auto name = animation.id();
    if (!name.isEmpty())
        animationPayload->setName(name);

    if (auto* cssAnimation = dynamicDowncast<CSSAnimation>(animation))
        animationPayload->setCssAnimationName(cssAnimation->animationName());
    else if (auto* cssTransition = dynamicDowncast<CSSTransition>(animation))
        animationPayload->setCssTransitionProperty(cssTransition->transitionProperty());

    if (backtrace)
        animationPayload->setStackTrace(backtrace.releaseNonNull());

    m_animationsIgnoringEffectChanges.add(animation);
    m_animationsIgnoringTargetChanges.add(animation);

    m_frontendDispatcher->animationCreated(WTF::move(animationPayload));
}

void InspectorAnimationAgent::unbindAnimation(const String& animationId)
{
    ASSERT(!isInGCDestructor());
    m_animationIdMap.remove(animationId);

    m_removedAnimationIds.append(animationId);

    if (!m_animationDestroyedTimer.isActive())
        m_animationDestroyedTimer.startOneShot(0_s);
}

void InspectorAnimationAgent::boundAnimationDied(const Inspector::Protocol::Animation::AnimationId& animationId)
{
    ASSERT(!isInGCDestructor());
    if (m_animationIdMap.contains(animationId))
        unbindAnimation(animationId);
}

void InspectorAnimationAgent::trackedStyleOriginatedAnimationDied()
{
    ASSERT(!isInGCDestructor());
    m_trackedStyleOriginatedAnimationData.removeNullReferences();
}

void InspectorAnimationAgent::animationDestroyedTimerFired()
{
    ASSERT(!isInGCDestructor());
    if (!m_removedAnimationIds.size())
        return;

    for (auto& identifier : borrow(m_removedAnimationIds))
        m_frontendDispatcher->animationDestroyed(identifier);

    m_removedAnimationIds.clear();
}

void InspectorAnimationAgent::reset()
{
    ASSERT(!isInGCDestructor());
    m_animationIdMap.clear();

    m_animationsPendingBinding.clear();
    if (m_animationBindingTimer.isActive())
        m_animationBindingTimer.stop();

    m_removedAnimationIds.clear();
    if (m_animationDestroyedTimer.isActive())
        m_animationDestroyedTimer.stop();
}

void InspectorAnimationAgent::stopTrackingStyleOriginatedAnimation(StyleOriginatedAnimation& animation)
{
    ASSERT(!isInGCDestructor());
    auto data = m_trackedStyleOriginatedAnimationData.take(&animation);
    if (!data)
        return;

    if (data->lastComputedTiming.phase != AnimationEffectPhase::After && data->lastComputedTiming.phase != AnimationEffectPhase::Idle) {
        auto event = Inspector::Protocol::Animation::TrackingUpdate::create()
            .setTrackingAnimationId(data->trackingAnimationId)
            .setAnimationState(Inspector::Protocol::Animation::AnimationState::Canceled)
            .release();
        m_frontendDispatcher->trackingUpdate(protect(protect(environment())->executionStopwatch())->elapsedTime().seconds(), WTF::move(event));
    }
}

void InspectorAnimationAgent::setTrackingUpdateDetails(Inspector::Protocol::Animation::TrackingUpdate& event, const Styleable& target, StyleOriginatedAnimation& animation)
{
    if (auto nodeId = pushStyleableElementToFrontend(target))
        event.setNodeId(nodeId);

    if (auto* cssAnimation = dynamicDowncast<CSSAnimation>(animation))
        event.setAnimationName(cssAnimation->animationName());
    else if (auto* cssTransition = dynamicDowncast<CSSTransition>(animation))
        event.setTransitionProperty(cssTransition->transitionProperty());
    else
        ASSERT_NOT_REACHED();
}

} // namespace WebCore
