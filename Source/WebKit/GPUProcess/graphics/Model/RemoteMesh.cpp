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

#include "config.h"
#include "RemoteMesh.h"

#if ENABLE(GPU_PROCESS_MODEL)

#include "GPUConnectionToWebProcess.h"
#include "Logging.h"
#include "MeshImpl.h"
#include "ModelObjectHeap.h"
#include "ModelTypes.h"
#include "RemoteMeshMessages.h"
#include "RemoteSharedResourceCache.h"
#include "StreamServerConnection.h"
#if HAVE(IOSURFACE)
#include <WebCore/IOSurface.h>
#endif
#include <WebCore/NativeImage.h>
#if ENABLE(SPATIAL_PORTAL) && ENABLE(VIDEO) && PLATFORM(COCOA)
#include "RemoteMediaPlayerManagerProxy.h"
#include <IOSurface/IOSurfaceRef.h>
#include <WebCore/MediaPlayer.h>
#include <WebCore/PixelBufferConverterCV.h>
#include <WebCore/VideoFrame.h>
#include <pal/spi/cf/CoreVideoSPI.h>
#include <wtf/RunLoop.h>
#include <wtf/spi/cocoa/IOSurfaceSPI.h>
#endif
#include <limits>
#include <tuple>
#include <wtf/Borrow.h>
#include <wtf/CheckedArithmetic.h>
#include <wtf/TZoneMallocInlines.h>
#include <wtf/ZippedRange.h>

#define MESSAGE_CHECK(assertion) MESSAGE_CHECK_BASE(assertion, m_streamConnection)

