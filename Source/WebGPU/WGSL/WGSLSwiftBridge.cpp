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

#include "WGSLShaderModule.h"
#include <algorithm>
#include <atomic>
#include <bit>
#include <limits>
#include <ranges>
#include <utility>
#include <wtf/Assertions.h>
#include <wtf/Borrow.h>
#include <wtf/EnumTraits.h>
#include <wtf/StdLibExtras.h>
#include <wtf/text/StringView.h>

#if ENABLE(WEBGPU_SWIFT)
#include "Swift/WGSLSwiftInterop.h"
#include "WGSLSwift-Generated.h"
#endif

namespace WGSL {

static std::atomic<int> s_swiftEnabledOverride { -1 };

void setSwiftEnabled(bool enabled)
{
    s_swiftEnabledOverride.store(enabled ? 1 : 0, std::memory_order_relaxed);
}

void purgeCaches()
{
#if ENABLE(WEBGPU_SWIFT)
    wgsl::wgslSwiftPurgeCaches();
#endif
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
#if !ENABLE(WEBGPU_SWIFT)
    return false;
#elif defined(ENABLE_LIBFUZZER) && ENABLE_LIBFUZZER && defined(ASAN_ENABLED) && ASAN_ENABLED
    return wgsl::wgslSwiftIsImplemented();
#else
    int overrideValue = s_swiftEnabledOverride.load(std::memory_order_relaxed);
    if (overrideValue >= 0)
        return static_cast<bool>(overrideValue) && wgsl::wgslSwiftIsImplemented();

    static bool enabled = [] {
        if (!wgsl::wgslSwiftIsImplemented())
            return false;

        int8_t pref = wgsl::wgslSwiftReadUserDefaultBool("WebKitDebugWebGPUSwiftEnabled"_s);
        if (pref >= 0)
            return static_cast<bool>(pref);

        pref = wgsl::wgslSwiftReadUserDefaultBool("WebKitWebGPUSwiftEnabled"_s);
        if (pref >= 0)
            return static_cast<bool>(pref);

        return true;
    }();
    return enabled;
#endif
}

namespace SwiftBridge {

#if ENABLE(WEBGPU_SWIFT)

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
    return wgsl::wgslSwiftIsImplemented();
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

static WGSLSwiftInterop::ConstantEntries packConstants(const HashMap<RefPtr<StringImpl>, ConstantValue>& constants)
{
    WGSLSwiftInterop::ConstantEntries entries;
    entries.reserveInitialCapacity(constants.size());

    for (const auto& [key, val] : borrow(constants)) {
        WGSLSwiftInterop::ConstantEntry entry;
        entry.key = String { key.get() };
        WTF::switchOn(val,
            [&](bool b) {
                entry.kind = 0;
                entry.intVal = b ? 1 : 0;
            },
            [&](int32_t i) {
                entry.kind = 1;
                entry.intVal = i;
            },
            [&](uint32_t u) {
                entry.kind = 2;
                entry.uintVal = u;
            },
            [&](float f) {
                entry.kind = 3;
                entry.floatVal = f;
            },
            [&](half h) {
                entry.kind = 4;
                entry.halfBits = halfToBits(h);
                entry.floatVal = static_cast<double>(h);
            },
            [&](int64_t i) {
                entry.kind = 5;
                entry.intVal = i;
            },
            [&](double d) {
                entry.kind = 6;
                entry.floatVal = d;
            },
            [&](const auto&) {
                entry.kind = 255;
            });
        entries.append(WTF::move(entry));
    }
    return entries;
}

static CompilationMessage toCompilationMessage(const WGSLSwiftInterop::Diagnostic& d)
{
    return CompilationMessage { d.message.impl(), SourceSpan(d.line, d.lineOffset, d.offset, d.length) };
}

Variant<SuccessfulCheck, FailedCheck> staticCheck(StringImpl* wgsl, const Configuration& configuration)
{
    WGSLSwiftInterop::StaticCheckConfig cfg;
    cfg.maxBuffersVertex = configuration.maxBuffersPlusVertexBuffersForVertexStage;
    cfg.maxBuffersFragment = configuration.maxBuffersForFragmentStage;
    cfg.maxBuffersCompute = configuration.maxBuffersForComputeStage;
    cfg.maxWorkgroupStorageSize = configuration.maximumCombinedWorkgroupVariablesSize;
    cfg.hasSupportedExtensions = configuration.supportedExtensions.has_value();
    cfg.supportedExtensionsMask = configuration.supportedExtensions ? configuration.supportedExtensions->toRaw() : 0;
#if defined(ENABLE_LIBFUZZER) && ENABLE_LIBFUZZER
    cfg.disableCaching = true;
#endif
    if (!configuration.supportedExtensions.has_value() && !configuration.supportedFeatures.isEmpty()) {
        cfg.features.reserveInitialCapacity(configuration.supportedFeatures.size());
        for (const auto& feature : configuration.supportedFeatures)
            cfg.features.append(String { feature.get() });
    }

    WGSLSwiftInterop::StaticCheckOutput out;
    String wgslString { wgsl };
    auto handle = wgsl::wgslSwiftStaticCheck(wgslString, cfg, out);

    Vector<Warning> warnings;
    warnings.reserveInitialCapacity(out.warnings.size());
    for (const auto& w : borrow(out.warnings))
        warnings.append(toCompilationMessage(w));

    if (!handle || !out.errors.isEmpty()) {
        Vector<Error> errors;
        errors.reserveInitialCapacity(out.errors.size());
        for (const auto& e : borrow(out.errors))
            errors.append(toCompilationMessage(e));
        return Variant<SuccessfulCheck, FailedCheck>(WTF::InPlaceType<FailedCheck>, WTF::move(errors), WTF::move(warnings));
    }

    Vector<SwiftEntryPointStaticMetadata> entryPoints;
    entryPoints.reserveInitialCapacity(out.entryPoints.size());
    for (auto& ep : borrow(out.entryPoints)) {
        SwiftEntryPointStaticMetadata meta;
        meta.originalName = WTF::move(ep.originalName);
        meta.stage = static_cast<ShaderStage>(ep.stage);
        meta.clipDistancesCount = ep.clipDistancesCount;
        meta.usesFrontFacingInInput = static_cast<bool>(ep.builtinFlags & (1u << 0));
        meta.usesSampleIndexInInput = static_cast<bool>(ep.builtinFlags & (1u << 1));
        meta.usesSampleMaskInInput = static_cast<bool>(ep.builtinFlags & (1u << 2));
        meta.usesSampleMaskInOutput = static_cast<bool>(ep.builtinFlags & (1u << 3));
        meta.usesFragDepth = static_cast<bool>(ep.builtinFlags & (1u << 4));
        meta.usesDualSourceBlending = static_cast<bool>(ep.builtinFlags & (1u << 5));
        meta.usesPrimitiveIndexInInput = static_cast<bool>(ep.builtinFlags & (1u << 6));
        meta.usesSubgroupInvocationIdInInput = static_cast<bool>(ep.builtinFlags & (1u << 7));
        meta.usesSubgroupSizeInInput = static_cast<bool>(ep.builtinFlags & (1u << 8));

        for (const auto& loc : borrow(ep.locations)) {
            SwiftEntryPointLocationInfo info;
            info.location = loc.location;
            info.primitiveKind = decodePrimitiveKind(loc.primitiveKind);
            info.vectorSize = loc.vectorSize;
            if (loc.hasInterpolation)
                info.interpolation = AST::Interpolation { static_cast<InterpolationType>(loc.interpType), static_cast<InterpolationSampling>(loc.interpSampling) };
            switch (loc.kind) {
            case 0: meta.vertexStageIn.append(info); break;
            case 1: meta.vertexOutputs.append(info); break;
            case 2: meta.fragmentInputs.append(info); break;
            case 3: meta.fragmentOutputs.append(info); break;
            default: break;
            }
        }
        entryPoints.append(WTF::move(meta));
    }

    auto* boxedHandle = new wgsl::SwiftWGSLModuleHandle(handle.get());
    auto shaderModule = makeUniqueRef<ShaderModule>(ShaderModule::SwiftBackedTag::SwiftBacked, wgsl, configuration);
    shaderModule->attachSwiftModule(boxedHandle, WTF::move(entryPoints));
    return Variant<SuccessfulCheck, FailedCheck>(WTF::InPlaceType<SuccessfulCheck>, WTF::move(warnings), WTF::move(shaderModule));
}

Variant<PrepareResult, Error> prepare(ShaderModule& shaderModule, const HashMap<RefPtr<StringImpl>, PipelineLayout*>& pipelineLayouts)
{
    RELEASE_ASSERT(shaderModule.isSwiftBacked());
    auto* modHandle = static_cast<wgsl::SwiftWGSLModuleHandle*>(shaderModule.swiftModule());
    RELEASE_ASSERT(modHandle);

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

    WGSLSwiftInterop::PrepareEntryPointRequests requests;
    requests.reserveInitialCapacity(sortedLayouts.size());
    Vector<PipelineLayout*> layoutPtrs;
    layoutPtrs.reserveInitialCapacity(sortedLayouts.size());
    Vector<Vector<Vector<size_t>>> entryOrderMaps;
    entryOrderMaps.reserveInitialCapacity(sortedLayouts.size());

    for (const auto& [name, layout] : borrow(sortedLayouts)) {
        layoutPtrs.append(layout);
        Vector<Vector<size_t>> layoutEntryMaps;
        WGSLSwiftInterop::PrepareEntryPointRequest req;
        req.name = name;
        req.hasLayout = layout != nullptr;
        if (layout) {
            Borrow bindGroupLayouts { layout->bindGroupLayouts };
            req.groups.reserveInitialCapacity(bindGroupLayouts->size());
            layoutEntryMaps.reserveInitialCapacity(bindGroupLayouts->size());
            for (size_t groupIdx = 0; groupIdx < bindGroupLayouts->size(); ++groupIdx) {
                const auto& bgl = bindGroupLayouts[groupIdx];
                Borrow bglEntries { bgl.entries };
                WGSLSwiftInterop::PrepareLayoutGroup grp;
                grp.group = static_cast<uint32_t>(groupIdx);
                grp.entries.reserveInitialCapacity(bglEntries->size());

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
                    WGSLSwiftInterop::PrepareLayoutEntry e;
                    e.binding = entry.binding;
                    e.webBinding = 0;
                    e.visibility = entry.visibility.toRaw();
                    WTF::switchOn(entry.bindingMember,
                        [&](const BufferBindingLayout& b) {
                            e.bindingKind = 0;
                            e.bufferType = std::to_underlying(b.type);
                            e.hasDynamicOffset = b.hasDynamicOffset;
                            e.minBindingSize = b.minBindingSize;
                        },
                        [&](const SamplerBindingLayout& s) {
                            e.bindingKind = 1;
                            e.samplerType = std::to_underlying(s.type);
                        },
                        [&](const TextureBindingLayout& t) {
                            e.bindingKind = 2;
                            e.textureSampleType = std::to_underlying(t.sampleType);
                            e.viewDimension = std::to_underlying(t.viewDimension);
                            e.multisampled = t.multisampled;
                        },
                        [&](const StorageTextureBindingLayout& st) {
                            e.bindingKind = 3;
                            e.storageAccess = std::to_underlying(st.access);
                            e.texelFormat = std::to_underlying(st.format);
                            e.viewDimension = std::to_underlying(st.viewDimension);
                        },
                        [&](const ExternalTextureBindingLayout&) {
                            e.bindingKind = 4;
                        });
                    e.vertexArgBufIdx = encodeOpt(entry.vertexArgumentBufferIndex);
                    e.vertexArgBufSizeIdx = encodeOpt(entry.vertexArgumentBufferSizeIndex);
                    e.vertexBufDynOff = encodeOpt(entry.vertexBufferDynamicOffset);
                    e.fragmentArgBufIdx = encodeOpt(entry.fragmentArgumentBufferIndex);
                    e.fragmentArgBufSizeIdx = encodeOpt(entry.fragmentArgumentBufferSizeIndex);
                    e.fragmentBufDynOff = encodeOpt(entry.fragmentBufferDynamicOffset);
                    e.computeArgBufIdx = encodeOpt(entry.computeArgumentBufferIndex);
                    e.computeArgBufSizeIdx = encodeOpt(entry.computeArgumentBufferSizeIndex);
                    e.computeBufDynOff = encodeOpt(entry.computeBufferDynamicOffset);
                    grp.entries.append(WTF::move(e));
                }
                layoutEntryMaps.append(WTF::move(sortedEntryIndices));
                req.groups.append(WTF::move(grp));
            }
        }
        entryOrderMaps.append(WTF::move(layoutEntryMaps));
        requests.append(WTF::move(req));
    }

