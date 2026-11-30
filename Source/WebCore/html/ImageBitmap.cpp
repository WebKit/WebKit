/*
 * Copyright (C) 2017-2024 Apple Inc. All rights reserved.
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
#include "ImageBitmap.h"

#include "BitmapImage.h"
#include "Blob.h"
#include "CSSStyleImageValue.h"
#include "CachedImage.h"
#include "CanvasImageSource+OriginClean.h"
#include "CanvasImageSource+Usability.h"
#include "CanvasRenderingContext2DBase.h"
#include "ContainerNodeInlines.h"
#include "ContextDestructionObserverInlines.h"
#include "EventLoop.h"
#include "ExceptionCode.h"
#include "ExceptionOr.h"
#include "FileReaderLoader.h"
#include "FileReaderLoaderClient.h"
#include "GraphicsContext.h"
#include "HTMLCanvasElement.h"
#include "HTMLImageElement.h"
#include "HTMLVideoElement.h"
#include "HostWindow.h"
#include "Image.h"
#include "ImageBitmapOptions.h"
#include "ImageBuffer.h"
#include "ImageData.h"
#include "IntRect.h"
#include "JSDOMConvertInterface.h"
#include "JSDOMPromiseDeferred.h"
#include "JSImageBitmap.h"
#include "LayoutSize.h"
#include "LocalFrameView.h"
#include "NativeImage.h"
#include "PixelBufferConversion.h"
#include "PlatformVideoColorSpace.h"
#include "RenderElement.h"
#include "SVGImageElement.h"
#include "ScriptExecutionContextInlines.h"
#include "ScriptWrappableInlines.h"
#include "SharedBuffer.h"
#include "TypedArrayPixelBuffer.h"
#include "WebCodecsVideoFrame.h"
#include "WorkerClient.h"
#include "WorkerGlobalScope.h"
#include <wtf/CheckedArithmetic.h>
#include <wtf/Scope.h>
#include <wtf/StdLibExtras.h>
#include <wtf/TZoneMallocInlines.h>

#if ENABLE(OFFSCREEN_CANVAS)
#include "OffscreenCanvas.h"
#endif

namespace WebCore {


DetachedImageBitmap::DetachedImageBitmap(UniqueRef<SerializedImageBuffer> bitmap, bool originClean, bool premultiplyAlpha, bool forciblyPremultiplyAlpha, AlphaPremultiplication bufferAlphaFormat)
    : m_bitmap(bitmap.moveToUniquePtr())
    , m_originClean(originClean)
    , m_premultiplyAlpha(premultiplyAlpha)
    , m_forciblyPremultiplyAlpha(forciblyPremultiplyAlpha)
    , m_bufferAlphaFormat(bufferAlphaFormat)
{
}

DetachedImageBitmap::DetachedImageBitmap(std::optional<ImageBufferTransferHandle>&& transferHandle, bool originClean, bool premultiplyAlpha, bool forciblyPremultiplyAlpha, AlphaPremultiplication bufferAlphaFormat)
    : m_transferHandle(WTF::move(transferHandle))
    , m_originClean(originClean)
    , m_premultiplyAlpha(premultiplyAlpha)
    , m_forciblyPremultiplyAlpha(forciblyPremultiplyAlpha)
    , m_bufferAlphaFormat(bufferAlphaFormat)
{
}

std::optional<ImageBufferTransferHandle> DetachedImageBitmap::sinkBufferIntoTransferHandle()
{
    if (m_transferHandle)
        return m_transferHandle;
    m_transferHandle = SerializedImageBuffer::sinkIntoTransferHandle(WTF::move(m_bitmap));
    return m_transferHandle;
}

DetachedImageBitmap::DetachedImageBitmap(const DetachedImageBitmap& other)
    : m_bitmap(other.m_bitmap ? other.m_bitmap->clone() : nullptr)
    , m_transferHandle(other.m_transferHandle)
    , m_originClean(other.m_originClean)
    , m_premultiplyAlpha(other.m_premultiplyAlpha)
    , m_forciblyPremultiplyAlpha(other.m_forciblyPremultiplyAlpha)
    , m_bufferAlphaFormat(other.m_bufferAlphaFormat)
{
}

DetachedImageBitmap::DetachedImageBitmap(DetachedImageBitmap&&) = default;

DetachedImageBitmap::~DetachedImageBitmap() = default;

DetachedImageBitmap& DetachedImageBitmap::operator=(DetachedImageBitmap&&) = default;

size_t DetachedImageBitmap::memoryCost() const
{
    if (m_bitmap)
        return m_bitmap->memoryCost();
    return m_transferHandle ? m_transferHandle->memoryCost : 0;
}

WTF_MAKE_TZONE_ALLOCATED_IMPL(ImageBitmap);

NODELETE static inline RenderingMode bufferRenderingMode(ScriptExecutionContext& scriptExecutionContext)
{
#if USE(CA) || USE(SKIA)
    static RenderingMode defaultRenderingMode = RenderingMode::Accelerated;
#else
    static RenderingMode defaultRenderingMode = RenderingMode::Unaccelerated;
#endif

#if PLATFORM(GTK) || ENABLE(WPE_PLATFORM)
    if (!scriptExecutionContext.settingsValues().hardwareAccelerationEnabled)
        return RenderingMode::Unaccelerated;
#else
    UNUSED_PARAM(scriptExecutionContext);
#endif

    return defaultRenderingMode;
}

RefPtr<ImageBitmap> ImageBitmap::create(ScriptExecutionContext& scriptExecutionContext, const IntSize& size, ColorSpace colorSpace)
{
    auto buffer = createImageBuffer(scriptExecutionContext, size, bufferRenderingMode(scriptExecutionContext), colorSpace);
    if (!buffer)
        return nullptr;
    return create(buffer.releaseNonNull(), false);
}

RefPtr<ImageBitmap> ImageBitmap::create(ScriptExecutionContext& scriptExecutionContext, DetachedImageBitmap detached)
{
    RefPtr<ImageBuffer> buffer;
    if (detached.m_bitmap)
        buffer = SerializedImageBuffer::sinkIntoImageBuffer(WTF::move(detached.m_bitmap), scriptExecutionContext.graphicsClient());
    else if (detached.m_transferHandle)
        buffer = ImageBuffer::createFromTransferHandle(*detached.m_transferHandle, scriptExecutionContext.graphicsClient());
    if (!buffer)
        return nullptr;
    return create(buffer.releaseNonNull(), detached.m_originClean, detached.m_premultiplyAlpha, detached.m_forciblyPremultiplyAlpha, detached.m_bufferAlphaFormat);
}

Ref<ImageBitmap> ImageBitmap::create(Ref<ImageBuffer> bitmap, bool originClean, bool premultiplyAlpha, bool forciblyPremultiplyAlpha, AlphaPremultiplication bufferAlphaFormat)
{
    return adoptRef(*new ImageBitmap(WTF::move(bitmap), originClean, premultiplyAlpha, forciblyPremultiplyAlpha, bufferAlphaFormat));
}

Ref<ImageBitmap> ImageBitmap::createWithCachedPixelData(ScriptExecutionContext& scriptExecutionContext, Ref<ArrayPixelBuffer>&& cachedPixelData, RenderingMode renderingMode, bool originClean, bool premultiplyAlpha, bool forciblyPremultiplyAlpha, AlphaPremultiplication bufferAlphaFormat)
{
    return adoptRef(*new ImageBitmap(scriptExecutionContext, WTF::move(cachedPixelData), renderingMode, originClean, premultiplyAlpha, forciblyPremultiplyAlpha, bufferAlphaFormat));
}

static ColorSpace closestRGBModelColorSpace(const ColorSpace& colorSpace, DrawsHDRContent drawsHDRContent)
{
    if (auto rgbColorSpace = colorSpace.asRGBModelMayBeExtended()) {
        if (drawsHDRContent == DrawsHDRContent::Yes && !rgbColorSpace->usesExtendedRange()) {
            if (auto extended = rgbColorSpace->asExtended())
                return WTF::move(*extended);
        }
        return WTF::move(*rgbColorSpace);
    }

#if ENABLE(DESTINATION_COLOR_SPACE_DISPLAY_P3) || ENABLE(DESTINATION_COLOR_SPACE_EXTENDED_SRGB)
    if (drawsHDRContent == DrawsHDRContent::Yes || colorSpace.usesExtendedRange()) {
#if ENABLE(DESTINATION_COLOR_SPACE_DISPLAY_P3)
        return ColorSpace::ExtendedDisplayP3();
#else
        return ColorSpace::ExtendedSRGB();
#endif
    }
#endif

#if ENABLE(DESTINATION_COLOR_SPACE_DISPLAY_P3)
    return ColorSpace::DisplayP3();
#else
    return ColorSpace::SRGB();
#endif
}

static PixelFormat imageBufferPixelFormat(const ColorSpace& colorSpace)
{
#if ENABLE(PIXEL_FORMAT_RGBA16F)
    if (colorSpace.usesExtendedRange())
        return PixelFormat::RGBA16F;
#else
    UNUSED_PARAM(colorSpace);
#endif
    return PixelFormat::BGRA8;
}

NODELETE static AllowExtendedColorSpace allowExtendedColorSpace(const ImageData& imageData)
{
#if ENABLE(PIXEL_FORMAT_RGBA16F)
    if (imageData.pixelFormat() == ImageDataPixelFormat::RgbaFloat16)
        return AllowExtendedColorSpace::Yes;
#else
    UNUSED_PARAM(imageData);
#endif
    return AllowExtendedColorSpace::No;
}

static Ref<PixelBuffer> pixelBufferForImageData(const ImageData& imageData)
{
#if ENABLE(PIXEL_FORMAT_RGBA16F)
    return imageData.pixelBuffer();
#else
    return imageData.byteArrayPixelBuffer();
#endif
}

RefPtr<ImageBuffer> ImageBitmap::createImageBuffer(ScriptExecutionContext& scriptExecutionContext, const FloatSize& size, RenderingMode renderingMode, ColorSpace colorSpace, float resolutionScale, DrawsHDRContent drawsHDRContent, std::optional<PixelFormat> pixelFormat)
{
    // FIXME: Should avoid converting color space and pixel format of image sources.
    auto imageBufferColorSpace = closestRGBModelColorSpace(colorSpace, drawsHDRContent);
    // Deriving the format inspects the color space, so only do it when the caller gave no format.
    auto bufferPixelFormat = pixelFormat ? *pixelFormat : imageBufferPixelFormat(imageBufferColorSpace);
    return ImageBuffer::create(size, renderingMode, RenderingPurpose::Canvas, resolutionScale, imageBufferColorSpace, bufferPixelFormat, scriptExecutionContext.graphicsClient());
}

void ImageBitmap::createCompletionHandler(ScriptExecutionContext& scriptExecutionContext, ImageBitmap::Source&& source, ImageBitmapOptions&& options, ImageBitmapCompletionHandler&& completionHandler)
{
    WTF::switchOn(WTF::move(source),
        [&](auto&& specificSource) {
            createCompletionHandler(scriptExecutionContext, WTF::move(specificSource), WTF::move(options), std::nullopt, WTF::move(completionHandler));
        }
    );
}

void ImageBitmap::createPromise(ScriptExecutionContext& scriptExecutionContext, ImageBitmap::Source&& source, ImageBitmapOptions&& options, ImageBitmap::Promise&& promise)
{
    createCompletionHandler(scriptExecutionContext, WTF::move(source), WTF::move(options), [scriptExecutionContext = WeakPtr { scriptExecutionContext }, promise = WTF::move(promise)](ExceptionOr<Ref<ImageBitmap>> result) mutable {
        if (!scriptExecutionContext || scriptExecutionContext->activeDOMObjectsAreStopped())
            return;
        if (result.hasException())
            promise.reject(result.releaseException());
        else
            promise.resolve(result.releaseReturnValue());
    });
}

RefPtr<ImageBuffer> ImageBitmap::createImageBuffer(ScriptExecutionContext& scriptExecutionContext, const FloatSize& size, ColorSpace colorSpace, float resolutionScale)
{
    return createImageBuffer(scriptExecutionContext, size, bufferRenderingMode(scriptExecutionContext), colorSpace, resolutionScale);
}

SUPPRESS_NODELETE ImageBuffer* ImageBitmap::buffer() const
{
    if (!m_bitmap && m_cachedPixelData) {
        Ref cachedPixelData = *m_cachedPixelData;
        if (RefPtr context = m_scriptExecutionContext)
            m_bitmap = createImageBuffer(*context, cachedPixelData->size(), m_renderingMode, cachedPixelData->format().colorSpace);
        else
            m_bitmap = ImageBuffer::create(cachedPixelData->size(), RenderingMode::Unaccelerated, RenderingPurpose::Unspecified, 1, cachedPixelData->format().colorSpace, imageBufferPixelFormat(cachedPixelData->format().colorSpace));
        if (RefPtr bitmap = m_bitmap)
            bitmap->putPixelBuffer(cachedPixelData.get(), IntRect { { }, cachedPixelData->size() }, { }, m_bufferAlphaFormat);
    }
    return m_bitmap.get();
}

std::optional<DetachedImageBitmap> ImageBitmap::detach()
{
    if (isDetached())
        return std::nullopt;
    RefPtr bitmap = takeImageBuffer();
    if (!bitmap)
        return std::nullopt;
    if (!bitmap->hasOneRef())
        bitmap = bitmap->clone();
    std::unique_ptr serializedBitmap = ImageBuffer::sinkIntoSerializedImageBuffer(WTF::move(bitmap));
    if (!serializedBitmap)
        return std::nullopt;
    return DetachedImageBitmap { makeUniqueRefFromNonNullUniquePtr(WTF::move(serializedBitmap)), originClean(), premultiplyAlpha(), forciblyPremultiplyAlpha(), bufferAlphaFormat() };
}

void ImageBitmap::close()
{
    m_memoryCost.store(0, std::memory_order_relaxed);
    m_cachedPixelData = nullptr;
    m_bitmap = nullptr;
}

void ImageBitmap::createPromise(ScriptExecutionContext& scriptExecutionContext, ImageBitmap::Source&& source, ImageBitmapOptions&& options, int sx, int sy, int sw, int sh, ImageBitmap::Promise&& promise)
{
    // 1. If either the sw or sh arguments are specified but zero, return a promise
    //    rejected with an "RangeError" DOMException and abort these steps.
    if (!sw || !sh) {
        promise.reject(ExceptionCode::RangeError, "Cannot create ImageBitmap with a width or height of 0"_s);
        return;
    }

    auto left = sw >= 0 ? sx : sx + sw;
    auto top = sh >= 0 ? sy : sy + sh;
    auto width = std::abs(sw);
    auto height = std::abs(sh);

    WTF::switchOn(WTF::move(source),
        [&](auto&& specificSource) {
            createCompletionHandler(scriptExecutionContext, WTF::move(specificSource), WTF::move(options), IntRect { left, top, width, height }, [promise = WTF::move(promise)](ExceptionOr<Ref<ImageBitmap>> result) mutable {
                if (result.hasException())
                    promise.reject(result.releaseException());
                else
                    promise.resolve(result.releaseReturnValue());
            });
        }
    );
}

// https://html.spec.whatwg.org/multipage/imagebitmap-and-animations.html#cropped-to-the-source-rectangle-with-formatting
static ExceptionOr<IntRect> croppedSourceRectangleWithFormatting(IntSize inputSize, ImageBitmapOptions& options, std::optional<IntRect> rect)
{
    // 2. If either or both of resizeWidth and resizeHeight members of options are less
    //    than or equal to 0, then return a promise rejected with "InvalidStateError"
    //    DOMException and abort these steps.
    if ((options.resizeWidth && options.resizeWidth.value() <= 0) || (options.resizeHeight && options.resizeHeight.value() <= 0))
        return Exception { ExceptionCode::InvalidStateError, "Invalid resize dimensions"_s };

    // 3. If sx, sy, sw and sh are specified, let sourceRectangle be a rectangle whose
    //    corners are the four points (sx, sy), (sx+sw, sy),(sx+sw, sy+sh), (sx,sy+sh).
    //    Otherwise let sourceRectangle be a rectangle whose corners are the four points
    //    (0,0), (width of input, 0), (width of input, height of input), (0, height of
    //    input).
    auto sourceRectangle = rect.value_or(IntRect { 0, 0, inputSize.width(), inputSize.height() });

    // 4. Clip sourceRectangle to the dimensions of input.
    sourceRectangle.intersect(IntRect { 0, 0, inputSize.width(), inputSize.height() });

    return { WTF::move(sourceRectangle) };
}

static IntSize outputSizeForSourceRectangle(IntRect sourceRectangle, ImageBitmapOptions& options)
{
    // 5. Let outputWidth be determined as follows:
    auto outputWidth = [&] () -> int {
        if (options.resizeWidth)
            return options.resizeWidth.value();
        if (options.resizeHeight)
            return ceil(sourceRectangle.width() * static_cast<double>(options.resizeHeight.value()) / sourceRectangle.height());
        return sourceRectangle.width();
    }();

    // 6. Let outputHeight be determined as follows:
    auto outputHeight = [&] () -> int {
        if (options.resizeHeight)
            return options.resizeHeight.value();
        if (options.resizeWidth)
            return ceil(sourceRectangle.height() * static_cast<double>(options.resizeWidth.value()) / sourceRectangle.width());
        return sourceRectangle.height();
    }();

    return { outputWidth, outputHeight };
}

NODELETE static InterpolationQuality interpolationQualityForResizeQuality(ImageBitmapOptions::ResizeQuality resizeQuality)
{
    switch (resizeQuality) {
    case ImageBitmapOptions::ResizeQuality::Pixelated:
        return InterpolationQuality::DoNotInterpolate;
    case ImageBitmapOptions::ResizeQuality::Low:
        return InterpolationQuality::Low;
    case ImageBitmapOptions::ResizeQuality::Medium:
        return InterpolationQuality::Medium;
    case ImageBitmapOptions::ResizeQuality::High:
        return InterpolationQuality::High;
    }
    ASSERT_NOT_REACHED();
    return InterpolationQuality::Low;
}

NODELETE static AlphaPremultiplication alphaPremultiplicationForPremultiplyAlpha(ImageBitmapOptions::PremultiplyAlpha premultiplyAlpha)
{
    // The default is to premultiply - this is the least surprising behavior.
    if (premultiplyAlpha == ImageBitmapOptions::PremultiplyAlpha::None)
        return AlphaPremultiplication::Unpremultiplied;
    return AlphaPremultiplication::Premultiplied;
}

static RefPtr<NativeImage> opaqueChannelImage(ScriptExecutionContext& scriptExecutionContext, std::span<const uint8_t> rgba, const IntSize& size, ColorSpace colorSpace, PixelFormat format, std::optional<PixelFormat> bufferFormat, DrawsHDRContent drawsHDRContent, std::optional<size_t> broadcastChannel)
{
    auto componentBytes = PixelBuffer::bytesPerPixelComponent(format);
    Vector<uint8_t> channels(rgba.size());
    auto destination = channels.mutableSpan();
    for (size_t i = 0; i < rgba.size(); i += 4 * componentBytes) {
        for (size_t component = 0; component < 3; ++component) {
            auto sourceComponent = broadcastChannel.value_or(component);
            for (size_t byte = 0; byte < componentBytes; ++byte)
                destination[i + component * componentBytes + byte] = rgba[i + sourceComponent * componentBytes + byte];
        }
        // The largest value the component can hold, which is opaque in every unorm format.
        for (size_t byte = 0; byte < componentBytes; ++byte)
            destination[i + 3 * componentBytes + byte] = 0xFF;
    }

    // Created like the destination buffer so that reading it back converts the same way.
    auto pixelBuffer = PixelBufferSourceView::create({ AlphaPremultiplication::Unpremultiplied, format, colorSpace }, size, channels.span());
    if (!pixelBuffer)
        return nullptr;
    RefPtr buffer = ImageBitmap::createImageBuffer(scriptExecutionContext, size, RenderingMode::Unaccelerated, colorSpace, 1, drawsHDRContent, bufferFormat);
    if (!buffer)
        return nullptr;
    buffer->putPixelBuffer(*pixelBuffer, { { }, size }, { }, AlphaPremultiplication::Unpremultiplied);
    return buffer->copyNativeImage();
}

// The buffer format that holds decoded pixels of this format without narrowing them.
// std::nullopt leaves createImageBuffer() to derive the format from the color space.
static std::optional<PixelFormat> bufferFormatForDecodedPixels(PixelFormat decodedFormat, const ColorSpace& colorSpace)
{
#if ENABLE(PIXEL_FORMAT_RGBA16)
    // An extended range color space derives a float format, which holds 16 bits too; unorm cannot
    // hold the values outside [0, 1] that such a space exists to carry.
    if (decodedFormat == PixelFormat::RGBA16 && !colorSpace.usesExtendedRange())
        return PixelFormat::RGBA16;
#endif
    UNUSED_PARAM(decodedFormat);
    UNUSED_PARAM(colorSpace);
    return std::nullopt;
}

RefPtr<ImageBuffer> ImageBitmap::unpremultipliedImageBuffer(ScriptExecutionContext& scriptExecutionContext, Image& image, const IntRect& sourceRectangle, const FloatSize& outputSize, const ImageBitmapOptions& options, DrawsHDRContent drawsHDRContent)
{
    // Only a bitmap has decoded pixels to keep unpremultiplied. Other images take the premultiplied draw below.
    RefPtr bitmapImage = dynamicDowncast<BitmapImage>(image);
    if (!bitmapImage)
        return nullptr;

    auto orientation = bitmapImage->orientation();
    if (orientation == ImageOrientation::Orientation::FromImage)
        orientation = ImageOrientation::Orientation::None;

    RefPtr nativeImage = bitmapImage->nativeImage();
    if (!nativeImage)
        return nullptr;

    auto decoded = nativeImage->unpremultipliedPixels();
    if (decoded.pixels.isEmpty()) {
        nativeImage = bitmapImage->nativeImageForUnpremultipliedPixels();
        if (!nativeImage)
            return nullptr;
        decoded = nativeImage->unpremultipliedPixels();
    }
    if (decoded.pixels.isEmpty())
        return nullptr;

    auto storedSize = nativeImage->size();
    if (storedSize.isEmpty())
        return nullptr;
    constexpr size_t channelsPerPixel = 4;
    auto componentBytes = PixelBuffer::bytesPerPixelComponent(decoded.format);
    auto checkedLength = CheckedSize { static_cast<size_t>(storedSize.width()) } * static_cast<size_t>(storedSize.height()) * channelsPerPixel * componentBytes;
    if (checkedLength.hasOverflowed() || decoded.pixels.size() != checkedLength.value())
        return nullptr;

    auto outputIntSize = expandedIntSize(outputSize);
    if (outputIntSize.isEmpty())
        return nullptr;

    auto colorSpace = nativeImage->colorSpace();
    auto bufferFormat = bufferFormatForDecodedPixels(decoded.format, colorSpace);
    auto createBuffer = [&]() -> RefPtr<ImageBuffer> {
        auto renderingMode = bufferRenderingMode(scriptExecutionContext);
        if (auto buffer = ImageBitmap::createImageBuffer(scriptExecutionContext, outputSize, renderingMode, colorSpace, 1, drawsHDRContent, bufferFormat))
            return buffer;
        // Retrying is only worth it when the mode that failed was the accelerated one.
        if (renderingMode == RenderingMode::Unaccelerated)
            return nullptr;
        return ImageBitmap::createImageBuffer(scriptExecutionContext, outputSize, RenderingMode::Unaccelerated, colorSpace, 1, drawsHDRContent, bufferFormat);
    };

    // Nothing to resample means nothing to draw, copy pixels directly
    bool resamples = orientation != ImageOrientation::Orientation::None
        || options.orientation == ImageBitmapOptions::Orientation::FlipY
        || !sourceRectangle.location().isZero()
        || sourceRectangle.size() != storedSize
        || sourceRectangle.size() != outputIntSize;
    if (!resamples) {
        auto sourceView = PixelBufferSourceView::create({ AlphaPremultiplication::Unpremultiplied, decoded.format, colorSpace }, storedSize, decoded.pixels.span());
        if (!sourceView)
            return nullptr;
        auto bitmapData = createBuffer();
        if (!bitmapData)
            return nullptr;
        bitmapData->putPixelBuffer(*sourceView, { { }, storedSize }, { }, AlphaPremultiplication::Unpremultiplied);
        return bitmapData;
    }

    // The decoded pixels are already unpremultiplied, but resampling them has to go through a
    // graphics context, and a context always holds premultiplied alpha. Drawing them directly would
    // premultiply, which loses the color of any texel whose alpha is 0. So each draw is made opaque
    // first, where premultiplied and unpremultiplied are the same bytes: one draw carries the color
    // channels, the other broadcasts alpha into them as if it were a gray level. Both resample under
    // the same transform, so recombining RGB from the first with A from the second reproduces the
    // resampled image with its unpremultiplied channels intact.
    auto drawOpaque = [&](std::optional<size_t> broadcastChannel) -> RefPtr<PixelBuffer> {
        RefPtr channelImage = opaqueChannelImage(scriptExecutionContext, decoded.pixels.span(), storedSize, colorSpace, decoded.format, bufferFormat, drawsHDRContent, broadcastChannel);
        if (!channelImage)
            return nullptr;
        auto buffer = createBuffer();
        if (!buffer)
            return nullptr;
        buffer->context().drawNativeImage(*channelImage, FloatRect { { }, outputSize }, sourceRectangle, { interpolationQualityForResizeQuality(options.resizeQuality), options.resolvedImageOrientation(orientation) });

        // Buffer is opaque so unpremultiplied is free
        return buffer->getPixelBuffer({ AlphaPremultiplication::Unpremultiplied, decoded.format, colorSpace }, { { }, outputIntSize });
    };

    RefPtr color = drawOpaque(std::nullopt);
    RefPtr alpha = drawOpaque(3);
    if (!color || !alpha || color->bytes().size() != alpha->bytes().size())
        return nullptr;

    auto combined = color->bytes();
    auto alphaBytes = alpha->bytes();
    for (size_t i = 0; i < combined.size(); i += 4 * componentBytes) {
        for (size_t byte = 0; byte < componentBytes; ++byte)
            combined[i + 3 * componentBytes + byte] = alphaBytes[i + byte];
    }

    auto sourceView = PixelBufferSourceView::create({ AlphaPremultiplication::Unpremultiplied, decoded.format, colorSpace }, outputIntSize, combined);
    if (!sourceView)
        return nullptr;

    auto bitmapData = createBuffer();
    if (!bitmapData)
        return nullptr;
    bitmapData->putPixelBuffer(*sourceView, { { }, outputIntSize }, { }, AlphaPremultiplication::Unpremultiplied);
    return bitmapData;
}

Ref<ImageBitmap> ImageBitmap::createBlankImageBuffer(ScriptExecutionContext& scriptExecutionContext, bool originClean)
{
    // Source rectangle likely doesn't intersect the source image.
    // Behavior isn't well specified, but WPT tests expect no Promise rejection (and of course no crashes).
    // Resolve Promise with a blank 1x1 ImageBitmap.
    auto bitmapData = createImageBuffer(scriptExecutionContext, FloatSize(1, 1), bufferRenderingMode(scriptExecutionContext), ColorSpace::SRGB());
    RELEASE_ASSERT(bitmapData);
    // 7. Create a new ImageBitmap object.
    // 9. If the origin of image's image is not the same origin as the origin specified by the
    //    entry settings object, then set the origin-clean flag of the ImageBitmap object's
    //    bitmap to false.
    // 10. Return a new promise, but continue running these steps in parallel.
    // 11. Resolve the promise with the new ImageBitmap object as the value.
    return create(bitmapData.releaseNonNull(), originClean);
}

// FIXME: More steps from https://html.spec.whatwg.org/multipage/imagebitmap-and-animations.html#cropped-to-the-source-rectangle-with-formatting

// 7. Place input on an infinite transparent black grid plane, positioned so that its
//    top left corner is at the origin of the plane, with the x-coordinate increasing
//    to the right, and the y-coordinate increasing down, and with each pixel in the
//    input image data occupying a cell on the plane's grid.

// 8. Let output be the rectangle on the plane denoted by sourceRectangle.

// 9. Scale output to the size specified by outputWidth and outputHeight. The user
//    agent should use the value of the resizeQuality option to guide the choice of
//    scaling algorithm.

// 10. If the value of the imageOrientation member of options is "flipY", output must
//     be flipped vertically, disregarding any image orientation metadata of the source
//     (such as EXIF metadata), if any.

// 11. If image is an img element or a Blob object, let val be the value of the
//     colorSpaceConversion member of options, and then run these substeps:
//
//     1. If val is "default", the color space conversion behavior is implementation-specific,
//        and should be chosen according to the color space that the implementation uses for
//        drawing images onto the canvas.
//
//     2. If val is "none", output must be decoded without performing any color space
//        conversions. This means that the image decoding algorithm must ignore color profile
//        metadata embedded in the source data as well as the display device color profile.

// 12. Let val be the value of premultiplyAlpha member of options, and then run these substeps:
//
//     1. If val is "default", the alpha premultiplication behavior is implementation-specific,
//        and should be chosen according to implementation deems optimal for drawing images
//        onto the canvas.
//
//     2. If val is "premultiply", the output that is not premultiplied by alpha must have its
//        color components multiplied by alpha and that is premultiplied by alpha must be left
//        untouched.
//
//     3. If val is "none", the output that is not premultiplied by alpha must be left untouched
//        and that is premultiplied by alpha must have its color components divided by alpha.

// 13. Return output.

void ImageBitmap::createCompletionHandler(ScriptExecutionContext& scriptExecutionContext, Ref<HTMLImageElement>&& imageElement, ImageBitmapOptions&& options, std::optional<IntRect> rect, ImageBitmapCompletionHandler&& completionHandler)
{
    // Check the usability of the image argument. If this throws an exception or returns bad,
    // then return a promise rejected with an "InvalidStateError" DOMException.
    if (!isUsable(imageElement.get())) {
        completionHandler(Exception { ExceptionCode::InvalidStateError, "Cannot create ImageBitmap from an image that is not usable"_s });
        return;
    }

    createCompletionHandler(scriptExecutionContext, protect(imageElement->cachedImage()).get(), WTF::move(options), rect, WTF::move(completionHandler));
}

void ImageBitmap::createCompletionHandler(ScriptExecutionContext& scriptExecutionContext, Ref<SVGImageElement>&& imageElement, ImageBitmapOptions&& options, std::optional<IntRect> rect, ImageBitmapCompletionHandler&& completionHandler)
{
    // Check the usability of the image argument. If this throws an exception or returns bad,
    // then return a promise rejected with an "InvalidStateError" DOMException.
    if (!isUsable(imageElement.get())) {
        completionHandler(Exception { ExceptionCode::InvalidStateError, "Cannot create ImageBitmap from an image that is not usable"_s });
        return;
    }

    createCompletionHandler(scriptExecutionContext, protect(imageElement->cachedImage()).get(), WTF::move(options), rect, WTF::move(completionHandler));
}

void ImageBitmap::createCompletionHandler(ScriptExecutionContext& scriptExecutionContext, CachedImage* cachedImage, ImageBitmapOptions&& options, std::optional<IntRect> rect, ImageBitmapCompletionHandler&& completionHandler)
{
    // 2. If image is not completely available, then return a promise rejected with
    // an "InvalidStateError" DOMException and abort these steps.

    if (!cachedImage) {
        completionHandler(Exception { ExceptionCode::InvalidStateError, "Cannot create ImageBitmap that is not completely available"_s });
        return;
    }

    // 3. If image's media data has no intrinsic dimensions (e.g. it's a vector graphic
    //    with no specified content size), and both or either of the resizeWidth and
    //    resizeHeight options are not specified, then return a promise rejected with
    //    an "InvalidStateError" DOMException and abort these steps.

    auto imageSize = FloatSize { };
    if (RefPtr image = cachedImage->hasImage() ? cachedImage->image() : nullptr) {
        auto naturalDimensions = image->naturalDimensions();
        imageSize = { naturalDimensions.width.value_or(0), naturalDimensions.height.value_or(0) };
    }
    if ((!imageSize.width() || !imageSize.height()) && (!options.resizeWidth || !options.resizeHeight)) {
        completionHandler(Exception { ExceptionCode::InvalidStateError, "Cannot create ImageBitmap from a source with no intrinsic size without providing resize dimensions"_s });
        return;
    }

    // 4. If image's media data has no intrinsic dimensions (e.g. it's a vector graphics
    //    with no specified content size), it should be rendered to a bitmap of the size
    //    specified by the resizeWidth and the resizeHeight options.

    if (!imageSize.width() && !imageSize.height()) {
        imageSize.setWidth(options.resizeWidth.value());
        imageSize.setHeight(options.resizeHeight.value());
    }

    // 5. If the sw and sh arguments are not specified and image's media data has both or
    //    either of its intrinsic width and intrinsic height values equal to 0, then return
    //    a promise rejected with an "InvalidStateError" DOMException and abort these steps.
    // 6. If the sh argument is not specified and image's media data has an intrinsic height
    //    of 0, then return a promise rejected with an "InvalidStateError" DOMException and
    //    abort these steps.

    // FIXME: It's unclear how these steps can happen, since step 4 required setting a
    // width and height for the image.

    if (!rect && (!imageSize.width() || !imageSize.height())) {
        completionHandler(Exception { ExceptionCode::InvalidStateError, "Cannot create ImageBitmap from a source with no intrinsic size without providing dimensions"_s });
        return;
    }

    // 8. Let the ImageBitmap object's bitmap data be a copy of image's media data, cropped to
    //    the source rectangle with formatting. If this is an animated image, the ImageBitmap
    //    object's bitmap data must only be taken from the default image of the animation (the
    //    one that the format defines is to be used when animation is not supported or is disabled),
    //    or, if there is no such image, the first frame of the animation.

    auto sourceRectangle = croppedSourceRectangleWithFormatting(roundedIntSize(imageSize), options, WTF::move(rect));
    if (sourceRectangle.hasException()) {
        completionHandler(sourceRectangle.releaseException());
        return;
    }

    RefPtr sourceImage = cachedImage->image();
    if (!sourceImage) {
        completionHandler(Exception { ExceptionCode::InvalidStateError, "Cannot create ImageBitmap from image that can't be rendered"_s });
        return;
    }

    auto outputSize = outputSizeForSourceRectangle(sourceRectangle.returnValue(), options);
    auto drawsHDRContent = sourceImage->hasHDRContent() ? DrawsHDRContent::Yes : DrawsHDRContent::No;
    const bool originClean = isOriginClean(*cachedImage, *protect(scriptExecutionContext.securityOrigin()));

    auto orientation = sourceImage->orientation();
    if (orientation == ImageOrientation::Orientation::FromImage)
        orientation = ImageOrientation::Orientation::None;

    // 7. Create a new ImageBitmap object.
    // 9. If the origin of image's image is not the same origin as the origin specified by the
    //    entry settings object, then set the origin-clean flag of the ImageBitmap object's
    //    bitmap to false.
    bool premultiplyAlpha = alphaPremultiplicationForPremultiplyAlpha(options.premultiplyAlpha) == AlphaPremultiplication::Premultiplied;
    auto sourceRect = sourceRectangle.releaseReturnValue();
    auto bufferAlphaFormat = AlphaPremultiplication::Unpremultiplied;
    RefPtr bitmapData = premultiplyAlpha ? nullptr : unpremultipliedImageBuffer(scriptExecutionContext, *sourceImage, sourceRect, outputSize, options, drawsHDRContent);
    if (!bitmapData) {
        bufferAlphaFormat = AlphaPremultiplication::Premultiplied;
        bitmapData = createImageBuffer(scriptExecutionContext, outputSize, bufferRenderingMode(scriptExecutionContext), sourceImage->colorSpace(), 1, drawsHDRContent);
        if (!bitmapData) {
            completionHandler(createBlankImageBuffer(scriptExecutionContext, originClean));
            return;
        }
        auto concreteSize = ConcreteObjectSize::fixed(imageSize);
        FloatRect destRect(FloatPoint(), outputSize);
        ImageDrawDescriptor descriptor {
            concreteSize,
            interpolationQualityForResizeQuality(options.resizeQuality),
            options.resolvedImageOrientation(orientation),
            drawsHDRContent,
            scriptExecutionContext.settingsValues().hdrAcceleratedApplyGainMapEnabled ? AllowAcceleratedApplyGainMap::Yes : AllowAcceleratedApplyGainMap::No,
#if ENABLE(ADAPTIVE_DARK_MODE)
            InvertContent::No,
#endif
        };
        sourceImage->draw(bitmapData->context(), descriptor, destRect, sourceRect);
    }

    auto imageBitmap = create(bitmapData.releaseNonNull(), originClean, premultiplyAlpha, false, bufferAlphaFormat);

    // 10. Return a new promise, but continue running these steps in parallel.
    // 11. Resolve the promise with the new ImageBitmap object as the value.

    completionHandler(WTF::move(imageBitmap));
}

void ImageBitmap::createCompletionHandler(ScriptExecutionContext& scriptExecutionContext, Ref<HTMLCanvasElement>&& canvasElement, ImageBitmapOptions&& options, std::optional<IntRect> rect, ImageBitmapCompletionHandler&& completionHandler)
{
    createCompletionHandler(scriptExecutionContext, canvasElement.get(), WTF::move(options), WTF::move(rect), WTF::move(completionHandler));
}

#if ENABLE(OFFSCREEN_CANVAS)
void ImageBitmap::createCompletionHandler(ScriptExecutionContext& scriptExecutionContext, Ref<OffscreenCanvas>&& canvasElement, ImageBitmapOptions&& options, std::optional<IntRect> rect, ImageBitmapCompletionHandler&& completionHandler)
{
    createCompletionHandler(scriptExecutionContext, canvasElement.get(), WTF::move(options), WTF::move(rect), WTF::move(completionHandler));
}
#endif

#if ENABLE(WEB_CODECS)
void ImageBitmap::createCompletionHandler(ScriptExecutionContext& scriptExecutionContext, Ref<WebCodecsVideoFrame>&& videoFrame, ImageBitmapOptions&& options, std::optional<IntRect> rect, ImageBitmapCompletionHandler&& completionHandler)
{
    // Check the usability of the image argument. If this throws an exception or returns bad,
    // then return a promise rejected with an "InvalidStateError" DOMException.
    if (!isUsable(videoFrame.get())) {
        completionHandler(Exception { ExceptionCode::InvalidStateError, "Cannot create ImageBitmap from a detached video frame"_s });
        return;
    }

    auto internalFrame = videoFrame->internalFrame();
    if (!internalFrame) {
        completionHandler(Exception { ExceptionCode::InvalidStateError, "Cannot create ImageBitmap from an empty video frame"_s });
        return;
    }

    if (!videoFrame->codedWidth() || !videoFrame->codedHeight()) {
        completionHandler(Exception { ExceptionCode::InvalidStateError, "Cannot create ImageBitmap from a video frame that has zero width or height"_s });
        return;
    }

    auto sourceRectangle = croppedSourceRectangleWithFormatting({ static_cast<int>(videoFrame->displayWidth()), static_cast<int>(videoFrame->displayHeight()) }, options, WTF::move(rect));
    if (sourceRectangle.hasException()) {
        completionHandler(sourceRectangle.releaseException());
        return;
    }

    auto outputSize = outputSizeForSourceRectangle(sourceRectangle.returnValue(), options);
    internalFrame = videoFrame->internalFrameForRendering(scriptExecutionContext);
    auto drawsHDRContent = usesITUR2100TF(internalFrame->colorSpace()) ? DrawsHDRContent::Yes : DrawsHDRContent::No;
    auto bitmapData = createImageBuffer(scriptExecutionContext, outputSize, bufferRenderingMode(scriptExecutionContext), ColorSpace::SRGB(), 1, drawsHDRContent);

    const bool originClean = true;
    if (!bitmapData) {
        completionHandler(createBlankImageBuffer(scriptExecutionContext, originClean));
        return;
    }

    FloatRect destRect(FloatPoint(), outputSize);
    bitmapData->context().drawVideoFrame(*internalFrame, destRect, ShouldDiscardAlpha::Yes, { internalFrame->orientation(), drawsHDRContent });

    auto imageBitmap = create(bitmapData.releaseNonNull(), originClean);
    completionHandler(WTF::move(imageBitmap));
}
#endif

static RefPtr<ArrayPixelBuffer> createFormattedPixelBuffer(std::span<const uint8_t> srcBytes, const IntSize& srcSize, const PixelBufferFormat& srcFormat, const IntRect& srcRect, const FloatSize& outputSize, AlphaPremultiplication dstAlpha, const ColorSpace& dstColorSpace, bool flipY)
{
    if (srcFormat.pixelFormat != PixelFormat::RGBA8 || dstColorSpace.usesExtendedRange())
        return nullptr;
    if (srcRect.isEmpty() || IntSize(outputSize) != srcRect.size() || srcRect.size().unclampedArea() > 512 * 512)
        return nullptr;

    PixelBufferFormat dstFormat { dstAlpha, srcFormat.pixelFormat, dstColorSpace };
    RefPtr formatted = ArrayPixelBuffer::tryCreate(dstFormat, srcRect.size());
    if (!formatted)
        return nullptr;

    IntRect validSrc = intersection(srcRect, IntRect { { }, srcSize });
    if (validSrc.isEmpty())
        return formatted;

    unsigned bpp = PixelBuffer::bytesPerPixel(srcFormat.pixelFormat);
    unsigned srcBytesPerRow = static_cast<unsigned>(srcSize.width()) * bpp;
    unsigned dstBytesPerRow = static_cast<unsigned>(srcRect.width()) * bpp;
    if (static_cast<size_t>(srcSize.height()) * srcBytesPerRow > srcBytes.size())
        return nullptr;

    Ref dstData = formatted->data();
    auto dstBytes = dstData->mutableSpan();
    int dstOffsetX = validSrc.x() - srcRect.x();

    if (!flipY) {
        int dstOffsetY = validSrc.y() - srcRect.y();
        size_t srcOffset = static_cast<size_t>(validSrc.y()) * srcBytesPerRow + static_cast<size_t>(validSrc.x()) * bpp;
        size_t dstOffset = static_cast<size_t>(dstOffsetY) * dstBytesPerRow + static_cast<size_t>(dstOffsetX) * bpp;
        ConstPixelBufferConversionView srcView { srcFormat, srcBytesPerRow, srcBytes.subspan(srcOffset) };
        PixelBufferConversionView dstView { dstFormat, dstBytesPerRow, dstBytes.subspan(dstOffset) };
        convertImagePixels(srcView, dstView, validSrc.size());
        return formatted;
    }

    for (int row = 0; row < validSrc.height(); ++row) {
        int srcY = validSrc.y() + row;
        int dstY = srcRect.height() - 1 - (srcY - srcRect.y());
        size_t srcOffset = static_cast<size_t>(srcY) * srcBytesPerRow + static_cast<size_t>(validSrc.x()) * bpp;
        size_t dstOffset = static_cast<size_t>(dstY) * dstBytesPerRow + static_cast<size_t>(dstOffsetX) * bpp;
        ConstPixelBufferConversionView srcView { srcFormat, srcBytesPerRow, srcBytes.subspan(srcOffset) };
        PixelBufferConversionView dstView { dstFormat, dstBytesPerRow, dstBytes.subspan(dstOffset) };
        convertImagePixels(srcView, dstView, IntSize { validSrc.width(), 1 });
    }
    return formatted;
}

void ImageBitmap::createCompletionHandler(ScriptExecutionContext& scriptExecutionContext, CanvasBase& canvas, ImageBitmapOptions&& options, std::optional<IntRect> rect, ImageBitmapCompletionHandler&& completionHandler)
{
    // Check the usability of the image argument. If this throws an exception or returns bad,
    // then return a promise rejected with an "InvalidStateError" DOMException.
    if (!isUsable(canvas)) {
        completionHandler(Exception { ExceptionCode::InvalidStateError, "Cannot create ImageBitmap from a canvas that has zero width or height"_s });
        return;
    }

    auto size = canvas.size();

    // 4. Let the ImageBitmap object's bitmap data be a copy of the canvas element's bitmap
    //    data, cropped to the source rectangle with formatting.

    auto sourceRectangle = croppedSourceRectangleWithFormatting(size, options, WTF::move(rect));
    if (sourceRectangle.hasException()) {
        completionHandler(sourceRectangle.releaseException());
        return;
    }

    const bool originClean = canvas.originClean();
    if (originClean) {
        if (RefPtr context2d = dynamicDowncast<CanvasRenderingContext2DBase>(canvas.renderingContext())) {
            if (RefPtr cachedPixels = context2d->cachedContentsImageData()) {
                auto outputSize = outputSizeForSourceRectangle(sourceRectangle.returnValue(), options);
                bool flipY = options.resolvedImageOrientation(ImageOrientation::Orientation::None) == ImageOrientation::Orientation::OriginBottomLeft;
                Ref srcView = cachedPixels->data();
                if (RefPtr formatted = createFormattedPixelBuffer(srcView->span(), cachedPixels->size(), cachedPixels->format(), sourceRectangle.returnValue(), outputSize, AlphaPremultiplication::Premultiplied, cachedPixels->format().colorSpace, flipY)) {
                    const bool premultiplyAlpha = alphaPremultiplicationForPremultiplyAlpha(options.premultiplyAlpha) == AlphaPremultiplication::Premultiplied;
                    completionHandler(createWithCachedPixelData(scriptExecutionContext, formatted.releaseNonNull(), bufferRenderingMode(scriptExecutionContext), originClean, premultiplyAlpha));
                    return;
                }
            }
        }
    }

    RefPtr imageForRender = canvas.copyNativeImage();
    if (!imageForRender) {
        completionHandler(Exception { ExceptionCode::InvalidStateError, "Cannot create ImageBitmap from canvas that can't be rendered"_s });
        return;
    }

    auto outputSize = outputSizeForSourceRectangle(sourceRectangle.returnValue(), options);
    auto bitmapData = createImageBuffer(scriptExecutionContext, outputSize, bufferRenderingMode(scriptExecutionContext), imageForRender->colorSpace());

    if (!bitmapData) {
        completionHandler(createBlankImageBuffer(scriptExecutionContext, originClean));
        return;
    }

    FloatRect destRect(FloatPoint(), outputSize);
    auto& context = bitmapData->context();
    // drawNativeImage() uses the interpolation quality of the context, not the one from the paint options.
    {
        InterpolationQualityMaintainer interpolationQualityForThisScope(context, interpolationQualityForResizeQuality(options.resizeQuality));
        context.drawNativeImage(*imageForRender, destRect, sourceRectangle.releaseReturnValue(), { options.resolvedImageOrientation(ImageOrientation::Orientation::None) });
    }

    const bool premultiplyAlpha = alphaPremultiplicationForPremultiplyAlpha(options.premultiplyAlpha) == AlphaPremultiplication::Premultiplied;
    // 3. Create a new ImageBitmap object.
    // 5. Set the origin-clean flag of the ImageBitmap object's bitmap to the same value as
    //    the origin-clean flag of the canvas element's bitmap.
    auto imageBitmap = create(bitmapData.releaseNonNull(), originClean, premultiplyAlpha);

    // 6. Return a new promise, but continue running these steps in parallel.
    // 7. Resolve the promise with the new ImageBitmap object as the value.

    completionHandler(WTF::move(imageBitmap));
}

#if ENABLE(VIDEO)
void ImageBitmap::createCompletionHandler(ScriptExecutionContext& scriptExecutionContext, Ref<HTMLVideoElement>&& video, ImageBitmapOptions&& options, std::optional<IntRect> rect, ImageBitmapCompletionHandler&& completionHandler)
{
    // https://html.spec.whatwg.org/multipage/#dom-createimagebitmap
    // WHATWG HTML 2102913b313078cd8eeac7e81e6a8756cbd3e773
    // Steps 3-7.
    // (Step 3 is handled in croppedSourceRectangleWithFormatting.)

    // 4. Check the usability of the image argument. If this throws an exception
    //    or returns bad, then return p rejected with an "InvalidStateError"
    //    DOMException.
    if (!isUsable(video.get())) {
        completionHandler(Exception { ExceptionCode::InvalidStateError, "Cannot create ImageBitmap before the HTMLVideoElement has data"_s });
        return;
    }

    // 6.1. If image's networkState attribute is NETWORK_EMPTY, then return p
    //      rejected with an "InvalidStateError" DOMException.
    if (video->networkState() == HTMLMediaElement::NETWORK_EMPTY) {
        completionHandler(Exception { ExceptionCode::InvalidStateError, "Cannot create ImageBitmap before the HTMLVideoElement has data"_s });
        return;
    }

    // 6.2. Set imageBitmap's bitmap data to a copy of the frame at the current
    //      playback position, at the media resource's intrinsic width and
    //      intrinsic height (i.e., after any aspect-ratio correction has been
    //      applied), cropped to the source rectangle with formatting.
    auto size = video->player() ? roundedIntSize(protect(video->player())->naturalSize()) : IntSize();
    auto maybeSourceRectangle = croppedSourceRectangleWithFormatting(size, options, WTF::move(rect));
    if (maybeSourceRectangle.hasException()) {
        completionHandler(maybeSourceRectangle.releaseException());
        return;
    }
    auto sourceRectangle = maybeSourceRectangle.releaseReturnValue();

    auto outputSize = outputSizeForSourceRectangle(sourceRectangle, options);

    auto colorSpace = video->colorSpace();
    if (!colorSpace)
        colorSpace = ColorSpace::SRGB();

    const bool originClean = isOriginClean(video, *protect(scriptExecutionContext.securityOrigin()));

    // FIXME: Add support for pixel formats to ImageBitmap.
    auto bitmapData = video->createBufferForPainting(outputSize, bufferRenderingMode(scriptExecutionContext), *colorSpace, { PixelFormat::BGRA8 });
    if (!bitmapData) {
        completionHandler(createBlankImageBuffer(scriptExecutionContext, originClean));
        return;
    }

    {
        GraphicsContext& c = bitmapData->context();
        GraphicsContextStateSaver stateSaver(c);
        c.clip(FloatRect(FloatPoint(), outputSize));
        auto scaleX = float(outputSize.width()) / float(sourceRectangle.width());
        auto scaleY = float(outputSize.height()) / float(sourceRectangle.height());
        if (options.orientation == ImageBitmapOptions::Orientation::FlipY) {
            c.scale(FloatSize(scaleX, -scaleY));
            c.translate(IntPoint(-sourceRectangle.location().x(), sourceRectangle.location().y() - outputSize.height()));
        } else {
            c.scale(FloatSize(scaleX, scaleY));
            c.translate(-sourceRectangle.location());
        }
        video->paintCurrentFrameInContext(c, FloatRect(FloatPoint(), size));
    }

    // 5. Let imageBitmap be a new ImageBitmap object.
    // 6.3. If the origin of image's video is not same origin with entry
    //      settings object's origin, then set the origin-clean flag of
    //      image's bitmap to false.
    bool premultiplyAlpha = alphaPremultiplicationForPremultiplyAlpha(options.premultiplyAlpha) == AlphaPremultiplication::Premultiplied;
    auto imageBitmap = create(bitmapData.releaseNonNull(), originClean, premultiplyAlpha);

    // 6.4.1. Resolve p with imageBitmap.
    completionHandler(WTF::move(imageBitmap));
}
#endif

void ImageBitmap::createCompletionHandler(ScriptExecutionContext&, Ref<CSSStyleImageValue>&&, ImageBitmapOptions&&, std::optional<IntRect>, ImageBitmapCompletionHandler&& completionHandler)
{
    completionHandler(Exception { ExceptionCode::InvalidStateError, "Not implemented"_s });
}

void ImageBitmap::createCompletionHandler(ScriptExecutionContext& scriptExecutionContext, Ref<ImageBitmap>&& existingImageBitmap, ImageBitmapOptions&& options, std::optional<IntRect> rect, ImageBitmapCompletionHandler&& completionHandler)
{
    // Check the usability of the image argument. If this throws an exception or returns bad,
    // then return a promise rejected with an "InvalidStateError" DOMException.
    if (!isUsable(existingImageBitmap.get()) || !existingImageBitmap->buffer()) {
        completionHandler(Exception { ExceptionCode::InvalidStateError, "Cannot create ImageBitmap from a detached ImageBitmap"_s });
        return;
    }

    // 4. Let the ImageBitmap object's bitmap data be a copy of the image argument's
    //    bitmap data, cropped to the source rectangle with formatting.
    auto sourceRectangle = croppedSourceRectangleWithFormatting(protect(existingImageBitmap->buffer())->truncatedLogicalSize(), options, WTF::move(rect));
    if (sourceRectangle.hasException()) {
        completionHandler(Exception { sourceRectangle.releaseException() });
        return;
    }

    auto outputSize = outputSizeForSourceRectangle(sourceRectangle.returnValue(), options);
    auto bitmapData = createImageBuffer(scriptExecutionContext, outputSize, bufferRenderingMode(scriptExecutionContext), protect(existingImageBitmap->buffer())->colorSpace());

    if (!bitmapData) {
        completionHandler(createBlankImageBuffer(scriptExecutionContext, existingImageBitmap->originClean()));
        return;
    }

    RefPtr imageForRender = protect(existingImageBitmap->buffer())->copyNativeImage();
    if (!imageForRender) {
        completionHandler(createBlankImageBuffer(scriptExecutionContext, existingImageBitmap->originClean()));
        return;
    }

    FloatRect destRect(FloatPoint(), outputSize);
    bitmapData->context().drawNativeImage(*imageForRender, destRect, sourceRectangle.releaseReturnValue(), { interpolationQualityForResizeQuality(options.resizeQuality), options.resolvedImageOrientation(ImageOrientation::Orientation::None) });

    const bool originClean = existingImageBitmap->originClean();
    bool forciblyPremultiplyAlpha = false;
    if (alphaPremultiplicationForPremultiplyAlpha(options.premultiplyAlpha) == AlphaPremultiplication::Premultiplied) {
        // At least in the Core Graphics backend, when creating an ImageBitmap from
        // an ImageBitmap, the alpha channel of bitmapData isn't premultiplied even
        // though the alpha mode of the internal surface claims it is. Instruct
        // users of this ImageBitmap to ignore the internal surface's alpha mode.
        forciblyPremultiplyAlpha = true;
    }

    // 3. Create a new ImageBitmap object.
    // 5. Set the origin-clean flag of the ImageBitmap object's bitmap to the same
    //    value as the origin-clean flag of the bitmap of the image argument.
    auto imageBitmap = create(bitmapData.releaseNonNull(), originClean, forciblyPremultiplyAlpha, forciblyPremultiplyAlpha, existingImageBitmap->bufferAlphaFormat());

    // 6. Return a new promise, but continue running these steps in parallel.
    // 7. Resolve the promise with the new ImageBitmap object as the value.
    completionHandler(WTF::move(imageBitmap));
}

class ImageBitmapImageObserver final : public ImageObserver {
public:
    static Ref<ImageBitmapImageObserver> create(String&& mimeType, long long expectedContentLength, const URL& sourceURL)
    {
        return adoptRef(*new ImageBitmapImageObserver(WTF::move(mimeType), expectedContentLength, sourceURL));
    }

    NODELETE URL sourceUrl() const override { return m_sourceUrl; }
    NODELETE String mimeType() const override { return m_mimeType; }
    NODELETE long long expectedContentLength() const override { return m_expectedContentLength; }

    NODELETE void decodedSizeChanged(const Image&, long long) override { }

    NODELETE void didDraw(const Image&) override { }

    NODELETE void imageFrameAvailable(const Image&, ImageAnimatingState, const IntRect* = nullptr, DecodingStatus = DecodingStatus::Invalid) override { }
    NODELETE void changedInRect(const Image&, const IntRect* = nullptr) override { }
    NODELETE void imageContentChanged(const Image&) override { }
    NODELETE void scheduleRenderingUpdate(const Image&) override { }

private:
    ImageBitmapImageObserver(String&& mimeType, long long expectedContentLength, const URL& sourceURL)
        : m_mimeType(WTF::move(mimeType))
        , m_expectedContentLength(expectedContentLength)
        , m_sourceUrl(sourceURL)
    { }

    String m_mimeType;
    long long m_expectedContentLength;
    URL m_sourceUrl;
};

class PendingImageBitmap final : public RefCounted<PendingImageBitmap>, public ActiveDOMObject, public FileReaderLoaderClient {
    WTF_MAKE_TZONE_ALLOCATED(PendingImageBitmap);
public:
    NODELETE void ref() const final { RefCounted::ref(); }
    void deref() const final { RefCounted::deref(); }
    USING_CAN_MAKE_WEAKPTR(FileReaderLoaderClient);

    static void fetch(ScriptExecutionContext& scriptExecutionContext, Ref<Blob>&& blob, ImageBitmapOptions&& options, std::optional<IntRect> rect, ImageBitmap::ImageBitmapCompletionHandler&& completionHandler)
    {
        if (scriptExecutionContext.activeDOMObjectsAreStopped()) {
            completionHandler(Exception { ExceptionCode::InvalidStateError, "Cannot create ImageBitmap in a document without browsing context"_s });
            return;
        }
        Ref pendingImageBitmap = adoptRef(*new PendingImageBitmap(scriptExecutionContext, WTF::move(blob), WTF::move(options), WTF::move(rect), WTF::move(completionHandler)));
        pendingImageBitmap->suspendIfNeeded();
        pendingImageBitmap->start(scriptExecutionContext);
    }

    ~PendingImageBitmap()
    {
        if (m_completionHandler)
            m_completionHandler(Exception { ExceptionCode::InvalidStateError, "PendingImageBitmap is being destroyed"_s });
    }

private:
    PendingImageBitmap(ScriptExecutionContext& scriptExecutionContext, Ref<Blob>&& blob, ImageBitmapOptions&& options, std::optional<IntRect> rect, ImageBitmap::ImageBitmapCompletionHandler&& completionHandler)
        : ActiveDOMObject(&scriptExecutionContext)
        , m_blobLoader(FileReaderLoader::create(FileReaderLoader::ReadAsArrayBuffer, this))
        , m_blob(WTF::move(blob))
        , m_options(WTF::move(options))
        , m_rect(WTF::move(rect))
        , m_completionHandler(WTF::move(completionHandler))
    {
    }

    void start(ScriptExecutionContext& scriptExecutionContext)
    {
        m_pendingActivity = makePendingActivity(*this); // Prevent destruction until the load has finished.
        m_blobLoader->start(&scriptExecutionContext, m_blob);
    }

    // ActiveDOMObject
    void stop() final { m_pendingActivity = nullptr; }

    // FileReaderLoaderClient
    NODELETE void didStartLoading() final { }
    NODELETE void didReceiveData() final { }
    void didFinishLoading() final
    {
        createImageBitmapAndCallCompletionHandlerSoon(m_blobLoader->arrayBufferResult());
    }
    void didFail(ExceptionCode) final
    {
        createImageBitmapAndCallCompletionHandlerSoon(nullptr);
    }

    void createImageBitmapAndCallCompletionHandlerSoon(RefPtr<ArrayBuffer>&& arrayBuffer)
    {
        m_arrayBufferToProcess = WTF::move(arrayBuffer);
        protect(protect(scriptExecutionContext())->eventLoop())->queueTask(TaskSource::InternalAsyncTask, [weakThis = WeakPtr { *this }] {
            if (RefPtr protectedThis = weakThis.get())
                protectedThis->createImageBitmapAndCallCompletionHandler();
        });
    }

    void createImageBitmapAndCallCompletionHandler()
    {
        RefPtr pendingActivity = std::exchange(m_pendingActivity, nullptr);

        if (!m_arrayBufferToProcess) {
            m_completionHandler(Exception { ExceptionCode::InvalidStateError, "An error occured reading the Blob argument to createImageBitmap"_s });
            return;
        }

        ImageBitmap::createFromBuffer(protect(*scriptExecutionContext()), m_arrayBufferToProcess.releaseNonNull(), String { m_blob->type() }, m_blob->size(), m_blobLoader->url(), WTF::move(m_options), WTF::move(m_rect), WTF::move(m_completionHandler));
    }

    const Ref<FileReaderLoader> m_blobLoader;
    const Ref<Blob> m_blob;
    ImageBitmapOptions m_options;
    std::optional<IntRect> m_rect;
    ImageBitmap::ImageBitmapCompletionHandler m_completionHandler;
    RefPtr<ArrayBuffer> m_arrayBufferToProcess;
    RefPtr<PendingActivity<PendingImageBitmap>> m_pendingActivity;
};

WTF_MAKE_TZONE_ALLOCATED_IMPL(PendingImageBitmap);

void ImageBitmap::createFromBuffer(ScriptExecutionContext& scriptExecutionContext, Ref<ArrayBuffer>&& arrayBuffer, String&& mimeType, long long expectedContentLength, const URL& sourceURL, ImageBitmapOptions&& options, std::optional<IntRect> rect, ImageBitmapCompletionHandler&& completionHandler)
{
    if (!arrayBuffer->byteLength()) {
        completionHandler(Exception { ExceptionCode::InvalidStateError, "Cannot create an ImageBitmap from an empty buffer"_s });
        return;
    }

    auto sharedBuffer = SharedBuffer::create(arrayBuffer->span());
    auto observer = ImageBitmapImageObserver::create(WTF::move(mimeType), expectedContentLength, sourceURL);
    auto image = BitmapImage::create(observer.ptr());
    auto result = image->setData(sharedBuffer.copyRef(), true);
    if (result != EncodedDataStatus::Complete || !image->hasSomethingToDraw()) {
        completionHandler(Exception { ExceptionCode::InvalidStateError, "Cannot decode the data in the argument to createImageBitmap"_s });
        return;
    }

    auto sourceRectangle = croppedSourceRectangleWithFormatting(roundedIntSize(image->size()), options, rect);
    if (sourceRectangle.hasException()) {
        completionHandler(sourceRectangle.releaseException());
        return;
    }

    auto outputSize = outputSizeForSourceRectangle(sourceRectangle.returnValue(), options);
    auto drawsHDRContent = image->hasHDRContent() ? DrawsHDRContent::Yes : DrawsHDRContent::No;

    auto orientation = image->orientation();
    if (orientation == ImageOrientation::Orientation::FromImage)
        orientation = ImageOrientation::Orientation::None;

    const bool originClean = true;
    const bool premultiplyAlpha = alphaPremultiplicationForPremultiplyAlpha(options.premultiplyAlpha) == AlphaPremultiplication::Premultiplied;
    auto sourceRect = sourceRectangle.releaseReturnValue();
    auto bufferAlphaFormat = AlphaPremultiplication::Unpremultiplied;
    RefPtr bitmapData = premultiplyAlpha ? nullptr : unpremultipliedImageBuffer(scriptExecutionContext, image, sourceRect, outputSize, options, drawsHDRContent);
    if (!bitmapData) {
        bufferAlphaFormat = AlphaPremultiplication::Premultiplied;
        bitmapData = createImageBuffer(scriptExecutionContext, outputSize, bufferRenderingMode(scriptExecutionContext), image->colorSpace(), 1, drawsHDRContent);
        if (!bitmapData) {
            completionHandler(Exception { ExceptionCode::InvalidStateError, "Cannot create an image buffer from the argument to createImageBitmap"_s });
            return;
        }
        FloatRect destRect(FloatPoint(), outputSize);
        ImageDrawDescriptor descriptor {
            ConcreteObjectSize::fixed(image->size()),
            interpolationQualityForResizeQuality(options.resizeQuality),
            options.resolvedImageOrientation(orientation),
            drawsHDRContent,
            scriptExecutionContext.settingsValues().hdrAcceleratedApplyGainMapEnabled ? AllowAcceleratedApplyGainMap::Yes : AllowAcceleratedApplyGainMap::No
        };
        image->draw(bitmapData->context(), descriptor, destRect, sourceRect);
    }

    auto imageBitmap = create(bitmapData.releaseNonNull(), originClean, premultiplyAlpha, false, bufferAlphaFormat);

    completionHandler(WTF::move(imageBitmap));
}

void ImageBitmap::createCompletionHandler(ScriptExecutionContext& scriptExecutionContext, Ref<Blob>&& blob, ImageBitmapOptions&& options, std::optional<IntRect> rect, ImageBitmapCompletionHandler&& completionHandler)
{
    // 2. Return a new promise, but continue running these steps in parallel.
    PendingImageBitmap::fetch(scriptExecutionContext, WTF::move(blob), WTF::move(options), WTF::move(rect), WTF::move(completionHandler));
}

void ImageBitmap::createCompletionHandler(ScriptExecutionContext& scriptExecutionContext, Ref<ImageData>&& imageData, ImageBitmapOptions&& options, std::optional<IntRect> rect, ImageBitmapCompletionHandler&& completionHandler)
{
    // 6.1. Let buffer be image's data attribute value's [[ViewedArrayBuffer]]
    //      internal slot.
    // 6.2. If IsDetachedBuffer(buffer) is true, then return p rejected with an
    //      "InvalidStateError" DOMException.
    if (imageData->data().isDetached()) {
        completionHandler(Exception { ExceptionCode::InvalidStateError, "ImageData's viewed buffer has been detached"_s });
        return;
    }

    // 6.3. Set imageBitmap's bitmap data to image's image data, cropped to the
    //      source rectangle with formatting.
    auto sourceRectangle = croppedSourceRectangleWithFormatting(imageData->size(), options, WTF::move(rect));
    if (sourceRectangle.hasException()) {
        completionHandler(sourceRectangle.releaseException());
        return;
    }

    auto outputSize = outputSizeForSourceRectangle(sourceRectangle.returnValue(), options);
    auto imageDataColorSpace = toColorSpace(imageData->colorSpace(), allowExtendedColorSpace(imageData.get()));
    const bool originClean = true;
    const auto alphaPremultiplication = alphaPremultiplicationForPremultiplyAlpha(options.premultiplyAlpha);
    const bool premultiplyAlpha = alphaPremultiplication == AlphaPremultiplication::Premultiplied;
    {
#if ENABLE(PIXEL_FORMAT_RGBA16F)
        auto srcPixelFormat = imageData->pixelFormat() == ImageDataPixelFormat::RgbaFloat16 ? PixelFormat::RGBA16F : PixelFormat::RGBA8;
#else
        auto srcPixelFormat = PixelFormat::RGBA8;
#endif
        PixelBufferFormat srcFormat { AlphaPremultiplication::Unpremultiplied, srcPixelFormat, imageDataColorSpace };
        Ref srcView = imageData->data().arrayBufferView();
        bool flipY = options.orientation == ImageBitmapOptions::Orientation::FlipY;
        if (RefPtr formatted = createFormattedPixelBuffer(srcView->span(), imageData->size(), srcFormat, sourceRectangle.returnValue(), outputSize, alphaPremultiplication, imageDataColorSpace, flipY)) {
            completionHandler(createWithCachedPixelData(scriptExecutionContext, formatted.releaseNonNull(), bufferRenderingMode(scriptExecutionContext), originClean, premultiplyAlpha, false, alphaPremultiplication));
            return;
        }
    }

    RefPtr bitmapData = createImageBuffer(scriptExecutionContext, outputSize, bufferRenderingMode(scriptExecutionContext), imageDataColorSpace);
    if (!bitmapData) {
        completionHandler(createBlankImageBuffer(scriptExecutionContext, originClean));
        return;
    }

    // If no cropping, resizing, flipping, etc. are needed, then simply use the
    // resulting ImageBuffer directly.
    if (sourceRectangle.returnValue().location().isZero() && sourceRectangle.returnValue().size() == imageData->size() && sourceRectangle.returnValue().size() == outputSize && options.orientation != ImageBitmapOptions::Orientation::FlipY) {
        bitmapData->putPixelBuffer(pixelBufferForImageData(imageData.get()).get(), sourceRectangle.releaseReturnValue(), { }, alphaPremultiplication);

        auto imageBitmap = create(bitmapData.releaseNonNull(), originClean, premultiplyAlpha, false, alphaPremultiplication);
        completionHandler(WTF::move(imageBitmap));
        return;
    }

    // 6.3. Set imageBitmap's bitmap data to image's image data, cropped to the
    //      source rectangle with formatting.
    RefPtr tempBitmapData = createImageBuffer(scriptExecutionContext, imageData->size(), bufferRenderingMode(scriptExecutionContext), imageDataColorSpace);
    if (!tempBitmapData) {
        completionHandler(createBlankImageBuffer(scriptExecutionContext, true));
        return;
    }
    tempBitmapData->putPixelBuffer(pixelBufferForImageData(imageData.get()).get(), IntRect(0, 0, imageData->width(), imageData->height()), { }, alphaPremultiplication);
    FloatRect destRect(FloatPoint(), outputSize);
    bitmapData->context().drawImageBuffer(*tempBitmapData, destRect, sourceRectangle.releaseReturnValue(), { interpolationQualityForResizeQuality(options.resizeQuality), options.resolvedImageOrientation(ImageOrientation::Orientation::None) });

    // 6.4.1. Resolve p with ImageBitmap.
    // The draw above resampled the bytes the temporary buffer was given, in whichever mode they were
    // given in: both buffers declare premultiplied alpha, so nothing converted them, and resampling
    // filters each channel on its own.
    Ref imageBitmap = create(bitmapData.releaseNonNull(), originClean, premultiplyAlpha, false, alphaPremultiplication);

    // The result is implicitly origin-clean, and alpha premultiplication has already been handled.
    completionHandler(WTF::move(imageBitmap));
}

ImageBitmap::ImageBitmap(Ref<ImageBuffer> bitmap, bool originClean, bool premultiplyAlpha, bool forciblyPremultiplyAlpha, AlphaPremultiplication bufferAlphaFormat)
    : m_bitmap(WTF::move(bitmap))
    , m_memoryCost(protect(m_bitmap)->memoryCost())
    , m_originClean(originClean)
    , m_premultiplyAlpha(premultiplyAlpha)
    , m_forciblyPremultiplyAlpha(forciblyPremultiplyAlpha)
    , m_bufferAlphaFormat(bufferAlphaFormat)
{
}

ImageBitmap::ImageBitmap(ScriptExecutionContext& scriptExecutionContext, Ref<ArrayPixelBuffer>&& cachedPixelData, RenderingMode renderingMode, bool originClean, bool premultiplyAlpha, bool forciblyPremultiplyAlpha, AlphaPremultiplication bufferAlphaFormat)
    : m_cachedPixelData(WTF::move(cachedPixelData))
    , m_scriptExecutionContext(scriptExecutionContext)
    , m_memoryCost(Ref { protect(m_cachedPixelData)->data() }->byteLength())
    , m_renderingMode(renderingMode)
    , m_originClean(originClean)
    , m_premultiplyAlpha(premultiplyAlpha)
    , m_forciblyPremultiplyAlpha(forciblyPremultiplyAlpha)
    , m_bufferAlphaFormat(bufferAlphaFormat)
{
}

ImageBitmap::~ImageBitmap() = default;

RefPtr<ImageBuffer> ImageBitmap::takeImageBuffer()
{
    RefPtr bitmap = buffer();
    m_memoryCost.store(0, std::memory_order_relaxed);
    m_cachedPixelData = nullptr;
    m_bitmap = nullptr;
    return bitmap;
}

unsigned ImageBitmap::width() const
{
    if (m_cachedPixelData)
        return m_cachedPixelData->size().width();
    return m_bitmap ? protect(m_bitmap)->truncatedLogicalSize().width() : 0;
}

unsigned ImageBitmap::height() const
{
    if (m_cachedPixelData)
        return m_cachedPixelData->size().height();
    return m_bitmap ? protect(m_bitmap)->truncatedLogicalSize().height() : 0;
}

size_t ImageBitmap::memoryCost() const
{
    return m_memoryCost.load(std::memory_order_relaxed);
}

} // namespace WebCore
