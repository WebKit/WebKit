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

#include "config.h"
#include "ModelProcessModelPlayer.h"

#if ENABLE(MODEL_PROCESS)

#include "Logging.h"
#include "ModelProcessModelPlayerManager.h"
#include "ModelProcessModelPlayerProxy.h"
#include "ModelProcessModelPlayerProxyMessages.h"
#include "ModelProcessModelPlayerTransformState.h"
#include "WebPage.h"
#include "WebProcess.h"
#include <WebCore/FloatPoint3D.h>
#include <WebCore/GraphicsLayer.h>
#include <WebCore/LayerHostingContextIdentifier.h>
#include <WebCore/MIMETypeRegistry.h>
#include <WebCore/Model.h>
#include <WebCore/ModelContext.h>
#include <WebCore/ModelPlayerAnimationState.h>
#include <WebCore/ModelPlayerGraphicsLayerConfiguration.h>
#include <WebCore/Page.h>
#include <WebCore/ResourceError.h>
#include <WebCore/Settings.h>
#include <WebCore/TransformationMatrix.h>

#if ENABLE(SPATIAL_PORTAL)
#include "GraphicsLayerCARemote.h"
#include "PlatformCALayerRemote.h"
#include "RemoteImageBufferSetProxy.h"
#include "RemoteLayerBackingStore.h"
#if ENABLE(VIDEO)
#include <WebCore/HTMLVideoElement.h>
#include <WebCore/HostingContext.h>
#include <WebCore/Node.h>
#endif
#endif

