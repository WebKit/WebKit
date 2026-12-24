/*
 * Copyright (C) 2026 Samuel Weinig <sam@webkit.org>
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

#include <WebCore/FontDescription.h>
#include <WebCore/FontTaggedSettings.h>
#include <wtf/HashTraits.h>
#include <wtf/Hasher.h>
#include <wtf/PointerComparison.h>
#include <wtf/RefCounted.h>
#include <wtf/TZoneMalloc.h>
#include <wtf/text/AtomString.h>

namespace WebCore {

struct FontDescriptionKeyRareData : public RefCounted<FontDescriptionKeyRareData> {
    WTF_MAKE_TZONE_ALLOCATED(FontDescriptionKeyRareData);
public:
    static Ref<FontDescriptionKeyRareData> create(FontFeatureSettings&& features, FontVariationSettings&& variationSettings, FontPalette&& fontPalette, FontSizeAdjust&& fontSizeAdjust)
    {
        return adoptRef(*new FontDescriptionKeyRareData(WTF::move(features), WTF::move(variationSettings), WTF::move(fontPalette), WTF::move(fontSizeAdjust)));
    }

    const FontFeatureSettings& features() const LIFETIME_BOUND
    {
        return m_features;
    }

    const FontVariationSettings& variationSettings() const LIFETIME_BOUND
    {
        return m_variationSettings;
    }

    const FontPalette& fontPalette() const LIFETIME_BOUND
    {
        return m_fontPalette;
    }

    const FontSizeAdjust& fontSizeAdjust() const LIFETIME_BOUND
    {
        return m_fontSizeAdjust;
    }

    bool operator==(const FontDescriptionKeyRareData& other) const
    {
        return m_features == other.m_features
            && m_variationSettings == other.m_variationSettings
            && m_fontPalette == other.m_fontPalette
            && m_fontSizeAdjust == other.m_fontSizeAdjust;
    }

private:
    FontDescriptionKeyRareData(FontFeatureSettings&& features, FontVariationSettings&& variationSettings, FontPalette&& fontPalette, FontSizeAdjust&& fontSizeAdjust)
        : m_features(WTF::move(features))
        , m_variationSettings(WTF::move(variationSettings))
        , m_fontPalette(WTF::move(fontPalette))
        , m_fontSizeAdjust(WTF::move(fontSizeAdjust))
    {
    }

    FontFeatureSettings m_features;
    FontVariationSettings m_variationSettings;
    FontPalette m_fontPalette;
    FontSizeAdjust m_fontSizeAdjust;
};

inline void add(Hasher& hasher, const FontDescriptionKeyRareData& key)
{
    add(hasher, key.features(), key.variationSettings(), key.fontPalette(), key.fontSizeAdjust());
}

// This key contains the FontDescription fields other than family that matter when fetching FontDatas (platform fonts).
struct FontDescriptionKey {
    FontDescriptionKey() = default;

    FontDescriptionKey(const FontDescription& description)
        : m_size(description.usedSize())
        , m_fontSelectionRequest(description.fontSelectionRequest())
        , m_flags(makeFlagsKey(description))
        , m_locale(description.usedLocale())
    {
        auto features = description.features();
        auto variationSettings = description.variationSettings();
        auto fontPalette = description.fontPalette();
        auto fontSizeAdjust = description.fontSizeAdjust();
        if (!features.isEmpty() || !variationSettings.isEmpty() || !fontPalette.isNormal() || !fontSizeAdjust.isNone())
            lazyInitialize(m_rareData, FontDescriptionKeyRareData::create(WTF::move(features), WTF::move(variationSettings), WTF::move(fontPalette), WTF::move(fontSizeAdjust)));
    }

    explicit FontDescriptionKey(WTF::HashTableDeletedValueType)
        : m_isDeletedValue(true)
    { }

    bool operator==(const FontDescriptionKey& other) const
    {
        return m_isDeletedValue == other.m_isDeletedValue
            && m_size == other.m_size
            && m_fontSelectionRequest == other.m_fontSelectionRequest
            && m_flags == other.m_flags
            && m_locale == other.m_locale
            && arePointingToEqualData(m_rareData, other.m_rareData);
    }

    bool isHashTableDeletedValue() const { return m_isDeletedValue; }
    static constexpr bool safeToCompareToHashTableEmptyOrDeletedValue = true;

    friend void add(Hasher&, const FontDescriptionKey&);

private:
    static unsigned makeFlagsKey(const FontDescription& description)
    {
        return static_cast<unsigned>(description.script()) << 14
            | static_cast<unsigned>(description.variantEmoji()) << 12
            | static_cast<unsigned>(description.shouldAllowUserInstalledFonts()) << 11
            | static_cast<unsigned>(description.opticalSizing()) << 10
            | static_cast<unsigned>(description.textRenderingMode()) << 8
            | static_cast<unsigned>(description.fontSynthesisSmallCaps()) << 7
            | static_cast<unsigned>(description.fontSynthesisStyle()) << 5
            | static_cast<unsigned>(description.fontSynthesisWeight()) << 4
            | static_cast<unsigned>(description.widthVariant()) << 2
            | static_cast<unsigned>(description.nonCJKGlyphOrientation()) << 1
            | static_cast<unsigned>(description.orientation()) << 0;
    }

    bool m_isDeletedValue { false };
    float m_size { 0 };
    FontSelectionRequest m_fontSelectionRequest;
    unsigned m_flags { 0 };
    AtomString m_locale;
    RefPtr<FontDescriptionKeyRareData> m_rareData;
};

inline void add(Hasher& hasher, const FontDescriptionKey& key)
{
    add(hasher, key.m_size, key.m_fontSelectionRequest, key.m_flags, key.m_locale);
    if (RefPtr rareData = key.m_rareData)
        add(hasher, *rareData);
}

} // namespace WebCore

namespace WTF {
template<> struct HashTraits<WebCore::FontDescriptionKey> : SimpleClassHashTraits<WebCore::FontDescriptionKey> {
};

} // namespace WTF

namespace WebCore {

// This class holds the name of a font family, and defines hashing and == of this name to
// use the rules for font family names instead of using straight string comparison.
class FontFamilyName {
public:
    NODELETE FontFamilyName();
    NODELETE FontFamilyName(const AtomString&);
    NODELETE const AtomString& string() const;

    NODELETE static bool areEqual(const AtomString&, const AtomString&);
    static unsigned hash(const AtomString&);
    static String fold(const String&);

    friend void add(Hasher&, const FontFamilyName&);

private:
    AtomString m_name;
};

NODELETE bool operator==(const FontFamilyName&, const FontFamilyName&);

} // namespace WebCore
