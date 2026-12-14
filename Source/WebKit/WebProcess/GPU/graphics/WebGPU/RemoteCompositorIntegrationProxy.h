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

#include "RemoteGPUProxy.h"
#include "WebGPUIdentifier.h"
#include <WebCore/ColorSpace.h>
#include <WebCore/IntSize.h>
#include <WebCore/WebGPUCompositorIntegration.h>
#include <WebCore/WebGPUDevice.h>
#include <wtf/TZoneMalloc.h>

namespace WebCore {
class NativeImage;
}

namespace WebKit::WebGPU {

class RemoteCompositorIntegrationProxy final : public WebCore::WebGPUCompositorIntegration {
    WTF_MAKE_TZONE_ALLOCATED(RemoteCompositorIntegrationProxy);
public:
    static Ref<RemoteCompositorIntegrationProxy> create(RemoteGPUProxy& parent, WebGPUCompositorIntegrationIdentifier identifier)
    {
        return adoptRef(*new RemoteCompositorIntegrationProxy(parent, identifier));
    }

    virtual ~RemoteCompositorIntegrationProxy();

    RemoteGPUProxy& parent() const LIFETIME_BOUND { return m_parent; }
    RemoteGPUProxy& root() const LIFETIME_BOUND { return m_parent; }
    WebGPUCompositorIntegrationIdentifier backing() const { return m_backing; }

    RefPtr<WebCore::NativeImage> copyNativeImage(uint32_t bufferIndex) final;
#if ENABLE(MEDIA_STREAM) || ENABLE(WEB_CODECS)
    RefPtr<WebCore::VideoFrame> copyVideoFrame(uint32_t bufferIndex) final;
#endif

private:
    RemoteCompositorIntegrationProxy(RemoteGPUProxy&, WebGPUCompositorIntegrationIdentifier);

    RemoteCompositorIntegrationProxy(const RemoteCompositorIntegrationProxy&) = delete;
    RemoteCompositorIntegrationProxy(RemoteCompositorIntegrationProxy&&) = delete;
    RemoteCompositorIntegrationProxy& operator=(const RemoteCompositorIntegrationProxy&) = delete;
    RemoteCompositorIntegrationProxy& operator=(RemoteCompositorIntegrationProxy&&) = delete;

    bool isRemoteCompositorIntegrationProxy() const final { return true; }

    template<typename T>
    [[nodiscard]] IPC::Error send(T&& message)
    {
        return protect(root().streamClientConnection())->send(std::forward<T>(message), backing());
    }
    template<typename T>
    [[nodiscard]] IPC::Connection::SendSyncResult<T> sendSync(T&& message)
    {
        return protect(root().streamClientConnection())->sendSync(std::forward<T>(message), backing());
    }

#if PLATFORM(COCOA)
    uint32_t recreateRenderBuffers(int width, int height, WebCore::ColorSpace&&, WebCore::AlphaPremultiplication, ::WebGPU::TextureFormat, ::WebGPU::Device&) override;
    void prepareForDisplay(uint32_t frameIndex, CompletionHandler<void(MachSendRight&&, std::optional<uint32_t>)>&&) override;
#endif

    void updateContentsHeadroom(float) override;

    Seconds lastFrameGPUCost() const final { return m_lastFrameGPUCost; }
    Seconds lastFramePresentStall() const final { return m_lastFramePresentStall; }

    WebGPUCompositorIntegrationIdentifier m_backing;
    const Ref<RemoteGPUProxy> m_parent;
    Seconds m_lastFrameGPUCost { 0_s };
    Seconds m_lastFramePresentStall { 0_s };
    uint32_t m_renderBufferCount { 0 };
    WebCore::IntSize m_renderBufferSize;
    WebCore::ColorSpace m_renderBufferColorSpace { WebCore::ColorSpace::SRGB() };
    bool m_renderBufferHasAlpha { true };
    std::optional<float> m_contentsHeadroom;
};

} // namespace WebKit::WebGPU

SPECIALIZE_TYPE_TRAITS_BEGIN(WebKit::WebGPU::RemoteCompositorIntegrationProxy)
    static bool isType(const WebCore::WebGPUCompositorIntegration& integration) { return integration.isRemoteCompositorIntegrationProxy(); }
SPECIALIZE_TYPE_TRAITS_END()

#endif // ENABLE(GPU_PROCESS) && ENABLE(WEBGPU)
