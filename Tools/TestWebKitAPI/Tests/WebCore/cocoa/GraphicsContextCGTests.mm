/*
 * Copyright (C) 2021 Apple Inc. All rights reserved.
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

#import "config.h"

#if USE(CG)

#import "Helpers/Test.h"
#import <CoreText/CoreText.h>
#import <Metal/Metal.h>
#import <QuartzCore/QuartzCore.h>
#import <WebCore/ColorSpace.h>
#import <WebCore/DisplayList.h>
#import <WebCore/DisplayListRecorderImpl.h>
#import <WebCore/FloatRoundedRect.h>
#import <WebCore/FontCascade.h>
#import <WebCore/FontPlatformData.h>
#import <WebCore/GraphicsContextCG.h>
#import <WebCore/IOSurface.h>
#import <WebCore/NativeImage.h>
#import <WebCore/Path.h>
#import <WebCore/TextRun.h>
#import <pal/spi/cocoa/QuartzCoreSPI.h>

@interface TestDrawingLayer : CALayer
@property (nonatomic) bool didDraw;
@property (nonatomic) WebCore::RenderingMode lastRenderingMode;
@end

@implementation TestDrawingLayer

- (void)drawInContext:(CGContextRef)cgContext
{
    WebCore::GraphicsContextCG context { cgContext, WebCore::GraphicsContextCG::CGContextFromCALayer };
    self.didDraw = true;
    self.lastRenderingMode = context.renderingMode();
}

@end

namespace TestWebKitAPI {
using namespace WebCore;

constexpr CGFloat contextWidth = 1;
constexpr CGFloat contextHeight = 1;

RetainPtr<CGImageRef> greenImage()
{
    auto colorSpace = ColorSpace::SRGB();
    RetainPtr cgContext = adoptCF(CGBitmapContextCreate(nullptr, contextWidth, contextHeight, 8, 4 * contextWidth, colorSpace.platformColorSpace(), kCGImageAlphaPremultipliedLast));
    GraphicsContextCG ctx(cgContext.get());
    ctx.fillRect(FloatRect(0, 0, contextWidth, contextHeight), Color::green);
    return adoptCF(CGBitmapContextCreateImage(cgContext.get()));
}

static float glyphPeak(const Color& color, bool extended, std::optional<float> replayHeadroom = std::nullopt)
{
    constexpr size_t width = 128;
    constexpr size_t height = 128;
    Vector<float> pixels(FillWith { }, width * height * 4, 0);
    RetainPtr colorSpace = adoptCF(CGColorSpaceCreateWithName(extended ? kCGColorSpaceExtendedLinearSRGB : kCGColorSpaceLinearSRGB));
    RetainPtr bitmap = adoptCF(CGBitmapContextCreate(pixels.mutableSpan().data(), width, height, 32, width * 4 * sizeof(float), colorSpace.get(), kCGBitmapFloatComponents | kCGBitmapByteOrder32Little | kCGImageAlphaPremultipliedLast));
    EXPECT_TRUE(bitmap);
    if (!bitmap)
        return 0;

    RetainPtr nativeFont = adoptCF(CTFontCreateWithName(CFSTR("Helvetica-Bold"), 100, nullptr));
    FontCascade font { FontPlatformData { WTF::move(nativeFont), 100 } };
    GraphicsContextCG context { bitmap.get() };
    context.setFillColor(color);
    context.translate(0, height);
    context.scale({ 1, -1 });
    TextRun run { String { "H"_s } };
    if (replayHeadroom) {
        auto initialState = context.state();
        initialState.didApplyChanges();
        auto recorder = DisplayList::RecorderImpl::create(initialState, { }, context.getCTM(), context.colorSpace(), DisplayList::Recorder::DrawGlyphsMode::Deconstruct);
        font.drawText(recorder.get(), run, { 0, 0 });
        auto list = recorder->takeDisplayList();
        context.setFillColor(Color { ExtendedRec2100Linear<float> { *replayHeadroom, *replayHeadroom, *replayHeadroom, 1 } });
        context.translate(10, 110);
        context.drawDisplayList(list.get());
    } else
        font.drawText(context, run, { 10, 110 });

    float peak = 0;
    for (size_t i = 0; i < pixels.size(); i += 4) {
        if (pixels[i + 3] > 0.99f)
            peak = std::max(peak, pixels[i]);
    }
    return peak;
}

TEST(GraphicsContextTests, Rec2100GlyphPixels)
{
    for (float value : { 1.f, 2.f, 4.f }) {
        Color color { ExtendedRec2100Linear<float> { value, value, value, 1 } };
        EXPECT_NEAR(value, glyphPeak(color, true), 0.01);
        EXPECT_NEAR(1, glyphPeak(color, false), 0.01);
    }
    EXPECT_NEAR(1, glyphPeak(Color { ExtendedSRGBA<float> { 2, 2, 2, 1 } }, true), 0.01);
}

TEST(GraphicsContextTests, Rec2100CachedGlyphUsesReplayColor)
{
    Color color { ExtendedRec2100Linear<float> { 4, 4, 4, 1 } };
    for (float value : { 4.f, 1.f, 2.f })
        EXPECT_NEAR(value, glyphPeak(color, true, value), 0.01);
}

TEST(GraphicsContextTests, DrawNativeImageDoesNotLeakCompositeOperator)
{
    auto colorSpace = ColorSpace::SRGB();
    RetainPtr cgContext = adoptCF(CGBitmapContextCreate(nullptr, contextWidth, contextHeight, 8, 4 * contextWidth, colorSpace.platformColorSpace(), kCGImageAlphaPremultipliedLast));
    GraphicsContextCG ctx(cgContext.get());

    EXPECT_EQ(ctx.compositeOperation(), CompositeOperator::SourceOver);
    EXPECT_EQ(ctx.blendMode(), BlendMode::Normal);

    auto greenPixelCG = greenImage();
    auto greenPixelNative = NativeImage::create(greenPixelCG.get());
    FloatRect rect(0, 0, contextWidth, contextHeight);
    FloatRect sourceRect(0, 0, contextWidth / 2, contextHeight / 2);
    ctx.drawNativeImage(*greenPixelNative, rect, sourceRect, { WebCore::CompositeOperator::Copy });

    CGContextSetRGBFillColor(cgContext.get(), 0, 0, 0, 0);
    CGContextFillRect(cgContext.get(), rect);

    // The context should have one green pixel.
    CGContextFlush(cgContext.get());
    uint8_t* primaryData = static_cast<uint8_t*>(CGBitmapContextGetData(cgContext.get()));
    EXPECT_EQ(primaryData[0], 0);
    EXPECT_EQ(primaryData[1], 255);
    EXPECT_EQ(primaryData[2], 0);

    EXPECT_EQ(ctx.compositeOperation(), CompositeOperator::SourceOver);
    EXPECT_EQ(ctx.blendMode(), BlendMode::Normal);
}

TEST(GraphicsContextTests, FillRoundedRectPreservesActiveBlendMode)
{
    auto colorSpace = ColorSpace::SRGB();
    RetainPtr cgContext = adoptCF(CGBitmapContextCreate(nullptr, contextWidth, contextHeight, 8, 4 * contextWidth, colorSpace.platformColorSpace(), kCGImageAlphaPremultipliedLast));
    GraphicsContextCG ctx(cgContext.get());

    // A non-Normal blend mode that was set on the context before the fill
    // should still be active afterwards: fillRoundedRect only changes the
    // blend mode temporarily and must restore the previous state in full.
    ctx.setCompositeOperation(CompositeOperator::SourceOver, BlendMode::Multiply);
    EXPECT_EQ(ctx.compositeOperation(), CompositeOperator::SourceOver);
    EXPECT_EQ(ctx.blendMode(), BlendMode::Multiply);

    FloatRoundedRect roundedRect({ 0, 0, contextWidth, contextHeight }, CornerRadii { 1 });
    ctx.fillRoundedRect(roundedRect, Color::green, BlendMode::Screen);

    EXPECT_EQ(ctx.compositeOperation(), CompositeOperator::SourceOver);
    EXPECT_EQ(ctx.blendMode(), BlendMode::Multiply);
}

TEST(GraphicsContextTests, FillRectWithBlendModePreservesActiveBlendMode)
{
    auto colorSpace = ColorSpace::SRGB();
    RetainPtr cgContext = adoptCF(CGBitmapContextCreate(nullptr, contextWidth, contextHeight, 8, 4 * contextWidth, colorSpace.platformColorSpace(), kCGImageAlphaPremultipliedLast));
    GraphicsContextCG ctx(cgContext.get());

    // Same expectation for the fillRect(rect, color, op, blendMode) overload.
    ctx.setCompositeOperation(CompositeOperator::SourceOver, BlendMode::Multiply);
    EXPECT_EQ(ctx.compositeOperation(), CompositeOperator::SourceOver);
    EXPECT_EQ(ctx.blendMode(), BlendMode::Multiply);

    ctx.fillRect(FloatRect(0, 0, contextWidth, contextHeight), Color::green, CompositeOperator::Copy, BlendMode::Screen);

    EXPECT_EQ(ctx.compositeOperation(), CompositeOperator::SourceOver);
    EXPECT_EQ(ctx.blendMode(), BlendMode::Multiply);
}

TEST(GraphicsContextTests, StrokeRectPreservesStrokeThickness)
{
    auto colorSpace = ColorSpace::SRGB();
    RetainPtr cgContext = adoptCF(CGBitmapContextCreate(nullptr, contextWidth, contextHeight, 8, 4 * contextWidth, colorSpace.platformColorSpace(), kCGImageAlphaPremultipliedLast));
    GraphicsContextCG ctx(cgContext.get());

    // strokeRect() strokes with the width it is passed rather than the context's, which it used to do
    // by calling setStrokeThickness() inside a CGContextStateSaver. That restored the CGContext's line
    // width but left the new value in the context's own state, so the two disagreed from then on and
    // every later stroke used the wrong width.
    ctx.setStrokeThickness(3);
    EXPECT_EQ(3, ctx.strokeThickness());

    ctx.strokeRect(FloatRect(0, 0, contextWidth, contextHeight), 7);

    EXPECT_EQ(3, ctx.strokeThickness());
}

TEST(GraphicsContextTests, StrokeRectDoesNotDesynchroniseLineWidth)
{
    auto colorSpace = ColorSpace::SRGB();
    constexpr int width = 16;
    constexpr int height = 16;
    RetainPtr cgContext = adoptCF(CGBitmapContextCreate(nullptr, width, height, 8, 4 * width, colorSpace.platformColorSpace(), kCGImageAlphaPremultipliedLast));
    GraphicsContextCG ctx(cgContext.get());

    // The same desynchronisation as above, observed through what actually gets drawn. strokeRect()
    // used to leave its line width in the context's state while the CGContext kept the old one, and
    // the damage only shows up later: asking for the width the state wrongly believes it already has
    // is then a no-op, so the CGContext never gets it and the stroke comes out at the old width.
    ctx.setStrokeColor(Color::green);
    ctx.setStrokeThickness(2);
    ctx.strokeRect(FloatRect(2, 2, 12, 12), 10);

    // Discard whatever the stroked rect drew; only the line below should be visible.
    ctx.clearRect(FloatRect(0, 0, width, height));

    ctx.setStrokeThickness(10);
    Path linePath;
    linePath.moveTo({ 0, height / 2 });
    linePath.addLineTo({ width, height / 2 });
    ctx.strokePath(linePath);
    CGContextFlush(cgContext.get());

    auto* data = static_cast<uint8_t*>(CGBitmapContextGetData(cgContext.get()));
    auto isGreenAtRow = [&](int row) {
        auto* pixel = data + row * CGBitmapContextGetBytesPerRow(cgContext.get()) + (width / 2) * 4;
        return pixel[1] > 128;
    };
    // A 10 unit wide horizontal line down the middle covers rows 3 to 12 but not row 1. If the line
    // width had stayed at 2 it would only cover rows 7 and 8.
    EXPECT_TRUE(isGreenAtRow(4));
    EXPECT_TRUE(isGreenAtRow(8));
    EXPECT_FALSE(isGreenAtRow(1));
}

TEST(GraphicsContextTests, CGBitmapRenderingModeIsUnaccelerated)
{
    auto srgb = ColorSpace::SRGB();
    RetainPtr cgContext = adoptCF(CGBitmapContextCreate(nullptr, 3, 3, 8, 4 * 3, srgb.platformColorSpace(), kCGImageAlphaPremultipliedLast));
    ASSERT_NE(cgContext.get(), nullptr);
    GraphicsContextCG context(cgContext.get());
    EXPECT_EQ(context.renderingMode(), RenderingMode::Unaccelerated);
}

TEST(GraphicsContextTests, IOSurfaceRenderingModeIsAccelerated)
{
    auto srgb = ColorSpace::SRGB();
    IntSize size { 3, 3 };
    auto surface = WebCore::IOSurface::create(nullptr, size, srgb);
    ASSERT_NE(surface, nullptr);
    auto bitsPerPixel = 32;
    auto bitsPerComponent = 8;
    auto bitmapInfo = static_cast<CGBitmapInfo>(kCGImageAlphaPremultipliedFirst) | static_cast<CGBitmapInfo>(kCGBitmapByteOrder32Host);
    RetainPtr cgContext = adoptCF(CGIOSurfaceContextCreate(surface->surface(), size.width(), size.height(), bitsPerComponent, bitsPerPixel, srgb.platformColorSpace(), bitmapInfo));
    GraphicsContextCG context(cgContext.get());
    EXPECT_EQ(context.renderingMode(), RenderingMode::Accelerated);
}

TEST(GraphicsContextTests, SmallLayerRenderingModeIsUnaccelerated)
{
    RetainPtr device = adoptNS(MTLCreateSystemDefaultDevice());
    if (!device)
        return;
#if !PLATFORM(IOS_FAMILY)
    uint32_t displayMask = CGDisplayIDToOpenGLDisplayMask(CGMainDisplayID());
    auto registryID = [device registryID];
    if (!registryID || !displayMask)
        return; // Skip if no GPU.
#endif
    [CATransaction begin];
    CAContext* context = [CAContext localContext];
#if !PLATFORM(IOS_FAMILY)
    context.displayMask = displayMask;
    context.GPURegistryID = registryID;
#endif
    TestDrawingLayer* drawingLayer = [TestDrawingLayer layer];
    drawingLayer.drawsAsynchronously = TRUE;
    context.layer = drawingLayer;
    [CATransaction commit];
    for (int i = 0; i < 10; ++i) {
        [CATransaction begin];
        drawingLayer.frame = CGRectMake(0, 0, 10 + i, 10 + i);
        [drawingLayer setNeedsDisplay];
        [drawingLayer displayIfNeeded];
        EXPECT_TRUE(drawingLayer.didDraw);
        EXPECT_EQ(drawingLayer.lastRenderingMode, WebCore::RenderingMode::Unaccelerated);
        [CATransaction commit];
        drawingLayer.didDraw = false;
    }
}

TEST(GraphicsContextTests, LargeLayerRenderingModeIsExpected)
{
    WebCore::RenderingMode expected = WebCore::RenderingMode::Accelerated;
#if PLATFORM(IOS_FAMILY_SIMULATOR)
    expected = WebCore::RenderingMode::Unaccelerated;
#endif
    RetainPtr device = adoptNS(MTLCreateSystemDefaultDevice());
    if (!device)
        return;
#if !PLATFORM(IOS_FAMILY)
    uint32_t displayMask = CGDisplayIDToOpenGLDisplayMask(CGMainDisplayID());
    auto registryID = [device registryID];
    if (!registryID || !displayMask)
        return; // Skip if no GPU.
#endif
    [CATransaction begin];
    CAContext* context = [CAContext localContext];
#if !PLATFORM(IOS_FAMILY)
    context.displayMask = displayMask;
    context.GPURegistryID = registryID;
#endif
    TestDrawingLayer* drawingLayer = [TestDrawingLayer layer];
    drawingLayer.drawsAsynchronously = TRUE;
    context.layer = drawingLayer;
    [CATransaction commit];
    for (int i = 0; i < 10; ++i) {
        [CATransaction begin];
        drawingLayer.frame = CGRectMake(0, 0, 260 + i, 260 + i);
        [drawingLayer setNeedsDisplay];
        [drawingLayer displayIfNeeded];
        EXPECT_TRUE(drawingLayer.didDraw);
        EXPECT_EQ(drawingLayer.lastRenderingMode, expected);
        [CATransaction commit];
        drawingLayer.didDraw = false;
    }
}

TEST(GraphicsContextTests, DrawsReportHasDrawn)
{
    auto srgb = ColorSpace::SRGB();
    IntSize size { 3, 3 };
    auto surface = WebCore::IOSurface::create(nullptr, size, srgb);
    ASSERT_NE(surface, nullptr);
    auto bitsPerPixel = 32;
    auto bitsPerComponent = 8;
    auto bitmapInfo = static_cast<CGBitmapInfo>(kCGImageAlphaPremultipliedFirst) | static_cast<CGBitmapInfo>(kCGBitmapByteOrder32Host);
    RetainPtr cgContext = adoptCF(CGIOSurfaceContextCreate(surface->surface(), size.width(), size.height(), bitsPerComponent, bitsPerPixel, srgb.platformColorSpace(), bitmapInfo));
    GraphicsContextCG context(cgContext.get());

    // Context starts saying has drawn, conservative estimate.
    EXPECT_TRUE(context.consumeHasDrawn());
    EXPECT_FALSE(context.consumeHasDrawn());

    context.fillRect({ 0, 0, 1, 1 });
    EXPECT_TRUE(context.consumeHasDrawn());
    EXPECT_FALSE(context.consumeHasDrawn());
}

TEST(GraphicsContextTests, OutOfGamutSRGBNotDrawn)
{
    auto colorSpace = ColorSpace::ExtendedSRGB();
    auto bitmapInfo = static_cast<CGBitmapInfo>(kCGImageAlphaPremultipliedLast) | static_cast<CGBitmapInfo>(kCGBitmapByteOrder16Host) | static_cast<CGBitmapInfo>(kCGBitmapFloatComponents);
    RetainPtr cgContext = adoptCF(CGBitmapContextCreate(nullptr, contextWidth, contextHeight, 16, 8 * contextWidth, colorSpace.platformColorSpace(), bitmapInfo));
    GraphicsContextCG ctx(cgContext.get());

    // Draw an out of gamut white
    ctx.fillRect(FloatRect(0, 0, contextWidth, contextHeight), { ExtendedSRGBA<float> { 5.0, 5.0, 5.0, 1.0 } });

    // Copy the first pixel as bytes (4 float16s = 8 bytes)
    CGContextFlush(cgContext.get());
    std::array<uint8_t, 8> firstPixel;
    uint8_t* primaryData = static_cast<uint8_t*>(CGBitmapContextGetData(cgContext.get()));
    memcpySpan(std::span { firstPixel }, std::span(primaryData, 8));

    // Draw normal SDR white.
    ctx.fillRect(FloatRect(0, 0, contextWidth, contextHeight), Color::white);

    CGContextFlush(cgContext.get());
    primaryData = static_cast<uint8_t*>(CGBitmapContextGetData(cgContext.get()));

    // Compare the bytes to confirm that out of gamut was restricted
    // to the SDR range.
    for (size_t i = 0; i < 8; i++)
        EXPECT_EQ(firstPixel[i], primaryData[i]);
}

TEST(GraphicsContextTests, ScaleFactorForDrawingHandlesDegenerateSourceRect)
{
    auto colorSpace = ColorSpace::SRGB();
    RetainPtr cgContext = adoptCF(CGBitmapContextCreate(nullptr, contextWidth, contextHeight, 8, 4 * contextWidth, colorSpace.platformColorSpace(), kCGImageAlphaPremultipliedLast));
    GraphicsContextCG ctx(cgContext.get());

    FloatRect destRect(0, 0, 100, 100);

    // A non-empty source rect yields the dest/src ratio.
    auto normal = ctx.scaleFactorForDrawing(destRect, FloatRect(0, 0, 50, 25));
    EXPECT_FLOAT_EQ(normal.width(), 2);
    EXPECT_FLOAT_EQ(normal.height(), 4);

    // A degenerate source rect must not produce a non-finite scale factor. BitmapImage::drawImage()
    // already bails out on an empty source rect, so this is defensive hardening for other callers.
    // It falls back to the device scale factor, which is 1x for this untransformed bitmap context.
    for (auto srcRect : { FloatRect(0, 0, 0, 25), FloatRect(0, 0, 50, 0), FloatRect(0, 0, 0, 0) }) {
        auto scale = ctx.scaleFactorForDrawing(destRect, srcRect);
        EXPECT_TRUE(std::isfinite(scale.width()));
        EXPECT_TRUE(std::isfinite(scale.height()));
        EXPECT_FLOAT_EQ(scale.width(), 1);
        EXPECT_FLOAT_EQ(scale.height(), 1);
    }
}

TEST(GraphicsContextTests, RestoreTransformRestoresCTMAndKeepsClip)
{
    auto colorSpace = ColorSpace::SRGB();
    constexpr size_t width = 20;
    constexpr size_t height = 20;
    RetainPtr cgContext = adoptCF(CGBitmapContextCreate(nullptr, width, height, 8, 4 * width, protect(colorSpace.platformColorSpace()).get(), kCGImageAlphaPremultipliedLast));
    GraphicsContextCG ctx(cgContext.get());
    ctx.translate(1, 2);
    auto ctm = ctx.getCTM();

    ctx.saveTransform();
    ctx.translate(3, 4);
    ctx.clip({ 0, 0, 5, 6 });
    ctx.restoreTransform(); // This is being tested. The CTM should be restored, the clip should be kept.

    EXPECT_EQ(ctm, ctx.getCTM());
    EXPECT_EQ(ctm, AffineTransform { CGContextGetCTM(protect(ctx.platformContext()).get()) });
    EXPECT_EQ(IntRect(3, 4, 5, 6), ctx.clipBounds());
    EXPECT_EQ(0u, ctx.stackSize());
}

TEST(GraphicsContextTests, RestoreDoesNotRestoreSaveTransform)
{
    auto colorSpace = ColorSpace::SRGB();
    constexpr size_t width = 20;
    constexpr size_t height = 20;
    RetainPtr cgContext = adoptCF(CGBitmapContextCreate(nullptr, width, height, 8, 4 * width, protect(colorSpace.platformColorSpace()).get(), kCGImageAlphaPremultipliedLast));
    GraphicsContextCG ctx(cgContext.get());
    ctx.save();
    ctx.clip({ 0, 0, 10, 10 });
    ctx.saveTransform();
    EXPECT_FALSE(ctx.restore()); // This is being tested. A restore() that does not match the saveTransform() is ignored.
    EXPECT_EQ(2u, ctx.stackSize());
    EXPECT_EQ(IntRect(0, 0, 10, 10), ctx.clipBounds());

    EXPECT_TRUE(ctx.restoreTransform());
    EXPECT_TRUE(ctx.restore());
    EXPECT_EQ(0u, ctx.stackSize());
    EXPECT_EQ(IntRect(0, 0, 20, 20), ctx.clipBounds());
}

} // namespace TestWebKitAPI

#endif // USE(CG)
