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

#pragma once

#include <WebCore/FloatPoint.h>
#include <WebCore/FloatSize.h>
#include <WebCore/Glyph.h>
#include <WebCore/TextFlags.h>
#include <WebCore/WritingMode.h>
#include <wtf/ForbidHeapAllocation.h>
#include <wtf/RefPtr.h>
#include <wtf/Vector.h>

namespace WebCore {

class Font;
class FontDescription;
class FontPlatformData;

// A cluster that font selection matched by its canonically equivalent precomposed character, and the character to shape it from.
struct PrecomposedCluster {
    unsigned start;
    unsigned end;
    char32_t character;
};

struct ShapedGlyphRun {
    RefPtr<const Font> font;
    Vector<Glyph, 64> glyphs;
    Vector<FloatSize, 64> advances;
    Vector<FloatPoint, 64> origins;
    Vector<unsigned, 64> stringIndices;
    FloatSize initialAdvance;
    unsigned stringBegin { 0 };
    unsigned stringEnd { 0 };
    bool isLTR { true };
};

class TextShaper {
    WTF_FORBID_HEAP_ALLOCATION;
public:
    struct Parameters {
        TextDirection direction { TextDirection::LTR };
        bool directionalOverride { false };
        bool mayUseNaturalWritingDirection { false };
        bool enableKerning { false };
    };

    class SubstitutedFont {
    public:
        virtual bool isLastResort() const = 0;
        virtual bool isSameFont(const FontPlatformData&) const = 0;
        virtual FontPlatformData platformData() const = 0;

    protected:
        ~SubstitutedFont() = default;
    };

    class Client {
    public:
        virtual ShapedGlyphRun& createRun() = 0;
        virtual void didShapeRun(ShapedGlyphRun&, const SubstitutedFont*) = 0;

    protected:
        ~Client() = default;
    };

    TextShaper(const FontDescription& fontDescription, const Parameters& parameters)
        : m_fontDescription(fontDescription)
        , m_parameters(parameters)
    {
    }

    void shape(const Font&, std::span<const char16_t> characters, bool allowsPlatformFontFallback, std::span<const PrecomposedCluster>, Client&) const;

private:
    const FontDescription& m_fontDescription;
    Parameters m_parameters;
};

} // namespace WebCore
