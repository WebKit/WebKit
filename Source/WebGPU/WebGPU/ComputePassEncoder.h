/*
 * Copyright (c) 2021-2025 Apple Inc. All rights reserved.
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

#import "CommandEncoder.h"
#import "CommandsMixin.h"
#import <WebGPU/WebGPU.h>
#import <WebGPU/WebGPUCpp.h>
#import <wtf/FastMalloc.h>
#import <wtf/HashMap.h>
#import <wtf/Ref.h>
#import <wtf/SwiftBridging.h>
#import <wtf/TZoneMalloc.h>
#import <wtf/Vector.h>
#import <wtf/WeakPtr.h>


namespace WebGPU::Metal {

class BindGroup;
class Buffer;
class ComputePipeline;
class Device;
class QuerySet;

struct BindableResources;

// https://gpuweb.github.io/gpuweb/#gpucomputepassencoder
class ComputePassEncoder final : public WebGPU::ComputePassEncoder, public CommandsMixin {
    WTF_MAKE_TZONE_ALLOCATED(ComputePassEncoder);
public:
    static Ref<ComputePassEncoder> create(id<MTLComputeCommandEncoder> computeCommandEncoder, const WebGPU::ComputePassDescriptor& descriptor, CommandEncoder& parentEncoder, Device& device)
    {
        return adoptRef(*new ComputePassEncoder(computeCommandEncoder, descriptor, parentEncoder, device));
    }
    static Ref<ComputePassEncoder> createInvalid(CommandEncoder& parentEncoder, Device& device, NSString* errorString)
    {
        return adoptRef(*new ComputePassEncoder(parentEncoder, device, errorString));
    }
    static Ref<ComputePassEncoder> createInvalidWithEncoderStateNotOpen(CommandEncoder& parentEncoder, Device& device, NSString* errorString)
    {
        Ref computePassEncoder = createInvalid(parentEncoder, device, errorString);
        computePassEncoder->markEncoderStateWasNotOpen();
        return computePassEncoder;
    }

    ~ComputePassEncoder();

    void dispatch(uint32_t x, uint32_t y, uint32_t z) final;
    void dispatchIndirect(const Buffer& indirectBuffer, uint64_t indirectOffset);
    void endPass();
    void insertDebugMarker(String&& markerLabel) final;
    void popDebugGroup() final;
    void pushDebugGroup(String&& groupLabel) final;

    // std::nullopt dynamic offsets are not validated against the bind group layout.
    void setBindGroup(uint32_t groupIndex, const BindGroup*, std::optional<std::span<const uint32_t>> dynamicOffsets);
    void setPipeline(const ComputePipeline&);

    // The WebGPU::ComputePassEncoder methods. Every object they take was created by this
    // implementation, so they cast it to its WebGPU::Metal type.
    void setPipeline(const WebGPU::ComputePipeline&) final;
    void dispatchIndirect(const WebGPU::Buffer& indirectBuffer, uint64_t indirectOffset) final;
    void end() final { endPass(); }
    void setBindGroup(uint32_t groupIndex, const WebGPU::BindGroup*, std::optional<std::span<const uint32_t>> dynamicOffsets) final;
    void setImmediates(uint32_t rangeOffset, std::span<const uint8_t> data) final;
    void setLabel(String&&) final;

    Device& device() const { return m_device; }

    NODELETE bool isValid() const final;
    NODELETE id<MTLComputeCommandEncoder> computeCommandEncoder() const;

    // A pass begun while its command encoder was not open never took the encoder over, so it can
    // never be ended. https://gpuweb.github.io/gpuweb/#dom-gpucomputepassencoder-end
    void markEncoderStateWasNotOpen() { m_encoderStateWasNotOpen = true; }

private:
    struct DeferredState;
    ComputePassEncoder(id<MTLComputeCommandEncoder>, const WebGPU::ComputePassDescriptor&, CommandEncoder&, Device&);
    ComputePassEncoder(CommandEncoder&, Device&, NSString*);

    NODELETE bool validatePopDebugGroup() const;

    void makeInvalid(NSString* = nil);
    void flushDeferredStateToMetalEncoder();
    void executePreDispatchCommands(const Buffer* = nullptr);
    id<MTLBuffer> runPredispatchIndirectCallValidation(const Buffer&, uint64_t);

    id<MTLComputeCommandEncoder> m_computeCommandEncoder { nil };

    uint64_t m_debugGroupStackSize { 0 };

    const Ref<Device> m_device;
    MTLSize m_threadsPerThreadgroup;
    Vector<uint32_t> m_computeDynamicOffsets;
    Vector<uint32_t> m_priorComputeDynamicOffsets;
    RefPtr<const ComputePipeline> m_pipeline;
    const Ref<CommandEncoder> m_parentEncoder;
    HashMap<uint32_t, Vector<uint32_t>> m_bindGroupDynamicOffsets;
    std::array<uint8_t, maxSupportedImmediateSize> m_immediateData { };
    uint64_t m_setImmediateSlots { 0 };
    bool m_immediatesDirty { false };
    HashMap<uint32_t, Vector<const BindableResources*>> m_bindGroupResources;
    HashMap<uint32_t, Ref<const BindGroup>> m_bindGroups;
    std::array<uint32_t, 32> m_maxDynamicOffsetAtIndex;
    std::unique_ptr<DeferredState> m_deferredState;
    NSString *m_lastErrorString { nil };
    bool m_passEnded { false };
    bool m_encoderStateWasNotOpen { false };
    bool m_canDeferEncoding { false };
    bool m_isDeferringEncoding { false };
    bool m_hasEncodedToMetalEncoder { false };
} DERIVED_CLASS_SWIFT_SHARED_REFERENCE(refComputePassEncoder, derefComputePassEncoder) SWIFT_PRIVATE_FILEID("WebGPU/ComputePassEncoder.swift");


} // namespace WebGPU::Metal

#if !ENABLE(SWIFT_BASE_CLASS_ANNOTATIONS)
inline void refComputePassEncoder(WebGPU::Metal::ComputePassEncoder* obj)
{
    obj->ref();
}

inline void derefComputePassEncoder(WebGPU::Metal::ComputePassEncoder* obj)
{
    obj->deref();
}
#endif
