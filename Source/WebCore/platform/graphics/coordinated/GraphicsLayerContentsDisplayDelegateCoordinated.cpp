/*
 * Copyright (C) 2025 Igalia S.L.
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

#include "config.h"
#include "GraphicsLayerContentsDisplayDelegateCoordinated.h"

#if USE(COORDINATED_GRAPHICS)
#include "CoordinatedPlatformLayer.h"

#if USE(TEXTURE_MAPPER)
#include "CoordinatedPlatformLayerBufferTextureMapper.h"
#else
#include "CoordinatedPlatformLayerBuffer.h"
#endif

namespace WebCore {

GraphicsLayerContentsDisplayDelegateCoordinated::GraphicsLayerContentsDisplayDelegateCoordinated() = default;

GraphicsLayerContentsDisplayDelegateCoordinated::~GraphicsLayerContentsDisplayDelegateCoordinated() = default;

#if USE(TEXTURE_MAPPER)
void GraphicsLayerContentsDisplayDelegateCoordinated::setDisplayBuffer(std::unique_ptr<CoordinatedPlatformLayerBuffer>&& displayBuffer)
{
    m_displayBuffer = WTF::move(displayBuffer);
}
#else
void GraphicsLayerContentsDisplayDelegateCoordinated::setDisplayBuffer(RefPtr<CoordinatedPlatformLayerBuffer>&& displayBuffer)
{
    m_displayBuffer = WTF::move(displayBuffer);
}

RefPtr<CoordinatedPlatformLayerBuffer> GraphicsLayerContentsDisplayDelegateCoordinated::displayBuffer()
{
    return m_displayBuffer;
}
#endif

void GraphicsLayerContentsDisplayDelegateCoordinated::display(CoordinatedPlatformLayer& layer, std::optional<Damage>&& dirtyRegion)
{
    assertIsMainThread();
#if USE(TEXTURE_MAPPER)
    assertIsHeld(layer.lock());
    if (m_displayBuffer)
        layer.setContentsBuffer(WTF::move(m_displayBuffer), WTF::move(dirtyRegion));
#else
    if (m_displayBuffer)
        layer.setContentsBuffer(Ref { *m_displayBuffer }, WTF::move(dirtyRegion));
#endif
}

#if USE(SKIA)
void GraphicsLayerContentsDisplayDelegateCoordinated::setThreadSafeGrContext(const sk_sp<GrContextThreadSafeProxy>& threadSafeGrContext)
{
    // FIXME: we could rebind the buffer for the new context.
    if (m_threadSafeGrContext != threadSafeGrContext)
        m_displayBuffer = nullptr;

    GraphicsLayerContentsDisplayDelegate::setThreadSafeGrContext(threadSafeGrContext);
}
#endif

} // namespace WebCore

#endif // USE(COORDINATED_GRAPHICS)
