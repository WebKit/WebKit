/*
 * Copyright (C) 2024 Apple Inc. All rights reserved.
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

#pragma once

#if PLATFORM(COCOA) && ENABLE(MODEL_CONTEXT)

#import "WKPortalPlatformInterface.h"
#import <WebCore/ModelContext.h>
#import <WebCore/PlatformLayerIdentifier.h>
#import <wtf/RefCountedAndCanMakeWeakPtr.h>
#import <wtf/RetainPtr.h>
#import <wtf/TZoneMalloc.h>
#import <wtf/UniqueRef.h>
#import <wtf/Vector.h>
#import <wtf/WeakPtr.h>

#if ENABLE(CONNECTED_VOLUMETRIC_SCENE)
#import "VolumetricSceneContentContext.h"
#import <WebCore/FloatPoint3D.h>
#import <WebCore/NodeIdentifier.h>
#import <wtf/CompletionHandler.h>
#endif

#if ENABLE(CONNECTED_VOLUMETRIC_SCENE) && ENABLE(SPATIAL_PORTAL) && ENABLE(GAZE_GLOW_FOR_INTERACTION_REGIONS)
#import <WebCore/PortalTransform.h>
#endif

OBJC_CLASS WKPageHostedPortalView;
OBJC_PROTOCOL(WKPortalPresentation);
OBJC_CLASS WKPortalVolumetricSceneController;
OBJC_CLASS UIView;
OBJC_CLASS _UIRemoteView;

namespace WebKit {

class WebPageProxy;

class PortalPresentationManagerProxy : public RefCountedAndCanMakeWeakPtr<PortalPresentationManagerProxy> {
    WTF_MAKE_TZONE_ALLOCATED(PortalPresentationManagerProxy);
public:
    static Ref<PortalPresentationManagerProxy> create(WebPageProxy& page)
    {
        return adoptRef(*new PortalPresentationManagerProxy(page));
    }

    virtual ~PortalPresentationManagerProxy();

    RetainPtr<WKPageHostedPortalView> setUpModelView(Ref<WebCore::ModelContext>);
    RetainPtr<UIView> startDragForModel(const WebCore::PlatformLayerIdentifier&);
    void doneWithCurrentDragSession();
    void invalidateModel(const WebCore::PlatformLayerIdentifier&);
    void invalidateAllModels();
    void pageScaleDidChange(CGFloat);

    // FIXME: https://bugs.webkit.org/show_bug.cgi?id=326770
#if !PLATFORM(VISION)
    bool setUpModelPresentation(Ref<WebCore::ModelContext>, WKPortalPlatformInterface *);
    Vector<RetainPtr<WKPortalPresentation>> presentationsForTesting() const;
#endif

    static constexpr WebCore::ModelRenderingStrategy defaultRenderingStrategy()
    {
#if PLATFORM(VISION)
        return WebCore::ModelRenderingStrategy::Hosted;
#else
        return WebCore::ModelRenderingStrategy::Composited;
#endif
    }

    WebCore::ModelRenderingStrategy renderingStrategy() const { return m_renderingStrategy; }
    void setRenderingStrategy(WebCore::ModelRenderingStrategy);
    void addRenderingStrategyObserver(WKPortalPresentation *);
    void removeRenderingStrategyObserver(WKPortalPresentation *);

#if ENABLE(CONNECTED_VOLUMETRIC_SCENE)
    void showVolumetricScene(WebCore::NodeIdentifier, const VolumetricSceneContentContext&, CompletionHandler<void(bool)>&&);
    void reconnectVolumetricSceneToContentContext(WebCore::NodeIdentifier, const VolumetricSceneContentContext&);
    void hideVolumetricScene(WebCore::NodeIdentifier);
    void hideAllVolumetricScenes();
    void updateVolumetricSceneHitSphere(WebCore::NodeIdentifier, const WebCore::FloatPoint3D& center, float radius);
    void updateVolumetricSceneContentSize(WebCore::NodeIdentifier, const WebCore::FloatSize&);
#if ENABLE(SPATIAL_PORTAL) && ENABLE(GAZE_GLOW_FOR_INTERACTION_REGIONS)
    void updateVolumetricSceneInteractionLayers(WebCore::NodeIdentifier, const Vector<WebCore::PortalInteractionLayer>&);
#endif
    String volumetricSceneAsTextForTesting(WebCore::NodeIdentifier) const;
#endif

private:
    explicit PortalPresentationManagerProxy(WebPageProxy&);

    struct PortalPresentation {
        WTF_DEPRECATED_MAKE_FAST_ALLOCATED(PortalPresentation);

    public:
        Ref<WebCore::ModelContext> modelContext;
        RetainPtr<_UIRemoteView> remoteModelView;
        RetainPtr<WKPageHostedPortalView> pageHostedPortalView;
        // FIXME: https://bugs.webkit.org/show_bug.cgi?id=326770
#if !PLATFORM(VISION)
        RetainPtr<WKPortalPresentation> presentation;
#endif
    };

    PortalPresentation& ensurePortalPresentation(Ref<WebCore::ModelContext>, const WebPageProxy&);

    HashMap<WebCore::PlatformLayerIdentifier, UniqueRef<PortalPresentation>> m_portalPresentations;
    HashSet<WebCore::PlatformLayerIdentifier> m_activelyDraggedModelLayerIDs;
    WeakPtr<WebPageProxy> m_page;

    WebCore::ModelRenderingStrategy m_renderingStrategy { defaultRenderingStrategy() };
    Vector<RetainPtr<WKPortalPresentation>> m_renderingStrategyObservers;

#if ENABLE(CONNECTED_VOLUMETRIC_SCENE)
    struct VolumetricScenePresentation {
        WTF_DEPRECATED_MAKE_FAST_ALLOCATED(VolumetricScenePresentation);

    public:
        WebCore::LayerHostingContextIdentifier contentContext;
        RetainPtr<WKPortalVolumetricSceneController> sceneController;
        std::optional<WebCore::FloatSize> frontFaceContentSize;
        std::optional<float> hitSphereRadius;
        size_t interactionLayerCount { 0 };
    };

    HashMap<WebCore::NodeIdentifier, UniqueRef<VolumetricScenePresentation>> m_volumetricScenes;
#endif
};

}

#endif // PLATFORM(COCOA) && ENABLE(MODEL_CONTEXT)
