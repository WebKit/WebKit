/*
 * Copyright (C) 1999 Lars Knoll (knoll@kde.org)
 *           (C) 1999 Antti Koivisto (koivisto@kde.org)
 *           (C) 2000 Dirk Mueller (mueller@kde.org)
 * Copyright (C) 2003-2025 Apple Inc. All rights reserved.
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

#include "config.h"
#include "FontCascade.h"

#include "CSSFontSelector.h"
#include "ControlCharacterDisplay.h"
#include "FloatRect.h"
#include "FontCache.h"
#include "FontCascadeCache.h"
#include "FontCascadeInlines.h"
#include "FontInlines.h"
#include "GlyphBuffer.h"
#include "GraphicsContext.h"
#include "LayoutRect.h"
#include "SurrogatePairAwareTextIterator.h"
#include "TextRun.h"
#include "TextShaping.h"
#include <unicode/uchar.h>
#include <wtf/MainThread.h>
#include <wtf/MathExtras.h>
#include <wtf/NeverDestroyed.h>
#include <wtf/RobinHoodHashSet.h>
#include <wtf/SortedArrayMap.h>
#include <wtf/TZoneMallocInlines.h>
#include <wtf/text/AtomStringHash.h>
#include <wtf/text/CharacterProperties.h>
#include <wtf/text/StringBuilder.h>
#include <wtf/text/TextStream.h>

namespace WebCore {

WTF_MAKE_TZONE_ALLOCATED_IMPL(FontCascade);

using namespace WTF::Unicode;

TextShapingContext::TextShapingContext(const FontCascade& fontCascade)
    : hasKerningOrLigatures(fontCascade.enableKerning() || fontCascade.requiresShaping())
    , hasWordSpacingOrLetterSpacing(fontCascade.wordSpacing() || fontCascade.letterSpacing())
    , hasTextSpacing(!fontCascade.fontDescription().textAutospace().isNoAutospace())
{
}


static std::atomic<unsigned> lastFontCascadeGeneration { 0 };

// ============================================================================================
// FontCascade Implementation (Cross-Platform Portion)
// ============================================================================================

FontCascade::FontCascade() = default;

FontCascade::FontCascade(FontCascadeDescription&& description)
    : m_fontDescription(WTF::move(description))
    , m_generation(++lastFontCascadeGeneration)
    , m_useBackslashAsYenSymbol(computeUseBackslashAsYenSymbol())
    , m_enableKerning(computeEnableKerning())
    , m_requiresShaping(computeRequiresShaping())
{
    m_fontDescription.setShouldDisableLigaturesForSpacing(false);
}

FontCascade::FontCascade(FontCascadeDescription&& description, const FontCascade& other)
    : m_fontDescription(WTF::move(description))
    , m_spacing(other.m_spacing)
    , m_generation(++lastFontCascadeGeneration)
    , m_useBackslashAsYenSymbol(computeUseBackslashAsYenSymbol())
    , m_enableKerning(computeEnableKerning())
    , m_requiresShaping(computeRequiresShaping())
{
}

static FontCascadeDescription descriptionForPlatformData(const FontPlatformData& platformData)
{
    FontCascadeDescription description;
    description.setComputedSize(platformData.size());
    description.setUsedSize(platformData.size());
    description.setIsItalic(platformData.hasItalicTrait());
    description.setWeight(platformData.hasBoldTrait() ? boldWeightValue() : normalWeightValue());
    return description;
}

FontCascade::FontCascade(const FontPlatformData& platformData)
    : m_fontDescription(descriptionForPlatformData(platformData))
    , m_fonts(FontCascadeFonts::createForPlatformFont(resolveFontDescription(m_fontDescription), platformData))
    , m_enableKerning(computeEnableKerning())
    , m_requiresShaping(computeRequiresShaping())
{
}

FontCascade::FontCascade(const FontCascade& other)
    : m_fontDescription(other.m_fontDescription)
    , m_spacing(other.m_spacing)
    , m_fonts(other.m_fonts)
    , m_fontSelector(other.m_fontSelector)
    , m_generation(other.m_generation)
    , m_useBackslashAsYenSymbol(other.m_useBackslashAsYenSymbol)
    , m_enableKerning(other.m_enableKerning)
    , m_requiresShaping(other.m_requiresShaping)
{
}

FontCascade::~FontCascade() = default;

FontCascade& FontCascade::operator=(const FontCascade& other)
{
    m_fontDescription = other.m_fontDescription;
    m_fonts = other.m_fonts;
    m_spacing = other.m_spacing;
    m_generation = other.m_generation;
    m_useBackslashAsYenSymbol = other.m_useBackslashAsYenSymbol;
    m_enableKerning = other.m_enableKerning;
    m_requiresShaping = other.m_requiresShaping;
    m_fontSelector = other.m_fontSelector;
    return *this;
}

bool FontCascade::operator==(const FontCascade& other) const
{
    if (m_fontDescription != other.m_fontDescription || m_spacing != other.m_spacing)
        return false;

    if (m_fonts != other.m_fonts)
        return false;

    if (!m_fonts)
        return true;

    if (fontSelector() != other.fontSelector())
        return false;

    // Can these cases actually somehow occur? All fonts should get wiped out by full style recalc.
    if (fontSelectorVersion() != other.fontSelectorVersion())
        return false;

    if (m_fonts->generation() != other.m_fonts->generation())
        return false;

    return true;
}

bool FontCascade::isCurrent(const CSSFontSelector& fontSelector) const
{
    if (!m_fonts)
        return false;
    if (m_fonts->generation() != FontCache::forCurrentThread().generation())
        return false;
    if (fontSelectorVersion() != fontSelector.version())
        return false;

    return true;
}

unsigned FontCascade::fontSelectorVersion() const
{
    return m_fontSelector ? m_fontSelector->version() : 0;
}

void FontCascade::updateFonts(Ref<FontCascadeFonts>&& fonts) const
{
    // FIXME: Ideally we'd only update m_generation if the fonts changed.
    m_fonts = WTF::move(fonts);
    m_generation = ++lastFontCascadeGeneration;
}

void FontCascade::update(CSSFontSelector* fontSelector) const
{
    m_fontSelector = fontSelector;
    updateFonts(protect(FontCascadeCache::forCurrentThread())->retrieveOrAddCachedFonts(m_fontDescription, protect(this->fontSelector())));
}

ShapedText FontCascade::layoutText(const TextRun& run, unsigned from, unsigned to, ForTextEmphasis forTextEmphasis) const
{
    bool isWholeRun = !from && to == run.length();

    // Shaping for text emphasis deletes the glyphs of characters that don't get marks, so it can't use the cache.
    if (forTextEmphasis == ForTextEmphasis::No) {
        if (RefPtr fonts = this->fonts()) {
            if (auto* cached = fonts->getOrCreateCachedShapedText(run, *this))
                return isWholeRun ? *cached : cached->subrange(from, to - from);
        }
    }

    auto shapedText = layoutTextWithoutCache(run, forTextEmphasis);
    if (isWholeRun)
        return shapedText;
    return shapedText.subrange(from, to - from);
}

FontCascade::SubrangeWidths FontCascade::subrangeWidths(const TextRun& run, unsigned from, unsigned to) const
{
    ASSERT(from <= to);
    ASSERT(to <= run.length());

    if (!run.length())
        return { };

    auto shapedText = layoutText(run, 0, run.length());
    auto widthBeforeStart = shapedText.widthOfCharactersBefore(from);
    auto widthBeforeEnd = shapedText.widthOfCharactersBefore(to);
    return {
        .before = widthBeforeStart,
        .subrange = widthBeforeEnd - widthBeforeStart,
        .after = shapedText.totalWidth() - widthBeforeEnd,
    };
}

float FontCascade::width(StringView text) const
{
    TextRun run { text };
    return width (run);
}

float FontCascade::width(StringView text, const TextRun::Parameters& parameters, TextAnalysis analysis, GlyphOverflow* glyphOverflow) const
{
    if (!analysis.canUseSimplifiedMeasuring()) {
        TextRun run { text, parameters };
        return cachedWidth(run, analysis, glyphOverflow);
    }

    // FIXME: Compute the glyph overflow.
    ASSERT(!parameters.spacing.expansion);
    ASSERT(parameters.spacing.horizontalGlyphStretch == 1);
    if (canTakeFixedPitchFastContentMeasuring())
        return widthForSimpleTextWithFixedPitch(text, !parameters.spacing.tabSize);
    return widthForTextUsingSimplifiedMeasuring(text, parameters.direction, parameters.directionalOverride ? DirectionalOverride::Yes : DirectionalOverride::No);
}

float FontCascade::width(const TextRun& run, GlyphOverflow* glyphOverflow) const
{
    return cachedWidth(run, { }, glyphOverflow);
}

bool FontCascade::widthsDependOnlyOnTextAndFonts(TextAnalysis analysis) const
{
    return !letterSpacing() && !wordSpacing() && !analysis.mayUseFallbackFonts();
}

float FontCascade::cachedWidth(const TextRun& run, TextAnalysis analysis, GlyphOverflow* glyphOverflow) const
{
    if (!run.length())
        return 0;

    if (glyphOverflow && !glyphOverflow->computeBounds) {
        if (analysis.mayHaveGlyphOverflow())
            analysis = TextAnalysis::analyzeExcludingFontSpecificChecks(run.text());
        if (!analysis.mayHaveGlyphOverflow())
            glyphOverflow = nullptr;
    }

    Ref fonts = *this->fonts();
    CheckedPtr cacheEntry = fonts->glyphGeometryCache().add(run, GlyphGeometryCacheEntry { }, TextShapingContext { *this });

    if (cacheEntry && cacheEntry->width) {
        if (!glyphOverflow)
            return *cacheEntry->width;
        if (cacheEntry->glyphOverflow && cacheEntry->glyphOverflow->computeBounds == glyphOverflow->computeBounds) {
            *glyphOverflow = *cacheEntry->glyphOverflow;
            return *cacheEntry->width;
        }
    }

    float result = TextShaping::shape(*this, run, analysis, TextShaping::Direction::Natural, ForTextEmphasis::No, glyphOverflow).totalWidth();

    if (cacheEntry) {
        cacheEntry->width = result;
        if (glyphOverflow)
            cacheEntry->glyphOverflow = *glyphOverflow;
    }
    return result;
}

float FontCascade::widthForTextUsingSimplifiedMeasuring(StringView text, TextDirection textDirection, DirectionalOverride directionalOverride) const
{
    if (text.isEmpty())
        return 0;
    ASSERT(!TextAnalysis::analyzeExcludingFontSpecificChecks(text).mayHaveMultiCodePointClusters());
    CheckedPtr cacheEntry = fonts()->glyphGeometryCache().add(text, GlyphGeometryCacheEntry { }, textDirection, directionalOverride);
    if (cacheEntry && cacheEntry->width)
        return *cacheEntry->width;

    return widthForSimpleTextSlow(text, textDirection, directionalOverride, cacheEntry);
}

NEVER_INLINE float FontCascade::widthForSimpleTextSlow(StringView text, TextDirection textDirection, DirectionalOverride directionalOverride, GlyphGeometryCacheEntry* cacheEntry) const
{
    float result = 0;
    if (!primaryFontCanApplyTransforms()) {
        TextRun run { text, {
            .direction = textDirection,
            .directionalOverride = directionalOverride == DirectionalOverride::Yes,
        } };
        result = TextShaping::shape(*this, run, { }, TextShaping::Direction::Natural, ForTextEmphasis::No).totalWidth();
    } else {
        // The glyphs are shaped by direction alone.
        GlyphBuffer glyphBuffer;
        Ref font = primaryFont();

        auto addGlyphsFromText = [&](GlyphBuffer& glyphBuffer, const Font& font, auto characters) {
            for (size_t i = 0; i < characters.size(); ++i) {
                char32_t character = characters[i];
                auto glyph = font.glyphForCharacter(textDirection == TextDirection::RTL ? TextRenderingPolicies::mirrorCharacterIfNeeded(character) : character);
                glyphBuffer.add(glyph, font, font.widthForGlyph(glyph), i);
            }
        };

        if (text.is8Bit())
            addGlyphsFromText(glyphBuffer, font, text.span8());
        else
            addGlyphsFromText(glyphBuffer, font, text.span16());

        auto initialAdvance = font->applyTransforms(glyphBuffer, 0, 0, enableKerning(), requiresShaping(), fontDescription().usedLocale(), text, textDirection);
        for (size_t i = 0; i < glyphBuffer.size(); ++i)
            result += WebCore::width(glyphBuffer.advanceAt(i));
        result += WebCore::width(initialAdvance);
    }
    if (cacheEntry)
        cacheEntry->width = result;
    return result;
}

float FontCascade::widthForSimpleTextWithFixedPitch(StringView text, bool whitespaceIsCollapsed) const
{
    if (text.isEmpty())
        return 0;

    auto monospaceCharacterWidth = primaryFont().spaceWidth();
    if (whitespaceIsCollapsed)
        return text.length() * monospaceCharacterWidth;

    CheckedPtr cacheEntry = fonts()->glyphGeometryCache().add(text, GlyphGeometryCacheEntry { });
    if (cacheEntry && cacheEntry->width)
        return *cacheEntry->width;

    auto width = 0.f;
    for (unsigned index = 0; index < text.length(); ++index) {
        auto character = text[index];
        ASSERT(character != tabCharacter); // canUseSimplifiedTextMeasuring will return false for tab character.
        if (character == newlineCharacter || character == lineSeparator || character == paragraphSeparator) {
            // Zero width.
        } else if (character >= space)
            width += monospaceCharacterWidth;
        if (index && character == space)
            width += wordSpacing();
    }

    if (cacheEntry)
        cacheEntry->width = width;
    return width;
}

std::optional<float> FontCascade::zeroWidth() const
{
    if (!metricsOfPrimaryFont().zeroWidth())
        return std::nullopt;

    auto glyphData = glyphDataForCharacter('0', false);
    if (!glyphData.isValid())
        return std::nullopt;
    return glyphData.font->fontMetrics().zeroWidth();
}

const Font& FontCascade::primaryFontSlow() const
{
    WeakRef font = protect(m_fonts)->primaryFont(m_fontDescription, protect(fontSelector()));
    m_fontDescription.resolveFontSizeAdjustFromFontIfNeeded(font);
    return font;
}

const FontRanges& FontCascade::fallbackRangesAt(FontCascadeFonts& fonts, unsigned index) const
{
    return fonts.realizeFallbackRangesAt(m_fontDescription, protect(fontSelector()), index);
}

bool FontCascade::isFixedPitch() const
{
    return protect(m_fonts)->isFixedPitch(m_fontDescription, protect(fontSelector()));
}

bool FontCascade::canTakeFixedPitchFastContentMeasuring() const
{
    auto cachedCanTakeFixedPitch = m_fonts->cachedCanTakeFixedPitchFastContentMeasuring();
    if (cachedCanTakeFixedPitch != TriState::Indeterminate)
        return cachedCanTakeFixedPitch == TriState::True;
    return protect(m_fonts)->canTakeFixedPitchFastContentMeasuring(m_fontDescription, protect(fontSelector()));
}

std::optional<float> FontCascade::ideogramWidth() const
{
    return protect(m_fonts)->ideogramWidth(m_fontDescription, protect(fontSelector()));
}

GlyphData FontCascade::glyphDataForCharacter(char32_t c, bool mirror, FontVariant variant, std::optional<ResolvedEmojiPolicy> resolvedEmojiPolicy) const
{
    return protect(m_fonts)->glyphDataForCharacter(c, mirror, m_fontDescription, protect(fontSelector()), variant, resolvedEmojiPolicy);
}

RefPtr<const Font> FontCascade::fontForCombiningCharacterSequence(StringView stringView, std::optional<char32_t>& matchedPrecomposedCharacter) const
{
    return protect(m_fonts)->fontForCombiningCharacterSequence(stringView, m_fontDescription, protect(fontSelector()), matchedPrecomposedCharacter);
}

std::optional<char32_t> FontCascade::capitalForSynthesizedSmallCaps(char32_t character) const
{
    return protect(m_fonts)->capitalForSynthesizedSmallCaps(character, m_fontDescription, protect(fontSelector()));
}

TextAnalysis FontCascade::analyze(StringView text) const
{
    auto analysis = TextAnalysis::analyzeExcludingFontSpecificChecks(text);
    if (!analysis.mayHaveMultiCodePointClusters() && canUseSimplifiedTextMeasuring(text))
        analysis.m_facts.add(TextAnalysis::Fact::CanUseSimplifiedMeasuring);
    return analysis;
}

bool FontCascade::canUseSimplifiedTextMeasuring(StringView text) const
{
    if (wordSpacing() || letterSpacing())
        return false;

#if USE(FONT_VARIANT_VIA_FEATURES)
    auto fontVariantCaps = fontDescription().variantCaps();
    if (fontVariantCaps == Style::FontVariantCaps::Small || fontVariantCaps == Style::FontVariantCaps::AllSmall || fontVariantCaps == Style::FontVariantCaps::Petite || fontVariantCaps == Style::FontVariantCaps::AllPetite)
        return false;
#endif

    Ref primaryFont = this->primaryFont();
    auto canUseSimplifiedMeasuring = [&](auto characters) {
        return std::ranges::all_of(characters, [&](auto character) {
            return canUseSimplifiedTextMeasuring(character, primaryFont);
        });
    };
    return text.is8Bit() ? canUseSimplifiedMeasuring(text.span8()) : canUseSimplifiedMeasuring(text.span16());
}

static bool canMeasureUsingOnlyGlyphWidth(char32_t character)
{
    switch (controlCharacterDisplay(character)) {
    case ControlCharacterDisplay::SpaceGlyph:
        return true;
    case ControlCharacterDisplay::Invisible:
    case ControlCharacterDisplay::Deleted:
    case ControlCharacterDisplay::MissingGlyph:
        return false;
    case ControlCharacterDisplay::Normal:
        break;
    }
    return character != noBreakSpace && character != mediumShade && character < HiraganaLetterSmallA;
}

bool FontCascade::canUseSimplifiedTextMeasuring(char32_t character, const Font& primaryFont) const
{
    bool isCacheable = isLatin1(character);
    size_t baseIndex = static_cast<size_t>(character) * bitsPerCharacterInCanUseSimplifiedTextMeasuringForAutoVariantCache;
    if (isCacheable) {
        static_assert(0 < bitsPerCharacterInCanUseSimplifiedTextMeasuringForAutoVariantCache);
        static_assert(1 < bitsPerCharacterInCanUseSimplifiedTextMeasuringForAutoVariantCache);
        if (m_canUseSimplifiedTextMeasuringForAutoVariantCache.get(baseIndex))
            return m_canUseSimplifiedTextMeasuringForAutoVariantCache.get(baseIndex + 1);
    }

    bool result = canMeasureUsingOnlyGlyphWidth(character);
    if (result) {
        constexpr bool mirror = false;
        auto glyphData = glyphDataForCharacter(character, mirror);
        result = glyphData.isValid() && glyphData.font == &primaryFont;
    }

    if (isCacheable) {
        m_canUseSimplifiedTextMeasuringForAutoVariantCache.set(baseIndex, true);
        m_canUseSimplifiedTextMeasuringForAutoVariantCache.set(baseIndex + 1, result);
    }
    return result;
}

// For font families where any of the fonts don't have a valid entry in the OS/2 table
// for avgCharWidth, fallback to the legacy webkit behavior of getting the avgCharWidth
// from the width of a '0'. This only seems to apply to a fixed number of Mac fonts,
// but, in order to get similar rendering across platforms, we do this check for
// all platforms.
bool FontCascade::hasValidAverageCharWidth() const
{
    ASSERT(isMainThread());

    const auto& family = fontDescription().firstFamily().name;
    if (family.isEmpty())
        return false;

    if (!primaryFont().platformData().hasValidAverageCharWidth())
        return false;

    static constexpr SortedArraySet set { WTF::toArray<ComparableASCIILiteral>({
        "#GungSeo"_s,
        "#HeadLineA"_s,
        "#PCMyungjo"_s,
        "#PilGi"_s,
        "American Typewriter"_s,
        "Apple Braille"_s,
        "Apple LiGothic"_s,
        "Apple LiSung"_s,
        "Apple Symbols"_s,
        "AppleGothic"_s,
        "AppleMyungjo"_s,
        "Arial Hebrew"_s,
        "Chalkboard"_s,
        "Cochin"_s,
        "Corsiva Hebrew"_s,
        "Courier"_s,
        "Euphemia UCAS"_s,
        "Geneva"_s,
        "Gill Sans"_s,
        "Hei"_s,
        "Helvetica"_s,
        "Hoefler Text"_s,
        "InaiMathi"_s,
        "Kai"_s,
        "Lucida Grande"_s,
        "Marker Felt"_s,
        "Monaco"_s,
        "Mshtakan"_s,
        "New Peninim MT"_s,
        "Osaka"_s,
        "Raanana"_s,
        "STHeiti"_s,
        "Symbol"_s,
        "Times"_s,
    }) };
    return !set.contains(family);
}

std::optional<float> FontCascade::fastAverageCharWidthIfAvailable() const
{
    if (!hasValidAverageCharWidth())
        return std::nullopt;
    return roundf(primaryFont().avgCharWidth()); // FIXME: primaryFont() might not correspond to firstFamily().
}

Vector<LayoutRect> FontCascade::characterSelectionRectsForText(const TextRun& run, const LayoutRect& selectionRect, unsigned from, std::optional<unsigned> toOrEndOfRun) const
{
    unsigned to = toOrEndOfRun.value_or(run.length());
    ASSERT(from <= to);

    auto shapedText = layoutText(run, 0, run.length());
    auto widthsBefore = shapedText.cumulativeCharacterWidths();

    return Vector<LayoutRect>(to - from, [&](size_t i) {
        auto characterRect = selectionRect;
        auto beforeWidth = widthsBefore[from + i];
        auto afterWidth = widthsBefore[from + i + 1];
        characterRect.move(run.rtl() ? shapedText.totalWidth() - afterWidth : beforeWidth, 0);
        characterRect.setWidth(LayoutUnit::fromFloatCeil(afterWidth - beforeWidth));
        return characterRect;
    });
}

void FontCascade::adjustSelectionRectForText(const TextRun& run, TextAnalysis analysis, LayoutRect& selectionRect, unsigned from, std::optional<unsigned> to) const
{
    unsigned destination = to.value_or(run.length());

    if (analysis.canUseSimplifiedMeasuring() && canTakeFixedPitchFastContentMeasuring())
        return adjustSelectionRectForSimpleTextWithFixedPitch(run, selectionRect, from, destination);

    auto shapedText = layoutText(run, 0, run.length());
    auto beforeWidth = shapedText.widthOfCharactersBefore(from);
    auto afterWidth = shapedText.widthOfCharactersBefore(destination);
    selectionRect.move(run.rtl() ? shapedText.totalWidth() - afterWidth : beforeWidth, 0);
    selectionRect.setWidth(LayoutUnit::fromFloatCeil(afterWidth - beforeWidth));
}

int FontCascade::offsetForPosition(const TextRun& run, float x, bool includePartialGlyphs) const
{
    return layoutText(run, 0, run.length()).offsetForPosition(run.text(), x, includePartialGlyphs);
}

bool FontCascade::primaryFontCanApplyTransforms() const
{
    return protect(primaryFont())->canApplyTransforms({
        .enableKerning = enableKerning(),
        .requiresShaping = requiresShaping(),
        .synthesizesSmallCaps = fontDescription().variantCaps() != Style::FontVariantCaps::Normal,
        .emojiPresentation = fontDescription().variantEmoji() == Style::FontVariantEmoji::Emoji,
    });
}

// https://www.w3.org/TR/css-text-decor-3/#text-emphasis-style-property
bool FontCascade::canReceiveTextEmphasis(char32_t c)
{
    auto mask = U_GET_GC_MASK(c);
    if (mask & (U_GC_Z_MASK | U_GC_CN_MASK | U_GC_CC_MASK | U_GC_CF_MASK))
        return false;

    // Additional word-separator characters listed in CSS Text Level 3 Editor's Draft 3 November 2010.
    // https://www.w3.org/TR/css-text-3/#word-separator
    if (c == ethiopicWordspace || c == aegeanWordSeparatorLine || c == aegeanWordSeparatorDot
        || c == ugariticWordDivider || c == tibetanMarkIntersyllabicTsheg || c == tibetanMarkDelimiterTshegBstar)
        return false;

    if (mask & U_GC_P_MASK) {
        return c == '#' || c == '%' || c == '&' || c == '@'
            || c == arabicIndicPerMilleSign
            || c == arabicIndicPerTenThousandSign
            || c == arabicPercentSign
            || c == fullwidthAmpersand
            || c == fullwidthCommercialAt
            || c == fullwidthNumberSign
            || c == fullwidthPercentSign
            || c == partAlternationMark
            || c == perMilleSign
            || c == perTenThousandSign
            || c == pilcrowSign
            || c == reversedPilcrowSign
            || c == sectionSign
            || c == smallAmpersand
            || c == smallCommercialAt
            || c == smallNumberSign
            || c == smallPercentSign
            || c == swungDash
            || c == tironianSignEt;
    }

    return true;
}

bool FontCascade::isLoadingCustomFonts() const
{
    RefPtr fonts = m_fonts;
    return fonts && fonts->isLoadingCustomFonts();
}

bool FontCascade::computeUseBackslashAsYenSymbol() const
{
    return protect(FontCache::forCurrentThread())->useBackslashAsYenSignForFamily(m_fontDescription.firstFamily().name);
}

std::optional<GlyphData> FontCascade::emphasisMarkGlyphData(const AtomString& mark) const
{
    return protect(m_fonts)->emphasisMarkGlyphData(mark, m_fontDescription, protect(fontSelector()));
}

float FontCascade::emphasisMarkAscent(const AtomString& mark) const
{
    std::optional<GlyphData> markGlyphData = emphasisMarkGlyphData(mark);
    if (!markGlyphData)
        return 0;

    RefPtr markFontData = markGlyphData.value().font.get();
    ASSERT(markFontData);
    if (!markFontData)
        return 0;

    return markFontData->fontMetrics().ascent();
}

float FontCascade::emphasisMarkDescent(const AtomString& mark) const
{
    std::optional<GlyphData> markGlyphData = emphasisMarkGlyphData(mark);
    if (!markGlyphData)
        return 0;

    RefPtr markFontData = markGlyphData.value().font.get();
    ASSERT(markFontData);
    if (!markFontData)
        return 0;

    return markFontData->fontMetrics().descent();
}

const Font* FontCascade::fontForEmphasisMark(const AtomString& mark) const
{
    return protect(m_fonts)->fontForEmphasisMark(mark, m_fontDescription, protect(fontSelector()));
}

float FontCascade::emphasisMarkHeight(const AtomString& mark) const
{
    if (RefPtr font = fontForEmphasisMark(mark))
        return font->fontMetrics().height();
    return { };
}

ShapedText FontCascade::layoutTextWithoutCache(const TextRun& run, ForTextEmphasis forTextEmphasis) const
{
    return TextShaping::shape(*this, run, { }, TextShaping::Direction::Run, forTextEmphasis);
}

std::pair<float, float> FontCascade::verticalGlyphBounds(const TextRun& run, TextAnalysis analysis) const
{
    if (!analysis.canMeasureVerticalBoundsByCharacter())
        return layoutText(run, 0, run.length()).verticalGlyphBounds();

    std::optional<float> top;
    std::optional<float> bottom;
    bool isSmallCaps = fontDescription().variantCaps() == Style::FontVariantCaps::Small;
    Ref primaryFont = this->primaryFont();

    char32_t character = 0;
    unsigned clusterLength = 0;
    SurrogatePairAwareTextIterator textIterator { run.span16(), 0, run.length() };
    while (textIterator.consume(character, clusterLength)) {
        if (isSmallCaps)
            character = capitalForSynthesizedSmallCaps(character).value_or(character);

        auto glyphData = glyphDataForCharacter(character, run.rtl());
        Ref font = glyphData.font ? Ref { *glyphData.font } : primaryFont;
        auto bounds = font->boundsForGlyph(glyphData.glyph);
        top = std::min(top.value_or(bounds.y()), bounds.y());
        bottom = std::max(bottom.value_or(bounds.maxY()), bounds.maxY());
        textIterator.advance(clusterLength);
    }
    return { top.value_or(0), bottom.value_or(0) };
}

Vector<float> FontCascade::glyphAdvancesByCharacter(const TextRun& run) const
{
    return layoutText(run, 0, run.length()).glyphAdvancesByCharacter();
}

void FontCascade::adjustSelectionRectForSimpleTextWithFixedPitch(const TextRun& run, LayoutRect& selectionRect, unsigned from, unsigned to) const
{
    bool whitespaceIsCollapsed = !run.spacing().tabSize;
    float beforeWidth = widthForSimpleTextWithFixedPitch(run.text().left(from), whitespaceIsCollapsed);
    float afterWidth = widthForSimpleTextWithFixedPitch(run.text().left(to), whitespaceIsCollapsed);
    if (run.rtl()) {
        float totalWidth = widthForSimpleTextWithFixedPitch(run.text(), whitespaceIsCollapsed);
        selectionRect.move(totalWidth - afterWidth, 0);
    } else
        selectionRect.move(beforeWidth, 0);
    selectionRect.setWidth(LayoutUnit::fromFloatCeil(afterWidth - beforeWidth));
}

TextStream& operator<<(TextStream& ts, const FontCascade& fontCascade)
{
    ts << fontCascade.fontDescription();

    if (fontCascade.fontSelector())
        ts << ", font selector "_s << fontCascade.fontSelector();

    if (fontCascade.fonts())
        ts << ", generation "_s << fontCascade.fonts()->generation();

    return ts;
}

} // namespace WebCore
