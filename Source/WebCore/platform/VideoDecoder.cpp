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
#include "VideoDecoder.h"

#include "AV1Utilities.h"

#if USE(LIBWEBRTC) && PLATFORM(COCOA)
#include "LibWebRTCVPXVideoDecoder.h"
#include "WebRTCProvider.h"
#endif

#if USE(GSTREAMER)
#include "VideoDecoderGStreamer.h"
#endif

#include <atomic>
#include <wtf/UniqueRef.h>
#include <wtf/text/WTFString.h>

namespace WebCore {

VideoDecoder::CreatorFunction VideoDecoder::s_customCreator = nullptr;

#if ENABLE(AV1)
static std::atomic<bool> s_extendedAV1SoftwareDecoderEnabled { false };

void VideoDecoder::setExtendedAV1SoftwareDecoderEnabled(bool enabled)
{
    s_extendedAV1SoftwareDecoderEnabled = enabled;
}

bool VideoDecoder::isExtendedAV1SoftwareDecoderEnabled()
{
    return s_extendedAV1SoftwareDecoderEnabled;
}
#endif

void VideoDecoder::setCreatorCallback(CreatorFunction&& function)
{
    s_customCreator = WTF::move(function);
}

static std::atomic<bool> s_creationForbidden { false };

void VideoDecoder::forbidCreation()
{
    s_creationForbidden = true;
}

bool VideoDecoder::isLibVPXSupported()
{
    if (s_creationForbidden)
        return false;
#if USE(LIBWEBRTC) && PLATFORM(COCOA)
    return WebRTCProvider::webRTCAvailable();
#elif USE(GSTREAMER)
    return true;
#else
    return false;
#endif
}

bool VideoDecoder::isAV1Supported(const AV1CodecConfigurationRecord& record, HardwareAcceleration acceleration)
{
    if (!validateAV1ConfigurationRecord(record))
        return false;
#if ENABLE(AV1)
    // Without extended decoding, the software decoder only outputs 8-bit 4:2:0.
    if (acceleration == HardwareAcceleration::No && !isExtendedAV1SoftwareDecoderEnabled()
        && (record.profile != AV1ConfigurationProfile::Main || record.bitDepth != 8 || record.monochrome))
        return false;
#else
    UNUSED_PARAM(acceleration);
#endif
#if USE(LIBWEBRTC) && PLATFORM(COCOA)
    // libwebrtc has no buffer type for 12-bit samples.
    return record.bitDepth <= 10;
#else
    return true;
#endif
}

Ref<VideoDecoder::CreatePromise> VideoDecoder::create(const String& codecName, const Config& config, OutputCallback&& outputCallback)
{
    if (s_customCreator)
        return s_customCreator(codecName, config, WTF::move(outputCallback));

#if PLATFORM(COCOA)
    return createSoftwareDecoder(codecName, config, WTF::move(outputCallback));
#elif USE(GSTREAMER)
    CreatePromise::Producer producer;
    Ref promise = producer.promise();
    GStreamerVideoDecoder::create(codecName, config, [producer = WTF::move(producer)](auto&& result) mutable {
        producer.settle(WTF::move(result));
    }, WTF::move(outputCallback));
    return promise;
#else
    UNUSED_PARAM(codecName);
    UNUSED_PARAM(config);
    UNUSED_PARAM(outputCallback);
    return CreatePromise::createAndReject("Not supported"_s);
#endif
}

#define LE_CHR(a, b, c, d) (((a)<<24) | ((b)<<16) | ((c)<<8) | (d))

String VideoDecoder::fourCCToCodecString(uint32_t fourCC)
{
    switch (fourCC) {
    case LE_CHR('v', 'p', '0', '8'): return "vp8"_s;
    case LE_CHR('v', 'p', '0', '9'): return "vp09.00"_s;
    case LE_CHR('a', 'v', '0', '1'): return "av01."_s;
    default:
            return nullString();
    }
}

#if PLATFORM(COCOA)
#if USE(LIBWEBRTC)
static std::optional<LibWebRTCVPXVideoDecoder::Type> softwareDecoderType(const String& codecName)
{
    if (codecName == "vp8"_s)
        return LibWebRTCVPXVideoDecoder::Type::VP8;
    if (codecName.startsWith("vp09.00"_s))
        return LibWebRTCVPXVideoDecoder::Type::VP9;
    if (codecName.startsWith("vp09.02"_s))
        return LibWebRTCVPXVideoDecoder::Type::VP9_P2;
#if ENABLE(AV1)
    if (codecName.startsWith("av01."_s))
        return LibWebRTCVPXVideoDecoder::Type::AV1;
#endif
    return { };
}
#endif

Ref<VideoDecoder::CreatePromise> VideoDecoder::createSoftwareDecoder(const String& codecName, const Config& config, OutputCallback&& outputCallback)
{
#if USE(LIBWEBRTC)
    ASSERT(isLibVPXSupported());
    if (auto type = isLibVPXSupported() ? softwareDecoderType(codecName) : std::nullopt)
        return CreatePromise::createAndResolve(LibWebRTCVPXVideoDecoder::create(*type, config, WTF::move(outputCallback)));
#else
    UNUSED_PARAM(codecName);
    UNUSED_PARAM(config);
    UNUSED_PARAM(outputCallback);
#endif
    return CreatePromise::createAndReject("Not supported"_s);
}
#endif // PLATFORM(COCOA)

VideoDecoder::VideoDecoder()
{
    RELEASE_ASSERT(!s_creationForbidden);
}

VideoDecoder::~VideoDecoder() = default;

}
