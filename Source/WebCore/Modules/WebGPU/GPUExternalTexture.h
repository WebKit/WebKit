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

#include "EventTarget.h"
#include "PredefinedColorSpace.h"
#include <WebCore/WebGPUCppAPI.h>
#include <optional>
#include <utility>
#include <wtf/Ref.h>
#include <wtf/RefCountedAndCanMakeWeakPtr.h>
#include <wtf/WeakPtr.h>
#include <wtf/text/WTFString.h>

namespace WebCore {

class GPUDevice;

class GPUExternalTexture : public RefCountedAndCanMakeWeakPtr<GPUExternalTexture> {
public:
    static Ref<GPUExternalTexture> create(Ref<::WebGPU::ExternalTexture>&& backing, RefPtr<StringImpl>&& label, PredefinedColorSpace colorSpace, float linearHeadroom, GPUDevice& device)
    {
        return adoptRef(*new GPUExternalTexture(WTF::move(backing), WTF::move(label), colorSpace, linearHeadroom, device));
    }

    NODELETE RefPtr<StringImpl> label() const;
    void setLabel(RefPtr<StringImpl>&&);

    ::WebGPU::ExternalTexture& backing() LIFETIME_BOUND { return m_backing; }
    const ::WebGPU::ExternalTexture& backing() const LIFETIME_BOUND { return m_backing; }
    void destroy();
    void undestroy();
    bool isDestroyed() const { return m_destroyed; }
    void activate() { m_active = true; }
    void deactivate() { m_active = false; }
    bool isActive() const { return m_active; }
    PredefinedColorSpace colorSpace() const { return m_colorSpace; }
    float linearHeadroom() const { return m_linearHeadroom; }
#if ENABLE(VIDEO)
    std::optional<unsigned> takeVideoFrameCallbackIdentifier() { return std::exchange(m_videoFrameCallbackIdentifier, std::nullopt); }
    void setVideoFrameCallbackIdentifier(std::optional<unsigned> identifier) { m_videoFrameCallbackIdentifier = identifier; }
#endif

    NODELETE GPUDevice* device() const;

    bool hasActiveInspectorCanvasCallTracer() const;

private:
    GPUExternalTexture(Ref<::WebGPU::ExternalTexture>&&, RefPtr<StringImpl>&& label, PredefinedColorSpace, float linearHeadroom, GPUDevice&);

    const Ref<::WebGPU::ExternalTexture> m_backing;
    RefPtr<StringImpl> m_label;
    PredefinedColorSpace m_colorSpace { PredefinedColorSpace::SRGB };
    float m_linearHeadroom { ::WebGPU::unspecifiedLinearHeadroom };
    WeakPtr<GPUDevice, WeakPtrImplWithEventTargetData> m_device;
    bool m_destroyed { false };
    bool m_active { false };
#if ENABLE(VIDEO)
    std::optional<unsigned> m_videoFrameCallbackIdentifier;
#endif
};

}
