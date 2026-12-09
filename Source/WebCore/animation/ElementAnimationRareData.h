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

#include "KeyframeEffectStack.h"
#include "PseudoElementIdentifier.h"
#include "WebAnimationTypes.h"
#include <WebCore/GCOwnedRef.h>
#include <WebCore/GCRootedContainers.h>

namespace JSC {
class AbstractSlotVisitor;
class SlotVisitor;
}

namespace WebCore {

class CSSAnimation;
class CSSTransition;
class Element;
class WebAnimation;

namespace Style {
class ComputedStyle;
}

template<typename T> class ElementOwnedAnimationRef {
public:
    ElementOwnedAnimationRef(T& object)
        : m_ptr(&object)
    {
    }

    ElementOwnedAnimationRef(WTF::HashTableDeletedValueType)
        : m_ptr(deletedValue())
    {
    }

    ElementOwnedAnimationRef(WTF::HashTableEmptyValueType)
        : m_ptr(nullptr)
    {
    }

    bool isHashTableDeletedValue() const { return m_ptr == deletedValue(); }
    bool isHashTableEmptyValue() const { return !m_ptr; }

    T* operator->() const { return m_ptr; }
    T* ptr() const { return m_ptr; }
    T& get() const { return *m_ptr; }
    operator T&() const { return *m_ptr; }

    friend bool operator==(const ElementOwnedAnimationRef&, const ElementOwnedAnimationRef&) = default;

private:
    static T* deletedValue() { return std::bit_cast<T*>(static_cast<uintptr_t>(-1)); }
    SUPPRESS_UNTRACED_GC_MEMBER T* m_ptr;
};

} // namespace WebCore

namespace WTF {

template<typename T> struct DefaultHash<WebCore::ElementOwnedAnimationRef<T>> {
    static unsigned hash(const WebCore::ElementOwnedAnimationRef<T>& key) { return PtrHash<T*>::hash(key.ptr()); }
    static bool equal(const WebCore::ElementOwnedAnimationRef<T>& a, const WebCore::ElementOwnedAnimationRef<T>& b) { return a.ptr() == b.ptr(); }
    static constexpr bool safeToCompareToEmptyOrDeleted = true;
};

template<typename T> struct HashTraits<WebCore::ElementOwnedAnimationRef<T>> : SimpleClassHashTraits<WebCore::ElementOwnedAnimationRef<T>> {
    using Value = WebCore::ElementOwnedAnimationRef<T>;
    static constexpr bool emptyValueIsZero = true;
    static Value emptyValue() { return HashTableEmptyValue; }
    template<typename> static void constructEmptyValue(Value& slot) { new (NotNull, std::addressof(slot)) Value(HashTableEmptyValue); }
    static constexpr bool hasIsEmptyValueFunction = true;
    static bool isEmptyValue(const Value& value) { return value.isHashTableEmptyValue(); }

    using PeekType = T*;
    static PeekType peek(const Value& value) { return value.ptr(); }
    static PeekType peek(std::nullptr_t) { return nullptr; }

    using TakeType = T*;
    static TakeType take(Value&& value) { return isEmptyValue(value) ? nullptr : value.ptr(); }
};

} // namespace WTF

namespace WebCore {

template<typename T> class ElementAnimationSet {
    WTF_MAKE_NONCOPYABLE(ElementAnimationSet);
public:
    using Set = OrderedHashSet<ElementOwnedAnimationRef<T>>;
    explicit ElementAnimationSet(const Element& owner)
        : m_owner(owner)
    {
    }

    auto begin() const { return m_set.begin(); }
    auto end() const { return m_set.end(); }
    bool isEmpty() const { return m_set.isEmpty(); }
    unsigned size() const { return m_set.size(); }
    bool contains(T& value) const { return m_set.contains(value); }

    void add(T&);
    void remove(T&);
    void replace(OrderedHashSet<GCPersistent<T>>&&);

    template<typename Visitor> void visitInGCThread(Visitor&) const;

private:
    Set m_set;
    SUPPRESS_UNTRACED_GC_MEMBER const GCOwnedRef<const Element> m_owner;
};

class ElementTransitionMap {
    WTF_MAKE_NONCOPYABLE(ElementTransitionMap);
public:
    using Map = HashMap<AnimatableCSSProperty, ElementOwnedAnimationRef<CSSTransition>>;
    explicit ElementTransitionMap(const Element& owner);
    ~ElementTransitionMap();

