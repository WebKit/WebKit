/*
 * Copyright (C) 2021-2023 Apple Inc. All rights reserved.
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
#import "WebModelPlayer.h"

#if ENABLE(GPU_PROCESS_MODEL)

#import "Logging.h"
#import "Mesh.h"
#import "ModelInlineConverters.h"
#import "ModelProcessModelPlayerTransformState.h"
#import "ModelTypes.h"
#import "RemoteGPUProxy.h"
#import "RemoteMeshProxy.h"
#import "WKStageModeOrbitSimulator.h"
#import <WebCore/Chrome.h>
#import <WebCore/ContentsFormat.h>
#import <WebCore/Document.h>
#import <WebCore/DocumentEventLoop.h>
#import <WebCore/FloatPoint3D.h>
#import <WebCore/GPU.h>
#import <WebCore/GraphicsContext.h>
#import <WebCore/GraphicsLayer.h>
#import <WebCore/GraphicsLayerContentsDisplayDelegate.h>
#import <WebCore/HTMLModelElement.h>
#if HAVE(IOSURFACE)
#import <WebCore/IOSurface.h>
#endif
#import <WebCore/ImageBuffer.h>
#import <WebCore/ModelPlayerAnimationState.h>
#import <WebCore/ModelPlayerGraphicsLayerConfiguration.h>
#import <WebCore/ModelPlayerTransformState.h>
#import <WebCore/NativeImage.h>
#import <WebCore/Navigator.h>
#import <WebCore/Page.h>
#import <WebCore/PlatformCALayer.h>
#import <WebCore/PlatformCALayerDelegatedContents.h>
#import <WebCore/PlatformDynamicRangeLimit.h>
#import <WebCore/PlatformScreen.h>
#import <WebCore/ScreenProperties.h>
#import <wtf/BlockPtr.h>
#import <wtf/Borrow.h>
#import <wtf/RetainPtr.h>
#import <wtf/WeakObjCPtr.h>
#import <wtf/cocoa/SpanCocoa.h>
#import <wtf/threads/BinarySemaphore.h>

#if PLATFORM(COCOA)
#import <Metal/Metal.h>
#endif

#if ENABLE(SPATIAL_PORTAL)
#import "GraphicsLayerCARemote.h"
#import "PlatformCALayerRemote.h"
#import "RemoteLayerBackingStore.h"
#import <WebCore/CSSUnits.h>
#if ENABLE(VIDEO)
#import <WebCore/HTMLVideoElement.h>
#import <WebCore/MediaPlayer.h>
#import <WebCore/Node.h>
#endif
#endif

#import "WebKitSwiftSoftLink.h"

namespace WebKit {

WTF_MAKE_STRUCT_TZONE_ALLOCATED_IMPL(WebModelPlayer::HostedModel);

WebModelPlayer::HostedModel::~HostedModel() = default;

#if ENABLE(SPATIAL_PORTAL)
static constexpr unsigned portalContentBufferFrameCount = 3;
static constexpr unsigned portalRenderRetryLimit = 30;
#endif
static constexpr Seconds unloadModelDelay { 4_s };

static WebCore::IntSize clampedModelBackingPixelSize(WebCore::LayoutSize cssSize, float deviceScaleFactor)
{
    if (cssSize.isEmpty() || !std::isfinite(deviceScaleFactor) || deviceScaleFactor <= 0)
        return { };

    auto scaled = cssSize;
    scaled.scale(deviceScaleFactor);
    unsigned width = std::max(1u, scaled.width().toUnsigned());
    unsigned height = std::max(1u, scaled.height().toUnsigned());
#if HAVE(IOSURFACE)
    auto maximumSize = WebCore::IOSurface::maximumSize();
    if (maximumSize.width() > 0)
        width = std::min(width, static_cast<unsigned>(maximumSize.width()));
    if (maximumSize.height() > 0)
        height = std::min(height, static_cast<unsigned>(maximumSize.height()));
#endif
    return { static_cast<int>(width), static_cast<int>(height) };
}

class ModelDisplayBufferDisplayDelegate final : public WebCore::GraphicsLayerContentsDisplayDelegate {
public:
    static Ref<ModelDisplayBufferDisplayDelegate> create(WebModelPlayer& modelPlayer, float contentsScale = 1, bool notifiesFrameDisplayed = true)
    {
        return adoptRef(*new ModelDisplayBufferDisplayDelegate(modelPlayer, contentsScale, notifiesFrameDisplayed));
    }
    // GraphicsLayerContentsDisplayDelegate overrides.
    void prepareToDelegateDisplay(WebCore::PlatformCALayer& layer) final
    {
        layer.setOpaque(false);
        layer.setContentsScale(m_contentsScale);
        layer.setContentsFormat(m_contentsFormat);
    }
    void display(WebCore::PlatformCALayer& layer) final
    {
        if (m_displayBuffer) {
            layer.setContentsFormat(m_contentsFormat);
            layer.setDelegatedContents({ MachSendRight { m_displayBuffer }, { } });
        } else
            layer.clearContents();

        if (m_notifiesFrameDisplayed) {
            if (RefPtr player = m_modelPlayer)
                player->frameDisplayed(m_displayBufferIndex);
        }
    }
    WebCore::GraphicsLayer::CompositingCoordinatesOrientation orientation() const final
    {
        return WebCore::GraphicsLayer::CompositingCoordinatesOrientation::TopDown;
    }
    void setDisplayBuffer(const WTF::MachSendRight& displayBuffer, std::optional<uint32_t> bufferIndex = std::nullopt)
    {
        if (!displayBuffer) {
            m_displayBuffer = { };
            m_displayBufferIndex = std::nullopt;
            return;
        }

        m_displayBufferIndex = bufferIndex;
        if (m_displayBuffer && displayBuffer.sendRight() == m_displayBuffer.sendRight())
            return;

        m_displayBuffer = MachSendRight { displayBuffer };
    }
    void setContentsFormat(WebCore::ContentsFormat contentsFormat)
    {
        m_contentsFormat = contentsFormat;
    }
    void setModelPlayer(WebModelPlayer& modelPlayer)
    {
        m_modelPlayer = modelPlayer;
    }
private:
    ModelDisplayBufferDisplayDelegate(WebModelPlayer& modelPlayer, float contentsScale, bool notifiesFrameDisplayed)
        : m_modelPlayer(modelPlayer)
        , m_contentsScale(contentsScale)
        , m_notifiesFrameDisplayed(notifiesFrameDisplayed)
    {
    }
    ThreadSafeWeakPtr<WebModelPlayer> m_modelPlayer;
    WTF::MachSendRight m_displayBuffer;
    std::optional<uint32_t> m_displayBufferIndex;
    const float m_contentsScale;
    const bool m_notifiesFrameDisplayed;
#if ENABLE(PIXEL_FORMAT_RGBA16F)
    WebCore::ContentsFormat m_contentsFormat { WebCore::ContentsFormat::RGBA16F };
#else
    WebCore::ContentsFormat m_contentsFormat { WebCore::ContentsFormat::RGBA8 };
#endif
};

Ref<WebModelPlayer> WebModelPlayer::create(WebCore::Page& page, WebCore::ModelPlayerClient& client)
{
    return adoptRef(*new WebModelPlayer(page, client));
}

WebModelPlayer::WebModelPlayer(WebCore::Page& page, WebCore::ModelPlayerClient& client)
: m_client { client }
, m_id { WebCore::ModelPlayerIdentifier::generate() }
, m_page(page)
, m_unloadModelTimer(RunLoop::mainSingleton(), "WebModelPlayer::UnloadModelTimer"_s, this, &WebModelPlayer::unloadModelTimerFired)
{
#if HAVE(SUPPORT_HDR_DISPLAY) && ENABLE(PIXEL_FORMAT_RGBA16F)
    updateScreenHeadroomFromPage();

    if (RefPtr document = clientDocument()) {
        lazyInitialize(m_screenPropertiesChangedObserver, ScreenPropertiesChangedObserver::create([weakThis = ThreadSafeWeakPtr { *this }](WebCore::PlatformDisplayID displayID) {
            RefPtr protectedThis { weakThis };
            if (!protectedThis)
                return;
            auto platformScreen = WebCore::PlatformScreen::singleton();
            if (auto* data = platformScreen->screenData(displayID))
                protectedThis->updateScreenHeadroom(data->currentEDRHeadroom, data->suppressEDR);
        }));

        document->addScreenPropertiesChangedObserver(*m_screenPropertiesChangedObserver);
    }
#endif
}

WebModelPlayer::~WebModelPlayer()
{
    m_unloadModelTimer.stop();
}

void WebModelPlayer::ensureOnMainThreadWithProtectedThis(Function<void(Ref<WebModelPlayer>)>&& task)
{
    ensureOnMainThread([protectedThis = protect(*this), task = WTF::move(task)]() mutable {
        task(protectedThis);
    });
}

WebModelPlayer::HostedModel& WebModelPlayer::ensureHostedModel(WebCore::NodeIdentifier nodeID) LIFETIME_BOUND
{
    return m_hostedModels.ensure(nodeID, [] {
        return makeUniqueRef<HostedModel>();
    }).iterator->value.get();
}

WebModelPlayer::HostedModel* WebModelPlayer::hostedModel(WebCore::NodeIdentifier nodeID)
{
    auto it = m_hostedModels.find(nodeID);
    return it == m_hostedModels.end() ? nullptr : it->value.ptr();
}

const WebModelPlayer::HostedModel* WebModelPlayer::hostedModel(WebCore::NodeIdentifier nodeID) const
{
    auto it = m_hostedModels.find(nodeID);
    return it == m_hostedModels.end() ? nullptr : it->value.ptr();
}

RefPtr<WebCore::Document> WebModelPlayer::clientDocument() const
{
    RefPtr client { m_client };
    return client ? client->modelPlayerDocument() : nullptr;
}

double WebModelPlayer::duration(WebCore::NodeIdentifier nodeID) const
{
    CheckedPtr hosted = hostedModel(nodeID);
    if (!hosted)
        return 0;
    if (hosted->animationStateToRestore)
        return hosted->animationStateToRestore->duration().seconds();
    return [hosted->loader duration];
}

static std::optional<WebCore::SharedMemoryHandle> loadData(RetainPtr<CFStringRef> filename)
{
    RetainPtr<NSBundle> myBundle = [NSBundle bundleWithIdentifier:@"com.apple.WebCore"];
    RetainPtr<NSURL> nsFileURL = [myBundle URLForResource:(__bridge NSString *)filename.get() withExtension:@""];
    RetainPtr<NSData> data = [NSData dataWithContentsOfURL:nsFileURL.get() options:0 error:nil];
    if (!data || ![data length])
        return std::nullopt;
    return WebCore::SharedMemoryHandle::createCopy(WTF::span(data.get()), WebCore::SharedMemoryProtection::ReadOnly);
}

#if HAVE(SUPPORT_HDR_DISPLAY) && ENABLE(PIXEL_FORMAT_RGBA16F)
static WebCore::ContentsFormat contentsFormatForDynamicRange(bool isStandard)
{
    return isStandard ? WebCore::ContentsFormat::RGBA8 : WebCore::ContentsFormat::RGBA16F;
}
#endif

// MARK: - ModelPlayer overrides.

bool WebModelPlayer::ensureModelBacking(WebCore::LayoutSize size)
{
    if (m_currentModel)
        return true;

    if (!m_page)
        return false;
    m_renderTextureIndex = 0;
    m_displayTextureIndex = 0;
    m_committedDisplayTextureIndex = std::nullopt;
    m_hasRenderedFrame = false;
    transitionUpdateLoop(UpdateLoopEvent::Reset);
    RefPtr document = clientDocument();
    if (!document)
        return false;

    RefPtr window = document->window();
    if (!window)
        return false;

    RefPtr gpu = protect(window->navigator())->gpu();
    if (!gpu)
        return false;

    auto cssSize = size;
    auto pixelSize = clampedModelBackingPixelSize(cssSize, document->deviceScaleFactor());
    if (pixelSize.isEmpty())
        return false;
    m_currentPixelSize = pixelSize;

#if HAVE(SUPPORT_HDR_DISPLAY) && ENABLE(PIXEL_FORMAT_RGBA16F)
    m_lastLayoutSize = cssSize;
#endif

    WEBMODEL_WEB_MODEL_PLAYER_DECLARE_DIFFUSE_AND_SPECULAR_TEXTURES

#if HAVE(SUPPORT_HDR_DISPLAY) && ENABLE(PIXEL_FORMAT_RGBA16F)
    bool standardDynamicRange = m_dynamicRangeLimit == WebCore::PlatformDynamicRangeLimit::standard();
    m_usingStandardDynamicRange = standardDynamicRange;
#else
    bool standardDynamicRange = true;
#endif

#if HAVE(SUPPORT_HDR_DISPLAY) && ENABLE(PIXEL_FORMAT_RGBA16F)
    m_lastSentContentsHeadroom = -1.f;
#endif
    Ref backing = gpu->backing();
    m_currentModel = downcast<RemoteGPUProxy>(backing).createModelBacking(m_currentPixelSize.width(), m_currentPixelSize.height(), WTF::move(diffuseTexture), WTF::move(specularTexture), standardDynamicRange, [protectedThis = protect(*this)](Vector<MachSendRight>&& surfaceHandles) {
        if (surfaceHandles.size()) {
            protectedThis->m_displayBuffers = WTF::move(surfaceHandles);
            protectedThis->m_renderTextureIndex = 0;
            protectedThis->m_displayTextureIndex = 0;
            protectedThis->m_committedDisplayTextureIndex = std::nullopt;
            protectedThis->m_hasRenderedFrame = false;
#if ENABLE(SPATIAL_PORTAL)
            protectedThis->setDisplayedPortalChildren({ });
#endif
#if HAVE(SUPPORT_HDR_DISPLAY) && ENABLE(PIXEL_FORMAT_RGBA16F)
            protectedThis->updateScreenHeadroomFromPage();
#endif
        }
    });
    RefPtr currentModel = m_currentModel;
    if (!currentModel)
        return false;
    currentModel->setViewportSize(cssSize.width().toFloat(), cssSize.height().toFloat());

#if ENABLE(SPATIAL_PORTAL)
    m_selectionMaskDisplayBuffers.clear();
    m_selectionMaskBuffersSize = { };
    m_hasRenderedSelectionMask = false;
    m_isAllocatingSelectionMaskBuffers = false;
    if (m_portalTransform) {
        currentModel->setPortalTransform(*m_portalTransform);
        if (m_portalAction == WebCore::PortalActionKind::Orbit && m_orbitSimulator)
            currentModel->setRotation([m_orbitSimulator currentYaw], [m_orbitSimulator currentPitch]);
        if (!m_portalChildQuads.isEmpty())
            currentModel->setPortalChildQuads(Vector<PortalChildQuad> { m_portalChildQuads });
        if (m_selectedPortalChildRootNodeID) {
            currentModel->setSelectedPortalChild(m_selectedPortalChildRootNodeID);
            ensureSelectionOcclusionMaskBuffers();
        }
    }
#endif

    m_environmentMapPushedToCurrentModel = false;
    pushEnvironmentMapToModel();

    return true;
}

static void trackResourceIDs(HashMap<String, WebModel::TypedResourceId>& tracked, const Vector<WebModel::TypedResourceId>& identifiers)
{
    for (auto& identifier : borrow(identifiers))
        tracked.add(identifier.value, identifier);
}

static void forgetResourceIDs(HashMap<String, WebModel::TypedResourceId>& tracked, const Vector<WebModel::TypedResourceId>& removals)
{
    for (auto& identifier : borrow(removals))
        tracked.remove(identifier.value);
}

void WebModelPlayer::setLoaderCallbacks(WebCore::NodeIdentifier nodeID, WKBridgeModelLoader *loader)
{
    auto dispatch = [weakThis = ThreadSafeWeakPtr { *this }, weakLoader = WeakObjCPtr<WKBridgeModelLoader> { loader }, nodeID](auto* request, auto&& task) {
        ensureOnMainThread([weakThis, weakLoader, nodeID, request = RetainPtr { request }, task = WTF::move(task)] {
            RefPtr protectedThis { weakThis };
            RetainPtr loader = weakLoader.get();
            if (!protectedThis || !loader)
                return;

            if (CheckedPtr hosted = protectedThis->hostedModel(nodeID); hosted && hosted->loader == loader)
                task(*protectedThis, *hosted, request.get());

            [loader requestCompleted:request.get()];
            protectedThis->startUpdateLoopIfNeeded();
        });
    };

    [loader setCallbacksWithModelUpdatedCallback:^(NSArray<WKBridgeUpdateMesh *> *updateRequest) {
        dispatch(updateRequest, [nodeID](WebModelPlayer& player, HostedModel& hosted, NSArray<WKBridgeUpdateMesh *> *updateRequest) {
            RefPtr model = player.m_currentModel;
            if (!model)
                return;

            auto descriptors = makeVector(updateRequest, [](WKBridgeUpdateMesh *update) {
                return std::optional { convert(update) };
            });
            trackResourceIDs(hosted.meshIDs, descriptors.map([](auto& descriptor) {
                return descriptor.identifier;
            }));
            model->updateModel(nodeID, WTF::move(descriptors));

            if (RefPtr client = player.m_client; client && !hosted.didFinishLoading) {
                hosted.didFinishLoading = true;
                [hosted.loader setLoop:hosted.isLooping];
                if (auto animationStateToRestore = std::exchange(hosted.animationStateToRestore, std::nullopt)) {
                    player.play(nodeID, hosted, !animationStateToRestore->paused());
                    [hosted.loader setCurrentTime:std::clamp(animationStateToRestore->currentTime().seconds(), 0.0, [hosted.loader duration])];
#if ENABLE(SPATIAL_PORTAL)
                    player.pushAnchoredPortalChildTransforms(nodeID);
#endif
                } else if (hosted.autoplay && hosted.pauseState == HostedModel::PauseState::None)
                    player.play(nodeID, hosted, true);
                hosted.pendingClientFinishLoadingNotification = true;
            }

            player.setStageMode(player.m_stageMode);
        });
    } textureUpdatedCallback:^(NSArray<WKBridgeUpdateTexture *> *updateTexture) {
        dispatch(updateTexture, [](WebModelPlayer& player, HostedModel& hosted, NSArray<WKBridgeUpdateTexture *> *updateTexture) {
            RefPtr model = player.m_currentModel;
            if (!model)
                return;

            auto descriptors = makeVector(updateTexture, [](WKBridgeUpdateTexture *update) {
                return std::optional { convert(update) };
            });
            trackResourceIDs(hosted.textureIDs, descriptors.map([](auto& descriptor) {
                return descriptor.identifier;
            }));
            model->updateTexture(WTF::move(descriptors));
        });
    } materialUpdatedCallback:^(NSArray<WKBridgeUpdateMaterial *> *updateMaterial) {
        dispatch(updateMaterial, [](WebModelPlayer& player, HostedModel& hosted, NSArray<WKBridgeUpdateMaterial *> *updateMaterial) {
            RefPtr model = player.m_currentModel;
            if (!model)
                return;

            auto descriptors = makeVector(updateMaterial, [](WKBridgeUpdateMaterial *update) {
                return std::optional { convert(update) };
            });
            trackResourceIDs(hosted.materialIDs, descriptors.map([](auto& descriptor) {
                return descriptor.identifier;
            }));
            model->updateMaterial(WTF::move(descriptors));
        });
    } processRemovalsCallback:^(WKBridgeRemovals *removals) {
        dispatch(removals, [](WebModelPlayer& player, HostedModel& hosted, WKBridgeRemovals *removals) {
            auto meshRemovals = convert<WKBridgeTypedResourceId, WebModel::TypedResourceId>(removals.meshRemovals);
            auto materialRemovals = convert<WKBridgeTypedResourceId, WebModel::TypedResourceId>(removals.materialRemovals);
            auto textureRemovals = convert<WKBridgeTypedResourceId, WebModel::TypedResourceId>(removals.textureRemovals);

            forgetResourceIDs(hosted.meshIDs, meshRemovals);
            forgetResourceIDs(hosted.materialIDs, materialRemovals);
            forgetResourceIDs(hosted.textureIDs, textureRemovals);

            if (RefPtr model = player.m_currentModel) {
                model->processRemovals(WTF::move(meshRemovals), WTF::move(materialRemovals), WTF::move(textureRemovals), [](bool) {
                });
            }
        });
    }];
}

void WebModelPlayer::load(WebCore::NodeIdentifier nodeID, WebCore::Model& modelSource, WebCore::LayoutSize size, bool)
{
    if (CheckedPtr hosted = hostedModel(nodeID))
        hosted->animationStateToRestore = std::nullopt;

    loadHostedModel(nodeID, modelSource, size);
}

void WebModelPlayer::loadHostedModel(WebCore::NodeIdentifier nodeID, WebCore::Model& modelSource, WebCore::LayoutSize size)
{
    if (!ensureModelBacking(size))
        return;

    Ref protectedThis { *this };
    CheckedRef hosted = ensureHostedModel(nodeID);
    removeHostedModelResources(nodeID, hosted);
    hosted->didFinishLoading = false;
    hosted->pendingClientFinishLoadingNotification = false;
    hosted->pauseState = HostedModel::PauseState::None;

#if HAVE(SUPPORT_HDR_DISPLAY) && ENABLE(PIXEL_FORMAT_RGBA16F)
    hosted->cachedModelSource = &modelSource;
#endif

    hosted->loader = adoptNS([allocWKBridgeModelLoaderInstance() initWithGPUFamily:MTLGPUFamilyApple7]);
    setLoaderCallbacks(nodeID, hosted->loader.get());

#if ENABLE(SPATIAL_PORTAL)
    if (hosted->childTransform || hosted->anchorNode)
        pushPortalChildTransform(nodeID);
#endif

    hosted->retainedData = modelSource.data()->createNSData();
    RetainPtr surfaceColor = modelSource.surfaceColor() ? WebCore::cachedCGColor(*modelSource.surfaceColor()) : nullptr;
    if ([hosted->loader loadModel:hosted->retainedData.get() mimeType:modelSource.mimeType().createNSString().get() surfaceColor:surfaceColor.get()]) {
#if ENABLE(SPATIAL_PORTAL)
        pushAnchoredPortalChildTransforms(nodeID);
#endif
        startUpdateLoopIfNeeded();
    } else if (RefPtr client = m_client)
        client->didFailLoading(protectedThis.get(), nodeID, { });
}

void WebModelPlayer::removeHostedModelResources(WebCore::NodeIdentifier nodeID, HostedModel& hosted)
{
    auto meshIDs = copyToVector(std::exchange(hosted.meshIDs, { }).values());
    auto materialIDs = copyToVector(std::exchange(hosted.materialIDs, { }).values());
    auto textureIDs = copyToVector(std::exchange(hosted.textureIDs, { }).values());

    if (RefPtr model = m_currentModel) {
        if (!meshIDs.isEmpty() || !materialIDs.isEmpty() || !textureIDs.isEmpty()) {
            model->processRemovals(WTF::move(meshIDs), WTF::move(materialIDs), WTF::move(textureIDs), [](bool) {
            });
        }
        model->removeModel(nodeID);
    }

    hosted.loader = nil;
    hosted.retainedData = nil;
}

void WebModelPlayer::unload(WebCore::NodeIdentifier nodeID)
{
    auto hosted = m_hostedModels.take(nodeID);
    if (!hosted)
        return;

    removeHostedModelResources(nodeID, *hosted);

    if (m_hostedModels.isEmpty() && !hasPromotedDOMContent()) {
        releaseModelResources();
        return;
    }

#if ENABLE(SPATIAL_PORTAL)
    pushAnchoredPortalChildTransforms(nodeID);
#endif

    notifyEntityTransformUpdated();
    startUpdateLoopIfNeeded();
}

void WebModelPlayer::notifyEntityTransformUpdated()
{
#if ENABLE(SPATIAL_PORTAL)
    if (isSpatialPortal()) {
        m_needsEntityTransformNotification = false;
        notifyPortalTransformUpdated();
        return;
    }
#endif

    RefPtr model = m_currentModel;
    RefPtr client { m_client };
    if (!model || !client || !model->entityTransform())
        return;

    m_needsEntityTransformNotification = false;
    auto transform = WebCore::TransformationMatrix(static_cast<simd_float4x4>(*model->entityTransform()));
    for (auto nodeID : copyToVector(m_hostedModels.keys()))
        client->didUpdateEntityTransform(*this, nodeID, transform);
}

void WebModelPlayer::sizeDidChange(WebCore::LayoutSize size)
{
#if ENABLE(SPATIAL_PORTAL)
    if (isSpatialPortal()) {
        m_portalLayoutSize = size;
        if (!m_currentModel) {
            ensurePortalContentBacking();
            return;
        }
    }
#endif

    RefPtr currentModel = m_currentModel;
    if (!currentModel || !m_page)
        return;

    RefPtr document = clientDocument();
    if (!document)
        return;

    auto cssSize = size;
    auto newPixelSize = clampedModelBackingPixelSize(cssSize, document->deviceScaleFactor());
    if (newPixelSize.isEmpty())
        return;

    if (m_isResizingRenderBuffers) {
        m_pendingResizeLayoutSize = cssSize;
        currentModel->setViewportSize(cssSize.width().toFloat(), cssSize.height().toFloat());
        notifyEntityTransformUpdated();
        return;
    }

    if (newPixelSize == m_currentPixelSize)
        return;

    m_currentPixelSize = newPixelSize;
    m_isResizingRenderBuffers = true;
#if HAVE(SUPPORT_HDR_DISPLAY) && ENABLE(PIXEL_FORMAT_RGBA16F)
    m_lastLayoutSize = cssSize;
#endif

    currentModel->sizeDidChange(newPixelSize.width(), newPixelSize.height(), [protectedThis = protect(*this), expectedModel = currentModel, requestedSize = newPixelSize](Vector<MachSendRight>&& newBuffers) {
        if (protectedThis->m_currentModel != expectedModel)
            return;

        protectedThis->m_isResizingRenderBuffers = false;
        auto pendingSize = std::exchange(protectedThis->m_pendingResizeLayoutSize, std::nullopt);

        if (!newBuffers.isEmpty() && requestedSize == protectedThis->m_currentPixelSize) {
            ++protectedThis->m_displayBufferGeneration;
            protectedThis->m_displayBuffers = WTF::move(newBuffers);
            protectedThis->m_renderTextureIndex = 0;
            protectedThis->m_displayTextureIndex = 0;
            protectedThis->m_committedDisplayTextureIndex = std::nullopt;
            protectedThis->m_hasRenderedFrame = false;
            protectedThis->startUpdateLoopIfNeeded();
        }

        if (pendingSize)
            protectedThis->sizeDidChange(*pendingSize);
    });

#if ENABLE(SPATIAL_PORTAL)
    m_hasRenderedSelectionMask = false;
    if (RefPtr selectionLayer = m_portalSelectionLayer)
        selectionLayer->setMaskLayer(nullptr);
    if (m_selectedPortalChildRootNodeID || !m_selectionMaskDisplayBuffers.isEmpty()) {
        m_selectionMaskDisplayBuffers.clear();
        m_selectionMaskBuffersSize = { };
        m_isAllocatingSelectionMaskBuffers = false;
        if (m_selectedPortalChildRootNodeID)
            ensureSelectionOcclusionMaskBuffers();
    }
#endif

    if (RefPtr model = m_currentModel)
        model->setViewportSize(cssSize.width().toFloat(), cssSize.height().toFloat());
    notifyEntityTransformUpdated();
}

void WebModelPlayer::enterFullscreen()
{
}

void WebModelPlayer::handleMouseDown(const WebCore::LayoutPoint& startingPoint, MonotonicTime timestamp)
{
    m_initialPoint = startingPoint;
    if (!m_orbitSimulator) {
        lazyInitialize(m_orbitSimulator, adoptNS([[WKStageModeOrbitSimulator alloc] init]));
#if ENABLE(SPATIAL_PORTAL)
        if (isSpatialPortal())
            [m_orbitSimulator setSettlesPitch:NO];
        else
#endif
        // Seed from the current pose so a gesture after reload doesn't snap to default.
        if (RefPtr model = m_currentModel) {
            if (auto transform = model->entityTransform()) {
                auto matrix = static_cast<simd_float4x4>(*transform);
                simd_float3 c0 = simd_normalize(simd_make_float3(matrix.columns[0]));
                simd_float3 c1 = simd_normalize(simd_make_float3(matrix.columns[1]));
                simd_float3 c2 = simd_normalize(simd_make_float3(matrix.columns[2]));
                [m_orbitSimulator setCurrentYaw:std::atan2(-c2.x, c0.x) pitch:std::atan2(-c1.z, c1.y)];
            }
        }
    }
    [m_orbitSimulator gestureDidBeginWithTimestamp:timestamp.secondsSinceEpoch().value()];
    startUpdateLoopIfNeeded();
}

void WebModelPlayer::handleMouseMove(const WebCore::LayoutPoint& currentPoint, MonotonicTime timestamp)
{
    if (!m_initialPoint)
        return;

    static constexpr float kDefaultDragToRotationMultiplier = 0.005;
    static float kDragToRotationMultiplier = [] {
        auto factor = [[NSUserDefaults standardUserDefaults] floatForKey:@"WebKitModelDragToRotationMultiplier"];
        return kDefaultDragToRotationMultiplier * (factor > 0 ? factor : 1.0f);
    }();

    float totalDeltaX = static_cast<float>(m_initialPoint->x() - currentPoint.x()) * kDragToRotationMultiplier;
    float totalDeltaY = static_cast<float>(currentPoint.y() - m_initialPoint->y()) * kDragToRotationMultiplier;

    RetainPtr orbitSimulator = m_orbitSimulator;
    if (!orbitSimulator)
        return;

    [orbitSimulator gestureDidUpdateWithDeltaX:totalDeltaX deltaY:totalDeltaY timestamp:timestamp.secondsSinceEpoch().value()];
    requestRenderForStateChange();
}

bool WebModelPlayer::supportsMouseInteraction()
{
    return true;
}

void WebModelPlayer::handleMouseUp(const WebCore::LayoutPoint&, MonotonicTime timestamp)
{
    m_initialPoint = std::nullopt;
    if (RetainPtr orbitSimulator = m_orbitSimulator) {
        [orbitSimulator gestureDidEndWithTimestamp:timestamp.secondsSinceEpoch().value()];
        startUpdateLoopIfNeeded();
    }
}

void WebModelPlayer::getCamera(CompletionHandler<void(std::optional<WebCore::HTMLModelElementCamera>&&)>&&)
{
}

void WebModelPlayer::setCamera(WebCore::HTMLModelElementCamera, CompletionHandler<void(bool success)>&&)
{
}

void WebModelPlayer::isPlayingAnimation(WebCore::NodeIdentifier, CompletionHandler<void(std::optional<bool>&&)>&&)
{
}

void WebModelPlayer::setAnimationIsPlaying(WebCore::NodeIdentifier, bool, CompletionHandler<void(bool success)>&&)
{
}

void WebModelPlayer::isLoopingAnimation(WebCore::NodeIdentifier nodeID, CompletionHandler<void(std::optional<bool>&&)>&& completion)
{
    CheckedPtr hosted = hostedModel(nodeID);
    completion(hosted ? std::optional { hosted->isLooping } : std::nullopt);
}

void WebModelPlayer::setIsLoopingAnimation(WebCore::NodeIdentifier nodeID, bool shouldLoop, CompletionHandler<void(bool success)>&& completion)
{
    setLoop(nodeID, shouldLoop);
    completion(shouldLoop);
}

void WebModelPlayer::animationDuration(WebCore::NodeIdentifier nodeID, CompletionHandler<void(std::optional<Seconds>&&)>&& completion)
{
    completion(Seconds(duration(nodeID)));
}

void WebModelPlayer::animationCurrentTime(WebCore::NodeIdentifier, CompletionHandler<void(std::optional<Seconds>&&)>&&)
{
}

void WebModelPlayer::setAnimationCurrentTime(WebCore::NodeIdentifier, Seconds, CompletionHandler<void(bool success)>&&)
{
}

void WebModelPlayer::updateScene()
{
}

WebCore::ModelPlayerAccessibilityChildren WebModelPlayer::accessibilityChildren()
{
    return { };
}

WebCore::ModelPlayerIdentifier WebModelPlayer::identifier() const
{
    return m_id;
}

bool WebModelPlayer::isPlaceholder() const
{
    return !m_currentModel;
}

void WebModelPlayer::configureGraphicsLayer(WebCore::GraphicsLayer& graphicsLayer, WebCore::ModelPlayerGraphicsLayerConfiguration&& configuration)
{
    m_graphicsLayer = graphicsLayer;
    graphicsLayer.setContentsDisplayDelegate(contentsDisplayDelegate(), WebCore::GraphicsLayer::ContentsLayerPurpose::Canvas);
}

void WebModelPlayer::adoptContentsDisplayDelegateFrom(WebCore::ModelPlayer& previousPlayer)
{
    auto* webPrevious = dynamicDowncast<WebModelPlayer>(previousPlayer);
    if (!webPrevious)
        return;

    RefPtr delegate = std::exchange(webPrevious->m_contentsDisplayDelegate, nullptr);
    if (!delegate)
        return;

    delegate->setModelPlayer(*this);
    m_contentsDisplayDelegate = WTF::move(delegate);
}

const MachSendRight* WebModelPlayer::displayBuffer() const
{
    if (m_displayTextureIndex >= m_displayBuffers.size())
        return nullptr;

    return &m_displayBuffers[m_displayTextureIndex];
}

RefPtr<WebCore::ImageBuffer> WebModelPlayer::snapshotCurrentFrame(const WebCore::FloatSize& deviceSize, const WebCore::ColorSpace& colorSpace)
{
    RefPtr currentModel { m_currentModel };
    if (!currentModel || !m_hasRenderedFrame || m_displayTextureIndex >= m_displayBuffers.size())
        return nullptr;

    RefPtr corePage { m_page };
    if (!corePage)
        return nullptr;

    RefPtr imageBuffer { WebCore::ImageBuffer::create(deviceSize, WebCore::RenderingMode::Accelerated, WebCore::RenderingPurpose::Snapshot, 1, colorSpace, WebCore::PixelFormat::BGRA8, &corePage->chrome()) };
    if (!imageBuffer)
        return nullptr;

    RefPtr image = currentModel->copyNativeImage(m_displayTextureIndex);
    if (!image)
        return nullptr;

    auto& context = imageBuffer->context();
    WebCore::GraphicsContextStateSaver stateSaver(context);
    context.setImageInterpolationQuality(WebCore::InterpolationQuality::DoNotInterpolate);
    context.drawNativeImage(*image, WebCore::FloatRect { { }, imageBuffer->logicalSize() }, WebCore::FloatRect { { }, image->size() }, { WebCore::CompositeOperator::Copy });
    return imageBuffer;
}

WebCore::GraphicsLayerContentsDisplayDelegate* WebModelPlayer::contentsDisplayDelegate()
{
    if (auto buffer = displayBuffer(); !m_contentsDisplayDelegate && buffer) {
        RefPtr modelDisplayDelegate = ModelDisplayBufferDisplayDelegate::create(*this);
        m_contentsDisplayDelegate = modelDisplayDelegate;
        modelDisplayDelegate->setDisplayBuffer(*buffer, m_displayTextureIndex);
#if HAVE(SUPPORT_HDR_DISPLAY) && ENABLE(PIXEL_FORMAT_RGBA16F)
        if (m_dynamicRangeLimit == WebCore::PlatformDynamicRangeLimit::standard())
            modelDisplayDelegate->setContentsFormat(WebCore::ContentsFormat::RGBA8);
#endif
    }

    return m_contentsDisplayDelegate.get();
}

bool WebModelPlayer::simulate(float elapsedTime)
{
    RefPtr model = m_currentModel;
    if (!model)
        return false;

    RetainPtr orbitSimulator = m_orbitSimulator;
    if (!orbitSimulator)
        return false;

    bool isGestureActive = m_initialPoint.has_value();
    bool wasActive = [orbitSimulator isActive];
    bool inertiaActive = [orbitSimulator stepWithElapsedTime:elapsedTime];
    if (isGestureActive || inertiaActive || wasActive) {
        float yaw = [orbitSimulator currentYaw];
        float pitch = [orbitSimulator currentPitch];
        model->setRotation(yaw, pitch);
        m_needsEntityTransformNotification = true;
        return isGestureActive || inertiaActive;
    }
    return false;
}

void WebModelPlayer::setPlaybackRate(WebCore::NodeIdentifier nodeID, double newRate, CompletionHandler<void(double effectivePlaybackRate)>&& completion)
{
    CheckedRef hosted = ensureHostedModel(nodeID);
    hosted->playbackRate = newRate;
    if (auto& animationStateToRestore = hosted->animationStateToRestore; animationStateToRestore && animationStateToRestore->effectivePlaybackRate() != newRate) {
        animationStateToRestore->setCurrentTime(animationStateToRestore->currentTime(), MonotonicTime::now());
        animationStateToRestore->setPlaybackRate(newRate);
    }
    startUpdateLoopIfNeeded();
    completion(newRate);
}

void WebModelPlayer::frameDisplayed(std::optional<uint32_t> displayedBufferIndex)
{
    m_committedDisplayTextureIndex = displayedBufferIndex;
    transitionUpdateLoop(UpdateLoopEvent::FrameDisplayed);
}

std::optional<uint32_t> WebModelPlayer::nextFreeRenderTextureIndex() const
{
    size_t count = m_displayBuffers.size();
    if (!count)
        return std::nullopt;

    if (!m_hasRenderedFrame || count == 1)
        return m_renderTextureIndex % count;

    for (size_t offset = 0; offset < count; ++offset) {
        uint32_t candidate = (m_renderTextureIndex + offset) % count;
        if (candidate == m_displayTextureIndex)
            continue;
        if (m_committedDisplayTextureIndex && candidate == *m_committedDisplayTextureIndex)
            continue;
        return candidate;
    }

    return std::nullopt;
}

void WebModelPlayer::transitionUpdateLoop(UpdateLoopEvent event)
{
    auto scheduleTask = [&] {
        if (!m_page)
            return false;

        RefPtr document = clientDocument();
        if (!document)
            return false;

        m_updateLoopState = UpdateLoopState::Scheduled;
        document->queueTask(WebCore::TaskSource::ModelElement, [protectedThis = protect(*this)] {
            protectedThis->update();
        });
        return true;
    };

    switch (event) {
    case UpdateLoopEvent::RequestUpdate:
        switch (m_updateLoopState) {
        case UpdateLoopState::Idle:
            scheduleTask();
            break;
        case UpdateLoopState::RenderingOnce:
            m_updateLoopState = UpdateLoopState::RenderingContinuous;
            break;
        case UpdateLoopState::AwaitingDisplay:
            if (m_hasPendingStateUpdate && nextFreeRenderTextureIndex())
                scheduleTask();
            break;
        case UpdateLoopState::Scheduled:
        case UpdateLoopState::RenderingContinuous:
            break;
        }
        break;
    case UpdateLoopEvent::BeginUpdate:
        m_hasPendingStateUpdate = false;
        if (m_updateLoopState == UpdateLoopState::Scheduled)
            m_updateLoopState = UpdateLoopState::RenderingOnce;
        break;
    case UpdateLoopEvent::RenderCompleted:
        switch (m_updateLoopState) {
        case UpdateLoopState::RenderingOnce:
            m_updateLoopState = UpdateLoopState::Idle;
            break;
        case UpdateLoopState::RenderingContinuous:
            if (m_hasPendingStateUpdate && nextFreeRenderTextureIndex()) {
                if (!scheduleTask())
                    m_updateLoopState = UpdateLoopState::Idle;
            } else
                m_updateLoopState = UpdateLoopState::AwaitingDisplay;
            break;
        case UpdateLoopState::Idle:
        case UpdateLoopState::Scheduled:
        case UpdateLoopState::AwaitingDisplay:
            break;
        }
        break;
    case UpdateLoopEvent::RenderSkipped:
        switch (m_updateLoopState) {
        case UpdateLoopState::RenderingOnce:
            m_updateLoopState = UpdateLoopState::Idle;
            break;
        case UpdateLoopState::RenderingContinuous:
            if (m_hasRenderedFrame && m_displayBuffers.size() > 1 && !nextFreeRenderTextureIndex())
                m_updateLoopState = UpdateLoopState::AwaitingDisplay;
            else if (!scheduleTask())
                m_updateLoopState = UpdateLoopState::Idle;
            break;
        case UpdateLoopState::Idle:
        case UpdateLoopState::Scheduled:
        case UpdateLoopState::AwaitingDisplay:
            break;
        }
        break;
    case UpdateLoopEvent::RetryRender:
        switch (m_updateLoopState) {
        case UpdateLoopState::RenderingOnce:
        case UpdateLoopState::RenderingContinuous:
            if (!scheduleTask())
                m_updateLoopState = UpdateLoopState::Idle;
            break;
        case UpdateLoopState::Idle:
        case UpdateLoopState::Scheduled:
        case UpdateLoopState::AwaitingDisplay:
            break;
        }
        break;
    case UpdateLoopEvent::FrameDisplayed:
        if (m_updateLoopState == UpdateLoopState::AwaitingDisplay && !scheduleTask())
            m_updateLoopState = UpdateLoopState::Idle;
        break;
    case UpdateLoopEvent::Stop:
        switch (m_updateLoopState) {
        case UpdateLoopState::Scheduled:
        case UpdateLoopState::AwaitingDisplay:
            m_updateLoopState = UpdateLoopState::Idle;
            break;
        case UpdateLoopState::RenderingContinuous:
            m_updateLoopState = UpdateLoopState::RenderingOnce;
            break;
        case UpdateLoopState::Idle:
        case UpdateLoopState::RenderingOnce:
            break;
        }
        break;
    case UpdateLoopEvent::Reset:
        m_hasPendingStateUpdate = false;
        m_updateLoopState = UpdateLoopState::Idle;
        break;
    }
}

void WebModelPlayer::startUpdateLoopIfNeeded()
{
    transitionUpdateLoop(UpdateLoopEvent::RequestUpdate);
}

void WebModelPlayer::requestRenderForStateChange()
{
    m_hasPendingStateUpdate = true;
    transitionUpdateLoop(UpdateLoopEvent::RequestUpdate);
}

void WebModelPlayer::update()
{
    if (m_updateLoopState != UpdateLoopState::Scheduled)
        return;

    transitionUpdateLoop(UpdateLoopEvent::BeginUpdate);

    if (m_hostedModels.isEmpty() && !hasPromotedDOMContent()) {
        transitionUpdateLoop(UpdateLoopEvent::Reset);
        return;
    }

    auto now = MonotonicTime::now();
    float elapsed = m_lastUpdateTime ? static_cast<float>((now - m_lastUpdateTime).seconds()) : (1.f / 60.f);
    float elapsedTime = std::clamp(elapsed, 1.f / 120.f, 1.f / 15.f);
    m_lastUpdateTime = now;

    bool stageModeActive = simulate(elapsedTime);
    bool everyChildIsAtRest = true;
    bool didReachEnd = false;

    for (auto nodeID : copyToVector(m_hostedModels.keys())) {
        CheckedPtr hosted = hostedModel(nodeID);
        if (!hosted || !hosted->loader)
            continue;

        bool wasPlaying = hosted->isPlaying();
        RetainPtr loader = hosted->loader;
        float timeDelta = wasPlaying ? static_cast<float>(hosted->playbackRate) * elapsedTime : 0.f;
        hosted = nullptr;

        [loader update:timeDelta];

        hosted = hostedModel(nodeID);
        if (!hosted)
            continue;

#if ENABLE(SPATIAL_PORTAL)
        if (wasPlaying)
            pushAnchoredPortalChildTransforms(nodeID);
#endif

        if (wasPlaying && hosted->didFinishLoading && !hosted->isLooping) {
            double currentTime = [loader currentTime];
            bool reachedEnd = hosted->playbackRate < 0 ? currentTime <= 0 : currentTime >= [loader duration];
            if (reachedEnd) {
                hosted->pauseState = HostedModel::PauseState::Paused;
                didReachEnd = true;
            }
        }

        if (hosted->isPlaying())
            everyChildIsAtRest = false;
    }

    if (didReachEnd)
        updateMeshPlayState();

#if ENABLE(SPATIAL_PORTAL)
    if (m_portalPromotedChildrenNeedResolution)
        resolvePortalPromotedChildren();

    bool promotedChildrenAreAnimating = false;
    if (hasPromotedDOMContent()) {
        if (RefPtr client = m_client)
            promotedChildrenAreAnimating = client->willRenderPortalFrame(*this);
    }
#endif

    bool didStartRender = render();

#if ENABLE(SPATIAL_PORTAL)
    if (m_portalContentBufferFrames)
        --m_portalContentBufferFrames;

    bool shouldKeepRunning = !everyChildIsAtRest || stageModeActive || m_portalContentBufferFrames || m_portalPromotedChildrenNeedResolution || promotedChildrenAreAnimating;
#else
    bool shouldKeepRunning = !everyChildIsAtRest || stageModeActive;
#endif
    if (shouldKeepRunning)
        transitionUpdateLoop(UpdateLoopEvent::RequestUpdate);

    if (!didStartRender)
        transitionUpdateLoop(UpdateLoopEvent::RenderSkipped);

    if (m_needsEntityTransformNotification)
        notifyEntityTransformUpdated();
}

bool WebModelPlayer::hasAnyLoadedChild() const
{
    return std::ranges::any_of(m_hostedModels.values(), [](auto& hosted) {
        return hosted->didFinishLoading;
    });
}

bool WebModelPlayer::render()
{
    if (!hasAnyLoadedChild() && !hasPromotedDOMContent())
        return false;

    RefPtr currentModel = m_currentModel;
    if (!currentModel || m_displayBuffers.isEmpty())
        return false;

    auto nextTextureIndex = nextFreeRenderTextureIndex();
    if (!nextTextureIndex)
        return false;
    uint32_t textureIndex = *nextTextureIndex;

#if ENABLE(SPATIAL_PORTAL)
    m_inFlightPortalChildren.clear();
    for (auto& quad : borrow(m_portalChildQuads)) {
        if (!m_inFlightPortalChildren.contains(quad.rootNodeID))
            m_inFlightPortalChildren.append(quad.rootNodeID);
    }
    std::optional<WebCore::NodeIdentifier> renderedSelectedChild;
    if (m_selectedPortalChildRootNodeID && m_selectionMaskBuffersSize == m_currentPixelSize && textureIndex < m_selectionMaskDisplayBuffers.size())
        renderedSelectedChild = m_selectedPortalChildRootNodeID;
#endif

    uint64_t bufferGeneration = m_displayBufferGeneration;
    currentModel->render(textureIndex, [protectedThis = protect(*this), expectedModel = currentModel, bufferGeneration, textureIndex
#if ENABLE(SPATIAL_PORTAL)
        , renderedSelectedChild
#endif
    ](bool result) mutable {
        protectedThis->ensureOnMainThreadWithProtectedThis([expectedModel = WTF::move(expectedModel), bufferGeneration, result, textureIndex
#if ENABLE(SPATIAL_PORTAL)
            , renderedSelectedChild
#endif
        ](Ref<WebModelPlayer> protectedThis) {
            if (protectedThis->m_currentModel != expectedModel)
                return;
            if (protectedThis->m_displayBufferGeneration != bufferGeneration) {
                protectedThis->transitionUpdateLoop(UpdateLoopEvent::RenderSkipped);
                return;
            }
            if (!result) {
                protectedThis->notifyClientDidFinishLoading();
#if ENABLE(SPATIAL_PORTAL)
                protectedThis->retryRenderForPortalContent();
#else
                protectedThis->transitionUpdateLoop(UpdateLoopEvent::Reset);
#endif
                return;
            }

#if ENABLE(SPATIAL_PORTAL)
            protectedThis->m_portalRenderRetries = 0;
            bool isFirstFrame = !protectedThis->m_hasRenderedFrame;
#endif
            protectedThis->m_displayTextureIndex = textureIndex;
            if (!protectedThis->m_displayBuffers.isEmpty())
                protectedThis->m_renderTextureIndex = (textureIndex + 1) % protectedThis->m_displayBuffers.size();
            protectedThis->m_hasRenderedFrame = true;
            if (auto* machSendRight = protectedThis->displayBuffer(); machSendRight && protectedThis->contentsDisplayDelegate()) {
                Ref delegate = *protectedThis->m_contentsDisplayDelegate;
#if HAVE(SUPPORT_HDR_DISPLAY) && ENABLE(PIXEL_FORMAT_RGBA16F)
                // Apply the contents format together with the new display buffer so the
                // layer's format always matches the IOSurface being shown. This is what
                // completes the deferred format swap when the model is reloaded due to
                // a dynamic-range-limit change.
                delegate->setContentsFormat(contentsFormatForDynamicRange(protectedThis->m_usingStandardDynamicRange));
#endif
                delegate->setDisplayBuffer(*machSendRight, textureIndex);
#if HAVE(SUPPORT_HDR_DISPLAY) && ENABLE(PIXEL_FORMAT_RGBA16F)
                protectedThis->updateScreenHeadroomFromPage();
#endif
            }

#if ENABLE(SPATIAL_PORTAL)
            if (renderedSelectedChild && renderedSelectedChild == protectedThis->m_selectedPortalChildRootNodeID && textureIndex < protectedThis->m_selectionMaskDisplayBuffers.size()) {
                if (!protectedThis->m_selectionMaskDisplayDelegate)
                    protectedThis->m_selectionMaskDisplayDelegate = ModelDisplayBufferDisplayDelegate::create(protectedThis.get(), 1, false);
                Ref maskDelegate = *protectedThis->m_selectionMaskDisplayDelegate;
                maskDelegate->setContentsFormat(WebCore::ContentsFormat::RGBA8);
                maskDelegate->setDisplayBuffer(borrow(protectedThis->m_selectionMaskDisplayBuffers)[textureIndex]);
                protectedThis->m_hasRenderedSelectionMask = true;
                if (RefPtr maskLayer = protectedThis->m_portalSelectionMaskLayer) {
                    maskLayer->setContentsDisplayDelegate(maskDelegate.ptr(), WebCore::GraphicsLayer::ContentsLayerPurpose::Canvas);
                    maskLayer->setContentsNeedsDisplay();
                    if (RefPtr selectionLayer = protectedThis->m_portalSelectionLayer) {
                        selectionLayer->setMaskLayer(maskLayer.copyRef());
                        selectionLayer->setContentsNeedsDisplay();
                    }
                }
            }
#endif

            protectedThis->notifyClientDidFinishLoading();

#if ENABLE(SPATIAL_PORTAL)
            protectedThis->setDisplayedPortalChildren(WTF::move(protectedThis->m_inFlightPortalChildren));
            if (isFirstFrame && protectedThis->hasPromotedDOMContent()) {
                if (RefPtr client = protectedThis->m_client)
                    client->didUpdate(protectedThis.get());
            }
#endif
            protectedThis->transitionUpdateLoop(UpdateLoopEvent::RenderCompleted);
            if (!protectedThis->scheduleDisplayUpdate())
                protectedThis->frameDisplayed(textureIndex);
        });
    });

    return true;
}

bool WebModelPlayer::scheduleDisplayUpdate()
{
    if (RefPtr graphicsLayer = m_graphicsLayer) {
        graphicsLayer->setContentsNeedsDisplay();
        return true;
    }
    return false;
}

void WebModelPlayer::notifyClientDidFinishLoading()
{
    RefPtr client { m_client };
    if (!client)
        return;

    Ref protectedThis { *this };
    bool notifiedAnyone = false;

    for (auto nodeID : copyToVector(m_hostedModels.keys())) {
        {
            CheckedPtr hosted = hostedModel(nodeID);
            if (!hosted || !hosted->pendingClientFinishLoadingNotification)
                continue;

            hosted->pendingClientFinishLoadingNotification = false;
        }
        notifiedAnyone = true;

        client->didFinishLoading(protectedThis, nodeID);

        if (m_currentModel) {
            auto [center, extents] = boundingBoxCenterAndExtents(nodeID);
            client->didUpdateBoundingBox(protectedThis, nodeID, center, extents);
        }
    }

    if (!notifiedAnyone)
        return;

    notifyEntityTransformUpdated();

    if (!m_environmentMapPushedToCurrentModel)
        pushEnvironmentMapToModel();
}

bool WebModelPlayer::supportsTransform(WebCore::TransformationMatrix transformationMatrix)
{
    if (m_stageMode != WebCore::StageModeOperation::None)
        return false;

    return RemoteMeshProxy::supportsTransform(transformationMatrix);
}

void WebModelPlayer::play(WebCore::NodeIdentifier nodeID, HostedModel& hosted, bool playing)
{
    if (!m_currentModel)
        return;

    if (playing && !hosted.isLooping && currentTime(nodeID) >= Seconds(duration(nodeID)))
        [hosted.loader setCurrentTime:0];

    hosted.pauseState = playing ? HostedModel::PauseState::Playing : HostedModel::PauseState::Paused;
    updateMeshPlayState();

    if (playing)
        startUpdateLoopIfNeeded();
}

void WebModelPlayer::updateMeshPlayState()
{
    RefPtr model = m_currentModel;
    if (!model)
        return;

    model->play(std::ranges::any_of(m_hostedModels.values(), [](auto& hosted) {
        return hosted->isPlaying();
    }));
}

void WebModelPlayer::setLoop(WebCore::NodeIdentifier nodeID, bool loop)
{
    CheckedRef hosted = ensureHostedModel(nodeID);
    if (hosted->isLooping == loop)
        return;

    hosted->isLooping = loop;
    if (hosted->animationStateToRestore)
        hosted->animationStateToRestore->setLoop(loop);
    [hosted->loader setLoop:loop];
    startUpdateLoopIfNeeded();
}

void WebModelPlayer::setAutoplay(WebCore::NodeIdentifier nodeID, bool autoplay)
{
    CheckedRef hosted = ensureHostedModel(nodeID);
    hosted->autoplay = autoplay;
    if (hosted->animationStateToRestore)
        hosted->animationStateToRestore->setAutoplay(autoplay);
}

void WebModelPlayer::setPaused(WebCore::NodeIdentifier nodeID, bool paused, CompletionHandler<void(bool succeeded)>&& completion)
{
    CheckedPtr hosted = hostedModel(nodeID);
    if (!hosted)
        return completion(false);

    if (auto& animationStateToRestore = hosted->animationStateToRestore) {
        if (animationStateToRestore->paused() != paused) {
            animationStateToRestore->setCurrentTime(animationStateToRestore->currentTime(), MonotonicTime::now());
            animationStateToRestore->setPaused(paused);
        }
    } else
        play(nodeID, *hosted, !paused);

    completion(m_currentModel && (paused || duration(nodeID) > 0));
}

bool WebModelPlayer::paused(WebCore::NodeIdentifier nodeID) const
{
    CheckedPtr hosted = hostedModel(nodeID);
    if (!hosted)
        return true;
    if (hosted->animationStateToRestore)
        return hosted->animationStateToRestore->paused();
    return !hosted->isPlaying();
}

Seconds WebModelPlayer::currentTime(WebCore::NodeIdentifier nodeID) const
{
    CheckedPtr hosted = hostedModel(nodeID);
    if (!hosted)
        return 0_s;
    if (hosted->animationStateToRestore)
        return hosted->animationStateToRestore->currentTime();
    if (!hosted->loader)
        return 0_s;
    return Seconds([hosted->loader currentTime]);
}

void WebModelPlayer::setCurrentTime(WebCore::NodeIdentifier nodeID, Seconds currentTime, CompletionHandler<void()>&& completion)
{
    double clamped = std::clamp(currentTime.seconds(), 0.0, duration(nodeID));
    if (CheckedPtr hosted = hostedModel(nodeID)) {
        if (hosted->animationStateToRestore)
            hosted->animationStateToRestore->setCurrentTime(Seconds(clamped), MonotonicTime::now());
        else {
            [hosted->loader setCurrentTime:clamped];
#if ENABLE(SPATIAL_PORTAL)
            pushAnchoredPortalChildTransforms(nodeID);
#endif
        }
    }
    startUpdateLoopIfNeeded();
    completion();
}

std::optional<WebCore::TransformationMatrix> WebModelPlayer::entityTransform(WebCore::NodeIdentifier nodeID) const
{
#if ENABLE(SPATIAL_PORTAL)
    if (isSpatialPortal()) {
        CheckedPtr hosted = hostedModel(nodeID);
        return hosted ? hosted->childTransform : std::nullopt;
    }
#else
    UNUSED_PARAM(nodeID);
#endif

#if PLATFORM(COCOA)
    if (RefPtr model = m_currentModel) {
        if (auto transform = model->entityTransform())
            return static_cast<simd_float4x4>(*transform);
    }
#endif
    return std::nullopt;
}

void WebModelPlayer::setStageMode(WebCore::StageModeOperation stageMode)
{
    m_stageMode = stageMode;
    if (RefPtr model = m_currentModel) {
        model->setStageMode(effectiveStageMode());
        notifyEntityTransformUpdated();
        startUpdateLoopIfNeeded();
    }
}

WebCore::StageModeOperation WebModelPlayer::effectiveStageMode() const
{
#if ENABLE(SPATIAL_PORTAL)
    if (m_portalAction == WebCore::PortalActionKind::Orbit)
        return WebCore::StageModeOperation::Orbit;
#endif
    return m_stageMode;
}

#if ENABLE(SPATIAL_PORTAL)
void WebModelPlayer::setPortalTransform(const WebCore::UsedPortalTransform& portalTransform)
{
    m_portalTransform = portalTransform;

    if (RefPtr model = m_currentModel) {
        model->setPortalTransform(portalTransform);
        notifyPortalTransformUpdated();
        requestRenderForStateChange();
    }
}

void WebModelPlayer::setPortalAction(WebCore::PortalActionKind kind)
{
    if (m_portalAction == kind)
        return;

    m_portalAction = kind;

    if (m_portalAction == WebCore::PortalActionKind::None) {
        [m_orbitSimulator reset];
        m_initialPoint = std::nullopt;
    }

    if (RefPtr model = m_currentModel) {
        model->setStageMode(effectiveStageMode());
        notifyPortalTransformUpdated();
        startUpdateLoopIfNeeded();
    }
}

std::optional<WebCore::FloatPoint> WebModelPlayer::portalOrbitRotation() const
{
    if (!m_orbitSimulator)
        return std::nullopt;
    return WebCore::FloatPoint { [m_orbitSimulator currentYaw], [m_orbitSimulator currentPitch] };
}

void WebModelPlayer::setPortalOrbitRotation(WebCore::FloatPoint rotation)
{
    if (!m_orbitSimulator) {
        lazyInitialize(m_orbitSimulator, adoptNS([[WKStageModeOrbitSimulator alloc] init]));
        [m_orbitSimulator setSettlesPitch:NO];
    }
    [m_orbitSimulator setCurrentYaw:rotation.x() pitch:rotation.y()];
    if (RefPtr model = m_currentModel) {
        model->setRotation(rotation.x(), rotation.y());
        notifyPortalTransformUpdated();
        startUpdateLoopIfNeeded();
    }
}

bool WebModelPlayer::hasPromotedDOMContent() const
{
    return isSpatialPortal() && !m_portalPromotedChildren.isEmpty();
}

bool WebModelPlayer::hostsPortalPromotedChild(WebCore::NodeIdentifier nodeID) const
{
    return m_displayedPortalChildren.contains(nodeID);
}

void WebModelPlayer::setDisplayedPortalChildren(Vector<WebCore::NodeIdentifier>&& nodeIDs)
{
    nodeIDs.removeAllMatching([&](auto rootNodeID) {
        return !m_portalChildQuads.containsIf([&](auto& quad) {
            return quad.rootNodeID == rootNodeID;
        });
    });

    if (m_displayedPortalChildren == nodeIDs)
        return;

    m_displayedPortalChildren = WTF::move(nodeIDs);

    if (RefPtr client = m_client)
        client->didUpdateHostedPortalChildren(*this);
}

void WebModelPlayer::configurePortalSelectionLayers(WebCore::GraphicsLayer* selectionLayer, WebCore::GraphicsLayer* selectionMaskLayer)
{
    m_portalSelectionLayer = selectionLayer;
    m_portalSelectionMaskLayer = selectionMaskLayer;

    if (selectionMaskLayer && m_selectionMaskDisplayDelegate)
        selectionMaskLayer->setContentsDisplayDelegate(m_selectionMaskDisplayDelegate.get(), WebCore::GraphicsLayer::ContentsLayerPurpose::Canvas);

    if (selectionLayer) {
        if (m_selectedPortalChildRootNodeID && m_hasRenderedSelectionMask && selectionMaskLayer)
            selectionLayer->setMaskLayer(RefPtr { selectionMaskLayer });
        else
            selectionLayer->setMaskLayer(nullptr);
    }
}

void WebModelPlayer::setSelectedPortalPromotedChild(std::optional<WebCore::NodeIdentifier> rootNodeID)
{
    if (m_selectedPortalChildRootNodeID == rootNodeID)
        return;

    m_selectedPortalChildRootNodeID = rootNodeID;
    m_hasRenderedSelectionMask = false;
    if (RefPtr selectionLayer = m_portalSelectionLayer)
        selectionLayer->setMaskLayer(nullptr);

    RefPtr model = m_currentModel;
    if (!model)
        return;

    model->setSelectedPortalChild(m_selectedPortalChildRootNodeID);
    if (!m_selectedPortalChildRootNodeID)
        return;

    ensureSelectionOcclusionMaskBuffers();
    m_portalContentBufferFrames = std::max(m_portalContentBufferFrames, 1u);
    startUpdateLoopIfNeeded();
}

void WebModelPlayer::ensureSelectionOcclusionMaskBuffers()
{
    if (m_currentPixelSize.isEmpty())
        return;
    if (m_selectionMaskBuffersSize == m_currentPixelSize && !m_selectionMaskDisplayBuffers.isEmpty())
        return;
    if (m_isAllocatingSelectionMaskBuffers)
        return;

    RefPtr model = m_currentModel;
    if (!model)
        return;

    m_isAllocatingSelectionMaskBuffers = true;
    auto requestedSize = m_currentPixelSize;
    model->updateSelectionOcclusionMaskBuffers(requestedSize.width(), requestedSize.height(), [protectedThis = protect(*this), requestedSize](Vector<MachSendRight>&& buffers) {
        protectedThis->m_isAllocatingSelectionMaskBuffers = false;
        if (requestedSize != protectedThis->m_currentPixelSize) {
            if (protectedThis->m_selectedPortalChildRootNodeID)
                protectedThis->ensureSelectionOcclusionMaskBuffers();
            return;
        }
        if (buffers.isEmpty())
            return;

        protectedThis->m_selectionMaskDisplayBuffers = WTF::move(buffers);
        protectedThis->m_selectionMaskBuffersSize = requestedSize;
        if (protectedThis->m_selectedPortalChildRootNodeID) {
            protectedThis->m_portalContentBufferFrames = std::max(protectedThis->m_portalContentBufferFrames, 1u);
            protectedThis->startUpdateLoopIfNeeded();
        }
    });
}

void WebModelPlayer::setPortalPromotedChildren(const Vector<WebCore::PortalPromotedChild>& children)
{
    m_portalPromotedChildren = children;
    m_portalRenderRetries = 0;
    resolvePortalPromotedChildren();
}

void WebModelPlayer::portalPromotedChildDidPaint()
{
    m_portalContentBufferFrames = portalContentBufferFrameCount;
#if ENABLE(VIDEO)
    if (m_portalPromotedChildren.containsIf([](auto& child) { return child.kind == WebCore::PortalHostedLayerKind::Video; }))
        m_portalPromotedChildrenNeedResolution = true;
#endif
    m_portalRenderRetries = 0;
    startUpdateLoopIfNeeded();
}

void WebModelPlayer::retryRenderForPortalContent()
{
    if (!hasPromotedDOMContent() || m_portalRenderRetries++ >= portalRenderRetryLimit) {
        transitionUpdateLoop(UpdateLoopEvent::Reset);
        return;
    }

    transitionUpdateLoop(UpdateLoopEvent::RetryRender);
}

std::optional<WebModelPlayer::PortalLayerBacking> WebModelPlayer::portalLayerBacking(WebCore::GraphicsLayer* layer)
{
    RefPtr graphicsLayer = dynamicDowncast<GraphicsLayerCARemote>(layer);
    if (!graphicsLayer)
        return std::nullopt;

    RefPtr platformLayer = dynamicDowncast<PlatformCALayerRemote>(graphicsLayer->platformCALayerIgnoringStructuralLayer());
    if (!platformLayer)
        return std::nullopt;

    CheckedPtr backingStore = platformLayer->backingStore();
    if (!backingStore || backingStore->type() != RemoteLayerBackingStoreType::IOSurface)
        return std::nullopt;

    if (platformLayer->contentsFormat() != WebCore::ContentsFormat::RGBA8) {
        platformLayer->setContentsFormat(WebCore::ContentsFormat::RGBA8);
        platformLayer->setNeedsDisplay();
        return std::nullopt;
    }

    auto bufferSet = backingStore->bufferSetIdentifier();
    if (!bufferSet)
        return std::nullopt;

    return PortalLayerBacking { *bufferSet, backingStore->isOpaque() };
}

void WebModelPlayer::resolvePortalPromotedChildren()
{
    if (m_hostedModels.isEmpty() && !hasPromotedDOMContent()) {
        m_portalChildQuads = { };
        m_portalPromotedChildrenNeedResolution = false;
        releaseModelResources();
        if (RefPtr delegate = m_contentsDisplayDelegate)
            delegate->setDisplayBuffer({ });
        scheduleDisplayUpdate();
        return;
    }

    ensurePortalContentBacking();

    Vector<PortalChildQuad> quads;
    quads.reserveInitialCapacity(m_portalPromotedChildren.size());
    Vector<WebCore::NodeIdentifier> unresolvedRoots;
    for (auto& child : borrow(m_portalPromotedChildren)) {
        std::optional<ImageBufferSetIdentifier> bufferSet;
#if ENABLE(VIDEO)
        std::optional<WebCore::MediaPlayerIdentifier> mediaPlayerIdentifier;
#endif
        bool isOpaque = false;

#if ENABLE(VIDEO)
        if (child.kind == WebCore::PortalHostedLayerKind::Video) {
            if (RefPtr video = dynamicDowncast<WebCore::HTMLVideoElement>(WebCore::Node::fromIdentifier(child.nodeID))) {
                if (RefPtr player = video->player())
                    mediaPlayerIdentifier = player->identifier();
            } else
                mediaPlayerIdentifier = child.videoMediaPlayerIdentifier;
            if (!mediaPlayerIdentifier) {
                if (!unresolvedRoots.contains(child.rootNodeID))
                    unresolvedRoots.append(child.rootNodeID);
                continue;
            }
            // FIXME: https://bugs.webkit.org/show_bug.cgi?id=335484 Support border-radius and object-fit clipping on GPUProcess portal video quads.
            isOpaque = false;
        } else
#endif
        {
            RefPtr childLayer = child.layer;
            auto backing = portalLayerBacking(childLayer.get());
            if (!backing) {
                if (!unresolvedRoots.contains(child.rootNodeID))
                    unresolvedRoots.append(child.rootNodeID);
                continue;
            }
            bufferSet = backing->bufferSet;
            isOpaque = backing->isOpaque;
        }

        std::optional<WebCore::TransformationMatrix> anchorStageTransform;
        if (auto it = m_promotedChildAnchors.find(child.rootNodeID); it != m_promotedChildAnchors.end()) {
            auto anchorNode = it->value.anchorNode;
            auto placement = it->value.placement;
            anchorStageTransform = promotedChildAnchorStageTransform(anchorNode, placement);
        }

        quads.append(PortalChildQuad {
            .nodeID = child.nodeID,
            .rootNodeID = child.rootNodeID,
            .kind = child.kind,
            .bufferSet = bufferSet,
#if ENABLE(VIDEO)
            .mediaPlayerIdentifier = mediaPlayerIdentifier,
#endif
            .isOpaque = isOpaque,
            .quadRectInChildSpace = child.quadRectInChildSpace,
            .childOriginInPortal = child.childOriginInPortal,
            .childSize = child.childSize,
            .transform = child.transform,
            .anchorStageTransform = anchorStageTransform,
        });
    }

    // Keep already-displayed promoted children hosted using their last resolved quads in their
    // original paint order while a newly composited descendant layer waits to paint.
    if (!unresolvedRoots.isEmpty()) {
        Vector<PortalChildQuad> orderedQuads;
        orderedQuads.reserveInitialCapacity(m_portalPromotedChildren.size());
        Vector<WebCore::NodeIdentifier> emittedRoots;
        for (auto& child : borrow(m_portalPromotedChildren)) {
            if (emittedRoots.contains(child.rootNodeID))
                continue;
            emittedRoots.append(child.rootNodeID);
            if (unresolvedRoots.contains(child.rootNodeID)) {
                if (!m_displayedPortalChildren.contains(child.rootNodeID))
                    continue;
                for (auto& previousQuad : borrow(m_portalChildQuads)) {
                    if (previousQuad.rootNodeID == child.rootNodeID)
                        orderedQuads.append(previousQuad);
                }
                continue;
            }
            for (auto& quad : borrow(quads)) {
                if (quad.rootNodeID == child.rootNodeID)
                    orderedQuads.append(WTF::move(quad));
            }
        }
        quads = WTF::move(orderedQuads);
    }

    m_portalPromotedChildrenNeedResolution = !unresolvedRoots.isEmpty();

    if (quads.size() > WebModel::maximumPortalContentSources) {
        auto firstRootOverLimit = quads[WebModel::maximumPortalContentSources].rootNodeID;
        auto firstQuadOfThatRoot = quads.findIf([&](auto& quad) {
            return quad.rootNodeID == firstRootOverLimit;
        });
        quads.shrink(firstQuadOfThatRoot);
    }

    if (quads == m_portalChildQuads) {
        if (m_portalPromotedChildrenNeedResolution)
            startUpdateLoopIfNeeded();
        return;
    }

    m_portalChildQuads = quads;
    m_portalContentBufferFrames = portalContentBufferFrameCount;
    setDisplayedPortalChildren(copyToVector(m_displayedPortalChildren));

    if (RefPtr model = m_currentModel)
        model->setPortalChildQuads(WTF::move(quads));

    requestRenderForStateChange();
}

bool WebModelPlayer::ensurePortalContentBacking()
{
    if (m_currentModel)
        return true;

    if (!hasPromotedDOMContent() || !m_portalLayoutSize || m_portalLayoutSize->isEmpty())
        return false;

    if (!ensureModelBacking(*m_portalLayoutSize))
        return false;

    protect(m_currentModel)->setStageMode(effectiveStageMode());
    notifyPortalTransformUpdated();
    startUpdateLoopIfNeeded();
    return true;
}

void WebModelPlayer::notifyPortalTransformUpdated()
{
    RefPtr model = m_currentModel;
    RefPtr client = m_client;
    if (!model || !client)
        return;

    if (auto transform = model->resolvedPortalTransform())
        client->didUpdatePortalTransform(*this, WebCore::TransformationMatrix(static_cast<simd_float4x4>(*transform)));
}

void WebModelPlayer::setAnchor(WebCore::NodeIdentifier nodeID, std::optional<WebCore::NodeIdentifier> anchorNode, const String& placement)
{
    CheckedRef hosted = ensureHostedModel(nodeID);
    if (hosted->anchorNode == anchorNode && hosted->anchorPlacementName == placement)
        return;

    hosted->anchorNode = anchorNode;
    hosted->anchorPlacementName = placement;

    if (!m_currentModel)
        return;

    pushPortalChildTransform(nodeID);
    pushAnchoredPortalChildTransforms(nodeID);
    requestRenderForStateChange();
}

WebCore::TransformationMatrix WebModelPlayer::HostedModel::anchorPlacementTransform(const String& placementName) const
{
    RetainPtr anchorLoader = loader;
    if (!anchorLoader || placementName.isEmpty())
        return { };

    static constexpr float cssPixelsPerMeter = WebCore::CSS::pixelsPerCm * 100;
    simd_float4x4 placementMatrix = [anchorLoader anchorPlacementNamed:placementName.createNSString().get()];
    placementMatrix.columns[3] = simd_make_float4(simd_make_float3(placementMatrix.columns[3]) * cssPixelsPerMeter, 1);

    WebCore::TransformationMatrix placement { placementMatrix };
    if (!placement.isInvertible())
        return { };

    return placement;
}

static WebCore::TransformationMatrix childTransformInAnchorFrame(WebCore::TransformationMatrix childTransform, const WebCore::TransformationMatrix& anchorFrame)
{
    WebCore::TransformationMatrix::Decomposed4Type decomposition;
    if (!anchorFrame.decompose4(decomposition))
        return childTransform;

    double scale = std::max({ std::abs(decomposition.scaleX), std::abs(decomposition.scaleY), std::abs(decomposition.scaleZ) });
    if (scale <= std::numeric_limits<float>::epsilon())
        return childTransform;

    childTransform.setM41(childTransform.m41() / scale);
    childTransform.setM42(childTransform.m42() / scale);
    childTransform.setM43(childTransform.m43() / scale);
    return childTransform;
}

WebCore::TransformationMatrix WebModelPlayer::hostedModelStageTransform(WebCore::NodeIdentifier nodeID) const
{
    CheckedPtr hosted = hostedModel(nodeID);
    if (!hosted)
        return { };

    auto resolvedAnchor = [&](const HostedModel& model) -> CheckedPtr<const HostedModel> {
        CheckedPtr anchor = model.anchorNode ? hostedModel(*model.anchorNode) : nullptr;
        return anchor && anchor->loader ? anchor : nullptr;
    };

    Vector<CheckedPtr<const HostedModel>> chain { hosted };
    for (CheckedPtr anchor = resolvedAnchor(*hosted); anchor; anchor = resolvedAnchor(*anchor)) {
        if (chain.size() >= m_hostedModels.size()) {
            RELEASE_LOG_ERROR(ModelElement, "%p - WebModelPlayer::hostedModelStageTransform: refusing to anchor nodeID=%" PRIu64 " because its anchor chain leads back to it", this, nodeID.toUInt64());
            chain = { hosted };
            break;
        }
        chain.append(anchor);
    }

    WebCore::TransformationMatrix transform;
    for (size_t index = chain.size(); index--;) {
        CheckedPtr current = chain[index];
        if (index + 1 < chain.size()) {
            CheckedPtr anchor = chain[index + 1];
            transform = transform * anchor->anchorPlacementTransform(current->anchorPlacementName);
        }
        transform = transform * childTransformInAnchorFrame(current->childTransform.value_or(WebCore::TransformationMatrix { }), transform);
    }
    return transform;
}

void WebModelPlayer::pushPortalChildTransform(WebCore::NodeIdentifier nodeID)
{
    RefPtr model = m_currentModel;
    if (!model || !hostedModel(nodeID) || !isSpatialPortal())
        return;

    model->setPortalChildTransform(nodeID, static_cast<simd_float4x4>(hostedModelStageTransform(nodeID)));
}

std::optional<WebCore::TransformationMatrix> WebModelPlayer::promotedChildAnchorStageTransform(WebCore::NodeIdentifier anchorNode, const String& placement) const
{
    CheckedPtr host = hostedModel(anchorNode);
    if (!host || !host->loader)
        return std::nullopt;

    return hostedModelStageTransform(anchorNode) * host->anchorPlacementTransform(placement);
}

void WebModelPlayer::setPromotedChildAnchor(WebCore::NodeIdentifier rootNodeID, std::optional<WebCore::NodeIdentifier> anchorNode, const String& placement)
{
    if (!anchorNode) {
        if (!m_promotedChildAnchors.remove(rootNodeID))
            return;
    } else {
        PromotedChildAnchor anchor { *anchorNode, placement };
        auto result = m_promotedChildAnchors.add(rootNodeID, anchor);
        if (!result.isNewEntry) {
            if (result.iterator->value == anchor)
                return;
            result.iterator->value = WTF::move(anchor);
        }
    }

    if (!m_portalPromotedChildren.isEmpty())
        resolvePortalPromotedChildren();
}

std::optional<WebCore::TransformationMatrix> WebModelPlayer::anchoredPromotedChildTransform(WebCore::NodeIdentifier rootNodeID) const
{
    if (!m_displayedPortalChildren.contains(rootNodeID))
        return std::nullopt;

    RefPtr model = m_currentModel;
    return model ? model->anchoredPortalChildTransform(rootNodeID) : std::nullopt;
}

bool WebModelPlayer::isAnchoredTo(const HostedModel& hosted, WebCore::NodeIdentifier ancestorNode) const
{
    auto anchorNode = hosted.anchorNode;
    for (size_t step = 0; anchorNode && step < m_hostedModels.size(); ++step) {
        if (*anchorNode == ancestorNode)
            return true;
        CheckedPtr anchor = hostedModel(*anchorNode);
        anchorNode = anchor ? anchor->anchorNode : std::nullopt;
    }
    return false;
}

void WebModelPlayer::pushAnchoredPortalChildTransforms(WebCore::NodeIdentifier anchorNode)
{
    for (auto& [nodeID, hosted] : m_hostedModels) {
        if (isAnchoredTo(hosted.get(), anchorNode))
            pushPortalChildTransform(nodeID);
    }

    bool affectsPromotedChild = false;
    for (auto& anchor : m_promotedChildAnchors.values()) {
        if (anchor.anchorNode == anchorNode) {
            affectsPromotedChild = true;
            break;
        }
        if (CheckedPtr host = hostedModel(anchor.anchorNode); host && isAnchoredTo(*host, anchorNode)) {
            affectsPromotedChild = true;
            break;
        }
    }
    if (affectsPromotedChild && !m_portalPromotedChildren.isEmpty())
        resolvePortalPromotedChildren();
}
#endif

void WebModelPlayer::setEntityTransform(WebCore::NodeIdentifier nodeID, WebCore::TransformationMatrix transform)
{
#if ENABLE(SPATIAL_PORTAL)
    if (isSpatialPortal()) {
        CheckedRef hosted = ensureHostedModel(nodeID);
        if (hosted->childTransform == transform)
            return;

        hosted->childTransform = transform;

        if (m_currentModel) {
            pushPortalChildTransform(nodeID);
            pushAnchoredPortalChildTransforms(nodeID);
            requestRenderForStateChange();
        }
        return;
    }
#else
    UNUSED_PARAM(nodeID);
#endif

    if (RefPtr model = m_currentModel) {
        model->setEntityTransform(static_cast<simd_float4x4>(transform));
        notifyEntityTransformUpdated();
        requestRenderForStateChange();
    }
}

void WebModelPlayer::setEnvironmentMap(Ref<WebCore::SharedBuffer>&& data, const URL& sourceURL)
{
    m_environmentMapKind = WebCore::EnvironmentMapKind::Custom;
    m_environmentMapURL = sourceURL;
    m_environmentMap = WTF::move(data);
    m_environmentMapPushedToCurrentModel = false;
    pushEnvironmentMapToModel();
}

#if ENABLE(SPATIAL_PORTAL)
void WebModelPlayer::disableEnvironmentMap()
{
    if (m_environmentMapKind == WebCore::EnvironmentMapKind::None)
        return;

    m_environmentMapKind = WebCore::EnvironmentMapKind::None;
    m_environmentMapURL = { };
    m_environmentMap = std::nullopt;
    m_environmentMapPushedToCurrentModel = false;
    pushEnvironmentMapToModel();
}

void WebModelPlayer::enableSystemEnvironmentMap()
{
    if (m_environmentMapKind == WebCore::EnvironmentMapKind::Default)
        return;

    m_environmentMapKind = WebCore::EnvironmentMapKind::Default;
    m_environmentMapURL = { };
    m_environmentMap = std::nullopt;
    m_environmentMapPushedToCurrentModel = false;
    pushEnvironmentMapToModel();
}
#endif

String WebModelPlayer::environmentMapForTesting() const
{
    switch (m_environmentMapKind) {
    case WebCore::EnvironmentMapKind::None:
        return "none"_s;
    case WebCore::EnvironmentMapKind::Default:
        return "auto"_s;
    case WebCore::EnvironmentMapKind::Custom:
        return m_environmentMapURL.string();
    }
    RELEASE_ASSERT_NOT_REACHED();
}

void WebModelPlayer::pushEnvironmentMapToModel()
{
    RefPtr currentModel = m_currentModel;
    if (!currentModel)
        return;

#if ENABLE(SPATIAL_PORTAL)
    switch (m_environmentMapKind) {
    case WebCore::EnvironmentMapKind::None:
        currentModel->removeEnvironmentMap();
        m_environmentMapPushedToCurrentModel = true;
        startUpdateLoopIfNeeded();
        return;

    case WebCore::EnvironmentMapKind::Default:
        currentModel->setDefaultEnvironmentMap();
        m_environmentMapPushedToCurrentModel = true;
        startUpdateLoopIfNeeded();
        return;

    case WebCore::EnvironmentMapKind::Custom:
        break;
    }
#else
    if (m_environmentMapKind != WebCore::EnvironmentMapKind::Custom)
        return;
#endif

    if (!m_environmentMap)
        return;
    Ref data = *m_environmentMap;

    RetainPtr<WKBridgeModelLoader> loader;
    for (auto& hosted : m_hostedModels.values()) {
        if (hosted->didFinishLoading && hosted->loader) {
            loader = hosted->loader;
            break;
        }
    }

    if (!loader)
        return;

    bool success = false;
    if (auto environmentMap = [loader loadEnvironmentMap:data->createNSData().get()]) {
        currentModel->setEnvironmentMap(convert(environmentMap));
        success = true;
    }
#if ENABLE(SPATIAL_PORTAL)
    else
        currentModel->setDefaultEnvironmentMap();
#endif
    m_environmentMapPushedToCurrentModel = true;
    startUpdateLoopIfNeeded();

    if (RefPtr client = m_client)
        client->didFinishEnvironmentMapLoading(*this, success);
}

static bool disableReloading()
{
    static bool disableReloading = [[NSUserDefaults standardUserDefaults] boolForKey:@"WebKitDisableModelPlayerReloading"];
    return disableReloading;
}

void WebModelPlayer::releaseModelResources()
{
    m_unloadModelTimer.stop();
    m_currentModel = nullptr;
    for (auto& hosted : m_hostedModels.values()) {
        hosted->loader = nil;
        hosted->retainedData = nil;
        hosted->didFinishLoading = false;
        hosted->pendingClientFinishLoadingNotification = false;
        hosted->meshIDs.clear();
        hosted->materialIDs.clear();
        hosted->textureIDs.clear();
    }
    m_displayBuffers.clear();
    m_environmentMapPushedToCurrentModel = false;
    transitionUpdateLoop(UpdateLoopEvent::Reset);
    m_isResizingRenderBuffers = false;
    m_pendingResizeLayoutSize = std::nullopt;
    m_displayTextureIndex = 0;
    m_committedDisplayTextureIndex = std::nullopt;
    m_hasRenderedFrame = false;
#if ENABLE(SPATIAL_PORTAL)
    setDisplayedPortalChildren({ });
#endif
}

void WebModelPlayer::visibilityStateDidChange()
{
    RefPtr client { m_client };
    if (!client || disableReloading())
        return;

    if (client->isVisible()) {
        m_unloadModelTimer.stop();
        if (m_currentModel)
            startUpdateLoopIfNeeded();
        return;
    }

    transitionUpdateLoop(UpdateLoopEvent::Stop);

    RefPtr page = m_page;
    if (!page)
        return;

    if (page->shouldDisableModelLoadDelaysForTesting()) {
        unloadModelTimerFired();
        return;
    }

    if (!m_unloadModelTimer.isActive())
        m_unloadModelTimer.startOneShot(unloadModelDelay);
}

void WebModelPlayer::unloadModelTimerFired()
{
    RefPtr client { m_client };
    if (!client || disableReloading() || client->isVisible())
        return;

    Ref protectedThis { *this };
    client->didUnload(protectedThis);
}

void WebModelPlayer::reload(WebCore::NodeIdentifier nodeID, WebCore::Model& modelSource, WebCore::LayoutSize size, WebCore::ModelPlayerAnimationState& animationState, std::unique_ptr<WebCore::ModelPlayerTransformState>&& transformState)
{
    if (disableReloading())
        return;

    CheckedRef hosted = ensureHostedModel(nodeID);
    hosted->autoplay = animationState.autoplay();
    hosted->isLooping = animationState.loop();
    if (auto playbackRate = animationState.effectivePlaybackRate())
        hosted->playbackRate = *playbackRate;
    hosted->animationStateToRestore = animationState;

    loadHostedModel(nodeID, modelSource, size);

    if (transformState) {
#if ENABLE(SPATIAL_PORTAL)
        if (!isSpatialPortal())
            setStageMode(transformState->stageMode());
#else
        setStageMode(transformState->stageMode());
#endif
        if (auto entityTransform = transformState->entityTransform())
            setEntityTransform(nodeID, *entityTransform);
    }
}

std::optional<WebCore::ModelPlayerAnimationState> WebModelPlayer::currentAnimationState(WebCore::NodeIdentifier nodeID) const
{
    CheckedPtr hosted = hostedModel(nodeID);
    if (!hosted)
        return std::nullopt;

    if (hosted->animationStateToRestore)
        return hosted->animationStateToRestore;

    if (!m_currentModel)
        return std::nullopt;

    bool paused = !hosted->isPlaying();
    Seconds animationDuration { duration(nodeID) };
    std::optional<double> effectivePlaybackRate = hosted->playbackRate;
    std::optional<Seconds> lastCachedCurrentTime = currentTime(nodeID);
    std::optional<MonotonicTime> lastCachedClockTimestamp = MonotonicTime::now();

    return WebCore::ModelPlayerAnimationState(hosted->autoplay, hosted->isLooping, paused, animationDuration, effectivePlaybackRate, lastCachedCurrentTime, lastCachedClockTimestamp);
}

std::pair<WebCore::FloatPoint3D, WebCore::FloatPoint3D> WebModelPlayer::boundingBoxCenterAndExtents(WebCore::NodeIdentifier nodeID) const
{
    RefPtr model = m_currentModel;
    if (!model)
        return { };

    auto bounds = model->centerAndExtents(nodeID);
    if (!bounds)
        return { };

    auto [simdCenter, simdExtents] = *bounds;
    return { WebCore::FloatPoint3D(simdCenter.x, simdCenter.y, simdCenter.z), WebCore::FloatPoint3D(simdExtents.x, simdExtents.y, simdExtents.z) };
}

std::optional<std::unique_ptr<WebCore::ModelPlayerTransformState>> WebModelPlayer::currentTransformState(WebCore::NodeIdentifier nodeID) const
{
    if (!hostedModel(nodeID) || !m_currentModel)
        return std::nullopt;

    std::optional<WebCore::TransformationMatrix> transform = entityTransform(nodeID);

    auto [center, extents] = boundingBoxCenterAndExtents(nodeID);

    return ModelProcessModelPlayerTransformState::create(transform, center, extents, false, m_stageMode);
}

#if HAVE(SUPPORT_HDR_DISPLAY) && ENABLE(PIXEL_FORMAT_RGBA16F)
void WebModelPlayer::updateContentsHeadroom()
{
    constexpr auto visionProHeadroom = 2.f;
    auto contentsHeadroom = std::min(visionProHeadroom, WebCore::headroomForDynamicRangeLimit(m_dynamicRangeLimit, m_currentEDRHeadroom, m_suppressEDR));
    if (fabs(contentsHeadroom - m_lastSentContentsHeadroom) < 0.01f)
        return;
    if (RefPtr model = m_currentModel; model && hasAnyLoadedChild()) {
        m_lastSentContentsHeadroom = contentsHeadroom;
        model->updateContentsHeadroom(contentsHeadroom);
    }
}

void WebModelPlayer::updateScreenHeadroomFromPage()
{
    RefPtr page { m_page };
    if (!page)
        return;

    auto platformScreen = WebCore::PlatformScreen::singleton();
    if (auto data = platformScreen->screenData(page->displayID()))
        updateScreenHeadroom(data->currentEDRHeadroom, data->suppressEDR);
}

void WebModelPlayer::updateScreenHeadroom(float currentEDRHeadroom, bool suppressEDR)
{
    m_currentEDRHeadroom = currentEDRHeadroom;
    m_suppressEDR = suppressEDR;
    updateContentsHeadroom();
}

void WebModelPlayer::setDynamicRangeLimit(WebCore::PlatformDynamicRangeLimit dynamicRangeLimit, float currentEDRHeadroom, bool suppressEDR)
{
    bool limitChanged = m_dynamicRangeLimit != dynamicRangeLimit;
    bool headroomChanged = m_suppressEDR != suppressEDR || m_currentEDRHeadroom != currentEDRHeadroom;

    if (!limitChanged && !headroomChanged)
        return;

    m_dynamicRangeLimit = dynamicRangeLimit;
    m_currentEDRHeadroom = currentEDRHeadroom;
    m_suppressEDR = suppressEDR;

    dynamicRangeLimitDidChange();
    updateContentsHeadroom();
    startUpdateLoopIfNeeded();
}

std::optional<double> WebModelPlayer::getEffectiveDynamicRangeLimitValue() const
{
    return WebCore::effectiveDynamicRangeLimit(m_dynamicRangeLimit, m_suppressEDR).value();
}

void WebModelPlayer::dynamicRangeLimitDidChange()
{
    bool newIsStandard = m_dynamicRangeLimit == WebCore::PlatformDynamicRangeLimit::standard();
    if (newIsStandard == m_usingStandardDynamicRange)
        return;

    struct PendingReload {
        WebCore::NodeIdentifier nodeID;
        RefPtr<WebCore::Model> modelSource;
        WebCore::ModelPlayerAnimationState animationState;
        std::unique_ptr<WebCore::ModelPlayerTransformState> transformState;
    };

    Vector<PendingReload> pendingReloads;
    for (auto nodeID : copyToVector(m_hostedModels.keys())) {
        CheckedPtr hosted = hostedModel(nodeID);
        if (!hosted || !hosted->cachedModelSource)
            continue;

        auto animationState = currentAnimationState(nodeID);
        if (!animationState)
            continue;

        std::unique_ptr<WebCore::ModelPlayerTransformState> transformState;
        if (auto transformStateOpt = currentTransformState(nodeID))
            transformState = WTF::move(*transformStateOpt);

        pendingReloads.append(PendingReload { nodeID, hosted->cachedModelSource, *animationState, WTF::move(transformState) });
    }

    if (pendingReloads.isEmpty()) {
#if ENABLE(SPATIAL_PORTAL)
        if (m_hostedModels.isEmpty() && hasPromotedDOMContent()) {
            releaseModelResources();
            ensurePortalContentBacking();
        }
#endif
        return;
    }

    releaseModelResources();

    for (auto& pending : borrow(pendingReloads)) {
        Ref modelSource = *pending.modelSource;
        reload(pending.nodeID, modelSource, m_lastLayoutSize, pending.animationState, WTF::move(pending.transformState));
    }
}
#endif

}

#endif
