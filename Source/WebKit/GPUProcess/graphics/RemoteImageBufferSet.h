/*
 * Copyright (C) 2020-2023 Apple Inc. All rights reserved.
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

#if ENABLE(GPU_PROCESS)

#include "IPCEvent.h"
#include "ImageBufferSetIdentifier.h"
#include "PrepareBackingStoreBuffersData.h"
#include "RemoteGraphicsContextIdentifier.h"
#include "RemoteImageBufferSetConfiguration.h"
#include "RenderingUpdateID.h"
#include "ScopedActiveMessageReceiveQueue.h"
#include "StreamConnectionWorkQueue.h"
#include "StreamMessageReceiver.h"
#include <WebCore/ImageBuffer.h>
#include <wtf/RetainPtr.h>

#if HAVE(IOSURFACE)
#include <IOSurface/IOSurfaceRef.h>
#include <span>
#include <wtf/MachSendRight.h>
#endif
#if ENABLE(MODEL_PROCESS) && ENABLE(SPATIAL_PORTAL)
#include <wtf/Markable.h>
#include <wtf/UUID.h>
#endif
#if ENABLE(RE_DYNAMIC_CONTENT_SCALING)
#include <WebCore/DynamicContentScalingDisplayList.h>
#endif

namespace WebKit {

class RemoteImageBufferGraphicsContext;
class RemoteRenderingBackend;

class RemoteImageBufferSet : public IPC::StreamMessageReceiver {
public:
    static Ref<RemoteImageBufferSet> create(ImageBufferSetIdentifier, RemoteGraphicsContextIdentifier, RemoteRenderingBackend&);
    ~RemoteImageBufferSet();
    void stopListeningForIPC();

    // Ensures frontBuffer is valid, either by swapping an existing back
    // buffer, or allocating a new one.
    void ensureBufferForDisplay(ImageBufferSetPrepareBufferForDisplayInputData&, SwapBuffersDisplayRequirement&, bool isSync);

    // Initializes the contents of the new front buffer using the previous
    // frames (if applicable), clips to the dirty region, and clears the pixels
    // to be drawn (unless drawing will be opaque).
    void prepareBufferForDisplay(const WebCore::Region& dirtyRegion, bool requiresClearedPixels);

    bool makeBuffersVolatile(OptionSet<BufferInSetType> requestedBuffers, OptionSet<BufferInSetType>& volatileBuffers, bool forcePurge);

    bool isPreparingForDisplay() const { return m_context.get(); }

#if HAVE(IOSURFACE)
    struct ExternalReadResult {
        RetainPtr<IOSurfaceRef> surface;
        uint64_t bufferIdentifier { 0 };
        bool isBusy { false };
    };
    ExternalReadResult frontBufferSurfaceForExternalRead(const Vector<uint64_t>& alreadyMappedBuffers);

    struct ExternalReadSendRight {
        std::optional<MachSendRight> sendRight;
        uint64_t bufferIdentifier { 0 };
        bool isBusy { false };
    };
#if ENABLE(MODEL_PROCESS) && ENABLE(SPATIAL_PORTAL)
    ExternalReadSendRight frontBufferSendRightForExternalRead(WTF::UUID externalReadToken, std::optional<uint64_t> alreadyMappedBuffer);
#endif
#endif

private:
    RemoteImageBufferSet(ImageBufferSetIdentifier, RemoteGraphicsContextIdentifier, RemoteRenderingBackend&);

    void startListeningForIPC();
    NODELETE IPC::StreamConnectionWorkQueue& workQueue() const;

#if HAVE(IOSURFACE)
    ExternalReadSendRight frontBufferSendRightForExternalRead(std::span<const uint64_t> alreadyMappedBuffers);
#endif

    // Tries to swap one of the existing back buffers to the new front buffer, if any are
    // not currently in-use.
    SwapBuffersDisplayRequirement swapBuffersForDisplay(bool hasEmptyDirtyRegion, bool supportsPartialRepaint);

    // IPC::StreamMessageReceiver
    void didReceiveStreamMessage(IPC::StreamServerConnection&, IPC::Decoder&) final;

    // Messages
    void updateConfiguration(const RemoteImageBufferSetConfiguration&);
    void endPrepareForDisplay(RenderingUpdateID, CompletionHandler<void(ImageBufferSetPrepareBufferForDisplayOutputData, RenderingUpdateID)>&&);
    void submitDrawingCommands();

#if ENABLE(RE_DYNAMIC_CONTENT_SCALING)
    void dynamicContentScalingDisplayList(CompletionHandler<void(std::optional<WebCore::DynamicContentScalingDisplayList>&&)>&&);
    WebCore::DynamicContentScalingResourceCache ensureDynamicContentScalingResourceCache();
#endif

#if ENABLE(MODEL_PROCESS) && ENABLE(SPATIAL_PORTAL)
    void setExternalReadToken(std::optional<WTF::UUID>);
#endif

    bool isOpaque() const
    {
        return pixelFormatIsOpaque(m_configuration.bufferFormat.pixelFormat);
    }

    const ImageBufferSetIdentifier m_identifier;
    const RemoteGraphicsContextIdentifier m_contextIdentifier;
    const Ref<RemoteRenderingBackend> m_renderingBackend;
    RefPtr<WebCore::ImageBuffer> m_frontBuffer;
    RefPtr<WebCore::ImageBuffer> m_backBuffer;
    RefPtr<WebCore::ImageBuffer> m_secondaryBackBuffer;
    std::optional<WebCore::IntRect> m_previouslyPaintedRect;
    bool m_frontBufferIsCleared { false };
    RemoteImageBufferSetConfiguration m_configuration;
    IPC::ScopedActiveMessageReceiveQueue<RemoteImageBufferGraphicsContext> m_context;

#if ENABLE(RE_DYNAMIC_CONTENT_SCALING)
    WebCore::DynamicContentScalingResourceCache m_dynamicContentScalingResourceCache;
#endif
#if ENABLE(MODEL_PROCESS) && ENABLE(SPATIAL_PORTAL) && HAVE(IOSURFACE)
    Markable<WTF::UUID> m_externalReadToken;
#endif
};


} // namespace WebKit

#endif
