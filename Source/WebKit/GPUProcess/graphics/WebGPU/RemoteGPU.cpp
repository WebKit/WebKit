/*
 * Copyright (C) 2021-2023 Apple Inc. All rights reserved.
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
#include "RemoteGPU.h"

#if ENABLE(GPU_PROCESS) && ENABLE(WEBGPU)

#include "GPUConnectionToWebProcess.h"
#include "Logging.h"
#include "MeshImpl.h"
#include "ModelObjectHeap.h"
#include "RemoteAdapter.h"
#include "RemoteCompositorIntegration.h"
#include "RemoteGPUMessages.h"
#include "RemoteGPUProxyMessages.h"
#include "RemoteImageBufferSet.h"
#include "RemoteMesh.h"
#include "RemotePresentationContext.h"
#include "RemoteRenderingBackend.h"
#if ENABLE(WEBGPU_SWIFT)
#include "RemoteWebGPUSwiftDispatcher.h"
#endif
#include "StreamServerConnection.h"
#include "WebGPUDescriptorDeserializers.h"
#include "WebGPUObjectHeap.h"
#include <WebCore/ImageBuffer.h>
#include <WebCore/RenderingResourceIdentifier.h>
#include <WebCore/WebGPU.h>
#include <WebCore/WebGPUCppAPI.h>
#include <WebCore/WebGPUPresentationContextDescriptor.h>
#include <wtf/Borrow.h>
#include <wtf/Scope.h>
#include <wtf/threads/BinarySemaphore.h>

#if HAVE(WEBGPU_IMPLEMENTATION)
#include <WebCore/ProcessIdentity.h>
#include <WebCore/WebGPUCreateImpl.h>
#endif

#if ENABLE(GPU_PROCESS_MODEL)
#include "ModelTypes.h"
#include "WebKitMesh.h"
#endif

#define MESSAGE_CHECK(assertion) MESSAGE_CHECK_BASE(assertion, m_streamConnection)

namespace WebKit {

WTF_MAKE_TZONE_ALLOCATED_IMPL(RemoteGPU);

RemoteGPU::RemoteGPU(RemoteGPUIdentifier identifier, GPUConnectionToWebProcess& gpuConnectionToWebProcess, RemoteRenderingBackend& renderingBackend, Ref<IPC::StreamServerConnection>&& streamConnection)
    : m_gpuConnectionToWebProcess(gpuConnectionToWebProcess)
    , m_sharedPreferencesForWebProcess(gpuConnectionToWebProcess.sharedPreferencesForWebProcessValue())
    , m_workQueue(IPC::StreamConnectionWorkQueue::create("WebGPU work queue"_s))
    , m_streamConnection(WTF::move(streamConnection))
    , m_objectHeap(WebGPU::ObjectHeap::create())
    , m_modelObjectHeap(ModelObjectHeap::create())
    , m_identifier(identifier)
    , m_renderingBackend(renderingBackend)
{
    weakPtrFactory().prepareForUseOnlyOnNonMainThread();
}

RemoteGPU::~RemoteGPU() = default;

void RemoteGPU::initialize()
{
    assertIsMainRunLoop();
    m_workQueue->dispatch([protectedThis = protect(*this)]() mutable {
        protectedThis->workQueueInitialize();
    });
}

void RemoteGPU::stopListeningForIPC()
{
    assertIsMainRunLoop();
    m_workQueue->dispatch([protectedThis = protect(*this)]() {
        protectedThis->workQueueUninitialize();
    });
    m_workQueue->stopAndWaitForCompletion([this] {
        assertIsCurrent(workQueue());
        // The work that ran while the work queue was stopping can create objects, such as asynchronously created pipelines.
        clearObjectHeaps();
    });
}

void RemoteGPU::clearObjectHeaps()
{
    assertIsCurrent(workQueue());
    m_objectHeap->clear();
    m_modelObjectHeap->clear();
}

void RemoteGPU::workQueueInitialize()
{
    assertIsCurrent(workQueue());
    Ref workQueue = m_workQueue;
    RefPtr streamConnection = m_streamConnection;
    streamConnection->open(*this, workQueue);
    streamConnection->startReceivingMessages(*this, Messages::RemoteGPU::messageReceiverName(), m_identifier.toUInt64());

#if ENABLE(WEBGPU_SWIFT)
    if (m_sharedPreferencesForWebProcess.webGPUSwiftEnabled) {
        m_swiftDispatcher = RemoteWebGPUSwiftDispatcher::create(*this, streamConnection.releaseNonNull());
        send(Messages::RemoteGPUProxy::WasCreated(true));
        return;
    }
#endif

#if HAVE(WEBGPU_IMPLEMENTATION)
    // BEWARE: This is a retain cycle.
    // this owns m_backing, but m_backing contains a callback which has a stong reference to this.
    // The retain cycle is required because callbacks need to execute even if this is disowned
    // (because the callbacks handle resource cleanup, etc.).
    // The retain cycle is broken in workQueueUninitialize().
    auto gpuProcessConnection = m_gpuConnectionToWebProcess.get();
    std::optional<bool> useSwift;
#if ENABLE(WEBGPU_SWIFT)
    useSwift = false;
#endif
    auto backing = WebCore::createWebGPUIntegration([protectedThis = protect(*this)](Function<void()>&& workItem) {
        protectedThis->m_workQueue->dispatch(WTF::move(workItem));
    }, gpuProcessConnection ? &gpuProcessConnection->webProcessIdentity() : nullptr, useSwift);
#else
    RefPtr<WebCore::WebGPUIntegration> backing;
#endif
    if (backing) {
        m_backing = backing.releaseNonNull();
        send(Messages::RemoteGPUProxy::WasCreated(true));
    } else
        send(Messages::RemoteGPUProxy::WasCreated(false));
}

void RemoteGPU::workQueueUninitialize()
{
    assertIsCurrent(workQueue());
    RefPtr streamConnection = m_streamConnection;
    streamConnection->stopReceivingMessages(Messages::RemoteGPU::messageReceiverName(), m_identifier.toUInt64());
#if ENABLE(WEBGPU_SWIFT)
    if (RefPtr swiftDispatcher = std::exchange(m_swiftDispatcher, nullptr))
        swiftDispatcher->uninitialize();
#endif
    streamConnection->invalidate();
    m_streamConnection = nullptr;
    // Once the instance is released, the devices' queues drop the work that would call their pending
    // callbacks, so destroying the devices calls them now.
    for (Ref device : m_objectHeap->devices())
        device->destroy();
    clearObjectHeaps();
    // Destroying the instance waits for the compiles and the command buffers in flight, so that the
    // instance and the objects it keeps alive are released here, on the work queue.
    if (RefPtr backing = std::exchange(m_backing, nullptr))
        backing->destroy();
}

void RemoteGPU::didReceiveInvalidMessage(IPC::StreamServerConnection&, IPC::MessageName messageName, const Vector<uint32_t>&)
{
    RefPtr gpuConnectionToWebProcess = m_gpuConnectionToWebProcess.get();
    uint64_t webProcessID = gpuConnectionToWebProcess ? gpuConnectionToWebProcess->webProcessIdentifier().toUInt64() : 0;
    UNUSED_VARIABLE(webProcessID);
    RELEASE_LOG_FAULT_WITH_PAYLOAD(IPC, "Received an invalid message %s from WebContent process %" PRIu64 ", requesting for it to be terminated.", description(messageName), webProcessID);
    callOnMainRunLoop([weakGPUConnectionToWebProcess = m_gpuConnectionToWebProcess, messageName] {
        if (RefPtr gpuConnectionToWebProcess = weakGPUConnectionToWebProcess.get())
            gpuConnectionToWebProcess->terminateWebProcess(messageName);
    });
}


void RemoteGPU::requestAdapter(const WebGPU::RequestAdapterOptions& options, WebGPUAdapterIdentifier identifier, CompletionHandler<void(std::optional<RemoteGPURequestAdapterResponse>&&)>&& callback)
{
    assertIsCurrent(workQueue());
#if ENABLE(WEBGPU_SWIFT)
    if (RefPtr swiftDispatcher = m_swiftDispatcher) {
        swiftDispatcher->requestAdapter(options, identifier, WTF::move(callback));
        return;
    }
#endif
    RefPtr backing = m_backing;
    ASSERT(backing);

    Ref objectHeap = m_objectHeap;
    backing->requestAdapter(options, [callback = WTF::move(callback), objectHeap, streamConnection = protect(*m_streamConnection), identifier, gpuConnectionToWebProcess = m_gpuConnectionToWebProcess.get(), gpu = protect(*this)](RefPtr<::WebGPU::Adapter>&& adapterMoveIn) mutable {
        const RefPtr adapter = WTF::move(adapterMoveIn);
        if (!adapter) {
            callback(std::nullopt);
            return;
        }

        auto remoteAdapter = RemoteAdapter::create(*gpuConnectionToWebProcess, gpu, *adapter, objectHeap, WTF::move(streamConnection), identifier);
        objectHeap->addObject(identifier, remoteAdapter);

        auto info = adapter->info();
        callback({ { WTF::move(info.name), adapter->features(), adapter->limits(), info.isFallbackAdapter, info.subgroupMinSize, info.subgroupMaxSize, info.hasUnifiedMemory } });
    });
}

void RemoteGPU::createPresentationContext(const WebGPU::PresentationContextDescriptor& descriptor, WebGPUPresentationContextIdentifier identifier)
{
    assertIsCurrent(workQueue());
#if ENABLE(WEBGPU_SWIFT)
    if (RefPtr swiftDispatcher = m_swiftDispatcher) {
        swiftDispatcher->createPresentationContext(descriptor, identifier);
        return;
    }
#endif
    RefPtr backing = m_backing;
    ASSERT(backing);

    Ref objectHeap = m_objectHeap;
    auto convertedDescriptor = deserialize(objectHeap, descriptor);
    MESSAGE_CHECK(convertedDescriptor);

    auto presentationContext = backing->createPresentationContext(*convertedDescriptor);
    MESSAGE_CHECK(presentationContext);
    auto remotePresentationContext = RemotePresentationContext::create(*m_gpuConnectionToWebProcess.get(), *this, *presentationContext, objectHeap, *m_streamConnection, identifier);
    objectHeap->addObject(identifier, remotePresentationContext);
}

RefPtr<GPUConnectionToWebProcess> RemoteGPU::gpuConnectionToWebProcess() const
{
    return m_gpuConnectionToWebProcess.get();
}

void RemoteGPU::createCompositorIntegration(WebGPUCompositorIntegrationIdentifier identifier)
{
    assertIsCurrent(workQueue());
#if ENABLE(WEBGPU_SWIFT)
    if (RefPtr swiftDispatcher = m_swiftDispatcher) {
        swiftDispatcher->createCompositorIntegration(identifier);
        return;
    }
#endif
    RefPtr backing = m_backing;
    ASSERT(backing);

    auto compositorIntegration = backing->createCompositorIntegration();
    MESSAGE_CHECK(compositorIntegration);

    Ref objectHeap = m_objectHeap;
    auto remoteCompositorIntegration = RemoteCompositorIntegration::create(*compositorIntegration, objectHeap, *m_streamConnection, *this, identifier);
    objectHeap->addObject(identifier, remoteCompositorIntegration);
}

Ref<RemoteSharedResourceCache> RemoteGPU::sharedResourceCache()
{
    return m_renderingBackend->sharedResourceCache();
}

RefPtr<WebCore::WebGPUIntegration> RemoteGPU::backing()
{
    assertIsCurrent(workQueue());
    return m_backing;
}

RefPtr<WebCore::ImageBuffer> RemoteGPU::imageBuffer(WebCore::RenderingResourceIdentifier imageBufferIdentifier)
{
    assertIsCurrent(workQueue());
    BinarySemaphore semaphore;

    RefPtr<WebCore::ImageBuffer> result;
    Ref renderingBackend = m_renderingBackend;
    renderingBackend->dispatch([&]() mutable {
        if (RefPtr imageBuffer = renderingBackend->imageBuffer(imageBufferIdentifier)) {
            imageBuffer->flushDrawingContext();
            result = WTF::move(imageBuffer);
        }
        semaphore.signal();
    });
    semaphore.wait();

    return result;
}

#if ENABLE(GPU_PROCESS_MODEL) && ENABLE(SPATIAL_PORTAL) && HAVE(IOSURFACE)
Vector<RemoteImageBufferSet::ExternalReadResult> RemoteGPU::fetchPortalContentSurfaces(const Vector<PortalContentRequest>& requests)
{
    assertIsCurrent(workQueue());
    BinarySemaphore semaphore;

    Vector<RemoteImageBufferSet::ExternalReadResult> surfaces;
    Ref renderingBackend = m_renderingBackend;
    renderingBackend->dispatch([&, signalOnExit = makeScopeExit([&] { semaphore.signal(); })] mutable {
        surfaces = requests.map([&](auto& request) -> RemoteImageBufferSet::ExternalReadResult {
            RefPtr bufferSet = renderingBackend->imageBufferSet(request.bufferSet);
            if (!bufferSet)
                return { };

            return bufferSet->frontBufferSurfaceForExternalRead(request.mappedBuffers);
        });
        signalOnExit.release();
        semaphore.signal();
    });
    semaphore.wait();

    return surfaces;
}
#endif

#if ENABLE(GPU_PROCESS_MODEL)
Vector<UniqueRef<WebCore::IOSurface>> RemoteGPU::createRenderBuffers(unsigned width, unsigned height, const WebCore::ProcessIdentity& processIdentity, bool standardDynamicRange)
{
#if ENABLE(PIXEL_FORMAT_RGBA16F)
    const auto colorFormat = WebKit::Mesh::renderBuffersHaveFloatComponents(standardDynamicRange) ? WebCore::IOSurface::Format::RGBA16F : WebCore::IOSurface::Format::BGRA;
#else
    const auto colorFormat = WebCore::IOSurface::Format::BGRA;
#endif
    const auto& colorSpace = WebKit::Mesh::renderBufferColorSpace(standardDynamicRange);

    Vector<UniqueRef<WebCore::IOSurface>> ioSurfaces;

    constexpr auto surfaceCount = 3;
    for (auto i = 0; i < surfaceCount; ++i) {
        if (auto buffer = WebCore::IOSurface::create(nullptr, WebCore::IntSize(width, height), colorSpace, WebCore::IOSurface::Name::WebGPU, colorFormat)) {
            buffer->setOwnershipIdentity(processIdentity);
            ioSurfaces.append(makeUniqueRefFromNonNullUniquePtr(WTF::move(buffer)));
        }
    }

    return ioSurfaces;
}
#endif

#if ENABLE(GPU_PROCESS_MODEL)
static RefPtr<WebKit::Mesh> createModelBackingInternal(unsigned width, unsigned height, WebModel::ImageAsset&& diffuseTexture, WebModel::ImageAsset&& specularTexture, const WebCore::ProcessIdentity& processIdentity, bool standardDynamicRange, CompletionHandler<void(Vector<MachSendRight>&&)>&& callback)
{
    auto ioSurfaceVector = RemoteGPU::createRenderBuffers(width, height, processIdentity, standardDynamicRange);
    Vector<RetainPtr<IOSurfaceRef>> ioSurfaces;
    for (auto& ioSurface : borrow(ioSurfaceVector))
        ioSurfaces.append(ioSurface->surface());

    WebModelCreateMeshDescriptor backingDescriptor {
        .width = width,
        .height = height,
        .ioSurfaces = WTF::move(ioSurfaces),
        .diffuseTexture = WTF::move(diffuseTexture),
        .specularTexture = WTF::move(specularTexture),
        .processIdentity = &processIdentity,
        .standardDynamicRange = standardDynamicRange
    };

    auto mesh = WebKit::MeshImpl::create(WebMesh::create(backingDescriptor), WTF::move(ioSurfaceVector), WebCore::IntSize(static_cast<int>(width), static_cast<int>(height)), standardDynamicRange);
    callback(mesh->ioSurfaceHandles());
    return mesh;
}
#endif

void RemoteGPU::createModelBacking(unsigned width, unsigned height, WebModel::ImageAsset&& diffuseTexture, WebModel::ImageAsset&& specularTexture, WebModelIdentifier identifier, bool standardDynamicRange, CompletionHandler<void(Vector<MachSendRight>&&)>&& callback)
{
#if ENABLE(GPU_PROCESS_MODEL)
    assertIsCurrent(workQueue());

    MESSAGE_CHECK(width <= WKBridgeMaximumTextureDimension && height <= WKBridgeMaximumTextureDimension);
    auto& inputSpecularTexture = specularTexture;
    auto& inputDiffuseTexture = diffuseTexture;
    {
#define loadData(...) std::nullopt
        WEBMODEL_WEB_MODEL_PLAYER_DECLARE_DIFFUSE_AND_SPECULAR_TEXTURES
#undef loadData
#define equalIgnoringDataContents(a, b, dataSize) \
            (a.dataHandle ? a.dataHandle->size() : 0) == dataSize && \
            a.width == b.width && \
            a.height == b.height && \
            a.depth == b.depth && \
            a.textureType == b.textureType && \
            a.pixelFormat == b.pixelFormat && \
            a.mipmapLevelCount == b.mipmapLevelCount && \
            a.arrayLength == b.arrayLength && \
            a.textureUsage == b.textureUsage

        MESSAGE_CHECK(equalIgnoringDataContents(inputDiffuseTexture, diffuseTexture, 49152));
        MESSAGE_CHECK(equalIgnoringDataContents(inputSpecularTexture, specularTexture, 1048572));
#undef equalIgnoringDataContents
    }
    Ref objectHeap = m_modelObjectHeap.get();

    auto gpuProcessConnection = m_gpuConnectionToWebProcess.get();
    MESSAGE_CHECK(gpuProcessConnection);

    standardDynamicRange = !WebKit::Mesh::renderBuffersHaveFloatComponents(standardDynamicRange);
    auto mesh = createModelBackingInternal(width, height, WTF::move(diffuseTexture), WTF::move(specularTexture), gpuProcessConnection->webProcessIdentity(), standardDynamicRange, WTF::move(callback));
    auto remoteMesh = RemoteMesh::create(*m_gpuConnectionToWebProcess.get(), *this, *mesh, objectHeap, protect(*m_streamConnection), identifier, standardDynamicRange);
    objectHeap->addObject(identifier, remoteMesh);
#else
    UNUSED_PARAM(width);
    UNUSED_PARAM(height);
    UNUSED_PARAM(diffuseTexture);
    UNUSED_PARAM(specularTexture);
    UNUSED_PARAM(identifier);
    UNUSED_PARAM(standardDynamicRange);
    UNUSED_PARAM(callback);
#endif
}

void RemoteGPU::isValid(WebGPUIdentifier identifier, CompletionHandler<void(bool, bool)>&& completionHandler)
{
    // FIXME: should not be used. Figure out if still needed.
    assertIsCurrent(workQueue());
#if ENABLE(WEBGPU_SWIFT)
    if (RefPtr swiftDispatcher = m_swiftDispatcher) {
        swiftDispatcher->isValid(identifier, WTF::move(completionHandler));
        return;
    }
#endif
    if (!m_backing) {
        completionHandler(false, false);
        return;
    }

    auto result = m_objectHeap->objectExistsAndValid(identifier);
    completionHandler(result.valid, result.exists);
}

} // namespace WebKit

#undef MESSAGE_CHECK

#endif // ENABLE(GPU_PROCESS) && ENABLE(WEBGPU)
