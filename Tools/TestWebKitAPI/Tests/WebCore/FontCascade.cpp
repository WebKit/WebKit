/*
 * Copyright (C) 2024 Apple Inc. All rights reserved.
 * Copyright (C) 2013 Google Inc. All rights reserved.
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
 * THIS SOFTWARE IS PROVIDED BY APPLE INC. AND ITS CONTRIBUTORS ``AS IS''
 * AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO,
 * THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR
 * PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL APPLE INC. OR ITS CONTRIBUTORS
 * BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR
 * CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF
 * SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
 * INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN
 * CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE)
 * ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF
 * THE POSSIBILITY OF SUCH DAMAGE.
 */

#include "config.h"
#include <WebCore/Font.h>
#include <WebCore/FontCache.h>
#include <WebCore/FontCascade.h>
#include <WebCore/FontCascadeFonts.h>
#include <WebCore/FontCascadeInlines.h>
#include <WebCore/ShapedTextAndDisplayList.h>
#include <WebCore/TextRun.h>
#include <algorithm>
#include <wtf/unicode/CharacterNames.h>

namespace TestWebKitAPI {

using namespace WebCore;
using CodePath = FontCascade::CodePath;

static void testCodePath(char16_t codePoint, CodePath codePath)
{
    std::array<char16_t, 1> target = { codePoint };
    EXPECT_EQ(codePath, FontCascade::characterRangeCodePath(std::span<char16_t>(target))) << "target: " << static_cast<int>(target[0]);
}

static std::array<char16_t, 2> surrogatePair(char32_t supplementaryCharacter)
{
    char16_t high = 0xD800 + ((supplementaryCharacter - 0x10000) >> 10);
    char16_t low = 0xDC00 + ((supplementaryCharacter - 0x10000) & 0x3FF);
    return { high, low };
}

static void testSupplementaryCodePath(char32_t codePoint, CodePath codePath)
{
    auto target = surrogatePair(codePoint);
    EXPECT_EQ(codePath, FontCascade::characterRangeCodePath(std::span<char16_t>(target))) << "target: U+" << std::hex << static_cast<uint32_t>(codePoint);
}

struct CodePathRange {
    char16_t start;
    char16_t end;
    CodePath path;
    CodePath belowPath { CodePath::Simple };
    CodePath abovePath { CodePath::Simple };
};

static void testCodePathRange(CodePathRange range)
{
    std::array<char16_t, 1> below = { static_cast<char16_t>(range.start - 1) };
    std::array<char16_t, 1> start = { range.start };
    std::array<char16_t, 1> middle = { static_cast<char16_t>((range.start + range.end) / 2) };
    std::array<char16_t, 1> end = { range.end };
    std::array<char16_t, 1> above = { static_cast<char16_t>(range.end + 1) };

    EXPECT_EQ(range.belowPath, FontCascade::characterRangeCodePath(std::span<char16_t>(below))) << "below: " << std::hex << static_cast<int>(below[0]);
    EXPECT_EQ(range.path, FontCascade::characterRangeCodePath(std::span<char16_t>(start))) << "start: " << std::hex << static_cast<int>(start[0]);
    EXPECT_EQ(range.path, FontCascade::characterRangeCodePath(std::span<char16_t>(middle))) << "middle: " << std::hex << static_cast<int>(middle[0]);
    EXPECT_EQ(range.path, FontCascade::characterRangeCodePath(std::span<char16_t>(end))) << "end: " << std::hex << static_cast<int>(end[0]);
    EXPECT_EQ(range.abovePath, FontCascade::characterRangeCodePath(std::span<char16_t>(above))) << "above: " << std::hex << static_cast<int>(above[0]);
}

TEST(FontCascadeTest, EqualityWithNullFonts)
{
    FontCascadeDescription description;
    description.setOneFamily("Times"_s);
    description.setUsedSize(16);

    FontCascade a(FontCascadeDescription { description });
    FontCascade b(FontCascadeDescription { description });

    // Both have null m_fonts (update() not called). They should be equal.
    EXPECT_TRUE(a == b);
}

// Testing characterRangeCodePath for non-surrogate codepoints
TEST(FontCascadeTest, characterRangeCodePath_NonSurrogates)
{
    // U+02E5 through U+02E9 (Modifier Letters : Tone letters)
    testCodePathRange({ 0x02E5, 0x02E9, CodePath::Complex });
    // U+0300 through U+036F Combining diacritical marks
    testCodePathRange({ 0x0300, 0x036F, CodePath::Complex });
    // U+0591 through U+05CF excluding U+05BE Hebrew combining marks, Hebrew punctuation Paseq, Sof Pasuq and Nun Hafukha
    testCodePathRange({ 0x0591, 0x05BD, CodePath::Complex });
    testCodePath(0x5BE, CodePath::Simple);
    testCodePathRange({ 0x05BF, 0x05CF, CodePath::Complex });
    // U+0600 through U+109F Arabic, Syriac, Thaana, NKo, Samaritan, Mandaic,
    // Devanagari, Bengali, Gurmukhi, Gujarati, Oriya, Tamil, Telugu, Kannada,
    // Malayalam, Sinhala, Thai, Lao, Tibetan, Myanmar
    testCodePathRange({ 0x0600, 0x109F, CodePath::Complex });
    // U+1100 through U+11FF Hangul Jamo (only Ancient Korean should be left here if you precompose;
    // Modern Korean will be precomposed as a result of step A)
    testCodePathRange({ 0x1100, 0x11FF, CodePath::Complex });
    // U+135D through U+135F Ethiopic combining marks
    testCodePathRange({ 0x135D, 0x135F, CodePath::Complex });
    // U+1700 through U+18AF Tagalog, Hanunoo, Buhid, Taghanwa,Khmer, Mongolian
    testCodePathRange({ 0x1700, 0x18AF, CodePath::Complex });
    // U+1900 through U+194F Limbu (Unicode 4.0)
    testCodePathRange({ 0x1900, 0x194F, CodePath::Complex });
    // U+1980 through U+19DF New Tai Lue
    testCodePathRange({ 0x1980, 0x19DF, CodePath::Complex });
    // U+1A00 through U+1CFF Buginese, Tai Tham, Balinese, Batak, Lepcha, Vedic
    testCodePathRange({ 0x1A00, 0x1CFF, CodePath::Complex });
    // U+1DC0 through U+1DFF Comining diacritical mark supplement
    testCodePathRange({ 0x1DC0, 0x1DFF, CodePath::Complex, CodePath::Simple, CodePath::SimpleWithGlyphOverflow });
    // U+1E00 through U+2000 characters with diacritics and stacked diacritics
    testCodePathRange({ 0x1E00, 0x2000, CodePath::SimpleWithGlyphOverflow, CodePath::Complex, CodePath::Simple });
    // U+20D0 through U+20FF Combining marks for symbols
    testCodePathRange({ 0x20D0, 0x20FF, CodePath::Complex });
    testCodePath(0x26F9, CodePath::Complex);
    // U+2CEF through U+2CF1 Combining marks for Coptic
    testCodePathRange({ 0x2CEF, 0x2CF1, CodePath::Complex });
    // U+302A through U+302F Ideographic and Hangul Tone marks
    testCodePathRange({ 0x302A, 0x302F, CodePath::Complex });
    // KATAKANA-HIRAGANA (SEMI-)VOICED SOUND MARKS require character composition
    testCodePathRange({ 0x3099, 0x309C, CodePath::Complex });
    // U+A67C through U+A67D Combining marks for old Cyrillic
    testCodePathRange({ 0xA67C, 0xA67D, CodePath::Complex });
    // U+A6F0 through U+A6F1 Combining mark for Bamum
    testCodePathRange({ 0xA6F0, 0xA6F1, CodePath::Complex });
    // U+A800 through U+ABFF Nagri, Phags-pa, Saurashtra, Devanagari Extended,
    // Hangul Jamo Ext. A, Javanese, Myanmar Extended A, Tai Viet, Meetei Mayek,
    testCodePathRange({ 0xA800, 0xABFF, CodePath::Complex });
    // U+D7B0 through U+D7FF Hangul Jamo Ext. B
    testCodePathRange({ 0xD7B0, 0xD7FF, CodePath::Complex });
    // U+FE00 through U+FE0F Unicode variation selectors
    testCodePathRange({ 0xFE00, 0xFE0F, CodePath::Complex });
    // U+FE20 through U+FE2F Combining half marks
    testCodePathRange({ 0xFE20, 0xFE2F, CodePath::Complex });
}

// Testing characterRangeCodePath for supplementary-plane codepoints
TEST(FontCascadeTest, characterRangeCodePath_Surrogates)
{
    // U+16B00 through U+16B8F Pahawh Hmong
    testSupplementaryCodePath(0x16B00, CodePath::Complex);
    testSupplementaryCodePath(0x16B16, CodePath::Complex);
    testSupplementaryCodePath(0x16B30, CodePath::Complex);
    testSupplementaryCodePath(0x16B8F, CodePath::Complex);
}

// Purging inactive font data must flush the per-FontCascadeFonts shaped text caches.
// A GlyphBuffer cached there holds only weak Font references, so a Font referenced only by a
// cached shaped run can be destroyed by FontCache::purgeInactiveFontData (it has one ref); if the
// cache is not flushed on purge, a later paint may dereference an expired weak pointer in
// GlyphPainter::drawGlyphBuffer() and crash. rdar://173222307
TEST(FontCascadeTest, PurgeInactiveFontDataClearsShapedTextCache)
{
    FontCascadeDescription description;
    description.setOneFamily("Times"_s);
    description.setUsedSize(16);
    FontCascade font(WTF::move(description));
    font.update();

    RefPtr fonts = font.fonts();
    ASSERT_TRUE(fonts);

    fonts->shapedTextCache().add("hello world"_str, makeUnique<ShapedTextAndDisplayList>());
    EXPECT_FALSE(fonts->shapedTextCache().isEmpty());

    FontCache::forCurrentThread().purgeInactiveFontData();

    EXPECT_TRUE(fonts->shapedTextCache().isEmpty());
}

// The complex text path must retain the system fallback fonts it uses (like the simple path), otherwise a
// cached shaped run's weak Font reference dangles once FontCache::purgeInactiveFontData reclaims the font.
TEST(FontCascadeTest, ComplexTextRetainsSystemFallbackFonts)
{
    FontCascadeDescription description;
    description.setOneFamily("Times"_s);
    description.setUsedSize(16);
    FontCascade fontCascade(WTF::move(description));
    fontCascade.update();

    // Complex-script characters Times cannot render, forcing Core Text system fallbacks.
    static constexpr std::array<char16_t, 8> characters { 0x06D8, 0x092D, 0x0B40, 0x0F96, 0x0DBD, 0x0EAF, 0xA86C, 0x0ACF };
    String text { std::span<const char16_t> { characters } };
    TextRun run { text };

    ASSERT_EQ(fontCascade.codePathForShaping(run), CodePath::Complex);
    auto result = fontCascade.layoutText(run, 0, run.length());

    // Each fallback font must be retained beyond FontCache's own reference, so a purge cannot reclaim it.
    // The glyph buffer's references are weak, so they won't affect the test.
    bool hasUsedFallbackFont = false;
    for (unsigned i = 0; i < result.glyphBuffer.size(); ++i) {
        auto& font = result.glyphBuffer.fontAt(i);
        if (&font == &fontCascade.primaryFont())
            continue;
        hasUsedFallbackFont = true;
        EXPECT_FALSE(font.hasOneRef());
    }
    ASSERT_TRUE(hasUsedFallbackFont);
}

static FontCascade createFontCascadeWithFamily(ASCIILiteral family)
{
    FontCascadeDescription description;
    description.setOneFamily(family);
    description.setUsedSize(16);
    FontCascade fontCascade(WTF::move(description));
    fontCascade.update();
    return fontCascade;
}

static void testPositions(const ShapedText& shapedText, const String& text)
{
    bool isLTR = shapedText.direction == TextDirection::LTR;

    EXPECT_EQ(shapedText.widthOfCharactersBefore(0), 0);
    EXPECT_NEAR(shapedText.widthOfCharactersBefore(text.length()), shapedText.width, 0.01);

    auto widthsBefore = shapedText.cumulativeCharacterWidths();
    EXPECT_EQ(widthsBefore.size(), text.length() + 1);
    for (unsigned i = 0; i < widthsBefore.size(); ++i)
        EXPECT_NEAR(widthsBefore[i], shapedText.widthOfCharactersBefore(i), 0.01);

    auto advances = shapedText.glyphAdvancesByCharacter();
    EXPECT_EQ(advances.size(), text.length());
    EXPECT_NEAR(std::ranges::fold_left(advances, 0.0f, std::plus<> { }), shapedText.width, 0.01);

    for (unsigned i = 0; i < text.length(); ++i) {
        auto width = shapedText.widthOfCharactersBefore(i + 1) - shapedText.widthOfCharactersBefore(i);
        EXPECT_GT(width, 0);
        EXPECT_NEAR(advances[i], width, 0.01);
        auto left = isLTR ? shapedText.widthOfCharactersBefore(i) : shapedText.totalWidth() - shapedText.widthOfCharactersBefore(i + 1);
        EXPECT_EQ(shapedText.offsetForPosition(text, left + width / 2, false), i);
        EXPECT_EQ(shapedText.offsetForPosition(text, left + width / 4, true), isLTR ? i : i + 1);
        EXPECT_EQ(shapedText.offsetForPosition(text, left + width * 3 / 4, true), isLTR ? i + 1 : i);
    }

    EXPECT_EQ(shapedText.offsetForPosition(text, -1, true), isLTR ? 0 : text.length());
    EXPECT_EQ(shapedText.offsetForPosition(text, shapedText.totalWidth() + 1, true), isLTR ? text.length() : 0);
}

TEST(FontCascadeTest, ShapedTextPositions)
{
    auto fontCascade = createFontCascadeWithFamily("Times"_s);
    auto shape = [&](const String& text, TextDirection direction) {
        return fontCascade.layoutText(TextRun { text, { .direction = direction } }, 0, text.length());
    };

    auto latin = "the quick brown fox"_str;
    testPositions(shape(latin, TextDirection::LTR), latin);
    testPositions(shape(latin, TextDirection::RTL), latin);

    TextRun stretchedRun { latin, { .spacing = { .horizontalGlyphStretch = 2 } } };
    auto stretched = fontCascade.layoutText(stretchedRun, 0, latin.length());
    EXPECT_NEAR(stretched.width, shape(latin, TextDirection::LTR).width * 2, 0.01);
    testPositions(stretched, latin);

    static constexpr std::array<char16_t, 7> hebrewCharacters { 0x05E9, 0x05DC, 0x05D5, 0x05DD, ' ', 0x05D0, 0x05D1 };
    String hebrew { std::span<const char16_t> { hebrewCharacters } };
    testPositions(shape(hebrew, TextDirection::RTL), hebrew);

#if ENABLE(TEXT_JUSTIFICATION_AROUND_IDEOGRAPHS)
    static constexpr std::array<char16_t, 3> ideographs { 0x6C34, 0x6C34, 0x6C34 };
    String chinese { std::span<const char16_t> { ideographs } };
    TextRun expandedRun { chinese, { .spacing = { .expansion = 60, .expansionBehavior = ExpansionBehavior::allowLeftOnly() } } };
    auto expanded = fontCascade.layoutText(expandedRun, 0, chinese.length());
    EXPECT_NEAR(expanded.width, shape(chinese, TextDirection::LTR).width + 60, 0.01);
    ASSERT_NE(fontCascade.codePathForShaping(expandedRun), CodePath::Complex);
    EXPECT_GT(x(expanded.glyphBuffer.originAt(0)), 0);
    testPositions(expanded, chinese);
#endif
}

TEST(FontCascadeTest, ShapedTextOffsetForPositionInLigatureWithMark)
{
    auto fontCascade = createFontCascadeWithFamily("Times"_s);
    Ref font = fontCascade.primaryFont();

    ShapedText shapedText;
    shapedText.textLength = 3;
    shapedText.width = 20;
    shapedText.glyphBuffer.add(1, font, 20, 0);
    shapedText.glyphBuffer.add(2, font, 0, 2);
    static constexpr std::array<char16_t, 3> latinCharacters { 'f', 'i', 0x0301 };
    String latin { std::span<const char16_t> { latinCharacters } };
    EXPECT_EQ(shapedText.offsetForPosition(latin, 2, true), 0u);
    EXPECT_EQ(shapedText.offsetForPosition(latin, 8, true), 1u);
    EXPECT_EQ(shapedText.offsetForPosition(latin, 12, true), 1u);
    EXPECT_EQ(shapedText.offsetForPosition(latin, 18, true), 3u);

    shapedText.direction = TextDirection::RTL;
    shapedText.glyphBuffer.reverse(0, 2);
    static constexpr std::array<char16_t, 3> arabicCharacters { 0x0644, 0x0627, 0x064B };
    String arabic { std::span<const char16_t> { arabicCharacters } };
    EXPECT_EQ(shapedText.offsetForPosition(arabic, 2, true), 3u);
    EXPECT_EQ(shapedText.offsetForPosition(arabic, 8, true), 1u);
    EXPECT_EQ(shapedText.offsetForPosition(arabic, 12, true), 1u);
    EXPECT_EQ(shapedText.offsetForPosition(arabic, 18, true), 0u);
}

TEST(FontCascadeTest, ShapedTextDividesLigatures)
{
    auto fontCascade = createFontCascadeWithFamily("Helvetica"_s);
    auto text = "wfla"_str;
    TextRun run { text };
#if PLATFORM(COCOA)
    ASSERT_NE(fontCascade.codePathForShaping(run), CodePath::Complex);
#endif
    auto shapedText = fontCascade.layoutText(run, 0, text.length());
    ASSERT_EQ(shapedText.glyphBuffer.size(), 3u);

    auto before = shapedText.widthOfCharactersBefore(1);
    auto after = shapedText.widthOfCharactersBefore(3);
    EXPECT_GT(after, before);
    EXPECT_NEAR(shapedText.widthOfCharactersBefore(2), (before + after) / 2, 0.01);

    auto advances = shapedText.glyphAdvancesByCharacter();
    ASSERT_EQ(advances.size(), 4u);
    EXPECT_NEAR(advances[0], before, 0.01);
    EXPECT_NEAR(advances[1], after - before, 0.01);
    EXPECT_EQ(advances[2], 0);
    EXPECT_NEAR(advances[3], shapedText.width - after, 0.01);
}

TEST(FontCascadeTest, ShapedTextKeepsInvisibleCharactersOutOfOtherGlyphs)
{
    auto fontCascade = createFontCascadeWithFamily("Times"_s);
    static constexpr std::array<char16_t, 3> characters { 'a', zeroWidthNonJoiner, 'b' };
    String text { std::span<const char16_t> { characters } };
    auto shapedText = fontCascade.layoutText(TextRun { text }, 0, text.length());

    EXPECT_GT(shapedText.widthOfCharactersBefore(1), 0);
    EXPECT_NEAR(shapedText.widthOfCharactersBefore(1), shapedText.widthOfCharactersBefore(2), 0.01);
}

TEST(FontCascadeTest, ShapedTextSubrange)
{
    // "AV" kerns, so shaping each half on its own would put the V in a different place.
    auto fontCascade = createFontCascadeWithFamily("Times"_s);
    auto text = "xAVx"_str;
    auto whole = fontCascade.layoutText(TextRun { text }, 0, 4);
    auto firstHalf = fontCascade.layoutText(TextRun { text }, 0, 2);
    auto secondHalf = fontCascade.layoutText(TextRun { text }, 2, 4);
    EXPECT_LT(whole.width, fontCascade.width("xA"_s) + fontCascade.width("Vx"_s));

    ASSERT_EQ(firstHalf.glyphBuffer.size(), 2u);
    ASSERT_EQ(secondHalf.glyphBuffer.size(), 2u);
    EXPECT_EQ(secondHalf.glyphBuffer.glyphAt(0), whole.glyphBuffer.glyphAt(2));
    EXPECT_NEAR(width(secondHalf.glyphBuffer.initialAdvance()), whole.widthOfCharactersBefore(2), 0.01);
}

TEST(FontCascadeTest, ShapedTextSubrangeWithReorderedGlyphs)
{
    auto fontCascade = createFontCascadeWithFamily("Times"_s);
    Ref font = fontCascade.primaryFont();

    ShapedText shapedText;
    shapedText.textLength = 4;
    shapedText.width = 60;
    shapedText.glyphBuffer.add(1, font, 10, 3);
    shapedText.glyphBuffer.add(2, font, 20, 0);
    shapedText.glyphBuffer.add(3, font, makeGlyphBufferAdvance(30, 0), 2, { 5, 6 });

    auto subrange = shapedText.subrange(2, 2);
    ASSERT_EQ(subrange.glyphBuffer.size(), 2u);
    EXPECT_EQ(width(subrange.glyphBuffer.initialAdvance()), 0);
    EXPECT_EQ(width(subrange.glyphBuffer.advanceAt(0)), 30);
    EXPECT_EQ(width(subrange.glyphBuffer.advanceAt(1)), 30);
    EXPECT_EQ(x(subrange.glyphBuffer.originAt(1)), 5);
    EXPECT_EQ(y(subrange.glyphBuffer.originAt(1)), 6);
}

TEST(FontCascadeTest, ShapedTextDoesNotSplitCombiningSequences)
{
    auto fontCascade = createFontCascadeWithFamily("Times"_s);
    static constexpr std::array<char16_t, 4> characters { 'a', 'q', 0x0301, 'b' };
    String text { std::span<const char16_t> { characters } };
    auto shapedText = fontCascade.layoutText(TextRun { text }, 0, text.length());

    for (float x = 0; x < shapedText.totalWidth(); x += 0.5) {
        EXPECT_NE(shapedText.offsetForPosition(text, x, false), 2u);
        EXPECT_NE(shapedText.offsetForPosition(text, x, true), 2u);
    }
}

TEST(FontCascadeTest, ShapedTextVerticalGlyphBounds)
{
    auto fontCascade = createFontCascadeWithFamily("Times"_s);
    auto bounds = [&](ASCIILiteral text) {
        return fontCascade.layoutText(TextRun { String { text } }, 0, text.length()).verticalGlyphBounds();
    };

    EXPECT_LT(bounds("l"_s).first, bounds("x"_s).first);
    EXPECT_GT(bounds("g"_s).second, bounds("x"_s).second);
    EXPECT_EQ(bounds("xlg"_s).first, bounds("l"_s).first);
    EXPECT_EQ(bounds("xlg"_s).second, bounds("g"_s).second);
}

TEST(FontCascadeTest, CachedWidthsDependOnRunSpacing)
{
    FontCascadeDescription description;
    description.setOneFamily("Times"_s);
    description.setUsedSize(20);
    description.setTextAutospace(TextAutospace { TextAutospace::Type::Normal });
    FontCascade fontCascade(WTF::move(description));
    fontCascade.update();

    String text = "a b"_s;
    auto plainWidth = fontCascade.width(TextRun { text });
    TextRun::Spacing afterIdeograph { .textSpacingState = { TextSpacing::CharacterClass::Ideograph } };
    TextRun::Spacing expanded { .expansion = 10 };
    // The cache only samples some of the widths.
    for (unsigned i = 0; i < 100; ++i) {
        EXPECT_GT(fontCascade.width(TextRun { text, { .spacing = afterIdeograph } }), plainWidth + 1);
        EXPECT_NEAR(fontCascade.width(TextRun { text, { .spacing = expanded } }), plainWidth + 10, 0.001);
        EXPECT_NEAR(fontCascade.width(TextRun { text }), plainWidth, 0.001);
    }
}

TEST(FontCascadeTest, RunsCanIgnoreLetterSpacingAndWordSpacing)
{
    auto fontCascade = createFontCascadeWithFamily("Times"_s);
    fontCascade.setLetterSpacing(5);
    fontCascade.setWordSpacing(20);

    auto test = [&](const String& text, TextDirection direction) {
        auto width = [&](TextRun::Spacing spacing) {
            return fontCascade.layoutText(TextRun { text, { .direction = direction, .spacing = spacing } }, 0, text.length()).width;
        };
        auto widthWithoutSpacing = width({ .ignoresLetterSpacing = true, .ignoresWordSpacing = true });
        auto widthWithLetterSpacing = width({ .ignoresWordSpacing = true });
        EXPECT_GT(widthWithLetterSpacing, widthWithoutSpacing + 5);
        EXPECT_NEAR(width({ .ignoresLetterSpacing = true }), widthWithoutSpacing + 20, 0.01);
        EXPECT_NEAR(width({ }), widthWithLetterSpacing + 20, 0.01);
    };

    auto latin = "quick fox"_str;
    test(latin, TextDirection::LTR);

    static constexpr std::array<char16_t, 7> arabicCharacters { 0x0633, 0x0644, 0x0645, ' ', 0x0639, 0x0644, 0x0645 };
    String arabic { std::span<const char16_t> { arabicCharacters } };
    ASSERT_EQ(fontCascade.codePathForShaping(TextRun { arabic }), CodePath::Complex);
    test(arabic, TextDirection::RTL);
}

TEST(FontCascadeTest, AnalyzedTextHasTheSameWidth)
{
    auto testFont = [](ASCIILiteral family) {
        FontCascadeDescription description;
        description.setOneFamily(AtomString { family });
        description.setUsedSize(20);
        FontCascade fontCascade(WTF::move(description));
        fontCascade.update();

        auto analysis = fontCascade.analyze("AV fox jumps"_s);
#if PLATFORM(COCOA)
        EXPECT_FALSE(analysis.mayUseFallbackFonts());
#endif
        for (auto text : { "AV"_s, "fox"_s, "fox jumps"_s, "AV fox jumps"_s }) {
            auto width = fontCascade.width(TextRun { StringView { text } });
            EXPECT_NEAR(fontCascade.width(text, { }, { }), width, 0.001);
            EXPECT_NEAR(fontCascade.width(text, { }, analysis), width, 0.001);
        }
        EXPECT_NEAR(fontCascade.widthOfSpaceString(analysis), fontCascade.widthOfSpaceString(), 0.001);
    };
    testFont("Helvetica"_s);
    testFont("Courier"_s);
}

TEST(FontCascadeTest, AnalyzeText)
{
    auto createFontCascade = [](WebCore::Style::FontVariantCaps caps = WebCore::Style::FontVariantCaps::Normal) {
        FontCascadeDescription description;
        description.setOneFamily("Times"_s);
        description.setUsedSize(16);
        description.setVariantCaps(caps);
        FontCascade fontCascade(WTF::move(description));
        fontCascade.update();
        return fontCascade;
    };

    auto fontCascade = createFontCascade();
    EXPECT_FALSE(fontCascade.analyze("the quick brown fox"_s).mayUseFallbackFonts());
    EXPECT_TRUE(fontCascade.widthsDependOnlyOnTextAndFonts(fontCascade.analyze("fox"_s)));
    std::array<char16_t, 1> ideograph { 0x4E00 };
    EXPECT_TRUE(fontCascade.analyze(std::span<const char16_t> { ideograph }).mayUseFallbackFonts());

    auto expectSameWidth = [](const FontCascade& fontCascade) {
        auto text = "the fox"_s;
        EXPECT_NEAR(fontCascade.width(text, { }, fontCascade.analyze(text)), fontCascade.width(TextRun { StringView { text } }), 0.001);
    };
    fontCascade.setLetterSpacing(1);
    expectSameWidth(fontCascade);
    EXPECT_FALSE(fontCascade.widthsDependOnlyOnTextAndFonts(fontCascade.analyze("fox"_s)));
    fontCascade.setLetterSpacing(0);
    fontCascade.setWordSpacing(1);
    expectSameWidth(fontCascade);
    EXPECT_FALSE(fontCascade.widthsDependOnlyOnTextAndFonts(fontCascade.analyze("fox"_s)));
    expectSameWidth(createFontCascade(WebCore::Style::FontVariantCaps::Small));
}

TEST(FontCascadeTest, AnalyzeTextExcludingFontSpecificChecks)
{
    auto unknown = TextAnalysis { };
    EXPECT_TRUE(unknown.mayHaveMultiCodePointClusters());
    EXPECT_TRUE(unknown.mayHaveGlyphOverflow());
    EXPECT_TRUE(unknown.mayJoinAcrossBoxes());
    EXPECT_TRUE(unknown.mayHavePositionDependentWidth());
    EXPECT_TRUE(unknown.mayUseFallbackFonts());

    auto simple = FontCascade::analyzeExcludingFontSpecificChecks("fox"_s);
    EXPECT_FALSE(simple.mayHaveMultiCodePointClusters());
    EXPECT_FALSE(simple.mayHaveGlyphOverflow());
    EXPECT_FALSE(simple.mayJoinAcrossBoxes());
    EXPECT_FALSE(simple.mayHavePositionDependentWidth());
    EXPECT_TRUE(simple.mayUseFallbackFonts());

    EXPECT_TRUE(FontCascade::analyzeExcludingFontSpecificChecks("the\tfox"_s).mayHavePositionDependentWidth());

    std::array<char16_t, 2> combiningMark { 'e', 0x0301 };
    EXPECT_TRUE(FontCascade::analyzeExcludingFontSpecificChecks(std::span<const char16_t> { combiningMark }).mayHaveMultiCodePointClusters());
    std::array<char16_t, 2> arabic { 0x0628, 0x0628 };
    EXPECT_TRUE(FontCascade::analyzeExcludingFontSpecificChecks(std::span<const char16_t> { arabic }).mayJoinAcrossBoxes());
}

#if PLATFORM(COCOA)
// Synthetic bold smears ink at paint time and must not change how wide text measures. The simplified
// measuring fast path reads Font::widthForGlyph() directly, while the general simple path goes through
// SimpleTextBuilder, so the two only agree as long as neither folds the synthetic bold offset into advances.
// FontCascade::analyze() relies on that to let synthetically bolded text take the fast path at all; if the
// offset is ever added back to advances, that guard has to come back and this is what should fail first.
// rdar://187588326
TEST(FontCascadeTest, SyntheticBoldMeasuresTheSameOnBothSimpleTextPaths)
{
    constexpr float fontSize = 16;

    FontCascadeDescription description;
    description.setOneFamily("Times"_s);
    description.setUsedSize(fontSize);
    FontCascade unboldedFontCascade(WTF::move(description));
    unboldedFontCascade.update();

    // The same font, flagged the way the font cache flags a bold weight in a family that has no bold face.
    FontPlatformData syntheticBoldPlatformData(RetainPtr { unboldedFontCascade.primaryFont().platformData().ctFont() }, fontSize, true);
    FontCascade fontCascade(syntheticBoldPlatformData);

    // Otherwise the run would not be emboldened at all and the expectations below would hold trivially.
    EXPECT_GT(fontCascade.primaryFont().syntheticBoldOffset(), 0);

    String text = "the quick brown fox"_str;
    TextRun run { text };
    ASSERT_NE(fontCascade.codePathForShaping(run), CodePath::Complex);
    ASSERT_FALSE(fontCascade.analyze(text).mayUseFallbackFonts());

    // Both measuring functions memoize into the same cache, so it has to be cleared between them.
    fontCascade.fonts()->glyphGeometryCache().clear();
    auto simplifiedWidth = fontCascade.width(text, { }, fontCascade.analyze(text));
    fontCascade.fonts()->glyphGeometryCache().clear();
    auto generalWidth = fontCascade.width(run);
    EXPECT_NEAR(simplifiedWidth, generalWidth, 0.0001);

    // Both paths must also land on the width of the very same glyphs measured without synthetic bold.
    unboldedFontCascade.fonts()->glyphGeometryCache().clear();
    EXPECT_NEAR(simplifiedWidth, unboldedFontCascade.width(run), 0.0001);
}
#endif
}
