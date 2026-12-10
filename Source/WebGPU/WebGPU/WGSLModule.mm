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

#import "config.h"
#import "WGSLModule.h"

#import "ASTBuiltinAttribute.h"
#import "ASTExpression.h"
#import "ASTFunction.h"
#import "ASTStructure.h"
#import "ASTStructureMember.h"
#import "CallGraph.h"
#import "Types.h"
#import "WGSLShaderModule.h"
#import <WebGPU/WebGPUCpp.h>
#import <unicode/uchar.h>
#import <unicode/uset.h>
#import <wtf/TZoneMallocInlines.h>

#if ENABLE(WEBGPU_SWIFT)
#import "Buffer.h"
#import "CommandEncoder.h"
#import "CxxBridging.h"
#import "QuerySet.h"
#import <WebGPU/CxxBridgingPublic.h>
#import "WebGPUSwift-Generated.h"
#import <notify.h>
#import <wtf/Threading.h>
#import <wtf/darwin/DispatchExtras.h>
#endif

namespace WebGPU::WGSLInterop {

IdentifierRanges icuIdentifierRanges(bool xidContinue)
{
    UErrorCode status = U_ZERO_ERROR;
    const USet* set = u_getBinaryPropertySet(xidContinue ? UCHAR_XID_CONTINUE : UCHAR_XID_START, &status);
    RELEASE_ASSERT(U_SUCCESS(status));
    int32_t itemCount = uset_getItemCount(set);
    IdentifierRanges result;
    result.reserveInitialCapacity(2 * itemCount);
    for (int32_t i = 0; i < itemCount; ++i) {
        UChar32 start = 0;
        UChar32 end = 0;
        auto stringLength = uset_getItem(set, i, &start, &end, nullptr, 0, &status);
        RELEASE_ASSERT(!stringLength && U_SUCCESS(status));
        result.append(start);
        result.append(end + 1);
    }
    return result;
}

static WGSL::BindGroupLayoutEntry::BindingMember bindingMember(const BindGroupLayoutEntry& entry)
{
    switch (entry.kind) {
    case BindingMemberKind::Buffer:
        return entry.buffer;
    case BindingMemberKind::Sampler:
        return entry.sampler;
    case BindingMemberKind::Texture:
        return entry.texture;
    case BindingMemberKind::StorageTexture:
        return entry.storageTexture;
    case BindingMemberKind::ExternalTexture:
        return WGSL::ExternalTextureBindingLayout { };
    }
    RELEASE_ASSERT_NOT_REACHED();
}

void appendBindGroupLayout(WGSL::PipelineLayout& layout, uint32_t group, const BindGroupLayoutEntries& entries)
{
    WGSL::BindGroupLayout bindGroupLayout { .group = group, .entries = { } };
    bindGroupLayout.entries.reserveInitialCapacity(entries.size());
    for (auto& entry : entries) {
        bindGroupLayout.entries.append({
            .binding = entry.binding,
            .webBinding = entry.webBinding,
            .visibility = OptionSet<WGSL::ShaderStage>::fromRaw(entry.visibility),
            .bindingMember = bindingMember(entry),
            .name = entry.name,
            .vertexArgumentBufferIndex = entry.vertex.argumentBufferIndex,
            .vertexArgumentBufferSizeIndex = entry.vertex.argumentBufferSizeIndex,
            .vertexBufferDynamicOffset = entry.vertex.bufferDynamicOffset,
            .fragmentArgumentBufferIndex = entry.fragment.argumentBufferIndex,
            .fragmentArgumentBufferSizeIndex = entry.fragment.argumentBufferSizeIndex,
            .fragmentBufferDynamicOffset = entry.fragment.bufferDynamicOffset,
            .computeArgumentBufferIndex = entry.compute.argumentBufferIndex,
            .computeArgumentBufferSizeIndex = entry.compute.argumentBufferSizeIndex,
            .computeBufferDynamicOffset = entry.compute.bufferDynamicOffset,
        });
    }
    layout.bindGroupLayouts.append(WTF::move(bindGroupLayout));
}

} // namespace WebGPU::WGSLInterop

