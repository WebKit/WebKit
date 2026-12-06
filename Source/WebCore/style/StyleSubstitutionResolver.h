/*
 * Copyright (C) 2026 Apple Inc. All rights reserved.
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

#include "CSSParserTokenRange.h"
#include "StyleCustomProperty.h"
#include "StyleRuleFunction.h"
#include "StyleScopeOrdinal.h"

namespace WebCore {

class CSSShorthandSubstitutionValue;
class CSSValue;
class CSSVariableData;
class CSSSubstitutionValue;
struct CSSParserContext;
struct CSSRegisteredCustomProperty;
enum class CSSPropertyID : uint16_t;
enum class CSSValueID : uint16_t;

class MutableStyleProperties;

namespace CSS {
struct PropertyParserState;
}

namespace Style {

class Builder;
class CustomProperty;
class LocalPropertyRegistry;

// https://drafts.csswg.org/css-values-5/#arbitrary-substitution
class SubstitutionResolver {
public:
    // The registration is that of the custom property whose value is being resolved, if any. It is
    // used to validate first-valid() candidates against the target syntax.
    NODELETE explicit SubstitutionResolver(Builder&, const CSSRegisteredCustomProperty* = nullptr);

    RefPtr<CSSValue> substituteAndParse(const CSSSubstitutionValue&, CSSPropertyID);
    RefPtr<CSSValue> substituteAndParseShorthand(const CSSShorthandSubstitutionValue&, CSSPropertyID);
    RefPtr<CSSVariableData> substitute(const CSSSubstitutionValue&);

private:
    RefPtr<CSSVariableData> substituteUsingCache(const CSSSubstitutionValue&);
    RefPtr<CSSVariableData> tryCachedVarSubstitution(const CSSSubstitutionValue&);
    bool canReuseVarSubstitution(AtomStringImpl*, const CustomProperty*);

    std::optional<Vector<CSSParserToken>> substituteTokenRange(CSSParserTokenRange, const CSSParserContext&);

    bool substituteVarFunction(CSSParserTokenRange, Vector<CSSParserToken>&, const CSSParserContext&);
    bool substituteEnvFunction(CSSParserTokenRange, Vector<CSSParserToken>&, const CSSParserContext&);
    bool substituteNamedValueOrFallback(const std::optional<RefPtr<AtomStringImpl>>& name, const std::optional<CSSParserTokenRange>& fallbackRange, CSSValueID, Vector<CSSParserToken>&, const CSSParserContext&, std::span<const unsigned> envIndices = { });
    bool substituteFirstValid(CSSParserTokenRange, Vector<CSSParserToken>&, const CSSParserContext&);
    bool substituteInheritFunction(CSSParserTokenRange, Vector<CSSParserToken>&, const CSSParserContext&);
    bool substituteDashedFunction(StringView functionName, CSSParserTokenRange, Vector<CSSParserToken>&);
    RefPtr<MutableStyleProperties> resolveAndRegisterDashedFunctionArguments(const Vector<StyleRuleFunction::Parameter>&, const Vector<Vector<CSSParserToken>>&, LocalPropertyRegistry&, ScopeOrdinal definitionScope);
    bool substituteAttrFunction(CSSParserTokenRange, Vector<CSSParserToken>&, const CSSParserContext&);
    bool substituteIfFunction(CSSParserTokenRange, Vector<CSSParserToken>&, const CSSParserContext&);
    bool substituteInternalAutoBaseFunction(CSSParserTokenRange, Vector<CSSParserToken>&, const CSSParserContext&);
    bool substituteRandomItemFunction(CSSParserTokenRange, Vector<CSSParserToken>&, const CSSParserContext&);
    bool substituteIdentFunction(CSSParserTokenRange, Vector<CSSParserToken>&, const CSSParserContext&);
    std::optional<double> randomItemBaseValue(Vector<CSSParserToken> randomKey);
    Variant<CSSPropertyID, RefPtr<AtomStringImpl>> randomKeyProperty() const;
    CSS::PropertyParserState earlyParserState(const CSSParserContext&, CSSPropertyID parsedAsProperty);

    struct VarArgumentGrammarSubstitution {
        // An unset name failed to parse as a <custom-property-name> after substitution.
        std::optional<RefPtr<AtomStringImpl>> name;
        std::optional<CSSParserTokenRange> fallbackRange;
        // Whether resolving the name argument involved attr()-tainted values.
        IsAttrTainted isNameAttrTainted { IsAttrTainted::No };
    };
    VarArgumentGrammarSubstitution substituteVarArgumentGrammar(CSSParserTokenRange, const CSSParserContext&);

    struct AttrArgumentGrammarSubstitution {
        Vector<CSSParserToken> firstArg;
        std::optional<CSSParserTokenRange> fallbackRange;
    };
    std::optional<AttrArgumentGrammarSubstitution> substituteAttrArgumentGrammar(CSSParserTokenRange, const CSSParserContext&);

    struct RandomItemArgumentGrammarSubstitution {
        Vector<CSSParserToken> randomKey;
        Vector<CSSParserTokenRange> items;
    };
    std::optional<RandomItemArgumentGrammarSubstitution> substituteRandomItemArgumentGrammar(CSSParserTokenRange, const CSSParserContext&);

    struct IfBranch {
        // A null condition is the `else` keyword, which always matches.
        std::optional<Vector<CSSParserToken>> condition;
        CSSParserTokenRange valueRange;
    };
    std::optional<Vector<IfBranch>> substituteIfArgumentGrammar(CSSParserTokenRange, const CSSParserContext&);

    RefPtr<const CustomProperty> propertyValueForVariableName(AtomStringImpl*, CSSValueID, std::span<const unsigned> envIndices = { });
    RefPtr<CSSVariableData> trySimpleSubstitution(const CSSSubstitutionValue&);
    NODELETE bool isBaseAppearance();
    bool isInURLContext() const { return m_urlContextDepth; }
    void updateURLContext(const CSSParserToken&);
    void propagateAttrTaint(IsAttrTainted, std::span<const CSSParserToken>);

    Builder& m_styleBuilder;
    const CSSRegisteredCustomProperty* m_registration { nullptr };
    RefPtr<const CSSSubstitutionValue> m_substitutionValue;
    // Set while substituting a shorthand's value. The value is substituted once for each longhand, but
    // random functions in it are keyed to the shorthand.
    std::optional<CSSPropertyID> m_shorthandProperty;
    // The scope to look up a <dashed-function> name in, while resolving the parameter defaults of a
    // custom function: names there refer to the scope the function was defined in, not the calling
    // element's.
    std::optional<ScopeOrdinal> m_dashedFunctionLookupScope;
    // Parameters of the custom functions whose arguments are currently being resolved, innermost last.
    // A parameter appears once resolved, so a default can reference an earlier one. A null value is the
    // guaranteed-invalid value. Present names shadow the calling element's custom properties.
    using ParameterValues = HashMap<RefPtr<AtomStringImpl>, RefPtr<const CustomProperty>>;
    Vector<ParameterValues> m_parameterValues;
    Vector<RefPtr<StringImpl>> m_intermediateTokenStrings;
    Vector<RefPtr<const CustomProperty>> m_intermediateCustomProperties;
    unsigned m_urlContextDepth { 0 };
    unsigned m_randomItemAutoIndex { 0 };
    unsigned m_earlyRandomFunctionCount { 0 };
    IsAttrTainted m_isAttrTainted { IsAttrTainted::No };
    bool m_hasTaintedURL { false };
    // The custom properties var() substituted, in order. The result can be cached if no other function
    // was substituted.
    Vector<std::pair<RefPtr<AtomStringImpl>, RefPtr<const CustomProperty>>> m_varSubstitutions;
    bool m_didSubstituteFunctionOtherThanVar { false };
};

} // namespace Style
} // namespace WebCore
