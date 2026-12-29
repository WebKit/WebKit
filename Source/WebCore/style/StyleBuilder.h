/*
 * Copyright (C) 2019 Apple Inc. All rights reserved.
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

#include "PropertyCascade.h"
#include "ScriptDisallowedScope.h"
#include "StyleBuilderState.h"
#include <wtf/TZoneMalloc.h>

namespace WebCore {

class CSSCustomPropertyValue;
class CSSVariableData;
enum class CSSWideKeyword : uint8_t;
struct CSSCustomPropertySyntax;

namespace Style {

class CustomProperty;

class Builder {
    WTF_MAKE_TZONE_ALLOCATED(Builder);
public:
    Builder(Style::ComputedStyle&, BuilderContext&&, const MatchResult&, PropertyCascade::IncludedProperties&& = PropertyCascade::normalProperties(), const HashMap<AnimatableCSSProperty, EnumSet<PropertyCascade::AnimationSource>>* animatedProperties = nullptr);
    ~Builder();

    void applyAllProperties();
    void applyTopPriorityProperties();
    void applyHighPriorityProperties();
    void applyNonHighPriorityProperties();
    void adjustAfterApplying();

    // Inherits the properties that inherit in highlight pseudo-elements from the corresponding
    // highlight pseudo-element of the originating element's parent, before applying the cascade on top.
    // https://drafts.csswg.org/css-pseudo-4/#highlight-cascade
    void applyHighlightInheritance();

    static void applyQuirkOverride(Style::ComputedStyle&, BuilderContext&&, CSSPropertyID, CSSValue&);

    void applyProperty(CSSPropertyID propertyID) { applyProperties(propertyID, propertyID); }
    void applyCustomProperty(const AtomString& name);

    using CustomPropertyOrKeyword = Variant<Ref<const Style::CustomProperty>, CSSWideKeyword>;

    RefPtr<const CustomProperty> resolveCustomPropertyForContainerQueries(const CSSCustomPropertyValue&);
    std::optional<CustomPropertyOrKeyword> resolveFunctionResult();
    std::optional<CustomPropertyOrKeyword> computeCustomPropertyValueForSyntax(const AtomString&, const CSSCustomPropertySyntax&, const CSSVariableData&);

    BuilderState& state() LIFETIME_BOUND { return m_state; }
    const MatchResult& matchResult() const { return m_cascade.matchResult(); }

    ValueOrReference<HashSet<AnimatableCSSProperty>> overriddenAnimatedProperties() const { return m_cascade.overriddenAnimatedProperties(); }

private:
    void applyProperties(CSSPropertyID firstProperty, CSSPropertyID lastProperty);
    void applyLogicalGroupProperties();
    void applyCustomProperties();
    void applyCustomPropertyImpl(const AtomString&, const PropertyCascade::Property&);
    void applyCustomPropertyFromCallingContext(const AtomString&);

    enum CustomPropertyCycleTracking { Enabled = 0, Disabled };
    template<CustomPropertyCycleTracking trackCycles>
    void applyPropertiesImpl(CSSPropertyID firstProperty, CSSPropertyID lastProperty);
    void applyCascadeProperty(const PropertyCascade::Property&);
    bool applyRollbackCascadeProperty(const PropertyCascade&, CSSPropertyID, SelectorChecker::LinkMatchMask);
    bool applyRollbackCascadeCustomProperty(const PropertyCascade&, const AtomString&);
    void applyProperty(CSSPropertyID, CSSValue&, SelectorChecker::LinkMatchMask, PropertyCascade::Origin);
    void applyCustomProperty(const AtomString& name, CustomPropertyOrKeyword&&);

    Ref<CSSValue> resolveSubstitutionFunctions(CSSPropertyID, CSSValue&);
    std::optional<CustomPropertyOrKeyword> resolveCustomPropertyValue(CSSCustomPropertyValue&);

    void applyPageSizeDescriptor(CSSValue&);
    void applyPageOrientationDescriptor(CSSValue&);

    const PropertyCascade* ensureRollbackCascadeForRevert() LIFETIME_BOUND;
    const PropertyCascade* ensureRollbackCascadeForRevertLayer() LIFETIME_BOUND;
    const PropertyCascade* ensureRollbackCascadeForRevertRule() LIFETIME_BOUND;
    NODELETE const PropertyCascade& parentCascadeForRollback() LIFETIME_BOUND;

    using RollbackCascadeKey = std::tuple<const PropertyCascade*, unsigned, unsigned, unsigned, bool>;
    NODELETE RollbackCascadeKey makeRollbackCascadeKey(const PropertyCascade& parentCascade, PropertyCascade::Origin, ScopeOrdinal = ScopeOrdinal::Element, CascadeLayerPriority = 0);
    NODELETE RollbackCascadeKey makeRollbackCascadeKeyForRevertRule(const PropertyCascade& parentCascade);

    // The cascade holds raw pointers to values in mutable declarations.
    ScriptDisallowedScope::InMainThread m_scriptDisallowedScope;

    const PropertyCascade m_cascade;
    // Rollback cascades are build on demand to resolve 'revert' and 'revert-layer' keywords.
    HashMap<RollbackCascadeKey, std::unique_ptr<const PropertyCascade>> m_rollbackCascades;

    const UniqueRef<BuilderState> m_state;
};

}
}