namespace WebGPU::Metal {

using WGSLInterop::EntryPointIO;
using WGSLInterop::IOLocation;
using WGSLInterop::IOType;

WTF_MAKE_TZONE_ALLOCATED_IMPL(WGSLModule);

bool isWGSLSwiftEnabled()
{
#if ENABLE(WEBGPU_SWIFT)
    static bool isWGSLSwiftEnabled = [] {
        NSNumber *object = [[NSUserDefaults standardUserDefaults] objectForKey:@"WebKitWGSLSwiftEnabled"];
        bool isWGSLSwiftEnabled = object ? object.boolValue : true;
        if (isWGSLSwiftEnabled)
            WTFLogAlways("WGSL: using the Swift compiler"); // NOLINT
        else
            WTFLogAlways("WGSL: using the C++ compiler"); // NOLINT
        return isWGSLSwiftEnabled;
    }();
    return isWGSLSwiftEnabled;
#else
    return false;
#endif
}

static IOType::Scalar ioScalar(const WGSL::Types::Primitive& primitive)
{
    switch (primitive.kind) {
    case WGSL::Types::Primitive::I32:
        return IOType::Scalar::I32;
    case WGSL::Types::Primitive::U32:
        return IOType::Scalar::U32;
    case WGSL::Types::Primitive::F16:
        return IOType::Scalar::F16;
    case WGSL::Types::Primitive::F32:
        return IOType::Scalar::F32;
    case WGSL::Types::Primitive::Bool:
        return IOType::Scalar::Bool;
    default:
        return IOType::Scalar::Other;
    }
}

static IOType ioType(const WGSL::Type* type)
{
    if (!type)
        return { .shape = IOType::Shape::Missing };

    auto* vectorType = std::get_if<WGSL::Types::Vector>(type);
    auto* primitiveType = std::get_if<WGSL::Types::Primitive>(vectorType ? vectorType->element : type);
    if (!primitiveType)
        return { .shape = IOType::Shape::Other };

    if (!vectorType)
        return { .shape = IOType::Shape::Scalar, .scalar = ioScalar(*primitiveType), .vectorSize = 1 };
    return { .shape = IOType::Shape::Vector, .scalar = ioScalar(*primitiveType), .vectorSize = static_cast<uint8_t>(vectorType->size) };
}

static void populateOutputState(EntryPointIO& entryPointIO, WGSL::Builtin builtIn)
{
    switch (builtIn) {
    case WGSL::Builtin::SampleMask:
        entryPointIO.usesSampleMaskInOutput = true;
        break;
    case WGSL::Builtin::FragDepth:
        entryPointIO.usesFragDepth = true;
        break;
    default:
        break;
    }
}

static Vector<IOLocation> parseFragmentReturnType(const WGSL::Type& type, const WGSL::CallGraph::EntryPoint& entryPoint, EntryPointIO& entryPointIO)
{
    Vector<IOLocation> fragmentOutputs;
    if (std::get_if<WGSL::Types::Primitive>(&type) || std::get_if<WGSL::Types::Vector>(&type)) {
        fragmentOutputs.append({ .location = entryPoint.function.returnTypeLocation().value_or(0), .type = ioType(&type), .interpolation = std::nullopt });
        return fragmentOutputs;
    }
    auto* returnStruct = std::get_if<WGSL::Types::Struct>(&type);
    if (!returnStruct)
        return fragmentOutputs;

    for (auto& member : returnStruct->structure.members()) {
        if (member.builtin())
            populateOutputState(entryPointIO, *member.builtin());

        for (auto& attribute : member.attributes()) {
            auto* builtinAttribute = dynamicDowncast<WGSL::AST::BuiltinAttribute>(attribute);
            if (!builtinAttribute)
                continue;
            populateOutputState(entryPointIO, builtinAttribute->builtin());
        }

        if (!member.location() || member.builtin())
            continue;

        if (member.blendSrc())
            entryPointIO.usesDualSourceBlending = true;

        fragmentOutputs.append({ .location = *member.location(), .type = ioType(member.type().inferredType()), .interpolation = std::nullopt });
    }

    return fragmentOutputs;
}

static Vector<IOLocation> parseVertexReturnType(const WGSL::Type& type)
{
    Vector<IOLocation> vertexOutputs;
    if (std::get_if<WGSL::Types::Primitive>(&type) || std::get_if<WGSL::Types::Vector>(&type)) {
        vertexOutputs.append({ .location = 0, .type = ioType(&type), .interpolation = std::nullopt });
        return vertexOutputs;
    }
    auto* returnStruct = std::get_if<WGSL::Types::Struct>(&type);
    if (!returnStruct)
        return vertexOutputs;

    for (auto& member : returnStruct->structure.members()) {
        if (!member.location() || member.builtin())
            continue;

        vertexOutputs.append({ .location = *member.location(), .type = ioType(member.type().inferredType()), .interpolation = member.interpolation() });
    }

    return vertexOutputs;
}

static void populateStageInMap(const WGSL::Type& type, Vector<IOLocation>& vertexStageIn, const std::optional<unsigned>& optionalLocation)
{
    auto* inputStruct = std::get_if<WGSL::Types::Struct>(&type);
    if (!inputStruct) {
        if (optionalLocation)
            vertexStageIn.append({ .location = *optionalLocation, .type = ioType(&type), .interpolation = std::nullopt });
        return;
    }

    for (auto& member : inputStruct->structure.members()) {
        if (!member.location())
            continue;
        vertexStageIn.append({ .location = *member.location(), .type = ioType(member.type().inferredType()), .interpolation = std::nullopt });
    }
}

static void populateFragmentInputs(const WGSL::Type& type, Vector<IOLocation>& fragmentInputs, EntryPointIO& entryPointIO)
{
    auto* inputStruct = std::get_if<WGSL::Types::Struct>(&type);
    if (!inputStruct)
        return;

    for (auto& member : inputStruct->structure.members()) {
        if (member.builtin()) {
            using enum WGSL::Builtin;
            switch (*member.builtin()) {
            case FragDepth:
                entryPointIO.usesFragDepth = true;
                break;
            case FrontFacing:
                entryPointIO.usesFrontFacingInInput = true;
                break;
            case PrimitiveIndex:
                entryPointIO.usesPrimitiveIndexInInput = true;
                break;
            case SampleIndex:
                entryPointIO.usesSampleIndexInInput = true;
                break;
            case SampleMask:
                entryPointIO.usesSampleMaskInInput = true;
                break;
            case SubgroupInvocationId:
                entryPointIO.usesSubgroupInvocationIdInInput = true;
                break;
            case SubgroupSize:
                entryPointIO.usesSubgroupSizeInInput = true;
                break;
            case ClipDistances:
            case GlobalInvocationId:
            case GlobalInvocationIndex:
            case InstanceIndex:
            case LocalInvocationId:
            case LocalInvocationIndex:
            case NumWorkgroups:
            case Position:
            case SubgroupId:
            case NumSubgroups:
            case ThreadsPerThreadgroup:
            case VertexIndex:
            case WorkgroupId:
            case WorkgroupIndex:
                break;
            }
        }
        if (!member.location())
            continue;
        fragmentInputs.append({ .location = *member.location(), .type = ioType(member.type().inferredType()), .interpolation = member.interpolation() });
    }
}

static Vector<IOLocation> parseStageIn(const WGSL::AST::Function& function)
{
    Vector<IOLocation> result;
    for (auto& parameter : function.parameters()) {
        if (parameter.role() != WGSL::AST::ParameterRole::UserDefined)
            continue;

        if (auto* inferredType = parameter.typeName().inferredType())
            populateStageInMap(*inferredType, result, parameter.location());
    }

    return result;
}

static Vector<IOLocation> parseFragmentInputs(const WGSL::AST::Function& function, EntryPointIO& entryPointIO)
{
    Vector<IOLocation> result;
    for (auto& parameter : function.parameters()) {
        if (parameter.role() != WGSL::AST::ParameterRole::UserDefined)
            continue;

        if (auto* inferredType = parameter.typeName().inferredType())
            populateFragmentInputs(*inferredType, result, entryPointIO);
    }

    return result;
}

static std::optional<MTLSize> metalSize(WGSL::ShaderModule& shaderModule, const WGSL::Reflection::WorkgroupSize& workgroupSize, const HashMap<String, WGSL::ConstantValue>& wgslConstantValues)
{
    auto width = WGSL::evaluate(shaderModule, *workgroupSize.width, wgslConstantValues);
    auto height = workgroupSize.height ? WGSL::evaluate(shaderModule, *workgroupSize.height, wgslConstantValues) : 1;
    auto depth = workgroupSize.depth ? WGSL::evaluate(shaderModule, *workgroupSize.depth, wgslConstantValues) : 1;
    if (!width.has_value() || !height.has_value() || !depth.has_value())
        return std::nullopt;

    return MTLSizeMake(width->integerValue(), height->integerValue(), depth->integerValue());
}

class CxxWGSLModule final : public WGSLModule {
public:
    explicit CxxWGSLModule(UniqueRef<WGSL::ShaderModule>&& module)
        : m_module(WTF::move(module))
    {
    }

