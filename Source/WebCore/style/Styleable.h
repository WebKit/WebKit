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

#include <WebCore/Element.h>
#include <WebCore/GCWeak.h>
#include <WebCore/PseudoElement.h>
#include <WebCore/PseudoElementIdentifier.h>
#include <WebCore/RenderStyleConstants.h>
#include <WebCore/WebAnimationTypes.h>
#include <wtf/ForbidHeapAllocation.h>
#include <wtf/HashSet.h>
#include <wtf/HashTraits.h>
#include <wtf/text/AtomStringHash.h>

namespace WebCore {

class Element;
class KeyframeEffectStack;
class RenderElement;
class WebAnimation;

namespace Style {
class ComputedStyle;
template<typename> struct CoordinatedValueList;
struct Animation;
using Animations = CoordinatedValueList<Animation>;
enum class IsInDisplayNoneTree : bool;
}

struct Styleable {
    WTF_FORBID_HEAP_ALLOCATION;
public:
    class ElementRef {
        WTF_FORBID_HEAP_ALLOCATION;
    public:
        ElementRef(Element& object)
            : m_ptr(&object)
        {
        }
        ElementRef& operator=(Element& object) { m_ptr = &object; return *this; }

        Element& get() const { return *m_ptr; }
        Element* ptr() const { return m_ptr; }
        Element* operator->() const { return m_ptr; }
        Element& operator*() const { return *m_ptr; }
        operator Element&() const { return *m_ptr; }

    private:
        Element* m_ptr;
    };

    const ElementRef element;
    std::optional<Style::PseudoElementIdentifier> pseudoElementIdentifier;

    Styleable(Element& element, const std::optional<Style::PseudoElementIdentifier>& pseudoElementIdentifier)
        : element(element)
        , pseudoElementIdentifier(pseudoElementIdentifier)
    {
    }

    inline static const Styleable fromElement(Element&);

    static const std::optional<const Styleable> fromRenderer(const RenderElement&);

    bool operator==(const Styleable& other) const
    {
        return (element.ptr() == other.element.ptr() && pseudoElementIdentifier == other.pseudoElementIdentifier);
    }

    RenderElement* renderer() const;

    std::unique_ptr<Style::ComputedStyle> computeAnimatedStyle() const;

    // If possible, compute the visual extent of any transform animation using the given rect,
    // returning the result in the rect. Return false if there is some transform animation but
    // we were unable to cheaply compute its effect on the extent.
    bool computeAnimationExtent(LayoutRect&) const;

    bool mayHaveNonZeroOpacity() const;

    bool isRunningAcceleratedAnimationOfProperty(CSSPropertyID) const;
    bool isRunningAcceleratedTransformRelatedAnimation() const;
    bool isRunningOrAboutToRunAcceleratedTransformRelatedAnimation() const;
    bool hasRunningAcceleratedAnimations() const;

    NODELETE bool capturedInViewTransition() const;
    void setCapturedInViewTransition(const AtomString&);

    KeyframeEffectStack* keyframeEffectStack() const
    {
        return element->keyframeEffectStack(pseudoElementIdentifier);
    }

    KeyframeEffectStack& ensureKeyframeEffectStack() const
    {
        return element->ensureKeyframeEffectStack(pseudoElementIdentifier);
    }

    bool hasKeyframeEffects() const
    {
        return element->hasKeyframeEffects(pseudoElementIdentifier);
    }

    OptionSet<AnimationImpact> applyKeyframeEffects(Style::ComputedStyle& targetStyle, HashSet<AnimatableCSSProperty>& affectedProperties, const Style::ComputedStyle* previousLastStyleChangeEventStyle, const Style::ResolutionContext&) const;

    const AnimationCollection* animations() const
    {
        return element->animations(pseudoElementIdentifier);
    }

    bool hasCompletedTransitionForProperty(const AnimatableCSSProperty& property) const
    {
        return element->hasCompletedTransitionForProperty(pseudoElementIdentifier, property);
    }

    bool hasRunningTransitionForProperty(const AnimatableCSSProperty& property) const
    {
        return element->hasRunningTransitionForProperty(pseudoElementIdentifier, property);
    }

    bool hasRunningTransitions() const
    {
        return element->hasRunningTransitions(pseudoElementIdentifier);
    }

    const AnimatableCSSPropertyToTransitionMap* runningTransitionsByProperty() const
    {
        return element->runningTransitionsByProperty(pseudoElementIdentifier);
    }

    AnimationCollection& ensureAnimations() const
    {
        return element->ensureAnimations(pseudoElementIdentifier);
    }

    AnimatableCSSPropertyToTransitionMap& ensureCompletedTransitionsByProperty() const
    {
        return element->ensureCompletedTransitionsByProperty(pseudoElementIdentifier);
    }

    AnimatableCSSPropertyToTransitionMap& ensureRunningTransitionsByProperty() const
    {
        return element->ensureRunningTransitionsByProperty(pseudoElementIdentifier);
    }

    ElementCSSAnimationCollection& animationsCreatedByMarkup() const
    {
        return element->animationsCreatedByMarkup(pseudoElementIdentifier);
    }

    void setAnimationsCreatedByMarkup(CSSAnimationCollection&& collection) const
    {
        element->setAnimationsCreatedByMarkup(pseudoElementIdentifier, WTF::move(collection));
    }

    const Style::ComputedStyle* lastStyleChangeEventStyle() const
    {
        return element->lastStyleChangeEventStyle(pseudoElementIdentifier);
    }

