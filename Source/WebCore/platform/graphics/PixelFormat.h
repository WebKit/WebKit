/*
 * Copyright (C) 2021 Apple Inc. All rights reserved.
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

#include <WebCore/ContentsFormat.h>

#include <optional>
#include <wtf/Forward.h>

namespace WebCore {

enum class PixelFormat : uint8_t {
    RGBX8,
    RGBA8,
    BGRX8,
    BGRA8,
#if ENABLE(PIXEL_FORMAT_RGBA16F)
    RGBA16F,
#endif
#if ENABLE(PIXEL_FORMAT_RGBA16)
    RGBA16, // NOLINT
#endif
#if ENABLE(PIXEL_FORMAT_RGB10)
    RGB10,
#endif
#if ENABLE(PIXEL_FORMAT_RGB10A8)
    RGB10A8,
#endif
};

enum class UseLosslessCompression : bool { No, Yes };

constexpr std::optional<ContentsFormat> contentsFormatForPixelFormat(PixelFormat format)
{
    switch (format) {
    case PixelFormat::RGBX8:
    case PixelFormat::RGBA8:
    case PixelFormat::BGRX8:
    case PixelFormat::BGRA8:
        return ContentsFormat::RGBA8;
#if ENABLE(PIXEL_FORMAT_RGB10)
    case PixelFormat::RGB10:
        return ContentsFormat::RGBA10;
#endif
#if ENABLE(PIXEL_FORMAT_RGB10A8)
    case PixelFormat::RGB10A8:
        return ContentsFormat::RGBA10;
#endif
#if ENABLE(PIXEL_FORMAT_RGBA16F)
    case PixelFormat::RGBA16F:
        return ContentsFormat::RGBA16F;
#endif
#if ENABLE(PIXEL_FORMAT_RGBA16)
    case PixelFormat::RGBA16:
        // No layer contents format holds 16 bit unorm, so this one is never layer backing store.
        return std::nullopt;
#endif
    }

    ASSERT_NOT_REACHED();
    return std::nullopt;
}

constexpr bool pixelFormatIsOpaque(PixelFormat format)
{
    switch (format) {
    case PixelFormat::RGBX8:
    case PixelFormat::BGRX8:
#if ENABLE(PIXEL_FORMAT_RGB10)
    case PixelFormat::RGB10:
#endif
        return true;
    case PixelFormat::RGBA8:
    case PixelFormat::BGRA8:
#if ENABLE(PIXEL_FORMAT_RGB10A8)
    case PixelFormat::RGB10A8:
#endif
#if ENABLE(PIXEL_FORMAT_RGBA16F)
    case PixelFormat::RGBA16F:
#endif
#if ENABLE(PIXEL_FORMAT_RGBA16)
    case PixelFormat::RGBA16:
#endif
        return false;
    }

    ASSERT_NOT_REACHED();
    return false;
}

enum class PixelComponentOrder : uint8_t { RGB, BGR };

constexpr PixelComponentOrder pixelComponentOrder(PixelFormat format)
{
    switch (format) {
    case PixelFormat::BGRX8:
    case PixelFormat::BGRA8:
        return PixelComponentOrder::BGR;

    default:
        return PixelComponentOrder::RGB;
    }
}

enum class AllowExtendedColorSpace : bool { No, Yes };

constexpr AllowExtendedColorSpace allowExtendedColorSpace(PixelFormat format)
{
    switch (format) {
    case PixelFormat::RGBX8:
    case PixelFormat::RGBA8:
    case PixelFormat::BGRX8:
    case PixelFormat::BGRA8:
#if ENABLE(PIXEL_FORMAT_RGBA16)
    case PixelFormat::RGBA16:
#endif
        return AllowExtendedColorSpace::No;
#if ENABLE(PIXEL_FORMAT_RGB10)
    case PixelFormat::RGB10:
#endif
#if ENABLE(PIXEL_FORMAT_RGB10A8)
    case PixelFormat::RGB10A8:
#endif
#if ENABLE(PIXEL_FORMAT_RGBA16F)
    case PixelFormat::RGBA16F:
#endif
        return AllowExtendedColorSpace::Yes;
    }

    ASSERT_NOT_REACHED();
    return AllowExtendedColorSpace::No;
}

WEBCORE_EXPORT TextStream& operator<<(TextStream&, PixelFormat);

}
