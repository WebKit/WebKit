/*
 * Copyright (C) 2021 Apple Inc. All rights reserved.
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

#include <WebCore/FontMetricsOverrides.h>
#include <WebCore/FontPaletteValues.h>
#include <WebCore/FontSelectionAlgorithm.h>
#include <WebCore/FontTaggedSettings.h>
#include <wtf/PointerComparison.h>

namespace WebCore {

enum class FontSynthesis : uint8_t {
    No,
    IfNoAxis,
    Yes,
};

struct FontSynthesisValues {
    FontSynthesis bold { FontSynthesis::No };
    FontSynthesis italic { FontSynthesis::No };

    bool operator==(const FontSynthesisValues&) const = default;
};

inline void add(Hasher& hasher, const FontSynthesisValues& values)
{
    add(hasher, values.bold, values.italic);
}

inline bool shouldSynthesize(FontSynthesis synthesis, bool hasVariationAxis)
{
    return synthesis == FontSynthesis::Yes || (synthesis == FontSynthesis::IfNoAxis && !hasVariationAxis);
}

class FontCreationContextRareData : public RefCounted<FontCreationContextRareData> {
public:
    static Ref<FontCreationContextRareData> create(FontFeatureSettings&& features, const FontPaletteValues& fontPaletteValues, float sizeAdjust, const FontMetricsOverrides& metricsOverrides)
    {
        return adoptRef(*new FontCreationContextRareData(WTF::move(features), fontPaletteValues, sizeAdjust, metricsOverrides));
    }

    const FontFeatureSettings& features() const LIFETIME_BOUND
    {
        return m_features;
    }

    float sizeAdjust() const
    {
        return m_sizeAdjust;
    }

    const FontMetricsOverrides& metricsOverrides() const LIFETIME_BOUND
    {
        return m_metricsOverrides;
    }

    const FontPaletteValues& fontPaletteValues() const LIFETIME_BOUND
    {
        return m_fontPaletteValues;
    }

    bool operator==(const FontCreationContextRareData& other) const
    {
        return m_features == other.m_features
            && m_fontPaletteValues == other.m_fontPaletteValues
            && m_sizeAdjust == other.m_sizeAdjust
            && m_metricsOverrides == other.m_metricsOverrides;
    }

private:
    FontCreationContextRareData(FontFeatureSettings&& features, const FontPaletteValues& fontPaletteValues, float sizeAdjust, const FontMetricsOverrides& metricsOverrides)
        : m_features(WTF::move(features))
        , m_fontPaletteValues(fontPaletteValues)
        , m_sizeAdjust(sizeAdjust)
        , m_metricsOverrides(metricsOverrides)
    {
    }

    FontFeatureSettings m_features;
    FontPaletteValues m_fontPaletteValues;
    float m_sizeAdjust;
    FontMetricsOverrides m_metricsOverrides;
};

class FontCreationContext {
public:
    FontCreationContext() = default;

    FontCreationContext(FontFeatureSettings&& features, const FontAxisValues& axisValues, FontSynthesisValues synthesisValues, const FontPaletteValues& fontPaletteValues, float sizeAdjust, const FontMetricsOverrides& metricsOverrides = { })
        : m_axisValues(axisValues)
        , m_synthesisValues(synthesisValues)
    {
        if (!features.isEmpty() || fontPaletteValues || sizeAdjust != 1.0 || !metricsOverrides.isNormal())
            m_rareData = FontCreationContextRareData::create(WTF::move(features), fontPaletteValues, sizeAdjust, metricsOverrides);
    }

    FontCreationContext(FontFeatureSettings&& features, const FontPaletteValues& fontPaletteValues)
    {
        if (!features.isEmpty() || fontPaletteValues)
            m_rareData = FontCreationContextRareData::create(WTF::move(features), fontPaletteValues, 1.0, { });
    }

    const FontFeatureSettings* features() const
    {
        return m_rareData ? &m_rareData->features() : nullptr;
    }

    float sizeAdjust() const
    {
        return m_rareData ? m_rareData->sizeAdjust() : 1.0;
    }

    FontMetricsOverrides metricsOverrides() const
    {
        return m_rareData ? m_rareData->metricsOverrides() : FontMetricsOverrides { };
    }

    const std::optional<FontAxisValues>& axisValues() const LIFETIME_BOUND
    {
        return m_axisValues;
    }

    FontSynthesisValues synthesisValues() const { return m_synthesisValues; }

    const FontPaletteValues* fontPaletteValues() const
    {
        return m_rareData ? &m_rareData->fontPaletteValues() : nullptr;
    }

    bool operator==(const FontCreationContext& other) const
    {
        return m_axisValues == other.m_axisValues
            && m_synthesisValues == other.m_synthesisValues
            && arePointingToEqualData(m_rareData, other.m_rareData);
    }

private:
    std::optional<FontAxisValues> m_axisValues;
    FontSynthesisValues m_synthesisValues;
    RefPtr<FontCreationContextRareData> m_rareData;
};

inline void add(Hasher& hasher, const FontCreationContext& fontCreationContext)
{
    if (fontCreationContext.features())
        add(hasher, *fontCreationContext.features());
    add(hasher, fontCreationContext.axisValues());
    add(hasher, fontCreationContext.synthesisValues());
    if (fontCreationContext.fontPaletteValues())
        add(hasher, *fontCreationContext.fontPaletteValues());
    if (fontCreationContext.sizeAdjust())
        add(hasher, fontCreationContext.sizeAdjust());
    if (!fontCreationContext.metricsOverrides().isNormal())
        add(hasher, fontCreationContext.metricsOverrides());
}

}
