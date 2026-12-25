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
#include "FontCustomPlatformData.h"

#include "FontCache.h"
#include "FontCreationContext.h"
#include "FontDescription.h"
#include "FontPaletteMix.h"
#include "FontPaletteValues.h"
#include "FontVariationsSkia.h"
#include "NotImplemented.h"
#include "OpenTypeCPAL.h"
#include "SkiaSpanExtras.h"
#include <skia/core/SkData.h>

namespace WebCore {

FontCustomPlatformData::FontCustomPlatformData(sk_sp<SkTypeface>&& typeface, FontPlatformData::CreationData&& data)
    : m_typeface(WTF::move(typeface))
    , creationData(WTF::move(data))
    , m_renderingResourceIdentifier(RenderingResourceIdentifier::generate())
{
}

FontCustomPlatformData::~FontCustomPlatformData() = default;

static Vector<SkFontArguments::Palette::Override> computePaletteOverrides(const SkTypeface& typeface, const FontPalette& palette, const FontPaletteValues* fontPaletteValues)
{
    if (palette.isNormal())
        return { };

    static constexpr SkFontTableTag cpalTag = SkSetFourByteTag('C', 'P', 'A', 'L');
    auto table = typeface.copyTableData(cpalTag);
    if (!table)
        return { };

    auto colorPalettes = OpenTypeCPAL::parse(span(table));
    if (!colorPalettes)
        return { };

    auto colors = colorsForPalette(*colorPalettes, palette, fontPaletteValues);
    if (colors == colorPalettes->defaultColors())
        return { };

    return Vector<SkFontArguments::Palette::Override>(colors.size(), [&](size_t index) -> SkFontArguments::Palette::Override {
        return { static_cast<uint16_t>(index), static_cast<SkColor>(colors[index]) };
    });
}

FontPlatformData FontCustomPlatformData::fontPlatformData(const FontDescription& description, const FontCreationContext& fontCreationContext)
{
    sk_sp<SkTypeface> typeface = m_typeface;

    auto defaultValues = defaultFontVariationValues(*typeface);
    bool hasWeightVariationAxis = defaultValues.contains(FontVariationAxisTag::wght);
    bool hasSlopeVariationAxis = defaultValues.contains(FontVariationAxisTag::slnt) || defaultValues.contains(FontVariationAxisTag::ital);
    auto size = description.adjustedSizeForFontFace(fontCreationContext.sizeAdjust());
    auto features = FontCache::computeFeatures(description, fontCreationContext);

    Vector<SkFontArguments::VariationPosition::Coordinate> variationsToBeApplied;
    if (!defaultValues.isEmpty()) {
        auto applyVariation = [&](const FontTag& tag, float value) {
            auto iterator = defaultValues.find(tag);
            if (iterator == defaultValues.end())
                return;

            variationsToBeApplied.append({ SkSetFourByteTag(tag[0], tag[1], tag[2], tag[3]), iterator->value.clamp(value) });
        };

        float weight = description.weight();
        if (auto weightValue = fontCreationContext.fontFaceCapabilities().weight)
            weight = std::max(std::min(weight, static_cast<float>(weightValue->maximum)), static_cast<float>(weightValue->minimum));
        applyVariation(FontVariationAxisTag::wght, weight);

        float width = description.width();
        if (auto widthValue = fontCreationContext.fontFaceCapabilities().width)
            width = std::max(std::min(width, static_cast<float>(widthValue->maximum)), static_cast<float>(widthValue->minimum));
        applyVariation(FontVariationAxisTag::wdth, width);

        if (variationStyleAxis(description, fontCreationContext.fontFaceCapabilities()) == FontStyleAxis::ital)
            applyVariation(FontVariationAxisTag::ital, 1);
        else {
            float slope = description.fontStyleSlope().value_or(normalItalicValue());
            if (auto slopeValue = fontCreationContext.fontFaceCapabilities().slope)
                slope = std::max(std::min(slope, static_cast<float>(slopeValue->maximum)), static_cast<float>(slopeValue->minimum));
            // The 'slnt' axis is positive counter-clockwise; a CSS oblique angle is positive clockwise.
            applyVariation(FontVariationAxisTag::slnt, -slope);
        }

        if (description.opticalSizing() == FontOpticalSizing::Auto)
            applyVariation(FontVariationAxisTag::opsz, size);

        const auto& variations = description.variationSettings();
        for (auto& variation : variations)
            applyVariation(variation.tag(), variation.value());
    }

    auto paletteOverrides = computePaletteOverrides(*typeface, description.fontPalette(), fontCreationContext.fontPaletteValues());
    if (!variationsToBeApplied.isEmpty() || !paletteOverrides.isEmpty())
        typeface = retrieveOrAddCachedTypeface(variationsToBeApplied, paletteOverrides);

    FontPlatformData platformData(WTF::move(typeface), size, computeSyntheticBold(hasWeightVariationAxis, description, fontCreationContext), computeSyntheticItalic(hasSlopeVariationAxis, description, fontCreationContext), description.orientation(), description.widthVariant(), description.textRenderingMode(), WTF::move(features), fontCreationContext.metricsOverrides(), this);
    platformData.updateSizeWithFontSizeAdjust(description.fontSizeAdjust(), description.usedSize());
    return platformData;
}

RefPtr<FontCustomPlatformData> FontCustomPlatformData::create(SharedBuffer& buffer, const String& itemInCollection)
{
    sk_sp<SkTypeface> typeface;
    SkString familyName;

    const auto bufferData = buffer.createSkData();
    bool isCollection = spanHasPrefix(buffer.span(), "ttcf"_span);
    if (itemInCollection.isNull() || !isCollection)
        typeface = FontCache::forCurrentThread().fontManager().makeFromData(bufferData);
    else {
        size_t index = 0;
        while (true) {
            typeface = FontCache::forCurrentThread().fontManager().makeFromData(bufferData, index++);
            if (!typeface)
                break;
            typeface->getFamilyName(&familyName);
            if (equalIgnoringASCIICase(itemInCollection, String::fromLatin1(familyName.c_str())))
                break;
        }
    }

    if (!typeface)
        return nullptr;

    FontPlatformData::CreationData creationData = { buffer, itemInCollection };
    return adoptRef(new FontCustomPlatformData(WTF::move(typeface), WTF::move(creationData)));
}

RefPtr<FontCustomPlatformData> FontCustomPlatformData::createMemorySafe(SharedBuffer&, const String&)
{
    return nullptr;
}

bool FontCustomPlatformData::supportsFormat(const String& format)
{
    return equalLettersIgnoringASCIICase(format, "truetype"_s)
        || equalLettersIgnoringASCIICase(format, "opentype"_s)
#if HAVE(WOFF_SUPPORT) || USE(WOFF2)
        || equalLettersIgnoringASCIICase(format, "woff2"_s)
#if ENABLE(VARIATION_FONTS)
        || equalLettersIgnoringASCIICase(format, "woff2-variations"_s)
#endif
#endif
#if ENABLE(VARIATION_FONTS)
        || equalLettersIgnoringASCIICase(format, "woff-variations"_s)
        || equalLettersIgnoringASCIICase(format, "truetype-variations"_s)
        || equalLettersIgnoringASCIICase(format, "opentype-variations"_s)
#endif
        || equalLettersIgnoringASCIICase(format, "woff"_s)
        || equalLettersIgnoringASCIICase(format, "svg"_s);
}

bool FontCustomPlatformData::supportsTechnology(const FontTechnology&)
{
    // FIXME: define supported technologies for this platform (webkit.org/b/256310).
    notImplemented();
    return true;
}

std::optional<Ref<FontCustomPlatformData>> FontCustomPlatformData::tryMakeFromSerializationData(FontCustomPlatformSerializedData data, bool)
{
    RefPtr fontCustomPlatformData = FontCustomPlatformData::create(WTF::move(data.fontFaceData), data.itemInCollection);
    if (!fontCustomPlatformData)
        return std::nullopt;
    fontCustomPlatformData->m_renderingResourceIdentifier = data.renderingResourceIdentifier;
    return fontCustomPlatformData.releaseNonNull();
}

FontCustomPlatformSerializedData FontCustomPlatformData::serializedData() const
{
    return FontCustomPlatformSerializedData { creationData.fontFaceData, creationData.itemInCollection, m_renderingResourceIdentifier };
}

sk_sp<SkTypeface> FontCustomPlatformData::retrieveOrAddCachedTypeface(const Vector<SkFontArguments::VariationPosition::Coordinate>& variationsToBeApplied, const Vector<SkFontArguments::Palette::Override>& paletteOverrides)
{
    WTF::Hasher variationHasher;
    for (auto& coordinate : variationsToBeApplied) {
        WTF::add(variationHasher, coordinate.axis);
        WTF::add(variationHasher, coordinate.value);
    }
    for (auto& paletteOverride : paletteOverrides) {
        WTF::add(variationHasher, paletteOverride.index);
        WTF::add(variationHasher, paletteOverride.color);
    }
    constexpr size_t variationTypefacesCacheMaximumSize = 8;
    if (m_variationTypefacesCache.size() >= variationTypefacesCacheMaximumSize)
        m_variationTypefacesCache.remove(m_variationTypefacesCache.random());
    auto addResult = m_variationTypefacesCache.ensure(variationHasher.hash(), [&]() -> sk_sp<SkTypeface> {
        SkFontArguments fontArgs;
        fontArgs.setVariationDesignPosition({ variationsToBeApplied.span().data(), static_cast<int>(variationsToBeApplied.size()) });
        fontArgs.setPalette({ 0, paletteOverrides.span().data(), static_cast<int>(paletteOverrides.size()) });
        if (auto variationTypeface = m_typeface->makeClone(fontArgs))
            return variationTypeface;
        return m_typeface;
    });
    if (addResult.iterator->value)
        return addResult.iterator->value;
    return m_typeface;
}

void FontCustomPlatformData::clearVariationTypefacesCache() const
{
    m_variationTypefacesCache.clear();
}

void FontCustomPlatformData::clearUnusedVariationTypefacesCacheEntries() const
{
    m_variationTypefacesCache.removeIf([](const auto& entry) {
        return entry.value->unique();
    });
}

}
