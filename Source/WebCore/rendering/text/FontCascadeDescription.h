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
#include <WebCore/FontCascadeEnums.h>
#include <WebCore/FontDescription.h>
#include <WebCore/StyleFontFeatureSettings.h>
#include <WebCore/StyleFontKerning.h>
#include <WebCore/StyleFontOpticalSizing.h>
#include <WebCore/StyleFontPalette.h>
#include <WebCore/StyleFontSizeAdjust.h>
#include <WebCore/StyleFontSynthesisSmallCaps.h>
#include <WebCore/StyleFontSynthesisStyle.h>
#include <WebCore/StyleFontSynthesisWeight.h>
#include <WebCore/StyleFontVariantAlternates.h>
#include <WebCore/StyleFontVariantCaps.h>
#include <WebCore/StyleFontVariantEastAsian.h>
#include <WebCore/StyleFontVariantEmoji.h>
#include <WebCore/StyleFontVariantLigatures.h>
#include <WebCore/StyleFontVariantNumeric.h>
#include <WebCore/StyleFontVariantPosition.h>
#include <WebCore/StyleFontVariationSettings.h>
#include <WebCore/StyleTextAutospace.h>
#include <WebCore/StyleTextRendering.h>
#include <WebCore/StyleTextSpacingTrim.h>
#include <WebCore/StyleWebKitLocale.h>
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

    const Style::WebkitLocale& computedLocale() const LIFETIME_BOUND { return m_computedLocale; } // This is what you should be using for web-exposed things like -webkit-locale
    const AtomString& usedLocale() const LIFETIME_BOUND { return m_usedLocale; } // This is what you should be using for things like text shaping and font fallback
    UScriptCode script() const { return static_cast<UScriptCode>(m_script); }
    FontOrientation orientation() const { return static_cast<FontOrientation>(m_orientation); }
    NonCJKGlyphOrientation nonCJKGlyphOrientation() const { return static_cast<NonCJKGlyphOrientation>(m_nonCJKGlyphOrientation); }
    FontWidthVariant widthVariant() const { return static_cast<FontWidthVariant>(m_widthVariant); }
    Style::TextRendering textRenderingMode() const { return static_cast<Style::TextRendering>(m_textRendering); }
    Style::FontOpticalSizing opticalSizing() const { return static_cast<Style::FontOpticalSizing>(m_opticalSizing); }
    Style::TextSpacingTrim textSpacingTrim() const { return m_textSpacingTrim; }
    Style::TextAutospace textAutospace() const { return m_textAutospace; }
    const Style::FontFeatureSettings& featureSettings() const LIFETIME_BOUND { return m_featureSettings; }
    const Style::FontVariationSettings& variationSettings() const LIFETIME_BOUND { return m_variationSettings; }
    const Style::FontPalette& fontPalette() const LIFETIME_BOUND { return m_fontPalette; }
    Style::FontSizeAdjust fontSizeAdjust() const { return m_sizeAdjust; }
    AllowUserInstalledFonts shouldAllowUserInstalledFonts() const { return static_cast<AllowUserInstalledFonts>(m_shouldAllowUserInstalledFonts); }
    Style::FontVariantPosition variantPosition() const { return static_cast<Style::FontVariantPosition>(m_variantPosition); }
    Style::FontVariantCaps variantCaps() const { return static_cast<Style::FontVariantCaps>(m_variantCaps); }
    const Style::FontVariantAlternates& variantAlternates() const LIFETIME_BOUND { return m_variantAlternates; }
    Style::FontVariantEmoji variantEmoji() const { return static_cast<Style::FontVariantEmoji>(m_variantEmoji); }
    Style::FontVariantLigatures variantLigatures() const { return m_variantLigatures; }
    Style::FontVariantNumeric variantNumeric() const { return m_variantNumeric; }
    Style::FontVariantEastAsian variantEastAsian() const { return m_variantEastAsian; }
    NODELETE bool hasNormalVariantsExceptCaps() const;
    Style::FontSynthesisWeight fontSynthesisWeight() const { return static_cast<Style::FontSynthesisWeight>(m_fontSynthesisWeight); }
    Style::FontSynthesisStyle fontSynthesisStyle() const { return static_cast<Style::FontSynthesisStyle>(m_fontSynthesisStyle); }
    Style::FontSynthesisSmallCaps fontSynthesisSmallCaps() const { return static_cast<Style::FontSynthesisSmallCaps>(m_fontSynthesisCaps); }
    bool hasAutoFontSynthesisWeight() const { return fontSynthesisWeight() == Style::FontSynthesisWeight::Auto; }
    bool hasAutoFontSynthesisStyle() const { return fontSynthesisStyle() == Style::FontSynthesisStyle::Auto; }
    bool hasAutoFontSynthesisSmallCaps() const { return fontSynthesisSmallCaps() == Style::FontSynthesisSmallCaps::Auto; }
    bool shouldDisableLigaturesForSpacing() const { return m_shouldDisableLigaturesForSpacing; }
    bool hasFontVariantOrFeatureSettings() const { return !featureSettings().isNormal() || variantCaps() != Style::FontVariantCaps::Normal || !hasNormalVariantsExceptCaps(); }
    Style::FontKerning kerning() const { return static_cast<Style::FontKerning>(m_kerning); }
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
    void setComputedLocale(Style::WebkitLocale&&);
    void setOrientation(FontOrientation orientation) { m_orientation = std::to_underlying(orientation); }
    void setNonCJKGlyphOrientation(NonCJKGlyphOrientation orientation) { m_nonCJKGlyphOrientation = std::to_underlying(orientation); }
    void setWidthVariant(FontWidthVariant variant) { m_widthVariant = std::to_underlying(variant); } // Make sure new callers of this sync with FontPlatformData::isForTextCombine()!
    void setTextRenderingMode(Style::TextRendering rendering) { m_textRendering = std::to_underlying(rendering); }
    void setOpticalSizing(Style::FontOpticalSizing sizing) { m_opticalSizing = std::to_underlying(sizing); }
    void setTextSpacingTrim(Style::TextSpacingTrim v) { m_textSpacingTrim = v; }
    void setTextAutospace(Style::TextAutospace v) { m_textAutospace = v; }
    void setFeatureSettings(Style::FontFeatureSettings&& settings) { m_featureSettings = WTF::move(settings); }
    void setVariationSettings(Style::FontVariationSettings&& settings) { m_variationSettings = WTF::move(settings); }
    void setFontPalette(Style::FontPalette&& palette) { m_fontPalette = WTF::move(palette); }
    void setFontSizeAdjust(Style::FontSizeAdjust adjustment) { m_sizeAdjust = adjustment; }
    void setShouldAllowUserInstalledFonts(AllowUserInstalledFonts policy) { m_shouldAllowUserInstalledFonts = std::to_underlying(policy); }
    void setVariantPosition(Style::FontVariantPosition variant) { m_variantPosition = std::to_underlying(variant); }
    void setVariantCaps(Style::FontVariantCaps variant) { m_variantCaps = std::to_underlying(variant); }
    void setVariantAlternates(const Style::FontVariantAlternates& variant) { m_variantAlternates = variant; }
    void setVariantAlternates(Style::FontVariantAlternates&& variant) { m_variantAlternates = WTF::move(variant); }
    void setVariantEmoji(Style::FontVariantEmoji variant) { m_variantEmoji = std::to_underlying(variant); }
    void setVariantLigatures(Style::FontVariantLigatures variant) { m_variantLigatures = variant; }
    void setVariantNumeric(Style::FontVariantNumeric variant) { m_variantNumeric = variant; }
    void setVariantEastAsian(Style::FontVariantEastAsian variant) { m_variantEastAsian = variant; }
    void setFontSynthesisWeight(Style::FontSynthesisWeight value) { m_fontSynthesisWeight = std::to_underlying(value); }
    void setFontSynthesisStyle(Style::FontSynthesisStyle value) { m_fontSynthesisStyle = std::to_underlying(value); updatePenalizeObliqueFontSelection(); }
    void setFontSynthesisSmallCaps(Style::FontSynthesisSmallCaps value) { m_fontSynthesisCaps = std::to_underlying(value); }
    void setShouldDisableLigaturesForSpacing(bool shouldDisableLigaturesForSpacing) { m_shouldDisableLigaturesForSpacing = shouldDisableLigaturesForSpacing; }
    void setKerning(Style::FontKerning kerning) { m_kerning = static_cast<unsigned>(kerning); }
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
            && m_variantLigatures == other.m_variantLigatures
            && m_variantPosition == other.m_variantPosition
            && m_variantCaps == other.m_variantCaps
            && m_variantNumeric == other.m_variantNumeric
            && m_variantAlternates == other.m_variantAlternates
            && m_variantEastAsian == other.m_variantEastAsian
            && m_variantEmoji == other.m_variantEmoji
            && m_isAbsoluteSize == other.m_isAbsoluteSize;
    }

    NODELETE WEBCORE_EXPORT void resolveFontSizeAdjustFromFontIfNeeded(const Font&);

