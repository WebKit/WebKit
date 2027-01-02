/*
 * Copyright (C) 2013-2018 Apple Inc. All rights reserved.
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

#include "BufferAndBackendInfo.h"
#include "ImageBufferBackendHandle.h"
#include "ImageBufferSetIdentifier.h"
#include "WebKitSharedExportMacros.h"
#include <WebCore/IntRect.h>
#include <WebCore/PlaceholderFrameIdentifier.h>
#include <wtf/Noncopyable.h>
#include <wtf/TZoneMalloc.h>

namespace WebKit {

enum class RemoteLayerBackingStoreType : bool {
    IOSurface,
    Bitmap
};

// The subset of RemoteLayerBackingStore that gets serialized into the UI
// process, and gets applied to the CALayer.
class RemoteLayerBackingStoreProperties {
    WTF_MAKE_TZONE_ALLOCATED(RemoteLayerBackingStoreProperties);
    WTF_MAKE_NONCOPYABLE(RemoteLayerBackingStoreProperties);
public:
    RemoteLayerBackingStoreProperties() = default;
    RemoteLayerBackingStoreProperties(RemoteLayerBackingStoreProperties&&) = default;
    WEBKIT_SHARED_EXPORT RemoteLayerBackingStoreProperties(ImageBufferBackendHandle&&, WebCore::PlaceholderFrameIdentifier, bool opaque);

    const std::optional<ImageBufferBackendHandle>& bufferHandle() const LIFETIME_BOUND { return m_bufferHandle; };
    std::optional<ImageBufferBackendHandle>& bufferHandle() LIFETIME_BOUND { return m_bufferHandle; }

    void dump(WTF::TextStream&) const;

    std::optional<ImageBufferSetIdentifier> bufferSetIdentifier() { return m_bufferSet; }
    WEBKIT_SHARED_EXPORT void setBackendHandle(BufferSetBackendHandle&);

    std::optional<WebCore::PlaceholderFrameIdentifier> contentsFrameIdentifier() const { return m_contentsFrameIdentifier; };

    const std::optional<BufferAndBackendInfo>& frontBufferInfo() const LIFETIME_BOUND { return m_frontBufferInfo; }
    const std::optional<BufferAndBackendInfo>& backBufferInfo() const LIFETIME_BOUND { return m_backBufferInfo; }
    const std::optional<BufferAndBackendInfo>& secondaryBackBufferInfo() const LIFETIME_BOUND { return m_secondaryBackBufferInfo; }
    std::optional<WebCore::IntRect> paintedRect() const { return m_paintedRect; }
#if ENABLE(RE_DYNAMIC_CONTENT_SCALING)
    std::optional<WebCore::DynamicContentScalingDisplayList>& displayListBufferHandle() LIFETIME_BOUND { return m_displayListBufferHandle; }
#endif
    bool isOpaque() const { return m_isOpaque; }
    RemoteLayerBackingStoreType type() const { return m_type; }
#if HAVE(SUPPORT_HDR_DISPLAY)
    float maxRequestedEDRHeadroom() const { return m_maxRequestedEDRHeadroom; }
#endif

private:
    friend struct IPC::ArgumentCoder<RemoteLayerBackingStoreProperties>;

    std::optional<ImageBufferBackendHandle> m_bufferHandle;

    std::optional<ImageBufferSetIdentifier> m_bufferSet;

    std::optional<BufferAndBackendInfo> m_frontBufferInfo;
    std::optional<BufferAndBackendInfo> m_backBufferInfo;
    std::optional<BufferAndBackendInfo> m_secondaryBackBufferInfo;
    std::optional<WebCore::PlaceholderFrameIdentifier> m_contentsFrameIdentifier;

    std::optional<WebCore::IntRect> m_paintedRect;

#if ENABLE(RE_DYNAMIC_CONTENT_SCALING)
    std::optional<WebCore::DynamicContentScalingDisplayList> m_displayListBufferHandle;
#endif

    bool m_isOpaque { false };
    RemoteLayerBackingStoreType m_type;
#if HAVE(SUPPORT_HDR_DISPLAY)
    float m_maxRequestedEDRHeadroom { 1 };
#endif
};

WEBKIT_SHARED_EXPORT WTF::TextStream& operator<<(WTF::TextStream&, const RemoteLayerBackingStoreProperties&);

} // namespace WebKit
