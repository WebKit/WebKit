/*
 * Copyright (C) 2008-2026 Apple Inc. All rights reserved.
 * Copyright (C) 2013 Google Inc. All rights reserved.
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
#include "SMILTimeContainer.h"

#include "DocumentPage.h"
#include "ElementAncestorIteratorInlines.h"
#include "ElementIterator.h"
#include "Page.h"
#include "SVGElementTypeHelpers.h"
#include "SVGSMILElement.h"
#include "SVGSVGElement.h"
#include "ScopedEventQueue.h"
#include "TypedElementDescendantIteratorInlines.h"
#include <ranges>

namespace WebCore {

static const Seconds SMILAnimationFrameDelay { 1_s / 60. };
static const Seconds SMILAnimationFrameThrottledDelay { 1_s / 30. };

DEFINE_ALLOCATOR_WITH_HEAP_IDENTIFIER(SMILTimeContainer);

SMILTimeContainer::SMILTimeContainer(SVGSVGElement& owner)
    : m_timer(*this, &SMILTimeContainer::timerFired)
    , m_ownerSVGElement(owner)
{
}

void SMILTimeContainer::schedule(SVGSMILElement* animation, SVGElement* target, const QualifiedName& attributeName)
{
    ASSERT(animation->timeContainer() == this);
    ASSERT(target);
    ASSERT(animation->hasValidAttributeName());

    auto& attributeMap = m_scheduledAnimations.ensure(*target, [] {
        return AttributeAnimationsMap { };
    }).iterator->value;
    auto& animations = attributeMap.ensure(attributeName, [] {
        return AnimationsVector { };
    }).iterator->value;
    ASSERT(!animations.containsIf([&](auto& item) {
        return item.get() == animation;
    }));
    animations.append(*animation);

    SMILTime nextFireTime = animation->nextProgressTime();
    if (nextFireTime.isFinite())
        notifyIntervalsChanged();
}

void SMILTimeContainer::unschedule(SVGSMILElement* animation, SVGElement* target, const QualifiedName& attributeName)
{
    ASSERT(animation->timeContainer() == this);

    auto targetIterator = m_scheduledAnimations.find(target);
    ASSERT(targetIterator != m_scheduledAnimations.end());
    if (targetIterator == m_scheduledAnimations.end())
        return;
    auto attributeIterator = targetIterator->value.find(attributeName);
    ASSERT(attributeIterator != targetIterator->value.end());
    if (attributeIterator == targetIterator->value.end())
        return;
    auto& animations = attributeIterator->value;
    bool wasRemoved = animations.removeFirstMatching([&](auto& item) {
        return item.get() == animation;
    });
    ASSERT_UNUSED(wasRemoved, wasRemoved);
    if (animations.isEmpty()) {
        targetIterator->value.remove(attributeIterator);
        if (targetIterator->value.isEmpty())
            m_scheduledAnimations.remove(targetIterator);
    }
}

void SMILTimeContainer::notifyIntervalsChanged()
{
    // Schedule updateAnimations() to be called asynchronously so multiple intervals
    // can change with updateAnimations() only called once at the end.
    startTimer(elapsed(), 0);
}

Seconds SMILTimeContainer::animationFrameDelay() const
{
    auto* ownerSVGElement = m_ownerSVGElement.get();
    auto* page = ownerSVGElement ? ownerSVGElement->document().page() : nullptr;
    if (!page)
        return SMILAnimationFrameDelay;
    return (page->isLowPowerModeEnabled() || page->isAggressiveThermalMitigationEnabled()) ? SMILAnimationFrameThrottledDelay : SMILAnimationFrameDelay;
}

SMILTime SMILTimeContainer::elapsed() const
{
    if (!m_beginTime)
        return 0_s;
    if (isPaused())
        return m_accumulatedActiveTime;
    return MonotonicTime::now() + m_accumulatedActiveTime - lastResumeTime();
}

bool SMILTimeContainer::isActive() const
{
    return !!m_beginTime && !isPaused();
}

bool SMILTimeContainer::isPaused() const
{
    return !!m_pauseTime;
}

bool SMILTimeContainer::hasAnimations() const
{
    for (auto entry : m_scheduledAnimations) {
        if (!entry.key.get())
            continue;
        for (auto& animations : entry.value.values()) {
            if (!animations.isEmpty())
                return true;
        }
    }
    return false;
}

bool SMILTimeContainer::isStarted() const
{
    return !!m_beginTime;
}

void SMILTimeContainer::begin()
{
    if (isStarted())
        return;

    ASSERT(Page::nonUtilityPageCount());
    if (!Page::nonUtilityPageCount())
        return;

    MonotonicTime now = MonotonicTime::now();

    // If 'm_presetStartTime' is set, the timeline was modified via setElapsed() before the document began.
    // In this case pass on 'seekToTime=true' to updateAnimations().
    m_beginTime = m_resumeTime = now - m_presetStartTime;
    updateAnimations(SMILTime(m_presetStartTime), m_presetStartTime ? true : false);

    if (m_pauseTime) {
        m_pauseTime = now;
        m_accumulatedActiveTime = m_presetStartTime;
        m_timer.stop();
    }

    m_presetStartTime = 0_s;
}

void SMILTimeContainer::pause()
{
    ASSERT(!isPaused());

    m_pauseTime = MonotonicTime::now();
    if (m_beginTime) {
        m_accumulatedActiveTime += m_pauseTime - lastResumeTime();
        m_timer.stop();
    }
}

void SMILTimeContainer::resume()
{
    ASSERT(isPaused());
    ASSERT(Page::nonUtilityPageCount());
    if (!Page::nonUtilityPageCount())
        return;

    m_resumeTime = MonotonicTime::now();
    m_pauseTime = MonotonicTime();
    startTimer(elapsed(), 0);
}

void SMILTimeContainer::setElapsed(SMILTime time)
{
    // SVG images reset their timelines when their documents go away (see CachedImage::allClientsRemoved()), and a
    // document can outlive every page in its process. Without a page, there's nothing to update.
    if (!Page::nonUtilityPageCount())
        return;

    // If the document didn't begin yet, record a new start time, we'll seek to once its possible.
    if (!m_beginTime) {
        m_presetStartTime = Seconds(time.value());
        return;
    }

    bool isRewind = time < elapsed();

    if (m_beginTime)
        m_timer.stop();

    MonotonicTime now = MonotonicTime::now();
    m_beginTime = now - Seconds { time.value() };

    m_resumeTime = MonotonicTime();
    if (m_pauseTime) {
        m_pauseTime = now;
        m_accumulatedActiveTime = Seconds(time.value());
    } else
        m_accumulatedActiveTime = 0_s;

    processScheduledAnimations([&](auto& animation) {
        if (isRewind)
            animation.clearInstanceTimesForRewind(time);
        animation.reset();
    });

    updateAnimations(time, true);
}

void SMILTimeContainer::startTimer(SMILTime elapsed, SMILTime fireTime, SMILTime minimumDelay)
{
    if (!m_beginTime || isPaused())
        return;

    if (!fireTime.isFinite())
        return;

    ASSERT(Page::nonUtilityPageCount());
    if (!Page::nonUtilityPageCount())
        return;

    SMILTime delay = std::max(fireTime - elapsed, minimumDelay);
    m_timer.startOneShot(1_s * delay.value());
}

void SMILTimeContainer::timerFired()
{
    if (!m_ownerSVGElement.get()) {
        m_timer.stop();
        return;
    }
    ASSERT(!!m_beginTime);
    ASSERT(!m_pauseTime);
    updateAnimations(elapsed());
}

void SMILTimeContainer::updateDocumentOrderIndexes()
{
    unsigned timingElementCount = 0;

    if (auto* ownerSVGElement = m_ownerSVGElement.get()) {
        for (auto& smilElement : descendantsOfType<SVGSMILElement>(*ownerSVGElement))
            smilElement.setDocumentOrderIndex(timingElementCount++);
    }

    m_documentOrderIndexesDirty = false;
}

struct PriorityCompare {
    PriorityCompare(SMILTime elapsed) : m_elapsed(elapsed) {}
    NODELETE bool operator()(auto& a, auto& b)
    {
        // FIXME: This should also consider possible timing relations between the elements.
        SMILTime aBegin = a->intervalBegin();
        SMILTime bBegin = b->intervalBegin();
        // Frozen elements need to be prioritized based on their previous interval.
        aBegin = a->isFrozen() && m_elapsed < aBegin ? a->previousIntervalBegin() : aBegin;
        bBegin = b->isFrozen() && m_elapsed < bBegin ? b->previousIntervalBegin() : bBegin;
        if (aBegin == bBegin)
            return a->documentOrderIndex() < b->documentOrderIndex();
        return aBegin < bBegin;
    }
    SMILTime m_elapsed;
};

void SMILTimeContainer::sortByPriority(std::span<SVGSMILElement*> animations, SMILTime elapsed)
{
    if (m_documentOrderIndexesDirty)
        updateDocumentOrderIndexes();
    std::ranges::sort(animations, PriorityCompare(elapsed));
}

void SMILTimeContainer::processScheduledAnimations(NOESCAPE const Function<void(SVGSMILElement&)>& callback)
{
    GCRootedVector<SVGSMILElement*> scheduledAnimations;
    for (auto entry : m_scheduledAnimations) {
        if (!entry.key.get())
            continue;
        for (auto& animations : entry.value.values()) {
            for (auto& weakAnimation : animations) {
                if (auto* animation = weakAnimation.get())
                    scheduledAnimations.append(animation);
            }
        }
    }
    for (auto* animation : scheduledAnimations)
        callback(*animation);
}

void SMILTimeContainer::updateAnimations(SMILTime elapsed, bool seekToTime)
{
    ASSERT(Page::nonUtilityPageCount());
    if (!Page::nonUtilityPageCount())
        return;

    // Don't mutate the DOM while updating the animations.
    EventQueueScope scope;

    // One snapshot for the whole frame: progressing an animation can run script, which may
    // schedule() or unschedule() and invalidate m_scheduledAnimations. See webkit.org/b/212192.
    GCRootedVector<SVGSMILElement*> scheduledAnimationsStorage;
    Vector<std::pair<size_t, size_t>> scheduledAnimationRanges;
    for (auto entry : m_scheduledAnimations) {
        if (!entry.key.get())
            continue;
        for (auto& weakAnimations : entry.value.values()) {
            size_t start = scheduledAnimationsStorage.size();
            for (auto& weakAnimation : weakAnimations) {
                if (auto* animation = weakAnimation.get())
                    scheduledAnimationsStorage.append(animation);
            }
            if (scheduledAnimationsStorage.size() > start)
                scheduledAnimationRanges.append({ start, scheduledAnimationsStorage.size() - start });
        }
    }

    // Connect every animation before progressing any of them; connectConditions() can add instance
    // times to another animation, but cannot run script, so the snapshot stays valid.
    for (auto* animation : scheduledAnimationsStorage) {
        if (!animation->hasConditionsConnected())
            animation->connectConditions();
    }

    GCRootedVector<SVGSMILElement*> animationsToApply;
    SMILTime earliestFireTime = SMILTime::unresolved();

    // https://w3c.github.io/svgwg/svg2-draft/struct.html#ConditionalProcessing
    auto isDisabledByConditionalProcessing = [](const SVGSMILElement& animation) {
        for (auto& element : lineageOfType<SVGElement>(animation)) {
            if (!element.isValid())
                return true;
        }
        return false;
    };

    for (auto [start, count] : scheduledAnimationRanges) {
        auto animations = scheduledAnimationsStorage.mutableSpan().subspan(start, count);
        // Advance every animation's current interval to `elapsed` before sorting. An animation
        // whose interval only restarts at (or before) the current time -- e.g. a sync-base
        // dependent that just gained a new, later begin time -- must be sorted using that new
        // interval, otherwise a lower-priority animation could incorrectly win the sandwich and
        // its result would be applied last.
        for (auto* animation : animations)
            animation->updateIntervalForProgress(elapsed, seekToTime);

        // Sort according to priority. Elements with later begin time have higher priority.
        // In case of a tie, document order decides.
        // FIXME: This should also consider timing relationships between the elements. Dependents
        // have higher priority.
        sortByPriority(animations, elapsed);

        SVGSMILElement* firstAnimation = nullptr;
        for (auto* animation : animations) {
            ASSERT(animation->timeContainer() == this);
            ASSERT(animation->targetElement());
            ASSERT(animation->hasValidAttributeName());

            if (isDisabledByConditionalProcessing(*animation))
                continue;

            // Results are accumulated to the first animation that animates and contributes to a particular element/attribute pair.
            if (!firstAnimation) {
                if (!animation->hasValidAttributeType())
                    continue;
                firstAnimation = animation;
            }

            // This will calculate the contribution from the animation and add it to the resultsElement.
            if (!animation->progress(elapsed, *firstAnimation, seekToTime) && firstAnimation == animation)
                firstAnimation = nullptr;

            SMILTime nextFireTime = animation->nextProgressTime();
            if (nextFireTime.isFinite())
                earliestFireTime = std::min(nextFireTime, earliestFireTime);
        }

        if (firstAnimation)
            animationsToApply.append(firstAnimation);
    }

    // Apply results to target elements.
    for (auto* animation : animationsToApply)
        animation->applyResultsToTarget();

    startTimer(elapsed, earliestFireTime, animationFrameDelay());
}

}
