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

#include "CSSFontSelector.h"
#include "FontCache.h"
#include "FontCascade.h"
#include "GlyphPage.h"
#include "ShapedTextAndDisplayList.h"
#include <unicode/uchar.h>
#include <wtf/TZoneMallocInlines.h>
#include <wtf/text/CharacterProperties.h>

namespace WebCore {

WTF_MAKE_STRUCT_TZONE_ALLOCATED_IMPL(GlyphGeometryCacheEntry);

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

    NODELETE GlyphData glyphDataForCharacter(char32_t c) const
    {
        unsigned index = GlyphPage::indexForCodePoint(c);
        return { m_glyphs[index], m_fonts[index].get() };
    }

    void setGlyphDataForCharacter(char32_t c, GlyphData glyphData)
    {
        setGlyphDataForIndex(GlyphPage::indexForCodePoint(c), glyphData);
    }

private:
    NODELETE void setGlyphDataForIndex(unsigned index, const GlyphData& glyphData)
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

FontCascadeFonts::FontCascadeFonts(FontDescription&& description)
    : m_fontDescription(WTF::move(description))
    , m_generation(FontCache::forCurrentThread().generation())
{
#if ASSERT_ENABLED || ENABLE(SECURITY_ASSERTIONS)
    if (!isMainThread())
        m_creationThreadID = currentThreadID();
#endif
}

FontCascadeFonts::FontCascadeFonts(FontDescription&& description, const FontPlatformData& platformData)
    : m_fontDescription(WTF::move(description))
    , m_generation(FontCache::forCurrentThread().generation())
    , m_isForPlatformFont(true)
{
    appendRealizedFallbackRanges(makeUniqueRef<FontRanges>(protect(FontCache::forCurrentThread())->fontForPlatformData(platformData)));
}

FontCascadeFonts::~FontCascadeFonts() = default;

void FontCascadeFonts::determinePitch(const FontCascadeDescription& description, CSSFontSelector* fontSelector)
{
    CheckedRef primaryRanges = realizeFallbackRangesAt(description, fontSelector, 0);
    unsigned numRanges = primaryRanges->size();
    if (numRanges == 1)
        m_pitch = primaryRanges->fontForFirstRange().pitch();
    else
        m_pitch = PitchType::Variable;
}

void FontCascadeFonts::determineCanTakeFixedPitchFastContentMeasuring(const FontCascadeDescription& description, CSSFontSelector* fontSelector)
{
    // Upright glyphs use their vertical advance, which differs from the space width that fixed pitch measuring uses for every character.
    if (description.orientation() == FontOrientation::Vertical && description.nonCJKGlyphOrientation() == NonCJKGlyphOrientation::Upright) {
        m_canTakeFixedPitchFastContentMeasuring = TriState::False;
        return;
    }
    CheckedRef primaryRanges = realizeFallbackRangesAt(description, fontSelector, 0);
    unsigned numRanges = primaryRanges->size();
    if (numRanges == 1)
        m_canTakeFixedPitchFastContentMeasuring = triState(primaryRanges->fontForFirstRange().canTakeFixedPitchFastContentMeasuring());
    else
        m_canTakeFixedPitchFastContentMeasuring = TriState::False;
}

std::optional<float> FontCascadeFonts::ideogramWidth(const FontCascadeDescription& description, CSSFontSelector* fontSelector)
{
    if (m_hasCachedIdeogramWidth)
        return m_cachedIdeogramWidth;

    // System fallback fonts aren't searched, so that ic falls back to 1em when no font in the font-family list has U+6C34.
    for (unsigned fallbackIndex = 0; ; ++fallbackIndex) {
        CheckedRef fontRanges = realizeFallbackRangesAt(description, fontSelector, fallbackIndex);
        if (fontRanges->isNull())
            break;

        auto glyphData = fontRanges->glyphDataForCharacter(cjkWater, ExternalResourceDownloadPolicy::Allow);
        if (!glyphData.isValid() || !glyphData.glyph)
            continue;

        if (glyphData.font->isInterstitial())
            return std::nullopt;

        m_cachedIdeogramWidth = glyphData.font->fontMetrics().ideogramWidth();
        break;
    }

    m_hasCachedIdeogramWidth = true;
    return m_cachedIdeogramWidth;
}

bool FontCascadeFonts::isLoadingCustomFonts() const
{
    for (auto& fontRanges : m_realizedFallbackRanges) {
        if (fontRanges->isLoading())
            return true;
    }
    return false;
}

static unsigned effectiveFamilyCount(const FontCascadeDescription& description, const FontDescription& fontDescription)
{
    unsigned result = 0;
    for (auto& family : description.families()) {
        if (auto systemFontFamilies = fontDescription.platformSystemFontFamilies(family.name))
            result += systemFontFamilies->size();
        else
            ++result;
    }
    return result;
}

static Variant<Style::FontFamily, FontFamilyPlatformSpecification> effectiveFamilyAt(const FontCascadeDescription& description, const FontDescription& fontDescription, unsigned index)
{
    for (auto& family : description.families()) {
        if (const auto systemFontFamilies = fontDescription.platformSystemFontFamilies(family.name)) {
            if (index < systemFontFamilies->size())
                return systemFontFamilies->at(index);
            index -= systemFontFamilies->size();
        } else if (!index)
            return family;
        else
            --index;
    }
    ASSERT_NOT_REACHED();
    return Style::FontFamily { nullAtom(), Style::FontFamilyKind::Specified };
}

static UniqueRef<FontRanges> realizeNextFallback(const FontCascadeDescription& description, const FontDescription& fontDescription, unsigned& index, CSSFontSelector* fontSelector)
{
    ASSERT(index < effectiveFamilyCount(description, fontDescription));

    CheckedRef fontCache = FontCache::forCurrentThread();
    while (index < effectiveFamilyCount(description, fontDescription)) {
        auto visitor = WTF::makeVisitor([&, fontSelector = RefPtr { fontSelector }](const Style::FontFamily& fontFamily) -> UniqueRef<FontRanges> {
            if (fontFamily.name.isNull())
                return makeUniqueRef<FontRanges>();
            if (fontSelector) {
                UniqueRef ranges = fontSelector->fontRangesForFamily(description, fontDescription, fontFamily);
                if (!ranges->isNull())
                    return ranges;
            }
            if (auto font = fontCache->fontForFamily(fontDescription, fontFamily.name))
                return makeUniqueRef<FontRanges>(WTF::move(font));
            return makeUniqueRef<FontRanges>();
        }, [&](const FontFamilyPlatformSpecification& fontFamilySpecification) -> UniqueRef<FontRanges> {
            UniqueRef ranges = fontFamilySpecification.fontRanges(fontDescription);
            ranges->setIsGenericFontFamily(IsGenericFontFamily::Yes);
            return ranges;
        });
        const auto& currentFamily = effectiveFamilyAt(description, fontDescription, index++);
        UniqueRef ranges = WTF::visit(visitor, currentFamily);
        if (!ranges->isNull())
            return ranges;
    }
    // We didn't find a font. Try to find a similar font using our own specific knowledge about our platform.
    // For example on macOS, we know to map any families containing the words Arabic, Pashto, or Urdu to the
    // Geeza Pro font.
    for (auto& family : description.families()) {
        if (auto font = fontCache->similarFont(fontDescription, family.name))
            return makeUniqueRef<FontRanges>(WTF::move(font));
    }
    return makeUniqueRef<FontRanges>();
}

const FontRanges& FontCascadeFonts::appendRealizedFallbackRanges(UniqueRef<FontRanges>&& fontRanges)
{
    m_realizedFallbackRanges.append(WTF::move(fontRanges));
    return m_realizedFallbackRanges.last();
}

const FontRanges& FontCascadeFonts::realizeFallbackRangesAt(const FontCascadeDescription& description, CSSFontSelector* fontSelector, unsigned index)
{
    if (index < m_realizedFallbackRanges.size())
        return m_realizedFallbackRanges[index];

    ASSERT(index == m_realizedFallbackRanges.size());
    ASSERT(FontCache::forCurrentThread().generation() == m_generation);

    // Build the result in a local to avoid half-initialized entries in m_realizedFallbackRanges.
    if (!index) {
        UniqueRef fontRanges = realizeNextFallback(description, m_fontDescription, m_lastRealizedFallbackIndex, fontSelector);
        if (fontRanges->isNull() && fontSelector)
            fontRanges = fontSelector->fontRangesForFamily(description, m_fontDescription, Style::FontFamily { standardFamily.get(), Style::FontFamilyKind::Generic });
        if (fontRanges->isNull())
            fontRanges = makeUniqueRef<FontRanges>(protect(FontCache::forCurrentThread())->lastResortFallbackFont(m_fontDescription));
        return appendRealizedFallbackRanges(WTF::move(fontRanges));
    }

    UniqueRef fontRanges = m_lastRealizedFallbackIndex < effectiveFamilyCount(description, m_fontDescription) ? realizeNextFallback(description, m_fontDescription, m_lastRealizedFallbackIndex, fontSelector) : makeUniqueRef<FontRanges>();

    if (fontRanges->isNull() && fontSelector) {
        ASSERT(m_lastRealizedFallbackIndex >= effectiveFamilyCount(description, m_fontDescription));

        unsigned fontSelectorFallbackIndex = m_lastRealizedFallbackIndex - effectiveFamilyCount(description, m_fontDescription);
        if (fontSelectorFallbackIndex == fontSelector->fallbackFontCount())
            return appendRealizedFallbackRanges(WTF::move(fontRanges));
        ++m_lastRealizedFallbackIndex;
        fontRanges = makeUniqueRef<FontRanges>(fontSelector->fallbackFontAt(m_fontDescription, fontSelectorFallbackIndex));
    }

    return appendRealizedFallbackRanges(WTF::move(fontRanges));
}

NODELETE static inline bool isInRange(char32_t character, char32_t lowerBound, char32_t upperBound)
{
    return character >= lowerBound && character <= upperBound;
}

NODELETE static bool shouldIgnoreRotation(char32_t character)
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

static RefPtr<const Font> findBestFallbackFont(FontCascadeFonts& fontCascadeFonts, const FontCascadeDescription& description, CSSFontSelector* fontSelector, char32_t character)
{
    for (unsigned fallbackIndex = 0; ; ++fallbackIndex) {
        CheckedRef fontRanges = fontCascadeFonts.realizeFallbackRangesAt(description, fontSelector, fallbackIndex);
        if (fontRanges->isNull())
            break;
        RefPtr currentFont = fontRanges->glyphDataForCharacter(character, ExternalResourceDownloadPolicy::Forbid).font;
        if (!currentFont)
            currentFont = fontRanges->fontForFirstRange();

        if (!currentFont->isInterstitial())
            return currentFont;
    }

    return nullptr;
}

GlyphData FontCascadeFonts::glyphDataForSystemFallback(char32_t character, const FontCascadeDescription& description, CSSFontSelector* fontSelector, FontVariant variant, ResolvedEmojiPolicy resolvedEmojiPolicy, bool systemFallbackShouldBeInvisible)
{
    RefPtr font = findBestFallbackFont(*this, description, fontSelector, character);

    if (!font)
        font = protect(realizeFallbackRangesAt(description, fontSelector, 0))->fontForFirstRange();

    StringBuilder stringBuilder;
    stringBuilder.append(character);
    RefPtr systemFallbackFont = font->systemFallbackFontForCharacterCluster(stringBuilder, m_fontDescription, resolvedEmojiPolicy, m_isForPlatformFont ? IsForPlatformFont::Yes : IsForPlatformFont::No);
    if (!systemFallbackFont)
        return GlyphData();

    if (systemFallbackShouldBeInvisible) {
        systemFallbackFont = const_cast<Font*>(&systemFallbackFont->invisibleFont());
    }

    if (systemFallbackFont->platformData().orientation() == FontOrientation::Vertical && !systemFallbackFont->hasVerticalGlyphs() && isCJKIdeographOrSymbol(character))
        variant = FontVariant::BrokenIdeograph;

    GlyphData fallbackGlyphData;
    if (variant == FontVariant::Normal)
        fallbackGlyphData = systemFallbackFont->glyphDataForCharacter(character);
    else
        fallbackGlyphData = protect(systemFallbackFont->variantFont(m_fontDescription, variant))->glyphDataForCharacter(character);

    if (fallbackGlyphData.font && fallbackGlyphData.font->platformData().orientation() == FontOrientation::Vertical && !fallbackGlyphData.font->isTextOrientationFallback()) {
        if (variant == FontVariant::Normal && !isCJKIdeographOrSymbol(character))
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

static void opportunisticallyStartFontDataURLLoading(const FontCascadeDescription& description, CSSFontSelector* fontSelector)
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

GlyphData FontCascadeFonts::glyphDataForVariant(char32_t character, const FontCascadeDescription& description, CSSFontSelector* fontSelector, FontVariant variant, ResolvedEmojiPolicy resolvedEmojiPolicy, unsigned fallbackIndex)
{
    FallbackVisibility fallbackVisibility = FallbackVisibility::Immaterial;
    ExternalResourceDownloadPolicy policy = ExternalResourceDownloadPolicy::Allow;
    GlyphData loadingResult;
    opportunisticallyStartFontDataURLLoading(description, fontSelector);
    for (; ; ++fallbackIndex) {
        CheckedRef fontRanges = realizeFallbackRangesAt(description, fontSelector, fallbackIndex);
        if (fontRanges->isNull())
            break;

        GlyphData data = fontRanges->glyphDataForCharacter(character, policy);
        if (!data.isValid())
            continue;

        if (fontRanges->isGenericFontFamily()) {
            if (resolvedEmojiPolicy == ResolvedEmojiPolicy::RequireText && data.colorGlyphType == ColorGlyphType::Color)
                continue;
            if (resolvedEmojiPolicy == ResolvedEmojiPolicy::RequireEmoji && data.colorGlyphType == ColorGlyphType::Outline)
                continue;
        }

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
                if (!isCJKIdeographOrSymbol(character))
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
            if (RefPtr variantFont = Ref { *data.font }->variantFont(m_fontDescription, variant))
                return variantFont->glyphDataForCharacter(character);
        }

        return data;
    }

    if (loadingResult.isValid())
        return loadingResult;
    // https://drafts.csswg.org/css-fonts-4/#char-handling-issues
    // "If a given character is a Private-Use Area Unicode codepoint, user agents must only match font families named in the font-family list that are not generic families. If none of the families named in the font-family list contain a glyph for that codepoint, user agents must display some form of missing glyph symbol for that character rather than attempting installed font fallback for that codepoint."
    bool shouldCheckForPrivateUseAreaCharacters = true;
#if ENABLE(PRIVATE_USE_APPLE_LOGO_FALLBACK)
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
        SUPPRESS_MEMORY_UNSAFE_CAST return const_cast<GlyphPage*>(protect(font->invisibleFont())->glyphPage(pageNumber));
    SUPPRESS_MEMORY_UNSAFE_CAST return const_cast<GlyphPage*>(font->glyphPage(pageNumber));
}

GlyphData FontCascadeFonts::glyphDataForCharacter(char32_t c, const FontCascadeDescription& description, CSSFontSelector* fontSelector, FontVariant variant, ResolvedEmojiPolicy resolvedEmojiPolicy)
{
    ASSERT_WITH_SECURITY_IMPLICATION(m_creationThreadID ? *m_creationThreadID == currentThreadID() : isMainThread());
    ASSERT(variant != FontVariant::Auto);

    if (variant != FontVariant::Normal)
        return glyphDataForVariant(c, description, fontSelector, variant, resolvedEmojiPolicy);

    const unsigned pageNumber = GlyphPage::pageNumberForCodePoint(c);
    auto& cachedPages = m_cachedPages[resolvedEmojiPolicy];

    auto glyphData = [&]() {
        auto cacheEntry = cachedPages.find(pageNumber);
        if (cacheEntry == cachedPages.end()) {
            // We need to build the cache page. This can trigger font loading /
            // cache changes, so build the entry on the stack, then insert.
            GlyphPageCacheEntry newEntry { glyphPageFromFontRanges(pageNumber, protect(realizeFallbackRangesAt(description, fontSelector, 0))) };
            cacheEntry = cachedPages.add(pageNumber, WTF::move(newEntry)).iterator;
        }
        return cacheEntry->value.glyphDataForCharacter(c);
    }();

    if (!glyphData.isValid()) {
        // No glyph, resolve per-character.
        ASSERT(variant == FontVariant::Normal);
        glyphData = glyphDataForVariant(c, description, fontSelector, variant, resolvedEmojiPolicy);

        // Since glyphDataForVariant() can itself trigger cache changes,
        // do a fresh lookup for the cache page before storing.
        auto cacheEntry = cachedPages.find(pageNumber);
        if (cacheEntry != cachedPages.end() && !cacheEntry->value.glyphDataForCharacter(c).isValid())
            cacheEntry->value.setGlyphDataForCharacter(c, glyphData);
    }

    return glyphData;
}

GlyphData FontCascadeFonts::glyphDataForCharacter(char32_t c, bool mirror, const FontCascadeDescription& description, CSSFontSelector* fontSelector, FontVariant variant, std::optional<ResolvedEmojiPolicy> resolvedEmojiPolicy)
{
    if (variant == FontVariant::Auto) {
        if (auto capital = capitalForSynthesizedSmallCaps(c, description, fontSelector)) {
            c = *capital;
            variant = FontVariant::SmallCaps;
        } else
            variant = FontVariant::Normal;
    }

    if (mirror)
        c = u_charMirror(c);

    auto emojiPolicy = resolvedEmojiPolicy.value_or(resolveEmojiPolicy(description.variantEmoji(), c));

    return glyphDataForCharacter(c, description, fontSelector, variant, emojiPolicy);
}

std::optional<char32_t> FontCascadeFonts::capitalForSynthesizedSmallCaps(char32_t character, const FontCascadeDescription& description, CSSFontSelector* fontSelector)
{
    if (description.variantCaps() != Style::FontVariantCaps::Small)
        return std::nullopt;

    char32_t capital = u_toupper(character);
    if (capital == character)
        return std::nullopt;

    // A small-caps face already has small capitals: it draws the character itself, not its capital.
    RefPtr font = glyphDataForCharacter(character, false, description, fontSelector, FontVariant::Normal).font;
    if (font && font->isSmallCapsFace())
        return std::nullopt;

    return capital;
}

// FIXME: This function may not work if the emphasis mark uses a complex script, but none of the
// standard emphasis marks do so.
std::optional<GlyphData> FontCascadeFonts::emphasisMarkGlyphData(const AtomString& mark, const FontCascadeDescription& description, CSSFontSelector* fontSelector)
{
    if (mark.isEmpty())
        return std::nullopt;

    char32_t character;
    if (!mark.is8Bit()) {
        size_t i = 0;
        auto span = mark.span16();
        U16_NEXT(span, i, span.size(), character);
        ASSERT(U16_IS_SINGLE(character)); // The CSS parser replaces unpaired surrogates with the object replacement character.
    } else
        character = mark[0];

    std::optional<GlyphData> glyphData(glyphDataForCharacter(character, false, description, fontSelector, FontVariant::EmphasisMark));
    return glyphData.value().isValid() ? glyphData : std::nullopt;
}

const Font* FontCascadeFonts::fontForEmphasisMark(const AtomString& mark, const FontCascadeDescription& description, CSSFontSelector* fontSelector)
{
    auto markGlyphData = emphasisMarkGlyphData(mark, description, fontSelector);
    if (!markGlyphData)
        return { };

    ASSERT(markGlyphData->font);
    return markGlyphData->font.get();
}

ResolvedEmojiPolicy FontCascadeFonts::resolveEmojiPolicy(Style::FontVariantEmoji fontVariantEmoji, char32_t character)
{
    switch (fontVariantEmoji) {
    case Style::FontVariantEmoji::Normal:
        // https://www.unicode.org/reports/tr51/#Presentation_Style
        // There had been no clear line for implementers between three categories of Unicode characters:
        // 1. emoji-default: those expected to have an emoji presentation by default, but can also have a text presentation
        // 2. text-default: those expected to have a text presentation by default, but could also have an emoji presentation
        // 3. text-only: those that should only have a text presentation
        // These categories can be distinguished using properties listed in Annex A: Emoji Properties and Data Files.
        // The first category are characters with Emoji=Yes and Emoji_Presentation=Yes.
        // The second category are characters with Emoji=Yes and Emoji_Presentation=No.
        // The third category are characters with Emoji=No.
        if (isEmojiWithPresentationByDefault(character))
            return ResolvedEmojiPolicy::RequireEmoji;
#if ENABLE(EMOJI_POLICY_CHECKS_EMOJI_PROPERTIES)
        if (isEmojiModifierBase(character) || isEmojiFitzpatrickModifier(character))
            return ResolvedEmojiPolicy::RequireEmoji;
#endif
        return ResolvedEmojiPolicy::NoPreference;
    case Style::FontVariantEmoji::Unicode:
        if (isEmojiWithPresentationByDefault(character))
            return ResolvedEmojiPolicy::RequireEmoji;
#if ENABLE(EMOJI_POLICY_CHECKS_EMOJI_PROPERTIES)
        if (u_hasBinaryProperty(character, UCHAR_EMOJI))
            return ResolvedEmojiPolicy::RequireText;
#endif
        return ResolvedEmojiPolicy::NoPreference;
    case Style::FontVariantEmoji::Text:
        return ResolvedEmojiPolicy::RequireText;
    case Style::FontVariantEmoji::Emoji:
#if ENABLE(EMOJI_POLICY_CHECKS_EMOJI_PROPERTIES)
        if (!u_hasBinaryProperty(character, UCHAR_EMOJI))
            return ResolvedEmojiPolicy::NoPreference;
#endif
        return ResolvedEmojiPolicy::RequireEmoji;
    }

    ASSERT_NOT_REACHED();
    return ResolvedEmojiPolicy::NoPreference;
}

#if ENABLE(VERTICAL_ORIENTATION_FONT_MATCHING)
static RefPtr<const Font> fontForOrientation(const Font& font, char32_t character, Glyph glyph, NonCJKGlyphOrientation nonCJKGlyphOrientation)
{
    if (font.platformData().orientation() != FontOrientation::Vertical)
        return &font;
    if (isCJKIdeographOrSymbol(character)) {
        if (!font.hasVerticalGlyphs())
            return &font.brokenIdeographFont();
    } else if (nonCJKGlyphOrientation == NonCJKGlyphOrientation::Mixed) {
        Ref verticalRightFont = font.verticalRightOrientationFont();
        Glyph verticalRightGlyph = verticalRightFont->glyphForCharacter(character);
        if (verticalRightGlyph == glyph)
            return verticalRightFont.ptr();
    } else {
        Ref uprightFont = font.uprightOrientationFont();
        Glyph uprightGlyph = uprightFont->glyphForCharacter(character);
        if (uprightGlyph != glyph)
            return uprightFont.ptr();
    }
    return &font;
}
#endif

RefPtr<const Font> FontCascadeFonts::fontForCombiningCharacterSequence(StringView stringView, const FontCascadeDescription& description, CSSFontSelector* fontSelector, std::optional<char32_t>& matchedPrecomposedCharacter)
{
    matchedPrecomposedCharacter = std::nullopt;
    auto codePoints = stringView.codePoints();
    auto codePointsIterator = codePoints.begin();

    ASSERT(!stringView.isEmpty());
    char32_t baseCharacter = *codePointsIterator;
    ++codePointsIterator;
    bool isOnlySingleCodePoint = codePointsIterator == codePoints.end();

    auto [emojiPolicy, shouldForceEmojiFont] = [&] -> std::pair<ResolvedEmojiPolicy, bool> {
#if ENABLE(EMOJI_POLICY_FONT_MATCHING)
        if (!isOnlySingleCodePoint) {
            if (*codePointsIterator == emojiVariationSelector)
                return { ResolvedEmojiPolicy::RequireEmoji, true };

            if (*codePointsIterator == textVariationSelector)
                return { ResolvedEmojiPolicy::RequireText, false };
        }

        auto emojiPolicy = resolveEmojiPolicy(description.variantEmoji(), baseCharacter);
        return { emojiPolicy, emojiPolicy == ResolvedEmojiPolicy::RequireEmoji && description.variantEmoji() == Style::FontVariantEmoji::Emoji };
#else
        return { resolveEmojiPolicy(description.variantEmoji(), baseCharacter), false };
#endif
    }();

    char32_t baseCharacterForBaseFont = baseCharacter;
    if (shouldForceEmojiFont) {
        // System fallback doesn't support character sequences, so here we override
        // the base character with the cat emoji to try to force an emoji font.
        baseCharacterForBaseFont = emojiCat;
    }

    GlyphData baseCharacterGlyphData = glyphDataForCharacter(baseCharacterForBaseFont, false, description, fontSelector, FontVariant::Normal, emojiPolicy);
    if (!baseCharacterGlyphData.glyph)
        return nullptr;

    auto fontMatchesEmojiPolicy = [&](const Font& font) {
#if ENABLE(EMOJI_POLICY_FONT_MATCHING)
        switch (emojiPolicy) {
        case ResolvedEmojiPolicy::RequireEmoji:
            return font.platformData().isColorBitmapFont();
        case ResolvedEmojiPolicy::RequireText:
            return !font.platformData().isColorBitmapFont();
        case ResolvedEmojiPolicy::NoPreference:
            break;
        }
#else
        UNUSED_PARAM(font);
#endif
        return true;
    };

    if (isOnlySingleCodePoint && !shouldForceEmojiFont) {
        if (RefPtr font = baseCharacterGlyphData.font; font && fontMatchesEmojiPolicy(*font))
            return font;
    }

    // Computed once, and only when a font fails the first rule, because most clusters never need it.
    std::optional<std::optional<char32_t>> cachedPrecomposedCharacter;
    auto clusterPrecomposedCharacter = [&] {
        if (!cachedPrecomposedCharacter)
            cachedPrecomposedCharacter = stringView.precomposedCharacter();
        return *cachedPrecomposedCharacter;
    };

    // https://drafts.csswg.org/css-fonts-4/#cluster-matching: "If a sequence of multiple codepoints is canonically equivalent to a single character and the font supports that character, select this font for the sequence".
    auto fontForPrecomposedCharacter = [&](const FontRanges& fontRanges, char32_t character) -> RefPtr<const Font> {
        RefPtr font = fontRanges.fontForCharacter(character);
        if (!font || !fontMatchesEmojiPolicy(*font))
            return nullptr;
#if ENABLE(VERTICAL_ORIENTATION_FONT_MATCHING)
        if (font->platformData().orientation() == FontOrientation::Vertical)
            font = fontForOrientation(*font, character, glyphDataForCharacter(character, false, description, fontSelector, FontVariant::Normal).glyph, description.nonCJKGlyphOrientation());
#endif
        if (!font->supportsCodePoint(character))
            return nullptr;
        return font;
    };

    bool triedBaseCharacterFont = false;
    for (unsigned fallbackIndex = 0; ; ++fallbackIndex) {
        CheckedRef fontRanges = realizeFallbackRangesAt(description, fontSelector, fallbackIndex);
        if (fontRanges->isNull())
            break;
        if (fontRanges->isGenericFontFamily() && isPrivateUseAreaCharacter(baseCharacter))
            continue;
        RefPtr font = fontRanges->fontForCharacter(baseCharacter);
        if (!font)
            continue;
        if (baseCharacter >= 0x0600 && baseCharacter <= 0x06ff && font->shouldNotBeUsedForArabic())
            continue;
        if (!fontMatchesEmojiPolicy(*font))
            continue;
#if ENABLE(VERTICAL_ORIENTATION_FONT_MATCHING)
        font = fontForOrientation(*font, baseCharacter, baseCharacterGlyphData.glyph, description.nonCJKGlyphOrientation());
#endif

        if (font == baseCharacterGlyphData.font.get())
            triedBaseCharacterFont = true;

        if (font->canRenderCombiningCharacterSequence(stringView))
            return font;

        if (auto character = clusterPrecomposedCharacter()) {
            if (RefPtr precomposedCharacterFont = fontForPrecomposedCharacter(fontRanges, *character)) {
                matchedPrecomposedCharacter = character;
                return precomposedCharacterFont;
            }
        }
    }

    if (RefPtr font = baseCharacterGlyphData.font; font && !triedBaseCharacterFont) {
        if (font->canRenderCombiningCharacterSequence(stringView))
            return font;
        if (auto character = clusterPrecomposedCharacter(); character && font->supportsCodePoint(*character)) {
            matchedPrecomposedCharacter = character;
            return font;
        }
    }

#if ENABLE(SYSTEM_FONT_FALLBACK_DURING_SHAPING)
    return Font::createSystemFallbackFontPlaceholder();
#else
    bool clusterContainsOtherNonDefaultIgnorableCodePoints = [&] {
        if (isOnlySingleCodePoint)
            return false;

        do {
            if (!isDefaultIgnorableCodePoint(*codePointsIterator))
                return true;
            ++codePointsIterator;
        } while (codePointsIterator != codePoints.end());

        return false;
    }();

    // Try a system fallback for the whole cluster if needed.
    if (clusterContainsOtherNonDefaultIgnorableCodePoints) {
        auto preferColoredFont = emojiPolicy == ResolvedEmojiPolicy::RequireEmoji ? FontCache::PreferColoredFont::Yes : FontCache::PreferColoredFont::No;
        if (RefPtr systemFallback = FontCache::forCurrentThread().systemFallbackForCharacterCluster(m_fontDescription, protect(realizeFallbackRangesAt(description, fontSelector, 0))->fontForFirstRange(), IsForPlatformFont::No, preferColoredFont, stringView)) {
            if (systemFallback->canRenderCombiningCharacterSequence(stringView))
                return systemFallback;
        }
    }

    return baseCharacterGlyphData.font.get();
#endif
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
    clearShapedTextCache();
    m_characterAdvancesCache.clear();
}

void FontCascadeFonts::addSystemFallbackFont(Ref<Font>&& font)
{
    m_systemFallbackFontSet.add(WTF::move(font));
}

void FontCascadeFonts::forEachRealizedFont(NOESCAPE const Function<void(const Font&)>& function) const
{
    for (auto& ranges : m_realizedFallbackRanges) {
        for (unsigned i = 0; i < ranges->size(); ++i) {
            if (RefPtr font = ranges->rangeAt(i).fontIfRealized())
                function(*font);
        }
    }
}

void FontCascadeFonts::clearShapedTextCache()
{
    m_shapedTextCache.clear();
}

const ShapedText* FontCascadeFonts::getOrCreateCachedShapedText(const TextRun& run, const FontCascade& fontCascade)
{
    auto* cached = getOrCreateCachedShapedTextAndDisplayList(run, fontCascade);
    return cached ? &cached->shapedText : nullptr;
}

ShapedTextAndDisplayList* FontCascadeFonts::getOrCreateCachedShapedTextAndDisplayList(const TextRun& run, const FontCascade& fontCascade)
{
    if (!isMainThread())
        return nullptr;

    // FIXME: TextMeasurementCache callers use the pattern of "adding" an empty entry as a way to perform a search with the same constraints that ::add enforces (no letter-spacing, no word-spacing, etc). We should properly encapsulate these requirements in both the ::add method and a dedicated ::find method.
    auto* cacheEntry = m_shapedTextCache.add(run, nullptr, TextShapingContext { fontCascade });

    if (!cacheEntry)
        return nullptr;

    if (*cacheEntry)
        return cacheEntry->get();

    auto result = fontCascade.layoutTextWithoutCache(run);
    result.flatten();

    *cacheEntry = WTF::makeUnique<ShapedTextAndDisplayList>(WTF::move(result));

    return cacheEntry->get();
}

TextStream& operator<<(TextStream& ts, const FontCascadeFonts& fontCascadeFonts)
{
    ts << "FontCascadeFonts "_s << &fontCascadeFonts << ' ' << " generation "_s << fontCascadeFonts.generation();
    return ts;
}

} // namespace WebCore