    WGSLSwiftInterop::PrepareOutput out;
    auto prepHandle = modHandle->prepare(requests, out);

    if (!prepHandle || out.hasError) {
        if (out.hasError)
            return { toCompilationMessage(out.error) };
        return { Error { "WGSL prepare failed"_s, SourceSpan::empty() } };
    }

    for (const auto& upd : borrow(out.minBindingSizeUpdates)) {
        if (upd.layoutIndex >= layoutPtrs.size() || upd.layoutIndex >= entryOrderMaps.size())
            continue;
        auto* layout = copy(layoutPtrs[upd.layoutIndex]);
        Borrow borrowedEntryOrderMaps { entryOrderMaps };
        Borrow layoutEntryOrderMap { borrowedEntryOrderMaps[upd.layoutIndex] };
        if (!layout || upd.groupIndex >= layout->bindGroupLayouts.size() || upd.groupIndex >= layoutEntryOrderMap->size())
            continue;
        Borrow bindGroupLayouts { layout->bindGroupLayouts };
        auto& bgl = bindGroupLayouts[upd.groupIndex];
        const auto& entryMap = layoutEntryOrderMap[upd.groupIndex];
        if (upd.entryIndex >= entryMap.size())
            continue;
        size_t originalEntryIndex = entryMap[upd.entryIndex];
        Borrow bglEntries { bgl.entries };
        if (originalEntryIndex >= bglEntries->size())
            continue;
        if (auto* buf = std::get_if<BufferBindingLayout>(&bglEntries[originalEntryIndex].bindingMember))
            buf->minBindingSize = upd.newMinBindingSize;
    }

