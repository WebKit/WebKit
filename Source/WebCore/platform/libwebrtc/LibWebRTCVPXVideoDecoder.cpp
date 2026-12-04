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
#include "LibWebRTCVPXVideoDecoder.h"

#if USE(LIBWEBRTC) && PLATFORM(COCOA)

#include "AV1Utilities.h"
#include "CMUtilities.h"
#include "CVUtilities.h"
#include "IOSurface.h"
#include "LibWebRTCDav1dDecoder.h"
#include "LibWebRTCRefWrappers.h"
#include "LibWebRTCVideoFrameUtilities.h"
#include "Logging.h"
#include "VP9Utilities.h"
#include "VP9UtilitiesCocoa.h"
#include "VideoFrameLibWebRTC.h"
#include <wtf/NeverDestroyed.h>
#include <wtf/TZoneMallocInlines.h>
#include <wtf/ThreadSafeRefCounted.h>
#include <wtf/WorkQueue.h>
#include <wtf/text/MakeString.h>

WTF_IGNORE_WARNINGS_IN_THIRD_PARTY_CODE_BEGIN

#include <webrtc/api/environment/environment_factory.h>
#include <webrtc/modules/video_coding/codecs/vp8/include/vp8.h>
#include <webrtc/modules/video_coding/codecs/vp9/include/vp9.h>
#include <webrtc/modules/video_coding/include/video_error_codes.h>
#include <webrtc/rtc_base/cpu_info.h>
#include <webrtc/webkit_sdk/WebKit/WebKitDecoder.h>

WTF_IGNORE_WARNINGS_IN_THIRD_PARTY_CODE_END

#include "CoreVideoSoftLink.h"

namespace WebCore {

WTF_MAKE_TZONE_ALLOCATED_IMPL(LibWebRTCVPXVideoDecoder);

class LibWebRTCVPXInternalVideoDecoder : public ThreadSafeRefCounted<LibWebRTCVPXInternalVideoDecoder> , public webrtc::DecodedImageCallback {
public:
    static Ref<LibWebRTCVPXInternalVideoDecoder> create(LibWebRTCVPXVideoDecoder::Type type, const VideoDecoder::Config& config, VideoDecoder::OutputCallback&& outputCallback) { return adoptRef(*new LibWebRTCVPXInternalVideoDecoder(type, config, WTF::move(outputCallback))); }
    ~LibWebRTCVPXInternalVideoDecoder() = default;

    Ref<VideoDecoder::DecodePromise> decode(VideoEncodedData&&);
    NODELETE void close() { m_isClosed = true; }
    void setColorSpaceOverride(const std::optional<PlatformVideoColorSpace>&);

    WorkQueue& queue() { return m_queue; }

private:
    LibWebRTCVPXInternalVideoDecoder(LibWebRTCVPXVideoDecoder::Type, const VideoDecoder::Config&, VideoDecoder::OutputCallback&&);
    NODELETE bool isVPx() const { return m_type == LibWebRTCVPXVideoDecoder::Type::VP8 || m_type == LibWebRTCVPXVideoDecoder::Type::VP9 || m_type == LibWebRTCVPXVideoDecoder::Type::VP9_P2; }
    int32_t Decoded(webrtc::VideoFrame&) final;
    CVPixelBufferPoolRef pixelBufferPool(size_t width, size_t height, OSType) WTF_REQUIRES_LOCK(m_pixelBufferPoolLock);
    CVPixelBufferRef createPixelBuffer(size_t width, size_t height, webrtc::BufferType, bool isFullRange, const std::optional<PlatformVideoColorSpace>&);

    const LibWebRTCVPXVideoDecoder::Type m_type;
    const bool m_useIOSurface { false };
    const bool m_isMirrored { false };
    const ProcessIdentity m_resourceOwner;
    const VideoFrame::Rotation m_rotation;
    const Ref<WorkQueue> m_queue;

    const UniqueRef<webrtc::VideoDecoder> m_internalDecoder WTF_GUARDED_BY_CAPABILITY(m_queue.get());
    std::optional<PlatformVideoColorSpace> m_colorSpace WTF_GUARDED_BY_CAPABILITY(m_queue.get());
    RefPtr<VideoInfo> m_videoInfo WTF_GUARDED_BY_CAPABILITY(m_queue.get());
    bool m_hasUnsupportedOutput WTF_GUARDED_BY_CAPABILITY(m_queue.get()) { false };

