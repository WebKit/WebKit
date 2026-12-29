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
    switch (description.variantLigatures().common()) {
    case Style::FontVariantLigatures::Value::Normal:
        break;
    case Style::FontVariantLigatures::Value::Yes:
        features.insert({ fontFeatureTag("liga"), 1 });
        features.insert({ fontFeatureTag("clig"), 1 });
        break;
    case Style::FontVariantLigatures::Value::No:
        features.insert({ fontFeatureTag("liga"), 0 });
        features.insert({ fontFeatureTag("clig"), 0 });
        break;
    }

    switch (description.variantLigatures().discretionary()) {
    case Style::FontVariantLigatures::Value::Normal:
        break;
    case Style::FontVariantLigatures::Value::Yes:
        features.insert({ fontFeatureTag("dlig"), 1 });
        break;
    case Style::FontVariantLigatures::Value::No:
        features.insert({ fontFeatureTag("dlig"), 0 });
        break;
    }

    switch (description.variantLigatures().historical()) {
    case Style::FontVariantLigatures::Value::Normal:
        break;
    case Style::FontVariantLigatures::Value::Yes:
        features.insert({ fontFeatureTag("hlig"), 1 });
        break;
    case Style::FontVariantLigatures::Value::No:
        features.insert({ fontFeatureTag("hlig"), 0 });
        break;
    }

    switch (description.variantLigatures().contextual()) {
    case Style::FontVariantLigatures::Value::Normal:
        break;
    case Style::FontVariantLigatures::Value::Yes:
        features.insert({ fontFeatureTag("calt"), 1 });
        break;
    case Style::FontVariantLigatures::Value::No:
        features.insert({ fontFeatureTag("calt"), 0 });
        break;
    }

    switch (description.variantPosition()) {
    case Style::FontVariantPosition::Normal:
        break;
    case Style::FontVariantPosition::Subscript:
        features.insert({ fontFeatureTag("subs"), 1 });
        break;
    case Style::FontVariantPosition::Superscript:
        features.insert({ fontFeatureTag("sups"), 1 });
        break;
    }

    switch (description.variantCaps()) {
    case Style::FontVariantCaps::Normal:
        break;
    case Style::FontVariantCaps::AllSmall:
        features.insert({ fontFeatureTag("c2sc"), 1 });
        [[fallthrough]];
    case Style::FontVariantCaps::Small:
        features.insert({ fontFeatureTag("smcp"), 1 });
        break;
    case Style::FontVariantCaps::AllPetite:
        features.insert({ fontFeatureTag("c2pc"), 1 });
        [[fallthrough]];
    case Style::FontVariantCaps::Petite:
        features.insert({ fontFeatureTag("pcap"), 1 });
        break;
    case Style::FontVariantCaps::Unicase:
        features.insert({ fontFeatureTag("unic"), 1 });
        break;
    case Style::FontVariantCaps::Titling:
        features.insert({ fontFeatureTag("titl"), 1 });
        break;
    }

    switch (description.variantNumeric().figure()) {
    case Style::FontVariantNumeric::Figure::Normal:
        break;
    case Style::FontVariantNumeric::Figure::LiningNumbers:
        features.insert({ fontFeatureTag("lnum"), 1 });
        break;
    case Style::FontVariantNumeric::Figure::OldStyleNumbers:
        features.insert({ fontFeatureTag("onum"), 1 });
        break;
    }

    switch (description.variantNumeric().spacing()) {
    case Style::FontVariantNumeric::Spacing::Normal:
        break;
    case Style::FontVariantNumeric::Spacing::ProportionalNumbers:
        features.insert({ fontFeatureTag("pnum"), 1 });
        break;
    case Style::FontVariantNumeric::Spacing::TabularNumbers:
        features.insert({ fontFeatureTag("tnum"), 1 });
        break;
    }

    switch (description.variantNumeric().fraction()) {
    case Style::FontVariantNumeric::Fraction::Normal:
        break;
    case Style::FontVariantNumeric::Fraction::DiagonalFractions:
        features.insert({ fontFeatureTag("frac"), 1 });
        break;
    case Style::FontVariantNumeric::Fraction::StackedFractions:
        features.insert({ fontFeatureTag("afrc"), 1 });
        break;
    }

    switch (description.variantNumeric().ordinal()) {
    case Style::FontVariantNumeric::Ordinal::Normal:
        break;
    case Style::FontVariantNumeric::Ordinal::Yes:
        features.insert({ fontFeatureTag("ordn"), 1 });
        break;
    }

    switch (description.variantNumeric().slashedZero()) {
    case Style::FontVariantNumeric::SlashedZero::Normal:
        break;
    case Style::FontVariantNumeric::SlashedZero::Yes:
        features.insert({ fontFeatureTag("zero"), 1 });
        break;
    }

    // The other values of font-variant-alternates are names, which depend on the font family. CSSFontSelector looks them up.
    if (!description.variantAlternates().isNormal() && description.variantAlternates().values().historicalForms)
        features.insert({ fontFeatureTag("hist"), 1 });

    if (auto eastAsian = description.variantEastAsian().tryValue()) {
        switch (eastAsian->variant) {
        case Style::FontVariantEastAsianValues::Variant::Normal:
            break;
        case Style::FontVariantEastAsianValues::Variant::Jis78:
            features.insert({ fontFeatureTag("jp78"), 1 });
            break;
        case Style::FontVariantEastAsianValues::Variant::Jis83:
            features.insert({ fontFeatureTag("jp83"), 1 });
            break;
        case Style::FontVariantEastAsianValues::Variant::Jis90:
            features.insert({ fontFeatureTag("jp90"), 1 });
            break;
        case Style::FontVariantEastAsianValues::Variant::Jis04:
            features.insert({ fontFeatureTag("jp04"), 1 });
            break;
        case Style::FontVariantEastAsianValues::Variant::Simplified:
            features.insert({ fontFeatureTag("smpl"), 1 });
            break;
        case Style::FontVariantEastAsianValues::Variant::Traditional:
            features.insert({ fontFeatureTag("trad"), 1 });
            break;
        }

        switch (eastAsian->width) {
        case Style::FontVariantEastAsianValues::Width::Normal:
            break;
        case Style::FontVariantEastAsianValues::Width::Full:
            features.insert({ fontFeatureTag("fwid"), 1 });
            break;
        case Style::FontVariantEastAsianValues::Width::Proportional:
            features.insert({ fontFeatureTag("pwid"), 1 });
            break;
        }

        switch (eastAsian->ruby) {
        case Style::FontVariantEastAsianValues::Ruby::Normal:
            break;
        case Style::FontVariantEastAsianValues::Ruby::Yes:
            features.insert({ fontFeatureTag("ruby"), 1 });
            break;
        }
    }
}

static void applyTextRenderingAndLetterSpacingFeatures(FontFeatureSettings& features, const FontCascadeDescription& description)
{
    if (description.textRenderingMode() == Style::TextRendering::OptimizeSpeed) {
        features.insert({ fontFeatureTag("liga"), 0 });
        features.insert({ fontFeatureTag("clig"), 0 });
        features.insert({ fontFeatureTag("dlig"), 0 });
        features.insert({ fontFeatureTag("hlig"), 0 });
        features.insert({ fontFeatureTag("calt"), 0 });
    }

    if (description.shouldDisableLigaturesForSpacing()) {
        features.insert({ fontFeatureTag("liga"), 0 });
        features.insert({ fontFeatureTag("clig"), 0 });
        features.insert({ fontFeatureTag("dlig"), 0 });
        features.insert({ fontFeatureTag("hlig"), 0 });
    }
}

FontFeatureSettings resolveFontFeatures(const FontCascadeDescription& description)
{
    FontFeatureSettings features;
    applyFontVariantFeatures(features, description);
    applyTextRenderingAndLetterSpacingFeatures(features, description);

    for (auto feature : description.featureSettings().platform())
        features.insert(WTF::move(feature));

    return features;
}

} // namespace WebCore
