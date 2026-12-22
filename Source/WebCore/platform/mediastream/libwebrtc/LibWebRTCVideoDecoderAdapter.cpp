/*
 * Copyright (C) 2026 Apple Inc. All rights reserved.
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
#include "LibWebRTCVideoDecoderAdapter.h"

#if USE(LIBWEBRTC) && PLATFORM(COCOA)

#include "LibWebRTCColorSpaceUtilities.h"
#include "LibWebRTCVideoFrameUtilities.h"
#include "Logging.h"
#include "SharedBuffer.h"
#include "VideoDecoder.h"
#include "VideoFrameLibWebRTC.h"
#include <wtf/Deque.h>
#include <wtf/Lock.h>
#include <wtf/TZoneMallocInlines.h>
#include <wtf/ThreadSafeWeakPtr.h>
#include <wtf/WorkQueue.h>

WTF_IGNORE_WARNINGS_IN_THIRD_PARTY_CODE_BEGIN

#include <webrtc/api/video/encoded_image.h>
#include <webrtc/modules/video_coding/include/video_error_codes.h>

WTF_IGNORE_WARNINGS_IN_THIRD_PARTY_CODE_END

namespace WebCore {

static constexpr size_t maxPendingFramesWhileCreatingDecoder = 30;

// The static analyzer can't see into libwebrtc's virtual EncodedImageBufferInterface::data(), which can't destroy WebKit
// objects.
SUPPRESS_NODELETE NODELETE static const uint8_t* encodedImageData(const webrtc::EncodedImageBufferInterface& buffer)
{
    return buffer.data();
}

class EncodedImageDataSegment final : public DataSegment {
public:
    static Ref<EncodedImageDataSegment> create(webrtc::scoped_refptr<webrtc::EncodedImageBufferInterface>&& buffer, size_t size) { return adoptRef(*new EncodedImageDataSegment(WTF::move(buffer), size)); }

    std::span<const uint8_t> span() const LIFETIME_BOUND final { return unsafeMakeSpan(encodedImageData(*m_buffer), m_size); }

private:
    EncodedImageDataSegment(webrtc::scoped_refptr<webrtc::EncodedImageBufferInterface>&& buffer, size_t size)
        : m_buffer(WTF::move(buffer))
        , m_size(size)
    {
    }

    const webrtc::scoped_refptr<webrtc::EncodedImageBufferInterface> m_buffer;
    size_t m_size;
};

static webrtc::scoped_refptr<webrtc::VideoFrameBuffer> createWebRTCVideoFrameBuffer(Ref<VideoFrame>&& videoFrameMoveIn)
{
    Ref videoFrame = WTF::move(videoFrameMoveIn);
    if (RefPtr webrtcFrame = dynamicDowncast<VideoFrameLibWebRTC>(videoFrame))
        return webrtcFrame->buffer();

    auto size = videoFrame->presentationSize();
    return webrtc::toWebRTCVideoFrameBuffer(&videoFrame.leakRef(),
        [](auto* pointer) { return static_cast<VideoFrame*>(pointer)->pixelBuffer(); },
        [](auto* pointer) { static_cast<VideoFrame*>(pointer)->deref(); },
        size.width(), size.height());
}

static Ref<VideoDecoder::CreatePromise> createVideoDecoder(const String& codec, const VideoDecoder::Config& config, VideoDecoder::OutputCallback&& outputCallback)
{
    if (config.decoding != VideoDecoder::HardwareAcceleration::Yes)
        return VideoDecoder::createSoftwareDecoder(codec, config, WTF::move(outputCallback));

    return VideoDecoder::create(codec, config, WTF::move(outputCallback));
}

class LibWebRTCVideoDecoderAdapterBackend final : public ThreadSafeRefCountedAndCanMakeThreadSafeWeakPtr<LibWebRTCVideoDecoderAdapterBackend> {
public:
    static Ref<LibWebRTCVideoDecoderAdapterBackend> create(String&& codec) { return adoptRef(*new LibWebRTCVideoDecoderAdapterBackend(WTF::move(codec))); }

    struct DecoderSettings {
        std::optional<PlatformVideoColorSpace> colorSpace;
        VideoDecoder::HardwareAcceleration hardwareAcceleration { VideoDecoder::HardwareAcceleration::No };

        friend bool operator==(const DecoderSettings&, const DecoderSettings&) = default;
    };

    // Called on the libwebrtc decoding thread.
    bool shouldDecode(bool isKeyFrame);
    void decode(VideoEncodedData&&, DecoderSettings&&);
    void setDecodeCompleteCallback(webrtc::DecodedImageCallback*);
    void reset();

private:
    LibWebRTCVideoDecoderAdapterBackend(String&&);

    void decodeOnQueue(VideoEncodedData&&, DecoderSettings&&);
    void createDecoder(DecoderSettings&&);
    void decoderFlushed();
    void startDecoderCreation();
    void decoderCreated(VideoDecoder::CreateResult&&, uint64_t decoderGeneration);
    void decodeFrame(VideoEncodedData&&);
    void decodingFailed(uint64_t decoderGeneration);
    void closeDecoder();

    // Called on any thread.
    void decoderOutput(std::expected<VideoDecoder::DecodedFrame, String>&&, uint64_t decoderGeneration);

    const Ref<WorkQueue> m_queue;
    const String m_codec;

    enum class State : uint8_t {
        None,
        Flushing,
        Creating,
        Ready,
    };

    RefPtr<VideoDecoder> m_decoder WTF_GUARDED_BY_CAPABILITY(m_queue.get());
    RefPtr<VideoDecoder> m_flushingDecoder WTF_GUARDED_BY_CAPABILITY(m_queue.get());
    State m_state WTF_GUARDED_BY_CAPABILITY(m_queue.get()) { State::None };
    uint64_t m_decoderGeneration WTF_GUARDED_BY_CAPABILITY(m_queue.get()) { 0 };
    bool m_shouldDropDeltaFrames WTF_GUARDED_BY_CAPABILITY(m_queue.get()) { true };
    DecoderSettings m_decoderSettings WTF_GUARDED_BY_CAPABILITY(m_queue.get());
    Deque<VideoEncodedData> m_pendingFrames WTF_GUARDED_BY_CAPABILITY(m_queue.get());

    std::atomic<bool> m_shouldRequestKeyFrame { true };

    Lock m_callbackLock;
    webrtc::DecodedImageCallback* m_callback WTF_GUARDED_BY_LOCK(m_callbackLock) { nullptr };
};

LibWebRTCVideoDecoderAdapterBackend::LibWebRTCVideoDecoderAdapterBackend(String&& codec)
    : m_queue(WorkQueue::create("LibWebRTCVideoDecoderAdapter queue"_s, WorkQueue::QOS::UserInitiated))
    , m_codec(WTF::move(codec))
{
}

bool LibWebRTCVideoDecoderAdapterBackend::shouldDecode(bool isKeyFrame)
{
    if (!m_shouldRequestKeyFrame)
        return true;

    if (!isKeyFrame)
        return false;

    m_shouldRequestKeyFrame = false;
    return true;
}

void LibWebRTCVideoDecoderAdapterBackend::decode(VideoEncodedData&& frame, DecoderSettings&& settings)
{
    m_queue->dispatch([protectedThis = Ref { *this }, frame = WTF::move(frame), settings = WTF::move(settings)] mutable {
        protectedThis->decodeOnQueue(WTF::move(frame), WTF::move(settings));
    });
}

void LibWebRTCVideoDecoderAdapterBackend::setDecodeCompleteCallback(webrtc::DecodedImageCallback* callback)
{
    Locker locker { m_callbackLock };
    m_callback = callback;
}

void LibWebRTCVideoDecoderAdapterBackend::reset()
{
    setDecodeCompleteCallback(nullptr);
    m_shouldRequestKeyFrame = true;

    m_queue->dispatch([protectedThis = Ref { *this }] {
        assertIsCurrent(protectedThis->m_queue.get());
        protectedThis->closeDecoder();
        protectedThis->m_shouldDropDeltaFrames = true;
    });
}

void LibWebRTCVideoDecoderAdapterBackend::decodeOnQueue(VideoEncodedData&& frame, DecoderSettings&& settings)
{
    assertIsCurrent(m_queue.get());

    if (m_shouldDropDeltaFrames) {
        if (!frame.isKeyFrame)
            return;
        m_shouldDropDeltaFrames = false;
    }

    if (frame.isKeyFrame && (m_state == State::None || settings != m_decoderSettings))
        createDecoder(WTF::move(settings));

    if (m_state == State::Flushing || m_state == State::Creating) {
        if (m_pendingFrames.size() >= maxPendingFramesWhileCreatingDecoder) {
            RELEASE_LOG_ERROR(WebRTC, "LibWebRTCVideoDecoderAdapter dropping pending frames while creating decoder");
            m_pendingFrames.clear();
            if (!frame.isKeyFrame) {
                m_shouldDropDeltaFrames = true;
                m_shouldRequestKeyFrame = true;
                return;
            }
        }
        m_pendingFrames.append(WTF::move(frame));
        return;
    }

    if (m_state != State::Ready)
        return;

    decodeFrame(WTF::move(frame));
}

void LibWebRTCVideoDecoderAdapterBackend::createDecoder(DecoderSettings&& settings)
{
    assertIsCurrent(m_queue.get());

    m_pendingFrames.clear();
    m_decoderSettings = WTF::move(settings);

    switch (m_state) {
    case State::Flushing:
        return;
    case State::Ready: {
        m_state = State::Flushing;
        m_flushingDecoder = std::exchange(m_decoder, nullptr);
        protect(m_flushingDecoder)->flush()->whenSettled(m_queue, [weakThis = ThreadSafeWeakPtr { *this }](auto&&) {
            if (RefPtr protectedThis = weakThis)
                protectedThis->decoderFlushed();
        });
        return;
    }
    case State::None:
    case State::Creating:
        startDecoderCreation();
        return;
    }
}

void LibWebRTCVideoDecoderAdapterBackend::decoderFlushed()
{
    assertIsCurrent(m_queue.get());

    if (m_state != State::Flushing) {
        ASSERT(m_state == State::None);
        return;
    }

    if (RefPtr decoder = std::exchange(m_flushingDecoder, nullptr))
        decoder->close();

    startDecoderCreation();
}

void LibWebRTCVideoDecoderAdapterBackend::startDecoderCreation()
{
    assertIsCurrent(m_queue.get());
    ASSERT(!m_decoder && !m_flushingDecoder);

    m_state = State::Creating;
    auto decoderGeneration = ++m_decoderGeneration;

    VideoDecoder::Config config {
        .description = { },
        .colorSpace = m_decoderSettings.colorSpace,
        .decoding = m_decoderSettings.hardwareAcceleration,
        .pixelBuffer = VideoDecoder::HardwareBuffer::Yes,
        .preferredQueue = m_queue.ptr()
    };

    createVideoDecoder(m_codec, config, [weakThis = ThreadSafeWeakPtr { *this }, decoderGeneration](auto&& result) {
        if (RefPtr protectedThis = weakThis)
            protectedThis->decoderOutput(WTF::move(result), decoderGeneration);
    })->whenSettled(m_queue, [weakThis = ThreadSafeWeakPtr { *this }, decoderGeneration](auto&& result) mutable {
        if (RefPtr protectedThis = weakThis)
            protectedThis->decoderCreated(WTF::move(result), decoderGeneration);
    });
}

void LibWebRTCVideoDecoderAdapterBackend::decoderCreated(VideoDecoder::CreateResult&& result, uint64_t decoderGeneration)
{
    assertIsCurrent(m_queue.get());

    if (m_state != State::Creating || decoderGeneration != m_decoderGeneration)
        return;

    if (!result) {
        RELEASE_LOG_ERROR(WebRTC, "LibWebRTCVideoDecoderAdapter failed creating decoder");
        m_state = State::None;
        m_pendingFrames.clear();
        m_shouldDropDeltaFrames = true;
        m_shouldRequestKeyFrame = true;
        return;
    }

    m_state = State::Ready;
    m_decoder = WTF::move(*result);

    auto pendingFrames = std::exchange(m_pendingFrames, { });
    while (!pendingFrames.isEmpty())
        decodeFrame(pendingFrames.takeFirst());
}

void LibWebRTCVideoDecoderAdapterBackend::decodeFrame(VideoEncodedData&& frame)
{
    assertIsCurrent(m_queue.get());
    ASSERT(m_state == State::Ready);

    RefPtr decoder = m_decoder;
    decoder->decode(WTF::move(frame))->whenSettled(m_queue, [weakThis = ThreadSafeWeakPtr { *this }, decoderGeneration = m_decoderGeneration](auto&& result) {
        RefPtr protectedThis = weakThis;
        if (protectedThis && !result)
            protectedThis->decodingFailed(decoderGeneration);
    });
}

void LibWebRTCVideoDecoderAdapterBackend::decodingFailed(uint64_t decoderGeneration)
{
    assertIsCurrent(m_queue.get());

    RELEASE_LOG_ERROR(WebRTC, "LibWebRTCVideoDecoderAdapter decoding failed");

    if (m_state != State::Ready || decoderGeneration != m_decoderGeneration)
        return;

    closeDecoder();
    m_shouldDropDeltaFrames = true;
    m_shouldRequestKeyFrame = true;
}

void LibWebRTCVideoDecoderAdapterBackend::closeDecoder()
{
    assertIsCurrent(m_queue.get());

    m_state = State::None;
    m_decoderSettings = { };
    m_pendingFrames.clear();

    if (RefPtr decoder = std::exchange(m_flushingDecoder, nullptr))
        decoder->close();
    if (RefPtr decoder = std::exchange(m_decoder, nullptr))
        decoder->close();
}

void LibWebRTCVideoDecoderAdapterBackend::decoderOutput(std::expected<VideoDecoder::DecodedFrame, String>&& result, uint64_t decoderGeneration)
{
    if (!result) {
        m_queue->dispatch([protectedThis = Ref { *this }, decoderGeneration] {
            protectedThis->decodingFailed(decoderGeneration);
        });
        return;
    }

    auto colorSpace = toWebRTCColorSpace(result->frame->colorSpace());
    auto rtpTimestamp = static_cast<uint32_t>(result->timestamp);

    webrtc::VideoFrame::Builder builder;
    builder.set_video_frame_buffer(createWebRTCVideoFrameBuffer(WTF::move(result->frame)))
        .set_timestamp_rtp(rtpTimestamp);
    if (colorSpace)
        builder.set_color_space(&*colorSpace);
    auto webrtcVideoFrame = builder.build();

    if (!m_callbackLock.tryLock())
        return;
    Locker locker { AdoptLock, m_callbackLock };
    if (m_callback)
        m_callback->Decoded(webrtcVideoFrame);
}

WTF_MAKE_TZONE_ALLOCATED_IMPL(LibWebRTCVideoDecoderAdapter);

LibWebRTCVideoDecoderAdapter::LibWebRTCVideoDecoderAdapter(Description&& description)
    : m_description(WTF::move(description))
    , m_hardwareAcceleration(m_description.hardwareAcceleration)
    , m_backend(LibWebRTCVideoDecoderAdapterBackend::create(String { m_description.codec }))
{
}

LibWebRTCVideoDecoderAdapter::~LibWebRTCVideoDecoderAdapter()
{
    protect(m_backend)->reset();
}

bool LibWebRTCVideoDecoderAdapter::Configure(const Settings&)
{
    if (m_shouldCreateBackend) {
        m_backend = LibWebRTCVideoDecoderAdapterBackend::create(String { m_description.codec });
        m_hardwareAcceleration = m_description.hardwareAcceleration;
        m_shouldCreateBackend = false;
    }
    return true;
}

int32_t LibWebRTCVideoDecoderAdapter::RegisterDecodeCompleteCallback(webrtc::DecodedImageCallback* callback)
{
    protect(m_backend)->setDecodeCompleteCallback(callback);
    return WEBRTC_VIDEO_CODEC_OK;
}

int32_t LibWebRTCVideoDecoderAdapter::Release()
{
    protect(m_backend)->reset();
    // LibWebRTC may reuse this decoder after a configure call, we need to recreate a backend in that case.
    m_shouldCreateBackend = true;
    return WEBRTC_VIDEO_CODEC_OK;
}

LibWebRTCVideoDecoderAdapter::DecoderInfo LibWebRTCVideoDecoderAdapter::GetDecoderInfo() const
{
    DecoderInfo info;
    info.implementation_name = ImplementationName();
    info.is_hardware_accelerated = m_hardwareAcceleration == WebCore::VideoDecoder::HardwareAcceleration::Yes;
    return info;
}

const char* LibWebRTCVideoDecoderAdapter::ImplementationName() const
{
    return m_hardwareAcceleration == WebCore::VideoDecoder::HardwareAcceleration::Yes ? "WebCoreVideoDecoder" : "WebCoreVideoDecoder (software)";
}

int32_t LibWebRTCVideoDecoderAdapter::Decode(const webrtc::EncodedImage& image, int64_t)
{
    if (!image.data() || !image.size())
        return WEBRTC_VIDEO_CODEC_ERR_PARAMETER;

    bool isKeyFrame = image.IsKey();

    if (isKeyFrame && m_description.isVP9 && m_hardwareAcceleration == WebCore::VideoDecoder::HardwareAcceleration::Yes && image.SpatialIndex().value_or(0) > 0) {
        RELEASE_LOG(WebRTC, "LibWebRTCVideoDecoderAdapter switching to software decoding for VP9 spatial scalability");
        m_hardwareAcceleration = WebCore::VideoDecoder::HardwareAcceleration::No;
    }

    Ref backend = m_backend;
    if (!backend->shouldDecode(isKeyFrame))
        return WEBRTC_VIDEO_CODEC_ERROR;

    VideoEncodedData frame {
        .data = SharedBuffer::create(EncodedImageDataSegment::create(image.GetEncodedData(), image.size())),
        .isKeyFrame = isKeyFrame,
        .timestamp = image.RtpTimestamp(),
        .duration = { }
    };
    backend->decode(WTF::move(frame), { colorSpaceFromLibWebRTCColorSpace(image.ColorSpace()), m_hardwareAcceleration });

    return WEBRTC_VIDEO_CODEC_OK;
}

} // namespace WebCore

#endif // USE(LIBWEBRTC) && PLATFORM(COCOA)
