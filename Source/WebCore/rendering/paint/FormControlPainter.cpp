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

#include "config.h"
#include "FormControlPainter.h"

#include "CSSFontSelector.h"
#include "ContainerNodeInlines.h"
#include "DocumentInlines.h"
#include "FileList.h"
#include "FontCascadeInlines.h"
#include "FrameSelection.h"
#include "GraphicsContext.h"
#include "HTMLInputElement.h"
#include "HTMLOptGroupElement.h"
#include "HTMLOptionElement.h"
#include "HTMLSelectElement.h"
#include "Icon.h"
#include "InlineIteratorTextBox.h"
#include "LocalFrame.h"
#include "PaintInfo.h"
#include "RenderBlockInlines.h"
#include "RenderBoxInlines.h"
#include "RenderBoxModelObjectInlines.h"
#include "RenderButton.h"
#include "RenderElementInlines.h"
#include "RenderElementStyleInlines.h"
#include "RenderFileUploadControl.h"
#include "RenderObjectInlines.h"
#include "RenderText.h"
#include "RenderTheme.h"
#include "Scrollbar.h"
#include "TextRun.h"
#include "UnicodeBidi.h"
#include <wtf/MathExtras.h>

namespace WebCore {
namespace Paint {

bool FormControlPainter::paintsPartsAroundBlock(const RenderBlock& block)
{
    return is<RenderFileUploadControl>(block);
}

bool FormControlPainter::paintBeforeBlock(const RenderBlock& block, PaintInfo& paintInfo, const LayoutPoint& paintOffset)
{
    if (block.usedStyle().visibility() != UsedVisibility::Visible)
        return false;

    if (!paintInfo.context().paintingDisabled())
        paintFileUploadControl(downcast<RenderFileUploadControl>(block), paintInfo, paintOffset);
    return true;
}

void FormControlPainter::paintFileUploadControl(const RenderFileUploadControl& control, PaintInfo& paintInfo, const LayoutPoint& paintOffset)
{
    // Push a clip.
    GraphicsContextStateSaver stateSaver(paintInfo.context(), false);
    if (paintInfo.phase == PaintPhase::Foreground || paintInfo.phase == PaintPhase::ChildBlockBackgrounds) {
        auto clipRect = enclosingIntRect(LayoutRect(paintOffset.x() + control.borderLeft(), paintOffset.y() + control.borderTop(), control.borderBoxWidth() - control.borderLeft() - control.borderRight(), control.borderBoxHeight() - control.borderBottom() - control.borderTop() + RenderFileUploadControl::buttonShadowHeight));
        if (clipRect.isEmpty())
            return;
        stateSaver.save();
        paintInfo.context().clip(clipRect);
    }

    auto isHorizontalWritingMode = control.writingMode().isHorizontal();
    auto isBlockFlipped = control.writingMode().isBlockFlipped();
    auto logicalPaintOffset = isHorizontalWritingMode ? paintOffset : paintOffset.transposedPoint();

    if (paintInfo.phase == PaintPhase::Foreground) {
        const String& displayedFilename = control.fileTextValue();
        CheckedRef style = control.style();
        auto& font = style->fontCascade();
        TextRun textRun = RenderBlock::constructTextRun(displayedFilename, style, ExpansionBehavior::allowRightOnly(), RespectDirection | RespectDirectionOverride);
#if PLATFORM(COCOA)
        int iconLogicalHeight = RenderFileUploadControl::nodeLogicalHeight(control.uploadButton());
        int iconLogicalWidth = iconLogicalHeight;
#else
        int iconLogicalHeight = RenderFileUploadControl::iconLogicalHeight;
        int iconLogicalWidth = RenderFileUploadControl::iconLogicalWidth;
#endif
        // Determine where the filename should be placed
        LayoutUnit contentLogicalLeft = logicalPaintOffset.x() + control.logicalLeftOffsetForContent();
        if (control.writingMode().isLogicalLeftInlineStart())
            contentLogicalLeft += control.textIndentOffset();
        else
            contentLogicalLeft -= control.textIndentOffset();

        RefPtr button = control.uploadButton();
        if (!button)
            return;

        LayoutUnit buttonLogicalWidth = RenderFileUploadControl::nodeLogicalWidth(button);
        LayoutUnit buttonAndIconLogicalWidth = buttonLogicalWidth + RenderFileUploadControl::afterButtonSpacing
            + (control.inputElement().icon() ? iconLogicalWidth + RenderFileUploadControl::iconFilenameSpacing : 0);
        LayoutUnit textLogicalLeft;
        if (control.writingMode().isLogicalLeftInlineStart())
            textLogicalLeft = contentLogicalLeft + buttonAndIconLogicalWidth;
        else
            textLogicalLeft = contentLogicalLeft + control.contentBoxLogicalWidth() - buttonAndIconLogicalWidth - font.width(textRun);

        // We want to match the button's baseline
        // FIXME: Make &control work with transforms.
        auto textLogicalTop = [&] -> float {
            if (CheckedPtr buttonRenderer = downcast<RenderButton>(button->renderer())) {
                if (CheckedPtr buttonTextRenderer = buttonRenderer->textRenderer()) {
                    if (auto textBox = InlineIterator::lineLeftmostTextBoxFor(*buttonTextRenderer)) {
                        auto textVisualRect = textBox->blockStartRelativePhysicalRect();
                        textVisualRect.setLocation(buttonTextRenderer->localToContainerPoint(textVisualRect.location(), &control));
                        textVisualRect.moveBy(roundPointToDevicePixels(paintOffset, control.documentState().deviceScaleFactor));

                        auto metrics = textBox->style()->fontCascade().metricsOfPrimaryFont();

                        if (!isHorizontalWritingMode) {
                            if (isBlockFlipped)
                                return textVisualRect.x() - metrics.ascent();

                            return textVisualRect.x() + metrics.descent();
                        }

                        if (isBlockFlipped)
                            return textVisualRect.y() - metrics.descent();

                        return textVisualRect.y() + metrics.ascent();
                    }
                }
            }
            // File upload button is display: none (see ::file-selector-button).
            return roundToDevicePixel(control.marginBoxLogicalHeight(control.containingBlock()->writingMode()), control.documentState().deviceScaleFactor);
        }();

        paintInfo.context().setFillColor(style->visitedDependentColorApplyingColorFilter());

        // Draw the filename
        {
            GraphicsContextStateSaver stateSaver(paintInfo.context());

            if (control.writingMode().isLineOverLeft()) {
                textLogicalLeft += font.width(textRun);
                textLogicalTop += font.metricsOfPrimaryFont().ascent();
            }

            auto textOrigin = roundPointToDevicePixels({ textLogicalLeft, textLogicalTop }, control.documentState().deviceScaleFactor);
            if (!isHorizontalWritingMode) {
                textOrigin = textOrigin.transposedPoint();

                paintInfo.context().translate(textOrigin);
                if (control.writingMode().isLineOverLeft())
                    paintInfo.context().rotate(-piOverTwoFloat);
                else
                    paintInfo.context().rotate(piOverTwoFloat);
                paintInfo.context().translate(-textOrigin);
            }

            font.drawBidiText(paintInfo.context(), textRun, textOrigin);
        }

        if (control.inputElement().icon()) {
            // Determine where the icon should be placed
            LayoutUnit borderAndPaddingOffsetForIcon = (!isHorizontalWritingMode && isBlockFlipped) ? control.borderAndPaddingAfter() : control.borderAndPaddingBefore();
            LayoutUnit iconLogicalTop = logicalPaintOffset.y() + borderAndPaddingOffsetForIcon + (control.contentBoxLogicalHeight() - iconLogicalHeight) / 2;

            if (control.writingMode().isLineOverLeft())
                iconLogicalTop += (control.contentBoxLogicalHeight() - iconLogicalHeight) / 2;

            LayoutUnit iconLogicalLeft;
            if (control.writingMode().isLogicalLeftInlineStart())
                iconLogicalLeft = contentLogicalLeft + buttonLogicalWidth + RenderFileUploadControl::afterButtonSpacing;
            else
                iconLogicalLeft = contentLogicalLeft + control.contentBoxLogicalWidth() - buttonLogicalWidth - RenderFileUploadControl::afterButtonSpacing - iconLogicalWidth;

            IntRect iconRect(iconLogicalLeft, iconLogicalTop, iconLogicalWidth, iconLogicalHeight);
            if (!isHorizontalWritingMode)
                iconRect = iconRect.transposedRect();

#if PLATFORM(COCOA)
            if (CheckedPtr buttonRenderer = downcast<RenderButton>(button->renderer())) {
                // Draw the file icon and decorations.
                auto decorationsType = control.inputElement().files()->length() == 1 ? RenderTheme::FileUploadDecorations::SingleFile : RenderTheme::FileUploadDecorations::MultipleFiles;
                control.theme().paintFileUploadIconDecorations(control, *buttonRenderer, paintInfo, iconRect, protect(control.inputElement().icon()), decorationsType);
            }
#else
            // Draw the file icon
            control.inputElement().icon()->paint(paintInfo.context(), iconRect);
#endif
        }
    }
}

} // namespace Paint
} // namespace WebCore
