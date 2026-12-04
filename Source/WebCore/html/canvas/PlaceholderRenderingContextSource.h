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

#include <WebCore/PlaceholderFrameIdentifier.h>
#include <WebCore/PlaceholderRenderingContextIdentifier.h>
#include <memory>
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
struct ImageBufferTransferHandle;
enum class ContentsFormat : uint8_t;

// Thread-safe interface to submit frames from an OffscreenCanvas to the placeholder rendering context
// of the canvas element it was transferred from. When the OffscreenCanvas is transferred to another
// process, it gets a source there that forwards each frame back to the process owning the placeholder.
class PlaceholderRenderingContextSource : public ThreadSafeRefCounted<PlaceholderRenderingContextSource, WTF::DestructionThread::Main> {
    WTF_MAKE_NONCOPYABLE(PlaceholderRenderingContextSource);
public:
    virtual ~PlaceholderRenderingContextSource() = default;

    PlaceholderRenderingContextIdentifier identifier() const { return m_identifier.object(); }
    // How another process names this source's placeholder, should the OffscreenCanvas be transferred on.
    const RemotePlaceholderRenderingContextIdentifier& remoteIdentifier() const LIFETIME_BOUND { return m_identifier; }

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

    // Where a source in another process delivers its frames: straight to the placeholder, on the main
    // thread of the process that owns it. Returns false, leaving the frame's buffer unclaimed, if the
    // placeholder no longer exists or cannot take it.
    WEBCORE_EXPORT static bool commitFrameFromAnotherProcess(PlaceholderRenderingContextIdentifier, const ImageBufferTransferHandle&, PlaceholderFrameIdentifier, bool originClean, bool opaque);

    // Tells the embedder, on the main thread, that a placeholder exists or is gone, so that frames from
    // another process can be routed to it. Process wide rather than through the page, which the
    // placeholder's document has often lost by the time its canvas element is collected.
    using PlaceholderLifetimeHandler = void (*)(PlaceholderRenderingContextIdentifier);
    NODELETE WEBCORE_EXPORT static void setPlaceholderLifetimeHandlers(PlaceholderLifetimeHandler created, PlaceholderLifetimeHandler destroyed);

protected:
    explicit PlaceholderRenderingContextSource(const RemotePlaceholderRenderingContextIdentifier& identifier)
        : m_identifier(identifier)
    {
    }

private:
    const RemotePlaceholderRenderingContextIdentifier m_identifier;
};

} // namespace WebCore

#endif // ENABLE(OFFSCREEN_CANVAS)
