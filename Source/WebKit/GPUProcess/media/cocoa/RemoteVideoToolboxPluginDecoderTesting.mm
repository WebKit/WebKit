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

#import "config.h"
#import "GPUConnectionToWebProcess.h"

#if ENABLE(GPU_PROCESS) && PLATFORM(MAC)

#import <WebCore/CMUtilities.h>
#import <WebCore/MediaSamplesBlock.h>
#import <WebCore/TrackInfo.h>
#import <WebCore/WebCoreDecompressionSession.h>
#import <wtf/MainThread.h>
#import <wtf/WorkQueue.h>

#import <WebCore/CoreVideoSoftLink.h>

namespace WebKit {

// Pixels are returned as 0xAARRGGBB.
static uint32_t pixelAt(std::span<const uint8_t> bytes, size_t bytesPerRow, size_t x, size_t y)
{
    auto pixel = bytes.subspan(y * bytesPerRow + x * 4, 4);
    return static_cast<uint32_t>(pixel[0]) | static_cast<uint32_t>(pixel[1]) << 8 | static_cast<uint32_t>(pixel[2]) << 16 | static_cast<uint32_t>(pixel[3]) << 24;
}

// Decodes the block with a VideoToolbox session routed to this connection's content process, and returns the
// colours at the centre of each quadrant.
void GPUConnectionToWebProcess::decodeWithVideoToolboxPluginForTesting(WebCore::MediaSamplesBlock&& block, CompletionHandler<void(bool, uint32_t, uint32_t, uint32_t, uint32_t)>&& completionHandler)
{
    RefPtr info = dynamicDowncast<WebCore::VideoInfo>(block.info());
    if (!info) {
        completionHandler(false, 0, 0, 0, 0);
        return;
    }
    RetainPtr formatDescription = WebCore::createFormatDescriptionFromTrackInfo(*info);
    auto sample = WebCore::toCMSampleBuffer(block, formatDescription);
    if (!sample) {
        completionHandler(false, 0, 0, 0, 0);
        return;
    }

    Ref session = WebCore::WebCoreDecompressionSession::create(@{
        (__bridge NSString *)kCVPixelBufferPixelFormatTypeKey: @(kCVPixelFormatType_32BGRA),
        (__bridge NSString *)kCVPixelBufferIOSurfacePropertiesKey: @{ },
        (__bridge NSString *)kCVBufferNonPropagatedAttachmentsKey: @{ (__bridge NSString *)WebCore::videoDecoderRoutingIdentifierAttachmentKey(): @(protect(connection())->uniqueID().toUInt64()) },
    });

    // The plugin waits for the content process, so the session decodes off the main thread.
    Ref queue = WorkQueue::create("DecodeWithVideoToolboxPluginForTesting"_s);
    queue->dispatch([queue, session = WTF::move(session), sample = WTF::move(*sample), completionHandler = WTF::move(completionHandler)] mutable {
        RetainPtr pixelBuffer = session->decodeSampleSync(sample);
        session->invalidate();

        bool decoded = pixelBuffer && CVPixelBufferGetPixelFormatType(pixelBuffer) == kCVPixelFormatType_32BGRA;
        std::array<uint32_t, 4> pixels { };
        if (decoded) {
            CVPixelBufferLockBaseAddress(pixelBuffer, kCVPixelBufferLock_ReadOnly);
            std::span<const uint8_t> bytes = CVPixelBufferGetSpan(pixelBuffer);
            size_t bytesPerRow = CVPixelBufferGetBytesPerRow(pixelBuffer);
            size_t bufferWidth = CVPixelBufferGetWidth(pixelBuffer);
            size_t bufferHeight = CVPixelBufferGetHeight(pixelBuffer);
            pixels = {
                pixelAt(bytes, bytesPerRow, bufferWidth / 4, bufferHeight / 4),
                pixelAt(bytes, bytesPerRow, 3 * bufferWidth / 4, bufferHeight / 4),
                pixelAt(bytes, bytesPerRow, bufferWidth / 4, 3 * bufferHeight / 4),
                pixelAt(bytes, bytesPerRow, 3 * bufferWidth / 4, 3 * bufferHeight / 4),
            };
            CVPixelBufferUnlockBaseAddress(pixelBuffer, kCVPixelBufferLock_ReadOnly);
        }

        callOnMainRunLoop([decoded, pixels, completionHandler = WTF::move(completionHandler)] mutable {
            completionHandler(decoded, pixels[0], pixels[1], pixels[2], pixels[3]);
        });
    });
}

} // namespace WebKit

#endif // ENABLE(GPU_PROCESS) && PLATFORM(MAC)
