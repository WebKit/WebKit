/*
 * Copyright (C) 2021 Apple Inc. All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions
 * are met:
 * 1.  Redistributions of source code must retain the above copyright
 *     notice, this list of conditions and the following disclaimer.
 * 2.  Redistributions in binary form must reproduce the above copyright
 *     notice, this list of conditions and the following disclaimer in the
 *     documentation and/or other materials provided with the distribution.
 *
 * THIS SOFTWARE IS PROVIDED BY APPLE INC. AND ITS CONTRIBUTORS ``AS IS'' AND ANY
 * EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED
 * WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
 * DISCLAIMED. IN NO EVENT SHALL APPLE INC. OR ITS CONTRIBUTORS BE LIABLE FOR ANY
 * DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES
 * (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES;
 * LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON
 * ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS
 * SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

#pragma once

#include "FloatRect.h"
#include "GraphicsTypes.h"
#include "InlineIteratorInlineBox.h"
#include "LayoutRect.h"

namespace WebCore {

class Color;
class RenderBoxModelObject;
class UsedStyle;
struct PaintInfo;

namespace Style {
class ComputedStyle;
struct ZoomFactor;
enum class ShadowStyle : bool;
}

namespace Paint {

template<typename> struct FillLayerToPaint;

class InlineBoxPainter {
public:
    InlineBoxPainter(const LayoutIntegration::InlineContent&, const InlineDisplay::Box&, PaintInfo&, const LayoutPoint& paintOffset);
    NODELETE ~InlineBoxPainter();

    void paint();

private:
    InlineBoxPainter(const InlineIterator::InlineBox&, PaintInfo&, const LayoutPoint& paintOffset);

    void paintMask();
    void paintDecorations();
    // Computes the rect into which a nine-piece border/mask image is painted for an inline box that
    // has been split across multiple lines, treating the fragments as one continuous strip.
    LayoutRect computeNinePieceImageStrip(const LayoutPoint& adjustedPaintOffset, const LayoutRect& localRect) const;
    template<typename Layers> void paintFillLayers(const Color&, const Layers&, Style::ZoomFactor, const LayoutRect& paintRect, CompositeOperator);
    template<typename Layer> void paintFillLayer(const Color&, const FillLayerToPaint<Layer>&, const LayoutRect& paintRect, CompositeOperator);
    void paintBoxShadow(Style::ShadowStyle, const LayoutRect& paintRect);

    NODELETE const Style::ComputedStyle& style() const;
    NODELETE UsedStyle usedStyle() const;
    // FIXME: Make RenderBoxModelObject functions const.
    const RenderBoxModelObject& renderer() const { return const_cast<const RenderBoxModelObject&>(m_renderer); }
    bool isHorizontal() const { return m_isHorizontal; }

    const InlineIterator::InlineBox m_inlineBox;
    PaintInfo& m_paintInfo;
    const LayoutPoint m_paintOffset;
    const RenderBoxModelObject& m_renderer;
    const bool m_isFirstLineBox;
    const bool m_isRootInlineBox;
    const bool m_isHorizontal;
};

} // namespace Paint
} // namespace WebCore
