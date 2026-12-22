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
 * PURPOSE ARE DISCLAIMED.  IN NO EVENT SHALL APPLE INC. OR
 * CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL,
 * EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO,
 * PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR
 * PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY
 * OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
 * OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

#include "config.h"
#include "WGSLSwiftBridge.h"

#if ENABLE(WEBGPU_SWIFT)

#include "WGSLShaderModule.h"
#include "WGSLSwiftCAPI.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cstring>
#include <limits>
#include <ranges>
#include <utility>
#include <wtf/Assertions.h>
#include <wtf/Borrow.h>
#include <wtf/EnumTraits.h>
#include <wtf/StdLibExtras.h>
#include <wtf/text/StringView.h>

static_assert(sizeof(uintptr_t) == sizeof(WGSLSwiftHandle), "WGSLSwiftHandle must fit in opaque pointer slot");

namespace WGSL {

namespace {

static WGSLSwiftHandle createSwiftBytesHandle(std::span<const uint8_t> raw)
{
    WGSLSwiftHandle handle = wgslSwiftBytesCreate(static_cast<uint64_t>(raw.size()));
    size_t offset = 0;
    while (offset < raw.size()) {
        size_t chunk = std::min<size_t>(64, raw.size() - offset);
        std::array<uint64_t, 8> words { };
        memcpySpan(asMutableByteSpan(std::span { words }).first(chunk), raw.subspan(offset, chunk));
        wgslSwiftBytesAppend8Words(handle, words[0], words[1], words[2], words[3], words[4], words[5], words[6], words[7], static_cast<uint32_t>(chunk));
        offset += chunk;
    }
    return handle;
}

class ScopedWGSLBytesHandle {
public:
    explicit ScopedWGSLBytesHandle(WGSLSwiftHandle handle)
        : m_handle(handle)
    {
    }

    ~ScopedWGSLBytesHandle()
    {
        if (m_handle)
            wgslSwiftReleaseHandle(m_handle);
    }

    ScopedWGSLBytesHandle(const ScopedWGSLBytesHandle&) = delete;
    ScopedWGSLBytesHandle& operator=(const ScopedWGSLBytesHandle&) = delete;

    WGSLSwiftHandle get() const { return m_handle; }

    Vector<uint8_t> copyBytes() const
    {
        if (!m_handle)
            return { };
        uint64_t len = wgslSwiftBytesLength(m_handle);
        if (!len)
            return { };
        Vector<uint8_t> out(static_cast<size_t>(len));
        auto outSpan = out.mutableSpan();
        for (uint64_t offset = 0; offset < len; offset += 8) {
            uint64_t word = wgslSwiftBytesReadWord(m_handle, offset);
            size_t chunk = static_cast<size_t>(std::min<uint64_t>(8, len - offset));
            memcpySpan(outSpan.subspan(static_cast<size_t>(offset), chunk), asByteSpan(word).first(chunk));
        }
        return out;
    }

private:
    WGSLSwiftHandle m_handle { 0 };
};

class ByteWriter {
public:
    explicit ByteWriter(size_t capacity = 256)
    {
        m_bytes.reserveInitialCapacity(capacity);
    }

    void writeU8(uint8_t v) { m_bytes.append(v); }
    void writeBool(bool v) { m_bytes.append(v ? 1 : 0); }

    void writeU16(uint16_t v)
    {
        m_bytes.append(static_cast<uint8_t>(v & 0xFF));
        m_bytes.append(static_cast<uint8_t>((v >> 8) & 0xFF));
    }

    void writeU32(uint32_t v)
    {
        m_bytes.append(static_cast<uint8_t>(v & 0xFF));
        m_bytes.append(static_cast<uint8_t>((v >> 8) & 0xFF));
        m_bytes.append(static_cast<uint8_t>((v >> 16) & 0xFF));
        m_bytes.append(static_cast<uint8_t>((v >> 24) & 0xFF));
    }

    void writeU64(uint64_t v)
    {
        writeU32(static_cast<uint32_t>(v & 0xFFFFFFFFu));
        writeU32(static_cast<uint32_t>(v >> 32));
    }

    void writeI64(int64_t v) { writeU64(std::bit_cast<uint64_t>(v)); }
    void writeF64(double v) { writeU64(std::bit_cast<uint64_t>(v)); }

    void writeBytes(std::span<const uint8_t> raw)
    {
        writeU32(static_cast<uint32_t>(raw.size()));
        m_bytes.append(raw);
    }

    void writeString(StringImpl* str)
    {
        if (!str || !str->length()) {
            writeU32(0);
            return;
        }
        auto result = tryGetUTF8([&](std::span<const char8_t> utf8) -> bool {
            auto bytes = byteCast<uint8_t>(utf8);
            writeU32(static_cast<uint32_t>(bytes.size()));
            m_bytes.append(bytes);
            return true;
        }, StringView { str });
        if (!result)
            writeU32(0);
    }

    void writeString(const String& str)
    {
        writeString(str.impl());
    }

