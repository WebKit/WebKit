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

#include "config.h"
#include "ElementAnimationRareData.h"

#include "CSSAnimation.h"
#include "CSSTransition.h"
#include "Element.h"
#include "KeyframeEffect.h"
#include "KeyframeEffectStack.h"
#include "NodeLink.h"
#include "ScriptExecutionContext.h"
#include "StyleComputedStyle.h"
#include <wtf/Locker.h>

#include <JavaScriptCore/AbstractSlotVisitorInlines.h>
#include <JavaScriptCore/SlotVisitorInlines.h>

namespace WebCore {
DEFINE_ALLOCATOR_WITH_HEAP_IDENTIFIER(ElementAnimationRareData);

// The owner element's cell lock guards its animation rare data against the GC thread's visit.
#define LOCK_ANIMATION_OWNER(owner) Locker locker { nodeGCOwner(owner).lock() }

template<typename T> void ElementAnimationSet<T>::add(T& value)
{
    {
        LOCK_ANIMATION_OWNER(m_owner.get());
        m_set.add(value);
    }
    nodeWriteBarrier(m_owner.get());
}

template<typename T> void ElementAnimationSet<T>::remove(T& value)
{
    LOCK_ANIMATION_OWNER(m_owner.get());
    m_set.remove(value);
}

template<typename T> void ElementAnimationSet<T>::replace(OrderedHashSet<Ref<T>>&& values)
{
    {
        LOCK_ANIMATION_OWNER(m_owner.get());
        m_set.clear();
        for (auto& value : values)
            m_set.add(value.get());
    }
    nodeWriteBarrier(m_owner.get());
    // `values` drops its pins only now, after the store and the barrier.
    values.clear();
}

template<typename T> template<typename Visitor> void ElementAnimationSet<T>::visitInGCThread(Visitor& visitor) const
{
    for (auto& value : m_set)
        visitor.appendUnbarriered(gcCell(value.get()));
}

template class ElementAnimationSet<WebAnimation>;
template class ElementAnimationSet<CSSAnimation>;

ElementTransitionMap::ElementTransitionMap(const Element& owner)
    : m_owner(owner)
{
}

ElementTransitionMap::~ElementTransitionMap() = default;

CSSTransition* ElementTransitionMap::get(const AnimatableCSSProperty& property) const
{
    return m_map.get(property);
}

Vector<Ref<CSSTransition>> ElementTransitionMap::values() const
{
    return WTF::map(m_map, [](auto& entry) -> Ref<CSSTransition> {
        return entry.value.get();
    });
}

void ElementTransitionMap::set(const AnimatableCSSProperty& property, Ref<CSSTransition>&& transition)
{
    {
        LOCK_ANIMATION_OWNER(m_owner.get());
        m_map.set(property, transition.get());
    }
    nodeWriteBarrier(m_owner.get());
}

void ElementTransitionMap::remove(const AnimatableCSSProperty& property)
{
    LOCK_ANIMATION_OWNER(m_owner.get());
    m_map.remove(property);
}

bool ElementTransitionMap::removeTransition(CSSTransition& transition)
{
    LOCK_ANIMATION_OWNER(m_owner.get());
    auto iterator = m_map.find(transition.property());
    if (iterator == m_map.end() || iterator->value.ptr() != &transition)
        return false;
    m_map.remove(iterator);
    return true;
}

RefPtr<CSSTransition> ElementTransitionMap::take(const AnimatableCSSProperty& property)
{
    LOCK_ANIMATION_OWNER(m_owner.get());
    return m_map.take(property);
}

template<typename Visitor> void ElementTransitionMap::visitInGCThread(Visitor& visitor) const
{
    for (auto& value : m_map.values())
        visitor.appendUnbarriered(gcCell(value.get()));
}

ElementAnimationRareData::ElementAnimationRareData(const Element& owner)
    : m_animations(owner)
    , m_animationsCreatedByMarkup(owner)
    , m_completedTransitionsByProperty(owner)
    , m_runningTransitionsByProperty(owner)
{
}

ElementAnimationRareData::~ElementAnimationRareData()
{
    // This runs at the element's sweep. The effects still in the stack target the element, so they died with
    // it, and the stack holds their cleared WeakPtrs.
}

KeyframeEffectStack& ElementAnimationRareData::ensureKeyframeEffectStack()
{
    if (!m_keyframeEffectStack)
        lazyInitialize(m_keyframeEffectStack, makeUnique<KeyframeEffectStack>());
    return *m_keyframeEffectStack.get();
}

void ElementAnimationRareData::setAnimationsCreatedByMarkup(CSSAnimationCollection&& animations)
{
    if (m_keyframeEffectStack) {
        for (auto& animation : m_animationsCreatedByMarkup) {
            if (RefPtr keyframeEffect = animation->keyframeEffect())
                m_keyframeEffectStack->removeEffect(*keyframeEffect);
        }
    }

    m_animationsCreatedByMarkup.replace(WTF::move(animations));
}

template<typename Visitor> void ElementAnimationRareData::visitAnimationsInGCThread(Visitor& visitor) const
{
    m_animations.visitInGCThread(visitor);
    m_animationsCreatedByMarkup.visitInGCThread(visitor);
    m_completedTransitionsByProperty.visitInGCThread(visitor);
    m_runningTransitionsByProperty.visitInGCThread(visitor);
}

template void ElementAnimationRareData::visitAnimationsInGCThread(JSC::SlotVisitor&) const;
template void ElementAnimationRareData::visitAnimationsInGCThread(JSC::AbstractSlotVisitor&) const;

void ElementAnimationRareData::setLastStyleChangeEventStyle(std::unique_ptr<const Style::ComputedStyle>&& style)
{
    if (m_keyframeEffectStack && m_lastStyleChangeEventStyle != style) {
        auto previousStyleChangeEventStyle = std::exchange(m_lastStyleChangeEventStyle, WTF::move(style));
        m_keyframeEffectStack->lastStyleChangeEventStyleDidChange(protect(previousStyleChangeEventStyle), protect(m_lastStyleChangeEventStyle));
        return;
    }

    m_lastStyleChangeEventStyle = WTF::move(style);
}

} // namespace WebCore
