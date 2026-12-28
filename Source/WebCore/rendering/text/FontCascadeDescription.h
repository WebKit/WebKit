/*
 * Copyright (C) 2000 Lars Knoll (knoll@kde.org)
 *           (C) 2000 Antti Koivisto (koivisto@kde.org)
 *           (C) 2000 Dirk Mueller (mueller@kde.org)
 * Copyright (C) 2003-2021 Apple Inc. All rights reserved.
 * Copyright (C) 2007 Nicholas Shanks <webkit@nickshanks.com>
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

#include <WebCore/CSSValueKeywords.h>
#include <WebCore/FontDescription.h>
#include <WebCore/TextSpacing.h>
#include <wtf/Platform.h>
#include <wtf/RefCountedFixedVector.h>

namespace WTF {
class TextStream;
}

namespace WebCore {

enum class FontFamilyKind : bool { Specified, Generic };

struct FontFamily {
    AtomString name;
    FontFamilyKind kind { FontFamilyKind::Generic };

    bool isGeneric() const { return kind == FontFamilyKind::Generic; }
    bool operator==(const FontFamily&) const = default;
};

class Font;

class FontCascadeDescription {
public:
    WEBCORE_EXPORT FontCascadeDescription();

    bool operator==(const FontCascadeDescription&) const;

    unsigned familyCount() const { return m_families->size(); }
    const FontFamily& firstFamily() const { return familyAt(0); }
    const FontFamily& familyAt(unsigned i) const LIFETIME_BOUND { return m_families.get()[i]; }
    RefCountedFixedVector<FontFamily>& families() const LIFETIME_BOUND { return m_families.get(); }

    float usedSize() const { return m_usedSize; }
    float usedZoomFactor() const { return m_usedZoomFactor; }
    float unzoomedUsedSize() const { return usedSize() / m_usedZoomFactor; }
    float computedSize() const { return m_computedSize; }
    bool isAbsoluteSize() const { return m_isAbsoluteSize; }
    const FontSelectionRequest& fontSelectionRequest() const LIFETIME_BOUND { return m_fontSelectionRequest; }
    FontSelectionValue weight() const { return m_fontSelectionRequest.weight; }
    FontSelectionValue width() const { return m_fontSelectionRequest.width; }
    std::optional<FontSelectionValue> fontStyleSlope() const { return m_fontSelectionRequest.slope; }
    FontStyleAxis fontStyleAxis() const { return m_fontSelectionRequest.slopeAxis; }
    FontSelectionValue lighterWeight() const { return lighterWeight(weight()); }
    FontSelectionValue bolderWeight() const { return bolderWeight(weight()); }
    NODELETE static FontSelectionValue lighterWeight(FontSelectionValue);
    NODELETE static FontSelectionValue bolderWeight(FontSelectionValue);

    // only use fixed default size when there is only one font family, and that family is "monospace"
    bool useFixedDefaultSize() const { return familyCount() == 1 && firstFamily().name == monospaceFamily; }

    const AtomString& computedLocale() const LIFETIME_BOUND { return m_computedLocale; } // This is what you should be using for web-exposed things like -webkit-locale
    const AtomString& usedLocale() const LIFETIME_BOUND { return m_usedLocale; } // This is what you should be using for things like text shaping and font fallback
    UScriptCode script() const { return static_cast<UScriptCode>(m_script); }
    FontOrientation orientation() const { return static_cast<FontOrientation>(m_orientation); }
    NonCJKGlyphOrientation nonCJKGlyphOrientation() const { return static_cast<NonCJKGlyphOrientation>(m_nonCJKGlyphOrientation); }
    FontWidthVariant widthVariant() const { return static_cast<FontWidthVariant>(m_widthVariant); }
    TextRenderingMode textRenderingMode() const { return static_cast<TextRenderingMode>(m_textRendering); }
    FontOpticalSizing opticalSizing() const { return static_cast<FontOpticalSizing>(m_opticalSizing); }
    TextSpacingTrim textSpacingTrim() const { return m_textSpacingTrim; }
    TextAutospace textAutospace() const { return m_textAutospace; }
    const FontFeatureSettings& featureSettings() const LIFETIME_BOUND { return m_featureSettings; }
    const FontVariationSettings& variationSettings() const LIFETIME_BOUND { return m_variationSettings; }
    const FontPalette& fontPalette() const LIFETIME_BOUND { return m_fontPalette; }
    FontSizeAdjust fontSizeAdjust() const { return m_sizeAdjust; }
    AllowUserInstalledFonts shouldAllowUserInstalledFonts() const { return static_cast<AllowUserInstalledFonts>(m_shouldAllowUserInstalledFonts); }
    FontVariantLigatures variantCommonLigatures() const { return static_cast<FontVariantLigatures>(m_variantCommonLigatures); }
    FontVariantLigatures variantDiscretionaryLigatures() const { return static_cast<FontVariantLigatures>(m_variantDiscretionaryLigatures); }
    FontVariantLigatures variantHistoricalLigatures() const { return static_cast<FontVariantLigatures>(m_variantHistoricalLigatures); }
    FontVariantLigatures variantContextualAlternates() const { return static_cast<FontVariantLigatures>(m_variantContextualAlternates); }
    FontVariantPosition variantPosition() const { return static_cast<FontVariantPosition>(m_variantPosition); }
    FontVariantCaps variantCaps() const { return static_cast<FontVariantCaps>(m_variantCaps); }
    FontVariantNumericFigure variantNumericFigure() const { return static_cast<FontVariantNumericFigure>(m_variantNumericFigure); }
    FontVariantNumericSpacing variantNumericSpacing() const { return static_cast<FontVariantNumericSpacing>(m_variantNumericSpacing); }
    FontVariantNumericFraction variantNumericFraction() const { return static_cast<FontVariantNumericFraction>(m_variantNumericFraction); }
    FontVariantNumericOrdinal variantNumericOrdinal() const { return static_cast<FontVariantNumericOrdinal>(m_variantNumericOrdinal); }
    FontVariantNumericSlashedZero variantNumericSlashedZero() const { return static_cast<FontVariantNumericSlashedZero>(m_variantNumericSlashedZero); }
    const FontVariantAlternates& variantAlternates() const LIFETIME_BOUND { return m_variantAlternates; }
    FontVariantEastAsianVariant variantEastAsianVariant() const { return static_cast<FontVariantEastAsianVariant>(m_variantEastAsianVariant); }
    FontVariantEastAsianWidth variantEastAsianWidth() const { return static_cast<FontVariantEastAsianWidth>(m_variantEastAsianWidth); }
    FontVariantEastAsianRuby variantEastAsianRuby() const { return static_cast<FontVariantEastAsianRuby>(m_variantEastAsianRuby); }
    FontVariantEmoji variantEmoji() const { return static_cast<FontVariantEmoji>(m_variantEmoji); }
    NODELETE FontVariantEastAsianValues variantEastAsian() const;
    NODELETE FontVariantNumericValues variantNumeric() const;
    NODELETE FontVariantLigaturesValues variantLigatures() const;
    FontVariantSettings variantSettings() const;
    FontSynthesisLonghandValue fontSynthesisWeight() const { return static_cast<FontSynthesisLonghandValue>(m_fontSynthesisWeight); }
    FontSynthesisStyleLonghandValue fontSynthesisStyle() const { return static_cast<FontSynthesisStyleLonghandValue>(m_fontSynthesisStyle); }
    FontSynthesisLonghandValue fontSynthesisSmallCaps() const { return static_cast<FontSynthesisLonghandValue>(m_fontSynthesisCaps); }
    bool hasAutoFontSynthesisWeight() const { return fontSynthesisWeight() == FontSynthesisLonghandValue::Auto; }
    bool hasAutoFontSynthesisStyle() const { return fontSynthesisStyle() == FontSynthesisStyleLonghandValue::Auto; }
    bool hasAutoFontSynthesisSmallCaps() const { return fontSynthesisSmallCaps() == FontSynthesisLonghandValue::Auto; }
    bool shouldDisableLigaturesForSpacing() const { return m_shouldDisableLigaturesForSpacing; }
    bool hasFontVariantOrFeatureSettings() const { return !featureSettings().isEmpty() || !variantSettings().isAllNormal(); }
    Kerning kerning() const { return static_cast<Kerning>(m_kerning); }
    unsigned keywordSize() const { return m_keywordSize; }
    CSSValueID keywordSizeAsIdentifier() const
    {
        CSSValueID identifier = m_keywordSize ? static_cast<CSSValueID>(std::to_underlying(CSSValueID::XxSmall) + m_keywordSize - 1) : CSSValueID::Invalid;
        ASSERT(identifier == CSSValueID::Invalid || (identifier >= CSSValueID::XxSmall && identifier <= CSSValueID::XxxLarge));
        return identifier;
    }
    FontSmoothingMode fontSmoothing() const { return static_cast<FontSmoothingMode>(m_fontSmoothing); }
    NODELETE FontSmoothingMode usedFontSmoothing() const;
    // Used by RenderText::computeUseBackslashAsYenSymbol. In Japanese encodings
    // (EUC-JP, Shift_JIS, etc.), the backslash byte (0x5C) maps to the yen sign.
    // When the CSS author (or canvas font string) explicitly chose a non-generic
    // primary font, WebKit respects that font's backslash glyph rather than
    // substituting yen. Only the primary font matters because it represents the
    // author's primary typographic choice.
    bool hasAuthorSpecifiedNonGenericPrimaryFont() const { return m_hasAuthorSpecifiedNonGenericPrimaryFont; }

    void setOneFamily(FontFamily&& family) { ASSERT(m_families->size() == 1); m_families.get()[0] = WTF::move(family); }
    void setOneFamily(const FontFamily& family) { ASSERT(m_families->size() == 1); m_families.get()[0] = family; }
    void setOneFamily(const AtomString& familyName) { setOneFamily(FontFamily { familyName, FontFamilyKind::Specified }); }
    void setFamilies(const Vector<FontFamily>& families) { m_families = RefCountedFixedVector<FontFamily>::createFromVector(families); }
    void setFamilies(RefCountedFixedVector<FontFamily>& families) { m_families = families; }
    void setFamilies(Ref<RefCountedFixedVector<FontFamily>>&& families) { m_families = WTF::move(families); }
    void setUsedSize(float size, float zoom = 1.0f) { m_usedSize = clampToFloat(size); m_usedZoomFactor = zoom; }
    void setComputedSize(float size) { m_computedSize = clampToFloat(size); }
    void setIsAbsoluteSize(bool s) { m_isAbsoluteSize = s; }
    void setWeight(FontSelectionValue weight) { m_fontSelectionRequest.weight = weight; }
    void setWidth(FontSelectionValue width) { m_fontSelectionRequest.width = width; }
    void setFontStyleSlope(std::optional<FontSelectionValue> slope) { m_fontSelectionRequest.slope = slope; }
    void setFontStyleAxis(FontStyleAxis axis) { m_fontSelectionRequest.slopeAxis = axis; updatePenalizeObliqueFontSelection(); }
    void setIsItalic(bool isItalic) { setFontStyleSlope(isItalic ? std::optional<FontSelectionValue> { italicValue() } : std::optional<FontSelectionValue> { }); }
    void setComputedLocale(const AtomString&);
    void setOrientation(FontOrientation orientation) { m_orientation = std::to_underlying(orientation); }
    void setNonCJKGlyphOrientation(NonCJKGlyphOrientation orientation) { m_nonCJKGlyphOrientation = std::to_underlying(orientation); }
    void setWidthVariant(FontWidthVariant variant) { m_widthVariant = std::to_underlying(variant); } // Make sure new callers of this sync with FontPlatformData::isForTextCombine()!
    void setTextRenderingMode(TextRenderingMode rendering) { m_textRendering = std::to_underlying(rendering); }
    void setOpticalSizing(FontOpticalSizing sizing) { m_opticalSizing = std::to_underlying(sizing); }
    void setTextSpacingTrim(TextSpacingTrim v) { m_textSpacingTrim = v; }
    void setTextAutospace(TextAutospace v) { m_textAutospace = v; }
    void setFeatureSettings(FontFeatureSettings&& settings) { m_featureSettings = WTF::move(settings); }
    void setVariationSettings(FontVariationSettings&& settings) { m_variationSettings = WTF::move(settings); }
    void setFontPalette(const FontPalette& palette) { m_fontPalette = palette; }
    void setFontSizeAdjust(FontSizeAdjust adjustment) { m_sizeAdjust = adjustment; }
    void setShouldAllowUserInstalledFonts(AllowUserInstalledFonts policy) { m_shouldAllowUserInstalledFonts = std::to_underlying(policy); }
    void setVariantCommonLigatures(FontVariantLigatures variant) { m_variantCommonLigatures = std::to_underlying(variant); }
    void setVariantDiscretionaryLigatures(FontVariantLigatures variant) { m_variantDiscretionaryLigatures = std::to_underlying(variant); }
    void setVariantHistoricalLigatures(FontVariantLigatures variant) { m_variantHistoricalLigatures = std::to_underlying(variant); }
    void setVariantContextualAlternates(FontVariantLigatures variant) { m_variantContextualAlternates = std::to_underlying(variant); }
    void setVariantPosition(FontVariantPosition variant) { m_variantPosition = std::to_underlying(variant); }
    void setVariantCaps(FontVariantCaps variant) { m_variantCaps = std::to_underlying(variant); }
    void setVariantNumericFigure(FontVariantNumericFigure variant) { m_variantNumericFigure = std::to_underlying(variant); }
    void setVariantNumericSpacing(FontVariantNumericSpacing variant) { m_variantNumericSpacing = std::to_underlying(variant); }
    void setVariantNumericFraction(FontVariantNumericFraction variant) { m_variantNumericFraction = std::to_underlying(variant); }
    void setVariantNumericOrdinal(FontVariantNumericOrdinal variant) { m_variantNumericOrdinal = std::to_underlying(variant); }
    void setVariantNumericSlashedZero(FontVariantNumericSlashedZero variant) { m_variantNumericSlashedZero = std::to_underlying(variant); }
    void setVariantAlternates(const FontVariantAlternates& variant) { m_variantAlternates = variant; }
    void setVariantAlternates(FontVariantAlternates&& variant) { m_variantAlternates = WTF::move(variant); }
    void setVariantEastAsianVariant(FontVariantEastAsianVariant variant) { m_variantEastAsianVariant = std::to_underlying(variant); }
    void setVariantEastAsianWidth(FontVariantEastAsianWidth variant) { m_variantEastAsianWidth = std::to_underlying(variant); }
    void setVariantEastAsianRuby(FontVariantEastAsianRuby variant) { m_variantEastAsianRuby = std::to_underlying(variant); }
    void setVariantEmoji(FontVariantEmoji variant) { m_variantEmoji = std::to_underlying(variant); }
    NODELETE void setVariantEastAsian(FontVariantEastAsianValues);
    NODELETE void setVariantNumeric(FontVariantNumericValues);
    NODELETE void setVariantLigatures(FontVariantLigaturesValues);
    void setFontSynthesisWeight(FontSynthesisLonghandValue value) { m_fontSynthesisWeight = std::to_underlying(value); }
    void setFontSynthesisStyle(FontSynthesisStyleLonghandValue value) { m_fontSynthesisStyle = std::to_underlying(value); updatePenalizeObliqueFontSelection(); }
    void setFontSynthesisSmallCaps(FontSynthesisLonghandValue value) { m_fontSynthesisCaps = std::to_underlying(value); }
    void setShouldDisableLigaturesForSpacing(bool shouldDisableLigaturesForSpacing) { m_shouldDisableLigaturesForSpacing = shouldDisableLigaturesForSpacing; }
    void setKerning(Kerning kerning) { m_kerning = static_cast<unsigned>(kerning); }
    void setKeywordSize(unsigned size)
    {
        ASSERT(size <= 8);
        m_keywordSize = size;
        ASSERT(m_keywordSize == size); // Make sure it fits in the bitfield.
    }
    void setKeywordSizeFromIdentifier(CSSValueID identifier)
    {
        ASSERT(identifier == CSSValueID::Invalid || (identifier >= CSSValueID::XxSmall && identifier <= CSSValueID::XxxLarge));
        static_assert(std::to_underlying(CSSValueID::XxxLarge) - std::to_underlying(CSSValueID::XxSmall) + 1 == 8, "Maximum keyword size should be 8.");
        setKeywordSize(identifier != CSSValueID::Invalid ? std::to_underlying(identifier) - std::to_underlying(CSSValueID::XxSmall) + 1 : 0);
    }
    void setFontSmoothing(FontSmoothingMode smoothing) { m_fontSmoothing = static_cast<unsigned>(smoothing); }
    void setHasAuthorSpecifiedNonGenericPrimaryFont(bool value) { m_hasAuthorSpecifiedNonGenericPrimaryFont = value; }

    NODELETE bool familiesEqualForTextAutoSizing(const FontCascadeDescription& other) const;

    bool equalForTextAutoSizing(const FontCascadeDescription& other) const
    {
        return familiesEqualForTextAutoSizing(other)
            && m_computedSize == other.m_computedSize
            && variantSettings() == other.variantSettings()
            && m_isAbsoluteSize == other.m_isAbsoluteSize;
    }

    NODELETE WEBCORE_EXPORT void resolveFontSizeAdjustFromFontIfNeeded(const Font&);

private:
    void updatePenalizeObliqueFontSelection()
    {
        m_fontSelectionRequest.penalizeObliqueFontSelection = fontSynthesisStyle() == FontSynthesisStyleLonghandValue::ObliqueOnly && m_fontSelectionRequest.slopeAxis == FontStyleAxis::ital;
    }

    Ref<RefCountedFixedVector<FontFamily>> m_families;
    AtomString m_computedLocale;
    AtomString m_usedLocale;
    FontFeatureSettings m_featureSettings;
    FontVariationSettings m_variationSettings;
    FontVariantAlternates m_variantAlternates;
    FontPalette m_fontPalette;
    FontSizeAdjust m_sizeAdjust;
    FontSelectionRequest m_fontSelectionRequest;
    float m_usedSize { 0 }; // Size adjusted for the minimum font size and the zoom factor.
    float m_usedZoomFactor { 1.0 };

    // Computed CSS value. Independent of rendering issues such as integer rounding, minimum font sizes, and zooming. Used for "em" and "rem" units and CSS inheritance.
    float m_computedSize { 0 };
    PREFERRED_TYPE(FontVariantLigatures) unsigned m_variantCommonLigatures : 2;
    PREFERRED_TYPE(FontVariantLigatures) unsigned m_variantDiscretionaryLigatures : 2;
    PREFERRED_TYPE(FontVariantLigatures) unsigned m_variantHistoricalLigatures : 2;
    PREFERRED_TYPE(FontVariantLigatures) unsigned m_variantContextualAlternates : 2;
    PREFERRED_TYPE(FontVariantPosition) unsigned m_variantPosition : 2;
    PREFERRED_TYPE(FontVariantCaps) unsigned m_variantCaps : 3;
    PREFERRED_TYPE(FontVariantNumericFigure) unsigned m_variantNumericFigure : 2;
    PREFERRED_TYPE(FontVariantNumericSpacing) unsigned m_variantNumericSpacing : 2;
    PREFERRED_TYPE(FontVariantNumericFraction) unsigned m_variantNumericFraction : 2;
    PREFERRED_TYPE(FontVariantNumericOrdinal) unsigned m_variantNumericOrdinal : 1;
    PREFERRED_TYPE(FontVariantNumericSlashedZero) unsigned m_variantNumericSlashedZero : 1;
    PREFERRED_TYPE(FontVariantEastAsianVariant) unsigned m_variantEastAsianVariant : 3;
    PREFERRED_TYPE(FontVariantEastAsianWidth) unsigned m_variantEastAsianWidth : 2;
    PREFERRED_TYPE(FontVariantEastAsianRuby) unsigned m_variantEastAsianRuby : 1;
    PREFERRED_TYPE(bool) unsigned m_shouldDisableLigaturesForSpacing : 1; // If letter-spacing is nonzero, we need to disable ligatures, which affects font preparation
    // Whether or not CSS specified an explicit size (logical sizes like "medium" don't count).
    unsigned m_isAbsoluteSize : 1;
    unsigned m_kerning : 2; // Kerning
    // We cache whether or not a font is currently represented by a CSS keyword (e.g., medium). If so,
    // then we can accurately translate across different generic families to adjust for different preference settings
    // (e.g., 13px monospace vs. 16px everything else). Sizes are 1-8 (like the HTML size values for <font>).
    unsigned m_keywordSize : 4;
    unsigned m_fontSmoothing : 2; // FontSmoothingMode
    // True if a web page specifies a non-generic font family as the first font family.
    unsigned m_hasAuthorSpecifiedNonGenericPrimaryFont : 1;
    PREFERRED_TYPE(TextRenderingMode) unsigned m_textRendering : 2;
    PREFERRED_TYPE(FontOpticalSizing) unsigned m_opticalSizing : 1;
    PREFERRED_TYPE(NonCJKGlyphOrientation) unsigned m_nonCJKGlyphOrientation : 1; // Only used by vertical text. Determines the default orientation for non-ideograph glyphs.
    unsigned m_script : 7; // UScriptCode - Used to help choose an appropriate font for generic font families.
    PREFERRED_TYPE(FontSynthesisLonghandValue) unsigned m_fontSynthesisCaps : 1;
    PREFERRED_TYPE(FontVariantEmoji) unsigned m_variantEmoji : 2;
    PREFERRED_TYPE(FontOrientation) unsigned m_orientation : 1; // Whether the font is rendering on a horizontal line or a vertical line.
    PREFERRED_TYPE(FontWidthVariant) unsigned m_widthVariant : 2;
    PREFERRED_TYPE(FontSynthesisLonghandValue) unsigned m_fontSynthesisWeight : 1;
    PREFERRED_TYPE(FontSynthesisStyleLonghandValue) unsigned m_fontSynthesisStyle : 2;
    PREFERRED_TYPE(AllowUserInstalledFonts) unsigned m_shouldAllowUserInstalledFonts : 1; // If this description is allowed to match a user-installed font

    TextSpacingTrim m_textSpacingTrim;
    TextAutospace m_textAutospace;
};

inline bool FontCascadeDescription::operator==(const FontCascadeDescription& other) const
{
    return arePointingToEqualData(m_families, other.m_families)
        && m_computedLocale == other.m_computedLocale
        && m_usedLocale == other.m_usedLocale
        && m_featureSettings == other.m_featureSettings
        && m_variationSettings == other.m_variationSettings
        && m_variantAlternates == other.m_variantAlternates
        && m_fontPalette == other.m_fontPalette
        && m_sizeAdjust == other.m_sizeAdjust
        && m_fontSelectionRequest == other.m_fontSelectionRequest
        && m_usedSize == other.m_usedSize
        && m_variantCommonLigatures == other.m_variantCommonLigatures
        && m_variantDiscretionaryLigatures == other.m_variantDiscretionaryLigatures
        && m_variantHistoricalLigatures == other.m_variantHistoricalLigatures
        && m_variantContextualAlternates == other.m_variantContextualAlternates
        && m_variantPosition == other.m_variantPosition
        && m_variantCaps == other.m_variantCaps
        && m_variantNumericFigure == other.m_variantNumericFigure
        && m_variantNumericSpacing == other.m_variantNumericSpacing
        && m_variantNumericFraction == other.m_variantNumericFraction
        && m_variantNumericOrdinal == other.m_variantNumericOrdinal
        && m_variantNumericSlashedZero == other.m_variantNumericSlashedZero
        && m_variantEastAsianVariant == other.m_variantEastAsianVariant
        && m_variantEastAsianWidth == other.m_variantEastAsianWidth
        && m_variantEastAsianRuby == other.m_variantEastAsianRuby
        && m_shouldDisableLigaturesForSpacing == other.m_shouldDisableLigaturesForSpacing
        && m_usedZoomFactor == other.m_usedZoomFactor
        && m_computedSize == other.m_computedSize
        && m_isAbsoluteSize == other.m_isAbsoluteSize
        && m_kerning == other.m_kerning
        && m_keywordSize == other.m_keywordSize
        && m_fontSmoothing == other.m_fontSmoothing
        && m_hasAuthorSpecifiedNonGenericPrimaryFont == other.m_hasAuthorSpecifiedNonGenericPrimaryFont
        && m_textRendering == other.m_textRendering
        && m_opticalSizing == other.m_opticalSizing
        && m_nonCJKGlyphOrientation == other.m_nonCJKGlyphOrientation
        && m_script == other.m_script
        && m_fontSynthesisCaps == other.m_fontSynthesisCaps
        && m_variantEmoji == other.m_variantEmoji
        && m_orientation == other.m_orientation
        && m_widthVariant == other.m_widthVariant
        && m_fontSynthesisWeight == other.m_fontSynthesisWeight
        && m_fontSynthesisStyle == other.m_fontSynthesisStyle
        && m_shouldAllowUserInstalledFonts == other.m_shouldAllowUserInstalledFonts
        && m_textSpacingTrim == other.m_textSpacingTrim
        && m_textAutospace == other.m_textAutospace;
}

// Resolves the CSS values that platform font code needs.
FontDescription resolveFontDescription(const FontCascadeDescription&);

WTF::TextStream& operator<<(WTF::TextStream&, const FontFamily&);
WTF::TextStream& operator<<(WTF::TextStream&, const FontCascadeDescription&);

}