    ScopedWGSLBytesHandle toHandle() const
    {
        return ScopedWGSLBytesHandle { createSwiftBytesHandle(m_bytes.span()) };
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

    uint16_t readU16()
    {
        if (m_offset + 2 > m_bytes.size())
            return 0;
        uint16_t v = static_cast<uint16_t>(m_bytes[m_offset]) | (static_cast<uint16_t>(m_bytes[m_offset + 1]) << 8);
        m_offset += 2;
        return v;
    }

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

    int64_t readI64() { return std::bit_cast<int64_t>(readU64()); }
    double readF64() { return std::bit_cast<double>(readU64()); }

    std::span<const uint8_t> readBytes()
    {
        uint32_t len = readU32();
        if (!len || m_offset + len > m_bytes.size())
            return { };
        auto slice = m_bytes.subspan(m_offset, len);
        m_offset += len;
        return slice;
    }

    String readString()
    {
        auto raw = readBytes();
        if (raw.empty())
            return emptyString();
        return String::fromUTF8(byteCast<char8_t>(raw));
    }

    CompilationMessage readDiagnostic()
    {
        auto msg = readString();
        uint32_t line = readU32();
        uint32_t lineOffset = readU32();
        uint32_t offset = readU32();
        uint32_t length = readU32();
        return CompilationMessage { msg.releaseImpl(), SourceSpan(line, lineOffset, offset, length) };
    }

private:
    std::span<const uint8_t> m_bytes;
    size_t m_offset { 0 };
};

static void* handleToOpaque(WGSLSwiftHandle handle)
{
    return reinterpret_cast<void*>(static_cast<uintptr_t>(handle));
}

static WGSLSwiftHandle opaqueToHandle(void* ptr)
{
    return static_cast<WGSLSwiftHandle>(reinterpret_cast<uintptr_t>(ptr));
}

static ScopedWGSLBytesHandle makeKeyBytesHandle(std::span<const uint8_t> raw)
{
    return ScopedWGSLBytesHandle { createSwiftBytesHandle(raw) };
}

static ScopedWGSLBytesHandle makeASCIILiteralHandle(ASCIILiteral literal)
{
    return makeKeyBytesHandle(byteCast<uint8_t>(literal.span8()));
}

static uint16_t halfToBits(half h)
{
#if HAVE(FP16_HALF_SUPPORT)
    return std::bit_cast<uint16_t>(h);
#else
    return std::bit_cast<uint16_t>(h.value);
#endif
}

static half bitsToHalf(uint16_t bits)
{
#if HAVE(FP16_HALF_SUPPORT)
    return std::bit_cast<half>(bits);
#else
    half h { };
    h.value = std::bit_cast<half::f16>(bits);
    return h;
#endif
}

static void writeConstants(ByteWriter& writer, const HashMap<RefPtr<StringImpl>, ConstantValue>& constants)
{
    writer.writeU32(static_cast<uint32_t>(constants.size()));
    for (const auto& [key, val] : borrow(constants)) {
        writer.writeString(key.get());
        uint8_t kind = 255;
        int64_t intVal = 0;
        uint64_t uintVal = 0;
        double floatVal = 0;
        uint16_t halfBits = 0;
        WTF::switchOn(val,
            [&](bool b) {
                kind = 0;
                intVal = b ? 1 : 0;
            },
            [&](int32_t i) {
                kind = 1;
                intVal = i;
            },
            [&](uint32_t u) {
                kind = 2;
                uintVal = u;
            },
            [&](float f) {
                kind = 3;
                floatVal = f;
            },
            [&](half h) {
                kind = 4;
                halfBits = halfToBits(h);
                floatVal = static_cast<double>(h);
            },
            [&](int64_t i) {
                kind = 5;
                intVal = i;
            },
            [&](double d) {
                kind = 6;
                floatVal = d;
            },
            [&](const auto&) {
                kind = 255;
            });
        writer.writeU8(kind);
        writer.writeI64(intVal);
        writer.writeU64(uintVal);
        writer.writeF64(floatVal);
        writer.writeU16(halfBits);
    }
}

static Types::Primitive::Kind decodePrimitiveKind(uint8_t raw)
{
    switch (raw) {
    case 0: return Types::Primitive::I32;
    case 1: return Types::Primitive::U32;
    case 2: return Types::Primitive::F16;
    case 3: return Types::Primitive::F32;
    case 4: return Types::Primitive::Bool;
    default: return Types::Primitive::F32;
    }
}

} // namespace

static std::atomic<int> s_swiftEnabledOverride { -1 };

void setSwiftEnabled(bool enabled)
{
    s_swiftEnabledOverride.store(enabled ? 1 : 0, std::memory_order_relaxed);
}

void purgeCaches()
{
    wgslSwiftPurgeCaches();
}

void setSwiftEnabledForTesting(std::optional<bool> enabled)
{
    if (!enabled.has_value())
        s_swiftEnabledOverride.store(-1, std::memory_order_relaxed);
    else
        s_swiftEnabledOverride.store(*enabled ? 1 : 0, std::memory_order_relaxed);
}

bool isSwiftEnabled()
{
#if defined(ENABLE_LIBFUZZER) && ENABLE_LIBFUZZER && defined(ASAN_ENABLED) && ASAN_ENABLED
    return wgslSwiftIsImplemented();
#else
    int overrideValue = s_swiftEnabledOverride.load(std::memory_order_relaxed);
    if (overrideValue >= 0)
        return static_cast<bool>(overrideValue) && wgslSwiftIsImplemented();

    static bool enabled = [] {
        if (!wgslSwiftIsImplemented())
            return false;

        int8_t pref = wgslSwiftReadUserDefaultBool(makeASCIILiteralHandle("WebKitDebugWebGPUSwiftEnabled"_s).get());
        if (pref >= 0)
            return static_cast<bool>(pref);

        pref = wgslSwiftReadUserDefaultBool(makeASCIILiteralHandle("WebKitWebGPUSwiftEnabled"_s).get());
        if (pref >= 0)
            return static_cast<bool>(pref);

        return true;
    }();
    return enabled;
#endif
}

namespace SwiftBridge {

// Verify C++ enum widths and raw values match Source/WebGPU/WGSL/Swift/WGSLEnums.swift.
static_assert(sizeof(ShaderStage) == sizeof(uint8_t));
static_assert(sizeof(OptionSet<ShaderStage>::StorageType) == sizeof(uint8_t));
static_assert(std::to_underlying(ShaderStage::Vertex) == 1);
static_assert(std::to_underlying(ShaderStage::Fragment) == 2);
static_assert(std::to_underlying(ShaderStage::Compute) == 4);

static_assert(sizeof(Extension) == sizeof(uint8_t));
static_assert(sizeof(OptionSet<Extension>::StorageType) == sizeof(uint8_t));
static_assert(std::to_underlying(Extension::ClipDistances) == 1);
static_assert(std::to_underlying(Extension::F16) == 2);
static_assert(std::to_underlying(Extension::PrimitiveIndex) == 4);
static_assert(std::to_underlying(Extension::Subgroups) == 8);
static_assert(std::to_underlying(Extension::DualSourceBlending) == 16);

static_assert(sizeof(InterpolationType) == sizeof(uint8_t));
static_assert(!std::to_underlying(InterpolationType::Flat));
static_assert(std::to_underlying(InterpolationType::Linear) == 1);
static_assert(std::to_underlying(InterpolationType::Perspective) == 2);

static_assert(sizeof(InterpolationSampling) == sizeof(uint8_t));
static_assert(!std::to_underlying(InterpolationSampling::Center));
static_assert(std::to_underlying(InterpolationSampling::Centroid) == 1);
static_assert(std::to_underlying(InterpolationSampling::Either) == 2);
static_assert(std::to_underlying(InterpolationSampling::First) == 3);
static_assert(std::to_underlying(InterpolationSampling::Sample) == 4);

static_assert(sizeof(BufferBindingType) == sizeof(uint8_t));
static_assert(!std::to_underlying(BufferBindingType::Uniform));
static_assert(std::to_underlying(BufferBindingType::Storage) == 1);
static_assert(std::to_underlying(BufferBindingType::ReadOnlyStorage) == 2);

static_assert(sizeof(SamplerBindingType) == sizeof(uint8_t));
static_assert(!std::to_underlying(SamplerBindingType::Filtering));
static_assert(std::to_underlying(SamplerBindingType::NonFiltering) == 1);
static_assert(std::to_underlying(SamplerBindingType::Comparison) == 2);

static_assert(sizeof(TextureSampleType) == sizeof(uint8_t));
static_assert(!std::to_underlying(TextureSampleType::Float));
static_assert(std::to_underlying(TextureSampleType::UnfilterableFloat) == 1);
static_assert(std::to_underlying(TextureSampleType::Depth) == 2);
static_assert(std::to_underlying(TextureSampleType::SignedInt) == 3);
static_assert(std::to_underlying(TextureSampleType::UnsignedInt) == 4);

static_assert(sizeof(TextureViewDimension) == sizeof(uint8_t));
static_assert(!std::to_underlying(TextureViewDimension::OneDimensional));
static_assert(std::to_underlying(TextureViewDimension::TwoDimensional) == 1);
static_assert(std::to_underlying(TextureViewDimension::TwoDimensionalArray) == 2);
static_assert(std::to_underlying(TextureViewDimension::Cube) == 3);
static_assert(std::to_underlying(TextureViewDimension::CubeArray) == 4);
static_assert(std::to_underlying(TextureViewDimension::ThreeDimensional) == 5);

static_assert(sizeof(StorageTextureAccess) == sizeof(uint8_t));
static_assert(!std::to_underlying(StorageTextureAccess::WriteOnly));
static_assert(std::to_underlying(StorageTextureAccess::ReadOnly) == 1);
static_assert(std::to_underlying(StorageTextureAccess::ReadWrite) == 2);

static_assert(sizeof(TexelFormat) == sizeof(uint8_t));
static_assert(!std::to_underlying(TexelFormat::BGRA8unorm));
static_assert(std::to_underlying(TexelFormat::RGBA8unorm) == 39);

static_assert(sizeof(Reflection::SpecializationConstantType) == sizeof(uint8_t));
static_assert(!std::to_underlying(Reflection::SpecializationConstantType::Boolean));
static_assert(std::to_underlying(Reflection::SpecializationConstantType::Float) == 1);
static_assert(std::to_underlying(Reflection::SpecializationConstantType::Int) == 2);
static_assert(std::to_underlying(Reflection::SpecializationConstantType::Unsigned) == 3);
static_assert(std::to_underlying(Reflection::SpecializationConstantType::Half) == 4);

bool isAvailable()
{
    return wgslSwiftIsImplemented();
}

Variant<SuccessfulCheck, FailedCheck> staticCheck(StringImpl* wgsl, const Configuration& configuration)
{
    String wgslString { wgsl };
    ByteWriter writer { wgslString.length() + 128 };
    writer.writeBool(wgslString.is8Bit());
    if (wgslString.is8Bit())
        writer.writeBytes(byteCast<uint8_t>(wgslString.span8()));
    else
        writer.writeBytes(asBytes(wgslString.span16()));

    writer.writeU32(configuration.maxBuffersPlusVertexBuffersForVertexStage);
    writer.writeU32(configuration.maxBuffersForFragmentStage);
    writer.writeU32(configuration.maxBuffersForComputeStage);
    writer.writeU32(configuration.maximumCombinedWorkgroupVariablesSize);
    writer.writeBool(configuration.supportedExtensions.has_value());
    writer.writeU32(configuration.supportedExtensions ? configuration.supportedExtensions->toRaw() : 0);
    bool disableCaching = false;
#if defined(ENABLE_LIBFUZZER) && ENABLE_LIBFUZZER
    disableCaching = true;
#endif
    writer.writeBool(disableCaching);
    if (!configuration.supportedExtensions.has_value() && !configuration.supportedFeatures.isEmpty()) {
        writer.writeU32(static_cast<uint32_t>(configuration.supportedFeatures.size()));
        for (const auto& feature : configuration.supportedFeatures)
            writer.writeString(feature.get());
    } else
        writer.writeU32(0);

    auto reqHandle = writer.toHandle();
    ScopedWGSLBytesHandle resHandle { wgslSwiftStaticCheck(reqHandle.get()) };
    auto resBytes = resHandle.copyBytes();
    ByteReader reader { resBytes.span() };

    WGSLSwiftHandle moduleHandle = reader.readU64();
    uint32_t errorCount = reader.readU32();
    Vector<Error> errors;
    errors.reserveInitialCapacity(errorCount);
    for (uint32_t i = 0; i < errorCount; ++i)
        errors.append(reader.readDiagnostic());

    uint32_t warningCount = reader.readU32();
    Vector<Warning> warnings;
    warnings.reserveInitialCapacity(warningCount);
    for (uint32_t i = 0; i < warningCount; ++i)
        warnings.append(reader.readDiagnostic());

    if (!moduleHandle || !errors.isEmpty()) {
        if (moduleHandle)
            wgslSwiftReleaseHandle(moduleHandle);
        return Variant<SuccessfulCheck, FailedCheck>(WTF::InPlaceType<FailedCheck>, WTF::move(errors), WTF::move(warnings));
    }

    uint32_t epCount = reader.readU32();
    Vector<SwiftEntryPointStaticMetadata> entryPoints;
    entryPoints.reserveInitialCapacity(epCount);
    for (uint32_t i = 0; i < epCount; ++i) {
        SwiftEntryPointStaticMetadata meta;
        meta.originalName = reader.readString();
        meta.stage = static_cast<ShaderStage>(reader.readU8());
        meta.clipDistancesCount = reader.readU32();
        uint32_t flags = reader.readU32();
        meta.usesFrontFacingInInput = static_cast<bool>(flags & (1u << 0));
        meta.usesSampleIndexInInput = static_cast<bool>(flags & (1u << 1));
        meta.usesSampleMaskInInput = static_cast<bool>(flags & (1u << 2));
        meta.usesSampleMaskInOutput = static_cast<bool>(flags & (1u << 3));
        meta.usesFragDepth = static_cast<bool>(flags & (1u << 4));
        meta.usesDualSourceBlending = static_cast<bool>(flags & (1u << 5));
        meta.usesPrimitiveIndexInInput = static_cast<bool>(flags & (1u << 6));
        meta.usesSubgroupInvocationIdInInput = static_cast<bool>(flags & (1u << 7));
        meta.usesSubgroupSizeInInput = static_cast<bool>(flags & (1u << 8));

        uint32_t locCount = reader.readU32();
        for (uint32_t j = 0; j < locCount; ++j) {
            uint8_t kind = reader.readU8();
            SwiftEntryPointLocationInfo info;
            info.location = reader.readU32();
            info.primitiveKind = decodePrimitiveKind(reader.readU8());
            info.vectorSize = reader.readU8();
            bool hasInterp = reader.readBool();
            uint8_t interpType = reader.readU8();
            uint8_t interpSampling = reader.readU8();
            if (hasInterp)
                info.interpolation = AST::Interpolation { static_cast<InterpolationType>(interpType), static_cast<InterpolationSampling>(interpSampling) };
            switch (kind) {
            case 0: meta.vertexStageIn.append(info); break;
            case 1: meta.vertexOutputs.append(info); break;
            case 2: meta.fragmentInputs.append(info); break;
            case 3: meta.fragmentOutputs.append(info); break;
            default: break;
            }
        }
        entryPoints.append(WTF::move(meta));
    }

    auto shaderModule = makeUniqueRef<ShaderModule>(ShaderModule::SwiftBackedTag::SwiftBacked, wgsl, configuration);
    shaderModule->attachSwiftModule(handleToOpaque(moduleHandle), WTF::move(entryPoints));
    return Variant<SuccessfulCheck, FailedCheck>(WTF::InPlaceType<SuccessfulCheck>, WTF::move(warnings), WTF::move(shaderModule));
}

Variant<PrepareResult, Error> prepare(ShaderModule& shaderModule, const HashMap<RefPtr<StringImpl>, PipelineLayout*>& pipelineLayouts)
{
    RELEASE_ASSERT(shaderModule.isSwiftBacked());
    WGSLSwiftHandle moduleHandle = opaqueToHandle(shaderModule.swiftModule());
    RELEASE_ASSERT(moduleHandle);

    static constexpr uint32_t kNullOpt = std::numeric_limits<uint32_t>::max();
    auto encodeOpt = [](std::optional<uint32_t> opt) -> uint32_t {
        return opt.value_or(kNullOpt);
    };
    auto decodeOpt = [](uint32_t v) -> std::optional<uint32_t> {
        return v == kNullOpt ? std::nullopt : std::optional<uint32_t>(v);
    };

    Vector<std::pair<String, PipelineLayout*>> sortedLayouts;
    sortedLayouts.reserveInitialCapacity(pipelineLayouts.size());
    for (const auto& [name, layout] : borrow(pipelineLayouts))
        sortedLayouts.append({ String { name.get() }, layout });
    std::ranges::sort(sortedLayouts, [](const auto& a, const auto& b) {
        return codePointCompareLessThan(a.first, b.first);
    });

    ByteWriter writer { 512 };
    writer.writeU32(static_cast<uint32_t>(sortedLayouts.size()));
    Vector<PipelineLayout*> layoutPtrs;
    layoutPtrs.reserveInitialCapacity(sortedLayouts.size());
    Vector<Vector<Vector<size_t>>> entryOrderMaps;
    entryOrderMaps.reserveInitialCapacity(sortedLayouts.size());

    for (const auto& [name, layout] : borrow(sortedLayouts)) {
        layoutPtrs.append(layout);
        Vector<Vector<size_t>> layoutEntryMaps;
        writer.writeString(name);
        writer.writeBool(layout != nullptr);
        if (layout) {
            Borrow bindGroupLayouts { layout->bindGroupLayouts };
            writer.writeU32(static_cast<uint32_t>(bindGroupLayouts->size()));
            layoutEntryMaps.reserveInitialCapacity(bindGroupLayouts->size());
            for (size_t groupIdx = 0; groupIdx < bindGroupLayouts->size(); ++groupIdx) {
                const auto& bgl = bindGroupLayouts[groupIdx];
                Borrow bglEntries { bgl.entries };
                writer.writeU32(static_cast<uint32_t>(groupIdx));
                writer.writeU32(static_cast<uint32_t>(bglEntries->size()));

                Vector<size_t> sortedEntryIndices;
                sortedEntryIndices.reserveInitialCapacity(bglEntries->size());
                for (size_t entryIdx = 0; entryIdx < bglEntries->size(); ++entryIdx)
                    sortedEntryIndices.append(entryIdx);
                std::ranges::sort(sortedEntryIndices, [&](size_t a, size_t b) {
                    if (bglEntries[a].binding != bglEntries[b].binding)
                        return bglEntries[a].binding < bglEntries[b].binding;
                    return a < b;
                });

                for (size_t entryIdx : borrow(sortedEntryIndices)) {
                    const auto& entry = bglEntries[entryIdx];
                    uint8_t bindingKind = 4;
                    uint8_t bufferType = 0;
                    bool hasDynamicOffset = false;
                    uint64_t minBindingSize = 0;
                    uint8_t samplerType = 0;
                    uint8_t textureSampleType = 0;
                    uint8_t viewDimension = 0;
                    bool multisampled = false;
                    uint8_t storageAccess = 0;
                    uint8_t texelFormat = 0;
                    WTF::switchOn(entry.bindingMember,
                        [&](const BufferBindingLayout& b) {
                            bindingKind = 0;
                            bufferType = std::to_underlying(b.type);
                            hasDynamicOffset = b.hasDynamicOffset;
                            minBindingSize = b.minBindingSize;
                        },
                        [&](const SamplerBindingLayout& s) {
                            bindingKind = 1;
                            samplerType = std::to_underlying(s.type);
                        },
                        [&](const TextureBindingLayout& t) {
                            bindingKind = 2;
                            textureSampleType = std::to_underlying(t.sampleType);
                            viewDimension = std::to_underlying(t.viewDimension);
                            multisampled = t.multisampled;
                        },
                        [&](const StorageTextureBindingLayout& st) {
                            bindingKind = 3;
                            storageAccess = std::to_underlying(st.access);
                            texelFormat = std::to_underlying(st.format);
                            viewDimension = std::to_underlying(st.viewDimension);
                        },
                        [&](const ExternalTextureBindingLayout&) {
                            bindingKind = 4;
                        });
                    writer.writeU32(entry.binding);
                    writer.writeU32(0); // webBinding
                    writer.writeU8(entry.visibility.toRaw());
                    writer.writeU8(bindingKind);
                    writer.writeU8(bufferType);
                    writer.writeBool(hasDynamicOffset);
                    writer.writeU64(minBindingSize);
                    writer.writeU8(samplerType);
                    writer.writeU8(textureSampleType);
                    writer.writeU8(viewDimension);
                    writer.writeBool(multisampled);
                    writer.writeU8(storageAccess);
                    writer.writeU8(texelFormat);
                    writer.writeU32(0); // name (empty)
                    writer.writeU32(encodeOpt(entry.vertexArgumentBufferIndex));
                    writer.writeU32(encodeOpt(entry.vertexArgumentBufferSizeIndex));
                    writer.writeU32(encodeOpt(entry.vertexBufferDynamicOffset));
                    writer.writeU32(encodeOpt(entry.fragmentArgumentBufferIndex));
                    writer.writeU32(encodeOpt(entry.fragmentArgumentBufferSizeIndex));
                    writer.writeU32(encodeOpt(entry.fragmentBufferDynamicOffset));
                    writer.writeU32(encodeOpt(entry.computeArgumentBufferIndex));
                    writer.writeU32(encodeOpt(entry.computeArgumentBufferSizeIndex));
                    writer.writeU32(encodeOpt(entry.computeBufferDynamicOffset));
                }
                layoutEntryMaps.append(WTF::move(sortedEntryIndices));
            }
        } else
            writer.writeU32(0);
        entryOrderMaps.append(WTF::move(layoutEntryMaps));
    }

    auto reqHandle = writer.toHandle();
    ScopedWGSLBytesHandle resHandle { wgslSwiftModulePrepare(moduleHandle, reqHandle.get()) };
    auto resBytes = resHandle.copyBytes();
    ByteReader reader { resBytes.span() };

    WGSLSwiftHandle prepHandle = reader.readU64();
    bool hasError = reader.readBool();
    if (!prepHandle || hasError) {
        if (prepHandle)
            wgslSwiftReleaseHandle(prepHandle);
        if (hasError)
            return { reader.readDiagnostic() };
        return { Error { "WGSL prepare failed"_s, SourceSpan::empty() } };
    }

    uint32_t updateCount = reader.readU32();
    for (uint32_t i = 0; i < updateCount; ++i) {
        uint32_t layoutIndex = reader.readU32();
        uint32_t groupIndex = reader.readU32();
        uint32_t entryIndex = reader.readU32();
        uint64_t newMinBindingSize = reader.readU64();
        if (layoutIndex >= layoutPtrs.size() || layoutIndex >= entryOrderMaps.size())
            continue;
        auto* layout = copy(layoutPtrs[layoutIndex]);
        Borrow borrowedEntryOrderMaps { entryOrderMaps };
        Borrow layoutEntryOrderMap { borrowedEntryOrderMaps[layoutIndex] };
        if (!layout || groupIndex >= layout->bindGroupLayouts.size() || groupIndex >= layoutEntryOrderMap->size())
            continue;
        Borrow bindGroupLayouts { layout->bindGroupLayouts };
        auto& bgl = bindGroupLayouts[groupIndex];
        const auto& entryMap = layoutEntryOrderMap[groupIndex];
        if (entryIndex >= entryMap.size())
            continue;
        size_t originalEntryIndex = entryMap[entryIndex];
        Borrow bglEntries { bgl.entries };
        if (originalEntryIndex >= bglEntries->size())
            continue;
        if (auto* buf = std::get_if<BufferBindingLayout>(&bglEntries[originalEntryIndex].bindingMember))
            buf->minBindingSize = newMinBindingSize;
    }

    uint32_t epCount = reader.readU32();
    HashMap<RefPtr<StringImpl>, Reflection::EntryPointInformation> entryPoints;
    for (uint32_t i = 0; i < epCount; ++i) {
        Reflection::EntryPointInformation info;
        info.originalName = reader.readString().releaseImpl();
        info.mangledName = reader.readString().releaseImpl();
        uint8_t stageRaw = reader.readU8();
        bool invariantIsPresent = reader.readBool();
        uint32_t wgWidthExprId = reader.readU32();
        uint32_t wgHeightExprId = reader.readU32();
        uint32_t wgDepthExprId = reader.readU32();
        switch (static_cast<ShaderStage>(stageRaw)) {
        case ShaderStage::Vertex:
            info.typedEntryPoint = Reflection::Vertex { invariantIsPresent };
            break;
        case ShaderStage::Fragment:
            info.typedEntryPoint = Reflection::Fragment { };
            break;
        case ShaderStage::Compute:
            info.typedEntryPoint = Reflection::Compute { Reflection::WorkgroupSize::fromSwift(wgWidthExprId, wgHeightExprId, wgDepthExprId) };
            break;
        }
        info.sizeForWorkgroupVariables = static_cast<size_t>(reader.readU64());
        info.bindingCount = static_cast<size_t>(reader.readU64());
        info.requiredImmediateSlots = reader.readU64();
        info.immediateSize = reader.readU32();
        info.usesInvariant = reader.readBool();
        info.usesWorkgroupIndex = reader.readBool();
        info.usesGlobalInvocationIndex = reader.readBool();

        uint32_t specCount = reader.readU32();
        for (uint32_t j = 0; j < specCount; ++j) {
            auto key = reader.readString().releaseImpl();
            auto mangled = reader.readString().releaseImpl();
            auto type = static_cast<Reflection::SpecializationConstantType>(reader.readU8());
            info.specializationConstants.add(WTF::move(key), Reflection::SpecializationConstant { WTF::move(mangled), type, nullptr });
        }

        bool hasDefaultLayout = reader.readBool();
        uint32_t groupCount = reader.readU32();
        if (hasDefaultLayout) {
            PipelineLayout layout;
            layout.bindGroupLayouts.reserveInitialCapacity(groupCount);
            for (uint32_t g = 0; g < groupCount; ++g) {
                uint32_t grpNum = reader.readU32();
                uint32_t entryCount = reader.readU32();
                BindGroupLayout bgl { grpNum, { } };
                bgl.entries.reserveInitialCapacity(entryCount);
                for (uint32_t eIdx = 0; eIdx < entryCount; ++eIdx) {
                    BindGroupLayoutEntry entry;
                    entry.binding = reader.readU32();
                    entry.webBinding = reader.readU32();
                    entry.visibility = OptionSet<ShaderStage>::fromRaw(reader.readU8());
                    uint8_t bindingKind = reader.readU8();
                    uint8_t bufferType = reader.readU8();
                    bool hasDynamicOffset = reader.readBool();
                    uint64_t minBindingSize = reader.readU64();
                    uint8_t samplerType = reader.readU8();
                    uint8_t textureSampleType = reader.readU8();
                    uint8_t viewDimension = reader.readU8();
                    bool multisampled = reader.readBool();
                    uint8_t storageAccess = reader.readU8();
                    uint8_t texelFormat = reader.readU8();
                    entry.name = reader.readString().releaseImpl();
                    switch (bindingKind) {
                    case 0:
                        entry.bindingMember = BufferBindingLayout { static_cast<BufferBindingType>(bufferType), hasDynamicOffset, minBindingSize };
                        break;
                    case 1:
                        entry.bindingMember = SamplerBindingLayout { static_cast<SamplerBindingType>(samplerType) };
                        break;
                    case 2:
                        entry.bindingMember = TextureBindingLayout { static_cast<TextureSampleType>(textureSampleType), static_cast<TextureViewDimension>(viewDimension), multisampled };
                        break;
                    case 3:
                        entry.bindingMember = StorageTextureBindingLayout { static_cast<StorageTextureAccess>(storageAccess), static_cast<TexelFormat>(texelFormat), static_cast<TextureViewDimension>(viewDimension) };
                        break;
                    case 4:
                    default:
                        entry.bindingMember = ExternalTextureBindingLayout { };
                        break;
                    }
                    entry.vertexArgumentBufferIndex = decodeOpt(reader.readU32());
                    entry.vertexArgumentBufferSizeIndex = decodeOpt(reader.readU32());
                    entry.vertexBufferDynamicOffset = decodeOpt(reader.readU32());
                    entry.fragmentArgumentBufferIndex = decodeOpt(reader.readU32());
                    entry.fragmentArgumentBufferSizeIndex = decodeOpt(reader.readU32());
                    entry.fragmentBufferDynamicOffset = decodeOpt(reader.readU32());
                    entry.computeArgumentBufferIndex = decodeOpt(reader.readU32());
                    entry.computeArgumentBufferSizeIndex = decodeOpt(reader.readU32());
                    entry.computeBufferDynamicOffset = decodeOpt(reader.readU32());
                    bgl.entries.append(WTF::move(entry));
                }
                layout.bindGroupLayouts.append(WTF::move(bgl));
            }
            info.defaultLayout = WTF::move(layout);
        }

        RefPtr<StringImpl> key = info.originalName;
        entryPoints.add(WTF::move(key), WTF::move(info));
    }

    return { PrepareResult { WTF::move(entryPoints), CompilationScope(shaderModule, handleToOpaque(prepHandle)) } };
}

Variant<RefPtr<StringImpl>, Error> generate(ShaderModule& shaderModule, PrepareResult& prepareResult, HashMap<RefPtr<StringImpl>, ConstantValue>& constantValues, const DeviceState& deviceState)
{
    RELEASE_ASSERT(shaderModule.isSwiftBacked());
    WGSLSwiftHandle prepHandle = opaqueToHandle(prepareResult.compilationScope.swiftPrepareResult());
    RELEASE_ASSERT(prepHandle);

    ByteWriter writer { 128 };
    writer.writeU32(deviceState.appleGPUFamily);
    writer.writeBool(deviceState.shaderValidationEnabled);
    writer.writeBool(deviceState.usesInvariant);
    writer.writeBool(deviceState.applySampleMask);
    writeConstants(writer, constantValues);

    auto reqHandle = writer.toHandle();
    ScopedWGSLBytesHandle resHandle { wgslSwiftPreparedGenerate(prepHandle, reqHandle.get()) };
    auto resBytes = resHandle.copyBytes();
    ByteReader reader { resBytes.span() };

    bool succeeded = reader.readBool();
    if (!succeeded) {
        if (!resBytes.isEmpty())
            return { reader.readDiagnostic() };
        return { Error { "WGSL generate failed"_s, SourceSpan::empty() } };
    }

    auto mslBytes = reader.readBytes();
    uint32_t resolvedCount = reader.readU32();
    HashMap<RefPtr<StringImpl>, ConstantValue> resolvedConstants;
    for (uint32_t i = 0; i < resolvedCount; ++i) {
        auto key = reader.readString().releaseImpl();
        uint8_t kind = reader.readU8();
        int64_t intVal = reader.readI64();
        uint64_t uintVal = reader.readU64();
        double floatVal = reader.readF64();
        uint16_t halfBits = reader.readU16();
        switch (kind) {
        case 0: resolvedConstants.set(WTF::move(key), ConstantValue { static_cast<bool>(intVal) }); break;
        case 1: resolvedConstants.set(WTF::move(key), ConstantValue { static_cast<int32_t>(intVal) }); break;
        case 2: resolvedConstants.set(WTF::move(key), ConstantValue { static_cast<uint32_t>(uintVal) }); break;
        case 3: resolvedConstants.set(WTF::move(key), ConstantValue { static_cast<float>(floatVal) }); break;
        case 4: resolvedConstants.set(WTF::move(key), ConstantValue { bitsToHalf(halfBits) }); break;
        case 5: resolvedConstants.set(WTF::move(key), ConstantValue { intVal }); break;
        case 6: resolvedConstants.set(WTF::move(key), ConstantValue { floatVal }); break;
        default: break;
        }
    }
    constantValues = WTF::move(resolvedConstants);
    return { String::fromUTF8(byteCast<char8_t>(mslBytes)).releaseImpl() };
}

std::optional<EvaluatedWorkgroupSize> evaluateWorkgroupSize(const ShaderModule& shaderModule, const Reflection::WorkgroupSize& workgroupSize, const HashMap<RefPtr<StringImpl>, ConstantValue>& constantValues)
{
    RELEASE_ASSERT(shaderModule.isSwiftBacked());
    WGSLSwiftHandle moduleHandle = opaqueToHandle(shaderModule.swiftModule());
    RELEASE_ASSERT(moduleHandle);

    ByteWriter writer { 64 };
    writeConstants(writer, constantValues);
    auto constHandle = writer.toHandle();

    ScopedWGSLBytesHandle resHandle {
        wgslSwiftModuleEvaluateWorkgroupSize(
            moduleHandle,
            workgroupSize.swiftWidthExprId(),
            workgroupSize.swiftHeightExprId(),
            workgroupSize.swiftDepthExprId(),
            constHandle.get()
        )
    };
    auto resBytes = resHandle.copyBytes();
    if (resBytes.isEmpty())
        return std::nullopt;
    ByteReader reader { resBytes.span() };
    if (!reader.readBool())
        return std::nullopt;
    int64_t width = reader.readI64();
    int64_t height = reader.readI64();
    int64_t depth = reader.readI64();
    return EvaluatedWorkgroupSize { width, height, depth };
}

void releaseShaderModule(void* swiftModule)
{
    if (WGSLSwiftHandle h = opaqueToHandle(swiftModule))
        wgslSwiftReleaseHandle(h);
}

void releasePrepareResult(void* swiftPrepareResult)
{
    if (WGSLSwiftHandle h = opaqueToHandle(swiftPrepareResult))
        wgslSwiftReleaseHandle(h);
}

size_t memoryFootprint(void* swiftModule)
{
    WGSLSwiftHandle h = opaqueToHandle(swiftModule);
    if (!h)
        return 0;
    return static_cast<size_t>(wgslSwiftModuleMemoryFootprint(h));
}

bool containsOverride(void* swiftModule, StringImpl* key)
{
    WGSLSwiftHandle h = opaqueToHandle(swiftModule);
    if (!h || !key)
        return false;
    auto bytes = utf8Bytes(StringView { key });
    auto keyHandle = makeKeyBytesHandle(bytes.span());
    return wgslSwiftModuleContainsOverride(h, keyHandle.get());
}

} // namespace SwiftBridge

void SwiftModuleHandle::reset()
{
    if (m_ptr) {
        SwiftBridge::releaseShaderModule(m_ptr);
        m_ptr = nullptr;
    }
}

#else // !ENABLE(WEBGPU_SWIFT)

void setSwiftEnabled(bool)
{
}

void purgeCaches()
{
}

void setSwiftEnabledForTesting(std::optional<bool>)
{
}

bool isSwiftEnabled()
{
    return false;
}

void SwiftModuleHandle::reset()
{
    m_ptr = nullptr;
}

#endif // !ENABLE(WEBGPU_SWIFT)

} // namespace WGSL
