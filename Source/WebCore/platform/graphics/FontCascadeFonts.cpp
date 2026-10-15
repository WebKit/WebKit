/*
 * Copyright (C) 2006-2023 Apple Inc. All rights reserved.
 * Copyright (C) 2014 Google Inc. All rights reserved.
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
#include "FontCascadeFonts.h"

#include "FontCache.h"
#include "FontCascade.h"
#include "GlyphPage.h"
#include "TextShapingResultAndDisplayList.h"
#include <wtf/TZoneMallocInlines.h>

namespace WebCore {

class MixedFontGlyphPage {
    WTF_MAKE_TZONE_ALLOCATED_INLINE(MixedFontGlyphPage);
public:
    MixedFontGlyphPage(const GlyphPage* initialPage)
    {
        if (initialPage) {
            for (unsigned i = 0; i < GlyphPage::size; ++i)
                setGlyphDataForIndex(i, initialPage->glyphDataForIndex(i));
        }
    }

    GlyphData NODELETE glyphDataForCharacter(char32_t c) const
    {
        unsigned index = GlyphPage::indexForCodePoint(c);
        return { m_glyphs[index], m_fonts[index].get() };
    }

    void NODELETE setGlyphDataForCharacter(char32_t c, GlyphData glyphData)
    {
        setGlyphDataForIndex(GlyphPage::indexForCodePoint(c), glyphData);
    }

private:
    void NODELETE setGlyphDataForIndex(unsigned index, const GlyphData& glyphData)
    {
        m_glyphs[index] = glyphData.glyph;
        m_fonts[index] = glyphData.font.get();
    }

    std::array<Glyph, GlyphPage::size> m_glyphs = { };
    std::array<SingleThreadWeakPtr<const Font>, GlyphPage::size> m_fonts = { };
};

inline FontCascadeFonts::GlyphPageCacheEntry::GlyphPageCacheEntry(RefPtr<GlyphPage>&& singleFont)
    : m_singleFont(WTF::move(singleFont))
{
}

FontCascadeFonts::GlyphPageCacheEntry::GlyphPageCacheEntry() = default;
FontCascadeFonts::GlyphPageCacheEntry::~GlyphPageCacheEntry() = default;

GlyphData FontCascadeFonts::GlyphPageCacheEntry::glyphDataForCharacter(char32_t character)
{
    ASSERT(!(m_singleFont && m_mixedFont));
    if (auto* singleFont = m_singleFont.get())
        return singleFont->glyphDataForCharacter(character);
    if (m_mixedFont)
        return m_mixedFont->glyphDataForCharacter(character);
    return 0;
}

void FontCascadeFonts::GlyphPageCacheEntry::setGlyphDataForCharacter(char32_t character, GlyphData glyphData)
{
    ASSERT(!glyphDataForCharacter(character).isValid());
    if (!m_mixedFont) {
        m_mixedFont = makeUnique<MixedFontGlyphPage>(m_singleFont.get());
        m_singleFont = nullptr;
    }
    m_mixedFont->setGlyphDataForCharacter(character, glyphData);
}

void FontCascadeFonts::GlyphPageCacheEntry::setSingleFontPage(RefPtr<GlyphPage>&& page)
{
    ASSERT(isNull());
    m_singleFont = page;
}

DEFINE_ALLOCATOR_WITH_HEAP_IDENTIFIER(FontCascadeFonts);

FontCascadeFonts::FontCascadeFonts()
    : m_cachedPrimaryFont(nullptr)
    , m_generation(FontCache::forCurrentThread().generation())
{
#if ASSERT_ENABLED
    if (!isMainThread())
        m_creationThreadID = currentThreadID();
#endif
}

FontCascadeFonts::FontCascadeFonts(const FontPlatformData& platformData)
    : m_cachedPrimaryFont(nullptr)
    , m_generation(FontCache::forCurrentThread().generation())
    , m_isForPlatformFont(true)
{
#ifdef RC_REMOVE_SEC_ACCEL_3
    m_realizedFallbackRanges.append(FontRanges(protect(FontCache::forCurrentThread())->fontForPlatformData(platformData)));
#else
    appendRealizedFallbackRanges(FontRanges(protect(FontCache::forCurrentThread())->fontForPlatformData(platformData)));
#endif // RC_REMOVE_SEC_ACCEL_3
}

FontCascadeFonts::~FontCascadeFonts() = default;

void FontCascadeFonts::determinePitch(const FontCascadeDescription& description, FontSelector* fontSelector)
{
    auto& primaryRanges = realizeFallbackRangesAt(description, fontSelector, 0);
    unsigned numRanges = primaryRanges.size();
    if (numRanges == 1)
        m_pitch = primaryRanges.fontForFirstRange().pitch();
    else
        m_pitch = PitchType::Variable;
}

void FontCascadeFonts::determineCanTakeFixedPitchFastContentMeasuring(const FontCascadeDescription& description, FontSelector* fontSelector)
{
#if PLATFORM(COCOA)
    auto& primaryRanges = realizeFallbackRangesAt(description, fontSelector, 0);
    unsigned numRanges = primaryRanges.size();
    if (numRanges == 1)
        m_canTakeFixedPitchFastContentMeasuring = triState(primaryRanges.fontForFirstRange().canTakeFixedPitchFastContentMeasuring());
    else
        m_canTakeFixedPitchFastContentMeasuring = TriState::False;
#else
    UNUSED_PARAM(description);
    UNUSED_PARAM(fontSelector);
    m_canTakeFixedPitchFastContentMeasuring = TriState::False;
#endif
}

bool FontCascadeFonts::isLoadingCustomFonts() const
{
    for (auto& fontRanges : m_realizedFallbackRanges) {
#ifdef RC_REMOVE_SEC_ACCEL_3
        if (fontRanges.isLoading())
#else
        if (fontRanges->isLoading())
#endif // RC_REMOVE_SEC_ACCEL_3
            return true;
    }
    return false;
}

static FontRanges realizeNextFallback(const FontCascadeDescription& description, unsigned& index, FontSelector* fontSelector)
{
    ASSERT(index < description.effectiveFamilyCount());

    CheckedRef fontCache = FontCache::forCurrentThread();
    while (index < description.effectiveFamilyCount()) {
        auto visitor = WTF::makeVisitor([&, fontSelector = RefPtr { fontSelector }](const FontFamily& fontFamily) -> FontRanges {
            if (fontFamily.name.isNull())
                return FontRanges();
            if (fontSelector) {
                auto ranges = fontSelector->fontRangesForFamily(description, fontFamily);
                if (!ranges.isNull())
                    return ranges;
            }
            if (auto font = fontCache->fontForFamily(description, fontFamily.name))
                return FontRanges(WTF::move(font));
            return FontRanges();
        }, [&](const FontFamilyPlatformSpecification& fontFamilySpecification) -> FontRanges {
            return { fontFamilySpecification.fontRanges(description), IsGenericFontFamily::Yes };
        });
        const auto& currentFamily = description.effectiveFamilyAt(index++);
        auto ranges = WTF::visit(visitor, currentFamily);
        if (!ranges.isNull())
            return ranges;
    }
    // We didn't find a font. Try to find a similar font using our own specific knowledge about our platform.
    // For example on macOS, we know to map any families containing the words Arabic, Pashto, or Urdu to the
    // Geeza Pro font.
    for (auto& family : description.families()) {
        if (auto font = fontCache->similarFont(description, family.name))
            return FontRanges(WTF::move(font));
    }
    return { };
}

#ifndef RC_REMOVE_SEC_ACCEL_3
const FontRanges& FontCascadeFonts::appendRealizedFallbackRanges(FontRanges&& fontRanges)
{
    m_realizedFallbackRanges.append(makeUniqueRef<FontRanges>(WTF::move(fontRanges)));
    return m_realizedFallbackRanges.last();
}
#endif // RC_REMOVE_SEC_ACCEL_3

const FontRanges& FontCascadeFonts::realizeFallbackRangesAt(const FontCascadeDescription& description, FontSelector* fontSelector, unsigned index)
{
    if (index < m_realizedFallbackRanges.size())
        return m_realizedFallbackRanges[index];

    ASSERT(index == m_realizedFallbackRanges.size());
    ASSERT(FontCache::forCurrentThread().generation() == m_generation);

#ifdef RC_REMOVE_SEC_ACCEL_3
    m_realizedFallbackRanges.append(FontRanges());
    auto& fontRanges = m_realizedFallbackRanges.last();
#else
    // Build the result in a local to avoid half-initialized entries in m_realizedFallbackRanges.
    FontRanges fontRanges;
#endif // RC_REMOVE_SEC_ACCEL_3

    if (!index) {
        fontRanges = realizeNextFallback(description, m_lastRealizedFallbackIndex, fontSelector);
        if (fontRanges.isNull() && fontSelector)
            fontRanges = fontSelector->fontRangesForFamily(description, FontFamily { *familyNamesData->at(FamilyNamesIndex::StandardFamily), FontFamilyKind::Generic });
        if (fontRanges.isNull())
            fontRanges = FontRanges(protect(FontCache::forCurrentThread())->lastResortFallbackFont(description));
#ifdef RC_REMOVE_SEC_ACCEL_3
        return fontRanges;
#else
        return appendRealizedFallbackRanges(WTF::move(fontRanges));
#endif // RC_REMOVE_SEC_ACCEL_3
    }

    if (m_lastRealizedFallbackIndex < description.effectiveFamilyCount())
        fontRanges = realizeNextFallback(description, m_lastRealizedFallbackIndex, fontSelector);

    if (fontRanges.isNull() && fontSelector) {
        ASSERT(m_lastRealizedFallbackIndex >= description.effectiveFamilyCount());

        unsigned fontSelectorFallbackIndex = m_lastRealizedFallbackIndex - description.effectiveFamilyCount();
        if (fontSelectorFallbackIndex == fontSelector->fallbackFontCount())
#ifdef RC_REMOVE_SEC_ACCEL_3
            return fontRanges;
#else
            return appendRealizedFallbackRanges({ });
#endif // RC_REMOVE_SEC_ACCEL_3
        ++m_lastRealizedFallbackIndex;
        fontRanges = FontRanges(fontSelector->fallbackFontAt(description, fontSelectorFallbackIndex));
    }

#ifdef RC_REMOVE_SEC_ACCEL_3
    return fontRanges;
#else
    return appendRealizedFallbackRanges(WTF::move(fontRanges));
#endif // RC_REMOVE_SEC_ACCEL_3
}

static inline bool NODELETE isInRange(char32_t character, char32_t lowerBound, char32_t upperBound)
{
    return character >= lowerBound && character <= upperBound;
}

static bool NODELETE shouldIgnoreRotation(char32_t character)
{
    if (character == 0x000A7 || character == 0x000A9 || character == 0x000AE)
        return true;

    if (character == 0x000B6 || character == 0x000BC || character == 0x000BD || character == 0x000BE)
        return true;

    if (isInRange(character, 0x002E5, 0x002EB))
        return true;

    if (isInRange(character, 0x01100, 0x011FF) || isInRange(character, 0x01401, 0x0167F) || isInRange(character, 0x018B0, 0x018FF))
        return true;

    if (character == 0x02016 || character == 0x02020 || character == 0x02021 || character == 0x2030 || character == 0x02031)
        return true;

    if (isInRange(character, 0x0203B, 0x0203D) || character == 0x02042 || character == 0x02044 || character == 0x02047
        || character == 0x02048 || character == 0x02049 || character == 0x2051)
        return true;

    if (isInRange(character, 0x02065, 0x02069) || isInRange(character, 0x020DD, 0x020E0)
        || isInRange(character, 0x020E2, 0x020E4) || isInRange(character, 0x02100, 0x02117)
        || isInRange(character, 0x02119, 0x02131) || isInRange(character, 0x02133, 0x0213F))
        return true;

    if (isInRange(character, 0x02145, 0x0214A) || character == 0x0214C || character == 0x0214D
        || isInRange(character, 0x0214F, 0x0218F))
        return true;

    if (isInRange(character, 0x02300, 0x02307) || isInRange(character, 0x0230C, 0x0231F)
        || isInRange(character, 0x02322, 0x0232B) || isInRange(character, 0x0237D, 0x0239A)
        || isInRange(character, 0x023B4, 0x023B6) || isInRange(character, 0x023BA, 0x023CF)
        || isInRange(character, 0x023D1, 0x023DB) || isInRange(character, 0x023E2, 0x024FF))
        return true;

    if (isInRange(character, 0x025A0, 0x02619) || isInRange(character, 0x02620, 0x02767)
        || isInRange(character, 0x02776, 0x02793) || isInRange(character, 0x02B12, 0x02B2F)
        || isInRange(character, 0x02B4D, 0x02BFF) || isInRange(character, 0x02E80, 0x03007))
        return true;

    if (character == 0x03012 || character == 0x03013 || isInRange(character, 0x03020, 0x0302F)
        || isInRange(character, 0x03031, 0x0309F) || isInRange(character, 0x030A1, 0x030FB)
        || isInRange(character, 0x030FD, 0x0A4CF))
        return true;

    if (isInRange(character, 0x0A960, 0x0A97F) || isInRange(character, 0x0AC00, 0x0D7FF)
        || isInRange(character, 0x0E000, 0x0FAFF))
        return true;

    if (isInRange(character, 0x0FE10, 0x0FE1F) || isInRange(character, 0x0FE30, 0x0FE48)
        || isInRange(character, 0x0FE50, 0x0FE57) || isInRange(character, 0x0FE5F, 0x0FE62)
        || isInRange(character, 0x0FE67, 0x0FE6F))
        return true;

    if (isInRange(character, 0x0FF01, 0x0FF07) || isInRange(character, 0x0FF0A, 0x0FF0C)
        || isInRange(character, 0x0FF0E, 0x0FF19) || character == 0x0FF1B || isInRange(character, 0x0FF1F, 0x0FF3A))
        return true;

    if (character == 0x0FF3C || character == 0x0FF3E)
        return true;

    if (isInRange(character, 0x0FF40, 0x0FF5A) || isInRange(character, 0x0FFE0, 0x0FFE2)
        || isInRange(character, 0x0FFE4, 0x0FFE7) || isInRange(character, 0x0FFF0, 0x0FFF8)
        || character == 0x0FFFD)
        return true;

    if (isInRange(character, 0x13000, 0x1342F) || isInRange(character, 0x1B000, 0x1B0FF)
        || isInRange(character, 0x1D000, 0x1D1FF) || isInRange(character, 0x1D300, 0x1D37F)
        || isInRange(character, 0x1F000, 0x1F64F) || isInRange(character, 0x1F680, 0x1F77F))
        return true;

    if (isInRange(character, 0x20000, 0x2FFFD) || isInRange(character, 0x30000, 0x3FFFD))
        return true;

    return false;
}

static GlyphData glyphDataForNonCJKCharacterWithGlyphOrientation(char32_t character, NonCJKGlyphOrientation orientation, const GlyphData& data)
{
    bool syntheticOblique = data.font->platformData().syntheticOblique();
    if (orientation == NonCJKGlyphOrientation::Upright || shouldIgnoreRotation(character)) {
        GlyphData uprightData = protect(protect(data.font)->uprightOrientationFont())->glyphDataForCharacter(character);
        // If the glyphs are the same, then we know we can just use the horizontal glyph rotated vertically
        // to be upright. For synthetic oblique, however, we will always return the uprightData to ensure
        // that non-CJK and CJK runs are broken up. This guarantees that vertical
        // fonts without isTextOrientationFallback() set contain CJK characters only and thus we can get
        // the oblique slant correct.
        if (data.glyph == uprightData.glyph && !syntheticOblique)
            return data;
        // The glyphs are distinct, meaning that the font has a vertical-right glyph baked into it. We can't use that
        // glyph, so we fall back to the upright data and use the horizontal glyph.
        if (uprightData.font)
            return uprightData;
    } else if (orientation == NonCJKGlyphOrientation::Mixed) {
        GlyphData verticalRightData = protect(protect(data.font)->verticalRightOrientationFont())->glyphDataForCharacter(character);

        // If there is a baked-in rotated glyph, we will use it unless syntheticOblique is set. If
        // synthetic oblique is set, we fall back to the horizontal glyph. This guarantees that vertical
        // fonts without isTextOrientationFallback() set contain CJK characters only and thus we can get
        // the oblique slant correct.
        if (data.glyph != verticalRightData.glyph && !syntheticOblique)
            return data;

        // The glyphs are identical, meaning that we should just use the horizontal glyph.
        if (verticalRightData.font)
            return verticalRightData;
    }
    return data;
}

static RefPtr<const Font> findBestFallbackFont(FontCascadeFonts& fontCascadeFonts, const FontCascadeDescription& description, FontSelector* fontSelector, char32_t character)
{
    for (unsigned fallbackIndex = 0; ; ++fallbackIndex) {
        auto& fontRanges = fontCascadeFonts.realizeFallbackRangesAt(description, fontSelector, fallbackIndex);
        if (fontRanges.isNull())
            break;
        RefPtr currentFont = fontRanges.glyphDataForCharacter(character, ExternalResourceDownloadPolicy::Forbid).font.get();
        if (!currentFont)
            currentFont = fontRanges.fontForFirstRange();

        if (!currentFont->isInterstitial())
            return currentFont;
    }

    return nullptr;
}

GlyphData FontCascadeFonts::glyphDataForSystemFallback(char32_t character, const FontCascadeDescription& description, FontSelector* fontSelector, FontVariant variant, ResolvedEmojiPolicy resolvedEmojiPolicy, bool systemFallbackShouldBeInvisible)
{
    RefPtr font = findBestFallbackFont(*this, description, fontSelector, character);

    if (!font)
        font = realizeFallbackRangesAt(description, fontSelector, 0).fontForFirstRange();

    StringBuilder stringBuilder;
    stringBuilder.append(character);
    RefPtr systemFallbackFont = font->systemFallbackFontForCharacterCluster(stringBuilder, description, resolvedEmojiPolicy, m_isForPlatformFont ? IsForPlatformFont::Yes : IsForPlatformFont::No);
    if (!systemFallbackFont)
        return GlyphData();

    if (systemFallbackShouldBeInvisible)
        systemFallbackFont = const_cast<Font*>(&systemFallbackFont->invisibleFont());

    if (systemFallbackFont->platformData().orientation() == FontOrientation::Vertical && !systemFallbackFont->hasVerticalGlyphs() && FontCascade::isCJKIdeographOrSymbol(character))
        variant = FontVariant::BrokenIdeograph;

    GlyphData fallbackGlyphData;
    if (variant == FontVariant::Normal)
        fallbackGlyphData = systemFallbackFont->glyphDataForCharacter(character);
    else
        fallbackGlyphData = protect(systemFallbackFont->variantFont(description, variant))->glyphDataForCharacter(character);

    if (fallbackGlyphData.font && fallbackGlyphData.font->platformData().orientation() == FontOrientation::Vertical && !fallbackGlyphData.font->isTextOrientationFallback()) {
        if (variant == FontVariant::Normal && !FontCascade::isCJKIdeographOrSymbol(character))
            fallbackGlyphData = glyphDataForNonCJKCharacterWithGlyphOrientation(character, description.nonCJKGlyphOrientation(), fallbackGlyphData);
    }

    // Keep the system fallback fonts we use alive.
    if (fallbackGlyphData.isValid())
        addSystemFallbackFont(systemFallbackFont.releaseNonNull());

    return fallbackGlyphData;
}

enum class FallbackVisibility {
    Immaterial,
    Visible,
    Invisible
};

static void opportunisticallyStartFontDataURLLoading(const FontCascadeDescription& description, FontSelector* fontSelector)
{
    // It is a somewhat common practice for a font foundry to break up a single font into two fonts, each having a random half of
    // the alphabet, and then encoding the two fonts as data: urls (with different font-family names).
    // Therefore, if these two fonts don't get loaded at (nearly) the same time, there will be a flash of unintelligible text where
    // only a random half of the letters are visible.
    // This code attempts to pre-warm these data urls to make them load at closer to the same time. However, font loading is
    // asynchronous, and this code doesn't actually fix the race - it just makes it more likely for the two fonts to tie in the race.
    if (!fontSelector)
        return;
    for (unsigned i = 0; i < description.familyCount(); ++i)
        fontSelector->opportunisticallyStartFontDataURLLoading(description, description.familyAt(i).name);
}

GlyphData FontCascadeFonts::glyphDataForVariant(char32_t character, const FontCascadeDescription& description, FontSelector* fontSelector, FontVariant variant, ResolvedEmojiPolicy resolvedEmojiPolicy, unsigned fallbackIndex)
{
    FallbackVisibility fallbackVisibility = FallbackVisibility::Immaterial;
    ExternalResourceDownloadPolicy policy = ExternalResourceDownloadPolicy::Allow;
    GlyphData loadingResult;
    opportunisticallyStartFontDataURLLoading(description, fontSelector);
    for (; ; ++fallbackIndex) {
        auto& fontRanges = realizeFallbackRangesAt(description, fontSelector, fallbackIndex);
        if (fontRanges.isNull())
            break;

        GlyphData data = fontRanges.glyphDataForCharacter(character, policy);
        if (!data.isValid())
            continue;

#if PLATFORM(COCOA) || USE(SKIA)
        if (fontRanges.isGenericFontFamily()) {
            if (resolvedEmojiPolicy == ResolvedEmojiPolicy::RequireText && data.colorGlyphType == ColorGlyphType::Color)
                continue;
            if (resolvedEmojiPolicy == ResolvedEmojiPolicy::RequireEmoji && data.colorGlyphType == ColorGlyphType::Outline)
                continue;
        }
#endif

        if (data.font->isInterstitial()) {
            policy = ExternalResourceDownloadPolicy::Forbid;
            if (fallbackVisibility == FallbackVisibility::Immaterial)
                fallbackVisibility = data.font->visibility() == Font::Visibility::Visible ? FallbackVisibility::Visible : FallbackVisibility::Invisible;
            if (!loadingResult.isValid() && data.glyph)
                loadingResult = data;
            continue;
        }

        if (fallbackVisibility == FallbackVisibility::Invisible && data.font->visibility() == Font::Visibility::Visible)
            data.font = Ref { *data.font }->invisibleFont();

        if (variant == FontVariant::Normal) {
            if (data.font->platformData().orientation() == FontOrientation::Vertical && !data.font->isTextOrientationFallback()) {
                if (!FontCascade::isCJKIdeographOrSymbol(character))
                    return glyphDataForNonCJKCharacterWithGlyphOrientation(character, description.nonCJKGlyphOrientation(), data);

                if (!data.font->hasVerticalGlyphs()) {
                    // Use the broken ideograph font data. The broken ideograph font will use the horizontal width of glyphs
                    // to make sure you get a square (even for broken glyphs like symbols used for punctuation).
                    return glyphDataForVariant(character, description, fontSelector, FontVariant::BrokenIdeograph, resolvedEmojiPolicy, fallbackIndex);
                }
            }
        } else {
            // The variantFont function should not normally return 0.
            // But if it does, we will just render the capital letter big.
            if (RefPtr variantFont = Ref { *data.font }->variantFont(description, variant))
                return variantFont->glyphDataForCharacter(character);
        }

        return data;
    }

    if (loadingResult.isValid())
        return loadingResult;
    // https://drafts.csswg.org/css-fonts-4/#char-handling-issues
    // "If a given character is a Private-Use Area Unicode codepoint, user agents must only match font families named in the font-family list that are not generic families. If none of the families named in the font-family list contain a glyph for that codepoint, user agents must display some form of missing glyph symbol for that character rather than attempting installed font fallback for that codepoint."
    bool shouldCheckForPrivateUseAreaCharacters = true;
#if PLATFORM(COCOA)
    // We make an exception for 0xF8FF in Apple platforms for compatibility with other browsers. This has traditionally being mapped on Apple platforms to the Apple logo glyph by some fonts like Times Roman.
    // http://www.unicode.org/Public/MAPPINGS/VENDORS/APPLE/CORPCHAR.TXT
    shouldCheckForPrivateUseAreaCharacters = character != 0xF8FF;
#endif
    if (shouldCheckForPrivateUseAreaCharacters && isPrivateUseAreaCharacter(character))
        return { 0, &primaryFont(description, fontSelector) }; // 0 is the font's reserved .notdef glyph

    return glyphDataForSystemFallback(character, description, fontSelector, variant, resolvedEmojiPolicy, fallbackVisibility == FallbackVisibility::Invisible);
}

static RefPtr<GlyphPage> glyphPageFromFontRanges(unsigned pageNumber, const FontRanges& fontRanges)
{
    RefPtr<const Font> font;
    char32_t pageRangeFrom = pageNumber * GlyphPage::size;
    char32_t pageRangeTo = pageRangeFrom + GlyphPage::size - 1;
    auto policy = ExternalResourceDownloadPolicy::Allow;
    FallbackVisibility desiredVisibility = FallbackVisibility::Immaterial;
    for (unsigned i = 0; i < fontRanges.size(); ++i) {
        auto& range = fontRanges.rangeAt(i);
        if (range.from() <= pageRangeFrom && pageRangeTo <= range.to()) {
            font = range.font(policy);
            if (!font)
                continue;
            if (font->isInterstitial()) {
                if (desiredVisibility == FallbackVisibility::Immaterial) {
                    auto fontVisibility = font->visibility();
                    if (fontVisibility == Font::Visibility::Visible)
                        desiredVisibility = FallbackVisibility::Visible;
                    else {
                        ASSERT(fontVisibility == Font::Visibility::Invisible);
                        desiredVisibility = FallbackVisibility::Invisible;
                    }
                }
                font = nullptr;
                policy = ExternalResourceDownloadPolicy::Forbid;
                continue;
            }
        }
        break;
    }
    if (!font || font->platformData().orientation() == FontOrientation::Vertical)
        return nullptr;

    if (desiredVisibility == FallbackVisibility::Invisible && font->visibility() == Font::Visibility::Visible)
        return const_cast<GlyphPage*>(protect(font->invisibleFont())->glyphPage(pageNumber));
    return const_cast<GlyphPage*>(font->glyphPage(pageNumber));
}

GlyphData FontCascadeFonts::glyphDataForCharacter(char32_t c, const FontCascadeDescription& description, FontSelector* fontSelector, FontVariant variant, ResolvedEmojiPolicy resolvedEmojiPolicy)
{
    ASSERT(m_creationThreadID ? *m_creationThreadID == currentThreadID() : isMainThread());
    ASSERT(variant != FontVariant::Auto);

    if (variant != FontVariant::Normal)
        return glyphDataForVariant(c, description, fontSelector, variant, resolvedEmojiPolicy);

    const unsigned pageNumber = GlyphPage::pageNumberForCodePoint(c);
    auto& cachedPages = m_cachedPages[resolvedEmojiPolicy];

#ifdef RC_REMOVE_SEC_ACCEL_3
    auto& cacheEntry = cachedPages.ensure(pageNumber, [&] {
        // Initialize cache with a full page of glyph mappings from a single font.
        return GlyphPageCacheEntry { glyphPageFromFontRanges(pageNumber, realizeFallbackRangesAt(description, fontSelector, 0)) };
    }).iterator->value;

    GlyphData glyphData = cacheEntry.glyphDataForCharacter(c);
#else
    auto glyphData = [&]() {
        auto cacheEntry = cachedPages.find(pageNumber);
        if (cacheEntry == cachedPages.end()) {
            // We need to build the cache page. This can trigger font loading /
            // cache changes, so build the entry on the stack, then insert.
            GlyphPageCacheEntry newEntry { glyphPageFromFontRanges(pageNumber, realizeFallbackRangesAt(description, fontSelector, 0)) };
            cacheEntry = cachedPages.add(pageNumber, WTF::move(newEntry)).iterator;
        }
        return cacheEntry->value.glyphDataForCharacter(c);
    }();
#endif // RC_REMOVE_SEC_ACCEL_3

    if (!glyphData.isValid()) {
        // No glyph, resolve per-character.
        ASSERT(variant == FontVariant::Normal);
        glyphData = glyphDataForVariant(c, description, fontSelector, variant, resolvedEmojiPolicy);

#ifdef RC_REMOVE_SEC_ACCEL_3
        // Cache the results.
        cacheEntry.setGlyphDataForCharacter(c, glyphData);
#else
        // Since glyphDataForVariant() can itself trigger cache changes,
        // do a fresh lookup for the cache page before storing.
        auto cacheEntry = cachedPages.find(pageNumber);
        if (cacheEntry != cachedPages.end() && !cacheEntry->value.glyphDataForCharacter(c).isValid())
            cacheEntry->value.setGlyphDataForCharacter(c, glyphData);
#endif // RC_REMOVE_SEC_ACCEL_3
    }

    return glyphData;
}

void FontCascadeFonts::pruneSystemFallbacks()
{
    if (m_systemFallbackFontSet.isEmpty())
        return;
    // Mutable glyph pages may reference fallback fonts.
    for (auto& cachedPages : m_cachedPages) {
        cachedPages.removeIf([](auto& keyAndValue) {
            return keyAndValue.value.isMixedFont();
        });
    }
    m_systemFallbackFontSet.clear();
    m_shapedTextCache.clear();
}

void FontCascadeFonts::addSystemFallbackFont(Ref<Font>&& font)
{
    m_systemFallbackFontSet.add(WTF::move(font));
}

void FontCascadeFonts::forEachRealizedFont(NOESCAPE const Function<void(const Font&)>& function) const
{
    for (auto& ranges : m_realizedFallbackRanges) {
#ifdef RC_REMOVE_SEC_ACCEL_3
        for (unsigned i = 0; i < ranges.size(); ++i) {
            if (RefPtr font = ranges.rangeAt(i).font(ExternalResourceDownloadPolicy::Forbid))
#else
        for (unsigned i = 0; i < ranges->size(); ++i) {
            if (RefPtr font = ranges->rangeAt(i).font(ExternalResourceDownloadPolicy::Forbid))
#endif
                function(*font);
        }
    }
}

TextShapingResultAndDisplayList* FontCascadeFonts::getOrCreateCachedShapedText(const TextRun& run, const FontCascade& fontCascade, unsigned from, std::optional<unsigned> to, ForTextEmphasis forTextEmphasis)
{
    auto isCacheable = [&] {
        if (!isMainThread())
            return false;
        unsigned destination = to.value_or(run.length());
        if (from || destination != run.length() || forTextEmphasis == ForTextEmphasis::Yes)
            return false;
        // These properties are not keyed in the cache. We could add it directly to TextMeasurementCache but this is not relevant for width
        if (run.rtl() || run.directionalOverride())
            return false;
        // Expansion distributes extra space across glyphs in the presence of expansion
        if (run.expansion())
            return false;
        return true;
    };

    if (!isCacheable())
        return nullptr;

    // FIXME: TextMeasurementCache callers use the pattern of "adding" an empty entry as a way to perform a search with the same constraints that ::add enforces (no letter-spacing, no word-spacing, etc). We should properly encapsulate these requirements in both the ::add method and a dedicated ::find method.
    auto* cacheEntry = m_shapedTextCache.add(run, nullptr, TextShapingContext { fontCascade });

    if (!cacheEntry)
        return nullptr;

    if (*cacheEntry)
        return cacheEntry->get();

    auto codePath = fontCascade.codePath(run);
    auto result =
        (fontCascade.shouldUseComplexTextController(codePath))
        ? fontCascade.layoutComplexText(run, 0, run.length(), ForTextEmphasis::No)
        : fontCascade.layoutSimpleText(run, 0, run.length(), ForTextEmphasis::No);
    result.glyphBuffer.flatten();

    *cacheEntry = WTF::makeUnique<TextShapingResultAndDisplayList>(WTF::move(result));

    return cacheEntry->get();
}

TextStream& operator<<(TextStream& ts, const FontCascadeFonts& fontCascadeFonts)
{
    ts << "FontCascadeFonts "_s << &fontCascadeFonts << ' ' << " generation "_s << fontCascadeFonts.generation();
    return ts;
}

} // namespace WebCore
