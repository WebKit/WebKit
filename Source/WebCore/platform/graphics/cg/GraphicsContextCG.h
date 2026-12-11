/*
 * Copyright (C) 2006-2024 Apple Inc. All rights reserved.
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

#pragma once

#if USE(CG)

#include <WebCore/ColorSpaceCG.h>
#include <WebCore/GraphicsContext.h>
#include <wtf/TZoneMalloc.h>

namespace WebCore {

class WEBCORE_EXPORT GraphicsContextCG : public GraphicsContext {
    WTF_MAKE_TZONE_ALLOCATED_EXPORT(GraphicsContextCG, WEBCORE_EXPORT);
public:
    enum CGContextSource {
        Unknown,
        CGContextFromCALayer
    };
    GraphicsContextCG(CGContextRef, CGContextSource = CGContextSource::Unknown, std::optional<RenderingMode> knownRenderingMode = std::nullopt);

    ~GraphicsContextCG();

    bool hasPlatformContext() const final;

    // Returns the platform context for any purpose, including draws. Conservative estimate.
    CGContextRef platformContext() const final { return contextForDraw(); }

    // Applies any pending GraphicsContextState changes to the platform context. Use this when the CGContext is
    // going to be used directly (for example, to stroke a path), without drawing through this GraphicsContext.
    void updatePlatformContextStateIfNeeded() const;

    const ColorSpace& colorSpace() const final;

    void save(GraphicsContextState::Purpose = GraphicsContextState::Purpose::SaveRestore) final;
    bool restore(GraphicsContextState::Purpose = GraphicsContextState::Purpose::SaveRestore) final;

    using GraphicsContext::drawNativeImage;
    void drawNativeImage(const NativeImage&, const FloatRect& destRect, const FloatRect& srcRect, RasterDrawingOptions = { }) final;
    void drawGlyphsImmediate(const FontBase&, std::span<const GlyphBufferGlyph>, std::span<const GlyphBufferAdvance>, const FloatPoint&, FontSmoothingMode) final;
    void drawRect(const FloatRect&, float borderThickness = 1) final;
    void drawLine(const FloatPoint&, const FloatPoint&) final;
    void drawEllipse(const FloatRect&) final;

    void drawPath(const Path&) final;
    void fillPath(const Path&) final;
    void strokePath(const Path&) final;

    void beginTransparencyLayer(float opacity) final;
    void beginTransparencyLayer(CompositeOperator, BlendMode) final;
    void endTransparencyLayer() final;

    void applyDeviceScaleFactor(float factor) final;

    using GraphicsContext::fillRect;
    void fillRect(const FloatRect&, RequiresClipToRect = RequiresClipToRect::Yes) final;
    void fillRect(const FloatRect&, const Color&) final;
    void fillRect(const FloatRect&, const Gradient&, const AffineTransform&, RequiresClipToRect = RequiresClipToRect::Yes) final;
    void fillRoundedRectImpl(const FloatRoundedRect&, const Color&) final;
    void fillRectWithRoundedHole(const FloatRect&, const FloatRoundedRect& roundedHoleRect, const Color&) final;
    void clearRect(const FloatRect&) final;
    void strokeRect(const FloatRect&, float lineWidth) final;
    void strokeArc(const PathArc&) final;
    void strokeLine(const PathDataLine&) final;

    void fillEllipse(const FloatRect& ellipse) final;
    void strokeEllipse(const FloatRect& ellipse) final;

    bool isCALayerContext() const final;
    bool knownToHaveFloatBasedBacking() const final;

    RenderingMode renderingMode() const final;

    void resetClip() final;
    void clip(const FloatRect&) final;
    void clipOut(const FloatRect&) final;

    void clipOut(const Path&) final;

    void clipPath(const Path&, WindRule = WindRule::EvenOdd) final;
    void clipTransformedPath(const AffineTransform&, const Path&, WindRule = WindRule::EvenOdd) final;

    void clipToNativeImage(const NativeImage&, const FloatRect&) final;

    IntRect clipBounds() const final;

    void setLineCap(LineCap) final;
    void setLineDash(const DashArray&, float dashOffset) final;
    void setLineJoin(LineJoin) final;
    void setMiterLimit(float) final;

    void drawPattern(const NativeImage&, const FloatRect& destRect, const FloatRect& tileRect, const AffineTransform& patternTransform, const FloatPoint& phase, const FloatSize& spacing, RasterDrawingOptions = { }) final;

    using GraphicsContext::scale;
    void scale(const FloatSize&) final;
    void rotate(float angleInRadians) final;
    void translate(float x, float y) final;

    void concatCTM(const AffineTransform&) final;
    void setCTM(const AffineTransform&) override;

    AffineTransform getCTM(IncludeDeviceScale = PossiblyIncludeDeviceScale) const override;

    void drawFocusRing(const Path&, float outlineWidth, const Color&, float zoomFactor) final;
    void drawFocusRing(const Vector<FloatRect>&, float outlineWidth, const Color&, float zoomFactor) final;

    void drawLinesForText(const FloatPoint&, float thickness, std::span<const FloatSegment>, bool isPrinting, bool doubleLines, StrokeStyle) final;

    void drawDotsForDocumentMarker(const FloatRect&, DocumentMarkerLineStyle) final;

    void beginPage(const FloatRect& pageRect) final;
    void endPage() final;

    void setURLForRect(const URL&, const FloatRect&) final;

    void setDestinationForRect(const String& name, const FloatRect&) final;
    void addDestinationAtPoint(const String& name, const FloatPoint&) final;

    bool supportsInternalLinks() const final;

    virtual bool canUseShadowBlur() const;

    FloatRect roundToDevicePixels(const FloatRect&) const;

    // Returns the platform context for draws. Any pending GraphicsContextState changes are
    // applied first, since a draw must observe the current state.
    const RetainPtr<CGContextRef>& contextForDraw() const LIFETIME_BOUND
    {
        ASSERT(m_cgContext);
        m_hasDrawn = true;
        // Applying the pending state does not change the observable state of the context.
        if (m_state.changes())
            const_cast<GraphicsContextCG&>(*this).updatePlatformContextState();
        return m_cgContext;
    }

    // Returns the platform context for purposes of context state change, not draws. Pending
    // GraphicsContextState changes are not applied, so this must not be used by anything that
    // observes the state.
    NODELETE const RetainPtr<CGContextRef>& contextForState() const;

    // Returns false if there has not been any potential draws since last call.
    // Returns true if there has been potential draws since last call.
    NODELETE bool consumeHasDrawn();

#if HAVE(SUPPORT_HDR_DISPLAY)
    void setMaxEDRHeadroom(std::optional<float>) final;
#endif

private:
    // Applying the pending state does not change the observable state of the context, so
    // updatePlatformContextStateIfNeeded() is usable from the const accessors.
    void updatePlatformContextState();

    void setCGDropShadow(const std::optional<GraphicsDropShadow>&, bool shadowsIgnoreTransforms);
    void clearCGDropShadow();
#if HAVE(CGSTYLE_COLORMATRIX_BLUR)
    void setCGGaussianBlur(const GraphicsGaussianBlur&, bool shadowsIgnoreTransforms);
    void setCGColorMatrix(const GraphicsColorMatrix&);
#endif
    void setCGStyle(const std::optional<GraphicsStyle>&, bool shadowsIgnoreTransforms);

    FloatRect boundsIncludingDropShadow(const FloatRect&);
    void paintGradientInClip(const Gradient&, const AffineTransform& gradientSpaceTransform, NOESCAPE const Invocable<FloatRect()> auto& computeContentBounds, NOESCAPE const Invocable<void(CGContextRef)> auto& clip);
#if !HAVE(CGSTYLE_FIXES_DROP_SHADOW_BLUR)
    void paintGradientInCGLayer(const Gradient&, const AffineTransform& gradientSpaceTransform, const FloatRect& contentBounds, NOESCAPE const Invocable<void(CGContextRef)> auto& clip);
#endif

    void applyStrokePattern();
    void applyFillPattern();

    const RetainPtr<CGContextRef> m_cgContext;
    mutable std::optional<ColorSpace> m_colorSpace;
#if HAVE(CGCONTEXT_STROKE_ARC)
    Vector<bool, 8> m_hasLineDashStack;
#endif
#if HAVE(SUPPORT_HDR_DISPLAY)
    std::optional<float> m_maxEDRHeadroom;
#endif
    const RenderingMode m_renderingMode : 2; // NOLINT
    const bool m_isLayerCGContext : 1;
#if HAVE(CGCONTEXT_STROKE_ARC)
    // Whether the renderer draws a butt-capped stroked arc with exactly the coverage of filling its outline.
    const bool m_strokesArcsLikeFills : 1;
    // Whether the gstate has a line dash set through setLineDash(). Some renderers ignore the dash in CGContextStrokeArc.
    bool m_hasLineDash : 1 { false };
#endif
    mutable bool m_userToDeviceTransformKnownToBeIdentity : 1 { false };
    // Flag for pending draws. Start with true because we do not know what commands have been scheduled to the context.
    mutable bool m_hasDrawn : 1 { true };
};

CGAffineTransform getUserToBaseCTM(CGContextRef);

enum class SingularValueSelection : bool { Smallest, Largest };
CGFloat singularValue(const CGAffineTransform& userToBaseCTM, SingularValueSelection);

} // namespace WebCore

#include <WebCore/CGContextStateSaver.h>

#endif // USE(CG)
