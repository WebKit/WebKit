/*
 * Copyright (C) 2026 Samuel Weinig <sam@webkit.org>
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
#include "FontPaletteMix.h"

#include "ColorInterpolation.h"
#include <wtf/Borrow.h>
#include <wtf/Hasher.h>

namespace WebCore {

static Vector<Color> colorsForBasePalette(const OpenTypeCPAL& colorPalettes, std::optional<FontPaletteIndex> basePalette)
{
    if (basePalette) {
        switch (basePalette->type) {
        case FontPaletteIndex::Type::Light:
            return colorPalettes.colorsForLightBackground();
        case FontPaletteIndex::Type::Dark:
            return colorPalettes.colorsForDarkBackground();
        case FontPaletteIndex::Type::Integer:
            if (basePalette->integer < colorPalettes.numberOfPalettes())
                return colorPalettes.colors(basePalette->integer);
            break;
        }
    }
    return colorPalettes.defaultColors();
}

Vector<Color> colorsForPalette(const OpenTypeCPAL& colorPalettes, const FontPalette& palette)
{
    return palette.switchOn(
        [&](const FontPalette::Keyword& keyword) {
            switch (keyword) {
            case FontPalette::Keyword::Normal:
                break;
            case FontPalette::Keyword::Light:
                return colorsForBasePalette(colorPalettes, FontPaletteIndex { FontPaletteIndex::Type::Light });
            case FontPalette::Keyword::Dark:
                return colorsForBasePalette(colorPalettes, FontPaletteIndex { FontPaletteIndex::Type::Dark });
            }
            return colorsForBasePalette(colorPalettes, std::nullopt);
        },
        [&](const CustomFontPalette& customPalette) {
            auto colors = colorsForBasePalette(colorPalettes, customPalette.basePalette);
            for (auto& [index, color] : borrow(customPalette.overrideColors)) {
                if (index < colors.size())
                    borrow(colors)[index] = color;
            }
            return colors;
        },
        [&](const FontPaletteMix& mix) {
            return mixedPaletteColors(mix, colorPalettes);
        }
    );
}

Vector<Color> mixedPaletteColors(const FontPaletteMix& mix, const OpenTypeCPAL& colorPalettes)
{
    if (mix.components.isEmpty())
        return { };

    // https://drafts.csswg.org/css-color-5/#color-mix-result
    // The same pairwise interpolation as color-mix() is used.

    Borrow components { mix.components };
    auto result = colorsForPalette(colorPalettes, components[0].palette);
    auto accumulatedPercentage = components[0].percentage;

    for (auto& component : components->subspan(1)) {
        auto colors = colorsForPalette(colorPalettes, component.palette);

        result.shrink(std::min(result.size(), colors.size()));

        auto combinedPercentage = accumulatedPercentage + component.percentage;
        auto progressPercentage = combinedPercentage > 0 ? component.percentage / combinedPercentage : 0.5;

        Borrow borrowedResult { result };
        Borrow borrowedColors { colors };
        for (size_t entry = 0; entry < borrowedResult->size(); ++entry)
            borrowedResult[entry] = interpolateColors(mix.colorInterpolationMethod, borrowedResult[entry], 1.0 - progressPercentage, borrowedColors[entry], progressPercentage);

        accumulatedPercentage = combinedPercentage;
    }

    if (mix.alphaMultiplier != 1) {
        for (auto& color : borrow(result))
            color = color.colorWithUnresolvedAlphaMultipliedBy(mix.alphaMultiplier);
    }

    return result;
}

void add(Hasher& hasher, const FontPaletteMix::Component& component)
{
    add(hasher, component.palette, component.percentage);
}

void add(Hasher& hasher, const FontPaletteMix& mix)
{
    add(hasher, mix.colorInterpolationMethod, mix.components, mix.alphaMultiplier);
}

} // namespace WebCore
