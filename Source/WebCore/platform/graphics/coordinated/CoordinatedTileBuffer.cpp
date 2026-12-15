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

#include "config.h"
#include "CoordinatedTileBuffer.h"

#if USE(COORDINATED_GRAPHICS)

#if USE(SKIA)
#include "FontRenderOptions.h"
#include "PlatformDisplay.h"
#include "ProcessCapabilities.h"
#include "SkiaUtilities.h"
WTF_IGNORE_WARNINGS_IN_THIRD_PARTY_CODE_BEGIN
#include <skia/core/SkColorSpace.h>
#include <skia/core/SkImageInfo.h>
WTF_IGNORE_WARNINGS_IN_THIRD_PARTY_CODE_END
#include <wtf/MainThread.h>
#endif

#if USE(CAIRO)
#include <cairo.h>
#endif

namespace WebCore {

Lock CoordinatedTileBuffer::s_layersMemoryUsageLock;
double CoordinatedTileBuffer::s_currentLayersMemoryUsage = 0.0;
double CoordinatedTileBuffer::s_maxLayersMemoryUsage = 0.0;

void CoordinatedTileBuffer::resetMemoryUsage()
{
    Locker locker { s_layersMemoryUsageLock };
    s_maxLayersMemoryUsage = s_currentLayersMemoryUsage;
}

double CoordinatedTileBuffer::getMemoryUsage()
{
    // The memory usage is max of memory usage since last resetMemoryUsage or getMemoryUsage.
    Locker locker { s_layersMemoryUsageLock };
    const auto memoryUsage = s_maxLayersMemoryUsage;
    s_maxLayersMemoryUsage = s_currentLayersMemoryUsage;
    return memoryUsage;
}

void CoordinatedTileBuffer::didAllocateMemory(size_t size)
{
    ASSERT(size);

    Locker locker { s_layersMemoryUsageLock };
    s_currentLayersMemoryUsage += size;
    s_maxLayersMemoryUsage = std::max(s_maxLayersMemoryUsage, s_currentLayersMemoryUsage);
}

void CoordinatedTileBuffer::didReleaseMemory(size_t size)
{
    if (!size)
        return;

    Locker locker { s_layersMemoryUsageLock };
    s_currentLayersMemoryUsage -= size;
}

CoordinatedTileBuffer::BeginPaintingResult CoordinatedTileBuffer::beginPainting()
{
    {
        Locker locker { m_painting.lock };
        if (m_painting.state == PaintingState::Cancelled)
            return BeginPaintingResult::Cancelled;

        ASSERT(m_painting.state == PaintingState::Pending);
        m_painting.state = PaintingState::Painting;
    }

    return prepareForPainting() ? BeginPaintingResult::Started : BeginPaintingResult::Failed;
}

std::optional<uint64_t> CoordinatedTileBuffer::completePainting()
{
    finishPainting();

    Locker locker { m_painting.lock };
    ASSERT(m_painting.state == PaintingState::Painting);
    m_painting.state = PaintingState::Complete;
    m_painting.condition.notifyAll();

    return std::exchange(m_painting.renderingUpdateID, std::nullopt);
}

std::optional<uint64_t> CoordinatedTileBuffer::cancelPainting(std::optional<uint64_t> renderingUpdateID)
{
    Locker locker { m_painting.lock };
    // If renderingUpdateID is given, a buffer required by a previous rendering update that hasn't been composited yet is not cancelled.
    if (renderingUpdateID && m_painting.renderingUpdateID && *m_painting.renderingUpdateID < *renderingUpdateID)
        return std::nullopt;

    if (m_painting.state == PaintingState::Pending) {
        m_painting.state = PaintingState::Cancelled;
        m_painting.condition.notifyAll();
    }

    return std::exchange(m_painting.renderingUpdateID, std::nullopt);
}

std::optional<uint64_t> CoordinatedTileBuffer::updatePriority(unsigned distance, IsInScrollDirection isInScrollDirection, uint64_t renderingUpdateID)
{
    Locker locker { m_painting.lock };
    m_painting.distance = distance;
    m_painting.isInScrollDirection = isInScrollDirection;

    if (m_painting.state == PaintingState::Complete || m_painting.state == PaintingState::Cancelled)
        return std::nullopt;

    if (distance) {
        // A tile that becomes hidden is still required by a previous rendering update that showed it visible
        // and hasn't been composited yet, so only drop the requirement if it was added by the current one.
        if (m_painting.renderingUpdateID && *m_painting.renderingUpdateID < renderingUpdateID)
            return std::nullopt;

        // When the tile becomes hidden we reset the renderingUpdateID and return the previous one to be passed to didPaintTile().
        return std::exchange(m_painting.renderingUpdateID, std::nullopt);
    }

    // A tile that is already required by a previous rendering update keeps its renderingUpdateID, since it's
    // the one counted as pending. Otherwise the tile becomes visible and we return the new renderingUpdateID
    // to be passed to willPaintTile().
    if (m_painting.renderingUpdateID)
        return std::nullopt;

    m_painting.renderingUpdateID = renderingUpdateID;
    return renderingUpdateID;
}

CoordinatedTileBuffer::PaintingState CoordinatedTileBuffer::paintingState() const
{
    Locker locker { m_painting.lock };
    return m_painting.state;
}

unsigned CoordinatedTileBuffer::distance() const
{
    Locker locker { m_painting.lock };
    return m_painting.distance;
}

CoordinatedTileBuffer::Priority CoordinatedTileBuffer::priority() const
{
    Locker locker { m_painting.lock };
    return { m_painting.renderingUpdateID, m_painting.distance, m_painting.isInScrollDirection };
}

void CoordinatedTileBuffer::waitUntilPaintingFinished()
{
    Locker locker { m_painting.lock };
    // Only wait for visible tiles, pre-rendered ones are processed by the compositor when ready.
    if (m_painting.distance)
        return;
    m_painting.condition.wait(m_painting.lock, [this] {
        assertIsHeld(m_painting.lock);
        return m_painting.state == PaintingState::Complete || m_painting.state == PaintingState::Cancelled;
    });
}

Ref<CoordinatedTileBuffer> CoordinatedUnacceleratedTileBuffer::create(const IntSize& size, Flags flags, unsigned distance, IsInScrollDirection isInScrollDirection, std::optional<uint64_t> renderingUpdateID)
{
    return adoptRef(*new CoordinatedUnacceleratedTileBuffer(size, flags, distance, isInScrollDirection, renderingUpdateID));
}

CoordinatedUnacceleratedTileBuffer::CoordinatedUnacceleratedTileBuffer(const IntSize& size, Flags flags, unsigned distance, IsInScrollDirection isInScrollDirection, std::optional<uint64_t> renderingUpdateID)
    : CoordinatedTileBuffer(flags, distance, isInScrollDirection, renderingUpdateID)
    , m_size(size)
{
}

CoordinatedUnacceleratedTileBuffer::~CoordinatedUnacceleratedTileBuffer()
{
    didReleaseMemory(m_data.size());
}

Vector<unsigned char> CoordinatedUnacceleratedTileBuffer::takeData()
{
    auto data = WTF::move(m_data);
    didReleaseMemory(data.size());
    return data;
}

bool CoordinatedUnacceleratedTileBuffer::tryAllocateData()
{
    const auto checkedArea = m_size.area<RecordOverflow>() * 4;
    if (checkedArea.hasOverflowed() || !checkedArea.value() || !m_data.tryReserveCapacity(checkedArea.value()))
        return false;

    m_data.grow(checkedArea.value());
    didAllocateMemory(m_data.size());
    return true;
}

#if USE(CAIRO)
bool CoordinatedUnacceleratedTileBuffer::prepareForPainting()
{
    return tryAllocateData();
}

RefPtr<cairo_surface_t> CoordinatedUnacceleratedTileBuffer::createSurface()
{
    ASSERT(!m_data.isEmpty());
    m_data.fill(0);
    return adoptRef(cairo_image_surface_create_for_data(m_data.mutableSpan().data(), CAIRO_FORMAT_ARGB32, m_size.width(), m_size.height(), m_size.width() * 4));
}

void CoordinatedUnacceleratedTileBuffer::finishPainting()
{
}
#endif

#if USE(SKIA)
bool CoordinatedUnacceleratedTileBuffer::prepareForPainting()
{
    if (tryAllocateData()) {
        auto alphaType = supportsAlpha() ? kPremul_SkAlphaType : kOpaque_SkAlphaType;
        auto imageInfo = SkImageInfo::Make(m_size.width(), m_size.height(), kBGRA_8888_SkColorType, alphaType, SkColorSpace::MakeSRGB());
        auto properties = FontRenderOptions::singleton().createSurfaceProps(0, imageInfo.isOpaque() ? std::nullopt : std::optional { kUnknown_SkPixelGeometry });
        m_surface = SkSurfaces::WrapPixels(imageInfo, m_data.mutableSpan().data(), imageInfo.minRowBytes64(), &properties);
    }

    if (m_surface)
        return true;

    didReleaseMemory(m_data.size());
    m_data.clear();
    return false;
}

SkCanvas* CoordinatedUnacceleratedTileBuffer::canvas()
{
    ASSERT(m_surface);
    return m_surface->getCanvas();
}

void CoordinatedUnacceleratedTileBuffer::finishPainting()
{
    m_surface = nullptr;
}

Ref<CoordinatedTileBuffer> CoordinatedAcceleratedTileBuffer::create(const sk_sp<GrContextThreadSafeProxy>& threadSafeGrContext, const IntSize& size, Flags flags, unsigned distance, IsInScrollDirection isInScrollDirection, std::optional<uint64_t> renderingUpdateID)
{
    auto alphaType = (flags & SupportsAlpha) ? kPremul_SkAlphaType : kOpaque_SkAlphaType;
    auto imageInfo = SkImageInfo::Make(size.width(), size.height(), kRGBA_8888_SkColorType, alphaType, SkColorSpace::MakeSRGB());
    auto backendFormat = threadSafeGrContext->defaultBackendFormat(kRGBA_8888_SkColorType, GrRenderable::kYes);
    ASSERT(backendFormat.isValid());
    auto properties = FontRenderOptions::singleton().createSurfaceProps(0, imageInfo.isOpaque() ? std::nullopt : std::optional { kUnknown_SkPixelGeometry });
    auto maxResourceCacheBytes = PlatformDisplay::sharedDisplay().maxSkiaResourceCacheBytes();
    auto characterization = threadSafeGrContext->createCharacterization(maxResourceCacheBytes, imageInfo, backendFormat, 0, kTopLeft_GrSurfaceOrigin, properties, skgpu::Mipmapped::kNo);
    return adoptRef(*new CoordinatedAcceleratedTileBuffer(WTF::move(characterization), flags, distance, isInScrollDirection, renderingUpdateID));
}

CoordinatedAcceleratedTileBuffer::CoordinatedAcceleratedTileBuffer(GrSurfaceCharacterization&& characterization, Flags flags, unsigned distance, IsInScrollDirection isInScrollDirection, std::optional<uint64_t> renderingUpdateID)
    : CoordinatedTileBuffer(flags, distance, isInScrollDirection, renderingUpdateID)
    , m_characterization(WTF::move(characterization))
{
}

CoordinatedAcceleratedTileBuffer::~CoordinatedAcceleratedTileBuffer() = default;

IntSize CoordinatedAcceleratedTileBuffer::size() const
{
    return { m_characterization.width(), m_characterization.height() };
}

bool CoordinatedAcceleratedTileBuffer::prepareForPainting()
{
    m_recorder.emplace(m_characterization);
    return true;
}

SkCanvas* CoordinatedAcceleratedTileBuffer::canvas()
{
    ASSERT(m_recorder);
    return m_recorder->getCanvas();
}

void CoordinatedAcceleratedTileBuffer::finishPainting()
{
    if (!m_recorder)
        return;

    m_displayList = m_recorder->detach();
    m_recorder.reset();
}

#endif // USE(SKIA)

CoordinatedTileBuffer::CoordinatedTileBuffer(Flags flags, unsigned distance, IsInScrollDirection isInScrollDirection, std::optional<uint64_t> renderingUpdateID)
    : m_flags(flags)
{
    m_painting.distance = distance;
    m_painting.isInScrollDirection = isInScrollDirection;
    if (!distance)
        m_painting.renderingUpdateID = renderingUpdateID;
}

CoordinatedTileBuffer::~CoordinatedTileBuffer() = default;

} // namespace WebCore

#endif // USE(COORDINATED_GRAPHICS)
