/*
 * Copyright (c) 2021-2026 Apple Inc. All rights reserved.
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

#include "ASTInterpolateAttribute.h"
#include "WGSL.h"
#include <optional>
#include <span>
#include <wtf/StdLibExtras.h>
#include <wtf/SwiftBridging.h>
#include <wtf/Vector.h>
#include <wtf/text/WTFString.h>

namespace WebGPU::WGSLInterop {

struct Configuration {
    uint32_t maxBuffersPlusVertexBuffersForVertexStage { 8 };
    uint32_t maxBuffersForFragmentStage { 8 };
    uint32_t maxBuffersForComputeStage { 8 };
    uint32_t maximumCombinedWorkgroupVariablesSize { 16384 };
    // The raw value of an OptionSet<WGSL::Extension>.
    uint8_t supportedExtensions { 0 };
} SWIFT_SELF_CONTAINED;

struct Message {
    String message;
    unsigned lineNumber { 0 };
    unsigned lineOffset { 0 };
    unsigned offset { 0 };
    unsigned length { 0 };
} SWIFT_SELF_CONTAINED;

struct IOType {
    enum class Shape : uint8_t { Missing, Other, Scalar, Vector };
    enum class Scalar : uint8_t { I32, U32, F16, F32, Bool, Other };

    Shape shape { Shape::Missing };
    Scalar scalar { Scalar::Other };
    uint8_t vectorSize { 0 };
} SWIFT_SELF_CONTAINED;

struct IOLocation {
    uint32_t location { 0 };
    IOType type;
    std::optional<WGSL::AST::Interpolation> interpolation;
} SWIFT_SELF_CONTAINED;

// Every location of an entry point, in declaration order, duplicates included.
struct EntryPointIO {
    String name;
    WGSL::ShaderStage stage { WGSL::ShaderStage::Compute };
    Vector<IOLocation> stageIn;
    std::optional<Vector<IOLocation>> vertexOutputs;
    Vector<IOLocation> fragmentInputs;
    std::optional<Vector<IOLocation>> fragmentOutputs;
    bool usesFrontFacingInInput { false };
    bool usesSampleIndexInInput { false };
    bool usesSampleMaskInInput { false };
    bool usesSampleMaskInOutput { false };
    bool usesFragDepth { false };
    bool usesDualSourceBlending { false };
    bool usesPrimitiveIndexInInput { false };
    bool usesSubgroupInvocationIdInInput { false };
    bool usesSubgroupSizeInInput { false };
    uint32_t clipDistancesCount { 0 };
} SWIFT_SELF_CONTAINED;

struct StaticCheckResult {
    Vector<Message> errors;
    Vector<Message> warnings;
    Vector<EntryPointIO> entryPoints;
} SWIFT_SELF_CONTAINED;

struct PipelineConstant {
    String key;
    double value { 0 };
} SWIFT_SELF_CONTAINED;

struct SpecializationConstant {
    String key;
    WGSL::Reflection::SpecializationConstantType type { WGSL::Reflection::SpecializationConstantType::Boolean };
} SWIFT_SELF_CONTAINED;

enum class TypedEntryPoint : uint8_t { Vertex, Fragment, Compute };

struct CompiledEntryPoint {
    String originalName;
    String mangledName;
    TypedEntryPoint typedEntryPoint { TypedEntryPoint::Vertex };
    bool invariantIsPresent { false };
    std::optional<WGSL::PipelineLayout> defaultLayout;
    Vector<SpecializationConstant> specializationConstants;
    uint64_t sizeForWorkgroupVariables { 0 };
    uint64_t bindingCount { 0 };
    uint64_t requiredImmediateSlots { 0 };
    uint32_t immediateSize { 0 };
    bool usesInvariant { false };
    bool usesWorkgroupIndex { false };
    bool usesGlobalInvocationIndex { false };
} SWIFT_SELF_CONTAINED;

struct WorkgroupSize {
    int64_t width { 1 };
    int64_t height { 1 };
    int64_t depth { 1 };
} SWIFT_SELF_CONTAINED;

enum class CompilationFailure : uint8_t {
    None,
    PrepareFailed,
    EntryPointNotFound,
    InvalidPipelineConstant,
    GenerateFailed,
};

struct CompilationResult {
    CompilationFailure failure { CompilationFailure::None };
    String errorMessage;
    CompiledEntryPoint entryPoint;
    String msl;
    uint64_t resolvedOverrideCount { 0 };
    std::optional<WorkgroupSize> workgroupSize;
} SWIFT_SELF_CONTAINED;

using Messages = Vector<Message>;
using IOLocations = Vector<IOLocation>;
using PipelineConstants = Vector<PipelineConstant>;
using IdentifierRanges = Vector<uint32_t>;

inline PipelineConstant pipelineConstant(const PipelineConstants& constants, size_t index) { return constants[index]; }

inline void copyLatin1CodeUnits(const String& string, std::span<uint8_t> destination NOESCAPE) { memcpySpan(destination, byteCast<uint8_t>(string.span8())); }
inline void copyUTF16CodeUnits(const String& string, std::span<char16_t> destination NOESCAPE) { memcpySpan(destination, string.span16()); }
inline String makeStringFromUTF8(std::span<const uint8_t> utf8 NOESCAPE) { return String::fromUTF8(byteCast<char8_t>(utf8)); }
inline String makeStringFromUTF16(std::span<const char16_t> utf16 NOESCAPE) { return String(utf16); }

inline uint8_t rawExtensions(const WGSL::Configuration& configuration) { return configuration.supportedExtensions.value_or(OptionSet<WGSL::Extension> { }).toRaw(); }

IdentifierRanges icuIdentifierRanges(bool xidContinue);
inline void copyIdentifierRanges(const IdentifierRanges& ranges, std::span<uint32_t> destination NOESCAPE) { memcpySpan(destination, ranges.span()); }

enum class BindingMemberKind : uint8_t { Buffer, Sampler, Texture, StorageTexture, ExternalTexture };

struct StageSlots {
    std::optional<uint32_t> argumentBufferIndex;
    std::optional<uint32_t> argumentBufferSizeIndex;
    std::optional<uint32_t> bufferDynamicOffset;
} SWIFT_SELF_CONTAINED;

inline size_t bindGroupLayoutCount(const WGSL::PipelineLayout& layout) { return layout.bindGroupLayouts.size(); }
inline size_t entryCount(const WGSL::PipelineLayout& layout, size_t group) { return layout.bindGroupLayouts[group].entries.size(); }
inline uint32_t entryBinding(const WGSL::PipelineLayout& layout, size_t group, size_t entry) { return layout.bindGroupLayouts[group].entries[entry].binding; }
inline uint8_t entryVisibility(const WGSL::PipelineLayout& layout, size_t group, size_t entry) { return layout.bindGroupLayouts[group].entries[entry].visibility.toRaw(); }
inline BindingMemberKind entryBindingMemberKind(const WGSL::PipelineLayout& layout, size_t group, size_t entry) { return static_cast<BindingMemberKind>(layout.bindGroupLayouts[group].entries[entry].bindingMember.index()); }
inline WGSL::BufferBindingLayout entryBufferBinding(const WGSL::PipelineLayout& layout, size_t group, size_t entry) { return std::get<WGSL::BufferBindingLayout>(layout.bindGroupLayouts[group].entries[entry].bindingMember); }
inline WGSL::SamplerBindingLayout entrySamplerBinding(const WGSL::PipelineLayout& layout, size_t group, size_t entry) { return std::get<WGSL::SamplerBindingLayout>(layout.bindGroupLayouts[group].entries[entry].bindingMember); }
inline WGSL::TextureBindingLayout entryTextureBinding(const WGSL::PipelineLayout& layout, size_t group, size_t entry) { return std::get<WGSL::TextureBindingLayout>(layout.bindGroupLayouts[group].entries[entry].bindingMember); }
inline WGSL::StorageTextureBindingLayout entryStorageTextureBinding(const WGSL::PipelineLayout& layout, size_t group, size_t entry) { return std::get<WGSL::StorageTextureBindingLayout>(layout.bindGroupLayouts[group].entries[entry].bindingMember); }

inline StageSlots entryStageSlots(const WGSL::PipelineLayout& layout, size_t group, size_t entry, WGSL::ShaderStage stage)
{
    auto& e = layout.bindGroupLayouts[group].entries[entry];
    switch (stage) {
    case WGSL::ShaderStage::Vertex:
        return { e.vertexArgumentBufferIndex, e.vertexArgumentBufferSizeIndex, e.vertexBufferDynamicOffset };
    case WGSL::ShaderStage::Fragment:
        return { e.fragmentArgumentBufferIndex, e.fragmentArgumentBufferSizeIndex, e.fragmentBufferDynamicOffset };
    case WGSL::ShaderStage::Compute:
        return { e.computeArgumentBufferIndex, e.computeArgumentBufferSizeIndex, e.computeBufferDynamicOffset };
    }
    RELEASE_ASSERT_NOT_REACHED();
}

inline void setMinBindingSize(WGSL::PipelineLayout& layout, size_t group, size_t entry, uint64_t size) { std::get<WGSL::BufferBindingLayout>(layout.bindGroupLayouts[group].entries[entry].bindingMember).minBindingSize = size; }

struct BindGroupLayoutEntry {
    uint32_t binding { 0 };
    uint32_t webBinding { 0 };
    uint8_t visibility { 0 };
    BindingMemberKind kind { BindingMemberKind::ExternalTexture };
    WGSL::BufferBindingLayout buffer { };
    WGSL::SamplerBindingLayout sampler { };
    WGSL::TextureBindingLayout texture { };
    WGSL::StorageTextureBindingLayout storageTexture { };
    String name;
    StageSlots vertex;
    StageSlots fragment;
    StageSlots compute;
} SWIFT_SELF_CONTAINED;

using BindGroupLayoutEntries = Vector<BindGroupLayoutEntry>;

void appendBindGroupLayout(WGSL::PipelineLayout&, uint32_t group, const BindGroupLayoutEntries&);

} // namespace WebGPU::WGSLInterop