namespace WebKit {

WTF_MAKE_TZONE_ALLOCATED_IMPL(RemoteMesh);

static bool isValidRenderBufferSize(unsigned width, unsigned height)
{
    if (!width || !height)
        return false;
#if HAVE(IOSURFACE)
    auto maximumSize = WebCore::IOSurface::maximumSize();
    return !maximumSize.isEmpty() && width <= static_cast<unsigned>(maximumSize.width()) && height <= static_cast<unsigned>(maximumSize.height());
#else
    return true;
#endif
}

RemoteMesh::RemoteMesh(GPUConnectionToWebProcess& gpuConnectionToWebProcess, RemoteGPU& gpu, WebKit::Mesh& mesh, ModelObjectHeap& objectHeap, Ref<IPC::StreamServerConnection>&& streamConnection, WebModelIdentifier identifier, bool standardDynamicRange)
    : m_backing(mesh)
    , m_objectHeap(objectHeap)
    , m_streamConnection(WTF::move(streamConnection))
    , m_identifier(identifier)
    , m_gpuConnectionToWebProcess(gpuConnectionToWebProcess)
    , m_gpu(gpu)
    , m_standardDynamicRange(standardDynamicRange)
{
    protect(m_streamConnection)->startReceivingMessages(*this, Messages::RemoteMesh::messageReceiverName(), m_identifier.toUInt64());
}

RemoteMesh::~RemoteMesh() = default;

RefPtr<IPC::Connection> RemoteMesh::connection() const
{
    RefPtr connection = m_gpuConnectionToWebProcess.get();
    if (!connection)
        return nullptr;
    return &connection->connection();
}

void RemoteMesh::stopListeningForIPC()
{
    m_isStopped = true;
#if ENABLE(SPATIAL_PORTAL) && ENABLE(VIDEO) && PLATFORM(COCOA)
    auto pendingCompletions = std::exchange(m_pendingRenderCompletions, { });
    for (auto& completionHandler : pendingCompletions.values())
        completionHandler(false);
#endif
    protect(m_streamConnection)->stopReceivingMessages(Messages::RemoteMesh::messageReceiverName(), m_identifier.toUInt64());
}

void RemoteMesh::destruct()
{
    protect(m_objectHeap)->removeObject(m_identifier);
}

void RemoteMesh::setLabel(String&& label)
{
    m_backing->setLabel(WTF::move(label));
}

static int64_t vertexFormatByteSize(::WebGPU::VertexFormat format)
{
    switch (format) {
    case ::WebGPU::VertexFormat::Uint8:
    case ::WebGPU::VertexFormat::Sint8:
    case ::WebGPU::VertexFormat::Unorm8:
    case ::WebGPU::VertexFormat::Snorm8:
        return 1;
    case ::WebGPU::VertexFormat::Uint8x2:
    case ::WebGPU::VertexFormat::Sint8x2:
    case ::WebGPU::VertexFormat::Unorm8x2:
    case ::WebGPU::VertexFormat::Snorm8x2:
    case ::WebGPU::VertexFormat::Uint16:
    case ::WebGPU::VertexFormat::Sint16:
    case ::WebGPU::VertexFormat::Unorm16:
    case ::WebGPU::VertexFormat::Snorm16:
    case ::WebGPU::VertexFormat::Float16:
        return 2;
    case ::WebGPU::VertexFormat::Uint8x4:
    case ::WebGPU::VertexFormat::Sint8x4:
    case ::WebGPU::VertexFormat::Unorm8x4:
    case ::WebGPU::VertexFormat::Snorm8x4:
    case ::WebGPU::VertexFormat::Uint16x2:
    case ::WebGPU::VertexFormat::Sint16x2:
    case ::WebGPU::VertexFormat::Unorm16x2:
    case ::WebGPU::VertexFormat::Snorm16x2:
    case ::WebGPU::VertexFormat::Float16x2:
    case ::WebGPU::VertexFormat::Float32:
    case ::WebGPU::VertexFormat::Uint32:
    case ::WebGPU::VertexFormat::Sint32:
    case ::WebGPU::VertexFormat::Snorm1010102:
    case ::WebGPU::VertexFormat::Unorm1010102:
    case ::WebGPU::VertexFormat::Unorm8x4Bgra:
        return 4;
    case ::WebGPU::VertexFormat::Uint16x4:
    case ::WebGPU::VertexFormat::Sint16x4:
    case ::WebGPU::VertexFormat::Unorm16x4:
    case ::WebGPU::VertexFormat::Snorm16x4:
    case ::WebGPU::VertexFormat::Float16x4:
    case ::WebGPU::VertexFormat::Float32x2:
    case ::WebGPU::VertexFormat::Uint32x2:
    case ::WebGPU::VertexFormat::Sint32x2:
        return 8;
    case ::WebGPU::VertexFormat::Float32x3:
    case ::WebGPU::VertexFormat::Uint32x3:
    case ::WebGPU::VertexFormat::Sint32x3:
        return 12;
    case ::WebGPU::VertexFormat::Float32x4:
    case ::WebGPU::VertexFormat::Uint32x4:
    case ::WebGPU::VertexFormat::Sint32x4:
        return 16;
    }
}

static int64_t deformedAttributeByteSize(WebModel::VertexSemantic semantic)
{
    switch (semantic) {
    case WebModel::VertexSemantic::Position:
    case WebModel::VertexSemantic::Normal:
    case WebModel::VertexSemantic::Tangent:
    case WebModel::VertexSemantic::Bitangent:
        return 12;
    case WebModel::VertexSemantic::UV0:
    case WebModel::VertexSemantic::UV1:
    case WebModel::VertexSemantic::UV2:
    case WebModel::VertexSemantic::UV3:
    case WebModel::VertexSemantic::UV4:
    case WebModel::VertexSemantic::UV5:
    case WebModel::VertexSemantic::UV6:
    case WebModel::VertexSemantic::UV7:
        return 8;
    case WebModel::VertexSemantic::Color:
    case WebModel::VertexSemantic::Unspecified:
        return 0;
    }
}

static int64_t indexByteSize(WebModel::IndexType indexType)
{
    switch (indexType) {
    case WebModel::IndexType::UInt16:
        return 2;
    case WebModel::IndexType::UInt32:
        return 4;
    }
}

static bool isSameDescriptor(const WebModel::MeshDescriptor& a, const WebModel::MeshDescriptor& b)
{
    if (std::tie(a.vertexBufferCount, a.vertexCapacity, a.indexCapacity, a.indexType) != std::tie(b.vertexBufferCount, b.vertexCapacity, b.indexCapacity, b.indexType))
        return false;

    if (a.vertexLayouts.size() != b.vertexLayouts.size() || a.vertexAttributes.size() != b.vertexAttributes.size())
        return false;

    for (size_t i = 0; i < a.vertexLayouts.size(); ++i) {
        auto& x = a.vertexLayouts[i];
        auto& y = b.vertexLayouts[i];
        if (std::tie(x.bufferIndex, x.bufferOffset, x.bufferStride, x.stepFunction, x.stepRate) != std::tie(y.bufferIndex, y.bufferOffset, y.bufferStride, y.stepFunction, y.stepRate))
            return false;
    }

    for (size_t i = 0; i < a.vertexAttributes.size(); ++i) {
        auto& x = a.vertexAttributes[i];
        auto& y = b.vertexAttributes[i];
        if (std::tie(x.semantic, x.format, x.layoutIndex, x.offset) != std::tie(y.semantic, y.format, y.layoutIndex, y.offset))
            return false;
    }

    return true;
}

static long declaredBufferCount(const WebModel::MeshDescriptor& descriptor)
{
    long count = 0;
    for (auto& layout : descriptor.vertexLayouts)
        count = std::max(count, layout.bufferIndex + 1);
    return count;
}

static bool isValidDescriptor(const WebModel::MeshDescriptor& descriptor, bool deformed)
{
    if (descriptor.vertexBufferCount <= 0 || descriptor.vertexCapacity < 0 || descriptor.indexCapacity < 0)
        return false;

    for (auto& layout : descriptor.vertexLayouts) {
        if (layout.bufferIndex < 0 || layout.bufferIndex >= descriptor.vertexBufferCount)
            return false;
        if (layout.bufferOffset < 0 || layout.bufferStride < 0 || layout.stepRate < 0)
            return false;
    }

    for (auto& attribute : descriptor.vertexAttributes) {
        if (attribute.layoutIndex < 0 || static_cast<uint64_t>(attribute.layoutIndex) >= descriptor.vertexLayouts.size())
            return false;
        if (attribute.offset < 0)
            return false;

        auto& layout = descriptor.vertexLayouts[attribute.layoutIndex];

        auto attributeByteSize = vertexFormatByteSize(attribute.format);
        if (deformed)
            attributeByteSize = std::max(attributeByteSize, deformedAttributeByteSize(attribute.semantic));

        if (descriptor.vertexCapacity && attributeByteSize > layout.bufferStride)
            return false;

        CheckedInt64 vertexBufferByteCount = CheckedInt64(layout.bufferOffset) + attribute.offset + CheckedInt64(descriptor.vertexCapacity) * layout.bufferStride;
        if (vertexBufferByteCount.hasOverflowed())
            return false;
    }

    return true;
}

static bool isValidGeometry(const WebModel::MeshDescriptor& descriptor, const WebModel::UpdateMeshDescriptor& update)
{
    if (!isValidDescriptor(descriptor, !!update.deformationData))
        return false;

    // One vertex buffer is created per declared buffer; data for a buffer that was never declared
    // has nowhere to go.
    if (update.vertexData.size() > static_cast<uint64_t>(declaredBufferCount(descriptor)))
        return false;

    if (!descriptor.vertexCapacity) {
        for (auto& part : update.parts) {
            if (part.indexCount)
                return false;
        }
    }

    CheckedInt64 indexBufferByteCount = CheckedInt64(descriptor.indexCapacity) * indexByteSize(descriptor.indexType);
    if (indexBufferByteCount.hasOverflowed())
        return false;

    for (auto& part : update.parts) {
        CheckedInt64 partByteCount = CheckedInt64(part.indexOffset) + CheckedInt64(part.indexCount) * indexByteSize(descriptor.indexType);
        if (partByteCount.hasOverflowed() || partByteCount.value() > indexBufferByteCount.value())
            return false;
    }

    return true;
}

void RemoteMesh::updateModel(WebCore::NodeIdentifier nodeIdentifier, Vector<WebModel::UpdateMeshDescriptor>&& descriptor)
{
    // WKBridgeDataUpdateTypeInitial, the enum is Objective-C only, see ModelTypes.h.
    constexpr uint8_t initialUpdateType = 0;

    HashMap<int64_t, const WebModel::MeshDescriptor*> newDescriptors;
    for (auto& update : borrow(descriptor)) {
        auto identifier = update.identifier.hashValue;
        MESSAGE_CHECK(identifier != std::numeric_limits<int64_t>::min() && identifier != std::numeric_limits<int64_t>::max());

        const WebModel::MeshDescriptor* resourceDescriptor = newDescriptors.get(identifier);
        if (!resourceDescriptor) {
            auto existing = m_meshDescriptors.find(identifier);
            if (existing != m_meshDescriptors.end())
                resourceDescriptor = &existing->value;
        }

        bool declaresDescriptor = !!update.descriptor.vertexBufferCount;
        if (!resourceDescriptor) {
            MESSAGE_CHECK(declaresDescriptor);
            MESSAGE_CHECK(isValidGeometry(update.descriptor, update));
            newDescriptors.set(identifier, &update.descriptor);
            continue;
        }

        MESSAGE_CHECK(update.updateType != initialUpdateType || (declaresDescriptor && isSameDescriptor(*resourceDescriptor, update.descriptor)));
        MESSAGE_CHECK(!declaresDescriptor || isValidDescriptor(update.descriptor, !!update.deformationData));
        MESSAGE_CHECK(isValidGeometry(*resourceDescriptor, update));
    }

    for (auto& newDescriptor : newDescriptors)
        m_meshDescriptors.add(newDescriptor.key, *newDescriptor.value);

    m_backing->updateModel(nodeIdentifier, WTF::move(descriptor));
}

void RemoteMesh::removeModel(WebCore::NodeIdentifier nodeIdentifier)
{
    m_backing->removeModel(nodeIdentifier);
}

void RemoteMesh::render(uint32_t textureIndex, CompletionHandler<void(bool)>&& completionHandler)
{
    if (m_isStopped) {
        completionHandler(false);
        return;
    }

#if ENABLE(SPATIAL_PORTAL) && HAVE(IOSURFACE) && ENABLE(VIDEO) && PLATFORM(COCOA)
    Vector<WebCore::MediaPlayerIdentifier> videoPlayerIdentifiers;
    for (auto& source : borrow(m_portalContentSources)) {
        if (source.mediaPlayerIdentifier && !videoPlayerIdentifiers.contains(*source.mediaPlayerIdentifier))
            videoPlayerIdentifiers.append(*source.mediaPlayerIdentifier);
    }

    if (!videoPlayerIdentifiers.isEmpty()) {
        RefPtr gpuConnection = m_gpuConnectionToWebProcess;
        if (gpuConnection) {
            auto renderID = PendingRenderIdentifier::generate();
            m_pendingRenderCompletions.add(renderID, WTF::move(completionHandler));
            Ref workQueue = m_gpu->workQueue();
            callOnMainRunLoop([protectedThis = Ref { *this }, workQueue = WTF::move(workQueue), gpuConnection = gpuConnection.releaseNonNull(), videoPlayerIdentifiers = WTF::move(videoPlayerIdentifiers), textureIndex, renderID] mutable {
                Vector<FetchedVideoFrame> fetchedFrames;
                fetchedFrames.reserveInitialCapacity(videoPlayerIdentifiers.size());
                Ref mediaPlayerManager = gpuConnection->remoteMediaPlayerManagerProxy();
                for (auto identifier : videoPlayerIdentifiers) {
                    RetainPtr<CVPixelBufferRef> pixelBuffer;
                    MediaTime presentationTime = MediaTime::invalidTime();
                    if (auto player = mediaPlayerManager->mediaPlayer(identifier)) {
                        if (RefPtr videoFrame = player->videoFrameForCurrentTime()) {
                            pixelBuffer = videoFrame->pixelBuffer();
                            presentationTime = videoFrame->presentationTime();
                        }
                    }
                    fetchedFrames.append({ identifier, WTF::move(pixelBuffer), presentationTime });
                }
                workQueue->dispatch([protectedThis = WTF::move(protectedThis), fetchedFrames = WTF::move(fetchedFrames), textureIndex, renderID] mutable {
                    auto completionHandler = protectedThis->m_pendingRenderCompletions.take(renderID);
                    if (!completionHandler)
                        return;
                    if (protectedThis->m_isStopped) {
                        completionHandler(false);
                        return;
                    }
                    protectedThis->finishRender(textureIndex, WTF::move(completionHandler), WTF::move(fetchedFrames));
                });
            });
            return;
        }
    }

    finishRender(textureIndex, WTF::move(completionHandler));
#else
#if ENABLE(SPATIAL_PORTAL) && HAVE(IOSURFACE)
    if (!updatePortalContentTextures()) {
        completionHandler(false);
        return;
    }
#endif

    Ref workQueue = m_gpu->workQueue();
    m_backing->render(textureIndex, [workQueue = WTF::move(workQueue), completionHandler = WTF::move(completionHandler)](bool result) mutable {
        protect(workQueue)->dispatch([result, completionHandler = WTF::move(completionHandler)] mutable {
            completionHandler(result);
        });
    });
#endif
}

#if ENABLE(SPATIAL_PORTAL) && HAVE(IOSURFACE) && ENABLE(VIDEO) && PLATFORM(COCOA)
void RemoteMesh::finishRender(uint32_t textureIndex, CompletionHandler<void(bool)>&& completionHandler, Vector<FetchedVideoFrame>&& fetchedVideoFrames)
{
    if (!updatePortalContentTextures(fetchedVideoFrames)) {
        completionHandler(false);
        return;
    }

    Ref workQueue = m_gpu->workQueue();
    m_backing->render(textureIndex, [workQueue = WTF::move(workQueue), completionHandler = WTF::move(completionHandler)](bool result) mutable {
        protect(workQueue)->dispatch([result, completionHandler = WTF::move(completionHandler)] mutable {
            completionHandler(result);
        });
    });
}
#endif

void RemoteMesh::updateTexture(Vector<WebModel::UpdateTextureDescriptor>&& descriptor, CompletionHandler<void(bool)>&& completionHandler)
{
    m_backing->updateTexture(WTF::move(descriptor));
    completionHandler(true);
}

void RemoteMesh::updateMaterial(Vector<WebModel::UpdateMaterialDescriptor>&& descriptor, CompletionHandler<void(bool)>&& completionHandler)
{
    m_backing->updateMaterial(WTF::move(descriptor));
    completionHandler(true);
}

void RemoteMesh::updateTransform(const WebModel::Float4x4& transform)
{
    m_backing->setEntityTransform(transform);
}

#if ENABLE(SPATIAL_PORTAL)
void RemoteMesh::updatePortalChildTransform(WebCore::NodeIdentifier nodeIdentifier, const WebModel::Float4x4& transform)
{
    m_backing->setPortalChildTransform(nodeIdentifier, transform);
}

void RemoteMesh::setModelHidden(WebCore::NodeIdentifier nodeIdentifier, bool hidden)
{
    m_backing->setModelHidden(nodeIdentifier, hidden);
}

void RemoteMesh::setPortalContentSources(Vector<WebModel::PortalContentSource>&& sources, CompletionHandler<void(bool)>&& completionHandler)
{
    MESSAGE_CHECK_COMPLETION_BASE(sources.size() <= WebModel::maximumPortalContentSources, m_streamConnection, completionHandler(false));

    for (auto& source : borrow(sources)) {
#if ENABLE(VIDEO) && PLATFORM(COCOA)
        MESSAGE_CHECK_COMPLETION_BASE(static_cast<bool>(source.bufferSet) != static_cast<bool>(source.mediaPlayerIdentifier), m_streamConnection, completionHandler(false));
#else
        MESSAGE_CHECK_COMPLETION_BASE(static_cast<bool>(source.bufferSet), m_streamConnection, completionHandler(false));
#endif
    }

    if (sources == m_portalContentSources) {
        completionHandler(true);
        return;
    }

    auto previousSources = std::exchange(m_portalContentSources, WTF::move(sources));
    auto previousStates = std::exchange(m_portalContentTextureStates, Vector<PortalContentTextureState>(m_portalContentSources.size()));

    Vector<bool> reusedPreviousState(previousStates.size());
    for (size_t i = 0; i < m_portalContentSources.size(); ++i) {
        for (size_t prevIndex = 0; prevIndex < previousSources.size(); ++prevIndex) {
            if (!reusedPreviousState[prevIndex] && previousSources[prevIndex] == m_portalContentSources[i]) {
                borrow(m_portalContentTextureStates)[i] = WTF::move(borrow(previousStates)[prevIndex]);
                reusedPreviousState[prevIndex] = true;
                break;
            }
        }
    }

    if (m_portalContentSources.isEmpty())
        m_backing->clearPortalContentTextures();
    else {
        for (size_t prevIndex = 0; prevIndex < previousStates.size(); ++prevIndex) {
            if (reusedPreviousState[prevIndex])
                continue;
            for (auto bufferIdentifier : previousStates[prevIndex].mappedBuffers)
                m_backing->removePortalContentTexture(bufferIdentifier);
        }
    }

    m_backing->setPortalContentOrder(m_portalContentSources.map([](const auto& source) {
        return source.textureIdentifier;
    }));
    completionHandler(true);
}

void RemoteMesh::setSelectedPortalContentTextures(Vector<WebModel::TypedResourceId>&& textureIdentifiers, CompletionHandler<void(bool)>&& completionHandler)
{
    MESSAGE_CHECK_COMPLETION_BASE(textureIdentifiers.size() <= WebModel::maximumPortalContentSources, m_streamConnection, completionHandler(false));
    m_backing->setSelectedPortalContentTextures(WTF::move(textureIdentifiers));
    completionHandler(true);
}

void RemoteMesh::updateSelectionOcclusionMaskBuffers(unsigned width, unsigned height, CompletionHandler<void(Vector<MachSendRight>&&)>&& completionHandler)
{
    MESSAGE_CHECK_COMPLETION_BASE(isValidRenderBufferSize(width, height), m_streamConnection, completionHandler({ }));

    auto gpuProcessConnection = m_gpuConnectionToWebProcess.get();
    if (!gpuProcessConnection) {
        completionHandler({ });
        return;
    }

    auto maskBuffers = RemoteGPU::createRenderBuffers(width, height, gpuProcessConnection->webProcessIdentity(), true);
    WebModel::ResizeMeshDescriptor descriptor { width, height, WTF::move(maskBuffers) };
    completionHandler(m_backing->updateSelectionOcclusionMaskBuffers(WTF::move(descriptor)));
}

#if HAVE(IOSURFACE)
#if ENABLE(VIDEO) && PLATFORM(COCOA)
bool RemoteMesh::updatePortalContentTextures(const Vector<FetchedVideoFrame>& fetchedVideoFrames)
#else
bool RemoteMesh::updatePortalContentTextures()
#endif
{
    if (m_portalContentSources.isEmpty())
        return true;

    constexpr size_t maximumMappedBuffersPerSource = 3;

    Vector<RemoteGPU::PortalContentRequest> requests;
    Vector<size_t> bufferSetSourceIndices;
    requests.reserveInitialCapacity(m_portalContentSources.size());
    bufferSetSourceIndices.reserveInitialCapacity(m_portalContentSources.size());
    for (size_t i = 0; auto [source, state] : WTF::zippedRange(m_portalContentSources, m_portalContentTextureStates)) {
        if (source.bufferSet) {
            requests.append({ *source.bufferSet, state.mappedBuffers });
            bufferSetSourceIndices.append(i);
        }
        ++i;
    }

    Vector<RemoteImageBufferSet::ExternalReadResult> surfaces;
    if (!requests.isEmpty())
        surfaces = protect(m_gpu)->fetchPortalContentSurfaces(requests);

    // Nothing below changes the size of these vectors, only the elements' contents.
    Borrow portalContentSources { m_portalContentSources };
    Borrow portalContentTextureStates { m_portalContentTextureStates };

    bool isReady = true;
    for (auto [sourceIndex, surface] : WTF::zippedRange(bufferSetSourceIndices, surfaces)) {
        auto& source = portalContentSources[sourceIndex];
        auto& state = portalContentTextureStates[sourceIndex];

        if (surface.isBusy) {
            isReady = false;
            continue;
        }

        if (!surface.bufferIdentifier) {
            if (!state.boundBuffer)
                isReady = false;
            continue;
        }

        if (state.boundBuffer == surface.bufferIdentifier)
            continue;

        if (surface.surface && state.mappedBuffers.size() >= maximumMappedBuffersPerSource) {
            m_backing->removePortalContentTexture(state.mappedBuffers.first());
            state.mappedBuffers.removeAt(0);
        }

        bool didUpdateTexture = m_backing->updatePortalContentTexture(source.textureIdentifier, surface.surface.get(), source.isOpaque, surface.bufferIdentifier);
        if (!didUpdateTexture) {
            if (!state.boundBuffer)
                isReady = false;
            continue;
        }

        if (surface.surface)
            state.mappedBuffers.append(surface.bufferIdentifier);
        state.boundBuffer = surface.bufferIdentifier;
    }

#if ENABLE(VIDEO) && PLATFORM(COCOA)
    constexpr uint64_t videoSurfaceBufferIdentifierBit = 1ULL << 63;
    constexpr size_t maximumMappedVideoBuffersPerSource = 4;
    constexpr size_t maximumRetainedVideoPixelBuffers = 3;
    for (auto [source, state] : WTF::zippedRange(m_portalContentSources, m_portalContentTextureStates)) {
        if (!source.mediaPlayerIdentifier)
            continue;

        RetainPtr<CVPixelBufferRef> pixelBuffer;
        MediaTime presentationTime = MediaTime::invalidTime();
        for (auto& fetched : borrow(fetchedVideoFrames)) {
            if (fetched.mediaPlayerIdentifier == *source.mediaPlayerIdentifier) {
                pixelBuffer = fetched.pixelBuffer;
                presentationTime = fetched.presentationTime;
                break;
            }
        }
        if (!pixelBuffer) {
            if (!state.boundBuffer)
                isReady = false;
            continue;
        }

        RetainPtr sourceSurface = CVPixelBufferGetIOSurface(pixelBuffer.get());
        uintptr_t sourceAddress = reinterpret_cast<uintptr_t>(pixelBuffer.get());
        uint32_t sourceSurfaceID = sourceSurface ? IOSurfaceGetID(sourceSurface.get()) : 0;
        uint32_t sourceSeed = sourceSurface ? IOSurfaceGetSeed(sourceSurface.get()) : 0;
        bool hasMatchingPresentationTime = presentationTime.isValid() && state.lastSourceVideoPresentationTime == presentationTime;
        if (state.boundBuffer
            && hasMatchingPresentationTime
            && state.lastSourceVideoPixelBufferAddress == sourceAddress
            && state.lastSourceVideoSurfaceID == sourceSurfaceID
            && state.lastSourceVideoSurfaceSeed == sourceSeed)
            continue;

        RetainPtr<CVPixelBufferRef> bgraPixelBuffer;
        if (CVPixelBufferGetPixelFormatType(pixelBuffer.get()) == kCVPixelFormatType_32BGRA && sourceSurface)
            bgraPixelBuffer = pixelBuffer;
        else {
            if (!m_videoPixelBufferConverter)
                m_videoPixelBufferConverter = makeUnique<WebCore::PixelBufferConverter>(WebCore::PixelBufferConverter::UseIOSurface::Yes, WebCore::PixelBufferConverter::UsePixelBufferPool::Yes);
            static constexpr WebCore::PlatformVideoColorSpace srgbColorSpace {
                WebCore::PlatformVideoColorPrimaries::Bt709,
                WebCore::PlatformVideoTransferCharacteristics::Iec6196621,
                WebCore::PlatformVideoMatrixCoefficients::Rgb,
                true
            };
            bgraPixelBuffer = m_videoPixelBufferConverter->convert(pixelBuffer.get(), kCVPixelFormatType_32BGRA, srgbColorSpace);
        }

        RetainPtr surface = bgraPixelBuffer ? CVPixelBufferGetIOSurface(bgraPixelBuffer.get()) : nullptr;
        if (!surface) {
            if (!state.boundBuffer)
                isReady = false;
            continue;
        }

        uint64_t bufferIdentifier = videoSurfaceBufferIdentifierBit | static_cast<uint64_t>(IOSurfaceGetID(surface.get()));
        auto& mappedBuffers = state.mappedBuffers;
        size_t existingIndex = mappedBuffers.find(bufferIdentifier);
        bool isAlreadyMapped = existingIndex != notFound;
        if (!isAlreadyMapped && mappedBuffers.size() >= maximumMappedVideoBuffersPerSource) {
            size_t evictIndex = mappedBuffers.findIf([&](uint64_t candidate) {
                return candidate != state.boundBuffer;
            });
            if (evictIndex == notFound)
                evictIndex = 0;
            m_backing->removePortalContentTexture(mappedBuffers[evictIndex]);
            mappedBuffers.removeAt(evictIndex);
        }

        bool didUpdateTexture = m_backing->updatePortalContentTexture(source.textureIdentifier, surface.get(), source.isOpaque, bufferIdentifier);
        if (!didUpdateTexture) {
            if (!state.boundBuffer)
                isReady = false;
            continue;
        }

        if (isAlreadyMapped)
            mappedBuffers.removeAt(existingIndex);
        mappedBuffers.append(bufferIdentifier);
        state.boundBuffer = bufferIdentifier;
        auto& retainedBuffers = state.retainedVideoPixelBuffers;
        retainedBuffers.append(WTF::move(bgraPixelBuffer));
        while (retainedBuffers.size() > maximumRetainedVideoPixelBuffers)
            retainedBuffers.removeAt(0);
        state.lastSourceVideoPixelBufferAddress = sourceAddress;
        state.lastSourceVideoSurfaceID = sourceSurfaceID;
        state.lastSourceVideoSurfaceSeed = sourceSeed;
        state.lastSourceVideoPresentationTime = presentationTime;
    }
#endif

    return isReady;
}
#endif
#endif

void RemoteMesh::setFOV(float fovY)
{
    m_backing->setFOV(fovY);
}

void RemoteMesh::play(bool playing)
{
    m_backing->play(playing);
}

void RemoteMesh::setEnvironmentMap(WebModel::UpdateTextureDescriptor&& imageAsset)
{
    m_backing->setEnvironmentMap(WTF::move(imageAsset));
}

#if ENABLE(SPATIAL_PORTAL)
void RemoteMesh::setDefaultEnvironmentMap()
{
    m_backing->setDefaultEnvironmentMap();
}

void RemoteMesh::removeEnvironmentMap()
{
    m_backing->removeEnvironmentMap();
}
#endif

void RemoteMesh::updateContentsHeadroom(float headroom)
{
#if HAVE(SUPPORT_HDR_DISPLAY)
    m_backing->updateContentsHeadroom(headroom);
#else
    UNUSED_PARAM(headroom);
#endif
}

void RemoteMesh::updateRenderBuffers(unsigned width, unsigned height, CompletionHandler<void(Vector<MachSendRight>&&)>&& completionHandler)
{
    MESSAGE_CHECK_COMPLETION_BASE(isValidRenderBufferSize(width, height), m_streamConnection, completionHandler({ }));

    auto gpuProcessConnection = m_gpuConnectionToWebProcess.get();
    if (!gpuProcessConnection) {
        completionHandler({ });
        return;
    }

    auto renderBuffers = RemoteGPU::createRenderBuffers(width, height, gpuProcessConnection->webProcessIdentity(), m_standardDynamicRange);
    WebModel::ResizeMeshDescriptor descriptor { width, height, WTF::move(renderBuffers) };
    m_backing->updateRenderBuffers(WTF::move(descriptor));
    completionHandler(m_backing->ioSurfaceHandles());
}

void RemoteMesh::processRemovals(Vector<WebModel::TypedResourceId>&& meshRemovals, Vector<WebModel::TypedResourceId>&& materialRemovals, Vector<WebModel::TypedResourceId>&& textureRemovals, CompletionHandler<void(bool)>&& completionHandler)
{
    auto removedIdentifiers = meshRemovals.map([](auto& removal) {
        return removal.hashValue;
    });
    m_backing->processRemovals(WTF::move(meshRemovals), WTF::move(materialRemovals), WTF::move(textureRemovals), [protectedThis = Ref { *this }, removedIdentifiers = WTF::move(removedIdentifiers), completionHandler = WTF::move(completionHandler)] (bool success) mutable {
        if (success) {
            for (auto identifier : removedIdentifiers)
                protectedThis->m_meshDescriptors.remove(identifier);
        }
        completionHandler(success);
    });
}

void RemoteMesh::copyNativeImage(uint32_t bufferIndex, RemoteNativeImageReference nativeImageReference)
{
    RefPtr image = m_backing->copyNativeImage(bufferIndex);
    // FIXME: Handle OOM.
    MESSAGE_CHECK(image);
    bool success = protect(m_gpu.get())->sharedResourceCache()->addNativeImage(nativeImageReference, image.releaseNonNull());
    MESSAGE_CHECK(success);
}

} // namespace WebKit

#undef MESSAGE_CHECK

#endif
