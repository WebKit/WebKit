/*
 * Copyright (C) 2024 Igalia S.L.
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
#include "FontCache.h"

#include "Font.h"
#include "FontCustomPlatformData.h"
#include "FontDescription.h"
#include <wtf/Assertions.h>
#include <wtf/text/CString.h>
#include <wtf/text/CharacterProperties.h>
#include <wtf/unicode/CharacterNames.h>

#if PLATFORM(GTK) || (PLATFORM(WPE) && ENABLE(WPE_PLATFORM))
#include "SystemSettings.h"
#endif

WTF_IGNORE_WARNINGS_IN_THIRD_PARTY_CODE_BEGIN
#include <skia/ports/SkFontScanner_FreeType.h>

#if OS(ANDROID)
#include <skia/ports/SkFontMgr_android.h>
#elif PLATFORM(WIN)
#include <dwrite.h>
#include <skia/ports/SkTypeface_win.h>
#else
#include <skia/ports/SkFontMgr_fontconfig.h>
#endif
WTF_IGNORE_WARNINGS_IN_THIRD_PARTY_CODE_END

namespace WebCore {

void FontCache::platformInit()
{
}

SkFontMgr& FontCache::fontManager() const
{
    if (!m_fontManager) {
#if OS(ANDROID)
        m_fontManager = SkFontMgr_New_Android(nullptr, SkFontScanner_Make_FreeType());
#elif OS(WINDOWS)
        auto result = createDWriteFactory();
        m_fontManager = SkFontMgr_New_DirectWrite(result.factory.get(), result.fontCollection.get());
#else
        m_fontManager = SkFontMgr_New_FontConfig(FcConfigReference(nullptr), SkFontScanner_Make_FreeType());
#endif
    }
    RELEASE_ASSERT(m_fontManager);
    return *m_fontManager.get();
}

static SkFontStyle skiaFontStyle(const FontDescription& fontDescription)
{
    int skWeight = SkFontStyle::kNormal_Weight;
    auto weight = fontDescription.weight();
    if (weight > FontSelectionValue(SkFontStyle::kInvisible_Weight) && weight <= FontSelectionValue(SkFontStyle::kExtraBlack_Weight))
        skWeight = static_cast<int>(weight);

    int skWidth = SkFontStyle::kNormal_Width;
    auto width = fontDescription.width();
    if (width <= ultraCondensedWidthValue())
        skWidth = SkFontStyle::kUltraCondensed_Width;
    else if (width <= extraCondensedWidthValue())
        skWidth = SkFontStyle::kExtraCondensed_Width;
    else if (width <= condensedWidthValue())
        skWidth = SkFontStyle::kCondensed_Width;
    else if (width <= semiCondensedWidthValue())
        skWidth = SkFontStyle::kSemiCondensed_Width;
    else if (width >= semiExpandedWidthValue())
        skWidth = SkFontStyle::kSemiExpanded_Width;
    else if (width >= expandedWidthValue())
        skWidth = SkFontStyle::kExpanded_Width;
    if (width >= extraExpandedWidthValue())
        skWidth = SkFontStyle::kExtraExpanded_Width;
    if (width >= ultraExpandedWidthValue())
        skWidth = SkFontStyle::kUltraExpanded_Width;

    SkFontStyle::Slant skSlant = SkFontStyle::kUpright_Slant;
    if (auto fontStyleSlope = fontDescription.fontStyleSlope()) {
        if (fontStyleSlope.value() > normalItalicValue() && fontStyleSlope.value() <= italicThreshold())
            skSlant = SkFontStyle::kItalic_Slant;
        else if (fontStyleSlope.value() > italicThreshold())
            skSlant = SkFontStyle::kOblique_Slant;
    }

    return SkFontStyle(skWeight, skWidth, skSlant);
}

static std::pair<bool, bool> computeSynthesisProperties(const SkTypeface& typeface, const FontDescription& fontDescription, OptionSet<FontLookupOptions> synthesisOptions)
{
    if (FontPlatformData::skiaTypefaceHasAnySupportedColorTable(typeface))
        return { false, false };

    bool allowsSyntheticBold = fontDescription.allowsSyntheticBold() && !synthesisOptions.contains(FontLookupOptions::DisallowBoldSynthesis);
    bool syntheticBold = allowsSyntheticBold && isFontWeightBold(fontDescription.weight()) && !typeface.isBold();
    bool allowsSyntheticOblique = fontDescription.allowsSyntheticOblique() && !synthesisOptions.contains(FontLookupOptions::DisallowObliqueSynthesis);
    bool syntheticOblique = allowsSyntheticOblique && isItalic(fontDescription.fontStyleSlope()) && !typeface.isItalic();
    return { syntheticBold, syntheticOblique };
}

RefPtr<Font> FontCache::systemFallbackForCharacterCluster(const FontDescription& description, const Font&, IsForPlatformFont, PreferColoredFont preferColoredFont, StringView stringView)
{
    auto codePoints = stringView.codePoints();
    auto codePointsIterator = codePoints.begin();
    char32_t baseCharacter = *codePointsIterator;
    ++codePointsIterator;
    if (isDefaultIgnorableCodePoint(baseCharacter) || isPrivateUseAreaCharacter(baseCharacter))
        return nullptr;

    bool isEmoji = (codePointsIterator != codePoints.end() && *codePointsIterator == emojiVariationSelector) || preferColoredFont == PreferColoredFont::Yes;

#if OS(ANDROID) || PLATFORM(WIN)
    // FIXME: handle locale.
    Vector<const char*, 1> bcp47;
    if (isEmoji)
        bcp47.append("und-Zsye");
    auto typeface = fontManager().matchFamilyStyleCharacter(nullptr, { }, bcp47.mutableSpan().data(), bcp47.size(), baseCharacter);
#else
    auto typeface = m_skiaSystemFallbackFontCache.fontForCharacterCluster(isEmoji ? "und-Zsye"_s : description.usedLocale(), stringView);
#endif
    if (!typeface)
        return nullptr;

    auto features = computeFeatures(description, { });
    auto [syntheticBold, syntheticOblique] = computeSynthesisProperties(*typeface, description, { });

    // @font-face size-adjust does not affect fallback font sizes, but font-size-adjust does.
    // We initialize FontPlatformData with the computed size, then apply font-size-adjust if required.
    auto size = description.usedSize();
    FontPlatformData alternateFontData(WTF::move(typeface), size, syntheticBold, syntheticOblique, description.orientation(), description.widthVariant(), WTF::move(features));
    alternateFontData.updateSizeWithFontSizeAdjust(description.fontSizeAdjust(), size);

    return fontForPlatformData(alternateFontData);
}

Vector<String> FontCache::systemFontFamilies()
{
    auto& manager = fontManager();
    int count = manager.countFamilies();
    Vector<String> fontFamilies(ReserveCapacityTag { }, count);
    for (int i = 0; i < count; ++i) {
        SkString familyName;
        manager.getFamilyName(i, &familyName);
        fontFamilies.append(String::fromUTF8(familyName.data()));
    }
    return fontFamilies;
}

bool FontCache::isSystemFontForbiddenForEditing(const String&)
{
    return false;
}

Ref<Font> FontCache::lastResortFallbackFont(const FontDescription& fontDescription)
{
#if PLATFORM(WIN)
    const auto defaultFontName = "Times New Roman"_s;
#else
    const auto defaultFontName = "serif"_s;
#endif
    if (RefPtr<Font> font = fontForFamily(fontDescription, defaultFontName))
        return font.releaseNonNull();

    // Passing nullptr as family name makes Skia use a weak match.
    auto typeface = fontManager().matchFamilyStyle(nullptr, skiaFontStyle(fontDescription));
    if (!typeface) {
        // LastResort is guaranteed to be non-null, so fallback to empty font with not glyphs.
        typeface = SkTypeface::MakeEmpty();
    }

    auto [syntheticBold, syntheticOblique] = computeSynthesisProperties(*typeface, fontDescription, { });
    FontPlatformData platformData(WTF::move(typeface), fontDescription.usedSize(), syntheticBold, syntheticOblique,
        fontDescription.orientation(), fontDescription.widthVariant(), computeFeatures(fontDescription, { }));
    return fontForPlatformData(platformData);
}

Vector<FontSelectionCapabilities> FontCache::getFontSelectionCapabilitiesInFamily(const AtomString&, AllowUserInstalledFonts)
{
    return { };
}

#if PLATFORM(GTK) || (PLATFORM(WPE) && ENABLE(WPE_PLATFORM))
static bool isSystemUIFamilyFont(const String& family)
{
    return family == "-webkit-system-font"_s
        || family == "-webkit-system-ui"_s
        || family == "system-font"_s
        || family == "system-ui"_s
        || family == "ui-sans-serif"_s;
}
#endif

static AtomString getFamilyNameStringFromFamily(const AtomString& family)
{
#if PLATFORM(GTK) || (PLATFORM(WPE) && ENABLE(WPE_PLATFORM))
    if (isSystemUIFamilyFont(family))
        return AtomString { SystemSettings::singleton().defaultSystemFont() };
#endif

    // If we're creating a fallback font (e.g. "-webkit-monospace"), convert the name into
    // the fallback name (like "monospace") that fontconfig understands.
    if (family.length() && !family.startsWith("-webkit-"_s))
        return family;

    if (family == standardFamily.get() || family == serifFamily.get())
        return "serif"_s;
    if (family == sansSerifFamily.get())
        return "sans-serif"_s;
    if (family == monospaceFamily.get())
        return "monospace"_s;
    if (family == cursiveFamily.get())
        return "cursive"_s;
    if (family == fantasyFamily.get())
        return "fantasy"_s;
    if (family == mathFamily.get())
        return "math"_s;

    return emptyAtom();
}

Vector<hb_feature_t> FontCache::computeFeatures(const FontDescription& fontDescription, const FontCreationContext& fontCreationContext)
{
    FontFeatureSettings featuresToBeApplied;

    // FIXME: optical sizing.

    if (auto* contextFeatures = fontCreationContext.features())
        featuresToBeApplied.insert(*contextFeatures);

    switch (fontDescription.widthVariant()) {
    case FontWidthVariant::RegularWidth:
        break;
    case FontWidthVariant::HalfWidth:
        featuresToBeApplied.insert({ fontFeatureTag("hwid"), 1 });
        break;
    case FontWidthVariant::ThirdWidth:
        featuresToBeApplied.insert({ fontFeatureTag("twid"), 1 });
        break;
    case FontWidthVariant::QuarterWidth:
        featuresToBeApplied.insert({ fontFeatureTag("qwid"), 1 });
        break;
    }

    featuresToBeApplied.insert(fontDescription.features());

    if (featuresToBeApplied.isEmpty())
        return { };

    Vector<hb_feature_t> features(ReserveCapacityTag { }, featuresToBeApplied.size());
    for (auto& feature : featuresToBeApplied) {
        auto tag = feature.tag();
        features.append({ HB_TAG(tag[0], tag[1], tag[2], tag[3]), static_cast<uint32_t>(feature.value()), 0, static_cast<unsigned>(-1) });
    }
    return features;
}

sk_sp<SkTypeface> FontCache::matchFamilyStyle(const AtomString& familyName, const SkFontStyle& style)
{
    return m_typefaceCache.ensure({ familyName, style }, [&] {
        auto typeface = fontManager().matchFamilyStyle(makeUTF8CString(familyName.string()).legacyCStringPointer(), style);
#if PLATFORM(WIN)
        if (!typeface) {
            if (auto substitute = fontSubstituteForFamily(familyName); !substitute.isNull())
                typeface = fontManager().matchFamilyStyle(makeUTF8CString(substitute.string()).legacyCStringPointer(), style);
        }
#endif
        return typeface;
    }).iterator->value;
}

static bool isUnsupportedFamilyFont(const AtomString& family)
{
    return family == "-apple-system"
        || family == "-apple-system-font";
}

std::unique_ptr<FontPlatformData> FontCache::createFontPlatformData(const FontDescription& fontDescription, const AtomString& family, const FontCreationContext& fontCreationContext, OptionSet<FontLookupOptions> options)
{
    if (isUnsupportedFamilyFont(family))
        return nullptr;
    auto familyName = getFamilyNameStringFromFamily(family);
    auto skFontStyle = skiaFontStyle(fontDescription);
    auto typeface = matchFamilyStyle(familyName, skFontStyle);
    if (!typeface)
        return nullptr;

    auto size = fontDescription.adjustedSizeForFontFace(fontCreationContext.sizeAdjust());
    auto features = computeFeatures(fontDescription, fontCreationContext);
    auto [syntheticBold, syntheticOblique] = computeSynthesisProperties(*typeface, fontDescription, options);
    FontPlatformData platformData(WTF::move(typeface), size, syntheticBold, syntheticOblique, fontDescription.orientation(), fontDescription.widthVariant(), WTF::move(features), fontCreationContext.metricsOverrides());

    platformData.updateSizeWithFontSizeAdjust(fontDescription.fontSizeAdjust(), fontDescription.usedSize());
    auto platformDataUniquePtr = makeUnique<FontPlatformData>(platformData);

    return platformDataUniquePtr;
}

#if !OS(ANDROID) && !PLATFORM(WIN)
static bool findFontFileForFace(const char* fontConfigObjectName, const AtomString& fontFaceName, CString& filePath, int& ttcIndex)
{
    std::unique_ptr<FcPattern, decltype(&FcPatternDestroy)> pattern(FcPatternCreate(), FcPatternDestroy);
    if (!FcPatternAddString(pattern.get(), fontConfigObjectName, reinterpret_cast<const FcChar8*>(fontFaceName.string().utf8().data())))
        return false;

    std::unique_ptr<FcObjectSet, decltype(&FcObjectSetDestroy)> objectSet(FcObjectSetBuild(FC_FILE, FC_INDEX, nullptr), FcObjectSetDestroy);
    std::unique_ptr<FcFontSet, decltype(&FcFontSetDestroy)> fontSet(FcFontList(nullptr, pattern.get(), objectSet.get()), FcFontSetDestroy);
    if (!fontSet || !fontSet->nfont)
        return false;

    FcPattern* matched = fontSet->fonts[0];
    FcChar8* file = nullptr;
    if (FcPatternGetString(matched, FC_FILE, 0, &file) != FcResultMatch || !file)
        return false;

    int index = 0;
    FcPatternGetInteger(matched, FC_INDEX, 0, &index);

    filePath = CString(reinterpret_cast<const char*>(file));
    ttcIndex = index;
    return true;
}

std::unique_ptr<FontPlatformData> FontCache::createFontPlatformDataForFace(const FontDescription& fontDescription, const AtomString& fontFaceName, const FontCreationContext& fontCreationContext, OptionSet<FontLookupOptions> options)
{
    // @font-face src: local(<name>) must match a locally installed font by its full font name or PostScript name.
    CString filePath;
    int ttcIndex = 0;
    if (!findFontFileForFace(FC_POSTSCRIPT_NAME, fontFaceName, filePath, ttcIndex)
        && !findFontFileForFace(FC_FULLNAME, fontFaceName, filePath, ttcIndex))
        return nullptr;

    auto typeface = fontManager().makeFromFile(filePath.data(), ttcIndex);
    if (!typeface)
        return nullptr;

    auto size = fontDescription.adjustedSizeForFontFace(fontCreationContext.sizeAdjust());
    auto features = computeFeatures(fontDescription, fontCreationContext);
    auto [syntheticBold, syntheticOblique] = computeSynthesisProperties(*typeface, fontDescription, options);
    FontPlatformData platformData(WTF::move(typeface), size, syntheticBold, syntheticOblique, fontDescription.orientation(), fontDescription.widthVariant(), fontDescription.textRenderingMode(), WTF::move(features), fontCreationContext.metricsOverrides());
    platformData.updateSizeWithFontSizeAdjust(fontDescription.fontSizeAdjust(), fontDescription.usedSize());
    return makeUnique<FontPlatformData>(platformData);
}
#endif // !OS(ANDROID) && !PLATFORM(WIN)

ASCIILiteral FontCache::platformAlternateFamilyName(const String&)
{
    return { };
}

void FontCache::platformReleaseNoncriticalMemory()
{
}

void FontCache::platformInvalidate()
{
}

void FontCache::platformPurgeInactiveFontData()
{
    m_typefaceCache.clear();
    m_harfBuzzFontCache.clear();
#if !OS(ANDROID) && !PLATFORM(WIN)
    m_skiaSystemFallbackFontCache.clear();
#endif
}

} // namespace WebCore
