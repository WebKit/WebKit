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

#include <WebCore/FontCascadeEnums.h>
#include <optional>
#include <wtf/Forward.h>

namespace WebCore {

class FloatPoint;
class FloatSize;
class FontCascade;
class GlyphBuffer;
class GraphicsContext;
class TextRun;

namespace DisplayList {
class DisplayList;
}

class GlyphPainter {
public:
    WEBCORE_EXPORT static FloatSize drawText(GraphicsContext&, const FontCascade&, const TextRun&, const FloatPoint&, unsigned from = 0, std::optional<unsigned> to = std::nullopt, FontCascadeCustomFontNotReadyAction = FontCascadeCustomFontNotReadyAction::DoNotPaintIfFontNotReady);
    WEBCORE_EXPORT static void drawBidiText(GraphicsContext&, const FontCascade&, const TextRun&, const FloatPoint&, FontCascadeCustomFontNotReadyAction = FontCascadeCustomFontNotReadyAction::DoNotPaintIfFontNotReady);
    static void drawEmphasisMarks(GraphicsContext&, const FontCascade&, const TextRun&, const AtomString& mark, const FloatPoint&, unsigned from = 0, std::optional<unsigned> to = std::nullopt);
    static void drawGlyphBuffer(GraphicsContext&, const FontCascade&, const GlyphBuffer&, FloatPoint&, FontCascadeCustomFontNotReadyAction);

    static RefPtr<const DisplayList::DisplayList> displayListForTextRun(GraphicsContext&, const FontCascade&, const TextRun&, FontCascadeCustomFontNotReadyAction = FontCascadeCustomFontNotReadyAction::DoNotPaintIfFontNotReady);
    static RefPtr<const DisplayList::DisplayList> displayListForGlyphBuffer(GraphicsContext&, const FontCascade&, const GlyphBuffer&, FontCascadeCustomFontNotReadyAction);

private:
    static void drawEmphasisMarks(GraphicsContext&, const FontCascade&, const GlyphBuffer&, const AtomString& mark, const FloatPoint&);
};

} // namespace WebCore
