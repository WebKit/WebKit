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

#pragma once

#include <WebCore/IntRect.h>
#include <WebCore/PlaceholderFrameIdentifier.h>
#include <WebCore/PlatformLayerIdentifier.h>
#include <optional>
#include <wtf/Forward.h>
#include <wtf/ThreadSafeRefCounted.h>

#if !USE(CA) && !USE(COORDINATED_GRAPHICS)
#include <WebCore/PlatformLayer.h>
#endif

#if USE(COORDINATED_GRAPHICS) && USE(SKIA)
WTF_IGNORE_WARNINGS_IN_THIRD_PARTY_CODE_BEGIN
#include <skia/gpu/ganesh/GrContextThreadSafeProxy.h>
WTF_IGNORE_WARNINGS_IN_THIRD_PARTY_CODE_END
#endif

namespace WebCore {
class ImageBuffer;
enum class ContentsFormat : uint8_t;
#if USE(CA)
class PlatformCALayer;
struct PlatformCALayerDelegatedContents;
#elif USE(COORDINATED_GRAPHICS)
class CoordinatedPlatformLayer;
class CoordinatedPlatformLayerBuffer;
class Damage;
#endif

enum class GraphicsLayerCompositingCoordinatesOrientation : uint8_t;

// Platform specific interface for attaching contents to GraphicsLayer.
// Responsible for creating compositor resources to show the particular contents
// in the platform specific GraphicsLayer.
class WEBCORE_EXPORT GraphicsLayerContentsDisplayDelegate : public ThreadSafeRefCounted<GraphicsLayerContentsDisplayDelegate> {
public:
    virtual ~GraphicsLayerContentsDisplayDelegate();

#if USE(CA)
    virtual void prepareToDelegateDisplay(PlatformCALayer&);
    // Must not detach the platform layer backing store.
    virtual void display(PlatformCALayer&) = 0;
    virtual GraphicsLayerCompositingCoordinatesOrientation orientation() const;
    virtual std::optional<PlatformCALayerDelegatedContents> delegatedContents() const;
#elif USE(COORDINATED_GRAPHICS)
    virtual void setDisplayBuffer(std::unique_ptr<CoordinatedPlatformLayerBuffer>&&) = 0;
    virtual void display(CoordinatedPlatformLayer&, std::optional<Damage>&&) = 0;
    // Called on the main thread with the layer that gets buffers without waiting for display().
    virtual void setTargetLayer(CoordinatedPlatformLayer&);
    virtual void clearTargetLayer(CoordinatedPlatformLayer&);
    virtual std::unique_ptr<CoordinatedPlatformLayerBuffer> takeDisplayBuffer();
#if USE(SKIA)
    void setThreadSafeGrContext(const sk_sp<GrContextThreadSafeProxy>&);
    const sk_sp<GrContextThreadSafeProxy>& threadSafeGrContext() const;
#endif

#else
    virtual PlatformLayer* platformLayer() const = 0;
#endif

#if USE(COORDINATED_GRAPHICS) && USE(SKIA)
protected:
    sk_sp<GrContextThreadSafeProxy> m_threadSafeGrContext;
#endif
};

class GraphicsLayerAsyncContentsDisplayDelegate : public GraphicsLayerContentsDisplayDelegate {
public:
    virtual ~GraphicsLayerAsyncContentsDisplayDelegate() = default;

    // The dirty rect is in buffer coordinates and relative to the previous frame.
    virtual bool WEBCORE_EXPORT tryCopyToLayer(ImageBuffer&, bool opaque, PlaceholderFrameIdentifier, const std::optional<IntRect>& dirtyRect) = 0;

    // Like tryCopyToLayer(), but for a buffer that nothing will draw into again, and leaving it to the
    // next rendering update to deliver where that is how the layer's contents reach the compositor.
    virtual bool setContentsForNextDisplay(ImageBuffer& buffer, bool opaque, PlaceholderFrameIdentifier frame) { return tryCopyToLayer(buffer, opaque, frame, std::nullopt); }

#if PLATFORM(COCOA)
    virtual bool tryDisplaySurface(const MachSendRight&, ContentsFormat, bool, PlaceholderFrameIdentifier) { return false; }
#elif USE(COORDINATED_GRAPHICS)
    // Shows a buffer that the compositor can use as-is (zero-copy).
    virtual bool tryDisplayBuffer(std::unique_ptr<CoordinatedPlatformLayerBuffer>&&, PlaceholderFrameIdentifier, const std::optional<IntRect>& /* dirtyRect */) { return false; }
    virtual bool needsFrame() { return false; }
#endif

    // Set only when the layer is hosted in another process, and so can be targeted from one.
    virtual std::optional<PlatformLayerIdentifier> destinationLayerID() const { return std::nullopt; }

    virtual bool isGraphicsLayerAsyncContentsDisplayDelegateCocoa() const { return false; }
    virtual bool isGraphicsLayerCARemoteAsyncContentsDisplayDelegate() const { return false; }
};

}
