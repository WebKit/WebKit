/*
 * Copyright (C) 2000 Lars Knoll (knoll@kde.org)
 *           (C) 2000 Antti Koivisto (koivisto@kde.org)
 *           (C) 2000 Dirk Mueller (mueller@kde.org)
 * Copyright (C) 2003-2026 Apple Inc. All rights reserved.
 * Copyright (C) 2007 Nicholas Shanks <webkit@nickshanks.com>
 * Copyright (C) 2025 Samuel Weinig <sam@webkit.org>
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

#include <WebCore/CSSPrimitiveNumericRange.h>
#include <WebCore/FontPalette.h>
#include <WebCore/FontSelectionAlgorithm.h>
#include <WebCore/FontSizeAdjust.h>
#include <WebCore/FontTaggedSettings.h>
#include <WebCore/TextFlags.h>
#include <WebCore/WebKitFontFamilyNames.h>
#include <unicode/uscript.h>
#include <wtf/MathExtras.h>

#if PLATFORM(COCOA)
#include <WebCore/FontFamilySpecificationCoreText.h>
#else
#include "FontFamilySpecificationNull.h"
#endif

namespace WebCore {

using namespace WebKitFontFamilyNames;

#if PLATFORM(COCOA)
using FontFamilyPlatformSpecification = FontFamilySpecificationCoreText;
#else
using FontFamilyPlatformSpecification = FontFamilySpecificationNull;
#endif

class FontDescription {
public:
    WEBCORE_EXPORT FontDescription();

    bool operator==(const FontDescription&) const = default;

    float usedSize() const { return m_usedSize; }
    // Adjusted size regarding @font-face size-adjust but not regarding font-size-adjust. The latter adjustment is done with updateSizeWithFontSizeAdjust() after the font's creation.
    NODELETE float adjustedSizeForFontFace(float) const;
    std::optional<FontSelectionValue> fontStyleSlope() const { return m_fontSelectionRequest.slope; }
    FontSelectionValue width() const { return m_fontSelectionRequest.width; }
    FontSelectionValue weight() const { return m_fontSelectionRequest.weight; }
    const FontSelectionRequest& fontSelectionRequest() const LIFETIME_BOUND { return m_fontSelectionRequest; }
    TextRenderingMode textRenderingMode() const { return static_cast<TextRenderingMode>(m_textRendering); }
    UScriptCode script() const { return static_cast<UScriptCode>(m_script); }
    const AtomString& usedLocale() const LIFETIME_BOUND { return m_usedLocale; } // This is what you should be using for things like text shaping and font fallback

    FontOrientation orientation() const { return static_cast<FontOrientation>(m_orientation); }
    NonCJKGlyphOrientation nonCJKGlyphOrientation() const { return static_cast<NonCJKGlyphOrientation>(m_nonCJKGlyphOrientation); }
    FontWidthVariant widthVariant() const { return static_cast<FontWidthVariant>(m_widthVariant); }
    const FontFeatureSettings& features() const LIFETIME_BOUND { return m_features; }
    const FontVariationSettings& variationSettings() const LIFETIME_BOUND { return m_variationSettings; }
    FontSynthesisLonghandValue fontSynthesisWeight() const { return static_cast<FontSynthesisLonghandValue>(m_fontSynthesisWeight); }
    FontSynthesisStyleLonghandValue fontSynthesisStyle() const { return static_cast<FontSynthesisStyleLonghandValue>(m_fontSynthesisStyle); }
    FontSynthesisLonghandValue fontSynthesisSmallCaps() const { return static_cast<FontSynthesisLonghandValue>(m_fontSynthesisCaps); }
    bool hasAutoFontSynthesisWeight() const { return fontSynthesisWeight() == FontSynthesisLonghandValue::Auto; }
    bool hasAutoFontSynthesisStyle() const { return fontSynthesisStyle() == FontSynthesisStyleLonghandValue::Auto; }
    bool hasAutoFontSynthesisSmallCaps() const { return fontSynthesisSmallCaps() == FontSynthesisLonghandValue::Auto; }
    bool allowsItalicOrObliqueFontSynthesisStyle() const
    {
        auto synthesisStyle = fontSynthesisStyle();
        if (synthesisStyle == FontSynthesisStyleLonghandValue::None)
            return false;
        return !(synthesisStyle == FontSynthesisStyleLonghandValue::ObliqueOnly && m_fontSelectionRequest.slopeAxis == FontStyleAxis::ital);
    }
    FontVariantEmoji variantEmoji() const { return static_cast<FontVariantEmoji>(m_variantEmoji); }
    FontOpticalSizing opticalSizing() const { return static_cast<FontOpticalSizing>(m_opticalSizing); }
    FontStyleAxis fontStyleAxis() const { return m_fontSelectionRequest.slopeAxis; }
    AllowUserInstalledFonts shouldAllowUserInstalledFonts() const { return static_cast<AllowUserInstalledFonts>(m_shouldAllowUserInstalledFonts); }
    const FontPalette& fontPalette() const LIFETIME_BOUND { return m_fontPalette; }
    FontSizeAdjust fontSizeAdjust() const { return m_sizeAdjust; }

    void setUsedSize(float s) { m_usedSize = clampToFloat(s); }
    void setFontStyleAxis(FontStyleAxis axis) { m_fontSelectionRequest.slopeAxis = axis; updatePenalizeObliqueFontSelection(); }
    void setFontStyleSlope(std::optional<FontSelectionValue> slope) { m_fontSelectionRequest.slope = slope; }
    void setIsItalic(bool isItalic) { setFontStyleSlope(isItalic ? std::optional<FontSelectionValue> { italicValue() } : std::optional<FontSelectionValue> { }); }
    void setWeight(FontSelectionValue weight) { m_fontSelectionRequest.weight = weight; }
    void setWidth(FontSelectionValue width) { m_fontSelectionRequest.width = width; }
    void setTextRenderingMode(TextRenderingMode rendering) { m_textRendering = std::to_underlying(rendering); }
    void setOrientation(FontOrientation orientation) { m_orientation = std::to_underlying(orientation); }
    void setNonCJKGlyphOrientation(NonCJKGlyphOrientation orientation) { m_nonCJKGlyphOrientation = std::to_underlying(orientation); }
    void setWidthVariant(FontWidthVariant widthVariant) { m_widthVariant = std::to_underlying(widthVariant); } // Make sure new callers of this sync with FontPlatformData::isForTextCombine()!
    void setScript(UScriptCode script) { m_script = script; }
    void setUsedLocale(const AtomString& locale) { m_usedLocale = locale; }
    void setFeatures(FontFeatureSettings&& features) { m_features = WTF::move(features); }
    void setVariationSettings(FontVariationSettings&& settings) { m_variationSettings = WTF::move(settings); }
    void setFontSynthesisWeight(FontSynthesisLonghandValue value) { m_fontSynthesisWeight =  std::to_underlying(value); }
    void setFontSynthesisStyle(FontSynthesisStyleLonghandValue value) { m_fontSynthesisStyle = std::to_underlying(value); updatePenalizeObliqueFontSelection(); }
    void setFontSynthesisSmallCaps(FontSynthesisLonghandValue value) { m_fontSynthesisCaps = std::to_underlying(value); }
    void setVariantEmoji(FontVariantEmoji variant) { m_variantEmoji = std::to_underlying(variant); }
    void setOpticalSizing(FontOpticalSizing sizing) { m_opticalSizing = std::to_underlying(sizing); }
    void setShouldAllowUserInstalledFonts(AllowUserInstalledFonts shouldAllowUserInstalledFonts) { m_shouldAllowUserInstalledFonts = std::to_underlying(shouldAllowUserInstalledFonts); }
    void setFontPalette(const FontPalette& fontPalette) { m_fontPalette = fontPalette; }
    void setFontSizeAdjust(FontSizeAdjust fontSizeAdjust) { m_sizeAdjust = fontSizeAdjust; }

    static AtomString platformResolveGenericFamily(UScriptCode, const AtomString& locale, const AtomString& familyName);

    std::optional<Vector<FontFamilyPlatformSpecification>> platformSystemFontFamilies(const AtomString& familyName) const;

private:
    void updatePenalizeObliqueFontSelection()
    {
        m_fontSelectionRequest.penalizeObliqueFontSelection = fontSynthesisStyle() == FontSynthesisStyleLonghandValue::ObliqueOnly && m_fontSelectionRequest.slopeAxis == FontStyleAxis::ital;
    }

    // FIXME: Investigate moving these into their own object on the heap (to save memory).
    FontFeatureSettings m_features;
    FontVariationSettings m_variationSettings;
    FontPalette m_fontPalette;
    FontSizeAdjust m_sizeAdjust;
    AtomString m_usedLocale;

    FontSelectionRequest m_fontSelectionRequest;
    float m_usedSize { 0 }; // Size adjusted for the minimum font size and the zoom factor.

    PREFERRED_TYPE(FontOrientation) unsigned m_orientation : 1; // Whether the font is rendering on a horizontal line or a vertical line.
    PREFERRED_TYPE(NonCJKGlyphOrientation) unsigned m_nonCJKGlyphOrientation : 1; // Only used by vertical text. Determines the default orientation for non-ideograph glyphs.
    PREFERRED_TYPE(FontWidthVariant) unsigned m_widthVariant : 2;
    PREFERRED_TYPE(TextRenderingMode) unsigned m_textRendering : 2;
    unsigned m_script : 7; // UScriptCode - Used to help choose an appropriate font for generic font families.
    PREFERRED_TYPE(FontSynthesisLonghandValue) unsigned m_fontSynthesisWeight : 1;
    PREFERRED_TYPE(FontSynthesisStyleLonghandValue) unsigned m_fontSynthesisStyle : 2;
    PREFERRED_TYPE(FontSynthesisLonghandValue) unsigned m_fontSynthesisCaps : 1;
    PREFERRED_TYPE(FontVariantEmoji) unsigned m_variantEmoji : 2;
    PREFERRED_TYPE(FontOpticalSizing) unsigned m_opticalSizing : 1;
    PREFERRED_TYPE(AllowUserInstalledFonts) unsigned m_shouldAllowUserInstalledFonts : 1; // If this description is allowed to match a user-installed font
};

NODELETE FontStyleAxis variationStyleAxis(const FontDescription&, const FontSelectionSpecifiedCapabilities& faceCapabilities);

} // namespace WebCore
