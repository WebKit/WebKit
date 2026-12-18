/*
 * Copyright (C) 1999 Lars Knoll (knoll@kde.org)
 *           (C) 1999 Antti Koivisto (koivisto@kde.org)
 *           (C) 2005 Allan Sandfeld Jensen (kde@carewolf.com)
 * Copyright (C) 2005-2025 Samuel Weinig (sam@webkit.org)
 * Copyright (C) 2005-2026 Apple Inc. All rights reserved.
 * Copyright (C) 2015-2019 Google Inc. All rights reserved.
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

#include "RenderObjectEnums.h"

namespace WebCore {

class HitTestLocation;
class HitTestRequest;
class HitTestResult;
class LayoutPoint;
class LayoutRect;
class RenderBox;

namespace DisplayIterator {
class UnfragmentedBox;
}

namespace Paint {

// Hit tests a box that isn't a block: its children without layers, then its border box in the foreground phase.
class BoxHitTester {
public:
    static bool hitTest(const DisplayIterator::UnfragmentedBox&, const HitTestRequest&, HitTestResult&, const HitTestLocation& locationInContainer, const LayoutPoint& origin, HitTestAction);

    // Checks the location against the box's visual overflow, clip-path and border radius.
    static bool hitTestVisualOverflow(const DisplayIterator::UnfragmentedBox&, const HitTestLocation&, const LayoutPoint& origin);
    static bool hitTestClipPath(const DisplayIterator::UnfragmentedBox&, const HitTestLocation&, const LayoutPoint& origin);
    static bool hitTestBorderContour(const DisplayIterator::UnfragmentedBox&, const HitTestLocation&, const LayoutPoint& origin);
    // For a box whose contents are clipped, checks the location against the inner edge of its border-shape, which clips the contents.
    static bool hitTestContentsClipShape(const DisplayIterator::UnfragmentedBox&, const HitTestLocation&, const LayoutPoint& origin);

    // The area of the box that the box's own background and foreground can be hit in: the border box, extended to cover a border-shape that protrudes from it.
    static LayoutRect hitTestableBorderBounds(const DisplayIterator::UnfragmentedBox&, const LayoutRect& borderRect);
};

} // namespace Paint
} // namespace WebCore
