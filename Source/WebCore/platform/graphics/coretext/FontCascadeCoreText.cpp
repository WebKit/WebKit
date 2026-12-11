/*
 * Copyright (C) 1999 Lars Knoll (knoll@kde.org)
 *           (C) 1999 Antti Koivisto (koivisto@kde.org)
 *           (C) 2000 Dirk Mueller (mueller@kde.org)
 * Copyright (C) 2003-2023 Apple Inc. All rights reserved.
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
 */

#include "config.h"
#include "FontCascade.h"

#include "Color.h"
#include "ColorSpace.h"
#include "ComplexTextController.h"
#include "DashArray.h"
#include "Font.h"
#include "FontCascadeFonts.h"
#include "FontCascadeInlines.h"
#include "GlyphBuffer.h"
#include "GraphicsContext.h"
#include "LayoutRect.h"
#include "Logging.h"
#include "StyleComputedStyle+GettersInlines.h"
#include <pal/spi/cg/CoreGraphicsSPI.h>
#include <wtf/MathExtras.h>
#include <wtf/RuntimeApplicationChecks.h>

#include <pal/spi/cf/CoreTextSPI.h>

namespace WebCore {

FontCascade::FontCascade(const FontPlatformData& fontData, FontSmoothingMode fontSmoothingMode)
    : m_fonts(FontCascadeFonts::createForPlatformFont(fontData))
    , m_enableKerning(computeEnableKerning())
    , m_requiresShaping(computeRequiresShaping())
{
    m_fontDescription.setFontSmoothing(fontSmoothingMode);
    RetainPtr ctFont = fontData.ctFont();

    m_fontDescription.setComputedSize(CTFontGetSize(ctFont.get()));
    m_fontDescription.setUsedSize(CTFontGetSize(ctFont.get()));
    m_fontDescription.setIsItalic(CTFontGetSymbolicTraits(ctFont.get()) & kCTFontTraitItalic);
    m_fontDescription.setWeight((CTFontGetSymbolicTraits(ctFont.get()) & kCTFontTraitBold) ? boldWeightValue() : normalWeightValue());
}

NODELETE static const AffineTransform& rotateLeftTransform()
{
    static constexpr AffineTransform result(0, -1, 1, 0, 0, 0);
    return result;
}

NODELETE AffineTransform computeBaseOverallTextMatrix(const std::optional<AffineTransform>& syntheticOblique)
{
    AffineTransform result;

    // This is a Y-flip, because text's coordinate system is increasing-Y-goes-up,
    // but WebKit's coordinate system is increasing-Y-goes-down.
    result.setB(-result.b());
    result.setD(-result.d());

    if (syntheticOblique)
        result = *syntheticOblique * result;

    return result;
}

NODELETE AffineTransform computeBaseVerticalTextMatrix(const AffineTransform& previousTextMatrix)
{
    // The translation here ("e" and "f" fields) are irrelevant, because
    // this matrix is inverted in fillVectorWithVerticalGlyphPositions to place the glyphs in the CTM's coordinate system.
    // All we're trying to do here is rotate the text matrix so glyphs appear visually upright.
    // We have to include the previous text matrix because it includes things like synthetic oblique.
    //
    // Because this is a left-multiply, we're taking the points from user coordinates, which are increasing-Y-goes-down,
    // and we're rotating the points to the left in that coordinate system, to put them physically upright.
    return rotateLeftTransform() * previousTextMatrix;
}

AffineTransform computeTextMatrix(const FontBase& font)
{
    auto& platformData = font.platformData();
    bool isVertical = platformData.orientation() == FontOrientation::Vertical;

    std::optional<AffineTransform> syntheticOblique;
    if (platformData.syntheticOblique()) {
        static const float obliqueSkew = std::tanf(deg2rad(FontCascade::syntheticObliqueAngle()));
        if (isVertical) {
            if (font.isTextOrientationFallback())
                syntheticOblique = AffineTransform(1, obliqueSkew, 0, 1, 0, 0);
            else
                syntheticOblique = AffineTransform(1, -obliqueSkew, 0, 1, 0, 0);
        } else
            syntheticOblique = AffineTransform(1, 0, -obliqueSkew, 1, 0, 0);
    }

    auto textMatrix = computeBaseOverallTextMatrix(syntheticOblique);
    if (isVertical)
        return computeBaseVerticalTextMatrix(textMatrix);
    return textMatrix;
}

static void fillVectorWithHorizontalGlyphPositions(Vector<CGPoint, 256>& positions, std::span<const CGSize> advances, const FloatPoint& point, CGAffineTransform textMatrix)
{
    // Keep this in sync as the inverse of `DrawGlyphsRecorder::recordDrawGlyphs`.
    // The input positions are in the context's coordinate system, without the text matrix.
    // However, the positions that CT/CG accept are in the text matrix's coordinate system.
    // The text matrix maps from text's coordinate system to the context's (non-text) coordinate system.
    // We need to figure out what to deliver CT, inside the text's coordinate system, such that it ends up coincident with the input in the context's coordinate system.
    //
    // CTM * text matrix * positions we need to deliver to CT = CTM * input positions
    // Solving for the positions we need to deliver to CT, we get
    // positions we need to deliver to CT = inverse(text matrix) * input positions
    CGAffineTransform matrix = CGAffineTransformInvert(textMatrix);
    positions[0] = CGPointApplyAffineTransform(point, matrix);
    for (size_t i = 1; i < advances.size(); ++i) {
        CGSize advance = CGSizeApplyAffineTransform(advances[i - 1], matrix);
        positions[i].x = positions[i - 1].x + advance.width;
        positions[i].y = positions[i - 1].y + advance.height;
    }
}

static void fillVectorWithVerticalGlyphPositions(Vector<CGPoint, 256>& positions, std::span<const CGSize> translations, std::span<const CGSize> advances, const FloatPoint& point, float ascentDelta, CGAffineTransform textMatrix)
{
    // Keep this function in sync as the inverse of `DrawGlyphsRecorder::recordDrawGlyphs`.

    // It's important to realize we're dealing with 4 coordinate systems here:
    // 1. Physical coordinate system. This is what the user sees.
    // 2. User coordinate system. This is the coordinate system of just the CTM. For vertical text, this is just like the normal WebKit increasing-Y-down
    //        coordinate system, except we're rotated right, so logical right is physical down. (We do this so logical inline progression proceeds in the
    //        logically increasing-X dimension, just as it would if we weren't doing vertical stuff.)
    // 3. Text coordinate system. This is the coordinate of the text matrix concatenated with the CTM. For vertical text, this is rotated such that
    //        increasing Y goes physically up, and increasing X goes physically right. The control points in font contours are authored according to this
    //        increasing-Y-up coordinate system.
    // 4. Synthetic-oblique-less text coordinate system. This would be identical to the text coordinate system if synthetic oblique was not in effect. This
    //        is useful because, when we're moving glyphs around, we usually don't want to consider synthetic oblique. Instead, synthetic oblique is just
    //        a rasterization-time effect, and not used for glyph positioning/layout.
    //        FIXME: Does this mean that synthetic oblique should always be applied on the result of rotateLeftTransform() in computeTextMatrix(),
    //        rather than the other way around?

    // Imagine an vertical upright glyph:
    // +--------------------------+
    // |      ___       ___       |
    // |      \  \     /  /       |
    // |       \  \   /  /        |
    // |        \  \ /  /         |
    // |         \  V  /          |
    // |          \   /           |
    // |          |   |           |
    // |          |   |           |
    // |          |   |           |
    // |          |   |           |
    // |          |___|           |
    // |                          |
    // +--------------------------+
    //
    // The ideographic baseline lies in the center of the glyph, and the alphabetic baseline lies to the left of it:
    //     |        |
    // +---|--------|-------------+
    // |   |  ___   |   ___       |
    // |   |  \  \  |  /  /       |
    // |   |   \  \ | /  /        |
    // |   |    \  \|/  /         |
    // |   |     \  |  /          |
    // |   |      \ | /           |
    // |   |      | | |           |
    // |   |      | | |           |
    // |   |      | | |           |
    // |   |      | | |           |
    // |   |      |_|_|           |
    // |   |        |             |
    // +---|--------|-------------+
    //     |        | <== ideographic baseline
    //     | <== alphabetic baseline
    //
    // The glyph itself has a local origin, which is the position sent to Core Text. The control points of the contours are defined relative to this point.
    // +--------------------------+
    // |      ___       ___       |
    // |      \  \     /  /       |
    // |       \  \   /  /        |
    // |        \  \ /  /         |
    // |         \  V  /          |
    // |          \   /           |
    // |          |   |           |
    // |          |   |           |
    // |          |   |           |
    // * <= here  |   |           |
    // |          |___|           |
    // |                          |
    // +--------------------------+
    //
    // Now, for horizontal text, we can do the simple thing of just:
    // 1. Place the pen at a position. Record this position as the local origin of the first glyph
    // 2. Move the pen according to the glyph's advance
    // 3. Record a new position as the local origin of the next glyph
    // 4. Go to 2
    // However, for vertical text, we can't get away with this because the glyph origins are not on the baseline.
    // This is what the "vertical translation for a glyph" is for. It contains this vector:
    // +---A--------B-------------+
    // |           /              |
    // |          /               |
    // |        --                |
    // |       /                  |
    // |      /                   |
    // |    --                    |
    // |   /                      |
    // |  /                       |
    // ||_                        |
    // C                          |
    // |                          |
    // |                          |
    // +--------------------------+
    // It points from the pen position on the ideographic baseline to the glyph's local origin. This is (usually) physically
    // down-and-to-the-left. Core Text gives us these vectors in the text coordinate system, and so therefore these vectors (usually) have
    // both X and Y components negative.

    // The goal of this function is to produce glyph origins in the text coordinate system, because that's what Core Text expects. The "advances"
    // and "point" parameters to this function are in the user coordinate system. The "translations" parameter is in the "synthetic-oblique-less
    // text coordinate system."

    // The text matrix transforms points from text coordinates to user coordinates. However, we're trying to produce text coordinates from
    // user coordinates, so we invert it.
    CGAffineTransform transform = CGAffineTransformInvert(textMatrix);

    // Because the "vertical translation for a glyph" vector starts at the ideographic baseline (the point B in the above diagram), we have to
    // adjust the pen position to start there. WebKit's text routines start out using the alphabetic baseline (point A in the diagram above) so we
    // adjust the start position here, which has the effect of shifting the whole run altogether.
    //
    // ascentDelta is (usually) a negative number, and represents the distance between the ideographic baseline to the alphabetic baseline.
    // In user coordinates, we want to adjust the Y component to make a horizontal physical change. And, because the user coordinate system is
    // logically increasing-Y-down, we add the value, which is negative, to move us logically up, which is physically to the right. Now our position
    // is at the point labeled B in the above diagram, in user coordinates.
    auto position = CGPointMake(point.x(), point.y() + ascentDelta);

    static const auto constantSyntheticTextMatrixOmittingOblique = computeBaseVerticalTextMatrix(computeBaseOverallTextMatrix(std::nullopt)); // See fillVectorWithVerticalGlyphPositions(), which describes what this is.

    for (unsigned i = 0; i < translations.size(); ++i) {
        // The "translations" parameter is in the "synthetic-oblique-less text coordinate system" and we want to add it to the position in the user
        // coordinate system. Luckily, the text matrix (or, at least the version of the text matrix that doesn't include synthetic oblique) does exactly
        // this. So, we just create the synthetic-oblique-less text matrix, and run the translation through it. This gives us the translation in user
        // coordinates.
        auto translationInUserCoordinates = CGSizeApplyAffineTransform(translations[i], constantSyntheticTextMatrixOmittingOblique);

        // Now we can add the position in user coordinates with the translation in user coordinates.
        auto positionInUserCoordinates = CGPointMake(position.x + translationInUserCoordinates.width, position.y + translationInUserCoordinates.height);

        // And then put it back in font coordinates for submission to Core Text. Yay!
        positions[i] = CGPointApplyAffineTransform(positionInUserCoordinates, transform);

        // Advance the position to the next position in user coordinates. Both the advances and position are in user coordinates.
        position.x += advances[i].width;
        position.y += advances[i].height;
    }
}

namespace {
// CTFontDrawGlyphs state holder for invocations that call with same data but different points.
class RepeatedDrawGlyphs {
    WTF_MAKE_NONCOPYABLE(RepeatedDrawGlyphs);
public:
    RepeatedDrawGlyphs(const FontBase& font, std::span<const CGGlyph> glyphs, std::span<const CGSize> advances, const AffineTransform& textMatrix)
        : m_ctFont(font.platformData().ctFont())
        , m_glyphs(glyphs)
        , m_advances(advances)
        , m_textMatrix(textMatrix)
        , m_positions(glyphs.size())
    {
        if (font.platformData().orientation() != FontOrientation::Vertical || m_glyphs.empty())
            return;

        m_translations = Vector<CGSize, 256>(m_glyphs.size());
        CTFontGetVerticalTranslationsForGlyphs(m_ctFont.get(), m_glyphs.data(), m_translations->mutableSpan().data(), m_glyphs.size());
        m_ascentDelta = font.fontMetrics().ascent(FontBaseline::Ideographic) - font.fontMetrics().ascent();
    }

