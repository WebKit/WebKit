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

#include "Color.h"
#include "ColorInterpolationMethod.h"
#include "FontPalette.h"
#include "OpenTypeCPAL.h"
#include <span>
#include <wtf/Vector.h>

namespace WebCore {

struct FontPaletteMix {
    WTF_DEPRECATED_MAKE_STRUCT_FAST_ALLOCATED(FontPaletteMix);

    struct Component {
        FontPalette palette;
        double percentage;

        bool operator==(const Component&) const = default;
    };

    ColorInterpolationMethod colorInterpolationMethod;
    Vector<Component> components;
    double alphaMultiplier { 1 };

    bool operator==(const FontPaletteMix&) const = default;
};

// Overload of operator== for UniqueRef<FontPaletteMix> to make FontPalette::Kind's operator== work.
inline bool operator==(const UniqueRef<FontPaletteMix>& a, const UniqueRef<FontPaletteMix>& b)
{
    return arePointingToEqualData(a, b);
}

Vector<Color> colorsForPalette(const OpenTypeCPAL&, const FontPalette&);
Vector<Color> mixedPaletteColors(const FontPaletteMix&, const OpenTypeCPAL&);

void add(Hasher&, const FontPaletteMix::Component&);
void add(Hasher&, const FontPaletteMix&);

} // namespace WebCore