    void setLastStyleChangeEventStyle(std::unique_ptr<const Style::ComputedStyle>&& style) const
    {
        element->setLastStyleChangeEventStyle(pseudoElementIdentifier, WTF::move(style));
    }

    bool hasPropertiesOverridenAfterAnimation() const
    {
        return element->hasPropertiesOverridenAfterAnimation(pseudoElementIdentifier);
    }

    void setHasPropertiesOverridenAfterAnimation(bool value) const
    {
        element->setHasPropertiesOverridenAfterAnimation(pseudoElementIdentifier, value);
    }

    bool hasDisplayAffectedByAnimations() const
    {
        return element->hasDisplayAffectedByAnimations(pseudoElementIdentifier);
    }

    void setHasDisplayAffectedByAnimations(bool value) const
    {
        element->setHasDisplayAffectedByAnimations(pseudoElementIdentifier, value);
    }

    void keyframesRuleDidChange() const
    {
        element->keyframesRuleDidChange(pseudoElementIdentifier);
    }

    void queryContainerDidChange() const;
    bool viewportSizeDidChange() const;

    bool animationListContainsNewlyValidAnimation(const Style::Animations&) const;

    void elementWasRemoved() const;

    void willChangeRenderer() const;
    void anchorsDidChange() const;
    void cancelStyleOriginatedAnimations() const;
    void cancelStyleOriginatedAnimations(const WeakStyleOriginatedAnimations&) const;

    void animationWasAdded(WebAnimation&) const;
    void animationWasRemoved(WebAnimation&) const;

    void removeStyleOriginatedAnimationFromListsForOwningElement(WebAnimation&) const;

    void updateCSSAnimations(const Style::ComputedStyle* currentStyle, const Style::ComputedStyle& afterChangeStyle, const Style::ResolutionContext&, WeakStyleOriginatedAnimations&, Style::IsInDisplayNoneTree) const;
    void updateCSSTransitions(const Style::ComputedStyle& currentStyle, const Style::ComputedStyle& newStyle, WeakStyleOriginatedAnimations&) const;
    void updateCSSScrollTimelines(const Style::ComputedStyle* currentStyle, const Style::ComputedStyle& afterChangeStyle) const;
    void updateCSSViewTimelines(const Style::ComputedStyle* currentStyle, const Style::ComputedStyle& afterChangeStyle) const;
    void updateCSSTimelineTriggers(const Style::ComputedStyle* currentStyle, const Style::ComputedStyle& afterChangeStyle) const;
};

class WeakStyleable {
public:
    WeakStyleable() = default;

    WeakStyleable(WTF::HashTableDeletedValueType) : m_element(WTF::HashTableDeletedValue) { }
    bool isHashTableDeletedValue() const { return m_element.isHashTableDeletedValue(); }

    WeakStyleable(WTF::HashTableEmptyValueType) : m_element(WTF::HashTableEmptyValue) { }
    bool isHashTableEmptyValue() const { return m_element.isHashTableEmptyValue(); }

    // WeakPtr is not safe to compare.
    static constexpr bool isSafeToCompareToHashTableEmptyOrDeletedValue = false;

    explicit operator bool() const { return !!m_element; }

    bool operator==(const WeakStyleable& other) const = default;

    WeakStyleable& operator=(const Styleable& styleable)
    {
        m_element = styleable.element.get();
        m_pseudoElementIdentifier = styleable.pseudoElementIdentifier;
        return *this;
    }

    WeakStyleable(const Styleable& styleable)
    {
        m_element = styleable.element.get();
        m_pseudoElementIdentifier = styleable.pseudoElementIdentifier;
    }

    std::optional<Styleable> styleable() const
    {
        auto* element = m_element.get();
        if (!element)
            return std::nullopt;
        return Styleable(*element, m_pseudoElementIdentifier);
    }

    const GCWeak<Element, WeakPtrImplWithEventTargetData>& element() const LIFETIME_BOUND { return m_element; }
    std::optional<Style::PseudoElementIdentifier> pseudoElementIdentifier() const { return m_pseudoElementIdentifier; }

private:
    GCWeak<Element, WeakPtrImplWithEventTargetData> m_element;
    std::optional<Style::PseudoElementIdentifier> m_pseudoElementIdentifier;
};

// This lets HasherBasedHash define a DefaultHash<WeakStyleable> for us.
inline void add(Hasher& hasher, const WeakStyleable& weakStyleable)
{
    add(hasher, weakStyleable.element().get());
    add(hasher, weakStyleable.pseudoElementIdentifier());
}

WTF::TextStream& operator<<(WTF::TextStream&, const Styleable&);
WTF::TextStream& operator<<(WTF::TextStream&, const WeakStyleable&);

} // namespace WebCore

namespace WTF {

template<> struct HashTraits<WebCore::WeakStyleable> : SimpleClassHashTraits<WebCore::WeakStyleable> {
    static const bool emptyValueIsZero = false;
    static constexpr bool hasIsEmptyValueFunction = true;
    static WebCore::WeakStyleable emptyValue() { return { WTF::HashTableEmptyValue }; }
    static bool isEmptyValue(const WebCore::WeakStyleable& value) { return value.isHashTableEmptyValue(); }

    static constexpr bool hasIsWeakNullValueFunction = true;
    static bool isWeakNullValue(const WebCore::WeakStyleable& value) { return !value; }
};

} // namespace WTF

using WTF::protect;
