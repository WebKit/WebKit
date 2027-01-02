/*
 * Copyright (C) 2021 Apple Inc. All rights reserved.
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

#include "Element.h"
#include "PseudoClassChangeInvalidation.h"
#include "StyleInvalidator.h"
#include "StyleScope.h"
#include <wtf/HashSet.h>

namespace WebCore::Style {

class ChildChangeInvalidation {
public:
    ChildChangeInvalidation(ContainerNode&, const ContainerNode::ChildChange&);
    ~ChildChangeInvalidation();

    static void invalidateAfterFinishedParsingChildren(ContainerNode&);

private:
    void invalidateForHasBeforeMutation();
    void invalidateForHasAfterMutation();
    void invalidateAfterChange();
    void checkForSiblingStyleChanges();
    using MatchingHasSelectors = HashSet<const CSSSelector*>;
    enum class ChangedElementRelation : uint8_t { SelfOrDescendant, Sibling, FirstOrLastChild };
    enum class MutationPhase : bool { Before, After };
    void invalidateForChangedElement(Element&, MatchingHasSelectors&, ChangedElementRelation);
    void invalidateForHasSiblings(MatchingHasSelectors&, MutationPhase);

    NODELETE bool emptyStateMayChange() const;
    NODELETE bool canBeEmptyAfterChange() const;

    template<typename Function> void traverseRemovedElements(NOESCAPE const Function&);
    template<typename Function> void traverseAddedElements(NOESCAPE const Function&);

    ContainerNode& parent() LIFETIME_BOUND { return *m_parent; }
    static bool parentNeedsStyleInvalidation(ContainerNode&);

    const RefPtr<ContainerNode> m_parent;
    const ContainerNode::ChildChange& m_childChange;

    const bool m_isEnabled;
    const bool m_needsHasInvalidation;

    std::optional<PseudoClassChangeInvalidation> m_emptyInvalidation;
};

void invalidateForSiblingCombinators(Element* sibling);

inline ChildChangeInvalidation::ChildChangeInvalidation(ContainerNode& container, const ContainerNode::ChildChange& childChange)
    : m_parent(container.isElementOrShadowRoot() ? &container : nullptr)
    , m_childChange(childChange)
    , m_isEnabled(m_parent && parentNeedsStyleInvalidation(*m_parent))
    , m_needsHasInvalidation(m_isEnabled && Scope::forNode(*m_parent).usesHasPseudoClass())
{
    if (!m_isEnabled)
        return;

    // Shadow roots can't match :empty.
    if (auto* parentElement = dynamicDowncast<Element>(*m_parent); parentElement && parentElement->styleAffectedByEmpty() && emptyStateMayChange())
        m_emptyInvalidation.emplace(*parentElement, CSSSelector::PseudoClass::Empty, canBeEmptyAfterChange());

    if (m_needsHasInvalidation)
        invalidateForHasBeforeMutation();
}

inline ChildChangeInvalidation::~ChildChangeInvalidation()
{
    if (!m_isEnabled)
        return;

    if (m_needsHasInvalidation)
        invalidateForHasAfterMutation();

    invalidateAfterChange();
}

}
