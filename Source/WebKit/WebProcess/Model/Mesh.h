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

#include <WebCore/NodeIdentifier.h>
#include <wtf/CompletionHandler.h>
#include <wtf/Ref.h>
#include <wtf/RefCounted.h>
#include <wtf/RefCountedAndCanMakeWeakPtr.h>
#include <wtf/WeakPtr.h>
#include <wtf/text/WTFString.h>

#if PLATFORM(COCOA)
#include <simd/simd.h>
#include <wtf/MachSendRight.h>
#endif

#if ENABLE(GPU_PROCESS_MODEL)
#include <WebCore/ColorSpace.h>
#endif

#if ENABLE(SPATIAL_PORTAL) && PLATFORM(COCOA)
#include "ImageBufferSetIdentifier.h"
#include <IOSurface/IOSurfaceRef.h>
#include <WebCore/FloatPoint3D.h>
#include <WebCore/FloatRect.h>
#include <WebCore/FloatSize.h>
#if ENABLE(VIDEO)
#include <WebCore/MediaPlayerIdentifier.h>
#endif
#include <WebCore/PortalTransform.h>
#include <WebCore/RenderStyleConstants.h>
#include <WebCore/TransformationMatrix.h>
#endif

namespace WebModel {
struct ResizeMeshDescriptor;
}

namespace WebCore {
class FloatPoint3D;
class NativeImage;
class TransformationMatrix;
struct UsedPortalTransform;
enum class StageModeOperation : bool;
}

namespace WebModel {
struct Float3;
struct Float4x4;
struct ImageAsset;
struct MeshDescriptor;
struct TextureDescriptor;
struct TypedResourceId;
struct UpdateMaterialDescriptor;
struct UpdateMeshDescriptor;
struct UpdateTextureDescriptor;
}

namespace WebKit {

#if ENABLE(SPATIAL_PORTAL) && PLATFORM(COCOA)
struct PortalChildQuad {
    WebCore::NodeIdentifier nodeID;
    WebCore::NodeIdentifier rootNodeID;
    WebCore::PortalHostedLayerKind kind { WebCore::PortalHostedLayerKind::Content };
    std::optional<ImageBufferSetIdentifier> bufferSet;
#if ENABLE(VIDEO)
    std::optional<WebCore::MediaPlayerIdentifier> mediaPlayerIdentifier;
#endif
    bool isOpaque { false };
    WebCore::FloatRect quadRectInChildSpace;
    WebCore::FloatPoint childOriginInPortal;
    WebCore::FloatSize childSize;
    WebCore::TransformationMatrix transform;
    std::optional<WebCore::TransformationMatrix> anchorStageTransform;
    WebCore::PositionContextType anchorPositionContext { WebCore::PositionContextType::Container };
    bool isStagePositioned { false };
    WebCore::FloatPoint3D stagePosition;

    bool operator==(const PortalChildQuad&) const = default;
};
#endif

class Mesh : public RefCountedAndCanMakeWeakPtr<Mesh> {
public:
    virtual ~Mesh() = default;

#if ENABLE(GPU_PROCESS_MODEL)
    // The GPU process creates the render buffers, and the Web Process reads them through images of
    // their contents. They have 16-bit float components in the extended linear Display P3 color
    // space, or 8-bit components in the linear Display P3 color space for the standard dynamic range.
    static bool renderBuffersHaveFloatComponents(bool standardDynamicRange)
    {
#if ENABLE(PIXEL_FORMAT_RGBA16F)
        return !standardDynamicRange;
#else
        UNUSED_PARAM(standardDynamicRange);
        return false;
#endif
    }
    static const WebCore::ColorSpace& renderBufferColorSpace(bool standardDynamicRange)
    {
        return renderBuffersHaveFloatComponents(standardDynamicRange) ? WebCore::ColorSpace::ExtendedLinearDisplayP3() : WebCore::ColorSpace::LinearDisplayP3();
    }
    // The images of the render buffers with float components are opaque, as that format does not tell
    // whether the contents are.
    static bool renderBufferImageHasAlpha(bool standardDynamicRange) { return !renderBuffersHaveFloatComponents(standardDynamicRange); }
#endif

    String label() const { return m_label; }

    void setLabel(String&& label)
    {
        m_label = WTF::move(label);
        setLabelInternal(m_label);
    }

