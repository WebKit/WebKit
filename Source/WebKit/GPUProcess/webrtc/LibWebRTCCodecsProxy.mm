/*
 * Copyright (C) 2020-2025 Apple Inc. All rights reserved.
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
#import "LibWebRTCCodecsProxy.h"

#if USE(LIBWEBRTC) && PLATFORM(COCOA) && ENABLE(GPU_PROCESS)

#import "GPUConnectionToWebProcess.h"
#import "GPUProcess.h"
#import "IPCUtilities.h"
#import "LibWebRTCCodecsMessages.h"
#import "LibWebRTCCodecsProxyMessages.h"
#import "Logging.h"
#import "RemoteVideoFrameIdentifier.h"
#import "RemoteVideoFrameObjectHeap.h"
#import "SharedVideoFrame.h"
#import <WebCore/CMUtilities.h>
#import <WebCore/CVUtilities.h>
#import <WebCore/FrameRateMonitor.h>
#import <WebCore/HEVCUtilitiesCocoa.h>
#import <WebCore/LibWebRTCProvider.h>
#import <WebCore/VideoFrameCV.h>
#import <wtf/BlockPtr.h>
#import <wtf/MediaTime.h>
#import <wtf/Scope.h>
#import <wtf/TZoneMallocInlines.h>

WTF_IGNORE_WARNINGS_IN_THIRD_PARTY_CODE_BEGIN

#include <webrtc/webkit_sdk/WebKit/WebKitDecoder.h>

WTF_IGNORE_WARNINGS_IN_THIRD_PARTY_CODE_END

#import <pal/cf/CoreMediaSoftLink.h>
#import <WebCore/CoreVideoSoftLink.h>

#define MESSAGE_CHECK(assertion) MESSAGE_CHECK_BASE(assertion, m_connection)
#define MESSAGE_CHECK_COMPLETION(assertion, completion) MESSAGE_CHECK_COMPLETION_BASE(assertion, m_connection, completion)

namespace WebKit {
using namespace WebCore;

WTF_MAKE_TZONE_ALLOCATED_IMPL(LibWebRTCCodecsProxy);
WTF_MAKE_STRUCT_TZONE_ALLOCATED_IMPL(LibWebRTCCodecsProxy::Encoder);

Ref<LibWebRTCCodecsProxy> LibWebRTCCodecsProxy::create(GPUConnectionToWebProcess& webProcessConnection, SharedPreferencesForWebProcess& sharedPreferencesForWebProcess)
{
    auto instance = adoptRef(*new LibWebRTCCodecsProxy(webProcessConnection, sharedPreferencesForWebProcess));
    instance->initialize();
    return instance;
}

LibWebRTCCodecsProxy::LibWebRTCCodecsProxy(GPUConnectionToWebProcess& webProcessConnection, SharedPreferencesForWebProcess& sharedPreferencesForWebProcess)
    : m_connection(webProcessConnection.connection())
    , m_queue(webProcessConnection.gpuProcess().libWebRTCCodecsQueue())
    , m_videoFrameObjectHeap(webProcessConnection.videoFrameObjectHeap())
    , m_resourceOwner(webProcessConnection.webProcessIdentity())
    , m_sharedPreferencesForWebProcess(sharedPreferencesForWebProcess)
{
    m_queue->dispatch([this, protectedThis = Ref { *this }, sharedPreferencesForWebProcess] {
        m_sharedPreferencesForWebProcess = sharedPreferencesForWebProcess;
    });
}

LibWebRTCCodecsProxy::~LibWebRTCCodecsProxy() = default;

void LibWebRTCCodecsProxy::stopListeningForIPC(Ref<LibWebRTCCodecsProxy>&& refFromConnection)
{
    m_connection->removeWorkQueueMessageReceiver(Messages::LibWebRTCCodecsProxy::messageReceiverName());

    m_queue->dispatch([weakThis = ThreadSafeWeakPtr { *this }, refFromConnection = WTF::move(refFromConnection)] {
        RefPtr protectedThis = weakThis.get();
        if (!protectedThis)
            return;

        assertIsCurrent(protectedThis->workQueue());
        auto decoders = std::exchange(protectedThis->m_decoders, { });
        for (auto& decoder : decoders.values()) {
            while (!decoder.decodingCallbacks.isEmpty())
                decoder.decodingCallbacks.takeFirst()(false);
        }
        decoders.clear();
        auto encoders = std::exchange(protectedThis->m_encoders, { });
        for (auto& encoder : encoders.values()) {
            while (!encoder->encodingCallbacks.isEmpty())
                encoder->encodingCallbacks.takeFirst()(false);
        }
    });
}

void LibWebRTCCodecsProxy::initialize()
{
    m_connection->addWorkQueueMessageReceiver(Messages::LibWebRTCCodecsProxy::messageReceiverName(), m_queue, *this);
}

auto LibWebRTCCodecsProxy::createDecoderCallback(VideoDecoderIdentifier identifier, bool useRemoteFrames, bool enableAdditionalLogging, WebCore::VideoFrameRotation rotation, bool isMirrored)
{
    RefPtr<RemoteVideoFrameObjectHeap> videoFrameObjectHeap;
    if (useRemoteFrames)
        videoFrameObjectHeap = m_videoFrameObjectHeap.ptr();
    std::unique_ptr<FrameRateMonitor> frameRateMonitor;
    if (enableAdditionalLogging) {
        frameRateMonitor = makeUnique<FrameRateMonitor>([identifier](auto info) {
            callOnMainRunLoop([identifier, info] {
                auto frameTime = info.frameTime.secondsSinceEpoch().value();
                auto lastFrameTime = info.lastFrameTime.secondsSinceEpoch().value();
                RELEASE_LOG(WebRTC, "LibWebRTCCodecsProxy decoder %" PRIu64 " generated a video frame at %f, previous frame was at %f, observed frame rate is %f, delay since last frame is %f ms, frame count is %lu", identifier.toUInt64(), frameTime, lastFrameTime, info.observedFrameRate, (frameTime - lastFrameTime) * 1000, info.frameCount);
            });
        });
    }
    return [weakThis = ThreadSafeWeakPtr { *this }, identifier, rotation, isMirrored, connection = m_connection, resourceOwner = m_resourceOwner, videoFrameObjectHeap = WTF::move(videoFrameObjectHeap), frameRateMonitor = WTF::move(frameRateMonitor)](CVPixelBufferRef pixelBuffer, int64_t timeStamp, int64_t timeStampNs, bool isReordered) mutable {
        RefPtr protectedThis = weakThis.get();
        auto scope = makeScopeExit([&, pixelBuffer = retainPtr(pixelBuffer)] {
            if (!protectedThis)
                return;

            bool isGettingReorderedFrame = pixelBuffer && isReordered;
            if (!isGettingReorderedFrame)
                protectedThis->notifyDecoderResult(identifier, pixelBuffer || isReordered);
        });

        if (!pixelBuffer) {
            if (!isReordered)
                connection->send(Messages::LibWebRTCCodecs::FailedDecoding { identifier }, 0);
            return;
        }

        if (frameRateMonitor)
            frameRateMonitor->update();

        auto videoFrame = WebCore::VideoFrameCV::create(MediaTime(timeStampNs, 1), isMirrored, rotation, pixelBuffer);
        if (resourceOwner)
            videoFrame->setOwnershipIdentity(resourceOwner);
        if (!videoFrameObjectHeap) {
            connection->send(Messages::LibWebRTCCodecs::CompletedDecodingCV { identifier, timeStamp, timeStampNs, pixelBuffer }, 0);
            return;
        }

        auto properties = RemoteVideoFrameProxy::properties(videoFrame);
        auto reference = videoFrameObjectHeap->add(WTF::move(videoFrame));
        connection->send(Messages::LibWebRTCCodecs::CompletedDecoding { identifier, timeStamp, timeStampNs, reference, WTF::move(properties) }, 0);
    };
}

std::unique_ptr<WebCore::GPUVideoDecoder> LibWebRTCCodecsProxy::createLocalDecoder(VideoDecoderIdentifier identifier, bool useRemoteFrames, bool enableAdditionalLogging, std::optional<WebCore::PlatformVideoColorSpace>&& colorSpaceOverride, WebCore::VideoFrameRotation rotation, bool isMirrored)
{
    return GPUVideoDecoder::create(makeBlockPtr(createDecoderCallback(identifier, useRemoteFrames, enableAdditionalLogging, rotation, isMirrored)).get(), Ref { workQueue() }, WTF::move(colorSpaceOverride));
}

static bool validateCodecString(WebCore::VideoCodecType codecType, const String& codecString)
{
    // FIXME: Further tighten checks.
    switch (codecType) {
    case WebCore::VideoCodecType::H264: {
        auto parameters = parseAVCCodecParameters(codecString);
        // Limit to High Profile, level 5.2.
        return parameters && parameters->profileIDC <= 100 && parameters->levelIDC <= 52;
    }
    case WebCore::VideoCodecType::H265: {
        auto parameters = parseHEVCCodecParameters(codecString);
        return parameters && validateHEVCParameters(*parameters, false, false);
    }
    case WebCore::VideoCodecType::VP9:
        ASSERT(codecString.startsWith("vp09.0"_s));
        return true;
    case WebCore::VideoCodecType::AV1:
        ASSERT(codecString.startsWith("av01."_s));
        if (!codecString.startsWith("av01."_s) || codecString.length() < 7)
            return false;
        auto profile = codecString[5];
        return (profile == '0' || profile == '1' || profile == '2') && codecString[6] == '.';
    }
    ASSERT_NOT_REACHED();
    return true;
}

void LibWebRTCCodecsProxy::createDecoder(VideoDecoderIdentifier identifier, WebCore::VideoCodecType codecType, const String& codecString, bool useRemoteFrames, bool enableAdditionalLogging, std::optional<WebCore::PlatformVideoColorSpace>&& colorSpaceOverride, WebCore::VideoFrameRotation rotation, bool isMirrored, CompletionHandler<void(bool)>&& callback)
{
    assertIsCurrent(workQueue());

    MESSAGE_CHECK_COMPLETION(!m_decoders.contains(identifier), callback(false));

    if (!codecString.isNull() && !validateCodecString(codecType, codecString)) {
        callback(false);
        return;
    }

    auto decoder = createLocalDecoder(identifier, useRemoteFrames, enableAdditionalLogging, WTF::move(colorSpaceOverride), rotation, isMirrored);
    if (!decoder) {
        callback(false);
        return;
    }

    std::unique_ptr<FrameRateMonitor> frameRateMonitor;
    if (enableAdditionalLogging) {
        frameRateMonitor = makeUnique<FrameRateMonitor>([identifier](auto info) {
            callOnMainRunLoop([identifier, info] {
                auto frameTime = info.frameTime.secondsSinceEpoch().value();
                auto lastFrameTime = info.lastFrameTime.secondsSinceEpoch().value();
                RELEASE_LOG(WebRTC, "LibWebRTCCodecsProxy decoder %" PRIu64 " received a compressed frame at %f, previous frame was at %f, observed frame rate is %f, delay since last frame is %f ms, frame count is %lu", identifier.toUInt64(), frameTime, lastFrameTime, info.observedFrameRate, (frameTime - lastFrameTime) * 1000, info.frameCount);
            });
        });
    }

    auto result = m_decoders.add(identifier,  Decoder { WTF::move(decoder), WTF::move(frameRateMonitor), { } });
    ASSERT_UNUSED(result, result.isNewEntry || IPC::isTestingIPC());
    m_hasEncodersOrDecoders = true;
    callback(true);
}

void LibWebRTCCodecsProxy::releaseDecoder(VideoDecoderIdentifier identifier)
{
    assertIsCurrent(workQueue());
    auto iterator = m_decoders.find(identifier);
    if (iterator == m_decoders.end())
        return;

    m_queue->dispatch([decodingCallbacks = WTF::move(iterator->value.decodingCallbacks)] () mutable {
        while (!decodingCallbacks.isEmpty())
            decodingCallbacks.takeFirst()(-2);
    });

    m_decoders.remove(iterator);
    m_hasEncodersOrDecoders = !m_encoders.isEmpty() || !m_decoders.isEmpty();
}

void LibWebRTCCodecsProxy::flushDecoder(VideoDecoderIdentifier identifier, CompletionHandler<void()>&& completionHandler)
{
    doDecoderTask(identifier, [queue = Ref { m_queue }, &completionHandler](auto& decoder) {
        decoder.webrtcDecoder->flush();
        // FIXME: It would be nice to ASSERT that when executing callback, the decoding task deque is empty.
        queue->dispatch(WTF::move(completionHandler));
    });
}

void LibWebRTCCodecsProxy::setDecoderVideoInfo(VideoDecoderIdentifier identifier, Ref<WebCore::VideoInfo>&& videoInfo, CompletionHandler<void(bool)>&& callback)
{
    assertIsCurrent(workQueue());
    auto iterator = m_decoders.find(identifier);
    if (iterator == m_decoders.end()) {
        callback(false);
        return;
    }

    callback(iterator->value.webrtcDecoder->setVideoInfo(WTF::move(videoInfo)));
}

void LibWebRTCCodecsProxy::setDecoderColorSpaceOverride(VideoDecoderIdentifier identifier, std::optional<WebCore::PlatformVideoColorSpace>&& colorSpaceOverride)
{
    doDecoderTask(identifier, [&](auto& decoder) {
        decoder.webrtcDecoder->setColorSpaceOverride(WTF::move(colorSpaceOverride));
    });
}

void LibWebRTCCodecsProxy::decodeFrame(VideoDecoderIdentifier identifier, int64_t timeStamp, std::span<const uint8_t> data, CompletionHandler<void(bool)>&& callback) WTF_IGNORES_THREAD_SAFETY_ANALYSIS
{
    doDecoderTask(identifier, [identifier, connection = Ref { m_connection }, timeStamp, data, callback = WTF::move(callback)](auto& decoder) mutable {
        if (decoder.frameRateMonitor)
            decoder.frameRateMonitor->update();
        if (decoder.webrtcDecoder->decodeFrame(timeStamp, data)) {
            connection->send(Messages::LibWebRTCCodecs::FailedDecoding { identifier }, 0);
            callback(false);
            return;
        }
        decoder.decodingCallbacks.append(WTF::move(callback));
    });
}

void LibWebRTCCodecsProxy::doDecoderTask(VideoDecoderIdentifier identifier, NOESCAPE const Function<void(Decoder&)>& task)
{
    assertIsCurrent(workQueue());
    auto iterator = m_decoders.find(identifier);
    if (iterator == m_decoders.end())
        return;

    task(iterator->value);
}

static bool validateEncoderConfiguration(WebCore::VideoCodecType codecType, const String& codecString, bool useLowLatency, VideoEncoderScalabilityMode scalabilityMode)
{
    // FIXME: Further tighten checks.
    switch (codecType) {
    case WebCore::VideoCodecType::H264: {
        if (scalabilityMode != VideoEncoderScalabilityMode::L1T1 && scalabilityMode != VideoEncoderScalabilityMode::L1T2)
            return false;

        if (scalabilityMode == VideoEncoderScalabilityMode::L1T2 && !useLowLatency)
            return false;

        if (!codecString.isNull()) {
            auto parameters = parseAVCCodecParameters(codecString);
            // Limit to High Profile, level 5.2.
            return parameters && parameters->profileIDC <= 100 && parameters->levelIDC <= 52;
        }
        return true;
    }
    case WebCore::VideoCodecType::H265: {
        if (scalabilityMode != VideoEncoderScalabilityMode::L1T1)
            return false;

        if (!codecString.isNull()) {
            auto parameters = parseHEVCCodecParameters(codecString);
            return parameters && validateHEVCParameters(*parameters, false, false);
        }
        return true;
    }
    case WebCore::VideoCodecType::VP9:
    case WebCore::VideoCodecType::AV1:
        break;
    }
    ASSERT_NOT_REACHED();
    return true;
}

static constexpr int maximumEncoderDimension = 16384;

static bool validateEncoderSize(WebCore::IntSize size)
{
    return size.width() >= 0 && size.height() >= 0 && size.width() <= maximumEncoderDimension && size.height() <= maximumEncoderDimension;
}

void LibWebRTCCodecsProxy::createEncoder(VideoEncoderIdentifier identifier, WebCore::VideoCodecType codecType, const String& codecString, const Vector<std::pair<String, String>>& parameters, bool useLowLatency, bool useAnnexB, bool keepAlpha, VideoEncoderScalabilityMode scalabilityMode, WebCore::IntSize size, CompletionHandler<void(bool)>&& callback)
{
    assertIsCurrent(workQueue());

    MESSAGE_CHECK_COMPLETION(!m_encoders.contains(identifier), callback(false));

    if (codecType != WebCore::VideoCodecType::H264 && codecType != WebCore::VideoCodecType::H265) {
        callback(false);
        return;
    }

    if (keepAlpha && codecType != WebCore::VideoCodecType::H265) {
        callback(false);
        return;
    }

    if (!validateEncoderConfiguration(codecType, codecString, useLowLatency, scalabilityMode) || !validateEncoderSize(size)) {
        callback(false);
        return;
    }

    auto rgbFramePixelFormat = WebCore::GPUVideoEncoder::pixelFormatForRGBFrames(codecType, parameters, keepAlpha);
    if (!rgbFramePixelFormat) {
        callback(false);
        return;
    }

    auto errorBlock = [weakThis = ThreadSafeWeakPtr { *this }, identifier](bool result) {
        if (RefPtr protectedThis = weakThis.get())
            protectedThis->notifyEncoderResult(identifier, result);
    };
    auto newFrameBlock = [weakThis = ThreadSafeWeakPtr { *this }, connection = m_connection, identifier](std::span<const uint8_t> buffer, const WebCore::GPUVideoEncoderFrameInfo& frameInfo) {
        connection->send(Messages::LibWebRTCCodecs::CompletedEncoding { identifier, buffer, frameInfo }, 0);
        if (RefPtr protectedThis = weakThis.get())
            protectedThis->notifyEncoderResult(identifier, true);
    };
    auto newConfigurationBlock = [connection = m_connection, identifier](std::span<const uint8_t> buffer, const PlatformVideoColorSpace& encoderColorSpace) {
        connection->send(Messages::LibWebRTCCodecs::SetEncodingConfiguration { identifier, buffer, encoderColorSpace }, 0);
    };

    auto encoder = WebCore::GPUVideoEncoder::create({
        .codecType = codecType,
        .useAnnexB = useAnnexB,
        .keepAlpha = keepAlpha,
        .scalabilityMode = scalabilityMode,
        .isLowLatencyEnabled = useLowLatency,
        .size = size,
        .queue = workQueue()
    }, parameters, WTF::move(newFrameBlock), WTF::move(newConfigurationBlock), WTF::move(errorBlock));
    if (!encoder) {
        callback(false);
        return;
    }

    auto result = m_encoders.add(identifier, makeUniqueRef<Encoder>(encoder.releaseNonNull(), makeUniqueRef<SharedVideoFrameReader>(Ref { m_videoFrameObjectHeap }, m_resourceOwner), Deque<CompletionHandler<void(bool)>> { }, codecType, useLowLatency, keepAlpha, *rgbFramePixelFormat));
    ASSERT_UNUSED(result, result.isNewEntry || IPC::isTestingIPC());
    m_hasEncodersOrDecoders = true;
    callback(true);
}

void LibWebRTCCodecsProxy::releaseEncoder(VideoEncoderIdentifier identifier)
{
    assertIsCurrent(workQueue());
    auto encoder = m_encoders.take(identifier);
    if (!encoder)
        return;

    m_queue->dispatch([encodingCallbacks = WTF::move(encoder->encodingCallbacks)] () mutable {
        while (!encodingCallbacks.isEmpty())
            encodingCallbacks.takeFirst()(-2);
    });

    m_hasEncodersOrDecoders = !m_encoders.isEmpty() || !m_decoders.isEmpty();
}

NODELETE static bool validateEncoderInitializationData(WebCore::VideoCodecType codecType, bool useLowLatency, size_t width, size_t height)
{
    switch (codecType) {
    case WebCore::VideoCodecType::H264:
        return !useLowLatency || (width <= 7680 && height <= 4320);
    case WebCore::VideoCodecType::H265:
        return true;
    case WebCore::VideoCodecType::VP9:
        break;
    case WebCore::VideoCodecType::AV1:
        break;
    }
    ASSERT_NOT_REACHED();
    return true;
}

void LibWebRTCCodecsProxy::initializeEncoder(VideoEncoderIdentifier identifier, uint16_t width, uint16_t height, unsigned startBitrate, unsigned maxBitrate, unsigned minBitrate, uint32_t maxFramerate)
{
    assertIsCurrent(workQueue());
    auto* encoder = findEncoder(identifier);
    if (!encoder)
        return;

    if (!validateEncoderInitializationData(encoder->codecType, encoder->useLowLatency, width, height)) {
        encoder->isInvalid = true;
        return;
    }
    encoder->gpuEncoder->initialize(width, height, startBitrate, maxBitrate, minBitrate, maxFramerate);
}

LibWebRTCCodecsProxy::Encoder* LibWebRTCCodecsProxy::findEncoder(VideoEncoderIdentifier identifier)
{
    auto iterator = m_encoders.find(identifier);
    if (iterator == m_encoders.end())
        return nullptr;
    return iterator->value.ptr();
}

static std::optional<OSType> encoderInputPixelFormat(OSType pixelFormat, bool keepAlpha)
{
    if (keepAlpha)
        return PixelBufferConverter::nearestCVPixelFormat(pixelFormat);
    return PixelBufferConverter::pixelFormatWithoutAlpha(pixelFormat);
}

void LibWebRTCCodecsProxy::encodeFrame(VideoEncoderIdentifier identifier, SharedVideoFrame&& sharedVideoFrame, int64_t timeStamp, std::optional<uint64_t> duration, bool shouldEncodeAsKeyFrame, CompletionHandler<void(bool)>&& callback)
{
    assertIsCurrent(workQueue());
    auto* encoder = findEncoder(identifier);
    if (!encoder || encoder->isInvalid) {
        // Make sure to read RemoteVideoFrameReadReference to prevent memory leaks.
        if (std::holds_alternative<RemoteVideoFrameReadReference>(sharedVideoFrame.buffer))
            Ref { m_videoFrameObjectHeap }->get(WTF::move(std::get<RemoteVideoFrameReadReference>(sharedVideoFrame.buffer)));
        callback(false);
        return;
    }

    auto pixelBuffer = encoder->frameReader->readBuffer(WTF::move(sharedVideoFrame.buffer));
    if (!pixelBuffer) {
        callback(false);
        return;
    }

    auto inputPixelFormat = CVPixelBufferGetPixelFormatType(pixelBuffer);
    if (inputPixelFormat == kCVPixelFormatType_32BGRA || inputPixelFormat == kCVPixelFormatType_32ARGB) {
        sharedVideoFrame.colorSpace = srgbAsBT709YUVColorSpace();
        pixelBuffer = encoder->pixelBufferConverter.convert(pixelBuffer, encoder->rgbFramePixelFormat, sharedVideoFrame.colorSpace);
        if (!pixelBuffer) {
            callback(false);
            return;
        }
    } else if (auto pixelFormat = encoderInputPixelFormat(inputPixelFormat, encoder->keepAlpha)) {
        pixelBuffer = encoder->pixelBufferConverter.convert(pixelBuffer, *pixelFormat);
        if (!pixelBuffer) {
            callback(false);
            return;
        }
    }

#if !PLATFORM(MACCATALYST)
    attachColorSpaceToPixelBuffer(sharedVideoFrame.colorSpace, pixelBuffer);
    encoder->encodingCallbacks.append(WTF::move(callback));
    encoder->gpuEncoder->encodeFrame(pixelBuffer.get(), Seconds(sharedVideoFrame.time.toDouble()).nanoseconds(), timeStamp, duration, sharedVideoFrame.rotation, sharedVideoFrame.mirrored, shouldEncodeAsKeyFrame);
#else
    callback(false);
#endif
}

void LibWebRTCCodecsProxy::notifyEncoderResult(VideoEncoderIdentifier identifier, bool result)
{
    m_queue->dispatch([weakThis = ThreadSafeWeakPtr { *this }, identifier, result] {
        RefPtr protectedThis = weakThis.get();
        if (!protectedThis)
            return;

        assertIsCurrent(protectedThis->workQueue());
        if (auto* encoder = protectedThis->findEncoder(identifier))
            encoder->encodingCallbacks.takeFirst()(result);
    });
}

void LibWebRTCCodecsProxy::notifyDecoderResult(VideoDecoderIdentifier identifier, bool result)
{
    m_queue->dispatch([weakThis = ThreadSafeWeakPtr { *this }, identifier, result] {
        RefPtr protectedThis = weakThis.get();
        if (!protectedThis)
            return;

        assertIsCurrent(protectedThis->workQueue());

        auto iterator = protectedThis->m_decoders.find(identifier);
        if (iterator == protectedThis->m_decoders.end())
            return;

        iterator->value.decodingCallbacks.takeFirst()(result);
    });
}

void LibWebRTCCodecsProxy::flushEncoder(VideoEncoderIdentifier identifier, CompletionHandler<void()>&& callback)
{
    assertIsCurrent(workQueue());
    if (auto* encoder = findEncoder(identifier))
        encoder->gpuEncoder->flush();
    // FIXME: It would be nice to ASSERT that when executing callback, the encoding task deque is empty.
    m_queue->dispatch(WTF::move(callback));
}

void LibWebRTCCodecsProxy::setEncodeRates(VideoEncoderIdentifier identifier, uint32_t bitRate, uint32_t frameRate, CompletionHandler<void()>&& callback)
{
    auto scope = makeScopeExit([&] {
        callback();
    });

    assertIsCurrent(workQueue());
    auto* encoder = findEncoder(identifier);
    if (!encoder)
        return;

    encoder->gpuEncoder->setRates(bitRate, frameRate);
}

void LibWebRTCCodecsProxy::setSharedVideoFrameSemaphore(VideoEncoderIdentifier identifier, IPC::Semaphore&& semaphore)
{
    assertIsCurrent(workQueue());
    auto* encoder = findEncoder(identifier);
    if (!encoder)
        return;

    encoder->frameReader->setSemaphore(WTF::move(semaphore));
}

void LibWebRTCCodecsProxy::setSharedVideoFrameMemory(VideoEncoderIdentifier identifier, SharedMemory::Handle&& handle)
{
    assertIsCurrent(workQueue());
    auto* encoder = findEncoder(identifier);
    if (!encoder)
        return;

    encoder->frameReader->setSharedMemory(WTF::move(handle));
}

bool LibWebRTCCodecsProxy::allowsExitUnderMemoryPressure() const
{
    assertIsMainRunLoop();
    return !m_hasEncodersOrDecoders;
}

void LibWebRTCCodecsProxy::setRTCLoggingLevel(WTFLogLevel level)
{
    WebCore::LibWebRTCProvider::setRTCLogging(level);
}

void LibWebRTCCodecsProxy::updateSharedPreferencesForWebProcess(SharedPreferencesForWebProcess sharedPreferencesForWebProcess)
{
    m_queue->dispatch([this, protectedThis = Ref { *this }, sharedPreferencesForWebProcess = WTF::move(sharedPreferencesForWebProcess)] {
        m_sharedPreferencesForWebProcess = sharedPreferencesForWebProcess;
    });
}

}

#undef MESSAGE_CHECK
#undef MESSAGE_CHECK_COMPLETION

#endif
