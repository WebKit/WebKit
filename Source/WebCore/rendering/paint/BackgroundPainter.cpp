/*
 * Copyright (C) 1999 Lars Knoll (knoll@kde.org)
 *           (C) 1999 Antti Koivisto (koivisto@kde.org)
 *           (C) 2005 Allan Sandfeld Jensen (kde@carewolf.com)
 *           (C) 2005, 2006 Samuel Weinig (sam.weinig@gmail.com)
 * Copyright (C) 2005-2026 Apple Inc. All rights reserved.
 * Copyright (C) 2010-2013 Google Inc. All rights reserved.
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Library General Public
 * License as published by the Free Software Foundation; either
 * version 2 of the License, or (at your option) any later version.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Library General Public License for more details.
 *
 * You should have received a copy of the GNU Library General Public License
 * along with this library; see the file COPYING.LIB.  If not, write to
 * the Free Software Foundation, Inc., 51 Franklin Street, Fifth Floor,
 * Boston, MA 02110-1301, USA.
 *
 */

#include "config.h"
#include "BackgroundPainter.h"

#include "BorderPainter.h"
#include "BorderShapePainter.h"
#include "CachedImage.h"
#include "ColorBlending.h"
#include "ContainerNodeInlines.h"
#include "DisplayIteratorBox.h"
#include "FloatRoundedRect.h"
#include "GeometryUtilities.h"
#include "GraphicsContext.h"
#include "ImageBuffer.h"
#include "InlineIteratorInlineBox.h"
#include "MediaQueryFeatures.h"
#include "NativeImage.h"
#include "ObjectSizeNegotiation.h"
#include "PaintDispatcher.h"
#include "PaintInfo.h"
#include "RenderBoxInlines.h"
#include "RenderBoxModelObjectInlines.h"
#include "RenderElementInlines.h"
#include "RenderElementStyleInlines.h"
#include "RenderImage.h"
#include "RenderLayer.h"
#include "RenderLayerBacking.h"
#include "RenderObjectInlines.h"
#include "RenderTableCell.h"
#include "RenderView.h"
#include "Settings.h"
#include "StyleBackgroundImageSizing.h"
#include "StyleBoxShadow.h"
#include "StyleMaskImageSizing.h"
#include "StylePrimitiveNumericTypes+Evaluation.h"
#include "TextBoxPainter.h"
#include <cmath>

#if ENABLE(ADAPTIVE_DARK_MODE)
#include <WebKitAdditions/AXCustomColorModeController.h>
#include <WebKitAdditions/BackgroundPainterAdditions.cpp>
#endif

