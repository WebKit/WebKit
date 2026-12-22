/*
 * Copyright (c) 2021-2022 Apple Inc. All rights reserved.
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

#import "ASTInterpolateAttribute.h"
#import "CallGraph.h"
#import "Device.h"
#import "WGSL.h"
#import <WebGPU/WebGPUCpp.h>
#import <variant>
#import <wtf/CompletionHandler.h>
#import <wtf/FastMalloc.h>
#import <wtf/Ref.h>
#import <wtf/RefPtr.h>
#import <wtf/SwiftBridging.h>
#import <wtf/TZoneMalloc.h>
#import <wtf/text/StringHash.h>
#import <wtf/text/WTFString.h>


namespace WGSL {
namespace AST {
class Function;
}
struct Type;
}

namespace WebGPU::Metal {

class Device;
class PipelineLayout;

// https://gpuweb.github.io/gpuweb/#gpushadermodule
class ShaderModule final : public WebGPU::ShaderModule {
    WTF_MAKE_TZONE_ALLOCATED(ShaderModule);

    // The AST of a valid module lives in m_ast, which can be released and rebuilt from m_source.
    struct ValidCheck {
        Vector<WGSL::Warning> warnings;
    };
    using CheckResult = Variant<ValidCheck, WGSL::FailedCheck, std::monostate>;
public:
    struct PendingCheck;
    struct PendingValidationState;
    static Ref<ShaderModule> create(WGSL::SuccessfulCheck&& successfulCheck, String&& source, WGSL::Configuration&& configuration, HashMap<String, Ref<PipelineLayout>>&& pipelineLayoutHints, HashMap<RefPtr<StringImpl>, WGSL::Reflection::EntryPointInformation>&& entryPointInformation, id<MTLLibrary> library, Device& device)
    {
        Ref shaderModule = adoptRef(*new ShaderModule(WTF::move(successfulCheck), WTF::move(source), WTF::move(configuration), WTF::move(pipelineLayoutHints), WTF::move(entryPointInformation), library, device));
        shaderModule->retainASTRecently();
        return shaderModule;
    }
    static Ref<ShaderModule> createPending(String&& source, WGSL::Configuration&& configuration, Ref<PendingCheck>&& pendingCheck, std::unique_ptr<PendingValidationState>&& pendingValidationState, Device& device)
    {
        return adoptRef(*new ShaderModule(WTF::move(source), WTF::move(configuration), WTF::move(pendingCheck), WTF::move(pendingValidationState), device));
    }
    static Ref<ShaderModule> createInvalid(Device& device, CheckResult&& checkResult = std::monostate { })
    {
        return adoptRef(*new ShaderModule(device, WTF::move(checkResult)));
    }

    ~ShaderModule();

    void compilationInfo(CompletionHandler<void(WebGPU::CompilationInfo&&)>&&) final;
    void setLabel(String&&) final;

    bool isValid() const final;
    void ensureCompiled() const;
    NODELETE bool hasCompletedPendingCheck() const;

    static WGSL::PipelineLayout convertPipelineLayout(const PipelineLayout&);
    static id<MTLLibrary> createLibrary(id<MTLDevice>, StringImpl* msl, String&& label, NSError **, WGSL::DeviceState&&);
    static id<MTLLibrary> createLibrary(id<MTLDevice>, NSString *msl, NSString *label, NSError **, const WGSL::DeviceState&);
    static void createLibraryAsync(id<MTLDevice>, NSString *msl, NSString *label, const WGSL::DeviceState&, CompletionHandler<void(id<MTLLibrary>, NSError *)>&&);

    class ASTHandle {
        WTF_MAKE_NONCOPYABLE(ASTHandle);
    public:
        ASTHandle() = default;
        ASTHandle(ASTHandle&&);
        ASTHandle& operator=(ASTHandle&&);
        ~ASTHandle();

        WGSL::ShaderModule* get() const { return m_ast; }
        WGSL::ShaderModule& operator*() const { ASSERT(m_ast); return *m_ast; }
        WGSL::ShaderModule* operator->() const { ASSERT(m_ast); return m_ast; }
        explicit operator bool() const { return !!m_ast; }

    private:
        friend class ShaderModule;
        enum AdoptIncrementedCountTag { AdoptIncrementedCount };
        ASTHandle(const ShaderModule&, WGSL::ShaderModule&, AdoptIncrementedCountTag);

        RefPtr<const ShaderModule> m_shaderModule;
        WGSL::ShaderModule* m_ast { nullptr };
    };

    ASTHandle ast() const;
    void evictAST() const;
    static void purgeAllCachedASTs();

    const PipelineLayout* pipelineLayoutHint(const String&) const;
    const WGSL::Reflection::EntryPointInformation* entryPointInformation(const String&) const;
    id<MTLLibrary> library() const { return m_library; }

    NODELETE Device& device() const final { return m_device; }
    NODELETE const String& defaultVertexEntryPoint() const;
    NODELETE const String& defaultFragmentEntryPoint() const;
    NODELETE const String& defaultComputeEntryPoint() const;

    using VertexStageIn = HashMap<uint32_t, WebGPU::VertexFormat>;
    using FragmentOutputs = HashMap<uint32_t, MTLDataType>;
    struct VertexOutputFragmentInput {
        MTLDataType dataType { MTLDataTypeNone };
        std::optional<WGSL::AST::Interpolation> interpolation { std::nullopt };
    };
    using VertexOutputs = HashMap<uint32_t, VertexOutputFragmentInput>;
    using FragmentInputs = VertexOutputs;
    const FragmentOutputs* fragmentReturnTypeForEntryPoint(const String&) const;
    const FragmentInputs* fragmentInputsForEntryPoint(const String&) const;
    const VertexStageIn* stageInTypesForEntryPoint(const String&) const;
    const VertexOutputs* vertexReturnTypeForEntryPoint(const String&) const;
    bool usesFrontFacingInInput(const String&) const;
    bool usesSampleIndexInInput(const String&) const;
    bool usesSampleMaskInInput(const String&) const;
    bool usesSampleMaskInOutput(const String&) const;
    bool usesFragDepth(const String&) const;
    bool usesDualSourceBlending(const String&) const;
    bool usesPrimitiveIndexInInput(const String&) const;
    bool usesSubgroupInvocationIdInInput(const String&) const;
    bool usesSubgroupSizeInInput(const String&) const;
    uint32_t clipDistancesCount(const String&) const;

private:
    ShaderModule(WGSL::SuccessfulCheck&&, String&& source, WGSL::Configuration&&, HashMap<String, Ref<PipelineLayout>>&&, HashMap<RefPtr<StringImpl>, WGSL::Reflection::EntryPointInformation>&&, id<MTLLibrary>, Device&);
    ShaderModule(String&& source, WGSL::Configuration&&, Ref<PendingCheck>&&, std::unique_ptr<PendingValidationState>&&, Device&);
    ShaderModule(Device&, CheckResult&&);

    friend struct ASTCacheState;
    void populateEntryPointMetadata();
    void finalizePendingCheck();
    void retainASTRecently() const;

    CheckResult m_checkResult { std::monostate { } };
    // AST is many times the size of its source, so retained ASTs are bounded by a byte budget.
    const String m_source;
    const std::optional<WGSL::Configuration> m_configuration;
    RefPtr<PendingCheck> m_pendingCheck;
    std::unique_ptr<PendingValidationState> m_pendingValidationState;
    Vector<CompletionHandler<void(WebGPU::CompilationInfo&&)>> m_pendingCompilationInfoCallbacks;
    mutable std::unique_ptr<WGSL::ShaderModule> m_ast;
    mutable size_t m_astFootprint { 0 };
    SUPPRESS_UNCOUNTED_MEMBER mutable const ShaderModule* m_prevCachedAST { nullptr };
    SUPPRESS_UNCOUNTED_MEMBER mutable const ShaderModule* m_nextCachedAST { nullptr };
    mutable unsigned m_astHandleCount { 0 };
    mutable bool m_astEvicted { false };
    mutable bool m_inASTCache { false };
    const HashMap<String, Ref<PipelineLayout>> m_pipelineLayoutHints;
    const HashMap<RefPtr<StringImpl>, WGSL::Reflection::EntryPointInformation> m_entryPointInformation;
    const id<MTLLibrary> m_library { nil }; // This is only non-null if we could compile the module early.
    void populateFragmentInputs(const WGSL::Type&, ShaderModule::FragmentInputs&, const String&);
    FragmentInputs parseFragmentInputs(const WGSL::AST::Function&, const String& entryPointName);
    void populateOutputState(const String&, WGSL::Builtin);

    ShaderModule::FragmentOutputs parseFragmentReturnType(const WGSL::Type&, const WGSL::CallGraph::EntryPoint&, const String& entryPointName);

    const Ref<Device> m_device;
    HashMap<String, FragmentOutputs> m_fragmentReturnTypeForEntryPoint;
    HashMap<String, FragmentInputs> m_fragmentInputsForEntryPoint;
    HashMap<String, VertexOutputs> m_vertexReturnTypeForEntryPoint;
    HashMap<String, VertexStageIn> m_stageInTypesForEntryPoint;

    String m_defaultVertexEntryPoint;
    String m_defaultFragmentEntryPoint;
    String m_defaultComputeEntryPoint;

    struct ShaderModuleState {
        bool usesFrontFacingInInput { false };
        bool usesSampleIndexInInput { false };
        bool usesSampleMaskInInput { false };
        bool usesSampleMaskInOutput { false };
        bool usesFragDepth { false };
        bool usesDualSourceBlending { false };
        bool usesPrimitiveIndexInInput { false };
        bool usesSubgroupInvocationIdInInput { false };
        bool usesSubgroupSizeInInput { false };
        uint32_t clipDistancesCount { 0 }; // Number of clip distances (0 if not used)
    };
    const ShaderModuleState* shaderModuleState(const String&) const;
    ShaderModuleState& populateShaderModuleState(const String&);
    HashMap<String, ShaderModuleState> m_usageInformationPerEntryPoint;
} DERIVED_CLASS_SWIFT_SHARED_REFERENCE(refShaderModule, derefShaderModule) SWIFT_PRIVATE_FILEID("WebGPU/ShaderModule.swift");

} // namespace WebGPU::Metal

#if !ENABLE(SWIFT_BASE_CLASS_ANNOTATIONS)
inline void refShaderModule(WebGPU::Metal::ShaderModule* obj)
{
    obj->ref();
}

inline void derefShaderModule(WebGPU::Metal::ShaderModule* obj)
{
    obj->deref();
}
#endif
