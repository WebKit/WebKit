/*
 * Copyright (C) 2025 Apple Inc. All rights reserved.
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

#if HAVE(WEBGPU_IMPLEMENTATION)

#include "Mesh.h"
#include "WebKitMesh.h"
#include <WebCore/IntSize.h>
#include <WebCore/Model.h>
#include <WebCore/WebGPUPredefinedColorSpace.h>
#include <wtf/TZoneMalloc.h>

namespace WebCore {
class IOSurface;
}

namespace WebKit {

class MeshImpl final : public Mesh {
    WTF_MAKE_TZONE_ALLOCATED(MeshImpl);
public:
    static Ref<MeshImpl> create(Ref<WebMesh>&& mesh, Vector<UniqueRef<WebCore::IOSurface>>&& renderBuffers, const WebCore::IntSize& renderBufferSize, bool standardDynamicRange)
    {
        return adoptRef(*new MeshImpl(WTF::move(mesh), WTF::move(renderBuffers), renderBufferSize, standardDynamicRange));
    }

    virtual ~MeshImpl();

#if PLATFORM(COCOA)
    Vector<MachSendRight> ioSurfaceHandles() final;
    void updateRenderBuffers(WebModel::ResizeMeshDescriptor&&) final;
    RefPtr<WebCore::NativeImage> copyNativeImage(uint32_t bufferIndex) final;
#endif

private:
    MeshImpl(Ref<WebMesh>&&, Vector<UniqueRef<WebCore::IOSurface>>&&, const WebCore::IntSize& renderBufferSize, bool standardDynamicRange);

    MeshImpl(const MeshImpl&) = delete;
    MeshImpl(MeshImpl&&) = delete;
    MeshImpl& operator=(const MeshImpl&) = delete;
    MeshImpl& operator=(MeshImpl&&) = delete;

    bool isMeshImpl() const final { return true; }

    void setLabelInternal(const String&) final;
    void updateModel(WebCore::NodeIdentifier, Vector<WebModel::UpdateMeshDescriptor>&&) final;
    void updateTexture(Vector<WebModel::UpdateTextureDescriptor>&&) final;
    void updateMaterial(Vector<WebModel::UpdateMaterialDescriptor>&&) final;
    void setEntityTransform(const WebModel::Float4x4&) final;
#if ENABLE(SPATIAL_PORTAL)
    void setPortalChildTransform(WebCore::NodeIdentifier, const WebModel::Float4x4&) final;
    void setModelHidden(WebCore::NodeIdentifier, bool hidden) final;
    bool updatePortalContentTexture(const WebModel::TypedResourceId&, IOSurfaceRef, bool, uint64_t) final;
    void removePortalContentTexture(uint64_t) final;
    void clearPortalContentTextures() final;
    void setPortalContentOrder(Vector<WebModel::TypedResourceId>&&) final;
#if PLATFORM(COCOA)
    void setSelectedPortalContentTextures(Vector<WebModel::TypedResourceId>&&) final;
    Vector<MachSendRight> updateSelectionOcclusionMaskBuffers(WebModel::ResizeMeshDescriptor&&) final;
#endif
#endif
#if PLATFORM(COCOA)
    std::optional<WebModel::Float4x4> entityTransform() const final;
#if ENABLE(SPATIAL_PORTAL)
    std::optional<WebModel::Float4x4> resolvedPortalTransform() const final;
#endif
    void removeModel(WebCore::NodeIdentifier) final;
#endif
    void setFOV(float) final;
    void play(bool) final;
    void setEnvironmentMap(WebModel::UpdateTextureDescriptor&&) final;
#if ENABLE(SPATIAL_PORTAL)
    void setDefaultEnvironmentMap() final;
    void removeEnvironmentMap() final;
#endif
    void updateContentsHeadroom(float) final;

    void render(uint32_t textureIndex, Function<void(bool)>&&) final;
    void processRemovals(Vector<WebModel::TypedResourceId>&& meshRemovals, Vector<WebModel::TypedResourceId>&& materialRemovals, Vector<WebModel::TypedResourceId>&& textureRemovals, CompletionHandler<void(bool)>&&) final;

    const Ref<WebMesh> m_backing;
#if PLATFORM(COCOA)
    Vector<UniqueRef<WebCore::IOSurface>> m_renderBuffers;
#if ENABLE(SPATIAL_PORTAL)
    Vector<UniqueRef<WebCore::IOSurface>> m_selectionMaskBuffers;
#endif
#endif
    // The size of the render buffers, which the Web Process knows, even if they could not be created.
    WebCore::IntSize m_renderBufferSize;
    const bool m_standardDynamicRange { false };
#if HAVE(SUPPORT_HDR_DISPLAY)
    std::optional<float> m_contentsHeadroom;
#endif
};

}

SPECIALIZE_TYPE_TRAITS_BEGIN(WebKit::MeshImpl)
    static bool isType(const WebKit::Mesh& mesh) { return mesh.isMeshImpl(); }
SPECIALIZE_TYPE_TRAITS_END()

#endif
