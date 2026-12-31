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

#include "config.h"
#include "StyleFontPalette.h"

#include "AnimationUtilities.h"
#include "CSSCustomIdentValue.h"
#include "CSSFontPaletteValue.h"
#include "CSSKeywordValue.h"
#include "CSSNormalizedMixPercentages.h"
#include "CSSPropertyParserConsumer+Font.h"
#include "FontPaletteMix.h"
#include "StyleBuilderChecking.h"
#include "StyleFontPaletteMix.h"
#include "StylePrimitiveNumericTypes+Conversions.h"

namespace WebCore::Style {

// NOTE: All non-template functions must be implemented in the implementation
// file due to the use of the incomplete type `FontPaletteMixFunction`.

FontPalette::FontPalette(CSS::Keyword::Normal keyword)
    : m_value { keyword }
{
}

FontPalette::FontPalette(CSS::Keyword::Light keyword)
    : m_value { keyword }
{
}

FontPalette::FontPalette(CSS::Keyword::Dark keyword)
    : m_value { keyword }
{
}

FontPalette::FontPalette(CustomIdent&& identifier)
    : m_value { WTF::move(identifier) }
{
}

FontPalette::FontPalette(FontPaletteMixFunction&& mix)
    : m_value { WTF::makeUniqueRef<FontPaletteMixFunction>(WTF::move(mix)) }
{
}

FontPalette::FontPalette(FontPalette&&) = default;
FontPalette& FontPalette::operator=(FontPalette&&) = default;

FontPalette::FontPalette(const FontPalette& other)
    : m_value { copy(other.m_value) }
{
}

FontPalette& FontPalette::operator=(const FontPalette& other)
{
    m_value = copy(other.m_value);
    return *this;
}

FontPalette::~FontPalette() = default;

bool FontPalette::operator==(const FontPalette&) const = default;

FontPalette::Kind FontPalette::copy(const Kind& other)
{
    return WTF::switchOn(other,
        [](const auto& value) -> Kind {
            return value;
        },
        [](const UniqueRef<FontPaletteMixFunction>& mix) -> Kind {
            return makeUniqueRef<FontPaletteMixFunction>(mix.get());
        }
    );
}

void add(Hasher& hasher, const FontPalette& palette)
{
    WTF::switchOn(palette,
        [&]<CSSValueID Id>(const Constant<Id>&) {
            add(hasher, Id);
        },
        [&](const CustomIdent& identifier) {
            add(hasher, identifier.value);
        },
        [&](const FontPaletteMixFunction& mix) {
            auto& parameters = mix.value.parameters;
            add(hasher, parameters.colorInterpolationMethod.value);
            for (auto& component : parameters.components) {
                add(hasher, component.palette);
                if (component.percentage)
                    add(hasher, component.percentage->value);
            }
        }
    );
}

// MARK: - Conversion

auto ToStyle<CSS::FontPalette>::operator()(const CSS::FontPalette& value, const BuilderState& state) -> FontPalette
{
    return WTF::switchOn(value,
        [&](const auto& alternative) -> FontPalette {
            return toStyle(alternative, state);
        }
    );
}

auto ToCSS<FontPalette>::operator()(const FontPalette& value, const ComputedStyle& style) -> CSS::FontPalette
{
    return WTF::switchOn(value,
        [&](CSS::SpecificKeyword auto const& keyword) -> CSS::FontPalette {
            return toCSS(keyword, style);
        },
        [&](const CustomIdent& customIdent) -> CSS::FontPalette {
            return toCSS(customIdent, style);
        },
        [&](const FontPaletteMixFunction& mix) -> CSS::FontPalette {
            return toCSS(mix, style);
        }
    );
}

auto CSSValueConversion<FontPalette>::operator()(BuilderState& state, const CSSValue& value) -> FontPalette
{
    if (auto* keywordValue = dynamicDowncast<CSSKeywordValue>(value)) {
        switch (auto valueID = keywordValue->valueID(); valueID) {
        case CSSValueID::Normal:
            return CSS::Keyword::Normal { };
        case CSSValueID::Light:
            return CSS::Keyword::Light { };
        case CSSValueID::Dark:
            return CSS::Keyword::Dark { };
        default:
            if (CSSPropertyParserHelpers::isSystemFontShorthand(valueID))
                return CSS::Keyword::Normal { };

            state.setCurrentPropertyInvalidAtComputedValueTime();
            return CSS::Keyword::Normal { };
        }
    }

    if (auto* customIdentValue = dynamicDowncast<CSSCustomIdentValue>(value))
        return toStyleFromCSSValue<CustomIdent>(state, *customIdentValue);

    RefPtr fontPaletteValue = requiredDowncast<CSSFontPaletteValue>(state, value);
    if (!fontPaletteValue)
        return CSS::Keyword::Normal { };

    return toStyle(fontPaletteValue->fontPalette(), state);
}

WebCore::FontPalette ToPlatform<FontPalette>::operator()(const FontPalette& value, NOESCAPE const ScopedLambda<const CustomFontPalette*(const AtomString&)>& lookup)
{
    return WTF::switchOn(value,
        [](CSS::Keyword::Normal) -> WebCore::FontPalette {
            return WebCore::FontPalette::Keyword::Normal;
        },
        [](CSS::Keyword::Light) -> WebCore::FontPalette {
            return WebCore::FontPalette::Keyword::Light;
        },
        [](CSS::Keyword::Dark) -> WebCore::FontPalette {
            return WebCore::FontPalette::Keyword::Dark;
        },
        [&](const CustomIdent& identifier) -> WebCore::FontPalette {
            if (auto* customPalette = lookup(identifier.value))
                return CustomFontPalette { *customPalette };
            return WebCore::FontPalette::Keyword::Normal;
        },
        [&](const FontPaletteMixFunction& mix) -> WebCore::FontPalette {
            auto& parameters = mix.value.parameters;
            auto normalized = CSS::normalizedMixPercentages<CSS::ForceNormalization::Yes>(parameters.components);

            size_t index = 0;
            return FontPaletteMix {
                .colorInterpolationMethod = parameters.colorInterpolationMethod.value,
                .components = WTF::map(parameters.components, [&](auto& component) {
                    return FontPaletteMix::Component {
                        .palette = toPlatform(component.palette, lookup),
                        .percentage = normalized.percentages[index++],
                    };
                }),
                .alphaMultiplier = 1.0 - (normalized.leftover / 100.0),
            };
        }
    );
}

Ref<CSSValue> CSSValueCreation<FontPalette>::operator()(CSSValuePool&, const ComputedStyle& style, const FontPalette& value)
{
    return CSSFontPaletteValue::create(toCSS(value, style));
}

// MARK: - Blending

auto Blending<FontPalette>::blend(const FontPalette& a, const FontPalette& b, const BlendingContext& context) -> FontPalette
{
    if (context.progress <= 0)
        return a;
    if (context.progress >= 1)
        return b;

    using Component = FontPaletteMixParameters::Component;

    return FontPaletteMixFunction {
        FontPaletteMixFunctionValue {
            .parameters = FontPaletteMixParameters {
                .colorInterpolationMethod = CSS::defaultInterpolationMethodForPaletteMix,
                .components = FontPaletteMixParameters::Components {
                    Component { a, Component::Percentage { (1.0 - context.progress) * 100.0 } },
                    Component { b, Component::Percentage { context.progress * 100.0 } },
                },
            }
        }
    };
}

} // namespace WebCore::Style
