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

#if ENABLE(GPU_PROCESS_MODEL)

#include "ModelTypes.h"
#include "RemoteGPU.h"
#include "RemoteNativeImageIdentifier.h"
#include "StreamMessageReceiver.h"
#include "WebModelIdentifier.h"
#include <WebCore/NodeIdentifier.h>
#include <wtf/HashMap.h>
#include <wtf/Ref.h>
#include <wtf/TZoneMalloc.h>
#include <wtf/Vector.h>
#include <wtf/WeakRef.h>
#include <wtf/text/WTFString.h>

#if ENABLE(SPATIAL_PORTAL) && ENABLE(VIDEO) && PLATFORM(COCOA)
#include <CoreVideo/CVPixelBuffer.h>
#include <wtf/MediaTime.h>
#include <wtf/ObjectIdentifier.h>
#include <wtf/RetainPtr.h>
#endif

namespace WebCore {
class Mesh;
#if ENABLE(SPATIAL_PORTAL) && ENABLE(VIDEO) && PLATFORM(COCOA)
class PixelBufferConverter;
#endif
}
namespace WebModel {
struct Float3;
struct Float4x4;
struct MeshDescriptor;
struct TextureDescriptor;
struct UpdateMaterialDescriptor;
struct UpdateMeshDescriptor;
struct UpdateTextureDescriptor;
}

namespace IPC {
class Connection;
class StreamServerConnection;
}

namespace WebKit {

class GPUConnectionToWebProcess;
class ObjectHeap;

class RemoteMesh final : public IPC::StreamMessageReceiver {
    WTF_MAKE_TZONE_ALLOCATED(RemoteMesh);
public:
    static Ref<RemoteMesh> create(GPUConnectionToWebProcess& gpuConnectionToWebProcess, RemoteGPU& gpu, WebKit::Mesh& mesh, ModelObjectHeap& objectHeap, Ref<IPC::StreamServerConnection>&& streamConnection, WebModelIdentifier identifier, bool standardDynamicRange = false)
    {
        return adoptRef(*new RemoteMesh(gpuConnectionToWebProcess, gpu, mesh, objectHeap, WTF::move(streamConnection), identifier, standardDynamicRange));
    }

    virtual ~RemoteMesh();

    std::optional<SharedPreferencesForWebProcess> sharedPreferencesForWebProcess() const { return m_gpu->sharedPreferencesForWebProcess(); }

    void stopListeningForIPC();

private:
    friend class ModelObjectHeap;

    RemoteMesh(GPUConnectionToWebProcess&, RemoteGPU&, WebKit::Mesh&, ModelObjectHeap&, Ref<IPC::StreamServerConnection>&&, WebModelIdentifier, bool standardDynamicRange);

    RemoteMesh(const RemoteMesh&) = delete;
    RemoteMesh(RemoteMesh&&) = delete;
    RemoteMesh& operator=(const RemoteMesh&) = delete;
    RemoteMesh& operator=(RemoteMesh&&) = delete;

    WebKit::Mesh& backing() LIFETIME_BOUND { return m_backing; }

    RefPtr<IPC::Connection> connection() const;

    void didReceiveStreamMessage(IPC::StreamServerConnection&, IPC::Decoder&) final;

    void destruct();

