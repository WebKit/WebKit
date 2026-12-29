/*
 * Copyright (C) 2022 Apple Inc. All rights reserved.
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
#include "FontFeatureValues.h"

#include "StyleFontVariantAlternates.h"
#include <wtf/Borrow.h>
#include <wtf/text/TextStream.h>

namespace WebCore {

void FontFeatureValues::updateOrInsert(const FontFeatureValues& other)
{
    if (this == &other)
        return;

    auto updateOrInsertTags = [](auto& into, const auto& tags) {
        for (const auto& tag : tags)
            into.set(tag.key, tag.value);
    };
    updateOrInsertTags(m_styleset, other.styleset());
    updateOrInsertTags(m_stylistic, other.stylistic());
    updateOrInsertTags(m_characterVariant, other.characterVariant());
    updateOrInsertTags(m_swash, other.swash());
    updateOrInsertTags(m_ornaments, other.ornaments());
    updateOrInsertTags(m_annotation, other.annotation());
}

void FontFeatureValues::updateOrInsertForType(FontFeatureValuesType type, const Vector<FontFeatureValuesTag>& tags)
{
    auto updateOrInsertTags = [](auto& into, const Vector<FontFeatureValuesTag>& tags) {
        for (const FontFeatureValuesTag& tag : borrow(tags))
            into.set(tag.first, tag.second);
    };
    switch (type) {
    case FontFeatureValuesType::Styleset:
        updateOrInsertTags(m_styleset, tags);
        break;
    case FontFeatureValuesType::Stylistic:
        updateOrInsertTags(m_stylistic, tags);
        break;
    case FontFeatureValuesType::CharacterVariant:
        updateOrInsertTags(m_characterVariant, tags);
        break;
    case FontFeatureValuesType::Swash:
        updateOrInsertTags(m_swash, tags);
        break;
    case FontFeatureValuesType::Ornaments:
        updateOrInsertTags(m_ornaments, tags);
        break;
    case FontFeatureValuesType::Annotation:
        updateOrInsertTags(m_annotation, tags);
        break;
    }

}

FontFeatureSettings FontFeatureValues::featuresForAlternates(const Style::FontVariantAlternates& alternates) const
{
    FontFeatureSettings features;
    if (alternates.isNormal())
        return features;

    auto lookupTags = [](const Style::CustomIdent& name, const auto& tags) -> std::span<const unsigned> {
        auto found = tags.find(name.value);
        if (found == tags.end())
            return { };

        return found->value.span();
    };

    auto addFeatureTagWithValue = [&](const auto& function, const auto& tags, const FontTag& codename) {
        if (!function)
            return;

        for (unsigned value : lookupTags(function->parameters, tags)) {
            if (value < 1 || value > 99)
                continue;

            features.insert(FontFeature { codename, static_cast<int>(value) });
        }
    };

    // https://www.w3.org/TR/css-fonts-4/#multi-value-features
    auto makeTag = [](unsigned value, std::array<char, 2> codename) {
        char rightDigit = '0' + (value % 10);
        char leftDigit = '0' + (value / 10);
        return FontTag { codename[0], codename[1], leftDigit, rightDigit };
    };

    // For styleset and character-variant, the tag name itself is the actual conveyor of information.
    auto addFeatureTags = [&](const auto& function, const auto& tags, std::array<char, 2> codename) {
        if (!function)
            return;

        for (const auto& name : function->parameters) {
            for (unsigned value : lookupTags(name, tags)) {
                if (value < 1 || value > 99)
                    continue;

                features.insert(FontFeature { makeTag(value, codename), 1 });
            }
        }
    };

    const auto& values = alternates.values();
    addFeatureTags(values.styleset, m_styleset, { 's', 's' });
    addFeatureTags(values.characterVariant, m_characterVariant, { 'c', 'v' });
    addFeatureTagWithValue(values.stylistic, m_stylistic, fontFeatureTag("salt"));

    // "swash" feature sets 2 flags.
    addFeatureTagWithValue(values.swash, m_swash, fontFeatureTag("swsh"));
    addFeatureTagWithValue(values.swash, m_swash, fontFeatureTag("cswh"));

    addFeatureTagWithValue(values.ornaments, m_ornaments, fontFeatureTag("ornm"));
    addFeatureTagWithValue(values.annotation, m_annotation, fontFeatureTag("nalt"));

    return features;
}

WTF::TextStream& operator<<(WTF::TextStream& ts, const FontFeatureValues& fontFeatureValues)
{
    auto printTags = [&ts](const auto& name, const auto& tags) {
        if (tags.isEmpty())
            return;

        ts << '{' << name << ": "_s;
        for (const auto& tag : tags)
            ts << '{' << tag.key << ':' << tag.value << "} "_s;
        ts << '}';
    };
    printTags("styleset", fontFeatureValues.m_styleset);
    printTags("stylistic", fontFeatureValues.m_stylistic);
    printTags("characterVariant", fontFeatureValues.m_characterVariant);
    printTags("swash", fontFeatureValues.m_swash);
    printTags("ornaments", fontFeatureValues.m_ornaments);
    printTags("annotation", fontFeatureValues.m_annotation);
    return ts;
}

} // namespace WebCore
