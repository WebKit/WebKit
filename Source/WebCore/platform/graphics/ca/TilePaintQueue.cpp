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

#include "config.h"
#include "TilePaintQueue.h"

#if USE(CG)

#include "GraphicsContextCG.h"
#include "IOSurface.h"
#include "TileController.h"
#include <wtf/MainThread.h>
#include <wtf/NeverDestroyed.h>
#include <wtf/RunLoop.h>
#include <wtf/WorkQueue.h>

namespace WebCore {

// Each paint holds a tile sized IOSurface and a CPU bitmap context.
static constexpr unsigned maximumPaintsInFlight { 2 };
// The longest a painted tile waits for the other visible tiles.
static constexpr Seconds swapDeadline { 16_ms };

static ConcurrentWorkQueue& tilePaintingWorkQueue()
{
    static NeverDestroyed<Ref<ConcurrentWorkQueue>> queue { ConcurrentWorkQueue::create("com.apple.WebCore.TilePainting"_s, WorkQueue::QOS::UserInteractive) };
    return queue.get();
}

// Paints with the CPU because an accelerated context would keep a GPU renderer and its caches in the process.
static std::unique_ptr<IOSurface> paintTile(const TilePaintRequest& request, const TilePainter& painter)
{
    ASSERT(!isMainThread());
    IntSize size { expandedIntSize(FloatSize { request.tileRect.size() }.scaled(request.deviceScaleFactor)) };
    auto surface { IOSurface::create(nullptr, size, ColorSpace::SRGB(), IOSurface::Name::LayerBacking, IOSurface::Format::BGRA) };
    if (!surface)
        return nullptr;

    {
        auto lockAndContext { surface->createBitmapPlatformContext() };
        if (!lockAndContext)
            return nullptr;

        GraphicsContextCG context { lockAndContext->context };
        context.clearRect(FloatRect { { }, size });
        // The same transform as a tile painted on the main thread.
        context.setCTM(AffineTransform { 1, 0, 0, -1, 0, static_cast<double>(size.height()) });
        context.scale(request.deviceScaleFactor);
        context.translate(-request.tileRect.x(), -request.tileRect.y());
        context.scale(request.tilingScale);
        FloatRect tileRectInLayerCoordinates { request.tileRect };
        tileRectInLayerCoordinates.scale(1 / request.tilingScale);
        context.clip(tileRectInLayerCoordinates);
        painter(context);
    }
    return surface;
}

TilePaintQueue::TilePaintQueue(TileController& controller)
    : m_controller(controller)
    , m_swapDeadlineTimer(*this, &TilePaintQueue::swapDeadlineTimerFired)
{
}

TilePaintQueue::~TilePaintQueue()
{
    ASSERT(isMainThread());
}

void TilePaintQueue::invalidate()
{
    m_controller = nullptr;
    m_swapDeadlineTimer.stop();
}

void TilePaintQueue::setNeedsScheduling()
{
    if (m_hasPendingScheduling || !m_controller)
        return;

    m_hasPendingScheduling = true;
    RunLoop::mainSingleton().dispatch([weakThis = ThreadSafeWeakPtr { *this }] {
        if (RefPtr protectedThis = weakThis)
            protectedThis->schedule();
    });
}

void TilePaintQueue::schedule()
{
    m_hasPendingScheduling = false;
    CheckedPtr controller { m_controller };
    if (!controller || m_paintsInFlight >= maximumPaintsInFlight)
        return;

    // The painter is created when a paint starts, so a queued paint never paints stale content.
    for (auto& [request, painter] : controller->startTilePaints(maximumPaintsInFlight - m_paintsInFlight))
        enqueuePaint(WTF::move(request), WTF::move(painter));
}

void TilePaintQueue::enqueuePaint(TilePaintRequest&& request, TilePainter&& painter)
{
    ++m_paintsInFlight;
    protect(tilePaintingWorkQueue())->dispatch([weakThis = ThreadSafeWeakPtr { *this }, request = WTF::move(request), painter = WTF::move(painter)] mutable {
        auto surface { paintTile(request, painter) };
        painter = nullptr;
        RunLoop::mainSingleton().dispatch([weakThis = WTF::move(weakThis), result = TilePaintResult { WTF::move(request), WTF::move(surface) }] mutable {
            if (RefPtr protectedThis = weakThis)
                protectedThis->didPaint(WTF::move(result));
        });
    });
}

void TilePaintQueue::didPaint(TilePaintResult&& result)
{
    ASSERT(isMainThread());
    ASSERT(m_paintsInFlight);
    --m_paintsInFlight;
    ++m_paintCount;

    CheckedPtr controller { m_controller };
    if (!controller)
        return;

    switch (controller->didPaintTile(WTF::move(result))) {
    case TilePaintOutcome::Dropped:
        break;
    case TilePaintOutcome::ReadyAndVisible:
        if (!controller->hasVisibleTilesWaitingForPaint()) {
            controller->setNeedsSwapTileContents();
            break;
        }
        [[fallthrough]];
    case TilePaintOutcome::Ready:
        if (!m_swapDeadlineTimer.isActive())
            m_swapDeadlineTimer.startOneShot(swapDeadline);
        break;
    }
    schedule();
}

void TilePaintQueue::swapDeadlineTimerFired()
{
    CheckedPtr controller { m_controller };
    if (!controller)
        return;

    m_hasSwapDeadlinePassed = true;
    controller->setNeedsSwapTileContents();
}

void TilePaintQueue::didSwapTileContents()
{
    m_hasSwapDeadlinePassed = false;
    m_swapDeadlineTimer.stop();
}

} // namespace WebCore

#endif // USE(CG)
