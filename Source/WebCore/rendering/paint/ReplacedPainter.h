/*
 * Copyright (C) 2026 Apple Inc. All rights reserved.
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

namespace WebCore {

class LayoutPoint;
class RenderEmbeddedObject;
class RenderReplaced;
class RenderWidget;
struct PaintInfo;

namespace DisplayIterator {
class Box;
}

namespace Paint {

// Paints replaced elements: images, widgets and frames, embedded objects, media and the others. The
// renderer's paintReplaced() paints the content itself.
class ReplacedPainter {
public:
    static void paint(const DisplayIterator::Box&, PaintInfo&, const LayoutPoint& origin);

private:
    static void paintBox(const DisplayIterator::Box&, const RenderReplaced&, PaintInfo&, const LayoutPoint& origin);
    static void paintWidget(const DisplayIterator::Box&, const RenderWidget&, PaintInfo&, const LayoutPoint& origin);
    static void paintEmbeddedObject(const DisplayIterator::Box&, const RenderEmbeddedObject&, PaintInfo&, const LayoutPoint& origin);
    static bool shouldPaint(const RenderReplaced&, PaintInfo&, const LayoutPoint& origin);
};

} // namespace Paint
} // namespace WebCore