namespace WebKit {

#if ENABLE(SPATIAL_PORTAL)
static constexpr Seconds portalFrameInterval { 1_s / 60 };
static constexpr unsigned portalFrameRetryLimit = 60;
#endif

Ref<ModelProcessModelPlayer> ModelProcessModelPlayer::create(WebCore::ModelPlayerIdentifier identifier, WebPage& page, WebCore::ModelPlayerClient& client)
{
    return adoptRef(*new ModelProcessModelPlayer(identifier, page, client));
}

ModelProcessModelPlayer::ModelProcessModelPlayer(WebCore::ModelPlayerIdentifier identifier, WebPage& page, WebCore::ModelPlayerClient& client)
    : m_id { identifier }
    , m_page { page }
    , m_client { client }
#if ENABLE(SPATIAL_PORTAL)
    , m_portalFrameTimer { RunLoop::mainSingleton(), "ModelProcessModelPlayer::PortalFrameTimer"_s, this, &ModelProcessModelPlayer::portalFrameTimerFired }
#endif
{
    RELEASE_LOG(ModelElement, "%p - ModelProcessModelPlayer spawned id=%" PRIu64, this, m_id.toUInt64());
    send(Messages::ModelProcessModelPlayerProxy::CreateLayer());
}

ModelProcessModelPlayer::~ModelProcessModelPlayer()
{
    RELEASE_LOG(ModelElement, "%p - ModelProcessModelPlayer deallocating id=%" PRIu64, this, m_id.toUInt64());
}

template<typename T>
ALWAYS_INLINE void ModelProcessModelPlayer::send(T&& message)
{
    WebProcess::singleton().modelProcessModelPlayerManager().modelProcessConnection().connection().send(std::forward<T>(message), m_id);
}

template<typename T, typename C>
ALWAYS_INLINE void ModelProcessModelPlayer::sendWithAsyncReply(T&& message, C&& completionHandler)
{
    WebProcess::singleton().modelProcessModelPlayerManager().modelProcessConnection().connection().sendWithAsyncReply(std::forward<T>(message), std::forward<C>(completionHandler), m_id);
}

bool ModelProcessModelPlayer::modelProcessEnabled() const
{
    RefPtr strongPage = m_page.get();
    return strongPage && strongPage->corePage() && strongPage->corePage()->settings().modelElementEnabled() && strongPage->corePage()->settings().modelProcessEnabled();
}

ModelProcessModelPlayer::NodeAnimationState& ModelProcessModelPlayer::ensureAnimationState(WebCore::NodeIdentifier nodeID) LIFETIME_BOUND
{
    return m_animationStates.ensure(nodeID, [] {
        return NodeAnimationState { };
    }).iterator->value;
}

const ModelProcessModelPlayer::NodeAnimationState* ModelProcessModelPlayer::animationStateIfExists(WebCore::NodeIdentifier nodeID) const
{
    auto it = m_animationStates.find(nodeID);
    if (it == m_animationStates.end())
        return nullptr;

    return &it->value;
}

ModelProcessModelPlayer::NodeAnimationState* ModelProcessModelPlayer::animationStateIfExists(WebCore::NodeIdentifier nodeID)
{
    auto it = m_animationStates.find(nodeID);
    if (it == m_animationStates.end())
        return nullptr;

    return &it->value;
}

// MARK: - Messages

void ModelProcessModelPlayer::didCreateLayer(WebCore::LayerHostingContextIdentifier identifier)
{
    RELEASE_LOG(ModelElement, "%p - ModelProcessModelPlayer obtained new layerHostingContextIdentifier id=%" PRIu64, this, m_id.toUInt64());
    RELEASE_ASSERT(modelProcessEnabled());

    m_layerHostingContextIdentifier = identifier;
    protect(client())->didUpdate(*this);
}

void ModelProcessModelPlayer::didFinishLoading(WebCore::NodeIdentifier nodeID, const WebCore::FloatPoint3D& boundingBoxCenter, const WebCore::FloatPoint3D& boundingBoxExtents)
{
    RELEASE_LOG(ModelElement, "%p - ModelProcessModelPlayer didFinishLoading id=%" PRIu64, this, m_id.toUInt64());
    RELEASE_ASSERT(modelProcessEnabled());

    m_boundingBoxCenter = boundingBoxCenter;
    m_boundingBoxExtents = boundingBoxExtents;

    RefPtr client = m_client.get();
    client->didFinishLoading(*this, nodeID);
    client->didUpdateBoundingBox(*this, nodeID, boundingBoxCenter, boundingBoxExtents);
}

void ModelProcessModelPlayer::didConvertModelData(Ref<WebCore::SharedBuffer>&& convertedData, const String& convertedMIMEType)
{
    RELEASE_LOG(ModelElement, "%p - ModelProcessModelPlayer didConvertModelData mimeType=%s id=%" PRIu64, this, convertedMIMEType, m_id.toUInt64());
    RELEASE_ASSERT(modelProcessEnabled());

    protect(client())->didConvertModelData(*this, WTF::move(convertedData), convertedMIMEType);
}

void ModelProcessModelPlayer::didFailLoading(WebCore::NodeIdentifier nodeID)
{
    RELEASE_LOG(ModelElement, "%p - ModelProcessModelPlayer didFailLoading id=%" PRIu64, this, m_id.toUInt64());
    RELEASE_ASSERT(modelProcessEnabled());

    m_animationStates.remove(nodeID);

    protect(client())->didFailLoading(*this, nodeID, WebCore::ResourceError { WebCore::errorDomainWebKitInternal, 0, { }, "Failed to load model data"_s });
}

/// This comes from Model Process side, so that Web Process has the most up-to-date knowledge about the transform actually applied to the entity.
/// Not to be confused with setEntityTransform().
void ModelProcessModelPlayer::didUpdateEntityTransform(WebCore::NodeIdentifier nodeID, const WebCore::TransformationMatrix& transform)
{
    RELEASE_ASSERT(modelProcessEnabled());

    m_entityTransform = transform;
    protect(client())->didUpdateEntityTransform(*this, nodeID, transform);
}

#if ENABLE(SPATIAL_PORTAL)

void ModelProcessModelPlayer::didUpdatePortalTransform(const WebCore::TransformationMatrix& transform)
{
    RELEASE_ASSERT(modelProcessEnabled());

    protect(client())->didUpdatePortalTransform(*this, transform);
}

void ModelProcessModelPlayer::didUpdateAnchoredPortalChildTransforms(Vector<std::pair<WebCore::NodeIdentifier, WebCore::TransformationMatrix>>&& transforms)
{
    m_anchoredPortalChildTransforms.clear();
    for (auto& [rootNodeID, transform] : transforms)
        m_anchoredPortalChildTransforms.set(rootNodeID, transform);

    if (RefPtr client = m_client)
        client->didUpdateAnchoredPortalChildTransforms(*this);
}

void ModelProcessModelPlayer::portalInteractionRegionContextsDidChange(WebPage& page, WebCore::PlatformLayerIdentifier modelLayerIdentifier)
{
    if (m_page.get() != &page || m_modelLayerIdentifier != modelLayerIdentifier)
        return;

    sendPortalInteractionRegionContexts();
}

void ModelProcessModelPlayer::sendPortalInteractionRegionContexts()
{
    RefPtr page = m_page;
    if (!page)
        return;

    auto contexts = [&] -> std::optional<Vector<std::pair<WebCore::NodeIdentifier, LayerHostingContextID>>> {
#if ENABLE(CONNECTED_VOLUMETRIC_SCENE)
        if (auto volumetricSceneContexts = page->volumetricSceneInteractionRegionContexts(*this))
            return volumetricSceneContexts;
#endif
        if (!m_modelLayerIdentifier)
            return std::nullopt;
        return page->portalInteractionRegionContexts(*m_modelLayerIdentifier);
    }();
    if (!contexts)
        return;

    if (contexts->isEmpty() && !m_hasSentPortalInteractionRegionContexts)
        return;

    m_hasSentPortalInteractionRegionContexts = !contexts->isEmpty();
    send(Messages::ModelProcessModelPlayerProxy::SetPortalInteractionRegionContexts(WTF::move(*contexts)));
}

#if ENABLE(CONNECTED_VOLUMETRIC_SCENE)
void ModelProcessModelPlayer::volumetricSceneDidChange(WebPage& page)
{
    if (m_page.get() != &page)
        return;

    sendPortalInteractionRegionContexts();
    page.updateVolumetricSceneContentSize(*this, m_lastLayoutSize);
}

void ModelProcessModelPlayer::volumetricSceneInteractionRegionContextsDidChange(WebPage& page)
{
    if (m_page.get() != &page)
        return;

    sendPortalInteractionRegionContexts();
}
#endif

void ModelProcessModelPlayer::didUpdateDisplayedPortalChildren(Vector<WebCore::NodeIdentifier>&& rootNodeIDs)
{
    RELEASE_ASSERT(modelProcessEnabled());

    // A child that left the scene after this was sent is already drawn flat again.
    rootNodeIDs.removeAllMatching([&](auto rootNodeID) {
        return !m_portalHostedLayers.containsIf([&](auto& layer) {
            return layer.rootNodeID == rootNodeID;
        });
    });

    setDisplayedPortalChildren(WTF::move(rootNodeIDs));
}

#endif

#if ENABLE(CONNECTED_VOLUMETRIC_SCENE)

void ModelProcessModelPlayer::didUpdateVolumetricHitSphere(const WebCore::FloatPoint3D& center, float radius)
{
    RELEASE_ASSERT(modelProcessEnabled());

    if (RefPtr page = m_page.get())
        page->updateVolumetricSceneHitSphere(*this, center, radius);
}

#endif

void ModelProcessModelPlayer::didUpdateAnimationPlaybackState(WebCore::NodeIdentifier nodeID, bool isPaused, double playbackRate, Seconds duration, Seconds currentTime, MonotonicTime clockTimestamp)
{
    RELEASE_ASSERT(modelProcessEnabled());

    auto* nodeAnimationState = animationStateIfExists(nodeID);
    if (!nodeAnimationState)
        return;

    auto& animationState = nodeAnimationState->playbackState;
    animationState.setPaused(isPaused);
    animationState.setDuration(duration);
    animationState.setPlaybackRate(playbackRate);
    animationState.setCurrentTime(currentTime, clockTimestamp);
}

void ModelProcessModelPlayer::didFinishEnvironmentMapLoading(bool succeeded)
{
    RELEASE_ASSERT(modelProcessEnabled());

    protect(client())->didFinishEnvironmentMapLoading(*this, succeeded);
}

// MARK: - WebCore::ModelPlayer

std::optional<WebCore::ModelPlayerAnimationState> ModelProcessModelPlayer::currentAnimationState(WebCore::NodeIdentifier nodeID) const
{
    // Has no current state to return if the model load hasn't returned with its extents.
    if (!m_boundingBoxExtents)
        return std::nullopt;

    if (auto* nodeAnimationState = animationStateIfExists(nodeID))
        return nodeAnimationState->playbackState;

    return std::nullopt;
}

std::optional<std::unique_ptr<WebCore::ModelPlayerTransformState>> ModelProcessModelPlayer::currentTransformState(WebCore::NodeIdentifier) const
{
    // Has no current state to return if the model load hasn't returned with its extents.
    if (!m_boundingBoxExtents)
        return std::nullopt;

    return ModelProcessModelPlayerTransformState::create(m_entityTransform, m_boundingBoxCenter, m_boundingBoxExtents, m_hasPortal, m_stageModeOperation);
}

void ModelProcessModelPlayer::load(WebCore::NodeIdentifier nodeID, WebCore::Model& model, WebCore::LayoutSize size, bool isForImmersive)
{
    RELEASE_LOG(ModelElement, "%p - ModelProcessModelPlayer load model id=%" PRIu64, this, m_id.toUInt64());

    if (!WebCore::MIMETypeRegistry::isSupportedModelMIMEType(model.mimeType())) {
        RELEASE_LOG(ModelElement, "%p - ModelProcessModelPlayer::load: Found unexpected model mimetype: %s", this, model.mimeType());
        if (RefPtr client = m_client.get())
            client->logWarning(*this, makeString("Unsupported model MIME type \""_s, model.mimeType(), "\" in <model> element. The model may fail to render."_s));
    }

#if ENABLE(SPATIAL_PORTAL) && ENABLE(CONNECTED_VOLUMETRIC_SCENE)
    m_lastLayoutSize = size;
#endif
    send(Messages::ModelProcessModelPlayerProxy::LoadModel(nodeID, model, size, isForImmersive));
}

void ModelProcessModelPlayer::unload(WebCore::NodeIdentifier nodeID)
{
    RELEASE_LOG(ModelElement, "%p - ModelProcessModelPlayer unload model nodeID=%" PRIu64 " id=%" PRIu64, this, nodeID.toUInt64(), m_id.toUInt64());

    m_animationStates.remove(nodeID);
    send(Messages::ModelProcessModelPlayerProxy::UnloadModel(nodeID));
}

void ModelProcessModelPlayer::didUnload()
{
    RELEASE_LOG(ModelElement, "%p - ModelProcessModelPlayer unload model id=%" PRIu64, this, m_id.toUInt64());

    // If the page is closing while the model process disconnection resulted in
    // this being called, return early.
    RefPtr strongPage = m_page.get();
    if (!strongPage || !strongPage->corePage())
        return;

    RELEASE_ASSERT(modelProcessEnabled());

    if (RefPtr client = m_client.get())
        client->didUnload(*this);
}

void ModelProcessModelPlayer::reload(WebCore::NodeIdentifier nodeID, WebCore::Model& model, WebCore::LayoutSize size, WebCore::ModelPlayerAnimationState& animationState, std::unique_ptr<WebCore::ModelPlayerTransformState>&& transformState)
{
    RELEASE_LOG(ModelElement, "%p - ModelProcessModelPlayer reload model id=%" PRIu64, this, m_id.toUInt64());

    auto transformStateToRestore = WTF::move(transformState);
    ASSERT(transformStateToRestore);
    m_entityTransform = transformStateToRestore->entityTransform();
    m_boundingBoxCenter = transformStateToRestore->boundingBoxCenter();
    m_boundingBoxExtents = transformStateToRestore->boundingBoxExtents();
    setHasPortal(transformStateToRestore->hasPortal());
    setStageMode(transformStateToRestore->stageMode());
    ensureAnimationState(nodeID).playbackState = WebCore::ModelPlayerAnimationState(animationState);
#if ENABLE(SPATIAL_PORTAL) && ENABLE(CONNECTED_VOLUMETRIC_SCENE)
    m_lastLayoutSize = size;
#endif
    send(Messages::ModelProcessModelPlayerProxy::ReloadModel(nodeID, model, size, transformStateToRestore->entityTransform(), animationState));
}

void ModelProcessModelPlayer::visibilityStateDidChange()
{
    if (RefPtr client = m_client.get())
        send(Messages::ModelProcessModelPlayerProxy::ModelVisibilityDidChange(client->isVisible()));
}

void ModelProcessModelPlayer::sizeDidChange(WebCore::LayoutSize size)
{
    RELEASE_LOG_INFO(ModelElement, "%p - ModelProcessModelPlayer size did change to w=%f h=%f id=%" PRIu64, this, size.width().toFloat(), size.height().toFloat(), m_id.toUInt64());
    send(Messages::ModelProcessModelPlayerProxy::SizeDidChange(size));

#if ENABLE(SPATIAL_PORTAL) && ENABLE(CONNECTED_VOLUMETRIC_SCENE)
    m_lastLayoutSize = size;
    if (RefPtr page = m_page)
        page->updateVolumetricSceneContentSize(*this, m_lastLayoutSize);
#endif
}

void ModelProcessModelPlayer::configureGraphicsLayer(WebCore::GraphicsLayer& graphicsLayer, WebCore::ModelPlayerGraphicsLayerConfiguration&& configuration)
{
    // A hosting context can only be hosted in one place, so the page must drop its copy while the content is
    // hosted elsewhere.
#if ENABLE(MODEL_ELEMENT_IMMERSIVE) || ENABLE(CONNECTED_VOLUMETRIC_SCENE)
    if (configuration.presentationMode != WebCore::ModelPresentationMode::Inline)
        return graphicsLayer.removeModelContents();
#endif

    auto modelLayerIdentifier = graphicsLayer.primaryLayerID();
    if (!modelLayerIdentifier)
        return;

    auto layerHostingContextIdentifier = m_layerHostingContextIdentifier;
    if (!layerHostingContextIdentifier)
        return;

#if ENABLE(SPATIAL_PORTAL)
    if (m_modelLayerIdentifier != modelLayerIdentifier) {
        m_modelLayerIdentifier = modelLayerIdentifier;
        sendPortalInteractionRegionContexts();
    }
#endif

    graphicsLayer.setContentsToModelContext(
        WebCore::ModelContext::create(
            *modelLayerIdentifier,
            *layerHostingContextIdentifier,
            configuration.contentSize,
            configuration.contentOrigin,
            configuration.hasPortal ? WebCore::ModelContextDisablePortal::No : WebCore::ModelContextDisablePortal::Yes,
            configuration.backgroundColor
        ),
        WebCore::GraphicsLayer::ContentsLayerPurpose::HostedModel
    );
}

void ModelProcessModelPlayer::handleMouseDown(const WebCore::LayoutPoint&, MonotonicTime)
{
}

void ModelProcessModelPlayer::handleMouseMove(const WebCore::LayoutPoint&, MonotonicTime)
{
}

void ModelProcessModelPlayer::handleMouseUp(const WebCore::LayoutPoint&, MonotonicTime)
{
}

void ModelProcessModelPlayer::enterFullscreen()
{
}

std::optional<WebCore::FloatPoint3D> ModelProcessModelPlayer::boundingBoxCenter(WebCore::NodeIdentifier) const
{
    return m_boundingBoxCenter;
}

std::optional<WebCore::FloatPoint3D> ModelProcessModelPlayer::boundingBoxExtents(WebCore::NodeIdentifier) const
{
    return m_boundingBoxExtents;
}

std::optional<WebCore::TransformationMatrix> ModelProcessModelPlayer::entityTransform(WebCore::NodeIdentifier) const
{
    return m_entityTransform;
}

#if ENABLE(SPATIAL_PORTAL)
void ModelProcessModelPlayer::setModelHidden(WebCore::NodeIdentifier nodeID, bool hidden)
{
    send(Messages::ModelProcessModelPlayerProxy::SetModelHidden(nodeID, hidden));
}
#endif

/// This comes from JS side, so we need to tell Model Process about it. Not to be confused with didUpdateEntityTransform().
void ModelProcessModelPlayer::setEntityTransform(WebCore::NodeIdentifier nodeID, WebCore::TransformationMatrix transform)
{
    m_entityTransform = transform;
    send(Messages::ModelProcessModelPlayerProxy::SetEntityTransform(nodeID, transform));
}

bool ModelProcessModelPlayer::supportsTransform(WebCore::TransformationMatrix transform)
{
    return ModelProcessModelPlayerTransformState::transformSupported(transform);
}

void ModelProcessModelPlayer::getCamera(CompletionHandler<void(std::optional<WebCore::HTMLModelElementCamera>&&)>&& completionHandler)
{
    completionHandler(std::nullopt);
}

void ModelProcessModelPlayer::setCamera(WebCore::HTMLModelElementCamera camera, CompletionHandler<void(bool success)>&& completionHandler)
{
    completionHandler(false);
}

void ModelProcessModelPlayer::isPlayingAnimation(WebCore::NodeIdentifier, CompletionHandler<void(std::optional<bool>&&)>&& completionHandler)
{
    completionHandler(false);
}

void ModelProcessModelPlayer::setAnimationIsPlaying(WebCore::NodeIdentifier, bool isPlaying, CompletionHandler<void(bool success)>&& completionHandler)
{
    completionHandler(false);
}

void ModelProcessModelPlayer::isLoopingAnimation(WebCore::NodeIdentifier, CompletionHandler<void(std::optional<bool>&&)>&& completionHandler)
{
    completionHandler(std::nullopt);
}

void ModelProcessModelPlayer::setIsLoopingAnimation(WebCore::NodeIdentifier, bool isLooping, CompletionHandler<void(bool success)>&& completionHandler)
{
    completionHandler(false);
}

void ModelProcessModelPlayer::animationDuration(WebCore::NodeIdentifier, CompletionHandler<void(std::optional<Seconds>&&)>&& completionHandler)
{
    completionHandler(std::nullopt);
}

void ModelProcessModelPlayer::animationCurrentTime(WebCore::NodeIdentifier, CompletionHandler<void(std::optional<Seconds>&&)>&& completionHandler)
{
    completionHandler(std::nullopt);
}

void ModelProcessModelPlayer::setAnimationCurrentTime(WebCore::NodeIdentifier, Seconds currentTime, CompletionHandler<void(bool success)>&& completionHandler)
{
    completionHandler(false);
}

WebCore::ModelPlayerAccessibilityChildren ModelProcessModelPlayer::accessibilityChildren()
{
    return { };
}

void ModelProcessModelPlayer::setAutoplay(WebCore::NodeIdentifier nodeID, bool autoplay)
{
    auto& animationState = ensureAnimationState(nodeID).playbackState;
    if (animationState.autoplay() == autoplay)
        return;

    animationState.setAutoplay(autoplay);
    send(Messages::ModelProcessModelPlayerProxy::SetAutoplay(nodeID, autoplay));
}

void ModelProcessModelPlayer::setLoop(WebCore::NodeIdentifier nodeID, bool loop)
{
    auto& animationState = ensureAnimationState(nodeID).playbackState;
    if (animationState.loop() == loop)
        return;

    animationState.setLoop(loop);
    send(Messages::ModelProcessModelPlayerProxy::SetLoop(nodeID, loop));
}

void ModelProcessModelPlayer::setPlaybackRate(WebCore::NodeIdentifier nodeID, double playbackRate, CompletionHandler<void(double effectivePlaybackRate)>&& completionHandler)
{
    ensureAnimationState(nodeID).playbackState.setPlaybackRate(playbackRate);
    sendWithAsyncReply(Messages::ModelProcessModelPlayerProxy::SetPlaybackRate(nodeID, playbackRate), WTF::move(completionHandler));
}

double ModelProcessModelPlayer::duration(WebCore::NodeIdentifier nodeID) const
{
    if (auto* animationState = animationStateIfExists(nodeID))
        return animationState->playbackState.duration().seconds();

    return 0;
}

bool ModelProcessModelPlayer::paused(WebCore::NodeIdentifier nodeID) const
{
    if (auto* animationState = animationStateIfExists(nodeID))
        return animationState->playbackState.paused();

    return true;
}

void ModelProcessModelPlayer::setPaused(WebCore::NodeIdentifier nodeID, bool paused, CompletionHandler<void(bool succeeded)>&& completionHandler)
{
    sendWithAsyncReply(Messages::ModelProcessModelPlayerProxy::SetPaused(nodeID, paused), WTF::move(completionHandler));
}

Seconds ModelProcessModelPlayer::currentTime(WebCore::NodeIdentifier nodeID) const
{
    auto* animationState = animationStateIfExists(nodeID);
    if (!animationState)
        return 0_s;

    if (animationState->pendingCurrentTime)
        return *animationState->pendingCurrentTime;

    return animationState->playbackState.currentTime();
}

void ModelProcessModelPlayer::setCurrentTime(WebCore::NodeIdentifier nodeID, Seconds currentTime, CompletionHandler<void()>&& completionHandler)
{
    ASSERT(RunLoop::isMain());
    auto& animationState = ensureAnimationState(nodeID);
    double durationSeconds = animationState.playbackState.duration().seconds();
    if (!durationSeconds) {
        completionHandler();
        return;
    }

    animationState.pendingCurrentTime = Seconds(fmax(fmin(currentTime.seconds(), durationSeconds), 0));
    MonotonicTime timestamp = MonotonicTime::now();
    animationState.clockTimestampOfLastCurrentTimeSet = timestamp;

    sendWithAsyncReply(Messages::ModelProcessModelPlayerProxy::SetCurrentTime(nodeID, *animationState.pendingCurrentTime), [weakThis = ThreadSafeWeakPtr { *this }, nodeID, timestamp, completionHandler = WTF::move(completionHandler)] mutable {
        ASSERT(RunLoop::isMain());
        if (RefPtr protectedThis = weakThis.get()) {
            auto it = protectedThis->m_animationStates.find(nodeID);
            if (it != protectedThis->m_animationStates.end() && it->value.clockTimestampOfLastCurrentTimeSet && *it->value.clockTimestampOfLastCurrentTimeSet <= timestamp) {
                it->value.pendingCurrentTime = std::nullopt;
                it->value.clockTimestampOfLastCurrentTimeSet = std::nullopt;
            }
        }
        completionHandler();
    });
}

void ModelProcessModelPlayer::setEnvironmentMap(Ref<WebCore::SharedBuffer>&& data, const URL& sourceURL)
{
    m_environmentMapKind = WebCore::EnvironmentMapKind::Custom;
    m_environmentMapURL = sourceURL;
    send(Messages::ModelProcessModelPlayerProxy::SetEnvironmentMapData(WTF::move(data)));
}

String ModelProcessModelPlayer::environmentMapForTesting() const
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

#if ENABLE(SPATIAL_PORTAL)

void ModelProcessModelPlayer::disableEnvironmentMap()
{
    m_environmentMapKind = WebCore::EnvironmentMapKind::None;
    send(Messages::ModelProcessModelPlayerProxy::DisableEnvironmentMap());
}

void ModelProcessModelPlayer::enableSystemEnvironmentMap()
{
    m_environmentMapKind = WebCore::EnvironmentMapKind::Default;
    send(Messages::ModelProcessModelPlayerProxy::EnableSystemEnvironmentMap());
}

#endif

void ModelProcessModelPlayer::setHasPortal(bool hasPortal)
{
    if (m_hasPortal == hasPortal)
        return;

    m_hasPortal = hasPortal;
    send(Messages::ModelProcessModelPlayerProxy::SetHasPortal(m_hasPortal));
}

#if ENABLE(SPATIAL_PORTAL)

void ModelProcessModelPlayer::setPortalTransform(const WebCore::UsedPortalTransform& portalTransform)
{
    // Deliberately unconditional. Skipping the send when the value matches the default
    // would leave a portal whose portal-transform is the initial `auto` indistinguishable
    // from a standalone <model>.
    m_portalTransform = portalTransform;
    send(Messages::ModelProcessModelPlayerProxy::SetPortalTransform(m_portalTransform));
}

void ModelProcessModelPlayer::setPortalAction(WebCore::PortalActionKind kind)
{
    if (m_portalAction == kind)
        return;

    m_portalAction = kind;
    send(Messages::ModelProcessModelPlayerProxy::SetPortalAction(m_portalAction));
}

void ModelProcessModelPlayer::setAnchor(WebCore::NodeIdentifier nodeID, std::optional<WebCore::NodeIdentifier> anchorNode, const String& placement)
{
    send(Messages::ModelProcessModelPlayerProxy::SetAnchor(nodeID, anchorNode, placement));
}

struct PortalLayerBacking {
#if ENABLE(GPU_PROCESS)
    RefPtr<RemoteImageBufferSetProxy> bufferSet;
#endif
    RemoteRenderingBackendIdentifier renderingBackendID;
    ImageBufferSetIdentifier bufferSetID;
    bool isOpaque { false };
};

static std::optional<PortalLayerBacking> portalLayerBacking(WebCore::GraphicsLayer* layer)
{
#if ENABLE(GPU_PROCESS)
    RefPtr graphicsLayer = dynamicDowncast<GraphicsLayerCARemote>(layer);
    if (!graphicsLayer)
        return std::nullopt;

    RefPtr platformLayer = dynamicDowncast<PlatformCALayerRemote>(graphicsLayer->platformCALayerIgnoringStructuralLayer());
    if (!platformLayer)
        return std::nullopt;

    CheckedPtr backingStore = platformLayer->backingStore();
    if (!backingStore || backingStore->type() != RemoteLayerBackingStoreType::IOSurface)
        return std::nullopt;

    RefPtr bufferSet = backingStore->bufferSet();
    if (!bufferSet)
        return std::nullopt;

    auto renderingBackendID = bufferSet->renderingBackendIdentifier();
    if (!renderingBackendID)
        return std::nullopt;

    auto bufferSetID = bufferSet->identifier();
    return PortalLayerBacking { WTF::move(bufferSet), *renderingBackendID, bufferSetID, backingStore->isOpaque() };
#else
    UNUSED_PARAM(layer);
    return std::nullopt;
#endif
}

void ModelProcessModelPlayer::configurePortalSelectionLayers(WebCore::GraphicsLayer* selectionLayer, WebCore::GraphicsLayer* selectionMaskLayer)
{
    m_portalSelectionLayer = selectionLayer;
    m_portalSelectionMaskLayer = selectionMaskLayer;
    if (selectionMaskLayer)
        selectionMaskLayer->setOpacity(0);
    updatePortalSelectionMaskState();
}

void ModelProcessModelPlayer::setSelectedPortalPromotedChild(std::optional<WebCore::NodeIdentifier> rootNodeID)
{
    if (m_selectedPortalChildRootNodeID == rootNodeID)
        return;

    m_selectedPortalChildRootNodeID = rootNodeID;
    updatePortalSelectionMaskState();
}

void ModelProcessModelPlayer::setPortalHostedLayerSelections(Vector<WebCore::PortalHostedLayerSelection>&& selections)
{
    if (selections.size() > WebCore::maximumPortalHostedLayers)
        selections.shrink(WebCore::maximumPortalHostedLayers);
    for (auto& selection : selections) {
        if (selection.highlightRects.size() > ModelProcessModelPlayerProxy::maximumSelectionHighlightRects)
            selection.highlightRects.shrink(ModelProcessModelPlayerProxy::maximumSelectionHighlightRects);
    }

    if (m_portalHostedLayerSelections == selections)
        return;

    m_portalHostedLayerSelections = selections;
    send(Messages::ModelProcessModelPlayerProxy::SetPortalHostedLayerSelections(WTF::move(selections)));
}

void ModelProcessModelPlayer::updatePortalSelectionMaskState()
{
    RefPtr selectionLayer = m_portalSelectionLayer;
    if (!selectionLayer)
        return;

    RefPtr selectionMaskLayer = m_portalSelectionMaskLayer;
    bool suppressFlatSelectionVisuals = selectionMaskLayer && m_selectedPortalChildRootNodeID && m_displayedPortalChildren.contains(*m_selectedPortalChildRootNodeID);
    selectionLayer->setMaskLayer(suppressFlatSelectionVisuals ? WTF::move(selectionMaskLayer) : nullptr);
}

ModelProcessModelPlayer::PortalHostedLayerContentsState::PortalHostedLayerContentsState() = default;
ModelProcessModelPlayer::PortalHostedLayerContentsState::PortalHostedLayerContentsState(PortalHostedLayerContentsState&&) = default;

ModelProcessModelPlayer::PortalHostedLayerContentsState& ModelProcessModelPlayer::PortalHostedLayerContentsState::operator=(PortalHostedLayerContentsState&& other)
{
    if (this == &other)
        return *this;
#if ENABLE(GPU_PROCESS)
    setSharedBufferSet(nullptr);
    sharedBufferSet = WTF::move(other.sharedBufferSet);
#endif
    needsUpdate = other.needsUpdate;
    isRequestPending = other.isRequestPending;
    return *this;
}

ModelProcessModelPlayer::PortalHostedLayerContentsState::~PortalHostedLayerContentsState()
{
#if ENABLE(GPU_PROCESS)
    setSharedBufferSet(nullptr);
#endif
}

#if ENABLE(GPU_PROCESS)
void ModelProcessModelPlayer::PortalHostedLayerContentsState::setSharedBufferSet(RefPtr<RemoteImageBufferSetProxy>&& bufferSet)
{
    if (sharedBufferSet == bufferSet)
        return;
    if (sharedBufferSet)
        sharedBufferSet->releaseExternalReadToken();
    sharedBufferSet = WTF::move(bufferSet);
    if (sharedBufferSet)
        sharedBufferSet->retainExternalReadToken();
}
#endif

void ModelProcessModelPlayer::setPortalPromotedChildren(const Vector<WebCore::PortalPromotedChild>& children)
{
    m_portalPromotedChildren = children;
    m_portalFrameRetries = 0;
    resolvePortalHostedLayers();
}

void ModelProcessModelPlayer::portalPromotedChildDidPaint()
{
    // The paint reaches a front buffer only once its rendering update is flushed, so the fetch waits for a frame.
    for (auto& state : m_portalHostedLayerContents.values())
        state.needsUpdate = true;

#if ENABLE(VIDEO)
    if (m_portalPromotedChildren.containsIf([](auto& child) { return child.kind == WebCore::PortalHostedLayerKind::Video; }))
        m_portalHostedLayersNeedResolution = true;
#endif

    m_portalFrameRetries = 0;
    startPortalFrameTimerIfNeeded();
}

bool ModelProcessModelPlayer::hostsPortalPromotedChild(WebCore::NodeIdentifier rootNodeID) const
{
    return m_displayedPortalChildren.contains(rootNodeID);
}

void ModelProcessModelPlayer::setPromotedChildAnchor(WebCore::NodeIdentifier rootNodeID, std::optional<WebCore::NodeIdentifier> anchorNode, const String& placement)
{
    send(Messages::ModelProcessModelPlayerProxy::SetPromotedChildAnchor(rootNodeID, anchorNode, placement));
}

std::optional<WebCore::TransformationMatrix> ModelProcessModelPlayer::anchoredPromotedChildTransform(WebCore::NodeIdentifier rootNodeID) const
{
    if (!m_displayedPortalChildren.contains(rootNodeID))
        return std::nullopt;

    auto it = m_anchoredPortalChildTransforms.find(rootNodeID);
    if (it == m_anchoredPortalChildTransforms.end())
        return std::nullopt;
    return it->value;
}

void ModelProcessModelPlayer::resolvePortalHostedLayers()
{
    Vector<WebCore::PortalHostedLayer> layers;
    layers.reserveInitialCapacity(m_portalPromotedChildren.size());
    Vector<WebCore::NodeIdentifier> unresolvedRoots;
    for (auto& child : m_portalPromotedChildren) {
#if ENABLE(VIDEO)
        if (child.kind == WebCore::PortalHostedLayerKind::Video) {
            Markable<WebCore::LayerHostingContextIdentifier> videoLayerHostingContextID;
            if (RefPtr video = dynamicDowncast<WebCore::HTMLVideoElement>(WebCore::Node::fromIdentifier(child.nodeID))) {
                if (auto contextID = video->layerHostingContext().contextID)
                    videoLayerHostingContextID = WebCore::LayerHostingContextIdentifier(contextID);
            } else
                videoLayerHostingContextID = child.videoLayerHostingContextID;
            if (!videoLayerHostingContextID) {
                if (!unresolvedRoots.contains(child.rootNodeID))
                    unresolvedRoots.append(child.rootNodeID);
                continue;
            }

            layers.append({
                .nodeID = child.nodeID,
                .rootNodeID = child.rootNodeID,
                .kind = child.kind,
                .quadRectInChildSpace = child.quadRectInChildSpace,
                .childOriginInPortal = child.childOriginInPortal,
                .childSize = child.childSize,
                .transform = child.transform,
                .isOpaque = false,
                .videoLayerHostingContextID = videoLayerHostingContextID,
                .cornerRadius = child.cornerRadius,
            });
            continue;
        }
#endif

        auto backing = portalLayerBacking(child.layer.get());
        if (!backing) {
            if (!unresolvedRoots.contains(child.rootNodeID))
                unresolvedRoots.append(child.rootNodeID);
            continue;
        }

        layers.append({
            .nodeID = child.nodeID,
            .rootNodeID = child.rootNodeID,
            .kind = child.kind,
            .quadRectInChildSpace = child.quadRectInChildSpace,
            .childOriginInPortal = child.childOriginInPortal,
            .childSize = child.childSize,
            .transform = child.transform,
            .isOpaque = backing->isOpaque,
            .cornerRadius = child.cornerRadius,
        });
    }

    // A child is hosted with all of its layers or not at all, so one with a layer that has no backing store yet stays flat,
    // except if the child is already displayed in the scene we keep its previous layers in paint order until the new descendant resolves.
    if (!unresolvedRoots.isEmpty()) {
        Vector<WebCore::PortalHostedLayer> orderedLayers;
        orderedLayers.reserveInitialCapacity(m_portalPromotedChildren.size());
        Vector<WebCore::NodeIdentifier> emittedRoots;
        for (auto& child : m_portalPromotedChildren) {
            if (emittedRoots.contains(child.rootNodeID))
                continue;
            emittedRoots.append(child.rootNodeID);
            if (unresolvedRoots.contains(child.rootNodeID)) {
                if (!m_displayedPortalChildren.contains(child.rootNodeID))
                    continue;
                for (auto& previousLayer : m_portalHostedLayers) {
                    if (previousLayer.rootNodeID == child.rootNodeID)
                        orderedLayers.append(previousLayer);
                }
                continue;
            }
            for (auto& layer : layers) {
                if (layer.rootNodeID == child.rootNodeID)
                    orderedLayers.append(WTF::move(layer));
            }
        }
        layers = WTF::move(orderedLayers);
    }
    m_portalHostedLayersNeedResolution = !unresolvedRoots.isEmpty();

    // So do the children that come after the most layers the model process accepts.
    if (layers.size() > WebCore::maximumPortalHostedLayers) {
        auto firstRootOverLimit = layers[WebCore::maximumPortalHostedLayers].rootNodeID;
        auto firstLayerOfThatRoot = layers.findIf([&](auto& layer) {
            return layer.rootNodeID == firstRootOverLimit;
        });
        layers.shrink(firstLayerOfThatRoot);
    }

    m_portalHostedLayerContents.removeIf([&](auto& entry) {
        return !layers.containsIf([&](auto& layer) {
            return layer.kind != WebCore::PortalHostedLayerKind::Video
                && PortalHostedLayerKey { layer.nodeID, static_cast<uint8_t>(layer.kind) } == entry.key;
        });
    });
    for (auto& layer : layers) {
        if (layer.kind != WebCore::PortalHostedLayerKind::Video)
            m_portalHostedLayerContents.add(PortalHostedLayerKey { layer.nodeID, static_cast<uint8_t>(layer.kind) }, PortalHostedLayerContentsState { });
    }

    if (layers != m_portalHostedLayers) {
        // A child that leaves the scene is drawn flat again without waiting for the model process.
        auto displayedChildren = m_displayedPortalChildren;
        displayedChildren.removeAllMatching([&](auto rootNodeID) {
            return !layers.containsIf([&](auto& layer) {
                return layer.rootNodeID == rootNodeID;
            });
        });
        setDisplayedPortalChildren(WTF::move(displayedChildren));

        m_portalHostedLayers = layers;
        send(Messages::ModelProcessModelPlayerProxy::SetPortalHostedLayers(WTF::move(layers)));
    }

    updatePortalHostedLayerContents();
    startPortalFrameTimerIfNeeded();
}

void ModelProcessModelPlayer::updatePortalHostedLayerContents()
{
#if ENABLE(GPU_PROCESS)
    for (auto& child : m_portalPromotedChildren) {
        if (child.kind == WebCore::PortalHostedLayerKind::Video)
            continue;

        auto key = PortalHostedLayerKey { child.nodeID, static_cast<uint8_t>(child.kind) };
        auto it = m_portalHostedLayerContents.find(key);
        if (it == m_portalHostedLayerContents.end() || !it->value.needsUpdate || it->value.isRequestPending)
            continue;

        auto backing = portalLayerBacking(child.layer.get());
        if (!backing)
            continue;

        it->value.setSharedBufferSet(WTF::move(backing->bufferSet));
        auto externalReadToken = it->value.sharedBufferSet ? it->value.sharedBufferSet->externalReadToken() : std::nullopt;
        if (!externalReadToken)
            continue;

        it->value.needsUpdate = false;
        it->value.isRequestPending = true;
        sendWithAsyncReply(Messages::ModelProcessModelPlayerProxy::UpdatePortalHostedLayerContents(child.nodeID, child.kind, backing->renderingBackendID, backing->bufferSetID, *externalReadToken), [weakThis = ThreadSafeWeakPtr { *this }, nodeID = child.nodeID, kind = child.kind](bool didUpdate) {
            if (RefPtr protectedThis = weakThis)
                protectedThis->didUpdatePortalHostedLayerContents(nodeID, kind, didUpdate);
        });
    }
#endif
}

void ModelProcessModelPlayer::didUpdatePortalHostedLayerContents(WebCore::NodeIdentifier nodeID, WebCore::PortalHostedLayerKind kind, bool didUpdate)
{
    auto it = m_portalHostedLayerContents.find(PortalHostedLayerKey { nodeID, static_cast<uint8_t>(kind) });
    if (it == m_portalHostedLayerContents.end())
        return;

    it->value.isRequestPending = false;

    // Nothing is shared while the buffers are being prepared for display, or before the first paint, so try again later.
    if (!didUpdate) {
        it->value.needsUpdate = true;
        startPortalFrameTimerIfNeeded();
        return;
    }

    // A paint during the fetch may not be in the buffer that was read.
    if (it->value.needsUpdate)
        startPortalFrameTimerIfNeeded();
}

void ModelProcessModelPlayer::setDisplayedPortalChildren(Vector<WebCore::NodeIdentifier>&& rootNodeIDs)
{
    if (m_displayedPortalChildren == rootNodeIDs)
        return;

    m_displayedPortalChildren = WTF::move(rootNodeIDs);
    updatePortalSelectionMaskState();

    if (RefPtr client = m_client)
        client->didUpdateHostedPortalChildren(*this);
}

bool ModelProcessModelPlayer::hasPendingPortalWork() const
{
    if (m_portalHostedLayersNeedResolution)
        return true;

    for (auto& state : m_portalHostedLayerContents.values()) {
        if (state.needsUpdate && !state.isRequestPending)
            return true;
    }
    return false;
}

void ModelProcessModelPlayer::startPortalFrameTimerIfNeeded()
{
    // Promoted children alone are reason enough for one frame, which finds out whether they are animating.
    if (m_portalFrameTimer.isActive() || m_portalFrameRetries > portalFrameRetryLimit || (m_portalPromotedChildren.isEmpty() && !hasPendingPortalWork()))
        return;

    m_portalFrameTimer.startRepeating(portalFrameInterval);
}

void ModelProcessModelPlayer::portalFrameTimerFired()
{
    bool isAnimating = false;
    if (!m_portalPromotedChildren.isEmpty()) {
        // Animated transforms run in the UI process, so WebCore samples them here and calls back with any that changed.
        if (RefPtr client = m_client)
            isAnimating = client->willRenderPortalFrame(*this);
    }

    if (m_portalHostedLayersNeedResolution)
        resolvePortalHostedLayers();
    else
        updatePortalHostedLayerContents();

    if (isAnimating) {
        m_portalFrameRetries = 0;
        return;
    }

    if (hasPendingPortalWork() && ++m_portalFrameRetries <= portalFrameRetryLimit)
        return;

    m_portalFrameTimer.stop();
}

#endif

void ModelProcessModelPlayer::setStageMode(WebCore::StageModeOperation stagemodeOp)
{
    if (m_stageModeOperation == stagemodeOp)
        return;

    m_stageModeOperation = stagemodeOp;
    send(Messages::ModelProcessModelPlayerProxy::SetStageMode(m_stageModeOperation));
}

void ModelProcessModelPlayer::beginStageModeTransform(const WebCore::TransformationMatrix& transform)
{
    send(Messages::ModelProcessModelPlayerProxy::BeginStageModeTransform(transform));
}

void ModelProcessModelPlayer::updateStageModeTransform(const WebCore::TransformationMatrix& transform)
{
    send(Messages::ModelProcessModelPlayerProxy::UpdateStageModeTransform(transform));
}

void ModelProcessModelPlayer::endStageModeInteraction()
{
    send(Messages::ModelProcessModelPlayerProxy::EndStageModeInteraction());
}

void ModelProcessModelPlayer::animateModelToFitPortal(CompletionHandler<void(bool)>&& completionHandler)
{
    sendWithAsyncReply(Messages::ModelProcessModelPlayerProxy::AnimateModelToFitPortal(), WTF::move(completionHandler));
}

void ModelProcessModelPlayer::resetModelTransformAfterDrag()
{
    send(Messages::ModelProcessModelPlayerProxy::ResetModelTransformAfterDrag());
}

void ModelProcessModelPlayer::disableUnloadDelayForTesting()
{
    send(Messages::ModelProcessModelPlayerProxy::DisableUnloadDelayForTesting());
}

#if ENABLE(MODEL_ELEMENT_IMMERSIVE)

void ModelProcessModelPlayer::ensureImmersivePresentation(CompletionHandler<void(std::optional<WebCore::LayerHostingContextIdentifier>)>&& completion)
{
    sendWithAsyncReply(Messages::ModelProcessModelPlayerProxy::EnsureImmersivePresentation(), WTF::move(completion));
}

void ModelProcessModelPlayer::exitImmersivePresentation(CompletionHandler<void()>&& completion)
{
    sendWithAsyncReply(Messages::ModelProcessModelPlayerProxy::ExitImmersivePresentation(), WTF::move(completion));
}

#endif

#if ENABLE(CONNECTED_VOLUMETRIC_SCENE)

void ModelProcessModelPlayer::enterVolumetricPresentation(CompletionHandler<void(std::optional<WebCore::LayerHostingContextIdentifier>)>&& completion)
{
    sendWithAsyncReply(Messages::ModelProcessModelPlayerProxy::EnterVolumetricPresentation(), WTF::move(completion));
}

void ModelProcessModelPlayer::exitVolumetricPresentation()
{
    m_entityTransform = std::nullopt;
    send(Messages::ModelProcessModelPlayerProxy::ExitVolumetricPresentation());
}

void ModelProcessModelPlayer::updateVolumetricPresentationSize(const WebCore::FloatSize& volumeSizeInMeters)
{
    send(Messages::ModelProcessModelPlayerProxy::UpdateVolumetricPresentationSize(volumeSizeInMeters));
}

#endif

void ModelProcessModelPlayer::sceneGraphAsTextForTesting(std::optional<WebCore::NodeIdentifier> rootNode, Vector<std::pair<WebCore::NodeIdentifier, String>>&& modelLabels, const WebCore::ModelSceneGraphAsTextOptions& options, CompletionHandler<void(String&&)>&& completionHandler)
{
    sendWithAsyncReply(Messages::ModelProcessModelPlayerProxy::SceneGraphAsTextForTesting(rootNode, modelLabels, options), WTF::move(completionHandler));
}

void ModelProcessModelPlayer::layerTreeAsTextForTesting(uint64_t options, CompletionHandler<void(String&&)>&& completionHandler)
{
    sendWithAsyncReply(Messages::ModelProcessModelPlayerProxy::LayerTreeAsTextForTesting(options), WTF::move(completionHandler));
}

}

#endif // ENABLE(MODEL_PROCESS)
