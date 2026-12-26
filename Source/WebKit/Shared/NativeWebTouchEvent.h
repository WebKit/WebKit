/*
 * Copyright (C) 2011 Benjamin Poulain <benjamin@webkit.org>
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
#include "WebTouchEvent.h"

#if PLATFORM(IOS_FAMILY) && defined(__OBJC__)
#include <UIKit/UIKit.h>
#endif

#if ENABLE(TOUCH_EVENTS)

#if PLATFORM(IOS_FAMILY)
#include "WKTouchEventsGestureRecognizerTypes.h"
#elif PLATFORM(GTK)
#include "GRefPtrGtk.h"
#include "GUniquePtrGtk.h"
#elif USE(LIBWPE)
#include <wpe/wpe.h>
#endif

#if PLATFORM(WPE) && ENABLE(WPE_PLATFORM)
#include <wpe/GRefPtrWPE.h>
typedef struct _WPEEvent WPEEvent;
#endif

#endif // ENABLE(TOUCH_EVENTS)

namespace WebKit {

struct WKTouchEvent;

#if ENABLE(TOUCH_EVENTS)

class NativeWebTouchEvent : public WebTouchEvent {
    WTF_MAKE_TZONE_ALLOCATED(NativeWebTouchEvent);
public:
#if PLATFORM(IOS_FAMILY)
#if defined(__OBJC__)
    WEBKIT_SHARED_EXPORT static Ref<NativeWebTouchEvent> create(const WKTouchEvent&, UIKeyModifierFlags);
#endif
#elif PLATFORM(GTK)
    static Ref<NativeWebTouchEvent> create(GdkEvent*, Vector<WebPlatformTouchPoint>&&);
    static Ref<NativeWebTouchEvent> create(WebEventType, OptionSet<WebEventModifier>, Vector<WebPlatformTouchPoint>&&);
    static Ref<NativeWebTouchEvent> create(const NativeWebTouchEvent&);
    const GdkEvent* nativeEvent() const { return m_nativeEvent.get(); }
    bool isNativeWebTouchEvent() const final { return true; }
#elif PLATFORM(WPE)
    bool isNativeWebTouchEvent() const final { return true; }
#if USE(LIBWPE)
    static Ref<NativeWebTouchEvent> create(struct wpe_input_touch_event*, float deviceScaleFactor);
    const struct wpe_input_touch_event_raw* nativeFallbackTouchPoint() const { return &m_fallbackTouchPoint; }
#endif
#if ENABLE(WPE_PLATFORM)
    static Ref<NativeWebTouchEvent> create(WPEEvent*, Vector<WebPlatformTouchPoint>&&);
    WPEEvent* nativeEvent() const { return m_nativeEvent.get(); }
#endif
#elif PLATFORM(WIN)
    static Ref<NativeWebTouchEvent> create();
#endif

private:
#if PLATFORM(IOS_FAMILY) && defined(__OBJC__)
    explicit NativeWebTouchEvent(WebTouchEventInit&&);

    static Vector<WebPlatformTouchPoint> extractWebTouchPoints(const WKTouchEvent&);
    static Vector<Ref<WebTouchEvent>> extractCoalescedWebTouchEvents(const WKTouchEvent&, UIKeyModifierFlags);
    static Vector<Ref<WebTouchEvent>> extractPredictedWebTouchEvents(const WKTouchEvent&, UIKeyModifierFlags);
#endif

#if PLATFORM(GTK) && USE(GTK4)
    NativeWebTouchEvent(WebTouchEventInit&&, GdkEvent*);

    GRefPtr<GdkEvent> m_nativeEvent;
#elif PLATFORM(GTK)
    NativeWebTouchEvent(WebTouchEventInit&&, GdkEvent*);

    GUniquePtr<GdkEvent> m_nativeEvent;
#elif PLATFORM(WPE)
#if USE(LIBWPE)
    NativeWebTouchEvent(WebTouchEventInit&&, struct wpe_input_touch_event*);

    struct wpe_input_touch_event_raw m_fallbackTouchPoint;
#endif
#if ENABLE(WPE_PLATFORM)
    NativeWebTouchEvent(WebTouchEventInit&&, WPEEvent*);

    GRefPtr<WPEEvent> m_nativeEvent;
#endif
#elif PLATFORM(WIN)
    // IOS_FAMILY declares this above, alongside the WKTouchEvent helpers.
    explicit NativeWebTouchEvent(WebTouchEventInit&&);
#endif
};

#endif // ENABLE(TOUCH_EVENTS)

#if PLATFORM(IOS_FAMILY) && defined(__OBJC__)
WEBKIT_SHARED_EXPORT OptionSet<WebEventModifier> webEventModifierFlags(UIKeyModifierFlags);
#endif

} // namespace WebKit
