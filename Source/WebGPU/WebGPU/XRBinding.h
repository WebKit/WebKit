/*
 * Copyright (c) 2024 Apple Inc. All rights reserved.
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

#import <WebGPU/WebGPUCpp.h>
#import <utility>
#import <wtf/CompletionHandler.h>
#import <wtf/FastMalloc.h>
#import <wtf/Ref.h>
#import <wtf/WeakPtr.h>


namespace WebGPU::Metal {

class CommandEncoder;
class Device;
class XRProjectionLayer;
class XRSubImage;

class XRBinding final : public WebGPU::XRBinding {
    WTF_DEPRECATED_MAKE_FAST_ALLOCATED(XRBinding);
public:
    static Ref<XRBinding> create(Device& device)
    {
        return adoptRef(*new XRBinding(true, device));
    }
    static Ref<XRBinding> createInvalid(Device& device)
    {
        return adoptRef(*new XRBinding(device));
    }

    ~XRBinding();

    NODELETE void setLabel(RefPtr<StringImpl>&&) final;

    NODELETE bool isValid() const final;
    RefPtr<WebGPU::XRProjectionLayer> createProjectionLayer(const WebGPU::XRProjectionLayerDescriptor&) final;
    RefPtr<XRSubImage> getViewSubImage(XRProjectionLayer&);
    RefPtr<WebGPU::XRSubImage> getViewSubImage(WebGPU::XRProjectionLayer&) final;
    Device& device() LIFETIME_BOUND { return m_device; }

private:
    XRBinding(bool, Device&);
    XRBinding(Device&);

    const Ref<Device> m_device;
};

} // namespace WebGPU::Metal
