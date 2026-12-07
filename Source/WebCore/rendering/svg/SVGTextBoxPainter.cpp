/*
 * Copyright (c) 2024 Apple Inc. All rights reserved.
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
 * THIS SOFTWARE IS PROVIDED BY APPLE INC. ``AS IS'' AND ANY
 * EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
 * IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR
 * PURPOSE ARE DISCLAIMED.  IN NO EVENT SHALL APPLE INC. OR
 * CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL,
 * EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO,
 * PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR
 * PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY
 * OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
 * OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

#include "config.h"
#include "SVGTextBoxPainter.h"

#include "FontCascadeInlines.h"
#include "GraphicsContext.h"
#include "GraphicsContextStateSaver.h"
#include "LegacyRenderSVGResourceSolidColor.h"
#include "OutlinePainter.h"
#include "RenderElementInlines.h"
#include "RenderObjectDocument.h"
#include "RenderSVGInlineText.h"
#include "RenderSVGText.h"
#include "SVGPaintServerHandlingInlines.h"
#include "SVGResourcesCache.h"
#include "SVGTextFragment.h"
#include "Settings.h"
#include "StyleAppleColorFilter.h"
#include "StyleComputedStyle+GettersInlines.h"
#include "StyleTextShadow.h"
#include "TextPainter.h"

namespace WebCore {

SVGTextBoxPainter::SVGTextBoxPainter(const LayoutIntegration::InlineContent& inlineContent, size_t boxIndex, PaintInfo& paintInfo, const LayoutPoint& paintOffset)
    : m_textBox(inlineContent, boxIndex)
    , m_renderer(m_textBox.renderer())
    , m_parentRenderer(textBoxIterator()->parentInlineBox()->renderer())
    , m_paintInfo(paintInfo)
    , m_selectableRange(m_textBox.selectableRange())
    , m_paintOffset(paintOffset)
    , m_haveSelection(!m_renderer->document().printing() && m_renderer->view().selection().highlightStateForTextBox(m_renderer, m_selectableRange) != RenderObject::HighlightState::None)
{
}

InlineIterator::SVGTextBoxIterator SVGTextBoxPainter::textBoxIterator() const
{
    return { m_textBox };
}

FloatRect selectionRectForTextFragment(const RenderSVGInlineText& renderer, TextDirection direction, const SVGTextFragment& fragment, unsigned startPosition, unsigned endPosition, const Style::ComputedStyle& style)
{
    ASSERT(startPosition < endPosition);

    float scalingFactor = renderer.scalingFactor();
    ASSERT(scalingFactor);

    auto& scaledFont = renderer.scaledFont();
    const FontMetrics& scaledFontMetrics = scaledFont.metricsOfPrimaryFont();
    FloatPoint textOrigin(fragment.x, fragment.y);
    if (scalingFactor != 1)
        textOrigin.scale(scalingFactor);

    textOrigin.move(0, -scaledFontMetrics.ascent());

    LayoutRect selectionRect { textOrigin, LayoutSize(0, LayoutUnit(fragment.height * scalingFactor)) };
    TextRun run = constructTextRun(renderer.text(), direction, style, fragment);
    scaledFont.adjustSelectionRectForText(false, run, selectionRect, startPosition, endPosition);
    FloatRect snappedSelectionRect = snapRectToDevicePixelsWithWritingDirection(selectionRect, renderer.document().deviceScaleFactor(), run.ltr());
    if (scalingFactor == 1)
        return snappedSelectionRect;

    snappedSelectionRect.scale(1 / scalingFactor);
    return snappedSelectionRect;
}

NODELETE static inline bool textShouldBePainted(const RenderSVGInlineText& textRenderer)
{
    return textRenderer.scaledFont().size() >= 0.5;
}

void SVGTextBoxPainter::paintSelectionBackground()
{
    ASSERT(m_paintInfo.shouldPaintWithinRoot(renderer()));
    ASSERT(m_paintInfo.phase == PaintPhase::Foreground || m_paintInfo.phase == PaintPhase::Selection);

    if (renderer().usedStyle().visibility() != UsedVisibility::Visible)
        return;

    ASSERT(!parentRenderer().document().printing());

    // Determine whether or not we're selected.
    bool paintSelectedTextOnly = m_paintInfo.phase == PaintPhase::Selection;
    if (!m_haveSelection || paintSelectedTextOnly)
        return;

    Color backgroundColor = renderer().selectionBackgroundColor();
    if (!backgroundColor.isVisible())
        return;

    if (!textShouldBePainted(renderer()))
        return;

    CheckedRef style = renderer().style();

    auto [startPosition, endPosition] = selectionStartEnd();

    unsigned fragmentStartPosition = 0;
    unsigned fragmentEndPosition = 0;
    AffineTransform fragmentTransform;
    for (auto& fragment : textBoxIterator()->textFragments()) {
        ASSERT(!m_legacyPaintingResource);

        fragmentStartPosition = startPosition;
        fragmentEndPosition = endPosition;
        if (!mapStartEndPositionsIntoFragmentCoordinates(m_textBox.start(), fragment, fragmentStartPosition, fragmentEndPosition))
            continue;

        GraphicsContextStateSaver stateSaver(m_paintInfo.context());
        fragment.buildFragmentTransform(fragmentTransform);
        if (!fragmentTransform.isIdentity())
            m_paintInfo.context().concatCTM(fragmentTransform);

        m_paintInfo.context().setFillColor(backgroundColor);
        m_paintInfo.context().fillRect(selectionRectForTextFragment(renderer(), m_textBox.direction(), fragment, fragmentStartPosition, fragmentEndPosition, style), backgroundColor);

        m_paintingResourceMode = { };
    }

    ASSERT(!m_legacyPaintingResource);
}

void SVGTextBoxPainter::paint()
{
    ASSERT(m_paintInfo.shouldPaintWithinRoot(renderer()));
    ASSERT(m_paintInfo.phase == PaintPhase::Foreground || m_paintInfo.phase == PaintPhase::Selection);

    if (renderer().usedStyle().visibility() != UsedVisibility::Visible)
        return;

    // Note: We're explicitly not supporting composition & custom underlines and custom highlighters - unlike TextBoxPainter.
    // If we ever need that for SVG, it's very easy to refactor and reuse the code.

    auto& parentRenderer = this->parentRenderer();

    bool paintSelectedTextOnly = m_paintInfo.phase == PaintPhase::Selection;
    bool shouldPaintSelectionHighlight = !(m_paintInfo.paintBehavior.contains(PaintBehavior::SkipSelectionHighlight));
    bool hasSelection = !parentRenderer.document().printing() && m_haveSelection;
    if (!hasSelection && paintSelectedTextOnly)
        return;

    if (!textShouldBePainted(renderer()))
        return;

    CheckedRef style = renderer().style();

    bool hasFill = !style->fill().isNone();
    bool hasVisibleStroke = !style->stroke().isNone() && style->strokeWidth().isPossiblyPositive();

    CheckedPtr<const Style::ComputedStyle> selectionStyle = style.ptr();
    if (hasSelection && shouldPaintSelectionHighlight) {
        selectionStyle = parentRenderer.lazyPseudoElementStyle({ PseudoElementType::Selection });
        if (selectionStyle) {
            if (!hasFill)
                hasFill = !selectionStyle->fill().isNone();
            if (!hasVisibleStroke)
                hasVisibleStroke = !selectionStyle->stroke().isNone() && selectionStyle->strokeWidth().isPossiblyPositive();
        } else
            selectionStyle = style.ptr();
    }

    if (renderer().view().frameView().paintBehavior().contains(PaintBehavior::RenderingSVGClipOrMask)) {
        hasFill = true;
        hasVisibleStroke = false;
    }

    AffineTransform fragmentTransform;
    for (auto& fragment : textBoxIterator()->textFragments()) {
        ASSERT(!m_legacyPaintingResource);

        GraphicsContextStateSaver stateSaver(m_paintInfo.context());
        fragment.buildFragmentTransform(fragmentTransform);
        if (!fragmentTransform.isIdentity())
            m_paintInfo.context().concatCTM(fragmentTransform);

        // Spec: All text decorations except line-through should be drawn before the text is filled and stroked; thus, the text is rendered on top of these decorations.
        auto decorations = style->textDecorationLineInEffect();
        if (decorations.hasUnderline())
            paintDecoration(Style::TextDecorationLine::Flag::Underline, fragment);
        if (decorations.hasOverline())
            paintDecoration(Style::TextDecorationLine::Flag::Overline, fragment);

        for (auto type : style->paintOrder()) {
            switch (type) {
            case Style::PaintType::Fill:
                if (!hasFill)
                    continue;
                m_paintingResourceMode = { RenderSVGResourceMode::ApplyToFill, RenderSVGResourceMode::ApplyToText };
                ASSERT(selectionStyle);
                paintText(style, *selectionStyle, fragment, hasSelection, paintSelectedTextOnly);
                break;
            case Style::PaintType::Stroke:
                if (!hasVisibleStroke)
                    continue;
                m_paintingResourceMode = { RenderSVGResourceMode::ApplyToStroke, RenderSVGResourceMode::ApplyToText };
                ASSERT(selectionStyle);
                paintText(style, *selectionStyle, fragment, hasSelection, paintSelectedTextOnly);
                break;
            case Style::PaintType::Markers:
                continue;
            }
        }

        // Spec: Line-through should be drawn after the text is filled and stroked; thus, the line-through is rendered on top of the text.
        if (decorations.hasLineThrough())
            paintDecoration(Style::TextDecorationLine::Flag::LineThrough, fragment);

        m_paintingResourceMode = { };
    }

    // Finally, paint the outline if any.
    if (protect(parentRenderer.style())->hasOutline()) {
        if (parentRenderer.isInlineBox())
            Paint::OutlinePainter { m_paintInfo }.paintOutline(parentRenderer, m_paintOffset);
    }

    ASSERT(!m_legacyPaintingResource);
}

bool SVGTextBoxPainter::acquirePaintingResource(SVGPaintServerHandling& paintServerHandling, float scalingFactor, const RenderBoxModelObject& renderer, const Style::ComputedStyle& style)
{
    ASSERT(scalingFactor);
    ASSERT(!paintingResourceMode().isEmpty());
    ASSERT(renderer.document().settings().layerBasedSVGEngineEnabled());

    auto& context = paintServerHandling.context();
    if (paintingResourceMode().contains(RenderSVGResourceMode::ApplyToFill)) {
        if (!paintServerHandling.preparePaintOperation<SVGPaintServerHandling::Operation::Fill>(parentRenderer(), style))
            return false;
        context.save();
        context.setTextDrawingMode(TextDrawingMode::Fill);
    } else if (paintingResourceMode().contains(RenderSVGResourceMode::ApplyToStroke)) {
        if (!paintServerHandling.preparePaintOperation<SVGPaintServerHandling::Operation::Stroke>(parentRenderer(), style))
            return false;
        context.save();
        context.setTextDrawingMode(TextDrawingMode::Stroke);

        if (renderer.style().vectorEffect() == VectorEffect::NonScalingStroke) {
            if (auto nonScalingStrokeScale = RenderSVGInlineText::computeNonScalingStrokeScaleForRenderer(renderer); nonScalingStrokeScale > 0)
                scalingFactor /= nonScalingStrokeScale;
        }

        if (scalingFactor != 1.0)
            context.setStrokeThickness(context.strokeThickness() * scalingFactor);
    }

    if (context.fillGradient() || context.strokeGradient() || context.fillPattern() || context.strokePattern()) {
        context.beginTransparencyLayer(1);
        context.setCompositeOperation(CompositeOperator::SourceOver);
    }

    return true;
}

void SVGTextBoxPainter::releasePaintingResource(SVGPaintServerHandling& paintServerHandling)
{
    auto& context = paintServerHandling.context();

    if (context.fillGradient() || context.strokeGradient() || context.fillPattern() || context.strokePattern())
        context.endTransparencyLayer();

    context.restore();
}

bool SVGTextBoxPainter::acquireLegacyPaintingResource(GraphicsContext*& context, float scalingFactor, RenderBoxModelObject& renderer, const Style::ComputedStyle& style)
{
    ASSERT(scalingFactor);
    ASSERT(paintingResourceMode().containsAny({ RenderSVGResourceMode::ApplyToFill, RenderSVGResourceMode::ApplyToStroke }));

    Color fallbackColor;
    if (paintingResourceMode().contains(RenderSVGResourceMode::ApplyToFill))
        m_legacyPaintingResource = LegacyRenderSVGResource::fillPaintingResource(renderer, style, fallbackColor);
    else if (paintingResourceMode().contains(RenderSVGResourceMode::ApplyToStroke))
        m_legacyPaintingResource = LegacyRenderSVGResource::strokePaintingResource(renderer, style, fallbackColor);

    if (!m_legacyPaintingResource)
        return false;

    if (!resourceWasApplied(m_legacyPaintingResource->applyResource(renderer, style, context, paintingResourceMode()))) {
        if (!fallbackColor.isValid()) {
            m_legacyPaintingResource = nullptr;
            return false;
        }

        auto* fallbackResource = LegacyRenderSVGResource::sharedSolidPaintingResource();
        fallbackResource->setColor(fallbackColor);

        m_legacyPaintingResource = fallbackResource;
        if (!resourceWasApplied(m_legacyPaintingResource->applyResource(renderer, style, context, paintingResourceMode()))) {
            m_legacyPaintingResource = nullptr;
            return false;
        }
    }

    if (paintingResourceMode().contains(RenderSVGResourceMode::ApplyToStroke)) {
        if (renderer.style().vectorEffect() == VectorEffect::NonScalingStroke) {
            if (auto nonScalingStrokeScale = RenderSVGInlineText::computeNonScalingStrokeScaleForRenderer(renderer); nonScalingStrokeScale > 0)
                scalingFactor /= nonScalingStrokeScale;
        }

        if (scalingFactor != 1.0)
            context->setStrokeThickness(context->strokeThickness() * scalingFactor);
    }

    return true;
}

void SVGTextBoxPainter::adjustPaintServerForTextScale(GraphicsContext& context, float scalingFactor)
{
    // Text painting removes the scaling part of the context transform, see paintTextWithShadows
    // and paintDecorationWithStyle. Scale the pattern accordingly, so that it tiles in user space
    // like it does for shapes.
    if (scalingFactor == 1)
        return;
    if (paintingResourceMode().contains(RenderSVGResourceMode::ApplyToFill)) {
        if (RefPtr pattern = context.fillPattern())
            context.setFillPattern(pattern->scaled(scalingFactor));
    }
    if (paintingResourceMode().contains(RenderSVGResourceMode::ApplyToStroke)) {
        if (RefPtr pattern = context.strokePattern())
            context.setStrokePattern(pattern->scaled(scalingFactor));
    }
}

void SVGTextBoxPainter::releaseLegacyPaintingResource(GraphicsContext*& context, const Path* path)
{
    ASSERT(m_legacyPaintingResource);

    m_legacyPaintingResource->postApplyResource(const_cast<RenderBoxModelObject&>(parentRenderer()), context, paintingResourceMode(), path, /*LegacyRenderSVGShape*/ nullptr);
    m_legacyPaintingResource = nullptr;
}

