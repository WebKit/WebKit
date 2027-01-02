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

    if (RefPtr styleOriginatedAnimation = dynamicDowncast<StyleOriginatedAnimation>(keyframeEffect.animation())) {
        RefPtr target = keyframeEffect.target();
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
                keyframePayload->setEasing(timingFunction->cssText().releaseImpl());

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
                keyframePayload->setStyle(stylePayloadBuilder.toString().impl());

            keyframesPayload->addItem(WTF::move(keyframePayload));
        }
    } else {
        for (const auto& parsedKeyframe : borrow(parsedKeyframes)) {
            auto keyframePayload = Inspector::Protocol::Animation::Keyframe::create()
                .setOffset(parsedKeyframe.computedOffset)
                .release();

            if (!parsedKeyframe.easing.isEmpty())
                keyframePayload->setEasing(parsedKeyframe.easing.impl());
            else if (const auto& timingFunction = parsedKeyframe.timingFunction)
                keyframePayload->setEasing(protect(timingFunction)->cssText().releaseImpl());

            if (!parsedKeyframe.style->isEmpty())
                keyframePayload->setStyle(protect(parsedKeyframe.style)->asText(CSS::defaultSerializationContext()).releaseImpl());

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
        effectPayload->setTimingFunction(timingFunction->cssText().releaseImpl());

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
    Ref agents = m_instrumentingAgents.get();
    if (agents->enabledAnimationAgent() == this)
        return makeUnexpected("Animation domain already enabled"_s);

    agents->setEnabledAnimationAgent(this);

    for (Ref animation : WebAnimation::instances()) {
        if (matchesCurrentContext(protect(animation->scriptExecutionContext())))
            bindAnimation(animation, nullptr);
    }

    return { };
}

Inspector::Protocol::ErrorStringOr<void> InspectorAnimationAgent::disable()
{
    Ref { m_instrumentingAgents.get() }->setEnabledAnimationAgent(nullptr);

    reset();

    return { };
}

Inspector::Protocol::ErrorStringOr<RefPtr<Inspector::Protocol::Animation::Effect>> InspectorAnimationAgent::requestEffect(StringImpl* animationId)
{
    Inspector::Protocol::ErrorString errorString;

    RefPtr animation = assertAnimation(errorString, animationId);
    if (!animation)
        return makeUnexpected(errorString);

    m_animationsIgnoringEffectChanges.remove(*animation);

    RefPtr effect = animation->effect();
    if (!effect)
        return { nullptr };

    return { buildObjectForEffect(*effect) };
}

Inspector::Protocol::ErrorStringOr<Ref<Inspector::Protocol::DOM::Styleable>> InspectorAnimationAgent::requestEffectTarget(StringImpl* animationId)
{
    Inspector::Protocol::ErrorString errorString;

    RefPtr animation = assertAnimation(errorString, animationId);
    if (!animation)
        return makeUnexpected(errorString);

    m_animationsIgnoringTargetChanges.remove(*animation);

    RefPtr keyframeEffect = animation->keyframeEffect();
    if (!keyframeEffect)
        return makeUnexpected("Animation for given animationId does not have an effect"_s);

    auto target = keyframeEffect->targetStyleable();
    if (!target)
        return makeUnexpected("Animation for given animationId does not have a target"_s);

    return pushStyleablePathToFrontend(*target);
}

Inspector::Protocol::ErrorStringOr<Ref<Inspector::Protocol::Runtime::RemoteObject>> InspectorAnimationAgent::resolveAnimation(StringImpl* animationId, StringImpl* objectGroup)
{
    Inspector::Protocol::ErrorString errorString;

    RefPtr animation = assertAnimation(errorString, animationId);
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

    auto object = injectedScript.wrapObject(value, objectGroup);
    if (!object)
        return makeUnexpected("Internal error: unable to cast Animation"_s);

    return object.releaseNonNull();
}

Inspector::Protocol::ErrorStringOr<void> InspectorAnimationAgent::startTracking()
{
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

static RefPtr<StringImpl> generateTrackingAnimationId()
{
    return makeStringImpl("animation:"_s, generateInspectorObjectIdentifierString());
}

void InspectorAnimationAgent::willApplyKeyframeEffect(const Styleable& target, KeyframeEffect& keyframeEffect, const ComputedEffectTiming& computedTiming)
{
    RefPtr animation = keyframeEffect.animation();
    RefPtr styleOriginatedAnimation = dynamicDowncast<StyleOriginatedAnimation>(animation.get());
    if (!styleOriginatedAnimation)
        return;

    auto ensureResult = m_trackedStyleOriginatedAnimationData.ensure(styleOriginatedAnimation.get(), [&] () -> UniqueRef<TrackedStyleOriginatedAnimationData> {
        return makeUniqueRef<TrackedStyleOriginatedAnimationData>(TrackedStyleOriginatedAnimationData { generateTrackingAnimationId(), computedTiming });
    });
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
        .setTrackingAnimationId(trackingData.trackingAnimationId.copyRef())
        .setAnimationState(animationAnimationState.value())
        .release();

    if (ensureResult.isNewEntry)
        setTrackingUpdateDetails(event.get(), target, *styleOriginatedAnimation);

    m_frontendDispatcher->trackingUpdate(protect(protect(environment())->executionStopwatch())->elapsedTime().seconds(), WTF::move(event));
}

void InspectorAnimationAgent::didChangeStyleOriginatedAnimationPhase(StyleOriginatedAnimation& animation, AnimationEffectPhase previousPhase, AnimationEffectPhase phase)
{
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
        .setTrackingAnimationId(trackingData.trackingAnimationId.copyRef())
        .setAnimationState(Inspector::Protocol::Animation::AnimationState::Done)
        .release();
    m_frontendDispatcher->trackingUpdate(protect(protect(environment())->executionStopwatch())->elapsedTime().seconds(), WTF::move(event));
}

void InspectorAnimationAgent::willDestroyStyleOriginatedAnimation(StyleOriginatedAnimation& animation)
{
    // This can run during GC, so send nothing. An animation that ended or was canceled has already reported it.
    m_trackedStyleOriginatedAnimationData.remove(&animation);
}

void InspectorAnimationAgent::didChangeWebAnimationName(WebAnimation& animation)
{
    // The `animationId` may be empty if Animation is tracking but not enabled.
    RefPtr animationId = findAnimationId(animation);
    if (isEmpty(animationId))
        return;

    m_frontendDispatcher->nameChanged(WTF::move(animationId), animation.id().impl());
}

void InspectorAnimationAgent::didSetWebAnimationEffect(WebAnimation& animation)
{
    if (auto* styleOriginatedAnimation = dynamicDowncast<StyleOriginatedAnimation>(animation))
        stopTrackingStyleOriginatedAnimation(*styleOriginatedAnimation);

    didChangeWebAnimationEffectTiming(animation);
    didChangeWebAnimationEffectTarget(animation);
}

void InspectorAnimationAgent::didChangeWebAnimationEffectTiming(WebAnimation& animation)
{
    if (m_animationsIgnoringEffectChanges.contains(animation))
        return;

    // The `animationId` may be empty if Animation is tracking but not enabled.
    RefPtr animationId = findAnimationId(animation);
    if (isEmpty(animationId))
        return;

    m_animationsIgnoringEffectChanges.add(animation);

    m_frontendDispatcher->effectChanged(WTF::move(animationId));
}

void InspectorAnimationAgent::didChangeWebAnimationEffectTarget(WebAnimation& animation)
{
    if (m_animationsIgnoringTargetChanges.contains(animation))
        return;

    // The `animationId` may be empty if Animation is tracking but not enabled.
    RefPtr animationId = findAnimationId(animation);
    if (isEmpty(animationId))
        return;

    m_animationsIgnoringTargetChanges.add(animation);

    m_frontendDispatcher->targetChanged(WTF::move(animationId));
}

void InspectorAnimationAgent::didCreateWebAnimation(WebAnimation& animation)
{
    if (!isEmpty(findAnimationId(animation))) {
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
    for (auto&& [animation, backtrace] : std::exchange(m_animationsPendingBinding, { }))
        bindAnimation(Ref { animation }, WTF::move(backtrace));
}

void InspectorAnimationAgent::willDestroyWebAnimation(WebAnimation& animation)
{
    if (auto* styleOriginatedAnimation = dynamicDowncast<StyleOriginatedAnimation>(animation))
        stopTrackingStyleOriginatedAnimation(*styleOriginatedAnimation);

    // The `animationId` may be empty if Animation is tracking but not enabled.
    RefPtr animationId = findAnimationId(animation);
    if (!isEmpty(animationId))
        unbindAnimation(animationId);
}

void InspectorAnimationAgent::frameNavigated(LocalFrame& frame)
{
    if (frame.isMainFrame()) {
        reset();
        return;
    }

    Vector<RefPtr<StringImpl>> animationIdsToRemove;
    for (auto& [animationId, weakAnimation] : m_animationIdMap) {
        RefPtr animation = weakAnimation.get();
        if (!animation) {
            // FIXME <https://webkit.org/b/303593>: Animation should not be destroyed before notifying this agent to unbind it.
            continue;
        }
        if (RefPtr document = dynamicDowncast<Document>(animation->scriptExecutionContext()); document && document->frame() == &frame)
            animationIdsToRemove.append(animationId);
    }
    for (const auto& animationId : borrow(animationIdsToRemove))
        unbindAnimation(animationId);
}

RefPtr<StringImpl> InspectorAnimationAgent::findAnimationId(WebAnimation& animation)
{
    for (auto& [animationId, existingAnimation] : m_animationIdMap) {
        if (!existingAnimation) {
            // FIXME <https://webkit.org/b/303593>: Animation should not be destroyed before notifying this agent to unbind it.
            continue;
        }
        if (existingAnimation.get() == &animation)
            return animationId;
    }
    return nullptr;
}

RefPtr<WebAnimation> InspectorAnimationAgent::assertAnimation(Inspector::Protocol::ErrorString& errorString, StringImpl* animationId)
{
    RefPtr animation = m_animationIdMap.get(animationId);
    if (!animation)
        errorString = "Missing animation for given animationId"_s;
    return animation;
}

void InspectorAnimationAgent::bindAnimation(WebAnimation& animation, RefPtr<Inspector::Protocol::Console::StackTrace> backtrace)
{
    RefPtr animationId = makeStringImpl("animation:"_s, generateInspectorObjectIdentifierString());
    m_animationIdMap.set(animationId, &animation);

    auto animationPayload = Inspector::Protocol::Animation::Animation::create()
        .setAnimationId(WTF::move(animationId))
        .release();

    auto name = animation.id();
    if (!name.isEmpty())
        animationPayload->setName(name.impl());

    if (auto* cssAnimation = dynamicDowncast<CSSAnimation>(animation))
        animationPayload->setCssAnimationName(cssAnimation->animationName().impl());
    else if (auto* cssTransition = dynamicDowncast<CSSTransition>(animation))
        animationPayload->setCssTransitionProperty(cssTransition->transitionProperty().impl());

    if (backtrace)
        animationPayload->setStackTrace(backtrace.releaseNonNull());

    m_animationsIgnoringEffectChanges.add(animation);
    m_animationsIgnoringTargetChanges.add(animation);

    m_frontendDispatcher->animationCreated(WTF::move(animationPayload));
}

void InspectorAnimationAgent::unbindAnimation(StringImpl* animationId)
{
    m_animationIdMap.remove(animationId);

    // This can be called in response to GC. Due to the single-process model used in WebKit1, the
    // event must be dispatched from a timer to prevent the frontend from making JS allocations
    // while the GC is still active.
    m_removedAnimationIds.append(animationId);

    if (!m_animationDestroyedTimer.isActive())
        m_animationDestroyedTimer.startOneShot(0_s);
}

void InspectorAnimationAgent::animationDestroyedTimerFired()
{
    if (!m_removedAnimationIds.size())
        return;

    for (auto& identifier : borrow(m_removedAnimationIds))
        m_frontendDispatcher->animationDestroyed(WTF::move(identifier));

    m_removedAnimationIds.clear();
}

void InspectorAnimationAgent::reset()
{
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
    auto data = m_trackedStyleOriginatedAnimationData.take(&animation);
    if (!data)
        return;

    if (data->lastComputedTiming.phase != AnimationEffectPhase::After && data->lastComputedTiming.phase != AnimationEffectPhase::Idle) {
        auto event = Inspector::Protocol::Animation::TrackingUpdate::create()
            .setTrackingAnimationId(WTF::move(data->trackingAnimationId))
            .setAnimationState(Inspector::Protocol::Animation::AnimationState::Canceled)
            .release();
        m_frontendDispatcher->trackingUpdate(protect(protect(environment())->executionStopwatch())->elapsedTime().seconds(), WTF::move(event));
    }
}

void InspectorAnimationAgent::setTrackingUpdateDetails(Inspector::Protocol::Animation::TrackingUpdate& event, const Styleable& target, StyleOriginatedAnimation& animation)
{
    if (auto nodeId = pushStyleableElementToFrontend(target))
        event.setNodeId(nodeId);

    if (RefPtr cssAnimation = dynamicDowncast<CSSAnimation>(animation))
        event.setAnimationName(cssAnimation->animationName().impl());
    else if (RefPtr cssTransition = dynamicDowncast<CSSTransition>(animation))
        event.setTransitionProperty(cssTransition->transitionProperty().impl());
    else
        ASSERT_NOT_REACHED();
}

} // namespace WebCore
