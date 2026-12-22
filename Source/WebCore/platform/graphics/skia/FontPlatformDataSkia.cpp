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
#include "FontPlatformData.h"

#include "FontCache.h"
#include "FontCustomPlatformData.h"
#include "FontRenderOptions.h"
#include "FontVariationsSkia.h"
#include "NotImplemented.h"
#include "OpenTypeTypes.h"
#include "SkiaHarfBuzzFont.h"
#include <wtf/Hasher.h>

#if ENABLE(MATHML)
#include "OpenTypeMathData.h"
#endif

WTF_IGNORE_WARNINGS_IN_THIRD_PARTY_CODE_BEGIN
#include <skia/core/SkStream.h>
#include <skia/core/SkTypeface.h>
WTF_IGNORE_WARNINGS_IN_THIRD_PARTY_CODE_END

namespace WebCore {

FontPlatformData::FontPlatformData(sk_sp<SkTypeface>&& typeface, float size, bool syntheticBold, bool syntheticOblique, FontOrientation orientation, FontWidthVariant widthVariant, TextRenderingMode textRenderingMode, Vector<hb_feature_t>&& features, const FontMetricsOverrides& metricsOverrides, const FontCustomPlatformData* customPlatformData)
    : FontPlatformData(WTF::move(typeface), FontMetadata { size, orientation, widthVariant, textRenderingMode, syntheticBold, syntheticOblique, metricsOverrides }, WTF::move(features), customPlatformData)
{
}

FontPlatformData::FontPlatformData(sk_sp<SkTypeface>&& typeface, const FontMetadata& metadata, Vector<hb_feature_t>&& features, const FontCustomPlatformData* customPlatformData)
    : FontPlatformData(metadata, customPlatformData)
{
    m_font = SkFont(typeface, m_metadata.pointSize);
    m_features = WTF::move(features);

    platformDataInit();
}

FontPlatformData::FontPlatformData(const FontMetadata& metadata, RefPtr<FontCustomPlatformData>&& customPlatformData)
    : FontPlatformData(metadata, customPlatformData.get())
{
    m_font = SkFont(customPlatformData->m_typeface, m_metadata.pointSize);

    platformDataInit();
}

FontPlatformData::~FontPlatformData()
{
    if (m_customPlatformData) {
        // Dereference sk_sp<SkTypeface> used by font.
        m_font = { };
        // Clear sk_sp<SkTypeface> objects from cache if refcount is 1.
        m_customPlatformData->clearUnusedVariationTypefacesCacheEntries();
    }
}

void FontPlatformData::releaseNoncriticalMemory() const
{
    if (m_customPlatformData)
        m_customPlatformData->clearVariationTypefacesCache();
}

bool FontPlatformData::skiaTypefaceHasAnySupportedColorTable(const SkTypeface& typeface)
{
    const int tablesCount = typeface.countTables();
    if (!tablesCount)
        return false;

    Vector<SkFontTableTag> tables(tablesCount);
    const int tableTagsCount = typeface.readTableTags(tables.mutableSpan());
    if (!tableTagsCount)
        return false;

    static constexpr SkFontTableTag cpalTag = SkSetFourByteTag('C', 'P', 'A', 'L');
    static constexpr SkFontTableTag colrTag = SkSetFourByteTag('C', 'O', 'L', 'R');
    static constexpr SkFontTableTag sbixTag = SkSetFourByteTag('s', 'b', 'i', 'x');
    static constexpr SkFontTableTag cbdtTag = SkSetFourByteTag('C', 'B', 'D', 'T');
    static constexpr SkFontTableTag cblcTag = SkSetFourByteTag('C', 'B', 'L', 'C');

    bool cpalFound = false;
    bool colrFound = false;
    bool cbdtFound = false;
    bool cblcFound = false;
    for (int i = 0; i < tableTagsCount; ++i) {
        switch (tables[i]) {
        case sbixTag:
            return true;
        case cpalTag:
            if (colrFound)
                return true;
            cpalFound = true;
            break;
        case colrTag:
            if (cpalFound)
                return true;
            colrFound = true;
            break;
        case cbdtTag:
            if (cblcFound)
                return true;
            cbdtFound = true;
            break;
        case cblcTag:
            if (cbdtFound)
                return true;
            cblcFound = true;
            break;
        }
    }

    return false;
}

void FontPlatformData::platformDataInit()
{
    m_font.setEmbolden(m_metadata.isSyntheticBold);
    m_font.setSkewX(m_metadata.isSyntheticOblique ? -SK_Scalar1 / 4 : 0);

    bool useSubpixelPositioning = FontRenderOptions::singleton().useSubpixelPositioning();
    // Rounding the widths to whole pixels would make the glyphs of a tiny font empty.
    bool isTiny = m_font.getSize() < tinyFontSize;

    m_font.setEdging(FontRenderOptions::singleton().antialias());
    if (m_font.getEdging() == SkFont::Edging::kAlias && !isTiny) {
        // Force full hinting when antialiasing is disabled like Cairo does.
        m_font.setHinting(SkFontHinting::kFull);
    } else if (useSubpixelPositioning || isTiny) {
        // Disable hinting when subpixel positioning is enabled.
        m_font.setHinting(SkFontHinting::kNone);
    } else
        m_font.setHinting(FontRenderOptions::singleton().hinting());

    // Force subpixel positioning when not running tests and full hinting was not requested.
    bool forceSubpixel = !FontRenderOptions::singleton().isHintingDisabledForTesting() && m_font.getHinting() != SkFontHinting::kFull;
    m_font.setSubpixel(forceSubpixel || useSubpixelPositioning || isTiny);

    m_font.setLinearMetrics(m_font.getHinting() == SkFontHinting::kNone && m_font.isSubpixel());

    auto& typeface = *m_font.getTypeface();
    m_hbFont = SkiaHarfBuzzFont::getOrCreate(typeface);
    m_isColorBitmapFont = m_hbFont->isColorBitmapFont();
}

std::optional<FontPlatformData> FontPlatformData::fromIPCData(const FontMetadata& metadata, IPCData&& ipcData)
{
    return WTF::switchOn(ipcData,
        [&] (const FontPlatformSerializedData& d) -> std::optional<FontPlatformData> {
            if (sk_sp<SkTypeface> typeface = SkTypeface::MakeDeserialize(SkMemoryStream::Make(d.typefaceData).get(), nullptr))
                return FontPlatformData(WTF::move(typeface), metadata, { });

            return std::nullopt;
        },
        [&] (CustomFontCreationData& d) -> std::optional<FontPlatformData> {
            auto fontFaceData = SharedBuffer::create(WTF::move(d.fontFaceData));
            if (RefPtr fontCustomPlatformData = FontCustomPlatformData::create(fontFaceData, d.itemInCollection))
                return FontPlatformData(metadata, WTF::move(fontCustomPlatformData));

            return std::nullopt;
        }
    );
}

FontPlatformData::IPCData FontPlatformData::toIPCData() const
{
    if (auto* data = creationData())
        return CustomFontCreationData { { data->fontFaceData->span() }, data->itemInCollection };

    return FontPlatformSerializedData { m_font.getTypeface()->serialize() };
}

bool FontPlatformData::isFixedPitch() const
{
    return m_font.getTypeface()->isFixedPitch();
}

unsigned FontPlatformData::hash() const
{
    // FIXME: do we need to consider m_features for the hash?
    return computeHash(m_font.getTypeface()->uniqueID(), m_isHashTableDeletedValue, m_metadata.widthVariant, m_metadata.textRenderingMode, m_metadata.orientation, m_metadata.isSyntheticBold, m_metadata.isSyntheticOblique, m_metadata.metricsOverrides);
}

bool FontPlatformData::platformIsEqual(const FontPlatformData& other) const
{

    return SkTypeface::Equal(m_font.getTypeface(), other.skFont().getTypeface()) && m_features == other.m_features;
}

#if !LOG_DISABLED
String FontPlatformData::description() const
{
    return String();
}
#endif

String FontPlatformData::familyName() const
{
    if (auto* typeface = m_font.getTypeface()) {
        SkString familyName;
        typeface->getFamilyName(&familyName);
        return String::fromUTF8(familyName.data());
    }
    return { };
}

static_assert(std::is_same<SkFontTableTag, OpenType::Tag>::value);

RefPtr<SharedBuffer> FontPlatformData::openTypeTable(uint32_t table) const
{
    auto* typeface = m_font.getTypeface();
    if (!typeface)
        return nullptr;

    OpenType::Tag tag = OT_MAKE_TAG(table >> 24, (table & 0xff0000) >> 16, (table & 0xff00) >> 8, (table & 0xff));
    size_t tableSize = typeface->getTableSize(tag);
    if (!tableSize)
        return nullptr;

    Vector<uint8_t> data(tableSize);
    if (typeface->getTableData(tag, 0, tableSize, data.mutableSpan().data()) != tableSize)
        return nullptr;

    return SharedBuffer::create(WTF::move(data));
}

FontPlatformData FontPlatformData::create(const Attributes& data, FontCustomPlatformData* custom)
{
    Vector<hb_feature_t> features = data.m_features;
    if (custom) {
        sk_sp<SkTypeface> typeface = data.m_variations.isEmpty() ? custom->m_typeface : custom->retrieveOrAddCachedTypeface(data.m_variations);
        return { WTF::move(typeface), data.m_metadata, WTF::move(features), custom };
    }
    sk_sp<SkTypeface> typeface = FontCache::forCurrentThread().matchFamilyStyle(AtomString::fromUTF8(data.m_familyName.c_str()), data.m_style);
    return { WTF::move(typeface), data.m_metadata, WTF::move(features) };
}

bool FontPlatformData::hasBoldTrait() const
{
    return skFont().getTypeface()->fontStyle().weight() >= SkFontStyle::kBold_Weight;
}

bool FontPlatformData::hasItalicTrait() const
{
    return skFont().getTypeface()->fontStyle().slant() != SkFontStyle::kUpright_Slant;
}

FontPlatformData::Attributes FontPlatformData::attributes() const
{
    auto& typeface = *skFont().getTypeface();
    SkString familyName;
    typeface.getFamilyName(&familyName);
    SkFontStyle style = typeface.fontStyle();
    Vector<hb_feature_t> features = m_features;
    Vector<SkFontArguments::VariationPosition::Coordinate> variations;
    if (int axisCount = m_customPlatformData ? typeface.getVariationDesignPosition({ }) : 0; axisCount > 0) {
        Vector<SkFontArguments::VariationPosition::Coordinate> axisValues(axisCount);
        if (typeface.getVariationDesignPosition(axisValues.mutableSpan()) > 0)
            variations = WTF::move(axisValues);
    }
    return { m_metadata, familyName, style, WTF::move(features), WTF::move(variations) };
}

hb_font_t* FontPlatformData::hbFont() const
{
    return m_hbFont->scaledFont(*this);
}

#if ENABLE(MATHML)
HbUniquePtr<hb_font_t> FontPlatformData::createOpenTypeMathHarfBuzzFont() const
{
    auto* face = hb_font_get_face(hbFont());
    if (!hb_ot_math_has_data(face))
        return nullptr;

    return HbUniquePtr<hb_font_t>(hb_font_create(face));
}
#endif

void FontPlatformData::updateSize(float size)
{
    m_metadata.pointSize = size;
    m_font.setSize(m_metadata.pointSize);
}

Vector<FontPlatformData::FontVariationAxis> FontPlatformData::variationAxes(ShouldLocalizeAxisNames) const
{
    auto* typeface = m_font.getTypeface();
    if (!typeface)
        return { };

    return WTF::map(defaultFontVariationValues(*typeface), [](auto&& entry) {
        auto& [tag, values] = entry;
        return FontPlatformData::FontVariationAxis { values.axisName, String::fromLatin1(tag), values.defaultValue, values.minimumValue, values.maximumValue };
    });
}

} // namespace WebCore
