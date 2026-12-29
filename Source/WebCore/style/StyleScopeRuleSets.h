/*
 * Copyright (C) 1999 Lars Knoll (knoll@kde.org)
 * Copyright (C) 2003, 2004, 2005, 2006, 2007, 2008, 2009, 2010, 2011 Apple Inc. All rights reserved.
 * Copyright (C) 2013 Google Inc. All rights reserved.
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
 *
 */

#pragma once

#include "RuleFeature.h"
#include "RuleSet.h"
#include "UserAgentStyle.h"
#include <memory>
#include <wtf/HashMap.h>
#include <wtf/OptionSet.h>
#include <wtf/RefPtr.h>
#include <wtf/Vector.h>
#include <wtf/WeakRef.h>

namespace WebCore {

class CSSStyleSheet;

namespace MQ {
class MediaQueryEvaluator;
};

namespace Style {

enum class DeclarationOrigin : uint8_t;
class InspectorCSSOMWrappers;
class Resolver;

// Properties of a :has() argument used to limit sibling-combinator invalidation visits.
enum class HasArgumentProperty : uint8_t {
    // The argument depends on sibling order/position (a sibling combinator or a sibling-relative pseudo-class
    // anywhere). Order-insensitive arguments don't need sibling-combinator invalidation visits — the changed
    // element's own SelfOrDescendant traversal covers them — so they are skipped there to avoid re-walking the
    // bearer subtree on every mutation.
    OrderSensitive = 1 << 0,
    // The order-sensitivity is *purely* structural sibling combinators (+/~) with no positional or stateful
    // pseudo-classes (recursing into :is()/:where()/:not()). For these an element's match depends only on itself
    // and its preceding siblings, so the hasAlreadyMatchedAndMutationIsIrrelevant short-circuit can be applied on
    // sibling-combinator visits when the mutation is at the end of the element list.
    StructuralSibling = 1 << 1,
};

struct InvalidationRuleSet {
    RefPtr<RuleSet> ruleSet;
    // Invalidation selectors are used for attribute selector and :has() invalidation.
    // For attributes selectors it contains the simple selectors for fast testing of whether an attribute mutation may have an effect.
    // For :has() it contains the complex argument selectors for testing if adding or removing a node may affect :has() matching.
    // Otherwise the list is empty.
    CSSSelectorList invalidationSelectors;
    MatchElement matchElement;
    IsNegation isNegation;
    OptionSet<HasArgumentProperty> hasArgumentProperties;
    // Selector for the :has() scope element, used to bound invalidation traversal.
    //   - Specific selectors: strong scope.
    //   - Universal `*`: weak scope (bearer has no compound peer); scope element is still
    //     DOM-identifiable relative to a changed element.
    //   - Null: scope-breaking (nested :is()/:not() reaches outside the scope).
    RefPtr<const RefCountedCSSSelectorList> scopeSelector;
};

enum class SelectorsForStyleAttribute : uint8_t { None, SubjectPositionOnly, NonSubjectPosition };

class ScopeRuleSets {
public:
    ScopeRuleSets(Resolver&);
    ~ScopeRuleSets();

    bool isAuthorStyleDefined() const { return m_isAuthorStyleDefined; }
    RuleSet* userAgentMediaQueryStyle() const;
    NODELETE RuleSet* dynamicViewTransitionsStyle() const;
    RuleSet& authorStyle() const { return *m_authorStyle; }
    RuleSet* userStyle() const;
    RuleSet* quirkStyle() const;
    RuleSet* styleForDeclarationOrigin(DeclarationOrigin);

    const RuleFeatureSet& features() const LIFETIME_BOUND;

    const Vector<InvalidationRuleSet>* idInvalidationRuleSets(const AtomString&) const LIFETIME_BOUND;
    const Vector<InvalidationRuleSet>* classInvalidationRuleSets(const AtomString&) const LIFETIME_BOUND;
    const Vector<InvalidationRuleSet>* attributeInvalidationRuleSets(const AtomString&) const LIFETIME_BOUND;
    const Vector<InvalidationRuleSet>* pseudoClassInvalidationRuleSets(const PseudoClassInvalidationKey&) const LIFETIME_BOUND;
    const Vector<InvalidationRuleSet>* hasPseudoClassInvalidationRuleSets(const PseudoClassInvalidationKey&) const LIFETIME_BOUND;

