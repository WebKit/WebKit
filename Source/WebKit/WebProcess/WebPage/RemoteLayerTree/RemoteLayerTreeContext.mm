/*
 * Copyright (C) 2012-2025 Apple Inc. All rights reserved.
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

#import "config.h"
#import "RemoteLayerTreeContext.h"

#import "DrawingArea.h"
#import "GraphicsLayerCARemote.h"
#import "MediaPlayerPrivateRemote.h"
#import "PlatformCALayerRemote.h"
#import "RemoteLayerTreeDrawingArea.h"
#import "RemoteLayerTreeTransaction.h"
#import "RemoteMediaPlayerManager.h"
#import "RemoteRenderingBackendProxy.h"
#import "VideoPresentationManager.h"
#import "WebFrame.h"
#import "WebPage.h"
#import "WebProcess.h"
#import <WebCore/HTMLMediaElementIdentifier.h>
#import <WebCore/HTMLVideoElement.h>
#import <WebCore/LocalFrame.h>
#import <WebCore/LocalFrameView.h>
#import <WebCore/Page.h>
#import <WebCore/PixelFormat.h>
#import <wtf/Borrow.h>
#import <wtf/SetForScope.h>
#import <wtf/SystemTracing.h>
#import <wtf/TZoneMallocInlines.h>

namespace WebKit {
using namespace WebCore;

WTF_MAKE_TZONE_ALLOCATED_IMPL(RemoteLayerTreeContext);

RemoteLayerTreeContext::RemoteLayerTreeContext(WebPage& webPage)
    : m_webPage(webPage)
    , m_backingStoreCollection(makeUniqueRefWithoutRefCountedCheck<RemoteLayerBackingStoreCollection>(*this))
{
}

RemoteLayerTreeContext::~RemoteLayerTreeContext()
{
    // Make sure containers are empty before destruction to avoid hitting the assertion in CanMakeCheckedPtr.
    m_livePlatformLayers.clear();
    m_liveGraphicsLayers.clear();
    m_layersWithAnimations.clear();
}

void RemoteLayerTreeContext::adoptLayersFromContext(RemoteLayerTreeContext& oldContext)
{
    auto& platformLayers = oldContext.m_livePlatformLayers;
    while (!platformLayers.isEmpty())
        RefPtr { platformLayers.begin()->value.get() }->moveToContext(*this);

    auto& graphicsLayers = oldContext.m_liveGraphicsLayers;
    while (!graphicsLayers.isEmpty())
        Ref { (*graphicsLayers.begin()).get() }->moveToContext(*this);
}

float RemoteLayerTreeContext::deviceScaleFactor() const
{
    return webPage().deviceScaleFactor();
}

std::optional<DrawingAreaIdentifier> RemoteLayerTreeContext::drawingAreaIdentifier() const
{
    if (!m_webPage->drawingArea())
        return std::nullopt;
    return m_webPage->drawingArea()->identifier();
}

std::optional<WebCore::ColorSpace> RemoteLayerTreeContext::displayColorSpace() const
{
    if (RefPtr drawingArea = m_webPage->drawingArea())
        return drawingArea->displayColorSpace();

    return { };
}

UseLosslessCompression RemoteLayerTreeContext::useIOSurfaceLosslessCompression() const
{
    return webPage().isIOSurfaceLosslessCompressionEnabled() ? UseLosslessCompression::Yes : UseLosslessCompression::No;
}

#if PLATFORM(IOS_FAMILY)
bool RemoteLayerTreeContext::canShowWhileLocked() const
{
    return protect(m_webPage)->canShowWhileLocked();
}
#endif

static RemoteLayerTreeTransaction::LayerCreationProperties creationProperties(const RemoteLayerTreeContext& context, PlatformCALayerRemote& layer, PlatformCALayer::LayerType type, HTMLVideoElement* videoElement)
{
    RemoteLayerTreeTransaction::LayerCreationProperties creationProperties;
    layer.populateCreationProperties(creationProperties, context, type);

    if (videoElement) {
        ASSERT(!creationProperties.videoElementData);
        creationProperties.videoElementData = RemoteLayerTreeTransaction::LayerCreationProperties::VideoElementData {
            videoElement->identifier(),
            videoElement->videoLayerSize(),
            videoElement->naturalSize()
        };
    }

    return creationProperties;
}

void RemoteLayerTreeContext::layerDidEnterContext(PlatformCALayerRemote& layer, PlatformCALayer::LayerType type)
{
    PlatformLayerIdentifier layerID = layer.layerID();

    m_createdLayers.add(layerID, creationProperties(*this, layer, type, nullptr));
    m_livePlatformLayers.add(layerID, &layer);
}

#if ENABLE(MODEL_CONTEXT)
void RemoteLayerTreeContext::layerCreationPropertiesDidChange(PlatformCALayerRemote& layer)
{
    auto iterator = m_createdLayers.find(layer.layerID());
    ASSERT(iterator != m_createdLayers.end());
    if (iterator != m_createdLayers.end())
        layer.populateCreationProperties(iterator->value, *this, iterator->value.type);
}
#endif

#if HAVE(AVKIT)
void RemoteLayerTreeContext::layerDidEnterContext(PlatformCALayerRemote& layer, PlatformCALayer::LayerType type, WebCore::HTMLVideoElement& videoElement)
{
    PlatformLayerIdentifier layerID = layer.layerID();

#if ENABLE(MACH_PORT_LAYER_HOSTING)
    layer.setSendRightAnnotated(videoElement.layerHostingContext().sendRightAnnotated);
#endif

    auto properties = creationProperties(*this, layer, type, &videoElement);

    protect(protect(webPage())->videoPresentationManager())->setupRemoteLayerHosting(videoElement);
    m_videoLayers.add(layerID, videoElement.identifier());

    m_createdLayers.add(layerID, WTF::move(properties));
    m_livePlatformLayers.add(layerID, &layer);
}

RefPtr<HTMLVideoElement> RemoteLayerTreeContext::videoElementForLayer(PlatformLayerIdentifier layerID) const
{
    auto contextIdentifier = m_videoLayers.getOptional(layerID);
    if (!contextIdentifier)
        return nullptr;

    RefPtr videoElement = protect(protect(webPage())->videoPresentationManager())->videoElementForContext(*contextIdentifier);
    if (!videoElement)
        RELEASE_LOG_ERROR(RemoteLayerTree, "RemoteLayerTreeContext::videoElementForLayer: layer %" PRIu64 " is registered as a video layer but has no video element; remote layer hosting will not be set up", layerID.object().toUInt64());

    return videoElement;
}
#endif

WebPage& RemoteLayerTreeContext::webPage() const
{
    return m_webPage.get();
}

void RemoteLayerTreeContext::layerWillLeaveContext(PlatformCALayerRemote& layer)
{
    auto layerID = layer.layerID();

#if HAVE(AVKIT)
    auto videoLayerIter = m_videoLayers.find(layerID);
    if (videoLayerIter != m_videoLayers.end()) {
        protect(protect(webPage())->videoPresentationManager())->willRemoveLayerForID(videoLayerIter->value);
        m_videoLayers.remove(videoLayerIter);
    }
#endif

    m_createdLayers.remove(layerID);
    m_livePlatformLayers.remove(layerID);

    ASSERT(!m_destroyedLayers.contains(layerID));
    m_destroyedLayers.append(layerID);
    
    m_layersWithAnimations.remove(layerID);
}

void RemoteLayerTreeContext::graphicsLayerDidEnterContext(GraphicsLayerCARemote& layer)
{
    m_liveGraphicsLayers.add(layer);
}

void RemoteLayerTreeContext::graphicsLayerWillLeaveContext(GraphicsLayerCARemote& layer)
{
    m_liveGraphicsLayers.remove(layer);
}

Ref<GraphicsLayer> RemoteLayerTreeContext::createGraphicsLayer(WebCore::GraphicsLayer::Type layerType, GraphicsLayerClient& client)
{
    return adoptRef(*new GraphicsLayerCARemote(layerType, client, *this));
}

void RemoteLayerTreeContext::buildTransaction(RemoteLayerTreeTransaction& transaction, PlatformCALayer& rootLayer, WebCore::FrameIdentifier rootFrameID)
{
    TraceScope tracingScope(BuildTransactionStart, BuildTransactionEnd);

    PlatformCALayerRemote& rootLayerRemote = downcast<PlatformCALayerRemote>(rootLayer);
    transaction.setRootLayerID(rootLayerRemote.layerID());
    if (RefPtr rootFrame = WebProcess::singleton().webFrame(rootFrameID))
        transaction.setRemoteContextHostedIdentifier(rootFrame->layerHostingContextIdentifier());

    m_currentTransaction = &transaction;
    rootLayerRemote.recursiveBuildTransaction(*this, transaction);
    m_backingStoreCollection->prepareBackingStoresForDisplay(transaction);
    m_backingStoreCollection->paintReachableBackingStoreContents();

    m_currentTransaction = nullptr;

    transaction.setCreatedLayers(moveToVector(std::exchange(m_createdLayers, { }).values()));
    transaction.setDestroyedLayerIDs(WTF::move(m_destroyedLayers));
}

RemoteLayerTreeContext::FullStateEncodingScope::FullStateEncodingScope(RemoteLayerTreeContext& context)
{
    // Let's not send backing store, the UI process will copy content from the primary layer tree.
    constexpr OptionSet<LayerChange> propertiesNotSent { LayerChange::BackingStoreChanged };

    m_layers.reserveInitialCapacity(context.m_livePlatformLayers.size());
    for (auto& weakLayer : borrow(context.m_livePlatformLayers).values()) {
        RefPtr layer = weakLayer;
        if (!layer || context.m_createdLayers.contains(layer->layerID()))
            continue;

        // Let's send every modified property by marking them as changed for the lifetime of FullStateEncodingScope.
        layer->updateChildrenPropertyIfNeeded();
        auto originalChangedProperties = layer->properties().changedProperties;
        layer->properties().changedProperties = layer->properties().everChangedProperties - propertiesNotSent;
        m_layers.append({ layer.releaseNonNull(), originalChangedProperties });
    }
}

RemoteLayerTreeContext::FullStateEncodingScope::~FullStateEncodingScope()
{
    for (auto& [layer, originalChangedProperties] : borrow(m_layers))
        layer->properties().changedProperties = originalChangedProperties;
}

UniqueRef<RemoteLayerTreeTransaction> RemoteLayerTreeContext::FullStateEncodingScope::buildLayersTransaction(RemoteLayerTreeContext& context) const
{
    auto transaction = makeUniqueRef<RemoteLayerTreeTransaction>();
    transaction->setCreatedLayers(WTF::map(m_layers, [&](auto& layerAndOriginalChanges) {
        auto& layer = layerAndOriginalChanges.first;
        RefPtr videoElement = context.videoElementForLayer(layer->layerID());
        return creationProperties(context, protect(layer), layer->layerType(), videoElement);
    }));

    for (auto& [layer, originalChanges] : borrow(m_layers)) {
        if (layer->sendsPropertiesToUIProcess())
            transaction->layerPropertiesChanged(layer);
    }

    return transaction;
}

void RemoteLayerTreeContext::layerPropertyChangedWhileBuildingTransaction(PlatformCALayerRemote& layer)
{
    if (CheckedPtr currentTransaction = m_currentTransaction.get())
        currentTransaction->layerPropertiesChanged(layer);
}

void RemoteLayerTreeContext::willStartAnimationOnLayer(PlatformCALayerRemote& layer)
{
    m_layersWithAnimations.add(layer.layerID(), &layer);
}

void RemoteLayerTreeContext::animationDidStart(WebCore::PlatformLayerIdentifier layerID, const String& key, MonotonicTime startTime)
{
    if (RefPtr layer = m_layersWithAnimations.get(layerID))
        layer->animationStarted(key, startTime);
}

void RemoteLayerTreeContext::animationDidEnd(WebCore::PlatformLayerIdentifier layerID, const String& key)
{
    if (RefPtr layer = m_layersWithAnimations.get(layerID))
        layer->animationEnded(key);
}

Ref<RemoteRenderingBackendProxy> RemoteLayerTreeContext::ensureRemoteRenderingBackendProxy()
{
    return protect(webPage())->ensureRemoteRenderingBackendProxy();
}

void RemoteLayerTreeContext::gpuProcessConnectionWasDestroyed()
{
    m_backingStoreCollection->gpuProcessConnectionWasDestroyed();
}

} // namespace WebKit
