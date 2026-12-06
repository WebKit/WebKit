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

#include <WebCore/PlanarImageConverter.h>
#include <optional>
#include <wtf/Forward.h>

namespace WebCore {

enum class VideoPixelFormat {
    I420,
    I420P10,
    I420P12,
    I420A,
    I420AP10,
    I420AP12,
    I422,
    I422P10,
    I422P12,
    I422A,
    I422AP10,
    I422AP12,
    I444,
    I444P10,
    I444P12,
    I444A,
    I444AP10,
    I444AP12,
    NV12,
    RGBA,
    RGBX,
    BGRA,
    BGRX
};

std::optional<VideoPixelFormat> convertVideoFramePixelFormat(uint32_t, bool shouldDiscardAlpha = false);

inline bool isRGBVideoPixelFormat(VideoPixelFormat format)
{
    return format == VideoPixelFormat::RGBA || format == VideoPixelFormat::RGBX || format == VideoPixelFormat::BGRA || format == VideoPixelFormat::BGRX;
}

inline bool isHighBitDepthVideoPixelFormat(VideoPixelFormat format)
{
    return format == VideoPixelFormat::I420P10 || format == VideoPixelFormat::I420P12
        || format == VideoPixelFormat::I420AP10 || format == VideoPixelFormat::I420AP12
        || format == VideoPixelFormat::I422P10 || format == VideoPixelFormat::I422P12
        || format == VideoPixelFormat::I422AP10 || format == VideoPixelFormat::I422AP12
        || format == VideoPixelFormat::I444P10 || format == VideoPixelFormat::I444P12
        || format == VideoPixelFormat::I444AP10 || format == VideoPixelFormat::I444AP12;
}

inline bool pixelFormatHasAlpha(VideoPixelFormat format)
{
    switch (format) {
    case VideoPixelFormat::I420A:
    case VideoPixelFormat::I420AP10:
    case VideoPixelFormat::I420AP12:
    case VideoPixelFormat::I422A:
    case VideoPixelFormat::I422AP10:
    case VideoPixelFormat::I422AP12:
    case VideoPixelFormat::I444A:
    case VideoPixelFormat::I444AP10:
    case VideoPixelFormat::I444AP12:
    case VideoPixelFormat::RGBA:
    case VideoPixelFormat::BGRA:
        return true;
    case VideoPixelFormat::I420:
    case VideoPixelFormat::I420P10:
    case VideoPixelFormat::I420P12:
    case VideoPixelFormat::I422:
    case VideoPixelFormat::I422P10:
    case VideoPixelFormat::I422P12:
    case VideoPixelFormat::I444:
    case VideoPixelFormat::I444P10:
    case VideoPixelFormat::I444P12:
    case VideoPixelFormat::NV12:
    case VideoPixelFormat::RGBX:
    case VideoPixelFormat::BGRX:
        return false;
    }
    ASSERT_NOT_REACHED();
    return false;
}

inline VideoPixelFormat pixelFormatWithoutAlpha(VideoPixelFormat format)
{
    switch (format) {
    case VideoPixelFormat::I420A:
        return VideoPixelFormat::I420;
    case VideoPixelFormat::I420AP10:
        return VideoPixelFormat::I420P10;
    case VideoPixelFormat::I420AP12:
        return VideoPixelFormat::I420P12;
    case VideoPixelFormat::I422A:
        return VideoPixelFormat::I422;
    case VideoPixelFormat::I422AP10:
        return VideoPixelFormat::I422P10;
    case VideoPixelFormat::I422AP12:
        return VideoPixelFormat::I422P12;
    case VideoPixelFormat::I444A:
        return VideoPixelFormat::I444;
    case VideoPixelFormat::I444AP10:
        return VideoPixelFormat::I444P10;
    case VideoPixelFormat::I444AP12:
        return VideoPixelFormat::I444P12;
    case VideoPixelFormat::RGBA:
        return VideoPixelFormat::RGBX;
    case VideoPixelFormat::BGRA:
        return VideoPixelFormat::BGRX;
    case VideoPixelFormat::I420:
    case VideoPixelFormat::I420P10:
    case VideoPixelFormat::I420P12:
    case VideoPixelFormat::I422:
    case VideoPixelFormat::I422P10:
    case VideoPixelFormat::I422P12:
    case VideoPixelFormat::I444:
    case VideoPixelFormat::I444P10:
    case VideoPixelFormat::I444P12:
    case VideoPixelFormat::NV12:
    case VideoPixelFormat::RGBX:
    case VideoPixelFormat::BGRX:
        return format;
    }
    ASSERT_NOT_REACHED();
    return format;
}

struct PlanarYUVFormatLayout {
    PlanarImageConverter::ChromaSubsampling subsampling;
    PlanarImageConverter::SampleFormat format;
    bool hasAlpha { false };
};

// The planar Y'CbCr formats other than I420A. Samples above 8 bits are stored in 16 bits, LSB aligned.
inline std::optional<PlanarYUVFormatLayout> planarYUVFormatLayout(VideoPixelFormat format)
{
    using enum PlanarImageConverter::ChromaSubsampling;
    switch (format) {
    case VideoPixelFormat::I420:
        return PlanarYUVFormatLayout { HorizontalAndVertical, PlanarImageConverter::eightBit };
    case VideoPixelFormat::I420P10:
        return PlanarYUVFormatLayout { HorizontalAndVertical, PlanarImageConverter::tenBitLSB };
    case VideoPixelFormat::I420P12:
        return PlanarYUVFormatLayout { HorizontalAndVertical, PlanarImageConverter::twelveBitLSB };
    case VideoPixelFormat::I420AP10:
        return PlanarYUVFormatLayout { HorizontalAndVertical, PlanarImageConverter::tenBitLSB, true };
    case VideoPixelFormat::I420AP12:
        return PlanarYUVFormatLayout { HorizontalAndVertical, PlanarImageConverter::twelveBitLSB, true };
    case VideoPixelFormat::I422:
        return PlanarYUVFormatLayout { Horizontal, PlanarImageConverter::eightBit };
    case VideoPixelFormat::I422P10:
        return PlanarYUVFormatLayout { Horizontal, PlanarImageConverter::tenBitLSB };
    case VideoPixelFormat::I422P12:
        return PlanarYUVFormatLayout { Horizontal, PlanarImageConverter::twelveBitLSB };
    case VideoPixelFormat::I422A:
        return PlanarYUVFormatLayout { Horizontal, PlanarImageConverter::eightBit, true };
    case VideoPixelFormat::I422AP10:
        return PlanarYUVFormatLayout { Horizontal, PlanarImageConverter::tenBitLSB, true };
    case VideoPixelFormat::I422AP12:
        return PlanarYUVFormatLayout { Horizontal, PlanarImageConverter::twelveBitLSB, true };
    case VideoPixelFormat::I444:
        return PlanarYUVFormatLayout { None, PlanarImageConverter::eightBit };
    case VideoPixelFormat::I444P10:
        return PlanarYUVFormatLayout { None, PlanarImageConverter::tenBitLSB };
    case VideoPixelFormat::I444P12:
        return PlanarYUVFormatLayout { None, PlanarImageConverter::twelveBitLSB };
    case VideoPixelFormat::I444A:
        return PlanarYUVFormatLayout { None, PlanarImageConverter::eightBit, true };
    case VideoPixelFormat::I444AP10:
        return PlanarYUVFormatLayout { None, PlanarImageConverter::tenBitLSB, true };
    case VideoPixelFormat::I444AP12:
        return PlanarYUVFormatLayout { None, PlanarImageConverter::twelveBitLSB, true };
    case VideoPixelFormat::I420A:
    case VideoPixelFormat::NV12:
    case VideoPixelFormat::RGBA:
    case VideoPixelFormat::RGBX:
    case VideoPixelFormat::BGRA:
    case VideoPixelFormat::BGRX:
        return { };
    }
    ASSERT_NOT_REACHED();
    return { };
}

std::optional<VideoPixelFormat> planarYUVVideoPixelFormat(PlanarImageConverter::ChromaSubsampling, uint8_t bitDepth, bool hasAlpha);

WEBCORE_EXPORT RefPtr<StringImpl> convertVideoPixelFormatToString(VideoPixelFormat);

} // namespace WebCore
