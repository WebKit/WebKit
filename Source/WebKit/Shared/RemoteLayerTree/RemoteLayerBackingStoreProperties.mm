/*
 * Copyright (C) 2013-2021 Apple Inc. All rights reserved.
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

#import "config.h"
#import "RemoteLayerBackingStoreProperties.h"

#import <wtf/TZoneMallocInlines.h>
#import <wtf/text/TextStream.h>

namespace WebKit {

using namespace WebCore;

WTF_MAKE_TZONE_ALLOCATED_IMPL(RemoteLayerBackingStoreProperties);

void RemoteLayerBackingStoreProperties::dump(TextStream& ts) const
{
    auto dumpBuffer = [&](ASCIILiteral name, const std::optional<BufferAndBackendInfo>& bufferInfo) {
        ts.startGroup();
        ts << name << ' ';
        if (bufferInfo)
            ts << bufferInfo->resourceIdentifier << " backend generation "_s << bufferInfo->backendGeneration;
        else
            ts << "none"_s;
        ts.endGroup();
    };
    dumpBuffer("front buffer"_s, m_frontBufferInfo);
    dumpBuffer("back buffer"_s, m_backBufferInfo);
    dumpBuffer("secondaryBack buffer"_s, m_secondaryBackBufferInfo);

    ts.dumpProperty("has buffer handle"_s, !!bufferHandle());
#if HAVE(SUPPORT_HDR_DISPLAY)
    ts.dumpProperty("requested-headroom", m_maxRequestedEDRHeadroom);
#endif
}

RemoteLayerBackingStoreProperties::RemoteLayerBackingStoreProperties(ImageBufferBackendHandle&& handle, WebCore::PlaceholderFrameIdentifier frameIdentifier, bool opaque)
    : m_bufferHandle(WTF::move(handle))
    , m_contentsFrameIdentifier(frameIdentifier)
    , m_isOpaque(opaque)
    , m_type(RemoteLayerBackingStoreType::IOSurface)
{
}

void RemoteLayerBackingStoreProperties::setBackendHandle(BufferSetBackendHandle& bufferSetHandle)
{
    m_bufferHandle = std::exchange(bufferSetHandle.bufferHandle, std::nullopt);
    m_frontBufferInfo = bufferSetHandle.frontBufferInfo;
    m_backBufferInfo = bufferSetHandle.backBufferInfo;
    m_secondaryBackBufferInfo = bufferSetHandle.secondaryBackBufferInfo;
}

TextStream& operator<<(TextStream& ts, const RemoteLayerBackingStoreProperties& properties)
{
    properties.dump(ts);
    return ts;
}

} // namespace WebKit
