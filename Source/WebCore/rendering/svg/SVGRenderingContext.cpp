/*
 * Copyright (C) 2007, 2008 Rob Buis <buis@kde.org>
 * Copyright (C) 2007 Nikolas Zimmermann <zimmermann@kde.org>
 * Copyright (C) 2007 Eric Seidel <eric@webkit.org>
 * Copyright (C) 2009 Google, Inc. All rights reserved.
 * Copyright (C) 2009 Dirk Schulze <krit@webkit.org>
 * Copyright (C) Research In Motion Limited 2009-2010. All rights reserved.
 * Copyright (C) 2018 Adobe Systems Incorporated. All rights reserved.
 * Copyright (C) 2022 Apple Inc. All rights reserved.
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
 */

#include "config.h"
#include "SVGRenderingContext.h"

#include "DisplayIteratorBox.h"
#include "DocumentPage.h"
#include "LegacyRenderSVGImage.h"
#include "LegacyRenderSVGResourceClipper.h"
#include "LegacyRenderSVGResourceFilter.h"
#include "LegacyRenderSVGResourceMasker.h"
#include "LegacyRenderSVGRoot.h"
#include "LocalFrame.h"
#include "LocalFrameView.h"
#include "LocalFrameViewInlines.h"
#include "NativeImage.h"
#include "PaintDispatcher.h"
#include "PathOperation.h"
#include "RenderElementInlines.h"
#include "RenderLayer.h"
#include "RenderSVGText.h"
#include "RenderView.h"
#include "SVGElementTypeHelpers.h"
#include "SVGGraphicsElement.h"
#include "SVGLengthContext.h"
#include "SVGResources.h"
#include "SVGResourcesCache.h"
#include "Settings.h"
#include "StylePrimitiveNumericTypes+Evaluation.h"
#include <numbers>
#include <wtf/MathExtras.h>

