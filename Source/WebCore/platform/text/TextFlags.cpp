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
#include "TextFlags.h"

#include "TextSpacing.h"
#include <wtf/Borrow.h>
#include <wtf/text/TextStream.h>

namespace WebCore {

WTF::TextStream& operator<<(WTF::TextStream& ts, TextRenderingMode mode)
{
    switch (mode) {
    case TextRenderingMode::Auto: ts << "auto"_s; break;
    case TextRenderingMode::OptimizeSpeed: ts << "optimize-speed"_s; break;
    case TextRenderingMode::OptimizeLegibility: ts << "optimize-legibility"_s; break;
    case TextRenderingMode::GeometricPrecision: ts << "geometric-precision"_s; break;
    }
    return ts;
}

WTF::TextStream& operator<<(TextStream& ts, FontSmoothingMode mode)
{
    switch (mode) {
    case FontSmoothingMode::Auto: ts << "auto"_s; break;
    case FontSmoothingMode::None: ts << "none"_s; break;
    case FontSmoothingMode::Antialiased: ts << "antialiased"_s; break;
    case FontSmoothingMode::SubpixelAntialiased: ts << "subpixel-antialiased"_s; break;
    }
    return ts;
}

WTF::TextStream& operator<<(TextStream& ts, ExpansionBehavior::Behavior behavior)
{
    switch (behavior) {
    case ExpansionBehavior::Behavior::Forbid: ts << "forbid"_s; break;
    case ExpansionBehavior::Behavior::Allow: ts << "allow"_s; break;
    case ExpansionBehavior::Behavior::Force: ts << "force"_s; break;
    }
    return ts;
}

WTF::TextStream& operator<<(TextStream& ts, ExpansionBehavior expansionBehavior)
{
    ts << expansionBehavior.left;
    ts << ' ';
    ts << expansionBehavior.right;
    return ts;
}

WTF::TextStream& operator<<(TextStream& ts, Kerning kerning)
{
    switch (kerning) {
    case Kerning::Auto: ts << "auto"_s; break;
    case Kerning::Normal: ts << "normal"_s; break;
    case Kerning::NoShift: ts << "no-shift"_s; break;
    }
    return ts;
}

WTF::TextStream& operator<<(TextStream& ts, FontOpticalSizing opticalSizing)
{
    switch (opticalSizing) {
    case FontOpticalSizing::Auto: ts << "auto"_s; break;
    case FontOpticalSizing::None: ts << "none"_s; break;
    }
    return ts;
}

WTF::TextStream& operator<<(TextStream& ts, const FontVariantAlternates& alternates)
{
    if (alternates.isNormal())
        ts << "normal"_s;
    else {
        auto values = alternates.values();
        StringBuilder builder;
        auto append = [&builder]<typename ...Ts>(Ts&& ...args) {
            // Separate elements with a space.
            builder.append(builder.isEmpty() ? ""_s: " "_s, std::forward<Ts>(args)...);
        };
        // FIXME: These strings needs to be escaped.
        if (!values.stylistic.isNull())
            append("stylistic("_s, values.stylistic, ')');
        if (values.historicalForms)
            append("historical-forms"_s);
        if (!values.styleset.isEmpty())
            append("styleset("_s, interleave(borrow(values.styleset), ", "_s), ')');
        if (!values.characterVariant.isEmpty())
            append("character-variant("_s, interleave(borrow(values.characterVariant), ", "_s), ')');
        if (!values.swash.isNull())
            append("swash("_s, values.swash, ')');
        if (!values.ornaments.isNull())
            append("ornaments("_s, values.ornaments, ')');
        if (!values.annotation.isNull())
            append("annotation("_s, values.annotation, ')');
        
        ts << builder.toString();
    }
    return ts;
}

void add(Hasher& hasher, const FontVariantAlternatesValues& key)
{
    add(hasher, key.historicalForms, key.stylistic, key.styleset, key.characterVariant, key.swash, key.ornaments, key.annotation);
}

void add(Hasher& hasher, const FontVariantAlternates& key)
{
    add(hasher, !!key.m_values);
    if (!key.isNormal())
        add(hasher, key.values());
}

WTF::TextStream& operator<<(WTF::TextStream& ts, FontSynthesisLonghandValue value)
{
    switch (value) {
    case FontSynthesisLonghandValue::None: ts << "none"_s; break;
    case FontSynthesisLonghandValue::Auto: ts << "auto"_s; break;
    }
    return ts;
}

WTF::TextStream& operator<<(WTF::TextStream& ts, FontSynthesisStyleLonghandValue value)
{
    switch (value) {
    case FontSynthesisStyleLonghandValue::None: ts << "none"_s; break;
    case FontSynthesisStyleLonghandValue::Auto: ts << "auto"_s; break;
    case FontSynthesisStyleLonghandValue::ObliqueOnly: ts << "oblique-only"_s; break;
    }
    return ts;
}

WTF::TextStream& operator<<(TextStream& ts, FontVariantPosition position)
{
    switch (position) {
    case FontVariantPosition::Normal: ts << "normal"_s; break;
    case FontVariantPosition::Subscript: ts << "subscript"_s; break;
    case FontVariantPosition::Superscript: ts << "superscript"_s; break;
    }
    return ts;
}

WTF::TextStream& operator<<(TextStream& ts, FontVariantCaps caps)
{
    switch (caps) {
    case FontVariantCaps::Normal: ts << "normal"_s; break;
    case FontVariantCaps::Small: ts << "small"_s; break;
    case FontVariantCaps::AllSmall: ts << "all-small"_s; break;
    case FontVariantCaps::Petite: ts << "petite"_s; break;
    case FontVariantCaps::AllPetite: ts << "all-petite"_s; break;
    case FontVariantCaps::Unicase: ts << "unicase"_s; break;
    case FontVariantCaps::Titling: ts << "titling"_s; break;
    }
    return ts;
}

WTF::TextStream& operator<<(WTF::TextStream& ts, FontVariantEmoji emoji)
{
    switch (emoji) {
    case FontVariantEmoji::Normal: ts << "normal"_s; break;
    case FontVariantEmoji::Text: ts << "text"_s; break;
    case FontVariantEmoji::Emoji: ts << "emoji"_s; break;
    case FontVariantEmoji::Unicode: ts << "unicode"_s; break;
    }
    return ts;
}

} // namespace WebCore