bool mapStartEndPositionsIntoFragmentCoordinates(unsigned textBoxStart, const SVGTextFragment& fragment, unsigned& startPosition, unsigned& endPosition)
{
    unsigned startFragment = fragment.characterOffset - textBoxStart;
    unsigned endFragment = startFragment + fragment.length;

    // Find intersection between the intervals: [startFragment..endFragment) and [startPosition..endPosition)
    startPosition = std::max(startFragment, startPosition);
    endPosition = std::min(endFragment, endPosition);

    if (startPosition >= endPosition)
        return false;

    startPosition -= startFragment;
    endPosition -= startFragment;

    return true;
}

NODELETE static inline float positionOffsetForDecoration(Style::TextDecorationLine decoration, const FontMetrics& fontMetrics, float thickness)
{
    // FIXME: For SVG Fonts we need to use the attributes defined in the <font-face> if specified.
    // Compatible with Batik/Opera.
    const float ascent = fontMetrics.ascent();
    if (decoration == Style::TextDecorationLine::Flag::Underline)
        return ascent + thickness * 1.5f;
    if (decoration == Style::TextDecorationLine::Flag::Overline)
        return thickness;
    if (decoration == Style::TextDecorationLine::Flag::LineThrough)
        return ascent * 5 / 8.0f;

    ASSERT_NOT_REACHED();
    return 0.0f;
}

