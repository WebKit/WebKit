/*
 * Copyright (C) 2026 Igalia S.L.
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

#if USE(COORDINATED_GRAPHICS) && USE(SKIA)
#include "CoordinatedBackingStoreProxy.h"
#include "FloatRect.h"
#include "IntRect.h"
#include "SkiaDamageRegion.h"
WTF_IGNORE_WARNINGS_IN_THIRD_PARTY_CODE_BEGIN
#include <skia/core/SkCanvas.h>
#include <skia/core/SkSurface.h>
WTF_IGNORE_WARNINGS_IN_THIRD_PARTY_CODE_END
#include <wtf/HashMap.h>
#include <wtf/Noncopyable.h>

namespace WebCore {
class BitmapTexture;
class CoordinatedTileBuffer;
class Damage;

class SkiaBackingStore {
    WTF_MAKE_TZONE_ALLOCATED(SkiaBackingStore);
public:
    SkiaBackingStore() = default;
    ~SkiaBackingStore() = default;

    float scale() const { return m_scale; }
    bool hasPendingTileUpdates() const { return m_hasPendingTileUpdates; }
    FloatSize size() const { return m_size; }

    SkSamplingOptions samplingOptionsForMatrix(const SkMatrix&) const;
    bool requiresStrictSourceConstraint(SkSamplingOptions sampling) const { return sampling.filter == SkFilterMode::kLinear && m_hasPaddedTiles; }

    void update(const FloatSize&, float scale, CoordinatedBackingStoreProxy::Update&&);

    enum class ProcessHiddenTiles : bool { No, Yes };
    bool processPendingTileUpdates(ProcessHiddenTiles, std::optional<Damage>&, const Function<bool()>& shouldStopProcessingTiles = nullptr);

    SkRegion uncoveredArea(SkCanvas&, const SkMatrix&) const;

    // How far a rect, in layer coordinates, reaches past the tiles that are ready to paint. A side that
    // is covered reports zero.
    struct Overhang {
        float top { 0 };
        float bottom { 0 };
        float left { 0 };
        float right { 0 };
    };
    Overhang overhang(const FloatRect&) const;
    void paintToCanvas(SkCanvas&, const SkPaint&, const SkiaDamageRegion* = nullptr);
    void appendImageSetEntries(SkCanvas&, const SkMatrix& ctm, size_t matrixIndex, float opacity, bool enableAntialias, Vector<SkCanvas::ImageSetEntry>& images, const SkiaDamageRegion* = nullptr) const;

    void drawDebugBorders(SkCanvas&, const SkPaint&);

private:
    class Tile {
        WTF_MAKE_NONCOPYABLE(Tile);
    public:
        Tile() = default;
        explicit Tile(float scale)
            : m_scale(scale)
        {
        }

        Tile(Tile&&) = default;
        Tile& operator=(Tile&&) = default;

        ~Tile() = default;

        void setIsVisible(bool isVisible) { m_isVisible = isVisible; }

        void scheduleUpdate(const IntRect& dirtyRect, Vector<IntRect, 1>&& damageRects, const IntRect& tileRect, Ref<CoordinatedTileBuffer>&&);
        bool processPendingUpdateIfNeeded(ProcessHiddenTiles, std::optional<Damage>&, const Function<bool()>& shouldStopProcessingTiles);

        const FloatRect& rect() const LIFETIME_BOUND { return m_rect; }
        sk_sp<SkImage> image() const;
        bool isReadyToPaint() const;
        bool isPadded() const;
        bool hasPendingUpdates() const;

        // Logical region to sample from image() - smaller than the image for padded super-tiled textures.
        SkRect imageSourceRect() const;

    private:
        void ensureTexture(const IntSize&, CoordinatedTileBuffer&);
        void update(const IntRect& dirtyRect, const IntRect& tileRect, CoordinatedTileBuffer&);

        struct Update {
            IntRect tileRect;
            IntRect dirtyRect;
            Vector<IntRect, 1> damageRects;
            Ref<CoordinatedTileBuffer> buffer;
        };

        float m_scale { 1. };
        bool m_isVisible { false };
        FloatRect m_rect;
        Vector<Update> m_pendingUpdates;
        sk_sp<SkSurface> m_surface;
        RefPtr<BitmapTexture> m_texture;
        mutable sk_sp<SkImage> m_cachedImage;
    };

    HashMap<uint32_t, Tile> m_tiles;
    FloatSize m_size;
    float m_scale { 1. };
    bool m_hasPendingTileUpdates { false };
    bool m_hasPaddedTiles { false };
};

} // namespace WebCore

#endif // USE(COORDINATED_GRAPHICS) && USE(SKIA)
