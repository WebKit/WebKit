/*
 * Copyright (C) 2024 Igalia S.L.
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
#include "CoordinatedSceneState.h"

#if USE(COORDINATED_GRAPHICS)
#include <WebCore/CoordinatedPlatformLayer.h>
#include <wtf/MainThread.h>
#include <wtf/TZoneMallocInlines.h>

namespace WebKit {
using namespace WebCore;

WTF_MAKE_TZONE_ALLOCATED_IMPL(CoordinatedSceneState);

CoordinatedSceneState::CoordinatedSceneState()
    : m_rootLayer(CoordinatedPlatformLayer::create())
{
    ASSERT(isMainRunLoop());
    m_committedLayers.add(m_rootLayer);
}

CoordinatedSceneState::~CoordinatedSceneState()
{
    ASSERT(m_layers.isEmpty());
    ASSERT(m_layersToAdd.isEmpty());
    ASSERT(m_layersToRemove.isEmpty());
    ASSERT(m_committedLayers.isEmpty());
}

void CoordinatedSceneState::setRootLayerChildren(Vector<Ref<CoordinatedPlatformLayer>>&& children)
{
    ASSERT(isMainRunLoop());

    {
        Locker locker { m_rootLayer->lock() };
        m_rootLayer->setChildren(WTF::move(children));
    }
    m_didChangeLayers = true;
}

void CoordinatedSceneState::addLayer(CoordinatedPlatformLayer& layer)
{
    assertIsMainThread();

    ASSERT(!m_layersToRemove.contains(layer));
    m_layers.add(layer);
    m_layersToAdd.add(layer);
    m_didChangeLayers = true;
}

void CoordinatedSceneState::removeLayer(CoordinatedPlatformLayer& layer)
{
    assertIsMainThread();

    m_layers.remove(layer);
    m_layersToAdd.remove(layer);
    m_layersToRemove.add(layer);
    m_didChangeLayers = true;
}

void CoordinatedSceneState::setViewportSize(const IntSize& size, float deviceScaleFactor)
{
    assertIsMainThread();

    {
        Locker locker { m_rootLayer->lock() };
        m_rootLayer->setSize(size);
    }

    m_pendingViewportSize = { size.scaled(deviceScaleFactor), deviceScaleFactor };
}

void CoordinatedSceneState::didChangeLayerPendingScrollingPosition(CoordinatedPlatformLayer& layer)
{
    Locker locker { m_layersWithPendingScrollingPositionLock };
    ASSERT(!m_layersWithPendingScrollingPosition.contains(Ref { layer }));
    m_layersWithPendingScrollingPosition.append(layer);
}

void CoordinatedSceneState::layerNeedsBackingStoreUpdate(CoordinatedPlatformLayer& layer)
{
    assertIsMainThread();
    ASSERT(!m_layersWithPendingBackingStoreUpdate.contains(Ref { layer }));
    m_layersWithPendingBackingStoreUpdate.append(layer);
}

void CoordinatedSceneState::updatePendingBackingStores()
{
    assertIsMainThread();
    auto layersWithPendingBackingStoreUpdate = WTF::move(m_layersWithPendingBackingStoreUpdate);
    for (Ref layer : layersWithPendingBackingStoreUpdate)
        layer->updateBackingStore();
}

bool CoordinatedSceneState::flush(uint64_t renderingUpdateID)
{
    assertIsMainThread();

    RenderingUpdate renderingUpdate(renderingUpdateID);
    renderingUpdate.viewportSize = std::exchange(m_pendingViewportSize, std::nullopt);

    bool didChangeLayers = m_didChangeLayers.exchange(false);
    if (didChangeLayers) {
        renderingUpdate.layersAdded = WTF::move(m_layersToAdd);
        renderingUpdate.layersRemoved = WTF::move(m_layersToRemove);
    }

    renderingUpdate.hasLayerChanges = m_rootLayer->commitPendingRenderingUpdateProperties(renderingUpdateID);
    for (Ref layer : m_layers)
        renderingUpdate.hasLayerChanges |= layer->commitPendingRenderingUpdateProperties(renderingUpdateID);

    if (renderingUpdate.isEmpty()) {
        // Make sure a composition is requested if the rendering update has pending tiles.
        Locker locker { m_pendingTilesLock };
        return m_pendingTiles.containsIf([&](const auto& counter) {
            return counter.renderingUpdateID == renderingUpdateID;
        });
    }

    Locker locker { m_renderingUpdatesQueueLock };
    m_renderingUpdatesQueue.append(WTF::move(renderingUpdate));
    return true;
}

void CoordinatedSceneState::commitPendingScrollingPositions()
{
    Locker stateLock { m_stateLock };

    Vector<Ref<CoordinatedPlatformLayer>> layers;
    {
        Locker pendingLayersLock { m_layersWithPendingScrollingPositionLock };
        layers = WTF::move(m_layersWithPendingScrollingPosition);
    }

    for (Ref layer : layers)
        layer->commitPendingScrollingPosition();
}

Vector<CoordinatedSceneState::RenderingUpdate, 2> CoordinatedSceneState::takeRenderingUpdates(uint64_t renderingUpdateID)
{
    Locker locker { m_renderingUpdatesQueueLock };
    Vector<RenderingUpdate, 2> renderingUpdates;
    ASSERT(m_renderingUpdatesQueue.size() <= 2);
    while (!m_renderingUpdatesQueue.isEmpty() && m_renderingUpdatesQueue.first().id <= renderingUpdateID)
        renderingUpdates.append(m_renderingUpdatesQueue.takeFirst());

    return renderingUpdates;
}

CoordinatedSceneState::ChangedPreRenderedTiles CoordinatedSceneState::flushCompositingState(const OptionSet<CompositionReason>& reasons, Vector<RenderingUpdate, 2>&& renderingUpdates, std::optional<uint64_t> renderingUpdateID)
{
    if (reasons.hasExactlyOneBitSet() && reasons.contains(CompositionReason::Animation))
        return ChangedPreRenderedTiles::No;

    for (const auto& renderingUpdate : renderingUpdates) {
        for (auto& layer : renderingUpdate.layersRemoved)
            m_committedLayers.remove(layer);

        for (auto& layer : renderingUpdate.layersAdded)
            m_committedLayers.add(layer);

        for (auto& layer : m_committedLayers)
            layer->flushCompositingStateProperties(reasons, renderingUpdate.id);
    }

    Vector<Ref<CoordinatedPlatformLayer>, 16> layersWithPendingTileUpdates;
    for (auto& layer : m_committedLayers) {
        layer->flushCompositingState(reasons, renderingUpdateID);
        if (layer->hasPendingBackingStoreTileUpdates())
            layersWithPendingTileUpdates.append(Ref { layer });
    }

    // Flushing a parent can recreate the target of a layer removed in this update.
    for (const auto& renderingUpdate : renderingUpdates) {
        for (auto& layer : renderingUpdate.layersRemoved)
            layer->invalidateTarget();
    }

    {
        Locker stateLock { m_stateLock };
        for (auto& layer : m_committedLayers)
            layer->flushScrollingPositionChanges(reasons);
    }

    for (auto& layer : layersWithPendingTileUpdates)
        layer->processPendingBackingStoreTileUpdates();

    m_rootLayer->holdScrollingToPaintedArea();

    if (layersWithPendingTileUpdates.isEmpty())
        return ChangedPreRenderedTiles::No;

    Locker locker { m_layersWithPreRenderedTilesLock };
    bool wasEmpty = m_layersWithPreRenderedTiles.isEmpty();
    for (auto& layer : layersWithPendingTileUpdates) {
        if (layer->hasPendingBackingStoreTileUpdates())
            m_layersWithPreRenderedTiles.add(layer);
    }
    return wasEmpty && !m_layersWithPreRenderedTiles.isEmpty() ? ChangedPreRenderedTiles::Yes : ChangedPreRenderedTiles::No;
}

void CoordinatedSceneState::invalidateCommittedLayers()
{
    ASSERT(!isMainRunLoop());
    {
        Locker locker { m_renderingUpdatesQueueLock };
        while (!m_renderingUpdatesQueue.isEmpty()) {
            auto renderingUpdate = m_renderingUpdatesQueue.takeFirst();
            for (auto& layer : renderingUpdate.layersAdded)
                m_committedLayers.add(layer);
        }
    }

    while (!m_committedLayers.isEmpty()) {
        auto layer = m_committedLayers.takeAny();
        layer->invalidateTarget();
    }
}

void CoordinatedSceneState::purgeBackingStores()
{
    assertIsMainThread();

    for (Ref layer : m_layers)
        layer->purgeBackingStores();
}

void CoordinatedSceneState::invalidate()
{
    assertIsMainThread();

    // Root layer doesn't have client nor backing stores to invalidate.
    auto layers = WTF::move(m_layers);
    for (Ref layer : layers)
        layer->invalidateClient();

    // Layers detached since the last flush can still be referenced by the scrolling tree
    // until its next commit, so they must not keep a pointer to the client either.
    auto layersToRemove = WTF::move(m_layersToRemove);
    for (Ref layer : layersToRemove)
        layer->invalidateClient();

    m_layersToAdd = { };
    m_layersWithPendingBackingStoreUpdate = { };

    {
        Locker pendingLayersLock { m_layersWithPendingScrollingPositionLock };
        m_layersWithPendingScrollingPosition = { };
    }

    {
        Locker locker { m_layersWithPreRenderedTilesLock };
        m_layersWithPreRenderedTiles = { };
    }
}

void CoordinatedSceneState::waitUntilPaintingFinished()
{
    assertIsMainThread();

    for (auto& layer : m_layers)
        layer->waitUntilPaintingFinished();
}

void CoordinatedSceneState::willPaintTile(uint64_t renderingUpdateID)
{
    ASSERT(renderingUpdateID > 0);

    Locker locker { m_pendingTilesLock };
    // Tiles are always counted for the current rendering update, so the counters are sorted by ID.
    ASSERT(m_pendingTiles.isEmpty() || m_pendingTiles.last().renderingUpdateID <= renderingUpdateID);
    if (!m_pendingTiles.isEmpty() && m_pendingTiles.last().renderingUpdateID == renderingUpdateID) {
        m_pendingTiles.last().count++;
        return;
    }

    m_pendingTiles.append({ renderingUpdateID, 1 });
}

bool CoordinatedSceneState::didPaintTile(uint64_t renderingUpdateID)
{
    ASSERT(renderingUpdateID > 0);

    Locker locker { m_pendingTilesLock };
    auto index = m_pendingTiles.findIf([&](const auto& counter) {
        return counter.renderingUpdateID == renderingUpdateID;
    });
    RELEASE_ASSERT(index != notFound);
    RELEASE_ASSERT(m_pendingTiles[index].count > 0);

    if (!--m_pendingTiles[index].count) {
        m_pendingTiles.removeAt(index);
        return true;
    }

    return false;
}

bool CoordinatedSceneState::hasPendingTiles(uint64_t renderingUpdateID) const
{
    Locker locker { m_pendingTilesLock };
    return !m_pendingTiles.isEmpty() && m_pendingTiles[0].renderingUpdateID <= renderingUpdateID;
}

CoordinatedSceneState::ChangedPreRenderedTiles CoordinatedSceneState::didPaintPreRenderedTile(CoordinatedPlatformLayer& layer)
{
    Locker locker { m_layersWithPreRenderedTilesLock };
    bool wasEmpty = m_layersWithPreRenderedTiles.isEmpty();
    m_layersWithPreRenderedTiles.add(layer);
    return wasEmpty ? ChangedPreRenderedTiles::Yes : ChangedPreRenderedTiles::No;
}

CoordinatedSceneState::ChangedPreRenderedTiles CoordinatedSceneState::processLayersWithPreRenderedTiles(const Function<bool()>& shouldStopProcessingTiles)
{
    // Copy the list of layers because it can change while processing them.
    HashSet<Ref<CoordinatedPlatformLayer>> layers;
    {
        Locker locker { m_layersWithPreRenderedTilesLock };
        layers = WTF::move(m_layersWithPreRenderedTiles);
    }

    Vector<Ref<CoordinatedPlatformLayer>, 16> layersWithDelayedTileUpdates;
    for (Ref layer : layers) {
        // If layersWithDelayedTileUpdates is not empty, it's because we stopped processing pre-rendered tiles,
        // so just add the pending layers to layersWithDelayedTileUpdates to be re-added to m_layersWithPreRenderedTiles.
        if (!layersWithDelayedTileUpdates.isEmpty()) {
            layersWithDelayedTileUpdates.append(WTF::move(layer));
            continue;
        }

        bool wasStopped = layer->processPendingBackingStoreTileUpdatesIncludingPreRendered(shouldStopProcessingTiles);
        if (wasStopped)
            layersWithDelayedTileUpdates.append(WTF::move(layer));
    }

    // We didn't stop. If new pre-rendered tiles are ready, they already
    // scheduled a new task in the compositor.
    if (layersWithDelayedTileUpdates.isEmpty())
        return ChangedPreRenderedTiles::No;

    // Add the layers for which we stopped the updates back to m_layersWithPreRenderedTiles.
    Locker locker { m_layersWithPreRenderedTilesLock };
    bool wasEmpty = m_layersWithPreRenderedTiles.isEmpty();
    for (auto& layer : layersWithDelayedTileUpdates)
        m_layersWithPreRenderedTiles.add(WTF::move(layer));

    // Only re-schedule from the compositor if there weren't new pre-rendered tiles ready,
    // otherwise they already scheduled a new task in the compositor.
    return wasEmpty ? ChangedPreRenderedTiles::Yes : ChangedPreRenderedTiles::No;
}

} // namespace WebKit

#endif // USE(COORDINATED_GRAPHICS)
