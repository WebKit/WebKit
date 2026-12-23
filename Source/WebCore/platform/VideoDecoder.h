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

#pragma once

#include <WebCore/PlatformVideoColorSpace.h>
#include <WebCore/ProcessIdentity.h>
#include <WebCore/VideoEncodedData.h>
#include <WebCore/VideoFrame.h>
#include <wtf/CompletionHandler.h>
#include <wtf/NativePromise.h>
#include <wtf/WorkQueue.h>

namespace WebCore {

class VideoFrame;
struct AV1CodecConfigurationRecord;

class VideoDecoder : public ThreadSafeRefCounted<VideoDecoder> {
public:
    WEBCORE_EXPORT virtual ~VideoDecoder();

    enum class HardwareAcceleration : bool { No, Yes };
    enum class HardwareBuffer : bool { No, Yes };
    struct Config {
        Vector<uint8_t> description;
        uint64_t width { 0 };
        uint64_t height { 0 };
        std::optional<PlatformVideoColorSpace> colorSpace;
        HardwareAcceleration decoding { HardwareAcceleration::No };
        HardwareBuffer pixelBuffer { HardwareBuffer::No };
        ProcessIdentity resourceOwner { };
        VideoFrameRotation rotation { VideoFrameRotation::None };
        bool isMirrored { false };
        RefPtr<WorkQueue> preferredQueue { };
    };

    struct DecodedFrame {
        Ref<VideoFrame> frame;
        int64_t timestamp { 0 };
        std::optional<uint64_t> duration;
    };

    NODELETE static bool isLibVPXSupported();
    // Once called, constructing a VideoDecoder is a fatal error and isLibVPXSupported() returns false.
    WEBCORE_EXPORT static void forbidCreation();
    static bool isAV1Supported(const AV1CodecConfigurationRecord&, HardwareAcceleration = HardwareAcceleration::Yes);
#if ENABLE(AV1)
    // Lets the software AV1 decoder output layouts and bit depths other than 8-bit 4:2:0.
    WEBCORE_EXPORT static void setExtendedAV1SoftwareDecoderEnabled(bool);
    static bool isExtendedAV1SoftwareDecoderEnabled();
#endif

    using OutputCallback = Function<void(std::expected<DecodedFrame, String>&&)>;
    using CreateResult = std::expected<Ref<VideoDecoder>, String>;
    using CreatePromise = NativePromise<Ref<VideoDecoder>, String>;
    using CreateCallback = Function<void(CreateResult&&)>;

    using CreatorFunction = Ref<CreatePromise>(*)(const String&, const Config&, OutputCallback&&);
    NODELETE WEBCORE_EXPORT static void setCreatorCallback(CreatorFunction&&);

    static Ref<CreatePromise> create(const String&, const Config&, OutputCallback&&);
#if PLATFORM(COCOA)
    WEBCORE_EXPORT static Ref<CreatePromise> createSoftwareDecoder(const String&, const Config&, OutputCallback&&);
#endif

    using DecodePromise = NativePromise<void, String>;
    virtual Ref<DecodePromise> decode(VideoEncodedData&&) = 0;

    virtual Ref<GenericPromise> flush() = 0;
    virtual void reset() = 0;
    virtual void close() = 0;
    virtual void setColorSpaceOverride(const std::optional<PlatformVideoColorSpace>&) { }

    static String fourCCToCodecString(uint32_t fourCC);

    static CreatorFunction s_customCreator;
protected:
    WEBCORE_EXPORT VideoDecoder();

};

}
