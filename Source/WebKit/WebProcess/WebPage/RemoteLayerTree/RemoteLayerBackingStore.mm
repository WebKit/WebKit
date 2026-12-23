/*
 * Copyright (C) 2013-2021 Apple Inc. All rights reserved.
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

#import "config.h"
#import "RemoteLayerBackingStore.h"

#import "ArgumentCoders.h"
#import "DynamicContentScalingImageBufferBackend.h"
#import "ImageBufferBackendHandleSharing.h"
#import "Logging.h"
#import "PlatformCALayerRemote.h"
#import "PrepareBackingStoreBuffersData.h"
#import "RemoteImageBufferSetProxy.h"
#import "RemoteLayerBackingStoreCollection.h"
#import "RemoteLayerTreeContext.h"
#import "RemoteRenderingBackendProxy.h"
#import "WebProcess.h"
#import <QuartzCore/QuartzCore.h>
#import <WebCore/BifurcatedGraphicsContext.h>
#import <WebCore/DynamicContentScalingTypes.h>
#import <WebCore/GraphicsContextCG.h>
#import <WebCore/IOSurface.h>
#import <WebCore/ImageBuffer.h>
#import <WebCore/PlatformCALayerClient.h>
#import <WebCore/PlatformCALayerDelegatedContents.h>
#import <WebCore/ShareableBitmap.h>
#import <WebCore/WebCoreCALayerExtras.h>
#import <WebCore/WebLayer.h>
#import <pal/spi/cocoa/QuartzCoreSPI.h>
#import <wtf/Borrow.h>
#import <wtf/Noncopyable.h>
#import <wtf/TZoneMalloc.h>
#import <wtf/cocoa/TypeCastsCocoa.h>
#import <wtf/text/TextStream.h>

namespace WebKit {

using namespace WebCore;

namespace {

class DelegatedContentsFenceFlusher final : public ThreadSafeImageBufferSetFlusher {
    WTF_MAKE_TZONE_ALLOCATED(DelegatedContentsFenceFlusher);
    WTF_MAKE_NONCOPYABLE(DelegatedContentsFenceFlusher);
public:
    static std::unique_ptr<DelegatedContentsFenceFlusher> create(Ref<PlatformCALayerDelegatedContentsFence> fence)
    {
        return std::unique_ptr<DelegatedContentsFenceFlusher> { new DelegatedContentsFenceFlusher(WTF::move(fence)) };
    }

    bool flushAndCollectHandles(HashMap<ImageBufferSetIdentifier, std::unique_ptr<BufferSetBackendHandle>>&) final
    {
        return m_fence->waitFor(delegatedContentsFinishedTimeout);
    }

private:
    DelegatedContentsFenceFlusher(Ref<PlatformCALayerDelegatedContentsFence> fence)
        : m_fence(WTF::move(fence))
    {
    }

    const Ref<PlatformCALayerDelegatedContentsFence> m_fence;
};

WTF_MAKE_TZONE_ALLOCATED_IMPL(DelegatedContentsFenceFlusher);

}

WTF_MAKE_TZONE_ALLOCATED_IMPL(RemoteLayerBackingStore);

RemoteLayerBackingStore::RemoteLayerBackingStore(PlatformCALayerRemote& layer)
    : m_layer(layer)
    , m_lastDisplayTime(-MonotonicTime::infinity())
{
    RefPtr collection = backingStoreCollection();
    if (!collection) {
        ASSERT_NOT_REACHED();
        return;
    }

    m_backingStoreCollection = *collection;
    collection->backingStoreWasCreated(*this);
    lazyInitialize(m_bufferSet, protect(collection->layerTreeContext())->ensureRemoteRenderingBackendProxy()->createImageBufferSet(*CheckedPtr { this }));
}

RemoteLayerBackingStore::~RemoteLayerBackingStore()
{
    if (m_bufferSet)
        m_bufferSet->close();

    if (RefPtr collection = m_backingStoreCollection)
        collection->backingStoreWillBeDestroyed(*this);
}

RemoteLayerBackingStoreCollection* RemoteLayerBackingStore::backingStoreCollection() const
{
    if (auto* context = m_layer->context())
        return &context->backingStoreCollection();

    return nullptr;
}

void RemoteLayerBackingStore::clearBackingStore()
{
    m_cleared = true;
}

void RemoteLayerBackingStore::ensureBackingStore(const Parameters& parameters)
{
    if (m_parameters == parameters)
        return;

    m_parameters = parameters;
    clearBackingStore();

    auto useLosslessCompression = UseLosslessCompression::No;
    if (RefPtr context = m_layer->context())
        useLosslessCompression = context->useIOSurfaceLosslessCompression();

    if (m_bufferSet) {
        RemoteImageBufferSetConfiguration configuration {
            .logicalSize = size(),
            .resolutionScale = scale(),
            .colorSpace = colorSpace(),
            .contentsFormat = contentsFormat(),
            .bufferFormat = { pixelFormat(), useLosslessCompression },
            .renderingMode = type() == RemoteLayerBackingStoreType::IOSurface ? RenderingMode::Accelerated : RenderingMode::Unaccelerated,
            .renderingPurpose = WebCore::RenderingPurpose::LayerBacking,
#if ENABLE(RE_DYNAMIC_CONTENT_SCALING)
            .includeDisplayList = m_parameters.includeDisplayList,
#endif
        };
        m_bufferSet->setConfiguration(WTF::move(configuration));
    }
}

bool RemoteLayerBackingStore::hasFrontBuffer() const
{
    if (m_contentsBufferHandle)
        return true;
    return !m_cleared && !(m_bufferSet && m_bufferSet->remoteFrontBufferIsMissing());
}

bool RemoteLayerBackingStore::frontBufferMayBeVolatile() const
{
    if (!m_bufferSet)
        return false;
    return m_bufferSet->requestedVolatility().contains(BufferInSetType::Front);
}

void RemoteLayerBackingStore::prepareToDisplay()
{
    if (performDelegatedLayerDisplay())
        return;

    RefPtr bufferSet = this->bufferSet();
    if (!bufferSet)
        return;

    if (!hasFrontBuffer() || !supportsPartialRepaint())
        setNeedsDisplay();

    dirtyRepaintCounterIfNecessary();

    bufferSet->prepareToDisplay(dirtyRegion(), supportsPartialRepaint(), hasEmptyDirtyRegion(), drawingRequiresClearedPixels());
    m_contentsBufferHandle = std::nullopt;
}

std::unique_ptr<ThreadSafeImageBufferSetFlusher> RemoteLayerBackingStore::createFlusher(ThreadSafeImageBufferSetFlusher::FlushType flushType)
{
    if (!m_bufferSet)
        return { };
    return m_bufferSet->flushFrontBufferAsync(flushType);
}

void RemoteLayerBackingStore::submitDrawingCommands()
{
    if (!m_bufferSet)
        return;
    return m_bufferSet->submitDrawingCommands();
}

void RemoteLayerBackingStore::createContextAndPaintContents()
{
    RefPtr bufferSet = m_bufferSet;
    if (!bufferSet)
        return;

    if (!bufferSet->hasContext()) {
        // The platform layer delegates display or bufferSet does not have a working connection to GPUP anymore.
        return;
    }

    drawInContext(bufferSet->context());
    m_cleared = false;
}

std::optional<ImageBufferSetIdentifier> RemoteLayerBackingStore::bufferSetIdentifier() const
{
    if (!m_bufferSet)
        return std::nullopt;
    return m_bufferSet->identifier();
}

#if ENABLE(RE_DYNAMIC_CONTENT_SCALING)
std::optional<DynamicContentScalingDisplayList> RemoteLayerBackingStore::displayListHandle() const
{
    if (!m_layer->owner())
        return { };

    if (auto list = m_layer->owner()->platformCALayerDynamicContentScalingDisplayList(m_layer.ptr()))
        return list;
    return m_bufferSet ? m_bufferSet->dynamicContentScalingDisplayList() : std::nullopt;
}
#endif

void RemoteLayerBackingStore::dump(WTF::TextStream& ts) const
{
    ts.dumpProperty("buffer set"_s, m_bufferSet);
    ts.dumpProperty("is opaque"_s, isOpaque());
#if HAVE(SUPPORT_HDR_DISPLAY)
    ts.dumpProperty("requested-headroom", m_maxRequestedEDRHeadroom);
    ts.dumpProperty("painted-headroom", m_maxPaintedEDRHeadroom);
#endif
}

void RemoteLayerBackingStore::encode(IPC::Encoder& encoder) const
{
    // Only delegated contents encode their handle here. Buffer sets encode their handles
    // out of line (and on a different thread) using the flushAndCollectHandles method
    // on their async flusher.
    std::optional<ImageBufferBackendHandle> handle;
    if (m_contentsBufferHandle) {
        ASSERT(m_parameters.type == RemoteLayerBackingStoreType::IOSurface);
        handle = ImageBufferBackendHandle { *m_contentsBufferHandle };
    }

    encoder << WTF::move(handle);

    encoder << bufferSetIdentifier();

    encoder << m_contentsFrameIdentifier;
    encoder << m_previouslyPaintedRect;

#if ENABLE(RE_DYNAMIC_CONTENT_SCALING)
    encoder << displayListHandle();
#endif

    encoder << m_parameters.isOpaque;
    encoder << m_parameters.type;
#if HAVE(SUPPORT_HDR_DISPLAY)
    encoder << m_maxRequestedEDRHeadroom;
#endif
}

bool RemoteLayerBackingStore::layerWillBeDisplayed()
{
    RefPtr collection = backingStoreCollection();
    if (!collection) {
        ASSERT_NOT_REACHED();
        return false;
    }

    return collection->backingStoreWillBeDisplayed(*this);
}

bool RemoteLayerBackingStore::layerWillBeDisplayedWithRenderingSuppression()
{
    RefPtr collection = backingStoreCollection();
    if (!collection) {
        ASSERT_NOT_REACHED();
        return false;
    }

    return collection->backingStoreWillBeDisplayedWithRenderingSuppression(*this);
}

void RemoteLayerBackingStore::setNeedsDisplay(const IntRect rect)
{
    m_dirtyRegion.unite(intersection(layerBounds(), rect));
}

void RemoteLayerBackingStore::setNeedsDisplay()
{
    m_dirtyRegion.unite(layerBounds());
#if HAVE(SUPPORT_HDR_DISPLAY)
    m_maxPaintedEDRHeadroom = 1;
    m_maxRequestedEDRHeadroom = 1;
#endif
}

#if HAVE(SUPPORT_HDR_DISPLAY)
bool RemoteLayerBackingStore::setNeedsDisplayIfEDRHeadroomExceeds(float headroom)
{
    if (m_maxPaintedEDRHeadroom > headroom) {
        setNeedsDisplay();
        return true;
    }

    bool wasTonemapped = m_maxRequestedEDRHeadroom > m_maxPaintedEDRHeadroom;
    if (m_maxPaintedEDRHeadroom < headroom && wasTonemapped) {
        setNeedsDisplay();
        return true;
    }
    return false;
}
#endif

WebCore::IntRect RemoteLayerBackingStore::layerBounds() const
{
    return IntRect { { }, expandedIntSize(m_parameters.size) };
}

PixelFormat RemoteLayerBackingStore::pixelFormat() const
{
    switch (contentsFormat()) {
    case ContentsFormat::RGBA8:
        return m_parameters.isOpaque ? PixelFormat::BGRX8 : PixelFormat::BGRA8;

#if ENABLE(PIXEL_FORMAT_RGB10)
    case ContentsFormat::RGBA10:
        return m_parameters.isOpaque ? PixelFormat::RGB10 : PixelFormat::RGB10A8;
#endif
#if ENABLE(PIXEL_FORMAT_RGBA16F)
    case ContentsFormat::RGBA16F:
        return PixelFormat::RGBA16F;
#endif
    }
}

unsigned RemoteLayerBackingStore::bytesPerPixel() const
{
    return contentsFormatBytesPerPixel(contentsFormat(), m_parameters.isOpaque);
}

bool RemoteLayerBackingStore::supportsPartialRepaint() const
{
#if ENABLE(RE_DYNAMIC_CONTENT_SCALING)
    // FIXME: Find a way to support partial repaint for backing store that
    // includes a display list without allowing unbounded memory growth.
    if (m_parameters.includeDisplayList == WebCore::IncludeDynamicContentScalingDisplayList::Yes)
        return false;
#endif

    const unsigned maxSmallLayerBackingArea = 64u * 64u;
    auto checkedArea = ImageBuffer::calculateBackendSize(m_parameters.size, m_parameters.scale).area<RecordOverflow>();
    if (!checkedArea.hasOverflowed() && checkedArea <= maxSmallLayerBackingArea)
        return false;
    return true;
}

bool RemoteLayerBackingStore::drawingRequiresClearedPixels() const
{
    return !m_parameters.isOpaque && !m_layer->owner()->platformCALayerShouldPaintUsingCompositeCopy();
}

PlatformCALayerRemote& RemoteLayerBackingStore::layer() const
{
    return m_layer;
}

void RemoteLayerBackingStore::setDelegatedContents(const PlatformCALayerRemoteDelegatedContents& contents)
{
    m_contentsBufferHandle = ImageBufferBackendHandle { contents.surface };
    if (contents.finishedFence)
        m_frontBufferFlushers.append(DelegatedContentsFenceFlusher::create(Ref { *contents.finishedFence }));
    m_contentsFrameIdentifier = contents.frameIdentifier;
    m_dirtyRegion = { };
    m_paintingRects.clear();
#if HAVE(SUPPORT_HDR_DISPLAY)
    m_maxRequestedEDRHeadroom = 1;
    m_maxPaintedEDRHeadroom = 1;
#endif
}

bool RemoteLayerBackingStore::needsDisplay() const
{
    RefPtr collection = backingStoreCollection();
    if (!collection) {
        ASSERT_NOT_REACHED();
        return false;
    }

    Ref layer = m_layer.get();
    if (layer->owner()->platformCALayerDelegatesDisplay(layer.ptr())) {
        LOG_WITH_STREAM(RemoteLayerBuffers, stream << "RemoteLayerBackingStore " << layer->layerID() << " needsDisplay() - delegates display");
        return true;
    }

    auto needsDisplayReason = [&]() {
        if (size().isEmpty())
            return BackingStoreNeedsDisplayReason::None;

        if (!hasFrontBuffer())
            return BackingStoreNeedsDisplayReason::NoFrontBuffer;

        if (frontBufferMayBeVolatile())
            return BackingStoreNeedsDisplayReason::FrontBufferIsVolatile;

        return hasEmptyDirtyRegion() ? BackingStoreNeedsDisplayReason::None : BackingStoreNeedsDisplayReason::HasDirtyRegion;
    }();

    LOG_WITH_STREAM(RemoteLayerBuffers, stream << "RemoteLayerBackingStore " << layer->layerID() << " size " << size() << " needsDisplay() - needs display reason: " << needsDisplayReason);
    return needsDisplayReason != BackingStoreNeedsDisplayReason::None;
}

bool RemoteLayerBackingStore::performDelegatedLayerDisplay()
{
    Ref layer = m_layer.get();
    auto& layerOwner = *layer->owner();
    if (layerOwner.platformCALayerDelegatesDisplay(layer.ptr())) {
        // This can call back to setContents(), setting m_contentsBufferHandle.
        layerOwner.platformCALayerLayerDisplay(layer.ptr());
        layerOwner.platformCALayerLayerDidDisplay(layer.ptr());
        return true;
    }
    
    return false;
}

void RemoteLayerBackingStore::dirtyRepaintCounterIfNecessary()
{
    Ref layer = m_layer.get();
    if (layer->owner() && layer->owner()->platformCALayerShowRepaintCounter(layer.ptr())) {
        IntRect indicatorRect(0, 0, 52, 28);
        m_dirtyRegion.unite(indicatorRect);
    }
}

void RemoteLayerBackingStore::paintContents()
{
    Ref layer = m_layer.get();
    LOG_WITH_STREAM(RemoteLayerBuffers, stream << "RemoteLayerBackingStore " << layer->layerID() << " paintContents() - has dirty region " << !hasEmptyDirtyRegion());

    if (!layer->owner() || layer->owner()->platformCALayerDelegatesDisplay(layer.ptr()))
        return;

    if (hasEmptyDirtyRegion()) {
        if (auto flusher = createFlusher(ThreadSafeImageBufferSetFlusher::FlushType::BackendHandlesOnly))
            m_frontBufferFlushers.append(WTF::move(flusher));
        return;
    }

    m_lastDisplayTime = MonotonicTime::now();
    m_paintingRects = computePaintingRects(m_dirtyRegion, m_parameters.scale);

    createContextAndPaintContents();
}

void RemoteLayerBackingStore::drawInContext(GraphicsContext& context)
{
    GraphicsContextStateSaver stateSaver(context);
    IntRect dirtyBounds = m_dirtyRegion.bounds();

#ifndef NDEBUG
    if (m_parameters.isOpaque)
        context.fillRect(this->layerBounds(), SRGBA<uint8_t> { 255, 47, 146 });
#endif

    OptionSet<WebCore::GraphicsLayerPaintBehavior> paintBehavior;
#if HAVE(SUPPORT_HDR_DISPLAY)
    paintBehavior.add(GraphicsLayerPaintBehavior::TonemapHDRToDisplayHeadroom);
    context.clearMaxEDRHeadrooms();
#endif
    
    // FIXME: This should be moved to PlatformCALayerRemote for better layering.
    Ref layer = m_layer.get();
    switch (layer->layerType()) {
    case PlatformCALayer::LayerType::LayerTypeSimpleLayer:
#if HAVE(CORE_ANIMATION_SEPARATED_LAYERS)
    case PlatformCALayer::LayerType::LayerTypeSeparatedImageLayer:
#endif
    case PlatformCALayer::LayerType::LayerTypeTiledBackingTileLayer:
        layer->owner()->platformCALayerPaintContents(layer.ptr(), context, dirtyBounds, paintBehavior);
        break;
    case PlatformCALayer::LayerType::LayerTypeWebLayer:
    case PlatformCALayer::LayerType::LayerTypeBackdropLayer:
#if HAVE(CORE_MATERIAL)
    case PlatformCALayer::LayerType::LayerTypeMaterialLayer:
#endif
        PlatformCALayer::drawLayerContents(context, layer.ptr(), m_paintingRects, paintBehavior);
        break;
    case PlatformCALayer::LayerType::LayerTypeLayer:
    case PlatformCALayer::LayerType::LayerTypeTransformLayer:
    case PlatformCALayer::LayerType::LayerTypeTiledBackingLayer:
    case PlatformCALayer::LayerType::LayerTypePageTiledBackingLayer:
    case PlatformCALayer::LayerType::LayerTypeRootLayer:
    case PlatformCALayer::LayerType::LayerTypeAVPlayerLayer:
    case PlatformCALayer::LayerType::LayerTypeContentsProvidedLayer:
    case PlatformCALayer::LayerType::LayerTypeShapeLayer:
    case PlatformCALayer::LayerType::LayerTypeScrollContainerLayer:
    case PlatformCALayer::LayerType::LayerTypePortalLayer:
#if ENABLE(MODEL_ELEMENT)
    case PlatformCALayer::LayerType::LayerTypeModelLayer:
#endif
    case PlatformCALayer::LayerType::LayerTypeCustom:
    case PlatformCALayer::LayerType::LayerTypeHost:
#if HAVE(MATERIAL_HOSTING)
    case PlatformCALayer::LayerType::LayerTypeMaterialHostingLayer:
#endif
        ASSERT_NOT_REACHED();
        break;
    };

    stateSaver.restore();

    m_dirtyRegion = { };
    m_paintingRects.clear();
#if HAVE(SUPPORT_HDR_DISPLAY)
    m_maxPaintedEDRHeadroom = std::max(m_maxPaintedEDRHeadroom, context.maxPaintedEDRHeadroom());
    m_maxRequestedEDRHeadroom = std::max(m_maxRequestedEDRHeadroom, context.maxRequestedEDRHeadroom());
#endif

    layer->owner()->platformCALayerLayerDidDisplay(layer.ptr());

    m_previouslyPaintedRect = dirtyBounds;
#if HAVE(CGIOSURFACECONTEXT_FLUSH_QUEUE)
    if (type() == RemoteLayerBackingStoreType::IOSurface) {
        m_needsFlush = true;
        submitDrawingCommands();
        return;
    }
#endif
    if (auto flusher = createFlusher())
        m_frontBufferFlushers.append(WTF::move(flusher));

}

void RemoteLayerBackingStore::flush()
{
    if (m_needsFlush) {
        if (auto flusher = createFlusher())
            m_frontBufferFlushers.append(WTF::move(flusher));
        m_needsFlush = false;
    }
}

void RemoteLayerBackingStore::enumerateRectsBeingDrawn(GraphicsContext& context, void (^block)(FloatRect))
{
    CGAffineTransform inverseTransform = CGAffineTransformInvert(context.getCTM());

    // We don't want to un-apply the flipping or contentsScale,
    // because they're not applied to repaint rects.
    inverseTransform = CGAffineTransformScale(inverseTransform, m_parameters.scale, -m_parameters.scale);
    inverseTransform = CGAffineTransformTranslate(inverseTransform, 0, -m_parameters.size.height());

    for (const auto& rect : borrow(m_paintingRects)) {
        CGRect rectToDraw = CGRectApplyAffineTransform(rect, inverseTransform);
        block(rectToDraw);
    }
}

Vector<std::unique_ptr<ThreadSafeImageBufferSetFlusher>> RemoteLayerBackingStore::takePendingFlushers()
{
    return std::exchange(m_frontBufferFlushers, { });
}

void RemoteLayerBackingStore::purgeFrontBufferForTesting()
{
    if (RefPtr collection = backingStoreCollection())
        collection->purgeFrontBufferForTesting(*this);
}

void RemoteLayerBackingStore::purgeBackBufferForTesting()
{
    if (RefPtr collection = backingStoreCollection())
        collection->purgeBackBufferForTesting(*this);
}

void RemoteLayerBackingStore::markFrontBufferVolatileForTesting()
{
    if (RefPtr collection = backingStoreCollection())
        collection->markFrontBufferVolatileForTesting(*this);
}

TextStream& operator<<(TextStream& ts, const RemoteLayerBackingStore& backingStore)
{
    backingStore.dump(ts);
    return ts;
}

TextStream& operator<<(TextStream& ts, BackingStoreNeedsDisplayReason reason)
{
    switch (reason) {
    case BackingStoreNeedsDisplayReason::None: ts << "none"_s; break;
    case BackingStoreNeedsDisplayReason::NoFrontBuffer: ts << "no front buffer"_s; break;
    case BackingStoreNeedsDisplayReason::FrontBufferIsVolatile: ts << "volatile front buffer"_s; break;
    case BackingStoreNeedsDisplayReason::FrontBufferHasNoSharingHandle: ts << "no front buffer sharing handle"_s; break;
    case BackingStoreNeedsDisplayReason::HasDirtyRegion: ts << "has dirty region"_s; break;
    }

    return ts;
}

} // namespace WebKit