NODELETE static inline float thicknessForDecoration(Style::TextDecorationLine, const FontCascade& font)
{
    // FIXME: For SVG Fonts we need to use the attributes defined in the <font-face> if specified.
    // Compatible with Batik/Opera
    return font.size() / 20.0f;
}

void SVGTextBoxPainter::paintDecoration(Style::TextDecorationLine decoration, const SVGTextFragment& fragment)
{
    if (renderer().style().textDecorationLineInEffect().isNone())
        return;

    // Find out which render style defined the text-decoration, as its fill/stroke properties have to be used for drawing instead of ours.

    auto decorationRenderer = [&]  {
        auto parentBox = textBoxIterator()->parentInlineBox();

        // Lookup first render object in parent hierarchy which has text-decoration set.
        CheckedPtr<const RenderBoxModelObject> renderer = nullptr;
        while (parentBox) {
            renderer = &parentBox->renderer();

            if (!renderer->style().textDecorationLine().isNone())
                break;

            parentBox = parentBox->parentInlineBox();
        }

        return renderer;
    }();

    ASSERT(decorationRenderer);

    CheckedRef decorationStyle = decorationRenderer->style();

    if (decorationRenderer->usedStyle().visibility() == UsedVisibility::Hidden)
        return;

    for (auto type : renderer().style().paintOrder()) {
        switch (type) {
        case Style::PaintType::Fill:
            if (!decorationStyle->fill().isNone()) {
                m_paintingResourceMode = RenderSVGResourceMode::ApplyToFill;
                paintDecorationWithStyle(decoration, fragment, *decorationRenderer);
            }
            break;
        case Style::PaintType::Stroke:
            if (!decorationStyle->stroke().isNone() && decorationStyle->strokeWidth().isPossiblyPositive()) {
                m_paintingResourceMode = RenderSVGResourceMode::ApplyToStroke;
                paintDecorationWithStyle(decoration, fragment, *decorationRenderer);
            }
            break;
        case Style::PaintType::Markers:
            break;
        default:
            ASSERT_NOT_REACHED();
        }
    }
}

