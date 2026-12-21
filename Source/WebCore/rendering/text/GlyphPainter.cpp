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
#include "GlyphPainter.h"

#include "DisplayList.h"
#include "DisplayListRecorderImpl.h"
#include "FontCascade.h"
#include "FontInlines.h"
#include "GlyphBuffer.h"
#include "GlyphPage.h"
#include "GraphicsContext.h"
#include "TextRun.h"

namespace WebCore {

NODELETE static bool shouldDrawIfLoading(const Font& font, FontCascadeCustomFontNotReadyAction customFontNotReadyAction)
{
    // Don't draw anything while we are using custom fonts that are in the process of loading,
    // except if the 'customFontNotReadyAction' argument is set to UseFallbackIfFontNotReady
    // (in which case "font" will be a fallback font).
    return !font.isInterstitial() || font.visibility() == Font::Visibility::Visible || customFontNotReadyAction == FontCascadeCustomFontNotReadyAction::UseFallbackIfFontNotReady;
}

// This function assumes the GlyphBuffer's initial advance has already been incorporated into the start point.
void GlyphPainter::drawGlyphBuffer(GraphicsContext& context, const FontCascade& font, const GlyphBuffer& glyphBuffer, FloatPoint& point, FontCascadeCustomFontNotReadyAction customFontNotReadyAction)
{
    ASSERT(glyphBuffer.isFlattened());
    Ref fontData = glyphBuffer.fontAt(0);
    FloatPoint startPoint = point;
    float nextX = startPoint.x() + WebCore::width(glyphBuffer.advanceAt(0));
    float nextY = startPoint.y() + height(glyphBuffer.advanceAt(0));
    unsigned lastFrom = 0;
    unsigned nextGlyph = 1;
    while (nextGlyph < glyphBuffer.size()) {
        Ref nextFontData = glyphBuffer.fontAt(nextGlyph);

        if (nextFontData != fontData) {
            if (shouldDrawIfLoading(fontData.get(), customFontNotReadyAction)) {
                size_t glyphCount = nextGlyph - lastFrom;
                context.drawGlyphs(fontData.get(), glyphBuffer.glyphs(lastFrom, glyphCount), glyphBuffer.advances(lastFrom, glyphCount), startPoint, font.fontDescription().usedFontSmoothing());
            }
            lastFrom = nextGlyph;
            fontData = WTF::move(nextFontData);
            startPoint.setX(nextX);
            startPoint.setY(nextY);
        }
        nextX += WebCore::width(glyphBuffer.advanceAt(nextGlyph));
        nextY += height(glyphBuffer.advanceAt(nextGlyph));
        nextGlyph++;
    }

    if (shouldDrawIfLoading(fontData.get(), customFontNotReadyAction)) {
        size_t glyphCount = nextGlyph - lastFrom;
        context.drawGlyphs(fontData.get(), glyphBuffer.glyphs(lastFrom, glyphCount), glyphBuffer.advances(lastFrom, glyphCount), startPoint, font.fontDescription().usedFontSmoothing());
    }
    point.setX(nextX);
}

static float offsetToMiddleOfGlyph(const Font& fontData, Glyph glyph)
{
    if (fontData.platformData().orientation() == FontOrientation::Horizontal) {
        FloatRect bounds = fontData.boundsForGlyph(glyph);
        return bounds.x() + bounds.width() / 2;
    }
    // FIXME: Use glyph bounds once they make sense for vertical fonts.
    return fontData.widthForGlyph(glyph) / 2;
}

static float offsetToMiddleOfGlyphAtIndex(const GlyphBuffer& glyphBuffer, unsigned i)
{
    return offsetToMiddleOfGlyph(protect(glyphBuffer.fontAt(i)), glyphBuffer.glyphAt(i));
}

void GlyphPainter::drawEmphasisMarks(GraphicsContext& context, const FontCascade& font, const GlyphBuffer& glyphBuffer, const AtomString& mark, const FloatPoint& point)
{
    ASSERT(glyphBuffer.isFlattened());
    std::optional<GlyphData> markGlyphData = font.getEmphasisMarkGlyphData(mark);
    if (!markGlyphData)
        return;

    RefPtr markFontData = markGlyphData.value().font;
    ASSERT(markFontData);
    if (!markFontData)
        return;

    Glyph markGlyph = markGlyphData.value().glyph;
    Glyph spaceGlyph = markFontData->spaceGlyph();

    // FIXME: This needs to take the initial advance into account.
    // The problem might actually be harder for complex text, though.
    // Putting a mark over every glyph probably isn't great in complex scripts.
    float middleOfLastGlyph = offsetToMiddleOfGlyphAtIndex(glyphBuffer, 0);
    FloatPoint startPoint(point.x() + middleOfLastGlyph - offsetToMiddleOfGlyph(*markFontData, markGlyph), point.y());

    GlyphBuffer markBuffer;
    auto glyphForMarker = [&](unsigned index) {
        auto glyph = glyphBuffer.glyphAt(index);
        return (glyph && glyph != deletedGlyph) ? markGlyph : spaceGlyph;
    };

    for (unsigned i = 0; i + 1 < glyphBuffer.size(); ++i) {
        float middleOfNextGlyph = offsetToMiddleOfGlyphAtIndex(glyphBuffer, i + 1);
        float advance = WebCore::width(glyphBuffer.advanceAt(i)) - middleOfLastGlyph + middleOfNextGlyph;
        markBuffer.add(glyphForMarker(i), *markFontData, advance);
        middleOfLastGlyph = middleOfNextGlyph;
    }
    markBuffer.add(glyphForMarker(glyphBuffer.size() - 1), *markFontData, 0);

    drawGlyphBuffer(context, font, markBuffer, startPoint, FontCascadeCustomFontNotReadyAction::DoNotPaintIfFontNotReady);
}

FloatSize GlyphPainter::drawText(GraphicsContext& context, const FontCascade& font, const TextRun& run, const FloatPoint& point, unsigned from, std::optional<unsigned> to, FontCascadeCustomFontNotReadyAction customFontNotReadyAction)
{
    if (!context.drawsText())
        return { };

    unsigned destination = to.value_or(run.length());
    auto glyphBuffer = font.layoutText(font.codePath(run, from, to), run, from, destination).glyphBuffer;
    glyphBuffer.flatten();

    context.willDrawGlyphsForText(run.text(), glyphBuffer, from, destination, customFontNotReadyAction == FontCascadeCustomFontNotReadyAction::UseFallbackIfFontNotReady);

    if (glyphBuffer.isEmpty())
        return FloatSize();

    FloatPoint startPoint = point + WebCore::size(glyphBuffer.initialAdvance());
    drawGlyphBuffer(context, font, glyphBuffer, startPoint, customFontNotReadyAction);
    return startPoint - point;
}

void GlyphPainter::drawBidiText(GraphicsContext& context, const FontCascade& font, const TextRun& run, const FloatPoint& point, FontCascadeCustomFontNotReadyAction customFontNotReadyAction)
{
    auto currentPoint = point;
    for (auto& subrun : run.visuallyOrderedSubruns())
        currentPoint.move(drawText(context, font, subrun, currentPoint, 0, std::nullopt, customFontNotReadyAction));
}

void GlyphPainter::drawEmphasisMarks(GraphicsContext& context, const FontCascade& font, const TextRun& run, const AtomString& mark, const FloatPoint& point, unsigned from, std::optional<unsigned> to)
{
    if (context.paintingDisabled() || font.isLoadingCustomFonts())
        return;

    unsigned destination = to.value_or(run.length());

    auto glyphBuffer = font.layoutText(font.codePath(run, from, to), run, from, destination, ForTextEmphasis::Yes).glyphBuffer;
    glyphBuffer.flatten();

    if (glyphBuffer.isEmpty())
        return;

    FloatPoint startPoint = point + WebCore::size(glyphBuffer.initialAdvance());
    drawEmphasisMarks(context, font, glyphBuffer, mark, startPoint);
}

RefPtr<const DisplayList::DisplayList> GlyphPainter::displayListForTextRun(GraphicsContext& context, const FontCascade& font, const TextRun& run, FontCascadeCustomFontNotReadyAction customFontNotReadyAction)
{
    ASSERT(!context.paintingDisabled());

    auto glyphBuffer = font.layoutText(font.codePath(run), run, 0, run.length()).glyphBuffer;
    glyphBuffer.flatten();

    return displayListForGlyphBuffer(context, font, glyphBuffer, customFontNotReadyAction);
}

RefPtr<const DisplayList::DisplayList> GlyphPainter::displayListForGlyphBuffer(GraphicsContext& context, const FontCascade& font, const GlyphBuffer& glyphBuffer, FontCascadeCustomFontNotReadyAction customFontNotReadyAction)
{
    ASSERT(!context.paintingDisabled());

    if (glyphBuffer.isEmpty())
        return nullptr;

    auto drawGlyphsMode = DisplayList::Recorder::drawGlyphsModeForGlyphDisplayList(context);

    Ref recordingContext = DisplayList::RecorderImpl::create(context.state().clone(GraphicsContextState::Purpose::Initial), { },
        context.getCTM(GraphicsContext::DefinitelyIncludeDeviceScale), context.colorSpace(), drawGlyphsMode);

    FloatPoint startPoint = toFloatPoint(WebCore::size(glyphBuffer.initialAdvance()));
    drawGlyphBuffer(recordingContext, font, glyphBuffer, startPoint, customFontNotReadyAction);

    return recordingContext->takeDisplayList();
}

} // namespace WebCore
