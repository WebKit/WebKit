/*
 * Copyright (C) 2025 Samuel Weinig <sam@webkit.org>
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

#include <WebCore/StyleFontFamilyName.h>
#include <WebCore/StyleValueTypes.h>
#include <WebCore/WebKitFontFamilyNames.h>
#include <wtf/RefCountedFixedVector.h>
#include <wtf/text/AtomString.h>

namespace WebCore::Style {

enum class FontFamilyKind : bool { Specified, Generic };

// <single-font-family> = [ <family-name> | <generic-family> ]
// https://drafts.csswg.org/css-fonts-4/#propdef-font-family
struct FontFamily {
    AtomString name;
    FontFamilyKind kind { FontFamilyKind::Generic };

    bool isGeneric() const { return kind == FontFamilyKind::Generic; }

    template<typename... F> decltype(auto) switchOn(NOESCAPE F&&... f) const
    {
        using namespace WebKitFontFamilyNames;

        auto visitor = WTF::makeVisitor(std::forward<F>(f)...);

        if (isGeneric()) {
            // <generic-family>
            if (name == sansSerifFamily)
                return visitor(CSS::Keyword::SansSerif { });
            if (name == monospaceFamily)
                return visitor(CSS::Keyword::Monospace { });
            if (name == serifFamily)
                return visitor(CSS::Keyword::Serif { });
            if (name == systemUiFamily)
                return visitor(CSS::Keyword::SystemUi { });
            if (name == cursiveFamily)
                return visitor(CSS::Keyword::Cursive { });
            if (name == fantasyFamily)
                return visitor(CSS::Keyword::Fantasy { });
            if (name == mathFamily)
                return visitor(CSS::Keyword::Math { });
            if (name == pictographFamily)
                return visitor(CSS::Keyword::WebkitPictograph { });
        }
        // <family-name>
        return visitor(FontFamilyName { name });
    }

    bool operator==(const FontFamily&) const = default;
};

// <'font-family'> = [ <family-name> | <generic-family> ]#
// https://drafts.csswg.org/css-fonts-4/#propdef-font-family
struct FontFamilies {
    using Container = RefCountedFixedVector<FontFamily>;

    FontFamilies(Ref<Container>&& families)
        : m_families { WTF::move(families) }
    {
        ASSERT(!m_families->isEmpty());
    }

    FontFamilies(const AtomString& name, FontFamilyKind kind)
        : FontFamilies { Container::create({ FontFamily { name, kind } }) }
    {
    }

    const FontFamily* begin() const LIFETIME_BOUND { return std::to_address(span().begin()); }
    const FontFamily* end() const LIFETIME_BOUND { return std::to_address(span().end()); }

    unsigned size() const { return m_families->size(); }

    const FontFamily& operator[](unsigned i) const LIFETIME_BOUND { return m_families.get()[i]; }
    const FontFamily& first() const LIFETIME_BOUND { return m_families.get()[0]; }

    bool operator==(const FontFamilies& other) const { return arePointingToEqualData(m_families, other.m_families); }

private:
    // Ref::operator->() returns a non-const pointer, so explicitly convert to a span of const elements.
    std::span<const FontFamily> span() const LIFETIME_BOUND { return m_families->span(); }

    Ref<Container> m_families;
};

// MARK: - Conversion

template<> struct CSSValueConversion<FontFamilies> { auto operator()(BuilderState&, const CSSValue&) -> FontFamilies; };

// MARK: - Logging

TextStream& operator<<(TextStream&, const FontFamily&);

} // namespace WebCore::Style

DEFINE_COMMA_SEPARATED_RANGE_LIKE_CONFORMANCE(WebCore::Style::FontFamilies)
DEFINE_VARIANT_LIKE_CONFORMANCE(WebCore::Style::FontFamily)