void SVGTextBoxPainter::paintDecorationWithStyle(Style::TextDecorationLine decoration, const SVGTextFragment& fragment, const RenderBoxModelObject& decorationRenderer)
{
    ASSERT(!m_legacyPaintingResource);
    ASSERT(!paintingResourceMode().isEmpty());

    auto& context = m_paintInfo.context();
    CheckedRef decorationStyle = decorationRenderer.style();

    float scalingFactor = 1;
    FontCascade scaledFont;
    RenderSVGInlineText::computeNewScaledFontForStyle(decorationRenderer, decorationStyle, scalingFactor, scaledFont);
    ASSERT(scalingFactor);

    // The initial y value refers to overline position.
    float thickness = thicknessForDecoration(decoration, scaledFont);

    if (fragment.width <= 0 || thickness <= 0)
        return;

    FloatPoint decorationOrigin(fragment.x, fragment.y);
    float width = fragment.width;
    const FontMetrics& scaledFontMetrics = scaledFont.metricsOfPrimaryFont();

    GraphicsContextStateSaver stateSaver(context);
    if (scalingFactor != 1) {
        width *= scalingFactor;
        decorationOrigin.scale(scalingFactor);
        context.scale(1 / scalingFactor);
    }

    decorationOrigin.move(0, -scaledFontMetrics.ascent() + positionOffsetForDecoration(decoration, scaledFontMetrics, thickness));

    Path path;
    path.addRect(FloatRect(decorationOrigin, FloatSize(width, thickness)));

    if (decorationRenderer.document().settings().layerBasedSVGEngineEnabled()) {
        SVGPaintServerHandling paintServerHandling { context };
        if (acquirePaintingResource(paintServerHandling, scalingFactor, decorationRenderer, decorationStyle)) {
            adjustPaintServerForTextScale(context, scalingFactor);

            if (paintingResourceMode().contains(RenderSVGResourceMode::ApplyToFill))
                context.fillPath(path);
            else if (paintingResourceMode().contains(RenderSVGResourceMode::ApplyToStroke))
                context.strokePath(path);

            releasePaintingResource(paintServerHandling);
        }
        return;
    }

    GraphicsContext* usedContext = &context;
    if (acquireLegacyPaintingResource(usedContext, scalingFactor, const_cast<RenderBoxModelObject&>(decorationRenderer), decorationStyle)) {
        adjustPaintServerForTextScale(*usedContext, scalingFactor);
        releaseLegacyPaintingResource(usedContext, &path);
    }
}