    void showGlyphsWithAdvances(const FloatPoint& point, CGContextRef context)
    {
        if (m_glyphs.empty())
            return;

        if (m_translations)
            fillVectorWithVerticalGlyphPositions(m_positions, m_translations->span(), m_advances, point, m_ascentDelta, m_textMatrix);
        else
            fillVectorWithHorizontalGlyphPositions(m_positions, m_advances, point, m_textMatrix);

        CTFontDrawGlyphs(m_ctFont.get(), m_glyphs.data(), m_positions.span().data(), m_glyphs.size(), context);
    }

private:
    const RetainPtr<CTFontRef> m_ctFont;
    std::span<const CGGlyph> m_glyphs;
    std::span<const CGSize> m_advances;
    CGAffineTransform m_textMatrix;
    float m_ascentDelta { 0 };
    Vector<CGPoint, 256> m_positions;
    std::optional<Vector<CGSize, 256>> m_translations;
};
}

void FontCascade::drawGlyphs(GraphicsContext& context, const FontBase& font, std::span<const GlyphBufferGlyph> glyphs, std::span<const GlyphBufferAdvance> advances, const FloatPoint& anchorPoint, FontSmoothingMode smoothingMode)
{
    const auto& platformData = font.platformData();
    if (!platformData.size())
        return;

    if (isInGPUProcess() && font.hasAnyComplexColorFormatGlyphs(glyphs)) {
        ASSERT_NOT_REACHED();
        return;
    }

    if (!font.allowsAntialiasing())
        smoothingMode = FontSmoothingMode::None;

    auto textMatrix = computeTextMatrix(font);
    auto shadow = context.dropShadow();
    bool shouldSubpixelQuantizeFonts = context.shouldSubpixelQuantizeFonts();
    bool shadowsIgnoreTransforms = context.shadowsIgnoreTransforms();
    AffineTransform contextCTM = context.getCTM();

    float syntheticBoldOffset = font.syntheticBoldOffset();
    if (syntheticBoldOffset && !contextCTM.isIdentityOrTranslationOrFlipped()) {
        FloatSize horizontalUnitSizeInDevicePixels = contextCTM.mapSize(FloatSize(1, 0));
        float horizontalUnitLengthInDevicePixels = sqrtf(horizontalUnitSizeInDevicePixels.width() * horizontalUnitSizeInDevicePixels.width() + horizontalUnitSizeInDevicePixels.height() * horizontalUnitSizeInDevicePixels.height());
        if (horizontalUnitLengthInDevicePixels) {
            // Make sure that a scaled down context won't blow up the gap between the glyphs.
            syntheticBoldOffset = std::min(syntheticBoldOffset, syntheticBoldOffset / horizontalUnitLengthInDevicePixels);
        }
    }

    bool hasSimpleShadow = context.textDrawingMode() == TextDrawingMode::Fill && shadow && shadow->color.isValid() && !shadow->radius && !platformData.isColorBitmapFont() && (!shadowsIgnoreTransforms || contextCTM.isIdentityOrTranslationOrFlipped()) && !context.isInTransparencyLayer();

    RetainPtr<CGContextRef> cgContext = context.platformContext();

    // Preserve Rec.2100 components for this glyph draw without changing other paint operations.
    RetainPtr<CGColorRef> originalFillColor;
    RetainPtr<CGColorRef> originalStrokeColor;
    if (context.colorSpace().usesExtendedRange()) {
        if (context.fillColor().isRec2100Color() && context.fillColor().headroom() > 1) {
            originalFillColor = CGContextGetFillColorAsColor(cgContext.get());
            CGContextSetFillColorWithColor(cgContext.get(), cachedCGColor(context.fillColor()).get());
        }
        if (context.strokeColor().isRec2100Color() && context.strokeColor().headroom() > 1) {
            originalStrokeColor = CGContextGetStrokeColorAsColor(cgContext.get());
            CGContextSetStrokeColorWithColor(cgContext.get(), cachedCGColor(context.strokeColor()).get());
        }
    }

#if !PLATFORM(IOS_FAMILY)
    bool shouldSmoothFonts = smoothingMode != FontSmoothingMode::Antialiased && smoothingMode != FontSmoothingMode::None;
    if (shouldSmoothFonts != context.shouldSmoothFonts()) {
        context.didInvalidatePlatformState(GraphicsContextState::Change::ShouldSmoothFonts);
        CGContextSetShouldSmoothFonts(cgContext.get(), shouldSmoothFonts);
    }
#endif

    bool shouldAntialias = smoothingMode != FontSmoothingMode::None;
    if (shouldAntialias != context.shouldAntialias()) {
        context.didInvalidatePlatformState(GraphicsContextState::Change::ShouldAntialias);
        CGContextSetShouldAntialias(cgContext.get(), shouldAntialias);
    }

    CGContextSetTextMatrix(cgContext.get(), textMatrix);
    CGContextSetFontSize(cgContext.get(), platformData.size());
    CGContextSetShouldAntialiasFonts(cgContext.get(), true);
    CGContextSetShouldSubpixelPositionFonts(cgContext.get(), true);

    CGAffineTransform contextTransform = CGContextGetCTM(cgContext.get());
    bool isTranslationOrIntegralScale = WTF::isIntegral(contextTransform.a) && WTF::isIntegral(contextTransform.d) && contextTransform.b == 0.f && contextTransform.c == 0.f;
    bool isRotated = ((contextTransform.b || contextTransform.c) && (contextTransform.a || contextTransform.d));
    CGContextSetShouldSubpixelQuantizeFonts(cgContext.get(), isTranslationOrIntegralScale || (!isRotated && shouldSubpixelQuantizeFonts));

    RepeatedDrawGlyphs repeatedDrawGlyphs { font, glyphs, advances, textMatrix };

    if (hasSimpleShadow) {
        // Paint simple shadows ourselves instead of relying on CG shadows, to avoid losing subpixel antialiasing.
        context.didInvalidatePlatformState(GraphicsContextState::Change::DropShadow);
        auto shadowTextOffset = anchorPoint + context.platformShadowOffset(shadow->offset);
        RetainPtr shadowFillCGColor = cachedCGColorInDestinationStandardRange(shadow->color.colorWithAlphaMultipliedBy(context.fillColor().alphaAsFloat()), context.colorSpace());
        RetainPtr originalFillColor = CGContextGetFillColorAsColor(cgContext.get());
        CGContextSetStyle(cgContext.get(), nullptr);
        CGContextSetFillColorWithColor(cgContext.get(), shadowFillCGColor.get());
        repeatedDrawGlyphs.showGlyphsWithAdvances(shadowTextOffset, cgContext.get());
        if (syntheticBoldOffset)
            repeatedDrawGlyphs.showGlyphsWithAdvances(shadowTextOffset + FloatSize(syntheticBoldOffset, 0), cgContext.get());
        CGContextSetFillColorWithColor(cgContext.get(), originalFillColor.get());
    }

    repeatedDrawGlyphs.showGlyphsWithAdvances(anchorPoint, cgContext.get());

    if (syntheticBoldOffset)
        repeatedDrawGlyphs.showGlyphsWithAdvances(anchorPoint + FloatSize(syntheticBoldOffset, 0), cgContext.get());

    // For now, reset to identity: safe guard for platform draws that assume identity
    // text matrix.
    CGContextSetTextMatrix(cgContext.get(), CGAffineTransformIdentity);

    if (originalFillColor)
        CGContextSetFillColorWithColor(cgContext.get(), originalFillColor.get());
    if (originalStrokeColor)
        CGContextSetStrokeColorWithColor(cgContext.get(), originalStrokeColor.get());
    context.updatePlatformContextState();
}

bool FontCascade::primaryFontIsSystemFont() const
{
    Ref fontData = primaryFont();
    return isSystemFont(RetainPtr { fontData->ctFont() }.get());
}

static RefPtr<const Font> fontForOrientation(const Font& font, char32_t character, Glyph glyph, NonCJKGlyphOrientation nonCJKGlyphOrientation)
{
    if (font.platformData().orientation() != FontOrientation::Vertical)
        return &font;
    if (FontCascade::isCJKIdeographOrSymbol(character)) {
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

RefPtr<const Font> FontCascade::fontForCombiningCharacterSequence(StringView stringView, std::optional<char32_t>& matchedPrecomposedCharacter) const
{
    matchedPrecomposedCharacter = std::nullopt;
    Ref fonts = *this->fonts();
    auto codePoints = stringView.codePoints();
    auto codePointsIterator = codePoints.begin();

    ASSERT(!stringView.isEmpty());
    char32_t baseCharacter = *codePointsIterator;
    ++codePointsIterator;
    bool isOnlySingleCodePoint = codePointsIterator == codePoints.end();

    GlyphData baseCharacterGlyphData = glyphDataForCharacter(baseCharacter, false, FontVariant::Normal);

    if (!baseCharacterGlyphData.glyph)
        return nullptr;

    if (isOnlySingleCodePoint)
        return baseCharacterGlyphData.font.get();

    bool triedBaseCharacterFont = false;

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
        if (!font)
            return nullptr;
        if (font->platformData().orientation() == FontOrientation::Vertical)
            font = fontForOrientation(*font, character, glyphDataForCharacter(character, false, FontVariant::Normal).glyph, m_fontDescription.nonCJKGlyphOrientation());
        if (!font->supportsCodePoint(character))
            return nullptr;
        return font;
    };

    for (unsigned fallbackIndex = 0; ; ++fallbackIndex) {
        auto& fontRanges = fallbackRangesAt(fonts, fallbackIndex);
        if (fontRanges.isNull())
            break;
        if (fontRanges.isGenericFontFamily() && isPrivateUseAreaCharacter(baseCharacter))
            continue;
        RefPtr font = fontRanges.fontForCharacter(baseCharacter);
        if (!font)
            continue;
#if PLATFORM(IOS_FAMILY)
        if (baseCharacter >= 0x0600 && baseCharacter <= 0x06ff && font->shouldNotBeUsedForArabic())
            continue;
#endif
        font = fontForOrientation(*font, baseCharacter, baseCharacterGlyphData.glyph, m_fontDescription.nonCJKGlyphOrientation());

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

    if (RefPtr font = baseCharacterGlyphData.font.get(); font && !triedBaseCharacterFont) {
        if (font->canRenderCombiningCharacterSequence(stringView))
            return font;
        if (auto character = clusterPrecomposedCharacter(); character && font->supportsCodePoint(*character)) {
            matchedPrecomposedCharacter = character;
            return font;
        }
    }

    return Font::createSystemFallbackFontPlaceholder();
}

ResolvedEmojiPolicy FontCascade::resolveEmojiPolicy(FontVariantEmoji fontVariantEmoji, char32_t character)
{
    // You may think that this function should be different between macOS and iOS. And you may even be right!
    //
    // For "unqualified" characters on https://unicode.org/Public/emoji/latest/emoji-test.txt the apparent behavior
    // of macOS and iOS is different. Both OSes cascade through the default cascade list, but on macOS,
    // STIXTwo is ahead of AppleColorEmoji in the list. On iOS, however, AppleColorEmoji is really early in the list
    // (it appears before almost everything else). So the observed effect is that a lot of these "unqualified"
    // characters will be emoji style on iOS whereas they will be text style on macOS.
    //
    // On the other hand, when Unicode says that a character is Emoji_Presentation, then it needs to be rendered a
    // emoji style, regardless of which OS you're on. Them's the rules.
    //
    // The fact that this function is the same on macOS and iOS is a somewhat-intentional choice. We *could* gather up
    // all the characters that apparently render differently on macOS and iOS, and force them to maintain those
    // differences here. However, that has 2 downsides:
    // 1. Having a big list of characters in WebKit source code is unmaintanable. And generating it at build time is a
    //        bit of a science project, given Apple's internal build system.
    // 2. More importantly, it probably isn't what authors want. If authors have their own font-family fallback list,
    //        they probably don't want us to sidestep _most_ of it in search of an emoji font, just because of the
    //        particular order of Core Text's native cascade list for native apps.
    //
    // So, where we end up here is a situation where these characters will get platform-specific rendering, but only if
    // the author is using `font-family: system-ui` or we end up falling off the end of the fallback list altogether.
    // Otherwise, we honor the author's given font-family list. This is probably the best of both words:
    // 1. If we have a positive signal from Unicode that a character has gotta be rendered in emoji style, then we'll
    //        honor that,
    // 2. In all other cases we'll honor the author's fallback list...
    // 3. Unless the author has (intentionally or unintentionally) asked us to perform a platform-specific fallback
    //        (via either asking for system-ui or by falling off the end of the list).

    switch (fontVariantEmoji) {
    case FontVariantEmoji::Normal:
    case FontVariantEmoji::Unicode:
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
        return ResolvedEmojiPolicy::NoPreference;
    case FontVariantEmoji::Text:
        return ResolvedEmojiPolicy::RequireText;
    case FontVariantEmoji::Emoji:
        return ResolvedEmojiPolicy::RequireEmoji;
    }
}

bool FontCascade::canUseGlyphDisplayList(const Style::ComputedStyle& style)
{
    // CoreText won't call the drawImage delegate for glyphs that are invisible, even if they have an associated shadow applied to its graphic context. This would result in a glyph display list without the invisible glyph which is drawn as image and we would not draw its associated shadow. Therefore, we won't use a display list for runs that are invisible and have an associated shadow.
    return !(!style.textShadow().isNone() && !style.color().isVisible());
}

} // namespace WebCore
