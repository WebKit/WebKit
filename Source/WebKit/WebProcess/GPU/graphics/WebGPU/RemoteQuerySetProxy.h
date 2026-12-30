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

#if ENABLE(GPU_PROCESS) && ENABLE(WEBGPU)

#include "RemoteDeviceProxy.h"
#include "WebGPUIdentifier.h"
#include <WebCore/WebGPUCppAPI.h>
#include <wtf/TZoneMalloc.h>

namespace WebKit::WebGPU {

class RemoteQuerySetProxy final : public ::WebGPU::QuerySet {
    WTF_MAKE_TZONE_ALLOCATED(RemoteQuerySetProxy);
public:
    static Ref<RemoteQuerySetProxy> create(RemoteDeviceProxy& parent, WebGPUQuerySetIdentifier identifier, const ::WebGPU::QuerySetDescriptor& descriptor)
    {
        return adoptRef(*new RemoteQuerySetProxy(parent, identifier, descriptor.count, descriptor.type));
    }
    // An invalid query set, which, as the Metal one, has no count and no type.
    static Ref<RemoteQuerySetProxy> createInvalid(RemoteDeviceProxy& parent, WebGPUQuerySetIdentifier identifier)
    {
        return adoptRef(*new RemoteQuerySetProxy(parent, identifier, 0, std::nullopt));
    }

    virtual ~RemoteQuerySetProxy();

    RemoteDeviceProxy& parent() const LIFETIME_BOUND { return m_parent; }
    RemoteGPUProxy& root() LIFETIME_BOUND { return m_parent->root(); }
    WebGPUQuerySetIdentifier backing() const { return m_backing; }

    void destroy() final;
    uint32_t count() const final { return m_count; }
    std::optional<::WebGPU::QueryType> type() const final { return m_type; }

    void setLabel(RefPtr<StringImpl>&&) final;
    bool isValid() const final;

private:
    RemoteQuerySetProxy(RemoteDeviceProxy&, WebGPUQuerySetIdentifier, uint32_t count, std::optional<::WebGPU::QueryType>);

    RemoteQuerySetProxy(const RemoteQuerySetProxy&) = delete;
    RemoteQuerySetProxy(RemoteQuerySetProxy&&) = delete;
    RemoteQuerySetProxy& operator=(const RemoteQuerySetProxy&) = delete;
    RemoteQuerySetProxy& operator=(RemoteQuerySetProxy&&) = delete;

    template<typename T>
    [[nodiscard]] IPC::Error send(T&& message)
    {
        return protect(root().streamClientConnection())->send(std::forward<T>(message), backing());
    }

    WebGPUQuerySetIdentifier m_backing;
    const Ref<RemoteDeviceProxy> m_parent;
    const uint32_t m_count;
    const std::optional<::WebGPU::QueryType> m_type;
};

} // namespace WebKit::WebGPU

SPECIALIZE_TYPE_TRAITS_BEGIN(WebKit::WebGPU::RemoteQuerySetProxy)
    // In the Web Process, every WebGPU::QuerySet is a RemoteQuerySetProxy.
    static bool isType(const ::WebGPU::QuerySet&) { return true; }
SPECIALIZE_TYPE_TRAITS_END()

#endif // ENABLE(GPU_PROCESS) && ENABLE(WEBGPU)