    virtual void updateModel(WebCore::NodeIdentifier, Vector<WebModel::UpdateMeshDescriptor>&&) = 0;
    virtual void updateTexture(Vector<WebModel::UpdateTextureDescriptor>&&) = 0;
    virtual void updateMaterial(Vector<WebModel::UpdateMaterialDescriptor>&&) = 0;
    virtual bool isRemoteMeshProxy() const { return false; }
    virtual bool isMeshImpl() const { return false; }
    virtual void setEntityTransform(const WebModel::Float4x4&) = 0;
    virtual void setScale(float) { }
    virtual void setFOV(float) { }
    virtual void setViewportSize(float, float) { }
    virtual void setStageMode(WebCore::StageModeOperation) { }
    virtual void setRotation(float, float = 0.f, float = 0.f) { }
#if ENABLE(SPATIAL_PORTAL)
    virtual void setPortalTransform(const WebCore::UsedPortalTransform&) { }
    virtual void setPortalChildStagePosition(WebCore::NodeIdentifier, const WebCore::FloatPoint3D&) { }
    virtual void setPortalChildTransform(WebCore::NodeIdentifier, const WebModel::Float4x4&) { }
#if PLATFORM(COCOA)
    virtual void setPortalChildQuads(Vector<PortalChildQuad>&&) { }
    virtual void setSelectedPortalChild(std::optional<WebCore::NodeIdentifier>) { }
    virtual void setSelectedPortalContentTextures(Vector<WebModel::TypedResourceId>&&) { }
    virtual void updateSelectionOcclusionMaskBuffers(unsigned, unsigned, CompletionHandler<void(Vector<MachSendRight>&&)>&& callback) { callback({ }); }
    virtual Vector<MachSendRight> updateSelectionOcclusionMaskBuffers(WebModel::ResizeMeshDescriptor&&) { return { }; }
    virtual bool updatePortalContentTexture(const WebModel::TypedResourceId&, IOSurfaceRef, bool, uint64_t) { return false; }
    virtual void removePortalContentTexture(uint64_t) { }
    virtual void clearPortalContentTextures() { }
    virtual void setPortalContentOrder(Vector<WebModel::TypedResourceId>&&) { }
#endif
#endif
    virtual void play(bool) = 0;
    virtual void setEnvironmentMap(WebModel::UpdateTextureDescriptor&&) = 0;
#if ENABLE(SPATIAL_PORTAL)
    virtual void setDefaultEnvironmentMap() = 0;
    virtual void removeEnvironmentMap() = 0;
#endif
    virtual void updateContentsHeadroom(float) = 0;

    virtual void render(uint32_t textureIndex, Function<void(bool)>&&) = 0;
    virtual void processRemovals(Vector<WebModel::TypedResourceId>&& meshRemovals, Vector<WebModel::TypedResourceId>&& materialRemovals, Vector<WebModel::TypedResourceId>&& textureRemovals, CompletionHandler<void(bool)>&&) = 0;
#if PLATFORM(COCOA)
    virtual std::optional<WebModel::Float4x4> entityTransform() const = 0;
#if ENABLE(SPATIAL_PORTAL)
    virtual std::optional<WebModel::Float4x4> resolvedPortalTransform() const = 0;
    virtual std::optional<WebCore::TransformationMatrix> anchoredPortalChildTransform(WebCore::NodeIdentifier) const { return std::nullopt; }
#endif
    virtual Vector<MachSendRight> ioSurfaceHandles() { return { }; }
    // A copy of the contents of the render buffer, as the render buffer is drawn to again.
    virtual RefPtr<WebCore::NativeImage> copyNativeImage(uint32_t bufferIndex) = 0;
    virtual void updateRenderBuffers(WebModel::ResizeMeshDescriptor&&) { }
    virtual void sizeDidChange(unsigned, unsigned, CompletionHandler<void(Vector<MachSendRight>&&)>&& callback) { callback({ }); }
    virtual std::optional<std::pair<simd_float4, simd_float4>> centerAndExtents(WebCore::NodeIdentifier) const { return std::nullopt; }
    virtual void removeModel(WebCore::NodeIdentifier) { }
#endif

protected:
    Mesh() = default;

private:
    Mesh(const Mesh&) = delete;
    Mesh(Mesh&&) = delete;
    Mesh& operator=(const Mesh&) = delete;
    Mesh& operator=(Mesh&&) = delete;

    virtual void setLabelInternal(const String&) = 0;

    String m_label;
};

#define WEBMODEL_WEB_MODEL_PLAYER_DECLARE_DIFFUSE_AND_SPECULAR_TEXTURES \
WebModel::ImageAsset diffuseTexture { \
    .dataHandle = loadData(adoptCF(static_cast<CFStringRef>(@"modelDefaultDiffuseData"))), \
    .width = 64, \
    .height = 64, \
    .depth = 1, \
    .textureType = ::WebGPU::TextureViewDimension::Cube, \
    .pixelFormat = ::WebGPU::TextureFormat::R16float, \
    .mipmapLevelCount = 1, \
    .arrayLength = 6, \
    .textureUsage = ::WebGPU::TextureUsage::TextureBinding, \
    .swizzle = { } \
}; \
WebModel::ImageAsset specularTexture { \
    .dataHandle = loadData(adoptCF(static_cast<CFStringRef>(@"modelDefaultSpecularData"))), \
    .width = 256, \
    .height = 256, \
    .depth = 1, \
    .textureType = ::WebGPU::TextureViewDimension::Cube, \
    .pixelFormat = ::WebGPU::TextureFormat::R16float, \
    .mipmapLevelCount = 9, \
    .arrayLength = 6, \
    .textureUsage = ::WebGPU::TextureUsage::TextureBinding, \
    .swizzle = { } \
};

}
