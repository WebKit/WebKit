/*
 * Copyright (C) 2022-2026 Apple Inc. All rights reserved.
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
#include "FontFeatureResolution.h"

#include "FontCascadeDescription.h"

namespace WebCore {

static void applyFontVariantFeatures(FontFeatureSettings& features, const FontCascadeDescription& description)
{
    switch (description.variantCommonLigatures()) {
    case FontVariantLigatures::Normal:
        break;
    case FontVariantLigatures::Yes:
        features.insert({ fontFeatureTag("liga"), 1 });
        features.insert({ fontFeatureTag("clig"), 1 });
        break;
    case FontVariantLigatures::No:
        features.insert({ fontFeatureTag("liga"), 0 });
        features.insert({ fontFeatureTag("clig"), 0 });
        break;
    }

    switch (description.variantDiscretionaryLigatures()) {
    case FontVariantLigatures::Normal:
        break;
    case FontVariantLigatures::Yes:
        features.insert({ fontFeatureTag("dlig"), 1 });
        break;
    case FontVariantLigatures::No:
        features.insert({ fontFeatureTag("dlig"), 0 });
        break;
    }

    switch (description.variantHistoricalLigatures()) {
    case FontVariantLigatures::Normal:
        break;
    case FontVariantLigatures::Yes:
        features.insert({ fontFeatureTag("hlig"), 1 });
        break;
    case FontVariantLigatures::No:
        features.insert({ fontFeatureTag("hlig"), 0 });
        break;
    }

    switch (description.variantContextualAlternates()) {
    case FontVariantLigatures::Normal:
        break;
    case FontVariantLigatures::Yes:
        features.insert({ fontFeatureTag("calt"), 1 });
        break;
    case FontVariantLigatures::No:
        features.insert({ fontFeatureTag("calt"), 0 });
        break;
    }

    switch (description.variantPosition()) {
    case FontVariantPosition::Normal:
        break;
    case FontVariantPosition::Subscript:
        features.insert({ fontFeatureTag("subs"), 1 });
        break;
    case FontVariantPosition::Superscript:
        features.insert({ fontFeatureTag("sups"), 1 });
        break;
    }

    switch (description.variantCaps()) {
    case FontVariantCaps::Normal:
        break;
    case FontVariantCaps::AllSmall:
        features.insert({ fontFeatureTag("c2sc"), 1 });
        [[fallthrough]];
    case FontVariantCaps::Small:
        features.insert({ fontFeatureTag("smcp"), 1 });
        break;
    case FontVariantCaps::AllPetite:
        features.insert({ fontFeatureTag("c2pc"), 1 });
        [[fallthrough]];
    case FontVariantCaps::Petite:
        features.insert({ fontFeatureTag("pcap"), 1 });
        break;
    case FontVariantCaps::Unicase:
        features.insert({ fontFeatureTag("unic"), 1 });
        break;
    case FontVariantCaps::Titling:
        features.insert({ fontFeatureTag("titl"), 1 });
        break;
    }

    switch (description.variantNumericFigure()) {
    case FontVariantNumericFigure::Normal:
        break;
    case FontVariantNumericFigure::LiningNumbers:
        features.insert({ fontFeatureTag("lnum"), 1 });
        break;
    case FontVariantNumericFigure::OldStyleNumbers:
        features.insert({ fontFeatureTag("onum"), 1 });
        break;
    }

    switch (description.variantNumericSpacing()) {
    case FontVariantNumericSpacing::Normal:
        break;
    case FontVariantNumericSpacing::ProportionalNumbers:
        features.insert({ fontFeatureTag("pnum"), 1 });
        break;
    case FontVariantNumericSpacing::TabularNumbers:
        features.insert({ fontFeatureTag("tnum"), 1 });
        break;
    }

    switch (description.variantNumericFraction()) {
    case FontVariantNumericFraction::Normal:
        break;
    case FontVariantNumericFraction::DiagonalFractions:
        features.insert({ fontFeatureTag("frac"), 1 });
        break;
    case FontVariantNumericFraction::StackedFractions:
        features.insert({ fontFeatureTag("afrc"), 1 });
        break;
    }

    switch (description.variantNumericOrdinal()) {
    case FontVariantNumericOrdinal::Normal:
        break;
    case FontVariantNumericOrdinal::Yes:
        features.insert({ fontFeatureTag("ordn"), 1 });
        break;
    }

    switch (description.variantNumericSlashedZero()) {
    case FontVariantNumericSlashedZero::Normal:
        break;
    case FontVariantNumericSlashedZero::Yes:
        features.insert({ fontFeatureTag("zero"), 1 });
        break;
    }

    // The other values of font-variant-alternates are names, which depend on the font family. CSSFontSelector looks them up.
    if (!description.variantAlternates().isNormal() && description.variantAlternates().values().historicalForms)
        features.insert({ fontFeatureTag("hist"), 1 });

    switch (description.variantEastAsianVariant()) {
    case FontVariantEastAsianVariant::Normal:
        break;
    case FontVariantEastAsianVariant::Jis78:
        features.insert({ fontFeatureTag("jp78"), 1 });
        break;
    case FontVariantEastAsianVariant::Jis83:
        features.insert({ fontFeatureTag("jp83"), 1 });
        break;
    case FontVariantEastAsianVariant::Jis90:
        features.insert({ fontFeatureTag("jp90"), 1 });
        break;
    case FontVariantEastAsianVariant::Jis04:
        features.insert({ fontFeatureTag("jp04"), 1 });
        break;
    case FontVariantEastAsianVariant::Simplified:
        features.insert({ fontFeatureTag("smpl"), 1 });
        break;
    case FontVariantEastAsianVariant::Traditional:
        features.insert({ fontFeatureTag("trad"), 1 });
        break;
    }

    switch (description.variantEastAsianWidth()) {
    case FontVariantEastAsianWidth::Normal:
        break;
    case FontVariantEastAsianWidth::Full:
        features.insert({ fontFeatureTag("fwid"), 1 });
        break;
    case FontVariantEastAsianWidth::Proportional:
        features.insert({ fontFeatureTag("pwid"), 1 });
        break;
    }

    switch (description.variantEastAsianRuby()) {
    case FontVariantEastAsianRuby::Normal:
        break;
    case FontVariantEastAsianRuby::Yes:
        features.insert({ fontFeatureTag("ruby"), 1 });
        break;
    }
}

static void applyTextRenderingAndLetterSpacingFeatures(FontFeatureSettings& features, const FontCascadeDescription& description)
{
#if ENABLE(TEXT_RENDERING_AND_LETTER_SPACING_FONT_FEATURES)
    if (description.textRenderingMode() == TextRenderingMode::OptimizeSpeed) {
#if ENABLE(TEXT_RENDERING_OVERRIDES_FONT_VARIANT_LIGATURES)
        features.insert({ fontFeatureTag("liga"), 0 });
        features.insert({ fontFeatureTag("clig"), 0 });
        features.insert({ fontFeatureTag("dlig"), 0 });
        features.insert({ fontFeatureTag("hlig"), 0 });
        features.insert({ fontFeatureTag("calt"), 0 });
#else
        if (description.variantCommonLigatures() == FontVariantLigatures::Normal) {
            features.insert({ fontFeatureTag("liga"), 0 });
            features.insert({ fontFeatureTag("clig"), 0 });
        }
        if (description.variantContextualAlternates() == FontVariantLigatures::Normal)
            features.insert({ fontFeatureTag("calt"), 0 });
#endif
    }

    if (description.shouldDisableLigaturesForSpacing()) {
        features.insert({ fontFeatureTag("liga"), 0 });
        features.insert({ fontFeatureTag("clig"), 0 });
        features.insert({ fontFeatureTag("dlig"), 0 });
        features.insert({ fontFeatureTag("hlig"), 0 });
#if ENABLE(LETTER_SPACING_DISABLES_CONTEXTUAL_ALTERNATES)
        features.insert({ fontFeatureTag("calt"), 0 });
#endif
    }
#else
    UNUSED_PARAM(features);
    UNUSED_PARAM(description);
#endif
}

FontFeatureSettings resolveFontFeatures(const FontCascadeDescription& description)
{
    FontFeatureSettings features;
    applyFontVariantFeatures(features, description);
    applyTextRenderingAndLetterSpacingFeatures(features, description);

    for (auto feature : description.featureSettings())
        features.insert(WTF::move(feature));

    return features;
}

} // namespace WebCore