namespace WebCore {
namespace Paint {

static constexpr LayoutUnit minimumInvertedColorsPhotoExtent { 64 };
static constexpr float minimumInvertedColorsPhotoArea = 160 * 160;

// Smart Invert inverts the whole page, and the UA stylesheet only double-inverts <img>, <picture> and <video>.
// Paint photographic background images pre-inverted so they also show their real colors.
static bool shouldPreInvertBackgroundPhoto(const RenderElement& renderer, const Style::Image& image, const BackgroundImageGeometry& geometry)
{
    if (image.drawsSVGImage())
        return false;

    RefPtr cachedImage = image.cachedImage();
    if (!cachedImage)
        return false;

    RefPtr platformImage = cachedImage->image();
    if (!platformImage || !platformImage->isBitmapImage() || !platformImage->currentFrameKnownToBeOpaque())
        return false;

    auto& tileSize = geometry.tileSize;
    auto& destination = geometry.destinationRect;
    if (tileSize.width() < minimumInvertedColorsPhotoExtent || tileSize.height() < minimumInvertedColorsPhotoExtent)
        return false;
    if (tileSize.width().toFloat() * tileSize.height().toFloat() < minimumInvertedColorsPhotoArea)
        return false;

    // A tiled pattern is texture rather than a photo.
    if (tileSize.width() < destination.width() || tileSize.height() < destination.height())
        return false;

    if (renderer.hasFilter())
        return false;

    Ref document = renderer.document();
#if ENABLE(ADAPTIVE_DARK_MODE)
    if (document->isAXCustomColorModeActive())
        return false;
#endif
    return MQ::Features::documentHasInvertedColors(document);
}

static void paintMaskForTextFillBox(const RenderBoxModelObject& renderer, GraphicsContext& context, const FloatRect& paintRect, const InlineIterator::InlineBoxIterator& inlineBox, const LayoutRect& scrolledPaintRect)
{
    // Now add the text to the clip. We do this by painting using a special paint phase that signals to
    // the painter it should just modify the clip.
    PaintInfo maskInfo(context, LayoutRect { paintRect }, PaintPhase::TextClip, PaintBehavior::ForceBlackText);
    if (inlineBox) {
        auto paintOffset = scrolledPaintRect.location() - toLayoutSize(LayoutPoint(inlineBox->blockStartRelativePhysicalRect().location()));

        for (auto& box : inlineBox->leafDescendants()) {
            if (!box.isText())
                continue;
            TextBoxPainter { protect(box.inlineContent()), box.displayBox(), protect(box.displayBox().style()), maskInfo, paintOffset }.paint();
        }
        return;
    }

    paint(*DisplayIterator::rootBoxFor(downcast<RenderBox>(renderer)), maskInfo, scrolledPaintRect.location());
}

template<typename> struct FillLayerSizingKind;
template<> struct FillLayerSizingKind<Style::BackgroundLayer> { using type = Style::BackgroundImageSizing; };
template<> struct FillLayerSizingKind<Style::MaskLayer> { using type = Style::MaskImageSizing; };

BackgroundImageGeometry::BackgroundImageGeometry(const LayoutRect& destinationRect, const LayoutSize& tileSizeWithoutPixelSnapping, const LayoutSize& tileSize, const LayoutSize& phase, const LayoutSize& spaceSize, bool fixedAttachment)
    : destinationRect(destinationRect)
    , destinationOrigin(destinationRect.location())
    , tileSizeWithoutPixelSnapping(tileSizeWithoutPixelSnapping)
    , tileSize(tileSize)
    , phase(phase)
    , spaceSize(spaceSize)
    , hasNonLocalGeometry(fixedAttachment)
{
}

BackgroundPainter::BackgroundPainter(const RenderBoxModelObject& renderer, const PaintInfo& paintInfo)
    : m_renderer(renderer)
    , m_paintInfo(paintInfo)
{
    // background-clip has no effect when painting the root background.
    // https://www.w3.org/TR/css-backgrounds-3/#background-clip
    if (m_renderer->isDocumentElementRenderer())
        setOverrideClip(FillBox::BorderBox);
}

void BackgroundPainter::paintBackground(const LayoutRect& paintRect, BleedAvoidance bleedAvoidance) const
{
    if (m_renderer->isDocumentElementRenderer()) {
        paintRootBoxFillLayers();
        return;
    }

    if (!paintsOwnBackground(m_renderer))
        return;

    if (CheckedPtr renderBox = dynamicDowncast<RenderBox>(m_renderer)) {
        if (renderBox->backgroundIsKnownToBeObscured(paintRect.location()) && !boxShadowShouldBeAppliedToBackground(*renderBox, paintRect.location(), bleedAvoidance, { }))
            return;
    }

    CheckedRef style = m_renderer->style();
    auto backgroundColor = style->visitedDependentUsedBackgroundColorApplyingColorFilter(m_paintInfo.paintBehavior);
    auto compositeOp = protect(document())->compositeOperatorForBackgroundColor(backgroundColor, m_renderer);

    paintFillLayers(backgroundColor, style->backgroundLayers(), style->usedZoomForLength(), paintRect, bleedAvoidance, compositeOp);

#if ENABLE(ADAPTIVE_DARK_MODE)
    AXCustomColorModeController::paintSurfaceHairlineIfNecessary(m_paintInfo.context(), document(), m_renderer, paintRect);
#endif
}

void BackgroundPainter::paintRootBoxFillLayers() const
{
    ASSERT(m_renderer->isDocumentElementRenderer());
    if (m_paintInfo.skipRootBackground())
        return;

    CheckedRef view = this->view();
    CheckedPtr rootBackgroundRenderer = view->rendererForRootBackground();
    if (!rootBackgroundRenderer)
        return;

    CheckedRef style = rootBackgroundRenderer->style();
    auto backgroundColor = style->visitedDependentUsedBackgroundColorApplyingColorFilter(m_paintInfo.paintBehavior);
    auto compositeOp = protect(document())->compositeOperatorForBackgroundColor(backgroundColor, m_renderer);

    paintFillLayers(backgroundColor, style->backgroundLayers(), style->usedZoomForLength(), view->backgroundRect(), BleedAvoidance::None, compositeOp, rootBackgroundRenderer);
}

bool BackgroundPainter::paintsOwnBackground(const RenderBoxModelObject& renderer)
{
    if (!renderer.isBody())
        return true;
    if (renderer.shouldApplyAnyContainment())
        return true;

    // Per CSS Backgrounds spec, the background of <body> is used as the root background,
    // hence it'll be painted by the root background painter. <body> only paints its background
    // if the root element has defined a background independent of the body, or if the <body>'s
    // parent is not the document element's renderer (e.g. inside SVG foreignObject).
    CheckedPtr documentElementRenderer = renderer.document().documentElement()->renderer();
    return !documentElementRenderer || documentElementRenderer->shouldApplyAnyContainment() || documentElementRenderer->hasBackground() || documentElementRenderer != renderer.parent();
}

void BackgroundPainter::paintFillLayers(const Color& color, const Style::BackgroundLayers& fillLayerList, Style::ZoomFactor zoom, const LayoutRect& rect, BleedAvoidance bleedAvoidance, CompositeOperator op, const RenderElement* backgroundObject) const
{
    paintFillLayersImpl(color, fillLayerList, zoom, rect, bleedAvoidance, op, backgroundObject);
}

void BackgroundPainter::paintFillLayers(const Color& color, const Style::MaskLayers& fillLayerList, Style::ZoomFactor zoom, const LayoutRect& rect, BleedAvoidance bleedAvoidance, CompositeOperator op, const RenderElement* backgroundObject) const
{
    paintFillLayersImpl(color, fillLayerList, zoom, rect, bleedAvoidance, op, backgroundObject);
}

template<typename Layers> void BackgroundPainter::paintFillLayersImpl(const Color& color, const Layers& fillLayers, Style::ZoomFactor zoom, const LayoutRect& rect, BleedAvoidance bleedAvoidance, CompositeOperator op, const RenderElement* backgroundObject) const
{
    bool shouldDrawBackgroundInSeparateBuffer = false;

    Style::computeClipMax(fillLayers);

    for (auto& layer : fillLayers.usedValues()) {
        if (layer.blendMode() != BlendMode::Normal)
            shouldDrawBackgroundInSeparateBuffer = true;

        // Stop traversal when an opaque layer is encountered.
        // FIXME: It would be possible for the following occlusion culling test to be more aggressive
        // on layers with no repeat by testing whether the image covers the layout rect.
        // Testing that here would imply duplicating a lot of calculations that are currently done in
        // BackgroundPainter::paintFillLayer. A more efficient solution might be to move
        // the layer recursion into paintFillLayer, or to compute the layer geometry here
        // and pass it down.
        if (layer.clipOccludesNextLayers()
            && layer.hasOpaqueImage(m_renderer)
            && layer.image().tryStyleImage()->canRender(m_renderer.ptr())
            && layer.hasRepeatXY()
            && layer.blendMode() == BlendMode::Normal
            && !boxShadowShouldBeAppliedToBackground(m_renderer, rect.location(), bleedAvoidance, { }))
            break;
    }

    auto& context = m_paintInfo.context();
    auto baseBgColorUsage = BaseBackgroundColorUse;

    if (shouldDrawBackgroundInSeparateBuffer) {
        paintFillLayerImpl(color, FillLayerToPaint<typename Layers::value_type> { .layer = fillLayers.usedLast(), .isLast = true, .zoom = zoom }, rect, bleedAvoidance, { }, { }, op, backgroundObject, BaseBackgroundColorOnly);
        baseBgColorUsage = BaseBackgroundColorSkip;
        context.beginTransparencyLayer(1);
    }

    for (auto& layer : fillLayers.usedValues() | std::views::reverse)
        paintFillLayerImpl(color, FillLayerToPaint<typename Layers::value_type> { .layer = layer, .isLast = &layer == &fillLayers.usedLast(), .zoom = zoom }, rect, bleedAvoidance, { }, { }, op, backgroundObject, baseBgColorUsage);

    if (shouldDrawBackgroundInSeparateBuffer)
        context.endTransparencyLayer();
}

static void applyBoxShadowForBackground(GraphicsContext& context, const Style::ComputedStyle& style)
{
    Style::ColorResolver colorResolver { style };
    const auto& zoomFactor = style.usedZoomForLength();

    for (const auto& shadow : style.boxShadow()) {
        if (shadow.inset)
            continue;

        context.setDropShadow({
            FloatSize {
                shadow.location.x().resolveZoom(zoomFactor),
                shadow.location.y().resolveZoom(zoomFactor),
            },
            shadow.blur.resolveZoom(zoomFactor),
#if ENABLE(ADAPTIVE_DARK_MODE)
            AXCustomColorModeController::shadowColor(colorResolver, style, shadow),
#else
            colorResolver.colorResolvingCurrentColorApplyingColorFilter(shadow.color),
#endif
            shadow.isWebkitBoxShadow ? ShadowRadiusMode::Legacy : ShadowRadiusMode::Default
        });
        break;
    }
}

void BackgroundPainter::paintFillLayer(const Color& color, const FillLayerToPaint<Style::BackgroundLayer>& layer, const LayoutRect& rect, BleedAvoidance bleedAvoidance, const InlineIterator::InlineBoxIterator& inlineBoxIterator, const LayoutRect& backgroundImageStrip, CompositeOperator op, const RenderElement* backgroundObject, BaseBackgroundColorUsage baseBgColorUsage) const
{
    paintFillLayerImpl(color, layer, rect, bleedAvoidance, inlineBoxIterator, backgroundImageStrip, op, backgroundObject, baseBgColorUsage);
}

void BackgroundPainter::paintFillLayer(const Color& color, const FillLayerToPaint<Style::MaskLayer>& layer, const LayoutRect& rect, BleedAvoidance bleedAvoidance, const InlineIterator::InlineBoxIterator& inlineBoxIterator, const LayoutRect& backgroundImageStrip, CompositeOperator op, const RenderElement* backgroundObject, BaseBackgroundColorUsage baseBgColorUsage) const
{
    paintFillLayerImpl(color, layer, rect, bleedAvoidance, inlineBoxIterator, backgroundImageStrip, op, backgroundObject, baseBgColorUsage);
}

template<typename Layer> void BackgroundPainter::paintFillLayerImpl(const Color& color, const FillLayerToPaint<Layer>& layer, const LayoutRect& rect, BleedAvoidance bleedAvoidance, const InlineIterator::InlineBoxIterator& inlineBoxIterator, const LayoutRect& backgroundImageStrip, CompositeOperator op, const RenderElement* backgroundObject, BaseBackgroundColorUsage baseBgColorUsage) const
{
    GraphicsContext& context = m_paintInfo.context();

    if ((context.paintingDisabled() && !context.detectingContentfulPaint()) || rect.isEmpty())
        return;

    auto closedEdges = inlineBoxIterator
        ? inlineBoxIterator->closedEdges()
        : RectEdges<bool> { true };

    CheckedRef style = m_renderer->style();
    auto layerClip = m_overrideClip.value_or(layer.layer.clip());

    bool hasRoundedBorder = (m_renderer->usedStyle().hasBorderRadius()
        && (closedEdges.start(style->writingMode()) || closedEdges.end(style->writingMode())))
        || style->hasBorderShape();
    bool clippedWithLocalScrolling = m_renderer->hasNonVisibleOverflow() && layer.layer.attachment() == FillAttachment::LocalBackground;
    bool isBorderFill = layerClip == FillBox::BorderBox;
    bool isRoot = m_renderer->isDocumentElementRenderer();

    Color bgColor = color;
    RefPtr bgImage = layer.layer.image().tryStyleImage();

    bool shouldPaintBackgroundImage = [&] {
        if (!bgImage || !bgImage->canRender(m_renderer.ptr()))
            return false;
        if (!m_paintInfo.paintBehavior.contains(PaintBehavior::RecordCanvasDrawable))
            return true;
        return bgImage->isOriginClean(protect(protect(m_renderer->document())->securityOrigin()));
    }();

    if (context.detectingContentfulPaint()) {
        if (!context.contentfulPaintDetected() && shouldPaintBackgroundImage && bgImage->cachedImage()) {
            if (style->backgroundLayers().usedFirst().size().isEmpty())
                context.setContentfulPaintDetected();
            return;
        }
    }

    if (context.invalidatingImagesWithAsyncDecodes()) {
        if (RefPtr styleImageClient = m_renderer->existingStyleImageClient(); shouldPaintBackgroundImage && styleImageClient && bgImage->isClientWaitingForAsyncDecoding(*styleImageClient))
            bgImage->removeAllClientsWaitingForAsyncDecoding();
        return;
    }

    bool forceBackgroundToWhite = false;
    if (documentState().printing) {
        if (style->printColorAdjust() == PrintColorAdjust::Economy)
            forceBackgroundToWhite = true;

        if (m_renderer->pageSettings().shouldPrintBackgrounds)
            forceBackgroundToWhite = false;
    }

    // When printing backgrounds is disabled or using economy mode,
    // change existing background colors and images to a solid white background.
    // If there's no bg color or image, leave it untouched to avoid affecting transparency.
    // We don't try to avoid loading the background images, because this style flag is only set
    // when printing, and at that point we've already loaded the background images anyway. (To avoid
    // loading the background images we'd have to do this check when applying styles rather than
    // while rendering.)
    if (forceBackgroundToWhite) {
        // Note that we can't reuse this variable below because the bgColor might be changed
        bool shouldPaintBackgroundColor = layer.isLast && bgColor.isVisible();
        if (shouldPaintBackgroundImage || shouldPaintBackgroundColor) {
            bgColor = Color::white;
            shouldPaintBackgroundImage = false;
        }

        if (layerClip == FillBox::Text || layerClip == FillBox::BorderAreaText)
            layerClip = FillBox::BorderBox;
    }

    bool baseBgColorOnly = (baseBgColorUsage == BaseBackgroundColorOnly);
    if (baseBgColorOnly && (!isRoot || !layer.isLast || bgColor.isOpaque()))
        return;

    bool colorVisible = bgColor.isVisible();
    float snappingScaleFactor = documentState().pixelSnappingScaleFactor;
    FloatRect pixelSnappedRect = snapRectToDevicePixels(rect, snappingScaleFactor);

    auto borderShapeRespectingBleedAvoidance = [&](RectEdges<bool> closedEdges, bool shrinkForBleedAvoidance = true) {
        auto borderRect = rect;
        if (shrinkForBleedAvoidance && bleedAvoidance == BleedAvoidance::ShrinkBackground) {
            // Ideally we'd use the border rect, but add a device pixel of additional inset to preserve corner shape.
            borderRect = shrinkRectByOneDevicePixel(m_paintInfo.context(), borderRect, snappingScaleFactor);
        }

        return BorderShapePainter::shapeForBorderRect(m_renderer->usedStyle(), borderRect, closedEdges);
    };

    // The area the layer fills, when it extends beyond the border box (std::nullopt means the border box).
    auto paintingExtent = [&] -> std::optional<LayoutRect> {
        // A no-clip layer's painting area is unbounded, so it covers everything being painted.
        if (layerClip == FillBox::NoClip) {
            if (m_paintInfo.rect.isInfinite())
                return { };
            return unionRect(rect, m_paintInfo.rect);
        }

        // The background of a border-shape fills its shaped border edge (the outer edge) or shaped padding edge (the inner edge), which can extend
        // beyond the border box. It's clipped to that edge below.
        if ((layerClip == FillBox::BorderBox || layerClip == FillBox::PaddingBox) && style->hasBorderShape() && !clippedWithLocalScrolling && backgroundImageStrip.isEmpty()) {
            auto borderShape = borderShapeRespectingBleedAvoidance(closedEdges, false);
            auto shapeBounds = layerClip == FillBox::BorderBox ? borderShape.outerShapeBounds(snappingScaleFactor) : borderShape.innerShapeBounds(snappingScaleFactor);
            if (auto extent = unionRect(rect, enclosingLayoutRect(shapeBounds)); extent != rect)
                return extent;
        }

        // Likewise, the border area is the area between the shaped outer and inner edges (or the stroke of a single shape), and can protrude.
        if ((layerClip == FillBox::BorderArea || layerClip == FillBox::BorderAreaText) && style->hasBorderShape() && !clippedWithLocalScrolling && backgroundImageStrip.isEmpty()) {
            if (auto borderAreaPath = BorderPainter::pathForBorderArea(rect, m_renderer->usedStyle(), snappingScaleFactor, closedEdges)) {
                if (auto extent = unionRect(rect, enclosingLayoutRect(borderAreaPath->fastBoundingRect())); extent != rect)
                    return extent;
            }
        }

        return { };
    }();

    // Fast path for drawing simple color backgrounds.
    if (!isRoot && !clippedWithLocalScrolling && !shouldPaintBackgroundImage && isBorderFill && layer.isLast) {
        if (!colorVisible)
            return;

        bool applyBoxShadowToBackground = boxShadowShouldBeAppliedToBackground(m_renderer, rect.location(), bleedAvoidance, inlineBoxIterator);
        GraphicsContextStateSaver shadowStateSaver(context, applyBoxShadowToBackground);
        if (applyBoxShadowToBackground)
            applyBoxShadowForBackground(context, style);

        if (hasRoundedBorder && bleedAvoidance != BleedAvoidance::UseTransparencyLayer) {
            auto borderShape = borderShapeRespectingBleedAvoidance(closedEdges);
            auto previousOperator = context.compositeOperation();
            bool saveRestoreCompositeOp = op != previousOperator;
            if (saveRestoreCompositeOp)
                context.setCompositeOperation(op);

            if (bleedAvoidance == BleedAvoidance::BackgroundOverBorder)
                borderShape.fillInnerShape(context, bgColor, snappingScaleFactor);
            else
                borderShape.fillOuterShape(context, bgColor, snappingScaleFactor);

            if (saveRestoreCompositeOp)
                context.setCompositeOperation(previousOperator);
        } else
            context.fillRect(paintingExtent ? snapRectToDevicePixels(*paintingExtent, snappingScaleFactor) : pixelSnappedRect, bgColor, op);

        return;
    }

    auto clipForBorder = [&] -> std::optional<FillBox> {
        if (!hasRoundedBorder || layerClip == FillBox::NoClip)
            return { };

        // FillBox::BorderBox radius clipping is taken care of by BleedAvoidance::UseTransparencyLayer
        if (layerClip == FillBox::BorderBox && bleedAvoidance == BleedAvoidance::UseTransparencyLayer)
            return { };

        if (bleedAvoidance == BleedAvoidance::BackgroundOverBorder)
            return FillBox::PaddingBox;

        return layerClip;
    }();

    GraphicsContextStateSaver clipToBorderStateSaver(context, clipForBorder.has_value());
    if (clipForBorder) {
        switch (*clipForBorder) {
        case FillBox::BorderBox:
        case FillBox::BorderArea:
        case FillBox::BorderAreaText:
        case FillBox::Text: {
            auto borderShape = borderShapeRespectingBleedAvoidance(closedEdges, isBorderFill);
            borderShape.clipToOuterShape(context, snappingScaleFactor);
            break;
        }
        case FillBox::NoClip:
            ASSERT_NOT_REACHED();
            break;
        case FillBox::PaddingBox: {
            auto borderShape = borderShapeRespectingBleedAvoidance(closedEdges, isBorderFill);
            borderShape.clipToInnerShape(context, snappingScaleFactor);
            break;
        }
        case FillBox::ContentBox: {
            // The content box is intersected with the shaped padding edge, so the shape's inner edge isn't inset by the padding.
            auto borderShape = style->hasBorderShape() ? borderShapeRespectingBleedAvoidance(closedEdges, false) : m_renderer->borderShapeForContentClipping(rect);
            borderShape.clipToInnerShape(context, snappingScaleFactor);
            break;
        }
        }
    }

    LayoutUnit bLeft = closedEdges.left() ? m_renderer->borderLeft() : 0_lu;
    LayoutUnit bRight = closedEdges.right() ? m_renderer->borderRight() : 0_lu;
    LayoutUnit pLeft = closedEdges.left() ? m_renderer->paddingLeft() : 0_lu;
    LayoutUnit pRight = closedEdges.right() ? m_renderer->paddingRight() : 0_lu;

    GraphicsContextStateSaver clipWithScrollingStateSaver(context, clippedWithLocalScrolling);
    LayoutRect scrolledPaintRect = rect;
    if (clippedWithLocalScrolling) {
        // Clip to the overflow area.
        CheckedRef renderBox = downcast<RenderBox>(m_renderer);
        context.clip(renderBox->overflowClipRect(rect.location()));

        // Adjust the paint rect to reflect a scrolled content box with borders at the ends.
        scrolledPaintRect.moveBy(-renderBox->scrollPosition());
        CheckedRef renderBoxLayer = *renderBox->layer();
        scrolledPaintRect.setWidth(bLeft + renderBoxLayer->scrollWidth() + bRight);
        scrolledPaintRect.setHeight(renderBox->borderTop() + renderBoxLayer->scrollHeight() + renderBox->borderBottom());
    }

    GraphicsContextStateSaver backgroundClipStateSaver(context, false);

    auto layerBlendMode = layer.layer.blendMode();

    auto backgroundClipOuterLayerScope = TransparencyLayerScope(context, 1, false);
    auto backgroundClipInnerLayerScope = TransparencyLayerScope(context, 1, false);

    auto setupMaskingBackgroundClip = [&](const LayoutRect& borderRect, NOESCAPE const std::function<void(GraphicsContext& context, const LayoutRect&, const FloatRect&)>& paintFunction) {
        auto transparencyLayerBounds = snapRectToDevicePixels(paintingExtent.value_or(rect), snappingScaleFactor);
        transparencyLayerBounds.intersect(snapRectToDevicePixels(m_paintInfo.rect, snappingScaleFactor));
        transparencyLayerBounds.inflate(1);

        // The last layer is blended over the background color below, so only change the blend mode here for non-last layers.
        if (layerBlendMode != BlendMode::Normal && !layer.isLast) {
            context.setCompositeOperation(context.compositeOperation(), layerBlendMode);
            layerBlendMode = BlendMode::Normal;
        }

        backgroundClipStateSaver.save();
        context.clip(transparencyLayerBounds);
        backgroundClipOuterLayerScope.beginLayer(1);

        if (context.renderingMode() == RenderingMode::PDFDocument) {
            // CG doesn't support some compositing operations when printing, so clip using an imageBuffer instead.
            static constexpr auto printBufferResolution = 3.0f; // Chosen to result in output that is not too blurry.
            RefPtr maskImage = context.createImageBuffer(transparencyLayerBounds.size(), printBufferResolution);
            if (!maskImage)
                return;

            auto& maskContext = maskImage->context();
            maskContext.translate(-transparencyLayerBounds.location());

            paintFunction(maskContext, borderRect, transparencyLayerBounds);
            RefPtr maskNativeImage = ImageBuffer::sinkIntoNativeImage(WTF::move(maskImage));
            if (!maskNativeImage)
                return;
            context.clipToNativeImage(*maskNativeImage, transparencyLayerBounds);
        } else {
            paintFunction(context, borderRect, transparencyLayerBounds);
            context.setCompositeOperation(CompositeOperator::SourceIn);
        }

        backgroundClipInnerLayerScope.beginLayer(1);
        context.setCompositeOperation(CompositeOperator::SourceOver);
    };

    auto paddingOrContentClipRect = [&] -> std::optional<LayoutRect> {
        if (layerClip != FillBox::PaddingBox && layerClip != FillBox::ContentBox)
            return std::nullopt;
        bool includePadding = layerClip == FillBox::ContentBox;
        return LayoutRect(scrolledPaintRect.x() + bLeft + (includePadding ? pLeft : 0_lu),
            scrolledPaintRect.y() + m_renderer->borderTop() + (includePadding ? m_renderer->paddingTop() : 0_lu),
            scrolledPaintRect.width() - bLeft - bRight - (includePadding ? pLeft + pRight : 0_lu),
            scrolledPaintRect.height() - m_renderer->borderTop() - m_renderer->borderBottom() - (includePadding ? m_renderer->paddingTop() + m_renderer->paddingBottom() : 0_lu));
    }();

    switch (layerClip) {
    case FillBox::BorderBox:
        break;
    case FillBox::PaddingBox:
    case FillBox::ContentBox: {
        // Clip to the padding or content boxes as necessary. A border-shape's shaped padding edge replaces the padding box, but not the content box.
        if (!clipForBorder || (layerClip == FillBox::ContentBox && style->hasBorderShape())) {
            backgroundClipStateSaver.save();
            context.clip(*paddingOrContentClipRect);
        }
        break;
    }
    case FillBox::Text: {
        // We have to draw our text into a mask that can then be used to clip background drawing.
        // First figure out how big the mask has to be. It should be no bigger than what we need
        // to actually render, so we should intersect the dirty rect with the border box of the background.
        setupMaskingBackgroundClip(rect, [&](GraphicsContext& context, const LayoutRect&, const FloatRect& paintRect) {
            paintMaskForTextFillBox(m_renderer, context, paintRect, inlineBoxIterator, scrolledPaintRect);
        });
        break;
    }
    case FillBox::BorderArea: {
        auto borderAreaPath = BorderPainter::pathForBorderArea(rect, m_renderer->usedStyle(), snappingScaleFactor, closedEdges);
        if (borderAreaPath) {
            backgroundClipStateSaver.save();
            context.clipPath(borderAreaPath.value());
            break;
        }

        setupMaskingBackgroundClip(rect, [&](GraphicsContext& context, const LayoutRect& borderRect, const FloatRect& paintRect) {
            auto borderPaintInfo = PaintInfo { context, LayoutRect { paintRect }, PaintPhase::BlockBackground, PaintBehavior::ForceBlackBorder };
            auto borderPainter = BorderPainter { m_renderer, borderPaintInfo };
            borderPainter.paintBorder(borderRect, m_renderer->usedStyle());
        });
        break;
    }
    case FillBox::BorderAreaText: {
        setupMaskingBackgroundClip(rect, [&](GraphicsContext& context, const LayoutRect& borderRect, const FloatRect& paintRect) {
            auto borderPaintInfo = PaintInfo { context, LayoutRect { paintRect }, PaintPhase::BlockBackground, PaintBehavior::ForceBlackBorder };
            auto borderPainter = BorderPainter { m_renderer, borderPaintInfo };
            borderPainter.paintBorder(borderRect, m_renderer->usedStyle());
            paintMaskForTextFillBox(m_renderer, context, paintRect, inlineBoxIterator, scrolledPaintRect);
        });
        break;
    }
    case FillBox::NoClip:
        break;
    }

    auto isOpaqueRoot = false;
    if (isRoot) {
        CheckedRef view = this->view();
        bool shouldPaintBaseBackground = view->rootElementShouldPaintBaseBackground();
        isOpaqueRoot = !layer.isLast || bgColor.isOpaque() || shouldPaintBaseBackground;
        if (!shouldPaintBaseBackground)
            baseBgColorUsage = BaseBackgroundColorSkip;

        protect(view->frameView())->setContentIsOpaque(isOpaqueRoot);
    }

    // Paint the color first underneath all images, culled if background image occludes it.
    // FIXME: In the bgLayer.hasFiniteBounds() case, we could improve the culling test
    // by verifying whether the background image covers the entire layout rect.
    if (layer.isLast) {
        LayoutRect backgroundRect(paintingExtent.value_or(scrolledPaintRect));
        bool applyBoxShadowToBackground = boxShadowShouldBeAppliedToBackground(m_renderer, rect.location(), bleedAvoidance, inlineBoxIterator);
        if (applyBoxShadowToBackground || !shouldPaintBackgroundImage || !layer.layer.hasOpaqueImage(m_renderer) || !layer.layer.hasRepeatXY() || layer.layer.size().isEmpty()) {
            if (!applyBoxShadowToBackground)
                backgroundRect.intersect(m_paintInfo.rect);

            // If we have an alpha and we are painting the root element, blend with the base background color.
            Color baseColor;
            bool shouldClearBackground = false;
            if ((baseBgColorUsage != BaseBackgroundColorSkip) && isOpaqueRoot) {
                baseColor = view().frameView().baseBackgroundColor();
                if (!baseColor.isVisible())
                    shouldClearBackground = true;
            }

            GraphicsContextStateSaver shadowStateSaver(context, applyBoxShadowToBackground);
            if (applyBoxShadowToBackground)
                applyBoxShadowForBackground(context, style);

            FloatRect backgroundRectForPainting = snapRectToDevicePixels(backgroundRect, snappingScaleFactor);
            if (baseColor.isVisible()) {
                if (!baseBgColorOnly && bgColor.isVisible())
                    baseColor = blendSourceOver(baseColor, bgColor);
                context.fillRect(backgroundRectForPainting, baseColor, CompositeOperator::Copy);
            } else if (!baseBgColorOnly && bgColor.isVisible()) {
                auto operation = context.compositeOperation();
                if (shouldClearBackground) {
                    if (op == CompositeOperator::DestinationOut) // We're punching out the background.
                        operation = op;
                    else
                        operation = CompositeOperator::Copy;
                }
                context.fillRect(backgroundRectForPainting, bgColor, operation);
            } else if (shouldClearBackground)
                context.clearRect(backgroundRectForPainting);
        }
    }

    // no progressive loading of the background image
    if (!baseBgColorOnly && shouldPaintBackgroundImage) {
        // Multiline inline boxes paint like the image was one long strip spanning lines. The backgroundImageStrip is this fictional rectangle.
        auto imageRect = backgroundImageStrip.isEmpty() ? scrolledPaintRect : backgroundImageStrip;
        auto paintOffset = backgroundImageStrip.isEmpty() ? rect.location() : backgroundImageStrip.location();
        auto geometry = calculateFillLayerImageGeometry(m_renderer, protect(m_paintInfo.paintContainer).get(), layer.layer, layer.zoom, paintOffset, imageRect, m_overrideOrigin, paintingExtent);

        CheckedRef<const RenderElement> clientForBackgroundImage = backgroundObject ? *backgroundObject : m_renderer.get();

        geometry.clip(paintingExtent ? LayoutRect(snapRectToDevicePixels(*paintingExtent, snappingScaleFactor)) : LayoutRect(pixelSnappedRect));
        // Clip the destination too so drawTiled() can skip tiling when one tile covers the visible area.
        if (paddingOrContentClipRect && !(layerClip == FillBox::PaddingBox && style->hasBorderShape()))
            geometry.clip(LayoutRect(encloseRectToDevicePixels(*paddingOrContentClipRect, snappingScaleFactor)));
        bool isFirstLine = inlineBoxIterator && inlineBoxIterator->lineBox().isFirst();
        if (!geometry.destinationRect.isEmpty() && bgImage->canDrawAtSize(clientForBackgroundImage, geometry.tileSize)) {
            // image-orientation does not apply to mask images (https://drafts.csswg.org/css-images-3/#propdef-image-orientation).
            auto orientation = [&] {
                if constexpr (std::is_same_v<Layer, Style::MaskLayer>)
                    return ImageOrientation(ImageOrientation::Orientation::FromImage);
                else
                    return m_renderer->imageOrientation();
            }();

            auto concreteObjectSize = ConcreteObjectSize::fixed(geometry.tileSizeWithoutPixelSnapping);

#if ENABLE(ADAPTIVE_DARK_MODE)
            auto invertContent = [&] {
                if (bgImage->drawsSVGImage())
                    return AXCustomColorModeController::shouldInvertSVGImage(clientForBackgroundImage, *bgImage) ? InvertContent::Yes : InvertContent::No;
                if constexpr (std::is_same_v<Layer, Style::MaskLayer>)
                    return InvertContent::No;
                if (AXCustomColorModeController::shouldForceInvertBitmapImage(clientForBackgroundImage, *bgImage))
                    return InvertContent::Forced;
                return AXCustomColorModeController::shouldInvertBackgroundImage(clientForBackgroundImage, *bgImage, geometry.destinationRect.size(), geometry.tileSize) ? InvertContent::Yes : InvertContent::No;
            };
#endif

            ImageDrawDescriptor descriptor {
                concreteObjectSize,
                bgImage->renditionOptionsForRenderer(clientForBackgroundImage),
                op == CompositeOperator::SourceOver ? layer.layer.compositeForPainting(layer.isLast) : op,
                layerBlendMode,
                bgImage->decodingModeForImageDraw(m_renderer, m_paintInfo),
                orientation,
                bgImage->interpolationQualityForImageDraw(context, m_renderer, concreteObjectSize, &layer.layer, geometry.tileSize),
                layer.layer.maskMode() == Style::MaskMode::Luminance ? DrawLuminanceMask::Yes : DrawLuminanceMask::No,
                m_renderer->pageSettings().imageSubsamplingEnabled ? AllowImageSubsampling::Yes : AllowImageSubsampling::No,
#if ENABLE(ADAPTIVE_DARK_MODE)
                invertContent(),
#endif
                document().settings().showDebugBorders() ? ShowDebugBackground::Yes : ShowDebugBackground::No,
                document().settings().hdrAcceleratedApplyGainMapEnabled() ? AllowAcceleratedApplyGainMap::Yes : AllowAcceleratedApplyGainMap::No,
                m_paintInfo.paintBehavior.contains(PaintBehavior::DrawsHDRContent) ? DrawsHDRContent::Yes : DrawsHDRContent::No,
                style->dynamicRangeLimit().toPlatformDynamicRangeLimit()
            };

            // Inflate to cover the layer's subpixel offset, which paintOffset includes but m_paintInfo.rect doesn't.
            auto dirtyRect = m_paintInfo.rect;
            dirtyRect.inflate(1_lu);
            // Clip only drawing to the dirty rect, since paint timing and AX color inversion need the full destination.
            auto dirtyGeometry = geometry;
            dirtyGeometry.clip(LayoutRect(encloseRectToDevicePixels(intersection(geometry.destinationRect, dirtyRect), snappingScaleFactor)));

            auto drawTiled = [&](const ImageDrawDescriptor& drawDescriptor) {
                return bgImage->drawTiled(context, clientForBackgroundImage, drawDescriptor, dirtyGeometry.destinationRect, toLayoutPoint(dirtyGeometry.relativePhase()), dirtyGeometry.tileSize, dirtyGeometry.spaceSize, isFirstLine);
            };

            auto drawResult = [&] {
                if constexpr (std::is_same_v<Layer, Style::BackgroundLayer>) {
                    if (shouldPreInvertBackgroundPhoto(clientForBackgroundImage, *bgImage, geometry)) {
                        FloatRect destination = dirtyGeometry.destinationRect;
                        GraphicsContextStateSaver stateSaver(context);
                        context.clip(destination);
                        context.beginTransparencyLayer(descriptor.compositeOperator, descriptor.blendMode);
                        auto result = drawTiled({ descriptor, CompositeOperator::SourceOver, BlendMode::Normal });
                        if (result == ImageDrawResult::DidDraw || result == ImageDrawResult::DidRecord) {
                            context.fillRect(destination, Color::white, CompositeOperator::SourceOver, BlendMode::Difference);
                            drawTiled({ descriptor, CompositeOperator::DestinationIn, BlendMode::Normal });
                        }
                        context.endTransparencyLayer();
                        return result;
                    }
                }
                return drawTiled(descriptor);
            }();
            if (drawResult == ImageDrawResult::DidRequestDecoding) {
                ASSERT(bgImage->hasCachedImage());
                bgImage->addClientWaitingForAsyncDecoding(protect(m_renderer->styleImageClient()));
            }

            if (drawResult != ImageDrawResult::DidNothing && !context.paintingDisabled()) {
                if (RefPtr element = m_renderer->element())
                    element->setHasEverPaintedImages(true);

                if (bgImage->currentFrameIsComplete(clientForBackgroundImage.ptr())) {
                    if (auto styleable = Styleable::fromRenderer(m_renderer))
                        protect(document())->didPaintImage(styleable->element, bgImage.get(), geometry.destinationRect);
                }
            }
        }
    }
}

NODELETE static inline std::optional<LayoutUnit> getSpace(LayoutUnit areaSize, LayoutUnit tileSize)
{
    if (int numberOfTiles = areaSize / tileSize; numberOfTiles > 1)
        return (areaSize - numberOfTiles * tileSize) / (numberOfTiles - 1);
    return std::nullopt;
}

static void pixelSnapBackgroundImageGeometryForPainting(LayoutRect& destinationRect, LayoutSize& tileSize, LayoutSize& phase, LayoutSize& space, float scaleFactor)
{
    tileSize = LayoutSize(snapRectToDevicePixels(LayoutRect(destinationRect.location(), tileSize), scaleFactor).size());
    phase = LayoutSize(snapRectToDevicePixels(LayoutRect(destinationRect.location(), phase), scaleFactor).size());
    space = LayoutSize(snapRectToDevicePixels(LayoutRect(LayoutPoint(), space), scaleFactor).size());
    destinationRect = LayoutRect(snapRectToDevicePixels(destinationRect, scaleFactor));
}

BackgroundImageGeometry BackgroundPainter::calculateFillLayerImageGeometry(const RenderBoxModelObject& renderer, const RenderLayerModelObject* paintContainer, const Style::BackgroundLayer& fillLayer, Style::ZoomFactor zoom, const LayoutPoint& paintOffset, const LayoutRect& borderBoxRect, std::optional<FillBox> overrideOrigin, const std::optional<LayoutRect>& paintingExtent)
{
    return calculateFillLayerImageGeometryImpl(renderer, paintContainer, fillLayer, zoom, paintOffset, borderBoxRect, overrideOrigin, paintingExtent);
}

BackgroundImageGeometry BackgroundPainter::calculateFillLayerImageGeometry(const RenderBoxModelObject& renderer, const RenderLayerModelObject* paintContainer, const Style::MaskLayer& fillLayer, Style::ZoomFactor zoom, const LayoutPoint& paintOffset, const LayoutRect& borderBoxRect, std::optional<FillBox> overrideOrigin, const std::optional<LayoutRect>& paintingExtent)
{
    return calculateFillLayerImageGeometryImpl(renderer, paintContainer, fillLayer, zoom, paintOffset, borderBoxRect, overrideOrigin, paintingExtent);
}

template<typename Layer> BackgroundImageGeometry BackgroundPainter::calculateFillLayerImageGeometryImpl(const RenderBoxModelObject& renderer, const RenderLayerModelObject* paintContainer, const Layer& fillLayer, Style::ZoomFactor zoom, const LayoutPoint& paintOffset, const LayoutRect& borderBoxRect, std::optional<FillBox> overrideOrigin, const std::optional<LayoutRect>& paintingExtent)
{
    LayoutUnit left;
    LayoutUnit top;
    LayoutSize positioningAreaSize;
    // Determine the background positioning area and set destination rect to the background painting area.
    // Destination rect will be adjusted later if the background is non-repeating.
    CheckedPtr enclosingLayer = renderer.enclosingLayer();
    bool isTransformed = renderer.isTransformed() || (enclosingLayer && enclosingLayer->hasTransformedAncestor());
    bool fixedAttachment = fillLayer.attachment() == FillAttachment::FixedBackground && !isTransformed;

    // The background fills the paintingExtent, which may extend outside of the border box if border-shape is applied.
    // The positioning area, and so the tile phase, still derive from the border box.
    auto extent = paintingExtent.value_or(borderBoxRect);
    LayoutRect destinationRect(extent);
    float snappingScaleFactor = renderer.documentState().pixelSnappingScaleFactor;
    if (!fixedAttachment) {
        LayoutUnit right;
        LayoutUnit bottom;
        // Scroll and Local.
        auto fillLayerOrigin = overrideOrigin.value_or(fillLayer.origin());
        if (fillLayerOrigin != FillBox::BorderBox) {
            left = renderer.borderLeft();
            right = renderer.borderRight();
            top = renderer.borderTop();
            bottom = renderer.borderBottom();
            if (fillLayerOrigin == FillBox::ContentBox) {
                left += renderer.paddingLeft();
                right += renderer.paddingRight();
                top += renderer.paddingTop();
                bottom += renderer.paddingBottom();
            }
        }

        // The background of the box generated by the root element covers the entire canvas including
        // its margins. Since those were added in already, we have to factor them out when computing
        // the background positioning area.
        if (renderer.isDocumentElementRenderer()) {
            CheckedRef view = renderer.view();
            positioningAreaSize = downcast<RenderBox>(renderer).borderBoxSize() - LayoutSize(left + right, top + bottom);
            positioningAreaSize = LayoutSize(snapSizeToDevicePixel(positioningAreaSize, LayoutPoint(), snappingScaleFactor));
            if (renderer.writingMode().isBlockFlipped()) {
                LayoutRect physicalRootBorderBox = downcast<RenderBox>(renderer).borderBoxRectInContainer();
                view->blockStartRelativeToPhysical(physicalRootBorderBox);
                left += physicalRootBorderBox.x() - borderBoxRect.x();
                top += physicalRootBorderBox.y() - borderBoxRect.y();
            }
            if (view->frameView().hasExtendedBackgroundRectForPainting()) {
                LayoutRect extendedBackgroundRect = view->frameView().extendedBackgroundRectForPainting();
                left += (renderer.marginLeft() - extendedBackgroundRect.x());
                top += (renderer.marginTop() - extendedBackgroundRect.y());
            }
        } else {
            positioningAreaSize = borderBoxRect.size() - LayoutSize(left + right, top + bottom);
            positioningAreaSize = LayoutSize(snapRectToDevicePixels(LayoutRect(paintOffset, positioningAreaSize), snappingScaleFactor).size());
        }
    } else {
        LayoutRect viewportRect;
        FloatBoxExtent obscuredContentInsets;
        CheckedRef view = renderer.view();
        if (renderer.pageSettings().fixedBackgroundsPaintRelativeToDocument)
            viewportRect = view->unscaledDocumentRect();
        else {
            CheckedRef frameView = view->frameView();
            bool useFixedLayout = frameView->useFixedLayout() && !frameView->fixedLayoutSize().isEmpty();

            if (useFixedLayout) {
                // Use the fixedLayoutSize() when useFixedLayout() because the rendering will scale
                // down the frameView to to fit in the current viewport.
                viewportRect.setSize(frameView->fixedLayoutSize());
            } else
                viewportRect.setSize(frameView->sizeForVisibleContent());

            if (renderer.fixedBackgroundPaintsInLocalCoordinates()) {
                if (!useFixedLayout) {
                    // Shifting location by the content insets is needed for layout tests which expect
                    // layout to be shifted when calling window.internals.setObscuredContentInsets().
                    obscuredContentInsets = frameView->obscuredContentInsets(ScrollView::InsetType::WebCoreOrPlatformInset);
                    viewportRect.setLocation({ -obscuredContentInsets.left(), -obscuredContentInsets.top() });
                }
            } else if (useFixedLayout || frameView->frameScaleFactor() != 1) {
                // scrollPositionForFixedPosition() is adjusted for page scale and it does not include
                // insets so do not add it to the calculation below.
                viewportRect.setLocation(frameView->scrollPositionForFixedPosition());
            } else {
                // documentScrollPositionRelativeToViewOrigin() is already adjusted for content insets
                // so we need to account for that in calculating the phase size
                obscuredContentInsets = frameView->obscuredContentInsets(ScrollView::InsetType::WebCoreOrPlatformInset);
                viewportRect.setLocation(frameView->documentScrollPositionRelativeToViewOrigin());
            }

            left += obscuredContentInsets.left();
            top += obscuredContentInsets.top();
        }

        if (paintContainer)
            viewportRect.moveBy(LayoutPoint(-paintContainer->localToAbsolute(FloatPoint())));

        destinationRect = viewportRect;
        positioningAreaSize = destinationRect.size();
        positioningAreaSize.setWidth(positioningAreaSize.width() - obscuredContentInsets.left());
        positioningAreaSize.setHeight(positioningAreaSize.height() - obscuredContentInsets.top());
        positioningAreaSize = LayoutSize(snapRectToDevicePixels(LayoutRect(destinationRect.location(), positioningAreaSize), snappingScaleFactor).size());
    }

    LayoutSize tileSize = calculateFillTileSize(renderer, fillLayer, zoom, positioningAreaSize);

    auto backgroundRepeatX = fillLayer.repeat().x();
    auto backgroundRepeatY = fillLayer.repeat().y();
    LayoutUnit availableWidth = positioningAreaSize.width() - tileSize.width();
    LayoutUnit availableHeight = positioningAreaSize.height() - tileSize.height();

    LayoutSize spaceSize;
    LayoutSize phase;
    auto computedXPosition = Style::evaluate<LayoutUnit>(fillLayer.positionX(), availableWidth, zoom);
    if (backgroundRepeatX == FillRepeat::Round && positioningAreaSize.width() > 0 && tileSize.width() > 0) {
        int numTiles = std::max(1, roundToInt(positioningAreaSize.width() / tileSize.width()));
        if (!fillLayer.size().specifiedHeight() && backgroundRepeatY != FillRepeat::Round)
            tileSize.setHeight(tileSize.height() * positioningAreaSize.width() / (numTiles * tileSize.width()));

        tileSize.setWidth(positioningAreaSize.width() / numTiles);
        phase.setWidth(tileSize.width() ? tileSize.width() - fmodf((computedXPosition + left), tileSize.width()) : 0);
    }

    auto computedYPosition = Style::evaluate<LayoutUnit>(fillLayer.positionY(), availableHeight, zoom);
    if (backgroundRepeatY == FillRepeat::Round && positioningAreaSize.height() > 0 && tileSize.height() > 0) {
        int numTiles = std::max(1, roundToInt(positioningAreaSize.height() / tileSize.height()));
        if (!fillLayer.size().specifiedWidth() && backgroundRepeatX != FillRepeat::Round)
            tileSize.setWidth(tileSize.width() * positioningAreaSize.height() / (numTiles * tileSize.height()));

        tileSize.setHeight(positioningAreaSize.height() / numTiles);
        phase.setHeight(tileSize.height() ? tileSize.height() - fmodf((computedYPosition + top), tileSize.height()) : 0);
    }

    if (backgroundRepeatX == FillRepeat::Repeat) {
        phase.setWidth(tileSize.width() ? tileSize.width() - fmodf(computedXPosition + left, tileSize.width()) : 0);
        spaceSize.setWidth(0);
    } else if (backgroundRepeatX == FillRepeat::Space && tileSize.width() > 0) {
        if (auto space = getSpace(positioningAreaSize.width(), tileSize.width())) {
            LayoutUnit actualWidth = tileSize.width() + *space;
            computedXPosition = 0;
            spaceSize.setWidth(*space);
            spaceSize.setHeight(0);
            phase.setWidth(actualWidth ? actualWidth - fmodf((computedXPosition + left), actualWidth) : 0);
        } else
            backgroundRepeatX = FillRepeat::NoRepeat;
    }

    if (backgroundRepeatX == FillRepeat::NoRepeat) {
        LayoutUnit xOffset = left + computedXPosition;
        if (!fixedAttachment) {
            // The tile can start before the border box; it's clipped to the painting extent below.
            destinationRect.setX(borderBoxRect.x() + xOffset);
            destinationRect.setWidth(tileSize.width());
            phase.setWidth(0);
        } else {
            if (xOffset > 0)
                destinationRect.move(xOffset, 0_lu);
            xOffset = std::min<LayoutUnit>(xOffset, 0);
            phase.setWidth(-xOffset);
            destinationRect.setWidth(tileSize.width() + xOffset);
        }
        spaceSize.setWidth(0);
    }

    if (backgroundRepeatY == FillRepeat::Repeat) {
        phase.setHeight(tileSize.height() ? tileSize.height() - fmodf(computedYPosition + top, tileSize.height()) : 0);
        spaceSize.setHeight(0);
    } else if (backgroundRepeatY == FillRepeat::Space && tileSize.height() > 0) {
        if (auto space = getSpace(positioningAreaSize.height(), tileSize.height())) {
            LayoutUnit actualHeight = tileSize.height() + *space;
            computedYPosition = 0;
            spaceSize.setHeight(*space);
            phase.setHeight(actualHeight ? actualHeight - fmodf((computedYPosition + top), actualHeight) : 0);
        } else
            backgroundRepeatY = FillRepeat::NoRepeat;
    }
    if (backgroundRepeatY == FillRepeat::NoRepeat) {
        LayoutUnit yOffset = top + computedYPosition;
        if (!fixedAttachment) {
            destinationRect.setY(borderBoxRect.y() + yOffset);
            destinationRect.setHeight(tileSize.height());
            phase.setHeight(0);
        } else {
            if (yOffset > 0)
                destinationRect.move(0_lu, yOffset);
            yOffset = std::min<LayoutUnit>(yOffset, 0);
            phase.setHeight(-yOffset);
            destinationRect.setHeight(tileSize.height() + yOffset);
        }
        spaceSize.setHeight(0);
    }

    if (!fixedAttachment) {
        // Tiled axes start at the extent, but their phase was computed from the border box.
        auto phaseFromExtent = [](LayoutUnit phase, LayoutUnit extentOutset, LayoutUnit period) {
            if (!extentOutset || period <= 0)
                return phase;
            auto adjustedPhase = LayoutUnit::fromFloatRound(fmodf((phase - extentOutset).toFloat(), period.toFloat()));
            return adjustedPhase < 0 ? adjustedPhase + period : adjustedPhase;
        };
        if (backgroundRepeatX != FillRepeat::NoRepeat)
            phase.setWidth(phaseFromExtent(phase.width(), borderBoxRect.x() - extent.x(), tileSize.width() + spaceSize.width()));
        if (backgroundRepeatY != FillRepeat::NoRepeat)
            phase.setHeight(phaseFromExtent(phase.height(), borderBoxRect.y() - extent.y(), tileSize.height() + spaceSize.height()));
    }

    if (fixedAttachment) {
        LayoutPoint attachmentPoint = borderBoxRect.location();
        phase.expand(std::max<LayoutUnit>(attachmentPoint.x() - destinationRect.x(), 0), std::max<LayoutUnit>(attachmentPoint.y() - destinationRect.y(), 0));
    }

    auto unclippedDestinationRect = destinationRect;
    destinationRect.intersect(extent);
    if (!fixedAttachment && !destinationRect.isEmpty()) {
        // Clipping the start of a tile that doesn't repeat moves into the tile.
        if (backgroundRepeatX == FillRepeat::NoRepeat)
            phase.setWidth(phase.width() + destinationRect.x() - unclippedDestinationRect.x());
        if (backgroundRepeatY == FillRepeat::NoRepeat)
            phase.setHeight(phase.height() + destinationRect.y() - unclippedDestinationRect.y());
    }

    auto tileSizeWithoutPixelSnapping = tileSize;
    pixelSnapBackgroundImageGeometryForPainting(destinationRect, tileSize, phase, spaceSize, snappingScaleFactor);

    return BackgroundImageGeometry(destinationRect, tileSizeWithoutPixelSnapping, tileSize, phase, spaceSize, fixedAttachment);
}

template<typename Layer> LayoutSize BackgroundPainter::calculateFillTileSize(const RenderBoxModelObject& renderer, const Layer& fillLayer, Style::ZoomFactor zoom, const LayoutSize& positioningAreaSize)
{
    RefPtr image = fillLayer.image().tryStyleImage();
    auto devicePixelSize = LayoutUnit { 1.0 / renderer.documentState().deviceScaleFactor };

    using Sizing = typename FillLayerSizingKind<Layer>::type;

    Sizing layerSizing {
        positioningAreaSize,
        ObjectSizeNegotiation::SpecifiedSize::none(),
        ObjectSizeNegotiation::SizingConstraint::None
    };

    LayoutSize imageIntrinsicSize;
    if (image) {
        imageIntrinsicSize = renderer.calculateImageIntrinsicDimensions(*image, layerSizing, RenderBoxModelObject::ScaleByUsedZoom::Yes);
        auto inverseResolution = narrowPrecisionToFloat(1 / image->imageResolution().value);
        imageIntrinsicSize.scale(inverseResolution, inverseResolution);
    } else
        imageIntrinsicSize = positioningAreaSize;

    auto handleKeyword = [&](auto keyword) -> LayoutSize {
        auto resolveSize = [&](FloatSize aspectRatio) -> LayoutSize {
            Sizing sizing {
                FloatSize { positioningAreaSize },
                ObjectSizeNegotiation::SpecifiedSize::none(),
                keyword.value == CSSValueID::Contain ? ObjectSizeNegotiation::SizingConstraint::Contain : ObjectSizeNegotiation::SizingConstraint::Cover
            };

            auto naturalDimensions = NaturalDimensions {
                .width = std::nullopt,
                .height = std::nullopt,
                .aspectRatio = aspectRatio
            };

            auto tileSize = LayoutSize { sizing.resolve(naturalDimensions).size() };
            if (tileSize.isEmpty())
                return { };

            return tileSize.expandedTo({ devicePixelSize, devicePixelSize });
        };

        if (image) {
            auto naturalDimensionsAspectRatio = image->naturalDimensions(renderer, layerSizing).aspectRatio;
            if (!naturalDimensionsAspectRatio)
                return positioningAreaSize;

            if (imageIntrinsicSize.isEmpty())
                return resolveSize(*naturalDimensionsAspectRatio);
        } else {
            if (imageIntrinsicSize.isEmpty())
                return { };
        }

        return resolveSize(imageIntrinsicSize);
    };

    return WTF::switchOn(fillLayer.size(),
        [&](const CSS::Keyword::Cover& keyword) {
            return handleKeyword(keyword);
        },
        [&](const CSS::Keyword::Contain& keyword) {
            return handleKeyword(keyword);
        },
        [&](const Style::BackgroundSize::LengthSize& size) {
            auto tileSize = positioningAreaSize;

            auto& layerWidth = size.width();
            auto& layerHeight = size.height();

            if (auto fixed = layerWidth.tryFixed()) {
                auto resolvedWidth = Style::evaluate<LayoutUnit>(*fixed, zoom);
                // Non-zero resolved value should always produce some content.
                tileSize.setWidth(!resolvedWidth ? 0_lu : std::max(devicePixelSize, resolvedWidth));
            } else if (layerWidth.isPercentOrCalculated()) {
                auto resolvedWidth = Style::evaluate<LayoutUnit>(layerWidth, positioningAreaSize.width(), zoom);
                // Non-zero resolved value should always produce some content.
                tileSize.setWidth(!resolvedWidth ? 0_lu : std::max(devicePixelSize, resolvedWidth));
            }

            if (auto fixed = layerHeight.tryFixed()) {
                auto resolvedHeight = Style::evaluate<LayoutUnit>(*fixed, zoom);
                // Non-zero resolved value should always produce some content.
                tileSize.setHeight(!resolvedHeight ? 0_lu : std::max(devicePixelSize, resolvedHeight));
            } else if (layerHeight.isPercentOrCalculated()) {
                auto resolvedHeight = Style::evaluate<LayoutUnit>(layerHeight, positioningAreaSize.height(), zoom);
                // Non-zero resolved value should always produce some content.
                tileSize.setHeight(!resolvedHeight ? 0_lu : std::max(devicePixelSize, resolvedHeight));
            }

            // "An auto value for one dimension is resolved by using the image's natural aspect ratio
            // and the size of the other dimension, or failing that, using the image's natural size,
            // or failing that, treating it as 100%."
            // https://drafts.csswg.org/css-backgrounds/#valdef-background-size-auto
            auto naturalDimensions = image ? image->naturalDimensions(renderer, layerSizing) : NaturalDimensions::none();
            if (layerWidth.isAuto() && !layerHeight.isAuto()) {
                if (naturalDimensions.hasUsableAspectRatio())
                    tileSize.setWidth(LayoutUnit { tileSize.height() * naturalDimensions.aspectRatio->width() / naturalDimensions.aspectRatio->height() });
                else
                    tileSize.setWidth(imageIntrinsicSize.width());
            } else if (!layerWidth.isAuto() && layerHeight.isAuto()) {
                if (naturalDimensions.hasUsableAspectRatio())
                    tileSize.setHeight(LayoutUnit { tileSize.width() * naturalDimensions.aspectRatio->height() / naturalDimensions.aspectRatio->width() });
                else
                    tileSize.setHeight(imageIntrinsicSize.height());
            } else if (layerWidth.isAuto() && layerHeight.isAuto()) {
                // If both width and height are auto, use the image's intrinsic size.
                tileSize = imageIntrinsicSize;
            }

            tileSize.clampNegativeToZero();
            return tileSize;
        }
    );
}

void BackgroundPainter::paintBoxShadow(const LayoutRect& paintRect, const UsedStyle& usedStyle, Style::ShadowStyle shadowStyle, RectEdges<bool> closedEdges, OuterShadowPainting outerShadowPainting) const
{
    auto& style = usedStyle.computedStyle();
    // FIXME: Deal with border-image. Would be great to use border-image as a mask.
    GraphicsContext& context = m_paintInfo.context();
    if (context.paintingDisabled() || style.boxShadow().isNone())
        return;

    const auto borderShape = BorderShapePainter::shapeForBorderRect(usedStyle, paintRect, closedEdges);

    bool hasShapedBorder = usedStyle.hasBorderRadiusOrBorderShape();
    float snappingScaleFactor = documentState().pixelSnappingScaleFactor;

    bool hasOpaqueBackground = style.visitedDependentUsedBackgroundColorApplyingColorFilter(m_paintInfo.paintBehavior).isOpaque();
    const auto& zoomFactor = style.usedZoomForLength();
    for (const auto& shadow : style.boxShadow()) {
        if (Style::shadowStyle(shadow) != shadowStyle)
            continue;

        LayoutSize shadowOffset(shadow.location.x().resolveZoom(zoomFactor), shadow.location.y().resolveZoom(zoomFactor));
        LayoutUnit shadowPaintingExtent = Style::paintingExtent(shadow, zoomFactor);
        LayoutUnit shadowSpread = LayoutUnit(shadow.spread.resolveZoom(zoomFactor));
        auto shadowRadius = shadow.blur.resolveZoom(zoomFactor);

        if (shadowOffset.isZero() && !shadowRadius && !shadowSpread)
            continue;

        Style::ColorResolver colorResolver { style };
#if ENABLE(ADAPTIVE_DARK_MODE)
        auto shadowColor = AXCustomColorModeController::shadowColor(colorResolver, style, shadow);
#else
        auto shadowColor = colorResolver.colorResolvingCurrentColorApplyingColorFilter(shadow.color);
#endif

        auto shouldInflateBorderRect = [&] {
            if (!hasOpaqueBackground)
                return false;

            if (outerShadowPainting == OuterShadowPainting::GroupedWithShape)
                return false;

            // FIXME: The function to decide on the policy based on the transform should be a named function.
            // FIXME: It's not clear if this check is right. What about integral scale factors?
            auto transform = context.getCTM();
            if (transform.a() != 1 || (transform.d() != 1 && transform.d() != -1) || transform.b() || transform.c())
                return true;

            return false;
        };

        if (!Style::isInset(shadow)) {
            auto shadowShape = [&] {
                if (!shadowSpread)
                    return borderShape;

                auto spreadRect = paintRect;
                if (shadowSpread < 0) {
                    auto inflateX = std::max(shadowSpread, -paintRect.width() / 2);
                    auto inflateY = std::max(shadowSpread, -paintRect.height() / 2);
                    spreadRect.inflate(LayoutSize { inflateX, inflateY });
                } else
                    spreadRect.inflate(shadowSpread);
                return BorderShapePainter::shapeForOffsetRect(usedStyle, paintRect, spreadRect, { }, closedEdges);
            }();

            if (shadowShape.isEmpty())
                continue;

            // If the box is opaque, it is unnecessary to clip it out. However, doing so saves time
            // when painting the shadow. On the other hand, it introduces subpixel gaps along the
            // corners. Those are avoided by insetting the clipping path by one pixel.
            auto adjustedBorderShape = borderShape;
            if (shouldInflateBorderRect())
                adjustedBorderShape.inflate(-1_lu);

            auto shadowRect = paintRect;
            shadowRect.inflate(shadowPaintingExtent + shadowSpread);
            shadowRect.move(shadowOffset);

            if (!closedEdges.left())
                shadowRect.shiftXEdgeTo(paintRect.x());

            if (!closedEdges.top())
                shadowRect.shiftYEdgeTo(paintRect.y());

            if (!closedEdges.right())
                shadowRect.shiftMaxXEdgeTo(paintRect.maxX());

            if (!closedEdges.bottom())
                shadowRect.shiftMaxYEdgeTo(paintRect.maxY());

            // A border-shape can extend outside of the shape's rect, and so can its shadow, so the clip has to cover the path.
            std::optional<FloatRect> shadowShapePathBounds;
            if (shadowShape.requiresPathBasedRendering()) {
                shadowShapePathBounds = shadowShape.pathForOuterShape(snappingScaleFactor).fastBoundingRect();
                auto shadowBounds = LayoutRect { *shadowShapePathBounds };
                shadowBounds.inflate(shadowPaintingExtent);
                shadowBounds.move(shadowOffset);
                shadowRect.unite(shadowBounds);
            }

            auto pixelSnappedShadowRect = snapRectToDevicePixels(shadowRect, snappingScaleFactor);

            GraphicsContextStateSaver stateSaver(context);
            context.clip(pixelSnappedShadowRect);

            // Move the fill just outside the clip, adding at least 1 pixel of separation so that the fill does not
            // bleed in (due to antialiasing) if the context is transformed.
            LayoutUnit xOffset = paintRect.width() + std::max<LayoutUnit>(0, shadowOffset.width()) + shadowPaintingExtent + 2 * shadowSpread + LayoutUnit(1);
            if (shadowShapePathBounds) {
                // Move the shape by enough to put the start of its path outside the clip.
                xOffset = std::max(xOffset, LayoutUnit(std::ceil(shadowRect.maxX().toFloat() - shadowShapePathBounds->x())) + LayoutUnit(1));
            }
            LayoutSize extraOffset(xOffset.ceil(), 0);
            shadowOffset -= extraOffset;
            shadowShape.move(extraOffset);

            auto pixelSnappedFillRect = shadowShape.snappedOuterRect(snappingScaleFactor);

            LayoutPoint shadowRectOrigin = shadowShape.borderRect().location() + shadowOffset;
            FloatPoint snappedShadowOrigin = FloatPoint(roundToDevicePixel(shadowRectOrigin.x(), snappingScaleFactor), roundToDevicePixel(shadowRectOrigin.y(), snappingScaleFactor));
            FloatSize snappedShadowOffset = snappedShadowOrigin - pixelSnappedFillRect.location();

            context.setDropShadow({ snappedShadowOffset, shadowRadius, shadowColor, shadow.isWebkitBoxShadow ? ShadowRadiusMode::Legacy : ShadowRadiusMode::Default });

            adjustedBorderShape.clipOutOuterShape(context, snappingScaleFactor);

            if (hasShapedBorder) {
                auto influenceShape = BorderShapePainter::shapeForBorderRect(usedStyle, shadowRect);
                auto influenceRadii = influenceShape.radii();
                influenceRadii.expand(2 * shadowPaintingExtent + shadowSpread);
                influenceShape.setRadii(influenceRadii);

                if (!shadowShape.requiresPathBasedRendering() && !shadowShape.hasNonRoundCornerShape() && influenceShape.outerShapeContains(m_paintInfo.rect))
                    context.fillRect(shadowShape.snappedOuterRect(snappingScaleFactor), Color::black);
                else
                    shadowShape.fillOuterShape(context, Color::black, snappingScaleFactor);
            } else
                context.fillRect(pixelSnappedFillRect, Color::black);
        } else {
            // Inset shadow.
            auto borderWidthsWithSpread = borderShape.borderWidths() + RectEdges<LayoutUnit> { shadowSpread };

            auto outerRectExpandedToObscureOpenEdges = paintRect;

            auto shadowInfluence = shadowPaintingExtent + shadowSpread;
            if (!closedEdges.left())
                outerRectExpandedToObscureOpenEdges.shiftXEdgeBy(-(std::max<LayoutUnit>(shadowOffset.width(), 0) + shadowInfluence));
            if (!closedEdges.top())
                outerRectExpandedToObscureOpenEdges.shiftYEdgeBy(-(std::max<LayoutUnit>(shadowOffset.height(), 0) + shadowInfluence));
            if (!closedEdges.right())
                outerRectExpandedToObscureOpenEdges.setWidth(outerRectExpandedToObscureOpenEdges.width() - std::min<LayoutUnit>(shadowOffset.width(), 0) + shadowInfluence);
            if (!closedEdges.bottom())
                outerRectExpandedToObscureOpenEdges.setHeight(outerRectExpandedToObscureOpenEdges.height() - std::min<LayoutUnit>(shadowOffset.height(), 0) + shadowInfluence);

            // For a border-shape, the shadow is cast by everything outside the inner edge of the shape moved inwards by the spread;
            // we need to compute that path by insetting.
            auto shapeForInnerHole = [&] {
                if (!borderShape.requiresPathBasedRendering())
                    return BorderShapePainter(outerRectExpandedToObscureOpenEdges, borderWidthsWithSpread, borderShape.radii(), borderShape.cornerCurvatures());

                auto shape = BorderShapePainter(outerRectExpandedToObscureOpenEdges, borderShape.borderWidths(), borderShape.radii(), borderShape.cornerCurvatures());
                shape.copyBorderShapeFrom(borderShape);
                shape.setInnerEdgeOffset(-shadowSpread.toFloat());
                return shape;
            }();
            if (shapeForInnerHole.snappedInnerRect(snappingScaleFactor).isEmpty()) {
                borderShape.fillInnerShape(context, shadowColor, snappingScaleFactor);
                continue;
            }

            auto areaCastingShadowInHole = [](const LayoutRect& holeRect, LayoutUnit shadowExtent, LayoutUnit shadowSpread, const LayoutSize& shadowOffset) {
                auto bounds = holeRect;
                bounds.inflate(shadowExtent);

                if (shadowSpread < 0)
                    bounds.inflate(-shadowSpread);

                LayoutRect offsetBounds = bounds;
                offsetBounds.move(-shadowOffset);
                return unionRect(bounds, offsetBounds);
            };

            auto fillColor = shadowColor.opaqueColor();
            auto shadowCastingRect = areaCastingShadowInHole(borderShape.innerEdgeRect(), shadowPaintingExtent, shadowSpread, shadowOffset);
            if (shapeForInnerHole.requiresPathBasedRendering()) {
                // The hole is cut out of the rect with the even-odd rule, so the rect has to cover all of the hole, which can extend outside of the inner edge rect.
                auto holeBounds = LayoutRect { shapeForInnerHole.pathForInnerShape(snappingScaleFactor).fastBoundingRect() };
                shadowCastingRect.unite(areaCastingShadowInHole(holeBounds, shadowPaintingExtent, shadowSpread, shadowOffset));
            }

            GraphicsContextStateSaver stateSaver(context);

            borderShape.clipToInnerShape(context, snappingScaleFactor);

            LayoutUnit xOffset = 2 * paintRect.width() + std::max<LayoutUnit>(0, shadowOffset.width()) + shadowPaintingExtent - 2 * shadowSpread + LayoutUnit(1);
            LayoutSize extraOffset(xOffset.ceil(), 0);

            context.translate(extraOffset);
            shadowOffset -= extraOffset;

            auto snappedShadowOffset = roundSizeToDevicePixels(shadowOffset, snappingScaleFactor);
            context.setDropShadow({ snappedShadowOffset, shadowRadius, shadowColor, shadow.isWebkitBoxShadow ? ShadowRadiusMode::Legacy : ShadowRadiusMode::Default });

            shapeForInnerHole.fillRectWithInnerHoleShape(context, shadowCastingRect, fillColor, snappingScaleFactor);
        }
    }
}

bool BackgroundPainter::hasInsetBoxShadow(const Style::ComputedStyle& style)
{
    for (const auto& shadow : style.boxShadow()) {
        if (Style::isInset(shadow))
            return true;
    }
    return false;
}

bool BackgroundPainter::hasOuterBoxShadow(const Style::ComputedStyle& style)
{
    for (const auto& shadow : style.boxShadow()) {
        if (!Style::isInset(shadow))
            return true;
    }
    return false;
}

bool BackgroundPainter::boxShadowShouldBeAppliedToBackground(const RenderBoxModelObject& renderer, const LayoutPoint& paintOffset, BleedAvoidance bleedAvoidance, const InlineIterator::InlineBoxIterator& inlineBox)
{
    if (bleedAvoidance != BleedAvoidance::None)
        return false;

    CheckedRef style = renderer.style();

    if (style->hasUsedAppearance())
        return false;

    bool hasOneNormalBoxShadow = false;
    for (const auto& currentShadow : style->boxShadow()) {
        if (Style::isInset(currentShadow))
            continue;

        if (hasOneNormalBoxShadow)
            return false;
        hasOneNormalBoxShadow = true;

        if (!Style::isZero(currentShadow.spread))
            return false;
    }

    if (!hasOneNormalBoxShadow)
        return false;

    auto backgroundColor = style->visitedDependentUsedBackgroundColorApplyingColorFilter();
    if (!backgroundColor.isOpaque())
        return false;

    auto& lastBackgroundLayer = style->backgroundLayers().usedLast();

    if (lastBackgroundLayer.clip() != FillBox::BorderBox)
        return false;

    RefPtr image = lastBackgroundLayer.image().tryStyleImage();
    if (image && renderer.usedStyle().hasBorderRadius())
        return false;

    auto applyToInlineBox = [&] {
        // The checks here match how paintFillLayer() decides whether to clip (if it does, the shadow
        // would be clipped out, so it has to be drawn separately).
        if (inlineBox->isRootInlineBox())
            return true;
        if (!inlineBox->nextInlineBoxLineLeftward() && !inlineBox->nextInlineBoxLineRightward())
            return true;
        CheckedRef renderer = inlineBox->renderer();
        bool hasFillImage = image && image->canRender(renderer.ptr());
        return !hasFillImage && !renderer->usedStyle().hasBorderRadius();
    };

    if (inlineBox && !applyToInlineBox())
        return false;

    if (renderer.hasNonVisibleOverflow() && lastBackgroundLayer.attachment() == FillAttachment::LocalBackground)
        return false;

    if (is<RenderTableCell>(renderer))
        return false;

    if (auto* imageRenderer = dynamicDowncast<RenderImage>(renderer))
        return !const_cast<const RenderImage&>(*imageRenderer).backgroundIsKnownToBeObscured(paintOffset);

    return true;
}

const Document& BackgroundPainter::document() const
{
    return m_renderer->document();
}

const RenderView& BackgroundPainter::view() const
{
    return m_renderer->view();
}

const RenderTreeDocumentState& BackgroundPainter::documentState() const
{
    return m_renderer->documentState();
}

} // namespace Paint
} // namespace WebCore
