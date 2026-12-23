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

#import "HardwareCapabilities.h"
#import <Metal/Metal.h>
#import <WebGPU/WebGPUCpp.h>
#import <bmalloc/CompactAllocationMode.h>
#import <expected>
#import <wtf/Assertions.h>
#import <wtf/CompletionHandler.h>
#import <wtf/FastMalloc.h>
#import <wtf/HashSet.h>
#import <wtf/Ref.h>
#import <wtf/RefPtr.h>
#import <wtf/SwiftBridging.h>
#import <wtf/TZoneMalloc.h>
#import <wtf/ThreadSafeWeakPtr.h>
#import <wtf/WeakPtr.h>


namespace WebGPU::Metal {

class Device;
class Instance;

// https://gpuweb.github.io/gpuweb/#gpuadapter
class Adapter final : public WebGPU::Adapter {
    WTF_MAKE_TZONE_ALLOCATED(Adapter);
public:
    static Ref<Adapter> create(id<MTLDevice> device, Instance& instance, bool xrCompatible, HardwareCapabilities&& capabilities)
    {
        return adoptRef(*new Adapter(device, instance, xrCompatible, WTF::move(capabilities)));
    }
    static Ref<Adapter> createInvalid(Instance& instance)
    {
        return adoptRef(*new Adapter(instance));
    }

    ~Adapter();

    Vector<WebGPU::FeatureName> features() const final;
    const WebGPU::Limits& limits() const LIFETIME_BOUND final { return m_capabilities.limits; }
    const WebGPU::Limits limitsCopy() const { return m_capabilities.limits; }
    bool capabilitiesContainFeature(WebGPU::FeatureName feature) const { return m_capabilities.features.contains(feature); }
    WebGPU::AdapterInfo info() final;
    // The C API adapter info, which has members that WebGPU::AdapterInfo does not have.
    bool hasFeature(WebGPU::FeatureName);
    void requestDevice(const WebGPU::DeviceDescriptor&, CompletionHandler<void(std::expected<Ref<WebGPU::Device>, String>&&)>&&) final;

    void setLabel(String&&) final { }
    bool isValid() const final { return m_device; }
    id<MTLDevice> device() const { return m_device; }
    void makeInvalid() { m_device = nil; }
    NODELETE bool isXRCompatible() const final;

    RefPtr<WebGPU::Instance> instance() const final;
    // The Metal instance, for the callers that need what only it has.
    ThreadSafeWeakPtr<Instance> weakInstance() const { return m_instance; }

private:
    Adapter(id<MTLDevice>, Instance&, bool xrCompatible, HardwareCapabilities&&);
    Adapter(Instance&);

    id<MTLDevice> m_device { nil };
    const ThreadSafeWeakPtr<Instance> m_instance;

    const HardwareCapabilities m_capabilities { };
    bool m_deviceRequested { false };
    bool m_xrCompatible { false };
} DERIVED_CLASS_SWIFT_SHARED_REFERENCE(refAdapter, derefAdapter) SWIFT_PRIVATE_FILEID("WebGPU/Adapter.swift");

} // namespace WebGPU::Metal

#if !ENABLE(SWIFT_BASE_CLASS_ANNOTATIONS)
inline void refAdapter(WebGPU::Metal::Adapter* obj)
{
    obj->ref();
}

inline void derefAdapter(WebGPU::Metal::Adapter* obj)
{
    obj->deref();
}
#endif
