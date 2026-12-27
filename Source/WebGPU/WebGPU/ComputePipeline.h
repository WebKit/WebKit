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

#pragma once

#if !__has_feature(objc_arc)
#error This header requires ARC. Include it only from files compiled with -fobjc-arc.
#endif

#import "BindGroupLayout.h"
#import "Pipeline.h"
#import "PipelineLayout.h"

#import <WebGPU/WebGPUCpp.h>
#import <atomic>
#import <memory>
#import <mutex>
#import <wtf/FastMalloc.h>
#import <wtf/HashMap.h>
#import <wtf/HashTraits.h>
#import <wtf/Lock.h>
#import <wtf/Ref.h>
#import <wtf/RetainPtr.h>
#import <wtf/SwiftBridging.h>
#import <wtf/TZoneMalloc.h>
#import <wtf/WeakPtr.h>
#import <wtf/threads/BinarySemaphore.h>


namespace WebGPU::Metal {

class BindGroupLayout;
class Device;
class PipelineLayout;
struct PendingPipelineErrorState;

struct PendingComputePipelineCompilation {
    BinarySemaphore semaphore;
    WTF::Lock resolveLock;
    std::atomic<bool> isReady { false };
    RetainPtr<id<MTLComputePipelineState>> computePipelineState;
    RetainPtr<NSString> libraryErrorMessage;
    bool hadLibraryError { false };
    bool didWait WTF_GUARDED_BY_LOCK(resolveLock) { false };

    void complete()
    {
        isReady.store(true, std::memory_order_release);
        semaphore.signal();
    }

    id<MTLComputePipelineState> wait()
    {
        Locker locker { resolveLock };
        if (!didWait) {
            semaphore.wait();
            didWait = true;
        }
        return computePipelineState.get();
    }
};

// https://gpuweb.github.io/gpuweb/#gpucomputepipeline
class ComputePipeline final : public WebGPU::ComputePipeline {
    WTF_MAKE_TZONE_ALLOCATED(ComputePipeline);
public:
    static Ref<ComputePipeline> create(id<MTLComputePipelineState> computePipelineState, Ref<PipelineLayout>&& pipelineLayout, MTLSize threadsPerThreadgroup, BufferBindingSizesForPipeline&& minimumBufferSizes, uint64_t uniqueId, uint64_t maxLinearIndexingWorkgroups, Device& device)
    {
        return adoptRef(*new ComputePipeline(computePipelineState, nullptr, nullptr, WTF::move(pipelineLayout), threadsPerThreadgroup, WTF::move(minimumBufferSizes), uniqueId, maxLinearIndexingWorkgroups, device));
    }
    static Ref<ComputePipeline> createPending(std::shared_ptr<PendingComputePipelineCompilation>&& pendingCompilation, std::unique_ptr<PendingPipelineErrorState>&& pendingErrorState, Ref<PipelineLayout>&& pipelineLayout, MTLSize threadsPerThreadgroup, BufferBindingSizesForPipeline&& minimumBufferSizes, uint64_t uniqueId, uint64_t maxLinearIndexingWorkgroups, Device& device)
    {
        return adoptRef(*new ComputePipeline(nil, WTF::move(pendingCompilation), WTF::move(pendingErrorState), WTF::move(pipelineLayout), threadsPerThreadgroup, WTF::move(minimumBufferSizes), uniqueId, maxLinearIndexingWorkgroups, device));
    }
    static Ref<ComputePipeline> createInvalid(Device& device)
    {
        return adoptRef(*new ComputePipeline(device));
    }

    ~ComputePipeline();

    Ref<WebGPU::BindGroupLayout> getBindGroupLayout(uint32_t groupIndex) final;
    NODELETE void setLabel(String&&) final;

    bool isValid() const final { return m_isValid && m_pipelineLayout->isValid(); }
    void ensureCompiled() const;

    bool isPipelineStateReady() const { return m_computePipelineState || (!m_pendingCompilation || m_pendingCompilation->isReady.load(std::memory_order_acquire)); }
    id<MTLComputePipelineState> precompiledPipelineState() const { return m_computePipelineState; }
    std::shared_ptr<PendingComputePipelineCompilation> pendingCompilation() const { return m_pendingCompilation; }
    id<MTLComputePipelineState> computePipelineState() const;

    Device& device() const { return m_device; }
    MTLSize threadsPerThreadgroup() const { return m_threadsPerThreadgroup; }

    PipelineLayout& pipelineLayout() const { return m_pipelineLayout; }

    NODELETE const BufferBindingSizesForBindGroup* minimumBufferSizes(uint32_t) const;
    uint64_t uniqueId() const { return m_uniqueId; }
    uint64_t maxLinearIndexingWorkgroups() const { return m_maxLinearIndexingWorkgroups; }
    uint64_t requiredImmediateSlots() const { return m_requiredImmediateSlots; }
    bool usesImmediates() const { return m_usesImmediates; }
    void setImmediateInfo(uint64_t requiredImmediateSlots, bool usesImmediates)
    {
        m_requiredImmediateSlots = requiredImmediateSlots;
        m_usesImmediates = usesImmediates;
    }
private:
    ComputePipeline(id<MTLComputePipelineState>, std::shared_ptr<PendingComputePipelineCompilation>&&, std::unique_ptr<PendingPipelineErrorState>&&, Ref<PipelineLayout>&&, MTLSize, BufferBindingSizesForPipeline&&, uint64_t uniqueId, uint64_t maxLinearIndexingWorkgroups, Device&);
    ComputePipeline(Device&);

    mutable id<MTLComputePipelineState> m_computePipelineState { nil };
    mutable std::shared_ptr<PendingComputePipelineCompilation> m_pendingCompilation;
    mutable std::unique_ptr<PendingPipelineErrorState> m_pendingErrorState;
    mutable bool m_isValid { false };

    const Ref<Device> m_device;
    const MTLSize m_threadsPerThreadgroup;
    const Ref<PipelineLayout> m_pipelineLayout;
    const BufferBindingSizesForPipeline m_minimumBufferSizes;
    const uint64_t m_uniqueId { 0 };
    const uint64_t m_maxLinearIndexingWorkgroups { std::numeric_limits<uint64_t>::max() };
    uint64_t m_requiredImmediateSlots { 0 };
    bool m_usesImmediates { false };
} DERIVED_CLASS_SWIFT_SHARED_REFERENCE(refComputePipeline, derefComputePipeline) SWIFT_PRIVATE_FILEID("WebGPU/ComputePipeline.swift");

} // namespace WebGPU::Metal

#if !ENABLE(SWIFT_BASE_CLASS_ANNOTATIONS)
inline void refComputePipeline(WebGPU::Metal::ComputePipeline* obj)
{
    obj->ref();
}

inline void derefComputePipeline(WebGPU::Metal::ComputePipeline* obj)
{
    obj->deref();
}
#endif
