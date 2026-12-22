/*
 * Copyright (C) 2021 Apple Inc. All rights reserved.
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
#include "GraphicsLayerContentsDisplayDelegate.h"

#if USE(CA)
#include "GraphicsLayerCA.h"
#include "IOSurface.h"
#include "PlatformCALayerDelegatedContents.h"
#elif USE(COORDINATED_GRAPHICS)
#if USE(TEXTURE_MAPPER)
#include "CoordinatedPlatformLayerBufferTextureMapper.h"
#else
#include "CoordinatedPlatformLayerBuffer.h"
#endif
#endif

namespace WebCore {

GraphicsLayerContentsDisplayDelegate::~GraphicsLayerContentsDisplayDelegate() = default;

#if USE(CA)
void GraphicsLayerContentsDisplayDelegate::prepareToDelegateDisplay(PlatformCALayer&)
{
}

GraphicsLayerCompositingCoordinatesOrientation GraphicsLayerContentsDisplayDelegate::orientation() const
{
    return GraphicsLayerCA::defaultContentsOrientation;
}

std::optional<PlatformCALayerDelegatedContents> GraphicsLayerContentsDisplayDelegate::delegatedContents() const
{
    return std::nullopt;
}
#endif

#if USE(COORDINATED_GRAPHICS)
void GraphicsLayerContentsDisplayDelegate::setTargetLayer(CoordinatedPlatformLayer&)
{
}

void GraphicsLayerContentsDisplayDelegate::clearTargetLayer(CoordinatedPlatformLayer&)
{
}

#if !USE(TEXTURE_MAPPER)
std::unique_ptr<CoordinatedPlatformLayerBuffer> GraphicsLayerContentsDisplayDelegate::takeDisplayBuffer()
{
    return nullptr;
}
#endif
#endif

#if USE(COORDINATED_GRAPHICS) && USE(SKIA)
void GraphicsLayerContentsDisplayDelegate::setThreadSafeGrContext(const sk_sp<GrContextThreadSafeProxy>& threadSafeGrContext)
{
    m_threadSafeGrContext = threadSafeGrContext;
}

const sk_sp<GrContextThreadSafeProxy>& GraphicsLayerContentsDisplayDelegate::threadSafeGrContext() const
{
    return m_threadSafeGrContext;
}
#endif

} // namespace WebCore
