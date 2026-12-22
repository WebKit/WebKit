/*
 * Copyright (C) 2015 Apple Inc. All rights reserved.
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

#if ENABLE(MAC_GESTURE_EVENTS)

#include "WebGestureEvent.h"
#include "WebKitSharedExportMacros.h"

OBJC_CLASS NSEvent;
OBJC_CLASS NSView;

namespace WebKit {

class NativeWebGestureEvent final : public WebGestureEvent {
    WTF_MAKE_TZONE_ALLOCATED(NativeWebGestureEvent);
public:
    // Distinguishes magnify from rotate without needing a backing NSEvent.
    enum class Kind : uint8_t { Magnification, Rotation };

    struct Init {
        Kind kind;
        Phase phase;
        WebCore::FloatPoint locationInWindow;
        float gestureScale { 0 };
        float gestureRotation { 0 };
        MonotonicTime timestamp;
        bool allowsNativeZoom { true };
        WebEventInputSource inputSource { WebEventInputSource::Default };
    };

    // Null when the gesture phase does not map to a WebEventType.
    WEBKIT_SHARED_EXPORT static RefPtr<NativeWebGestureEvent> create(NSEvent *, NSView *);
    WEBKIT_SHARED_EXPORT static RefPtr<NativeWebGestureEvent> create(const Init&, NSView *);

    bool allowsNativeZoom() const { return m_allowsNativeZoom; }
    Kind kind() const { return m_kind; }
    NSEvent *nativeEvent() const { return m_nativeEvent.get(); }

    // position() is rewritten into the target frame's coordinate space when the event is
    // re-sent to a remote frame's process, so keep the original for the native zoom fallback.
    WebCore::IntPoint positionInRootView() const { return m_positionInRootView; }

private:
    static RefPtr<NativeWebGestureEvent> create(const Init&, NSView *, NSEvent *);
    NativeWebGestureEvent(WebEventType, const Init&, NSView *, NSEvent *);

    bool m_allowsNativeZoom { true };
    Kind m_kind;
    const RetainPtr<NSEvent> m_nativeEvent;
    WebCore::IntPoint m_positionInRootView;
};

} // namespace WebKit

#endif // ENABLE(MAC_GESTURE_EVENTS)