    size_t memoryFootprint() const final { return m_module->memoryFootprint(); }

    Vector<EntryPointIO> entryPoints() const final
    {
        Vector<EntryPointIO> result;
        for (auto& entryPoint : m_module->callGraph().entrypoints()) {
            EntryPointIO entryPointIO { .name = entryPoint.originalName.isolatedCopy(), .stage = entryPoint.stage };
            switch (entryPoint.stage) {
            case WGSL::ShaderStage::Vertex: {
                entryPointIO.stageIn = parseStageIn(entryPoint.function);
                if (auto expression = entryPoint.function.maybeReturnType()) {
                    if (auto* inferredType = expression->inferredType()) {
                        entryPointIO.vertexOutputs = parseVertexReturnType(*inferredType);

                        if (auto* returnStruct = std::get_if<WGSL::Types::Struct>(inferredType)) {
                            for (auto& member : returnStruct->structure.members()) {
                                if (member.builtin() && *member.builtin() == WGSL::Builtin::ClipDistances) {
                                    if (auto* arrayType = std::get_if<WGSL::Types::Array>(member.type().inferredType())) {
                                        if (auto* size = std::get_if<unsigned>(&arrayType->size))
                                            entryPointIO.clipDistancesCount = *size;
                                    }
                                    break;
                                }
                            }
                        }
                    }
                }
                break;
            }
            case WGSL::ShaderStage::Fragment: {
                entryPointIO.fragmentInputs = parseFragmentInputs(entryPoint.function, entryPointIO);
                if (auto expression = entryPoint.function.maybeReturnType()) {
                    if (auto* inferredType = expression->inferredType())
                        entryPointIO.fragmentOutputs = parseFragmentReturnType(*inferredType, entryPoint, entryPointIO);
                }
                break;
            }
            case WGSL::ShaderStage::Compute:
                break;
            }
            result.append(WTF::move(entryPointIO));
        }
        return result;
    }

