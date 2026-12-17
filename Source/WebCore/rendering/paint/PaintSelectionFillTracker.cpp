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

#include "config.h"
#include "PaintSelectionFillTracker.h"

#include "AffineTransform.h"
#include "Color.h"
#include "FloatRect.h"
#include "GraphicsContext.h"
#include "PaintInfo.h"

namespace WebCore {
namespace Paint {

static std::optional<IntRect> visibleDeviceRect(GraphicsContext& context, const FloatRect& rect, const AffineTransform& transform)
{
    auto deviceRect = roundedIntRect(transform.mapRect(rect));
    deviceRect.intersect(roundedIntRect(transform.mapRect(FloatRect { context.clipBounds() })));
    if (deviceRect.isEmpty())
        return std::nullopt;
    return deviceRect;
}

void SelectionFillTracker::fillRect(GraphicsContext& context, const FloatRect& rect, const Color& color)
{
    auto transform = context.getCTM();
    if (!transform.preservesAxisAlignment()) {
        context.fillRect(rect, color);
        return;
    }

    auto deviceRect = visibleDeviceRect(context, rect, transform);
    if (!deviceRect)
        return;

    auto& filledRegion = m_filledRegions.add(&context, Region { }).iterator->value;
    if (!filledRegion.bounds().intersects(*deviceRect)) {
        filledRegion.unite(Region { *deviceRect });
        context.fillRect(rect, color);
        return;
    }

    Region unfilled { *deviceRect };
    unfilled.subtract(filledRegion);
    if (unfilled.isEmpty())
        return;

    filledRegion.unite(unfilled);

    auto inverse = transform.inverse();
    if (!inverse || (unfilled.isRect() && unfilled.bounds() == *deviceRect)) {
        context.fillRect(rect, color);
        return;
    }

    for (auto& unfilledRect : unfilled.rects())
        context.fillRect(inverse->mapRect(FloatRect { unfilledRect }), color);
}

void SelectionFillTracker::didPaintOver(GraphicsContext& context, const FloatRect& rect)
{
    auto it = m_filledRegions.find(&context);
    if (it == m_filledRegions.end() || it->value.isEmpty())
        return;

    auto transform = context.getCTM();
    if (!transform.preservesAxisAlignment())
        return;

    auto deviceRect = roundedIntRect(transform.mapRect(rect));
    if (!it->value.bounds().intersects(deviceRect))
        return;

    it->value.subtract(Region { deviceRect });
}

void fillSelectionRect(const PaintInfo& paintInfo, const FloatRect& rect, const Color& color)
{
    if (auto* tracker = paintInfo.selectionFillTracker) {
        tracker->fillRect(paintInfo.context(), rect, color);
        return;
    }
    paintInfo.context().fillRect(rect, color);
}

void didPaintOverSelection(const PaintInfo& paintInfo, const FloatRect& rect)
{
    if (auto* tracker = paintInfo.selectionFillTracker)
        tracker->didPaintOver(paintInfo.context(), rect);
}

} // namespace Paint
} // namespace WebCore
