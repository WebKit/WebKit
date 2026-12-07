/*
 * Copyright (C) 2013 Apple Inc. All rights reserved.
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
#include "PaintTextStyle.h"

#include "ColorLuminance.h"
#include "DocumentView.h"
#include "FocusController.h"
#include "GraphicsContext.h"
#include "LocalFrame.h"
#include "LocalFrameView.h"
#include "Page.h"
#include "PaintInfo.h"
#include "PlatformDynamicRangeLimit.h"
#include "PlatformRenderTheme.h"
#include "RenderElement.h"
#include "RenderObjectDocument.h"
#include "RenderObjectInlines.h"
#include "RenderText.h"
#include "RenderTheme.h"
#include "RenderView.h"
#include "Settings.h"
#include "StyleComputedStyle+GettersInlines.h"
#include <limits>

#if __has_include(<WebKitAdditions/AXCustomColorModeController.h>)
#include <WebKitAdditions/AXCustomColorModeController.h>
#endif

namespace WebCore {

TextPaintStyle::TextPaintStyle(const Color& color)
    : fillColor(color)
    , strokeColor(color)
{
}

bool TextPaintStyle::operator==(const TextPaintStyle& other) const
{
    return fillColor == other.fillColor && strokeColor == other.strokeColor && emphasisMarkColor == other.emphasisMarkColor
        && strokeWidth == other.strokeWidth && paintOrder == other.paintOrder && lineJoin == other.lineJoin
        && lineCap == other.lineCap && miterLimit == other.miterLimit && maximumColorHeadroom == other.maximumColorHeadroom;
}

namespace Paint {

bool textColorIsLegibleAgainstBackgroundColor(const Color& textColor, const Color& backgroundColor)
{
    // Uses the WCAG 2.0 definition of legibility: a contrast ratio of 4.5:1 or greater.
    // https://www.w3.org/TR/WCAG20/#visual-audio-contrast-contrast
    return contrastRatio(textColor, backgroundColor) >= 4.5;
}

static Color adjustColorForVisibilityOnBackground(const Color& textColor, const Color& backgroundColor)
{
    if (textColorIsLegibleAgainstBackgroundColor(textColor, backgroundColor))
        return textColor;

    auto darkened = textColor.darkened();
    auto lightened = textColor.lightened();
    if (contrastRatio(darkened, backgroundColor) > contrastRatio(lightened, backgroundColor))
        return darkened;
    return lightened;
}

// A punched out background paints as transparent, stranding text that was only legible against it.
static Color adjustColorForPunchedOutBackground(const Color& textColor, const RenderText& renderer, const Style::ComputedStyle& lineStyle)
{
    Ref document = renderer.document();
    if (!document->settings().punchOutWhiteBackgroundsInDarkMode()) [[likely]]
        return textColor;

    // Only content that brought its own color can be stranded; anything inheriting from the editable
    // body is already legible. Checked before walking ancestors below, which is the expensive part.
    if (!lineStyle.hasExplicitlySetColor())
        return textColor;

    RefPtr frameView = document->view();
    if (!frameView)
        return textColor;

    auto styleColorOptions = document->styleColorOptions(&lineStyle, StyleColorOptionsPurpose::Rendering);

    auto backdropColor = frameView->documentBackgroundColor();
    if (!backdropColor.isOpaque())
        backdropColor = RenderTheme::singleton().systemColor(CSSValueID::Canvas, styleColorOptions);

    if (!backdropColor.isValid() || textColorIsLegibleAgainstBackgroundColor(textColor, backdropColor))
        return textColor;

    for (CheckedPtr ancestor = renderer.parent(); ancestor; ancestor = ancestor->parent()) {
        auto backgroundColor = protect(ancestor->style())->visitedDependentUsedBackgroundColor();
        if (!backgroundColor.isVisible())
            continue;

        if (!document->backgroundColorIsPunchedOut(backgroundColor, *ancestor))
            return textColor;

        return RenderTheme::singleton().systemColor(CSSValueID::Canvastext, styleColorOptions);
    }

    return textColor;
}

TextStyle computeTextStyle(const RenderText& renderer, const Style::ComputedStyle& lineStyle, const PaintInfo& paintInfo)
{
    Ref frame = renderer.frame();
    RefPtr frameView = frame->view();
    TextStyle paintStyle;
#if HAVE(SUPPORT_HDR_DISPLAY)
    if (frame->settings().supportHDRDisplayEnabled() && !renderer.document().printing()) {
        auto limit = effectiveDynamicRangeLimit(lineStyle.dynamicRangeLimit().toPlatformDynamicRangeLimit(), renderer.page().shouldSuppressHDR(), PlatformDynamicRangeLimit::standard());
        if (limit == PlatformDynamicRangeLimit::noLimit())
            paintStyle.maximumColorHeadroom = std::numeric_limits<float>::max();
        else if (limit != PlatformDynamicRangeLimit::standard())
            paintStyle.maximumColorHeadroom = headroomForDynamicRangeLimit(limit, std::max(1.f, renderer.page().displayEDRHeadroom().headroom), renderer.page().shouldSuppressHDR());
    }
#endif

    auto viewportSize = frameView ? frameView->size() : IntSize();
    paintStyle.strokeWidth = lineStyle.usedStrokeWidth(viewportSize);
    paintStyle.paintOrder = lineStyle.paintOrder();
    paintStyle.lineJoin = lineStyle.joinStyle();
    paintStyle.lineCap = lineStyle.capStyle();
    paintStyle.miterLimit = lineStyle.strokeMiterLimit().value.value;

    if (paintInfo.forceTextColor()) {
        paintStyle.fillColor = paintInfo.forcedTextColor();
        paintStyle.strokeColor = paintInfo.forcedTextColor();
        paintStyle.emphasisMarkColor = paintInfo.forcedTextColor();
        return paintStyle;
    }

    if (lineStyle.insideDefaultButton()) {
        RefPtr page = renderer.frame().page();
        if (page && page->focusController().isActive()) {
            OptionSet<StyleColorOptions> options;
            if (page->settings().useSystemAppearance())
                options.add(StyleColorOptions::UseSystemAppearance);
            paintStyle.fillColor = RenderTheme::singleton().defaultButtonTextColor(options);
            return paintStyle;
        }
    }

    if (lineStyle.insideSubmitButton()) {
        RefPtr page = renderer.frame().page();
        auto focusControllerActive = true;
#if PLATFORM(MAC)
        focusControllerActive = page && page->focusController().isActive();
#endif
        if (focusControllerActive) {
            paintStyle.fillColor = RenderTheme::singleton().submitButtonTextColor(renderer);
            return paintStyle;
        }
    }

    paintStyle.fillColor = lineStyle.visitedDependentTextFillColorApplyingColorFilter(paintInfo.paintBehavior);
    paintStyle.fillColor = adjustColorForPunchedOutBackground(paintStyle.fillColor, renderer, lineStyle);

    bool forceBackgroundToWhite = false;
    if (frame->document() && frame->document()->printing()) {
        if (lineStyle.printColorAdjust() == PrintColorAdjust::Economy)
            forceBackgroundToWhite = true;

        if (frame->settings().shouldPrintBackgrounds())
            forceBackgroundToWhite = false;

        if (forceBackgroundToWhite) {
            // background-clip: text on the parent paints its background through the text.
            if (Style::hasAnyBackgroundClipText(renderer.parent()->style().backgroundLayers()))
                paintStyle.fillColor = Color::black;
        }
    }

    // Make the text fill color legible against a white background
    if (forceBackgroundToWhite)
        paintStyle.fillColor = adjustColorForVisibilityOnBackground(paintStyle.fillColor, Color::white);

    paintStyle.strokeColor = lineStyle.usedStrokeColorApplyingColorFilter();

    // Make the text stroke color legible against a white background
    if (forceBackgroundToWhite)
        paintStyle.strokeColor = adjustColorForVisibilityOnBackground(paintStyle.strokeColor, Color::white);

    paintStyle.emphasisMarkColor = lineStyle.visitedDependentTextEmphasisColorApplyingColorFilter();

    // Make the text stroke color legible against a white background
    if (forceBackgroundToWhite)
        paintStyle.emphasisMarkColor = adjustColorForVisibilityOnBackground(paintStyle.emphasisMarkColor, Color::white);

#if ENABLE(ADAPTIVE_DARK_MODE)
    if (!forceBackgroundToWhite && frame->settings().axCustomColorModeEnabled())
        AXCustomColorModeController::adjustTextPaintStyle(renderer, paintStyle, lineStyle, paintInfo.paintBehavior);
#endif

    return paintStyle;
}

TextStyle computeTextSelectionStyle(const TextStyle& textPaintStyle, const RenderText& renderer, const Style::ComputedStyle& lineStyle, const PaintInfo& paintInfo, Style::TextShadows& selectionShadow)
{
    TextStyle selectionPaintStyle = textPaintStyle;

#if ENABLE(TEXT_SELECTION)
    Color foreground = paintInfo.forceTextColor() ? paintInfo.forcedTextColor() : renderer.selectionForegroundColor();
    if (foreground.isValid() && foreground != selectionPaintStyle.fillColor)
        selectionPaintStyle.fillColor = foreground;

    Color emphasisMarkForeground = paintInfo.forceTextColor() ? paintInfo.forcedTextColor() : renderer.selectionEmphasisMarkColor();
    if (emphasisMarkForeground.isValid() && emphasisMarkForeground != selectionPaintStyle.emphasisMarkColor)
        selectionPaintStyle.emphasisMarkColor = emphasisMarkForeground;

    RefPtr view = renderer.frame().view();
    if (CheckedPtr pseudoStyle = renderer.selectionPseudoStyle()) {
        selectionPaintStyle.hasExplicitlySetFillColor = pseudoStyle->hasExplicitlySetColor();
        selectionShadow = paintInfo.forceTextColor() ? Style::TextShadows { CSS::Keyword::None { } } : pseudoStyle->textShadow();
        auto viewportSize = view ? view->size() : IntSize();
        float strokeWidth = pseudoStyle->usedStrokeWidth(viewportSize);
        if (strokeWidth != selectionPaintStyle.strokeWidth)
            selectionPaintStyle.strokeWidth = strokeWidth;

        Color stroke = paintInfo.forceTextColor() ? paintInfo.forcedTextColor() : pseudoStyle->usedStrokeColor();
        if (stroke != selectionPaintStyle.strokeColor)
            selectionPaintStyle.strokeColor = stroke;
    } else
        selectionShadow = paintInfo.forceTextColor() ? Style::TextShadows { CSS::Keyword::None { } } : lineStyle.textShadow();
#else
    UNUSED_PARAM(renderer);
    UNUSED_PARAM(lineStyle);
    UNUSED_PARAM(paintInfo);
    selectionShadow = paintInfo.forceTextColor() ? Style::TextShadows { CSS::Keyword::None { } } : lineStyle.textShadow();
#endif
    return selectionPaintStyle;
}

static Color textColorWithHeadroom(const Color& color, float headroom)
{
#if HAVE(SUPPORT_HDR_DISPLAY)
    if (color.isRec2100Color() && color.headroom() > headroom) {
        auto linear = color.toColorTypeLossy<ExtendedRec2100Linear<float>>().resolved();
        // Scale the channels together to preserve chromaticity when reducing brightness.
        float scale = headroom / std::max({ linear.red, linear.green, linear.blue });
        return Color { ExtendedRec2100Linear<float> { linear.red * scale, linear.green * scale, linear.blue * scale, linear.alpha } };
    }
#else
    UNUSED_PARAM(headroom);
#endif
    return color;
}

void updateGraphicsContext(GraphicsContext& context, const TextStyle& paintStyle, FillColorType fillColorType)
{
    TextDrawingModeFlags mode = context.textDrawingMode();
    TextDrawingModeFlags newMode = mode;
    if (paintStyle.strokeWidth > 0 && paintStyle.strokeColor.isVisible())
        newMode.add(TextDrawingMode::Stroke);
    if (mode != newMode) {
        context.setTextDrawingMode(newMode);
        mode = newMode;
    }

    Color fillColor = textColorWithHeadroom(fillColorType == FillColorType::EmphasisMark ? paintStyle.emphasisMarkColor : paintStyle.fillColor, paintStyle.maximumColorHeadroom);
    if (mode.contains(TextDrawingMode::Fill) && (fillColor != context.fillColor()))
        context.setFillColor(fillColor);

    if (mode & TextDrawingMode::Stroke) {
        auto strokeColor = textColorWithHeadroom(paintStyle.strokeColor, paintStyle.maximumColorHeadroom);
        if (strokeColor != context.strokeColor())
            context.setStrokeColor(strokeColor);
        if (paintStyle.strokeWidth != context.strokeThickness())
            context.setStrokeThickness(paintStyle.strokeWidth);
        context.setLineJoin(paintStyle.lineJoin);
        context.setLineCap(paintStyle.lineCap);
        if (paintStyle.lineJoin == LineJoin::Miter)
            context.setMiterLimit(paintStyle.miterLimit);
    }
}

} // namespace Paint
} // namespace WebCore
