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
 * PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR
 * PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY
 * OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
 * OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

#pragma once

#include <WebCore/StyleCustomIdent.h>
#include <WebCore/StyleValueTypes.h>
#include <wtf/ScopedLambda.h>
#include <wtf/UniqueRef.h>
#include <wtf/Variant.h>

namespace WebCore {

struct CustomFontPalette;
struct FontPalette;

namespace CSS {
struct FontPalette;
}

namespace Style {

struct FontPaletteMixFunction;

// <'font-palette'> = normal | light | dark | <palette-identifier> | <palette-mix()>
// https://drafts.csswg.org/css-fonts/#propdef-font-palette
struct FontPalette {
    WEBCORE_EXPORT FontPalette(CSS::Keyword::Normal);
    FontPalette(CSS::Keyword::Light);
    FontPalette(CSS::Keyword::Dark);
    FontPalette(CustomIdent&&);
    FontPalette(FontPaletteMixFunction&&);

    FontPalette(FontPalette&&);
    FontPalette& operator=(FontPalette&&);
    WEBCORE_EXPORT FontPalette(const FontPalette&);
    WEBCORE_EXPORT FontPalette& operator=(const FontPalette&);

    WEBCORE_EXPORT ~FontPalette();

    template<typename... F> decltype(auto) switchOn(NOESCAPE F&&...) const;

    bool operator==(const FontPalette&) const;

private:
    using Kind = Variant<
        CSS::Keyword::Normal,
        CSS::Keyword::Light,
        CSS::Keyword::Dark,
        CustomIdent,
        UniqueRef<FontPaletteMixFunction>
    >;
    static Kind copy(const Kind&);

    Kind m_value;
};

template<typename... F> decltype(auto) FontPalette::switchOn(NOESCAPE F&&... f) const
{
    auto visitor = WTF::makeVisitor(std::forward<F>(f)...);
    using ResultType = decltype(visitor(std::declval<CSS::Keyword::Normal>()));

    return WTF::switchOn(m_value,
        [&](const auto& value) -> ResultType {
            return visitor(value);
        },
        [&](const UniqueRef<FontPaletteMixFunction>& mix) -> ResultType {
            return visitor(mix.get());
        }
    );
}

void add(Hasher&, const FontPalette&);

// MARK: - Conversion

template<> struct ToCSS<FontPalette> { auto operator()(const FontPalette&, const ComputedStyle&) -> CSS::FontPalette; };
template<> struct ToStyle<CSS::FontPalette> { auto operator()(const CSS::FontPalette&, const BuilderState&) -> FontPalette; };

// Names that `lookup` returns null for resolve to normal.
template<> struct ToPlatform<FontPalette> { WebCore::FontPalette operator()(const FontPalette&, NOESCAPE const ScopedLambda<const CustomFontPalette*(const AtomString&)>& lookup); };

template<> struct CSSValueConversion<FontPalette> { auto operator()(BuilderState&, const CSSValue&) -> FontPalette; };
template<> struct CSSValueCreation<FontPalette> { Ref<CSSValue> operator()(CSSValuePool&, const ComputedStyle&, const FontPalette&); };

// MARK: - Blending

template<> struct Blending<FontPalette> {
    constexpr bool canBlend(const FontPalette&, const FontPalette&) { return true; }
    auto blend(const FontPalette&, const FontPalette&, const BlendingContext&) -> FontPalette;
};

} // namespace Style
} // namespace WebCore

DEFINE_VARIANT_LIKE_CONFORMANCE(WebCore::Style::FontPalette)
