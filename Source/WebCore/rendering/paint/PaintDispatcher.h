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
class UnfragmentedBox;
}

namespace Paint {

// Entry points for painting and hit testing. They pick the painter or hit tester by renderer type.
// The display box versions cover the CSS box tree, including the SVG roots, and take the box's border box origin.
// The SVG versions cover the SVG renderers below an SVG root, including SVG text and foreignObject, and take the
// parent's offset. The RenderLayerModelObject version is for SVG layers, which can hold either.
bool isBoxTreeBox(const RenderObject&);

void paint(const DisplayIterator::UnfragmentedBox&, PaintInfo&, const LayoutPoint& origin);
// Paints all of the box's phases at once during the foreground phase, as inline-blocks, floats and grid and flex
// items do. Call it in every phase.
void paintAsStackingContainer(const DisplayIterator::UnfragmentedBox&, PaintInfo&, const LayoutPoint& origin);
bool hitTest(const DisplayIterator::UnfragmentedBox&, const HitTestRequest&, HitTestResult&, const HitTestLocation& locationInContainer, const LayoutPoint& origin, HitTestAction);
bool hitTestAllActions(const DisplayIterator::UnfragmentedBox&, const HitTestRequest&, HitTestResult&, const HitTestLocation& locationInContainer, const LayoutPoint& origin, HitTestFilter = HitTestFilter::All);

void paint(RenderLayerModelObject&, PaintInfo&, const LayoutPoint& paintOffset);
void paintSVG(RenderElement&, PaintInfo&, const LayoutPoint& paintOffset);
bool hitTestSVG(RenderElement&, const HitTestRequest&, HitTestResult&, const HitTestLocation& locationInContainer, const LayoutPoint& accumulatedOffset, HitTestAction);

// Hit tests the foreground, floats, child block backgrounds and the block background, in that order.
template<typename HitTestForAction> bool hitTestInActionOrder(HitTestFilter, NOESCAPE const HitTestForAction&);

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
