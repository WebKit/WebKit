/*
 * Copyright (c) 2025 Apple Inc. All rights reserved.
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

#include "Adapter.h"
#include "BindGroup.h"
#include "BindGroupLayout.h"
#include "Buffer.h"
#include "CommandBuffer.h"
#include "ComputePassEncoder.h"
#include "ComputePipeline.h"
#include "ExternalTexture.h"
#include "Instance.h"
#include "IsValidToUseWith.h"
#include "PipelineLayout.h"
#include "QuerySet.h"
#include "Queue.h"
#include "RenderBundle.h"
#include "RenderBundleEncoder.h"
#include "RenderPassEncoder.h"
#include "RenderPipeline.h"
#include "Sampler.h"
#include "ShaderModule.h"
#include "Texture.h"
#include "TextureView.h"
#include <QuartzCore/CAMetalLayer.h>
#include <algorithm>
#include <span>
#include <wtf/CheckedArithmetic.h>
#include <wtf/MathExtras.h>
#include <wtf/Ref.h>
#include <wtf/StdLibExtras.h>
#include <wtf/SwiftBridging.h>
#include <wtf/text/WTFString.h>

inline unsigned long roundUpToMultipleOfNonPowerOfTwoCheckedUInt32UnsignedLong(Checked<uint32_t> x, unsigned long y) { return WTF::roundUpToMultipleOfNonPowerOfTwo(x, y); }
inline uint32_t roundUpToMultipleOfNonPowerOfTwoUInt32UInt32(uint32_t a, uint32_t b) { return WTF::roundUpToMultipleOfNonPowerOfTwo<uint32_t, Checked<uint32_t>>(a, b); }

namespace CxxBridging {

using RefComputePassEncoder = Ref<WebGPU::Metal::ComputePassEncoder>;
using RefRenderPassEncoder = Ref<WebGPU::Metal::RenderPassEncoder>;
using RefCommandBuffer = Ref<WebGPU::Metal::CommandBuffer>;
using RefSampler = Ref<WebGPU::Metal::Sampler>;
using RefQuerySet = Ref<WebGPU::Metal::QuerySet>;
using RefExternalTexture = Ref<WebGPU::Metal::ExternalTexture>;
using RefPipelineLayout = Ref<WebGPU::Metal::PipelineLayout>;
using RefBindGroupLayout = Ref<WebGPU::Metal::BindGroupLayout>;
using BindGroupLayoutRefVector = Vector<Ref<WebGPU::Metal::BindGroupLayout>>;

inline size_t bindGroupLayoutRefCount(const BindGroupLayoutRefVector& layouts)
{
    return layouts.size();
}

inline WebGPU::Metal::BindGroupLayout& bindGroupLayoutRefAt(const BindGroupLayoutRefVector& layouts, size_t index)
{
    return layouts[index].get();
}

inline bool areDevicesEqual(const WebGPU::Metal::Device& a, const WebGPU::Metal::Device& b)
{
    return &a == &b;
}

using DynamicOffsetVector = Vector<uint32_t, 16>;
inline size_t dynamicOffsetCount(const DynamicOffsetVector& v) { return v.size(); }
inline uint32_t dynamicOffsetAt(const DynamicOffsetVector& v, size_t i) { return v[i]; }

using UInt64Vector = Vector<uint64_t>;
inline size_t uint64VectorCount(const UInt64Vector& v) { return v.size(); }
inline uint64_t uint64VectorAt(const UInt64Vector& v, size_t i) { return v[i]; }

inline size_t stringRawByteCount(const String& s)
{
    return s.is8Bit() ? s.length() : static_cast<size_t>(s.length()) * 2;
}

inline uint8_t stringRawByteAt(const String& s, size_t byteIndex)
{
    if (s.is8Bit())
        return byteCast<uint8_t>(s.span8())[byteIndex];
    return asBytes(s.span16())[byteIndex];
}

inline void copyStringRawBytes(const String& s, std::span<uint8_t> dst NOESCAPE_FOR_SWIFT)
{
    if (s.is8Bit())
        memcpySpan(dst, byteCast<uint8_t>(s.span8()));
    else
        memcpySpan(dst, asBytes(s.span16()));
}

inline bool stringEqualsRawBytes(const String& s, std::span<const uint8_t> bytes NOESCAPE_FOR_SWIFT)
{
    if (s.is8Bit())
        return std::ranges::equal(byteCast<uint8_t>(s.span8()), bytes);
    return std::ranges::equal(asBytes(s.span16()), bytes);
}

struct RenderPassColorAttachmentInfo {
    bool present { false };
    uint8_t formatRawValue { 0 };
    uint32_t sampleCount { 0 };
} SWIFT_SELF_CONTAINED;

using RenderPassColorAttachmentVector = Vector<RenderPassColorAttachmentInfo>;
inline size_t colorAttachmentCount(const RenderPassColorAttachmentVector& v) { return v.size(); }
inline RenderPassColorAttachmentInfo colorAttachmentAt(const RenderPassColorAttachmentVector& v, size_t i) { return v[i]; }

inline bool isValidToUseWithTextureViewCommandEncoder(const WebGPU::Metal::TextureView& texture, const WebGPU::Metal::CommandEncoder& commandEncoder)
{
    return WebGPU::Metal::isValidToUseWith(texture, commandEncoder);
}

inline bool isValidToUseWithQuerySetCommandEncoder(const WebGPU::Metal::QuerySet& querySet, const WebGPU::Metal::CommandEncoder& commandEncoder)
{
    return WebGPU::Metal::isValidToUseWith(querySet, commandEncoder);
}

inline bool isValidToUseWithBufferCommandEncoder(const WebGPU::Metal::Buffer& buffer, const WebGPU::Metal::CommandEncoder& commandEncoder)
{
    return WebGPU::Metal::isValidToUseWith(buffer, commandEncoder);
}

inline bool isValidToUseWithTextureCommandEncoder(const WebGPU::Metal::Texture& texture, const WebGPU::Metal::CommandEncoder& commandEncoder)
{
    return WebGPU::Metal::isValidToUseWith(texture, commandEncoder);
}

inline bool isValidToUseWith(const WebGPU::Metal::TextureOrTextureView& texture, const WebGPU::Metal::CommandEncoder& commandEncoder)
{
    return WebGPU::Metal::isValidToUseWith(texture, commandEncoder);
}

// FIXME: rdar://138415945
inline bool areBuffersEqual(const WebGPU::Metal::Buffer& a, const WebGPU::Metal::Buffer& b)
{
    return &a == &b;
}

inline NSString * convertWTFStringToNSString(const String& input)
{
    return nsStringNilIfEmpty(input).autorelease();
}

inline ThreadSafeWeakPtr<WebGPU::Metal::CommandBuffer> commandBufferThreadSafeWeakPtr(const WebGPU::Metal::CommandBuffer* input)
{
    return ThreadSafeWeakPtr(input);
}

}
