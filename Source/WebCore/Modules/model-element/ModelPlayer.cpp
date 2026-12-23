/*
 * Copyright (C) 2021 Apple Inc. All rights reserved.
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
#include "ModelPlayer.h"

#include "FloatPoint3D.h"
#include "ImageBuffer.h"
#include "ModelPlayerAnimationState.h"
#include "ModelPlayerTransformState.h"
#include "TransformationMatrix.h"
#include <wtf/CompletionHandler.h>
#include <wtf/TZoneMallocInlines.h>

#if ENABLE(MODEL_ELEMENT_STAGE_MODE)
#include <WebCore/StageModeOperations.h>
#endif

namespace WebCore {

WTF_MAKE_TZONE_ALLOCATED_IMPL(ModelPlayer);

ModelPlayer::~ModelPlayer() = default;

bool ModelPlayer::isPlaceholder() const
{
    return false;
}

bool ModelPlayer::isWebModelPlayerInstance() const
{
    return false;
}

std::optional<ModelPlayerAnimationState> ModelPlayer::currentAnimationState(NodeIdentifier) const
{
    return std::nullopt;
}

std::optional<std::unique_ptr<ModelPlayerTransformState>> ModelPlayer::currentTransformState(NodeIdentifier) const
{
    return std::nullopt;
}

void ModelPlayer::reload(NodeIdentifier, Model&, LayoutSize, ModelPlayerAnimationState&, std::unique_ptr<ModelPlayerTransformState>&&)
{
}

void ModelPlayer::unload(NodeIdentifier)
{
}

void ModelPlayer::adoptContentsDisplayDelegateFrom(ModelPlayer&)
{
}

void ModelPlayer::visibilityStateDidChange()
{
}

void ModelPlayer::setModelHidden(NodeIdentifier, bool)
{
}

std::optional<TransformationMatrix> ModelPlayer::fittedPortalTransformForTesting() const
{
    return std::nullopt;
}

RefPtr<ImageBuffer> ModelPlayer::snapshotCurrentFrame(const FloatSize&, const ColorSpace&)
{
    return nullptr;
}

#if ENABLE(MODEL_ELEMENT_BOUNDING_BOX)

std::optional<FloatPoint3D> ModelPlayer::boundingBoxCenter(NodeIdentifier) const
{
    return std::nullopt;
}

std::optional<FloatPoint3D> ModelPlayer::boundingBoxExtents(NodeIdentifier) const
{
    return std::nullopt;
}

#endif

#if ENABLE(MODEL_ELEMENT_ENTITY_TRANSFORM)

std::optional<TransformationMatrix> ModelPlayer::entityTransform(NodeIdentifier) const
{
    return std::nullopt;
}

void ModelPlayer::setEntityTransform(NodeIdentifier, TransformationMatrix)
{
}

bool ModelPlayer::supportsTransform(TransformationMatrix)
{
    return false;
}

#endif

bool ModelPlayer::supportsMouseInteraction()
{
    return false;
}

bool ModelPlayer::supportsDragging()
{
    return true;
}

void ModelPlayer::setInteractionEnabled(bool)
{
}

#if ENABLE(MODEL_ELEMENT_ANIMATIONS_CONTROL)

void ModelPlayer::setAutoplay(NodeIdentifier, bool)
{
}

void ModelPlayer::setLoop(NodeIdentifier, bool)
{
}

void ModelPlayer::setPlaybackRate(NodeIdentifier, double, CompletionHandler<void(double effectivePlaybackRate)>&& completionHandler)
{
    completionHandler(1.0);
}

double ModelPlayer::duration(NodeIdentifier) const
{
    return 0;
}

bool ModelPlayer::paused(NodeIdentifier) const
{
    return true;
}

void ModelPlayer::setPaused(NodeIdentifier, bool, CompletionHandler<void(bool succeeded)>&& completionHandler)
{
    completionHandler(false);
}

Seconds ModelPlayer::currentTime(NodeIdentifier) const
{
    return 0_s;
}

void ModelPlayer::setCurrentTime(NodeIdentifier, Seconds, CompletionHandler<void()>&& completionHandler)
{
    completionHandler();
}

#endif

#if ENABLE(MODEL_ELEMENT_ENVIRONMENT_MAP)

void ModelPlayer::setEnvironmentMap(Ref<SharedBuffer>&&, const URL&)
{
}

void ModelPlayer::disableEnvironmentMap()
{
}

void ModelPlayer::enableSystemEnvironmentMap()
{
}

String ModelPlayer::environmentMapForTesting() const
{
    return "auto"_s;
}

#endif

#if ENABLE(MODEL_ELEMENT_PORTAL)

void ModelPlayer::setHasPortal(bool)
{
}

#endif

#if ENABLE(SPATIAL_PORTAL)

void ModelPlayer::configurePortalSelectionLayers(GraphicsLayer*, GraphicsLayer*)
{
}

void ModelPlayer::setSelectedPortalPromotedChild(std::optional<NodeIdentifier>)
{
}

void ModelPlayer::setPortalHostedLayerSelections(Vector<PortalHostedLayerSelection>&&)
{
}

void ModelPlayer::setPortalTransform(const UsedPortalTransform&)
{
}

void ModelPlayer::setPortalAction(PortalActionKind)
{
}

std::optional<FloatPoint> ModelPlayer::portalOrbitRotation() const
{
    return std::nullopt;
}

void ModelPlayer::setPortalOrbitRotation(FloatPoint)
{
}

void ModelPlayer::setAnchor(NodeIdentifier, std::optional<NodeIdentifier>, const String&)
{
}

void ModelPlayer::setPortalPromotedChildren(const Vector<PortalPromotedChild>&)
{
}

void ModelPlayer::portalPromotedChildDidPaint()
{
}

bool ModelPlayer::hostsPortalPromotedChild(NodeIdentifier) const
{
    return false;
}

void ModelPlayer::setPromotedChildAnchor(NodeIdentifier, std::optional<NodeIdentifier>, const String&)
{
}

std::optional<TransformationMatrix> ModelPlayer::anchoredPromotedChildTransform(NodeIdentifier) const
{
    return std::nullopt;
}

#endif

#if ENABLE(MODEL_ELEMENT_STAGE_MODE)

void ModelPlayer::setStageMode(StageModeOperation)
{
}

#endif

#if ENABLE(MODEL_ELEMENT_STAGE_MODE_INTERACTION)

void ModelPlayer::beginStageModeTransform(const TransformationMatrix&)
{
}

void ModelPlayer::updateStageModeTransform(const TransformationMatrix&)
{
}

void ModelPlayer::endStageModeInteraction()
{
}

void ModelPlayer::animateModelToFitPortal(CompletionHandler<void(bool)>&& completionHandler)
{
    completionHandler(false);
}

void ModelPlayer::resetModelTransformAfterDrag()
{
}

#endif

#if ENABLE(MODEL_ELEMENT_IMMERSIVE)

void ModelPlayer::ensureImmersivePresentation(CompletionHandler<void(std::optional<LayerHostingContextIdentifier>)>&& completion)
{
    ASSERT_NOT_REACHED("ModelPlayer cannot provide a layer context identifier");
    completion(std::nullopt);
}

void ModelPlayer::exitImmersivePresentation(CompletionHandler<void()>&& completion)
{
    ASSERT_NOT_REACHED("ModelPlayer cannot exit an immersive presentation");
    completion();
}

#endif

#if ENABLE(CONNECTED_VOLUMETRIC_SCENE)

void ModelPlayer::enterVolumetricPresentation(CompletionHandler<void(std::optional<LayerHostingContextIdentifier>)>&& completion)
{
    ASSERT_NOT_REACHED("ModelPlayer cannot provide a layer context identifier");
    completion(std::nullopt);
}

void ModelPlayer::exitVolumetricPresentation()
{
    ASSERT_NOT_REACHED("ModelPlayer cannot exit a volumetric presentation");
}

void ModelPlayer::updateVolumetricPresentationSize(const FloatSize&)
{
    ASSERT_NOT_REACHED("ModelPlayer cannot be presented in a volumetric scene");
}

#endif

#if HAVE(SUPPORT_HDR_DISPLAY) && ENABLE(PIXEL_FORMAT_RGBA16F)
void ModelPlayer::setDynamicRangeLimit(PlatformDynamicRangeLimit, float, bool)
{
}

std::optional<double> ModelPlayer::getEffectiveDynamicRangeLimitValue() const
{
    return std::nullopt;
}
#endif

#if ENABLE(MODEL_PROCESS)
void ModelPlayer::sceneGraphAsTextForTesting(std::optional<NodeIdentifier>, Vector<std::pair<NodeIdentifier, String>>&&, const ModelSceneGraphAsTextOptions&, CompletionHandler<void(String&&)>&& completionHandler)
{
    completionHandler({ });
}

void ModelPlayer::layerTreeAsTextForTesting(uint64_t, CompletionHandler<void(String&&)>&& completionHandler)
{
    completionHandler({ });
}
#endif


} // namespace WebCore
