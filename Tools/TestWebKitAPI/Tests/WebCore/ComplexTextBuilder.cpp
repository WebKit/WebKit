/*
 * Copyright (C) 2016-2026 Apple Inc. All rights reserved.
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

#include <JavaScriptCore/InitializeThreading.h>
#include <WebCore/ComplexTextBuilder.h>
#include <WebCore/Font.h>
#include <WebCore/FontCascadeInlines.h>
#include <WebCore/FontSelector.h>
#include <WebCore/TextRun.h>
#include <WebCore/TextSpacing.h>
#include <wtf/MainThread.h>
#include <wtf/RunLoop.h>

namespace TestWebKitAPI {

using namespace WebCore;

static ShapedGlyphRun makeGlyphRun(const Font& font, const Vector<FloatSize>& advances, const Vector<FloatPoint>& origins, const Vector<Glyph>& glyphs, const Vector<unsigned>& stringIndices, FloatSize initialAdvance, TextDirection direction)
{
    ShapedGlyphRun run;
    run.font = &font;
    run.glyphs = glyphs.span();
    run.advances = advances.span();
    run.origins = origins.span();
    run.stringIndices = stringIndices.span();
    run.initialAdvance = initialAdvance;
    run.isLTR = direction == TextDirection::LTR;
    return run;
}

class ComplexTextBuilderTest : public testing::Test {
public:
    virtual void SetUp()
    {
        JSC::initialize();
        WTF::initializeMainThread();
    }
};

TEST_F(ComplexTextBuilderTest, InitialAdvanceWithLeftRunInRTL)
{
    FontCascadeDescription description;
    description.setOneFamily("Times"_s);
    description.setUsedSize(80);
    FontCascade font(WTF::move(description));
    font.update();
    auto spaceWidth = font.primaryFont().spaceWidth();

    Vector<FloatSize> advances = { FloatSize(), FloatSize(21.640625, 0.0), FloatSize(42.3046875, 0.0), FloatSize(55.8984375, 0.0), FloatSize(22.34375, 0.0) };
    Vector<FloatPoint> origins = { FloatPoint(-15.15625, -18.046875), FloatPoint(), FloatPoint(), FloatPoint(), FloatPoint() };

    FloatSize initialAdvance = FloatSize(-15.15625, -18.046875);

    std::array<char16_t, 6> characters { 0x644, 0x637, 0x641, 0x627, 0x64b, 0x20 };
    TextRun textRun { StringView(characters), { .direction = TextDirection::RTL } };
    auto run1 = makeGlyphRun(font.primaryFont(), { FloatSize(21.875, 0) }, { FloatPoint() }, { 5 }, { 5 }, FloatSize(), TextDirection::RTL);
    auto run2 = makeGlyphRun(font.primaryFont(), advances, origins, { 193, 377, 447, 431, 458 }, { 4, 3, 2, 1, 0 }, initialAdvance, TextDirection::RTL);
    Vector<ShapedGlyphRun> runs;
    runs.append(WTF::move(run1));
    runs.append(WTF::move(run2));
    auto shapedText = ComplexTextBuilder::buildFromGlyphRuns(font, textRun, runs.span());

    float totalWidth = 0;
    for (size_t i = 1; i < advances.size(); ++i)
        totalWidth += advances[i].width();
    EXPECT_NEAR(shapedText.width, spaceWidth + totalWidth, 0.0001);
    auto& glyphBuffer = shapedText.glyphBuffer;
    EXPECT_NEAR(shapedText.widthOfCharactersBefore(0), 0, 0.0001);
    EXPECT_NEAR(shapedText.widthOfCharactersBefore(1), advances[4].width(), 0.0001);
    EXPECT_NEAR(shapedText.widthOfCharactersBefore(6), spaceWidth + totalWidth, 0.0001);
    EXPECT_NEAR(width(glyphBuffer.initialAdvance()), 0, 0.0001);
    EXPECT_NEAR(height(glyphBuffer.initialAdvance()), 0, 0.0001);
    EXPECT_EQ(glyphBuffer.size(), 6U);
    EXPECT_NEAR(width(glyphBuffer.advanceAt(5)), width(advances[4]), 0.0001);
    EXPECT_NEAR(width(glyphBuffer.advanceAt(4)), width(advances[3]), 0.0001);
    EXPECT_NEAR(width(glyphBuffer.advanceAt(3)), width(advances[2]), 0.0001);
    EXPECT_NEAR(width(glyphBuffer.advanceAt(2)), width(advances[1]), 0.0001);
    EXPECT_NEAR(width(glyphBuffer.advanceAt(1)), -width(initialAdvance), 0.0001);
    EXPECT_NEAR(width(glyphBuffer.advanceAt(0)), spaceWidth + width(initialAdvance), 0.0001);
}

TEST_F(ComplexTextBuilderTest, InitialAdvanceInRTL)
{
    FontCascadeDescription description;
    description.setOneFamily("Times"_s);
    description.setUsedSize(80);
    FontCascade font(WTF::move(description));
    font.update();

    Vector<FloatSize> advances = { FloatSize(), FloatSize(21.640625, 0.0), FloatSize(42.3046875, 0.0), FloatSize(55.8984375, 0.0), FloatSize(22.34375, 0.0) };
    Vector<FloatPoint> origins = { FloatPoint(-15.15625, -18.046875), FloatPoint(), FloatPoint(), FloatPoint(), FloatPoint() };

    FloatSize initialAdvance = FloatSize(-15.15625, -18.046875);

    std::array<char16_t, 5> characters { 0x644, 0x637, 0x641, 0x627, 0x64b };
    TextRun textRun { StringView(characters), { .direction = TextDirection::RTL } };
    auto run = makeGlyphRun(font.primaryFont(), advances, origins, { 193, 377, 447, 431, 458 }, { 4, 3, 2, 1, 0 }, initialAdvance, TextDirection::RTL);
    Vector<ShapedGlyphRun> runs;
    runs.append(WTF::move(run));
    auto shapedText = ComplexTextBuilder::buildFromGlyphRuns(font, textRun, runs.span());

    float totalWidth = 0;
    for (size_t i = 1; i < advances.size(); ++i)
        totalWidth += advances[i].width();
    EXPECT_NEAR(shapedText.width, totalWidth, 0.0001);
    auto& glyphBuffer = shapedText.glyphBuffer;
    EXPECT_NEAR(shapedText.widthOfCharactersBefore(0), 0, 0.0001);
    EXPECT_NEAR(shapedText.widthOfCharactersBefore(1), advances[4].width(), 0.0001);
    EXPECT_NEAR(shapedText.widthOfCharactersBefore(5), totalWidth, 0.0001);
    EXPECT_NEAR(width(glyphBuffer.initialAdvance()), initialAdvance.width(), 0.0001);
    EXPECT_NEAR(height(glyphBuffer.initialAdvance()), initialAdvance.height(), 0.0001);
    EXPECT_EQ(glyphBuffer.size(), 5U);
    EXPECT_NEAR(width(glyphBuffer.advanceAt(4)), advances[4].width(), 0.0001);
    EXPECT_NEAR(width(glyphBuffer.advanceAt(3)), advances[3].width(), 0.0001);
    EXPECT_NEAR(width(glyphBuffer.advanceAt(2)), advances[2].width(), 0.0001);
    EXPECT_NEAR(width(glyphBuffer.advanceAt(1)), advances[1].width(), 0.0001);
    EXPECT_NEAR(width(glyphBuffer.advanceAt(0)), -initialAdvance.width(), 0.0001);
    EXPECT_NEAR(height(glyphBuffer.advanceAt(0)), -initialAdvance.height(), 0.0001);
}

TEST_F(ComplexTextBuilderTest, InitialAdvanceWithLeftRunInLTR)
{
    FontCascadeDescription description;
    description.setOneFamily("LucidaGrande"_s);
    description.setUsedSize(80);
    FontCascade font(WTF::move(description));
    font.update();
    auto spaceWidth = font.primaryFont().spaceWidth();

    Vector<FloatSize> advances = { FloatSize(76.347656, 0.000000), FloatSize(0.000000, 0.000000) };
    Vector<FloatPoint> origins = { FloatPoint(), FloatPoint(-23.281250, 8.398438) };

    FloatSize initialAdvance = FloatSize(28.144531, 0);

    std::array<char16_t, 3> characters { 0x20, 0x61, 0x20e3 };
    TextRun textRun { StringView(characters) };
    auto run1 = makeGlyphRun(font.primaryFont(), { FloatSize(spaceWidth, 0) }, { FloatPoint() }, { 5 }, { 0 }, FloatSize(), TextDirection::LTR);
    auto run2 = makeGlyphRun(font.primaryFont(), advances, origins, { 68, 1471 }, { 1, 2 }, initialAdvance, TextDirection::LTR);
    Vector<ShapedGlyphRun> runs;
    runs.append(WTF::move(run1));
    runs.append(WTF::move(run2));
    auto shapedText = ComplexTextBuilder::buildFromGlyphRuns(font, textRun, runs.span());

    EXPECT_NEAR(shapedText.width, spaceWidth + 76.347656 + initialAdvance.width(), 0.0001);
    auto& glyphBuffer = shapedText.glyphBuffer;
    EXPECT_NEAR(shapedText.widthOfCharactersBefore(0), 0, 0.0001);
    EXPECT_NEAR(shapedText.widthOfCharactersBefore(1), spaceWidth, 0.0001);
    EXPECT_NEAR(shapedText.widthOfCharactersBefore(2), spaceWidth + advances[0].width() + initialAdvance.width(), 0.0001);
    EXPECT_NEAR(shapedText.widthOfCharactersBefore(3), spaceWidth + 76.347656 + initialAdvance.width(), 0.0001);
    EXPECT_NEAR(width(glyphBuffer.initialAdvance()), 0, 0.0001);
    EXPECT_NEAR(height(glyphBuffer.initialAdvance()), 0, 0.0001);
    EXPECT_EQ(glyphBuffer.size(), 3U);
    EXPECT_NEAR(width(glyphBuffer.advanceAt(0)), spaceWidth + initialAdvance.width(), 0.0001);
    EXPECT_NEAR(width(glyphBuffer.advanceAt(1)), 53.066406, 0.0001);
    EXPECT_NEAR(width(glyphBuffer.advanceAt(2)), 23.281250, 0.0001);
}

TEST_F(ComplexTextBuilderTest, InitialAdvanceInLTR)
{
    FontCascadeDescription description;
    description.setOneFamily("LucidaGrande"_s);
    description.setUsedSize(80);
    FontCascade font(WTF::move(description));
    font.update();

    Vector<FloatSize> advances = { FloatSize(76.347656, 0.000000), FloatSize(0.000000, 0.000000) };
    Vector<FloatPoint> origins = { FloatPoint(), FloatPoint(-23.281250, 8.398438) };

    FloatSize initialAdvance = FloatSize(28.144531, 0);

    std::array<char16_t, 2> characters { 0x61, 0x20e3 };
    TextRun textRun { StringView(characters) };
    auto run = makeGlyphRun(font.primaryFont(), advances, origins, { 68, 1471 }, { 0, 1 }, initialAdvance, TextDirection::LTR);
    Vector<ShapedGlyphRun> runs;
    runs.append(WTF::move(run));
    auto shapedText = ComplexTextBuilder::buildFromGlyphRuns(font, textRun, runs.span());

    EXPECT_NEAR(shapedText.width, 76.347656 + initialAdvance.width(), 0.0001);
    auto& glyphBuffer = shapedText.glyphBuffer;
    EXPECT_NEAR(shapedText.widthOfCharactersBefore(0), 0, 0.0001);
    EXPECT_NEAR(shapedText.widthOfCharactersBefore(1), advances[0].width() + initialAdvance.width(), 0.0001);
    EXPECT_NEAR(shapedText.widthOfCharactersBefore(2), 76.347656 + initialAdvance.width(), 0.0001);
    EXPECT_NEAR(width(glyphBuffer.initialAdvance()), initialAdvance.width(), 0.0001);
    EXPECT_NEAR(height(glyphBuffer.initialAdvance()), initialAdvance.height(), 0.0001);
    EXPECT_EQ(glyphBuffer.size(), 2U);
    EXPECT_NEAR(width(glyphBuffer.advanceAt(0)), 53.066406, 0.0001);
    EXPECT_NEAR(width(glyphBuffer.advanceAt(1)), 23.281250, 0.0001);
}

TEST_F(ComplexTextBuilderTest, InitialAdvanceInRTLNoOrigins)
{
    FontCascadeDescription description;
    description.setOneFamily("Times"_s);
    description.setUsedSize(48);
    FontCascade font(WTF::move(description));
    font.update();

    FloatSize initialAdvance = FloatSize(4.33996383363472, -12.368896925859);

    std::array<char16_t, 4> characters { 0x633, 0x20, 0x627, 0x650 };
    TextRun textRun { StringView(characters), { .direction = TextDirection::RTL } };
    auto run1 = makeGlyphRun(font.primaryFont(), { FloatSize(-4.33996383363472, 12.368896925859), FloatSize(14.0397830018083, 0) }, { }, { 884, 240 }, { 3, 2 }, initialAdvance, TextDirection::RTL);
    auto run2 = makeGlyphRun(font.primaryFont(), { FloatSize(12.0, 0) }, { }, { 3 }, { 1 }, FloatSize(), TextDirection::RTL);
    auto run3 = makeGlyphRun(font.primaryFont(), { FloatSize(43.8119349005425, 0) }, { }, { 276 }, { 0 }, FloatSize(), TextDirection::RTL);
    Vector<ShapedGlyphRun> runs;
    runs.append(WTF::move(run1));
    runs.append(WTF::move(run2));
    runs.append(WTF::move(run3));
    auto shapedText = ComplexTextBuilder::buildFromGlyphRuns(font, textRun, runs.span());

    float totalWidth = 14.0397830018083 + 12.0 + 43.8119349005425;
    EXPECT_NEAR(shapedText.width, totalWidth, 0.0001);
    auto& glyphBuffer = shapedText.glyphBuffer;
    EXPECT_NEAR(shapedText.widthOfCharactersBefore(0), 0, 0.0001);
    EXPECT_NEAR(shapedText.widthOfCharactersBefore(1), 43.8119349005425, 0.0001);
    EXPECT_NEAR(shapedText.widthOfCharactersBefore(2), 43.8119349005425 + 12.0, 0.0001);
    EXPECT_NEAR(shapedText.widthOfCharactersBefore(3), totalWidth, 0.0001);
    EXPECT_NEAR(shapedText.widthOfCharactersBefore(4), totalWidth, 0.0001);
    EXPECT_NEAR(width(glyphBuffer.initialAdvance()), initialAdvance.width(), 0.0001);
    EXPECT_NEAR(height(glyphBuffer.initialAdvance()), initialAdvance.height(), 0.0001);
    EXPECT_EQ(glyphBuffer.size(), 4U);
    EXPECT_NEAR(width(glyphBuffer.advanceAt(3)), 43.8119349005425, 0.0001);
    EXPECT_NEAR(width(glyphBuffer.advanceAt(2)), 12.0, 0.0001);
    EXPECT_NEAR(width(glyphBuffer.advanceAt(1)), 14.0397830018083, 0.0001);
    EXPECT_NEAR(width(glyphBuffer.advanceAt(0)), -4.33996383363472, 0.0001);
    EXPECT_NEAR(height(glyphBuffer.advanceAt(0)), 12.368896925859, 0.0001);
}

// Core Text fits a wide combining mark by widening its base's advance and giving the mark a negative origin, so
// substituting the font's space width for a space base moves the pen the following mark is positioned against. In
// an LTR run that mark has to be compensated by the same amount, or it slides left onto the preceding glyph.
TEST_F(ComplexTextBuilderTest, SubstitutedSpaceAdvanceCompensatesFollowingMarkInLTR)
{
    FontCascadeDescription description;
    description.setOneFamily("Times"_s);
    description.setUsedSize(80);
    FontCascade font(WTF::move(description));
    font.update();
    auto spaceWidth = font.primaryFont().spaceWidth();

    // 'a', then a [space, combining mark] cluster whose whole 100pt advance Core Text put on the space.
    Vector<FloatSize> advances = { FloatSize(40, 0), FloatSize(100, 0), FloatSize() };
    Vector<FloatPoint> origins = { FloatPoint(), FloatPoint(), FloatPoint(-100, 20) };

    std::array<char16_t, 3> characters { 'a', 0x20, 0x336 };
    TextRun textRun { StringView(characters) };
    auto run = makeGlyphRun(font.primaryFont(), advances, origins, { 68, 3, 500 }, { 0, 1, 2 }, FloatSize(), TextDirection::LTR);
    Vector<ShapedGlyphRun> runs;
    runs.append(WTF::move(run));
    auto shapedText = ComplexTextBuilder::buildFromGlyphRuns(font, textRun, runs.span());

    // Only the space's layout advance is substituted; the mark stays zero width.
    EXPECT_NEAR(shapedText.width, advances[0].width() + spaceWidth, 0.0001);
    auto& glyphBuffer = shapedText.glyphBuffer;
    EXPECT_EQ(glyphBuffer.size(), 3U);
    EXPECT_NEAR(width(glyphBuffer.initialAdvance()), 0, 0.0001);
    EXPECT_NEAR(width(glyphBuffer.advanceAt(0)), advances[0].width(), 0.0001);
    // The mark's origin gains (100 - spaceWidth), so it is still painted at the space's left edge where Core Text
    // put it, rather than (100 - spaceWidth) further left, on top of the 'a'.
    EXPECT_NEAR(width(glyphBuffer.advanceAt(1)), 0, 0.0001);
    EXPECT_NEAR(width(glyphBuffer.advanceAt(2)), spaceWidth, 0.0001);
    EXPECT_NEAR(height(glyphBuffer.advanceAt(0)), 0, 0.0001);
    EXPECT_NEAR(height(glyphBuffer.advanceAt(1)), origins[2].y(), 0.0001);
    EXPECT_NEAR(height(glyphBuffer.advanceAt(2)), -origins[2].y(), 0.0001);
}

// The other half of the same claim: Core Text emits glyphs in visual order, so in an RTL run a cluster's marks
// precede their base and the glyph before a mark is the neighboring cluster's, not its own base. Compensating
// there would shift a mark by an amount owed to a space it is not attached to.
TEST_F(ComplexTextBuilderTest, SubstitutedSpaceAdvanceDoesNotCompensateInRTL)
{
    FontCascadeDescription description;
    description.setOneFamily("Times"_s);
    description.setUsedSize(80);
    FontCascade font(WTF::move(description));
    font.update();
    auto spaceWidth = font.primaryFont().spaceWidth();

    // [alef, mark] then [space, mark], in visual order: the space's mark, the space, the alef's mark, the alef.
    // Core Text widened the space to 100pt to hold its mark, so a compensation here would be (100 - spaceWidth).
    Vector<FloatSize> advances = { FloatSize(), FloatSize(100, 0), FloatSize(), FloatSize(60, 0) };
    Vector<FloatPoint> origins = { FloatPoint(-100, 30), FloatPoint(), FloatPoint(-60, 20), FloatPoint() };

    // As in the other RTL tests, a leading zero-advance glyph's origin is also reported as the initial advance.
    FloatSize initialAdvance = FloatSize(-100, 30);

    std::array<char16_t, 4> characters { 0x627, 0x336, 0x20, 0x336 };
    TextRun textRun { StringView(characters), { .direction = TextDirection::RTL } };
    auto run = makeGlyphRun(font.primaryFont(), advances, origins, { 500, 3, 500, 227 }, { 3, 2, 1, 0 }, initialAdvance, TextDirection::RTL);
    Vector<ShapedGlyphRun> runs;
    runs.append(WTF::move(run));
    auto shapedText = ComplexTextBuilder::buildFromGlyphRuns(font, textRun, runs.span());

    EXPECT_NEAR(shapedText.width, spaceWidth + advances[3].width(), 0.0001);
    auto& glyphBuffer = shapedText.glyphBuffer;
    EXPECT_EQ(glyphBuffer.size(), 4U);
    EXPECT_NEAR(width(glyphBuffer.initialAdvance()), initialAdvance.width(), 0.0001);
    EXPECT_NEAR(height(glyphBuffer.initialAdvance()), initialAdvance.height(), 0.0001);
    EXPECT_NEAR(width(glyphBuffer.advanceAt(3)), advances[3].width(), 0.0001);
    // The alef's mark keeps the offset Core Text gave it. Compensating it would make this -origins[2].x() - (100 -
    // spaceWidth) and slide the mark off the alef.
    EXPECT_NEAR(width(glyphBuffer.advanceAt(2)), -origins[2].x(), 0.0001);
    EXPECT_NEAR(width(glyphBuffer.advanceAt(1)), spaceWidth + origins[2].x(), 0.0001);
    // The space's own mark precedes the space, so the substitution never moved the pen it is positioned against.
    EXPECT_NEAR(width(glyphBuffer.advanceAt(0)), -origins[0].x(), 0.0001);
    EXPECT_NEAR(height(glyphBuffer.advanceAt(3)), 0, 0.0001);
    EXPECT_NEAR(height(glyphBuffer.advanceAt(2)), -origins[2].y(), 0.0001);
    EXPECT_NEAR(height(glyphBuffer.advanceAt(1)), origins[2].y(), 0.0001);
    EXPECT_NEAR(height(glyphBuffer.advanceAt(0)), -origins[0].y(), 0.0001);
}

// Every adjustment buildFromGlyphRuns() makes to a cluster base's advance moves the pen the cluster's marks
// are positioned against, so each of them owes the same compensation the space-width substitution above does. The
// tests below run one adjustment at a time through this geometry: an 'a', then a [base, wide mark] cluster whose
// whole 100pt advance Core Text put on the base, with the mark pulled back over the base by a -100pt origin. That
// makes the expectations uniform — the base's paint advance is zero and the mark carries the base's whole layout
// advance exactly when the mark ends up where Core Text asked for it, and both are off by the adjustment when it
// goes uncompensated.
static constexpr float leadingGlyphAdvance = 40;
static constexpr float clusterAdvance = 100;
static constexpr float fontSize = 80;

static ShapedGlyphRun makeMarkOnBaseRun(const Font& font)
{
    Vector<FloatSize> advances = { FloatSize(leadingGlyphAdvance, 0), FloatSize(clusterAdvance, 0), FloatSize() };
    Vector<FloatPoint> origins = { FloatPoint(), FloatPoint(), FloatPoint(-clusterAdvance, 20) };
    return makeGlyphRun(font, advances, origins, { 68, 3, 500 }, { 0, 1, 2 }, FloatSize(), TextDirection::LTR);
}

// Letter-spacing is applied between typographic character units, so it must not be inserted between a base and
// its combining mark.
TEST_F(ComplexTextBuilderTest, LetterSpacingDoesNotSlideAFollowingMark)
{
    constexpr float letterSpacing = 10;

    FontCascadeDescription description;
    description.setOneFamily("Times"_s);
    description.setUsedSize(fontSize);
    FontCascade font(WTF::move(description));
    font.setLetterSpacing(letterSpacing);
    font.update();

    // An ordinary letter base, so the space-width substitution is not in play and letter-spacing is the only
    // adjustment made to the base's advance.
    std::array<char16_t, 3> characters { 'a', 'b', 0x336 };
    TextRun textRun { StringView(characters) };
    Vector<ShapedGlyphRun> runs;
    runs.append(makeMarkOnBaseRun(font.primaryFont()));
    auto shapedText = ComplexTextBuilder::buildFromGlyphRuns(font, textRun, runs.span());

    // Letter-spacing follows each of the two pen-advancing glyphs, and not the zero-width mark.
    EXPECT_NEAR(shapedText.width, leadingGlyphAdvance + clusterAdvance + 2 * letterSpacing, 0.0001);
    auto& glyphBuffer = shapedText.glyphBuffer;
    EXPECT_EQ(glyphBuffer.size(), 3U);
    EXPECT_NEAR(width(glyphBuffer.advanceAt(0)), leadingGlyphAdvance + letterSpacing, 0.0001);
    // Uncompensated, these would be letterSpacing and clusterAdvance, painting the mark out of its cluster.
    EXPECT_NEAR(width(glyphBuffer.advanceAt(1)), 0, 0.0001);
    EXPECT_NEAR(width(glyphBuffer.advanceAt(2)), clusterAdvance + letterSpacing, 0.0001);
}

// Word-spacing belongs after the space's cluster rather than between the space and its mark. This is also the one
// adjustment that stacks with the space-width substitution.
TEST_F(ComplexTextBuilderTest, WordSpacingDoesNotSlideAFollowingMark)
{
    constexpr float wordSpacing = 12;

    FontCascadeDescription description;
    description.setOneFamily("Times"_s);
    description.setUsedSize(fontSize);
    FontCascade font(WTF::move(description));
    font.setWordSpacing(wordSpacing);
    font.update();
    auto spaceWidth = font.primaryFont().spaceWidth();

    std::array<char16_t, 3> characters { 'a', 0x20, 0x336 };
    TextRun textRun { StringView(characters) };
    Vector<ShapedGlyphRun> runs;
    runs.append(makeMarkOnBaseRun(font.primaryFont()));
    auto shapedText = ComplexTextBuilder::buildFromGlyphRuns(font, textRun, runs.span());

    EXPECT_NEAR(shapedText.width, leadingGlyphAdvance + spaceWidth + wordSpacing, 0.0001);
    auto& glyphBuffer = shapedText.glyphBuffer;
    EXPECT_EQ(glyphBuffer.size(), 3U);
    EXPECT_NEAR(width(glyphBuffer.advanceAt(0)), leadingGlyphAdvance, 0.0001);
    EXPECT_NEAR(width(glyphBuffer.advanceAt(1)), 0, 0.0001);
    EXPECT_NEAR(width(glyphBuffer.advanceAt(2)), spaceWidth + wordSpacing, 0.0001);
}

// Justification expansion is distributed at expansion opportunities — here, after the space — and a cluster's mark
// is not one of them.
TEST_F(ComplexTextBuilderTest, ExpansionDoesNotSlideAFollowingMark)
{
    constexpr float expansion = 20;

    FontCascadeDescription description;
    description.setOneFamily("Times"_s);
    description.setUsedSize(fontSize);
    FontCascade font(WTF::move(description));
    font.update();
    auto spaceWidth = font.primaryFont().spaceWidth();

    std::array<char16_t, 3> characters { 'a', 0x20, 0x336 };
    TextRun textRun { StringView(characters), { .spacing = { .expansion = expansion } } };
    Vector<ShapedGlyphRun> runs;
    runs.append(makeMarkOnBaseRun(font.primaryFont()));
    auto shapedText = ComplexTextBuilder::buildFromGlyphRuns(font, textRun, runs.span());

    // The space is the run's only expansion opportunity, so it takes the whole expansion.
    EXPECT_NEAR(shapedText.width, leadingGlyphAdvance + spaceWidth + expansion, 0.0001);
    auto& glyphBuffer = shapedText.glyphBuffer;
    EXPECT_EQ(glyphBuffer.size(), 3U);
    EXPECT_NEAR(width(glyphBuffer.advanceAt(0)), leadingGlyphAdvance, 0.0001);
    EXPECT_NEAR(width(glyphBuffer.advanceAt(1)), 0, 0.0001);
    EXPECT_NEAR(width(glyphBuffer.advanceAt(2)), spaceWidth + expansion, 0.0001);
}

#if ENABLE(TEXT_JUSTIFICATION_AROUND_IDEOGRAPHS)
// An expansion opportunity to a glyph's left widens the advance already emitted for the glyph before it. When that
// earlier glyph is the cluster base, its marks owe the same compensation as for an opportunity on the base's right.
TEST_F(ComplexTextBuilderTest, LeftExpansionDoesNotSlideAFollowingMark)
{
    constexpr float expansion = 20;

    FontCascadeDescription description;
    description.setOneFamily("Times"_s);
    description.setUsedSize(fontSize);
    FontCascade font(WTF::move(description));
    font.update();

    // U+302A IDEOGRAPHIC LEVEL TONE MARK is a zero-advance combining mark that is also an expansion opportunity, so
    // unlike the marks above it takes opportunities of its own: one on its left, which widens the advance already
    // emitted for its base, and one on its right. Neither 'a' nor 'b' is an opportunity, so those two are the run's
    // only ones.
    std::array<char16_t, 3> characters { 'a', 'b', 0x302A };
    TextRun textRun { StringView(characters), { .spacing = { .expansion = expansion } } };
    Vector<ShapedGlyphRun> runs;
    runs.append(makeMarkOnBaseRun(font.primaryFont()));
    auto shapedText = ComplexTextBuilder::buildFromGlyphRuns(font, textRun, runs.span());

    EXPECT_NEAR(shapedText.width, leadingGlyphAdvance + clusterAdvance + expansion, 0.0001);
    auto& glyphBuffer = shapedText.glyphBuffer;
    EXPECT_EQ(glyphBuffer.size(), 3U);
    EXPECT_NEAR(width(glyphBuffer.advanceAt(0)), leadingGlyphAdvance, 0.0001);
    // Uncompensated, the mark would be painted its left opportunity's worth further right than its base.
    EXPECT_NEAR(width(glyphBuffer.advanceAt(1)), 0, 0.0001);
    EXPECT_NEAR(width(glyphBuffer.advanceAt(2)), clusterAdvance + expansion, 0.0001);
}
#endif // ENABLE(TEXT_JUSTIFICATION_AROUND_IDEOGRAPHS)

#if USE(CORE_TEXT)
// Synthetic bold smears ink at paint time and does not reach the advances, so a synthetically bolded run
// measures exactly as the same run at a real bold weight would. Nothing widens the base, and the mark owes
// it no compensation.
TEST_F(ComplexTextBuilderTest, SyntheticBoldDoesNotSlideAFollowingMark)
{
    FontCascadeDescription description;
    description.setOneFamily("Times"_s);
    description.setUsedSize(fontSize);
    FontCascade font(WTF::move(description));
    font.update();

    // The font the cascade resolved, flagged the way the font cache flags a bold weight in a family that has no
    // bold face. buildFromGlyphRuns() takes the synthetic bold offset from the run's font, not the cascade's.
    FontPlatformData syntheticBoldPlatformData(RetainPtr { font.primaryFont().platformData().ctFont() }, fontSize, true);
    auto syntheticBoldFont = Font::create(syntheticBoldPlatformData);
    auto syntheticBoldOffset = syntheticBoldFont->syntheticBoldOffset();
    // Otherwise the run would not be emboldened at all and the expectations below would hold trivially.
    EXPECT_GT(syntheticBoldOffset, 0);

    std::array<char16_t, 3> characters { 'a', 'b', 0x336 };
    TextRun textRun { StringView(characters) };
    Vector<ShapedGlyphRun> runs;
    runs.append(makeMarkOnBaseRun(syntheticBoldFont));
    auto shapedText = ComplexTextBuilder::buildFromGlyphRuns(font, textRun, runs.span());

    EXPECT_NEAR(shapedText.width, leadingGlyphAdvance + clusterAdvance, 0.0001);
    auto& glyphBuffer = shapedText.glyphBuffer;
    EXPECT_EQ(glyphBuffer.size(), 3U);
    EXPECT_NEAR(width(glyphBuffer.advanceAt(0)), leadingGlyphAdvance, 0.0001);
    EXPECT_NEAR(width(glyphBuffer.advanceAt(1)), 0, 0.0001);
    EXPECT_NEAR(width(glyphBuffer.advanceAt(2)), clusterAdvance, 0.0001);
}
#endif

TEST_F(ComplexTextBuilderTest, TabWidthDoesNotSlideAFollowingMark)
{
    FontCascadeDescription description;
    description.setOneFamily("Times"_s);
    description.setUsedSize(fontSize);
    FontCascade font(WTF::move(description));
    font.update();

    std::array<char16_t, 3> characters { 'a', '\t', 0x336 };
    TextRun textRun { StringView(characters) };
    textRun.spacing().tabSize = TabSize(8);
    Vector<ShapedGlyphRun> runs;
    runs.append(makeMarkOnBaseRun(font.primaryFont()));
    auto shapedText = ComplexTextBuilder::buildFromGlyphRuns(font, textRun, runs.span());

    // The tab starts where the leading glyph ended, so that is the position the next tab stop is measured from.
    auto tabWidth = font.tabWidth(font.primaryFont(), *textRun.spacing().tabSize, leadingGlyphAdvance);
    EXPECT_GT(tabWidth, 0);
    // Otherwise the substitution would be a no-op and the test could not tell compensated from uncompensated.
    EXPECT_NE(tabWidth, clusterAdvance);

    EXPECT_NEAR(shapedText.width, leadingGlyphAdvance + tabWidth, 0.0001);
    auto& glyphBuffer = shapedText.glyphBuffer;
    EXPECT_EQ(glyphBuffer.size(), 3U);
    EXPECT_NEAR(width(glyphBuffer.advanceAt(0)), leadingGlyphAdvance, 0.0001);
    // Uncompensated, these would be tabWidth - clusterAdvance and clusterAdvance.
    EXPECT_NEAR(width(glyphBuffer.advanceAt(1)), 0, 0.0001);
    EXPECT_NEAR(width(glyphBuffer.advanceAt(2)), tabWidth, 0.0001);
}

// The RTL counterpart of makeMarkOnBaseRun(): Core Text emits glyphs in visual order, so each cluster's mark precedes
// its base, and the arrays below run second cluster's mark, second cluster's base, first cluster's mark, first
// cluster's base. Two clusters, because a lone cluster's mark is emitted before its base is ever adjusted, so the
// test could not tell a suppressed compensation from an absent one.
static ShapedGlyphRun makeMarkOnBaseRunRTL(const Font& font)
{
    Vector<FloatSize> advances = { FloatSize(), FloatSize(clusterAdvance, 0), FloatSize(), FloatSize(leadingGlyphAdvance, 0) };
    Vector<FloatPoint> origins = { FloatPoint(-clusterAdvance, 30), FloatPoint(), FloatPoint(-leadingGlyphAdvance, 20), FloatPoint() };
    // As in the other RTL tests, a leading zero-advance glyph's origin is also reported as the initial advance.
    FloatSize initialAdvance = FloatSize(-clusterAdvance, 30);
    return makeGlyphRun(font, advances, origins, { 500, 3, 500, 227 }, { 3, 2, 1, 0 }, initialAdvance, TextDirection::RTL);
}

// Each test below applies one adjustment to the second cluster's base and checks that both marks keep the origins
// Core Text gave them.
TEST_F(ComplexTextBuilderTest, LetterSpacingDoesNotSlideAMarkInRTL)
{
    constexpr float letterSpacing = 10;

    FontCascadeDescription description;
    description.setOneFamily("Times"_s);
    description.setUsedSize(fontSize);
    FontCascade font(WTF::move(description));
    font.setLetterSpacing(letterSpacing);
    font.update();

    std::array<char16_t, 4> characters { 0x627, 0x336, 0x628, 0x336 };
    TextRun textRun { StringView(characters), { .direction = TextDirection::RTL } };
    Vector<ShapedGlyphRun> runs;
    runs.append(makeMarkOnBaseRunRTL(font.primaryFont()));
    auto shapedText = ComplexTextBuilder::buildFromGlyphRuns(font, textRun, runs.span());

    // Letter-spacing follows each of the two pen-advancing glyphs, and neither of the zero-width marks.
    EXPECT_NEAR(shapedText.width, leadingGlyphAdvance + clusterAdvance + 2 * letterSpacing, 0.0001);
    auto& glyphBuffer = shapedText.glyphBuffer;
    EXPECT_EQ(glyphBuffer.size(), 4U);
    EXPECT_NEAR(width(glyphBuffer.initialAdvance()), -clusterAdvance, 0.0001);
    EXPECT_NEAR(width(glyphBuffer.advanceAt(3)), leadingGlyphAdvance + letterSpacing, 0.0001);
    // Compensated, this would be leadingGlyphAdvance + letterSpacing, sliding the mark off its base.
    EXPECT_NEAR(width(glyphBuffer.advanceAt(2)), leadingGlyphAdvance, 0.0001);
    EXPECT_NEAR(width(glyphBuffer.advanceAt(1)), clusterAdvance + letterSpacing - leadingGlyphAdvance, 0.0001);
    EXPECT_NEAR(width(glyphBuffer.advanceAt(0)), clusterAdvance, 0.0001);
}

TEST_F(ComplexTextBuilderTest, WordSpacingDoesNotSlideAMarkInRTL)
{
    constexpr float wordSpacing = 12;

    FontCascadeDescription description;
    description.setOneFamily("Times"_s);
    description.setUsedSize(fontSize);
    FontCascade font(WTF::move(description));
    font.setWordSpacing(wordSpacing);
    font.update();
    auto spaceWidth = font.primaryFont().spaceWidth();
    // Otherwise the substitution would be a no-op and the test could not tell compensated from uncompensated.
    EXPECT_NE(spaceWidth + wordSpacing, clusterAdvance);

    std::array<char16_t, 4> characters { 0x627, 0x336, 0x20, 0x336 };
    TextRun textRun { StringView(characters), { .direction = TextDirection::RTL } };
    Vector<ShapedGlyphRun> runs;
    runs.append(makeMarkOnBaseRunRTL(font.primaryFont()));
    auto shapedText = ComplexTextBuilder::buildFromGlyphRuns(font, textRun, runs.span());

    EXPECT_NEAR(shapedText.width, leadingGlyphAdvance + spaceWidth + wordSpacing, 0.0001);
    auto& glyphBuffer = shapedText.glyphBuffer;
    EXPECT_EQ(glyphBuffer.size(), 4U);
    EXPECT_NEAR(width(glyphBuffer.advanceAt(3)), leadingGlyphAdvance, 0.0001);
    EXPECT_NEAR(width(glyphBuffer.advanceAt(2)), leadingGlyphAdvance, 0.0001);
    EXPECT_NEAR(width(glyphBuffer.advanceAt(1)), spaceWidth + wordSpacing - leadingGlyphAdvance, 0.0001);
    // The space's own mark precedes it, so nothing that widened the space moved the pen the mark sits against.
    EXPECT_NEAR(width(glyphBuffer.advanceAt(0)), clusterAdvance, 0.0001);
}

TEST_F(ComplexTextBuilderTest, TabWidthDoesNotSlideAMarkInRTL)
{
    FontCascadeDescription description;
    description.setOneFamily("Times"_s);
    description.setUsedSize(fontSize);
    FontCascade font(WTF::move(description));
    font.update();

    std::array<char16_t, 4> characters { 0x627, 0x336, '\t', 0x336 };
    TextRun textRun { StringView(characters), { .direction = TextDirection::RTL } };
    textRun.spacing().tabSize = TabSize(8);
    Vector<ShapedGlyphRun> runs;
    runs.append(makeMarkOnBaseRunRTL(font.primaryFont()));
    auto shapedText = ComplexTextBuilder::buildFromGlyphRuns(font, textRun, runs.span());

    // The tab is the first glyph with an advance, so the next tab stop is measured from zero.
    auto tabWidth = font.tabWidth(font.primaryFont(), *textRun.spacing().tabSize, 0);
    EXPECT_GT(tabWidth, 0);
    // Otherwise the substitution would be a no-op and the test could not tell compensated from uncompensated.
    EXPECT_NE(tabWidth, clusterAdvance);

    EXPECT_NEAR(shapedText.width, leadingGlyphAdvance + tabWidth, 0.0001);
    auto& glyphBuffer = shapedText.glyphBuffer;
    EXPECT_EQ(glyphBuffer.size(), 4U);
    EXPECT_NEAR(width(glyphBuffer.advanceAt(3)), leadingGlyphAdvance, 0.0001);
    EXPECT_NEAR(width(glyphBuffer.advanceAt(2)), leadingGlyphAdvance, 0.0001);
    EXPECT_NEAR(width(glyphBuffer.advanceAt(1)), tabWidth - leadingGlyphAdvance, 0.0001);
    EXPECT_NEAR(width(glyphBuffer.advanceAt(0)), clusterAdvance, 0.0001);
}

#if USE(CORE_TEXT)
TEST_F(ComplexTextBuilderTest, SyntheticBoldDoesNotSlideAMarkInRTL)
{
    FontCascadeDescription description;
    description.setOneFamily("Times"_s);
    description.setUsedSize(fontSize);
    FontCascade font(WTF::move(description));
    font.update();

    FontPlatformData syntheticBoldPlatformData(RetainPtr { font.primaryFont().platformData().ctFont() }, fontSize, true);
    auto syntheticBoldFont = Font::create(syntheticBoldPlatformData);
    auto syntheticBoldOffset = syntheticBoldFont->syntheticBoldOffset();
    // Otherwise the run would not be emboldened at all and the expectations below would hold trivially.
    EXPECT_GT(syntheticBoldOffset, 0);

    std::array<char16_t, 4> characters { 0x627, 0x336, 0x628, 0x336 };
    TextRun textRun { StringView(characters), { .direction = TextDirection::RTL } };
    Vector<ShapedGlyphRun> runs;
    runs.append(makeMarkOnBaseRunRTL(syntheticBoldFont));
    auto shapedText = ComplexTextBuilder::buildFromGlyphRuns(font, textRun, runs.span());

    EXPECT_NEAR(shapedText.width, leadingGlyphAdvance + clusterAdvance, 0.0001);
    auto& glyphBuffer = shapedText.glyphBuffer;
    EXPECT_EQ(glyphBuffer.size(), 4U);
    EXPECT_NEAR(width(glyphBuffer.advanceAt(3)), leadingGlyphAdvance, 0.0001);
    EXPECT_NEAR(width(glyphBuffer.advanceAt(2)), leadingGlyphAdvance, 0.0001);
    EXPECT_NEAR(width(glyphBuffer.advanceAt(1)), clusterAdvance - leadingGlyphAdvance, 0.0001);
    EXPECT_NEAR(width(glyphBuffer.advanceAt(0)), clusterAdvance, 0.0001);
}
#endif

TEST_F(ComplexTextBuilderTest, LeftExpansion)
{
    FontCascadeDescription description;
    description.setOneFamily("Times"_s);
    description.setUsedSize(48);
    FontCascade font(WTF::move(description));
    font.update();

    std::array<char16_t, 1> characters { 'a' };
    TextRun textRun { StringView(characters), { .spacing = { .expansion = 100, .expansionBehavior = ExpansionBehavior::forceLeftOnly() } } };
    auto run = makeGlyphRun(font.primaryFont(), { FloatSize(24, 0) }, { }, { 16 }, { 0 }, FloatSize(), TextDirection::LTR);
    Vector<ShapedGlyphRun> runs;
    runs.append(WTF::move(run));
    auto shapedText = ComplexTextBuilder::buildFromGlyphRuns(font, textRun, runs.span());

    float totalWidth = 100 + 24;
    EXPECT_NEAR(shapedText.width, totalWidth, 0.0001);
    auto& glyphBuffer = shapedText.glyphBuffer;
    EXPECT_NEAR(shapedText.widthOfCharactersBefore(0), 0, 0.0001);
    EXPECT_NEAR(shapedText.widthOfCharactersBefore(1), totalWidth, 0.0001);
    EXPECT_NEAR(width(glyphBuffer.initialAdvance()), 100, 0.0001);
    EXPECT_NEAR(height(glyphBuffer.initialAdvance()), 0, 0.0001);
    EXPECT_EQ(glyphBuffer.size(), 1U);
    EXPECT_NEAR(width(glyphBuffer.advanceAt(0)), 24, 0.0001);
}

TEST_F(ComplexTextBuilderTest, VerticalAdvances)
{
    FontCascadeDescription description;
    description.setOneFamily("Times"_s);
    description.setUsedSize(48);
    FontCascade font(WTF::move(description));
    font.update();

    std::array<char16_t, 4> characters { 'a', 'b', 'c', 'd' };
    TextRun textRun { StringView(characters) };
    auto run1 = makeGlyphRun(font.primaryFont(), { FloatSize(0, -1), FloatSize(0, -2) }, { FloatPoint(0, -4), FloatPoint(0, -8) }, { 16, 17 }, { 0, 1 }, FloatSize(0, -16), TextDirection::LTR);
    auto run2 = makeGlyphRun(font.primaryFont(), { FloatSize(0, -32), FloatSize(0, -64) }, { FloatPoint(0, -128), FloatPoint(0, -256) }, { 18, 19 }, { 2, 3 }, FloatSize(0, -512), TextDirection::LTR);
    Vector<ShapedGlyphRun> runs;
    runs.append(WTF::move(run1));
    runs.append(WTF::move(run2));
    auto shapedText = ComplexTextBuilder::buildFromGlyphRuns(font, textRun, runs.span());

    EXPECT_NEAR(shapedText.width, 0, 0.0001);
    auto& glyphBuffer = shapedText.glyphBuffer;
    EXPECT_NEAR(shapedText.widthOfCharactersBefore(0), 0, 0.0001);
    EXPECT_NEAR(shapedText.widthOfCharactersBefore(1), 0, 0.0001);
    EXPECT_NEAR(shapedText.widthOfCharactersBefore(2), 0, 0.0001);
    EXPECT_NEAR(shapedText.widthOfCharactersBefore(3), 0, 0.0001);
    EXPECT_NEAR(shapedText.widthOfCharactersBefore(4), 0, 0.0001);
    EXPECT_NEAR(width(glyphBuffer.initialAdvance()), 0, 0.0001);
    EXPECT_NEAR(height(glyphBuffer.initialAdvance()), -16, 0.0001);
    EXPECT_EQ(glyphBuffer.size(), 4U);
    EXPECT_NEAR(width(glyphBuffer.advanceAt(0)), 0, 0.0001);
    EXPECT_NEAR(height(glyphBuffer.advanceAt(0)), 4 - 1 -8, 0.0001);
    EXPECT_NEAR(width(glyphBuffer.advanceAt(1)), 0, 0.0001);
    EXPECT_NEAR(height(glyphBuffer.advanceAt(1)), 8 - 2 - 512, 0.0001);
    EXPECT_NEAR(width(glyphBuffer.advanceAt(2)), 0, 0.0001);
    EXPECT_NEAR(height(glyphBuffer.advanceAt(2)), 128 - 32 - 256, 0.0001);
    EXPECT_NEAR(width(glyphBuffer.advanceAt(3)), 0, 0.0001);
    EXPECT_NEAR(height(glyphBuffer.advanceAt(3)), 256 - 64, 0.0001);
}

TEST_F(ComplexTextBuilderTest, VerticalAdvanceMovesGlyphBounds)
{
    FontCascadeDescription description;
    description.setOneFamily("Times"_s);
    description.setUsedSize(48);
    FontCascade font(WTF::move(description));
    font.update();
    Ref primaryFont = font.primaryFont();

    std::array<char16_t, 2> characters { 'a', 'a' };
    TextRun textRun { StringView(characters) };
    auto glyph = font.glyphDataForCharacter('a', false).glyph;
    auto overflowWithVerticalAdvance = [&](float verticalAdvance) {
        Vector<ShapedGlyphRun> runs;
        runs.append(makeGlyphRun(primaryFont, { FloatSize(20, verticalAdvance), FloatSize(20, 0) }, { }, { glyph, glyph }, { 0, 1 }, { }, TextDirection::LTR));
        GlyphOverflow overflow;
        overflow.computeBounds = true;
        ComplexTextBuilder::buildFromGlyphRuns(font, textRun, runs.span(), ForTextEmphasis::No, &overflow);
        return overflow;
    };

    auto flat = overflowWithVerticalAdvance(0);
    auto descending = overflowWithVerticalAdvance(30);
    EXPECT_EQ(descending.top, flat.top);
    EXPECT_EQ(descending.bottom, flat.bottom + 30);
}

TEST_F(ComplexTextBuilderTest, GlyphBoundsAcrossRuns)
{
    FontCascadeDescription description;
    description.setOneFamily("Times"_s);
    description.setUsedSize(48);
    FontCascade font(WTF::move(description));
    font.update();
    Ref primaryFont = font.primaryFont();

    std::array<char16_t, 2> characters { 'a', 'W' };
    TextRun textRun { StringView(characters) };
    auto a = font.glyphDataForCharacter('a', false).glyph;
    auto w = font.glyphDataForCharacter('W', false).glyph;
    auto overflowFor = [&](Vector<ShapedGlyphRun>&& runs) {
        GlyphOverflow overflow;
        overflow.computeBounds = true;
        ComplexTextBuilder::buildFromGlyphRuns(font, textRun, runs.span(), ForTextEmphasis::No, &overflow);
        return overflow;
    };

    // The W's ink extends past its advance, so it decides the right overflow.
    Vector<ShapedGlyphRun> oneRun;
    oneRun.append(makeGlyphRun(primaryFont, { FloatSize(20, 0), FloatSize(1, 0) }, { }, { a, w }, { 0, 1 }, { }, TextDirection::LTR));
    Vector<ShapedGlyphRun> twoRuns;
    twoRuns.append(makeGlyphRun(primaryFont, { FloatSize(20, 0) }, { }, { a }, { 0 }, { }, TextDirection::LTR));
    twoRuns.append(makeGlyphRun(primaryFont, { FloatSize(1, 0) }, { }, { w }, { 1 }, { }, TextDirection::LTR));

    auto expected = overflowFor(WTF::move(oneRun));
    auto actual = overflowFor(WTF::move(twoRuns));
    EXPECT_GT(expected.right, 0);
    EXPECT_EQ(actual.right, expected.right);
    EXPECT_EQ(actual.left, expected.left);
}

TEST_F(ComplexTextBuilderTest, TextAutospaceBelongsToTheSecondCharacter)
{
    FontCascadeDescription description;
    description.setOneFamily("Times"_s);
    description.setUsedSize(80);
    description.setTextAutospace(TextAutospace { TextAutospace::Type::Normal });
    FontCascade font(WTF::move(description));
    font.update();

    std::array<char16_t, 3> characters { 0x6c34, 'e', 0x301 };
    TextRun textRun { StringView(characters) };
    auto run = makeGlyphRun(font.primaryFont(), { FloatSize(80, 0), FloatSize(30, 0), FloatSize() }, { FloatPoint(), FloatPoint(), FloatPoint(-20, 0) }, { 5, 6, 7 }, { 0, 1, 2 }, FloatSize(), TextDirection::LTR);
    Vector<ShapedGlyphRun> runs;
    runs.append(WTF::move(run));
    auto shapedText = ComplexTextBuilder::buildFromGlyphRuns(font, textRun, runs.span());

    auto autospace = shapedText.width - 110;
    EXPECT_GT(autospace, 0);
    EXPECT_NEAR(shapedText.widthOfCharactersBefore(1), 80, 0.0001);
    auto& glyphBuffer = shapedText.glyphBuffer;
    EXPECT_EQ(glyphBuffer.size(), 3U);
    EXPECT_NEAR(width(glyphBuffer.advanceAt(0)), 80, 0.0001);
    EXPECT_NEAR(width(glyphBuffer.advanceAt(1)), 10 + autospace, 0.0001);
    EXPECT_NEAR(width(glyphBuffer.advanceAt(2)), 20, 0.0001);
    EXPECT_NEAR(x(glyphBuffer.originAt(0)), 0, 0.0001);
    EXPECT_NEAR(x(glyphBuffer.originAt(1)), autospace, 0.0001);
    EXPECT_NEAR(x(glyphBuffer.originAt(2)), 0, 0.0001);
}

TEST_F(ComplexTextBuilderTest, TotalWidthWithJustification)
{
    FontCascadeDescription description;
    description.setOneFamily("Times"_s);
    description.setUsedSize(80);
    FontCascade font(WTF::move(description));
    font.update();

    Vector<FloatSize> advances = { FloatSize(1, 0), FloatSize(2, 0), FloatSize(4, 0), FloatSize(8, 0), FloatSize(16, 0) };
    Vector<FloatPoint> origins = { FloatPoint(), FloatPoint(), FloatPoint(), FloatPoint(), FloatPoint() };

    FloatSize initialAdvance = FloatSize();

    std::array<char16_t, 5> characters { 0x644, ' ', 0x644, ' ', 0x644 };
    TextRun textRun { StringView(characters), { .direction = TextDirection::RTL, .spacing = { .expansion = 14 } } };
    auto run = makeGlyphRun(font.primaryFont(), advances, origins, { 5, 6, 7, 8, 9 }, { 4, 3, 2, 1, 0 }, initialAdvance, TextDirection::RTL);
    Vector<ShapedGlyphRun> runs;
    runs.append(WTF::move(run));
    auto shapedText = ComplexTextBuilder::buildFromGlyphRuns(font, textRun, runs.span());

    EXPECT_NEAR(shapedText.width, 1 + 20 + 7 + 4 + 20 + 7 + 16, 0.0001);
    auto& glyphBuffer = shapedText.glyphBuffer;
    EXPECT_NEAR(shapedText.widthOfCharactersBefore(0), 0, 0.0001);
    EXPECT_EQ(glyphBuffer.size(), 5U);
    EXPECT_NEAR(width(glyphBuffer.advanceAt(0))
        + width(glyphBuffer.advanceAt(1))
        + width(glyphBuffer.advanceAt(2))
        + width(glyphBuffer.advanceAt(3))
        + width(glyphBuffer.advanceAt(4))
        , shapedText.width, 0.0001);
}

TEST_F(ComplexTextBuilderTest, IgnoredCharacterHasItsOwnGlyphWhenNoFontHasItsCluster)
{
    FontCascadeDescription description;
    description.setOneFamily("Times"_s);
    description.setUsedSize(80);
    FontCascade font(WTF::move(description));
    font.update();

    // U+FFFE is a noncharacter, so no font has it. The variation selector is in the same cluster.
    std::array<char16_t, 3> characters { 0x627, 0xFFFE, 0xFE0F };
    for (auto direction : { TextDirection::LTR, TextDirection::RTL }) {
        TextRun textRun { StringView(characters), { .direction = direction } };
        ASSERT_EQ(font.codePathForShaping(textRun), FontCascade::CodePath::Complex);

        auto shapedText = font.layoutText(textRun, 0, textRun.length());
        ASSERT_EQ(shapedText.glyphBuffer.size(), 3u);
        EXPECT_GT(shapedText.widthOfCharactersBefore(2), shapedText.widthOfCharactersBefore(1));
        EXPECT_EQ(shapedText.widthOfCharactersBefore(3), shapedText.widthOfCharactersBefore(2));
    }
}

}
