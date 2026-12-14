/*
 * Copyright (C) 2021-2023 Apple Inc. All rights reserved.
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

#if ENABLE(WEBGPU)

#include <WebCore/ImageBuffer.h>
#include <WebCore/WebGPUCppAPI.h>
#include <WebCore/WebGPUExternalTextureDescriptor.h>
#include <cstddef>
#include <optional>
#include <wtf/RefPtr.h>

namespace WebCore {

// Maximum byte size for inline cross-process WebGPU resource copies (buffer/texture writes and
// direct external image pixel-data uploads).
inline constexpr size_t maxWebGPUCrossProcessResourceCopySize = 16 * 1024 * 1024;
// Maximum source width/height for direct external image pixel-data uploads (matching Metal's
// 2D texture dimension limit). Larger sources fall back to the existing copy path.
inline constexpr uint32_t maxWebGPUExternalImageDataDimension = 16384;

// An image or a video frame to copy to a texture: a WebCore source, which the WebGPU implementations
// cannot see.
struct WebGPUExternalImageSource {
    std::optional<::WebGPU::Origin2D> origin;
    bool flipY { false };
    // The source, when it is backed by an ImageBuffer whose pixels are already GPU-resident
    // (a canvas, an OffscreenCanvas, or an ImageBitmap). Null for the sources which still take
    // the CPU readback path in GPUQueue::copyExternalImageToTexture.
    RefPtr<WebCore::ImageBuffer> imageBuffer;
    // Whether those pixels are premultiplied by their alpha. True for anything a 2D context
    // composited, but an ImageBitmap created with premultiplyAlpha: "none" holds them straight.
    bool premultipliedAlpha { true };
    // Set in place of imageBuffer when the source is a video element or a WebCodecs frame. The
    // decoded frame already lives in the GPU process, so it is named rather than read back, the
    // same way importExternalTexture() names one.
    std::optional<WebGPUVideoSourceIdentifier> videoSource;
    IntSize videoSourceSize;
#if ENABLE(VIDEO)
    // How that frame has to be transformed to be presented, which its pixels are not stored with:
    // a horizontal mirror if videoSourceIsMirrored, then a clockwise rotation. A frame a media
    // player decoded has already been transformed, so both are inert for one; a WebCodecs frame
    // carries its transform as state instead.
    VideoFrameRotation videoSourceRotation { VideoFrameRotation::None };
    bool videoSourceIsMirrored { false };
#endif
    std::span<const uint8_t> pixelData { };
    uint32_t pixelDataBytesPerRow { 0 };
    ::WebGPU::Extent2D pixelDataSize { };
    std::optional<::WebGPU::TextureFormat> pixelDataFormat { };
    bool pixelDataHasAlpha { true };
    ::WebGPU::PredefinedColorSpace pixelDataColorSpace { ::WebGPU::PredefinedColorSpace::SRGB };
};

} // namespace WebCore

#endif // ENABLE(WEBGPU)
