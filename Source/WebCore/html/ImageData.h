/*
 * Copyright (C) 2008-2026 Apple Inc. All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions
 * are met:
 *
 * 1.  Redistributions of source code must retain the above copyright
 *     notice, this list of conditions and the following disclaimer.
 * 2.  Redistributions in binary form must reproduce the above copyright
 *     notice, this list of conditions and the following disclaimer in the
 *     documentation and/or other materials provided with the distribution.
 * 3.  Neither the name of Apple Inc. ("Apple") nor the names of
 *     its contributors may be used to endorse or promote products derived
 *     from this software without specific prior written permission.
 *
 * THIS SOFTWARE IS PROVIDED BY APPLE AND ITS CONTRIBUTORS "AS IS" AND ANY
 * EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED
 * WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
 * DISCLAIMED. IN NO EVENT SHALL APPLE OR ITS CONTRIBUTORS BE LIABLE FOR ANY
 * DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES
 * (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES;
 * LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND
 * ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF
 * THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

#pragma once

#include <JavaScriptCore/Forward.h>
#include <WebCore/ImageDataArray.h>
#include <WebCore/ImageDataSettings.h>
#include <WebCore/IntSize.h>
#include <WebCore/PredefinedColorSpace.h>
#include <WebCore/TypedArrayPixelBuffer.h>
#include <wtf/Forward.h>

namespace WebCore {

class ScriptExecutionContext;

template<typename> class ExceptionOr;

class ImageData : public RefCounted<ImageData> {
public:
    WEBCORE_EXPORT static Ref<ImageData> create(Ref<ArrayPixelBuffer>&&, std::optional<ImageDataPixelFormat> = { });
    WEBCORE_EXPORT static RefPtr<ImageData> create(Ref<PixelBuffer>&&, std::optional<ImageDataPixelFormat> = { });
    WEBCORE_EXPORT static RefPtr<ImageData> create(RefPtr<ArrayPixelBuffer>&&, std::optional<ImageDataPixelFormat> = { });
    WEBCORE_EXPORT static RefPtr<ImageData> create(const IntSize&, PredefinedColorSpace, ImageDataPixelFormat = ImageDataPixelFormat::RgbaUnorm8);
    WEBCORE_EXPORT static RefPtr<ImageData> create(const IntSize&, ImageDataArray&&, PredefinedColorSpace);

    WEBCORE_EXPORT static ExceptionOr<Ref<ImageData>> create(unsigned sw, unsigned sh, PredefinedColorSpace defaultColorSpace, std::optional<ImageDataSettings> = std::nullopt, std::span<const uint8_t> = { });
    WEBCORE_EXPORT static ExceptionOr<Ref<ImageData>> create(ScriptExecutionContext&, unsigned sw, unsigned sh, std::optional<ImageDataSettings>);
    WEBCORE_EXPORT static ExceptionOr<Ref<ImageData>> create(ScriptExecutionContext&, Ref<JSC::ArrayBufferView>&&, unsigned sw, std::optional<unsigned> sh, std::optional<ImageDataSettings>);

    WEBCORE_EXPORT ~ImageData();

    NODELETE static PredefinedColorSpace computeColorSpace(std::optional<ImageDataSettings>, PredefinedColorSpace defaultColorSpace = PredefinedColorSpace::SRGB);

    const IntSize& size() const LIFETIME_BOUND { return m_size; }

    int width() const { return m_size.width(); }
    int height() const { return m_size.height(); }
    const ImageDataArray& data() const LIFETIME_BOUND { return m_data; }
    PredefinedColorSpace colorSpace() const { return m_colorSpace; }
    ImageDataPixelFormat pixelFormat() const { return m_data.pixelFormat(); }

    size_t memoryCost() const { return m_memoryCost; }

    WEBCORE_EXPORT Ref<ByteArrayPixelBuffer> byteArrayPixelBuffer() const;
#if ENABLE(PIXEL_FORMAT_RGBA16F)
    Ref<Float16ArrayPixelBuffer> float16ArrayPixelBuffer() const;
#endif
    Ref<PixelBuffer> pixelBuffer() const;

private:
    explicit ImageData(const IntSize&, ImageDataArray&&, PredefinedColorSpace);
    explicit ImageData(const IntSize&, ImageDataArray&&, PredefinedColorSpace, std::optional<ImageDataPixelFormat>);

    IntSize m_size;
    ImageDataArray m_data;
    PredefinedColorSpace m_colorSpace;
    // memoryCost() is invoked concurrently from a GC thread, so the cost is computed
    // once here rather than read off the array buffer view, whose byte length involves
    // chasing a buffer pointer that can be nullified by detaching.
    const size_t m_memoryCost;
};

WEBCORE_EXPORT TextStream& operator<<(TextStream&, const ImageData&);

} // namespace WebCore
