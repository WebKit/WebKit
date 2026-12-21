/*
 * Copyright (C) 2022-2025 Apple Inc. All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions
 * are met:
 * 1.  Redistributions of source code must retain the above copyright
 *     notice, this list of conditions and the following disclaimer.
 * 2.  Redistributions in binary form must reproduce the above copyright
 *     notice, this list of conditions and the following disclaimer in the
 *     documentation and/or other materials provided with the distribution.
 *
 * THIS SOFTWARE IS PROVIDED BY APPLE INC. AND ITS CONTRIBUTORS ``AS IS'' AND ANY
 * EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED
 * WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
 * DISCLAIMED. IN NO EVENT SHALL APPLE INC. OR ITS CONTRIBUTORS BE LIABLE FOR ANY
 * DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES
 * (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES;
 * LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON
 * ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS
 * SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

#include "config.h"
#include "EllipsisBoxPainter.h"

#include "CSSPropertyNames.h"
#include "GlyphPainter.h"
#include "InlineIteratorBoxInlines.h"
#include "InlineIteratorTextBox.h"
#include "LineSelection.h"
#include "PaintInfo.h"
#include "RenderObjectDocument.h"
#include "RenderView.h"
#include "StyleColorResolver.h"
#include "StyleComputedStyle+GettersInlines.h"
#include "StyleTextShadow.h"
#include "TextPainter.h"

namespace WebCore {
namespace Paint {

EllipsisBoxPainter::EllipsisBoxPainter(const InlineIterator::LineBox& lineBox, PaintInfo& paintInfo, const LayoutPoint& paintOffset, Color selectionForegroundColor, Color selectionBackgroundColor)
    : m_lineBox(lineBox)
    , m_paintInfo(paintInfo)
    , m_paintOffset(paintOffset)
    , m_selectionForegroundColor(selectionForegroundColor)
    , m_selectionBackgroundColor(selectionBackgroundColor)
{
}

void EllipsisBoxPainter::paint()
{
    // FIXME: Transition it to TextPainter.
    auto& context = m_paintInfo.context();
    CheckedRef lineStyle = m_lineBox.style();
    CheckedRef rootStyle = m_lineBox.formattingContextRoot().style();
    auto textColor = rootStyle->visitedDependentTextFillColorApplyingColorFilter();

    if (m_paintInfo.forceTextColor())
        textColor = m_paintInfo.forcedTextColor();

    if (m_lineBox.ellipsisSelectionState() != RenderObject::HighlightState::None) {
        paintSelection();

        // Select the correct color for painting the text.
        auto foreground = m_paintInfo.forceTextColor() ? m_paintInfo.forcedTextColor() : m_selectionForegroundColor;
        if (foreground.isValid() && foreground != textColor)
            context.setFillColor(foreground);
    }

    if (textColor != context.fillColor())
        context.setFillColor(textColor);

    bool setShadow = WTF::switchOn(rootStyle->textShadow(),
        [&](const CSS::Keyword::None&) {
            return false;
        },
        [&](const auto& shadows) {
            const auto& zoomFactor = rootStyle->usedZoomForLength();

            Style::ColorResolver colorResolver { rootStyle };

            context.setDropShadow({
                LayoutSize {
                    shadows[0].location.x().resolveZoom(zoomFactor),
                    shadows[0].location.y().resolveZoom(zoomFactor),
                },
                shadows[0].blur.resolveZoom(zoomFactor),
                colorResolver.colorResolvingCurrentColorApplyingColorFilter(shadows[0].color),
                ShadowRadiusMode::Default
            });
            return true;
        }
    );

    auto visualRect = m_lineBox.ellipsisVisualRect();
    auto deviceScaleFactor = m_lineBox.formattingContextRoot().documentState().deviceScaleFactor;
    // Use lineStyle to align with possible baseline adjustment by :first-line/:first-letter.
    auto ascent = lineStyle->metricsOfPrimaryFont().ascent();
    auto writingMode = rootStyle->writingMode();
    if (writingMode.isHorizontal()) {
        auto textOrigin = visualRect.location();
        textOrigin.moveBy(m_paintOffset);
        // Use the same order as TextBoxPainter, since the order of float additions affects the result.
        textOrigin.move(0, ascent);
        textOrigin.setY(roundToDevicePixel(LayoutUnit { textOrigin.y() }, deviceScaleFactor));
        GlyphPainter::drawBidiText(context, rootStyle->fontCascade(), m_lineBox.ellipsisText(), textOrigin);
    } else {
        // Like vertical text content, paint the ellipsis in its logical coordinates in a rotated context (see TextBoxPainter).
        visualRect.moveBy(m_paintOffset);
        auto logicalWidth = visualRect.height();
        auto logicalHeight = visualRect.width();
        auto paintRect = FloatRect { roundToDevicePixel(LayoutUnit { visualRect.x() }, deviceScaleFactor), visualRect.y() - logicalHeight, logicalWidth, logicalHeight };
        auto rotationDirection = RotationDirection::Clockwise;
        if (writingMode.isLineOverLeft()) {
            paintRect.move(logicalHeight, logicalWidth);
            rotationDirection = RotationDirection::Counterclockwise;
        }
        GraphicsContextStateSaver stateSaver { context };
        context.concatCTM(rotation(paintRect, rotationDirection));
        auto textOrigin = FloatPoint { paintRect.x(), paintRect.y() + roundToDevicePixel(ascent, deviceScaleFactor) };
        GlyphPainter::drawBidiText(context, rootStyle->fontCascade(), m_lineBox.ellipsisText(), textOrigin);
    }

    if (textColor != context.fillColor())
        context.setFillColor(textColor);

    if (setShadow)
        context.clearDropShadow();
}

void EllipsisBoxPainter::paintSelection()
{
    auto& context = m_paintInfo.context();
    CheckedRef rootStyle = m_lineBox.formattingContextRoot().style();

    auto textColor = rootStyle->visitedDependentColorApplyingColorFilter();
    auto backgroundColor = m_selectionBackgroundColor;
    if (!backgroundColor.isVisible())
        return;

    // If the text color ends up being the same as the selection background, invert the selection background.
    if (textColor == backgroundColor)
        backgroundColor = backgroundColor.invertedColorWithAlpha(1.0);

    auto stateSaver = GraphicsContextStateSaver { context };

    auto visualRect = LayoutRect { m_lineBox.ellipsisVisualRect(InlineIterator::LineBox::AdjustedForSelection::Yes) };
    visualRect.move(m_paintOffset.x(), m_paintOffset.y());

    auto ellipsisText = m_lineBox.ellipsisText();
    constexpr bool canUseSimplifiedTextMeasuring = false;
    rootStyle->fontCascade().adjustSelectionRectForText(canUseSimplifiedTextMeasuring, ellipsisText, visualRect);
    context.fillRect(snapRectToDevicePixelsWithWritingDirection(visualRect, m_lineBox.formattingContextRoot().documentState().deviceScaleFactor, ellipsisText.ltr()), backgroundColor);
}

} // namespace Paint
} // namespace WebCore
