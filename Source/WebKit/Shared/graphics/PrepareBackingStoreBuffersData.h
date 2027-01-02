/*
 * Copyright (C) 2020 Apple Inc. All rights reserved.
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

#if ENABLE(GPU_PROCESS)

#include "BufferIdentifierSet.h"
#include "ImageBufferBackendHandle.h"
#include "ImageBufferSetIdentifier.h"
#include "WebKitSharedExportMacros.h"
#include <WebCore/FloatRect.h>
#include <WebCore/Region.h>
#include <WebCore/RenderingResourceIdentifier.h>

namespace WTF {
class TextStream;
}

namespace WebKit {

enum class SwapBuffersDisplayRequirement : uint8_t {
    NeedsFullDisplay,
    NeedsNormalDisplay,
    NeedsNoDisplay
};

using PaintRectList = Vector<WebCore::FloatRect, 5>;

WEBKIT_SHARED_EXPORT PaintRectList computePaintingRects(const WebCore::Region& dirtyRegion, float resolutionScale);

struct ImageBufferSetPrepareBufferForDisplayInputData {
    ImageBufferSetIdentifier remoteBufferSet;
    WebCore::Region dirtyRegion;
    bool supportsPartialRepaint { true };
    bool hasEmptyDirtyRegion { true };
    bool requiresClearedPixels { true };
};

struct ImageBufferSetPrepareBufferForDisplayOutputData {
    std::optional<ImageBufferBackendHandle> backendHandle;
    SwapBuffersDisplayRequirement displayRequirement { SwapBuffersDisplayRequirement::NeedsNoDisplay };
    BufferIdentifierSet bufferCacheIdentifiers;
};

WEBKIT_SHARED_EXPORT WTF::TextStream& operator<<(WTF::TextStream&, SwapBuffersDisplayRequirement);
WEBKIT_SHARED_EXPORT WTF::TextStream& operator<<(WTF::TextStream&, const ImageBufferSetPrepareBufferForDisplayInputData&);
WTF::TextStream& operator<<(WTF::TextStream&, const ImageBufferSetPrepareBufferForDisplayOutputData&);

} // namespace WebKit

#endif // ENABLE(GPU_PROCESS)
