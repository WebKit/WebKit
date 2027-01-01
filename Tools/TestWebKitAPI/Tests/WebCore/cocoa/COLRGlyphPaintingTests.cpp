/*
 * Copyright (C) 2026 Sergey Rubanov. All rights reserved.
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
 * THIS SOFTWARE IS PROVIDED BY APPLE INC. AND ITS CONTRIBUTORS ``AS IS'' AND ANY
 * EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED
 * WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
 * DISCLAIMED. IN NO EVENT SHALL APPLE INC. OR ITS CONTRIBUTORS BE LIABLE FOR ANY
 * DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES
 * (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES;
 * LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON
 * ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS
 * SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

#include "config.h"

#include "Helpers/Test.h"
#include <WebCore/FontBase.h>
#include <array>
#include <wtf/Vector.h>

namespace TestWebKitAPI {
using namespace WebCore;

static std::array<uint8_t, 5> solidPaint(uint8_t paletteHigh, uint8_t paletteLow)
{
    return { 2, paletteHigh, paletteLow, 0x40, 0x00 };
}

TEST(COLRGlyphPainting, StaticSolidDoesNotUseForegroundColor)
{
    auto paint = solidPaint(0x00, 0x01);
    EXPECT_FALSE(colrPaintUsesForegroundColor(paint));
}

TEST(COLRGlyphPainting, ForegroundSolidUsesForegroundColor)
{
    auto paint = solidPaint(0xFF, 0xFF);
    EXPECT_TRUE(colrPaintUsesForegroundColor(paint));
    EXPECT_FALSE(colrOpaquePaletteIndex(paint));
}

TEST(COLRGlyphPainting, OpaqueSolidPaletteIndex)
{
    auto paint = solidPaint(0x00, 0x00);
    auto index = colrOpaquePaletteIndex(paint);
    EXPECT_TRUE(index);
    EXPECT_FALSE(*index);
}

TEST(COLRGlyphPainting, TranslucentSolidHasNoOpaquePaletteIndex)
{
    std::array<uint8_t, 5> paint { 2, 0x00, 0x00, 0x20, 0x00 };
    EXPECT_FALSE(colrOpaquePaletteIndex(paint));
}

TEST(COLRGlyphPainting, SrcOverUsesOpaqueSourcePalette)
{
    // PaintGlyph -> PaintComposite SrcOver -> palette 0 over palette 1.
    std::array<uint8_t, 24> paint {
        10, 0x00, 0x00, 6, 0x00, 1,
        32, 0x00, 0x00, 8, 3, 0x00, 0x00, 13,
        2, 0x00, 0x00, 0x40, 0x00,
        2, 0x00, 0x01, 0x40, 0x00
    };
    auto index = colrOpaquePaletteIndex(paint);
    EXPECT_TRUE(index);
    EXPECT_FALSE(*index);
    EXPECT_FALSE(colrPaintUsesForegroundColor(paint));
}

TEST(COLRGlyphPainting, PaintGlyphClipKeepsStaticColor)
{
    std::array<uint8_t, 11> paint {
        10, 0x00, 0x00, 6, 0x00, 1,
        2, 0x00, 0x01, 0x40, 0x00
    };
    EXPECT_FALSE(colrPaintUsesForegroundColor(paint));
}

TEST(COLRGlyphPainting, PaintGlyphClipKeepsForegroundColor)
{
    std::array<uint8_t, 11> paint {
        10, 0x00, 0x00, 6, 0x00, 1,
        2, 0xFF, 0xFF, 0x40, 0x00
    };
    EXPECT_TRUE(colrPaintUsesForegroundColor(paint));
}

TEST(COLRGlyphPainting, CompositeUsesForegroundWhenEitherChildDoes)
{
    std::array<uint8_t, 18> paint {
        32, 0x00, 0x00, 8, 0,
        0x00, 0x00, 13,
        2, 0x00, 0x01, 0x40, 0x00,
        2, 0xFF, 0xFF, 0x40, 0x00
    };
    EXPECT_TRUE(colrPaintUsesForegroundColor(paint));
}

TEST(COLRGlyphPainting, UnreadablePaintUsesForegroundColor)
{
    EXPECT_TRUE(colrPaintUsesForegroundColor(std::span<const uint8_t> { }));
    std::array<uint8_t, 1> unknown { 99 };
    EXPECT_TRUE(colrPaintUsesForegroundColor(unknown));
    std::array<uint8_t, 2> truncated { 2, 0x00 };
    EXPECT_TRUE(colrPaintUsesForegroundColor(truncated));
    std::array<uint8_t, 6> badOffset { 10, 0x00, 0x00, 0, 0x00, 1 };
    EXPECT_TRUE(colrPaintUsesForegroundColor(badOffset));
}

TEST(COLRGlyphPainting, VisitCapUsesForegroundColor)
{
    constexpr size_t linkCount = 70;
    Vector<uint8_t> paint((linkCount + 1) * 6);
    for (size_t i = 0; i < linkCount; ++i) {
        size_t at = i * 6;
        size_t child = (i + 1) * 6;
        paint[at] = 10;
        paint[at + 1] = static_cast<uint8_t>(child >> 16);
        paint[at + 2] = static_cast<uint8_t>(child >> 8);
        paint[at + 3] = static_cast<uint8_t>(child);
        paint[at + 5] = 1;
    }
    size_t solid = linkCount * 6;
    paint[solid] = 2;
    paint[solid + 2] = 1;
    EXPECT_TRUE(colrPaintUsesForegroundColor(paint.span()));
}

} // namespace TestWebKitAPI
