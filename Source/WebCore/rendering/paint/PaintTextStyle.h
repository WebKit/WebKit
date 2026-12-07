/*
 * Copyright (C) 2013 Apple Inc. All rights reserved.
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
#include "GraphicsTypes.h"
#include "RenderStyleConstants.h"
#include "StyleSVGPaintOrder.h"
#include <wtf/Forward.h>

namespace WebCore {

class GraphicsContext;
class LocalFrame;
class RenderText;
struct PaintInfo;

namespace Style {
class ComputedStyle;
struct TextShadow;
template<typename> struct Shadows;
using TextShadows = Shadows<TextShadow>;
}

// FIXME: Move into namespace Paint as TextStyle once no client refers to WebCore::TextPaintStyle.
struct TextPaintStyle {
    TextPaintStyle() = default;
    TextPaintStyle(const Color&);

    NODELETE bool operator==(const TextPaintStyle&) const;

    Color fillColor;
    Color strokeColor;
    Color emphasisMarkColor;
    float strokeWidth { 0 };
    float maximumColorHeadroom { 1 };
    // This is not set for -webkit-text-fill-color.
    bool hasExplicitlySetFillColor { false };
    Style::SVGPaintOrder paintOrder { CSS::Keyword::Normal { } };
    LineJoin lineJoin { LineJoin::Miter };
    LineCap lineCap { LineCap::Butt };
    float miterLimit { defaultMiterLimit };
};

namespace Paint {

using TextStyle = TextPaintStyle;

bool textColorIsLegibleAgainstBackgroundColor(const Color& textColor, const Color& backgroundColor);
TextStyle computeTextStyle(const RenderText&, const Style::ComputedStyle&, const PaintInfo&);
TextStyle computeTextSelectionStyle(const TextStyle&, const RenderText&, const Style::ComputedStyle&, const PaintInfo&, Style::TextShadows& selectionShadow);

enum class FillColorType : bool { Normal, EmphasisMark };
void updateGraphicsContext(GraphicsContext&, const TextStyle&, FillColorType = FillColorType::Normal);

} // namespace Paint

// FIXME: Remove once all clients use Paint::textColorIsLegibleAgainstBackgroundColor.
using Paint::textColorIsLegibleAgainstBackgroundColor;

} // namespace WebCore