void SVGTextBoxPainter::paintTextWithShadows(const Style::ComputedStyle& style, TextRun& textRun, const SVGTextFragment& fragment, const FloatSize& runOffset, unsigned startPosition, unsigned endPosition)
{
    auto& context = m_paintInfo.context();

    float scalingFactor = renderer().scalingFactor();
    ASSERT(scalingFactor);

    auto& scaledFont = renderer().scaledFont();
    const auto& shadows = style.textShadow();

    FloatPoint textOrigin(fragment.x, fragment.y);
    FloatSize textSize(fragment.width, fragment.height);

    if (scalingFactor != 1) {
        textOrigin.scale(scalingFactor);
        textSize.scale(scalingFactor);
    }

    FloatRect shadowRect(FloatPoint(textOrigin.x(), textOrigin.y() - scaledFont.metricsOfPrimaryFont().ascent()), textSize);

    GraphicsContext* usedContext = &context;
    SVGPaintServerHandling paintServerHandling { context };

    auto prepareGraphicsContext = [&]() -> bool {
        if (renderer().document().settings().layerBasedSVGEngineEnabled())
            return acquirePaintingResource(paintServerHandling, scalingFactor, parentRenderer(), style);
        return acquireLegacyPaintingResource(usedContext, scalingFactor, const_cast<RenderBoxModelObject&>(parentRenderer()), style);
    };

    auto restoreGraphicsContext = [&]() {
        if (renderer().document().settings().layerBasedSVGEngineEnabled()) {
            releasePaintingResource(paintServerHandling);
            return;
        }
        releaseLegacyPaintingResource(usedContext, /* path */nullptr);
    };

    auto draw = [&](const Style::TextShadow* shadow, bool lastShadowInIteration) -> bool {
        if (!prepareGraphicsContext())
            return false;

        {
            // Optimized code path to support gradient/pattern fill/stroke on text without using temporary ImageBuffers / masking.
            RefPtr<const Gradient> gradient;
            RefPtr<const Pattern> pattern;
            if (renderer().document().settings().layerBasedSVGEngineEnabled()) {
                CheckedPtr textRootBlock = RenderSVGText::locateRenderSVGTextAncestor(renderer());
                ASSERT(textRootBlock);

                AffineTransform gradientSpaceTransform;
                if (paintingResourceMode().contains(RenderSVGResourceMode::ApplyToFill)) {
                    gradient = usedContext->fillGradient();
                    gradientSpaceTransform = usedContext->fillGradientSpaceTransform();
                    pattern = usedContext->fillPattern();
                } else {
                    gradient = usedContext->strokeGradient();
                    gradientSpaceTransform = usedContext->strokeGradientSpaceTransform();
                    pattern = usedContext->strokePattern();
                }

                ASSERT(!(gradient && pattern));
                if (gradient || pattern) {
                    if (gradient)
                        usedContext->fillRect(textRootBlock->repaintRectInLocalCoordinates(), *gradient, gradientSpaceTransform);
                    else {
                        // FIXME: should be fillRect(const FloatRect&, Pattern&) on GraphicsContext.
                        GraphicsContextStateSaver stateSaver(*usedContext);
                        if (usedContext->strokePattern())
                            usedContext->setFillPattern(*usedContext->strokePattern());
                        usedContext->fillRect(textRootBlock->repaintRectInLocalCoordinates());
                    }
                    usedContext->setCompositeOperation(CompositeOperator::DestinationIn);
                    usedContext->beginTransparencyLayer(1);
                }
            }

            Paint::ShadowApplier shadowApplier(style, *usedContext, shadow, Style::AppleColorFilter::none(), shadowRect, lastShadowInIteration);

            if (!shadowApplier.didSaveContext())
                usedContext->save();

            usedContext->scale(1 / scalingFactor);
            if (gradient || pattern) {
                // The glyphs act only as an alpha mask for the paint server painted above. Draw
                // them opaque, so that the paint server's own alpha is not applied a second time.
                if (paintingResourceMode().contains(RenderSVGResourceMode::ApplyToFill))
                    usedContext->setFillColor(Color::black);
                if (paintingResourceMode().contains(RenderSVGResourceMode::ApplyToStroke))
                    usedContext->setStrokeColor(Color::black);
            } else
                adjustPaintServerForTextScale(*usedContext, scalingFactor);

            scaledFont.drawText(*usedContext, textRun, textOrigin - runOffset + shadowApplier.extraOffset(), startPosition, endPosition);

            if (!shadowApplier.didSaveContext())
                usedContext->restore();

            if (gradient || pattern)
                usedContext->endTransparencyLayer();
        }

        restoreGraphicsContext();

        return true;
    };

    if (shadows.isNone()) {
        draw(nullptr, false);
        return;
    }

    for (const auto& shadow : shadows) {
        if (!draw(&shadow, &shadow == &shadows.last()))
            return;
    }
}

