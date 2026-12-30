/*
 * Copyright (C) 2024 Apple, Inc. All rights reserved.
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

#if ENABLE(WEBXR_LAYERS)

#include "WebXRLayer.h"
#include "XRLayerInit.h"
#include "XRLayerLayout.h"
#include "XRLayerQuality.h"
#include "XRProjectionLayerInit.h"
#include <wtf/TZoneMalloc.h>

namespace WebCore {

class WebGLOpaqueTexture;
class WebXRRigidTransform;
class WebXRSession;
class WebXRSpace;
class XRLayerBacking;

class XRCompositionLayer : public WebXRLayer {
    WTF_MAKE_TZONE_ALLOCATED(XRCompositionLayer);

public:
    virtual ~XRCompositionLayer();

    using WebXRLayerInit = Variant<
        XRLayerInit,
        XRProjectionLayerInit
    >;
    const WebXRLayerInit& init() const LIFETIME_BOUND { return m_init; }

    XRLayerLayout layout() const { return m_layout; }
    void setLayout(XRLayerLayout layout) { m_layout = layout; }

    bool blendTextureSourceAlpha() const { return m_blendTextureSourceAlpha; }
    void setBlendTextureSourceAlpha(bool blendTextureSourceAlpha) { m_blendTextureSourceAlpha = blendTextureSourceAlpha; }

    bool forceMonoPresentation() const { return m_forceMonoPresentation; }
    void setForceMonoPresentation(bool forceMonoPresentation) { m_forceMonoPresentation = forceMonoPresentation; }

    float opacity() const { return 1.f; }
    void setOpacity(float) { }

    uint32_t mipLevels() const { return 1; }

    XRLayerQuality quality() const { return XRLayerQuality::Default; }
    void setQuality(XRLayerQuality) { }

    // FIXME: No backend detects a resource loss yet, so nothing sets this to true again after the first draw.
    bool needsRedraw() const { return m_needsRedraw; }
    void setNeedsRedraw(bool needsRedraw) { m_needsRedraw = needsRedraw; }

    bool isStatic() const { return m_isStatic; }
    void setIsStatic(bool isStatic) { m_isStatic = isStatic; }

    void markContentUpdated() { m_contentUpdatedThisFrame = true; }

    XRLayerBacking& backing() LIFETIME_BOUND;
    PlatformXR::LayerHandle layerHandle() const final;
    WebXRSession* session() const;

    bool isDestroyed() const final { return m_destroyed; }
    void destroy();

    const Vector<RefPtr<WebGLOpaqueTexture>>& colorTextures() const LIFETIME_BOUND { return m_colorTextures; }
    void setColorTextures(Vector<RefPtr<WebGLOpaqueTexture>>&&);

    const Vector<RefPtr<WebGLOpaqueTexture>>& depthStencilTextures() const LIFETIME_BOUND { return m_depthStencilTextures; }
    void setDepthStencilTextures(Vector<RefPtr<WebGLOpaqueTexture>>&&);

    const WebXRSpace& space() const;
    void setSpace(WebXRSpace&);
    const WebXRRigidTransform& transform() const;
    void setTransform(WebXRRigidTransform&);

protected:
    // Used by XRProjectionLayer, which has no associated reference space or transform.
    XRCompositionLayer(ScriptExecutionContext*, WebXRSession&, Ref<XRLayerBacking>&&, const WebXRLayerInit&);
    // Used by non-projection composition layers.
    XRCompositionLayer(ScriptExecutionContext*, WebXRSession&, Ref<XRLayerBacking>&&, const WebXRLayerInit&, Ref<WebXRSpace>, RefPtr<WebXRRigidTransform>);

    void fillInCommonDeviceLayerData(PlatformXR::DeviceLayer&) const;

    void startFrame(PlatformXR::FrameData&) override;
    PlatformXR::DeviceLayer endFrame() override;

    // Composition layers fill in their specific data in their overrides.
    virtual void fillInTypeSpecificDeviceLayerData(PlatformXR::DeviceLayer&) const { }

    const PlatformXR::Pose& poseInLocalSpace() const LIFETIME_BOUND { return m_poseInLocalSpace; }

    const Ref<XRLayerBacking> m_backing;
    const WebXRLayerInit m_init;

private:
    bool isXRCompositionLayer() const final { return true; }

    void recomputePose();
    void destroyResources();

    WeakPtr<WebXRSession> m_session;

    bool m_destroyed { false };
    bool m_isStatic { false };
    bool m_needsRedraw { true };
    bool m_contentUpdatedThisFrame { false };
    XRLayerLayout m_layout { XRLayerLayout::Stereo };
    bool m_blendTextureSourceAlpha { false };
    bool m_forceMonoPresentation { false };

    Vector<RefPtr<WebGLOpaqueTexture>> m_colorTextures;
    Vector<RefPtr<WebGLOpaqueTexture>> m_depthStencilTextures;

    RefPtr<WebXRSpace> m_space;
    RefPtr<WebXRRigidTransform> m_transform;
    PlatformXR::Pose m_poseInLocalSpace;
};

} // namespace WebCore

SPECIALIZE_TYPE_TRAITS_BEGIN(WebCore::XRCompositionLayer)
    static bool isType(const WebCore::WebXRLayer& layer) { return layer.isXRCompositionLayer(); }
SPECIALIZE_TYPE_TRAITS_END()

#endif // ENABLE(WEBXR_LAYERS)