private:
    void updatePenalizeObliqueFontSelection()
    {
        m_fontSelectionRequest.penalizeObliqueFontSelection = fontSynthesisStyle() == Style::FontSynthesisStyle::ObliqueOnly && m_fontSelectionRequest.slopeAxis == FontStyleAxis::ital;
    }

    Ref<RefCountedFixedVector<FontFamily>> m_families;
    Style::WebkitLocale m_computedLocale;
    AtomString m_usedLocale;
    Style::FontFeatureSettings m_featureSettings;
    Style::FontVariationSettings m_variationSettings;
    Style::FontVariantAlternates m_variantAlternates;
    Style::FontPalette m_fontPalette;
    Style::FontSizeAdjust m_sizeAdjust;
    FontSelectionRequest m_fontSelectionRequest;
    float m_usedSize { 0 }; // Size adjusted for the minimum font size and the zoom factor.
    float m_usedZoomFactor { 1.0 };

    // Computed CSS value. Independent of rendering issues such as integer rounding, minimum font sizes, and zooming. Used for "em" and "rem" units and CSS inheritance.
    float m_computedSize { 0 };
    PREFERRED_TYPE(Style::FontVariantPosition) unsigned m_variantPosition : 2;
    PREFERRED_TYPE(Style::FontVariantCaps) unsigned m_variantCaps : 3;
    PREFERRED_TYPE(bool) unsigned m_shouldDisableLigaturesForSpacing : 1; // If letter-spacing is nonzero, we need to disable ligatures, which affects font preparation
    // Whether or not CSS specified an explicit size (logical sizes like "medium" don't count).
    unsigned m_isAbsoluteSize : 1;
    unsigned m_kerning : 2; // Style::FontKerning
    // We cache whether or not a font is currently represented by a CSS keyword (e.g., medium). If so,
    // then we can accurately translate across different generic families to adjust for different preference settings
    // (e.g., 13px monospace vs. 16px everything else). Sizes are 1-8 (like the HTML size values for <font>).
    unsigned m_keywordSize : 4;
    unsigned m_fontSmoothing : 2; // FontSmoothingMode
    // True if a web page specifies a non-generic font family as the first font family.
    unsigned m_hasAuthorSpecifiedNonGenericPrimaryFont : 1;
    PREFERRED_TYPE(Style::TextRendering) unsigned m_textRendering : 2;
    PREFERRED_TYPE(Style::FontOpticalSizing) unsigned m_opticalSizing : 1;
    PREFERRED_TYPE(NonCJKGlyphOrientation) unsigned m_nonCJKGlyphOrientation : 1; // Only used by vertical text. Determines the default orientation for non-ideograph glyphs.
    unsigned m_script : 7; // UScriptCode - Used to help choose an appropriate font for generic font families.
    PREFERRED_TYPE(Style::FontSynthesisSmallCaps) unsigned m_fontSynthesisCaps : 1;
    PREFERRED_TYPE(Style::FontVariantEmoji) unsigned m_variantEmoji : 2;
    PREFERRED_TYPE(FontOrientation) unsigned m_orientation : 1; // Whether the font is rendering on a horizontal line or a vertical line.
    PREFERRED_TYPE(FontWidthVariant) unsigned m_widthVariant : 2;
    PREFERRED_TYPE(Style::FontSynthesisWeight) unsigned m_fontSynthesisWeight : 1;
    PREFERRED_TYPE(Style::FontSynthesisStyle) unsigned m_fontSynthesisStyle : 2;
    PREFERRED_TYPE(AllowUserInstalledFonts) unsigned m_shouldAllowUserInstalledFonts : 1; // If this description is allowed to match a user-installed font

    Style::FontVariantLigatures m_variantLigatures;
    Style::FontVariantNumeric m_variantNumeric;
    Style::FontVariantEastAsian m_variantEastAsian;

    Style::TextSpacingTrim m_textSpacingTrim;
    Style::TextAutospace m_textAutospace;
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
        && m_variantPosition == other.m_variantPosition
        && m_variantCaps == other.m_variantCaps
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
        && m_variantLigatures == other.m_variantLigatures
        && m_variantNumeric == other.m_variantNumeric
        && m_variantEastAsian == other.m_variantEastAsian
        && m_textSpacingTrim == other.m_textSpacingTrim
        && m_textAutospace == other.m_textAutospace;
}

// Resolves the CSS values that platform font code needs.
FontDescription resolveFontDescription(const FontCascadeDescription&);

WTF::TextStream& operator<<(WTF::TextStream&, const FontFamily&);
WTF::TextStream& operator<<(WTF::TextStream&, const FontCascadeDescription&);

}
