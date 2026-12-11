/*
 * Copyright (c) 2021-2023 Apple Inc. All rights reserved.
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
#import "CommandBuffer.h"

#import "APIConversions.h"
#import "BindGroup.h"
#import "Device.h"
#import "Instance.h"
#import "Queue.h"
#import <wtf/Borrow.h>
#import <wtf/TZoneMallocInlines.h>

namespace WebGPU::Metal {

struct RecordedRenderPass {
    WTF_DEPRECATED_MAKE_STRUCT_FAST_ALLOCATED(RecordedRenderPass);
    struct UseBindGroupResources {
        Ref<const BindGroup> bindGroup;
    };
    struct SetPipelineState {
        RetainPtr<id<MTLRenderPipelineState>> renderPipelineState;
        RetainPtr<id<MTLDepthStencilState>> depthStencilState;
        MTLCullMode cullMode;
        MTLWinding frontFace;
        MTLDepthClipMode depthClipMode;
        float depthBias;
        float depthBiasSlopeScale;
        float depthBiasClamp;
    };
    struct SetViewport {
        MTLViewport viewport;
    };
    struct SetBlendColor {
        float r;
        float g;
        float b;
        float a;
    };
    struct SetStencilReference {
        uint32_t value;
    };
    struct SetScissorRect {
        MTLScissorRect rect;
    };
    struct SetVertexBuffer {
        RetainPtr<id<MTLBuffer>> buffer;
        uint32_t offset;
        uint32_t index;
    };
    struct SetFragmentBuffer {
        RetainPtr<id<MTLBuffer>> buffer;
        uint32_t offset;
        uint32_t index;
    };
    struct SetVertexBytes {
        Vector<uint8_t> bytes;
        uint32_t index;
    };
    struct SetFragmentBytes {
        Vector<uint8_t> bytes;
        uint32_t index;
    };
    struct DrawPrimitives {
        MTLPrimitiveType primitiveType;
        uint32_t vertexStart;
        uint32_t vertexCount;
        uint32_t instanceCount;
        uint32_t baseInstance;
    };
    struct DrawIndexedPrimitives {
        MTLPrimitiveType primitiveType;
        uint32_t indexCount;
        MTLIndexType indexType;
        RetainPtr<id<MTLBuffer>> indexBuffer;
        NSUInteger indexBufferOffset;
        uint32_t instanceCount;
        int32_t baseVertex;
        uint32_t baseInstance;
    };
    struct DrawIndexedIndirectCached {
        MTLPrimitiveType primitiveType;
        MTLIndexType indexType;
        RetainPtr<id<MTLBuffer>> indexBuffer;
        RetainPtr<id<MTLBuffer>> indirectBuffer;
        uint64_t indirectBufferOffset;
    };
    struct PushDebugGroup {
        RetainPtr<NSString> label;
    };
    struct PopDebugGroup { };
    struct InsertDebugMarker {
        RetainPtr<NSString> label;
    };

    using Command = Variant<
        UseBindGroupResources,
        SetPipelineState,
        SetViewport,
        SetBlendColor,
        SetStencilReference,
        SetScissorRect,
        SetVertexBuffer,
        SetFragmentBuffer,
        SetVertexBytes,
        SetFragmentBytes,
        DrawPrimitives,
        DrawIndexedPrimitives,
        DrawIndexedIndirectCached,
        PushDebugGroup,
        PopDebugGroup,
        InsertDebugMarker
    >;

    RetainPtr<MTLRenderPassDescriptor> descriptor;
    RetainPtr<NSString> label;
    bool skipIfEmpty { false };
    Vector<Command> commands;
};

struct DeferredCommandBufferState {
    WTF_DEPRECATED_MAKE_STRUCT_FAST_ALLOCATED(DeferredCommandBufferState);
    Vector<RecordedRenderPassPtr> passes;
#if ENABLE(WEBGPU_BY_DEFAULT)
    Vector<RetainPtr<id<MTLResidencySet>>> residencySets;
#endif
    RetainPtr<NSString> label;
};

void RecordedRenderPassDeleter::operator()(RecordedRenderPass* pass) const
{
    delete pass;
}

void DeferredCommandBufferStateDeleter::operator()(DeferredCommandBufferState* state) const
{
    delete state;
}

RecordedRenderPassPtr createRecordedRenderPass(MTLRenderPassDescriptor* descriptor, bool skipIfEmpty)
{
    RecordedRenderPassPtr pass(new RecordedRenderPass);
    pass->descriptor = descriptor;
    pass->skipIfEmpty = skipIfEmpty;
    return pass;
}

void setRecordedRenderPassLabel(RecordedRenderPass& pass, NSString* label)
{
    pass.label = label;
}

MTLRenderPassDescriptor* recordedRenderPassDescriptor(const RecordedRenderPass& pass)
{
    return pass.descriptor.get();
}

NSString* recordedRenderPassLabel(const RecordedRenderPass& pass)
{
    return pass.label.get();
}

void recordUseBindGroupResources(RecordedRenderPass& pass, const BindGroup& bindGroup)
{
    pass.commands.append(RecordedRenderPass::UseBindGroupResources { Ref { bindGroup } });
}

void recordSetPipelineState(RecordedRenderPass& pass, id<MTLRenderPipelineState> renderPipelineState, id<MTLDepthStencilState> depthStencilState, MTLCullMode cullMode, MTLWinding frontFace, MTLDepthClipMode depthClipMode, float depthBias, float depthBiasSlopeScale, float depthBiasClamp)
{
    pass.commands.append(RecordedRenderPass::SetPipelineState {
        renderPipelineState,
        depthStencilState,
        cullMode,
        frontFace,
        depthClipMode,
        depthBias,
        depthBiasSlopeScale,
        depthBiasClamp
    });
}

void recordSetViewport(RecordedRenderPass& pass, const MTLViewport& viewport)
{
    pass.commands.append(RecordedRenderPass::SetViewport { viewport });
}

void recordSetBlendColor(RecordedRenderPass& pass, float r, float g, float b, float a)
{
    pass.commands.append(RecordedRenderPass::SetBlendColor { r, g, b, a });
}

void recordSetStencilReference(RecordedRenderPass& pass, uint32_t value)
{
    pass.commands.append(RecordedRenderPass::SetStencilReference { value });
}

void recordSetScissorRect(RecordedRenderPass& pass, const MTLScissorRect& rect)
{
    pass.commands.append(RecordedRenderPass::SetScissorRect { rect });
}

void recordSetVertexBuffer(RecordedRenderPass& pass, id<MTLBuffer> buffer, uint32_t offset, uint32_t index)
{
    pass.commands.append(RecordedRenderPass::SetVertexBuffer { buffer, offset, index });
}

void recordSetFragmentBuffer(RecordedRenderPass& pass, id<MTLBuffer> buffer, uint32_t offset, uint32_t index)
{
    pass.commands.append(RecordedRenderPass::SetFragmentBuffer { buffer, offset, index });
}

void recordSetVertexBytes(RecordedRenderPass& pass, std::span<const uint8_t> span, uint32_t index)
{
    pass.commands.append(RecordedRenderPass::SetVertexBytes { Vector<uint8_t>(span), index });
}

void recordSetFragmentBytes(RecordedRenderPass& pass, std::span<const uint8_t> span, uint32_t index)
{
    pass.commands.append(RecordedRenderPass::SetFragmentBytes { Vector<uint8_t>(span), index });
}

void recordDrawPrimitives(RecordedRenderPass& pass, MTLPrimitiveType primitiveType, uint32_t vertexStart, uint32_t vertexCount, uint32_t instanceCount, uint32_t baseInstance)
{
    pass.commands.append(RecordedRenderPass::DrawPrimitives { primitiveType, vertexStart, vertexCount, instanceCount, baseInstance });
}

void recordDrawIndexedPrimitives(RecordedRenderPass& pass, MTLPrimitiveType primitiveType, uint32_t indexCount, MTLIndexType indexType, id<MTLBuffer> indexBuffer, NSUInteger indexBufferOffset, uint32_t instanceCount, int32_t baseVertex, uint32_t baseInstance)
{
    pass.commands.append(RecordedRenderPass::DrawIndexedPrimitives { primitiveType, indexCount, indexType, indexBuffer, indexBufferOffset, instanceCount, baseVertex, baseInstance });
}

void recordDrawIndexedIndirectCached(RecordedRenderPass& pass, MTLPrimitiveType primitiveType, MTLIndexType indexType, id<MTLBuffer> indexBuffer, id<MTLBuffer> indirectBuffer, uint64_t indirectBufferOffset)
{
    pass.commands.append(RecordedRenderPass::DrawIndexedIndirectCached { primitiveType, indexType, indexBuffer, indirectBuffer, indirectBufferOffset });
}

void recordPushDebugGroup(RecordedRenderPass& pass, NSString* label)
{
    pass.commands.append(RecordedRenderPass::PushDebugGroup { label });
}

void recordPopDebugGroup(RecordedRenderPass& pass)
{
    pass.commands.constructAndAppend(WTF::InPlaceType<RecordedRenderPass::PopDebugGroup>);
}

void recordInsertDebugMarker(RecordedRenderPass& pass, NSString* label)
{
    pass.commands.append(RecordedRenderPass::InsertDebugMarker { label });
}

void replayRecordedRenderPassCommands(const RecordedRenderPass& pass, id<MTLRenderCommandEncoder> commandEncoder)
{
    for (const auto& command : pass.commands) {
        WTF::switchOn(command, [&](const RecordedRenderPass::UseBindGroupResources& op) {
            Ref group = op.bindGroup;
            for (const auto& resource : group->resources()) {
                if ((resource.renderStages & (MTLRenderStageVertex | MTLRenderStageFragment)) && resource.mtlResources.size())
                    [commandEncoder useResources:&borrow(resource.mtlResources)[0] count:resource.mtlResources.size() usage:resource.usage stages:resource.renderStages];
            }
        }, [&](const RecordedRenderPass::SetPipelineState& op) {
            if (id<MTLRenderPipelineState> rps = op.renderPipelineState.get())
                [commandEncoder setRenderPipelineState:rps];
            if (id<MTLDepthStencilState> dss = op.depthStencilState.get())
                [commandEncoder setDepthStencilState:dss];
            [commandEncoder setCullMode:op.cullMode];
            [commandEncoder setFrontFacingWinding:op.frontFace];
            [commandEncoder setDepthClipMode:op.depthClipMode];
            [commandEncoder setDepthBias:op.depthBias slopeScale:op.depthBiasSlopeScale clamp:op.depthBiasClamp];
        }, [&](const RecordedRenderPass::SetViewport& op) {
            [commandEncoder setViewport:op.viewport];
        }, [&](const RecordedRenderPass::SetBlendColor& op) {
            [commandEncoder setBlendColorRed:op.r green:op.g blue:op.b alpha:op.a];
        }, [&](const RecordedRenderPass::SetStencilReference& op) {
            [commandEncoder setStencilReferenceValue:op.value];
        }, [&](const RecordedRenderPass::SetScissorRect& op) {
            [commandEncoder setScissorRect:op.rect];
        }, [&](const RecordedRenderPass::SetVertexBuffer& op) {
            [commandEncoder setVertexBuffer:op.buffer.get() offset:op.offset atIndex:op.index];
        }, [&](const RecordedRenderPass::SetFragmentBuffer& op) {
            [commandEncoder setFragmentBuffer:op.buffer.get() offset:op.offset atIndex:op.index];
        }, [&](const RecordedRenderPass::SetVertexBytes& op) {
            [commandEncoder setVertexBytes:op.bytes.span().data() length:op.bytes.size() atIndex:op.index];
        }, [&](const RecordedRenderPass::SetFragmentBytes& op) {
            [commandEncoder setFragmentBytes:op.bytes.span().data() length:op.bytes.size() atIndex:op.index];
        }, [&](const RecordedRenderPass::DrawPrimitives& op) {
            [commandEncoder drawPrimitives:op.primitiveType vertexStart:op.vertexStart vertexCount:op.vertexCount instanceCount:op.instanceCount baseInstance:op.baseInstance];
        }, [&](const RecordedRenderPass::DrawIndexedPrimitives& op) {
            [commandEncoder drawIndexedPrimitives:op.primitiveType indexCount:op.indexCount indexType:op.indexType indexBuffer:op.indexBuffer.get() indexBufferOffset:op.indexBufferOffset instanceCount:op.instanceCount baseVertex:op.baseVertex baseInstance:op.baseInstance];
        }, [&](const RecordedRenderPass::DrawIndexedIndirectCached& op) {
            [commandEncoder drawIndexedPrimitives:op.primitiveType indexType:op.indexType indexBuffer:op.indexBuffer.get() indexBufferOffset:0 indirectBuffer:op.indirectBuffer.get() indirectBufferOffset:op.indirectBufferOffset];
        }, [&](const RecordedRenderPass::PushDebugGroup& op) {
            [commandEncoder pushDebugGroup:op.label.get()];
        }, [&](const RecordedRenderPass::PopDebugGroup&) {
            [commandEncoder popDebugGroup];
        }, [&](const RecordedRenderPass::InsertDebugMarker& op) {
            [commandEncoder insertDebugSignpost:op.label.get()];
        });
    }
}

DeferredCommandBufferStatePtr createDeferredCommandBufferState()
{
    return DeferredCommandBufferStatePtr(new DeferredCommandBufferState);
}

void appendRecordedRenderPassToDeferredState(DeferredCommandBufferState& state, RecordedRenderPassPtr&& pass)
{
    state.passes.append(WTF::move(pass));
}

#if ENABLE(WEBGPU_BY_DEFAULT)
void appendResidencySetToDeferredState(DeferredCommandBufferState& state, id<MTLResidencySet> residencySet)
{
    state.residencySets.append(residencySet);
}
#endif

void setDeferredStateLabel(DeferredCommandBufferState& state, NSString* label)
{
    state.label = label;
}

size_t deferredStateRenderPassCount(const DeferredCommandBufferState& state)
{
    return state.passes.size();
}

uint32_t replayDeferredStateIntoCommandBuffer(const DeferredCommandBufferState& state, id<MTLCommandBuffer> commandBuffer, Queue& queue)
{
    if (!commandBuffer)
        return 0;

#if ENABLE(WEBGPU_BY_DEFAULT)
    for (const auto& residencySet : state.residencySets) {
        [commandBuffer useResidencySet:residencySet.get()];
        [residencySet.get() requestResidency];
    }
#endif

    uint32_t encodedRenderPasses = 0;
    for (const auto& pass : state.passes) {
        if (!pass || (pass->skipIfEmpty && pass->commands.isEmpty()))
            continue;
        id<MTLRenderCommandEncoder> renderCommandEncoder = [commandBuffer renderCommandEncoderWithDescriptor:pass->descriptor.get()];
        if (!renderCommandEncoder)
            break;
        if (pass->label)
            renderCommandEncoder.label = pass->label.get();
        queue.setEncoderForBuffer(commandBuffer, renderCommandEncoder);
        replayRecordedRenderPassCommands(*pass, renderCommandEncoder);
        queue.endEncoding(renderCommandEncoder, commandBuffer);
        ++encodedRenderPasses;
    }
    return encodedRenderPasses;
}

WTF_MAKE_TZONE_ALLOCATED_IMPL(CommandBuffer);

CommandBuffer::CommandBuffer(id<MTLCommandBuffer> commandBuffer, Device& device, id<MTLSharedEvent> sharedEvent, uint64_t sharedEventSignalValue, Vector<Function<bool(CommandBuffer&, CommandEncoder&)>>&& onCommitHandlers, CommandEncoder& commandEncoder)
    : m_commandBuffer(commandBuffer)
    , m_device(device)
    , m_sharedEvent(sharedEvent)
    , m_preCommitHandlers(WTF::move(onCommitHandlers))
    , m_sharedEventSignalValue(sharedEventSignalValue)
    , m_commandEncoder(&commandEncoder)
{
}

CommandBuffer::CommandBuffer(Device& device, id<MTLSharedEvent> sharedEvent, uint64_t sharedEventSignalValue, Vector<Function<bool(CommandBuffer&, CommandEncoder&)>>&& onCommitHandlers, CommandEncoder& commandEncoder, DeferredCommandBufferStatePtr&& deferredState)
    : m_deferredState(WTF::move(deferredState))
    , m_isDeferred(true)
    , m_device(device)
    , m_sharedEvent(sharedEvent)
    , m_preCommitHandlers(WTF::move(onCommitHandlers))
    , m_sharedEventSignalValue(sharedEventSignalValue)
    , m_commandEncoder(&commandEncoder)
{
}

CommandBuffer::CommandBuffer(Device& device)
    : m_device(device)
{
}

void CommandBuffer::retainTimestampsForOneUpdateLoop()
{
    // Workaround for rdar://143905417
    if (RefPtr commandEncoder = m_commandEncoder)
        m_device->getQueue()->retainTimestampsForOneUpdate(commandEncoder->timestampBuffers());
}

CommandBuffer::~CommandBuffer()
{
    retainTimestampsForOneUpdateLoop();
    releasePriorCommandBuffers();
    m_device->getQueue()->removeMTLCommandBuffer(m_commandBuffer);
    m_deferredState = nullptr;
    m_commandBuffer = nil;
    m_cachedCommandBuffer = nil;
}

void CommandBuffer::setPriorCommandBuffers(Vector<RetainPtr<id<MTLCommandBuffer>>>&& commandBuffers)
{
    m_priorCommandBuffers = WTF::move(commandBuffers);
}

Vector<RetainPtr<id<MTLCommandBuffer>>> CommandBuffer::takePriorCommandBuffers()
{
    return std::exchange(m_priorCommandBuffers, { });
}

void CommandBuffer::releasePriorCommandBuffers()
{
    auto commandBuffers = takePriorCommandBuffers();
    Ref queue = m_device->getQueue();
    for (auto& commandBuffer : borrow(commandBuffers))
        queue->removeMTLCommandBuffer(commandBuffer.get());
}

void CommandBuffer::setLabel(String&& label)
{
    NSString* nsLabel = label.createNSString().get();
    if (m_commandBuffer)
        m_commandBuffer.label = nsLabel;
    else if (m_deferredState)
        setDeferredStateLabel(*m_deferredState, nsLabel);
}

void CommandBuffer::makeInvalid(NSString* lastError)
{
    if ((!m_commandBuffer && !m_isDeferred) || (m_commandBuffer && m_commandBuffer.status >= MTLCommandBufferStatusEnqueued))
        return;

    m_lastErrorString = lastError;
    m_isDeferred = false;
    m_deferredState = nullptr;
    m_device->getQueue()->removeMTLCommandBuffer(m_commandBuffer);
    retainTimestampsForOneUpdateLoop();
    releasePriorCommandBuffers();
    m_commandBuffer = nil;
    m_cachedCommandBuffer = nil;
    if (RefPtr commandEncoder = m_commandEncoder) {
        commandEncoder->clearTracking();
        m_device->getQueue()->discardProvisionalTextureClears(commandEncoder->uniqueId());
    }
    m_commandEncoder = nullptr;
    m_preCommitHandlers.clear();
    m_postCommitHandlers.clear();
}

bool CommandBuffer::preCommitHandler()
{
    bool result = true;
    if (RefPtr commandEncoder = m_commandEncoder) {
        auto& commandEncoderRef = *commandEncoder;
        m_device->getQueue()->resolveProvisionalTextureClears(commandEncoderRef.uniqueId());
        for (auto& function : m_preCommitHandlers)
            result = function(*this, commandEncoderRef) && result;
    } else
        m_device->getQueue()->resolveProvisionalTextureClears();

    m_preCommitHandlers.clear();
    return result;
}

void CommandBuffer::postCommitHandler()
{
    for (auto& function : m_postCommitHandlers)
        function(m_cachedCommandBuffer);

    m_postCommitHandlers.clear();
}

void CommandBuffer::addPostCommitHandler(Function<void(id<MTLCommandBuffer>)>&& function)
{
    m_postCommitHandlers.append(WTF::move(function));
}

void CommandBuffer::markDeferredSubmitted(NSString* lastError)
{
    m_isDeferred = false;
    m_lastErrorString = lastError;
}

size_t CommandBuffer::deferredRenderPassCount() const
{
    return m_deferredState ? deferredStateRenderPassCount(*m_deferredState) : 0;
}

uint32_t CommandBuffer::replayDeferredIntoCommandBuffer(id<MTLCommandBuffer> sharedCommandBuffer, Queue& queue)
{
    auto deferredState = std::exchange(m_deferredState, nullptr);
    if (!deferredState || !sharedCommandBuffer)
        return 0;

    return replayDeferredStateIntoCommandBuffer(*deferredState, sharedCommandBuffer, queue);
}

void CommandBuffer::attachSharedCommandBuffer(id<MTLCommandBuffer> sharedCommandBuffer)
{
    if (!sharedCommandBuffer) {
        m_commandBufferComplete.signal();
        if (RefPtr commandEncoder = std::exchange(m_commandEncoder, nullptr))
            commandEncoder->clearTracking();
        return;
    }

    if (m_sharedEvent)
        [sharedCommandBuffer encodeSignalEvent:m_sharedEvent value:m_sharedEventSignalValue];

    m_cachedCommandBuffer = sharedCommandBuffer;
    if (RefPtr instance = m_device->weakInstance())
        instance->retainCommandBuffer(*this, sharedCommandBuffer);
    [sharedCommandBuffer addCompletedHandler:[protectedThis = protect(*this)](id<MTLCommandBuffer> completedCommandBuffer) {
        // GPUStartTime/GPUEndTime bracket execution on the GPU; kernelStartTime/kernelEndTime only bracket the driver scheduling it.
        double gpuStartTime = completedCommandBuffer.GPUStartTime;
        double gpuEndTime = completedCommandBuffer.GPUEndTime;
        protectedThis->m_gpuExecutionDurationSeconds.store(gpuEndTime - gpuStartTime, std::memory_order_relaxed);
        protectedThis->m_commandBufferComplete.signal();
        protectedThis->m_device->getQueue()->scheduleWork([weakThis = ThreadSafeWeakPtr { protectedThis.get() }, gpuStartTime, gpuEndTime]() mutable {
            RefPtr protectedThis { weakThis.get() };
            if (!protectedThis)
                return;
            protectedThis->m_cachedCommandBuffer = nil;
            if (RefPtr commandEncoder = protectedThis->m_commandEncoder) {
                commandEncoder->recordGPUExecutionWindowOnCanvasTextures(gpuStartTime, gpuEndTime);
                commandEncoder->clearTracking();
            }

            protectedThis->m_commandEncoder = nullptr;

            if (RefPtr instance = protectedThis->m_device->weakInstance())
                instance->releaseCompletedCommandBuffers();
        });
    }];
}

void CommandBuffer::makeInvalidDueToCommit(NSString* lastError)
{
    id<MTLCommandBuffer> commandBuffer = std::exchange(m_commandBuffer, nil);
    m_lastErrorString = lastError;
    attachSharedCommandBuffer(commandBuffer);
}

NSString* CommandBuffer::lastError() const
{
    return m_lastErrorString;
}

bool CommandBuffer::waitForCompletion()
{
    m_device->getQueue()->flushDeferredCommits();
    if (!m_cachedCommandBuffer)
        return true;

    auto status = [m_cachedCommandBuffer status];
    if (status == MTLCommandBufferStatusNotEnqueued) {
        m_device->getQueue()->finalizeBlitCommandEncoder();
        m_device->getQueue()->flushDeferredCommits();
        status = [m_cachedCommandBuffer status];
    }
    constexpr auto commandBufferSubmissionTimeout = 500_ms;
    if (status == MTLCommandBufferStatusEnqueued || status == MTLCommandBufferStatusCommitted || status == MTLCommandBufferStatusScheduled)
        return m_commandBufferComplete.waitFor(commandBufferSubmissionTimeout);

    return true;
}

} // namespace WebGPU::Metal
