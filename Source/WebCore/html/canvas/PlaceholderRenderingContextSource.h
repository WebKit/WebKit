/*
 * Copyright (C) 2026 Apple Inc. All rights reserved.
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

#if ENABLE(OFFSCREEN_CANVAS)

#include <memory>
#include <optional>
#include <wtf/Forward.h>
#include <wtf/Function.h>
#include <wtf/Noncopyable.h>
#include <wtf/ThreadSafeRefCounted.h>

namespace WebCore {

class ImageBuffer;
class IntRect;
class IntSize;
#if USE(COORDINATED_GRAPHICS)
class CoordinatedPlatformLayerBuffer;
class GraphicsLayerContentsDisplayDelegate;
#endif
enum class ContentsFormat : uint8_t;

// Thread-safe interface to submit frames from an OffscreenCanvas to the placeholder rendering context
// of the canvas element it was transferred from.
class PlaceholderRenderingContextSource : public ThreadSafeRefCounted<PlaceholderRenderingContextSource, WTF::DestructionThread::Main> {
    WTF_MAKE_NONCOPYABLE(PlaceholderRenderingContextSource);
public:
    virtual ~PlaceholderRenderingContextSource() = default;

    // Called by the offscreen context to submit the frame. A null dirty rect means everything changed.
    virtual void setPlaceholderBuffer(ImageBuffer&, bool originClean, bool opaque, const std::optional<IntRect>& dirtyRect) = 0;

#if PLATFORM(COCOA)
    virtual bool setPlaceholderSurface(const MachSendRight&, ContentsFormat, const IntSize&, bool, bool) { return false; }
#elif USE(COORDINATED_GRAPHICS)
    virtual void prepareContentsDisplayDelegate(GraphicsLayerContentsDisplayDelegate&) { }
    virtual bool acceptsDisplayBuffer() const { return false; }
    virtual bool setPlaceholderDisplayBuffer(std::unique_ptr<CoordinatedPlatformLayerBuffer>&&, const IntSize&, bool, bool, const std::optional<IntRect>&) { return false; }
#endif

    virtual void setRecommitHandler(Function<void()>&&) { }

protected:
    PlaceholderRenderingContextSource() = default;
};

} // namespace WebCore

#endif // ENABLE(OFFSCREEN_CANVAS)
