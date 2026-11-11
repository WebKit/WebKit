/*
 * Copyright (C) 1999 Lars Knoll (knoll@kde.org)
 *           (C) 2004-2005 Allan Sandfeld Jensen (kde@carewolf.com)
 * Copyright (C) 2006, 2007 Nicholas Shanks (webkit@nickshanks.com)
 * Copyright (C) 2005-2012, 2014 Apple Inc. All rights reserved.
 * Copyright (C) 2007 Alexey Proskuryakov <ap@webkit.org>
 * Copyright (C) 2007, 2008 Eric Seidel <eric@webkit.org>
 * Copyright (C) 2008, 2009 Torch Mobile Inc. All rights reserved. (http://www.torchmobile.com/)
 * Copyright (c) 2011, Code Aurora Forum. All rights reserved.
 * Copyright (C) Research In Motion Limited 2011. All rights reserved.
 * Copyright (C) 2012 Google Inc. All rights reserved.
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Library General Public
 * License as published by the Free Software Foundation; either
 * version 2 of the License, or (at your option) any later version.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Library General Public License for more details.
 *
 * You should have received a copy of the GNU Library General Public License
 * along with this library; see the file COPYING.LIB.  If not, write to
 * the Free Software Foundation, Inc., 51 Franklin Street, Fifth Floor,
 * Boston, MA 02110-1301, USA.
 */

#include "config.h"
#include "RuleFeature.h"

#include "CSSSelector.h"
#include "CSSSelectorList.h"
#include "CSSSelectorParser.h"
#include "HTMLNames.h"
#include "RuleSet.h"
#include "StyleProperties.h"
#include "StylePropertiesInlines.h"
#include "StyleRule.h"
#include <wtf/MainThread.h>

