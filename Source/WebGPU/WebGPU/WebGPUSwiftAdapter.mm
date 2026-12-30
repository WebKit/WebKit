/*
 * Copyright (c) 2026 Apple Inc. All rights reserved.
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
 * PURPOSE ARE DISCLAIMED.  IN NO EVENT SHALL APPLE INC. OR ITS CONTRIBUTORS
 * BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR
 * CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF
 * SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
 * INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN
 * CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE)
 * ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF
 * THE POSSIBILITY OF SUCH DAMAGE.
 */

#import "config.h"
#import "WebGPUSwiftAdapter.h"

#if ENABLE(WEBGPU_SWIFT)

#import "WebGPUSwiftCAPI.h"
#import <CoreVideo/CVPixelBuffer.h>
#import <CoreVideo/CVPixelBufferIOSurface.h>
#import <IOSurface/IOSurfaceRef.h>
#import <algorithm>
#import <array>
#import <bit>
#import <wtf/Borrow.h>
#import <wtf/CompletionHandler.h>
#import <wtf/HashMap.h>
#import <wtf/Lock.h>
#import <wtf/NeverDestroyed.h>
#import <wtf/StdLibExtras.h>
#import <wtf/TZoneMallocInlines.h>
#import <wtf/text/StringView.h>

namespace WebGPU::SwiftAdapter {

// Compile-time verification that WebGPUCpp.h enum raw values match Source/WebGPU/WebGPU/Swift/SwiftWebGPUEnums.swift 1-to-1.
#define ASSERT_WEBGPU_ENUM_VALUE(cppVal, expectedRaw) \
    static_assert(static_cast<uint8_t>(cppVal) == (expectedRaw), #cppVal " raw value diverged from SwiftWebGPUEnums.swift")

ASSERT_WEBGPU_ENUM_VALUE(AddressMode::ClampToEdge, 0);
ASSERT_WEBGPU_ENUM_VALUE(AddressMode::MirrorRepeat, 2);
ASSERT_WEBGPU_ENUM_VALUE(BlendFactor::Zero, 0);
ASSERT_WEBGPU_ENUM_VALUE(BlendFactor::OneMinusSrc1Alpha, 16);
ASSERT_WEBGPU_ENUM_VALUE(BlendOperation::Add, 0);
ASSERT_WEBGPU_ENUM_VALUE(BlendOperation::Max, 4);
ASSERT_WEBGPU_ENUM_VALUE(BufferBindingType::Uniform, 0);
ASSERT_WEBGPU_ENUM_VALUE(BufferBindingType::ReadOnlyStorage, 2);
ASSERT_WEBGPU_ENUM_VALUE(CanvasAlphaMode::Opaque, 0);
ASSERT_WEBGPU_ENUM_VALUE(CanvasAlphaMode::Premultiplied, 1);
ASSERT_WEBGPU_ENUM_VALUE(CanvasToneMappingMode::Standard, 0);
ASSERT_WEBGPU_ENUM_VALUE(CanvasToneMappingMode::Extended, 1);
ASSERT_WEBGPU_ENUM_VALUE(CompareFunction::Never, 0);
ASSERT_WEBGPU_ENUM_VALUE(CompareFunction::Always, 7);
ASSERT_WEBGPU_ENUM_VALUE(CompilationMessageType::Error, 0);
ASSERT_WEBGPU_ENUM_VALUE(CompilationMessageType::Info, 2);
ASSERT_WEBGPU_ENUM_VALUE(ComponentSwizzle::Zero, 0);
ASSERT_WEBGPU_ENUM_VALUE(ComponentSwizzle::A, 5);
ASSERT_WEBGPU_ENUM_VALUE(CullMode::None, 0);
ASSERT_WEBGPU_ENUM_VALUE(CullMode::Back, 2);
ASSERT_WEBGPU_ENUM_VALUE(DeviceLostReason::Destroyed, 0);
ASSERT_WEBGPU_ENUM_VALUE(DeviceLostReason::Unknown, 1);
ASSERT_WEBGPU_ENUM_VALUE(ErrorFilter::OutOfMemory, 0);
ASSERT_WEBGPU_ENUM_VALUE(ErrorFilter::Internal, 2);
ASSERT_WEBGPU_ENUM_VALUE(ErrorType::Validation, 0);
ASSERT_WEBGPU_ENUM_VALUE(ErrorType::Internal, 2);
ASSERT_WEBGPU_ENUM_VALUE(FeatureName::DepthClipControl, 0);
ASSERT_WEBGPU_ENUM_VALUE(FeatureName::TextureComponentSwizzle, 23);
ASSERT_WEBGPU_ENUM_VALUE(FilterMode::Nearest, 0);
ASSERT_WEBGPU_ENUM_VALUE(FilterMode::Linear, 1);
ASSERT_WEBGPU_ENUM_VALUE(FrontFace::CCW, 0);
ASSERT_WEBGPU_ENUM_VALUE(FrontFace::CW, 1);
ASSERT_WEBGPU_ENUM_VALUE(IndexFormat::Uint16, 0);
ASSERT_WEBGPU_ENUM_VALUE(IndexFormat::Uint32, 1);
ASSERT_WEBGPU_ENUM_VALUE(LoadOp::Load, 0);
ASSERT_WEBGPU_ENUM_VALUE(LoadOp::Clear, 1);
ASSERT_WEBGPU_ENUM_VALUE(BufferMapState::Unmapped, 0);
ASSERT_WEBGPU_ENUM_VALUE(BufferMapState::Mapped, 2);
ASSERT_WEBGPU_ENUM_VALUE(MipmapFilterMode::Nearest, 0);
ASSERT_WEBGPU_ENUM_VALUE(MipmapFilterMode::Linear, 1);
ASSERT_WEBGPU_ENUM_VALUE(PipelineErrorReason::Validation, 0);
ASSERT_WEBGPU_ENUM_VALUE(PipelineErrorReason::Internal, 1);
ASSERT_WEBGPU_ENUM_VALUE(PowerPreference::LowPower, 0);
ASSERT_WEBGPU_ENUM_VALUE(PowerPreference::HighPerformance, 1);
ASSERT_WEBGPU_ENUM_VALUE(PredefinedColorSpace::SRGB, 0);
ASSERT_WEBGPU_ENUM_VALUE(PredefinedColorSpace::DisplayP3Linear, 3);
ASSERT_WEBGPU_ENUM_VALUE(PrimitiveTopology::PointList, 0);
ASSERT_WEBGPU_ENUM_VALUE(PrimitiveTopology::TriangleStrip, 4);
ASSERT_WEBGPU_ENUM_VALUE(QueryType::Occlusion, 0);
ASSERT_WEBGPU_ENUM_VALUE(QueryType::Timestamp, 1);
ASSERT_WEBGPU_ENUM_VALUE(SamplerBindingType::Filtering, 0);
ASSERT_WEBGPU_ENUM_VALUE(SamplerBindingType::Comparison, 2);
ASSERT_WEBGPU_ENUM_VALUE(StencilOperation::Keep, 0);
ASSERT_WEBGPU_ENUM_VALUE(StencilOperation::DecrementWrap, 7);
ASSERT_WEBGPU_ENUM_VALUE(StorageTextureAccess::WriteOnly, 0);
ASSERT_WEBGPU_ENUM_VALUE(StorageTextureAccess::ReadWrite, 2);
ASSERT_WEBGPU_ENUM_VALUE(StoreOp::Store, 0);
ASSERT_WEBGPU_ENUM_VALUE(StoreOp::Discard, 1);
ASSERT_WEBGPU_ENUM_VALUE(TextureAspect::All, 0);
ASSERT_WEBGPU_ENUM_VALUE(TextureAspect::DepthOnly, 2);
ASSERT_WEBGPU_ENUM_VALUE(TextureDimension::_1d, 0);
ASSERT_WEBGPU_ENUM_VALUE(TextureDimension::_3d, 2);
ASSERT_WEBGPU_ENUM_VALUE(TextureFormat::R8unorm, 0);
ASSERT_WEBGPU_ENUM_VALUE(TextureFormat::Rgba8unorm, 21);
ASSERT_WEBGPU_ENUM_VALUE(TextureFormat::Bgra8unorm, 26);
ASSERT_WEBGPU_ENUM_VALUE(TextureFormat::Depth32floatStencil8, 48);
ASSERT_WEBGPU_ENUM_VALUE(TextureFormat::Astc12x12UnormSRGB, 100);
ASSERT_WEBGPU_ENUM_VALUE(TextureSampleType::Float, 0);
ASSERT_WEBGPU_ENUM_VALUE(TextureSampleType::Uint, 4);
ASSERT_WEBGPU_ENUM_VALUE(TextureViewDimension::_1d, 0);
ASSERT_WEBGPU_ENUM_VALUE(TextureViewDimension::_3d, 5);
ASSERT_WEBGPU_ENUM_VALUE(VertexFormat::Uint8, 0);
ASSERT_WEBGPU_ENUM_VALUE(VertexFormat::Unorm8x4Bgra, 41);
ASSERT_WEBGPU_ENUM_VALUE(VertexStepMode::Vertex, 0);
ASSERT_WEBGPU_ENUM_VALUE(VertexStepMode::Instance, 1);
ASSERT_WEBGPU_ENUM_VALUE(DispatchEventsResult::NotNeeded, 0);
ASSERT_WEBGPU_ENUM_VALUE(DispatchEventsResult::Failed, 3);
#undef ASSERT_WEBGPU_ENUM_VALUE

// MARK: - RAII Handle, Binary Codec, and Thread-Safe Callback Registries

static WGPUSwiftHandle createSwiftBytesHandle(std::span<const uint8_t> raw)
{
    WGPUSwiftHandle handle = wgpuSwiftBytesCreate(static_cast<uint64_t>(raw.size()));
    size_t offset = 0;
    while (offset < raw.size()) {
        size_t chunk = std::min<size_t>(64, raw.size() - offset);
        std::array<uint64_t, 8> words { };
        memcpySpan(asMutableByteSpan(std::span { words }).first(chunk), raw.subspan(offset, chunk));
        wgpuSwiftBytesAppend8Words(handle, words[0], words[1], words[2], words[3], words[4], words[5], words[6], words[7], static_cast<uint32_t>(chunk));
        offset += chunk;
    }
    return handle;
}

class ScopedWGPUSwiftHandle {
public:
    ScopedWGPUSwiftHandle() = default;
    explicit ScopedWGPUSwiftHandle(WGPUSwiftHandle handle)
        : m_handle(handle)
    {
    }
    ScopedWGPUSwiftHandle(ScopedWGPUSwiftHandle&& other)
        : m_handle(std::exchange(other.m_handle, 0))
    {
    }
    ScopedWGPUSwiftHandle& operator=(ScopedWGPUSwiftHandle&& other)
    {
        if (this != &other) {
            reset();
            m_handle = std::exchange(other.m_handle, 0);
        }
        return *this;
    }
    ScopedWGPUSwiftHandle(const ScopedWGPUSwiftHandle&) = delete;
    ScopedWGPUSwiftHandle& operator=(const ScopedWGPUSwiftHandle&) = delete;
    ~ScopedWGPUSwiftHandle() { reset(); }

    void reset(WGPUSwiftHandle next = 0)
    {
        if (m_handle)
            wgpuSwiftReleaseHandle(m_handle);
        m_handle = next;
    }

    WGPUSwiftHandle get() const { return m_handle; }
    explicit operator bool() const { return static_cast<bool>(m_handle); }

    Vector<uint8_t> copyBytes() const
    {
        if (!m_handle)
            return { };
        uint64_t len = wgpuSwiftBytesLength(m_handle);
        if (!len)
            return { };
        Vector<uint8_t> out(static_cast<size_t>(len));
        auto outSpan = out.mutableSpan();
        for (uint64_t offset = 0; offset < len; offset += 8) {
            uint64_t word = wgpuSwiftBytesReadWord(m_handle, offset);
            size_t chunk = static_cast<size_t>(std::min<uint64_t>(8, len - offset));
            memcpySpan(outSpan.subspan(static_cast<size_t>(offset), chunk), asByteSpan(word).first(chunk));
        }
        return out;
    }

    String copyString() const
    {
        auto bytes = copyBytes();
        if (bytes.isEmpty())
            return emptyString();
        return String::fromUTF8(byteCast<char8_t>(bytes.span()));
    }

private:
    WGPUSwiftHandle m_handle { 0 };
};

static ScopedWGPUSwiftHandle makeStringHandle(const String& s)
{
    if (s.isEmpty())
        return { };
    auto bytes = utf8Bytes(StringView { s });
    if (bytes.isEmpty())
        return { };
    return ScopedWGPUSwiftHandle { createSwiftBytesHandle(bytes.span()) };
}

static ScopedWGPUSwiftHandle makeBytesHandle(std::span<const uint8_t> bytes)
{
    if (bytes.empty())
        return { };
    return ScopedWGPUSwiftHandle { createSwiftBytesHandle(bytes) };
}

static ScopedWGPUSwiftHandle makeDynamicOffsetsHandle(std::optional<std::span<const uint32_t>> offsets)
{
    if (!offsets || offsets->empty())
        return { };
    return ScopedWGPUSwiftHandle { createSwiftBytesHandle(asBytes(*offsets)) };
}

static ScopedWGPUSwiftHandle makeIOSurfaceHandle(IOSurfaceRef surface)
{
    if (!surface)
        return { };
    return ScopedWGPUSwiftHandle { wgpuSwiftBoxCocoaObject(0, surface) };
}

class ByteWriter {
public:
    explicit ByteWriter(size_t capacity = 256)
    {
        m_bytes.reserveInitialCapacity(capacity);
    }

    void writeU8(uint8_t v) { m_bytes.append(v); }
    void writeBool(bool v) { m_bytes.append(v ? 1 : 0); }

    void writeU32(uint32_t v)
    {
        m_bytes.append(static_cast<uint8_t>(v & 0xFF));
        m_bytes.append(static_cast<uint8_t>((v >> 8) & 0xFF));
        m_bytes.append(static_cast<uint8_t>((v >> 16) & 0xFF));
        m_bytes.append(static_cast<uint8_t>((v >> 24) & 0xFF));
    }

    void writeI32(int32_t v) { writeU32(std::bit_cast<uint32_t>(v)); }

    void writeU64(uint64_t v)
    {
        writeU32(static_cast<uint32_t>(v & 0xFFFFFFFFu));
        writeU32(static_cast<uint32_t>(v >> 32));
    }

    void writeF32(float v) { writeU32(std::bit_cast<uint32_t>(v)); }
    void writeF64(double v) { writeU64(std::bit_cast<uint64_t>(v)); }

    void writeString(const String& s)
    {
        if (s.isEmpty()) {
            writeU32(0);
            return;
        }
        auto result = tryGetUTF8([&](std::span<const char8_t> utf8) -> bool {
            auto bytes = byteCast<uint8_t>(utf8);
            writeU32(static_cast<uint32_t>(bytes.size()));
            m_bytes.append(bytes);
            return true;
        }, StringView { s });
        if (!result)
            writeU32(0);
    }

    void writeOptionalString(const String& s)
    {
        writeBool(!s.isNull());
        writeString(s.isNull() ? emptyString() : s);
    }

    void writeLimits(const Limits& limits)
    {
        writeU32(limits.maxTextureDimension1D);
        writeU32(limits.maxTextureDimension2D);
        writeU32(limits.maxTextureDimension3D);
        writeU32(limits.maxTextureArrayLayers);
        writeU32(limits.maxBindGroups);
        writeU32(limits.maxBindGroupsPlusVertexBuffers);
        writeU32(limits.maxBindingsPerBindGroup);
        writeU32(limits.maxDynamicUniformBuffersPerPipelineLayout);
        writeU32(limits.maxDynamicStorageBuffersPerPipelineLayout);
        writeU32(limits.maxSampledTexturesPerShaderStage);
        writeU32(limits.maxSamplersPerShaderStage);
        writeU32(limits.maxStorageBuffersPerShaderStage);
        writeU32(limits.maxStorageTexturesPerShaderStage);
        writeU32(limits.maxUniformBuffersPerShaderStage);
        writeU64(limits.maxUniformBufferBindingSize);
        writeU64(limits.maxStorageBufferBindingSize);
        writeU32(limits.minUniformBufferOffsetAlignment);
        writeU32(limits.minStorageBufferOffsetAlignment);
        writeU32(limits.maxVertexBuffers);
        writeU64(limits.maxBufferSize);
        writeU32(limits.maxVertexAttributes);
        writeU32(limits.maxVertexBufferArrayStride);
        writeU32(limits.maxInterStageShaderVariables);
        writeU32(limits.maxColorAttachments);
        writeU32(limits.maxColorAttachmentBytesPerSample);
        writeU32(limits.maxComputeWorkgroupStorageSize);
        writeU32(limits.maxComputeInvocationsPerWorkgroup);
        writeU32(limits.maxComputeWorkgroupSizeX);
        writeU32(limits.maxComputeWorkgroupSizeY);
        writeU32(limits.maxComputeWorkgroupSizeZ);
        writeU32(limits.maxComputeWorkgroupsPerDimension);
        writeU32(limits.maxStorageBuffersInFragmentStage);
        writeU32(limits.maxStorageTexturesInFragmentStage);
        writeU32(limits.maxStorageBuffersInVertexStage);
        writeU32(limits.maxStorageTexturesInVertexStage);
        writeU32(limits.maxImmediateSize);
    }

    void writeConstants(std::span<const ConstantEntry> constants)
    {
        writeU32(static_cast<uint32_t>(constants.size()));
        for (const auto& c : constants) {
            writeString(c.key);
            writeF64(c.value);
        }
    }

    ScopedWGPUSwiftHandle toHandle() const
    {
        return ScopedWGPUSwiftHandle { createSwiftBytesHandle(m_bytes.span()) };
    }

private:
    Vector<uint8_t> m_bytes;
};

class ByteReader {
public:
    explicit ByteReader(std::span<const uint8_t> bytes)
        : m_bytes(bytes)
    {
    }

    uint8_t readU8()
    {
        if (m_offset >= m_bytes.size())
            return 0;
        return m_bytes[m_offset++];
    }

    bool readBool() { return static_cast<bool>(readU8()); }

    uint32_t readU32()
    {
        if (m_offset + 4 > m_bytes.size())
            return 0;
        uint32_t v = static_cast<uint32_t>(m_bytes[m_offset])
            | (static_cast<uint32_t>(m_bytes[m_offset + 1]) << 8)
            | (static_cast<uint32_t>(m_bytes[m_offset + 2]) << 16)
            | (static_cast<uint32_t>(m_bytes[m_offset + 3]) << 24);
        m_offset += 4;
        return v;
    }

    uint64_t readU64()
    {
        uint64_t lo = readU32();
        uint64_t hi = readU32();
        return lo | (hi << 32);
    }

    String readString()
    {
        uint32_t len = readU32();
        if (!len || m_offset + len > m_bytes.size())
            return emptyString();
        auto slice = m_bytes.subspan(m_offset, len);
        m_offset += len;
        return String::fromUTF8(byteCast<char8_t>(slice));
    }

    Limits readLimits()
    {
        Limits limits;
        limits.maxTextureDimension1D = readU32();
        limits.maxTextureDimension2D = readU32();
        limits.maxTextureDimension3D = readU32();
        limits.maxTextureArrayLayers = readU32();
        limits.maxBindGroups = readU32();
        limits.maxBindGroupsPlusVertexBuffers = readU32();
        limits.maxBindingsPerBindGroup = readU32();
        limits.maxDynamicUniformBuffersPerPipelineLayout = readU32();
        limits.maxDynamicStorageBuffersPerPipelineLayout = readU32();
        limits.maxSampledTexturesPerShaderStage = readU32();
        limits.maxSamplersPerShaderStage = readU32();
        limits.maxStorageBuffersPerShaderStage = readU32();
        limits.maxStorageTexturesPerShaderStage = readU32();
        limits.maxUniformBuffersPerShaderStage = readU32();
        limits.maxUniformBufferBindingSize = readU64();
        limits.maxStorageBufferBindingSize = readU64();
        limits.minUniformBufferOffsetAlignment = readU32();
        limits.minStorageBufferOffsetAlignment = readU32();
        limits.maxVertexBuffers = readU32();
        limits.maxBufferSize = readU64();
        limits.maxVertexAttributes = readU32();
        limits.maxVertexBufferArrayStride = readU32();
        limits.maxInterStageShaderVariables = readU32();
        limits.maxColorAttachments = readU32();
        limits.maxColorAttachmentBytesPerSample = readU32();
        limits.maxComputeWorkgroupStorageSize = readU32();
        limits.maxComputeInvocationsPerWorkgroup = readU32();
        limits.maxComputeWorkgroupSizeX = readU32();
        limits.maxComputeWorkgroupSizeY = readU32();
        limits.maxComputeWorkgroupSizeZ = readU32();
        limits.maxComputeWorkgroupsPerDimension = readU32();
        limits.maxStorageBuffersInFragmentStage = readU32();
        limits.maxStorageTexturesInFragmentStage = readU32();
        limits.maxStorageBuffersInVertexStage = readU32();
        limits.maxStorageTexturesInVertexStage = readU32();
        limits.maxImmediateSize = readU32();
        return limits;
    }

private:
    std::span<const uint8_t> m_bytes;
    size_t m_offset { 0 };
};

template<typename Fn>
class OneShotCallbackTable {
public:
    uint64_t insert(Fn&& fn)
    {
        Locker locker { m_lock };
        uint64_t id = ++m_nextID;
        if (!id)
            id = ++m_nextID;
        m_callbacks.add(id, WTF::move(fn));
        return id;
    }

    std::optional<Fn> take(uint64_t id)
    {
        Locker locker { m_lock };
        auto it = m_callbacks.find(id);
        if (it == m_callbacks.end())
            return std::nullopt;
        auto fn = WTF::move(it->value);
        m_callbacks.remove(it);
        return fn;
    }

private:
    Lock m_lock;
    uint64_t m_nextID { 0 };
    HashMap<uint64_t, Fn> m_callbacks;
};

template<typename Fn>
class PersistentCallbackTable {
public:
    uint64_t insert(Fn&& fn)
    {
        Locker locker { m_lock };
        uint64_t id = ++m_nextID;
        if (!id)
            id = ++m_nextID;
        m_callbacks.add(id, std::make_shared<Fn>(WTF::move(fn)));
        return id;
    }

    std::shared_ptr<Fn> get(uint64_t id)
    {
        Locker locker { m_lock };
        return m_callbacks.get(id);
    }

    void remove(uint64_t id)
    {
        if (!id)
            return;
        Locker locker { m_lock };
        m_callbacks.remove(id);
    }

private:
    Lock m_lock;
    uint64_t m_nextID { 0 };
    HashMap<uint64_t, std::shared_ptr<Fn>> m_callbacks;
};

static auto& voidCallbacks()
{
    static NeverDestroyed<OneShotCallbackTable<CompletionHandler<void()>>> table;
    return table.get();
}

static auto& boolCallbacks()
{
    static NeverDestroyed<OneShotCallbackTable<CompletionHandler<void(bool)>>> table;
    return table.get();
}

static auto& handleCallbacks()
{
    static NeverDestroyed<OneShotCallbackTable<CompletionHandler<void(WGPUSwiftHandle)>>> table;
    return table.get();
}

static auto& deviceCallbacks()
{
    static NeverDestroyed<OneShotCallbackTable<CompletionHandler<void(WGPUSwiftHandle, WGPUSwiftHandle)>>> table;
    return table.get();
}

static auto& pipelineCallbacks()
{
    static NeverDestroyed<OneShotCallbackTable<CompletionHandler<void(WGPUSwiftHandle, uint8_t, WGPUSwiftHandle)>>> table;
    return table.get();
}

static auto& popErrorScopeCallbacks()
{
    static NeverDestroyed<OneShotCallbackTable<CompletionHandler<void(bool, bool, uint8_t, WGPUSwiftHandle)>>> table;
    return table.get();
}

static auto& deviceLostCallbacks()
{
    static NeverDestroyed<OneShotCallbackTable<CompletionHandler<void(uint8_t, WGPUSwiftHandle)>>> table;
    return table.get();
}

static auto& uncapturedErrorCallbacks()
{
    static NeverDestroyed<PersistentCallbackTable<Function<void(Error&&)>>> table;
    return table.get();
}

static auto& scheduleWorkCallbacks()
{
    static NeverDestroyed<PersistentCallbackTable<Function<void(Function<void()>&&)>>> table;
    return table.get();
}

static void invokeVoidCallback(uint64_t ctx)
{
    if (auto cb = voidCallbacks().take(ctx))
        (*cb)();
}

static void invokeBoolCallback(uint64_t ctx, bool success)
{
    if (auto cb = boolCallbacks().take(ctx))
        (*cb)(success);
}

static void invokeHandleCallback(uint64_t ctx, WGPUSwiftHandle handle)
{
    if (auto cb = handleCallbacks().take(ctx))
        (*cb)(handle);
    else if (handle)
        wgpuSwiftReleaseHandle(handle);
}

static void invokeDeviceCallback(uint64_t ctx, WGPUSwiftHandle devHandle, WGPUSwiftHandle errHandle)
{
    if (auto cb = deviceCallbacks().take(ctx))
        (*cb)(devHandle, errHandle);
    else {
        if (devHandle)
            wgpuSwiftReleaseHandle(devHandle);
        if (errHandle)
            wgpuSwiftReleaseHandle(errHandle);
    }
}

static void invokePipelineCallback(uint64_t ctx, WGPUSwiftHandle pHandle, uint8_t reasonRaw, WGPUSwiftHandle errHandle)
{
    if (auto cb = pipelineCallbacks().take(ctx))
        (*cb)(pHandle, reasonRaw, errHandle);
    else {
        if (pHandle)
            wgpuSwiftReleaseHandle(pHandle);
        if (errHandle)
            wgpuSwiftReleaseHandle(errHandle);
    }
}

static void invokePopErrorScopeCallback(uint64_t ctx, bool ok, bool hasError, uint8_t typeRaw, WGPUSwiftHandle msgHandle)
{
    if (auto cb = popErrorScopeCallbacks().take(ctx))
        (*cb)(ok, hasError, typeRaw, msgHandle);
    else if (msgHandle)
        wgpuSwiftReleaseHandle(msgHandle);
}

static void invokeDeviceLostCallback(uint64_t ctx, uint8_t reasonRaw, WGPUSwiftHandle msgHandle)
{
    if (auto cb = deviceLostCallbacks().take(ctx))
        (*cb)(reasonRaw, msgHandle);
    else if (msgHandle)
        wgpuSwiftReleaseHandle(msgHandle);
}

static void invokeUncapturedErrorCallback(uint64_t ctx, uint8_t typeRaw, WGPUSwiftHandle msgHandle)
{
    ScopedWGPUSwiftHandle scopedMsg { msgHandle };
    if (auto cb = uncapturedErrorCallbacks().get(ctx))
        (*cb)(Error { static_cast<ErrorType>(typeRaw), scopedMsg.copyString() });
}

class WorkHandleGuard {
public:
    explicit WorkHandleGuard(WGPUSwiftHandle handle)
        : m_handle(handle)
    {
    }
    WorkHandleGuard(WorkHandleGuard&& other)
        : m_handle(std::exchange(other.m_handle, 0))
    {
    }
    WorkHandleGuard(const WorkHandleGuard&) = delete;
    WorkHandleGuard& operator=(const WorkHandleGuard&) = delete;
    ~WorkHandleGuard()
    {
        if (m_handle)
            wgpuSwiftReleaseHandle(m_handle);
    }

    void run()
    {
        if (WGPUSwiftHandle h = std::exchange(m_handle, 0))
            wgpuSwiftRunWorkItem(h);
    }

private:
    WGPUSwiftHandle m_handle { 0 };
};

static void invokeScheduleWorkCallback(uint64_t ctx, WGPUSwiftHandle workHandle)
{
    if (auto cb = scheduleWorkCallbacks().get(ctx)) {
        auto guard = std::make_shared<WorkHandleGuard>(workHandle);
        (*cb)([guard = WTF::move(guard)] {
            guard->run();
        });
    } else
        wgpuSwiftRunWorkItem(workHandle);
}

static Limits readLimitsFromHandle(WGPUSwiftHandle handle)
{
    ScopedWGPUSwiftHandle scoped { handle };
    auto bytes = scoped.copyBytes();
    if (bytes.isEmpty())
        return { };
    ByteReader reader { bytes.span() };
    return reader.readLimits();
}

static Vector<FeatureName> readFeaturesFromHandle(WGPUSwiftHandle handle)
{
    ScopedWGPUSwiftHandle scoped { handle };
    auto bytes = scoped.copyBytes();
    Vector<FeatureName> out;
    out.reserveInitialCapacity(bytes.size());
    for (uint8_t raw : bytes.span())
        out.append(static_cast<FeatureName>(raw));
    return out;
}

template<typename Target, typename Base>
static Target& checkedSwiftAdapter(Base& base)
{
    RELEASE_ASSERT(base.isSwiftBackend());
    return static_cast<Target&>(base);
}

template<typename Target, typename Base>
static Target* checkedSwiftAdapter(Base* base)
{
    if (!base)
        return nullptr;
    RELEASE_ASSERT(base->isSwiftBackend());
    return static_cast<Target*>(base);
}

// MARK: - Adapter Classes (Zero @objc / Zero NSObject / Pure @c Handles)

class SwiftInstanceAdapter;
class SwiftAdapterAdapter;
class SwiftDeviceAdapter;
class SwiftQueueAdapter;
class SwiftBufferAdapter;
class SwiftTextureAdapter;
class SwiftTextureViewAdapter;
class SwiftExternalTextureAdapter;
class SwiftSamplerAdapter;
class SwiftQuerySetAdapter;
class SwiftBindGroupLayoutAdapter;
class SwiftPipelineLayoutAdapter;
class SwiftBindGroupAdapter;
class SwiftShaderModuleAdapter;
class SwiftComputePipelineAdapter;
class SwiftRenderPipelineAdapter;
class SwiftCommandBufferAdapter;
class SwiftCommandEncoderAdapter;
class SwiftComputePassEncoderAdapter;
class SwiftRenderPassEncoderAdapter;
class SwiftRenderBundleAdapter;
class SwiftRenderBundleEncoderAdapter;
class SwiftPresentationContextAdapter;
class SwiftXRBindingAdapter;
class SwiftXRProjectionLayerAdapter;
class SwiftXRSubImageAdapter;
class SwiftXRViewAdapter;

class SwiftSamplerAdapter final : public Sampler {
public:
    static Ref<SwiftSamplerAdapter> create(WGPUSwiftHandle handle) { return adoptRef(*new SwiftSamplerAdapter(handle)); }
    WGPUSwiftHandle handle() const { return m_handle.get(); }
    void setLabel(String&& label) final { wgpuSwiftSetLabel(m_handle.get(), makeStringHandle(label).get()); }
    bool isValid() const final { return wgpuSwiftIsValid(m_handle.get()); }
    bool isSwiftBackend() const final { return true; }
private:
    explicit SwiftSamplerAdapter(WGPUSwiftHandle handle)
        : m_handle(handle)
    { }
    ScopedWGPUSwiftHandle m_handle;
};

class SwiftQuerySetAdapter final : public QuerySet {
public:
    static Ref<SwiftQuerySetAdapter> create(WGPUSwiftHandle handle) { return adoptRef(*new SwiftQuerySetAdapter(handle)); }
    WGPUSwiftHandle handle() const { return m_handle.get(); }
    void destroy() final { wgpuSwiftQuerySetDestroy(m_handle.get()); }
    uint32_t count() const final { return wgpuSwiftQuerySetCount(m_handle.get()); }
    std::optional<QueryType> type() const final
    {
        return wgpuSwiftQuerySetHasType(m_handle.get())
            ? std::optional { static_cast<QueryType>(wgpuSwiftQuerySetType(m_handle.get())) }
            : std::nullopt;
    }
    void setLabel(String&& label) final { wgpuSwiftSetLabel(m_handle.get(), makeStringHandle(label).get()); }
    bool isValid() const final { return wgpuSwiftIsValid(m_handle.get()); }
    bool isSwiftBackend() const final { return true; }
private:
    explicit SwiftQuerySetAdapter(WGPUSwiftHandle handle)
        : m_handle(handle)
    { }
    ScopedWGPUSwiftHandle m_handle;
};

class SwiftExternalTextureAdapter final : public ExternalTexture {
public:
    static Ref<SwiftExternalTextureAdapter> create(WGPUSwiftHandle handle) { return adoptRef(*new SwiftExternalTextureAdapter(handle)); }
    WGPUSwiftHandle handle() const { return m_handle.get(); }
    void destroy() final { wgpuSwiftExternalTextureDestroy(m_handle.get()); }
    void undestroy() final { wgpuSwiftExternalTextureUndestroy(m_handle.get()); }
    void updateExternalTexture(CVPixelBufferRef pb) final
    {
        IOSurfaceRef surface = pb ? CVPixelBufferGetIOSurface(pb) : nullptr;
        wgpuSwiftExternalTextureUpdate(m_handle.get(), makeIOSurfaceHandle(surface).get());
    }
    void setLabel(String&& label) final { wgpuSwiftSetLabel(m_handle.get(), makeStringHandle(label).get()); }
    bool isValid() const final { return wgpuSwiftIsValid(m_handle.get()); }
    bool isSwiftBackend() const final { return true; }
private:
    explicit SwiftExternalTextureAdapter(WGPUSwiftHandle handle)
        : m_handle(handle)
    { }
    ScopedWGPUSwiftHandle m_handle;
};

class SwiftBindGroupLayoutAdapter final : public BindGroupLayout {
public:
    static Ref<SwiftBindGroupLayoutAdapter> create(WGPUSwiftHandle handle) { return adoptRef(*new SwiftBindGroupLayoutAdapter(handle)); }
    WGPUSwiftHandle handle() const { return m_handle.get(); }
    void setLabel(String&& label) final { wgpuSwiftSetLabel(m_handle.get(), makeStringHandle(label).get()); }
    bool isValid() const final { return wgpuSwiftIsValid(m_handle.get()); }
    bool isSwiftBackend() const final { return true; }
private:
    explicit SwiftBindGroupLayoutAdapter(WGPUSwiftHandle handle)
        : m_handle(handle)
    { }
    ScopedWGPUSwiftHandle m_handle;
};

class SwiftPipelineLayoutAdapter final : public PipelineLayout {
public:
    static Ref<SwiftPipelineLayoutAdapter> create(WGPUSwiftHandle handle) { return adoptRef(*new SwiftPipelineLayoutAdapter(handle)); }
    WGPUSwiftHandle handle() const { return m_handle.get(); }
    void setLabel(String&& label) final { wgpuSwiftSetLabel(m_handle.get(), makeStringHandle(label).get()); }
    bool isValid() const final { return wgpuSwiftIsValid(m_handle.get()); }
    bool isSwiftBackend() const final { return true; }
private:
    explicit SwiftPipelineLayoutAdapter(WGPUSwiftHandle handle)
        : m_handle(handle)
    { }
    ScopedWGPUSwiftHandle m_handle;
};

class SwiftBindGroupAdapter final : public BindGroup {
public:
    static Ref<SwiftBindGroupAdapter> create(WGPUSwiftHandle handle) { return adoptRef(*new SwiftBindGroupAdapter(handle)); }
    WGPUSwiftHandle handle() const { return m_handle.get(); }
    bool updateExternalTextures(ExternalTexture& ext) final
    {
        return wgpuSwiftBindGroupUpdateExternalTextures(m_handle.get(), checkedSwiftAdapter<SwiftExternalTextureAdapter>(ext).handle());
    }
    void setLabel(String&& label) final { wgpuSwiftSetLabel(m_handle.get(), makeStringHandle(label).get()); }
    bool isValid() const final { return wgpuSwiftIsValid(m_handle.get()); }
    bool isSwiftBackend() const final { return true; }
private:
    explicit SwiftBindGroupAdapter(WGPUSwiftHandle handle)
        : m_handle(handle)
    { }
    ScopedWGPUSwiftHandle m_handle;
};

class SwiftCommandBufferAdapter final : public CommandBuffer {
public:
    static Ref<SwiftCommandBufferAdapter> create(WGPUSwiftHandle handle) { return adoptRef(*new SwiftCommandBufferAdapter(handle)); }
    WGPUSwiftHandle handle() const { return m_handle.get(); }
    void setLabel(String&& label) final { wgpuSwiftSetLabel(m_handle.get(), makeStringHandle(label).get()); }
    bool isValid() const final { return wgpuSwiftIsValid(m_handle.get()); }
    bool isSwiftBackend() const final { return true; }
private:
    explicit SwiftCommandBufferAdapter(WGPUSwiftHandle handle)
        : m_handle(handle)
    { }
    ScopedWGPUSwiftHandle m_handle;
};

class SwiftRenderBundleAdapter final : public RenderBundle {
public:
    static Ref<SwiftRenderBundleAdapter> create(WGPUSwiftHandle handle) { return adoptRef(*new SwiftRenderBundleAdapter(handle)); }
    WGPUSwiftHandle handle() const { return m_handle.get(); }
    void setLabel(String&& label) final { wgpuSwiftSetLabel(m_handle.get(), makeStringHandle(label).get()); }
    bool isValid() const final { return wgpuSwiftIsValid(m_handle.get()); }
    bool isSwiftBackend() const final { return true; }
private:
    explicit SwiftRenderBundleAdapter(WGPUSwiftHandle handle)
        : m_handle(handle)
    { }
    ScopedWGPUSwiftHandle m_handle;
};

class SwiftTextureViewAdapter final : public TextureView {
public:
    static Ref<SwiftTextureViewAdapter> create(WGPUSwiftHandle handle) { return adoptRef(*new SwiftTextureViewAdapter(handle)); }
    WGPUSwiftHandle handle() const { return m_handle.get(); }
    void setLabel(String&& label) final { wgpuSwiftSetLabel(m_handle.get(), makeStringHandle(label).get()); }
    bool isValid() const final { return wgpuSwiftIsValid(m_handle.get()); }
    bool isSwiftBackend() const final { return true; }
private:
    explicit SwiftTextureViewAdapter(WGPUSwiftHandle handle)
        : m_handle(handle)
    { }
    ScopedWGPUSwiftHandle m_handle;
};

class SwiftXRViewAdapter final : public XRView {
public:
    static Ref<SwiftXRViewAdapter> create(WGPUSwiftHandle handle) { return adoptRef(*new SwiftXRViewAdapter(handle)); }
    void setLabel(String&& label) final { wgpuSwiftSetLabel(m_handle.get(), makeStringHandle(label).get()); }
    bool isValid() const final { return wgpuSwiftIsValid(m_handle.get()); }
private:
    explicit SwiftXRViewAdapter(WGPUSwiftHandle handle)
        : m_handle(handle)
    { }
    ScopedWGPUSwiftHandle m_handle;
};

class SwiftComputePipelineAdapter final : public ComputePipeline {
public:
    static Ref<SwiftComputePipelineAdapter> create(WGPUSwiftHandle handle) { return adoptRef(*new SwiftComputePipelineAdapter(handle)); }
    WGPUSwiftHandle handle() const { return m_handle.get(); }
    Ref<BindGroupLayout> getBindGroupLayout(uint32_t index) final
    {
        return SwiftBindGroupLayoutAdapter::create(wgpuSwiftComputePipelineGetBindGroupLayout(m_handle.get(), index));
    }
    void setLabel(String&& label) final { wgpuSwiftSetLabel(m_handle.get(), makeStringHandle(label).get()); }
    bool isValid() const final { return wgpuSwiftIsValid(m_handle.get()); }
    bool isSwiftBackend() const final { return true; }
private:
    explicit SwiftComputePipelineAdapter(WGPUSwiftHandle handle)
        : m_handle(handle)
    { }
    ScopedWGPUSwiftHandle m_handle;
};

class SwiftRenderPipelineAdapter final : public RenderPipeline {
public:
    static Ref<SwiftRenderPipelineAdapter> create(WGPUSwiftHandle handle) { return adoptRef(*new SwiftRenderPipelineAdapter(handle)); }
    WGPUSwiftHandle handle() const { return m_handle.get(); }
    Ref<BindGroupLayout> getBindGroupLayout(uint32_t index) final
    {
        return SwiftBindGroupLayoutAdapter::create(wgpuSwiftRenderPipelineGetBindGroupLayout(m_handle.get(), index));
    }
    void setLabel(String&& label) final { wgpuSwiftSetLabel(m_handle.get(), makeStringHandle(label).get()); }
    bool isValid() const final { return wgpuSwiftIsValid(m_handle.get()); }
    bool isSwiftBackend() const final { return true; }
private:
    explicit SwiftRenderPipelineAdapter(WGPUSwiftHandle handle)
        : m_handle(handle)
    { }
    ScopedWGPUSwiftHandle m_handle;
};

class SwiftBufferAdapter final : public Buffer {
public:
    static Ref<SwiftBufferAdapter> create(WGPUSwiftHandle handle, Device& device) { return adoptRef(*new SwiftBufferAdapter(handle, device)); }
    WGPUSwiftHandle handle() const { return m_handle.get(); }

    void mapAsync(OptionSet<MapMode> mode, uint64_t offset, std::optional<uint64_t> size, CompletionHandler<void(bool)>&& callback) final
    {
        uint64_t cbCtx = boolCallbacks().insert(WTF::move(callback));
        wgpuSwiftBufferMapAsync(m_handle.get(), mode.toRaw(), offset, size.has_value(), size.value_or(0), cbCtx, invokeBoolCallback);
    }

    void getMappedRange(uint64_t offset, std::optional<uint64_t> size, NOESCAPE const Function<void(std::span<uint8_t>)>& callback) final
    {
        callback(persistentMappedRange(offset, size));
    }

    std::span<uint8_t> persistentMappedRange(uint64_t offset, std::optional<uint64_t> size) final
    {
        ScopedWGPUSwiftHandle rangeHandle { wgpuSwiftBufferValidateMappedRange(m_handle.get(), offset, size.has_value(), size.value_or(0)) };
        auto rangeBytes = rangeHandle.copyBytes();
        if (rangeBytes.size() < 16)
            return { };
        ByteReader reader { rangeBytes.span() };
        uint64_t loc = reader.readU64();
        uint64_t len = reader.readU64();
        if (!len)
            return { };
        void* contents = wgpuSwiftBufferMappedContents(m_handle.get());
        uint64_t mtlLen = wgpuSwiftBufferMappedLength(m_handle.get());
        if (!contents || loc + len > mtlLen)
            return { };
        return unsafeMakeSpan(static_cast<uint8_t*>(contents), static_cast<size_t>(mtlLen)).subspan(static_cast<size_t>(loc), static_cast<size_t>(len));
    }

    void unmap() final { wgpuSwiftBufferUnmap(m_handle.get()); }
    void destroy() final { wgpuSwiftBufferDestroy(m_handle.get()); }

    std::span<uint8_t> getBufferContents() final
    {
        void* contents = wgpuSwiftBufferMappedContents(m_handle.get());
        uint64_t mtlLen = wgpuSwiftBufferMappedLength(m_handle.get());
        if (!contents || !mtlLen)
            return { };
        return unsafeMakeSpan(static_cast<uint8_t*>(contents), static_cast<size_t>(mtlLen));
    }

    void copyFrom(std::span<const uint8_t> data, size_t offset) final
    {
        auto contents = getBufferContents();
        if (offset > contents.size() || data.size() > contents.size() - offset)
            return;
        if (!data.empty())
            memcpySpan(contents.subspan(offset, data.size()), data);
        wgpuSwiftBufferMarkInitialized(m_handle.get());
    }

    Device& device() const final { return m_device; }
    uint64_t size() const final { return wgpuSwiftBufferSize(m_handle.get()); }
    OptionSet<BufferUsage> usage() const final { return OptionSet<BufferUsage>::fromRaw(wgpuSwiftBufferUsage(m_handle.get())); }
    BufferMapState mapState() const final { return static_cast<BufferMapState>(wgpuSwiftBufferMapState(m_handle.get())); }
    void setLabel(String&& label) final { wgpuSwiftSetLabel(m_handle.get(), makeStringHandle(label).get()); }
    bool isValid() const final { return wgpuSwiftIsValid(m_handle.get()); }
    bool isSwiftBackend() const final { return true; }

private:
    SwiftBufferAdapter(WGPUSwiftHandle handle, Device& device)
        : m_handle(handle)
        , m_device(device)
    { }
    ScopedWGPUSwiftHandle m_handle;
    const Ref<Device> m_device;
};

class SwiftTextureAdapter final : public Texture {
public:
    static Ref<SwiftTextureAdapter> create(WGPUSwiftHandle handle, Device& device) { return adoptRef(*new SwiftTextureAdapter(handle, device)); }
    WGPUSwiftHandle handle() const { return m_handle.get(); }

    Device& device() const final { return m_device; }

    RefPtr<TextureView> createView(const std::optional<TextureViewDescriptor>& descriptor) final
    {
        ByteWriter writer { 64 };
        writer.writeBool(descriptor.has_value());
        writer.writeString(descriptor ? descriptor->label : emptyString());
        writer.writeBool(descriptor && descriptor->format.has_value());
        writer.writeU8(descriptor && descriptor->format ? static_cast<uint8_t>(*descriptor->format) : 0);
        writer.writeBool(descriptor && descriptor->dimension.has_value());
        writer.writeU8(descriptor && descriptor->dimension ? static_cast<uint8_t>(*descriptor->dimension) : 0);
        writer.writeU32(descriptor ? descriptor->baseMipLevel : 0);
        writer.writeBool(descriptor && descriptor->mipLevelCount.has_value());
        writer.writeU32(descriptor && descriptor->mipLevelCount ? *descriptor->mipLevelCount : 0);
        writer.writeU32(descriptor ? descriptor->baseArrayLayer : 0);
        writer.writeBool(descriptor && descriptor->arrayLayerCount.has_value());
        writer.writeU32(descriptor && descriptor->arrayLayerCount ? *descriptor->arrayLayerCount : 0);
        writer.writeU8(descriptor ? static_cast<uint8_t>(descriptor->aspect) : 0);
        writer.writeU8(descriptor ? descriptor->usage.toRaw() : 0);
        writer.writeU8(descriptor ? static_cast<uint8_t>(descriptor->swizzle.r) : static_cast<uint8_t>(ComponentSwizzle::R));
        writer.writeU8(descriptor ? static_cast<uint8_t>(descriptor->swizzle.g) : static_cast<uint8_t>(ComponentSwizzle::G));
        writer.writeU8(descriptor ? static_cast<uint8_t>(descriptor->swizzle.b) : static_cast<uint8_t>(ComponentSwizzle::B));
        writer.writeU8(descriptor ? static_cast<uint8_t>(descriptor->swizzle.a) : static_cast<uint8_t>(ComponentSwizzle::A));
        return SwiftTextureViewAdapter::create(wgpuSwiftTextureCreateView(m_handle.get(), writer.toHandle().get()));
    }

    RefPtr<TextureView> createInvalidView() final { return SwiftTextureViewAdapter::create(wgpuSwiftTextureCreateInvalidView(m_handle.get())); }
    void destroy() final { wgpuSwiftTextureDestroy(m_handle.get()); }
    void undestroy() final { wgpuSwiftTextureUndestroy(m_handle.get()); }
    uint32_t width() const final { return wgpuSwiftTextureWidth(m_handle.get()); }
    uint32_t height() const final { return wgpuSwiftTextureHeight(m_handle.get()); }
    uint32_t depthOrArrayLayers() const final { return wgpuSwiftTextureDepthOrArrayLayers(m_handle.get()); }
    uint32_t mipLevelCount() const final { return wgpuSwiftTextureMipLevelCount(m_handle.get()); }
    uint32_t sampleCount() const final { return wgpuSwiftTextureSampleCount(m_handle.get()); }
    TextureDimension dimension() const final { return static_cast<TextureDimension>(wgpuSwiftTextureDimension(m_handle.get())); }
    std::optional<TextureFormat> optionalFormat() const final
    {
        return wgpuSwiftTextureHasFormat(m_handle.get())
            ? std::optional { static_cast<TextureFormat>(wgpuSwiftTextureFormat(m_handle.get())) }
            : std::nullopt;
    }
    OptionSet<TextureUsage> usage() const final { return OptionSet<TextureUsage>::fromRaw(wgpuSwiftTextureUsage(m_handle.get())); }
    void setLabel(String&& label) final { wgpuSwiftSetLabel(m_handle.get(), makeStringHandle(label).get()); }
    bool isValid() const final { return wgpuSwiftIsValid(m_handle.get()); }
    bool isSwiftBackend() const final { return true; }

private:
    SwiftTextureAdapter(WGPUSwiftHandle handle, Device& device)
        : m_handle(handle)
        , m_device(device)
    { }
    ScopedWGPUSwiftHandle m_handle;
    const Ref<Device> m_device;
};

class SwiftShaderModuleAdapter final : public ShaderModule {
public:
    static Ref<SwiftShaderModuleAdapter> create(WGPUSwiftHandle handle, Device& device) { return adoptRef(*new SwiftShaderModuleAdapter(handle, device)); }
    WGPUSwiftHandle handle() const { return m_handle.get(); }

    void compilationInfo(CompletionHandler<void(CompilationInfo&&)>&& callback) final
    {
        uint64_t cbCtx = handleCallbacks().insert([callback = WTF::move(callback)](WGPUSwiftHandle msgsHandle) mutable {
            ScopedWGPUSwiftHandle scoped { msgsHandle };
            auto bytes = scoped.copyBytes();
            CompilationInfo info;
            if (!bytes.isEmpty()) {
                ByteReader reader { bytes.span() };
                uint32_t count = reader.readU32();
                info.messages.reserveInitialCapacity(count);
                for (uint32_t i = 0; i < count; ++i) {
                    auto msg = reader.readString();
                    auto type = static_cast<CompilationMessageType>(reader.readU8());
                    uint64_t lineNum = reader.readU64();
                    uint64_t linePos = reader.readU64();
                    uint64_t offset = reader.readU64();
                    uint64_t length = reader.readU64();
                    info.messages.append(CompilationMessage {
                        .message = WTF::move(msg),
                        .type = type,
                        .lineNum = lineNum,
                        .linePos = linePos,
                        .offset = offset,
                        .length = length,
                    });
                }
            }
            callback(WTF::move(info));
        });
        wgpuSwiftShaderModuleCompilationInfo(m_handle.get(), cbCtx, invokeHandleCallback);
    }

    Device& device() const final { return m_device; }
    void setLabel(String&& label) final { wgpuSwiftSetLabel(m_handle.get(), makeStringHandle(label).get()); }
    bool isValid() const final { return wgpuSwiftIsValid(m_handle.get()); }
    bool isSwiftBackend() const final { return true; }

private:
    SwiftShaderModuleAdapter(WGPUSwiftHandle handle, Device& device)
        : m_handle(handle)
        , m_device(device)
    { }
    ScopedWGPUSwiftHandle m_handle;
    const Ref<Device> m_device;
};

class SwiftComputePassEncoderAdapter final : public ComputePassEncoder {
public:
    static Ref<SwiftComputePassEncoderAdapter> create(WGPUSwiftHandle handle) { return adoptRef(*new SwiftComputePassEncoderAdapter(handle)); }
    void setPipeline(const ComputePipeline& p) final { wgpuSwiftComputePassSetPipeline(m_handle.get(), checkedSwiftAdapter<const SwiftComputePipelineAdapter>(p).handle()); }
    void dispatch(uint32_t x, uint32_t y, uint32_t z) final { wgpuSwiftComputePassDispatch(m_handle.get(), x, y, z); }
    void dispatchIndirect(const Buffer& buf, uint64_t off) final { wgpuSwiftComputePassDispatchIndirect(m_handle.get(), checkedSwiftAdapter<const SwiftBufferAdapter>(buf).handle(), off); }
    void end() final { wgpuSwiftComputePassEnd(m_handle.get()); }
    void setBindGroup(uint32_t index, const BindGroup* bg, std::optional<std::span<const uint32_t>> offsets) final
    {
        wgpuSwiftComputePassSetBindGroup(m_handle.get(), index, bg ? checkedSwiftAdapter<const SwiftBindGroupAdapter>(bg)->handle() : 0, makeDynamicOffsetsHandle(offsets).get());
    }
    void setImmediates(uint32_t rangeOffset, std::span<const uint8_t> data) final { wgpuSwiftComputePassSetImmediates(m_handle.get(), rangeOffset, makeBytesHandle(data).get()); }
    void pushDebugGroup(String&& label) final { wgpuSwiftComputePassPushDebugGroup(m_handle.get(), makeStringHandle(label).get()); }
    void popDebugGroup() final { wgpuSwiftComputePassPopDebugGroup(m_handle.get()); }
    void insertDebugMarker(String&& label) final { wgpuSwiftComputePassInsertDebugMarker(m_handle.get(), makeStringHandle(label).get()); }
    void setLabel(String&& label) final { wgpuSwiftSetLabel(m_handle.get(), makeStringHandle(label).get()); }
    bool isValid() const final { return wgpuSwiftIsValid(m_handle.get()); }
private:
    explicit SwiftComputePassEncoderAdapter(WGPUSwiftHandle handle)
        : m_handle(handle)
    { }
    ScopedWGPUSwiftHandle m_handle;
};

class SwiftRenderPassEncoderAdapter final : public RenderPassEncoder {
public:
    static Ref<SwiftRenderPassEncoderAdapter> create(WGPUSwiftHandle handle) { return adoptRef(*new SwiftRenderPassEncoderAdapter(handle)); }
    void setPipeline(const RenderPipeline& p) final { wgpuSwiftRenderPassSetPipeline(m_handle.get(), checkedSwiftAdapter<const SwiftRenderPipelineAdapter>(p).handle()); }
    void setIndexBuffer(Buffer& buf, IndexFormat fmt, uint64_t off, std::optional<uint64_t> sz) final
    {
        wgpuSwiftRenderPassSetIndexBuffer(m_handle.get(), checkedSwiftAdapter<SwiftBufferAdapter>(buf).handle(), static_cast<uint8_t>(fmt), off, sz.has_value(), sz.value_or(0));
    }
    void setVertexBuffer(uint32_t slot, Buffer* buf, uint64_t off, std::optional<uint64_t> sz) final
    {
        wgpuSwiftRenderPassSetVertexBuffer(m_handle.get(), slot, buf ? checkedSwiftAdapter<SwiftBufferAdapter>(buf)->handle() : 0, off, sz.has_value(), sz.value_or(0));
    }
    void draw(uint32_t vc, uint32_t ic, uint32_t fv, uint32_t fi) final { wgpuSwiftRenderPassDraw(m_handle.get(), vc, ic, fv, fi); }
    void drawIndexed(uint32_t ic, uint32_t inst, uint32_t fi, int32_t bv, uint32_t finst) final { wgpuSwiftRenderPassDrawIndexed(m_handle.get(), ic, inst, fi, bv, finst); }
    void drawIndirect(Buffer& buf, uint64_t off) final { wgpuSwiftRenderPassDrawIndirect(m_handle.get(), checkedSwiftAdapter<SwiftBufferAdapter>(buf).handle(), off); }
    void drawIndexedIndirect(Buffer& buf, uint64_t off) final { wgpuSwiftRenderPassDrawIndexedIndirect(m_handle.get(), checkedSwiftAdapter<SwiftBufferAdapter>(buf).handle(), off); }
    void setBindGroup(uint32_t index, const BindGroup* bg, std::optional<std::span<const uint32_t>> offsets) final
    {
        wgpuSwiftRenderPassSetBindGroup(m_handle.get(), index, bg ? checkedSwiftAdapter<const SwiftBindGroupAdapter>(bg)->handle() : 0, makeDynamicOffsetsHandle(offsets).get());
    }
    void setImmediates(uint32_t rangeOffset, std::span<const uint8_t> data) final { wgpuSwiftRenderPassSetImmediates(m_handle.get(), rangeOffset, makeBytesHandle(data).get()); }
    void pushDebugGroup(String&& label) final { wgpuSwiftRenderPassPushDebugGroup(m_handle.get(), makeStringHandle(label).get()); }
    void popDebugGroup() final { wgpuSwiftRenderPassPopDebugGroup(m_handle.get()); }
    void insertDebugMarker(String&& label) final { wgpuSwiftRenderPassInsertDebugMarker(m_handle.get(), makeStringHandle(label).get()); }
    void setViewport(float x, float y, float w, float h, float minD, float maxD) final { wgpuSwiftRenderPassSetViewport(m_handle.get(), x, y, w, h, minD, maxD); }
    void setScissorRect(uint32_t x, uint32_t y, uint32_t w, uint32_t h) final { wgpuSwiftRenderPassSetScissorRect(m_handle.get(), x, y, w, h); }
    void setBlendConstant(const Color& c) final { wgpuSwiftRenderPassSetBlendConstant(m_handle.get(), c.r, c.g, c.b, c.a); }
    void setStencilReference(uint32_t ref) final { wgpuSwiftRenderPassSetStencilReference(m_handle.get(), ref); }
    void beginOcclusionQuery(uint32_t idx) final { wgpuSwiftRenderPassBeginOcclusionQuery(m_handle.get(), idx); }
    void endOcclusionQuery() final { wgpuSwiftRenderPassEndOcclusionQuery(m_handle.get()); }
    void executeBundles(std::span<const Ref<RenderBundle>> bundles) final
    {
        ByteWriter writer { 4 + bundles.size() * 8 };
        writer.writeU32(static_cast<uint32_t>(bundles.size()));
        for (const auto& b : bundles)
            writer.writeU64(checkedSwiftAdapter<const SwiftRenderBundleAdapter>(b.get()).handle());
        wgpuSwiftRenderPassExecuteBundles(m_handle.get(), writer.toHandle().get());
    }
    void end() final { wgpuSwiftRenderPassEnd(m_handle.get()); }
    void makeInvalid(String&& err) final { wgpuSwiftRenderPassMakeInvalid(m_handle.get(), makeStringHandle(err).get()); }
    void setLabel(String&& label) final { wgpuSwiftSetLabel(m_handle.get(), makeStringHandle(label).get()); }
    bool isValid() const final { return wgpuSwiftIsValid(m_handle.get()); }
private:
    explicit SwiftRenderPassEncoderAdapter(WGPUSwiftHandle handle)
        : m_handle(handle)
    { }
    ScopedWGPUSwiftHandle m_handle;
};

class SwiftRenderBundleEncoderAdapter final : public RenderBundleEncoder {
public:
    static Ref<SwiftRenderBundleEncoderAdapter> create(WGPUSwiftHandle handle) { return adoptRef(*new SwiftRenderBundleEncoderAdapter(handle)); }
    void setPipeline(const RenderPipeline& p) final { wgpuSwiftRenderBundleEncoderSetPipeline(m_handle.get(), checkedSwiftAdapter<const SwiftRenderPipelineAdapter>(p).handle()); }
    void setIndexBuffer(Buffer& buf, IndexFormat fmt, uint64_t off, std::optional<uint64_t> sz) final
    {
        wgpuSwiftRenderBundleEncoderSetIndexBuffer(m_handle.get(), checkedSwiftAdapter<SwiftBufferAdapter>(buf).handle(), static_cast<uint8_t>(fmt), off, sz.has_value(), sz.value_or(0));
    }
    void setVertexBuffer(uint32_t slot, Buffer* buf, uint64_t off, std::optional<uint64_t> sz) final
    {
        wgpuSwiftRenderBundleEncoderSetVertexBuffer(m_handle.get(), slot, buf ? checkedSwiftAdapter<SwiftBufferAdapter>(buf)->handle() : 0, off, sz.has_value(), sz.value_or(0));
    }
    void draw(uint32_t vc, uint32_t ic, uint32_t fv, uint32_t fi) final { wgpuSwiftRenderBundleEncoderDraw(m_handle.get(), vc, ic, fv, fi); }
    void drawIndexed(uint32_t ic, uint32_t inst, uint32_t fi, int32_t bv, uint32_t finst) final { wgpuSwiftRenderBundleEncoderDrawIndexed(m_handle.get(), ic, inst, fi, bv, finst); }
    void drawIndirect(Buffer& buf, uint64_t off) final { wgpuSwiftRenderBundleEncoderDrawIndirect(m_handle.get(), checkedSwiftAdapter<SwiftBufferAdapter>(buf).handle(), off); }
    void drawIndexedIndirect(Buffer& buf, uint64_t off) final { wgpuSwiftRenderBundleEncoderDrawIndexedIndirect(m_handle.get(), checkedSwiftAdapter<SwiftBufferAdapter>(buf).handle(), off); }
    void setBindGroup(uint32_t index, const BindGroup* bg, std::optional<std::span<const uint32_t>> offsets) final
    {
        wgpuSwiftRenderBundleEncoderSetBindGroup(m_handle.get(), index, bg ? checkedSwiftAdapter<const SwiftBindGroupAdapter>(bg)->handle() : 0, makeDynamicOffsetsHandle(offsets).get());
    }
    void setImmediates(uint32_t rangeOffset, std::span<const uint8_t> data) final { wgpuSwiftRenderBundleEncoderSetImmediates(m_handle.get(), rangeOffset, makeBytesHandle(data).get()); }
    void pushDebugGroup(String&& label) final { wgpuSwiftRenderBundleEncoderPushDebugGroup(m_handle.get(), makeStringHandle(label).get()); }
    void popDebugGroup() final { wgpuSwiftRenderBundleEncoderPopDebugGroup(m_handle.get()); }
    void insertDebugMarker(String&& label) final { wgpuSwiftRenderBundleEncoderInsertDebugMarker(m_handle.get(), makeStringHandle(label).get()); }
    RefPtr<RenderBundle> finish(const RenderBundleDescriptor& desc) final
    {
        return SwiftRenderBundleAdapter::create(wgpuSwiftRenderBundleEncoderFinish(m_handle.get(), makeStringHandle(desc.label).get()));
    }
    void makeInvalid(String&& err) final { wgpuSwiftRenderBundleEncoderMakeInvalid(m_handle.get(), makeStringHandle(err).get()); }
    void setLabel(String&& label) final { wgpuSwiftSetLabel(m_handle.get(), makeStringHandle(label).get()); }
    bool isValid() const final { return wgpuSwiftIsValid(m_handle.get()); }
private:
    explicit SwiftRenderBundleEncoderAdapter(WGPUSwiftHandle handle)
        : m_handle(handle)
    { }
    ScopedWGPUSwiftHandle m_handle;
};

class SwiftCommandEncoderAdapter final : public CommandEncoder {
public:
    static Ref<SwiftCommandEncoderAdapter> create(WGPUSwiftHandle handle) { return adoptRef(*new SwiftCommandEncoderAdapter(handle)); }

    RefPtr<RenderPassEncoder> beginRenderPass(const RenderPassDescriptor& desc) final
    {
        ByteWriter writer { 256 };
        writer.writeString(desc.label);
        writer.writeU32(static_cast<uint32_t>(desc.colorAttachments.size()));
        for (const auto& optAtt : desc.colorAttachments) {
            if (!optAtt) {
                writer.writeBool(false);
                writer.writeU64(0);
                writer.writeU64(0);
                writer.writeBool(false);
                writer.writeU32(0);
                writer.writeU64(0);
                writer.writeU64(0);
                writer.writeF64(0);
                writer.writeF64(0);
                writer.writeF64(0);
                writer.writeF64(0);
                writer.writeU8(0);
                writer.writeU8(0);
                continue;
            }
            WGPUSwiftHandle viewH = 0;
            WGPUSwiftHandle texH = 0;
            if (auto* tv = std::get_if<Ref<TextureView>>(&optAtt->view))
                viewH = checkedSwiftAdapter<SwiftTextureViewAdapter>(tv->get()).handle();
            else if (auto* t = std::get_if<Ref<Texture>>(&optAtt->view))
                texH = checkedSwiftAdapter<SwiftTextureAdapter>(t->get()).handle();

            WGPUSwiftHandle resViewH = 0;
            WGPUSwiftHandle resTexH = 0;
            if (optAtt->resolveTarget) {
                if (auto* tv = std::get_if<Ref<TextureView>>(&*optAtt->resolveTarget))
                    resViewH = checkedSwiftAdapter<SwiftTextureViewAdapter>(tv->get()).handle();
                else if (auto* t = std::get_if<Ref<Texture>>(&*optAtt->resolveTarget))
                    resTexH = checkedSwiftAdapter<SwiftTextureAdapter>(t->get()).handle();
            }

            writer.writeBool(true);
            writer.writeU64(viewH);
            writer.writeU64(texH);
            writer.writeBool(optAtt->depthSlice.has_value());
            writer.writeU32(optAtt->depthSlice.value_or(0));
            writer.writeU64(resViewH);
            writer.writeU64(resTexH);
            writer.writeF64(optAtt->clearValue.r);
            writer.writeF64(optAtt->clearValue.g);
            writer.writeF64(optAtt->clearValue.b);
            writer.writeF64(optAtt->clearValue.a);
            writer.writeU8(static_cast<uint8_t>(optAtt->loadOp));
            writer.writeU8(static_cast<uint8_t>(optAtt->storeOp));
        }

        writer.writeBool(desc.depthStencilAttachment.has_value());
        if (desc.depthStencilAttachment) {
            const auto& d = *desc.depthStencilAttachment;
            WGPUSwiftHandle viewH = 0;
            WGPUSwiftHandle texH = 0;
            if (auto* tv = std::get_if<Ref<TextureView>>(&d.view))
                viewH = checkedSwiftAdapter<SwiftTextureViewAdapter>(tv->get()).handle();
            else if (auto* t = std::get_if<Ref<Texture>>(&d.view))
                texH = checkedSwiftAdapter<SwiftTextureAdapter>(t->get()).handle();

            writer.writeU64(viewH);
            writer.writeU64(texH);
            writer.writeF32(d.depthClearValue);
            writer.writeBool(d.depthLoadOp.has_value());
            writer.writeU8(d.depthLoadOp ? static_cast<uint8_t>(*d.depthLoadOp) : 0);
            writer.writeBool(d.depthStoreOp.has_value());
            writer.writeU8(d.depthStoreOp ? static_cast<uint8_t>(*d.depthStoreOp) : 0);
            writer.writeBool(d.depthReadOnly);
            writer.writeU32(d.stencilClearValue);
            writer.writeBool(d.stencilLoadOp.has_value());
            writer.writeU8(d.stencilLoadOp ? static_cast<uint8_t>(*d.stencilLoadOp) : 0);
            writer.writeBool(d.stencilStoreOp.has_value());
            writer.writeU8(d.stencilStoreOp ? static_cast<uint8_t>(*d.stencilStoreOp) : 0);
            writer.writeBool(d.stencilReadOnly);
        }

        writer.writeU64(desc.occlusionQuerySet ? checkedSwiftAdapter<SwiftQuerySetAdapter>(desc.occlusionQuerySet.get())->handle() : 0);
        writer.writeU64(desc.timestampWrites ? checkedSwiftAdapter<SwiftQuerySetAdapter>(desc.timestampWrites->querySet.get()).handle() : 0);
        writer.writeBool(desc.timestampWrites && desc.timestampWrites->beginningOfPassWriteIndex.has_value());
        writer.writeU32(desc.timestampWrites && desc.timestampWrites->beginningOfPassWriteIndex ? *desc.timestampWrites->beginningOfPassWriteIndex : 0);
        writer.writeBool(desc.timestampWrites && desc.timestampWrites->endOfPassWriteIndex.has_value());
        writer.writeU32(desc.timestampWrites && desc.timestampWrites->endOfPassWriteIndex ? *desc.timestampWrites->endOfPassWriteIndex : 0);
        writer.writeU64(desc.maxDrawCount.value_or(0));

        return SwiftRenderPassEncoderAdapter::create(wgpuSwiftCommandEncoderBeginRenderPass(m_handle.get(), writer.toHandle().get()));
    }

    RefPtr<ComputePassEncoder> beginComputePass(const std::optional<ComputePassDescriptor>& desc) final
    {
        WGPUSwiftHandle tqsH = (desc && desc->timestampWrites) ? checkedSwiftAdapter<SwiftQuerySetAdapter>(desc->timestampWrites->querySet.get()).handle() : 0;
        return SwiftComputePassEncoderAdapter::create(wgpuSwiftCommandEncoderBeginComputePass(
            m_handle.get(),
            desc ? makeStringHandle(desc->label).get() : 0,
            tqsH,
            desc && desc->timestampWrites && desc->timestampWrites->beginningOfPassWriteIndex.has_value(),
            (desc && desc->timestampWrites && desc->timestampWrites->beginningOfPassWriteIndex) ? *desc->timestampWrites->beginningOfPassWriteIndex : 0,
            desc && desc->timestampWrites && desc->timestampWrites->endOfPassWriteIndex.has_value(),
            (desc && desc->timestampWrites && desc->timestampWrites->endOfPassWriteIndex) ? *desc->timestampWrites->endOfPassWriteIndex : 0
        ));
    }

    void copyBufferToBuffer(const Buffer& src, uint64_t srcOff, Buffer& dst, uint64_t dstOff, uint64_t sz) final
    {
        wgpuSwiftCommandEncoderCopyBufferToBuffer(m_handle.get(), checkedSwiftAdapter<const SwiftBufferAdapter>(src).handle(), srcOff, checkedSwiftAdapter<SwiftBufferAdapter>(dst).handle(), dstOff, sz);
    }

    void copyBufferToTexture(const TexelCopyBufferInfo& src, const TexelCopyTextureInfo& dst, const Extent3D& copySize) final
    {
        wgpuSwiftCommandEncoderCopyBufferToTexture(
            m_handle.get(),
            checkedSwiftAdapter<SwiftBufferAdapter>(src.buffer.get()).handle(),
            src.layout.offset,
            src.layout.bytesPerRow.has_value(),
            src.layout.bytesPerRow.value_or(0),
            src.layout.rowsPerImage.has_value(),
            src.layout.rowsPerImage.value_or(0),
            checkedSwiftAdapter<SwiftTextureAdapter>(dst.texture.get()).handle(),
            dst.mipLevel,
            dst.origin.x,
            dst.origin.y,
            dst.origin.z,
            static_cast<uint8_t>(dst.aspect),
            copySize.width,
            copySize.height,
            copySize.depthOrArrayLayers
        );
    }

    void copyTextureToBuffer(const TexelCopyTextureInfo& src, const TexelCopyBufferInfo& dst, const Extent3D& copySize) final
    {
        wgpuSwiftCommandEncoderCopyTextureToBuffer(
            m_handle.get(),
            checkedSwiftAdapter<SwiftTextureAdapter>(src.texture.get()).handle(),
            src.mipLevel,
            src.origin.x,
            src.origin.y,
            src.origin.z,
            static_cast<uint8_t>(src.aspect),
            checkedSwiftAdapter<SwiftBufferAdapter>(dst.buffer.get()).handle(),
            dst.layout.offset,
            dst.layout.bytesPerRow.has_value(),
            dst.layout.bytesPerRow.value_or(0),
            dst.layout.rowsPerImage.has_value(),
            dst.layout.rowsPerImage.value_or(0),
            copySize.width,
            copySize.height,
            copySize.depthOrArrayLayers
        );
    }

    void copyTextureToTexture(const TexelCopyTextureInfo& src, const TexelCopyTextureInfo& dst, const Extent3D& copySize) final
    {
        wgpuSwiftCommandEncoderCopyTextureToTexture(
            m_handle.get(),
            checkedSwiftAdapter<SwiftTextureAdapter>(src.texture.get()).handle(),
            src.mipLevel,
            src.origin.x,
            src.origin.y,
            src.origin.z,
            checkedSwiftAdapter<SwiftTextureAdapter>(dst.texture.get()).handle(),
            dst.mipLevel,
            dst.origin.x,
            dst.origin.y,
            dst.origin.z,
            copySize.width,
            copySize.height,
            copySize.depthOrArrayLayers
        );
    }

    void clearBuffer(Buffer& buf, uint64_t off, std::optional<uint64_t> sz) final
    {
        wgpuSwiftCommandEncoderClearBuffer(m_handle.get(), checkedSwiftAdapter<SwiftBufferAdapter>(buf).handle(), off, sz.has_value(), sz.value_or(0));
    }

    void pushDebugGroup(String&& label) final { wgpuSwiftCommandEncoderPushDebugGroup(m_handle.get(), makeStringHandle(label).get()); }
    void popDebugGroup() final { wgpuSwiftCommandEncoderPopDebugGroup(m_handle.get()); }
    void insertDebugMarker(String&& label) final { wgpuSwiftCommandEncoderInsertDebugMarker(m_handle.get(), makeStringHandle(label).get()); }
    void writeTimestamp(QuerySet& qs, uint32_t idx) final { wgpuSwiftCommandEncoderWriteTimestamp(m_handle.get(), checkedSwiftAdapter<SwiftQuerySetAdapter>(qs).handle(), idx); }
    void resolveQuerySet(const QuerySet& qs, uint32_t first, uint32_t count, Buffer& dst, uint64_t off) final
    {
        wgpuSwiftCommandEncoderResolveQuerySet(m_handle.get(), checkedSwiftAdapter<const SwiftQuerySetAdapter>(qs).handle(), first, count, checkedSwiftAdapter<SwiftBufferAdapter>(dst).handle(), off);
    }
    RefPtr<CommandBuffer> finish(const CommandBufferDescriptor& desc) final { return SwiftCommandBufferAdapter::create(wgpuSwiftCommandEncoderFinish(m_handle.get(), makeStringHandle(desc.label).get())); }
    RefPtr<RenderPassEncoder> beginInvalidRenderPass(String&& err) final { return SwiftRenderPassEncoderAdapter::create(wgpuSwiftCommandEncoderBeginInvalidRenderPass(m_handle.get(), makeStringHandle(err).get())); }
    RefPtr<ComputePassEncoder> beginInvalidComputePass(String&& err) final { return SwiftComputePassEncoderAdapter::create(wgpuSwiftCommandEncoderBeginInvalidComputePass(m_handle.get(), makeStringHandle(err).get())); }
    void makeInvalid(String&& err) final { wgpuSwiftCommandEncoderMakeInvalid(m_handle.get(), makeStringHandle(err).get()); }
    void setLabel(String&& label) final { wgpuSwiftSetLabel(m_handle.get(), makeStringHandle(label).get()); }
    bool isValid() const final { return wgpuSwiftIsValid(m_handle.get()); }

private:
    explicit SwiftCommandEncoderAdapter(WGPUSwiftHandle handle)
        : m_handle(handle)
    { }
    ScopedWGPUSwiftHandle m_handle;
};

class SwiftXRSubImageAdapter final : public XRSubImage {
public:
    static Ref<SwiftXRSubImageAdapter> create(WGPUSwiftHandle handle, Device& device) { return adoptRef(*new SwiftXRSubImageAdapter(handle, device)); }
    RefPtr<Texture> colorTexture() final
    {
        WGPUSwiftHandle h = wgpuSwiftXRSubImageColorTexture(m_handle.get());
        return h ? RefPtr<Texture>(SwiftTextureAdapter::create(h, m_device)) : nullptr;
    }
    RefPtr<Texture> depthStencilTexture() final
    {
        WGPUSwiftHandle h = wgpuSwiftXRSubImageDepthStencilTexture(m_handle.get());
        return h ? RefPtr<Texture>(SwiftTextureAdapter::create(h, m_device)) : nullptr;
    }
    void setLabel(String&& label) final { wgpuSwiftSetLabel(m_handle.get(), makeStringHandle(label).get()); }
    bool isValid() const final { return wgpuSwiftIsValid(m_handle.get()); }
private:
    SwiftXRSubImageAdapter(WGPUSwiftHandle handle, Device& device)
        : m_handle(handle)
        , m_device(device)
    { }
    ScopedWGPUSwiftHandle m_handle;
    const Ref<Device> m_device;
};

class SwiftXRProjectionLayerAdapter final : public XRProjectionLayer {
public:
    static Ref<SwiftXRProjectionLayerAdapter> create(WGPUSwiftHandle handle) { return adoptRef(*new SwiftXRProjectionLayerAdapter(handle)); }
    WGPUSwiftHandle handle() const { return m_handle.get(); }
    void startFrame(size_t, MachSendRight&& colorBuffer, MachSendRight&& depthBuffer, MachSendRight&&, size_t, unsigned, unsigned, Vector<float>&&, Vector<float>&&, Vector<float>&&) final
    {
        RetainPtr<IOSurfaceRef> colorSurface = colorBuffer ? adoptCF(IOSurfaceLookupFromMachPort(colorBuffer.sendRight())) : nullptr;
        RetainPtr<IOSurfaceRef> depthSurface = depthBuffer ? adoptCF(IOSurfaceLookupFromMachPort(depthBuffer.sendRight())) : nullptr;
        auto colorH = makeIOSurfaceHandle(colorSurface.get());
        auto depthH = makeIOSurfaceHandle(depthSurface.get());
        wgpuSwiftXRProjectionLayerStartFrame(m_handle.get(), colorH.get(), depthH.get());
    }
    void endFrame() final { wgpuSwiftXRProjectionLayerEndFrame(m_handle.get()); }
    void destroy() final { wgpuSwiftXRProjectionLayerDestroy(m_handle.get()); }
    void setLabel(String&& label) final { wgpuSwiftSetLabel(m_handle.get(), makeStringHandle(label).get()); }
    bool isValid() const final { return wgpuSwiftIsValid(m_handle.get()); }
    bool isSwiftBackend() const final { return true; }
private:
    explicit SwiftXRProjectionLayerAdapter(WGPUSwiftHandle handle)
        : m_handle(handle)
    { }
    ScopedWGPUSwiftHandle m_handle;
};

class SwiftXRBindingAdapter final : public XRBinding {
public:
    static Ref<SwiftXRBindingAdapter> create(WGPUSwiftHandle handle, Device& device) { return adoptRef(*new SwiftXRBindingAdapter(handle, device)); }
    RefPtr<XRProjectionLayer> createProjectionLayer(const XRProjectionLayerDescriptor& desc) final
    {
        WGPUSwiftHandle h = wgpuSwiftXRBindingCreateProjectionLayer(
            m_handle.get(),
            static_cast<uint8_t>(desc.colorFormat),
            desc.depthStencilFormat.has_value(),
            desc.depthStencilFormat ? static_cast<uint8_t>(*desc.depthStencilFormat) : 0,
            desc.textureUsage.toRaw()
        );
        return h ? RefPtr<XRProjectionLayer>(SwiftXRProjectionLayerAdapter::create(h)) : nullptr;
    }
    RefPtr<XRSubImage> getViewSubImage(XRProjectionLayer& layer) final
    {
        return SwiftXRSubImageAdapter::create(wgpuSwiftXRBindingGetViewSubImage(m_handle.get(), checkedSwiftAdapter<SwiftXRProjectionLayerAdapter>(layer).handle()), m_device);
    }
    void setLabel(String&& label) final { wgpuSwiftSetLabel(m_handle.get(), makeStringHandle(label).get()); }
    bool isValid() const final { return wgpuSwiftIsValid(m_handle.get()); }
private:
    SwiftXRBindingAdapter(WGPUSwiftHandle handle, Device& device)
        : m_handle(handle)
        , m_device(device)
    { }
    ScopedWGPUSwiftHandle m_handle;
    const Ref<Device> m_device;
};

class SwiftQueueAdapter final : public Queue {
public:
    static Ref<SwiftQueueAdapter> create(WGPUSwiftHandle handle, Device& device) { return adoptRef(*new SwiftQueueAdapter(handle, device)); }

    RefPtr<Device> device() const final { return m_device.ptr(); }

    void submit(Vector<Ref<CommandBuffer>>&& commands) final
    {
        ByteWriter writer { 4 + commands.size() * 8 };
        writer.writeU32(static_cast<uint32_t>(commands.size()));
        for (const auto& cb : borrow(commands))
            writer.writeU64(checkedSwiftAdapter<const SwiftCommandBufferAdapter>(cb.get()).handle());
        wgpuSwiftQueueSubmit(m_handle.get(), writer.toHandle().get());
    }

    void onSubmittedWorkDone(CompletionHandler<void(bool)>&& callback) final
    {
        uint64_t cbCtx = boolCallbacks().insert(WTF::move(callback));
        wgpuSwiftQueueOnSubmittedWorkDone(m_handle.get(), cbCtx, invokeBoolCallback);
    }

    void writeBuffer(Buffer& buffer, uint64_t bufferOffset, std::span<const uint8_t> data) final
    {
        wgpuSwiftQueueWriteBytes(m_handle.get(), false, checkedSwiftAdapter<SwiftBufferAdapter>(buffer).handle(), bufferOffset, data.data(), static_cast<uint64_t>(data.size()));
    }

    void writeTexture(const TexelCopyTextureInfo& dst, std::span<const uint8_t> data, const TexelCopyBufferLayout& layout, const Extent3D& writeSize) final
    {
        ByteWriter writer { 64 };
        writer.writeU32(dst.mipLevel);
        writer.writeU32(dst.origin.x);
        writer.writeU32(dst.origin.y);
        writer.writeU32(dst.origin.z);
        writer.writeU8(static_cast<uint8_t>(dst.aspect));
        writer.writeU64(layout.offset);
        writer.writeBool(layout.bytesPerRow.has_value());
        writer.writeU32(layout.bytesPerRow.value_or(0));
        writer.writeBool(layout.rowsPerImage.has_value());
        writer.writeU32(layout.rowsPerImage.value_or(0));
        writer.writeU32(writeSize.width);
        writer.writeU32(writeSize.height);
        writer.writeU32(writeSize.depthOrArrayLayers);
        wgpuSwiftQueueWriteBytes(m_handle.get(), true, checkedSwiftAdapter<SwiftTextureAdapter>(dst.texture.get()).handle(), writer.toHandle().get(), data.data(), static_cast<uint64_t>(data.size()));
    }

    void copyExternalImageToTexture(const ImageCopyExternalImage& src, const ImageCopyTextureTagged& dst, const Extent3D& copySize) final
    {
        IOSurfaceRef surface = src.source.get();
        if (!surface && src.pixelBuffer)
            surface = CVPixelBufferGetIOSurface(src.pixelBuffer.get());
        auto surfaceH = makeIOSurfaceHandle(surface);
        auto pixelH = makeBytesHandle(src.pixelData);
        wgpuSwiftQueueCopyExternalImageToTexture(
            m_handle.get(),
            surfaceH.get(),
            pixelH.get(),
            src.pixelDataBytesPerRow,
            src.origin.x,
            src.origin.y,
            src.flipY,
            checkedSwiftAdapter<SwiftTextureAdapter>(dst.texture.get()).handle(),
            dst.mipLevel,
            dst.origin.x,
            dst.origin.y,
            dst.origin.z,
            copySize.width,
            copySize.height,
            copySize.depthOrArrayLayers
        );
    }

    void setLabel(String&& label) final { wgpuSwiftSetLabel(m_handle.get(), makeStringHandle(label).get()); }
    bool isValid() const final { return wgpuSwiftIsValid(m_handle.get()); }

private:
    SwiftQueueAdapter(WGPUSwiftHandle handle, Device& device)
        : m_handle(handle)
        , m_device(device)
    { }
    ScopedWGPUSwiftHandle m_handle;
    const Ref<Device> m_device;
};

class SwiftDeviceAdapter final : public Device {
public:
    static Ref<SwiftDeviceAdapter> create(WGPUSwiftHandle handle, Adapter& adapter, Instance* instance)
    {
        return adoptRef(*new SwiftDeviceAdapter(handle, adapter, instance));
    }

    ~SwiftDeviceAdapter() final
    {
        wgpuSwiftDeviceSetUncapturedErrorCallback(m_handle.get(), 0, nullptr);
        uncapturedErrorCallbacks().remove(m_uncapturedErrorCallbackID);
        wgpuSwiftDeviceDestroy(m_handle.get());
    }

    WGPUSwiftHandle handle() const { return m_handle.get(); }
    Adapter& adapter() const final { return m_adapter; }
    RefPtr<Instance> instance() const final { return m_instance.get(); }

    Vector<FeatureName> features() const final { return readFeaturesFromHandle(wgpuSwiftDeviceFeatures(m_handle.get())); }
    const Limits& limits() const final { return m_limits; }
    Ref<Queue> queue() final { return SwiftQueueAdapter::create(wgpuSwiftDeviceQueue(m_handle.get()), *this); }
    void destroy() final { wgpuSwiftDeviceDestroy(m_handle.get()); }

    RefPtr<Buffer> createBuffer(const BufferDescriptor& desc) final
    {
        return SwiftBufferAdapter::create(wgpuSwiftDeviceCreateBuffer(m_handle.get(), makeStringHandle(desc.label).get(), desc.usage.toRaw(), desc.size, desc.mappedAtCreation), *this);
    }

    RefPtr<Texture> createTexture(const TextureDescriptor& desc) final
    {
        ByteWriter writer { 64 + desc.viewFormats.size() };
        writer.writeString(desc.label);
        writer.writeU8(desc.usage.toRaw());
        writer.writeU8(static_cast<uint8_t>(desc.dimension));
        writer.writeU32(desc.size.width);
        writer.writeU32(desc.size.height);
        writer.writeU32(desc.size.depthOrArrayLayers);
        writer.writeU8(static_cast<uint8_t>(desc.format));
        writer.writeU32(desc.mipLevelCount);
        writer.writeU32(desc.sampleCount);
        writer.writeU32(static_cast<uint32_t>(desc.viewFormats.size()));
        for (auto f : desc.viewFormats)
            writer.writeU8(static_cast<uint8_t>(f));
        return SwiftTextureAdapter::create(wgpuSwiftDeviceCreateTexture(m_handle.get(), writer.toHandle().get()), *this);
    }

    RefPtr<Sampler> createSampler(const SamplerDescriptor& desc) final
    {
        return SwiftSamplerAdapter::create(wgpuSwiftDeviceCreateSampler(
            m_handle.get(),
            makeStringHandle(desc.label).get(),
            static_cast<uint8_t>(desc.addressModeU),
            static_cast<uint8_t>(desc.addressModeV),
            static_cast<uint8_t>(desc.addressModeW),
            static_cast<uint8_t>(desc.magFilter),
            static_cast<uint8_t>(desc.minFilter),
            static_cast<uint8_t>(desc.mipmapFilter),
            desc.lodMinClamp,
            desc.lodMaxClamp,
            desc.compare.has_value(),
            desc.compare ? static_cast<uint8_t>(*desc.compare) : 0,
            desc.maxAnisotropy
        ));
    }

    RefPtr<ExternalTexture> importExternalTexture(const ExternalTextureDescriptor& desc) final
    {
        IOSurfaceRef surface = desc.pixelBuffer ? CVPixelBufferGetIOSurface(desc.pixelBuffer.get()) : nullptr;
        auto surfaceH = makeIOSurfaceHandle(surface);
        return SwiftExternalTextureAdapter::create(wgpuSwiftDeviceImportExternalTexture(
            m_handle.get(),
            makeStringHandle(desc.label).get(),
            surfaceH.get(),
            static_cast<uint8_t>(desc.colorSpace),
            desc.visibleSize.width,
            desc.visibleSize.height,
            desc.linearHDRHeadroom
        ));
    }

    RefPtr<BindGroupLayout> createBindGroupLayout(const BindGroupLayoutDescriptor& desc) final
    {
        ByteWriter writer { 64 + desc.entries.size() * 24 };
        writer.writeString(desc.label);
        writer.writeU32(static_cast<uint32_t>(desc.entries.size()));
        for (const auto& e : desc.entries) {
            int count = (e.buffer ? 1 : 0) + (e.sampler ? 1 : 0) + (e.texture ? 1 : 0) + (e.storageTexture ? 1 : 0) + (e.externalTexture ? 1 : 0);
            uint8_t kind = 255;
            if (count == 1) {
                if (e.buffer)
                    kind = 0;
                else if (e.sampler)
                    kind = 1;
                else if (e.texture)
                    kind = 2;
                else if (e.storageTexture)
                    kind = 3;
                else if (e.externalTexture)
                    kind = 4;
            }
            writer.writeU32(e.binding);
            writer.writeU8(e.visibility.toRaw());
            writer.writeU8(kind);
            writer.writeU8(e.buffer ? static_cast<uint8_t>(e.buffer->type) : 0);
            writer.writeBool(e.buffer ? e.buffer->hasDynamicOffset : false);
            writer.writeU64(e.buffer ? e.buffer->minBindingSize : 0);
            writer.writeU8(e.sampler ? static_cast<uint8_t>(e.sampler->type) : 0);
            writer.writeU8(e.texture ? static_cast<uint8_t>(e.texture->sampleType) : 0);
            writer.writeU8(e.texture ? static_cast<uint8_t>(e.texture->viewDimension) : (e.storageTexture ? static_cast<uint8_t>(e.storageTexture->viewDimension) : 0));
            writer.writeBool(e.texture ? e.texture->multisampled : false);
            writer.writeU8(e.storageTexture ? static_cast<uint8_t>(e.storageTexture->access) : 0);
            writer.writeU8(e.storageTexture ? static_cast<uint8_t>(e.storageTexture->format) : 0);
        }
        return SwiftBindGroupLayoutAdapter::create(wgpuSwiftDeviceCreateBindGroupLayout(m_handle.get(), writer.toHandle().get()));
    }

    RefPtr<PipelineLayout> createPipelineLayout(const PipelineLayoutDescriptor& desc) final
    {
        ByteWriter writer { 32 + desc.bindGroupLayouts.size() * 8 };
        writer.writeString(desc.label);
        writer.writeBool(desc.isAutogenerated);
        writer.writeBool(desc.isAutoImmediateSize);
        writer.writeU32(desc.immediateSize);
        writer.writeU32(static_cast<uint32_t>(desc.bindGroupLayouts.size()));
        for (const auto& bgl : desc.bindGroupLayouts)
            writer.writeU64(checkedSwiftAdapter<const SwiftBindGroupLayoutAdapter>(bgl.get()).handle());
        return SwiftPipelineLayoutAdapter::create(wgpuSwiftDeviceCreatePipelineLayout(m_handle.get(), writer.toHandle().get()));
    }

    RefPtr<BindGroup> createBindGroup(const BindGroupDescriptor& desc) final
    {
        ByteWriter writer { 32 + desc.entries.size() * 32 };
        writer.writeString(desc.label);
        writer.writeU64(checkedSwiftAdapter<SwiftBindGroupLayoutAdapter>(desc.layout.get()).handle());
        writer.writeU32(static_cast<uint32_t>(desc.entries.size()));
        for (const auto& e : desc.entries) {
            uint8_t kind = 255;
            WGPUSwiftHandle resH = 0;
            uint64_t bufOff = 0;
            bool hasBufSize = false;
            uint64_t bufSize = 0;
            WTF::switchOn(e.resource,
                [&](const BufferBinding& bb) {
                    kind = 0;
                    resH = checkedSwiftAdapter<SwiftBufferAdapter>(bb.buffer.get()).handle();
                    bufOff = bb.offset;
                    hasBufSize = bb.size.has_value();
                    bufSize = bb.size.value_or(0);
                },
                [&](const Ref<Sampler>& s) {
                    kind = 1;
                    resH = checkedSwiftAdapter<SwiftSamplerAdapter>(s.get()).handle();
                },
                [&](const Ref<TextureView>& v) {
                    kind = 2;
                    resH = checkedSwiftAdapter<SwiftTextureViewAdapter>(v.get()).handle();
                },
                [&](const Ref<Texture>& t) {
                    kind = 3;
                    resH = checkedSwiftAdapter<SwiftTextureAdapter>(t.get()).handle();
                },
                [&](const Ref<ExternalTexture>& ex) {
                    kind = 4;
                    resH = checkedSwiftAdapter<SwiftExternalTextureAdapter>(ex.get()).handle();
                });
            writer.writeU32(e.binding);
            writer.writeU8(kind);
            writer.writeU64(resH);
            writer.writeU64(bufOff);
            writer.writeBool(hasBufSize);
            writer.writeU64(bufSize);
        }
        return SwiftBindGroupAdapter::create(wgpuSwiftDeviceCreateBindGroup(m_handle.get(), writer.toHandle().get()));
    }

    RefPtr<ShaderModule> createShaderModule(const ShaderModuleDescriptor& desc) final
    {
        ByteWriter writer { 64 + desc.code.length() };
        writer.writeString(desc.label);
        writer.writeString(desc.code);
        writer.writeU32(static_cast<uint32_t>(desc.hints.size()));
        for (const auto& h : desc.hints) {
            writer.writeString(h.entryPoint);
            writer.writeU64(checkedSwiftAdapter<SwiftPipelineLayoutAdapter>(h.layout.get()).handle());
        }
        return SwiftShaderModuleAdapter::create(wgpuSwiftDeviceCreateShaderModule(m_handle.get(), writer.toHandle().get()), *this);
    }

    static ScopedWGPUSwiftHandle encodeComputePipelineRequest(const ComputePipelineDescriptor& desc)
    {
        ByteWriter writer { 128 };
        writer.writeString(desc.label);
        writer.writeU64(desc.layout ? checkedSwiftAdapter<SwiftPipelineLayoutAdapter>(desc.layout.get())->handle() : 0);
        writer.writeU64(checkedSwiftAdapter<SwiftShaderModuleAdapter>(desc.compute.module.get()).handle());
        writer.writeOptionalString(desc.compute.entryPoint);
        writer.writeConstants(desc.compute.constants);
        return writer.toHandle();
    }

    RefPtr<ComputePipeline> createComputePipeline(const ComputePipelineDescriptor& desc) final
    {
        return SwiftComputePipelineAdapter::create(wgpuSwiftDeviceCreateComputePipeline(m_handle.get(), encodeComputePipelineRequest(desc).get()));
    }

    void createComputePipelineAsync(const ComputePipelineDescriptor& desc, CompletionHandler<void(std::expected<Ref<ComputePipeline>, PipelineError>&&)>&& callback) final
    {
        uint64_t cbCtx = pipelineCallbacks().insert([callback = WTF::move(callback)](WGPUSwiftHandle pHandle, uint8_t reasonRaw, WGPUSwiftHandle errHandle) mutable {
            ScopedWGPUSwiftHandle scopedErr { errHandle };
            if (pHandle)
                callback(Ref<ComputePipeline>(SwiftComputePipelineAdapter::create(pHandle)));
            else {
                auto errStr = scopedErr.copyString();
                callback(makeUnexpected(PipelineError { static_cast<PipelineErrorReason>(reasonRaw), errStr.isEmpty() ? "Failed to create compute pipeline"_s : WTF::move(errStr) }));
            }
        });
        wgpuSwiftDeviceCreateComputePipelineAsync(m_handle.get(), encodeComputePipelineRequest(desc).get(), cbCtx, invokePipelineCallback);
    }

    void createComputePipelineWithPipelineLayoutFromPipelineAsync(const ComputePipelineDescriptor& desc, const ComputePipeline&, CompletionHandler<void(std::expected<Ref<ComputePipeline>, PipelineError>&&)>&& callback) final
    {
        createComputePipelineAsync(desc, WTF::move(callback));
    }

    static ScopedWGPUSwiftHandle encodeRenderPipelineRequest(const RenderPipelineDescriptor& desc)
    {
        ByteWriter writer { 256 };
        writer.writeString(desc.label);
        writer.writeU64(desc.layout ? checkedSwiftAdapter<SwiftPipelineLayoutAdapter>(desc.layout.get())->handle() : 0);
        writer.writeU64(checkedSwiftAdapter<SwiftShaderModuleAdapter>(desc.vertex.stage.module.get()).handle());
        writer.writeOptionalString(desc.vertex.stage.entryPoint);
        writer.writeConstants(desc.vertex.stage.constants);

        writer.writeU32(static_cast<uint32_t>(desc.vertex.buffers.size()));
        for (const auto& optVB : desc.vertex.buffers) {
            if (!optVB) {
                writer.writeBool(false);
                writer.writeU64(0);
                writer.writeU8(0);
                writer.writeU32(0);
                continue;
            }
            writer.writeBool(true);
            writer.writeU64(optVB->arrayStride);
            writer.writeU8(static_cast<uint8_t>(optVB->stepMode));
            writer.writeU32(static_cast<uint32_t>(optVB->attributes.size()));
            for (const auto& a : optVB->attributes) {
                writer.writeU8(static_cast<uint8_t>(a.format));
                writer.writeU64(a.offset);
                writer.writeU32(a.shaderLocation);
            }
        }

        writer.writeU8(static_cast<uint8_t>(desc.primitive.topology));
        writer.writeBool(desc.primitive.stripIndexFormat.has_value());
        writer.writeU8(desc.primitive.stripIndexFormat ? static_cast<uint8_t>(*desc.primitive.stripIndexFormat) : 0);
        writer.writeU8(static_cast<uint8_t>(desc.primitive.frontFace));
        writer.writeU8(static_cast<uint8_t>(desc.primitive.cullMode));
        writer.writeBool(desc.primitive.unclippedDepth);

        writer.writeBool(desc.depthStencil.has_value());
        if (desc.depthStencil) {
            const auto& ds = *desc.depthStencil;
            writer.writeU8(static_cast<uint8_t>(ds.format));
            writer.writeBool(ds.depthWriteEnabled.has_value());
            writer.writeBool(ds.depthWriteEnabled.value_or(false));
            writer.writeBool(ds.depthCompare.has_value());
            writer.writeU8(ds.depthCompare ? static_cast<uint8_t>(*ds.depthCompare) : 0);
            writer.writeU8(static_cast<uint8_t>(ds.stencilFront.compare));
            writer.writeU8(static_cast<uint8_t>(ds.stencilFront.failOp));
            writer.writeU8(static_cast<uint8_t>(ds.stencilFront.depthFailOp));
            writer.writeU8(static_cast<uint8_t>(ds.stencilFront.passOp));
            writer.writeU8(static_cast<uint8_t>(ds.stencilBack.compare));
            writer.writeU8(static_cast<uint8_t>(ds.stencilBack.failOp));
            writer.writeU8(static_cast<uint8_t>(ds.stencilBack.depthFailOp));
            writer.writeU8(static_cast<uint8_t>(ds.stencilBack.passOp));
            writer.writeU32(ds.stencilReadMask);
            writer.writeU32(ds.stencilWriteMask);
            writer.writeI32(ds.depthBias);
            writer.writeF32(ds.depthBiasSlopeScale);
            writer.writeF32(ds.depthBiasClamp);
        }

        writer.writeU32(desc.multisample.count);
        writer.writeU32(desc.multisample.mask);
        writer.writeBool(desc.multisample.alphaToCoverageEnabled);

        writer.writeU64(desc.fragment ? checkedSwiftAdapter<SwiftShaderModuleAdapter>(desc.fragment->stage.module.get()).handle() : 0);
        writer.writeOptionalString(desc.fragment ? desc.fragment->stage.entryPoint : String());
        if (desc.fragment) {
            writer.writeConstants(desc.fragment->stage.constants);
            writer.writeU32(static_cast<uint32_t>(desc.fragment->targets.size()));
            for (const auto& optT : desc.fragment->targets) {
                if (!optT) {
                    writer.writeBool(false);
                    writer.writeU8(0);
                    writer.writeU8(0);
                    writer.writeBool(false);
                    writer.writeU8(0);
                    writer.writeU8(0);
                    writer.writeU8(0);
                    writer.writeU8(0);
                    writer.writeU8(0);
                    writer.writeU8(0);
                    continue;
                }
                const auto& t = *optT;
                writer.writeBool(true);
                writer.writeU8(static_cast<uint8_t>(t.format));
                writer.writeU8(t.writeMask.toRaw());
                writer.writeBool(t.blend.has_value());
                writer.writeU8(t.blend ? static_cast<uint8_t>(t.blend->color.operation) : 0);
                writer.writeU8(t.blend ? static_cast<uint8_t>(t.blend->color.srcFactor) : 0);
                writer.writeU8(t.blend ? static_cast<uint8_t>(t.blend->color.dstFactor) : 0);
                writer.writeU8(t.blend ? static_cast<uint8_t>(t.blend->alpha.operation) : 0);
                writer.writeU8(t.blend ? static_cast<uint8_t>(t.blend->alpha.srcFactor) : 0);
                writer.writeU8(t.blend ? static_cast<uint8_t>(t.blend->alpha.dstFactor) : 0);
            }
        } else {
            writer.writeU32(0); // fragment constants
            writer.writeU32(0); // color targets
        }

        return writer.toHandle();
    }

    RefPtr<RenderPipeline> createRenderPipeline(const RenderPipelineDescriptor& desc) final
    {
        return SwiftRenderPipelineAdapter::create(wgpuSwiftDeviceCreateRenderPipeline(m_handle.get(), encodeRenderPipelineRequest(desc).get()));
    }

    void createRenderPipelineAsync(const RenderPipelineDescriptor& desc, CompletionHandler<void(std::expected<Ref<RenderPipeline>, PipelineError>&&)>&& callback) final
    {
        uint64_t cbCtx = pipelineCallbacks().insert([callback = WTF::move(callback)](WGPUSwiftHandle pHandle, uint8_t reasonRaw, WGPUSwiftHandle errHandle) mutable {
            ScopedWGPUSwiftHandle scopedErr { errHandle };
            if (pHandle)
                callback(Ref<RenderPipeline>(SwiftRenderPipelineAdapter::create(pHandle)));
            else {
                auto errStr = scopedErr.copyString();
                callback(makeUnexpected(PipelineError { static_cast<PipelineErrorReason>(reasonRaw), errStr.isEmpty() ? "Failed to create render pipeline"_s : WTF::move(errStr) }));
            }
        });
        wgpuSwiftDeviceCreateRenderPipelineAsync(m_handle.get(), encodeRenderPipelineRequest(desc).get(), cbCtx, invokePipelineCallback);
    }

    void createRenderPipelineWithPipelineLayoutFromPipelineAsync(const RenderPipelineDescriptor& desc, const RenderPipeline&, CompletionHandler<void(std::expected<Ref<RenderPipeline>, PipelineError>&&)>&& callback) final
    {
        createRenderPipelineAsync(desc, WTF::move(callback));
    }

    RefPtr<CommandEncoder> createCommandEncoder(const CommandEncoderDescriptor& desc) final
    {
        return SwiftCommandEncoderAdapter::create(wgpuSwiftDeviceCreateCommandEncoder(m_handle.get(), makeStringHandle(desc.label).get()));
    }

    RefPtr<RenderBundleEncoder> createRenderBundleEncoder(const RenderBundleEncoderDescriptor& desc) final
    {
        ByteWriter writer { 64 + desc.colorFormats.size() * 4 };
        writer.writeString(desc.label);
        writer.writeU32(static_cast<uint32_t>(desc.colorFormats.size()));
        for (const auto& f : desc.colorFormats)
            writer.writeI32(f ? static_cast<int32_t>(*f) : -1);
        writer.writeBool(desc.depthStencilFormat.has_value());
        writer.writeU8(desc.depthStencilFormat ? static_cast<uint8_t>(*desc.depthStencilFormat) : 0);
        writer.writeU32(desc.sampleCount);
        writer.writeBool(desc.depthReadOnly);
        writer.writeBool(desc.stencilReadOnly);
        return SwiftRenderBundleEncoderAdapter::create(wgpuSwiftDeviceCreateRenderBundleEncoder(m_handle.get(), writer.toHandle().get()));
    }

    RefPtr<QuerySet> createQuerySet(const QuerySetDescriptor& desc) final
    {
        return SwiftQuerySetAdapter::create(wgpuSwiftDeviceCreateQuerySet(m_handle.get(), makeStringHandle(desc.label).get(), static_cast<uint8_t>(desc.type), desc.count));
    }

    RefPtr<XRBinding> createXRBinding() final { return SwiftXRBindingAdapter::create(wgpuSwiftDeviceCreateXRBinding(m_handle.get()), *this); }

    void pushErrorScope(ErrorFilter filter) final { wgpuSwiftDevicePushErrorScope(m_handle.get(), static_cast<uint8_t>(filter)); }

    void popErrorScope(CompletionHandler<void(bool, std::optional<Error>&&)>&& callback) final
    {
        uint64_t cbCtx = popErrorScopeCallbacks().insert([callback = WTF::move(callback)](bool ok, bool hasError, uint8_t typeRaw, WGPUSwiftHandle msgHandle) mutable {
            ScopedWGPUSwiftHandle scopedMsg { msgHandle };
            if (hasError)
                callback(ok, Error { static_cast<ErrorType>(typeRaw), scopedMsg.copyString() });
            else
                callback(ok, std::nullopt);
        });
        wgpuSwiftDevicePopErrorScope(m_handle.get(), cbCtx, invokePopErrorScopeCallback);
    }

    void setUncapturedErrorCallback(Function<void(Error&&)>&& callback) final
    {
        uint64_t oldID = std::exchange(m_uncapturedErrorCallbackID, 0);
        if (!callback) {
            wgpuSwiftDeviceSetUncapturedErrorCallback(m_handle.get(), 0, nullptr);
            uncapturedErrorCallbacks().remove(oldID);
            return;
        }
        uint64_t newID = uncapturedErrorCallbacks().insert(WTF::move(callback));
        m_uncapturedErrorCallbackID = newID;
        wgpuSwiftDeviceSetUncapturedErrorCallback(m_handle.get(), newID, invokeUncapturedErrorCallback);
        uncapturedErrorCallbacks().remove(oldID);
    }

    void resolveDeviceLostPromise(CompletionHandler<void(DeviceLostReason, String&&)>&& callback) final
    {
        uint64_t cbCtx = deviceLostCallbacks().insert([callback = WTF::move(callback)](uint8_t reasonRaw, WGPUSwiftHandle msgHandle) mutable {
            ScopedWGPUSwiftHandle scopedMsg { msgHandle };
            callback(static_cast<DeviceLostReason>(reasonRaw), scopedMsg.copyString());
        });
        wgpuSwiftDeviceResolveDeviceLost(m_handle.get(), cbCtx, invokeDeviceLostCallback);
    }

    bool isLost() const final { return wgpuSwiftDeviceIsLost(m_handle.get()); }
    void pauseAllErrorReporting(bool pause) final { wgpuSwiftDevicePauseErrorReporting(m_handle.get(), pause); }

    RefPtr<BindGroup> createInvalidBindGroup() final { return SwiftBindGroupAdapter::create(wgpuSwiftDeviceCreateInvalid(m_handle.get(), 0, 0)); }
    RefPtr<BindGroupLayout> createInvalidBindGroupLayout() final { return SwiftBindGroupLayoutAdapter::create(wgpuSwiftDeviceCreateInvalid(m_handle.get(), 1, 0)); }
    RefPtr<Buffer> createInvalidBuffer() final { return SwiftBufferAdapter::create(wgpuSwiftDeviceCreateInvalid(m_handle.get(), 2, 0), *this); }
    RefPtr<CommandBuffer> createInvalidCommandBuffer() final { return SwiftCommandBufferAdapter::create(wgpuSwiftDeviceCreateInvalid(m_handle.get(), 3, 0)); }
    RefPtr<CommandEncoder> createInvalidCommandEncoder() final { return SwiftCommandEncoderAdapter::create(wgpuSwiftDeviceCreateInvalid(m_handle.get(), 4, 0)); }
    RefPtr<ComputePipeline> createInvalidComputePipeline() final { return SwiftComputePipelineAdapter::create(wgpuSwiftDeviceCreateInvalid(m_handle.get(), 5, 0)); }
    RefPtr<PipelineLayout> createInvalidPipelineLayout() final { return SwiftPipelineLayoutAdapter::create(wgpuSwiftDeviceCreateInvalid(m_handle.get(), 6, 0)); }
    RefPtr<QuerySet> createInvalidQuerySet() final { return SwiftQuerySetAdapter::create(wgpuSwiftDeviceCreateInvalid(m_handle.get(), 7, 0)); }
    RefPtr<RenderBundleEncoder> createInvalidRenderBundleEncoder(String&& err) final { return SwiftRenderBundleEncoderAdapter::create(wgpuSwiftDeviceCreateInvalid(m_handle.get(), 8, makeStringHandle(err).get())); }
    RefPtr<RenderPipeline> createInvalidRenderPipeline() final { return SwiftRenderPipelineAdapter::create(wgpuSwiftDeviceCreateInvalid(m_handle.get(), 9, 0)); }
    RefPtr<Sampler> createInvalidSampler() final { return SwiftSamplerAdapter::create(wgpuSwiftDeviceCreateInvalid(m_handle.get(), 10, 0)); }
    RefPtr<ShaderModule> createInvalidShaderModule() final { return SwiftShaderModuleAdapter::create(wgpuSwiftDeviceCreateInvalid(m_handle.get(), 11, 0), *this); }
    RefPtr<Texture> createInvalidTexture() final { return SwiftTextureAdapter::create(wgpuSwiftDeviceCreateInvalid(m_handle.get(), 12, 0), *this); }

    void generateAValidationError(String&& message) final { wgpuSwiftDeviceGenerateValidationError(m_handle.get(), makeStringHandle(message).get()); }
    void setLabel(String&& label) final { wgpuSwiftSetLabel(m_handle.get(), makeStringHandle(label).get()); }
    bool isValid() const final { return wgpuSwiftIsValid(m_handle.get()); }
    bool isSwiftBackend() const final { return true; }

private:
    SwiftDeviceAdapter(WGPUSwiftHandle handle, Adapter& adapter, Instance* instance)
        : m_handle(handle)
        , m_adapter(adapter)
        , m_instance(instance)
        , m_limits(readLimitsFromHandle(wgpuSwiftDeviceLimits(handle)))
    { }
    ScopedWGPUSwiftHandle m_handle;
    const Ref<Adapter> m_adapter;
    const ThreadSafeWeakPtr<Instance> m_instance;
    const Limits m_limits;
    uint64_t m_uncapturedErrorCallbackID { 0 };
};

class SwiftAdapterAdapter final : public Adapter {
public:
    static Ref<SwiftAdapterAdapter> create(WGPUSwiftHandle handle, Instance& instance)
    {
        return adoptRef(*new SwiftAdapterAdapter(handle, instance));
    }

    RefPtr<Instance> instance() const final { return m_instance.get(); }
    Vector<FeatureName> features() const final { return readFeaturesFromHandle(wgpuSwiftAdapterFeatures(m_handle.get())); }
    const Limits& limits() const final { return m_limits; }

    AdapterInfo info() final
    {
        ScopedWGPUSwiftHandle infoH { wgpuSwiftAdapterInfo(m_handle.get()) };
        auto bytes = infoH.copyBytes();
        if (bytes.isEmpty())
            return { };
        ByteReader reader { bytes.span() };
        AdapterInfo out;
        out.name = reader.readString();
        out.isFallbackAdapter = reader.readBool();
        out.subgroupMinSize = reader.readU32();
        out.subgroupMaxSize = reader.readU32();
        out.hasUnifiedMemory = reader.readBool();
        return out;
    }

    bool isXRCompatible() const final { return wgpuSwiftAdapterIsXRCompatible(m_handle.get()); }

    void requestDevice(const DeviceDescriptor& desc, CompletionHandler<void(std::expected<Ref<Device>, String>&&)>&& callback) final
    {
        ByteWriter writer { 256 };
        writer.writeString(desc.label);
        writer.writeU32(static_cast<uint32_t>(desc.requiredFeatures.size()));
        for (auto f : desc.requiredFeatures)
            writer.writeU8(static_cast<uint8_t>(f));
        writer.writeBool(desc.requiredLimits.has_value());
        if (desc.requiredLimits)
            writer.writeLimits(*desc.requiredLimits);

        Ref protectedSelf { *this };
        ThreadSafeWeakPtr<Instance> weakInstance = m_instance;
        uint64_t cbCtx = deviceCallbacks().insert([protectedSelf = WTF::move(protectedSelf), weakInstance = WTF::move(weakInstance), callback = WTF::move(callback)](WGPUSwiftHandle devHandle, WGPUSwiftHandle errHandle) mutable {
            ScopedWGPUSwiftHandle scopedErr { errHandle };
            if (devHandle)
                callback(Ref<Device>(SwiftDeviceAdapter::create(devHandle, protectedSelf.get(), weakInstance.get().get())));
            else {
                auto errStr = scopedErr.copyString();
                callback(makeUnexpected(errStr.isEmpty() ? "Failed to create device"_s : WTF::move(errStr)));
            }
        });
        wgpuSwiftAdapterRequestDevice(m_handle.get(), writer.toHandle().get(), cbCtx, invokeDeviceCallback);
    }

    void setLabel(String&& label) final { wgpuSwiftSetLabel(m_handle.get(), makeStringHandle(label).get()); }
    bool isValid() const final { return wgpuSwiftIsValid(m_handle.get()); }

private:
    SwiftAdapterAdapter(WGPUSwiftHandle handle, Instance& instance)
        : m_handle(handle)
        , m_instance(instance)
        , m_limits(readLimitsFromHandle(wgpuSwiftAdapterLimits(handle)))
    { }
    ScopedWGPUSwiftHandle m_handle;
    const ThreadSafeWeakPtr<Instance> m_instance;
    const Limits m_limits;
};

class SwiftPresentationContextAdapter final : public PresentationContext {
public:
    static Ref<SwiftPresentationContextAdapter> create(WGPUSwiftHandle handle)
    {
        return adoptRef(*new SwiftPresentationContextAdapter(handle));
    }

    void configure(const CanvasConfiguration& config) final
    {
        m_device = config.device.ptr();
        wgpuSwiftPresentationConfigure(
            m_handle.get(),
            checkedSwiftAdapter<SwiftDeviceAdapter>(config.device.get()).handle(),
            static_cast<uint8_t>(config.format),
            config.usage.toRaw(),
            config.width,
            config.height,
            config.reportValidationErrors
        );
    }

    void unconfigure() final
    {
        m_device = nullptr;
        wgpuSwiftPresentationUnconfigure(m_handle.get());
    }

    void present(uint32_t frameIndex) final { wgpuSwiftPresentationPresent(m_handle.get(), frameIndex); }

    RefPtr<Texture> getCurrentTexture(uint32_t frameIndex) final
    {
        if (!m_device)
            return nullptr;
        WGPUSwiftHandle h = wgpuSwiftPresentationGetCurrentTexture(m_handle.get(), frameIndex);
        return h ? RefPtr<Texture>(SwiftTextureAdapter::create(h, *m_device)) : nullptr;
    }

    void renderBufferWasReplaced(uint32_t frameIndex) final { wgpuSwiftPresentationRenderBufferWasReplaced(m_handle.get(), frameIndex); }
    Seconds lastFrameGPUCost() const final { return Seconds(wgpuSwiftPresentationLastFrameGPUCost(m_handle.get())); }
    Seconds lastFramePresentStall() const final { return Seconds(wgpuSwiftPresentationLastFramePresentStall(m_handle.get())); }
    bool copyRenderBuffer(uint32_t bufferIndex, IOSurfaceRef destination, RenderBufferCopyColorSpace) final
    {
        return wgpuSwiftPresentationCopyRenderBuffer(m_handle.get(), bufferIndex, makeIOSurfaceHandle(destination).get());
    }
    void setLabel(String&& label) final { wgpuSwiftSetLabel(m_handle.get(), makeStringHandle(label).get()); }
    bool isValid() const final { return wgpuSwiftIsValid(m_handle.get()); }

private:
    explicit SwiftPresentationContextAdapter(WGPUSwiftHandle handle)
        : m_handle(handle)
    { }
    ScopedWGPUSwiftHandle m_handle;
    RefPtr<Device> m_device;
};

class SwiftInstanceAdapter final : public Instance {
public:
    static Ref<SwiftInstanceAdapter> create(InstanceDescriptor&& desc)
    {
        return adoptRef(*new SwiftInstanceAdapter(WTF::move(desc)));
    }

    ~SwiftInstanceAdapter() final
    {
        wgpuSwiftInstanceDestroy(m_handle.get());
        m_handle.reset();
        scheduleWorkCallbacks().remove(m_scheduleWorkID);
    }

    DispatchEventsResult dispatchEvents(Seconds timeout) final
    {
        return static_cast<DispatchEventsResult>(wgpuSwiftInstanceDispatchEvents(m_handle.get(), timeout.value()));
    }

    void requestAdapter(const RequestAdapterOptions& options, CompletionHandler<void(RefPtr<Adapter>&&)>&& callback) final
    {
        Ref protectedSelf { *this };
        uint64_t cbCtx = handleCallbacks().insert([protectedSelf = WTF::move(protectedSelf), callback = WTF::move(callback)](WGPUSwiftHandle adapterHandle) mutable {
            if (adapterHandle)
                callback(SwiftAdapterAdapter::create(adapterHandle, protectedSelf.get()));
            else
                callback(nullptr);
        });
        wgpuSwiftInstanceRequestAdapter(
            m_handle.get(),
            options.powerPreference.has_value(),
            options.powerPreference ? static_cast<uint8_t>(*options.powerPreference) : 0,
            options.forceFallbackAdapter,
            options.xrCompatible,
            cbCtx,
            invokeHandleCallback
        );
    }

    RefPtr<PresentationContext> createPresentationContext(const PresentationContextDescriptor& desc) final
    {
        WGPUSwiftHandle ctxHandle = wgpuSwiftInstanceCreatePresentationContext(m_handle.get());
        if (desc.registerCompositorIntegration) {
            // Generational UInt64 handle acts as a deterministic weak reference:
            // once SwiftPresentationContextAdapter releases ctxHandle, later calls safely no-op.
            desc.registerCompositorIntegration(
                [ctxHandle](std::span<const IOSurfaceRef> surfaces) {
                    wgpuSwiftPresentationBeginUpdatingIOSurfaces(ctxHandle, static_cast<int64_t>(surfaces.size()));
                    for (IOSurfaceRef s : surfaces)
                        wgpuSwiftPresentationAppendIOSurface(ctxHandle, makeIOSurfaceHandle(s).get());
                    wgpuSwiftPresentationFinishUpdatingIOSurfaces(ctxHandle);
                },
                [ctxHandle](CompletionHandler<void()>&& done) {
                    uint64_t cbCtx = voidCallbacks().insert(WTF::move(done));
                    wgpuSwiftPresentationWaitForSubmittedWork(ctxHandle, cbCtx, invokeVoidCallback);
                },
                [ctxHandle](uint32_t idx, IOSurfaceRef s) {
                    wgpuSwiftPresentationReplaceIOSurface(ctxHandle, idx, makeIOSurfaceHandle(s).get());
                }
            );
        }
        return SwiftPresentationContextAdapter::create(ctxHandle);
    }

    void setLabel(String&& label) final { wgpuSwiftSetLabel(m_handle.get(), makeStringHandle(label).get()); }
    bool isValid() const final { return wgpuSwiftIsValid(m_handle.get()); }
    void destroy() final { wgpuSwiftInstanceDestroy(m_handle.get()); }

private:
    explicit SwiftInstanceAdapter(InstanceDescriptor&& desc)
    {
        if (desc.scheduleWork) {
            m_scheduleWorkID = scheduleWorkCallbacks().insert(WTF::move(desc.scheduleWork));
            m_handle.reset(wgpuSwiftInstanceCreate(m_scheduleWorkID, invokeScheduleWorkCallback));
        } else
            m_handle.reset(wgpuSwiftInstanceCreate(0, nullptr));
    }

    ScopedWGPUSwiftHandle m_handle;
    uint64_t m_scheduleWorkID { 0 };
};

Ref<Instance> createInstance(InstanceDescriptor&& descriptor)
{
    return SwiftInstanceAdapter::create(WTF::move(descriptor));
}

Ref<PresentationContext> createCoreAnimationPresentationContext(CAMetalLayer* layer)
{
    if (!layer) {
        ScopedWGPUSwiftHandle inst { wgpuSwiftInstanceCreate(0, nullptr) };
        return SwiftPresentationContextAdapter::create(wgpuSwiftInstanceCreatePresentationContext(inst.get()));
    }
    return SwiftPresentationContextAdapter::create(wgpuSwiftBoxCocoaObject(1, (__bridge const void*)layer));
}

} // namespace WebGPU::SwiftAdapter

#endif // ENABLE(WEBGPU_SWIFT)