    const HashSet<AtomString>& customPropertyNamesInStyleContainerQueries() const LIFETIME_BOUND;
    bool hasStyleContainerQueriesWithValues() const;

    SelectorsForStyleAttribute selectorsForStyleAttribute() const;

    void setUsesSharedUserStyle(bool b) { m_usesSharedUserStyle = b; }
    void initializeUserStyle();

    void resetAuthorStyle();
    void appendAuthorStyleSheets(std::span<const Ref<CSSStyleSheet>>, MQ::MediaQueryEvaluator*, Style::InspectorCSSOMWrappers&);

    void resetUserAgentMediaQueryStyle();

    NODELETE bool hasViewportDependentMediaQueries() const;
    NODELETE bool hasContainerQueries() const;
    NODELETE bool hasScopeRules() const;

    RefPtr<StyleRuleViewTransition> viewTransitionRule() const;

    std::optional<DynamicMediaQueryEvaluationChanges> evaluateDynamicMediaQueryRules(const MQ::MediaQueryEvaluator&);

    void setDynamicViewTransitionsStyle(RuleSet* ruleSet)
    {
        m_dynamicViewTransitionsStyle = ruleSet;
    }

    bool& isInvalidatingStyleWithRuleSets() LIFETIME_BOUND { return m_isInvalidatingStyleWithRuleSets; }

    bool hasMatchingUserOrAuthorStyle(NOESCAPE const WTF::Function<bool(RuleSet&)>&);

private:
    void collectFeatures() const;
    void collectRulesFromUserStyleSheets(const Vector<Ref<CSSStyleSheet>>&, RuleSet& userStyle, const MQ::MediaQueryEvaluator&);
    void updateUserAgentMediaQueryStyleIfNeeded() const;

    RefPtr<RuleSet> m_authorStyle;
    mutable RefPtr<RuleSet> m_userAgentMediaQueryStyle;
    mutable RefPtr<RuleSet> m_dynamicViewTransitionsStyle;
    RefPtr<RuleSet> m_userStyle;
    RefPtr<RuleSet> m_quirkStyle;

    const SingleThreadWeakRef<Resolver> m_styleResolver;
    mutable RuleFeatureSet m_features;
    mutable HashMap<AtomString, std::unique_ptr<Vector<InvalidationRuleSet>>> m_idInvalidationRuleSets;
    mutable HashMap<AtomString, std::unique_ptr<Vector<InvalidationRuleSet>>> m_classInvalidationRuleSets;
    mutable HashMap<AtomString, std::unique_ptr<Vector<InvalidationRuleSet>>> m_attributeInvalidationRuleSets;
    mutable HashMap<PseudoClassInvalidationKey, std::unique_ptr<Vector<InvalidationRuleSet>>> m_pseudoClassInvalidationRuleSets;
    mutable HashMap<PseudoClassInvalidationKey, std::unique_ptr<Vector<InvalidationRuleSet>>> m_hasPseudoClassInvalidationRuleSets;

    struct StyleContainerQueryFeatures {
        HashSet<AtomString> customPropertyNames;
        bool hasValues { false };
    };
    const StyleContainerQueryFeatures& styleContainerQueryFeatures() const LIFETIME_BOUND;
    mutable std::optional<StyleContainerQueryFeatures> m_styleContainerQueryFeatures;

    mutable std::optional<SelectorsForStyleAttribute> m_cachedSelectorsForStyleAttribute;

    mutable unsigned m_defaultStyleVersionOnFeatureCollection { 0 };
    mutable unsigned m_userAgentMediaQueryRuleCountOnUpdate { 0 };

    bool m_usesSharedUserStyle { false };
    bool m_isAuthorStyleDefined { false };

    // For catching <rdar://problem/53413013>
    bool m_isInvalidatingStyleWithRuleSets { false };
};

inline const RuleFeatureSet& ScopeRuleSets::features() const
{
    if (m_defaultStyleVersionOnFeatureCollection < UserAgentStyle::defaultStyleVersion)
        collectFeatures();
    return m_features;
}

} // namespace Style
} // namespace WebCore
