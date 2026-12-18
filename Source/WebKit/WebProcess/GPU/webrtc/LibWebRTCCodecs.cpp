/*
 * Copyright (C) 2020-2024 Apple Inc. All rights reserved.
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
#include "LibWebRTCCodecs.h"
#include <wtf/Borrow.h>

#if USE(LIBWEBRTC) && PLATFORM(COCOA) && ENABLE(GPU_PROCESS)

#include "GPUProcessConnection.h"
#include "LibWebRTCCodecsMessages.h"
#include "LibWebRTCCodecsProxyMessages.h"
#include "LibWebRTCProvider.h"
#include "Logging.h"
#include "RemoteVideoFrameObjectHeapProxy.h"
#include "RemoteVideoFrameProxy.h"
#include "WebProcess.h"
#include <WebCore/AV1Utilities.h>
#include <WebCore/AnnexBUtilities.h>
#include <WebCore/CMUtilities.h>
#include <WebCore/CVUtilities.h>
#include <WebCore/GPUVideoEncoder.h>
#include <WebCore/H264UtilitiesCocoa.h>
#include <WebCore/HEVCUtilitiesCocoa.h>
#include <WebCore/LibWebRTCDav1dDecoder.h>
#include <WebCore/LibWebRTCMacros.h>
#include <WebCore/LibWebRTCVideoFrameUtilities.h>
#include <WebCore/NativeImage.h>
#include <WebCore/Page.h>
#include <WebCore/PlatformMediaSessionManager.h>
#include <WebCore/Settings.h>
#include <WebCore/SharedBuffer.h>
#include <WebCore/VP9UtilitiesCocoa.h>
#include <WebCore/VideoFrameCV.h>
#include <wtf/MainThread.h>
#include <wtf/StdLibExtras.h>
#include <wtf/TZoneMallocInlines.h>
#include <wtf/threads/BinarySemaphore.h>

WTF_IGNORE_WARNINGS_IN_THIRD_PARTY_CODE_BEGIN
#include <webrtc/webkit_sdk/WebKit/WebKitDecoder.h>
#include <webrtc/webkit_sdk/WebKit/WebKitEncoder.h>
WTF_IGNORE_WARNINGS_IN_THIRD_PARTY_CODE_END

#include <pal/cf/CoreMediaSoftLink.h>

namespace WebKit {
using namespace WebCore;

static webrtc::WebKitVideoDecoder createVideoDecoder(const webrtc::SdpVideoFormat& format)
{
    Ref codecs = WebProcess::singleton().libWebRTCCodecs();
    auto codecString = String::fromUTF8(format.name);

    static constexpr bool isAnnexB = true;
    if (equalIgnoringASCIICase(codecString, "H264"_s))
        return { codecs->createDecoder(WebCore::VideoCodecType::H264, isAnnexB), false };

    if (equalIgnoringASCIICase(codecString, "H265"_s))
        return { codecs->createDecoder(WebCore::VideoCodecType::H265, isAnnexB), false };

#if ENABLE(VP9)
    if (equalIgnoringASCIICase(codecString, "VP9"_s) && codecs->isSupportingVP9HardwareDecoder())
        return { codecs->createDecoder(WebCore::VideoCodecType::VP9), false };
#endif

#if ENABLE(AV1)
    if (equalIgnoringASCIICase(codecString, "AV1"_s)) {
        if (codecs->hasAV1HardwareDecoder())
            return { codecs->createDecoder(WebCore::VideoCodecType::AV1), false };
        auto av1Decoder = createLibWebRTCDav1dDecoder().moveToUniquePtr();
        return { av1Decoder.release(), true };
    }
#endif

    return { };
}

WTF_MAKE_TZONE_ALLOCATED_IMPL(LibWebRTCCodecs);
WTF_MAKE_TZONE_ALLOCATED_IMPL(LibWebRTCCodecs::Decoder);
WTF_MAKE_TZONE_ALLOCATED_IMPL(LibWebRTCCodecs::Encoder);

std::optional<WebCore::VideoCodecType> LibWebRTCCodecs::videoCodecTypeFromWebCodec(const String& codec)
{
    // WebCodecs is assuming case sensitive comparisons.
    if (codec.startsWith("avc1."_s))
        return WebCore::VideoCodecType::H264;

    if (codec.startsWith("vp09.0"_s)) {
        if (!isSupportingVP9HardwareDecoder())
            return { };
        return WebCore::VideoCodecType::VP9;
    }

    if (codec.startsWith("av01."_s)) {
        if (!hasAV1HardwareDecoder())
            return { };
        return WebCore::VideoCodecType::AV1;
    }

    if (codec.startsWith("hev1."_s) || codec.startsWith("hvc1."_s))
        return WebCore::VideoCodecType::H265;

    return { };
}

#if ENABLE(AV1)
void LibWebRTCCodecs::setHasAV1HardwareDecoder(bool hasAV1HardwareDecoder)
{
    m_hasAV1HardwareDecoder = hasAV1HardwareDecoder;
    if (!hasAV1HardwareDecoder)
        return;
    Page::forEachPage([](auto& page) {
        auto& settings = page.settings();
        if (settings.webRTCAV1CodecEnabled() && settings.webCodecsAV1Enabled())
            return;
        settings.setWebRTCAV1CodecEnabled(true);
        settings.setWebCodecsAV1Enabled(true);
        page.settingsDidChange();
    });
}
#endif

std::optional<WebCore::VideoCodecType> LibWebRTCCodecs::videoEncoderTypeFromWebCodec(const String& codec)
{
    // WebCodecs is assuming case sensitive comparisons.
    if (codec.startsWith("avc1."_s))
        return WebCore::VideoCodecType::H264;

    if (codec.startsWith("hev1."_s) || codec.startsWith("hvc1."_s))
        return WebCore::VideoCodecType::H265;

    return { };
}

static int32_t releaseVideoDecoder(webrtc::WebKitVideoDecoder::Value decoder)
{
    return protect(WebProcess::singleton().libWebRTCCodecs())->releaseDecoder(*static_cast<LibWebRTCCodecs::Decoder*>(decoder));
}

static int32_t decodeVideoFrame(webrtc::WebKitVideoDecoder::Value decoder, uint32_t timeStamp, const uint8_t* data, size_t size, uint16_t width,  uint16_t height, const webrtc::ColorSpace* colorSpace)
{
    return protect(WebProcess::singleton().libWebRTCCodecs())->decodeWebRTCFrame(*static_cast<LibWebRTCCodecs::Decoder*>(decoder), timeStamp, unsafeMakeSpan(data, size), width, height, colorSpaceFromLibWebRTCColorSpace(colorSpace));
}

static int32_t registerDecodeCompleteCallback(webrtc::WebKitVideoDecoder::Value decoder, void* decodedImageCallback)
{
    protect(WebProcess::singleton().libWebRTCCodecs())->registerDecodeFrameCallback(*static_cast<LibWebRTCCodecs::Decoder*>(decoder), decodedImageCallback);
    return 0;
}

static webrtc::WebKitVideoEncoder createVideoEncoder(const webrtc::SdpVideoFormat& format)
{
    if (format.name == "H264" || format.name == "h264")
        return protect(WebProcess::singleton().libWebRTCCodecs())->createEncoder(WebCore::VideoCodecType::H264, format.parameters);

    if (format.name == "H265" || format.name == "h265")
        return protect(WebProcess::singleton().libWebRTCCodecs())->createEncoder(WebCore::VideoCodecType::H265, format.parameters);

    return nullptr;
}

static int32_t releaseVideoEncoder(webrtc::WebKitVideoEncoder encoder)
{
    return protect(WebProcess::singleton().libWebRTCCodecs())->releaseEncoder(*static_cast<LibWebRTCCodecs::Encoder*>(encoder));
}

static int32_t initializeVideoEncoder(webrtc::WebKitVideoEncoder encoder, const webrtc::VideoCodec& codec)
{
    return protect(WebProcess::singleton().libWebRTCCodecs())->initializeEncoder(*static_cast<LibWebRTCCodecs::Encoder*>(encoder), codec.width, codec.height, codec.startBitrate, codec.maxBitrate, codec.minBitrate, codec.maxFramerate);
}

NODELETE static inline VideoFrame::Rotation toVideoRotation(webrtc::VideoRotation rotation)
{
    switch (rotation) {
    case webrtc::kVideoRotation_0:
        return VideoFrame::Rotation::None;
    case webrtc::kVideoRotation_180:
        return VideoFrame::Rotation::UpsideDown;
    case webrtc::kVideoRotation_90:
        return VideoFrame::Rotation::Right;
    case webrtc::kVideoRotation_270:
        return VideoFrame::Rotation::Left;
    }
    ASSERT_NOT_REACHED();
    return VideoFrame::Rotation::None;
}

static void createRemoteDecoder(LibWebRTCCodecs::Decoder& decoder, IPC::Connection& connection, bool useRemoteFrames, bool enableAdditionalLogging, std::optional<WebCore::PlatformVideoColorSpace> colorSpaceOverride, Function<void(bool)>&& callback)
{
    connection.sendWithAsyncReplyOnDispatcher(Messages::LibWebRTCCodecsProxy::CreateDecoder { decoder.identifier, decoder.type, decoder.codec, useRemoteFrames, enableAdditionalLogging, WTF::move(colorSpaceOverride), decoder.rotation, decoder.isMirrored }, protect(WebProcess::singleton().libWebRTCCodecs().workQueue()), WTF::move(callback), 0);
}

static int32_t encodeVideoFrame(webrtc::WebKitVideoEncoder encoder, const webrtc::VideoFrame& frame, bool shouldEncodeAsKeyFrame)
{
    return protect(WebProcess::singleton().libWebRTCCodecs())->encodeFrame(*static_cast<LibWebRTCCodecs::Encoder*>(encoder), frame, shouldEncodeAsKeyFrame);
}

static int32_t registerEncodeCompleteCallback(webrtc::WebKitVideoEncoder encoder, void* encodedImageCallback)
{
    protect(WebProcess::singleton().libWebRTCCodecs())->registerEncodeFrameCallback(*static_cast<LibWebRTCCodecs::Encoder*>(encoder), encodedImageCallback);
    return 0;
}

static void setEncodeRatesCallback(webrtc::WebKitVideoEncoder encoder, const webrtc::VideoEncoder::RateControlParameters& parameters)
{
    uint32_t bitRateInKbps = parameters.bitrate.get_sum_kbps();
    uint32_t frameRate = static_cast<uint32_t>(parameters.framerate_fps + 0.5);
    protect(WebProcess::singleton().libWebRTCCodecs())->setEncodeRates(*static_cast<LibWebRTCCodecs::Encoder*>(encoder), bitRateInKbps, frameRate);
}

Ref<LibWebRTCCodecs> LibWebRTCCodecs::create()
{
    return adoptRef(*new LibWebRTCCodecs);
}

LibWebRTCCodecs::LibWebRTCCodecs()
    : m_queue(WorkQueue::create("LibWebRTCCodecs"_s, WorkQueue::QOS::UserInteractive))
{
}

void LibWebRTCCodecs::initializeIfNeeded()
{
    // Let's create the GPUProcess connection once to know whether we should do VP9 in GPUProcess.
    static std::once_flag doInitializationOnce;
    std::call_once(doInitializationOnce, [] {
        callOnMainRunLoopAndWait([] {
            protect(WebProcess::singleton().ensureGPUProcessConnection())->waitForDidInitialize();
        });
    });
}

void LibWebRTCCodecs::ensureGPUProcessConnectionOnMainThreadWithLock()
{
    RELEASE_ASSERT(isMainRunLoop());
    if (m_connection)
        return;

    Ref gpuConnection = WebProcess::singleton().ensureGPUProcessConnection();
    gpuConnection->addClient(*this);
    Ref connection = gpuConnection->connection();
    m_connection = connection.copyRef();
    m_videoFrameObjectHeapProxy = gpuConnection->videoFrameObjectHeapProxy();
    connection->addWorkQueueMessageReceiver(Messages::LibWebRTCCodecs::messageReceiverName(), m_queue, *this);

    if (m_loggingLevel)
        connection->send(Messages::LibWebRTCCodecsProxy::SetRTCLoggingLevel { *m_loggingLevel }, 0);
}

// May be called on any thread.
void LibWebRTCCodecs::ensureGPUProcessConnectionAndDispatchToThread(Function<void()>&& task)
{
    m_needsGPUProcessConnection = true;

    Locker locker { m_connectionLock };

    // Fast path when we already have a connection.
    if (m_connection) {
        m_queue->dispatch(WTF::move(task));
        return;
    }

    // We don't have a connection to the GPUProcess yet, we need to hop to the main thread to initiate it.
    m_tasksToDispatchAfterEstablishingConnection.append(WTF::move(task));
    if (m_tasksToDispatchAfterEstablishingConnection.size() != 1)
        return;

    callOnMainRunLoop([this, protectedThis = Ref { *this }] {
        Locker locker { m_connectionLock };
        ensureGPUProcessConnectionOnMainThreadWithLock();
        for (auto& task : std::exchange(m_tasksToDispatchAfterEstablishingConnection, { }))
            m_queue->dispatch(WTF::move(task));
    });
}

void LibWebRTCCodecs::gpuProcessConnectionMayNoLongerBeNeeded()
{
    assertIsCurrent(workQueue());

    if (m_encoders.isEmpty() && m_decoders.isEmpty())
        m_needsGPUProcessConnection = false;
}

LibWebRTCCodecs::~LibWebRTCCodecs()
{
    ASSERT_NOT_REACHED();
}

void LibWebRTCCodecs::setCallbacks(bool useGPUProcess, bool useRemoteFrames)
{
    ASSERT(isMainRunLoop());

    if (!LibWebRTCProvider::webRTCAvailable())
        return;

    // We can enable GPUProcess but disable it is difficult once enabled since callbacks may be used in background threads.
    if (!useGPUProcess)
        return;

    Ref libWebRTCCodecs = WebProcess::singleton().libWebRTCCodecs();
    libWebRTCCodecs->m_useRemoteFrames = useRemoteFrames;
    if (libWebRTCCodecs->m_useGPUProcess)
        return;

    libWebRTCCodecs->m_useGPUProcess = useGPUProcess;

    webrtc::setVideoDecoderCallbacks(createVideoDecoder, releaseVideoDecoder, decodeVideoFrame, registerDecodeCompleteCallback);
    webrtc::setVideoEncoderCallbacks(createVideoEncoder, releaseVideoEncoder, initializeVideoEncoder, encodeVideoFrame, registerEncodeCompleteCallback, setEncodeRatesCallback);
}

void LibWebRTCCodecs::setWebRTCMediaPipelineAdditionalLoggingEnabled(bool enabled)
{
    if (!LibWebRTCProvider::webRTCAvailable())
        return;
    WebProcess::singleton().libWebRTCCodecs().m_enableAdditionalLogging = enabled;
}

// May be called on any thread.
LibWebRTCCodecs::Decoder* LibWebRTCCodecs::createDecoder(WebCore::VideoCodecType type, bool isAnnexB)
{
    return createDecoderInternal(type, { }, isAnnexB, std::nullopt, WebCore::VideoFrameRotation::None, false, [](auto*) { });
}

void LibWebRTCCodecs::createDecoderAndWaitUntilReady(WebCore::VideoCodecType type, const String& codec, bool isAnnexB, std::optional<WebCore::PlatformVideoColorSpace>&& colorSpaceOverride, WebCore::VideoFrameRotation rotation, bool isMirrored, Function<void(Decoder*)>&& callback)
{
    createDecoderInternal(type, codec, isAnnexB, WTF::move(colorSpaceOverride), rotation, isMirrored, WTF::move(callback));
}

LibWebRTCCodecs::Decoder* LibWebRTCCodecs::createDecoderInternal(WebCore::VideoCodecType type, const String& codec, bool isAnnexB, std::optional<WebCore::PlatformVideoColorSpace>&& colorSpaceOverride, WebCore::VideoFrameRotation rotation, bool isMirrored, Function<void(Decoder*)>&& callback)
{
    auto decoder = makeUnique<Decoder>(VideoDecoderIdentifier::generate(), type, codec, isAnnexB, WTF::move(colorSpaceOverride), rotation, isMirrored);
    auto* result = decoder.get();

    ensureGPUProcessConnectionAndDispatchToThread([this, protectedThis = Ref { *this }, decoder = WTF::move(decoder), callback = WTF::move(callback)]() mutable {
        assertIsCurrent(workQueue());

        {
            Locker locker { m_connectionLock };
            createRemoteDecoder(*decoder, *protect(m_connection), m_useRemoteFrames, m_enableAdditionalLogging, decoder->colorSpaceOverride, [identifier = decoder->identifier, callback = WTF::move(callback)](bool result) mutable {
                if (!result) {
                    callback(nullptr);
                    return;
                }

                Ref codecs = WebProcess::singleton().libWebRTCCodecs();
                assertIsCurrent(codecs->workQueue());
                callback(borrow(codecs->m_decoders)->get(identifier));
            });

            setDecoderConnection(*decoder, m_connection.get());

            auto decoderIdentifier = decoder->identifier;
            ASSERT(!m_decoders.contains(decoderIdentifier));
            m_decoders.add(decoderIdentifier, WTF::move(decoder));
        }
    });
    return result;
}

// May be called on any thread.
int32_t LibWebRTCCodecs::releaseDecoder(Decoder& decoder)
{
#if ASSERT_ENABLED
    {
        Locker locker { decoder.decodedImageCallbackLock };
        ASSERT(!decoder.decodedImageCallback);
    }
#endif
    ensureGPUProcessConnectionAndDispatchToThread([this, protectedThis = Ref { *this }, decoderIdentifier = decoder.identifier] {
        assertIsCurrent(workQueue());

        ASSERT(m_decoders.contains(decoderIdentifier));
        if (auto decoder = m_decoders.take(decoderIdentifier)) {
            Locker locker { m_connectionLock };
            settlePendingDecoderTasks(*decoder, { });
            if (RefPtr softwareDecoder = decoder->softwareDecoder)
                softwareDecoder->close();
            protect(decoderConnection(*decoder))->send(Messages::LibWebRTCCodecsProxy::ReleaseDecoder { decoderIdentifier }, 0);
            gpuProcessConnectionMayNoLongerBeNeeded();
        }
    });
    return 0;
}

// May be called on any thread.
Ref<GenericPromise> LibWebRTCCodecs::flushDecoder(Decoder& decoder)
{
    Locker locker { m_connectionLock };
    if (!decoder.connection || decoder.hasError)
        return GenericPromise::createAndResolve();

    if (decoder.waitingFor != Decoder::WaitingFor::Nothing) {
        GenericPromise::AutoRejectProducer producer;
        Ref promise = producer.promise();
        decoder.pendingTasks.append(Decoder::PendingFlush { WTF::move(producer) });
        return promise;
    }

    return sendFlushDecoder(decoder);
}

Ref<GenericPromise> LibWebRTCCodecs::sendFlushDecoder(Decoder& decoder)
{
    // Decoded frames are delivered on workQueue(); settle there so the flush completes after them.
    if (RefPtr softwareDecoder = decoder.softwareDecoder)
        return softwareDecoder->flush()->whenSettled(workQueue(), [](auto&&) { });

    return Ref { *decoder.connection }->sendWithPromisedReply(Messages::LibWebRTCCodecsProxy::FlushDecoder { decoder.identifier }, 0)->whenSettled(workQueue(), [] (auto&&) {
        return GenericPromise::createAndResolve();
    });
}

static Ref<WebCore::VideoInfo> videoInfoFromAVCCDescription(std::span<const uint8_t> data, uint16_t width, uint16_t height)
{
    if (RefPtr videoInfo = WebCore::createVideoInfoFromAVCC(data))
        return videoInfo.releaseNonNull();

    return WebCore::VideoInfo::create({
        {
            .codecName = kCMVideoCodecType_H264
        }, {
            .size = { static_cast<float>(width), static_cast<float>(height) },
            .displaySize = { static_cast<float>(width), static_cast<float>(height) },
            .extensionAtoms = { FillWith { }, 1, { WebCore::computeBoxType(kCMVideoCodecType_H264), WebCore::SharedBuffer::create(data) } },
            .reorderQueueMaxSize = WebCore::findAVCCMaxNumReorderFrames(data),
        }
    });
}

static Ref<WebCore::VideoInfo> videoInfoFromHVCCDescription(std::span<const uint8_t> data, uint16_t width, uint16_t height)
{
    auto parameterSets = WebCore::parseHVCCParameterSets(data);
    if (parameterSets) {
        if (RefPtr videoInfo = WebCore::createVideoInfoFromHVCC(*parameterSets))
            return videoInfo.releaseNonNull();
    }

    return WebCore::VideoInfo::create({
        {
            .codecName = kCMVideoCodecType_HEVC
        }, {
            .size = { static_cast<float>(width), static_cast<float>(height) },
            .displaySize = { static_cast<float>(width), static_cast<float>(height) },
            .extensionAtoms = { FillWith { }, 1, { WebCore::computeBoxType(kCMVideoCodecType_HEVC), WebCore::SharedBuffer::create(data) } },
            .reorderQueueMaxSize = parameterSets ? WebCore::findHVCCMaxNumReorderPics(*parameterSets) : std::nullopt,
        }
    });
}

static RefPtr<WebCore::VideoInfo> videoInfoFromAnnexBFrame(WebCore::VideoCodecType type, std::span<const uint8_t> data, const Vector<WebCore::NaluIndex>& naluIndices)
{
    if (type == WebCore::VideoCodecType::H264)
        return WebCore::createVideoInfoFromAVCAnnexBStream(data, naluIndices);

    ASSERT(type == WebCore::VideoCodecType::H265);
    return WebCore::createVideoInfoFromHEVCAnnexBStream(data, naluIndices);
}

static Vector<uint8_t> convertAnnexBFrameToLengthPrefixed(WebCore::VideoCodecType type, std::span<const uint8_t> data, const Vector<WebCore::NaluIndex>& naluIndices)
{
    if (type == WebCore::VideoCodecType::H264)
        return WebCore::convertAVCAnnexBToLengthPrefixed(data, naluIndices);

    ASSERT(type == WebCore::VideoCodecType::H265);
    return WebCore::convertHEVCAnnexBToLengthPrefixed(data, naluIndices);
}

namespace {

struct DecodableFrame {
    std::span<const uint8_t> data() const { return lengthPrefixedData ? lengthPrefixedData->span() : originalData; }

    std::span<const uint8_t> originalData;
    std::optional<Vector<uint8_t>> lengthPrefixedData;
    RefPtr<WebCore::VideoInfo> videoInfo;
};

}

static DecodableFrame makeDecodableFrame(const LibWebRTCCodecs::Decoder& decoder, std::span<const uint8_t> data, uint16_t width, uint16_t height)
{
    DecodableFrame frame { .originalData = data };

    switch (decoder.type) {
    case WebCore::VideoCodecType::H264:
    case WebCore::VideoCodecType::H265:
        if (decoder.isAnnexB) {
            auto naluIndices = WebCore::findNaluIndices(data);
            // FIXME: Skip rebuilding the VideoInfo when the parameter sets are unchanged from the previous frame.
            frame.videoInfo = videoInfoFromAnnexBFrame(decoder.type, data, naluIndices);
            frame.lengthPrefixedData = convertAnnexBFrameToLengthPrefixed(decoder.type, data, naluIndices);
        }
        break;
    case WebCore::VideoCodecType::VP9:
        frame.videoInfo = WebCore::createVideoInfoFromVP9Stream(data, width, height);
        break;
    case WebCore::VideoCodecType::AV1:
        frame.videoInfo = WebCore::createVideoInfoFromAV1Stream(data, std::nullopt);
        break;
    }

    return frame;
}

void LibWebRTCCodecs::setDecoderFormatDescription(Decoder& decoder, std::span<const uint8_t> data, uint16_t width, uint16_t height)
{
    ASSERT(!data.empty());
    Locker locker { m_connectionLock };
    switch (decoder.type) {
    case WebCore::VideoCodecType::H264:
        updateDecoderVideoInfo(decoder, videoInfoFromAVCCDescription(data, width, height));
        return;
    case WebCore::VideoCodecType::H265:
        updateDecoderVideoInfo(decoder, videoInfoFromHVCCDescription(data, width, height));
        return;
    case WebCore::VideoCodecType::VP9:
    case WebCore::VideoCodecType::AV1:
        ASSERT_NOT_REACHED();
        return;
    }
}

void LibWebRTCCodecs::updateDecoderVideoInfo(Decoder& decoder, Ref<WebCore::VideoInfo>&& videoInfoMoveIn)
{
    Ref videoInfo = WTF::move(videoInfoMoveIn);
    if (RefPtr currentVideoInfo = decoder.videoInfo; currentVideoInfo && *currentVideoInfo == videoInfo)
        return;

    decoder.videoInfo = WTF::move(videoInfo);
    sendDecoderVideoInfo(decoder);
}

void LibWebRTCCodecs::sendDecoderVideoInfo(Decoder& decoder)
{
    RefPtr videoInfo = decoder.videoInfo;
    ASSERT(videoInfo);
    RefPtr connection = decoder.connection;
    if (!connection)
        return;

    ASSERT(decoder.waitingFor == Decoder::WaitingFor::Nothing);
    decoder.waitingFor = Decoder::WaitingFor::VideoInfoReply;
    connection->sendWithPromisedReply(Messages::LibWebRTCCodecsProxy::SetDecoderVideoInfo { decoder.identifier, *videoInfo }, 0)->whenSettled(workQueue(), [protectedThis = Ref { *this }, identifier = decoder.identifier, connection](auto&& result) {
        assertIsCurrent(protectedThis->workQueue());

        // The GPU process connection closed. setDecoderConnection() sends the VideoInfo again and
        // retries the pending tasks once the connection is re-established.
        if (!result)
            return;

        Borrow decoders { protectedThis->m_decoders };
        auto* decoder = decoders->get(identifier);
        if (!decoder)
            return;

        String codec;
        WebCore::VideoDecoder::Config config;
        {
            Locker locker { protectedThis->m_connectionLock };
            // Ignore replies from a GPU process connection that has since been replaced.
            if (decoder->connection != connection)
                return;

            ASSERT(decoder->waitingFor == Decoder::WaitingFor::VideoInfoReply);
            if (*result) {
                if (RefPtr softwareDecoder = decoder->softwareDecoder) {
                    decoder->waitingFor = Decoder::WaitingFor::SoftwareDecoderFlush;
                    softwareDecoder->flush()->whenSettled(protectedThis->workQueue(), [protectedThis, identifier, connection](auto&&) {
                        protectedThis->softwareDecoderFlushed(identifier, *connection);
                    });
                    return;
                }
                decoder->waitingFor = Decoder::WaitingFor::Nothing;
                protectedThis->processPendingDecoderTasks(*decoder);
                return;
            }

            if (decoder->softwareDecoder) {
                decoder->waitingFor = Decoder::WaitingFor::Nothing;
                protectedThis->processPendingDecoderTasks(*decoder);
                return;
            }

            decoder->waitingFor = Decoder::WaitingFor::SoftwareDecoderCreation;
            codec = protect(decoder->videoInfo)->codecString();
            config = {
                .colorSpace = decoder->colorSpaceOverride,
                .rotation = decoder->rotation,
                .isMirrored = decoder->isMirrored,
            };
        }

        protectedThis->createSoftwareDecoder(identifier, codec, config);
    });
}

void LibWebRTCCodecs::processPendingDecoderTasks(Decoder& decoder)
{
    while (decoder.connection && decoder.waitingFor == Decoder::WaitingFor::Nothing && !decoder.pendingTasks.isEmpty()) {
        auto& task = decoder.pendingTasks.first();
        if (auto* frame = std::get_if<Decoder::EncodedFrame>(&task)) {
            RefPtr promise = sendFrameToDecoderIfPossible(decoder, frame->timeStamp, frame->data, frame->width, frame->height);
            if (!promise)
                return;
            promise->chainTo(WTF::move(frame->producer));
        } else
            sendFlushDecoder(decoder)->chainTo(WTF::move(std::get<Decoder::PendingFlush>(task).producer));
        decoder.pendingTasks.removeFirst();
    }
}

void LibWebRTCCodecs::settlePendingDecoderTasks(Decoder& decoder, std::optional<ASCIILiteral> errorMessage)
{
    while (!decoder.pendingTasks.isEmpty()) {
        auto task = decoder.pendingTasks.takeFirst();
        WTF::switchOn(task, [&](Decoder::EncodedFrame& frame) {
            if (errorMessage)
                frame.producer.reject(*errorMessage);
            else
                frame.producer.resolve();
        }, [](Decoder::PendingFlush& flush) {
            flush.producer.resolve();
        });
    }
}

void LibWebRTCCodecs::createSoftwareDecoder(VideoDecoderIdentifier identifier, const String& codec, const WebCore::VideoDecoder::Config& config)
{
    WebCore::VideoDecoder::createSoftwareDecoder(codec, config, [protectedThis = Ref { *this }, identifier](auto&& result) {
        protectedThis->workQueue().dispatch([protectedThis, identifier, result = WTF::move(result)] mutable {
            protectedThis->softwareDecoderOutput(identifier, WTF::move(result));
        });
    })->whenSettled(workQueue(), [protectedThis = Ref { *this }, identifier](auto&& result) mutable {
        protectedThis->softwareDecoderCreated(identifier, WTF::move(result));
    });
}

void LibWebRTCCodecs::softwareDecoderCreated(VideoDecoderIdentifier identifier, WebCore::VideoDecoder::CreateResult&& result)
{
    assertIsCurrent(workQueue());

    Borrow decoders { m_decoders };
    auto* decoder = decoders->get(identifier);
    if (!decoder) {
        if (result)
            protect(*result)->close();
        return;
    }

    {
        Locker locker { m_connectionLock };
        if (decoder->waitingFor != Decoder::WaitingFor::SoftwareDecoderCreation) {
            if (result)
                protect(*result)->close();
            return;
        }

        decoder->waitingFor = Decoder::WaitingFor::Nothing;
        if (result) {
            decoder->softwareDecoder = WTF::move(*result);
            processPendingDecoderTasks(*decoder);
            return;
        }

        decoder->videoInfo = nullptr;
        settlePendingDecoderTasks(*decoder, "Decoding task failed"_s);
    }

    failedDecoding(identifier);
}

void LibWebRTCCodecs::softwareDecoderFlushed(VideoDecoderIdentifier identifier, IPC::Connection& acceptingConnection)
{
    assertIsCurrent(workQueue());

    Borrow decoders { m_decoders };
    auto* decoder = decoders->get(identifier);
    if (!decoder)
        return;

    Locker locker { m_connectionLock };
    ASSERT(decoder->waitingFor == Decoder::WaitingFor::SoftwareDecoderFlush);

    decoder->waitingFor = Decoder::WaitingFor::Nothing;
    if (RefPtr softwareDecoder = std::exchange(decoder->softwareDecoder, nullptr))
        softwareDecoder->close();

    // The GPU process that accepted the VideoInfo has since been replaced.
    if (decoder->connection != &acceptingConnection) {
        sendDecoderVideoInfo(*decoder);
        return;
    }
    processPendingDecoderTasks(*decoder);
}

void LibWebRTCCodecs::softwareDecoderOutput(VideoDecoderIdentifier identifier, std::expected<WebCore::VideoDecoder::DecodedFrame, String>&& result)
{
    assertIsCurrent(workQueue());

    Borrow decoders { m_decoders };
    auto* decoder = decoders->get(identifier);
    if (!decoder)
        return;

    if (!result) {
        failedDecoding(identifier);
        return;
    }

    if (!decoder->decodedImageCallbackLock.tryLock())
        return;
    Locker locker { AdoptLock, decoder->decodedImageCallbackLock };
    if (decoder->decoderCallback) {
        decoder->decoderCallback(WTF::move(result->frame), result->timestamp);
        return;
    }

    if (!decoder->decodedImageCallback)
        return;

    if (RetainPtr pixelBuffer = protect(result->frame)->pixelBuffer())
        webrtc::videoDecoderTaskComplete(decoder->decodedImageCallback, result->timestamp, pixelBuffer);
}

Ref<LibWebRTCCodecs::FramePromise> LibWebRTCCodecs::sendFrameToGPUProcess(Decoder& decoder, int64_t timeStamp, std::span<const uint8_t> data)
{
    return Ref { *decoder.connection }->sendWithPromisedReply(Messages::LibWebRTCCodecsProxy::DecodeFrame { decoder.identifier, timeStamp, data }, 0)->whenSettled(workQueue(), [](auto&& result) mutable {
        if (!result)
            return FramePromise::createAndReject("Decoding task did not complete"_s);

        if (!*result)
            return FramePromise::createAndReject("Decoding task failed"_s);

        return FramePromise::createAndResolve();
    });
}

Ref<LibWebRTCCodecs::FramePromise> LibWebRTCCodecs::sendFrameToSoftwareDecoder(Decoder& decoder, int64_t timeStamp, Ref<WebCore::SharedBuffer>&& data, bool isKeyFrame)
{
    return Ref { *decoder.softwareDecoder }->decode({ WTF::move(data), isKeyFrame, timeStamp, { } })->whenSettled(workQueue(), [protectedThis = Ref { *this }, identifier = decoder.identifier](auto&& result) {
        if (!result)
            protectedThis->failedDecoding(identifier);
        return FramePromise::createAndSettle(WTF::move(result));
    });
}

int32_t LibWebRTCCodecs::decodeWebRTCFrame(Decoder& decoder, int64_t timeStamp, std::span<const uint8_t> data, uint16_t width, uint16_t height, std::optional<WebCore::PlatformVideoColorSpace>&& colorSpace)
{
    {
        Locker locker { m_connectionLock };
        if (colorSpace != decoder.colorSpaceOverride) {
            decoder.colorSpaceOverride = colorSpace;
            if (decoder.connection)
                protect(decoder.connection)->send(Messages::LibWebRTCCodecsProxy::SetDecoderColorSpaceOverride { decoder.identifier, decoder.colorSpaceOverride }, 0);
            if (RefPtr softwareDecoder = decoder.softwareDecoder)
                softwareDecoder->setColorSpaceOverride(decoder.colorSpaceOverride);
        }
    }

    auto promise = decodeFrameInternal(decoder, timeStamp, data, width, height);
    return promise ? WEBRTC_VIDEO_CODEC_OK : WEBRTC_VIDEO_CODEC_ERROR;
}

Ref<LibWebRTCCodecs::FramePromise> LibWebRTCCodecs::decodeFrame(Decoder& decoder, int64_t timeStamp, Ref<WebCore::SharedBuffer>&& data)
{
    auto promise = decodeFrameInternal(decoder, timeStamp, WTF::move(data), 0, 0);
    return promise ? promise.releaseNonNull() : FramePromise::createAndReject("Decoding task did not complete"_s);
}

static std::span<const uint8_t> frameDataSpan(std::span<const uint8_t> data) { return data; }
static std::span<const uint8_t> frameDataSpan(const Ref<WebCore::SharedBuffer>& data) { return data->span(); }

static Ref<WebCore::SharedBuffer> frameDataBuffer(std::span<const uint8_t> data) { return WebCore::SharedBuffer::create(data); }
static Ref<WebCore::SharedBuffer> frameDataBuffer(Ref<WebCore::SharedBuffer>&& data) { return WTF::move(data); }
static Ref<WebCore::SharedBuffer> frameDataBuffer(const Ref<WebCore::SharedBuffer>& data) { return data.copyRef(); }

template<typename Data>
RefPtr<LibWebRTCCodecs::FramePromise> LibWebRTCCodecs::sendFrameToDecoderIfPossible(Decoder& decoder, int64_t timeStamp, const Data& data, uint16_t width, uint16_t height)
{
    auto decodableFrame = makeDecodableFrame(decoder, frameDataSpan(data), width, height);
    bool isKeyFrame = !!decodableFrame.videoInfo;
    if (decodableFrame.videoInfo) {
        updateDecoderVideoInfo(decoder, decodableFrame.videoInfo.releaseNonNull());
        if (decoder.waitingFor != Decoder::WaitingFor::Nothing)
            return nullptr;
    }
    if (decoder.softwareDecoder)
        return sendFrameToSoftwareDecoder(decoder, timeStamp, frameDataBuffer(data), isKeyFrame);
    return sendFrameToGPUProcess(decoder, timeStamp, decodableFrame.data());
}

template<typename Data>
RefPtr<LibWebRTCCodecs::FramePromise> LibWebRTCCodecs::decodeFrameInternal(Decoder& decoder, int64_t timeStamp, Data&& data, uint16_t width, uint16_t height)
{
    Locker locker { m_connectionLock };
    if (decoder.hasError) {
        decoder.hasError = false;
        return nullptr;
    }

    if (decoder.connection && decoder.waitingFor == Decoder::WaitingFor::Nothing) {
        if (RefPtr promise = sendFrameToDecoderIfPossible(decoder, timeStamp, data, width, height))
            return promise;
    }

    FramePromise::AutoRejectProducer producer("Decoding task did not complete"_s);
    auto promise = producer.promise();

    decoder.pendingTasks.append(Decoder::EncodedFrame { timeStamp, frameDataBuffer(std::forward<Data>(data)), width, height, WTF::move(producer) });
    return promise;
}

void LibWebRTCCodecs::registerDecodeFrameCallback(Decoder& decoder, void* decodedImageCallback)
{
    ASSERT(!isMainRunLoop());

    Locker locker { decoder.decodedImageCallbackLock };
    ASSERT(!decoder.decoderCallback);
    decoder.decodedImageCallback = decodedImageCallback;
}

// May be called on any thread.
void LibWebRTCCodecs::registerDecodedVideoFrameCallback(Decoder& decoder, DecoderCallback&& callback)
{
    Locker locker { decoder.decodedImageCallbackLock };
    ASSERT(!decoder.decodedImageCallback);
    decoder.decoderCallback = WTF::move(callback);
}

void LibWebRTCCodecs::failedDecoding(VideoDecoderIdentifier decoderIdentifier)
{
    assertIsCurrent(workQueue());

    Borrow decoders { m_decoders };
    if (auto* decoder = decoders->get(decoderIdentifier)) {
        {
            Locker locker { m_connectionLock };
            decoder->hasError = true;
        }
        Locker locker { decoder->decodedImageCallbackLock };
        if (decoder->decoderCallback)
            decoder->decoderCallback(nullptr, 0);
    }
}

void LibWebRTCCodecs::completedDecoding(IPC::Connection& connection, VideoDecoderIdentifier decoderIdentifier, int64_t timeStamp, int64_t timeStampNs, RemoteVideoFrameReference reference, RemoteVideoFrameProxy::Properties&& properties)
{
    assertIsCurrent(workQueue());

    // Adopt the reference to RemoteVideoFrameProxy before the early outs, so that the frame gets released.
    // Typically references sent to destinations that are already removed need to be handled separately.
    // LibWebRTCCodecs is not ever removed, so we do not do this. However, if it ever is, LibWebRTCCodecs::handleMessageToRemovedDestination()
    // needs to be implemented.
    Ref<RemoteVideoFrameProxy> remoteVideoFrame = [&] {
        Locker locker { m_connectionLock };
        return RemoteVideoFrameProxy::create(connection, *protect(m_videoFrameObjectHeapProxy), reference, WTF::move(properties));
    }();
    // FIXME: Do error logging.
    Borrow decoders { m_decoders };
    auto* decoder = decoders->get(decoderIdentifier);
    if (!decoder)
        return;
    if (!decoder->decodedImageCallbackLock.tryLock())
        return;
    Locker locker { AdoptLock, decoder->decodedImageCallbackLock };
    if (decoder->decoderCallback) {
        decoder->decoderCallback(WTF::move(remoteVideoFrame), timeStamp);
        return;
    }
    if (!decoder->decodedImageCallback)
        return;

    auto frameSize = remoteVideoFrame->size();
    // The leakRef() call is balanced by the release callback of videoDecoderTaskComplete.
    webrtc::videoDecoderTaskComplete(decoder->decodedImageCallback, timeStamp, &remoteVideoFrame.leakRef(),
        [](auto* pointer) { return static_cast<RemoteVideoFrameProxy*>(pointer)->pixelBuffer(); },
        [](auto* pointer) { static_cast<RemoteVideoFrameProxy*>(pointer)->deref(); },
        frameSize.width(), frameSize.height());
}

void LibWebRTCCodecs::completedDecodingCV(VideoDecoderIdentifier decoderIdentifier, int64_t timeStamp, int64_t timeStampNs, RetainPtr<CVPixelBufferRef>&& pixelBuffer)
{
    assertIsCurrent(workQueue());

    // FIXME: Do error logging.
    Borrow decoders { m_decoders };
    auto* decoder = decoders->get(decoderIdentifier);
    if (!decoder)
        return;
    if (!decoder->decodedImageCallbackLock.tryLock())
        return;
    Locker locker { AdoptLock, decoder->decodedImageCallbackLock };
    if (!pixelBuffer) {
        ASSERT_NOT_REACHED();
        return;
    }

    if (decoder->decoderCallback) {
        decoder->decoderCallback(VideoFrameCV::create(MediaTime { timeStampNs, 1000000000 }, decoder->isMirrored, decoder->rotation, WTF::move(pixelBuffer)), timeStamp);
        return;
    }

    if (!decoder->decodedImageCallback)
        return;

    webrtc::videoDecoderTaskComplete(decoder->decodedImageCallback, timeStamp, pixelBuffer.get());
}

NODELETE static inline webrtc::VideoCodecType toWebRTCCodecType(WebCore::VideoCodecType type)
{
    switch (type) {
    case WebCore::VideoCodecType::H264:
        return webrtc::kVideoCodecH264;
    case WebCore::VideoCodecType::H265:
        return webrtc::kVideoCodecH265;
    case WebCore::VideoCodecType::VP9:
        return webrtc::kVideoCodecVP9;
    case WebCore::VideoCodecType::AV1:
        return webrtc::kVideoCodecAV1;
    }
}

LibWebRTCCodecs::Encoder* LibWebRTCCodecs::createEncoder(WebCore::VideoCodecType type, const std::map<std::string, std::string>& parameters)
{
    // Should be called from libwebrtc encoding thread.
    ASSERT(!isMainRunLoop());
    ASSERT(!workQueue().isCurrent());

    return createEncoderInternal(type, { }, parameters, true, true, VideoEncoderScalabilityMode::L1T1, { }, [](auto*) { });
}

#if ENABLE(WEB_CODECS)
void LibWebRTCCodecs::createEncoderAndWaitUntilInitialized(WebCore::VideoCodecType type, const String& codec, const std::map<std::string, std::string>& parameters, const VideoEncoder::Config& config, Function<void(Encoder*)>&& callback)
{
    createEncoderInternal(type, codec, parameters, config.isRealtime, config.useAnnexB, config.scalabilityMode, { static_cast<int>(config.width), static_cast<int>(config.height) }, [config, callback = WTF::move(callback)](auto* encoder) {
        if (encoder) {
            // Encoders use kbps bit rates.
            Ref libWebRTCCodecs = WebProcess::singleton().libWebRTCCodecs();
            assertIsCurrent(libWebRTCCodecs->workQueue());
            libWebRTCCodecs->initializeEncoder(*encoder, config.width, config.height, config.bitRate / 1000, 2 * config.bitRate / 1000, 0, config.frameRate);
            libWebRTCCodecs->setEncodeRates(*encoder, config.bitRate / 1000, config.frameRate);
        }
        callback(encoder);
    });
}
#endif // ENABLE(WEB_CODECS)

LibWebRTCCodecs::Encoder::PendingFrame::PendingFrame(std::unique_ptr<webrtc::VideoFrame>&& videoFrame, bool shouldEncodeAsKeyFrame)
    : videoFrame(WTF::move(videoFrame))
    , shouldEncodeAsKeyFrame(shouldEncodeAsKeyFrame)
{
}
LibWebRTCCodecs::Encoder::PendingFrame::PendingFrame(PendingFrame&&) = default;
LibWebRTCCodecs::Encoder::PendingFrame& LibWebRTCCodecs::Encoder::PendingFrame::operator=(PendingFrame&&) = default;
LibWebRTCCodecs::Encoder::PendingFrame::~PendingFrame() = default;

static void createRemoteEncoder(LibWebRTCCodecs::Encoder& encoder, IPC::Connection& connection, const Vector<std::pair<String, String>>& parameters, Function<void(bool)>&& callback)
{
    connection.sendWithAsyncReplyOnDispatcher(Messages::LibWebRTCCodecsProxy::CreateEncoder { encoder.identifier, encoder.type, encoder.codec, parameters, encoder.isRealtime, encoder.scalabilityMode, encoder.size }, protect(WebProcess::singleton().libWebRTCCodecs().workQueue()), WTF::move(callback), 0);
}

LibWebRTCCodecs::Encoder* LibWebRTCCodecs::createEncoderInternal(WebCore::VideoCodecType type, const String& codec, const std::map<std::string, std::string>& formatParameters, bool isRealtime, bool useAnnexB, VideoEncoderScalabilityMode scalabilityMode, WebCore::IntSize size, Function<void(Encoder*)>&& callback)
{
    auto encoder = makeUnique<Encoder>(VideoEncoderIdentifier::generate(), type, codec, useAnnexB, isRealtime, scalabilityMode, size);
    auto* result = encoder.get();

    auto parameters = WTF::map(formatParameters, [](auto& entry) {
        return std::pair { String::fromUTF8(entry.first), String::fromUTF8(entry.second) };
    });

    ensureGPUProcessConnectionAndDispatchToThread([this, protectedThis = Ref { *this }, encoder = WTF::move(encoder), parameters = WTF::move(parameters), callback = WTF::move(callback)]() mutable {
        assertIsCurrent(workQueue());

        auto connection = [&]() -> Ref<IPC::Connection> {
            Locker locker { m_connectionLock };
            return *m_connection;
        }();

        {
            Locker locker { m_encodersConnectionLock };
            createRemoteEncoder(*encoder, connection.get(), parameters, [identifier = encoder->identifier, callback = WTF::move(callback)](bool result) mutable {
                if (!result) {
                    callback(nullptr);
                    return;
                }

                Ref codecs = WebProcess::singleton().libWebRTCCodecs();
                assertIsCurrent(codecs->workQueue());
                callback(borrow(codecs->m_encoders)->get(identifier));
            });
            setEncoderConnection(*encoder, connection.copyRef());
        }

        encoder->parameters = WTF::move(parameters);
        auto encoderIdentifier = encoder->identifier;
        ASSERT(!m_encoders.contains(encoderIdentifier));
        m_encoders.add(encoderIdentifier, WTF::move(encoder));
    });
    return result;
}

int32_t LibWebRTCCodecs::releaseEncoder(Encoder& encoder)
{
#if ASSERT_ENABLED
    {
        Locker locker { encoder.encodedImageCallbackLock };
        ASSERT(!encoder.encodedImageCallback);
    }
#endif
    ensureGPUProcessConnectionAndDispatchToThread([this, protectedThis = Ref { *this }, encoderIdentifier = encoder.identifier] {
        assertIsCurrent(workQueue());

        ASSERT(m_encoders.contains(encoderIdentifier));
        auto encoder = m_encoders.take(encoderIdentifier);

        Locker locker { m_encodersConnectionLock };
        protect(encoderConnection(*encoder))->send(Messages::LibWebRTCCodecsProxy::ReleaseEncoder { encoderIdentifier }, 0);

        gpuProcessConnectionMayNoLongerBeNeeded();
    });
    return 0;
}

int32_t LibWebRTCCodecs::initializeEncoder(Encoder& encoder, uint16_t width, uint16_t height, unsigned startBitRate, unsigned maxBitRate, unsigned minBitRate, uint32_t maxFrameRate)
{
    ASSERT(!isMainRunLoop());

    Locker locker { m_encodersConnectionLock };

    setEncoderInitializationData(encoder, EncoderInitializationData { width, height, startBitRate, maxBitRate, minBitRate, maxFrameRate });
    if (RefPtr connection = encoderConnection(encoder))
        connection->send(Messages::LibWebRTCCodecsProxy::InitializeEncoder { encoder.identifier, width, height, startBitRate, maxBitRate, minBitRate, maxFrameRate }, 0);

    return 0;
}

template<typename Frame> RefPtr<LibWebRTCCodecs::FramePromise> LibWebRTCCodecs::encodeFrameInternal(Encoder& encoder, const Frame& frame, bool shouldEncodeAsKeyFrame, WebCore::VideoFrame::Rotation rotation, bool isMirrored, MediaTime mediaTime, int64_t timestamp, std::optional<uint64_t> duration)
{
    Locker locker { m_encodersConnectionLock };
    return encodeFrameInternalWithLock(encoder, frame, shouldEncodeAsKeyFrame, rotation, isMirrored, mediaTime, timestamp, duration);
}

static WebCore::PlatformVideoColorSpace frameColorSpace(const webrtc::VideoFrame& frame)
{
    return colorSpaceFromLibWebRTCVideoFrame(frame).value_or(WebCore::PlatformVideoColorSpace { });
}

static WebCore::PlatformVideoColorSpace frameColorSpace(const WebCore::VideoFrame& frame)
{
    return frame.colorSpace();
}

template<typename Frame> RefPtr<LibWebRTCCodecs::FramePromise> LibWebRTCCodecs::encodeFrameInternalWithLock(Encoder& encoder, const Frame& frame, bool shouldEncodeAsKeyFrame, WebCore::VideoFrame::Rotation rotation, bool isMirrored, MediaTime mediaTime, int64_t timestamp, std::optional<uint64_t> duration)
{
    RefPtr connection = encoderConnection(encoder);
    ASSERT(connection);
    if (!connection) {
        RELEASE_LOG_ERROR(WebRTC, "No connection to encode frame");
        return nullptr;
    }

    auto buffer = encoder.sharedVideoFrameWriter.writeBuffer(frame, *connection,
        [&](auto& semaphore) { connection->send(Messages::LibWebRTCCodecsProxy::SetSharedVideoFrameSemaphore { encoder.identifier, semaphore }, 0); },
        [&](SharedMemory::Handle&& handle) { connection->send(Messages::LibWebRTCCodecsProxy::SetSharedVideoFrameMemory { encoder.identifier, WTF::move(handle) }, 0); });
    if (!buffer)
        return nullptr;

    bool shouldIgnoreAlpha = false;
    SharedVideoFrame sharedVideoFrame { mediaTime, isMirrored, rotation, frameColorSpace(frame), shouldIgnoreAlpha, WTF::move(*buffer) };
    auto promise = connection->sendWithPromisedReply(Messages::LibWebRTCCodecsProxy::EncodeFrame { encoder.identifier, WTF::move(sharedVideoFrame), timestamp, duration, shouldEncodeAsKeyFrame });
    return promise->whenSettled(workQueue(), [] (auto&& result) mutable {
        if (!result)
            return FramePromise::createAndReject("Encoding task did not complete"_s);

        if (!*result)
            return FramePromise::createAndReject("Encoding task failed"_s);

        return FramePromise::createAndResolve();
    });
}

int32_t LibWebRTCCodecs::encodeFrame(Encoder& encoder, const webrtc::VideoFrame& frame, bool shouldEncodeAsKeyFrame)
{
    Locker locker { m_encodersConnectionLock };
    RefPtr connection = encoderConnection(encoder);
    if (!connection) {
        encoder.pendingFrames.append(Encoder::PendingFrame { std::make_unique<webrtc::VideoFrame>(frame), shouldEncodeAsKeyFrame });
        return WEBRTC_VIDEO_CODEC_OK;
    }

    auto promise = encodeFrameInternalWithLock(encoder, frame, shouldEncodeAsKeyFrame, toVideoRotation(frame.rotation()), false, MediaTime::createWithDouble(Seconds::fromMicroseconds(frame.timestamp_us()).value()), frame.rtp_timestamp(), { });
    return promise ? WEBRTC_VIDEO_CODEC_OK : WEBRTC_VIDEO_CODEC_ERROR;
}

Ref<LibWebRTCCodecs::FramePromise> LibWebRTCCodecs::encodeFrame(Encoder& encoder, const WebCore::VideoFrame& frame, int64_t timestamp, std::optional<uint64_t> duration, bool shouldEncodeAsKeyFrame)
{
    auto promise = encodeFrameInternal(encoder, frame, shouldEncodeAsKeyFrame, frame.rotation(), frame.isMirrored(), frame.presentationTime(), timestamp, duration);
    return promise ? promise.releaseNonNull() : FramePromise::createAndReject("Encoding task did not complete"_s);
}

Ref<GenericPromise> LibWebRTCCodecs::flushEncoder(Encoder& encoder)
{
    Locker locker { m_encodersConnectionLock };
    RefPtr connection = encoderConnection(encoder);
    if (!connection)
        return GenericPromise::createAndResolve();

    return connection->sendWithPromisedReply(Messages::LibWebRTCCodecsProxy::FlushEncoder { encoder.identifier })->whenSettled(workQueue(), [] (auto&&) {
        return GenericPromise::createAndResolve();
    });
}

void LibWebRTCCodecs::registerEncodeFrameCallback(Encoder& encoder, void* encodedImageCallback)
{
    ASSERT(!isMainRunLoop());

    Locker locker { encoder.encodedImageCallbackLock };

    ASSERT(!encoder.encoderCallback);
    encoder.encodedImageCallback = encodedImageCallback;
}

void LibWebRTCCodecs::registerEncodedVideoFrameCallback(Encoder& encoder, EncoderCallback&& callback)
{
    Locker locker { encoder.encodedImageCallbackLock };

    ASSERT(!encoder.encodedImageCallback);
    encoder.encoderCallback = WTF::move(callback);
}

#if ENABLE(WEB_CODECS)
void LibWebRTCCodecs::registerEncoderDescriptionCallback(Encoder& encoder, DescriptionCallback&& callback)
{
    Locker locker { encoder.encodedImageCallbackLock };

    ASSERT(!encoder.encodedImageCallback);
    encoder.descriptionCallback = WTF::move(callback);
}
#endif

RefPtr<GenericPromise> LibWebRTCCodecs::setEncodeRates(Encoder& encoder, uint32_t bitRateInKbps, uint32_t frameRate)
{
    Locker locker { m_encodersConnectionLock };

    auto& data = encoderInitializationData(encoder);
    ASSERT(data);
    if (!data) {
        RELEASE_LOG_ERROR(WebRTC, "Unexpected LibWebRTCCodecs::setEncodeRates call");
        return nullptr;
    }

    data->startBitRate = bitRateInKbps;
    data->maxFrameRate = frameRate;

    RefPtr connection = encoderConnection(encoder);
    if (!connection)
        return nullptr;

    return connection->sendWithPromisedReply(Messages::LibWebRTCCodecsProxy::SetEncodeRates { encoder.identifier, bitRateInKbps, frameRate })->whenSettled(workQueue(), [] (auto&&) {
        return GenericPromise::createAndResolve();
    });
}

static webrtc::WebKitEncodedVideoRotation toWebKitEncodedVideoRotation(WebCore::VideoFrameRotation rotation)
{
    switch (rotation) {
    case WebCore::VideoFrameRotation::None:
        return webrtc::WebKitEncodedVideoRotation::kVideoRotation_0;
    case WebCore::VideoFrameRotation::UpsideDown:
        return webrtc::WebKitEncodedVideoRotation::kVideoRotation_180;
    case WebCore::VideoFrameRotation::Right:
        return webrtc::WebKitEncodedVideoRotation::kVideoRotation_90;
    case WebCore::VideoFrameRotation::Left:
        return webrtc::WebKitEncodedVideoRotation::kVideoRotation_270;
    }
    ASSERT_NOT_REACHED();
    return webrtc::WebKitEncodedVideoRotation::kVideoRotation_0;
}

static webrtc::WebKitEncodedFrameInfo toWebKitEncodedFrameInfo(const WebCore::GPUVideoEncoderFrameInfo& info, LibWebRTCCodecs::Encoder& encoder, std::span<const uint8_t> data)
{
    webrtc::WebKitEncodedFrameInfo webrtcInfo {
        .width = info.width,
        .height = info.height,
        .timeStamp = info.timeStamp,
        .duration = info.duration,
        .captureTimeMS = info.captureTimeMS,
        .frameType = info.isKeyFrame ? webrtc::VideoFrameType::kVideoFrameKey : webrtc::VideoFrameType::kVideoFrameDelta,
        .rotation = toWebKitEncodedVideoRotation(info.rotation),
        .contentType = info.isScreenshare ? webrtc::VideoContentType::SCREENSHARE : webrtc::VideoContentType::UNSPECIFIED,
        .completeFrame = true,
        .qp = info.qp,
        .temporalIndex = info.temporalIndex ? static_cast<int>(*info.temporalIndex) : -1,
    };

    switch (encoder.type) {
    case WebCore::VideoCodecType::H264:
        encoder.h264BitstreamParser.parseBitstream(data);
        if (auto qp = encoder.h264BitstreamParser.lastSliceQP())
            webrtcInfo.qp = *qp;
        break;
    case WebCore::VideoCodecType::H265:
        encoder.hevcBitstreamParser.parseBitstream(data);
        if (auto qp = encoder.hevcBitstreamParser.lastSliceQP())
            webrtcInfo.qp = *qp;
        break;
    case WebCore::VideoCodecType::VP9:
    case WebCore::VideoCodecType::AV1:
        break;
    }

    return webrtcInfo;
}

NODELETE static bool needsAnnexBConversion(const LibWebRTCCodecs::Encoder& encoder)
{
    if (!encoder.useAnnexB)
        return false;

    switch (encoder.type) {
    case WebCore::VideoCodecType::H264:
    case WebCore::VideoCodecType::H265:
        return true;
    case WebCore::VideoCodecType::VP9:
    case WebCore::VideoCodecType::AV1:
        return false;
    }
    ASSERT_NOT_REACHED();
    return false;
}

static std::optional<Vector<uint8_t>> annexBParameterSets(WebCore::VideoCodecType type, std::span<const uint8_t> description)
{
    switch (type) {
    case WebCore::VideoCodecType::H264:
        return WebCore::annexBParameterSetsFromAVCDecoderConfigurationRecord(description);
    case WebCore::VideoCodecType::H265:
        return WebCore::annexBParameterSetsFromHEVCDecoderConfigurationRecord(description);
    case WebCore::VideoCodecType::VP9:
    case WebCore::VideoCodecType::AV1:
        break;
    }
    ASSERT_NOT_REACHED();
    return { };
}

void LibWebRTCCodecs::completedEncoding(VideoEncoderIdentifier identifier, std::span<const uint8_t> lengthPrefixedOrRawData, const WebCore::GPUVideoEncoderFrameInfo& info)
{
    assertIsCurrent(workQueue());

    // FIXME: Do error logging.
    Borrow encoders { m_encoders };
    auto* encoder = encoders->get(identifier);
    if (!encoder)
        return;

    std::optional<Vector<uint8_t>> convertedData;
    if (needsAnnexBConversion(*encoder)) {
        if (info.isKeyFrame && encoder->annexBParameterSets.isEmpty()) {
            RELEASE_LOG_ERROR(WebRTC, "LibWebRTCCodecs::completedEncoding missing parameter sets for key frame");
            return;
        }
        convertedData = WebCore::lengthPrefixedToAnnexB(lengthPrefixedOrRawData, info.isKeyFrame ? borrow(encoder->annexBParameterSets)->span() : std::span<const uint8_t> { });
        if (!convertedData) {
            RELEASE_LOG_ERROR(WebRTC, "LibWebRTCCodecs::completedEncoding failed converting frame to Annex B");
            return;
        }
    }
    const auto annexBData = WTF::move(convertedData);
    auto data = annexBData ? annexBData->span() : lengthPrefixedOrRawData;

    if (!encoder->encodedImageCallbackLock.tryLock())
        return;

    Locker locker { AdoptLock, encoder->encodedImageCallbackLock };

    if (encoder->encoderCallback) {
        auto temporalIndex = info.temporalIndex ? std::make_optional<unsigned>(*info.temporalIndex) : std::nullopt;
        encoder->encoderCallback(data, info.isKeyFrame, info.timeStamp, info.duration, temporalIndex, info.rotation, info.isMirrored);
        return;
    }

    if (!encoder->encodedImageCallback)
        return;

    ASSERT(encoder->useAnnexB);
    auto webKitInfo = toWebKitEncodedFrameInfo(info, *encoder, data);
    webrtc::encoderVideoTaskComplete(encoder->encodedImageCallback, toWebRTCCodecType(encoder->type), data.data(), data.size(), webKitInfo);
}

void LibWebRTCCodecs::setEncodingConfiguration(WebKit::VideoEncoderIdentifier identifier, std::span<const uint8_t> description, std::optional<WebCore::PlatformVideoColorSpace> colorSpace)
{
    assertIsCurrent(workQueue());

    // FIXME: Do error logging.
    Borrow encoders { m_encoders };
    auto* encoder = encoders->get(identifier);
    if (!encoder)
        return;

    if (needsAnnexBConversion(*encoder)) {
        auto parameterSets = annexBParameterSets(encoder->type, description);
        RELEASE_LOG_ERROR_IF(!parameterSets, WebRTC, "LibWebRTCCodecs::setEncodingConfiguration failed getting parameter sets");
        encoder->annexBParameterSets = WTF::move(parameterSets).value_or(Vector<uint8_t> { });
        description = { };
    }

    if (!encoder->encodedImageCallbackLock.tryLock())
        return;

    Locker locker { AdoptLock, encoder->encodedImageCallbackLock };

#if ENABLE(WEB_CODECS)
    if (encoder->descriptionCallback) {
        std::optional<Vector<uint8_t>> decoderDescriptionData;
        if (description.size())
            decoderDescriptionData = Vector<uint8_t> { description };
        encoder->descriptionCallback(WebCore::VideoEncoderActiveConfiguration { { }, { }, { }, { }, { }, WTF::move(decoderDescriptionData), WTF::move(colorSpace) });
    }
#endif
}

CVPixelBufferPoolRef LibWebRTCCodecs::pixelBufferPool(size_t width, size_t height, OSType type)
{
    if (!m_pixelBufferPool || m_pixelBufferPoolWidth != width || m_pixelBufferPoolHeight != height) {
        m_pixelBufferPool = nullptr;
        m_pixelBufferPoolWidth = 0;
        m_pixelBufferPoolHeight = 0;
        if (auto pool = WebCore::createIOSurfaceCVPixelBufferPool(width, height, type)) {
            m_pixelBufferPool = WTF::move(*pool);
            m_pixelBufferPoolWidth = width;
            m_pixelBufferPoolHeight = height;
        }
    }
    return m_pixelBufferPool.get();
}

void LibWebRTCCodecs::clearConnection()
{
    ASSERT(isMainRunLoop());

    Locker locker { m_connectionLock };
    RefPtr connection = std::exchange(m_connection, nullptr);
    if (!connection)
        return;

    connection->removeWorkQueueMessageReceiver(Messages::LibWebRTCCodecs::messageReceiverName());
    if (!m_needsGPUProcessConnection)
        return;

    ensureGPUProcessConnectionOnMainThreadWithLock();
    m_queue->dispatch([this, protectedThis = Ref { *this }, connection = m_connection]() {
        assertIsCurrent(workQueue());
        {
            Locker locker { m_connectionLock };
            for (auto& decoder : borrow(m_decoders).values()) {
                createRemoteDecoder(*decoder, *connection, m_useRemoteFrames, m_enableAdditionalLogging, decoder->colorSpaceOverride, [](auto) { });
                setDecoderConnection(*decoder, connection.get());
            }
        }

        // In case we are waiting for GPUProcess, let's end the wait to not deadlock.
        for (auto& encoder : borrow(m_encoders).values())
            encoder->sharedVideoFrameWriter.disable();

        Locker locker { m_encodersConnectionLock };
        for (auto& encoder : borrow(m_encoders).values()) {
            createRemoteEncoder(*encoder, *connection, encoder->parameters, [](bool) { });
            setEncoderConnection(*encoder, *connection);
        }
    });
}

void LibWebRTCCodecs::setLoggingLevel(WTFLogLevel level)
{
    m_loggingLevel = level;

    Locker locker { m_connectionLock };
    if (RefPtr connection = m_connection)
        connection->send(Messages::LibWebRTCCodecsProxy::SetRTCLoggingLevel(level), 0);
}

IPC::Connection* LibWebRTCCodecs::encoderConnection(Encoder& encoder)
{
    return encoder.connection.get();
}

void LibWebRTCCodecs::setEncoderConnection(Encoder& encoder, Ref<IPC::Connection>&& connection)
{
    encoder.connection = WTF::move(connection);
    encoder.sharedVideoFrameWriter = { };

    if (auto& data = encoderInitializationData(encoder))
        protect(encoder.connection)->send(Messages::LibWebRTCCodecsProxy::InitializeEncoder { encoder.identifier, data->width, data->height, data->startBitRate, data->maxBitRate, data->minBitRate, data->maxFrameRate }, 0);

    const Vector frames = std::exchange(encoder.pendingFrames, { });
    for (auto& frame : frames)
        encodeFrameInternalWithLock(encoder, *frame.videoFrame, frame.shouldEncodeAsKeyFrame, toVideoRotation(frame.videoFrame->rotation()), false, MediaTime::createWithDouble(Seconds::fromMicroseconds(frame.videoFrame->timestamp_us()).value()), frame.videoFrame->rtp_timestamp(), { });
}

std::optional<LibWebRTCCodecs::EncoderInitializationData>& LibWebRTCCodecs::encoderInitializationData(Encoder& encoder)
{
    return encoder.initializationData;
}

void LibWebRTCCodecs::setEncoderInitializationData(Encoder& encoder, EncoderInitializationData&& data)
{
    encoder.initializationData.emplace(WTF::move(data));
}

IPC::Connection* LibWebRTCCodecs::decoderConnection(Decoder& decoder)
{
    return decoder.connection.get();
}

void LibWebRTCCodecs::setDecoderConnection(Decoder& decoder, RefPtr<IPC::Connection>&& connection)
{
    decoder.connection = WTF::move(connection);
    switch (decoder.waitingFor) {
    case Decoder::WaitingFor::Nothing:
        if (!decoder.softwareDecoder && decoder.videoInfo)
            sendDecoderVideoInfo(decoder);
        break;
    case Decoder::WaitingFor::VideoInfoReply:
        decoder.waitingFor = Decoder::WaitingFor::Nothing;
        sendDecoderVideoInfo(decoder);
        break;
    case Decoder::WaitingFor::SoftwareDecoderCreation:
    case Decoder::WaitingFor::SoftwareDecoderFlush:
        break;
    }
    processPendingDecoderTasks(decoder);
}

}

#endif
