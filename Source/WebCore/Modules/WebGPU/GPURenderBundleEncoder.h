/*
 * Copyright (C) 2021-2025 Apple Inc. All rights reserved.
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

#include "BufferSource.h"
#include "EventTarget.h"
#include "GPUIndexFormat.h"
#include "GPUIntegralTypes.h"
#include "GPURenderBundleDescriptor.h"
#include <JavaScriptCore/Uint32Array.h>
#include <WebCore/WebGPUCppAPI.h>
#include <optional>
#include <wtf/Ref.h>
#include <wtf/RefCountedAndCanMakeWeakPtr.h>
#include <wtf/Vector.h>
#include <wtf/WeakPtr.h>
#include <wtf/text/WTFString.h>

namespace WebCore {

class GPUBindGroup;
class GPUBuffer;
class GPUDevice;
class GPURenderBundle;
class GPURenderPipeline;
template<typename> class ExceptionOr;

class GPURenderBundleEncoder : public RefCountedAndCanMakeWeakPtr<GPURenderBundleEncoder> {
public:
    static Ref<GPURenderBundleEncoder> create(Ref<::WebGPU::RenderBundleEncoder>&& backing, RefPtr<StringImpl>&& label, GPUDevice& device)
    {
        return adoptRef(*new GPURenderBundleEncoder(WTF::move(backing), WTF::move(label), device));
    }

    NODELETE RefPtr<StringImpl> label() const;
    void setLabel(RefPtr<StringImpl>&&);

    void setPipeline(const GPURenderPipeline&);

    void setIndexBuffer(GPUBuffer&, GPUIndexFormat, GPUSize64 offset, std::optional<GPUSize64>);
    void setVertexBuffer(GPUIndex32 slot, GPUBuffer*, GPUSize64 offset, std::optional<GPUSize64>);

    void draw(GPUSize32 vertexCount, GPUSize32 instanceCount,
        GPUSize32 firstVertex, GPUSize32 firstInstance);
    void drawIndexed(GPUSize32 indexCount, GPUSize32 instanceCount,
        GPUSize32 firstIndex,
        GPUSignedOffset32 baseVertex,
        GPUSize32 firstInstance);

    void drawIndirect(GPUBuffer& indirectBuffer, GPUSize64 indirectOffset);
    void drawIndexedIndirect(GPUBuffer& indirectBuffer, GPUSize64 indirectOffset);

    void setBindGroup(GPUIndex32, const GPUBindGroup*,
        std::optional<Vector<GPUBufferDynamicOffset>>&& dynamicOffsets);

    ExceptionOr<void> setBindGroup(GPUIndex32, const GPUBindGroup*,
        const Uint32Array& dynamicOffsetsData,
        GPUSize64 dynamicOffsetsDataStart,
        GPUSize32 dynamicOffsetsDataLength);

    ExceptionOr<void> setImmediates(GPUSize32 rangeOffset, BufferSource&& data, GPUSize64 dataOffset, std::optional<GPUSize64>);

    void pushDebugGroup(RefPtr<StringImpl>&& groupLabel);
    void popDebugGroup();
    void insertDebugMarker(RefPtr<StringImpl>&& markerLabel);

    ExceptionOr<Ref<GPURenderBundle>> finish(const std::optional<GPURenderBundleDescriptor>&);

    ::WebGPU::RenderBundleEncoder& backing() LIFETIME_BOUND { return m_backing; }
    const ::WebGPU::RenderBundleEncoder& backing() const LIFETIME_BOUND { return m_backing; }

    NODELETE GPUDevice* device() const;

    bool hasActiveInspectorCanvasCallTracer() const;

private:
    GPURenderBundleEncoder(Ref<::WebGPU::RenderBundleEncoder>&&, RefPtr<StringImpl>&& label, GPUDevice&);

    const Ref<::WebGPU::RenderBundleEncoder> m_backing;
    RefPtr<StringImpl> m_label;
    WeakPtr<GPUDevice, WeakPtrImplWithEventTargetData> m_device;
    WeakPtr<GPURenderPipeline> m_currentPipeline;
};

}
