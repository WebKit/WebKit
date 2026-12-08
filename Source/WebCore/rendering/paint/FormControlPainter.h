/*
 * Copyright (C) 2006-2026 Apple Inc. All rights reserved.
 * Copyright (C) 2014 Google Inc. All rights reserved.
 * Copyright (C) 2009 Torch Mobile Inc. All rights reserved. (http://www.torchmobile.com/)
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

#include <wtf/Function.h>

namespace WebCore {

class FontCascade;
class LayoutPoint;
class LayoutRect;
class LayoutSize;
class RenderBlock;
class RenderFileUploadControl;
class RenderListBox;
class Scrollbar;
class TextRun;
struct PaintInfo;

namespace Style {
class ComputedStyle;
}

namespace Paint {

// List boxes and file upload controls paint their own parts before and after their block's.
class FormControlPainter {
public:
    static bool paintsPartsAroundBlock(const RenderBlock&);
    // Returns false when the control and its block paint nothing.
    static bool paintBeforeBlock(const RenderBlock&, PaintInfo&, const LayoutPoint& paintOffset);
    static void paintAfterBlock(const RenderBlock&, PaintInfo&, const LayoutPoint& paintOffset);

private:
    using ListBoxItemPainter = Function<void(PaintInfo&, const LayoutPoint&, int listItemIndex)>;
    static void paintListBoxItems(const RenderListBox&, PaintInfo&, const LayoutPoint& paintOffset, NOESCAPE const ListBoxItemPainter&);
    static void paintListBoxItemForeground(const RenderListBox&, PaintInfo&, const LayoutPoint& paintOffset, int listIndex);
    static void paintListBoxItemBackground(const RenderListBox&, PaintInfo&, const LayoutPoint& paintOffset, int listIndex);
    static void paintListBoxScrollbar(const RenderListBox&, PaintInfo&, const LayoutPoint& paintOffset, Scrollbar&);
    static LayoutSize listBoxItemOffsetForAlignment(TextRun, const Style::ComputedStyle& elementStyle, const Style::ComputedStyle* itemStyle, FontCascade itemFont, LayoutRect itemBoundingBox);

    static void paintFileUploadControl(const RenderFileUploadControl&, PaintInfo&, const LayoutPoint& paintOffset);
};

} // namespace Paint
} // namespace WebCore
