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

#include "WebGPUCompositorIntegration.h"
#include "WebGPUDevice.h"
#include <WebCore/WebGPUCppAPI.h>
#include <optional>
#include <wtf/MachSendRight.h>
#include <wtf/Ref.h>
#include <wtf/RefCountedAndCanMakeWeakPtr.h>
#include <wtf/text/WTFString.h>

namespace WebCore {
class ColorSpace;
class NativeImage;
class VideoFrame;

class GPUCompositorIntegration : public RefCountedAndCanMakeWeakPtr<GPUCompositorIntegration> {
public:
    static Ref<GPUCompositorIntegration> create(Ref<WebGPUCompositorIntegration>&& backing)
    {
        return adoptRef(*new GPUCompositorIntegration(WTF::move(backing)));
    }

#if PLATFORM(COCOA)
    uint32_t recreateRenderBuffers(int width, int height, WebCore::ColorSpace&&, WebCore::AlphaPremultiplication, ::WebGPU::TextureFormat, ::WebGPU::Device&) const;
    void prepareForDisplay(uint32_t frameIndex, CompletionHandler<void(MachSendRight&& displayBuffer, std::optional<uint32_t> replacedRenderBufferIndex)>&&);
#endif

    Seconds lastFrameGPUCost() const { return m_backing->lastFrameGPUCost(); }
    Seconds lastFramePresentStall() const { return m_backing->lastFramePresentStall(); }

    WebGPUCompositorIntegration& backing() LIFETIME_BOUND { return m_backing; }
    const WebGPUCompositorIntegration& backing() const LIFETIME_BOUND { return m_backing; }

    RefPtr<NativeImage> copyNativeImage(uint32_t bufferIndex);
#if ENABLE(MEDIA_STREAM) || ENABLE(WEB_CODECS)
    RefPtr<VideoFrame> copyVideoFrame(uint32_t bufferIndex);
#endif
    void updateContentsHeadroom(float);

private:
    GPUCompositorIntegration(Ref<WebGPUCompositorIntegration>&& backing)
        : m_backing(WTF::move(backing))
    {
    }

    const Ref<WebGPUCompositorIntegration> m_backing;
};

}

#endif // ENABLE(WEBGPU)
