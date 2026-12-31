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
#include "Font.h"

#include "GlyphBuffer.h"
#include "GraphicsContextSkia.h"
#include "NotImplemented.h"
#include "OpenTypeVerticalData.h"
#include "PathSkia.h"
#include "SkiaHarfBuzzFont.h"
#include <algorithm>
#include <hb-ot.h>
#include <hb.h>
#include <skia/core/SkFont.h>
#include <skia/core/SkFontMetrics.h>
#include <wtf/StdLibExtras.h>

namespace WebCore {

Path Font::platformPathForGlyph(Glyph glyph) const
{
    const auto& font = m_platformData.skFont();
    if (auto skPath = font.getPath(glyph))
        return { PathSkia::create(WTF::move(*skPath)) };

    return { };
}

FloatRect Font::platformBoundsForGlyph(Glyph glyph) const
{
    if (!m_platformData.size())
        return { };

    const auto& font = m_platformData.skFont();
    SkRect bounds = font.getBounds(glyph, nullptr);
    if (!font.isSubpixel()) {
        SkIRect rect;
        bounds.roundOut(&rect);
        bounds.set(rect);
    }
    return bounds;
}

Vector<FloatRect, Font::inlineGlyphRunCapacity> Font::platformBoundsForGlyphs(const Vector<Glyph, inlineGlyphRunCapacity>& glyphs) const
{
    if (!m_platformData.size())
        return { };

    static_assert(sizeof(Glyph) == sizeof(SkGlyphID));

    Vector<SkRect, inlineGlyphRunCapacity> bounds(glyphs.size());
    const auto& font = m_platformData.skFont();
    font.getBounds(glyphs.span(), bounds.mutableSpan(), nullptr);
    return bounds.map<Vector<FloatRect, inlineGlyphRunCapacity>>([&](const auto& boundsRect) -> auto {
        if (font.isSubpixel())
            return boundsRect;

        SkRect returnValue = boundsRect;
        SkIRect rect;
        returnValue.roundOut(&rect);
        returnValue.set(rect);
        return returnValue;
    });
}

float Font::platformWidthForGlyph(Glyph glyph) const
{
    if (!m_platformData.size())
        return 0;

    const auto& font = m_platformData.skFont();
    SkScalar width = font.getWidth(glyph);

    if (!font.isSubpixel())
        width = SkScalarRoundToInt(width);

    return SkScalarToFloat(width);
}

void FontBase::platformInit()
{
    if (!m_platformData.size())
        return;

    const auto& font = m_platformData.skFont();
    SkFontMetrics metrics;
    font.getMetrics(&metrics);

    SkString familyName;
    font.getTypeface()->getFamilyName(&familyName);
    bool isAhem = equalIgnoringASCIICase(familyName.c_str(), "Ahem"_s);

    float ascent = -metrics.fAscent;
    float descent = metrics.fDescent;
    // Many tests rely on whole pixels when using Ahem, see also FontCoreText.cpp.
    // Rounding would make the ascent and descent of a tiny font zero.
    if (isAhem && font.getSize() >= FontPlatformData::tinyFontSize) {
        ascent = SkScalarRoundToScalar(ascent);
        descent = SkScalarRoundToScalar(descent);
    }
    m_fontMetrics.setAscent(ascent);
    m_fontMetrics.setDescent(descent);

    auto lineGap = SkScalarToFloat(metrics.fLeading);
    m_fontMetrics.setLineGap(lineGap);
    m_fontMetrics.setLineSpacing(lroundf(ascent) + lroundf(descent) + lroundf(lineGap));

    m_fontMetrics.setCapHeight(metrics.fCapHeight);

    float underlinePosition;
    if (metrics.hasUnderlinePosition(&underlinePosition))
        m_fontMetrics.setUnderlinePosition(underlinePosition);
    float underlineThickness;
    if (metrics.hasUnderlineThickness(&underlineThickness))
        m_fontMetrics.setUnderlineThickness(underlineThickness);

    if (metrics.fXHeight)
        m_fontMetrics.setXHeight(metrics.fXHeight);

    m_maxCharWidth = SkScalarRoundToInt(metrics.fXMax - metrics.fXMin);
    if (metrics.fAvgCharWidth)
        m_avgCharWidth = SkScalarToFloat(metrics.fAvgCharWidth);

    m_fontMetrics.setUnitsPerEm(font.getTypeface()->getUnitsPerEm());

    // FIXME: add support for SomeEmojiGlyphs once Skia provides API for that.
    // See https://issues.skia.org/issues/374078818.
    if (m_platformData.isColorBitmapFont())
        m_emojiType = AllEmojiGlyphs { };
    else
        m_emojiType = NoEmojiGlyphs { };

    if (isAhem)
        m_allowsAntialiasing = false;
}

void Font::platformCharWidthInit()
{
    m_avgCharWidth = 0.f;
    m_maxCharWidth = 0.f;
    initCharWidths();
}

RefPtr<Font> Font::platformCreateScaledFont(const FontDescription&, float scaleFactor) const
{
    return Font::create(FontPlatformData(m_platformData.skFont().refTypeface(), scaleFactor * m_platformData.size(),
        m_platformData.syntheticBold(),
        m_platformData.syntheticOblique(),
        m_platformData.orientation(),
        m_platformData.widthVariant(),
        Vector<hb_feature_t> { m_platformData.features() },
        m_platformData.metricsOverrides(),
        m_platformData.customPlatformData()),
        origin(), IsInterstitial::No);
}

RefPtr<Font> Font::platformCreateHalfWidthFont() const
{
    return Font::create(FontPlatformData(m_platformData.skFont().refTypeface(), m_platformData.size(),
        m_platformData.syntheticBold(),
        m_platformData.syntheticOblique(),
        m_platformData.orientation(),
        FontWidthVariant::HalfWidth,
        Vector<hb_feature_t> { m_platformData.features() },
        m_platformData.metricsOverrides(),
        m_platformData.customPlatformData()),
        origin(), IsInterstitial::No);
}

void Font::determinePitch()
{
    m_treatAsFixedPitch = m_platformData.isFixedPitch();
}

static constexpr hb_tag_t smallCapsTag = HB_TAG('s', 'm', 'c', 'p');
static constexpr hb_tag_t capitalsToSmallCapsTag = HB_TAG('c', '2', 's', 'c');
static constexpr hb_tag_t petiteCapsTag = HB_TAG('p', 'c', 'a', 'p');
static constexpr hb_tag_t capitalsToPetiteCapsTag = HB_TAG('c', '2', 'p', 'c');

static bool supportsOpenTypeFeatures(const FontPlatformData& platformData, std::initializer_list<hb_tag_t> requiredFeatures)
{
    auto* face = hb_font_get_face(platformData.hbFont());
    unsigned featureCount = hb_ot_layout_table_get_feature_tags(face, HB_OT_TAG_GSUB, 0, nullptr, nullptr);
    if (!featureCount)
        return false;

    Vector<hb_tag_t> features(featureCount);
    hb_ot_layout_table_get_feature_tags(face, HB_OT_TAG_GSUB, 0, &featureCount, features.mutableSpan().data());
    return std::ranges::all_of(requiredFeatures, [&](auto feature) {
        return features.contains(feature);
    });
}

bool FontBase::supportsSmallCaps() const
{
    if (m_supportsSmallCaps == SupportsFeature::Unknown)
        m_supportsSmallCaps = supportsOpenTypeFeatures(m_platformData, { smallCapsTag }) ? SupportsFeature::Yes : SupportsFeature::No;
    return m_supportsSmallCaps == SupportsFeature::Yes;
}

bool FontBase::supportsAllSmallCaps() const
{
    if (m_supportsAllSmallCaps == SupportsFeature::Unknown)
        m_supportsAllSmallCaps = supportsOpenTypeFeatures(m_platformData, { smallCapsTag, capitalsToSmallCapsTag }) ? SupportsFeature::Yes : SupportsFeature::No;
    return m_supportsAllSmallCaps == SupportsFeature::Yes;
}

bool FontBase::supportsPetiteCaps() const
{
    if (m_supportsPetiteCaps == SupportsFeature::Unknown)
        m_supportsPetiteCaps = supportsOpenTypeFeatures(m_platformData, { petiteCapsTag }) ? SupportsFeature::Yes : SupportsFeature::No;
    return m_supportsPetiteCaps == SupportsFeature::Yes;
}

bool FontBase::supportsAllPetiteCaps() const
{
    if (m_supportsAllPetiteCaps == SupportsFeature::Unknown)
        m_supportsAllPetiteCaps = supportsOpenTypeFeatures(m_platformData, { petiteCapsTag, capitalsToPetiteCapsTag }) ? SupportsFeature::Yes : SupportsFeature::No;
    return m_supportsAllPetiteCaps == SupportsFeature::Yes;
}

bool Font::platformSupportsCodePoint(char32_t character, std::optional<char32_t> variation) const
{
    if (auto* skiaHarfBuzzFont = m_platformData.skiaHarfBuzzFont())
        return !!skiaHarfBuzzFont->glyph(character, variation);

    return m_platformData.skFont().getTypeface()->unicharToGlyph(character);
}

static inline SkFont::Edging edgingForFontSmoothingMode(const SkFont& font, FontSmoothingMode smoothingMode)
{
    switch (smoothingMode) {
    case FontSmoothingMode::Auto:
        return font.getEdging();
    case FontSmoothingMode::Antialiased:
        return SkFont::Edging::kAntiAlias;
    case FontSmoothingMode::SubpixelAntialiased:
        return SkFont::Edging::kSubpixelAntiAlias;
    case FontSmoothingMode::None:
        return SkFont::Edging::kAlias;
    }

    RELEASE_ASSERT_NOT_REACHED();
}

sk_sp<SkTextBlob> FontBase::buildTextBlob(std::span<const GlyphBufferGlyph> glyphs, std::span<const GlyphBufferAdvance> advances, FontSmoothingMode smoothingMode) const
{
    if (!m_platformData.size() || !glyphs.size())
        return nullptr;

    const auto& font = m_platformData.skFont();
    auto edging = allowsAntialiasing() ? edgingForFontSmoothingMode(font, smoothingMode) : SkFont::Edging::kAlias;
    bool isVertical = m_platformData.orientation() == FontOrientation::Vertical;
    bool needsYPositions = isVertical || std::ranges::any_of(advances, [](auto& advance) {
        return !!advance.height();
    });

    SkTextBlobBuilder builder;
    const auto& buffer = [&]() {
        if (font.getEdging() == edging)
            return needsYPositions ? builder.allocRunPos(font, glyphs.size()) : builder.allocRunPosH(font, glyphs.size(), 0);

        SkFont copiedFont = font;
        copiedFont.setEdging(edging);
        return needsYPositions ? builder.allocRunPos(copiedFont, glyphs.size()) : builder.allocRunPosH(copiedFont, glyphs.size(), 0);
    }();

    auto bufferGlyphs = unsafeMakeSpan<SkGlyphID>(buffer.glyphs, glyphs.size());
    auto bufferPositions = unsafeMakeSpan<SkScalar>(buffer.pos, glyphs.size() * (needsYPositions ? 2 : 1));

#if ENABLE(OPENTYPE_VERTICAL)
    auto* unscaledFont = m_verticalData ? hb_font_get_parent(m_platformData.hbFont()) : nullptr;
#endif
    auto verticalOriginY = [&](Glyph glyph) -> float {
#if ENABLE(OPENTYPE_VERTICAL)
        if (m_verticalData)
            return m_verticalData->verticalOriginY(*this, unscaledFont, glyph);
#endif
        return m_fontMetrics.intAscent();
    };

    // Upright glyphs are centered on the ideographic baseline, but the text is positioned at the alphabetic one.
    float ideographicBaselineOffset = m_fontMetrics.ascent() - m_fontMetrics.ascent(FontBaseline::Ideographic);

    FloatSize glyphPosition;
    for (size_t i = 0; i < glyphs.size(); ++i) {
        bufferGlyphs[i] = glyphs[i];

        if (isVertical) {
            bufferPositions[2 * i] = glyphPosition.height() + ideographicBaselineOffset - font.getWidth(glyphs[i]) / 2;
            bufferPositions[2 * i + 1] = glyphPosition.width() + verticalOriginY(glyphs[i]);
        } else if (needsYPositions) {
            bufferPositions[2 * i] = glyphPosition.width();
            bufferPositions[2 * i + 1] = glyphPosition.height();
        } else
            bufferPositions[i] = glyphPosition.width();
        glyphPosition += advances[i];
    }

    return builder.make();
}

bool FontBase::enableAntialiasing(FontSmoothingMode smoothingMode) const
{
    return allowsAntialiasing() && edgingForFontSmoothingMode(m_platformData.skFont(), smoothingMode) != SkFont::Edging::kAlias;
}

void FontBase::drawGlyphs(GraphicsContext& graphicsContext, std::span<const GlyphBufferGlyph> glyphs, std::span<const GlyphBufferAdvance> advances, const FloatPoint& position, FontSmoothingMode smoothingMode) const
{
    auto blob = buildTextBlob(glyphs, advances, smoothingMode);
    if (!blob)
        return;

    downcast<GraphicsContextSkia>(graphicsContext).drawSkiaText(blob, SkFloatToScalar(position.x()), SkFloatToScalar(position.y()),
        enableAntialiasing(smoothingMode), platformData().orientation() == FontOrientation::Vertical);
}

} // namespace WebCore
