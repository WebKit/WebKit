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

#include <WebCore/StyleValueTypes.h>

namespace WebCore::Style {

// <'font-variant-numeric'> = normal | [ <numeric-figure-values> || <numeric-spacing-values> || <numeric-fraction-values> || ordinal || slashed-zero ]
// https://drafts.csswg.org/css-fonts-4/#propdef-font-variant-numeric
struct FontVariantNumeric {
    enum class Figure : uint8_t { Normal, LiningNumbers, OldStyleNumbers };
    enum class Spacing : uint8_t { Normal, ProportionalNumbers, TabularNumbers };
    enum class Fraction : uint8_t { Normal, DiagonalFractions, StackedFractions };
    enum class Ordinal : bool { Normal, Yes };
    enum class SlashedZero : bool { Normal, Yes };

    constexpr FontVariantNumeric(CSS::Keyword::Normal)
        : FontVariantNumeric(Figure::Normal, Spacing::Normal, Fraction::Normal, Ordinal::Normal, SlashedZero::Normal)
    {
    }

    constexpr FontVariantNumeric(Figure figure, Spacing spacing, Fraction fraction, Ordinal ordinal, SlashedZero slashedZero)
        : m_figure(std::to_underlying(figure))
        , m_spacing(std::to_underlying(spacing))
        , m_fraction(std::to_underlying(fraction))
        , m_ordinal(std::to_underlying(ordinal))
        , m_slashedZero(std::to_underlying(slashedZero))
    {
    }

    constexpr Figure figure() const { return static_cast<Figure>(m_figure); }
    constexpr Spacing spacing() const { return static_cast<Spacing>(m_spacing); }
    constexpr Fraction fraction() const { return static_cast<Fraction>(m_fraction); }
    constexpr Ordinal ordinal() const { return static_cast<Ordinal>(m_ordinal); }
    constexpr SlashedZero slashedZero() const { return static_cast<SlashedZero>(m_slashedZero); }

    void setSpacing(Spacing spacing) { m_spacing = std::to_underlying(spacing); }

    constexpr bool isNormal() const { return *this == FontVariantNumeric { CSS::Keyword::Normal { } }; }

    template<typename... F> decltype(auto) switchOn(NOESCAPE F&&... f) const
    {
        auto visitor = WTF::makeVisitor(std::forward<F>(f)...);

        if (isNormal())
            return visitor(CSS::Keyword::Normal { });

        auto figureValue = [](auto value) -> std::optional<Variant<CSS::Keyword::LiningNums, CSS::Keyword::OldstyleNums>> {
            using enum Figure;
            switch (value) {
            case Normal:                return std::nullopt;
            case LiningNumbers:         return CSS::Keyword::LiningNums { };
            case OldStyleNumbers:       return CSS::Keyword::OldstyleNums { };
            }
            RELEASE_ASSERT_NOT_REACHED();
        };
        auto spacingValue = [](auto value) -> std::optional<Variant<CSS::Keyword::ProportionalNums, CSS::Keyword::TabularNums>> {
            using enum Spacing;
            switch (value) {
            case Normal:                return std::nullopt;
            case ProportionalNumbers:   return CSS::Keyword::ProportionalNums { };
            case TabularNumbers:        return CSS::Keyword::TabularNums { };
            }
            RELEASE_ASSERT_NOT_REACHED();
        };
        auto fractionValue = [](auto value) -> std::optional<Variant<CSS::Keyword::DiagonalFractions, CSS::Keyword::StackedFractions>> {
            using enum Fraction;
            switch (value) {
            case Normal:                return std::nullopt;
            case DiagonalFractions:     return CSS::Keyword::DiagonalFractions { };
            case StackedFractions:      return CSS::Keyword::StackedFractions { };
            }
            RELEASE_ASSERT_NOT_REACHED();
        };
        auto ordinalValue = [](auto value) -> std::optional<CSS::Keyword::Ordinal> {
            using enum Ordinal;
            switch (value) {
            case Normal:                return std::nullopt;
            case Yes:                   return CSS::Keyword::Ordinal { };
            }
            RELEASE_ASSERT_NOT_REACHED();
        };
        auto slashedZeroValue = [](auto value) -> std::optional<CSS::Keyword::SlashedZero> {
            using enum SlashedZero;
            switch (value) {
            case Normal:                return std::nullopt;
            case Yes:                   return CSS::Keyword::SlashedZero { };
            }
            RELEASE_ASSERT_NOT_REACHED();
        };

        return visitor(SpaceSeparatedTuple {
            figureValue(figure()),
            spacingValue(spacing()),
            fractionValue(fraction()),
            ordinalValue(ordinal()),
            slashedZeroValue(slashedZero()),
        });
    }

    constexpr bool operator==(const FontVariantNumeric&) const = default;

private:
    PREFERRED_TYPE(Figure) uint8_t m_figure : 2;
    PREFERRED_TYPE(Spacing) uint8_t m_spacing : 2;
    PREFERRED_TYPE(Fraction) uint8_t m_fraction : 2;
    PREFERRED_TYPE(Ordinal) uint8_t m_ordinal : 1;
    PREFERRED_TYPE(SlashedZero) uint8_t m_slashedZero : 1;
};

// MARK: - Conversion

template<> struct CSSValueConversion<FontVariantNumeric> { NODELETE FontVariantNumeric operator()(BuilderState&, const CSSValue&); };

} // namespace WebCore::Style

DEFINE_VARIANT_LIKE_CONFORMANCE(WebCore::Style::FontVariantNumeric)
