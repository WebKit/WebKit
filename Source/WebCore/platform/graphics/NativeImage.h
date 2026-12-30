/*
 * Copyright (C) 2004-2026 Apple Inc. All rights reserved.
 * Copyright (C) 2007-2008 Torch Mobile, Inc.
 * Copyright (C) 2012 Company 100 Inc.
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
 * THIS SOFTWARE IS PROVIDED BY APPLE INC. ``AS IS'' AND ANY
 * EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
 * IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR
 * PURPOSE ARE DISCLAIMED.  IN NO EVENT SHALL APPLE INC. OR
 * CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL,
 * EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO,
 * PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR
 * PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY
 * OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
 * OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

#pragma once

#include <WebCore/DecodingOptions.h>
#include <WebCore/FloatRect.h>
#include <WebCore/GainMap.h>
#include <WebCore/ImageTypes.h>
#include <WebCore/PixelFormat.h>
#include <WebCore/PlatformImage.h>
#include <WebCore/RenderingResource.h>
#include <wtf/CheckedRef.h>
#include <wtf/Lock.h>
#include <wtf/TZoneMalloc.h>
#include <wtf/Vector.h>

#if ENABLE(ADAPTIVE_DARK_MODE) && USE(CG)
#include <WebCore/IntRectHash.h>
#include <wtf/HashMap.h>
#endif

#if USE(SKIA)
class GrDirectContext;
#endif

#if HAVE(IOSURFACE)
typedef struct CF_BRIDGED_TYPE(id) __CVBuffer* CVPixelBufferRef;
#endif

namespace WebCore {

class Color;
class ColorSpace;
class FloatRect;
class FragmentedSharedBuffer;
class GraphicsContext;
class IntSize;
class NativeImageBackend;
class PixelBuffer;
class ShareableBitmap;
struct ImageOrientation;

class NativeImage : public ThreadSafeRefCounted<NativeImage>, public CanMakeThreadSafeCheckedPtr<NativeImage> {
    WTF_MAKE_TZONE_ALLOCATED(NativeImage);
    WTF_OVERRIDE_DELETE_FOR_CHECKED_PTR(NativeImage);
public:
#if USE(SKIA)
    static WEBCORE_EXPORT RefPtr<NativeImage> create(PlatformImagePtr&&, std::optional<GainMap>&&, GrDirectContext* = nullptr);
    static WEBCORE_EXPORT RefPtr<NativeImage> create(PlatformImagePtr&&, GrDirectContext* = nullptr);
    // Creates a NativeImage that is intended to be drawn once or only few times. Signals the platform to avoid generating any caches for the image.
    static WEBCORE_EXPORT RefPtr<NativeImage> createTransient(PlatformImagePtr&&, GrDirectContext* = nullptr);
#else
    static WEBCORE_EXPORT RefPtr<NativeImage> create(PlatformImagePtr&&, std::optional<GainMap>&&);
    static WEBCORE_EXPORT RefPtr<NativeImage> create(PlatformImagePtr&&);
    // Creates a NativeImage that is intended to be drawn once or only few times. Signals the platform to avoid generating any caches for the image.
    static WEBCORE_EXPORT RefPtr<NativeImage> createTransient(PlatformImagePtr&&);
#endif

#if USE(CG)
    WEBCORE_EXPORT static RefPtr<NativeImage> create(RetainPtr<CVPixelBufferRef>, CGImageAlphaInfo, RetainPtr<CGColorSpaceRef>, Headroom contentHeadroom = Headroom::None);
    WEBCORE_EXPORT static RefPtr<NativeImage> createTransient(RetainPtr<CVPixelBufferRef>, CGImageAlphaInfo, RetainPtr<CGColorSpaceRef>, Headroom contentHeadroom = Headroom::None);
#endif
    WEBCORE_EXPORT static RefPtr<NativeImage> create(Ref<PixelBuffer>&&);
    WEBCORE_EXPORT static std::optional<Ref<NativeImage>> create(RefPtr<ShareableBitmap>&&); // Uses `std::optional<Ref<...>>` to conform to the interface needed by IPC infrastructure.
    WEBCORE_EXPORT static RefPtr<NativeImage> create(FragmentedSharedBuffer&, AlphaOption = AlphaOption::Premultiplied, GammaAndColorProfileOption = GammaAndColorProfileOption::Applied);
    WEBCORE_EXPORT static RefPtr<NativeImage> createFromPlatformResource(StringView name);

    WEBCORE_EXPORT virtual ~NativeImage();

    WEBCORE_EXPORT virtual PlatformImagePtr platformImage() const;
    NODELETE WEBCORE_EXPORT const std::optional<GainMap>& gainMap() const LIFETIME_BOUND;
    WEBCORE_EXPORT virtual IntSize size() const;
    WEBCORE_EXPORT virtual bool hasAlpha() const;
    WEBCORE_EXPORT size_t sizeInBytes() const;
    std::optional<Color> singlePixelSolidColor() const;
    WEBCORE_EXPORT virtual ColorSpace colorSpace() const;

    WEBCORE_EXPORT RefPtr<ShareableBitmap> toShareableBitmap() const;
    // The pixels are held elsewhere and cannot be read in this process: platformImage() is null, and
    // only a compositor can display the image.
    virtual bool isDisplayOnly() const { return false; }

    // Tightly packed unpremultiplied pixels at the depth they were decoded at.
    struct UnpremultipliedPixels {
        Vector<uint8_t> pixels;
        PixelFormat format { PixelFormat::RGBA8 };
    };
    // Empty pixels when the decoded form cannot be read this way; the caller composites instead.
    WEBCORE_EXPORT UnpremultipliedPixels unpremultipliedPixels() const;
    WEBCORE_EXPORT bool hasHDRContent() const;
    bool hasHDRGainMap() const { return m_gainMap.has_value(); }
    Headroom baseImageHeadroom() const { return m_baseImageHeadroom; }
    Headroom headroom() const { return m_headroom; }

    RefPtr<NativeImage> rotatedImage(ImageOrientation);

#if ENABLE(ADAPTIVE_DARK_MODE) && USE(CG)
    ImagePaintTimeTransformation paintTimeTransformation(std::optional<FloatRect> sourceRect = std::nullopt) const;
#endif

    void clearSubimages();

    WEBCORE_EXPORT void replacePlatformImage(PlatformImagePtr&&) const;

#if USE(SKIA) || USE(COORDINATED_GRAPHICS)
    uint64_t uniqueID() const;
#endif

#if USE(SKIA)
    GrDirectContext* grContext() const { return m_grContext; }
    bool isRGBAF16ColorType() const;
#endif

    void addObserver(WeakRef<RenderingResourceObserver>&& observer) const
    {
        m_observers.add(WTF::move(observer));
    }

    RenderingResourceIdentifier renderingResourceIdentifier() const
    {
        return m_renderingResourceIdentifier;
    }

protected:
    WEBCORE_EXPORT NativeImage();
#if USE(SKIA)
    WEBCORE_EXPORT NativeImage(PlatformImagePtr&&, std::optional<GainMap>&&, GrDirectContext*);
#else
    WEBCORE_EXPORT NativeImage(PlatformImagePtr&&, std::optional<GainMap>&&);
#endif

    void computeHeadroom() const WTF_REQUIRES_LOCK(m_lock);

    mutable Lock m_lock;
    mutable PlatformImagePtr m_platformImage WTF_GUARDED_BY_LOCK(m_lock);
    mutable std::optional<GainMap> m_gainMap;
    mutable Headroom m_baseImageHeadroom { Headroom::None };
    mutable Headroom m_headroom { Headroom::None };
    mutable WeakHashSet<RenderingResourceObserver> m_observers;
#if ENABLE(ADAPTIVE_DARK_MODE) && USE(CG)
    mutable std::optional<ImagePaintTimeTransformation> m_paintTimeTransformation WTF_GUARDED_BY_LOCK(m_lock);
    mutable HashMap<IntRect, ImagePaintTimeTransformation> m_subimagePaintTimeTransformations WTF_GUARDED_BY_LOCK(m_lock);
#endif
    RenderingResourceIdentifier m_renderingResourceIdentifier { RenderingResourceIdentifier::generate() };
#if USE(SKIA)
    GrDirectContext* m_grContext { nullptr };
#endif
};

} // namespace WebCore
