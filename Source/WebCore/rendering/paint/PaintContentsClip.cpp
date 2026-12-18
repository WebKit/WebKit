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

#include "config.h"
#include "PaintContentsClip.h"

#include "BorderShapePainter.h"
#include "DisplayIteratorBox.h"
#include "GraphicsContext.h"
#include "RegionContext.h"
#include "RenderBoxInlines.h"
#include "RenderElementStyleInlines.h"
#include "RenderLayer.h"

namespace WebCore {
namespace Paint {

static void clipToPaddingBoxShape(const DisplayIterator::UnfragmentedBox& box, GraphicsContext& context, const LayoutPoint& origin, float deviceScaleFactor)
{
    auto borderShape = BorderShapePainter::shapeForBorderRect(box.renderer().usedStyle(), LayoutRect(origin, box.borderBoxSize()));
    borderShape.clipToInnerShape(context, deviceScaleFactor);
}

static bool usesControlClip(const RenderBox& renderer, ContentsClipUse use)
{
    return use != ContentsClipUse::EventRegion && renderer.hasControlClip();
}

bool clipsContents(const DisplayIterator::UnfragmentedBox& box, ContentsClipUse use)
{
    CheckedRef renderer = box.renderer();
    if (usesControlClip(renderer, use))
        return true;
    if (!renderer->hasNonVisibleOverflow())
        return false;
    return use == ContentsClipUse::HitTesting || !renderer->layer()->isSelfPaintingLayer();
}

LayoutRect contentsClipRect(const DisplayIterator::UnfragmentedBox& box, const LayoutPoint& origin, ContentsClipUse use, PaintPhase phase)
{
    ASSERT(clipsContents(box, use));
    CheckedRef renderer = box.renderer();
    if (usesControlClip(renderer, use))
        return renderer->controlClipRect(origin);
    auto relevancy = use == ContentsClipUse::HitTesting ? OverlayScrollbarSizeRelevancy::IncludeOverlayScrollbarSize : OverlayScrollbarSizeRelevancy::IgnoreOverlayScrollbarSize;
    return renderer->overflowClipRect(origin, relevancy, phase);
}

static ContentsClipUse contentsClipUse(PaintPhase phase)
{
    return phase == PaintPhase::EventRegion ? ContentsClipUse::EventRegion : ContentsClipUse::Painting;
}

bool hasContentsClip(const DisplayIterator::UnfragmentedBox& box, PaintPhase phase)
{
    if (phase == PaintPhase::BlockBackground || phase == PaintPhase::SelfOutline || phase == PaintPhase::Mask)
        return false;
    return clipsContents(box, contentsClipUse(phase));
}

void pushContentsClip(const DisplayIterator::UnfragmentedBox& box, PaintInfo& paintInfo, const LayoutPoint& origin)
{
    ASSERT(hasContentsClip(box, paintInfo.phase));

    float snappingScaleFactor = box.renderer().documentState().pixelSnappingScaleFactor;
    FloatRect clipRect = snapRectToDevicePixels(contentsClipRect(box, origin, contentsClipUse(paintInfo.phase), paintInfo.phase), snappingScaleFactor);
    paintInfo.context().save();
    if (box.renderer().usedStyle().hasBorderRadiusOrBorderShape())
        clipToPaddingBoxShape(box, paintInfo.context(), origin, snappingScaleFactor);

    paintInfo.context().clip(clipRect);

    if (paintInfo.phase == PaintPhase::EventRegion || paintInfo.phase == PaintPhase::Accessibility)
        protect(paintInfo.regionContext)->pushClip(enclosingIntRect(clipRect));
}

void popContentsClip(const DisplayIterator::UnfragmentedBox& box, PaintInfo& paintInfo)
{
    ASSERT_UNUSED(box, hasContentsClip(box, paintInfo.phase));

    if (paintInfo.phase == PaintPhase::EventRegion || paintInfo.phase == PaintPhase::Accessibility)
        paintInfo.regionContext->popClip();

    paintInfo.context().restore();
}

} // namespace Paint
} // namespace WebCore
