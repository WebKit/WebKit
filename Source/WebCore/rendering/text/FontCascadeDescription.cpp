/*
 * Copyright (C) 2007 Nicholas Shanks <contact@nickshanks.com>
 * Copyright (C) 2008-2021 Apple Inc. All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions
 * are met:
 *
 * 1.  Redistributions of source code must retain the above copyright
 *     notice, this list of conditions and the following disclaimer. 
 * 2.  Redistributions in binary form must reproduce the above copyright
 *     notice, this list of conditions and the following disclaimer in the
 *     documentation and/or other materials provided with the distribution. 
 * 3.  Neither the name of Apple Inc. ("Apple") nor the names of
 *     its contributors may be used to endorse or promote products derived
 *     from this software without specific prior written permission. 
 *
 * THIS SOFTWARE IS PROVIDED BY APPLE AND ITS CONTRIBUTORS "AS IS" AND ANY
 * EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED
 * WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
 * DISCLAIMED. IN NO EVENT SHALL APPLE OR ITS CONTRIBUTORS BE LIABLE FOR ANY
 * DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES
 * (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES;
 * LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND
 * ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF
 * THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

#include "config.h"
#include "FontCascadeDescription.h"

#include "Font.h"
#include "FontDescriptionKey.h"
#include "FontFeatureResolution.h"
#include "LocaleToScriptMapping.h"
#include <wtf/Language.h>
#include <wtf/text/StringHash.h>
#include <wtf/text/TextStream.h>

namespace WebCore {

struct SameSizeAsFontCascadeDescription {
    void* array;
    AtomString string;
    AtomString string2;
    Vector<void*> vector;
    Vector<void*> vector2;
    FontVariantAlternates alternates;
    FontPalette palette;
    FontSizeAdjust sizeAdjust;
    FontSelectionRequest fontSelectionRequest;
    float size;
    float zoom;
    float size2;
    unsigned bitfields1;
    unsigned bitfields2 : 28;
    TextSpacingTrim textSpacingTrim;
    TextAutospace textAutospace;
};
static_assert(sizeof(FontCascadeDescription) == sizeof(SameSizeAsFontCascadeDescription), "FontCascadeDescription should stay small");

FontCascadeDescription::FontCascadeDescription()
    : m_families(RefCountedFixedVector<FontFamily>::create(1))
    , m_variantAlternates(FontVariantAlternates::Normal())
    , m_fontPalette(FontPalette::Keyword::Normal)
    , m_fontSelectionRequest { normalWeightValue(), normalWidthValue(), std::nullopt }
    , m_variantCommonLigatures(std::to_underlying(FontVariantLigatures::Normal))
    , m_variantDiscretionaryLigatures(std::to_underlying(FontVariantLigatures::Normal))
    , m_variantHistoricalLigatures(std::to_underlying(FontVariantLigatures::Normal))
    , m_variantContextualAlternates(std::to_underlying(FontVariantLigatures::Normal))
    , m_variantPosition(std::to_underlying(FontVariantPosition::Normal))
    , m_variantCaps(std::to_underlying(FontVariantCaps::Normal))
    , m_variantNumericFigure(std::to_underlying(FontVariantNumericFigure::Normal))
    , m_variantNumericSpacing(std::to_underlying(FontVariantNumericSpacing::Normal))
    , m_variantNumericFraction(std::to_underlying(FontVariantNumericFraction::Normal))
    , m_variantNumericOrdinal(std::to_underlying(FontVariantNumericOrdinal::Normal))
    , m_variantNumericSlashedZero(std::to_underlying(FontVariantNumericSlashedZero::Normal))
    , m_variantEastAsianVariant(std::to_underlying(FontVariantEastAsianVariant::Normal))
    , m_variantEastAsianWidth(std::to_underlying(FontVariantEastAsianWidth::Normal))
    , m_variantEastAsianRuby(std::to_underlying(FontVariantEastAsianRuby::Normal))
    , m_shouldDisableLigaturesForSpacing(false)
    , m_isAbsoluteSize(false)
    , m_kerning(std::to_underlying(Kerning::Auto))
    , m_keywordSize(0)
    , m_fontSmoothing(std::to_underlying(FontSmoothingMode::Auto))
    , m_hasAuthorSpecifiedNonGenericPrimaryFont(false)
    , m_textRendering(std::to_underlying(TextRenderingMode::Auto))
    , m_opticalSizing(std::to_underlying(FontOpticalSizing::Auto))
    , m_nonCJKGlyphOrientation(std::to_underlying(NonCJKGlyphOrientation::Mixed))
    , m_script(USCRIPT_COMMON)
    , m_fontSynthesisCaps(std::to_underlying(FontSynthesisLonghandValue::Auto))
    , m_variantEmoji(std::to_underlying(FontVariantEmoji::Normal))
    , m_orientation(std::to_underlying(FontOrientation::Horizontal))
    , m_widthVariant(std::to_underlying(FontWidthVariant::RegularWidth))
    , m_fontSynthesisWeight(std::to_underlying(FontSynthesisLonghandValue::Auto))
    , m_fontSynthesisStyle(std::to_underlying(FontSynthesisStyleLonghandValue::Auto))
    , m_shouldAllowUserInstalledFonts(std::to_underlying(AllowUserInstalledFonts::No))
{
}

FontSelectionValue FontCascadeDescription::lighterWeight(FontSelectionValue weight)
{
    if (weight < FontSelectionValue(100))
        return weight;
    if (weight < FontSelectionValue(550))
        return FontSelectionValue(100);
    if (weight < FontSelectionValue(750))
        return FontSelectionValue(400);
    return FontSelectionValue(700);
}

FontSelectionValue FontCascadeDescription::bolderWeight(FontSelectionValue weight)
{
    if (weight < FontSelectionValue(350))
        return FontSelectionValue(400);
    if (weight < FontSelectionValue(550))
        return FontSelectionValue(700);
    if (weight < FontSelectionValue(900))
        return FontSelectionValue(900);
    return weight;
}

FontVariantEastAsianValues FontCascadeDescription::variantEastAsian() const
{
    return {
        variantEastAsianVariant(),
        variantEastAsianWidth(),
        variantEastAsianRuby(),
    };
}

FontVariantNumericValues FontCascadeDescription::variantNumeric() const
{
    return {
        variantNumericFigure(),
        variantNumericSpacing(),
        variantNumericFraction(),
        variantNumericOrdinal(),
        variantNumericSlashedZero(),
    };
}

FontVariantLigaturesValues FontCascadeDescription::variantLigatures() const
{
    return {
        variantCommonLigatures(),
        variantDiscretionaryLigatures(),
        variantHistoricalLigatures(),
        variantContextualAlternates(),
    };
}

FontVariantSettings FontCascadeDescription::variantSettings() const
{
    return {
        variantCommonLigatures(),
        variantDiscretionaryLigatures(),
        variantHistoricalLigatures(),
        variantContextualAlternates(),
        variantPosition(),
        variantCaps(),
        variantNumericFigure(),
        variantNumericSpacing(),
        variantNumericFraction(),
        variantNumericOrdinal(),
        variantNumericSlashedZero(),
        variantAlternates(),
        variantEastAsianVariant(),
        variantEastAsianWidth(),
        variantEastAsianRuby(),
        variantEmoji()
    };
}

void FontCascadeDescription::setVariantEastAsian(FontVariantEastAsianValues values)
{
    setVariantEastAsianVariant(values.variant);
    setVariantEastAsianWidth(values.width);
    setVariantEastAsianRuby(values.ruby);
}

void FontCascadeDescription::setVariantNumeric(FontVariantNumericValues values)
{
    setVariantNumericFigure(values.figure);
    setVariantNumericSpacing(values.spacing);
    setVariantNumericFraction(values.fraction);
    setVariantNumericOrdinal(values.ordinal);
    setVariantNumericSlashedZero(values.slashedZero);
}

void FontCascadeDescription::setVariantLigatures(FontVariantLigaturesValues values)
{
    setVariantCommonLigatures(values.common);
    setVariantDiscretionaryLigatures(values.discretionary);
    setVariantHistoricalLigatures(values.historical);
    setVariantContextualAlternates(values.contextual);
}

void FontCascadeDescription::setComputedLocale(const AtomString& computedLocale)
{
    m_computedLocale = computedLocale;

    auto script = localeToScriptCode(m_computedLocale);
    m_script = script;
    m_usedLocale = script == USCRIPT_HAN ? AtomString { userPreferredChineseLocale().get() } : m_computedLocale;
}

bool FontCascadeDescription::familiesEqualForTextAutoSizing(const FontCascadeDescription& other) const
{
    unsigned thisFamilyCount = familyCount();
    unsigned otherFamilyCount = other.familyCount();

    if (thisFamilyCount != otherFamilyCount)
        return false;

    for (unsigned i = 0; i < thisFamilyCount; ++i) {
        if (!FontFamilyName::areEqual(familyAt(i).name, other.familyAt(i).name))
            return false;
    }

    return true;
}

FontSmoothingMode FontCascadeDescription::usedFontSmoothing() const
{
    auto fontSmoothingMode = fontSmoothing();
#if USE(CORE_TEXT)
    if (Font::shouldDisableFontSubpixelAntialiasingForTesting() && (fontSmoothingMode == FontSmoothingMode::Auto || fontSmoothingMode == FontSmoothingMode::SubpixelAntialiased))
        return FontSmoothingMode::Antialiased;
#endif
    return fontSmoothingMode;
}

void FontCascadeDescription::resolveFontSizeAdjustFromFontIfNeeded(const Font& font)
{
    auto fontSizeAdjust = this->fontSizeAdjust();
    fontSizeAdjust.resolveFromFontIfNeeded(usedSize(), font.fontMetrics());
    setFontSizeAdjust(fontSizeAdjust);
}

static ResolvedOpticalSizing resolveOpticalSizing(const FontCascadeDescription& description)
{
    if (description.opticalSizing() == FontOpticalSizing::None)
        return ResolvedOpticalSizing::None;
    if (description.textRenderingMode() == TextRenderingMode::OptimizeLegibility)
        return ResolvedOpticalSizing::Everything;
    return ResolvedOpticalSizing::JustVariation;
}

FontDescription resolveFontDescription(const FontCascadeDescription& description)
{
    FontDescription result;
    result.setUsedSize(description.usedSize());
    result.setFontSelectionRequest(description.fontSelectionRequest());
    result.setOrientation(description.orientation());
    result.setWidthVariant(description.widthVariant());
    result.setUsedLocale(description.usedLocale());
    result.setFeatures(resolveFontFeatures(description));
    result.setVariationSettings(FontVariationSettings { description.variationSettings() });
    result.setFontSynthesisWeight(description.fontSynthesisWeight());
    result.setFontSynthesisStyle(description.fontSynthesisStyle());
    result.setResolvedOpticalSizing(resolveOpticalSizing(description));
    result.setShouldAllowUserInstalledFonts(description.shouldAllowUserInstalledFonts());
    result.setFontPalette(description.fontPalette());
    result.setFontSizeAdjust(description.fontSizeAdjust());
    return result;
}

TextStream& operator<<(TextStream& ts, const FontFamily& family)
{
    ts << family.name;
    if (family.isGeneric())
        ts << " (generic)"_s;
    return ts;
}

TextStream& operator<<(TextStream& ts, const FontCascadeDescription& fontCascadeDescription)
{
    bool first = true;
    for (auto& family : fontCascadeDescription.families()) {
        if (!first)
            ts << ", "_s;
        ts << family;
        first = false;
    }

    ts << ", specified size "_s << fontCascadeDescription.computedSize();
    ts << ", used size "_s << fontCascadeDescription.usedSize();
    ts << ", is absolute size "_s << fontCascadeDescription.isAbsoluteSize();
    if (fontCascadeDescription.kerning() != Kerning::Auto)
        ts << ", kerning "_s << fontCascadeDescription.kerning();

    if (fontCascadeDescription.fontSmoothing() != FontSmoothingMode::Auto)
        ts << ", font smoothing "_s << fontCascadeDescription.fontSmoothing();

    ts << ", keyword size "_s << fontCascadeDescription.keywordSize();
    ts << ", has author specified non-generic primary font "_s << fontCascadeDescription.hasAuthorSpecifiedNonGenericPrimaryFont();

    return ts;
}

} // namespace WebCore
