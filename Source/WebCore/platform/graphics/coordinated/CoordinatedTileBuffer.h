/*
 * Copyright (C) 2017 Metrological Group B.V.
 * Copyright (C) 2017, 2024 Igalia S.L.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions
 * are met:
 *
 * 1. Redistributions of source code must retain the above copyright
 *    notice, this list of conditions and the following disclaimer.
 * 2. Redistributions in binary form must reproduce the above
 *    copyright notice, this list of conditions and the following
 *    disclaimer in the documentation and/or other materials provided
 *    with the distribution.
 *
 * THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS
 * "AS IS" AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT
 * LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR
 * A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT
 * HOLDER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL,
 * SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT
 * LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE,
 * DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY
 * THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
 * OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

#pragma once

#if USE(COORDINATED_GRAPHICS)

#include "IntSize.h"
#include "PixelFormat.h"
#include <wtf/Condition.h>
#include <wtf/Lock.h>
#include <wtf/Ref.h>
#include <wtf/ThreadSafeRefCounted.h>
#include <wtf/Vector.h>

#if USE(SKIA)
WTF_IGNORE_WARNINGS_IN_THIRD_PARTY_CODE_BEGIN
#include <skia/core/SkCanvas.h>
#include <skia/core/SkSurface.h>
#include <skia/private/chromium/GrDeferredDisplayList.h>
#include <skia/private/chromium/GrDeferredDisplayListRecorder.h>
#include <skia/private/chromium/GrSurfaceCharacterization.h>
WTF_IGNORE_WARNINGS_IN_THIRD_PARTY_CODE_END
#endif

#if USE(CAIRO)
#include "RefPtrCairo.h"
#endif

namespace WebCore {

class CoordinatedTileBuffer : public ThreadSafeRefCounted<CoordinatedTileBuffer> {
public:
    enum Flag {
        NoFlags = 0,
        SupportsAlpha = 1 << 0,
    };
    using Flags = unsigned;

    WEBCORE_EXPORT virtual ~CoordinatedTileBuffer();

    virtual IntSize size() const = 0;
    virtual PixelFormat pixelFormat() const = 0;
    virtual bool isBackedByOpenGL() const = 0;

    bool supportsAlpha() const { return m_flags & SupportsAlpha; }

    enum class PaintingState : uint8_t {
        Pending,
        Painting,
        Complete,
        Cancelled
    };

    PaintingState paintingState() const;

    enum class BeginPaintingResult : uint8_t { Started, Failed, Cancelled };
    BeginPaintingResult beginPainting();

    // Resets the tile rendering update ID and returns the previous value.
    std::optional<uint64_t> completePainting();

    // Cancels painting if pending, resets the tile rendering update ID and returns the previous value. If the
    // current rendering update ID is given, a buffer required by a previous rendering update is left untouched.
    std::optional<uint64_t> cancelPainting(std::optional<uint64_t> renderingUpdateID = std::nullopt);

    enum class IsInScrollDirection : bool { No, Yes };

    // Returns:
    //   - When the tile became hidden: the old tile rendering update ID.
    //   - when the tile became visible: the new tile rendering update ID.
    //   - When visibility didn't change: std::nullopt.
    std::optional<uint64_t> updatePriority(unsigned distance, IsInScrollDirection, uint64_t renderingUpdateID);

    void waitUntilPaintingFinished();

    unsigned distance() const;

    struct Priority {
        std::optional<uint64_t> renderingUpdateID;
        unsigned distance { 0 };
        IsInScrollDirection isInScrollDirection { IsInScrollDirection::No };
    };
    Priority priority() const;

#if USE(SKIA)
    virtual SkCanvas* canvas() = 0;
#endif

    static void resetMemoryUsage();
    static double getMemoryUsage();

protected:
    CoordinatedTileBuffer(Flags, unsigned distance, IsInScrollDirection, std::optional<uint64_t> renderingUpdateID);

    static Lock s_layersMemoryUsageLock;
    static double s_currentLayersMemoryUsage;
    static double s_maxLayersMemoryUsage;

    static void didAllocateMemory(size_t);
    static void didReleaseMemory(size_t);

    virtual bool prepareForPainting() = 0;
    virtual void finishPainting() = 0;

    struct {
        mutable Lock lock;
        Condition condition;
        PaintingState state WTF_GUARDED_BY_LOCK(lock) { PaintingState::Pending };
        std::optional<uint64_t> renderingUpdateID WTF_GUARDED_BY_LOCK(lock);
        unsigned distance WTF_GUARDED_BY_LOCK(lock) { 0 };
        IsInScrollDirection isInScrollDirection WTF_GUARDED_BY_LOCK(lock) { IsInScrollDirection::No };
    } m_painting;

private:
    Flags m_flags;
};

class CoordinatedUnacceleratedTileBuffer final : public CoordinatedTileBuffer {
public:
    WEBCORE_EXPORT static Ref<CoordinatedTileBuffer> create(const IntSize&, Flags, unsigned distance, IsInScrollDirection, std::optional<uint64_t> renderingUpdateID);
    WEBCORE_EXPORT virtual ~CoordinatedUnacceleratedTileBuffer();

    Vector<unsigned char> takeData();
    int stride() const { return m_size.width() * 4; }

#if USE(CAIRO)
    RefPtr<cairo_surface_t> createSurface();
#endif

private:
    CoordinatedUnacceleratedTileBuffer(const IntSize&, Flags, unsigned distance, IsInScrollDirection, std::optional<uint64_t> renderingUpdateID);

    bool tryAllocateData();

    bool isBackedByOpenGL() const final { return false; }
    IntSize size() const final { return m_size; }
    PixelFormat pixelFormat() const final { return PixelFormat::BGRA8; }

    bool prepareForPainting() final;
    void finishPainting() final;

#if USE(SKIA)
    SkCanvas* canvas() final;
#endif

    Vector<unsigned char> m_data;
    IntSize m_size;
#if USE(SKIA)
    sk_sp<SkSurface> m_surface;
#endif
};

#if USE(SKIA)
class CoordinatedAcceleratedTileBuffer final : public CoordinatedTileBuffer {
public:
    WEBCORE_EXPORT static Ref<CoordinatedTileBuffer> create(const sk_sp<GrContextThreadSafeProxy>&, const IntSize&, Flags, unsigned distance, IsInScrollDirection, std::optional<uint64_t> renderingUpdateID);
    WEBCORE_EXPORT virtual ~CoordinatedAcceleratedTileBuffer();

    sk_sp<GrDeferredDisplayList> takeDisplayList() { return std::exchange(m_displayList, nullptr); }

private:
    CoordinatedAcceleratedTileBuffer(GrSurfaceCharacterization&&, Flags, unsigned distance, IsInScrollDirection, std::optional<uint64_t> renderingUpdateID);

    bool isBackedByOpenGL() const final { return true; }
    IntSize size() const final;
    PixelFormat pixelFormat() const final { return PixelFormat::RGBA8; }

    bool prepareForPainting() final;
    void finishPainting() final;

    SkCanvas* canvas() final;

    GrSurfaceCharacterization m_characterization;
    std::optional<GrDeferredDisplayListRecorder> m_recorder;
    sk_sp<GrDeferredDisplayList> m_displayList;
};
#endif // USE(SKIA)

} // namespace WebCore

#endif // USE(COORDINATED_GRAPHICS)