    std::expected<WGSLCompilation, String> compile(const String& entryPoint, WGSL::PipelineLayout* layout, std::span<const WebGPU::ConstantEntry> constants, WGSL::DeviceState&& deviceState) final
    {
        HashMap<String, WGSL::ConstantValue> wgslConstantValues;
        WGSLCompilation compilation;
        {
            auto prepareResult = WGSL::prepare(m_module, entryPoint, layout);
            if (auto* error = std::get_if<WGSL::Error>(&prepareResult))
                return makeUnexpected(error->message());

            auto& result = std::get<WGSL::PrepareResult>(prepareResult);
            auto iterator = result.entryPoints.find(entryPoint);
            if (iterator == result.entryPoints.end())
                return makeUnexpected(String());

            const auto& entryPointInformation = iterator->value;

            for (const auto& entry : constants) {
                auto& keyEntry = entry.key;
                auto indexIterator = entryPointInformation.specializationConstants.find(keyEntry);
                if (indexIterator == entryPointInformation.specializationConstants.end()) {
                    // Per WebGPU spec: providing a value for an override declared in the
                    // shader module but not statically used by this entry point is valid
                    // and the value is ignored. Returning an invalid pipeline only when
                    // the identifier does not refer to any override in the module.
                    if (m_module->containsOverride(keyEntry))
                        continue;
                    return makeUnexpected(String());
                }

                const auto& specializationConstant = indexIterator->value;
                switch (specializationConstant.type) {
                case WGSL::Reflection::SpecializationConstantType::Boolean: {
                    bool value = entry.value;
                    wgslConstantValues.set(keyEntry, value);
                    break;
                }
                case WGSL::Reflection::SpecializationConstantType::Float: {
                    if (entry.value < std::numeric_limits<float>::lowest() || entry.value > std::numeric_limits<float>::max())
                        return makeUnexpected(String());
                    float value = entry.value;
                    wgslConstantValues.set(keyEntry, value);
                    break;
                }
                case WGSL::Reflection::SpecializationConstantType::Int: {
                    if (entry.value < std::numeric_limits<int32_t>::min() || entry.value > std::numeric_limits<int32_t>::max())
                        return makeUnexpected(String());
                    int value = entry.value;
                    wgslConstantValues.set(keyEntry, value);
                    break;
                }
                case WGSL::Reflection::SpecializationConstantType::Unsigned: {
                    if (entry.value < 0 || entry.value > std::numeric_limits<uint32_t>::max())
                        return makeUnexpected(String());
                    unsigned value = entry.value;
                    wgslConstantValues.set(keyEntry, value);
                    break;
                }
                case WGSL::Reflection::SpecializationConstantType::Half: {
                    constexpr double halfMax = 0x1.ffcp15;
                    constexpr double halfLowest = -halfMax;
                    if (entry.value < halfLowest || entry.value > halfMax)
                        return makeUnexpected(String());
                    WGSL::half value = entry.value;
                    wgslConstantValues.set(keyEntry, value);
                    break;
                }
                }
            }

            auto generationResult = WGSL::generate(m_module, result, wgslConstantValues, WTF::move(deviceState));
            if (auto* generationError = std::get_if<WGSL::Error>(&generationResult))
                return makeUnexpected(generationError->message());

            compilation.msl = WTF::move(std::get<String>(generationResult));
            compilation.entryPointInformation = entryPointInformation;
        }

        compilation.resolvedConstantCount = wgslConstantValues.size();
        auto* computeInformation = std::get_if<WGSL::Reflection::Compute>(&compilation.entryPointInformation.typedEntryPoint);
        if (computeInformation && compilation.entryPointInformation.specializationConstants.size() == wgslConstantValues.size())
            compilation.workgroupSize = metalSize(m_module, computeInformation->workgroupSize, wgslConstantValues);
        return compilation;
    }

private:
    const UniqueRef<WGSL::ShaderModule> m_module;
};

static WGSLCheckResult cxxStaticCheck(const String& source, const WGSL::Configuration& configuration)
{
    auto checkResult = WGSL::staticCheck(source, std::nullopt, configuration);
    if (auto* failedCheck = std::get_if<WGSL::FailedCheck>(&checkResult))
        return WTF::move(*failedCheck);
    auto& successfulCheck = std::get<WGSL::SuccessfulCheck>(checkResult);
    return WGSLSuccessfulCheck { WTF::move(successfulCheck.warnings), makeUnique<CxxWGSLModule>(WTF::move(successfulCheck.ast)) };
}

#if ENABLE(WEBGPU_SWIFT)
// The Swift compiler built without optimization needs a larger stack than the WebGPU threads have; it then runs on its own thread.
static void runOnWGSLCompileThread(NOESCAPE const Function<void()>& work)
{
    auto stackSize = WebGPU::wgslRecommendedCompileStackSize();
    if (!stackSize) {
        work();
        return;
    }

    Thread::create("WGSL compile"_s, [&work] {
        work();
    }, ThreadType::Graphics, Thread::QOS::UserInteractive, Thread::SchedulingPolicy::Other, StackAllocationSpecification::RequestSize(stackSize))->waitForCompletion();
}

static void dumpMetalCodeIfNeeded(const String& metalCode)
{
    static bool dumpMetalCode = false;
    static std::once_flag onceFlag;
    std::call_once(onceFlag, [] {
        int dumpMetalCodeToken;
        notify_register_dispatch("com.apple.WebKit.WebGPU.TogglePrintMetalCode", &dumpMetalCodeToken, mainDispatchQueueSingleton(), ^(int) {
            dumpMetalCode = !dumpMetalCode;
        });
    });

    if (dumpMetalCode) {
        dataLogLn("Generated Metal code:");
        dataLogLn(metalCode);
    }
}

static Vector<WGSL::CompilationMessage> compilationMessages(const WGSLInterop::Messages& messages)
{
    return WTF::map(messages, [](auto& message) {
        return WGSL::CompilationMessage { message.message, WGSL::SourceSpan { message.lineNumber, message.lineOffset, message.offset, message.length } };
    });
}

static WGSL::Reflection::EntryPointInformation entryPointInformation(WGSLInterop::CompiledEntryPoint&& entryPoint)
{
    WGSL::Reflection::EntryPointInformation result;
    result.originalName = WTF::move(entryPoint.originalName);
    result.mangledName = WTF::move(entryPoint.mangledName);
    result.defaultLayout = WTF::move(entryPoint.defaultLayout);
    for (auto& constant : entryPoint.specializationConstants)
        result.specializationConstants.add(constant.key, WGSL::Reflection::SpecializationConstant { .mangledName = { }, .type = constant.type, .defaultValue = nullptr });
    switch (entryPoint.typedEntryPoint) {
    case WGSLInterop::TypedEntryPoint::Vertex:
        result.typedEntryPoint = WGSL::Reflection::Vertex { .invariantIsPresent = entryPoint.invariantIsPresent };
        break;
    case WGSLInterop::TypedEntryPoint::Fragment:
        result.typedEntryPoint = WGSL::Reflection::Fragment { };
        break;
    case WGSLInterop::TypedEntryPoint::Compute:
        result.typedEntryPoint = WGSL::Reflection::Compute { };
        break;
    }
    result.sizeForWorkgroupVariables = entryPoint.sizeForWorkgroupVariables;
    result.bindingCount = entryPoint.bindingCount;
    result.requiredImmediateSlots = entryPoint.requiredImmediateSlots;
    result.immediateSize = entryPoint.immediateSize;
    result.usesInvariant = entryPoint.usesInvariant;
    result.usesWorkgroupIndex = entryPoint.usesWorkgroupIndex;
    result.usesGlobalInvocationIndex = entryPoint.usesGlobalInvocationIndex;
    return result;
}

class SwiftWGSLModule final : public WGSLModule {
public:
    SwiftWGSLModule(WebGPU::WGSLShaderModule&& module, Vector<EntryPointIO>&& entryPoints)
        : m_module(WTF::move(module))
        , m_entryPoints(WTF::move(entryPoints))
    {
    }

