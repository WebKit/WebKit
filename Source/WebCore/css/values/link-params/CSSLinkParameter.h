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

#include <WebCore/CSSCustomIdent.h>
#include <WebCore/CSSDeclarationValue.h>
#include <WebCore/CSSTypeSpecifier.h>
#include <WebCore/CSSValueTypes.h>

namespace WebCore::CSS {

// <param-spec> = color | accent-color | [ <dashed-ident> <css-type>? ]
struct ParamSpec {
    // The <dashed-ident> alternative, whose default comes from the same-named custom
    // property on the element. The name and type are space separated.
    struct Custom {
        CustomIdent name;
        std::optional<TypeSpecifier> type;

        bool operator==(const Custom&) const = default;
    };

    Variant<Keyword::Color, Keyword::AccentColor, Custom> value;

    template<typename... F> decltype(auto) switchOn(NOESCAPE F&&... f) const
    {
        return WTF::switchOn(value, std::forward<F>(f)...);
    }

    bool operator==(const ParamSpec&) const = default;
};

template<size_t I> const auto& get(const ParamSpec::Custom& custom LIFETIME_BOUND)
{
    if constexpr (!I)
        return custom.name;
    else if constexpr (I == 1)
        return custom.type;
}

// The arguments of param(): a spec and the value it sets, serialized comma
// separated. The comma is always present, so an empty value is not coalesced away.
struct LinkParameter {
    ParamSpec spec;
    DeclarationValue value;

    bool operator==(const LinkParameter&) const = default;
};

template<size_t I> const auto& get(const LinkParameter& parameter LIFETIME_BOUND)
{
    if constexpr (!I)
        return parameter.spec;
    else if constexpr (I == 1)
        return parameter.value;
}

// <param()> = param( <param-spec> , <declaration-value>? )
// https://drafts.csswg.org/css-link-params/#funcdef-param
using ParamFunction = FunctionNotation<CSSValueID::Param, LinkParameter>;

// <param()>#
using LinkParameterList = CommaSeparatedFixedVector<ParamFunction>;

// <'link-parameters'> = none | <param()>#
// https://drafts.csswg.org/css-link-params/#propdef-link-parameters
struct LinkParameters : ListOrNone<LinkParameterList> {
    using ListOrNone<LinkParameterList>::ListOrNone;
};

// MARK: - Hashing

void add(Hasher&, const ParamSpec&);
void add(Hasher&, const LinkParameter&);

} // namespace WebCore::CSS

DEFINE_SPACE_SEPARATED_TUPLE_LIKE_CONFORMANCE(WebCore::CSS::ParamSpec::Custom, 2)
DEFINE_VARIANT_LIKE_CONFORMANCE(WebCore::CSS::ParamSpec)
DEFINE_COMMA_SEPARATED_TUPLE_LIKE_CONFORMANCE(WebCore::CSS::LinkParameter, 2)
DEFINE_VARIANT_LIKE_CONFORMANCE(WebCore::CSS::LinkParameters)