    auto begin() const { return m_map.begin(); }
    auto end() const { return m_map.end(); }
    bool isEmpty() const { return m_map.isEmpty(); }
    bool contains(const AnimatableCSSProperty& property) const { return m_map.contains(property); }
    auto keys() const { return m_map.keys(); }
    CSSTransition* get(const AnimatableCSSProperty&) const;
    GCRootedVector<CSSTransition*> values() const;

    void set(const AnimatableCSSProperty&, CSSTransition&);
    void remove(const AnimatableCSSProperty&);
    bool removeTransition(CSSTransition&);
    CSSTransition* take(const AnimatableCSSProperty&);

    template<typename Visitor> void visitInGCThread(Visitor&) const;

private:
    Map m_map;
    SUPPRESS_UNTRACED_GC_MEMBER const GCOwnedRef<const Element> m_owner;
};

DECLARE_ALLOCATOR_WITH_HEAP_IDENTIFIER(ElementAnimationRareData);
class ElementAnimationRareData {
    WTF_DEPRECATED_MAKE_FAST_ALLOCATED_WITH_HEAP_IDENTIFIER(ElementAnimationRareData, ElementAnimationRareData);
    WTF_MAKE_NONCOPYABLE(ElementAnimationRareData);
public:
    explicit ElementAnimationRareData(const Element& owner);
    ~ElementAnimationRareData();

    KeyframeEffectStack* keyframeEffectStack() LIFETIME_BOUND { return m_keyframeEffectStack.get(); }
    KeyframeEffectStack& ensureKeyframeEffectStack();

    AnimationCollection& animations() LIFETIME_BOUND { return m_animations; }
    ElementCSSAnimationCollection& animationsCreatedByMarkup() LIFETIME_BOUND { return m_animationsCreatedByMarkup; }
    void setAnimationsCreatedByMarkup(CSSAnimationCollection&&);
    AnimatableCSSPropertyToTransitionMap& completedTransitionsByProperty() LIFETIME_BOUND { return m_completedTransitionsByProperty; }
    AnimatableCSSPropertyToTransitionMap& runningTransitionsByProperty() LIFETIME_BOUND { return m_runningTransitionsByProperty; }
    const Style::ComputedStyle* lastStyleChangeEventStyle() const LIFETIME_BOUND { return m_lastStyleChangeEventStyle.get(); }
    void setLastStyleChangeEventStyle(std::unique_ptr<const Style::ComputedStyle>&&);
    void cssAnimationsDidUpdate() { m_hasPendingKeyframesUpdate = false; }
    void keyframesRuleDidChange() { m_hasPendingKeyframesUpdate = true; }
    bool hasPendingKeyframesUpdate() const { return m_hasPendingKeyframesUpdate; }
    bool hasPropertiesOverridenAfterAnimation() const { return m_hasPropertiesOverridenAfterAnimation; }
    void setHasPropertiesOverridenAfterAnimation(bool value) { m_hasPropertiesOverridenAfterAnimation = value; }
    bool hasDisplayAffectedByAnimations() const { return m_hasDisplayAffectedByAnimations; }
    void setHasDisplayAffectedByAnimations(bool value) { m_hasDisplayAffectedByAnimations = value; }

    template<typename Visitor> void visitAnimationsInGCThread(Visitor&) const;

private:
    const std::unique_ptr<KeyframeEffectStack> m_keyframeEffectStack;
    std::unique_ptr<const Style::ComputedStyle> m_lastStyleChangeEventStyle;
    AnimationCollection m_animations;
    ElementCSSAnimationCollection m_animationsCreatedByMarkup;
    AnimatableCSSPropertyToTransitionMap m_completedTransitionsByProperty;
    AnimatableCSSPropertyToTransitionMap m_runningTransitionsByProperty;
    bool m_hasPendingKeyframesUpdate { false };
    bool m_hasPropertiesOverridenAfterAnimation { false };
    bool m_hasDisplayAffectedByAnimations { false };
};

} // namespace WebCore

