/*
 * Copyright (C) 2011 Apple Inc. All rights reserved.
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

#include "WebKitSharedExportMacros.h"
#include "WebMouseEvent.h"
#include <WebCore/PointerID.h>

#if USE(APPKIT)
#include <wtf/RetainPtr.h>
OBJC_CLASS NSView;
OBJC_CLASS NSEvent;
#endif

#if PLATFORM(GTK)
#include "GRefPtrGtk.h"
#include "GUniquePtrGtk.h"
#if USE(GTK4)
typedef struct _GdkEvent GdkEvent;
#else
typedef union _GdkEvent GdkEvent;
#endif
#endif

#if PLATFORM(WPE) && ENABLE(WPE_PLATFORM)
typedef struct _WPEEvent WPEEvent;
#endif

#if PLATFORM(IOS_FAMILY)
#include <wtf/RetainPtr.h>
OBJC_CLASS WebEvent;
#endif

#if USE(LIBWPE)
struct wpe_input_pointer_event;
#endif

#if PLATFORM(WIN)
#include <windows.h>
#endif


namespace WebKit {

class NativeWebMouseEvent : public WebMouseEvent {
    WTF_MAKE_TZONE_ALLOCATED(NativeWebMouseEvent);
public:
#if USE(APPKIT)
    WEBKIT_SHARED_EXPORT static Ref<NativeWebMouseEvent> create(NSEvent *, NSEvent *lastPressureEvent, NSView *, WebEventInputSource, WebCore::PlatformMouseEvent::CanInitiateDrag = WebCore::PlatformMouseEvent::CanInitiateDrag::Yes);
#elif PLATFORM(GTK)
    static Ref<NativeWebMouseEvent> create(const NativeWebMouseEvent&);
    static Ref<NativeWebMouseEvent> create(GdkEvent*, int, std::optional<WebCore::FloatSize>);
    static Ref<NativeWebMouseEvent> create(GdkEvent*, const WebCore::DoublePoint&, int, std::optional<WebCore::FloatSize>);
    static Ref<NativeWebMouseEvent> create(WebEventType, WebMouseEventButton, unsigned short buttons, const WebCore::DoublePoint& position, const WebCore::DoublePoint& globalPosition, int clickCount, OptionSet<WebEventModifier> modifiers, std::optional<WebCore::FloatSize>, WebCore::PointerID, const String& pointerType, WebCore::PlatformMouseEvent::IsTouch isTouchEvent, WebMouseEventSyntheticClickType = WebMouseEventSyntheticClickType::NoTap);
    static Ref<NativeWebMouseEvent> create(const WebCore::DoublePoint&);
#elif PLATFORM(IOS_FAMILY)
    static Ref<NativeWebMouseEvent> create(::WebEvent *);
    WEBKIT_SHARED_EXPORT static Ref<NativeWebMouseEvent> create(WebEventType, WebMouseEventButton, unsigned short buttons, const WebCore::DoublePoint& position, const WebCore::DoublePoint& globalPosition, float deltaX, float deltaY, float deltaZ, int clickCount, OptionSet<WebEventModifier>, MonotonicTime timestamp, double force, GestureWasCancelled, const String& pointerType);
    static Ref<NativeWebMouseEvent> create(const NativeWebMouseEvent&, const WebCore::DoublePoint& position, const WebCore::DoublePoint& globalPosition, float deltaX, float deltaY, float deltaZ);
#elif PLATFORM(WPE)
#if USE(LIBWPE)
    static Ref<NativeWebMouseEvent> create(struct wpe_input_pointer_event*, float deviceScaleFactor, WebMouseEventSyntheticClickType = WebMouseEventSyntheticClickType::NoTap);
#endif
#if ENABLE(WPE_PLATFORM)
    static Ref<NativeWebMouseEvent> create(WPEEvent*);
#endif
#elif PLATFORM(PLAYSTATION)
    static Ref<NativeWebMouseEvent> create(struct wpe_input_pointer_event*, float deviceScaleFactor, WebMouseEventSyntheticClickType = WebMouseEventSyntheticClickType::NoTap);
#elif PLATFORM(WIN)
    static Ref<NativeWebMouseEvent> create(HWND, UINT message, WPARAM, LPARAM, bool, float deviceScaleFactor);
#endif

#if USE(APPKIT)
    NSEvent* nativeEvent() const LIFETIME_BOUND { return m_nativeEvent.get(); }
#elif PLATFORM(GTK)
    const GdkEvent* nativeEvent() const { return m_nativeEvent.get(); }
#elif PLATFORM(IOS_FAMILY)
    ::WebEvent* nativeEvent() const LIFETIME_BOUND { return m_nativeEvent.get(); }
#elif PLATFORM(WIN)
    const MSG* nativeEvent() const LIFETIME_BOUND { return &m_nativeEvent; }
#else
    const void* nativeEvent() const { return nullptr; }
#endif

private:
#if USE(APPKIT)
    NativeWebMouseEvent(WebMouseEventInit&&, NSEvent *);

    const RetainPtr<NSEvent> m_nativeEvent;
#elif PLATFORM(GTK) && USE(GTK4)
    NativeWebMouseEvent(WebMouseEventInit&&, GdkEvent*);

    GRefPtr<GdkEvent> m_nativeEvent;
#elif PLATFORM(GTK)
    NativeWebMouseEvent(WebMouseEventInit&&, GdkEvent*);

    GUniquePtr<GdkEvent> m_nativeEvent;
#elif PLATFORM(IOS_FAMILY)
    NativeWebMouseEvent(WebMouseEventInit&&, ::WebEvent *);

    const RetainPtr<::WebEvent> m_nativeEvent;
#elif PLATFORM(WIN)
    NativeWebMouseEvent(WebMouseEventInit&&, const MSG&);

    MSG m_nativeEvent;
#else
    explicit NativeWebMouseEvent(WebMouseEventInit&& init)
        : WebMouseEvent(WTF::move(init.event), WTF::move(init.mouse))
    {
    }
#endif
};

} // namespace WebKit
