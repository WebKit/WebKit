/*
 * Copyright (C) 2020 Apple Inc. All rights reserved.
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

#pragma once

#if USE(LIBWEBRTC) && PLATFORM(COCOA) && ENABLE(GPU_PROCESS)

#include "Connection.h"
#include "GPUProcessConnection.h"
#include "IPCSemaphore.h"
#include "MessageReceiver.h"
#include "RemoteVideoFrameIdentifier.h"
#include "RemoteVideoFrameProxy.h"
#include "SharedVideoFrame.h"
#include "VideoDecoderIdentifier.h"
#include "VideoEncoderIdentifier.h"
#include "WorkQueueMessageReceiver.h"
#include <WebCore/H264Utilities.h>
#include <WebCore/HEVCUtilities.h>
#include <WebCore/IntSize.h>
#include <WebCore/PlatformVideoColorSpace.h>
#include <WebCore/TrackInfo.h>
#include <WebCore/VideoCodecType.h>
#include <WebCore/VideoDecoder.h>
#include <WebCore/VideoEncoder.h>
#include <WebCore/VideoEncoderScalabilityMode.h>
#include <map>
#include <wtf/Deque.h>
#include <wtf/HashMap.h>
#include <wtf/HashSet.h>
#include <wtf/Lock.h>
#include <wtf/TZoneMalloc.h>
#include <wtf/Variant.h>

using CVPixelBufferPoolRef = struct __CVPixelBufferPool*;

namespace IPC {
class Connection;
class Decoder;
}

namespace webrtc {
class VideoFrame;
}

namespace WebCore {
class SharedBuffer;
enum class VideoFrameRotation : uint16_t;
struct VideoEncoderActiveConfiguration;
struct GPUVideoEncoderFrameInfo;
}

namespace WebKit {

class RemoteVideoFrameObjectHeapProxy;

class LibWebRTCCodecs : public IPC::WorkQueueMessageReceiver<WTF::DestructionThread::Any>, public GPUProcessConnection::Client {
    WTF_MAKE_TZONE_ALLOCATED(LibWebRTCCodecs);
public:
    static Ref<LibWebRTCCodecs> create();
    ~LibWebRTCCodecs();

    static void setCallbacks(bool useGPUProcess, bool useRemoteFrames);
    static void setWebRTCMediaPipelineAdditionalLoggingEnabled(bool);
    static void initializeIfNeeded();

    std::optional<WebCore::VideoCodecType> videoCodecTypeFromWebCodec(const String&);
    std::optional<WebCore::VideoCodecType> videoEncoderTypeFromWebCodec(const String&);

    using FramePromise = NativePromise<void, String>;
    using DecoderCallback = Function<void(RefPtr<WebCore::VideoFrame>&&, int64_t timestamp)>;
    struct Decoder {
        WTF_MAKE_TZONE_ALLOCATED(Decoder);
    public:
        struct EncodedFrame {
            int64_t timeStamp { 0 };
            Ref<WebCore::SharedBuffer> data;
            uint16_t width { 0 };
            uint16_t height { 0 };
            FramePromise::AutoRejectProducer producer;
        };
        struct PendingFlush {
            GenericPromise::AutoRejectProducer producer;
        };

        Decoder(VideoDecoderIdentifier identifier, WebCore::VideoCodecType type, const String& codec, bool isAnnexB, std::optional<WebCore::PlatformVideoColorSpace>&& colorSpaceOverride, WebCore::VideoFrameRotation rotation, bool isMirrored)
            : identifier(identifier)
            , type(type)
            , codec(codec.isolatedCopy())
            , isAnnexB(isAnnexB)
            , rotation(rotation)
            , isMirrored(isMirrored)
            , colorSpaceOverride(WTF::move(colorSpaceOverride))
        { }

        VideoDecoderIdentifier identifier;
        const WebCore::VideoCodecType type;
        const String codec;
        const bool isAnnexB { false };
        const WebCore::VideoFrameRotation rotation;
        const bool isMirrored { false };
        std::optional<WebCore::PlatformVideoColorSpace> colorSpaceOverride;
        void* decodedImageCallback WTF_GUARDED_BY_LOCK(decodedImageCallbackLock) { nullptr };
        DecoderCallback decoderCallback WTF_GUARDED_BY_LOCK(decodedImageCallbackLock);
        Lock decodedImageCallbackLock;
        bool hasError { false };
        enum class WaitingFor : uint8_t { Nothing, VideoInfoReply, SoftwareDecoderCreation, SoftwareDecoderFlush };
        WaitingFor waitingFor { WaitingFor::Nothing };
        RefPtr<IPC::Connection> connection;
        RefPtr<WebCore::VideoInfo> videoInfo;
        RefPtr<WebCore::VideoDecoder> softwareDecoder;
        Deque<Variant<EncodedFrame, PendingFlush>> pendingTasks;
    };

    Decoder* createDecoder(WebCore::VideoCodecType, bool isAnnexB = false);
    void createDecoderAndWaitUntilReady(WebCore::VideoCodecType, const String& codec, bool isAnnexB, std::optional<WebCore::PlatformVideoColorSpace>&& colorSpaceOverride, WebCore::VideoFrameRotation, bool isMirrored, Function<void(Decoder*)>&&);

    int32_t releaseDecoder(Decoder&);
    Ref<GenericPromise> flushDecoder(Decoder&);
    void setDecoderFormatDescription(Decoder&, std::span<const uint8_t>, uint16_t width, uint16_t height);
    int32_t decodeWebRTCFrame(Decoder&, int64_t timeStamp, std::span<const uint8_t>, uint16_t width, uint16_t height, std::optional<WebCore::PlatformVideoColorSpace>&& = std::nullopt);
    Ref<FramePromise> decodeFrame(Decoder&, int64_t timeStamp, Ref<WebCore::SharedBuffer>&&);
    void registerDecodeFrameCallback(Decoder&, void* decodedImageCallback);
    void registerDecodedVideoFrameCallback(Decoder&, DecoderCallback&&);

#if ENABLE(WEB_CODECS)
    using DescriptionCallback = Function<void(WebCore::VideoEncoderActiveConfiguration&&)>;
#endif
    using EncoderCallback = Function<void(std::span<const uint8_t>, bool isKeyFrame, int64_t timestamp, std::optional<uint64_t> duration, std::optional<unsigned> temporalIndex, WebCore::VideoFrameRotation, bool isMirrored)>;
    struct EncoderInitializationData {
        uint16_t width;
        uint16_t height;
        unsigned startBitRate;
        unsigned maxBitRate;
        unsigned minBitRate;
        uint32_t maxFrameRate;
    };
    struct Encoder {
        WTF_MAKE_TZONE_ALLOCATED(Encoder);
    public:
        explicit Encoder(VideoEncoderIdentifier identifier, WebCore::VideoCodecType type, const String& codec, bool useAnnexB, bool isRealtime, WebCore::VideoEncoderScalabilityMode scalabilityMode, WebCore::IntSize size, bool keepAlpha)
            : identifier(identifier)
            , type(type)
            , codec(codec.isolatedCopy())
            , useAnnexB(useAnnexB)
            , isRealtime(isRealtime)
            , scalabilityMode(scalabilityMode)
            , size(size)
            , keepAlpha(keepAlpha)
        {
        }

        struct PendingFrame {
            PendingFrame(std::unique_ptr<webrtc::VideoFrame>&&, bool shouldEncodeAsKeyFrame);
            PendingFrame(PendingFrame&&);
            PendingFrame& operator=(PendingFrame&&);
            ~PendingFrame();

            std::unique_ptr<webrtc::VideoFrame> videoFrame;
            bool shouldEncodeAsKeyFrame { false };
        };

        const VideoEncoderIdentifier identifier;
        const WebCore::VideoCodecType type;
        const String codec;
        const bool useAnnexB { true };
        const bool isRealtime { true };
        const WebCore::VideoEncoderScalabilityMode scalabilityMode { WebCore::VideoEncoderScalabilityMode::L1T1 };
        const WebCore::IntSize size;
        const bool keepAlpha { false };

        Vector<std::pair<String, String>> parameters;
        std::optional<EncoderInitializationData> initializationData;
        Vector<PendingFrame> pendingFrames;
        void* encodedImageCallback WTF_GUARDED_BY_LOCK(encodedImageCallbackLock) { nullptr };
        EncoderCallback encoderCallback WTF_GUARDED_BY_LOCK(encodedImageCallbackLock);
#if ENABLE(WEB_CODECS)
        DescriptionCallback descriptionCallback WTF_GUARDED_BY_LOCK(encodedImageCallbackLock);
#endif
        Lock encodedImageCallbackLock;
        RefPtr<IPC::Connection> connection;
        SharedVideoFrameWriter sharedVideoFrameWriter;
        WebCore::H264BitstreamParser h264BitstreamParser; // Used in LibWebRTCCodecs work queue.
        WebCore::HEVCBitstreamParser hevcBitstreamParser; // Used in LibWebRTCCodecs work queue.
    };

    Encoder* createEncoder(WebCore::VideoCodecType, const std::map<std::string, std::string>&);
#if ENABLE(WEB_CODECS)
    void createEncoderAndWaitUntilInitialized(WebCore::VideoCodecType, const String& codec, const std::map<std::string, std::string>&, const WebCore::VideoEncoder::Config&, Function<void(Encoder*)>&&);
#endif
    int32_t releaseEncoder(Encoder&);
    int32_t initializeEncoder(Encoder&, uint16_t width, uint16_t height, unsigned startBitrate, unsigned maxBitrate, unsigned minBitrate, uint32_t maxFramerate);
    Ref<FramePromise> encodeFrame(Encoder&, const WebCore::VideoFrame&, int64_t timestamp, std::optional<uint64_t> duration, bool shouldEncodeAsKeyFrame);
    int32_t encodeFrame(Encoder&, const webrtc::VideoFrame&, bool shouldEncodeAsKeyFrame);
    Ref<GenericPromise> flushEncoder(Encoder&);
    void registerEncodeFrameCallback(Encoder&, void* encodedImageCallback);
    void registerEncodedVideoFrameCallback(Encoder&, EncoderCallback&&);
#if ENABLE(WEB_CODECS)
    void registerEncoderDescriptionCallback(Encoder&, DescriptionCallback&&);
#endif
    RefPtr<GenericPromise> setEncodeRates(Encoder&, uint32_t bitRateInKbps, uint32_t frameRate);

    CVPixelBufferPoolRef pixelBufferPool(size_t width, size_t height, OSType);

    void didReceiveMessage(IPC::Connection&, IPC::Decoder&) final;

    void setVP9HardwareSupportForTesting(std::optional<bool> value) { m_vp9HardwareSupportForTesting = value; }
    void setVP9VTBSupport(bool isSupportingVP9HardwareDecoder) { m_isSupportingVP9HardwareDecoder = isSupportingVP9HardwareDecoder; }
    bool isSupportingVP9HardwareDecoder() const { return m_vp9HardwareSupportForTesting.value_or(m_isSupportingVP9HardwareDecoder); }
    void setLoggingLevel(WTFLogLevel);

#if ENABLE(AV1)
    void setHasAV1HardwareDecoder(bool);
#endif
    bool hasAV1HardwareDecoder() const { return m_hasAV1HardwareDecoder; }

    void ref() const final { return IPC::WorkQueueMessageReceiver<WTF::DestructionThread::Any>::ref(); }
    void deref() const final { return IPC::WorkQueueMessageReceiver<WTF::DestructionThread::Any>::deref(); }
    ThreadSafeWeakPtrControlBlock& controlBlock() const final { return IPC::WorkQueueMessageReceiver<WTF::DestructionThread::Any>::controlBlock(); }
    uint32_t weakRefCount() const final { return IPC::WorkQueueMessageReceiver<WTF::DestructionThread::Any>::weakRefCount(); }

    WorkQueue& workQueue() const LIFETIME_BOUND { return m_queue; }

    void clearConnectionForTesting() { clearConnection(); }

private:
    LibWebRTCCodecs();
    void ensureGPUProcessConnectionAndDispatchToThread(Function<void()>&&);
    void ensureGPUProcessConnectionOnMainThreadWithLock() WTF_REQUIRES_LOCK(m_connectionLock);
    NODELETE void gpuProcessConnectionMayNoLongerBeNeeded();

    void failedDecoding(VideoDecoderIdentifier);
    void flushDecoderCompleted(VideoDecoderIdentifier);
    void completedDecoding(IPC::Connection&, VideoDecoderIdentifier, int64_t timeStamp, int64_t timeStampNs, RemoteVideoFrameReference, RemoteVideoFrameProxy::Properties&&);
    // FIXME: Will be removed once RemoteVideoFrameProxy providers are the only ones sending data.
    void completedDecodingCV(VideoDecoderIdentifier, int64_t timeStamp, int64_t timeStampNs, RetainPtr<CVPixelBufferRef>&&);
    void completedEncoding(VideoEncoderIdentifier, std::span<const uint8_t>, const WebCore::GPUVideoEncoderFrameInfo&);
    void flushEncoderCompleted(VideoEncoderIdentifier);
    void setEncodingConfiguration(WebKit::VideoEncoderIdentifier, std::span<const uint8_t>, std::optional<WebCore::PlatformVideoColorSpace>);
    RetainPtr<CVPixelBufferRef> convertToBGRA(CVPixelBufferRef);

    // GPUProcessConnection::Client
    void gpuProcessConnectionDidClose(GPUProcessConnection&) { clearConnection(); }

    void clearConnection();

    NODELETE IPC::Connection* encoderConnection(Encoder&) WTF_REQUIRES_LOCK(m_encodersConnectionLock);
    void setEncoderConnection(Encoder&, Ref<IPC::Connection>&&) WTF_REQUIRES_LOCK(m_encodersConnectionLock);
    std::optional<EncoderInitializationData>& encoderInitializationData(Encoder&) WTF_REQUIRES_LOCK(m_encodersConnectionLock);
    void setEncoderInitializationData(Encoder&, EncoderInitializationData&&) WTF_REQUIRES_LOCK(m_encodersConnectionLock);
    NODELETE IPC::Connection* decoderConnection(Decoder&) WTF_REQUIRES_LOCK(m_connectionLock);
    void setDecoderConnection(Decoder&, RefPtr<IPC::Connection>&&) WTF_REQUIRES_LOCK(m_connectionLock);

    template<typename Buffer> bool copySharedVideoFrame(LibWebRTCCodecs::Encoder&, IPC::Connection&, Buffer&&);

    Decoder* createDecoderInternal(WebCore::VideoCodecType, const String& codec, bool isAnnexB, std::optional<WebCore::PlatformVideoColorSpace>&& colorSpaceOverride, WebCore::VideoFrameRotation, bool isMirrored, Function<void(Decoder(*))>&&);
    Encoder* createEncoderInternal(WebCore::VideoCodecType, const String& codec, const std::map<std::string, std::string>&, bool isRealtime, bool useAnnexB, WebCore::VideoEncoderScalabilityMode, WebCore::IntSize, bool keepAlpha, Function<void(Encoder*)>&&);
    template<typename Frame> RefPtr<FramePromise> encodeFrameInternal(Encoder&, const Frame&, bool shouldEncodeAsKeyFrame, WebCore::VideoFrameRotation, bool isMirrored, MediaTime, int64_t timestamp, std::optional<uint64_t> duration);
    template<typename Frame> RefPtr<FramePromise> encodeFrameInternalWithLock(Encoder&, const Frame&, bool shouldEncodeAsKeyFrame, WebCore::VideoFrameRotation, bool isMirrored, MediaTime, int64_t timestamp, std::optional<uint64_t> duration) WTF_REQUIRES_LOCK(m_encodersConnectionLock);

    template<typename Data> RefPtr<FramePromise> decodeFrameInternal(Decoder&, int64_t timeStamp, Data&&, uint16_t width, uint16_t height);
    template<typename Data> RefPtr<FramePromise> sendFrameToDecoderIfPossible(Decoder&, int64_t timeStamp, const Data&, uint16_t width, uint16_t height) WTF_REQUIRES_LOCK(m_connectionLock);
    Ref<FramePromise> sendFrameToGPUProcess(Decoder&, int64_t timeStamp, std::span<const uint8_t>) WTF_REQUIRES_LOCK(m_connectionLock);
    Ref<FramePromise> sendFrameToSoftwareDecoder(Decoder&, int64_t timeStamp, Ref<WebCore::SharedBuffer>&&, bool isKeyFrame) WTF_REQUIRES_LOCK(m_connectionLock);
    Ref<GenericPromise> sendFlushDecoder(Decoder&) WTF_REQUIRES_LOCK(m_connectionLock);
    void updateDecoderVideoInfo(Decoder&, Ref<WebCore::VideoInfo>&&) WTF_REQUIRES_LOCK(m_connectionLock);
    void sendDecoderVideoInfo(Decoder&) WTF_REQUIRES_LOCK(m_connectionLock);
    void processPendingDecoderTasks(Decoder&) WTF_REQUIRES_LOCK(m_connectionLock);
    void settlePendingDecoderTasks(Decoder&, std::optional<ASCIILiteral> errorMessage) WTF_REQUIRES_LOCK(m_connectionLock);
    void createSoftwareDecoder(VideoDecoderIdentifier, const String& codec, const WebCore::VideoDecoder::Config&);
    void softwareDecoderCreated(VideoDecoderIdentifier, WebCore::VideoDecoder::CreateResult&&);
    void softwareDecoderFlushed(VideoDecoderIdentifier, IPC::Connection& acceptingConnection);
    void softwareDecoderOutput(VideoDecoderIdentifier, std::expected<WebCore::VideoDecoder::DecodedFrame, String>&&);

    HashMap<VideoDecoderIdentifier, std::unique_ptr<Decoder>> m_decoders WTF_GUARDED_BY_CAPABILITY(workQueue());
    Lock m_encodersConnectionLock;
    HashMap<VideoEncoderIdentifier, std::unique_ptr<Encoder>> m_encoders WTF_GUARDED_BY_CAPABILITY(workQueue());

    std::atomic<bool> m_needsGPUProcessConnection;

    Lock m_connectionLock;
    RefPtr<IPC::Connection> m_connection WTF_GUARDED_BY_LOCK(m_connectionLock);
    RefPtr<RemoteVideoFrameObjectHeapProxy> m_videoFrameObjectHeapProxy WTF_GUARDED_BY_LOCK(m_connectionLock);
    Vector<Function<void()>> m_tasksToDispatchAfterEstablishingConnection WTF_GUARDED_BY_LOCK(m_connectionLock);

    const Ref<WorkQueue> m_queue;
    RetainPtr<CVPixelBufferPoolRef> m_pixelBufferPool;
    size_t m_pixelBufferPoolWidth { 0 };
    size_t m_pixelBufferPoolHeight { 0 };
    std::optional<bool> m_vp9HardwareSupportForTesting;
    bool m_isSupportingVP9HardwareDecoder { false };
    std::optional<WTFLogLevel> m_loggingLevel;
    bool m_useGPUProcess { false };
    bool m_useRemoteFrames { false };
    bool m_hasAV1HardwareDecoder { false };
    bool m_enableAdditionalLogging { false };
};

} // namespace WebKit

#endif
