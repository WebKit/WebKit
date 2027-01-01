/*
 * Copyright (C) 2020-2023 Apple Inc. All rights reserved.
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
#include "DrawGlyphsRecorder.h"

#include "Color.h"
#include "FloatPoint.h"
#include "Font.h"
#include "FontInlines.h"
#include "FontPlatformData.h"
#include "GlyphBuffer.h"
#include "GraphicsContextCG.h"
#include "ImageBuffer.h"
#include "NativeImage.h"
#include "PathCG.h"
#include "TextMatrixCoreText.h"

#include <CoreText/CoreText.h>
#include <wtf/HashMap.h>
#include <wtf/Lock.h>
#include <wtf/MainThread.h>
#include <wtf/NeverDestroyed.h>
#include <wtf/Vector.h>

namespace WebCore {

class GlyphImageCache {
public:
    static GlyphImageCache& singleton()
    {
        static NeverDestroyed<GlyphImageCache> cache;
        return cache;
    }

    Ref<NativeImage> nativeImage(CGImageRef glyphImage)
    {
        auto identifier = CGImageGetIdentifier(glyphImage);
        if (!isMainThread() || !identifier)
            return NativeImage::create(glyphImage).releaseNonNull();

        // Use CGImageCreateCopy (which wraps the same underlying data) to avoid keeping the CoreText CGImage alive, but register the
        // deallocation callback on the original.
        Locker locker { m_lock };
        return m_images.ensure(identifier, [&] {
            CGNotificationCenterAddCallback(CGImageNotificationCenter(), glyphImageWillDeallocate, nullptr, kCGImageWillDeallocate, glyphImage);
            return NativeImage::create(adoptCF(CGImageCreateCopy(glyphImage))).releaseNonNull();
        }).iterator->value;
    }

private:
    static void glyphImageWillDeallocate(CGNotificationCenterRef, void*, CFStringRef, const void* glyphImage, CFDictionaryRef)
    {
        RefPtr<NativeImage> image;
        {
            auto& cache = singleton();
            Locker locker { cache.m_lock };
            image = cache.m_images.take(CGImageGetIdentifier(static_cast<CGImageRef>(const_cast<void*>(glyphImage))));
        }
        // NativeImage observers expect to be notified on the thread that used the image.
        if (image)
            ensureOnMainThread([image = WTF::move(image)] { });
    }

    Lock m_lock;
    HashMap<unsigned, Ref<NativeImage>> m_images WTF_GUARDED_BY_LOCK(m_lock);
};

static CGContextDelegateRef beginLayer(CGContextDelegateRef delegate, CGRenderingStateRef rstate, CGGStateRef gstate, CGRect rect, CFDictionaryRef, CGContextDelegateRef)
{
    DrawGlyphsRecorder& recorder = *static_cast<DrawGlyphsRecorder*>(CGContextDelegateGetInfo(delegate));
    recorder.recordBeginLayer(rstate, gstate, rect);
    return delegate;
}

static CGContextDelegateRef endLayer(CGContextDelegateRef delegate, CGRenderingStateRef rstate, CGGStateRef gstate)
{
    DrawGlyphsRecorder& recorder = *static_cast<DrawGlyphsRecorder*>(CGContextDelegateGetInfo(delegate));
    recorder.recordEndLayer(rstate, gstate);
    return delegate;
}

static CGError drawGlyphs(CGContextDelegateRef delegate, CGRenderingStateRef rstate, CGGStateRef gstate, const CGAffineTransform* tm, const CGGlyph glyphs[], const CGPoint positions[], size_t count)
{
    if (CGGStateGetAlpha(gstate) > 0) {
        DrawGlyphsRecorder& recorder = *static_cast<DrawGlyphsRecorder*>(CGContextDelegateGetInfo(delegate));
        recorder.recordDrawGlyphs(rstate, gstate, tm, unsafeMakeSpan(glyphs, count), unsafeMakeSpan(positions, count));
    }
    return kCGErrorSuccess;
}

static CGError drawImage(CGContextDelegateRef delegate, CGRenderingStateRef rstate, CGGStateRef gstate, CGRect rect, CGImageRef image)
{
    DrawGlyphsRecorder& recorder = *static_cast<DrawGlyphsRecorder*>(CGContextDelegateGetInfo(delegate));
    recorder.recordDrawImage(rstate, gstate, rect, image);
    return kCGErrorSuccess;
}

static CGError drawPath(CGContextDelegateRef delegate, CGRenderingStateRef rstate, CGGStateRef gstate, CGPathDrawingMode drawingMode, CGPathRef path)
{
    DrawGlyphsRecorder& recorder = *static_cast<DrawGlyphsRecorder*>(CGContextDelegateGetInfo(delegate));
    recorder.recordDrawPath(rstate, gstate, drawingMode, path);
    return kCGErrorSuccess;
}

static CGColorSpaceRef getColorSpace(CGContextDelegateRef delegate, CGRenderingStateRef, CGGStateRef)
{
    DrawGlyphsRecorder& recorder = *static_cast<DrawGlyphsRecorder*>(CGContextDelegateGetInfo(delegate));
    return recorder.colorSpace();
}

UniqueRef<GraphicsContextCG> DrawGlyphsRecorder::createInternalContext()
{
    auto contextDelegate = adoptCF(CGContextDelegateCreate(this));
    CGContextDelegateSetCallback(contextDelegate.get(), deBeginLayer, reinterpret_cast<CGContextDelegateCallback>(&beginLayer));
    CGContextDelegateSetCallback(contextDelegate.get(), deEndLayer, reinterpret_cast<CGContextDelegateCallback>(&endLayer));
    CGContextDelegateSetCallback(contextDelegate.get(), deDrawGlyphs, reinterpret_cast<CGContextDelegateCallback>(&WebCore::drawGlyphs));
    CGContextDelegateSetCallback(contextDelegate.get(), deDrawImage, reinterpret_cast<CGContextDelegateCallback>(&drawImage));
    CGContextDelegateSetCallback(contextDelegate.get(), deDrawPath, reinterpret_cast<CGContextDelegateCallback>(&drawPath));
    CGContextDelegateSetCallback(contextDelegate.get(), deGetColorSpace, reinterpret_cast<CGContextDelegateCallback>(&getColorSpace));

    auto contextType = kCGContextTypeUnknown;
    auto context = adoptCF(CGContextCreateWithDelegate(contextDelegate.get(), contextType, nullptr, nullptr));
    return makeUniqueRef<GraphicsContextCG>(context.get());
}

DrawGlyphsRecorder::DrawGlyphsRecorder(GraphicsContext& owner, float scaleFactor, DeriveFontFromContext deriveFontFromContext)
    : m_owner(owner)
    , m_internalContext(createInternalContext())
    , m_deriveFontFromContext(deriveFontFromContext)
{
    m_internalContext->applyDeviceScaleFactor(scaleFactor);
}

void DrawGlyphsRecorder::populateInternalState(const GraphicsContextState& contextState)
{
    m_originalState.fillBrush = contextState.fillBrush();
    m_originalState.strokeBrush = contextState.strokeBrush();

    m_originalState.ctm = m_owner.getCTM();

    m_originalState.dropShadow = contextState.dropShadow();
    m_originalState.ignoreTransforms = contextState.shadowsIgnoreTransforms();
}

void DrawGlyphsRecorder::populateInternalContext(const GraphicsContextState& contextState)
{
    m_internalContext->setCTM(m_originalState.ctm);
    m_internalContext->setFillBrush(m_originalState.fillBrush);
    m_internalContext->setStrokeBrush(m_originalState.strokeBrush);
    m_internalContext->setShadowsIgnoreTransforms(m_originalState.ignoreTransforms);
    if (m_originalState.dropShadow)
        m_internalContext->setDropShadow(*m_originalState.dropShadow);
    else
        m_internalContext->clearDropShadow();

    m_internalContext->setTextDrawingMode(contextState.textDrawingMode());

    // Core Text passes the alpha as the opacity of the transparency layers it begins, for example for
    // color glyphs with a shadow.
    m_internalContext->setAlpha(contextState.alpha());
}

void DrawGlyphsRecorder::recordInitialColors()
{
    RetainPtr cgContext = m_internalContext->platformContext();
    m_initialFillColor = CGContextGetFillColorAsColor(cgContext.get());
    m_initialStrokeColor = CGContextGetStrokeColorAsColor(cgContext.get());
}

void DrawGlyphsRecorder::prepareInternalContext(const Font& font, FontSmoothingMode smoothingMode)
{
    ASSERT(CGAffineTransformIsIdentity(CTFontGetMatrix(font.platformData().ctFont())));

    m_originalFont = font;
    m_smoothingMode = smoothingMode;

    m_originalTextMatrix = computeTextMatrix(font);

    auto& contextState = m_owner.state();
    populateInternalState(contextState);
    populateInternalContext(contextState);
    recordInitialColors();
}

void DrawGlyphsRecorder::concludeInternalContext()
{
    updateCTM(m_originalState.ctm);
    updateFillBrush(m_originalState.fillBrush);
    updateStrokeBrush(m_originalState.strokeBrush);
    // Note: due to bugs in GraphicsContext interface and GraphicsContextCG, we have to set this first.
    m_owner.setShadowsIgnoreTransforms(m_originalState.ignoreTransforms);
    if (m_originalState.dropShadow)
        m_owner.setDropShadow(*m_originalState.dropShadow);
    else
        m_owner.clearDropShadow();
}

void DrawGlyphsRecorder::updateFillColor(CGColorRef fillColor)
{
    if (CGColorGetPattern(fillColor)) {
        ASSERT(m_originalState.fillBrush.pattern());
        return;
    }
    if (fillColor == m_initialFillColor)
        m_owner.setFillBrush(m_originalState.fillBrush);
    else
        m_owner.setFillBrush(Color::createAndPreserveColorSpace(fillColor));
}

void DrawGlyphsRecorder::updateFillBrush(const SourceBrush& newBrush)
{
    m_owner.setFillBrush(newBrush);
}

void DrawGlyphsRecorder::updateStrokeColor(CGColorRef strokeColor)
{
    if (CGColorGetPattern(strokeColor)) {
        ASSERT(m_originalState.strokeBrush.pattern());
        return;
    }
    if (strokeColor == m_initialStrokeColor)
        m_owner.setStrokeBrush(m_originalState.strokeBrush);
    else
        m_owner.setStrokeBrush(Color::createAndPreserveColorSpace(strokeColor));
}

void DrawGlyphsRecorder::updateStrokeBrush(const SourceBrush& newBrush)
{
    m_owner.setStrokeBrush(newBrush);
}

void DrawGlyphsRecorder::updateCTM(const AffineTransform& ctm)
{
    if (m_owner.getCTM() == ctm)
        return;
    // Instead of recording a SetCTM command, we compute the transform needed
    // to change the current CTM to `ctm`. This allows the recorded comamnds
    // to be re-used by elements drawing the same text in different locations.
    if (auto inverseOfCurrentCTM = m_owner.getCTM().inverse())
        m_owner.concatCTM(*inverseOfCurrentCTM * ctm);
}
void DrawGlyphsRecorder::updateShadow(CGStyleRef style)
{
    if (CGStyleGetType(style) != kCGStyleShadow) {
        // FIXME: Support more kinds of CGStyles.
        m_owner.clearDropShadow();
        return;
    }

    const auto& shadowStyle = *static_cast<const CGShadowStyle*>(CGStyleGetData(style));
    auto rad = deg2rad(shadowStyle.azimuth - 180);
    auto shadowOffset = FloatSize(std::cos(rad), std::sin(rad)) * shadowStyle.height;
    auto shadowRadius = static_cast<float>(shadowStyle.radius);
    RetainPtr shadowColor = CGStyleGetColor(style);
    // Note: due to bugs in GraphicsContext interface and GraphicsContextCG, we have to set this first.
    m_owner.setShadowsIgnoreTransforms(true);
    m_owner.setDropShadow({ shadowOffset, shadowRadius, Color::createAndPreserveColorSpace(shadowColor.get()) });
}

void DrawGlyphsRecorder::recordBeginLayer(CGRenderingStateRef, CGGStateRef gstate, CGRect)
{
    updateCTM(*CGGStateGetCTM(gstate));
    auto alpha = CGGStateGetAlpha(gstate);
    m_owner.beginTransparencyLayer(alpha);
}

void DrawGlyphsRecorder::recordEndLayer(CGRenderingStateRef, CGGStateRef gstate)
{
    updateCTM(*CGGStateGetCTM(gstate));
    m_owner.endTransparencyLayer();
}

struct AdvancesAndInitialPosition {
    Vector<CGSize> advances;
    CGPoint initialPosition;
};

static AdvancesAndInitialPosition computeHorizontalAdvancesFromPositions(std::span<const CGPoint> positions, const CGAffineTransform& textMatrix)
{
    // This function needs to be the inverse of fillVectorWithHorizontalGlyphPositions().

    AdvancesAndInitialPosition result;
    result.advances.reserveInitialCapacity(positions.size());
    result.initialPosition = CGPointApplyAffineTransform(positions[0], textMatrix);
    for (size_t i = 0; i < positions.size() - 1; ++i) {
        auto nextPosition = positions[i + 1];
        auto currentPosition = positions[i];
        auto advance = CGSizeMake(nextPosition.x - currentPosition.x, nextPosition.y - currentPosition.y);
        result.advances.append(CGSizeApplyAffineTransform(advance, textMatrix));
    }
    result.advances.constructAndAppend(CGSizeZero);
    return result;
}

static AdvancesAndInitialPosition computeVerticalAdvancesFromPositions(std::span<const CGSize> translations, std::span<const CGPoint> positions, float ascentDelta, AffineTransform textMatrix)
{
    // This function needs to be the inverse of fillVectorWithVerticalGlyphPositions().

    auto constantSyntheticTextMatrixOmittingOblique = computeBaseVerticalTextMatrix(computeBaseOverallTextMatrix(std::nullopt)); // See fillVectorWithVerticalGlyphPositions(), which describes what this is.

    auto transformPoint = [&](CGPoint position, CGSize translation) -> CGPoint {
        auto positionInUserCoordinates = CGPointApplyAffineTransform(position, textMatrix);
        auto translationInUserCoordinates = CGSizeApplyAffineTransform(translation, constantSyntheticTextMatrixOmittingOblique);
        return CGPointMake(positionInUserCoordinates.x - translationInUserCoordinates.width, positionInUserCoordinates.y - translationInUserCoordinates.height);
    };

    AdvancesAndInitialPosition result;
    result.advances.reserveInitialCapacity(positions.size());
    result.initialPosition = transformPoint(positions[0], translations[0]);
    CGPoint previousPosition = result.initialPosition;
    result.initialPosition.y -= ascentDelta;

    for (size_t i = 1; i < positions.size(); ++i) {
        auto currentPosition = transformPoint(positions[i], translations[i]);
        result.advances.constructAndAppend(CGSizeMake(currentPosition.x - previousPosition.x, currentPosition.y - previousPosition.y));
        previousPosition = currentPosition;
    }
    result.advances.append(CGSizeZero);
    return result;
}

void DrawGlyphsRecorder::recordDrawGlyphs(CGRenderingStateRef, CGGStateRef gstate, const CGAffineTransform*, std::span<const CGGlyph> glyphs, std::span<const CGPoint> positions)
{
    ASSERT_IMPLIES(m_deriveFontFromContext == DeriveFontFromContext::No, m_originalFont.get());

    if (glyphs.empty())
        return;

    RetainPtr usedFont = CGGStateGetFont(gstate);
    if (m_deriveFontFromContext == DeriveFontFromContext::No && usedFont != adoptCF(CTFontCopyGraphicsFont(protect(m_originalFont->platformData().ctFont()).get(), nullptr)).get())
        return;

    updateCTM(*CGGStateGetCTM(gstate));

    // We want the replayer's CTM and text matrix to match the current CTM and text matrix.
    // The current text matrix is a concatenation of whatever WebKit sets it to and whatever
    // Core Text appends to it. So, we have
    // CTM * m_originalTextMatrix * Core Text's text matrix.
    // However, CGContextGetTextMatrix() just tells us what the whole text matrix is, so
    // m_originalTextMatrix * Core Text's text matrix = currentTextMatrix.
    // The only way we can emulate Core Text's text matrix is by modifying the CTM here.
    // So, if we do that, the GPU process will have
    // CTM * X * m_originalTextMatrix
    // If you set these two equal to each other, and solve for X, you get
    // CTM * currentTextMatrix = CTM * X * m_originalTextMatrix
    // currentTextMatrix * inverse(m_originalTextMatrix) = X
    // This is called in the middle of a draw, so the pending state must not be applied here.
    AffineTransform currentTextMatrix = CGContextGetTextMatrix(m_internalContext->contextForState().get());
    AffineTransform ctmFixup;
    if (auto invertedOriginalTextMatrix = m_originalTextMatrix.inverse())
        ctmFixup = currentTextMatrix * invertedOriginalTextMatrix.value();
    AffineTransform inverseCTMFixup;
    if (auto inverse = ctmFixup.inverse())
        inverseCTMFixup = inverse.value();
    else
        ctmFixup = AffineTransform();
    m_owner.concatCTM(ctmFixup);

    updateFillColor(RetainPtr { CGGStateGetFillColor(gstate) }.get());
    updateStrokeColor(RetainPtr { CGGStateGetStrokeColor(gstate) }.get());
    updateShadow(CGGStateGetStyle(gstate));

    auto fontSize = CGGStateGetFontSize(gstate);
    // FontBase::drawGlyphs() has already drawn the synthetic bold as a separate, offset set of glyphs.
    // Replaying these glyphs with a synthetic bold font would draw the synthetic bold again.
    Ref font = m_deriveFontFromContext == DeriveFontFromContext::No ? Ref { *m_originalFont }->nonSyntheticBoldFont() : Font::create(FontPlatformData(adoptCF(CTFontCreateWithGraphicsFont(usedFont.get(), fontSize, nullptr, nullptr)), fontSize));

    // The above does the work of ensuring the right CTM (which is the combination of CG's CTM and
    // CG's text matrix) is set for the replayer, but in order to provide the right values to
    // `FontBase::drawGlyphs` we need to recalculate the original advances from the resulting
    // positions by inverting the operations applied to the original advances.
    auto textMatrix = m_originalTextMatrix;

    AdvancesAndInitialPosition advances;
    if (font->platformData().orientation() == FontOrientation::Vertical) {
        Vector<CGSize, 256> translations(glyphs.size());
        CTFontGetVerticalTranslationsForGlyphs(protect(font->platformData().ctFont()).get(), glyphs.data(), translations.mutableSpan().data(), glyphs.size());
        auto ascentDelta = font->fontMetrics().ascent(FontBaseline::Ideographic) - font->fontMetrics().ascent();
        advances = computeVerticalAdvancesFromPositions(translations.span(), positions, ascentDelta, textMatrix);
    } else
        advances = computeHorizontalAdvancesFromPositions(positions, textMatrix);

    m_owner.drawGlyphsImmediate(font, glyphs, advances.advances.span(), advances.initialPosition, m_smoothingMode);

    m_owner.concatCTM(inverseCTMFixup);
}

void DrawGlyphsRecorder::recordDrawImage(CGRenderingStateRef, CGGStateRef gstate, CGRect rect, CGImageRef cgImage)
{
    updateCTM(*CGGStateGetCTM(gstate));
    updateShadow(CGGStateGetStyle(gstate));

    // Core Graphics assumes a "y up" coordinate system, but in WebKit, we use a "y-down" coordinate system.
    // This means that WebKit's drawing routines (GraphicsContext::drawImage()) intentionally draw images upside-down from Core Graphics's point of view.
    // (There's a y-flip inside the implementation of GraphicsContext::drawImage().)
    // The rect has the right bounds, but we need to transform from CG's coordinate system to WebKit's by performing our own y-flip so images are drawn the right-side-up.
    // We do this at the boundary between the two APIs, which is right here.
    m_owner.translate(0, rect.size.height + 2 * rect.origin.y);
    m_owner.scale(FloatSize(1, -1));

    Ref image = GlyphImageCache::singleton().nativeImage(cgImage);
    m_owner.drawNativeImage(image, FloatRect(rect), FloatRect { { }, image->size() }, RasterDrawingOptions { ImageOrientation::Orientation::OriginTopLeft });

    // Undo the above y-flip to restore the context.
    m_owner.scale(FloatSize(1, -1));
    m_owner.translate(0, -(rect.size.height + 2 * rect.origin.y));
}

void DrawGlyphsRecorder::recordDrawPath(CGRenderingStateRef, CGGStateRef gstate, CGPathDrawingMode drawingMode, CGPathRef coreGraphicsPath)
{
    auto* ctm = CGGStateGetCTM(gstate);
    if (!ctm)
        return;
    updateCTM(*ctm);
    // The path we get has already CTM applied to it but we should serialize the non-transformed version to correctly apply line width.
    CGAffineTransform invertTransform = CGAffineTransformInvert(*ctm);
    auto localPath = adoptCF(CGPathCreateMutableCopyByTransformingPath(coreGraphicsPath, &invertTransform));
    Path path { PathCG::create(WTF::move(localPath)) };

    updateShadow(CGGStateGetStyle(gstate));

    switch (drawingMode) {
    case CGPathDrawingMode::kCGPathEOFill:
        updateFillColor(RetainPtr { CGGStateGetFillColor(gstate) }.get());
        m_owner.setFillRule(WindRule::EvenOdd);
        m_owner.fillPath(path);
        break;
    case CGPathDrawingMode::kCGPathFill:
        updateFillColor(RetainPtr { CGGStateGetFillColor(gstate) }.get());
        m_owner.setFillRule(WindRule::NonZero);
        m_owner.fillPath(path);
        break;
    case CGPathDrawingMode::kCGPathStroke:
        updateStrokeColor(RetainPtr { CGGStateGetStrokeColor(gstate) }.get());
        m_owner.strokePath(path);
        break;
    case CGPathDrawingMode::kCGPathFillStroke:
        updateStrokeColor(RetainPtr { CGGStateGetStrokeColor(gstate) }.get());
        updateFillColor(RetainPtr { CGGStateGetFillColor(gstate) }.get());
        m_owner.setFillRule(WindRule::NonZero);
        m_owner.drawPath(path);
        break;
    case CGPathDrawingMode::kCGPathEOFillStroke:
        updateStrokeColor(RetainPtr { CGGStateGetStrokeColor(gstate) }.get());
        m_owner.setFillRule(WindRule::EvenOdd);
        m_owner.drawPath(path);
        break;
    }
}

CGColorSpaceRef DrawGlyphsRecorder::colorSpace() const
{
    return m_owner.colorSpace().platformColorSpace();
}

static ColorSpace colorSpaceForGlyphImageBuffer(const ColorSpace& ownerColorSpace)
{
    // The glyph image buffer has 8-bit components, and CoreGraphics cannot create an 8-bit bitmap context
    // in an extended-range color space, so use the corresponding standard-range color space.
    if (!ownerColorSpace.usesExtendedRange())
        return ownerColorSpace;

#if ENABLE(DESTINATION_COLOR_SPACE_DISPLAY_P3)
    if (ownerColorSpace == ColorSpace::ExtendedDisplayP3())
        return ColorSpace::DisplayP3();
#endif

    return ColorSpace::SRGB();
}

void DrawGlyphsRecorder::drawImageBufferRun(const Font& font, std::span<const GlyphBufferGlyph> glyphs, std::span<const GlyphBufferAdvance> advances, const FloatPoint& startPoint, FontSmoothingMode smoothingMode)
{
    FloatPoint penPosition = startPoint;

#if USE(CORE_TEXT)
    auto glyphBounds = font.boundsForGlyphs(glyphs);
#endif
    auto colorSpace = colorSpaceForGlyphImageBuffer(m_owner.colorSpace());

    for (size_t i = 0; i < glyphs.size(); ++i) {
#if USE(CORE_TEXT)
        const auto& bounds = glyphBounds[i];
#else
        auto bounds = font.boundsForGlyph(glyphs[i]);
#endif

        if (auto imageBuffer = m_owner.createAlignedImageBuffer(bounds, colorSpace, RenderingMethod::Local)) {
            // CPAL 0xFFFF reads the context fill color. macOS Sequoia paints every COLRv1
            // glyph in that color, including static palette paints, and the buffer's default
            // fill is black. A single opaque palette color is installed as the fill instead.
            if (font.hasCOLRv1Table()) {
                if (font.imageBufferGlyphNeedsContextFillColor(glyphs[i]))
                    imageBuffer->context().setFillColor(m_owner.fillColor());
                else if (auto fallbackColor = font.colrStaticFallbackFillColor(glyphs[i]))
                    imageBuffer->context().setFillColor(*fallbackColor);
                else
                    imageBuffer->context().leaveFillBrushUnapplied();
            }
            imageBuffer->context().drawGlyphs(font, glyphs.subspan(i, 1), advances.subspan(i, 1), FloatPoint(), smoothingMode);

            FloatRect destinationRect = enclosingIntRect(bounds);
            destinationRect.moveBy(penPosition);
            m_owner.drawImageBuffer(*imageBuffer, destinationRect);
        }

        penPosition.move(size(advances[i]));
    }
}

void DrawGlyphsRecorder::drawRecordedRun(const Font& font, std::span<const GlyphBufferGlyph> glyphs, std::span<const GlyphBufferAdvance> advances, const FloatPoint& startPoint, FontSmoothingMode smoothingMode)
{
    prepareInternalContext(font, smoothingMode);
    m_internalContext->drawGlyphs(font, glyphs, advances, startPoint, smoothingMode);
    concludeInternalContext();
}

void DrawGlyphsRecorder::drawBySplittingIntoImageBufferAndRecordedRuns(const Font& font, std::span<const GlyphBufferGlyph> glyphs, std::span<const GlyphBufferAdvance> advances, const FloatPoint& startPoint, FontSmoothingMode smoothingMode)
{
    auto imageBufferGlyphs = font.findGlyphsRequiringImageBuffer(glyphs);
    if (!imageBufferGlyphs) {
        drawRecordedRun(font, glyphs, advances, startPoint, smoothingMode);
        return;
    }

    RELEASE_ASSERT(imageBufferGlyphs->size() >= glyphs.size());

    // We can't just partition the glyphs into ImageBuffer glyphs and recorded glyphs because glyphs are allowed to draw outside of their layout boxes.
    // This means that glyphs can overlap, which means we have to get the z-order correct. We can't have an earlier run be drawn on top of a later run.
    FloatPoint runOrigin = startPoint;
    FloatPoint penPosition = startPoint;
    size_t glyphCountInRun = 0;
    bool isImageBufferRun = false;
    size_t i;
    auto draw = [&] {
        if (!glyphCountInRun)
            return;
        if (isImageBufferRun)
            drawImageBufferRun(font, glyphs.subspan(i - glyphCountInRun, glyphCountInRun), advances.subspan(i - glyphCountInRun, glyphCountInRun), runOrigin, smoothingMode);
        else
            drawRecordedRun(font, glyphs.subspan(i - glyphCountInRun, glyphCountInRun), advances.subspan(i - glyphCountInRun, glyphCountInRun), runOrigin, smoothingMode);
    };
    for (i = 0; i < glyphs.size(); ++i) {
        bool requiresImageBuffer = imageBufferGlyphs->quickGet(i);
        if (requiresImageBuffer != isImageBufferRun) {
            draw();
            isImageBufferRun = requiresImageBuffer;
            glyphCountInRun = 0;
            runOrigin = penPosition;
        }
        ++glyphCountInRun;
        penPosition.move(size(advances[i]));
    }
    draw();
}

void DrawGlyphsRecorder::drawGlyphs(const Font& font, std::span<const GlyphBufferGlyph> glyphs, std::span<const GlyphBufferAdvance> advances, const FloatPoint& startPoint, FontSmoothingMode smoothingMode)
{
    drawBySplittingIntoImageBufferAndRecordedRuns(font, glyphs, advances, startPoint, smoothingMode);
}

void DrawGlyphsRecorder::drawNativeText(CTFontRef font, CGFloat fontSize, CTLineRef line, CGRect lineRect)
{
    GraphicsContextStateSaver ownerSaver(m_owner);
    GraphicsContextStateSaver internalContextSaver(m_internalContext.get());

    m_owner.translate(lineRect.origin.x, lineRect.origin.y + lineRect.size.height);
    m_owner.scale(FloatSize(1, -1));

    prepareInternalContext(Font::create(FontPlatformData(font, fontSize)), FontSmoothingMode::SubpixelAntialiased);
    RetainPtr context = m_internalContext->platformContext();
    CGContextSetTextMatrix(context.get(), CGAffineTransformIdentity);
    CGContextSetTextPosition(context.get(), 0, 0);
    CTLineDraw(line, context.get());
    concludeInternalContext();
}

} // namespace WebCore