static std::pair<unsigned, unsigned> shapingRunRange(const RenderSVGInlineText& renderer, const SVGTextFragment& fragment)
{
    unsigned start = 0;
    unsigned end = renderer.text().length();
    for (auto& run : renderer.shapingRuns()) {
        if (run.start > fragment.characterOffset) {
            end = run.start;
            break;
        }
        start = run.start;
    }
    ASSERT(fragment.characterOffset + fragment.length <= end);
    return { start, end - start };
}

void SVGTextBoxPainter::paintText(const Style::ComputedStyle& style, const Style::ComputedStyle& selectionStyle, const SVGTextFragment& fragment, bool hasSelection, bool paintSelectedTextOnly)
{
    unsigned startPosition = 0;
    unsigned endPosition = 0;
    if (hasSelection) {
        std::tie(startPosition, endPosition) = selectionStartEnd();
        hasSelection = mapStartEndPositionsIntoFragmentCoordinates(m_textBox.start(), fragment, startPosition, endPosition);
    }

    // A fragment is shaped with the rest of its shaping run, as in layout, so that its characters keep their contextual forms.
    auto [runStart, runLength] = shapingRunRange(renderer(), fragment);
    TextRun textRun = constructTextRun(StringView(renderer().text()).substring(runStart, runLength), m_textBox.direction(), style);
    auto fragmentStart = fragment.characterOffset - runStart;
    auto fragmentEnd = fragmentStart + fragment.length;
    auto& scaledFont = renderer().scaledFont();
    auto runOffset = WebCore::size(scaledFont.layoutText(scaledFont.codePath(textRun, fragmentStart, fragmentEnd), textRun, fragmentStart, fragmentEnd).glyphBuffer.initialAdvance());

    // Fast path if there is no selection, just draw the whole chunk part using the regular style
    if (!hasSelection || startPosition >= endPosition) {
        paintTextWithShadows(style, textRun, fragment, runOffset, fragmentStart, fragmentEnd);
        return;
    }

    // Eventually draw text using regular style until the start position of the selection
    if (startPosition > 0 && !paintSelectedTextOnly)
        paintTextWithShadows(style, textRun, fragment, runOffset, fragmentStart, fragmentStart + startPosition);

    // Draw text using selection style from the start to the end position of the selection
    {
        SVGResourcesCache::SetStyleForScope temporaryStyleChange(const_cast<RenderBoxModelObject&>(parentRenderer()), style, selectionStyle);
        paintTextWithShadows(selectionStyle, textRun, fragment, runOffset, fragmentStart + startPosition, fragmentStart + endPosition);
    }

    // Eventually draw text using regular style from the end position of the selection to the end of the current chunk part
    if (endPosition < fragment.length && !paintSelectedTextOnly)
        paintTextWithShadows(style, textRun, fragment, runOffset, fragmentStart + endPosition, fragmentEnd);
}

TextRun constructTextRun(StringView text, TextDirection direction, const Style::ComputedStyle& style)
{
    TextRun run(text,
        0, /* xPos, only relevant with allowTabs=true */
        0, /* padding, only relevant for justified text, not relevant for SVG */
        ExpansionBehavior::allowRightOnly(),
        direction,
        style.rtlOrdering() == Order::Visual /* directionalOverride */);

    // We handle letter & word spacing ourselves.
    run.disableSpacing();
    return run;
}

TextRun constructTextRun(StringView text, TextDirection direction, const Style::ComputedStyle& style, const SVGTextFragment& fragment)
{
    return constructTextRun(text.substring(fragment.characterOffset, fragment.length), direction, style);
}

std::pair<unsigned, unsigned> SVGTextBoxPainter::selectionStartEnd() const
{
    return m_renderer->view().selection().rangeForTextBox(m_renderer, m_selectableRange);
}

}
