/*
 * Copyright (C) 2022 Apple Inc. All rights reserved.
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
#include "WebCodecsVideoFrame.h"

#if ENABLE(WEB_CODECS)

#include "CSSStyleImageValue.h"
#include "CanvasImageSource+OriginClean.h"
#include "CanvasImageSource+Usability.h"
#include "ContextDestructionObserverInlines.h"
#include "DOMRectReadOnly.h"
#include "DrawableImage.h"
#include "ExceptionOr.h"
#include "GraphicsContext.h"
#include "HTMLCanvasElement.h"
#include "HTMLImageElement.h"
#include "HTMLVideoElement.h"
#include "Image.h"
#include "ImageBitmap.h"
#include "ImageBuffer.h"
#include "ImageOrientation.h"
#include "JSDOMConvertDictionary.h"
#include "JSDOMConvertSequences.h"
#include "JSDOMPromiseDeferred.h"
#include "JSPlaneLayout.h"
#include "NativeImage.h"
#include "ObjectSizeNegotiation.h"
#include "OffscreenCanvas.h"
#include "PixelBuffer.h"
#include "SVGImageElement.h"
#include "SecurityOrigin.h"
#include "Settings.h"
#include "VideoColorSpace.h"
#include "VideoFrameImageSizing.h"
#include "WebCodecsBufferTransfer.h"
#include "WebCodecsVideoFrameAlgorithms.h"
#include <JavaScriptCore/ConsoleTypes.h>
#include <wtf/Borrow.h>
#include <wtf/Seconds.h>
#include <wtf/text/MakeString.h>

#if PLATFORM(COCOA)
#include "VideoFrameCV.h"
#endif

#if USE(GSTREAMER)
#include "VideoFrameGStreamer.h"
#endif

namespace WebCore {

NODELETE static MediaTime timestampToMediaTime(int64_t timestamp)
{
    return MediaTime::createWithDouble(Seconds::fromMicroseconds(timestamp).value());
}

NODELETE static int64_t mediaTimeToTimestamp(MediaTime mediaTime)
{
    return Seconds(mediaTime.toDouble()).microseconds();
}

WebCodecsVideoFrame::WebCodecsVideoFrame(ScriptExecutionContext& context)
    : ContextDestructionObserver(&context)
{
}

WebCodecsVideoFrame::WebCodecsVideoFrame(ScriptExecutionContext& context, WebCodecsVideoFrameData&& data)
    : ContextDestructionObserver(&context)
    , m_data(WTF::move(data))
{
}

WebCodecsVideoFrame::~WebCodecsVideoFrame()
{
    if (m_isDetached)
        return;
    if (RefPtr context = scriptExecutionContext()) {
        context->postTask([](auto& context) {
            context.addConsoleMessage(MessageSource::Media, MessageLevel::Warning, "A VideoFrame was destroyed without having been closed explicitly"_s);
        });
    }
}

// https://w3c.github.io/webcodecs/#dom-videoframe-videoframe
ExceptionOr<Ref<WebCodecsVideoFrame>> WebCodecsVideoFrame::create(ScriptExecutionContext& context, CanvasImageSource&& source, Init&& init)
{
    return WTF::switchOn(WTF::move(source), [&](auto&& image) -> ExceptionOr<Ref<WebCodecsVideoFrame>> {
        // 1. Check the usability of the image argument. If this throws an exception or returns
        //    bad, then throw an InvalidStateError DOMException.
        if (!isUsable(image.get()))
            return Exception { ExceptionCode::InvalidStateError, "Image is not usable"_s };

        // 2. If image is not origin-clean, then throw a SecurityError DOMException.
        if (!isOriginClean(image.get(), *protect(context.securityOrigin())))
            return Exception { ExceptionCode::SecurityError, "Image is not origin-clean"_s };

        // 3. Let frame be a new VideoFrame.
        // 4. Switch on image:
        return create(context, WTF::move(image), WTF::move(init));
    });
}

ExceptionOr<Ref<WebCodecsVideoFrame>> WebCodecsVideoFrame::createFromImageElement(ScriptExecutionContext& context, auto& image, Init&& init)
{
    // 1. If timestamp does not exist in init, throw a TypeError.
    if (!init.timestamp)
        return Exception { ExceptionCode::TypeError, "timestamp is not provided"_s };

    // The resource is read in the orientation the element gives it, so baseRotation and
    // baseFlip below are always 0 and false.
    auto drawableImage = image.drawableImageForSourceImage(VideoFrameImageSizing { });
    if (!drawableImage)
        return Exception { ExceptionCode::InvalidStateError, "Image has no data"_s };
    Ref sourceImage = drawableImage->image;
    auto naturalDimensions = sourceImage->naturalDimensions(drawableImage->descriptor.orientation);

    // 2. If image's media data has no natural dimensions (e.g., it's a vector graphic with no
    //    specified content size), then throw an InvalidStateError DOMException.
    if (!naturalDimensions.width || !naturalDimensions.height)
        return Exception { ExceptionCode::InvalidStateError, "Image has no natural dimensions"_s };

    // 3. Let resource be a new media resource containing a copy of image's media data. If this
    //    is an animated image, image's bitmap data MUST only be taken from the default image of
    //    the animation (the one that the format defines is to be used when animation is not
    //    supported or is disabled), or, if there is no such image, the first frame of the
    //    animation.
    // 4. Let codedWidth and codedHeight be the width and height of resource.
    RefPtr resource = sourceImage->currentPreTransformedNativeImage(drawableImage->descriptor);
    if (!resource)
        return Exception { ExceptionCode::InvalidStateError, "Image has no video frame"_s };

    // 5. Let baseRotation and baseFlip describe the rotation and flip of image relative to
    //    resource.
    // 6. Let defaultDisplayWidth and defaultDisplayHeight be the natural width and natural
    //    height of image.
    auto defaultDisplaySize = VideoFrameImageSizing { image.currentPixelDensity() }.resolve(naturalDimensions).size();

    // 7. Run the Initialize Frame With Resource algorithm with init, frame, resource,
    //    codedWidth, codedHeight, baseRotation, baseFlip, defaultDisplayWidth, and
    //    defaultDisplayHeight.
    return initializeFrameWithResourceAndSize(context, resource.releaseNonNull(), WTF::move(init), flooredIntSize(defaultDisplaySize));
}

ExceptionOr<Ref<WebCodecsVideoFrame>> WebCodecsVideoFrame::create(ScriptExecutionContext& context, Ref<HTMLImageElement>&& image, Init&& init)
{
    return createFromImageElement(context, image.get(), WTF::move(init));
}

ExceptionOr<Ref<WebCodecsVideoFrame>> WebCodecsVideoFrame::create(ScriptExecutionContext& context, Ref<SVGImageElement>&& image, Init&& init)
{
    return createFromImageElement(context, image.get(), WTF::move(init));
}

#if ENABLE(VIDEO)
ExceptionOr<Ref<WebCodecsVideoFrame>> WebCodecsVideoFrame::create(ScriptExecutionContext& context, Ref<HTMLVideoElement>&& image, Init&& init)
{
    // 1. If image's networkState attribute is NETWORK_EMPTY, then throw an InvalidStateError
    //    DOMException.
    if (image->networkState() == HTMLMediaElement::NETWORK_EMPTY)
        return Exception { ExceptionCode::InvalidStateError, "Video element has no data"_s };

    // 2. Let currentPlaybackFrame be the VideoFrame at the current playback position.
    RefPtr currentPlaybackFrame = image->player() ? protect(image->player())->videoFrameForCurrentTime() : nullptr;
    if (!currentPlaybackFrame)
        return Exception { ExceptionCode::InvalidStateError, "Video element has no video frame"_s };

    // 3. If metadata does not exist in init, assign currentPlaybackFrame.[[metadata]] to it.
    // FIXME: VideoFrameInit's metadata is not supported.

    // 4. Run the Initialize Frame From Other Frame algorithm with init, frame, and
    //    currentPlaybackFrame.
    return initializeFrameFromOtherFrame(context, currentPlaybackFrame.releaseNonNull(), WTF::move(init), VideoFrame::ShouldClone::Yes);
}
#endif

ExceptionOr<Ref<WebCodecsVideoFrame>> WebCodecsVideoFrame::create(ScriptExecutionContext& context, Ref<HTMLCanvasElement>&& image, Init&& init)
{
    // 1. If timestamp does not exist in init, throw a TypeError.
    if (!init.timestamp)
        return Exception { ExceptionCode::TypeError, "timestamp is not provided"_s };

    // 2. Let resource be a new media resource containing a copy of image's bitmap data.
    RefPtr resource = image->toVideoFrame();
    if (!resource)
        return Exception { ExceptionCode::InvalidStateError, "Canvas has no frame"_s };

    // 3. Let width be image.width and height be image.height.
    // 4. Run the Initialize Frame With Resource algorithm with init, frame, resource, width,
    //    height, 0, false, width, and height.
    return initializeFrameFromOtherFrame(context, resource.releaseNonNull(), WTF::move(init), VideoFrame::ShouldClone::Yes);
}

#if ENABLE(OFFSCREEN_CANVAS)
ExceptionOr<Ref<WebCodecsVideoFrame>> WebCodecsVideoFrame::create(ScriptExecutionContext& context, Ref<OffscreenCanvas>&& image, Init&& init)
{
    // 1. If timestamp does not exist in init, throw a TypeError.
    if (!init.timestamp)
        return Exception { ExceptionCode::TypeError, "timestamp is not provided"_s };

    // 2. Let resource be a new media resource containing a copy of image's bitmap data.
    RefPtr resource = image->toVideoFrame();
    if (!resource)
        return Exception { ExceptionCode::InvalidStateError, "Canvas has no frame"_s };

    // 3. Let width be image.width and height be image.height.
    // 4. Run the Initialize Frame With Resource algorithm with init, frame, resource, width,
    //    height, 0, false, width, and height.
    return initializeFrameFromOtherFrame(context, resource.releaseNonNull(), WTF::move(init), VideoFrame::ShouldClone::Yes);
}
#endif

ExceptionOr<Ref<WebCodecsVideoFrame>> WebCodecsVideoFrame::create(ScriptExecutionContext& context, Ref<ImageBitmap>&& image, Init&& init)
{
    // 1. If timestamp does not exist in init, throw a TypeError.
    if (!init.timestamp)
        return Exception { ExceptionCode::TypeError, "timestamp is not provided"_s };

    // 2. Let resource be a new media resource containing a copy of image's bitmap data.
    RefPtr resource = image->buffer();
    if (!resource)
        return Exception { ExceptionCode::InvalidStateError, "Input image has no image buffer"_s };

    // 3. Let width be image.width and height be image.height.
    // 4. Run the Initialize Frame With Resource algorithm with init, frame, resource, width,
    //    height, 0, false, width, and height.
    return create(context, *resource, { static_cast<int>(image->width()), static_cast<int>(image->height()) }, WTF::move(init));
}

ExceptionOr<Ref<WebCodecsVideoFrame>> WebCodecsVideoFrame::create(ScriptExecutionContext& context, Ref<WebCodecsVideoFrame>&& image, Init&& init)
{
    // 1. Run the Initialize Frame From Other Frame algorithm with init, frame, and image.
    return initializeFrameFromOtherFrame(context, WTF::move(image), WTF::move(init), VideoFrame::ShouldClone::Yes);
}

ExceptionOr<Ref<WebCodecsVideoFrame>> WebCodecsVideoFrame::create(ScriptExecutionContext&, Ref<CSSStyleImageValue>&&, Init&&)
{
    // A CSSImageValue has already been rejected as not origin-clean.
    ASSERT_NOT_REACHED();
    return Exception { ExceptionCode::SecurityError, "Image is not origin-clean"_s };
}

ExceptionOr<Ref<WebCodecsVideoFrame>> WebCodecsVideoFrame::create(ScriptExecutionContext& context, ImageBuffer& buffer, IntSize size, WebCodecsVideoFrame::Init&& init)
{
    PixelBufferFormat format { AlphaPremultiplication::Unpremultiplied, PixelFormat::BGRA8, ColorSpace::SRGB() };
    IntRect region { IntPoint::zero(), size };

    auto pixelBuffer = buffer.getPixelBuffer(format, region);
    if (!pixelBuffer)
        return Exception { ExceptionCode::InvalidStateError,  "Buffer has no frame"_s };

    auto videoFrame = VideoFrame::createFromPixelBuffer(pixelBuffer.releaseNonNull(), {
        .presentationTime = init.timestamp ? timestampToMediaTime(*init.timestamp) : MediaTime { },
        .colorSpace = {
            .primaries = PlatformVideoColorPrimaries::Bt709,
            .transfer = PlatformVideoTransferCharacteristics::Iec6196621,
            .matrix = PlatformVideoMatrixCoefficients::Rgb,
            .fullRange = true
        }
    });

    if (!videoFrame)
        return Exception { ExceptionCode::InvalidStateError,  "Unable to create frame from buffer"_s };

    return WebCodecsVideoFrame::initializeFrameFromOtherFrame(context, videoFrame.releaseNonNull(), WTF::move(init), VideoFrame::ShouldClone::Yes);
}

// https://w3c.github.io/webcodecs/#dom-videoframe-videoframe-data-init
ExceptionOr<Ref<WebCodecsVideoFrame>> WebCodecsVideoFrame::create(ScriptExecutionContext& context, BufferSource&& data, BufferInit&& init)
{
    ASSERT(init.format);
    auto pixelFormat = init.format.value_or(VideoPixelFormat::I420);

    if (isHighBitDepthVideoPixelFormat(pixelFormat) && !context.settingsValues().webCodecsHighBitDepthEnabled)
        return Exception { ExceptionCode::TypeError, "VideoPixelFormat is not valid"_s };

    WebCodecsTransferList transferList { WTF::move(init.transfer) };
    if (auto result = transferList.validate(); result.hasException())
        return result.releaseException();

    if (!isValidVideoFrameBufferInit(init))
        return Exception { ExceptionCode::TypeError, "buffer init is not valid"_s };

    DOMRectInit defaultRect { 0, 0, static_cast<double>(init.codedWidth), static_cast<double>(init.codedHeight) };
    auto parsedRectOrExtension = parseVisibleRect(defaultRect, init.visibleRect, init.codedWidth, init.codedHeight, pixelFormat);
    if (parsedRectOrExtension.hasException())
        return parsedRectOrExtension.releaseException();

    auto parsedRect = parsedRectOrExtension.releaseReturnValue();
    auto layoutOrException = computeLayoutAndAllocationSize(defaultRect, init.layout, pixelFormat);
    if (layoutOrException.hasException())
        return layoutOrException.releaseException();

    auto layout = layoutOrException.releaseReturnValue();
    if (data.byteLength() < layout.allocationSize)
        return Exception { ExceptionCode::TypeError, makeString("Data is too small "_s, data.byteLength(), " / "_s, layout.allocationSize) };

    auto colorSpace = videoFramePickColorSpace(init.colorSpace, pixelFormat);
    auto rotation = parseVideoFrameRotation(init.rotation);
    VideoFrame::Init videoFrameInit {
        .presentationTime = timestampToMediaTime(init.timestamp),
        .rotation = rotation,
        .isMirrored = init.flip,
        .colorSpace = WTF::move(colorSpace)
    };
    RefPtr<VideoFrame> videoFrame;
    switch (pixelFormat) {
    case VideoPixelFormat::NV12:
        videoFrame = VideoFrame::createNV12(data.span(), parsedRect.width, parsedRect.height, borrow(layout.computedLayouts)[0], borrow(layout.computedLayouts)[1], WTF::move(videoFrameInit));
        break;
    case VideoPixelFormat::RGBA:
        videoFrame = VideoFrame::createRGBA(data.span(), parsedRect.width, parsedRect.height, borrow(layout.computedLayouts)[0], WTF::move(videoFrameInit));
        break;
    case VideoPixelFormat::RGBX:
        videoFrame = VideoFrame::createRGBX(data.span(), parsedRect.width, parsedRect.height, borrow(layout.computedLayouts)[0], WTF::move(videoFrameInit));
        break;
    case VideoPixelFormat::BGRA:
        videoFrame = VideoFrame::createBGRA(data.span(), parsedRect.width, parsedRect.height, borrow(layout.computedLayouts)[0], WTF::move(videoFrameInit));
        break;
    case VideoPixelFormat::BGRX:
        videoFrame = VideoFrame::createBGRX(data.span(), parsedRect.width, parsedRect.height, borrow(layout.computedLayouts)[0], WTF::move(videoFrameInit));
        break;
    case VideoPixelFormat::I420:
        videoFrame = VideoFrame::createI420(data.span(), parsedRect.width, parsedRect.height, borrow(layout.computedLayouts)[0], borrow(layout.computedLayouts)[1], borrow(layout.computedLayouts)[2], WTF::move(videoFrameInit));
        break;
    case VideoPixelFormat::I420A:
        videoFrame = VideoFrame::createI420A(data.span(), parsedRect.width, parsedRect.height, borrow(layout.computedLayouts)[0], borrow(layout.computedLayouts)[1], borrow(layout.computedLayouts)[2], borrow(layout.computedLayouts)[3], WTF::move(videoFrameInit));
        break;
    case VideoPixelFormat::I420P10:
    case VideoPixelFormat::I420P12:
    case VideoPixelFormat::I422:
    case VideoPixelFormat::I422P10:
    case VideoPixelFormat::I422P12:
    case VideoPixelFormat::I444:
    case VideoPixelFormat::I444P10:
    case VideoPixelFormat::I444P12:
        videoFrame = VideoFrame::createPlanarYUV(pixelFormat, data.span(), parsedRect.width, parsedRect.height, borrow(layout.computedLayouts)->span().first<3>(), WTF::move(videoFrameInit));
        break;
    case VideoPixelFormat::I420AP10:
    case VideoPixelFormat::I420AP12:
    case VideoPixelFormat::I422A:
    case VideoPixelFormat::I422AP10:
    case VideoPixelFormat::I422AP12:
    case VideoPixelFormat::I444A:
    case VideoPixelFormat::I444AP10:
    case VideoPixelFormat::I444AP12:
        videoFrame = VideoFrame::createPlanarYUV(pixelFormat, data.span(), parsedRect.width, parsedRect.height, borrow(layout.computedLayouts)->span().first<4>(), WTF::move(videoFrameInit));
        break;
    default:
        return Exception { ExceptionCode::NotSupportedError, "VideoPixelFormat is not supported"_s };
    }

    if (!videoFrame)
        return Exception { ExceptionCode::TypeError, "Unable to create internal resource from data"_s };

    transferList.detachAll(context.vm());

    // The default display size is the visible size, in the orientation of the rotated frame.
    if (is90DegreeRotation(rotation)) {
        if (!init.displayWidth && !init.displayHeight) {
            init.displayWidth = parsedRect.height;
            init.displayHeight = parsedRect.width;
        }
    }

    return WebCodecsVideoFrame::create(context, videoFrame.releaseNonNull(), WTF::move(init));
}

ExceptionOr<Ref<WebCodecsVideoFrame>> WebCodecsVideoFrame::create(ScriptExecutionContext& context, Ref<NativeImage>&& image, Init&& init)
{
    return initializeFrameWithResourceAndSize(context, WTF::move(image), WTF::move(init));
}

Ref<WebCodecsVideoFrame> WebCodecsVideoFrame::create(ScriptExecutionContext& context, Ref<VideoFrame>&& videoFrame, BufferInit&& init)
{
    ASSERT(isValidVideoFrameBufferInit(init));

    auto result = adoptRef(*new WebCodecsVideoFrame(context));
    result->m_data.internalFrame = WTF::move(videoFrame);
    result->m_data.format = init.format;

    result->m_data.codedWidth = protect(result->m_data.internalFrame)->presentationSize().width();
    result->m_data.codedHeight = protect(result->m_data.internalFrame)->presentationSize().height();

    result->m_data.visibleLeft = 0;
    result->m_data.visibleTop = 0;

    if (init.visibleRect) {
        result->m_data.visibleWidth = init.visibleRect->width;
        result->m_data.visibleHeight = init.visibleRect->height;
    } else {
        result->m_data.visibleWidth = result->m_data.codedWidth;
        result->m_data.visibleHeight = result->m_data.codedHeight;
    }

    result->m_data.displayWidth = init.displayWidth.value_or(result->m_data.visibleWidth);
    result->m_data.displayHeight = init.displayHeight.value_or(result->m_data.visibleHeight);

    result->m_data.duration = init.duration;
    result->m_data.internalFrame = protect(result->m_data.internalFrame)->updateTimestamp(timestampToMediaTime(init.timestamp), VideoFrame::ShouldClone::No);
    result->m_data.timestamp = init.timestamp;

    return result;
}

std::optional<VideoPixelFormat> WebCodecsVideoFrame::videoPixelFormatForContext(const ScriptExecutionContext& context, const VideoFrame& frame)
{
    auto format = convertVideoFramePixelFormat(frame.pixelFormat());
    if (format && isHighBitDepthVideoPixelFormat(*format) && !context.settingsValues().webCodecsHighBitDepthEnabled)
        return { };
    return format;
}

NODELETE static VideoPixelFormat computeVideoPixelFormat(VideoPixelFormat baseFormat, bool shouldDiscardAlpha)
{
    return shouldDiscardAlpha ? pixelFormatWithoutAlpha(baseFormat) : baseFormat;
}

// https://w3c.github.io/webcodecs/#videoframe-initialize-frame-from-other-frame
ExceptionOr<Ref<WebCodecsVideoFrame>> WebCodecsVideoFrame::initializeFrameFromOtherFrame(ScriptExecutionContext& context, Ref<WebCodecsVideoFrame>&& videoFrame, Init&& init, VideoFrame::ShouldClone shouldCloneIfUpdating)
{
    auto codedWidth = videoFrame->m_data.codedWidth;
    auto codedHeight = videoFrame->m_data.codedHeight;
    auto initialFormat = videoFrame->m_data.format.value_or(VideoPixelFormat::I420);
    auto format = computeVideoPixelFormat(initialFormat, init.alpha == WebCodecsAlphaOption::Discard);
    if (!validateVideoFrameInit(init, codedWidth, codedHeight, format))
        return Exception { ExceptionCode::TypeError,  "VideoFrameInit is not valid"_s };

    auto result = adoptRef(*new WebCodecsVideoFrame(context));
    result->m_data.internalFrame = videoFrame->m_data.internalFrame;
    if (videoFrame->m_data.format)
        result->m_data.format = format;

    result->m_data.codedWidth = videoFrame->m_data.codedWidth;
    result->m_data.codedHeight = videoFrame->m_data.codedHeight;

    auto baseRotation = context.settingsValues().webCodecsVideoFrameRotationEnabled ? videoFrame->m_data.internalFrame->rotation() : VideoFrameRotation::None;
    auto finalRotation = context.settingsValues().webCodecsVideoFrameRotationEnabled ? combineVideoFrameRotations(*protect(result->m_data.internalFrame), init.rotation) : VideoFrameRotation::None;
    initializeVisibleRectAndDisplaySize(result, init, baseRotation, finalRotation, DOMRectInit { static_cast<double>(videoFrame->m_data.visibleLeft), static_cast<double>(videoFrame->m_data.visibleTop), static_cast<double>(videoFrame->m_data.visibleWidth), static_cast<double>(videoFrame->m_data.visibleHeight) }, videoFrame->m_data.displayWidth, videoFrame->m_data.displayHeight);

    result->m_data.duration = init.duration ? init.duration : videoFrame->m_data.duration;
    if (init.timestamp)
        result->m_data.internalFrame = protect(result->m_data.internalFrame)->updateTimestamp(timestampToMediaTime(*init.timestamp), shouldCloneIfUpdating);
    bool isMirrored = result->m_data.internalFrame->isMirrored() != init.flip;
    if (baseRotation != finalRotation || init.flip)
        result->m_data.internalFrame = protect(result->m_data.internalFrame)->updateOrientation(finalRotation, isMirrored, shouldCloneIfUpdating);
    if (init.alpha == WebCodecsAlphaOption::Discard && format != initialFormat)
        result->m_data.internalFrame = protect(result->m_data.internalFrame)->updateShouldIgnoreAlpha(true, shouldCloneIfUpdating);
    result->m_data.timestamp = mediaTimeToTimestamp(result->m_data.internalFrame->presentationTime());

    return result;
}

ExceptionOr<Ref<WebCodecsVideoFrame>> WebCodecsVideoFrame::initializeFrameFromOtherFrame(ScriptExecutionContext& context, Ref<VideoFrame>&& internalVideoFrame, Init&& init, VideoFrame::ShouldClone shouldCloneIfUpdating)
{
    auto codedWidth = internalVideoFrame->presentationSize().width();
    auto codedHeight = internalVideoFrame->presentationSize().height();
    auto initialFormat = videoPixelFormatForContext(context, internalVideoFrame);
    auto format = initialFormat ? std::make_optional(computeVideoPixelFormat(*initialFormat, init.alpha == WebCodecsAlphaOption::Discard)) : std::nullopt;
    if (!validateVideoFrameInit(init, codedWidth, codedHeight, format.value_or(VideoPixelFormat::I420)))
        return Exception { ExceptionCode::TypeError,  "VideoFrameInit is not valid"_s };

    auto result = adoptRef(*new WebCodecsVideoFrame(context));
    result->m_data.internalFrame = WTF::move(internalVideoFrame);
    result->m_data.format = format;
    result->m_data.codedWidth = codedWidth;
    result->m_data.codedHeight = codedHeight;

    auto baseRotation = context.settingsValues().webCodecsVideoFrameRotationEnabled ? result->m_data.internalFrame->rotation() : VideoFrameRotation::None;
    auto finalRotation = context.settingsValues().webCodecsVideoFrameRotationEnabled ? combineVideoFrameRotations(*protect(result->m_data.internalFrame), init.rotation) : VideoFrameRotation::None;
    // We use a base rotation of none as we use coded width & height to compute the display size.
    initializeVisibleRectAndDisplaySize(result, init, VideoFrameRotation::None, finalRotation, DOMRectInit { 0, 0 , static_cast<double>(codedWidth), static_cast<double>(codedHeight) }, codedWidth, codedHeight);

    result->m_data.duration = init.duration;
    if (init.timestamp)
        result->m_data.internalFrame = protect(result->m_data.internalFrame)->updateTimestamp(timestampToMediaTime(*init.timestamp), shouldCloneIfUpdating);
    bool isMirrored = result->m_data.internalFrame->isMirrored() != init.flip;
    if (finalRotation != baseRotation || init.flip)
        result->m_data.internalFrame = protect(result->m_data.internalFrame)->updateOrientation(finalRotation, isMirrored, shouldCloneIfUpdating);
    if (init.alpha == WebCodecsAlphaOption::Discard && format != initialFormat)
        result->m_data.internalFrame = protect(result->m_data.internalFrame)->updateShouldIgnoreAlpha(true, shouldCloneIfUpdating);
    result->m_data.timestamp = mediaTimeToTimestamp(result->m_data.internalFrame->presentationTime());

    return result;
}

// https://w3c.github.io/webcodecs/#videoframe-initialize-frame-with-resource-and-size
ExceptionOr<Ref<WebCodecsVideoFrame>> WebCodecsVideoFrame::initializeFrameWithResourceAndSize(ScriptExecutionContext& context, Ref<NativeImage>&& image, Init&& init, std::optional<IntSize> defaultDisplaySize)
{
    auto internalVideoFrame = VideoFrame::fromNativeImage(image.get());
    if (!internalVideoFrame)
        return Exception { ExceptionCode::TypeError,  "image has no resource"_s };

    auto codedWidth = image->size().width();
    auto codedHeight = image->size().height();
    auto initialFormat = videoPixelFormatForContext(context, *internalVideoFrame);
    auto format = initialFormat ? std::make_optional(computeVideoPixelFormat(*initialFormat, init.alpha == WebCodecsAlphaOption::Discard)) : std::nullopt;
    if (!validateVideoFrameInit(init, codedWidth, codedHeight, format.value_or(VideoPixelFormat::I420)))
        return Exception { ExceptionCode::TypeError,  "VideoFrameInit is not valid"_s };

    auto result = adoptRef(*new WebCodecsVideoFrame(context));
    result->m_data.internalFrame = WTF::move(internalVideoFrame);
    result->m_data.format = format;
    result->m_data.codedWidth = codedWidth;
    result->m_data.codedHeight = codedHeight;

    auto displaySize = defaultDisplaySize.value_or(IntSize { static_cast<int>(codedWidth), static_cast<int>(codedHeight) });
    auto baseRotation = VideoFrameRotation::None;
    auto finalRotation = parseVideoFrameRotation(init.rotation);
    initializeVisibleRectAndDisplaySize(result, init, baseRotation, finalRotation, DOMRectInit { 0, 0 , static_cast<double>(result->m_data.codedWidth), static_cast<double>(result->m_data.codedHeight) }, displaySize.width(), displaySize.height());

    result->m_data.duration = init.duration;
    if (init.timestamp)
        result->m_data.internalFrame = protect(result->m_data.internalFrame)->updateTimestamp(timestampToMediaTime(*init.timestamp), VideoFrame::ShouldClone::No);
    bool isMirrored = result->m_data.internalFrame->isMirrored() != init.flip;
    if (finalRotation != baseRotation || init.flip)
        result->m_data.internalFrame = protect(result->m_data.internalFrame)->updateOrientation(finalRotation, isMirrored, VideoFrame::ShouldClone::No);
    if (init.alpha == WebCodecsAlphaOption::Discard && format != initialFormat)
        result->m_data.internalFrame = protect(result->m_data.internalFrame)->updateShouldIgnoreAlpha(true, VideoFrame::ShouldClone::No);
    result->m_data.timestamp = mediaTimeToTimestamp(result->m_data.internalFrame->presentationTime());

    return result;
}


ExceptionOr<size_t> WebCodecsVideoFrame::allocationSize(const CopyToOptions& options)
{
    auto layoutOrException = parseVideoFrameCopyToOptions(*this, options);
    if (layoutOrException.hasException())
        return layoutOrException.releaseException();

    return layoutOrException.returnValue().allocationSize;
}

void WebCodecsVideoFrame::copyTo(BufferSource&& source, CopyToOptions&& options, CopyToPromise&& promise)
{
    auto combinedLayoutOrException = parseVideoFrameCopyToOptions(*this, options);
    if (combinedLayoutOrException.hasException()) {
        promise.reject(combinedLayoutOrException.releaseException());
        return;
    }

    auto combinedLayout = combinedLayoutOrException.releaseReturnValue();
    if (source.byteLength() < combinedLayout.allocationSize) {
        promise.reject(Exception { ExceptionCode::TypeError,  "Buffer is too small"_s });
        return;
    }

    auto buffer = source.mutableSpan();
    protect(m_data.internalFrame)->copyTo(buffer, options.format ? *options.format : *m_data.format, toColorSpace(options.colorSpace.value_or(PredefinedColorSpace::SRGB)), WTF::move(combinedLayout.computedLayouts), [source = WTF::move(source), promise = WTF::move(promise)](auto planeLayouts) mutable {
        if (!planeLayouts) {
            promise.reject(Exception { ExceptionCode::TypeError,  "Unable to copy data"_s });
            return;
        }
        promise.resolve(WTF::move(*planeLayouts));
    });
}

ExceptionOr<Ref<WebCodecsVideoFrame>> WebCodecsVideoFrame::clone(ScriptExecutionContext& context)
{
    if (isDetached())
        return Exception { ExceptionCode::InvalidStateError,  "VideoFrame is detached"_s };

    auto clone = adoptRef(*new WebCodecsVideoFrame(context, WebCodecsVideoFrameData { m_data }));

    clone->m_colorSpace = colorSpace();
    clone->m_codedRect = codedRect();
    clone->m_visibleRect = visibleRect();
    clone->m_isDetached = m_isDetached;

    return clone;
}

// https://w3c.github.io/webcodecs/#close-videoframe
void WebCodecsVideoFrame::close()
{
    m_data.internalFrame = nullptr;

    m_isDetached = true;

    m_data.format = { };

    m_data.codedWidth = 0;
    m_data.codedHeight = 0;
    m_data.displayWidth = 0;
    m_data.displayHeight = 0;
    m_data.visibleWidth = 0;
    m_data.visibleHeight = 0;
    m_data.visibleLeft = 0;
    m_data.visibleTop = 0;

    m_codedRect = nullptr;
    m_visibleRect = nullptr;
}

DOMRectReadOnly* WebCodecsVideoFrame::codedRect() const
{
    if (m_isDetached)
        return nullptr;
    if (!m_codedRect)
        m_codedRect = DOMRectReadOnly::create(0, 0, m_data.codedWidth, m_data.codedHeight);

    return m_codedRect.get();
}

DOMRectReadOnly* WebCodecsVideoFrame::visibleRect() const
{
    if (m_isDetached)
        return nullptr;
    if (!m_visibleRect)
        m_visibleRect = DOMRectReadOnly::create(m_data.visibleLeft, m_data.visibleTop, m_data.visibleWidth, m_data.visibleHeight);

    return m_visibleRect.get();
}

RefPtr<VideoFrame> WebCodecsVideoFrame::internalFrameForRendering(ScriptExecutionContext& context) const
{
    RefPtr frame = m_data.internalFrame;
    if (!frame || context.settingsValues().webCodecsVideoFrameRotationEnabled)
        return frame;
    return frame->updateOrientation(VideoFrameRotation::None, false, VideoFrame::ShouldClone::Yes);
}

FloatRect WebCodecsVideoFrame::renderingRect(const VideoFrame& renderedFrame) const
{
    return renderingRect(renderedFrame, FloatSize(static_cast<float>(m_data.displayWidth), static_cast<float>(m_data.displayHeight)));
}

FloatRect WebCodecsVideoFrame::renderingRect(const VideoFrame& renderedFrame, FloatSize imageSize) const
{
    auto orientation = renderedFrame.orientation();
    FloatSize codedSize = renderedFrame.presentationSize();
    auto orientedSize = orientation.usesWidthAsHeight() ? codedSize.transposedSize() : codedSize;
    // Where the visible rectangle lands when the frame is drawn at its own size, oriented as drawNativeImage() does.
    FloatRect visibleRect { static_cast<float>(m_data.visibleLeft), static_cast<float>(m_data.visibleTop), static_cast<float>(m_data.visibleWidth), static_cast<float>(m_data.visibleHeight) };
    auto orientedVisibleRect = orientation.transformFromDefault(orientedSize).mapRect(visibleRect);
    if (orientedVisibleRect.isEmpty() || imageSize.isEmpty())
        return { { }, orientedSize };

    float scaleX = imageSize.width() / orientedVisibleRect.width();
    float scaleY = imageSize.height() / orientedVisibleRect.height();
    return { -orientedVisibleRect.x() * scaleX, -orientedVisibleRect.y() * scaleY, orientedSize.width() * scaleX, orientedSize.height() * scaleY };
}

bool WebCodecsVideoFrame::isVisibleRectWholeFrame() const
{
    return !m_data.visibleLeft && !m_data.visibleTop && m_data.visibleWidth == m_data.codedWidth && m_data.visibleHeight == m_data.codedHeight;
}

bool WebCodecsVideoFrame::isWholeCanvasImage() const
{
    RefPtr frame = m_data.internalFrame;
    if (!frame)
        return true;
    if (!isVisibleRectWholeFrame())
        return false;
    bool transposed = frame->has90DegreeRotation();
    return m_data.displayWidth == (transposed ? m_data.visibleHeight : m_data.visibleWidth)
        && m_data.displayHeight == (transposed ? m_data.visibleWidth : m_data.visibleHeight);
}

RefPtr<NativeImage> WebCodecsVideoFrame::createCanvasImage(ScriptExecutionContext& context) const
{
    RefPtr frame = internalFrameForRendering(context);
    if (!frame || !m_data.visibleWidth || !m_data.visibleHeight || !m_data.displayWidth || !m_data.displayHeight)
        return nullptr;

    // The visible rectangle is cut out at its own size first, so that scaling it to the display size cannot blend in
    // pixels from outside it.
    FloatSize visibleSize(static_cast<float>(m_data.visibleWidth), static_cast<float>(m_data.visibleHeight));
    if (frame->orientation().usesWidthAsHeight())
        visibleSize = visibleSize.transposedSize();
    RefPtr visibleImage = ImageBitmap::createImageBuffer(context, visibleSize, ColorSpace::SRGB());
    if (!visibleImage)
        return nullptr;
    visibleImage->context().drawVideoFrame(*frame, renderingRect(*frame, visibleSize), ShouldDiscardAlpha::No, { frame->orientation() });

    FloatSize displaySize(static_cast<float>(m_data.displayWidth), static_cast<float>(m_data.displayHeight));
    if (displaySize == visibleSize)
        return ImageBuffer::sinkIntoNativeImage(WTF::move(visibleImage));

    RefPtr displayImage = ImageBitmap::createImageBuffer(context, displaySize, ColorSpace::SRGB());
    if (!displayImage)
        return nullptr;
    displayImage->context().drawImageBuffer(*visibleImage, FloatRect { { }, displaySize });
    return ImageBuffer::sinkIntoNativeImage(WTF::move(displayImage));
}

RefPtr<VideoFrame> WebCodecsVideoFrame::internalFrameForVisibleRect() const
{
    if (!m_data.internalFrame || isVisibleRectWholeFrame())
        return m_data.internalFrame;

    RefPtr context = scriptExecutionContext();
    if (!context)
        return nullptr;

    RefPtr image = createCanvasImage(*context);
    if (!image)
        return nullptr;

    return VideoFrame::fromNativeImage(*image);
}

double WebCodecsVideoFrame::rotation() const
{
    return m_data.internalFrame ? static_cast<double>(m_data.internalFrame->rotation()) : 0;
}

bool WebCodecsVideoFrame::flip() const
{
    return m_data.internalFrame && m_data.internalFrame->isMirrored();
}

void WebCodecsVideoFrame::setDisplaySize(size_t width, size_t height)
{
    m_data.displayWidth = width;
    m_data.displayHeight = height;
}

void WebCodecsVideoFrame::setVisibleRect(const DOMRectInit& rect)
{
    m_data.visibleLeft = rect.x;
    m_data.visibleTop = rect.y;
    m_data.visibleWidth = rect.width;
    m_data.visibleHeight = rect.height;
}

VideoColorSpace& WebCodecsVideoFrame::colorSpace() const
{
    if (!m_colorSpace)
        m_colorSpace = m_data.internalFrame ? VideoColorSpace::create(m_data.internalFrame->colorSpace()) : VideoColorSpace::create();

    return *m_colorSpace.get();
}

} // namespace WebCore

#endif // ENABLE(WEB_CODECS)
