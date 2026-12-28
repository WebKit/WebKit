/*
 * Copyright (C) 2024, 2025 Igalia S.L.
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

#if USE(COORDINATED_GRAPHICS)
#include "GraphicsLayerContentsDisplayDelegate.h"
#include <wtf/Ref.h>

namespace WebCore {

class GraphicsLayerContentsDisplayDelegateCoordinated : public GraphicsLayerContentsDisplayDelegate {
public:
    static Ref<GraphicsLayerContentsDisplayDelegateCoordinated> create()
    {
        return adoptRef(*new GraphicsLayerContentsDisplayDelegateCoordinated());
    }
    virtual ~GraphicsLayerContentsDisplayDelegateCoordinated();

private:
#if USE(TEXTURE_MAPPER)
    void setDisplayBuffer(std::unique_ptr<CoordinatedPlatformLayerBuffer>&&) final;
#else
    void setDisplayBuffer(RefPtr<CoordinatedPlatformLayerBuffer>&&) final;
    RefPtr<CoordinatedPlatformLayerBuffer> displayBuffer() final;
#endif
    void display(CoordinatedPlatformLayer&, std::optional<Damage>&&) final;

#if USE(SKIA)
    void setThreadSafeGrContext(const sk_sp<GrContextThreadSafeProxy>&) final;
#endif

protected:
    GraphicsLayerContentsDisplayDelegateCoordinated();

#if USE(TEXTURE_MAPPER)
    std::unique_ptr<CoordinatedPlatformLayerBuffer> m_displayBuffer;
#else
    RefPtr<CoordinatedPlatformLayerBuffer> m_displayBuffer;
#endif
};

} // namespace WebCore

#endif // USE(COORDINATED_GRAPHICS)
