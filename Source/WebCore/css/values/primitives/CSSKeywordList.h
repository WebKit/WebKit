/*
 * Copyright (C) 2025-2026 Samuel Weinig <sam@webkit.org>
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
 * PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY
 * OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
 * OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

#pragma once

#include <WebCore/CSSKeyword.h>
#include <limits>
#include <type_traits>
#include <wtf/Brigand.h>
#include <wtf/EnumTraits.h>

namespace WebCore::CSS {

// MARK: - Concepts

// Concept for use in generic contexts to filter on keywords that are valid for the provided `Keywords` list.
template<typename Keyword, typename KeywordsList> concept ValidKeywordForList
#if COMPILER(GCC) && (__GNUC__ < 13)
    = KeywordsList::isValidKeyword(Keyword()) && SpecificKeyword<Keyword>;
#else
    = SpecificKeyword<Keyword> && KeywordsList::isValidKeyword(Keyword());
#endif

// MARK: - Primitive Keywords List

template<SpecificKeyword... Ks> struct KeywordList {
    static constexpr auto count = sizeof...(Ks);
    static constexpr auto identifiers = std::array { Ks::value... };
    static constexpr auto tuple = std::tuple { Ks { }... };

    static consteval bool isValidKeyword(SpecificKeyword auto keyword)
    {
        return std::ranges::find(identifiers, keyword.value) != identifiers.end();
    }

    static consteval size_t offsetForKeyword(SpecificKeyword auto keyword)
    {
        return std::distance(identifiers.begin(), std::ranges::find(identifiers, keyword.value));
    }

    template<typename F> static constexpr decltype(auto) visitKeywordAtOffset(size_t offset, NOESCAPE const F& f)
    {
        return WTF::visitTupleElementAtIndex(f, offset, tuple);
    }
};

// Specialization for an empty keyword list.
template<> struct KeywordList<> {
    static constexpr auto count = 0;

    static consteval bool isValidKeyword(SpecificKeyword auto)
    {
        return false;
    }

    static consteval size_t offsetForKeyword(SpecificKeyword auto)
    {
        return 0;
    }
};

// MARK: - Keyword filtering

template<typename> struct ToKeywordList;
template<SpecificKeyword... Ks> struct ToKeywordList<brigand::list<Ks...>> {
    using type = KeywordList<Ks...>;
};

// The keywords in `Ts`, as a `KeywordList`.
template<typename... Ts> using KeywordsIn = typename ToKeywordList<brigand::filter<brigand::list<Ts...>, IsSpecificKeyword<brigand::_1>>>::type;

// The types in `Ts` that are not keywords, as a `brigand::list`.
template<typename... Ts> using NonKeywordsIn = brigand::remove_if<brigand::list<Ts...>, IsSpecificKeyword<brigand::_1>>;

} // namespace WebCore::CSS
