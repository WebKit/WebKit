/*
 * Copyright (C) 2024 Igalia S.L.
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

#if ENABLE(WPE_PLATFORM)

#include "RendererBufferDescription.h"
#include "TouchActionPanFilter.h"
#include "WPEWebView.h"
#include <wpe/GRefPtrWPE.h>
#include <wpe/wpe-platform.h>
#include <wtf/HashMap.h>
#include <wtf/Vector.h>
#include <wtf/glib/GRefPtr.h>
#if ENABLE(CONTEXT_MENUS)
#include <wtf/RunLoop.h>
#endif // ENABLE(CONTEXT_MENUS)

namespace WebKit {
class AcceleratedBackingStore;
class ViewGestureController;
class ViewSnapshot;
class WebPlatformTouchPoint;
}

namespace WKWPE {

class ViewPlatform final : public View {
public:
    static Ref<View> create(WPEDisplay* display, const API::PageConfiguration& configuration)
    {
        return adoptRef(*new ViewPlatform(display, configuration));
    }
    ~ViewPlatform();

#if ENABLE(FULLSCREEN_API)
    void enterFullScreen();
    void didEnterFullScreen();
    void exitFullScreen();
    void didExitFullScreen();
    void requestExitFullScreen();
    void closeFullScreen();
#endif

#if ENABLE(GAMEPAD)
    static WebKit::WebPageProxy* platformWebPageProxyForGamepadInput();
#endif

    std::expected<Ref<WebKit::ViewSnapshot>, String> takeViewSnapshot(std::optional<WebCore::IntRect>&&);

    void updateAcceleratedSurface(uint64_t);
    WebKit::RendererBufferDescription renderBufferDescription() const;

    void handleGesture(WPEEvent*);
    void cancelGesture();
    // Like a pan once its drag has begun, a zoom can't be cancelled by the page once it has changed the scale.
    bool isTouchPanInProgress() const { return m_touchPanInProgress || m_touchZoomInProgress; }
    void webProcessWillSwapOrDidExit();

#if ENABLE(CONTEXT_MENUS)
    void cancelLongPress();
#endif // ENABLE(CONTEXT_MENUS)

private:
    ViewPlatform(WPEDisplay*, const API::PageConfiguration&);

    WPEView* wpeView() const override { return m_wpeView.get(); }
    void synthesizeCompositionKeyPress(const String&, std::optional<Vector<WebCore::CompositionUnderline>>&&, std::optional<WebKit::EditingRange>&&) override;
    void callAfterNextPresentationUpdate(CompletionHandler<void()>&&) override;
    void setCursor(const WebCore::Cursor&) override;

    void updateDisplayID();
    bool activityStateChanged(WebCore::ActivityState, bool);
    void toplevelStateChanged(WPEToplevelState previousState, WPEToplevelState);

#if ENABLE(POINTER_LOCK)
    bool requestPointerLock() override;
    void didLosePointerLock() override;
#endif

#if ENABLE(TOUCH_EVENTS)
    Vector<WebKit::WebPlatformTouchPoint> touchPointsForEvent(WPEEvent*);
#endif

    void dispatchPendingNextPresentationUpdateCallbacks();

    gboolean handleEvent(WPEEvent*);
    unsigned computeTapCount(const WebCore::FloatPoint&, uint32_t time);
    void simulateClick(double x, double y, WPEModifiers, guint button, guint pressCount);
    void updateTouchZoom(double scale, const WebCore::FloatPoint& origin);
    void endTouchZoom();
#if ENABLE(CONTEXT_MENUS)
    void handleLongPress();
#endif // ENABLE(CONTEXT_MENUS)

    GRefPtr<WPEView> m_wpeView;
    RefPtr<WebKit::AcceleratedBackingStore> m_backingStore;
    uint32_t m_displayID { 0 };
    unsigned long m_bufferRenderedID { 0 };
    Vector<CompletionHandler<void()>> m_nextPresentationUpdateCallbacks;
#if ENABLE(TOUCH_EVENTS)
    HashMap<uint32_t, GRefPtr<WPEEvent>> m_touchEvents;
#endif
#if ENABLE(COORDINATED_TOUCH_EVENTS)
    WebKit::TouchActionPanFilter m_touchActionPanFilter;
#endif
#if ENABLE(FULLSCREEN_API)
    bool m_viewWasAlreadyInFullScreen { false };
#endif
#if ENABLE(CONTEXT_MENUS)
    RunLoop::Timer m_longPressTimeout;
    bool m_longPressFired { false };
    double m_longPressX { 0 };
    double m_longPressY { 0 };
#endif // ENABLE(CONTEXT_MENUS)
    uint32_t m_touchDownTime { 0 };
    struct {
        unsigned count { 0 };
        WebCore::FloatPoint position;
        uint32_t time { 0 };
    } m_lastTap;
    bool m_touchPanInProgress { false };
    bool m_touchZoomInProgress { false };
    RefPtr<WebKit::ViewGestureController> m_viewGestureController;
};

} // namespace WKWPE

#endif // ENABLE(WPE_PLATFORM)
