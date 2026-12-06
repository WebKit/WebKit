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
#include <wtf/Platform.h>
#include <wtf/RefCountedFixedVector.h>

#if PLATFORM(COCOA)
#include <WebCore/FontFamilySpecificationCoreText.h>
#else
#include "FontFamilySpecificationNull.h"
#endif

namespace WTF {
class TextStream;
}

namespace WebCore {

enum class FontFamilyKind : bool { Specified, Generic };

struct FontFamily {
    RefPtr<AtomStringImpl> name;
    FontFamilyKind kind { FontFamilyKind::Generic };

    bool isGeneric() const { return kind == FontFamilyKind::Generic; }
    bool operator==(const FontFamily&) const = default;
};

#if PLATFORM(COCOA)
typedef FontFamilySpecificationCoreText FontFamilyPlatformSpecification;
#else
typedef FontFamilySpecificationNull FontFamilyPlatformSpecification;
#endif

typedef Variant<FontFamily, FontFamilyPlatformSpecification> FontFamilySpecification;

class Font;

class FontCascadeDescription : public FontDescription {
public:
    WEBCORE_EXPORT FontCascadeDescription();

    bool operator==(const FontCascadeDescription&) const;

    unsigned familyCount() const { return m_families->size(); }
    const FontFamily& firstFamily() const { return familyAt(0); }
    const FontFamily& familyAt(unsigned i) const LIFETIME_BOUND { return m_families.get()[i]; }
    RefCountedFixedVector<FontFamily>& families() const LIFETIME_BOUND { return m_families.get(); }

    NODELETE static bool familyNamesAreEqual(AtomStringImpl*, AtomStringImpl*);
    static unsigned familyNameHash(AtomStringImpl*);
    static RefPtr<StringImpl> foldedFamilyName(StringImpl*);

    unsigned effectiveFamilyCount() const;
    FontFamilySpecification effectiveFamilyAt(unsigned) const;

    float computedSize() const { return m_computedSize; }
    bool isAbsoluteSize() const { return m_isAbsoluteSize; }
    FontSelectionValue lighterWeight() const { return lighterWeight(weight()); }
    FontSelectionValue bolderWeight() const { return bolderWeight(weight()); }
    NODELETE static FontSelectionValue lighterWeight(FontSelectionValue);
    NODELETE static FontSelectionValue bolderWeight(FontSelectionValue);

    // only use fixed default size when there is only one font family, and that family is "monospace"
    bool useFixedDefaultSize() const { return familyCount() == 1 && firstFamily().name == monospaceFamily; }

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
    void setOneFamily(AtomStringImpl* familyName) { setOneFamily(FontFamily { familyName, FontFamilyKind::Specified }); }
    void setFamilies(const Vector<FontFamily>& families) { m_families = RefCountedFixedVector<FontFamily>::createFromVector(families); }
    void setFamilies(RefCountedFixedVector<FontFamily>& families) { m_families = families; }
    void setFamilies(Ref<RefCountedFixedVector<FontFamily>>&& families) { m_families = WTF::move(families); }
    void setComputedSize(float s) { m_computedSize = clampToFloat(s); }
    void setIsAbsoluteSize(bool s) { m_isAbsoluteSize = s; }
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
    Ref<RefCountedFixedVector<FontFamily>> m_families;

    // Computed CSS value. Independent of rendering issues such as integer rounding, minimum font sizes, and zooming. Used for "em" and "rem" units and CSS inheritance.
    float m_computedSize { 0 };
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
};

inline bool FontCascadeDescription::operator==(const FontCascadeDescription& other) const
{
    return static_cast<const FontDescription&>(*this) == static_cast<const FontDescription&>(other)
        && arePointingToEqualData(m_families, other.m_families)
        && m_computedSize == other.m_computedSize
        && m_isAbsoluteSize == other.m_isAbsoluteSize
        && m_kerning == other.m_kerning
        && m_keywordSize == other.m_keywordSize
        && m_fontSmoothing == other.m_fontSmoothing
        && m_hasAuthorSpecifiedNonGenericPrimaryFont == other.m_hasAuthorSpecifiedNonGenericPrimaryFont;
}

WTF::TextStream& operator<<(WTF::TextStream&, const FontFamily&);
WTF::TextStream& operator<<(WTF::TextStream&, const FontCascadeDescription&);

}