namespace WebCore::Style {

NODELETE static bool isSiblingOrSubject(MatchElement::Relation relation)
{
    switch (relation) {
    case MatchElement::Relation::Subject:
    case MatchElement::Relation::IndirectSibling:
    case MatchElement::Relation::DirectSibling:
    case MatchElement::Relation::AnySibling:
    case MatchElement::Relation::Host:
    case MatchElement::Relation::HostChild:
        return true;
    case MatchElement::Relation::Parent:
    case MatchElement::Relation::Ancestor:
    case MatchElement::Relation::ParentSibling:
    case MatchElement::Relation::AncestorSibling:
    case MatchElement::Relation::ParentAnySibling:
    case MatchElement::Relation::AncestorAnySibling:
        return false;
    }
    ASSERT_NOT_REACHED();
    return false;
}

bool needsInvalidationBeforeAndAfterChange(MatchElement::Relation relation)
{
    switch (relation) {
    case MatchElement::Relation::AnySibling:
    case MatchElement::Relation::ParentAnySibling:
    case MatchElement::Relation::AncestorAnySibling:
        return true;
    case MatchElement::Relation::Subject:
    case MatchElement::Relation::Parent:
    case MatchElement::Relation::Ancestor:
    case MatchElement::Relation::DirectSibling:
    case MatchElement::Relation::IndirectSibling:
    case MatchElement::Relation::ParentSibling:
    case MatchElement::Relation::AncestorSibling:
    case MatchElement::Relation::Host:
    case MatchElement::Relation::HostChild:
        return false;
    }
    ASSERT_NOT_REACHED();
    return false;
}

RuleAndSelector::RuleAndSelector(const RuleData& ruleData)
    : styleRule(&ruleData.styleRule())
    , selectorIndex(ruleData.selectorIndex())
    , selectorListIndex(ruleData.selectorListIndex())
{
    ASSERT(selectorIndex == ruleData.selectorIndex());
    ASSERT(selectorListIndex == ruleData.selectorListIndex());
}

const CSSSelector& RuleAndSelector::selector() const
{
    return styleRule->selectorList().selectorAt(selectorIndex);
}

Ref<RuleFeatureSelectors> RuleFeatureSelectors::create(CSSSelectorList&& invalidationSelector, CSSSelectorList&& scopeSelector)
{
    return adoptRef(*new RuleFeatureSelectors(WTF::move(invalidationSelector), WTF::move(scopeSelector)));
}

RuleFeatureSelectors::RuleFeatureSelectors(CSSSelectorList&& invalidationSelector, CSSSelectorList&& scopeSelector)
    : invalidationSelector(WTF::move(invalidationSelector))
    , scopeSelector(WTF::move(scopeSelector))
{
}

RuleFeature::RuleFeature(const RuleData& ruleData, MatchElement matchElement, IsNegation isNegation, CSSSelectorList&& invalidationSelector, CSSSelectorList&& scopeSelector)
    : RuleAndSelector(ruleData)
    , matchElement(matchElement)
    , isNegation(isNegation)
    , m_selectors([&] -> Selectors {
        // The accessors return a single complex selector.
        ASSERT(invalidationSelector.size() <= 1);
        ASSERT(scopeSelector.size() <= 1);

        if (!invalidationSelector.isEmpty() && !scopeSelector.isEmpty())
            return RuleFeatureSelectors::create(WTF::move(invalidationSelector), WTF::move(scopeSelector));
        if (!invalidationSelector.isEmpty())
            return RuleFeatureInvalidationSelector { WTF::move(invalidationSelector) };
        if (!scopeSelector.isEmpty())
            return RuleFeatureScopeSelector { WTF::move(scopeSelector) };
        return std::monostate { };
    }())
{
}

// CompactVariant::switchOn() passes alternatives decoded into a temporary so only the heap allocated selectors may be referenced.
const CSSSelector* RuleFeature::invalidationSelector() const
{
    return WTF::switchOn(m_selectors,
        [](const RuleFeatureInvalidationSelector& selector) -> const CSSSelector* {
            return &selector.selectorList.first();
        },
        [](const Ref<const RuleFeatureSelectors>& selectors) -> const CSSSelector* {
            return &selectors->invalidationSelector.first();
        },
        [](const auto&) -> const CSSSelector* {
            return nullptr;
        });
}

const CSSSelector* RuleFeature::scopeSelector() const
{
    return WTF::switchOn(m_selectors,
        [](const RuleFeatureScopeSelector& selector) -> const CSSSelector* {
            return &selector.selectorList.first();
        },
        [](const Ref<const RuleFeatureSelectors>& selectors) -> const CSSSelector* {
            return &selectors->scopeSelector.first();
        },
        [](const auto&) -> const CSSSelector* {
            return nullptr;
        });
}

SelectorDeduplicationKey::SelectorDeduplicationKey(const CSSSelector& selector)
    : selector(&selector)
{
    Hasher hasher;
    addComplexSelector(hasher, selector, ComplexSelectorsEqualMode::IgnoreNonElementBackedPseudoElements);
    cachedHash = hasher.hash();
}

bool SelectorDeduplicationKey::operator==(const SelectorDeduplicationKey& other) const
{
    // Selectors like '.foo' and '.foo::before' are equal for invalidation as they both invalidate the generating element.
    return complexSelectorsEqual(*selector, *other.selector, ComplexSelectorsEqualMode::IgnoreNonElementBackedPseudoElements);
}

static MatchElement::Relation computeNextRelation(MatchElement::Relation relation, CSSSelector::Relation selectorRelation)
{
    if (isSiblingOrSubject(relation)) {
        switch (selectorRelation) {
        case CSSSelector::Relation::Subselector:
            return relation;
        case CSSSelector::Relation::DescendantSpace:
            return MatchElement::Relation::Ancestor;
        case CSSSelector::Relation::Child:
            return MatchElement::Relation::Parent;
        case CSSSelector::Relation::IndirectAdjacent:
            if (relation == MatchElement::Relation::AnySibling)
                return MatchElement::Relation::AnySibling;
            return MatchElement::Relation::IndirectSibling;
        case CSSSelector::Relation::DirectAdjacent:
            if (relation == MatchElement::Relation::AnySibling)
                return MatchElement::Relation::AnySibling;
            return relation == MatchElement::Relation::Subject ? MatchElement::Relation::DirectSibling : MatchElement::Relation::IndirectSibling;
        case CSSSelector::Relation::ShadowDescendant:
        case CSSSelector::Relation::ShadowPartDescendant:
            return MatchElement::Relation::Host;
        case CSSSelector::Relation::ShadowSlotted:
            return MatchElement::Relation::HostChild;
        };
    }
    switch (selectorRelation) {
    case CSSSelector::Relation::Subselector:
        return relation;
    case CSSSelector::Relation::DescendantSpace:
    case CSSSelector::Relation::Child:
        return MatchElement::Relation::Ancestor;
    case CSSSelector::Relation::IndirectAdjacent:
    case CSSSelector::Relation::DirectAdjacent:
        return relation == MatchElement::Relation::Parent ? MatchElement::Relation::ParentSibling : MatchElement::Relation::AncestorSibling;
    case CSSSelector::Relation::ShadowDescendant:
    case CSSSelector::Relation::ShadowPartDescendant:
        return MatchElement::Relation::Host;
    case CSSSelector::Relation::ShadowSlotted:
        return MatchElement::Relation::HostChild;
    };
    ASSERT_NOT_REACHED();
    return relation;
};

NODELETE static MatchElement::HasRelation toHasRelation(MatchElement::Relation relation)
{
    switch (relation) {
    case MatchElement::Relation::Parent:
        return MatchElement::HasRelation::Child;
    case MatchElement::Relation::Ancestor:
        return MatchElement::HasRelation::Descendant;
    case MatchElement::Relation::DirectSibling:
        return MatchElement::HasRelation::DirectSibling;
    case MatchElement::Relation::IndirectSibling:
    case MatchElement::Relation::AnySibling:
        return MatchElement::HasRelation::IndirectSibling;
    case MatchElement::Relation::ParentSibling:
        return MatchElement::HasRelation::SiblingChild;
    case MatchElement::Relation::AncestorSibling:
    case MatchElement::Relation::ParentAnySibling:
    case MatchElement::Relation::AncestorAnySibling:
        return MatchElement::HasRelation::SiblingDescendant;
    case MatchElement::Relation::Subject:
    case MatchElement::Relation::Host:
    case MatchElement::Relation::HostChild:
        ASSERT_NOT_REACHED();
        return MatchElement::HasRelation::Child;
    }
    ASSERT_NOT_REACHED();
    return MatchElement::HasRelation::Child;
}

MatchElement::HasRelation computeHasArgumentRelation(const CSSSelector& hasSelector)
{
    auto relation = MatchElement::Relation::Subject;
    for (auto* simpleSelector = &hasSelector; simpleSelector->precedingInComplexSelector(); simpleSelector = simpleSelector->precedingInComplexSelector())
        relation = computeNextRelation(relation, simpleSelector->relation());
    return toHasRelation(relation);
}

NODELETE static bool isSiblingCombinator(CSSSelector::Relation relation)
{
    return relation == CSSSelector::Relation::DirectAdjacent || relation == CSSSelector::Relation::IndirectAdjacent;
}

NODELETE static bool compoundContainsHostPseudoClass(const CSSSelector& anySimpleInCompound)
{
    for (auto* simple = anySimpleInCompound.leftmostInCompound(); simple; simple = simple->followingInCompound()) {
        if (simple->match() == CSSSelector::Match::PseudoClass && simple->isHostPseudoClass())
            return true;
    }
    return false;
}

static MatchElement computeSubSelectorMatchElement(MatchElement matchElement, const CSSSelector& selector, const CSSSelector& childSelector)
{
    if (selector.match() == CSSSelector::Match::PseudoClass) {
        auto type = selector.pseudoClass();
        // For :nth-child(n of .some-subselector) where an element change may affect other elements similar to sibling combinators.
        if (type == CSSSelector::PseudoClass::NthChild || type == CSSSelector::PseudoClass::NthLastChild) {
            if (matchElement.relation == MatchElement::Relation::Parent)
                return { MatchElement::Relation::ParentAnySibling, matchElement.hasRelation };
            if (matchElement.relation == MatchElement::Relation::Ancestor)
                return { MatchElement::Relation::AncestorAnySibling, matchElement.hasRelation };
            return { MatchElement::Relation::AnySibling, matchElement.hasRelation };
        }

        // Similarly for :host(). Inside :has(), the has-bearer is the host or in its shadow tree, so the :has() relation doesn't apply.
        if (type == CSSSelector::PseudoClass::Host)
            return { MatchElement::Relation::Host, { } };

        if (type == CSSSelector::PseudoClass::Has) {
            auto hasArgumentRelation = computeHasArgumentRelation(childSelector);
            // :host:has(...) — has-bearer is the shadow host. Collapse Child/Descendant to
            // HostDescendant so the invalidator can cross the shadow boundary upward.
            // Sibling relations are kept as-is (the host has no shadow-tree siblings, so
            // these will simply not match at runtime).
            if (compoundContainsHostPseudoClass(selector)) {
                if (hasArgumentRelation == MatchElement::HasRelation::Child || hasArgumentRelation == MatchElement::HasRelation::Descendant)
                    hasArgumentRelation = MatchElement::HasRelation::HostDescendant;
            }
            return { matchElement.relation, hasArgumentRelation };
        }
    }
    if (selector.match() == CSSSelector::Match::PseudoElement) {
        // Similarly for ::slotted().
        if (selector.pseudoElement() == CSSSelector::PseudoElement::Slotted)
            return { MatchElement::Relation::Host, matchElement.hasRelation };
    }

    return matchElement;
}

// Returns true if a combinator inside :is()/:not() within :has() can match elements outside the
// :has() scope. We use this to decide if a nested entry can be associated with a scope selector
// to bound invalidation traversal.
NODELETE static bool isHasScopeBreakingCombinator(CSSSelector::Relation relation, MatchElement::HasRelation hasRelation)
{
    if (relation == CSSSelector::Relation::DescendantSpace)
        return true;
    if (relation == CSSSelector::Relation::Child)
        return hasRelation != MatchElement::HasRelation::Child;
    if (isSiblingCombinator(relation)) {
        switch (hasRelation) {
        case MatchElement::HasRelation::DirectSibling:
        case MatchElement::HasRelation::IndirectSibling:
            return true;
        case MatchElement::HasRelation::Child:
        case MatchElement::HasRelation::Descendant:
        case MatchElement::HasRelation::SiblingChild:
        case MatchElement::HasRelation::SiblingDescendant:
        case MatchElement::HasRelation::HostDescendant:
            return false;
        }
    }
    return false;
}

struct RuleFeatureSet::RecursiveCollectionContext {
    MatchElement matchElement { MatchElement::Relation::Subject, { } };
    IsNegation isNegation { IsNegation::No };
    Vector<const CSSSelector*> outerCompoundSelectors { };
    const CSSSelector* hasPseudoClass { nullptr };
    bool isNestedInLogicalCombination { false };
    bool crossedScopeBreakingCombinator { false };
    // Set when :has() sits in a non-subject compound of an enclosing :is()/:not() argument,
    // e.g. `A:is(:has(X) C)`. The has-bearer is then ancestral to the :is() subject rather
    // than the :is() subject itself, so the has-bearer can be anywhere relative to elements
    // matching :has() arg simples — invariant "has-bearer is an ancestor of changed element"
    // does not hold. Treat as scope-breaking.
    bool hasInNonSubjectCompoundOfLogical { false };
    bool changedElementCanBeSubject { false };
};

void RuleFeatureSet::collectFeaturesFromSelector(SelectorFeatures& selectorFeatures, const CSSSelector& selector, MatchElement matchElement)
{
    recursivelyCollectFeaturesFromSelector(selectorFeatures, selector, { matchElement });
}

void RuleFeatureSet::recursivelyCollectFeaturesFromSelector(SelectorFeatures& selectorFeatures, const CSSSelector& firstSelector, const RecursiveCollectionContext& context)
{
    auto matchElement = context.matchElement;
    const CSSSelector* selector = &firstSelector;
    bool isRightmostCompound = true;
    bool crossedScopeBreakingCombinator = context.crossedScopeBreakingCombinator;
    // Tracks whether this walk has crossed any non-Subselector relation. Used at :has() entry
    // to detect whether :has() sits in the subject compound of an enclosing :is()/:not()
    // argument (no crossing → subject compound; crossed → non-subject/ancestor compound).
    bool crossedCombinator = false;

    // Scope selector for :has() features. Inside nested :is()/:not() we can only bound with
    // outer compound peers if we haven't crossed a combinator that reaches outside the :has()
    // scope (e.g. descendant inside :is, or sibling inside :is when :has() itself is in
    // sibling/subject position). Otherwise the matched element may be outside the scope subtree.
    auto scopeSourcesForHasPseudo = [&] -> Vector<const CSSSelector*> {
        if (context.hasInNonSubjectCompoundOfLogical)
            return { };
        if (context.isNestedInLogicalCombination && crossedScopeBreakingCombinator)
            return { };
        auto result = context.outerCompoundSelectors;
        result.append(context.hasPseudoClass);
        return result;
    };

    // Scope selector for non-:has()-pseudo features (class/id/attribute/pseudo-class). Bounds
    // the ancestor walk performed by Invalidator's Ancestor+Descendant :has() path when such
    // a feature is toggled on an existing element inside a :has() argument. Emit only when
    // the has-bearer is guaranteed to be an ancestor of the element matching the feature
    // (i.e., scope-breaking flags are clear).
    auto scopeSourcesForFeature = [&] -> Vector<const CSSSelector*> {
        if (!context.hasPseudoClass)
            return { };
        return scopeSourcesForHasPseudo();
    };

    // When walking a :has() argument chain, emit hasPseudoClasses entries for compounds
    // at sibling combinator boundaries or containing positional pseudo-classes.
    // Child mutations can break sibling adjacency and change positional matching,
    // so ChildChangeInvalidation needs entries keyed on these compounds.
    // At the direct :has() argument level, also emit for the rightmost compound.
    // Inside nested :is()/:not(), only emit at sibling/positional boundaries to avoid excessive entries.
    auto collectHasPseudoClassFeatureIfNeeded = [&] {
        if (!context.hasPseudoClass || selector->match() == CSSSelector::Match::HasScope)
            return;
        if (!isRightmostCompound || context.isNestedInLogicalCombination) {
            auto compoundIsAffectedByChildMutation = [&] {
                if (isSiblingCombinator(selector->relation()))
                    return true;
                for (auto* simple = selector; simple; simple = simple->followingInCompound()) {
                    if (simple->match() == CSSSelector::Match::PseudoClass && pseudoClassIsRelativeToSiblings(simple->pseudoClass()))
                        return true;
                }
                return false;
            };
            if (!compoundIsAffectedByChildMutation())
                return;
        }
        selectorFeatures.hasPseudoClasses.append({ selector, matchElement, context.isNegation, scopeSourcesForHasPseudo() });
    };

    while (true) {
        if (selector->match() == CSSSelector::Match::Id) {
            idsInRules.add(selector->value());
            if (matchElement.relation == MatchElement::Relation::Parent || matchElement.relation == MatchElement::Relation::Ancestor)
                idsMatchingAncestorsInRules.add(selector->value());
            else if (matchElement.hasRelation || matchElement.relation != MatchElement::Relation::Subject)
                selectorFeatures.ids.append({ selector, matchElement, context.isNegation, scopeSourcesForFeature() });
        } else if (selector->match() == CSSSelector::Match::Class || selector->match() == CSSSelector::Match::ClassPrefix || selector->isEquivalentToClassSelector()) {
            selectorFeatures.classes.append({ selector, matchElement, context.isNegation, scopeSourcesForFeature() });
            if (context.changedElementCanBeSubject)
                classesAffectingHost.add(selector->value());
            if (selector->match() == CSSSelector::Match::ClassPrefix)
                hasClassPrefixRules = true;
        } else if (selector->isAttributeSelector()) {
            attributeLowercaseLocalNamesInRules.add(selector->attribute().localNameLowercase());
            attributeLocalNamesInRules.add(selector->attribute().localName());
            selectorFeatures.attributes.append({ selector, matchElement, context.isNegation, scopeSourcesForFeature() });
            if (context.changedElementCanBeSubject)
                attributesAffectingHost.add(selector->attribute().localNameLowercase());
        } else if (selector->match() == CSSSelector::Match::PseudoElement) {
            // Don't put anything here as selectors that differ by pseudo-element only are collected only once.
            // Pseudo-elements are handled in collectPseudoElementFeatures.
        } else if (selector->match() == CSSSelector::Match::PseudoClass) {
            bool isLogicalCombination = isLogicalCombinationPseudoClass(selector->pseudoClass());
            if (!isLogicalCombination) {
                selectorFeatures.pseudoClasses.append({ selector, matchElement, context.isNegation, scopeSourcesForFeature() });
                if (context.changedElementCanBeSubject)
                    pseudoClassesAffectingHost.add(selector->pseudoClass());
            }
        }

        collectHasPseudoClassFeatureIfNeeded();

        if (const CSSSelectorList* selectorList = selector->selectorList()) {
            auto subSelectorIsNegation = context.isNegation;
            if (selector->match() == CSSSelector::Match::PseudoClass && selector->pseudoClass() == CSSSelector::PseudoClass::Not)
                subSelectorIsNegation = context.isNegation == IsNegation::No ? IsNegation::Yes : IsNegation::No;

            for (auto& subSelector : *selectorList) {
                auto subResult = computeSubSelectorMatchElement(matchElement, *selector, subSelector);

                RecursiveCollectionContext subContext { subResult, subSelectorIsNegation, context.outerCompoundSelectors, context.hasPseudoClass, context.isNestedInLogicalCombination, crossedScopeBreakingCombinator, context.hasInNonSubjectCompoundOfLogical, context.changedElementCanBeSubject };

                // When entering a logical combination (not :has() itself), record the outer compound
                // so nested :has() can use it for scope selector extraction. Only do this for
                // :is()/:not() appearing outside :has(); :is()/:not() inside a :has() argument
                // describes descendants of the has-bearer, not ancestors, and must not be merged
                // into the scope compound.
                if (selector->match() == CSSSelector::Match::PseudoClass && isLogicalCombinationPseudoClass(selector->pseudoClass()) && selector->pseudoClass() != CSSSelector::PseudoClass::Has) {
                    if (subContext.hasPseudoClass)
                        subContext.isNestedInLogicalCombination = true;
                    else
                        subContext.outerCompoundSelectors.append(selector);
                }

                if (selector->isHasPseudoClass()) {
                    subContext.hasPseudoClass = selector;
                    subContext.changedElementCanBeSubject = false;
                    // If :has() is inside a :is()/:not() argument and the walk has crossed a
                    // combinator before reaching :has(), :has() sits in an ancestor compound
                    // of that argument's subject. The has-bearer is then ancestral to the
                    // :is() subject and outerCompoundSelectors no longer constrain it.
                    if (!context.outerCompoundSelectors.isEmpty() && crossedCombinator)
                        subContext.hasInNonSubjectCompoundOfLogical = true;
                }

                // As in computeSubSelectorMatchElement(), the :has() context doesn't apply inside :host().
                // The host is only the subject in the subject compound or as the has-bearer of :host:has().
                if (selector->isHostPseudoClass()) {
                    subContext.changedElementCanBeSubject = context.hasPseudoClass ? matchElement.hasRelation == MatchElement::HasRelation::HostDescendant : matchElement.relation == MatchElement::Relation::Subject;
                    subContext.hasPseudoClass = nullptr;
                }
                if (selector->match() == CSSSelector::Match::PseudoElement && selector->pseudoElement() == CSSSelector::PseudoElement::Slotted)
                    subContext.changedElementCanBeSubject = true;

                recursivelyCollectFeaturesFromSelector(selectorFeatures, subSelector, subContext);
            }
        }

        if (!selector->precedingInComplexSelector())
            break;

        auto relation = selector->relation();
        isRightmostCompound = false;
        if (relation != CSSSelector::Relation::Subselector)
            crossedCombinator = true;

        if (context.isNestedInLogicalCombination && matchElement.hasRelation && isHasScopeBreakingCombinator(relation, *matchElement.hasRelation))
            crossedScopeBreakingCombinator = true;

        matchElement.relation = computeNextRelation(matchElement.relation, relation);

        selector = selector->precedingInComplexSelector();
    };
}

PseudoClassInvalidationKey makePseudoClassInvalidationKey(CSSSelector::PseudoClass pseudoClass, InvalidationKeyType keyType, const AtomString& keyString)
{
    ASSERT(keyType != InvalidationKeyType::Universal || keyString == starAtom());
    return {
        std::to_underlying(pseudoClass),
        static_cast<uint8_t>(keyType),
        keyString
    };
};

bool unlikelyToHaveSelectorForAttribute(const AtomString& name)
{
    return name == HTMLNames::classAttr->localName() || name == HTMLNames::idAttr->localName() || name == HTMLNames::styleAttr->localName();
}

static PseudoClassInvalidationKey makePseudoClassInvalidationKey(CSSSelector::PseudoClass pseudoClass, const CSSSelector& selector)
{
    if (pseudoClass == CSSSelector::PseudoClass::State)
        return makePseudoClassInvalidationKey(pseudoClass, InvalidationKeyType::Argument, selector.argument());

    AtomString attributeName;
    AtomString className;
    AtomString tagName;
    for (auto* simpleSelector = selector.leftmostInCompound(); simpleSelector; simpleSelector = simpleSelector->followingInCompound()) {
        if (simpleSelector->match() == CSSSelector::Match::Id)
            return makePseudoClassInvalidationKey(pseudoClass, InvalidationKeyType::Id, simpleSelector->value());

        if ((simpleSelector->match() == CSSSelector::Match::Class || simpleSelector->isEquivalentToClassSelector()) && className.isNull())
            className = simpleSelector->value();

        if (simpleSelector->match() == CSSSelector::Match::Tag)
            tagName = simpleSelector->tagLowercaseLocalName();

        if (simpleSelector->isAttributeSelector() && !simpleSelector->isEquivalentToClassSelector() && !unlikelyToHaveSelectorForAttribute(simpleSelector->attribute().localNameLowercase()))
            attributeName = simpleSelector->attribute().localNameLowercase();
    }
    if (!attributeName.isEmpty())
        return makePseudoClassInvalidationKey(pseudoClass, InvalidationKeyType::Attribute, attributeName);

    if (!className.isEmpty())
        return makePseudoClassInvalidationKey(pseudoClass, InvalidationKeyType::Class, className);

    if (!tagName.isEmpty() && tagName != starAtom())
        return makePseudoClassInvalidationKey(pseudoClass, InvalidationKeyType::Tag, tagName);

    return makePseudoClassInvalidationKey(pseudoClass, InvalidationKeyType::Universal);
};

void RuleFeatureSet::collectFeatures(CollectionContext& collectionContext, const RuleData& ruleData, const Vector<Ref<const StyleRuleScope>>& scopeRules)
{
    RELEASE_ASSERT(isMainThread());

    // Empty rules don't affect style so we never need to invalidate for them.
    if (ruleData.styleRule().properties().isEmpty())
        return;

    SelectorFeatures selectorFeatures;

    auto& selector = ruleData.selector();
    bool firstSeen = collectionContext.selectorDeduplicationSet.add({ selector }).isNewEntry;
    if (firstSeen)
        collectFeaturesFromSelector(selectorFeatures, selector);

    if (ruleData.canMatchPseudoElement())
        collectPseudoElementFeatures(ruleData);

    for (auto& scopeRule : scopeRules) {
        auto collectSelectorList = [&] (const auto& selectorList) {
            if (!selectorList.isEmpty()) {
                for (auto& subSelector : selectorList) {
                    collectFeaturesFromSelector(selectorFeatures, subSelector, { MatchElement::Relation::Ancestor, { } });
                    collectFeaturesFromSelector(selectorFeatures, subSelector, { MatchElement::Relation::Subject, { } });
                }
            }
        };
        collectSelectorList(scopeRule->scopeStart());
        collectSelectorList(scopeRule->scopeEnd());
    }

    if (ruleData.isStartingStyle() == IsStartingStyle::Yes)
        hasStartingStyleRules = true;

    auto addToVector = [&](auto& featureVector, auto&& featureToAdd) {
        featureVector.append(WTF::move(featureToAdd));
    };

    auto scopeSelectorFromSources = [](const Vector<const CSSSelector*>& scopeSources) {
        return scopeSources.isEmpty() ? CSSSelectorList { } : CSSSelectorParser::makeHasScopeSelector(scopeSources);
    };

    auto addToMap = [&](auto& map, auto& entries) {
        for (auto& entry : entries) {
            auto& [selector, matchElement, isNegation, scopeSources] = entry;
            auto& name = selector->value();

            auto& featureVector = *map.ensure(name, [] {
                return makeUnique<RuleFeatureVector>();
            }).iterator->value;

            addToVector(featureVector, RuleFeature {
                ruleData,
                matchElement,
                isNegation,
                { },
                scopeSelectorFromSources(scopeSources)
            });
        }
    };

    addToMap(idRules, selectorFeatures.ids);
    addToMap(classRules, selectorFeatures.classes);

    for (auto& entry : selectorFeatures.attributes) {
        auto& [selector, matchElement, isNegation, scopeSources] = entry;
        auto& featureVector = *attributeRules.ensure(selector->attribute().localNameLowercase(), [] {
            return makeUnique<RuleFeatureVector>();
        }).iterator->value;

        addToVector(featureVector, RuleFeature {
            ruleData,
            matchElement,
            isNegation,
            CSSSelectorList::makeCopyingSimpleSelector(*selector),
            scopeSelectorFromSources(scopeSources)
        });
    }

    for (auto& entry : selectorFeatures.pseudoClasses) {
        auto& [selector, matchElement, isNegation, scopeSources] = entry;
        auto& featureVector = *pseudoClassRules.ensure(makePseudoClassInvalidationKey(selector->pseudoClass(), *selector), [] {
            return makeUnique<Vector<RuleFeature>>();
        }).iterator->value;

        addToVector(featureVector, RuleFeature {
            ruleData,
            matchElement,
            isNegation,
            { },
            scopeSelectorFromSources(scopeSources)
        });

        pseudoClasses.add(selector->pseudoClass());
    }

    for (auto& entry : selectorFeatures.hasPseudoClasses) {
        auto& [selector, matchElement, isNegation, scopeSources] = entry;
        // The selector argument points to a selector inside :has() selector list instead of :has() itself.
        auto& featureVector = *hasPseudoClassRules.ensure(makePseudoClassInvalidationKey(CSSSelector::PseudoClass::Has, *selector), [] {
            return makeUnique<RuleFeatureVector>();
        }).iterator->value;

        addToVector(featureVector, RuleFeature {
            ruleData,
            matchElement,
            isNegation,
            CSSSelectorList::makeCopyingComplexSelector(*selector),
            scopeSources.isEmpty() ? CSSSelectorList { } : CSSSelectorParser::makeHasScopeSelector(scopeSources)
        });

        usesHasPseudoClass = true;
    }
}

void RuleFeatureSet::collectPseudoElementFeatures(const RuleData& ruleData)
{
    ASSERT(ruleData.canMatchPseudoElement());

    auto& selector = ruleData.selector();
    for (auto* simpleSelector = &selector; simpleSelector; simpleSelector = simpleSelector->followingInCompound()) {
        if (simpleSelector->match() != CSSSelector::Match::PseudoElement)
            continue;
        switch (simpleSelector->pseudoElement()) {
        case CSSSelector::PseudoElement::FirstLine:
            usesFirstLineRules = true;
            continue;
        case CSSSelector::PseudoElement::FirstLetter:
            usesFirstLetterRules = true;
            continue;
        default:
            continue;
        }
    }
}

void RuleFeatureSet::add(const RuleFeatureSet& other)
{
    RELEASE_ASSERT(isMainThread());

    idsInRules.addAll(other.idsInRules);
    idsMatchingAncestorsInRules.addAll(other.idsMatchingAncestorsInRules);
    attributeLowercaseLocalNamesInRules.addAll(other.attributeLowercaseLocalNamesInRules);
    attributeLocalNamesInRules.addAll(other.attributeLocalNamesInRules);

    auto addMap = [&](auto& map, auto& otherMap) {
        for (auto& keyValuePair : otherMap) {
            map.ensure(keyValuePair.key, [] {
                return makeUnique<std::decay_t<decltype(*keyValuePair.value)>>();
            }).iterator->value->appendVector(*keyValuePair.value);
        }
    };

    addMap(idRules, other.idRules);

    addMap(classRules, other.classRules);
    classesAffectingHost.addAll(other.classesAffectingHost);

    addMap(attributeRules, other.attributeRules);
    attributesAffectingHost.addAll(other.attributesAffectingHost);

    addMap(pseudoClassRules, other.pseudoClassRules);
    pseudoClassesAffectingHost.addAll(other.pseudoClassesAffectingHost);
    pseudoClasses.addAll(other.pseudoClasses);

    addMap(hasPseudoClassRules, other.hasPseudoClassRules);

    usesFirstLineRules = usesFirstLineRules || other.usesFirstLineRules;
    usesFirstLetterRules = usesFirstLetterRules || other.usesFirstLetterRules;
    hasStartingStyleRules = hasStartingStyleRules || other.hasStartingStyleRules;
    hasClassPrefixRules = hasClassPrefixRules || other.hasClassPrefixRules;
    usesHasPseudoClass = usesHasPseudoClass || other.usesHasPseudoClass;
}

void RuleFeatureSet::clear()
{
    RELEASE_ASSERT(isMainThread());

    idsInRules.clear();
    idsMatchingAncestorsInRules.clear();
    attributeLowercaseLocalNamesInRules.clear();
    attributeLocalNamesInRules.clear();
    idRules.clear();
    classRules.clear();
    hasPseudoClassRules.clear();
    classesAffectingHost.clear();
    attributeRules.clear();
    attributesAffectingHost.clear();
    pseudoClassRules.clear();
    pseudoClassesAffectingHost.clear();
    pseudoClasses.clear();
    usesFirstLineRules = false;
    usesFirstLetterRules = false;
    hasStartingStyleRules = false;
    hasClassPrefixRules = false;
}

void RuleFeatureSet::shrinkToFit()
{
    for (auto& rules : idRules.values())
        rules->shrinkToFit();
    for (auto& rules : classRules.values())
        rules->shrinkToFit();
    for (auto& rules : attributeRules.values())
        rules->shrinkToFit();
    for (auto& rules : pseudoClassRules.values())
        rules->shrinkToFit();
    for (auto& rules : hasPseudoClassRules.values())
        rules->shrinkToFit();
}

} // namespace WebCore::Style