    HashMap<RefPtr<StringImpl>, Reflection::EntryPointInformation> entryPoints;
    for (auto& cxxInfo : borrow(out.entryPoints)) {
        Reflection::EntryPointInformation info;
        info.originalName = cxxInfo.originalName.releaseImpl();
        info.mangledName = cxxInfo.mangledName.releaseImpl();
        switch (static_cast<ShaderStage>(cxxInfo.stage)) {
        case ShaderStage::Vertex:
            info.typedEntryPoint = Reflection::Vertex { cxxInfo.invariantIsPresent };
            break;
        case ShaderStage::Fragment:
            info.typedEntryPoint = Reflection::Fragment { };
            break;
        case ShaderStage::Compute: {
            info.typedEntryPoint = Reflection::Compute { Reflection::WorkgroupSize::fromSwift(cxxInfo.wgWidthExprId, cxxInfo.wgHeightExprId, cxxInfo.wgDepthExprId) };
            break;
        }
        }
        info.sizeForWorkgroupVariables = static_cast<size_t>(cxxInfo.sizeForWorkgroupVariables);
        info.bindingCount = static_cast<size_t>(cxxInfo.bindingCount);
        info.requiredImmediateSlots = cxxInfo.requiredImmediateSlots;
        info.immediateSize = cxxInfo.immediateSize;
        info.usesInvariant = cxxInfo.usesInvariant;
        info.usesWorkgroupIndex = cxxInfo.usesWorkgroupIndex;
        info.usesGlobalInvocationIndex = cxxInfo.usesGlobalInvocationIndex;

        for (auto& sc : borrow(cxxInfo.specConstants)) {
            info.specializationConstants.add(
                sc.key.releaseImpl(),
                Reflection::SpecializationConstant {
                    sc.mangledName.releaseImpl(),
                    static_cast<Reflection::SpecializationConstantType>(sc.type),
                    nullptr
                }
            );
        }

        if (cxxInfo.hasDefaultLayout) {
            PipelineLayout layout;
            layout.bindGroupLayouts.reserveInitialCapacity(cxxInfo.defaultLayoutGroups.size());
            for (auto& grp : borrow(cxxInfo.defaultLayoutGroups)) {
                BindGroupLayout bgl { grp.group, { } };
                bgl.entries.reserveInitialCapacity(grp.entries.size());
                for (auto& e : borrow(grp.entries)) {
                    BindGroupLayoutEntry entry;
                    entry.binding = e.binding;
                    entry.webBinding = e.webBinding;
                    entry.visibility = OptionSet<ShaderStage>::fromRaw(e.visibility);
                    entry.name = e.name.releaseImpl();
                    switch (e.bindingKind) {
                    case 0:
                        entry.bindingMember = BufferBindingLayout { static_cast<BufferBindingType>(e.bufferType), e.hasDynamicOffset, e.minBindingSize };
                        break;
                    case 1:
                        entry.bindingMember = SamplerBindingLayout { static_cast<SamplerBindingType>(e.samplerType) };
                        break;
                    case 2:
                        entry.bindingMember = TextureBindingLayout { static_cast<TextureSampleType>(e.textureSampleType), static_cast<TextureViewDimension>(e.viewDimension), e.multisampled };
                        break;
                    case 3:
                        entry.bindingMember = StorageTextureBindingLayout { static_cast<StorageTextureAccess>(e.storageAccess), static_cast<TexelFormat>(e.texelFormat), static_cast<TextureViewDimension>(e.viewDimension) };
                        break;
                    case 4:
                    default:
                        entry.bindingMember = ExternalTextureBindingLayout { };
                        break;
                    }
                    entry.vertexArgumentBufferIndex = decodeOpt(e.vertexArgBufIdx);
                    entry.vertexArgumentBufferSizeIndex = decodeOpt(e.vertexArgBufSizeIdx);
                    entry.vertexBufferDynamicOffset = decodeOpt(e.vertexBufDynOff);
                    entry.fragmentArgumentBufferIndex = decodeOpt(e.fragmentArgBufIdx);
                    entry.fragmentArgumentBufferSizeIndex = decodeOpt(e.fragmentArgBufSizeIdx);
                    entry.fragmentBufferDynamicOffset = decodeOpt(e.fragmentBufDynOff);
                    entry.computeArgumentBufferIndex = decodeOpt(e.computeArgBufIdx);
                    entry.computeArgumentBufferSizeIndex = decodeOpt(e.computeArgBufSizeIdx);
                    entry.computeBufferDynamicOffset = decodeOpt(e.computeBufDynOff);
                    bgl.entries.append(WTF::move(entry));
                }
                layout.bindGroupLayouts.append(WTF::move(bgl));
            }
            info.defaultLayout = WTF::move(layout);
        }

        RefPtr<StringImpl> key = info.originalName;
        entryPoints.add(WTF::move(key), WTF::move(info));
    }

