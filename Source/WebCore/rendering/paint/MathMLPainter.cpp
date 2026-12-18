/*
 * Copyright (C) 2009, 2010 Alex Milowski (alex@milowski.com). All rights reserved.
 * Copyright (C) 2010 François Sausset (sausset@gmail.com). All rights reserved.
 * Copyright (C) 2014 Gurpreet Kaur (k.gurpreet@samsung.com). All rights reserved.
 * Copyright (C) 2014 Frédéric Wang (fred.wang@free.fr). All rights reserved.
 * Copyright (C) 2013, 2016 Igalia S.L.
 * Copyright (C) 2016-2026 Apple Inc. All rights reserved.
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
#include "MathMLPainter.h"

#if ENABLE(MATHML)

#include "BlockPainter.h"
#include "FontCascadeInlines.h"
#include "FontInlines.h"
#include "GraphicsContext.h"
#include "MathMLMencloseElement.h"
#include "PaintInfo.h"
#include "PathUtilities.h"
#include "RenderBlockInlines.h"
#include "RenderBoxInlines.h"
#include "RenderBoxModelObjectInlines.h"
#include "RenderElementInlines.h"
#include "RenderMathMLBlockInlines.h"
#include "RenderMathMLFraction.h"
#include "RenderMathMLMenclose.h"
#include "RenderMathMLOperator.h"
#include "RenderMathMLRoot.h"
#include "RenderMathMLToken.h"
#include "RenderObjectInlines.h"
#include "StyleComputedStyle+GettersInlines.h"

namespace WebCore {
namespace Paint {

// GraphicsContext::drawLine does not seem appropriate to draw menclose lines.
// To avoid unexpected behaviors and inconsistency with other notations, we just use strokePath.
static void drawLine(PaintInfo& info, const LayoutUnit& xStart, const LayoutUnit& yStart, const LayoutUnit& xEnd, const LayoutUnit& yEnd)
{
    Path line;
    line.moveTo(LayoutPoint(xStart, yStart));
    line.addLineTo(LayoutPoint(xEnd, yEnd));
    info.context().strokePath(line);
}

void MathMLPainter::paintFraction(const DisplayIterator::UnfragmentedBox& box, PaintInfo& info, const LayoutPoint& origin)
{
    CheckedRef fraction = downcast<RenderMathMLFraction>(box.renderer());
    BlockPainter::paintAtOrigin(downcast<DisplayIterator::BlockBox>(box), info, origin);
    LayoutUnit thickness = fraction->lineThickness();
    if (info.context().paintingDisabled() || info.phase != PaintPhase::Foreground || fraction->usedStyle().visibility() != UsedVisibility::Visible || !fraction->isValid() || !thickness)
        return;

    LayoutUnit borderAndPaddingLeft = fraction->writingMode().isBidiLTR() ? fraction->borderAndPaddingStart() : fraction->borderAndPaddingEnd();
    LayoutUnit barX = borderAndPaddingLeft;
    LayoutUnit barY = fraction->borderAndPaddingBefore() + fraction->fractionAscent() - fraction->mathAxisHeight() - thickness / 2;
    LayoutUnit barWidth = fraction->logicalWidth() - fraction->borderAndPaddingLogicalWidth();

    auto barOrigin = roundPointToDevicePixels(origin + LayoutPoint(barX, barY), fraction->documentState().deviceScaleFactor);
    auto barEnd = roundPointToDevicePixels(origin + LayoutPoint(barX + barWidth, barY + thickness), fraction->documentState().deviceScaleFactor);

    GraphicsContextStateSaver stateSaver(info.context());

    // MathML Core says the fraction bar takes the full width of the content box.
    info.context().setFillColor(protect(fraction->style())->visitedDependentColorApplyingColorFilter());
    info.context().fillRect({ barOrigin, barEnd });
}

void MathMLPainter::paintMenclose(const DisplayIterator::UnfragmentedBox& box, PaintInfo& info, const LayoutPoint& origin)
{
    CheckedRef menclose = downcast<RenderMathMLMenclose>(box.renderer());
    BlockPainter::paintAtOrigin(downcast<DisplayIterator::BlockBox>(box), info, origin);

    if (info.context().paintingDisabled() || info.phase != PaintPhase::Foreground || menclose->usedStyle().visibility() != UsedVisibility::Visible)
        return;

    LayoutUnit thickness = menclose->ruleThickness();

    // Make a copy of the PaintInfo because applyTransform will modify its rect.
    PaintInfo paintInfo(info);
    GraphicsContextStateSaver stateSaver(paintInfo.context());

    paintInfo.context().setStrokeThickness(thickness);
    paintInfo.context().setStrokeStyle(StrokeStyle::SolidStroke);
    paintInfo.context().setStrokeColor(protect(menclose->style())->visitedDependentColorApplyingColorFilter());
    paintInfo.context().setFillColor(Color::transparentBlack);
    paintInfo.applyTransform(AffineTransform().translate(origin));

    // In the MathML in HTML5 implementation note, the "left" notation is described as follows:
    // - center of the left vertical bar is at 3\xi_8 padding + \xi_8 border/2 = 7\xi_8/2
    // - top space is Overbar Vertical Gap + Overbar Rule Thickness = 3\xi_8 + \xi_8 = 4\xi_8
    // - bottom space is Underbar Vertical Gap + Underbar Rule Thickness = 3\xi_8 + \xi_8 = 4\xi_8
    if (menclose->hasNotation(MathMLMencloseElement::Left)) {
        LayoutUnit x = menclose->m_contentRect.x() - 7 * thickness / 2;
        LayoutUnit yStart = menclose->m_contentRect.y() - 4 * thickness;
        LayoutUnit yEnd = menclose->m_contentRect.maxY() + 4 * thickness;
        drawLine(info, x, yStart, x, yEnd);
    }

    // In the MathML in HTML5 implementation note, the "right" notation is described as follows:
    // - center of the right vertical bar is at 3\xi_8 padding + \xi_8 border/2 = 7\xi_8/2
    // - top space is Overbar Vertical Gap + Overbar Rule Thickness = 3\xi_8 + \xi_8 = 4\xi_8
    // - bottom space is Underbar Vertical Gap + Underbar Rule Thickness = 3\xi_8 + \xi_8 = 4\xi_8
    if (menclose->hasNotation(MathMLMencloseElement::Right)) {
        LayoutUnit x = menclose->m_contentRect.maxX() + 7 * thickness / 2;
        LayoutUnit yStart = menclose->m_contentRect.y() - 4 * thickness;
        LayoutUnit yEnd = menclose->m_contentRect.maxY() + 4 * thickness;
        drawLine(info, x, yStart, x, yEnd);
    }

    // In the MathML in HTML5 implementation note, the "vertical" notation is horizontally centered.
    if (menclose->hasNotation(MathMLMencloseElement::VerticalStrike)) {
        LayoutUnit x = menclose->m_contentRect.x() + (menclose->m_contentRect.width() - thickness) / 2;
        LayoutUnit yStart = menclose->m_contentRect.y();
        LayoutUnit yEnd = menclose->m_contentRect.maxY();
        drawLine(info, x, yStart, x, yEnd);
    }

    // In the MathML in HTML5 implementation note, the "top" notation is described as follows:
    // - middle of the top horizontal bar is at Vertical Gap + Rule Thickness / 2 = 7\xi_8/2
    // - left and right spaces have size 4\xi_8
    if (menclose->hasNotation(MathMLMencloseElement::Top)) {
        LayoutUnit y = menclose->m_contentRect.y() - 7 * thickness / 2;
        LayoutUnit xStart = menclose->m_contentRect.x() - 4 * thickness;
        LayoutUnit xEnd = menclose->m_contentRect.maxX() + 4 * thickness;
        drawLine(info, xStart, y, xEnd, y);
    }

    // In the MathML in HTML5 implementation note, the "bottom" notation is described as follows:
    // - middle of the bottom horizontal bar is at Vertical Gap + Rule Thickness / 2 = 7\xi_8/2
    // - left and right spaces have size 4\xi_8
    if (menclose->hasNotation(MathMLMencloseElement::Bottom)) {
        LayoutUnit y = menclose->m_contentRect.maxY() + 7 * thickness / 2;
        LayoutUnit xStart = menclose->m_contentRect.x() - 4 * thickness;
        LayoutUnit xEnd = menclose->m_contentRect.maxX() + 4 * thickness;
        drawLine(info, xStart, y, xEnd, y);
    }

    // In the MathML in HTML5 implementation note, the "vertical" notation is vertically centered.
    if (menclose->hasNotation(MathMLMencloseElement::HorizontalStrike)) {
        LayoutUnit y = menclose->m_contentRect.y() + (menclose->m_contentRect.height() - thickness) / 2;
        LayoutUnit xStart = menclose->m_contentRect.x();
        LayoutUnit xEnd = menclose->m_contentRect.maxX();
        drawLine(info, xStart, y, xEnd, y);
    }

    // In the MathML in HTML5 implementation note, the "updiagonalstrike" goes from the bottom left corner
    // to the top right corner.
    if (menclose->hasNotation(MathMLMencloseElement::UpDiagonalStrike))
        drawLine(info, menclose->m_contentRect.x(), menclose->m_contentRect.maxY(), menclose->m_contentRect.maxX(), menclose->m_contentRect.y());

    // In the MathML in HTML5 implementation note, the "downdiagonalstrike" goes from the top left corner
    // to the bottom right corner.
    if (menclose->hasNotation(MathMLMencloseElement::DownDiagonalStrike))
        drawLine(info, menclose->m_contentRect.x(), menclose->m_contentRect.y(), menclose->m_contentRect.maxX(), menclose->m_contentRect.maxY());

    // In the MathML in HTML5 implementation note, the "roundedbox" has radii size 3\xi_8 and is obtained
    // by inflating the content box by 3\xi_8 + \xi_8/2 = 7\xi_8/2
    if (menclose->hasNotation(MathMLMencloseElement::RoundedBox)) {
        LayoutSize radiiSize(3 * thickness, 3 * thickness);
        LayoutRoundedRect::Radii radii(radiiSize, radiiSize, radiiSize, radiiSize);
        LayoutRoundedRect roundedRect(menclose->m_contentRect, radii);
        roundedRect.inflate(7 * thickness / 2);
        Path path;
        path.addRoundedRect(roundedRect);
        paintInfo.context().strokePath(path);
    }

    // For longdiv, we use our own rules for now:
    // - top space is like "top" notation
    // - bottom space is like "bottom" notation
    // - right space is like "right" notation
    // - left space is RenderMathMLMenclose::longDivLeftSpace * \xi_8
    // - We subtract half of the thickness from these spaces to obtain "top", "bottom", "left"
    //   and "right" coordinates.
    // - The top bar is drawn from "right" to "left" and positioned at vertical offset "top".
    // - The left part is draw as a quadratic Bezier curve with end points going from "top" to
    //   "bottom" and positioned at horizontal offset "left".
    // - In order to force the curvature of the left part, we use a middle point that is vertically
    //   centered and shifted towards the right by RenderMathMLMenclose::longDivLeftSpace * \xi_8
    if (menclose->hasNotation(MathMLMencloseElement::LongDiv)) {
        LayoutUnit top = menclose->m_contentRect.y() - 7 * thickness / 2;
        LayoutUnit bottom = menclose->m_contentRect.maxY() + 7 * thickness / 2;
        LayoutUnit left = menclose->m_contentRect.x() - RenderMathMLMenclose::longDivLeftSpace * thickness + thickness / 2;
        LayoutUnit right = menclose->m_contentRect.maxX() + 4 * thickness;
        LayoutUnit midX = left + RenderMathMLMenclose::longDivLeftSpace * thickness;
        LayoutUnit midY = (top + bottom) / 2;
        Path path;
        path.moveTo(LayoutPoint(right, top));
        path.addLineTo(LayoutPoint(left, top));
        path.addQuadCurveTo(LayoutPoint(midX, midY), FloatPoint(left, bottom));
        paintInfo.context().strokePath(path);
    }

    // In the MathML in HTML5 implementation note, the "circle" notation is described as follows:
    // - The center and axes are the same as the content bounding box.
    // - The width of the bounding box is \xi_8/2 + contentWidth * \sqrt{2} + \xi_8/2
    // - The height is \xi_8/2 + contentHeight * \sqrt{2} + \xi_8/2
    if (menclose->hasNotation(MathMLMencloseElement::Circle)) {
        LayoutRect ellipseRect;
        ellipseRect.setWidth(menclose->m_contentRect.width() * std::numbers::sqrt2_v<float> + thickness);
        ellipseRect.setHeight(menclose->m_contentRect.height() * std::numbers::sqrt2_v<float> + thickness);
        ellipseRect.setX(menclose->m_contentRect.x() - (ellipseRect.width() - menclose->m_contentRect.width()) / 2);
        ellipseRect.setY(menclose->m_contentRect.y() - (ellipseRect.height() - menclose->m_contentRect.height()) / 2);
        Path path;
        path.addEllipseInRect(ellipseRect);
        paintInfo.context().strokePath(path);
    }
}

void MathMLPainter::paintOperator(const DisplayIterator::UnfragmentedBox& box, PaintInfo& info, const LayoutPoint& origin)
{
    CheckedRef mathOperator = downcast<RenderMathMLOperator>(box.renderer());
    paintToken(box, info, origin);
    if (!mathOperator->useMathOperator())
        return;

    auto operatorTopLeft = origin;
    operatorTopLeft.move((mathOperator->writingMode().isBidiLTR() ? mathOperator->leadingSpace() : mathOperator->trailingSpace()) + mathOperator->borderLeft() + mathOperator->paddingLeft(), mathOperator->borderAndPaddingBefore());

    mathOperator->m_mathOperator.paint(mathOperator->usedStyle(), info, operatorTopLeft, mathOperator->documentState().deviceScaleFactor);
}

void MathMLPainter::paintRoot(const DisplayIterator::UnfragmentedBox& box, PaintInfo& info, const LayoutPoint& origin)
{
    CheckedRef root = downcast<RenderMathMLRoot>(box.renderer());
    BlockPainter::paintAtOrigin(downcast<DisplayIterator::BlockBox>(box), info, origin);

    if (info.context().paintingDisabled() || info.phase != PaintPhase::Foreground || root->usedStyle().visibility() != UsedVisibility::Visible || !root->isValid())
        return;

    // We draw the radical operator.
    LayoutPoint radicalOperatorTopLeft = origin;
    LayoutUnit horizontalOffset = root->borderAndPaddingStart();
    if (root->rootType() == RootType::RootWithIndex) {
        CheckedRef index = root->getIndex();
        LayoutUnit indexWidth = index->logicalWidth() + index->marginLogicalWidth();
        auto horizontal = root->horizontalParameters(indexWidth);
        horizontalOffset += horizontal.kernBeforeDegree + indexWidth + horizontal.kernAfterDegree;
    }
    radicalOperatorTopLeft.move(root->mirrorIfNeeded(horizontalOffset, root->m_radicalOperator.width()), root->m_radicalOperatorTop + root->borderAndPaddingBefore());
    root->m_radicalOperator.paint(root->usedStyle(), info, radicalOperatorTopLeft, root->documentState().deviceScaleFactor);

    // We draw the radical line.
    LayoutUnit ruleThickness = root->verticalParameters().ruleThickness;
    if (!ruleThickness)
        return;
    GraphicsContextStateSaver stateSaver(info.context());

    info.context().setStrokeThickness(ruleThickness);
    info.context().setStrokeStyle(StrokeStyle::SolidStroke);
    info.context().setStrokeColor(protect(root->style())->visitedDependentColorApplyingColorFilter());
    LayoutPoint ruleOffsetFrom = origin + LayoutPoint(0_lu, root->m_radicalOperatorTop + root->borderAndPaddingBefore() + ruleThickness / 2);
    LayoutPoint ruleOffsetTo = ruleOffsetFrom;
    horizontalOffset += root->m_radicalOperator.width();
    ruleOffsetFrom.move(root->mirrorIfNeeded(horizontalOffset), 0_lu);
    horizontalOffset += root->m_baseWidth;
    ruleOffsetTo.move(root->mirrorIfNeeded(horizontalOffset), 0_lu);
    info.context().drawLine(ruleOffsetFrom, ruleOffsetTo);
}

void MathMLPainter::paintToken(const DisplayIterator::UnfragmentedBox& box, PaintInfo& info, const LayoutPoint& origin)
{
    CheckedRef token = downcast<RenderMathMLToken>(box.renderer());
    BlockPainter::paintAtOrigin(downcast<DisplayIterator::BlockBox>(box), info, origin);

    // FIXME: Instead of using DrawGlyph, we may consider using the more general TextPainter so that we can apply mathvariant to strings with an arbitrary number of characters and preserve advanced CSS effects (text-shadow, etc).
    if (info.context().paintingDisabled() || info.phase != PaintPhase::Foreground || token->usedStyle().visibility() != UsedVisibility::Visible || !token->m_mathVariantCodePoint)
        return;

    auto mathVariantGlyph = token->style().fontCascade().glyphDataForCharacter(token->m_mathVariantCodePoint.value(), token->m_mathVariantIsMirrored);
    if (!mathVariantGlyph.font)
        return;

    GraphicsContextStateSaver stateSaver(info.context());
    info.context().setFillColor(protect(token->style())->visitedDependentTextFillColorApplyingColorFilter());

    auto glyphAscent = -protect(mathVariantGlyph.font)->boundsForGlyph(mathVariantGlyph.glyph).y();
    // FIXME: If we're just drawing a single glyph, why do we need to compute an advance?
    auto advance = makeGlyphBufferAdvance(protect(mathVariantGlyph.font)->widthForGlyph(mathVariantGlyph.glyph));
    auto location = origin + LayoutPoint { token->borderLeft() + token->paddingLeft(), glyphAscent + token->borderAndPaddingBefore() };
    if (token->style().writingMode().isHorizontal())
        location.setY(roundToDevicePixel(LayoutUnit { location.y() }, token->documentState().deviceScaleFactor));
    else
        location.setX(roundToDevicePixel(LayoutUnit { location.x() }, token->documentState().deviceScaleFactor));

    info.context().drawGlyphs(protect(*mathVariantGlyph.font), singleElementSpan(mathVariantGlyph.glyph), singleElementSpan(advance), location, token->style().fontCascade().fontDescription().usedFontSmoothing());
}

} // namespace Paint
} // namespace WebCore

#endif // ENABLE(MATHML)