    size_t memoryFootprint() const final { return m_module.memoryFootprint(); }
    Vector<EntryPointIO> entryPoints() const final { return m_entryPoints; }

    std::expected<WGSLCompilation, String> compile(const String& entryPoint, WGSL::PipelineLayout* layout, std::span<const WebGPU::ConstantEntry> constants, WGSL::DeviceState&& deviceState) final
    {
        auto pipelineConstants = WTF::map(constants, [](auto& constant) {
            return WGSLInterop::PipelineConstant { constant.key, constant.value };
        });
        WGSL::PipelineLayout unusedLayout;
        WGSLInterop::CompilationResult result;
        runOnWGSLCompileThread([&] {
            result = m_module.compile(entryPoint, layout ? *layout : unusedLayout, !!layout, pipelineConstants, deviceState.appleGPUFamily, deviceState.shaderValidationEnabled);
        });

        switch (result.failure) {
        case WGSLInterop::CompilationFailure::None:
            break;
        case WGSLInterop::CompilationFailure::PrepareFailed:
        case WGSLInterop::CompilationFailure::GenerateFailed:
            return makeUnexpected(WTF::move(result.errorMessage));
        case WGSLInterop::CompilationFailure::EntryPointNotFound:
        case WGSLInterop::CompilationFailure::InvalidPipelineConstant:
            return makeUnexpected(String());
        }

        dumpMetalCodeIfNeeded(result.msl);
        WGSLCompilation compilation {
            .msl = WTF::move(result.msl),
            .entryPointInformation = entryPointInformation(WTF::move(result.entryPoint)),
            .resolvedConstantCount = static_cast<size_t>(result.resolvedOverrideCount),
            .workgroupSize = std::nullopt,
        };
        if (result.workgroupSize)
            compilation.workgroupSize = MTLSizeMake(result.workgroupSize->width, result.workgroupSize->height, result.workgroupSize->depth);
        return compilation;
    }

private:
    mutable WebGPU::WGSLShaderModule m_module;
    const Vector<EntryPointIO> m_entryPoints;
};

static WGSLCheckResult swiftStaticCheck(const String& source, const WGSL::Configuration& configuration)
{
    WGSLInterop::Configuration swiftConfiguration {
        .maxBuffersPlusVertexBuffersForVertexStage = configuration.maxBuffersPlusVertexBuffersForVertexStage,
        .maxBuffersForFragmentStage = configuration.maxBuffersForFragmentStage,
        .maxBuffersForComputeStage = configuration.maxBuffersForComputeStage,
        .maximumCombinedWorkgroupVariablesSize = configuration.maximumCombinedWorkgroupVariablesSize,
        .supportedExtensions = WGSLInterop::rawExtensions(configuration),
    };
    WGSLInterop::StaticCheckResult checkResult;
    std::optional<WebGPU::WGSLShaderModule> module;
    runOnWGSLCompileThread([&] {
        if (auto checkedModule = WebGPU::wgslStaticCheck(source, swiftConfiguration, checkResult))
            module = checkedModule.get();
    });

    if (!module)
        return WGSL::FailedCheck { compilationMessages(checkResult.errors), compilationMessages(checkResult.warnings) };
    return WGSLSuccessfulCheck { compilationMessages(checkResult.warnings), makeUnique<SwiftWGSLModule>(WTF::move(*module), WTF::move(checkResult.entryPoints)) };
}
#endif

WGSLCheckResult WGSLModule::staticCheck(const String& source, const WGSL::Configuration& configuration)
{
#if ENABLE(WEBGPU_SWIFT)
    if (isWGSLSwiftEnabled())
        return swiftStaticCheck(source, configuration);
#endif
    return cxxStaticCheck(source, configuration);
}

} // namespace WebGPU::Metal