    RetainPtr<CVPixelBufferPoolRef> m_pixelBufferPool WTF_GUARDED_BY_LOCK(m_pixelBufferPoolLock);
    Lock m_pixelBufferPoolLock;
    size_t m_pixelBufferPoolWidth WTF_GUARDED_BY_LOCK(m_pixelBufferPoolLock) { 0 };
    size_t m_pixelBufferPoolHeight WTF_GUARDED_BY_LOCK(m_pixelBufferPoolLock) { 0 };
    OSType m_pixelBufferPoolType WTF_GUARDED_BY_LOCK(m_pixelBufferPoolLock);

    VideoDecoder::OutputCallback m_outputCallback;
    int64_t m_timestamp { 0 };
    std::optional<uint64_t> m_duration;
    std::atomic<bool> m_isClosed { false };
};

void LibWebRTCVPXVideoDecoder::create(Type type, const Config& config, CreateCallback&& callback, OutputCallback&& outputCallback)
{
    Ref<VideoDecoder> decoder = adoptRef(*new LibWebRTCVPXVideoDecoder(type, config, WTF::move(outputCallback)));
    callback(WTF::move(decoder));
}

LibWebRTCVPXVideoDecoder::LibWebRTCVPXVideoDecoder(Type type, const Config& config, OutputCallback&& outputCallback)
    : m_internalDecoder(LibWebRTCVPXInternalVideoDecoder::create(type, config, WTF::move(outputCallback)))
    , m_queue(m_internalDecoder->queue())
{
}

LibWebRTCVPXVideoDecoder::~LibWebRTCVPXVideoDecoder() = default;

Ref<VideoDecoder::DecodePromise> LibWebRTCVPXVideoDecoder::decode(VideoEncodedData&& frame)
{
    if (m_queue->isCurrent())
        return m_internalDecoder->decode(WTF::move(frame));

    return invokeAsync(m_queue, [frame = WTF::move(frame).isolatedCopy(), decoder = m_internalDecoder] mutable {
        return decoder->decode(WTF::move(frame));
    });
}

Ref<GenericPromise> LibWebRTCVPXVideoDecoder::flush()
{
    if (m_queue->isCurrent())
        return GenericPromise::createAndResolve();

    return invokeAsync(m_queue, [] { });
}

void LibWebRTCVPXVideoDecoder::reset()
{
    m_internalDecoder->close();
}

void LibWebRTCVPXVideoDecoder::close()
{
    m_internalDecoder->close();
}

void LibWebRTCVPXVideoDecoder::setColorSpaceOverride(const std::optional<PlatformVideoColorSpace>& colorSpace)
{
    if (m_queue->isCurrent()) {
        m_internalDecoder->setColorSpaceOverride(colorSpace);
        return;
    }

    m_queue->dispatch([colorSpace, decoder = m_internalDecoder] {
        decoder->setColorSpaceOverride(colorSpace);
    });
}

void LibWebRTCVPXInternalVideoDecoder::setColorSpaceOverride(const std::optional<PlatformVideoColorSpace>& colorSpace)
{
    assertIsCurrent(m_queue.get());
    m_colorSpace = colorSpace;
}


Ref<VideoDecoder::DecodePromise> LibWebRTCVPXInternalVideoDecoder::decode(VideoEncodedData&& frame)
{
    assertIsCurrent(m_queue.get());

    m_timestamp = frame.timestamp;
    m_duration = frame.duration;

    Ref frameData = WTF::move(frame.data);
    auto data = frameData->span();

    if (isVPx()) {
        if (auto record = vpCodecConfigurationRecordFromVPXByteStream(m_type == LibWebRTCVPXVideoDecoder::Type::VP8 ? VPXCodec::Vp8 : VPXCodec::Vp9, data)) {
            if (record->bitDepth > 10)
                return VideoDecoder::DecodePromise::createAndReject("VPx decoding of 12-bit content is not supported"_s);
            m_videoInfo = createVideoInfoFromVPCodecConfigurationRecord(*record);
        }
    } else if (RefPtr videoInfo = createVideoInfoFromAV1Stream(data))
        m_videoInfo = WTF::move(videoInfo);

    webrtc::EncodedImage image;
    image.SetEncodedData(webrtc::WebKitEncodedImageBufferWrapper::create(const_cast<uint8_t*>(data.data()), data.size()));
    image._frameType = frame.isKeyFrame ? webrtc::VideoFrameType::kVideoFrameKey : webrtc::VideoFrameType::kVideoFrameDelta;

    m_hasUnsupportedOutput = false;
    auto error = m_internalDecoder->Decode(image, false, 0);

    // WEBRTC_VIDEO_CODEC_NO_OUTPUT is returned for frames that are decoded but not shown, such as VP8 alternate reference frames.
    if (error && error != WEBRTC_VIDEO_CODEC_NO_OUTPUT)
        return VideoDecoder::DecodePromise::createAndReject(makeString("VPx decoding failed with error "_s, error));

    if (m_hasUnsupportedOutput)
        return VideoDecoder::DecodePromise::createAndReject("VPx decoding produced an unsupported pixel format"_s);

    return VideoDecoder::DecodePromise::createAndResolve();
}

static UniqueRef<webrtc::VideoDecoder> createInternalDecoder(LibWebRTCVPXVideoDecoder::Type type)
{
    switch (type) {
    case LibWebRTCVPXVideoDecoder::Type::VP8:
        return makeUniqueRefFromNonNullUniquePtr(webrtc::CreateVp8Decoder(webrtc::EnvironmentFactory().Create()));
    case LibWebRTCVPXVideoDecoder::Type::VP9:
        return makeUniqueRefFromNonNullUniquePtr(webrtc::VP9Decoder::Create());
    case LibWebRTCVPXVideoDecoder::Type::VP9_P2:
        return makeUniqueRefFromNonNullUniquePtr(webrtc::VP9Decoder::Create());
#if ENABLE(AV1)
    case LibWebRTCVPXVideoDecoder::Type::AV1:
        return createLibWebRTCDav1dDecoder();
#endif
    }
}

static RefPtr<VideoInfo> createVideoInfo(LibWebRTCVPXVideoDecoder::Type type, const VideoDecoder::Config& config)
{
    bool isVPx = type == LibWebRTCVPXVideoDecoder::Type::VP8 || type == LibWebRTCVPXVideoDecoder::Type::VP9 || type == LibWebRTCVPXVideoDecoder::Type::VP9_P2;
    if (!isVPx)
        return nullptr;
    if (auto record = createVPCodecConfigurationRecordFromVPCC(config.description))
        return createVideoInfoFromVPCodecConfigurationRecord(*record);
    return nullptr;
}

LibWebRTCVPXInternalVideoDecoder::LibWebRTCVPXInternalVideoDecoder(LibWebRTCVPXVideoDecoder::Type type, const VideoDecoder::Config& config, VideoDecoder::OutputCallback&& outputCallback)
    : m_type(type)
    , m_useIOSurface(config.pixelBuffer == VideoDecoder::HardwareBuffer::Yes)
    , m_isMirrored(config.isMirrored)
    , m_resourceOwner(config.resourceOwner)
    , m_rotation(config.rotation)
    , m_queue(config.preferredQueue ? Ref { *config.preferredQueue } : WorkQueue::create("VPx VideoDecoder Queue"_s))
    , m_internalDecoder(createInternalDecoder(type))
    , m_colorSpace(config.colorSpace)
    , m_videoInfo(createVideoInfo(type, config))
    , m_outputCallback(WTF::move(outputCallback))
{
    m_internalDecoder->RegisterDecodeCompleteCallback(this);
    webrtc::VideoDecoder::Settings settings;
    settings.set_number_of_cores(webrtc::cpu_info::DetectNumberOfCores());
    m_internalDecoder->Configure(settings);
}

CVPixelBufferPoolRef LibWebRTCVPXInternalVideoDecoder::pixelBufferPool(size_t width, size_t height, OSType type)
{
    if (!m_pixelBufferPool || m_pixelBufferPoolWidth != width || m_pixelBufferPoolHeight != height || m_pixelBufferPoolType != type) {
        auto result = createCVPixelBufferPool(width, height, type, 0u, false, m_useIOSurface);
        if (!result) {
            RELEASE_LOG_ERROR(Media, "LibWebRTCVPXInternalVideoDecoder failed creating buffer pool with error %d", result.error());
            return nullptr;
        }

        m_pixelBufferPool = WTF::move(*result);
        m_pixelBufferPoolWidth = width;
        m_pixelBufferPoolHeight = height;
        m_pixelBufferPoolType = type;
    }
    return m_pixelBufferPool.get();
}

CVPixelBufferRef LibWebRTCVPXInternalVideoDecoder::createPixelBuffer(size_t width, size_t height, webrtc::BufferType bufferType, bool isFullRange, const std::optional<PlatformVideoColorSpace>& colorSpace)
{
    OSType pixelBufferType;

    switch (bufferType) {
    case webrtc::BufferType::I420:
        pixelBufferType = isFullRange ? kCVPixelFormatType_420YpCbCr8BiPlanarFullRange : kCVPixelFormatType_420YpCbCr8BiPlanarVideoRange;
        break;
    case webrtc::BufferType::I422:
        pixelBufferType = isFullRange ? kCVPixelFormatType_422YpCbCr8BiPlanarFullRange : kCVPixelFormatType_422YpCbCr8BiPlanarVideoRange;
        break;
    case webrtc::BufferType::I010:
        pixelBufferType = isFullRange ? kCVPixelFormatType_420YpCbCr10BiPlanarFullRange : kCVPixelFormatType_420YpCbCr10BiPlanarVideoRange;
        break;
    case webrtc::BufferType::I210:
        pixelBufferType = isFullRange ? kCVPixelFormatType_422YpCbCr10BiPlanarFullRange : kCVPixelFormatType_422YpCbCr10BiPlanarVideoRange;
        break;
    default:
        return nullptr;
    }

    CVPixelBufferRef pixelBuffer = nullptr;
    CVReturn status = kCVReturnError;

    {
        Locker locker(m_pixelBufferPoolLock);
        if (RetainPtr bufferPool = pixelBufferPool(width, height, pixelBufferType))
            status = CVPixelBufferPoolCreatePixelBuffer(nullptr, bufferPool.get(), &pixelBuffer);
    }

    if (status || !pixelBuffer) {
        RELEASE_LOG_ERROR(Media, "Failed creating a pixel buffer for converting a VPX frame with error %d", status);
        return nullptr;
    }

    if (m_resourceOwner) {
        if (RetainPtr surface = CVPixelBufferGetIOSurface(pixelBuffer))
            IOSurface::setOwnershipIdentity(surface, m_resourceOwner);
    }

    if (colorSpace)
        attachColorSpaceToPixelBuffer(*colorSpace, pixelBuffer);

    return pixelBuffer;
}

int32_t LibWebRTCVPXInternalVideoDecoder::Decoded(webrtc::VideoFrame& frame)
{
    assertIsCurrent(m_queue.get());

    if (m_isClosed)
        return 0;

    auto colorSpace = m_videoInfo ? std::optional { m_videoInfo->colorSpace() } : colorSpaceFromLibWebRTCVideoFrame(frame);
    if (m_colorSpace) {
        if (!colorSpace)
            colorSpace = m_colorSpace;
        else
            overrideVideoColorSpaceAsNeeded(*colorSpace, m_colorSpace);
    }
    bool isFullRange = colorSpace && colorSpace->fullRange.value_or(false);

    auto videoFrame = VideoFrameLibWebRTC::create({ }, m_isMirrored, m_rotation, std::optional { colorSpace }, toRef(frame.video_frame_buffer()), [protectedThis = Ref { *this }, colorSpace, isFullRange](auto& buffer) {
        return adoptCF(webrtc::createPixelBufferFromFrameBuffer(buffer, [protectedThis, colorSpace, isFullRange](size_t width, size_t height, webrtc::BufferType bufferType) -> CVPixelBufferRef {
            return protectedThis->createPixelBuffer(width, height, bufferType, isFullRange, colorSpace);
        }));
    });

    if (!videoFrame) {
        RELEASE_LOG_ERROR(Media, "LibWebRTCVPXInternalVideoDecoder::Decoded failed to decode image");
        m_hasUnsupportedOutput = true;
        return 0;
    }

    m_outputCallback(VideoDecoder::DecodedFrame { videoFrame.releaseNonNull(), m_timestamp, m_duration });
    return 0;
}

}

#endif // USE(LIBWEBRTC)
