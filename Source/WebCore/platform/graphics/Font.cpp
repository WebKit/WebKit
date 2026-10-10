/*
 * Copyright (C) 2005-2026 Apple Inc. All rights reserved.
 * Copyright (C) 2006 Alexey Proskuryakov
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
#include "Font.h"

#include "FontInlines.h"

#if PLATFORM(COCOA)
#include <pal/spi/cf/CoreTextSPI.h>
#endif

#include "FontCache.h"
#include "GlyphBuffer.h"
#include "GlyphPage.h"
#include "SharedBuffer.h"

#include <wtf/Borrow.h>
#include <wtf/MathExtras.h>
#include <wtf/NeverDestroyed.h>
#include <wtf/TZoneMallocInlines.h>
#include <wtf/text/AtomStringHash.h>
#include <wtf/text/CharacterProperties.h>
#include <wtf/text/TextStream.h>
#include <wtf/unicode/CharacterNames.h>

#if ENABLE(OPENTYPE_VERTICAL)
#include "OpenTypeVerticalData.h"
#endif

namespace WebCore {

std::atomic<unsigned> GlyphPage::s_count = 0;

unsigned GlyphPage::count()
{
    return s_count.load(std::memory_order_relaxed);
}

const float smallCapsFontSizeMultiplier = 0.7f;
const float emphasisMarkFontSizeMultiplier = 0.5f;

DEFINE_ALLOCATOR_WITH_HEAP_IDENTIFIER(Font);

Ref<Font> Font::create(const FontPlatformData& platformData, Origin origin, IsInterstitial interstitial, Visibility visibility, IsOrientationFallback orientationFallback, IsSmallCapsFace smallCapsFace, std::optional<RenderingResourceIdentifier> identifier)
{
    return adoptRef(*new Font(platformData, origin, interstitial, visibility, orientationFallback, smallCapsFace, identifier));
}

Ref<Font> Font::create(FontInternalAttributes&& attributes, FontPlatformData&& platformData)
{
    return Font::create(platformData, attributes.origin, attributes.isInterstitial, attributes.visibility, attributes.isTextOrientationFallback, attributes.isSmallCapsFace, attributes.renderingResourceIdentifier);
}

Font::Font(const FontPlatformData& platformData, Origin origin, IsInterstitial interstitial, Visibility visibility, IsOrientationFallback orientationFallback, IsSmallCapsFace smallCapsFace, std::optional<RenderingResourceIdentifier> renderingResourceIdentifier)
    : FontBase(platformData, origin, interstitial, visibility, orientationFallback, smallCapsFace, renderingResourceIdentifier)
{
    platformInit();
    platformGlyphInit();
    platformCharWidthInit();
    platformCharHeightInit();
    platformVerticalDataInit();
    applyFontMetricsOverrides();
}

Font::Font(IsSystemFallbackFontPlaceholder isSystemFontFallbackPlaceholder)
    : m_isSystemFontFallbackPlaceholder(isSystemFontFallbackPlaceholder == IsSystemFallbackFontPlaceholder::Yes)
{
    // This ctor is to be used only for representing a system font fallback placeholder (createSystemFallbackFontPlaceholder)
    ASSERT(isSystemFontFallbackPlaceholder == IsSystemFallbackFontPlaceholder::Yes);
}

// Estimates of avgCharWidth and maxCharWidth for platforms that don't support accessing these values from the font.
void Font::initCharWidths()
{
    RefPtr glyphPageZero = glyphPage(GlyphPage::pageNumberForCodePoint('0'));

    // Treat the width of a '0' as the avgCharWidth.
    if (m_avgCharWidth <= 0.f && glyphPageZero) {
        Glyph digitZeroGlyph = glyphPageZero->glyphDataForCharacter('0').glyph;
        if (digitZeroGlyph)
            m_avgCharWidth = widthForGlyph(digitZeroGlyph);
    }

    // If we can't retrieve the width of a '0', fall back to the x height.
    if (m_avgCharWidth <= 0.f)
        m_avgCharWidth = m_fontMetrics.xHeight().value_or(0);

    if (m_maxCharWidth <= 0.f)
        m_maxCharWidth = std::max(m_avgCharWidth, m_fontMetrics.ascent());
}

void Font::platformGlyphInit()
{
#if USE(FREETYPE)
    RefPtr glyphPageZeroWidthSpace = glyphPage(GlyphPage::pageNumberForCodePoint(zeroWidthSpace));
    char32_t zeroWidthSpaceCharacter = zeroWidthSpace;
#else
    // Ask for the glyph for 0 to avoid paging in ZERO WIDTH SPACE. Control characters, including 0,
    // are mapped to the ZERO WIDTH SPACE glyph for non FreeType based ports.
    RefPtr glyphPageZeroWidthSpace = glyphPage(0);
    char32_t zeroWidthSpaceCharacter = 0;
#endif

    if (glyphPageZeroWidthSpace)
        m_zeroWidthSpaceGlyph = glyphPageZeroWidthSpace->glyphDataForCharacter(zeroWidthSpaceCharacter).glyph;

    if (RefPtr page = glyphPage(GlyphPage::pageNumberForCodePoint(space)))
        m_spaceGlyph = page->glyphDataForCharacter(space).glyph;

    // Force the glyph for ZERO WIDTH SPACE to have zero width, unless it is shared with SPACE.
    // Helvetica is an example of a non-zero width ZERO WIDTH SPACE glyph.
    // See <http://bugs.webkit.org/show_bug.cgi?id=13178> and Font::isZeroWidthSpaceGlyph()
    if (m_zeroWidthSpaceGlyph == m_spaceGlyph)
        m_zeroWidthSpaceGlyph = 0;

    // widthForGlyph depends on m_zeroWidthSpaceGlyph having the correct value.
    // Therefore all calls to widthForGlyph must happen after this point.

    Glyph zeroGlyph = { 0 };
    if (RefPtr page = glyphPage(GlyphPage::pageNumberForCodePoint('0')))
        zeroGlyph = page->glyphDataForCharacter('0').glyph;
    if (zeroGlyph)
        initZeroWidth(zeroGlyph);

    // Use the width of the CJK water ideogram (U+6C34) as the
    // approximated width of ideograms in the font, as mentioned in
    // https://www.w3.org/TR/css-values-4/#ic.
    Glyph ideogramGlyph = 0;
    if (RefPtr page = glyphPage(GlyphPage::pageNumberForCodePoint(cjkWater)))
        ideogramGlyph = page->glyphDataForCharacter(cjkWater).glyph;
    if (ideogramGlyph)
        m_fontMetrics.setIdeogramWidth(widthForGlyph(ideogramGlyph));

    m_spaceWidth = widthForGlyph(m_spaceGlyph);
    auto amountToAdjustLineGap = std::min(m_fontMetrics.lineGap(), 0.0f);
    m_fontMetrics.setLineGap(m_fontMetrics.lineGap() - amountToAdjustLineGap);
    m_fontMetrics.setLineSpacing(m_fontMetrics.lineSpacing() - amountToAdjustLineGap);
    determinePitch();
}

void Font::initZeroWidth(Glyph zeroGlyph)
{
#if ENABLE(OPENTYPE_VERTICAL)
    // For upright vertical text the CSS 'ch' unit is the '0' glyph's vertical advance.
    // Use the advance height from the fon't vertical metrics (vmtx) when present, otherwise fall back
    // to the horizontal advance.
    RefPtr<OpenTypeVerticalData> verticalData;
    if (platformData().orientation() == FontOrientation::Vertical && !isTextOrientationFallback())
        verticalData = FontCache::forCurrentThread().verticalData(platformData());
    if (verticalData && verticalData->hasVerticalMetrics())
        m_fontMetrics.setZeroWidth(verticalData->advanceHeight(this, zeroGlyph));
    else
#endif
        m_fontMetrics.setZeroWidth(widthForGlyph(zeroGlyph));
}

Font::~Font()
{
    if (auto* cache = SystemFallbackFontCache::forCurrentThreadIfExists())
        cache->remove(this);
}

static bool fillGlyphPage(GlyphPage& pageToFill, std::span<const char16_t> buffer, const Font& font)
{
    bool hasGlyphs = pageToFill.fill(buffer);
#if ENABLE(OPENTYPE_VERTICAL)
    if (hasGlyphs && font.verticalData())
        font.verticalData()->substituteWithVerticalGlyphs(&font, &pageToFill);
#else
    UNUSED_PARAM(font);
#endif
    return hasGlyphs;
}

NODELETE static std::optional<size_t> codePointSupportIndex(char32_t codePoint)
{
    // FIXME: Consider reordering these so the most common ones are at the front.
    // Doing this could cause the BitVector to fit inside inline storage and therefore
    // be both a performance and a memory progression.
    if (codePoint < 0x20)
        return codePoint;
    if (codePoint >= 0x7F && codePoint < 0xA0)
        return codePoint - 0x7F + 0x20;
    std::optional<size_t> result;
    switch (codePoint) {
    case softHyphen:
        result = 0x41;
        break;
    case newlineCharacter:
        result = 0x42;
        break;
    case tabCharacter:
        result = 0x43;
        break;
    case noBreakSpace:
        result = 0x44;
        break;
    case narrowNoBreakSpace:
        result = 0x45;
        break;
    case leftToRightMark:
        result = 0x46;
        break;
    case rightToLeftMark:
        result = 0x47;
        break;
    case leftToRightEmbed:
        result = 0x48;
        break;
    case rightToLeftEmbed:
        result = 0x49;
        break;
    case leftToRightOverride:
        result = 0x4A;
        break;
    case rightToLeftOverride:
        result = 0x4B;
        break;
    case leftToRightIsolate:
        result = 0x4C;
        break;
    case rightToLeftIsolate:
        result = 0x4D;
        break;
    case zeroWidthNonJoiner:
        result = 0x4E;
        break;
    case zeroWidthJoiner:
        result = 0x4F;
        break;
    case popDirectionalFormatting:
        result = 0x50;
        break;
    case popDirectionalIsolate:
        result = 0x51;
        break;
    case firstStrongIsolate:
        result = 0x52;
        break;
    case objectReplacementCharacter:
        result = 0x53;
        break;
    case zeroWidthNoBreakSpace:
        result = 0x54;
        break;
    default:
        result = std::nullopt;
    }

#ifndef NDEBUG
    auto codePointOrder = WTF::toArray<char32_t>({
        0x00, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08, 0x09, 0x0A, 0x0B, 0x0C, 0x0D, 0x0E, 0x0F,
        0x10, 0x11, 0x12, 0x13, 0x14, 0x15, 0x16, 0x17, 0x18, 0x19, 0x1A, 0x1B, 0x1C, 0x1D, 0x1E, 0x1F,
        0x7F,
        0x80, 0x81, 0x82, 0x83, 0x84, 0x85, 0x86, 0x87, 0x88, 0x89, 0x8A, 0x8B, 0x8C, 0x8D, 0x8E, 0x8F,
        0x90, 0x91, 0x92, 0x93, 0x94, 0x95, 0x96, 0x97, 0x98, 0x99, 0x9A, 0x9B, 0x9C, 0x9D, 0x9E, 0x9F,
        softHyphen,
        newlineCharacter,
        tabCharacter,
        noBreakSpace,
        narrowNoBreakSpace,
        leftToRightMark,
        rightToLeftMark,
        leftToRightEmbed,
        rightToLeftEmbed,
        leftToRightOverride,
        rightToLeftOverride,
        leftToRightIsolate,
        rightToLeftIsolate,
        zeroWidthNonJoiner,
        zeroWidthJoiner,
        popDirectionalFormatting,
        popDirectionalIsolate,
        firstStrongIsolate,
        objectReplacementCharacter,
        zeroWidthNoBreakSpace
    });
    bool found = false;
    for (size_t i = 0; i < std::size(codePointOrder); ++i) {
        if (codePointOrder[i] == codePoint) {
            ASSERT(i == result);
            found = true;
        }
    }
    ASSERT_UNUSED(found, found == static_cast<bool>(result));
#endif
    return result;
}

#if PLATFORM(WIN)
static void overrideControlCharacters(Vector<char16_t>& buffer, unsigned start, unsigned end)
{
    auto overwriteCodePoints = [&](unsigned minimum, unsigned maximum, char16_t newCodePoint) {
        unsigned begin = std::max(start, minimum);
        unsigned complete = std::min(end, maximum);
        for (unsigned i = begin; i < complete; ++i) {
            ASSERT(codePointSupportIndex(i));
            buffer[i - start] = newCodePoint;
        }
    };

    auto overwriteCodePoint = [&](char16_t codePoint, char16_t newCodePoint) {
        ASSERT(codePointSupportIndex(codePoint));
        if (codePoint >= start && codePoint < end)
            buffer[codePoint - start] = newCodePoint;
    };

    // Code points 0x0 - 0x20 and 0x7F - 0xA0 are control character and shouldn't render. Map them to ZERO WIDTH SPACE.
    overwriteCodePoints(nullCharacter, space, zeroWidthSpace);
    overwriteCodePoints(deleteCharacter, noBreakSpace, zeroWidthSpace);
    overwriteCodePoint(softHyphen, zeroWidthSpace);
    overwriteCodePoint(newlineCharacter, space);
    overwriteCodePoint(tabCharacter, space);
    overwriteCodePoint(noBreakSpace, space);
    overwriteCodePoint(leftToRightMark, zeroWidthSpace);
    overwriteCodePoint(rightToLeftMark, zeroWidthSpace);
    overwriteCodePoint(leftToRightEmbed, zeroWidthSpace);
    overwriteCodePoint(rightToLeftEmbed, zeroWidthSpace);
    overwriteCodePoint(leftToRightOverride, zeroWidthSpace);
    overwriteCodePoint(rightToLeftOverride, zeroWidthSpace);
    overwriteCodePoint(leftToRightIsolate, zeroWidthSpace);
    overwriteCodePoint(rightToLeftIsolate, zeroWidthSpace);
    overwriteCodePoint(zeroWidthNonJoiner, zeroWidthSpace);
    overwriteCodePoint(zeroWidthJoiner, zeroWidthSpace);
    overwriteCodePoint(popDirectionalFormatting, zeroWidthSpace);
    overwriteCodePoint(popDirectionalIsolate, zeroWidthSpace);
    overwriteCodePoint(firstStrongIsolate, zeroWidthSpace);
    overwriteCodePoint(objectReplacementCharacter, zeroWidthSpace);
    overwriteCodePoint(zeroWidthNoBreakSpace, zeroWidthSpace);
}
#endif

static RefPtr<GlyphPage> createAndFillGlyphPage(unsigned pageNumber, const Font& font)
{
#if PLATFORM(IOS_FAMILY)
    // FIXME: Times New Roman contains Arabic glyphs, but Core Text doesn't know how to shape them. See <rdar://problem/9823975>.
    // Once we have the fix for <rdar://problem/9823975> then remove this code together with Font::shouldNotBeUsedForArabic()
    // in <rdar://problem/12096835>.
    if (GlyphPage::pageNumberIsUsedForArabic(pageNumber) && font.shouldNotBeUsedForArabic())
        return nullptr;
#endif

    unsigned glyphPageSize = GlyphPage::sizeForPageNumber(pageNumber);

    unsigned start = GlyphPage::startingCodePointInPageNumber(pageNumber);
    Vector<char16_t> buffer(glyphPageSize * 2 + 2);
    unsigned bufferLength;
    if (U_IS_BMP(start)) {
        bufferLength = glyphPageSize;
        for (unsigned i = 0; i < bufferLength; i++)
            buffer[i] = start + i;

#if PLATFORM(WIN)
        // FIXME: https://bugs.webkit.org/show_bug.cgi?id=215318 Delete this and use https://bugs.webkit.org/show_bug.cgi?id=215643 on Windows.
        overrideControlCharacters(buffer, start, start + glyphPageSize);
#endif
    } else {
        bufferLength = glyphPageSize * 2;
        for (unsigned i = 0; i < glyphPageSize; i++) {
            int c = i + start;
            buffer[i * 2] = U16_LEAD(c);
            buffer[i * 2 + 1] = U16_TRAIL(c);
        }
    }

    // Now that we have a buffer full of characters, we want to get back an array
    // of glyph indices. This part involves calling into the platform-specific
    // routine of our glyph map for actually filling in the page with the glyphs.
    // Success is not guaranteed. For example, Times fails to fill page 260, giving glyph data
    // for only 128 out of 256 characters.
    Ref glyphPage = GlyphPage::create(font);

    bool haveGlyphs = fillGlyphPage(glyphPage, borrow(buffer)->span().first(bufferLength), font);
    if (!haveGlyphs)
        return nullptr;

    return glyphPage;
}

const GlyphPage* Font::glyphPage(unsigned pageNumber) const
{
    return m_glyphPages.ensure(pageNumber, [&] {
        return createAndFillGlyphPage(pageNumber, *this);
    }).iterator->value.get();
}

Glyph Font::glyphForCharacter(char32_t character) const
{
    RefPtr page = glyphPage(GlyphPage::pageNumberForCodePoint(character));
    if (!page)
        return 0;
    return page->glyphForCharacter(character);
}

GlyphData Font::glyphDataForCharacter(char32_t character) const
{
    RefPtr page = glyphPage(GlyphPage::pageNumberForCodePoint(character));
    if (!page)
        return GlyphData();
    return page->glyphDataForCharacter(character);
}

auto Font::ensureDerivedFontData() const -> DerivedFonts&
{
    if (!m_derivedFontData)
        m_derivedFontData = makeUnique<DerivedFonts>();
    return *m_derivedFontData;
}

const Font& Font::verticalRightOrientationFont() const
{
    DerivedFonts& derivedFontData = ensureDerivedFontData();
    if (!derivedFontData.verticalRightOrientationFont) {
        auto verticalRightPlatformData = FontPlatformData::cloneWithOrientation(m_platformData, FontOrientation::Horizontal);
        derivedFontData.verticalRightOrientationFont = create(verticalRightPlatformData, origin(), IsInterstitial::No, Visibility::Visible, IsOrientationFallback::Yes, attributes().isSmallCapsFace);
    }
    ASSERT(derivedFontData.verticalRightOrientationFont != this);
    return *derivedFontData.verticalRightOrientationFont;
}

const Font& Font::uprightOrientationFont() const
{
    DerivedFonts& derivedFontData = ensureDerivedFontData();
    if (!derivedFontData.uprightOrientationFont)
        derivedFontData.uprightOrientationFont = create(m_platformData, origin(), IsInterstitial::No, Visibility::Visible, IsOrientationFallback::Yes, attributes().isSmallCapsFace);
    ASSERT(derivedFontData.uprightOrientationFont != this);
    return *derivedFontData.uprightOrientationFont;
}

namespace {

// Reads the parts of a GSUB table that say whether a lookup can take a given glyph as input. Every read is
// bounds checked, and a malformed table reads as "no lookup takes the glyph".
class GSUBGlyphInputReader {
public:
    GSUBGlyphInputReader(std::span<const uint8_t> table, Glyph glyph)
        : m_table(table)
        , m_glyph(glyph)
    {
    }

    Vector<uint32_t> featuresTakingGlyph()
    {
        Vector<uint32_t> result;
        auto featureList = u16(6);
        auto lookupList = u16(8);
        if (!featureList || !*featureList || !lookupList || !*lookupList)
            return result;
        auto lookupCount = u16(*lookupList);
        if (!lookupCount)
            return result;
        m_lookupResults.fill(LookupResult::Unknown, *lookupCount);

        auto featureCount = u16(*featureList);
        if (!featureCount)
            return result;
        for (unsigned i = 0; i < *featureCount; ++i) {
            size_t record = *featureList + 2 + 6 * i;
            auto tag = u32(record);
            auto featureOffset = u16(record + 4);
            if (!tag || !featureOffset)
                return result;
            if (result.contains(*tag))
                continue;
            size_t feature = *featureList + *featureOffset;
            auto lookupIndexCount = u16(feature + 2);
            if (!lookupIndexCount)
                continue;
            for (unsigned j = 0; j < *lookupIndexCount; ++j) {
                auto lookupIndex = u16(feature + 4 + 2 * j);
                if (!lookupIndex || *lookupIndex >= *lookupCount)
                    break;
                if (lookupTakesGlyph(*lookupList, *lookupIndex)) {
                    result.append(*tag);
                    break;
                }
            }
        }
        return result;
    }

private:
    enum class LookupResult : uint8_t { Unknown, No, Yes };

    std::optional<uint16_t> u16(size_t offset) const
    {
        if (offset > m_table.size() || m_table.size() - offset < 2)
            return std::nullopt;
        return static_cast<uint16_t>((m_table[offset] << 8) | m_table[offset + 1]);
    }

    std::optional<uint32_t> u32(size_t offset) const
    {
        auto high = u16(offset);
        auto low = u16(offset + 2);
        if (!high || !low)
            return std::nullopt;
        return (static_cast<uint32_t>(*high) << 16) | *low;
    }

    bool coverageContainsGlyph(size_t coverage) const
    {
        auto format = u16(coverage);
        auto count = u16(coverage + 2);
        if (!format || !count)
            return false;
        if (*format == 1) {
            for (unsigned i = 0; i < *count; ++i) {
                auto glyph = u16(coverage + 4 + 2 * i);
                if (!glyph || *glyph > m_glyph)
                    return false;
                if (*glyph == m_glyph)
                    return true;
            }
            return false;
        }
        if (*format == 2) {
            for (unsigned i = 0; i < *count; ++i) {
                auto start = u16(coverage + 4 + 6 * i);
                auto end = u16(coverage + 6 + 6 * i);
                if (!start || !end || *start > m_glyph)
                    return false;
                if (m_glyph <= *end)
                    return true;
            }
        }
        return false;
    }

    // A ligature can take the glyph as its first component, which the coverage table lists, or as a later one.
    bool ligatureSubstitutionTakesGlyph(size_t subtable) const
    {
        if (auto coverage = u16(subtable + 2); coverage && coverageContainsGlyph(subtable + *coverage))
            return true;
        auto ligatureSetCount = u16(subtable + 4);
        if (!ligatureSetCount)
            return false;
        for (unsigned i = 0; i < *ligatureSetCount; ++i) {
            auto ligatureSetOffset = u16(subtable + 6 + 2 * i);
            if (!ligatureSetOffset)
                return false;
            size_t ligatureSet = subtable + *ligatureSetOffset;
            auto ligatureCount = u16(ligatureSet);
            if (!ligatureCount)
                continue;
            for (unsigned j = 0; j < *ligatureCount; ++j) {
                auto ligatureOffset = u16(ligatureSet + 2 + 2 * j);
                if (!ligatureOffset)
                    return false;
                size_t ligature = ligatureSet + *ligatureOffset;
                auto componentCount = u16(ligature + 2);
                if (!componentCount)
                    return false;
                for (unsigned k = 1; k < *componentCount; ++k) {
                    auto component = u16(ligature + 4 + 2 * (k - 1));
                    if (!component)
                        return false;
                    if (*component == m_glyph)
                        return true;
                }
            }
        }
        return false;
    }

    bool subtableTakesGlyph(uint16_t lookupType, size_t subtable) const
    {
        switch (lookupType) {
        case 1: // Single
        case 2: // Multiple
        case 3: // Alternate
        case 8: { // Reverse chaining single
            auto coverage = u16(subtable + 2);
            return coverage && coverageContainsGlyph(subtable + *coverage);
        }
        case 4:
            return ligatureSubstitutionTakesGlyph(subtable);
        default:
            // Contextual lookups (5, 6) only apply other lookups, which are read on their own.
            return false;
        }
    }

    bool lookupTakesGlyph(size_t lookupList, uint16_t lookupIndex)
    {
        auto& cached = m_lookupResults[lookupIndex];
        if (cached != LookupResult::Unknown)
            return cached == LookupResult::Yes;
        cached = LookupResult::No;

        auto lookupOffset = u16(lookupList + 2 + 2 * lookupIndex);
        if (!lookupOffset)
            return false;
        size_t lookup = lookupList + *lookupOffset;
        auto lookupType = u16(lookup);
        auto subtableCount = u16(lookup + 4);
        if (!lookupType || !subtableCount)
            return false;
        for (unsigned i = 0; i < *subtableCount; ++i) {
            auto subtableOffset = u16(lookup + 6 + 2 * i);
            if (!subtableOffset)
                return false;
            size_t subtable = lookup + *subtableOffset;
            auto type = *lookupType;
            // Extension lookups wrap the real lookup type and subtable.
            if (type == 7) {
                auto extensionType = u16(subtable + 2);
                auto extensionOffset = u32(subtable + 4);
                if (!extensionType || !extensionOffset)
                    return false;
                type = *extensionType;
                subtable += *extensionOffset;
            }
            if (subtableTakesGlyph(type, subtable)) {
                cached = LookupResult::Yes;
                return true;
            }
        }
        return false;
    }

    std::span<const uint8_t> m_table;
    Glyph m_glyph;
    Vector<LookupResult> m_lookupResults;
};

} // namespace

const Vector<uint32_t>& Font::gsubFeaturesReplacingSpaceGlyph() const
{
    if (!m_gsubFeaturesReplacingSpaceGlyph) {
        static constexpr uint32_t gsubTag = 'G' << 24 | 'S' << 16 | 'U' << 8 | 'B';
        Vector<uint32_t> features;
        if (m_spaceGlyph) {
            if (RefPtr table = platformData().openTypeTable(gsubTag))
                features = GSUBGlyphInputReader(table->span(), m_spaceGlyph).featuresTakingGlyph();
        }
        m_gsubFeaturesReplacingSpaceGlyph = WTF::move(features);
    }
    return *m_gsubFeaturesReplacingSpaceGlyph;
}

const Font& Font::invisibleFont() const
{
    DerivedFonts& derivedFontData = ensureDerivedFontData();
    if (!derivedFontData.invisibleFont)
        derivedFontData.invisibleFont = create(m_platformData, origin(), IsInterstitial::Yes, Visibility::Invisible, IsOrientationFallback::No, attributes().isSmallCapsFace);
    ASSERT(derivedFontData.invisibleFont != this);
    return *derivedFontData.invisibleFont;
}

const Font* Font::smallCapsFont(const FontDescription& fontDescription) const
{
    DerivedFonts& derivedFontData = ensureDerivedFontData();
    if (!derivedFontData.smallCapsFont)
        derivedFontData.smallCapsFont = createScaledFont(fontDescription, smallCapsFontSizeMultiplier);
    ASSERT(derivedFontData.smallCapsFont != this);
    return derivedFontData.smallCapsFont.get();
}

const RefPtr<Font> Font::halfWidthFont() const
{
    if (isSystemFontFallbackPlaceholder()) {
        ASSERT_NOT_REACHED();
        return nullptr;
    }
    DerivedFonts& derivedFontData = ensureDerivedFontData();
    if (!derivedFontData.halfWidthFont)
        derivedFontData.halfWidthFont = createHalfWidthFont();
    ASSERT(derivedFontData.halfWidthFont.get() != this);
    return derivedFontData.halfWidthFont;
}

const Font& Font::noSynthesizableFeaturesFont() const
{
#if PLATFORM(COCOA)
    DerivedFonts& derivedFontData = ensureDerivedFontData();
    if (!derivedFontData.noSynthesizableFeaturesFont)
        derivedFontData.noSynthesizableFeaturesFont = createFontWithoutSynthesizableFeatures();
    ASSERT(derivedFontData.noSynthesizableFeaturesFont != this);
    return *derivedFontData.noSynthesizableFeaturesFont;
#else
    return *this;
#endif
}

const Font* Font::emphasisMarkFont(const FontDescription& fontDescription) const
{
    DerivedFonts& derivedFontData = ensureDerivedFontData();
    if (!derivedFontData.emphasisMarkFont)
        derivedFontData.emphasisMarkFont = createScaledFont(fontDescription, emphasisMarkFontSizeMultiplier);
    ASSERT(derivedFontData.emphasisMarkFont != this);
    return derivedFontData.emphasisMarkFont.get();
}

const Font& Font::brokenIdeographFont() const
{
    DerivedFonts& derivedFontData = ensureDerivedFontData();
    if (!derivedFontData.brokenIdeographFont) {
        derivedFontData.brokenIdeographFont = create(m_platformData, origin(), IsInterstitial::No);
        derivedFontData.brokenIdeographFont->m_isBrokenIdeographFallback = true;
    }
    ASSERT(derivedFontData.brokenIdeographFont != this);
    return *derivedFontData.brokenIdeographFont;
}

#if !USE(CORE_TEXT)

void Font::platformCharHeightInit()
{
}

bool Font::isProbablyOnlyUsedToRenderIcons() const
{
    // FIXME: Not implemented yet.
    return false;
}

#endif

#if !LOG_DISABLED
String Font::description() const
{
    if (origin() == Origin::Remote)
        return "[custom font]"_s;

    return platformData().description();
}
#endif

RefPtr<Font> Font::createScaledFont(const FontDescription& fontDescription, float scaleFactor) const
{
    return platformCreateScaledFont(fontDescription, scaleFactor);
}

RefPtr<Font> Font::createHalfWidthFont() const
{
    return platformCreateHalfWidthFont();
}

#if !USE(CORE_TEXT)
bool Font::canApplyTransforms(const FontTransformsRequest& request) const
{
    return !request.enableKerning && !request.requiresShaping && !request.synthesizesSmallCaps && !request.emojiPresentation;
}

GlyphBufferAdvance Font::applyTransforms(GlyphBuffer&, unsigned, unsigned, bool, bool, const AtomString&, StringView, TextDirection) const
{
    return makeGlyphBufferAdvance();
}
#endif

RefPtr<Font> Font::systemFallbackFontForCharacterCluster(StringView characterCluster, const FontDescription& description, ResolvedEmojiPolicy resolvedEmojiPolicy, IsForPlatformFont isForPlatformFont) const
{
    return SystemFallbackFontCache::forCurrentThread().systemFallbackFontForCharacterCluster(this, characterCluster, description, resolvedEmojiPolicy, isForPlatformFont);
}

#if !PLATFORM(COCOA) && !USE(FREETYPE) && !USE(SKIA)
bool Font::variantCapsSupportedForSynthesis(FontVariantCaps fontVariantCaps) const
{
    switch (fontVariantCaps) {
    case FontVariantCaps::Small:
    case FontVariantCaps::Petite:
    case FontVariantCaps::AllSmall:
    case FontVariantCaps::AllPetite:
        return false;
    default:
        // Synthesis only supports the variant-caps values listed above.
        return true;
    }
}
#endif

bool Font::supportsCodePoint(char32_t character) const
{
    // This is very similar to static_cast<bool>(glyphForCharacter(character))
    // except that glyphForCharacter() maps certain code points to ZWS (because they
    // shouldn't be visible). This function doesn't do that mapping, and instead is
    // as honest as possible about what code points the font supports. This is so
    // that we can accurately determine which characters are supported by this font
    // so we know which boundaries to break strings when we send them to the complex
    // text codepath. The complex text codepath is totally separate from this ZWS
    // replacement logic (because CoreText handles those characters instead of WebKit).
    if (auto index = codePointSupportIndex(character)) {
        m_codePointSupport.ensureSize(2 * (*index + 1));
        bool hasBeenSet = m_codePointSupport.quickSet(2 * *index);
        if (!hasBeenSet && platformSupportsCodePoint(character))
            m_codePointSupport.quickSet(2 * *index + 1);
        return m_codePointSupport.quickGet(2 * *index + 1);
    }
    return glyphForCharacter(character);
}

bool Font::canRenderCombiningCharacterSequence(StringView stringView) const
{
    auto codePoints = stringView.codePoints();
    auto it = codePoints.begin();
    auto end = codePoints.end();
    while (it != end) {
        auto codePoint = *it;
        ++it;

        if (it != end && isVariationSelector(*it)) {
            if (!platformSupportsCodePoint(codePoint, *it)) {
                // Try the characters individually.
                if (!supportsCodePoint(codePoint) || !supportsCodePoint(*it))
                    return false;
            }
            ++it;
            continue;
        }

        if (!supportsCodePoint(codePoint))
            return false;
    }
    return true;
}

Path Font::pathForGlyph(Glyph glyph) const
{
    if (m_glyphPathMap) {
        if (const auto& path = m_glyphPathMap->existingMetricsForGlyph(glyph))
            return *path;
    }
    auto path = platformPathForGlyph(glyph);
    if (!m_glyphPathMap)
        m_glyphPathMap = makeUnique<GlyphMetricsMap<std::optional<Path>>>();

    m_glyphPathMap->setMetricsForGlyph(glyph, path);
    return *m_glyphPathMap->existingMetricsForGlyph(glyph);
}

ColorGlyphType Font::colorGlyphType(Glyph glyph) const
{
    if (glyph == deletedGlyph)
        return ColorGlyphType::Outline;

    return WTF::switchOn(m_emojiType, [](NoEmojiGlyphs) {
        return ColorGlyphType::Outline;
    }, [](AllEmojiGlyphs) {
        return ColorGlyphType::Color;
    }, [glyph](const SomeEmojiGlyphs& someEmojiGlyphs) {
        return someEmojiGlyphs.colorGlyphs.get(glyph) ? ColorGlyphType::Color : ColorGlyphType::Outline;
    });
}

#if !LOG_DISABLED
TextStream& operator<<(TextStream& ts, const Font& font)
{
    ts << font.description();
    return ts;
}

WTF::TextStream& operator<<(WTF::TextStream& ts, const GlyphBuffer& glyphBuffer)
{
    ts << "glyphBuffer: " << &glyphBuffer;
    auto initialAdvance = glyphBuffer.initialAdvance();
    ts << ", initial advance: width:" <<  width(initialAdvance) << " height:" << height(initialAdvance);
    for (size_t index = 0; index < glyphBuffer.size(); ++index) {
        auto advance = glyphBuffer.advanceAt(index);
        Ref font = glyphBuffer.fontAt(index);
        auto glyph =  glyphBuffer.glyphAt(index);
        auto bounds = font->boundsForGlyph(glyph);
        ts << "\n"_s;
        ts << "glyph index: " << index;
        ts << ", glyph: " << glyph;
        ts << ", font: " <<  font.ptr();
        ts << ", advance: width:" <<  width(advance) << " height:" << height(advance);
        ts << ", string index: "  << glyphBuffer.uncheckedStringOffsetAt(index);
        ts << ", origin: " << DoublePoint(glyphBuffer.originAt(index));
        ts << ", glyph bounds: " << bounds;
    }
    return ts;
}
#endif

} // namespace WebCore
