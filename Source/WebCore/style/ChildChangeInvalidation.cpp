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

#include "config.h"
#include "ChildChangeInvalidation.h"

#include "ElementTraversal.h"
#include "HTMLSlotElement.h"
#include "NodeRenderStyle.h"
#include "PseudoClassChangeInvalidation.h"
#include "RenderElement.h"
#include "ShadowRoot.h"
#include "SlotAssignment.h"
#include "StyleComputedStyle+GettersInlines.h"
#include "StyleInvalidator.h"
#include "StyleResolver.h"
#include "StyleScopeRuleSets.h"
#include "TypedElementDescendantIteratorInlines.h"

namespace WebCore::Style {

NODELETE static bool elementIsEmptyForCSS(const Element& element)
{
    for (auto* node = element.firstChild(); node; node = node->nextSibling()) {
        if (is<Element>(*node))
            return false;
        if (auto* textNode = dynamicDowncast<Text>(*node)) {
            if (!textNode->data().isEmpty())
                return false;
        }
    }
    return true;
}

NODELETE static bool isInsertionForStyle(const ContainerNode::ChildChange& childChange)
{
    switch (childChange.type) {
    case ContainerNode::ChildChange::Type::ElementMovedInto:
    case ContainerNode::ChildChange::Type::TextMovedInto:
    case ContainerNode::ChildChange::Type::NonContentsChildMovedInto:
        return true;
    default:
        return childChange.isInsertion();
    }
}

NODELETE static bool isElementRemovalForStyle(const ContainerNode::ChildChange& childChange)
{
    return childChange.type == ContainerNode::ChildChange::Type::ElementRemoved || childChange.type == ContainerNode::ChildChange::Type::ElementMovedFrom;
}

bool ChildChangeInvalidation::parentNeedsStyleInvalidation() const
{
    if (auto* element = dynamicDowncast<Element>(*m_parent))
        return element->needsStyleInvalidation();
    auto& shadowRoot = downcast<ShadowRoot>(*m_parent);
    // Don't support first-child, nth-of-type, etc... in UA shadow roots as an optimization.
    if (shadowRoot.mode() == ShadowRootMode::UserAgent)
        return false;
    auto* host = shadowRoot.host();
    return host && host->needsStyleInvalidation();
}

bool ChildChangeInvalidation::emptyStateMayChange() const
{
    // CharacterData::makeChildChange uses TextChanged only when both the old and new data are non-empty,
    // so the parent's :empty state can't flip and we can skip the traversal below.
    if (m_childChange.type == ContainerNode::ChildChange::Type::TextChanged)
        return false;
    bool wasEmpty = elementIsEmptyForCSS(downcast<Element>(*m_parent));
    return isInsertionForStyle(m_childChange) == wasEmpty;
}

bool ChildChangeInvalidation::canBeEmptyAfterChange() const
{
    return !isInsertionForStyle(m_childChange);
}

NODELETE static bool isSiblingHasRelation(const MatchElement& matchElement)
{
    if (!matchElement.hasRelation)
        return false;
    switch (*matchElement.hasRelation) {
    case MatchElement::HasRelation::DirectSibling:
    case MatchElement::HasRelation::IndirectSibling:
    case MatchElement::HasRelation::SiblingChild:
    case MatchElement::HasRelation::SiblingDescendant:
        return true;
    case MatchElement::HasRelation::Child:
    case MatchElement::HasRelation::Descendant:
    case MatchElement::HasRelation::HostDescendant:
        return false;
    }
    ASSERT_NOT_REACHED();
    return false;
}

void ChildChangeInvalidation::invalidateForChangedElement(Element& changedElement, MatchingHasSelectors& matchingHasSelectors, ChangedElementRelation changedElementRelation)
{
    Ref resolver = protect(Scope::forNode(parent()))->resolver();
    auto& ruleSets = resolver->ruleSets();

    Invalidator::MatchElementRuleSets matchElementRuleSets;

    bool isChild = changedElement.parentNode() == &parent();

    auto canAffectElementsWithStyle = [&](const InvalidationRuleSet& ruleSet) {
        if (!ruleSet.matchElement.hasRelation)
            return true;
        switch (*ruleSet.matchElement.hasRelation) {
        case MatchElement::HasRelation::Child:
        case MatchElement::HasRelation::DirectSibling:
        case MatchElement::HasRelation::IndirectSibling:
            return isChild;
        case MatchElement::HasRelation::Descendant:
        case MatchElement::HasRelation::SiblingChild:
        case MatchElement::HasRelation::SiblingDescendant:
        case MatchElement::HasRelation::HostDescendant:
            return true;
        default:
            return true;
        }
    };

    auto hasAlreadyMatchedAndMutationIsIrrelevant = [&](const InvalidationRuleSet& invalidationRuleSet) {
        // Check if a pre-existing neighbor already matches the :has() argument. If so, adding/removing one
        // more matching element doesn't change the :has() result, so no invalidation is needed.
        // This doesn't apply inside :not() (inverted logic) or for sibling :has() arguments (direction matters).
        if (!isChild)
            return false;
        if (invalidationRuleSet.isNegation == IsNegation::Yes)
            return false;
        if (isSiblingHasRelation(invalidationRuleSet.matchElement))
            return false;

        switch (changedElementRelation) {
        case ChangedElementRelation::SelfOrDescendant:
            // The changed element must be exactly at the mutation point so a sibling probe reflects pre-mutation state.
            return m_childChange.previousSiblingElement == changedElement.previousElementSibling();
        case ChangedElementRelation::Sibling:
            // The changed element is itself a pre-existing neighbor. Only safe when the argument is a purely
            // structural sibling combinator (so an element's match depends only on itself and preceding siblings)
            // and the mutation is at the end of the element list, so every visited (preceding) sibling's match is
            // unaffected by it — meaning "it matches now" == "it matched before the mutation".
            return invalidationRuleSet.hasArgumentProperties.contains(HasArgumentProperty::StructuralSibling) && !m_childChange.nextSiblingElement;
        case ChangedElementRelation::FirstOrLastChild:
            return false;
        }
        ASSERT_NOT_REACHED();
        return false;
    };

    auto hasMatchingInvalidationSelector = [&](auto& invalidationRuleSet) {
        SelectorChecker selectorChecker(protect(changedElement.document()));
        SelectorChecker::CheckingContext checkingContext(SelectorChecker::Mode::StyleInvalidation);
        checkingContext.matchesAllHasScopes = true;

        for (auto& selector : invalidationRuleSet.invalidationSelectors) {
            if (hasAlreadyMatchedAndMutationIsIrrelevant(invalidationRuleSet)) {
                // FIXME: We could cache this state across invalidations instead of just testing a single sibling.
                // For sibling visits the changed element is itself the pre-existing neighbor to probe.
                RefPtr<Element> sibling;
                if (changedElementRelation == ChangedElementRelation::Sibling)
                    sibling = &changedElement;
                else
                    sibling = m_childChange.previousSiblingElement ? m_childChange.previousSiblingElement : m_childChange.nextSiblingElement;
                if (sibling && selectorChecker.match(selector, *sibling, checkingContext)) {
                    matchingHasSelectors.add(&selector);
                    continue;
                }
            }

            if (matchingHasSelectors.contains(&selector))
                continue;

            if (selectorChecker.match(selector, changedElement, checkingContext)) {
                matchingHasSelectors.add(&selector);
                return true;
            }
        }
        return false;
    };

    auto addHasInvalidation = [&](const Vector<InvalidationRuleSet>* invalidationRuleSets) {
        if (!invalidationRuleSets)
            return;
        for (auto& invalidationRuleSet : *invalidationRuleSets) {
            if (!canAffectElementsWithStyle(invalidationRuleSet))
                continue;
            // Order-insensitive :has() arguments can only change when the changed element's own subtree changes,
            // which the SelfOrDescendant traversal already covers. Re-evaluating them per sibling is redundant
            // (and re-walks the bearer subtree on every mutation), so skip them on sibling visits.
            if (changedElementRelation == ChangedElementRelation::Sibling && !invalidationRuleSet.hasArgumentProperties.contains(HasArgumentProperty::OrderSensitive))
                continue;
            if (!hasMatchingInvalidationSelector(invalidationRuleSet))
                continue;
            Invalidator::addToMatchElementRuleSetsRespectingNegation(matchElementRuleSets, invalidationRuleSet);
        }
    };

    for (auto key : makePseudoClassInvalidationKeys(CSSSelector::PseudoClass::Has, changedElement))
        addHasInvalidation(ruleSets.hasPseudoClassInvalidationRuleSets(key));

    Invalidator::invalidateWithMatchElementRuleSets(changedElement, matchElementRuleSets);
}

void ChildChangeInvalidation::invalidateForHasSiblings(MatchingHasSelectors& matchingHasSelectors, MutationPhase phase)
{
    bool affectedByBackwardSibling = parent().affectedByHasWithBackwardSiblingRelationship();
    bool affectedByForwardSibling = parent().affectedByHasWithForwardSiblingRelationship();
    bool affectedByAdjacentSibling = parent().affectedByHasWithAdjacentSiblingRelationship();

    auto invalidateSibling = [&](auto& changedElement) {
        invalidateForChangedElement(changedElement, matchingHasSelectors, ChangedElementRelation::Sibling);
    };
    if (affectedByBackwardSibling || affectedByAdjacentSibling) {
        for (RefPtr child = m_childChange.previousSiblingElement; child; child = child->previousElementSibling()) {
            invalidateSibling(*child);
            if (!affectedByBackwardSibling)
                break;
        }
    }
    if (affectedByForwardSibling || affectedByAdjacentSibling) {
        for (RefPtr child = m_childChange.nextSiblingElement; child; child = child->nextElementSibling()) {
            invalidateSibling(*child);
            if (!affectedByForwardSibling)
                break;
        }
    }

    // For insertion, the pre-mutation :first/:last-child state of the neighbor will stop matching.
    // For removal, the post-mutation state of the neighbor will start matching.
    bool checkNow = phase == MutationPhase::Before ? isInsertionForStyle(m_childChange) : !isInsertionForStyle(m_childChange);
    if (!checkNow)
        return;

    if (RefPtr next = m_childChange.nextSiblingElement; next && parent().childrenAffectedByFirstChildRules() && !next->previousElementSibling())
        invalidateForChangedElement(*next, matchingHasSelectors, ChangedElementRelation::FirstOrLastChild);

    if (RefPtr previous = m_childChange.previousSiblingElement; previous && parent().childrenAffectedByLastChildRules() && !previous->nextElementSibling())
        invalidateForChangedElement(*previous, matchingHasSelectors, ChangedElementRelation::FirstOrLastChild);
}

void ChildChangeInvalidation::invalidateForHasBeforeMutation()
{
    ASSERT(m_needsHasInvalidation);

    MatchingHasSelectors matchingHasSelectors;

    traverseRemovedElements([&](auto& changedElement) {
        invalidateForChangedElement(changedElement, matchingHasSelectors, ChangedElementRelation::SelfOrDescendant);
    });

    invalidateForHasSiblings(matchingHasSelectors, MutationPhase::Before);
}

void ChildChangeInvalidation::invalidateForHasAfterMutation()
{
    ASSERT(m_needsHasInvalidation);

    MatchingHasSelectors matchingHasSelectors;

    traverseAddedElements([&](auto& changedElement) {
        invalidateForChangedElement(changedElement, matchingHasSelectors, ChangedElementRelation::SelfOrDescendant);
    });

    invalidateForHasSiblings(matchingHasSelectors, MutationPhase::After);
}

NODELETE static bool needsDescendantTraversal(const RuleFeatureSet& features)
{
    // With the bundled MatchElement representation, any :has() with hasRelation=Descendant or SiblingDescendant
    // needs descendant traversal. Since we don't have per-value tracking for hasRelation,
    // use the usesHasPseudoClass flag as a conservative check.
    return features.usesHasPseudoClass;
};

template<typename Function>
void ChildChangeInvalidation::traverseRemovedElements(NOESCAPE const Function& function)
{
    if (isInsertionForStyle(m_childChange) && m_childChange.type != ContainerNode::ChildChange::Type::AllChildrenReplaced)
        return;

    Ref resolver = protect(Scope::forNode(parent()))->resolver();
    auto& features = resolver->ruleSets().features();
    bool needsDescendantTraversal = Style::needsDescendantTraversal(features);

    RefPtr firstToRemove = m_childChange.previousSiblingElement ? m_childChange.previousSiblingElement->nextElementSibling() : parent().firstElementChild();

    for (RefPtr toRemove = firstToRemove; toRemove != m_childChange.nextSiblingElement; toRemove = toRemove->nextElementSibling()) {
        function(*toRemove);

        if (!needsDescendantTraversal)
            continue;

        for (Ref descendant : descendantsOfType<Element>(*toRemove))
            function(descendant);
    }
}

template<typename Function>
void ChildChangeInvalidation::traverseAddedElements(NOESCAPE const Function& function)
{
    if (!isInsertionForStyle(m_childChange))
        return;

    auto callFunctionOnInclusiveDescendants = [&](Element& element) {
        function(element);

        Ref resolver = protect(Scope::forNode(parent()))->resolver();
        auto& features = resolver->ruleSets().features();
        if (!needsDescendantTraversal(features))
            return;

        for (Ref descendant : descendantsOfType<Element>(element))
            function(descendant);
    };

    if (RefPtr newElement = m_childChange.siblingChanged)
        callFunctionOnInclusiveDescendants(*newElement);
    else if (auto* children = m_childChange.insertedChildren) {
        for (Ref node : *children) {
            if (auto* element = dynamicDowncast<Element>(node.get()))
                callFunctionOnInclusiveDescendants(*element);
        }
    }
}

static void invalidateForSiblingCombinators(Element* sibling)
{
    for (RefPtr element = sibling; element; element = element->nextElementSibling()) {
        if (element->styleIsAffectedByPreviousSibling())
            element->invalidateStyle();
        if (element->descendantsAffectedByPreviousSibling()) {
            for (RefPtr siblingChild = element->firstElementChild(); siblingChild; siblingChild = siblingChild->nextElementSibling())
                siblingChild->invalidateStyleForSubtree();
            if (auto* slot = dynamicDowncast<HTMLSlotElement>(*element))
                Invalidator::invalidateAssignedElements(*slot);
        }
        if (!element->affectsNextSiblingElementStyle())
            return;
    }
}

static void invalidateForForwardPositionalRules(ContainerNode& parent, Element* elementAfterChange)
{
    bool childrenAffected = parent.childrenAffectedByForwardPositionalRules();
    bool descendantsAffected = parent.descendantsAffectedByForwardPositionalRules();

    if (!childrenAffected && !descendantsAffected)
        return;

    for (RefPtr sibling = elementAfterChange; sibling; sibling = sibling->nextElementSibling()) {
        if (childrenAffected)
            sibling->invalidateStyle();
        if (descendantsAffected) {
            for (RefPtr siblingChild = sibling->firstElementChild(); siblingChild; siblingChild = siblingChild->nextElementSibling())
                siblingChild->invalidateStyleForSubtree();
            if (auto* slot = dynamicDowncast<HTMLSlotElement>(sibling))
                Invalidator::invalidateAssignedElements(*slot);
        }
    }
}

static void invalidateForBackwardPositionalRules(ContainerNode& parent, Element* elementBeforeChange)
{
    bool childrenAffected = parent.childrenAffectedByBackwardPositionalRules();
    bool descendantsAffected = parent.descendantsAffectedByBackwardPositionalRules();

    if (!childrenAffected && !descendantsAffected)
        return;

    for (RefPtr sibling = elementBeforeChange; sibling; sibling = sibling->previousElementSibling()) {
        if (childrenAffected)
            sibling->invalidateStyle();
        if (descendantsAffected) {
            for (RefPtr siblingChild = sibling->firstElementChild(); siblingChild; siblingChild = siblingChild->nextElementSibling())
                siblingChild->invalidateStyleForSubtree();
            if (auto* slot = dynamicDowncast<HTMLSlotElement>(sibling))
                Invalidator::invalidateAssignedElements(*slot);
        }
    }
}

NODELETE static bool needsInvalidationForFirstChildState(const Style::ComputedStyle* style, bool state)
{
    return !style || style->firstChildState() == state;
}

NODELETE static bool needsInvalidationForLastChildState(const Style::ComputedStyle* style, bool state)
{
    return !style || style->lastChildState() == state;
}

static void invalidateForFirstChildState(Element& child, bool state)
{
    if (needsInvalidationForFirstChildState(child.renderStyle(), state))
        child.invalidateStyleForSubtree();
}

static void invalidateForLastChildState(Element& child, bool state)
{
    if (needsInvalidationForLastChildState(child.renderStyle(), state))
        child.invalidateStyleForSubtree();
}

void ChildChangeInvalidation::invalidateAfterChange()
{
    // Children of a parsing element don't match :last-child and similar, and are invalidated when parsing finishes.
    // Shadow roots don't have this hold-back, so the parser's insertions into them need invalidating as they happen.
    // FIXME: Hold back declarative shadow roots too while the parser fills them. https://bugs.webkit.org/show_bug.cgi?id=335353
    if (m_childChange.source == ContainerNode::ChildChange::Source::Parser && is<Element>(parent()))
        return;

    checkForSiblingStyleChanges();
}

void ChildChangeInvalidation::invalidateAfterFinishedParsingChildren(Element& parent)
{
    if (!parent.needsStyleInvalidation())
        return;

    RefPtr lastChildElement = ElementTraversal::lastChild(parent);
    if (!lastChildElement)
        return;

    if (parent.childrenAffectedByLastChildRules())
        invalidateForLastChildState(*lastChildElement, false);

    invalidateForBackwardPositionalRules(parent, lastChildElement.get());
}

void ChildChangeInvalidation::checkForSiblingStyleChanges()
{
    Ref parent = this->parent();
    RefPtr elementBeforeChange = m_childChange.previousSiblingElement;
    RefPtr elementAfterChange = m_childChange.nextSiblingElement;

    // :first-child. In the parser callback case, we don't have to check anything, since we were right the first time.
    // In the DOM case, we only need to do something if |afterChange| is not 0.
    // |afterChange| is 0 in the parser case, so it works out that we'll skip this block.
    if (parent->childrenAffectedByFirstChildRules() && elementAfterChange) {
        // Find our new first child.
        RefPtr<Element> newFirstElement = ElementTraversal::firstChild(parent.get());

        // This is the insert/append case.
        if (newFirstElement != elementAfterChange)
            invalidateForFirstChildState(*elementAfterChange, true);

        // We also have to handle node removal.
        if (isElementRemovalForStyle(m_childChange) && newFirstElement == elementAfterChange)
            invalidateForFirstChildState(*newFirstElement, false);
    }

    // :last-child. In the parser callback case, we don't have to check anything, since we were right the first time.
    // In the DOM case, we only need to do something if |afterChange| is not 0.
    if (parent->childrenAffectedByLastChildRules() && elementBeforeChange) {
        // Find our new last child.
        RefPtr<Element> newLastElement = ElementTraversal::lastChild(parent.get());

        if (newLastElement != elementBeforeChange)
            invalidateForLastChildState(*elementBeforeChange, true);

        // We also have to handle node removal.
        if (isElementRemovalForStyle(m_childChange) && newLastElement == elementBeforeChange)
            invalidateForLastChildState(*newLastElement, false);
    }

    invalidateForSiblingCombinators(elementAfterChange.get());

    invalidateForForwardPositionalRules(parent, elementAfterChange.get());
    invalidateForBackwardPositionalRules(parent, elementBeforeChange.get());
}

}
