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

#include "config.h"
#include "WPEWebViewPlatform.h"

#if ENABLE(WPE_PLATFORM)
#include "APIPageConfiguration.h"
#include "APIViewClient.h"
#include "AcceleratedBackingStore.h"
#include "NativeWebKeyboardEvent.h"
#include "NativeWebMouseEvent.h"
#include "NativeWebTouchEvent.h"
#include "NativeWebWheelEvent.h"
#include "ScreenManager.h"
#include "UIGamepadProvider.h"
#include "ViewGestureController.h"
#include "ViewSnapshotStore.h"
#include "WebPreferences.h"
#include <WebCore/Cursor.h>
#include <WebCore/NativeImage.h>
#include <WebCore/SkiaUtilities.h>
#include <WebCore/SystemSettings.h>
#include <wtf/glib/GUniquePtr.h>

#if ENABLE(DEVELOPER_MODE)
#include "WPEEventInternal.h"
#endif

WTF_IGNORE_WARNINGS_IN_THIRD_PARTY_CODE_BEGIN
#include <skia/core/SkPixmap.h>
WTF_IGNORE_WARNINGS_IN_THIRD_PARTY_CODE_END

namespace WKWPE {
using namespace WebKit;

static constexpr Seconds longPressTimeoutDelay = 500_ms;

ViewPlatform::ViewPlatform(WPEDisplay* display, const API::PageConfiguration& configuration)
    : m_wpeView(adoptGRef(wpe_view_new(display)))
#if ENABLE(CONTEXT_MENUS)
    , m_longPressTimeout(RunLoop::mainSingleton(), "WPEWebViewPlatform::LongPressTimeout"_s, [this] { handleLongPress(); })
#endif // ENABLE(CONTEXT_MENUS)
{
    ASSERT(m_wpeView);
    g_object_set_data(G_OBJECT(m_wpeView.get()), "wk-view", this);

    m_inputMethodFilter.setUseWPEPlatformEvents(true);
    m_size.setWidth(wpe_view_get_width(m_wpeView.get()));
    m_size.setHeight(wpe_view_get_height(m_wpeView.get()));

    if (wpe_view_get_mapped(m_wpeView.get()))
        m_viewStateFlags.add(WebCore::ActivityState::IsVisible);
    if (wpe_view_get_has_focus(m_wpeView.get())) {
        m_viewStateFlags.add(WebCore::ActivityState::IsFocused);
        m_inputMethodFilter.notifyFocusedIn();
    }
    if (auto* toplevel = wpe_view_get_toplevel(m_wpeView.get())) {
        m_viewStateFlags.add(WebCore::ActivityState::IsInWindow);
        if (wpe_toplevel_get_state(toplevel) & WPE_TOPLEVEL_STATE_ACTIVE)
            m_viewStateFlags.add(WebCore::ActivityState::WindowIsActive);
    }

    if (auto* screen = wpe_view_get_screen(m_wpeView.get()))
        m_displayID = wpe_screen_get_id(screen);
    else
        m_displayID = ScreenManager::singleton().primaryDisplayID();

    g_signal_connect(m_wpeView.get(), "notify::mapped", G_CALLBACK(+[](WPEView* view, GParamSpec*, gpointer userData) {
        auto& webView = *reinterpret_cast<ViewPlatform*>(userData);
        webView.activityStateChanged(WebCore::ActivityState::IsVisible, wpe_view_get_mapped(view));
    }), this);
    g_signal_connect(m_wpeView.get(), "resized", G_CALLBACK(+[](WPEView* view, gpointer userData) {
        auto& webView = *reinterpret_cast<ViewPlatform*>(userData);
        webView.setSize(WebCore::IntSize(wpe_view_get_width(view), wpe_view_get_height(view)));
    }), this);
    g_signal_connect(m_wpeView.get(), "notify::scale", G_CALLBACK(+[](WPEView* view, GParamSpec*, gpointer userData) {
        auto& webView = *reinterpret_cast<ViewPlatform*>(userData);
        webView.page().setIntrinsicDeviceScaleFactor(wpe_view_get_scale(view));
    }), this);
    g_signal_connect(m_wpeView.get(), "notify::screen", G_CALLBACK(+[](WPEView*, GParamSpec*, gpointer userData) {
        auto& webView = *reinterpret_cast<ViewPlatform*>(userData);
        webView.updateDisplayID();
    }), this);
    g_signal_connect(m_wpeView.get(), "notify::toplevel", G_CALLBACK(+[](WPEView* view, GParamSpec*, gpointer userData) {
        auto& webView = *reinterpret_cast<ViewPlatform*>(userData);
        webView.activityStateChanged(WebCore::ActivityState::IsInWindow, !!wpe_view_get_toplevel(view));
    }), this);
    g_signal_connect(m_wpeView.get(), "notify::has-focus", G_CALLBACK(+[](WPEView* view, GParamSpec*, gpointer userData) {
        auto& webView = *reinterpret_cast<ViewPlatform*>(userData);
        auto focused = wpe_view_get_has_focus(view);
        if (!webView.activityStateChanged(WebCore::ActivityState::IsFocused, focused))
            return;

        if (focused)
            webView.m_inputMethodFilter.notifyFocusedIn();
        else
            webView.m_inputMethodFilter.notifyFocusedOut();
    }), this);
    g_signal_connect_after(m_wpeView.get(), "event", G_CALLBACK(+[](WPEView* view, WPEEvent* event, gpointer userData) -> gboolean {
        auto& webView = *reinterpret_cast<ViewPlatform*>(userData);
        return webView.handleEvent(event);
    }), this);
    g_signal_connect(m_wpeView.get(), "toplevel-state-changed", G_CALLBACK(+[](WPEView* view, WPEToplevelState previousState, gpointer userData) {
        auto& webView = *reinterpret_cast<ViewPlatform*>(userData);
        webView.toplevelStateChanged(previousState, wpe_view_get_toplevel_state(view));
    }), this);
#if USE(GBM) || OS(ANDROID)
    g_signal_connect(m_wpeView.get(), "preferred-buffer-formats-changed", G_CALLBACK(+[](WPEView*, gpointer userData) {
        auto& webView = *reinterpret_cast<ViewPlatform*>(userData);
        webView.page().preferredBufferFormatsDidChange();
    }), this);
#endif
    g_signal_connect_after(m_wpeView.get(), "buffer-rendered", G_CALLBACK(+[](WPEView*, WPEBuffer*, gpointer userData) {
        auto& webView = *reinterpret_cast<ViewPlatform*>(userData);
        webView.frameDisplayed();
    }), this);

    createWebPage(configuration);
    m_pageProxy->setIntrinsicDeviceScaleFactor(wpe_view_get_scale(m_wpeView.get()));
    m_pageProxy->windowScreenDidChange(m_displayID);
    m_backingStore = AcceleratedBackingStore::create(*m_pageProxy, m_wpeView.get());

    auto& pageConfiguration = m_pageProxy->configuration();
    m_pageProxy->initializeWebPage(pageConfiguration.openedSite(), pageConfiguration.initialSandboxFlags(), pageConfiguration.initialReferrerPolicy());

    WebCore::SystemSettings::singleton().addObserver([this](const auto& state) {
        if (state.darkMode)
            page().effectiveAppearanceDidChange();
    }, this);
}

ViewPlatform::~ViewPlatform()
{
    WebCore::SystemSettings::singleton().removeObserver(this);
    g_signal_handlers_disconnect_by_data(m_wpeView.get(), this);
    dispatchPendingNextPresentationUpdateCallbacks();
    m_inputMethodFilter.setContext(nullptr);
    m_viewGestureController = nullptr;
    m_backingStore = nullptr;
    g_object_set_data(G_OBJECT(m_wpeView.get()), "wk-view", nullptr);
}

#if ENABLE(FULLSCREEN_API)
static bool viewToplevelIsFullScreen(WPEToplevel* toplevel)
{
    return toplevel && (wpe_toplevel_get_state(toplevel) & WPE_TOPLEVEL_STATE_FULLSCREEN);
}

void ViewPlatform::enterFullScreen()
{
    ASSERT(m_fullscreenState == WebFullScreenManagerProxy::FullscreenState::EnteringFullscreen);

    if (m_client->enterFullScreen(*this))
        return;

    auto* toplevel = wpe_view_get_toplevel(m_wpeView.get());
    if (viewToplevelIsFullScreen(toplevel)) {
        m_viewWasAlreadyInFullScreen = true;
        didEnterFullScreen();
        return;
    }

    m_viewWasAlreadyInFullScreen = false;
    if (toplevel)
        wpe_toplevel_fullscreen(toplevel);
}

void ViewPlatform::didEnterFullScreen()
{
    ASSERT(m_fullscreenState == WebFullScreenManagerProxy::FullscreenState::EnteringFullscreen);
    // FIXME: Call CompletionHandler from PageClientImpl::beganEnterFullScreen here.
    m_fullscreenState = WebFullScreenManagerProxy::FullscreenState::InFullscreen;
}

void ViewPlatform::exitFullScreen()
{
    ASSERT(m_fullscreenState == WebFullScreenManagerProxy::FullscreenState::ExitingFullscreen);

    if (m_client->exitFullScreen(*this))
        return;

    auto* toplevel = wpe_view_get_toplevel(m_wpeView.get());
    if (!viewToplevelIsFullScreen(toplevel) || m_viewWasAlreadyInFullScreen) {
        didExitFullScreen();
        return;
    }

    if (toplevel)
        wpe_toplevel_unfullscreen(toplevel);
}

void ViewPlatform::didExitFullScreen()
{
    ASSERT(m_fullscreenState == WebFullScreenManagerProxy::FullscreenState::ExitingFullscreen);
    m_fullscreenState = WebFullScreenManagerProxy::FullscreenState::NotInFullscreen;
}

void ViewPlatform::requestExitFullScreen()
{
    ASSERT(m_fullscreenState == WebFullScreenManagerProxy::FullscreenState::EnteringFullscreen || m_fullscreenState == WebFullScreenManagerProxy::FullscreenState::InFullscreen);

    if (auto* fullScreenManagerProxy = page().fullScreenManager())
        fullScreenManagerProxy->requestExitFullScreen();
}

void ViewPlatform::closeFullScreen()
{
    auto previousState = std::exchange(m_fullscreenState, WebFullScreenManagerProxy::FullscreenState::NotInFullscreen);
    if (previousState != WebFullScreenManagerProxy::FullscreenState::EnteringFullscreen && previousState != WebFullScreenManagerProxy::FullscreenState::InFullscreen)
        return;

    if (m_client->exitFullScreen(*this))
        return;

    auto* toplevel = wpe_view_get_toplevel(m_wpeView.get());
    if (viewToplevelIsFullScreen(toplevel) && !m_viewWasAlreadyInFullScreen)
        wpe_toplevel_unfullscreen(toplevel);
}
#endif // ENABLE(FULLSCREEN_API)

#if ENABLE(GAMEPAD)
WebPageProxy* ViewPlatform::platformWebPageProxyForGamepadInput()
{
    // Find a mapped view in the active toplevel, preferring the one with the keyboard focus.
    GUniquePtr<GList> toplevels(wpe_toplevel_list());
    for (GList* iter = toplevels.get(); iter; iter = g_list_next(iter)) {
        auto* toplevel = WPE_TOPLEVEL(iter->data);
        if (!(wpe_toplevel_get_state(toplevel) & WPE_TOPLEVEL_STATE_ACTIVE))
            continue;

        WPEView* view = nullptr;
        wpe_toplevel_foreach_view(toplevel, +[](WPEToplevel* toplevel, WPEView* view, gpointer userData) -> gboolean {
            if (!wpe_view_get_mapped(view))
                return FALSE;

            auto** candidate = static_cast<WPEView**>(userData);
            auto hasFocus = wpe_view_get_has_focus(view);
            if (!*candidate || hasFocus)
                *candidate = view;

            return hasFocus;
        }, &view);

        if (view) {
            if (auto* wkView = g_object_get_data(G_OBJECT(view), "wk-view"))
                return &static_cast<View*>(wkView)->page();
        }
    }
    return nullptr;
}
#endif

void ViewPlatform::updateAcceleratedSurface(uint64_t surfaceID)
{
    m_backingStore->updateSurfaceID(surfaceID);
}

RendererBufferDescription ViewPlatform::renderBufferDescription() const
{
    return m_backingStore->bufferDescription();
}

void ViewPlatform::updateDisplayID()
{
    auto* screen = wpe_view_get_screen(m_wpeView.get());
    if (!screen)
        return;

    auto displayID = wpe_screen_get_id(screen);
    if (displayID == m_displayID)
        return;

    m_displayID = displayID;
    m_pageProxy->windowScreenDidChange(m_displayID);
}

bool ViewPlatform::activityStateChanged(WebCore::ActivityState state, bool value)
{
    if (value) {
        if (m_viewStateFlags.contains(state))
            return false;

#if ENABLE(GAMEPAD)
        if (state == WebCore::ActivityState::WindowIsActive)
            UIGamepadProvider::singleton().viewBecameActive(page());
#endif

        m_viewStateFlags.add(state);
    } else {
        if (!m_viewStateFlags.contains(state))
            return false;

#if ENABLE(GAMEPAD)
        if (state == WebCore::ActivityState::WindowIsActive)
            UIGamepadProvider::singleton().viewBecameInactive(page());
#endif

        m_viewStateFlags.remove(state);
    }
    page().activityStateDidChange({ state });
    return true;
}

void ViewPlatform::toplevelStateChanged(WPEToplevelState previousState, WPEToplevelState state)
{
    uint32_t changedMask = state ^ previousState;

#if ENABLE(FULLSCREEN_API)
    if (changedMask & WPE_TOPLEVEL_STATE_FULLSCREEN) {
        switch (m_fullscreenState) {
        case WebFullScreenManagerProxy::FullscreenState::EnteringFullscreen:
            if (state & WPE_TOPLEVEL_STATE_FULLSCREEN)
                didEnterFullScreen();
            break;
        case WebFullScreenManagerProxy::FullscreenState::ExitingFullscreen:
            if (!(state & WPE_TOPLEVEL_STATE_FULLSCREEN))
                didExitFullScreen();
            break;
        case WebFullScreenManagerProxy::FullscreenState::InFullscreen:
            if (!(state & WPE_TOPLEVEL_STATE_FULLSCREEN) && isFullScreen())
                requestExitFullScreen();
            break;
        case WebFullScreenManagerProxy::FullscreenState::NotInFullscreen:
            break;
        }
    }
#endif

    if (changedMask & WPE_TOPLEVEL_STATE_ACTIVE)
        activityStateChanged(WebCore::ActivityState::WindowIsActive, state & WPE_TOPLEVEL_STATE_ACTIVE);
}

#if ENABLE(TOUCH_EVENTS)
#if ENABLE(DEVELOPER_MODE)
static Vector<WebKit::WebPlatformTouchPoint> platformTouchPoints(const Vector<WPETouchPoint>& touchPoints)
{
    Vector<WebPlatformTouchPoint> points(ReserveCapacityTag { }, touchPoints.size());
    for (const auto& touchPoint : touchPoints) {
        WebCore::IntPoint position(touchPoint.x, touchPoint.y);
        WebPlatformTouchPoint::State state = WebPlatformTouchPoint::State::Stationary;
        switch (touchPoint.state) {
        case WPETouchPointState::Stationary:
            state = WebPlatformTouchPoint::State::Stationary;
            break;
        case WPETouchPointState::Pressed:
            state = WebPlatformTouchPoint::State::Pressed;
            break;
        case WPETouchPointState::Moved:
            state = WebPlatformTouchPoint::State::Moved;
            break;
        case WPETouchPointState::Released:
            state = WebPlatformTouchPoint::State::Released;
            break;
        case WPETouchPointState::Cancelled:
            state = WebPlatformTouchPoint::State::Cancelled;
            break;
        }
        points.append(WebPlatformTouchPoint(touchPoint.sequenceID, state, position, position));
    }
    return points;
}
#endif // ENABLE(DEVELOPER_MODE)

Vector<WebKit::WebPlatformTouchPoint> ViewPlatform::touchPointsForEvent(WPEEvent* event)
{
    auto stateForEvent = [](uint32_t id, WPEEvent* event) -> WebPlatformTouchPoint::State {
        if (wpe_event_touch_get_sequence_id(event) != id)
            return WebPlatformTouchPoint::State::Stationary;

        switch (wpe_event_get_event_type(event)) {
        case WPE_EVENT_TOUCH_DOWN:
            return WebPlatformTouchPoint::State::Pressed;
        case WPE_EVENT_TOUCH_UP:
            return WebPlatformTouchPoint::State::Released;
        case WPE_EVENT_TOUCH_MOVE:
            return WebPlatformTouchPoint::State::Moved;
        case WPE_EVENT_TOUCH_CANCEL:
            return WebPlatformTouchPoint::State::Cancelled;
        default:
            break;
        }

        RELEASE_ASSERT_NOT_REACHED();
    };

    Vector<WebPlatformTouchPoint> points(ReserveCapacityTag { }, m_touchEvents.size());
    for (const auto& it : m_touchEvents) {
        auto* currentEvent = it.value.get();
        double x, y;
        wpe_event_get_position(currentEvent, &x, &y);
        WebCore::IntPoint position(x, y);
        points.append(WebPlatformTouchPoint(it.key, stateForEvent(it.key, event), position, position));
    }
    return points;
}
#endif // ENABLE(TOUCH_EVENTS)

gboolean ViewPlatform::handleEvent(WPEEvent* event)
{
#if ENABLE(TOUCH_EVENTS)
    // A touch stops kinetic scrolling, as fingers touching a trackpad do. Only the first finger, so that another one doesn't interrupt a drag.
    if (double x, y; wpe_event_get_event_type(event) == WPE_EVENT_TOUCH_DOWN && m_touchEvents.isEmpty() && wpe_event_get_position(event, &x, &y)) {
        GRefPtr<WPEEvent> simulatedScrollEvent = adoptGRef(wpe_event_scroll_new(
            m_wpeView.get(), WPE_INPUT_SOURCE_TOUCHSCREEN, wpe_event_get_time(event), static_cast<WPEModifiers>(0), 0, 0, TRUE, FALSE, x, y
        ));
        page().handleNativeWheelEvent(WebKit::NativeWebWheelEvent::create(simulatedScrollEvent.get(), WebWheelEvent::Phase::MayBegin));
    }
#endif

#if ENABLE(TOUCH_EVENTS) && ENABLE(DEVELOPER_MODE)
    if (wpeEventIsTouchForTesting(event)) {
        page().handleTouchEvent(nullptr, NativeWebTouchEvent::create(event, platformTouchPoints(wpeEventTouchPointsForTesting(event))));
        return TRUE;
    }
#endif
    switch (wpe_event_get_event_type(event)) {
    case WPE_EVENT_NONE:
        RELEASE_ASSERT_NOT_REACHED();
        break;
    case WPE_EVENT_POINTER_DOWN:
        m_inputMethodFilter.cancelComposition();
        wpe_view_focus_in(m_wpeView.get());
        [[fallthrough]];
    case WPE_EVENT_POINTER_UP:
    case WPE_EVENT_POINTER_MOVE:
    case WPE_EVENT_POINTER_ENTER:
    case WPE_EVENT_POINTER_LEAVE: {
        Ref mouseEvent = WebKit::NativeWebMouseEvent::create(event);
#if ENABLE(DRAG_SUPPORT)
        if (updateDrag(mouseEvent))
            return TRUE;
#endif
        page().handleMouseEvent(WTF::move(mouseEvent));
        return TRUE;
    }
    case WPE_EVENT_SCROLL:
        page().handleNativeWheelEvent(WebKit::NativeWebWheelEvent::create(event));
        return TRUE;
    case WPE_EVENT_KEYBOARD_KEY_DOWN: {
        auto modifiers = wpe_event_get_modifiers(event);
        auto keyval = wpe_event_keyboard_get_keyval(event);
        if (modifiers & WPE_MODIFIER_KEYBOARD_CONTROL && modifiers & WPE_MODIFIER_KEYBOARD_SHIFT && keyval == WPE_KEY_G) {
            auto& preferences = page().preferences();
            preferences.setResourceUsageOverlayVisible(!preferences.resourceUsageOverlayVisible());
            return TRUE;
        }
        auto filterResult = m_inputMethodFilter.filterKeyEvent(event);
        if (!filterResult.handled)
            page().handleKeyboardEvent(WebKit::NativeWebKeyboardEvent::create(event, filterResult.keyText, m_keyAutoRepeatHandler.keyPress(wpe_event_keyboard_get_keycode(event))));
        return TRUE;
    }
    case WPE_EVENT_KEYBOARD_KEY_UP: {
        m_keyAutoRepeatHandler.keyRelease();
        auto filterResult = m_inputMethodFilter.filterKeyEvent(event);
        if (!filterResult.handled)
            page().handleKeyboardEvent(WebKit::NativeWebKeyboardEvent::create(event, String(), false));
        return TRUE;
    }
    case WPE_EVENT_TOUCH_DOWN:
#if ENABLE(TOUCH_EVENTS)
        m_touchEvents.set(wpe_event_touch_get_sequence_id(event), event);
        page().handleTouchEvent(nullptr, NativeWebTouchEvent::create(event, touchPointsForEvent(event)));
#endif
        return TRUE;
    case WPE_EVENT_TOUCH_UP:
    case WPE_EVENT_TOUCH_CANCEL: {
#if ENABLE(TOUCH_EVENTS)
        m_touchEvents.set(wpe_event_touch_get_sequence_id(event), event);
        auto points = touchPointsForEvent(event);
        m_touchEvents.remove(wpe_event_touch_get_sequence_id(event));
        page().handleTouchEvent(nullptr, NativeWebTouchEvent::create(event, WTF::move(points)));
#endif
        return TRUE;
    }
    case WPE_EVENT_TOUCH_MOVE:
#if ENABLE(TOUCH_EVENTS)
        m_touchEvents.set(wpe_event_touch_get_sequence_id(event), event);
        page().handleTouchEvent(nullptr, NativeWebTouchEvent::create(event, touchPointsForEvent(event)));
#endif
        return TRUE;
    };
    return FALSE;
}

void ViewPlatform::webProcessWillSwapOrDidExit()
{
    // It's bound to the web process, and created again for the next zoom.
    m_touchZoomInProgress = false;
    m_viewGestureController = nullptr;

    // The view may not get the rest of the touch sequence.
    cancelGesture();
#if ENABLE(CONTEXT_MENUS)
    cancelLongPress();
#endif // ENABLE(CONTEXT_MENUS)
}

void ViewPlatform::updateTouchZoom(double scale, const WebCore::FloatPoint& origin)
{
    // The scale is 1 until the fingers move enough to zoom.
    if (!m_touchZoomInProgress && scale == 1)
        return;

#if ENABLE(COORDINATED_TOUCH_EVENTS)
    if (!m_touchZoomInProgress && !WebCore::touchActionsAllowPinchZoom(page().touchActionsForCurrentTouches()))
        return;
#endif

    if (!m_viewGestureController)
        m_viewGestureController = ViewGestureController::create(page());
    m_touchZoomInProgress = true;
    protect(m_viewGestureController)->setMagnification(scale, origin);
}

void ViewPlatform::endTouchZoom()
{
    if (!std::exchange(m_touchZoomInProgress, false))
        return;
    if (RefPtr controller = m_viewGestureController)
        controller->endMagnification();
}

void ViewPlatform::cancelGesture()
{
    m_touchPanInProgress = false;
    endTouchZoom();
    if (auto* gestureController = wpe_view_get_gesture_controller(m_wpeView.get()))
        wpe_gesture_controller_cancel(gestureController);
}

void ViewPlatform::handleGesture(WPEEvent* event)
{
    auto* gestureController = wpe_view_get_gesture_controller(m_wpeView.get());
    if (!gestureController)
        return;

    if (!wpe_gesture_controller_handle_event(gestureController, event)) {
        cancelLongPress();
        return;
    }

    WPEGesture gesture = wpe_gesture_controller_get_gesture(gestureController);

    // The gesture controller keeps reporting a drag after its touch sequence ends, until a new sequence
    // starts, so track the pan here. A touch down of another finger is not accepted and keeps the pan.
    m_touchPanInProgress = gesture == WPE_GESTURE_DRAG && wpe_event_get_event_type(event) != WPE_EVENT_TOUCH_UP;

    if (gesture != WPE_GESTURE_ZOOM)
        endTouchZoom();

    bool longPressFired = m_longPressFired;
    switch (wpe_event_get_event_type(event)) {
    case WPE_EVENT_TOUCH_DOWN:
        m_touchDownTime = wpe_event_get_time(event);
#if ENABLE(CONTEXT_MENUS)
        cancelLongPress();

        // Start synthetic right-click timer on touch down.
        if (gesture == WPE_GESTURE_TAP
            && wpe_gesture_controller_get_gesture_position(gestureController, &m_longPressX, &m_longPressY))
            m_longPressTimeout.startOneShot(longPressTimeoutDelay);
#endif // ENABLE(CONTEXT_MENUS)

        return;
#if ENABLE(CONTEXT_MENUS)
    case WPE_EVENT_TOUCH_UP:
        cancelLongPress();

        // Ignore touch up for long press gestures.
        if (longPressFired)
            return;

        break;
    case WPE_EVENT_TOUCH_CANCEL:
        cancelLongPress();
        break;
#endif // ENABLE(CONTEXT_MENUS)
    default:
        break;
    }

    switch (gesture) {
    case WPE_GESTURE_NONE:
        break;
    case WPE_GESTURE_TAP:
        if (wpe_event_get_event_type(event) == WPE_EVENT_TOUCH_MOVE)
            return;
        if (double x, y; wpe_gesture_controller_get_gesture_position(gestureController, &x, &y))
            simulateClick(x, y, WPE_MODIFIER_POINTER_BUTTON1, 1, computeTapCount(WebCore::FloatPoint(x, y), m_touchDownTime));
        break;
    case WPE_GESTURE_DRAG:
        if (double x, y, dx, dy; wpe_gesture_controller_get_gesture_position(gestureController, &x, &y) && wpe_gesture_controller_get_gesture_delta(gestureController, &dx, &dy)) {
#if ENABLE(CONTEXT_MENUS)
            cancelLongPress();
#endif // ENABLE(CONTEXT_MENUS)

            auto phase = wpe_gesture_controller_is_drag_begin(gestureController)
                ? WebWheelEvent::Phase::Began
                : (wpe_event_get_event_type(event) == WPE_EVENT_TOUCH_UP) ? WebWheelEvent::Phase::Ended : WebWheelEvent::Phase::Changed;

            // The last WPE_EVENT_TOUCH_UP will normally be preceded by a WPE_EVENT_TOUCH_MOVE with both
            // reporting the same position. In case a platform implementation would not do that, the deltas
            // are non-zero and cause a jump at the end of the gesture. Resetting the delta avoids the jump.
            if (phase == WebWheelEvent::Phase::Ended)
                dx = dy = 0;

#if ENABLE(COORDINATED_TOUCH_EVENTS)
            auto panPhase = phase == WebWheelEvent::Phase::Began ? TouchActionPanFilter::Phase::Begin : phase == WebWheelEvent::Phase::Ended ? TouchActionPanFilter::Phase::End : TouchActionPanFilter::Phase::Update;
            if (!m_touchActionPanFilter.filter(page().touchActionsForCurrentTouches(), panPhase, dx, dy))
                return;
#endif

            GRefPtr<WPEEvent> simulatedScrollEvent = adoptGRef(wpe_event_scroll_new(
                m_wpeView.get(), WPE_INPUT_SOURCE_TOUCHSCREEN, wpe_event_get_time(event), static_cast<WPEModifiers>(0), dx, dy, TRUE, FALSE, x, y
            ));
            page().handleNativeWheelEvent(WebKit::NativeWebWheelEvent::create(simulatedScrollEvent.get(), phase));
        }
        break;
    case WPE_GESTURE_ZOOM:
        if (wpe_event_get_event_type(event) == WPE_EVENT_TOUCH_UP) {
            endTouchZoom();
            break;
        }
        if (double x, y, scale; wpe_gesture_controller_get_gesture_position(gestureController, &x, &y) && wpe_gesture_controller_get_gesture_scale(gestureController, &scale))
            updateTouchZoom(scale, WebCore::FloatPoint(x, y));
        break;
    }
}

#if ENABLE(CONTEXT_MENUS)
void ViewPlatform::handleLongPress()
{
    simulateClick(m_longPressX, m_longPressY, WPE_MODIFIER_POINTER_BUTTON3, 3, 1);
    m_longPressFired = true;

    // Prevent sequence from triggering any other gesture.
    auto* gestureController = wpe_view_get_gesture_controller(m_wpeView.get());
    if (gestureController)
        wpe_gesture_controller_cancel(gestureController);
}

void ViewPlatform::cancelLongPress()
{
    m_longPressTimeout.stop();
    m_longPressFired = false;
}
#endif // ENABLE(CONTEXT_MENUS)

unsigned ViewPlatform::computeTapCount(const WebCore::FloatPoint& position, uint32_t time)
{
    // wpe_view_compute_press_count() relies on the pointer moves to know that a press is far from the previous
    // one, but there are none between taps. A finger is also less precise than a pointer.
    static constexpr float minimumDoubleTapDistance = 20;

    auto* settings = wpe_display_get_settings(wpe_view_get_display(m_wpeView.get()));
    auto maximumDistance = std::max<float>(wpe_settings_get_uint32(settings, WPE_SETTING_DOUBLE_CLICK_DISTANCE, nullptr), minimumDoubleTapDistance);

    // An event may have no time, and then it's unknown whether the taps are quick.
    bool isMultipleTap = m_lastTap.count && time && m_lastTap.time
        && time - m_lastTap.time < wpe_settings_get_uint32(settings, WPE_SETTING_DOUBLE_CLICK_TIME, nullptr)
        && std::abs(position.x() - m_lastTap.position.x()) < maximumDistance
        && std::abs(position.y() - m_lastTap.position.y()) < maximumDistance;

    m_lastTap = { isMultipleTap ? m_lastTap.count + 1 : 1, position, time };
    return m_lastTap.count;
}

void ViewPlatform::simulateClick(double x, double y, WPEModifiers modifiers, guint button, guint pressCount)
{
    // A tap ends the composition before it moves the caret, as a pointer press does in handleEvent().
    // The simulated mouse events below go to the page directly and would skip that.
    m_inputMethodFilter.cancelComposition();

    // Mouse motion towards the point of the click.
    {
        GRefPtr<WPEEvent> simulatedEvent = adoptGRef(wpe_event_pointer_move_new(
            WPE_EVENT_POINTER_MOVE, m_wpeView.get(), WPE_INPUT_SOURCE_TOUCHSCREEN, 0, static_cast<WPEModifiers>(0), x, y, 0, 0));
        page().handleMouseEvent(WebKit::NativeWebMouseEvent::create(simulatedEvent.get()));
    }

    // Mouse down on the point of the click.
    {
        GRefPtr<WPEEvent> simulatedEvent = adoptGRef(wpe_event_pointer_button_new(
            WPE_EVENT_POINTER_DOWN, m_wpeView.get(), WPE_INPUT_SOURCE_TOUCHSCREEN, 0, modifiers, button, x, y, pressCount));
        page().handleMouseEvent(WebKit::NativeWebMouseEvent::create(simulatedEvent.get()));
    }

    wpe_view_focus_in(m_wpeView.get());

    // Mouse up on the same location.
    {
        GRefPtr<WPEEvent> simulatedEvent = adoptGRef(wpe_event_pointer_button_new(
            WPE_EVENT_POINTER_UP, m_wpeView.get(), WPE_INPUT_SOURCE_TOUCHSCREEN, 0, static_cast<WPEModifiers>(0), button, x, y, 0));
        page().handleMouseEvent(WebKit::NativeWebMouseEvent::create(simulatedEvent.get()));
    }
}

void ViewPlatform::synthesizeCompositionKeyPress(const String& text, std::optional<Vector<WebCore::CompositionUnderline>>&& underlines, std::optional<EditingRange>&& selectionRange)
{
    page().handleKeyboardEvent(WebKit::NativeWebKeyboardEvent::create(text, WTF::move(underlines), WTF::move(selectionRange)));
}

void ViewPlatform::setCursor(const WebCore::Cursor& cursor)
{
    if (!m_wpeView)
        return;

    if (cursor.type() == WebCore::Cursor::Type::Invalid)
        return;

    auto cursorName = [](const WebCore::Cursor& cursor) -> const char* {
        switch (cursor.type()) {
        case WebCore::Cursor::Type::Pointer:
            return "default";
        case WebCore::Cursor::Type::Cross:
            return "crosshair";
        case WebCore::Cursor::Type::Hand:
            return "pointer";
        case WebCore::Cursor::Type::IBeam:
            return "text";
        case WebCore::Cursor::Type::Wait:
            return "wait";
        case WebCore::Cursor::Type::Help:
            return "help";
        case WebCore::Cursor::Type::Move:
        case WebCore::Cursor::Type::MiddlePanning:
            return "move";
        case WebCore::Cursor::Type::EastResize:
        case WebCore::Cursor::Type::EastPanning:
            return "e-resize";
        case WebCore::Cursor::Type::NorthResize:
        case WebCore::Cursor::Type::NorthPanning:
            return "n-resize";
        case WebCore::Cursor::Type::NorthEastResize:
        case WebCore::Cursor::Type::NorthEastPanning:
            return "ne-resize";
        case WebCore::Cursor::Type::NorthWestResize:
        case WebCore::Cursor::Type::NorthWestPanning:
            return "nw-resize";
        case WebCore::Cursor::Type::SouthResize:
        case WebCore::Cursor::Type::SouthPanning:
            return "s-resize";
        case WebCore::Cursor::Type::SouthEastResize:
        case WebCore::Cursor::Type::SouthEastPanning:
            return "se-resize";
        case WebCore::Cursor::Type::SouthWestResize:
        case WebCore::Cursor::Type::SouthWestPanning:
            return "sw-resize";
        case WebCore::Cursor::Type::WestResize:
        case WebCore::Cursor::Type::WestPanning:
            return "w-resize";
        case WebCore::Cursor::Type::NorthSouthResize:
            return "ns-resize";
        case WebCore::Cursor::Type::EastWestResize:
            return "ew-resize";
        case WebCore::Cursor::Type::NorthEastSouthWestResize:
            return "nesw-resize";
        case WebCore::Cursor::Type::NorthWestSouthEastResize:
            return "nwse-resize";
        case WebCore::Cursor::Type::ColumnResize:
            return "col-resize";
        case WebCore::Cursor::Type::RowResize:
            return "row-resize";
        case WebCore::Cursor::Type::VerticalText:
            return "vertical-text";
        case WebCore::Cursor::Type::Cell:
            return "cell";
        case WebCore::Cursor::Type::ContextMenu:
            return "context-menu";
        case WebCore::Cursor::Type::Alias:
            return "alias";
        case WebCore::Cursor::Type::Progress:
            return "progress";
        case WebCore::Cursor::Type::NoDrop:
            return "no-drop";
        case WebCore::Cursor::Type::NotAllowed:
            return "not-allowed";
        case WebCore::Cursor::Type::Copy:
            return "copy";
        case WebCore::Cursor::Type::None:
            return "none";
        case WebCore::Cursor::Type::ZoomIn:
            return "zoom-in";
        case WebCore::Cursor::Type::ZoomOut:
            return "zoom-out";
        case WebCore::Cursor::Type::Grab:
            return "grab";
        case WebCore::Cursor::Type::Grabbing:
            return "grabbing";
        case WebCore::Cursor::Type::Custom:
            return nullptr;
        case WebCore::Cursor::Type::Invalid:
            break;
        }
        RELEASE_ASSERT_NOT_REACHED();
    };

    if (const char* name = cursorName(cursor)) {
        wpe_view_set_cursor_from_name(m_wpeView.get(), name);
        return;
    }

    RefPtr nativeImage = cursor.image();
    if (!nativeImage)
        return;

    auto platformImage = nativeImage->platformImage();

    WebCore::FloatSize imageSize { nativeImage->size() };
    auto cursorScale = std::max(imageSize.width() / cursor.size().width(), imageSize.height() / cursor.size().height());
    WebCore::IntPoint hotspot = cursor.hotSpot();
    if (cursor.size() != imageSize) {
        auto* viewClass = WPE_VIEW_GET_CLASS(m_wpeView.get());
        // If the view supports cursors but not scale, re-scale the cursor and set scale = 1.
        if (viewClass->set_cursor_from_bytes && !viewClass->set_cursor_from_bytes_with_scale) {
            platformImage = WebCore::SkiaUtilities::scaleImagePixels(platformImage, expandedIntSize(cursor.size()));
            if (!platformImage)
                return;

            hotspot.scale(cursor.size().width() / imageSize.width(), cursor.size().height() / imageSize.height());
            cursorScale = 1.;
        }
    }

    SkPixmap pixmap;
    if (!platformImage->peekPixels(&pixmap))
        return;

    platformImage->ref();
    GRefPtr<GBytes> bytes = adoptGRef(g_bytes_new_with_free_func(pixmap.addr(), pixmap.computeByteSize(), [](gpointer data) {
        static_cast<SkImage*>(data)->unref();
    }, platformImage.get()));

    wpe_view_set_cursor_from_bytes_with_scale(m_wpeView.get(), bytes.get(), pixmap.width(), pixmap.height(), pixmap.rowBytes(), hotspot.x(), hotspot.y(), cursorScale);
}

#if ENABLE(POINTER_LOCK)
bool ViewPlatform::requestPointerLock()
{
    if (!wpe_view_lock_pointer(m_wpeView.get()))
        return false;

    setCursor(WebCore::noneCursor());
    return true;
}

void ViewPlatform::didLosePointerLock()
{
    if (wpe_view_unlock_pointer(m_wpeView.get()))
        setCursor(WebCore::pointerCursor());
}
#endif

void ViewPlatform::dispatchPendingNextPresentationUpdateCallbacks()
{
    while (!m_nextPresentationUpdateCallbacks.isEmpty()) {
        auto callback = m_nextPresentationUpdateCallbacks.takeLast();
        callback();
    }
}

void ViewPlatform::callAfterNextPresentationUpdate(CompletionHandler<void()>&& callback)
{
    m_nextPresentationUpdateCallbacks.insert(0, WTF::move(callback));
    if (!m_bufferRenderedID) {
        m_bufferRenderedID = g_signal_connect_after(m_wpeView.get(), "buffer-rendered", G_CALLBACK(+[](WPEView* view, WPEBuffer*, gpointer userData) {
            auto& webView = *reinterpret_cast<ViewPlatform*>(userData);
            webView.dispatchPendingNextPresentationUpdateCallbacks();
        }), this);
    }
}

std::expected<Ref<ViewSnapshot>, String> ViewPlatform::takeViewSnapshot(std::optional<WebCore::IntRect>&& clipRect)
{
    return m_backingStore->takeSnapshot(WTF::move(clipRect));
}

} // namespace WKWPE

#endif // ENABLE(WPE_PLATFORM)
