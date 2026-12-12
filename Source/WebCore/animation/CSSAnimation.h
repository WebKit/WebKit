/*
 * Copyright (C) 2018 Apple Inc. All rights reserved.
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

#include <WebCore/StyleAnimation.h>
#include <WebCore/StyleOriginatedAnimation.h>
#include <WebCore/Styleable.h>
#include <WebCore/TimelineRangeValue.h>
#include <wtf/OptionSet.h>
#include <wtf/Ref.h>

namespace WebCore {

class ScrollTimeline;

namespace Style {
class ComputedStyle;
}

class CSSAnimation final : public StyleOriginatedAnimation {
    WTF_MAKE_TZONE_ALLOCATED(CSSAnimation);
    WTF_OVERRIDE_DELETE_FOR_CHECKED_PTR(CSSAnimation);
public:
    static Ref<CSSAnimation> create(const Styleable&, Style::Animation&&, Style::ZoomFactor, const Style::ComputedStyle* oldStyle, const Style::ComputedStyle& newStyle, const Style::ResolutionContext&);
    ~CSSAnimation();

    const String& animationName() const LIFETIME_BOUND { return m_animationName.name; }
    const Style::ScopedName& scopedAnimationName() const LIFETIME_BOUND { return m_animationName; }

    NODELETE void effectTimingWasUpdatedUsingBindings(const OptionalEffectTiming&);
    NODELETE void effectKeyframesWereSetUsingBindings();
    NODELETE void effectCompositeOperationWasSetUsingBindings();
    NODELETE void triggerWasSetUsingBindings();
    void keyframesRuleDidChange();
    void updateKeyframesIfNeeded(const Style::ComputedStyle* oldStyle, const Style::ComputedStyle& newStyle, const Style::ResolutionContext&);

    void syncStyleOriginatedTimeline();

    const Style::Animation& backingStyleAnimation() const LIFETIME_BOUND { return m_backingStyleAnimation; }
    Style::ZoomFactor backingStyleZoomForLength() const { return m_backingStyleZoomForLength; }

    void setBackingStyleAnimation(const Style::Animation&, Style::ZoomFactor);

    void scopedTimelineWasResolved(RefPtr<ScrollTimeline>&&);
    void scopedTriggerWasResolved(RefPtr<AnimationTrigger>&&);

    void syncTrigger();
    bool hasStyleOriginatedTrigger() const;
    bool isAwaitingTrigger() const final;

private:
    CSSAnimation(const Styleable&, Style::ScopedName&&, Style::Animation&&, Style::ZoomFactor);

    bool isCSSAnimation() const final { return true; }

    void syncPropertiesWithBackingAnimation() final;
    AnimationPlayState backingAnimationPlayState() const final;
    std::pair<AnimationTriggerAction, AnimationTriggerAction> triggerActions() const final;
    TimingFunction* backingAnimationTimingFunction() const final;
    Ref<StyleOriginatedAnimationEvent> createEvent(const AtomString& eventType, std::optional<Seconds> scheduledTime, double elapsedTime, const std::optional<Style::PseudoElementIdentifier>&) final;

    AnimationTimeline* bindingsTimeline() const final;
    void setBindingsTimeline(RefPtr<AnimationTimeline>&&) final;
    ExceptionOr<void> bindingsPlay() final;
    ExceptionOr<void> bindingsPause() final;
    void setBindingsEffect(RefPtr<AnimationEffect>&&) final;
    ExceptionOr<void> setBindingsStartTime(const std::optional<WebAnimationTime>&) final;
    ExceptionOr<void> bindingsReverse() final;
    ExceptionOr<void> setBindingsRangeStart(Document&, TimelineRangeValue&&) final;
    ExceptionOr<void> setBindingsRangeEnd(Document&, TimelineRangeValue&&) final;

    enum class Property : uint16_t {
        Name = 1 << 0,
        Duration = 1 << 1,
        TimingFunction = 1 << 2,
        IterationCount = 1 << 3,
        Direction = 1 << 4,
        PlayState = 1 << 5,
        Delay = 1 << 6,
        FillMode = 1 << 7,
        Keyframes = 1 << 8,
        CompositeOperation = 1 << 9,
        Timeline = 1 << 10,
        RangeStart = 1 << 11,
        RangeEnd = 1 << 12,
        Trigger = 1 << 13,
    };

    Style::ScopedName m_animationName;
    OptionSet<Property> m_overriddenProperties;
    std::optional<AnimationPlayState> m_lastStyleOriginatedPlayState;
    Style::Animation m_backingStyleAnimation;
    Style::ZoomFactor m_backingStyleZoomForLength;
};

} // namespace WebCore

SPECIALIZE_TYPE_TRAITS_WEB_ANIMATION(CSSAnimation, isCSSAnimation())
