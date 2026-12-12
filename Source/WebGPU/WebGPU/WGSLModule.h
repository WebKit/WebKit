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

#import "WGSL.h"
#import "WGSLInterop.h"
#import <Metal/Metal.h>
#import <memory>
#import <span>
#import <wtf/StdLibExtras.h>
#import <wtf/Variant.h>

namespace WebGPU {
struct ConstantEntry;
}

namespace WebGPU::Metal {

class WGSLModule;

struct WGSLSuccessfulCheck {
    Vector<WGSL::Warning> warnings;
    std::unique_ptr<WGSLModule> module;
};

using WGSLCheckResult = Variant<WGSLSuccessfulCheck, WGSL::FailedCheck>;

struct WGSLCompilation {
    String msl;
    WGSL::Reflection::EntryPointInformation entryPointInformation;
    size_t resolvedConstantCount { 0 };
    // Set for a compute entry point whose overrides all have a value.
    std::optional<MTLSize> workgroupSize;
};

// A WGSL module that passed the static check, from either the Swift or the C++ compiler.
class WGSLModule {
    WTF_MAKE_TZONE_ALLOCATED(WGSLModule);
    WTF_MAKE_NONCOPYABLE(WGSLModule);
public:
    // The only place the implementation is chosen: the Swift compiler unless the WebKitWGSLSwiftEnabled default is NO.
    static WGSLCheckResult staticCheck(const String& source, const WGSL::Configuration&);

    virtual ~WGSLModule() = default;

    virtual size_t memoryFootprint() const = 0;
    virtual Vector<WGSLInterop::EntryPointIO> entryPoints() const = 0;

    // `explicitLayout` is null for a default layout; otherwise the shader-derived minBindingSize of every buffer is written into it.
    // The error is empty where the pipeline fails without a message.
    virtual std::expected<WGSLCompilation, String> compile(const String& entryPoint, WGSL::PipelineLayout* explicitLayout, std::span<const WebGPU::ConstantEntry>, WGSL::DeviceState&&) = 0;

protected:
    WGSLModule() = default;
};

bool isWGSLSwiftEnabled();

} // namespace WebGPU::Metal
