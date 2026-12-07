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

#if HAVE(WINDOW_CAPTURE)

#include "DrawingAreaInfo.h"
#include "TabCaptureWindowConsumerIdentifier.h"
#include "TabCaptureWindowIdentifier.h"
#include <WebCore/FloatRect.h>
#include <wtf/HashSet.h>
#include <wtf/Markable.h>
#include <wtf/NativePromise.h>
#include <wtf/RefCountedAndCanMakeWeakPtr.h>
#include <wtf/RefCounter.h>
#include <wtf/RetainPtr.h>
#include <wtf/TZoneMalloc.h>
#include <wtf/WeakPtr.h>

OBJC_CLASS NSCursor;
OBJC_CLASS NSWindow;

namespace WebKit {

class DrawingAreaProxy;
class WebPageProxy;

class TabCaptureWindow : public RefCountedAndCanMakeWeakPtr<TabCaptureWindow> {
    WTF_MAKE_TZONE_ALLOCATED(TabCaptureWindow);
public:
    static RefPtr<TabCaptureWindow> create(WebPageProxy&);
    static TabCaptureWindow* fromIdentifier(TabCaptureWindowIdentifier);
    ~TabCaptureWindow();

    TabCaptureWindowIdentifier identifier() const { return m_identifier; }
    uint32_t windowID() const;
    Ref<GenericNonExclusivePromise> readyPromise() const { return m_readyPromiseProducer.promise(); }

    void invalidate();
    bool isInvalidated() const { return m_isInvalidated; }
    bool shouldKeepPageVisible() const { return !m_isInvalidated && !m_isMuted; }

    enum PendingCaptureCounterType { };
    using PendingCaptureToken = RefCounter<PendingCaptureCounterType>::Token;
    PendingCaptureToken pendingCaptureToken() { return m_pendingCaptureCounter.count(); }

    bool hasConsumers() const { return !m_consumers.isEmpty(); }
    void addConsumer(TabCaptureWindowConsumerIdentifier);
    void setConsumerMuted(TabCaptureWindowConsumerIdentifier, bool isMuted);
    void removeConsumer(TabCaptureWindowConsumerIdentifier);

    void updateSize();
    void updateCursor();
    std::optional<WebCore::FloatPoint> cursorLocationForTesting() const;

private:
    TabCaptureWindow(WebPageProxy&, RetainPtr<NSWindow>&&);

    void attachLayer(WebPageProxy&);
    void updateMuted();
    bool isCurrentlyMirrored(const DrawingAreaProxy&) const;
    void updateCursorLayer(const WebCore::FloatPoint&);

    const TabCaptureWindowIdentifier m_identifier { TabCaptureWindowIdentifier::generate() };
    WeakPtr<WebPageProxy> m_page;
    RetainPtr<NSWindow> m_window;
    RetainPtr<CALayer> m_layer;
    Markable<DrawingAreaIdentifier> m_mirroredDrawingAreaIdentifier;
    RetainPtr<CALayer> m_cursorLayer;
    RetainPtr<NSCursor> m_cursor;
    const Ref<NativePromiseRequest> m_mirrorRequest;
    GenericNonExclusivePromise::AutoRejectProducer m_readyPromiseProducer;
    RefCounter<PendingCaptureCounterType> m_pendingCaptureCounter;
    HashSet<TabCaptureWindowConsumerIdentifier> m_consumers;
    HashSet<TabCaptureWindowConsumerIdentifier> m_mutedConsumers;
    bool m_isInvalidated { false };
    bool m_isMuted { false };
};

} // namespace WebKit

#endif // HAVE(WINDOW_CAPTURE)
