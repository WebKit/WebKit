/*
 * Copyright (C) 2010-2026 Apple Inc. All rights reserved.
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
#include "FindOverlayPainter.h"

#include <WebCore/GraphicsContext.h>
#include <WebCore/PathUtilities.h>

namespace WebKit {
using namespace WebCore;

constexpr int findOverlayHoleBorderWidth { 1 };
constexpr float findOverlayHoleDecorationOutset { 4 };

IntRect findOverlayMatchSearchRect(IntRect paintRect)
{
    paintRect.inflate(findOverlayHoleBorderWidth);
    return paintRect;
}

FloatRect findOverlayMatchDecorationRect(FloatRect matchRect)
{
    matchRect.inflate(findOverlayHoleDecorationOutset);
    return matchRect;
}

void paintFindOverlay(GraphicsContext& context, const FloatRect& paintRect, const Vector<FloatRect>& matchRects, CompositeOperator backgroundCompositeOperator)
{
    constexpr auto shadowColor { Color::black.colorWithAlphaByte(128) };
    constexpr float shadowOffsetX { 0 };
    constexpr float shadowOffsetY { 0 };
    constexpr float shadowBlurRadius { 1 };
    constexpr unsigned holeCornerRadius { 3 };

    // Draw the background.
    context.fillRect(paintRect, findOverlayBackgroundColor, backgroundCompositeOperator);

    const Vector whiteFramePaths { PathUtilities::pathsWithShrinkWrappedRects(matchRects, holeCornerRadius) };

    GraphicsContextStateSaver stateSaver { context };
    context.clip(paintRect);

    // Draw white frames around the holes.
    // We double the thickness because half of the stroke will be erased when we clear the holes.
    context.setDropShadow({ { shadowOffsetX, shadowOffsetY }, shadowBlurRadius, shadowColor, ShadowRadiusMode::Default });
    context.setStrokeColor(Color::white);
    context.setStrokeThickness(findOverlayHoleBorderWidth * 2);
    for (auto& path : whiteFramePaths)
        context.strokePath(path);

    context.clearDropShadow();

    // Clear out the holes.
    context.setCompositeOperation(CompositeOperator::Clear);
    for (auto& path : whiteFramePaths)
        context.fillPath(path);
}

void paintFindOverlayTextIndicator(GraphicsContext& context, const FloatRect& textBoundingRect, const Vector<FloatRect>& textRectsInBoundingRectCoordinates, const NativeImage& contentImage)
{
    constexpr int indicatorRadius { 3 };
    constexpr auto highlightColor { SRGBA<uint8_t> { 255, 228, 56 } };

    auto textRects { textRectsInBoundingRectCoordinates.map([&textBoundingRect](auto rect) {
        rect.moveBy(textBoundingRect.location());
        return rect;
    }) };

    const Vector paths { PathUtilities::pathsWithShrinkWrappedRects(textRects, indicatorRadius) };

    GraphicsContextStateSaver stateSaver { context };
    context.setFillColor(highlightColor);
    for (const auto& path : paths)
        context.fillPath(path);

    context.drawNativeImage(contentImage, textBoundingRect);
}

} // namespace WebKit
