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

#if ENABLE(WEBGPU)

#include "EventTarget.h"
#include "GPUBindGroupLayout.h"
#include "GPUCompilationInfo.h"
#include "JSDOMPromiseDeferredForward.h"
#include "WebGPUShaderModuleDescriptor.h"
#include <WebCore/WebGPUCppAPI.h>
#include <wtf/Ref.h>
#include <wtf/RefCountedAndCanMakeWeakPtr.h>
#include <wtf/WeakPtr.h>
#include <wtf/text/WTFString.h>

namespace WebCore {

class DeferredPromise;
class GPUDevice;
class ScriptExecutionContext;

class GPUShaderModule : public RefCountedAndCanMakeWeakPtr<GPUShaderModule> {
public:
    static Ref<GPUShaderModule> create(Ref<::WebGPU::ShaderModule>&& backing, WebGPUShaderModuleDescriptor&& descriptor, GPUDevice& device)
    {
        return adoptRef(*new GPUShaderModule(WTF::move(backing), WTF::move(descriptor), device));
    }

    NODELETE String label() const;
    void setLabel(String&&);

    using CompilationInfoPromise = DOMPromiseDeferred<IDLInterface<GPUCompilationInfo>>;
    void getCompilationInfo(ScriptExecutionContext&, CompilationInfoPromise&&);

    ::WebGPU::ShaderModule& backing() LIFETIME_BOUND { return m_backing; }
    const ::WebGPU::ShaderModule& backing() const LIFETIME_BOUND { return m_backing; }
    const WebGPUShaderModuleDescriptor& descriptor() const LIFETIME_BOUND { return m_descriptor; }

    NODELETE GPUDevice* device() const;

    bool hasActiveInspectorCanvasCallTracer() const;

private:
    GPUShaderModule(Ref<::WebGPU::ShaderModule>&&, WebGPUShaderModuleDescriptor&&, GPUDevice&);

    const Ref<::WebGPU::ShaderModule> m_backing;
    WebGPUShaderModuleDescriptor m_descriptor;
    WeakPtr<GPUDevice, WeakPtrImplWithEventTargetData> m_device;
};

}

#endif // ENABLE(WEBGPU)