namespace WebCore {

NODELETE static inline bool isRenderingMaskImage(const RenderObject& object)
{
    return object.view().frameView().paintBehavior().contains(PaintBehavior::RenderingSVGClipOrMask);
}

SVGRenderingContext::SVGRenderingContext(SVGRenderingContext&& other)
    : m_renderer { other.m_renderer }
    , m_paintInfo { other.m_paintInfo }
    , m_savedContext { other.m_savedContext }
    , m_filter { WTF::move(other.m_filter) }
    , m_filterSourceImage { WTF::move(other.m_filterSourceImage) }
    , m_savedPaintRect { other.m_savedPaintRect }
    , m_renderingFlags { std::exchange(other.m_renderingFlags, 0) }
    , m_pathClippingIsEntirelyWithinRendererContents { other.m_pathClippingIsEntirelyWithinRendererContents }
{
}

SVGRenderingContext::~SVGRenderingContext()
{
    // Fast path if we don't need to restore anything.
    if (!(m_renderingFlags & ActionsNeeded))
        return;

    ASSERT(m_renderer && m_paintInfo);

    if (m_renderingFlags & EndFilterLayer) {
        // The filter's renderer may have been destroyed by a layout triggered while painting its
        // source image (e.g. an external SVG filter laid out by a nested SVGImage paint). If so,
        // skip postApplyResource() but still restore the paint context and release the source image.
        if (CheckedPtr filter = m_filter) {
            GraphicsContext* contextPtr = &m_paintInfo->context();
            filter->postApplyResource(*protect(m_renderer), contextPtr, { }, nullptr, nullptr);
        }
        m_paintInfo->setContext(*m_savedContext);
        m_paintInfo->rect = m_savedPaintRect;
        m_filterSourceImage = nullptr;
    }

    if (m_renderingFlags & EndMaskLayer)
        m_paintInfo->context().endTransparencyLayer();

    if (m_renderingFlags & EndOpacityLayer)
        m_paintInfo->context().endTransparencyLayer();

    if (m_renderingFlags & RestoreGraphicsContext)
        m_paintInfo->context().restore();
}

void SVGRenderingContext::prepareToRenderSVGContent(RenderElement& renderer, PaintInfo& paintInfo, NeedsGraphicsContextSave needsGraphicsContextSave)
{
#ifndef NDEBUG
    // This function must not be called twice!
    ASSERT(!(m_renderingFlags & PrepareToRenderSVGContentWasCalled));
    m_renderingFlags |= PrepareToRenderSVGContentWasCalled;
#endif

    m_renderer = &renderer;
    m_paintInfo = &paintInfo;
    m_filter = nullptr;

    // We need to save / restore the context even if the initialization failed.
    if (needsGraphicsContextSave == SaveGraphicsContext) {
        m_paintInfo->context().save();
        m_renderingFlags |= RestoreGraphicsContext;
    }

    CheckedRef style = renderer.style();

    // Setup transparency layers before setting up SVG resources!
    bool isRenderingMask = isRenderingMaskImage(renderer);
    // RenderLayer takes care of root opacity.
    float opacity = (renderer.isLegacyRenderSVGRoot() || isRenderingMask) ? 1 : Style::evaluate<float>(style->opacity());
    bool hasBlendMode = style->usedBlendMode() != BlendMode::Normal;
    bool hasIsolation = style->isolation() != Isolation::Auto;
    bool isolateMaskForBlending = false;

    if (style->hasPositionedMask()) {
        if (auto* graphicsElement = dynamicDowncast<SVGGraphicsElement>(*renderer.element()))
            isolateMaskForBlending = graphicsElement->shouldIsolateBlending();
    }

    if (!(renderer.pageSettings().layerBasedSVGEngineEnabled && is<RenderSVGText>(renderer))) {
        if (opacity < 1 || hasBlendMode || isolateMaskForBlending || hasIsolation) {
            FloatRect repaintRect = renderer.repaintRectInLocalCoordinates();
            m_paintInfo->context().clip(repaintRect);

            if (hasBlendMode)
                m_paintInfo->context().setCompositeOperation(m_paintInfo->context().compositeOperation(), style->usedBlendMode());

            m_paintInfo->context().beginTransparencyLayer(opacity);

            if (hasBlendMode)
                m_paintInfo->context().setCompositeOperation(m_paintInfo->context().compositeOperation(), BlendMode::Normal);

            m_renderingFlags |= EndOpacityLayer;
        }
    }

    bool hasSimpleClip = WTF::holdsAlternative<Style::BasicShapePath>(style->clipPath()) || WTF::holdsAlternative<Style::BoxPath>(style->clipPath());
    if (hasSimpleClip && !is<LegacyRenderSVGRoot>(renderer))
        SVGRenderSupport::clipContextToCSSClippingArea(m_paintInfo->context(), renderer);

    // FIXME: Text painting under LBSE reaches this code path, since all text painting code is shared between legacy / LBSE.
    SVGResources* resources = nullptr;
    if (!renderer.pageSettings().layerBasedSVGEngineEnabled)
        resources = SVGResourcesCache::cachedResourcesForRenderer(renderer);

    if (!resources) {
        m_renderingFlags |= RenderingPrepared;
        return;
    }

    if (!isRenderingMask) {
        if (CheckedPtr masker = resources->masker()) {
            GraphicsContext* contextPtr = &m_paintInfo->context();
            auto result = masker->applyResource(renderer, style, contextPtr, { });
            m_paintInfo->setContext(*contextPtr);
            if (!resourceWasApplied(result))
                return;

            m_paintInfo->context().beginTransparencyLayer(1);
            m_renderingFlags |= EndMaskLayer;
        }
    }

    CheckedPtr clipper = resources->clipper();
    if (!hasSimpleClip && clipper && !is<LegacyRenderSVGRoot>(renderer)) {
        GraphicsContext* contextPtr = &m_paintInfo->context();
        auto result = clipper->applyResource(renderer, style, contextPtr, { });
        m_paintInfo->setContext(*contextPtr);
        if (!resourceWasApplied(result))
            return;

        m_pathClippingIsEntirelyWithinRendererContents = result.contains(LegacyRenderSVGResource::ApplyResult::ClipContainsRendererContent);
    }

    if (!isRenderingMask) {
        CheckedPtr filter = resources->filter();
        m_filter = filter.get();
        if (filter && !filter->isIdentity()) {
            m_savedContext = &m_paintInfo->context();
            m_savedPaintRect = m_paintInfo->rect;
            // Return with false here may mean that we don't need to draw the content
            // (because it was either drawn before or empty) but we still need to apply the filter.
            m_renderingFlags |= EndFilterLayer;
            GraphicsContext* contextPtr = &m_paintInfo->context();
            auto result = filter->applyResource(renderer, style, contextPtr, { });
            m_filterSourceImage = filter->sourceImage(renderer);
            m_paintInfo->setContext(*contextPtr);
            if (!resourceWasApplied(result))
                return;

            // Since we're caching the resulting bitmap and do not invalidate it on repaint rect
            // changes, we need to paint the whole filter region. Otherwise, elements not visible
            // at the time of the initial paint (due to scrolling, window size, etc.) will never
            // be drawn.
            m_paintInfo->rect = IntRect(filter->drawingRegion(renderer));
        }
    }

    m_renderingFlags |= RenderingPrepared;
}

NODELETE static AffineTransform& currentContentTransformation()
{
    static NeverDestroyed<AffineTransform> s_currentContentTransformation;
    return s_currentContentTransformation;
}

static CheckedPtr<const RenderObject> accumulateTransformsUpToSVGRoot(const RenderObject& renderer, AffineTransform& transform)
{
    for (CheckedPtr<const RenderObject> ancestor = &renderer; ancestor; ancestor = ancestor->parent()) {
        transform = ancestor->localToParentTransform() * transform;
        if (ancestor->isRenderOrLegacyRenderSVGRoot())
            return ancestor;
    }
    return nullptr;
}

float SVGRenderingContext::calculateScreenFontSizeScalingFactor(const RenderObject& renderer)
{
    // Like for HTML text, the CSS transforms of the outermost <svg> and its ancestors do not affect the font size.
    AffineTransform ctm = currentContentTransformation();
    accumulateTransformsUpToSVGRoot(renderer, ctm);
    ctm.scale(renderer.documentState().deviceScaleFactor);
    return narrowPrecisionToFloat(std::hypot(ctm.xScale(), ctm.yScale()) / std::numbers::sqrt2);
}

AffineTransform SVGRenderingContext::calculateTransformationToOutermostCoordinateSystem(const RenderObject& renderer)
{
    AffineTransform absoluteTransform = currentContentTransformation();

    float deviceScaleFactor = renderer.documentState().deviceScaleFactor;
    auto svgRoot = accumulateTransformsUpToSVGRoot(renderer, absoluteTransform);

    // Continue walking up the layer tree, accumulating CSS transforms.
    CheckedPtr layer = svgRoot ? svgRoot->enclosingLayer() : nullptr;
    while (layer) {
        if (TransformationMatrix* layerTransform = layer->transform())
            absoluteTransform = layerTransform->toAffineTransform() * absoluteTransform;

        // We can stop at compositing layers, to match the backing resolution.
        if (layer->isComposited())
            break;

        layer = layer->parent();
    }

    absoluteTransform.scale(deviceScaleFactor);
    return absoluteTransform;
}

void SVGRenderingContext::renderSubtreeToContext(GraphicsContext& context, RenderElement& item, const AffineTransform& subtreeContentTransformation)
{
    // Rendering into a buffer implies we're being used for masking, clipping, patterns or filters. In each of these
    // cases we don't want to paint the selection.
    PaintInfo info(context, LayoutRect::infiniteRect(), PaintPhase::Foreground, PaintBehavior::SkipSelectionHighlight);

    AffineTransform& contentTransformation = currentContentTransformation();
    AffineTransform savedContentTransformation = contentTransformation;
    contentTransformation = subtreeContentTransformation * contentTransformation;

    ASSERT(!item.needsLayout());
    if (CheckedPtr box = dynamicDowncast<RenderBox>(item); box && Paint::isBoxTreeBox(*box))
        Paint::paint(*DisplayIterator::rootBoxFor(*box), info, box->location());
    else
        Paint::paintSVG(item, info, { });

    contentTransformation = savedContentTransformation;
}

void SVGRenderingContext::clipToNativeImage(GraphicsContext& context, const IntRect& scaledRect, const FloatSize& scale, RefPtr<NativeImage>& image, bool safeToClear)
{
    if (!image)
        return;

    AffineTransform absoluteTransform;
    absoluteTransform.scale(scale.width(), scale.height());

    // The mask image has been created in the absolute coordinate space, as the image should not be scaled.
    // So the actual masking process has to be done in the absolute coordinate space as well.
    context.concatCTM(valueOrDefault(absoluteTransform.inverse()));
    context.clip(scaledRect);
    context.clipToNativeImage(*image, scaledRect);
    context.concatCTM(absoluteTransform);

    // When nesting resources, with objectBoundingBox as content unit types, there's no use in caching the
    // resulting image as the parent resource already caches the result.
    if (safeToClear && !currentContentTransformation().isIdentity())
        image = nullptr;
}

bool SVGRenderingContext::bufferForeground(RefPtr<ImageBuffer>& imageBuffer)
{
    ASSERT(m_paintInfo);
    FloatRect boundingBox = protect(m_renderer)->objectBoundingBox();

    // Invalidate an existing buffer if the scale is not correct.
    if (imageBuffer) {
        AffineTransform transform = m_paintInfo->context().getCTM(GraphicsContext::DefinitelyIncludeDeviceScale);
        IntSize expandedBoundingBox = expandedIntSize(boundingBox.size());
        IntSize bufferSize(static_cast<int>(ceil(expandedBoundingBox.width() * transform.xScale())), static_cast<int>(ceil(expandedBoundingBox.height() * transform.yScale())));
        if (bufferSize != imageBuffer->backendSize())
            imageBuffer = nullptr;
    }

    // Create a new buffer and paint the foreground into it.
    if (!imageBuffer) {
        imageBuffer = m_paintInfo->context().createAlignedImageBuffer(expandedIntSize(boundingBox.size()));
        if (!imageBuffer)
            return false;
    }

    GraphicsContext& bufferedRenderingContext = imageBuffer->context();
    bufferedRenderingContext.translate(-boundingBox.location());
    PaintInfo bufferedInfo(*m_paintInfo);
    bufferedInfo.setContext(bufferedRenderingContext);
    protect(downcast<LegacyRenderSVGImage>(*m_renderer))->paintForeground(bufferedInfo);

    m_paintInfo->context().drawImageBuffer(*imageBuffer, boundingBox);
    return true;
}

}
