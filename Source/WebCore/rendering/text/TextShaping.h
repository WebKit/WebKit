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
 * PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY
 * OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
 * OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

#pragma once

#include <WebCore/FontCascade.h>
#include <WebCore/TextShapingDirection.h>

namespace WebCore::TextShaping {

ShapedText shape(const FontCascade&, const TextRun&, TextAnalysis, Direction, ForTextEmphasis, GlyphOverflow* = nullptr);

// The fonts other than the primary font that paint visible glyphs.
WEBCORE_EXPORT SingleThreadWeakHashSet<const Font> fallbackFonts(const FontCascade&, const TextRun&);

WEBCORE_EXPORT bool usesPlatformShaper(const FontCascade&, const TextRun&, TextAnalysis = { });

enum class CodePath : uint8_t { Simple, Complex, SimpleWithGlyphOverflow };
WEBCORE_EXPORT CodePath characterRangeCodePath(std::span<const char16_t>);
bool hasOnlySimpleCharacters(StringView);

// MARK: - Debugging

NODELETE WEBCORE_EXPORT void setAlwaysUsesPlatformShaper(bool);

} // namespace WebCore::TextShaping
