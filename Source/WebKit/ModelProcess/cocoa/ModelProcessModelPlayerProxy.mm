/*
 * Copyright (C) 2024 Apple Inc. All rights reserved.
 * Copyright (C) 2025 Samuel Weinig <sam@webkit.org>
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
#import "ModelProcessModelPlayerProxy.h"

#if ENABLE(MODEL_PROCESS)

#import "CALayerTreeAsText.h"
#import "LayerHostingContext.h"
#import "Logging.h"
#import "ModelConnectionToWebProcess.h"
#import "ModelProcessModelPlayerManagerProxy.h"
#import "ModelProcessModelPlayerMessages.h"
#import "WKModelProcessModelLayer.h"
#import "WKRKEntity.h"
#if ENABLE(GPU_PROCESS) && ENABLE(SPATIAL_PORTAL)
#import "GPUConnectionToModelProcessMessages.h"
#endif
#if HAVE(CORE_RE)
#import "WKStageMode.h"
#import "WKUSDStageConverter.h"
#import <RealitySystemSupport/RealitySystemSupport.h>
#import <SurfBoardServices/SurfBoardServices.h>
#endif
#import <WebCore/CSSUnits.h>
#import <WebCore/Color.h>
#import <WebCore/IOSurface.h>
#import <WebCore/LayerHostingContextIdentifier.h>
#import <WebCore/Model.h>
#import <WebCore/ModelPlayerGraphicsLayerConfiguration.h>
#import <WebCore/ResourceError.h>
#import <WebCore/WebActionDisablingCALayerDelegate.h>
#if HAVE(CORE_RE)
#import <WebKitAdditions/REModel.h>
#import <WebKitAdditions/REModelLoader.h>
#import <WebKitAdditions/REPtr.h>
#import <WebKitAdditions/SeparatedLayerAdditions.h>
#import <WebKitAdditions/WKREEngine.h>
#endif
#import <pal/spi/cocoa/QuartzCoreSPI.h>
#import <wtf/BlockPtr.h>
#import <wtf/Deque.h>
#import <wtf/HashSet.h>
#import <wtf/MathExtras.h>
#import <wtf/NeverDestroyed.h>
#import <wtf/RetainPtr.h>
#import <wtf/TZoneMallocInlines.h>
#import <wtf/ThreadSafeWeakPtr.h>
#import <wtf/WeakPtr.h>
#import <wtf/WorkQueue.h>
#import <wtf/cocoa/TypeCastsCocoa.h>
#import <wtf/darwin/DispatchExtras.h>
#import <wtf/text/TextStream.h>

#import "WebKitSwiftSoftLink.h"

#if HAVE(CORE_RE)
@interface WKModelProcessModelPlayerProxyObjCAdapter : NSObject<WKRKEntityDelegate, WKStageModeInteractionAware>
#else
@interface WKModelProcessModelPlayerProxyObjCAdapter : NSObject<WKRKEntityDelegate>
#endif
- (instancetype)initWithModelProcessModelPlayerProxy:(std::reference_wrapper<WebKit::ModelProcessModelPlayerProxy>)modelProcessModelPlayerProxy;
@end

@implementation WKModelProcessModelPlayerProxyObjCAdapter {
    ThreadSafeWeakPtr<WebKit::ModelProcessModelPlayerProxy> _modelProcessModelPlayerProxy;
}

- (instancetype)initWithModelProcessModelPlayerProxy:(std::reference_wrapper<WebKit::ModelProcessModelPlayerProxy>)modelProcessModelPlayerProxy
{
    if (!(self = [super init]))
        return nil;

    _modelProcessModelPlayerProxy = modelProcessModelPlayerProxy.get();
    return self;
}

- (void)entityAnimationPlaybackStateDidUpdate:(WKRKEntity *)entity
{
    if (RefPtr modelProcessModelPlayerProxy = _modelProcessModelPlayerProxy)
        modelProcessModelPlayerProxy->animationPlaybackStateDidUpdate(entity);
}

#if HAVE(CORE_RE)
- (void)stageModeInteractionDidUpdateModel
{
    if (RefPtr modelProcessModelPlayerProxy = _modelProcessModelPlayerProxy)
        modelProcessModelPlayerProxy->stageModeInteractionDidUpdateModel();
}
#endif

@end

namespace WebKit {

static const Seconds unloadModelDelay { 4_s };
static constexpr auto usdzMIMEType = "model/vnd.usdz+zip"_s;

#if HAVE(CORE_RE)
class RKModelUSD final : public WebCore::REModel {
public:
    static Ref<RKModelUSD> create(Ref<Model> model, RetainPtr<WKRKEntity> entity)
    {
        return adoptRef(*new RKModelUSD(WTF::move(model), WTF::move(entity)));
    }

    virtual ~RKModelUSD() = default;

private:
    RKModelUSD(Ref<Model> model, RetainPtr<WKRKEntity> entity)
        : m_model { WTF::move(model) }
        , m_entity { WTF::move(entity) }
    {
    }

    // REModel overrides.
    const Model& modelSource() const final
    {
        return m_model;
    }

    REEntityRef rootEntity() const final
    {
        return nullptr;
    }

    RetainPtr<WKRKEntity> rootRKEntity() const final
    {
        return m_entity;
    }

    const Ref<Model> m_model;
    const RetainPtr<WKRKEntity> m_entity;
};

class RKModelLoaderUSD final : public WebCore::REModelLoader, public CanMakeWeakPtr<RKModelLoaderUSD> {
public:
    static Ref<RKModelLoaderUSD> create(Model& model, const std::optional<String>& attributionTaskID, std::optional<int> entityMemoryLimit, REModelLoaderClient& client)
    {
        return adoptRef(*new RKModelLoaderUSD(model, attributionTaskID, entityMemoryLimit, client));
    }

    virtual ~RKModelLoaderUSD() = default;

    void load(CompletionHandler<void()>&&);

    bool isCanceled() const { return m_canceled; }

private:
    RKModelLoaderUSD(Model& model, const std::optional<String>& attributionTaskID, std::optional<int> entityMemoryLimit, REModelLoaderClient& client)
        : m_canceled { false }
        , m_model { model }
        , m_attributionTaskID { attributionTaskID }
        , m_entityMemoryLimit(entityMemoryLimit)
        , m_client { client }
    {
    }

    // REModelLoader overrides.
    void cancel() final
    {
        m_canceled = true;
    }

    void didFinish(RetainPtr<WKRKEntity> entity)
    {
        if (m_canceled)
            return;

        if (auto strongClient = m_client.get())
            strongClient->didFinishLoading(*this, RKModelUSD::create(WTF::move(m_model), entity));
    }

    void didFail(ResourceError error)
    {
        if (m_canceled)
            return;

        if (auto strongClient = m_client.get())
            strongClient->didFailLoading(*this, WTF::move(error));
    }

    bool m_canceled { false };

    Ref<Model> m_model;
    std::optional<String> m_attributionTaskID;
    std::optional<int> m_entityMemoryLimit;
    WeakPtr<REModelLoaderClient> m_client;
};

static ResourceError toResourceError(const String& payload, Model& model)
{
    return ResourceError { [NSError errorWithDomain:@"RKModelLoaderUSD" code:-1 userInfo:@{
        NSLocalizedDescriptionKey: payload.createNSString().get(),
        NSURLErrorFailingURLErrorKey: model.url().createNSURL().get()
    }] };
}

void RKModelLoaderUSD::load(CompletionHandler<void()>&& completionHandler)
{
    RetainPtr<NSString> attributionID;
    if (m_attributionTaskID.has_value())
        attributionID = m_attributionTaskID.value().createNSString();
    [getWKRKEntityClassSingleton() loadFromData:m_model->data()->createNSData().get() withAttributionTaskID:attributionID.get() entityMemoryLimit:(m_entityMemoryLimit ? *m_entityMemoryLimit : 0) completionHandler:makeBlockPtr([weakThis = WeakPtr { *this }, completionHandler = WTF::move(completionHandler)] (WKRKEntity *entity) mutable {
        completionHandler();

        RefPtr protectedThis = weakThis.get();
        if (!protectedThis)
            return;

        if (!entity) {
            protectedThis->didFail(toResourceError("Failed to load the entity"_s, protectedThis->m_model));
            return;
        }

        protectedThis->didFinish(entity);
    }).get()];
}

class RKUSDModelLoadScheduler {
public:
    static RKUSDModelLoadScheduler& singleton();
    RKUSDModelLoadScheduler() = default;

    Ref<REModelLoader> scheduleModelLoad(Model&, const std::optional<String>& attributionTaskID, std::optional<int> entityMemoryLimit, REModelLoaderClient&);
    void scheduleModelConversion(Ref<WebCore::SharedBuffer>&&, const String& mimeType, RetainPtr<CGColorRef>&& surfaceColor, ThreadSafeWeakPtr<ModelProcessModelPlayerProxy>&&, Function<void(ModelProcessModelPlayerProxy&, RetainPtr<NSData>&&)>&&);

private:
    void loadNextModel();

    static constexpr size_t maxLimitOnParallelLoads = 3;

    Deque<Ref<RKModelLoaderUSD>> m_pendingLoads;
    size_t m_inProgressLoadsCount { 0 };

    const Ref<WorkQueue> m_conversionQueue { WorkQueue::create("com.apple.WebKit.ModelProcess.USDConversion"_s, WorkQueue::QOS::UserInitiated) };
};

RKUSDModelLoadScheduler& RKUSDModelLoadScheduler::singleton()
{
    static auto scheduler = NeverDestroyed<RKUSDModelLoadScheduler>();
    return scheduler;
}

Ref<REModelLoader> RKUSDModelLoadScheduler::scheduleModelLoad(Model& model, const std::optional<String>& attributionTaskID, std::optional<int> entityMemoryLimit, REModelLoaderClient& client)
{
    auto loader = RKModelLoaderUSD::create(model, attributionTaskID, entityMemoryLimit, client);

    dispatch_async(mainDispatchQueueSingleton(), [this, loader] () mutable {
        m_pendingLoads.append(loader);
        loadNextModel();
    });

    return loader;
}

void RKUSDModelLoadScheduler::scheduleModelConversion(Ref<WebCore::SharedBuffer>&& modelData, const String& mimeType, RetainPtr<CGColorRef>&& surfaceColor, ThreadSafeWeakPtr<ModelProcessModelPlayerProxy>&& player, Function<void(ModelProcessModelPlayerProxy&, RetainPtr<NSData>&&)>&& completion)
{
    m_conversionQueue->dispatch([modelData = WTF::move(modelData), mimeType, surfaceColor = WTF::move(surfaceColor), player = WTF::move(player), completion = WTF::move(completion)] mutable {
        // Skip the copy + conversion if the player is already gone (e.g. its <model> element was unloaded).
        if (!player.get())
            return;

        RetainPtr usdzData = [WKUSDStageConverter convert:modelData->createNSData() mimeType:mimeType.createNSString().get() surfaceColor:surfaceColor.get()];

        dispatch_async(mainDispatchQueueSingleton(), makeBlockPtr([player = WTF::move(player), completion = WTF::move(completion), usdzData = WTF::move(usdzData)] () mutable {
            if (RefPtr protectedPlayer = player.get())
                completion(*protectedPlayer, WTF::move(usdzData));
        }).get());
    });
}

void RKUSDModelLoadScheduler::loadNextModel()
{
    dispatch_assert_queue(mainDispatchQueueSingleton());

    if (m_inProgressLoadsCount >= maxLimitOnParallelLoads)
        return;

    if (m_pendingLoads.isEmpty())
        return;

    auto nextLoad = m_pendingLoads.takeFirst();
    if (nextLoad->isCanceled()) {
        loadNextModel();
        return;
    }

    m_inProgressLoadsCount++;
    nextLoad->load([this] {
        dispatch_assert_queue(mainDispatchQueueSingleton());
        ASSERT(m_inProgressLoadsCount > 0);
        m_inProgressLoadsCount--;
        loadNextModel();
    });
}
#endif // HAVE(CORE_RE)

WTF_MAKE_TZONE_ALLOCATED_IMPL(ModelProcessModelPlayerProxy);
WTF_MAKE_STRUCT_TZONE_ALLOCATED_IMPL(ModelProcessModelPlayerProxy::TrackedModel);

uint64_t ModelProcessModelPlayerProxy::gObjectCountForTesting = 0;

Ref<ModelProcessModelPlayerProxy> ModelProcessModelPlayerProxy::create(ModelProcessModelPlayerManagerProxy& manager, WebCore::ModelPlayerIdentifier identifier, Ref<IPC::Connection>&& connection, const std::optional<String>& attributionTaskID, std::optional<int> debugEntityMemoryLimit, std::optional<int> debugImmersiveEntityMemoryLimit)
{
    return adoptRef(*new ModelProcessModelPlayerProxy(manager, identifier, WTF::move(connection), attributionTaskID, debugEntityMemoryLimit, debugImmersiveEntityMemoryLimit));
}

ModelProcessModelPlayerProxy::ModelProcessModelPlayerProxy(ModelProcessModelPlayerManagerProxy& manager, WebCore::ModelPlayerIdentifier identifier, Ref<IPC::Connection>&& connection, const std::optional<String>& attributionTaskID, std::optional<int> debugEntityMemoryLimit, std::optional<int> debugImmersiveEntityMemoryLimit)
    : m_id(identifier)
    , m_webProcessConnection(WTF::move(connection))
    , m_manager(manager)
    , m_attributionTaskID(attributionTaskID)
    , m_debugEntityMemoryLimit(debugEntityMemoryLimit)
    , m_debugImmersiveEntityMemoryLimit(debugImmersiveEntityMemoryLimit)
    , m_unloadModelTimer(RunLoop::mainSingleton(), "ModelProcessModelPlayerProxy::UnloadModelTimer"_s, this, &ModelProcessModelPlayerProxy::unloadModelTimerFired)
{
    RELEASE_LOG(ModelElement, "%p - ModelProcessModelPlayerProxy initialized id=%" PRIu64, this, identifier.toUInt64());
    lazyInitialize(m_objCAdapter, adoptNS([[WKModelProcessModelPlayerProxyObjCAdapter alloc] initWithModelProcessModelPlayerProxy:*this]));
    ++gObjectCountForTesting;
}

ModelProcessModelPlayerProxy::~ModelProcessModelPlayerProxy()
{
    cancelAllLoaders();

#if HAVE(CORE_RE)
    if (m_containerEntity.get())
        REEntityRemoveFromSceneOrParent(m_containerEntity.get());

    if (m_hostingEntity.get())
        REEntityRemoveFromSceneOrParent(m_hostingEntity.get());

    [m_stageModeInteractionDriver removeInteractionContainerFromSceneOrParent];

#if HAVE(RESYNC_MEMORY_PRESSURE)
    if (auto* syncManager = REServiceLocatorGetNetworkSyncManager(REEngineGetServiceLocator(REEngineGetShared())))
        RENetworkSyncManagerRelieveMemoryPressure(syncManager, 0);
#endif
#endif // HAVE(CORE_RE)

    RELEASE_LOG(ModelElement, "%p - ModelProcessModelPlayerProxy deallocated id=%" PRIu64, this, m_id.toUInt64());

    ASSERT(gObjectCountForTesting > 0);
    --gObjectCountForTesting;
}

std::optional<SharedPreferencesForWebProcess> ModelProcessModelPlayerProxy::sharedPreferencesForWebProcess() const
{
    if (RefPtr strongManager = m_manager.get())
        return strongManager->sharedPreferencesForWebProcess();

    return std::nullopt;
}

void ModelProcessModelPlayerProxy::invalidate()
{
    RELEASE_LOG(ModelElement, "%p - ModelProcessModelPlayerProxy invalidated id=%" PRIu64, this, m_id.toUInt64());
    [m_layer setPlayer:nullptr];
}

template<typename T>
ALWAYS_INLINE void ModelProcessModelPlayerProxy::send(T&& message)
{
    m_webProcessConnection->send(std::forward<T>(message), m_id);
}

// MARK: - Messages

void ModelProcessModelPlayerProxy::createLayer()
{
    dispatch_assert_queue(mainDispatchQueueSingleton());
    ASSERT(!m_layer);

    m_layer = adoptNS([[WKModelProcessModelLayer alloc] init]);
    [m_layer setName:@"WKModelProcessModelLayer"];
    [m_layer setValue:@YES forKeyPath:@"separatedOptions.updates.transform"];
    [m_layer setValue:@YES forKeyPath:@"separatedOptions.updates.collider"];
    [m_layer setValue:@YES forKeyPath:@"separatedOptions.updates.mesh"];
    [m_layer setValue:@YES forKeyPath:@"separatedOptions.updates.material"];
    [m_layer setValue:@YES forKeyPath:@"separatedOptions.updates.texture"];

    [m_layer setDelegate:[WebActionDisablingCALayerDelegate shared]];
    [m_layer setPlayer:ThreadSafeWeakPtr { *this }];

    LayerHostingContextOptions contextOptions;
    m_layerHostingContext = LayerHostingContext::create(contextOptions);
    m_layerHostingContext->setRootLayer(m_layer.get());

    RELEASE_LOG(ModelElement, "%p - ModelProcessModelPlayerProxy creating remote CA layer ctxID = %" PRIu64 " id=%" PRIu64, this, layerHostingContextIdentifier().value().toUInt64(), m_id.toUInt64());

    if (auto contextID = layerHostingContextIdentifier())
        send(Messages::ModelProcessModelPlayer::DidCreateLayer(contextID.value()));
}

void ModelProcessModelPlayerProxy::loadModel(WebCore::NodeIdentifier nodeID, Ref<WebCore::Model>&& model, WebCore::LayoutSize layoutSize, bool isForImmersive)
{
    dispatch_assert_queue(mainDispatchQueueSingleton());

    if (auto* tracked = trackedModel(nodeID))
        tracked->animationStateToRestore = std::nullopt;

#if HAVE(CORE_RE)
    if (model->mimeType() != usdzMIMEType) {
        Ref<WebCore::SharedBuffer> modelData = model->data();
        String mimeType = model->mimeType();
        RetainPtr surfaceColor = model->surfaceColor() ? WebCore::cachedCGColor(*model->surfaceColor()) : nullptr;
        RKUSDModelLoadScheduler::singleton().scheduleModelConversion(WTF::move(modelData), mimeType, WTF::move(surfaceColor), ThreadSafeWeakPtr { *this }, [model = WTF::move(model), layoutSize, isForImmersive, nodeID](ModelProcessModelPlayerProxy& proxy, RetainPtr<NSData>&& usdzData) mutable {
            dispatch_assert_queue(mainDispatchQueueSingleton());

            if (usdzData) {
                auto convertedBuffer = WebCore::SharedBuffer::create(usdzData.get());

                // Send converted data back to WebContent for drag-and-drop
                proxy.send(Messages::ModelProcessModelPlayer::DidConvertModelData(convertedBuffer.copyRef(), usdzMIMEType));

                auto convertedModel = WebCore::Model::create(WTF::move(convertedBuffer), usdzMIMEType, URL { model->url() });
                proxy.load(nodeID, convertedModel, layoutSize, isForImmersive);
                return;
            }

            RELEASE_LOG_ERROR(ModelElement, "%p - ModelProcessModelPlayerProxy::loadModel(): Model conversion failed, continuing with original data", &proxy);
            proxy.load(nodeID, model, layoutSize, isForImmersive);
        });
        return;
    }
#endif

    // FIXME: Change the IPC message to land on load() directly
    load(nodeID, model, layoutSize, isForImmersive);
}

void ModelProcessModelPlayerProxy::reloadModel(WebCore::NodeIdentifier nodeID, Ref<WebCore::Model>&& model, WebCore::LayoutSize layoutSize, std::optional<WebCore::TransformationMatrix> entityTransformToRestore, std::optional<WebCore::ModelPlayerAnimationState> animationStateToRestore)
{
    m_entityTransformToRestore = WTF::move(entityTransformToRestore);

    auto& tracked = ensureTrackedModel(nodeID);
    if (animationStateToRestore) {
        tracked.autoplay = animationStateToRestore->autoplay();
        tracked.loop = animationStateToRestore->loop();
        if (auto playbackRate = animationStateToRestore->effectivePlaybackRate())
            tracked.playbackRate = *playbackRate;
    }
    tracked.animationStateToRestore = WTF::move(animationStateToRestore);

    load(nodeID, model, layoutSize, isImmersive());
}

void ModelProcessModelPlayerProxy::modelVisibilityDidChange(bool isVisible)
{
    m_unloadModelTimer.stop();

    m_isVisible = isVisible;

    if (m_isVisible)
        m_unloadModelTimer.stop();
    else
        m_unloadModelTimer.startOneShot(m_unloadDelayDisabledForTesting ? 0_s : unloadModelDelay);
}

void ModelProcessModelPlayerProxy::unloadModelTimerFired()
{
    if (m_isVisible)
        return;

    RefPtr strongManager = m_manager.get();
    if (!strongManager)
        return;

    cancelAllLoaders();

    RELEASE_LOG(ModelElement, "%p - ModelProcessModelPlayerProxy::unloadModelTimerFired(): inform manager to unload model id=%" PRIu64, this, m_id.toUInt64());
    strongManager->unloadModelPlayer(m_id);
}

// MARK: - RE stuff

constexpr float defaultScaleFactor = 0.36f;

#if ENABLE(SPATIAL_PORTAL)
static constexpr float kCSSPixelsPerMeter = WebCore::CSS::pixelsPerCm * 100.f;
#endif

static inline simd_float2 makeMeterSizeFromPointSize(CGSize pointSize, CGFloat pointsPerMeter)
{
    return simd_make_float2(pointSize.width / pointsPerMeter, pointSize.height / pointsPerMeter);
}

static void computeScaledExtentsAndCenter(simd_float2 boundsOfLayerInMeters, simd_float3& boundingBoxExtents, simd_float3& boundingBoxCenter)
{
    if (fmin(boundingBoxExtents.x, boundingBoxExtents.y) - FLT_EPSILON > 0) {
        auto boundsScaleRatios = simd_make_float2(
            boundsOfLayerInMeters.x / boundingBoxExtents.x,
            boundsOfLayerInMeters.y / boundingBoxExtents.y
        );
        boundingBoxCenter = simd_reduce_min(boundsScaleRatios) * boundingBoxCenter;
        boundingBoxExtents = simd_reduce_min(boundsScaleRatios) * boundingBoxExtents;
    }
}

static RESRT computeSRT(CGSize layerSize, simd_float3 originalBoundingBoxExtents, simd_float3 originalBoundingBoxCenter, float boundingRadius, bool isPortal, CGFloat pointsPerMeter, WebCore::StageModeOperation operation, simd_quatf currentModelRotation, bool useRealWorldTransform)
{
    auto boundsOfLayerInMeters = makeMeterSizeFromPointSize(layerSize, pointsPerMeter);
    simd_float3 boundingBoxExtents = originalBoundingBoxExtents;
    simd_float3 boundingBoxCenter = originalBoundingBoxCenter;
    computeScaledExtentsAndCenter(boundsOfLayerInMeters, boundingBoxExtents, boundingBoxCenter);

    RESRT srt;
    if (useRealWorldTransform) {
        srt.scale = simd_make_float3(1.0f, 1.0f, 1.0f);
        srt.rotation = currentModelRotation;
        srt.translation = simd_make_float3(0.0f, 0.0, 0.0f);
    } else if (operation == WebCore::StageModeOperation::None) {
        simd_float3 scale = simd_make_float3(boundingBoxExtents.x / originalBoundingBoxExtents.x, boundingBoxExtents.y / originalBoundingBoxExtents.y, boundingBoxExtents.z / originalBoundingBoxExtents.z);
        if (std::isnan(scale.x) || std::isnan(scale.y) || std::isnan(scale.z))
            scale = simd_make_float3(0.0f, 0.0f, 0.0f);

        srt.scale = scale;
        float minScale = simd_reduce_min(srt.scale);

        srt.scale = simd_make_float3(minScale, minScale, minScale);
        srt.rotation = currentModelRotation;
        simd_float3 rotatedCenter = simd_act(srt.rotation, boundingBoxCenter);

        if (isPortal)
            srt.translation = simd_make_float3(-rotatedCenter.x, -rotatedCenter.y, -rotatedCenter.z - boundingBoxExtents.z / 2.0f);
        else
            srt.translation = simd_make_float3(-rotatedCenter.x, -rotatedCenter.y, -rotatedCenter.z + boundingBoxExtents.z / 2.0f);
    } else {
        float boundingSphereDiameter = boundingRadius * 2.0f;
        float layerBoundingEdge = simd_reduce_min(boundsOfLayerInMeters);
        float minScale = layerBoundingEdge / boundingSphereDiameter;
        if (std::isnan(minScale))
            minScale = 0.0f;

        srt.scale = simd_make_float3(minScale, minScale, minScale);
        srt.rotation = currentModelRotation;
        boundingBoxCenter = srt.scale * originalBoundingBoxCenter;
        simd_float3 rotatedCenter = simd_act(srt.rotation, boundingBoxCenter);

        if (isPortal)
            srt.translation = simd_make_float3(-rotatedCenter.x, -rotatedCenter.y, -rotatedCenter.z - boundingSphereDiameter * minScale / 2.0f);
        else
            srt.translation = simd_make_float3(-rotatedCenter.x, -rotatedCenter.y, -rotatedCenter.z + boundingSphereDiameter * minScale / 2.0f);
    }

    return srt;
}

#if ENABLE(SPATIAL_PORTAL)
static RESRT computeUnfittedSRT(simd_float3 originalBoundingBoxExtents, simd_float3 originalBoundingBoxCenter, simd_quatf currentModelRotation)
{
    constexpr float cssUnitScale = 1.0f / defaultScaleFactor;

    RESRT srt;
    srt.scale = simd_make_float3(cssUnitScale, cssUnitScale, cssUnitScale);
    srt.rotation = currentModelRotation;

    simd_float3 boundingBoxCenter = cssUnitScale * originalBoundingBoxCenter;
    float boundingBoxDepth = cssUnitScale * originalBoundingBoxExtents.z;

    srt.translation = simd_make_float3(-boundingBoxCenter.x, -boundingBoxCenter.y, -boundingBoxCenter.z - boundingBoxDepth / 2.0f);

    return srt;
}
#endif

static CGFloat effectivePointsPerMeter(CALayer *caLayer)
{
    constexpr CGFloat defaultPointsPerMeter = 1360;

    CALayer *layer = caLayer;
    do {
        if (CGFloat pointsPerMeter = [[layer valueForKeyPath:@"separatedOptions.pointsPerMeter"] floatValue])
            return pointsPerMeter;
        layer = layer.superlayer;
    } while (layer);

    return defaultPointsPerMeter;
}

RESRT ModelProcessModelPlayerProxy::modelStandardizedTransformSRT(RESRT originalSRT) const
{
    if (isImmersive())
        return originalSRT;

    originalSRT.scale *= defaultScaleFactor;
    originalSRT.translation *= defaultScaleFactor;

    return originalSRT;
}

RESRT ModelProcessModelPlayerProxy::modelLocalizedTransformSRT(RESRT originalSRT) const
{
    if (isImmersive())
        return originalSRT;

    originalSRT.scale /= defaultScaleFactor;
    originalSRT.translation /= defaultScaleFactor;

    return originalSRT;
}

#if ENABLE(SPATIAL_PORTAL)
static void transformBoundingBox(simd_float3 extents, simd_float3 center, const simd_float4x4& matrix, simd_float3& minimum, simd_float3& maximum)
{
    simd_float3 halfExtents = extents / 2;

    for (int corner = 0; corner < 8; ++corner) {
        simd_float3 offset = simd_make_float3(
            (corner & 1) ? halfExtents.x : -halfExtents.x,
            (corner & 2) ? halfExtents.y : -halfExtents.y,
            (corner & 4) ? halfExtents.z : -halfExtents.z
        );
        simd_float3 point = simd_make_float3(simd_mul(matrix, simd_make_float4(center + offset, 1.0f)));

        minimum = corner ? simd_min(minimum, point) : point;
        maximum = corner ? simd_max(maximum, point) : point;
    }
}

static float maximumScale(const simd_float4x4& matrix)
{
    return std::max({
        simd_length(simd_make_float3(matrix.columns[0])),
        simd_length(simd_make_float3(matrix.columns[1])),
        simd_length(simd_make_float3(matrix.columns[2]))
    });
}

static RESRT contentTransformedEntitySRT(const simd_float4x4& contentTransform, simd_float3 entityScale)
{
    RESRT entityScaleSRT = REMakeSRT(entityScale, simd_quaternion(0, simd_make_float3(1, 0, 0)), simd_make_float3(0, 0, 0));
    return REMakeSRTFromMatrix(simd_mul(contentTransform, RESRTMatrix(entityScaleSRT)));
}
#endif // ENABLE(SPATIAL_PORTAL)

#if ENABLE(SPATIAL_PORTAL)
// Converts the trailing list's lengths from CSS pixels into the scaled (auto fit) coordinate system.
simd_float4x4 ModelProcessModelPlayerProxy::contentTransformMatrix(TranslationUnits translationUnits) const
{
    auto beforeAuto = static_cast<simd_float4x4>(m_portalTransform.transformBeforeAuto);
    auto afterAuto = static_cast<simd_float4x4>(m_portalTransform.transformAfterAuto);

    RESRT enclosingSRT = translationUnits == TranslationUnits::Rendering ? m_transformSRT : modelStandardizedTransformSRT(m_transformSRT);
    float pixelsPerUnit = translationUnits == TranslationUnits::Rendering ? static_cast<float>(effectivePointsPerMeter(m_layer.get())) : 1;

    simd_float4x4 enclosing = simd_mul(RESRTMatrix(enclosingSRT), beforeAuto);
    simd_float3x3 enclosingLinear = simd_matrix(simd_make_float3(enclosing.columns[0]), simd_make_float3(enclosing.columns[1]), simd_make_float3(enclosing.columns[2]));

    simd_float3 translation = simd_mul(simd_inverse(enclosingLinear), simd_make_float3(afterAuto.columns[3]) / pixelsPerUnit);

    if (std::isfinite(translation.x) && std::isfinite(translation.y) && std::isfinite(translation.z))
        afterAuto.columns[3] = simd_make_float4(translation, afterAuto.columns[3].w);

    return simd_mul(beforeAuto, afterAuto);
}
#endif

std::optional<ModelProcessModelPlayerProxy::MergedBounds> ModelProcessModelPlayerProxy::computeMergedBounds() const
{
#if ENABLE(SPATIAL_PORTAL)
    auto beforeAutoMatrix = static_cast<simd_float4x4>(m_portalTransform.transformBeforeAuto);
    float beforeAutoScale = maximumScale(beforeAutoMatrix);
#endif

    // TODO: Once we have spatial positioninig the union won't be centered on the origin anymore.
    simd_float3 minBound = simd_make_float3(0, 0, 0);
    simd_float3 maxBound = simd_make_float3(0, 0, 0);
    bool hasBounds = false;

    for (const UniqueRef<TrackedModel>& tracked : m_trackedModels.values()) {
        if (!tracked->entity)
            continue;

#if ENABLE(SPATIAL_PORTAL)
        simd_float3 entityMin;
        simd_float3 entityMax;
        transformBoundingBox(tracked->originalBoundingBoxExtents, tracked->originalBoundingBoxCenter, beforeAutoMatrix, entityMin, entityMax);
#else
        simd_float3 halfExtents = tracked->originalBoundingBoxExtents / 2;
        simd_float3 entityMin = tracked->originalBoundingBoxCenter - halfExtents;
        simd_float3 entityMax = tracked->originalBoundingBoxCenter + halfExtents;
#endif

        minBound = hasBounds ? simd_min(minBound, entityMin) : entityMin;
        maxBound = hasBounds ? simd_max(maxBound, entityMax) : entityMax;
        hasBounds = true;
    }

    if (!hasBounds)
        return std::nullopt;

    MergedBounds bounds;
    bounds.extents = maxBound - minBound;
    bounds.center = (maxBound + minBound) / 2;
    bounds.boundingRadius = 0;

    // Each model's bounding sphere has to be reached from the merged centre, not from its own, so
    // an off-centre sibling widens the radius by its distance rather than being swallowed by it.
    for (const UniqueRef<TrackedModel>& tracked : m_trackedModels.values()) {
        if (!tracked->entity)
            continue;

        float entityRadius = [tracked->entity boundingRadius] * tracked->originalEntityScale.x;
#if ENABLE(SPATIAL_PORTAL)
        entityRadius *= beforeAutoScale;
        simd_float3 entityCenter = simd_make_float3(simd_mul(beforeAutoMatrix, simd_make_float4(tracked->originalBoundingBoxCenter, 1.0f)));
#else
        simd_float3 entityCenter = tracked->originalBoundingBoxCenter;
#endif
        bounds.boundingRadius = std::max(bounds.boundingRadius, simd_length(entityCenter - bounds.center) + entityRadius);
    }

    return bounds;
}

void ModelProcessModelPlayerProxy::computeTransform(bool setDefaultRotation)
{
    if (m_trackedModels.isEmpty() || !m_layer)
        return;

#if ENABLE(CONNECTED_VOLUMETRIC_SCENE)
    if (usesVolumetricFit())
        return;
#endif

    auto bounds = computeMergedBounds();
    if (!bounds)
        return;

    simd_quatf currentModelRotation = setDefaultRotation ? simd_quaternion(0, simd_make_float3(1, 0, 0)) : m_transformSRT.rotation;

#if ENABLE(SPATIAL_PORTAL)
    if (!m_portalTransform.fitsContent) {
        m_transformSRT = computeUnfittedSRT(bounds->extents, bounds->center, currentModelRotation);
        notifyModelPlayerOfTransformChange();
        return;
    }
#endif

    CGSize layerSize = [m_layer bounds].size;
#if ENABLE(CONNECTED_VOLUMETRIC_SCENE)
    if (isPortalPresentedVolumetrically())
        layerSize = WebCore::FloatSize { m_layoutSize };
#endif
    RESRT newSRT = computeSRT(layerSize, bounds->extents, bounds->center, bounds->boundingRadius, m_hasPortal, effectivePointsPerMeter(m_layer.get()), effectiveStageModeOperation(), currentModelRotation, isImmersive());
    m_transformSRT = newSRT;

    notifyModelPlayerOfTransformChange();
}

void ModelProcessModelPlayerProxy::notifyModelPlayerOfTransformChange()
{
    RESRT newSRT = modelStandardizedTransformSRT(m_transformSRT);
    simd_float4x4 matrix = RESRTMatrix(newSRT);

#if ENABLE(SPATIAL_PORTAL)
    if (m_portalTransform.hasContentTransform())
        matrix = simd_mul(matrix, contentTransformMatrix(TranslationUnits::Reporting));
#endif

    WebCore::TransformationMatrix transform = WebCore::TransformationMatrix(matrix);

#if ENABLE(SPATIAL_PORTAL)
    send(Messages::ModelProcessModelPlayer::DidUpdatePortalTransform(transform));
    updatePortalSceneLayerGeometry();
    updateAnchoredPortalChildTransforms();
#endif

    if (!m_nodeID)
        return;

    send(Messages::ModelProcessModelPlayer::DidUpdateEntityTransform(*m_nodeID, transform));
}

#if ENABLE(SPATIAL_PORTAL)

float ModelProcessModelPlayerProxy::anchorPlacementScale(const TrackedModel& tracked) const
{
    if (!tracked.anchorPlacementEntity)
        return 1;

    float scale = simd_reduce_max(simd_abs([tracked.anchorPlacementEntity transform].scale));
    return scale > std::numeric_limits<float>::epsilon() ? scale : 1;
}

RESRT ModelProcessModelPlayerProxy::childEntityTransformSRT(const TrackedModel& tracked) const
{
    bool hasChildTransform = !simd_equal(tracked.childTransform, matrix_identity_float4x4);
    bool hasContentTransform = !tracked.anchorPlacementEntity && m_portalTransform.hasContentTransform();

    if (!hasChildTransform && !hasContentTransform) {
        return RESRT {
            .scale = tracked.originalEntityScale,
            .rotation = tracked.anchorCorrection,
            .translation = simd_make_float3(0, 0, 0),
        };
    }

    // The author's `portal-transform` list applies to the whole portal content, so it sits outside of a child's own transform.
    simd_float4x4 matrix = hasContentTransform ? contentTransformMatrix(TranslationUnits::Rendering) : matrix_identity_float4x4;

    if (hasChildTransform) {
        RESRT childSRT = REMakeSRTFromMatrix(tracked.childTransform);
        childSRT.translation /= kCSSPixelsPerMeter * anchorPlacementScale(tracked);
        matrix = simd_mul(matrix, RESRTMatrix(childSRT));
    }

    matrix = simd_mul(RESRTMatrix(REMakeSRT(simd_make_float3(1, 1, 1), tracked.anchorCorrection, simd_make_float3(0, 0, 0))), matrix);

    return contentTransformedEntitySRT(matrix, tracked.originalEntityScale);
}

void ModelProcessModelPlayerProxy::updateAnchorParenting()
{
#if HAVE(CORE_RE)
    if (!m_containerEntity)
        return;

    for (auto& [nodeID, tracked] : m_trackedModels) {
        RetainPtr trackedEntity = tracked->entity;
        if (!trackedEntity)
            continue;

        // A child sits on the container until an anchor moves it off, so an unresolved anchor is the same as none.
        auto* anchor = tracked->anchorNode ? trackedModel(*tracked->anchorNode) : nullptr;
        bool isAnchored = anchor && anchor->entity;

        REEntityRef desiredParent = m_containerEntity.get();
        if (isAnchored) {
            desiredParent = [anchor->entity coreEntity];

            if (!tracked->anchorPlacement.isEmpty()) {
                auto placementName = makeUTF8CString(tracked->anchorPlacement);
                if (REEntityRef placement = REEntityFindInHierarchyByName(desiredParent, placementName.legacyCStringPointer()))
                    desiredParent = placement;
                else
                    RELEASE_LOG_ERROR(ModelElement, "%p - ModelProcessModelPlayerProxy::updateAnchorParenting: the anchor's asset has no entity named '%s', anchoring to its root instead. nodeID=%" PRIu64, this, placementName, nodeID.toUInt64());
            }
        }

        if (REEntityGetParent([trackedEntity coreEntity]) == desiredParent)
            continue;

        // WebCore rejects element cycles, but anchors arrive one per message, so the chain can briefly loop back to this child.
        bool wouldCreateCycle = false;
        auto ancestorNode = tracked->anchorNode;
        for (size_t step = 0; ancestorNode && step <= m_trackedModels.size(); ++step) {
            if (*ancestorNode == nodeID) {
                wouldCreateCycle = true;
                break;
            }
            auto* ancestorModel = trackedModel(*ancestorNode);
            ancestorNode = ancestorModel ? ancestorModel->anchorNode : std::nullopt;
        }

        if (wouldCreateCycle) {
            RELEASE_LOG_ERROR(ModelElement, "%p - ModelProcessModelPlayerProxy::updateAnchorParenting: refusing to anchor nodeID=%" PRIu64 " because its anchor chain leads back to it", this, nodeID.toUInt64());
            continue;
        }

        // Un-anchoring, which also covers a host that unloaded. Both derived values go with the parent change.
        if (!isAnchored) {
            tracked->anchorPlacementEntity = nullptr;
            tracked->anchorCorrection = simd_quaternion(0.0f, simd_make_float3(1, 0, 0));
            parentToContainer(trackedEntity.get());
            continue;
        }

        // Referenced to the container, so the scale read from it is in the same space as the CSS translation it divides.
        RetainPtr placementEntity = adoptNS([allocWKRKEntityInstance() initWithCoreEntity:desiredParent]);
        [placementEntity setReferenceEntity:m_containerEntityWrapper.get()];
        tracked->anchorPlacementEntity = placementEntity;

        tracked->anchorCorrection = simd_inverse([anchor->entity upAxisCorrectionRotation]);

        [trackedEntity setParentCoreEntity:desiredParent preservingWorldTransform:NO];
        [trackedEntity setReferenceEntity:placementEntity.get()];
    }
#endif // HAVE(CORE_RE)

    updatePortalChildAnchoring();
}

void ModelProcessModelPlayerProxy::setAnchor(WebCore::NodeIdentifier nodeID, std::optional<WebCore::NodeIdentifier> anchorNode, const String& placement)
{
    auto& tracked = ensureTrackedModel(nodeID);

    if (tracked.anchorNode == anchorNode && tracked.anchorPlacement == placement)
        return;

    tracked.anchorNode = anchorNode;
    tracked.anchorPlacement = placement;

    updateAnchorParenting();
    updateTransform();
}

#endif // ENABLE(SPATIAL_PORTAL)

void ModelProcessModelPlayerProxy::updateTransform()
{
    if (!m_layer)
        return;

#if ENABLE(CONNECTED_VOLUMETRIC_SCENE)
    if (m_presentationMode == WebCore::ModelPresentationMode::Volumetric && !stageModeInteractionInProgress())
        updateVolumetricHitSphere();
#endif

#if HAVE(CORE_RE)
    if (!m_containerEntityWrapper)
        return;

    // The container owns the auto-fit and stage mode, and each model sits beneath it with its own scale and transform, and the author's `portal-transform` list applied.
    [m_containerEntityWrapper setTransform:WKEntityTransform({ m_transformSRT.scale, m_transformSRT.rotation, m_transformSRT.translation })];
    for (UniqueRef<TrackedModel>& tracked : m_trackedModels.values()) {
        if (!tracked->entity)
            continue;
#if ENABLE(SPATIAL_PORTAL)
        RESRT childSRT = childEntityTransformSRT(tracked);
#else
        RESRT childSRT { .scale = tracked->originalEntityScale, .rotation = simd_quaternion(0, simd_make_float3(1, 0, 0)), .translation = simd_make_float3(0, 0, 0) };
#endif
        [tracked->entity setTransform:WKEntityTransform({ childSRT.scale, childSRT.rotation, childSRT.translation })];
    }
#if ENABLE(SPATIAL_PORTAL)
    updateAnchoredPortalChildTransforms();
#endif
#else
    RetainPtr reportingEntity = m_modelRKEntity;
    if (!reportingEntity)
        return;

    RESRT entitySRT = REMakeSRT(m_transformSRT.scale * reportingModelScale(), m_transformSRT.rotation, m_transformSRT.translation);
#if ENABLE(SPATIAL_PORTAL)
    if (m_portalTransform.hasContentTransform())
        entitySRT = REMakeSRTFromMatrix(simd_mul(RESRTMatrix(m_transformSRT), RESRTMatrix(contentTransformedEntitySRT(contentTransformMatrix(TranslationUnits::Rendering), reportingModelScale()))));
#endif
    [reportingEntity setTransform:WKEntityTransform({ entitySRT.scale, entitySRT.rotation, entitySRT.translation })];
#endif
}

void ModelProcessModelPlayerProxy::updateTransformAfterLayout()
{
    if (m_transformNeedsUpdateAfterNextLayout) {
        m_transformNeedsUpdateAfterNextLayout = false;
        if (effectiveStageModeOperation() == WebCore::StageModeOperation::None) {
            if (!m_entityTransformSetByScript)
                computeTransform(false);
            updateTransform();
        } else
            updateForCurrentStageMode();
        return;
    }

    updateTransform();
}

void ModelProcessModelPlayerProxy::updateOpacity()
{
    if (!m_layer)
        return;

    for (UniqueRef<TrackedModel>& tracked : m_trackedModels.values())
        [tracked->entity setOpacity:[m_layer opacity]];
}

#if ENABLE(SPATIAL_PORTAL)
void ModelProcessModelPlayerProxy::setModelHidden(WebCore::NodeIdentifier nodeID, bool hidden)
{
    auto& tracked = ensureTrackedModel(nodeID);
    tracked.isHidden = hidden;
    applyModelHidden(tracked);
}

// A disabled entity is not drawn and takes no hit events, and it keeps the model loaded.
void ModelProcessModelPlayerProxy::applyModelHidden(TrackedModel& tracked)
{
#if HAVE(CORE_RE)
    if (REEntityRef coreEntity = [tracked.entity coreEntity])
        REEntitySetSelfEnabled(coreEntity, !tracked.isHidden);
#else
    UNUSED_PARAM(tracked);
#endif
}
#endif

void ModelProcessModelPlayerProxy::animationPlaybackStateDidUpdate(WKRKEntity *entity)
{
    auto it = findTrackedModelForEntity(entity);
    if (it == m_trackedModels.end())
        return;

    auto nodeID = it->key;
    bool isPaused = [entity paused];
    float playbackRate = [entity playbackRate];
    NSTimeInterval duration = [entity duration];
    NSTimeInterval currentTime = [entity currentTime];
    RELEASE_LOG_DEBUG(ModelElement, "%p - ModelProcessModelPlayerProxy: did update animation playback state for nodeID=%" PRIu64 ": paused: %d, playbackRate: %f, duration: %f, currentTime: %f", this, nodeID.toUInt64(), isPaused, playbackRate, duration, currentTime);
    send(Messages::ModelProcessModelPlayer::DidUpdateAnimationPlaybackState(nodeID, isPaused, playbackRate, Seconds(duration), Seconds(currentTime), MonotonicTime::now()));
}

#if HAVE(CORE_RE)
// MARK: - WebCore::RELoaderClient

static RECALayerService *webDefaultLayerService(void)
{
    return REServiceLocatorGetCALayerService(REEngineGetServiceLocator(REEngineGetShared()));
}
#endif

void ModelProcessModelPlayerProxy::didFinishLoading(WebCore::REModelLoader& loader, Ref<WebCore::REModel> model)
{
    dispatch_assert_queue(mainDispatchQueueSingleton());

    auto it = findTrackedModelForLoader(loader);
    if (it == m_trackedModels.end())
        return;

    auto nodeID = it->key;
    it->value->loader = nullptr;

    RELEASE_LOG(ModelElement, "%p - ModelProcessModelPlayerProxy finished loading model nodeID=%" PRIu64 " id=%" PRIu64, this, nodeID.toUInt64(), m_id.toUInt64());

    RetainPtr<WKRKEntity> loadedEntity;
#if HAVE(CORE_RE)
    bool canLoadWithRealityKit = [getWKRKEntityClassSingleton() isLoadFromDataAvailable];
    if (canLoadWithRealityKit)
        loadedEntity = model->rootRKEntity();
    else if (model->rootEntity())
        loadedEntity = adoptNS([allocWKRKEntityInstance() initWithCoreEntity:model->rootEntity()]);
#else
    loadedEntity = model->rootRKEntity();
#endif

    it->value->entity = loadedEntity;
    // Every entity gets a delegate, since playback is reported per node.
    [loadedEntity setDelegate:m_objCAdapter.get()];

    // The entity's bounding box is relative to its own coordinate space, so the original scale
    // still has to be applied.
    WKEntityTransform originalTransform = [loadedEntity transform];
    it->value->originalEntityScale = originalTransform.scale;
    it->value->originalBoundingBoxExtents = [loadedEntity boundingBoxExtents] * it->value->originalEntityScale;
    it->value->originalBoundingBoxCenter = [loadedEntity boundingBoxCenter] * it->value->originalEntityScale;

    simd_float3 boundingBoxCenter = it->value->originalBoundingBoxCenter;
    simd_float3 boundingBoxExtents = it->value->originalBoundingBoxExtents;

#if HAVE(CORE_RE)
    ensurePortalEntityHierarchy();

    [loadedEntity setName:@"WebKit:ModelRootEntity"];
    parentToContainer(loadedEntity.get());

    if (!canLoadWithRealityKit)
        RENetworkMarkEntityMetadataDirty(model->rootEntity());
#endif // HAVE(CORE_RE)

    // The first model loaded receives the portal's environment map.
    bool isReportingModel = !m_nodeID || *m_nodeID == nodeID;
    if (isReportingModel) {
        m_nodeID = nodeID;
        m_modelRKEntity = loadedEntity;
    }

    auto entityTransformToRestore = std::exchange(m_entityTransformToRestore, std::nullopt);
#if ENABLE(SPATIAL_PORTAL)
    // FIXME: ModelProcessModelPlayer::m_entityTransform is a single value shared by every child,
    // so the transform it saves for a reload is whichever child reported last, already composed with the container.
    // Feeding that back per node would apply the container twice, so it is dropped here instead. A CSS transform
    // survives regardless, because WebCore re-derives it from style at load; one set through the entityTransform
    // attribute does not, and is lost across a suspend/resume. Fixed by keying that cache per node.
    if (m_isSpatialPortal)
        entityTransformToRestore = std::nullopt;

    updateAnchorParenting();
#endif

    if (entityTransformToRestore) {
        setEntityTransform(nodeID, *entityTransformToRestore);
        notifyModelPlayerOfTransformChange();
    } else {
        computeTransform(effectiveStageModeOperation() == WebCore::StageModeOperation::None);
        updateTransform();
    }

#if HAVE(CORE_RE)
    applyStageModeOperationToDriver();
    [m_stageModeInteractionDriver setContainerTransformInPortal];
#endif // HAVE(CORE_RE)

    updateOpacity();
#if ENABLE(SPATIAL_PORTAL)
    applyModelHidden(ensureTrackedModel(nodeID));
#endif
    setUpLoadedEntity(nodeID, loadedEntity.get());

#if ENABLE(CONNECTED_VOLUMETRIC_SCENE)
    if (m_presentationMode == WebCore::ModelPresentationMode::Volumetric) {
        setGroundingShadowsEnabled(true);
        if (usesVolumetricFit())
            applyVolumetricPresentationTransform();
    }
    updateLightingForPresentationMode();
#endif

    if (isReportingModel) {
        applyEnvironmentMapDataAndRelease([weakThis = ThreadSafeWeakPtr { *this }] mutable {
#if ENABLE(MODEL_ELEMENT_IMMERSIVE)
        if (RefPtr protectedThis = weakThis.get())
            protectedThis->triggerModelLoadedCallbacks(true);
#endif
        });
    } else {
#if ENABLE(SPATIAL_PORTAL)
        if (!m_isSpatialPortal)
            [loadedEntity applyDefaultIBL];
#else
        [loadedEntity applyDefaultIBL];
#endif
    }

    send(Messages::ModelProcessModelPlayer::DidFinishLoading(nodeID, WebCore::FloatPoint3D(boundingBoxCenter.x, boundingBoxCenter.y, boundingBoxCenter.z), WebCore::FloatPoint3D(boundingBoxExtents.x, boundingBoxExtents.y, boundingBoxExtents.z)));
}

void ModelProcessModelPlayerProxy::didFailLoading(WebCore::REModelLoader& loader, const WebCore::ResourceError& error)
{
    dispatch_assert_queue(mainDispatchQueueSingleton());

    auto it = findTrackedModelForLoader(loader);

    RELEASE_LOG_ERROR(ModelElement, "%p - ModelProcessModelPlayerProxy failed to load model id=%" PRIu64 " error=\"%@\"", this, m_id.toUInt64(), error.nsError().localizedDescription);

#if ENABLE(MODEL_ELEMENT_IMMERSIVE)
    triggerModelLoadedCallbacks(false);
#endif

    if (it == m_trackedModels.end())
        return;

    auto nodeID = it->key;
    m_trackedModels.remove(it);
    clearReportingModelIfNeeded(nodeID);

    send(Messages::ModelProcessModelPlayer::DidFailLoading(nodeID));
}

// MARK: - WebCore::ModelPlayer

static const int defaultEntityMemoryLimit = 100; // MB
static const int defaultImmersiveEntityMemoryLimit = 500; // MB

int ModelProcessModelPlayerProxy::entityMemoryLimit(bool isForImmersive) const
{
#if ENABLE(MODEL_ELEMENT_IMMERSIVE)
    if (isForImmersive)
        return m_debugImmersiveEntityMemoryLimit.value_or(defaultImmersiveEntityMemoryLimit);
#else
    UNUSED_PARAM(isForImmersive);
#endif
    return m_debugEntityMemoryLimit.value_or(defaultEntityMemoryLimit);
}

class SimpleModelLoader final : public WebCore::REModelLoader {
public:
    static Ref<SimpleModelLoader> create() { return adoptRef(*new SimpleModelLoader); }
    bool isCanceled() const { return m_canceled; }
private:
    void cancel() final { m_canceled = true; }
    bool m_canceled { false };
};

#if !HAVE(CORE_RE)
class SimpleREModel final : public WebCore::REModel {
public:
    static Ref<SimpleREModel> create(RetainPtr<WKRKEntity>&& entity) { return adoptRef(*new SimpleREModel(WTF::move(entity))); }
    RetainPtr<WKRKEntity> rootRKEntity() const final { return m_entity; }
private:
    explicit SimpleREModel(RetainPtr<WKRKEntity>&& entity)
        : m_entity(WTF::move(entity)) { }
    const RetainPtr<WKRKEntity> m_entity;
};
#endif

void ModelProcessModelPlayerProxy::load(WebCore::NodeIdentifier nodeID, WebCore::Model& model, WebCore::LayoutSize layoutSize, bool isForImmersive)
{
    dispatch_assert_queue(mainDispatchQueueSingleton());

    auto& tracked = ensureTrackedModel(nodeID);
    if (RefPtr previousLoader = std::exchange(tracked.loader, nullptr))
        previousLoader->cancel();

    RetainPtr previousEntity = std::exchange(tracked.entity, nullptr);
    if (previousEntity) {
        clearReportingModelIfNeeded(nodeID);
        [previousEntity setDelegate:nil];
        [previousEntity removeFromParentEntity];
    }

    // The reporting model is designated before its load completes because the immersive paths need
    // a node id while a load is still in flight; the entity itself is adopted in didFinishLoading.
    if (!m_nodeID)
        m_nodeID = nodeID;

#if ENABLE(MODEL_ELEMENT_IMMERSIVE)
    m_currentModel = &model;
#endif

    RELEASE_LOG(ModelElement, "%p - ModelProcessModelPlayerProxy::load nodeID=%" PRIu64 " size=%zu isForImmersive=%d id=%" PRIu64, this, nodeID.toUInt64(), model.data()->size(), isForImmersive, m_id.toUInt64());
    sizeDidChange(layoutSize);

#if HAVE(CORE_RE) || ENABLE(MODEL_ELEMENT_IMMERSIVE)
    auto memoryLimit = entityMemoryLimit(isForImmersive);
#endif
#if ENABLE(MODEL_ELEMENT_IMMERSIVE)
    m_loadedEntityMemoryLimit = memoryLimit;
#endif

#if HAVE(CORE_RE)
    WKREEngine::singleton().runWithSharedScene([this, protectedThis = protect(*this), model = protect(model), memoryLimit, nodeID] (RESceneRef scene) {
        dispatch_assert_queue(mainDispatchQueueSingleton());
        m_scene = scene;
        RefPtr<WebCore::REModelLoader> loader;
        if ([getWKRKEntityClassSingleton() isLoadFromDataAvailable])
            loader = RKUSDModelLoadScheduler::singleton().scheduleModelLoad(model.get(), m_attributionTaskID, memoryLimit, *this);
        else
            loader = WebCore::loadREModel(model.get(), *this);

        auto it = m_trackedModels.find(nodeID);
        if (it == m_trackedModels.end()) {
            loader->cancel();
            return;
        }
        it->value->loader = WTF::move(loader);
    });
#else
    auto loader = SimpleModelLoader::create();
    tracked.loader = loader.ptr();

    RetainPtr<NSData> modelData = model.data()->createNSData();
    [getWKRKEntityClassSingleton() loadFromData:modelData.get() withAttributionTaskID:nil entityMemoryLimit:0 completionHandler:makeBlockPtr([weakThis = ThreadSafeWeakPtr { *this }, loader = WTF::move(loader)](WKRKEntity *entity) mutable {
        if (loader->isCanceled())
            return;

        RefPtr protectedThis = weakThis.get();
        if (!protectedThis)
            return;

        if (!entity) {
            protectedThis->didFailLoading(loader.get(), WebCore::ResourceError { WebCore::errorDomainWebKitInternal, 0, { }, "Failed to load model data"_s });
            return;
        }

        protectedThis->didFinishLoading(loader.get(), SimpleREModel::create(entity));
    }).get()];
#endif
}

void ModelProcessModelPlayerProxy::unloadModel(WebCore::NodeIdentifier nodeID)
{
    dispatch_assert_queue(mainDispatchQueueSingleton());

    auto it = m_trackedModels.find(nodeID);
    if (it == m_trackedModels.end())
        return;

    RELEASE_LOG(ModelElement, "%p - ModelProcessModelPlayerProxy::unloadModel nodeID=%" PRIu64 " id=%" PRIu64, this, nodeID.toUInt64(), m_id.toUInt64());

    RefPtr loader = it->value->loader;
    RetainPtr entity = it->value->entity;
    m_trackedModels.remove(it);

    if (loader)
        loader->cancel();

    if (entity) {
        [entity setDelegate:nil];
        [entity removeFromParentEntity];
    }

    clearReportingModelIfNeeded(nodeID);

#if ENABLE(SPATIAL_PORTAL)
    updateAnchorParenting();
#endif

    // The portal-wide fit covered the removed model, so it has to be recomputed without it.
    computeTransform(effectiveStageModeOperation() == WebCore::StageModeOperation::None);
    updateTransform();
}

void ModelProcessModelPlayerProxy::clearReportingModelIfNeeded(WebCore::NodeIdentifier nodeID)
{
    if (!m_nodeID || *m_nodeID != nodeID)
        return;

    [m_modelRKEntity setDelegate:nil];

    m_nodeID = std::nullopt;
    m_modelRKEntity = nil;
}

simd_float3 ModelProcessModelPlayerProxy::reportingModelScale() const
{
    if (!m_nodeID)
        return simd_make_float3(1, 1, 1);

    auto it = m_trackedModels.find(*m_nodeID);
    return it == m_trackedModels.end() ? simd_make_float3(1, 1, 1) : it->value->originalEntityScale;
}

ModelProcessModelPlayerProxy::TrackedModelMap::iterator ModelProcessModelPlayerProxy::findTrackedModelForLoader(const WebCore::REModelLoader& loader)
{
    return std::ranges::find_if(m_trackedModels, [&](auto& entry) {
        return entry.value->loader.get() == &loader;
    });
}

ModelProcessModelPlayerProxy::TrackedModelMap::iterator ModelProcessModelPlayerProxy::findTrackedModelForEntity(WKRKEntity *entity)
{
    if (!entity)
        return m_trackedModels.end();

    return std::ranges::find_if(m_trackedModels, [&](auto& entry) {
        return entry.value->entity.get() == entity;
    });
}

RetainPtr<WKRKEntity> ModelProcessModelPlayerProxy::entityForNode(WebCore::NodeIdentifier nodeID) const
{
    if (auto* tracked = trackedModel(nodeID))
        return tracked->entity;

    return nil;
}

ModelProcessModelPlayerProxy::TrackedModel& ModelProcessModelPlayerProxy::ensureTrackedModel(WebCore::NodeIdentifier nodeID) LIFETIME_BOUND
{
    return m_trackedModels.ensure(nodeID, [] {
        return makeUniqueRef<TrackedModel>();
    }).iterator->value.get();
}

ModelProcessModelPlayerProxy::TrackedModel* ModelProcessModelPlayerProxy::trackedModel(WebCore::NodeIdentifier nodeID)
{
    auto it = m_trackedModels.find(nodeID);
    if (it == m_trackedModels.end())
        return nullptr;

    return it->value.ptr();
}

const ModelProcessModelPlayerProxy::TrackedModel* ModelProcessModelPlayerProxy::trackedModel(WebCore::NodeIdentifier nodeID) const
{
    auto it = m_trackedModels.find(nodeID);
    if (it == m_trackedModels.end())
        return nullptr;

    return it->value.ptr();
}

void ModelProcessModelPlayerProxy::cancelAllLoaders()
{
    for (UniqueRef<TrackedModel>& tracked : m_trackedModels.values()) {
        if (RefPtr loader = std::exchange(tracked->loader, nullptr))
            loader->cancel();
    }
}

void ModelProcessModelPlayerProxy::setUpLoadedEntity(WebCore::NodeIdentifier nodeID, WKRKEntity *entity)
{
    auto* tracked = trackedModel(nodeID);
    if (!tracked || !entity || !m_layer)
        return;

    [entity setUpAnimationWithAutoPlay:tracked->autoplay];
    [entity setLoop:tracked->loop];
    [entity setPlaybackRate:tracked->playbackRate];

    if (auto animationStateToRestore = std::exchange(tracked->animationStateToRestore, std::nullopt)) {
        [entity setPaused:animationStateToRestore->paused()];
        [entity setCurrentTime:animationStateToRestore->currentTime().seconds()];
    }
}

void ModelProcessModelPlayerProxy::sizeDidChange(WebCore::LayoutSize layoutSize)
{
    RELEASE_LOG_INFO(ModelElement, "%p - ModelProcessModelPlayerProxy::sizeDidChange w=%lf h=%lf id=%" PRIu64, this, layoutSize.width().toDouble(), layoutSize.height().toDouble(), m_id.toUInt64());

    m_layoutSize = layoutSize;

#if ENABLE(SPATIAL_PORTAL)
    updatePortalSceneLayerGeometry();
    updateAnchoredPortalChildTransforms();
#endif

    if (!isPresentedInline()) {
#if ENABLE(CONNECTED_VOLUMETRIC_SCENE)
        if (isPortalPresentedVolumetrically() && !m_trackedModels.isEmpty()) {
            m_transformNeedsUpdateAfterNextLayout = true;
            updateTransformAfterLayout();
        }
#endif
        return;
    }

    auto width = layoutSize.width().toDouble();
    auto height = layoutSize.height().toDouble();
    if (!m_transformNeedsUpdateAfterNextLayout && !m_trackedModels.isEmpty() && m_layer)
        m_transformNeedsUpdateAfterNextLayout = width != CGRectGetWidth([m_layer frame]) || height != CGRectGetHeight([m_layer frame]);
    [m_layer setFrame:CGRectMake(0, 0, width, height)];
}

void ModelProcessModelPlayerProxy::configureGraphicsLayer(WebCore::GraphicsLayer&, WebCore::ModelPlayerGraphicsLayerConfiguration&&)
{
}

std::optional<WebCore::LayerHostingContextIdentifier> ModelProcessModelPlayerProxy::layerHostingContextIdentifier()
{
    return WebCore::LayerHostingContextIdentifier(m_layerHostingContext->contextID());
}

void ModelProcessModelPlayerProxy::setEntityTransform(WebCore::NodeIdentifier nodeID, WebCore::TransformationMatrix transform)
{
#if ENABLE(SPATIAL_PORTAL)
    if (m_isSpatialPortal) {
        auto& tracked = ensureTrackedModel(nodeID);
        simd_float4x4 matrix = transform;
        if (simd_equal(tracked.childTransform, matrix))
            return;

        tracked.childTransform = matrix;

        if (RetainPtr entity = tracked.entity) {
            RESRT childSRT = childEntityTransformSRT(tracked);
            [entity setTransform:WKEntityTransform({ childSRT.scale, childSRT.rotation, childSRT.translation })];
            updateAnchoredPortalChildTransforms();
        }
        return;
    }
#endif

    RESRT newSRT = REMakeSRTFromMatrix(transform);
    m_transformSRT = modelLocalizedTransformSRT(newSRT);
    m_entityTransformSetByScript = true;

#if ENABLE(CONNECTED_VOLUMETRIC_SCENE)
    if (m_presentationMode == WebCore::ModelPresentationMode::Volumetric) {
        applyVolumetricPresentationTransform();
        return;
    }
#endif

    updateTransform();
}

void ModelProcessModelPlayerProxy::enterFullscreen()
{
}

bool ModelProcessModelPlayerProxy::supportsMouseInteraction()
{
    return false;
}

bool ModelProcessModelPlayerProxy::supportsDragging()
{
    return false;
}

void ModelProcessModelPlayerProxy::setInteractionEnabled(bool isInteractionEnabled)
{
}

void ModelProcessModelPlayerProxy::handleMouseDown(const WebCore::LayoutPoint&, MonotonicTime)
{
}

void ModelProcessModelPlayerProxy::handleMouseMove(const WebCore::LayoutPoint&, MonotonicTime)
{
}

void ModelProcessModelPlayerProxy::handleMouseUp(const WebCore::LayoutPoint&, MonotonicTime)
{
}

void ModelProcessModelPlayerProxy::getCamera(CompletionHandler<void(std::optional<WebCore::HTMLModelElementCamera>&&)>&& completionHandler)
{
    completionHandler(std::nullopt);
}

void ModelProcessModelPlayerProxy::setCamera(WebCore::HTMLModelElementCamera camera, CompletionHandler<void(bool success)>&& completionHandler)
{
    completionHandler(false);
}

void ModelProcessModelPlayerProxy::isPlayingAnimation(WebCore::NodeIdentifier, CompletionHandler<void(std::optional<bool>&&)>&& completionHandler)
{
    completionHandler(std::nullopt);
}

void ModelProcessModelPlayerProxy::setAnimationIsPlaying(WebCore::NodeIdentifier, bool isPlaying, CompletionHandler<void(bool success)>&& completionHandler)
{
    completionHandler(false);
}

void ModelProcessModelPlayerProxy::isLoopingAnimation(WebCore::NodeIdentifier, CompletionHandler<void(std::optional<bool>&&)>&& completionHandler)
{
    completionHandler(std::nullopt);
}

void ModelProcessModelPlayerProxy::setIsLoopingAnimation(WebCore::NodeIdentifier, bool isLooping, CompletionHandler<void(bool success)>&& completionHandler)
{
    completionHandler(false);
}

void ModelProcessModelPlayerProxy::animationDuration(WebCore::NodeIdentifier, CompletionHandler<void(std::optional<Seconds>&&)>&& completionHandler)
{
    completionHandler(std::nullopt);
}

void ModelProcessModelPlayerProxy::animationCurrentTime(WebCore::NodeIdentifier, CompletionHandler<void(std::optional<Seconds>&&)>&& completionHandler)
{
    completionHandler(std::nullopt);
}

void ModelProcessModelPlayerProxy::setAnimationCurrentTime(WebCore::NodeIdentifier, Seconds currentTime, CompletionHandler<void(bool success)>&& completionHandler)
{
    completionHandler(false);
}

WebCore::ModelPlayerAccessibilityChildren ModelProcessModelPlayerProxy::accessibilityChildren()
{
    return { };
}

void ModelProcessModelPlayerProxy::setAutoplay(WebCore::NodeIdentifier nodeID, bool autoplay)
{
    ensureTrackedModel(nodeID).autoplay = autoplay;
}

void ModelProcessModelPlayerProxy::setLoop(WebCore::NodeIdentifier nodeID, bool loop)
{
    auto& tracked = ensureTrackedModel(nodeID);
    tracked.loop = loop;

    if (RetainPtr entity = tracked.entity)
        [entity setLoop:loop];
}

void ModelProcessModelPlayerProxy::setPlaybackRate(WebCore::NodeIdentifier nodeID, double playbackRate, CompletionHandler<void(double effectivePlaybackRate)>&& completionHandler)
{
    auto& tracked = ensureTrackedModel(nodeID);
    tracked.playbackRate = playbackRate;

    RetainPtr entity = tracked.entity;
    if (!entity)
        return completionHandler(playbackRate);

    [entity setPlaybackRate:playbackRate];
    completionHandler([entity playbackRate]);
}

double ModelProcessModelPlayerProxy::duration(WebCore::NodeIdentifier nodeID) const
{
    RetainPtr entity = entityForNode(nodeID);
    return entity ? [entity duration] : 0;
}

bool ModelProcessModelPlayerProxy::paused(WebCore::NodeIdentifier nodeID) const
{
    RetainPtr entity = entityForNode(nodeID);
    return entity ? [entity paused] : true;
}

void ModelProcessModelPlayerProxy::setPaused(WebCore::NodeIdentifier nodeID, bool paused, CompletionHandler<void(bool succeeded)>&& completionHandler)
{
    RetainPtr entity = entityForNode(nodeID);
    if (!entity)
        return completionHandler(false);

    [entity setPaused:paused];
    completionHandler(paused == [entity paused]);
}

Seconds ModelProcessModelPlayerProxy::currentTime(WebCore::NodeIdentifier nodeID) const
{
    RetainPtr entity = entityForNode(nodeID);
    return entity ? Seconds([entity currentTime]) : 0_s;
}

void ModelProcessModelPlayerProxy::setCurrentTime(WebCore::NodeIdentifier nodeID, Seconds currentTime, CompletionHandler<void()>&& completionHandler)
{
    if (RetainPtr entity = entityForNode(nodeID))
        [entity setCurrentTime:currentTime.seconds()];

    completionHandler();
}

void ModelProcessModelPlayerProxy::setEnvironmentMapData(Ref<WebCore::SharedBuffer>&& data)
{
    ASSERT(data->size());
#if ENABLE(MODEL_ELEMENT_IMMERSIVE)
    m_persistedEnvironmentMapData = data.copyRef();
#endif
    m_environmentMapKind = EnvironmentMapKind::Custom;
    m_transientEnvironmentMapData = WTF::move(data);

    if (environmentMapTargetEntity())
        applyEnvironmentMapDataAndRelease([] { });
}

#if ENABLE(SPATIAL_PORTAL)

void ModelProcessModelPlayerProxy::disableEnvironmentMap()
{
    if (m_environmentMapKind == EnvironmentMapKind::None)
        return;

    m_environmentMapKind = EnvironmentMapKind::None;

    if (environmentMapTargetEntity())
        applyEnvironmentMapDataAndRelease([] { });
}

void ModelProcessModelPlayerProxy::enableSystemEnvironmentMap()
{
    if (m_environmentMapKind == EnvironmentMapKind::Default)
        return;

    m_environmentMapKind = EnvironmentMapKind::Default;
    m_transientEnvironmentMapData = nullptr;

    if (environmentMapTargetEntity())
        applyEnvironmentMapDataAndRelease([] { });
}

#endif // ENABLE(SPATIAL_PORTAL)

RetainPtr<WKRKEntity> ModelProcessModelPlayerProxy::environmentMapTargetEntity() const
{
#if ENABLE(SPATIAL_PORTAL)
    if (m_isSpatialPortal && m_containerEntityWrapper)
        return m_containerEntityWrapper;
#endif
    return m_modelRKEntity;
}

void ModelProcessModelPlayerProxy::beginStageModeTransform(const WebCore::TransformationMatrix& transform)
{
#if HAVE(CORE_RE)
    simd_float4x4 transformMatrix = simd_float4x4(transform);
    [m_stageModeInteractionDriver interactionDidBegin:transformMatrix];
#endif
}

void ModelProcessModelPlayerProxy::updateStageModeTransform(const WebCore::TransformationMatrix& transform)
{
#if HAVE(CORE_RE)
    simd_float4x4 transformMatrix = simd_float4x4(transform);
    [m_stageModeInteractionDriver interactionDidUpdate:transformMatrix];
#endif
}

void ModelProcessModelPlayerProxy::endStageModeInteraction()
{
#if HAVE(CORE_RE)
    [m_stageModeInteractionDriver interactionDidEnd];
#endif
}

void ModelProcessModelPlayerProxy::resetModelTransformAfterDrag()
{
    // FIXME: https://bugs.webkit.org/show_bug.cgi?id=291289
}

void ModelProcessModelPlayerProxy::stageModeInteractionDidUpdateModel()
{
#if HAVE(CORE_RE)
    if (stageModeInteractionInProgress())
        updateTransformSRT();
#endif
}

bool ModelProcessModelPlayerProxy::stageModeInteractionInProgress() const
{
#if HAVE(CORE_RE)
    return [m_stageModeInteractionDriver stageModeInteractionInProgress];
#else
    return false;
#endif
}

void ModelProcessModelPlayerProxy::animateModelToFitPortal(CompletionHandler<void(bool)>&& completionHandler)
{
    // FIXME: https://bugs.webkit.org/show_bug.cgi?id=291289
    completionHandler(true);
}

#if HAVE(MODEL_MEMORY_ATTRIBUTION)
static void setIBLAssetOwnership(const String& attributionTaskID, REAssetRef iblAsset)
{
    auto attributionIDString = makeUTF8CString(attributionTaskID);

    if (REPtr<REAssetRef> skyboxTexture = REIBLAssetGetSkyboxTexture(iblAsset)) {
        RELEASE_LOG_DEBUG(ModelElement, "Attributing skyboxTexture to task ID: %s", attributionIDString);
        REAssetSetMemoryAttributionTarget(skyboxTexture.get(), attributionIDString.legacyCStringPointer());
    }
    if (REPtr<REAssetRef> diffuseTexture = REIBLAssetGetDiffuseTexture(iblAsset)) {
        RELEASE_LOG_DEBUG(ModelElement, "Attributing diffuseTexture to task ID: %s", attributionIDString);
        REAssetSetMemoryAttributionTarget(diffuseTexture.get(), attributionIDString.legacyCStringPointer());
    }
    if (REPtr<REAssetRef> specularTexture = REIBLAssetGetSpecularTexture(iblAsset)) {
        RELEASE_LOG_DEBUG(ModelElement, "Attributing specularTexture to task ID: %s", attributionIDString);
        REAssetSetMemoryAttributionTarget(specularTexture.get(), attributionIDString.legacyCStringPointer());
    }
}
#endif

void ModelProcessModelPlayerProxy::applyEnvironmentMapDataAndRelease(CompletionHandler<void()>&& completion)
{
    RefPtr data = std::exchange(m_transientEnvironmentMapData, nullptr);

    switch (m_environmentMapKind) {
    case EnvironmentMapKind::None:
        removeIBL();
        completion();
        return;

    case EnvironmentMapKind::Default:
        applyDefaultIBL();
        completion();
        return;

    case EnvironmentMapKind::Custom:
        if (!data) {
#if ENABLE(SPATIAL_PORTAL)
            if (m_isSpatialPortal) {
                completion();
                return;
            }
#endif
            applyDefaultIBL();
            completion();
            return;
        }

        {
            RetainPtr entity = environmentMapTargetEntity();
            RetainPtr nsData = data->createNSData();
            [entity applyIBLData:nsData.get() attributionHandler:makeBlockPtr([weakThis = ThreadSafeWeakPtr { *this }](REAssetRef coreEnvironmentResourceAsset) {
                RefPtr protectedThis = weakThis.get();
                if (!protectedThis || !protectedThis->m_attributionTaskID || !coreEnvironmentResourceAsset)
                    return;

#if HAVE(MODEL_MEMORY_ATTRIBUTION)
                setIBLAssetOwnership(*(protectedThis->m_attributionTaskID), coreEnvironmentResourceAsset);
#endif
            }).get() withCompletion:makeBlockPtr([weakThis = ThreadSafeWeakPtr { *this }, completion = WTF::move(completion)](BOOL succeeded) mutable {
                completion();
                RefPtr protectedThis = weakThis.get();
                if (!protectedThis)
                    return;

                if (!succeeded)
                    protectedThis->applyDefaultIBL();

                protectedThis->send(Messages::ModelProcessModelPlayer::DidFinishEnvironmentMapLoading(succeeded));
            }).get()];
        }
        return;
    }
}

void ModelProcessModelPlayerProxy::setHasPortal(bool hasPortal)
{
    if (m_hasPortal == hasPortal)
        return;

    m_hasPortal = hasPortal;

    computeTransform(true);
    updateTransform();
}

#if ENABLE(SPATIAL_PORTAL)

void ModelProcessModelPlayerProxy::setPortalTransform(const WebCore::UsedPortalTransform& portalTransform)
{
    m_isSpatialPortal = true;

    if (m_portalTransform == portalTransform)
        return;

    m_portalTransform = portalTransform;

    computeTransform(effectiveStageModeOperation() == WebCore::StageModeOperation::None);
    updateTransform();
    updatePortalSceneLayerGeometry();
}

void ModelProcessModelPlayerProxy::setPortalAction(WebCore::PortalActionKind kind)
{
    if (m_portalAction == kind)
        return;

    m_portalAction = kind;

    if (m_portalAction == WebCore::PortalActionKind::None) {
        computeTransform(true);
        updateTransform();
    }

    updateForCurrentStageMode();
}

static bool isFinite(const WebCore::TransformationMatrix& matrix)
{
    return std::isfinite(matrix.m11()) && std::isfinite(matrix.m12()) && std::isfinite(matrix.m13()) && std::isfinite(matrix.m14())
        && std::isfinite(matrix.m21()) && std::isfinite(matrix.m22()) && std::isfinite(matrix.m23()) && std::isfinite(matrix.m24())
        && std::isfinite(matrix.m31()) && std::isfinite(matrix.m32()) && std::isfinite(matrix.m33()) && std::isfinite(matrix.m34())
        && std::isfinite(matrix.m41()) && std::isfinite(matrix.m42()) && std::isfinite(matrix.m43()) && std::isfinite(matrix.m44());
}

static bool isValidHostedLayer(const WebCore::PortalHostedLayer& layer)
{
    auto& rect = layer.quadRectInChildSpace;
    if (!(std::isfinite(rect.x()) && std::isfinite(rect.y()) && std::isfinite(rect.width()) && std::isfinite(rect.height()) && !rect.isEmpty()
        && std::isfinite(layer.childOriginInPortal.x()) && std::isfinite(layer.childOriginInPortal.y()) && isFinite(layer.transform)))
        return false;

#if ENABLE(VIDEO)
    if (layer.kind == WebCore::PortalHostedLayerKind::Video) {
        if (!layer.videoLayerHostingContextID)
            return false;
    } else if (layer.videoLayerHostingContextID)
        return false;
#endif

    return true;
}

static RetainPtr<CALayer> makePortalSceneLayer()
{
    RetainPtr layer = adoptNS([[CALayer alloc] init]);
    [layer setName:@"WebKit:PortalHostedLayer"];
    [layer setDelegate:[WebActionDisablingCALayerDelegate shared]];
    // The transform maps the layer's top left corner, so it is positioned entirely by the transform.
    [layer setAnchorPoint:CGPointZero];
    [layer setPosition:CGPointZero];
    // Hidden until the child it belongs to can be shown whole.
    [layer setHidden:YES];

    // A separated layer is drawn by RealityKit, in the scene of the portal, where it intersects the models. It has no
    // collider, so input lands on the portal, and WebCore hit tests through the projection of the scene.
    [layer setSeparatedState:kCALayerSeparatedStateSeparated];
    [layer setValue:@0 forKeyPath:@"separatedOptions.separatedThickness"];
    [layer setValue:@YES forKeyPath:@"separatedOptions.updates.transform"];
    [layer setValue:@YES forKeyPath:@"separatedOptions.updates.mesh"];
    [layer setValue:@YES forKeyPath:@"separatedOptions.updates.material"];
    [layer setValue:@YES forKeyPath:@"separatedOptions.updates.texture"];
    return layer;
}

#if ENABLE(GAZE_GLOW_FOR_INTERACTION_REGIONS)
void ModelProcessModelPlayerProxy::updateInteractionRegionsHost(PortalSceneLayer& sceneLayer)
{
    auto contextID = sceneLayer.hostedLayer.kind == WebCore::PortalHostedLayerKind::Content ? m_portalInteractionRegionContexts.getOptional(sceneLayer.hostedLayer.nodeID) : std::nullopt;
    if (RetainPtr host = sceneLayer.interactionRegionsHost; host && (!contextID || [host contextId] != *contextID)) {
        [host removeFromSuperlayer];
        sceneLayer.interactionRegionsHost = nil;
    }

    if (!contextID || sceneLayer.interactionRegionsHost)
        return;

    RetainPtr host = checked_objc_cast<CALayerHost>(LayerHostingContext::createPlatformLayerForHostingContext(*contextID));
    [host setName:@"InteractionRegions Host"];
    [host setDelegate:[WebActionDisablingCALayerDelegate shared]];
    [host setAnchorPoint:CGPointZero];
    [host setPosition:CGPointZero];
    [sceneLayer.layer addSublayer:host.get()];
    sceneLayer.interactionRegionsHost = WTF::move(host);
}
#endif

static bool isValidSelectionRect(const WebCore::FloatRect& rect)
{
    return std::isfinite(rect.x()) && std::isfinite(rect.y()) && std::isfinite(rect.width()) && std::isfinite(rect.height()) && !rect.isEmpty();
}

static CALayer *findPortalSelectionOverlayLayer(CALayer *sceneLayer)
{
    for (CALayer *sublayer in [sceneLayer sublayers]) {
        if ([[sublayer name] isEqualToString:@"WebKit:PortalSelectionOverlay"])
            return sublayer;
    }
    return nil;
}

#if HAVE(CORE_RE)
static REEntityRef entityForCALayer(CALayer *layer)
{
    REPtr<REComponentRef> clientComponent = layer ? RECALayerGetCALayerClientComponent(layer) : nullptr;
    return clientComponent ? REComponentGetEntity(clientComponent.get()) : nullptr;
}

static void setEntityNameForCALayer(CALayer *layer, ASCIILiteral name)
{
    REEntityRef entity = entityForCALayer(layer);
    if (entity && !equalSpans(unsafeSpan(REEntityGetName(entity)), name.span()))
        REEntitySetName(entity, name.characters());
}
#endif

void ModelProcessModelPlayerProxy::PortalSceneLayerContentsDeleter::operator()(WebCore::IOSurface* surface) const
{
    IOSurfaceDecrementUseCount(surface->surface());
    delete surface;
}

void ModelProcessModelPlayerProxy::setPortalHostedLayers(Vector<WebCore::PortalHostedLayer>&& hostedLayers)
{
    MESSAGE_CHECK_BASE(hostedLayers.size() <= WebCore::maximumPortalHostedLayers, m_webProcessConnection.get());

    if (!m_layer)
        return;

    if (!m_portalSceneLayerContainer && !hostedLayers.isEmpty()) {
        m_portalSceneLayerContainer = adoptNS([[CALayer alloc] init]);
        [m_portalSceneLayerContainer setName:@"WebKit:PortalHostedLayerContainer"];
        [m_portalSceneLayerContainer setDelegate:[WebActionDisablingCALayerDelegate shared]];
        [m_portalSceneLayerContainer setAnchorPoint:CGPointZero];
        [m_portalSceneLayerContainer setSeparatedState:kCALayerSeparatedStateTracked];
        [m_layer addSublayer:m_portalSceneLayerContainer.get()];
    }

#if HAVE(CORE_RE)
    // The model process only draws its layers in the portal scene once it has a root entity for them, which a portal
    // without models has to create here.
    if (!hostedLayers.isEmpty() && !m_hostingEntity) {
        WKREEngine::singleton().runWithSharedScene([weakThis = ThreadSafeWeakPtr { *this }](RESceneRef scene) {
            RefPtr protectedThis = weakThis;
            if (!protectedThis || protectedThis->m_hostingEntity)
                return;

            protectedThis->m_scene = scene;
            protectedThis->ensurePortalEntityHierarchy();
            protectedThis->updateDisplayedPortalChildren();
        });
    }
#endif

    Vector<PortalSceneLayer> sceneLayers;
    sceneLayers.reserveInitialCapacity(hostedLayers.size());
    for (auto& hostedLayer : hostedLayers) {
        // A layer that can't be placed is never drawn, which keeps the child it belongs to flat.
        if (!isValidHostedLayer(hostedLayer)) {
            sceneLayers.append({ hostedLayer, nullptr, nullptr, nullptr });
            continue;
        }

        // A layer the scene already draws keeps its contents until the next ones arrive.
        auto* existingSceneLayer = portalSceneLayer(hostedLayer.nodeID, hostedLayer.kind);
        bool isNewSceneLayer = !existingSceneLayer;
        auto sceneLayer = isNewSceneLayer ? PortalSceneLayer { hostedLayer, makePortalSceneLayer(), nullptr, nullptr } : WTF::move(*existingSceneLayer);
#if ENABLE(GAZE_GLOW_FOR_INTERACTION_REGIONS)
        if (isNewSceneLayer)
            updateInteractionRegionsHost(sceneLayer);
#endif
#if ENABLE(VIDEO)
        if (hostedLayer.kind == WebCore::PortalHostedLayerKind::Video && hostedLayer.videoLayerHostingContextID) {
            if (!sceneLayer.videoHostLayer || sceneLayer.hostedLayer.videoLayerHostingContextID != hostedLayer.videoLayerHostingContextID) {
                [sceneLayer.videoHostLayer removeFromSuperlayer];
                sceneLayer.videoHostLayer = nullptr;
                if (RetainPtr hostLayer = LayerHostingContext::createPlatformLayerForHostingContext(static_cast<LayerHostingContextID>(hostedLayer.videoLayerHostingContextID->toUInt64()))) {
                    [hostLayer setName:@"WebKit:PortalHostedVideoLayer"];
                    [hostLayer setDelegate:[WebActionDisablingCALayerDelegate shared]];
                    [hostLayer setAnchorPoint:CGPointZero];
                    [hostLayer setPosition:CGPointZero];
                    [sceneLayer.layer addSublayer:hostLayer.get()];
                    sceneLayer.videoHostLayer = WTF::move(hostLayer);
                }
            }
        } else if (sceneLayer.videoHostLayer) {
            [sceneLayer.videoHostLayer removeFromSuperlayer];
            sceneLayer.videoHostLayer = nullptr;
        }
#endif
        sceneLayer.hostedLayer = hostedLayer;

        [sceneLayer.layer setContentsOpaque:hostedLayer.isOpaque];
        if (hostedLayer.cornerRadius > 0 && std::isfinite(hostedLayer.cornerRadius)) {
            [sceneLayer.layer setCornerRadius:hostedLayer.cornerRadius];
            [sceneLayer.layer setMasksToBounds:YES];
        } else {
            [sceneLayer.layer setCornerRadius:0];
            [sceneLayer.layer setMasksToBounds:NO];
        }
        sceneLayers.append(WTF::move(sceneLayer));
    }

    m_portalSceneLayers = WTF::move(sceneLayers);

    updatePortalSelectionOverlayLayers();
    updatePortalChildAnchoring();
    updateDisplayedPortalChildren();
}

void ModelProcessModelPlayerProxy::setPortalInteractionRegionContexts(Vector<std::pair<WebCore::NodeIdentifier, LayerHostingContextID>>&& contexts)
{
    MESSAGE_CHECK_BASE(contexts.size() <= WebCore::maximumPortalHostedLayers, m_webProcessConnection.get());

#if ENABLE(GAZE_GLOW_FOR_INTERACTION_REGIONS)
    m_portalInteractionRegionContexts.clear();
    for (auto& [nodeID, contextID] : contexts) {
        if (contextID)
            m_portalInteractionRegionContexts.set(nodeID, contextID);
    }

    for (auto& sceneLayer : m_portalSceneLayers) {
        if (sceneLayer.layer)
            updateInteractionRegionsHost(sceneLayer);
    }
#endif
}

auto ModelProcessModelPlayerProxy::portalSceneLayer(WebCore::NodeIdentifier nodeID, WebCore::PortalHostedLayerKind kind) -> PortalSceneLayer*
{
    auto index = m_portalSceneLayers.findIf([&](auto& sceneLayer) {
        return sceneLayer.layer && sceneLayer.hostedLayer.nodeID == nodeID && sceneLayer.hostedLayer.kind == kind;
    });
    return index == notFound ? nullptr : &m_portalSceneLayers[index];
}

void ModelProcessModelPlayerProxy::updatePortalHostedLayerContents(WebCore::NodeIdentifier nodeID, WebCore::PortalHostedLayerKind kind, RemoteRenderingBackendIdentifier renderingBackendID, ImageBufferSetIdentifier bufferSetID, WTF::UUID externalReadToken, CompletionHandler<void(bool)>&& completionHandler)
{
#if ENABLE(GPU_PROCESS) && HAVE(IOSURFACE)
    auto* currentSceneLayer = portalSceneLayer(nodeID, kind);
    if (!currentSceneLayer)
        return completionHandler(false);

    RefPtr manager = m_manager;
    RefPtr webProcessConnection = manager ? manager->modelConnectionToWebProcess() : nullptr;
    if (!webProcessConnection)
        return completionHandler(false);

    RefPtr gpuConnection = webProcessConnection->ensureGPUProcessConnection();
    if (!gpuConnection)
        return completionHandler(false);

    auto gpuConnectionID = gpuConnection->uniqueID();
    std::optional<uint64_t> alreadyMappedBuffer;
    if (currentSceneLayer->contents && currentSceneLayer->gpuConnectionID == gpuConnectionID && currentSceneLayer->bufferSetID == bufferSetID && currentSceneLayer->bufferIdentifier)
        alreadyMappedBuffer = currentSceneLayer->bufferIdentifier;

    gpuConnection->sendWithAsyncReply(Messages::GPUConnectionToModelProcess::FrontBufferForExternalRead(renderingBackendID, bufferSetID, externalReadToken, alreadyMappedBuffer), [weakThis = ThreadSafeWeakPtr { *this }, nodeID, kind, gpuConnectionID, bufferSetID, completionHandler = WTF::move(completionHandler)](std::optional<MachSendRight>&& sendRight, uint64_t bufferIdentifier, bool isBusy) mutable {
        RefPtr protectedThis = weakThis;
        if (!protectedThis || isBusy || !bufferIdentifier)
            return completionHandler(false);

        auto* sceneLayer = protectedThis->portalSceneLayer(nodeID, kind);
        if (!sceneLayer)
            return completionHandler(false);

        if (!sendRight) {
            // The GPU process omits the send right when the front buffer is the one already mapped here.
            return completionHandler(sceneLayer->contents && sceneLayer->gpuConnectionID == gpuConnectionID && sceneLayer->bufferSetID == bufferSetID && sceneLayer->bufferIdentifier == bufferIdentifier);
        }

        auto surface = WebCore::IOSurface::createFromSendRight(WTF::move(*sendRight));
        if (!surface || surface->size().isEmpty())
            return completionHandler(false);

        // The GPU process doesn't paint a buffer while it is in use, so the one the layer shows is still current.
        if (sceneLayer->contents && sceneLayer->contents->surfaceID() == surface->surfaceID()) {
            sceneLayer->gpuConnectionID = gpuConnectionID;
            sceneLayer->bufferSetID = bufferSetID;
            sceneLayer->bufferIdentifier = bufferIdentifier;
            return completionHandler(true);
        }

        // Put the new front buffer in use before the previous one leaves it, so that the GPU process always paints its next
        // frames into a buffer the scene doesn't show.
        IOSurfaceIncrementUseCount(surface->surface());

        RetainPtr layer = sceneLayer->layer;
        [layer setContents:surface->asCAIOSurfaceLayerContents().get()];

        // The layer may have shown this surface before it was painted again, so all of it is new. The rect is in the
        // surface's pixels, not in the layer's points.
        if ([CALayer instancesRespondToSelector:@selector(setContentsDirtyRect:)]) {
            auto size = surface->size();
            [layer setContentsDirtyRect:CGRectMake(0, 0, size.width(), size.height())];
        }

        sceneLayer->contents = std::unique_ptr<WebCore::IOSurface, PortalSceneLayerContentsDeleter> { surface.release() };
        sceneLayer->gpuConnectionID = gpuConnectionID;
        sceneLayer->bufferSetID = bufferSetID;
        sceneLayer->bufferIdentifier = bufferIdentifier;
        protectedThis->updateDisplayedPortalChildren();
        completionHandler(true);
    }, 0);
#else
    UNUSED_PARAM(nodeID);
    UNUSED_PARAM(kind);
    UNUSED_PARAM(renderingBackendID);
    UNUSED_PARAM(bufferSetID);
    UNUSED_PARAM(externalReadToken);
    completionHandler(false);
#endif
}

void ModelProcessModelPlayerProxy::setPortalHostedLayerSelections(Vector<WebCore::PortalHostedLayerSelection>&& selections)
{
    MESSAGE_CHECK_BASE(selections.size() <= WebCore::maximumPortalHostedLayers, m_webProcessConnection.get());
    for (const auto& selection : selections)
        MESSAGE_CHECK_BASE(selection.highlightRects.size() <= maximumSelectionHighlightRects, m_webProcessConnection.get());

    m_portalLayerSelections.clear();
    for (auto& selection : selections) {
        if (!selection.isEmpty())
            m_portalLayerSelections.set(selection.nodeID, WTF::move(selection));
    }

    updatePortalSelectionOverlayLayers();
}

void ModelProcessModelPlayerProxy::updatePortalSelectionOverlayLayers()
{
    static constexpr float grabberKnobDiameter = 9.0f;
    static constexpr float grabberKnobRadius = grabberKnobDiameter / 2.0f;
    static constexpr float grabberStemWidth = 2.0f;
    static constexpr float selectionHighlightAlphaComponent = 0.2f;

    for (auto& sceneLayer : m_portalSceneLayers) {
        RetainPtr parentLayer = sceneLayer.layer;
        if (!parentLayer)
            continue;

        RetainPtr<CALayer> overlay = findPortalSelectionOverlayLayer(parentLayer.get());
        if (sceneLayer.hostedLayer.kind != WebCore::PortalHostedLayerKind::Content) {
            [overlay removeFromSuperlayer];
            continue;
        }
        auto it = m_portalLayerSelections.find(sceneLayer.hostedLayer.nodeID);
        if (it == m_portalLayerSelections.end() || it->value.isEmpty() || !it->value.tintColor.isValid()) {
            [overlay removeFromSuperlayer];
            continue;
        }

        const auto& selection = it->value;
        WebCore::FloatRect overlayBounds;
        for (const auto& rect : selection.highlightRects) {
            if (isValidSelectionRect(rect))
                overlayBounds.unite(rect);
        }
        if (selection.caretRect && isValidSelectionRect(*selection.caretRect))
            overlayBounds.unite(*selection.caretRect);

        auto uniteGrabberBounds = [&](const std::optional<WebCore::FloatRect>& caretRect, bool knobAtTop) {
            if (!caretRect || !isValidSelectionRect(*caretRect))
                return;
            WebCore::FloatRect stemRect(caretRect->center().x() - grabberStemWidth / 2.0f, caretRect->y(), grabberStemWidth, caretRect->height());
            float knobY = knobAtTop ? (caretRect->y() - grabberKnobDiameter) : caretRect->maxY();
            WebCore::FloatRect knobRect(caretRect->center().x() - grabberKnobRadius, knobY, grabberKnobDiameter, grabberKnobDiameter);
            overlayBounds.unite(stemRect);
            overlayBounds.unite(knobRect);
        };
        uniteGrabberBounds(selection.startGrabberCaretRect, true);
        uniteGrabberBounds(selection.endGrabberCaretRect, false);

        if (overlayBounds.isEmpty()) {
            [overlay removeFromSuperlayer];
            continue;
        }
        overlayBounds.inflate(2.0f);

        if (!overlay) {
            overlay = adoptNS([[CALayer alloc] init]);
            [overlay setName:@"WebKit:PortalSelectionOverlay"];
            [overlay setDelegate:[WebActionDisablingCALayerDelegate shared]];
            [overlay setAnchorPoint:CGPointZero];
            [overlay setZPosition:0.5];
            [overlay setSeparatedState:kCALayerSeparatedStateSeparated];
            [overlay setValue:@0 forKeyPath:@"separatedOptions.separatedThickness"];
            [overlay setValue:@YES forKeyPath:@"separatedOptions.updates.transform"];
            [overlay setValue:@YES forKeyPath:@"separatedOptions.updates.mesh"];
            [overlay setValue:@YES forKeyPath:@"separatedOptions.updates.material"];
            [overlay setValue:@YES forKeyPath:@"separatedOptions.updates.texture"];
            [parentLayer addSublayer:overlay.get()];
        }

        [overlay setPosition:CGPointMake(overlayBounds.x(), overlayBounds.y())];
        [overlay setBounds:CGRectMake(0, 0, overlayBounds.width(), overlayBounds.height())];

        auto toOverlayRect = [&](WebCore::FloatRect rect) -> CGRect {
            rect.move(-overlayBounds.x(), -overlayBounds.y());
            return rect;
        };

        Vector<RetainPtr<CALayer>> existingHighlights;
        RetainPtr<CALayer> existingCaret;
        RetainPtr<CALayer> existingStartStem;
        RetainPtr<CALayer> existingStartKnob;
        RetainPtr<CALayer> existingEndStem;
        RetainPtr<CALayer> existingEndKnob;
        for (CALayer *existingSublayer in [overlay sublayers]) {
            NSString *name = [existingSublayer name];
            if ([name isEqualToString:@"WebKit:PortalSelectionHighlight"])
                existingHighlights.append(existingSublayer);
            else if ([name isEqualToString:@"WebKit:PortalSelectionCaret"])
                existingCaret = existingSublayer;
            else if ([name isEqualToString:@"WebKit:PortalSelectionStartGrabberStem"])
                existingStartStem = existingSublayer;
            else if ([name isEqualToString:@"WebKit:PortalSelectionStartGrabberKnob"])
                existingStartKnob = existingSublayer;
            else if ([name isEqualToString:@"WebKit:PortalSelectionEndGrabberStem"])
                existingEndStem = existingSublayer;
            else if ([name isEqualToString:@"WebKit:PortalSelectionEndGrabberKnob"])
                existingEndKnob = existingSublayer;
        }

        auto solidColor = WebCore::cachedCGColor(selection.tintColor);
        auto highlightColor = WebCore::cachedCGColor(selection.tintColor.colorWithAlphaMultipliedBy(selectionHighlightAlphaComponent));
        RetainPtr sublayers = adoptNS([[NSMutableArray alloc] init]);

        size_t highlightIndex = 0;
        for (const auto& rect : selection.highlightRects) {
            if (!isValidSelectionRect(rect))
                continue;
            RetainPtr<CALayer> highlight;
            if (highlightIndex < existingHighlights.size())
                highlight = existingHighlights[highlightIndex++];
            else {
                highlight = adoptNS([[CALayer alloc] init]);
                [highlight setName:@"WebKit:PortalSelectionHighlight"];
                [highlight setDelegate:[WebActionDisablingCALayerDelegate shared]];
                [highlight setCornerRadius:3.0];
                [highlight setCornerCurve:kCACornerCurveContinuous];
            }
            [highlight setFrame:toOverlayRect(rect)];
            [highlight setBackgroundColor:highlightColor.get()];
            [sublayers addObject:highlight.get()];
        }

        if (selection.caretRect && isValidSelectionRect(*selection.caretRect)) {
            RetainPtr caret = existingCaret;
            CGRect targetFrame = toOverlayRect(*selection.caretRect);
            bool needsBlinkAnimation = !caret || ![caret animationForKey:@"caretBlink"] || !CGRectEqualToRect([caret frame], targetFrame);
            if (!caret) {
                caret = adoptNS([[CALayer alloc] init]);
                [caret setName:@"WebKit:PortalSelectionCaret"];
                [caret setDelegate:[WebActionDisablingCALayerDelegate shared]];
                [caret setCornerRadius:1.0];
            }
            [caret setFrame:targetFrame];
            [caret setBackgroundColor:solidColor.get()];

            if (needsBlinkAnimation) {
                RetainPtr blink = [CAKeyframeAnimation animationWithKeyPath:@"opacity"];
                [blink setValues:@[ @1.0, @1.0, @0.0, @0.0, @1.0 ]];
                [blink setKeyTimes:@[ @0.0, @0.5, @0.55, @0.95, @1.0 ]];
                [blink setDuration:1.0];
                [blink setRepeatCount:HUGE_VALF];
                [caret addAnimation:blink.get() forKey:@"caretBlink"];
            }
            [sublayers addObject:caret.get()];
        }

        auto appendGrabber = [&](const std::optional<WebCore::FloatRect>& caretRect, bool knobAtTop, RetainPtr<CALayer>& existingStem, RetainPtr<CALayer>& existingKnob, NSString *stemName, NSString *knobName) {
            if (!caretRect || !isValidSelectionRect(*caretRect))
                return;
            WebCore::FloatRect stemRect(caretRect->center().x() - grabberStemWidth / 2.0f, caretRect->y(), grabberStemWidth, caretRect->height());
            RetainPtr stem = existingStem;
            if (!stem) {
                stem = adoptNS([[CALayer alloc] init]);
                [stem setName:stemName];
                [stem setDelegate:[WebActionDisablingCALayerDelegate shared]];
                [stem setCornerRadius:1.0];
            }
            [stem setFrame:toOverlayRect(stemRect)];
            [stem setBackgroundColor:solidColor.get()];
            [sublayers addObject:stem.get()];

            float knobY = knobAtTop ? (caretRect->y() - grabberKnobDiameter) : caretRect->maxY();
            WebCore::FloatRect knobRect(caretRect->center().x() - grabberKnobRadius, knobY, grabberKnobDiameter, grabberKnobDiameter);
            RetainPtr knob = existingKnob;
            if (!knob) {
                knob = adoptNS([[CALayer alloc] init]);
                [knob setName:knobName];
                [knob setDelegate:[WebActionDisablingCALayerDelegate shared]];
                [knob setCornerRadius:grabberKnobRadius];
            }
            [knob setFrame:toOverlayRect(knobRect)];
            [knob setBackgroundColor:solidColor.get()];
            [sublayers addObject:knob.get()];
        };
        appendGrabber(selection.startGrabberCaretRect, true, existingStartStem, existingStartKnob, @"WebKit:PortalSelectionStartGrabberStem", @"WebKit:PortalSelectionStartGrabberKnob");
        appendGrabber(selection.endGrabberCaretRect, false, existingEndStem, existingEndKnob, @"WebKit:PortalSelectionEndGrabberStem", @"WebKit:PortalSelectionEndGrabberKnob");

        if (![[overlay sublayers] isEqualToArray:sublayers.get()])
            [overlay setSublayers:sublayers.get()];
#if HAVE(CORE_RE)
        setEntityNameForCALayer(overlay.get(), "WebKit:PortalSelectionOverlay"_s);
#endif
    }
}

void ModelProcessModelPlayerProxy::updatePortalSceneLayerGeometry()
{
    if (m_portalSceneLayers.isEmpty())
        return;

    float width = m_layoutSize.width().toFloat();
    float height = m_layoutSize.height().toFloat();
    [m_portalSceneLayerContainer setBounds:CGRectMake(0, 0, width, height)];
    CGPoint containerPosition = CGPointZero;
#if ENABLE(CONNECTED_VOLUMETRIC_SCENE)
    if (isPortalPresentedVolumetrically())
        containerPosition = CGPointMake(-width / 2, -height / 2);
#endif
    [m_portalSceneLayerContainer setPosition:containerPosition];

    WebCore::TransformationMatrix sceneTransform { simd_matrix4x4(m_transformSRT.rotation) };
    sceneTransform.multiply(m_portalTransform.transformAfterAuto);

    WebCore::TransformationMatrix portalToLayer;
    portalToLayer.translate(width / 2, height / 2);
    portalToLayer.scaleNonUniform(1, -1);
    portalToLayer.multiply(sceneTransform);
    portalToLayer.scaleNonUniform(1, -1);
    portalToLayer.translate(-width / 2, -height / 2);

    for (auto& sceneLayer : m_portalSceneLayers) {
        if (!sceneLayer.layer)
            continue;

        auto& hostedLayer = sceneLayer.hostedLayer;
        auto quadRect = hostedLayer.quadRectInChildSpace;

        WebCore::TransformationMatrix transform;
        auto anchoredChild = m_anchoredPortalChildren.find(hostedLayer.rootNodeID);
        if (anchoredChild != m_anchoredPortalChildren.end() && anchoredChild->value.isAttached)
            transform.translate(-hostedLayer.childSize.width() / 2, -hostedLayer.childSize.height() / 2);
        else {
            transform = portalToLayer;
            transform.translate(hostedLayer.childOriginInPortal.x(), hostedLayer.childOriginInPortal.y());
        }
        transform.multiply(hostedLayer.transform);
        transform.translate(quadRect.x(), quadRect.y());

        RetainPtr layer = sceneLayer.layer;
        [layer setBounds:CGRectMake(0, 0, quadRect.width(), quadRect.height())];
        [layer setTransform:transform];
        if (RetainPtr videoHostLayer = sceneLayer.videoHostLayer)
            [videoHostLayer setBounds:CGRectMake(0, 0, quadRect.width(), quadRect.height())];
    }
}

void ModelProcessModelPlayerProxy::updateDisplayedPortalChildren()
{
    Vector<WebCore::NodeIdentifier> displayedRoots;
#if HAVE(CORE_RE)
    // Hosted layers are only drawn in the portal scene once the layer of the model has its root entity.
    bool canDisplay = !!m_hostingEntity;
#else
    bool canDisplay = false;
#endif
    if (canDisplay) {
        // A child is shown when every one of its layers has contents, so that it never appears in pieces.
        Vector<WebCore::NodeIdentifier> incompleteRoots;
        for (auto& sceneLayer : m_portalSceneLayers) {
            auto rootNodeID = sceneLayer.hostedLayer.rootNodeID;
            bool hasContents = sceneLayer.contents || sceneLayer.videoHostLayer;
            auto& roots = hasContents ? displayedRoots : incompleteRoots;
            if (!roots.contains(rootNodeID))
                roots.append(rootNodeID);
        }
        displayedRoots.removeAllMatching([&](auto rootNodeID) {
            return incompleteRoots.contains(rootNodeID);
        });
    }

    for (auto& sceneLayer : m_portalSceneLayers)
        [sceneLayer.layer setHidden:!displayedRoots.contains(sceneLayer.hostedLayer.rootNodeID)];

    if (displayedRoots == m_displayedPortalChildren)
        return;

    m_displayedPortalChildren = displayedRoots;
    send(Messages::ModelProcessModelPlayer::DidUpdateDisplayedPortalChildren(WTF::move(displayedRoots)));
}

static RetainPtr<CALayer> makeAnchoredPortalChildGroupLayer()
{
    RetainPtr layer = adoptNS([[CALayer alloc] init]);
    [layer setName:@"WebKit:PortalAnchoredChild"];
    [layer setDelegate:[WebActionDisablingCALayerDelegate shared]];
    [layer setAnchorPoint:CGPointZero];
    [layer setBounds:CGRectZero];
    [layer setPosition:CGPointZero];
    [layer setValue:@NO forKeyPath:@"separatedOptions.updates.transform"];
    [layer setSeparatedState:kCALayerSeparatedStateTracked];
    return layer;
}

void ModelProcessModelPlayerProxy::setPromotedChildAnchor(WebCore::NodeIdentifier rootNodeID, std::optional<WebCore::NodeIdentifier> anchorNode, const String& placement)
{
    MESSAGE_CHECK_BASE(m_anchoredPortalChildren.size() < WebCore::maximumPortalHostedLayers || m_anchoredPortalChildren.contains(rootNodeID), m_webProcessConnection.get());

    if (!anchorNode && !m_anchoredPortalChildren.contains(rootNodeID))
        return;

    auto& child = m_anchoredPortalChildren.add(rootNodeID, AnchoredPortalChild { }).iterator->value;
    if (child.anchorNode == anchorNode && child.placement == placement)
        return;

    child.anchorNode = anchorNode;
    child.placement = placement;
    child.isAttached = false;

    updatePortalChildAnchoring();
}

void ModelProcessModelPlayerProxy::updatePortalChildAnchoring()
{
#if HAVE(CORE_RE)
    for (auto& [rootNodeID, child] : m_anchoredPortalChildren) {
        auto* anchor = child.anchorNode ? trackedModel(*child.anchorNode) : nullptr;
        RetainPtr anchorEntity = anchor ? anchor->entity : nil;
        bool hasLayers = m_portalSceneLayers.containsIf([&](auto& sceneLayer) {
            return sceneLayer.layer && sceneLayer.hostedLayer.rootNodeID == rootNodeID;
        });

        if (!anchorEntity || !hasLayers || !m_portalSceneLayerContainer) {
            [child.groupLayer removeFromSuperlayer];
            child.groupLayer = nil;
            child.groupEntity = nil;
            child.placementEntity = nil;
            child.isAttached = false;
            continue;
        }

        if (!child.groupLayer) {
            child.groupLayer = makeAnchoredPortalChildGroupLayer();
            [m_portalSceneLayerContainer addSublayer:child.groupLayer.get()];
        }

        if (!child.groupEntity) {
            REEntityRef entity = entityForCALayer(child.groupLayer.get());
            if (!entity) {
                child.isAttached = false;
                continue;
            }
            REEntitySetName(entity, "WebKit:PortalAnchoredChild");
            child.groupEntity = adoptNS([allocWKRKEntityInstance() initWithCoreEntity:entity]);
        }

        REEntityRef placementEntity = [anchorEntity coreEntity];
        if (!child.placement.isEmpty()) {
            auto placementName = makeUTF8CString(child.placement);
            if (REEntityRef namedEntity = REEntityFindInHierarchyByName(placementEntity, placementName.legacyCStringPointer()))
                placementEntity = namedEntity;
            else if (!child.isAttached)
                RELEASE_LOG_ERROR(ModelElement, "%p - ModelProcessModelPlayerProxy::updatePortalChildAnchoring: the anchor's asset has no entity named '%s', anchoring to its root instead. nodeID=%" PRIu64, this, placementName.legacyCStringPointer(), rootNodeID.toUInt64()); // NOLINT
        }

        if (child.isAttached && REEntityGetParent([child.groupEntity coreEntity]) == placementEntity)
            continue;

        child.correction = simd_inverse([anchorEntity upAxisCorrectionRotation]);

        child.placementEntity = adoptNS([allocWKRKEntityInstance() initWithCoreEntity:placementEntity]);
        [child.groupEntity setParentCoreEntity:placementEntity preservingWorldTransform:NO];
        [child.groupEntity setReferenceEntity:child.placementEntity.get()];
        child.isAttached = true;
    }

    m_anchoredPortalChildren.removeIf([](auto& entry) {
        return !entry.value.anchorNode && !entry.value.groupLayer;
    });
#endif

    updatePortalSceneLayerHierarchy();
    updatePortalSceneLayerGeometry();
    updateAnchoredPortalChildTransforms();
}

void ModelProcessModelPlayerProxy::updatePortalSceneLayerHierarchy()
{
    if (!m_portalSceneLayerContainer)
        return;

    auto attachedChild = [&](WebCore::NodeIdentifier rootNodeID) -> AnchoredPortalChild* {
        auto it = m_anchoredPortalChildren.find(rootNodeID);
        return it != m_anchoredPortalChildren.end() && it->value.isAttached ? &it->value : nullptr;
    };

    // Sublayers are drawn in order, which keeps hosted layers in the same plane in paint order.
    RetainPtr containerSublayers = adoptNS([[NSMutableArray alloc] initWithCapacity:m_portalSceneLayers.size()]);
    HashMap<WebCore::NodeIdentifier, RetainPtr<NSMutableArray>> groupSublayers;
    for (auto& sceneLayer : m_portalSceneLayers) {
        if (!sceneLayer.layer)
            continue;

        auto rootNodeID = sceneLayer.hostedLayer.rootNodeID;
        auto* child = attachedChild(rootNodeID);
        if (!child) {
            [containerSublayers addObject:sceneLayer.layer.get()];
            continue;
        }

        auto& sublayers = groupSublayers.ensure(rootNodeID, [&] {
            [containerSublayers addObject:child->groupLayer.get()];
            return adoptNS([[NSMutableArray alloc] init]);
        }).iterator->value;
        [sublayers addObject:sceneLayer.layer.get()];
    }

    for (auto& [rootNodeID, child] : m_anchoredPortalChildren) {
        if (!child.groupLayer)
            continue;

        auto it = groupSublayers.find(rootNodeID);
        if (it == groupSublayers.end()) {
            [child.groupLayer setSublayers:nil];
            [containerSublayers addObject:child.groupLayer.get()];
        } else
            [child.groupLayer setSublayers:it->value.get()];
    }

    [m_portalSceneLayerContainer setSublayers:containerSublayers.get()];

#if HAVE(CORE_RE)
    for (auto& child : m_anchoredPortalChildren.values()) {
        if (child.isAttached && child.groupEntity && child.placementEntity)
            [child.groupEntity setParentCoreEntity:[child.placementEntity coreEntity] preservingWorldTransform:NO];
    }

    // Named so that the scene graph dumps for testing find them.
    setEntityNameForCALayer(m_portalSceneLayerContainer.get(), "WebKit:PortalHostedLayerContainer"_s);
    for (auto& sceneLayer : m_portalSceneLayers) {
        if (sceneLayer.layer) {
            setEntityNameForCALayer(sceneLayer.layer.get(), "WebKit:PortalHostedLayer"_s);
            if (CALayer *selectionOverlay = findPortalSelectionOverlayLayer(sceneLayer.layer.get()))
                setEntityNameForCALayer(selectionOverlay, "WebKit:PortalSelectionOverlay"_s);
        }
    }
#endif
}

void ModelProcessModelPlayerProxy::updateAnchoredPortalChildTransforms()
{
#if HAVE(CORE_RE)
    REEntityRef glassEntity = entityForCALayer(m_layer.get());
    RetainPtr glass = glassEntity ? adoptNS([allocWKRKEntityInstance() initWithCoreEntity:glassEntity]) : nil;

    float width = m_layoutSize.width().toFloat();
    float height = m_layoutSize.height().toFloat();
    float pointsPerMeter = effectivePointsPerMeter(m_layer.get());

    Vector<std::pair<WebCore::NodeIdentifier, WebCore::TransformationMatrix>> transforms;
    for (auto& [rootNodeID, child] : m_anchoredPortalChildren) {
        if (!child.isAttached || !glass)
            continue;

        auto* anchor = child.anchorNode ? trackedModel(*child.anchorNode) : nullptr;
        simd_float3 entityScale = anchor ? anchor->originalEntityScale : simd_make_float3(1, 1, 1);
        if (simd_reduce_min(simd_abs(entityScale)) <= std::numeric_limits<float>::epsilon())
            entityScale = simd_make_float3(1, 1, 1);
        float pixelScale = pointsPerMeter / kCSSPixelsPerMeter;
        [child.groupEntity setTransform:WKEntityTransform({
            .scale = simd_make_float3(pixelScale, pixelScale, pixelScale) / entityScale,
            .rotation = child.correction,
            .translation = simd_make_float3(0, 0, 0)
        })];

        auto rootLayerIndex = m_portalSceneLayers.findIf([&](auto& sceneLayer) {
            return sceneLayer.hostedLayer.rootNodeID == rootNodeID;
        });
        if (rootLayerIndex == notFound)
            continue;
        auto childSize = m_portalSceneLayers[rootLayerIndex].hostedLayer.childSize;

        RetainPtr groupInGlass = adoptNS([allocWKRKEntityInstance() initWithCoreEntity:[child.groupEntity coreEntity]]);
        [groupInGlass setReferenceEntity:glass.get()];
        auto groupTransform = [groupInGlass transform];

        auto translation = [](float x, float y) {
            simd_float4x4 matrix = matrix_identity_float4x4;
            matrix.columns[3] = simd_make_float4(x, y, 0, 1);
            return matrix;
        };
        auto scale = [](float x, float y, float z) {
            return simd_diagonal_matrix(simd_make_float4(x, y, z, 1));
        };

        simd_float4x4 transform = simd_mul(translation(width / 2, height / 2), scale(pointsPerMeter, -pointsPerMeter, pointsPerMeter));
        transform = simd_mul(transform, RESRTMatrix(REMakeSRT(groupTransform.scale, groupTransform.rotation, groupTransform.translation)));
        transform = simd_mul(transform, scale(1 / pointsPerMeter, -1 / pointsPerMeter, 1 / pointsPerMeter));
        transform = simd_mul(transform, translation(-childSize.width() / 2, -childSize.height() / 2));
        transforms.append({ rootNodeID, WebCore::TransformationMatrix { transform } });
    }

    if (transforms == m_lastSentAnchoredPortalChildTransforms)
        return;

    m_lastSentAnchoredPortalChildTransforms = transforms;
    send(Messages::ModelProcessModelPlayer::DidUpdateAnchoredPortalChildTransforms(WTF::move(transforms)));
#endif
}

#endif

WebCore::StageModeOperation ModelProcessModelPlayerProxy::effectiveStageModeOperation() const
{
#if ENABLE(SPATIAL_PORTAL)
    if (m_portalAction == WebCore::PortalActionKind::Orbit)
        return WebCore::StageModeOperation::Orbit;
#endif

    return m_stageModeOperation;
}

void ModelProcessModelPlayerProxy::updateForCurrentStageMode()
{
#if ENABLE(CONNECTED_VOLUMETRIC_SCENE)
    if (usesVolumetricFit()) {
#if HAVE(CORE_RE)
        applyStageModeOperationToDriver();
#endif
        applyVolumetricPresentationTransform();
        return;
    }
#endif

    bool isOrbiting = effectiveStageModeOperation() != WebCore::StageModeOperation::None;
    if (isOrbiting) {
        computeTransform(false);
        updateTransform();
    }

#if HAVE(CORE_RE)
    applyStageModeOperationToDriver();

    if (isOrbiting && m_stageModeInteractionDriver)
        [m_stageModeInteractionDriver setContainerTransformInPortal];
#endif
}

void ModelProcessModelPlayerProxy::setStageMode(WebCore::StageModeOperation stagemodeOp)
{
    if (m_stageModeOperation == stagemodeOp)
        return;

    m_stageModeOperation = stagemodeOp;

    if (m_stageModeOperation != WebCore::StageModeOperation::None)
        m_entityTransformSetByScript = false;

    updateForCurrentStageMode();
}

void ModelProcessModelPlayerProxy::updateTransformSRT()
{
#if HAVE(CORE_RE)
    if (!m_containerEntityWrapper)
        return;

    WKEntityTransform containerTransform = [m_containerEntityWrapper transform];
    m_transformSRT = RESRT {
        .scale = containerTransform.scale,
        .rotation = containerTransform.rotation,
        .translation = containerTransform.translation
    };
#else
    if (!m_modelRKEntity)
        return;

    WKEntityTransform entityTransform = [m_modelRKEntity transform];
    m_transformSRT = RESRT {
        .scale = entityTransform.scale / reportingModelScale(),
        .rotation = entityTransform.rotation,
        .translation = entityTransform.translation
    };
#endif

    notifyModelPlayerOfTransformChange();
}

#if HAVE(CORE_RE)
void ModelProcessModelPlayerProxy::applyStageModeOperationToDriver()
{
    switch (effectiveStageModeOperation()) {
    case WebCore::StageModeOperation::Orbit: {
        [m_stageModeInteractionDriver operationDidUpdate:WKStageModeOperationOrbit];
        break;
    }

    case WebCore::StageModeOperation::None: {
        [m_stageModeInteractionDriver operationDidUpdate:WKStageModeOperationNone];
        break;
    }
    }
}
#endif // HAVE(CORE_RE)

#if HAVE(CORE_RE)
void ModelProcessModelPlayerProxy::ensurePortalEntityHierarchy()
{
    if (m_hostingEntity && m_containerEntity)
        return;

    if (!m_hostingEntity) {
        m_hostingEntity = adoptRE(REEntityCreate());
        REEntitySetName(m_hostingEntity.get(), "WebKit:EntityWithRootComponent");

        REPtr<REComponentRef> layerComponent = adoptRE(RECALayerServiceCreateRootComponent(webDefaultLayerService(), CALayerGetContext(m_layer.get()), m_hostingEntity.get(), nil));
        RESceneAddEntity(m_scene.get(), m_hostingEntity.get());

        CALayer *contextEntityLayer = RECALayerClientComponentGetCALayer(layerComponent.get());
        [contextEntityLayer setSeparatedState:kCALayerSeparatedStateTracked];

        RECALayerClientComponentSetShouldSyncToRemotes(layerComponent.get(), true);
    }

    auto clientComponent = RECALayerGetCALayerClientComponent(m_layer.get());
    auto clientComponentEntity = REComponentGetEntity(clientComponent);
    REEntitySetName(clientComponentEntity, "WebKit:ClientComponentEntity");

    if (!m_containerEntity) {
        m_containerEntity = adoptRE(REEntityCreate());
        REEntitySetName(m_containerEntity.get(), "WebKit:PortalContainer");
        REEntitySetParent(m_containerEntity.get(), clientComponentEntity);

        m_containerEntityWrapper = adoptNS([allocWKRKEntityInstance() initWithCoreEntity:m_containerEntity.get()]);
        [m_containerEntityWrapper setTransform:WKEntityTransform({
            .scale = simd_make_float3(1, 1, 1),
            .rotation = simd_quaternion(0, simd_make_float3(1, 0, 0)),
            .translation = simd_make_float3(0, 0, 0)
        })];

        REEntitySubtreeAddNetworkComponentRecursive(m_containerEntity.get());
        RENetworkMarkEntityMetadataDirty(m_containerEntity.get());

        // StageMode operates on the whole portal.
        m_stageModeInteractionDriver = adoptNS([allocWKStageModeInteractionDriverInstance()
            initWithModel:m_containerEntityWrapper.get()
            container:clientComponentEntity
            delegate:m_objCAdapter.get()]);

        REEntitySubtreeAddNetworkComponentRecursive([m_stageModeInteractionDriver interactionContainerRef]);
        RENetworkMarkEntityMetadataDirty([m_stageModeInteractionDriver interactionContainerRef]);
    }
}

void ModelProcessModelPlayerProxy::parentToContainer(WKRKEntity *childEntity)
{
    [childEntity setParentCoreEntity:m_containerEntity.get() preservingWorldTransform:NO];
    [childEntity setReferenceEntity:m_containerEntityWrapper.get()];
}
#endif // HAVE(CORE_RE)

void ModelProcessModelPlayerProxy::applyDefaultIBL()
{
    RetainPtr entity = environmentMapTargetEntity();
    [entity applyDefaultIBL];
}

void ModelProcessModelPlayerProxy::removeIBL()
{
    RetainPtr entity = environmentMapTargetEntity();
    [entity removeIBL];
}

#if HAVE(CORE_RE)
static double roundedForSceneGraph(float value)
{
    double rounded = std::round(value * 10000.0) / 10000.0;
    return rounded ? rounded : 0;
}

static String sceneGraphNumbers(std::initializer_list<float> values)
{
    return makeString(interleave(values, [](float value) {
        return FormattedNumber::fixedPrecision(roundedForSceneGraph(value), 10);
    }, ' '));
}

static void dumpSceneGraphTransform(TextStream& ts, REEntityRef entity)
{
    auto transformComponent = REEntityGetComponentByClass(entity, RETransformComponentGetComponentType());
    if (!transformComponent)
        return;

    auto srt = RETransformComponentGetLocalSRT(transformComponent);

    auto scale = sceneGraphNumbers({ srt.scale.x, srt.scale.y, srt.scale.z });
    if (scale != "1 1 1"_s)
        ts << indent << "(scale "_s << scale << ")\n"_s;

    auto quaternion = srt.rotation.vector;
    for (float component : { quaternion.w, quaternion.x, quaternion.y, quaternion.z }) {
        double rounded = roundedForSceneGraph(component);
        if (!rounded)
            continue;
        if (rounded < 0)
            quaternion = -quaternion;
        break;
    }
    auto rotation = sceneGraphNumbers({ quaternion.x, quaternion.y, quaternion.z, quaternion.w });
    if (rotation != "0 0 0 1"_s)
        ts << indent << "(rotation "_s << rotation << ")\n"_s;

    auto translation = sceneGraphNumbers({ srt.translation.x, srt.translation.y, srt.translation.z });
    if (translation != "0 0 0"_s)
        ts << indent << "(translation "_s << translation << ")\n"_s;
}

static bool collectEntitiesWithWebKitDescendants(REEntityRef entity, HashSet<REEntityRef>& entities)
{
    bool found = spanHasPrefix(unsafeSpan(REEntityGetName(entity)), "WebKit:"_span);
    for (size_t i = 0; i < REEntityGetChildCount(entity); ++i) {
        REEntityRef child = REEntityGetChild(entity, i);
        if (child && collectEntitiesWithWebKitDescendants(child, entities))
            found = true;
    }
    if (found)
        entities.add(entity);
    return found;
}

static void dumpSceneGraphEntity(TextStream& ts, REEntityRef entity, const WebCore::ModelSceneGraphAsTextOptions& options, const HashSet<REEntityRef>& entitiesWithWebKitDescendants, const Vector<std::pair<REEntityRef, String>>& labels)
{
    auto labelIndex = [&](REEntityRef candidate) {
        return labels.findIf([&](auto& label) {
            return label.first == candidate;
        });
    };

    ts << indent << "(entity"_s;
    auto name = String::fromUTF8(REEntityGetName(entity));
    if (!name.isEmpty())
        ts << ' ' << name;
    ts << '\n';

    {
        TextStream::IndentScope indentScope(ts);

        auto index = labelIndex(entity);
        if (index != notFound)
            ts << indent << "(element "_s << labels[index].second << ")\n"_s;

        dumpSceneGraphTransform(ts, entity);

        if (REEntityGetComponentByClass(entity, REImageBasedLightReceiverComponentGetComponentType()))
            ts << indent << "(image-based light receiver)\n"_s;

        Vector<REEntityRef> children;
        for (size_t i = 0; i < REEntityGetChildCount(entity); ++i) {
            REEntityRef child = REEntityGetChild(entity, i);
            if (child && (options.includeAssetEntities || entitiesWithWebKitDescendants.contains(child)))
                children.append(child);
        }

        std::ranges::stable_sort(children, { }, labelIndex);

        if (!children.isEmpty()) {
            ts << indent << "(children "_s << children.size() << '\n';
            for (auto child : children) {
                TextStream::IndentScope childIndentScope(ts);
                dumpSceneGraphEntity(ts, child, options, entitiesWithWebKitDescendants, labels);
            }
            ts << indent << ")\n"_s;
        }
    }

    ts << indent << ")\n"_s;
}
#endif // HAVE(CORE_RE)

void ModelProcessModelPlayerProxy::sceneGraphAsTextForTesting(std::optional<WebCore::NodeIdentifier> rootNode, Vector<std::pair<WebCore::NodeIdentifier, String>>&& modelLabels, const WebCore::ModelSceneGraphAsTextOptions& options, CompletionHandler<void(String&&)>&& completionHandler)
{
#if HAVE(CORE_RE)
    [m_layer layoutIfNeeded];
#if ENABLE(SPATIAL_PORTAL)
    // The entities of hosted layers follow their layers as Core Animation commits them.
    [CATransaction flush];
#endif

    REEntityRef rootEntity = rootNode ? [entityForNode(*rootNode) coreEntity] : m_containerEntity.get();
    if (!rootEntity) {
        completionHandler({ });
        return;
    }

    Vector<std::pair<REEntityRef, String>> labels;
    for (auto& [nodeID, label] : modelLabels) {
        if (RetainPtr entity = entityForNode(nodeID)) {
            labels.append({ [entity coreEntity], WTF::move(label) });
            continue;
        }
#if ENABLE(SPATIAL_PORTAL)
        if (auto it = m_anchoredPortalChildren.find(nodeID); it != m_anchoredPortalChildren.end() && it->value.isAttached)
            labels.append({ [it->value.groupEntity coreEntity], label });
        // The layers of promoted children are labeled by their elements.
        for (auto& sceneLayer : m_portalSceneLayers) {
            if (sceneLayer.layer && sceneLayer.hostedLayer.nodeID == nodeID) {
                if (REEntityRef entity = entityForCALayer(sceneLayer.layer.get()))
                    labels.append({ entity, label });
            }
        }
#endif
    }

    TextStream ts;
    auto dump = [&](REEntityRef entity) {
        HashSet<REEntityRef> entitiesWithWebKitDescendants;
        if (!options.includeAssetEntities)
            collectEntitiesWithWebKitDescendants(entity, entitiesWithWebKitDescendants);
        dumpSceneGraphEntity(ts, entity, options, entitiesWithWebKitDescendants, labels);
    };

    dump(rootEntity);
#if ENABLE(SPATIAL_PORTAL)
    // The layers of promoted children are drawn beside the container of the models, unless anchored to one of them.
    if (!rootNode && !m_portalSceneLayers.isEmpty()) {
        if (REEntityRef hostedLayerContainerEntity = entityForCALayer(m_portalSceneLayerContainer.get()))
            dump(hostedLayerContainerEntity);
    }
#endif
    completionHandler(ts.release());
#else
    UNUSED_PARAM(rootNode);
    UNUSED_PARAM(modelLabels);
    UNUSED_PARAM(options);
    completionHandler({ });
#endif
}

void ModelProcessModelPlayerProxy::layerTreeAsTextForTesting(uint64_t options, CompletionHandler<void(String&&)>&& completionHandler)
{
    if (!m_layer) {
        completionHandler({ });
        return;
    }

    completionHandler(caLayerTreeAsText(m_layer.get(), static_cast<_WKCALayerTreeAsTextOptions>(options)));
}

#if ENABLE(CONNECTED_VOLUMETRIC_SCENE)

void ModelProcessModelPlayerProxy::updateLightingForPresentationMode()
{
    bool receivesIBL = m_presentationMode != WebCore::ModelPresentationMode::Volumetric;
    RetainPtr entity = environmentMapTargetEntity();
    [entity setIBLReceiverEnabled:receivesIBL];
#if ENABLE(MODEL_ELEMENT_IMMERSIVE)
    [entity setProvidesEnvironmentLighting:m_presentationMode == WebCore::ModelPresentationMode::Immersive];
#endif
}

#endif

#if ENABLE(MODEL_ELEMENT_IMMERSIVE) || ENABLE(CONNECTED_VOLUMETRIC_SCENE)

void ModelProcessModelPlayerProxy::setPresentationMode(WebCore::ModelPresentationMode mode)
{
#if ENABLE(CONNECTED_VOLUMETRIC_SCENE)
    auto previousMode = m_presentationMode;
#endif
    m_presentationMode = mode;

    switch (mode) {
    case WebCore::ModelPresentationMode::Inline:
        [m_layer setFrame:CGRectMake(0, 0, m_layoutSize.width().toDouble(), m_layoutSize.height().toDouble())];
        break;
#if ENABLE(MODEL_ELEMENT_IMMERSIVE)
    case WebCore::ModelPresentationMode::Immersive:
        [m_layer setFrame:CGRectZero];
        break;
#endif
#if ENABLE(CONNECTED_VOLUMETRIC_SCENE)
    case WebCore::ModelPresentationMode::Volumetric:
        [m_layer setFrame:CGRectZero];
        break;
#endif
    }

    m_entityTransformToRestore = std::nullopt;

#if ENABLE(CONNECTED_VOLUMETRIC_SCENE)
    // Teardown destroys the volume's input surface without an end event.
    if (previousMode == WebCore::ModelPresentationMode::Volumetric && isPresentedInline())
        endStageModeInteraction();
#endif

    applyPresentationTransform();
#if ENABLE(SPATIAL_PORTAL)
    updatePortalSceneLayerGeometry();
#endif
#if ENABLE(CONNECTED_VOLUMETRIC_SCENE)
    updateLightingForPresentationMode();
#endif
}

#endif // ENABLE(MODEL_ELEMENT_IMMERSIVE) || ENABLE(CONNECTED_VOLUMETRIC_SCENE)

void ModelProcessModelPlayerProxy::applyPresentationTransform()
{
#if ENABLE(CONNECTED_VOLUMETRIC_SCENE)
    if (usesVolumetricFit()) {
        applyVolumetricPresentationTransform();
        return;
    }
#endif

    computeTransform(false);
    updateTransform();

#if HAVE(CORE_RE)
    if (m_stageModeInteractionDriver)
        [m_stageModeInteractionDriver setContainerTransformInPortal];
#endif
}

#if ENABLE(CONNECTED_VOLUMETRIC_SCENE)

// MARK: - Connected volumetric scene

static bool isFinite(simd_float3 vector)
{
    return std::isfinite(vector.x) && std::isfinite(vector.y) && std::isfinite(vector.z);
}

// The volume reports no depth, so the content is fitted to a sphere inscribed in the smaller in-plane extent. That
// clears any depth at least as large as that extent, and keeps the fit rotation-invariant; fitting the bounding box
// per axis instead would re-scale the content as the user orbits it.
std::optional<RESRT> ModelProcessModelPlayerProxy::computeVolumetricFitSRT(WebCore::FloatSize volumeSizeInMeters, const MergedBounds& bounds, simd_quatf currentModelRotation)
{
    if (!std::isfinite(volumeSizeInMeters.width()) || !std::isfinite(volumeSizeInMeters.height()))
        return std::nullopt;

    float volumeMinExtent = std::min(volumeSizeInMeters.width(), volumeSizeInMeters.height());

    // A scene has no extent until it lays out, and fitting to that placeholder makes the content jump once the real
    // extent arrives
    if (volumeMinExtent <= 0)
        return std::nullopt;

    if (!std::isfinite(bounds.boundingRadius) || !isFinite(bounds.extents) || !isFinite(bounds.center))
        return std::nullopt;

    float scale = bounds.boundingRadius > 0 ? volumeMinExtent / (2 * bounds.boundingRadius) : 1;

    // The rotated bounding box rests on the floor rather than the sphere
    simd_float3x3 rotation = simd_matrix3x3(currentModelRotation);
    simd_float3 verticalRow = simd_make_float3(rotation.columns[0].y, rotation.columns[1].y, rotation.columns[2].y);
    float halfHeight = scale * simd_dot(simd_abs(verticalRow), bounds.extents) / 2;
    simd_float3 center = simd_act(currentModelRotation, bounds.center * scale);

    RESRT srt;
    srt.scale = simd_make_float3(scale, scale, scale);
    srt.rotation = currentModelRotation;
    srt.translation = simd_make_float3(-center.x, halfHeight - volumeSizeInMeters.height() / 2 - center.y, -center.z);

    return srt;
}

void ModelProcessModelPlayerProxy::applyVolumetricPresentationTransform()
{
    auto bounds = computeMergedBounds();
    if (!bounds)
        return;

    auto fitSRT = computeVolumetricFitSRT(m_volumeSizeInMeters, *bounds, m_transformSRT.rotation);

    if (!fitSRT)
        return;

    m_transformSRT = *fitSRT;
    notifyModelPlayerOfTransformChange();
    updateTransform();

#if HAVE(CORE_RE)
    if (m_stageModeInteractionDriver)
        [m_stageModeInteractionDriver setContainerTransformInPortal];
#endif
}

void ModelProcessModelPlayerProxy::updateVolumetricHitSphere()
{
    auto bounds = computeMergedBounds();
    if (!bounds)
        return;

    bool isOrbitable = !isPortalPresentedVolumetrically() || effectiveStageModeOperation() == WebCore::StageModeOperation::Orbit;
    simd_float3 center = m_transformSRT.translation + simd_act(m_transformSRT.rotation, m_transformSRT.scale * bounds->center);
    std::pair hitSphere { WebCore::FloatPoint3D { center.x, center.y, center.z }, isOrbitable ? m_transformSRT.scale.x * bounds->boundingRadius : 0.f };
    if (hitSphere == m_lastSentVolumetricHitSphere)
        return;

    m_lastSentVolumetricHitSphere = hitSphere;
    send(Messages::ModelProcessModelPlayer::DidUpdateVolumetricHitSphere(hitSphere.first, hitSphere.second));
}

bool ModelProcessModelPlayerProxy::isPortalPresentedVolumetrically() const
{
#if ENABLE(SPATIAL_PORTAL)
    return m_presentationMode == WebCore::ModelPresentationMode::Volumetric && m_isSpatialPortal;
#else
    return false;
#endif
}

bool ModelProcessModelPlayerProxy::usesVolumetricFit() const
{
    return m_presentationMode == WebCore::ModelPresentationMode::Volumetric && !isPortalPresentedVolumetrically();
}

void ModelProcessModelPlayerProxy::setGroundingShadowsEnabled(bool enabled)
{
#if HAVE(CORE_RE)
    if (m_containerEntityWrapper) {
        [m_containerEntityWrapper setGroundingShadowsEnabled:enabled];
        return;
    }
#endif
    [m_modelRKEntity setGroundingShadowsEnabled:enabled];
}

void ModelProcessModelPlayerProxy::enterVolumetricPresentation(CompletionHandler<void(std::optional<WebCore::LayerHostingContextIdentifier>)>&& completion)
{
    // WebCore rejects this per element; this is the backstop for the shared-player case it cannot see.
    if (isImmersive()) {
        RELEASE_LOG_ERROR(ModelElement, "%p - ModelProcessModelPlayerProxy::enterVolumetricPresentation: content is already presented immersively id=%" PRIu64, this, m_id.toUInt64());
        return completion(std::nullopt);
    }

    if (!m_layerHostingContext) {
        RELEASE_LOG_ERROR(ModelElement, "%p - ModelProcessModelPlayerProxy::enterVolumetricPresentation: no hosting context id=%" PRIu64, this, m_id.toUInt64());
        return completion(std::nullopt);
    }

    // Also runs on reload for an already-presented element; the UI process rebinds rather than opening a second scene.
    setPresentationMode(WebCore::ModelPresentationMode::Volumetric);
    setGroundingShadowsEnabled(true);

    completion(layerHostingContextIdentifier());
}

void ModelProcessModelPlayerProxy::exitVolumetricPresentation()
{
    setGroundingShadowsEnabled(false);
    m_volumeSizeInMeters = { };
    m_lastSentVolumetricHitSphere = std::nullopt;

    setPresentationMode(WebCore::ModelPresentationMode::Inline);
}

void ModelProcessModelPlayerProxy::updateVolumetricPresentationSize(const WebCore::FloatSize& volumeSizeInMeters)
{
    m_volumeSizeInMeters = volumeSizeInMeters;

    if (isPortalPresentedVolumetrically()) {
        m_lastSentVolumetricHitSphere = std::nullopt;
        updateVolumetricHitSphere();
    } else if (m_presentationMode == WebCore::ModelPresentationMode::Volumetric)
        applyVolumetricPresentationTransform();
}

#endif // ENABLE(CONNECTED_VOLUMETRIC_SCENE)

#if ENABLE(MODEL_ELEMENT_IMMERSIVE)

void ModelProcessModelPlayerProxy::teardownEntity()
{
    cancelAllLoaders();

    // Keeps each map entry, because captureStateForReload() has just recorded playback state there
    // and the caller reloads immediately afterwards. Releasing the entity is what frees the memory.
    for (UniqueRef<TrackedModel>& tracked : m_trackedModels.values()) {
        tracked->loader = nullptr;
        [tracked->entity setDelegate:nil];
        tracked->entity = nullptr;
#if ENABLE(SPATIAL_PORTAL)
        tracked->anchorPlacementEntity = nullptr;
        tracked->anchorCorrection = simd_quaternion(0.0f, simd_make_float3(1, 0, 0));
#endif
    }
#if HAVE(CORE_RE)
    if (m_containerEntity.get())
        REEntityRemoveFromSceneOrParent(m_containerEntity.get());
    m_containerEntity = nullptr;
    m_containerEntityWrapper = nil;

    if (m_hostingEntity.get())
        REEntityRemoveFromSceneOrParent(m_hostingEntity.get());
    m_hostingEntity = nullptr;

    [m_stageModeInteractionDriver removeInteractionContainerFromSceneOrParent];
    m_stageModeInteractionDriver = nil;
#endif
    m_modelRKEntity = nil;
    m_loadedEntityMemoryLimit = std::nullopt;
}

void ModelProcessModelPlayerProxy::captureStateForReload()
{
    for (UniqueRef<TrackedModel>& tracked : m_trackedModels.values()) {
        if (!tracked->entity)
            continue;

        tracked->animationStateToRestore = WebCore::ModelPlayerAnimationState { tracked->autoplay, tracked->loop, [tracked->entity paused], Seconds([tracked->entity duration]),
            std::optional<double> { tracked->playbackRate }, std::optional<Seconds> { Seconds([tracked->entity currentTime]) }, std::optional<MonotonicTime> { MonotonicTime::now() } };
    }

    // Re-stage the env map for the post-reload entity. Entity transform is intentionally NOT captured:
    // the immersive/non-immersive coordinate spaces differ (see modelStandardizedTransformSRT), so a
    // captured matrix would be in the wrong space after the boundary. didFinishLoading recomputes
    // transform via computeTransform(true) for the new presentation mode.
    if (m_environmentMapKind == EnvironmentMapKind::Custom)
        m_transientEnvironmentMapData = m_persistedEnvironmentMapData;
}

void ModelProcessModelPlayerProxy::ensureImmersivePresentation(CompletionHandler<void(std::optional<WebCore::LayerHostingContextIdentifier>)>&& completion)
{
    // FIXME: Add immersive presentation for spatial portal
    // A portal hosting exactly one model would slip through the size check.
    bool isPortal = m_trackedModels.size() > 1;
#if ENABLE(SPATIAL_PORTAL)
    isPortal |= m_isSpatialPortal;
#endif
    if (isPortal) {
        RELEASE_LOG_ERROR(ModelElement, "%p - ModelProcessModelPlayerProxy::ensureImmersivePresentation: unsupported for %u hosted models id=%" PRIu64, this, m_trackedModels.size(), m_id.toUInt64());
        return completion(std::nullopt);
    }

    if (!isPresentedInline()) {
        RELEASE_LOG_ERROR(ModelElement, "%p - ModelProcessModelPlayerProxy::ensureImmersivePresentation: content is already presented outside the page id=%" PRIu64, this, m_id.toUInt64());
        return completion(std::nullopt);
    }

    int targetLimit = entityMemoryLimit(true);
    bool atTargetLimit = m_loadedEntityMemoryLimit && *m_loadedEntityMemoryLimit == targetLimit;

    if (m_modelRKEntity && !atTargetLimit)
        captureStateForReload();

    setPresentationMode(WebCore::ModelPresentationMode::Immersive);

    if (m_nodeID && m_currentModel && !m_trackedModels.isEmpty() && !atTargetLimit) {
        RELEASE_LOG(ModelElement, "%p - ModelProcessModelPlayerProxy::ensureImmersivePresentation: reloading at %dMB id=%" PRIu64, this, targetLimit, m_id.toUInt64());
        teardownEntity();
        load(*m_nodeID, *m_currentModel, m_layoutSize, true);
    }

    ensureModelLoaded([weakThis = ThreadSafeWeakPtr { *this }, completion = WTF::move(completion)](bool loaded) mutable {
        RefPtr protectedThis = weakThis.get();
        if (!protectedThis)
            return completion(std::nullopt);

        if (loaded)
            completion(protectedThis->layerHostingContextIdentifier().value());
        else {
            protectedThis->setPresentationMode(WebCore::ModelPresentationMode::Inline);
            completion(std::nullopt);
        }
    });
}

void ModelProcessModelPlayerProxy::exitImmersivePresentation(CompletionHandler<void()>&& completion)
{
    int targetLimit = entityMemoryLimit(false);
    bool atTargetLimit = m_loadedEntityMemoryLimit && *m_loadedEntityMemoryLimit == targetLimit;

    if (m_modelRKEntity && !atTargetLimit)
        captureStateForReload();

    setPresentationMode(WebCore::ModelPresentationMode::Inline);

    if (m_nodeID && m_currentModel && !m_trackedModels.isEmpty() && !atTargetLimit) {
        RELEASE_LOG(ModelElement, "%p - ModelProcessModelPlayerProxy::exitImmersivePresentation: reloading at %dMB id=%" PRIu64, this, targetLimit, m_id.toUInt64());
        teardownEntity();
        load(*m_nodeID, *m_currentModel, m_layoutSize, false);
        ensureModelLoaded([completion = WTF::move(completion)] (bool) mutable {
            completion();
        });
        return;
    }

    completion();
}

void ModelProcessModelPlayerProxy::ensureModelLoaded(CompletionHandler<void(bool)>&& completion)
{
    if (m_modelRKEntity) {
        completion(true);
        return;
    }

    m_modelLoadedCallbacks.append(WTF::move(completion));
}

void ModelProcessModelPlayerProxy::triggerModelLoadedCallbacks(bool result)
{
    for (auto& callback : std::exchange(m_modelLoadedCallbacks, { }))
        callback(result);
}

#endif

} // namespace WebKit

#endif // ENABLE(MODEL_PROCESS)
