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

#include "RenderObjectEnums.h"

namespace WebCore {

class HitTestLocation;
class HitTestRequest;
class HitTestResult;
class LayoutPoint;
class RenderBox;
class RenderElement;
class RenderLayerModelObject;
class RenderObject;
struct PaintInfo;

namespace DisplayIterator {
class Box;
}

namespace Paint {

// Entry points for painting and hit testing a renderer. They pick the painter or hit tester by renderer type.
// The box versions cover the CSS box tree, including the SVG roots. The SVG versions cover the SVG renderers below
// an SVG root, which paint and hit test themselves. The RenderLayerModelObject version is for layers, which can hold
// either.
// SVG blocks (text and foreignObject) use the SVG versions. The SVG roots themselves are replaced boxes.
bool isBoxTreeBox(const RenderObject&);

void paint(const RenderBox&, PaintInfo&, const LayoutPoint& paintOffset);
void paint(RenderLayerModelObject&, PaintInfo&, const LayoutPoint& paintOffset);
void paintSVG(RenderElement&, PaintInfo&, const LayoutPoint& paintOffset);
// Paints all of the box's phases at once during the foreground phase, as inline-blocks, floats and grid and flex
// items do. Call it in every phase.
void paintAsStackingContainer(const RenderBox&, PaintInfo&, const LayoutPoint& paintOffset);

bool hitTest(const RenderBox&, const HitTestRequest&, HitTestResult&, const HitTestLocation& locationInContainer, const LayoutPoint& accumulatedOffset, HitTestAction);
bool hitTestSVG(RenderElement&, const HitTestRequest&, HitTestResult&, const HitTestLocation& locationInContainer, const LayoutPoint& accumulatedOffset, HitTestAction);
// Hit tests the foreground, floats, child block backgrounds and the block background, in that order.
template<typename HitTestForAction> bool hitTestInActionOrder(HitTestFilter, NOESCAPE const HitTestForAction&);
bool hitTestAllActions(const RenderBox&, const HitTestRequest&, HitTestResult&, const HitTestLocation& locationInContainer, const LayoutPoint& accumulatedOffset, HitTestFilter = HitTestFilter::All);

// The display box versions take the box's border box origin. The renderer versions take the parent's offset, and the
// painters and hit testers add the box's location.
void paint(const DisplayIterator::Box&, PaintInfo&, const LayoutPoint& origin);
void paintAsStackingContainer(const DisplayIterator::Box&, PaintInfo&, const LayoutPoint& origin);
bool hitTest(const DisplayIterator::Box&, const HitTestRequest&, HitTestResult&, const HitTestLocation& locationInContainer, const LayoutPoint& origin, HitTestAction);
bool hitTestAllActions(const DisplayIterator::Box&, const HitTestRequest&, HitTestResult&, const HitTestLocation& locationInContainer, const LayoutPoint& origin, HitTestFilter = HitTestFilter::All);

template<typename HitTestForAction>
bool hitTestInActionOrder(HitTestFilter hitTestFilter, NOESCAPE const HitTestForAction& hitTestForAction)
{
    if (hitTestFilter != HitTestFilter::Self) {
        if (hitTestForAction(HitTestAction::Foreground) || hitTestForAction(HitTestAction::Float) || hitTestForAction(HitTestAction::ChildBlockBackgrounds))
            return true;
    }
    if (hitTestFilter != HitTestFilter::Descendants)
        return hitTestForAction(HitTestAction::BlockBackground);
    return false;
}

// The box tree is painted and hit tested through const renderers, but SVG painting and hit testing aren't const yet.
// FIXME: Remove once they are.
template<typename Renderer> Renderer& mutableSVGRenderer(const Renderer& renderer)
{
    return const_cast<Renderer&>(renderer);
}

} // namespace Paint
} // namespace WebCore
