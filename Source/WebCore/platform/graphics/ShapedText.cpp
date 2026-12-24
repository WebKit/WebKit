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
#include "ShapedText.h"

#include "FontInlines.h"
#include <algorithm>
#include <wtf/TZoneMallocInlines.h>
#include <wtf/text/StringView.h>
#include <wtf/text/TextBreakIterator.h>

namespace WebCore {

WTF_MAKE_TZONE_ALLOCATED_IMPL(ShapedText);

inline float ShapedText::layoutAdvanceAt(unsigned index) const
{
    return layoutAdvancesIfDifferent.isEmpty() ? WebCore::width(glyphBuffer.advanceAt(index)) : layoutAdvancesIfDifferent[index];
}

void ShapedText::flatten()
{
    auto hasOrigin = [](auto origin) {
        return !!x(origin);
    };
    if (layoutAdvancesIfDifferent.isEmpty() && std::ranges::any_of(glyphBuffer.origins(), hasOrigin)) {
        layoutAdvancesIfDifferent = Vector<float>::map(glyphBuffer.advances(), [](auto& advance) {
            return WebCore::width(advance);
        });
    }
    glyphBuffer.flatten();
}

Vector<ShapedText::CharacterRange, 64> ShapedText::characterRangesForGlyphs() const
{
    unsigned glyphCount = glyphBuffer.size();
    auto logicalIndex = [&](unsigned i) {
        return direction == TextDirection::LTR ? i : glyphCount - 1 - i;
    };

    Vector<CharacterRange, 64> ranges(glyphCount);
    Vector<bool, 64> hasGlyph(FillWith { }, textLength, false);
    bool isMonotonic = true;
    unsigned previousStart = 0;
    for (unsigned i = 0; i < glyphCount; ++i) {
        auto start = glyphBuffer.checkedStringOffsetAt(logicalIndex(i), textLength);
        unsigned checkedStart = start ? static_cast<unsigned>(*start) : previousStart;
        ranges[logicalIndex(i)].start = checkedStart;
        if (checkedStart < textLength)
            hasGlyph[checkedStart] = true;
        if (checkedStart < previousStart)
            isMonotonic = false;
        previousStart = checkedStart;
    }

    for (unsigned i = 0; i < glyphCount; ++i) {
        auto& range = ranges[logicalIndex(i)];
        if (isMonotonic) {
            range.end = i + 1 < glyphCount ? ranges[logicalIndex(i + 1)].start : textLength;
            continue;
        }
        // The glyphs were reordered, so the next glyph might not have the next character. Look for the next character with a glyph.
        range.end = range.start + 1;
        while (range.end < textLength && !hasGlyph[range.end])
            ++range.end;
    }
    return ranges;
}

float ShapedText::widthOfCharactersBefore(unsigned offset) const
{
    // FIXME: This divides a ligature's width equally among its characters. Fonts can say where to properly divide it ("ligature carets") and we should eventually use those.
    auto ranges = characterRangesForGlyphs();
    float result = 0;
    for (unsigned i = 0; i < ranges.size(); ++i) {
        auto [start, end] = ranges[i];
        if (start >= offset)
            continue;
        float fraction = offset >= end ? 1 : static_cast<float>(offset - start) / (end - start);
        result += layoutAdvanceAt(i) * fraction;
    }
    return result;
}

Vector<float> ShapedText::cumulativeCharacterWidths() const
{
    Vector<float> result(FillWith { }, textLength + 1, 0.f);
    auto ranges = characterRangesForGlyphs();
    for (unsigned i = 0; i < ranges.size(); ++i) {
        auto [start, end] = ranges[i];
        if (start >= textLength)
            continue;
        end = std::max(end, start + 1);
        for (unsigned offset = start; offset < end; ++offset)
            result[offset + 1] += layoutAdvanceAt(i) / (end - start);
    }
    for (unsigned offset = 0; offset < textLength; ++offset)
        result[offset + 1] += result[offset];
    return result;
}

ShapedText ShapedText::subrange(unsigned startOffset, unsigned length) const
{
    auto endOffset = startOffset + length;

    ShapedText result;
    auto ranges = characterRangesForGlyphs();
    auto skippedAdvance = size(glyphBuffer.initialAdvance());
    for (unsigned i = 0; i < glyphBuffer.size(); ++i) {
        if (ranges[i].start < startOffset || ranges[i].start >= endOffset) {
            skippedAdvance += size(glyphBuffer.advanceAt(i));
            continue;
        }
        if (result.glyphBuffer.isEmpty())
            result.glyphBuffer.setInitialAdvance(makeGlyphBufferAdvance(skippedAdvance));
        else
            result.glyphBuffer.expandAdvance(result.glyphBuffer.size() - 1, makeGlyphBufferAdvance(skippedAdvance));
        skippedAdvance = { };
        result.glyphBuffer.add(glyphBuffer.glyphAt(i), protect(glyphBuffer.fontAt(i)), glyphBuffer.advanceAt(i), glyphBuffer.uncheckedStringOffsetAt(i), glyphBuffer.originAt(i));
    }
    return result;
}

unsigned ShapedText::offsetForPosition(StringView text, float x, bool includePartialGlyphs) const
{
    ASSERT(text.length() == textLength);

    bool isLTR = direction == TextDirection::LTR;
    unsigned leftOffset = isLTR ? 0 : textLength;
    unsigned rightOffset = isLTR ? textLength : 0;
    if (x >= totalWidth())
        return rightOffset;
    x -= spaceToLeftOfGlyphsInRTL;
    if (x < 0)
        return leftOffset;

    auto ranges = characterRangesForGlyphs();
    for (unsigned i = 0; i < ranges.size(); ++i) {
        float advance = layoutAdvanceAt(i);
        bool isHit = isLTR ? x < advance : (x <= advance && advance);
        if (!isHit) {
            x -= advance;
            continue;
        }

        auto [start, end] = ranges[i];
        unsigned hitOffset = start;
        if (isLTR)
            hitOffset += (end - start) * (x / advance);
        else if (start != end)
            hitOffset = x ? end - (end - start) * (x / advance) : end - 1;

        CachedTextBreakIterator caretIterator(text, { }, TextBreakIterator::CaretMode { }, nullptr);
        unsigned clusterStart = caretIterator.isBoundary(hitOffset) ? hitOffset : caretIterator.preceding(hitOffset).value_or(0);
        if (!includePartialGlyphs)
            return clusterStart;
        unsigned clusterEnd = caretIterator.following(hitOffset).value_or(textLength);

        float clusterWidth;
        if (clusterStart <= start && clusterEnd >= end) {
            auto isInCluster = [&](unsigned index) {
                return ranges[index].start >= clusterStart && ranges[index].start < clusterEnd;
            };
            clusterWidth = advance;
            for (unsigned j = i; j && isInCluster(j - 1); --j) {
                clusterWidth += layoutAdvanceAt(j - 1);
                x += layoutAdvanceAt(j - 1);
            }
            for (unsigned j = i + 1; j < ranges.size() && isInCluster(j); ++j)
                clusterWidth += layoutAdvanceAt(j);
        } else {
            float characterWidth = advance / (end - start);
            auto startInGlyph = std::max(clusterStart, start);
            auto endInGlyph = std::min(clusterEnd, end);
            clusterWidth = characterWidth * (endInGlyph - startInGlyph);
            x -= characterWidth * (isLTR ? startInGlyph - start : end - endInGlyph);
        }

        bool isOnLeftHalf = x <= clusterWidth / 2;
        return isOnLeftHalf == isLTR ? clusterStart : clusterEnd;
    }

    // The glyphs' widths can add up to slightly less than `width` due to rounding.
    return rightOffset;
}

std::pair<float, float> ShapedText::verticalGlyphBounds() const
{
    float top = std::numeric_limits<float>::max();
    float bottom = std::numeric_limits<float>::lowest();
    float baseline = height(glyphBuffer.initialAdvance());
    for (unsigned i = 0; i < glyphBuffer.size(); ++i) {
        if (glyphBuffer.glyphAt(i) != deletedGlyph) {
            auto bounds = protect(glyphBuffer.fontAt(i))->boundsForGlyph(glyphBuffer.glyphAt(i));
            bounds.move(0, baseline + y(glyphBuffer.originAt(i)));
            top = std::min(top, bounds.y());
            bottom = std::max(bottom, bounds.maxY());
        }
        baseline += height(glyphBuffer.advanceAt(i));
    }
    if (top > bottom)
        return { };
    return { top, bottom };
}

Vector<float> ShapedText::glyphAdvancesByCharacter() const
{
    Vector<float> result(FillWith { }, textLength, 0.f);
    auto ranges = characterRangesForGlyphs();
    for (unsigned i = 0; i < ranges.size(); ++i) {
        if (ranges[i].start < textLength)
            result[ranges[i].start] += layoutAdvanceAt(i);
    }
    return result;
}

} // namespace WebCore
