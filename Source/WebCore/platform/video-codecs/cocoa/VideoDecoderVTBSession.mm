/*
 * Copyright (C) 2017 Apple Inc. All rights reserved.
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
#import "VideoDecoderVTBSession.h"

#if USE(AVFOUNDATION)

#import <CoreFoundation/CoreFoundation.h>
#import <CoreMedia/CMFormatDescription.h>
#import <pal/cocoa/SPIConstants.h>

#import "CoreVideoSoftLink.h"
#import "VideoToolboxSoftLink.h"
#import <pal/cf/CoreMediaSoftLink.h>

namespace WebCore {

NSDictionary *VideoDecoderVTBSession::defaultIOSurfacePixelBufferAttributes()
{
    return @{
        (__bridge NSString *)kCVPixelBufferIOSurfaceCoreAnimationCompatibilityKey: (id)kCFBooleanTrue,
        (__bridge NSString *)PAL::kCVPixelBufferPreferRealTimeCacheModeIfEveryoneDoesKey: (id)kCFBooleanTrue,
        (__bridge NSString *)kCVPixelBufferIOSurfacePropertiesKey: @{ /* empty dictionary */ }
    };
}

RefPtr<VideoDecoderVTBSession> VideoDecoderVTBSession::create(CMVideoFormatDescriptionRef videoFormatDescription, CFDictionaryRef pixelBufferAttributes, HardwareDecoder hardwareDecoder)
{
    auto specificationKey = hardwareDecoder == HardwareDecoder::Required ? kVTVideoDecoderSpecification_RequireHardwareAcceleratedVideoDecoder : kVTVideoDecoderSpecification_EnableHardwareAcceleratedVideoDecoder;
    auto videoDecoderSpecification = @{ (__bridge NSString *)specificationKey: @YES };

    VTDecompressionSessionRef decompressionSession = nullptr;
    auto result = VTDecompressionSessionCreate(kCFAllocatorDefault, videoFormatDescription, (__bridge CFDictionaryRef)videoDecoderSpecification, pixelBufferAttributes, nullptr, &decompressionSession);
    if (result != noErr)
        return nullptr;
    return adoptRef(*new VideoDecoderVTBSession(adoptCF(decompressionSession)));
}

VideoDecoderVTBSession::~VideoDecoderVTBSession()
{
    VTDecompressionSessionInvalidate(m_decompressionSession);
}

OSStatus VideoDecoderVTBSession::flush()
{
    return VTDecompressionSessionWaitForAsynchronousFrames(m_decompressionSession.get());
}

bool VideoDecoderVTBSession::isHardwareAccelerated() const
{
    CFBooleanRef isHardwareAccelerated = NULL;
    VTSessionCopyProperty(m_decompressionSession.get(), kVTDecompressionPropertyKey_UsingHardwareAcceleratedVideoDecoder, kCFAllocatorDefault, &isHardwareAccelerated);
    return isHardwareAccelerated && isHardwareAccelerated == kCFBooleanTrue;
}

bool VideoDecoderVTBSession::canAccept(CMVideoFormatDescriptionRef videoFormatDescription) const
{
    return VTDecompressionSessionCanAcceptFormatDescription(m_decompressionSession.get(), videoFormatDescription);
}

void VideoDecoderVTBSession::setProperty(CFStringRef key, CFTypeRef value)
{
    VTSessionSetProperty(m_decompressionSession.get(), key, value);
}

void VideoDecoderVTBSession::decodeFrame(CMSampleBufferRef sample, VTDecodeInfoFlags flags, Callback&& callback)
{
    auto result = VTDecompressionSessionDecodeFrameWithOutputHandler(m_decompressionSession.get(), sample, flags, nullptr, makeBlockPtr([callback](OSStatus status, VTDecodeInfoFlags, CVImageBufferRef imageBuffer, CMTime presentationTime, CMTime) mutable {
        callback(status, (CVPixelBufferRef)imageBuffer, presentationTime);
    }).get());
    if (result != noErr) {
        // If VTDecompressionSessionDecodeFrameWithOutputHandler returns an error, the handler will not be called.
        callback(result, nullptr, PAL::kCMTimeInvalid);
    }
}

void VideoDecoderVTBSession::decodeMultiImageFrame(CMSampleBufferRef sample, VTDecodeInfoFlags flags, CallbackMultiImage&& callback)
{
    auto result = VTDecompressionSessionDecodeFrameWithMultiImageCapableOutputHandler(m_decompressionSession.get(), sample, flags, nullptr, callback.get());
    if (result != noErr) {
        // If VTDecompressionSessionDecodeFrameWithMultiImageCapableOutputHandler returns an error, the handler will not be called.
        callback(result, 0, nullptr, nullptr, PAL::kCMTimeInvalid, PAL::kCMTimeInvalid);
    }
}

} // namespace WebCore

#endif
