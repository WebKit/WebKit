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

#pragma once

#include "ASTInterpolateAttribute.h"
#include "WGSL.h"
#include <cstdint>
#include <optional>
#include <wtf/HashMap.h>
#include <wtf/Vector.h>
#include <wtf/text/WTFString.h>

namespace WGSL {

void setSwiftEnabledForTesting(std::optional<bool>);

struct SwiftEntryPointLocationInfo {
    uint32_t location { 0 };
    Types::Primitive::Kind primitiveKind { Types::Primitive::F32 };
    uint8_t vectorSize { 1 };
    std::optional<AST::Interpolation> interpolation;
};

struct SwiftEntryPointStaticMetadata {
    String originalName;
    ShaderStage stage { ShaderStage::Vertex };
    Vector<SwiftEntryPointLocationInfo> vertexStageIn;
    Vector<SwiftEntryPointLocationInfo> vertexOutputs;
    Vector<SwiftEntryPointLocationInfo> fragmentInputs;
    Vector<SwiftEntryPointLocationInfo> fragmentOutputs;
    uint32_t clipDistancesCount { 0 };
    bool usesFrontFacingInInput { false };
    bool usesSampleIndexInInput { false };
    bool usesSampleMaskInInput { false };
    bool usesSampleMaskInOutput { false };
    bool usesFragDepth { false };
    bool usesDualSourceBlending { false };
    bool usesPrimitiveIndexInInput { false };
    bool usesSubgroupInvocationIdInInput { false };
    bool usesSubgroupSizeInInput { false };
};

namespace SwiftBridge {

#if ENABLE(WEBGPU_SWIFT)
bool isAvailable();
Variant<SuccessfulCheck, FailedCheck> staticCheck(StringImpl* wgsl, const Configuration&);
Variant<PrepareResult, Error> prepare(ShaderModule&, const HashMap<RefPtr<StringImpl>, PipelineLayout*>&);
Variant<RefPtr<StringImpl>, Error> generate(ShaderModule&, PrepareResult&, HashMap<RefPtr<StringImpl>, ConstantValue>&, const DeviceState&);
std::optional<EvaluatedWorkgroupSize> evaluateWorkgroupSize(const ShaderModule&, const Reflection::WorkgroupSize&, const HashMap<RefPtr<StringImpl>, ConstantValue>&);
void releaseShaderModule(void*);
void releasePrepareResult(void*);
size_t memoryFootprint(void*);
bool containsOverride(void*, StringImpl* key);
#endif

} // namespace SwiftBridge

class SwiftModuleHandle {
public:
    SwiftModuleHandle() = default;
    explicit SwiftModuleHandle(void* ptr)
        : m_ptr(ptr)
    {
    }
    SwiftModuleHandle(SwiftModuleHandle&& other)
        : m_ptr(std::exchange(other.m_ptr, nullptr))
    {
    }
    SwiftModuleHandle& operator=(SwiftModuleHandle&& other)
    {
        if (this != &other) {
            reset();
            m_ptr = std::exchange(other.m_ptr, nullptr);
        }
        return *this;
    }
    SwiftModuleHandle(const SwiftModuleHandle&) = delete;
    SwiftModuleHandle& operator=(const SwiftModuleHandle&) = delete;
    ~SwiftModuleHandle()
    {
        if (m_ptr)
            reset();
    }

    void reset();

    void* get() const { return m_ptr; }
    explicit operator bool() const { return !!m_ptr; }

private:
    void* m_ptr { nullptr };
};

} // namespace WGSL
