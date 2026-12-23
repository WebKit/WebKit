/*
 * Copyright (C) 2012-2022 Apple Inc. All rights reserved.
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
#include "StyleInvalidator.h"

#include "Document.h"
#include "ElementChildIteratorInlines.h"
#include "ElementRareData.h"
#include "ElementRuleCollector.h"
#include "GCRootedContainers.h"
#include "HTMLSlotElement.h"
#include "RuleSetBuilder.h"
#include "SelectorChecker.h"
#include "SelectorMatchingState.h"
#include "ShadowRoot.h"
#include "StyleResolver.h"
#include "StyleRuleImport.h"
#include "StyleScope.h"
#include "StyleScopeRuleSets.h"
#include "StyleSheetContents.h"
#include "TypedElementDescendantIteratorInlines.h"
#include <ranges>
#include <wtf/SetForScope.h>

namespace WebCore::Style {

NODELETE static bool shouldDirtyAllStyle(const Vector<Ref<StyleRuleBase>>& rules)
{
    for (auto& rule : rules) {
        if (auto* styleRuleMedia = dynamicDowncast<StyleRuleMedia>(rule.get())) {
            if (shouldDirtyAllStyle(styleRuleMedia->childRules()))
                return true;
            continue;
        }
        if (auto* styleRuleWithNesting = dynamicDowncast<StyleRuleWithNesting>(rule.get())) {
            if (shouldDirtyAllStyle(styleRuleWithNesting->nestedRules()))
                return true;
            continue;
        }
        // FIXME: At least font faces don't need full recalc in all cases.
        if (!is<StyleRule>(rule))
            return true;
    }
    return false;
}

NODELETE static bool shouldDirtyAllStyle(const StyleSheetContents& sheet)
{
    for (auto& import : sheet.importRules()) {
        if (!import->styleSheet())
            continue;
        if (shouldDirtyAllStyle(*import->styleSheet()))
            return true;
    }
    if (shouldDirtyAllStyle(sheet.childRules()))
        return true;
    return false;
}

NODELETE static bool shouldDirtyAllStyle(const Vector<Ref<StyleSheetContents>>& sheets)
{
    for (auto& sheet : sheets) {
        if (shouldDirtyAllStyle(sheet))
            return true;
    }
    return false;
}

Invalidator::Invalidator(const Vector<Ref<StyleSheetContents>>& sheets, const MQ::MediaQueryEvaluator& mediaQueryEvaluator)
    : m_ownedRuleSet(RuleSet::create())
    , m_ruleSets({ { m_ownedRuleSet } })
    , m_dirtiesAllStyle(shouldDirtyAllStyle(sheets))
{
    if (m_dirtiesAllStyle)
        return;

    RuleSetBuilder ruleSetBuilder(*m_ownedRuleSet, mediaQueryEvaluator, nullptr, RuleSetBuilder::ShrinkToFit::Disable);

    for (Ref sheet : sheets)
        ruleSetBuilder.addRulesFromSheet(sheet);

    m_ruleInformation = collectRuleInformation();
}

Invalidator::Invalidator(const InvalidationRuleSetVector& ruleSets)
    : m_ruleSets(ruleSets)
    , m_ruleInformation(collectRuleInformation())
{
    ASSERT(m_ruleSets.size());
}

Invalidator::~Invalidator() = default;

Invalidator::RuleInformation Invalidator::collectRuleInformation()
{
    RuleInformation information;
    for (auto& ruleSet : m_ruleSets) {
        if (!ruleSet.ruleSet->slottedPseudoElementRules().isEmpty())
            information.hasSlottedPseudoElementRules = true;
        if (ruleSet.ruleSet->hasRulesMatchingShadowHost())
            information.hasRulesMatchingShadowHost = true;
        if (ruleSet.ruleSet->hasHostPseudoClassRulesMatchingInShadowTree())
            information.hasHostPseudoClassRulesMatchingInShadowTree = true;
        if (ruleSet.ruleSet->hasUserAgentPartRules())
            information.hasUserAgentPartRules = true;
#if ENABLE(VIDEO)
        if (!ruleSet.ruleSet->cuePseudoRules().isEmpty())
            information.hasCuePseudoElementRules = true;
#endif
        if (!ruleSet.ruleSet->partPseudoElementRules().isEmpty())
            information.hasPartPseudoElementRules = true;
    }
    return information;
}

void Invalidator::invalidateAssignedElements(HTMLSlotElement& slot)
{
    auto* assignedNodes = slot.assignedNodes();
    if (!assignedNodes)
        return;
    for (auto& node : *assignedNodes) {
        auto* element = dynamicDowncast<Element>(node);
        if (!element)
            continue;
        if (auto* slotElement = dynamicDowncast<HTMLSlotElement>(*element); slotElement && slotElement->containingShadowRoot()) {
            invalidateAssignedElements(*slotElement);
            continue;
        }
        element->invalidateStyle();
        // Invalidate ::slotted nested pseudo-elements.
        if (auto* shadowRoot = element->userAgentShadowRoot()) {
            for (auto& descendant : descendantsOfType<Element>(*shadowRoot)) {
                if (!descendant.userAgentPart().isEmpty())
                    descendant.invalidateStyle();
            }
        }
    }
}

Invalidator::CheckDescendants Invalidator::invalidateIfNeeded(Element& element, SelectorMatchingState* selectorMatchingState)
{
    ++m_elementTraversalCount;
    invalidateInShadowTreeIfNeeded(element);

    if (m_ruleInformation.hasSlottedPseudoElementRules) {
        if (auto* slotElement = dynamicDowncast<HTMLSlotElement>(element))
            invalidateAssignedElements(*slotElement);
    }

    switch (element.styleValidity()) {
    case Validity::Valid:
    case Validity::AnimationInvalid:
    case Validity::InlineOrPresentationalHintStyleInvalid: {
        for (auto& ruleSet : m_ruleSets) {
            ElementRuleCollector ruleCollector(element, *ruleSet.ruleSet, selectorMatchingState, SelectorChecker::Mode::StyleInvalidation);

            auto matches = ruleCollector.matchesAnyAuthorRules();
            if (ruleSet.isNegation == IsNegation::No ? matches : !matches) {
                element.invalidateStyle();
                break;
            }
        }

        return CheckDescendants::Yes;
    }
    case Validity::ElementInvalid:
        return CheckDescendants::Yes;
    case Validity::SubtreeInvalid:
        return CheckDescendants::No;
    }
    ASSERT_NOT_REACHED();
    return CheckDescendants::Yes;
}

void Invalidator::invalidateStyleForTree(Element& root, SelectorMatchingState* selectorMatchingState)
{
    if (invalidateIfNeeded(root, selectorMatchingState) == CheckDescendants::No)
        return;
    invalidateStyleForDescendants(root, selectorMatchingState);
}

void Invalidator::invalidateStyleForDescendants(Element& root, SelectorMatchingState* selectorMatchingState)
{
    GCRootedVector<Element*, 20> parentStack;
    auto* previousElement = &root;
    for (auto it = descendantsOfType<Element>(root).begin(); it; ) {
        auto& descendant = *it;
        auto* parent = descendant.parentElement();
        if (parentStack.isEmpty() || parentStack.last() != parent) {
            if (parent == previousElement) {
                parentStack.append(parent);
                if (selectorMatchingState)
                    selectorMatchingState->selectorFilter.pushParentInitializingIfNeeded(*parent);
            } else {
                while (parentStack.last() != parent) {
                    parentStack.removeLast();
                    if (selectorMatchingState)
                        selectorMatchingState->selectorFilter.popParent();
                }
            }
        }
        previousElement = &descendant;

        if (invalidateIfNeeded(descendant, selectorMatchingState) == CheckDescendants::Yes)
            it.traverseNext();
        else
            it.traverseNextSkippingChildren();
    }
}

void Invalidator::invalidateStyle(Document& document)
{
    ASSERT(!m_dirtiesAllStyle);

    auto* documentElement = document.documentElement();
    if (!documentElement)
        return;

    SelectorMatchingState selectorMatchingState;
    invalidateStyleForTree(*documentElement, &selectorMatchingState);
}

void Invalidator::invalidateStyle(Scope& scope)
{
    if (m_dirtiesAllStyle) {
        invalidateAllStyle(scope);
        return;
    }

    if (auto* shadowRoot = scope.shadowRoot()) {
        invalidateStyle(*shadowRoot);
        return;
    }

    invalidateStyle(scope.document());
}

void Invalidator::invalidateStyle(ShadowRoot& shadowRoot)
{
    ASSERT(!m_dirtiesAllStyle);

    if (m_ruleInformation.hasRulesMatchingShadowHost && shadowRoot.host())
        shadowRoot.host()->invalidateStyle();

    for (auto& child : childrenOfType<Element>(shadowRoot)) {
        SelectorMatchingState selectorMatchingState;
        invalidateStyleForTree(child, &selectorMatchingState);
    }
}

void Invalidator::invalidateStyle(Element& element)
{
    ASSERT(!m_dirtiesAllStyle);

    // Don't use SelectorFilter as the rule sets here tend to be small and the filter would have setup cost deep in the tree.
    invalidateStyleForTree(element, nullptr);
}

void Invalidator::invalidateStyleWithMatchElement(Element& element, MatchElement matchElement)
{
    using Relation = MatchElement::Relation;
    using HasRelation = MatchElement::HasRelation;

    if (!matchElement.hasRelation) {
        switch (matchElement.relation) {
        case Relation::Subject:
            // .changed
            invalidateIfNeeded(element, nullptr);
            break;
        case Relation::Parent:
            // .changed > .subject
            for (auto& child : childrenOfType<Element>(element))
                invalidateIfNeeded(child, nullptr);
            break;
        case Relation::Ancestor: {
            // .changed .subject
            SelectorMatchingState selectorMatchingState;
            invalidateStyleForDescendants(element, &selectorMatchingState);
            break;
        }
        case Relation::DirectSibling:
            // .changed + .subject
            if (auto* sibling = element.nextElementSibling())
                invalidateIfNeeded(*sibling, nullptr);
            break;
        case Relation::IndirectSibling:
            // .changed ~ .subject
            for (auto* sibling = element.nextElementSibling(); sibling; sibling = sibling->nextElementSibling())
                invalidateIfNeeded(*sibling, nullptr);
            break;
        case Relation::AnySibling:
            // :nth-last-child(even of .changed)
            for (auto& parentChild : childrenOfType<Element>(*element.parentNode()))
                invalidateIfNeeded(parentChild, nullptr);
            break;
        case Relation::ParentSibling:
            // .changed ~ .a > .subject
            for (auto* sibling = element.nextElementSibling(); sibling; sibling = sibling->nextElementSibling()) {
                for (auto& siblingChild : childrenOfType<Element>(*sibling))
                    invalidateIfNeeded(siblingChild, nullptr);
            }
            break;
        case Relation::AncestorSibling: {
            // .changed ~ .a .subject
            SelectorMatchingState selectorMatchingState;
            for (auto* sibling = element.nextElementSibling(); sibling; sibling = sibling->nextElementSibling()) {
                selectorMatchingState.selectorFilter.popParentsUntil(element.parentElement());
                invalidateStyleForDescendants(*sibling, &selectorMatchingState);
            }
            break;
        }
        case Relation::ParentAnySibling:
            // :nth-last-child(even of .changed) > .subject
            for (auto& sibling : childrenOfType<Element>(*element.parentNode())) {
                for (auto& siblingChild : childrenOfType<Element>(sibling))
                    invalidateIfNeeded(siblingChild, nullptr);
            }
            break;
        case Relation::AncestorAnySibling: {
            // :nth-last-child(even of .changed) .subject
            SelectorMatchingState selectorMatchingState;
            for (auto& sibling : childrenOfType<Element>(*element.parentNode())) {
                selectorMatchingState.selectorFilter.popParentsUntil(element.parentElement());
                invalidateStyleForDescendants(sibling, &selectorMatchingState);
            }
            break;
        }
        case Relation::Host:
            // :host(.changed) .subject
            invalidateInShadowTreeIfNeeded(element);
            break;
        case Relation::HostChild:
            // ::slotted(.changed)
            if (auto* host = element.shadowHost()) {
                for (auto& hostChild : childrenOfType<Element>(*host))
                    invalidateIfNeeded(hostChild, nullptr);
            }
            break;
        }
        return;
    }

    auto hasRelation = *matchElement.hasRelation;

    // :has() in non-subject position.
    if (matchElement.relation != Relation::Subject) {
        if (matchElement.relation == Relation::Parent && hasRelation == HasRelation::Child) {
            // :has(> .changed) > .subject
            SelectorMatchingState selectorMatchingState;
            if (auto* parent = element.parentElement())
                selectorMatchingState.selectorFilter.pushParentInitializingIfNeeded(*parent);
            for (auto& sibling : childrenOfType<Element>(*element.parentNode()))
                invalidateIfNeeded(sibling, &selectorMatchingState);
            return;
        }
        if (matchElement.relation == Relation::Parent && hasRelation == HasRelation::Descendant) {
            // :has(.changed) > .subject
            GCRootedVector<Element*, 16> ancestors;
            for (auto* parent = element.parentElement(); parent; parent = parent->parentElement())
                ancestors.append(parent);

            SelectorMatchingState selectorMatchingState;
            selectorMatchingState.selectorFilter.parentStackReserveInitialCapacity(ancestors.size());
            for (auto* ancestor : ancestors | std::views::reverse) {
                selectorMatchingState.selectorFilter.pushParent(ancestor);
                for (auto& ancestorChild : childrenOfType<Element>(*ancestor))
                    invalidateIfNeeded(ancestorChild, &selectorMatchingState);
            }
            return;
        }
        if (matchElement.relation == Relation::Ancestor && hasRelation == HasRelation::Child) {
            // :has(> .changed) .subject
            if (auto* parent = element.parentElement()) {
                SelectorMatchingState selectorMatchingState;
                invalidateStyleForDescendants(*parent, &selectorMatchingState);
            }
            return;
        }
        if (hasRelation == HasRelation::HostDescendant) {
            // :host:has(...) .subject — has-bearer is the host; subjects live in the shadow tree.
            auto* shadowRoot = element.containingShadowRoot();
            if (!shadowRoot)
                return;
            for (auto& shadowChild : childrenOfType<Element>(*shadowRoot)) {
                SelectorMatchingState shadowMatchingState;
                invalidateIfNeeded(shadowChild, &shadowMatchingState);
                invalidateStyleForDescendants(shadowChild, &shadowMatchingState);
            }
            if (auto* host = shadowRoot->host())
                invalidateIfNeeded(*host, nullptr);
            return;
        }
        if (matchElement.relation == Relation::Ancestor && hasRelation == HasRelation::Descendant) {
            // .foo:has(.changed) .subject — find outermost ancestor matching any scope selector (.foo) to bound traversal.
            // If no ancestor matches any ruleset's scope and no ruleset is scope-breaking, no bearer exists and we can skip.
            auto* scopeElement = [&] -> Element* {
                GCRootedVector<Element*, 16> ancestors;
                for (auto* ancestor = element.parentElement(); ancestor; ancestor = ancestor->parentElement())
                    ancestors.append(ancestor);
                SelectorChecker selectorChecker(element.document());
                SelectorChecker::CheckingContext checkingContext(SelectorChecker::Mode::StyleInvalidation);
                for (auto* ancestor : ancestors | std::views::reverse) {
                    for (auto& ruleSet : m_ruleSets) {
                        if (!ruleSet.scopeSelector)
                            return element.document().documentElement();
                        for (auto& selector : ruleSet.scopeSelector->selectorList()) {
                            if (selectorChecker.match(selector, *ancestor, checkingContext))
                                return ancestor;
                        }
                    }
                }
                return nullptr;
            }();

            if (!scopeElement)
                return;
            SelectorMatchingState selectorMatchingState;
            invalidateStyleForDescendants(*scopeElement, &selectorMatchingState);
            return;
        }

        // Null scopeSelector means scope-breaking: no scope element can be identified.
        // Universal-selector (`*`) scope stays non-null and flows into the optimized paths.
        auto someRuleSetIsScopeBreaking = [&] {
            for (auto& ruleSet : m_ruleSets) {
                if (!ruleSet.scopeSelector)
                    return true;
            }
            return false;
        }();
        if (someRuleSetIsScopeBreaking) {
            SelectorMatchingState selectorMatchingState;
            invalidateStyleForDescendants(*element.document().documentElement(), &selectorMatchingState);
            return;
        }

        auto invalidateScopeElementChildren = [&](Element& scopeElement) {
            SelectorMatchingState selectorMatchingState;
            selectorMatchingState.selectorFilter.pushParentInitializingIfNeeded(scopeElement);
            for (auto& child : childrenOfType<Element>(scopeElement))
                invalidateIfNeeded(child, &selectorMatchingState);
        };
        auto invalidateScopeElementDescendants = [&](Element& scopeElement) {
            SelectorMatchingState selectorMatchingState;
            invalidateStyleForDescendants(scopeElement, &selectorMatchingState);
        };

        if (matchElement.relation == Relation::Parent && hasRelation == HasRelation::DirectSibling) {
            // :has(+ .changed) > .subject — :has() scope element is element's previous sibling.
            if (auto* scopeElement = element.previousElementSibling())
                invalidateScopeElementChildren(*scopeElement);
            return;
        }
        if (matchElement.relation == Relation::Ancestor && hasRelation == HasRelation::DirectSibling) {
            // :has(+ .changed) .subject
            if (auto* scopeElement = element.previousElementSibling())
                invalidateScopeElementDescendants(*scopeElement);
            return;
        }
        if (matchElement.relation == Relation::Parent && hasRelation == HasRelation::IndirectSibling) {
            // :has(~ .changed) > .subject — any earlier sibling can be the :has() scope element.
            for (auto* scopeElement = element.previousElementSibling(); scopeElement; scopeElement = scopeElement->previousElementSibling())
                invalidateScopeElementChildren(*scopeElement);
            return;
        }
        if (matchElement.relation == Relation::Ancestor && hasRelation == HasRelation::IndirectSibling) {
            // :has(~ .changed) .subject
            for (auto* scopeElement = element.previousElementSibling(); scopeElement; scopeElement = scopeElement->previousElementSibling())
                invalidateScopeElementDescendants(*scopeElement);
            return;
        }
        // FIXME: SiblingChild and SiblingDescendant cases (e.g. :has(~ .other > .changed)) need
        // additional info beyond matchElement to identify the :has() scope element correctly when
        // the entry is for a non-rightmost compound in the :has() argument chain.
        // Remaining non-subject :has() cases fall back to full document traversal.

        SelectorMatchingState selectorMatchingState;
        invalidateStyleForDescendants(*element.document().documentElement(), &selectorMatchingState);
        return;
    }

    // :has() in subject position.
    switch (hasRelation) {
    case HasRelation::Child:
        // :has(> .changed)
        if (auto* parent = element.parentElement())
            invalidateIfNeeded(*parent, nullptr);
        break;
    case HasRelation::Descendant: {
        // :has(.changed)
        GCRootedVector<Element*, 16> ancestors;
        for (auto* parent = element.parentElement(); parent; parent = parent->parentElement())
            ancestors.append(parent);

        SelectorMatchingState selectorMatchingState;
        selectorMatchingState.selectorFilter.parentStackReserveInitialCapacity(ancestors.size());
        for (auto* ancestor : ancestors | std::views::reverse) {
            invalidateIfNeeded(*ancestor, &selectorMatchingState);
            selectorMatchingState.selectorFilter.pushParent(ancestor);
        }
        break;
    }
    case HasRelation::HostDescendant: {
        // :host:has(...) — has-bearer is the changed element's shadow host.
        if (auto* shadowRoot = element.containingShadowRoot()) {
            if (auto* host = shadowRoot->host())
                invalidateIfNeeded(*host, nullptr);
        }
        break;
    }
    case HasRelation::DirectSibling:
        // :has(+ .changed)
        if (auto* sibling = element.previousElementSibling())
            invalidateIfNeeded(*sibling, nullptr);
        break;
    case HasRelation::IndirectSibling: {
        // :has(~ .changed)
        SelectorMatchingState selectorMatchingState;
        if (auto* parent = element.parentElement())
            selectorMatchingState.selectorFilter.pushParentInitializingIfNeeded(*parent);
        for (auto* sibling = element.previousElementSibling(); sibling; sibling = sibling->previousElementSibling())
            invalidateIfNeeded(*sibling, &selectorMatchingState);
        break;
    }
    case HasRelation::SiblingChild:
    case HasRelation::SiblingDescendant: {
        // :has(~ .a .changed) or :has(~ .a > .changed)
        GCRootedVector<Element*, 16> elementAndAncestors;
        elementAndAncestors.append(&element);
        for (auto* parent = element.parentElement(); parent; parent = parent->parentElement())
            elementAndAncestors.append(parent);

        SelectorMatchingState selectorMatchingState;
        selectorMatchingState.selectorFilter.parentStackReserveInitialCapacity(elementAndAncestors.size());
        for (auto* elementOrAncestor : elementAndAncestors | std::views::reverse) {
            for (auto* sibling = elementOrAncestor->previousElementSibling(); sibling; sibling = sibling->previousElementSibling())
                invalidateIfNeeded(*sibling, &selectorMatchingState);
            selectorMatchingState.selectorFilter.pushParent(elementOrAncestor);
        }
        break;
    }
    default:
        ASSERT_NOT_REACHED();
        break;
    }
}

void Invalidator::invalidateShadowParts(ShadowRoot& shadowRoot)
{
    if (shadowRoot.mode() == ShadowRootMode::UserAgent)
        return;

    for (auto& descendant : descendantsOfType<Element>(shadowRoot)) {
        // FIXME: We could only invalidate part names that actually show up in rules.
        if (!descendant.partNames().isEmpty())
            descendant.invalidateStyle();

        auto* nestedShadowRoot = descendant.shadowRoot();
        if (nestedShadowRoot && !nestedShadowRoot->partMappings().isEmpty())
            invalidateShadowParts(*nestedShadowRoot);
    }
}

void Invalidator::invalidateUserAgentParts(ShadowRoot& shadowRoot)
{
    if (shadowRoot.mode() != ShadowRootMode::UserAgent)
        return;

    for (auto& descendant : descendantsOfType<Element>(shadowRoot)) {
        auto& part = descendant.userAgentPart();
        if (!part)
            continue;
        for (auto& ruleSet : m_ruleSets) {
            if (ruleSet.ruleSet->userAgentPartRules(part))
                descendant.invalidateStyle();
        }
    }
}

void Invalidator::invalidateInShadowTreeIfNeeded(Element& element)
{
    auto* shadowRoot = element.shadowRoot();
    if (!shadowRoot)
        return;

    if (m_ruleInformation.hasUserAgentPartRules)
        invalidateUserAgentParts(*shadowRoot);

    if (m_ruleInformation.hasHostPseudoClassRulesMatchingInShadowTree) {
        for (auto& child : childrenOfType<Element>(*shadowRoot)) {
            SelectorMatchingState selectorMatchingState;
            invalidateStyleForTree(child, &selectorMatchingState);
        }
    }

#if ENABLE(VIDEO)
    if (m_ruleInformation.hasCuePseudoElementRules && element.isMediaElement())
        element.invalidateStyleForSubtree();
#endif

    // FIXME: More fine-grained invalidation for ::part()
    if (m_ruleInformation.hasPartPseudoElementRules)
        invalidateShadowParts(*shadowRoot);
}

void Invalidator::addToMatchElementRuleSets(Invalidator::MatchElementRuleSets& matchElementRuleSets, const InvalidationRuleSet& invalidationRuleSet)
{
    matchElementRuleSets.ensure(invalidationRuleSet.matchElement, [] {
        return InvalidationRuleSetVector { };
    }).iterator->value.append({ invalidationRuleSet.ruleSet.copyRef(), IsNegation::No, invalidationRuleSet.scopeSelector });
}

void Invalidator::addToMatchElementRuleSets(Invalidator::MatchElementRuleSets& beforeChange, Invalidator::MatchElementRuleSets& afterChange, const InvalidationRuleSet& invalidationRuleSet, MatchChange matchChange)
{
    bool invalidatesBoth = matchChange == MatchChange::StartsOrStops || needsInvalidationBeforeAndAfterChange(invalidationRuleSet.matchElement.relation);
    bool stopsMatching = (matchChange == MatchChange::Stops) != (invalidationRuleSet.isNegation == IsNegation::Yes);
    if (invalidatesBoth || stopsMatching)
        addToMatchElementRuleSets(beforeChange, invalidationRuleSet);
    if (invalidatesBoth || !stopsMatching)
        addToMatchElementRuleSets(afterChange, invalidationRuleSet);
}

void Invalidator::addToMatchElementRuleSetsRespectingNegation(Invalidator::MatchElementRuleSets& matchElementRuleSets, const InvalidationRuleSet& invalidationRuleSet)
{
    matchElementRuleSets.ensure(invalidationRuleSet.matchElement, [] {
        return InvalidationRuleSetVector { };
    }).iterator->value.append({ invalidationRuleSet.ruleSet.copyRef(), invalidationRuleSet.isNegation, invalidationRuleSet.scopeSelector });
}

void Invalidator::invalidateWithMatchElementRuleSets(Element& element, const MatchElementRuleSets& matchElementRuleSets)
{
    SetForScope isInvalidating(element.styleResolver().ruleSets().isInvalidatingStyleWithRuleSets(), true);

    for (auto& matchElementAndRuleSet : matchElementRuleSets) {
        Invalidator invalidator(matchElementAndRuleSet.value);
        invalidator.invalidateStyleWithMatchElement(element, matchElementAndRuleSet.key);
        element.document().incrementStyleInvalidationTraversalCountForTesting(invalidator.m_elementTraversalCount);
    }
}

void Invalidator::invalidateAllStyle(Scope& scope)
{
    if (auto* shadowRoot = scope.shadowRoot()) {
        for (auto& shadowChild : childrenOfType<Element>(*shadowRoot))
            shadowChild.invalidateStyleForSubtree();
        invalidateHostAndSlottedStyleIfNeeded(*shadowRoot);
        return;
    }

    scope.document().scheduleFullStyleRebuild();
}

void Invalidator::invalidateHostAndSlottedStyleIfNeeded(ShadowRoot& shadowRoot)
{
    auto* host = shadowRoot.host();
    if (!host)
        return;

    RefPtr resolver = shadowRoot.styleScope().resolverIfExists();

    if (!resolver || resolver->ruleSets().hasMatchingUserOrAuthorStyle([](auto& style) { return style.hasRulesMatchingShadowHost(); }))
        host->invalidateStyle();

    if (!resolver || resolver->ruleSets().hasMatchingUserOrAuthorStyle([] (auto& style) { return !style.slottedPseudoElementRules().isEmpty(); })) {
        for (auto& shadowChild : childrenOfType<Element>(*host))
            shadowChild.invalidateStyle();
    }
}

}
