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

#include <WebCore/FloatRect.h>
#include <WebCore/FontCascadeFonts.h>
#include <WebCore/FontMetrics.h>
#include <algorithm>
#include <limits>

namespace WebCore {

class GlyphBoundsAccumulator {
public:
    bool isEmpty() const { return m_minY > m_maxY; }
    bool hasHorizontalBounds() const { return m_minX <= m_maxX; }

    float minX() const { return m_minX; }
    float maxX() const { return m_maxX; }
    float minY() const { return m_minY; }
    float maxY() const { return m_maxY; }

    void include(const FloatRect& bounds)
    {
        includeHorizontally(bounds);
        includeVertically(bounds);
    }

    void includeHorizontally(const FloatRect& bounds)
    {
        m_minX = std::min(m_minX, bounds.x());
        m_maxX = std::max(m_maxX, bounds.maxX());
    }

    void includeVertically(const FloatRect& bounds)
    {
        m_minY = std::min(m_minY, bounds.y());
        m_maxY = std::max(m_maxY, bounds.maxY());
    }

    void expandOverflow(GlyphOverflow& overflow, const FontMetrics& primaryFontMetrics, float totalAdvance) const
    {
        overflow.top = std::max<double>(overflow.top, -m_minY - (overflow.computeBounds != GlyphOverflow::Bounds::OverflowOnly ? 0 : primaryFontMetrics.ascent()));
        overflow.bottom = std::max<double>(overflow.bottom, m_maxY - (overflow.computeBounds != GlyphOverflow::Bounds::OverflowOnly ? 0 : primaryFontMetrics.descent()));
        if (overflow.computeBounds != GlyphOverflow::Bounds::VerticalAndHorizontal)
            return;
        if (!hasHorizontalBounds()) {
            overflow.left = 0;
            overflow.right = -totalAdvance;
            return;
        }
        overflow.left = -m_minX;
        overflow.right = m_maxX - totalAdvance;
    }

private:
    float m_minX { std::numeric_limits<float>::max() };
    float m_maxX { std::numeric_limits<float>::lowest() };
    float m_minY { std::numeric_limits<float>::max() };
    float m_maxY { std::numeric_limits<float>::lowest() };
};

} // namespace WebCore
