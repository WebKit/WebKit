/*
 * Copyright (C) 2009, 2010 Alex Milowski (alex@milowski.com). All rights reserved.
 * Copyright (C) 2010 François Sausset (sausset@gmail.com). All rights reserved.
 * Copyright (C) 2014 Gurpreet Kaur (k.gurpreet@samsung.com). All rights reserved.
 * Copyright (C) 2014 Frédéric Wang (fred.wang@free.fr). All rights reserved.
 * Copyright (C) 2013, 2016 Igalia S.L.
 * Copyright (C) 2016-2026 Apple Inc. All rights reserved.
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

#if ENABLE(MATHML)

namespace WebCore {

class LayoutPoint;
class RenderMathMLFraction;
class RenderMathMLMenclose;
class RenderMathMLOperator;
class RenderMathMLRoot;
class RenderMathMLToken;
struct PaintInfo;

namespace DisplayIterator {
class Box;
}

namespace Paint {

// Paints the MathML renderers that draw more than their block content: fraction bars, enclosures, operators,
// radicals and math variant glyphs.
class MathMLPainter {
public:
    static void paintFraction(const DisplayIterator::Box&, const RenderMathMLFraction&, PaintInfo&, const LayoutPoint& origin);
    static void paintMenclose(const DisplayIterator::Box&, const RenderMathMLMenclose&, PaintInfo&, const LayoutPoint& origin);
    static void paintOperator(const DisplayIterator::Box&, const RenderMathMLOperator&, PaintInfo&, const LayoutPoint& origin);
    static void paintRoot(const DisplayIterator::Box&, const RenderMathMLRoot&, PaintInfo&, const LayoutPoint& origin);
    static void paintToken(const DisplayIterator::Box&, const RenderMathMLToken&, PaintInfo&, const LayoutPoint& origin);
};

} // namespace Paint
} // namespace WebCore

#endif // ENABLE(MATHML)