    auto* boxedPrep = new wgsl::SwiftWGSLPrepareHandle(prepHandle.get());
    return { PrepareResult { WTF::move(entryPoints), CompilationScope(shaderModule, boxedPrep) } };
}

Variant<RefPtr<StringImpl>, Error> generate(ShaderModule& shaderModule, PrepareResult& prepareResult, HashMap<RefPtr<StringImpl>, ConstantValue>& constantValues, const DeviceState& deviceState)
{
    RELEASE_ASSERT(shaderModule.isSwiftBacked());
    auto* prepHandle = static_cast<wgsl::SwiftWGSLPrepareHandle*>(prepareResult.compilationScope.swiftPrepareResult());
    RELEASE_ASSERT(prepHandle);

    auto packed = packConstants(constantValues);
    auto out = prepHandle->generate(
        packed,
        deviceState.appleGPUFamily,
        deviceState.shaderValidationEnabled,
        deviceState.usesInvariant,
        deviceState.applySampleMask
    );

    if (!out.succeeded || out.hasError) {
        if (out.hasError)
            return { toCompilationMessage(out.error) };
        return { Error { "WGSL generate failed"_s, SourceSpan::empty() } };
    }

    HashMap<RefPtr<StringImpl>, ConstantValue> resolvedConstants;
    for (auto& c : borrow(out.resolvedConstants)) {
        switch (c.kind) {
        case 0: resolvedConstants.set(c.key.releaseImpl(), ConstantValue { static_cast<bool>(c.intVal) }); break;
        case 1: resolvedConstants.set(c.key.releaseImpl(), ConstantValue { static_cast<int32_t>(c.intVal) }); break;
        case 2: resolvedConstants.set(c.key.releaseImpl(), ConstantValue { static_cast<uint32_t>(c.uintVal) }); break;
        case 3: resolvedConstants.set(c.key.releaseImpl(), ConstantValue { static_cast<float>(c.floatVal) }); break;
        case 4: resolvedConstants.set(c.key.releaseImpl(), ConstantValue { bitsToHalf(c.halfBits) }); break;
        case 5: resolvedConstants.set(c.key.releaseImpl(), ConstantValue { c.intVal }); break;
        case 6: resolvedConstants.set(c.key.releaseImpl(), ConstantValue { c.floatVal }); break;
        default: break;
        }
    }
    constantValues = WTF::move(resolvedConstants);
    return { out.msl.releaseImpl() };
}

std::optional<EvaluatedWorkgroupSize> evaluateWorkgroupSize(const ShaderModule& shaderModule, const Reflection::WorkgroupSize& workgroupSize, const HashMap<RefPtr<StringImpl>, ConstantValue>& constantValues)
{
    RELEASE_ASSERT(shaderModule.isSwiftBacked());
    auto* modHandle = static_cast<wgsl::SwiftWGSLModuleHandle*>(shaderModule.swiftModule());
    RELEASE_ASSERT(modHandle);

    auto packed = packConstants(constantValues);
    auto out = modHandle->evaluateWorkgroupSize(
        workgroupSize.swiftWidthExprId(),
        workgroupSize.swiftHeightExprId(),
        workgroupSize.swiftDepthExprId(),
        packed
    );
    if (!out.succeeded)
        return std::nullopt;
    return EvaluatedWorkgroupSize { out.width, out.height, out.depth };
}

void releaseShaderModule(void* swiftModule)
{
    delete static_cast<wgsl::SwiftWGSLModuleHandle*>(swiftModule);
}

void releasePrepareResult(void* swiftPrepareResult)
{
    delete static_cast<wgsl::SwiftWGSLPrepareHandle*>(swiftPrepareResult);
}

size_t memoryFootprint(void* swiftModule)
{
    if (!swiftModule)
        return 0;
    return static_cast<wgsl::SwiftWGSLModuleHandle*>(swiftModule)->memoryFootprint();
}

bool containsOverride(void* swiftModule, StringImpl* key)
{
    if (!swiftModule)
        return false;
    String keyString { key };
    return static_cast<wgsl::SwiftWGSLModuleHandle*>(swiftModule)->containsOverride(keyString);
}

#endif // ENABLE(WEBGPU_SWIFT)

} // namespace SwiftBridge

void SwiftModuleHandle::reset()
{
    if (m_ptr) {
#if ENABLE(WEBGPU_SWIFT)
        SwiftBridge::releaseShaderModule(m_ptr);
#endif
        m_ptr = nullptr;
    }
}

} // namespace WGSL
