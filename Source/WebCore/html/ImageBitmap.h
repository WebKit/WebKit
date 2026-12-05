/*
 * Copyright (C) 2017-2023 Apple Inc. All rights reserved.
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

#include <WebCore/AlphaPremultiplication.h>
#include <WebCore/FloatSize.h>
#include <WebCore/IDLTypes.h>
#include <WebCore/ImageBuffer.h>
#include <WebCore/ImageTypes.h>
#include <WebCore/PixelFormat.h>
#include <WebCore/ScriptWrappable.h>
#include <atomic>
#include <wtf/RefCounted.h>
#include <wtf/UniqueRef.h>
#include <wtf/WeakPtr.h>

namespace JSC {
class ArrayBuffer;
}

using JSC::ArrayBuffer;

namespace WebCore {

class Blob;
class CachedImage;
class CanvasBase;
class CSSStyleImageValue;
class ArrayPixelBuffer;
class ColorSpace;
class HTMLCanvasElement;
class HTMLImageElement;
class HTMLVideoElement;
class Image;
class ImageBitmapImageObserver;
class ImageData;
class ImageBuffer;
class IntRect;
class IntSize;
#if ENABLE(OFFSCREEN_CANVAS)
class OffscreenCanvas;
#endif
class PendingImageBitmap;
class ScriptExecutionContext;
class SerializedImageBuffer;
class SVGImageElement;
#if ENABLE(WEB_CODECS)
class WebCodecsVideoFrame;
#endif
enum class RenderingMode : uint8_t;

struct ImageBitmapOptions;

template<typename IDLType> class DOMPromiseDeferred;
template<typename> class ExceptionOr;

class DetachedImageBitmap {
public:
    DetachedImageBitmap(const DetachedImageBitmap&);
    WEBCORE_EXPORT DetachedImageBitmap(DetachedImageBitmap&&);
    WEBCORE_EXPORT ~DetachedImageBitmap();
    DetachedImageBitmap& operator=(DetachedImageBitmap&&);
    size_t memoryCost() const;

    WEBCORE_EXPORT DetachedImageBitmap(std::optional<ImageBufferTransferHandle>&&, bool originClean, bool premultiplyAlpha, bool forciblyPremultiplyAlpha, AlphaPremultiplication bufferAlphaFormat);

    // Returns nullopt if the buffer cannot cross a process boundary, leaving the bitmap unsendable.
    WEBCORE_EXPORT std::optional<ImageBufferTransferHandle> sinkBufferIntoTransferHandle();

    const std::optional<ImageBufferTransferHandle>& transferHandle() const LIFETIME_BOUND { return m_transferHandle; }
    bool originClean() const { return m_originClean; }
    bool premultiplyAlpha() const { return m_premultiplyAlpha; }
    bool forciblyPremultiplyAlpha() const { return m_forciblyPremultiplyAlpha; }
    AlphaPremultiplication bufferAlphaFormat() const { return m_bufferAlphaFormat; }

private:
    DetachedImageBitmap(UniqueRef<SerializedImageBuffer>, bool originClean, bool premultiplyAlpha, bool forciblyPremultiplyAlpha, AlphaPremultiplication bufferAlphaFormat);
    // Exactly one of these is set.
    std::unique_ptr<SerializedImageBuffer> m_bitmap;
    std::optional<ImageBufferTransferHandle> m_transferHandle;
    bool m_originClean : 1 { false };
    bool m_premultiplyAlpha : 1 { false };
    bool m_forciblyPremultiplyAlpha : 1 { false };
    AlphaPremultiplication m_bufferAlphaFormat : 1 { AlphaPremultiplication::Premultiplied };
    friend class ImageBitmap;
};

class ImageBitmap final : public ScriptWrappable, public RefCounted<ImageBitmap> {
    WTF_MAKE_TZONE_ALLOCATED(ImageBitmap);
public:
    using Source = Variant<
        Ref<HTMLImageElement>,
        Ref<SVGImageElement>,
#if ENABLE(VIDEO)
        Ref<HTMLVideoElement>,
#endif
        Ref<HTMLCanvasElement>,
        Ref<ImageBitmap>,
#if ENABLE(OFFSCREEN_CANVAS)
        Ref<OffscreenCanvas>,
#endif
#if ENABLE(WEB_CODECS)
        Ref<WebCodecsVideoFrame>,
#endif
        Ref<CSSStyleImageValue>,
        Ref<Blob>,
        Ref<ImageData>
    >;

    using Promise = DOMPromiseDeferred<IDLInterface<ImageBitmap>>;

    using ImageBitmapCompletionHandler = CompletionHandler<void(ExceptionOr<Ref<ImageBitmap>>&&)>;
    static void createCompletionHandler(ScriptExecutionContext&, Source&&, ImageBitmapOptions&&, ImageBitmapCompletionHandler&&);

    static void createPromise(ScriptExecutionContext&, Source&&, ImageBitmapOptions&&, Promise&&);
    static void createPromise(ScriptExecutionContext&, Source&&, ImageBitmapOptions&&, int sx, int sy, int sw, int sh, Promise&&);

    // A pixel format of std::nullopt is derived from the color space; pass one to hold a depth the
    // color space does not imply, such as a 16 bit unorm decode.
    static RefPtr<ImageBuffer> createImageBuffer(ScriptExecutionContext&, const FloatSize&, RenderingMode, ColorSpace, float resolutionScale = 1, DrawsHDRContent = DrawsHDRContent::No, std::optional<PixelFormat> = std::nullopt);
    static RefPtr<ImageBuffer> createImageBuffer(ScriptExecutionContext&, const FloatSize&, ColorSpace, float resolutionScale = 1);

    static RefPtr<ImageBuffer> unpremultipliedImageBuffer(ScriptExecutionContext&, Image&, const IntRect& sourceRectangle, const FloatSize& outputSize, const ImageBitmapOptions&, DrawsHDRContent);

    static RefPtr<ImageBitmap> create(ScriptExecutionContext&, const IntSize&, ColorSpace);
    static RefPtr<ImageBitmap> create(ScriptExecutionContext&, DetachedImageBitmap);
    static Ref<ImageBitmap> create(Ref<ImageBuffer>, bool originClean, bool premultiplyAlpha = false, bool forciblyPremultiplyAlpha = false, AlphaPremultiplication bufferAlphaFormat = AlphaPremultiplication::Premultiplied);

    ~ImageBitmap();

    NODELETE ImageBuffer* buffer() const;
    ArrayPixelBuffer* cachedPixelData() const { return m_cachedPixelData.get(); }

    RefPtr<ImageBuffer> takeImageBuffer();

    unsigned width() const;
    unsigned height() const;

    bool originClean() const { return m_originClean; }
    bool premultiplyAlpha() const { return m_premultiplyAlpha; }
    bool forciblyPremultiplyAlpha() const { return m_forciblyPremultiplyAlpha; }

    // The alpha format buffer()'s pixels are stored in, which premultiplyAlpha() does not describe.
    AlphaPremultiplication bufferAlphaFormat() const { return m_bufferAlphaFormat; }

    std::optional<DetachedImageBitmap> detach();
    bool isDetached() const { return !m_bitmap && !m_cachedPixelData; }
    void close();

    NODELETE size_t memoryCost() const;
private:
    friend class ImageBitmapImageObserver;
    friend class PendingImageBitmap;
    ImageBitmap(Ref<ImageBuffer>, bool originClean, bool premultiplyAlpha, bool forciblyPremultiplyAlpha, AlphaPremultiplication bufferAlphaFormat);
    ImageBitmap(ScriptExecutionContext&, Ref<ArrayPixelBuffer>&&, RenderingMode, bool originClean, bool premultiplyAlpha, bool forciblyPremultiplyAlpha, AlphaPremultiplication bufferAlphaFormat);
    static Ref<ImageBitmap> createWithCachedPixelData(ScriptExecutionContext&, Ref<ArrayPixelBuffer>&&, RenderingMode, bool originClean, bool premultiplyAlpha = false, bool forciblyPremultiplyAlpha = false, AlphaPremultiplication bufferAlphaFormat = AlphaPremultiplication::Premultiplied);
    static Ref<ImageBitmap> createBlankImageBuffer(ScriptExecutionContext&, bool originClean);

    static void createCompletionHandler(ScriptExecutionContext&, Ref<HTMLImageElement>&&, ImageBitmapOptions&&, std::optional<IntRect>, ImageBitmapCompletionHandler&&);
    static void createCompletionHandler(ScriptExecutionContext&, Ref<SVGImageElement>&&, ImageBitmapOptions&&, std::optional<IntRect>, ImageBitmapCompletionHandler&&);
    static void createCompletionHandler(ScriptExecutionContext&, CachedImage*, ImageBitmapOptions&&, std::optional<IntRect>, ImageBitmapCompletionHandler&&);
#if ENABLE(VIDEO)
    static void createCompletionHandler(ScriptExecutionContext&, Ref<HTMLVideoElement>&&, ImageBitmapOptions&&, std::optional<IntRect>, ImageBitmapCompletionHandler&&);
#endif
    static void createCompletionHandler(ScriptExecutionContext&, Ref<ImageBitmap>&&, ImageBitmapOptions&&, std::optional<IntRect>, ImageBitmapCompletionHandler&&);
    static void createCompletionHandler(ScriptExecutionContext&, Ref<HTMLCanvasElement>&&, ImageBitmapOptions&&, std::optional<IntRect>, ImageBitmapCompletionHandler&&);
#if ENABLE(OFFSCREEN_CANVAS)
    static void createCompletionHandler(ScriptExecutionContext&, Ref<OffscreenCanvas>&&, ImageBitmapOptions&&, std::optional<IntRect>, ImageBitmapCompletionHandler&&);
#endif
#if ENABLE(WEB_CODECS)
    static void createCompletionHandler(ScriptExecutionContext&, Ref<WebCodecsVideoFrame>&&, ImageBitmapOptions&&, std::optional<IntRect>, ImageBitmapCompletionHandler&&);
#endif
    static void createCompletionHandler(ScriptExecutionContext&, CanvasBase&, ImageBitmapOptions&&, std::optional<IntRect>, ImageBitmapCompletionHandler&&);
    static void createCompletionHandler(ScriptExecutionContext&, Ref<Blob>&&, ImageBitmapOptions&&, std::optional<IntRect>, ImageBitmapCompletionHandler&&);
    static void createCompletionHandler(ScriptExecutionContext&, Ref<ImageData>&&, ImageBitmapOptions&&, std::optional<IntRect>, ImageBitmapCompletionHandler&&);
    static void createCompletionHandler(ScriptExecutionContext&, Ref<CSSStyleImageValue>&&, ImageBitmapOptions&&, std::optional<IntRect>, ImageBitmapCompletionHandler&&);
    static void createFromBuffer(ScriptExecutionContext&, Ref<ArrayBuffer>&&, String&& mimeType, long long expectedContentLength, const URL&, ImageBitmapOptions&&, std::optional<IntRect>, ImageBitmapCompletionHandler&&);

    mutable RefPtr<ImageBuffer> m_bitmap;
    RefPtr<ArrayPixelBuffer> m_cachedPixelData;
    WeakPtr<ScriptExecutionContext> m_scriptExecutionContext;
    std::atomic<size_t> m_memoryCost { 0 }; // Atomic, accessed from arbitrary thread by GC.
    RenderingMode m_renderingMode { RenderingMode::Unaccelerated };
    const bool m_originClean : 1 { false };
    const bool m_premultiplyAlpha : 1 { false };
    const bool m_forciblyPremultiplyAlpha : 1 { false };
    const AlphaPremultiplication m_bufferAlphaFormat : 1 { AlphaPremultiplication::Premultiplied };
};

}
