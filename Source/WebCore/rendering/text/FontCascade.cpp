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
#include "ComplexTextBuilder.h"
#include "ControlCharacterDisplay.h"
#include "FloatRect.h"
#include "FontCache.h"
#include "FontCascadeCache.h"
#include "FontCascadeInlines.h"
#include "FontInlines.h"
#include "GlyphBuffer.h"
#include "GraphicsContext.h"
#include "LayoutRect.h"
#include "SimpleTextBuilder.h"
#include "SurrogatePairAwareTextIterator.h"
#include "TextRun.h"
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

Markable<FontCascade::CodePath> FontCascade::s_forcedCodePath = std::nullopt;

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
    if (platformData.hasItalicTrait())
        description.setFontStyle(CSS::Keyword::Italic { });
    if (platformData.hasBoldTrait())
        description.setWeight(CSS::Keyword::Bold { });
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
        return cachedWidth(minimumCodePathForCharacters(run, analysis), run, glyphOverflow);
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
    return cachedWidth(minimumCodePathForCharacters(run), run, glyphOverflow);
}

bool FontCascade::widthsDependOnlyOnTextAndFonts(TextAnalysis analysis) const
{
    return !letterSpacing() && !wordSpacing() && !analysis.mayUseFallbackFonts();
}

float FontCascade::cachedWidth(CodePath minimumCodePath, const TextRun& run, GlyphOverflow* glyphOverflow) const
{
    if (!run.length())
        return 0;

    if (minimumCodePath != CodePath::Complex) {
        // The simple path can optimize the case where glyph overflow is not observable.
        if (minimumCodePath != CodePath::SimpleWithGlyphOverflow && (glyphOverflow && !glyphOverflow->computeBounds))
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

    float result = width(codePathForPrimaryFont(minimumCodePath), run, glyphOverflow);

    if (cacheEntry) {
        cacheEntry->width = result;
        if (glyphOverflow)
            cacheEntry->glyphOverflow = *glyphOverflow;
    }
    return result;
}

float FontCascade::width(CodePath codePathToUse, const TextRun& run, GlyphOverflow* glyphOverflow) const
{
    if (codePathToUse == CodePath::Complex)
        return ComplexTextBuilder::build(*this, run, ComplexTextBuilder::WritingDirection::Natural, ForTextEmphasis::No, glyphOverflow).width;
    return SimpleTextBuilder::build(*this, run, ForTextEmphasis::No, glyphOverflow).totalWidth();
}

float FontCascade::widthForTextUsingSimplifiedMeasuring(StringView text, TextDirection textDirection, DirectionalOverride directionalOverride) const
{
    if (text.isEmpty())
        return 0;
    ASSERT(minimumCodePathForCharacters(TextRun(text)) != CodePath::Complex);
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
        result = width(CodePath::Complex, run);
    } else {
        // Like SimpleTextBuilder, the simple path shapes by direction alone.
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
    auto analysis = analyzeExcludingFontSpecificChecks(text);
    if (analysis.hasOnlySimpleCharacters() && canUseSimplifiedTextMeasuring(text))
        analysis.m_facts.add(TextAnalysis::Fact::CanUseSimplifiedMeasuring);
    return analysis;
}

TextAnalysis FontCascade::analyzeExcludingFontSpecificChecks(StringView text)
{
    EnumSet<TextAnalysis::Fact> facts;
    switch (text.is8Bit() ? CodePath::Simple : characterRangeCodePath(text.span16())) {
    case CodePath::Simple:
        facts.add(TextAnalysis::Fact::HasOnlySimpleCharacters);
        break;
    case CodePath::SimpleWithGlyphOverflow:
        facts.add(TextAnalysis::Fact::CanMeasureVerticalBoundsByCharacter);
        break;
    case CodePath::Complex:
        break;
    }
    if (!text.contains(tabCharacter))
        facts.add(TextAnalysis::Fact::HasNoTabs);
    return TextAnalysis { facts };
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

    if (s_forcedCodePath && *s_forcedCodePath != CodePath::Simple)
        return false;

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

    if (analysis.canUseSimplifiedMeasuring() && canTakeFixedPitchFastContentMeasuring() && minimumCodePathForCharacters(run, analysis) != CodePath::Complex)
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

void FontCascade::setForcedCodePath(Markable<CodePath> p)
{
    s_forcedCodePath = p;
}

FontCascade::CodePath FontCascade::codePathForShaping(const TextRun& run) const
{
    if (s_forcedCodePath)
        return *s_forcedCodePath;

    return codePathForPrimaryFont(minimumCodePathForCharacters(run));
}

FontCascade::CodePath FontCascade::codePathForPrimaryFont(CodePath minimumCodePath) const
{
    if (s_forcedCodePath || minimumCodePath == CodePath::Complex || primaryFontCanApplyTransforms())
        return minimumCodePath;
    return CodePath::Complex;
}

FontCascade::CodePath FontCascade::minimumCodePathForCharacters(const TextRun& run, TextAnalysis analysis) const
{
    if (s_forcedCodePath)
        return *s_forcedCodePath;

    // FIXME: https://bugs.webkit.org/show_bug.cgi?id=150791: @font-face features should also cause this to be complex.

    if (run.is8Bit() || analysis.hasOnlySimpleCharacters())
        return CodePath::Simple;

    // Start from 0 since drawing and highlighting also measure the characters before run->from.
    return characterRangeCodePath(run.span16());
}

FontCascade::CodePath FontCascade::characterRangeCodePath(std::span<const char16_t> span)
{
    // FIXME: Should use a UnicodeSet in ports where ICU is used. Note that we 
    // can't simply use UnicodeCharacter Property/class because some characters
    // are not 'combining', but still need to go to the complex path.
    // Alternatively, we may as well consider binary search over a sorted
    // list of ranges.
    CodePath result = CodePath::Simple;
    bool previousCharacterIsEmojiGroupCandidate = false;
    size_t size = span.size();
    for (size_t i = 0; i < size; ++i) {
        auto c = span[i];
        if (c == zeroWidthJoiner && previousCharacterIsEmojiGroupCandidate)
            return CodePath::Complex;
        
        previousCharacterIsEmojiGroupCandidate = false;
        if (c < 0x2E5) // U+02E5 through U+02E9 (Modifier Letters : Tone letters)  
            continue;
        if (c <= 0x2E9) 
            return CodePath::Complex;

        if (c < 0x300) // U+0300 through U+036F Combining diacritical marks
            continue;
        if (c <= 0x36F)
            return CodePath::Complex;

        if (c < 0x0591 || c == 0x05BE) // U+0591 through U+05CF excluding U+05BE Hebrew combining marks, Hebrew punctuation Paseq, Sof Pasuq and Nun Hafukha
            continue;
        if (c <= 0x05CF)
            return CodePath::Complex;

        // U+0600 through U+109F Arabic, Syriac, Thaana, NKo, Samaritan, Mandaic,
        // Devanagari, Bengali, Gurmukhi, Gujarati, Oriya, Tamil, Telugu, Kannada, 
        // Malayalam, Sinhala, Thai, Lao, Tibetan, Myanmar
        if (c < 0x0600) 
            continue;
        if (c <= 0x109F)
            return CodePath::Complex;

        // U+1100 through U+11FF Hangul Jamo (only Ancient Korean should be left here if you precompose;
        // Modern Korean will be precomposed as a result of step A)
        if (c < 0x1100)
            continue;
        if (c <= 0x11FF)
            return CodePath::Complex;

        if (c < 0x135D) // U+135D through U+135F Ethiopic combining marks
            continue;
        if (c <= 0x135F)
            return CodePath::Complex;

        if (c < 0x1700) // U+1780 through U+18AF Tagalog, Hanunoo, Buhid, Taghanwa,Khmer, Mongolian
            continue;
        if (c <= 0x18AF)
            return CodePath::Complex;

        if (c < 0x1900) // U+1900 through U+194F Limbu (Unicode 4.0)
            continue;
        if (c <= 0x194F)
            return CodePath::Complex;

        if (c < 0x1980) // U+1980 through U+19DF New Tai Lue
            continue;
        if (c <= 0x19DF)
            return CodePath::Complex;

        if (c < 0x1A00) // U+1A00 through U+1CFF Buginese, Tai Tham, Balinese, Batak, Lepcha, Vedic
            continue;
        if (c <= 0x1CFF)
            return CodePath::Complex;

        if (c < 0x1DC0) // U+1DC0 through U+1DFF Comining diacritical mark supplement
            continue;
        if (c <= 0x1DFF)
            return CodePath::Complex;

        // U+1E00 through U+2000 characters with diacritics and stacked diacritics
        if (c <= 0x2000) {
            result = CodePath::SimpleWithGlyphOverflow;
            continue;
        }

        if (c < 0x20D0) // U+20D0 through U+20FF Combining marks for symbols
            continue;
        if (c <= 0x20FF)
            return CodePath::Complex;

        if (c < 0x26F9)
            continue;
        if (c < 0x26FA)
            return CodePath::Complex;

        if (c < 0x2CEF) // U+2CEF through U+2CF1 Combining marks for Coptic
            continue;
        if (c <= 0x2CF1)
            return CodePath::Complex;

        if (c < 0x302A) // U+302A through U+302F Ideographic and Hangul Tone marks
            continue;
        if (c <= 0x302F)
            return CodePath::Complex;

        if (c < 0x3099)
            continue;
        if (c < 0x309D)
            return CodePath::Complex; // KATAKANA-HIRAGANA (SEMI-)VOICED SOUND MARKS require character composition

        if (c < 0xA67C) // U+A67C through U+A67D Combining marks for old Cyrillic
            continue;
        if (c <= 0xA67D)
            return CodePath::Complex;

        if (c < 0xA6F0) // U+A6F0 through U+A6F1 Combining mark for Bamum
            continue;
        if (c <= 0xA6F1)
            return CodePath::Complex;

        // U+A800 through U+ABFF Nagri, Phags-pa, Saurashtra, Devanagari Extended,
        // Hangul Jamo Ext. A, Javanese, Myanmar Extended A, Tai Viet, Meetei Mayek,
        if (c < 0xA800) 
            continue;
        if (c <= 0xABFF)
            return CodePath::Complex;

        if (c < 0xD7B0) // U+D7B0 through U+D7FF Hangul Jamo Ext. B
            continue;
        if (c <= 0xD7FF)
            return CodePath::Complex;

        if (c <= 0xDBFF) {
            // High surrogate

            if (i + 1 == size)
                continue;

            char16_t next = span[++i];
            if (!U16_IS_TRAIL(next))
                continue;

            char32_t supplementaryCharacter = U16_GET_SUPPLEMENTARY(c, next);

            if (supplementaryCharacter < 0x10A00)
                continue;
            if (supplementaryCharacter < 0x10A60) // Kharoshthi
                return CodePath::Complex;
            if (supplementaryCharacter < 0x11000)
                continue;
            if (supplementaryCharacter < 0x11080) // Brahmi
                return CodePath::Complex;
            if (supplementaryCharacter < 0x110D0) // Kaithi
                return CodePath::Complex;
            if (supplementaryCharacter < 0x11100)
                continue;
            if (supplementaryCharacter < 0x11150) // Chakma
                return CodePath::Complex;
            if (supplementaryCharacter < 0x11180) // Mahajani
                return CodePath::Complex;
            if (supplementaryCharacter < 0x111E0) // Sharada
                return CodePath::Complex;
            if (supplementaryCharacter < 0x11200)
                continue;
            if (supplementaryCharacter < 0x11250) // Khojki
                return CodePath::Complex;
            if (supplementaryCharacter < 0x112B0)
                continue;
            if (supplementaryCharacter < 0x11300) // Khudawadi
                return CodePath::Complex;
            if (supplementaryCharacter < 0x11380) // Grantha
                return CodePath::Complex;
            if (supplementaryCharacter < 0x11400)
                continue;
            if (supplementaryCharacter < 0x11480) // Newa
                return CodePath::Complex;
            if (supplementaryCharacter < 0x114E0) // Tirhuta
                return CodePath::Complex;
            if (supplementaryCharacter < 0x11580)
                continue;
            if (supplementaryCharacter < 0x11600) // Siddham
                return CodePath::Complex;
            if (supplementaryCharacter < 0x11660) // Modi
                return CodePath::Complex;
            if (supplementaryCharacter < 0x11680)
                continue;
            if (supplementaryCharacter < 0x116D0) // Takri
                return CodePath::Complex;
            if (supplementaryCharacter < 0x11700)
                continue;
            if (supplementaryCharacter < 0x11C00) // Ahom, Dogra, Dives Akuru, Nandinagari, Zanabazar Square, Soyombo, Warang Citi, Pau Cin Hau
                return CodePath::Complex;
            if (supplementaryCharacter < 0x11C70) // Bhaiksuki
                return CodePath::Complex;
            if (supplementaryCharacter < 0x11CC0) // Marchen
                return CodePath::Complex;
            if (supplementaryCharacter < 0x16B00)
                continue;
            if (supplementaryCharacter < 0x16B90) // Pahawh Hmong
                return CodePath::Complex;
            if (supplementaryCharacter < 0x1E900)
                continue;
            if (supplementaryCharacter < 0x1E960) // Adlam
                return CodePath::Complex;
            if (supplementaryCharacter < 0x1F1E6) // U+1F1E6 through U+1F1FF Regional Indicator Symbols
                continue;
            if (supplementaryCharacter <= 0x1F1FF)
                return CodePath::Complex;

            if (isEmojiFitzpatrickModifier(supplementaryCharacter))
                return CodePath::Complex;
            if (isEmojiGroupCandidate(supplementaryCharacter)) {
                previousCharacterIsEmojiGroupCandidate = true;
                continue;
            }

            if (supplementaryCharacter < 0xE0000)
                continue;
            if (supplementaryCharacter < 0xE0080) // Tags
                return CodePath::Complex;
            if (supplementaryCharacter < 0xE0100) // U+E0100 through U+E01EF Unicode variation selectors.
                continue;
            if (supplementaryCharacter <= 0xE01EF)
                return CodePath::Complex;

            // FIXME: Check for Brahmi (U+11000 block), Kaithi (U+11080 block) and other complex scripts
            // in plane 1 or higher.

            continue;
        }

        if (c < 0xFE00) // U+FE00 through U+FE0F Unicode variation selectors
            continue;
        if (c <= 0xFE0F)
            return CodePath::Complex;

        if (c < 0xFE20) // U+FE20 through U+FE2F Combining half marks
            continue;
        if (c <= 0xFE2F)
            return CodePath::Complex;
    }
    return result;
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
    if (codePathForShaping(run) == CodePath::Complex)
        return ComplexTextBuilder::build(*this, run, ComplexTextBuilder::WritingDirection::Run, forTextEmphasis);
    return SimpleTextBuilder::build(*this, run, forTextEmphasis);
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
