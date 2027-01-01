/*
 * Copyright (C) 2026 Apple Inc. All rights reserved.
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

#pragma once

#include <WebCore/Color.h>
#include <WebCore/FontMetrics.h>
#include <WebCore/FontPlatformData.h>
#include <WebCore/Glyph.h>
#include <WebCore/GlyphBufferMembers.h>
#include <WebCore/RenderingResourceIdentifier.h>
#include <span>
#include <wtf/AbstractRefCounted.h>
#include <wtf/BitVector.h>
#include <wtf/HashMap.h>

#if PLATFORM(COCOA)
#include <pal/cf/OTSVGTable.h>
#endif

#if USE(SKIA)
WTF_IGNORE_WARNINGS_IN_THIRD_PARTY_CODE_BEGIN
#include <skia/core/SkTextBlob.h>
WTF_IGNORE_WARNINGS_IN_THIRD_PARTY_CODE_END
#endif

namespace WebCore {

#if PLATFORM(COCOA)
WEBCORE_EXPORT bool colrPaintUsesForegroundColor(std::span<const uint8_t>);
WEBCORE_EXPORT std::optional<uint16_t> colrOpaquePaletteIndex(std::span<const uint8_t>);
#endif

class FloatPoint;
class GlyphBuffer;
class GraphicsContext;

#if ENABLE(MATHML)
class OpenTypeMathData;
#endif
#if ENABLE(OPENTYPE_VERTICAL)
class OpenTypeVerticalData;
#endif
#if ENABLE(MULTI_REPRESENTATION_HEIC)
struct MultiRepresentationHEICMetrics;
#endif

// Used to create platform fonts.
enum class FontOrigin : bool { Remote, Local };
enum class FontIsInterstitial : bool { No, Yes };
enum class FontVisibility : bool { Visible, Invisible };
enum class FontIsOrientationFallback : bool { No, Yes };
enum class FontIsSmallCapsFace : bool { No, Yes };

struct FontInternalAttributes {
    WEBCORE_EXPORT RenderingResourceIdentifier ensureRenderingResourceIdentifier() const;

    mutable std::optional<RenderingResourceIdentifier> renderingResourceIdentifier;
    FontOrigin origin : 1;
    FontIsInterstitial isInterstitial : 1;
    FontVisibility visibility : 1;
    FontIsOrientationFallback isTextOrientationFallback : 1;
    FontIsSmallCapsFace isSmallCapsFace : 1; // NOLINT(runtime/enum_bitfields)
};

class FontBase : public AbstractRefCounted {
public:
    using Attributes = FontInternalAttributes;
    using Origin = FontOrigin;
    using IsInterstitial = FontIsInterstitial;
    using Visibility = FontVisibility;
    using IsOrientationFallback = FontIsOrientationFallback;
    using IsSmallCapsFace = FontIsSmallCapsFace;

    WEBCORE_EXPORT ~FontBase();

    const FontPlatformData& platformData() const LIFETIME_BOUND { return m_platformData; }
#if ENABLE(MATHML)
    const OpenTypeMathData* mathData() const;
#endif
#if ENABLE(OPENTYPE_VERTICAL)
    const OpenTypeVerticalData* verticalData() const { return m_verticalData; }
#endif

    const Attributes& attributes() const LIFETIME_BOUND { return m_attributes; }

    Origin origin() const { return m_attributes.origin; }
    bool isInterstitial() const { return m_attributes.isInterstitial == IsInterstitial::Yes; }
    Visibility visibility() const { return m_attributes.visibility; }
    bool isTextOrientationFallback() const { return m_attributes.isTextOrientationFallback == IsOrientationFallback::Yes; }
    bool isSmallCapsFace() const { return m_attributes.isSmallCapsFace == IsSmallCapsFace::Yes; }
    WEBCORE_EXPORT RenderingResourceIdentifier renderingResourceIdentifier() const;

    const FontMetrics& fontMetrics() const LIFETIME_BOUND { return m_fontMetrics; }
    float sizePerUnit() const { return platformData().size() / (fontMetrics().unitsPerEm() ? fontMetrics().unitsPerEm() : 1); }

    float syntheticBoldOffset() const { return m_syntheticBoldOffset; }
    static constexpr float syntheticObliqueAngle() { return 14; }

    NODELETE float spaceWidth() const { return m_spaceWidth; }

    float maxCharWidth() const { return m_maxCharWidth; }
    void setMaxCharWidth(float maxCharWidth) { m_maxCharWidth = maxCharWidth; }

    float avgCharWidth() const { return m_avgCharWidth; }
    void setAvgCharWidth(float avgCharWidth) { m_avgCharWidth = avgCharWidth; }

    bool allowsAntialiasing() const { return m_allowsAntialiasing; }
    bool hasVerticalGlyphs() const { return m_hasVerticalGlyphs; }
    bool isUsedInSystemFallbackFontCache() const { return m_isUsedInSystemFallbackFontCache; }
    void setIsUsedInSystemFallbackFontCache() { m_isUsedInSystemFallbackFontCache = true; }
    bool shouldNotBeUsedForArabic() const { return m_shouldNotBeUsedForArabic; };

#if USE(CORE_TEXT) || USE(SKIA)
    bool supportsSmallCaps() const;
    bool supportsAllSmallCaps() const;
    bool supportsPetiteCaps() const;
    bool supportsAllPetiteCaps() const;
#else
    bool supportsSmallCaps() const { return false; }
    bool supportsAllSmallCaps() const { return false; }
    bool supportsPetiteCaps() const { return false; }
    bool supportsAllPetiteCaps() const { return false; }
#endif

#if USE(CORE_TEXT)
    CTFontRef ctFont() const { return m_platformData.ctFont(); }
    bool supportsOpenTypeAlternateHalfWidths() const;
#if ENABLE(MULTI_REPRESENTATION_HEIC)
    MultiRepresentationHEICMetrics metricsForMultiRepresentationHEIC() const;
#endif
#endif

#if USE(SKIA)
    sk_sp<SkTextBlob> buildTextBlob(std::span<const GlyphBufferGlyph>, std::span<const GlyphBufferAdvance>, FontSmoothingMode) const;
    bool enableAntialiasing(FontSmoothingMode) const;
#endif

#if PLATFORM(COCOA)
    bool hasCOLRv1Table() const;
    bool imageBufferGlyphNeedsContextFillColor(Glyph) const;
    std::optional<Color> colrStaticFallbackFillColor(Glyph) const;
#endif

    // Returns nullopt if none of the glyphs require rasterizing into a local ImageBuffer (e.g. OT-SVG or COLRv1 color glyphs).
    std::optional<BitVector> findGlyphsRequiringImageBuffer(std::span<const GlyphBufferGlyph>) const;

    bool hasAnyComplexColorFormatGlyphs(std::span<const GlyphBufferGlyph>) const;

    void drawGlyphs(GraphicsContext&, std::span<const GlyphBufferGlyph>, std::span<const GlyphBufferAdvance>, const FloatPoint&, FontSmoothingMode) const;

    NODELETE WEBCORE_EXPORT static void setDisableFontSubpixelAntialiasingForTesting(bool);
    NODELETE WEBCORE_EXPORT static bool shouldDisableFontSubpixelAntialiasingForTesting();

protected:
    struct NoEmojiGlyphs { };
    struct AllEmojiGlyphs { };
    struct SomeEmojiGlyphs {
        BitVector colorGlyphs;
    };
    using EmojiType = Variant<NoEmojiGlyphs, AllEmojiGlyphs, SomeEmojiGlyphs>;

    enum class IsSystemFallbackFontPlaceholder : bool { No, Yes };

#if PLATFORM(COCOA) || USE(SKIA)
    enum class SupportsFeature : uint8_t {
        No,
        Yes,
        Unknown
    };
#endif

#if PLATFORM(COCOA)
    class ComplexColorFormatGlyphs {
    public:
        static ComplexColorFormatGlyphs createWithNoRelevantTables();
        static ComplexColorFormatGlyphs createWithRelevantTablesAndGlyphCount(unsigned glyphCount);

        bool hasValueFor(Glyph) const;
        bool get(Glyph) const;
        void set(Glyph, bool value);

        bool hasRelevantTables() const { return m_hasRelevantTables; }

    private:
        static constexpr size_t bitForInitialized(Glyph glyphID) { return static_cast<size_t>(glyphID) * 2; }
        static constexpr size_t bitForValue(Glyph glyphID) { return static_cast<size_t>(glyphID) * 2 + 1; }
        static constexpr size_t bitsRequiredForGlyphCount(unsigned glyphCount) { return glyphCount * 2; }

        ComplexColorFormatGlyphs(bool hasRelevantTables, unsigned glyphCount)
            : m_hasRelevantTables(hasRelevantTables)
            , m_bits(bitsRequiredForGlyphCount(glyphCount))
        { }

        bool m_hasRelevantTables;
        BitVector m_bits; // pairs of (initialized, value) bits
    };
#endif

    WEBCORE_EXPORT FontBase(const FontPlatformData&, Origin, IsInterstitial, Visibility, IsOrientationFallback, IsSmallCapsFace, std::optional<RenderingResourceIdentifier>);
    FontBase();

    WEBCORE_EXPORT void platformInit();
    NODELETE WEBCORE_EXPORT void platformVerticalDataInit();
    WEBCORE_EXPORT void applyFontMetricsOverrides();

#if PLATFORM(COCOA)
    const PAL::OTSVGTable& otSVGTable() const;
    bool glyphIsCOLRv1ColorGlyph(Glyph) const;
    bool colrGlyphUsesForegroundColor(Glyph) const;
    void ensureCOLRGlyphs() const;
    bool glyphHasComplexColorFormat(Glyph) const;
    bool hasComplexColorFormatTables() const;
    ComplexColorFormatGlyphs& glyphsWithComplexColorFormat() const;
#endif

    const FontPlatformData m_platformData;
    Attributes m_attributes;

#if ENABLE(MATHML)
    const RefPtr<OpenTypeMathData> m_mathData;
#endif
#if ENABLE(OPENTYPE_VERTICAL)
    RefPtr<OpenTypeVerticalData> m_verticalData;
#endif

#if PLATFORM(COCOA) || USE(SKIA)
    mutable SupportsFeature m_supportsSmallCaps { SupportsFeature::Unknown };
    mutable SupportsFeature m_supportsAllSmallCaps { SupportsFeature::Unknown };
    mutable SupportsFeature m_supportsPetiteCaps { SupportsFeature::Unknown };
    mutable SupportsFeature m_supportsAllPetiteCaps { SupportsFeature::Unknown };
#endif
#if PLATFORM(COCOA)
    mutable SupportsFeature m_supportsOpenTypeAlternateHalfWidths { SupportsFeature::Unknown };

    mutable std::optional<PAL::OTSVGTable> m_otSVGTable;
    mutable std::optional<bool> m_hasCOLRv1Table;
    mutable bool m_didReadCOLRGlyphs { false };
    mutable std::optional<BitVector> m_colrBaseGlyphs;
    mutable std::optional<BitVector> m_colrGlyphsUsingForegroundColor;
    mutable HashMap<Glyph, uint32_t> m_colrStaticFallbackColors;
    mutable std::optional<ComplexColorFormatGlyphs> m_glyphsWithComplexColorFormat; // SVG, sbix, and COLRv1
#endif

    FontMetrics m_fontMetrics;
    EmojiType m_emojiType { NoEmojiGlyphs { } };

    float m_syntheticBoldOffset { 0 };
    float m_maxCharWidth { -1 };
    float m_avgCharWidth { -1 };
    float m_spaceWidth { 0 };

    unsigned m_allowsAntialiasing : 1 { true };
    unsigned m_hasVerticalGlyphs : 1 { false };
    unsigned m_isUsedInSystemFallbackFontCache : 1 { false };
    unsigned m_shouldNotBeUsedForArabic : 1 { false };
};

} // namespace WebCore
