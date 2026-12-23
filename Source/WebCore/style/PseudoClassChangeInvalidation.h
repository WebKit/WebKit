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

#pragma once

#include "CSSSelector.h"
#include "Element.h"
#include "StyleInvalidator.h"
#include <wtf/Vector.h>

namespace WebCore::Style {

class PseudoClassChangeInvalidation {
    WTF_FORBID_HEAP_ALLOCATION_ALLOWING_PLACEMENT_NEW;
public:
    PseudoClassChangeInvalidation(Element&, CSSSelector::PseudoClass, bool value, InvalidationScope = InvalidationScope::All);
    enum AnyValueTag { AnyValue };
    PseudoClassChangeInvalidation(Element&, CSSSelector::PseudoClass, AnyValueTag);
    PseudoClassChangeInvalidation(Element&, std::initializer_list<std::pair<CSSSelector::PseudoClass, bool>>);
    PseudoClassChangeInvalidation(Element&, std::initializer_list<CSSSelector::PseudoClass>, AnyValueTag);
    PseudoClassChangeInvalidation(Element&, std::span<const AtomString> customStates, bool value);

    ~PseudoClassChangeInvalidation();

private:
    void computeInvalidation(CSSSelector::PseudoClass, Invalidator::MatchChange, Style::InvalidationScope, std::span<const AtomString> customStates = { });
    void collectRuleSets(const PseudoClassInvalidationKey&, Invalidator::MatchChange, InvalidationScope);
    void invalidateBeforeChange();
    void invalidateAfterChange();

    const bool m_isEnabled;
    Element* const m_element;

    Invalidator::MatchElementRuleSets m_beforeChangeRuleSets;
    Invalidator::MatchElementRuleSets m_afterChangeRuleSets;
};

Vector<PseudoClassInvalidationKey, 4> makePseudoClassInvalidationKeys(CSSSelector::PseudoClass, const Element&);

inline void emplace(std::optional<PseudoClassChangeInvalidation>& invalidation, Element& element, std::initializer_list<std::pair<CSSSelector::PseudoClass, bool>> pseudoClasses)
{
    invalidation.emplace(element, pseudoClasses);
}

inline PseudoClassChangeInvalidation::PseudoClassChangeInvalidation(Element& element, CSSSelector::PseudoClass pseudoClass, bool value, Style::InvalidationScope invalidationScope)
    : m_isEnabled(element.needsStyleInvalidation())
    , m_element(m_isEnabled ? &element : nullptr)

{
    ASSERT(pseudoClass != CSSSelector::PseudoClass::State);
    if (!m_isEnabled)
        return;
    computeInvalidation(pseudoClass, value ? Invalidator::MatchChange::Starts : Invalidator::MatchChange::Stops, invalidationScope);
    invalidateBeforeChange();
}

inline PseudoClassChangeInvalidation::PseudoClassChangeInvalidation(Element& element, CSSSelector::PseudoClass pseudoClass, AnyValueTag)
    : m_isEnabled(element.needsStyleInvalidation())
    , m_element(m_isEnabled ? &element : nullptr)

{
    ASSERT(pseudoClass != CSSSelector::PseudoClass::State);
    if (!m_isEnabled)
        return;
    computeInvalidation(pseudoClass, Invalidator::MatchChange::StartsOrStops, InvalidationScope::All);
    invalidateBeforeChange();
}

inline PseudoClassChangeInvalidation::PseudoClassChangeInvalidation(Element& element, std::initializer_list<std::pair<CSSSelector::PseudoClass, bool>> pseudoClasses)
    : m_isEnabled(element.needsStyleInvalidation())
    , m_element(m_isEnabled ? &element : nullptr)
{
    if (!m_isEnabled)
        return;
    for (auto pseudoClass : pseudoClasses) {
        ASSERT(pseudoClass.first != CSSSelector::PseudoClass::State);
        computeInvalidation(pseudoClass.first, pseudoClass.second ? Invalidator::MatchChange::Starts : Invalidator::MatchChange::Stops, Style::InvalidationScope::All);
    }
    invalidateBeforeChange();
}

inline PseudoClassChangeInvalidation::PseudoClassChangeInvalidation(Element& element, std::initializer_list<CSSSelector::PseudoClass> pseudoClasses, AnyValueTag)
    : m_isEnabled(element.needsStyleInvalidation())
    , m_element(m_isEnabled ? &element : nullptr)
{
    if (!m_isEnabled)
        return;
    for (auto pseudoClass : pseudoClasses) {
        ASSERT(pseudoClass != CSSSelector::PseudoClass::State);
        computeInvalidation(pseudoClass, Invalidator::MatchChange::StartsOrStops, Style::InvalidationScope::All);
    }
    invalidateBeforeChange();
}

inline PseudoClassChangeInvalidation::PseudoClassChangeInvalidation(Element& element, std::span<const AtomString> customStates, bool value)
    : m_isEnabled(element.needsStyleInvalidation())
    , m_element(m_isEnabled ? &element : nullptr)
{
    if (!m_isEnabled)
        return;
    computeInvalidation(CSSSelector::PseudoClass::State, value ? Invalidator::MatchChange::Starts : Invalidator::MatchChange::Stops, Style::InvalidationScope::All, customStates);
    invalidateBeforeChange();
}

inline PseudoClassChangeInvalidation::~PseudoClassChangeInvalidation()
{
    if (!m_isEnabled)
        return;
    invalidateAfterChange();
}

}