    void setLabel(String&&);
    void updateModel(WebCore::NodeIdentifier, Vector<WebModel::UpdateMeshDescriptor>&&);
    void removeModel(WebCore::NodeIdentifier);
    void updateTexture(Vector<WebModel::UpdateTextureDescriptor>&&, CompletionHandler<void(bool)>&&);
    void updateMaterial(Vector<WebModel::UpdateMaterialDescriptor>&&, CompletionHandler<void(bool)>&&);
    void updateTransform(const WebModel::Float4x4& transform);
#if ENABLE(SPATIAL_PORTAL)
    void updatePortalChildTransform(WebCore::NodeIdentifier, const WebModel::Float4x4&);
    void setModelHidden(WebCore::NodeIdentifier, bool hidden);
    void setPortalContentSources(Vector<WebModel::PortalContentSource>&&, CompletionHandler<void(bool)>&&);
    void setSelectedPortalContentTextures(Vector<WebModel::TypedResourceId>&&, CompletionHandler<void(bool)>&&);
    void updateSelectionOcclusionMaskBuffers(unsigned, unsigned, CompletionHandler<void(Vector<MachSendRight>&&)>&&);
#endif
    void setFOV(float fovY);
    void play(bool);
    void setEnvironmentMap(WebModel::UpdateTextureDescriptor&&);
#if ENABLE(SPATIAL_PORTAL)
    void setDefaultEnvironmentMap();
    void removeEnvironmentMap();
#endif
    void updateContentsHeadroom(float);
    void updateRenderBuffers(unsigned, unsigned, CompletionHandler<void(Vector<MachSendRight>&&)>&&);
    void copyNativeImage(uint32_t bufferIndex, RemoteNativeImageReference);

    void render(uint32_t textureIndex, CompletionHandler<void(bool)>&&);
#if ENABLE(SPATIAL_PORTAL) && HAVE(IOSURFACE)
#if ENABLE(VIDEO) && PLATFORM(COCOA)
    struct FetchedVideoFrame {
        WebCore::MediaPlayerIdentifier mediaPlayerIdentifier;
        RetainPtr<CVPixelBufferRef> pixelBuffer;
        MediaTime presentationTime;
    };
    void finishRender(uint32_t textureIndex, CompletionHandler<void(bool)>&&, Vector<FetchedVideoFrame>&& = { });
    bool updatePortalContentTextures(const Vector<FetchedVideoFrame>&);
#else
    bool updatePortalContentTextures();
#endif
#endif
    void processRemovals(Vector<WebModel::TypedResourceId>&& meshRemovals, Vector<WebModel::TypedResourceId>&& materialRemovals, Vector<WebModel::TypedResourceId>&& textureRemovals, CompletionHandler<void(bool)>&&);

    const Ref<WebKit::Mesh> m_backing;
    WeakRef<ModelObjectHeap> m_objectHeap;
    const Ref<IPC::StreamServerConnection> m_streamConnection;
    const WebModelIdentifier m_identifier;
    ThreadSafeWeakPtr<GPUConnectionToWebProcess> m_gpuConnectionToWebProcess;
    WeakRef<RemoteGPU> m_gpu;
#if ENABLE(SPATIAL_PORTAL)
    struct PortalContentTextureState {
        Vector<uint64_t> mappedBuffers;
        uint64_t boundBuffer { 0 };
#if ENABLE(VIDEO) && PLATFORM(COCOA)
        Vector<RetainPtr<CVPixelBufferRef>> retainedVideoPixelBuffers;
        uintptr_t lastSourceVideoPixelBufferAddress { 0 };
        uint32_t lastSourceVideoSurfaceID { 0 };
        uint32_t lastSourceVideoSurfaceSeed { 0 };
        MediaTime lastSourceVideoPresentationTime { MediaTime::invalidTime() };
#endif
    };
    Vector<WebModel::PortalContentSource> m_portalContentSources;
    Vector<PortalContentTextureState> m_portalContentTextureStates;
#if ENABLE(VIDEO) && PLATFORM(COCOA)
    struct PendingRenderIdentifierType;
    using PendingRenderIdentifier = AtomicObjectIdentifier<PendingRenderIdentifierType>;
    std::unique_ptr<WebCore::PixelBufferConverter> m_videoPixelBufferConverter;
    HashMap<PendingRenderIdentifier, CompletionHandler<void(bool)>> m_pendingRenderCompletions;
#endif
#endif
    bool m_isStopped { false };
    const bool m_standardDynamicRange { false };
    HashMap<int64_t, WebModel::MeshDescriptor> m_meshDescriptors;
};

} // namespace WebKit

#endif
